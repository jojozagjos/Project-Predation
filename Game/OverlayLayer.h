#pragma once

#include <glm/vec2.hpp>
#include <imgui.h>

namespace pred
{
// A layer the size of the screen to draw on
class OverlayLayer
{
public:
    explicit OverlayLayer(const char* name)
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin(name, nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus);
        m_draw = ImGui::GetWindowDrawList();
    }
    ~OverlayLayer()
    {
        ImGui::End();
        ImGui::PopStyleVar(2);
    }
    OverlayLayer(const OverlayLayer&) = delete;
    OverlayLayer& operator=(const OverlayLayer&) = delete;

    ImDrawList* Draw() const { return m_draw; }

private:
    ImDrawList* m_draw = nullptr;
};

// All drawn while it lives slid over together, so that nothing in it shifts against the rest
class Drifting
{
public:
    Drifting(ImDrawList* draw, const glm::vec2& by) : m_draw(draw), m_by(by)
    {
        // A window's own edge would cut off what slides over it
        m_draw->PushClipRectFullScreen();
        m_from = draw->VtxBuffer.Size;
    }
    ~Drifting()
    {
        for (int k = m_from; k < m_draw->VtxBuffer.Size; ++k)
        {
            m_draw->VtxBuffer[k].pos.x += m_by.x;
            m_draw->VtxBuffer[k].pos.y += m_by.y;
        }
        m_draw->PopClipRect();
    }
    Drifting(const Drifting&) = delete;
    Drifting& operator=(const Drifting&) = delete;

private:
    ImDrawList* m_draw;
    glm::vec2 m_by;
    int m_from = 0;
};

} // namespace pred
