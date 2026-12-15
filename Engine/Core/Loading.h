#pragma once

namespace pred
{
// While the game is loading (Application::ShowLoading)
void LoadingPulse();
// Set by whatever draws the loading screen, for as long as it is up
void SetLoadingPulse(void (*pulse)(void* context), void* context);
// What is called while no loading screen is up
void SetHeldPulse(void (*pulse)(void* context), void* context);

} // namespace pred
