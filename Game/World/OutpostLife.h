#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/Outpost.h"
#include "Game/World/Suspension.h"
#include "Game/World/Vehicles.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{
struct ShipKind;
struct Sprite;

// What comes and goes at an outpost, and what turns there. All of it by the campaign's clock, so the same for everybody.
class OutpostLife
{
public:
    // Where the ship that uses a pad is
    enum class Stage : uint8_t
    {
        Away,
        Coming,
        Down,
        Leaving
    };
    struct Visit
    {
        Stage stage = Stage::Away;
        float since = 0.0f; // seconds into it
        int ship = 0;       // which of those that use the pad
    };
    static constexpr float kComing = 48.0f;
    static constexpr float kLeaving = 42.0f;
    static Visit At(uint32_t seed, size_t berth, int ships, double clock);
    // Whether any ship that calls is on that pad, or on its way down to it or up from it
    static bool Taken(uint32_t seed, size_t berth, size_t berths, bool abandoned, double clock);

    // A ship there, from the middle of its pad: how high, how far short of it or past it, its nose up, and how hard it burns
    struct Flight
    {
        float high = 0.0f;
        float along = 0.0f;
        float pitch = 0.0f;
        float drive = 0.0f;
        float lift = 0.0f;
        float legs = 1.0f; // how far down
    };
    static Flight FlightOf(const Visit& visit);
    // The same into a station's hangar and out of it, and what that hangar does for it
    static Flight HangarFlightOf(const Visit& visit);
    struct Bay
    {
        float stern = 0.0f; // its gates, 1 open
        float bow = 0.0f;
        float air = 1.0f;
    };
    static Bay BayOf(const Visit& visit);
    Bay BayNow() const;

    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const Outpost::Layout& layout, uint32_t seed, bool abandoned, const glm::vec3& origin,
               const std::function<float(float, float)>& ground, const std::function<bool(float, float)>& dry);
    void Clear(Scene& scene, PhysicsWorld& physics);
    bool Built() const { return m_built; }
    // `eye` is never shut in under one as it comes down
    void Update(Scene& scene, PhysicsWorld& physics, double clock, const glm::vec3& eye, bool hidden);
    void Plumes(const Scene& scene, double seconds, const glm::vec3& smoke, std::vector<Sprite>& sprites) const;

    // The one making the most noise where somebody is: how hard it burns, and where it is
    bool Loudest(const glm::vec3& ear, float& burn, glm::vec3& at) const;
    // Where the jets of one near the ground are blowing at it, and how hard
    struct Blast
    {
        glm::vec3 at{0.0f}; // on the pad
        float force = 0.0f;
    };
    const std::vector<Blast>& Blasts() const { return m_blasts; }
    // Those in the air, each its middle and how far out it reaches
    const std::vector<glm::vec4>& Flying() const { return m_flying; }
    size_t Ships() const { return m_ships.size(); }
    // How far on from `clock` the next one comes in, or leaves, with `before` seconds to go. False with none calling
    bool Skip(bool leaving, double clock, double before, double& shift) const;

private:
    struct Ship
    {
        VehicleProp hull;
        VehicleProp jets;
        VehicleProp legs;
        VehicleProp feet; // and what slides in them, on the ground
        Suspension sprung;
        BodyHandle body;
        glm::vec3 middle{0.0f}; // of it, in its own frame
        glm::vec3 lo{0.0f};
        glm::vec3 hi{0.0f};
        size_t berth = 0;
        bool solid = false;
        float drive = 0.0f;
        float lift = 0.0f;
        glm::vec3 at{0.0f};
        bool shown = false;
    };
    struct Turning
    {
        VehicleProp prop;
        glm::vec3 at{0.0f};
        Outpost::Layout::Spinner what;
    };
    double m_clock = 0.0;
    bool m_built = false;
    uint32_t m_seed = 0;
    bool m_station = false;
    std::vector<Outpost::Layout::Berth> m_berths; // in the world, each turned the way ships come in to it
    std::vector<std::vector<size_t>> m_uses;      // which ships use each
    std::vector<Ship> m_ships;
    std::vector<Turning> m_turning;
    std::vector<Blast> m_blasts;
    std::vector<glm::vec4> m_flying;
};
} // namespace pred
