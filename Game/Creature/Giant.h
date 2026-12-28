#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Entity.h"
#include "Game/Creature/CreatureAnatomy.h"
#include "Game/Creature/CreatureSkin.h"
#include "Game/Creature/Eyelids.h"
#include "Game/World/LimpBody.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
class Scene;
class MeshLibrary;

// The giants
enum class GiantKind : uint8_t
{
    Walker,  // on land: a strider
    Swimmer, // in the sea
};

// What a giant asks of the world it is in
struct GiantWorld
{
    std::function<float(float, float)> ground;
    std::function<float(const glm::vec3&, float&)> water;
    std::function<bool(const glm::vec3&)> roofed;                   // under a roof
    std::function<bool(const glm::vec3&, const glm::vec3&)> clear;  // whether nothing solid is between two points
    // The nearest window or door to somebody's chest, and the way out through it
    std::function<bool(const glm::vec3&, glm::vec3&, glm::vec3&)> window;
    std::function<float(float, float)> builtUp;                     // how high what is built at (x, z) stands
    std::function<float(float, float)> roof;
    // A point out of whatever building it is in, by the nearest of the ways that are open from the last point
    std::function<glm::vec3(const glm::vec3&, float, const glm::vec3&)> outOf;
    // What a line from one point to another has to go by to clear the buildings between them
    std::function<void(const glm::vec3&, const glm::vec3&, float, std::vector<glm::vec3>&)> over;
    // The nearest window in the sea to somebody's chest that they could be seen through, and the way out through it
    std::function<bool(const glm::vec3&, glm::vec3&, glm::vec3&)> seaWindow;
    // Where something that thick gets to going from one point towards another, slid along whatever solid it meets
    std::function<glm::vec3(const glm::vec3&, const glm::vec3&, float)> slide;
    glm::vec2 middle{0.0f};                                          // the site's middle
    float reach = 260.0f;                                            // how far from it the giant goes
};

// Somebody, as a giant knows them
struct GiantSensed
{
    int id = 0;
    glm::vec3 feet{0.0f};
    glm::vec3 velocity{0.0f};
    float height = 1.8f;
    float light = 1.0f; // how lit they are, 0 to 1
    bool alive = true;
    bool roofed = false; // under a roof (or in the shuttle)
    bool inWater = false;
    glm::vec3 look{0.0f, 0.0f, -1.0f}; // which way they are looking
    bool torch = false;
};

class Giant
{
public:
    // What it is doing, as sent to every machine
    enum class Mode : uint8_t
    {
        Roam,     // going about
        Notice,   // has seen something
        Approach, // going to it
        Hunt,     // over them, sizing them up, closing in
        Strike,   // a reach or a rush
        Linger,   // they went where it cannot follow
        Hold,     // it has somebody
        Feel,     // a strand in through a door or a window, feeling round the room for them
        Dead,
        Count
    };
    // A leviathan's kind of body, and how it swims
    enum class Form : uint8_t
    {
        // Serpents and things with a serpent's look, segmented
        Serpent,  // a sea serpent, a crest down its back on some
        Eel,
        Armoured,
        Barbed,
        Dragon,   // a sea dragon
        Starved,  // its bones showing
        Gulper,   // all head and throat, and a whip of a body after it
        Ribbon,   // thin and very deep, a crest the length of it
        Broad,    // flattened, a skirt rippling down either side
        Count
    };

    // How a leviathan likes to get somebody
    enum class Way : uint8_t
    {
        Stalker, // off into the murk and round behind them
        Coiler,  // its whole length laid round them, closing in
        Lier,    // under the silt on the sea's floor until somebody comes by
        Riser,   // straight up from under them
        Count
    };
    static const char* WayName(Way way);
    Way HuntsBy() const { return m_way; }

    Giant(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, GiantKind kind, uint32_t seed, const glm::vec3& at, float yaw);
    ~Giant();
    // Its body worked out on another thread, ahead of it being made, and whether that is done
    static std::future<void> MakeAhead(GiantKind kind, uint32_t seed);
    static bool Ready(GiantKind kind, uint32_t seed);
    Giant(const Giant&) = delete;
    Giant& operator=(const Giant&) = delete;

