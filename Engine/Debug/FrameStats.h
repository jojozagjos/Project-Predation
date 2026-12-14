#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace pred
{

// Lightweight per-frame timing used by the F3 overlay. Tracy replaces the
// detailed view later; this stays as the always-available in-game summary.
class FrameStats
{
public:
    struct Timing
    {
        const char* name;
        double milliseconds;
    };

    static FrameStats& Instance();

    void BeginFrame();
    void EndFrame();
    void AddTiming(const char* name, double milliseconds);

    float FrameMs() const { return m_lastFrameMs; }
    float AverageFrameMs() const;
    float Fps() const;
    float CpuFrameMs() const { return m_lastCpuMs; }
    uint64_t FrameIndex() const { return m_frameIndex; }

    const std::vector<float>& History() const { return m_history; }
    int HistoryOffset() const { return m_historyIndex; }
    // Last frame's, a row a name, the same rows every frame.
    const std::vector<Timing>& Timings() const { return m_previousTimings; }
    // The same, eased over a few dozen frames, for reading off the overlay.
    std::vector<Timing> SmoothedTimings() const;

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point m_frameStart{};
    Clock::time_point m_previousFrameStart{};
    bool m_hasPrevious = false;
    float m_lastFrameMs = 0.0f;
    float m_lastCpuMs = 0.0f;
    uint64_t m_frameIndex = 0;
    std::vector<float> m_history = std::vector<float>(240, 0.0f);
    int m_historyIndex = 0;
    std::vector<Timing> m_currentTimings;
    std::vector<Timing> m_previousTimings;
    std::vector<std::string> m_names;
    std::vector<double> m_smoothed;
};

// A long function's parts one after another: each Mark is the time since the last, under that name.
class LapTimer
{
public:
    LapTimer() : m_last(std::chrono::steady_clock::now()) {}
    void Mark(const char* name)
    {
        const auto now = std::chrono::steady_clock::now();
        if (name != nullptr)
        {
            FrameStats::Instance().AddTiming(name, std::chrono::duration<double, std::milli>(now - m_last).count());
        }
        m_last = now;
    }

private:
    std::chrono::steady_clock::time_point m_last;
};

class ScopedTimer
{
public:
    explicit ScopedTimer(const char* name) : m_name(name), m_start(std::chrono::steady_clock::now()) {}
    ~ScopedTimer()
    {
        const auto end = std::chrono::steady_clock::now();
        FrameStats::Instance().AddTiming(m_name, std::chrono::duration<double, std::milli>(end - m_start).count());
    }

private:
    const char* m_name;
    std::chrono::steady_clock::time_point m_start;
};

} // namespace pred

#define PRED_CONCAT_INNER(a, b) a##b
#define PRED_CONCAT(a, b) PRED_CONCAT_INNER(a, b)
#define PRED_PROFILE_SCOPE(name) ::pred::ScopedTimer PRED_CONCAT(predScopedTimer_, __LINE__)(name)
