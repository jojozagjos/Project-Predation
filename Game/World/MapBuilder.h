#pragma once

#include "Engine/Core/Loading.h"
#include "Engine/Core/Math.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/HullTear.h"
#include "Game/World/Surfaces.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pred
{
// Builds visual and collision geometry together so the two can never drift apart
class MapBuilder
{
public:
    // How big a drawn piece of a box may be across, in metres
    static constexpr float kTile = 4.0f;

    // For tests: when set, every box drawn square to the world (not turned) is listed here as well
    struct DrawnBox
    {
        std::string name;
        glm::vec3 centre{0.0f};
        glm::vec3 size{0.0f};
    };
    static inline std::vector<DrawnBox>* s_drawnBoxes = nullptr;
    // And here, when set, the lowest corners of every mesh drawn, in the world
    struct DrawnFoot
    {
        std::string name;
        glm::mat4 where{1.0f};
        std::vector<glm::vec3> feet;
        std::vector<glm::vec3> faces; // three to a triangle
    };
    static inline std::vector<DrawnFoot>* s_drawnFeet = nullptr;

    // `prefix` goes on the front of every mesh name
    MapBuilder(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, std::string prefix = {})
        : m_scene(scene), m_meshes(meshes), m_physics(physics), m_prefix(std::move(prefix))
    {
    }
    ~MapBuilder() { FlushBatches(); }
    MapBuilder(const MapBuilder&) = delete;
    MapBuilder& operator=(const MapBuilder&) = delete;

    // Draws what is added from here on in batches
    void BeginBatching(float cellSize = 16.0f, bool flat = false)
    {
        m_batchCell = cellSize;
        m_batchFlat = flat;
    }
    // Uploads what has been batched and puts it in the scene
    void FlushBatches()
    {
        for (Batch& batch : m_batches)
        {
            if (batch.mesh.vertices.empty())
            {
                continue;
            }
            const std::string meshName = m_prefix + batch.name + "_batch#" + std::to_string(m_boxCount++);
            const MeshHandle mesh = Uploaded(m_meshes.Upload(batch.mesh, meshName, batch.material.cutout));
            const Entity entity = m_scene.CreateMeshEntity(batch.name, Placed(Transform{}), mesh, batch.material);
            Keep(entity);
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
            {
                renderer->castsShadow = batch.shadows;
                renderer->levelGeometry = batch.shadows;
                renderer->blocksSky = batch.blocksSky && batch.shade != Shade::Coarse;
                renderer->castsNearShadow = batch.shade != Shade::Coarse;
                renderer->castsWideShadow = batch.shade != Shade::Fine;
                renderer->castsFarShadow = batch.shade == Shade::All;
                renderer->hiddenFromCamera = batch.shade == Shade::Coarse;
                renderer->drawDistance = batch.drawDistance;
                renderer->outdoorDistance = batch.outdoorDistance;
            }
        }
        m_batches.clear();
        m_batchIndex.clear();
    }

    // Keeps every entity and body made from here on in these lists
    void Track(std::vector<Entity>* entities, std::vector<BodyHandle>* bodies, std::vector<MeshHandle>* meshes = nullptr)
    {
        m_trackedEntities = entities;
        m_trackedBodies = bodies;
        m_trackedMeshes = meshes;
    }

    // What is added from here on is part of one structure
    void SetStructure(uint32_t group) { m_overlapGroup = group; }

    // What is added from here on is put down turned about a place, its own frame's middle
    void SetTurn(const glm::vec3& about, const glm::quat& turn)
    {
        m_about = about;
        m_turn = turn;
        m_leans = std::abs(turn.w) < 0.99999f;
    }
    // And has these holes torn in it, in the frame it is added in
    void SetTears(std::vector<HullTear> tears) { m_tears = std::move(tears); }
    // And is black round these (Soot), in that frame
    void SetSoot(std::vector<glm::vec4> soot) { m_soot = std::move(soot); }

    // Whether what is added from here on casts shadows and counts as the level's own geometry
    void SetShadows(bool cast) { m_shadows = cast; }
    // Something too fine for the sun's wider maps, or what stands in for it in them, unseen
    enum class Shade : uint8_t
    {
        All,
        Fine,
        Coarse
    };
    void SetShade(Shade shade) { m_shade = shade; }
    // Whether it counts as a roof over what is under it
    void SetBlocksSky(bool blocks) { m_blocksSky = blocks; }
    // What boxes are painted, up to so high over each floor (floors `storey` apart, the first at `floor`), and the line over it, dark along the foot; high 0: none
    void SetPaint(float floor = 0.0f, float storey = 1.0f, float high = 0.0f, const glm::vec3& below = glm::vec3(1.0f), const glm::vec3& line = glm::vec3(1.0f))
    {
        m_paint = {floor, storey, high, glm::packUnorm4x8(glm::vec4(below, 1.0f)), glm::packUnorm4x8(glm::vec4(line, 1.0f))};
    }
    // How far off it is still drawn, when batched
    void SetDrawDistance(float distance) { m_drawDistance = distance; }
    // And from out of doors, for what stands inside
    void SetOutdoorDistance(float distance) { m_outdoorDistance = distance; }

    // Box: rendered as a box mesh, collided as a box shape
    void AddBox(const std::string& name, const Transform& transform, const glm::vec3& size,
                const Material& material, float tile = kTile)
    {
        LoadingRest();
        Record(name, transform, size);
        // The mesh gets a name of its own, numbered in the order the map is built
        if (m_batchCell > 0.0f)
        {
            MeshData box = m_paint.high > 0.0f ? PaintedBox(size, transform.position.y) : Primitives::Box(size);
            const Transform placed = Placed(transform);
            const bool torn = Tear(box, transform);
            if (m_physics != nullptr && torn && !box.indices.empty())
            {
                Keep(SolidBody(box, placed), material);
            }
            else if (m_physics != nullptr && !torn)
            {
                Keep(m_physics->CreateBox(size * 0.5f, placed, BodyMotion::Static), material);
            }
            Blacken(box, transform);
            AddToBatch(name, box, transform.Matrix(), placed.position, Laid(material));
            return;
        }
        const int across = std::max(1, static_cast<int>(std::ceil(size.x / tile)));
        const int deep = std::max(1, static_cast<int>(std::ceil(size.z / tile)));
        const glm::vec3 piece{size.x / static_cast<float>(across), size.y, size.z / static_cast<float>(deep)};
        const std::string meshName = m_prefix + name + "#" + std::to_string(m_boxCount++);
        const MeshHandle mesh = Uploaded(m_meshes.Upload(Primitives::Box(piece), meshName));
        for (int i = 0; i < across; ++i)
        {
            for (int k = 0; k < deep; ++k)
            {
                const glm::vec3 offset{(static_cast<float>(i) + 0.5f) * piece.x - size.x * 0.5f, 0.0f,
                                       (static_cast<float>(k) + 0.5f) * piece.z - size.z * 0.5f};
                Transform placed = transform;
                placed.position = transform.position + transform.rotation * offset;
                Keep(m_scene.CreateMeshEntity(name, placed, mesh, material));
            }
        }
        if (m_physics != nullptr)
        {
            Keep(m_physics->CreateBox(size * 0.5f, transform, BodyMotion::Static), material);
        }
    }

    // Reuses an already-uploaded mesh, for shapes placed many times
    void AddBoxInstance(const std::string& name, const Transform& transform, MeshHandle mesh,
                        const glm::vec3& size, const Material& material)
    {
        Record(name, transform, size);
        Keep(m_scene.CreateMeshEntity(name, transform, mesh, material));
        if (m_physics != nullptr)
        {
            Keep(m_physics->CreateBox(size * 0.5f, transform, BodyMotion::Static), material);
        }
    }

    // Arbitrary geometry
    void AddMesh(const std::string& name, const Transform& wanted, const MeshData& whole,
                 const Material& material, bool collide = true)
    {
        LoadingRest();
        MeshData torn;
        const bool cut = !m_tears.empty() && Tear(torn = whole, wanted);
        MeshData black;
        const bool sooty = !m_soot.empty() && Blacken(black = cut ? torn : whole, wanted);
        const MeshData& data = sooty ? black : cut ? torn : whole;
        const Transform transform = Placed(wanted);
        if (data.indices.empty() && cut)
        {
            return;
        }
        if (s_drawnFeet != nullptr)
        {
            RecordFeet(name, transform.Matrix(), data);
        }
        if (m_batchCell > 0.0f)
        {
            // In the cell of its own middle
            glm::vec3 low{std::numeric_limits<float>::max()};
            glm::vec3 high{std::numeric_limits<float>::lowest()};
            for (const MeshVertex& vertex : data.vertices)
            {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
            const glm::vec3 middle = data.vertices.empty() ? transform.position : glm::vec3(transform.Matrix() * glm::vec4((low + high) * 0.5f, 1.0f));
            AddToBatch(name, data, wanted.Matrix(), middle, Laid(material));
        }
        else
        {
            // Numbered like the boxes above, and for the same reason
            const MeshHandle mesh = Uploaded(m_meshes.Upload(data, m_prefix + name + "#" + std::to_string(m_boxCount++)));
            Keep(m_scene.CreateMeshEntity(name, transform, mesh, Laid(material)));
        }
        if (collide && m_physics != nullptr)
        {
            Keep(SolidBody(data, transform), material);
        }
    }

    // Felt and not seen
    void AddSolid(const Transform& transform, const glm::vec3& size, uint32_t tag = 0)
    {
        if (m_physics == nullptr)
        {
            return;
        }
        MeshData box;
        if (!m_tears.empty())
        {
            box = Primitives::Box(size);
        }
        if (!box.indices.empty() && Tear(box, transform))
        {
            if (box.indices.empty())
            {
                return;
            }
            const BodyHandle body = SolidBody(box, Placed(transform));
            m_physics->SetTag(body, tag);
            Keep(body);
            return;
        }
        const BodyHandle body = m_physics->CreateBox(size * 0.5f, Placed(transform), BodyMotion::Static);
        if (tag != 0)
        {
            m_physics->SetTag(body, tag);
        }
        Keep(body);
    }

    void AddSolid(const Transform& transform, const MeshData& data)
    {
        if (m_physics != nullptr)
        {
            Keep(SolidBody(data, Placed(transform)));
        }
    }

    // As AddMesh, collided as a shape already made, or not at all when there is none
    void AddMesh(const std::string& name, const Transform& transform, const MeshData& data, const Material& material,
                 const PhysicsWorld::PreparedMesh& shape)
    {
        AddMesh(name, transform, data, material, false);
        LoadingRest();
        if (shape.Valid() && m_physics != nullptr)
        {
            Keep(m_physics->CreateMeshBody(shape, transform), material);
        }
    }

    void AddMeshInstance(const std::string& name, const Transform& transform, MeshHandle mesh,
                         const MeshData& data, const Material& material, bool collide = true)
    {
        Keep(m_scene.CreateMeshEntity(name, transform, mesh, material));
        if (collide && m_physics != nullptr)
        {
            Keep(SolidBody(data, transform), material);
        }
    }

private:
    // Its surface goes with it where it leans
    Material Laid(Material material) const
    {
        material.surfaceOnThing = material.surfaceOnThing || (m_leans && !material.surfaceNatural);
        return material;
    }
    Transform Placed(Transform transform) const
    {
        transform.position = m_about + m_turn * (transform.position - m_about);
        transform.rotation = m_turn * transform.rotation;
        return transform;
    }
    // Whether any of them went through it
    bool Tear(MeshData& mesh, const Transform& transform) const
    {
        bool torn = false;
        for (const HullTear& tear : m_tears)
        {
            const glm::mat4 where = transform.Matrix();
            AABB box;
            for (const MeshVertex& vertex : mesh.vertices)
            {
                box.Expand(glm::vec3(where * glm::vec4(vertex.position, 1.0f)));
            }
            if (tear.Touches(box))
            {
                mesh = tear.Without(mesh, where);
                torn = true;
            }
        }
        return torn;
    }

    bool Blacken(MeshData& mesh, const Transform& transform) const
    {
        if (m_soot.empty() || mesh.vertices.empty())
        {
            return false;
        }
        const glm::mat4 where = transform.Matrix();
        AABB box;
        for (const MeshVertex& vertex : mesh.vertices)
        {
            box.Expand(glm::vec3(where * glm::vec4(vertex.position, 1.0f)));
        }
        const bool near = std::any_of(m_soot.begin(), m_soot.end(), [&](const glm::vec4& fire)
                                      { return glm::distance(glm::clamp(glm::vec3(fire), box.min, box.max), glm::vec3(fire)) < fire.w; });
        if (near)
        {
            Soot(mesh, where, m_soot);
        }
        return near;
    }

    struct Paint
    {
        float floor = 0.0f;
        float storey = 1.0f;
        float high = 0.0f;
        uint32_t below = 0xffffffffu;
        uint32_t line = 0xffffffffu;
    };

    // A box in bands, one over the other
    MeshData PaintedBox(const glm::vec3& size, float middle) const
    {
        constexpr float kLine = 0.035f;
        constexpr float kFoot = 0.1f;
        constexpr uint32_t kDark = 0xff1a1817u;
        const float foot = middle - size.y * 0.5f;
        const float top = middle + size.y * 0.5f;
        std::vector<std::pair<float, uint32_t>> bands; // each up to here, in this colour
        for (int f = static_cast<int>(std::floor((foot - m_paint.floor) / m_paint.storey)); m_paint.floor + static_cast<float>(f) * m_paint.storey < top; ++f)
        {
            const float base = m_paint.floor + static_cast<float>(f) * m_paint.storey;
            bands.emplace_back(base + kFoot, kDark);
            bands.emplace_back(base + m_paint.high, m_paint.below);
            bands.emplace_back(base + m_paint.high + kLine, m_paint.line);
            bands.emplace_back(base + m_paint.storey - 0.1f, 0xffffffffu);
        }
        bands.back().first = std::max(bands.back().first, top);
        MeshData made;
        float from = foot;
        for (const auto& [to, colour] : bands)
        {
            const float up = std::min(to, top);
            if (up <= from + 1.0e-4f)
            {
                continue;
            }
            MeshData band = Primitives::Box({size.x, up - from, size.z});
            for (MeshVertex& vertex : band.vertices)
            {
                vertex.color = colour;
            }
            // Its top and its underside only at the ends of the box
            std::vector<uint32_t> kept;
            for (size_t i = 0; i + 2 < band.indices.size(); i += 3)
            {
                const float ny = band.vertices[band.indices[i]].normal.y;
                if ((ny > 0.5f && up < top - 1.0e-4f) || (ny < -0.5f && from > foot + 1.0e-4f))
                {
                    continue;
                }
                kept.insert(kept.end(), {band.indices[i], band.indices[i + 1], band.indices[i + 2]});
            }
            band.indices = std::move(kept);
            made.Append(band, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, (from + up) * 0.5f - middle, 0.0f)));
            from = up;
        }
        return made;
    }

    // Its shape made on another thread where it is big, the game kept going meanwhile
    BodyHandle SolidBody(const MeshData& data, const Transform& transform)
    {
        if (LoadingSliced() && data.vertices.size() > 1500)
        {
            return m_physics->CreateMeshBody(LoadingAside([&data] { return PhysicsWorld::PrepareMesh(data); }), transform);
        }
        LoadingRest();
        return m_physics->CreateMeshBody(data, transform);
    }

    static void Record(const std::string& name, const Transform& transform, const glm::vec3& size)
    {
        if (s_drawnBoxes != nullptr && std::abs(transform.rotation.w) > 0.99999f)
        {
            s_drawnBoxes->push_back({name, transform.position, size});
        }
    }

    static void RecordFeet(const std::string& name, const glm::mat4& where, const MeshData& data)
    {
        if (s_drawnFeet->empty() || s_drawnFeet->back().name != name || s_drawnFeet->back().where != where)
        {
            s_drawnFeet->push_back({name, where, {}, {}});
        }
        std::vector<glm::vec3>& feet = s_drawnFeet->back().feet;
        for (const MeshVertex& vertex : data.vertices)
        {
            feet.emplace_back(where * glm::vec4(vertex.position, 1.0f));
        }
        for (const uint32_t index : data.indices)
        {
            s_drawnFeet->back().faces.emplace_back(where * glm::vec4(data.vertices[index].position, 1.0f));
        }
        float lowest = std::numeric_limits<float>::max();
        for (const glm::vec3& at : feet)
        {
            lowest = std::min(lowest, at.y);
        }
        std::vector<glm::vec3> kept;
        for (const glm::vec3& way : {glm::vec3(1, 0, 1), glm::vec3(-1, 0, 1), glm::vec3(1, 0, -1), glm::vec3(-1, 0, -1), glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 0, 1), glm::vec3(0, 0, -1)})
        {
            const glm::vec3* best = nullptr;
            for (const glm::vec3& at : feet)
            {
                if (at.y < lowest + 0.03f && (best == nullptr || glm::dot(at, way) > glm::dot(*best, way)))
                {
                    best = &at;
                }
            }
            if (best != nullptr)
            {
                kept.push_back(*best);
            }
        }
        feet = std::move(kept);
    }

    struct Batch
    {
        std::string name;
        Material material;
        glm::ivec3 cell{0};
        float cellSize = 0.0f;
        MeshData mesh;
        bool shadows = true;
        Shade shade = Shade::All;
        bool blocksSky = true;
        float drawDistance = 0.0f;
        float outdoorDistance = 0.0f;
    };

    static bool SameMaterial(const Material& a, const Material& b)
    {
        return a.baseColor == b.baseColor && a.metallic == b.metallic && a.roughness == b.roughness && a.emissive == b.emissive &&
               a.emissiveTextured == b.emissiveTextured && a.cutout == b.cutout && a.cover == b.cover && a.glass == b.glass && a.weathering == b.weathering &&
               a.reflectivity == b.reflectivity && a.baseColorTexture == b.baseColorTexture && a.organic == b.organic &&
               a.organicBeat == b.organicBeat && a.normalTexture == b.normalTexture &&
               a.surfaceScale == b.surfaceScale && a.surfaceKeep == b.surfaceKeep && a.surfaceNatural == b.surfaceNatural && a.surfaceOnThing == b.surfaceOnThing && a.surfaceWear == b.surfaceWear && a.steepColorTexture == b.steepColorTexture && a.steepScale == b.steepScale &&
               a.steepTint == b.steepTint && a.blendColorTexture == b.blendColorTexture && a.blendScale == b.blendScale && a.blendTint == b.blendTint &&
               a.blendShare == b.blendShare && a.blendShore == b.blendShore;
    }

    void AddToBatch(const std::string& name, const MeshData& data, const glm::mat4& transform, const glm::vec3& at,
                    const Material& material)
    {
        const glm::ivec3 cell{static_cast<int>(std::floor(at.x / m_batchCell)), m_batchFlat ? 0 : static_cast<int>(std::floor(at.y / m_batchCell)),
                              static_cast<int>(std::floor(at.z / m_batchCell))};
        const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(cell.x)) * 0x9E3779B97F4A7C15ull) ^
                             (static_cast<uint64_t>(static_cast<uint32_t>(cell.y)) * 0xBF58476D1CE4E5B9ull) ^
                             (static_cast<uint64_t>(static_cast<uint32_t>(cell.z)) * 0x94D049BB133111EBull) ^ (m_shadows ? 1ull : 0ull) ^ (m_blocksSky ? 2ull : 0ull) ^ (static_cast<uint64_t>(m_shade) << 2);
        std::vector<size_t>& here = m_batchIndex[key];
        for (const size_t index : here)
        {
            Batch& batch = m_batches[index];
            if (batch.cell == cell && batch.cellSize == m_batchCell && batch.shadows == m_shadows && batch.shade == m_shade && batch.blocksSky == m_blocksSky &&
                batch.drawDistance == m_drawDistance && batch.outdoorDistance == m_outdoorDistance && SameMaterial(batch.material, material))
            {
                batch.mesh.Append(data, transform);
                return;
            }
        }
        Batch batch;
        batch.name = name;
        batch.material = material;
        batch.cell = cell;
        batch.cellSize = m_batchCell;
        batch.shadows = m_shadows;
        batch.shade = m_shade;
        batch.blocksSky = m_blocksSky;
        batch.drawDistance = m_drawDistance;
        batch.outdoorDistance = m_outdoorDistance;
        batch.mesh.Append(data, transform);
        here.push_back(m_batches.size());
        m_batches.push_back(std::move(batch));
    }

    void Keep(Entity entity)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->levelGeometry = true;
            renderer->blocksSky = m_blocksSky;
        }
        if (m_trackedEntities != nullptr)
        {
            m_trackedEntities->push_back(entity);
        }
    }
    void Keep(BodyHandle body, const Material& material)
    {
        Keep(body);
        if (m_physics != nullptr && body.IsValid())
        {
            m_physics->SetTag(body, Surfaces::StepOf(material));
        }
    }
    void Keep(BodyHandle body)
    {
        if (m_overlapGroup != 0 && m_physics != nullptr)
        {
            m_physics->SetOverlapGroup(body, m_overlapGroup);
        }
        if (m_trackedBodies != nullptr)
        {
            m_trackedBodies->push_back(body);
        }
    }

    MeshHandle Uploaded(MeshHandle mesh)
    {
        if (m_trackedMeshes != nullptr && mesh.IsValid())
        {
            m_trackedMeshes->push_back(mesh);
        }
        return mesh;
    }
    std::vector<Entity>* m_trackedEntities = nullptr;
    std::vector<MeshHandle>* m_trackedMeshes = nullptr;
    std::vector<BodyHandle>* m_trackedBodies = nullptr;
    Scene& m_scene;
    MeshLibrary& m_meshes;
    PhysicsWorld* m_physics;
    // How many boxes have been added
    size_t m_boxCount = 0;
    std::string m_prefix;
    float m_batchCell = 0.0f;
    bool m_batchFlat = false;
    Paint m_paint;
    uint32_t m_overlapGroup = 0;
    bool m_shadows = true;
    Shade m_shade = Shade::All;
    bool m_blocksSky = true;
    float m_drawDistance = 0.0f;
    float m_outdoorDistance = 0.0f;
    glm::vec3 m_about{0.0f};
    glm::quat m_turn{1.0f, 0.0f, 0.0f, 0.0f};
    bool m_leans = false;
    std::vector<HullTear> m_tears;
    std::vector<glm::vec4> m_soot;
    std::vector<Batch> m_batches;
    // The batches by their cell and whether they cast shadows
    std::unordered_map<uint64_t, std::vector<size_t>> m_batchIndex;
};

} // namespace pred
