#include "Engine/Render/Mesh.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"

#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <cstring>

namespace pred
{
namespace
{
bgfx::VertexLayout g_meshLayout;
bool g_meshLayoutInitialized = false;
} // namespace

void MeshVertex::InitLayout()
{
    if (g_meshLayoutInitialized)
    {
        return;
    }
    g_meshLayout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    g_meshLayoutInitialized = true;
}

const bgfx::VertexLayout& MeshVertex::Layout()
{
    InitLayout();
    return g_meshLayout;
}

void MeshData::Clear()
{
    vertices.clear();
    indices.clear();
}

AABB MeshData::ComputeBounds() const
{
    AABB bounds;
    for (const MeshVertex& vertex : vertices)
    {
        bounds.Expand(vertex.position);
    }
    return bounds;
}

void MeshData::RecalculateNormals()
{
    for (MeshVertex& vertex : vertices)
    {
        vertex.normal = glm::vec3(0.0f);
    }
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const uint32_t i0 = indices[i];
        const uint32_t i1 = indices[i + 1];
        const uint32_t i2 = indices[i + 2];
        if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
        {
            continue;
        }
        const glm::vec3& p0 = vertices[i0].position;
        const glm::vec3& p1 = vertices[i1].position;
        const glm::vec3& p2 = vertices[i2].position;
        // Unnormalized cross product weights each face by its area
        const glm::vec3 faceNormal = glm::cross(p1 - p0, p2 - p0);
        vertices[i0].normal += faceNormal;
        vertices[i1].normal += faceNormal;
        vertices[i2].normal += faceNormal;
    }
    for (MeshVertex& vertex : vertices)
    {
        const float length = glm::length(vertex.normal);
        vertex.normal = length > 1e-8f ? vertex.normal / length : glm::vec3(0.0f, 1.0f, 0.0f);
    }
}

void MeshData::Append(const MeshData& other, const glm::mat4& transform)
{
    const auto baseIndex = static_cast<uint32_t>(vertices.size());
    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(transform)));

    // Room grown by half again at least
    const auto grow = [](auto& list, size_t needed)
    {
        if (list.capacity() < needed)
        {
            list.reserve(std::max(needed, list.capacity() + list.capacity() / 2));
        }
    };
    grow(vertices, vertices.size() + other.vertices.size());
    for (const MeshVertex& source : other.vertices)
    {
        MeshVertex vertex = source;
        vertex.position = glm::vec3(transform * glm::vec4(source.position, 1.0f));
        vertex.normal = glm::normalize(normalMatrix * source.normal);
        vertices.push_back(vertex);
    }

    grow(indices, indices.size() + other.indices.size());
    for (const uint32_t index : other.indices)
    {
        indices.push_back(index + baseIndex);
    }
}

int Mesh::LevelWithin(float error) const
{
    int level = 0;
    while (level < levelCount && levels[static_cast<size_t>(level)].error <= error)
    {
        ++level;
    }
    return level;
}

void Mesh::Bind(int level) const
{
    if (IsDynamic())
    {
        bgfx::setVertexBuffer(0, dynamicVertexBuffer);
    }
    else
    {
        bgfx::setVertexBuffer(0, level > 0 && bgfx::isValid(levelVertices) ? levelVertices : vertexBuffer);
    }
    if (level > 0)
    {
        const MeshLevel& run = levels[static_cast<size_t>(level - 1)];
        bgfx::setIndexBuffer(indexBuffer, run.first, run.count);
        return;
    }
    bgfx::setIndexBuffer(indexBuffer, 0, indexCount);
}

MeshLibrary::~MeshLibrary()
{
    Shutdown();
}

namespace
{
// Enough of a mesh to tell whether it is the same one as last time
size_t MeshFingerprintImpl(const MeshData& data)
{
    const AABB bounds = data.ComputeBounds();
    size_t hash = data.vertices.size() * 1000003ull + data.indices.size();
    const auto mix = [&hash](float value)
    {
        hash ^= static_cast<size_t>(static_cast<long long>(value * 100000.0f)) + 0x9e3779b97f4a7c15ull +
                (hash << 6) + (hash >> 2);
    };
    for (int axis = 0; axis < 3; ++axis)
    {
        mix(bounds.min[axis]);
        mix(bounds.max[axis]);
    }
    return hash;
}

} // namespace

