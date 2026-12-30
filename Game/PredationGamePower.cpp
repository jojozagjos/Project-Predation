// The power in a site's buildings, each fed by its breaker box, put out by what lives there and switched back on by hand,
// and the things of the crew's a creature carries off

#include "Engine/Core/Log.h"
#include "Game/Mission/Mission.h"
#include "Game/Mission/SiteSystems.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"
#include "Game/World/PropKit.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>

namespace pred
{
namespace
{
constexpr float kBetweenCuts = 200.0f; // seconds, whichever building

// A mission's own things, and what opens a door, are never carried off
bool Takes(const ItemDefinition& item)
{
    constexpr std::array<std::string_view, 12> kTakes{"medkit", "battery", "flare", "radio", "multitool", "circuit_tester", "motion_tracker", "salvage_motor", "salvage_pump", "salvage_core", "res_crystal", "sidearm"};
    return std::find(kTakes.begin(), kTakes.end(), item.key) != kTakes.end();
}
} // namespace

void PredationGame::BuildPower()
{
    ClearPower();
    if (!m_facility.Built())
    {
        return;
    }
    const SiteSystems systems = SiteSystems::Survey(m_facility.Plan());
    for (const SiteSystems::Power& power : systems.power)
    {
        PowerSwitch one;
        one.building = power.building;
        one.circuits = power.circuits;
        const FacilityLayout& building = m_facility.Plan().buildings[static_cast<size_t>(power.building)];
        if (power.circuits.empty() || !BreakerPanel(building, one.at, one.yaw))
        {
            continue;
        }
        // A mission's own board does for its building
        one.board = m_missionPlan.Valid() && m_missionPlan.building == power.building && m_missionPlan.powerOut;
        if (!one.board)
        {
            one.box = m_missionProps.AddBox(m_scene, m_app->GetMeshes(), &m_app->GetTextures(), m_app->GetPhysics(), m_interactions, one.at, one.yaw,
                                            kSwitchPayload + static_cast<int>(m_switches.size()), building.board.lean);
        }
        // Dead when they come to it
        one.off = !one.board && (SitePlan::Dead(m_facility.Seed()) || m_facility.Plan().ShipDown() || m_facility.Plan().StationDown()) && !(m_missionPlan.Valid() && m_missionPlan.building == power.building && m_mission.stage == MissionState::Stage::Over);
        m_switches.push_back(std::move(one));
    }
}

PredationGame::HullState PredationGame::HullNow() const
{
    HullState now;
    if (!m_facility.Built() || !m_facility.Plan().InSpace())
    {
        return now;
    }
    const bool mission = m_missionPlan.Valid() && m_missionPlan.building == 0;
    now.power = !PowerCut(0) && !(mission && !m_mission.powered);
    // A ship's doors stand open: none of her holds any air
    const bool ship = m_facility.Plan().hull.ship != nullptr;
    now.gravity = now.power;
    now.air = now.power && !ship;
    if (now.power && mission && m_missionPlan.AtConsole() && SitePlan::Dead(m_facility.Seed()) &&
        (m_mission.stage == MissionState::Stage::Find || m_mission.stage == MissionState::Stage::Downloading))
    {
        // Its console's first is its weight, and the rest its air
        now.gravity = m_mission.progress * static_cast<float>(MissionRules::kConsoleSystems) >= 0.98f;
        now.air = false;
    }
    return now;
}

bool PredationGame::NoAirAt(const glm::vec3& at) const
{
    if (m_portMade && m_map == MapChoice::Ship && m_bayAir < 0.4f && StationPort::Beside(at - ShipSpec::kOrigin))
    {
        return true;
    }
    if (m_map != MapChoice::Facility || !m_facility.Built())
    {
        return false;
    }
    if (m_facility.Shuttle().Aboard(at))
    {
        return m_facility.GetLook().airless && m_shuttleDoors[1].air < 0.4f;
    }
    const bool in = m_facility.Indoors(at) || m_facility.Sealed(at);
    return m_facility.Plan().InSpace() ? !in || !HullNow().air : m_facility.GetLook().airless && !in;
}

void PredationGame::HearAfloat(float dt)
{
    const PlayerState& me = m_player.State();
    const float bump = m_player.TakeBump();
    const int grips = m_body.TakeGrips();
    const bool pushed = m_body.TakePush();
    const bool there = me.floating && me.alive && m_screen == Screen::Playing;
    AudioEngine& audio = m_app->GetAudio();
    // Its gas, felt through the pack
    m_jetHeard += ((there && me.jetting ? 1.0f : 0.0f) - m_jetHeard) * (1.0f - std::exp(-(me.jetting ? 22.0f : 9.0f) * dt));
    if (m_jetVoice != kInvalidVoice && !audio.IsPlaying(m_jetVoice))
    {
        m_jetVoice = kInvalidVoice;
    }
    if (m_jetHeard > 0.02f && m_jetVoice == kInvalidVoice)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds("Player/suit_leak").Pick();
        desc.loop = true;
        desc.positioned = false;
        desc.gain = 0.0f;
        desc.pitch = 1.35f;
        m_jetVoice = desc.sound != kInvalidSound ? audio.Play(desc) : kInvalidVoice;
    }
    if (m_jetVoice != kInvalidVoice)
    {
        audio.SetVoiceGain(m_jetVoice, (m_earInVacuum ? 0.55f : 0.2f) * m_jetHeard * std::clamp(cv_effectsVolume.Get(), 0.0f, 2.0f));
        if (m_jetHeard <= 0.02f)
        {
            audio.Stop(m_jetVoice);
            m_jetVoice = kInvalidVoice;
        }
    }
    if (!there)
    {
        return;
    }
    const float felt = m_earInVacuum ? 3.0f : 1.0f;
    // A glove closing on something, boots leaving it, and what it runs into: through the suit, dull
    m_gripHeard = std::max(m_gripHeard - dt, 0.0f);
    if (grips > 0 && m_gripHeard <= 0.0f)
    {
        m_gripHeard = 0.3f;
        PlaySound(Sounds("Items/land_metal").Pick(), me.position, 0.08f * felt, 0.6f + 0.12f * Random01(), false);
    }
    if (pushed)
    {
        PlaySound(Sounds("Player/land").Pick(), me.position, 0.3f * felt, 0.7f + 0.08f * Random01(), false);
    }
    if (bump > 0.9f)
    {
        PlaySound(Sounds("Player/land").Pick(), me.position, std::min(0.12f * bump, 0.5f) * felt, 0.6f + 0.1f * Random01(), false);
    }
}

