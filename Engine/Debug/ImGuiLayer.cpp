#include "Engine/Debug/ImGuiLayer.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Platform/Window.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"

#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <filesystem>
#include <cfloat>
#include <cstring>

namespace pred
{
namespace
{

static_assert(sizeof(ImDrawIdx) == 2, "ImGui bgfx backend expects 16-bit indices");
static_assert(sizeof(ImDrawVert) == 20, "ImDrawVert layout changed; update the bgfx vertex layout");

ImTextureID ToTextureId(bgfx::TextureHandle handle)
{
    return static_cast<ImTextureID>(ImGuiLayer::TextureId(handle));
}

bgfx::TextureHandle FromTextureId(ImTextureID id)
{
    bgfx::TextureHandle handle;
    handle.idx = id == ImTextureID_Invalid ? bgfx::kInvalidHandle : static_cast<uint16_t>(id - 1);
    return handle;
}

ImFont* s_monoFont = nullptr;

} // namespace

ImFont* ImGuiLayer::MonoFont()
{
    return s_monoFont;
}

bool ImGuiLayer::Init(Window& window, Renderer& renderer, ShaderLibrary& shaders)
{
    m_renderer = &renderer;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    // Keyboard navigation is deliberately off. With it on, ImGui reports that it wants the
    // keyboard whenever any window has focus, and the application honours that by blocking game
    // input; opening the inventory then froze the player where they stood. Every panel here is
    // driven with the mouse, and the console still receives keys because its text field is an
    // active item, which claims the keyboard on its own.
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    io.BackendRendererName = "predation_bgfx";
    // The game's own letters (you, 2026-12-07: find a new font): Barlow Condensed, a narrow industrial face like the stencils
    // and manuals on company equipment, for everything; IBM Plex Mono for the console, where columns line up. Both under the
    // SIL Open Font License (Assets/Fonts, credited in CREDITS.md). Drawn fresh at whatever size is asked for, so the title and
    // the cards can draw text three times its size. ImGui's own vector font stands in if the files are missing.
    const std::filesystem::path fonts = Paths::AssetsRoot() / "Fonts";
    const std::string mainFont = (fonts / "BarlowCondensed" / "BarlowCondensed-Medium.ttf").string();
    const std::string monoFont = (fonts / "IBMPlexMono" / "IBMPlexMono-Medium.ttf").string();
    ImFont* loaded = std::filesystem::exists(mainFont) ? io.Fonts->AddFontFromFileTTF(mainFont.c_str(), 17.0f) : nullptr;
    if (loaded == nullptr)
    {
        PRED_LOG_WARN(Debug, "ImGui: {} did not load; using the built-in font", mainFont);
        ImFontConfig fontConfig;
        fontConfig.SizePixels = 14.0f;
        io.Fonts->AddFontDefaultVector(&fontConfig);
    }
    s_monoFont = std::filesystem::exists(monoFont) ? io.Fonts->AddFontFromFileTTF(monoFont.c_str(), 15.0f) : nullptr;

    m_iniPath = (Paths::UserDataDir() / "imgui.ini").string();
    io.IniFilename = m_iniPath.c_str();

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;

    if (!ImGui_ImplSDL3_InitForOther(window.Handle()))
    {
        PRED_LOG_ERROR(Debug, "ImGui_ImplSDL3_InitForOther failed");
        return false;
    }
    m_window = window.Handle();

    m_layout.begin()
        .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    m_program = shaders.LoadProgram("vs_imgui", "fs_imgui");
    if (!bgfx::isValid(m_program))
    {
        PRED_LOG_ERROR(Debug, "ImGui: failed to load shader program");
        return false;
    }
    m_textureUniform = bgfx::createUniform("s_tex", bgfx::UniformType::Sampler);

    m_initialized = true;
    PRED_LOG_INFO(Debug, "ImGui {} initialized", IMGUI_VERSION);
    return true;
}

void ImGuiLayer::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }
    // Release textures ImGui still references (font atlas). Mirrors the official backends:
    // only textures used solely by this context are destroyed here.
    for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
    {
        if (texture->RefCount == 1)
        {
            const bgfx::TextureHandle handle = FromTextureId(texture->GetTexID());
            if (bgfx::isValid(handle))
            {
                bgfx::destroy(handle);
            }
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
    }
    if (bgfx::isValid(m_textureUniform))
    {
        bgfx::destroy(m_textureUniform);
        m_textureUniform = BGFX_INVALID_HANDLE;
    }
    m_program = BGFX_INVALID_HANDLE;
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    m_initialized = false;
}

