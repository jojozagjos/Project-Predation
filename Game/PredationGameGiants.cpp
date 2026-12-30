#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Game/PredationGameShared.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

// The giants (Giant)

namespace pred
{
GiantWorld PredationGame::GiantWorldHere()
{
    GiantWorld world;
    if (!m_facility.Built())
    {
        return world;
    }
    const SiteMap& site = m_facility;
    PhysicsWorld& physics = m_app->GetPhysics();
    world.ground = [&site](float x, float z) { return site.Terrain().GroundHeight(x, z); };
    world.water = [&site](const glm::vec3& at, float& surface) { return site.WaterAt(at, surface); };
    world.roofed = [&site](const glm::vec3& at) { return site.Indoors(at) || site.Sealed(at); };
    world.clear = [this, &physics](const glm::vec3& from, const glm::vec3& to)
    {
        const glm::vec3 along = to - from;
        const float length = glm::length(along);
        if (length < 1.0f)
        {
            return true;
        }
        const glm::vec3 way = along / length;
        if (RayCastPastGlass(from, way, length - 0.6f, true))
        {
            return false;
        }
        glm::vec3 start = from;
        float left = length - 0.6f;
        for (int pass = 0; pass < 6 && left > 0.0f; ++pass)
        {
            const RayHit hit = physics.RayCast(start, way, left);
            if (!hit)
            {
                return true;
            }
            for (const WorldObjects::Door& door : m_world.Doors())
            {
                if (door.body == hit.body)
                {
                    return false;
                }
            }
            const float past = hit.distance + 0.05f;
            start += way * past;
            left -= past;
        }
        return true;
    };
    world.slide = [&physics](const glm::vec3& from, const glm::vec3& to, float thick)
    {
        glm::vec3 at = from;
        glm::vec3 left = to - from;
        for (int pass = 0; pass < 2; ++pass)
        {
            const float length = glm::length(left);
            if (length < 1.0e-3f)
            {
                break;
            }
            const glm::vec3 way = left / length;
            const RayHit hit = physics.RayCastStatic(at, way, length + thick);
            // In something already, it is let out of it
            if (!hit || glm::dot(hit.normal, way) >= 0.0f || hit.distance < 1.0e-3f)
            {
                return at + left;
            }
            // Up to it, and the rest of the way along its face
            const float gone = std::clamp(hit.distance - thick / std::max(-glm::dot(hit.normal, way), 0.35f), 0.0f, length);
            at += way * gone;
            left -= way * gone;
            left -= hit.normal * glm::dot(left, hit.normal);
        }
        return at;
    };
    // The nearest window or door somebody could be got at through
    world.window = [this](const glm::vec3& chest, glm::vec3& at, glm::vec3& out)
    {
        const FacilityMap::Glass* best = nullptr;
        float nearest = 6.5f;
        for (int window = 0; window < m_facility.WindowCount(); ++window)
        {
            const FacilityMap::Glass* glass = m_facility.Window(window);
            const float off = glm::distance(glass->centre, chest);
            if (glass->indoor || glass->sea || off >= nearest)
            {
                continue;
            }
            const glm::vec3 way = (chest - glass->centre) / std::max(off, 1.0e-3f);
            if (off > 0.6f && RayCastPastGlass(glass->centre, way, off - 0.3f, true))
            {
                continue;
            }
            nearest = off;
            best = glass;
        }
        // Or a door in the outside wall, not an airlock's nor one that is locked
        for (const WorldObjects::Door& door : m_world.Doors())
        {
            if (door.locked || door.partner >= 0 || door.panelOffset.y < 0.8f || door.panelOffset.x < 0.4f)
            {
                continue;
            }
            const glm::quat shut = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 middle = door.hinge + shut * door.panelOffset;
            const float off = glm::distance(middle, chest);
            if (off >= nearest || std::abs(middle.y - chest.y) > 1.8f)
            {
                continue;
            }
            const glm::vec3 across = shut * glm::vec3(0.0f, 0.0f, 1.0f);
            const bool one = m_facility.Indoors(middle + across * 1.3f);
            const bool two = m_facility.Indoors(middle - across * 1.3f);
            if (one == two)
            {
                continue;
            }
            const glm::vec3 in = middle + across * (one ? 0.5f : -0.5f);
            const glm::vec3 way = chest - in;
            if (glm::length(way) > 0.6f && RayCastPastGlass(in, glm::normalize(way), glm::length(way) - 0.3f, true))
            {
                continue;
            }
            nearest = off;
            best = nullptr;
            at = middle;
            out = one ? -across : across;
        }
        if (best == nullptr)
        {
            return nearest < 6.5f;
        }
        at = best->centre;
        out = best->Through() * (glm::dot(chest - best->centre, best->Through()) > 0.0f ? -1.0f : 1.0f);
        return true;
    };
    // The nearest window onto the sea they could be seen through
    world.seaWindow = [this](const glm::vec3& chest, glm::vec3& at, glm::vec3& out)
    {
        const FacilityMap::Glass* best = nullptr;
        float nearest = 14.0f;
        for (int window = 0; window < m_facility.WindowCount(); ++window)
        {
            const FacilityMap::Glass& glass = *m_facility.Window(window);
            const float off = glm::distance(glass.centre, chest);
            if (!glass.sea || glass.indoor || off >= nearest || std::abs(glass.Through().y) > 0.5f)
            {
                continue;
            }
            const glm::vec3 way = (chest - glass.centre) / std::max(off, 1.0e-3f);
            if (off > 0.6f && RayCastPastGlass(glass.centre, way, off - 0.3f, true))
            {
                continue;
            }
            nearest = off;
            best = &glass;
        }
        if (best == nullptr)
        {
            return false;
        }
        at = best->centre;
        out = best->Through() * (glm::dot(chest - best->centre, best->Through()) > 0.0f ? -1.0f : 1.0f);
        return true;
    };
    // How high what is built stands at a place, over the ground there
    world.builtUp = [&site](float x, float z)
    {
        const float ground = site.Terrain().GroundHeight(x, z);
        const float roof = site.Plan().RoofOver({x, z}, 6.0f);
        float highest = roof > -1.0e8f ? std::max(roof - ground, 1.0f) : 0.0f;
        // What stands out in the open big enough to matter
        const auto standing = [&](const glm::vec3& middle, float radius, float top)
        {
            const glm::vec2 apart{x - middle.x, z - middle.z};
            if (glm::dot(apart, apart) < radius * radius)
            {
                highest = std::max(highest, std::max(top - ground, 1.0f));
            }
        };
        const SitePlan& plan = site.Plan();
        standing(plan.landing, 16.0f, plan.landing.y + 8.0f);
        for (const SitePlan::Block& block : plan.blocks)
        {
            if (block.kind == SitePlan::BlockKind::Pad || block.kind == SitePlan::BlockKind::Tank || block.kind == SitePlan::BlockKind::Mast ||
                block.kind == SitePlan::BlockKind::Container)
            {
                standing(block.centre, std::max(block.size.x, block.size.z) * 0.6f + 6.0f, block.centre.y + block.size.y * 0.5f);
            }
        }
        return highest;
    };
    // Not a half-fallen one's
    world.roof = [&site](float x, float z) { return site.Plan().RoofOver({x, z}, 0.0f, false); };
    // What stands of each building, once for the frame: a half-fallen one in pieces round what has gone
    struct Stood
    {
        glm::vec2 low;
        glm::vec2 high;
        float top;
    };
    std::vector<Stood> stood;
    for (const FacilityLayout& building : site.Plan().buildings)
    {
        Stood whole{};
        if (!SitePlan::StandingFootprint(building, 0.0f, whole.low, whole.high))
        {
            continue;
        }
        whole.top = building.origin.y + static_cast<float>(building.floors) * FacilityLayout::kStorey;
        if (building.ruin.max.x < building.ruin.min.x)
        {
            stood.push_back(whole);
            continue;
        }
        const glm::vec2 corner{building.origin.x, building.origin.z};
        const glm::vec2 gone0 = glm::max(corner + glm::vec2(building.ruin.min) * FacilityLayout::kCell, whole.low);
        const glm::vec2 gone1 = glm::min(corner + glm::vec2(building.ruin.max + glm::ivec2(1)) * FacilityLayout::kCell, whole.high);
        for (const Stood& piece : {Stood{whole.low, {gone0.x, whole.high.y}, whole.top}, Stood{{gone1.x, whole.low.y}, whole.high, whole.top},
                                   Stood{{whole.low.x, whole.low.y}, {whole.high.x, gone0.y}, whole.top}, Stood{{whole.low.x, gone1.y}, whole.high, whole.top}})
        {
            if (piece.high.x - piece.low.x > 0.5f && piece.high.y - piece.low.y > 0.5f)
            {
                stood.push_back(piece);
            }
        }
    }
    world.outOf = [&site, stood](const glm::vec3& at, float pad, const glm::vec3& from)
    {
        glm::vec3 p = at;
        for (const Stood& building : stood)
        {
            const glm::vec2 low = building.low - pad;
            const glm::vec2 high = building.high + pad;
            if (p.x <= low.x || p.x >= high.x || p.z <= low.y || p.z >= high.y || building.top + pad <= p.y || site.Plan().RoofOver({p.x, p.z}, pad) + pad <= p.y)
            {
                continue;
            }
            const float up = building.top + pad - p.y;
            const float west = p.x - low.x;
            const float east = high.x - p.x;
            const float north = p.z - low.y;
            const float south = high.y - p.z;
            // On the side it came from, or up over the edge
            constexpr float kNear = 0.03f;
            constexpr float kShallow = 1.2f;
            const bool over = from.y >= p.y + up - kNear;
            const bool ofWest = from.x <= low.x + kNear;
            const bool ofEast = from.x >= high.x - kNear;
            const bool ofNorth = from.z <= low.y + kNear;
            const bool ofSouth = from.z >= high.y - kNear;
            const bool within = !over && !ofWest && !ofEast && !ofNorth && !ofSouth;
            constexpr float kShut = 1.0e9f;
            const float ways[5] = {within || over || up < kShallow ? up : kShut, within || ofWest ? west : kShut, within || ofEast ? east : kShut,
                                   within || ofNorth ? north : kShut, within || ofSouth ? south : kShut};
            switch (std::min_element(std::begin(ways), std::end(ways)) - std::begin(ways))
            {
            case 0:
                p.y += up;
                break;
            case 1:
                p.x = low.x;
                break;
            case 2:
                p.x = high.x;
                break;
            case 3:
                p.z = low.y;
                break;
            default:
                p.z = high.y;
                break;
            }
        }
        return p;
    };
    world.over = [stood](const glm::vec3& from, const glm::vec3& to, float pad, std::vector<glm::vec3>& by)
    {
        std::vector<std::pair<float, glm::vec3>> found;
        const glm::vec3 way = to - from;
        for (const Stood& building : stood)
        {
            const glm::vec2 low = building.low - pad + 0.05f;
            const glm::vec2 high = building.high + pad - 0.05f;
            float in = 0.0f;
            float out = 1.0f;
            const float starts[2] = {from.x, from.z};
            const float ways[2] = {way.x, way.z};
            for (int axis = 0; axis < 2; ++axis)
            {
                if (std::abs(ways[axis]) < 1.0e-4f)
                {
                    out = starts[axis] > low[axis] && starts[axis] < high[axis] ? out : -1.0f;
                    continue;
                }
                const float a = (low[axis] - starts[axis]) / ways[axis];
                const float b = (high[axis] - starts[axis]) / ways[axis];
                in = std::max(in, std::min(a, b));
                out = std::min(out, std::max(a, b));
            }
            if (in >= out)
            {
                continue;
            }
            const float top = building.top + pad + 0.15f;
            for (const float t : {in, out})
            {
                const glm::vec3 p = from + way * t;
                if (t > 0.0f && t < 1.0f && p.y < top)
                {
                    found.push_back({t, {p.x, top, p.z}});
                }
            }
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [t, p] : found)
        {
            by.push_back(p);
        }
    };
    const SitePlan& plan = site.Plan();
    world.middle = glm::vec2(plan.origin.x, plan.origin.z) + glm::vec2(plan.size * 0.5f);
    world.reach = std::max(plan.size * 0.5f + 140.0f, 220.0f);
    return world;
}

bool PredationGame::InSiteShuttle(const glm::vec3& at) const
{
    return InShuttle(m_facility.Shuttle(), at);
}

bool PredationGame::InShuttle(const VehicleProp& shuttle, const glm::vec3& at) const
{
    CinePose cabin;
    if (!shuttle.Built() || !shuttle.SocketShown("lamp", cabin))
    {
        return false;
    }
    glm::vec3 low;
    glm::vec3 high;
    ShipSpec::ShuttleCabinBounds(cabin, low, high);
    return glm::all(glm::greaterThan(at, low - glm::vec3(0.4f))) && glm::all(glm::lessThan(at, high + glm::vec3(0.4f)));
}

bool PredationGame::SpawnGiant(GiantKind kind, uint32_t seed, const glm::vec3& at, float yaw)
{
    if (!m_facility.Built())
    {
        return false;
    }
    glm::vec3 from = at;
    if (kind == GiantKind::Swimmer)
    {
        // Where the whole of it lies clear of what is built, its head as near that way as can be
        const GiantWorld world = GiantWorldHere();
        const auto clearFor = [&](const glm::vec3& head, float way)
        {
            constexpr float kLongest = 150.0f;
            for (float along = 0.0f; along < kLongest; along += 4.0f)
            {
                const glm::vec3 p = head + glm::vec3(std::sin(way), 0.0f, std::cos(way)) * along;
                for (const float side : {-6.0f, 0.0f, 6.0f})
                {
                    if (world.builtUp(p.x + std::cos(way) * side, p.z - std::sin(way) * side) > 0.0f)
                    {
                        return along;
                    }
                }
            }
            return kLongest;
        };
        float best = -1.0f;
        const glm::vec3 wanted = at;
        const float wantedYaw = yaw;
        for (const float out : {0.0f, 25.0f, 50.0f, 80.0f})
        {
            for (int k = 0; k < (out > 0.0f ? 8 : 1) && best < 149.0f; ++k)
            {
                const float a = glm::two_pi<float>() * static_cast<float>(k) / 8.0f;
                const glm::vec3 head = wanted + glm::vec3(std::sin(a), 0.0f, std::cos(a)) * out;
                for (int turn = 0; turn < 16; ++turn)
                {
                    const float way = wantedYaw + (turn % 2 == 0 ? 1.0f : -1.0f) * glm::two_pi<float>() * static_cast<float>((turn + 1) / 2) / 16.0f;
                    if (const float clear = clearFor(head, way); clear > best + 1.0f)
                    {
                        best = clear;
                        from = head;
                        yaw = way;
                    }
                }
            }
        }
    }
    m_giant = std::make_unique<Giant>(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), kind, seed, from, yaw);
    return true;
}

