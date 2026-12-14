#include "Game/Items/ItemAppearance.h"

#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponDatabase.h"

#include <array>
#include <cmath>
#include <map>
#include <string>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace pred
{

namespace
{

// A device: a case lying flat, its screen on its top face mapped to the whole of its texture, every other face mapped to
// the texture's corner, which is painted the case's colour; and a grip under the tracker, held like a pistol.
MeshData DeviceMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 size = definition.size;
    const auto caseUv = [](MeshData piece)
    {
        for (MeshVertex& vertex : piece.vertices)
        {
            vertex.uv = {0.004f, 0.004f};
        }
        return piece;
    };
    mesh.Append(caseUv(Primitives::Box(size)), glm::mat4(1.0f));
    // The screen: a little proud of the top, inset from its edges.
    const float w = size.x * 0.43f;
    const float d = size.z * 0.42f;
    const float y = size.y * 0.5f + 0.002f;
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    mesh.vertices.push_back(MeshVertex{{-w, y, -d}, up, {0.02f, 0.02f}});
    mesh.vertices.push_back(MeshVertex{{w, y, -d}, up, {0.98f, 0.02f}});
    mesh.vertices.push_back(MeshVertex{{w, y, d}, up, {0.98f, 0.98f}});
    mesh.vertices.push_back(MeshVertex{{-w, y, d}, up, {0.02f, 0.98f}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
    if (definition.device == "finder")
    {
        // A grip under it, and its aerial up out of its far end.
        const glm::vec3 grip{size.x * 0.28f, size.x * 0.75f, size.z * 0.34f};
        mesh.Append(caseUv(Primitives::Box(grip)),
                    glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -size.y * 0.5f - grip.y * 0.45f, size.z * 0.12f)) *
                        glm::mat4_cast(glm::angleAxis(glm::radians(-18.0f), glm::vec3(1.0f, 0.0f, 0.0f))));
        mesh.Append(caseUv(Primitives::Box({0.008f, 0.008f, 0.22f})), glm::translate(glm::mat4(1.0f), glm::vec3(size.x * 0.32f, size.y * 0.3f, -size.z * 0.5f - 0.1f)));
    }
    if (definition.device == "tracker")
    {
        const glm::vec3 grip{size.x * 0.28f, size.x * 0.75f, size.z * 0.34f};
        mesh.Append(caseUv(Primitives::Box(grip)),
                    glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -size.y * 0.5f - grip.y * 0.45f, size.z * 0.12f)) *
                        glm::mat4_cast(glm::angleAxis(glm::radians(-18.0f), glm::vec3(1.0f, 0.0f, 0.0f))));
    }
    return mesh;
}

// A box `size` with its middle at `at`, added to `mesh`.
void AddBox(MeshData& mesh, const glm::vec3& size, const glm::vec3& at)
{
    mesh.Append(Primitives::Box(size), glm::translate(glm::mat4(1.0f), at));
}

// The tools (Phase 5), each within its size: a multitool -- two handles side by side and the pliers' jaws out of the front; a circuit
// tester -- its case, the screen proud of its top, and its two probes out of the front.
MeshData ToolMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 size = definition.size;
    if (definition.key == "multitool")
    {
        const float handle = size.z * 0.68f;
        AddBox(mesh, {size.x * 0.46f, size.y, handle}, {size.x * 0.26f, 0.0f, size.z * 0.5f - handle * 0.5f});
        AddBox(mesh, {size.x * 0.46f, size.y, handle}, {-size.x * 0.26f, 0.0f, size.z * 0.5f - handle * 0.5f});
        const float jaw = size.z - handle;
        AddBox(mesh, {size.x * 0.22f, size.y * 0.7f, jaw}, {size.x * 0.12f, 0.0f, -size.z * 0.5f + jaw * 0.5f});
        AddBox(mesh, {size.x * 0.22f, size.y * 0.7f, jaw}, {-size.x * 0.12f, 0.0f, -size.z * 0.5f + jaw * 0.5f});
        return mesh;
    }
    const float body = size.z * 0.7f;
    AddBox(mesh, {size.x, size.y, body}, {0.0f, 0.0f, size.z * 0.5f - body * 0.5f});
    AddBox(mesh, {size.x * 0.7f, 0.004f, body * 0.34f}, {0.0f, size.y * 0.5f + 0.002f, size.z * 0.5f - body * 0.3f});
    const float probe = size.z - body;
    AddBox(mesh, {0.006f, 0.006f, probe}, {size.x * 0.28f, 0.0f, -size.z * 0.5f + probe * 0.5f});
    AddBox(mesh, {0.006f, 0.006f, probe}, {-size.x * 0.28f, 0.0f, -size.z * 0.5f + probe * 0.5f});
    return mesh;
}

