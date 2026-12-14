#include "Game/World/WayIn.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec2.hpp>

namespace pred
{

namespace
{

constexpr float kHalfPi = glm::half_pi<float>();
const glm::quat kStill{1.0f, 0.0f, 0.0f, 0.0f};

// --- How things move ------------------------------------------------------------------------------------------------------------------

// How far through the span from `a` to `b` this moment is.
float Span(float t, float a, float b)
{
    return std::clamp((t - a) / (b - a), 0.0f, 1.0f);
}

// Starting and stopping gently, as a driven thing does.
float Driven(float t, float a, float b)
{
    const float u = Span(t, a, b);
    return u * u * (3.0f - 2.0f * u);
}

// How far it is being shut rather than opened (WayIn::At), while a piece is asked where it is.
float g_shutting = 0.0f;

// Let go of: slow, then fast, stopped dead and bounced back a little once, `back` of the way. Drawn up again it is driven: gently off and
// gently home (you, 2026-12-13: shutting, the landing's bounce was played backwards).
float Dropped(float t, float a, float b, float back = 0.04f)
{
    const float u = Span(t, a, b);
    constexpr float kLands = 0.76f;
    const float v = std::min(u / kLands, 1.0f);
    const float fell = u < kLands ? v * v * (0.35f + 0.65f * v) : 1.0f - back * std::sin((u - kLands) / (1.0f - kLands) * glm::pi<float>());
    return glm::mix(fell, u * u * (3.0f - 2.0f * u), g_shutting);
}

glm::quat AboutX(float angle)
{
    return glm::angleAxis(angle, glm::vec3(1.0f, 0.0f, 0.0f)); // (more than nothing: the way down, +z, dips)
}

glm::quat AboutZ(float angle)
{
    return glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f));
}

CinePose Turned(const glm::vec3& pivot, const glm::quat& turn)
{
    return {pivot - turn * pivot, turn};
}

CinePose Moved(const glm::vec3& by)
{
    return {by, kStill};
}

// `inner`, carried by `outer`.
CinePose operator*(const CinePose& outer, const CinePose& inner)
{
    return {outer.position + outer.rotation * inner.position, outer.rotation * inner.rotation};
}

// --- What it is made of ---------------------------------------------------------------------------------------------------------------

const glm::vec3 kSteel{0.15f, 0.16f, 0.17f};
const glm::vec3 kBare{0.42f, 0.43f, 0.44f};
const glm::vec3 kHazard{0.72f, 0.55f, 0.10f};
const glm::vec3 kWhiteLight{0.80f, 0.92f, 1.0f};
const glm::vec3 kAmberLight{1.0f, 0.55f, 0.10f};

enum class Finish
{
    Deck,  // chequer plate, to walk on
    Paint, // the hull's, worn
    Steel, // dark, worn
    Bare,  // a ram's rod, a hinge's pin
    Hazard,
    Rubber
};

struct Made
{
    ModelAsset& model;
    glm::vec3 paint;

    ModelPart& Finished(ModelPart part, Finish finish) const
    {
        part.surface = "painted_metal";
        part.surfaceScale = 0.8f;
        part.surfaceOnThing = true;
        part.surfaceWear = 0.6f;
        part.roughness = 0.6f;
        part.metallic = 0.3f;
        switch (finish)
        {
        case Finish::Deck:
            part.color = {0.2f, 0.21f, 0.21f};
            part.roughness = 0.85f;
            part.metallic = 0.4f;
            part.surface = "deck_plate";
            part.surfaceScale = 1.0f;
            part.surfaceKeep = 0.5f;
            part.surfaceWear = 0.0f;
            break;
        case Finish::Paint: part.color = paint; break;
        case Finish::Steel: part.color = kSteel; break;
        case Finish::Hazard: part.color = kHazard; break;
        case Finish::Bare:
        case Finish::Rubber:
            part.color = finish == Finish::Bare ? kBare : glm::vec3(0.06f, 0.06f, 0.065f);
            part.roughness = finish == Finish::Bare ? 0.3f : 0.95f;
            part.metallic = finish == Finish::Bare ? 0.85f : 0.0f;
            part.surface.clear();
            part.surfaceScale = 0.0f;
            part.surfaceWear = 0.0f;
            break;
        }
        model.parts.push_back(std::move(part));
        return model.parts.back();
    }

    ModelPart& Box(const char* name, const glm::vec3& lo, const glm::vec3& hi, Finish finish) const
    {
        ModelPart part;
        part.name = name;
        part.shape = PartShape::Box;
        part.position = (lo + hi) * 0.5f;
        part.size = glm::abs(hi - lo);
        return Finished(std::move(part), finish);
    }

    // A bar from one point to another, square: `wide` across (x), `thick` through.
    ModelPart& Bar(const char* name, const glm::vec3& a, const glm::vec3& b, float wide, float thick, Finish finish) const
    {
        const glm::vec3 along = b - a;
        ModelPart part;
        part.name = name;
        part.shape = PartShape::Box;
        part.position = (a + b) * 0.5f;
        part.size = {wide, thick, glm::length(along)};
        part.rotation = {glm::degrees(std::atan2(-along.y, along.z)), 0.0f, 0.0f};
        return Finished(std::move(part), finish);
    }

    // Round, about an axis: across (x), up (y) or along (z).
    ModelPart& Round(const char* name, const glm::vec3& centre, float radius, float length, char axis, Finish finish) const
    {
        ModelPart part;
        part.name = name;
        part.shape = PartShape::Cylinder;
        part.position = centre;
        part.size = {radius * 2.0f, length, radius * 2.0f};
        part.rotation = {axis == 'z' ? 90.0f : 0.0f, 0.0f, axis == 'x' ? 90.0f : 0.0f};
        return Finished(std::move(part), finish);
    }

