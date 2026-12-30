// The loadout locker

#include "Game/World/ScreenHousing.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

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
        // One too long has its first word cut short
        const int room = have >= 0 ? 212 - canvas.TextWidth(("x" + std::to_string(have)).c_str(), 2) : 212;
        if (const size_t first = name.find(' '); canvas.TextWidth(name.c_str(), 2) > room && first != std::string::npos && first > 4)
        {
            name.replace(0, first, name.substr(0, 3) + ".");
        }
        while (!name.empty() && canvas.TextWidth(name.c_str(), 2) > room)
        {
            name.pop_back();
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

bool PredationGame::AtShuttleLocker(const glm::vec3& from) const
{
    bool shuttles = false;
    LockerBy(from, &shuttles);
    return shuttles;
}

glm::vec3 PredationGame::LockerBy(const glm::vec3& from, bool* shuttles) const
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
                if (shuttles != nullptr)
                {
                    *shuttles = true;
                }
            }
        }
    }
    return best;
}

void PredationGame::OpenLoadout()
{
    // What the weapon in hand has left, on the belt with the rest
    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        m_inventory.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve, m_weapon.side);
    }
    m_loadoutOpen = true;
    m_loadoutScroll = 0.0f;
    m_loadoutScrolled = 0.0f;
    m_loadoutShown = kInvalidItem;
    m_loadoutHeld = kInvalidItem;
    m_loadoutCards.clear();
    m_loadoutGuns = false;
    m_invPressed = -1;
    m_invDragging = false;
    m_inventoryOpen = false;
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
    PlaySound(m_sounds.locker.Pick(), LockerBy(m_player.State().position), 0.5f);
}

void PredationGame::CloseLoadout()
{
    if (!m_loadoutOpen)
    {
        return;
    }
    m_loadoutOpen = false;
    m_loadoutHeld = kInvalidItem;
    m_invPressed = -1;
    m_invDragging = false;
    m_wantMouseCaptured = !m_paused;
    UpdateMouseCapture();
}

bool PredationGame::LockerTakes(ItemId item) const
{
    const ItemDefinition* definition = m_items.Get(item);
    return definition != nullptr && (definition->loadoutMax > 0 || KitFrom() == Loadouts::Source::Everything);
}

int PredationGame::LockerHas(ItemId item)
{
    const ItemDefinition* definition = m_items.Get(item);
    if (definition == nullptr || !LockerTakes(item))
    {
        return 0;
    }
    if (AtShuttleLocker(m_player.State().position))
    {
        return Armoury::Stowed(m_campaign, definition->key);
    }
    switch (KitFrom())
    {
    case Loadouts::Source::Everything:
        return 63;
    case Loadouts::Source::Armoury:
        return std::max(Stock()[definition->key], 0);
    default:
        return std::max(definition->loadoutMax - m_inventory.CountOf(item), 0);
    }
}

Inventory::Slot PredationGame::IssueFromLocker(uint8_t player, ItemId item, int count)
{
    Inventory::Slot what;
    const ItemDefinition* definition = m_items.Get(item);
    if (definition == nullptr || !LockerTakes(item) || count <= 0)
    {
        return what;
    }
    const Loadouts::Source from = KitFrom();
    const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(definition->key));
    // A weapon at a time, each with its own rounds
    count = std::min(count, weapon != nullptr ? 1 : 63);
    if (AtShuttleLocker(player == LocalPlayerId() ? m_player.State().position : PlayerPosition(player)))
    {
        const CampaignState::Kept kept = Armoury::Unstow(m_campaign, definition->key, count);
        if (kept.count > 0)
        {
            what = {item, kept.count, kept.rounds, kept.reserve, kept.side};
            CampaignChanged();
            if (player != LocalPlayerId())
            {
                m_host.NoteCarried(player, static_cast<uint16_t>(item), kept.count);
            }
        }
        return what;
    }
    if (from == Loadouts::Source::Locker)
    {
        const int has = player == LocalPlayerId() ? m_inventory.CountOf(item) : m_host.CarriedCount(player, static_cast<uint16_t>(item));
        count = std::min(count, definition->loadoutMax - has);
    }
    else if (from == Loadouts::Source::Armoury)
    {
        count = std::min(count, Stock()[definition->key]);
    }
    if (count <= 0)
    {
        return what;
    }
    what.item = item;
    what.count = count;
    if (from == Loadouts::Source::Armoury)
    {
        Stock()[definition->key] -= count;
        if (weapon != nullptr)
        {
            const Armoury::Load load = Armoury::LoadWeapon(Stock(), definition->key, weapon->magazineSize, weapon->reserveOnPickup);
            what.rounds = load.rounds;
            what.reserve = load.reserve;
        }
        CampaignChanged();
    }
    if (player != LocalPlayerId())
    {
        m_host.NoteCarried(player, static_cast<uint16_t>(item), count);
    }
    return what;
}

