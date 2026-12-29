#include "Game/World/BriefingPicture.h"

#include "Game/World/ShipAdrift.h"
#include "Game/World/SitePlan.h"
#include "Game/World/Station.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pred::BriefingPicture
{
namespace
{
constexpr float kRound = 6.2831853f;

// Text typed out
std::string Typed(const std::string& text, float since, float perSecond = 34.0f)
{
    const auto shown = static_cast<size_t>(std::max(since, 0.0f) * perSecond);
    return text.substr(0, std::min(shown, text.size()));
}

float Ease(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Rgb Shade(Rgb colour, float amount)
{
    const auto part = [&](uint8_t c) { return static_cast<uint8_t>(std::clamp(static_cast<float>(c) * amount, 0.0f, 255.0f)); };
    return {part(colour.r), part(colour.g), part(colour.b)};
}

float GlobeHash(const glm::vec3& p)
{
    return glm::fract(std::sin(glm::dot(p, glm::vec3(127.1f, 311.7f, 74.7f))) * 43758.5453f);
}

float GlobeNoise(const glm::vec3& p)
{
    const glm::vec3 i = glm::floor(p);
    glm::vec3 f = glm::fract(p);
    f = f * f * (glm::vec3(3.0f) - 2.0f * f);
    const auto h = [&](float x, float y, float z) { return GlobeHash(i + glm::vec3(x, y, z)); };
    return glm::mix(glm::mix(glm::mix(h(0, 0, 0), h(1, 0, 0), f.x), glm::mix(h(0, 1, 0), h(1, 1, 0), f.x), f.y),
                    glm::mix(glm::mix(h(0, 0, 1), h(1, 0, 1), f.x), glm::mix(h(0, 1, 1), h(1, 1, 1), f.x), f.y), f.z);
}

float GlobeFbm(glm::vec3 p)
{
    float sum = 0.0f;
    float amount = 0.5f;
    for (int octave = 0; octave < 4; ++octave)
    {
        sum += GlobeNoise(p) * amount;
        p = p * 2.03f + glm::vec3(1.7f, 9.2f, 3.1f);
        amount *= 0.5f;
    }
    return sum / 0.9375f;
}

// The world's surface and its cloud as maps round it (longitude across, latitude down)
struct GlobeMaps
{
    static constexpr int kWide = 192;
    static constexpr int kHigh = 96;
    std::string key;
    std::vector<glm::vec3> ground;
    std::vector<float> cloud;
};

glm::vec3 GlobeSurface(const Globe& globe, const glm::vec3& w)
{
    const glm::vec3 q = w * 2.2f + glm::vec3(globe.seed);
    if (globe.gas)
    {
        const float bands = std::sin(w.y * 14.0f + GlobeFbm(q * 0.8f) * 3.0f);
        return glm::mix(globe.groundA, globe.groundB, 0.5f + 0.5f * bands);
    }
    const float land = GlobeFbm(q);
    const bool wet = land < globe.sea * 0.75f + 0.12f && globe.sea > 0.01f;
    glm::vec3 colour = wet ? globe.ocean * (0.8f + 0.4f * land) : glm::mix(globe.groundA, globe.groundB, GlobeFbm(q * 2.7f + glm::vec3(5.0f)));
    // No air: pocked with craters
    if (!globe.air)
    {
        colour *= 0.8f + 0.35f * GlobeNoise(q * 7.0f);
    }
    // Ice at the poles
    if (std::abs(w.y) > 1.0f - globe.ice * 0.6f + (GlobeNoise(q * 4.0f) - 0.5f) * 0.12f)
    {
        colour = glm::vec3(0.88f, 0.92f, 0.96f);
    }
    return colour;
}

const GlobeMaps& MapsOf(const Globe& globe)
{
    static GlobeMaps maps;
    char key[160];
    std::snprintf(key, sizeof(key), "%.3f %.3f %.3f %.3f %d %d %.3f %.3f %.3f %.3f %.3f %.3f", globe.seed, globe.sea, globe.ice, globe.cloud, globe.gas ? 1 : 0,
                  globe.air ? 1 : 0, globe.groundA.r, globe.groundA.g, globe.groundB.r, globe.groundB.g, globe.ocean.b, globe.cloudColour.r);
    if (maps.key == key)
    {
        return maps;
    }
    maps.key = key;
    maps.ground.assign(static_cast<size_t>(GlobeMaps::kWide * GlobeMaps::kHigh), glm::vec3(0.0f));
    maps.cloud.assign(static_cast<size_t>(GlobeMaps::kWide * GlobeMaps::kHigh), 0.0f);
    for (int v = 0; v < GlobeMaps::kHigh; ++v)
    {
        const float lat = (0.5f - (static_cast<float>(v) + 0.5f) / static_cast<float>(GlobeMaps::kHigh)) * glm::pi<float>();
        for (int u = 0; u < GlobeMaps::kWide; ++u)
        {
            const float lon = ((static_cast<float>(u) + 0.5f) / static_cast<float>(GlobeMaps::kWide)) * glm::two_pi<float>() - glm::pi<float>();
            const glm::vec3 w{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)};
            const size_t at = static_cast<size_t>(v * GlobeMaps::kWide + u);
            maps.ground[at] = GlobeSurface(globe, w);
            if (globe.cloud > 0.0f)
            {
                maps.cloud[at] = glm::smoothstep(1.0f - globe.cloud, 1.0f - globe.cloud + 0.25f, GlobeFbm(w * 3.0f + glm::vec3(globe.seed * 2.0f)));
            }
        }
    }
    return maps;
}

constexpr float kTilt = 0.35f;

void DrawGlobe(ScreenCanvas& canvas, float cx, float cy, float radius, float turn, const Globe& globe)
{
    const GlobeMaps& maps = MapsOf(globe);
    const glm::vec3 sun = glm::normalize(glm::vec3(0.55f, 0.35f, 0.75f)); // Towards the sun
    const float ct = std::cos(kTilt);
    const float st = std::sin(kTilt);
    const auto toRgb = [](const glm::vec3& c)
    {
        const glm::vec3 g = glm::clamp(c, 0.0f, 1.0f);
        return Rgb{static_cast<uint8_t>(g.r * 255.0f), static_cast<uint8_t>(g.g * 255.0f), static_cast<uint8_t>(g.b * 255.0f)};
    };
    // A point of a map by where it is round the world (longitude, latitude)
    const auto sample = [&](float lon, float lat, auto get)
    {
        float u = lon / glm::two_pi<float>() + 0.5f;
        u -= std::floor(u);
        const int iu = std::min(static_cast<int>(u * GlobeMaps::kWide), GlobeMaps::kWide - 1);
        const int iv = std::clamp(static_cast<int>((0.5f - lat / glm::pi<float>()) * GlobeMaps::kHigh), 0, GlobeMaps::kHigh - 1);
        return get(static_cast<size_t>(iv * GlobeMaps::kWide + iu));
    };
    const float halo = globe.air ? radius * 1.08f : radius;
    for (int y = std::max(static_cast<int>(cy - halo), 0); y <= std::min(static_cast<int>(cy + halo), canvas.height - 1); ++y)
    {
        for (int x = std::max(static_cast<int>(cx - halo), 0); x <= std::min(static_cast<int>(cx + halo), canvas.width - 1); ++x)
        {
            const float dx = (static_cast<float>(x) - cx) / radius;
            const float dy = (static_cast<float>(y) - cy) / radius;
            const float r2 = dx * dx + dy * dy;
            if (r2 > 1.0f)
            {
                // Its air, a thin glow round the rim on the lit side
                const float out = std::sqrt(r2) - 1.0f;
                if (globe.air && out < 0.08f)
                {
                    const float lit = std::clamp(0.4f + (dx * sun.x - dy * sun.y) * 0.8f, 0.0f, 1.0f);
                    const float glow = (1.0f - out / 0.08f) * lit * 0.55f;
                    canvas.Put(x, y, toRgb(glm::vec3(0.35f, 0.55f, 0.9f) * glow));
                }
                continue;
            }
            // The point on the sphere, screen-space normal
            const glm::vec3 n{dx, -dy, std::sqrt(1.0f - r2)};
            const glm::vec3 w{n.x, n.y * ct - n.z * st, n.y * st + n.z * ct};
            const float lat = std::asin(std::clamp(w.y, -1.0f, 1.0f));
            const float lon = std::atan2(w.x, w.z);
            glm::vec3 colour = sample(lon + turn, lat, [&](size_t i) { return maps.ground[i]; });
            // Cloud, drifting a little faster than the world turns
            if (globe.cloud > 0.0f)
            {
                const float cover = sample(lon + turn * 1.4f, lat, [&](size_t i) { return maps.cloud[i]; });
                colour = glm::mix(colour, globe.cloudColour, cover * 0.85f);
            }
            const float lit = std::clamp(glm::dot(n, sun) * 1.1f + 0.05f, 0.02f, 1.0f);
            canvas.Put(x, y, toRgb(colour * lit));
        }
    }
}

// Where a place on the globe is on the screen, and how far towards the eye it faces
glm::vec3 OnGlobe(float cx, float cy, float radius, float turn, const glm::vec2& latLon)
{
    const float lat = glm::radians(latLon.x);
    const float lon = glm::radians(latLon.y) - turn;
    const glm::vec3 w{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)};
    const float ct = std::cos(kTilt);
    const float st = std::sin(kTilt);
    const glm::vec3 n{w.x, w.y * ct + w.z * st, -w.y * st + w.z * ct};
    return {cx + n.x * radius, cy - n.y * radius, n.z};
}

// Its lines of latitude and longitude
void DrawGraticule(ScreenCanvas& canvas, float cx, float cy, float radius, float turn, float done)
{
    const Rgb line = Shade(kAccent, 0.4f);
    const auto run = [&](auto place, int steps)
    {
        glm::vec3 last = OnGlobe(cx, cy, radius, turn, place(0));
        const int upTo = static_cast<int>(static_cast<float>(steps) * std::clamp(done, 0.0f, 1.0f));
        for (int i = 1; i <= upTo; ++i)
        {
            const glm::vec3 here = OnGlobe(cx, cy, radius, turn, place(i));
            if (last.z > 0.05f && here.z > 0.05f)
            {
                canvas.Line(last.x, last.y, here.x, here.y, line);
            }
            last = here;
        }
    };
    for (int lat = -60; lat <= 60; lat += 30)
    {
        run([&](int i) { return glm::vec2(static_cast<float>(lat), static_cast<float>(i) * 5.0f); }, 72);
    }
    for (int lon = 0; lon < 360; lon += 30)
    {
        run([&](int i) { return glm::vec2(-90.0f + static_cast<float>(i) * 5.0f, static_cast<float>(lon)); }, 36);
    }
}

// The site as a model: its buildings standing up one after another
void DrawSite(ScreenCanvas& canvas, const glm::vec2& centre, float size, const SitePlan& plan, float turn, float since)
{
    // As big as what is built on it
    glm::vec2 lo{1.0e9f};
    glm::vec2 hi{-1.0e9f};
    const auto take = [&](const glm::vec2& p)
    {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    };
    take({plan.landing.x - 8.0f, plan.landing.z - 8.0f});
    take({plan.landing.x + 8.0f, plan.landing.z + 8.0f});
    for (const FacilityLayout& building : plan.buildings)
    {
        const glm::vec2 corner{building.origin.x, building.origin.z};
        take(corner);
        take(corner + glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * FacilityLayout::kCell);
    }
    const glm::vec2 middle = (lo + hi) * 0.5f;
    const float reach = std::max(glm::length(hi - lo) * 0.5f, 20.0f);
    const float scale = size * 1.35f / reach;
    const float c = std::cos(turn);
    const float s = std::sin(turn);
    // A point of the world (x, height, z) on the screen
    const auto project = [&](float x, float h, float z)
    {
        const glm::vec2 d{x - middle.x, z - middle.y};
        const glm::vec2 r{d.x * c - d.y * s, d.x * s + d.y * c};
        return glm::vec2(centre.x + r.x * scale, centre.y + r.y * scale * 0.42f - h * scale * 1.5f);
    };
    const auto depthOf = [&](float x, float z)
    {
        const glm::vec2 d{x - middle.x, z - middle.y};
        return d.x * s + d.y * c; // Further down the screen is nearer
    };
    const auto across = [&](const glm::vec2& a, const glm::vec2& b, Rgb colour)
    {
        const glm::vec2 from = project(a.x, 0.0f, a.y);
        const glm::vec2 to = project(b.x, 0.0f, b.y);
        canvas.Line(from.x, from.y, to.x, to.y, colour);
    };
    // The ground, its grid running out from the middle
    const float out = reach * 1.25f * Ease(since / 0.8f);
    for (int k = -6; k <= 6; ++k)
    {
        const float at = reach * 1.25f * static_cast<float>(k) / 6.0f;
        if (std::abs(at) <= out)
        {
            across(middle + glm::vec2(at, -out), middle + glm::vec2(at, out), {22, 46, 60});
            across(middle + glm::vec2(-out, at), middle + glm::vec2(out, at), {22, 46, 60});
        }
    }
    // The worn paths, from the pad out
    for (const std::vector<glm::vec2>& path : plan.paths)
    {
        const auto upTo = static_cast<size_t>(static_cast<float>(path.size()) * Ease((since - 0.5f) / 1.0f));
        for (size_t i = 1; i < upTo; ++i)
        {
            across(path[i - 1], path[i], Shade(kWarn, 0.45f));
        }
    }
    // Each building's cells that stand over the ground, as blocks
    struct Block
    {
        glm::vec2 lo;
        glm::vec2 hi;
        float high;
        float depth;
        std::array<bool, 4> open; // nothing as tall beside it: north, east, south, west
    };
    std::vector<Block> blocks;
    for (size_t which = 0; which < plan.buildings.size(); ++which)
    {
        const FacilityLayout& building = plan.buildings[which];
        const float up = Ease((since - 0.7f - static_cast<float>(which) * 0.35f) / 0.8f);
        if (up <= 0.0f)
        {
            continue;
        }
        const auto floorsAt = [&](int x, int z)
        { return x < 0 || z < 0 || x >= building.width || z >= building.depth ? 0 : std::max(building.Height(x, z) - building.ground, 0); };
        for (int z = 0; z < building.depth; ++z)
        {
            for (int x = 0; x < building.width; ++x)
            {
                const int floors = floorsAt(x, z);
                if (floors <= 0)
                {
                    continue;
                }
                Block block;
                block.lo = glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * FacilityLayout::kCell;
                block.hi = block.lo + glm::vec2(FacilityLayout::kCell);
                block.high = static_cast<float>(floors) * FacilityLayout::kStorey * up;
                block.depth = depthOf((block.lo.x + block.hi.x) * 0.5f, (block.lo.y + block.hi.y) * 0.5f);
                block.open = {floorsAt(x, z - 1) < floors, floorsAt(x + 1, z) < floors, floorsAt(x, z + 1) < floors, floorsAt(x - 1, z) < floors};
                blocks.push_back(block);
            }
        }
    }
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.depth < b.depth; });
    constexpr Rgb kEdge{128, 204, 238};
    // A ship lying there, as a box as long and as wide as she is
    if (const float up = Ease((since - 0.7f) / 0.8f); plan.ShipDown() && up > 0.0f)
    {
        const AdriftPlan& ship = *plan.hull.ship;
        std::array<glm::vec3, 8> corner;
        for (size_t k = 0; k < corner.size(); ++k)
        {
            corner[k] = plan.hull.World({(k == 1 || k == 2 || k == 5 || k == 6) ? ship.high.x : ship.low.x, k > 3 ? ship.high.y : ship.low.y, (k == 2 || k == 3 || k == 6 || k == 7) ? ship.high.z : ship.low.z});
            corner[k].y = std::max(corner[k].y - plan.origin.y, 0.0f) * up;
        }
        const auto shown = [&](size_t k) { return project(corner[k].x, corner[k].y, corner[k].z); };
        for (size_t k = 0; k < 4; ++k)
        {
            const size_t next = (k + 1) % 4;
            const glm::vec3 side = (corner[k] + corner[next]) * 0.5f;
            const glm::vec3 whole = (corner[0] + corner[2]) * 0.5f;
            if (depthOf(side.x, side.z) > depthOf(whole.x, whole.z))
            {
                canvas.FillQuad(shown(k), shown(next), shown(next + 4), shown(k + 4), Shade({20, 62, 86}, 0.55f + 0.45f * std::abs(std::sin(turn + static_cast<float>(k) * 1.5708f))));
            }
        }
        canvas.FillQuad(shown(4), shown(5), shown(6), shown(7), {34, 92, 122});
        for (size_t k = 4; k < 8; ++k)
        {
            const glm::vec2 a = shown(k);
            const glm::vec2 b = shown(k == 7 ? 4 : k + 1);
            canvas.Line(a.x, a.y, b.x, b.y, kEdge);
        }
    }
    for (const Block& block : blocks)
    {
        const glm::vec2 corners[4] = {{block.lo.x, block.lo.y}, {block.hi.x, block.lo.y}, {block.hi.x, block.hi.y}, {block.lo.x, block.hi.y}};
        // Its outside walls, the ones facing the eye, shaded by which way they face
        for (size_t k = 0; k < 4; ++k)
        {
            const glm::vec2& a = corners[k];
            const glm::vec2& b = corners[(k + 1) % 4];
            if (!block.open[k] || depthOf((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f) <= block.depth)
            {
                continue;
            }
            const float shade = 0.55f + 0.45f * std::abs(std::sin(turn + static_cast<float>(k) * 1.5708f));
            canvas.FillQuad(project(a.x, 0.0f, a.y), project(b.x, 0.0f, b.y), project(b.x, block.high, b.y), project(a.x, block.high, a.y),
                            Shade({20, 62, 86}, shade));
            across(a, b, Shade(kEdge, 0.4f));
        }
        const std::array<glm::vec2, 4> roof{project(corners[0].x, block.high, corners[0].y), project(corners[1].x, block.high, corners[1].y),
                                            project(corners[2].x, block.high, corners[2].y), project(corners[3].x, block.high, corners[3].y)};
        canvas.FillQuad(roof[0], roof[1], roof[2], roof[3], {34, 92, 122});
        for (size_t k = 0; k < 4; ++k)
        {
            if (block.open[k])
            {
                canvas.Line(roof[k].x, roof[k].y, roof[(k + 1) % 4].x, roof[(k + 1) % 4].y, kEdge);
            }
        }
    }
    // The pad
    if (since > 0.3f)
    {
        for (int i = 0; i < 24; ++i)
        {
            const auto rim = [&](int k)
            {
                const float a = static_cast<float>(k) / 24.0f * kRound;
                return glm::vec2(plan.landing.x + std::cos(a) * 7.0f, plan.landing.z + std::sin(a) * 7.0f);
            };
            across(rim(i), rim(i + 1), kWarn);
        }
        const glm::vec2 pad = project(plan.landing.x, 0.0f, plan.landing.z);
        const glm::vec2 over = pad - glm::vec2(0.0f, 46.0f);
        const char* name = plan.InSpace() ? "DOCK" : "PAD";
        canvas.Line(pad.x, pad.y, over.x, over.y, kWarn);
        canvas.Text(static_cast<int>(over.x) - canvas.TextWidth(name, 3) / 2, static_cast<int>(over.y) - 25, name, kWarn, 3);
    }
}

