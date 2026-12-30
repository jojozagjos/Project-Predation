#include "Game/World/Vehicles.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Loading.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Game/World/Surfaces.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace pred
{
namespace
{
struct Builder
{
    ModelAsset& model;

    ModelPart& Box(const std::string& name, float x0, float x1, float y0, float y1, float z0, float z1, const glm::vec3& colour,
                   float roughness = 0.75f, float metallic = 0.0f, float emissive = 0.0f)
    {
        ModelPart part;
        part.name = name;
        part.shape = PartShape::Box;
        part.position = {(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f};
        part.size = {x1 - x0, y1 - y0, z1 - z0};
        part.color = colour;
        part.roughness = roughness;
        part.metallic = metallic;
        part.emissive = emissive;
        model.parts.push_back(part);
        return model.parts.back();
    }

    void Socket(const std::string& name, const glm::vec3& position, const glm::vec3& rotation = glm::vec3(0.0f))
    {
        ModelSocket socket;
        socket.name = name;
        socket.position = position;
        socket.rotation = rotation;
        model.sockets.push_back(socket);
    }

};

} // namespace

float Shuttle::RampDown(float at)
{
    constexpr float kCrack = 0.035f;
    const float crack = kCrack * (1.0f - glm::smoothstep(kRampCracked + 0.45f, kRampLatched, at));
    const float down = glm::smoothstep(0.0f, 1.0f, 1.0f - std::clamp(at / kRampCracked, 0.0f, 1.0f));
    return crack + (1.0f - kCrack) * down;
}

namespace Vehicles
{
void FitShuttle(ModelAsset& model)
{
    for (ModelPart& part : model.parts)
    {
        if (part.name.rfind("ramp_", 0) == 0 && part.name != "ramp_hinge_barrel")
        {
            part.parent = "fx_ramp_hinge";
        }
    }
    // One clip swings it from down (0) up shut (kRampShut), and backwards
    const auto key = [](float time, const glm::vec3& position, const glm::vec3& rotation)
    {
        AnimationKey k;
        k.time = time;
        k.position = position;
        k.rotation = rotation;
        return k;
    };
    const glm::vec3 open{Shuttle::kRampOpen, 0.0f, 0.0f};
    AnimationClip doors;
    doors.name = Shuttle::kDoorsClip;
    doors.duration = Shuttle::kRampShut;
    AnimationTrack swing;
    swing.part = "fx_ramp_hinge";
    for (int i = 0; i <= 84; ++i)
    {
        const float at = Shuttle::kRampShut * static_cast<float>(i) / 84.0f;
        swing.keys.push_back(key(at, {}, open * Shuttle::RampDown(at)));
    }
    doors.tracks.push_back(std::move(swing));
    model.clips.push_back(doors);
    // Flying: the ramp up (the cinematics)
    AnimationClip flying;
    flying.name = "ramp_closed";
    flying.duration = 0.1f;
    flying.tracks.push_back({"fx_ramp_hinge", {key(0.0f, {}, {})}});
    model.clips.push_back(flying);
}

ModelAsset Posed(const ModelAsset& model, const std::string& clip, float time)
{
    ModelAsset posed;
    posed.name = model.name;
    const AnimationClip* animation = model.FindClip(clip);
    for (const ModelPart& part : model.parts)
    {
        if (!part.visible || part.name.rfind("solid_", 0) == 0)
        {
            continue;
        }
        const glm::mat4 at = model.PartMatrixAt(part, animation, time);
        ModelPart still = part;
        still.parent.clear();
        if (part.shape == PartShape::Mesh)
        {
            const glm::mat4 rest = part.LocalMatrix();
            const glm::mat4 by = glm::inverse(rest) * at;
            const glm::mat3 turn(by);
            for (MeshVertex& vertex : still.mesh.vertices)
            {
                vertex.position = glm::vec3(by * glm::vec4(vertex.position, 1.0f));
                vertex.normal = glm::normalize(turn * vertex.normal);
            }
        }
        else
        {
            still.position = glm::vec3(at[3]);
            float z = 0.0f;
            float y = 0.0f;
            float x = 0.0f;
            glm::extractEulerAngleZYX(at, z, y, x);
            still.rotation = glm::degrees(glm::vec3(x, y, z));
        }
        posed.parts.push_back(std::move(still));
    }
    posed.sockets = model.sockets;
    return posed;
}

void Join(ModelAsset& model)
{
    const auto moves = [&](const ModelPart& part)
    {
        return std::any_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& other) { return other.parent == part.name; }) ||
               std::any_of(model.clips.begin(), model.clips.end(), [&](const AnimationClip& clip)
                           { return std::any_of(clip.tracks.begin(), clip.tracks.end(), [&](const AnimationTrack& track) { return track.part == part.name; }); });
    };
    std::vector<ModelPart> kept;
    std::vector<ModelPart> joined;
    for (const ModelPart& part : model.parts)
    {
        if (part.name.rfind("fx_", 0) != 0 || !part.visible || !part.texture.empty() || part.glass > 0.0f || part.emissive > 0.0f || moves(part))
        {
            kept.push_back(part);
            continue;
        }
        auto into = std::find_if(joined.begin(), joined.end(), [&](const ModelPart& j)
                                 { return j.parent == part.parent && j.surface == part.surface && j.surfaceScale == part.surfaceScale && j.surfaceKeep == part.surfaceKeep &&
                                          j.surfaceOnThing == part.surfaceOnThing && j.surfaceWear == part.surfaceWear && j.keepsFall == part.keepsFall && j.roughness == part.roughness &&
                                          j.metallic == part.metallic; });
        if (into == joined.end())
        {
            ModelPart whole = part;
            whole.shape = PartShape::Mesh;
            whole.mesh = {};
            whole.position = glm::vec3(0.0f);
            whole.rotation = glm::vec3(0.0f);
            whole.size = glm::vec3(1.0f);
            whole.color = glm::vec3(1.0f);
            joined.push_back(std::move(whole));
            into = joined.end() - 1;
        }
        const glm::mat4 local = part.LocalMatrix();
        const glm::mat3 turn(local);
        const auto base = static_cast<uint32_t>(into->mesh.vertices.size());
        const MeshData piece = model.BuildPartMesh(part);
        for (MeshVertex vertex : piece.vertices)
        {
            vertex.position = glm::vec3(local * glm::vec4(vertex.position, 1.0f));
            vertex.normal = glm::normalize(turn * vertex.normal);
            vertex.color = 0xFF000000u;
            for (int c = 0; c < 3; ++c)
            {
                vertex.color |= static_cast<uint32_t>(std::clamp(part.color[c], 0.0f, 1.0f) * 255.0f + 0.5f) << (c * 8);
            }
            into->mesh.vertices.push_back(vertex);
        }
        for (const uint32_t index : piece.indices)
        {
            into->mesh.indices.push_back(base + index);
        }
    }
    kept.insert(kept.end(), joined.begin(), joined.end());
    model.parts = std::move(kept);
}

ModelAsset BayDoorsModel()
{
    ModelAsset model;
    model.name = "hangar_doors";
    Builder b{model};
    const float half = 4.5f;
    const float length = 7.0f;
    const float thickness = 0.3f;
    const glm::vec3 steel{0.42f, 0.44f, 0.46f};
    const glm::vec3 dark{0.2f, 0.21f, 0.22f};
    const glm::vec3 deck{0.3f, 0.31f, 0.33f};
    const glm::vec3 yellow{0.72f, 0.55f, 0.1f};
    const glm::vec3 black{0.06f, 0.06f, 0.06f};
    for (const float side : {-1.0f, 1.0f})
    {
        const std::string name = side < 0.0f ? "left" : "right";
        const std::string hinge = "fx_hinge_" + name;
        b.Box(hinge, side * half - 0.005f, side * half + 0.005f, -thickness * 0.5f - 0.005f, -thickness * 0.5f + 0.005f, -0.005f, 0.005f, steel);
        const float outer = side * (half - 0.01f);
        const float inner = side * 0.01f;
        // From `near` the middle to `far` out, along z from z0 to z1
        const auto piece = [&](const std::string& part, float near, float far, float y0, float y1, float z0, float z1, const glm::vec3& colour,
                               const char* surface, float scale, float keep)
        {
            ModelPart& made = b.Box(part, std::min(side * near, side * far), std::max(side * near, side * far), y0, y1, z0, z1, colour, 0.6f);
            made.parent = hinge;
            if (surface != nullptr)
            {
                made.surface = surface;
                made.surfaceScale = scale;
                made.surfaceKeep = keep;
                made.surfaceOnThing = true;
            }
        };
        piece("door_" + name, std::abs(inner), std::abs(outer), -thickness, -0.006f, -length, length, dark, "helmet_composite", 0.8f, 0.0f);
        // Deck plates on top, five to a leaf with a seam round each, and the plating and ribs underneath
        constexpr int kPlates = 5;
        constexpr float kPlate = 2.0f * 7.0f / static_cast<float>(kPlates);
        for (int plate = 0; plate < kPlates; ++plate)
        {
            const float z0 = -length + static_cast<float>(plate) * kPlate;
            const std::string n = name + "_" + std::to_string(plate);
            piece("fx_deck_" + n + "a", 0.42f, 2.42f, -0.006f, 0.0f, z0 + 0.015f, z0 + kPlate - 0.015f, deck, "deck_plate", 1.6f, 0.6f);
            piece("fx_deck_" + n + "b", 2.45f, 4.47f, -0.006f, 0.0f, z0 + 0.015f, z0 + kPlate - 0.015f, deck, "deck_plate", 1.6f, 0.6f);
            piece("fx_under_" + n + "a", 0.06f, 2.2f, -thickness - 0.02f, -thickness, z0 + 0.14f, z0 + kPlate - 0.14f, steel, "helmet_composite", 0.8f, 0.0f);
            piece("fx_under_" + n + "b", 2.3f, 4.4f, -thickness - 0.02f, -thickness, z0 + 0.14f, z0 + kPlate - 0.14f, steel, "helmet_composite", 0.8f, 0.0f);
            if (plate > 0)
            {
                piece("fx_rib_" + n, 0.1f, 3.4f, -thickness - 0.1f, -thickness, z0 - 0.06f, z0 + 0.06f, dark, "helmet_composite", 0.8f, 0.0f);
            }
        }
        // The seal where the two meet, and the painted strip beside it
        piece("fx_seal_" + name, 0.01f, 0.06f, -0.006f, 0.0f, -length, length, black, nullptr, 0.0f, 0.0f);
        // One leaf carries a strip across the gap between them
        if (side < 0.0f)
        {
            piece("fx_gasket", -0.009f, 0.012f, -thickness + 0.03f, -0.02f, -length, length, black, nullptr, 0.0f, 0.0f);
        }
        for (int stripe = 0; stripe < 35; ++stripe)
        {
            const float z0 = -length + static_cast<float>(stripe) * 0.4f;
            piece("fx_stripe_" + name + "_" + std::to_string(stripe), 0.06f, 0.4f, -0.006f, 0.0f, z0, z0 + 0.4f, stripe % 2 == 0 ? yellow : black,
                  "helmet_composite", 0.8f, 0.0f);
        }
    }
    const auto clip = [&](const std::string& name, float duration, float from, float to)
    {
        AnimationClip animation;
        animation.name = name;
        animation.duration = duration;
        for (const float side : {-1.0f, 1.0f})
        {
            AnimationTrack track;
            track.part = side < 0.0f ? "fx_hinge_left" : "fx_hinge_right";
            AnimationKey first;
            first.time = 0.0f;
            first.rotation = {0.0f, 0.0f, side * from};
            AnimationKey last;
            last.time = duration;
            last.rotation = {0.0f, 0.0f, side * to};
            track.keys = {first, last};
            animation.tracks.push_back(track);
        }
        model.clips.push_back(animation);
    };
    clip("doors_closed", 0.1f, 0.0f, 0.0f);
    clip("doors_opening", 3.5f, 0.0f, 100.0f);
    clip("doors_open", 0.1f, 100.0f, 100.0f);
    clip("doors_closing", 3.5f, 100.0f, 0.0f);
    Join(model);
    return model;
}

std::shared_ptr<ModelAsset> Load(const std::string& name)
{
    if (name == "hangar_doors")
    {
        return std::make_shared<ModelAsset>(BayDoorsModel());
    }
    auto model = std::make_shared<ModelAsset>();
    const std::filesystem::path file = ModelPath(name);
    if (file.empty() || !model->LoadFromFile(file))
    {
        return nullptr;
    }
    if (name == "shuttle")
    {
        FitShuttle(*model);
    }
    return model;
}

} // namespace Vehicles