bool PredationGame::Adrift(const glm::vec3& at) const
{
    return !m_hullWeight && m_facility.Built() && m_facility.Plan().hull.Adrift(at, m_hullBack, m_cabinHeld);
}

void PredationGame::ClearFloaters()
{
    for (const Floater& floater : m_floaters)
    {
        m_app->GetPhysics().DestroyBody(floater.body);
        for (const Entity part : floater.parts)
        {
            m_scene.Destroy(part);
        }
    }
    m_floaters.clear();
    m_floatersOf = 0;
}

void PredationGame::MakeFloaters()
{
    ClearFloaters();
    m_floatersOf = m_facility.Seed();
    static constexpr std::array<const char*, 16> kLoose{"carton_a", "carton_b", "tote", "toolbox", "jerrycan", "cans", "extinguisher", "first_aid",
                                                        "cone", "sofa_pillow", "vend_can_a", "vend_can_b", "vend_can_c", "chair_fallen", "bin", "carton_a"};
    constexpr size_t kMost = 64;
    PhysicsWorld& physics = m_app->GetPhysics();
    const SitePlan::Hull& hull = m_facility.Plan().hull;
    const auto& rooms = hull.ship != nullptr ? hull.restored : hull.adrift;
    uint32_t roll = m_floatersOf * 2654435761u + 77u;
    const auto unit = [&roll]
    {
        roll ^= roll << 13;
        roll ^= roll >> 17;
        roll ^= roll << 5;
        return static_cast<float>(roll & 0xFFFFFFu) / 16777216.0f;
    };
    if (rooms.empty())
    {
        return;
    }
    // A big hull more of them, the most of them in its rooms and not its dock
    const auto indoors = [&](const glm::vec3& at) { return hull.ship != nullptr || m_facility.Indoors(at); };
    size_t docked = 0;
    constexpr int kTries = 2400;
    const size_t most = hull.ship != nullptr ? kMost / 2 : kMost;
    for (int n = 0; n < kTries && m_floaters.size() < most; ++n)
    {
        const auto& [low, high] = rooms[static_cast<size_t>(unit() * static_cast<float>(rooms.size())) % rooms.size()];
        const std::string name = kLoose[static_cast<size_t>(unit() * static_cast<float>(kLoose.size())) % kLoose.size()];
        if (!PropKit::Has(name))
        {
            continue;
        }
        // Somewhere inside, clear of everything
        const glm::vec3 at = glm::mix(low + glm::vec3(0.5f), high - glm::vec3(0.5f), glm::vec3(unit(), unit(), unit()));
        const bool within = indoors(at);
        const bool dock = !within && glm::all(glm::greaterThan(at, hull.dockLow)) && glm::all(glm::lessThan(at, hull.dockHigh));
        if (!within && (!dock || docked >= 7))
        {
            continue;
        }
        bool clear = true;
        for (const glm::vec3& way : {glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, -1, 0), glm::vec3(0, 0, 1), glm::vec3(0, 0, -1)})
        {
            const RayHit hit = physics.RayCastStatic(at, way, 45.0f);
            clear = clear && hit && hit.distance > 0.45f;
        }
        if (!clear)
        {
            continue;
        }
        const std::vector<PropKit::Part>& parts = PropKit::Find(name);
        glm::vec3 a(1.0e9f);
        glm::vec3 b(-1.0e9f);
        for (const PropKit::Part& part : parts)
        {
            const AABB bounds = part.mesh.ComputeBounds();
            a = glm::min(a, bounds.min);
            b = glm::max(b, bounds.max);
        }
        Floater floater;
        floater.centre = (a + b) * 0.5f;
        Transform stands;
        stands.position = at;
        stands.rotation = glm::normalize(glm::quat(unit() - 0.5f, unit() - 0.5f, unit() - 0.5f, unit() - 0.5f));
        floater.body = physics.CreateBox(glm::max((b - a) * 0.5f, glm::vec3(0.03f)), stands, BodyMotion::Dynamic, 90.0f, PhysicsLayer::Debris);
        for (size_t p = 0; p < parts.size(); ++p)
        {
            floater.parts.push_back(m_scene.CreateMeshEntity("adrift_" + name, stands, m_app->GetMeshes().Upload(parts[p].mesh, name + "_" + std::to_string(p)),
                                                             FacilityMap::PartMaterial(parts[p].kind)));
        }
        m_floaters.push_back(std::move(floater));
        docked += dock ? 1 : 0;
    }
    PRED_LOG_INFO(Gameplay, "{} things adrift in {} rooms", m_floaters.size(), rooms.size());
}

