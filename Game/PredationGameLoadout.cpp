// The loadout locker: the gear room's one place for kit. Everybody chooses what they take down on a screen of their own,
// and draws it, handing back whatever they had from the locker before.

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

const ImVec4 kAmberText{1.0f, 0.67f, 0.24f, 1.0f};

} // namespace

void PredationGame::BuildLoadoutLocker()
{
    // Its screen: what it is, in letters big enough to read across the room, and what it gives out.
    ScreenCanvas canvas(kWide, kHigh);
    canvas.Clear({8, 10, 12});
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 64.0f, {44, 26, 8});
    canvas.Text((kWide - canvas.TextWidth("LOADOUT", 6)) / 2, 11, "LOADOUT", kAmber, 6);
    canvas.Line(0.0f, 64.0f, static_cast<float>(kWide), 64.0f, kAmberDim, 2);
    const char* heading = "KIT ISSUE - ALL CREW";
    canvas.Text((kWide - canvas.TextWidth(heading, 2)) / 2, 78, heading, kSoft, 2);
    int row = 0;
    for (const ItemId id : Loadouts::Issued(m_items))
    {
        const ItemDefinition* item = m_items.Get(id);
        const int column = row % 2;
        const int line = row / 2;
        const int x = 24 + column * 248;
        const int y = 108 + line * 24;
        canvas.Fill(static_cast<float>(x), static_cast<float>(y + 4), static_cast<float>(x + 6), static_cast<float>(y + 10), kAmberDim);
        canvas.Text(x + 14, y, Upper(item->name).c_str(), kSoft, 2);
        ++row;
    }
    const char* footer = "CHOOSE YOUR KIT HERE";
    canvas.Fill(0.0f, static_cast<float>(kHigh - 40), static_cast<float>(kWide), static_cast<float>(kHigh), {30, 18, 6});
    canvas.Text((kWide - canvas.TextWidth(footer, 3)) / 2, kHigh - 31, footer, kAmber, 3);
    canvas.Box(1.0f, 1.0f, static_cast<float>(kWide - 2), static_cast<float>(kHigh - 2), kFaint);
    canvas.Lines();

    TextureLibrary& textures = m_app->GetTextures();
    m_loadoutTexture = textures.CreateDynamic(kWide, kHigh, "loadout_screen");
    textures.Update(m_loadoutTexture, canvas.image);

    const CinePose at = m_ship.LoadoutLocker();
    Transform transform;
    transform.position = at.position;
    transform.rotation = at.rotation;
    Material material = Material::Diffuse(glm::vec3(1.0f), 0.3f);
    material.baseColorTexture = m_loadoutTexture;
    material.emissive = glm::vec3(1.25f);
    material.emissiveTextured = true;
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
    PlaySound(m_sounds.locker.Pick(), m_ship.LoadoutLocker().position, 0.6f);
    PRED_LOG_INFO(Gameplay, "Drew a kit: {}", Loadouts::ToText(m_items, drawn));
    m_app->GetConsole().Print("Drew " + (drawn.empty() ? std::string("nothing") : Loadouts::ToText(m_items, drawn)));
}

void PredationGame::ServeLoadout(uint8_t player, const LoadoutMessage& message)
{
    // At the locker, or near enough allowing for the time it took to arrive.
    const glm::vec3 at = PlayerPosition(player);
    const glm::vec3 locker = m_ship.LoadoutLocker().position;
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
            event.index = static_cast<uint8_t>(i);
            event.player = kNobody;
            event.quiet = true;
            m_host.Broadcast(event);
        }
    }
}

