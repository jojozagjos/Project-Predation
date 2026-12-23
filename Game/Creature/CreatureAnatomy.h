#pragma once

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// How a creature is built
enum class BodyPlan : uint8_t
{
    Quadruped, // four legs under a horizontal body
    Hexapod,
    Biped,
    Crawler,   // a gaunt, human-like thing on all fours
    Count
};

const char* BodyPlanName(BodyPlan plan);

// Within a plan, how the body is built
enum class BodyBuild : uint8_t
{
    Ordinary,
    Gaunt,
    Heavy,   // deep-chested and thick-limbed, low and broad
    Stilted,
    Low,
    Hunched,
    Long,
    Hulking,   // all shoulder, small behind
    Waisted,   // two bodies and a stalk between, as an ant is
    Shelled,   // under a carapace
    Sprawling, // low, its elbows out to the sides
    Count
};

// Its head
enum class HeadShape : uint8_t
{
    Ordinary,
    Skull,  // gaunt, long behind, its teeth bare
    Snout,  // a long narrow muzzle full of teeth
    Pitted,
    Beak,   // hooked horn over both jaws
    Maw,    // mostly mouth
    Count
};

// What is wrong with some of them, whatever their build
enum class Deformity : uint8_t
{
    None,
    OpenRibs, // the ribs parted and what is inside them showing
    ManyArms, // rows of thin arms down the body
    Swollen,
    LongNeck,
    Count
};

const char* DeformityName(Deformity deformity);

const char* BodyBuildName(BodyBuild build);
const char* HeadShapeName(HeadShape shape);

// Markings on the skin (CreatureSkin paints them)
enum class SkinPattern : uint8_t
{
    Mottled,
    Spotted,
    Striped,
    Banded,
    Rosettes,
    Saddle,
    Veined,
    Count
};

const char* SkinPatternName(SkinPattern pattern);

// How its tail ends
enum class TailEnd : uint8_t
{
    Plain,
    Club,
    Fan,
    Spikes,
    Count
};

const char* TailEndName(TailEnd end);

// The colours a creature's kind comes in
enum class ColourFamily : uint8_t
{
    Ember,      // charcoal, its seams glowing orange
    Blood,      // deep crimson, black stripes
    Ochre,      // tawny, dark rosettes, a cream belly
    Abyss,
    BoneRust,   // bone white, banded in rust
    Moss,       // olive and dark moss
    Toxic,      // sickly yellow-green, black spots
    Violet,     // dusky violet, magenta
    Ice,        // blue-white, a steel saddle
    Sand,       // sand, umber stripes
    Iridescent, // black-green with a teal sheen
    Flesh,      // raw red-pink, dark veins
    Amber,      // amber chitin, glossy
    Jungle,     // near-black green, orange markings
    Slate,      // blue-grey, pale stripes
    Obsidian,   // glossy black, red seams
    Count
};

const char* ColourFamilyName(ColourFamily family);

// How big a creature is beside the usual run, for one living somewhere
enum class CreatureSize : uint8_t
{
    Any,
    Tiny,
    Small,
    Usual,
    Big,
    Count
};

// A creature chosen by the place it lives in (SiteFauna) carries what was chosen in its seed
namespace CreatureSeed
{
inline constexpr uint32_t kChosen = 0x80000000u;
// The lowest three of its own bits
inline constexpr uint32_t kVariantBits = 0x7u << 11;
uint32_t Variant(uint32_t seed);
// BodyPlan::Count for any kind of body
uint32_t Chosen(uint32_t random, ColourFamily family, CreatureSize size, BodyPlan plan);
bool IsChosen(uint32_t seed);
ColourFamily Family(uint32_t seed); // ColourFamily::Count unless chosen
CreatureSize Size(uint32_t seed);
BodyPlan Plan(uint32_t seed); // BodyPlan::Count unless chosen with one
} // namespace CreatureSeed

// One pair of legs, left and right alike
struct LegPair
{
    // Where along the body the hips are, from 0 at the shoulders to 1 at the rump
    float along = 0.0f;
    // How far out from the middle of the body each hip is, and each foot rests
    float hipSpread = 0.2f;
    float footSpread = 0.25f;
    // Hip to knee, knee to ankle, ankle to toe, in metres
    float upper = 0.4f;
    float lower = 0.45f;
    float foot = 0.12f;
    float thickness = 0.07f;
    bool backwardKnee = false;
    // How far ahead of the hip the foot rests
    float footForward = 0.0f;
    // Arms rather than legs
    bool arm = false;
    // Carried folded in front and never walked on, and ending in a scythe rather than a hand
    bool held = false;
    bool blade = false;
};

struct CreatureAnatomy
{
    uint32_t seed = 0;
    BodyPlan plan = BodyPlan::Quadruped;

    // The body, from the shoulders back to the rump
    float length = 1.4f;
    float width = 0.5f;
    float depth = 0.45f;
    // How high the underside of the body is off the ground
    float hipHeight = 0.7f;
    // How much higher the shoulders sit than the hips
    float hunch = 0.1f;
    // How far it stands up on its back legs, as a person does, when it is not running
    float uprightLean = 0.0f;
    // How many segments the body is drawn in, and how much it narrows towards the rump (0 to 0.5)
    int segments = 4;
    float taper = 0.2f;

    float neckLength = 0.3f;
    float neckThickness = 0.14f;
    float headLength = 0.45f;
    float headWidth = 0.3f;
    float headDepth = 0.26f;
    float jawLength = 0.35f;