// Nothing on the line
void DrawStatic(ScreenCanvas& canvas, float clock)
{
    uint32_t noise = static_cast<uint32_t>(clock * 25.0f) * 2654435761u + 1u;
    for (int y = 48; y < kHigh - 22; y += 3)
    {
        for (int x = 0; x < kWide;)
        {
            noise = noise * 1664525u + 1013904223u;
            const int run = 3 + static_cast<int>((noise >> 10) % 22u);
            const auto grey = static_cast<uint8_t>(12 + (noise >> 27));
            canvas.Fill(static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + run), static_cast<float>(y + 2),
                        {grey, static_cast<uint8_t>(grey + 5), static_cast<uint8_t>(grey + 9)});
            x += run;
        }
    }
    canvas.Fill(318.0f, 156.0f, 738.0f, 224.0f, kBack);
    Centred(canvas, "NO MAP ON FILE", 178, kWarn, 4);
}

// A fact: its name over it, a rule drawn out under it
void Fact(ScreenCanvas& canvas, int x, int y, int wide, const char* name, const std::string& value, float since, Rgb colour = kText, int scale = 4)
{
    if (since <= 0.0f)
    {
        return;
    }
    canvas.Text(x, y - 6, name, kSoft, 3);
    while (scale > 2 && canvas.TextWidth(value.c_str(), scale) > wide)
    {
        --scale;
    }
    canvas.Text(x, y + 22, Typed(value, since).c_str(), colour, scale);
    const auto rule = static_cast<float>(y + 22 + 7 * scale + 8);
    canvas.Fill(static_cast<float>(x), rule, static_cast<float>(x) + static_cast<float>(wide) * Ease(since / 0.5f), rule + 1.0f, kFaintLine);
}

