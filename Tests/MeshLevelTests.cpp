#include "Engine/Render/MeshLevels.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/HullPattern.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <chrono>
#include <thread>

using namespace pred;

TEST_CASE("A round thing has fewer triangles further off and keeps its shape", "[mesh][levels]")
{
    const MeshData ball = Primitives::Ellipsoid(glm::vec3(1.0f), 64, 48);
    const MeshLevels levels = MakeMeshLevels(ball.vertices, ball.indices);
    REQUIRE(levels.count >= 2);
    // Its own come first, and the levels after
    REQUIRE(levels.level[0].first == ball.indices.size());
    CHECK(std::equal(ball.indices.begin(), ball.indices.end(), levels.indices.begin()));
    uint32_t before = static_cast<uint32_t>(ball.indices.size());
    float error = 0.0f;
    for (int i = 0; i < levels.count; ++i)
    {
        const MeshLevel& level = levels.level[static_cast<size_t>(i)];
        INFO("level " << i);
        CHECK(level.count < before);
        CHECK(level.count % 3 == 0);
        CHECK(level.error > error);
        REQUIRE(level.first + level.count <= levels.indices.size());
        // The middle of each of its triangles is as near the ball's own surface as it says
        for (uint32_t t = level.first; t < level.first + level.count; t += 3)
        {
            const glm::vec3 middle = (ball.vertices[levels.indices[t]].position + ball.vertices[levels.indices[t + 1]].position +
                                      ball.vertices[levels.indices[t + 2]].position) /
                                     3.0f;
            REQUIRE(1.0f - glm::length(middle) < level.error * 1.6f + 0.01f);
        }
        before = level.count;
        error = level.error;
    }
}

TEST_CASE("Flat ground keeps what is painted on it further off", "[mesh][levels]")
{
    // A patch of another ground in the middle of it
    constexpr int kSide = 41;
    const auto sheet = [](bool patch)
    {
        MeshData ground;
        for (int z = 0; z < kSide; ++z)
        {
            for (int x = 0; x < kSide; ++x)
            {
                MeshVertex vertex;
                vertex.position = {static_cast<float>(x), 0.0f, static_cast<float>(z)};
                const bool in = patch && x > 12 && x < 26 && z > 12 && z < 26;
                vertex.color = in ? 0xff0000ffu : 0xffffffffu;
                ground.vertices.push_back(vertex);
            }
        }
        for (uint32_t z = 0; z + 1 < kSide; ++z)
        {
            for (uint32_t x = 0; x + 1 < kSide; ++x)
            {
                const uint32_t a = z * kSide + x;
                ground.indices.insert(ground.indices.end(), {a, a + kSide, a + 1, a + 1, a + kSide, a + kSide + 1});
            }
        }
        return ground;
    };
    const MeshData ground = sheet(true);
    const MeshLevels levels = MakeMeshLevels(ground.vertices, ground.indices);
    REQUIRE(levels.count >= 1);
    CHECK(levels.level[0].count < ground.indices.size() / 2);
    // How much of it is the patch, by area
    const auto patched = [&](uint32_t first, uint32_t count)
    {
        float sum = 0.0f;
        for (uint32_t t = first; t < first + count; t += 3)
        {
            const MeshVertex& a = ground.vertices[levels.indices[t]];
            const MeshVertex& b = ground.vertices[levels.indices[t + 1]];
            const MeshVertex& c = ground.vertices[levels.indices[t + 2]];
            const int in = (a.color != 0xffffffffu) + (b.color != 0xffffffffu) + (c.color != 0xffffffffu);
            sum += glm::length(glm::cross(b.position - a.position, c.position - a.position)) * 0.5f * static_cast<float>(in) / 3.0f;
        }
        return sum;
    };
    const float whole = patched(0, static_cast<uint32_t>(ground.indices.size()));
    for (int i = 0; i < levels.count; ++i)
    {
        INFO("level " << i);
        const MeshLevel& level = levels.level[static_cast<size_t>(i)];
        CHECK(std::abs(patched(level.first, level.count) - whole) < whole * 0.15f);
    }
}