    // An outline along and up (z, y; convex, going round so that the way down comes first) as thick as from x0 to x1.
    ModelPart& Plate(const char* name, const std::vector<glm::vec2>& outline, float x0, float x1, Finish finish) const
    {
        ModelPart part;
        part.name = name;
        part.shape = PartShape::Mesh;
        part.size = glm::vec3(1.0f);
        MeshData& mesh = part.mesh;
        const size_t n = outline.size();
        const auto at = [](float x, const glm::vec2& p) { return glm::vec3(x, p.y, p.x); };
        const auto face = [&](const std::vector<glm::vec3>& corners, const glm::vec3& outward)
        {
            const glm::vec3 turned = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
            const bool flip = glm::dot(turned, outward) < 0.0f;
            const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
            for (const glm::vec3& corner : corners)
            {
                mesh.vertices.push_back(MeshVertex{corner, outward, {corner.x + corner.z, corner.y}});
            }
            for (uint32_t k = 1; k + 1 < corners.size(); ++k)
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + (flip ? k + 1 : k), first + (flip ? k : k + 1)});
            }
        };
        glm::vec2 middle{0.0f};
        for (const glm::vec2& p : outline)
        {
            middle += p / static_cast<float>(n);
        }
        std::vector<glm::vec3> low;
        std::vector<glm::vec3> high;
        for (size_t k = 0; k < n; ++k)
        {
            const glm::vec2& p = outline[k];
            const glm::vec2& q = outline[(k + 1) % n];
            low.push_back(at(x0, p));
            high.push_back(at(x1, p));
            const glm::vec2 edge = q - p;
            glm::vec2 out = glm::normalize(glm::vec2(edge.y, -edge.x));
            if (glm::dot(out, (p + q) * 0.5f - middle) < 0.0f)
            {
                out = -out;
            }
            face({at(x0, p), at(x1, p), at(x1, q), at(x0, q)}, {0.0f, out.y, out.x});
        }
        face(low, {-1.0f, 0.0f, 0.0f});
        face(high, {1.0f, 0.0f, 0.0f});
        return Finished(std::move(part), finish);
    }
};

WayIn::Solid SolidBox(const glm::vec3& lo, const glm::vec3& hi)
{
    return {(lo + hi) * 0.5f, glm::abs(hi - lo) * 0.5f, kStill};
}

struct Maker
{
    WayIn& way;
    glm::vec3 paint;

    // A new piece, where it is as it opens. (The model is filled in through what comes back, before the next is asked for.)
    Made Piece(const char* name, std::function<CinePose(float)> at) const
    {
        WayIn::Piece& piece = way.pieces.emplace_back();
        piece.model.name = name;
        piece.at = std::move(at);
        return {piece.model, paint};
    }

    Made Fixed(const char* name) const
    {
        return Piece(name, [](float) { return CinePose{}; });
    }

    void Solid(const glm::vec3& lo, const glm::vec3& hi) const { way.pieces.back().solids.push_back(SolidBox(lo, hi)); }

    // A light of its own, on whatever moves so; `from` when it comes on.
    void Light(const glm::vec3& lo, const glm::vec3& hi, const glm::vec3& colour, std::function<CinePose(float)> at,
               std::function<bool(float, bool, float)> lit) const
    {
        WayIn::Piece& piece = way.pieces.emplace_back();
        piece.model.name = "way_light";
        piece.at = std::move(at);
        piece.lit = std::move(lit);
        ModelPart part;
        part.name = "fx_way_light";
        part.shape = PartShape::Box;
        part.position = (lo + hi) * 0.5f;
        part.size = glm::abs(hi - lo);
        part.color = colour;
        part.roughness = 0.4f;
        part.emissive = 2.2f;
        piece.model.parts.push_back(std::move(part));
    }

    void Cue(float open, const char* sound, const glm::vec3& at, float gain, float pitch = 1.0f) const
    {
        way.cues.push_back({open, sound, at, gain, pitch});
    }

    // The hole's sides under the floor, down to the belly, and its hinge end.
    void Lining(const ShipLayout::Ramp& ramp, float deep) const
    {
        const Made made = Fixed("way_lining");
        const float half = ramp.width * 0.5f;
        for (const float side : {-1.0f, 1.0f})
        {
            made.Box("way_lining", {side * (half + 0.015f), -deep + 0.002f, 0.0f}, {side * (half - 0.003f), -0.46f, ramp.length}, Finish::Steel);
        }
        made.Box("way_lining", {-half + 0.004f, -deep + 0.004f, -0.015f}, {half - 0.004f, -0.05f, 0.004f}, Finish::Steel);
    }
};

