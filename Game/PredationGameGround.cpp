#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Render/SceneRenderer.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>

// What goes over soft ground, pressed into it (GroundMarks)

namespace pred
{
namespace
{
// What the weather settles on
enum class What : uint8_t
{
    Pickup,
    Person,
    Corpse,
    Beast,
    Giant,
    Drone
};

float Unit() { return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); }

// How deep a person's boot goes in, metres
constexpr float kInSnow = 0.075f;
constexpr float kInSand = 0.034f;
constexpr float kInDust = 0.026f;
constexpr float kInDirt = 0.011f;
constexpr float kInMud = 0.045f;
constexpr float kInGravel = 0.007f;
// How long a mark lasts in still air, seconds
constexpr double kFillsIn = 1500.0;
// What a boot bears down with, kilograms a square metre
constexpr float kBootLoad = 2600.0f;
} // namespace

PredationGame::Soft PredationGame::SoftAt(const glm::vec3& at) const
{
    Soft soft;
    const SiteMap* ground = GroundHere(at);
    if (ground == nullptr || std::abs(at.y - ground->Terrain().Height(at.x, at.z)) > 0.3f || ground->Plan().Indoors(at) ||
        (ground == &m_facility && m_facility.Shuttle().Aboard(at)) || (ground == &m_outpostGround && UnderOutpostRoof(at, 0.0f)))
    {
        return soft;
    }
    float level = 0.0f;
    if (ground->WaterAt(at, level) > 0.03f)
    {
        return soft;
    }
    const int surface = SurfaceIndexAt(at);
    if (surface < 0 || surface >= static_cast<int>(m_footsteps.size()))
    {
        return soft;
    }
    const std::string& under = m_footsteps[static_cast<size_t>(surface)].name;
    if (under == "metal" || under == "concrete" || under == "wood")
    {
        return soft;
    }
    const SiteMap::Look& look = ground->GetLook();
    const float wet = glm::smoothstep(0.3f, 0.9f, m_surfaceWet);
    // Snow packs down, dry sand slides aside and mud is squeezed out
    const auto snow = [&]
    {
        soft.moves = 0.16f;
        soft.steep = 3.0f;
    };
    const auto sand = [&]
    {
        soft.moves = 0.9f;
        soft.steep = 1.2f;
    };
    if (under == "snow")
    {
        soft.depth = kInSnow;
        snow();
    }
    else if (under == "sand")
    {
        soft.depth = kInSand;
        sand();
    }
    else if (under == "dirt")
    {
        soft.depth = glm::mix(kInDirt, kInMud, wet);
        soft.moves = glm::mix(0.4f, 0.75f, wet);
    }
    else if (under == "gravel")
    {
        soft.depth = look.surface == "regolith" ? kInDust : kInGravel;
        soft.moves = 0.5f;
        soft.steep = look.surface == "regolith" ? 2.5f : 1.0f;
    }
    // What has fallen on it since
    if (const float lies = (m_coverSnowy ? kInSnow : kInSand) * std::min(m_surfaceSnow, 1.0f); m_surfaceSnow > 0.15f && lies > soft.depth)
    {
        soft.depth = lies;
        soft.fallen = std::min(m_surfaceSnow, 1.0f);
        m_coverSnowy ? snow() : sand();
    }
    soft.lasts = kFillsIn;
    return soft;
}

void PredationGame::PressFoot(const glm::vec3& at, float yaw, bool left, float hard, uint8_t owner)
{
    const Soft soft = SoftAt(at);
    if (soft.depth <= 0.0f)
    {
        return;
    }
    GroundMarks::Mark mark;
    mark.shape = GroundMarks::Shape::Boot;
    mark.left = left;
    mark.owner = owner;
    mark.at = {at.x, at.z};
    mark.way = {std::sin(yaw), -std::cos(yaw)};
    mark.half = {0.055f, 0.152f};
    mark.depth = soft.depth * hard;
    mark.made = m_groundAge;
    soft.Give(mark);
    mark.when = m_campaign.clock;
    m_groundMarks.Leave(mark);
    // A little of it kicked up
    if (hard > 1.05f && soft.depth > 0.02f && glm::distance(at, m_renderEye) < 30.0f)
    {
        const SiteMap* ground = GroundHere(at);
        const glm::vec3 back{-std::sin(yaw), 0.0f, std::cos(yaw)};
        ParticleLook puff = m_coverSnowy && m_surfaceSnow > 0.3f || soft.depth > 0.05f ? Particles::SnowSpray() : Particles::Dust(ground->GroundTint(at.x, at.z), 0.25f);
        puff.alpha *= 0.5f;
        puff.speed *= 0.5f;
        m_particles.Emit(at + glm::vec3(0.0f, 0.03f, 0.0f), glm::normalize(back + glm::vec3(0.0f, 0.7f, 0.0f)), 2, puff, at.y);
    }
}

