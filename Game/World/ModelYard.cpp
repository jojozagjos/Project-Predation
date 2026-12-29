#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/ModelYard.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/Campaign/Resources.h"
#include "Game/Items/ItemAppearance.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/Weapons/WeaponDatabase.h"
#include "Game/World/Cargo.h"
#include "Game/World/Landmark.h"
#include "Game/World/Lettering.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/Outpost.h"
#include "Game/World/OutpostAreas.h"
#include "Game/World/OutpostHalls.h"
#include "Game/World/OutpostKit.h"
#include "Game/World/OutpostProps.h"
#include "Game/Player/DroneRig.h"
#include "Game/World/PropKit.h"
#include "Game/World/SeaFloor.h"
#include "Game/World/ShipMap.h"
#include "Game/World/SiteScatter.h"
#include "Game/World/SiteStructures.h"
#include "Game/World/Surfaces.h"
#include "Game/World/Vehicles.h"
#include "Game/World/Wildlife.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <functional>

namespace pred::ModelYard
{
namespace
{
constexpr float kEast = 150.0f;   // how far a row runs
constexpr float kAisle = 2.4f;    // to walk along, in front of a row
constexpr float kGap = 0.7f;      // between one thing and the next
constexpr float kLetters = 0.07f;
constexpr float kSmall = 0.45f;   // anything this small is put up on a stand
constexpr float kStand = 0.95f;

using Parts = std::vector<std::pair<Material, MeshData>>;

std::vector<Place> g_places;

class Yard
{
public:
    Yard(MapBuilder& builder) : m_builder(builder) {}

    // The next row begins, with a heading at its end
    void Section(const std::string& title)
    {
        NextRow();
        Words(title, {m_x, 0.0f, m_z + 0.4f}, 0.3f);
        m_x += Lettering::Width(title, 0.3f) + 2.0f;
    }