// One standing in the world

bool Vehicles::SameMaterial(const Material& a, const Material& b)
{
    return a.baseColor == b.baseColor && a.metallic == b.metallic && a.roughness == b.roughness && a.emissive == b.emissive && a.cutout == b.cutout && a.cover == b.cover && a.weathering == b.weathering &&
           a.emissiveTextured == b.emissiveTextured && a.reflectivity == b.reflectivity && a.baseColorTexture == b.baseColorTexture &&
           a.normalTexture == b.normalTexture && a.surfaceScale == b.surfaceScale &&
           a.surfaceKeep == b.surfaceKeep && a.surfaceNatural == b.surfaceNatural && a.surfaceOnThing == b.surfaceOnThing && a.surfaceWear == b.surfaceWear &&
           a.steepColorTexture == b.steepColorTexture && a.steepScale == b.steepScale && a.organic == b.organic;
}

Material Vehicles::MaterialOf(const ModelPart& part, const glm::vec3& colour)
{
    Material material = Material::Diffuse(colour, part.roughness);
    material.metallic = part.metallic;
    material.emissive = colour * part.emissive;
    material.glass = part.glass;
    material.surfaceOnThing = part.glass > 0.0f; // Rain on it goes with it
    if (!part.surface.empty())
    {
        material = part.surfaceWear > 0.0f ? Surfaces::ApplyWorn(material, part.surface, part.surfaceScale, part.surfaceWear)
                                           : Surfaces::Apply(material, part.surface, part.surfaceScale, part.surfaceKeep);
        material.surfaceOnThing = part.surfaceOnThing;
    }
    if (part.keepsFall < 1.0f)
    {
        material.weathering = part.keepsFall;
    }
    return material;
}