int PredationGame::ReturnToLocker(uint8_t player, const Inventory::Slot& what)
{
    int went = what.count;
    const ItemDefinition* put = m_items.Get(what.item);
    if (put != nullptr && AtShuttleLocker(player == LocalPlayerId() ? m_player.State().position : PlayerPosition(player)))
    {
        went = Armoury::Stow(m_campaign, {put->key, what.count, what.rounds, what.reserve, what.side}, std::max(put->maxStack, 1));
        CampaignChanged();
    }
    else if (KitFrom() == Loadouts::Source::Armoury)
    {
        std::map<ItemId, int> rounds;
        if (const ItemDefinition* definition = m_items.Get(what.item))
        {
            if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(definition->key)))
            {
                rounds[what.item] = std::max(what.rounds < 0 ? weapon->magazineSize : what.rounds, 0) + std::max(what.reserve < 0 ? weapon->reserveOnPickup : what.reserve, 0);
            }
        }
        Armoury::HandBack(Stock(), m_items, {{what.item, what.count}}, rounds);
        CampaignChanged();
    }
    if (player != LocalPlayerId())
    {
        m_host.SetCarried(player, static_cast<uint16_t>(what.item), std::max(m_host.CarriedCount(player, static_cast<uint16_t>(what.item)) - went, 0));
    }
    return went;
}

bool PredationGame::TakeFromLocker(ItemId item, int count, int slot)
{
    if (LockerHas(item) <= 0 || !m_inventory.CanAdd(m_items, item, 1))
    {
        return false;
    }
    if (m_sessionMode == SessionMode::Client)
    {
        LockerMessage ask;
        ask.item = static_cast<uint16_t>(item);
        ask.count = static_cast<uint8_t>(std::clamp(count, 1, 63));
        m_client.SendLocker(ask);
        m_lockerSlots.push_back(slot);
        return true;
    }
    const Inventory::Slot what = IssueFromLocker(LocalPlayerId(), item, count);
    if (what.count > 0)
    {
        PutOnBelt(what, slot);
    }
    return what.count > 0;
}

void PredationGame::PutOnBelt(const Inventory::Slot& what, int slot)
{
    const ItemDefinition* definition = m_items.Get(what.item);
    const bool big = definition != nullptr && definition->twoHanded && m_inventory.TwoHandedSlot(m_items) != Inventory::kNoSlot;
    if (definition != nullptr && !big && what.count <= std::max(definition->maxStack, 1) && m_inventory.Put(slot, what))
    {
        return;
    }
    Inventory::Slot over = what;
    over.count -= m_inventory.Add(m_items, what.item, what.count, what.rounds, what.reserve, what.side);
    if (over.count <= 0)
    {
        return;
    }
    // The belt filled up meanwhile
    if (m_sessionMode != SessionMode::Client)
    {
        over.count -= ReturnToLocker(LocalPlayerId(), over);
        if (over.count > 0)
        {
            m_inventory.Add(m_items, over.item, over.count, over.rounds, over.reserve, over.side);
        }
        return;
    }
    LockerMessage ask;
    ask.item = static_cast<uint16_t>(over.item);
    ask.count = static_cast<uint8_t>(std::min(over.count, 63));
    ask.back = true;
    ask.rounds = LoadToWire(over.rounds);
    ask.reserve = LoadToWire(over.reserve);
    ask.side = SideToWire(over.side);
    m_client.SendLocker(ask);
}