// A survey marker, folded (Phase 6), lying along its length (z): its stake, its head at one end, the collar and its three legs
// folded along the stake.
MeshData MarkerMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 size = definition.size;
    const float head = 0.12f;
    AddBox(mesh, {0.034f, 0.034f, size.z - head}, {0.0f, 0.0f, -head * 0.5f});
    AddBox(mesh, {size.x, size.y * 0.85f, head}, {0.0f, 0.0f, size.z * 0.5f - head * 0.5f});
    AddBox(mesh, {0.075f, 0.075f, 0.055f}, {0.0f, 0.0f, size.z * 0.5f - head - 0.25f});
    for (int leg = 0; leg < 3; ++leg)
    {
        const float angle = static_cast<float>(leg) * 2.0944f;
        AddBox(mesh, {0.022f, 0.022f, 0.74f}, {std::sin(angle) * 0.042f, std::cos(angle) * 0.042f, size.z * 0.5f - head - 0.25f - 0.37f});
    }
    return mesh;
}

// A medical kit: a case standing on its edge as it is carried by the handle along its top, its corners cut, the line where it opens
// round its middle, two catches, and a red cross on each face. Its colours on its corners, over a white material.
MeshData MedkitMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const auto add = [&mesh](const glm::vec3& size, const glm::vec3& at, uint32_t colour)
    {
        MeshData piece = Primitives::Box(size);
        for (MeshVertex& vertex : piece.vertices)
        {
            vertex.color = colour;
        }
        mesh.Append(piece, glm::translate(glm::mat4(1.0f), at));
    };
    constexpr uint32_t kCase = 0xFFFFFFFFu;
    constexpr uint32_t kDark = 0xFF2E2A28u;
    constexpr uint32_t kRed = 0xFF1C1CB4u;
    const glm::vec3 size = definition.size;
    // (The case two boxes crossed, so its corners are stepped in; the handle takes the top of its height.)
    const float tall = size.z - 0.032f;
    const float z = 0.016f;
    const float half = size.y * 0.5f - 0.004f;
    for (const float side : {-1.0f, 1.0f})
    {
        add({size.x, half - 0.002f, tall - 0.024f}, {0.0f, side * (half * 0.5f + 0.001f), z}, kCase);
        add({size.x - 0.024f, half - 0.002f, tall}, {0.0f, side * (half * 0.5f + 0.001f), z}, kCase);
        // (The cross, and its raised panel.)
        add({size.x - 0.06f, 0.003f, tall - 0.04f}, {0.0f, side * (half + 0.0005f), z}, kCase);
        add({0.078f, 0.003f, 0.026f}, {0.0f, side * (half + 0.0022f), z}, kRed);
        add({0.026f, 0.003f, 0.078f}, {0.0f, side * (half + 0.0022f), z}, kRed);
        // (A catch on the top edge, either side of the handle.)
        add({0.026f, 0.034f, 0.008f}, {side * size.x * 0.36f, 0.0f, z - tall * 0.5f - 0.002f}, kDark);
        // (The handle's posts.)
        add({0.012f, 0.02f, 0.026f}, {side * 0.05f, 0.0f, z - tall * 0.5f - 0.012f}, kDark);
    }
    add({size.x - 0.01f, 0.006f, tall - 0.01f}, {0.0f, 0.0f, z}, kDark);
    add({0.112f, 0.022f, 0.012f}, {0.0f, 0.0f, z - tall * 0.5f - 0.026f}, kDark);
    return mesh;
}

// A shape added to `mesh`, its middle at `at`, turned by `turn`, painted `tone` (a share of the item's own colour).
void AddPainted(MeshData& mesh, MeshData piece, const glm::vec3& at, const glm::vec3& tone, const glm::quat& turn = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
{
    const auto byte = [](float value) { return static_cast<uint32_t>(std::lround(glm::clamp(value, 0.0f, 1.0f) * 255.0f)); };
    const uint32_t colour = 0xFF000000u | (byte(tone.b) << 16) | (byte(tone.g) << 8) | byte(tone.r);
    for (MeshVertex& vertex : piece.vertices)
    {
        vertex.color = colour;
    }
    mesh.Append(piece, glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn));
}

