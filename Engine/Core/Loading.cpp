#include "Engine/Core/Loading.h"

#include "Engine/Core/SlicedWork.h"

#include <thread>

namespace pred
{
namespace
{
void (*g_pulse)(void*) = nullptr;
void* g_context = nullptr;
void (*g_held)(void*) = nullptr;
void* g_heldContext = nullptr;
std::thread::id g_thread;
} // namespace

void LoadingPulse()
{
    if (std::this_thread::get_id() != g_thread || SlicedWork::Inside())
    {
        return;
    }
    if (g_pulse != nullptr)
    {
        g_pulse(g_context);
    }
    else if (g_held != nullptr)
    {
        g_held(g_heldContext);
    }
}

void LoadingRest(bool waiting, std::source_location where)
{
    SlicedWork::Rest(waiting, where);
    LoadingPulse();
}

bool LoadingSliced()
{
    return SlicedWork::Inside();
}

bool LoadingHeld()
{
    return std::this_thread::get_id() == g_thread && !SlicedWork::Inside();
}

void SetLoadingPulse(void (*pulse)(void* context), void* context)
{
    g_pulse = pulse;
    g_context = context;
    g_thread = std::this_thread::get_id();
}

void SetHeldPulse(void (*pulse)(void* context), void* context)
{
    g_held = pulse;
    g_heldContext = context;
    g_thread = std::this_thread::get_id();
}

} // namespace pred
