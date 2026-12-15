#pragma once

#include <bgfx/bgfx.h>

#include <cstdint>
#include <string>
#include <vector>

union SDL_Event;
struct SDL_Window;
struct ImDrawData;
struct ImTextureData;

namespace pred
{
class Window;
class Renderer;
class ShaderLibrary;

// Dear ImGui integration
class ImGuiLayer
{
public:
    bool Init(Window& window, Renderer& renderer, ShaderLibrary& shaders);
    void Shutdown();

    void ProcessEvent(const SDL_Event& event);
    void BeginFrame();
    void EndFrame();

    // While the game has the mouse captured, the UI gets none of it
    void SetMouseIgnored(bool ignored);

    bool WantCaptureKeyboard() const;
    bool WantCaptureMouse() const;
    bool WantTextInput() const;

    // A pointer and keys driven by console commands
    void ScriptPointer(float x, float y);
    void ScriptButton(int button, bool down);
    void ScriptWheel(float x, float y);
    // A key pressed and let go, by its name in the UI ("Space", "K", "LeftArrow"), with Ctrl
    bool ScriptKey(const std::string& name, bool ctrl, bool shift, bool alt);
    // Text typed into whatever field has the keyboard
    void ScriptText(const std::string& text);

    // How this backend packs a bgfx texture into an ImTextureID
    static uint64_t TextureId(bgfx::TextureHandle handle);

private:
    void RenderDrawData(ImDrawData* drawData);
    void UpdateTexture(ImTextureData* texture);

    Renderer* m_renderer = nullptr;
    bgfx::VertexLayout m_layout;
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_textureUniform = BGFX_INVALID_HANDLE;
    std::string m_iniPath;
    SDL_Window* m_window = nullptr;
    bool m_initialized = false;
    bool m_mouseIgnored = false;
    bool m_warnedOverflow = false;
    bool m_scripted = false;
    // The whole interface scaled with the window
    float m_uiScale = 1.0f;
    float m_scriptX = 0.0f;
    float m_scriptY = 0.0f;
    struct ScriptedInput
    {
        int kind = 0; // 0 a button, 1 a key, 2 the wheel, 3 text
        int code = 0;
        bool down = false;
        float x = 0.0f;
        float y = 0.0f;
        std::string text;
    };
    std::vector<ScriptedInput> m_scriptQueue;
};

} // namespace pred
