#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Core/Math.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace pred
{
// What has been pressed into soft ground, drawn into a map of how deep round the eye.
// The map wraps: it stays where it is in the world and only its far edge is drawn anew as the eye moves.
// Red and green are the near map, blue and alpha the far one: metres up from the ground, and how pressed it is.
class GroundMarks
{
public:
    enum class Shape : uint8_t
    {
        Boot,
        Tyre,   // a stretch of track, its lugs by `phase`
        Paw,    // a pad and its toes
        Pad,    // round
        Drag,   // a groove
        Block,  // something flat laid down
        Crater, // thrown out all round
        Sole    // what came down on it, as it is underneath (Under)
    };
    struct Mark
    {
        Shape shape = Shape::Boot;
        bool left = false;
        uint8_t toes = 4;
        uint8_t owner = 255; // whose foot it was
        glm::vec2 at{0.0f};             // x and z
        glm::vec2 way{0.0f, -1.0f};     // which way it points
        glm::vec2 half{0.05f, 0.15f};   // across it and along it
        float depth = 0.02f;
        float phase = 0.0f;
        // By a clock that runs with the weather, which is what fills it in
        double made = 0.0;
        double lasts = 600.0;
        double when = 0.0; // and by the ordinary one
        uint32_t stamp = 0; // a sole's own shape
        // Of what is pressed out of it, how much is heaped up round it, the rest packed down under it
        float moves = 0.3f;
        float steep = 2.5f; // how steep its sides stand
        float fallen = 0.0f; // pressed only into what had come down, and how much of that there was
        float spare = 0.0f; // how many square metres of it to a metre of its edge, worked out from its size if none is given
    };

    static constexpr int kSize = 2048;       // texels across the map
    static constexpr int kTile = 64;         // and across what is drawn at once
    static constexpr int kTiles = kSize / kTile;
    static constexpr float kNear = 0.0125f;  // metres a texel
    static constexpr float kFar = 0.05f;
    static constexpr float kDeepest = 0.34f;
    static constexpr size_t kMost = 24000;

    void Leave(const Mark& mark);
    // Where a body's skin comes down to the ground within `reach` of a place: a mark as deep as given, in the shape of the underside of
    // it. False where none of it does
    bool Under(const std::vector<MeshVertex>& skin, const std::vector<uint32_t>& triangles, const Transform& placed, const glm::vec3& at, float reach, float depth, Mark& out, bool keep = false,
               float moves = 0.3f, float steep = 2.5f);
    // All of them, for other ground
    void Clear();
    // How much of what has come down still lies: what was pressed into it goes with it
    void SetFallen(float share);
    size_t Count() const { return m_live; }

    // Draws what is due round the eye, a few tiles at a time, each given with its corner in the map
    using Give = std::function<void(int x, int y, const uint16_t* texels)>;
    void Update(const glm::vec3& eye, double now, const Give& give);
    // Whether there is anything in the map to be drawn with
    bool Any() const { return m_filled > 0; }

    // How much of a mark is left, 1 to 0
    float Fresh(const Mark& mark, double now) const;
    // How far up (or down) the ground is pressed at a place by what lies there now
    float HeightAt(const glm::vec2& at, double now) const;
    // The newest mark within reach of a place left since a time, for whatever follows a trail
    const Mark* Newest(const glm::vec2& at, float reach, double since, const std::function<bool(const Mark&)>& wanted) const;

private:
    struct Sample
    {
        float down = 0.0f;
        float up = 0.0f;
        float pressed = 0.0f;
    };
    struct Kept
    {
        Mark mark;
        uint32_t serial = 0;
    };
    struct Entry
    {
        uint32_t slot = 0;
        uint32_t serial = 0;
    };
    struct Tile
    {
        glm::ivec2 where{INT32_MIN}; // which of the world's tiles lies here
        bool due = false;
        bool filled = false;
        double drawn = 0.0;
    };

    // How far each square of a sole goes down (over half) or lies from its edge (under half), that in halves of its width
    static constexpr int kStamp = 96;
    static constexpr uint32_t kStamps = 1000;
    using Stamp = std::array<uint16_t, static_cast<size_t>(kStamp) * kStamp>;
    std::vector<Stamp> m_stamps;
    uint32_t m_stamped = 0;
    // Those kept for as long as the ground is, told by the top bit
    static constexpr uint32_t kKeptStamp = 0x80000000u;
    std::vector<Stamp> m_keptStamps;

    void Press(const Mark& mark, const glm::vec2& at, float texel, float fresh, Sample& sample) const;
    static glm::vec2 Reach(const Mark& mark);
    // The heap round it: how high, and how far out it runs
    static glm::vec2 Heap(float depth, float moves, float spare);
    void Touch(const Mark& mark);
    void Gather(const glm::vec2& low, const glm::vec2& high, double now, std::vector<const Mark*>& out) const;
    void Draw(int level, int tile, double now, const Give& give);

    std::vector<Kept> m_marks;
    size_t m_next = 0;
    size_t m_live = 0;
    uint32_t m_serial = 1;
    // By squares of ground
    std::unordered_map<uint64_t, std::vector<Entry>> m_cells;
    std::array<std::array<Tile, kTiles * kTiles>, 2> m_tiles{};
    std::vector<uint16_t> m_texels;
    int m_filled = 0;
    float m_fallen = 0.0f;
    float m_fallenDrawn = 0.0f;
};

} // namespace pred