bool PredationGame::PutInLocker(int slot, int count)
{
    if (slot < 0 || slot >= m_inventory.SlotCount() || m_inventory.At(slot).IsEmpty() || !LockerTakes(m_inventory.At(slot).item))
    {
        return false;
    }
    const bool shuttles = AtShuttleLocker(m_player.State().position);
    if (shuttles)
    {
        // Tried on a copy: only what there is room for leaves the belt
        const Inventory::Slot& held = m_inventory.At(slot);
        const ItemDefinition* definition = m_items.Get(held.item);
        CampaignState room;
        room.shuttleKit = m_campaign.shuttleKit;
        count = Armoury::Stow(room, {definition->key, std::min(count, held.count), held.rounds, held.reserve, held.side}, std::max(definition->maxStack, 1));
        if (count <= 0)
        {
            return false;
        }
    }
    if (slot == m_ammoSlot && m_weapon.HasWeapon())
    {
        m_inventory.SetSlotAmmo(slot, m_weapon.rounds, m_weapon.reserve, m_weapon.side);
        m_weapon = WeaponState{};
        m_ammoSlot = Inventory::kNoSlot;
    }
    Inventory::Slot what = m_inventory.At(slot);
    what.count = m_inventory.RemoveFromSlot(slot, std::min(count, what.count));
    if (m_inventory.At(slot).IsEmpty() && m_inventory.SelectedSlot() == slot)
    {
        m_inventory.SelectSlot(Inventory::kNoSlot);
    }
    if (m_sessionMode != SessionMode::Client)
    {
        ReturnToLocker(LocalPlayerId(), what);
        return true;
    }
    LockerMessage ask;
    ask.item = static_cast<uint16_t>(what.item);
    ask.count = static_cast<uint8_t>(std::min(what.count, 63));
    ask.back = true;
    ask.rounds = LoadToWire(what.rounds);
    ask.reserve = LoadToWire(what.reserve);
    ask.side = SideToWire(what.side);
    m_client.SendLocker(ask);
    return true;
}

void PredationGame::DrawKit(const Loadout& wanted)
{
    for (int i = 0; i < m_inventory.SlotCount(); ++i)
    {
        PutInLocker(i, m_inventory.At(i).count);
    }
    for (const LoadoutPick& pick : wanted)
    {
        const ItemDefinition* item = m_items.Get(pick.item);
        const int each = item != nullptr ? std::max(item->maxStack, 1) : 1;
        for (int left = pick.count; left > 0 && TakeFromLocker(pick.item, std::min(left, each)); left -= each)
        {
        }
    }
    PlaySound(m_sounds.locker.Pick(), LockerBy(m_player.State().position), 0.6f);
    PRED_LOG_INFO(Gameplay, "Drew a kit: {}", Loadouts::ToText(m_items, wanted));
}