namespace
{
using Vehicles::MaterialOf;
using Vehicles::SameMaterial;

glm::mat4 Matrix(const CinePose& pose)
{
    return glm::translate(glm::mat4(1.0f), pose.position) * glm::mat4_cast(pose.rotation);
}

} // namespace

bool VehicleProp::Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, std::shared_ptr<ModelAsset> model, const CinePose& home,
                        uint32_t overlapGroup, const std::string& prefix)
{
    LoadingRest();
    Clear(scene, physics);
    if (model == nullptr)
    {
        return false;
    }
    m_model = std::move(model);
    // The box round the whole of it, as it rests (Within)
    m_lo = glm::vec3(1.0e9f);
    m_hi = glm::vec3(-1.0e9f);
    for (const ModelPart& part : m_model->parts)
    {
        if (part.name.rfind("solid_", 0) == 0 || !part.visible)
        {
            continue;
        }
        LoadingRest();
        const glm::mat4 local = m_model->PartMatrixAt(part, nullptr, 0.0f);
        for (const MeshVertex& vertex : m_model->BuildPartMesh(part).vertices)
        {
            const glm::vec3 p = glm::vec3(local * glm::vec4(vertex.position, 1.0f));
            m_lo = glm::min(m_lo, p);
            m_hi = glm::max(m_hi, p);
        }
    }
    m_home = home;
    // Merged: every part's mesh in the model's own frame
    struct Gathered
    {
        Material material;
        bool shadow = true;
        glm::ivec3 cell{0};
        MeshData mesh;
    };
    std::vector<Gathered> gathered;
    for (const ModelPart& part : m_model->parts)
    {
        LoadingRest();
        const Material material = MaterialOf(part, part.color);
        const bool collider = part.name.rfind("solid_", 0) == 0;
        if (m_merged)
        {
            if (part.visible && !collider)
            {
                const glm::mat4 local = m_model->PartMatrixAt(part, nullptr, 0.0f);
                const glm::mat3 turn(local);
                const glm::ivec3 cell = glm::ivec3(glm::floor(glm::vec3(local[3]) / 96.0f));
                const bool shadow = part.emissive <= 0.0f && part.glass <= 0.0f;
                // Its colour carried on its corners
                constexpr float kFold = 3.0f;
                Material grouped = material;
                glm::vec3 fold{1.0f};
                if (material.surfaceWear <= 0.0f && glm::all(glm::lessThanEqual(material.baseColor, glm::vec3(kFold))))
                {
                    fold = material.baseColor / kFold;
                    grouped.baseColor = glm::vec3(kFold);
                }
                auto group = std::find_if(gathered.begin(), gathered.end(), [&](const Gathered& g)
                                          { return g.cell == cell && g.shadow == shadow && SameMaterial(g.material, grouped); });
                if (group == gathered.end())
                {
                    gathered.push_back({grouped, shadow, cell, MeshData{}});
                    group = gathered.end() - 1;
                }
                const MeshData piece = m_model->BuildPartMesh(part);
                const auto base = static_cast<uint32_t>(group->mesh.vertices.size());
                const auto channel = [](uint32_t colour, int shift, float by)
                { return static_cast<uint32_t>(std::clamp(static_cast<float>((colour >> shift) & 0xFFu) * by + 0.5f, 0.0f, 255.0f)) << shift; };
                for (MeshVertex vertex : piece.vertices)
                {
                    vertex.position = glm::vec3(local * glm::vec4(vertex.position, 1.0f));
                    vertex.normal = glm::normalize(turn * vertex.normal);
                    vertex.color = channel(vertex.color, 0, fold.r) | channel(vertex.color, 8, fold.g) | channel(vertex.color, 16, fold.b) |
                                   (vertex.color & 0xFF000000u);
                    group->mesh.vertices.push_back(vertex);
                }
                for (const uint32_t index : piece.indices)
                {
                    group->mesh.indices.push_back(base + index);
                }
            }
        }
        else
        {
            // Named by where the part is in the model as well as by its name
            const MeshHandle mesh = meshes.Upload(m_model->BuildPartMesh(part), "vehicle_" + m_model->name + "_" + part.name + "#" +
                                                                                     std::to_string(&part - m_model->parts.data()));
            m_parts.push_back(scene.CreateMeshEntity(prefix + part.name, Transform{}, mesh, material));
            if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts.back()))
            {
                renderer->castsShadow = part.emissive <= 0.0f && part.glass <= 0.0f;
            }
        }
        // Solid where it rests, all but its glass, its lamps and its glow
        if (physics == nullptr || part.name.rfind("fx_", 0) == 0 || !part.visible || (part.shape == PartShape::Mesh && !part.solidMesh))
        {
            continue;
        }
        const glm::mat4 world = Matrix(home) * m_model->PartMatrixAt(part, nullptr, 0.0f);
        if (part.shape == PartShape::Mesh)
        {
            Transform where;
            where.position = glm::vec3(world[3]);
            where.rotation = glm::normalize(glm::quat_cast(glm::mat3(world)));
            const MeshData felt = m_model->BuildPartMesh(part);
            const BodyHandle shell = LoadingSliced() && felt.vertices.size() > 1500
                                         ? physics->CreateMeshBody(LoadingAside([&felt] { return PhysicsWorld::PrepareMesh(felt); }), where)
                                         : physics->CreateMeshBody(felt, where);
            if (!shell.IsValid())
            {
                continue;
            }
            physics->SetTag(shell, Surfaces::StepOfSet(part.surface, part.metallic > 0.3f));
            if (overlapGroup != 0)
            {
                physics->SetOverlapGroup(shell, overlapGroup);
            }
            m_bodies.push_back(shell);
            m_bodyParts.push_back(static_cast<size_t>(&part - m_model->parts.data()));
            m_bodyAt.push_back(where);
            m_bodyOff.push_back(0);
            continue;
        }
        Transform transform;
        transform.position = glm::vec3(world[3]);
        transform.rotation = glm::normalize(glm::quat_cast(glm::mat3(world)));
        const glm::vec3 size = part.shape == PartShape::Box ? part.size
                               : part.shape == PartShape::Sphere ? glm::vec3(part.size.x)
                                                                 : glm::vec3(part.size.x, part.size.y, part.size.x);
        const BodyHandle body = physics->CreateBox(glm::max(size * 0.5f, glm::vec3(0.005f)), transform, BodyMotion::Static);
        physics->SetTag(body, Surfaces::StepOfSet(part.surface, part.metallic > 0.3f || part.name.rfind("solid_", 0) == 0));
        if (overlapGroup != 0)
        {
            physics->SetOverlapGroup(body, overlapGroup);
        }
        m_bodies.push_back(body);
        m_bodyParts.push_back(static_cast<size_t>(&part - m_model->parts.data()));
        m_bodyAt.push_back(transform);
        m_bodyOff.push_back(0);
    }
    for (size_t i = 0; i < gathered.size(); ++i)
    {
        const MeshHandle mesh = meshes.Upload(gathered[i].mesh, "vehicle_" + prefix + m_model->name + "_merged#" + std::to_string(i));
        m_parts.push_back(scene.CreateMeshEntity(prefix + "merged", Transform{}, mesh, gathered[i].material));
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts.back()))
        {
            renderer->castsShadow = gathered[i].shadow;
        }
    }
    GoHome(scene);
    return true;
}

