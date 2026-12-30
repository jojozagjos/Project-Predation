#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
// The universe a campaign is played in

// A small, fully specified random sequence (SplitMix64)
class UniverseRandom
{
public:
    explicit UniverseRandom(uint64_t seed) : m_state(seed) {}
    uint64_t Next();
    float Unit(); // [0, 1
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    int Int(int low, int high); // [low, high]
    bool Chance(float p) { return Unit() < p; }

private:
    uint64_t m_state;
};

// Mixes numbers into one well-spread seed
uint64_t MixSeed(uint64_t a, uint64_t b);

// What a planet can be (universe.json)

// Something a planet has one of, picked by weight
struct TraitEntry
{
    std::string id;
    std::string name;
    float weight = 1.0f;
};

struct BiomeDef : TraitEntry
{
    // How warm the ground is, in degrees Celsius
    glm::vec2 temperature{-273.0f, 1000.0f};
    // What else goes with it, by weight
    std::map<std::string, float> atmospheres;
    std::map<std::string, float> terrains;
    std::map<std::string, float> weathers;
    // How it looks from space
    glm::vec3 groundA{0.5f};
    glm::vec3 groundB{0.4f};
    glm::vec3 ocean{0.1f, 0.2f, 0.35f};
    glm::vec2 oceanAmount{0.0f, 0.0f};
    glm::vec2 ice{0.0f, 0.0f};
    glm::vec2 clouds{0.0f, 0.3f};
    glm::vec3 cloudColor{0.95f, 0.96f, 1.0f};
    // A gas giant
    bool gas = false;
    // On the ground, landed
    std::string surface;
    // The one its slopes show where they are too steep for anything to lie on (rock, mostly)
    std::string steepSurface;
    // A second ground set laid across the first in patches
    std::string blendSurface;
    glm::vec3 blendColour{0.5f};
    float blendShare = 0.0f;
    glm::vec3 siteGround{0.6f};
    glm::vec3 siteRock{0.35f};
    glm::vec3 siteFog{0.03f};
};

struct AtmosphereDef : TraitEntry
{
    // How much air there is to see
    float thickness = 0.5f;
    glm::vec3 color{0.35f, 0.55f, 0.95f};
    float visibility = 1.0f;
    // Degrees it adds to the ground's warmth
    float warming = 0.0f;
    bool breathable = false;
};

struct TerrainDef : TraitEntry
{
    // How rough the ground is landed on, 0 flat to 1 broken, for the landing region to build
    float roughness = 0.3f;
};

struct WeatherDef : TraitEntry
{
    // What falls
    std::string particles = "none";
    float intensity = 0.0f;
    float visibility = 1.0f;
    glm::vec2 wind{0.0f, 5.0f};
};

struct CivilizationDef : TraitEntry
{
    // Whether people are there now, keep records of it, and run services there
    bool inhabited = false;
    bool records = false;
    bool services = false;
    std::map<std::string, float> regions;
};

struct SpecialDef : TraitEntry
{
    // How likely any one planet is to have it
    float chance = 0.05f;
    // Only on planets of these biomes
    std::vector<std::string> biomes;
    bool needsAir = false;
    bool onMoons = true;
};

struct StarDef : TraitEntry
{
    glm::vec3 color{1.0f, 0.95f, 0.85f};
    // How bright, against the Sun, and how big it is drawn
    glm::vec2 luminosity{1.0f, 1.0f};
    float radius = 1.0f;
    glm::ivec2 planets{3, 7};
};

// Who runs an outpost (universe.json "owners")
struct OwnerDef : TraitEntry
{
    std::string map;
    bool mark = false;
    bool standard = false;
    bool operatorNumber = false;
    bool abandoned = false;
    float lit = 1.0f;
    std::string operations = "OPERATIONS";
    std::vector<std::string> blocks;
    std::vector<std::string> sheds;
    std::vector<std::string> habitats;
    std::vector<std::string> tanks;
    std::string comms = "COMMS";
    std::map<std::string, float> uses;
};

struct RegionKindDef : TraitEntry
{
    // Whether one is on the charts before anybody has been (otherwise it is found)
    bool charted = false;
    bool ship = false;
    // Out in space by itself, a body of its own
    bool space = false;
    // Of those: how likely a system has one, how likely where people live, how many every home system has, and how many keep by a planet
    glm::vec2 chance{0.0f};
    int atHome = 0;
    float near = 0.0f;
    // What it is called on the charts
    std::vector<std::string> designations;
    // What the orbit scan marks it as, and its one-line read
    std::string category;
    std::string read;
    // The other, where the place's mission is the other way round
    std::string readOther;
};

