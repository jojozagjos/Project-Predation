// The suit locker
#include "Game/PredationGame.h"

#include "Engine/Render/TextureLibrary.h"
#include "Game/Campaign/ShipTerminal.h"
#include "Game/Player/Suit.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <numeric>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

namespace pred
{
namespace
{
// Where the suit stands in the locker
constexpr glm::vec3 kHung{0.0f, 0.13f, 0.36f};
constexpr glm::vec3 kDrawn{0.0f, 0.13f, 0.62f};
// The eye, as far back from the suit as the room allows
constexpr float kEyeBack = 2.35f;
constexpr float kEyeHigh = 1.12f;
constexpr float kShownHigh = 2.3f;
// How far off somebody can be and still be using it
constexpr float kReach = 3.2f;
// What is looked at while a part is being chosen: how high up, how much of it, and turned which way
struct PartLook
{
    float high;
    float shown;
    float turn;
};
constexpr int kVisorPart = SuitChoice::kParts; // after the rest, in the list
constexpr PartLook kPartLooks[SuitChoice::kParts + 1] = {{1.74f, 0.95f, 0.45f}, {1.36f, 1.2f, 0.3f}, {1.36f, 1.25f, 2.75f}, {1.02f, 1.1f, 0.5f}, {0.4f, 1.0f, 0.5f}, {1.76f, 0.8f, 0.2f}};
constexpr PartLook kWhole{kEyeHigh, kShownHigh, 0.0f};
} // namespace

void PredationGame::BuildSuitLocker()
{
    // What is aimed at to use it
    const CinePose at = m_ship.SuitLocker();
    const Entity entity = m_scene.Create("suit_locker");
    if (Transform* transform = m_scene.GetTransform(entity))
    {
        transform->position = at.Apply({0.0f, 1.35f, 0.5f});
        transform->rotation = at.rotation;
    }
    Interactable interactable;
    interactable.entity = entity;
    interactable.kind = InteractionKind::SuitLocker;
    interactable.verb = "Open";
    interactable.name = "suit locker";
    interactable.range = 2.4f;
    interactable.own = m_ship.SuitLockerBodies();
    m_interactions.Register(interactable);
}

void PredationGame::OpenSuitLocker()
{
    m_suitDraft = MySuit();
    m_suitLockerOpen = true;
    m_suitHeld = SuitHeld::Nothing;
    m_suitTurn = 0.0f;
    m_suitTurning = false;
    m_suitPart = -1;
    m_suitPointing = false;
    m_suitLookHigh = kWhole.high;
    m_suitLookShown = kWhole.shown;
    m_suitTried = m_suitDraft.Look();
    m_inventoryOpen = false;
    CloseLoadout();
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
    PlaySound(m_sounds.locker.Pick(), m_ship.SuitLocker().position + glm::vec3(0.0f, 1.2f, 0.0f), 0.5f);
}

void PredationGame::CloseSuitLocker()
{
    if (!m_suitLockerOpen)
    {
        return;
    }
    m_suitLockerOpen = false;
    m_wantMouseCaptured = !m_paused;
    UpdateMouseCapture();
}

void PredationGame::UpdateSuitLocker(float dt)
{
    // Walked off from it, dead, or something else has the picture
    const CinePose locker = m_ship.SuitLocker();
    const glm::vec3 me = m_player.State().position;
    const float off = glm::length(glm::vec2(me.x - locker.position.x, me.z - locker.position.z));
    if (m_suitLockerOpen && (m_screen != Screen::Playing || CinematicFilmed() || !m_player.State().alive || off > kReach ||
                             std::abs(me.y - locker.position.y) > 2.0f || m_cameraMode == CameraMode::Fly))
    {
        CloseSuitLocker();
    }
    m_suitLockerBlend = std::clamp(m_suitLockerBlend + (m_suitLockerOpen ? dt / 0.7f : -dt / 0.45f), 0.0f, 1.0f);
    // The suit there
    const bool here = m_screen == Screen::Playing && (m_workClothes || m_suitLockerBlend > 0.0f) && glm::distance(m_renderEye, locker.position) < 25.0f;
    if (!here)
    {
        m_lockerSuit.SetVisible(m_scene, false);
        return;
    }
    m_lockerSuit.SetVisible(m_scene, true);
    if (m_lockerSuit.GetPose().Size() == 0)
    {
        m_lockerSuit.SetTextureLibrary(m_app->GetTextures());
        m_lockerSuit.Tuning().hideHead = false;
        m_lockerSuit.Build(m_scene, m_app->GetMeshes(), m_player.Config());
        m_lockerSuit.SetVisible(m_scene, true);
    }
    // Brought up to the part being chosen, and turned to it until it is dragged
    const PartLook& look = m_suitLockerOpen && m_suitPart >= 0 ? kPartLooks[m_suitPart] : kWhole;
    const float closer = 1.0f - std::exp(-7.0f * dt);
    m_suitLookHigh += (look.high - m_suitLookHigh) * closer;
    m_suitLookShown += (look.shown - m_suitLookShown) * closer;
    if (!m_suitLockerOpen || m_suitTurning)
    {
        const float left = std::remainder(look.turn - m_suitTurn, 6.2831853f);
        m_suitTurn += left * closer;
        m_suitTurning = m_suitTurning && std::abs(left) > 0.005f;
    }
    const float drawn = glm::smoothstep(0.0f, 1.0f, m_suitLockerBlend);
    PlayerState state;
    state.position = locker.Apply(glm::mix(kHung, kDrawn, drawn));
    state.grounded = true;
    const glm::vec3 out = locker.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    state.yaw = std::atan2(out.x, -out.z);
    PlayerView view;
    view.renderPosition = state.position;
    view.eyePosition = state.position + glm::vec3(0.0f, view.eyeHeight, 0.0f);
    view.yaw = state.yaw;
    // What is pointed at is tried on it
    const SuitChoice choice = !m_suitLockerOpen ? MySuit() : m_suitPointing ? m_suitPointed : m_suitDraft;
    m_lockerSuit.SetSuitPrint(m_scene, PlayerName(), LocalPlayerId() + 1);
    // A colour being picked is shown as it is dragged
    SuitLook worn = choice.Look();
    if (m_suitLockerOpen && (m_suitHeld == SuitHeld::Wheel || m_suitHeld == SuitHeld::Bright))
    {
        worn.trying = true;
        if (m_time - m_suitTriedAt < 0.08)
        {
            worn = m_suitTried;
        }
        else if (worn.Key() != m_suitTried.Key())
        {
            m_suitTriedAt = m_time;
        }
    }
    m_suitTried = worn;
    m_lockerSuit.SetSuitLook(m_scene, worn);
    std::map<std::string, int> tiers = SuitTiersOf(LocalPlayerId());
    choice.AddTo(tiers);
    m_lockerSuit.SetSuitTiers(tiers);
    m_lockerSuit.SetSuited(true);
    m_lockerSuit.SetLampLit(m_scene, false);
    m_lockerSuit.SetOnStand(m_suitTurn);
    m_lockerSuit.Update(m_scene, state, view, m_player.Config(), m_app->GetPhysics(), dt);
}

void PredationGame::SuitLockerCamera(glm::mat4& view, glm::vec3& eye)
{
    if (m_suitLockerBlend <= 0.0f)
    {
        return;
    }
    const CinePose locker = m_ship.SuitLocker();
    const glm::vec3 out = locker.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 at = locker.Apply({0.0f, m_suitLookHigh, kDrawn.z});
    // Back as far as nothing stands between it and the suit, across the width it sees as well as straight out
    float back = kEyeBack;
    const glm::vec3 side = locker.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
    for (const glm::vec2 offset : {glm::vec2(0.0f), glm::vec2(-0.45f, 0.0f), glm::vec2(0.45f, 0.0f), glm::vec2(0.0f, 0.55f), glm::vec2(-0.4f, -0.5f), glm::vec2(0.4f, -0.5f)})
    {
        const glm::vec3 from = at + out * 0.5f + side * offset.x + glm::vec3(0.0f, offset.y, 0.0f);
        // Not the locker's own sides it may start in
        if (const RayHit wall = m_app->GetPhysics().RayCast(from, out, kEyeBack); wall && wall.distance > 0.05f)
        {
            back = std::min(back, std::clamp(wall.distance + 0.5f - 0.18f, 0.9f, kEyeBack));
        }
    }
    // Nor into a locker across the room
    for (const WorldObjects::HidingSpot& spot : m_world.HidingSpots())
    {
        const glm::vec3 from = spot.insidePosition - at;
        const float along = glm::dot(from, out);
        const glm::vec3 aside = from - out * along;
        if (along > 0.0f && glm::length(glm::vec2(aside.x, aside.z)) < 1.0f)
        {
            back = std::min(back, std::max(along - 0.75f, 0.9f));
        }
    }
    const glm::vec3 to = at + out * back;
    const float blend = glm::smoothstep(0.0f, 1.0f, m_suitLockerBlend);
    const glm::mat4 world = glm::inverse(view);
    const glm::quat from = glm::normalize(glm::quat_cast(glm::mat3(world)));
    const glm::quat turn = glm::slerp(from, glm::quatLookAtRH(-out, glm::vec3(0.0f, 1.0f, 0.0f)), blend);
    eye = glm::mix(glm::vec3(world[3]), to, blend);
    view = glm::inverse(glm::translate(glm::mat4(1.0f), eye) * glm::mat4_cast(turn));
    m_suitLockerFov = glm::degrees(2.0f * std::atan(m_suitLookShown * 0.5f / back * m_renderAspect));
}

bool PredationGame::SuitLockerLamps(PunctualLight& key, PunctualLight& rim) const
{
    if (m_suitLockerBlend <= 0.0f)
    {
        return false;
    }
    const CinePose locker = m_ship.SuitLocker();
    const glm::vec3 chest = locker.Apply({0.0f, 1.1f, kDrawn.z});
    key.position = locker.Apply({-0.75f, 2.1f, 1.75f});
    key.direction = glm::normalize(chest - key.position);
    key.color = glm::vec3(1.0f, 0.95f, 0.88f);
    key.intensity = 2.6f * m_suitLockerBlend;
    key.range = 5.0f;
    key.innerAngle = 24.0f;
    key.outerAngle = 46.0f;
    key.sourceRadius = 0.25f;
    rim.position = locker.Apply({0.85f, 0.9f, 1.5f});
    rim.direction = glm::normalize(chest - rim.position);
    rim.color = glm::vec3(0.7f, 0.82f, 1.0f);
    rim.intensity = 1.2f * m_suitLockerBlend;
    rim.range = 4.0f;
    rim.innerAngle = 30.0f;
    rim.outerAngle = 60.0f;
    rim.sourceRadius = 0.25f;
    return true;
}

void PredationGame::DrawSuitLockerPanel()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    ImGui::SetNextWindowPos(origin, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool begun = ImGui::Begin("##SuitLocker", nullptr,
                                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    if (!begun)
    {
        ImGui::End();
        return;
    }
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImU32 kGold = IM_COL32(255, 176, 64, 255);
    const ImU32 kInk = IM_COL32(226, 230, 236, 255);
    const ImU32 kMuted = IM_COL32(128, 136, 148, 255);
    const ImU32 kLine = IM_COL32(70, 78, 90, 200);
    ImFont* font = ImGui::GetFont();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const auto inside = [&](ImVec2 min, ImVec2 max) { return mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y; };
    bool changed = false;

    // The two panels, either side of the suit
    const float s = std::clamp(std::min(size.y / 760.0f, size.x / 1340.0f), 0.85f, 2.0f);
    ImGui::SetWindowFontScale(s);
    const float base = ImGui::GetFontSize();
    const float wide = std::clamp(size.x * 0.27f, 340.0f * s, 410.0f * s);
    const float high = std::min(660.0f * s, size.y - 40.0f * s);
    const float top = origin.y + (size.y - high) * 0.5f;
    const float inward = std::max((size.x - 1500.0f * s) * 0.5f, 28.0f * s);
    const ImVec2 left{origin.x + inward, top};
    const ImVec2 right{origin.x + size.x - inward - wide, top};
    const float kPad = 20.0f * s;
    const auto panel = [&](ImVec2 at, float high, const char* title)
    {
        const ImVec2 end{at.x + wide, at.y + high};
        list->AddRectFilledMultiColor(at, end, IM_COL32(18, 22, 28, 232), IM_COL32(18, 22, 28, 232), IM_COL32(10, 12, 16, 240), IM_COL32(10, 12, 16, 240));
        list->AddRect(at, end, kLine);
        for (const ImVec2 corner : {at, ImVec2{end.x, at.y}, ImVec2{at.x, end.y}, end})
        {
            const float sx = corner.x == at.x ? 1.0f : -1.0f;
            const float sy = corner.y == at.y ? 1.0f : -1.0f;
            list->AddLine(corner, {corner.x + sx * 22.0f * s, corner.y}, kGold, 2.0f);
            list->AddLine(corner, {corner.x, corner.y + sy * 22.0f * s}, kGold, 2.0f);
        }
        list->AddRectFilled({at.x + 1.0f * s, at.y + 1.0f * s}, {end.x - 1.0f * s, at.y + 48.0f * s}, IM_COL32(30, 22, 10, 200));
        list->AddLine({at.x, at.y + 48.0f * s}, {end.x, at.y + 48.0f * s}, IM_COL32(255, 176, 64, 120));
        list->AddText(font, base * 1.5f, {at.x + kPad, at.y + 12.0f * s}, kGold, title);
    };
    const SuitChoice issued;
    const auto owned = [&](bool asIssued, const std::string& thing)
    { return asIssued || !m_campaignOpen || std::find(m_campaign.suitParts.begin(), m_campaign.suitParts.end(), thing) != m_campaign.suitParts.end(); };
    // A row of choices, the chosen one lit
    const auto choices = [&](ImVec2 at, float width, const std::vector<int>& among, int chosen, const auto& name) -> int
    {
        const float each = (width - 6.0f * s * static_cast<float>(among.size() - 1)) / static_cast<float>(among.size());
        for (size_t n = 0; n < among.size(); ++n)
        {
            const int i = among[n];
            const ImVec2 min{at.x + static_cast<float>(n) * (each + 6.0f * s), at.y};
            const ImVec2 max{min.x + each, min.y + 30.0f * s};
            const bool over = inside(min, max);
            const bool on = i == chosen;
            list->AddRectFilled(min, max, on ? IM_COL32(70, 50, 20, 240) : over ? IM_COL32(48, 54, 64, 240) : IM_COL32(28, 33, 40, 240), 3.0f);
            list->AddRect(min, max, on ? kGold : kLine, 3.0f, 0, on ? 1.5f : 1.0f);
            const char* label = name(i);
            ImVec2 textSize = ImGui::CalcTextSize(label);
            const float fit = std::min(1.0f, (each - 6.0f * s) / std::max(textSize.x, 1.0f));
            textSize = {textSize.x * fit, textSize.y * fit};
            list->AddText(font, base * fit, {min.x + (each - textSize.x) * 0.5f, min.y + (30.0f * s - textSize.y) * 0.5f}, on ? kGold : kInk, label);
            if (over && clicked && !on)
            {
                chosen = i;
                changed = true;
            }
        }
        return chosen;
    };

    // What a choice does, on a line
    const auto does = [&](ImVec2 at, float width, const SuitFit& fit)
    {
        const std::vector<SuitEffect> effects = EffectsOf(fit);
        if (effects.empty())
        {
            list->AddText(at, kMuted, "As issued");
            return;
        }
        const float kGap = 12.0f * s;
        float total = -kGap;
        for (const SuitEffect& effect : effects)
        {
            total += ImGui::CalcTextSize(effect.Text().c_str()).x + kGap;
        }
        const float fit1 = std::min(1.0f, width / std::max(total, 1.0f));
        float x = at.x;
        for (const SuitEffect& effect : effects)
        {
            const std::string text = effect.Text();
            list->AddText(font, base * fit1, {x, at.y}, effect.Good() ? IM_COL32(150, 205, 140, 255) : IM_COL32(226, 112, 92, 255), text.c_str());
            x += (ImGui::CalcTextSize(text.c_str()).x + kGap) * fit1;
        }
    };

    struct Fitted
    {
        const char* key;
        const char* name;
        int tier = 0;
    };
    std::vector<Fitted> fitted;
    for (const Fitted& each : {Fitted{"lamp", "Suit lamp"}, Fitted{"plating", "Plating"}, Fitted{"insulation", "Insulation"}, Fitted{"seals", "Seals"}})
    {
        if (const int tier = m_campaignOpen ? m_campaign.Upgrade(each.key) : 0; tier > 0)
        {
            fitted.push_back({each.key, each.name, tier});
        }
    }
    const float across = wide - kPad * 2.0f;
    const ImU32 kGood = IM_COL32(150, 205, 140, 255);
    const ImU32 kBad = IM_COL32(226, 112, 92, 255);
    const float lineHigh = base + 3.0f * s;
    const auto kindIn = [&](SuitChoice& choice, int part) -> int& { return part == kVisorPart ? choice.visor : choice.parts[static_cast<size_t>(part)]; };
    const auto kindName = [](int part, int kind) { return part == kVisorPart ? SuitChoice::VisorName(kind) : SuitChoice::KindName(part, kind); };
    const auto fitOf = [](int part, int kind) { return part == kVisorPart ? SuitChoice::VisorFit(kind) : SuitChoice::PartFit(part, kind); };
    const auto has = [&](int part, int kind)
    {
        return part == kVisorPart ? owned(kind == issued.visor, SuitChoice::VisorThing(kind))
                                  : owned(kind == issued.parts[static_cast<size_t>(part)], SuitChoice::PartThing(part, kind));
    };
    // Everything the suit does, the outposts' fittings with it
    const auto tierOf = [&](const char* key) { return m_campaignOpen ? m_campaign.Upgrade(key) : 0; };
    const SuitRatings rated = SuitRatings::For(tierOf("insulation"), tierOf("seals"), tierOf("plating"));
    SuitFit total = m_suitDraft.Fit();
    total[SuitFit::Cold] *= rated.cold;
    total[SuitFit::Heat] *= rated.heat;
    total[SuitFit::Tears] *= rated.tears;
    total[SuitFit::Radiation] *= rated.dose;
    total[SuitFit::Hits] *= rated.hits;
    const std::vector<SuitEffect> whole = EffectsOf(total);
    std::vector<std::string> extras;
    if (rated.sealing > 1.01f)
    {
        extras.push_back("Tears seal +" + std::to_string(static_cast<int>(std::lround((rated.sealing - 1.0f) * 100.0f))) + "%");
    }
    if (rated.burns < 0.99f)
    {
        extras.push_back("Burns -" + std::to_string(static_cast<int>(std::lround((1.0f - rated.burns) * 100.0f))) + "%");
    }
    if (rated.bottle)
    {
        extras.push_back("Spare air bottle");
    }
    if (rated.saves)
    {
        extras.push_back("Survives one killing hit");
    }
    const int wholeRows = (static_cast<int>(whole.size() + extras.size()) + 1) / 2;
    const float kChipHigh = 28.0f * s;
    const float kPartHigh = kChipHigh + base + 16.0f * s;
    const float wholeHigh = 22.0f * s + base + lineHigh * static_cast<float>(std::max(wholeRows, 1));
    const float fittedHigh = fitted.empty() ? 0.0f : 14.0f * s + (base * 2.0f + 10.0f * s) * static_cast<float>(fitted.size()) + base + 8.0f * s;
    const float leftHigh = 58.0f * s + kPartHigh * static_cast<float>(kVisorPart + 1) + wholeHigh + fittedHigh + 12.0f * s;
    panel(left, leftHigh, "SUIT");
    // Back to the suit as it was issued, parts and colours
    {
        const ImVec2 max{left.x + wide - kPad, left.y + 38.0f * s};
        const ImVec2 min{max.x - 96.0f * s, left.y + 11.0f * s};
        const bool over = inside(min, max);
        const bool already = m_suitDraft == SuitChoice{};
        list->AddRectFilled(min, max, over && !already ? IM_COL32(48, 54, 64, 240) : IM_COL32(28, 33, 40, 240), 3.0f);
        list->AddRect(min, max, over && !already ? kGold : kLine, 3.0f);
        const ImVec2 label = ImGui::CalcTextSize("Default");
        list->AddText({(min.x + max.x - label.x) * 0.5f, (min.y + max.y - label.y) * 0.5f}, already ? IM_COL32(90, 96, 106, 255) : kInk, "Default");
        if (over && clicked && !already)
        {
            m_suitDraft = SuitChoice{};
            m_suitTurning = true;
            changed = true;
            PlayNamed("Player/suit_up", m_renderEye, 0.35f, 1.25f, false);
        }
    }
    m_suitPointing = false;
    float y = left.y + 58.0f * s;
    const float nameWide = 74.0f * s;
    for (int part = 0; part <= kVisorPart; ++part)
    {
        int& kind = kindIn(m_suitDraft, part);
        const int kinds = part == kVisorPart ? SuitChoice::kVisors : SuitChoice::kKinds;
        list->AddText({left.x + kPad, y + (kChipHigh - base) * 0.5f}, part == m_suitPart ? kGold : kMuted, part == kVisorPart ? "Visor" : SuitChoice::PartName(part));
        // Only the kinds the crew has
        std::vector<int> mineKinds;
        for (int i = 0; i < kinds; ++i)
        {
            if (has(part, i))
            {
                mineKinds.push_back(i);
            }
        }
        const float x0 = left.x + kPad + nameWide;
        const auto shown = static_cast<float>(std::max<size_t>(mineKinds.size(), 3));
        const float each = (left.x + wide - kPad - x0 - 5.0f * s * (shown - 1.0f)) / shown;
        int shownKind = kind;
        for (size_t n = 0; n < mineKinds.size(); ++n)
        {
            const int i = mineKinds[n];
            const ImVec2 min{x0 + static_cast<float>(n) * (each + 5.0f * s), y};
            const ImVec2 max{min.x + each, y + kChipHigh};
            const bool on = i == kind;
            const bool mine = has(part, i);
            const bool over = inside(min, max);
            list->AddRectFilled(min, max, on ? IM_COL32(70, 50, 20, 240) : over ? IM_COL32(48, 54, 64, 240) : mine ? IM_COL32(28, 33, 40, 240) : IM_COL32(16, 19, 24, 240), 3.0f);
            list->AddRect(min, max, on ? kGold : over ? IM_COL32(150, 160, 176, 230) : kLine, 3.0f, 0, on ? 1.5f : 1.0f);
            const char* label = kindName(part, i);
            ImVec2 textSize = ImGui::CalcTextSize(label);
            const float fit = std::min(1.0f, (each - 8.0f * s) / std::max(textSize.x, 1.0f));
            textSize = {textSize.x * fit, textSize.y * fit};
            list->AddText(font, base * fit, {min.x + (each - textSize.x) * 0.5f, min.y + (kChipHigh - textSize.y) * 0.5f}, on ? kGold : mine ? kInk : IM_COL32(90, 96, 106, 255), label);
            if (!over)
            {
                continue;
            }
            shownKind = i;
            if (!on)
            {
                m_suitPointed = m_suitDraft;
                kindIn(m_suitPointed, part) = i;
                m_suitPointing = true;
            }
            if (clicked && mine && !on)
            {
                kind = i;
                m_suitPart = part;
                m_suitTurning = true;
                m_suitPointing = false;
                PlayNamed("Player/suit_up", m_renderEye, 0.35f, 1.25f, false);
            }
        }
        // What the one pointed at, or worn, does
        does({x0, y + kChipHigh + 5.0f * s}, left.x + wide - kPad - x0, fitOf(part, shownKind));
        y += kPartHigh;
    }
    // All of it together
    y += 2.0f * s;
    list->AddLine({left.x + kPad, y}, {left.x + wide - kPad, y}, kLine);
    y += 10.0f * s;
    list->AddText({left.x + kPad, y}, kMuted, "Altogether");
    y += base + 6.0f * s;
    if (whole.empty() && extras.empty())
    {
        list->AddText({left.x + kPad, y}, kMuted, "As issued");
    }
    else
    {
        std::vector<std::pair<std::string, ImU32>> lines;
        for (const SuitEffect& effect : whole)
        {
            lines.emplace_back(effect.Text(), effect.Good() ? kGood : kBad);
        }
        for (const std::string& extra : extras)
        {
            lines.emplace_back(extra, kGood);
        }
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const bool second = static_cast<int>(i) >= wholeRows;
            const ImVec2 at{left.x + kPad + (second ? across * 0.52f : 0.0f), y + lineHigh * static_cast<float>(second ? static_cast<int>(i) - wholeRows : static_cast<int>(i))};
            const ImVec2 mid{at.x + 4.0f * s, at.y + base * 0.5f};
            list->AddCircleFilled(mid, 2.5f * s, lines[i].second);
            ImVec2 textSize = ImGui::CalcTextSize(lines[i].first.c_str());
            const float fit = std::min(1.0f, (across * 0.48f - 14.0f * s) / std::max(textSize.x, 1.0f));
            list->AddText(font, base * fit, {at.x + 14.0f * s, at.y}, lines[i].second, lines[i].first.c_str());
        }
    }
    y += lineHigh * static_cast<float>(std::max(wholeRows, 1));
    // What has been fitted to every suit of the crew's, at outposts, and what that does
    if (fittedHigh > 0.0f)
    {
        y += 4.0f * s;
        list->AddLine({left.x + kPad, y}, {left.x + wide - kPad, y}, kLine);
        y += 10.0f * s;
        list->AddText({left.x + kPad, y}, kMuted, "Fitted at outposts");
        y += base + 8.0f * s;
        for (const Fitted& each : fitted)
        {
            list->AddText({left.x + kPad, y}, kInk, each.name);
            for (int pip = 0; pip < each.tier; ++pip)
            {
                const ImVec2 min{left.x + wide - kPad - 10.0f * s - static_cast<float>(pip) * 14.0f * s, y + base * 0.5f - 4.0f * s};
                list->AddRectFilled(min, {min.x + 10.0f * s, min.y + 8.0f * s}, kGold, 1.0f);
            }
            const std::string what = ShipTerminal::Does(each.key, each.tier);
            ImVec2 textSize = ImGui::CalcTextSize(what.c_str());
            const float fit = std::min(0.9f, across / std::max(textSize.x, 1.0f));
            list->AddText(font, base * fit, {left.x + kPad, y + base + 2.0f * s}, kGood, what.c_str());
            y += base * 2.0f + 10.0f * s;
        }
    }

    // Its colours and its pattern
    const float radius = std::clamp((high - 452.0f * s) * 0.5f, 62.0f * s, 104.0f * s);
    const float rightHigh = 243.0f * s + radius * 2.0f + base * 2.0f + 64.0f * s;
    panel(right, rightHigh, "COLOURS");
    y = right.y + 64.0f * s;
    const auto ink = [](const glm::vec3& shown, int alpha = 255)
    {
        const glm::vec3 c = glm::clamp(shown, 0.0f, 1.0f) * 255.0f;
        return IM_COL32(static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b), alpha);
    };
    // Which of the three
    const float third = (across - 12.0f * s) / 3.0f;
    for (int i = 0; i < SuitChoice::kPaints; ++i)
    {
        const ImVec2 min{right.x + kPad + static_cast<float>(i) * (third + 6.0f * s), y};
        const ImVec2 max{min.x + third, min.y + 30.0f * s};
        const bool over = inside(min, max);
        const bool on = i == m_suitPaint;
        list->AddRectFilled(min, max, on ? IM_COL32(70, 50, 20, 240) : over ? IM_COL32(48, 54, 64, 240) : IM_COL32(28, 33, 40, 240), 3.0f);
        list->AddRect(min, max, on ? kGold : kLine, 3.0f, 0, on ? 1.5f : 1.0f);
        list->AddRectFilled({min.x + 7.0f * s, min.y + 8.0f * s}, {min.x + 21.0f * s, min.y + 22.0f * s}, ink(m_suitDraft.paints[static_cast<size_t>(i)].Shown()), 2.0f);
        list->AddText({min.x + 28.0f * s, min.y + (30.0f * s - base) * 0.5f}, on ? kGold : kInk, SuitChoice::PaintName(i));
        if (over && clicked && !on)
        {
            m_suitPaint = i;
            changed = true;
        }
    }
    y += 42.0f * s;
    // The wheel: every colour round it, paler to its middle
    using Paint = SuitChoice::Paint;
    Paint& paint = m_suitDraft.paints[static_cast<size_t>(m_suitPaint)];
    const ImVec2 hub{right.x + kPad + radius + (across - radius * 2.0f - 46.0f * s) * 0.5f, y + radius};
    {
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        list->PrimReserve(Paint::kHues * 3, Paint::kHues + 1);
        const auto start = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
        for (int h = 0; h < Paint::kHues; ++h)
        {
            list->PrimWriteIdx(start);
            list->PrimWriteIdx(static_cast<ImDrawIdx>(start + 1 + h));
            list->PrimWriteIdx(static_cast<ImDrawIdx>(start + 1 + (h + 1) % Paint::kHues));
        }
        list->PrimWriteVtx(hub, uv, ink(Paint{0, 0, paint.bright}.Shown()));
        for (int h = 0; h < Paint::kHues; ++h)
        {
            const float angle = 6.2831853f * static_cast<float>(h) / static_cast<float>(Paint::kHues);
            list->PrimWriteVtx({hub.x + std::cos(angle) * radius, hub.y - std::sin(angle) * radius}, uv, ink(Paint{h, Paint::kDepths - 1, paint.bright}.Shown()));
        }
        list->AddCircle(hub, radius + 1.0f * s, kLine, 96, 2.5f);
    }
    const ImVec2 barMin{hub.x + radius + 26.0f * s, hub.y - radius};
    const ImVec2 barMax{barMin.x + 20.0f * s, hub.y + radius};
    const ImU32 lightest = ink(Paint{paint.hue, paint.depth, Paint::kBrights - 1}.Shown());
    const ImU32 darkest = ink(Paint{paint.hue, paint.depth, 0}.Shown());
    list->AddRectFilledMultiColor(barMin, barMax, lightest, lightest, darkest, darkest);
    list->AddRect(barMin, barMax, kLine, 0.0f, 0, 1.5f);
    // Taken hold of, it follows the pointer until it is let go
    const ImVec2 from{mouse.x - hub.x, hub.y - mouse.y};
    const float away = std::sqrt(from.x * from.x + from.y * from.y);
    if (clicked && away <= radius + 4.0f * s)
    {
        m_suitHeld = SuitHeld::Wheel;
    }
    else if (clicked && inside({barMin.x - 5.0f * s, barMin.y - 4.0f * s}, {barMax.x + 5.0f * s, barMax.y + 4.0f * s}))
    {
        m_suitHeld = SuitHeld::Bright;
    }
    if (m_suitHeld == SuitHeld::Wheel)
    {
        const float turn = std::atan2(from.y, from.x) / 6.2831853f;
        paint.hue = (static_cast<int>(std::lround((turn < 0.0f ? turn + 1.0f : turn) * static_cast<float>(Paint::kHues)))) % Paint::kHues;
        paint.depth = static_cast<int>(std::lround(std::min(away / radius, 1.0f) * static_cast<float>(Paint::kDepths - 1)));
    }
    else if (m_suitHeld == SuitHeld::Bright)
    {
        const float up = std::clamp((barMax.y - mouse.y) / (barMax.y - barMin.y), 0.0f, 1.0f);
        paint.bright = static_cast<int>(std::lround(up * static_cast<float>(Paint::kBrights - 1)));
    }
    {
        const float angle = 6.2831853f * static_cast<float>(paint.hue) / static_cast<float>(Paint::kHues);
        const float out = radius * static_cast<float>(paint.depth) / static_cast<float>(Paint::kDepths - 1);
        const ImVec2 at{hub.x + std::cos(angle) * out, hub.y - std::sin(angle) * out};
        list->AddCircleFilled(at, 7.0f * s, ink(paint.Shown()), 24);
        list->AddCircle(at, 8.0f * s, IM_COL32(12, 14, 18, 255), 24, 3.0f);
        list->AddCircle(at, 8.0f * s, IM_COL32(245, 246, 248, 255), 24, 1.5f);
        const float level = barMax.y - (barMax.y - barMin.y) * static_cast<float>(paint.bright) / static_cast<float>(Paint::kBrights - 1);
        list->AddRectFilled({barMin.x - 4.0f * s, level - 3.0f * s}, {barMax.x + 4.0f * s, level + 3.0f * s}, IM_COL32(12, 14, 18, 255), 1.0f);
        list->AddRectFilled({barMin.x - 3.0f * s, level - 2.0f * s}, {barMax.x + 3.0f * s, level + 2.0f * s}, IM_COL32(245, 246, 248, 255), 1.0f);
    }
    y = hub.y + radius + 12.0f * s;
    // Ready mixed: what the suit was issued in first, then the usual
    {
        static const std::array<glm::vec3, 14> kMixed{glm::vec3(0.86f, 0.86f, 0.84f), glm::vec3(0.62f, 0.63f, 0.64f), glm::vec3(0.36f, 0.37f, 0.38f),
                                                     glm::vec3(0.21f, 0.21f, 0.22f), glm::vec3(0.86f, 0.46f, 0.12f), glm::vec3(0.86f, 0.72f, 0.2f),
                                                     glm::vec3(0.7f, 0.2f, 0.15f), glm::vec3(0.2f, 0.27f, 0.44f), glm::vec3(0.28f, 0.45f, 0.72f),
                                                     glm::vec3(0.2f, 0.5f, 0.5f), glm::vec3(0.22f, 0.46f, 0.29f), glm::vec3(0.4f, 0.42f, 0.25f),
                                                     glm::vec3(0.63f, 0.55f, 0.41f), glm::vec3(0.45f, 0.3f, 0.22f)};
        std::vector<Paint> mixed{issued.paints[static_cast<size_t>(m_suitPaint)]};
        for (const glm::vec3& shown : kMixed)
        {
            const Paint near = Paint::Nearest(shown);
            if (std::find(mixed.begin(), mixed.end(), near) == mixed.end())
            {
                mixed.push_back(near);
            }
        }
        const int perRow = 8;
        const float cell = (across - 5.0f * s * static_cast<float>(perRow - 1)) / static_cast<float>(perRow);
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            const ImVec2 min{right.x + kPad + static_cast<float>(i % perRow) * (cell + 5.0f * s), y + static_cast<float>(i / perRow) * (24.0f * s + 5.0f * s)};
            const ImVec2 max{min.x + cell, min.y + 24.0f * s};
            const bool on = mixed[i] == paint;
            const bool over = inside(min, max);
            list->AddRectFilled(min, max, ink(mixed[i].Shown()), 2.0f);
            list->AddRect(min, max, on ? kGold : over ? kInk : kLine, 2.0f, 0, on || over ? 2.0f : 1.0f);
            if (over && clicked && !on)
            {
                paint = mixed[i];
                changed = true;
            }
        }
        y += 2.0f * (24.0f * s + 5.0f * s) + 6.0f * s;
    }
    y += 12.0f * s;
    list->AddText({right.x + kPad, y}, kMuted, "Pattern");
    y += base + 5.0f * s;
    std::vector<int> patterns(static_cast<size_t>(SuitChoice::kPatterns));
    std::iota(patterns.begin(), patterns.end(), 0);
    m_suitDraft.pattern = choices({right.x + kPad, y}, across, patterns, m_suitDraft.pattern, [](int i) { return SuitChoice::PatternName(i); });

    // Putting it on, and the rest, at the foot of the right panel
    const auto button = [&](ImVec2 min, float width, const char* label, bool primary) -> bool
    {
        const ImVec2 max{min.x + width, min.y + 36.0f * s};
        const bool on = inside(min, max);
        list->AddRectFilled(min, max, primary ? (on ? IM_COL32(255, 196, 96, 255) : kGold) : (on ? IM_COL32(60, 68, 80, 240) : IM_COL32(40, 46, 56, 240)), 3.0f);
        if (!primary)
        {
            list->AddRect(min, max, kLine, 3.0f);
        }
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        list->AddText({min.x + (width - textSize.x) * 0.5f, min.y + (36.0f * s - textSize.y) * 0.5f}, primary ? IM_COL32(20, 14, 4, 255) : kInk, label);
        return on && clicked;
    };
    const float footY = right.y + rightHigh - 52.0f * s;
    const bool wear = button({right.x + wide - kPad - across * 0.56f, footY}, across * 0.56f, m_workClothes ? "PUT IT ON" : "DONE", true);
    const bool cancel = button({right.x + kPad, footY}, across * 0.4f, "CANCEL", false);

    // Dragged across, anywhere between the panels, it turns with the pointer
    const bool between = mouse.x > left.x + wide && mouse.x < right.x;
    if (clicked && between)
    {
        m_suitHeld = SuitHeld::Suit;
        m_suitTurning = false;
    }
    // The whole of it again for its colours
    if (clicked && inside(right, {right.x + wide, right.y + rightHigh}) && m_suitPart >= 0)
    {
        m_suitPart = -1;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        m_suitHeld = SuitHeld::Nothing;
    }
    if (m_suitHeld == SuitHeld::Suit)
    {
        m_suitTurn += ImGui::GetIO().MouseDelta.x * 0.011f;
    }
    ImGui::End();

    if (changed)
    {
        PlayNamed("UI/click", m_renderEye, 0.6f, 1.0f, false);
    }
    if (wear)
    {
        SetMySuit(m_suitDraft);
        if (m_workClothes)
        {
            PutSuitOn(true);
            PlayNamed("Player/suit_up", m_player.State().position, 0.7f, 1.0f, false);
        }
        else
        {
            PlayNamed("UI/confirm", m_renderEye, 0.5f, 1.0f, false);
        }
        CloseSuitLocker();
    }
    else if (cancel)
    {
        CloseSuitLocker();
    }
}

void PredationGame::RegisterSuitLockerCommands()
{
    m_app->GetConsole().RegisterCommand(
        "suit_locker", "Open the suit locker's screen, stood in front of it: suit_locker [choice's number] [turn, degrees]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 2 && args[1] == "close")
            {
                CloseSuitLocker();
                return;
            }
            if (m_map != MapChoice::Ship)
            {
                return;
            }
            const CinePose at = m_ship.SuitLocker();
            m_player.Teleport(at.Apply({0.0f, 0.02f, 1.35f}));
            OpenSuitLocker();
            if (args.size() >= 2)
            {
                m_suitDraft = SuitChoice::From(std::strtoull(args[1].c_str(), nullptr, 0));
            }
            if (args.size() >= 3)
            {
                m_suitTurn = glm::radians(std::strtof(args[2].c_str(), nullptr));
            }
        },
        "suit_locker [choice] [degrees] | close");
}

} // namespace pred
