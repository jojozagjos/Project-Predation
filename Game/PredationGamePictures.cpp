// What the screens show turning (ScreenModel): for each upgrade what it really is -- the suit with the pieces that tier adds lit, the
// crew's own ship with its engines or its sensors lit, the room's kit, the tool itself -- and for each ship at a yard, each module and
// each thing in the stores, that thing. Made from the game's own models the first time it is looked at, and kept.

#include "Game/PredationGame.h"

#include "Engine/Render/Primitives.h"
#include "Game/Items/ItemAppearance.h"
#include "Game/Player/SuitAsset.h"
#include "Game/World/ShipMap.h"
#include "Game/World/Vehicles.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <string>

namespace pred
{

namespace
{

// What an upgrade adds, and what it goes on (the screens' amber and a quiet steel).
constexpr glm::vec3 kLit{1.0f, 0.42f, 0.06f};
constexpr glm::vec3 kLitBefore{0.5f, 0.26f, 0.09f}; // what its earlier tiers have already put there
constexpr glm::vec3 kRest{0.1f, 0.145f, 0.18f};

// A thing in its own colours, its darks lifted to read on a dark screen.
glm::vec3 Shown(const glm::vec3& colour)
{
    return glm::clamp(colour * 0.8f + 0.018f, 0.0f, 1.0f);
}

// How light what the suit is made of is beside the rest of it, so its parts still read in the one quiet colour.
float SuitShade(const std::string& role)
{
    if (role == "SuitCloth") return 1.25f;
    if (role == "HardShell") return 1.7f;
    if (role == "Tank" || role == "Pad") return 1.35f;
    if (role == "Visor") return 0.35f;
    if (role == "HardDark" || role == "Rubber" || role == "BootSole" || role == "Strap" || role == "Glove") return 0.7f;
    return 1.0f;
}

// The suit as issued with everything of `key`'s tiers up to `tier` on it, the newest lit. Looked for by tier where that adds nothing you
// can see.
void SuitPicture(ScreenModel& into, const std::string& key, int tier)
{
    const SuitAsset* suit = SharedSuitAsset();
    if (suit == nullptr)
    {
        return;
    }
    const auto worn = [&](const SuitPartAsset& part)
    {
        if (part.atlas == 3)
        {
            return false; // (the work clothes)
        }
        const int have = part.upgrade == key ? tier : 0;
        return part.upgrade.empty() || (have >= part.tierMin && have <= part.tierMax);
    };
    int newest = 0;
    for (const SuitPartAsset& part : suit->parts)
    {
        if (part.upgrade == key && worn(part))
        {
            newest = std::max(newest, part.tierMin);
        }
    }
    for (const SuitPartAsset& part : suit->parts)
    {
        if (!worn(part))
        {
            continue;
        }
        const bool lit = part.upgrade == key && part.tierMin == newest;
        const bool before = part.upgrade == key && !lit;
        MeshData mesh = part.mesh;
        for (size_t v = 0; v < mesh.vertices.size(); ++v)
        {
            const std::string& role = suit->roles[part.roles[v]];
            const float shade = lit || before ? 1.0f : SuitShade(role) / 1.7f;
            const uint32_t grey = static_cast<uint32_t>(std::clamp(shade, 0.0f, 1.0f) * 255.0f);
            mesh.vertices[v].color = 0xFF000000u | grey << 16 | grey << 8 | grey;
        }
        into.Add(mesh, glm::mat4(1.0f), lit ? kLit : before ? kLitBefore : kRest * 1.7f, lit);
    }
}

// The belt of the issued suit, lit, on the rest of it: what the webbing puts more on.
void BeltPicture(ScreenModel& into)
{
    const SuitAsset* suit = SharedSuitAsset();
    if (suit == nullptr)
    {
        return;
    }
    for (const SuitPartAsset& part : suit->parts)
    {
        if (part.atlas == 3 || !(part.upgrade.empty() || part.tierMin == 0))
        {
            continue;
        }
        MeshData halves[2];
        for (MeshData& half : halves)
        {
            half.vertices = part.mesh.vertices;
        }
        for (size_t i = 0; i + 2 < part.mesh.indices.size(); i += 3)
        {
            bool belt = part.name != "SuitHigh";
            for (size_t k = 0; k < 3 && belt; ++k)
            {
                const uint32_t v = part.mesh.indices[i + k];
                const glm::vec3& at = part.mesh.vertices[v].position;
                const std::string& role = suit->roles[part.roles[v]];
                belt = at.y > 0.9f && at.y < 1.12f && std::abs(at.x) < 0.26f && role != "Glove" && role != "SuitCloth" && role != "Tank";
            }
            MeshData& to = halves[belt ? 1 : 0];
            to.indices.insert(to.indices.end(), part.mesh.indices.begin() + static_cast<std::ptrdiff_t>(i), part.mesh.indices.begin() + static_cast<std::ptrdiff_t>(i + 3));
        }
        for (size_t v = 0; v < part.mesh.vertices.size(); ++v)
        {
            const uint32_t grey = static_cast<uint32_t>(std::clamp(SuitShade(suit->roles[part.roles[v]]) / 1.7f, 0.0f, 1.0f) * 255.0f);
            halves[0].vertices[v].color = 0xFF000000u | grey << 16 | grey << 8 | grey;
        }
        into.Add(halves[0], glm::mat4(1.0f), kRest * 1.7f, false);
        into.Add(halves[1], glm::mat4(1.0f), kLit, true);
    }
}

// Whether a model's part is only there for the game to stand on or light by.
bool Unseen(const std::string& name)
{
    return name.find("solid_") != std::string::npos || name.find("lettering") != std::string::npos || name.find("fx_rack_light") != std::string::npos;
}

// A ship's outside with this look on it, in her own colours; or (`lights` given) all of it quiet but what it picks out.
template <typename Lights>
void HullPicture(ScreenModel& into, const ShipKind& kind, const ShipHullLook& look, bool own, const Lights& lights)
{
    // (`own`: the crew's own paints on her, as they are when she is drawn -- ScreenModel::SetPaints.)
    const std::shared_ptr<const ModelAsset> hull = Vehicles::Load(kind.hullModel);
    if (hull == nullptr)
    {
        return;
    }
    for (const ModelPart& part : hull->parts)
    {
        std::string name = part.name;
        if (Unseen(name) || !ShipMap::PartShown(name, look))
        {
            continue;
        }
        const bool lit = lights(part.name);
        const int paint = name.find("paint_primary") != std::string::npos     ? 1
                          : name.find("paint_secondary") != std::string::npos ? 2
                          : name.find("paint_accent") != std::string::npos    ? 3
                                                                              : 0;
        const glm::vec3 colour = paint == 1 ? look.primary : paint == 2 ? look.secondary : paint == 3 ? look.accent : part.color;
        const float grey = std::clamp(0.55f + std::sqrt(std::max((colour.r + colour.g + colour.b) / 3.0f, 0.0f)) * 1.1f, 0.0f, 1.6f);
        into.Add(hull->BuildPartMesh(part), part.LocalMatrix(), lit ? kLit : own ? Shown(colour) : kRest * grey, lit, own && !lit ? paint : 0);
    }
}

// A module's room kit, as the later ships have it in a slot: its crates, its bench, its bed.
// (`low` and `high`: only what stands between these along the room.)
void RoomPicture(ScreenModel& into, const std::string& module, float low = -1000.0f, float high = 1000.0f)
{
    const std::shared_ptr<const ModelAsset> rooms = Vehicles::Load("lantern_interior");
    if (rooms == nullptr)
    {
        return;
    }
    into.Face({-1.0f, 0.0f, 0.0f}); // (it stands along the starboard wall)
    const std::string prefix = "slot1_" + module + "_";
    for (const ModelPart& part : rooms->parts)
    {
        if (part.name.rfind(prefix, 0) == 0 && !Unseen(part.name))
        {
            const glm::mat4 place = part.LocalMatrix();
            MeshData mesh = rooms->BuildPartMesh(part);
            std::vector<uint32_t> kept;
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                const float along = (place * glm::vec4(mesh.vertices[mesh.indices[i]].position, 1.0f)).z;
                if (along >= low && along <= high)
                {
                    kept.insert(kept.end(), {mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]});
                }
            }
            mesh.indices = std::move(kept);
            into.Add(mesh, place, Shown(part.emissive > 0.0f ? glm::max(part.color, glm::vec3(0.5f)) : part.color));
        }
    }
}

} // namespace

