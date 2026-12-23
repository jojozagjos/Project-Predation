#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/SitePlan.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// What was put into the dug part of a cave: its props, its track and its lamps (SitePlan::Cave::worked)
struct CaveWorks
{
    // A frame holding up the roof, to the size of the way there
    struct Set
    {
        glm::vec3 at{0.0f}; // on the floor, midway between its posts
        glm::vec3 way{0.0f, 0.0f, 1.0f};
        float wide = 1.0f; // against the model's own size
        float high = 1.0f;
    };
    struct Lamp
    {
        glm::vec3 at{0.0f};
        float along = 0.0f; // how far in, 0 to 1
        bool drowned = false;
    };
    // A stretch of the track
    struct Stretch
    {
        MeshData rails;
        MeshData sleepers;
        MeshData cable;
    };
    // A mine cart left on the track, or gone over beside it
    struct Cart
    {
        glm::vec3 at{0.0f}; // the top of the rails under its middle, or the floor under one gone over
        glm::vec3 way{0.0f, 0.0f, 1.0f};
        bool loaded = false;
        float over = 0.0f; // which side it lies on: 1, -1, or 0 standing
    };
    static constexpr float kCartHalf = 0.8f; // buffer to buffer
    static constexpr float kCartWide = 0.48f;
    std::vector<Set> sets;
    std::vector<Cart> carts;
    std::vector<Lamp> lamps;
    std::vector<Stretch> stretches;
    // The middle of the way along it, on the floor
    std::vector<glm::vec3> line;

    static CaveWorks Of(const SitePlan::Cave& cave);
};
} // namespace pred