// Two rules opening from the middle, words between them
void Title(ScreenCanvas& canvas, const std::string& first, const std::string& second, Rgb colour, float since)
{
    const float open = Ease(since / 0.7f) * 440.0f;
    const float middle = kWide * 0.5f;
    canvas.Fill(middle - open, 112.0f, middle + open, 114.0f, kAccent);
    canvas.Fill(middle - open, 254.0f, middle + open, 256.0f, kAccent);
    Centred(canvas, Typed(first, since - 0.35f), 148, kText, 6);
    Centred(canvas, Typed(second, since - 0.9f), 214, colour, canvas.TextWidth(second.c_str(), 3) > 860 ? 2 : 3);
}

// A station or a ship adrift, turning slowly
void DrawHull(ScreenCanvas& canvas, const glm::vec2& centre, float size, const StationPlan& station, float turn, float since)
{
    glm::vec3 lo{1.0e9f};
    glm::vec3 hi{-1.0e9f};
    for (const StationPlan::Room& room : station.filled)
    {
        lo = glm::min(lo, room.lo);
        hi = glm::max(hi, room.hi);
    }
    const glm::vec3 middle = (lo + hi) * 0.5f;
    const float scale = size / std::max(glm::length(glm::vec2(hi.x - lo.x, hi.z - lo.z)) * 0.5f, 10.0f);
    const float c = std::cos(turn);
    const float s = std::sin(turn);
    const auto seen = [&](const glm::vec3& at)
    {
        const glm::vec3 d = at - middle;
        const glm::vec2 r{d.x * c - d.z * s, d.x * s + d.z * c};
        return glm::vec3(centre.x + r.x * scale, centre.y + r.y * scale * 0.36f - d.y * scale * 0.93f, r.y);
    };
    std::vector<std::pair<float, const StationPlan::Room*>> order;
    for (const StationPlan::Room& room : station.filled)
    {
        order.emplace_back(seen((room.lo + room.hi) * 0.5f).z, &room);
    }
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    constexpr Rgb kEdge{128, 204, 238};
    const auto upTo = static_cast<size_t>(std::ceil(static_cast<float>(order.size()) * Ease(since / 1.6f)));
    for (size_t i = 0; i < upTo; ++i)
    {
        const StationPlan::Room& room = *order[i].second;
        const std::array<glm::vec2, 4> corners{glm::vec2(room.lo.x, room.lo.z), {room.hi.x, room.lo.z}, {room.hi.x, room.hi.z}, {room.lo.x, room.hi.z}};
        for (size_t k = 0; k < 4; ++k)
        {
            const glm::vec2& a = corners[k];
            const glm::vec2& b = corners[(k + 1) % 4];
            const glm::vec2 half = (a + b) * 0.5f;
            if (seen({half.x, 0.0f, half.y}).z <= order[i].first)
            {
                continue;
            }
            const std::array<glm::vec2, 4> wall{glm::vec2(seen({a.x, room.lo.y, a.y})), glm::vec2(seen({b.x, room.lo.y, b.y})), glm::vec2(seen({b.x, room.hi.y, b.y})),
                                                glm::vec2(seen({a.x, room.hi.y, a.y}))};
            canvas.FillQuad(wall[0], wall[1], wall[2], wall[3], Shade({20, 62, 86}, 0.55f + 0.45f * std::abs(std::sin(turn + static_cast<float>(k) * 1.5708f))));
            canvas.Line(wall[0].x, wall[0].y, wall[1].x, wall[1].y, Shade(kEdge, 0.4f));
        }
        std::array<glm::vec2, 4> top;
        for (size_t k = 0; k < 4; ++k)
        {
            top[k] = glm::vec2(seen({corners[k].x, room.hi.y, corners[k].y}));
        }
        canvas.FillQuad(top[0], top[1], top[2], top[3], {34, 92, 122});
        for (size_t k = 0; k < 4; ++k)
        {
            canvas.Line(top[k].x, top[k].y, top[(k + 1) % 4].x, top[(k + 1) % 4].y, Shade(kEdge, 0.75f));
        }
    }
    if (since > 1.8f)
    {
        const glm::vec3 dock = seen(station.dock);
        const glm::vec2 over{dock.x, dock.y - 60.0f};
        canvas.Dot(dock.x, dock.y, 4.0f, kWarn);
        canvas.Line(dock.x, dock.y, over.x, over.y, kWarn);
        canvas.Text(static_cast<int>(over.x) - canvas.TextWidth("DOCK", 3) / 2, static_cast<int>(over.y) - 25, "DOCK", kWarn, 3);
    }
}

