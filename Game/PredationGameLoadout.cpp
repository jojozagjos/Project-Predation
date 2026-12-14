// The loadout locker: the gear room's one place for kit. Everybody chooses what they take down on a screen of their own,
// and draws it, handing back whatever they had from the locker before.

#include "Game/World/ScreenHousing.h"
#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/ScreenCanvas.h"

#include <imgui.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <string>

namespace pred
{

namespace
{

// The locker's screen: its size on the locker's face and in pixels.
constexpr float kScreenW = 1.1f;
constexpr float kScreenH = 0.62f;
constexpr int kWide = 512;
constexpr int kHigh = 288;
// How far from its screen someone can be and still be using it.
constexpr float kLockerReach = 3.5f;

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
    // The locker's front (FIX 813, you: rework the front of the loadout): what the armoury holds, live -- each thing the locker issues
    // as a tile, its count in the armoury beside it and a bar of how much of its full stock is left; what the briefing asked for lit,
    // marked BRIEFED; along the foot how to use it. Redrawn whenever what it shows changes.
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
    const char* heading = m_campaignOpen ? "ARMOURY STOCK" : "KIT ISSUE";
    canvas.Text(kWide - canvas.TextWidth(heading, 2) - 18, 20, heading, kSoft, 2);
    canvas.Line(0.0f, 52.0f, static_cast<float>(kWide), 52.0f, kAmberDim, 2);
    const std::map<std::string, int> starting = m_armouryRules.Starting();
    int row = 0;
    for (const ItemId id : issued)
    {
        const ItemDefinition* item = m_items.Get(id);
        const int column = row % 2;
        const int line = row / 2;
        const float x = 14.0f + static_cast<float>(column) * 247.0f;
        const float y = 62.0f + static_cast<float>(line) * 34.0f;
        if (y + 30.0f > static_cast<float>(kHigh - 44))
        {
            break;
        }
        const bool briefed = KitWanted(id);
        const int have = counts.count(item->key) != 0 ? counts[item->key] : -1;
        // Its tile: lit for what the briefing asked for, dim for none left.
        const Rgb back = briefed ? Rgb{56, 34, 10} : Rgb{18, 22, 26};
        canvas.Fill(x, y, x + 237.0f, y + 30.0f, back);
        canvas.Box(x, y, x + 237.0f, y + 30.0f, briefed ? kAmber : kFaint);
        // Its kind's colour along its left edge.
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
            // How much of what it began with is left.
            const auto full = starting.find(item->key);
            const float share = full != starting.end() && full->second > 0 ? std::clamp(static_cast<float>(have) / static_cast<float>(full->second), 0.0f, 1.0f) : 1.0f;
            canvas.Fill(x + 150.0f, y + 23.0f, x + 230.0f, y + 26.0f, {30, 34, 40});
            canvas.Fill(x + 150.0f, y + 23.0f, x + 150.0f + 80.0f * share, y + 26.0f, share < 0.25f ? Rgb{200, 70, 40} : kAmberDim);
        }
        ++row;
    }
    const char* footer = "PRESS F TO CHOOSE YOUR KIT";
    canvas.Fill(0.0f, static_cast<float>(kHigh - 40), static_cast<float>(kWide), static_cast<float>(kHigh), {30, 18, 6});
    canvas.Text((kWide - canvas.TextWidth(footer, 3)) / 2, kHigh - 31, footer, kAmber, 3);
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

