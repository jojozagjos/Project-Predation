#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Cinematic/Cinematic.h"

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <memory>
#include <string>
#include <vector>

namespace pred
{

class MeshLibrary;

// The vehicles of a deployment, as models (Assets/Models/Vehicles): the shuttle that sets the team down on a site and takes
// them off it again -- modelled in Blender (Assets/Models/Source/Ships/shuttle.py) -- and the ship's hangar doors, made from
// the numbers here the first time they are wanted and written there.
//
// A vehicle model faces -z, stands on y = 0, and names what the game needs in it with sockets and clips:
//   sockets   "arrival"      where somebody stands in it when a cinematic hands them control, facing the way out
//             "console"      where its launch console is stood at (the shuttle, at the front of its cockpit)
//             "cabin_min"/"cabin_max"   two corners of the space that counts as aboard
//             "lamp"         where its cabin lamp hangs
//             "light_..."    a lamp that goes with it, shining down its socket's -z: headlights, a landing light
//   parts     the seats, "seat_riser", "console", "dash_top", "tool_shelf", "door_control_N" (never drawn: where they are);
//             "fx_windscreen", "fx_console_screen", "fx_door_lamp_N"; the ramp's pieces, "ramp_..."
//   clips     "doors" (Shuttle::), "ramp_closed" (flying)
// The ship's outside is made by ShipMap from its look (ShipMap::HullModel): parts named "fx_engine_glow..." are what a
// burn lights up.
// The ship's hangar doors are one of these too: two leaves in the floor, hinged at their outer edges, swinging down --
// clips "doors_closed", "doors_opening", "doors_open", "doors_closing".
// Parts whose names begin "fx_" -- glass, lamps, glow -- are drawn and never solid.
namespace Vehicles
{
ModelAsset BayDoorsModel();
// A model held still where one of its clips has it at a moment: each part where it is then, moving with nothing (a craft parked
// at an outpost, its ramp up). Its solid_ and hidden parts left out.
ModelAsset Posed(const ModelAsset& model, const std::string& clip, float time);
// The model by name, from its file, or made and written when there is no file yet. Null for a name it does not know.
std::shared_ptr<ModelAsset> Load(const std::string& name);
// One part of a model's file made again by the code that first made it (its shape and where it is), the rest of the file as it
// was: for a change to how a part is made, without losing what has been changed in the editor. False when there is no such.
bool RebuildPart(const std::string& name, const std::string& part);
} // namespace Vehicles

// The shuttle's one door, as its model and Vehicles::Load have it: the ramp at the back, hinged at its foot (no airlock -- you,
// 2026-12-07). Its "doors" clip swings it from down (0) to up and shut (kRampShut), a second a second.
namespace Shuttle
{
inline constexpr const char* kDoorsClip = "doors";
inline constexpr float kRampShut = 2.5f;
inline constexpr float kRampOpen = 104.364f;  // degrees it swings down from shut (shuttle.py: RAMP_OPEN)
inline constexpr glm::vec3 kRampSlab{3.4f, 2.62f, 0.09f}; // the ramp, from its hinge up as it is shut
// Its hull's paint and its trim, as it is modelled (shuttle.py: shuttle_paint, shuttle_trim).
inline constexpr glm::vec3 kPaint{0.26f, 0.27f, 0.285f};
inline constexpr glm::vec3 kTrim{0.07f, 0.075f, 0.08f};
inline constexpr int kDoorControls = 2;       // door_control_0 inside by the ramp, _1 outside (the ramp itself: nothing drawn)
inline constexpr const char* kLocker = "supply_locker"; // the refit's, in her cabin: everything of it named "supply_", "fx_supply_"
} // namespace Shuttle

// One of them standing in the world: its parts drawn one by one, so a cinematic can move it and play its clips, and solid
// where it rests -- its home -- so people can walk in and out of it. A cinematic moves only the picture of it; the solid
// parts stay home, which is always where it comes to rest.
class VehicleProp
{
public:
    bool Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, std::shared_ptr<ModelAsset> model, const CinePose& home,
               uint32_t overlapGroup, const std::string& prefix);
    void Clear(Scene& scene, PhysicsWorld* physics);
    // The picture of it: where, and one of its clips at a moment of it (empty: as built).
    void Show(Scene& scene, const CinePose& pose, const std::string& clip = std::string(), float clipTime = 0.0f);
    void ShowClip(Scene& scene, const std::string& clip, float clipTime) { Show(scene, m_shown, clip, clipTime); }
    void GoHome(Scene& scene) { Show(scene, m_home); }
    // How it is shown whenever no clip is asked for: one of its clips held at a moment (the shuttle's doors, as they stand).
    void SetRest(Scene& scene, const std::string& clip, float time);
    // One of its solid parts there to be walked into or not (a door's, open or shut).
    void SetPartSolid(PhysicsWorld& physics, const std::string& name, bool solid);
    bool PartSolid(const std::string& name) const;
    // Out of sight altogether, or back: the ship's two outsides, only one of which belongs in any picture.
    void SetHidden(Scene& scene, bool hidden);
    bool Hidden() const { return m_hidden; }
    // Its parts whose names begin so, out of sight however it is shown after (the ship's landing gear, put away).
    void SetPartsHidden(Scene& scene, const std::string& prefix, bool hidden);