    void Show(const std::string& name, const Parts& parts, bool sunk = false)
    {
        glm::vec3 low(1.0e9f);
        glm::vec3 high(-1.0e9f);
        for (const auto& [material, mesh] : parts)
        {
            for (const MeshVertex& vertex : mesh.vertices)
            {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
        }
        if (low.x > high.x)
        {
            return;
        }
        // What is sunk in the ground stays so
        low.y = sunk ? 0.0f : low.y;
        const glm::vec3 size = high - low;
        const glm::vec3 foot = Space(name, size);
        Transform where;
        // Its front, its -z, turned to the aisle
        where.rotation = glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
        where.position = foot + glm::vec3((low.x + high.x) * 0.5f, -low.y, (low.z + high.z) * 0.5f);
        for (const auto& [material, mesh] : parts)
        {
            m_builder.SetShadows(material.glass <= 0.0f);
            m_builder.AddMesh("yard", where, mesh, material, false);
        }
        m_builder.SetShadows(true);
        LoadingPulse();
    }

    // Somewhere to put a thing `size` big that draws itself
    glm::vec3 Space(const std::string& name, const glm::vec3& size)
    {
        const bool small = std::max({size.x, size.y, size.z}) < kSmall;
        const float wide = std::max(size.x, Lettering::Width(name, kLetters)) + kGap;
        if (m_x + wide > kEast && m_x > m_start)
        {
            NextRow();
        }
        const glm::vec3 foot{m_x + wide * 0.5f, small ? kStand : 0.0f, m_z - (small ? 0.3f : size.z * 0.5f)};
        if (small)
        {
            Transform stand;
            stand.position = glm::vec3(foot.x, kStand * 0.5f, foot.z);
            m_builder.AddBox("yard_stand", stand, {std::max(size.x + 0.12f, 0.35f), kStand, 0.6f}, m_standMaterial);
        }
        Words(name, {foot.x - Lettering::Width(name, kLetters) * 0.5f, 0.0f, m_z + 0.35f}, kLetters);
        m_deep = std::max(m_deep, small ? 0.6f : size.z);
        m_x += wide;
        g_places.push_back({name, foot, size});
        return foot;
    }

    float End() const { return m_z - m_deep - kAisle; }

private:
    void NextRow()
    {
        m_z -= m_deep + (m_deep > 0.0f ? kAisle : 0.0f);
        m_x = m_start;
        m_deep = 0.6f;
    }

    // Names on a low board leaning back, read from the aisle
    void Words(const std::string& words, const glm::vec3& from, float height)
    {
        std::string capitals = words;
        for (char& c : capitals)
        {
            c = c == '_' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        const float width = Lettering::Width(capitals, height);
        Transform board;
        board.position = from + glm::vec3(width * 0.5f, height * 0.9f, 0.0f);
        board.rotation = glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(glm::radians(50.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        m_builder.AddMesh("yard_board", board, Primitives::Box({width + height, height * 1.8f, 0.02f}), m_boardMaterial, false);
        Transform letters = board;
        letters.position += board.rotation * glm::vec3(0.0f, 0.0f, -0.013f);
        m_builder.AddMesh("yard_words", letters, Lettering::Mesh(capitals, height), m_wordMaterial, false);
    }

    MapBuilder& m_builder;
    const float m_start = kWest + 5.0f;
    float m_x = kWest + 5.0f;
    float m_z = kFirst;
    float m_deep = 0.0f;
    const Material m_standMaterial = Material::Diffuse({0.5f, 0.5f, 0.5f}, 0.8f);
    const Material m_boardMaterial = Material::Diffuse({0.06f, 0.065f, 0.07f}, 0.7f);
    const Material m_wordMaterial = Material::Diffuse({0.85f, 0.85f, 0.82f}, 0.8f);
};

Parts PropParts(const std::string& name)
{
    const Material own = Material::Diffuse({0.45f, 0.4f, 0.36f}, 0.85f);
    Parts parts;
    for (const PropKit::Part& part : PropKit::Find(name))
    {
        parts.emplace_back(part.kind == FacilityMap::Piece::Kind::Own ? own : FacilityMap::PartMaterial(part.kind), part.mesh);
    }
    if (name == "clock")
    {
        // Ten past ten
        for (const auto& [hand, turns] : {std::pair<const char*, float>{"clock_hour", 10.17f / 12.0f}, {"clock_minute", 0.17f}})
        {
            const glm::mat4 at = glm::translate(glm::mat4(1.0f), {0.0f, 2.15f, 0.0f}) * glm::rotate(glm::mat4(1.0f), turns * glm::two_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
            for (const PropKit::Part& part : PropKit::Find(hand))
            {
                MeshData mesh;
                mesh.Append(part.mesh, at);
                parts.emplace_back(FacilityMap::PartMaterial(part.kind), std::move(mesh));
            }
        }
    }
    return parts;
}

// Something the outposts are built of, on its own piece of ground
Parts OutpostParts(const std::function<void(Outpost::Works&)>& build)
{
    Outpost::Layout made;
    OutpostGround ground;
    const OutpostStyle style;
    Outpost::Random random(7u);
    Outpost::Kit kit{made, ground, style, random};
    kit.top = 0.12f;
    Outpost::Works works{kit};
    build(works);
    ground.Draw(kit.top, 0.0f, made.solid);
    // Only bumped into, never seen
    std::erase_if(made.solid.parts, [](const ModelPart& part) { return part.name.rfind("solid_", 0) == 0; });
    Parts parts = Cargo::Drawn(made.solid);
    const auto add = [&](Parts more) { parts.insert(parts.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end())); };
    add(Cargo::Drawn(made.dressing));
    for (const Outpost::Standing& thing : made.props)
    {
        add(Outpost::PartsOf(thing, {0.36f, 0.56f, 0.26f}));
    }
    return parts;
}

// An outcrop with what is in it, as it is in the ground
Parts DepositParts(const std::string& name, const ResourceRules& resources)
{
    const size_t from = name.find('_') + 1;
    const std::string key = "res_" + name.substr(from, name.rfind('_') - from);
    const ResourceDef* def = resources.Find(key);
    const Material rock = Surfaces::Apply(Material::Diffuse({0.34f, 0.31f, 0.28f}, 0.9f), "rock_cliff", 2.0f, 0.45f);
    const Material vein = Surfaces::Ore(key, def != nullptr ? def->color : glm::vec3(0.6f));
    Parts parts;
    for (const PropKit::Part& part : PropKit::Find(name))
    {
        parts.emplace_back(part.kind == FacilityMap::Piece::Kind::Own ? vein : rock, part.mesh);
    }
    return parts;
}

Parts ItemLook(const ItemDefinition& item, const WeaponDatabase& weapons, TextureLibrary* textures)
{
    Parts parts;
    for (const ItemPart& part : ItemParts(item, &weapons, textures))
    {
        MeshData mesh;
        mesh.Append(part.mesh, part.transform);
        parts.emplace_back(part.material, std::move(mesh));
    }
    return parts;
}

// A ship's outside as it comes from the yard
Parts HullParts(const ShipKind& kind)
{
    const std::shared_ptr<ModelAsset> model = Vehicles::Load(kind.hullModel);
    if (model == nullptr)
    {
        return {};
    }
    ModelAsset hull = *model;
    hull.parts.clear();
    for (ModelPart part : model->parts)
    {
        if (part.visible && part.name.rfind("solid_", 0) != 0 && ShipMap::PartShown(part.name, ShipHullLook{}))
        {
            hull.parts.push_back(std::move(part));
        }
    }
    return Cargo::Drawn(hull);
}

} // namespace

const std::vector<Place>& Places()
{
    return g_places;
}

void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, TextureLibrary* textures, const ItemDatabase& items, const WeaponDatabase& weapons, const ResourceRules& resources)
{
    g_places.clear();
    MapBuilder builder(scene, meshes, physics);
    builder.BeginBatching(24.0f);
    Yard yard(builder);

    const std::vector<std::string> names = PropKit::Names();
    const auto family = [&](const std::string& title, const std::vector<std::string>& starts)
    {
        yard.Section(title);
        for (const std::string& name : names)
        {
            if (std::any_of(starts.begin(), starts.end(), [&](const std::string& start) { return name.rfind(start, 0) == 0; }))
            {
                yard.Show(name, PropParts(name));
            }
        }
    };

    yard.Section("items");
    for (const ItemDefinition& item : items.All())
    {
        if (!item.key.empty())
        {
            yard.Show(item.key, ItemLook(item, weapons, textures));
        }
    }
    for (const WeaponFitting& fitting : weapons.Fittings())
    {
        Parts parts;
        for (const WeaponVisual::Part& part : FittingParts(fitting.model, textures))
        {
            MeshData mesh;
            mesh.Append(part.mesh, part.rest);
            parts.emplace_back(part.material, std::move(mesh));
        }
        yard.Show(fitting.key, parts);
    }
    const std::vector<std::string> doors{"door_", "locker", "ammo_crate"};
    const std::vector<std::string> caves{"adit_", "mine_cart"};
    const std::vector<std::string> outside{"pad_", "sea_", "site_", "tank_"};
    const std::vector<std::string> scenes{"scene_"};
    const std::vector<std::string> rocks{"deposit_", "outcrop_"};
    const std::vector<std::string> mission{"mission_", "beacon_", "cold_case", "drill_", "plant_", "rack_bay", "rack_board", "rack_led", "rack_port", "rack_sled", "rack_unit", "survey_"};
    // Shown as they are put together, below
    const std::vector<std::string> roofs{"roof_", "wall_", "hall_"};
    const std::vector<std::string> drones{"drone_"};
    const std::vector<std::string> vehicles{"vehicle_"};
    const std::vector<std::string> stands{"stand_"};
    const std::vector<std::string> stations{"st_", "sh_"};
    const std::vector<std::string> structures{"gantry", "pipe_rack_", "solar_", "fence_", "headframe_"};
    yard.Section("furniture");
    for (const std::string& name : names)
    {
        bool elsewhere = name == "clock_hour" || name == "clock_minute" || name.rfind("item_", 0) == 0 || (name.rfind("plant_", 0) == 0 && name != "plant_pot");
        for (const auto* group : {&doors, &caves, &outside, &scenes, &rocks, &mission, &structures, &roofs, &drones, &vehicles, &stands, &stations})
        {
            elsewhere = elsewhere || (name != "plant_pot" && std::any_of(group->begin(), group->end(), [&](const std::string& start) { return name.rfind(start, 0) == 0; }));
        }
        if (!elsewhere)
        {
            yard.Show(name, PropParts(name));
        }
    }
    family("doors and lockers", doors);
    family("mission", mission);
    family("trade counters", stands);
    family("on the roofs", roofs);
    family("what was left", scenes);
    family("pad", outside);
    family("cave ways", caves);
    family("stations", stations);
    yard.Section("ore");
    for (const std::string& name : names)
    {
        if (std::any_of(rocks.begin(), rocks.end(), [&](const std::string& start) { return name.rfind(start, 0) == 0; }))
        {
            yard.Show(name, DepositParts(name, resources), true);
        }
    }

    yard.Section("cargo");
    yard.Show("drum", Cargo::Drawn(Cargo::Drum({0.2f, 0.3f, 0.42f})));
    yard.Show("pallet", Cargo::Drawn(Cargo::WrappedPallet(1.3f)));
    yard.Show("container 6m", Cargo::Drawn(Cargo::ShippingContainer(6.06f, {0.5f, 0.24f, 0.14f})));
    yard.Show("container 12m", Cargo::Drawn(Cargo::ShippingContainer(12.19f, {0.2f, 0.3f, 0.36f})));

    const Material rock = Surfaces::Apply(Material::Diffuse({0.34f, 0.31f, 0.28f}, 0.95f), "rock_cliff", 4.0f, 0.35f);
    const Material ice = Surfaces::Apply(Material::Diffuse({0.7f, 0.8f, 0.88f}, 0.25f), "ice_cliff", 3.0f, 0.5f);
    const Material crystal = Material::Diffuse({0.5f, 0.62f, 0.7f}, 0.15f);
    const Material basalt = Surfaces::Apply(Material::Diffuse({0.16f, 0.15f, 0.15f}, 0.9f), "basalt", 3.0f, 0.4f);
    const Material wood = Surfaces::Apply(Material::Diffuse({0.75f, 0.7f, 0.65f}, 0.9f), "soil_cliff", 1.2f, 0.25f);
    const Material dead = Material::Diffuse({0.3f, 0.26f, 0.21f}, 0.9f);
    Material leaves = Material::Diffuse(glm::vec3(1.0f), 0.7f);
    leaves.baseColorTexture = Surfaces::FoliageAtlas();
    leaves.cutout = true;
    {
        using Kind = SiteScatter::Kind;
        const struct
        {
            Kind kind;
            const char* name;
            const Material* material;
            float size;
        } kGrown[] = {{Kind::Boulder, "boulder", &rock, 1.5f},   {Kind::Spire, "spire", &rock, 4.0f},   {Kind::IceShard, "ice shard", &ice, 2.0f},
                      {Kind::Crystal, "crystal", &crystal, 1.5f}, {Kind::Basalt, "basalt", &basalt, 2.5f}, {Kind::Shrub, "shrub", &wood, 1.2f},
                      {Kind::Tree, "tree", &wood, 8.0f},          {Kind::DeadTree, "dead tree", &wood, 8.0f}, {Kind::Grass, "grass", &wood, 0.7f}};
        yard.Section("on the ground");
        for (const auto& each : kGrown)
        {
            for (int variant = 0; variant < SiteScatter::kVariants; ++variant)
            {
                const glm::mat4 grown = glm::scale(glm::mat4(1.0f), glm::vec3(each.size));
                Parts parts;
                MeshData body;
                body.Append(SiteScatter::Shape(each.kind, variant, 7u), grown);
                MeshData crown;
                crown.Append(SiteScatter::Leaves(each.kind, variant, 7u, {0.2f, 0.34f, 0.14f}), grown);
                parts.emplace_back(*each.material, std::move(body));
                parts.emplace_back(leaves, std::move(crown));
                yard.Show(std::string(each.name) + " " + std::to_string(variant + 1), parts);
            }
        }
    }

    yard.Section("on the sea floor");
    for (const auto& [name, made] : SeaFloor::Shapes())
    {
        Parts parts;
        for (size_t k = 0; k < SeaFloor::kStuffs; ++k)
        {
            if (!made[k].vertices.empty())
            {
                parts.emplace_back(SeaFloor::Look(static_cast<SeaFloor::Stuff>(k)), made[k]);
            }
        }
        yard.Show(name, parts);
    }

    yard.Section("birds and fish");
    for (const auto& [name, made] : Wildlife::Shapes())
    {
        yard.Show(name, {{Wildlife::Coat(), made}});
    }

    yard.Section("round the buildings");
    {
        using Kind = SitePlan::BlockKind;
        const Material concrete = Surfaces::Apply(Material::Diffuse({0.3f, 0.3f, 0.29f}, 0.85f), "concrete_slab", 6.0f, 0.3f);
        const Material steel = Surfaces::Apply(Material::Metal({0.22f, 0.22f, 0.23f}, 0.6f), "pipe_steel", 1.0f, 0.3f);
        const Material paint = Surfaces::Apply(Material::Diffuse({0.6f, 0.6f, 0.56f}, 0.55f), "helmet_composite", 0.8f, 0.0f);
        const Material hazard = Surfaces::Apply(Material::Diffuse({0.78f, 0.6f, 0.12f}, 0.5f), "helmet_composite", 0.8f, 0.0f);
        const Material pipe = Surfaces::Apply(Material::Metal({0.34f, 0.35f, 0.36f}, 0.5f), "pipe_steel", 1.0f, 0.3f);
        const Material dark = Material::Diffuse({0.05f, 0.05f, 0.055f}, 0.6f);
        Material glow = Material::Diffuse({1.0f, 0.55f, 0.15f}, 1.0f);
        glow.emissive = {6.0f, 2.6f, 0.6f};
        const SiteStructures::Materials made{concrete, steel, paint, hazard, pipe, rock, dark, glow};
        const struct
        {
            Kind kind;
            const char* name;
            glm::vec3 size;
            glm::vec3 room; // what it needs about it
        } kStructures[] = {{Kind::Headframe, "headframe", {8.0f, 20.0f, 8.0f}, {14.0f, 20.0f, 46.0f}},
                           {Kind::SpoilHeap, "spoil heap", {15.0f, 5.5f, 16.0f}, {18.0f, 5.5f, 18.0f}},
                           {Kind::PipeRack, "pipe rack", {16.0f, 6.0f, 3.0f}, {17.0f, 6.0f, 5.0f}},
                           {Kind::FlareStack, "flare stack", {1.2f, 28.0f, 1.2f}, {12.0f, 28.0f, 12.0f}},
                           {Kind::Bund, "bund", {20.0f, 1.0f, 20.0f}, {22.0f, 1.0f, 22.0f}},
                           {Kind::Gantry, "gantry", {18.0f, 11.0f, 9.0f}, {21.0f, 11.0f, 12.0f}},
                           {Kind::SolarArray, "solar array", {16.0f, 2.5f, 8.0f}, {18.0f, 2.5f, 10.0f}},
                           {Kind::Dish, "dish", {9.0f, 9.0f, 9.0f}, {12.0f, 9.0f, 12.0f}},
                           {Kind::Fence, "fence, low", {5.0f, 1.2f, 5.0f}, {7.0f, 2.2f, 7.0f}},
                           {Kind::Fence, "fence", {12.0f, 2.2f, 8.0f}, {14.0f, 2.2f, 11.0f}},
                           {Kind::Fence, "fence, tall", {20.0f, 3.0f, 12.0f}, {22.0f, 3.5f, 14.0f}},
                           {Kind::WeatherStation, "weather station", {1.0f, 6.0f, 1.0f}, {4.0f, 6.0f, 4.0f}}};
        for (const auto& each : kStructures)
        {
            const glm::vec3 foot = yard.Space(each.name, each.room);
            SitePlan::Block block;
            block.kind = each.kind;
            block.centre = foot + glm::vec3(0.0f, each.size.y * 0.5f, 0.0f);
            block.size = each.size;
            block.yaw = glm::pi<float>();
            SiteStructures::Build(block, foot, builder, made, 7u);
            LoadingPulse();
        }
    }

    yard.Section("landmarks");
    {
        const struct
        {
            Landmark::Kind kind;
            const char* name;
            const Material* material;
        } kGreat[] = {{Landmark::Kind::Arch, "arch", &rock},         {Landmark::Kind::Spire, "great spire", &rock},    {Landmark::Kind::Butte, "butte", &rock},
                      {Landmark::Kind::BalancedRock, "balanced rock", &rock}, {Landmark::Kind::Crystals, "crystals", &crystal}, {Landmark::Kind::IceTower, "ice tower", &ice},
                      {Landmark::Kind::Mast, "old mast", &dead}};
        for (const auto& each : kGreat)
        {
            Landmark::Placed placed;
            placed.kind = each.kind;
            placed.size = 16.0f;
            placed.radius = 8.0f;
            placed.seed = 11u;
            yard.Show(each.name, {{*each.material, Landmark::Shape(placed)}});
        }
    }

    yard.Section("at an outpost");
    {
        using Works = Outpost::Works;
        const auto show = [&](const std::string& name, const std::function<void(Works&)>& build) { yard.Show(name, OutpostParts(build), true); };
        for (int k = 0; k < static_cast<int>(OutpostAreas::Kind::All); ++k)
        {
            const auto kind = static_cast<OutpostAreas::Kind>(k);
            if (kind != OutpostAreas::Kind::Count)
            {
                show(OutpostAreas::NameOf(kind), [&](Works& w) { OutpostAreas::Build(w, kind); });
            }
        }
        show("footbridge", [](Works& w) { OutpostAreas::Bridge(w, 14.0f); });
        for (int k = 0; k < static_cast<int>(OutpostHalls::Inside::Count); ++k)
        {
            static constexpr const char* kNames[] = {"hangar, a ship", "hangar, freight", "hangar, garage", "hangar, plant"};
            show(kNames[k], [&](Works& w) { OutpostHalls::Hangar(w, 24.0f, 28.0f, 8.0f, static_cast<OutpostHalls::Roof>(k % 4), static_cast<OutpostHalls::Inside>(k), {}); });
        }
        show("dome", [](Works& w) { OutpostHalls::Dome(w, 11.0f, {}); });
        show("tower", [](Works& w) { OutpostHalls::Tower(w, 3, {}); });
        for (int k = 0; k < static_cast<int>(OutpostHalls::Room::Count); ++k)
        {
            static constexpr const char* kNames[] = {"cabin, gate", "cabin, comms", "cabin, canteen", "cabin, watch"};
            show(kNames[k], [&](Works& w) { OutpostHalls::Cabin(w, 8.0f, 5.4f, static_cast<OutpostHalls::Room>(k), {}); });
        }
        show("hut", [](Works& w) { OutpostHalls::Hut(w, 3.4f, 9.0f, true, {}); });
        show("modules", [](Works& w) { OutpostHalls::Modules(w, 2, 2, {}); });
    }

    family("vehicles", vehicles);
    if (const std::shared_ptr<ModelAsset> shuttle = Vehicles::Load("shuttle"))
    {
        yard.Show("shuttle", Cargo::Drawn(Vehicles::Posed(*shuttle, Shuttle::kDoorsClip, 0.0f)));
    }
    for (const ShipKind& kind : kShipKinds)
    {
        yard.Show(kind.id, HullParts(kind));
    }

    yard.Section("support drone");
    for (const auto& [form, name] : {std::pair{DroneForm::Folded, "drone_stowed"}, std::pair{DroneForm::Drive, "drone_driving"}, std::pair{DroneForm::Crawl, "drone_climbing"},
                                     std::pair{DroneForm::Leap, "drone_leaping"}, std::pair{DroneForm::Swim, "drone_swimming"}})
    {
        DroneRig rig;
        rig.Reset({glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), form, false});
        for (int i = 0; i < 60; ++i)
        {
            rig.Update(nullptr, {glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), form, false}, 1.0f / 60.0f);
        }
        MeshData whole;
        for (int piece = 0; piece < DroneRig::kPieces; ++piece)
        {
            whole.Append(DroneRig::MeshOf(DroneRig::ModelOf(piece)), rig.Of(piece));
        }
        whole.Append(DroneRig::MeshOf("drone_head"), glm::translate(glm::mat4(1.0f), {0.0f, rig.NeckHeight(), DroneRig::kHeadForward}));
        yard.Show(name, {{DroneRig::Paint(), whole}});
    }

    yard.Section("aboard");
    for (const char* name : {"suit_locker", "door_control", "hangar_doors"})
    {
        if (const std::shared_ptr<ModelAsset> model = Vehicles::Load(name))
        {
            yard.Show(name, Cargo::Drawn(*model));
        }
    }

    const float end = yard.End() - 4.0f;
    Transform floor;
    floor.position = {(kWest + kEast + 6.0f) * 0.5f, -0.25f, (kFirst + 5.0f + end) * 0.5f};
    builder.AddBox("yard_floor", floor, {kEast + 6.0f - kWest, 0.5f, kFirst + 5.0f - end}, Material::Diffuse({0.17f, 0.175f, 0.185f}, 0.92f), 24.0f);
    builder.FlushBatches();
    if (physics != nullptr)
    {
        physics->OptimizeBroadPhase();
    }
    PRED_LOG_INFO(Gameplay, "Model yard: {} models, to z {:.0f}", g_places.size(), end);
}

} // namespace pred::ModelYard
