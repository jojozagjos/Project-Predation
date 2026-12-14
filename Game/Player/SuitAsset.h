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

// The crew's work suit as modelled (Scripts/Blender/Suit: suit.blend, built by its scripts) and exported for the game
// (Assets/Models/Suit/suit.psuit): every part of it -- the cloth, the plates, the helmet and its fittings, the gloves and boots, and
// the parts the suit's upgrades add -- in the A-pose it was modelled in (arms 45 degrees out, legs 5 apart), merged into a few dozen
// meshes.
//
// A mesh rides one bone (rigid: the plates on the chest, a boot, the helmet) or bends with several (skinned: the cloth, the harness,
// the neck seal). Each corner says what it is made of (its role: the cloth, a hard plate, rubber...), which the suit's look colours,
// and how rough that is; the light and dark of the material's grain and its ambient occlusion are baked into a detail atlas, its
// grain and shape into a normal atlas -- one pair for the gear, one for the cloth.
struct SuitPartAsset
{
    enum class Finish : uint8_t
    {
        Plain,
        Lit,   // the lamp's lens: it glows
        Glass, // the visor: dark and glossy
    };

    std::string name;
    // 0: the gear's atlas (suit_gear_*), 1: the cloth's (suit_cloth_*), 2: the suit locker's other parts' (suit_extra_*), 3: the work
    // clothes worn without the suit (suit_clothes_*).
    int atlas = 0;
    Finish finish = Finish::Plain;
    int bone = -1;       // the bone it rides (index into SuitAsset::bones); -1: skinned
    // The upgrade whose tiers show it, or the part of the suit (SuitChoice) it is one kind of (empty: always).
    std::string upgrade;
    int tierMin = 0;
    int tierMax = 99;
    // A patch the game prints on: "logo" (the company's mark), "name" (the wearer's), "number" (their crew number); empty: none.
    // Its uv then covers the print, as one looks at it, and printAspect is how wide it is for its height.
    std::string print;
    float printAspect = 1.0f;
    MeshData mesh;                   // as modelled (the bind pose), in the game's axes; its colour unset (SuitMesh sets it)
    std::vector<uint8_t> roles;      // per vertex: what it is made of (index into SuitAsset::roles)
    std::vector<uint8_t> roughness;  // per vertex, 0 to 255
    // The hands' grip, a blend shape (only in a part with a glove in it): per vertex, which hand closes it (0 none, 1 left, 2 right), and
    // how far it moves and its normal turns with that hand closed round a handle.
    std::vector<uint8_t> hand;
    std::vector<glm::vec3> gripMove;
    std::vector<glm::vec3> gripTurn;
    std::vector<SkinWeights> weights; // per vertex, bone indices into SuitAsset::bones (skinned parts)
};

struct SuitAsset
{
    std::vector<std::string> bones;
    std::vector<std::string> roles;
    float armDegrees = 45.0f; // the A-pose: each upper arm turned out from hanging by this much
    float legDegrees = 5.0f;  // and each leg
    std::vector<SuitPartAsset> parts;

    bool Load(const std::string& path);
};

// The suit's colours (Phase 9: the company's issue until the suit locker changes them -- SuitChoice), by what each part is made of.
struct SuitLook
{
    glm::vec3 cloth{0.25f, 0.26f, 0.27f};   // the suit's fabric
    glm::vec3 panel{0.06f, 0.065f, 0.07f};  // its dark side and inner panels
    glm::vec3 accent{0.62f, 0.24f, 0.03f};  // the accent lines and plates, the tanks
    glm::vec3 plate{0.2f, 0.22f, 0.25f};    // the hard plates and the helmet
    glm::vec3 plateDark{0.07f, 0.075f, 0.08f};
    glm::vec3 visor{0.03f, 0.022f, 0.008f};
    // What is worked into the cloth: 0 plain, 1 two-tone (the sleeves and the lower legs in the plates' colour), 2 stripes round the arms
    // and the thighs, 3 hazard banding there.
    int pattern = 0;
    // Only to see it by, while a colour is being picked: its cloth worked out at a quarter the size, in a moment.
    bool trying = false;

    static SuitLook Issued(); // (SuitChoice's, as it comes)
    // Short text that tells one look from another: for naming what is made for it.
    std::string Key() const;
};

// The suit asset, read once (null when it cannot be: the body falls back to plain pieces).
const SuitAsset* SharedSuitAsset();

// A part's mesh in a look: each corner coloured by what it is made of, its alpha how rough that is.
MeshData SuitMesh(const SuitAsset& suit, const SuitPartAsset& part, const SuitLook& look);

// A part's material: its atlas's detail and normal maps (the cloth's detail in its colours' panels), lit or glass as it is finished.
// A printed patch takes its print instead (SuitPrint), set by whoever knows what is printed.
Material SuitMaterial(const SuitPartAsset& part, const SuitLook& look, TextureLibrary& textures);
// The cloth's colours are a texture of their own for each look: kept while a body wears it, given back when the last one changes out
// of it. (Told by each body as it is dressed and undressed.)
void WearSuitLook(const SuitLook& look);
// Whether it was the last: what else was made for the look is nobody's now either.
bool ShedSuitLook(const SuitLook& look, TextureLibrary& textures);

// What a patch is printed with: the company's mark (print "logo"), or `text` (a name, a number), as stitched on a patch that wide for
// its height. Made once for each.
TextureHandle SuitPrint(const std::string& print, const std::string& text, float aspect, TextureLibrary& textures);

} // namespace pred