// =========================================================================================================================================
// A stair folded in two (the Lantern)
// =========================================================================================================================================
void Fold(const Maker& make, const ShipLayout::Ramp& ramp, float ground, float deep)
{
    WayIn& way = make.way;
    way.seconds = 3.0f;
    const float half = ramp.width * 0.5f;
    // The steps, as they stand: each a rise down and a run on from the last, from the sill's edge.
    const int steps = static_cast<int>(std::ceil(-ground / 0.23f));
    const int joint = (steps + 1) / 2; // the upper half's
    const float rise = -ground / static_cast<float>(steps);
    constexpr float kRun = 0.32f;
    constexpr float kSill = 0.22f;
    const float slope = std::atan2(rise, kRun);
    const float tall = 0.30f / std::cos(slope); // its stringers, straight up and down
    const auto line = [&](float k) { return glm::vec3(0.0f, -rise * k, kSill + kRun * k); };
    const glm::vec3 pivot{0.0f, -0.36f, kSill};
    const glm::vec3 knee = line(static_cast<float>(joint)) - glm::vec3(0.0f, tall, 0.0f);
    const float foot = ground + 0.02f;
    const float footZ = kSill - foot / std::tan(slope);
    const float heelZ = kSill + (-foot - tall) / std::tan(slope);
    way.reach = footZ;

    // The belly's door aside; the lower half out from under the upper and over; the whole swung down to the ground.
    const auto swing = [pivot, slope](float t) { return Turned(pivot, AboutX(-slope * (1.0f - Dropped(t, 0.46f, 0.8f, 0.025f)))); };
    const auto unfold = [swing, knee](float t) { return swing(t) * Turned(knee, AboutX(glm::pi<float>() * (1.0f - Driven(t, 0.24f, 0.64f)))); };
    constexpr float kStowed = 0.88f;
    const auto rails = [swing](float t) { return swing(t) * Moved({0.0f, -kStowed * (1.0f - Driven(t, 0.74f, 0.88f)), 0.0f}); };
    const glm::vec3 downhill = glm::normalize(line(1.0f) - line(0.0f));
    const auto runOut = [rails, downhill](float t) { return rails(t) * Moved(downhill * (-1.25f * (1.0f - Driven(t, 0.86f, 1.0f)))); };

    make.Lining(ramp, deep);
    {
        // The sill the stair hangs from: the floor's edge, its hinge under it.
        const Made made = make.Fixed("way_sill");
        made.Box("way_sill_deck", {-half + 0.003f, -0.05f, 0.005f}, {half - 0.003f, -0.002f, kSill}, Finish::Deck);
        made.Box("way_sill_edge", {-half + 0.02f, -0.045f, kSill}, {half - 0.02f, -0.004f, kSill + 0.012f}, Finish::Hazard);
        made.Round("way_hinge", {0.0f, pivot.y, pivot.z}, 0.05f, ramp.width - 0.06f, 'x', Finish::Bare);
        make.Solid({-half, -0.3f, 0.0f}, {half, 0.0f, kSill});
    }
    // The floor over it, in two leaves hinged along its sides: up, the guards either side of the hole; a rail up out of each.
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 hinge{side * 0.582f, -0.02f, 0.0f};
        const auto leaf = [hinge, side](float t) { return Turned(hinge, AboutZ(side * kHalfPi * (1.0f - Driven(t, 0.02f, 0.2f)))); };
        const float z0 = kSill + 0.016f;
        const float z1 = ramp.length - 0.02f;
        const Made made = make.Piece("way_leaf", leaf);
        made.Box("way_leaf_deck", {side * 0.564f, -0.02f, z0}, {side * 0.598f, 0.515f, z1}, Finish::Deck);
        make.Solid({side * 0.555f, -0.02f, z0}, {side * 0.602f, 0.585f, z1}); // (to the other leaf's, shut)
        const auto guard = [leaf](float t) { return leaf(t) * Moved({0.0f, -0.41f * (1.0f - Driven(t, 0.2f, 0.32f)), 0.0f}); };
        const Made rail = make.Piece("way_guard", guard);
        rail.Box("way_guard_rail", {side * 0.566f, 0.93f, z0}, {side * 0.596f, 0.965f, z1}, Finish::Hazard);
        for (int k = 0; k < 4; ++k)
        {
            const float z = z0 + 0.06f + (z1 - z0 - 0.12f) * static_cast<float>(k) / 3.0f;
            rail.Box("way_guard_post", {side * 0.572f, 0.43f, z - 0.016f}, {side * 0.59f, 0.94f, z + 0.016f}, Finish::Bare);
        }
        make.Solid({side * 0.566f, 0.5f, z0}, {side * 0.596f, 0.965f, z1});
    }
    {
        // The belly's door, hinged down one side (away from its control) and folded in two as it goes, so it hangs no lower than half.
        const glm::vec3 hinge{half + 0.018f, -deep - 0.018f, 0.0f};
        const glm::vec3 fold{0.0f, -deep, 0.0f};
        const auto near = [hinge](float t) { return Turned(hinge, AboutZ(1.78f * Driven(t, 0.06f, 0.28f))); };
        const auto far = [near, fold](float t) { return near(t) * Turned(fold, AboutZ(-3.12f * Driven(t, 0.06f, 0.28f))); };
        for (int leaf = 0; leaf < 2; ++leaf)
        {
            const Made made = make.Piece("way_belly", leaf == 0 ? std::function<CinePose(float)>(near) : far);
            const float x0 = leaf == 0 ? 0.004f : -half + 0.005f;
            const float x1 = leaf == 0 ? half - 0.005f : -0.004f;
            made.Box("way_belly_door", {x0, -deep - 0.035f, 0.0f}, {x1, -deep - 0.002f, ramp.length}, Finish::Paint);
            for (const float z : {0.25f, ramp.length * 0.5f, ramp.length - 0.25f})
            {
                made.Round("way_belly_hinge", {leaf == 0 ? hinge.x - 0.02f : 0.0f, -deep - 0.018f, z}, 0.022f, 0.3f, 'z', Finish::Bare);
            }
        }
    }
    // Both halves: a stringer down each side, the foot of the lower cut level to stand on the ground, and the treads between them.
    for (int section = 0; section < 2; ++section)
    {
        const bool upper = section == 0;
        const Made made = make.Piece(upper ? "way_stair_upper" : "way_stair_lower", upper ? std::function<CinePose(float)>(swing) : unfold);
        const glm::vec3 a = line(0.0f);
        const glm::vec3 b = line(static_cast<float>(joint));
        const std::vector<glm::vec2> outline =
            upper ? std::vector<glm::vec2>{{a.z + 0.02f, a.y - 0.014f}, {b.z - 0.004f, b.y}, {b.z - 0.004f, b.y - tall}, {a.z + 0.02f, a.y - tall - 0.014f}}
                  : std::vector<glm::vec2>{{b.z + 0.004f, b.y}, {footZ, foot}, {heelZ, foot}, {b.z + 0.004f, b.y - tall}};
        for (const float side : {-1.0f, 1.0f})
        {
            made.Plate("way_stringer", outline, std::min(side * 0.45f, side * 0.505f), std::max(side * 0.45f, side * 0.505f), Finish::Paint);
            if (!upper)
            {
                made.Box("way_shoe", {side * 0.435f, ground + 0.004f, heelZ - 0.03f}, {side * 0.515f, ground + 0.03f, footZ + 0.05f}, Finish::Rubber);
            }
        }
        if (upper)
        {
            made.Round("way_knee", knee, 0.035f, 0.98f, 'x', Finish::Bare);
        }
        for (int k = upper ? 1 : joint + 1; k <= (upper ? joint : steps - 1); ++k)
        {
            const glm::vec3 nose = line(static_cast<float>(k));
            made.Box("way_tread_deck", {-0.45f, nose.y - 0.045f, nose.z - kRun - 0.015f}, {0.45f, nose.y, nose.z - 0.002f}, Finish::Deck);
            made.Box("way_tread_nose", {-0.44f, nose.y - 0.04f, nose.z - 0.002f}, {0.44f, nose.y + 0.003f, nose.z + 0.012f}, Finish::Hazard);
            make.Solid({-0.505f, nose.y - 0.15f, nose.z - kRun - 0.015f}, {0.505f, nose.y, nose.z});
        }
    }
    // Its hand rails: up out of beside the stringers, then run on down to its foot.
    const glm::vec3 up{0.0f, 0.85f, 0.0f};
    {
        const Made made = make.Piece("way_rails", rails);
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 x{side * 0.53f, 0.0f, 0.0f};
            made.Bar("way_rail", line(0.3f) + up + x, line(static_cast<float>(joint)) + up + x, 0.034f, 0.04f, Finish::Hazard);
            for (const float k : {0.8f, static_cast<float>(joint) * 0.5f + 0.2f, static_cast<float>(joint) - 0.2f})
            {
                const glm::vec3 at = line(k) + x;
                made.Box("way_rail_post", at + glm::vec3(-0.014f, -0.08f, -0.016f), at + up + glm::vec3(0.014f, 0.0f, 0.016f), Finish::Bare);
            }
        }
    }
    {
        const Made made = make.Piece("way_rails_out", runOut);
        const float end = static_cast<float>(steps - 1);
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 x{side * 0.53f, 0.0f, 0.0f};
            made.Bar("way_rail_out", line(static_cast<float>(joint) - 0.6f) + up + x, line(end) + up + x, 0.024f, 0.028f, Finish::Bare);
            made.Box("way_rail_post", line(end) + x + glm::vec3(-0.013f, -0.02f, -0.015f), line(end) + x + up + glm::vec3(0.013f, 0.0f, 0.015f), Finish::Bare);
        }
    }
    const glm::vec3 middle{0.0f, -0.3f, ramp.length * 0.5f};
    const glm::vec3 end{0.0f, ground, footZ};
    make.Cue(0.01f, "World/breaker", middle, 0.7f, 0.85f);
    make.Cue(0.05f, "World/ramp", middle, 0.55f, 1.25f);
    make.Cue(0.19f, "World/crate_close", middle, 0.6f, 0.8f);
    make.Cue(0.31f, "World/crate_close", middle, 0.45f, 1.2f);
    make.Cue(0.33f, "World/ramp", middle, 0.7f, 1.05f);
    make.Cue(0.63f, "World/door_slam", {0.0f, -1.2f, 2.4f}, 0.45f, 1.35f);
    make.Cue(0.72f, "World/door_slam", end, 0.9f, 0.8f);
    make.Cue(0.87f, "World/crate_close", middle, 0.5f, 1.1f);
    make.Cue(0.985f, "World/breaker", end, 0.5f, 1.3f);
}

