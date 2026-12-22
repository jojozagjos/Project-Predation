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
        if (m_facility.WindowOf(hit.body) < 0)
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
        const int window = result ? m_facility.WindowOf(result.body) : -1;
        const FacilityMap::Glass* glass = window >= 0 ? m_facility.Window(window) : nullptr;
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
            BreakWindow(window, result.position, shot.direction * 6.0f, shooter);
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
    }
    return result;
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
    const FacilityMap::Glass* glass = m_facility.Window(window);
    if (glass == nullptr || glass->broken || glass->sea)
    {
        return false;
    }
    const bool tough = glass->tough;
    const glm::vec3 centre = glass->centre;
    const glm::vec3 size = glass->size;
    const glm::vec3 through = glass->Through() * (glm::dot(push, glass->Through()) < 0.0f ? -1.0f : 1.0f);
    if (!m_facility.BreakWindow(m_scene, m_app->GetPhysics(), window, push))
    {
        return false;
    }
    if (quiet)
    {
        return true;
    }
    const glm::vec3 across{through.z, 0.0f, through.x};
    const float wide = std::max(size.x, size.z);
    const int spots = std::clamp(static_cast<int>(wide * size.y * 9.0f), 8, 26);
    const float hard = std::clamp(glm::length(push) * 0.35f, 0.7f, 3.5f);
    for (int i = 0; i < spots; ++i)
    {
        const glm::vec3 spot = centre + across * ((Unit() - 0.5f) * wide) + glm::vec3(0.0f, (Unit() - 0.5f) * size.y, 0.0f);
        // What it struck goes hardest, the rest drops out of the frame
        const float near = std::exp(-1.6f * glm::distance(spot, at));
        const float speed = hard * (0.25f + 0.9f * near);
        Burst(spot, through, 5, Particles::Glass(speed));
        Burst(spot, through, 7, Particles::GlassGrains(speed + 0.6f));
    }
    PlayNamed("World/glass_break", at, 1.0f, (tough ? 0.72f : 0.92f) + 0.16f * Unit());
    if (tough)
    {
        PlayNamed("World/door_bash", at, 1.0f, 0.6f);
    }
    if (m_facility.GetLook().airless && !m_facility.Window(window)->indoor)
    {
        // The room's air goes out by it
        AirRush rush;
        rush.at = centre;
        rush.in = WindowInward(*m_facility.Window(window));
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

void PredationGame::SendWindowsTo(int player)
{
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass* glass = m_facility.Window(window);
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
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass* glass = m_facility.Window(window);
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
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass* glass = m_facility.Window(window);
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
    return m_facility.Indoors(glass.centre + through * 0.9f) ? through : -through;
}

void PredationGame::ClearWindowAir()
{
    for (const AirRush& rush : m_airRushes)
    {
        m_app->GetAudio().Stop(rush.sound);
    }
    m_airRushes.clear();
}

void PredationGame::UpdateWindowAir(float dt, const glm::vec3& wind, Weather::Kind kind, float amount, const glm::vec3& ground)
{
    if (!m_facility.Built())
    {
        ClearWindowAir();
        return;
    }
    PhysicsWorld& physics = m_app->GetPhysics();
    // What the weather blows in
    if (kind != Weather::Kind::None && amount > 0.05f)
    {
        m_blownDue = std::min(m_blownDue + dt, 0.2f);
        constexpr float kEvery = 1.0f / 30.0f;
        for (; m_blownDue >= kEvery; m_blownDue -= kEvery)
        {
            for (int window = 0; window < m_facility.WindowCount(); ++window)
            {
                const FacilityMap::Glass* glass = m_facility.Window(window);
                if (!glass->broken || glass->indoor || glm::distance(glass->centre, m_renderEye) > 24.0f)
                {
                    continue;
                }
                const glm::vec3 in = WindowInward(*glass);
                // Hardest with the wind on it, a little of it eddying in whichever way it blows
                const float drive = std::clamp(0.45f + 0.11f * glm::dot(wind, in), 0.3f, 1.5f);
                const RayHit under = physics.RayCastStatic(glass->centre + in * 0.9f, {0.0f, -1.0f, 0.0f}, 8.0f);
                const float floor = under ? under.position.y + 0.005f : -1.0e9f;
                const float wide = std::max(glass->size.x, glass->size.z);
                const glm::vec3 across{in.z, 0.0f, in.x};
                const auto from = [&] { return glass->centre + in * 0.08f + across * ((Unit() - 0.5f) * wide * 0.94f) + glm::vec3(0.0f, (Unit() - 0.5f) * glass->size.y * 0.94f, 0.0f); };
                const glm::vec3 aside = across * std::clamp(glm::dot(wind, across) * 0.06f, -0.7f, 0.7f);
                const auto some = [&](float perSecond)
                {
                    const float each = perSecond * amount * drive * wide * glass->size.y * kEvery;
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
            BreakWindow(WindowNear(at, 1.6f, true, true), at, way * 9.0f, -1);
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
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass& glass = *m_facility.Window(window);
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