void PredationGame::PressPaw(const glm::vec3& at, float yaw, float wide, int toes, float hard)
{
    const Soft soft = SoftAt(at);
    if (soft.depth <= 0.0f)
    {
        return;
    }
    GroundMarks::Mark mark;
    mark.shape = GroundMarks::Shape::Paw;
    mark.toes = static_cast<uint8_t>(std::clamp(toes, 2, 6));
    mark.at = {at.x, at.z};
    mark.way = {std::sin(yaw), -std::cos(yaw)};
    mark.half = {wide, wide * 1.3f};
    mark.depth = soft.depth * hard;
    mark.made = m_groundAge;
    soft.Give(mark);
    mark.lasts *= 1.3;
    mark.when = m_campaign.clock;
    m_groundMarks.Leave(mark);
}

bool PredationGame::PressBlow(const glm::vec3& at, float wide, float deep)
{
    const Soft soft = SoftAt(at);
    if (soft.depth < 0.005f)
    {
        return false;
    }
    GroundMarks::Mark mark;
    mark.shape = GroundMarks::Shape::Crater;
    const float give = std::clamp(soft.depth / kInSand, 0.35f, 1.6f);
    mark.at = {at.x, at.z};
    mark.half = glm::vec2(wide * (0.85f + 0.3f * Random01()) * std::sqrt(give));
    mark.depth = deep * give;
    mark.phase = 6.28f * Random01();
    mark.made = m_groundAge;
    soft.Give(mark);
    mark.lasts *= 1.5;
    mark.when = m_campaign.clock;
    m_groundMarks.Leave(mark);
    return true;
}

void PredationGame::PressDrones(uint8_t owner, const SupportDrone& drone)
{
    DroneTrail& trail = m_droneTrails[owner];
    const SiteMap* ground = drone.Form() == DroneForm::Drive ? GroundHere(drone.Position()) : nullptr;
    for (int leg = 0; leg < DroneRig::kLegs; ++leg)
    {
        DroneTrail::Tyre& tyre = trail.tyres[static_cast<size_t>(leg)];
        const glm::vec3 hub(drone.Rig().Of(DroneRig::FirstLeg + leg * DroneRig::kPerLeg + DroneRig::Wheel)[3]);
        const bool down = ground != nullptr && hub.y - DroneRig::kWheelRadius - ground->Terrain().Height(hub.x, hub.z) < 0.03f;
        const glm::vec2 at{hub.x, hub.z};
        if (!down)
        {
            tyre.down = false;
            continue;
        }
        const float gone = glm::distance(at, tyre.at);
        if (!tyre.down || gone > 1.5f)
        {
            tyre.down = true;
            tyre.at = at;
            continue;
        }
        if (gone < 0.09f)
        {
            continue;
        }
        const Soft soft = SoftAt({hub.x, hub.y - DroneRig::kWheelRadius, hub.z});
        GroundMarks::Mark mark;
        mark.shape = GroundMarks::Shape::Tyre;
        mark.at = (at + tyre.at) * 0.5f;
        mark.way = (at - tyre.at) / gone;
        mark.half = {0.021f, gone * 0.5f + 0.004f};
        mark.phase = tyre.rolled + gone * 0.5f;
        mark.depth = soft.depth * 0.55f;
        mark.made = m_groundAge;
        soft.Give(mark);
        mark.when = m_campaign.clock;
        m_groundMarks.Leave(mark);
        tyre.rolled += gone;
        tyre.at = at;
    }
}