// =========================================================================================================================================
// A ladder whose treads stay level (the Galloway Star)
// =========================================================================================================================================
void Level(const Maker& make, const ShipLayout::Ramp& ramp, float ground, float deep)
{
    // Shut, its treads lie edge to edge between two stringers: the floor. It comes down on a pair of rams in one piece, a slab; landed, the
    // treads let go of it one after another from the top down, each dropping level about its pin, its light coming on, and the rails
    // swing up out of beside the stringers (you, 2026-12-14: "its animation isn't as cool as the lanterns").
    WayIn& way = make.way;
    way.seconds = 3.6f;
    const float half = ramp.width * 0.5f;
    constexpr float kEnd = 0.22f;   // the floor's strip across the hole's far end, which stays
    constexpr float kPins = 0.12f;  // how far from its own back edge each tread is pinned
    constexpr float kPinY = -0.08f; // how far under the floor's top
    const int treads = static_cast<int>(std::ceil(-ground / 0.25f));
    const float each = (ramp.length - kEnd) / static_cast<float>(treads);
    const float far = each * static_cast<float>(treads - 1) + kPins; // the last one's pin
    const float slope = std::asin(-ground / (far + each)); // (the last of them one step up from the ground)
    const float wide = half - 0.075f;
    const auto down = [slope](float t)
    {
        // Cracked open, held a moment, then all the way.
        const float cracked = 0.05f * Driven(t, 0.18f, 0.22f);
        return cracked + (slope - cracked) * Dropped(t, 0.26f, 0.6f, 0.02f);
    };
    // Where along the stringers' pins, and how far each tread still tips with them.
    const auto along = [down](float t, float z)
    {
        const float angle = down(t);
        return glm::vec3(0.0f, kPinY - z * std::sin(angle), z * std::cos(angle));
    };
    const auto letsGo = [treads](int k) { return 0.53f + 0.32f * static_cast<float>(k) / static_cast<float>(std::max(treads - 1, 1)); };
    const auto tipped = [down, letsGo](float t, int k) { return down(t) * (1.0f - Dropped(t, letsGo(k), letsGo(k) + 0.11f, 0.16f)); };

    make.Lining(ramp, deep);
    for (const float side : {-1.0f, 1.0f})
    {
        // The belly's doors, either side.
        const glm::vec3 hinge{side * (half - 0.015f), -deep, 0.0f};
        const Made made = make.Piece("way_belly", [hinge, side](float t) { return Turned(hinge, AboutZ(side * 1.66f * Driven(t, 0.03f, 0.24f))); });
        made.Box("way_belly_door", {side * 0.004f, -deep - 0.035f, 0.0f}, {side * (half - 0.015f), -deep, ramp.length}, Finish::Paint);
        made.Box("way_belly_lip", {side * 0.01f, -deep, 0.1f}, {side * 0.05f, -deep + 0.025f, ramp.length - 0.1f}, Finish::Hazard);
        for (const float z : {0.3f, ramp.length * 0.5f, ramp.length - 0.3f})
        {
            made.Box("way_belly_rib", {side * 0.05f, -deep, z - 0.035f}, {side * (half - 0.05f), -deep + 0.025f, z + 0.035f}, Finish::Steel);
        }
    }
    for (const float side : {-1.0f, 1.0f})
    {
        // Warning of it, under the belly by the hole.
        const glm::vec3 at{side * (half + 0.2f), -deep - 0.05f, ramp.length - 0.3f};
        make.Light(at - glm::vec3(0.05f, 0.04f, 0.05f), at + glm::vec3(0.05f, 0.04f, 0.05f), kAmberLight, [](float) { return CinePose{}; },
                   [side](float, bool moving, float clock) { return moving && (std::fmod(clock, 0.5f) < 0.25f) == (side < 0.0f); });
    }
    // The floor's strips over the stringers: first of all, stood up along the hole's edges, out of the rails' way.
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 hinge{side * (half - 0.003f), -0.03f, 0.0f};
        const Made made = make.Piece("way_strip", [hinge, side](float t) { return Turned(hinge, AboutZ(-side * kHalfPi * Driven(t, 0.0f, 0.09f))); });
        made.Box("way_strip_deck", {side * (wide + 0.004f), -0.03f, 0.0f}, {side * (half - 0.003f), -0.002f, ramp.length - kEnd}, Finish::Deck);
    }
    {
        const Made made = make.Fixed("way_strip_end");
        made.Box("way_strip_deck", {-half + 0.003f, -0.03f, ramp.length - kEnd + 0.004f}, {half - 0.003f, -0.002f, ramp.length - 0.002f}, Finish::Deck);
        make.Solid({-half, -0.1f, ramp.length - kEnd}, {half, 0.0f, ramp.length});
    }
    // The stringers, pinned at the hull, down to the ground at their shoes; the tube across under them its rams push on.
    const float foot = std::min((-ground + kPinY - 0.05f * std::cos(slope) - 0.03f) / std::sin(slope), ramp.length - 0.03f);
    const float pushed = each + kPins + each * 0.45f;
    constexpr float kTube = -0.035f; // (under the pins' line)
    {
        const Made made = make.Piece("way_stringers", [down, along](float t) { return CinePose{along(t, 0.0f), AboutX(down(t))}; });
        for (const float side : {-1.0f, 1.0f})
        {
            made.Box("way_stringer", {side * (wide + 0.012f), -0.045f, 0.03f}, {side * (wide + 0.042f), 0.045f, foot}, Finish::Paint);
            made.Box("way_shoe", {side * (wide + 0.005f), -0.05f, foot - 0.09f}, {side * (wide + 0.046f), 0.02f, foot + 0.015f}, Finish::Rubber);
            for (int k = 0; k < treads; ++k)
            {
                made.Round("way_stringer_pin", {side * (wide + 0.03f), 0.0f, each * static_cast<float>(k) + kPins}, 0.02f, 0.036f, 'x', Finish::Bare);
            }
        }
        made.Round("way_tube", {0.0f, kTube, pushed}, 0.02f, 2.0f * wide + 0.03f, 'x', Finish::Steel);
    }
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 hung{side * (wide - 0.14f), -deep + 0.13f, 0.12f};
        const auto aim = [hung, along, down, pushed](float t, bool rod)
        {
            glm::vec3 to = along(t, pushed) + AboutX(down(t)) * glm::vec3(0.0f, kTube, 0.0f);
            to.x = hung.x;
            const glm::vec3 reach = to - hung;
            return CinePose{rod ? to : hung, AboutX(std::atan2(-reach.y, reach.z))};
        };
        const Made barrel = make.Piece("way_ram", [aim](float t) { return aim(t, false); });
        barrel.Round("way_ram_barrel", {0.0f, 0.0f, 0.32f}, 0.036f, 0.64f, 'z', Finish::Paint);
        barrel.Round("way_ram_collar", {0.0f, 0.0f, 0.63f}, 0.042f, 0.04f, 'z', Finish::Steel);
        const Made rod = make.Piece("way_ram", [aim](float t) { return aim(t, true); });
        rod.Round("way_ram_rod", {0.0f, 0.0f, -0.31f}, 0.018f, 0.6f, 'z', Finish::Bare);
        rod.Round("way_ram_eye", {0.0f, 0.0f, 0.0f}, 0.032f, 0.045f, 'x', Finish::Steel);
        const Made mount = make.Fixed("way_ram_mount");
        mount.Box("way_ram_mount", hung - glm::vec3(0.045f, 0.05f, 0.1f), hung + glm::vec3(0.045f, 0.03f, 0.02f), Finish::Steel);
    }
    // The treads, each about its own pin (at the origin): chequer plate in a frame, hazard along the edge, a lug down each end for its pin.
    for (int k = 0; k < treads; ++k)
    {
        const float pinned = each * static_cast<float>(k) + kPins;
        const float z0 = -kPins + 0.004f;
        const float z1 = each - kPins - 0.002f;
        const auto carried = [pinned, along, tipped, k](float t) { return CinePose{along(t, pinned), AboutX(tipped(t, k))}; };
        const Made made = make.Piece("way_tread", carried);
        made.Box("way_tread_deck", {-wide, -0.028f - kPinY, z0}, {wide, -0.002f - kPinY, z1}, Finish::Deck);
        made.Box("way_tread_nose", {-wide + 0.01f, -0.002f - kPinY, z1 - 0.05f}, {wide - 0.01f, 0.002f - kPinY, z1 - 0.008f}, Finish::Hazard);
        made.Box("way_tread_lip", {-wide + 0.004f, -0.05f - kPinY, z1 - 0.02f}, {wide - 0.004f, -0.028f - kPinY, z1 - 0.006f}, Finish::Steel);
        for (const float side : {-1.0f, 1.0f})
        {
            made.Box("way_tread_lug", {side * (wide - 0.01f), -0.03f, -0.03f}, {side * (wide + 0.008f), -0.004f - kPinY, 0.03f}, Finish::Steel);
        }
        make.Solid({-half + 0.01f, -0.2f - kPinY, z0 - 0.004f}, {half - 0.01f, -kPinY, z1 + 0.002f});
        // A light along under its edge, on as it drops level.
        const float on = letsGo(k) + 0.084f;
        make.Light({-wide + 0.12f, -0.046f - kPinY, z1 - 0.008f}, {wide - 0.12f, -0.032f - kPinY, z1 - 0.002f}, kWhiteLight, carried,
                   [on](float t, bool, float) { return t >= on; });
    }
    // The plate from the last of them to the ground: folded back under it, swung out as it all comes down, its edge left lying on whatever it meets.
    const float plate = 0.36f;
    const int last = treads - 1;
    const auto laid = [along, tipped, far, each, ground, plate, last](float t)
    {
        const float tread = tipped(t, last);
        const glm::vec3 hinge = along(t, far) + AboutX(tread) * glm::vec3(0.0f, -0.05f - kPinY, each - kPins - 0.012f);
        const float lies = std::asin(std::clamp((hinge.y - ground - 0.006f) / plate, -1.0f, 1.0f));
        return CinePose{hinge, AboutX(glm::mix(tread + glm::pi<float>(), std::min(lies, 0.75f), Driven(t, 0.24f, 0.42f)))};
    };
    {
        const Made made = make.Piece("way_plate", laid);
        made.Box("way_plate_deck", {-wide + 0.04f, 0.0f, 0.0f}, {wide - 0.04f, 0.018f, plate - 0.03f}, Finish::Deck);
        made.Box("way_plate_edge", {-wide + 0.04f, 0.0f, plate - 0.03f}, {wide - 0.04f, 0.016f, plate}, Finish::Hazard);
        make.Solid({-wide + 0.04f, -0.02f, 0.0f}, {wide - 0.04f, 0.018f, plate});
        const CinePose out = laid(1.0f);
        way.reach = (out.position + out.rotation * glm::vec3(0.0f, 0.0f, plate)).z;
    }
    // Its hand rails, always along the stringers: their posts lie back along them, and swing up straight.
    constexpr float kTall = 0.82f;
    const auto risen = [down](float t) { return glm::mix(down(t) + glm::pi<float>(), 3.0f * kHalfPi, Driven(t, 0.56f, 0.84f)); };
    const float railX = wide + 0.057f;
    const int first = static_cast<int>(std::ceil((kTall + 0.16f - kPins) / each));
    const float from = each * static_cast<float>(first) + kPins;
    for (int k = 0; k < 3; ++k)
    {
        const float pinned = glm::mix(from, far, static_cast<float>(k) * 0.5f);
        const Made made = make.Piece("way_rail_posts", [pinned, along, risen](float t) { return CinePose{along(t, pinned), AboutX(risen(t))}; });
        for (const float side : {-1.0f, 1.0f})
        {
            made.Round("way_rail_post", {side * railX, 0.0f, kTall * 0.5f}, 0.0115f, kTall, 'z', Finish::Bare);
        }
    }
    {
        const Made made = make.Piece("way_rails", [from, along, down, risen](float t)
                                     { return CinePose{along(t, from) + AboutX(risen(t)) * glm::vec3(0.0f, 0.0f, kTall), AboutX(down(t))}; });
        for (const float side : {-1.0f, 1.0f})
        {
            made.Round("way_rail", {side * railX, 0.0f, (far - from) * 0.5f}, 0.0145f, far - from + 0.24f, 'z', Finish::Hazard);
        }
    }
    const glm::vec3 middle{0.0f, -0.5f, ramp.length * 0.5f};
    make.Cue(0.005f, "World/breaker", middle, 0.7f, 0.8f);
    make.Cue(0.03f, "World/crate_open", middle, 0.7f, 0.75f);
    make.Cue(0.19f, "World/ramp", middle, 0.8f, 1.0f);
    make.Cue(0.42f, "World/crate_close", middle, 0.4f, 1.1f);
    make.Cue(0.518f, "World/door_slam", {0.0f, ground, way.reach}, 0.9f, 0.75f);
    for (int k = 0; k < treads; ++k)
    {
        make.Cue(letsGo(k) + 0.084f, "World/crate_close", along(1.0f, each * static_cast<float>(k)), 0.4f, 1.5f - 0.04f * static_cast<float>(k));
    }
    make.Cue(0.84f, "World/breaker", middle, 0.5f, 1.2f);
}

