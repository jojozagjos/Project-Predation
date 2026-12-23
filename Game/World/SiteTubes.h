#pragma once

#include "Game/World/SitePlan.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace pred
{
class LevelLights;
class MapBuilder;
class MeshLibrary;
class PhysicsWorld;
class Scene;

// The insulated tubes joined on between a site's buildings: round, hooped, with ports to see out of
namespace SiteTubes
{
constexpr float kRadius = 1.5f; // inside
constexpr float kMiddle = 1.1f; // up from its floor
constexpr float kShell = 0.12f;
constexpr float kBend = 1.85f; // of its elbows
// Over all of it
constexpr float kTop = kMiddle + kRadius + kShell;

struct Into
{
    Scene& scene;
    MeshLibrary& meshes;
    PhysicsWorld& physics;
    MapBuilder& builder;
    LevelLights* lights;
};

// The open ones: a corrugated roof on steel posts over a paved way
constexpr float kOpenHalf = 1.3f;  // of the paving
constexpr float kOpenUnder = 2.85f; // under its roof
// What is inside each closed one is added to `insides`. Stood on legs down to `ground`, where that is given
void Build(const Into& into, const std::vector<SitePlan::Tube>& tubes, uint32_t seed, const std::function<float(float, float)>& ground,
           std::vector<std::pair<glm::vec3, glm::vec3>>& insides);
} // namespace SiteTubes
} // namespace pred