    // Eyes: how many, how big, and the colour they glow
    int eyes = 2;
    float eyeSize = 0.035f;
    glm::vec3 eyeGlow{2.4f, 0.5f, 0.35f};
    // Frills either side of the head that catch sound, 0 for none to 1 for large
    float frills = 0.0f;

    float tailLength = 0.8f;
    int tailSegments = 4;
    float tailThickness = 0.08f;

    // Armour plates along the back, and spines along the ridge
    int plates = 0;
    int spines = 0;
    float spineLength = 0.15f;

    std::vector<LegPair> legs;

    glm::vec3 skin{0.40f, 0.42f, 0.38f};
    glm::vec3 underside{0.26f, 0.27f, 0.25f};
    float roughness = 0.72f;
    // Its colours' family, its markings' colour, how big they are and how plain
    ColourFamily family = ColourFamily::Slate;
    glm::vec3 markings{0.1f};
    float patternScale = 1.0f;
    float patternContrast = 0.75f;
    glm::vec3 accent{0.4f, 0.15f, 0.15f};
    // What glows, and how many lights in a row
    glm::vec3 glow{0.0f};
    int photophores = 0;
    // What changes its outline
    int horns = 0;
    float hornLength = 0.0f;
    float crest = 0.0f;
    // More of its outline, each its own (CreatureSkin)
    TailEnd tailEnd = TailEnd::Plain;
    int tusks = 0;
    float tuskLength = 0.0f;
    int quills = 0;
    float quillLength = 0.0f;
    bool spurs = false;
    int fins = 0;
    float finHeight = 0.0f;
    float belly = 0.0f;

    // The face and the details that make each one itself
    float snout = 1.0f;       // how far the face juts
    float gape = 0.4f;        // how far the jaw hangs open at rest
    int teeth = 10;           // along each jaw
    float toothLength = 1.0f; // on how long teeth are for a head that size
    float ribs = 0.5f;        // how plainly the ribs and spine show
    int fingers = 4;          // on each hand or foot
    float clawLength = 1.0f;
    float brow = 0.5f;
    float cranium = 1.0f;

    BodyBuild build = BodyBuild::Ordinary;
    HeadShape headShape = HeadShape::Ordinary;
    Deformity deformity = Deformity::None;
    // Built as a person is, upright on two legs with long arms
    bool person = false;
    SkinPattern pattern = SkinPattern::Mottled;
    // Growths on the skin
    float growths = 0.0f;

    static CreatureAnatomy FromSeed(uint32_t seed);
    std::string Describe() const;

    // Where everything is when it stands still, in its own frame
    struct Leg
    {
        glm::vec3 hip{0.0f};
        glm::vec3 foot{0.0f}; // where the foot rests on the ground
        const LegPair* pair = nullptr;
        float side = 1.0f; // +1 its right, -1 its left
    };
    struct RestPose
    {
        glm::vec3 shoulders{0.0f}; // front of the body, on its middle line
        glm::vec3 rump{0.0f};      // back of it
        std::vector<glm::vec3> spine;
        std::vector<float> spineRadius; // half the width of each segment
        glm::vec3 neckBase{0.0f};
        glm::vec3 head{0.0f};
        glm::vec3 jaw{0.0f};
        std::vector<glm::vec3> eyes;
        std::vector<Leg> legs;
        glm::vec3 tailBase{0.0f};
        glm::vec3 tailDirection{0.0f, 0.0f, 1.0f};
    };
    RestPose Rest() const;

    // Where a hand it carries (LegPair::held) sits, from its shoulder
    static glm::vec3 HeldAt(const LegPair& pair, float side);

    // How high a hip is, at a place `along` the body (0 shoulders, 1 rump)
    float HipY(float along) const;

    // Height of the highest point of the body at rest, and the full length from nose to tail tip
    float TopHeight() const;
    float OverallLength() const;
};

// A size of body, for what it can fit through
enum class SizeClass : uint8_t
{
    Small,  // under a metre tall and narrow
    Medium,
    Large,  // too big for a narrow gap
    Count
};

const char* SizeClassName(SizeClass size);

// What a body can do, worked out from the body
struct CreatureCapabilities
{
    SizeClass size = SizeClass::Medium;
    float mass = 150.0f;          // kilograms
    float health = 160.0f;
    float armour = 0.0f;
    float runSpeed = 5.0f;        // metres a second
    float walkSpeed = 1.6f;
    float sight = 1.0f;           // on its sight range
    float hearing = 1.0f;         // on how far it hears
    float strikeDamage = 28.0f;
    float strikeReach = 2.3f;     // from its feet to where a blow lands
    bool fitsVents = false;       // for the vents of Milestone 11
    bool climbs = false;          // likewise, for walls and ceilings
    bool swims = false;           // into deep water, floating at its surface
    bool outdoors = false;        // too big for a door
    float stooped = 1.0f;         // how tall it is bent down as far as it goes
    // How high it can get up onto something, jumping or climbing
    float jump = 1.0f;
    float verticalReach = 1.5f;

    // The box rounds hit, in the creature's own frame (forward -Z), from the ground to its back
    glm::vec3 bodyHalfExtents{0.3f, 0.5f, 0.85f};
    // Its limbs drawn in to go through an opening
    glm::vec2 tucked{0.6f, 0.8f};
    bool FitsThrough(float wide, float tall) const;
    glm::vec3 bodyCentre{0.0f, 0.62f, -0.1f};
    // Where it sees from, at rest
    glm::vec3 eye{0.0f, 1.0f, -1.08f};

    static CreatureCapabilities From(const CreatureAnatomy& anatomy);
    std::string Describe() const;
};

} // namespace pred
