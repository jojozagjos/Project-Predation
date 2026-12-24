#pragma once

#include "Game/World/OutpostKit.h"

#include <glm/vec2.hpp>

#include <string>
#include <vector>

namespace pred
{
// The buildings at an outpost made whole here, each gone into by an open door. Each stands with its front at v = 0, its middle at u = 0,
// and goes back from there.
namespace OutpostHalls
{
using Outpost::Works;

enum class Roof : uint8_t
{
    Gable,
    Vault,
    Monitor, // a gable with a lantern of glass along its ridge
    Lean
};
enum class Inside : uint8_t
{
    Ship,     // a small ship being seen to
    Freight,
    Garage,
    Plant,
    Count
};

// A steel hall, its big door slid open
void Hangar(Works& w, float wide, float deep, float eave, Roof roof, Inside inside, const std::string& name);
// A garden under glass, `radius` across its middle
void Dome(Works& w, float radius, const std::string& name);
// A tower with stairs up its inside to a glazed room at the top, and a walk round that
constexpr float kTowerWide = 5.4f;
constexpr float kTowerTop = 8.4f; // the room at the top, across
void Tower(Works& w, int laps, const std::string& name);
// A little one-roomed building
enum class Room : uint8_t
{
    Gate,
    Comms,
    Canteen,
    Watch, // somewhere to wait
    Count
};
void Cabin(Works& w, float wide, float deep, Room room, const std::string& name);
// An arched hut
void Hut(Works& w, float radius, float deep, bool bunks, const std::string& name);
// Pressurised modules, end to end and side by side, on legs
void Modules(Works& w, int long_, int rows, const std::string& name);

// A shell drawn from a line across it (u, y), left to right, this thick outward, from v0 back to v1
MeshData Shell(const std::vector<glm::vec2>& under, float v0, float v1, float thick);
// The end wall under such a line down to `foot`, less a gap
MeshData Gable(const std::vector<glm::vec2>& under, float foot, float v0, float v1);

} // namespace OutpostHalls
} // namespace pred
