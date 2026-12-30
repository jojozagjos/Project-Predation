#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace pred
{

// A sheet of glass broken: shot, a hole with cracks out from it, the rest held by the frame; burst, all of it comes down
class PaneBreak
{
public:
    struct Sheet
    {
        glm::vec3 centre{0.0f};
        glm::vec2 size{1.0f}; // across, and up
        glm::vec3 through{0.0f, 0.0f, 1.0f}; // the way it was struck
        Material glass;
        float floorNear = 0.0f; // the ground on the side it was struck from
        float floorFar = 0.0f;
    };
    // A piece of it come down
    struct Landing
    {
        glm::vec3 at{0.0f};
        float across = 0.1f;
    };

    // Struck at `at`; `burst` for something coming through it, not a round
    PaneBreak(Scene& scene, MeshLibrary& meshes, const Sheet& sheet, const glm::vec3& at, float hard, bool burst, uint32_t seed);
    ~PaneBreak();
    PaneBreak(const PaneBreak&) = delete;
    PaneBreak& operator=(const PaneBreak&) = delete;

    // False once all of it that is coming down has
    bool Update(float dt, float gravity, std::vector<Landing>& landed);

    // What still stands in the frame let go
    bool Standing() const;
    // How much of the sheet that is, 0 to 1
    float StandingShare() const;
    void LetGo();
    // What stands where a round goes through knocked out of it, and where that was; nothing for a miss
    std::optional<glm::vec3> Shot(const glm::vec3& from, const glm::vec3& to);

    int PieceCount() const { return static_cast<int>(m_pieces.size()); }

    // The sheet cracked from `struck` into pieces that fill it, about its middle
    static std::vector<std::vector<glm::vec2>> Pieces(const glm::vec2& half, const glm::vec2& struck, uint32_t seed);

private:
    struct Piece
    {
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 spin{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        float reach = 0.1f; // from its middle to its furthest corner
        float falls = 0.0f; // when it lets go
        bool down = false;
        bool stays = false; // held by the frame
        bool framed = false; // right at the edge of the sheet
        float area = 0.0f;
        std::vector<size_t> beside; // the pieces along its sides
        size_t chip = 0; // its first, and how many
        size_t chips = 0;
    };
    // What a piece smashes into where it comes down
    struct Chip
    {
        glm::vec3 off{0.0f}; // from the piece's middle
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 spin{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat lies{1.0f, 0.0f, 0.0f, 0.0f};
        float floor = 0.0f;
        float settling = 0.0f;
        uint32_t face = 0; // its first corner in each mesh, and how many
        uint32_t faces = 0;
        uint32_t edge = 0;
        uint32_t edges = 0;
    };
    // Lets go whatever no longer reaches the frame through its neighbours
    void DropLoose();
    void Smash(const Piece& piece, float floor);
    bool Tumble(Chip& chip, float dt, float gravity) const;
    void Pose();

    Scene& m_scene;
    MeshLibrary& m_meshes;
    Sheet m_sheet;
    std::vector<Piece> m_pieces;
    std::vector<Chip> m_chips;
    uint32_t m_shaken = 1;
    MeshData m_faces;
    MeshData m_edges;
    std::vector<MeshVertex> m_posed;
    MeshHandle m_faceMesh;
    MeshHandle m_edgeMesh;
    Entity m_faceEntity;
    Entity m_edgeEntity;
    float m_age = 0.0f;
};

} // namespace pred
