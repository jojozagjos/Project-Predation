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
    // A graphics card, by its maker's and its own number (0 for the largest there is)
    struct GraphicsCard
    {
        std::string name;
        uint64_t memory = 0; // its own, in bytes
        bool asked = false;
    };
    static GraphicsCard Graphics(uint32_t vendor, uint32_t device);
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
