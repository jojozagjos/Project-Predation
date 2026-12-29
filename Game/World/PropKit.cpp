#include "Game/World/PropKit.h"

#include "Engine/Assets/ModelAsset.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/Primitives.h"

#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <utility>

namespace pred
{
namespace PropKit
{
namespace
{
using Kind = FacilityMap::Piece::Kind;

// What a part says it is made of, in its name ("bed_a-DarkSteel-1")
constexpr std::array<std::pair<const char*, Kind>, 21> kKinds = {{
    {"Wood", Kind::Wood},
    {"Cardboard", Kind::Cardboard},
    {"Fabric", Kind::Fabric},
    {"Bedding", Kind::Bedding},
    {"Steel", Kind::Steel},
    {"DarkSteel", Kind::DarkSteel},
    {"Enamel", Kind::Enamel},
    {"Paint", Kind::Paint},
    {"Plastic", Kind::Plastic},
    {"DarkPlastic", Kind::DarkPlastic},
    {"Screen", Kind::Screen},
    {"Porcelain", Kind::Porcelain},
    {"Glazing", Kind::Glazing},
    {"Paper", Kind::Paper},
    {"Rubble", Kind::Rubble},
    {"Own", Kind::Own},
    {"Print", Kind::Print},
    {"Display", Kind::Display},
    {"Glass", Kind::Glass},
    {"Lit", Kind::LitLetters},
    {"Beacon", Kind::Beacon},
}};

uint32_t Tint(const glm::vec3& colour)
{
    const glm::uvec3 c(glm::round(glm::clamp(colour, 0.0f, 1.0f) * 255.0f));
    return 0xff000000u | (c.b << 16) | (c.g << 8) | c.r;
}

using Models = std::map<std::string, std::vector<Part>>;

Models Load(std::initializer_list<const char*> files)
{
    Models made;
    for (const char* file : files)
    {
        ModelAsset asset;
        if (!asset.LoadFromFile(Paths::AssetsRoot() / "Models" / "Props" / file))
        {
            PRED_LOG_ERROR(Asset, "No props: {}", file);
            continue;
        }
        for (const ModelPart& part : asset.parts)
        {
            const size_t dash = part.name.find('-');
            if (dash == std::string::npos)
            {
                continue;
            }
            const std::string kind = part.name.substr(dash + 1, part.name.find('-', dash + 1) - dash - 1);
            const auto found = std::find_if(kKinds.begin(), kKinds.end(), [&](const auto& each) { return kind == each.first; });
            if (found == kKinds.end())
            {
                PRED_LOG_ERROR(Asset, "Prop {}: made of nothing known", part.name);
                continue;
            }
            // Where it goes in its model, and its colour on its corners
            Part out;
            out.kind = found->second;
            out.mesh.Append(part.mesh, part.LocalMatrix());
            // "medkit-Steel-1@lid": part of its lid, hinged at its own origin
            if (const size_t at = part.name.find('@'); at != std::string::npos)
            {
                out.moves = part.name.substr(at + 1);
                out.pivot = glm::vec3(part.LocalMatrix() * glm::vec4(part.origin, 1.0f));
            }
            const uint32_t tint = Tint(part.color);
            for (MeshVertex& vertex : out.mesh.vertices)
            {
                vertex.color = tint;
            }
            std::vector<Part>& parts = made[part.name.substr(0, dash)];
            const auto same = std::find_if(parts.begin(), parts.end(), [&](const Part& each) { return each.kind == out.kind && each.moves == out.moves; });
            if (same != parts.end())
            {
                same->mesh.Append(out.mesh, glm::mat4(1.0f));
            }
            else
            {
                parts.push_back(std::move(out));
            }
        }
    }
    return made;
}

const Models& All()
{
    static const Models models = Load({"furniture.glb", "mission.glb", "items.glb", "rocks.glb", "outside.glb", "scenes.glb", "doors.glb", "airlock.glb", "caves.glb", "structures.glb", "roof.glb", "vehicles.glb", "drone.glb", "stands.glb", "fixtures.glb"});
    return models;
}

bool OfStation(const std::string& name) { return name.rfind("st_", 0) == 0 || name.rfind("sh_", 0) == 0; }

// Read only where there is a station to be seen
const Models& Stations()
{
    static const Models models = Load({"stations.glb", "stationhall.glb"});
    return models;
}

} // namespace

const std::vector<Part>& Find(const std::string& name)
{
    const Models& models = OfStation(name) ? Stations() : All();
    const auto found = models.find(name);
    if (found != models.end())
    {
        return found->second;
    }
    static std::mutex lock;
    static std::set<std::string> missed;
    static const std::vector<Part> kNone;
    const std::lock_guard<std::mutex> held(lock);
    if (missed.insert(name).second)
    {
        PRED_LOG_ERROR(Asset, "No prop called '{}'", name);
    }
    return kNone;
}

MeshData FenceShade(const std::string& panel)
{
    glm::vec3 low{1.0e9f};
    glm::vec3 high{-1.0e9f};
    for (const Part& part : Find(panel))
    {
        const AABB bounds = part.mesh.ComputeBounds();
        low = glm::min(low, bounds.min);
        high = glm::max(high, bounds.max);
    }
    MeshData shade;
    if (low.x > high.x)
    {
        return shade;
    }
    constexpr float kEvery = 0.42f;
    const int count = std::max(1, static_cast<int>(std::round((high.x - low.x) / kEvery)));
    const float each = (high.x - low.x) / static_cast<float>(count);
    const float wide = each * 0.46f;
    for (int i = 0; i < count; ++i)
    {
        const glm::vec3 at{low.x + each * (static_cast<float>(i) + 0.5f), (low.y + high.y) * 0.5f, 0.0f};
        shade.Append(Primitives::Box({wide, high.y - low.y, 0.03f}), glm::translate(glm::mat4(1.0f), at));
    }
    return shade;
}

bool Has(const std::string& name)
{
    return (OfStation(name) ? Stations() : All()).contains(name);
}

std::vector<std::string> Names()
{
    std::vector<std::string> names;
    for (const Models* models : {&All(), &Stations()})
    {
        for (const auto& [name, parts] : *models)
        {
            names.push_back(name);
        }
    }
    return names;
}

std::vector<Pin> Pins(uint64_t seed)
{
    uint64_t state = seed;
    const auto unit = [&state]
    {
        state = (state ^ (state >> 31)) * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull;
        return static_cast<float>((state ^ (state >> 29)) >> 40 & 0xFFFFull) / 65536.0f;
    };
    constexpr float kFace = 0.004f;
    std::vector<Pin> pins;
    const bool left = unit() < 0.5f;
    pins.push_back({"pin_plan", {left ? -0.435f : 0.435f, 1.755f, kFace}});
    // Three more along the top beside it, and five under
    const int safety = static_cast<int>(unit() * 8.0f);
    for (int slot = 0; slot < 8; ++slot)
    {
        const bool over = slot < 3;
        const float x = over ? (left ? 1.0f : -1.0f) * (-0.07f + static_cast<float>(slot) * 0.255f) : -0.53f + static_cast<float>(slot - 3) * 0.265f;
        const float y = (over ? 1.755f : 1.31f) + (unit() - 0.5f) * 0.05f;
        const float roll = unit();
        if (slot == safety || roll < 0.75f)
        {
            pins.push_back({slot == safety ? "pin_safety" : roll < 0.55f ? "pin_page" : "pin_note", {x, y, kFace}});
        }
    }
    return pins;
}

} // namespace PropKit

} // namespace pred
