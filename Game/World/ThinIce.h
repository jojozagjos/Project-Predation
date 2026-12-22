#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
class SiteTerrain;
struct SitePlan;

// Where the ice on a frozen lake or sea is thin, how far each place has cracked, and what is left of it once it has gone
struct ThinIce
{
    // How thick the sound ice is, and the thin
    static constexpr float kThick = 0.32f;
    static constexpr float kThin = 0.11f;
    // How far the top of it stands over the water
    static constexpr float kFreeboard = 0.05f;

    glm::vec2 at{0.0f};
    float reach = 3.0f;           // to its furthest corner
    std::vector<glm::vec2> edge;  // the hole it leaves, convex, anticlockwise seen from over it
    float holds = 1.0f;           // how much it takes against the usual
    float strain = 0.0f;          // 0 whole, 1 gone
    bool Open() const { return strain >= 1.0f; }

    // `margin` metres in from its edge
    bool Inside(const glm::vec2& p, float margin = 0.0f) const;
    // The nearest of its edge to a place, `out` metres back from it
    glm::vec2 Bank(const glm::vec2& p, float out) const;
    // Under a load for a while (1 = somebody standing). True once as it gives way
    bool Bear(float load, float seconds);

    static std::vector<ThinIce> Plan(const SitePlan& plan, const SiteTerrain& terrain, uint32_t seed);
    // The ice sheet cut round them: what is left, and the piece out of each
    static void Cut(const MeshData& sheet, const std::vector<ThinIce>& places, MeshData& left, std::vector<MeshData>& pieces);

    // The broken edge of the sound ice, standing out over the hole
    struct Tooth
    {
        glm::vec2 edge{0.0f};
        glm::vec2 lip{0.0f};
        float thick = kThin;
    };
    std::vector<Tooth> Teeth() const;
    // Those as part of the sheet, and their faces down through its thickness
    void Fringe(MeshData& sheet) const;
    MeshData Rim(float level) const;
    // A slab of it afloat in the hole, round its own middle
    struct Slab
    {
        MeshData mesh;
        glm::vec3 at{0.0f};
        glm::vec2 lean{0.0f};
        bool sinks = false;
    };
    std::vector<Slab> Slabs(float level) const;
};

} // namespace pred
