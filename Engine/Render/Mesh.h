#pragma once

#include "Engine/Core/Math.h"
#include "Engine/Render/MeshLevels.h"

#include <bgfx/bgfx.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
// CPU-side geometry, before upload
struct MeshData
{
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;

    void Clear();
    AABB ComputeBounds() const;
    // Averages face normals into vertices
    void RecalculateNormals();
    // Appends another mesh, offsetting its indices
    void Append(const MeshData& other, const glm::mat4& transform);

    size_t TriangleCount() const { return indices.size() / 3; }
};

// GPU geometry
struct Mesh
{
    bgfx::VertexBufferHandle vertexBuffer = BGFX_INVALID_HANDLE;
    // Instead of the one above, for a mesh whose vertices are rewritten every frame
    bgfx::DynamicVertexBufferHandle dynamicVertexBuffer = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle indexBuffer = BGFX_INVALID_HANDLE;
    // Where each vertex is at rest, for a skin laid on it (CreateSkinned)
    bgfx::VertexBufferHandle restBuffer = BGFX_INVALID_HANDLE;
    uint32_t indexCount = 0;
    uint32_t vertexCount = 0;
    AABB bounds;
    std::string name;
    // Enough of the geometry to tell whether a second upload under the same name is the same mesh
    size_t fingerprint = 0;
    // How many have asked for it and not given it back (Release)
    uint32_t owners = 0;
    // Which upload this is, for what is made of it later
    uint64_t serial = 0;
    // For further off, once they are made (MeshLevels), after its own indices in the one buffer. Their vertices, when
    // they are not over the mesh's
    bgfx::VertexBufferHandle levelVertices = BGFX_INVALID_HANDLE;
    std::array<MeshLevel, MeshLevels::kMost> levels;
    int levelCount = 0;
    // By the renderer, once at least (SceneRenderer::FirstDraw)
    mutable bool drawn = false;

    bool IsDynamic() const { return bgfx::isValid(dynamicVertexBuffer); }
    // The coarsest that is out by no more than this, 0 for the mesh itself and 1 for the first of its levels
    int LevelWithin(float error) const;
    uint32_t TrianglesAt(int level) const { return (level > 0 ? levels[static_cast<size_t>(level - 1)].count : indexCount) / 3; }
    // What is drawn of it at that level, its vertices and their order
    void Bind(int level = 0) const;
    bool IsValid() const
    {
        return (bgfx::isValid(vertexBuffer) || bgfx::isValid(dynamicVertexBuffer)) && bgfx::isValid(indexBuffer);
    }
};

struct MeshHandle
{
    static constexpr uint16_t kInvalid = 0xffff;
    uint16_t index = kInvalid;
    // Which mesh in that slot, a slot given back being used again
    uint16_t generation = 0;

    bool IsValid() const { return index != kInvalid; }
    bool operator==(const MeshHandle& other) const = default;
};

// Enough of a mesh to tell whether a second upload under the same name is the same mesh
size_t MeshFingerprintForTesting(const MeshData& data);

// Owns every uploaded mesh for the lifetime of the renderer
class MeshLibrary
{
public:
    ~MeshLibrary();

    // `cards` for one of flat cards cut out by their picture, leaves and grass
    MeshHandle Upload(const MeshData& data, std::string name, bool cards = false);
    // No graphics card behind it
    void SetHeadless(bool headless) { m_headless = headless; }
    // New geometry for a mesh that already exists, always
    MeshHandle Replace(MeshHandle handle, const MeshData& data);
    // A mesh whose vertices change every frame
    MeshHandle CreateDynamic(const MeshData& data, std::string name);
    // The same, keeping the shape it is given as its rest
    MeshHandle CreateSkinned(const MeshData& data, std::string name);
    bool UpdateDynamic(MeshHandle handle, const std::vector<MeshVertex>& vertices, const AABB& bounds) { return UpdateDynamic(handle, vertices.data(), vertices.size(), bounds); }
    bool UpdateDynamic(MeshHandle handle, const MeshVertex* vertices, size_t count, const AABB& bounds);
    // Gives a mesh back
    void Release(MeshHandle handle);
    const Mesh* Get(MeshHandle handle) const;
    size_t Count() const { return m_meshes.size(); }
    // The most buffers held at once since last asked, of vertices and of indices, those given back this frame with them
    std::pair<uint32_t, uint32_t> MostBuffers() { return std::exchange(m_most, {}); }
    // Those a simpler version is still to be made of
    size_t LevelsWaiting() const { return m_levels.Waiting(); }
    const std::vector<Mesh>& All() const { return m_meshes; }

    // Puts what the thread has made of them since on the card, a little a frame
    void TakeLevels();

    void Shutdown();

private:
    std::vector<Mesh> m_meshes;
    MeshLevelMaker m_levels;
    std::unordered_map<uint64_t, uint16_t> m_wanted; // whose levels are being made, by serial
    uint64_t m_serial = 0;
    // Uploads are keyed by name
    std::unordered_map<std::string, uint16_t> m_byName;
    // Slots given back by Release, taken again before the list grows
    std::vector<uint16_t> m_free;
    // How many meshes each slot has had before the one in it
    std::vector<uint16_t> m_generations;
    MeshHandle HandleOf(uint16_t index) const { return MeshHandle{index, m_generations[index]}; }
    // Whether what it was given for is still there
    bool Held(MeshHandle handle) const { return handle.IsValid() && handle.index < m_meshes.size() && m_generations[handle.index] == handle.generation; }
    // A mesh put in a slot given back, or a new one at the end
    uint16_t Place(Mesh&& mesh);
    // A slot's buffers destroyed and the slot given back, whoever else held it
    void Free(uint16_t index);
    bool m_headless = false;
    std::pair<uint32_t, uint32_t> m_most{};
};

} // namespace pred