void DrawWorld(ScreenCanvas& canvas, bool left, const Moment& moment)
{
    const bool site = moment.show == "site";
    if (moment.facts->space)
    {
        if (!left)
        {
            Fact(canvas, 60, 60, 936, "SITE", moment.site.substr(0, moment.site.find(", ")), moment.since - 0.2f, kText, 5);
            Fact(canvas, 60, 160, 440, "ATMOSPHERE OUTSIDE", "NONE", moment.since - 1.0f);
            Fact(canvas, 556, 160, 440, "HAZARD CLASS", std::to_string(moment.hazard) + " OF 5", moment.since - 1.8f, moment.hazard >= 4 ? kWarn : kText);
        }
        else if (moment.plan != nullptr && moment.plan->hull.station != nullptr && !moment.plan->hull.station->filled.empty())
        {
            DrawHull(canvas, {528.0f, 200.0f}, 400.0f, *moment.plan->hull.station, 0.6f + moment.clock * 0.1f, moment.since);
        }
        else if (moment.plan != nullptr)
        {
            DrawSite(canvas, {528.0f, 232.0f}, 215.0f, *moment.plan, 0.6f + moment.clock * 0.1f, moment.since);
        }
        return;
    }
    if (left)
    {
        // The world turns under its grid, then round to the place and in towards it
        const float facing = glm::radians(moment.latLon.y);
        const float come = site ? Ease(moment.since / 1.8f) : 0.0f;
        const float turn = facing - 0.9f * (1.0f - come) - (site ? 0.0f : 0.1f * std::max(5.0f - moment.since, 0.0f));
        const float radius = glm::mix(142.0f, 290.0f, come);
        const glm::vec3 there = OnGlobe(0.0f, 0.0f, radius, turn, moment.latLon);
        const glm::vec2 centre = glm::vec2(528.0f, 194.0f) - glm::vec2(there.x, there.y) * come;
        DrawGlobe(canvas, centre.x, centre.y, radius, turn, moment.globe);
        DrawGraticule(canvas, centre.x, centre.y, radius, turn, site ? 1.0f : moment.since / 1.2f);
        const glm::vec3 mark = OnGlobe(centre.x, centre.y, radius, turn, moment.latLon);
        if (!site || moment.since < 0.9f || mark.z <= 0.0f)
        {
            return;
        }
        // Brackets closing on it
        const float close = Ease((moment.since - 0.9f) / 0.9f);
        const float half = glm::mix(150.0f, 26.0f, close);
        for (const float sx : {-1.0f, 1.0f})
        {
            for (const float sy : {-1.0f, 1.0f})
            {
                const glm::vec2 corner{mark.x + sx * half, mark.y + sy * half};
                canvas.Line(corner.x, corner.y, corner.x - sx * 18.0f, corner.y, kWarn, 4);
                canvas.Line(corner.x, corner.y, corner.x, corner.y - sy * 18.0f, kWarn, 4);
            }
        }
        canvas.Dot(mark.x, mark.y, 5.0f, kWarn);
        if (close >= 1.0f)
        {
            const float ring = std::fmod(moment.since, 1.4f) / 1.4f;
            canvas.Arc(mark.x, mark.y, 5.0f + ring * 34.0f, 0.0f, kRound, Shade(kWarn, 1.0f - ring));
            char where[48];
            std::snprintf(where, sizeof(where), "%.1f %s  %.1f %s", std::abs(moment.latLon.x), moment.latLon.x < 0.0f ? "S" : "N",
                          std::abs(moment.latLon.y), moment.latLon.y < 0.0f ? "W" : "E");
            const glm::vec2 elbow{mark.x + half + 40.0f, mark.y - half - 22.0f};
            canvas.Line(mark.x + half, mark.y - half, elbow.x, elbow.y, kWarn);
            canvas.Fill(elbow.x, elbow.y - 34.0f, elbow.x + 300.0f, elbow.y, kBack);
            canvas.Line(elbow.x, elbow.y, elbow.x + 300.0f, elbow.y, kWarn, 3);
            canvas.Text(static_cast<int>(elbow.x) + 8, static_cast<int>(elbow.y) - 27, Typed(where, moment.since - 1.8f).c_str(), kText, 3);
        }
        return;
    }
    if (!site)
    {
        Fact(canvas, 60, 60, 936, "DESTINATION", moment.planet, moment.since - 0.2f, kText, 5);
        Fact(canvas, 60, 160, 936, "WORLD", moment.climate.empty() ? std::string("NOT SURVEYED") : moment.climate, moment.since - 1.0f);
        Fact(canvas, 60, 244, 440, "MEAN TEMPERATURE", std::to_string(moment.facts->conditions.temperature) + " C", moment.since - 1.8f);
        Fact(canvas, 556, 244, 440, "ATMOSPHERE", moment.facts->conditions.air ? "PRESENT" : "NONE", moment.since - 2.4f);
        return;
    }
    const size_t comma = moment.site.find(", ");
    Fact(canvas, 60, 60, 936, "SITE", moment.site.substr(0, comma), moment.since - 0.2f, kText, 5);
    Fact(canvas, 60, 160, 936, "REGION", comma == std::string::npos ? std::string("NOT NAMED") : moment.site.substr(comma + 2), moment.since - 1.0f);
    if (!moment.hour.empty())
    {
        Fact(canvas, 60, 244, 440, "LOCAL TIME", moment.hour, moment.since - 1.8f);
    }
    Fact(canvas, 556, 244, 440, "HAZARD CLASS", std::to_string(moment.hazard) + " OF 5", moment.since - 2.4f, moment.hazard >= 4 ? kWarn : kText);
}