size_t MeshFingerprintForTesting(const MeshData& data)
{
    return MeshFingerprintImpl(data);
}

MeshHandle MeshLibrary::Upload(const MeshData& data, std::string name, bool cards)
{
    LoadingRest();
    if (data.vertices.empty() || data.indices.empty())
    {
        PRED_LOG_ERROR(Render, "Mesh '{}' has no geometry ({} vertices, {} indices)", name,
                       data.vertices.size(), data.indices.size());
        return MeshHandle{};
    }

    // Worked out on another thread where it is big, the game kept going meanwhile
    struct Known
    {
        size_t fingerprint = 0;
        AABB bounds;
        std::vector<MeshVertex> vertices;
    };
    const auto know = [&data, cards, headless = m_headless]
    {
        Known known{MeshFingerprintImpl(data), data.ComputeBounds(), {}};
        if (!cards && !headless && data.indices.size() / 3 >= MeshLevels::kFewestTriangles)
        {
            known.vertices = data.vertices;
        }
        return known;
    };
    Known known = LoadingSliced() && data.vertices.size() > 20000 ? LoadingAside(know) : know();
    const size_t fingerprint = known.fingerprint;
    // Whoever asks has it until they give it back (Mesh::owners)
    uint32_t owners = 1;
    if (const auto found = m_byName.find(name); found != m_byName.end())
    {
        Mesh& existing = m_meshes[found->second];
        owners = existing.owners + 1;
        if (existing.fingerprint == fingerprint && existing.IsValid())
        {
            existing.owners = owners;
            return HandleOf(found->second);
        }
        // Same name, different geometry
        if (bgfx::isValid(existing.vertexBuffer))
        {
            bgfx::destroy(existing.vertexBuffer);
        }
        if (bgfx::isValid(existing.indexBuffer))
        {
            bgfx::destroy(existing.indexBuffer);
        }
        if (bgfx::isValid(existing.levelVertices))
        {
            bgfx::destroy(existing.levelVertices);
        }
        if (m_wanted.erase(existing.serial) > 0)
        {
            m_levels.Drop(existing.serial);
        }
        existing = Mesh{};
    }

    if (m_free.empty() && m_meshes.size() >= MeshHandle::kInvalid)
    {
        PRED_LOG_ERROR(Render, "Mesh library is full, cannot upload '{}'", name);
        return MeshHandle{};
    }

    if (m_headless)
    {
        // A record with no buffers
        Mesh record;
        record.bounds = known.bounds;
        record.vertexCount = static_cast<uint32_t>(data.vertices.size());
        record.indexCount = static_cast<uint32_t>(data.indices.size());
        record.fingerprint = fingerprint;
        record.owners = owners;
        record.name = name;
        if (const auto found = m_byName.find(name); found != m_byName.end())
        {
            m_meshes[found->second] = std::move(record);
            return HandleOf(found->second);
        }
        const uint16_t index = Place(std::move(record));
        m_byName.emplace(name, index);
        return HandleOf(index);
    }

    const bgfx::Memory* vertexMemory =
        bgfx::copy(data.vertices.data(), static_cast<uint32_t>(data.vertices.size() * sizeof(MeshVertex)));
    const bgfx::Memory* indexMemory =
        bgfx::copy(data.indices.data(), static_cast<uint32_t>(data.indices.size() * sizeof(uint32_t)));

    Mesh mesh;
    mesh.vertexBuffer = bgfx::createVertexBuffer(vertexMemory, MeshVertex::Layout());
    mesh.indexBuffer = bgfx::createIndexBuffer(indexMemory, BGFX_BUFFER_INDEX32);
    mesh.indexCount = static_cast<uint32_t>(data.indices.size());
    mesh.vertexCount = static_cast<uint32_t>(data.vertices.size());
    mesh.bounds = known.bounds;
    mesh.name = std::move(name);

    if (!mesh.IsValid())
    {
        // With how many buffers bgfx holds and how many it can
        const bgfx::Stats* stats = bgfx::getStats();
        const bgfx::Caps* caps = bgfx::getCaps();
        PRED_LOG_ERROR(Render, "bgfx rejected buffers for mesh '{}' (vertex buffers {} of {}, index buffers {} of {})", mesh.name, stats->numVertexBuffers,
                       caps->limits.maxVertexBuffers, stats->numIndexBuffers, caps->limits.maxIndexBuffers);
        if (bgfx::isValid(mesh.vertexBuffer))
        {
            bgfx::destroy(mesh.vertexBuffer);
        }
        if (bgfx::isValid(mesh.indexBuffer))
        {
            bgfx::destroy(mesh.indexBuffer);
        }
        return MeshHandle{};
    }

    bgfx::setName(mesh.vertexBuffer, mesh.name.c_str());
    if (const bgfx::Stats* stats = bgfx::getStats(); stats != nullptr)
    {
        m_most = {std::max<uint32_t>(m_most.first, stats->numVertexBuffers), std::max<uint32_t>(m_most.second, stats->numIndexBuffers)};
    }
    mesh.fingerprint = fingerprint;
    mesh.owners = owners;
    mesh.serial = ++m_serial;
    const uint64_t serial = mesh.serial;
    const bool leveled = mesh.indexCount / 3 >= MeshLevels::kFewestTriangles;
    const auto want = [&](uint16_t index)
    {
        if (!leveled)
        {
            return;
        }
        m_wanted[serial] = index;
        if (cards)
        {
            m_levels.WantCards(serial, data.vertices, data.indices);
            return;
        }
        m_levels.Want(serial, std::move(known.vertices), data.indices);
    };
    PRED_LOG_DEBUG(Render, "Uploaded mesh '{}': {} vertices, {} triangles", mesh.name, mesh.vertexCount,
                   mesh.indexCount / 3);

    // Back into the slot the name already had, when it had one
    if (const auto found = m_byName.find(mesh.name); found != m_byName.end())
    {
        const uint16_t index = found->second;
        m_meshes[index] = std::move(mesh);
        want(index);
        return HandleOf(index);
    }

    const std::string named = mesh.name;
    const uint16_t handleIndex = Place(std::move(mesh));
    m_byName.emplace(named, handleIndex);
    want(handleIndex);
    return HandleOf(handleIndex);
}

