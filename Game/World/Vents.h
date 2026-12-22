#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Render/SpriteRenderer.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
struct Environment;
struct SitePlan;
class SiteTerrain;

// Vents in the ground where a world is still alive under it
namespace Vents
{
struct Vent
{
    glm::vec3 at{0.0f}; // its mouth, on the ground
    float strength = 1.0f;
    float every = 0.0f; // a geyser: seconds from one going up to the next, 0 for one that only steams
    float first = 0.0f;
};

// A geyser going up: coming to the boil, then blowing
constexpr float kBoil = 4.0f;
constexpr float kBlow = 9.0f;
struct Blow
{
    float boil = 0.0f; // 0 to 1
    float jet = 0.0f;  // how high of its full height
    float age = 0.0f;  // seconds since it began to boil
    int round = 0;
};
Blow Blowing(const Vent& vent, double clock);
float JetHeight(const Vent& vent);
float JetReach(const Vent& vent);

// Whether a world has them, and what they breathe
bool Has(const std::string& biome);

// Where they are on a site of that world
std::vector<Vent> Plan(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain);

// The mound of one, in the world (no transform), painted for the world's rock material
MeshData Mound(const Vent& vent, const std::string& biome, uint32_t seed, const SiteTerrain& terrain);

// The water a geyser throws up, and its steam
void Jets(const std::vector<Vent>& vents, double clock, const glm::vec3& wind, const Environment& light, const glm::vec3& eye, std::vector<Sprite>& out);

void Plumes(const std::vector<Vent>& vents, const std::string& biome, double seconds, const glm::vec3& wind, const Environment& light,
            const glm::vec3& eye, std::vector<Sprite>& out);
// The same for any plumes, their own colour and how thick
void Plumes(const std::vector<Vent>& vents, const glm::vec3& own, float thick, double seconds, const glm::vec3& wind, const Environment& light,
            const glm::vec3& eye, std::vector<Sprite>& out);

} // namespace Vents

} // namespace pred
