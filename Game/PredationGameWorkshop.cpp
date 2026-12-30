// The screens worked out of the ship's terminal

#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Outpost.h"
#include "Game/World/PropKit.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/World/ScreenHousing.h"

#include <glm/gtc/quaternion.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
using Device = MissionProps::Device;
using Page = ShipTerminal::Page;

// A stand's screen, and a bench's, as wide and high as the ship terminal's picture is in proportion
constexpr float kStandWide = 0.92f;
constexpr float kBenchWide = 0.6f;
constexpr float kStandEye = 1.32f;
constexpr float kStandOff = 0.717f;
constexpr float High(float wide) { return wide * static_cast<float>(ShipTerminal::kHigh) / static_cast<float>(ShipTerminal::kWide); }

struct Kind
{
    Device device;
    const char* name;
    const char* title;
    std::vector<Page> pages;
    Outpost::Stand stand;
    const char* module; // a bench's; null for an outpost's
};
const std::vector<Kind>& Kinds()
{
    static const std::vector<Kind> kKinds{
        {Device::Workshop, "workshop", "WORKSHOP", {Page::Refit, Page::Suit, Page::Guns}, Outpost::Stand::Workshop, nullptr},
        {Device::Stores, "stores", "STORES", {Page::Stores, Page::Cargo}, Outpost::Stand::Stores, nullptr},
        {Device::Shipyard, "shipyard", "SHIPYARD", {Page::Yard, Page::Modules, Page::Paint}, Outpost::Stand::Shipyard, nullptr},
        {Device::Fabricator, "fabricator", "FABRICATOR", {Page::Make}, Outpost::Stand::Workshop, "workshop"},
        {Device::Laboratory, "analyser", "LABORATORY", {Page::Analyse}, Outpost::Stand::Workshop, "lab"}};
    return kKinds;
}

// Its screen's face along -z, as the ship terminal's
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

// Where a bench's screen is aboard, in the ship's frame
bool BenchPlace(const ShipHullLook& look, const std::string& module, CinePose& pose)
{
    const auto slot = std::find(look.modules.begin(), look.modules.end(), module);
    if (slot == look.modules.end())
    {
        return false;
    }
    const std::string prefix = "slot" + std::to_string(slot - look.modules.begin() + 1) + "_" + module + "_";
    // The model as made
    const std::shared_ptr<const ModelAsset> rooms = Vehicles::Load(ShipMap::Kind().interiorModel);
    if (rooms == nullptr)
    {
        return false;
    }
    const auto middle = [&](const std::string& name, glm::vec3& at)
    {
        const auto found = std::find_if(rooms->parts.begin(), rooms->parts.end(), [&](const ModelPart& part) { return part.name.rfind(prefix + name, 0) == 0; });
        if (found == rooms->parts.end())
        {
            return false;
        }
        glm::vec3 low(1.0e9f);
        glm::vec3 high(-1.0e9f);
        const glm::mat4 place = found->LocalMatrix();
        for (const MeshVertex& vertex : rooms->BuildPartMesh(*found).vertices)
        {
            const glm::vec3 v(place * glm::vec4(vertex.position, 1.0f));
            low = glm::min(low, v);
            high = glm::max(high, v);
        }
        at = (low + high) * 0.5f;
        return true;
    };
    glm::vec3 screen;
    glm::vec3 casing;
    if (!middle("bench_screen", screen) || !middle("bench_case", casing))
    {
        return false;
    }
    const glm::vec3 out = screen - casing;
    pose.position = ShipMap::ToWorld(screen);
    pose.rotation = glm::angleAxis(std::atan2(out.x, out.z), glm::vec3(0.0f, 1.0f, 0.0f));
    pose.position += pose.rotation * glm::vec3(0.0f, 0.0f, 0.012f);
    return true;
}

} // namespace