void VehicleProp::SetFarVisible(Scene& scene)
{
    for (const Entity entity : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->farVisible = true;
        }
    }
}

void VehicleProp::SetOverGround(Scene& scene)
{
    for (const Entity entity : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->material.overGround = true;
        }
    }
}

void VehicleProp::SetFarShadow(Scene& scene, bool cast)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->castsFarShadow = cast;
        }
    }
}

void VehicleProp::SetLevel(Scene& scene)
{
    for (const Entity entity : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->levelGeometry = true;
        }
    }
}

void VehicleProp::Clear(Scene& scene, PhysicsWorld* physics)
{
    for (const Entity part : m_parts)
    {
        scene.Destroy(part);
    }
    m_parts.clear();
    m_painted.clear();
    if (physics != nullptr)
    {
        for (const BodyHandle body : m_bodies)
        {
            physics->DestroyBody(body);
        }
    }
    m_bodies.clear();
    m_bodyParts.clear();
    m_bodyAt.clear();
    m_bodyOff.clear();
    m_restClip.clear();
    m_restTime = 0.0f;
    m_moved.clear();
    m_model = nullptr;
}

void VehicleProp::SetRest(Scene& scene, const std::string& clip, float time)
{
    if (clip == m_restClip && time == m_restTime)
    {
        return;
    }
    m_restClip = clip;
    m_restTime = time;
    if (m_model != nullptr)
    {
        Show(scene, m_shown);
    }
}