    // The host: what it makes of everybody and what it does about it
    void Think(const GiantWorld& world, const std::vector<GiantSensed>& people, float time, float dt);
    // Every machine
    void Animate(const GiantWorld& world, float time, float dt);
    void SetShown(const glm::vec3& at, float yaw, Mode mode, const glm::vec3& lookAt, float strike, const glm::vec3& strikeAt);
    // What the host's thinking leaves the body to show, past where it is and what it is doing
    struct ShownExtras
    {
        float peek = 0.0f;
        bool frozen = false;
        bool reachingIn = false;
        bool eats = false;
        bool lowering = false;
        int holding = -1;
        glm::vec3 reachDoor{0.0f};
        glm::vec3 reachInside{0.0f};
        float thrown = -1.0f; // seconds since its throw began
        float pullOut = 0.0f; // seconds left drawing them out
        int signal = 0;       // what it is saying with its lights, and for how long now
        float signalFor = 0.0f;
    };
    ShownExtras Extras(float time) const;
    void SetShownExtras(const ShownExtras& extras, float time);

    // Its parts, for rounds
    bool Owns(BodyHandle body) const;
    // Which part of it a body is, the same on every machine (-1 none), and back
    int PartOf(BodyHandle body) const;
    BodyHandle Part(int part) const;
    void TakeDamage(float amount, int byPlayer, float time, BodyHandle hit = BodyHandle{});
    float Health() const { return m_health; }
    float MaxHealth() const { return m_maxHealth; }
    // As it was left, for one met again
    void SetHealth(float health) { m_health = std::clamp(health, 1.0f, m_maxHealth); }
    bool Dead() const { return m_mode == Mode::Dead; }
    // Whom it holds (-1 nobody), and where they are held
    int Holding() const { return m_holding; }
    const glm::vec3& HoldPoint() const { return m_holdPoint; }
    // Let them go (struggled free), and why
    void Drop(float time, const char* why = "they struggled free");

    // What has happened since last asked, for the game
    struct Blow
    {
        int player = -1;
        float damage = 0.0f;
        glm::vec3 at{0.0f};
        glm::vec3 push{0.0f};
        bool grab = false;
        bool release = false; // let go of with this (thrown, or done with)
    };
    std::vector<Blow> TakeBlows();
    std::vector<glm::vec3> TakeFootfalls();
    // Where a strider's blow came down since last asked
    std::vector<glm::vec3> TakeSlams();
    // Dead, whether some of it is coming down on a place
    bool FallingOn(const glm::vec3& at, float radius) const { return m_limp.ComingDownOn(m_physics, at, radius, 3.0f); }
    LimpBody& Limp() { return m_limp; }
    bool TakeCall();
    // A window its strand has gone in through, and which way
    bool TakeWindowSmash(glm::vec3& at, glm::vec3& way);
    // A leviathan's rush beginning
    bool TakeRush() { return std::exchange(m_rushHeard, false); }

