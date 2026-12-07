// Orders, and the briefing: a deployment comes in at a random time while everybody is aboard -- a chime, the briefing
// room's screens asking for it to be played -- and anybody plays it at the console. The screens then run the briefing,
// slide by slide, with its voice-over put together from recordings of the site's own words (Game/Mission/Briefing), and
// once it is over the console deploys. An order is an order: there is no turning it down. The host decides when one
// comes and when it is played; everybody's screens show the same.

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/World/ScreenHousing.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/common.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pred
{


namespace
{

// The screens: wide, as the wall they are on is, and drawn a few times a second.
constexpr int kWide = 704;
constexpr int kHigh = 243;
constexpr float kRedrawEvery = 1.0f / 12.0f;
// Heard and subtitled within this of the screens.
constexpr float kBriefingHeard = 30.0f;

constexpr Rgb kBack{5, 9, 13};
constexpr Rgb kText{205, 226, 238};
constexpr Rgb kSoft{110, 150, 172};
constexpr Rgb kFaintLine{28, 44, 56};
constexpr Rgb kAccent{120, 195, 235};
constexpr Rgb kWarn{240, 170, 80};

float RandomBetween(float lo, float hi)
{
    const auto now = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    const float unit = static_cast<float>((now * 6364136223846793005ull + 1442695040888963407ull) >> 40) / static_cast<float>(1ull << 24);
    return lo + (hi - lo) * unit;
}

// Text typed out: as much of it as there has been time for at so many letters a second.
std::string Typed(const std::string& text, float since, float perSecond = 28.0f)
{
    const auto shown = static_cast<size_t>(std::max(since, 0.0f) * perSecond);
    return text.substr(0, std::min(shown, text.size()));
}

std::string Upper(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

// A flat panel facing +z, its picture the whole of a texture -- both ways round, so it cannot be wound the wrong way.
MeshData ScreenQuad(float width, float height)
{
    MeshData mesh;
    const float w = width * 0.5f;
    const float h = height * 0.5f;
    const glm::vec3 normal{0.0f, 0.0f, 1.0f};
    mesh.vertices.push_back(MeshVertex{{-w, h, 0.0f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{w, h, 0.0f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{w, -h, 0.0f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{-w, -h, 0.0f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 3, 2, 0, 2, 1, 0, 1, 2, 0, 2, 3};
    return mesh;
}

void Frame(ScreenCanvas& canvas, const char* heading, const std::string& right, float progress)
{
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 30.0f, {10, 18, 26});
    canvas.Text(14, 8, heading, kAccent);
    canvas.Text(kWide - 14 - canvas.TextWidth(right.c_str()), 8, right.c_str(), kSoft);
    canvas.Line(0.0f, 30.0f, static_cast<float>(kWide), 30.0f, kFaintLine);
    if (progress >= 0.0f)
    {
        canvas.Fill(14.0f, kHigh - 10.0f, kWide - 14.0f, kHigh - 8.0f, kFaintLine);
        canvas.Fill(14.0f, kHigh - 10.0f, 14.0f + (kWide - 28.0f) * std::clamp(progress, 0.0f, 1.0f), kHigh - 8.0f, kAccent);
    }
}

// A planet, banded and turning, lit from one side.
// A world as the screen shows it from space (FIX 812, you: more 3D on the screens -- the planets): its ground in its own two colours
// over continents, its seas, ice at its poles, its cloud drifting over it, lit from one side with its night side dark, and its air a
// glow round its rim -- or banded, a gas giant; turning.
struct Globe
{
    glm::vec3 groundA{0.5f};
    glm::vec3 groundB{0.4f};
    glm::vec3 ocean{0.1f, 0.2f, 0.35f};
    float sea = 0.0f;
    float ice = 0.0f;
    float cloud = 0.0f;
    glm::vec3 cloudColour{0.95f};
    bool gas = false;
    bool air = true;
    float seed = 0.0f;
};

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

// The world's surface and its cloud as maps round it (longitude across, latitude down), worked out once for each world and kept: worked
// out afresh for every point of the picture at every redraw, the briefing's globe took nine milliseconds a frame -- the game stuttered
// going round the planet while it played (you, 2026-11-30; FIX 815).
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
    // (No air: pocked with craters.)
    if (!globe.air)
    {
        colour *= 0.8f + 0.35f * GlobeNoise(q * 7.0f);
    }
    // Ice at the poles.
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

void DrawGlobe(ScreenCanvas& canvas, float cx, float cy, float radius, float turn, const Globe& globe)
{
    const GlobeMaps& maps = MapsOf(globe);
    const glm::vec3 sun = glm::normalize(glm::vec3(0.55f, 0.35f, 0.75f)); // (towards the sun: right, up, towards the eye)
    const float tilt = 0.35f;
    const float ct = std::cos(tilt);
    const float st = std::sin(tilt);
    const auto toRgb = [](const glm::vec3& c)
    {
        const glm::vec3 g = glm::clamp(c, 0.0f, 1.0f);
        return Rgb{static_cast<uint8_t>(g.r * 255.0f), static_cast<uint8_t>(g.g * 255.0f), static_cast<uint8_t>(g.b * 255.0f)};
    };
    // A point of a map by where it is round the world (longitude, latitude).
    const auto sample = [&](float lon, float lat, auto get)
    {
        float u = lon / glm::two_pi<float>() + 0.5f;
        u -= std::floor(u);
        const int iu = std::min(static_cast<int>(u * GlobeMaps::kWide), GlobeMaps::kWide - 1);
        const int iv = std::clamp(static_cast<int>((0.5f - lat / glm::pi<float>()) * GlobeMaps::kHigh), 0, GlobeMaps::kHigh - 1);
        return get(static_cast<size_t>(iv * GlobeMaps::kWide + iu));
    };
    const float halo = globe.air ? radius * 1.08f : radius;
    for (int y = static_cast<int>(cy - halo); y <= static_cast<int>(cy + halo); ++y)
    {
        for (int x = static_cast<int>(cx - halo); x <= static_cast<int>(cx + halo); ++x)
        {
            const float dx = (static_cast<float>(x) - cx) / radius;
            const float dy = (static_cast<float>(y) - cy) / radius;
            const float r2 = dx * dx + dy * dy;
            if (r2 > 1.0f)
            {
                // Its air, a thin glow round the rim on the lit side.
                const float out = std::sqrt(r2) - 1.0f;
                if (globe.air && out < 0.08f)
                {
                    const float lit = std::clamp(0.4f + (dx * sun.x - dy * sun.y) * 0.8f, 0.0f, 1.0f);
                    const float glow = (1.0f - out / 0.08f) * lit * 0.55f;
                    canvas.Put(x, y, toRgb(glm::vec3(0.35f, 0.55f, 0.9f) * glow));
                }
                continue;
            }
            // The point on the sphere, screen-space normal; and where that is on the world, tipped and turned.
            const glm::vec3 n{dx, -dy, std::sqrt(1.0f - r2)};
            const glm::vec3 w{n.x, n.y * ct - n.z * st, n.y * st + n.z * ct};
            const float lat = std::asin(std::clamp(w.y, -1.0f, 1.0f));
            const float lon = std::atan2(w.x, w.z);
            glm::vec3 colour = sample(lon + turn, lat, [&](size_t i) { return maps.ground[i]; });
            // Cloud, drifting a little faster than the world turns.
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

// The site from above as the screen shows it (FIX 812): its buildings as blocks as high as they stand, turning slowly, the pad marked.
void DrawSiteModel(ScreenCanvas& canvas, float left, float top, float size, const SitePlan& plan, float turn)
{
    const glm::vec2 middle = glm::vec2(plan.origin.x, plan.origin.z) + glm::vec2(plan.size * 0.5f);
    const float scale = size / plan.size * 0.82f;
    const float c = std::cos(turn);
    const float s = std::sin(turn);
    const glm::vec2 centre{left + size * 0.5f, top + size * 0.58f};
    // A point of the world (x, height, z) on the screen: turned about the site's middle, looked down on at an angle.
    const auto project = [&](float x, float h, float z)
    {
        const glm::vec2 d{x - middle.x, z - middle.y};
        const glm::vec2 r{d.x * c - d.y * s, d.x * s + d.y * c};
        return glm::vec2(centre.x + r.x * scale, centre.y + r.y * scale * 0.55f - h * scale * 0.9f);
    };
    const auto depthOf = [&](float x, float z)
    {
        const glm::vec2 d{x - middle.x, z - middle.y};
        return d.x * s + d.y * c; // (further down the screen is nearer)
    };
    // The ground: a grid.
    for (int k = 0; k <= 8; ++k)
    {
        const float t = plan.size * static_cast<float>(k) / 8.0f;
        const glm::vec2 a = project(plan.origin.x + t, 0.0f, plan.origin.z);
        const glm::vec2 b = project(plan.origin.x + t, 0.0f, plan.origin.z + plan.size);
        const glm::vec2 d = project(plan.origin.x, 0.0f, plan.origin.z + t);
        const glm::vec2 e = project(plan.origin.x + plan.size, 0.0f, plan.origin.z + t);
        canvas.Line(a.x, a.y, b.x, b.y, {18, 34, 44});
        canvas.Line(d.x, d.y, e.x, e.y, {18, 34, 44});
    }
    // Each building's cells that stand over the ground, as blocks: drawn far to near, so the near hide the far.
    struct Block
    {
        glm::vec2 lo;
        glm::vec2 hi;
        float high;
        float depth;
    };
    std::vector<Block> blocks;
    for (const FacilityLayout& building : plan.buildings)
    {
        for (int z = 0; z < building.depth; ++z)
        {
            for (int x = 0; x < building.width; ++x)
            {
                const int floors = building.Height(x, z) - building.ground;
                if (floors <= 0)
                {
                    continue;
                }
                Block block;
                block.lo = glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * FacilityLayout::kCell;
                block.hi = block.lo + glm::vec2(FacilityLayout::kCell);
                block.high = static_cast<float>(floors) * FacilityLayout::kStorey;
                block.depth = depthOf((block.lo.x + block.hi.x) * 0.5f, (block.lo.y + block.hi.y) * 0.5f);
                blocks.push_back(block);
            }
        }
    }
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.depth < b.depth; });
    for (const Block& block : blocks)
    {
        const glm::vec2 corners[4] = {{block.lo.x, block.lo.y}, {block.hi.x, block.lo.y}, {block.hi.x, block.hi.y}, {block.lo.x, block.hi.y}};
        // Its sides, the ones facing the eye (nearer than the block's middle), shaded by which way they face.
        for (int k = 0; k < 4; ++k)
        {
            const glm::vec2& a = corners[k];
            const glm::vec2& b = corners[(k + 1) % 4];
            const float facing = depthOf((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f) - block.depth;
            if (facing <= 0.0f)
            {
                continue;
            }
            const float shade = 0.55f + 0.45f * std::abs(std::sin(turn + static_cast<float>(k) * 1.5708f));
            const Rgb side{static_cast<uint8_t>(20 * shade), static_cast<uint8_t>(60 * shade), static_cast<uint8_t>(84 * shade)};
            canvas.FillQuad(project(a.x, 0.0f, a.y), project(b.x, 0.0f, b.y), project(b.x, block.high, b.y), project(a.x, block.high, a.y), side);
        }
        canvas.FillQuad(project(corners[0].x, block.high, corners[0].y), project(corners[1].x, block.high, corners[1].y),
                        project(corners[2].x, block.high, corners[2].y), project(corners[3].x, block.high, corners[3].y), {40, 104, 136});
    }
    // The pad.
    const glm::vec2 pad = project(plan.landing.x, 0.0f, plan.landing.z);
    canvas.Arc(pad.x, pad.y, 5.0f, 0.0f, glm::two_pi<float>(), kWarn);
    canvas.Text(static_cast<int>(pad.x) + 8, static_cast<int>(pad.y) - 7, "PAD", kWarn, 1);
}

} // namespace

void PredationGame::LoadBriefing()
{
    std::string error;
    if (!m_briefingScript.LoadFromFile(Paths::AssetsRoot() / "Data" / "briefing.json", &error))
    {
        PRED_LOG_WARN(Gameplay, "Briefing script: {} (the built-in one is used)", error);
    }
}

void PredationGame::BuildBriefingScreens()
{
    // Where the ship hangs them, either side of the ops room's door, as wide as it says and as tall as the picture is.
    MeshLibrary& meshes = m_app->GetMeshes();
    float width = 2.4f;
    m_ship.BriefingScreen(0, width);
    const float height = width * static_cast<float>(kHigh) / static_cast<float>(kWide);
    const MeshHandle quad = meshes.Upload(ScreenQuad(width, height), "briefing_screen");
    TextureLibrary& textures = m_app->GetTextures();
    for (int i = 0; i < 2; ++i)
    {
        m_briefingTextures[i] = textures.CreateDynamic(kWide, kHigh, "briefing_screen_" + std::to_string(i));
        Transform at;
        const CinePose pose = m_ship.BriefingScreen(i, width);
        at.position = pose.position;
        at.rotation = pose.rotation;
        Material material = Material::Diffuse(glm::vec3(1.0f), 0.3f);
        material.baseColorTexture = m_briefingTextures[i];
        material.emissive = glm::vec3(1.25f);
        material.emissiveTextured = true;
        MakeScreenGlass(material);
        m_briefingScreens[i] = m_scene.CreateMeshEntity("briefing_screen", at, quad, material);
        AddScreenHousing(m_scene, meshes, at, {width, height}, ScreenHousingStyle{0.06f, 0.085f, 0.045f, true});
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_briefingScreens[i]))
        {
            renderer->castsShadow = false;
        }
    }
    m_briefingDrawnAt = -10.0f;
}

void PredationGame::ClearOrders()
{
    m_order = OrderState::None;
    m_orderSite = 0;
    m_briefingAt = 0.0f;
    m_briefingCue = 0;
}

void PredationGame::PrepareBriefing(uint16_t site)
{
    if (site == 0 || site == m_briefingFor)
    {
        return;
    }
    m_briefingFor = site;
    m_briefingPlan = SitePlan::Generate(site, SiteLookHere().water == SiteTerrain::Water::Seabed); // (on the sea's floor as it will be built)
    m_briefingFacts = BriefingFacts{};
    // In a campaign, the place by its own names and weather -- what the contract and the charts call it (FIX 755); otherwise
    // the made-up ones a test site has.
    if (m_campaignOpen)
    {
        const SiteTitle place = PlaceTitle();
        m_briefingFacts.title = TitleFrom(place.planet, place.site);
        m_briefingFacts.conditions = PlaceConditions(m_briefingPlan.sky.fogEnd);
    }
    else
    {
        m_briefingFacts.title = m_siteNames.For(site);
        m_briefingFacts.conditions = ConditionsFor(site, m_briefingPlan.sky.fogEnd);
    }
    const MissionPlan briefed = MissionPlan::Generate(m_briefingPlan, site, ComplicationBudget());
    m_briefingFacts.mapGiven = briefed.mapGiven;
    m_briefingFacts.mission = Objectives::TemplateFor(briefed.kind);
    m_briefingFacts.variant = Objectives::VariantOf(briefed);
    m_briefingFacts.kit = briefed.KitWanted();
    // Timed by the recordings there are: the first of each, so every machine lays it out the same.
    m_briefingTimeline = BuildBriefing(m_briefingScript, m_briefingFacts, [this](const std::string& clip)
                                       {
                                           const SoundVariants& sound = Sounds(clip);
                                           return sound.ids.empty() ? -1.0f : m_app->GetAudio().SecondsOf(sound.ids.front());
                                       });
}

void PredationGame::IssueOrder(uint16_t site)
{
    if (site == 0)
    {
        site = static_cast<uint16_t>(1 + static_cast<int>(RandomBetween(0.0f, 65534.0f)));
    }
    m_orderSite = site;
    m_order = OrderState::Incoming;
    PrepareBriefing(site);
    PRED_LOG_INFO(Gameplay, "Orders in: site {}", site);
}

void PredationGame::StartBriefing()
{
    if (m_order != OrderState::Incoming && m_order != OrderState::Ready)
    {
        return;
    }
    PrepareBriefing(m_orderSite);
    m_order = OrderState::Briefing;
    m_briefingAt = 0.0f;
    m_briefingCue = 0;
    PRED_LOG_INFO(Gameplay, "Briefing for site {}: {:.0f} s", m_orderSite, m_briefingTimeline.length);
}

bool PredationGame::BriefingWatched() const
{
    // Nothing to watch outside a campaign, nor where there is no work (only looking round).
    return !m_campaignOpen || m_order == OrderState::None || m_order == OrderState::Ready;
}

void PredationGame::VoteSkipBriefing(uint8_t player)
{
    if (!IsAuthority() || !m_campaignOpen || BriefingWatched())
    {
        return;
    }
    m_skipVotes = static_cast<uint8_t>(m_skipVotes | (1u << player));
    uint8_t everybody = m_player.State().alive ? static_cast<uint8_t>(1u << LocalPlayerId()) : 0;
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        everybody = static_cast<uint8_t>(everybody | (remote.alive ? 1u << remote.id : 0u));
    }
    PRED_LOG_INFO(Gameplay, "Player {} votes to go without the briefing ({:#x} of {:#x})", player, m_skipVotes, everybody);
    if ((m_skipVotes & everybody) == everybody)
    {
        m_order = OrderState::Ready;
        PRED_LOG_INFO(Gameplay, "Everybody voted: going down without the briefing");
    }
    SendShipState();
}

void PredationGame::UpdateCampaignBriefing()
{
    // The host: orders come in once the ship is over an area with work (a contract, a finding that led there); they are gone again
    // once it is not. Then they play on the screens as soon as anybody is in the briefing room.
    if (!m_campaignOpen || !IsAuthority())
    {
        return;
    }
    const bool work = m_shipReady && m_shipOrbiting != 0 && m_campaign.travel.region >= 0 &&
                      (ContractAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) != nullptr ||
                       LeadAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) != nullptr);
    if (work && m_orderSite != m_shipOrbiting)
    {
        m_orderSite = m_shipOrbiting;
        m_order = OrderState::Incoming;
        m_skipVotes = 0;
        m_briefingAt = 0.0f;
        m_briefingCue = 0;
        PRED_LOG_INFO(Gameplay, "Orders in for site {}: the briefing waits in the briefing room", m_orderSite);
        SendShipState();
    }
    else if (!work && m_order != OrderState::None && m_shipTravel <= 0.0f)
    {
        ClearOrders();
        m_skipVotes = 0;
        SendShipState();
    }
    // (No longer played by itself as soon as somebody comes into the room: a player starts it, at the navigation console -- you,
    // 2026-11-30; FIX 819.)
}

void PredationGame::UpdateOrders(float dt)
{
    m_orderClock += dt;
    UpdateCampaignBriefing();
    const bool aboard = m_screen == Screen::Playing && m_map == MapChoice::Ship;
    // The chime, wherever anybody is aboard, as soon as orders come in -- the same on every machine, from the state.
    if (m_order == OrderState::Incoming && m_orderHeard != m_orderSite)
    {
        m_orderHeard = m_orderSite;
        if (aboard)
        {
            PlayNamed("World/transmission", m_renderEye, 0.8f, 1.0f, false);
            Say("orders", 1.6f);
        }
    }
    float screenWidth = 0.0f;
    const glm::vec3 screensAt = (m_ship.BriefingScreen(0, screenWidth).position + m_ship.BriefingScreen(1, screenWidth).position) * 0.5f;
    if (m_order == OrderState::Briefing)
    {
        PrepareBriefing(m_orderSite);
        m_briefingAt += dt;
        // The voice from the screens, each recording as its moment comes; the subtitle for whoever is near enough.
        while (m_briefingCue < m_briefingTimeline.cues.size() && m_briefingTimeline.cues[m_briefingCue].at <= m_briefingAt)
        {
            const std::string& clip = m_briefingTimeline.cues[m_briefingCue].clip;
            const SoundVariants& sound = Sounds(clip);
            // Late by more than a moment -- joined part way through -- it is not started out of time.
            if (!sound.ids.empty() && m_briefingAt - m_briefingTimeline.cues[m_briefingCue].at < 0.3f)
            {
                PlaySound(sound.ids.front(), screensAt, 1.0f, 1.0f, true);
            }
            ++m_briefingCue;
        }
        const bool near = glm::distance(m_renderEye, screensAt) < kBriefingHeard;
        if (const BriefingTimeline::Caption* caption = m_briefingTimeline.CaptionAt(m_briefingAt); caption != nullptr && near)
        {
            m_subtitle = caption->text;
            m_subtitleLeft = std::max(caption->to - m_briefingAt, 0.1f);
        }
        if (m_briefingAt >= m_briefingTimeline.length)
        {
            m_order = OrderState::Ready;
        }
    }
    // The console says what it will do: in a campaign it is the navigation console; otherwise it plays a briefing that has
    // come in, and deploys once it has been seen.
    if (Interactable* console = m_interactions.Find(m_deployConsole))
    {
        const bool incoming = m_order == OrderState::Incoming;
        const bool ready = m_order == OrderState::Ready && m_shipTravel <= 0.0f && !m_shipReady;
        if (m_campaignOpen && incoming)
        {
            // (Orders in: it plays the briefing first.)
            console->enabled = aboard && !m_cine.Active();
            console->verb = "Play briefing";
            console->name = "";
        }
        else if (m_campaignOpen)
        {
            console->enabled = aboard && !m_cine.Active();
            const bool theirs = m_mapHolder != kNobody && m_mapHolder != LocalPlayerId();
            console->verb = theirs ? "Watch" : "Open map";
            console->name = theirs ? NameOfPlayer(m_mapHolder) : std::string();
        }
        else
        {
            console->enabled = aboard && (incoming || ready);
            console->verb = incoming ? "Play briefing" : "Deploy";
            console->name = "";
        }
    }
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_deployScreen))
    {
        const float pulse = 0.5f + 0.5f * std::sin(m_orderClock * 6.0f);
        renderer->material.emissive = m_order == OrderState::Incoming ? glm::vec3(0.9f, 0.55f, 0.15f) * (0.4f + 0.6f * pulse)
                                      : m_order == OrderState::Ready  ? glm::vec3(0.15f, 0.55f, 0.35f)
                                                                     : glm::vec3(0.12f, 0.25f, 0.4f);
    }
    DrawBriefingScreens();
    DrawShipPanels();
    DrawLoadoutFront();
}

void PredationGame::DrawBriefingScreens()
{
    // Only while there is somebody to see them, and a few times a second.
    if (m_screen != Screen::Playing || !m_briefingTextures[0].IsValid() || m_orderClock - m_briefingDrawnAt < kRedrawEvery ||
        glm::distance(m_renderEye, ShipSpec::kOrigin) > ShipSpec::kReach)
    {
        return;
    }
    m_briefingDrawnAt = m_orderClock;
    const bool flash = std::fmod(m_orderClock, 1.0f) < 0.6f;
    const auto seconds = [](float s)
    {
        char text[16];
        const int whole = std::max(static_cast<int>(std::ceil(s)), 0);
        std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
        return std::string(text);
    };
    char clock[24];
    // The same on every screen aboard: the host's tick, which every machine follows (sixty a second), not the time since this
    // machine started its game.
    const double shared = m_sessionMode == SessionMode::Host     ? static_cast<double>(m_host.CurrentTick()) / 60.0
                          : m_sessionMode == SessionMode::Client ? static_cast<double>(m_client.RenderTick()) / 60.0
                                                                 : static_cast<double>(m_orderClock);
    const int shipTime = static_cast<int>(shared);
    std::snprintf(clock, sizeof(clock), "%02d:%02d:%02d", (shipTime / 3600) % 24, (shipTime / 60) % 60, shipTime % 60);
    const BriefingFacts& facts = m_briefingFacts;
    const std::string planet = Upper(facts.title.planet);
    const std::string site = Upper(facts.title.site);

    for (int screen = 0; screen < 2; ++screen)
    {
        ScreenCanvas canvas(kWide, kHigh);
        canvas.Clear(kBack);
        const bool left = screen == 0;
        const auto centred = [&](const std::string& text, int y, Rgb colour, int scale)
        {
            canvas.Text(kWide / 2 - canvas.TextWidth(text.c_str(), scale) / 2, y, text.c_str(), colour, scale);
        };
        const SiteTitle place = m_campaignOpen ? PlaceTitle() : SiteTitle{};
        // (The briefing, once orders are in, over whatever else they would show -- in a campaign too, as it always played: you,
        // 2026-11-24; FIX 755.)
        const bool briefing = m_order == OrderState::Briefing || m_order == OrderState::Incoming;
        const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
        const Body* at = system != nullptr && !m_campaign.travel.underway ? system->Find(m_campaign.body) : nullptr;
        if (!briefing && m_campaignOpen && m_campaign.travel.interstellar)
        {
            // Between the stars: where to, how far through, and how long left.
            const float done = Travel::CrossingDone(m_campaign);
            Frame(canvas, "CROSSING", clock, done);
            centred(left ? "CROSSING" : Upper(m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem)).name), 88, kText, left ? 4 : 3);
            centred(left ? std::to_string(static_cast<int>(done * 100.0f)) + "% OF THE WAY"
                         : "ARRIVING IN " + seconds((1.0f - done) * m_campaign.travel.duration),
                    150, kSoft, 2);
        }
        else if (!briefing && m_campaignOpen && m_campaign.travel.underway && system != nullptr)
        {
            const Body* target = system->Find(m_campaign.travel.target);
            Frame(canvas, "UNDER WAY", clock, -1.0f);
            centred(left ? "UNDER WAY" : Upper(target != nullptr ? target->name : std::string("COMING TO A STOP")), 88, kText, left ? 4 : 2);
            std::string below = left ? "NAVIGATION MAP AT THE TABLE" : "DESTINATION";
            if (!left && target != nullptr)
            {
                below = "ARRIVING IN " + seconds(TravelTimeLeft());
            }
            centred(below, 150, kSoft, 2);
        }
        else if (!briefing && at != nullptr && ShipLanded())
        {
            const int region = m_campaign.travel.region;
            const char* landed = GroundCinematic() ? "SETTING DOWN" : "LANDED";
            Frame(canvas, landed, clock, -1.0f);
            centred(left ? Upper(at->name) : landed, 88, kText, left ? 2 : 4);
            centred(left ? (region >= 0 && region < static_cast<int>(at->regions.size()) ? Upper(at->regions[static_cast<size_t>(region)].designation)
                                                                                          : std::string("ON THE GROUND"))
                         : "CHOOSE A DESTINATION AT THE TABLE",
                    150, kSoft, 2);
        }
        else if (!briefing && m_campaignOpen && m_shipReady)
        {
            Frame(canvas, "IN ORBIT", clock, -1.0f);
            centred(Upper(left ? place.planet : place.site), 88, kText, left ? 4 : 2);
            centred("SHUTTLE READY IN THE HANGAR", 150, kAccent, 2);
        }
        else if (!briefing && m_campaignOpen)
        {
            Frame(canvas, "NAVIGATION", clock, -1.0f);
            centred(left ? Upper(place.planet.empty() ? std::string("BETWEEN THE PLANETS") : place.planet) : "NO DESTINATION", 88, kText,
                    left ? 3 : 2);
            centred("CHOOSE ONE AT THE CONSOLE", 150, kSoft, 2);
        }
        else if (!briefing && m_shipTravel > 0.0f)
        {
            Frame(canvas, "UNDER WAY", clock, -1.0f);
            centred(left ? "UNDER WAY" : site, 88, kText, left ? 4 : 2);
            centred("ARRIVING IN " + seconds(m_shipTravel), 150, kSoft, 3);
        }
        else if (!briefing && m_shipReady)
        {
            Frame(canvas, "IN ORBIT", clock, -1.0f);
            centred(left ? planet : site, 88, kText, left ? 4 : 2);
            centred("SHUTTLE READY IN THE HANGAR", 150, kAccent, 2);
        }
        else if (m_order == OrderState::Incoming)
        {
            Frame(canvas, "BRIEFING", clock, -1.0f);
            if (flash)
            {
                centred("INCOMING TRANSMISSION", 80, kWarn, 4);
            }
            centred("PLAY IT AT THE CONSOLE WHEN THE CREW IS HERE", 150, kSoft, 2);
        }
        else if (m_order == OrderState::Briefing || m_order == OrderState::Ready)
        {
            const float progress = m_order == OrderState::Ready ? 1.0f : m_briefingAt / std::max(m_briefingTimeline.length, 0.1f);
            Frame(canvas, "DEPLOYMENT BRIEFING", "T+" + seconds(m_briefingAt), progress);
            const BriefingTimeline::Part* part = m_order == OrderState::Briefing ? m_briefingTimeline.PartAt(m_briefingAt) : nullptr;
            const std::string show = part != nullptr ? part->show : "end";
            const float since = part != nullptr ? m_briefingAt - part->from : 10.0f;
            if (left)
            {
                // The briefing itself, slide by slide.
                if (show == "header")
                {
                    centred(Typed("DEPLOYMENT BRIEFING", since), 90, kText, 4);
                    centred(Typed(site, since - 0.6f), 150, kSoft, 2);
                }
                else if (show == "planet" || show == "site")
                {
                    {
                        // The world itself, as it looks (its biome's colours from space: universe.json), turning.
                        Globe globe;
                        const StarSystem* here = m_campaignOpen ? CurrentSystem() : nullptr;
                        const Body* world = here != nullptr ? here->Find(m_campaign.body) : nullptr;
                        if (const BiomeDef* biome = world != nullptr ? m_universeData.Biome(world->biome) : nullptr)
                        {
                            globe.groundA = biome->groundA;
                            globe.groundB = biome->groundB;
                            globe.ocean = biome->ocean;
                            globe.sea = (biome->oceanAmount.x + biome->oceanAmount.y) * 0.5f;
                            globe.ice = (biome->ice.x + biome->ice.y) * 0.5f;
                            globe.cloud = (biome->clouds.x + biome->clouds.y) * 0.5f;
                            globe.cloudColour = biome->cloudColor;
                            globe.gas = biome->gas;
                            globe.air = world->air > 0.0f;
                            globe.seed = static_cast<float>(world->index % 97) * 0.37f;
                        }
                        // (Turned by the ship's shared clock, as the site's model below: by each machine's own, every screen aboard
                        // showed it turned another way -- you, 2026-11-30; FIX 839.)
                        DrawGlobe(canvas, 150.0f, 132.0f, 78.0f, static_cast<float>(std::fmod(shared, 3600.0)) * 0.18f, globe);
                    }
                    canvas.Text(280, 70, "DESTINATION", kSoft, 2);
                    canvas.Text(280, 96, Typed(planet, since).c_str(), kText, 3);
                    if (show == "site")
                    {
                        canvas.Text(280, 140, "SITE", kSoft, 2);
                        const size_t comma = site.find(", ");
                        canvas.Text(280, 164, Typed(site.substr(0, comma), since).c_str(), kText, 2);
                        if (comma != std::string::npos)
                        {
                            canvas.Text(280, 190, Typed(site.substr(comma + 2), since - 0.8f).c_str(), kSoft, 2);
                        }
                    }
                }
                else if (show == "conditions")
                {
                    canvas.Text(40, 50, "SURFACE CONDITIONS", kSoft, 2);
                    const auto row = [&](int y, const char* name, const std::string& value, float fill, float delay)
                    {
                        canvas.Text(40, y, name, kText, 2);
                        canvas.Text(300, y, Typed(value, since - delay).c_str(), kText, 2);
                        canvas.Fill(470.0f, y + 2.0f, 660.0f, y + 12.0f, kFaintLine);
                        canvas.Fill(470.0f, y + 2.0f, 470.0f + 190.0f * std::clamp(fill * std::min(since - delay, 1.0f), 0.0f, 1.0f), y + 12.0f, kAccent);
                    };
                    row(90, "TEMPERATURE", std::to_string(facts.conditions.temperature) + " C", -static_cast<float>(facts.conditions.temperature) / 45.0f, 0.3f);
                    row(130, facts.conditions.air ? "WIND" : "AIR", facts.conditions.air ? std::to_string(facts.conditions.wind) + " M/S" : "NONE",
                        static_cast<float>(facts.conditions.wind) / 25.0f, 1.2f);
                    const float seen = facts.conditions.visibility == "POOR" ? 0.25f : facts.conditions.visibility == "LOW" ? 0.55f : 0.85f;
                    row(170, "VISIBILITY", facts.conditions.visibility, seen, 2.1f);
                }
                else if (show == "map")
                {
                    centred(facts.mapGiven ? "SITE MAP ON FILE" : "NO MAP DATA ON FILE", 100, facts.mapGiven ? kText : kWarn, 3);
                    centred(facts.mapGiven ? "SEE THE OTHER SCREEN" : "SEARCH THE BUILDINGS", 150, kSoft, 2);
                }
                else if (show == "objective")
                {
                    // (As the mission kind's template lists it: missions.json.)
                    canvas.Text(40, 50, "OBJECTIVE", kSoft, 2);
                    const Objectives::Template* mission = m_objectiveLibrary.Find(facts.mission);
                    const std::vector<std::string> none;
                    const std::vector<std::string>& lines = mission != nullptr ? Objectives::BriefFor(*mission, facts.variant) : none;
                    for (size_t line = 0; line < lines.size() && line < 5; ++line)
                    {
                        const std::string text = std::to_string(line + 1) + "  " + lines[line];
                        canvas.Text(40, 80 + static_cast<int>(line) * 26, Typed(text, since - 1.2f * static_cast<float>(line)).c_str(), kText, 2);
                    }
                    // And what to take from the locker for it (Phase 8): lit there too.
                    if (!facts.kit.empty())
                    {
                        std::string take = "TAKE:";
                        for (const std::string& key : facts.kit)
                        {
                            const ItemDefinition* item = m_items.Find(key);
                            take += (take.size() > 5 ? ", " : " ") + Upper(item != nullptr ? item->name : key);
                        }
                        canvas.Text(40, 214, Typed(take, since - 1.2f * static_cast<float>(std::min<size_t>(lines.size(), 5))).c_str(), kAccent, 2);
                    }
                }
                else
                {
                    centred(m_order == OrderState::Ready ? "BRIEFING COMPLETE" : "DEPLOY WHEN READY", 84, kText, 4);
                    centred(site, 140, kSoft, 2);
                    if (m_order == OrderState::Ready)
                    {
                        centred("DEPLOY AT THE CONSOLE", 180, kAccent, 2);
                    }
                }
            }
            else
            {
                // The site: its map when there is one, what it is called, and its weather.
                canvas.Text(20, 44, planet.c_str(), kSoft, 2);
                const size_t comma = site.find(", ");
                canvas.Text(20, 68, site.substr(0, comma).c_str(), kText, 2);
                char weather[64];
                if (facts.conditions.air)
                {
                    std::snprintf(weather, sizeof(weather), "%d C  WIND %d M/S", facts.conditions.temperature, facts.conditions.wind);
                }
                else
                {
                    std::snprintf(weather, sizeof(weather), "%d C  NO ATMOSPHERE", facts.conditions.temperature);
                }
                canvas.Text(20, 100, weather, kSoft, 2);
                canvas.Text(20, 124, ("VISIBILITY " + facts.conditions.visibility).c_str(), kSoft, 2);
                const float mapLeft = 430.0f;
                const float mapTop = 40.0f;
                const float mapSize = 190.0f;
                canvas.Box(mapLeft, mapTop, mapLeft + mapSize, mapTop + mapSize, kFaintLine);
                if (facts.mapGiven && m_briefingFor == m_orderSite)
                {
                    DrawSiteModel(canvas, mapLeft, mapTop, mapSize, m_briefingPlan, static_cast<float>(std::fmod(shared, 3600.0)) * 0.12f);
                }
                else
                {
                    // Static, where the map would be.
                    uint32_t noise = static_cast<uint32_t>(m_orderClock * 60.0f) * 2654435761u;
                    for (int i = 0; i < 1400; ++i)
                    {
                        noise = noise * 1664525u + 1013904223u;
                        const float x = mapLeft + static_cast<float>((noise >> 8) % static_cast<uint32_t>(mapSize));
                        const float y = mapTop + static_cast<float>((noise >> 20) % static_cast<uint32_t>(mapSize));
                        const auto grey = static_cast<uint8_t>(40 + (noise >> 26));
                        canvas.Put(static_cast<int>(x), static_cast<int>(y), {grey, grey, grey});
                    }
                    canvas.Text(static_cast<int>(mapLeft) + 32, static_cast<int>(mapTop + mapSize * 0.5f) - 7, "NO MAP DATA", kWarn, 2);
                }
            }
        }
        else
        {
            Frame(canvas, "BRIEFING", clock, -1.0f);
            centred("STANDING BY", 100, kSoft, 3);
            centred("NO ORDERS", 150, kSoft, 2);
        }
        canvas.Lines();
        m_app->GetTextures().Update(m_briefingTextures[screen], canvas.image);
    }
    DrawHelmScreen(clock);
}

