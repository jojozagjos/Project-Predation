#pragma once

#include "Engine/Core/Math.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
// Wildlife: the world's own animals, Earth-like ones
class Wildlife
{
public:
    struct Setup
    {
        uint32_t seed = 0;
        std::string biome;
        bool air = true;   // birds only where there is air to fly in
        bool water = false; // fish only in liquid water
        glm::vec2 middle{0.0f};
        float size = 300.0f;
        std::function<float(float, float)> ground;
        // The ground, or the water lying over it: what birds fly over
        std::function<float(float, float)> top;
        // How deep a point is in the open water, and its surface there
        std::function<float(const glm::vec3&, float&)> depth;
    };

    // Made into the scene as the site is, and taken out with it
    void Build(Scene& scene, MeshLibrary& meshes, const Setup& setup);
    void Forget();
    std::vector<Entity> Entities() const;
    std::vector<MeshHandle> Meshes() const;
    struct Shot
    {
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
    };
    // One of them hit
    struct Struck
    {
        glm::vec3 at{0.0f};
        glm::vec3 way{0.0f, 0.0f, -1.0f};
        glm::vec3 colour{0.5f};
        float size = 0.2f;
        bool fish = false;
    };
    // Where everything is now: the birds by the campaign's clock, the fish swimming on their own. `threats`: what
    // fish keep off, each a place and how near it may come
    void Update(Scene& scene, MeshLibrary& meshes, double clock, float dt, const glm::vec3& eye, float daylight, float storm,
                const std::vector<Shot>& shots, const std::vector<glm::vec4>& threats = {});
    std::vector<Struck> TakeStruck();
    std::string Describe() const;
    // Where each flock is now (as last updated)
    const std::vector<glm::vec3>& FlockCentres() const { return m_centres; }
    bool BirdsOut() const { return m_out; }
    // One of a flock to call: what its kind sounds like, from where, and how frightened they are (0 to 1)
    struct Caller
    {
        const char* sound = nullptr;
        glm::vec3 at{0.0f};
        float fright = 0.0f;
    };
    std::optional<Caller> CallFrom(size_t flock, float pick) const;
    // Where each bird of a flock, and each fish of a school, is drawn
    std::vector<glm::vec3> BirdsOf(size_t flock) const;
    std::vector<glm::vec3> FishOf(size_t school) const;
    // Which way a fish going so points, never far off level, from the way it pointed
    static glm::vec3 FishWay(const glm::vec3& velocity, const glm::vec3& was);
    size_t Schools() const { return m_schools.size(); }
    glm::ivec3 SchoolOf(size_t school) const { return m_schools[school].cell; }
    // One of each kind as it is made, to be looked at
    static std::vector<std::pair<std::string, MeshData>> Shapes();
    static Material Coat();

private:
    enum class Kind : uint8_t
    {
        Gull,
        Crow,
        Finch,
        Hawk
    };
    struct Bird
    {
        glm::vec3 offset{0.0f};
        float beat = 0.0f;
        glm::vec3 at{0.0f};
        // How it bursts out of the flock when frightened, and how soon after the rest
        glm::vec3 burst{0.0f};
        float late = 0.0f;
        // Shot: falling, then lying where it fell
        bool shot = false;
        bool down = false;
        glm::vec3 velocity{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 spin{0.0f};
    };
    struct Flock
    {
        Kind kind = Kind::Crow;
        glm::vec2 home{0.0f};
        float radius = 60.0f;
        float height = 30.0f;
        float speed = 9.0f;
        float phase = 0.0f;
        float spread = 8.0f;
        float wingspan = 1.0f;
        glm::vec3 dark{0.1f};
        glm::vec3 light{0.2f};
        std::vector<Bird> birds;
        float scare = 0.0f;
        glm::vec3 away{1.0f, 0.0f, 0.0f};
        // How far it has got away (0 to 1), how fast it goes, and which way
        float fled = 0.0f;
        float fledSpeed = 0.0f;
        glm::vec3 fledWay{1.0f, 0.0f, 0.0f};
        glm::vec3 centre{0.0f};
        float yaw = 0.0f;
    };
    struct Swimmer
    {
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 way{0.0f, 0.0f, -1.0f};
        glm::vec3 slot{0.0f};
        float beat = 0.0f;
        float size = 0.3f;
        float fear = 0.0f;
        float floor = -1.0e9f;
        float dead = -1.0f; // how long since, or under nought alive
    };
    struct School
    {
        glm::ivec3 cell{0};
        glm::vec3 home{0.0f};
        float radius = 3.0f;
        float speed = 0.6f;
        float along = 0.0f;
        float surface = 0.0f;
        int kind = 0;
        glm::vec3 dark{0.2f};
        glm::vec3 light{0.7f};
        std::vector<Swimmer> fish;
    };

    void UpdateBirds(MeshLibrary& meshes, double clock, float dt, float daylight, float storm, const std::vector<Shot>& shots);
    void UpdateFish(MeshLibrary& meshes, float dt, const glm::vec3& eye, const std::vector<Shot>& shots, const std::vector<glm::vec4>& threats);
    void MakeSchools(const glm::vec3& eye);

    Setup m_setup;
    std::vector<Flock> m_flocks;
    std::vector<glm::vec3> m_centres;
    bool m_out = false;
    int m_birdCount = 0;
    MeshHandle m_birdMesh;
    Entity m_birdEntity;
    std::vector<MeshVertex> m_birdVertices;
    MeshHandle m_fishMesh;
    Entity m_fishEntity;
    std::vector<MeshVertex> m_fishVertices;
    std::vector<School> m_schools;
    std::vector<Struck> m_struck;
    int m_frame = 0;
};

} // namespace pred