// =========================================================================================================================================
// A gangway with a tongue (the Long Watch)
// =========================================================================================================================================
void Gangway(const Maker& make, const ShipLayout::Ramp& ramp, float ground, float deep)
{
    WayIn& way = make.way;
    way.seconds = 3.4f;
    // All in the gangway's own frame, shut: its deck the floor. Its tongue runs `kOut` out of it, a step lower; the two of them reach the
    // ground at this slope.
    constexpr float kOut = 0.55f; // (no more: any shallower and the end of the hole is too low over it to walk under)
    constexpr float kUnder = 0.1f; // how far under the deck the tongue's is
    const float half = ramp.width * 0.5f;
    const float main = ramp.length - 0.03f;
    const float all = main + kOut;
    float slope = std::asin((-ground - 0.015f) / all);
    for (int k = 0; k < 8; ++k)
    {
        slope = std::asin((-ground - 0.015f - kUnder * std::cos(slope)) / all);
    }
    way.reach = all * std::cos(slope);
    const auto swing = [slope](float t)
    {
        // Cracked open, held a moment, then all the way.
        const float cracked = 0.035f * Driven(t, 0.04f, 0.09f);
        return Turned(glm::vec3(0.0f), AboutX(cracked + (slope - cracked) * Dropped(t, 0.16f, 0.66f, 0.02f)));
    };
    const auto tongue = [swing](float t) { return swing(t) * Moved({0.0f, 0.0f, -(kOut - 0.02f) * (1.0f - Driven(t, 0.5f, 0.78f))}); };

    make.Lining(ramp, deep);
    const float deck = half - 0.1f;
    const float belly = deep - 0.04f;
    const float heel = belly * std::tan(slope) + 0.04f;
    {
        const Made made = make.Piece("way_gangway", swing);
        made.Box("way_gangway_deck", {-deck, -0.06f, 0.006f}, {deck, -0.002f, main - 0.03f}, Finish::Deck);
        made.Plate("way_gangway_lip", {{main - 0.03f, -0.002f}, {main - 0.01f, -0.006f}, {main, -0.02f}, {main, -0.06f}, {main - 0.03f, -0.06f}}, -deck, deck, Finish::Hazard);
        // Its body, deepest by the hinge, open along its end for the tongue.
        made.Plate("way_gangway_body", {{0.02f, -0.19f}, {main - 0.02f, -0.19f}, {main - 0.02f, -0.27f}, {heel, -belly}}, -deck + 0.02f, deck - 0.02f, Finish::Paint);
        for (const float side : {-1.0f, 1.0f})
        {
            made.Box("way_gangway_cheek", {side * (deck - 0.08f), -0.19f, 0.03f}, {side * (deck - 0.01f), -0.06f, main - 0.03f}, Finish::Paint);
            // The channel down its side its rail lies in.
            made.Box("way_gangway_channel", {side * deck, -0.2f, 0.03f}, {side * (half - 0.012f), -0.06f, main - 0.05f}, Finish::Steel);
            made.Box("way_gangway_edge", {side * (deck - 0.1f), -0.002f, 0.1f}, {side * (deck - 0.02f), 0.002f, main - 0.08f}, Finish::Hazard);
        }
        for (float z = 0.9f; z < main - 0.4f; z += 0.6f)
        {
            made.Box("way_gangway_cleat", {-deck + 0.3f, -0.002f, z - 0.02f}, {deck - 0.3f, 0.008f, z + 0.02f}, Finish::Steel);
        }
        make.Solid({-half + 0.01f, -0.18f, 0.0f}, {half - 0.01f, 0.0f, main});
    }
    {
        const Made made = make.Piece("way_tongue", tongue);
        made.Box("way_tongue_deck", {-deck + 0.1f, -0.17f, main - 0.45f}, {deck - 0.1f, -kUnder, all - 0.3f}, Finish::Deck);
        made.Plate("way_tongue_tip", {{all - 0.3f, -kUnder}, {all, -kUnder}, {all, -kUnder - 0.01f}, {all - 0.3f, -0.17f}}, -deck + 0.1f, deck - 0.1f, Finish::Hazard);
        make.Solid({-deck + 0.1f, -0.19f, main - 0.45f}, {deck - 0.1f, -kUnder, all});
    }
    // Its rails: lying along its sides, standing up all together on their posts.
    constexpr float kTall = 0.95f;
    constexpr float kPin = -0.035f; // what the posts turn about
    const auto leaning = [slope](float t)
    {
        const float u = Driven(t, 0.74f, 0.9f);
        return -kHalfPi + (kHalfPi - slope) * u; // (upright on the ground, not square to the slope)
    };
    std::vector<float> feet;
    for (int k = 0; k < 5; ++k)
    {
        feet.push_back(1.06f + (main - 0.2f - 1.06f) * static_cast<float>(k) / 4.0f);
    }
    for (const float z : feet)
    {
        const glm::vec3 pin{0.0f, kPin, z};
        const Made made = make.Piece("way_gangway_posts", [swing, leaning, pin](float t) { return swing(t) * Turned(pin, AboutX(leaning(t))); });
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = side * (half - 0.055f);
            made.Box("way_gangway_post", {x - 0.018f, kPin - 0.018f, z - 0.018f}, {x + 0.018f, kPin + kTall, z + 0.018f}, Finish::Bare);
        }
    }
    {
        const auto carried = [swing, leaning](float t)
        {
            return swing(t) * Moved(glm::vec3(0.0f, kPin, 0.0f) + AboutX(leaning(t)) * glm::vec3(0.0f, kTall, 0.0f));
        };
        const Made made = make.Piece("way_gangway_rails", carried);
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = side * (half - 0.055f);
            made.Box("way_gangway_rail", {x - 0.026f, -0.02f, feet.front() - 0.06f}, {x + 0.026f, 0.026f, feet.back() + 0.06f}, Finish::Hazard);
            way.pieces.back().solids.push_back(SolidBox({x - 0.02f, -0.6f, feet.front()}, {x + 0.02f, 0.026f, feet.back()}));
        }
    }
    const glm::vec3 middle{0.0f, -0.4f, ramp.length * 0.5f};
    const glm::vec3 end{0.0f, ground, way.reach};
    make.Cue(0.01f, "World/breaker", middle, 0.8f, 0.7f);
    make.Cue(0.04f, "World/airlock_open", middle, 0.6f, 1.0f);
    make.Cue(0.17f, "World/ramp", middle, 0.8f, 0.95f);
    make.Cue(0.54f, "World/door_slam", {0.0f, -1.6f, main * 0.9f}, 0.55f, 0.75f);
    make.Cue(0.56f, "World/ramp", {0.0f, -1.8f, main}, 0.5f, 1.4f);
    make.Cue(0.775f, "World/door_slam", end, 0.7f, 1.05f);
    make.Cue(0.895f, "World/crate_close", middle, 0.6f, 0.9f);
}