uint16_t MeshLibrary::Place(Mesh&& mesh)
{
    if (!m_free.empty())
    {
        const uint16_t index = m_free.back();
        m_free.pop_back();
        m_meshes[index] = std::move(mesh);
        return index;
    }
    const auto index = static_cast<uint16_t>(m_meshes.size());
    m_meshes.push_back(std::move(mesh));
    m_generations.push_back(0);
    return index;
}

MeshHandle MeshLibrary::Replace(MeshHandle handle, const MeshData& data)
{
    if (!Held(handle))
    {
        return MeshHandle{};
    }
    Mesh& existing = m_meshes[handle.index];
    existing.fingerprint = MeshFingerprintImpl(data) ^ 1u;
    // New geometry for the same owners
    const uint32_t owners = existing.owners;
    const MeshHandle replaced = Upload(data, existing.name);
    if (replaced.IsValid())
    {
        m_meshes[replaced.index].owners = std::max(owners, 1u);
    }
    return replaced;
}

MeshHandle MeshLibrary::CreateDynamic(const MeshData& data, std::string name)
{
    if (data.vertices.empty() || data.indices.empty())
    {
        PRED_LOG_ERROR(Render, "Dynamic mesh '{}' has no geometry", name);
        return MeshHandle{};
    }
    if (const auto found = m_byName.find(name); found != m_byName.end())
    {
        Free(found->second);
    }

    Mesh mesh;
    mesh.indexCount = static_cast<uint32_t>(data.indices.size());
    mesh.vertexCount = static_cast<uint32_t>(data.vertices.size());
    mesh.bounds = data.ComputeBounds();
    mesh.name = name;
    mesh.fingerprint = MeshFingerprintImpl(data);
    mesh.owners = 1;
    if (!m_headless)
    {
        const bgfx::Memory* vertexMemory =
            bgfx::copy(data.vertices.data(), static_cast<uint32_t>(data.vertices.size() * sizeof(MeshVertex)));
        const bgfx::Memory* indexMemory =
            bgfx::copy(data.indices.data(), static_cast<uint32_t>(data.indices.size() * sizeof(uint32_t)));
        mesh.dynamicVertexBuffer = bgfx::createDynamicVertexBuffer(vertexMemory, MeshVertex::Layout());
        mesh.indexBuffer = bgfx::createIndexBuffer(indexMemory, BGFX_BUFFER_INDEX32);
        if (!mesh.IsValid())
        {
            PRED_LOG_ERROR(Render, "bgfx rejected buffers for dynamic mesh '{}'", name);
            if (bgfx::isValid(mesh.dynamicVertexBuffer))
            {
                bgfx::destroy(mesh.dynamicVertexBuffer);
            }
            if (bgfx::isValid(mesh.indexBuffer))
            {
                bgfx::destroy(mesh.indexBuffer);
            }
            return MeshHandle{};
        }
    }

    if (m_free.empty() && m_meshes.size() >= MeshHandle::kInvalid)
    {
        PRED_LOG_ERROR(Render, "Mesh library is full, cannot make '{}'", name);
        if (bgfx::isValid(mesh.dynamicVertexBuffer))
        {
            bgfx::destroy(mesh.dynamicVertexBuffer);
        }
        if (bgfx::isValid(mesh.indexBuffer))
        {
            bgfx::destroy(mesh.indexBuffer);
        }
        return MeshHandle{};
    }
    const uint16_t index = Place(std::move(mesh));
    m_byName[name] = index;
    return HandleOf(index);
}

