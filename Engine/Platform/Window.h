#pragma once

#include <string>
#include <utility>
#include <vector>

struct SDL_Window;

namespace pred
{

struct WindowDesc
{
    std::string title = "Project Predation";
    int width = 1600;
    int height = 900;
    bool resizable = true;
    bool fullscreen = false;
};

class Window
{
public:
    Window() = default;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool Create(const WindowDesc& desc);
    void Destroy();

    SDL_Window* Handle() const { return m_window; }
    // What the renderer needs to draw into this window. A HWND on Windows, an NSWindow on macOS, a
    // Wayland surface or an X11 window elsewhere.
    void* NativeHandle() const;
    // And the connection that window was made on, which on X11 and Wayland is a separate thing the
    // renderer cannot do without. Null on Windows and macOS, where there is only one and the system
    // already knows where it is.
    void* NativeDisplay() const;

    void GetSize(int& width, int& height) const;
    void GetSizeInPixels(int& width, int& height) const;

    // Fullscreen at the desktop's own resolution, without a border: what "fullscreen" means for almost
    // every game now, and the only kind that switches without the screen going black for a second.
    void SetFullscreen(bool fullscreen);
    bool IsFullscreen() const;
    // The window's size while it is a window: kept to the display it is on, whole, and centred there.
    void SetSize(int width, int height);
    // The window sizes the display it is on can show whole (inside the space left by the taskbar), largest first, without repeats.
    // (Offered from the main display whatever display the window was on, a size picked on a smaller second screen was larger than
    // the screen, and its picture larger than the graphics card would draw -- the computer went down: you, 2026-12-06.)
    std::vector<std::pair<int, int>> DisplaySizes() const;

    void SetTitle(const std::string& title);
    void SetRelativeMouse(bool enabled);
    bool IsRelativeMouse() const;

private:
    // The space on the window's display a window can use (without the taskbar), in the window's own units.
    bool UsableArea(int& width, int& height) const;
    SDL_Window* m_window = nullptr;
};

} // namespace pred
