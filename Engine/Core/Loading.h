#pragma once

namespace pred
{

// While the game is loading (Application::ShowLoading), long work calls this now and then so the loading screen keeps
// moving -- its dots walking, its line filling -- rather than standing still until the next step and jumping: another
// frame of it is drawn when one is due. With no loading screen up (a site built in the middle of play) the last picture is
// shown again instead, now and then: see Renderer::ShowAgain for why it must be. Only from the thread that set it (the main one).
void LoadingPulse();
// Set by whatever draws the loading screen, for as long as it is up (null: taken down).
void SetLoadingPulse(void (*pulse)(void* context), void* context);
// What is called while no loading screen is up.
void SetHeldPulse(void (*pulse)(void* context), void* context);

} // namespace pred
