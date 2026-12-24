#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/OutpostGround.h"
#include "Game/World/OutpostStyle.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
namespace Outpost
{
class Random
{
public:
    explicit Random(uint64_t seed) : m_state(seed) {}
    uint64_t Next()
    {
        uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float Unit() { return static_cast<float>(Next() >> 40) / static_cast<float>(1ull << 24); }
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    int Int(int low, int high) { return low + static_cast<int>(Next() % static_cast<uint64_t>(high - low + 1)); }
    bool Chance(float p) { return Unit() < p; }

private:
    uint64_t m_state;
};

struct Layout;

// What a thing out at an outpost is made of
enum class Finish : uint8_t
{
    Panel,    // the outpost's own paint
    PanelDark,
    Trim,
    Warning,
    White,
    Steel,
    DarkSteel,
    Rust,
    Concrete,
    ConcreteDark,
    Shell,    // a pressurised module's skin
    Roofing,
    Grate,
    Rubber,
    Wood,
    Soil,
    Rock,
    Glass,
    GlassDark,
    Lit,      // a lamp or a lit window
    LitRed,
    LitBlue,
    Orange,
    Red,
    Blue,
    Green
};

// Puts what is built at an outpost into its layout, all of it in one outpost's colours
struct Kit
{
    Layout& out;
    OutpostGround& ground;
    const OutpostStyle& style;
    Random& random;
    glm::vec3 panel{0.46f, 0.46f, 0.44f};
    glm::vec3 trim{0.17f, 0.18f, 0.19f};
    glm::vec3 warning{0.80f, 0.62f, 0.12f};
    glm::vec3 concrete{0.42f, 0.41f, 0.38f};
    Rgb plate{32, 35, 38}; // its signs
    float top = 0.0f;  // the made ground's top, in the ship's frame
    int count = 0;

    ModelPart Part(Finish finish) const;
    // Whether a lamp still works
    bool Lit(float often = 1.0f);
};

// One place in it, about a frame of its own: u to the right, v to the back, y up, its front facing -v
struct Works
{
    Kit& kit;
    glm::vec2 origin{0.0f};
    float yaw = 0.0f; // degrees about up
    float base = 0.0f; // over the ground

    glm::vec3 At(float u, float y, float v) const;
    glm::vec2 Ground(float u, float v) const;
    // A way in it, out in the world
    glm::vec3 Way(const glm::vec3& way) const;

    // Solid unless told otherwise
    void Box(Finish finish, const glm::vec3& lo, const glm::vec3& hi, bool solid = true);
    // Turned about its own middle, in degrees: about up, then tipped about x and rolled about z
    void Turned(Finish finish, const glm::vec3& centre, const glm::vec3& size, const glm::vec3& turn, bool solid = true);
    // Upright, its foot at `foot`
    void Round(Finish finish, const glm::vec3& foot, float diameter, float high, bool solid = true);
    // From one point to another
    void Rod(Finish finish, const glm::vec3& a, const glm::vec3& b, float diameter, bool solid = false);
    void Beam(Finish finish, const glm::vec3& a, const glm::vec3& b, float wide, float deep, bool solid = false);
    void Ball(Finish finish, const glm::vec3& at, float diameter);
    // Along a line, bent round its corners `bend` out
    void Pipe(Finish finish, const std::vector<glm::vec3>& line, float diameter, float bend, bool solid = false);
    // A bolted joint round a pipe, along `way`
    void Flange(const glm::vec3& at, const glm::vec3& way, float diameter);
    // Lamps on a cable hung from one point to another
    void Strand(const glm::vec3& a, const glm::vec3& b, float sag, float apart = 1.1f);
    // Shaped, its corners in this frame
    void Mesh(Finish finish, MeshData mesh, bool solid = false);
    // A fence from one point to another, seen from its -z side, with a gate of so wide at its end. No post at the end
    void FenceRun(const glm::vec3& a, const glm::vec3& b, const std::string& kind = "fence_mid_", float gate = 0.0f);
    // Turned and moved into place, and painted
    void Mesh(Finish finish, const MeshData& mesh, const glm::mat4& place, bool solid, const glm::vec3* colour = nullptr);
    // Only bumped into
    void Bump(const glm::vec3& lo, const glm::vec3& hi);