    bool Built() const { return m_model != nullptr; }
    const CinePose& Home() const { return m_home; }
    const CinePose& Shown() const { return m_shown; }
    const ModelAsset* Model() const { return m_model.get(); }
    // A socket where the vehicle rests, in the world; false when the model has none of that name.
    bool Socket(const std::string& name, CinePose& out) const;
    // The same, where it is shown now: moving with it.
    bool SocketShown(const std::string& name, CinePose& out) const;
    // Whether a point is aboard: between its cabin corners, where it is now (flying, too).
    bool Aboard(const glm::vec3& point) const;
    // Whether a point is within it at all, where it is now: inside the box round the whole of it, `margin` more all round (the
    // weather kept out of all of it, not only its cabin).
    bool Within(const glm::vec3& point, float margin) const;
    const std::vector<BodyHandle>& Bodies() const { return m_bodies; }
    // The drawn piece of one of its parts, to press (a console) or to light (a screen); invalid when there is none (or merged).
    Entity Part(const std::string& name) const;
    // Drawn whole, its parts merged -- for a model that never moves its parts and is never asked for one by name (an outpost,
    // its dressing): everything of one material in one stretch of it drawn as one thing, not part by part. Set before Build.
    // Still solid part by part.
    void SetMerged(bool merged) { m_merged = merged; }
    // Drawn however far off it is (past where things are usually let go of in the distance).
    void SetFarVisible(Scene& scene);
    // Part of the level as the lamps see it: casting their kept shadows (the ship's bay doors, which keep the bay's light in).
    void SetLevel(Scene& scene);
    // Whether it is in the sun's far shadow map (MeshRenderer::castsFarShadow): not high over the ground, where it fell as a great dark
    // blot on the land under it. (Its nearer shadows always: without them the sun came straight through its hull into the cabin, and all
    // the shadows in there jumped in at once coming in to land -- you, 2026-12-14.)
    void SetFarShadow(Scene& scene, bool cast);
    // How much it has been out in the weather (Material::weathering), on every part of it.
    void SetWeathering(Scene& scene, float weathering);
    // Every part the model has in one colour, in another: the shuttle's hull and trim in the crew's paint (Shuttle::kPaint, kTrim).
    void Repaint(Scene& scene, const glm::vec3& from, const glm::vec3& to);
    // Its box, where it rests: the middle of it, and how far it reaches from there across the ground at most.
    glm::vec3 Middle() const { return m_home.position + m_home.rotation * ((m_lo + m_hi) * 0.5f); }
    float Reach() const { return 0.5f * glm::length(glm::vec2(m_hi.x - m_lo.x, m_hi.z - m_lo.z)); }

private:
    bool m_merged = false;
    std::shared_ptr<ModelAsset> m_model;
    CinePose m_home;
    CinePose m_shown;
    bool m_hidden = false;
    std::vector<std::string> m_hiddenPrefixes;
    std::vector<Entity> m_parts;
    std::vector<BodyHandle> m_bodies;
    std::vector<size_t> m_bodyParts;           // which part each body is
    std::vector<Transform> m_bodyAt;           // and where it stands when solid
    std::vector<uint8_t> m_bodyOff;            // put out of the way (SetPartSolid)
    std::string m_restClip;
    float m_restTime = 0.0f;
    glm::vec3 m_lo{0.0f};
    glm::vec3 m_hi{0.0f};
};

} // namespace pred
