#pragma once

#include <chrono>
#include <exception>
#include <functional>
#include <source_location>
#include <string>
#include <vector>

namespace pred
{
// Long work done a little at a time on the thread that starts it. It has a stack of its own, and stops wherever it calls
// LoadingRest() once its time for the frame is up
class SlicedWork
{
public:
    SlicedWork() = default;
    ~SlicedWork();
    SlicedWork(const SlicedWork&) = delete;
    SlicedWork& operator=(const SlicedWork&) = delete;

    void Start(std::function<void()> work);
    bool Running() const { return m_running; }
    // On with it for about this long
    void Step(double milliseconds);
    // The rest of it at once
    void Finish();
    // The longest it has gone without stopping, in milliseconds
    double Longest() const { return m_longest; }

    // From inside the work: true if there is any going on here a little at a time
    static bool Inside();
    // Stops here until the next step if its time is up, or straight away if it has only to wait
    static void Rest(bool waiting, std::source_location where);
    // The longest runs with no place to stop in them, and where they were, the worst first
    std::string Slowest() const;

private:
    static void __stdcall Entry(void* self);
    void Resume();

    std::function<void()> m_work;
    std::exception_ptr m_failed;
    std::chrono::steady_clock::time_point m_since;
    struct Run
    {
        double milliseconds = 0.0;
        std::source_location from;
        std::source_location to;
    };
    std::vector<Run> m_runs;
    std::chrono::steady_clock::time_point m_restedAt;
    std::source_location m_rested;
    double m_budget = 0.0;
    double m_longest = 0.0;
    void* m_fiber = nullptr;
    bool m_running = false;
    bool m_whole = false;
};

} // namespace pred
