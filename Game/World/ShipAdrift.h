#pragma once

#include "Game/World/ShipMap.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// What a site is laid out by, one of the ships that fly left drifting with her doors open. In her own frame, her bow along -z
struct AdriftPlan
{
    struct Room
    {
        std::string name;
        glm::vec3 low{0.0f};
        glm::vec3 high{0.0f};
        // The bay and the way in, open to space
        bool open = false;
    };
    int kind = 0; // in kShipKinds
    uint32_t seed = 0;
    ShipHullLook look;
    std::vector<Room> rooms;
    // Her hull's corners
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};
    // Where there is room on a deck for a terminal on its stand, and which way it faces
    int deskRoom = -1;
    glm::vec3 desk{0.0f};
    float deskYaw = 0.0f;
    // And on a wall for the breaker box
    int boardRoom = -1;
    glm::vec3 board{0.0f};
    float boardYaw = 0.0f;
    // Clear places on her decks, for what is left lying about
    std::vector<glm::vec3> clear;

    static AdriftPlan Of(int kind, uint32_t seed);
    // Her outside with everything shut, but for what burns and her crew's name for her
    ModelAsset Hull() const;
};

// Her rooms at their own size, to go through
class ShipAdrift
{
public:
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, const AdriftPlan& plan, const glm::vec3& at, uint32_t group, bool dead, int circuit);
    void Clear(Scene& scene, PhysicsWorld& physics);
    const WorldObjects::Placements& Placements() const { return m_placements; }

private:
    std::vector<Entity> m_entities;
    std::vector<BodyHandle> m_bodies;
    std::vector<MeshHandle> m_meshes;
    MeshLibrary* m_library = nullptr;
    VehicleProp m_fittings;
    VehicleProp m_hull;
    VehicleProp m_panes;
    std::vector<VehicleProp> m_ways;
    WorldObjects::Placements m_placements;
};
} // namespace pred
