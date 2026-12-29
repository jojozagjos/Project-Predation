#include "Engine/Core/Workers.h"

#include "Engine/Core/Denormals.h"
#include "Engine/Core/SystemInfo.h"

#include <algorithm>
#include <immintrin.h>

namespace pred
{
Workers& Workers::Get()
{
    static Workers workers(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2 - 1, 0, 5));
    return workers;
}

Workers::Workers(int threads)
{
    for (int i = 0; i < threads; ++i)
    {
        m_threads.emplace_back([this] { Loop(); });
    }
}

Workers::~Workers()
{
    m_stop = true;
    m_round.fetch_add(1);
    m_round.notify_all();
    for (std::thread& thread : m_threads)
    {
        thread.join();
    }
}

bool Workers::Take(int& job)
{
    uint64_t now = m_next.load(std::memory_order_acquire);
    while (static_cast<uint32_t>(now) < static_cast<uint32_t>(now >> 32))
    {
        if (m_next.compare_exchange_weak(now, now + 1, std::memory_order_acq_rel, std::memory_order_acquire))
        {
            job = static_cast<int>(static_cast<uint32_t>(now));
            return true;
        }
    }
    return false;
}

void Workers::Loop()
{
    FlushDenormals();
    // A frame waits for them
    SystemInfo::PreferThisThread();
    while (true)
    {
        const uint32_t round = m_round.load(std::memory_order_acquire);
        if (m_stop)
        {
            return;
        }
        int job = 0;
        while (Take(job))
        {
            // Read before: once the last is done the next lot may be on its way
            const uint32_t all = static_cast<uint32_t>(m_next.load(std::memory_order_relaxed) >> 32);
            (*m_work)(job);
            if (static_cast<uint32_t>(m_done.fetch_add(1, std::memory_order_release)) + 1u >= all)
            {
                m_done.notify_all();
            }
        }
        m_round.wait(round, std::memory_order_acquire);
    }
}

void Workers::Run(int jobs, const std::function<void(int)>& work)
{
    // One lot at a time: a second asker does its own
    const std::unique_lock<std::mutex> only(m_running, std::try_to_lock);
    if (!only.owns_lock() || jobs <= 1 || m_threads.empty())
    {
        for (int job = 0; job < jobs; ++job)
        {
            work(job);
        }
        return;
    }
    m_work = &work;
    m_done.store(0, std::memory_order_relaxed);
    m_next.store(static_cast<uint64_t>(jobs) << 32, std::memory_order_release);
    m_round.fetch_add(1, std::memory_order_release);
    m_round.notify_all();
    int job = 0;
    while (Take(job))
    {
        work(job);
        m_done.fetch_add(1, std::memory_order_release);
    }
    // Never yielding: that gives this core to any other program for a whole turn of its own
    int spins = 0;
    for (int done = m_done.load(std::memory_order_acquire); done < jobs; done = m_done.load(std::memory_order_acquire))
    {
        if (++spins < 4000)
        {
            _mm_pause();
            continue;
        }
        m_done.wait(done, std::memory_order_acquire);
    }
}

} // namespace pred