const ScreenModel* PredationGame::ScreenPicture(const std::string& what)
{
    // ("upgrade:<key>:<tier it would be>", "good:<armoury's key>", "ship:<kind>", "module:<key>".)
    std::string name = what;
    if (name.rfind("upgrade:", 0) == 0)
    {
        name += ":" + std::string(ShipMap::Kind().id); // (the crew's own ship's, where it is one of hers)
    }
    const ShipHullLook paint = m_ship.Look();
    if (what == "slots")
    {
        // (As she is: her refits on her, and what is in each slot.)
        name += ":" + std::string(ShipMap::Kind().id) + std::to_string(paint.drive) + std::to_string(paint.sensors);
        for (const std::string& module : paint.modules)
        {
            name += "/" + module;
        }
    }
    const auto found = m_screenPictures.find(name);
    if (found != m_screenPictures.end())
    {
        found->second->SetPaints({Shown(paint.primary), Shown(paint.secondary), Shown(paint.accent)});
        return found->second.get();
    }
    auto model = std::make_unique<ScreenModel>();
    const auto item = [&](const std::string& key, const glm::mat4& place)
    {
        if (const ItemDefinition* definition = m_items.Find(key))
        {
            for (const ItemPart& part : ItemParts(*definition, &m_weaponData, nullptr))
            {
                if (definition->device.empty())
                {
                    model->Add(part.mesh, place * part.transform, Shown(part.material.baseColor));
                    continue;
                }
                // A device: its case in its own colour and its screen lit (its picture is the corner of it the case is painted from, and
                // the rest -- ScreenCanvas::PaintCase).
                MeshData mesh = part.mesh;
                for (MeshVertex& vertex : mesh.vertices)
                {
                    vertex.color = 0xFFFFFFFFu;
                }
                MeshData screen = mesh;
                mesh.indices.clear();
                screen.indices.clear();
                for (size_t i = 0; i + 2 < part.mesh.indices.size(); i += 3)
                {
                    float across = 0.0f;
                    for (size_t k = 0; k < 3; ++k)
                    {
                        const glm::vec2& uv = part.mesh.vertices[part.mesh.indices[i + k]].uv;
                        across = std::max({across, uv.x, uv.y});
                    }
                    std::vector<uint32_t>& to = across > 0.05f ? screen.indices : mesh.indices;
                    to.insert(to.end(), {part.mesh.indices[i], part.mesh.indices[i + 1], part.mesh.indices[i + 2]});
                }
                model->Add(mesh, place * part.transform, Shown(definition->color * 1.3f));
                model->Add(screen, place * part.transform, {0.14f, 0.62f, 0.3f});
            }
        }
    };
    const size_t colon = what.find(':');
    const std::string sort = what.substr(0, colon);
    std::string key = colon == std::string::npos ? std::string() : what.substr(colon + 1);
    int tier = 1;
    if (sort == "upgrade")
    {
        const size_t at = key.rfind(':');
        tier = at == std::string::npos ? 1 : std::max(std::atoi(key.c_str() + at + 1), 1);
        key = key.substr(0, at);
    }
    if (sort == "good" && key.rfind("ammo:", 0) == 0)
    {
        // A box of rounds, open, its rounds standing in it.
        const bool rifle = key == "ammo:carbine";
        const glm::vec3 tin{0.13f, 0.15f, 0.08f};
        const glm::vec3 brass{0.75f, 0.5f, 0.18f};
        const float high = rifle ? 0.07f : 0.04f;
        model->Add(Primitives::Box({0.3f, 0.02f, 0.16f}), glm::mat4(1.0f), Shown(tin));
        for (const float side : {-1.0f, 1.0f})
        {
            model->Add(Primitives::Box({0.3f, high + 0.02f, 0.008f}), glm::translate(glm::mat4(1.0f), {0.0f, high * 0.5f + 0.01f, side * 0.076f}), Shown(tin));
            model->Add(Primitives::Box({0.008f, high + 0.02f, 0.144f}), glm::translate(glm::mat4(1.0f), {side * 0.146f, high * 0.5f + 0.01f, 0.0f}), Shown(tin));
        }
        for (int i = 0; i < 10; ++i)
        {
            for (int j = 0; j < 5; ++j)
            {
                const glm::vec3 at{-0.126f + static_cast<float>(i) * 0.028f, 0.01f + high * 0.5f, -0.056f + static_cast<float>(j) * 0.028f};
                model->Add(Primitives::Cylinder(0.0105f, high, 10), glm::translate(glm::mat4(1.0f), at), Shown(brass));
                model->Add(Primitives::Cylinder(0.006f, high * 0.4f, 8), glm::translate(glm::mat4(1.0f), at + glm::vec3(0.0f, high * 0.68f, 0.0f)), Shown({0.5f, 0.25f, 0.12f}));
            }
        }
    }
    else if (sort == "good")
    {
        item(key, glm::mat4(1.0f));
    }
    else if (sort == "ship")
    {
        if (const ShipKind* kind = FindShipKind(key))
        {
            model->Make([kind](ScreenModel& into) { HullPicture(into, *kind, ShipHullLook{}, true, [](const std::string&) { return false; }); });
        }
    }
    else if (sort == "slots")
    {
        // Lying across the picture, her bow to the right, seen from high over her side: what is in her slots lit on her.
        model->Still(-1.2f, 0.95f);
        model->Make([kind = &ShipMap::Kind(), paint](ScreenModel& into)
                    { HullPicture(into, *kind, paint, false, [](const std::string& part) { return part.rfind("slot", 0) == 0 && part.find("_empty_") == std::string::npos; }); });
    }
    else if (sort == "module")
    {
        model->Make([key](ScreenModel& into) { RoomPicture(into, key); });
    }
    else if (key == "lamp_cell" && tier < 2)
    {
        item("battery", glm::mat4(1.0f)); // (nothing more on the suit yet: the cell itself)
    }
    else if (key == "lamp_head" || key == "lamp_cell" || key == "plating" || key == "insulation" || key == "seals")
    {
        SharedSuitAsset(); // (read here if it has not been: not from another thread)
        model->Make([key, tier](ScreenModel& into) { SuitPicture(into, key, tier); });
    }
    else if (key == "webbing")
    {
        SharedSuitAsset();
        model->Make([](ScreenModel& into) { BeltPicture(into); });
    }
    else if (key == "tracker")
    {
        item("objective_tracker", glm::mat4(1.0f));
    }
    else if (key == "motion")
    {
        item("motion_tracker", glm::mat4(1.0f));
    }
    else if (key == "travel" || key == "sensors")
    {
        ShipHullLook look = paint;
        const bool drive = key == "travel";
        (drive ? look.drive : look.sensors) = tier;
        const std::string added = (drive ? "drive" : "sensors") + std::to_string(tier) + "_";
        if (drive)
        {
            model->Face({0.0f, 0.0f, 1.0f}); // (her stern)
        }
        model->Make([kind = &ShipMap::Kind(), look, drive, added](ScreenModel& into)
                    {
                    const std::shared_ptr<const ModelAsset> hull = Vehicles::Load(kind->hullModel);
                    const auto has = [&](const std::string& prefix)
                    { return hull != nullptr && std::any_of(hull->parts.begin(), hull->parts.end(), [&](const ModelPart& part) { return part.name.rfind(prefix, 0) == 0; }); };
                    if (!drive && !has("sensors"))
                    {
                        // (Hers are inside: the sensor room's racks and scopes.)
                        RoomPicture(into, "sensors");
                    }
                    else
                    {
                        const bool adds = has(added);
                        HullPicture(into, *kind, look, false, [&](const std::string& part)
                                    {
                                        return adds    ? part.rfind(added, 0) == 0
                                               : drive ? part.find("engine_glow") != std::string::npos || part.find("bell") != std::string::npos
                                                       : part.rfind("sensors", 0) == 0;
                                    });
                    }
                    });
    }
    else if (key == "hold" || key == "medbay" || key == "fabricator")
    {
        // (The fabricator itself, of the workshop's kit: at the end of the room by the bench.)
        model->Make([key](ScreenModel& into)
                    { RoomPicture(into, key == "hold" ? "cargo" : key == "fabricator" ? "workshop" : "medbay", -1000.0f, key == "fabricator" ? -5.3f : 1000.0f); });
    }
    else if (key == "shuttle")
    {
        if (const std::shared_ptr<const ModelAsset> shuttle = Vehicles::Load("shuttle"))
        {
            for (const ModelPart& part : shuttle->parts)
            {
                if (!Unseen(part.name))
                {
                    const bool lit = part.name.find("nozzle") != std::string::npos || part.name.find("engine_glow") != std::string::npos;
                    const float grey = std::clamp(0.6f + std::sqrt(std::max((part.color.r + part.color.g + part.color.b) / 3.0f, 0.0f)), 0.0f, 1.5f);
                    model->Add(shuttle->BuildPartMesh(part), part.LocalMatrix(), lit ? kLit : kRest * grey, lit);
                }
            }
        }
    }
    else if (key == "locker")
    {
        // The cabin's locker, its door off: two shelves, and the armoury's kit on them.
        model->Face({0.0f, 0.0f, 1.0f});
        const glm::vec3 steel = Shown({0.2f, 0.23f, 0.26f});
        const glm::vec3 dark = Shown({0.07f, 0.08f, 0.09f});
        model->Add(Primitives::Box({0.84f, 1.1f, 0.03f}), glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, -0.2f}), dark);
        for (const float side : {-1.0f, 1.0f})
        {
            model->Add(Primitives::Box({0.03f, 1.1f, 0.42f}), glm::translate(glm::mat4(1.0f), {side * 0.42f, 0.0f, 0.0f}), steel);
        }
        for (const float shelf : {-0.54f, -0.17f, 0.2f, 0.54f})
        {
            model->Add(Primitives::Box({0.82f, 0.025f, 0.4f}), glm::translate(glm::mat4(1.0f), {0.0f, shelf, 0.0f}), steel);
        }
        const auto on = [](float x, float y, float z) { return glm::translate(glm::mat4(1.0f), {x, y, z}); };
        item("medkit", on(-0.22f, -0.46f, 0.0f));
        item("medkit", on(0.16f, -0.46f, 0.02f));
        for (int i = 0; i < 5; ++i)
        {
            item("battery", on(-0.3f + static_cast<float>(i) * 0.15f, -0.065f, 0.03f));
            item("flare", on(-0.3f + static_cast<float>(i) * 0.12f, 0.325f, 0.03f));
        }
    }
    if (!model->Making())
    {
        model->Finish();
    }
    model->SetPaints({Shown(paint.primary), Shown(paint.secondary), Shown(paint.accent)});
    return (m_screenPictures[name] = std::move(model)).get();
}

} // namespace pred