void PredationGame::UpdateFloaters(float dt)
{
    if (m_floaters.empty() || m_map != MapChoice::Facility)
    {
        return;
    }
    PhysicsWorld& physics = m_app->GetPhysics();
    const PlayerState& me = m_player.State();
    const glm::vec3 chest = me.position + glm::vec3(0.0f, 1.0f, 0.0f);
    const bool drifts = !m_hullWeight && !m_hullBack;
    // One that has come to rest set going again, now and then
    m_floaterNudge -= dt;
    if (drifts && m_floaterNudge <= 0.0f)
    {
        m_floaterNudge = 0.5f;
        const Floater& one = m_floaters[static_cast<size_t>(Random01() * static_cast<float>(m_floaters.size())) % m_floaters.size()];
        if (glm::length(physics.GetLinearVelocity(one.body)) < 0.04f)
        {
            const auto way = [] { return Random01() - 0.5f; };
            physics.SetLinearVelocity(one.body, glm::vec3(way(), way(), way()) * 0.24f);
            physics.SetAngularVelocity(one.body, glm::vec3(way(), way(), way()) * 0.5f);
        }
    }
    for (const Floater& floater : m_floaters)
    {
        const Transform at = physics.GetTransform(floater.body);
        // Shouldered out of the way
        const glm::vec3 off = at.position - chest;
        if (const float away = glm::length(off); drifts && me.alive && away < 0.75f && away > 1.0e-3f)
        {
            const glm::vec3 way = off / away;
            const glm::vec3 going = physics.GetLinearVelocity(floater.body);
            const float wanted = std::max(glm::dot(me.velocity, way) * 1.1f, 0.25f);
            if (const float now = glm::dot(going, way); now < wanted)
            {
                physics.SetLinearVelocity(floater.body, going + way * (wanted - now));
            }
        }
        for (const Entity part : floater.parts)
        {
            if (Transform* shown = m_scene.GetTransform(part))
            {
                const glm::vec3 to = at.position - at.rotation * floater.centre;
                if (glm::distance(shown->position, to) > 1.0e-4f || std::abs(glm::dot(shown->rotation, at.rotation)) < 0.9999995f)
                {
                    shown->position = to;
                    shown->rotation = at.rotation;
                }
            }
        }
    }
}

void PredationGame::UpdateHull(float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    constexpr float kSettles = 4.0f;
    const bool there = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Plan().InSpace() && !m_facility.Plan().hull.adrift.empty();
    // It comes back at its console
    const bool back = there && SitePlan::Dead(m_facility.Seed()) && HullNow().gravity;
    // And round a ship there is never any
    const bool ship = there && m_facility.Plan().hull.ship != nullptr;
    const bool weight = !there || (back && !ship);
    if (!there)
    {
        m_hullSettling = 0.0f;
    }
    else if (weight && !m_hullWeight)
    {
        m_hullSettling = kSettles;
        PRED_LOG_INFO(Gameplay, "Weight is back");
    }
    m_hullSettling = std::max(m_hullSettling - dt, 0.0f);
    m_world.SetNoAir(m_map == MapChoice::Facility && m_facility.Built() && m_facility.Plan().InSpace() && !HullNow().air);
    if (there && !weight && m_floatersOf != m_facility.Seed())
    {
        MakeFloaters();
    }
    UpdateFloaters(dt);
    // The shuttle keeps its weight with its air
    const bool cabin = m_cine.Active() || m_shuttleDoors[1].air > 0.05f;
    const bool turned = std::exchange(m_cabinHeld, cabin) != cabin;
    if (weight != m_hullWeight || back != m_hullBack || (turned && there && !weight) || (there && !weight && m_hullOf != m_facility.Seed()))
    {
        const bool returned = ship && back && !m_hullBack && m_hullOf == m_facility.Seed();
        m_hullWeight = weight;
        m_hullBack = back;
        m_particles.SetWeightless(weight ? std::function<bool(const glm::vec3&)>{} : [this](const glm::vec3& at) { return Adrift(at); });
        if (returned)
        {
            PRED_LOG_INFO(Gameplay, "Weight is back aboard");
        }
        m_hullOf = there ? m_facility.Seed() : 0;
        const std::vector<std::pair<glm::vec3, glm::vec3>> none;
        const auto& rooms = !there ? none : ship ? m_facility.Plan().hull.restored : m_facility.Plan().hull.adrift;
        if (weight)
        {
            physics.SetWeightless(none);
        }
        else
        {
            std::vector<std::pair<glm::vec3, glm::vec3>> holds = cabin ? m_facility.Plan().hull.held : std::vector<std::pair<glm::vec3, glm::vec3>>{};
            if (back)
            {
                holds.insert(holds.end(), rooms.begin(), rooms.end());
            }
            physics.SetWeightless(m_facility.Plan().hull.adrift, std::move(holds));
        }
        for (const auto& [low, high] : rooms)
        {
            physics.Stir(low, high, weight || back ? 0.0f : 0.16f);
        }
    }
    const bool floats = !weight || m_hullSettling > 0.0f;
    m_swimWater.settling = weight ? 1.7f : 0.0f;
    if (floats != static_cast<bool>(m_swimWater.weightless))
    {
        m_swimWater.weightless = nullptr;
        if (floats)
        {
            m_swimWater.weightless = [this](const glm::vec3& at)
            {
                if (!m_facility.Built() || !m_facility.Plan().hull.Adrift(at + glm::vec3(0.0f, 0.3f, 0.0f), m_hullBack, m_cabinHeld))
                {
                    return false;
                }
                // Coming down, till there is a floor to stand on
                return m_hullSettling <= 0.0f || !m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.3f, 0.0f), {0.0f, -1.0f, 0.0f}, 0.5f);
            };
        }
    }
}