class UniverseData
{
public:
    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);
    // A small built-in set, for tests and for when the file is missing
    void UseDefaults();
    bool Empty() const { return biomes.empty(); }

    const BiomeDef* Biome(const std::string& id) const;
    const AtmosphereDef* Atmosphere(const std::string& id) const;
    const TerrainDef* Terrain(const std::string& id) const;
    const WeatherDef* Weather(const std::string& id) const;
    const CivilizationDef* Civilization(const std::string& id) const;
    const SpecialDef* Special(const std::string& id) const;
    const RegionKindDef* RegionKind(const std::string& id) const;
    const OwnerDef* Owner(const std::string& id) const;

    std::vector<BiomeDef> biomes;
    std::vector<AtmosphereDef> atmospheres;
    std::vector<TerrainDef> terrains;
    std::vector<WeatherDef> weathers;
    std::vector<CivilizationDef> civilizations;
    std::vector<SpecialDef> specials;
    std::vector<StarDef> stars;
    std::vector<RegionKindDef> regionKinds;
    std::vector<OwnerDef> owners;
    // What systems are called
    std::vector<std::string> catalogues{"KEPLER"};
    glm::ivec2 catalogueNumbers{10, 999};
    // Moons: a designation of their own, a prefix and a number ("LV-426")
    std::vector<std::string> moonCatalogues{"LV"};
    glm::ivec2 moonNumbers{100, 999};
    // The organism's signs in the land (Signs), where a creature lives or has passed (SiteFauna)
    float signFullDistance = 90.0f;
    float signRhythm = 47.0f;
    // The hub on the home world
    std::string homeHubName = "KESTREL STATION";
    // The home system is the same in every campaign, whatever its seed
    uint64_t homeSeed = 736153239;
    // The home world itself (Kestrel's), made like Earth
    std::string homeBiome = "temperate";
    float homeTemperature = 2.0f;
    float homeRadius = 1.0f;
    std::string homeWeather = "clear";
    std::string homeTerrain = "rolling";
    // Areas put on it besides its own, for the first contracts
    struct HomeArea
    {
        std::string kind;
        std::string designation;
        glm::vec2 latLon{0.0f};
        uint32_t seed = 1;
    };
    std::vector<HomeArea> homeAreas;
    // Region designations
    std::map<std::string, std::vector<std::string>> regionAreas;
};

// A universe

struct SystemId
{
    int16_t x = 0;
    int16_t y = 0;
    int16_t z = 0;
    uint8_t index = 0;

    uint64_t Packed() const;
    static SystemId Unpack(uint64_t packed);
    bool operator==(const SystemId& other) const = default;
    bool operator<(const SystemId& other) const { return Packed() < other.Packed(); }
};

// A place to land
struct LandingRegion
{
    uint32_t seed = 0;
    std::string kind;
    std::string designation;
    glm::vec2 latLon{0.0f};
    bool charted = false; // on the charts from the start
    // An outpost's
    std::string owner;
    int operatorNumber = 0;
};

enum class BodyKind : uint8_t
{
    Planet,
    Moon,
    Station // or a ship adrift: round its star, or keeping by a planet (its parent)
};

// A planet or a moon
struct Body
{
    uint16_t index = 0;
    BodyKind kind = BodyKind::Planet;
    int parent = -1;
    std::string name;  // "KEPLER-91 IV"
    uint64_t seed = 0;
    // Its orbit: how far out, how long a turn takes, where in it it was at the clock's zero (radians)
    float orbit = 1.0f;
    float period = 600.0f;
    float phase = 0.0f;
    float inclination = 0.0f;
    // How big it is, in Earth radii, how fast it turns (seconds a day) and its axis's tilt (radians)
    float radius = 1.0f;
    float day = 300.0f;
    float tilt = 0.0f;
    float temperature = 0.0f; // degrees Celsius at the ground, typical
    // What it is (ids into the data), and how it looks from space
    std::string biome;
    std::string atmosphere;
    std::string terrain;
    std::string weather;
    std::string civilization;
    std::vector<std::string> specials;
    glm::vec3 groundA{0.5f};
    glm::vec3 groundB{0.4f};
    glm::vec3 ocean{0.1f, 0.2f, 0.35f};
    float oceanAmount = 0.0f;
    float ice = 0.0f;
    float clouds = 0.0f;
    glm::vec3 cloudColor{1.0f};
    glm::vec3 airColor{0.35f, 0.55f, 0.95f};
    float air = 0.0f;
    bool gas = false;
    // Rings: inside and outside, in the body's radii
    glm::vec2 rings{0.0f};
    glm::vec3 ringColor{0.7f, 0.66f, 0.6f};
    std::vector<LandingRegion> regions;

    bool Landable() const { return !gas && kind != BodyKind::Station; }
    bool HasSpecial(const std::string& id) const;
};

