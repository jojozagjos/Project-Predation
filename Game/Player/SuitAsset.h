#pragma once

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Game/Creature/CreatureSkin.h"

#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{
class TextureLibrary;

// The crew's work suit as modelled
struct SuitPartAsset
{
    enum class Finish : uint8_t
    {
        Plain,
        Lit,   // the lamp's lens
        Glass, // the visor: dark and glossy
    };

    std::string name;
    // Which of the suit's maps it is drawn with: gear, cloth, extra, clothes, gloves, work gloves
    int atlas = 0;
    // Worn aboard, with the suit off
    bool WorkClothes() const { return atlas == 3 || atlas == 5; }
    Finish finish = Finish::Plain;
    int bone = -1;
    std::string upgrade;
    int tierMin = 0;
    int tierMax = 99;
    // A patch the game prints on
    std::string print;
    float printAspect = 1.0f;
    MeshData mesh;
    std::vector<uint8_t> roles;      // per vertex
    std::vector<uint8_t> roughness;  // per vertex, 0 to 255
    std::vector<SkinWeights> weights;
};

// A joint of a finger, bent from how it was modelled
struct SuitJoint
{
    int bone = -1;
    int parent = -1;
    int hand = 0;  // 0 left, 1 right
    int digit = 0; // 0 the thumb, 1 the index finger, to 4
    int link = 0;  // 0 the knuckle, to 2
    glm::vec3 at{0.0f};
    glm::vec3 axis{1.0f, 0.0f, 0.0f};
    glm::vec3 fanAxis{0.0f, 0.0f, 1.0f};
    // Degrees, hanging open and closed right up, and how far the finger is fanned out
    float open = 0.0f;
    float closed = 0.0f;
    float fan = 0.0f;

    // How it moves its bone, `close` of the way closed
    glm::mat4 Turned(float close) const;
};

struct SuitAsset
{
    std::vector<std::string> bones;
    // Each after its parent
    std::vector<SuitJoint> joints;
    std::vector<std::string> roles;
    float armDegrees = 45.0f; // the A-pose
    float legDegrees = 5.0f;  // and each leg
    std::vector<SuitPartAsset> parts;

    bool Load(const std::string& path);
};

struct SuitLook
{
    glm::vec3 cloth{0.25f, 0.26f, 0.27f};   // the suit's fabric
    glm::vec3 panel{0.06f, 0.065f, 0.07f};  // its dark side and inner panels
    glm::vec3 accent{0.62f, 0.24f, 0.03f};  // the accent lines and plates, the tanks
    glm::vec3 plate{0.2f, 0.22f, 0.25f};    // the hard plates and the helmet
    glm::vec3 plateDark{0.07f, 0.075f, 0.08f};
    glm::vec3 visor{0.03f, 0.022f, 0.008f};
    // What is worked into the cloth
    int pattern = 0;
    // Only to see it by, while a colour is being picked
    bool trying = false;

    static SuitLook Issued(); // SuitChoice's, as it comes
    // Short text that tells one look from another
    std::string Key() const;
};

// The suit asset, read once
const SuitAsset* SharedSuitAsset();

// A part's mesh in a look
MeshData SuitMesh(const SuitAsset& suit, const SuitPartAsset& part, const SuitLook& look);

// A part's material
Material SuitMaterial(const SuitPartAsset& part, const SuitLook& look, TextureLibrary& textures);
// The cloth's colours are a texture of their own for each look
void WearSuitLook(const SuitLook& look);
// Whether it was the last
bool ShedSuitLook(const SuitLook& look, TextureLibrary& textures);

TextureHandle SuitPrint(const std::string& print, const std::string& text, float aspect, TextureLibrary& textures);

} // namespace pred
