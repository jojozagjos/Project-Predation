// An outpost's workshop (FIX 769: you, 2026-11-29 -- upgrades fitted at the outpost, out of the ship, not from its terminal): a kiosk
// standing on the landing field beside the walkway from the ship's stair, its screen the stores and the refit -- more of what the
// armoury holds bought, the ship's upgrades fitted -- worked up close as the ship's terminal is. There whenever the ship stands at an
// outpost (Kestrel Station's too); out of sight and out of use otherwise. Each player's own view of it; what is bought or fitted asked
// of the host, as at the terminal.

#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/ScreenCanvas.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{

namespace
{

// The kiosk's screen, as wide and high as the ship terminal's picture is in proportion.
constexpr float kScreenWide = 0.92f;
constexpr float kScreenHigh = kScreenWide * static_cast<float>(ShipTerminal::kHigh) / static_cast<float>(ShipTerminal::kWide);
// How far back from it the camera stands to work it.
constexpr float kStandOff = 0.66f;

// Its screen's face along -z, as the ship terminal's (CinePose faces +z: turned about).
glm::quat ScreenTurn(const CinePose& at)
{
    return at.rotation * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
}

MeshData ScreenQuad(float w, float h)
{
    MeshData mesh;
    const glm::vec3 normal{0.0f, 0.0f, -1.0f};
    mesh.vertices.push_back(MeshVertex{{w * 0.5f, h * 0.5f, 0.0f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-w * 0.5f, h * 0.5f, 0.0f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-w * 0.5f, -h * 0.5f, 0.0f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{w * 0.5f, -h * 0.5f, 0.0f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2};
    return mesh;
}

} // namespace

CinePose PredationGame::WorkshopPose() const
{
    // In one place, whatever ship is in (you, 2026-12-13): beside the walkway, a few steps from the way in to the outpost and clear of
    // where any ship stands or lets her ramps down, its screen turned to the walkway (+z) at a height to read standing.
    CinePose pose;
    pose.position = ShipMap::ToWorld({-18.4f, KestrelStation::kSlabTop + 1.32f, KestrelStation::kCrossFrom - 0.55f});
    pose.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return pose;
}

void PredationGame::BuildWorkshop()
{
    MeshLibrary& meshes = m_app->GetMeshes();
    if (!m_workshopTexture.IsValid())
    {
        m_workshopTexture = m_app->GetTextures().CreateDynamic(ShipTerminal::kWide, ShipTerminal::kHigh, "outpost_workshop");
    }
    m_workshop.SetArmoury(&m_armouryRules);
    m_workshop.SetPages({ShipTerminal::Page::Stores, ShipTerminal::Page::Refit, ShipTerminal::Page::Fitting, ShipTerminal::Page::Yard, ShipTerminal::Page::Paint}, "OUTPOST WORKSHOP");
    m_workshopView = {ShipTerminal::Page::Refit, 0, 0};
    // Its post, standing on the slab, a band round it, and its head round the screen.
    const Material casing = Material::Metal({0.16f, 0.17f, 0.18f}, 0.45f);
    const Material accent = Material::Diffuse({0.78f, 0.52f, 0.14f}, 0.6f);
    const CinePose at = WorkshopPose();
    const glm::vec3 foot = at.position - glm::vec3(0.0f, 1.32f, 0.0f);
    const auto stood = [&](const glm::vec3& where, const glm::quat& turn)
    {
        Transform transform;
        transform.position = where;
        transform.rotation = turn;
        return transform;
    };
    m_workshopParts.push_back(m_scene.CreateMeshEntity("outpost_workshop_post", stood(foot + at.rotation * glm::vec3(0.0f, 0.5f, -0.12f), at.rotation), meshes.Upload(Primitives::Box({0.34f, 1.0f, 0.26f}), "outpost_workshop_post"), casing));
    m_workshopParts.push_back(m_scene.CreateMeshEntity("outpost_workshop_stripe", stood(foot + at.rotation * glm::vec3(0.0f, 0.82f, -0.12f), at.rotation), meshes.Upload(Primitives::Box({0.35f, 0.06f, 0.27f}), "outpost_workshop_stripe"), accent));
    m_workshopParts.push_back(m_scene.CreateMeshEntity("outpost_workshop_head", stood(at.position + at.rotation * glm::vec3(0.0f, 0.0f, -0.056f), ScreenTurn(at)),
                                                       meshes.Upload(Primitives::Box({kScreenWide + 0.1f, kScreenHigh + 0.1f, 0.1f}), "outpost_workshop_head"), casing));
    Material picture = Material::Diffuse(glm::vec3(1.0f), 0.35f);
    picture.baseColorTexture = m_workshopTexture;
    picture.emissive = glm::vec3(1.1f);
    picture.emissiveTextured = true;
    m_workshopScreen = m_scene.CreateMeshEntity("outpost_workshop_screen", stood(at.position, ScreenTurn(at)), meshes.Upload(ScreenQuad(kScreenWide, kScreenHigh), "outpost_workshop_screen"), picture);
    for (const Entity part : m_workshopParts)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(part))
        {
            renderer->visible = false;
        }
    }
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_workshopScreen))
    {
        renderer->castsShadow = false;
        renderer->visible = false;
    }
    Interactable interactable;
    interactable.entity = m_workshopScreen;
    interactable.kind = InteractionKind::Device;
    interactable.payload = static_cast<int>(MissionProps::Device::Workshop);
    interactable.verb = "Use";
    interactable.name = "workshop";
    interactable.focusOffset = glm::vec3(0.0f, -0.2f, 0.0f);
    interactable.range = 2.4f;
    interactable.enabled = false;
    m_interactions.Register(interactable);
    m_workshopDirty = true;
}