// =========================================================================================================================================
// The great ramp (the Atlas)
// =========================================================================================================================================
void Great(const Maker& make, const ShipLayout::Ramp& ramp, float ground, float deep)
{
    WayIn& way = make.way;
    way.seconds = 3.9f;
    const float half = ramp.width * 0.5f;
    const float main = ramp.length - 0.04f;
    constexpr float kStands = 0.17f; // how far off the ground its end stops, for the flaps to reach from
    constexpr float kFlap = 0.62f;
    const float slope = std::asin((-ground - kStands) / main);
    way.reach = main * std::cos(slope) + kFlap;
    const auto swing = [slope](float t)
    {
        const float cracked = 0.025f * Driven(t, 0.17f, 0.21f);
        return Turned(glm::vec3(0.0f), AboutX(cracked + (slope - cracked) * Dropped(t, 0.26f, 0.76f, 0.012f)));
    };

    make.Lining(ramp, deep);
    const float deck = half - 0.21f;
    const float belly = deep - 0.04f;
    const float heel = belly * std::tan(slope) + 0.04f;
    const float bed = main - kFlap - 0.03f; // where the flaps' bed begins
    {
        // A ledge either side: the rams are under it.
        const Made made = make.Fixed("way_ledges");
        for (const float side : {-1.0f, 1.0f})
        {
            made.Box("way_ledge_deck", {side * (deck + 0.012f), -0.05f, 0.0f}, {side * (half - 0.003f), -0.002f, ramp.length - 0.005f}, Finish::Deck);
            made.Box("way_ledge_edge", {side * (deck + 0.02f), -0.002f, 0.04f}, {side * (deck + 0.09f), 0.002f, ramp.length - 0.04f}, Finish::Hazard);
            make.Solid({side * (deck + 0.01f), -0.2f, 0.0f}, {side * half, 0.0f, ramp.length});
            // The slot in the floor its rail stands up out of.
            made.Box("way_rail_slot", {side * (half + 0.03f), -0.01f, 0.04f}, {side * (half + 0.11f), 0.005f, ramp.length - 0.04f}, Finish::Steel);
        }
    }
    {
        // Guard rails up round the hole first of all.
        const auto rises = [](float t) { return Moved({0.0f, -0.885f * (1.0f - Driven(t, 0.02f, 0.17f)), 0.0f}); };
        const Made made = make.Piece("way_guards", rises);
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = side * (half + 0.07f);
            for (int k = 0; k < 5; ++k)
            {
                const float z = 0.1f + (ramp.length - 0.2f) * static_cast<float>(k) / 4.0f;
                made.Box("way_guard_post", {x - 0.02f, 0.0f, z - 0.02f}, {x + 0.02f, 0.86f, z + 0.02f}, Finish::Bare);
            }
            made.Box("way_guard_rail", {x - 0.028f, 0.84f, 0.08f}, {x + 0.028f, 0.885f, ramp.length - 0.08f}, Finish::Hazard);
            made.Box("way_guard_bar", {x - 0.012f, 0.42f, 0.1f}, {x + 0.012f, 0.45f, ramp.length - 0.1f}, Finish::Bare);
            way.pieces.back().solids.push_back(SolidBox({x - 0.02f, 0.0f, 0.08f}, {x + 0.02f, 0.885f, ramp.length - 0.08f}));
        }
        // A warning light at each end of them, turning while it works.
        for (const float side : {-1.0f, 1.0f})
        {
            for (const float z : {0.1f, ramp.length - 0.1f})
            {
                const float x = side * (half + 0.07f);
                const float phase = (side > 0.0f ? 0.5f : 0.0f) + (z > 1.0f ? 0.25f : 0.0f);
                make.Light({x - 0.04f, 0.8851f, z - 0.04f}, {x + 0.04f, 0.965f, z + 0.04f}, kAmberLight, rises,
                           [phase](float t, bool moving, float clock) { return moving && t > 0.1f && std::fmod(clock * 1.3f + phase, 1.0f) < 0.45f; });
            }
        }
    }
    {
        const Made made = make.Piece("way_ramp", swing);
        made.Box("way_ramp_deck", {-deck, -0.06f, 0.006f}, {deck, -0.002f, bed}, Finish::Deck);
        made.Box("way_ramp_bed", {-deck + 0.005f, -0.1f, bed}, {deck - 0.005f, -0.045f, main - 0.012f}, Finish::Steel);
        made.Plate("way_ramp_body", {{0.02f, -0.06f}, {bed, -0.06f}, {bed, -0.16f}, {heel, -belly}}, -deck + 0.02f, deck - 0.02f, Finish::Paint);
        for (const float side : {-1.0f, 1.0f})
        {
            made.Box("way_ramp_edge", {side * (deck - 0.16f), -0.002f, 0.1f}, {side * (deck - 0.04f), 0.002f, bed - 0.06f}, Finish::Hazard);
            made.Box("way_ramp_lug", {side * (deck - 0.01f), -0.16f, main - 0.98f}, {side * (deck + 0.04f), -0.055f, main - 0.78f}, Finish::Steel);
            made.Round("way_ramp_pin", {side * (deck + 0.08f), -0.11f, main - 0.88f}, 0.022f, 0.12f, 'x', Finish::Bare);
        }
        for (float z = 0.8f; z < bed - 0.3f; z += 0.6f)
        {
            made.Box("way_ramp_cleat", {-deck + 0.35f, -0.002f, z - 0.025f}, {deck - 0.35f, 0.009f, z + 0.025f}, Finish::Steel);
        }
        made.Round("way_ramp_toe_pin", {0.0f, -0.02f, main}, 0.018f, deck * 2.0f - 0.04f, 'x', Finish::Bare);
        make.Solid({-deck, -0.15f, 0.0f}, {deck, 0.0f, bed});
        make.Solid({-deck, -0.15f, bed}, {deck, -0.005f, main});
    }
    {
        // The flaps: shut, they lie back over its end, part of the floor; down, they slap over onto the ground, one after another.
        const glm::vec3 pin{0.0f, -0.02f, main};
        const float tip = std::asin((kStands - 0.02f * std::cos(slope) - 0.03f) / kFlap); // how far below level each lies, its edge on the ground
        const float lies = tip - slope;                                                          // from the ramp's own slope
        const float each = deck * 2.0f / 3.0f;
        for (int k = 0; k < 3; ++k)
        {
            const float from = 0.77f + 0.05f * static_cast<float>(k);
            const auto flap = [swing, pin, lies, from](float t)
            {
                const float back = -glm::pi<float>();
                return swing(t) * Turned(pin, AboutX(back + (lies - back) * Dropped(t, from, from + 0.12f, 0.03f)));
            };
            const float x0 = -deck + each * static_cast<float>(k) + 0.012f;
            const float x1 = x0 + each - 0.024f;
            const Made made = make.Piece("way_flap", flap);
            made.Box("way_flap_deck", {x0, pin.y - 0.016f, main + 0.02f}, {x1, pin.y + 0.016f, main + kFlap - 0.08f}, Finish::Deck);
            made.Plate("way_flap_tip", {{main + kFlap - 0.08f, pin.y + 0.016f}, {main + kFlap, pin.y - 0.006f}, {main + kFlap, pin.y - 0.016f}, {main + kFlap - 0.08f, pin.y - 0.016f}},
                       x0, x1, Finish::Hazard);
            for (const float x : {x0 + 0.1f, x1 - 0.1f})
            {
                made.Round("way_flap_knuckle", {x, pin.y, main}, 0.018f, 0.12f, 'x', Finish::Steel);
            }
            make.Solid({x0 - 0.012f, pin.y - 0.016f, main}, {x1 + 0.012f, pin.y + 0.016f, main + kFlap});
            make.Cue(from + 0.76f * 0.12f, "World/door_slam", {(x0 + x1) * 0.5f, ground, way.reach - 0.3f}, 0.65f, 1.25f - 0.1f * static_cast<float>(k));
        }
    }
    // The rams, one under each ledge: a barrel hung from the hole's side, its rod to the ramp's lug.
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 hung{side * (deck + 0.11f), -0.22f, main - 1.94f};
        const glm::vec3 lug{side * (deck + 0.11f), -0.11f, main - 0.88f};
        const auto aim = [swing, hung, lug](float t, bool rod)
        {
            const glm::vec3 to = swing(t).Apply(lug);
            const glm::vec3 along = to - hung;
            return CinePose{rod ? to : hung, AboutX(std::atan2(-along.y, along.z))};
        };
        const Made barrel = make.Piece("way_ram", [aim](float t) { return aim(t, false); });
        barrel.Round("way_ram_barrel", {0.0f, 0.0f, 0.46f}, 0.05f, 0.92f, 'z', Finish::Paint);
        barrel.Round("way_ram_collar", {0.0f, 0.0f, 0.9f}, 0.058f, 0.06f, 'z', Finish::Steel);
        barrel.Round("way_ram_eye", {0.0f, 0.0f, 0.0f}, 0.055f, 0.09f, 'x', Finish::Steel);
        const Made rod = make.Piece("way_ram", [aim](float t) { return aim(t, true); });
        rod.Round("way_ram_rod", {0.0f, 0.0f, -0.51f}, 0.028f, 1.0f, 'z', Finish::Bare);
        rod.Round("way_ram_eye", {0.0f, 0.0f, 0.0f}, 0.042f, 0.06f, 'x', Finish::Steel);
        const Made mount = make.Fixed("way_ram_mount");
        mount.Box("way_ram_mount", hung + glm::vec3(side * 0.05f, -0.07f, -0.08f), hung + glm::vec3(side * 0.088f, 0.16f, 0.08f), Finish::Steel);
    }
    const glm::vec3 middle{0.0f, -0.4f, ramp.length * 0.5f};
    make.Cue(0.015f, "World/breaker", middle, 0.9f, 0.65f);
    make.Cue(0.03f, "World/ramp", middle, 0.5f, 1.3f);
    make.Cue(0.165f, "World/crate_close", middle, 0.7f, 0.75f);
    make.Cue(0.18f, "World/airlock_open", middle, 0.8f, 0.8f);
    make.Cue(0.27f, "World/ramp", middle, 1.0f, 0.75f);
    make.Cue(0.64f, "World/door_slam", {0.0f, ground, main * 0.9f}, 1.0f, 0.55f);
}

} // namespace