void PredationGame::ShowAdrift(float dt)
{
    if (!m_facility.Built() || m_map != MapChoice::Facility)
    {
        return;
    }
    const SitePlan::Hull& drifting = m_facility.Plan().hull;
    const auto& rooms = drifting.ship != nullptr ? drifting.restored : drifting.adrift;
    if (drifting.adrift.empty())
    {
        return;
    }
    const auto unit = [] { return Random01(); };
    // Torn cables sparking now and then, about the ceiling of each
    m_adriftSpark -= dt;
    if (m_adriftSpark <= 0.0f && !rooms.empty())
    {
        m_adriftSpark = 0.7f + 2.6f * unit();
        // Off a wall somewhere about
        const glm::vec3 from = m_renderEye + glm::vec3((unit() - 0.5f) * 16.0f, 0.3f, (unit() - 0.5f) * 16.0f);
        const bool within = std::any_of(rooms.begin(), rooms.end(), [&](const auto& room) { return glm::all(glm::greaterThan(from, room.first)) && glm::all(glm::lessThan(from, room.second)); });
        const float turn = unit() * 6.2831853f;
        const glm::vec3 way{std::cos(turn), 0.35f, std::sin(turn)};
        const RayHit wall = m_app->GetPhysics().RayCastStatic(from, glm::normalize(way), 12.0f);
        if (within && wall)
        {
            const glm::vec3 at = wall.position + wall.normal * 0.04f;
            ParticleLook look = Particles::Sparks();
            look.gravity = m_hullWeight ? look.gravity : 0.0f;
            look.life *= m_hullWeight ? 1.0f : 1.8f;
            m_particles.Emit(at, wall.normal, 10 + static_cast<int>(unit() * 14.0f), look);
            PlayNamed("World/spark", at, 0.45f, 0.85f + 0.3f * unit(), true);
        }
    }
    // The jets of each suit afloat
    const auto jets = [&](const PlayerState& state, JetFeel& feel)
    {
        auto& [strength, was, push] = feel;
        const bool on = state.jetting && state.alive;
        strength += ((on ? 1.0f : 0.0f) - strength) * (1.0f - std::exp(-(on ? 30.0f : 14.0f) * dt));
        if (!on)
        {
            was = state.velocity;
            return;
        }
        // Blown out against the push: the way it is speeding up, or going
        const glm::vec3 facing{std::sin(state.yaw), 0.0f, -std::cos(state.yaw)};
        const glm::vec3 gained = state.velocity - was;
        const glm::vec3 now = glm::length(gained) > 0.02f ? glm::normalize(gained) : glm::length(state.velocity) > 0.05f ? glm::normalize(state.velocity) : facing;
        push = glm::length(push) > 0.5f ? glm::normalize(glm::mix(push, now, 1.0f - std::exp(-16.0f * dt)) + glm::vec3(1.0e-5f)) : now;
        was = state.velocity;
    };
    jets(m_player.State(), m_jetFeel[LocalPlayerId()]);
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar->built)
        {
            jets(avatar->state, m_jetFeel[avatar->id]);
        }
    }
}

