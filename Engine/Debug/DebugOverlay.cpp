#include "Engine/Debug/DebugOverlay.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/SystemInfo.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Render/Renderer.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace pred
{

void DebugOverlay::Draw(const Info& info)
{
#if PRED_DEV_TOOLS
    ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f), ImGuiCond_Always);
#else
    // Top right in the public build, where a frame counter usually is: the top left is where the
    // voice meter goes in a multiplayer game, and the two drew through each other.
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 8.0f, 8.0f),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
#endif
    m_last = info;
    ImGui::SetNextWindowBgAlpha(0.65f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;
    if (!ImGui::Begin("##DebugOverlay", nullptr, flags))
    {
        ImGui::End();
        return;
    }

    const FrameStats* stats = info.stats;
    const Renderer* renderer = info.renderer;

#if !PRED_DEV_TOOLS
    (void)renderer;
    // The public build shows what a player can act on and nothing else: how fast the game is
    // running, and a graph that makes a stutter visible as a spike. Draw calls, memory, physics
    // bodies and the debug toggles are questions only somebody working on the game can answer, and
    // shown to a player they read as a wall of numbers with something wrong in it somewhere. The
    // game adds the connection underneath when there is one.
    if (stats != nullptr)
    {
        ImGui::Text("%.0f FPS   %.1f ms", stats->Fps(), stats->AverageFrameMs());
        ImGui::PlotLines("##FrameHistory", stats->History().data(),
                         static_cast<int>(stats->History().size()), stats->HistoryOffset(), nullptr,
                         0.0f, 33.3f, ImVec2(220.0f, 36.0f));
    }
#else
    if (stats != nullptr)
    {
        ImGui::Text("%.0f FPS   %.1f ms", stats->Fps(), stats->AverageFrameMs());
        if (renderer != nullptr)
        {
            ImGui::SameLine();
            ImGui::TextDisabled(" CPU %.1f  GPU %.1f", stats->CpuFrameMs(), renderer->GpuFrameMs());
        }
        // (On the same line: any taller, it lay over the game's own top left.)
        ImGui::SameLine();
        ImGui::PlotLines("##FrameHistory", stats->History().data(), static_cast<int>(stats->History().size()),
                         stats->HistoryOffset(), nullptr, 0.0f, 33.3f, ImVec2(150.0f, ImGui::GetTextLineHeight()));
    }
#endif

    ImGui::End();
}

void DebugOverlay::DrawDetails() const
{
    const FrameStats* stats = m_last.stats;
    const Renderer* renderer = m_last.renderer;
    ImGui::TextDisabled("%s (%s)", BuildInfo::Label(), BuildInfo::Commit());
    if (stats != nullptr)
    {
        ImGui::SeparatorText("This frame");
        ImGui::Text("%.1f FPS   %.2f ms (last %.2f)", stats->Fps(), stats->AverageFrameMs(), stats->FrameMs());
        ImGui::Text("Processor %.2f ms", stats->CpuFrameMs());
        if (renderer != nullptr)
        {
            ImGui::Text("Graphics card %.2f ms   renderer %.2f ms", renderer->GpuFrameMs(), renderer->BgfxCpuFrameMs());
        }
        ImGui::SeparatorText("Where the processor's goes");
        // (Each a bar against the whole frame, in the order they are done: sorted by how long, they would jump about.)
        for (const FrameStats::Timing& timing : stats->SmoothedTimings())
        {
            char text[64];
            std::snprintf(text, sizeof(text), "%.2f ms", timing.milliseconds);
            ImGui::ProgressBar(static_cast<float>(timing.milliseconds) / std::max(stats->AverageFrameMs(), 0.01f),
                               ImVec2(ImGui::GetContentRegionAvail().x * 0.5f, 0.0f), text);
            ImGui::SameLine();
            ImGui::TextUnformatted(timing.name);
        }
        ImGui::Text("Fixed step %.0f Hz, %d this frame%s", m_last.fixedStepHz, m_last.fixedStepsLastFrame,
                    m_last.droppedFixedTime ? " (dropped time)" : "");
    }
    ImGui::SeparatorText("What is drawn");
    if (renderer != nullptr)
    {
        ImGui::Text("%s, %dx%d, vsync %s", renderer->BackendName(), renderer->Width(), renderer->Height(),
                    renderer->VSync() ? "on" : "off");
        if (const bgfx::Stats* drawn = renderer->Stats())
        {
            ImGui::Text("%u draws in %u views, %.0f MB on the card", drawn->numDraw, drawn->numViews,
                        static_cast<double>(drawn->gpuMemoryUsed) / (1024.0 * 1024.0));
        }
    }
    ImGui::Text("%zu things, %zu meshes, %zu triangles, %zu debug lines", m_last.entityCount, m_last.meshesDrawn,
                m_last.trianglesDrawn, m_last.debugLineCount);
    ImGui::SeparatorText("Memory and physics");
    const ProcessMemoryInfo memory = SystemInfo::QueryProcessMemory();
    ImGui::Text("%.0f MB in use, %.0f MB its own", static_cast<double>(memory.workingSetBytes) / (1024.0 * 1024.0),
                static_cast<double>(memory.privateBytes) / (1024.0 * 1024.0));
    ImGui::Text("Physics %s: %zu bodies, %zu moving, %.2f ms", m_last.physicsEnabled ? "on" : "paused",
                m_last.physicsBodies, m_last.physicsActiveBodies, m_last.physicsStepMs);
}

} // namespace pred
