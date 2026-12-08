#include "Game/World/Cargo.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace pred
{

namespace Cargo
{

namespace
{

ModelPart& Box(ModelAsset& model, const std::string& name, const glm::vec3& lo, const glm::vec3& hi, const glm::vec3& colour, float roughness,
               float metallic = 0.0f)
{
    ModelPart part;
    part.name = name;
    part.shape = PartShape::Box;
    part.position = (lo + hi) * 0.5f;
    part.size = glm::abs(hi - lo);
    part.color = colour;
    part.roughness = roughness;
    part.metallic = metallic;
    model.parts.push_back(part);
    return model.parts.back();
}

// A cylinder about `centre`, upright, or lying along z or along x.
enum class Lying
{
    Upright,
    AlongZ,
    AlongX
};

ModelPart& Cylinder(ModelAsset& model, const std::string& name, const glm::vec3& centre, float diameter, float length, Lying lying,
                    const glm::vec3& colour, float roughness, float metallic = 0.0f)
{
    ModelPart part;
    part.name = name;
    part.shape = PartShape::Cylinder;
    part.position = centre;
    part.size = {diameter, length, diameter};
    // Only about x and then y, so a prop turned about y stays right (Place).
    part.rotation = lying == Lying::Upright ? glm::vec3(0.0f) : lying == Lying::AlongZ ? glm::vec3(90.0f, 0.0f, 0.0f) : glm::vec3(90.0f, 90.0f, 0.0f);
    part.color = colour;
    part.roughness = roughness;
    part.metallic = metallic;
    model.parts.push_back(part);
    return model.parts.back();
}

// Painted metal, worn (Material::surfaceWear): the scratched paint set, laid on the thing itself.
void Worn(ModelPart& part, float wear)
{
    part.surface = "painted_metal";
    part.surfaceScale = 0.8f;
    part.surfaceOnThing = true;
    part.surfaceWear = wear;
}

} // namespace

ModelAsset Drum(const glm::vec3& colour)
{
    ModelAsset model;
    model.name = "drum";
    const float d = 0.572f;
    const float h = 0.88f;
    Worn(Cylinder(model, "drum_body", {0.0f, h * 0.5f, 0.0f}, d, h - 0.02f, Lying::Upright, colour, 0.5f, 0.35f), 0.6f);
    // The chimes, top and bottom: the lid is the top one's face.
    Worn(Cylinder(model, "drum_chime", {0.0f, 0.0125f, 0.0f}, d + 0.014f, 0.025f, Lying::Upright, colour * 0.9f, 0.5f, 0.35f), 0.8f);
    Worn(Cylinder(model, "drum_chime", {0.0f, h - 0.0125f, 0.0f}, d + 0.014f, 0.025f, Lying::Upright, colour * 0.9f, 0.5f, 0.35f), 0.8f);
    for (const float y : {h / 3.0f, h * 2.0f / 3.0f})
    {
        Worn(Cylinder(model, "drum_hoop", {0.0f, y, 0.0f}, d + 0.026f, 0.03f, Lying::Upright, colour * 0.9f, 0.5f, 0.35f), 0.9f);
    }
    const glm::vec3 bung{0.25f, 0.25f, 0.26f};
    Cylinder(model, "drum_bung", {0.17f, h + 0.006f, 0.0f}, 0.07f, 0.012f, Lying::Upright, bung, 0.5f, 0.7f);
    Cylinder(model, "drum_bung", {-0.17f, h + 0.005f, 0.06f}, 0.045f, 0.01f, Lying::Upright, bung, 0.5f, 0.7f);
    return model;
}

ModelAsset WrappedPallet(float high)
{
    ModelAsset model;
    model.name = "pallet";
    const glm::vec3 wood{0.46f, 0.35f, 0.22f};
    const auto plank = [&](int i) { return wood * (0.85f + 0.06f * static_cast<float>((i * 7) % 4)); };
    int n = 0;
    for (const float z : {-0.45f, 0.0f, 0.45f})
    {
        Box(model, "pallet_board", {-0.6f, 0.0f, z - 0.05f}, {0.6f, 0.022f, z + 0.05f}, plank(n++), 0.88f);
        for (const float x : {-0.55f, 0.0f, 0.55f})
        {
            Box(model, "pallet_block", {x - 0.05f, 0.022f, z - 0.05f}, {x + 0.05f, 0.1f, z + 0.05f}, plank(n++) * 0.9f, 0.9f);
        }
    }
    for (const float x : {-0.55f, 0.0f, 0.55f})
    {
        Box(model, "pallet_stringer", {x - 0.05f, 0.1f, -0.5f}, {x + 0.05f, 0.122f, 0.5f}, plank(n++), 0.88f);
    }
    for (int i = 0; i < 7; ++i)
    {
        const float z = -0.45f + static_cast<float>(i) * 0.15f;
        Box(model, "pallet_deck", {-0.6f, 0.122f, z - 0.05f}, {0.6f, 0.144f, z + 0.05f}, plank(n++), 0.85f);
    }
    // The load: cartons two by two in layers, each a little apart, and two straps over it all.
    const float base = 0.144f;
    const int layers = std::max(1, static_cast<int>(std::round(high / 0.35f)));
    const float layer = high / static_cast<float>(layers);
    const glm::vec3 card{0.56f, 0.45f, 0.31f};
    for (int l = 0; l < layers; ++l)
    {
        const float y0 = base + layer * static_cast<float>(l);
        int c = 0;
        for (const float sx : {-1.0f, 1.0f})
        {
            for (const float sz : {-1.0f, 1.0f})
            {
                const glm::vec3 lo{sx < 0.0f ? -0.56f : 0.004f, y0, sz < 0.0f ? -0.47f : 0.004f};
                const glm::vec3 hi{sx < 0.0f ? -0.004f : 0.56f, y0 + layer - 0.004f, sz < 0.0f ? -0.004f : 0.47f};
                Box(model, "pallet_carton", lo, hi, card * (0.9f + 0.05f * static_cast<float>((l + c++) % 3)), 0.92f);
            }
        }
    }
    const float top = base + high - 0.004f;
    const glm::vec3 strap{0.1f, 0.16f, 0.3f};
    for (const float x : {-0.3f, 0.3f})
    {
        Box(model, "pallet_strap", {x - 0.025f, top, -0.476f}, {x + 0.025f, top + 0.006f, 0.476f}, strap, 0.6f);
        for (const float sz : {-1.0f, 1.0f})
        {
            const float z0 = sz < 0.0f ? -0.476f : 0.47f;
            Box(model, "pallet_strap", {x - 0.025f, base, z0}, {x + 0.025f, top, z0 + 0.006f}, strap, 0.6f);
        }
    }
    return model;
}

ModelAsset ShippingContainer(float length, const glm::vec3& colour)
{
    ModelAsset model;
    model.name = "shipping_container";
    const float w = 1.22f;
    const float h = 2.59f;
    const float l = length * 0.5f;
    const float post = 0.16f;
    const float rail = 0.16f;
    const glm::vec3 frame = colour * 0.82f;
    const glm::vec3 steel{0.17f, 0.17f, 0.18f};

    // The shell, one mesh of plate and corrugations: the sides' ribs upright every 28 cm, standing out to the frame's face;
    // the closed end's the same; the roof's across, shallower, every half metre.
    MeshData shell;
    const auto plate = [&](const glm::vec3& lo, const glm::vec3& hi)
    { shell.Append(Primitives::Box(glm::abs(hi - lo)), glm::translate(glm::mat4(1.0f), (lo + hi) * 0.5f)); };
    for (const float s : {-1.0f, 1.0f})
    {
        const float inner = s * (w - 0.06f);
        const float face = s * (w - 0.035f);
        const float out = s * (w - 0.006f);
        plate({std::min(inner, face), rail, -l + post}, {std::max(inner, face), h - rail, l - post});
        for (float z = -l + post + 0.14f; z < l - post - 0.07f; z += 0.28f)
        {
            plate({std::min(face, out), rail, z - 0.07f}, {std::max(face, out), h - rail, z + 0.07f});
        }
    }
    plate({-w + post, rail, -l + 0.035f}, {w - post, h - rail, -l + 0.06f});
    for (float x = -w + post + 0.14f; x < w - post - 0.07f; x += 0.28f)
    {
        plate({x - 0.07f, rail, -l + 0.006f}, {x + 0.07f, h - rail, -l + 0.035f});
    }
    plate({-w + 0.1f, h - 0.07f, -l + post}, {w - 0.1f, h - 0.05f, l - post});
    for (float z = -l + post + 0.25f; z < l - post - 0.1f; z += 0.5f)
    {
        plate({-w + 0.12f, h - 0.05f, z - 0.12f}, {w - 0.12f, h - 0.025f, z + 0.12f});
    }
    ModelPart& skin = model.parts.emplace_back();
    skin.name = "container_shell";
    skin.shape = PartShape::Mesh;
    skin.size = glm::vec3(1.0f);
    skin.mesh = std::move(shell);
    skin.color = colour;
    skin.roughness = 0.6f;
    skin.metallic = 0.4f;
    Worn(skin, 0.6f);

    // The frame: a post at each corner, rails along the sides and across the ends top and bottom, a casting at each corner
    // standing a little proud of it all; underneath, the floor's cross members.
    for (const float sx : {-1.0f, 1.0f})
    {
        for (const float sz : {-1.0f, 1.0f})
        {
            const float x0 = sx < 0.0f ? -w : w - post;
            const float z0 = sz < 0.0f ? -l : l - post;
            Worn(Box(model, "container_post", {x0, 0.006f, z0}, {x0 + post, h, z0 + post}, frame, 0.6f, 0.4f), 0.7f);
            for (const float y : {0.0f, h - 0.118f})
            {
                const float cx = sx < 0.0f ? -w - 0.006f : w - 0.172f;
                const float cz = sz < 0.0f ? -l - 0.012f : l - 0.15f;
                Box(model, "container_casting", {cx, y, cz}, {cx + 0.178f, y + 0.124f, cz + 0.162f},
                    steel, 0.7f, 0.6f);
            }
        }
        for (const float y : {0.006f, h - rail})
        {
            const float x0 = sx < 0.0f ? -w : w - 0.11f;
            Worn(Box(model, "container_rail", {x0, y, -l + post}, {x0 + 0.11f, y + rail, l - post}, frame, 0.6f, 0.4f), 0.7f);
        }
    }
    for (const float sz : {-1.0f, 1.0f})
    {
        for (const float y : {0.006f, h - rail})
        {
            const float z0 = sz < 0.0f ? -l : l - 0.11f;
            Worn(Box(model, "container_end_rail", {-w + post, y, z0}, {w - post, y + rail, z0 + 0.11f}, frame, 0.6f, 0.4f), 0.7f);
        }
    }
    Box(model, "container_floor", {-w + 0.11f, 0.03f, -l + post}, {w - 0.11f, rail - 0.01f, l - post}, steel * 0.7f, 0.85f, 0.3f);

    // The doors at the +z end: two leaves a little in from the frame, each with stiffeners across it, two locking bars
    // up it in their cams top and bottom, and a handle on each bar.
    for (const float s : {-1.0f, 1.0f})
    {
        const float x0 = s < 0.0f ? -w + post + 0.004f : 0.004f;
        const float x1 = s < 0.0f ? -0.004f : w - post - 0.004f;
        Worn(Box(model, "container_door", {x0, rail, l - 0.07f}, {x1, h - rail, l - 0.035f}, colour, 0.6f, 0.4f), 0.55f);
        for (const float y : {0.75f, h - 0.75f})
        {
            Worn(Box(model, "container_door_rib", {x0 + 0.03f, y - 0.05f, l - 0.035f}, {x1 - 0.03f, y + 0.05f, l - 0.015f}, colour * 0.92f, 0.6f, 0.4f),
                 0.6f);
        }
        for (const float x : {s * 0.18f, s * (w - post - 0.3f)})
        {
            Cylinder(model, "container_bar", {x, h * 0.5f, l - 0.002f}, 0.035f, h - 0.36f, Lying::Upright, steel, 0.5f, 0.7f);
            for (const float y : {0.22f, h - 0.22f})
            {
                Box(model, "container_cam", {x - 0.045f, y - 0.05f, l - 0.03f}, {x + 0.045f, y + 0.05f, l + 0.03f}, steel, 0.55f, 0.7f);
            }
            Box(model, "container_handle", {x - 0.025f, 1.05f, l - 0.002f}, {x + 0.025f, 1.32f, l + 0.06f}, steel, 0.5f, 0.7f);
        }
    }
    return model;
}

void Place(ModelAsset& into, const ModelAsset& prop, const glm::vec3& at, float yawDegrees, const std::string& prefix)
{
    const glm::quat turn = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    for (ModelPart part : prop.parts)
    {
        part.name = prefix + part.name;
        part.position = at + turn * part.position;
        part.rotation.y += yawDegrees;
        into.parts.push_back(std::move(part));
    }
}

std::vector<std::pair<Material, MeshData>> Drawn(const ModelAsset& prop)
{
    std::vector<std::pair<Material, MeshData>> gathered;
    for (const ModelPart& part : prop.parts)
    {
        Material material = Material::Diffuse(part.color, part.roughness);
        material.metallic = part.metallic;
        if (!part.surface.empty())
        {
            material = part.surfaceWear > 0.0f ? Surfaces::ApplyWorn(material, part.surface, part.surfaceScale, part.surfaceWear)
                                               : Surfaces::Apply(material, part.surface, part.surfaceScale, part.surfaceKeep);
            material.surfaceOnThing = part.surfaceOnThing;
        }
        auto group = std::find_if(gathered.begin(), gathered.end(), [&](const std::pair<Material, MeshData>& g)
                                  { return g.first.baseColor == material.baseColor && g.first.metallic == material.metallic &&
                                           g.first.roughness == material.roughness && g.first.surfaceWear == material.surfaceWear &&
                                           g.first.baseColorTexture == material.baseColorTexture; });
        if (group == gathered.end())
        {
            gathered.emplace_back(material, MeshData{});
            group = gathered.end() - 1;
        }
        const glm::mat4 local = part.LocalMatrix();
        const glm::mat3 turn(local);
        const MeshData piece = prop.BuildPartMesh(part);
        const auto base = static_cast<uint32_t>(group->second.vertices.size());
        for (MeshVertex vertex : piece.vertices)
        {
            vertex.position = glm::vec3(local * glm::vec4(vertex.position, 1.0f));
            vertex.normal = glm::normalize(turn * vertex.normal);
            group->second.vertices.push_back(vertex);
        }
        for (const uint32_t index : piece.indices)
        {
            group->second.indices.push_back(base + index);
        }
    }
    return gathered;
}

void Bounds(const ModelAsset& prop, glm::vec3& lo, glm::vec3& hi)
{
    lo = glm::vec3(std::numeric_limits<float>::max());
    hi = glm::vec3(std::numeric_limits<float>::lowest());
    for (const ModelPart& part : prop.parts)
    {
        const glm::mat4 local = part.LocalMatrix();
        for (const MeshVertex& vertex : prop.BuildPartMesh(part).vertices)
        {
            const glm::vec3 p = glm::vec3(local * glm::vec4(vertex.position, 1.0f));
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
    }
    if (prop.parts.empty())
    {
        lo = hi = glm::vec3(0.0f);
    }
}

} // namespace Cargo

} // namespace pred
