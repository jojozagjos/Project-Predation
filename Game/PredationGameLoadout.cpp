// The loadout locker

#include "Game/World/ScreenHousing.h"
#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Game/World/LabMap.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/World/TestMap.h"

#include <imgui.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <string>

namespace pred
{
namespace
{
// The locker's screen
constexpr float kScreenW = 1.1f;
constexpr float kScreenH = 0.62f;
constexpr int kWide = 512;
constexpr int kHigh = 288;
// How far from its screen someone can be and still be using it
constexpr float kLockerReach = 3.5f;

constexpr ImU32 kGold = IM_COL32(255, 176, 64, 255);
constexpr ImU32 kInk = IM_COL32(226, 230, 236, 255);
constexpr ImU32 kMuted = IM_COL32(128, 136, 148, 255);
constexpr ImU32 kLine = IM_COL32(70, 78, 90, 200);

const Rgb kAmber{255, 170, 60};
const Rgb kAmberDim{120, 76, 24};
const Rgb kSoft{190, 196, 204};
const Rgb kFaint{90, 96, 104};

std::string Upper(std::string text)
{
    for (char& c : text)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

MeshData LockerQuad()
{
    MeshData mesh;
    const float w = kScreenW * 0.5f;
    const float h = kScreenH * 0.5f;
    const glm::vec3 normal{0.0f, 0.0f, 1.0f};
    mesh.vertices.push_back(MeshVertex{{-w, h, 0.0f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{w, h, 0.0f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{w, -h, 0.0f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{-w, -h, 0.0f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 3, 2, 0, 2, 1, 0, 1, 2, 0, 2, 3};
    return mesh;
}

} // namespace

void PredationGame::DrawLoadoutFront()
{
    // The locker's front
    if (!m_loadoutTexture.IsValid())
    {
        return;
    }
    std::string key;
    const std::vector<ItemId> issued = Loadouts::Issued(m_items);
    std::map<std::string, int> counts;
    if (m_campaignOpen)
    {
        counts = Stock();
    }
    for (const ItemId id : issued)
    {
        const ItemDefinition* item = m_items.Get(id);
        key += item->key + ":" + std::to_string(counts.count(item->key) != 0 ? counts[item->key] : -1) + (KitWanted(id) ? "!" : "") + ";";
    }
    if (key == m_loadoutFrontKey)
    {
        return;
    }
    m_loadoutFrontKey = key;
    ScreenCanvas canvas(kWide, kHigh);
    canvas.Clear({8, 10, 12});
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 52.0f, {44, 26, 8});
    canvas.Text(18, 12, "LOADOUT", kAmber, 4);
    const char* heading = m_campaignOpen ? "ARMORY STOCK" : "KIT ISSUE";
    canvas.Text(kWide - canvas.TextWidth(heading, 2) - 18, 20, heading, kSoft, 2);
    canvas.Line(0.0f, 52.0f, static_cast<float>(kWide), 52.0f, kAmberDim, 2);
    const std::map<std::string, int> starting = m_armouryRules.Starting();
    int row = 0;
    for (const ItemId id : issued)
    {
        const ItemDefinition* item = m_items.Get(id);
        if (m_campaignOpen && (counts.count(item->key) == 0 || counts[item->key] <= 0))
        {
            continue;
        }
        const int column = row % 2;
        const int line = row / 2;
        const float x = 14.0f + static_cast<float>(column) * 247.0f;
        const float y = 62.0f + static_cast<float>(line) * 34.0f;
        if (y + 30.0f > static_cast<float>(kHigh - 6))
        {
            break;
        }
        const bool briefed = KitWanted(id);
        const int have = counts.count(item->key) != 0 ? counts[item->key] : -1;
        // Its tile: lit for what the briefing asked for, dim for none left
        const Rgb back = briefed ? Rgb{56, 34, 10} : Rgb{18, 22, 26};
        canvas.Fill(x, y, x + 237.0f, y + 30.0f, back);
        canvas.Box(x, y, x + 237.0f, y + 30.0f, briefed ? kAmber : kFaint);
        // Its kind's colour along its left edge
        const glm::vec3 tint = glm::clamp(item->color, 0.0f, 1.0f);
        canvas.Fill(x + 1.0f, y + 1.0f, x + 5.0f, y + 29.0f, {static_cast<uint8_t>(tint.r * 255.0f), static_cast<uint8_t>(tint.g * 255.0f), static_cast<uint8_t>(tint.b * 255.0f)});
        const Rgb ink = have == 0 ? kFaint : briefed ? kAmber : kSoft;
        std::string name = Upper(item->name);
        if (name.size() > 15)
        {
            name.resize(15);
        }
        canvas.Text(static_cast<int>(x) + 12, static_cast<int>(y) + 5, name.c_str(), ink, 2);
        if (briefed)
        {
            canvas.Text(static_cast<int>(x) + 12, static_cast<int>(y) + 21, "BRIEFED", kAmber, 1);
        }
        if (have >= 0)
        {
            const std::string count = "x" + std::to_string(have);
            canvas.Text(static_cast<int>(x + 230.0f) - canvas.TextWidth(count.c_str(), 2), static_cast<int>(y) + 5, count.c_str(), have == 0 ? kFaint : kSoft, 2);
            // How much of what it began with is left
            const auto full = starting.find(item->key);
            const float share = full != starting.end() && full->second > 0 ? std::clamp(static_cast<float>(have) / static_cast<float>(full->second), 0.0f, 1.0f) : 1.0f;
            canvas.Fill(x + 150.0f, y + 23.0f, x + 230.0f, y + 26.0f, {30, 34, 40});
            canvas.Fill(x + 150.0f, y + 23.0f, x + 150.0f + 80.0f * share, y + 26.0f, share < 0.25f ? Rgb{200, 70, 40} : kAmberDim);
        }
        ++row;
    }
    canvas.Box(1.0f, 1.0f, static_cast<float>(kWide - 2), static_cast<float>(kHigh - 2), kFaint);
    canvas.Lines();
    m_app->GetTextures().Update(m_loadoutTexture, canvas.image);
}

void PredationGame::BuildLoadoutLocker()
{
    TextureLibrary& textures = m_app->GetTextures();
    m_loadoutTexture = textures.CreateDynamic(kWide, kHigh, "loadout_screen");
    m_loadoutFrontKey.clear();
    DrawLoadoutFront();

    m_loadoutScreen = AddLoadoutScreen(m_ship.LoadoutLocker(), m_loadoutTexture, "loadout_screen");

    m_testLoadoutTexture = textures.CreateDynamic(kWide, kHigh, "test_loadout_screen");
    if (m_testLoadoutTexture.IsValid())
    {
        ScreenCanvas canvas(kWide, kHigh);
        canvas.Clear({8, 10, 12});
        canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 52.0f, {44, 26, 8});
        canvas.Text(18, 12, "LOADOUT", kAmber, 4);
        canvas.Line(0.0f, 52.0f, static_cast<float>(kWide), 52.0f, kAmberDim, 2);
        canvas.Text((kWide - canvas.TextWidth("ALL ITEMS", 5)) / 2, 120, "ALL ITEMS", kSoft, 5);
        canvas.Text((kWide - canvas.TextWidth("NO LIMIT", 3)) / 2, 182, "NO LIMIT", kAmber, 3);
        canvas.Box(1.0f, 1.0f, static_cast<float>(kWide - 2), static_cast<float>(kHigh - 2), kFaint);
        canvas.Lines();
        textures.Update(m_testLoadoutTexture, canvas.image);
    }
    const std::array<CinePose, 2> poses = TestLoadoutPoses();
    for (size_t i = 0; i < poses.size(); ++i)
    {
        m_testLoadouts[i] = AddLoadoutScreen(poses[i], m_testLoadoutTexture, "test_loadout_screen");
    }
}

std::array<CinePose, 2> PredationGame::TestLoadoutPoses()
{
    // On the equipment bay's board and the lab's south wall, both facing north
    const glm::quat north = glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    constexpr float kOff = 0.07f;
    CinePose bay;
    bay.position = {TestMapSpec::kEquipmentBayX, 1.45f, TestMapSpec::kBayZ + 1.85f - kOff};
    bay.rotation = north;
    CinePose lab;
    lab.position = {LabSpec::kLoadoutX, 1.45f, LabSpec::kZ + LabSpec::kHalf - kOff};
    lab.rotation = north;
    return {bay, lab};
}

Loadouts::Source PredationGame::KitFrom() const
{
    return m_map == MapChoice::TestMap || m_map == MapChoice::Lab ? Loadouts::Source::Everything : m_campaignOpen ? Loadouts::Source::Armoury : Loadouts::Source::Locker;
}

Entity PredationGame::AddLoadoutScreen(const CinePose& at, TextureHandle picture, const char* name)
{
    Transform transform;
    transform.position = at.position;
    transform.rotation = at.rotation;
    Material material = Material::Diffuse(glm::vec3(1.0f), 0.3f);
    material.baseColorTexture = picture;
    material.emissive = glm::vec3(1.25f);
    material.emissiveTextured = true;
    MakeScreenGlass(material);
    AddScreenHousing(m_scene, m_app->GetMeshes(), transform, {kScreenW, kScreenH}, ScreenHousingStyle{0.04f, 0.06f, 0.012f, true});
    const Entity screen = m_scene.CreateMeshEntity(name, transform, m_app->GetMeshes().Upload(LockerQuad(), "loadout_screen"), material);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(screen))
    {
        renderer->castsShadow = false;
    }

    Interactable interactable;
    interactable.entity = screen;
    interactable.kind = InteractionKind::Loadout;
    interactable.verb = "Choose";
    interactable.name = "loadout";
    interactable.range = 2.6f;
    m_interactions.Register(interactable);
    return screen;
}

glm::vec3 PredationGame::LockerBy(const glm::vec3& from) const
{
    if (KitFrom() == Loadouts::Source::Everything)
    {
        const std::array<CinePose, 2> poses = TestLoadoutPoses();
        return glm::distance(poses[0].position, from) < glm::distance(poses[1].position, from) ? poses[0].position : poses[1].position;
    }
    // The ship's, or a shuttle's own once it is fitted
    glm::vec3 best = m_ship.LoadoutLocker().position;
    if (m_campaignOpen && m_campaign.Upgrade("shuttle") >= 1)
    {
        for (const VehicleProp* shuttle : {&m_ship.Shuttle(), &m_facility.Shuttle()})
        {
            const Transform* at = m_scene.GetTransform(shuttle->Part(Shuttle::kLocker));
            if (at != nullptr && glm::distance(at->position, from) < glm::distance(best, from))
            {
                best = at->position;
            }
        }
    }
    return best;
}

void PredationGame::OpenLoadout()
{
    // Everybody chooses every time
    m_loadoutChoice.clear();
    const Loadouts::Source from = KitFrom();
    for (const ItemId id : Loadouts::Issued(m_items, from))
    {
        m_loadoutChoice.push_back({id, from != Loadouts::Source::Everything && KitWanted(id) ? 1 : 0});
    }
    if (from == Loadouts::Source::Everything)
    {
        // What is carried already stays unless it is taken off
        for (int i = 0; i < m_inventory.SlotCount(); ++i)
        {
            const Inventory::Slot& slot = m_inventory.At(i);
            for (LoadoutPick& pick : m_loadoutChoice)
            {
                pick.count += !slot.IsEmpty() && pick.item == slot.item ? slot.count : 0;
            }
        }
    }
    if (from == Loadouts::Source::Armoury)
    {
        std::map<std::string, int> stock = Stock();
        Armoury::HandBack(stock, m_items, m_weaponData, m_inventory);
        m_loadoutChoice = Armoury::Within(m_items, stock, m_loadoutChoice);
        for (const ItemId id : Loadouts::Issued(m_items))
        {
            if (std::none_of(m_loadoutChoice.begin(), m_loadoutChoice.end(), [&](const LoadoutPick& pick) { return pick.item == id; }))
            {
                m_loadoutChoice.push_back({id, 0});
            }
        }
        // In the locker's own order, as before
        const std::vector<ItemId> order = Loadouts::Issued(m_items);
        std::stable_sort(m_loadoutChoice.begin(), m_loadoutChoice.end(), [&](const LoadoutPick& a, const LoadoutPick& b)
                         { return std::find(order.begin(), order.end(), a.item) < std::find(order.begin(), order.end(), b.item); });
    }
    m_loadoutOpen = true;
    m_loadoutScroll = 0.0f;
    m_loadoutScrolled = 0.0f;
    m_loadoutShown = -1;
    m_loadoutGlow.clear();
    m_loadoutGuns = false;
    m_inventoryOpen = false;
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
}

void PredationGame::CloseLoadout()
{
    if (!m_loadoutOpen)
    {
        return;
    }
    m_loadoutOpen = false;
    m_wantMouseCaptured = !m_paused;
    UpdateMouseCapture();
}

void PredationGame::DrawKit(const Loadout& wanted)
{
    // Whatever is in the hands is put down first
    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        m_inventory.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve, m_weapon.side);
    }
    m_inventory.SelectSlot(Inventory::kNoSlot);
    m_weapon = WeaponState{};
    m_ammoSlot = Inventory::kNoSlot;
    // In a campaign, out of the ship's armoury
    LoadoutMessage message;
    for (int i = 0; i < m_inventory.SlotCount(); ++i)
    {
        const Inventory::Slot& slot = m_inventory.At(i);
        const ItemDefinition* item = m_items.Get(slot.item);
        const WeaponDefinition* weapon = item != nullptr && !slot.IsEmpty() && item->loadoutMax > 0 ? m_weaponData.Get(m_weaponData.ForItem(item->key)) : nullptr;
        if (weapon != nullptr && message.back.size() < LoadoutMessage::kMaxBack)
        {
            const int rounds = std::max(slot.rounds < 0 ? weapon->magazineSize : slot.rounds, 0) + std::max(slot.reserve < 0 ? weapon->reserveOnPickup : slot.reserve, 0);
            message.back.push_back({static_cast<uint16_t>(slot.item), static_cast<uint16_t>(std::min(rounds, 1023))});
        }
    }
    Loadout kit = wanted;
    std::map<std::string, int> stock;
    const Loadouts::Source from = KitFrom();
    const bool armoury = from == Loadouts::Source::Armoury;
    if (armoury)
    {
        stock = Stock();
        Armoury::HandBack(stock, m_items, m_weaponData, m_inventory);
        kit = Armoury::Within(m_items, stock, kit);
    }
    const Loadout drawn = Loadouts::Draw(m_items, m_inventory, kit, from);
    if (armoury)
    {
        Armoury::Issue(stock, m_items, m_weaponData, m_inventory, drawn);
        // A client's own count is the host's to keep
        if (IsAuthority())
        {
            m_campaign.stock = stock;
            CampaignChanged();
        }
    }
    if (m_sessionMode == SessionMode::Client)
    {
        for (const LoadoutPick& pick : drawn)
        {
            message.picks.push_back({static_cast<uint16_t>(pick.item), static_cast<uint8_t>(pick.count)});
        }
        m_client.SendLoadout(message);
    }
    PlaySound(m_sounds.locker.Pick(), LockerBy(m_player.State().position), 0.6f);
    PRED_LOG_INFO(Gameplay, "Drew a kit: {}", Loadouts::ToText(m_items, drawn));
    m_app->GetConsole().Print("Drew " + (drawn.empty() ? std::string("nothing") : Loadouts::ToText(m_items, drawn)));
}

void PredationGame::ServeLoadout(uint8_t player, const LoadoutMessage& message)
{
    // At the locker, or near enough allowing for the time it took to arrive
    const glm::vec3 at = PlayerPosition(player);
    const glm::vec3 locker = LockerBy(at);
    if (glm::length(glm::vec2(at.x - locker.x, at.z - locker.z)) > kLockerReach + 2.0f || std::abs(at.y - locker.y) > 3.0f)
    {
        PRED_LOG_WARN(Network, "Player {} drew a kit away from the locker; ignored", player);
        return;
    }
    Loadout kit;
    for (const LoadoutMessage::Pick& pick : message.picks)
    {
        kit.push_back({static_cast<ItemId>(pick.item), pick.count});
    }
    const Loadouts::Source from = KitFrom();
    kit = Loadouts::Clamp(m_items, kit, m_inventory.SlotCount(), from);
    // In a campaign, out of the armoury
    if (from == Loadouts::Source::Armoury)
    {
        std::map<std::string, int>& stock = Stock();
        std::map<ItemId, int> carried;
        for (const ItemId id : Loadouts::Issued(m_items))
        {
            carried[id] = m_host.CarriedCount(player, static_cast<uint16_t>(id));
        }
        std::map<ItemId, int> rounds;
        for (const LoadoutMessage::Back& back : message.back)
        {
            const ItemDefinition* item = m_items.Get(static_cast<ItemId>(back.item));
            const WeaponDefinition* weapon = item != nullptr ? m_weaponData.Get(m_weaponData.ForItem(item->key)) : nullptr;
            const int most = weapon != nullptr ? (weapon->magazineSize + weapon->reserveOnPickup) * carried[static_cast<ItemId>(back.item)] : 0;
            rounds[static_cast<ItemId>(back.item)] = std::min(rounds[static_cast<ItemId>(back.item)] + back.rounds, most);
        }
        Armoury::HandBack(stock, m_items, carried, rounds);
        kit = Armoury::Within(m_items, stock, kit);
        Armoury::Issue(stock, m_items, m_weaponData, kit);
        CampaignChanged();
    }
    // Everything from the locker they had before went back into it
    for (const ItemId id : Loadouts::Issued(m_items, from))
    {
        const auto found = std::find_if(kit.begin(), kit.end(), [&](const LoadoutPick& pick) { return pick.item == id; });
        m_host.SetCarried(player, static_cast<uint16_t>(id), found != kit.end() ? found->count : 0);
    }
    PlaySound(m_sounds.locker.Pick(), locker, 0.6f);
}

void PredationGame::UpdateStowing(float dt)
{
    // Anything of the armoury's put down aboard goes back into it
    if (!m_campaignOpen || !IsAuthority() || m_map != MapChoice::Ship)
    {
        m_stowSince.clear();
        return;
    }
    constexpr float kNobodyNear = 5.0f; // metres
    constexpr float kLeftFor = 4.0f;    // seconds
    const glm::vec3 locker = m_ship.LoadoutLocker().position;
    const std::vector<WorldObjects::Pickup>& pickups = m_world.Pickups();
    for (int i = 0; i < static_cast<int>(pickups.size()); ++i)
    {
        const WorldObjects::Pickup& pickup = pickups[static_cast<size_t>(i)];
        const ItemDefinition* item = m_items.Get(pickup.item);
        const Transform* where = pickup.alive ? m_scene.GetTransform(pickup.entity) : nullptr;
        // Only what is in the ship's own rooms
        if (item == nullptr || item->loadoutMax <= 0 || where == nullptr || !ShipMap::Aboard(where->position))
        {
            m_stowSince.erase(i);
            continue;
        }
        const glm::vec3 at = where->position;
        const bool byLocker = glm::length(glm::vec2(at.x - locker.x, at.z - locker.z)) < kLockerReach && std::abs(at.y - locker.y) < 2.5f;
        bool near = m_player.State().alive && glm::distance(m_player.State().position, at) < kNobodyNear;
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            near = near || (remote.alive && glm::distance(remote.position, at) < kNobodyNear);
        }
        float& since = m_stowSince[i];
        since = near ? 0.0f : since + dt;
        if (!byLocker && since < kLeftFor)
        {
            continue;
        }
        // Back in: the thing, and the rounds a weapon has in it
        std::map<ItemId, int> carried{{pickup.item, pickup.count}};
        std::map<ItemId, int> rounds;
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            rounds[pickup.item] = std::max(pickup.rounds < 0 ? weapon->magazineSize : pickup.rounds, 0) +
                                  std::max(pickup.reserve < 0 ? weapon->reserveOnPickup : pickup.reserve, 0);
        }
        Armoury::HandBack(Stock(), m_items, carried, rounds);
        CampaignChanged();
        PRED_LOG_INFO(Gameplay, "Stowed {} x{} back in the armoury", item->key, pickup.count);
        m_world.ConsumePickup(i, m_scene, m_app->GetPhysics(), m_interactions);
        m_stowSince.erase(i);
        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::PickupTaken;
            event.index = static_cast<uint16_t>(i);
            event.player = kNobody;
            event.quiet = true;
            m_host.Broadcast(event);
        }
    }
}