// A piece of broken rock: a round one with its corners pushed in and out, and every face flat.
MeshData Chunk(const glm::vec3& radii, uint32_t seed)
{
    const MeshData round = Primitives::Ellipsoid(radii, 9, 6);
    const auto place = [&](uint32_t index)
    {
        const glm::vec3 p = round.vertices[index].position;
        // (By where the corner is, so the corners that meet stay met.)
        const glm::ivec3 cell = glm::ivec3(glm::round(p * 2000.0f));
        uint32_t hash = seed * 0x9E3779B9u ^ static_cast<uint32_t>(cell.x) * 73856093u ^ static_cast<uint32_t>(cell.y) * 19349663u ^ static_cast<uint32_t>(cell.z) * 83492791u;
        hash = (hash ^ (hash >> 15)) * 0x2C1B3C6Du;
        hash ^= hash >> 12;
        return p * (0.74f + 0.26f * static_cast<float>(hash & 0xFFFFu) / 65535.0f);
    };
    MeshData rock;
    for (size_t i = 0; i + 2 < round.indices.size(); i += 3)
    {
        const std::array<glm::vec3, 3> corners{place(round.indices[i]), place(round.indices[i + 1]), place(round.indices[i + 2])};
        const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
        if (glm::length(across) < 1.0e-9f)
        {
            continue;
        }
        const glm::vec3 out = glm::normalize(across) * (glm::dot(across, corners[0] + corners[1] + corners[2]) < 0.0f ? -1.0f : 1.0f);
        for (const glm::vec3& corner : corners)
        {
            rock.indices.push_back(static_cast<uint32_t>(rock.vertices.size()));
            rock.vertices.push_back(MeshVertex{corner, out, {corner.x, corner.z}});
        }
    }
    return rock;
}

