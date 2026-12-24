#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace pred
{
// A few threads kept waiting, for work split up many times a second (ParallelFor starts its own each time)
class Workers
{
public:
    static Workers& Get();

    explicit Workers(int threads);
    ~Workers();
    Workers(const Workers&) = delete;
    Workers& operator=(const Workers&) = delete;

    // Runs `work(job)` for each job below `jobs`, on this thread and theirs, and returns once all are done
    void Run(int jobs, const std::function<void(int)>& work);

private:
    void Loop();
    bool Take(int& job);

    std::vector<std::thread> m_threads;
    std::mutex m_running;
    const std::function<void(int)>* m_work = nullptr;
    // The jobs there are in its upper half, the next to take in its lower
    std::atomic<uint64_t> m_next{0};
    std::atomic<int> m_done{0};
    std::atomic<uint32_t> m_round{0};
    std::atomic<bool> m_stop{false};
};

} // namespace pred