bool PredationGame::GiantLamp(size_t which, PunctualLight& lamp) const
{
    if (!m_giant || which >= m_giant->LampCount())
    {
        return false;
    }
    const Giant::Beam beam = m_giant->Searchlight(which);
    if (beam.strength < 0.02f)
    {
        return false;
    }
    lamp.position = beam.from + beam.way * 0.5f;
    lamp.direction = beam.way;
    lamp.color = beam.colour;
    // As bright on the ground whatever its height
    const float down = std::max(m_giant->Size() * 1.5f, 20.0f);
    lamp.intensity = 1.25f * down * down * beam.strength;
    lamp.range = Giant::kBeamReach;
    lamp.innerAngle = Giant::kBeamAngle * 0.75f;
    lamp.outerAngle = Giant::kBeamAngle * 1.15f;
    lamp.sourceRadius = 0.5f;
    lamp.bounce = 0.0f;
    lamp.shadowKey = 0x70C60001u + static_cast<uint32_t>(which);
    // Past its own hood
    lamp.shadowsAllFrom = m_giant->Size() * 0.06f + 1.0f;
    return true;
}

void PredationGame::GiantBeam(std::vector<Sprite>& out, const glm::vec3& eye) const
{
    for (size_t which = 0; m_giant && which < m_giant->LampCount(); ++which)
    {
        PunctualLight lamp;
        if (!GiantLamp(which, lamp))
        {
            continue;
        }
        const Giant::Beam beam = m_giant->Searchlight(which);
        const RayHit ground = m_app->GetPhysics().RayCastStatic(beam.from + beam.way * 4.0f, beam.way, Giant::kBeamReach);
        const float reach = ground ? ground.distance + 4.0f : Giant::kBeamReach;
        // Hardly there in daylight, thick in the dark
        const Environment& air = m_scene.GetEnvironment();
        const float day = glm::dot(air.ambientSky * 1.4f + air.sunColor * air.sunIntensity * 0.5f, glm::vec3(0.33f));
        const float strength = beam.strength * glm::mix(1.0f, 0.12f, glm::smoothstep(0.03f, 0.7f, day));
        const float spread = std::tan(glm::radians(Giant::kBeamAngle));
        // Straight down it, it is a glare and not a shaft
        const glm::vec3 toEye = eye - beam.from;
        for (float along = 1.0f; along < reach;)
        {
            const float across = m_giant->Size() * 0.035f + along * spread * 2.0f;
            Sprite puff;
            puff.at = beam.from + beam.way * along;
            puff.size = across;
            puff.colour = lamp.color * glm::mix(1.5f, 0.9f, along / Giant::kBeamReach);
            // Thin where it starts, and gone before it is into what it falls on
            const float start = glm::mix(0.25f, 1.0f, glm::smoothstep(2.0f, 26.0f, along));
            const float end = 1.0f - glm::smoothstep(reach - across * 1.2f, reach, along);
            puff.alpha = 0.05f * strength * start * end * (1.0f - 0.6f * along / Giant::kBeamReach) * glm::smoothstep(across * 0.3f, across * 1.4f, glm::distance(puff.at, eye));
            if (puff.alpha > 0.001f)
            {
                out.push_back(puff);
            }
            along += across * 0.3f;
        }
        // The lamp itself, blinding from in its beam
        const float away = glm::length(toEye);
        const float into = away > 1.0f ? glm::smoothstep(std::cos(glm::radians(26.0f)), 1.0f, glm::dot(toEye / away, beam.way)) : 0.0f;
        if (!m_app->GetPhysics().RayCastStatic(beam.from + toEye * (3.0f / std::max(away, 3.0f)), toEye / std::max(away, 1.0f), std::max(away - 4.0f, 0.1f)))
        {
            // A small hot heart, and round it haloes each wider and much fainter than the last
            const float dimmed = beam.strength * glm::mix(1.0f, 0.3f, glm::smoothstep(0.03f, 0.7f, day));
            const float heart = m_giant->Size() * 0.035f;
            for (int k = 0; k < 6; ++k)
            {
                const float wider = std::pow(1.75f, static_cast<float>(k));
                Sprite glare;
                glare.at = beam.from + toEye * (std::min(m_giant->Size() * 0.045f, away * 0.5f) / std::max(away, 0.4f));
                glare.size = heart * wider;
                glare.glow = 1.0f;
                glare.colour = glm::mix(lamp.color, glm::vec3(1.0f), k == 0 ? 0.6f : 0.0f);
                glare.alpha = dimmed * glm::mix(k < 2 ? 0.35f : 0.0f, 1.6f, into) / std::pow(wider, 1.5f);
                out.push_back(glare);
            }
        }
    }
}

