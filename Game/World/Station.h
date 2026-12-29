#pragma once

#include "Engine/Scene/Scene.h"
#include "Game/World/FacilityMap.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
struct AdriftPlan;

class MeshLibrary;

// A space station, worked out from its seed: a spine along z with everything else joined to it (models in stations.glb)
struct StationPlan
{
    enum class Form : uint8_t
    {
        Spine,  // long, its modules either side
        Cross,  // a second spine across the first
        Works,  // towers thick on wide plates
        Count
    };
    static const char* FormName(Form form);
    // Not a station at all but a ship left drifting, her frame's middle at nought
    std::shared_ptr<const AdriftPlan> ship;

    struct Piece
    {
        std::string model;
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};
    };
    // A box about what a piece fills, for keeping the pieces out of one another
    struct Room
    {
        glm::vec3 lo{0.0f};
        glm::vec3 hi{0.0f};
        int piece = -1;
    };

    // What of it people were in: its hubs, the ways between them and the modules on them, for StationInside
    struct Hub
    {
        glm::vec3 at{0.0f};
        int levels = 1; // nodes one on another there
        int piece = -1;
    };
    struct Link
    {
        int from = 0;
        int to = 0;
        int side = 0; // the way it runs out of `from`: +z, +x, -z, -x
        int stretches = 1;
        bool thin = false; // some of it only a tube in a frame
        std::vector<int> pieces;
    };
    enum class Module : uint8_t
    {
        Hab,
        HabLow,
        HabTall,
        HabSmall,
        Drum
    };
    struct Joined
    {
        int hub = 0;
        int side = 0;
        Module module = Module::Hab;
        int piece = -1;
    };

    Form form = Form::Spine;
    std::vector<Hub> hubs;
    std::vector<Link> links;
    std::vector<Joined> modules;
    int front = 0; // the hub its dock is on
    int dockPiece = -1;
    int dockRoom = -1; // in `filled`
    // From the middle of a hub to its sides
    static constexpr float kHubHalf = 8.3f;
    std::vector<Piece> pieces;
    std::vector<Room> filled;
    glm::vec3 lo{0.0f};
    glm::vec3 hi{0.0f};
    // The mouth of the shuttle's hangar: the middle of its sill, and the way out of it
    glm::vec3 dock{0.0f};
    glm::vec3 dockOut{0.0f, 0.0f, 1.0f};

    static StationPlan Make(uint32_t seed);
    static StationPlan Make(uint32_t seed, Form form);
    static StationPlan Drifting(std::shared_ptr<const AdriftPlan> ship);
    // Its pieces moved by millimetres so that no two have faces in one place
    void Unstick();
};

// One as it is seen
class StationOutside
{
public:
    void Build(Scene& scene, MeshLibrary& meshes, const StationPlan& plan, const Transform& where, bool lit);
    void Clear(Scene& scene);
    bool Built() const { return !m_parts.empty(); }
    // Some of its pieces seen or not, by their places in the plan
    void Show(Scene& scene, const std::vector<int>& pieces, bool shown);
    // Drawn even where nothing else is (SceneRenderer::SetHiddenRegions)
    void Regardless(Scene& scene, bool always);
    // Its windows and lamps lit or not
    void Light(Scene& scene, bool lit);
    // One lamp of it, and one of them burning on its own (0 to 1)
    struct LampOf
    {
        size_t part = 0;
        FacilityMap::Piece::Kind kind{};
        glm::vec3 at{0.0f};
    };
    const std::vector<LampOf>& Lamps() const { return m_lamps; }
    void Glow(Scene& scene, int lamp, float bright);
    // All of it somewhere else
    void Move(Scene& scene, const Transform& where);
    // Seen from any distance
    void SeenFar(Scene& scene);
    void SetHeld(Scene& scene, bool held);

private:
    std::vector<Entity> m_parts;
    std::vector<int> m_pieces; // which piece each is of
    std::vector<Transform> m_own; // and where in it
    std::vector<LampOf> m_lamps;
    // The same of a smaller ship's hull, which has materials of its own
    std::vector<std::pair<size_t, Material>> m_shellLamps;
    bool m_lit = true;
};
} // namespace pred
