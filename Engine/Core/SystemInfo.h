#pragma once

#include <cstdint>
#include <string>

namespace pred
{

struct ProcessMemoryInfo
{
    uint64_t workingSetBytes = 0;
    uint64_t privateBytes = 0;
    uint64_t peakWorkingSetBytes = 0;
};

class SystemInfo
{
public:
    static ProcessMemoryInfo QueryProcessMemory();
    static std::string CpuName();
    static uint64_t TotalPhysicalMemoryBytes();
    static unsigned HardwareThreads();
    // Ahead of whatever else the computer is doing: with every core busy (a render, a build, a scan) the game was stopped for 20 to 40 ms
    // at a time wherever it happened to be (you, 2026-12-14). Windows only.
    static void PreferThisProcess();
};

} // namespace pred
