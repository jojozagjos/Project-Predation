#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/World/ShipMap.h"
#include "Game/World/SitePlan.h"

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <string>
#include <vector>

namespace pred
{
struct PartBuilder;

// Kestrel Station
namespace KestrelStation
{
ModelAsset Solid();
// What is only looked at
ModelAsset Dressing();
// Where it stands on its world's own ground
void Footprint(glm::vec4& slab, std::vector<glm::vec4>& levelled, std::vector<SitePlan::Road>& roads);

// A lamp that lights the station
struct Lamp
{
    glm::vec3 at{0.0f};
    glm::vec3 direction{0.0f, -1.0f, 0.0f};
    glm::vec3 colour{1.0f};
    float intensity = 20.0f;
    float range = 15.0f;
    float inner = 60.0f;
    float outer = 90.0f;
};
std::vector<Lamp> Lamps();

// A sign: what it says, where it hangs, which way it faces
struct Sign
{
    enum class Style
    {
        Lit,     // a lit panel
        Painted, // painted on a wall
        Logo,    // the CIRRA mark, lit
        Floor    // painted on the ground
    };
    std::string id;
    std::vector<std::string> lines;
    glm::vec3 at{0.0f};
    float yaw = 0.0f;
    float width = 4.0f;
    float height = 1.0f;
    Style style = Style::Lit;
    bool dark = false;
};
// Every sign
std::vector<Sign> Signs(bool named);
// A sign's picture, at the size its texture is made
void Draw(ScreenCanvas& canvas, const Sign& sign);
// The CIRRA mark
void DrawLogo(ScreenCanvas& canvas, float x, float y, float width, float height, Rgb letters, Rgb bar);

// A hall of its to be gone into, planned with an outpost's (Outpost::Kestrel)
struct Hall
{
    glm::vec2 origin{0.0f};
    int facing = 0;
    float length = 28.0f;
    float depth = 28.0f;
    glm::vec3 colour{0.4f};
    int stand = 0;
};
std::vector<Hall> Halls();
// How high they are, and how far along each its door is
inline constexpr float kHallHigh = 7.2f;
inline constexpr float kHallDoor = 13.82f;

inline constexpr float kSlabTop = ShipSpec::kFieldGround + 0.12f;
// The way from the stair across to the street, the crossing on it, between these (z)
inline constexpr float kCrossFrom = -8.6f;
inline constexpr float kCrossTo = -5.2f;
// The ground supply the ship is plugged into, beside where its stair comes down
void Supply(PartBuilder& solid);
void LampHeads(PartBuilder& dressing, const std::vector<Lamp>& lamps, bool lit = true);

// Where people stand when the campaign begins
glm::vec3 Spawn(int player);
float SpawnYaw();

// The ship's boarding door
inline constexpr float kAirlockFrom = -7.6f;
inline constexpr float kAirlockTo = -6.2f;

} // namespace KestrelStation

} // namespace pred