void PredationGame::DrawLoadoutPanel()
{
    // Walked away from it, or something else has the picture: it closes.
    const glm::vec3 locker = m_ship.LoadoutLocker().position;
    if (m_screen != Screen::Playing || CinematicFilmed() || !m_player.State().alive ||
        glm::distance(m_player.State().position + glm::vec3(0.0f, 1.5f, 0.0f), locker) > kLockerReach)
    {
        CloseLoadout();
        return;
    }

    const int slots = m_inventory.SlotCount();
    const int kept = Loadouts::KeptSlots(m_items, m_inventory);
    const int room = slots - kept;
    const int used = Loadouts::SlotsFor(m_items, m_loadoutChoice);

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f}, ImGuiCond_Always,
                            {0.5f, 0.5f});
    ImGui::SetNextWindowSize({600.0f, 0.0f}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.94f);
    if (!ImGui::Begin("##Loadout", nullptr,
                      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_NoMove))
    {
        ImGui::End();
        return;
    }
    ImDrawList* list = ImGui::GetWindowDrawList();

    // The heading, and how full the bag will be: a box a slot, lit for each one the kit takes and grey for each taken by
    // something found.
    ImGui::SetWindowFontScale(1.6f);
    ImGui::TextColored(kAmberText, "LOADOUT");
    ImGui::SetWindowFontScale(1.0f);
    {
        constexpr float kBox = 16.0f;
        constexpr float kGap = 4.0f;
        const float width = static_cast<float>(slots) * (kBox + kGap) - kGap;
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        const float top = ImGui::GetWindowPos().y + ImGui::GetStyle().WindowPadding.y + 4.0f;
        const std::string label = std::to_string(used + kept) + " / " + std::to_string(slots) + " slots";
        const float labelWidth = ImGui::CalcTextSize(label.c_str()).x;
        list->AddText({right - width - labelWidth - 10.0f, top}, IM_COL32(200, 204, 212, 255), label.c_str());
        for (int i = 0; i < slots; ++i)
        {
            const float x = right - width + static_cast<float>(i) * (kBox + kGap);
            const ImU32 colour = i < kept ? IM_COL32(120, 124, 132, 255) : i < kept + used ? IM_COL32(255, 170, 60, 255) : IM_COL32(40, 42, 48, 255);
            list->AddRectFilled({x, top}, {x + kBox, top + kBox}, colour, 2.0f);
        }
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Choose what you take down. It replaces whatever you had from here; weapons come loaded.");
    // In a campaign, the ship's armoury: how many there are (what you carry of it counts -- it goes back in first), and its rounds.
    std::map<std::string, int> stock;
    if (m_campaignOpen)
    {
        stock = Stock();
        Armoury::HandBack(stock, m_items, m_weaponData, m_inventory);
        std::string rounds;
        for (const ItemId id : Loadouts::Issued(m_items))
        {
            const ItemDefinition* item = m_items.Get(id);
            if (item != nullptr && m_weaponData.Get(m_weaponData.ForItem(item->key)) != nullptr)
            {
                rounds += (rounds.empty() ? "" : ", ") + item->name + " " + std::to_string(std::max(stock[Armoury::AmmoKey(item->key)], 0));
            }
        }
        ImGui::TextDisabled("From the ship's armoury: what is used up or left down there is gone. Restocked at outposts.");
        if (!rounds.empty())
        {
            ImGui::TextDisabled("Rounds in the armoury: %s", rounds.c_str());
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::Separator();

    constexpr float kIcon = 52.0f;
    for (LoadoutPick& pick : m_loadoutChoice)
    {
        const ItemDefinition* item = m_items.Get(pick.item);
        if (item == nullptr)
        {
            continue;
        }
        ImGui::PushID(static_cast<int>(pick.item));
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        if (pick.count > 0)
        {
            list->AddRectFilled({rowStart.x - 4.0f, rowStart.y - 2.0f}, {rowStart.x + ImGui::GetContentRegionAvail().x + 4.0f, rowStart.y + kIcon + 2.0f},
                                IM_COL32(255, 170, 60, 22), 3.0f);
        }
        DrawItemIcon(pick.item, kIcon);
        ImGui::Dummy({kIcon, kIcon});
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::BeginGroup();
        ImGui::TextColored(pick.count > 0 ? ImVec4{0.94f, 0.95f, 0.97f, 1.0f} : ImVec4{0.6f, 0.62f, 0.66f, 1.0f}, "%s", item->name.c_str());
        if (KitWanted(pick.item))
        {
            ImGui::SameLine();
            ImGui::TextColored(kAmberText, "  FOR THIS MISSION");
        }
        std::string detail = item->blurb;
        if (const WeaponDefinition* weapon = m_weaponData.Get(m_weaponData.ForItem(item->key)))
        {
            detail += " " + std::to_string(weapon->magazineSize) + " in the magazine, " + std::to_string(weapon->reserveOnPickup) + " spare.";
        }
        if (m_campaignOpen)
        {
            const int there = std::max(stock[item->key], 0);
            detail += there == 0 ? " None in the armoury." : " " + std::to_string(there) + " in the armoury.";
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 360.0f);
        ImGui::TextDisabled("%s", detail.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();

        // Fewer, how many of the most there may be, more. More is only there while it fits: another of something already
        // taken may fit in its stack where a new thing would need a slot.
        const float controls = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - 118.0f;
        const float middle = rowStart.y + kIcon * 0.5f - ImGui::GetFrameHeight() * 0.5f;
        ImGui::SetCursorScreenPos({controls, middle});
        ImGui::BeginDisabled(pick.count <= 0);
        if (ImGui::Button("-", {26.0f, 0.0f}))
        {
            --pick.count;
        }
        ImGui::EndDisabled();
        // (The most there may be: in a campaign, what the armoury has -- taking more leaves less for the others, no rule per person
        // (FIX 756); anywhere else, the most one person may take.)
        const int most = m_campaignOpen ? std::max(stock[item->key], 0) : item->loadoutMax;
        const std::string count = std::to_string(pick.count) + " / " + std::to_string(most);
        ImGui::SetCursorScreenPos({controls + 59.0f - ImGui::CalcTextSize(count.c_str()).x * 0.5f, middle});
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(count.c_str());
        ImGui::SetCursorScreenPos({controls + 92.0f, middle});
        const bool needsSlot = pick.count % item->maxStack == 0;
        ImGui::BeginDisabled(pick.count >= most || (needsSlot && used >= room));
        if (ImGui::Button("+", {26.0f, 0.0f}))
        {
            ++pick.count;
        }
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos({rowStart.x, rowStart.y + kIcon + 8.0f});
        ImGui::Dummy({0.0f, 0.0f});
        ImGui::PopID();
    }

    // What was found and is not the locker's: it stays, and it is taking up room.
    if (kept > 0)
    {
        ImGui::Separator();
        std::string names;
        for (int i = 0; i < slots; ++i)
        {
            const ItemDefinition* item = m_items.Get(m_inventory.At(i).item);
            if (!m_inventory.At(i).IsEmpty() && item != nullptr && item->loadoutMax <= 0)
            {
                names += (names.empty() ? "" : ", ") + item->name;
            }
        }
        ImGui::TextDisabled("Kept (found, not from here): %s", names.c_str());
    }

    ImGui::Separator();
    if (ImGui::Button("Draw kit", {140.0f, 30.0f}))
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
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {90.0f, 30.0f}))
    {
        CloseLoadout();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("  Esc closes");
    ImGui::End();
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
