// The windows of a site's buildings: broken by rounds, creatures and giants, and left broken

#include "Engine/Core/Log.h"
#include "Game/PredationGame.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cstdlib>

namespace pred
{
namespace
{
constexpr float kGlassHeard = 34.0f;

float Unit()
{
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}
}

RayHit PredationGame::RayCastPastGlass(const glm::vec3& from, const glm::vec3& way, float reach, bool level, BodyHandle ignore) const
{
    const PhysicsWorld& physics = m_app->GetPhysics();
    float gone = 0.0f;
    for (int pane = 0; pane < 6 && gone < reach; ++pane)
    {
        const glm::vec3 start = from + way * gone;
        RayHit hit = level ? physics.RayCastStatic(start, way, reach - gone) : physics.RayCast(start, way, reach - gone, ignore);
        if (!hit)
        {
            return hit;
        }
        hit.distance += gone;
        if (PaneOf(hit.body) < 0)
        {
            return hit;
        }
        gone = hit.distance + 0.03f;
    }
    return {};
}

ShotResult PredationGame::ShotThroughGlass(FireEvent shot, int shooter)
{
    const float range = shot.range;
    float gone = 0.0f;
    ShotResult result;
    for (int pane = 0; pane < 6; ++pane)
    {
        result = ResolveShot(m_app->GetPhysics(), shot);
        const int window = result ? PaneOf(result.body) : -1;
        const FacilityMap::Glass* glass = window >= 0 ? Pane(window) : nullptr;
        if (glass != nullptr && glass->tough && IsAuthority())
        {
            ShareSound("World/glass_hit", result.position, 0.9f);
        }
        if (glass == nullptr || glass->tough)
        {
            break;
        }
        if (IsAuthority())
        {
            BreakWindow(window, result.position, shot.direction * 3.0f, shooter);
        }
        const float past = result.distance + 0.06f;
        shot.origin += shot.direction * past;
        gone += past;
        shot.range = range - gone;
        result = ShotResult{};
        if (shot.range <= 0.0f)
        {
            break;
        }
    }
    if (result)
    {
        result.distance += gone;
        if (IsAuthority() && m_facility.IsIce(result.body))
        {
            HitIce(result, shot.damage);
        }
    }
    // Into the water of a hole in the ice, what floats there
    if (m_facility.Built() && m_facility.IceOpen() && shot.direction.y < -0.02f)
    {
        const float level = m_facility.Terrain().WaterLevel();
        const float along = (level - shot.origin.y) / shot.direction.y;
        if (along > 0.0f && along < (result ? result.distance - gone : shot.range) + 0.3f)
        {
            m_facility.ShoveIce(shot.origin + shot.direction * along, glm::vec2(shot.direction.x, shot.direction.z), std::clamp(shot.damage / 40.0f, 0.2f, 1.5f));
        }
    }
    return result;
}

void PredationGame::ShowPaneDown(int window, float share, bool teeth)
{
    if (GlassAtOutpost())
    {
        m_outpostInteriors.ShowGlassDown(m_scene, window, share, teeth);
    }
    else
    {
        m_facility.ShowGlassDown(m_scene, window, share, teeth);
    }
}

void PredationGame::BreakWindow(int window, const glm::vec3& at, const glm::vec3& push, int by)
{
    if (!IsAuthority() || !ShowWindowBroken(window, at, push, false))
    {
        return;
    }
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::WindowBroken;
        event.index = static_cast<uint16_t>(window);
        event.position = at;
        event.direction = push;
        m_host.Broadcast(event);
    }
    MakeNoise(NoiseKind::Impact, at, kGlassHeard, by);
    PRED_LOG_INFO(Gameplay, "Window {} broken at {:.1f} {:.1f} {:.1f}", window, at.x, at.y, at.z);
    // A way in now for whatever would not have broken it
    m_windowsNavIn = 1.5f;
}

