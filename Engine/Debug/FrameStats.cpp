#include "Engine/Debug/FrameStats.h"

#include <algorithm>
#include <numeric>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#endif

namespace pred
{
ThreadClock::Passed ThreadClock::Lap()
{
    Passed passed;
    const auto now = std::chrono::steady_clock::now();
    passed.milliseconds = std::chrono::duration<double, std::milli>(now - m_last).count();
    m_last = now;
#ifdef _WIN32
    ULONG64 run = 0;
    QueryThreadCycleTime(GetCurrentThread(), &run);
    const uint64_t ticks = __rdtsc();
    const double share = ticks > m_lastTicks ? static_cast<double>(run - m_lastRun) / static_cast<double>(ticks - m_lastTicks) : 1.0;
    passed.idle = passed.milliseconds * std::clamp(1.0 - share, 0.0, 1.0);
    m_lastTicks = ticks;
    m_lastRun = run;
#endif
    return passed;
}

FrameStats& FrameStats::Instance()
{
    static FrameStats stats;
    return stats;
}

void FrameStats::BeginFrame()
{
    const auto now = Clock::now();
    if (m_hasPrevious)
    {
        m_lastFrameMs = static_cast<float>(std::chrono::duration<double, std::milli>(now - m_previousFrameStart).count());
        m_history[static_cast<size_t>(m_historyIndex)] = m_lastFrameMs;
        m_historyIndex = (m_historyIndex + 1) % static_cast<int>(m_history.size());
    }
    m_previousFrameStart = now;
    m_frameStart = now;
    m_hasPrevious = true;
    // Last frame's timings, one row a name however many times it ran
    m_previousTimings.resize(m_names.size());
    for (Timing& timing : m_previousTimings)
    {
        timing.milliseconds = timing.idle = 0.0;
    }
    for (const Timing& timing : m_currentTimings)
    {
        auto row = m_rows.find(timing.name);
        if (row == m_rows.end())
        {
            const size_t at = static_cast<size_t>(std::find(m_names.begin(), m_names.end(), timing.name) - m_names.begin());
            if (at == m_names.size())
            {
                m_names.emplace_back(timing.name);
                m_smoothed.push_back(0.0);
                m_previousTimings.emplace_back();
            }
            row = m_rows.emplace(timing.name, at).first;
        }
        m_previousTimings[row->second].milliseconds += timing.milliseconds;
        m_previousTimings[row->second].idle += timing.idle;
    }
    for (size_t i = 0; i < m_names.size(); ++i)
    {
        m_previousTimings[i].name = m_names[i].c_str();
        m_smoothed[i] += (m_previousTimings[i].milliseconds - m_smoothed[i]) * 0.1;
    }
    m_currentTimings.clear();
    ++m_frameIndex;
}

void FrameStats::EndFrame()
{
    m_lastCpuMs = static_cast<float>(std::chrono::duration<double, std::milli>(Clock::now() - m_frameStart).count());
}

std::vector<FrameStats::Timing> FrameStats::SmoothedTimings() const
{
    std::vector<Timing> smoothed;
    for (size_t i = 0; i < m_names.size(); ++i)
    {
        smoothed.push_back({m_names[i].c_str(), m_smoothed[i]});
    }
    return smoothed;
}

void FrameStats::AddTiming(const char* name, const ThreadClock::Passed& passed)
{
    m_currentTimings.push_back({name, passed.milliseconds, passed.idle});
}

float FrameStats::AverageFrameMs() const
{
    const size_t window = 60;
    double sum = 0.0;
    size_t count = 0;
    for (size_t i = 0; i < window && i < m_history.size(); ++i)
    {
        const int index = (m_historyIndex - 1 - static_cast<int>(i) + static_cast<int>(m_history.size()) * 2) %
                          static_cast<int>(m_history.size());
        const float value = m_history[static_cast<size_t>(index)];
        if (value > 0.0f)
        {
            sum += value;
            ++count;
        }
    }
    return count > 0 ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f;
}

float FrameStats::Fps() const
{
    const float average = AverageFrameMs();
    return average > 0.0f ? 1000.0f / average : 0.0f;
}

} // namespace pred