void PredationGame::PressBodies()
{
    // Whatever is loose and has come down on it: what was dropped or thrown, and the dead
    static thread_local std::vector<PhysicsWorld::Moving> moving;
    m_app->GetPhysics().ActiveBodies(moving);
    for (const PhysicsWorld::Moving& each : moving)
    {
        const glm::vec3 middle = (each.low + each.high) * 0.5f;
        const glm::vec3 size = each.high - each.low;
        if (std::max({size.x, size.y, size.z}) < 0.05f || glm::distance(middle, m_renderEye) > 45.0f || DroneOwnerOf(each.body) >= 0)
        {
            continue;
        }
        const SiteMap* ground = GroundHere(middle);
        if (ground == nullptr || each.low.y - ground->Terrain().Height(middle.x, middle.z) > 0.025f)
        {
            continue;
        }
        Pressed& last = m_pressedBy[each.body.id];
        const glm::vec2 at{middle.x, middle.z};
        // Its axis nearest upright, and the other two flat on the ground
        int upright = 0;
        std::array<glm::vec3, 3> axes;
        for (int k = 0; k < 3; ++k)
        {
            glm::vec3 unit(0.0f);
            unit[k] = 1.0f;
            axes[static_cast<size_t>(k)] = each.at.rotation * unit;
            upright = std::abs(axes[static_cast<size_t>(k)].y) > std::abs(axes[static_cast<size_t>(upright)].y) ? k : upright;
        }
        int along = (upright + 1) % 3;
        int across = (upright + 2) % 3;
        if (each.half[across] > each.half[along])
        {
            std::swap(along, across);
        }
        const glm::vec3 way = axes[static_cast<size_t>(along)];
        const float speed = glm::length(each.velocity);
        const float gone = last.known ? glm::distance(at, last.at) : 1.0e9f;
        const float turned = last.known ? 1.0f - std::abs(glm::dot(glm::normalize(glm::vec2(way.x, way.z) + glm::vec2(1.0e-5f)), last.way)) : 1.0f;
        const float step = std::max(each.half[across] * 0.7f, 0.05f);
        // Something great only where it comes to lie
        const bool great = each.half[across] > 0.45f;
        if ((gone < step && turned < 0.04f) || (great && speed > 0.7f))
        {
            continue;
        }
        const Soft soft = SoftAt({middle.x, each.low.y, middle.z});
        const bool sliding = !great && last.known && gone < 1.2f && speed > 0.25f;
        const glm::vec2 from = last.at;
        last.known = true;
        last.at = at;
        last.way = glm::normalize(glm::vec2(way.x, way.z) + glm::vec2(1.0e-5f));
        if (soft.depth <= 0.0f)
        {
            continue;
        }
        const float area = std::max(4.0f * each.half[across] * each.half[along], 0.002f);
        const float load = std::clamp(std::pow(each.mass / area / kBootLoad, 0.4f) + 0.08f * std::max(-each.velocity.y, 0.0f), 0.18f, 2.2f);
        GroundMarks::Mark mark;
        mark.made = m_groundAge;
        soft.Give(mark);
        mark.depth = soft.depth * load;
        if (sliding)
        {
            // Dragged: a trough from where it was
            mark.shape = GroundMarks::Shape::Drag;
            mark.at = (at + from) * 0.5f;
            mark.way = (at - from) / std::max(gone, 1.0e-4f);
            const float side = std::abs(glm::dot(glm::vec2(-mark.way.y, mark.way.x), last.way));
            mark.half = {glm::mix(each.half[across], each.half[along], side), gone * 0.5f + 0.03f};
            mark.depth *= 0.75f;
        }
        else
        {
            mark.shape = each.boxy ? GroundMarks::Shape::Block : GroundMarks::Shape::Pad;
            mark.at = at;
            mark.way = last.way;
            mark.half = {std::max(each.half[across], 0.012f), std::max(each.half[along], 0.012f)};
        }
        mark.when = m_campaign.clock;
        m_groundMarks.Leave(mark);
    }
    // Forgotten once it is gone or has lain still
    if (m_pressedBy.size() > 400)
    {
        m_pressedBy.clear();
    }
}

void PredationGame::PressCrawling(uint8_t player, const PlayerState& state)
{
    // On their belly a person leaves a trough, and coming down from a height both feet go in
    Pressed& last = m_crawled[player];
    const glm::vec2 at{state.position.x, state.position.z};
    if (state.alive && state.grounded && last.falling > 3.2f)
    {
        const glm::vec3 across{std::cos(state.yaw), 0.0f, std::sin(state.yaw)};
        const float hard = 1.0f + 0.12f * std::min(last.falling, 9.0f);
        PressFoot(state.position - across * 0.13f, state.yaw, true, hard, player);
        PressFoot(state.position + across * 0.13f, state.yaw, false, hard, player);
    }
    last.falling = state.grounded ? 0.0f : std::max(last.falling, -state.velocity.y);
    if (!state.alive || !state.grounded || state.stance != PlayerStance::Prone)
    {
        last.known = false;
        return;
    }
    const float gone = last.known ? glm::distance(at, last.at) : 0.0f;
    if (!last.known || gone > 1.5f)
    {
        last.known = true;
        last.at = at;
        return;
    }
    if (gone < 0.16f)
    {
        return;
    }
    const Soft soft = SoftAt(state.position);
    GroundMarks::Mark mark;
    mark.shape = GroundMarks::Shape::Drag;
    mark.at = (at + last.at) * 0.5f;
    mark.way = (at - last.at) / gone;
    mark.half = {0.24f, gone * 0.5f + 0.06f};
    mark.depth = soft.depth * 0.55f;
    mark.phase = static_cast<float>(player);
    mark.made = m_groundAge;
    soft.Give(mark);
    mark.when = m_campaign.clock;
    m_groundMarks.Leave(mark);
    last.at = at;
}