void PredationGame::JetSprites(std::vector<Sprite>& out) const
{
    const float clock = static_cast<float>(std::fmod(m_lightClock, 600.0));
    const auto plume = [&](const PlayerBody& body, const JetFeel& feel)
    {
        if (feel.strength < 0.02f || glm::length(feel.push) < 0.5f)
        {
            return;
        }
        const glm::vec3 way = -feel.push;
        const glm::vec3 side = glm::normalize(glm::cross(way, std::abs(way.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
        const glm::vec3 over = glm::cross(side, way);
        constexpr int kPuffs = 22;
        int which = 0;
        const std::array<glm::vec3, 4> nozzles = body.Nozzles();
        const glm::vec3 middle = (nozzles[0] + nozzles[1] + nozzles[2] + nozzles[3]) * 0.25f;
        for (const glm::vec3& nozzle : nozzles)
        {
            // Off its corner, clear of the body
            const glm::vec3 blown = glm::normalize(way + glm::normalize(nozzle - middle) * 0.45f);
            const glm::vec3 lit = AirLight(nozzle) * glm::vec3(0.86f, 0.9f, 0.95f);
            for (int p = 0; p < kPuffs; ++p)
            {
                // Each on its way out from the nozzle, over and over
                const float n = static_cast<float>(p) + 0.37f * static_cast<float>(which);
                const float round = n / static_cast<float>(kPuffs) + clock * 4.5f;
                const float t = round - std::floor(round);
                const float turn = std::floor(round) * 2.4f + n * 1.9f;
                Sprite puff;
                puff.at = nozzle + blown * (0.5f * feel.strength * t) + (side * std::cos(turn) + over * std::sin(turn)) * (0.05f * t * t);
                puff.look = Sprite::Look::Soft;
                puff.size = 0.035f + 0.13f * t;
                puff.alpha = 0.34f * feel.strength * (1.0f - t) * (1.0f - t);
                puff.colour = lit;
                out.push_back(puff);
            }
            ++which;
        }
    };
    plume(m_body, m_jetFeel[LocalPlayerId()]);
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar->built)
        {
            plume(avatar->body, m_jetFeel[avatar->id]);
        }
    }
}

bool PredationGame::FindStation()
{
    if (m_stationAtOf == m_facility.Seed())
    {
        return true;
    }
    const auto launch = m_cinematics.find("ship_launch_hull");
    const auto insertion = m_cinematics.find("surface_insertion_hull");
    if (launch == m_cinematics.end() || insertion == m_cinematics.end())
    {
        return false;
    }
    float leaves = launch->second.duration;
    for (const Marker& marker : launch->second.markers)
    {
        leaves = marker.name == "go_to_site" ? marker.time : leaves;
    }
    // Where the shuttle is let go of by the one flight, and where the next has it
    const CinematicBindings bindings = CinematicBindingsNow();
    const CinePose from = CinematicSampler(launch->second, bindings).Actor("shuttle", leaves);
    const CinePose to = CinematicSampler(insertion->second, bindings).Actor("shuttle", 0.0f);
    m_stationAt.rotation = glm::normalize(from.rotation * glm::inverse(to.rotation));
    m_stationAt.position = from.position + m_stationAt.rotation * (m_facility.Plan().hull.at - to.position);
    m_stationAtOf = m_facility.Seed();
    return true;
}

void PredationGame::ShowStation(float dt)
{
    const bool hull = m_facility.Built() && m_facility.Plan().InSpace();
    if (hull)
    {
        m_facility.LightHull(m_scene, HullNow().power);
        ShowAdrift(dt);
        // Its dock open while the shuttle is on its way in or out
        const std::string flight = m_cine.Active() ? m_cine.Playing().name : std::string();
        const bool in = flight.starts_with("surface_insertion");
        const bool open = m_map == MapChoice::Facility && (in || flight.starts_with("surface_extraction"));
        const float was = m_gateOpen;
        constexpr float kRolls = 4.5f;
        m_gateOpen = in ? 1.0f : m_map != MapChoice::Facility ? 0.0f : std::clamp(m_gateOpen + (open ? dt : -dt) / kRolls, 0.0f, 1.0f);
        if (m_map == MapChoice::Facility && !in && ((open && was <= 0.0f && m_gateOpen > 0.0f) || (!open && was >= 1.0f)))
        {
            const SitePlan::Hull& dock = m_facility.Plan().hull;
            PlayNamed("World/ramp", {(dock.dockLow.x + dock.dockHigh.x) * 0.5f, dock.dockLow.y + 5.0f, dock.dockHigh.z}, 0.9f, 0.5f);
        }
        m_facility.SetGate(m_scene, glm::smoothstep(0.0f, 1.0f, m_gateOpen));
    }
    // Beside the ship while she lies off it: come up on slowly, and left behind the same way
    const bool lies = m_map == MapChoice::Ship && m_ship.Built() && !ShipLanded() && !m_campaign.travel.underway;
    const bool made = hull && lies && m_shipOrbiting == m_facility.Seed() && (m_siteToBuild == 0 || m_siteToBuild == m_facility.Seed());
    // Still there while the same place is made afresh to go back to
    const bool beside = made || (lies && m_stationSeed != 0 && m_shipOrbiting == m_stationSeed);
    if (made && m_stationSeed != m_facility.Seed())
    {
        // As the ship is now
        m_stationAtOf = 0;
        if (!FindStation())
        {
            return;
        }
        m_stationShown.Build(m_scene, m_app->GetMeshes(), *m_facility.Plan().hull.station, m_stationAt, HullNow().power);
        m_stationShown.SeenFar(m_scene);
        m_stationSeed = m_facility.Seed();
        PRED_LOG_INFO(Gameplay, "{} {} lies at {:.0f} {:.0f} {:.0f} from the ship", m_facility.Plan().hull.ship != nullptr ? "Ship" : "Station", m_stationSeed, m_stationAt.position.x - ShipSpec::kOrigin.x,
                      m_stationAt.position.y - ShipSpec::kOrigin.y, m_stationAt.position.z - ShipSpec::kOrigin.z);
        // Back from it, it is where it was left
        m_stationNear = m_dockingReturn || ComingAlongside() || (m_cine.Active() && m_cine.Playing().name.starts_with("ship_docking")) ? 1.0f : 0.0f;
        m_stationMoved = -1.0f;
    }
    if (m_stationSeed == 0)
    {
        return;
    }
    if (made)
    {
        m_stationShown.Light(m_scene, HullNow().power);
    }
    if (beside)
    {
        m_stationHeld = m_spaceAttitude;
    }
    constexpr float kComesUp = 16.0f;
    // Not come up to before it is filmed
    if (m_arriveBeside)
    {
        m_stationNear = 0.0f;
        dt = 0.0f;
    }
    if (ComingAlongside())
    {
        m_stationNear = 1.0f;
    }
    m_stationNear = std::clamp(m_stationNear + (beside ? dt : -dt) / kComesUp, 0.0f, 1.0f);
    if (m_stationNear <= 0.0f && !beside)
    {
        m_stationShown.Clear(m_scene);
        m_stationSeed = 0;
        return;
    }
    if (m_stationNear != m_stationMoved)
    {
        m_stationMoved = m_stationNear;
        const float off = 1.0f - m_stationNear;
        Transform at = m_stationAt;
        const float far = off * off * off * 13000.0f;
        if (beside)
        {
            // Come up on from ahead
            at.position += glm::vec3(0.3f, 0.12f, -1.0f) * far;
        }
        else
        {
            // Turned away from with the rest of the sky, and left astern
            const glm::quat round = glm::normalize(glm::inverse(m_spaceAttitude) * m_stationHeld);
            at.position = ShipSpec::kOrigin + round * (at.position - ShipSpec::kOrigin) + glm::vec3(0.0f, 0.0f, far);
            at.rotation = glm::normalize(round * at.rotation);
        }
        m_stationShown.Move(m_scene, at);
    }
}

void PredationGame::ClearPower()
{
    m_switches.clear();
    m_nextPowerCut = 0.0f;
    m_taken.clear();
    ClearFloaters();
}

bool PredationGame::PowerCut(int building) const
{
    return std::any_of(m_switches.begin(), m_switches.end(), [&](const PowerSwitch& one) { return one.building == building && one.off; });
}

void PredationGame::UpdatePower(float dt)
{
    for (PowerSwitch& one : m_switches)
    {
        if (one.board)
        {
            // Back on by its board
            if (one.off && m_mission.powered && IsAuthority())
            {
                one.off = false;
                PowerIsBack(one.building);
            }
            continue;
        }
        m_missionProps.ShowBox(m_scene, m_interactions, one.box, one.off, static_cast<float>(m_lightClock), dt);
        if (!AtSite() || (m_missionPlan.Valid() && one.building == m_missionPlan.building))
        {
            continue; // ShowMission has its lamps
        }
        for (const int circuit : one.circuits)
        {
            if (m_levelLights.Powered(circuit) == one.off)
            {
                m_levelLights.SetPowered(circuit, !one.off);
            }
        }
    }
    CarryTaken();
}

void PredationGame::ShowPowerCut(int building, bool off, bool quiet)
{
    for (PowerSwitch& one : m_switches)
    {
        if (one.building != building || one.off == off)
        {
            continue;
        }
        one.off = off;
        if (!quiet)
        {
            PlayNamed("World/breaker", one.at, 1.0f, off ? 0.7f : 1.0f);
            PlayNamed("World/switch", one.at, 0.8f, off ? 0.6f : 1.0f);
        }
    }
}

void PredationGame::SendPowerCut(int building, bool off, int to)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::PowerCut;
    event.index = static_cast<uint16_t>(building);
    event.flag = off;
    event.quiet = to >= 0;
    if (to >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(to), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::SendPowerTo(int player)
{
    for (const PowerSwitch& one : m_switches)
    {
        if (one.off)
        {
            SendPowerCut(one.building, true, player);
        }
    }
}

bool PredationGame::CanCutPower(const PowerSwitch& one) const
{
    if (one.off || m_creatureClock < m_nextPowerCut)
    {
        return false;
    }
    const bool mission = m_missionPlan.Valid() && one.building == m_missionPlan.building;
    return !mission || (m_mission.powered && m_mission.fed && m_mission.stage != MissionState::Stage::None && m_mission.stage != MissionState::Stage::Over);
}

bool PredationGame::CutPower(int building, int by)
{
    for (PowerSwitch& one : m_switches)
    {
        if (one.building != building || !CanCutPower(one))
        {
            continue;
        }
        m_nextPowerCut = m_creatureClock + kBetweenCuts;
        if (m_missionPlan.Valid() && building == m_missionPlan.building)
        {
            m_mission.powered = false;
            if (one.board)
            {
                m_mission.boardMain = false;
            }
        }
        ShowPowerCut(building, true, false);
        SendPowerCut(building, true);
        NoticeLights(building, false, by);
        PRED_LOG_INFO(Gameplay, "The power in building {} put out by {}", building, by < 0 ? std::string("the console") : "creature " + std::to_string(by));
        return true;
    }
    return false;
}

bool PredationGame::RestorePower(int index, int player)
{
    if (index < 0 || index >= static_cast<int>(m_switches.size()) || !m_switches[static_cast<size_t>(index)].off || m_switches[static_cast<size_t>(index)].board)
    {
        return false;
    }
    PowerSwitch& one = m_switches[static_cast<size_t>(index)];
    if (m_missionPlan.Valid() && one.building == m_missionPlan.building)
    {
        m_mission.powered = true;
    }
    ShowPowerCut(one.building, false, false);
    MakeNoise(NoiseKind::Item, one.at, NoiseReach::kDoor, player);
    PRED_LOG_INFO(Gameplay, "Player {} switched the power in building {} back on", player, one.building);
    PowerIsBack(one.building);
    return true;
}

void PredationGame::PowerIsBack(int building)
{
    SendPowerCut(building, false);
    NoticeLights(building, true, -1);
}

void PredationGame::NoticeLights(int building, bool on, int by)
{
    const auto one = std::find_if(m_switches.begin(), m_switches.end(), [&](const PowerSwitch& each) { return each.building == building; });
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && creature->NetId() != by && BuildingOf(creature->Position()) == building)
        {
            creature->Brain().OnLights(on, one != m_switches.end() ? one->at : creature->Position(), m_creatureClock);
        }
    }
}