// What is dug up, each within its size: ore in broken lumps, crystals standing out of the rock they grew on, and regolith and anything
// living in a capped jar.
MeshData SampleMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 half = definition.size * 0.5f;
    if (definition.key == "res_crystal")
    {
        AddPainted(mesh, Chunk({half.x, half.y * 0.5f, half.z}, 5), {0.0f, -half.y * 0.55f, 0.0f}, {0.3f, 0.29f, 0.26f});
        struct Spike
        {
            glm::vec2 at;
            float tall;
            float wide;
            glm::vec2 lean;
        };
        for (const Spike& spike : {Spike{{0.0f, 0.0f}, 0.115f, 0.021f, {4.0f, -6.0f}}, Spike{{0.042f, 0.012f}, 0.085f, 0.016f, {8.0f, -26.0f}},
                                   Spike{{-0.04f, 0.02f}, 0.078f, 0.015f, {14.0f, 24.0f}}, Spike{{0.008f, -0.044f}, 0.07f, 0.014f, {-28.0f, -4.0f}},
                                   Spike{{-0.022f, 0.05f}, 0.05f, 0.011f, {34.0f, 12.0f}}})
        {
            const glm::quat turn = glm::angleAxis(glm::radians(spike.lean.x), glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(glm::radians(spike.lean.y), glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::vec3 foot{spike.at.x, -half.y * 0.5f, spike.at.y};
            const float shaft = spike.tall * 0.74f;
            AddPainted(mesh, Primitives::Frustum(spike.wide, spike.wide * 0.9f, shaft, 6), foot + turn * glm::vec3(0.0f, shaft * 0.5f, 0.0f), glm::vec3(0.86f), turn);
            AddPainted(mesh, Primitives::Frustum(spike.wide * 0.9f, 0.0f, spike.tall - shaft, 6), foot + turn * glm::vec3(0.0f, (spike.tall + shaft) * 0.5f, 0.0f), glm::vec3(1.0f), turn);
        }
        return mesh;
    }
    if (definition.key == "res_iron" || definition.key == "res_copper")
    {
        const uint32_t seed = definition.key == "res_iron" ? 11u : 23u;
        AddPainted(mesh, Chunk({half.x * 0.78f, half.y * 0.95f, half.z * 0.8f}, seed), {-half.x * 0.18f, 0.0f, half.z * 0.1f}, glm::vec3(0.8f));
        AddPainted(mesh, Chunk({half.x * 0.46f, half.y * 0.6f, half.z * 0.5f}, seed + 1), {half.x * 0.54f, -half.y * 0.38f, -half.z * 0.36f}, glm::vec3(1.0f));
        AddPainted(mesh, Chunk({half.x * 0.34f, half.y * 0.42f, half.z * 0.34f}, seed + 2), {half.x * 0.5f, -half.y * 0.56f, half.z * 0.56f}, glm::vec3(0.55f));
        return mesh;
    }
    // The jar lying on its side, its caps at either end and what is in it between.
    const glm::quat lying = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    const float radius = half.y * 0.86f;
    AddPainted(mesh, Primitives::Cylinder(radius * 0.9f, half.x * 1.5f, 20), glm::vec3(0.0f), glm::vec3(0.9f), lying);
    for (const float side : {-1.0f, 1.0f})
    {
        AddPainted(mesh, Primitives::Cylinder(radius, half.x * 0.3f, 20), {side * half.x * 0.8f, 0.0f, 0.0f}, glm::vec3(0.16f), lying);
        AddPainted(mesh, Primitives::Cylinder(half.y, half.x * 0.09f, 20), {side * half.x * 0.68f, 0.0f, 0.0f}, glm::vec3(0.3f), lying);
        AddPainted(mesh, Primitives::Box({half.x * 1.3f, 0.008f, 0.012f}), {0.0f, 0.0f, side * radius * 0.94f}, glm::vec3(0.22f));
    }
    AddPainted(mesh, Primitives::Box({half.x * 1.3f, 0.012f, 0.008f}), {0.0f, radius * 0.94f, 0.0f}, glm::vec3(0.22f));
    return mesh;
}

// Salvage, each within its size: an electric motor on its feet, a pump with its two flanges, and a reactor's cell in its cage.
MeshData SalvageMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 half = definition.size * 0.5f;
    const glm::quat along = glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::quat across = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    constexpr glm::vec3 kSteel{0.62f, 0.64f, 0.65f};
    constexpr glm::vec3 kDark{0.12f, 0.12f, 0.13f};
    if (definition.key == "salvage_motor")
    {
        const glm::vec3 body{0.2f, 0.27f, 0.32f};
        const float radius = half.y * 0.74f;
        const float y = half.y - radius - 0.028f;
        AddPainted(mesh, Primitives::Cylinder(radius, half.z * 1.16f, 24), {0.0f, y, 0.03f}, body, along);
        // (Its cooling fins, its end bells, the fan's cowl and its shaft.)
        for (int fin = 0; fin < 18; ++fin)
        {
            const float angle = static_cast<float>(fin) / 18.0f * 6.2832f;
            const glm::quat turn = glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f));
            AddPainted(mesh, Primitives::Box({0.007f, 0.018f, half.z * 0.98f}), glm::vec3(0.0f, y, 0.03f) + turn * glm::vec3(0.0f, radius + 0.005f, 0.0f), body * 0.85f, turn);
        }
        AddPainted(mesh, Primitives::Cylinder(radius + 0.012f, 0.03f, 24), {0.0f, y, 0.03f - half.z * 0.58f}, kSteel * 0.6f, along);
        AddPainted(mesh, Primitives::Cylinder(radius + 0.012f, 0.06f, 24), {0.0f, y, half.z - 0.032f}, kDark, along);
        AddPainted(mesh, Primitives::Cylinder(radius * 0.45f, 0.03f, 16), {0.0f, y, 0.0f - half.z * 0.58f}, kSteel * 0.5f, along);
        AddPainted(mesh, Primitives::Cylinder(0.018f, 0.11f, 12), {0.0f, y, -half.z + 0.055f}, kSteel, along);
        // (The box its cable went into, with the cable cut short, and its two feet.)
        AddPainted(mesh, Primitives::Box({0.06f, 0.075f, 0.1f}), {half.x - 0.03f, y + 0.02f, 0.03f}, body * 1.2f);
        AddPainted(mesh, Primitives::Cylinder(0.011f, 0.06f, 10), {half.x - 0.03f, y - 0.045f, 0.03f}, kDark);
        for (const float side : {-1.0f, 1.0f})
        {
            AddPainted(mesh, Primitives::Box({0.07f, 0.022f, 0.2f}), {side * 0.1f, -half.y + 0.011f, 0.03f}, body * 0.8f);
            AddPainted(mesh, Primitives::Box({0.022f, 0.08f, 0.2f}), {side * 0.086f, -half.y + 0.058f, 0.03f}, body * 0.8f);
        }
        return mesh;
    }
    if (definition.key == "salvage_pump")
    {
        const glm::vec3 body{0.2f, 0.34f, 0.3f};
        AddPainted(mesh, Primitives::Box({half.x * 1.9f, 0.03f, half.z * 1.5f}), {0.0f, -half.y + 0.015f, 0.0f}, kDark * 1.4f);
        // (The round case, its bolted cover, the outlet up and the inlet out of its side, and the drive behind.)
        const glm::vec3 middle{-0.06f, -half.y + 0.15f, 0.03f};
        AddPainted(mesh, Primitives::Cylinder(0.118f, 0.12f, 28), middle, body, along);
        AddPainted(mesh, Primitives::Cylinder(0.094f, 0.03f, 28), middle + glm::vec3(0.0f, 0.0f, 0.072f), body * 1.25f, along);
        for (int bolt = 0; bolt < 8; ++bolt)
        {
            const float angle = (static_cast<float>(bolt) + 0.5f) / 8.0f * 6.2832f;
            AddPainted(mesh, Primitives::Cylinder(0.008f, 0.014f, 6), middle + glm::vec3(std::cos(angle) * 0.078f, std::sin(angle) * 0.078f, 0.092f), kSteel, along);
        }
        AddPainted(mesh, Primitives::Cylinder(0.034f, 0.05f, 18), middle + glm::vec3(0.0f, 0.0f, 0.1f), kSteel * 0.7f, along);
        AddPainted(mesh, Primitives::Cylinder(0.038f, 0.16f, 18), {middle.x - 0.06f, half.y - 0.09f, middle.z}, body);
        AddPainted(mesh, Primitives::Cylinder(0.064f, 0.02f, 20), {middle.x - 0.06f, half.y - 0.01f, middle.z}, kSteel * 0.75f);
        AddPainted(mesh, Primitives::Cylinder(0.074f, 0.2f, 20), {half.x - 0.1f, middle.y, middle.z - 0.0f}, glm::vec3(0.3f, 0.3f, 0.31f), across);
        AddPainted(mesh, Primitives::Cylinder(0.08f, 0.025f, 20), {half.x - 0.0125f, middle.y, middle.z}, kDark, across);
        AddPainted(mesh, Primitives::Box({0.07f, 0.05f, 0.08f}), {half.x - 0.1f, middle.y + 0.085f, middle.z}, kDark * 1.6f);
        AddPainted(mesh, Primitives::Box({0.14f, 0.09f, 0.1f}), {middle.x, middle.y - 0.09f, middle.z - 0.09f}, body * 0.7f);
        return mesh;
    }
    // The cell, upright in four bars between two plates, with a handle over the top.
    AddPainted(mesh, Primitives::Cylinder(0.088f, half.y * 1.3f, 24), {0.0f, -0.015f, 0.0f}, {0.5f, 0.42f, 0.16f});
    for (const float at : {-0.075f, -0.015f, 0.045f})
    {
        AddPainted(mesh, Primitives::Cylinder(0.096f, 0.014f, 24), {0.0f, at, 0.0f}, kSteel * 0.7f);
    }
    for (const float end : {-1.0f, 1.0f})
    {
        AddPainted(mesh, Primitives::Box({half.x * 1.5f, 0.026f, half.x * 1.5f}), {0.0f, -0.015f + end * (half.y * 0.65f + 0.013f), 0.0f}, kSteel * 0.4f);
        for (const float side : {-1.0f, 1.0f})
        {
            AddPainted(mesh, Primitives::Cylinder(0.011f, half.y * 1.36f, 10), {end * half.x * 0.64f, -0.015f, side * half.x * 0.64f}, kSteel);
        }
        AddPainted(mesh, Primitives::Box({0.014f, 0.034f, 0.018f}), {end * 0.06f, half.y - 0.022f, 0.0f}, kDark);
    }
    AddPainted(mesh, Primitives::Box({0.134f, 0.014f, 0.022f}), {0.0f, half.y - 0.007f, 0.0f}, kDark);
    return mesh;
}

