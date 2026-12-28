#pragma once

#include "Engine/Core/Background.h"

#include <chrono>
#include <future>
#include <source_location>
#include <type_traits>
#include <utility>

namespace pred
{
// While the game is loading (Application::ShowLoading)
void LoadingPulse();
// The same, from a place where work done a little at a time may stop until the next frame (SlicedWork): nothing of the
// scene's or the meshes' may be held on to over it
void LoadingRest(bool waiting = false, std::source_location where = std::source_location::current());
bool LoadingSliced();
// On the game's own thread, with nothing else keeping the picture going
bool LoadingHeld();

// What another thread is making, the game kept going meanwhile
template <typename T>
T LoadingAwait(std::future<T>& made, std::source_location where = std::source_location::current())
{
    while (made.wait_for(std::chrono::milliseconds(LoadingSliced() ? 0 : 3)) != std::future_status::ready)
    {
        LoadingRest(true, where);
    }
    return made.get();
}
// Work on another thread, out of the game's way if it is still being played
template <typename Work>
auto LoadingThread(Work work)
{
    return std::async(std::launch::async,
                      [work = std::move(work), quiet = LoadingSliced()]() mutable
                      {
                          const Background background(quiet);
                          return work();
                      });
}
template <typename Work>
auto LoadingAside(Work&& work, std::source_location where = std::source_location::current())
{
    auto made = LoadingThread(std::forward<Work>(work));
    return LoadingAwait(made, where);
}
// Set by whatever draws the loading screen, for as long as it is up
void SetLoadingPulse(void (*pulse)(void* context), void* context);
// What is called while no loading screen is up
void SetHeldPulse(void (*pulse)(void* context), void* context);

} // namespace pred
