#pragma once

#include "Engine/Core/Background.h"
#include "Engine/Core/Denormals.h"

#include <algorithm>
#include <cstddef>
#include <thread>
#include <vector>

namespace pred
{
// Runs `work(begin, end)` over [0, count split across the machine's cores
template <typename Work>
void ParallelFor(size_t count, Work&& work, size_t grain = 256)
{
    const size_t cores = std::max<size_t>(std::thread::hardware_concurrency(), 1);
    const size_t pieces = std::min(cores, std::max<size_t>(count / std::max<size_t>(grain, 1), 1));
    if (pieces <= 1)
    {
        work(size_t{0}, count);
        return;
    }
    const bool quiet = Background::On();
    std::vector<std::thread> threads;
    threads.reserve(pieces - 1);
    const size_t each = (count + pieces - 1) / pieces;
    for (size_t p = 1; p < pieces; ++p)
    {
        const size_t begin = p * each;
        const size_t end = std::min(count, begin + each);
        if (begin < end)
        {
            threads.emplace_back(
                [&work, begin, end, quiet]
                {
                    const Background background(quiet);
                    FlushDenormals();
                    work(begin, end);
                });
        }
    }
    work(size_t{0}, std::min(count, each));
    for (std::thread& thread : threads)
    {
        thread.join();
    }
}

} // namespace pred
