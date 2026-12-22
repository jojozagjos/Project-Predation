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
    // Never shown, for pictures taken from a script
    bool hidden = false;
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
    // What the renderer needs to draw into this window
    void* NativeHandle() const;
    void* NativeDisplay() const;

    void GetSize(int& width, int& height) const;
    void GetSizeInPixels(int& width, int& height) const;

    // Fullscreen at the desktop's own resolution, without a border
    void SetFullscreen(bool fullscreen);
    bool IsFullscreen() const;
    // The window's size while it is a window
    void SetSize(int width, int height);
    // The window sizes the display it is on can show whole, largest first, without repeats
    std::vector<std::pair<int, int>> DisplaySizes() const;

    void SetTitle(const std::string& title);
    void SetRelativeMouse(bool enabled);
    bool IsRelativeMouse() const;

private:
    // The space on the window's display a window can use (without the taskbar), in the window's own units
    bool UsableArea(int& width, int& height) const;
    SDL_Window* m_window = nullptr;
};

} // namespace pred