void PredationGame::ClearGiant()
{
    ReleaseGiantHold("gone");
    m_giant.reset();
}

void PredationGame::UpdateGiant(float dt)
{
    if (!m_giant)
    {
        return;
    }
    if (IsAuthority() && CreaturesFrozen() && !m_giant->Dead() && !m_giant->PosedSkin().empty())
    {
        if (m_giantHeld >= 0)
        {
            ReleaseGiantHold("frozen");
        }
        return;
    }
    const GiantWorld world = GiantWorldHere();
    if (IsAuthority())
    {
        // Everybody, as it could know them
        std::vector<GiantSensed> people;
        const auto sense = [&](int id, const glm::vec3& feet, const glm::vec3& velocity, PlayerStance stance, bool alive, bool torch, float yaw, float pitch)
        {
            GiantSensed who;
            who.look = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
            who.id = id;
            who.feet = feet;
            who.velocity = velocity;
            who.height = BodyHeight(stance);
            who.alive = alive;
            who.torch = torch;
            who.light = LightAt(feet, torch || (id == LocalPlayerId() && m_flareBurn > 0.0f));
            const glm::vec3 chest = feet + glm::vec3(0.0f, 1.0f, 0.0f);
            who.roofed = m_facility.Indoors(chest) || m_facility.Sealed(chest) || InSiteShuttle(chest);
            float surface = 0.0f;
            who.inWater = !who.roofed && m_facility.WaterAt(chest, surface) > 0.0f && chest.y < surface + 0.3f;
            people.push_back(who);
        };
        const PlayerState& local = m_player.State();
        sense(LocalPlayerId(), local.position, local.velocity, local.stance, local.alive && m_hidingSpot < 0, m_torchOn, m_lookYaw, m_lookPitch);
        if (m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : m_host.Remotes())
            {
                if (remote.id != LocalPlayerId())
                {
                    sense(remote.id, remote.position, remote.velocity, remote.stance, remote.alive, remote.torchOn, remote.yaw, remote.pitch);
                }
            }
        }
        m_giant->Think(world, people, m_creatureClock, dt);
        for (const Giant::Blow& blow : m_giant->TakeBlows())
        {
            if (blow.grab)
            {
                // Taken up: held where it holds them until it is done with them
                m_giantHeld = blow.player;
                m_giantStruggle = 0.0f;
                if (m_sessionMode == SessionMode::Host)
                {
                    m_host.TakeJumpPresses(static_cast<uint8_t>(m_giantHeld)); // jumps from before it had them do not count
                }
                ShareSound("Creature/grab", blow.at, 0.8f);
            }
            // Let go only when it lets go (Giant::Blow::release)
            if (blow.release && blow.player == m_giantHeld)
            {
                ReleaseGiantHold(m_giant->Goal().c_str());
            }
            // A leviathan's bite heard as it lands
            if (blow.damage > 0.0f && m_giant->Kind() == GiantKind::Swimmer)
            {
                ShareGiant("Creature/bite", blow.at, 1.0f, 0.5f);
            }
            if (blow.damage > 0.0f)
            {
                ApplyPlayerDamage(static_cast<uint8_t>(blow.player), blow.damage, kNoKiller, glm::normalize(blow.push + glm::vec3(0.0f, 0.01f, 0.0f)), "giant");
            }
            if (blow.player == LocalPlayerId() && glm::length(blow.push) > 0.0f)
            {
                m_player.State().velocity += blow.push;
            }
        }
        UpdateGiantHold(dt);
        // The leviathan heard in the water now and then
        if (m_giant->Kind() == GiantKind::Swimmer && !m_giant->Dead() && !m_giant->Lying() && m_creatureClock >= m_giantMoanAt)
        {
            m_giantMoanAt = m_creatureClock + 18.0f + static_cast<float>(std::rand() % 22);
            ShareGiant(std::rand() % 2 == 0 ? "Creature/call" : "Creature/growl", m_giant->Head(), 1.0f, 0.22f + 0.06f * static_cast<float>(std::rand() % 4) / 4.0f);
        }
        // Its rush heard, a roar coming at you through the water
        if (m_giant->TakeRush())
        {
            ShareGiant("Creature/lunge", m_giant->Head(), 1.0f, 0.4f);
        }
        if (m_giant->TakeCall())
        {
            ShareGiant("Creature/call", m_giant->Head(), 1.0f, m_giant->Kind() == GiantKind::Swimmer ? 0.3f : 0.38f);
        }
    }
    m_giant->SetSwayClock(m_campaignOpen ? static_cast<float>(std::fmod(m_campaign.clock, 36000.0)) : m_creatureClock);
    m_giant->Animate(world, m_creatureClock, dt);
    GiantWake(dt);
    // Up out of the silt, the bed thrown up all along where it lay
    if (const std::vector<glm::vec3> silt = m_giant->TakeSilt(); !silt.empty())
    {
        const std::vector<float>& thick = m_giant->SpineRadii();
        for (size_t k = 0; k < silt.size(); ++k)
        {
            const float r = k < thick.size() ? thick[k] : 1.0f;
            const float floor = m_facility.Terrain().GroundHeight(silt[k].x, silt[k].z);
            ParticleLook cloud = Particles::Dust(m_facility.GroundTint(silt[k].x, silt[k].z) * 0.8f, 1.6f + r * 1.5f);
            cloud.alpha = 0.34f;
            cloud.life = 6.0f;
            cloud.speed = 2.6f;
            cloud.spread = 0.95f;
            cloud.drag = 1.6f;
            m_particles.Emit(glm::vec3(silt[k].x, floor + 0.4f, silt[k].z), {0.0f, 1.0f, 0.0f}, 7, cloud, floor + 0.02f);
        }
        m_tremor = std::max(m_tremor, std::clamp(1.0f - glm::distance(m_giant->Head(), m_renderEye) / 60.0f, 0.0f, 1.0f));
        PlayGiant("Creature/lunge", m_giant->Head(), 1.0f, 0.32f);
    }
    // A leviathan's body is solid to whoever is in the water with it
    if (m_giant->Kind() == GiantKind::Swimmer && m_player.State().alive && m_giantHeld != LocalPlayerId())
    {
        PlayerState& state = m_player.State();
        const glm::vec3 chest = state.position + glm::vec3(0.0f, 0.9f, 0.0f);
        const glm::vec3 out = m_giant->OutOfBody(chest, 0.45f);
        const float deep = glm::length(out);
        if (deep > 0.01f)
        {
            const glm::vec3 way = out / deep;
            const float into = glm::dot(state.velocity, way);
            if (into < 0.0f)
            {
                state.velocity -= way * into;
            }
            state.velocity += way * std::min(deep * 10.0f, 7.0f);
        }
    }
    // Dead, it comes down on whoever is under it
    if (IsAuthority() && m_giant->Dead())
    {
        const auto under = [&](uint8_t id, const PlayerState& state)
        {
            const glm::vec3 middle = state.position + glm::vec3(0.0f, 1.1f, 0.0f);
            if (state.alive && m_giant->FallingOn(middle, 0.9f))
            {
                const glm::vec3 off = middle - m_giant->Limp().Centre();
                ApplyPlayerDamage(id, 1000.0f, kNoKiller, glm::normalize(glm::vec3(off.x, 0.01f, off.z)), "giant");
            }
        };
        under(LocalPlayerId(), m_player.State());
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (const RemoteAvatar* avatar = AvatarFor(remote.id))
            {
                under(remote.id, avatar->state);
            }
        }
    }
    // Its feet coming down
    for (const glm::vec3& foot : m_giant->TakeFootfalls())
    {
        PlayGiant("Creature/step_heavy", foot, 1.0f, std::clamp(0.55f - m_giant->Size() * 0.008f, 0.28f, 0.45f));
        GiantStep(foot, 0.45f);
        const float away = glm::distance(foot, m_renderEye);
        // Felt within one and a half times its size
        m_tremor = std::max(m_tremor, std::clamp(1.0f - away / (m_giant->Size() * 1.5f), 0.0f, 1.0f));
        MakeNoise(NoiseKind::Impact, foot, 60.0f, -1);
        // Nothing that size is held up by thin ice
        std::vector<SiteMap::IcePlace>& ice = m_facility.Ice();
        for (size_t k = 0; IsAuthority() && k < ice.size(); ++k)
        {
            if (!ice[k].ice.Open() && glm::distance(ice[k].ice.at, glm::vec2(foot.x, foot.z)) < ice[k].ice.reach + 1.0f)
            {
                ice[k].ice.strain = 1.0f;
                ShareIce(static_cast<int>(k), -1, false);
            }
        }
    }
    // Its blow coming down
    for (const glm::vec3& slam : m_giant->TakeSlams())
    {
        PlayGiant("Creature/step_heavy", slam, 1.0f, 0.25f);
        PlayGiant("World/door_bash", slam, 1.0f, 0.35f);
        GiantStep(slam, 1.0f);
        const float away = glm::distance(slam, m_renderEye);
        m_tremor = std::max(m_tremor, 1.6f * std::clamp(1.0f - away / (m_giant->Size() * 1.2f), 0.0f, 1.0f));
        MakeNoise(NoiseKind::Impact, slam, 120.0f, -1);
        PlayerState& state = m_player.State();
        const glm::vec3 off{state.position.x - slam.x, 0.0f, state.position.z - slam.z};
        const float near = glm::length(off);
        if (state.alive && near < 9.0f && !m_player.IsAttached())
        {
            const glm::vec3 way = near > 0.1f ? off / near : glm::vec3(1.0f, 0.0f, 0.0f);
            const float hard = 1.0f - near / 9.0f;
            state.velocity += way * (4.0f + 7.0f * hard) + glm::vec3(0.0f, 2.5f + 3.0f * hard, 0.0f);
        }
    }
}