    GiantKind Kind() const { return m_kind; }
    uint32_t Seed() const { return m_seed; }
    const glm::vec3& Position() const { return m_position; }
    float Yaw() const { return m_yaw; }
    Mode CurrentMode() const { return m_mode; }
    const glm::vec3& LookAt() const { return m_lookAt; }
    float StrikePhase() const { return m_strike; }
    const glm::vec3& StrikeAt() const { return m_strikeAt; }
    const glm::vec3& Head() const { return m_head; }
    // A leviathan's body as something solid
    glm::vec3 OutOfBody(const glm::vec3& point, float pad) const;
    // A leviathan lying under the silt, and where that is thrown up as it comes out of it
    bool Lying() const { return m_kind == GiantKind::Swimmer && m_signal == kLying; }
    std::vector<glm::vec3> TakeSilt() { return std::exchange(m_silt, {}); }
    // For testing (giant_do)
    void Force(Mode mode, int target, const glm::vec3& at, float time);
    // A leviathan up to the surface for a while
    void Surface(float time) { m_surfaceUntil = time + 30.0f; }
    // A leviathan's jaw held open this far, 0 to 1, for looking at its mouth (giant_gape)
    void HoldGape(float gape) { m_gapeHeld = gape; }
    // The way its head points
    glm::vec3 HeadForward() const;
    bool HasStrands() const { return Arms() > 0; }
    size_t StrandCount() const { return m_strands.size(); }
    // The beam some striders sweep the ground with, held on whoever they find
    bool HasSearchlight() const { return m_searches; }
    struct Beam
    {
        glm::vec3 from{0.0f};
        glm::vec3 way{0.0f, -1.0f, 0.0f};
        glm::vec3 colour{0.86f, 0.94f, 1.0f};
        float strength = 0.0f; // 0 out to 1
    };
    size_t LampCount() const { return m_lamps.size(); }
    Beam Searchlight(size_t lamp = 0) const;
    // Has it say something with its lights, for testing (giant_lamp)
    void Signal(int signal, float time) { m_signal = signal, m_signalSince = time; }
    bool InBeam(const glm::vec3& at) const;
    static constexpr float kBeamAngle = 6.5f; // half across it, degrees
    static constexpr float kBeamReach = 190.0f;
    void SetSearches(bool searches);
    // Its light held on (1) or off (0) for testing, or its own to work (-1)
    void HoldLamp(int held) { m_lampHeld = held; }
    // Where its light is, on the end of its own limb
    glm::vec3 LampAt() const { return m_lamps.empty() ? m_head : m_lamps.front().at; }
    // Where a strider's feet are (none for a leviathan)
    // The clock its strands sway by, the same on every machine
    void SetSwayClock(float clock) { m_swayClock = clock; }
    const std::vector<glm::vec3>& Spine() const { return m_spineAt; }
    const std::vector<float>& SpineRadii() const { return m_radius; }
    // A strider's strands' links, as drawn this frame
    // Where those it feels with grow from, on its body
    std::vector<glm::vec3> StrandRoots() const
    {
        std::vector<glm::vec3> all;
        for (size_t s = 0; s < Arms(); ++s)
        {
            all.push_back(m_strands[s].root);
        }
        return all;
    }
    const glm::vec3& NeckAt() const { return m_neck; }
    std::vector<glm::vec3> StrandPoints() const
    {
        std::vector<glm::vec3> all;
        for (const Strand& strand : m_strands)
        {
            all.insert(all.end(), strand.points.begin(), strand.points.end());
        }
        return all;
    }
    // The furthest any of them has been drawn out: two links apart, in the length that is at rest
    float StrandStrain() const
    {
        float most = 0.0f;
        for (const Strand& strand : m_strands)
        {
            for (size_t i = 1; i < strand.points.size(); ++i)
            {
                most = std::max(most, glm::distance(strand.points[i], strand.points[i - 1]) / strand.length);
            }
        }
        return most;
    }
    std::vector<glm::vec3> Feet() const
    {
        std::vector<glm::vec3> feet;
        for (const Leg& leg : m_legs)
        {
            feet.push_back(leg.foot);
        }
        return feet;
    }
    // Which of those are in the air, being moved
    std::vector<bool> Stepping() const
    {
        std::vector<bool> stepping;
        for (const Leg& leg : m_legs)
        {
            stepping.push_back(leg.step >= 0.0f);
        }
        return stepping;
    }
    // How far open a leviathan's jaw is, 0 shut to 1 wide
    float Gape() const { return m_gape; }
    float Size() const { return m_size; }
    const std::string& Goal() const { return m_goal; }
    std::string Describe() const;
    // Its skin at rest, and as last posed
    const MeshData& RestSkin() const { return m_rest; }
    const std::vector<MeshVertex>& PosedSkin() const { return m_skinned; }
    const std::vector<uint32_t>& SkinTriangles() const { return m_rest.indices; }
    Entity SkinEntity() const { return m_skinEntity; }
    // How far round its ankle a foot goes
    float FootReach() const { return m_legThick * 5.0f; }
    // Who it has its mind on (-1 nobody)
    int Target() const { return m_target; }
    const std::vector<std::pair<int, float>>& Awareness() const { return m_aware; }
    float Annoyed() const { return m_annoyed; }

    static const char* ModeName(Mode mode);
    static const char* FormName(Form form);
    // The word for the kind of body a seed makes, and whether it is one
    static std::string ShapeOf(GiantKind kind, uint32_t seed);
    static bool IsShape(const std::string& word);
    static std::vector<std::string> Shapes(GiantKind kind);

    // How much of what falls has settled on it (Material::weathering)
    void SetSettled(float settled);
private:
    struct BoneBox
    {
        int bone = -1;        // the skin's bone (the strider), or the spine's
        float halfLength = 0.0f;
        BodyHandle body;
        bool head = false;    // a round here does most
        // The leviathan's body itself along here, solid to people
        BodyHandle solid;
    };

    void BuildWalker(MeshLibrary& meshes);
    void BuildSwimmer(MeshLibrary& meshes);
    void MakeVisual(MeshLibrary& meshes, const MeshData& skin, const MeshData* glow, const MeshData* eyes, bool eyesGlow, bool dynamicEyes);
    void AnimateWalker(const GiantWorld& world, float time, float dt);
    glm::vec3 FootFor(const GiantWorld& world, size_t leg, const glm::vec3& ahead, float round) const;
    void AnimateSwimmer(const GiantWorld& world, float time, float dt);