void PredationGame::DrawHelmScreen(const std::string& clock)
{
    if (!m_helmTexture.IsValid())
    {
        return;
    }
    constexpr int kHelmWide = 512;
    constexpr int kHelmHigh = 192;
    ScreenCanvas canvas(kHelmWide, kHelmHigh);
    canvas.Clear(kBack);
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kHelmWide), 26.0f, {10, 18, 26});
    canvas.Text(12, 7, "HELM", kAccent);
    canvas.Text(kHelmWide - 12 - canvas.TextWidth(clock.c_str()), 7, clock.c_str(), kSoft);
    const auto centred = [&](const std::string& text, int y, Rgb colour, int scale)
    {
        canvas.Text(kHelmWide / 2 - canvas.TextWidth(text.c_str(), scale) / 2, y, text.c_str(), colour, scale);
    };
    const auto seconds = [](float s)
    {
        char text[16];
        const int whole = std::max(static_cast<int>(std::ceil(s)), 0);
        std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
        return std::string(text);
    };
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    std::string first;
    std::string second;
    std::string third;
    Rgb tone = kText;
    bool warn = false;
    float progress = -1.0f;
    if (system == nullptr)
    {
        first = "STANDING BY";
    }
    else if (m_campaign.travel.interstellar)
    {
        const float done = Travel::CrossingDone(m_campaign);
        first = "CROSSING";
        second = Upper(m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem)).name);
        third = "ARRIVING IN " + seconds((1.0f - done) * m_campaign.travel.duration);
        progress = done;
    }
    else if (m_campaign.travel.underway)
    {
        const Body* target = system->Find(m_campaign.travel.target);
        first = "UNDER WAY";
        second = target != nullptr ? Upper(target->name) : "COMING TO A STOP";
        if (target != nullptr)
        {
            third = "ARRIVING IN " + seconds(TravelTimeLeft());
        }
    }
    if (m_campaign.plan.set && system != nullptr)
    {
        // A course plotted waits here to be set out on: it is what this screen is for.
        const bool flash = std::fmod(m_orderClock, 1.2f) < 0.8f;
        if (first.empty())
        {
            first = "COURSE PLOTTED";
            second = Upper(PlanName());
            third = flash ? "PRESS TO SET OUT" : "";
            tone = kWarn;
            warn = true;
        }
        else
        {
            third = "NEW COURSE: " + Upper(PlanName());
        }
    }
    else if (first.empty() && system != nullptr)
    {
        first = GroundCinematic() ? (m_cine.Playing().name == "ship_land" ? "SETTING DOWN" : "LIFTING OFF") : ShipLanded() ? "LANDED" : "HOLDING";
        second = "NO COURSE";
        third = "PLOT ONE AT THE NAVIGATION TABLE";
        tone = kSoft;
    }
    centred(first, 42, tone, 3);
    centred(second, 86, kText, 2);
    centred(third, 128, warn ? kWarn : kSoft, 2);
    if (progress >= 0.0f)
    {
        canvas.Fill(12.0f, kHelmHigh - 14.0f, kHelmWide - 12.0f, kHelmHigh - 11.0f, kFaintLine);
        canvas.Fill(12.0f, kHelmHigh - 14.0f, 12.0f + (kHelmWide - 24.0f) * std::clamp(progress, 0.0f, 1.0f), kHelmHigh - 11.0f, kAccent);
    }
    canvas.Lines();
    m_app->GetTextures().Update(m_helmTexture, canvas.image);
}

} // namespace pred
