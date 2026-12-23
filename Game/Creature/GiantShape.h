#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace pred
{

// What a walking giant's body is, under its skin. Each from its seed
class GiantTrunk
{
public:
    enum class Kind : uint8_t
    {
        Hull,   // one great lump of it
        Torso,  // a chest and hips with next to nothing between
        Husk,   // ribs standing open with what is in them showing
        Sacs,   // swollen, in bags
        Column, // on end
        Long,   // many legs down both sides
        Count
    };

    GiantTrunk(uint32_t seed, float height);

    Kind What() const { return m_kind; }
    static const char* Name(Kind kind);
    const glm::vec3& Radii() const { return m_radii; }
    // How finely it has to be cut
    float Cell() const { return m_cell; }

    float Distance(const glm::vec3& p) const;
    // Well inside it, at that far along
    glm::vec3 Core(float z) const;
    // `wish`, or as near it as is inside
    glm::vec3 Within(const glm::vec3& wish) const;
    // How much a point of its skin is raw, wet flesh
    float Raw(const glm::vec3& p) const;
    // Where its neck comes out of it
    glm::vec3 NeckRoot() const;

private:
    float Torso(const glm::vec3& p) const;
    float Husk(const glm::vec3& p) const;
    float Organs(const glm::vec3& p) const;
    float Sacs(const glm::vec3& p) const;
    float Column(const glm::vec3& p) const;
    float Long(const glm::vec3& p) const;

    struct Bag
    {
        glm::vec3 at;
        glm::vec3 radii;
    };
    Kind m_kind = Kind::Hull;
    uint32_t m_seed = 0;
    float m_height = 0.0f;
    glm::vec3 m_radii{1.0f};
    float m_cell = 0.2f;
    float m_bend = 0.0f;
    float m_pinch = 0.3f;
    int m_ribs = 6;
    std::vector<Bag> m_bags;
};

// A withered arm folded up against it: shoulder, elbow, wrist, and the fingers after
struct GiantArm
{
    GiantArm(const glm::vec3& shoulder, const glm::vec3& inside, float side, float length, float thick, uint32_t seed);

    glm::vec3 inside{0.0f};
    glm::vec3 shoulder{0.0f};
    glm::vec3 elbow{0.0f};
    glm::vec3 wrist{0.0f};
    struct Finger
    {
        glm::vec3 knuckle;
        glm::vec3 joint;
        glm::vec3 tip;
    };
    std::vector<Finger> fingers;
    float thick = 0.1f;
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};

    float Distance(const glm::vec3& p) const;
};

} // namespace pred