    // Towards `goal`
    void Steer(const GiantWorld& world, const glm::vec3& goal, float speed, float dt, const glm::vec3* faceTo = nullptr);
    float m_circleSide = 1.0f;
    float m_circleUntil = 0.0f;
    // Waiting about where they went (Linger)
    float m_waitSince = 0.0f;
    // How many times it has thrown somebody away
    int m_slams = 0;
    // A leviathan's way of coming at somebody (Hunt)
    enum Flank : int
    {
        kOff = 0, // away into the murk
        kRound,   // round behind them out there
        kIn,      // at them
        kRing,    // round and round them, closing
        kUnder,   // down under them
        kPass,    // by them once, for a look
    };
    Way m_way = Way::Stalker;
    // What a leviathan's body is doing that every machine shows, sent as a strider's signals are
    static constexpr int kTail = 6;
    static constexpr int kLying = 7;
    void Watched(const GiantWorld& world, const GiantSensed& who, float time, float dt);
    void TailSweep(const std::vector<GiantSensed>& people, float time);
    bool LieInWait(const GiantWorld& world, const std::vector<GiantSensed>& people, float time, float dt);
    bool FleeHurt(const GiantWorld& world, float time, float dt);
    float NearBody(const glm::vec3& point, float from) const;
    float m_seenShare = 0.0f;
    float m_seenFor = 0.0f;
    float m_nextLookAt = 0.0f;
    int m_brokeOff = 0;
    int m_rushes = 0;
    bool m_played = false;     // its own way of coming at them tried since its last rush
    bool m_looked = false;     // been by for a look at somebody
    float m_blindUntil = -1.0f; // not coming back before then
    glm::vec3 m_passWay{0.0f};
    float m_nextSweepAt = 0.0f;
    bool m_sweepLanded = true;
    float m_hurtLately = 0.0f;
    float m_fleeUntil = -1.0f;
    glm::vec3 m_fleeFrom{0.0f};
    bool m_haveLie = false;
    glm::vec3 m_lieAt{0.0f};
    float m_lieUntil = 0.0f;
    float m_lieEase = 0.0f;
    bool m_wasLying = false;
    std::vector<glm::vec3> m_silt;
    int m_windowPass = 0;      // along a window they can be seen through: 0 not, 1 to one end, 2 to the other
    float m_nextWindowAt = 0.0f;
    glm::vec3 m_passFrom{0.0f};
    glm::vec3 m_passTo{0.0f};
    float m_glowNow = 1.0f;
    glm::vec3 m_glowFull{0.0f};
    int m_flankPhase = 0;
    float m_flankSince = 0.0f;
    // Getting nowhere (Steer)
    float m_steerClock = 0.0f;
    float m_bestDistance = 1.0e9f;
    float m_progressSince = 0.0f;
    glm::vec3 m_detour{0.0f};
    float m_detourUntil = 0.0f;
    bool Sees(const GiantWorld& world, const GiantSensed& who) const;
    void Enter(Mode mode, float time, const char* goal);

    Scene& m_scene;
    MeshLibrary& m_meshes;
    PhysicsWorld& m_physics;
    GiantKind m_kind;
    uint32_t m_seed;
    CreatureAnatomy m_look;

    glm::vec3 m_position{0.0f}; // walker: under its body on the ground
    float m_yaw = 0.0f;
    glm::vec3 m_velocity{0.0f};
    float m_size = 24.0f;       // walker: how tall
    float m_speed = 3.0f;       // its walk
    glm::vec3 m_head{0.0f};
    glm::vec3 m_lookAt{0.0f};

    // The mind
    Mode m_mode = Mode::Roam;
    std::string m_goal = "going about";
    float m_modeSince = 0.0f;
    glm::vec3 m_roamTo{0.0f};
    // Given up waiting where somebody went in (Linger)
    glm::vec3 m_comeBackTo{0.0f};
    float m_comeBackAt = -1.0f;
    bool m_haveRoam = false;
    int m_target = -1;
    glm::vec3 m_targetAt{0.0f};
    float m_lastSeen = -100.0f;
    std::vector<std::pair<int, float>> m_aware; // who, how far made out
    float m_annoyed = 0.0f;                     // shot at: rougher for a while
    float m_lastHurt = -1000.0f;                // when it was last shot
    float m_hunger = 0.35f;                     // 0 fed to 1 starving
    float m_nextStrikeAt = 0.0f;
    float m_strike = 0.0f;                      // 0 none; 0..1 through a blow
    glm::vec3 m_strikeAt{0.0f};
    bool m_struck = false;                      // this blow has landed
    float m_huntUntil = 0.0f;
    float m_health = 4000.0f;
    float m_maxHealth = 4000.0f;
    float m_deadSince = -1.0f;
    // Holding somebody
    int m_holding = -1;
    float m_holdSince = 0.0f;
    glm::vec3 m_holdPoint{0.0f};
    glm::vec3 m_holdWanted{0.0f};
    bool m_eats = false;
    // Done looking and not eating
    bool m_lowering = false;
    float m_nextBiteAt = 0.0f;
    int m_bites = 0;
    float m_hurtHolding = 0.0f;
    // The leviathan
    float m_surfaceUntil = -1.0f;
    float m_nextSurfaceAt = 360.0f;