CinePose WayIn::Piece::At(float open, float shutting) const
{
    g_shutting = std::clamp(shutting, 0.0f, 1.0f);
    const CinePose pose = at(open);
    g_shutting = 0.0f;
    return pose;
}

WayIn WayIn::Build(const ShipLayout::Ramp& ramp, float ground, const glm::vec3& paint)
{
    WayIn way;
    const Maker make{way, paint};
    const float deep = std::max(ramp.max.y - ramp.min.y, 0.5f);
    switch (ramp.style)
    {
    case ShipLayout::Ramp::Style::Fold: Fold(make, ramp, ground, deep); break;
    case ShipLayout::Ramp::Style::Level: Level(make, ramp, ground, deep); break;
    case ShipLayout::Ramp::Style::Gangway: Gangway(make, ramp, ground, deep); break;
    case ShipLayout::Ramp::Style::Ramp: Great(make, ramp, ground, deep); break;
    }
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 at{side * (ramp.width * 0.5f + 0.44f), -deep - 0.09f, way.reach * 0.72f};
        const Made made = make.Fixed("way_flood");
        made.Box("way_flood", at + glm::vec3(-0.07f, -0.02f, -0.17f), at + glm::vec3(0.07f, 0.12f, 0.17f), Finish::Steel);
        make.Light(at + glm::vec3(-0.045f, -0.03f, -0.14f), at + glm::vec3(0.045f, -0.02f, 0.14f), kWhiteLight, [](float) { return CinePose{}; },
                   [](float t, bool, float) { return t > 0.0f; });
        way.lamps.push_back({at + glm::vec3(0.0f, -0.06f, 0.0f), glm::normalize(glm::vec3(0.0f, ground + 0.3f, way.reach * 0.5f) - at)});
    }
    // (Meshes are kept by their model's name: every piece its own.)
    for (size_t k = 0; k < way.pieces.size(); ++k)
    {
        way.pieces[k].model.name += "_" + std::to_string(static_cast<int>(ramp.style)) + "_" + std::to_string(k);
    }
    return way;
}

} // namespace pred