void PredationGame::UpdateSoil(PlayerBody& body, uint8_t player, const PlayerState& state, float dt)
{
    Soiled& on = m_soiled[player];
    const glm::vec2 at{state.position.x, state.position.z};
    const float gone = on.known ? glm::distance(at, on.at) : 0.0f;
    on.known = true;
    on.at = at;
    const SiteMap* ground = GroundHere(state.position);
    float level = 0.0f;
    const float under = ground != nullptr && ground->WaterAt(state.position, level) > 0.0f ? level - state.position.y : 0.0f;
    const Soft soft = state.grounded && under <= 0.03f && ground != nullptr ? SoftAt(state.position) : Soft{};
    if (soft.depth > 0.0f && gone < 2.0f)
    {
        // As much as the ground is soft, most of it in the first few hundred metres
        const float loose = std::clamp(soft.depth / kInDust, 0.3f, 1.6f);
        const bool snowy = m_coverSnowy && m_surfaceSnow > 0.3f || soft.moves < 0.2f;
        const glm::vec3 colour = snowy ? glm::vec3(0.82f, 0.86f, 0.9f) : ground->GroundTint(at.x, at.y) * glm::mix(1.0f, 0.6f, glm::smoothstep(0.3f, 0.9f, m_surfaceWet));
        const bool crawling = state.stance == PlayerStance::Prone;
        const float more = gone * loose * (snowy ? 1.6f : 1.0f);
        on.colour = on.up + on.over < 0.01f ? colour : glm::mix(on.colour, colour, std::min(more / 40.0f, 1.0f));
        // Snow falls off boots again before it gets far up them
        on.snowy = snowy;
        on.up += std::max((snowy ? 0.34f : 0.9f) - on.up, 0.0f) * std::min(more / (crawling ? 30.0f : 170.0f), 1.0f);
        on.over += std::max((crawling ? 0.6f : 0.16f) - on.over, 0.0f) * std::min(more / (crawling ? 45.0f : 900.0f), 1.0f);
    }
    // Rain and wading wash it off, and it drops off slowly indoors
    const bool in = ground == nullptr || ground->Plan().Indoors(state.position) || (ground == &m_facility && m_facility.Shuttle().Aboard(state.position)) ||
                    (ground == &m_outpostGround && UnderOutpostRoof(state.position, 0.0f));
    const bool rained = !in && Weather::KindOf(ground->GetLook().weather) == Weather::Kind::Rain;
    const float off = dt * ((rained ? m_stormNow / 90.0f : 0.0f) + (in ? 1.0f / (on.snowy ? 30.0f : 240.0f) : 0.0f));
    on.up = std::max(on.up - off - (under > 0.2f ? dt / 8.0f : 0.0f), 0.0f);
    on.over = std::max(on.over - off - (under > 0.9f ? dt / 8.0f : 0.0f), 0.0f);
    const auto steps = [](float value) { return std::round(value * 256.0f) / 256.0f; };
    body.SetSoiled(m_scene, glm::vec4(on.colour, steps(on.up)), state.position.y, steps(on.over));
    // Wet from the rain or the water, and a while drying
    const bool raining = rained && m_stormNow > 0.05f;
    on.wet = std::clamp(on.wet + (raining ? m_stormNow * dt / 14.0f : -dt / (in ? 80.0f : 60.0f)), 0.0f, 1.0f);
    // The water runs off it once it is out, and drips
    on.pours = std::max(on.pours - dt / 9.0f, 0.0f);
    if (under > 0.1f)
    {
        on.wetUp = on.wet < 0.02f ? under : std::max(on.wetUp, under);
        on.wet = 1.0f;
        on.pours = std::min(under / 0.8f, 1.0f);
    }
    if (raining && on.wet > 0.02f)
    {
        on.wetUp = std::min(on.wetUp + dt * 0.4f, 2.0f);
    }
    on.dripIn -= dt;
    if (on.pours > 0.05f && under < 0.6f && on.dripIn <= 0.0f && glm::distance(state.position, m_renderEye) < 25.0f)
    {
        on.dripIn = glm::mix(0.35f, 0.03f, on.pours);
        const float a = Unit() * glm::two_pi<float>();
        const float high = glm::mix(under + 0.1f, std::max(std::min(on.wetUp, 1.4f), under + 0.15f), Unit());
        Burst(state.position + glm::vec3(std::cos(a) * 0.24f, high, std::sin(a) * 0.24f), {0.0f, -1.0f, 0.0f}, 1, Particles::WaterDrops());
    }
    const float wet = under > 1.4f ? 0.0f : steps(on.wet);
    body.SetDrenched(m_scene, wet > 0.0f && (raining || on.pours > 0.0f) ? 1.0f + wet : wet, std::round(on.wetUp * 50.0f) / 50.0f);
}

void PredationGame::CleanPerson(uint8_t player)
{
    m_soiled.erase(player);
    m_settled.erase((static_cast<uint64_t>(What::Person) << 56) | player);
}

