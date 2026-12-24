#pragma once

#include "Engine/Assets/ModelAsset.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{
// The ground made at an outpost: its roads, pavements, pads, yards and the paint on them, cut to fit one another so that none lies over
// another
class OutpostGround
{
public:
    enum class Kind : uint8_t
    {
        White,
        Warning,
        Dark,
        Road,
        Kerb,
        Pavement,
        Plaza,
        Path,
        Pad,
        Apron,
        Yard,
        Gravel,
        Count
    };
    static constexpr Kind kBare = Kind::Count;
    struct Look
    {
        const char* name;
        const char* surface;
        float metres;
        float keep;
        glm::vec3 colour;
        float roughness;
        float keepsFall; // how much snow or sand is left lying on it
    };

    struct Road
    {
        std::vector<glm::vec2> line;
        float half = 5.0f;
        float pavement = 3.0f;
    };
    // The wide round end of a road to turn in
    struct Turn
    {
        glm::vec2 at{0.0f};
        float radius = 11.0f;
        float pavement = 3.0f;
    };

    std::vector<Road> roads;
    std::vector<Turn> turns;
    // The colours each kind is laid in
    glm::vec3 concrete{0.42f, 0.41f, 0.38f};
    glm::vec3 warning{0.80f, 0.62f, 0.12f};
    float worn = 1.0f; // how bright its paint still is

    // A convex piece of ground, over every piece put down after it
    void Put(Kind kind, std::vector<glm::vec2> convex);
    void Rect(Kind kind, const glm::vec4& rect);
    // A bar from one point to another
    void Bar(Kind kind, const glm::vec2& a, const glm::vec2& b, float wide);
    void Disc(Kind kind, const glm::vec2& at, float radius, int sides = 40);
    // A ring `wide`, out to `radius`
    void Ring(Kind kind, const glm::vec2& at, float radius, float wide, int sides = 40);
    // Whatever is bare in a gap no wider than `gap` between made pieces, filled; nowhere `leave` says
    void Fill(Kind kind, float gap, const std::function<bool(const glm::vec2&)>& leave = {});
    // Bars one after another along a line, `wide`, their corners round or square
    void Way(Kind kind, const std::vector<glm::vec2>& line, float wide, bool round);
    // Where the roads themselves come in the order, and the pavements beside them
    void Carriageways();
    void Pavements();

    // How far a place is from the edge of the roads, inside them negative
    float ToRoad(const glm::vec2& at) const;
    // How far the pavement goes there
    float PavementAt(const glm::vec2& at) const;
    Kind At(const glm::vec2& at) const;
    bool Made(const glm::vec2& at, float margin = 0.0f) const;
    // How high the ground stands over the slab's top
    float Height(Kind kind, const glm::vec2& at) const;
    // How much of the kerb stands here: none where a path or a drive crosses it, all of it kKerbSlope off
    float KerbLeft(const glm::vec2& at) const;

    // All of it, as meshes to stand on, its top at `top` over ground at `bare`
    void Draw(float top, float bare, ModelAsset& out);
    // The ground under it in rectangles, for the land to be laid flat
    std::vector<glm::vec4> Rects(float cell) const;
    glm::vec4 Bounds() const;
    // All of it, over the ground
    void Move(const glm::vec2& by);

    static constexpr float kKerbHigh = 0.13f;
    static constexpr float kKerbWide = 0.24f;

private:
    enum class What : uint8_t
    {
        Convex,
        Carriageway,
        Pavement
    };
    struct Piece
    {
        What what = What::Convex;
        Kind kind = Kind::Yard;
        std::vector<glm::vec2> points;
        glm::vec2 lo{0.0f};
        glm::vec2 hi{0.0f};
    };
    void Sort() const;
    const std::vector<uint32_t>* Near(const glm::vec2& at) const;
    Look LookOf(Kind kind) const;

    std::vector<Piece> m_pieces;
    // Which pieces are in each square of the ground
    mutable std::vector<std::vector<uint32_t>> m_bins;
    mutable glm::vec2 m_binLow{0.0f};
    mutable int m_binsWide = 0;
    mutable int m_binsDeep = 0;
    mutable bool m_sorted = false;
};

} // namespace pred