void PredationGame::GiantStep(const glm::vec3& at, float hard)
{
    if (!m_giant || glm::distance(at, m_renderEye) > 260.0f)
    {
        return;
    }
    const float size = m_giant->Size();
    float surface = 0.0f;
    if (m_facility.WaterAt(at + glm::vec3(0.0f, 0.1f, 0.0f), surface) > 0.15f)
    {
        m_splashes.Heave(glm::vec3(at.x, surface, at.z), size * 0.09f * (0.6f + hard), 0.4f + 0.6f * hard, {0.8f, 0.86f, 0.9f});
        return;
    }
    if (hard > 0.6f)
    {
        PressBlow(at, size * 0.07f, 0.16f);
    }
    else
    {
        m_landings.push_back({-1, at, 0.28f, m_giant->FootReach(), 4.5f});
    }
    // The ground thrown out from under it, low and all round, and what was loose on it
    const glm::vec3 ground = m_facility.GroundTint(at.x, at.z);
    const float round = size * 0.045f;
    ParticleLook dust = Particles::PadGrit(ground);
    dust.speed = 5.0f + 11.0f * hard;
    dust.size = 0.5f + size * 0.012f;
    dust.endSize = 2.2f + size * 0.06f * hard;
    dust.life = 1.4f + 1.6f * hard;
    dust.alpha = 0.22f + 0.24f * hard;
    dust.drag = 2.4f;
    ParticleLook bits = Particles::Chips(ground * 0.7f);
    bits.size = bits.endSize = 0.035f + 0.05f * hard;
    bits.speed = 3.5f + 6.0f * hard;
    bits.spread = 0.4f;
    const int around = 10 + static_cast<int>(16.0f * hard);
    for (int k = 0; k < around; ++k)
    {
        const float a = glm::two_pi<float>() * (static_cast<float>(k) + Random01()) / static_cast<float>(around);
        const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
        const glm::vec3 from = at + out * round + glm::vec3(0.0f, 0.25f, 0.0f);
        m_particles.Emit(from, glm::normalize(out + glm::vec3(0.0f, 0.12f, 0.0f)), hard > 0.6f ? 2 : 1, dust, at.y + 0.02f);
        m_particles.Emit(from, glm::normalize(out + glm::vec3(0.0f, 1.0f, 0.0f)), hard > 0.6f ? 4 : 1, bits, at.y + 0.02f);
    }
    if (hard > 0.6f)
    {
        ParticleLook hangs = Particles::Dust(ground, 3.0f + size * 0.07f);
        hangs.alpha = 0.26f;
        hangs.life = 3.4f;
        hangs.speed = 2.2f;
        hangs.spread = 0.9f;
        m_particles.Emit(at + glm::vec3(0.0f, 0.6f, 0.0f), {0.0f, 1.0f, 0.0f}, 9, hangs, at.y + 0.02f);
    }
}