    const CinePose at = m_ship.LoadoutLocker();
    Transform transform;
    transform.position = at.position;
    transform.rotation = at.rotation;
    Material material = Material::Diffuse(glm::vec3(1.0f), 0.3f);
    material.baseColorTexture = m_loadoutTexture;
    material.emissive = glm::vec3(1.25f);
    material.emissiveTextured = true;
    MakeScreenGlass(material);
    AddScreenHousing(m_scene, m_app->GetMeshes(), transform, {kScreenW, kScreenH}, ScreenHousingStyle{0.04f, 0.06f, 0.012f, true});
    m_loadoutScreen = m_scene.CreateMeshEntity("loadout_screen", transform, m_app->GetMeshes().Upload(LockerQuad(), "loadout_screen"),
                                               material);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_loadoutScreen))
    {
        renderer->castsShadow = false;
    }

    Interactable interactable;
    interactable.entity = m_loadoutScreen;
    interactable.kind = InteractionKind::Loadout;
    interactable.verb = "Choose";
    interactable.name = "loadout";
    interactable.range = 2.6f;
    m_interactions.Register(interactable);
}

glm::vec3 PredationGame::LockerBy(const glm::vec3& from) const
{
    // The ship's, or a shuttle's own once it is fitted: whichever is nearest.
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
    // Everybody chooses every time -- what the briefing said to take already picked, one of each (Phase 8), so far as the armoury has it.
    m_loadoutChoice.clear();
    for (const ItemId id : Loadouts::Issued(m_items))
    {
        m_loadoutChoice.push_back({id, KitWanted(id) ? 1 : 0});
    }
    if (m_campaignOpen)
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
        // (In the locker's own order, as before.)
        const std::vector<ItemId> order = Loadouts::Issued(m_items);
        std::stable_sort(m_loadoutChoice.begin(), m_loadoutChoice.end(), [&](const LoadoutPick& a, const LoadoutPick& b)
                         { return std::find(order.begin(), order.end(), a.item) < std::find(order.begin(), order.end(), b.item); });
    }
    m_loadoutOpen = true;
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
    // Whatever is in the hands is put down first: it may be going back in the locker -- with what is left in its magazine.
    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        m_inventory.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve);
    }
    m_inventory.SelectSlot(Inventory::kNoSlot);
    m_weapon = WeaponState{};
    m_ammoSlot = Inventory::kNoSlot;
    // In a campaign, out of the ship's armoury (Phase 8): what is handed back goes into it first, and only what it then has is drawn;
    // weapons come loaded from its rounds. (Anywhere else -- the testing area, the creature lab -- the locker has everything.)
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
    if (m_campaignOpen)
    {
        stock = Stock();
        Armoury::HandBack(stock, m_items, m_weaponData, m_inventory);
        kit = Armoury::Within(m_items, stock, kit);
    }
    // (In a campaign no limit per person: the armoury's count and the belt are the limits -- PROGRESSION_PLAN Q2, FIX 756.)
    const Loadout drawn = Loadouts::Draw(m_items, m_inventory, kit, !m_campaignOpen);
    if (m_campaignOpen)
    {
        Armoury::Issue(stock, m_items, m_weaponData, m_inventory, drawn);
        // (A client's own count is the host's to keep: it is sent the campaign again.)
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
    // At the locker, or near enough allowing for the time it took to arrive.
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
    kit = Loadouts::Clamp(m_items, kit, m_inventory.SlotCount(), !m_campaignOpen);
    // In a campaign, out of the armoury (Phase 8): what they carried of it back in -- and the rounds they say were left in its
    // weapons, no more than those weapons hold -- then only what it has drawn, its weapons loaded from its rounds.
    if (m_campaignOpen)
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
    // Everything from the locker they had before went back into it: what they have of each is what they drew.
    for (const ItemId id : Loadouts::Issued(m_items))
    {
        const auto found = std::find_if(kit.begin(), kit.end(), [&](const LoadoutPick& pick) { return pick.item == id; });
        m_host.SetCarried(player, static_cast<uint16_t>(id), found != kit.end() ? found->count : 0);
    }
    PlaySound(m_sounds.locker.Pick(), locker, 0.6f);
}

