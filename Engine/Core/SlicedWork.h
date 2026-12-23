#pragma once

#include <chrono>
#include <exception>
#include <functional>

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
    static void Rest(bool waiting);

private:
    static void __stdcall Entry(void* self);
    void Resume();

    std::function<void()> m_work;
    std::exception_ptr m_failed;
    std::chrono::steady_clock::time_point m_since;
    double m_budget = 0.0;
    double m_longest = 0.0;
    void* m_fiber = nullptr;
    bool m_running = false;
    bool m_whole = false;
};

} // namespace pred
