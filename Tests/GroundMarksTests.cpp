#include "Engine/Render/Primitives.h"
#include "Game/World/GroundMarks.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/packing.hpp>

#include <cmath>
#include <vector>

using namespace pred;

// What is pressed into soft ground

namespace
{
// The map as the card would have it
struct Card
{
    std::vector<uint16_t> texels = std::vector<uint16_t>(static_cast<size_t>(GroundMarks::kSize) * GroundMarks::kSize * 4, 0);
    int given = 0;

    void Settle(GroundMarks& marks, const glm::vec3& eye, double now)
    {
        for (int i = 0; i < 120; ++i)
        {
            marks.Update(eye, now, [this](int x, int y, const uint16_t* from)
                         {
                             ++given;
                             for (int z = 0; z < GroundMarks::kTile; ++z)
                             {
                                 std::copy(from + z * GroundMarks::kTile * 4, from + (z + 1) * GroundMarks::kTile * 4,
                                           &texels[(static_cast<size_t>(y + z) * GroundMarks::kSize + static_cast<size_t>(x)) * 4]);
                             }
                         });
        }
    }
    float At(const glm::vec2& at, bool far) const
    {
        const float texel = far ? GroundMarks::kFar : GroundMarks::kNear;
        const glm::ivec2 where = glm::ivec2(glm::floor(at / texel)) & glm::ivec2(GroundMarks::kSize - 1);
        return glm::unpackHalf1x16(texels[(static_cast<size_t>(where.y) * GroundMarks::kSize + static_cast<size_t>(where.x)) * 4 + (far ? 2 : 0)]);
    }
};

GroundMarks::Mark Boot(const glm::vec2& at, double made = 0.0)
{
    GroundMarks::Mark mark;
    mark.at = at;
    mark.half = {0.055f, 0.152f};
    mark.depth = 0.07f;
    mark.made = made;
    return mark;
}
} // namespace

TEST_CASE("A mark is in the map where it was made, near and far, and nowhere else", "[ground]")
{
    GroundMarks marks;
    Card card;
    const glm::vec2 at{104.3f, 6012.7f};
    marks.Leave(Boot(at));
    card.Settle(marks, {at.x + 1.0f, 2.0f, at.y - 1.5f}, 1.0);
    REQUIRE(marks.Any());
    // Its heel
    CHECK(card.At(at + glm::vec2(0.0f, 0.1f), false) < -0.03f);
    CHECK(card.At(at + glm::vec2(0.0f, 0.09f), true) < -0.02f);
    CHECK(card.At(at + glm::vec2(0.4f, 0.0f), false) == 0.0f);
    CHECK(card.At(at + glm::vec2(1.2f, 1.0f), true) == 0.0f);
    CHECK(std::abs(card.At(at + glm::vec2(0.0f, 0.1f), false) - marks.HeightAt(at + glm::vec2(0.0f, 0.1f), 1.0)) < 0.02f);
}

TEST_CASE("Marks are found again on coming back, and gone once they have filled in", "[ground]")
{
    GroundMarks marks;
    Card card;
    const glm::vec2 at{-40.0f, 12.0f};
    marks.Leave(Boot(at));
    const glm::vec3 beside{at.x, 1.6f, at.y + 0.6f};
    card.Settle(marks, beside, 1.0);
    card.Settle(marks, beside + glm::vec3(300.0f, 0.0f, 0.0f), 2.0);
    CHECK(card.At(at + glm::vec2(0.0f, 0.1f), false) == 0.0f);
    card.Settle(marks, beside, 3.0);
    const float fresh = card.At(at + glm::vec2(0.0f, 0.1f), false);
    CHECK(fresh < -0.03f);
    card.Settle(marks, beside, 480.0);
    const float old = card.At(at + glm::vec2(0.0f, 0.1f), false);
    CHECK(old < 0.0f);
    CHECK(old > fresh * 0.5f);
    card.Settle(marks, beside, 700.0);
    CHECK(card.At(at + glm::vec2(0.0f, 0.1f), false) == 0.0f);
    CHECK_FALSE(marks.Any());
}