void PredationGame::DrawLoadoutPanel()
{
    // Walked away from it, or something else has the picture
    const glm::vec3 eye = m_player.State().position + glm::vec3(0.0f, 1.5f, 0.0f);
    if (m_screen != Screen::Playing || CinematicFilmed() || !m_player.State().alive ||
        glm::distance(eye, LockerBy(eye)) > kLockerReach)
    {
        CloseLoadout();
        return;
    }

    const int slots = m_inventory.SlotCount();
    const Loadouts::Source from = KitFrom();
    const bool armoury = from == Loadouts::Source::Armoury;
    const bool unlimited = from == Loadouts::Source::Everything;
    const int kept = Loadouts::KeptSlots(m_items, m_inventory, from);
    const int room = slots - kept;
    // In a campaign, the ship's armoury
    std::map<std::string, int> stock;
    if (armoury)
    {
        stock = Stock();
        Armoury::HandBack(stock, m_items, m_weaponData, m_inventory);
    }
    const auto mostOf = [&](const ItemDefinition& item) { return unlimited ? 63 : armoury ? std::max(stock[item.key], 0) : item.loadoutMax; };
    const auto usedNow = [&] { return Loadouts::SlotsFor(m_items, m_loadoutChoice); };
    const auto canAdd = [&](const LoadoutPick& pick, const ItemDefinition& item)
    {
        // More only while it fits
        const bool needsSlot = pick.count % std::max(item.maxStack, 1) == 0;
        return pick.count < mostOf(item) && !(needsSlot && usedNow() >= room);
    };
    // Only what there is to take
    std::vector<int> cards;
    for (int i = 0; i < static_cast<int>(m_loadoutChoice.size()); ++i)
    {
        const ItemDefinition* item = m_items.Get(m_loadoutChoice[static_cast<size_t>(i)].item);
        if (item != nullptr && mostOf(*item) > 0)
        {
            cards.push_back(i);
        }
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImGuiIO& io = ImGui::GetIO();
    const float dt = std::min(io.DeltaTime, 0.05f);
    const float s = std::clamp(std::min(viewport->Size.y / 940.0f, viewport->Size.x / 1560.0f), 0.8f, 1.5f);
    constexpr int kColumns = 4;
    const float kCardW = 148.0f * s;
    const float kCardH = 140.0f * s;
    const float kGap = 10.0f * s;
    const float kPad = 22.0f * s;
    const float kBar = 16.0f * s; // the scroll bar's strip
    const float kDetailWide = 330.0f * s;
    const float kHead = 54.0f * s;
    const float kFoot = 176.0f * s;
    const int rows = std::max((static_cast<int>(cards.size()) + kColumns - 1) / kColumns, 1);
    const float gridWide = kColumns * kCardW + (kColumns - 1) * kGap;
    const float contentHigh = static_cast<float>(rows) * (kCardH + kGap) - kGap;
    const float gridHigh = std::min(std::clamp(contentHigh, 440.0f * s, 2.0f * kCardH + 2.0f * kGap + kCardH), viewport->Size.y - 40.0f * s - kHead - kFoot - 40.0f * s);
    const float wide = kPad * 3.0f + gridWide + kBar + kDetailWide;
    const float high = kHead + 20.0f * s + gridHigh + kFoot;
    const ImVec2 at{viewport->Pos.x + (viewport->Size.x - wide) * 0.5f, viewport->Pos.y + (viewport->Size.y - high) * 0.5f};
    const ImVec2 end{at.x + wide, at.y + high};

    ImGui::GetBackgroundDrawList()->AddRectFilled(viewport->Pos, {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y}, IM_COL32(4, 6, 9, 175));
    ImGui::SetNextWindowPos(at, ImGuiCond_Always);
    ImGui::SetNextWindowSize({wide, high}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (!ImGui::Begin("##Loadout", nullptr,
                      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                          ImGuiWindowFlags_NoScrollWithMouse))
    {
        ImGui::End();
        ImGui::PopStyleVar(2);
        return;
    }
    ImGui::SetWindowFontScale(s);
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float base = ImGui::GetFontSize();
    const ImVec2 mouse = io.MousePos;
    const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool rightClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    const auto inside = [&](ImVec2 min, ImVec2 max) { return mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y; };
    const auto middled = [&](float x, float width, float y, float size, ImU32 colour, const std::string& text)
    {
        const float own = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
        const float fit = std::min(1.0f, (width - 8.0f * s) / std::max(own, 1.0f));
        list->AddText(font, size * fit, {x + (width - own * fit) * 0.5f, y + size * (1.0f - fit) * 0.5f}, colour, text.c_str());
    };
    bool changed = false;
    bool refused = false;

    // The panel: as the inventory's
    list->AddRectFilledMultiColor(at, end, IM_COL32(18, 22, 28, 244), IM_COL32(18, 22, 28, 244), IM_COL32(10, 12, 16, 250), IM_COL32(10, 12, 16, 250));
    list->AddRect(at, end, kLine, 0.0f, 0, 1.0f);
    for (const ImVec2 corner : {at, ImVec2{end.x, at.y}, ImVec2{at.x, end.y}, end})
    {
        const float sx = corner.x == at.x ? 1.0f : -1.0f;
        const float sy = corner.y == at.y ? 1.0f : -1.0f;
        list->AddLine(corner, {corner.x + sx * 22.0f * s, corner.y}, kGold, 2.0f);
        list->AddLine(corner, {corner.x, corner.y + sy * 22.0f * s}, kGold, 2.0f);
    }
    list->AddRectFilled({at.x + 1.0f * s, at.y + 1.0f * s}, {end.x - 1.0f * s, at.y + kHead}, IM_COL32(30, 22, 10, 200));
    list->AddLine({at.x, at.y + kHead}, {end.x, at.y + kHead}, IM_COL32(255, 176, 64, 120), 1.0f);
    // Its tabs: the second once the crew has something for a gun aboard
    std::vector<ItemId> guns;
    for (const int index : cards)
    {
        const ItemId id = m_loadoutChoice[static_cast<size_t>(index)].item;
        const WeaponDefinition* weapon = armoury ? WeaponOf(id) : nullptr;
        if (weapon != nullptr && std::any_of(m_campaign.gunParts.begin(), m_campaign.gunParts.end(), [&](const std::string& part) { return part.ends_with(":" + weapon->key); }))
        {
            guns.push_back(id);
        }
    }
    m_loadoutGuns = m_loadoutGuns && !guns.empty();
    float tabX = at.x + kPad;
    for (const bool gunsTab : {false, true})
    {
        if (gunsTab && guns.empty())
        {
            break;
        }
        const char* name = gunsTab ? "ATTACHMENTS" : "LOADOUT";
        const float tabWide = font->CalcTextSizeA(base * 1.7f, FLT_MAX, 0.0f, name).x;
        const bool on = m_loadoutGuns == gunsTab;
        const bool over = inside({tabX - 10.0f * s, at.y}, {tabX + tabWide + 10.0f * s, at.y + kHead});
        list->AddText(font, base * 1.7f, {tabX, at.y + 14.0f * s}, on ? kGold : over ? kInk : kMuted, name);
        if (on && !guns.empty())
        {
            list->AddRectFilled({tabX, at.y + kHead - 3.0f * s}, {tabX + tabWide, at.y + kHead}, kGold);
        }
        if (over && clicked && !on)
        {
            m_loadoutGuns = gunsTab;
            m_loadoutScrolling = false;
            PlayUiTick("UI/click", 0.5f, 1.0f);
        }
        tabX += tabWide + 34.0f * s;
    }
    const auto bigButton = [&](ImVec2 min, float width, const char* label, bool primary) -> bool
    {
        width *= s;
        const ImVec2 max{min.x + width, min.y + 36.0f * s};
        const bool on = inside(min, max);
        list->AddRectFilled(min, max, primary ? (on ? IM_COL32(255, 196, 96, 255) : kGold) : (on ? IM_COL32(60, 68, 80, 240) : IM_COL32(40, 46, 56, 240)), 3.0f);
        if (!primary)
        {
            list->AddRect(min, max, kLine, 3.0f);
        }
        const ImVec2 size = font->CalcTextSizeA(base * 1.1f, FLT_MAX, 0.0f, label);
        list->AddText(font, base * 1.1f, {min.x + (width - size.x) * 0.5f, min.y + (36.0f * s - size.y) * 0.5f}, primary ? IM_COL32(20, 14, 4, 255) : kInk, label);
        return on && clicked;
    };
    const float buttonsY = end.y - 54.0f * s;
    if (m_loadoutGuns)
    {
        DrawAttachments(list, {at.x + kPad, at.y + kHead + 20.0f * s}, {end.x - kPad, buttonsY - 20.0f * s}, s, guns);
        const bool done = bigButton({end.x - kPad - 180.0f * s, buttonsY}, 180.0f, "DONE", true);
        ImGui::End();
        ImGui::PopStyleVar(2);
        if (done)
        {
            m_loadoutGuns = false;
            PlayNamed("UI/click", m_renderEye, 0.6f, 1.0f, false);
        }
        return;
    }

    // The cards, scrolled when there are more than fit
    const ImVec2 grid{at.x + kPad, at.y + kHead + 20.0f * s};
    const ImVec2 gridEnd{grid.x + gridWide, grid.y + gridHigh};
    const float most = std::max(contentHigh - gridHigh, 0.0f);
    if (inside({grid.x, grid.y}, {gridEnd.x + kBar, gridEnd.y}) && io.MouseWheel != 0.0f)
    {
        m_loadoutScroll -= io.MouseWheel * (kCardH + kGap) * 0.5f;
    }
    if (most > 0.0f)
    {
        const ImVec2 track{gridEnd.x + 8.0f * s, grid.y};
        const float thumb = gridHigh * gridHigh / contentHigh;
        if (clicked && inside({track.x - 4.0f * s, track.y}, {track.x + 10.0f * s, gridEnd.y}))
        {
            m_loadoutScrolling = true;
        }
        m_loadoutScrolling = m_loadoutScrolling && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if (m_loadoutScrolling)
        {
            m_loadoutScroll = (mouse.y - track.y - thumb * 0.5f) / (gridHigh - thumb) * most;
        }
        m_loadoutScroll = std::clamp(m_loadoutScroll, 0.0f, most);
        const float down = (gridHigh - thumb) * std::clamp(m_loadoutScrolled / most, 0.0f, 1.0f);
        list->AddRectFilled(track, {track.x + 5.0f * s, gridEnd.y}, IM_COL32(30, 35, 42, 255), 2.5f);
        list->AddRectFilled({track.x, track.y + down}, {track.x + 5.0f * s, track.y + down + thumb}, m_loadoutScrolling ? kGold : IM_COL32(150, 158, 170, 255), 2.5f);
    }
    else
    {
        m_loadoutScroll = 0.0f;
    }
    m_loadoutScrolled += (m_loadoutScroll - m_loadoutScrolled) * (1.0f - std::exp(-18.0f * dt));
    m_loadoutGlow.resize(m_loadoutChoice.size());
    if (std::find(cards.begin(), cards.end(), m_loadoutShown) == cards.end())
    {
        m_loadoutShown = cards.empty() ? -1 : cards.front();
    }
    list->PushClipRect({grid.x - 2.0f * s, grid.y - 2.0f * s}, {gridEnd.x + 2.0f * s, gridEnd.y + 2.0f * s}, true);
    const bool overGrid = inside(grid, gridEnd);
    for (int c = 0; c < static_cast<int>(cards.size()); ++c)
    {
        const int index = cards[static_cast<size_t>(c)];
        LoadoutPick& pick = m_loadoutChoice[static_cast<size_t>(index)];
        const ItemDefinition* item = m_items.Get(pick.item);
        const ImVec2 min{grid.x + static_cast<float>(c % kColumns) * (kCardW + kGap), grid.y + static_cast<float>(c / kColumns) * (kCardH + kGap) - m_loadoutScrolled};
        const ImVec2 max{min.x + kCardW, min.y + kCardH};
        if (max.y < grid.y || min.y > gridEnd.y)
        {
            continue;
        }
        const bool over = overGrid && inside(min, max);
        if (over && m_loadoutShown != index)
        {
            m_loadoutShown = index;
            PlayUiTick("UI/hover", 0.25f, 1.0f);
        }
        const ItemKindLook kind = KindLookOf(pick.item);
        const ImVec2 lessMin{min.x + 8.0f * s, max.y - 31.0f * s};
        const ImVec2 lessMax{lessMin.x + 26.0f * s, lessMin.y + 22.0f * s};
        const ImVec2 moreMin{max.x - 34.0f * s, max.y - 31.0f * s};
        const ImVec2 moreMax{moreMin.x + 26.0f * s, moreMin.y + 22.0f * s};
        const bool canLess = pick.count > 0;
        const bool canMore = canAdd(pick, *item);
        if (over && (rightClicked || (clicked && inside(lessMin, lessMax))))
        {
            pick.count -= canLess ? 1 : 0;
            changed = changed || canLess;
        }
        else if (over && clicked)
        {
            pick.count += canMore ? 1 : 0;
            changed = changed || canMore;
            refused = refused || !canMore;
            m_loadoutGlow[static_cast<size_t>(index)] = canMore ? 1.6f : m_loadoutGlow[static_cast<size_t>(index)];
        }
        const bool taken = pick.count > 0;
        float& glow = m_loadoutGlow[static_cast<size_t>(index)];
        glow += ((over ? 1.0f : 0.0f) - glow) * (1.0f - std::exp(-14.0f * dt));
        const auto lit = [&](int a, int b) { return static_cast<int>(std::lround(glm::mix(static_cast<float>(a), static_cast<float>(b), std::clamp(glow, 0.0f, 1.6f)))); };
        // The card: lit while some of it is taken
        list->AddRectFilled(min, max, taken ? IM_COL32(lit(48, 62), lit(37, 48), lit(19, 24), 240) : IM_COL32(lit(23, 36), lit(27, 42), lit(34, 52), 240), 3.0f);
        list->AddRectFilled({min.x + 1.0f * s, min.y + 1.0f * s}, {min.x + 4.0f * s, max.y - 1.0f * s}, kind.colour, 2.0f);
        list->AddRect(min, max, taken ? IM_COL32(255, 176, 64, lit(170, 255)) : IM_COL32(lit(60, 130), lit(67, 140), lit(78, 156), 220), 3.0f, 0, taken ? 2.0f : 1.0f);
        const float icon = (70.0f + 5.0f * glow) * s;
        const ImVec2 plate{min.x + kCardW * 0.5f, min.y + 41.0f * s};
        list->AddRectFilledMultiColor({plate.x - 37.0f * s, plate.y - 34.0f * s}, {plate.x + 37.0f * s, plate.y + 34.0f * s}, IM_COL32(124, 132, 144, 120), IM_COL32(124, 132, 144, 120),
                                      IM_COL32(52, 58, 68, 120), IM_COL32(52, 58, 68, 120));
        DrawItemIconAt(list, pick.item, glm::vec2(min.x + (kCardW - icon) * 0.5f, min.y + 41.0f * s - icon * 0.5f), icon, 1.0f);
        if (KitWanted(pick.item))
        {
            list->AddTriangleFilled({max.x - 24.0f * s, min.y + 1.0f * s}, {max.x - 1.0f * s, min.y + 1.0f * s}, {max.x - 1.0f * s, min.y + 24.0f * s}, kGold);
        }
        middled(min.x, kCardW, min.y + 82.0f * s, base, taken || over ? kInk : IM_COL32(170, 176, 186, 255), item->name);
        // How many are taken, large, of how many there are
        {
            const std::string count = std::to_string(pick.count);
            const std::string of = unlimited ? std::string() : " / " + std::to_string(mostOf(*item));
            const float big = base * 1.35f;
            const float countWide = font->CalcTextSizeA(big, FLT_MAX, 0.0f, count.c_str()).x;
            const float ofWide = ImGui::CalcTextSize(of.c_str()).x;
            const float x = min.x + (kCardW - countWide - ofWide) * 0.5f;
            list->AddText(font, big, {x, max.y - 31.0f * s}, taken ? kGold : kMuted, count.c_str());
            list->AddText({x + countWide, max.y - 31.0f * s + big - base - 1.0f * s}, kMuted, of.c_str());
        }
        const auto button = [&](ImVec2 bmin, ImVec2 bmax, bool plus, bool enabled)
        {
            const bool on = enabled && overGrid && inside(bmin, bmax);
            list->AddRectFilled(bmin, bmax, !enabled ? IM_COL32(30, 34, 40, 200) : on ? IM_COL32(255, 176, 64, 230) : IM_COL32(48, 54, 64, 230), 3.0f);
            const ImU32 ink = !enabled ? IM_COL32(80, 86, 96, 255) : on ? IM_COL32(20, 14, 4, 255) : kInk;
            const ImVec2 mid{std::floor((bmin.x + bmax.x) * 0.5f), std::floor((bmin.y + bmax.y) * 0.5f)};
            list->AddRectFilled({mid.x - 5.0f * s, mid.y - 1.0f * s}, {mid.x + 5.0f * s, mid.y + 1.0f * s}, ink);
            if (plus)
            {
                list->AddRectFilled({mid.x - 1.0f * s, mid.y - 5.0f * s}, {mid.x + 1.0f * s, mid.y + 5.0f * s}, ink);
            }
        };
        button(lessMin, lessMax, false, pick.count > 0);
        button(moreMin, moreMax, true, canAdd(pick, *item));
    }
    list->PopClipRect();
    if (cards.empty())
    {
        middled(grid.x, gridWide, grid.y + gridHigh * 0.45f, base * 1.2f, kMuted, "EMPTY");
    }

    // Beside them, the one last pointed at
    const ImVec2 detail{gridEnd.x + kBar + kPad, grid.y};
    const ImVec2 detailEnd{end.x - kPad, gridEnd.y};
    list->AddRectFilled(detail, detailEnd, IM_COL32(14, 17, 22, 220), 3.0f);
    list->AddRect(detail, detailEnd, kLine, 3.0f);
    if (m_loadoutShown >= 0)
    {
        const LoadoutPick& shown = m_loadoutChoice[static_cast<size_t>(m_loadoutShown)];
        const ItemDefinition* item = m_items.Get(shown.item);
        const ItemKindLook kind = KindLookOf(shown.item);
        const float kPicture = 150.0f * s;
        const ImVec2 backEnd{detailEnd.x - 1.0f * s, detail.y + kPicture + 14.0f * s};
        list->AddRectFilledMultiColor({detail.x + 1.0f * s, detail.y + 1.0f * s}, backEnd, IM_COL32(104, 112, 124, 200), IM_COL32(104, 112, 124, 200),
                                      IM_COL32(40, 46, 55, 200), IM_COL32(40, 46, 55, 200));
        DrawItemIconAt(list, shown.item, glm::vec2(detail.x + (kDetailWide - kPicture) * 0.5f, detail.y + 7.0f * s), kPicture, 1.0f);
        list->AddRectFilled({detail.x + 1.0f * s, backEnd.y}, {detailEnd.x - 1.0f * s, backEnd.y + 2.0f * s}, kind.colour);
        float y = backEnd.y + 14.0f * s;
        const float nameFit = std::min(1.0f, (kDetailWide - 32.0f * s) / std::max(font->CalcTextSizeA(base * 1.45f, FLT_MAX, 0.0f, item->name.c_str()).x, 1.0f));
        list->AddText(font, base * 1.45f * nameFit, {detail.x + 16.0f * s, y}, kInk, item->name.c_str());
        y += base * 1.45f + 2.0f * s;
        list->AddText({detail.x + 16.0f * s, y}, kind.colour, kind.name);
        y += base + 10.0f * s;
        const float wrap = kDetailWide - 34.0f * s;
        if (!item->blurb.empty())
        {
            list->AddText(font, base, {detail.x + 16.0f * s, y}, IM_COL32(186, 192, 202, 255), item->blurb.c_str(), nullptr, wrap);
            y += font->CalcTextSizeA(base, FLT_MAX, wrap, item->blurb.c_str()).y + 12.0f * s;
        }
        const auto row = [&](const char* name, const std::string& value, ImU32 colour)
        {
            if (y + base + 4.0f * s > detailEnd.y)
            {
                return;
            }
            list->AddText({detail.x + 16.0f * s, y}, kMuted, name);
            list->AddText({detailEnd.x - 16.0f * s - ImGui::CalcTextSize(value.c_str()).x, y}, colour, value.c_str());
            list->AddLine({detail.x + 16.0f * s, y + base + 4.0f * s}, {detailEnd.x - 16.0f * s, y + base + 4.0f * s}, IM_COL32(60, 66, 76, 140));
            y += base + 9.0f * s;
        };
        if (KitWanted(shown.item))
        {
            row("FOR THIS MISSION", "YES", kGold);
        }
        if (!unlimited)
        {
            row(armoury ? "ABOARD" : "MOST YOU MAY TAKE", std::to_string(mostOf(*item)), kInk);
        }
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            row("LOADED", std::to_string(weapon->magazineSize) + " + " + std::to_string(weapon->reserveOnPickup), kInk);
            if (armoury)
            {
                const int rounds = std::max(stock[Armoury::AmmoKey(item->key)], 0);
                row("ROUNDS ABOARD", std::to_string(rounds), rounds > 0 ? kInk : IM_COL32(230, 100, 80, 255));
            }
            for (const WeaponFitting& fitting : m_weaponData.Fittings())
            {
                if (fitting.key == weapon->fitting)
                {
                    row("ATTACHMENT", Upper(fitting.name), kGold);
                }
            }
        }
        char weight[32];
        std::snprintf(weight, sizeof(weight), "%.1f KG", item->mass);
        row("WEIGHT", weight, kInk);
        if (item->maxStack > 1)
        {
            row("STACK SIZE", std::to_string(item->maxStack), kInk);
        }
    }

    // The belt as it would be, along the foot
    const float beltY = gridEnd.y + 40.0f * s;
    const int used = usedNow();
    {
        const float kBox = 58.0f * s;
        list->AddText({grid.x, beltY - 22.0f * s}, kMuted, "BELT");
        const std::string full = std::to_string(used + kept) + " / " + std::to_string(slots);
        list->AddText({grid.x + ImGui::CalcTextSize("BELT").x + 12.0f * s, beltY - 22.0f * s}, used + kept >= slots ? kGold : kInk, full.c_str());
        struct Held
        {
            ItemId item = kInvalidItem;
            int count = 0;
            int pick = -1; // among the choices
        };
        std::vector<Held> belt;
        for (int i = 0; i < slots; ++i)
        {
            const Inventory::Slot& slot = m_inventory.At(i);
            const ItemDefinition* own = m_items.Get(slot.item);
            if (!slot.IsEmpty() && own != nullptr && own->loadoutMax <= 0 && !unlimited)
            {
                belt.push_back({slot.item, slot.count, -1});
            }
        }
        for (int i = 0; i < static_cast<int>(m_loadoutChoice.size()); ++i)
        {
            const LoadoutPick& pick = m_loadoutChoice[static_cast<size_t>(i)];
            const ItemDefinition* own = m_items.Get(pick.item);
            for (int left = pick.count; own != nullptr && left > 0; left -= std::max(own->maxStack, 1))
            {
                belt.push_back({pick.item, std::min(left, std::max(own->maxStack, 1)), i});
            }
        }
        const float each = std::min(kBox + 8.0f * s, (end.x - kPad - grid.x) / static_cast<float>(std::max(slots, 1)));
        const float box = each - 8.0f * s;
        for (int i = 0; i < slots; ++i)
        {
            const ImVec2 min{grid.x + static_cast<float>(i) * each, beltY};
            const ImVec2 max{min.x + box, min.y + box};
            const Held held = i < static_cast<int>(belt.size()) ? belt[static_cast<size_t>(i)] : Held{};
            const bool mine = held.pick >= 0;
            const bool over = mine && inside(min, max);
            list->AddRectFilled(min, max, mine ? (over ? IM_COL32(70, 54, 26, 240) : IM_COL32(48, 37, 19, 240)) : IM_COL32(20, 24, 30, 240), 3.0f);
            list->AddRect(min, max, mine ? kGold : kLine, 3.0f, 0, mine ? 1.5f : 1.0f);
            if (held.item == kInvalidItem)
            {
                continue;
            }
            DrawItemIconAt(list, held.item, glm::vec2(min.x + 3.0f * s, min.y + 3.0f * s), box - 6.0f * s, mine ? 1.0f : 0.55f);
            if (held.count > 1)
            {
                const std::string count = std::to_string(held.count);
                list->AddText({max.x - 5.0f * s - ImGui::CalcTextSize(count.c_str()).x, max.y - base - 3.0f * s}, kInk, count.c_str());
            }
            if (over && (clicked || rightClicked))
            {
                m_loadoutChoice[static_cast<size_t>(held.pick)].count -= held.count;
                changed = true;
            }
        }
    }

    // The buttons
    const bool take = bigButton({end.x - kPad - 180.0f * s, buttonsY}, 180.0f, "TAKE KIT", true);
    const bool cancel = bigButton({end.x - kPad - 180.0f * s - 12.0f * s - 120.0f * s, buttonsY}, 120.0f, "CANCEL", false);
    const bool clear = bigButton({grid.x, buttonsY}, 120.0f, "CLEAR", false);
    const bool anyWanted = std::any_of(cards.begin(), cards.end(), [&](int index) { return KitWanted(m_loadoutChoice[static_cast<size_t>(index)].item); });
    const bool forMission = anyWanted && bigButton({grid.x + 132.0f * s, buttonsY}, 170.0f, "MISSION KIT", false);
    if (clear || forMission)
    {
        for (LoadoutPick& pick : m_loadoutChoice)
        {
            pick.count = 0;
        }
        for (LoadoutPick& pick : m_loadoutChoice)
        {
            const ItemDefinition* wanted = m_items.Get(pick.item);
            if (forMission && wanted != nullptr && KitWanted(pick.item) && canAdd(pick, *wanted))
            {
                pick.count = 1;
            }
        }
        changed = true;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    if (changed)
    {
        PlayNamed("UI/click", m_renderEye, 0.6f, 1.0f, false);
    }
    else if (refused || cancel)
    {
        PlayNamed("UI/back", m_renderEye, 0.5f, 1.0f, false);
    }
    if (take)
    {
        Loadout kit;
        for (const LoadoutPick& pick : m_loadoutChoice)
        {
            if (pick.count > 0)
            {
                kit.push_back(pick);
            }
        }
        DrawKit(kit);
    }
    if (take || cancel)
    {
        CloseLoadout();
    }
}

void PredationGame::DrawAttachments(ImDrawList* list, glm::vec2 min, glm::vec2 max, float s, const std::vector<ItemId>& guns)
{
    ImFont* font = ImGui::GetFont();
    const float base = ImGui::GetFontSize();
    const ImGuiIO& io = ImGui::GetIO();
    const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const auto inside = [&](ImVec2 from, ImVec2 to) { return io.MousePos.x >= from.x && io.MousePos.x < to.x && io.MousePos.y >= from.y && io.MousePos.y < to.y; };
    const auto fitted = [&](const std::string& text, float size, float wide) { return size * std::min(1.0f, wide / std::max(font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x, 1.0f)); };
    const float gap = 16.0f * s;

    if (std::find(guns.begin(), guns.end(), m_gunShown) == guns.end())
    {
        m_gunShown = guns.front();
    }

    // The guns aboard
    const float cardWide = 230.0f * s;
    const float cardHigh = 78.0f * s;
    float y = min.y;
    for (const ItemId id : guns)
    {
        const ItemDefinition* item = m_items.Get(id);
        const WeaponDefinition* weapon = WeaponOf(id);
        const ImVec2 from{min.x, y};
        const ImVec2 to{min.x + cardWide, y + cardHigh};
        const bool over = inside(from, to);
        const bool on = id == m_gunShown;
        if (over && clicked && !on)
        {
            m_gunShown = id;
            PlayUiTick("UI/click", 0.5f, 1.0f);
        }
        list->AddRectFilled(from, to, on ? IM_COL32(48, 37, 19, 240) : over ? IM_COL32(36, 42, 52, 240) : IM_COL32(23, 27, 34, 240), 3.0f);
        list->AddRect(from, to, on ? kGold : over ? IM_COL32(130, 140, 156, 220) : kLine, 3.0f, 0, on ? 2.0f : 1.0f);
        list->AddRectFilledMultiColor({from.x + 7.0f * s, from.y + 7.0f * s}, {from.x + 71.0f * s, to.y - 7.0f * s}, IM_COL32(124, 132, 144, 120), IM_COL32(124, 132, 144, 120),
                                      IM_COL32(52, 58, 68, 120), IM_COL32(52, 58, 68, 120));
        DrawItemIconAt(list, id, glm::vec2(from.x + 7.0f * s, from.y + 7.0f * s), 64.0f * s, 1.0f);
        std::string has = "NONE";
        for (const WeaponFitting& fitting : m_weaponData.Fittings())
        {
            has = fitting.key == weapon->fitting ? Upper(fitting.name) : has;
        }
        const float textX = from.x + 82.0f * s;
        list->AddText(font, fitted(item->name, base * 1.1f, to.x - textX - 8.0f * s), {textX, from.y + 20.0f * s}, kInk, item->name.c_str());
        list->AddText({textX, from.y + 42.0f * s}, weapon->fitting.empty() ? kMuted : kGold, has.c_str());
        y += cardHigh + 10.0f * s;
    }

    const ItemDefinition* item = m_items.Get(m_gunShown);
    const WeaponDefinition* weapon = WeaponOf(m_gunShown);
    const std::vector<ArmouryRules::GunThing>& things = m_armouryRules.GunThings();
    // What of the crew's goes on it
    std::vector<int> owned;
    int on = -1;
    for (int i = 0; i < static_cast<int>(things.size()); ++i)
    {
        const std::string& key = things[static_cast<size_t>(i)].key;
        if (key.ends_with(":" + weapon->key) && std::find(m_campaign.gunParts.begin(), m_campaign.gunParts.end(), key) != m_campaign.gunParts.end())
        {
            owned.push_back(i);
            on = key == weapon->fitting + ":" + weapon->key ? i : on;
        }
    }

    // What there is to put on it, along the foot; the one pointed at is shown on the gun
    const float detailWide = 264.0f * s;
    const ImVec2 stage{min.x + cardWide + gap, min.y};
    const ImVec2 stageEnd{max.x - detailWide - gap, max.y - 92.0f * s};
    int shown = on;
    float tileX = stage.x;
    const float tileY = stageEnd.y + 36.0f * s;
    list->AddText({stage.x, stageEnd.y + 14.0f * s}, kMuted, "ATTACHMENTS");
    for (int slot = -1; slot < static_cast<int>(owned.size()); ++slot)
    {
        const int thing = slot < 0 ? -1 : owned[static_cast<size_t>(slot)];
        const std::string name = thing < 0 ? std::string("NONE") : Upper(things[static_cast<size_t>(thing)].name);
        const float tileWide = std::max(ImGui::CalcTextSize(name.c_str()).x + 32.0f * s, 110.0f * s);
        const ImVec2 from{tileX, tileY};
        const ImVec2 to{tileX + tileWide, tileY + 46.0f * s};
        const bool over = inside(from, to);
        const bool picked = thing == on;
        list->AddRectFilled(from, to, picked ? kGold : over ? IM_COL32(60, 68, 80, 240) : IM_COL32(40, 46, 56, 240), 3.0f);
        list->AddRect(from, to, over ? kInk : kLine, 3.0f);
        list->AddText({from.x + (tileWide - ImGui::CalcTextSize(name.c_str()).x) * 0.5f, from.y + (46.0f * s - base) * 0.5f}, picked ? IM_COL32(20, 14, 4, 255) : kInk, name.c_str());
        shown = over ? thing : shown;
        if (over && clicked && !picked)
        {
            // Asked for again, what is on comes off
            AskCampaign(CampaignAction::FitGun, thing < 0 ? on : thing);
            PlayNamed(thing < 0 ? "Weapons/mag_out" : "Weapons/mag_in", m_renderEye, 0.5f, 1.0f, false);
        }
        tileX += tileWide + 10.0f * s;
    }

    // The gun itself, turning, or turned by hand
    list->AddRectFilled(stage, stageEnd, IM_COL32(9, 13, 16, 255), 3.0f);
    const std::string picture = shown < 0 ? item->key : things[static_cast<size_t>(shown)].key;
    if (m_gunPictured && m_gunPicture == picture)
    {
        // Wider than the frame it is drawn in, whose top and bottom are empty
        const float size = std::min(stageEnd.x - stage.x, (stageEnd.y - stage.y) * 1.3f);
        const ImVec2 middle{(stage.x + stageEnd.x) * 0.5f, (stage.y + stageEnd.y) * 0.5f};
        list->PushClipRect(stage, stageEnd, true);
        list->AddImage(static_cast<ImTextureID>(ImGuiLayer::TextureId(m_itemIcons.TurningTexture())), {middle.x - size * 0.5f, middle.y - size * 0.5f},
                       {middle.x + size * 0.5f, middle.y + size * 0.5f});
        list->PopClipRect();
    }
    m_gunPicture = picture;
    list->AddRect(stage, stageEnd, kLine, 3.0f);
    m_gunDragged = ImGui::IsMouseDown(ImGuiMouseButton_Left) && (m_gunDragged || (clicked && inside(stage, stageEnd)));
    m_gunTurn += m_gunDragged ? io.MouseDelta.x * 0.011f : std::min(io.DeltaTime, 0.05f) * 0.35f;

    // What it is, and what the attachment does to it
    const ImVec2 detail{max.x - detailWide, min.y};
    list->AddRectFilled(detail, {max.x, max.y}, IM_COL32(14, 17, 22, 220), 3.0f);
    list->AddRect(detail, {max.x, max.y}, kLine, 3.0f);
    const float left = detail.x + 16.0f * s;
    const float right = max.x - 16.0f * s;
    y = detail.y + 16.0f * s;
    list->AddText(font, fitted(item->name, base * 1.45f, right - left), {left, y}, kInk, item->name.c_str());
    y += base * 1.45f + 14.0f * s;
    const auto row = [&](const std::string& name, const std::string& value, ImU32 colour)
    {
        list->AddText({left, y}, kMuted, name.c_str());
        list->AddText({right - ImGui::CalcTextSize(value.c_str()).x, y}, colour, value.c_str());
        list->AddLine({left, y + base + 4.0f * s}, {right, y + base + 4.0f * s}, IM_COL32(60, 66, 76, 140));
        y += base + 9.0f * s;
    };
    row("ATTACHMENT", shown < 0 ? std::string("NONE") : Upper(things[static_cast<size_t>(shown)].name), shown < 0 ? kMuted : kGold);
    if (shown >= 0)
    {
        for (const ArmouryRules::GunThing::Effect& effect : things[static_cast<size_t>(shown)].effects)
        {
            const size_t last = effect.text.rfind(' ');
            row(Upper(effect.text.substr(0, last)), effect.text.substr(last + 1), effect.good ? IM_COL32(110, 214, 130, 255) : IM_COL32(230, 100, 80, 255));
        }
    }
}

void PredationGame::RenderAttachmentGun()
{
    m_gunPictured = m_loadoutOpen && m_loadoutGuns && !m_gunPicture.empty() &&
                    m_itemIcons.Turning(m_gunPicture, Renderer::kViewMapPhoto, m_gunTurn, m_app->GetSceneRenderer(), m_app->GetMeshes());
}

void PredationGame::RegisterLoadoutCommands()
{
    m_app->GetConsole().RegisterCommand("loadout", "Open the loadout locker's screen (aboard or on the test map, stood in front of it first): loadout",
                            [this](const std::vector<std::string>&)
                            {
                                // Its screen closes anywhere further off
                                const bool testing = KitFrom() == Loadouts::Source::Everything;
                                if (m_map == MapChoice::Ship || testing)
                                {
                                    const CinePose at = testing ? TestLoadoutPoses()[m_map == MapChoice::Lab ? 1 : 0] : m_ship.LoadoutLocker();
                                    m_player.Teleport(at.position + at.rotation * glm::vec3(0.0f, 0.0f, 1.4f) - glm::vec3(0.0f, 1.45f, 0.0f));
                                }
                                OpenLoadout();
                            });
    m_app->GetConsole().RegisterCommand(
        "loadout_draw", "Draw a kit as the locker would: loadout_draw <medkit:2,battery:2,...>",
        [this](const std::vector<std::string>& args)
        {
            DrawKit(Loadouts::FromText(m_items, args.size() >= 2 ? args[1] : std::string()));
        },
        "loadout_draw <kit>");
}

} // namespace pred