bool PredationGame::ShowWindowBroken(int window, const glm::vec3& at, const glm::vec3& push, bool quiet)
{
    const FacilityMap::Glass* glass = Pane(window);
    if (glass == nullptr || glass->broken || glass->sea)
    {
        return false;
    }
    const bool tough = glass->tough;
    const Material* made = glass->made;
    const glm::vec2 sheet = glass->sheet.x > 0.0f ? glass->sheet : glm::vec2(std::max(glass->size.x, glass->size.z), glass->size.y);
    const glm::vec3 sheetAt = glass->sheetAt;
    const glm::vec3 centre = glass->centre;
    const glm::vec3 size = glass->size;
    const glm::vec3 through = glass->Through() * (glm::dot(push, glass->Through()) < 0.0f ? -1.0f : 1.0f);
    if (!(GlassAtOutpost() ? m_outpostInteriors.BreakWindow(m_scene, m_app->GetPhysics(), window, push) : m_facility.BreakWindow(m_scene, m_app->GetPhysics(), window, push)))
    {
        return false;
    }
    if (quiet)
    {
        return true;
    }
    const glm::vec3 across{through.z, 0.0f, through.x};
    const float wide = std::max(size.x, size.z);
    const float push2 = glm::length(push);
    const float hard = std::clamp(push2 * 0.35f, 0.7f, 3.5f);
    // Something coming through it takes the most of it at once; a round only holes it
    const bool burst = push2 > 4.0f;
    const auto floorBeside = [&](float side)
    {
        const RayHit floor = m_app->GetPhysics().RayCastStatic(centre + through * (side * 0.7f) - glm::vec3(0.0f, size.y * 0.4f, 0.0f), {0.0f, -1.0f, 0.0f}, 8.0f);
        return floor ? floor.position.y : centre.y - size.y * 0.5f - 1.0f;
    };
    if (made != nullptr && glm::distance(centre, m_renderEye) < 90.0f)
    {
        PaneBreak::Sheet pane;
        pane.centre = sheetAt;
        pane.size = sheet;
        pane.through = through;
        pane.glass = *made;
        pane.floorNear = floorBeside(-1.0f);
        pane.floorFar = floorBeside(1.0f);
        BreakingPane breaking;
        breaking.window = window;
        breaking.pane = std::make_unique<PaneBreak>(m_scene, m_app->GetMeshes(), pane, at, hard, burst, static_cast<uint32_t>(window) * 97u + 13u);
        breaking.pieces = breaking.pane->PieceCount();
        ShowPaneDown(window, 0.0f, !breaking.pane->Standing());
        m_breakingPanes.push_back(std::move(breaking));
    }
    // The dust and splinters off where it was struck
    const int spots = burst ? std::clamp(static_cast<int>(wide * size.y * 3.0f), 3, 10) : 1;
    for (int i = 0; i < spots; ++i)
    {
        const glm::vec3 aside = across * ((Unit() - 0.5f) * wide) + glm::vec3(0.0f, (Unit() - 0.5f) * size.y, 0.0f);
        const glm::vec3 spot = burst ? glm::mix(at, centre + aside, 0.6f) : at;
        Burst(spot, through, 4, Particles::Glass(hard));
        Burst(spot, through, burst ? 7 : 16, Particles::GlassGrains(hard + 0.6f));
        Burst(spot, -through, burst ? 2 : 6, Particles::GlassGrains(hard * 0.6f));
    }
    PlayNamed("World/glass_break", at, 1.0f, (tough ? 0.72f : 0.92f) + 0.16f * Unit());
    if (tough)
    {
        PlayNamed("World/door_bash", at, 1.0f, 0.6f);
    }
    if (!GlassAtOutpost() && m_facility.GetLook().airless && !Pane(window)->indoor)
    {
        // The room's air goes out by it
        AirRush rush;
        rush.at = centre;
        rush.in = WindowInward(*Pane(window));
        const RayHit floor = m_app->GetPhysics().RayCastStatic(centre + rush.in * 0.8f, {0.0f, -1.0f, 0.0f}, 6.0f);
        rush.floor = floor ? floor.position.y : centre.y - 1.3f;
        PlayNamed("World/geyser", at, 1.0f, 0.8f);
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds("World/gas_leak").Pick();
        desc.position = centre;
        desc.loop = true;
        desc.gain = 1.4f;
        desc.pitch = 0.45f;
        desc.nearDistance = 4.0f;
        desc.farDistance = 45.0f;
        rush.sound = desc.sound != kInvalidSound ? m_app->GetAudio().Play(desc) : kInvalidVoice;
        m_airRushes.push_back(rush);
    }
    return true;
}