void PredationGame::BuildStands()
{
    MeshLibrary& meshes = m_app->GetMeshes();
    m_stands.resize(Kinds().size());
    for (size_t i = 0; i < m_stands.size(); ++i)
    {
        const Kind& kind = Kinds()[i];
        Stand& stand = m_stands[i];
        const std::string name = std::string("stand_") + kind.name;
        const bool bench = kind.module != nullptr;
        const float wide = bench ? kBenchWide : kStandWide;
        if (!stand.texture.IsValid())
        {
            stand.texture = m_app->GetTextures().CreateDynamic(ShipTerminal::kWide, ShipTerminal::kHigh, name.c_str());
        }
        stand.screen.SetArmoury(&m_armouryRules);
        stand.screen.SetYard(m_shipTerminal.Yard());
        stand.screen.SetNames([this](const std::string& key) { return StockName(key); });
        stand.screen.SetSearch({}, false);
        stand.screen.SetPages(kind.pages, kind.title);
        stand.view = {kind.pages.front(), 0, 0};
        stand.parts.clear();
        stand.shown = false;
        stand.dirty = true;
        // Where each part of it is, from the middle of its screen facing +z
        const auto add = [&](const char* part, const glm::vec3& at, bool about, const MeshData& mesh, const Material& material)
        {
            const std::string called = name + "_" + part;
            const Entity entity = m_scene.CreateMeshEntity(called, Transform{}, meshes.Upload(mesh, called), material);
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
            {
                renderer->visible = false;
                renderer->castsShadow = !about;
            }
            stand.parts.push_back({entity, at, about});
            return entity;
        };
        if (!bench)
        {
            // The counter it is set into, from the ground up
            const std::vector<PropKit::Part>& counter = PropKit::Find(name);
            for (size_t k = 0; k < counter.size(); ++k)
            {
                add(("counter_" + std::to_string(k)).c_str(), {0.0f, -kStandEye, 0.0f}, true, counter[k].mesh, FacilityMap::PartMaterial(counter[k].kind));
                if (MeshRenderer* renderer = m_scene.GetMeshRenderer(stand.parts.back().entity))
                {
                    renderer->castsShadow = counter[k].kind != FacilityMap::Piece::Kind::Glass;
                }
            }
            constexpr float kBoardWide = 1.02f;
            constexpr float kBoardHigh = 0.2f;
            KestrelStation::Sign sign;
            sign.lines = {kind.title};
            sign.width = kBoardWide - 0.04f;
            sign.height = kBoardHigh;
            ScreenCanvas canvas(490, 100);
            KestrelStation::Draw(canvas, sign);
            const TextureHandle letters = m_app->GetTextures().CreateDynamic(canvas.width, canvas.height, (name + "_sign").c_str());
            m_app->GetTextures().Update(letters, canvas.image);
            Material lit = Material::Diffuse(glm::vec3(1.0f), 0.5f);
            lit.baseColorTexture = letters;
            lit.emissive = glm::vec3(1.3f);
            lit.emissiveTextured = true;
            add("sign", {0.0f, High(wide) * 0.5f + 0.06f + kBoardHigh * 0.5f, 0.0f}, true, ScreenQuad(sign.width, sign.height), lit);
        }
        Material picture = Material::Diffuse(glm::vec3(1.0f), 0.35f);
        picture.baseColorTexture = stand.texture;
        picture.emissive = glm::vec3(1.1f);
        picture.emissiveTextured = true;
        MakeScreenGlass(picture);
        stand.face = add("screen", glm::vec3(0.0f), true, ScreenQuad(wide, High(wide)), picture);
        Interactable interactable;
        interactable.entity = stand.face;
        interactable.kind = InteractionKind::Device;
        interactable.payload = static_cast<int>(kind.device);
        interactable.verb = "Use";
        interactable.name = kind.name;
        interactable.focusOffset = glm::vec3(0.0f, bench ? 0.0f : -0.2f, 0.0f);
        interactable.range = 2.4f;
        interactable.enabled = false;
        m_interactions.Register(interactable);
    }
}

PredationGame::Stand* PredationGame::StandOf(MissionProps::Device device)
{
    for (size_t i = 0; i < m_stands.size(); ++i)
    {
        if (Kinds()[i].device == device)
        {
            return &m_stands[i];
        }
    }
    return nullptr;
}

const PredationGame::Stand* PredationGame::StandOf(MissionProps::Device device) const { return const_cast<PredationGame*>(this)->StandOf(device); }

bool PredationGame::StandUsable(MissionProps::Device device) const
{
    const Stand* stand = StandOf(device);
    return stand != nullptr && stand->shown;
}

