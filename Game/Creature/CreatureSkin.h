#pragma once

#include "Engine/Core/Math.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Game/Creature/CreatureAnatomy.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace pred
{
enum class BoneKind : uint8_t
{
    Pelvis,
    Spine,
    Chest,
    Neck,
    Head,
    Jaw,
    Upper, // hip to knee, or shoulder to elbow
    Lower, // knee to ankle, or elbow to wrist
    End,   // the foot or the hand
    Tail
};

const char* BoneKindName(BoneKind kind);

struct SkinBone
{
    BoneKind kind = BoneKind::Spine;
    int parent = -1;
    int limb = -1;
    glm::vec3 head{0.0f};
    glm::vec3 tail{0.0f};   // and where it ends
    float radius = 0.05f;
    glm::mat4 rest{1.0f};   // its frame at rest
    glm::mat4 restInverse{1.0f};
};

// Up to four bones a vertex follows, and how much of each
struct SkinWeights
{
    std::array<uint8_t, 4> bone{};
    std::array<float, 4> weight{};
};

// A creature's body as one mesh on a skeleton
struct CreatureSkin
{
    std::vector<SkinBone> bones;
    MeshData mesh;                    // at rest, painted per vertex
    std::vector<SkinWeights> weights; // one per vertex of `mesh`
    // Where the pinpricks of light in its eye sockets sit at rest
    std::vector<glm::vec3> glints;
    // Which way each looks out (at rest), and how big its eye is across
    std::vector<glm::vec3> glintFacing;
    std::vector<float> glintSizes;
    // The line its lids shut along
    std::vector<glm::vec3> glintAcross;
    float glintRadius = 0.004f;
    // How far open the jaw was sculpted, in radians
    float restGape = 0.07f;
    // The least its mouth can shut before a tooth would be in the other jaw, in radians
    float leastGape = 0.0f;

    int pelvis = -1;
    int chest = -1;
    int head = -1;
    int jaw = -1;
    std::vector<int> spine; // pelvis to chest, in order
    std::vector<int> neck;  // shoulders to skull, in order
    std::vector<int> tail;  // root to tip
    struct Limb
    {
        int upper = -1;
        int lower = -1;
        int end = -1;
        bool arm = false;
        // Which way the limb bends at rest, square to its plane
        glm::vec3 bend{1.0f, 0.0f, 0.0f};
    };
    std::vector<Limb> limbs; // in the same order as the rest pose's legs

    // How finely it was sampled, in metres
    float cell = 0.015f;

    static CreatureSkin Build(const CreatureAnatomy& anatomy);
};

// What of a skinned mesh follows a bone, cut across its longest way into so many pieces, each to be made a solid for rounds to find
std::vector<std::vector<glm::vec3>> HitPieces(const MeshData& mesh, const std::vector<SkinWeights>& weights, int bone, int pieces);

// A bone's frame
glm::mat4 BoneFrame(const glm::vec3& head, const glm::vec3& tail, const glm::vec3& up);

// Some of a mesh at rest bent by the skeleton as posed, from `first` on, less `origin`; `box` grown to hold it
void SkinRange(const MeshData& mesh, const std::vector<SkinWeights>& weights, const std::vector<glm::mat4>& skinning, const glm::vec3& origin,
               size_t first, size_t count, MeshVertex* out, AABB& box);
// All of it, into out
void SkinMesh(const MeshData& mesh, const std::vector<SkinWeights>& weights, const std::vector<glm::mat4>& skinning,
              std::vector<MeshVertex>& out, AABB& bounds);

// Which way a leg's knee (or an arm's elbow) goes
glm::vec3 LimbPole(const CreatureAnatomy& anatomy, const CreatureAnatomy::Leg& leg);

// The skin bent by a pose
void SkinVertices(const CreatureSkin& skin, const std::vector<glm::mat4>& skinning, std::vector<MeshVertex>& out,
                  AABB& bounds);

// How much of a creature's markings lie at a point on it (0 none, 1 all), by its pattern
float SkinMarkingAt(const CreatureAnatomy& anatomy, const glm::vec3& p, const glm::vec3& n, float unit);
// A colour and how wet it is, as a vertex carries them
uint32_t SkinColour(const glm::vec3& colour, float wet);
// An eyelid's colour `back` from its edge (0 to 1) and `round` the eye
uint32_t LidColour(const CreatureAnatomy& anatomy, float back, float round);
// What its skin is made of, laid on it: `metres` across one repeat of it
Material SkinMaterial(const CreatureAnatomy& anatomy, float metres, const char* hide = nullptr);

} // namespace pred
