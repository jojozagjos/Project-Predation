#include "Game/Player/HeldPose.h"

#include <catch2/catch_test_macros.hpp>

using namespace pred;

TEST_CASE("Something that has hold of a player lifts them if it is tall, and has them on their back if it is low", "[creature][held]")
{
    const glm::vec3 ahead{0.0f, 0.0f, -1.0f};
    float lean = 10.0f;
    for (float mouth = 0.1f; mouth < 2.6f; mouth += 0.1f)
    {
        CAPTURE(mouth);
        const HeldPose pose = HeldPose::By({0.0f, mouth, 0.0f}, ahead, 0.0f);
        // Out of the floor, facing what has it with the head thrown back from it
        CHECK(pose.Hips().y > 0.155f);
        CHECK(glm::dot(pose.Facing(), ahead) < -0.99f);
        CHECK(glm::dot(pose.Eye() - pose.grip, ahead) > 0.0f);
        CHECK(pose.lean <= lean + 1e-4f);
        lean = pose.lean;
    }
    CHECK(HeldPose::By({0.0f, 0.3f, 0.0f}, ahead, 0.0f).lean > glm::radians(70.0f));
    CHECK(HeldPose::By({0.0f, 2.2f, 0.0f}, ahead, 0.0f).Hips().y > 1.7f);
}

TEST_CASE("The eye goes over into a hold and back out of it without a jump", "[creature][held]")
{
    HeldFollow hold;
    const glm::vec3 standing{0.0f, 1.65f, 0.3f};
    const HeldPose pose = HeldPose::By({0.0f, 0.4f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.0f);
    glm::vec3 was = hold.Eye(standing);
    for (int i = 0; i < 180; ++i)
    {
        hold.Update(i < 90 ? std::optional(pose) : std::nullopt, 1.0f / 60.0f);
        const glm::vec3 eye = hold.Eye(standing);
        CHECK(glm::distance(eye, was) < 0.2f);
        was = eye;
        if (i == 89)
        {
            CHECK(glm::distance(eye, pose.Eye()) < 0.01f);
        }
    }
    CHECK(glm::distance(was, standing) < 0.001f);
}
