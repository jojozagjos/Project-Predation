#include "Engine/Core/SlicedWork.h"

#include <algorithm>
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

void SlicedWork::Rest(bool waiting)
{
    if (Inside() && (waiting || Since(t_inside->m_since) >= t_inside->m_budget))
    {
        SwitchToFiber(t_home);
    }
}

} // namespace pred
