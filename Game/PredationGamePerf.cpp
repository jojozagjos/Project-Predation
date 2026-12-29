// What a frame costs, averaged and logged

#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Engine/Debug/FrameStats.h"

#include <bgfx/bgfx.h>

#include <algorithm>

namespace pred
{
void PredationGame::RegisterPerfCommands()
{
#if PRED_DEV_TOOLS
    Console& console = m_app->GetConsole();
    console.RegisterCommand("perf_report", "Average the frame's timings over some frames and log them: perf_report [frames] [plain: without timing the card view by view, which costs a little itself]",
                            [this](const std::vector<std::string>& args)
                            {
                                m_perfFramesLeft = args.size() >= 2 ? std::max(std::atoi(args[1].c_str()), 1) : 300;
                                m_perfFrames = 0;
                                m_perfTimings.clear();
                                m_perfTimingsWorst.clear();
                                m_perfGpuViews.clear();
                                m_perfFrameTimes.clear();
                                m_perfGpuTimes.clear();
                                m_perfGpuWorst.clear();
                                m_perfGpuWorstFrame = 0.0;
                                m_app->GetRenderer().SetProfiling(args.size() < 3 || args[2] != "plain");
                                m_perfHandOver = m_perfHandIdle = 0.0;
                                m_perfFrameMs = m_perfWorstMs = m_perfGpuMs = m_perfDraws = 0.0;
                            });
#endif
}

void PredationGame::UpdatePerfReport()
{
    if (m_perfFramesLeft <= 0)
    {
        return;
    }
    const FrameStats& stats = FrameStats::Instance();
    for (const FrameStats::Timing& timing : stats.Timings())
    {
        m_perfTimings[timing.name] += timing.milliseconds;
        double& worst = m_perfTimingsWorst[timing.name];
        worst = std::max(worst, timing.milliseconds);
    }
    m_perfFrameMs += stats.FrameMs();
    m_perfFrameTimes.push_back(static_cast<float>(stats.FrameMs()));
    m_perfWorstMs = std::max(m_perfWorstMs, static_cast<double>(stats.FrameMs()));
    if (const bgfx::Stats* gpu = m_app->GetRenderer().Stats())
    {
        m_perfDraws += gpu->numDraw;
        if (gpu->cpuTimerFreq > 0)
        {
            m_perfHandOver += 1000.0 * static_cast<double>(gpu->cpuTimeEnd - gpu->cpuTimeBegin) / static_cast<double>(gpu->cpuTimerFreq);
            m_perfHandIdle += 1000.0 * static_cast<double>(gpu->waitSubmit) / static_cast<double>(gpu->cpuTimerFreq);
        }
        if (gpu->gpuTimerFreq > 0)
        {
            const double frameGpu = 1000.0 * static_cast<double>(gpu->gpuTimeEnd - gpu->gpuTimeBegin) / static_cast<double>(gpu->gpuTimerFreq);
            m_perfGpuMs += frameGpu;
            m_perfGpuTimes.push_back(static_cast<float>(frameGpu));
            m_perfGpuWorstFrame = std::max(m_perfGpuWorstFrame, frameGpu);
            std::map<std::string, double> thisFrame;
            // By view, as far as the GPU says
            for (uint16_t v = 0; v < gpu->numViews; ++v)
            {
                const bgfx::ViewStats& view = gpu->viewStats[v];
                const bgfx::ViewId id = view.view;
                const char* group = id == Renderer::kViewSunShadow                                             ? "sun shadow"
                                    : id == Renderer::kViewSunNearShadow                                       ? "sun shadow near"
                                    : id == Renderer::kViewSunFarShadow                                        ? "sun shadow far"
                                    : id == Renderer::kViewSkyShadow                                           ? "sky shadow"
                                    : id == Renderer::kViewSpotShadow                                          ? "torch shadow"
                                    : id == Renderer::kViewReflectionSky || id == Renderer::kViewReflection    ? "reflection"
                                    : id == Renderer::kViewDepth                                               ? "world depth"
                                    : id == Renderer::kViewMain                                                ? "world"
                                    : id == Renderer::kViewSky                                                 ? "sky"
                                    : id == Renderer::kViewSkyBodies                                           ? "globe, bodies"
                                    : id == Renderer::kViewTranslucent                                         ? "water, sprites"
                                    : id >= Renderer::kViewPostFirst && id < Renderer::kViewAdaptFirst         ? "glow"
                                    : id >= Renderer::kViewAdaptFirst && id < Renderer::kViewOcclusionFirst    ? "adapting"
                                    : id >= Renderer::kViewOcclusionFirst && id < Renderer::kViewPost          ? "occlusion"
                                    : id == Renderer::kViewPost                                                ? "finish"
                                    : id >= Renderer::kViewLampShadowFirst && id < Renderer::kViewOffscreenFirst ? "lamp shadows"
                                    : id == Renderer::kViewStorm || id == Renderer::kViewStormSmooth || id == Renderer::kViewStorm + 1             ? "clouds, storm"
                                    : id == Renderer::kViewSolid                                               ? "solid copy"
                                    : id == Renderer::kViewResolve                                             ? "air and light over it"
                                    : id == Renderer::kViewResolve + 1                                         ? "smoothing"
                                    : id == Renderer::kViewDecals                                              ? "marks"
                                    : id == Renderer::kViewUI                                                  ? "interface"
                                                                                                               : "other";
                const double ms = 1000.0 * static_cast<double>(view.gpuTimeEnd - view.gpuTimeBegin) / static_cast<double>(gpu->gpuTimerFreq);
                thisFrame[group] += ms;
            }
            for (const auto& [group, ms] : thisFrame)
            {
                m_perfGpuWorst[group] = std::max(m_perfGpuWorst[group], ms);
                m_perfGpuViews[group].push_back(static_cast<float>(ms));
            }
        }
    }
    ++m_perfFrames;
    if (--m_perfFramesLeft > 0)
    {
        return;
    }
    const double n = std::max(m_perfFrames, 1);
    // Far up a run of times, shortest first
    const auto at = [](std::vector<float>& times, double share)
    {
        if (times.empty())
        {
            return 0.0;
        }
        std::sort(times.begin(), times.end());
        return static_cast<double>(times[std::min(static_cast<size_t>(static_cast<double>(times.size()) * share), times.size() - 1)]);
    };
    const double middle = at(m_perfFrameTimes, 0.5);
    const double slowest = at(m_perfFrameTimes, 0.99);
    PRED_LOG_INFO(Gameplay, "perf middle frame {:.2f} ms ({:.0f} fps), slowest hundredth {:.2f} ms ({:.0f} fps); GPU middle {:.2f} ms", middle,
                  1000.0 / std::max(middle, 1.0e-3), slowest, 1000.0 / std::max(slowest, 1.0e-3), at(m_perfGpuTimes, 0.5));
    PRED_LOG_INFO(Gameplay, "perf over {} frames: {:.2f} ms a frame ({:.0f} fps), worst {:.1f} ms; GPU {:.2f} ms; {:.0f} draw calls",
                  m_perfFrames, m_perfFrameMs / n, 1000.0 * n / std::max(m_perfFrameMs, 1.0e-3), m_perfWorstMs, m_perfGpuMs / n,
                  m_perfDraws / n);
    PRED_LOG_INFO(Gameplay, "perf   handed to the card in {:.2f} ms on its own thread, which waited {:.2f} ms for the game", m_perfHandOver / n, m_perfHandIdle / n);
    for (const auto& [name, total] : m_perfTimings)
    {
        PRED_LOG_INFO(Gameplay, "perf   {:<26} {:.2f} ms, worst {:.1f} ms", name, total / n, m_perfTimingsWorst[name]);
    }
    for (auto& [group, times] : m_perfGpuViews)
    {
        PRED_LOG_INFO(Gameplay, "perf   GPU {:<20} {:.2f} ms, worst {:.1f} ms", group, at(times, 0.5), m_perfGpuWorst[group]);
    }
    PRED_LOG_INFO(Gameplay, "perf   GPU worst frame {:.1f} ms", m_perfGpuWorstFrame);
    m_app->GetRenderer().SetProfiling(false);
    size_t lamps = m_scene.GetEnvironment().sceneLights.size();
    size_t entities = m_scene.EntityCount();
    PRED_LOG_INFO(Gameplay, "perf   {} lamps gathered, {} entities", lamps, entities);
    const SceneRenderer::ClusterStats& clusters = m_app->GetSceneRenderer().LastClusterStats();
    PRED_LOG_INFO(Gameplay, "perf   clusters: {} lamps, {} references, busiest cell {}{}", clusters.lights, clusters.references,
                  clusters.busiestCell, clusters.truncated ? ", SOME LEFT OUT" : "");
}
} // namespace pred