TEST_CASE("Every kind of mark goes down inside it, no deeper than it is, and lower round it than that", "[ground]")
{
    for (const GroundMarks::Shape shape : {GroundMarks::Shape::Boot, GroundMarks::Shape::Tyre, GroundMarks::Shape::Paw, GroundMarks::Shape::Pad, GroundMarks::Shape::Drag,
                                           GroundMarks::Shape::Block, GroundMarks::Shape::Crater})
    {
        GroundMarks marks;
        GroundMarks::Mark mark;
        mark.shape = shape;
        mark.at = {3.0f, 4.0f};
        mark.way = {0.6f, 0.8f};
        mark.half = shape == GroundMarks::Shape::Tyre ? glm::vec2(0.03f, 0.3f) : glm::vec2(0.2f, 0.3f);
        mark.depth = 0.08f;
        marks.Leave(mark);
        float lowest = 0.0f;
        float highest = 0.0f;
        float furthest = 0.0f;
        for (int z = -90; z <= 90; ++z)
        {
            for (int x = -90; x <= 90; ++x)
            {
                const glm::vec2 off = glm::vec2(x, z) * 0.01f;
                const float height = marks.HeightAt(mark.at + off, 0.0);
                REQUIRE(std::isfinite(height));
                lowest = std::min(lowest, height);
                highest = std::max(highest, height);
                furthest = std::abs(height) > 0.002f ? std::max(furthest, glm::length(off)) : furthest;
            }
        }
        INFO("shape " << static_cast<int>(shape) << ": " << lowest << " to " << highest << ", " << furthest << " m out");
        CHECK(lowest < -0.045f);
        CHECK(lowest >= -0.0801f);
        CHECK(highest > 0.003f);
        CHECK(highest < 0.09f);
        CHECK(furthest < 0.66f);
    }
}

TEST_CASE("A track laid in lengths runs on without a break", "[ground]")
{
    GroundMarks marks;
    for (int i = 0; i < 20; ++i)
    {
        GroundMarks::Mark mark;
        mark.shape = GroundMarks::Shape::Tyre;
        mark.at = {0.05f + 0.1f * static_cast<float>(i), 0.0f};
        mark.way = {1.0f, 0.0f};
        mark.half = {0.021f, 0.054f};
        mark.phase = 0.05f + 0.1f * static_cast<float>(i);
        mark.depth = 0.03f;
        marks.Leave(mark);
    }
    for (int x = 2; x < 198; ++x)
    {
        CHECK(marks.HeightAt({0.01f * static_cast<float>(x), 0.0f}, 0.0) < -0.008f);
    }
}

TEST_CASE("Standing still, only what has changed is drawn again", "[ground]")
{
    GroundMarks marks;
    Card card;
    for (int i = 0; i < 400; ++i)
    {
        marks.Leave(Boot({0.13f * static_cast<float>(i % 40), 0.4f * static_cast<float>(i / 40)}));
    }
    card.Settle(marks, {2.0f, 1.6f, 2.0f}, 1.0);
    card.given = 0;
    card.Settle(marks, {2.0f, 1.6f, 2.0f}, 1.5);
    CHECK(card.given == 0);
    marks.Leave(Boot({2.1f, 2.1f}));
    card.Settle(marks, {2.0f, 1.6f, 2.0f}, 1.6);
    CHECK(card.given >= 2);
    CHECK(card.given <= 8);
}

TEST_CASE("A sole is pressed as it is underneath, wherever it is turned", "[ground]")
{
    // Three toes and what is over them: an L on the ground, and a block higher up that never reaches it
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> triangles;
    const auto box = [&](const glm::vec3& lo, const glm::vec3& hi)
    {
        const MeshData part = Primitives::Box(hi - lo);
        const uint32_t first = static_cast<uint32_t>(vertices.size());
        for (MeshVertex vertex : part.vertices)
        {
            vertex.position += (lo + hi) * 0.5f;
            vertices.push_back(vertex);
        }
        for (const uint32_t index : part.indices)
        {
            triangles.push_back(first + index);
        }
    };
    box({-0.05f, 0.0f, -0.4f}, {0.05f, 0.2f, 0.1f});
    box({0.05f, 0.0f, 0.0f}, {0.3f, 0.2f, 0.1f});
    box({-0.3f, 0.3f, -0.4f}, {0.3f, 0.6f, 0.4f});
    Transform placed;
    placed.position = {50.0f, 3.0f, -20.0f};
    GroundMarks marks;
    GroundMarks::Mark mark;
    REQUIRE(marks.Under(vertices, triangles, placed, placed.position, 0.6f, 0.08f, mark));
    marks.Leave(mark);
    const auto at = [&](float x, float z) { return marks.HeightAt({50.0f + x, -20.0f + z}, 0.0); };
    CHECK(at(0.0f, -0.3f) < -0.05f);
    CHECK(at(0.0f, 0.05f) < -0.05f);
    CHECK(at(0.25f, 0.05f) < -0.05f);
    // Not mirrored either way, and nothing under the block
    CHECK(at(-0.25f, 0.05f) > -0.005f);
    CHECK(at(0.0f, 0.3f) > -0.005f);
    CHECK(at(0.25f, -0.3f) > -0.005f);
    // Out of reach of the ground, nothing
    CHECK_FALSE(marks.Under(vertices, triangles, placed, placed.position - glm::vec3(0.0f, 1.0f, 0.0f), 0.6f, 0.08f, mark));

    // Laid again a quarter turn round
    GroundMarks others;
    REQUIRE(others.Under(vertices, triangles, placed, placed.position, 0.6f, 0.08f, mark, true));
    const glm::vec2 off = mark.at - glm::vec2(50.0f, -20.0f);
    mark.at = {-off.y, off.x};
    mark.way = {-mark.way.y, mark.way.x};
    others.Leave(mark);
    CHECK(others.HeightAt({0.3f, 0.0f}, 0.0) < -0.05f);
    CHECK(others.HeightAt({-0.05f, 0.25f}, 0.0) < -0.05f);
    CHECK(others.HeightAt({-0.3f, 0.0f}, 0.0) > -0.005f);
}