void PredationGame::SensePower(CreatureSenses& senses, const std::vector<SensedPlayer>& players) const
{
    for (const PowerSwitch& one : m_switches)
    {
        CreatureSenses::Switch felt;
        felt.building = one.building;
        felt.at = one.at - glm::vec3(0.0f, MissionSpec::kBreakerHeight, 0.0f) + glm::vec3(-std::sin(one.yaw), 0.0f, -std::cos(one.yaw)) * 0.75f;
        felt.panel = one.at;
        felt.on = CanCutPower(one);
        felt.people = std::any_of(players.begin(), players.end(), [&](const SensedPlayer& player) { return player.alive && BuildingOf(player.feet) == one.building; });
        senses.switches.push_back(felt);
    }
}

bool PredationGame::ReachesTo(const Creature& creature, const glm::vec3& at) const
{
    // From its chest and from low down, over whatever the thing lies against
    const glm::vec3 to = at + glm::vec3(0.0f, 0.12f, 0.0f);
    // A shut door is no part of the walls
    const glm::vec2 a{creature.Position().x, creature.Position().z};
    const glm::vec2 way = glm::vec2(to.x, to.z) - a;
    for (const WorldObjects::Door& door : m_world.Doors())
    {
        if (std::abs(door.angle - door.closedYaw) > 0.35f || std::abs(door.hinge.y - at.y) > 2.5f)
        {
            continue;
        }
        const glm::vec3 panel = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(door.panelOffset.x * 2.0f, 0.0f, door.panelOffset.z * 2.0f);
        const glm::vec2 across{panel.x, panel.z};
        const glm::vec2 from = glm::vec2(door.hinge.x, door.hinge.z) - a;
        const float turned = way.x * across.y - way.y * across.x;
        if (std::abs(turned) < 1e-4f)
        {
            continue;
        }
        const float t = (from.x * across.y - from.y * across.x) / turned;
        const float u = (from.x * way.y - from.y * way.x) / turned;
        if (t > 0.0f && t < 1.0f && u > 0.0f && u < 1.0f)
        {
            return false;
        }
    }
    for (const float up : {1.0f, 0.35f})
    {
        const glm::vec3 from = creature.Position() + glm::vec3(0.0f, up, 0.0f);
        const float apart = glm::distance(from, to);
        if (apart < 0.2f || !m_app->GetPhysics().RayCastStatic(from, (to - from) / apart, apart - 0.05f))
        {
            return true;
        }
    }
    return false;
}

