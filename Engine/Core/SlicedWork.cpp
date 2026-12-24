#include "Engine/Core/SlicedWork.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace pred
{
namespace
{
constexpr SIZE_T kStack = 8u * 1024u * 1024u;

thread_local SlicedWork* t_inside = nullptr;
thread_local void* t_home = nullptr;

double Since(std::chrono::steady_clock::time_point then)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - then).count();
}
} // namespace

SlicedWork::~SlicedWork()
{
    if (m_fiber != nullptr)
    {
        DeleteFiber(m_fiber);
    }
}

void SlicedWork::Start(std::function<void()> work)
{
    Finish();
    m_work = std::move(work);
    m_failed = nullptr;
    m_longest = 0.0;
    m_runs.clear();
    m_rested = std::source_location::current();
    m_running = true;
    if (t_home == nullptr)
    {
        t_home = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    }
    m_fiber = t_home != nullptr ? CreateFiberEx(64u * 1024u, kStack, FIBER_FLAG_FLOAT_SWITCH, &SlicedWork::Entry, this) : nullptr;
    if (m_fiber == nullptr)
    {
        // No stack to be had for it: all at once
        m_running = false;
        std::exchange(m_work, nullptr)();
    }
}

void __stdcall SlicedWork::Entry(void* self)
{
    auto* work = static_cast<SlicedWork*>(self);
    try
    {
        work->m_work();
    }
    catch (...)
    {
        work->m_failed = std::current_exception();
    }
    work->m_running = false;
    SwitchToFiber(t_home);
}

void SlicedWork::Resume()
{
    m_since = std::chrono::steady_clock::now();
    m_restedAt = m_since;
    t_inside = this;
    SwitchToFiber(m_fiber);
    t_inside = nullptr;
    if (!m_whole)
    {
        m_longest = std::max(m_longest, Since(m_since));
    }
    if (!m_running)
    {
        DeleteFiber(std::exchange(m_fiber, nullptr));
        m_work = nullptr;
        if (m_failed)
        {
            std::rethrow_exception(std::exchange(m_failed, nullptr));
        }
    }
}

void SlicedWork::Step(double milliseconds)
{
    if (m_running && t_inside == nullptr)
    {
        m_budget = milliseconds;
        m_whole = false;
        Resume();
    }
}

void SlicedWork::Finish()
{
    if (m_running && t_inside == nullptr)
    {
        m_whole = true;
        Resume();
        m_whole = false;
    }
}

bool SlicedWork::Inside()
{
    return t_inside != nullptr && !t_inside->m_whole;
}

std::string SlicedWork::Slowest() const
{
    const auto name = [](const std::source_location& where)
    {
        const char* file = std::strrchr(where.file_name(), '\\');
        return std::string(file != nullptr ? file + 1 : where.file_name()) + ":" + std::to_string(where.line());
    };
    std::string said;
    for (const Run& run : m_runs)
    {
        char ms[24];
        std::snprintf(ms, sizeof(ms), "%.0f ms ", run.milliseconds);
        said += (said.empty() ? "" : ", ") + std::string(ms) + name(run.from) + " to " + name(run.to);
    }
    return said;
}

void SlicedWork::Rest(bool waiting, std::source_location where)
{
    if (Inside())
    {
        SlicedWork& work = *t_inside;
        const double took = Since(work.m_restedAt);
        if (took > 3.0)
        {
            const auto same = std::find_if(work.m_runs.begin(), work.m_runs.end(), [&](const Run& run)
                                           { return run.from.line() == work.m_rested.line() && run.to.line() == where.line(); });
            if (same == work.m_runs.end())
            {
                work.m_runs.push_back({took, work.m_rested, where});
            }
            else
            {
                same->milliseconds = std::max(same->milliseconds, took);
            }
            std::sort(work.m_runs.begin(), work.m_runs.end(), [](const Run& a, const Run& b) { return a.milliseconds > b.milliseconds; });
            work.m_runs.resize(std::min<size_t>(work.m_runs.size(), 16));
        }
        work.m_rested = where;
        work.m_restedAt = std::chrono::steady_clock::now();
    }
    if (Inside() && (waiting || Since(t_inside->m_since) >= t_inside->m_budget))
    {
        SwitchToFiber(t_home);
    }
}

} // namespace pred