    // The body (both)
    MeshHandle m_skinMesh;
    MeshHandle m_glowMesh;
    MeshHandle m_eyeMesh;
    Entity m_skinEntity;
    Entity m_glowEntity;
    Entity m_eyeEntity;
    std::vector<MeshVertex> m_skinned;
    // Out of its own skin by `apart`; `every` how many of it are looked at
    glm::vec3 OffSkin(const glm::vec3& at, const glm::vec3& origin, float apart, size_t every) const;
    std::vector<MeshVertex> m_glowSkinned;
    std::vector<MeshVertex> m_eyeSkinned;
    std::vector<BoneBox> m_boxes;

    // The strider's
    struct Leg
    {
        glm::vec3 hip{0.0f};  // on the hull, in its own frame
        glm::vec3 stance{0.0f}; // where its foot belongs, from its middle, turned as it is
        glm::vec3 foot{0.0f}; // planted, in the world
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        float step = -1.0f;   // how far through a step
        float down = 10.0f;   // how long it has stood there
        float curl = 0.0f;    // its toes, let hang (above nought) or spread up to land
        float arc = 0.0f;     // how high this step lifts it
        float duration = 1.0f; // how long this step takes
        float upper = 10.0f;
        float lower = 12.0f;
        glm::mat4 rest{1.0f}; // its thigh on the hull, as it was grown
    };
    struct Strand
    {
        glm::vec3 root{0.0f};
        std::vector<glm::vec3> points;
        std::vector<glm::vec3> speed; // of each link
        std::vector<glm::vec3> shown; // as drawn, any start or stop in them eased out
        std::vector<glm::vec3> line;  // the curve drawn through them
        float length = 1.0f; // of each link
        float stretch = 1.0f; // drawn out this far past that
        float thick = 0.3f;
        float phase = 0.0f; // its own sway, out of step with the others
        float still = 0.0f; // dead, how long it has lain without moving
        int skin = -1;
        bool lamp = false; // a limb with a searchlight on it, always after the rest
        size_t which = 0;  // of those
    };
    // The strands it feels and takes hold with
    size_t Arms() const { return m_strands.size() - (!m_strands.empty() && m_strands.back().lamp ? m_strands.back().which + 1u : 0u); }
    void GrowLamps();
    bool LampWanted(float clock) const;
    // How a strand lies between its root and where it is going (LayStrand)
    struct StrandLay
    {
        float clock = 0.0f;  // its bends run down it with this
        float waves = 1.1f;  // how many
        float sway = 1.35f;  // the most it turns off the straight way there, radians
        float ripple = 0.1f; // bends there are whether or not there is slack to take up
        float bend = 0.5f;   // the most from one link to the next
        float curl = 0.4f;   // the same past where it was going
        float kept = 0.0f;   // links at its end kept back, to wind round something
        glm::vec3 side{1.0f, 0.0f, 0.0f};
    };
    static constexpr int kStrandFine = 6; // frames drawn to a link
    static constexpr float kFeelPast = 1.0f; // how far straight in it goes at a door or a window
    static constexpr float kStrikeWindup = 1.9f;
    static constexpr float kStrikeAll = 3.6f;
    static constexpr float kFeelFor = 15.0f;
    static constexpr float kFeelDeep = 6.5f; // no further in than this
    static constexpr float kHeldUp = 1.0f;   // where it has hold of somebody, up from their feet
    void MoveStrands(const GiantWorld& world, float time, float dt, const glm::vec3& body, const glm::quat& bodyTurn, const glm::vec3& origin);
    // Dead, one hung from where it grows and dropped where it falls
    void DropStrand(Strand& strand, const GiantWorld& world, const glm::vec3& rootWas, float dt) const;
    // Its own body, neck, head and legs, as its searchlights keep clear of them
    struct Bulk
    {
        glm::vec3 body{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 radii{1.0f};
        std::vector<glm::vec4> from; // each a rod, its radius in w
        std::vector<glm::vec3> to;
        glm::vec3 Off(glm::vec3 p, float apart) const;
        bool Crossed(const glm::vec3& at, const glm::vec3& way, float reach) const;
        // The nearest way to that one that nothing of it stands in
        glm::vec3 Past(const glm::vec3& at, const glm::vec3& way, float reach) const;
    };
    Bulk BulkNow(const glm::vec3& body, const glm::quat& bodyTurn) const;
    // From its root, setting off `outward`, by way of each of `through` to the last of them
    void LayStrand(const Strand& strand, const glm::vec3& outward, const std::vector<glm::vec3>& through, const StrandLay& lay, std::vector<glm::vec3>& out) const;
    float StrandReach(size_t strand) const;
    glm::vec3 StrandTip() const;
    // The way a feeling strand has gone inside, kept taut
    void FollowFeeler(const GiantWorld& world, const glm::vec3& tip);
    // From its root to just outside the way in, clear of the building
    std::vector<glm::vec3> WayToDoor(const GiantWorld& world, const glm::vec3& root) const;
    glm::vec3 FeelDoor() const { return m_reachDoor + glm::vec3(0.0f, 1.25f, 0.0f); }
    // Its next move in there (Feel); false once it has given up and come out
    bool FeelAbout(const GiantWorld& world, const GiantSensed* target, float time, float dt);
    const GiantSensed* Touched(const GiantWorld& world, const std::vector<GiantSensed>& people, const glm::vec3& tip, float reach) const;
    void TakeHold(const GiantSensed& who, float time);
    std::vector<glm::vec3> m_feelTrail;
    glm::vec3 m_feelOut{0.0f, 0.0f, 1.0f};
    glm::vec3 m_feelTo{0.0f};
    float m_feelNext = 0.0f;
    float m_feelSpeed = 0.0f;
    bool m_feelQuick = false;
    uint32_t m_feelRolls = 1;
    std::vector<glm::vec3> m_strandDrawn;
    std::vector<glm::vec3> m_strandLine;
    float m_strandClock = -1.0f;
    float m_strandPace = 1.0f;
    std::vector<Leg> m_legs;
    std::vector<Strand> m_strands;
    float m_swayClock = -1.0f;
    MeshHandle m_strandMesh;
    Entity m_strandEntity;
    MeshHandle m_lampMesh;
    MeshData m_strandShape;
    // Each vertex of the strands: which frame down its strand it goes with, and where in that
    struct StrandVertex
    {
        uint32_t frame = 0;
        glm::vec3 at{0.0f}; // along it, and across it two ways
        glm::vec3 normal{0.0f};
    };
    std::vector<StrandVertex> m_strandRest;
    std::vector<uint32_t> m_strandFirst; // each strand's first vertex, and one past the last
    // The strand doing the work
    int m_holder = -1;
    int m_threader = -1; // the one gone in by a door or a window
    glm::vec3 m_threadTip{0.0f};
    float m_bodyHeight = 20.0f;
    glm::vec3 m_bodyRadii{4.0f};
    glm::vec3 m_neck{0.0f}; // where its head hangs from, on its hull
    float m_bodyY = 0.0f;   // how high its hull rides, eased
    float m_lag = 0.0f;
    // Its turning: the rate it is steered at, the rate it is seen at, and how far its feet are left round from its hips
    float m_turnRate = 0.0f;
    float m_turning = 0.0f;
    float m_yawWas = 0.0f;
    bool m_yawSet = false;
    float m_twistLeast = 0.0f;
    float m_twistMost = 0.0f;
    float m_waitForFeet = 1.0f;
    float m_reachCap = -1.0e9f;
    int m_stamping = -1; // the leg it stamps with
    float m_rear = 0.0f;
    float m_heldBack = 0.0f; // how long what it holds has been stopped by something
    float m_dip = 0.0f;
    float m_dipSpeed = 0.0f;
    float m_bob = 0.0f;
    glm::vec2 m_lean{0.0f};
    glm::quat m_headTurn{1.0f, 0.0f, 0.0f, 0.0f};
    // Bent down to look at somebody close
    float m_stoop = 0.0f;
    float m_peek = 0.0f;
    float m_peekWanted = 0.0f;
    bool m_landed = false;
    // Dead, it goes limp: from its bones as last drawn alive, and the time before
    LimpBody m_limp;
    std::vector<glm::mat4> m_livingNow;
    std::vector<glm::mat4> m_livingBefore;
    float m_livingSeconds = 0.0f;
    void KeepLiving(float dt);
    // What of its skin follows each piece, in the world, by the piece each bone goes with
    std::vector<std::vector<glm::vec3>> FleshOf(const std::vector<int>& pieceOf, size_t pieces) const;
    float m_legThick = 1.0f;
    // Its skin, and its colours with it where it is bare
    void PickHide(bool bare);
    const char* m_hide = nullptr;
    const char* m_build = "";  // what kind of body it has
    bool m_upright = false;    // its body on end
    // A withered arm against its chest
    struct Arm
    {
        glm::vec3 shoulder{0.0f};
        float side = 1.0f;
        float phase = 0.0f;
    };
    std::vector<Arm> m_arms;
    float m_armsOut = 0.0f; // held out before it, hunting
    int ArmBone(size_t arm) const { return static_cast<int>(3 + (4 + kToes) * m_legs.size() + arm); }
    // How far up its foot its ankle is, in thicknesses of its leg; its light's size against its height
    static constexpr float kAnkle = 0.6f;
    static constexpr float kLampSize = 0.02f;
    int FootBone(size_t leg) const { return static_cast<int>(3 + 2 * m_legs.size() + leg); }
    // A foot's three toes, the one behind first: each its own bone, turning on the foot at its joint
    static constexpr int kToes = 3;
    int ToeBone(size_t leg, int toe) const { return static_cast<int>(3 + 3 * m_legs.size() + leg * kToes) + toe; }
    static glm::vec3 ToeWay(int toe);
    glm::vec3 ToeJoint(int toe) const { return ToeWay(toe) * (m_legThick * (toe == 0 ? 0.88f : 1.32f)); }
    // The hull once more, in a thigh's own frame
    int HipBone(size_t leg) const { return static_cast<int>(3 + (3 + kToes) * m_legs.size() + leg); }
    glm::mat4 RestThigh(const Leg& leg, float height) const;
    void PoseDeadWalker(const GiantWorld& world, float dt);
    float m_fallFastest = 0.0f;
    float m_hullWas = 0.0f;
    // Level, the way it goes over when it dies
    glm::vec3 FallsToward() const;
    void FindJawTip();
    // How far its jaw hangs open with none of it in the ground, `turn` radians to each of that
    float GapeClear(const GiantWorld& world, const glm::mat4& skull, float gape, float turn) const;
    float m_life = 1.0f; // what is left of the light in it, dead
    void PoseDeadSwimmer(const GiantWorld& world, float dt, std::vector<glm::mat4>& frames);
    // The frightening part
    float m_dark = 0.0f;
    bool m_frozen = false;
    // Whether it freezes this time it is looked at
    bool m_freezeNow = false;
    // Throwing what it holds
    float m_throwSince = -1.0f;
    float m_gapeHeld = -1.0f; // HoldGape
    int m_jawBone = -1;
    glm::vec3 m_jawTip{0.0f};
    glm::vec3 m_lingerSpot{0.0f};
    // A leviathan's spine
    glm::vec3 m_skullBack{0.0f}; // back along its skull, a swimmer's
    std::vector<glm::vec3> m_spineEased;
    // Reaching in at the way somebody went in, with a strand (Linger)
    bool m_reachingIn = false;
    glm::vec3 m_reachDoor{0.0f};
    glm::vec3 m_reachInside{0.0f}; // where it took them, inside
    float m_pullOutUntil = -1.0f;
    // The door of it is a window
    bool m_atWindow = false;
    bool m_windowSmashed = false;
    bool m_searches = false;
    // Its searchlights, one to three: an organ in the end of a limb, behind flaps of its flesh
    static constexpr size_t kLids = 5;
    static constexpr int kLidRings = 9;
    static constexpr int kNeckRings = 25;
    // The frames past the end of its limb: the head of it, the organ, its flaps, and the bend between the limb and the head
    static constexpr int kLampFrames = 2 + static_cast<int>(kLids) * kLidRings + kNeckRings;
    static glm::mat4 LidRing(size_t lid, int ring, float open);
    struct Lamp
    {
        Entity entity;
        glm::vec3 at{0.0f};
        glm::vec3 way{0.0f, -0.5f, -0.86f};
        glm::vec3 aim{0.0f};
        glm::vec3 out{0.0f}; // the way its limb is held out
        // The way the end of its limb went, and what was up for it, when last drawn: a dead one's stays as it was on that
        glm::vec3 limb{0.0f};
        glm::vec3 above{0.0f, 1.0f, 0.0f};
        bool aimed = false;
        float on = 0.0f;
        float flicker = 1.0f;
        // How far its flesh is drawn back from it: what is wanted, and each flap of it after that
        float open = 0.0f;
        std::array<float, kLids> lid{};
        std::array<float, kLids> lidSpeed{};
    };
    std::vector<Lamp> m_lamps;
    static constexpr size_t kLampsMost = 3;
    size_t LampsOf() const;
    void MoveLamps(const GiantWorld& world, float time, float dt);
    float m_strandsStill = 0.0f; // how long a dead one's have lain still
    // What it says with them: 1 to 5 flashes, or kCall
    static constexpr int kCall = 6;
    int m_signal = 0;
    float m_signalSince = -100.0f;
    // Answering somebody's torch. True while it stands and does nothing else
    bool Talk(const GiantWorld& world, const std::vector<GiantSensed>& people, float time, float dt);
    struct Flashes
    {
        int id = 0;
        bool lit = false;
        int count = 0;
        float last = -100.0f;
    };
    std::vector<Flashes> m_flashes;
    int m_talkTo = -1;
    float m_talkUntil = -1.0f;
    int m_talked = 0;   // answers so far
    int m_askedFor = 0; // how many it wants back
    float m_calmUntil = -1.0f;
    float m_nextCall = -1.0f;
    glm::vec3 m_beamColour{0.86f, 0.94f, 1.0f};
    int m_lampHeld = -1;
    std::array<glm::vec3, kLampsMost> m_lampRoot{};
    glm::vec3 m_windowAt{0.0f};
    glm::vec3 m_windowOut{0.0f, 0.0f, 1.0f};
    static constexpr float kThrowWindup = 1.1f;
    float m_freezeDecidedUntil = -1.0f;
    int m_freezeLooks = 0;
    bool m_eyesGlow = true; // Its eyes lit, or dark glass