void PredationGame::ServeLocker(uint8_t player, const LockerMessage& ask)
{
    // At the locker, or near enough allowing for the time it took to arrive
    const glm::vec3 at = PlayerPosition(player);
    const glm::vec3 locker = LockerBy(at);
    const bool there = glm::length(glm::vec2(at.x - locker.x, at.z - locker.z)) <= kLockerReach + 2.0f && std::abs(at.y - locker.y) <= 3.0f;
    Inventory::Slot what;
    what.item = static_cast<ItemId>(ask.item);
    if (ask.back)
    {
        what.count = ask.count;
        what.rounds = LoadFromWire(ask.rounds);
        what.reserve = LoadFromWire(ask.reserve);
        what.side = SideFromWire(ask.side);
        if (there && LockerTakes(what.item))
        {
            // Somebody else may have filled it first
            what.count -= ReturnToLocker(player, what);
            if (what.count <= 0)
            {
                return;
            }
        }
    }
    else if (there)
    {
        what = IssueFromLocker(player, what.item, ask.count);
    }
    if (!there)
    {
        PRED_LOG_WARN(Network, "Player {} used the locker from {:.1f} m away; ignored", player, glm::distance(at, locker));
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::LockerGave;
    event.item = static_cast<uint16_t>(what.item);
    event.other = static_cast<uint8_t>(what.count);
    event.rounds = LoadToWire(what.rounds);
    event.reserve = LoadToWire(what.reserve);
    event.side = SideToWire(what.side);
    event.flag = !ask.back;
    m_host.SendTo(player, event);
}

void PredationGame::StowLoose(std::map<std::string, int>& stock) const
{
    std::map<ItemId, int> carried;
    std::map<ItemId, int> rounds;
    for (const WorldObjects::Pickup& pickup : m_world.Pickups())
    {
        const ItemDefinition* item = pickup.alive ? m_items.Get(pickup.item) : nullptr;
        const Transform* where = item != nullptr && item->loadoutMax > 0 ? m_scene.GetTransform(pickup.entity) : nullptr;
        if (where == nullptr || !ShipMap::Aboard(where->position))
        {
            continue;
        }
        carried[pickup.item] += pickup.count;
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            rounds[pickup.item] += std::max(pickup.rounds < 0 ? weapon->magazineSize : pickup.rounds, 0) + std::max(pickup.reserve < 0 ? weapon->reserveOnPickup : pickup.reserve, 0);
        }
    }
    Armoury::HandBack(stock, m_items, carried, rounds);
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
    const bool shuttles = AtShuttleLocker(eye);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImGuiIO& io = ImGui::GetIO();
    const float dt = std::min(io.DeltaTime, 0.05f);
    // What there is, and what there was a moment ago, so nothing moves as the last of something goes
    std::vector<ItemId> cards;
    for (const ItemId id : Loadouts::Issued(m_items, from))
    {
        const int has = LockerHas(id);
        const auto [card, fresh] = m_loadoutCards.try_emplace(id);
        LoadoutCard& kept = card->second;
        if (fresh)
        {
            kept.had = has;
            if (has <= 0 && m_inventory.CountOf(id) <= 0)
            {
                m_loadoutCards.erase(card);
                continue;
            }
        }
        kept.changed = has != kept.had ? 1.0f : std::max(kept.changed - dt / 0.6f, 0.0f);
        kept.had = has;
        cards.push_back(id);
    }

    const float s = std::clamp(std::min(viewport->Size.y / 940.0f, viewport->Size.x / 1560.0f), 0.8f, 1.5f);
    constexpr int kColumns = 4;
    const float kCardW = 148.0f * s;
    const float kCardH = 140.0f * s;
    const float kGap = 10.0f * s;
    const float kPad = 22.0f * s;
    const float kBar = 16.0f * s; // the scroll bar's strip
    const float kDetailWide = 330.0f * s;
    const float kHead = 54.0f * s;
    const float kFoot = 214.0f * s;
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
    for (const ItemId id : cards)
    {
        const WeaponDefinition* weapon = armoury && !shuttles ? WeaponOf(id) : nullptr;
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
        const char* name = gunsTab ? "ATTACHMENTS" : shuttles ? "SHUTTLE LOCKER" : "LOADOUT";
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
    // The spaces in a shuttle's, and how many are full
    if (shuttles)
    {
        const int used = static_cast<int>(m_campaign.shuttleKit.size());
        const float each = 22.0f * s;
        const float left = end.x - kPad - each * static_cast<float>(CampaignState::kShuttleSpaces);
        for (int k = 0; k < CampaignState::kShuttleSpaces; ++k)
        {
            const ImVec2 corner{left + each * static_cast<float>(k), at.y + 19.0f * s};
            const ImVec2 opposite{corner.x + 17.0f * s, corner.y + 17.0f * s};
            list->AddRectFilled(corner, opposite, k < used ? kGold : IM_COL32(24, 28, 34, 255), 2.0f);
            list->AddRect(corner, opposite, k < used ? kGold : kLine, 2.0f);
        }
        const std::string text = std::to_string(used) + " / " + std::to_string(CampaignState::kShuttleSpaces) + " SPACES";
        list->AddText({left - 12.0f * s - ImGui::CalcTextSize(text.c_str()).x, at.y + (kHead - base) * 0.5f}, used >= CampaignState::kShuttleSpaces ? kGold : kInk, text.c_str());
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
    if (std::find(cards.begin(), cards.end(), m_loadoutShown) == cards.end())
    {
        m_loadoutShown = cards.empty() ? kInvalidItem : cards.front();
    }
    const auto beltSlotOf = [&](ItemId id)
    {
        int found = -1;
        for (int i = 0; i < slots; ++i)
        {
            found = !m_inventory.At(i).IsEmpty() && m_inventory.At(i).item == id ? i : found;
        }
        return found;
    };
    const auto canTake = [&](ItemId id) { return LockerHas(id) > 0 && m_inventory.CanAdd(m_items, id, 1); };
    const bool dragging = m_invDragging;
    list->PushClipRect({grid.x - 2.0f * s, grid.y - 2.0f * s}, {gridEnd.x + 2.0f * s, gridEnd.y + 2.0f * s}, true);
    const bool overGrid = inside(grid, gridEnd);
    for (int c = 0; c < static_cast<int>(cards.size()); ++c)
    {
        const ItemId id = cards[static_cast<size_t>(c)];
        LoadoutCard& card = m_loadoutCards[id];
        const ItemDefinition* item = m_items.Get(id);
        const int has = card.had;
        const int mine = m_inventory.CountOf(id);
        const ImVec2 min{grid.x + static_cast<float>(c % kColumns) * (kCardW + kGap), grid.y + static_cast<float>(c / kColumns) * (kCardH + kGap) - m_loadoutScrolled};
        const ImVec2 max{min.x + kCardW, min.y + kCardH};
        if (max.y < grid.y || min.y > gridEnd.y)
        {
            continue;
        }
        const bool over = overGrid && inside(min, max);
        if (over && !dragging && m_loadoutShown != id)
        {
            m_loadoutShown = id;
            PlayUiTick("UI/hover", 0.25f, 1.0f);
        }
        const ItemKindLook kind = KindLookOf(id);
        const ImVec2 lessMin{min.x + 8.0f * s, max.y - 31.0f * s};
        const ImVec2 lessMax{lessMin.x + 26.0f * s, lessMin.y + 22.0f * s};
        const ImVec2 moreMin{max.x - 34.0f * s, max.y - 31.0f * s};
        const ImVec2 moreMax{moreMin.x + 26.0f * s, moreMin.y + 22.0f * s};
        const bool canLess = mine > 0;
        const bool canMore = canTake(id);
        if (over && !dragging && (rightClicked || (clicked && inside(lessMin, lessMax))))
        {
            const bool put = canLess && PutInLocker(beltSlotOf(id), 1);
            changed = changed || put;
        }
        else if (over && !dragging && clicked)
        {
            m_loadoutHeld = canMore ? id : kInvalidItem;
            m_invPressAt = {mouse.x, mouse.y};
            refused = refused || !canMore;
        }
        const bool taken = mine > 0;
        float& glow = card.glow;
        glow += ((over || m_loadoutHeld == id ? 1.0f : 0.0f) - glow) * (1.0f - std::exp(-14.0f * dt));
        const auto lit = [&](int a, int b) { return static_cast<int>(std::lround(glm::mix(static_cast<float>(a), static_cast<float>(b), std::clamp(glow, 0.0f, 1.6f)))); };
        // The card: lit while some of it is taken
        list->AddRectFilled(min, max, taken ? IM_COL32(lit(48, 62), lit(37, 48), lit(19, 24), 240) : IM_COL32(lit(23, 36), lit(27, 42), lit(34, 52), 240), 3.0f);
        list->AddRectFilled({min.x + 1.0f * s, min.y + 1.0f * s}, {min.x + 4.0f * s, max.y - 1.0f * s}, kind.colour, 2.0f);
        list->AddRect(min, max, taken ? IM_COL32(255, 176, 64, lit(170, 255)) : IM_COL32(lit(60, 130), lit(67, 140), lit(78, 156), 220), 3.0f, 0, taken ? 2.0f : 1.0f);
        const float icon = (70.0f + 5.0f * glow) * s;
        const ImVec2 plate{min.x + kCardW * 0.5f, min.y + 41.0f * s};
        list->AddRectFilledMultiColor({plate.x - 37.0f * s, plate.y - 34.0f * s}, {plate.x + 37.0f * s, plate.y + 34.0f * s}, IM_COL32(124, 132, 144, 120), IM_COL32(124, 132, 144, 120),
                                      IM_COL32(52, 58, 68, 120), IM_COL32(52, 58, 68, 120));
        DrawItemIconAt(list, id, glm::vec2(min.x + (kCardW - icon) * 0.5f, min.y + 41.0f * s - icon * 0.5f), icon, has > 0 ? 1.0f : 0.35f);
        if (KitWanted(id))
        {
            list->AddTriangleFilled({max.x - 24.0f * s, min.y + 1.0f * s}, {max.x - 1.0f * s, min.y + 1.0f * s}, {max.x - 1.0f * s, min.y + 24.0f * s}, kGold);
        }
        middled(min.x, kCardW, min.y + 82.0f * s, base, taken || over ? kInk : IM_COL32(170, 176, 186, 255), item->name);
        // How many are on the belt, and how many the locker has left
        if (taken)
        {
            const std::string count = "x" + std::to_string(mine);
            const ImVec2 size = ImGui::CalcTextSize(count.c_str());
            list->AddRectFilled({min.x + 8.0f * s, min.y + 6.0f * s}, {min.x + 18.0f * s + size.x, min.y + 8.0f * s + size.y}, kGold, 2.0f);
            list->AddText({min.x + 13.0f * s, min.y + 7.0f * s}, IM_COL32(20, 14, 4, 255), count.c_str());
        }
        if (!unlimited)
        {
            const std::string count = std::to_string(has);
            const float big = base * 1.35f;
            const float countWide = font->CalcTextSizeA(big, FLT_MAX, 0.0f, count.c_str()).x;
            const float leftWide = ImGui::CalcTextSize(" LEFT").x;
            const float x = min.x + (kCardW - countWide - leftWide) * 0.5f;
            const ImU32 ink = has <= 0 ? IM_COL32(230, 100, 80, 255) : ImGui::ColorConvertFloat4ToU32({glm::mix(0.89f, 1.0f, card.changed), glm::mix(0.9f, 0.69f, card.changed), glm::mix(0.93f, 0.25f, card.changed), 1.0f});
            list->AddText(font, big, {x, max.y - 31.0f * s}, ink, count.c_str());
            list->AddText({x + countWide, max.y - 31.0f * s + big - base - 1.0f * s}, kMuted, " LEFT");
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
        button(lessMin, lessMax, false, canLess);
        button(moreMin, moreMax, true, canMore);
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
    if (const ItemDefinition* item = m_items.Get(m_loadoutShown); item != nullptr && m_loadoutShown != kInvalidItem)
    {
        const ItemKindLook kind = KindLookOf(m_loadoutShown);
        const float kPicture = 150.0f * s;
        const ImVec2 backEnd{detailEnd.x - 1.0f * s, detail.y + kPicture + 14.0f * s};
        list->AddRectFilledMultiColor({detail.x + 1.0f * s, detail.y + 1.0f * s}, backEnd, IM_COL32(104, 112, 124, 200), IM_COL32(104, 112, 124, 200),
                                      IM_COL32(40, 46, 55, 200), IM_COL32(40, 46, 55, 200));
        DrawItemIconAt(list, m_loadoutShown, glm::vec2(detail.x + (kDetailWide - kPicture) * 0.5f, detail.y + 7.0f * s), kPicture, 1.0f);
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
        if (KitWanted(m_loadoutShown))
        {
            row("FOR THIS MISSION", "YES", kGold);
        }
        if (!unlimited)
        {
            row(armoury ? "IN THE LOCKER" : "MOST YOU MAY TAKE", std::to_string(armoury ? LockerHas(m_loadoutShown) : item->loadoutMax), kInk);
        }
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            row("LOADED", std::to_string(weapon->magazineSize) + " + " + std::to_string(weapon->reserveOnPickup), kInk);
            if (armoury && !shuttles)
            {
                const int rounds = std::max(Stock()[Armoury::AmmoKey(item->key)], 0);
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

    // The belt itself, along the foot
    const float beltY = gridEnd.y + 44.0f * s;
    int target = -1; // the slot under the pointer
    {
        int used = 0;
        for (int i = 0; i < slots; ++i)
        {
            used += m_inventory.At(i).IsEmpty() ? 0 : 1;
        }
        list->AddText({grid.x, beltY - 24.0f * s}, kMuted, "BELT");
        const std::string full = std::to_string(used) + " / " + std::to_string(slots);
        list->AddText({grid.x + ImGui::CalcTextSize("BELT").x + 12.0f * s, beltY - 24.0f * s}, used >= slots ? kGold : kInk, full.c_str());
        const float each = std::min(96.0f * s, (end.x - kPad - grid.x) / static_cast<float>(std::max(slots, 1)));
        const float box = each - 8.0f * s;
        for (int i = 0; i < slots; ++i)
        {
            const Inventory::Slot held = m_inventory.At(i);
            const ImVec2 min{grid.x + static_cast<float>(i) * each, beltY};
            const ImVec2 max{min.x + box, min.y + box};
            const bool over = inside(min, max);
            target = over ? i : target;
            const bool filled = !held.IsEmpty();
            const bool goes = filled && LockerTakes(held.item);
            const bool lifted = dragging && i == m_invPressed;
            const bool wanted = dragging && over && i != m_invPressed;
            list->AddRectFilled(min, max, wanted ? IM_COL32(255, 176, 64, 60) : goes ? (over ? IM_COL32(70, 54, 26, 240) : IM_COL32(48, 37, 19, 240)) : IM_COL32(20, 24, 30, 240), 3.0f);
            list->AddRect(min, max, wanted || goes ? kGold : kLine, 3.0f, 0, wanted ? 2.0f : goes ? 1.5f : 1.0f);
            list->AddText({min.x + 5.0f * s, min.y + 3.0f * s}, IM_COL32(150, 156, 168, 200), std::to_string(i + 1).c_str());
            if (!filled)
            {
                continue;
            }
            if (over && !dragging)
            {
                m_loadoutShown = held.item;
            }
            if (!lifted)
            {
                DrawItemIconAt(list, held.item, glm::vec2(min.x + 8.0f * s, min.y + 8.0f * s), box - 16.0f * s, goes ? 1.0f : 0.6f);
                if (held.count > 1)
                {
                    const std::string count = "x" + std::to_string(held.count);
                    list->AddText({max.x - 5.0f * s - ImGui::CalcTextSize(count.c_str()).x, max.y - base - 3.0f * s}, kInk, count.c_str());
                }
            }
            if (over && clicked)
            {
                m_invPressed = i;
                m_invPressAt = {mouse.x, mouse.y};
            }
            if (over && rightClicked)
            {
                const bool put = PutInLocker(i, held.count);
                changed = changed || put;
                refused = refused || !put;
            }
        }
    }

    // Dragged off a card onto the belt, or off the belt back into the locker
    if ((m_invPressed >= 0 || m_loadoutHeld != kInvalidItem) && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        (std::abs(mouse.x - m_invPressAt.x) > 6.0f * s || std::abs(mouse.y - m_invPressAt.y) > 6.0f * s))
    {
        m_invDragging = true;
    }
    if (m_invDragging)
    {
        const ItemId lifted = m_loadoutHeld != kInvalidItem ? m_loadoutHeld : m_invPressed >= 0 && m_invPressed < slots ? m_inventory.At(m_invPressed).item : kInvalidItem;
        ImDrawList* front = ImGui::GetForegroundDrawList();
        const float size = 82.0f * s;
        const ImVec2 min{mouse.x - size * 0.5f, mouse.y - size * 0.5f};
        front->AddRectFilled(min, {min.x + size, min.y + size}, IM_COL32(30, 34, 42, 200), 3.0f);
        front->AddRect(min, {min.x + size, min.y + size}, kGold, 3.0f, 0, 1.5f);
        DrawItemIconAt(front, lifted, glm::vec2(min.x, min.y), size, 0.95f);
        if (m_invPressed >= 0 && overGrid && LockerTakes(lifted))
        {
            list->AddRect({grid.x - 4.0f * s, grid.y - 4.0f * s}, {gridEnd.x + 4.0f * s, gridEnd.y + 4.0f * s}, kGold, 3.0f, 0, 2.0f);
        }
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (m_loadoutHeld != kInvalidItem && (!m_invDragging || target >= 0))
        {
            const bool took = TakeFromLocker(m_loadoutHeld, 1, m_invDragging ? target : -1);
            changed = changed || took;
            refused = refused || !took;
        }
        else if (m_invPressed >= 0 && (!m_invDragging || overGrid))
        {
            // A click on it, or let go of over the locker's own
            const bool put = m_invPressed < slots && PutInLocker(m_invPressed, m_inventory.At(m_invPressed).count);
            changed = changed || put;
            refused = refused || !put;
        }
        else if (m_invPressed >= 0 && target >= 0 && target != m_invPressed)
        {
            MoveInventorySlot(m_invPressed, target);
            changed = true;
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        m_loadoutHeld = kInvalidItem;
        m_invPressed = -1;
        m_invDragging = false;
    }

    // The buttons
    const bool done = bigButton({end.x - kPad - 180.0f * s, buttonsY}, 180.0f, "DONE", true);
    if (bigButton({grid.x, buttonsY}, 170.0f, shuttles ? "PUT ALL IN" : "PUT ALL BACK", false))
    {
        for (int i = 0; i < slots; ++i)
        {
            const bool put = PutInLocker(i, m_inventory.At(i).count);
            changed = changed || put;
        }
    }
    const bool anyWanted = std::any_of(cards.begin(), cards.end(), [&](ItemId id) { return KitWanted(id); });
    if (anyWanted && bigButton({grid.x + 182.0f * s, buttonsY}, 170.0f, "MISSION KIT", false))
    {
        for (const ItemId id : cards)
        {
            if (KitWanted(id) && m_inventory.CountOf(id) <= 0)
            {
                const bool took = TakeFromLocker(id, 1);
                changed = changed || took;
                refused = refused || !took;
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    if (changed)
    {
        PlayNamed("UI/click", m_renderEye, 0.6f, 1.0f, false);
    }
    else if (refused)
    {
        PlayNamed("UI/back", m_renderEye, 0.5f, 1.0f, false);
    }
    if (done)
    {
        PlayNamed("UI/click", m_renderEye, 0.6f, 1.0f, false);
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
            PlayNamed("Weapons/" + weapon->key + (thing < 0 ? "_mag_out" : "_mag_in"), m_renderEye, 0.5f, 1.0f, false);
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
