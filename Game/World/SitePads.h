#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pred
{

class MapBuilder;
struct Material;

// A site's landing pad (Phase 10B, 16): what it is besides the place a shuttle stands -- its outline, the decks built on to it higher
// or lower than it and the stairs between them, their rails, and the machines and cargo that stand about on it all. No two sites'
// the same, each the same for everybody by its seed.
//
// In its own terms: the shuttle in the middle, z the way its ramp comes down, x across that, y up from the ground (a pad on land) or
// from its deck's top (one standing in the sea). Where the shuttle stands, and the way off its ramp, are always left clear.
namespace SitePads
{

constexpr float kTop = 0.1f;       // a pad on land, over the ground
constexpr float kRampFoot = 11.0f; // out along z, where the ramp's foot comes down

// A deck built on to the pad: its corners and the height of its top.
struct Deck
{
    glm::vec2 lo{0.0f};
    glm::vec2 hi{0.0f};
    float top = 0.0f;
};

// Stairs: the middle of their lowest step's front edge, the way they go up (one of the four ways), and from how high to how high.
struct Stair
{
    glm::vec2 foot{0.0f};
    glm::vec2 up{0.0f, 1.0f};
    float width = 1.6f;
    float low = 0.0f;
    float high = 1.0f;

    int Steps() const;
    float Length() const; // along the ground, foot to top
};

// A rail along a deck's edge.
struct Rail
{
    glm::vec2 a{0.0f};
    glm::vec2 b{0.0f};
    float y = 0.0f;
};

// Something standing on it: a model (PropKit: outside.py), its foot and the way its front faces.
struct Prop
{
    std::string model;
    glm::vec2 at{0.0f};
    float y = 0.0f;
    float yaw = 0.0f;
};

// A ladder up a deck's side out of the water: its foot of the edge, the way out from it, and the deck's top there.
struct Climb
{
    glm::vec2 edge{0.0f};
    glm::vec2 out{0.0f, 1.0f};
    float top = 0.0f;
};

struct Layout
{
    std::vector<glm::vec2> outline; // the pad's own slab, round it (convex); none for one in the sea (SiteMap::BuildPontoon)
    glm::vec2 half{7.0f};           // and half its size each way
    std::vector<Deck> decks;
    std::vector<Stair> stairs;
    std::vector<Rail> rails;
    std::vector<Prop> props;
    std::vector<glm::vec2> lamps; // low lamps round its edge
    std::vector<Climb> climbs;

    // Whether something `radius` round at `at` would stand on it or against what is built on to it.
    bool Covers(const glm::vec2& at, float radius) const;
};

// The pad of a site on land. `free(at, radius)`: whether nothing else of the site's stands there, in the pad's own terms.
Layout Plan(uint32_t seed, const std::function<bool(const glm::vec2&, float)>& free);

// What is built on to the square platform of a site on the sea's floor, `halfDeck` its half and `sea` how far the sea is under its top.
Layout PlanAtSea(uint32_t seed, float halfDeck, float sea);

struct Materials
{
    const Material& slab;
    const Material& deck;
    const Material& steel;
    const Material& paint; // marked on it
    const Material& lens;  // a lamp's, lit
};

// Built, felt all of it: `origin` the middle of it at its own y 0, `along` its z. `legs`: how far down the posts of the decks built on go (under y 0).
void Build(const Layout& layout, const glm::vec3& origin, const glm::vec2& along, float legs, MapBuilder& builder, const Materials& materials);

} // namespace SitePads

} // namespace pred