void VehicleProp::SetPartSolid(PhysicsWorld& physics, const std::string& name, bool solid)
{
    for (size_t i = 0; i < m_bodies.size() && m_model != nullptr; ++i)
    {
        if (m_model->parts[m_bodyParts[i]].name != name || (m_bodyOff[i] == 0) == solid)
        {
            continue;
        }
        m_bodyOff[i] = solid ? 0 : 1;
        // Out of the way, far under the world
        Transform at = m_bodyAt[i];
        if (!solid)
        {
            at.position.y -= 5000.0f;
        }
        physics.SetTransform(m_bodies[i], at);
    }
}

bool VehicleProp::PartSolid(const std::string& name) const
{
    for (size_t i = 0; i < m_bodies.size() && m_model != nullptr; ++i)
    {
        if (m_model->parts[m_bodyParts[i]].name == name)
        {
            return m_bodyOff[i] == 0;
        }
    }
    return false;
}

void VehicleProp::Show(Scene& scene, const CinePose& pose, const std::string& clip, float clipTime)
{
    if (m_model == nullptr)
    {
        return;
    }
    m_shown = pose;
    if (m_merged)
    {
        // All of it in one frame, the model's own
        for (const Entity entity : m_parts)
        {
            if (Transform* transform = scene.GetTransform(entity))
            {
                transform->position = pose.position;
                transform->rotation = pose.rotation;
            }
            if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
            {
                renderer->visible = !m_hidden;
            }
        }
        return;
    }
    const std::string& shown = clip.empty() ? m_restClip : clip;
    const AnimationClip* animation = shown.empty() ? nullptr : m_model->FindClip(shown);
    clipTime = clip.empty() ? m_restTime : clipTime;
    const glm::mat4 root = Matrix(pose);
    for (size_t i = 0; i < m_parts.size() && i < m_model->parts.size(); ++i)
    {
        float visible = 1.0f;
        glm::mat4 world = root * m_model->PartMatrixAt(m_model->parts[i], animation, clipTime, &visible);
        for (const auto& [prefix, moved] : m_moved)
        {
            if (m_model->parts[i].name.rfind(prefix, 0) == 0)
            {
                world = root * moved * glm::inverse(root) * world;
            }
        }
        if (Transform* transform = scene.GetTransform(m_parts[i]))
        {
            transform->position = glm::vec3(world[3]);
            transform->rotation = glm::normalize(glm::quat_cast(glm::mat3(world)));
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[i]))
        {
            bool put = false;
            for (const std::string& prefix : m_hiddenPrefixes)
            {
                put = put || m_model->parts[i].name.rfind(prefix, 0) == 0;
            }
            put = put || m_model->parts[i].name.rfind("solid_", 0) == 0;
            renderer->visible = visible > 0.5f && !m_hidden && !put;
        }
    }
}