// The one great thing to be seen far off from some systems. Only to look at
struct SkySight
{
    // As sky_sights.sh numbers them
    enum class Kind : uint8_t
    {
        None,
        BlackHole,
        Pulsar,
        Shell, // a burst star's
        Galaxy,
        Cluster
    };
    static constexpr int kKinds = 6;
    static const char* Name(Kind kind);
    // As the charts call it
    static const char* Title(Kind kind);
    // Of a system by its seed
    static SkySight Of(uint64_t seed);
    static SkySight Make(Kind kind, uint64_t seed);

    Kind kind = Kind::None;
    glm::vec3 towards{0.0f, 0.0f, -1.0f}; // among the stars
    float size = 0.0f;                     // radians
    float turn = 0.0f;
    float own = 0.0f;
};

struct StarSystem
{
    SystemId id;
    uint64_t seed = 0;
    std::string name;      // "KEPLER-91"
    glm::vec3 galaxy{0.0f}; // where it is in the galaxy, in light years
    std::string star;       // a StarDef id
    glm::vec3 starColor{1.0f};
    float luminosity = 1.0f;
    float starRadius = 1.0f;
    // A second star, in about one system in five
    std::string companion;
    glm::vec3 companionColor{1.0f};
    float companionLuminosity = 0.0f;
    float companionRadius = 0.0f;
    float companionApart = 0.0f;
    float companionPeriod = 0.0f;
    float companionPhase = 0.0f;
    bool HasCompanion() const { return !companion.empty(); }
    glm::vec3 CompanionAt(double time) const;
    bool ClosePair() const { return HasCompanion() && companionApart < 1.0f; }
    // How much of a close pair's light is the second star's, and the colour of the two together
    float SecondShare() const { return ClosePair() ? companionLuminosity / (luminosity > 1.0e-4f ? luminosity : 1.0e-4f) : 0.0f; }
    glm::vec3 LightColor() const { return starColor * (1.0f - SecondShare()) + companionColor * SecondShare(); }
    std::vector<Body> bodies;
    // The settled world with a hub, and the hub's place among its landing regions, or -1
    int hub = -1;
    int hubRegion = -1;

    const Body* Find(int index) const { return index >= 0 && index < static_cast<int>(bodies.size()) ? &bodies[static_cast<size_t>(index)] : nullptr; }
    // Where a body is at `time` on the campaign's clock, in astronomical units from the star
    glm::vec3 Position(int index, double time) const;
    // The same in double precision
    glm::dvec3 PositionD(int index, double time) const;
    // How high the star stands over a place on a body at `time`
    float SunHeight(int index, const glm::vec2& latLon, double time) const;
    // Which way the star is from a body at `time`, in the body's own frame
    glm::vec3 SunOver(int index, double time, float* spin = nullptr) const;
    // Any direction in the system, in that same frame
    glm::vec3 Over(int index, const glm::vec3& direction, double time) const;
    // The other way
    glm::vec3 FromOver(int index, const glm::vec3& direction, double time) const;
};

// What a system is from far off, without working all of it out
struct SystemGlance
{
    SystemId id;
    std::string name;
    std::string star;
    glm::vec3 starColor{1.0f};
    float luminosity = 1.0f;
    glm::vec3 position{0.0f};
};

// A place in the universe
struct Place
{
    uint64_t system = 0;
    int body = -1;
    bool operator==(const Place& other) const = default;
};

class Universe
{
public:
    // Galaxy cells are this many light years a side
    static constexpr float kCellSize = 12.0f;

    void Reset(uint64_t seed, const UniverseData* data);
    uint64_t Seed() const { return m_seed; }
    const UniverseData* Data() const { return m_data; }

    // The system a campaign starts in
    SystemId Home() const { return SystemId{}; }
    const StarSystem* System(SystemId id);
    // A system from far off
    const SystemGlance& Glance(SystemId id);
    const StarSystem* System(uint64_t packed) { return System(SystemId::Unpack(packed)); }
    // Every system within `lightYears` of a point, nearest first
    std::vector<SystemId> Near(const glm::vec3& at, float lightYears);
    // How many systems this cell of the galaxy holds, and where (without working them out)
    int SystemsInCell(int x, int y, int z) const;
    glm::vec3 SystemPosition(SystemId id) const;

    // Built fresh, without the cache
    static StarSystem Generate(uint64_t universeSeed, SystemId id, const UniverseData& data);

private:
    uint64_t m_seed = 0;
    const UniverseData* m_data = nullptr;
    std::map<uint64_t, std::unique_ptr<StarSystem>> m_systems;
    std::map<uint64_t, SystemGlance> m_glances;
};

// A planet's name and number
std::string RomanNumeral(int value);

} // namespace pred
