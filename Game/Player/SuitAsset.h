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
    // 0: the gear's atlas (suit_gear_*), 1
    int atlas = 0;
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
    // The hands' grip, a blend shape
    std::vector<uint8_t> hand;
    // Which digit each corner is on: 0 none, 1 the index finger, 2 the other three, 3 the thumb
    std::vector<uint8_t> digit;
    std::vector<glm::vec3> gripMove;
    std::vector<glm::vec3> gripTurn;
    std::vector<SkinWeights> weights;
};

struct SuitAsset
{
    std::vector<std::string> bones;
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