// A battery cell: its sleeve, a dark cap at either end and a contact on the top.
MeshData BatteryMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const float radius = definition.size.x * 0.5f;
    const float tall = definition.size.y;
    AddPainted(mesh, Primitives::Cylinder(radius * 0.94f, tall * 0.72f, 20), {0.0f, -tall * 0.04f, 0.0f}, glm::vec3(1.0f));
    AddPainted(mesh, Primitives::Cylinder(radius, tall * 0.14f, 20), {0.0f, -tall * 0.43f, 0.0f}, glm::vec3(0.14f));
    AddPainted(mesh, Primitives::Cylinder(radius, tall * 0.14f, 20), {0.0f, tall * 0.35f, 0.0f}, glm::vec3(0.14f));
    AddPainted(mesh, Primitives::Cylinder(radius * 0.4f, tall * 0.08f, 14), {0.0f, tall * 0.46f, 0.0f}, glm::vec3(0.9f));
    AddPainted(mesh, Primitives::Cylinder(radius * 0.97f, tall * 0.05f, 20), {0.0f, tall * 0.16f, 0.0f}, glm::vec3(0.2f));
    return mesh;
}

} // namespace

MeshData ItemMesh(const ItemDefinition& definition, const WeaponDatabase* weapons)
{
    if (definition.key == "multitool" || definition.key == "circuit_tester")
    {
        return ToolMesh(definition);
    }
    if (definition.key == "medkit")
    {
        return MedkitMesh(definition);
    }
    if (definition.key == "survey_marker")
    {
        return MarkerMesh(definition);
    }
    if (definition.key.starts_with("res_"))
    {
        return SampleMesh(definition);
    }
    if (definition.key.starts_with("salvage_"))
    {
        return SalvageMesh(definition);
    }
    if (definition.key == "battery")
    {
        return BatteryMesh(definition);
    }
    if (!definition.device.empty())
    {
        return DeviceMesh(definition);
    }
    if (weapons != nullptr)
    {
        if (const WeaponDefinition* weapon = weapons->Get(weapons->ForItem(definition.key)))
        {
            // The real model, magazine included, so a dropped rifle and its inventory icon are the
            // same object the player was just holding.
            return BuildWeaponVisual(*weapon).Combined();
        }
    }

    switch (definition.shape)
    {
    case ItemShape::Cylinder:
        return Primitives::Cylinder(definition.size.x * 0.5f, definition.size.y, 16);
    case ItemShape::Sphere:
        return Primitives::Sphere(definition.size.x * 0.5f, 16, 12);
    case ItemShape::Box:
    default:
        return Primitives::Box(definition.size);
    }
}

