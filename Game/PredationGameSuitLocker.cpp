// The suit locker (Phase 9; CUSTOMIZATION_PLAN.md): one by the loadout locker in every ship, the crew member's own suit hanging in it
// until they put it on. Used, the camera comes round to it and the suit is drawn forward, turned as it is dragged: its parts on one side, its
// colours off a wheel, its pattern and its visor on the other, and under each what it does (SuitFit). Everybody's own, made up on their own machine and told to the rest (PredationGameSuit.cpp).
#include "Game/PredationGame.h"

#include "Engine/Render/TextureLibrary.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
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
    m_suitHeld = SuitHeld::Nothing;
    m_suitTurn = 0.0f;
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
    // Facing out, turned only as it is dragged; back to facing out as it is put away.
    if (!m_suitLockerOpen)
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
    // (A colour being picked is shown as it is dragged: a quick go at it, a dozen times a second, and the whole of it once let go.)
    SuitLook look = choice.Look();
    if (m_suitLockerOpen && (m_suitHeld == SuitHeld::Wheel || m_suitHeld == SuitHeld::Bright))
    {
        look.trying = true;
        if (m_time - m_suitTriedAt < 0.08)
        {
            look = m_suitTried;
        }
        else if (look.Key() != m_suitTried.Key())
        {
            m_suitTriedAt = m_time;
        }
    }
    m_suitTried = look;
    m_lockerSuit.SetSuitLook(m_scene, look);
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
    const float high = std::min(660.0f, size.y - 40.0f);
    const float top = origin.y + (size.y - high) * 0.5f;
    const float inward = std::max((size.x - 1500.0f) * 0.5f, 28.0f);
    const ImVec2 left{origin.x + inward, top};
    const ImVec2 right{origin.x + size.x - inward - wide, top};
    constexpr float kPad = 20.0f;
    const auto panel = [&](ImVec2 at, float high, const char* title)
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
    // What there is to choose from: what it was issued with and what has been bought.
    const SuitChoice issued;
    const auto owned = [&](bool asIssued, const std::string& thing)
    { return asIssued || !m_campaignOpen || std::find(m_campaign.suitParts.begin(), m_campaign.suitParts.end(), thing) != m_campaign.suitParts.end(); };
    const auto kindsOf = [&](int part)
    {
        std::vector<int> kinds;
        for (int i = 0; i < SuitChoice::kKinds; ++i)
        {
            if (owned(i == issued.parts[static_cast<size_t>(part)], SuitChoice::PartThing(part, i)))
            {
                kinds.push_back(i);
            }
        }
        return kinds;
    };
    std::vector<int> visors;
    for (int i = 0; i < SuitChoice::kVisors; ++i)
    {
        if (owned(i == issued.visor, SuitChoice::VisorThing(i)))
        {
            visors.push_back(i);
        }
    }
    // A row of choices, the chosen one lit: which was clicked, or the one it was.
    const auto choices = [&](ImVec2 at, float width, const std::vector<int>& among, int chosen, const auto& name) -> int
    {
        const float each = (width - 6.0f * static_cast<float>(among.size() - 1)) / static_cast<float>(among.size());
        for (size_t n = 0; n < among.size(); ++n)
        {
            const int i = among[n];
            const ImVec2 min{at.x + static_cast<float>(n) * (each + 6.0f), at.y};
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

    // What a choice does, on a line: what it is better at in green, worse in red, as much smaller as it takes to fit.
    const auto does = [&](ImVec2 at, float width, const SuitFit& fit)
    {
        const std::vector<SuitEffect> effects = EffectsOf(fit);
        if (effects.empty())
        {
            list->AddText(at, kMuted, "As issued");
            return;
        }
        constexpr float kGap = 12.0f;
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

    // Its parts: which kind of each, and what that does.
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
    const float chosenHigh = base * 2.0f + 53.0f;
    const float plainHigh = base + 18.0f;
    float leftHigh = 64.0f + 6.0f;
    for (int part = 0; part < SuitChoice::kParts; ++part)
    {
        leftHigh += kindsOf(part).size() > 1 ? chosenHigh : plainHigh;
    }
    leftHigh += fitted.empty() ? 0.0f : 22.0f + (base + 8.0f) * static_cast<float>(fitted.size() + 1);
    panel(left, leftHigh, "SUIT");
    float y = left.y + 64.0f;
    for (int part = 0; part < SuitChoice::kParts; ++part)
    {
        list->AddText({left.x + kPad, y}, kMuted, SuitChoice::PartName(part));
        int& kind = m_suitDraft.parts[static_cast<size_t>(part)];
        const std::vector<int> kinds = kindsOf(part);
        if (kinds.size() < 2)
        {
            const char* name = SuitChoice::KindName(part, kind);
            list->AddText({left.x + wide - kPad - ImGui::CalcTextSize(name).x, y}, kInk, name);
            y += plainHigh;
            continue;
        }
        kind = choices({left.x + kPad, y + base + 5.0f}, across, kinds, kind, [&](int i) { return SuitChoice::KindName(part, i); });
        does({left.x + kPad, y + base + 39.0f}, across, SuitChoice::PartFit(part, kind));
        y += chosenHigh;
    }
    // What has been fitted to every suit of the crew's, at outposts.
    if (!fitted.empty())
    {
        y += 4.0f;
        list->AddLine({left.x + kPad, y}, {left.x + wide - kPad, y}, kLine);
        y += 10.0f;
        list->AddText({left.x + kPad, y}, kMuted, "Fitted");
        y += base + 8.0f;
        for (const Fitted& each : fitted)
        {
            list->AddText({left.x + kPad, y}, kInk, each.name);
            for (int pip = 0; pip < each.tier; ++pip)
            {
                const ImVec2 min{left.x + wide - kPad - 10.0f - static_cast<float>(pip) * 14.0f, y + base * 0.5f - 4.0f};
                list->AddRectFilled(min, {min.x + 10.0f, min.y + 8.0f}, kGold, 1.0f);
            }
            y += base + 8.0f;
        }
    }

    // Its colours, its pattern, its visor.
    const float rightHigh = visors.size() > 1 ? high : high - 46.0f;
    panel(right, rightHigh, "COLOURS");
    y = right.y + 64.0f;
    const auto ink = [](const glm::vec3& shown, int alpha = 255)
    {
        const glm::vec3 c = glm::clamp(shown, 0.0f, 1.0f) * 255.0f;
        return IM_COL32(static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b), alpha);
    };
    // Which of the three: each with its colour on it.
    const float third = (across - 12.0f) / 3.0f;
    for (int i = 0; i < SuitChoice::kPaints; ++i)
    {
        const ImVec2 min{right.x + kPad + static_cast<float>(i) * (third + 6.0f), y};
        const ImVec2 max{min.x + third, min.y + 30.0f};
        const bool over = inside(min, max);
        const bool on = i == m_suitPaint;
        list->AddRectFilled(min, max, on ? IM_COL32(70, 50, 20, 240) : over ? IM_COL32(48, 54, 64, 240) : IM_COL32(28, 33, 40, 240), 3.0f);
        list->AddRect(min, max, on ? kGold : kLine, 3.0f, 0, on ? 1.5f : 1.0f);
        list->AddRectFilled({min.x + 7.0f, min.y + 8.0f}, {min.x + 21.0f, min.y + 22.0f}, ink(m_suitDraft.paints[static_cast<size_t>(i)].Shown()), 2.0f);
        list->AddText({min.x + 28.0f, min.y + (30.0f - base) * 0.5f}, on ? kGold : kInk, SuitChoice::PaintName(i));
        if (over && clicked && !on)
        {
            m_suitPaint = i;
            changed = true;
        }
    }
    y += 42.0f;
    // The wheel: every colour round it, paler to its middle, as bright as the bar beside it says.
    using Paint = SuitChoice::Paint;
    Paint& paint = m_suitDraft.paints[static_cast<size_t>(m_suitPaint)];
    const float radius = std::clamp((high - 452.0f) * 0.5f, 62.0f, 104.0f);
    const ImVec2 hub{right.x + kPad + radius + (across - radius * 2.0f - 46.0f) * 0.5f, y + radius};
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
        list->AddCircle(hub, radius + 1.0f, kLine, 96, 2.5f);
    }
    const ImVec2 barMin{hub.x + radius + 26.0f, hub.y - radius};
    const ImVec2 barMax{barMin.x + 20.0f, hub.y + radius};
    const ImU32 lightest = ink(Paint{paint.hue, paint.depth, Paint::kBrights - 1}.Shown());
    const ImU32 darkest = ink(Paint{paint.hue, paint.depth, 0}.Shown());
    list->AddRectFilledMultiColor(barMin, barMax, lightest, lightest, darkest, darkest);
    list->AddRect(barMin, barMax, kLine, 0.0f, 0, 1.5f);
    // Taken hold of, it follows the pointer until it is let go, however far past the edge that goes.
    const ImVec2 from{mouse.x - hub.x, hub.y - mouse.y};
    const float away = std::sqrt(from.x * from.x + from.y * from.y);
    if (clicked && away <= radius + 4.0f)
    {
        m_suitHeld = SuitHeld::Wheel;
    }
    else if (clicked && inside({barMin.x - 5.0f, barMin.y - 4.0f}, {barMax.x + 5.0f, barMax.y + 4.0f}))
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
        list->AddCircleFilled(at, 7.0f, ink(paint.Shown()), 24);
        list->AddCircle(at, 8.0f, IM_COL32(12, 14, 18, 255), 24, 3.0f);
        list->AddCircle(at, 8.0f, IM_COL32(245, 246, 248, 255), 24, 1.5f);
        const float level = barMax.y - (barMax.y - barMin.y) * static_cast<float>(paint.bright) / static_cast<float>(Paint::kBrights - 1);
        list->AddRectFilled({barMin.x - 4.0f, level - 3.0f}, {barMax.x + 4.0f, level + 3.0f}, IM_COL32(12, 14, 18, 255), 1.0f);
        list->AddRectFilled({barMin.x - 3.0f, level - 2.0f}, {barMax.x + 3.0f, level + 2.0f}, IM_COL32(245, 246, 248, 255), 1.0f);
    }
    y = hub.y + radius + 12.0f;
    does({right.x + kPad, y}, across, m_suitDraft.PaintFit());
    y += base + 18.0f;
    list->AddText({right.x + kPad, y}, kMuted, "Pattern");
    y += base + 5.0f;
    std::vector<int> patterns(static_cast<size_t>(SuitChoice::kPatterns));
    std::iota(patterns.begin(), patterns.end(), 0);
    m_suitDraft.pattern = choices({right.x + kPad, y}, across, patterns, m_suitDraft.pattern, [](int i) { return SuitChoice::PatternName(i); });
    y += 46.0f;
    list->AddText({right.x + kPad, y}, kMuted, "Visor");
    if (visors.size() > 1)
    {
        y += base + 5.0f;
        m_suitDraft.visor = choices({right.x + kPad, y}, across, visors, m_suitDraft.visor, [](int i) { return SuitChoice::VisorName(i); });
        does({right.x + kPad, y + 34.0f}, across, SuitChoice::VisorFit(m_suitDraft.visor));
    }
    else
    {
        const char* name = SuitChoice::VisorName(m_suitDraft.visor);
        list->AddText({right.x + wide - kPad - ImGui::CalcTextSize(name).x, y}, kInk, name);
    }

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
    const float footY = top + rightHigh - 52.0f;
    const bool wear = button({right.x + wide - kPad - across * 0.56f, footY}, across * 0.56f, m_workClothes ? "PUT IT ON" : "DONE", true);
    const bool cancel = button({right.x + kPad, footY}, across * 0.4f, "CANCEL", false);

    // Dragged across, anywhere between the panels, it turns with the pointer.
    const bool between = mouse.x > left.x + wide && mouse.x < right.x;
    if (clicked && between)
    {
        m_suitHeld = SuitHeld::Suit;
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
        "suit_locker [choice] [degrees]");
}

} // namespace pred
