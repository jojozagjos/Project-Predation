#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Cinematic/Cinematic.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
class MeshLibrary;

// The vehicles of a deployment, as models (Assets/Models/Vehicles)
namespace Vehicles
{
ModelAsset BayDoorsModel();
// Its fx_ parts alike but for their colours joined into one part for each thing they move with
void Join(ModelAsset& model);
// A model held still where one of its clips has it at a moment
ModelAsset Posed(const ModelAsset& model, const std::string& clip, float time);
// The model by name, from its file or made here
std::shared_ptr<ModelAsset> Load(const std::string& name);
// A part's material, in a colour; and whether two are drawn alike
Material MaterialOf(const ModelPart& part, const glm::vec3& colour);
bool SameMaterial(const Material& a, const Material& b);
} // namespace Vehicles

// The shuttle's one door, as its model and Vehicles::Load have it
namespace Shuttle
{
inline constexpr const char* kDoorsClip = "doors";
inline constexpr float kRampShut = 4.2f;
// Opening, its latches draw, it cracks and hisses, and then it comes down
inline constexpr float kRampLatched = 3.6f;
inline constexpr float kRampCracked = 2.9f;
// How far down it is at a moment of the clip, 0 to 1
float RampDown(float at);
inline constexpr float kRampOpen = 104.364f;  // degrees it swings down from shut
inline constexpr glm::vec3 kRampSlab{3.4f, 2.62f, 0.09f}; // the ramp, from its hinge up as it is shut
// Its hull's paint and its trim, as it is modelled
inline constexpr glm::vec3 kPaint{0.26f, 0.27f, 0.285f};
inline constexpr glm::vec3 kTrim{0.07f, 0.075f, 0.08f};
inline constexpr int kDoorControls = 2;       // door_control_0 inside by the ramp, _1 outside
inline constexpr const char* kLocker = "supply_locker"; // the refit's, in her cabin
} // namespace Shuttle

// One of them standing in the world
class VehicleProp
{
public:
    bool Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, std::shared_ptr<ModelAsset> model, const CinePose& home,
               uint32_t overlapGroup, const std::string& prefix);
    void Clear(Scene& scene, PhysicsWorld* physics);
    // The picture of it
    void Show(Scene& scene, const CinePose& pose, const std::string& clip = std::string(), float clipTime = 0.0f);
    void ShowClip(Scene& scene, const std::string& clip, float clipTime) { Show(scene, m_shown, clip, clipTime); }
    void GoHome(Scene& scene) { Show(scene, m_home); }
    void SetRest(Scene& scene, const std::string& clip, float time);
    void SetPartSolid(PhysicsWorld& physics, const std::string& name, bool solid);
    bool PartSolid(const std::string& name) const;
    // Out of sight altogether, or back
    void SetHidden(Scene& scene, bool hidden);
    // How wide it shades the ground from the sky, about a place (MeshRenderer::skyWidth)
    void SetSkyShade(Scene& scene, const glm::vec3& about, float width);
    bool Hidden() const { return m_hidden; }
    // Its parts whose names begin so, out of sight however it is shown after
    // Not to be seen yet, whatever else has it shown (MeshRenderer::held)
    void SetHeld(Scene& scene, bool held);
    void SetPartsHidden(Scene& scene, const std::string& prefix, bool hidden);

    // Its parts whose names begin so, this far down out of the rest when next shown (the feet of its legs)
    void SetDrop(const std::string& prefix, float metres) { SetMoved(prefix, glm::translate(glm::mat4(1.0f), {0.0f, -metres, 0.0f})); }
    // The same, moved any way in its own frame
    void SetMoved(const std::string& prefix, const glm::mat4& moved) { m_moved[prefix] = moved; }

    bool Built() const { return m_model != nullptr; }
    const CinePose& Home() const { return m_home; }
    const CinePose& Shown() const { return m_shown; }
    const ModelAsset* Model() const { return m_model.get(); }
    // A socket where the vehicle rests, in the world
    bool Socket(const std::string& name, CinePose& out) const;
    // The same, where it is shown now
    bool SocketShown(const std::string& name, CinePose& out) const;
    // Whether a point is aboard
    bool Aboard(const glm::vec3& point) const;
    // Whether a point is within it at all, where it is now
    bool Within(const glm::vec3& point, float margin) const;
    // The same of it standing at home, wherever it is shown
    bool WithinHome(const glm::vec3& point, float margin) const;
    const std::vector<BodyHandle>& Bodies() const { return m_bodies; }
    // The drawn piece of one of its parts, to press (a console) or to light (a screen)
    Entity Part(const std::string& name) const;
    // By its place in the model's list, for where several share a name
    Entity PartAt(size_t index) const { return m_merged || index >= m_parts.size() ? Entity{} : m_parts[index]; }
    // Drawn even inside a place not drawn (SceneRenderer::SetHiddenRegions)
    void SetNeverHidden(Scene& scene);
    // Drawn whole, its parts merged
    void SetMerged(bool merged) { m_merged = merged; }
    void SetFarVisible(Scene& scene);
    void SetOverGround(Scene& scene);
    // Part of the level as the lamps see it
    void SetLevel(Scene& scene);
    // Whether it is in the sun's far shadow map (MeshRenderer::castsFarShadow)
    void SetFarShadow(Scene& scene, bool cast);
    // How much it has been out in the weather (Material::weathering), on every part of it
    void SetWeathering(Scene& scene, float weathering);
    // The same for what hangs from one of its parts, or whose name begins so
    void SetWeatheringOf(Scene& scene, const std::string& name, float weathering);
    // What is on its glass carried along it (Material::slid)
    void SetSliding(Scene& scene, const glm::vec3& slid, const glm::vec3& slides);
    // Every part the model has in one colour, in another
    void Repaint(Scene& scene, const glm::vec3& from, const glm::vec3& to);
    // Its box, where it rests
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
    std::vector<std::pair<glm::vec3, glm::vec3>> m_painted; // each paint, and what it was last repainted
    std::vector<BodyHandle> m_bodies;
    std::vector<size_t> m_bodyParts;
    std::vector<Transform> m_bodyAt;           // and where it stands when solid
    std::vector<uint8_t> m_bodyOff;            // put out of the way (SetPartSolid)
    std::map<std::string, glm::mat4> m_moved;
    std::string m_restClip;
    float m_restTime = 0.0f;
    glm::vec3 m_lo{0.0f};
    glm::vec3 m_hi{0.0f};
};

} // namespace pred