void PredationGame::ShootStandingGlass(const glm::vec3& from, const glm::vec3& to)
{
    for (BreakingPane& breaking : m_breakingPanes)
    {
        if (breaking.pane == nullptr)
        {
            continue;
        }
        if (const std::optional<glm::vec3> at = breaking.pane->Shot(from, to))
        {
            breaking.still = false;
            const glm::vec3 way = glm::normalize(to - from);
            Burst(*at, way, 10, Particles::GlassGrains(1.4f));
            Burst(*at, -way, 4, Particles::GlassGrains(0.8f));
            PlayNamed("World/glass_hit", *at, 0.9f, 0.95f + 0.2f * Unit());
        }
    }
}

void PredationGame::UpdateBreakingPanes(float dt)
{
    std::vector<PaneBreak::Landing> landed;
    const float gravity = -m_app->GetPhysics().GetGravity().y;
    for (BreakingPane& breaking : m_breakingPanes)
    {
        landed.clear();
        if (breaking.still)
        {
            // Knocked out by whoever comes through
            if (!breaking.pane->Standing())
            {
                continue;
            }
            const FacilityMap::Glass* glass = Pane(breaking.window);
            const auto through = [&](const glm::vec3& feet)
            {
                const glm::vec3 off = glm::abs(feet + glm::vec3(0.0f, 0.9f, 0.0f) - glass->centre) - glass->size * 0.5f;
                return off.x < 0.35f && off.z < 0.35f && off.y < 0.9f;
            };
            if (glass != nullptr && !through(m_player.State().position) &&
                std::none_of(m_avatars.begin(), m_avatars.end(), [&](const std::unique_ptr<RemoteAvatar>& avatar) { return through(avatar->drawn); }) &&
                std::none_of(m_creatures.begin(), m_creatures.end(), [&](const std::unique_ptr<Creature>& creature) { return through(creature->Position()); }))
            {
                continue;
            }
            breaking.pane->LetGo();
            breaking.still = false;
        }
        const bool falling = breaking.pane->Update(dt, gravity, landed);
        breaking.quiet -= dt;
        for (const PaneBreak::Landing& piece : landed)
        {
            // It smashes smaller where it comes down
            const int bits = std::clamp(static_cast<int>(piece.across * 22.0f), 1, 8);
            Burst(piece.at, {0.0f, 1.0f, 0.0f}, bits, Particles::Glass(0.9f));
            Burst(piece.at, {0.0f, 1.0f, 0.0f}, bits + 1, Particles::GlassGrains(1.3f));
            if (breaking.quiet <= 0.0f && piece.across > 0.12f)
            {
                PlayNamed("World/glass_hit", piece.at, std::clamp(piece.across * 1.4f, 0.2f, 0.7f), 1.15f + 0.5f * Unit());
                breaking.quiet = 0.07f + 0.08f * Unit();
            }
        }
        // What lies under it, more of it as it comes down
        const int before = breaking.down * 4 / std::max(breaking.pieces, 1);
        breaking.down += static_cast<int>(landed.size());
        const int after = breaking.down * 4 / std::max(breaking.pieces, 1);
        if (after != before || !falling)
        {
            ShowPaneDown(breaking.window, falling ? static_cast<float>(after) * 0.25f * (1.0f - breaking.pane->StandingShare()) : 1.0f - breaking.pane->StandingShare(), !breaking.pane->Standing());
        }
        breaking.still = !falling;
    }
    // Only so many kept in pieces: the oldest with nothing standing first, tidied to what the window keeps under it
    constexpr size_t kLying = 10;
    constexpr size_t kMost = 24;
    if (m_breakingPanes.size() > kLying)
    {
        auto oldest = std::find_if(m_breakingPanes.begin(), m_breakingPanes.end(), [](const BreakingPane& breaking) { return breaking.still && !breaking.pane->Standing(); });
        if (oldest == m_breakingPanes.end() && m_breakingPanes.size() > kMost && m_breakingPanes.front().still)
        {
            oldest = m_breakingPanes.begin();
        }
        if (oldest != m_breakingPanes.end())
        {
            ShowPaneDown(oldest->window, 1.0f, true);
            m_breakingPanes.erase(oldest);
        }
    }
}

