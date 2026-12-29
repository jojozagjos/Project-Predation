#include "Engine/Core/SystemInfo.h"

#include <algorithm>
#include <array>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <dxgi.h>
#include <psapi.h>
#else
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#endif

namespace pred
{
SystemInfo::GraphicsCard SystemInfo::Graphics(uint32_t vendor, uint32_t device)
{
    GraphicsCard best;
    best.asked = true;
#ifdef _WIN32
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
    {
        return best;
    }
    bool matched = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0)
        {
            const bool same = desc.VendorId == vendor && desc.DeviceId == device;
            if ((same && !matched) || (same == matched && desc.DedicatedVideoMemory > best.memory))
            {
                matched = matched || same;
                best.memory = desc.DedicatedVideoMemory;
                char name[256] = {};
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name) - 1, nullptr, nullptr);
                best.name = name;
            }
        }
        adapter->Release();
    }
    factory->Release();
#else
    (void)vendor;
    (void)device;
#endif
    return best;
}

void SystemInfo::PreferThisProcess()
{
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
#endif
}

void SystemInfo::PreferThisThread()
{
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
#endif
}

HeapUse SystemInfo::QueryHeaps()
{
    HeapUse use;
#ifdef _WIN32
    std::array<HANDLE, 128> heaps{};
    const DWORD count = GetProcessHeaps(static_cast<DWORD>(heaps.size()), heaps.data());
    for (DWORD i = 0; i < std::min<DWORD>(count, static_cast<DWORD>(heaps.size())); ++i)
    {
        HEAP_SUMMARY summary{};
        summary.cb = sizeof(summary);
        if (HeapSummary(heaps[i], 0, &summary))
        {
            use.heldBytes += summary.cbAllocated;
            use.committedBytes += summary.cbCommitted;
        }
    }
#endif
    return use;
}

ProcessMemoryInfo SystemInfo::QueryProcessMemory()
{
    ProcessMemoryInfo info;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof(counters)))
    {
        info.workingSetBytes = counters.WorkingSetSize;
        info.privateBytes = counters.PrivateUsage;
        info.peakWorkingSetBytes = counters.PeakWorkingSetSize;
    }
#else
    // Linux keeps the same numbers in a text file, in kilobytes
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line))
    {
        const auto kilobytes = [&](const char* key, uint64_t& out)
        {
            const size_t length = std::strlen(key);
            if (line.compare(0, length, key) != 0)
            {
                return;
            }
            out = static_cast<uint64_t>(std::strtoull(line.c_str() + length, nullptr, 10)) * 1024ull;
        };
        kilobytes("VmRSS:", info.workingSetBytes);
        kilobytes("VmHWM:", info.peakWorkingSetBytes);
        kilobytes("VmData:", info.privateBytes);
    }
#endif
    return info;
}

std::string SystemInfo::CpuName()
{
#ifdef _WIN32
    HKEY key = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) ==
        ERROR_SUCCESS)
    {
        char buffer[256] = {};
        DWORD size = sizeof(buffer);
        DWORD type = 0;
        const LONG status = RegQueryValueExA(key, "ProcessorNameString", nullptr, &type,
                                             reinterpret_cast<LPBYTE>(buffer), &size);
        RegCloseKey(key);
        if (status == ERROR_SUCCESS && type == REG_SZ)
        {
            return std::string(buffer);
        }
    }
#else
    std::ifstream info("/proc/cpuinfo");
    std::string line;
    while (std::getline(info, line))
    {
        for (const char* key : {"model name", "Hardware", "Model"})
        {
            if (line.compare(0, std::strlen(key), key) != 0)
            {
                continue;
            }
            const size_t colon = line.find(':');
            if (colon == std::string::npos)
            {
                continue;
            }
            const size_t start = line.find_first_not_of(" \t", colon + 1);
            if (start != std::string::npos)
            {
                return line.substr(start);
            }
        }
    }
#endif
    return "unknown";
}

uint64_t SystemInfo::TotalPhysicalMemoryBytes()
{
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status))
    {
        return status.ullTotalPhys;
    }
#else
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long pageSize = sysconf(_SC_PAGE_SIZE);
    if (pages > 0 && pageSize > 0)
    {
        return static_cast<uint64_t>(pages) * static_cast<uint64_t>(pageSize);
    }
#endif
    return 0;
}

unsigned SystemInfo::HardwareThreads()
{
    return std::thread::hardware_concurrency();
}

} // namespace pred
