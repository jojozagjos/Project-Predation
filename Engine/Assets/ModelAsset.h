#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace pred
{
// An authored model
enum class PartShape : uint8_t
{
    Box,
    Cylinder,
    Sphere,
    Mesh
};

const char* PartShapeName(PartShape shape);
PartShape PartShapeFromString(const std::string& name);

struct ModelPart
{
    std::string name = "part";
    PartShape shape = PartShape::Box;

    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f}; // euler degrees, applied X then Y then Z
    glm::vec3 size{0.1f, 0.1f, 0.1f};

    glm::vec3 color{0.5f, 0.5f, 0.55f};
    float roughness = 0.6f;
    float metallic = 0.0f;
    float emissive = 0.0f;

    bool visible = true;

    // The part this one moves with, by name
    std::string parent;

    // Only for PartShape::Mesh
    MeshData mesh;
    // Stood on and bumped into as it is shaped (VehicleProp), not kept in a file
    bool solidMesh = false;
    std::string sourceFile;
    // Where its own origin stood in the file, on the model
    glm::vec3 origin{0.0f};

    // The base colour image, named relative to the assets root
    std::string texture;
    // Or a surface texture set (Assets/Textures) laid on by where the part stands in the world
    std::string surface;
    float surfaceScale = 0.0f;
    float surfaceKeep = 1.0f;
    bool surfaceOnThing = false; // laid on the model
    float surfaceWear = 0.0f;
    // How much of the snow or sand that falls stays on it (Material::weathering), not kept in a file
    float keepsFall = 1.0f;
    // See-through
    float glass = 0.0f;

    glm::mat4 LocalMatrix() const;
};

// A named point on the model
struct ModelSocket
{
    std::string name;
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f}; // euler degrees
    // The same three numbers as a turn, in the order the editor's fields read
    glm::quat Rotation() const;
};

// How a key reaches the next one
enum class KeyEase : uint8_t
{
    // Holds this key's value until the next one
    Step,
    // Constant speed to the next key
    Linear,
    // Eases out of this key and into the next
    Smooth
};

// What a part is carried by from a key until the next one
enum class PartHolder : uint8_t
{
    Weapon,
    LeftHand,
    RightHand
};

struct AnimationKey
{
    float time = 0.0f; // seconds from the start of the clip
    // Held by the weapon
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f}; // euler degrees
    float visible = 1.0f;
    KeyEase ease = KeyEase::Smooth;
    PartHolder holder = PartHolder::Weapon;
};

// The animation of one part through a clip
struct AnimationTrack
{
    std::string part;
    std::vector<AnimationKey> keys;
};

// The two tracks that move hands
inline constexpr const char* kLeftHandTrack = "hand_left";
inline constexpr const char* kRightHandTrack = "hand_right";

// A track's value at a moment, between the keys either side of it
struct TrackSample
{
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 euler{0.0f};
    float visible = 1.0f;
    PartHolder holder = PartHolder::Weapon;
};
// Holding the ends
TrackSample SampleTrack(const AnimationTrack& track, float time);

// Turns written the way the editor's fields read them
glm::mat4 EulerDegreesMatrix(const glm::vec3& degrees);
glm::vec3 EulerDegreesFromMatrix(const glm::mat4& matrix);

// A named animation
struct AnimationClip
{
    std::string name;
    float duration = 1.0f;
    bool loop = false;
    std::vector<AnimationTrack> tracks;
};

class ModelAsset
{
public:
    std::string name;
    std::string kind;
    std::vector<ModelPart> parts;
    std::vector<ModelSocket> sockets;
    std::vector<AnimationClip> clips;

    bool LoadFromFile(const std::filesystem::path& file);
    bool SaveToFile(const std::filesystem::path& file) const;

    // The mesh of one part, in the part's own frame
    MeshData BuildPartMesh(const ModelPart& part) const;

    const ModelSocket* FindSocket(const std::string& socketName) const;
    const AnimationClip* FindClip(const std::string& clipName) const;
    ModelPart* FindPart(const std::string& partName);
    const ModelPart* FindPart(const std::string& partName) const;

    // Where a part sits at a moment in a clip, as a matrix in the model's frame
    glm::mat4 PartMatrixAt(const ModelPart& part, const AnimationClip* clip, float time,
                           float* visibility = nullptr, const glm::vec3* handRest = nullptr, int depth = 0) const;

    // Where the two hands rest on the weapon, from the sockets
    glm::vec3 HandRest(int side) const;
    // Whether a clip moves a hand, and if so how far from where it rests and how it is turned
    bool HandAt(const AnimationClip* clip, int side, float time, glm::vec3& offset, glm::quat& turn) const;
    // The frame a held part is carried in
    glm::mat4 HandFrameAt(const AnimationClip* clip, int side, float time, const glm::vec3& rest) const;
};

// Where authored models live
std::filesystem::path ModelDirectory();

// Every model under it, by name, whatever folder it is in
std::vector<std::string> ListModels();

// The file a model name refers to, or an empty path when there is none
std::filesystem::path ModelPath(const std::string& name);

// Where a model of a given kind should be written
std::filesystem::path ModelPathFor(const std::string& name, const std::string& folder);

void RescanModels();

} // namespace pred
