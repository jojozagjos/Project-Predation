#include "Engine/Platform/Window.h"

#include "Engine/Core/Log.h"

#include <SDL3/SDL.h>

#include <algorithm>

namespace pred
{

Window::~Window()
{
    Destroy();
}

bool Window::Create(const WindowDesc& desc)
{
    Destroy();

    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (desc.resizable)
    {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (desc.fullscreen)
    {
        flags |= SDL_WINDOW_FULLSCREEN;
    }

    m_window = SDL_CreateWindow(desc.title.c_str(), desc.width, desc.height, flags);
    if (m_window == nullptr)
    {
        PRED_LOG_ERROR(Platform, "SDL_CreateWindow failed: {}", SDL_GetError());
        return false;
    }
    // A size remembered from a larger display (or set by hand) brought down to fit the one it opened on.
    if (!desc.fullscreen)
    {
        int usableWidth = 0;
        int usableHeight = 0;
        if (UsableArea(usableWidth, usableHeight) && (desc.width > usableWidth || desc.height > usableHeight))
        {
            SetSize(desc.width, desc.height);
        }
    }

    int pixelWidth = 0;
    int pixelHeight = 0;
    GetSizeInPixels(pixelWidth, pixelHeight);
    PRED_LOG_INFO(Platform, "Window created: {}x{} logical, {}x{} pixels", desc.width, desc.height, pixelWidth,
                  pixelHeight);
    return true;
}

void Window::SetFullscreen(bool fullscreen)
{
    if (m_window == nullptr)
    {
        return;
    }
    // No particular mode: SDL's desktop fullscreen, the borderless kind.
    SDL_SetWindowFullscreenMode(m_window, nullptr);
    if (!SDL_SetWindowFullscreen(m_window, fullscreen))
    {
        PRED_LOG_WARN(Platform, "Could not {} fullscreen: {}", fullscreen ? "go" : "leave", SDL_GetError());
    }
}

bool Window::IsFullscreen() const
{
    return m_window != nullptr && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0;
}

bool Window::UsableArea(int& width, int& height) const
{
    if (m_window == nullptr)
    {
        return false;
    }
    const SDL_DisplayID display = SDL_GetDisplayForWindow(m_window);
    SDL_Rect usable{};
    if (display == 0 || !SDL_GetDisplayUsableBounds(display, &usable) || usable.w <= 0 || usable.h <= 0)
    {
        return false;
    }
    width = usable.w;
    height = usable.h;
    return true;
}

void Window::SetSize(int width, int height)
{
    if (m_window == nullptr)
    {
        return;
    }
    width = std::max(width, 320);
    height = std::max(height, 240);
    // Never larger than the display it is on can show, its title bar included: past that it went off the screen, and its picture
    // was more than the screen and the graphics card were made for.
    int usableWidth = 0;
    int usableHeight = 0;
    if (UsableArea(usableWidth, usableHeight))
    {
        int top = 0;
        int left = 0;
        int bottom = 0;
        int right = 0;
        SDL_GetWindowBordersSize(m_window, &top, &left, &bottom, &right);
        width = std::min(width, std::max(usableWidth - left - right, 320));
        height = std::min(height, std::max(usableHeight - top - bottom, 240));
    }
    SDL_SetWindowSize(m_window, width, height);
    // Centred again on the display it is on, so a window made larger does not hang off the bottom of the screen.
    const SDL_DisplayID display = SDL_GetDisplayForWindow(m_window);
    SDL_SetWindowPosition(m_window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
}

std::vector<std::pair<int, int>> Window::DisplaySizes() const
{
    std::vector<std::pair<int, int>> sizes;
    const SDL_DisplayID display = m_window != nullptr ? SDL_GetDisplayForWindow(m_window) : SDL_GetPrimaryDisplay();
    int usableWidth = 1 << 30;
    int usableHeight = 1 << 30;
    UsableArea(usableWidth, usableHeight);
    int count = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count);
    if (modes != nullptr)
    {
        for (int i = 0; i < count; ++i)
        {
            // In the window's own units, as its size is set (a display scaled to 150% offers modes in pixels).
            const float scale = modes[i]->pixel_density > 0.0f ? modes[i]->pixel_density : 1.0f;
            const std::pair<int, int> size{static_cast<int>(static_cast<float>(modes[i]->w) / scale),
                                           static_cast<int>(static_cast<float>(modes[i]->h) / scale)};
            if (size.first <= usableWidth && size.second <= usableHeight && std::find(sizes.begin(), sizes.end(), size) == sizes.end())
            {
                sizes.push_back(size);
            }
        }
        SDL_free(modes);
    }
    // And a few common ones that fit, should the display offer none that do (its full size is never inside the taskbar's space).
    for (const std::pair<int, int> common : {std::pair<int, int>{1920, 1080}, {1600, 900}, {1366, 768}, {1280, 720}})
    {
        if (common.first <= usableWidth && common.second <= usableHeight && std::find(sizes.begin(), sizes.end(), common) == sizes.end())
        {
            sizes.push_back(common);
        }
    }
    std::sort(sizes.begin(), sizes.end(), [](const auto& a, const auto& b)
              { return a.first * a.second > b.first * b.second; });
    return sizes;
}

void Window::Destroy()
{
    if (m_window != nullptr)
    {
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
    }
}

void* Window::NativeHandle() const
{
    if (m_window == nullptr)
    {
        return nullptr;
    }
    SDL_PropertiesID properties = SDL_GetWindowProperties(m_window);
#if defined(_WIN32)
    return SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    return SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#else
    // Wayland first, because a session that has both is a Wayland session with X11 available for
    // programs that cannot do better. The window under Wayland is a surface; under X11 it is a
    // number that has to be carried as though it were a pointer, which is what every renderer on
    // this platform expects and what bgfx documents.
    if (void* surface =
            SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
        surface != nullptr)
    {
        return surface;
    }
    const Uint64 x11 = SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    return x11 != 0 ? reinterpret_cast<void*>(static_cast<uintptr_t>(x11)) : nullptr;
#endif
}

void* Window::NativeDisplay() const
{
    if (m_window == nullptr)
    {
        return nullptr;
    }
#if defined(_WIN32) || defined(__APPLE__)
    // Nothing to name. There is one display connection and the system knows where it is.
    return nullptr;
#else
    // And on X11 and Wayland there is not: a window means nothing without the connection it was
    // made on, and a renderer handed only the window has no way to talk to it. Leaving this null is
    // why a first port comes up to a black screen and no error.
    SDL_PropertiesID properties = SDL_GetWindowProperties(m_window);
    if (void* display =
            SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
        display != nullptr)
    {
        return display;
    }
    return SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
#endif
}

void Window::GetSize(int& width, int& height) const
{
    width = 0;
    height = 0;
    if (m_window != nullptr)
    {
        SDL_GetWindowSize(m_window, &width, &height);
    }
}

void Window::GetSizeInPixels(int& width, int& height) const
{
    width = 0;
    height = 0;
    if (m_window != nullptr)
    {
        SDL_GetWindowSizeInPixels(m_window, &width, &height);
    }
}

void Window::SetTitle(const std::string& title)
{
    if (m_window != nullptr)
    {
        SDL_SetWindowTitle(m_window, title.c_str());
    }
}

void Window::SetRelativeMouse(bool enabled)
{
    if (m_window != nullptr)
    {
        if (!SDL_SetWindowRelativeMouseMode(m_window, enabled))
        {
            PRED_LOG_WARN(Platform, "SDL_SetWindowRelativeMouseMode failed: {}", SDL_GetError());
        }
    }
}

bool Window::IsRelativeMouse() const
{
    return m_window != nullptr && SDL_GetWindowRelativeMouseMode(m_window);
}

} // namespace pred
