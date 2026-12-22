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
    if (glass == nullptr || glass->broken || glass->tough)
    {
        return false;
    }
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
    PlayNamed("World/glass_break", at, 1.0f, 0.92f + 0.16f * Unit());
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

int PredationGame::WindowNear(const glm::vec3& at, float reach, bool whole) const
{
    int best = -1;
    float nearest = reach;
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass* glass = m_facility.Window(window);
        if (glass->tough || (whole && glass->broken))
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

bool PredationGame::ByBrokenWindow(const glm::vec3& at) const
{
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass* glass = m_facility.Window(window);
        if (glass->broken && !glass->indoor && glm::distance(glass->centre, at) < 5.0f)
        {
            return true;
        }
    }
    return false;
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
            BreakWindow(WindowNear(at, 1.6f, true), at, way * 9.0f, -1);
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
        if (glass.tough || std::max(glass.size.x, glass.size.z) < 0.7f || glass.size.y < 0.7f)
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