void PredationGame::UpdateGiantHold(float dt)
{
    if (m_giantHeld < 0 || !m_giant)
    {
        return;
    }
    if (m_giant->Holding() != m_giantHeld)
    {
        ReleaseGiantHold("it let go");
        return;
    }
    // Struggling
    int presses = 0;
    if (m_giantHeld == LocalPlayerId())
    {
        presses = m_lastInput.jump && !m_giantJumpWasDown ? 1 : 0;
        m_giantJumpWasDown = m_lastInput.jump;
    }
    else if (m_sessionMode == SessionMode::Host)
    {
        presses = m_host.TakeJumpPresses(static_cast<uint8_t>(m_giantHeld));
    }
    m_giantStruggle = std::max(m_giantStruggle + 0.06f * static_cast<float>(presses) - 0.04f * dt, 0.0f);
    if (m_sessionMode == SessionMode::Host && m_giantHeld != LocalPlayerId())
    {
        m_host.SetStruggle(static_cast<uint8_t>(m_giantHeld), std::min(m_giantStruggle, 1.0f));
    }
    if (m_giantStruggle >= 1.0f)
    {
        m_giant->Drop(m_creatureClock, "they struggled free");
        ReleaseGiantHold("struggled free");
        return;
    }
    PinPlayer(static_cast<uint8_t>(m_giantHeld), kGiantHolder, m_giant->HoldPoint(), m_giant->Yaw());
}

