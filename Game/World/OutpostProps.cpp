#include "Game/World/OutpostProps.h"

#include "Engine/Core/Loading.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/PropKit.h"
#include "Game/World/SiteScatter.h"
#include "Game/World/Surfaces.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace pred
{
namespace
{
// Bumped into as it is shaped, but for what is small or see-through: a box does for those
const PhysicsWorld::PreparedMesh* ShapeOf(const std::string& name, float biggest)
{
    if (biggest < 0.5f || name.rfind("fence_", 0) == 0)
    {
        return nullptr;
    }
    static std::map<std::string, PhysicsWorld::PreparedMesh> shapes;
    const auto found = shapes.find(name);
    if (found != shapes.end())
    {
        return &found->second;
    }
    MeshData whole;
    for (const PropKit::Part& part : PropKit::Find(name))
    {
        whole.Append(part.mesh, glm::mat4(1.0f));
    }
    return &shapes.emplace(name, PhysicsWorld::PrepareMesh(whole)).first->second;
}

bool TakesPaint(FacilityMap::Piece::Kind kind) { return kind == FacilityMap::Piece::Kind::Paint || kind == FacilityMap::Piece::Kind::Enamel; }

MeshData Tinted(MeshData mesh, const glm::vec3& tint)
{
    for (MeshVertex& vertex : mesh.vertices)
    {
        uint32_t colour = vertex.color & 0xff000000u;
        for (int channel = 0; channel < 3; ++channel)
        {
            const float was = static_cast<float>((vertex.color >> (channel * 8)) & 0xffu);
            colour |= static_cast<uint32_t>(std::clamp(was * tint[channel], 0.0f, 255.0f)) << (channel * 8);
        }
        vertex.color = colour;
    }
    return mesh;
}

Material WoodOf()
{
    Material wood = Surfaces::Apply(Material::Diffuse({0.75f, 0.7f, 0.65f}, 0.9f), "soil_cliff", 1.2f, 0.25f);
    wood.bends = true;
    return wood;
}

Material LeavesOf()
{
    Material leaves = Material::Diffuse(glm::vec3(1.0f), 0.7f);
    leaves.baseColorTexture = Surfaces::FoliageAtlas();
    leaves.cutout = true;
    return leaves;
}

Transform WhereOf(const Outpost::Standing& thing)
{
    Transform where;
    where.position = thing.at;
    where.rotation = glm::angleAxis(glm::radians(thing.yaw), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(glm::radians(thing.tip), glm::vec3(1.0f, 0.0f, 0.0f));
    where.scale = glm::vec3(thing.size * thing.along, thing.size, thing.size);
    return where;
}

std::optional<SiteScatter::Kind> GrownOf(const std::string& name)
{
    using Kind = SiteScatter::Kind;
    static const std::pair<const char*, Kind> kGrown[] = {{"tree", Kind::Tree}, {"dead tree", Kind::DeadTree}, {"shrub", Kind::Shrub}, {"grass", Kind::Grass}};
    const auto found = std::find_if(std::begin(kGrown), std::end(kGrown), [&](const auto& each) { return name == each.first; });
    return found != std::end(kGrown) ? std::optional<Kind>(found->second) : std::nullopt;
}
} // namespace

std::vector<std::pair<Material, MeshData>> Outpost::PartsOf(const Standing& thing, const glm::vec3& growth)
{
    std::vector<std::pair<Material, MeshData>> parts;
    const glm::mat4 where = WhereOf(thing).Matrix();
    const auto put = [&](const Material& material, const MeshData& mesh)
    {
        if (!mesh.vertices.empty())
        {
            parts.emplace_back(material, MeshData{});
            parts.back().second.Append(mesh, where);
        }
    };
    if (const std::optional<SiteScatter::Kind> grown = GrownOf(thing.name))
    {
        const int variant = thing.variant % SiteScatter::kVariants;
        put(WoodOf(), SiteScatter::Shape(*grown, variant, 7u));
        put(LeavesOf(), SiteScatter::Leaves(*grown, variant, 7u, growth));
        return parts;
    }
    for (const PropKit::Part& part : PropKit::Find(thing.name))
    {
        put(FacilityMap::PartMaterial(part.kind), thing.tint != glm::vec3(1.0f) && TakesPaint(part.kind) ? Tinted(part.mesh, thing.tint) : part.mesh);
    }
    return parts;
}

void OutpostProps::Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, const std::vector<Outpost::Standing>& things, const glm::vec3& growth, Outpost::Trees trees, const glm::vec3& origin, uint32_t structure)
{
    Clear(scene, physics);
    m_meshes = &meshes;
    m_hidden = false;
    {
        // Meshes are kept by name: each of these its own names
        static int made = 0;
        if (m_number == 0)
        {
            m_number = ++made;
        }
        MapBuilder builder(scene, meshes, physics, "outpost_thing" + std::to_string(m_number) + "_");
        builder.Track(&m_entities, &m_bodies, &m_meshHandles);
        builder.SetStructure(structure);
        builder.BeginBatching(48.0f, true);
        const Material wood = WoodOf();
        const Material leaves = LeavesOf();
        for (const Outpost::Standing& thing : things)
        {
            Transform where = WhereOf(thing);
            where.position += origin;
            using Kind = SiteScatter::Kind;
            if (const std::optional<Kind> grown = GrownOf(thing.name))
            {
                Kind kind = *grown;
                int variant = thing.variant % SiteScatter::kVariants;
                if (kind == Kind::Tree && trees == Outpost::Trees::None)
                {
                    kind = Kind::Shrub;
                    where.scale = glm::vec3(std::min(thing.size * 0.35f, 1.8f));
                }
                else if (kind == Kind::Tree && trees != Outpost::Trees::Any)
                {
                    variant = variant / 2 * 2 + (trees == Outpost::Trees::Firs ? 1 : 0);
                }
                const bool tall = kind == Kind::Tree || kind == Kind::DeadTree;
                builder.SetDrawDistance(tall ? 0.0f : 90.0f);
                builder.SetShadows(true);
                if (MeshData body = SiteScatter::Shape(kind, variant, 7u); !body.vertices.empty())
                {
                    SiteScatter::Bends(body, kind, where.scale.y);
                    builder.AddMesh("outpost_tree", where, body, wood, false);
                }
                if (MeshData crown = SiteScatter::Leaves(kind, variant, 7u, growth); !crown.vertices.empty())
                {
                    SiteScatter::Bends(crown, kind, where.scale.y);
                    builder.AddMesh("outpost_leaves", where, crown, leaves, false);
                }
                if (thing.solid && tall && physics != nullptr)
                {
                    Transform trunk = where;
                    trunk.scale = glm::vec3(1.0f);
                    trunk.position.y += thing.size * 0.25f;
                    const BodyHandle body = physics->CreateBox({0.05f * thing.size, thing.size * 0.25f, 0.05f * thing.size}, trunk, BodyMotion::Static);
                    physics->SetTag(body, Surfaces::StepOfSet("tabletop", false));
                    physics->SetOverlapGroup(body, structure);
                    m_bodies.push_back(body);
                }
                continue;
            }
            glm::vec3 low{1.0e9f};
            glm::vec3 high{-1.0e9f};
            for (const PropKit::Part& part : PropKit::Find(thing.name))
            {
                const AABB bounds = part.mesh.ComputeBounds();
                low = glm::min(low, bounds.min);
                high = glm::max(high, bounds.max);
            }
            if (low.x > high.x)
            {
                continue;
            }
            const glm::vec3 size = (high - low) * where.scale;
            const float biggest = std::max({size.x, size.y, size.z});
            builder.SetDrawDistance(biggest > 4.0f ? 0.0f : biggest > 0.8f || thing.name.rfind("lamp_", 0) == 0 ? 130.0f : 45.0f);
            const bool pales = thing.name.rfind("fence_", 0) == 0 && thing.name.ends_with("_panel");
            if (pales)
            {
                builder.SetShadows(true);
                builder.SetShade(MapBuilder::Shade::Coarse);
                builder.AddMesh("outpost_fence_shade", where, PropKit::FenceShade(thing.name), Material::Diffuse(glm::vec3(0.5f), 1.0f), false);
            }
            builder.SetShade(pales ? MapBuilder::Shade::Fine : MapBuilder::Shade::All);
            for (const PropKit::Part& part : PropKit::Find(thing.name))
            {
                builder.SetShadows(part.kind != FacilityMap::Piece::Kind::Glass && biggest > 0.3f);
                if (thing.tint != glm::vec3(1.0f) && TakesPaint(part.kind))
                {
                    builder.AddMesh("outpost_prop", where, Tinted(part.mesh, thing.tint), FacilityMap::PartMaterial(part.kind), false);
                }
                else
                {
                    builder.AddMesh("outpost_prop", where, part.mesh, FacilityMap::PartMaterial(part.kind), false);
                }
                if (thing.solid && thing.shaped && physics != nullptr)
                {
                    builder.AddSolid(where, part.mesh);
                }
            }
            if (thing.solid && !thing.shaped && physics != nullptr)
            {
                const PhysicsWorld::PreparedMesh* shape = where.scale == glm::vec3(1.0f) ? ShapeOf(thing.name, biggest) : nullptr;
                Transform box = where;
                box.scale = glm::vec3(1.0f);
                box.position += where.rotation * ((low + high) * 0.5f * where.scale);
                const BodyHandle body = shape != nullptr ? physics->CreateMeshBody(*shape, where) : physics->CreateBox(glm::max(size * 0.5f, glm::vec3(0.01f)), box, BodyMotion::Static);
                physics->SetTag(body, Surfaces::StepOfSet("", true));
                physics->SetOverlapGroup(body, structure);
                m_bodies.push_back(body);
            }
            LoadingRest();
        }
    }
    for (const Entity entity : m_entities)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->levelGeometry = true;
        }
    }
}

void OutpostProps::Clear(Scene& scene, PhysicsWorld* physics)
{
    for (const Entity entity : m_entities)
    {
        scene.Destroy(entity);
    }
    m_entities.clear();
    if (physics != nullptr)
    {
        for (const BodyHandle body : m_bodies)
        {
            physics->DestroyBody(body);
        }
    }
    m_bodies.clear();
    if (m_meshes != nullptr)
    {
        for (const MeshHandle mesh : m_meshHandles)
        {
            m_meshes->Release(mesh);
        }
    }
    m_meshHandles.clear();
}

void OutpostProps::SetHidden(Scene& scene, bool hidden)
{
    if (m_hidden == hidden)
    {
        return;
    }
    m_hidden = hidden;
    for (const Entity entity : m_entities)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->visible = !hidden;
        }
    }
}

} // namespace pred