bool PredationGame::StandView(MissionProps::Device device, glm::vec3& eye, glm::vec3& target) const
{
    const Stand* stand = StandOf(device);
    if (stand == nullptr || !stand->shown)
    {
        return false;
    }
    const float wide = Kinds()[static_cast<size_t>(stand - m_stands.data())].module != nullptr ? kBenchWide : kStandWide;
    target = stand->at.position;
    eye = stand->at.position + stand->at.rotation * glm::vec3(0.0f, 0.0f, kStandOff * wide);
    return true;
}

void PredationGame::PlaceStand(Stand& stand, bool here, const CinePose& at)
{
    if (stand.shown == here && (!here || (stand.at.position == at.position && stand.at.rotation == at.rotation)))
    {
        return;
    }
    stand.shown = here;
    stand.at = at;
    stand.dirty = true;
    for (const Stand::Part& part : stand.parts)
    {
        if (Transform* transform = m_scene.GetTransform(part.entity))
        {
            transform->position = at.position + at.rotation * part.at;
            transform->rotation = part.about ? ScreenTurn(at) : at.rotation;
        }
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(part.entity))
        {
            renderer->visible = here;
        }
    }
    m_interactions.SetEnabled(stand.face, here);
    PhysicsWorld& physics = m_app->GetPhysics();
    for (const BodyHandle body : stand.bodies)
    {
        physics.DestroyBody(body);
    }
    stand.bodies.clear();
    if (here && Kinds()[static_cast<size_t>(&stand - m_stands.data())].module == nullptr)
    {
        // Its counter, and the case the screen is in
        const std::pair<glm::vec3, glm::vec3> solids[]{{{0.375f, 0.49f - kStandEye, -0.35f}, {1.03f, 0.49f, 0.4f}}, {{0.0f, 0.1f, -0.05f}, {0.51f, 0.44f, 0.05f}}};
        for (const auto& [middle, half] : solids)
        {
            Transform where;
            where.position = at.position + at.rotation * middle;
            where.rotation = at.rotation;
            stand.bodies.push_back(physics.CreateBox(half, where, BodyMotion::Static));
        }
    }
}