void VehicleProp::SetPartsHidden(Scene& scene, const std::string& prefix, bool hidden)
{
    const auto found = std::find(m_hiddenPrefixes.begin(), m_hiddenPrefixes.end(), prefix);
    if (hidden == (found != m_hiddenPrefixes.end()))
    {
        return;
    }
    if (hidden)
    {
        m_hiddenPrefixes.push_back(prefix);
    }
    else
    {
        m_hiddenPrefixes.erase(found);
    }
    if (m_model != nullptr)
    {
        Show(scene, m_shown);
    }
}

void VehicleProp::SetHidden(Scene& scene, bool hidden)
{
    if (hidden == m_hidden)
    {
        return;
    }
    m_hidden = hidden;
    Show(scene, m_shown);
}

void VehicleProp::SetHeld(Scene& scene, bool held)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->held = held;
        }
    }
}

void VehicleProp::SetSkyShade(Scene& scene, const glm::vec3& about, float width)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->skyAbout = about;
            renderer->skyWidth = width;
        }
    }
}

void VehicleProp::SetNeverHidden(Scene& scene)
{
    for (const Entity entity : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->ignoresHiddenRegions = true;
        }
    }
}

Entity VehicleProp::Part(const std::string& name) const
{
    if (m_model == nullptr || m_merged)
    {
        return Entity{};
    }
    for (size_t i = 0; i < m_model->parts.size() && i < m_parts.size(); ++i)
    {
        if (m_model->parts[i].name == name)
        {
            return m_parts[i];
        }
    }
    return Entity{};
}