void PredationGame::SendWindowsTo(int player)
{
    for (int window = 0; window < PaneCount(); ++window)
    {
        const FacilityMap::Glass* glass = Pane(window);
        if (glass == nullptr || !glass->broken)
        {
            continue;
        }
        WorldEventMessage event;
        event.kind = WorldEventKind::WindowBroken;
        event.index = static_cast<uint16_t>(window);
        event.position = glass->centre;
        event.direction = glass->Through();
        event.quiet = true;
        if (player >= 0)
        {
            m_host.SendTo(static_cast<uint8_t>(player), event);
        }
        else
        {
            m_host.Broadcast(event);
        }
    }
}

int PredationGame::WindowNear(const glm::vec3& at, float reach, bool whole, bool strong) const
{
    int best = -1;
    float nearest = reach;
    for (int window = 0; window < PaneCount(); ++window)
    {
        const FacilityMap::Glass* glass = Pane(window);
        if (glass->sea || (glass->tough && !strong) || (whole && glass->broken))
        {
            continue;
        }
        const glm::vec3 half = glass->size * 0.5f;
        const float off = glm::distance(at, glm::clamp(at, glass->centre - half, glass->centre + half));
        if (off < nearest)
        {
            nearest = off;
            best = window;
        }
    }
    return best;
}

float PredationGame::OpenToOutside(const glm::vec3& at) const
{
    constexpr float kReach = 16.0f;
    const PhysicsWorld& physics = m_app->GetPhysics();
    float most = 0.0f;
    for (int window = 0; window < PaneCount(); ++window)
    {
        const FacilityMap::Glass* glass = Pane(window);
        const float off = glm::distance(glass->centre, at);
        if (!glass->broken || glass->indoor || off > kReach)
        {
            continue;
        }
        const float share = (1.0f - glm::smoothstep(1.5f, kReach, off)) * std::clamp(0.5f + 0.4f * glass->size.y * std::max(glass->size.x, glass->size.z), 0.5f, 1.0f);
        if (share <= most)
        {
            continue;
        }
        bool open = true;
        const glm::vec3 way = (glass->centre - at) / std::max(off, 1.0e-3f);
        if (off > 0.6f)
        {
            open = !RayCastPastGlass(at, way, off - 0.3f, true);
            // Nor a shut door between
            float gone = 0.0f;
            for (int pass = 0; pass < 5 && open && gone < off - 0.3f; ++pass)
            {
                const RayHit hit = physics.RayCast(at + way * gone, way, off - 0.3f - gone);
                if (!hit)
                {
                    break;
                }
                open = std::none_of(m_world.Doors().begin(), m_world.Doors().end(), [&](const WorldObjects::Door& door) { return door.body == hit.body; });
                gone += hit.distance + 0.05f;
            }
        }
        most = open ? share : most;
    }
    return most;
}

glm::vec3 PredationGame::WindowInward(const FacilityMap::Glass& glass) const
{
    const glm::vec3 through = glass.Through();
    const glm::vec3 inner = glass.centre + through * 0.9f;
    return (GlassAtOutpost() ? m_outpostInteriors.Indoors(inner) : m_facility.Indoors(inner)) ? through : -through;
}

void PredationGame::ClearWindowAir()
{
    for (const AirRush& rush : m_airRushes)
    {
        m_app->GetAudio().Stop(rush.sound);
    }
    m_airRushes.clear();
    m_breakingPanes.clear();
}