MeshHandle MeshLibrary::CreateSkinned(const MeshData& data, std::string name)
{
    const MeshHandle handle = CreateDynamic(data, std::move(name));
    if (!handle.IsValid() || m_headless)
    {
        return handle;
    }
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::TexCoord1, 3, bgfx::AttribType::Float).add(bgfx::Attrib::TexCoord2, 3, bgfx::AttribType::Float).end();
    std::vector<glm::vec3> rest;
    rest.reserve(data.vertices.size() * 2);
    for (const MeshVertex& vertex : data.vertices)
    {
        rest.push_back(vertex.position);
        rest.push_back(vertex.normal);
    }
    m_meshes[handle.index].restBuffer = bgfx::createVertexBuffer(bgfx::copy(rest.data(), static_cast<uint32_t>(rest.size() * sizeof(glm::vec3))), layout);
    return handle;
}

bool MeshLibrary::UpdateDynamic(MeshHandle handle, const MeshVertex* vertices, size_t count, const AABB& bounds)
{
    if (!Held(handle))
    {
        return false;
    }
    Mesh& mesh = m_meshes[handle.index];
    if (count != mesh.vertexCount)
    {
        return false;
    }
    mesh.bounds = bounds;
    if (m_headless)
    {
        return true;
    }
    if (!mesh.IsDynamic())
    {
        return false;
    }
    bgfx::update(mesh.dynamicVertexBuffer, 0,
                 bgfx::copy(vertices, static_cast<uint32_t>(count * sizeof(MeshVertex))));
    return true;
}

void MeshLibrary::Release(MeshHandle handle)
{
    if (!Held(handle))
    {
        if (handle.IsValid() && handle.index < m_meshes.size())
        {
            PRED_LOG_DEBUG(Render, "A mesh given back twice; '{}' is in its place now", m_meshes[handle.index].name);
        }
        return;
    }
    // Gone already, or still somebody else's as well
    Mesh& mesh = m_meshes[handle.index];
    if (mesh.owners == 0)
    {
        return;
    }
    if (mesh.owners > 1)
    {
        --mesh.owners;
        return;
    }
    // The last of them
    Free(handle.index);
}