TEST_CASE("The levels are made on another thread and told by whose they are", "[mesh][levels]")
{
    const MeshData ball = Primitives::Ellipsoid(glm::vec3(1.0f), 48, 32);
    const MeshData box = Primitives::Box(glm::vec3(1.0f));
    MeshLevelMaker maker;
    maker.Want(7, ball.vertices, ball.indices);
    maker.Want(8, box.vertices, box.indices); // nothing to save
    maker.Want(9, ball.vertices, ball.indices);
    std::vector<uint64_t> told;
    for (int tries = 0; tries < 1000 && told.size() < 2; ++tries)
    {
        MeshLevelMaker::Made made;
        while (maker.Take(made))
        {
            CHECK(made.levels.count > 0);
            told.push_back(made.serial);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::sort(told.begin(), told.end()); // whichever thread was done first
    CHECK(told == std::vector<uint64_t>{7, 9});
}

TEST_CASE("A mesh that is gone is not waited for", "[mesh][levels]")
{
    const MeshData ball = Primitives::Ellipsoid(glm::vec3(1.0f), 160, 120);
    MeshLevelMaker maker;
    constexpr uint64_t kCount = 40;
    for (uint64_t serial = 1; serial <= kCount; ++serial)
    {
        maker.Want(serial, ball.vertices, ball.indices);
    }
    for (uint64_t serial = 1; serial <= kCount; ++serial)
    {
        maker.Drop(serial);
    }
    CHECK(maker.Waiting() == 0);
    maker.Drop(kCount + 5); // never asked for
    CHECK(maker.Waiting() == 0);
}

TEST_CASE("Leaves further off are fewer and bigger, every one of them among the finer level's", "[mesh][levels]")
{
    MeshData crown;
    for (int i = 0; i < 400; ++i)
    {
        const glm::vec3 at{static_cast<float>(i % 20), static_cast<float>(i / 20), 0.0f};
        const auto base = static_cast<uint32_t>(crown.vertices.size());
        for (const glm::vec3& corner : {glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec3(0.5f, -0.5f, 0.0f), glm::vec3(0.5f, 0.5f, 0.0f), glm::vec3(-0.5f, 0.5f, 0.0f)})
        {
            MeshVertex vertex;
            vertex.position = at + corner;
            crown.vertices.push_back(vertex);
        }
        crown.indices.insert(crown.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    const MeshLevels levels = MakeCardLevels(crown.vertices, crown.indices);
    REQUIRE(levels.count == 3);
    CHECK(levels.level[0].count / 6 > 150);
    CHECK(levels.level[0].count / 6 < 250);
    CHECK(levels.level[1].count < levels.level[0].count);
    CHECK(levels.level[2].count < levels.level[1].count);
    CHECK(levels.level[2].count > 0);
    // A thing that is not cards is left alone
    const MeshData ball = Primitives::Ellipsoid(glm::vec3(1.0f), 16, 12);
    CHECK(MakeCardLevels(ball.vertices, ball.indices).count == 0);
}

TEST_CASE("A hull's pattern cuts its paint without losing or doubling any of it", "[mesh][ship]")
{
    const auto area = [](const ModelAsset& model, const char* paint)
    {
        float sum = 0.0f;
        for (const ModelPart& part : model.parts)
        {
            if (paint != nullptr && part.name.find(paint) == std::string::npos)
            {
                continue;
            }
            const MeshData mesh = model.BuildPartMesh(part);
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                const glm::vec3 a = mesh.vertices[mesh.indices[i]].position;
                sum += 0.5f * glm::length(glm::cross(mesh.vertices[mesh.indices[i + 1]].position - a, mesh.vertices[mesh.indices[i + 2]].position - a));
            }
        }
        return sum;
    };
    ModelAsset plain;
    ModelPart body;
    body.name = "body_paint_primary";
    body.size = {6.0f, 4.0f, 20.0f};
    plain.parts.push_back(body);
    for (int pattern = 0; pattern < HullPattern::kCount; ++pattern)
    {
        INFO("pattern " << HullPattern::kNames[static_cast<size_t>(pattern)]);
        ModelAsset laid = plain;
        HullPattern::Lay(laid, pattern);
        CHECK(area(laid, nullptr) == Catch::Approx(area(plain, nullptr)).epsilon(0.001));
        CHECK((area(laid, "paint_primary") < area(plain, nullptr) * 0.99f) == (pattern > 0));
        CHECK(area(laid, "paint_primary") > area(plain, nullptr) * 0.4f);
    }
}
