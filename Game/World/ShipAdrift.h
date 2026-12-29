#pragma once

#include "Game/World/ShipMap.h"

#include <glm/gtc/quaternion.hpp>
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

    // Where she is torn open, having come down: on the inside of a wall, at the deck
    struct Breach
    {
        static constexpr float kHalfWide = 1.6f;
        static constexpr float kHigh = 2.35f;
        int room = -1;
        float side = 1.0f; // the way out, along x
        glm::vec3 at{0.0f};
        float gap = 0.5f; // from there to her skin, no more
    };
    Breach breach;
    // What has become of her since she came down
    enum class Condition : uint8_t
    {
        Recent,
        Old,
        PickedOver
    };
    Condition condition = Condition::Recent;

    // The ways through her deck to what is under her: x and z, low and high
    std::vector<glm::vec4> holes;

    static AdriftPlan Of(int kind, uint32_t seed, bool crashed = false);
    // Pieces of her skin, each so far across and lying with its outside up about its own middle
    std::vector<MeshData> Torn(const std::vector<float>& across, uint32_t from) const;
    // Her outside with everything shut, but for what burns and her crew's name for her
    ModelAsset Hull() const;
};

// Pieces of any plating, coloured by its corners, as AdriftPlan::Torn
std::vector<MeshData> TornOff(const MeshData& skin, const std::vector<float>& across, uint32_t from);

// Her rooms at their own size, to go through
class ShipAdrift
{
public:
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, const AdriftPlan& plan, const glm::vec3& at, const glm::quat& turn, uint32_t group, bool dead, int circuit,
               const std::vector<glm::vec4>& burnt = {});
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
