#pragma once

#include <cstddef>

namespace pred
{

class Renderer;
class FrameStats;

// The F3 overlay: in the corner, how fast the game is running; the rest -- what each part of a frame takes, memory, the renderer --
// asked for by the F3 menu's Speed tab.
class DebugOverlay
{
public:
    struct Info
    {
        const Renderer* renderer = nullptr;
        const FrameStats* stats = nullptr;
        int fixedStepsLastFrame = 0;
        double fixedStepHz = 60.0;
        bool droppedFixedTime = false;
        size_t entityCount = 0;
        size_t debugLineCount = 0;
        size_t meshesDrawn = 0;
        size_t trianglesDrawn = 0;
        size_t physicsBodies = 0;
        size_t physicsActiveBodies = 0;
        double physicsStepMs = 0.0;
        bool physicsEnabled = true;
    };

    void Draw(const Info& info);
    // Everything else about the frame last drawn, into whatever window is open.
    void DrawDetails() const;

private:
    Info m_last;
};

} // namespace pred