void PredationGame::ReleaseGiantHold(const char* why)
{
    if (m_giantHeld < 0)
    {
        return;
    }
    const uint8_t who = static_cast<uint8_t>(m_giantHeld);
    m_giantHeld = -1;
    glm::vec3 feet = m_giant ? m_giant->HoldPoint() : m_player.State().position;
    // Clear of whatever is beside them
    for (int k = 0; k < 8; ++k)
    {
        const float a = glm::quarter_pi<float>() * static_cast<float>(k);
        const glm::vec3 way{std::cos(a), 0.0f, std::sin(a)};
        const RayHit wall = m_app->GetPhysics().RayCastStatic(feet + glm::vec3(0.0f, 0.9f, 0.0f), way, 0.45f);
        feet -= wall ? way * (0.45f - wall.distance) : glm::vec3(0.0f);
    }
    PinPlayer(who, kNotHeld, feet, 0.0f);
    PRED_LOG_INFO(AI, "The giant let player {} go: {}", who, why);
}

void PredationGame::ShareGiant(const std::string& name, const glm::vec3& at, float gain, float pitch)
{
    // What the host's giant does is decided only there
    PlayGiant(name, at, gain, pitch);
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::GiantSound;
        event.item = SoundKey(name);
        event.position = at;
        event.amount = gain;
        event.direction.x = pitch;
        m_host.Broadcast(event);
    }
}