std::vector<ItemPart> ItemParts(const ItemDefinition& definition, const WeaponDatabase* weapons,
                                TextureLibrary* textures)
{
    std::vector<ItemPart> parts;
    if (weapons != nullptr)
    {
        if (const WeaponDefinition* weapon = weapons->Get(weapons->ForItem(definition.key)))
        {
            WeaponVisual visual = BuildWeaponVisual(*weapon, textures);
            parts.reserve(visual.parts.size());
            for (WeaponVisual::Part& part : visual.parts)
            {
                parts.push_back({std::move(part.mesh), part.material, part.rest});
            }
            if (!parts.empty())
            {
                return parts;
            }
        }
    }
    parts.push_back({ItemMesh(definition, nullptr), ItemMaterial(definition), glm::mat4(1.0f)});
    return parts;
}

namespace
{

std::map<std::string, TextureHandle>& DeviceFaces()
{
    static std::map<std::string, TextureHandle> faces;
    return faces;
}

} // namespace

void SetDeviceFace(const std::string& device, TextureHandle face)
{
    DeviceFaces()[device] = face;
}

Material ItemMaterial(const ItemDefinition& definition)
{
    Material material;
    material.baseColor = definition.color;
    material.roughness = definition.roughness;
    material.metallic = definition.metallic;
    material.emissive = definition.color * definition.emissive;
    // A device: its case and its screen both from its face, the screen glowing by its picture.
    if (!definition.device.empty())
    {
        const auto found = DeviceFaces().find(definition.device);
        if (found != DeviceFaces().end() && found->second.IsValid())
        {
            material.baseColor = glm::vec3(1.0f);
            material.baseColorTexture = found->second;
            material.emissive = glm::vec3(1.1f);
            material.emissiveTextured = true;
        }
    }
    return material;
}

} // namespace pred