bool PredationGame::WorkshopHere() const
{
    // Standing at an outpost, the ship down on its field, not while it is filmed coming down or going.
    return m_campaignOpen && m_map == MapChoice::Ship && !OutpostHere().empty();
}

bool PredationGame::WorkshopPoseView(glm::vec3& eye, glm::vec3& target) const
{
    if (!m_workshopScreen.IsValid() || !WorkshopHere())
    {
        return false;
    }
    const CinePose at = WorkshopPose();
    target = at.position;
    eye = at.position + ScreenTurn(at) * glm::vec3(0.0f, 0.0f, -kStandOff);
    return true;
}

void PredationGame::UpdateWorkshop(float dt)
{
    if (!m_workshopScreen.IsValid())
    {
        return;
    }
    // There, and usable, only at an outpost.
    const bool here = WorkshopHere();
    if (here != m_workshopShown)
    {
        m_workshopShown = here;
        for (const Entity part : m_workshopParts)
        {
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(part))
            {
                renderer->visible = here;
            }
        }
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_workshopScreen))
        {
            renderer->visible = here;
        }
        m_interactions.SetEnabled(m_workshopScreen, here);
        m_workshopDirty = true;
    }
    m_workshopRedrawIn -= dt;
    if (!here || glm::distance(m_renderEye, WorkshopPose().position) > 25.0f || (!m_workshopDirty && m_workshopRedrawIn > 0.0f) || !ScreensTurn())
    {
        return;
    }
    m_workshopDirty = false;
    m_workshopView = m_workshop.Clamped(m_campaign, m_workshopView);
    ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
    const bool mine = m_device == MissionProps::Device::Workshop && !m_deviceLeaving;
    m_workshop.Draw(canvas, m_campaign, m_workshopView, TerminalWords(), mine ? m_workshopHover.x : -1, mine ? m_workshopHover.y : -1);
    // (Often while somebody works at it, what it shows turning; now and then otherwise.)
    m_workshopRedrawIn = m_workshop.PictureComing() ? 0.0f : !mine ? 1.0f : m_workshop.Moving() ? 1.0f / 40.0f : 0.3f;
    m_app->GetTextures().Update(m_workshopTexture, canvas.image);
}

void PredationGame::WorkshopPointer(const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel)
{
    const CinePose at = WorkshopPose();
    const glm::vec3 out = ScreenTurn(at) * glm::vec3(0.0f, 0.0f, -1.0f);
    const float facing = glm::dot(direction, out);
    glm::ivec2 hover{-1, -1};
    if (facing < -1e-4f)
    {
        const float along = glm::dot(at.position - eye, out) / facing;
        const glm::vec3 local = glm::inverse(ScreenTurn(at)) * (eye + direction * along - at.position);
        const float u = (kScreenWide * 0.5f - local.x) / kScreenWide;
        const float v = (kScreenHigh * 0.5f - local.y) / kScreenHigh;
        if (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f)
        {
            hover = {static_cast<int>(u * static_cast<float>(ShipTerminal::kWide)), static_cast<int>(v * static_cast<float>(ShipTerminal::kHigh))};
        }
    }
    if (hover != m_workshopHover)
    {
        m_workshopHover = hover;
        m_workshopDirty = true;
    }
    if (clicked && hover.x >= 0)
    {
        PressWorkshop(m_workshop.Hit(hover.x, hover.y));
    }
    if (std::abs(wheel) > 0.01f)
    {
        PressWorkshop({ShipTerminal::Press::Kind::Select, std::max(m_workshopView.selected + (wheel > 0.0f ? -1 : 1), 0)});
    }
}

void PredationGame::PressWorkshop(const ShipTerminal::Press& press)
{
    using Kind = ShipTerminal::Press::Kind;
    ShipTerminal::View view = m_workshopView;
    switch (press.kind)
    {
    case Kind::None: return;
    case Kind::Page: view = {static_cast<ShipTerminal::Page>(press.value), 0, 0}; break;
    case Kind::Select:
        view.selected = press.value;
        if (view.page == ShipTerminal::Page::Fitting)
        {
            break; // (its scroll is the module picked)
        }
        view.scroll = std::clamp(view.scroll, view.selected - ShipTerminal::kRows + 1, view.selected);
        break;
    case Kind::Scroll:
        view.scroll += press.value * (ShipTerminal::kRows / 2);
        view.selected = std::clamp(view.selected, view.scroll, view.scroll + ShipTerminal::kRows - 1);
        break;
    case Kind::Buy: AskCampaign(CampaignAction::BuyGood, press.value); break;
    case Kind::Fit: AskCampaign(CampaignAction::FitUpgrade, press.value); break;
    case Kind::TakeShip: AskCampaign(CampaignAction::TakeShip, press.value); break;
    case Kind::Module: view.scroll = press.value; break;
    case Kind::BuyModule: AskCampaign(CampaignAction::BuyModule, press.value); break;
    case Kind::Install:
        AskCampaign(CampaignAction::InstallModule, press.value / ShipTerminal::kModuleStride, press.value % ShipTerminal::kModuleStride);
        break;
    case Kind::Remove: AskCampaign(CampaignAction::RemoveModule, press.value); break;
    case Kind::Paint: AskCampaign(CampaignAction::PaintShip, press.value / ShipTerminal::kPaintStride, press.value % ShipTerminal::kPaintStride); break;
    default: break; // (Nothing else is on its pages.)
    }
    PlayNamed("UI/confirm", m_renderEye, 0.45f, 1.25f, false);
    m_workshopView = m_workshop.Clamped(m_campaign, view);
    m_workshopDirty = true;
}

} // namespace pred