void DrawConditions(ScreenCanvas& canvas, bool left, const Moment& moment)
{
    const SiteConditions& there = moment.facts->conditions;
    if (left)
    {
        // Temperature against a scale, its mark sliding along to it
        canvas.Text(60, 54, "TEMPERATURE", kSoft, 3);
        const float slid = Ease((moment.since - 0.2f) / 1.0f);
        const float shown = static_cast<float>(there.temperature) * slid;
        canvas.Text(60, 84, (std::to_string(static_cast<int>(std::round(shown))) + " C").c_str(), kText, 6);
        const auto along = [](float degrees) { return 420.0f + (std::clamp(degrees, -120.0f, 120.0f) + 120.0f) / 240.0f * 570.0f; };
        for (int degrees = -120; degrees <= 120; degrees += 20)
        {
            const float x = along(static_cast<float>(degrees));
            const bool large = degrees % 60 == 0;
            canvas.Fill(x, large ? 92.0f : 102.0f, x + 2.0f, 116.0f, large ? kSoft : Shade(kSoft, 0.5f));
            if (large)
            {
                const std::string number = std::to_string(degrees);
                canvas.Text(static_cast<int>(x) - canvas.TextWidth(number.c_str(), 3) / 2, 64, number.c_str(), kSoft, 3);
            }
        }
        canvas.Fill(420.0f, 116.0f, 992.0f, 118.0f, kSoft);
        const float mark = along(shown);
        canvas.Fill(mark - 3.0f, 120.0f, mark + 4.0f, 138.0f, kWarn);
        // The wind, going by as fast as it blows
        const float late = moment.since - 1.4f;
        if (late <= 0.0f)
        {
            return;
        }
        canvas.Text(60, 182, there.air ? "WIND" : "ATMOSPHERE", kSoft, 3);
        const int blowing = static_cast<int>(std::round(static_cast<float>(there.wind) * Ease(late)));
        canvas.Text(60, 214, (there.air ? std::to_string(blowing) + " M/S" : std::string("NONE")).c_str(), kText, 6);
        for (int i = 0; there.air && there.wind > 0 && i < 46; ++i)
        {
            const float unit = glm::fract(static_cast<float>(i) * 0.61803f);
            const float y = 178.0f + static_cast<float>(i % 23) * 6.6f;
            const float speed = (18.0f + static_cast<float>(there.wind) * 26.0f) * (0.7f + 0.6f * unit);
            const float length = 8.0f + static_cast<float>(there.wind) * 4.5f * (0.6f + 0.8f * unit);
            const float x = 420.0f + std::fmod(unit * 700.0f + late * speed, 572.0f + length) - length;
            const float from = std::max(x, 420.0f);
            const float to = std::min(x + length, 992.0f);
            if (to > from)
            {
                canvas.Fill(from, y, to, y + 2.0f, Shade(kAccent, (0.3f + 0.7f * unit) * std::min(late, 1.0f)));
            }
        }
        return;
    }
    // How far can be seen: posts going off into it
    const float late = moment.since - 2.4f;
    canvas.Text(60, 54, "VISIBILITY", kSoft, 3);
    if (late <= 0.0f)
    {
        return;
    }
    canvas.Text(60, 84, Typed(SeenText(there), late).c_str(), kText, 6);
    const float seen = there.seen > 0 ? static_cast<float>(there.seen) : 100000.0f;
    constexpr float kHorizon = 170.0f;
    constexpr float kStep = 1.55f;
    canvas.Fill(60.0f, kHorizon, 996.0f, kHorizon + 1.0f, kFaintLine);
    const float nearest = std::min(seen, 8000.0f) / 24.0f;
    for (int i = 9; i >= 0; --i)
    {
        const float distance = nearest * std::pow(kStep, static_cast<float>(i));
        const float clear = std::clamp(1.0f - distance / seen, 0.0f, 1.0f) * Ease(late * 1.4f - static_cast<float>(i) * 0.12f);
        const float near = std::pow(1.0f / kStep, static_cast<float>(i));
        const float foot = kHorizon + 156.0f * near;
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = 528.0f + side * (60.0f + 400.0f * near);
            canvas.Fill(x - 5.0f * near - 1.0f, foot - 110.0f * near, x + 5.0f * near + 1.0f, foot, Shade(kAccent, 0.08f + 0.92f * clear));
        }
        const float reach = 50.0f + 380.0f * near;
        canvas.Fill(528.0f - reach, foot, 528.0f + reach, foot + 1.0f, Shade(kSoft, clear * 0.6f));
        if (i < 3 && clear > 0.05f)
        {
            const std::string number = distance >= 1000.0f ? std::to_string(static_cast<int>(std::round(distance / 1000.0f))) + " KM"
                                                            : std::to_string(static_cast<int>(std::round(distance / 10.0f)) * 10) + " M";
            canvas.Text(528 - canvas.TextWidth(number.c_str(), 3) / 2, static_cast<int>(foot) - 25, number.c_str(), Shade(kText, clear), 3);
        }
    }
}

