#pragma once

#include "Game/Interaction/Interactable.h"

#include <glm/vec3.hpp>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
class Scene;
class PhysicsWorld;
class DebugDraw;

// Decides what the player is currently able to use
class InteractionSystem
{
public:
    struct Focus
    {
        bool valid = false;
        Entity entity;
        InteractionKind kind = InteractionKind::Generic;
        std::string prompt; // ready to display, e.g. "Open Door"
        int payload = 0;
        float distance = 0.0f;
    };

    void Register(const Interactable& interactable);
    void Unregister(Entity entity);
    void Clear();

    Interactable* Find(Entity entity);
    const Interactable* Find(Entity entity) const;
    const Interactable* FindByPayload(InteractionKind kind, int payload) const;
    // One of those answering to it that `reached` says yes to, or any of them: an airlock's door has a lever each side
    const Interactable* FindByPayload(InteractionKind kind, int payload, const std::function<bool(const Interactable&)>& reached) const;
    void SetEnabled(Entity entity, bool enabled);
    void SetVerb(Entity entity, std::string verb);

    size_t Count() const { return m_interactables.size(); }

    // `maxAngleDegrees` is the half-angle of the cone the player can select within
    const Focus& UpdateFocus(const Scene& scene, const PhysicsWorld& physics, const glm::vec3& eye,
                             const glm::vec3& forward, float maxAngleDegrees = 28.0f, bool closeUp = false);
    const Focus& CurrentFocus() const { return m_focus; }
    void ClearFocus();

    void DebugDraw(class DebugDraw& draw, const Scene& scene) const;
    // An Interactable's focusOffset is in its entity's own frame
    std::vector<std::string> Report(const Scene& scene, const PhysicsWorld& physics, const glm::vec3& eye, const glm::vec3& forward,
                                    float reach = 4.0f, float maxAngleDegrees = 28.0f) const;

    // Where something is looked at to be offered
    glm::vec3 FocusPoint(const Scene& scene, const Interactable& interactable) const;
    // Whether nothing stands between the eye and it
    bool InSight(const PhysicsWorld& physics, const glm::vec3& eye, const glm::vec3& point, const Interactable& interactable) const;

private:

    std::unordered_map<uint64_t, Interactable> m_interactables; // keyed by Entity::Key()
    Focus m_focus;
};

} // namespace pred
