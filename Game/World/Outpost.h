#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/OutpostGround.h"
#include "Game/World/OutpostProps.h"
#include "Game/World/OutpostStyle.h"
#include "Game/World/SitePlan.h"

#include <glm/vec3.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace pred
{
namespace Outpost
{
inline constexpr size_t kMaxLamps = 160;

// Where the stands the crew does business at are
enum class Stand
{
    Workshop,
    Stores,
    Shipyard
};
struct StandPlace
{
    glm::vec3 foot{0.0f};
    float yaw = 0.0f;
};
using StandPlaces = std::array<StandPlace, 3>;

struct Layout
{
    ModelAsset solid;
    ModelAsset dressing; // only looked at
    ModelAsset shell;    // a station's hull round its building, seen from outside
    // Props standing about, and what grows there
    std::vector<Standing> props;
    std::vector<KestrelStation::Lamp> lamps;
    // What the signs say
    std::vector<KestrelStation::Sign> signs;
    // Red lights high on what is tall, which flash (ShipMap)
    std::vector<glm::vec3> beacons;
    // Its roads, pads and yards, as they were laid
    OutpostGround made;
    // Where ships come down, bow to -z, the crew's own first
    struct Berth
    {
        glm::vec3 at{0.0f};
        glm::vec2 ship{0.0f}; // where the crew's stands on it
        glm::vec2 half{0.0f};
        size_t index = 0; // which it is, whoever is on it
    };
    std::vector<Berth> berths;
    // Where other ships stand at a station, each a hangar of its own
    std::vector<glm::vec3> bays;
    // What turns out on the land round it, `high` over the ground there
    struct Spinner
    {
        enum class Kind : uint8_t
        {
            Turbine,
            Radar
        };
        Kind kind = Kind::Turbine;
        glm::vec2 at{0.0f};
        float high = 0.0f;
        float yaw = 0.0f;
        float turn = 0.0f;  // where it is to begin with
        float speed = 0.0f; // degrees a second
        int blades = 3;
        float reach = 2.0f; // of what it stands on (SitePlan::Outlying)
    };
    std::vector<Spinner> spinners;
    // What there is at it and where, for outpost_find: the middle of its front, and which way that looks from it
    struct Place
    {
        std::string name;
        glm::vec2 at{0.0f};
        glm::vec2 out{0.0f, 1.0f};
        float back = 8.0f; // how far off to look at it from
        std::optional<float> under{}; // indoors, a height under its ceiling
    };
    std::vector<Place> places;
    // How far the outpost reaches
    glm::vec4 slab{0.0f};
    std::vector<glm::vec4> levelled;
    // The road in from the land and what stands out on the land round it, in the ship's frame
    std::vector<SitePlan::Road> roads;
    glm::vec2 far{0.0f}; // the gate of what is at its end, if there is anything
    std::vector<SitePlan::Outlying> outlying;
    std::vector<SitePlan::Fence> fences;
    struct Roof
    {
        glm::vec4 rect{0.0f};
        float top = 0.0f;
        bool open = false; // nothing round its sides: out of the rain under it, but not indoors
    };
    std::vector<Roof> roofs;
    // Smoke and steam rising from it (in the ship's frame)
    std::vector<glm::vec4> plumes;
    glm::vec3 windsock{0.0f};
    // Its buildings to be gone into (OutpostInteriors)
    struct Building
    {
        FacilityLayout layout;
        glm::vec4 box{0.0f};
        float floor = 0.0f;
        float roof = 0.0f;
    };
    std::vector<Building> buildings;
    // By Stand, in the ship's frame
    StandPlaces stands;
};

// The crew's ship on the pad called `berth`, at the origin
std::shared_ptr<const Layout> Generate(uint32_t seed, const glm::vec3& ground, const glm::vec3& rock, const OutpostStyle& style = OutpostStyle{}, int berth = 0);
// The owner's mark and the place's name on a board, `along` the way it reads
void NameSigns(std::vector<KestrelStation::Sign>& signs, const glm::vec3& face, const glm::vec3& along, float yaw, const glm::vec2& board, bool mark, const Rgb& plate);
// The one the crew's work starts from
constexpr uint32_t kKestrelSeed = 1201u;

} // namespace Outpost

} // namespace pred