bool VehicleProp::Socket(const std::string& name, CinePose& out) const
{
    if (m_model == nullptr)
    {
        return false;
    }
    const ModelSocket* socket = m_model->FindSocket(name);
    if (socket == nullptr)
    {
        return false;
    }
    out.position = m_home.Apply(socket->position);
    out.rotation = m_home.rotation * socket->Rotation();
    return true;
}

bool VehicleProp::SocketShown(const std::string& name, CinePose& out) const
{
    const ModelSocket* socket = m_model != nullptr ? m_model->FindSocket(name) : nullptr;
    if (socket == nullptr)
    {
        return false;
    }
    out.position = m_shown.Apply(socket->position);
    out.rotation = m_shown.rotation * socket->Rotation();
    return true;
}

bool VehicleProp::Aboard(const glm::vec3& point) const
{
    if (m_model == nullptr)
    {
        return false;
    }
    const ModelSocket* low = m_model->FindSocket("cabin_min");
    const ModelSocket* high = m_model->FindSocket("cabin_max");
    if (low == nullptr || high == nullptr)
    {
        return false;
    }
    const glm::vec3 local = glm::inverse(m_shown.rotation) * (point - m_shown.position);
    const glm::vec3 lo = glm::min(low->position, high->position);
    const glm::vec3 hi = glm::max(low->position, high->position);
    return local.x > lo.x && local.x < hi.x && local.y > lo.y && local.y < hi.y && local.z > lo.z && local.z < hi.z;
}

