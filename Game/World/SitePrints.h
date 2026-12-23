#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/FacilityLayout.h"

#include <glm/vec2.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
// One building's own pages, notes, boards and screens, written and drawn from what is in it, in place of the ones the models carry
// (Surfaces::Prints)
class SitePrints
{
public:
    explicit SitePrints(const FacilityLayout& layout);

    // Counts what a model's printed part will want. `seed` says which of the building's pages it gets, `board` the fitting it hangs on
    void Want(const MeshData& mesh, uint32_t seed, int board = -1);
    // Finds everything wanted its place, with nothing more wanted after
    void Settle();
    // How big the sheet is, nothing when nothing was wanted
    glm::ivec2 Size() const { return m_size; }
    // Splits a printed part: what stays on the models' own sheet, and what is on the building's
    void Split(const MeshData& mesh, uint32_t seed, int board, MeshData& kept, MeshData& own) const;
    // The sheet drawn
    ImageData Draw() const;

private:
    enum class Group : uint8_t
    {
        Page,
        Note,
        Screen,
        Whiteboard,
        Wallscreen,
        Plan,
        Spine
    };
    using Cell = std::pair<Group, int>;

public:
    // What of the models' sheet holds a point of it, or null
    struct Source
    {
        Group group;
        int order; // which of its group it is
        glm::vec2 lo;
        glm::vec2 hi;
    };
    static const std::vector<Source>& Sources();
    static const Source* At(const glm::vec2& uv);

private:
    Cell Pick(const Source& source, uint32_t seed, int board) const;
    static glm::ivec2 CellSize(Group group);

    FacilityLayout m_layout;
    std::map<Cell, glm::ivec2> m_cells;
    glm::ivec2 m_size{0};
};

} // namespace pred