void ImGuiLayer::ProcessEvent(const SDL_Event& event)
{
    if (!m_initialized)
    {
        return;
    }
    if (m_mouseIgnored || m_scripted)
    {
        switch (event.type)
        {
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL:
            return;
        default:
            break;
        }
    }
    ImGui_ImplSDL3_ProcessEvent(&event);
}

void ImGuiLayer::SetMouseIgnored(bool ignored)
{
    if (!m_initialized || ignored == m_mouseIgnored)
    {
        return;
    }
    if (ignored && m_window != nullptr)
    {
        // Let go of every button first, through the backend so its own record of what is held
        // agrees. The click that captured the mouse went down while the UI could still see it, and
        // its release will now never arrive: without this the UI would hold that button, and the
        // keyboard with it, until the mouse was next freed.
        for (const int button : {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2})
        {
            SDL_Event release{};
            release.type = SDL_EVENT_MOUSE_BUTTON_UP;
            release.button.windowID = SDL_GetWindowID(m_window);
            release.button.button = static_cast<Uint8>(button);
            release.button.down = false;
            ImGui_ImplSDL3_ProcessEvent(&release);
        }
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    m_mouseIgnored = ignored;
}

namespace
{
CVar<float> cv_uiScale{"ui.scale", 1.0f, "How big the interface is drawn, on top of its scaling with the window (0.5 to 2)", CVarFlags::Archive};
} // namespace

void ImGuiLayer::BeginFrame()
{
    ImGui_ImplSDL3_NewFrame();
    // The backend reads the operating system's pointer position each frame on its own, which would
    // put the invisible pointer back over whatever window it is under. Last word goes to this.
    if (m_mouseIgnored)
    {
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    // Scripted, the scripted pointer is where the pointer is, and one thing it was asked to do happens each frame.
    if (m_scripted)
    {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(m_scriptX, m_scriptY);
        if (!m_scriptQueue.empty())
        {
            const ScriptedInput next = m_scriptQueue.front();
            m_scriptQueue.erase(m_scriptQueue.begin());
            switch (next.kind)
            {
            case 0: io.AddMouseButtonEvent(next.code, next.down); break;
            case 1: io.AddKeyEvent(static_cast<ImGuiKey>(next.code), next.down); break;
            case 3: io.AddInputCharactersUTF8(next.text.c_str()); break;
            default: io.AddMouseWheelEvent(next.x, next.y); break;
            }
        }
    }
    // Scaled with the window: the interface laid out for a picture 1080 pixels high, drawn as much bigger or smaller as the window is
    // (gently: on 900 it felt zoomed in -- you, 2026-11-16), and by ui.scale on top of that.
    {
        ImGuiIO& io = ImGui::GetIO();
        const float scale = io.DisplaySize.y > 1.0f ? std::clamp(io.DisplaySize.y / 1080.0f, 0.8f, 2.0f) * std::clamp(cv_uiScale.Get(), 0.5f, 2.0f) : 1.0f;
        m_uiScale = scale;
        io.DisplaySize = ImVec2(io.DisplaySize.x / scale, io.DisplaySize.y / scale);
        io.DisplayFramebufferScale = ImVec2(io.DisplayFramebufferScale.x * scale, io.DisplayFramebufferScale.y * scale);
        // Every pointer position this frame (the operating system's, or a script's) in the same scale.
        for (ImGuiInputEvent& event : GImGui->InputEventsQueue)
        {
            if (event.Type == ImGuiInputEventType_MousePos && event.MousePos.PosX > -FLT_MAX * 0.5f)
            {
                event.MousePos.PosX /= scale;
                event.MousePos.PosY /= scale;
            }
        }
    }
    ImGui::NewFrame();
    // Its letters drawn at the picture's own resolution, sharp, not small ones blown up.
    ImGui::SetFontRasterizerDensity(ImGui::GetIO().DisplayFramebufferScale.y);
}

void ImGuiLayer::ScriptPointer(float x, float y)
{
    m_scripted = true;
    m_scriptX = x;
    m_scriptY = y;
}

void ImGuiLayer::ScriptButton(int button, bool down)
{
    m_scripted = true;
    m_scriptQueue.push_back({0, button, down, 0.0f, 0.0f});
}

void ImGuiLayer::ScriptText(const std::string& text)
{
    m_scripted = true;
    ScriptedInput typed;
    typed.kind = 3;
    typed.text = text;
    m_scriptQueue.push_back(typed);
}

void ImGuiLayer::ScriptWheel(float x, float y)
{
    m_scripted = true;
    m_scriptQueue.push_back({2, 0, false, x, y});
}

bool ImGuiLayer::ScriptKey(const std::string& name, bool ctrl, bool shift, bool alt)
{
    ImGuiKey found = ImGuiKey_None;
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
    {
        const char* keyName = ImGui::GetKeyName(static_cast<ImGuiKey>(key));
        if (keyName != nullptr && SDL_strcasecmp(keyName, name.c_str()) == 0)
        {
            found = static_cast<ImGuiKey>(key);
            break;
        }
    }
    if (found == ImGuiKey_None)
    {
        return false;
    }
    m_scripted = true;
    const auto key = [&](ImGuiKey code, bool down) { m_scriptQueue.push_back({1, static_cast<int>(code), down, 0.0f, 0.0f}); };
    const ImGuiKey mods[] = {ctrl ? ImGuiMod_Ctrl : ImGuiKey_None, shift ? ImGuiMod_Shift : ImGuiKey_None, alt ? ImGuiMod_Alt : ImGuiKey_None};
    for (const ImGuiKey mod : mods)
    {
        if (mod != ImGuiKey_None)
        {
            key(mod, true);
        }
    }
    key(found, true);
    key(found, false);
    for (const ImGuiKey mod : mods)
    {
        if (mod != ImGuiKey_None)
        {
            key(mod, false);
        }
    }
    return true;
}

void ImGuiLayer::EndFrame()
{
    ImGui::Render();
    RenderDrawData(ImGui::GetDrawData());
}

uint64_t ImGuiLayer::TextureId(bgfx::TextureHandle handle)
{
    return static_cast<uint64_t>(handle.idx) + 1;
}

bool ImGuiLayer::WantCaptureKeyboard() const
{
    return m_initialized && ImGui::GetIO().WantCaptureKeyboard;
}

bool ImGuiLayer::WantCaptureMouse() const
{
    return m_initialized && ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiLayer::WantTextInput() const
{
    return m_initialized && ImGui::GetIO().WantTextInput;
}

void ImGuiLayer::UpdateTexture(ImTextureData* texture)
{
    if (texture->Status == ImTextureStatus_WantCreate)
    {
        IM_ASSERT(texture->Format == ImTextureFormat_RGBA32);

        // Create the texture WITHOUT initial data, then fill it with an update.
        //
        // Passing pixels to createTexture2D makes bgfx allocate an immutable resource, and every
        // later updateTexture2D against it is silently discarded. ImGui 1.92 rasterizes glyphs on
        // demand and streams them into the atlas as they are first used, so an immutable atlas
        // freezes at whatever was baked on the first frame: most text then renders as blanks with
        // only a few scattered letters visible.
        const bgfx::TextureHandle handle =
            bgfx::createTexture2D(static_cast<uint16_t>(texture->Width), static_cast<uint16_t>(texture->Height),
                                  false, 1, bgfx::TextureFormat::RGBA8,
                                  BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, nullptr);
        if (!bgfx::isValid(handle))
        {
            PRED_LOG_ERROR(Debug, "ImGui: could not create a {}x{} atlas texture", texture->Width,
                           texture->Height);
            return;
        }
        bgfx::setName(handle, "ImGuiTexture");

        const uint32_t size = static_cast<uint32_t>(texture->Width * texture->Height * texture->BytesPerPixel);
        const bgfx::Memory* memory = bgfx::copy(texture->GetPixels(), size);
        bgfx::updateTexture2D(handle, 0, 0, 0, 0, static_cast<uint16_t>(texture->Width),
                              static_cast<uint16_t>(texture->Height), memory,
                              static_cast<uint16_t>(texture->GetPitch()));

        texture->SetTexID(ToTextureId(handle));
        texture->SetStatus(ImTextureStatus_OK);
    }
    else if (texture->Status == ImTextureStatus_WantUpdates)
    {
        const bgfx::TextureHandle handle = FromTextureId(texture->GetTexID());
        for (const ImTextureRect& rect : texture->Updates)
        {
            const uint32_t pitch = static_cast<uint32_t>(rect.w) * texture->BytesPerPixel;
            const bgfx::Memory* memory = bgfx::alloc(pitch * rect.h);
            for (int y = 0; y < rect.h; ++y)
            {
                std::memcpy(memory->data + static_cast<size_t>(y) * pitch, texture->GetPixelsAt(rect.x, rect.y + y),
                            pitch);
            }
            bgfx::updateTexture2D(handle, 0, 0, rect.x, rect.y, rect.w, rect.h, memory, static_cast<uint16_t>(pitch));
        }
        texture->SetStatus(ImTextureStatus_OK);
    }
    else if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0)
    {
        const bgfx::TextureHandle handle = FromTextureId(texture->GetTexID());
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
        texture->SetTexID(ImTextureID_Invalid);
        texture->SetStatus(ImTextureStatus_Destroyed);
    }
}

void ImGuiLayer::RenderDrawData(ImDrawData* drawData)
{
    if (drawData == nullptr)
    {
        return;
    }
    if (drawData->Textures != nullptr)
    {
        for (ImTextureData* texture : *drawData->Textures)
        {
            if (texture->Status != ImTextureStatus_OK)
            {
                UpdateTexture(texture);
            }
        }
    }

    const int fbWidth = static_cast<int>(drawData->DisplaySize.x * drawData->FramebufferScale.x);
    const int fbHeight = static_cast<int>(drawData->DisplaySize.y * drawData->FramebufferScale.y);
    if (fbWidth <= 0 || fbHeight <= 0 || drawData->CmdListsCount == 0)
    {
        return;
    }

    const bgfx::ViewId view = Renderer::kViewUI;
    bgfx::setViewName(view, "ImGui");
    bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
    bgfx::setViewRect(view, 0, 0, static_cast<uint16_t>(fbWidth), static_cast<uint16_t>(fbHeight));

    const float left = drawData->DisplayPos.x;
    const float right = left + drawData->DisplaySize.x;
    const float top = drawData->DisplayPos.y;
    const float bottom = top + drawData->DisplaySize.y;
    const glm::mat4 ortho = m_renderer->HomogeneousDepth() ? glm::orthoRH_NO(left, right, bottom, top, -1.0f, 1.0f)
                                                           : glm::orthoRH_ZO(left, right, bottom, top, 0.0f, 1.0f);
    bgfx::setViewTransform(view, nullptr, glm::value_ptr(ortho));

    const ImVec2 clipOffset = drawData->DisplayPos;
    const ImVec2 clipScale = drawData->FramebufferScale;
    constexpr uint64_t kState = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA |
                                BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA);

    for (int n = 0; n < drawData->CmdListsCount; ++n)
    {
        const ImDrawList* cmdList = drawData->CmdLists[n];
        const auto numVertices = static_cast<uint32_t>(cmdList->VtxBuffer.Size);
        const auto numIndices = static_cast<uint32_t>(cmdList->IdxBuffer.Size);
        if (numVertices == 0 || numIndices == 0)
        {
            continue;
        }
        if (bgfx::getAvailTransientVertexBuffer(numVertices, m_layout) < numVertices ||
            bgfx::getAvailTransientIndexBuffer(numIndices, false) < numIndices)
        {
            if (!m_warnedOverflow)
            {
                PRED_LOG_WARN(Debug, "ImGui: transient buffers exhausted, UI partially drawn");
                m_warnedOverflow = true;
            }
            break;
        }

        bgfx::TransientVertexBuffer tvb;
        bgfx::TransientIndexBuffer tib;
        bgfx::allocTransientVertexBuffer(&tvb, numVertices, m_layout);
        bgfx::allocTransientIndexBuffer(&tib, numIndices, false);
        std::memcpy(tvb.data, cmdList->VtxBuffer.Data, numVertices * sizeof(ImDrawVert));
        std::memcpy(tib.data, cmdList->IdxBuffer.Data, numIndices * sizeof(ImDrawIdx));

        for (const ImDrawCmd& cmd : cmdList->CmdBuffer)
        {
            if (cmd.UserCallback != nullptr)
            {
                if (cmd.UserCallback != ImDrawCallback_ResetRenderState)
                {
                    cmd.UserCallback(cmdList, &cmd);
                }
                continue;
            }
            if (cmd.ElemCount == 0)
            {
                continue;
            }

            const float clipMinX = std::max((cmd.ClipRect.x - clipOffset.x) * clipScale.x, 0.0f);
            const float clipMinY = std::max((cmd.ClipRect.y - clipOffset.y) * clipScale.y, 0.0f);
            const float clipMaxX = std::min((cmd.ClipRect.z - clipOffset.x) * clipScale.x, static_cast<float>(fbWidth));
            const float clipMaxY =
                std::min((cmd.ClipRect.w - clipOffset.y) * clipScale.y, static_cast<float>(fbHeight));
            if (clipMaxX <= clipMinX || clipMaxY <= clipMinY)
            {
                continue;
            }

            bgfx::setScissor(static_cast<uint16_t>(clipMinX), static_cast<uint16_t>(clipMinY),
                             static_cast<uint16_t>(clipMaxX - clipMinX), static_cast<uint16_t>(clipMaxY - clipMinY));
            bgfx::setState(kState);
            bgfx::setTexture(0, m_textureUniform, FromTextureId(cmd.GetTexID()));
            bgfx::setVertexBuffer(0, &tvb, cmd.VtxOffset, numVertices - cmd.VtxOffset);
            bgfx::setIndexBuffer(&tib, cmd.IdxOffset, cmd.ElemCount);
            bgfx::submit(view, m_program);
        }
    }
}

} // namespace pred
