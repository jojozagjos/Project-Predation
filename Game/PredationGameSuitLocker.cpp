// The suit locker (Phase 9; CUSTOMIZATION_PLAN.md): one by the loadout locker in every ship, the crew member's own suit hanging in it
// until they put it on. Used, the camera comes round to it and the suit is drawn forward and turns: its parts on one side, its colours,
// its pattern and its visor on the other. Everybody's own, made up on their own machine and told to the rest (PredationGameSuit.cpp).
#include "Game/PredationGame.h"

#include "Engine/Render/TextureLibrary.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <string>

namespace pred
{

namespace
{
// Where the suit stands in the locker (its model's frame: the wall at z 0, its open front to +z), hung up and drawn forward.
constexpr glm::vec3 kHung{0.0f, 0.13f, 0.36f};
constexpr glm::vec3 kDrawn{0.0f, 0.13f, 0.62f};
// The eye, as far back from the suit as the room allows; and how much of it, top to toe and a little over, the picture takes in.
constexpr float kEyeBack = 2.35f;
constexpr float kEyeHigh = 1.12f;
constexpr float kShownHigh = 2.3f;
// How far off somebody can be and still be using it.
constexpr float kReach = 3.2f;
} // namespace

void PredationGame::BuildSuitLocker()
{
    // What is aimed at to use it: the middle of the suit.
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
    m_suitTurnHeld = false;
    m_suitTurnFixed = false;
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
    // Walked off from it, dead, or something else has the picture: it closes.
    const CinePose locker = m_ship.SuitLocker();
    const glm::vec3 me = m_player.State().position;
    const float off = glm::length(glm::vec2(me.x - locker.position.x, me.z - locker.position.z));
    if (m_suitLockerOpen && (m_screen != Screen::Playing || CinematicFilmed() || !m_player.State().alive || off > kReach ||
                             std::abs(me.y - locker.position.y) > 2.0f || m_cameraMode == CameraMode::Fly))
    {
        CloseSuitLocker();
    }
    m_suitLockerBlend = std::clamp(m_suitLockerBlend + (m_suitLockerOpen ? dt / 0.7f : -dt / 0.45f), 0.0f, 1.0f);
    // The suit there: hanging while its owner is in their work clothes, and whenever it is being made up. (Not posed from far off.)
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
    // Turning slowly by itself, or as it is dragged; back to facing out as it is put away.
    if (m_suitLockerOpen && !m_suitTurnHeld && !m_suitTurnFixed)
    {
        m_suitTurn += dt * 0.45f;
    }
    else if (!m_suitLockerOpen)
    {
        m_suitTurn = std::remainder(m_suitTurn, 6.2831853f);
        m_suitTurn *= std::exp(-8.0f * dt);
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
    const SuitChoice choice = m_suitLockerOpen ? m_suitDraft : MySuit();
    m_lockerSuit.SetSuitPrint(m_scene, PlayerName(), LocalPlayerId() + 1);
    m_lockerSuit.SetSuitLook(m_scene, choice.Look());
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
    // Straight out from it, as far back as there is room for, the lens as wide as that needs to have all of the suit in.
    const CinePose locker = m_ship.SuitLocker();
    const glm::vec3 out = locker.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 at = locker.Apply({0.0f, kEyeHigh, kDrawn.z});
    float back = kEyeBack;
    if (const RayHit wall = m_app->GetPhysics().RayCastStatic(at + out * 0.5f, out, kEyeBack))
    {
        back = std::clamp(wall.distance + 0.5f - 0.18f, 0.9f, kEyeBack);
    }
    const glm::vec3 to = at + out * back;
    const float blend = glm::smoothstep(0.0f, 1.0f, m_suitLockerBlend);
    const glm::mat4 world = glm::inverse(view);
    const glm::quat from = glm::normalize(glm::quat_cast(glm::mat3(world)));
    const glm::quat turn = glm::slerp(from, glm::quatLookAtRH(-out, glm::vec3(0.0f, 1.0f, 0.0f)), blend);
    eye = glm::mix(glm::vec3(world[3]), to, blend);
    view = glm::inverse(glm::translate(glm::mat4(1.0f), eye) * glm::mat4_cast(turn));
    m_suitLockerFov = glm::degrees(2.0f * std::atan(kShownHigh * 0.5f / back * m_renderAspect));
}

bool PredationGame::SuitLockerLamps(PunctualLight& key, PunctualLight& rim) const
{
    // Two lamps of its own while it is open, in the torch's and the flash's places: one over the eye's shoulder, one low from behind it.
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
    const float base = ImGui::GetFontSize();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const auto inside = [&](ImVec2 min, ImVec2 max) { return mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y; };
    bool changed = false;

    // The two panels, either side of the suit: as the loadout's.
    const float wide = std::clamp(size.x * 0.24f, 300.0f, 360.0f);
    const float high = std::min(560.0f, size.y - 60.0f);
    const float top = origin.y + (size.y - high) * 0.5f;
    const float inward = std::max((size.x - 1500.0f) * 0.5f, 28.0f);
    const ImVec2 left{origin.x + inward, top};
    const ImVec2 right{origin.x + size.x - inward - wide, top};
    constexpr float kPad = 20.0f;
    const auto panel = [&](ImVec2 at, const char* title)
    {
        const ImVec2 end{at.x + wide, at.y + high};
        list->AddRectFilledMultiColor(at, end, IM_COL32(18, 22, 28, 232), IM_COL32(18, 22, 28, 232), IM_COL32(10, 12, 16, 240), IM_COL32(10, 12, 16, 240));
        list->AddRect(at, end, kLine);
        for (const ImVec2 corner : {at, ImVec2{end.x, at.y}, ImVec2{at.x, end.y}, end})
        {
            const float sx = corner.x == at.x ? 1.0f : -1.0f;
            const float sy = corner.y == at.y ? 1.0f : -1.0f;
            list->AddLine(corner, {corner.x + sx * 22.0f, corner.y}, kGold, 2.0f);
            list->AddLine(corner, {corner.x, corner.y + sy * 22.0f}, kGold, 2.0f);
        }
        list->AddRectFilled({at.x + 1.0f, at.y + 1.0f}, {end.x - 1.0f, at.y + 48.0f}, IM_COL32(30, 22, 10, 200));
        list->AddLine({at.x, at.y + 48.0f}, {end.x, at.y + 48.0f}, IM_COL32(255, 176, 64, 120));
        list->AddText(font, base * 1.5f, {at.x + kPad, at.y + 12.0f}, kGold, title);
    };
    // A row of choices, the chosen one lit: which was clicked, or the one it was.
    const auto choices = [&](ImVec2 at, float width, int count, int chosen, const auto& name) -> int
    {
        const float each = (width - 6.0f * static_cast<float>(count - 1)) / static_cast<float>(count);
        for (int i = 0; i < count; ++i)
        {
            const ImVec2 min{at.x + static_cast<float>(i) * (each + 6.0f), at.y};
            const ImVec2 max{min.x + each, min.y + 30.0f};
            const bool over = inside(min, max);
            const bool on = i == chosen;
            list->AddRectFilled(min, max, on ? IM_COL32(70, 50, 20, 240) : over ? IM_COL32(48, 54, 64, 240) : IM_COL32(28, 33, 40, 240), 3.0f);
            list->AddRect(min, max, on ? kGold : kLine, 3.0f, 0, on ? 1.5f : 1.0f);
            const char* label = name(i);
            ImVec2 textSize = ImGui::CalcTextSize(label);
            const float fit = std::min(1.0f, (each - 6.0f) / std::max(textSize.x, 1.0f));
            textSize = {textSize.x * fit, textSize.y * fit};
            list->AddText(font, base * fit, {min.x + (each - textSize.x) * 0.5f, min.y + (30.0f - textSize.y) * 0.5f}, on ? kGold : kInk, label);
            if (over && clicked && !on)
            {
                chosen = i;
                changed = true;
            }
        }
        return chosen;
    };

    // Its parts: which kind of each.
    panel(left, "SUIT");
    float y = left.y + 64.0f;
    const float across = wide - kPad * 2.0f;
    for (int part = 0; part < SuitChoice::kParts; ++part)
    {
        list->AddText({left.x + kPad, y}, kMuted, SuitChoice::PartName(part));
        int& kind = m_suitDraft.parts[static_cast<size_t>(part)];
        kind = choices({left.x + kPad, y + base + 5.0f}, across, SuitChoice::kKinds, kind, [&](int i) { return SuitChoice::KindName(part, i); });
        y += base + 47.0f;
    }
    // What has been fitted to every suit of the crew's, at outposts: how far along each is.
    y += 4.0f;
    list->AddLine({left.x + kPad, y}, {left.x + wide - kPad, y}, kLine);
    y += 10.0f;
    list->AddText({left.x + kPad, y}, kMuted, "Fitted");
    y += base + 8.0f;
    struct Fitted
    {
        const char* key;
        const char* name;
    };
    static constexpr Fitted kFitted[] = {{"lamp_head", "Suit lamp"}, {"lamp_cell", "Lamp cell"}, {"plating", "Plating"}, {"insulation", "Insulation"}, {"seals", "Seals"}};
    for (size_t i = 0; i < std::size(kFitted); ++i)
    {
        const float x = left.x + kPad + (i % 2 == 0 ? 0.0f : across * 0.5f + 6.0f);
        const int tier = m_campaignOpen ? m_campaign.Upgrade(kFitted[i].key) : 0;
        list->AddText({x, y}, tier > 0 ? kInk : kMuted, kFitted[i].name);
        for (int pip = 0; pip < 3; ++pip)
        {
            const ImVec2 min{x + across * 0.5f - 52.0f + static_cast<float>(pip) * 14.0f, y + base * 0.5f - 4.0f};
            list->AddRectFilled(min, {min.x + 10.0f, min.y + 8.0f}, pip < tier ? kGold : IM_COL32(40, 46, 56, 255), 1.0f);
        }
        y += i % 2 == 1 ? base + 8.0f : 0.0f;
    }

    // Its colours, its pattern, its visor.
    panel(right, "COLOURS");
    y = right.y + 64.0f;
    const auto swatches = [&](const char* title, int& chosen)
    {
        list->AddText({right.x + kPad, y}, kMuted, title);
        const char* name = SuitChoice::ColourName(chosen);
        list->AddText({right.x + wide - kPad - ImGui::CalcTextSize(name).x, y}, kInk, name);
        y += base + 6.0f;
        constexpr int kAcross = SuitChoice::kColours / 2;
        const float each = (across - 6.0f * static_cast<float>(kAcross - 1)) / static_cast<float>(kAcross);
        for (int i = 0; i < SuitChoice::kColours; ++i)
        {
            const ImVec2 min{right.x + kPad + static_cast<float>(i % kAcross) * (each + 6.0f), y + static_cast<float>(i / kAcross) * 30.0f};
            const ImVec2 max{min.x + each, min.y + 24.0f};
            // (As bright on the screen as the light of a room makes it: the colours are the paint's own.)
            const glm::vec3 shown = glm::pow(glm::clamp(SuitChoice::Colour(i) * 1.15f, 0.0f, 1.0f), glm::vec3(1.0f / 2.2f)) * 255.0f;
            list->AddRectFilled(min, max, IM_COL32(static_cast<int>(shown.r), static_cast<int>(shown.g), static_cast<int>(shown.b), 255), 3.0f);
            const bool over = inside(min, max);
            list->AddRect(min, max, i == chosen ? kGold : over ? kInk : kLine, 3.0f, 0, i == chosen ? 2.5f : 1.0f);
            if (over && clicked && i != chosen)
            {
                chosen = i;
                changed = true;
            }
        }
        y += 72.0f;
    };
    swatches("Cloth", m_suitDraft.primary);
    swatches("Plates", m_suitDraft.secondary);
    swatches("Trim", m_suitDraft.trim);
    list->AddText({right.x + kPad, y}, kMuted, "Pattern");
    y += base + 6.0f;
    m_suitDraft.pattern = choices({right.x + kPad, y}, across, SuitChoice::kPatterns, m_suitDraft.pattern, [](int i) { return SuitChoice::PatternName(i); });
    y += 42.0f;
    list->AddText({right.x + kPad, y}, kMuted, "Visor");
    y += base + 6.0f;
    m_suitDraft.visor = choices({right.x + kPad, y}, across, SuitChoice::kVisors, m_suitDraft.visor, [](int i) { return SuitChoice::VisorName(i); });

    // Putting it on, and the rest, at the foot of the right panel.
    const auto button = [&](ImVec2 min, float width, const char* label, bool primary) -> bool
    {
        const ImVec2 max{min.x + width, min.y + 36.0f};
        const bool on = inside(min, max);
        list->AddRectFilled(min, max, primary ? (on ? IM_COL32(255, 196, 96, 255) : kGold) : (on ? IM_COL32(60, 68, 80, 240) : IM_COL32(40, 46, 56, 240)), 3.0f);
        if (!primary)
        {
            list->AddRect(min, max, kLine, 3.0f);
        }
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        list->AddText({min.x + (width - textSize.x) * 0.5f, min.y + (36.0f - textSize.y) * 0.5f}, primary ? IM_COL32(20, 14, 4, 255) : kInk, label);
        return on && clicked;
    };
    const float footY = top + high - 52.0f;
    const bool wear = button({right.x + wide - kPad - across * 0.56f, footY}, across * 0.56f, m_workClothes ? "PUT IT ON" : "DONE", true);
    const bool cancel = button({right.x + kPad, footY}, across * 0.4f, "CANCEL", false);
    const bool takeOff = !m_workClothes && button({left.x + kPad, footY}, across, "TAKE IT OFF", false);

    // Dragged across, anywhere between the panels, it turns with the pointer.
    const bool between = mouse.x > left.x + wide && mouse.x < right.x;
    if (clicked && between)
    {
        m_suitTurnHeld = true;
    }
    m_suitTurnHeld = m_suitTurnHeld && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (m_suitTurnHeld)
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
    else if (takeOff)
    {
        SetMySuit(m_suitDraft);
        PutSuitOn(false);
        PlayNamed("Player/suit_up", m_player.State().position, 0.6f, 0.9f, false);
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
            if (m_map != MapChoice::Ship)
            {
                return;
            }
            const CinePose at = m_ship.SuitLocker();
            m_player.Teleport(at.Apply({0.0f, 0.02f, 1.35f}));
            OpenSuitLocker();
            if (args.size() >= 2)
            {
                m_suitDraft = SuitChoice::From(static_cast<uint32_t>(std::strtoul(args[1].c_str(), nullptr, 0)));
            }
            if (args.size() >= 3)
            {
                // (Held there: for a picture.)
                m_suitTurn = glm::radians(std::strtof(args[2].c_str(), nullptr));
                m_suitTurnFixed = true;
            }
        },
        "suit_locker [choice] [degrees]");
}

} // namespace pred
