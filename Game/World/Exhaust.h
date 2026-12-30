#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
class Scene;
class VehicleProp;

// What a ship's jets throw out behind them
namespace Exhaust
{
struct Jet
{
    glm::vec3 at{0.0f};  // the middle of its mouth
    glm::vec3 out{0.0f, 0.0f, 1.0f};
    float radius = 0.5f;
};

struct Look
{
    glm::vec3 core{1.0f, 1.25f, 1.7f};
    glm::vec3 edge{0.18f, 0.38f, 1.0f};
    float reach = 9.0f; // how long it is at full burn, against the jet's radius
    float air = 0.0f;   // 0 in the empty of space, 1 where there is air to smoke in
    glm::vec3 smoke{0.3f};
    float ground = -1.0e9f; // how high the ground under it is, for one blowing down
};

// Lights every part of it named so by how hard it burns
void Light(Scene& scene, const VehicleProp& prop, const char* glow, float burn);
// Its jets that are in sight, each by the lit part in its mouth. `out` in its own frame.
std::vector<Jet> Jets(const Scene& scene, const VehicleProp& prop, const char* glow, const glm::vec3& out);
void Plume(const Jet& jet, const Look& look, float burn, double seconds, std::vector<Sprite>& sprites);
} // namespace Exhaust

} // namespace pred
