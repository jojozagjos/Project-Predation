#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/SitePlan.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <vector>

namespace pred
{
struct SiteSystems
{
    // Somewhere in a building
    struct Spot
    {
        int building = -1;
        int floor = 0;
        int room = -1;
        glm::vec2 at{0.0f};
        float yaw = 0.0f;
    };
    // A bench a terminal can stand on (FacilityLayout::Fitting::Terminal)
    struct Terminal
    {
        Spot spot;
        size_t fitting = 0;
        bool open = false;
        FacilityLayout::Purpose purpose = FacilityLayout::Purpose::None;
    };
    // A building's power
    struct Power
    {
        int building = -1;
        std::vector<int> circuits;
        bool breaker = false;
        Spot panel;
    };
    // A door kept locked
    struct Lock
    {
        int building = -1;
        size_t door = 0;
        int room = -1;
    };
    // A way in: which of its building's ways out, whether it is a vehicle bay's
    struct Way
    {
        int building = -1;
        size_t exit = 0;
        bool bay = false;
        bool airlock = false;
    };
    // A room: where it is, what it is for, and whether it is kept clean or two storeys high
    struct Room
    {
        Spot spot;
        FacilityLayout::Purpose purpose = FacilityLayout::Purpose::None;
        bool clean = false;
        bool tall = false;
    };

    std::vector<Terminal> terminals;
    // Its server racks (FacilityLayout::Fitting::Rack), as its terminals' benches
    std::vector<Terminal> racks;
    std::vector<Power> power;
    std::vector<Lock> locks;
    std::vector<Spot> keycards;
    std::vector<Way> ways;
    std::vector<Spot> supplies;
    std::vector<Spot> lockers;
    std::vector<Spot> ammo;
    std::vector<Room> rooms;
    // A cave down from a mine's workings (SitePlan::Cave)
    struct Cave
    {
        int building = -1;
        std::vector<glm::vec3> chambers;
        bool flooded = false;
    };
    std::vector<Cave> caves;

    static SiteSystems Survey(const SitePlan& site);

    // The terminals a mission may put its business on
    std::vector<const Terminal*> OpenTerminals() const;
    // A building's power
    const Power* PowerOf(int building) const;
    // The rooms for something, all buildings
    std::vector<const Room*> RoomsFor(FacilityLayout::Purpose purpose) const;
};

} // namespace pred