void PredationGame::UpdateSettling(float dt)
{
    UpdateSoil(m_body, LocalPlayerId(), m_player.State(), dt);
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        UpdateSoil(avatar->body, avatar->id, avatar->state, dt);
    }
    constexpr float kEvery = 0.2f;
    m_settleIn -= dt;
    if (m_settleIn > 0.0f)
    {
        return;
    }
    const float step = kEvery - m_settleIn;
    m_settleIn = kEvery;
    // What was there before anybody came has had it on it all along
    const uint32_t here = GroundSeed();
    const bool before = here != m_settledGround;
    if (before)
    {
        m_settledGround = here;
        m_settled.clear();
    }
    for (auto& [key, each] : m_settled)
    {
        each.kept = false;
    }
    // How much lies on it now, in steps too small to see
    const auto settle = [&](What what, uint64_t id, const glm::vec3& at, float most, bool old)
    {
        const auto [found, added] = m_settled.try_emplace((static_cast<uint64_t>(what) << 56) | id);
        Settled& on = found->second;
        const SiteMap* ground = GroundHere(at);
        float level = 0.0f;
        const bool in = ground == nullptr || ground->Plan().Indoors(at) ||
                        (ground == &m_facility && m_facility.Shuttle().Aboard(at)) || ground->WaterAt(at, level) > 0.3f ||
                        (ground == &m_outpostGround && UnderOutpostRoof(at, 0.0f));
        if (added)
        {
            on.amount = old && !in ? most : 0.0f;
            on.at = at;
        }
        const float speed = glm::distance(at, on.at) / step;
        on.at = at;
        on.kept = true;
        const Weather::Kind kind = in ? Weather::Kind::None : Weather::KindOf(ground->GetLook().weather);
        if (in)
        {
            on.amount -= step / 40.0f;
        }
        else if (kind == Weather::Kind::Rain)
        {
            on.amount += m_stormNow * step / 10.0f;
        }
        else
        {
            // Moving shakes it off little by little, never all of it while more comes down
            on.amount += kind != Weather::Kind::None ? m_stormNow * step / 110.0f : 0.0f;
            const float least = kind != Weather::Kind::None ? std::min(most * 0.45f * m_stormNow, on.amount) : 0.0f;
            on.amount = std::max(on.amount - (speed > 0.5f ? step * std::min(speed, 6.0f) * 0.005f : 0.0f), least);
        }
        on.amount = std::clamp(on.amount, 0.0f, most);
        return std::round(on.amount * 256.0f) / 256.0f;
    };
    constexpr float kAll = 0.99f;
    // What is alive is warm, and never lies under it
    constexpr float kLiving = 0.42f;
    const auto lay = [&](const std::vector<Entity>& parts, float amount)
    {
        for (const Entity part : parts)
        {
            if (MeshRenderer* piece = m_scene.GetMeshRenderer(part); piece != nullptr && piece->material.weathering != amount)
            {
                piece->material.weathering = amount;
            }
        }
    };
    for (size_t i = 0; i < m_world.Pickups().size(); ++i)
    {
        const WorldObjects::Pickup& pickup = m_world.Pickups()[i];
        if (const Transform* at = pickup.alive ? m_scene.GetTransform(pickup.entity) : nullptr)
        {
            lay(pickup.parts, settle(What::Pickup, i, at->position, kAll, before));
        }
    }
    const auto person = [&](PlayerBody& body, uint8_t id, const PlayerState& state)
    { body.SetSettled(m_scene, settle(What::Person, id, state.position, state.alive ? kLiving : kAll, false)); };
    person(m_body, LocalPlayerId(), m_player.State());
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        person(avatar->body, avatar->id, avatar->state);
    }
    for (const Corpse& corpse : m_corpses)
    {
        lay(corpse.parts, settle(What::Corpse, static_cast<uint64_t>(corpse.id), corpse.at, kAll, false));
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        creature->SetSettled(settle(What::Beast, static_cast<uint64_t>(creature->NetId()), creature->Position(), creature->Alive() ? kLiving : kAll, false));
    }
    if (m_giant != nullptr)
    {
        m_giant->SetSettled(settle(What::Giant, 0, m_giant->Position(), kLiving, false));
    }
    if (m_supportDrone.Active())
    {
        m_supportDrone.SetSettled(m_scene, settle(What::Drone, LocalPlayerId(), m_supportDrone.Position(), kAll, false));
    }
    for (auto& [owner, proxy] : m_remoteDrones)
    {
        proxy.SetSettled(m_scene, settle(What::Drone, owner, proxy.Position(), kAll, false));
    }
    std::erase_if(m_settled, [](const auto& each) { return !each.second.kept; });
}

void PredationGame::PressLandings(float dt)
{
    for (Landing& landing : m_landings)
    {
        landing.in -= dt;
        if (landing.in > 0.0f || glm::distance(landing.at, m_renderEye) > 180.0f)
        {
            continue;
        }
        const Soft soft = SoftAt(landing.at);
        const std::vector<MeshVertex>* skin = nullptr;
        const std::vector<uint32_t>* triangles = nullptr;
        const Transform* placed = nullptr;
        if (landing.of < 0 && m_giant)
        {
            skin = &m_giant->PosedSkin();
            triangles = &m_giant->SkinTriangles();
            placed = m_scene.GetTransform(m_giant->SkinEntity());
        }
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (landing.of >= 0 && creature->NetId() == landing.of)
            {
                skin = &creature->PosedSkin();
                triangles = &creature->SkinTriangles();
                placed = m_scene.GetTransform(creature->SkinEntity());
            }
        }
        GroundMarks::Mark mark;
        if (soft.depth > 0.0f && skin != nullptr && placed != nullptr && !skin->empty() &&
            m_groundMarks.Under(*skin, *triangles, *placed, landing.at, landing.reach, std::min(soft.depth * landing.hard, GroundMarks::kDeepest), mark, false, soft.moves, soft.steep))
        {
            mark.made = m_groundAge;
            mark.when = m_campaign.clock;
            soft.Give(mark);
            mark.lasts *= 1.3;
            m_groundMarks.Leave(mark);
        }
    }
    std::erase_if(m_landings, [](const Landing& each) { return each.in <= 0.0f; });
}

