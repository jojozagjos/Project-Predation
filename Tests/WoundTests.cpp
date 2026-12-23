#include "Game/World/Wound.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>

using namespace pred;

namespace
{

// An arm's worth of cloth, lying along x
MeshData Sleeve(float radius)
{
    MeshData mesh;
    constexpr int kAlong = 20;
    constexpr int kAround = 16;
    for (int j = 0; j <= kAlong; ++j)
    {
        for (int k = 0; k <= kAround; ++k)
        {
            const float angle = static_cast<float>(k) / kAround * glm::two_pi<float>();
            MeshVertex vertex;
            vertex.normal = {0.0f, std::cos(angle), std::sin(angle)};
            vertex.position = glm::vec3(static_cast<float>(j) / kAlong * 0.6f - 0.3f, 0.0f, 0.0f) + vertex.normal * radius;
            mesh.vertices.push_back(vertex);
        }
    }
    for (int j = 0; j < kAlong; ++j)
    {
        for (int k = 0; k < kAround; ++k)
        {
            const uint32_t a = static_cast<uint32_t>(j * (kAround + 1) + k);
            const uint32_t b = a + 1;
            const uint32_t c = a + kAround + 1;
            const uint32_t d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
        }
    }
    return mesh;
}

} // namespace

TEST_CASE("A bite opens the cloth where it was, and the flesh in it is under the skin and not through the far side", "[corpse][wound]")
{
    for (uint32_t seed = 1; seed < 12; ++seed)
    {
        INFO("seed " << seed);
        MeshData sleeve = Sleeve(0.06f);
        Bite bite;
        bite.at = {0.02f, 0.06f, 0.0f};
        bite.seed = seed;
        const MeshData flesh = TakeBite(sleeve, bite);
        REQUIRE(flesh.indices.size() > 100);

        float deepest = 1.0f;
        for (const MeshVertex& vertex : flesh.vertices)
        {
            CHECK(glm::distance(vertex.position, bite.at) < bite.radius * 1.4f);
            CHECK(glm::length(glm::vec2(vertex.position.y, vertex.position.z)) < 0.0605f);
            deepest = std::min(deepest, vertex.position.y);
        }
        CHECK(deepest < 0.045f);
        CHECK(deepest > -0.03f);

        // Nothing of the cloth left over the middle of it, and the back of the arm whole
        bool back = false;
        for (size_t i = 0; i + 2 < sleeve.indices.size(); i += 3)
        {
            const glm::vec3 middle = (sleeve.vertices[sleeve.indices[i]].position + sleeve.vertices[sleeve.indices[i + 1]].position +
                                      sleeve.vertices[sleeve.indices[i + 2]].position) /
                                     3.0f;
            CHECK(glm::distance(middle, bite.at) > bite.radius * 0.5f);
            back = back || (middle.y < -0.05f && std::abs(middle.x - bite.at.x) < 0.03f);
        }
        CHECK(back);
    }
}

TEST_CASE("Bites in the same place go on opening it, and one in the air does nothing", "[corpse][wound]")
{
    MeshData sleeve = Sleeve(0.08f);
    const size_t whole = sleeve.indices.size();
    Bite bite;
    bite.at = {0.0f, 0.5f, 0.0f};
    CHECK(TakeBite(sleeve, bite).indices.empty());
    CHECK(sleeve.indices.size() == whole);

    for (int k = 0; k < 6; ++k)
    {
        const NearestCorner next = FindCorner(sleeve, {0.0f, 0.1f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.0f);
        bite.at = next.at;
        bite.seed = static_cast<uint32_t>(k) + 1u;
        CHECK_FALSE(TakeBite(sleeve, bite).indices.empty());
    }
    CHECK(sleeve.vertices.size() < 60000);
}