void VehicleProp::Repaint(Scene& scene, const glm::vec3& from, const glm::vec3& to)
{
    if (m_model == nullptr || m_merged)
    {
        return;
    }
    const auto was = std::find_if(m_painted.begin(), m_painted.end(), [&](const auto& each) { return each.first == from; });
    if (was != m_painted.end() && was->second == to)
    {
        return;
    }
    if (was != m_painted.end())
    {
        was->second = to;
    }
    else
    {
        m_painted.emplace_back(from, to);
    }
    for (size_t i = 0; i < m_parts.size() && i < m_model->parts.size(); ++i)
    {
        MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[i]);
        if (renderer != nullptr && glm::all(glm::lessThan(glm::abs(m_model->parts[i].color - from), glm::vec3(0.004f))))
        {
            renderer->material.baseColor = MaterialOf(m_model->parts[i], to).baseColor;
        }
    }
}

void VehicleProp::SetWeathering(Scene& scene, float weathering)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->material.weathering = weathering;
        }
    }
}

void VehicleProp::SetWeatheringOf(Scene& scene, const std::string& name, float weathering)
{
    for (size_t i = 0; m_model != nullptr && i < m_parts.size() && i < m_model->parts.size(); ++i)
    {
        const ModelPart& part = m_model->parts[i];
        MeshRenderer* renderer = part.parent == name || part.name.starts_with(name) ? scene.GetMeshRenderer(m_parts[i]) : nullptr;
        if (renderer != nullptr)
        {
            renderer->material.weathering = weathering;
        }
    }
}

void VehicleProp::SetSliding(Scene& scene, const glm::vec3& slid, const glm::vec3& slides)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part); renderer != nullptr && renderer->material.glass > 0.0f)
        {
            const Transform* place = scene.GetTransform(part);
            const glm::quat own = place != nullptr ? glm::inverse(place->rotation) * m_shown.rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            renderer->material.slid = own * slid;
            renderer->material.slides = own * slides;
        }
    }
}

bool VehicleProp::WithinHome(const glm::vec3& point, float margin) const
{
    if (m_model == nullptr)
    {
        return false;
    }
    const glm::vec3 local = glm::inverse(m_home.rotation) * (point - m_home.position);
    return glm::all(glm::greaterThan(local, m_lo - glm::vec3(margin))) && glm::all(glm::lessThan(local, m_hi + glm::vec3(margin)));
}

bool VehicleProp::Within(const glm::vec3& point, float margin) const
{
    if (m_model == nullptr)
    {
        return false;
    }
    const glm::vec3 local = glm::inverse(m_shown.rotation) * (point - m_shown.position);
    return glm::all(glm::greaterThan(local, m_lo - glm::vec3(margin))) && glm::all(glm::lessThan(local, m_hi + glm::vec3(margin)));
}

} // namespace pred
