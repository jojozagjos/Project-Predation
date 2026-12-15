#pragma once

#include "Engine/Scene/Scene.h"

#include <bgfx/bgfx.h>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
class MeshLibrary;

class LampShadows
{
public:
    // Six square tiles per lamp, this many texels a side, in an atlas this many tiles across
    static constexpr uint16_t kTileSize = 256;
    static constexpr uint16_t kTilesAcross = 16;
    static constexpr uint16_t kAtlasSize = kTileSize * kTilesAcross;
    static constexpr int kSlots = (kTilesAcross * kTilesAcross) / 6;
    // How many lamps are drawn in a frame at most, and so how many views that takes
    static constexpr int kLampsPerFrame = 8;
    static constexpr int kViewsNeeded = kLampsPerFrame * 6;

    bool Init(bgfx::ProgramHandle depthProgram);
    void Shutdown();
    bool Ready() const { return bgfx::isValid(m_frameBuffer); }
    bgfx::TextureHandle Texture() const { return m_texture; }

    // Chooses which lamps have shadows, from the lights in the scene with a shadow key
    void Update(const std::vector<PunctualLight>& lights, const glm::vec3& focus, const glm::vec3& forward, bgfx::ViewId firstView,
                const Scene& scene, const MeshLibrary& meshes);

    // The slot a lamp's shadow is in, or -1 while it has none ready
    int SlotFor(uint32_t key) const;
    // Draw again every lamp that could see anything within `radius` of `at`
    void Invalidate(const glm::vec3& at, float radius);
    void InvalidateAll();

    // x = one tile's width in texture coordinates, y = tiles across
    glm::vec4 Params() const;

private:
    struct Slot
    {
        uint32_t key = 0;
        glm::vec3 position{0.0f};
        float range = 0.0f;
        uint64_t drawnFrame = 0;
        uint64_t lastFrame = 0; // drawn, the last time
        uint64_t usedFrame = 0;
        bool drawn = false;
        // Wants drawing again
        bool dirty = false;
        uint32_t faces = 0x3F; // which of its six want it, a bit each
    };
    // Draws the faces it wants drawn, into as many views from `firstView`
    int Draw(int slot, bgfx::ViewId firstView, const Scene& scene, const MeshLibrary& meshes);

    std::vector<Slot> m_slots;
    bgfx::FrameBufferHandle m_frameBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_texture = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRange = BGFX_INVALID_HANDLE;
    uint64_t m_frame = 1;
};

// The six faces, in the order their tiles are laid out
glm::vec3 LampFaceForward(int face);
glm::vec3 LampFaceUp(int face);

} // namespace pred