void PredationGame::PlayGiant(const std::string& name, const glm::vec3& at, float gain, float pitch)
{
    AudioEngine::PlayDesc desc;
    desc.sound = Sounds(name).Pick();
    if (desc.sound == kInvalidSound)
    {
        return;
    }
    desc.position = at;
    desc.gain = gain * std::clamp(cv_effectsVolume.Get(), 0.0f, 2.0f);
    desc.pitch = pitch;
    desc.nearDistance = 30.0f;
    desc.farDistance = 700.0f;
    desc.occlusion = OcclusionAt(at) * 0.6f;
    m_app->GetAudio().Play(desc);
}

void PredationGame::FillGiantState(GiantSnapshot& out) const
{
    out = GiantSnapshot{};
    if (!m_giant)
    {
        return;
    }
    out.present = true;
    out.kind = static_cast<uint8_t>(m_giant->Kind());
    out.seed = m_giant->Seed();
    out.position = m_giant->Position();
    out.yaw = m_giant->Yaw();
    out.mode = static_cast<uint8_t>(m_giant->CurrentMode());
    out.lookAt = m_giant->LookAt();
    out.strike = m_giant->StrikePhase();
    out.strikeAt = m_giant->StrikeAt();
    const Giant::ShownExtras extras = m_giant->Extras(m_creatureClock);
    out.peek = std::clamp(extras.peek, 0.0f, 1.0f);
    out.flags = static_cast<uint8_t>((extras.frozen ? 1u : 0u) | (extras.reachingIn ? 2u : 0u) | (extras.eats ? 4u : 0u) | (extras.lowering ? 8u : 0u));
    out.holding = static_cast<int8_t>(std::clamp(extras.holding, -1, 6));
    out.reachDoor = extras.reachDoor;
    out.reachInside = extras.reachInside;
    out.thrown = extras.thrown;
    out.pullOut = extras.pullOut;
    out.signal = static_cast<uint8_t>(extras.signal);
    out.signalFor = extras.signalFor;
}