void DrawMap(ScreenCanvas& canvas, bool left, const Moment& moment)
{
    const bool given = moment.facts->mapGiven && moment.plan != nullptr;
    if (left)
    {
        if (given)
        {
            DrawSite(canvas, {528.0f, moment.facts->space ? 232.0f : 212.0f}, moment.facts->space ? 215.0f : 300.0f, *moment.plan, moment.clock * 0.12f, moment.since);
        }
        else
        {
            DrawStatic(canvas, moment.clock);
        }
        return;
    }
    if (!given)
    {
        Fact(canvas, 60, 60, 936, "SITE MAP", "NOT ON FILE", moment.since - 0.2f, kWarn, 5);
        Fact(canvas, 60, 160, 936, "SITE NETWORK", "DOWN", moment.since - 1.0f, kWarn, 4);
        Fact(canvas, 60, 232, 936, "MAP AND TRACKER", "NO DATA UNTIL THE SITE TERMINAL IS FOUND", moment.since - 1.8f, kWarn, 3);
        return;
    }
    int above = 0;
    int below = 0;
    for (const FacilityLayout& building : moment.plan->buildings)
    {
        for (int z = 0; z < building.depth; ++z)
        {
            for (int x = 0; x < building.width; ++x)
            {
                above = std::max(above, building.Height(x, z) - building.ground);
            }
        }
        below = std::max(below, building.ground);
    }
    Fact(canvas, 60, 60, 936, "SITE MAP", "ON FILE", moment.since - 0.2f, kText, 5);
    if (moment.facts->space)
    {
        Fact(canvas, 60, 160, 440, "DECKS", std::to_string(above + below), moment.since - 0.9f, kText, 4);
        return;
    }
    Fact(canvas, 60, 160, 440, "BUILDINGS", std::to_string(moment.plan->buildings.size()), moment.since - 0.9f, kText, 4);
    Fact(canvas, 556, 160, 440, "FLOORS ABOVE GROUND", std::to_string(above), moment.since - 1.5f, kText, 4);
    Fact(canvas, 60, 232, 440, "FLOORS BELOW GROUND", std::to_string(below), moment.since - 2.1f, kText, 4);
}

