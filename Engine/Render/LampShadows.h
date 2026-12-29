#pragma once

#include "Engine/Scene/Scene.h"

#include <bgfx/bgfx.h>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace pred
{
class MeshLibrary;

class LampShadows
{
public:
    // Six square tiles per lamp. The nearest lamps have fine ones in the left half of the atlas (fs_mesh knows the layout),
    // and every lamp a coarse one in the right, so that none loses its shadow for being far off
    static constexpr uint16_t kHalf = 4096;
    static constexpr uint16_t kFineTile = 256;
    static constexpr uint16_t kCoarseTile = 128;
    static constexpr int kFineSlots = (kHalf / kFineTile) * (kHalf / kFineTile) / 6;
    static constexpr int kCoarseSlots = (kHalf / kCoarseTile) * (kHalf / kCoarseTile) / 6;
    static constexpr int kSlots = kFineSlots + kCoarseSlots;
    // How many lamps are drawn in a frame at most, and so how many views that takes
    static constexpr int kLampsPerFrame = 8;
    static constexpr int kViewsNeeded = kLampsPerFrame * 6;

    bool Init(bgfx::ProgramHandle depthProgram);
    void Shutdown();
    bool Ready() const { return bgfx::isValid(m_frameBuffer); }
    bgfx::TextureHandle Texture() const { return m_texture; }

    // Chooses which lamps have shadows, from the lights in the scene with a shadow key
    void Update(const std::vector<PunctualLight>& lights, const glm::vec3& focus, bgfx::ViewId firstView,
                const Scene& scene, const MeshLibrary& meshes);

    // The slot a lamp's shadow is in, the fine one where it has it, or -1 while it has none ready
    int SlotFor(uint32_t key) const;
    // Draw again every lamp that could see anything within `radius` of `at`
    void Invalidate(const glm::vec3& at, float radius);

    // x = how many slots are fine ones, y = whether textures start at the bottom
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
        // A narrow beam's one face looks down it, this wide; nought for a lamp that shines all round
        glm::vec3 way{0.0f, -1.0f, 0.0f};
        float wide = 0.0f;
        float allFrom = 0.0f;
    };
    // A slot for this lamp among the fine or the coarse ones, or -1 with none to spare
    int Take(const PunctualLight& light, bool fine);
    static void Aim(Slot& slot, const PunctualLight& light);
    // Draws the faces it wants drawn, into as many views from `firstView`
    int Draw(int slot, bgfx::ViewId firstView, int lamp);

    // What one of this frame's lamps might see
    struct Reached
    {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        glm::vec3 centre{0.0f};
        float radius = 0.0f;
        float scale = 1.0f;
        int lamp = 0;
    };
    void Gather(const Scene& scene, const MeshLibrary& meshes);

    std::vector<Slot> m_slots;
    std::vector<int> m_drawing; // the slots drawn this frame
    std::vector<std::vector<Reached>> m_reached;
    std::unordered_map<uint32_t, std::array<int, 2>> m_slotsOf; // by key: its fine slot and its coarse one, -1 for none
    bgfx::FrameBufferHandle m_frameBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_texture = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRange = BGFX_INVALID_HANDLE;
    uint64_t m_frame = 1;
};

// The six faces, in the order their tiles are laid out
glm::vec3 LampFaceForward(int face);
glm::vec3 LampFaceUp(int face);
// The tangent of half a beam narrow enough for one face of its own (fs_mesh the same), or nought
float LampBeamWide(const PunctualLight& light);

} // namespace pred