void PredationGame::FindOpenings()
{
    for (auto& [id, gap] : m_openings)
    {
        gap.open = false;
    }
    const PhysicsWorld& physics = m_app->GetPhysics();
    const auto found = [&](uint32_t id, const glm::vec3& centre, const glm::vec3& in, float wide, float high, float floor)
    {
        const auto [at, fresh] = m_openings.try_emplace(id);
        Opening& gap = at->second;
        if (floor < -1.0e8f && (fresh || gap.floor < -1.0e8f))
        {
            const RayHit under = physics.RayCastStatic(centre + in * 0.9f, {0.0f, -1.0f, 0.0f}, 8.0f);
            gap.floor = under ? under.position.y : centre.y - high * 0.5f;
        }
        gap.floor = floor < -1.0e8f ? gap.floor : floor;
        gap.centre = centre;
        gap.in = in;
        gap.wide = wide;
        gap.high = high;
        gap.open = true;
    };
    constexpr float kNear = 40.0f;
    for (int window = 0; window < PaneCount(); ++window)
    {
        const FacilityMap::Glass* glass = Pane(window);
        if (glass->broken && !glass->indoor && glm::distance(glass->centre, m_renderEye) < kNear)
        {
            found(static_cast<uint32_t>(window), glass->centre, WindowInward(*glass), std::max(glass->size.x, glass->size.z), glass->size.y, -1.0e9f);
        }
    }
    const bool site = m_map == MapChoice::Facility && m_facility.Built();
    const auto within = [&](const glm::vec3& at) { return site ? m_facility.Indoors(at) : UnderOutpostRoof(at, 0.0f); };
    for (size_t i = 0; i < m_world.Doors().size(); ++i)
    {
        const WorldObjects::Door& door = m_world.Doors()[i];
        if (door.flat || !door.IsOpen())
        {
            continue;
        }
        const glm::quat shut = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::vec3 centre = door.hinge + shut * door.panelOffset;
        if (glm::distance(centre, m_renderEye) > kNear)
        {
            continue;
        }
        const glm::vec3 through = shut * glm::vec3(0.0f, 0.0f, 1.0f);
        const bool one = within(centre + through * 1.1f);
        if (one != within(centre - through * 1.1f))
        {
            found(0x10000u + static_cast<uint32_t>(i), centre, one ? through : -through, door.rollUp ? 2.6f : 1.1f, 2.1f, -1.0e9f);
        }
    }
    const VehicleProp& shuttle = m_facility.Shuttle();
    if (site && shuttle.Built() && !shuttle.Hidden() && m_shuttleDoors[1].at <= 0.0f && !m_cine.Active())
    {
        const CinePose& stands = shuttle.Shown();
        found(0x20000u, stands.Apply({0.0f, 1.9f, 3.7f}), stands.rotation * glm::vec3(0.0f, 0.0f, -1.0f), 3.2f, 2.6f, stands.Apply({0.0f, 0.62f, 3.7f}).y);
    }
}

void PredationGame::UpdateBlownIn(float dt, const glm::vec3& wind, Weather::Kind kind, float amount, bool anew)
{
    if (anew)
    {
        m_openings.clear();
    }
    m_openingsIn -= dt;
    if (m_openingsIn <= 0.0f)
    {
        m_openingsIn = 0.25f;
        FindOpenings();
    }
    const bool rain = kind == Weather::Kind::Rain;
    for (auto& [id, gap] : m_openings)
    {
        const bool blows = gap.open && kind != Weather::Kind::None && amount > 0.05f;
        const float drive = blows ? amount * std::clamp(0.55f + 0.09f * glm::dot(wind, gap.in), 0.3f, 1.4f) : 0.0f;
        // Lying in under a minute, and gone again far slower: snow melts, dust stays
        gap.lain = std::clamp(gap.lain + dt * (rain || !blows ? (m_coverSnowy || rain ? -1.0f / 420.0f : 0.0f) : drive / 40.0f), 0.0f, 1.0f);
        gap.wet = std::clamp(gap.wet + dt * (rain && blows ? drive / 45.0f : -1.0f / 200.0f), 0.0f, 1.0f);
    }
    std::erase_if(m_openings, [](const auto& each) { return !each.second.open && each.second.lain <= 0.0f && each.second.wet <= 0.0f; });
    // The nearest of them, as they are drawn
    std::array<glm::vec4, Environment::kMostBlownIn * 2>& drawn = m_scene.GetEnvironment().blownIn;
    drawn.fill(glm::vec4(0.0f));
    std::vector<std::pair<float, const Opening*>> near;
    for (const auto& [id, gap] : m_openings)
    {
        if (gap.lain > 0.01f || gap.wet > 0.01f)
        {
            near.emplace_back(glm::distance(gap.centre, m_renderEye), &gap);
        }
    }
    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    size_t put = 0;
    for (size_t i = 0; i < near.size() && put < Environment::kMostBlownIn; ++i)
    {
        const Opening& gap = *near[i].second;
        const bool dry = gap.lain >= gap.wet;
        const float much = dry ? gap.lain : gap.wet;
        drawn[put * 2] = {gap.centre.x, gap.floor, gap.centre.z, dry ? much : -much};
        drawn[put * 2 + 1] = {gap.in.x, gap.in.z, gap.wide * 0.5f, 1.0f + 3.4f * much};
        ++put;
    }
}