void PredationGame::ApplyGiantState(const GiantSnapshot& state)
{
    if (!state.present)
    {
        ClearGiant();
        return;
    }
    const GiantKind kind = state.kind == 1 ? GiantKind::Swimmer : GiantKind::Walker;
    if (!m_giant || m_giant->Seed() != state.seed || m_giant->Kind() != kind)
    {
        if (!Giant::Ready(kind, state.seed) || !SpawnGiant(kind, state.seed, state.position, state.yaw))
        {
            return;
        }
    }
    m_giant->SetShown(state.position, state.yaw, static_cast<Giant::Mode>(std::min<uint8_t>(state.mode, static_cast<uint8_t>(Giant::Mode::Count) - 1)),
                      state.lookAt, state.strike, state.strikeAt);
    Giant::ShownExtras extras;
    extras.peek = state.peek;
    extras.frozen = (state.flags & 1u) != 0u;
    extras.reachingIn = (state.flags & 2u) != 0u;
    extras.eats = (state.flags & 4u) != 0u;
    extras.lowering = (state.flags & 8u) != 0u;
    extras.holding = state.holding;
    extras.reachDoor = state.reachDoor;
    extras.reachInside = state.reachInside;
    extras.thrown = state.thrown;
    extras.pullOut = state.pullOut;
    extras.signal = state.signal;
    extras.signalFor = state.signalFor;
    m_giant->SetShownExtras(extras, m_creatureClock);
}

void PredationGame::GiantWake(float dt)
{
    const std::vector<glm::vec3>& spine = m_giant->Spine();
    const std::vector<float>& radii = m_giant->SpineRadii();
    if (m_giant->Kind() != GiantKind::Swimmer || !m_swimWaterSet || spine.size() < 2 || radii.size() < spine.size())
    {
        m_wakeWas.clear();
        return;
    }
    m_wakeIn -= dt;
    if (m_wakeIn > 0.0f)
    {
        return;
    }
    constexpr float kEvery = 0.09f;
    const float since = kEvery - m_wakeIn;
    m_wakeIn = kEvery;
    if (m_wakeWas.size() != spine.size() || since > 0.5f)
    {
        m_wakeWas = spine;
        return;
    }
    const glm::vec3 tint{0.8f, 0.86f, 0.9f};
    for (size_t k = 0; k < spine.size(); ++k)
    {
        const glm::vec3 at = spine[k];
        const glm::vec3 was = m_wakeWas[k];
        const float r = radii[k];
        if (glm::distance(at, m_renderEye) > 160.0f)
        {
            continue;
        }
        const float level = m_swimWater.SurfaceAt(at);
        const float speed = glm::distance(at, was) / since;
        const float top = at.y + r - level;
        const float wasTop = was.y + r - level;
        const float bottom = at.y - r - level;
        if (top <= 0.0f && wasTop <= 0.0f)
        {
            continue;
        }
        const glm::vec3 where{at.x, level, at.z};
        // Its back or its head breaking out, or coming down again
        const bool broke = (top > 0.0f) != (wasTop > 0.0f) || (bottom > 0.0f) != (was.y - r - level > 0.0f);
        if (broke && speed > 0.8f)
        {
            const float hard = std::clamp(std::abs(at.y - was.y) / since / 7.0f + speed / 18.0f, 0.3f, 1.0f);
            m_splashes.Heave(where, r * 3.6f, hard, tint);
            AddRipple(where, 0.5f + 0.5f * hard);
            if (k == 0)
            {
                PlayNamed("World/splash", where, 0.5f + 0.5f * hard, 0.45f, true);
            }
        }
        else if (bottom < 0.0f && speed > 0.8f && (k + m_wakeStep) % 3 == 0)
        {
            // The water it shoulders aside, either side of it
            const float half = std::sqrt(std::max(r * r - (at.y - level) * (at.y - level), 0.0f));
            const glm::vec3 way = glm::normalize(glm::vec3(at.x - was.x, 0.0f, at.z - was.z) + glm::vec3(1.0e-4f));
            const float side = (k / 3 + m_wakeStep) % 2 == 0 ? 1.0f : -1.0f;
            const glm::vec3 edge = where + glm::vec3(-way.z, 0.0f, way.x) * (side * half);
            m_splashes.Heave(edge, r * 2.2f, std::clamp(speed / 16.0f, 0.12f, 0.7f), tint);
            AddRipple(edge, 0.4f);
        }
    }
    // Its trail, off where it breaks the surface
    if (m_wakeStep % 5 == 0)
    {
        for (size_t k = 0; k < spine.size(); k += 3)
        {
            const float over = spine[k].y + radii[k] - m_swimWater.SurfaceAt(spine[k]);
            if (over > 0.0f && over < radii[k] * 2.0f && glm::distance(spine[k], m_renderEye) < 200.0f)
            {
                AddWake(spine[k], radii[k] * 1.7f);
                break;
            }
        }
    }
    ++m_wakeStep;
    m_wakeWas = spine;
}

} // namespace pred