void PredationGame::UpdateStands(float dt)
{
    if (m_stands.empty())
    {
        return;
    }
    // The outpost's, while the ship is down on its field
    const bool landed = m_campaignOpen && m_map == MapChoice::Ship && !OutpostHere().empty();
    const bool aboard = m_campaignOpen && m_map == MapChoice::Ship;
    const ShipHullLook& look = m_ship.Look();
    const std::string fitted = std::string(ShipMap::Kind().id) + ":" + [&] { std::string all; for (const std::string& module : look.modules) { all += module + "/"; } return all; }();
    const bool refitted = fitted != m_standsFor;
    m_standsFor = fitted;
    if (landed && (!m_standPlacesKnown || !(m_standPlacesLook == m_ship.Field())))
    {
        const FieldLook& field = m_ship.Field();
        m_standPlaces = Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth)->stands;
        m_standPlacesLook = field;
        m_standPlacesKnown = true;
        for (const Outpost::StandPlace& place : m_standPlaces)
        {
            const glm::vec3 at = ShipMap::ToWorld(place.foot);
            PRED_LOG_DEBUG(Gameplay, "An outpost's stand at {:.1f} {:.1f} {:.1f}, facing {:.0f}", at.x, at.y, at.z, place.yaw);
        }
    }
    const bool yard = ShipyardHere();
    if (landed && yard != m_standsYard)
    {
        // At a station the workshop has nothing for the ship
        m_standsYard = yard;
        Stand& workshop = m_stands[0];
        std::vector<Page> pages = Kinds()[0].pages;
        if (!yard)
        {
            std::erase(pages, Page::Refit);
        }
        workshop.view = {pages.front(), 0, 0};
        workshop.screen.SetPages(std::move(pages), Kinds()[0].title);
        workshop.dirty = true;
    }
    for (size_t i = 0; i < m_stands.size(); ++i)
    {
        const Kind& kind = Kinds()[i];
        Stand& stand = m_stands[i];
        if (kind.module == nullptr)
        {
            const bool here = landed && (yard || kind.stand != Outpost::Stand::Shipyard);
            CinePose at;
            const Outpost::StandPlace place = m_standPlaces[static_cast<size_t>(kind.stand)];
            at.position = ShipMap::ToWorld(place.foot + glm::vec3(0.0f, kStandEye, 0.0f));
            at.rotation = glm::angleAxis(glm::radians(place.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            PlaceStand(stand, here, here ? at : stand.at);
        }
        else
        {
            if (refitted)
            {
                stand.fitted = BenchPlace(look, kind.module, stand.bench);
            }
            PlaceStand(stand, aboard && stand.fitted, stand.bench);
        }
        stand.redrawIn -= dt;
        const bool mine = m_device == kind.device;
        const bool used = mine || m_deviceUsers[static_cast<size_t>(kind.device)] != 0;
        if (mine != stand.mine || used != stand.used)
        {
            stand.mine = mine;
            stand.used = used;
            stand.dirty = true;
        }
        if (!stand.shown || glm::distance(m_renderEye, stand.at.position) > 25.0f || (!stand.dirty && (!used || stand.redrawIn > 0.0f)) || !ScreensTurn())
        {
            continue;
        }
        stand.dirty = false;
        ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
        if (!used)
        {
            stand.screen.DrawIdle(canvas);
            m_app->GetTextures().Update(stand.texture, canvas.image);
            continue;
        }
        std::vector<std::string> samples;
        for (const ResourceDef& def : m_resourceRules.All())
        {
            if (def.salvage <= 0.0f)
            {
                samples.push_back(def.key);
            }
        }
        stand.screen.SetSamples(std::move(samples));
        stand.view = stand.screen.Clamped(m_campaign, stand.view);
        const bool pointing = mine && !m_deviceLeaving;
        ShipTerminal::Words words = TerminalWords();
        words.canSell = [this] { return CanSellCargo(); };
        // A colour just picked shown before the crew's own has it
        if (stand.preview >= 0 && m_orderClock - stand.previewAt < 1.5f)
        {
            CampaignState shown = m_campaign;
            ShipTerminal::PutPaint(shown.colors, stand.preview);
            stand.screen.Draw(canvas, shown, stand.view, words, pointing ? stand.hover.x : -1, pointing ? stand.hover.y : -1);
            stand.redrawIn = 0.1f;
            m_app->GetTextures().Update(stand.texture, canvas.image);
            continue;
        }
        stand.screen.Draw(canvas, m_campaign, stand.view, words, pointing ? stand.hover.x : -1, pointing ? stand.hover.y : -1);
        // Often while somebody works at it, what it shows turning
        stand.redrawIn = stand.screen.PictureComing() ? 0.0f : stand.screen.Moving() ? 1.0f / 40.0f : 0.3f;
        m_app->GetTextures().Update(stand.texture, canvas.image);
    }
}

void PredationGame::DirtyStands()
{
    for (Stand& stand : m_stands)
    {
        stand.hover = {-1, -1};
        stand.dirty = true;
    }
}

void PredationGame::StandPointer(MissionProps::Device device, const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel)
{
    Stand* stand = StandOf(device);
    if (stand == nullptr)
    {
        return;
    }
    const float wide = Kinds()[static_cast<size_t>(stand - m_stands.data())].module != nullptr ? kBenchWide : kStandWide;
    const glm::vec3 out = ScreenTurn(stand->at) * glm::vec3(0.0f, 0.0f, -1.0f);
    const float facing = glm::dot(direction, out);
    glm::ivec2 hover{-1, -1};
    if (facing < -1e-4f)
    {
        const float along = glm::dot(stand->at.position - eye, out) / facing;
        const glm::vec3 local = glm::inverse(ScreenTurn(stand->at)) * (eye + direction * along - stand->at.position);
        const float u = (wide * 0.5f - local.x) / wide;
        const float v = (High(wide) * 0.5f - local.y) / High(wide);
        if (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f)
        {
            hover = {static_cast<int>(u * static_cast<float>(ShipTerminal::kWide)), static_cast<int>(v * static_cast<float>(ShipTerminal::kHigh))};
        }
    }
    if (hover != stand->hover)
    {
        stand->hover = hover;
        stand->dirty = true;
    }
    if (DragScreenBar(stand->screen, hover, clicked))
    {
        if (hover.y >= 0)
        {
            PressStand(device, stand->screen.DragBar(hover.y));
        }
        return;
    }
    const ShipTerminal::Press under = hover.x >= 0 ? stand->screen.Hit(hover.x, hover.y) : ShipTerminal::Press{};
    // The wheel follows the pointer while it is held down
    const bool held = under.kind == ShipTerminal::Press::Kind::Paint && m_app->GetInput().IsActionDown("fire");
    if ((held || clicked) && under.kind == ShipTerminal::Press::Kind::Paint && under.value != stand->preview)
    {
        stand->preview = under.value;
        stand->previewAt = m_orderClock;
        stand->dirty = true;
    }
    const bool dragged = held && under.value != stand->painted && m_orderClock - stand->paintedAt > 0.08f;
    if (clicked || dragged)
    {
        if (under.kind == ShipTerminal::Press::Kind::Paint)
        {
            stand->painted = under.value;
            stand->paintedAt = m_orderClock;
        }
        PressStand(device, under);
    }
    // Let go between sends: the last colour pointed at goes too
    else if (!held && stand->preview >= 0 && stand->preview != stand->painted && m_orderClock - stand->previewAt < 1.0f)
    {
        stand->painted = stand->preview;
        stand->paintedAt = m_orderClock;
        PressStand(device, {ShipTerminal::Press::Kind::Paint, stand->preview});
    }
    if (std::abs(wheel) > 0.01f)
    {
        PressStand(device, stand->screen.WheelPress(m_campaign, stand->view, hover.y, wheel > 0.0f));
    }
}

bool PredationGame::DragScreenBar(ShipTerminal& screen, const glm::ivec2& hover, bool clicked)
{
    if (!m_app->GetInput().IsActionDown("fire"))
    {
        m_barHeld = false;
    }
    if (clicked && hover.x >= 0 && screen.GrabBar(hover.x, hover.y))
    {
        m_barHeld = true;
    }
    return m_barHeld;
}

void PredationGame::PressStand(MissionProps::Device device, const ShipTerminal::Press& press)
{
    Stand* stand = StandOf(device);
    if (stand == nullptr || press.kind == ShipTerminal::Press::Kind::None)
    {
        return;
    }
    if (m_searching != (press.kind == ShipTerminal::Press::Kind::Search))
    {
        m_searching = !m_searching;
        std::snprintf(m_searchText.data(), m_searchText.size(), "%s", stand->screen.Search().c_str());
        stand->screen.SetSearch(stand->screen.Search(), m_searching);
        stand->dirty = true;
    }
    if (press.kind == ShipTerminal::Press::Kind::Search)
    {
        return;
    }
    stand->pressedAt = m_orderClock;
    const ShipTerminal::View was = stand->view;
    stand->view = stand->screen.Clamped(m_campaign, PressScreen(stand->view, press));
    stand->dirty = true;
    // For the rest of the crew to see it
    if (!(stand->view == was))
    {
        ShareStand(static_cast<size_t>(stand - m_stands.data()));
    }
}

void PredationGame::ShareStand(size_t which)
{
    if (m_sessionMode == SessionMode::Host)
    {
        BroadcastStand(which);
    }
    else if (m_sessionMode != SessionMode::Offline)
    {
        AskCampaign(CampaignAction::StandView, static_cast<int>(which), PackView(m_stands[which].view), m_stands[which].screen.Search());
    }
}

void PredationGame::TypeSearch()
{
    if (!m_searching)
    {
        return;
    }
    Stand* stand = StandOf(m_device);
    bool done = stand == nullptr || m_deviceLeaving || m_paused || m_app->IsConsoleOpen();
    if (!done)
    {
        // The field itself is out of sight: what is typed shows on the stand's own screen
        ImGui::SetNextWindowPos({-400.0f, -400.0f});
        ImGui::SetNextWindowSize({200.0f, 60.0f});
        ImGui::Begin("##stores_search", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
        if (!ImGui::IsAnyItemActive())
        {
            ImGui::SetKeyboardFocusHere();
        }
        done = ImGui::InputText("##text", m_searchText.data(), m_searchText.size(), ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsKeyPressed(ImGuiKey_Escape);
        ImGui::End();
        if (stand->screen.Search() != m_searchText.data())
        {
            stand->screen.SetSearch(m_searchText.data(), true);
            stand->view = stand->screen.Clamped(m_campaign, {stand->view.page, 0, 0});
            stand->dirty = true;
            ShareStand(static_cast<size_t>(stand - m_stands.data()));
        }
    }
    if (done)
    {
        m_searching = false;
        for (Stand& each : m_stands)
        {
            each.screen.SetSearch(each.screen.Search(), false);
            each.dirty = true;
        }
    }
}

ShipTerminal::View PredationGame::PressScreen(ShipTerminal::View view, const ShipTerminal::Press& press)
{
    using Kind = ShipTerminal::Press::Kind;
    switch (press.kind)
    {
    case Kind::None:
    case Kind::Search: return view;
    case Kind::Page: view = {static_cast<ShipTerminal::Page>(press.value), 0, 0}; break;
    case Kind::Scroll: view.scroll = press.value; return view;
    case Kind::Amount: view.count = press.value; break;
    case Kind::Select:
        view.count = 1;
        view.selected = press.value;
        if (view.page != ShipTerminal::Page::Fitting) // Its scroll is the module picked
        {
            view.scroll = std::clamp(view.scroll, view.selected - ShipTerminal::kRows + 1, view.selected);
        }
        break;
    case Kind::Accept: AskCampaign(CampaignAction::AcceptContract, press.value); break;
    case Kind::GiveUp: AskCampaign(CampaignAction::GiveUpContract, press.value); break;
    case Kind::Sell: AskCampaign(CampaignAction::SellCargo, 0); break;
    case Kind::Buy: AskCampaign(CampaignAction::BuyGood, press.value, view.count); break;
    case Kind::Fit: AskCampaign(CampaignAction::FitUpgrade, press.value); break;
    case Kind::BuySuit: AskCampaign(CampaignAction::BuySuit, press.value); break;
    case Kind::BuyGun: AskCampaign(CampaignAction::BuyGun, press.value); break;
    case Kind::Study: AskCampaign(CampaignAction::StudySample, press.value); break;
    case Kind::Make: AskCampaign(CampaignAction::MakeSupply, press.value); break;
    case Kind::TakeShip: AskCampaign(CampaignAction::TakeShip, press.value); break;
    case Kind::Module: view.scroll = press.value; break;
    case Kind::BuyModule: AskCampaign(CampaignAction::BuyModule, press.value); break;
    case Kind::Install:
        AskCampaign(CampaignAction::InstallModule, press.value / ShipTerminal::kModuleStride, press.value % ShipTerminal::kModuleStride);
        break;
    case Kind::Remove: AskCampaign(CampaignAction::RemoveModule, press.value); break;
    case Kind::Paint: AskCampaign(CampaignAction::PaintShip, ShipTerminal::PaintedPart(press.value), press.value & 0xFFFFFF); return view;
    case Kind::PaintDefault:
    {
        CampaignState::Colors first;
        AskCampaign(CampaignAction::PaintShip, ShipTerminal::kPattern, first.pattern);
        for (int part = 0; part < ShipTerminal::kPainted; ++part)
        {
            AskCampaign(CampaignAction::PaintShip, part, ShipTerminal::PaintPress(part, ShipTerminal::PaintOf(first, part)) & 0xFFFFFF);
        }
        PlayUiTick("UI/click", 0.3f, 1.3f);
        return view;
    }
    }
    if (press.kind == Kind::Select || press.kind == Kind::Module || press.kind == Kind::Amount)
    {
        PlayUiTick("UI/click", 0.3f, 1.3f);
        return view;
    }
    PlayNamed("UI/confirm", m_renderEye, 0.45f, press.kind == Kind::Accept ? 1.0f : 1.25f, false);
    return view;
}

void PredationGame::PlayUiTick(const char* name, float gain, float pitch)
{
    const float now = static_cast<float>(m_time);
    if (now - m_uiTickAt < 0.09f && now >= m_uiTickAt)
    {
        return;
    }
    m_uiTickAt = now;
    PlayNamed(name, m_renderEye, gain, pitch, false);
}

} // namespace pred