void PredationGame::UpdateWindowAir(float dt, const glm::vec3& wind, Weather::Kind kind, float amount, const glm::vec3& ground)
{
    if (!m_facility.Built() && !GlassAtOutpost())
    {
        ClearWindowAir();
        return;
    }
    UpdateBreakingPanes(dt);
    PhysicsWorld& physics = m_app->GetPhysics();
    // What the weather blows in
    if (kind != Weather::Kind::None && amount > 0.05f)
    {
        m_blownDue = std::min(m_blownDue + dt, 0.2f);
        constexpr float kEvery = 1.0f / 30.0f;
        for (; m_blownDue >= kEvery; m_blownDue -= kEvery)
        {
            for (const auto& [id, gap] : m_openings)
            {
                if (!gap.open || glm::distance(gap.centre, m_renderEye) > 24.0f)
                {
                    continue;
                }
                const glm::vec3 in = gap.in;
                // Hardest with the wind on it, a little of it eddying in whichever way it blows
                const float drive = std::clamp(0.45f + 0.11f * glm::dot(wind, in), 0.3f, 1.5f);
                const float floor = gap.floor + 0.005f;
                const float wide = gap.wide;
                const glm::vec3 across{in.z, 0.0f, -in.x};
                const auto from = [&] { return gap.centre + in * 0.08f + across * ((Unit() - 0.5f) * wide * 0.94f) + glm::vec3(0.0f, (Unit() - 0.5f) * gap.high * 0.94f, 0.0f); };
                const glm::vec3 aside = across * std::clamp(glm::dot(wind, across) * 0.06f, -0.7f, 0.7f);
                const auto some = [&](float perSecond)
                {
                    const float each = perSecond * amount * drive * std::min(wide * gap.high, 4.0f) * kEvery;
                    return static_cast<int>(each) + (Unit() < each - std::floor(each) ? 1 : 0);
                };
                ParticleLook look;
                look.look = Sprite::Look::Soft;
                look.spread = 0.45f;
                look.bounce = 0.0f;
                look.vary = 0.6f;
                look.speed = 1.2f + 3.4f * drive;
                look.drag = 1.1f;
                if (kind == Weather::Kind::Rain)
                {
                    look.colour = look.endColour = {0.6f, 0.68f, 0.76f};
                    look.alpha = 0.4f;
                    look.size = look.endSize = 0.006f;
                    look.speed = 1.5f + 3.0f * drive;
                    look.gravity = 9.8f;
                    look.drag = 0.2f;
                    look.life = 1.1f;
                    look.smear = 0.03f;
                    look.vanishOnLanding = true;
                    for (int n = some(110.0f); n > 0; --n)
                    {
                        m_particles.Emit(from(), glm::normalize(in + aside - glm::vec3(0.0f, 0.5f, 0.0f)), 1, look, floor);
                    }
                    continue;
                }
                const bool snow = kind == Weather::Kind::Snow;
                const glm::vec3 grain = snow ? glm::vec3(0.9f, 0.93f, 0.97f) : kind == Weather::Kind::Ash ? glm::vec3(0.2f, 0.19f, 0.18f) : ground * glm::vec3(0.95f, 0.88f, 0.78f);
                look.colour = look.endColour = grain;
                look.alpha = 0.85f;
                look.size = snow ? 0.016f : 0.009f;
                look.endSize = look.size * (snow ? 0.6f : 1.0f);
                look.gravity = snow ? 0.9f : kind == Weather::Kind::Ash ? 0.7f : 1.6f;
                look.life = 4.5f;
                for (int n = some(snow ? 110.0f : 150.0f); n > 0; --n)
                {
                    m_particles.Emit(from(), glm::normalize(in + aside - glm::vec3(0.0f, 0.12f, 0.0f)), 1, look, floor);
                }
                // And the fine stuff, hanging in the room
                ParticleLook haze = Particles::Dust(grain, snow ? 1.3f : 1.9f);
                haze.alpha = snow ? 0.1f : 0.22f;
                haze.life = 3.2f;
                haze.speed = look.speed * 0.7f;
                haze.drag = 1.2f;
                haze.gravity = 0.12f;
                haze.firstFrame = 0.35f;
                for (int n = some(snow ? 4.0f : 9.0f); n > 0; --n)
                {
                    m_particles.Emit(from(), glm::normalize(in + aside), 1, haze, floor);
                }
            }
        }
    }
    // The air going out
    constexpr float kRush = 11.0f;
    for (AirRush& rush : m_airRushes)
    {
        rush.age += dt;
        const float left = std::max(1.0f - rush.age / kRush, 0.0f);
        const float hard = left * left;
        if (rush.sound != kInvalidVoice)
        {
            m_app->GetAudio().SetVoiceGain(rush.sound, 1.4f * hard);
        }
        const auto pull = [&](const glm::vec3& at, float reach)
        {
            const glm::vec3 to = rush.at - at;
            const float off = glm::length(to);
            const bool inside = glm::dot(at - rush.at, rush.in) > -0.3f;
            if (off > reach || off < 0.2f || !inside || (off > 0.8f && RayCastPastGlass(at, to / off, off - 0.4f, true)))
            {
                return glm::vec3(0.0f);
            }
            return to / off * (hard * (1.0f - off / reach));
        };
        PlayerState& state = m_player.State();
        if (state.alive && !m_player.IsAttached() && hard > 0.02f)
        {
            const glm::vec3 drawn = pull(state.position + glm::vec3(0.0f, 1.1f, 0.0f), 12.0f);
            state.velocity += glm::vec3(drawn.x, std::max(drawn.y, 0.0f) * 0.3f, drawn.z) * (34.0f * dt);
            m_tremor = std::max(m_tremor, 0.35f * hard * std::min(glm::length(drawn) * 3.0f, 1.0f));
        }
        if (IsAuthority() && hard > 0.05f)
        {
            for (const WorldObjects::Pickup& pickup : m_world.Pickups())
            {
                if (pickup.alive && pickup.body.IsValid() && physics.MotionOf(pickup.body) == BodyMotion::Dynamic)
                {
                    const glm::vec3 drawn = pull(physics.GetTransform(pickup.body).position + glm::vec3(0.0f, 0.1f, 0.0f), 9.0f);
                    if (glm::length(drawn) > 0.05f)
                    {
                        physics.SetLinearVelocity(pickup.body, physics.GetLinearVelocity(pickup.body) + (drawn + glm::vec3(0.0f, 0.35f * glm::length(drawn), 0.0f)) * (26.0f * dt));
                    }
                }
            }
        }
        // Dust and scraps streaming to it, and the breath of it freezing outside
        rush.due += dt * hard;
        const glm::vec3 across{rush.in.z, 0.0f, rush.in.x};
        for (; rush.due > 0.02f; rush.due -= 0.02f)
        {
            const float deep = 1.0f + 6.0f * Unit();
            const glm::vec3 spot{0.0f, rush.floor + 0.1f + 2.2f * Unit() * Unit(), 0.0f};
            glm::vec3 from = rush.at + rush.in * deep + across * ((Unit() - 0.5f) * deep * 1.3f);
            from.y = spot.y;
            const glm::vec3 to = rush.at - from;
            const float off = glm::length(to);
            if (!RayCastPastGlass(from, to / off, std::max(off - 0.3f, 0.1f), true))
            {
                ParticleLook grit = Particles::Chips(glm::vec3(0.5f, 0.49f, 0.46f));
                grit.size = 0.008f;
                grit.endSize = 0.006f;
                grit.gravity = 0.4f;
                grit.drag = 0.0f;
                grit.speed = 5.0f + 9.0f * hard;
                grit.life = off / grit.speed + 0.25f;
                grit.spread = 0.06f;
                grit.smear = 0.02f;
                Burst(from, to / off, 2, grit);
                ParticleLook wisp = Particles::Dust(glm::vec3(0.62f, 0.62f, 0.62f), 0.8f);
                wisp.alpha = 0.1f * hard + 0.03f;
                wisp.speed = grit.speed * 0.8f;
                wisp.drag = 0.0f;
                wisp.spread = 0.08f;
                wisp.life = off / wisp.speed + 0.1f;
                wisp.firstFrame = 0.3f;
                Burst(from, to / off, 1, wisp);
            }
            ParticleLook breath = Particles::Dust(glm::vec3(0.92f, 0.95f, 1.0f), 2.6f);
            breath.alpha = 0.22f * hard;
            breath.speed = 5.0f + 8.0f * hard;
            breath.life = 1.4f;
            breath.drag = 1.4f;
            breath.spread = 0.3f;
            breath.gravity = 0.0f;
            Burst(rush.at - rush.in * 0.2f, -rush.in, 1, breath);
        }
    }
    std::erase_if(m_airRushes,
                  [&](const AirRush& rush)
                  {
                      if (rush.age < kRush)
                      {
                          return false;
                      }
                      m_app->GetAudio().Stop(rush.sound);
                      return true;
                  });
}