void PredationGame::SenseThings(CreatureSenses& senses, const Creature& creature) const
{
    const auto carried = m_taken.find(creature.NetId());
    senses.carrying = carried != m_taken.end() && carried->second.has ? carried->second.pickup : -1;
    const std::vector<WorldObjects::Pickup>& pickups = m_world.Pickups();
    for (size_t i = 0; i < pickups.size() && m_map == MapChoice::Facility; ++i)
    {
        const WorldObjects::Pickup& pickup = pickups[i];
        const ItemDefinition* item = pickup.alive ? m_items.Get(pickup.item) : nullptr;
        if (item == nullptr || pickup.slide >= 0.0f || !Takes(*item) || !pickup.body.IsValid())
        {
            continue;
        }
        const glm::vec3 at = m_app->GetPhysics().GetTransform(pickup.body).position;
        const bool held = std::any_of(m_taken.begin(), m_taken.end(), [&](const auto& one) { return one.second.pickup == static_cast<int>(i) && (one.second.has || one.first != creature.NetId()); });
        const bool walled = glm::distance(at, creature.Position()) < 4.5f && !ReachesTo(creature, at);
        if (held || walled || glm::distance(at, creature.Position()) > 32.0f || glm::distance(at, m_facility.Plan().landing) < 14.0f)
        {
            continue;
        }
        senses.things.push_back({static_cast<int>(i), at});
    }
}