    // The leviathan's
    Form m_form = Form::Serpent;
    MeshData m_rest;
    std::vector<SkinWeights> m_weights;
    MeshData m_glowRest;
    std::vector<SkinWeights> m_glowWeights;
    MeshData m_eyeRest;
    std::vector<SkinWeights> m_eyeWeights;
    // Its eyes, each a run of the mesh turned about its own middle
    struct Bead
    {
        glm::vec3 centre{0.0f};
        glm::vec3 facing{0.0f, 0.0f, -1.0f};
        size_t first = 0;
        size_t count = 0;
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        Eyelids::Rim rim{};  // where its lids meet its skin
        float closed = 0.0f; // and how far they are over it
    };
    std::vector<Bead> m_beads;
    std::vector<MeshVertex> m_eyeStill;
    glm::vec3 m_gaze{0.0f};
    float m_gazeHeld = 0.0f;
    void TurnEyes(float time, float dt);
    // Its lids, two to an eye, hung on the eye's own bones
    MeshData m_lidRest;
    std::vector<SkinWeights> m_lidWeights;
    std::vector<MeshVertex> m_lidSkinned;
    MeshHandle m_lidMesh;
    Entity m_lidEntity;
    uint32_t m_eyeRandom = 1u;
    glm::vec3 m_glance{0.0f, 0.0f, -1.0f};
    float m_glanceAt = 0.0f;
    float m_blink = 0.0f;
    float m_blinkAt = 0.0f;
    float m_film = 0.0f;
    float m_filmAt = 0.0f;
    float m_squint = 0.0f;
    float m_pupil = 0.13f;
    float m_pupilDrawn = 0.13f;
    float m_startle = 0.0f;
    Mode m_eyeMode = Mode::Roam;
    void MakeBeads(const std::vector<glm::vec4>& beads, float sideways);
    // Its lids laid out from its eyes to the skin about them, and one eye's as they are now
    void MakeLids(const MeshData& skin);
    void PoseLids(size_t eye);
    void MakeStrands(MeshLibrary& meshes);
    std::vector<glm::mat4> m_restInverse;
    std::vector<glm::mat4> m_skinning;
    int m_spineBones = 12;
    float m_headLength = 4.0f;
    float m_breach = 0.0f; // how far its front may come up out of the water
    std::vector<float> m_radius;          // the spine's thickness at each bone
    std::deque<glm::vec3> m_trail;        // where its front has been, newest first
    // Dead, its spine a chain let go (AnimateSwimmer)
    float m_swimPhase = 0.0f;
    // Its jaw: how far open, eased
    float m_gape = 0.0f;
    glm::vec3 m_jawHinge{0.0f};
    // Where its spine is now, head first, and how near anything solid it found ahead of its head (Steer)
    std::vector<glm::vec3> m_spineAt;
    float m_passedAt = -1.0f;
    float m_rushNearest = 1.0e9f;
    float m_runOnUntil = -1.0f;
    // A leviathan's rushes that never got near whoever it went for, one after another
    int m_rushFails = 0;
    glm::vec3 m_giveUpAt{0.0f};
    float m_giveUpUntil = -1.0f;
    std::vector<glm::vec3> m_slamsDown;
    bool m_slammed = false;

    std::vector<Blow> m_blows;
    std::vector<glm::vec3> m_footfalls;
    bool m_call = false;
    bool m_rushHeard = false;
    bool m_rushStarted = false;
    bool m_shownOnly = false;
    glm::vec3 m_shownAt{0.0f};
    float m_shownYaw = 0.0f;
};

} // namespace pred