void PredationGame::PressTrailing(const Creature& creature)
{
    if (creature.Clinging() != Creature::Cling::Floor || creature.Airborne() > 0.0f || creature.Ragdolled() || glm::distance(creature.Position(), m_renderEye) > 45.0f)
    {
        return;
    }
    const SiteMap* ground = GroundHere(creature.Position());
    if (ground == nullptr || SoftAt({creature.Position().x, ground->Terrain().Height(creature.Position().x, creature.Position().z), creature.Position().z}).depth <= 0.0f)
    {
        return;
    }
    const std::vector<SkinBone>& bones = creature.Skin().bones;
    const float load = std::clamp(0.4f + creature.Capabilities().mass / 600.0f, 0.4f, 1.6f);
    for (size_t i = 0; i < bones.size(); ++i)
    {
        const SkinBone& bone = bones[i];
        // Its feet are pressed as they land
        if (bone.kind == BoneKind::End || bone.kind == BoneKind::Lower || bone.kind == BoneKind::Jaw)
        {
            continue;
        }
        const glm::vec3 tail(creature.BoneWorld(static_cast<int>(i)) * bone.restInverse * glm::vec4(bone.tail, 1.0f));
        const float up = tail.y - bone.radius - ground->Terrain().Height(tail.x, tail.z);
        const uint32_t key = (static_cast<uint32_t>(creature.NetId()) << 16) | static_cast<uint32_t>(i);
        if (up > 0.02f)
        {
            m_trailed.erase(key);
            continue;
        }
        Pressed& last = m_trailed[key];
        const glm::vec2 at{tail.x, tail.z};
        const float gone = last.known ? glm::distance(at, last.at) : 0.0f;
        const float wide = std::clamp(bone.radius * 0.75f, 0.02f, 0.6f);
        const bool first = !last.known || gone > 1.5f;
        if (!first && gone < std::max(wide * 0.6f, 0.05f))
        {
            continue;
        }
        const glm::vec2 from = last.at;
        last.known = true;
        last.at = at;
        const Soft soft = SoftAt({tail.x, ground->Terrain().Height(tail.x, tail.z), tail.z});
        if (soft.depth <= 0.0f)
        {
            continue;
        }
        GroundMarks::Mark mark;
        mark.shape = first ? GroundMarks::Shape::Pad : GroundMarks::Shape::Drag;
        mark.at = first ? at : (at + from) * 0.5f;
        mark.way = first ? glm::vec2(0.0f, -1.0f) : (at - from) / gone;
        mark.half = first ? glm::vec2(wide) : glm::vec2(wide, gone * 0.5f + 0.03f);
        mark.depth = std::min(soft.depth * load, GroundMarks::kDeepest);
        mark.phase = static_cast<float>(i);
        mark.made = m_groundAge;
        soft.Give(mark);
        mark.when = m_campaign.clock;
        m_groundMarks.Leave(mark);
    }
}

void PredationGame::PressLying(int of, const std::vector<MeshVertex>& skin, const Transform& placed, float reach, float hard, float dt)
{
    if (skin.empty())
    {
        return;
    }
    // Once it has come to rest, and again if it is moved
    const auto at = [&](size_t i) { return placed.position + placed.rotation * (placed.scale * skin[i].position); };
    glm::vec3 middle(0.0f);
    const size_t step = std::max<size_t>(skin.size() / 16, 1);
    int counted = 0;
    for (size_t i = 0; i < skin.size(); i += step, ++counted)
    {
        middle += at(i);
    }
    middle /= static_cast<float>(counted);
    Lain& lain = m_lain[of];
    const float gone = glm::distance(middle, lain.at);
    if (gone > (lain.pressed ? reach * 0.4f : 0.02f * std::max(reach, 1.0f)))
    {
        lain = {middle, 0.0f, false};
    }
    lain.still += dt;
    if (lain.pressed || lain.still < 0.5f || glm::distance(middle, m_renderEye) > 150.0f)
    {
        return;
    }
    lain.pressed = true;
    const SiteMap* ground = GroundHere(middle);
    if (ground == nullptr)
    {
        return;
    }
    // Wherever any of it is down, by squares
    std::set<std::pair<int, int>> squares;
    const float square = reach * 1.6f;
    for (size_t i = 0; i < skin.size(); i += 5)
    {
        const glm::vec3 p = at(i);
        const std::pair<int, int> key{static_cast<int>(std::floor(p.x / square)), static_cast<int>(std::floor(p.z / square))};
        if (squares.count(key) == 0 && p.y - ground->Terrain().Height(p.x, p.z) < 0.06f * std::max(reach, 1.0f))
        {
            squares.insert(key);
            const glm::vec2 centre{(static_cast<float>(key.first) + 0.5f) * square, (static_cast<float>(key.second) + 0.5f) * square};
            m_landings.push_back({of, {centre.x, ground->Terrain().Height(centre.x, centre.y), centre.y}, 0.02f * static_cast<float>(squares.size()), reach, hard});
            if (squares.size() >= 70)
            {
                break;
            }
        }
    }
}