Transform PredationGame::HeldBy(const Creature& creature, const ItemDefinition& item, float& thick)
{
    thick = std::min({item.size.x, item.size.y, item.size.z});
    // By its handle, when the rest is more than it closes on easily
    const bool byHandle = item.handle && (creature.Handed() || thick > creature.Mouthful() * 0.6f);
    thick = byHandle ? 0.02f : thick;
    return creature.Held(item.size, byHandle ? item.handle : std::nullopt);
}

void PredationGame::HandleThings(Creature& creature, const CreatureIntent& intent)
{
    if (intent.putOut >= 0)
    {
        CutPower(intent.putOut, creature.NetId());
    }
    const PhysicsWorld& physics = m_app->GetPhysics();
    auto carried = m_taken.find(creature.NetId());
    if (carried == m_taken.end())
    {
        const WorldObjects::Pickup* pickup = intent.take >= 0 && creature.Alive() ? m_world.GetPickup(intent.take) : nullptr;
        if (pickup != nullptr && pickup->alive && glm::distance(physics.GetTransform(pickup->body).position, creature.Position()) < 3.5f &&
            ReachesTo(creature, physics.GetTransform(pickup->body).position))
        {
            m_taken[creature.NetId()].pickup = intent.take;
            creature.Reach(physics.GetTransform(pickup->body).position);
        }
        return;
    }
    Taken& taken = carried->second;
    const WorldObjects::Pickup* pickup = m_world.GetPickup(taken.pickup);
    const bool about = creature.Alive() && (taken.kept || intent.keep);
    if (pickup == nullptr || !pickup->alive)
    {
        m_taken.erase(carried);
        return;
    }
    if (!taken.has)
    {
        const Transform lies = physics.GetTransform(pickup->body);
        const ItemDefinition* item = m_items.Get(pickup->item);
        float thick = 0.0f;
        const float apart = glm::distance(lies.position, HeldBy(creature, *item, thick).position);
        if (about && creature.Reached() >= 0.5f && apart < 0.3f + 0.5f * std::max({item->size.x, item->size.y, item->size.z}))
        {
            taken.has = true;
            taken.from = lies;
            PRED_LOG_INFO(AI, "Creature {} picks something up ({})", creature.NetId(), item->name);
        }
        else if (!about || creature.Reached() >= 0.7f)
        {
            PRED_LOG_INFO(AI, "Creature {} leaves it lying, {:.2f} m from its grip, {:.2f} m from it, {:.2f} through{}", creature.NetId(), apart, glm::distance(lies.position, creature.Position()),
                          creature.Reached(), about ? "" : ", no longer after it");
            creature.StopReaching();
            m_taken.erase(carried);
        }
        return;
    }
    if (intent.putDown && !taken.layingDown && creature.Alive())
    {
        taken.layingDown = true;
        creature.Reach(creature.Before());
    }
    // Set down, or dropped there and then
    if (taken.layingDown ? creature.Reached() >= 0.5f || !creature.Alive() : !about)
    {
        PRED_LOG_INFO(AI, "Creature {} {}", creature.NetId(), taken.layingDown ? "puts it down" : "drops it");
        m_app->GetPhysics().SetLinearVelocity(pickup->body, taken.layingDown ? glm::vec3(0.0f) : creature.Velocity() * 0.7f);
        m_taken.erase(carried);
    }
}

void PredationGame::CarryTaken()
{
    PhysicsWorld& physics = m_app->GetPhysics();
    std::erase_if(m_taken,
                  [&](const auto& one)
                  { return std::none_of(m_creatures.begin(), m_creatures.end(), [&](const std::unique_ptr<Creature>& creature) { return creature->NetId() == one.first && creature->Alive(); }); });
    for (const auto& [id, taken] : m_taken)
    {
        const WorldObjects::Pickup* pickup = m_world.GetPickup(taken.pickup);
        if (taken.has && pickup != nullptr && pickup->alive)
        {
            physics.SetLinearVelocity(pickup->body, glm::vec3(0.0f));
            physics.SetAngularVelocity(pickup->body, glm::vec3(0.0f));
        }
    }
}

void PredationGame::PlaceTaken(float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const auto found = m_taken.find(creature->NetId());
        const WorldObjects::Pickup* pickup = found != m_taken.end() ? m_world.GetPickup(found->second.pickup) : nullptr;
        const ItemDefinition* item = pickup != nullptr && pickup->alive ? m_items.Get(pickup->item) : nullptr;
        if (item == nullptr)
        {
            creature->Bear(0.0f, false);
            continue;
        }
        Taken& taken = found->second;
        float thick = 0.0f;
        Transform at = HeldBy(*creature, *item, thick);
        creature->Bear(thick, taken.has);
        if (!taken.has)
        {
            continue;
        }
        taken.eased = std::min(taken.eased + dt / 0.18f, 1.0f);
        const float s = taken.eased * taken.eased * (3.0f - 2.0f * taken.eased);
        at.position = glm::mix(taken.from.position, at.position, s);
        at.rotation = glm::normalize(glm::slerp(taken.from.rotation, at.rotation, s));
        if (IsAuthority())
        {
            physics.SetTransform(pickup->body, at);
        }
        m_world.ShowPickup(m_scene, taken.pickup, at);
    }
}

} // namespace pred