void DrawObjective(ScreenCanvas& canvas, bool left, const Moment& moment)
{
    if (left)
    {
        canvas.Text(60, 52, "OBJECTIVE", kSoft, 3);
        const size_t count = std::min<size_t>(moment.objective.size(), 5);
        const int step = count > 4 ? 50 : 60;
        for (size_t line = 0; line < count; ++line)
        {
            const float late = moment.since - 0.3f - 1.1f * static_cast<float>(line);
            if (late <= 0.0f)
            {
                break;
            }
            // The newest stands out
            const int y = 84 + static_cast<int>(line) * step;
            const auto top = static_cast<float>(y);
            const auto foot = static_cast<float>(y + step - 10);
            const bool latest = late < 1.1f;
            canvas.Fill(60.0f, top, 60.0f + 936.0f * Ease(late / 0.35f), foot, latest ? Rgb{18, 40, 54} : Rgb{9, 18, 25});
            canvas.Fill(60.0f, top, 100.0f, foot, latest ? kAccent : Shade(kAccent, 0.6f));
            canvas.Text(73, y + (step - 10) / 2 - 10, std::to_string(line + 1).c_str(), {8, 12, 14}, 3);
            const int scale = canvas.TextWidth(moment.objective[line].c_str(), 3) > 870 ? 2 : 3;
            canvas.Text(118, y + (step - 10 - 7 * scale) / 2, Typed(moment.objective[line], late - 0.2f, 44.0f).c_str(), kText, scale);
        }
        return;
    }
    const bool given = moment.facts->mapGiven && moment.plan != nullptr;
    if (moment.kit.empty())
    {
        if (given)
        {
            DrawSite(canvas, {528.0f, 212.0f}, 300.0f, *moment.plan, moment.clock * 0.12f, 60.0f);
        }
        else
        {
            DrawStatic(canvas, moment.clock);
        }
        return;
    }
    // What to take from the locker for it, beside the site
    if (given)
    {
        DrawSite(canvas, {756.0f, 212.0f}, 230.0f, *moment.plan, moment.clock * 0.12f, 60.0f);
    }
    canvas.Text(60, 52, "TAKE WITH YOU", kSoft, 3);
    for (size_t i = 0; i < moment.kit.size() && i < 5; ++i)
    {
        const float late = moment.since - 0.8f - 0.5f * static_cast<float>(i);
        if (late > 0.0f)
        {
            const int y = 90 + static_cast<int>(i) * 46;
            const int scale = canvas.TextWidth(moment.kit[i].c_str(), 3) > 400 ? 2 : 3;
            canvas.Fill(60.0f, static_cast<float>(y - 6), 66.0f, static_cast<float>(y + 27), kWarn);
            canvas.Text(82, y, Typed(moment.kit[i], late).c_str(), kText, scale);
        }
    }
}

