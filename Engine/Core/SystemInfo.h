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

// What has been asked for and not given back, in the process's heaps
struct HeapUse
{
    uint64_t heldBytes = 0;
    uint64_t committedBytes = 0;
};

class SystemInfo
{
public:
    static ProcessMemoryInfo QueryProcessMemory();
    static HeapUse QueryHeaps();
    static std::string CpuName();
    static uint64_t TotalPhysicalMemoryBytes();
    static unsigned HardwareThreads();
    // Ahead of whatever else the computer is doing
    static void PreferThisProcess();
    // The thread that calls this, ahead of the process's others
    static void PreferThisThread();
};

} // namespace pred