void PredationGame::PressOldSteps(float dt)
{
    if (m_oldStepsIn < 0.0f)
    {
        return;
    }
    const std::vector<Spoor::Marks::Step>& steps = m_facility.OldSteps();
    m_oldStepsIn -= dt;
    const Creature* walker = m_creatures.empty() ? nullptr : m_creatures.front().get();
    if (!steps.empty() && walker == nullptr && !m_giant && m_oldStepsIn >= 0.0f)
    {
        return;
    }
    m_oldStepsIn = -1.0f;
    float deepest = 0.0f;
    Soft most;
    std::vector<Soft> under;
    for (const Spoor::Marks::Step& step : steps)
    {
        under.push_back(SoftAt({step.at.x, m_facility.Terrain().Height(step.at.x, step.at.y), step.at.y}));
        most = under.back().depth > deepest ? under.back() : most;
        deepest = std::max(deepest, under.back().depth);
    }
    if (deepest <= 0.0f)
    {
        return;
    }
    // The underside of a foot of each side, and which way it was facing
    std::array<GroundMarks::Mark, 2> soles;
    std::array<glm::vec2, 2> from{};
    glm::vec2 ahead{0.0f, -1.0f};
    bool known = false;
    float hard = 1.0f;
    if (m_giant)
    {
        hard = 4.5f;
        const Transform* placed = m_scene.GetTransform(m_giant->SkinEntity());
        const std::vector<glm::vec3> feet = m_giant->Feet();
        const std::vector<bool> stepping = m_giant->Stepping();
        for (size_t i = 0; placed != nullptr && !known && i < feet.size(); ++i)
        {
            known = (i >= stepping.size() || !stepping[i]) &&
                    m_groundMarks.Under(m_giant->PosedSkin(), m_giant->SkinTriangles(), *placed, feet[i], m_giant->FootReach(), std::min(deepest * hard, GroundMarks::kDeepest), soles[0], true, most.moves, most.steep);
            from[0] = {feet[i].x, feet[i].z};
        }
        soles[1] = soles[0];
        from[1] = from[0];
        ahead = {std::sin(m_giant->Yaw()), -std::cos(m_giant->Yaw())};
    }
    else if (walker != nullptr)
    {
        // As it is made, standing
        const CreatureSkin& skin = walker->Skin();
        const float mass = walker->Capabilities().mass;
        const float reach = std::clamp(0.22f * std::cbrt(mass / 25.0f), 0.16f, 1.5f);
        hard = std::clamp(0.75f + mass / 400.0f, 0.75f, 1.9f);
        std::array<float, 2> lowest{1.0e9f, 1.0e9f};
        for (const SkinBone& bone : skin.bones)
        {
            const size_t side = bone.tail.x < 0.0f ? 0 : 1;
            if (bone.kind != BoneKind::End || bone.tail.y > lowest[side] - 0.01f)
            {
                continue;
            }
            glm::vec3 foot = (bone.head + bone.tail) * 0.5f;
            foot.y = 1.0e9f;
            for (const MeshVertex& vertex : skin.mesh.vertices)
            {
                foot.y = std::abs(vertex.position.x - foot.x) < reach && std::abs(vertex.position.z - foot.z) < reach ? std::min(foot.y, vertex.position.y) : foot.y;
            }
            GroundMarks::Mark sole;
            if (m_groundMarks.Under(skin.mesh.vertices, skin.mesh.indices, Transform{}, foot, reach, std::min(deepest * hard, GroundMarks::kDeepest), sole, true, most.moves, most.steep))
            {
                lowest[side] = bone.tail.y;
                soles[side] = sole;
                from[side] = {foot.x, foot.z};
                known = true;
            }
        }
        for (size_t side = 0; side < 2; ++side)
        {
            if (lowest[side] > 1.0e8f)
            {
                soles[side] = soles[1 - side];
                from[side] = from[1 - side];
            }
        }
    }
    int pressed = 0;
    for (size_t i = 0; known && i < steps.size(); ++i)
    {
        if (under[i].depth <= 0.0f)
        {
            continue;
        }
        const size_t side = steps[i].left ? 0 : 1;
        GroundMarks::Mark mark = soles[side];
        // From the way it stood to the way it went
        const glm::vec2 turn{glm::dot(ahead, steps[i].way), ahead.x * steps[i].way.y - ahead.y * steps[i].way.x};
        const auto turned = [&](const glm::vec2& v) { return glm::vec2(v.x * turn.x - v.y * turn.y, v.x * turn.y + v.y * turn.x); };
        mark.at = steps[i].at + turned(soles[side].at - from[side]);
        mark.way = turned(soles[side].way);
        mark.depth = std::min(under[i].depth * hard, GroundMarks::kDeepest);
        // Some while ago, and slow to go
        under[i].Give(mark);
        mark.lasts *= 4.0;
        mark.made = m_groundAge - mark.lasts * static_cast<double>(0.1f + 0.35f * Random01());
        mark.when = -1.0e9;
        m_groundMarks.Leave(mark);
        ++pressed;
    }
    PRED_LOG_INFO(Gameplay, "Old steps: {} of {} pressed", pressed, steps.size());
}