void PredationGame::UpdateStowing(float dt)
{
    // Anything of the armoury's put down aboard goes back into it (PROGRESSION_PLAN Q2; FIX 756): at once by the locker, otherwise
    // once nobody has been near it for a little while -- so nothing is lost lying on the ship's floor, or counted twice. The host's
    // to do, as the count is; everybody sees it taken up.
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
        // (Only what is in the ship's own rooms: the testing area's things stay loaded under it, and are not the armoury's.)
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
        // Back in: the thing, and the rounds a weapon has in it (its own load when never fired).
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
    // Walked away from it, or something else has the picture: it closes.
    const glm::vec3 eye = m_player.State().position + glm::vec3(0.0f, 1.5f, 0.0f);
    if (m_screen != Screen::Playing || CinematicFilmed() || !m_player.State().alive ||
        glm::distance(eye, LockerBy(eye)) > kLockerReach)
    {
        CloseLoadout();
        return;
    }

    // Made over to match the inventory (you, 2026-11-29: rework the loadout screen; FIX 767): the world dimmed behind it; a framed panel,
    // its header and the belt's room; what the armoury issues as cards, each how many are being taken of how many there are, clicked for
    // one more (right-clicked for one fewer, or its own buttons); beside them, the one under the pointer in detail; along the foot the
    // belt as the kit will fill it, and taking it.
    const int slots = m_inventory.SlotCount();
    const int kept = Loadouts::KeptSlots(m_items, m_inventory);
    const int room = slots - kept;
    const int used = Loadouts::SlotsFor(m_items, m_loadoutChoice);
    // In a campaign, the ship's armoury: how many there are (what you carry of it counts -- it goes back in first), and its rounds.
    std::map<std::string, int> stock;
    if (m_campaignOpen)
    {
        stock = Stock();
        Armoury::HandBack(stock, m_items, m_weaponData, m_inventory);
    }
    const auto mostOf = [&](const ItemDefinition& item)
    {
        // (The most there may be: in a campaign, what the armoury has -- taking more leaves less for the others, no rule per person
        // (FIX 756); anywhere else, the most one person may take.)
        return m_campaignOpen ? std::max(stock[item.key], 0) : item.loadoutMax;
    };
    const auto canAdd = [&](const LoadoutPick& pick, const ItemDefinition& item)
    {
        // More only while it fits: another of something already taken may fit in its stack where a new thing would need a slot.
        const bool needsSlot = pick.count % std::max(item.maxStack, 1) == 0;
        return pick.count < mostOf(item) && !(needsSlot && used >= room);
    };

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    constexpr int kColumns = 3;
    constexpr float kCardW = 168.0f;
    constexpr float kCardH = 150.0f;
    constexpr float kGap = 12.0f;
    constexpr float kPad = 22.0f;
    constexpr float kDetailWide = 320.0f;
    const int cards = static_cast<int>(m_loadoutChoice.size());
    const int rows = std::max((cards + kColumns - 1) / kColumns, 1);
    const float gridWide = kColumns * kCardW + (kColumns - 1) * kGap;
    const float gridHigh = static_cast<float>(rows) * kCardH + static_cast<float>(rows - 1) * kGap;
    const float wide = kPad * 3.0f + gridWide + kDetailWide;
    const float high = std::min(80.0f + gridHigh + 150.0f, viewport->Size.y - 40.0f);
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
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImU32 kGold = IM_COL32(255, 176, 64, 255);
    const ImU32 kInk = IM_COL32(226, 230, 236, 255);
    const ImU32 kMuted = IM_COL32(128, 136, 148, 255);
    const ImU32 kLine = IM_COL32(70, 78, 90, 200);
    ImFont* font = ImGui::GetFont();
    const float base = ImGui::GetFontSize();

    // The panel: as the inventory's.
    list->AddRectFilledMultiColor(at, end, IM_COL32(18, 22, 28, 244), IM_COL32(18, 22, 28, 244), IM_COL32(10, 12, 16, 250), IM_COL32(10, 12, 16, 250));
    list->AddRect(at, end, kLine, 0.0f, 0, 1.0f);
    for (const ImVec2 corner : {at, ImVec2{end.x, at.y}, ImVec2{at.x, end.y}, end})
    {
        const float sx = corner.x == at.x ? 1.0f : -1.0f;
        const float sy = corner.y == at.y ? 1.0f : -1.0f;
        list->AddLine(corner, {corner.x + sx * 22.0f, corner.y}, kGold, 2.0f);
        list->AddLine(corner, {corner.x, corner.y + sy * 22.0f}, kGold, 2.0f);
    }
    list->AddRectFilled({at.x + 1.0f, at.y + 1.0f}, {end.x - 1.0f, at.y + 54.0f}, IM_COL32(30, 22, 10, 200));
    list->AddLine({at.x, at.y + 54.0f}, {end.x, at.y + 54.0f}, IM_COL32(255, 176, 64, 120), 1.0f);
    list->AddText(font, base * 1.7f, {at.x + kPad, at.y + 14.0f}, kGold, "LOADOUT");
    {
        const char* from = m_campaignOpen ? "THE SHIP'S ARMOURY" : "THE LOCKER";
        const ImVec2 size = font->CalcTextSizeA(base * 1.05f, FLT_MAX, 0.0f, from);
        list->AddText(font, base * 1.05f, {end.x - kPad - size.x, at.y + 20.0f}, kMuted, from);
    }

    // The cards.
    const ImVec2 grid{at.x + kPad, at.y + 80.0f};
    list->AddText({grid.x, grid.y - 20.0f}, kMuted, "CLICK to take one more    RIGHT CLICK one fewer");
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool rightClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    const auto inside = [&](ImVec2 min, ImVec2 max) { return mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y; };
    int hovered = -1;
    for (int c = 0; c < cards; ++c)
    {
        LoadoutPick& pick = m_loadoutChoice[static_cast<size_t>(c)];
        const ItemDefinition* item = m_items.Get(pick.item);
        if (item == nullptr)
        {
            continue;
        }
        const ImVec2 min{grid.x + static_cast<float>(c % kColumns) * (kCardW + kGap), grid.y + static_cast<float>(c / kColumns) * (kCardH + kGap)};
        const ImVec2 max{min.x + kCardW, min.y + kCardH};
        const bool over = inside(min, max);
        hovered = over ? c : hovered;
        const int most = mostOf(*item);
        const bool taken = pick.count > 0;
        const ItemKindLook kind = KindLookOf(pick.item);
        // Its buttons, along its foot: fewer, more.
        const ImVec2 lessMin{min.x + 8.0f, max.y - 30.0f};
        const ImVec2 lessMax{lessMin.x + 26.0f, lessMin.y + 22.0f};
        const ImVec2 moreMin{max.x - 34.0f, max.y - 30.0f};
        const ImVec2 moreMax{moreMin.x + 26.0f, moreMin.y + 22.0f};
        const bool canLess = pick.count > 0;
        const bool canMore = canAdd(pick, *item);
        if (clicked && inside(lessMin, lessMax))
        {
            pick.count -= canLess ? 1 : 0;
        }
        else if ((clicked && over && canMore) || (rightClicked && over && canLess))
        {
            pick.count += clicked ? 1 : -1;
        }
        // The card: lit while taken, brighter under the pointer; its kind's colour along its foot.
        list->AddRectFilled(min, max, taken ? IM_COL32(52, 40, 20, 235) : over ? IM_COL32(36, 42, 52, 235) : IM_COL32(24, 28, 35, 235), 3.0f);
        list->AddRect(min, max, taken ? IM_COL32(255, 176, 64, 200) : over ? IM_COL32(120, 130, 146, 220) : kLine, 3.0f, 0, taken ? 2.0f : 1.0f);
        list->AddRectFilled({min.x + 1.0f, max.y - 4.0f}, {max.x - 1.0f, max.y - 1.0f}, kind.colour);
        // (On a lit backing, as in the inventory: a dark rifle on a dark card was lost.)
        const ImVec2 iconMin{min.x + (kCardW - 72.0f) * 0.5f, min.y + 8.0f};
        list->AddRectFilledMultiColor(iconMin, {iconMin.x + 72.0f, iconMin.y + 64.0f}, IM_COL32(120, 128, 140, 110), IM_COL32(120, 128, 140, 110),
                                      IM_COL32(50, 56, 66, 110), IM_COL32(50, 56, 66, 110));
        DrawItemIconAt(list, pick.item, glm::vec2(iconMin.x + 4.0f, iconMin.y), 64.0f, most > 0 ? 1.0f : 0.35f);
        if (KitWanted(pick.item))
        {
            const char* tag = "FOR THIS MISSION";
            const ImVec2 size = ImGui::CalcTextSize(tag);
            list->AddRectFilled({max.x - size.x - 10.0f, min.y + 4.0f}, {max.x - 4.0f, min.y + 6.0f + size.y}, kGold, 2.0f);
            list->AddText({max.x - size.x - 7.0f, min.y + 5.0f}, IM_COL32(20, 14, 4, 255), tag);
        }
        const std::string name = item->name;
        list->AddText({min.x + (kCardW - ImGui::CalcTextSize(name.c_str()).x) * 0.5f, min.y + 80.0f}, taken ? kInk : IM_COL32(170, 176, 186, 255), name.c_str());
        // How many: taken of there are.
        const std::string count = std::to_string(pick.count) + " / " + std::to_string(most);
        const ImVec2 countSize = font->CalcTextSizeA(base * 1.25f, FLT_MAX, 0.0f, count.c_str());
        list->AddText(font, base * 1.25f, {min.x + (kCardW - countSize.x) * 0.5f, max.y - 28.0f}, most == 0 ? IM_COL32(200, 90, 72, 255) : taken ? kGold : kMuted,
                      count.c_str());
        const auto button = [&](ImVec2 bmin, ImVec2 bmax, const char* label, bool enabled)
        {
            const bool on = enabled && inside(bmin, bmax);
            list->AddRectFilled(bmin, bmax, !enabled ? IM_COL32(30, 34, 40, 200) : on ? IM_COL32(255, 176, 64, 230) : IM_COL32(48, 54, 64, 230), 3.0f);
            const ImVec2 size = ImGui::CalcTextSize(label);
            list->AddText({bmin.x + (bmax.x - bmin.x - size.x) * 0.5f, bmin.y + (bmax.y - bmin.y - size.y) * 0.5f},
                          !enabled ? IM_COL32(80, 86, 96, 255) : on ? IM_COL32(20, 14, 4, 255) : kInk, label);
        };
        button(lessMin, lessMax, "-", canLess);
        button(moreMin, moreMax, "+", canMore);
    }

    // Beside them: the one under the pointer, in detail.
    const ImVec2 detail{grid.x + gridWide + kPad, grid.y};
    const ImVec2 detailEnd{end.x - kPad, grid.y + gridHigh};
    list->AddRectFilled(detail, detailEnd, IM_COL32(14, 17, 22, 220), 3.0f);
    list->AddRect(detail, detailEnd, kLine, 3.0f);
    const LoadoutPick* shown = hovered >= 0 ? &m_loadoutChoice[static_cast<size_t>(hovered)] : nullptr;
    const ItemDefinition* item = shown != nullptr ? m_items.Get(shown->item) : nullptr;
    if (item == nullptr)
    {
        float y = detail.y + 16.0f;
        // What the armoury has of rounds, and what is kept (found, not from here) and taking up room.
        if (m_campaignOpen)
        {
            list->AddText({detail.x + 16.0f, y}, kMuted, "ROUNDS IN THE ARMOURY");
            y += base + 6.0f;
            for (const ItemId id : Loadouts::Issued(m_items))
            {
                const ItemDefinition* weaponItem = m_items.Get(id);
                if (weaponItem != nullptr && m_weaponData.Get(m_weaponData.ForItem(weaponItem->key)) != nullptr)
                {
                    const std::string value = std::to_string(std::max(stock[Armoury::AmmoKey(weaponItem->key)], 0));
                    list->AddText({detail.x + 16.0f, y}, kInk, weaponItem->name.c_str());
                    list->AddText({detailEnd.x - 16.0f - ImGui::CalcTextSize(value.c_str()).x, y}, kInk, value.c_str());
                    y += base + 6.0f;
                }
            }
        }
    }
    else
    {
        const ItemKindLook kind = KindLookOf(shown->item);
        const float icon = 120.0f;
        const ImVec2 iconMin{detail.x + (kDetailWide - icon) * 0.5f, detail.y + 12.0f};
        list->AddRectFilledMultiColor(iconMin, {iconMin.x + icon, iconMin.y + icon}, IM_COL32(120, 128, 140, 120), IM_COL32(120, 128, 140, 120),
                                      IM_COL32(50, 56, 66, 120), IM_COL32(50, 56, 66, 120));
        DrawItemIconAt(list, shown->item, glm::vec2(iconMin.x, iconMin.y), icon, 1.0f);
        float y = iconMin.y + icon + 10.0f;
        list->AddText(font, base * 1.35f, {detail.x + 16.0f, y}, kInk, item->name.c_str());
        y += base * 1.35f + 4.0f;
        list->AddRectFilled({detail.x + 16.0f, y + 3.0f}, {detail.x + 22.0f, y + 13.0f}, kind.colour);
        list->AddText({detail.x + 28.0f, y}, kind.colour, kind.name);
        y += base + 10.0f;
        const float wrap = kDetailWide - 34.0f;
        if (!item->blurb.empty())
        {
            list->AddText(font, base, {detail.x + 16.0f, y}, IM_COL32(186, 192, 202, 255), item->blurb.c_str(), nullptr, wrap);
            y += font->CalcTextSizeA(base, FLT_MAX, wrap, item->blurb.c_str()).y + 10.0f;
        }
        const auto row = [&](const char* name, const std::string& value, ImU32 colour)
        {
            list->AddText({detail.x + 16.0f, y}, kMuted, name);
            list->AddText({detailEnd.x - 16.0f - ImGui::CalcTextSize(value.c_str()).x, y}, colour, value.c_str());
            list->AddLine({detail.x + 16.0f, y + base + 4.0f}, {detailEnd.x - 16.0f, y + base + 4.0f}, IM_COL32(60, 66, 76, 140));
            y += base + 9.0f;
        };
        if (m_campaignOpen)
        {
            const int there = std::max(stock[item->key], 0);
            row("IN THE ARMOURY", std::to_string(there), there > 0 ? kInk : IM_COL32(230, 100, 80, 255));
        }
        else
        {
            row("MOST YOU MAY TAKE", std::to_string(item->loadoutMax), kInk);
        }
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            row("COMES LOADED", std::to_string(weapon->magazineSize) + " + " + std::to_string(weapon->reserveOnPickup) + " spare", kInk);
            if (m_campaignOpen)
            {
                row("ROUNDS IN THE ARMOURY", std::to_string(std::max(stock[Armoury::AmmoKey(item->key)], 0)), kInk);
            }
        }
        char weight[32];
        std::snprintf(weight, sizeof(weight), "%.1f kg", item->mass);
        row("WEIGHT", weight, kInk);
        if (item->maxStack > 1)
        {
            row("TO A SLOT", std::to_string(item->maxStack), kInk);
        }
        if (KitWanted(shown->item))
        {
            row("THE BRIEFING", "Asked for it", kGold);
        }
    }

    // Along the foot: the belt as the kit will fill it -- what is kept (found here, not the locker's) grey, the kit amber, room dark.
    const float beltY = grid.y + gridHigh + 28.0f;
    list->AddText({grid.x, beltY - 18.0f}, kMuted, ("BELT   " + std::to_string(used + kept) + " / " + std::to_string(slots) + " SLOTS").c_str());
    {
        constexpr float kBox = 30.0f;
        for (int i = 0; i < slots; ++i)
        {
            const ImVec2 min{grid.x + static_cast<float>(i) * (kBox + 6.0f), beltY};
            const ImU32 colour = i < kept ? IM_COL32(110, 116, 126, 255) : i < kept + used ? kGold : IM_COL32(34, 38, 46, 255);
            list->AddRectFilled(min, {min.x + kBox, min.y + kBox}, colour, 3.0f);
            list->AddRect(min, {min.x + kBox, min.y + kBox}, kLine, 3.0f);
        }
        if (kept > 0)
        {
            std::string names;
            for (int i = 0; i < slots; ++i)
            {
                const ItemDefinition* keptItem = m_items.Get(m_inventory.At(i).item);
                if (!m_inventory.At(i).IsEmpty() && keptItem != nullptr && keptItem->loadoutMax <= 0)
                {
                    names += (names.empty() ? "" : ", ") + keptItem->name;
                }
            }
            list->AddText({grid.x + static_cast<float>(slots) * (kBox + 6.0f) + 10.0f, beltY + 8.0f}, kMuted, ("Kept: " + names).c_str());
        }
    }

    // And the buttons: take it, empty it, the briefing's kit, or not now.
    const auto bigButton = [&](ImVec2 min, float width, const char* label, bool primary) -> bool
    {
        const ImVec2 max{min.x + width, min.y + 34.0f};
        const bool on = inside(min, max);
        list->AddRectFilled(min, max, primary ? (on ? IM_COL32(255, 196, 96, 255) : kGold) : (on ? IM_COL32(60, 68, 80, 240) : IM_COL32(40, 46, 56, 240)), 3.0f);
        if (!primary)
        {
            list->AddRect(min, max, kLine, 3.0f);
        }
        const ImVec2 size = font->CalcTextSizeA(base * 1.1f, FLT_MAX, 0.0f, label);
        list->AddText(font, base * 1.1f, {min.x + (width - size.x) * 0.5f, min.y + (34.0f - size.y) * 0.5f}, primary ? IM_COL32(20, 14, 4, 255) : kInk, label);
        return on && clicked;
    };
    const float buttonsY = end.y - 52.0f;
    if (bigButton({end.x - kPad - 170.0f, buttonsY}, 170.0f, "TAKE KIT", true))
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
        CloseLoadout();
    }
    if (bigButton({end.x - kPad - 170.0f - 12.0f - 110.0f, buttonsY}, 110.0f, "CANCEL", false))
    {
        CloseLoadout();
    }
    if (bigButton({grid.x, buttonsY}, 110.0f, "CLEAR", false))
    {
        for (LoadoutPick& pick : m_loadoutChoice)
        {
            pick.count = 0;
        }
    }
    if (bigButton({grid.x + 122.0f, buttonsY}, 170.0f, "BRIEFING'S KIT", false))
    {
        // One of each thing the briefing asked for, as far as there is room and the armoury has it.
        for (LoadoutPick& pick : m_loadoutChoice)
        {
            pick.count = 0;
        }
        for (LoadoutPick& pick : m_loadoutChoice)
        {
            const ItemDefinition* wanted = m_items.Get(pick.item);
            if (wanted != nullptr && KitWanted(pick.item) && mostOf(*wanted) > 0 && Loadouts::SlotsFor(m_items, m_loadoutChoice) < room)
            {
                pick.count = 1;
            }
        }
    }
    list->AddText({grid.x + 304.0f, buttonsY + 10.0f}, kMuted, "Esc closes");
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void PredationGame::RegisterLoadoutCommands()
{
    m_app->GetConsole().RegisterCommand("loadout", "Open the loadout locker's screen (aboard, stood in front of it first): loadout",
                            [this](const std::vector<std::string>&)
                            {
                                // (Its screen closes anywhere further off: stood at it, aboard.)
                                if (m_map == MapChoice::Ship)
                                {
                                    const CinePose at = m_ship.LoadoutLocker();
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
