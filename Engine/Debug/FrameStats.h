#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
// How long has passed, and how much of that this thread was running
class ThreadClock
{
public:
    ThreadClock() { Lap(); }
    struct Passed
    {
        double milliseconds = 0.0;
        double idle = 0.0;
    };
    Passed Lap();

private:
    std::chrono::steady_clock::time_point m_last{};
    uint64_t m_lastTicks = 0;
    uint64_t m_lastRun = 0;
};

// Lightweight per-frame timing used by the F3 overlay
class FrameStats
{
public:
    struct Timing
    {
        const char* name;
        double milliseconds;
        double idle = 0.0; // of that, not running: waiting, or put aside for another thread
    };

    static FrameStats& Instance();

    void BeginFrame();
    void EndFrame();
    void AddTiming(const char* name, const ThreadClock::Passed& passed);

    float FrameMs() const { return m_lastFrameMs; }
    float AverageFrameMs() const;
    float Fps() const;
    float CpuFrameMs() const { return m_lastCpuMs; }
    uint64_t FrameIndex() const { return m_frameIndex; }

    const std::vector<float>& History() const { return m_history; }
    int HistoryOffset() const { return m_historyIndex; }
    // Last frame's, a row a name, the same rows every frame
    const std::vector<Timing>& Timings() const { return m_previousTimings; }
    // The same, eased over a few dozen frames, for reading off the overlay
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
    std::unordered_map<const char*, size_t> m_rows; // by the literal itself, not what it says
    std::vector<double> m_smoothed;
};

// A long function's parts one after another
class LapTimer
{
public:
    void Mark(const char* name)
    {
        const ThreadClock::Passed passed = m_clock.Lap();
        if (name != nullptr)
        {
            FrameStats::Instance().AddTiming(name, passed);
        }
    }

private:
    ThreadClock m_clock;
};

class ScopedTimer
{
public:
    explicit ScopedTimer(const char* name) : m_name(name) {}
    ~ScopedTimer()
    {
        FrameStats::Instance().AddTiming(m_name, m_clock.Lap());
    }

private:
    const char* m_name;
    ThreadClock m_clock;
};

} // namespace pred

#define PRED_CONCAT_INNER(a, b) a##b
#define PRED_CONCAT(a, b) PRED_CONCAT_INNER(a, b)
#define PRED_PROFILE_SCOPE(name) ::pred::ScopedTimer PRED_CONCAT(predScopedTimer_, __LINE__)(name)
