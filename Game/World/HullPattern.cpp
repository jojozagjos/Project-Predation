#include "Game/World/HullPattern.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace pred
{
namespace
{
constexpr const char* kPrimary = "paint_primary";

// Between two places along her, 0 at the low end and 1 at the high, leaning back as it goes up
struct Strip
{
    bool upward = false; // measured up her, not along her
    float from = 0.0f;
    float to = 1.0f;
    float lean = 0.0f; // metres along for each metre up
    const char* paint = "paint_secondary";
};

std::vector<Strip> StripsOf(int pattern)
{
    switch (pattern)
    {
    case 1: return {{false, 0.56f, 0.66f, 0.0f, "paint_accent"}};
    case 2: return {{true, -1.0f, 0.36f, 0.0f, "paint_secondary"}};
    case 3: return {{false, -1.0f, 0.17f, 0.35f, "paint_secondary"}};
    case 4: return {{false, 0.60f, 0.64f, 0.5f, "paint_accent"}, {false, 0.67f, 0.71f, 0.5f, "paint_accent"}, {false, 0.74f, 0.78f, 0.5f, "paint_accent"}};
    default: return {};
    }
}

MeshVertex Between(const MeshVertex& a, const MeshVertex& b, float t)
{
    MeshVertex out = t < 0.5f ? a : b;
    out.position = glm::mix(a.position, b.position, t);
    out.uv = glm::mix(a.uv, b.uv, t);
    const glm::vec3 normal = glm::mix(a.normal, b.normal, t);
    out.normal = glm::dot(normal, normal) > 1e-8f ? glm::normalize(normal) : a.normal;
    return out;
}

using Polygon = std::vector<MeshVertex>;

// The side of a line where `along` is less than `at`, and the rest
template <typename Along>
void Split(const Polygon& whole, const Along& along, float at, Polygon& less, Polygon& more)
{
    less.clear();
    more.clear();
    for (size_t i = 0; i < whole.size(); ++i)
    {
        const MeshVertex& a = whole[i];
        const MeshVertex& b = whole[(i + 1) % whole.size()];
        const float da = along(a) - at;
        const float db = along(b) - at;
        (da < 0.0f ? less : more).push_back(a);
        if ((da < 0.0f) != (db < 0.0f))
        {
            const MeshVertex cut = Between(a, b, da / (da - db));
            less.push_back(cut);
            more.push_back(cut);
        }
    }
}

void Put(MeshData& into, const Polygon& polygon)
{
    if (polygon.size() < 3)
    {
        return;
    }
    const auto first = static_cast<uint32_t>(into.vertices.size());
    into.vertices.insert(into.vertices.end(), polygon.begin(), polygon.end());
    for (uint32_t i = 2; i < polygon.size(); ++i)
    {
        into.indices.insert(into.indices.end(), {first, first + i - 1, first + i});
    }
}

} // namespace

void HullPattern::Lay(ModelAsset& hull, int pattern)
{
    const std::vector<Strip> strips = StripsOf(pattern);
    if (strips.empty())
    {
        return;
    }
    // Measured over all that is in the first paint
    glm::vec3 low{1.0e9f};
    glm::vec3 high{-1.0e9f};
    std::vector<MeshData> meshes(hull.parts.size());
    for (size_t i = 0; i < hull.parts.size(); ++i)
    {
        const ModelPart& part = hull.parts[i];
        if (!part.visible || part.name.find(kPrimary) == std::string::npos)
        {
            continue;
        }
        meshes[i] = hull.BuildPartMesh(part);
        const glm::mat4 place = part.LocalMatrix();
        for (const MeshVertex& vertex : meshes[i].vertices)
        {
            const glm::vec3 at(place * glm::vec4(vertex.position, 1.0f));
            low = glm::min(low, at);
            high = glm::max(high, at);
        }
    }
    if (high.z <= low.z || high.y <= low.y)
    {
        return;
    }

    std::vector<ModelPart> made;
    for (size_t i = 0; i < hull.parts.size(); ++i)
    {
        const MeshData& mesh = meshes[i];
        if (mesh.indices.empty())
        {
            continue;
        }
        const glm::mat4 place = hull.parts[i].LocalMatrix();
        // What is not cut keeps the corners it shares
        MeshData rest;
        rest.vertices = mesh.vertices;
        std::vector<MeshData> taken(strips.size());
        std::vector<std::vector<uint32_t>> shared(strips.size());
        for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
        {
            Polygon left{mesh.vertices[mesh.indices[t]], mesh.vertices[mesh.indices[t + 1]], mesh.vertices[mesh.indices[t + 2]]};
            bool cut = false;
            // The strips never cross, and go from the bow aft, so what is past one is all that the next can want
            for (size_t s = 0; s < strips.size() && left.size() >= 3; ++s)
            {
                const Strip& strip = strips[s];
                const auto along = [&](const MeshVertex& vertex)
                {
                    const glm::vec3 at(place * glm::vec4(vertex.position, 1.0f));
                    return strip.upward ? (at.y - low.y) / (high.y - low.y) : (at.z - low.z - strip.lean * (at.y - low.y)) / (high.z - low.z);
                };
                Polygon before;
                Polygon after;
                Polygon inside;
                Polygon past;
                Split(left, along, strip.from, before, after);
                Split(after, along, strip.to, inside, past);
                if (inside.size() == 3 && !cut && before.size() < 3 && past.size() < 3)
                {
                    shared[s].resize(mesh.vertices.size(), UINT32_MAX);
                    for (size_t corner = 0; corner < 3; ++corner)
                    {
                        const uint32_t from = mesh.indices[t + corner];
                        if (shared[s][from] == UINT32_MAX)
                        {
                            shared[s][from] = static_cast<uint32_t>(taken[s].vertices.size());
                            taken[s].vertices.push_back(mesh.vertices[from]);
                        }
                        taken[s].indices.push_back(shared[s][from]);
                    }
                    cut = true;
                    left.clear();
                }
                else if (inside.size() >= 3)
                {
                    cut = true;
                    Put(taken[s], inside);
                    Put(rest, before);
                    left = std::move(past);
                }
            }
            if (cut)
            {
                Put(rest, left);
            }
            else
            {
                rest.indices.insert(rest.indices.end(), {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]});
            }
        }
        bool any = false;
        for (size_t s = 0; s < strips.size(); ++s)
        {
            if (taken[s].indices.empty())
            {
                continue;
            }
            any = true;
            ModelPart part = hull.parts[i];
            part.name.replace(part.name.find(kPrimary), std::string(kPrimary).size(), strips[s].paint);
            part.name += "_pattern" + std::to_string(s);
            part.shape = PartShape::Mesh;
            part.size = glm::vec3(1.0f);
            part.mesh = std::move(taken[s]);
            made.push_back(std::move(part));
        }
        if (any)
        {
            hull.parts[i].shape = PartShape::Mesh;
            hull.parts[i].size = glm::vec3(1.0f);
            hull.parts[i].mesh = std::move(rest);
        }
    }
    // Any part all of whose paint is another now
    std::erase_if(hull.parts, [](const ModelPart& part) { return part.shape == PartShape::Mesh && part.mesh.indices.empty() && part.name.find(kPrimary) != std::string::npos; });
    hull.parts.insert(hull.parts.end(), std::make_move_iterator(made.begin()), std::make_move_iterator(made.end()));
}

} // namespace pred
