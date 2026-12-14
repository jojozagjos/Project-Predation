#include "Game/Interaction/InteractionSystem.h"

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Scene/Scene.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pred
{

const char* InteractionKindName(InteractionKind kind)
{
    switch (kind)
    {
    case InteractionKind::Door:
        return "door";
    case InteractionKind::Pickup:
        return "pickup";
    case InteractionKind::HidingSpot:
        return "hiding spot";
    case InteractionKind::AmmoCrate:
        return "ammo crate";
    case InteractionKind::Terminal:
        return "terminal";
    case InteractionKind::Breaker:
        return "breaker";
    case InteractionKind::Launch:
        return "launch";
    case InteractionKind::Deploy:
        return "deploy";
    case InteractionKind::Loadout:
        return "loadout";
    case InteractionKind::Helm:
        return "helm";
    case InteractionKind::Hatch:
        return "hatch";
    case InteractionKind::Lift:
        return "lift";
    case InteractionKind::Device:
        return "device";
    case InteractionKind::Seat:
        return "seat";
    case InteractionKind::ShuttleDoor:
        return "shuttle door";
    case InteractionKind::SuitLocker:
        return "suit locker";

    case InteractionKind::Generic:
    default:
        return "generic";
    }
}

void InteractionSystem::Register(const Interactable& interactable)
{
    m_interactables[interactable.entity.Key()] = interactable;
}

void InteractionSystem::Unregister(Entity entity)
{
    m_interactables.erase(entity.Key());
    if (m_focus.valid && m_focus.entity == entity)
    {
        ClearFocus();
    }
}

void InteractionSystem::Clear()
{
    m_interactables.clear();
    ClearFocus();
}

Interactable* InteractionSystem::Find(Entity entity)
{
    const auto it = m_interactables.find(entity.Key());
    return it == m_interactables.end() ? nullptr : &it->second;
}

const Interactable* InteractionSystem::Find(Entity entity) const
{
    const auto it = m_interactables.find(entity.Key());
    return it == m_interactables.end() ? nullptr : &it->second;
}

const Interactable* InteractionSystem::FindByPayload(InteractionKind kind, int payload) const
{
    for (const auto& entry : m_interactables)
    {
        if (entry.second.kind == kind && entry.second.payload == payload)
        {
            return &entry.second;
        }
    }
    return nullptr;
}

void InteractionSystem::SetEnabled(Entity entity, bool enabled)
{
    if (Interactable* interactable = Find(entity))
    {
        interactable->enabled = enabled;
    }
}

void InteractionSystem::SetVerb(Entity entity, std::string verb)
{
    if (Interactable* interactable = Find(entity))
    {
        interactable->verb = std::move(verb);
    }
}

void InteractionSystem::ClearFocus()
{
    m_focus = Focus{};
}

glm::vec3 InteractionSystem::FocusPoint(const Scene& scene, const Interactable& interactable) const
{
    const Transform* transform = scene.GetTransform(interactable.entity);
    if (transform == nullptr)
    {
        return glm::vec3(0.0f);
    }
    return transform->position + transform->rotation * interactable.focusOffset;
}

bool InteractionSystem::InSight(const PhysicsWorld& physics, const glm::vec3& eye, const glm::vec3& point, const Interactable& interactable) const
{
    const glm::vec3 to = point - eye;
    const float distance = glm::length(to);
    const glm::vec3 along = to / std::max(distance, 1e-4f);
    // (Stopping a little short, so its own collision does not count as in the way of it.)
    const RayHit front = physics.RayCast(eye, along, distance - 0.05f);
    if (!front || std::find(interactable.own.begin(), interactable.own.end(), front.body) != interactable.own.end())
    {
        return true;
    }
    if (distance - front.distance > 0.45f)
    {
        return false;
    }
    // Something right at it. What it is sunk in or set on is no matter -- the rock round a core in its drilled hole, the bench a thing
    // lies against (FIX 778) -- but a wall between is: looked at from it back towards the eye, there is clear air, then the wall's far
    // face (you, 2026-12-13: the hatch's inside control was offered from outside, through the hull).
    const RayHit back = physics.RayCast(point, -along, distance);
    return !back || back.distance < 0.03f || front.distance + back.distance > distance - 0.02f;
}

const InteractionSystem::Focus& InteractionSystem::UpdateFocus(const Scene& scene,
                                                               const PhysicsWorld& physics,
                                                               const glm::vec3& eye,
                                                               const glm::vec3& forward,
                                                               float maxAngleDegrees, bool closeUp)
{
    ClearFocus();

    const float minimumDot = std::cos(glm::radians(std::clamp(maxAngleDegrees, 1.0f, 89.0f)));
    const glm::vec3 aim = glm::normalize(forward);

    float bestDot = minimumDot;
    const Interactable* best = nullptr;
    float bestDistance = 0.0f;

    for (const auto& [key, interactable] : m_interactables)
    {
        if (!interactable.enabled || interactable.closeUp != closeUp || !scene.IsAlive(interactable.entity))
        {
            continue;
        }

        const glm::vec3 point = FocusPoint(scene, interactable);
        const glm::vec3 toPoint = point - eye;
        const float distance = glm::length(toPoint);
        if (distance > interactable.range || distance < 1e-3f)
        {
            continue;
        }

        const float dot = glm::dot(toPoint / distance, aim);
        if (dot <= bestDot)
        {
            continue;
        }

        if (!InSight(physics, eye, point, interactable))
        {
            continue;
        }

        bestDot = dot;
        best = &interactable;
        bestDistance = distance;
    }

    if (best != nullptr)
    {
        m_focus.valid = true;
        m_focus.entity = best->entity;
        m_focus.kind = best->kind;
        m_focus.payload = best->payload;
        m_focus.distance = bestDistance;
        m_focus.prompt = best->name.empty() ? best->verb : best->verb + " " + best->name;
    }
    return m_focus;
}

std::vector<std::string> InteractionSystem::Report(const Scene& scene, const PhysicsWorld& physics, const glm::vec3& eye,
                                                   const glm::vec3& forward, float reach, float maxAngleDegrees) const
{
    std::vector<std::string> lines;
    const glm::vec3 aim = glm::normalize(forward);
    for (const auto& [key, interactable] : m_interactables)
    {
        if (!scene.IsAlive(interactable.entity))
        {
            continue;
        }
        const glm::vec3 point = FocusPoint(scene, interactable);
        const glm::vec3 toPoint = point - eye;
        const float distance = glm::length(toPoint);
        if (distance > reach || distance < 1e-3f)
        {
            continue;
        }
        const float angle = glm::degrees(std::acos(std::clamp(glm::dot(toPoint / distance, aim), -1.0f, 1.0f)));
        const RayHit blocked = InSight(physics, eye, point, interactable) ? RayHit{} : physics.RayCast(eye, toPoint / distance, distance - 0.05f);
        char line[256];
        std::snprintf(line, sizeof(line), "%s %s: %.2f m (range %.1f), %.0f deg off, %s%s", interactable.verb.c_str(), interactable.name.c_str(),
                      distance, interactable.range, angle, interactable.enabled ? "enabled" : "DISABLED",
                      blocked ? ", BLOCKED" : "");
        lines.push_back(line);
        if (const Transform* transform = scene.GetTransform(interactable.entity))
        {
            const glm::vec3 faces = transform->rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            std::snprintf(line, sizeof(line), "    at %.2f %.2f %.2f facing %.2f %.2f %.2f, focus %.2f %.2f %.2f", transform->position.x, transform->position.y,
                          transform->position.z, faces.x, faces.y, faces.z, point.x, point.y, point.z);
            lines.push_back(line);
        }
        if (blocked)
        {
            std::snprintf(line, sizeof(line), "    blocked %.2f m along, at %.2f %.2f %.2f", blocked.distance, blocked.position.x, blocked.position.y, blocked.position.z);
            lines.push_back(line);
        }
    }
    return lines;
}

void InteractionSystem::DebugDraw(class DebugDraw& draw, const Scene& scene) const
{
    for (const auto& [key, interactable] : m_interactables)
    {
        if (!scene.IsAlive(interactable.entity))
        {
            continue;
        }
        const glm::vec3 point = FocusPoint(scene, interactable);
        const bool focused = m_focus.valid && m_focus.entity == interactable.entity;
        const uint32_t color = !interactable.enabled ? Color::kDarkGrey
                               : focused             ? Color::kYellow
                                                     : Color::kCyan;
        draw.Sphere(point, focused ? 0.09f : 0.06f, color, 10);
    }
}

} // namespace pred