void PredationGame::UpdateWindows(float dt)
{
    if (!IsAuthority() || !m_facility.Built())
    {
        return;
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        glm::vec3 at;
        glm::vec3 way;
        if (creature->TakeWindowLeap(at, way))
        {
            BreakWindow(WindowNear(at, 1.4f, true), at, way * 5.0f, -1);
        }
    }
    if (m_giant)
    {
        glm::vec3 at;
        glm::vec3 way;
        if (m_giant->TakeWindowSmash(at, way))
        {
            if (const int window = WindowNear(at, 1.6f, true, true); window >= 0)
            {
                BreakWindow(window, at, way * 9.0f, -1);
            }
            // Or the door it felt for pushed in
            for (size_t door = 0; door < m_world.Doors().size(); ++door)
            {
                const WorldObjects::Door& each = m_world.Doors()[door];
                const glm::vec3 middle = each.hinge + glm::angleAxis(each.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * each.panelOffset;
                if (glm::distance(middle, at) < 0.5f && !each.IsOpen())
                {
                    ShareSound("World/door_bash", at, 1.0f);
                    OpenDoorForCreature(static_cast<int>(door));
                }
            }
        }
    }
    if (m_windowsNavIn > 0.0f && (m_windowsNavIn -= dt) <= 0.0f)
    {
        RequestNavRebuild();
    }
}

void PredationGame::AddWindowLinks(std::vector<NavMesh::Link>& links) const
{
    const PhysicsWorld& physics = m_app->GetPhysics();
    for (int window = 0; window < PaneCount(); ++window)
    {
        const FacilityMap::Glass& glass = *Pane(window);
        if ((glass.tough && !glass.broken) || std::max(glass.size.x, glass.size.z) < 0.7f || glass.size.y < 0.7f)
        {
            continue;
        }
        const float sill = glass.centre.y - glass.size.y * 0.5f;
        NavMesh::Link link;
        const bool wide = std::max(glass.size.x, glass.size.z) >= 1.25f && glass.size.y >= 1.05f;
        link.flag = wide ? (glass.broken ? NavMesh::kWindowWideOpen : NavMesh::kWindowWide) : (glass.broken ? NavMesh::kWindowOpen : NavMesh::kWindow);
        bool both = true;
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 from{glass.centre.x + glass.Through().x * side * 0.95f, sill + 0.1f, glass.centre.z + glass.Through().z * side * 0.95f};
            const RayHit floor = physics.RayCastStatic(from, {0.0f, -1.0f, 0.0f}, 2.0f);
            both = both && floor && floor.normal.y > 0.8f;
            (side < 0.0f ? link.from : link.to) = floor.position;
        }
        if (both)
        {
            links.push_back(link);
        }
    }
}

} // namespace pred