    // A hole in a wall from `from` to `to` along it and from `low` to `high`, with glass in it or not
    struct Gap
    {
        float from = 0.0f;
        float to = 1.0f;
        float low = 0.0f;
        float high = 2.3f;
        bool glass = false;
        bool frame = true;
    };
    // A wall `thick` from `a` to `b` on the ground, square to the frame, its outside in one finish and its inside in another
    void Wall(Finish outside, Finish inside, const glm::vec2& a, const glm::vec2& b, float y0, float y1, float thick, const std::vector<Gap>& gaps = {}, float inward = 1.0f);
    // Steps up along +v from (u, v), each `wide`, to `high`, rails either side
    void Stair(float u, float v, float wide, float low, float high, bool rails = true, float way = 1.0f);
    void Rail(const glm::vec3& a, const glm::vec3& b, bool solid = true);
    void Ladder(const glm::vec3& foot, float high, const glm::vec3& out);

    // One of the props that furnish the buildings (PropKit)
    void Prop(const std::string& name, const glm::vec3& at, float turn = 0.0f, bool solid = true);
    // What is kept on one of its shelves or benches
    void Stock(const std::string& name, const glm::vec3& at, float turn);
    void Grow(const std::string& name, const glm::vec3& at, float size);
    void Container(const glm::vec3& at, float turn, const glm::vec3& colour, float length = 6.06f);
    // The same with its doors open and nothing in it, to walk into
    void OpenContainer(const glm::vec3& at, float turn, const glm::vec3& colour, float length = 12.19f);
    // A vehicle or anything else modelled whole, solid as it is shaped where `solid` says so
    void Whole(const ModelAsset& model, const glm::vec3& at, float turn, const std::string& prefix, const std::vector<std::string>& solid);
    // The shuttle as others have it, its ramp down or shut
    void Shuttle(const glm::vec3& at, float turn, bool open);
    // One of the vehicles (Assets/Models/Props/vehicles.glb), its front to -v
    void Vehicle(const std::string& name, const glm::vec3& at, float turn);
    void Drums(const glm::vec3& at, int howMany);
    void Pallets(const glm::vec3& at, int high);

    // A lamp that lights: where, which way, and how bright
    bool Lamp(const glm::vec3& at, const glm::vec3& way, const glm::vec3& colour, float intensity, float range, float inner, float outer, bool head = true, float hang = 0.0f);
    // The same on an arm bent out from `root`, straight across from the wall where that is given no height
    bool WallLamp(const glm::vec3& at, const glm::vec3& root, const glm::vec3& way, const glm::vec3& colour, float intensity, float range, float inner, float outer);
    // The lamp itself, one of fixtures.glb, its glass glowing if it is lit
    enum class Fitting : uint8_t
    {
        Street,
        Flood,
        Bay,
        Panel
    };
    void Fit(Fitting fitting, const glm::vec3& at, float turn, float tip, float size, const glm::vec3& colour, bool lit);
    // One on a post, its arm out over `reach`
    void Post(const glm::vec3& foot, const glm::vec3& reach, float high, const glm::vec3& colour, float intensity, float range);
    void Sign(const std::string& text, const glm::vec3& at, float turn, float high, KestrelStation::Sign::Style style = KestrelStation::Sign::Style::Painted, float most = 12.0f);
    void Beacon(const glm::vec3& at);
    // Out of the weather under here, up to `high`; `open` with nothing round its sides
    void Roof(float u0, float v0, float u1, float v1, float high, bool open = false);
    void Steam(const glm::vec3& at, float strength);

    void Floor(OutpostGround::Kind kind, float u0, float v0, float u1, float v1);
};

// A round bar along a line in one upright plane, `across` square to it
MeshData Sweep(const std::vector<glm::vec3>& line, const glm::vec3& across, float radius, int sides = 12);
// A pipe along any line, its corners bent `bend` out and its ends shut
MeshData Tube(const std::vector<glm::vec3>& corners, float radius, float bend, int sides = 14);
// Something turned: its outline from its foot up as (radius, height), about `middle`, `thick` inward from it or solid to its middle
MeshData Lathe(const std::vector<glm::vec2>& outline, const glm::vec3& middle, float thick = 0.0f, int sides = 24, float from = 0.0f, float to = 360.0f);

extern const glm::vec3 kSodium;
extern const glm::vec3 kFlood;
extern const glm::vec3 kWarm;
// What freight containers are painted
glm::vec3 BoxColour(Random& random);

} // namespace Outpost
} // namespace pred