void PredationGame::UpdateGroundMarks(float dt)
{
    PRED_PROFILE_SCOPE("Update: ground marks");
    // Other ground, none of it on it yet
    const uint32_t here = GroundSeed();
    if (here != m_marksGround)
    {
        m_marksGround = here;
        m_groundMarks.Clear();
        m_pressedBy.clear();
        m_crawled.clear();
        m_landings.clear();
        m_trailed.clear();
        m_lain.clear();
        m_oldStepsIn = 4.0f;
    }
    Environment& environment = m_scene.GetEnvironment();
    environment.marked = false;
    const SiteMap* ground = m_screen == Screen::Playing ? GroundHere(m_renderEye) : nullptr;
    if (ground == nullptr)
    {
        return;
    }
    // Snow, ash and sand coming down fill in all that is there, old and new, and rain washes it out; without air nothing does
    const SiteMap::Look& look = ground->GetLook();
    const Weather::Kind kind = Weather::KindOf(look.weather);
    const float amount = kind == Weather::Kind::None ? 0.0f : std::clamp(m_stormNow, 0.0f, 1.0f);
    const float filling = kind == Weather::Kind::Rain ? 7.0f * amount : 4.0f * std::sqrt(amount) + 22.0f * amount * amount;
    const double gone = m_groundAgedAt >= 0.0 ? std::max(m_campaign.clock - m_groundAgedAt, 0.0) : 0.0;
    m_groundAgedAt = m_campaign.clock;
    m_groundAge += gone * static_cast<double>(look.airless ? 0.0f : 1.0f + filling);

    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const Transform* placed = m_scene.GetTransform(creature->SkinEntity());
        if (creature->Ragdolled() && placed != nullptr)
        {
            const float mass = creature->Capabilities().mass;
            PressLying(creature->NetId(), creature->PosedSkin(), *placed, std::clamp(0.4f * std::cbrt(mass / 60.0f), 0.3f, 1.2f), std::clamp(0.8f + mass / 400.0f, 0.8f, 2.2f), dt);
        }
        else
        {
            PressTrailing(*creature);
            m_lain.erase(creature->NetId());
        }
    }
    if (const Transform* placed = m_giant && m_giant->Dead() ? m_scene.GetTransform(m_giant->SkinEntity()) : nullptr)
    {
        PressLying(-1, m_giant->PosedSkin(), *placed, 2.2f, 5.0f, dt);
    }
    PressLandings(dt);
    PressOldSteps(dt);
    PressBodies();
    PressCrawling(LocalPlayerId(), m_player.State());
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        PressCrawling(avatar->id, avatar->state);
    }
    SceneRenderer& renderer = m_app->GetSceneRenderer();
    m_groundMarks.SetFallen(look.biome == "frozen" ? 1.0f : m_surfaceSnow);
    m_groundMarks.Update(m_renderEye, m_groundAge, [&renderer](int x, int y, const uint16_t* texels)
                         { renderer.UpdateGroundMap(GroundMarks::kSize, x, y, GroundMarks::kTile, texels); });
    environment.marked = m_groundMarks.Any();
    const float wet = glm::smoothstep(0.3f, 0.9f, m_surfaceWet);
    environment.marks = {1.0f / (GroundMarks::kNear * GroundMarks::kSize), 1.0f / (GroundMarks::kFar * GroundMarks::kSize), GroundMarks::kNear, wet};
    const std::string& set = ground->GetLook().surface;
    const bool snowy = set == "snow_02" || m_coverSnowy && m_surfaceSnow > 0.4f;
    // Snow packed is a shade bluer and closer, earth and sand turned up are darker, the more so wet
    environment.marksTint = snowy ? glm::vec4(0.84f, 0.89f, 0.95f, 0.8f) : glm::vec4(glm::mix(glm::vec3(0.76f, 0.73f, 0.69f), glm::vec3(0.6f, 0.57f, 0.53f), wet), 1.0f - 0.55f * wet);
}

void PredationGame::BrushCover(float deltaSeconds)
{
    Environment& environment = m_scene.GetEnvironment();
    environment.shapedCover = cv_grass.Get() > 0.0f;
    environment.walkerCount = 0;
    const auto push = [&](const glm::vec3& at, float reach)
    {
        if (environment.walkerCount < environment.walkers.size() && glm::distance(at, m_renderEye) < 40.0f + reach)
        {
            environment.walkers[environment.walkerCount++] = glm::vec4(at, reach);
        }
    };
    const auto walks = [&](int id, const glm::vec3& at)
    {
        push(at, 0.6f);
        glm::vec3& was = m_brushed.try_emplace(id, at).first->second;
        was = glm::distance(was, at) > 6.0f ? at : glm::mix(at, was, std::exp(-deltaSeconds * 2.2f));
        if (glm::distance(was, at) > 0.25f)
        {
            push(was, 0.5f);
        }
    };
    if (m_player.State().alive)
    {
        walks(-1, m_player.View().renderPosition);
    }
    for (const RemotePlayerView& other : RemotePlayers())
    {
        if (other.alive)
        {
            walks(other.id, other.position);
        }
    }
    if (m_giant)
    {
        for (const glm::vec3& foot : m_giant->Feet())
        {
            push(foot, 2.2f);
        }
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        push(creature->Position(), 0.8f);
    }
}

} // namespace pred