void DrawEnd(ScreenCanvas& canvas, bool left, const Moment& moment)
{
    if (left)
    {
        Title(canvas, "DEPLOY WHEN READY", moment.finished ? "SHUTTLE IN THE HANGAR" : moment.planet, kAccent, moment.since);
        return;
    }
    Fact(canvas, 60, 40, 936, "SITE", moment.site, moment.since - 0.2f, kText, 4);
    if (moment.pay > 0)
    {
        std::string pay = std::to_string(static_cast<int>(std::round(static_cast<float>(moment.pay) * Ease((moment.since - 0.7f) / 0.9f))));
        for (int at = static_cast<int>(pay.size()) - 3; at > 0; at -= 3)
        {
            pay.insert(static_cast<size_t>(at), ",");
        }
        Fact(canvas, 60, 122, 936, "PAYMENT", pay + " CREDITS", moment.since - 0.7f, kAccent, 6);
    }
    Fact(canvas, 60, 226, 440, "HAZARD CLASS", std::to_string(moment.hazard) + " OF 5", moment.since - 1.4f, moment.hazard >= 4 ? kWarn : kText);
    if (!moment.hour.empty())
    {
        Fact(canvas, 556, 226, 440, "LOCAL TIME", moment.hour, moment.since - 1.8f);
    }
}

} // namespace

void Frame(ScreenCanvas& canvas, bool left, const char* heading, const std::string& right, float progress)
{
    // The strip over the top half only; the bar under the bottom half only
    if (left)
    {
        canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 38.0f, {10, 18, 26});
        canvas.Text(20, 9, heading, kAccent, 3);
        canvas.Text(kWide - 20 - canvas.TextWidth(right.c_str(), 3), 9, right.c_str(), kSoft, 3);
        canvas.Fill(0.0f, 38.0f, static_cast<float>(kWide), 39.0f, kFaintLine);
    }
    else
    {
        canvas.Fill(20.0f, 0.0f, kWide - 20.0f, 1.0f, kFaintLine);
    }
    if (progress >= 0.0f && !left)
    {
        canvas.Fill(20.0f, kHigh - 14.0f, kWide - 20.0f, kHigh - 11.0f, kFaintLine);
        canvas.Fill(20.0f, kHigh - 14.0f, 20.0f + (kWide - 40.0f) * std::clamp(progress, 0.0f, 1.0f), kHigh - 11.0f, kAccent);
    }
}

void Centred(ScreenCanvas& canvas, const std::string& text, int y, Rgb colour, int scale)
{
    while (scale > 1 && canvas.TextWidth(text.c_str(), scale) > kWide - 40)
    {
        --scale;
    }
    canvas.Text(kWide / 2 - canvas.TextWidth(text.c_str(), scale) / 2, y, text.c_str(), colour, scale);
}

void Draw(ScreenCanvas& canvas, bool left, const Moment& moment)
{
    if (moment.show == "header")
    {
        Title(canvas, left ? std::string("DEPLOYMENT BRIEFING") : moment.planet, left ? "HAZARD CLASS " + std::to_string(moment.hazard) : moment.site,
              left && moment.hazard >= 4 ? kWarn : kSoft, moment.since);
    }
    else if (moment.show == "planet" || moment.show == "site")
    {
        DrawWorld(canvas, left, moment);
    }
    else if (moment.show == "conditions")
    {
        DrawConditions(canvas, left, moment);
    }
    else if (moment.show == "map")
    {
        DrawMap(canvas, left, moment);
    }
    else if (moment.show == "objective")
    {
        DrawObjective(canvas, left, moment);
    }
    else
    {
        DrawEnd(canvas, left, moment);
    }
}

glm::vec4 PartBox(int part, int count)
{
    constexpr float kGap = 8.0f;
    const float wide = (static_cast<float>(kWide) - 40.0f + kGap) / static_cast<float>(std::max(count, 1));
    const float x = 20.0f + wide * static_cast<float>(part);
    return {x, kHigh - 58.0f, x + wide - kGap, kHigh - 20.0f};
}

const char* PartName(const std::string& show)
{
    return show == "header" ? "START" : show == "planet" ? "PLANET" : show == "site" ? "SITE" : show == "conditions" ? "CONDITIONS" : show == "map" ? "MAP" : show == "objective" ? "OBJECTIVE" : "END";
}

void Parts(ScreenCanvas& canvas, const std::vector<std::string>& shows, int playing, int pointed)
{
    canvas.Fill(0.0f, kHigh - 66.0f, static_cast<float>(kWide), kHigh - 15.0f, kBack);
    for (int i = 0; i < static_cast<int>(shows.size()); ++i)
    {
        const glm::vec4 box = PartBox(i, static_cast<int>(shows.size()));
        const bool lit = i == pointed;
        canvas.Fill(box.x, box.y, box.z, box.w, lit ? kAccent : i == playing ? Shade(kAccent, 0.35f) : Rgb{16, 28, 38});
        const char* name = PartName(shows[static_cast<size_t>(i)]);
        canvas.Text(static_cast<int>((box.x + box.z) * 0.5f) - canvas.TextWidth(name, 2) / 2, static_cast<int>(box.y) + 12, name, lit ? Rgb{8, 12, 14} : kText, 2);
    }
}

void Wipe(ScreenCanvas& canvas, const ImageData& before, float done)
{
    if (done >= 1.0f || before.pixels.size() != canvas.image.pixels.size())
    {
        return;
    }
    const int line = static_cast<int>(Ease(done) * static_cast<float>(canvas.width));
    for (int y = 39; y < canvas.height - 16; ++y)
    {
        const size_t at = static_cast<size_t>(y * canvas.width + line) * 4;
        std::memcpy(canvas.image.pixels.data() + at, before.pixels.data() + at, static_cast<size_t>(canvas.width - line) * 4);
    }
    const auto edge = static_cast<float>(line);
    const float foot = static_cast<float>(canvas.height) - 16.0f;
    canvas.Fill(edge - 3.0f, 39.0f, edge, foot, kAccent);
    canvas.Fill(edge - 14.0f, 39.0f, edge - 8.0f, foot, Shade(kAccent, 0.35f));
}

} // namespace pred::BriefingPicture
