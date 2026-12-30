#pragma once

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
// What kind of lamp it is, which decides its colour, how far it reaches and which way it shines
enum class LightKind : uint8_t
{
    Ceiling,   // a strip light under a ceiling
    Wall,      // a caged lamp on a wall
    Emergency, // a red lamp on its own battery
    Flood,     // a floodlight on a pole or a roof
    Area,
};

// How it is behaving
enum class LightMood : uint8_t
{
    Steady,
    Flicker, // on, with a dip now and then
    Failing,
    Dead,    // off; the fitting is there and nothing more
    Pulse,
};

const char* LightKindName(LightKind kind);
const char* LightMoodName(LightMood mood);

// The lights that belong to a place
class WorldObjects;

class LevelLights
{
public:
    struct Light
    {
        LightKind kind = LightKind::Ceiling;
        LightMood mood = LightMood::Steady;
        glm::vec3 position{0.0f};
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
        glm::vec3 color{1.0f};
        float intensity = 8.0f;
        float range = 9.0f;
        float innerAngle = 180.0f;
        float outerAngle = 180.0f;
        float sourceRadius = 0.4f;
        float bounce = 0.05f; // see PunctualLight
        int circuit = 0;
        uint32_t seed = 0;
        Entity fitting;        // the part of it that glows
        Entity housing;
        glm::vec3 glow{0.0f}; // the fitting's own light when fully lit
        float level = 1.0f;   // how lit it is this moment, 0 to 1
        float turned = 1.0f;  // see TurnDown
        float battery = 0.0f; // how much of itself it gives with its circuit off
        // The room it lights and nothing outside it
        bool bounded = false;
        glm::vec3 boundsMin{0.0f};
        glm::vec3 boundsMax{0.0f};
        // A lamp's light through a doorway (see AddSpill)
        bool spill = false;
        // The lamp this stands in for part of, or -1 for a lamp of its own
        int parent = -1;
        glm::vec3 doorway{0.0f};
        int door = -2;
        float gate = 1.0f;
        // Moved since it was put up (a vehicle's lamp)
        bool moving = false;
    };

    // A light and its fitting
    int Add(Scene& scene, MeshLibrary& meshes, LightKind kind, LightMood mood, const glm::vec3& at,
            const glm::vec3& direction, int circuit = 0, uint32_t seed = 0, float range = 0.0f);
    // A light with no fitting of its own and its look given
    int AddLamp(const glm::vec3& at, const glm::vec3& direction, const glm::vec3& colour, float intensity, float range, float inner,
                float outer, int circuit = 0);
    // A lamp from AddLamp made another
    void Retune(int index, const glm::vec3& at, const glm::vec3& direction, const glm::vec3& colour, float intensity, float range, float inner,
                float outer, int circuit);
    // Only how bright a light is, changed
    void SetIntensity(int index, float intensity);
    // Its light and its fitting turned down to a share of themselves
    void TurnDown(int index, float share);
    // A lamp from Add moved to be another one of its kind
    void Refit(Scene& scene, int index, const glm::vec3& at, const glm::vec3& direction, float range, int circuit, float yaw = 0.0f);
    void Park(Scene& scene, int index, int circuit);
    void Clear(Scene& scene);
    // Every light from `first` on, taken away
    void RemoveFrom(Scene& scene, size_t first);
    // Keeps a light to the room it is in
    // So many times as strong as its kind is
    void Brighten(int light, float times) { m_lights[static_cast<size_t>(light)].intensity *= times; }
    // Lit so much with its circuit off, off a battery of its own
    void OnBattery(int light, float share) { m_lights[static_cast<size_t>(light)].battery = share; }
    void Bound(int index, const glm::vec3& min, const glm::vec3& max);
    // Every light from `first` on, so much of it bounced about its room
    void Soften(size_t first, float bounce)
    {
        for (size_t i = first; i < m_lights.size(); ++i)
        {
            m_lights[i].bounce = bounce;
        }
    }
    // How much bigger than asked every box is made (see Bound)
    void SetBoundsMargin(float margin) { m_boundsMargin = margin; }
    // The light of `source` coming through a doorway
    int AddSpill(int source, const glm::vec3& at, const glm::vec3& direction, const glm::vec3& min, const glm::vec3& max,
                 float share = 0.45f);
    size_t Count() const { return m_lights.size(); }

    // Each doorway's light let through as far as its door is open
    void UpdateDoorways(const WorldObjects& world);
    // Another light exactly like the source, with no fitting, lighting a different box
    int AddCopy(int source, const glm::vec3& min, const glm::vec3& max);
    // Moves a light and its fitting
    void Place(Scene& scene, int index, const glm::vec3& at, const glm::vec3& direction);
    // Changed whenever lights are taken away
    uint32_t Generation() const { return m_generation; }
    void SetPowered(int circuit, bool powered);
    bool Powered(int circuit) const;
    // Every light on these circuits out, its battery with it: where they hang is not there
    void SetAway(int from, int to)
    {
        m_awayFrom = from;
        m_awayTo = to;
    }

    // Flicker, failure and power, applied
    void Update(Scene& scene, float time);
    // Every light lit at all, as the renderer wants them
    void Gather(std::vector<PunctualLight>& out) const;
    // All of them a little dimmer for a moment, whatever their power
    void SetDim(float dim) { m_dim = dim; }
    // Failing lamps held steady instead, for whoever wants no flashing
    void SetCalm(bool calm) { m_calm = calm; }
    // Where something is about that troubles the lamps
    void Disturb(std::vector<glm::vec3> near, float radius)
    {
        m_disturb = std::move(near);
        m_disturbRadius = radius;
    }

    const std::vector<Light>& Lights() const { return m_lights; }

    // How lit a light of this mood and seed is at a moment, 0 to 1
    static float MoodLevel(LightMood mood, uint32_t seed, float time);

private:
    std::vector<Light> m_lights;
    std::vector<int> m_unpowered;
    int m_awayFrom = 0;
    int m_awayTo = 0;
    size_t m_doorsSeen = static_cast<size_t>(-1);
    float m_boundsMargin = 0.05f;
    uint32_t m_generation = 1;
    float m_dim = 1.0f;
    bool m_calm = false;
    std::vector<glm::vec3> m_disturb;
    float m_disturbRadius = 0.0f;
    MeshHandle m_fittingMeshes[5] = {};
    MeshHandle m_housingMeshes[5] = {};
};

} // namespace pred