void MeshLibrary::Free(uint16_t index)
{
    Mesh& mesh = m_meshes[index];
    if (mesh.owners == 0)
    {
        return;
    }
    if (bgfx::isValid(mesh.vertexBuffer))
    {
        bgfx::destroy(mesh.vertexBuffer);
    }
    if (bgfx::isValid(mesh.dynamicVertexBuffer))
    {
        bgfx::destroy(mesh.dynamicVertexBuffer);
    }
    if (bgfx::isValid(mesh.indexBuffer))
    {
        bgfx::destroy(mesh.indexBuffer);
    }
    if (bgfx::isValid(mesh.restBuffer))
    {
        bgfx::destroy(mesh.restBuffer);
    }
    if (bgfx::isValid(mesh.levelVertices))
    {
        bgfx::destroy(mesh.levelVertices);
    }
    if (m_wanted.erase(mesh.serial) > 0)
    {
        m_levels.Drop(mesh.serial);
    }
    if (const auto found = m_byName.find(mesh.name); found != m_byName.end() && found->second == index)
    {
        m_byName.erase(found);
    }
    mesh = Mesh{};
    ++m_generations[index];
    m_free.push_back(index);
}

void MeshLibrary::TakeLevels()
{
    // As much as a frame may put on the card
    constexpr size_t kMostIndices = 400000;
    size_t taken = 0;
    MeshLevelMaker::Made made;
    while (taken < kMostIndices && m_levels.Take(made))
    {
        const auto found = m_wanted.find(made.serial);
        if (found == m_wanted.end())
        {
            continue; // gone since
        }
        Mesh& mesh = m_meshes[found->second];
        m_wanted.erase(found);
        const bgfx::Memory* memory = bgfx::copy(made.levels.indices.data(), static_cast<uint32_t>(made.levels.indices.size() * sizeof(uint32_t)));
        const bgfx::IndexBufferHandle whole = bgfx::createIndexBuffer(memory, BGFX_BUFFER_INDEX32);
        if (!bgfx::isValid(whole))
        {
            continue;
        }
        bgfx::destroy(mesh.indexBuffer);
        mesh.indexBuffer = whole;
        const std::vector<MeshVertex>& own = made.levels.vertices;
        if (!own.empty())
        {
            mesh.levelVertices = bgfx::createVertexBuffer(bgfx::copy(own.data(), static_cast<uint32_t>(own.size() * sizeof(MeshVertex))), MeshVertex::Layout());
        }
        if (own.empty() || bgfx::isValid(mesh.levelVertices))
        {
            mesh.levels = made.levels.level;
            mesh.levelCount = made.levels.count;
        }
        taken += made.levels.indices.size();
    }
}

const Mesh* MeshLibrary::Get(MeshHandle handle) const
{
    if (!Held(handle))
    {
        return nullptr;
    }
    return &m_meshes[handle.index];
}

void MeshLibrary::Shutdown()
{
    m_levels.Stop();
    m_wanted.clear();
    for (Mesh& mesh : m_meshes)
    {
        if (bgfx::isValid(mesh.vertexBuffer))
        {
            bgfx::destroy(mesh.vertexBuffer);
            mesh.vertexBuffer = BGFX_INVALID_HANDLE;
        }
        if (bgfx::isValid(mesh.dynamicVertexBuffer))
        {
            bgfx::destroy(mesh.dynamicVertexBuffer);
            mesh.dynamicVertexBuffer = BGFX_INVALID_HANDLE;
        }
        if (bgfx::isValid(mesh.indexBuffer))
        {
            bgfx::destroy(mesh.indexBuffer);
            mesh.indexBuffer = BGFX_INVALID_HANDLE;
        }
        if (bgfx::isValid(mesh.restBuffer))
        {
            bgfx::destroy(mesh.restBuffer);
            mesh.restBuffer = BGFX_INVALID_HANDLE;
        }
        if (bgfx::isValid(mesh.levelVertices))
        {
            bgfx::destroy(mesh.levelVertices);
            mesh.levelVertices = BGFX_INVALID_HANDLE;
        }
    }
    m_meshes.clear();
    m_generations.clear();
    m_byName.clear();
    m_free.clear();
}

} // namespace pred