TEST_CASE("Round a deep sole the ground is level again before its square ends", "[ground]")
{
    // A big foot of three toes, as deep as any goes
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> triangles;
    for (const glm::vec3& toe : {glm::vec3(-0.35f, 0.0f, 0.0f), glm::vec3(0.35f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -0.4f)})
    {
        const MeshData part = Primitives::Box({0.18f, 0.5f, 0.3f});
        const uint32_t first = static_cast<uint32_t>(vertices.size());
        for (MeshVertex vertex : part.vertices)
        {
            vertex.position += toe + glm::vec3(0.0f, 0.25f, 0.0f);
            vertices.push_back(vertex);
        }
        for (const uint32_t index : part.indices)
        {
            triangles.push_back(first + index);
        }
    }
    GroundMarks marks;
    GroundMarks::Mark mark;
    REQUIRE(marks.Under(vertices, triangles, Transform{}, glm::vec3(0.0f), 1.5f, GroundMarks::kDeepest, mark));
    marks.Leave(mark);
    CHECK(marks.HeightAt({0.0f, -0.4f}, 0.0) < -0.25f);
    float highest = 0.0f;
    float steepest = 0.0f;
    for (float x = -1.6f; x < 1.6f; x += 0.01f)
    {
        for (float z = -1.6f; z < 1.6f; z += 0.05f)
        {
            const float here = marks.HeightAt({x, z}, 0.0);
            highest = std::max(highest, here);
            const float from = std::max(std::abs(x - mark.at.x), std::abs(z - mark.at.y));
            if (from > mark.half.x * 0.97f)
            {
                CHECK(std::abs(here) < 0.004f);
            }
            // The print's own edge aside
            const float next = marks.HeightAt({x + 0.01f, z}, 0.0);
            if (here >= 0.0f && next >= 0.0f)
            {
                steepest = std::max(steepest, std::abs(next - here));
            }
        }
    }
    CHECK(highest > 0.02f);
    CHECK(highest < GroundMarks::kDeepest * 0.5f);
    CHECK(steepest < 0.09f);
}

TEST_CASE("What is pressed out of a mark is heaped up round it, as much as the ground moves", "[ground]")
{
    const auto measure = [](GroundMarks::Shape shape, float moves, double& down, double& up)
    {
        GroundMarks marks;
        GroundMarks::Mark mark;
        mark.shape = shape;
        mark.half = {0.12f, 0.2f};
        mark.depth = 0.05f;
        mark.moves = moves;
        marks.Leave(mark);
        down = up = 0.0;
        for (int z = -120; z <= 120; ++z)
        {
            for (int x = -120; x <= 120; ++x)
            {
                const double height = marks.HeightAt(glm::vec2(x, z) * 0.005f, 0.0);
                (height < 0.0 ? down : up) += std::abs(height);
            }
        }
    };
    for (const GroundMarks::Shape shape : {GroundMarks::Shape::Boot, GroundMarks::Shape::Pad, GroundMarks::Shape::Block, GroundMarks::Shape::Drag})
    {
        double snowDown = 0.0;
        double snowUp = 0.0;
        double sandDown = 0.0;
        double sandUp = 0.0;
        measure(shape, 0.16f, snowDown, snowUp);
        measure(shape, 0.65f, sandDown, sandUp);
        INFO("shape " << static_cast<int>(shape) << ": snow " << snowUp / snowDown << ", sand " << sandUp / sandDown);
        CHECK(snowUp / snowDown > 0.06);
        CHECK(snowUp / snowDown < 0.4);
        CHECK(sandUp / sandDown > 0.35);
        CHECK(sandUp / sandDown < 1.3);
        CHECK(sandUp > snowUp * 2.0);
    }
}
