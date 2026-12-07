#include "Game/Mission/MissionProps.h"

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/World/Lettering.h"
#include "Game/World/ScreenCanvas.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <utility>

namespace pred
{
namespace
{

const Material kTerminalMaterial = Material::Diffuse({0.16f, 0.17f, 0.18f}, 0.6f);
const Material kPanelMaterial = Material::Metal({0.34f, 0.36f, 0.33f}, 0.5f);
const Material kGlassMaterial = Material::Diffuse({0.03f, 0.035f, 0.04f}, 0.25f);
const Material kPlasticMaterial = Material::Diffuse({0.78f, 0.76f, 0.7f}, 0.55f);
const Material kLeverMaterial = Material::Diffuse({0.05f, 0.05f, 0.055f}, 0.45f);
const Material kRedMaterial = Material::Diffuse({0.62f, 0.07f, 0.04f}, 0.45f);
const Material kYellowMaterial = Material::Diffuse({0.78f, 0.62f, 0.08f}, 0.45f);
const Material kSteelMaterial = Material::Metal({0.62f, 0.62f, 0.64f}, 0.3f);
const Material kCaseMaterial = Material::Diffuse({0.2f, 0.23f, 0.15f}, 0.7f); // a field case's olive paint
const Material kBoxMaterial = Material::Metal({0.16f, 0.2f, 0.25f}, 0.45f); // a supply box's blue-grey enamel
const Material kEnterMaterial = Material::Diffuse({0.06f, 0.3f, 0.12f}, 0.45f); // a keypad's enter key

const glm::quat kNoTurn{1.0f, 0.0f, 0.0f, 0.0f};

// The board (its own frame: its front out from the wall along -z, the viewer's left +x). Its breakers' middles across it.
constexpr float kBreakerPitch = 0.085f;
constexpr float kBreakerRow = -0.02f;
constexpr float kMainRow = 0.24f;
float BreakerX(int i)
{
    return (2.5f - static_cast<float>(i)) * kBreakerPitch;
}
// The terminal's screen, and a station's switches under it.
constexpr glm::vec2 kScreen{0.44f, 0.26f};
constexpr int kScreenWide = 256;
constexpr int kScreenHigh = 152;
constexpr float kSwitchRow = -0.155f;
float ConsoleX(int k)
{
    return 0.14f - 0.14f * static_cast<float>(k);
}
// The transmitter: its case below the lid (its top this high over the middle), and the panel under the lid.
constexpr float kCaseTop = 0.115f;
constexpr glm::vec2 kCasePanel{0.64f, 0.44f};
constexpr glm::vec3 kSenderAt{0.14f, kCaseTop, -0.06f};
constexpr glm::vec3 kPowerAt{-0.14f, kCaseTop, -0.06f};

const char* const kSystemLabels[MissionRules::kConsoleSystems] = {"1 SCRUBBERS", "2 PUMPS", "3 FANS"};

// A secured terminal's keypad, on the bench at the terminal's right hand (in the terminal's frame): its case tilted towards
// whoever stands at it, and its keys on the case's top in a telephone's rows -- 1 2 3 at the back, then clear, 0, enter.
constexpr glm::vec3 kPadAt{-0.43f, -0.168f, -0.1f};
constexpr float kPadTilt = -0.26f;
constexpr glm::vec3 kPadSize{0.16f, 0.04f, 0.2f};
constexpr float kKeyPitchX = 0.044f;
constexpr float kKeyPitchZ = 0.04f;
// Where a key is on the case's top (its frame: tilted with it), and what is printed on it.
glm::vec3 KeyAt(int key)
{
    int row = 3;
    int column = 1;
    if (key >= 1 && key <= 9)
    {
        row = (key - 1) / 3;
        column = (key - 1) % 3;
    }
    else if (key == MissionRules::kKeyClear)
    {
        column = 0;
    }
    else if (key == MissionRules::kKeyEnter)
    {
        column = 2;
    }
    return {(1.0f - static_cast<float>(column)) * kKeyPitchX, kPadSize.y * 0.5f + 0.006f, (1.5f - static_cast<float>(row)) * kKeyPitchZ - 0.012f};
}
const char* KeyLabel(int key)
{
    static const char* const figures[10] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    return key == MissionRules::kKeyClear ? "CLR" : key == MissionRules::kKeyEnter ? "ENT" : figures[key];
}
// A faulted terminal's supply box (its own frame: its front out from the wall along -z, the viewer's left +x). Its cover over the
// top of it, hinged on its left; under the cover the fuse holders on their rail; along the bottom, the isolator.
constexpr glm::vec3 kCoverSize{0.35f, 0.37f, 0.012f};
constexpr float kCoverMiddle = 0.07f; // (its middle, up the box)
constexpr float kCoverFront = -0.056f;
constexpr float kFuseRow = 0.04f;
constexpr float kFusePitch = 0.066f;
float FuseX(int f)
{
    return (1.5f - static_cast<float>(f)) * kFusePitch;
}
const char* const kFuseLabels[MissionSpec::kFuses] = {"SUPPLY", "SCREEN", "STORE", "LINK"};

void SetVisible(Scene& scene, Entity entity, bool visible)
{
    if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
    {
        renderer->visible = visible;
    }
}

// Lettering (made facing -z) laid on a thing's top, to be read from its -z side.
const glm::mat4 kLaidFlat = glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));

glm::quat ThingTurn(float yaw)
{
    // As a thing is turned: its own -z out to (-sin, 0, -cos).
    return glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
}

void SetGlow(Scene& scene, Entity entity, const glm::vec3& glow)
{
    if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
    {
        renderer->material.emissive = glow;
    }
}

void Offer(InteractionSystem& interactions, Entity entity, bool enabled, const char* verb, const char* name)
{
    if (Interactable* interactable = interactions.Find(entity))
    {
        interactable->enabled = enabled;
        if (interactable->verb != verb)
        {
            interactable->verb = verb;
        }
        if (interactable->name != name)
        {
            interactable->name = name;
        }
    }
}

// Boxes, each its size and its middle, made into one mesh.
MeshData Boxes(std::initializer_list<std::pair<glm::vec3, glm::vec3>> boxes)
{
    MeshData mesh;
    for (const auto& [size, middle] : boxes)
    {
        mesh.Append(Primitives::Box(size), glm::translate(glm::mat4(1.0f), middle));
    }
    return mesh;
}

// A flat picture, `w` by `h`, to be seen from -z (a screen, a plate on a wall): the top of its picture up, its left the viewer's.
MeshData FrontQuad(float w, float h)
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

// The same lying flat, face up, to be read standing at its -z side: the top of its picture away from the reader.
MeshData TopQuad(float w, float d)
{
    MeshData mesh;
    const glm::vec3 normal{0.0f, 1.0f, 0.0f};
    mesh.vertices.push_back(MeshVertex{{w * 0.5f, 0.0f, d * 0.5f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-w * 0.5f, 0.0f, d * 0.5f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-w * 0.5f, 0.0f, -d * 0.5f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{w * 0.5f, 0.0f, -d * 0.5f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2};
    return mesh;
}

// A picture on something: lit by the room (a label), or glowing as well (a screen: `glow` times its picture).
Material Pictured(TextureHandle texture, float glow)
{
    Material material = Material::Diffuse(glm::vec3(1.0f), 0.4f);
    material.baseColorTexture = texture;
    material.emissive = glm::vec3(glow);
    material.emissiveTextured = true;
    return material;
}

// Text centred on `x`.
void Centred(ScreenCanvas& canvas, int x, int y, const char* text, Rgb colour, int scale)
{
    canvas.Text(x - canvas.TextWidth(text, scale) / 2, y, text, colour, scale);
}

// The board's plate, behind its switches: what each is, as such boards are labelled.
void DrawBoardPlate(ScreenCanvas& canvas, const glm::vec2& size)
{
    const auto u = [&](float x) { return static_cast<int>((size.x * 0.5f - x) / size.x * static_cast<float>(canvas.width)); };
    const auto v = [&](float y) { return static_cast<int>((size.y * 0.5f - y) / size.y * static_cast<float>(canvas.height)); };
    const Rgb ink{232, 232, 224};
    const Rgb faint{150, 154, 150};
    canvas.Clear({62, 66, 64});
    Centred(canvas, canvas.width / 2, 6, "BOARD DB-1", ink, 2);
    canvas.Line(8.0f, 24.0f, static_cast<float>(canvas.width - 8), 24.0f, faint);
    Centred(canvas, u(0.0f), v(kMainRow - 0.1f), "MAIN", ink, 2);
    canvas.Text(u(-0.075f), v(kMainRow + 0.05f), "ON", faint, 1);
    canvas.Text(u(-0.075f), v(kMainRow - 0.04f), "OFF", faint, 1);
    Centred(canvas, u(-0.2f), v(kMainRow - 0.0f), "SUPPLY", faint, 1);
    for (int i = 0; i < MissionSpec::kBoardBreakers; ++i)
    {
        const char digit[2] = {static_cast<char>('1' + i), 0};
        Centred(canvas, u(BreakerX(i)), v(kBreakerRow - 0.085f), digit, ink, 2);
    }
    // The warning along its foot.
    canvas.Fill(0.0f, static_cast<float>(v(-0.27f)), static_cast<float>(canvas.width), static_cast<float>(v(-0.33f)), {214, 170, 28});
    Centred(canvas, canvas.width / 2, v(-0.27f) + 7, "ISOLATE BEFORE WORK", {20, 18, 10}, 1);
}

// The transmitter's panel, under its lid.
void DrawCasePanel(ScreenCanvas& canvas)
{
    const auto u = [&](float x) { return static_cast<int>((kCasePanel.x * 0.5f - x) / kCasePanel.x * static_cast<float>(canvas.width)); };
    const auto v = [&](float z) { return static_cast<int>((kCasePanel.y * 0.5f - z) / kCasePanel.y * static_cast<float>(canvas.height)); };
    const Rgb ink{226, 226, 214};
    const Rgb faint{140, 144, 136};
    canvas.Clear({36, 39, 34});
    canvas.Box(3.0f, 3.0f, static_cast<float>(canvas.width - 4), static_cast<float>(canvas.height - 4), faint);
    const std::pair<float, const char*> labels[] = {{kSenderAt.x, "TRANSMIT"}, {kPowerAt.x, "POWER"}};
    for (const auto& [x, label] : labels)
    {
        Centred(canvas, u(x), 30, label, ink, 2);
        Centred(canvas, u(x), v(kSenderAt.z + 0.05f) - 9, "ON", faint, 1);
        Centred(canvas, u(x), v(kSenderAt.z - 0.05f) + 3, "OFF", faint, 1);
    }
    Centred(canvas, canvas.width / 2, canvas.height - 18, "SHUT DOWN: TRANSMIT OFF, THEN POWER", {232, 190, 60}, 1);
}

} // namespace

Entity MissionProps::Part(Scene& scene, const char* name, MeshHandle mesh, const Material& material, const glm::vec3& at, const glm::quat& turn,
                          const glm::vec3& local, bool shadow)
{
    Transform transform;
    transform.position = at + turn * local;
    transform.rotation = turn;
    const Entity entity = scene.CreateMeshEntity(name, transform, mesh, material);
    if (!shadow)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->castsShadow = false;
        }
    }
    m_parts.push_back(entity);
    return entity;
}

MissionProps::Moving MissionProps::Mover(Scene& scene, const char* name, MeshHandle mesh, const Material& material, const glm::vec3& at,
                                         const glm::quat& turn, const glm::vec3& pivot, const glm::vec3& axis, float off, float on, float speed)
{
    Moving part;
    part.entity = Part(scene, name, mesh, material, at, turn, pivot);
    part.at = at;
    part.turn = turn;
    part.pivot = pivot;
    part.axis = axis;
    part.off = off;
    part.on = on;
    part.speed = speed;
    return part;
}

void MissionProps::Swing(Scene& scene, Moving& part, bool on, float dt)
{
    SwingTo(scene, part, on ? 1.0f : 0.0f, dt);
}

void MissionProps::SwingTo(Scene& scene, Moving& part, float target, float dt)
{
    if (!part.entity.IsValid())
    {
        return;
    }
    const float was = part.t;
    part.t = part.t < 0.0f ? target : (part.t < target ? std::min(part.t + dt * part.speed, target) : std::max(part.t - dt * part.speed, target));
    if (part.t == was)
    {
        return;
    }
    // Eased at both ends, as a hand moves a thing -- a switch's lever snapping over is quick enough not to show it.
    const float eased = part.t * part.t * (3.0f - 2.0f * part.t);
    if (Transform* transform = scene.GetTransform(part.entity))
    {
        transform->rotation = part.turn * glm::angleAxis(part.off + (part.on - part.off) * eased, part.axis);
        transform->position = part.at + part.turn * part.pivot;
    }
}

void MissionProps::Control(InteractionSystem& interactions, Entity entity, InteractionKind kind, int payload, const glm::vec3& focus, float range,
                           bool closeUp)
{
    Interactable interactable;
    interactable.entity = entity;
    interactable.kind = kind;
    interactable.payload = payload;
    interactable.focusOffset = focus;
    interactable.range = range;
    interactable.enabled = false;
    interactable.closeUp = closeUp;
    interactions.Register(interactable);
    m_controls.push_back(entity);
}

BodyHandle MissionProps::Collider(PhysicsWorld& physics, const glm::vec3& size, const glm::vec3& at, const glm::quat& turn)
{
    Transform transform;
    transform.position = at;
    transform.rotation = turn;
    const BodyHandle body = physics.CreateBox(size * 0.5f, transform, BodyMotion::Static);
    m_colliders.push_back(body);
    return body;
}

void MissionProps::Build(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                         const SitePlan& site, const MissionPlan& plan, const VehicleProp& shuttle)
{
    Clear(scene, physics, interactions);
    m_kind = plan.kind;
    m_lastTime = -1.0f;

    // (Where something brought for the work is left: on the cabin's right-hand bench, at the back.)
    if (shuttle.Built())
    {
        m_benchSpot = shuttle.Home().Apply({1.55f, 0.7f + 0.45f + 0.17f, 0.56f});
        m_benchTurn = shuttle.Home().rotation;
    }
    if (plan.AtRack()) // (the data in a server rack: its drive bay)
    {
        BuildRack(scene, meshes, interactions, plan);
    }
    else if (plan.building >= 0) // (a terminal: the download's, or a station's console; a survey and a signal have markers instead)
    {
        BuildTerminal(scene, meshes, textures, physics, interactions, plan);
    }
    m_secured = plan.Secured() && m_terminal.body.IsValid();
    if (m_secured)
    {
        BuildKeypad(scene, meshes, physics, interactions, site, plan);
    }
    if (plan.Faulted() && m_terminal.body.IsValid())
    {
        BuildFuseBox(scene, meshes, physics, interactions, plan);
    }
    if (plan.chain)
    {
        BuildPlant(scene, meshes, textures, physics, interactions, plan);
    }
    if (plan.feedCut)
    {
        BuildCabinet(scene, meshes, physics, interactions, plan);
    }

    // The breaker board of the building whose power is out, to be worked. (No shut boxes on the others' walls any more: one that could
    // not be opened looked like the old breakers left behind -- you, 2026-11-23; FIX 716.)
    if (plan.powerOut && plan.building >= 0 && plan.building < static_cast<int>(site.buildings.size()))
    {
        glm::vec3 at;
        float yaw = 0.0f;
        if (BreakerPanel(site.buildings[static_cast<size_t>(plan.building)], at, yaw))
        {
            BuildBoard(scene, meshes, textures, physics, interactions, at, yaw);
        }
    }

    // A survey's markers (Phase 6): a flag at each of its points, the markers to be planted there, and their crate in the shuttle.
    if (plan.kind == MissionPlan::Kind::Survey)
    {
        BuildMarkers(scene, meshes, interactions, plan);
        BuildCrate(scene, meshes, physics, shuttle, std::min<size_t>(plan.markers.size(), MissionSpec::kMaxMarkers));
    }
    // A beacon's place and its parts' crate; samples' outcrops.
    if (plan.kind == MissionPlan::Kind::Beacon && !plan.markers.empty())
    {
        BuildBeacon(scene, meshes, textures, interactions, plan);
        BuildCrate(scene, meshes, physics, shuttle, MissionSpec::kBeaconParts);
    }
    if (plan.kind == MissionPlan::Kind::Samples)
    {
        BuildOutcrops(scene, meshes, physics, interactions, plan, shuttle);
    }
    // A signal's transmitter.
    if (plan.AtTransmitter() && !plan.markers.empty())
    {
        BuildTransmitter(scene, meshes, textures, physics, interactions, plan.markers.front(), plan.seed);
    }

    // The shuttle's console, at the front of its cabin, to press.
    m_console = shuttle.Part("console");
    m_consoleScreen = shuttle.Part("fx_console_screen");
    if (plan.Valid() && m_console.IsValid())
    {
        Interactable interactable;
        interactable.entity = m_console;
        interactable.kind = InteractionKind::Launch;
        interactable.focusOffset = glm::vec3(0.0f, 0.475f, 0.0f);
        interactable.range = 2.2f;
        interactions.Register(interactable);
    }
    else
    {
        m_console = Entity{};
    }
}

void MissionProps::BuildBoard(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                              const glm::vec3& at, float yaw)
{
    const glm::vec3 size = MissionSpec::kBreakerSize;
    const glm::quat turn = ThingTurn(yaw);
    const float front = -size.z * 0.5f;
    const float back = size.z * 0.5f - 0.01f; // the face of its back plate, inside
    // Its box, open at the front: the back plate, its sides, its top and its foot.
    const MeshHandle boxMesh = meshes.Upload(Boxes({{{size.x, size.y, 0.01f}, {0.0f, 0.0f, size.z * 0.5f - 0.005f}},
                                                    {{0.012f, size.y, size.z - 0.01f}, {size.x * 0.5f - 0.006f, 0.0f, -0.005f}},
                                                    {{0.012f, size.y, size.z - 0.01f}, {-size.x * 0.5f + 0.006f, 0.0f, -0.005f}},
                                                    {{size.x - 0.024f, 0.012f, size.z - 0.01f}, {0.0f, size.y * 0.5f - 0.006f, -0.005f}},
                                                    {{size.x - 0.024f, 0.012f, size.z - 0.01f}, {0.0f, -size.y * 0.5f + 0.006f, -0.005f}}}),
                                             "mission_board_box");
    m_board.box = Part(scene, "mission_board", boxMesh, kPanelMaterial, at, turn, glm::vec3(0.0f));
    m_board.at = at;
    m_board.turn = turn;
    Control(interactions, m_board.box, InteractionKind::Device, static_cast<int>(Device::Board), {0.0f, 0.0f, front}, 2.2f);
    Collider(physics, size, at, turn);

    // The plate its switches are on, labelled.
    const glm::vec2 plate{size.x - 0.04f, size.y - 0.04f};
    if (!m_boardTexture.IsValid() && textures != nullptr)
    {
        ScreenCanvas canvas(192, 260);
        DrawBoardPlate(canvas, plate);
        m_boardTexture = textures->CreateDynamic(canvas.width, canvas.height, "mission_board_plate");
        textures->Update(m_boardTexture, canvas.image);
    }
    Material plateMaterial = Pictured(m_boardTexture, 0.0f);
    plateMaterial.emissiveTextured = false;
    Part(scene, "mission_board_plate", meshes.Upload(FrontQuad(plate.x, plate.y), "mission_board_plate"), plateMaterial, at, turn,
         {0.0f, 0.0f, back - 0.002f}, false);

    // The main switch: a red handle on its block, up for on and down for off.
    const glm::vec3 mainBlock{0.12f, 0.15f, 0.04f};
    const MeshHandle mainBlockMesh = meshes.Upload(Primitives::Box(mainBlock), "mission_board_main");
    const MeshHandle mainLeverMesh =
        meshes.Upload(Boxes({{{0.022f, 0.075f, 0.022f}, {0.0f, 0.0375f, 0.0f}}, {{0.07f, 0.024f, 0.03f}, {0.0f, 0.075f, 0.0f}}}), "mission_board_main_lever");
    m_board.mainBase = Part(scene, "mission_board_main", mainBlockMesh, kLeverMaterial, at, turn, {0.0f, kMainRow, back - mainBlock.z * 0.5f});
    m_board.main = Mover(scene, "mission_board_main_lever", mainLeverMesh, kRedMaterial, at, turn, {0.0f, kMainRow, back - mainBlock.z},
                         {1.0f, 0.0f, 0.0f}, -2.69f, -0.45f, 6.0f);
    Control(interactions, m_board.mainBase, InteractionKind::Breaker, MissionRules::kBoardMain, {0.0f, 0.0f, -0.05f}, 1.9f, true);
    const MeshHandle lampMesh = meshes.Upload(Primitives::Box({0.024f, 0.024f, 0.01f}), "mission_board_lamp");
    m_board.mainLamp = Part(scene, "mission_board_lamp", lampMesh, kGlassMaterial, at, turn, {-0.2f, kMainRow + 0.03f, back - 0.006f}, false);

    // The breakers: six in a row, each a lever up for on, and a lamp over it lit while its circuit is live.
    const glm::vec3 breaker{0.06f, 0.13f, 0.045f};
    const MeshHandle breakerMesh = meshes.Upload(Primitives::Box(breaker), "mission_board_breaker");
    const MeshHandle leverMesh = meshes.Upload(Boxes({{{0.02f, 0.038f, 0.016f}, {0.0f, 0.019f, 0.0f}}}), "mission_board_breaker_lever");
    const MeshHandle ledMesh = meshes.Upload(Primitives::Box({0.012f, 0.012f, 0.008f}), "mission_board_led");
    for (int i = 0; i < MissionSpec::kBoardBreakers; ++i)
    {
        const size_t s = static_cast<size_t>(i);
        const float x = BreakerX(i);
        m_board.breakers[s] = Part(scene, "mission_board_breaker", breakerMesh, kPlasticMaterial, at, turn, {x, kBreakerRow, back - breaker.z * 0.5f});
        m_board.levers[s] = Mover(scene, "mission_board_breaker_lever", leverMesh, kLeverMaterial, at, turn, {x, kBreakerRow, back - breaker.z},
                                  {1.0f, 0.0f, 0.0f}, -2.59f, -0.55f, 11.0f);
        m_board.leds[s] = Part(scene, "mission_board_led", ledMesh, kGlassMaterial, at, turn, {x, kBreakerRow + 0.09f, back - 0.004f}, false);
        Control(interactions, m_board.breakers[s], InteractionKind::Breaker, MissionRules::kBoardBreaker + i, {0.0f, 0.0f, -0.03f}, 1.9f, true);
    }

    // Its door, hung on the viewer's left and swung out toward them, its handle at the other edge.
    const MeshHandle doorMesh = meshes.Upload(Boxes({{{size.x, size.y, 0.016f}, {-size.x * 0.5f, 0.0f, 0.0f}},
                                                     {{0.022f, 0.11f, 0.03f}, {-size.x + 0.06f, 0.0f, -0.023f}}}),
                                              "mission_board_door");
    m_board.door = Mover(scene, "mission_board_door", doorMesh, kPanelMaterial, at, turn, {size.x * 0.5f, 0.0f, front - 0.008f},
                         {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 1.7f);
    Control(interactions, m_board.door.entity, InteractionKind::Breaker, MissionRules::kBoardDoor, {-size.x * 0.75f, 0.0f, -0.02f}, 2.2f, true);
    m_board.built = true;
}

void MissionProps::BuildTerminal(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                                 const MissionPlan& plan)
{
    const glm::vec3 size = MissionSpec::kTerminalSize;
    const glm::quat turn = ThingTurn(plan.terminalYaw);
    const MeshHandle terminalMesh = meshes.Upload(Primitives::Box(size), "mission_terminal");
    m_terminal.body = Part(scene, "mission_terminal", terminalMesh, kTerminalMaterial, plan.terminal, turn, glm::vec3(0.0f));
    Collider(physics, size, plan.terminal, turn);

    // Its screen, drawn into as the mission goes.
    if (!m_screenTexture.IsValid() && textures != nullptr)
    {
        m_screenTexture = textures->CreateDynamic(kScreenWide, kScreenHigh, "mission_terminal_screen");
    }
    m_terminal.screen = Part(scene, "mission_terminal_screen", meshes.Upload(FrontQuad(kScreen.x, kScreen.y), "mission_terminal_screen_quad"),
                             Pictured(m_screenTexture, 0.0f), plan.terminal, turn, {0.0f, 0.045f, -(size.z * 0.5f + 0.003f)}, false);
    m_terminal.drawn.clear();
    m_terminal.at = plan.terminal;
    m_terminal.turn = turn;

    if (plan.AtConsole())
    {
        // A station's console: three switches under the screen, one a system, in the order they are started.
        const MeshHandle plateMesh = meshes.Upload(Primitives::Box({0.07f, 0.05f, 0.008f}), "mission_console_plate");
        const MeshHandle leverMesh = meshes.Upload(Boxes({{{0.014f, 0.032f, 0.014f}, {0.0f, 0.016f, 0.0f}}, {{0.02f, 0.012f, 0.02f}, {0.0f, 0.033f, 0.0f}}}),
                                                   "mission_console_lever");
        const float face = -size.z * 0.5f;
        Control(interactions, m_terminal.body, InteractionKind::Device, static_cast<int>(Device::Console), {0.0f, 0.0f, face}, 2.2f);
        for (int k = 0; k < MissionRules::kConsoleSystems; ++k)
        {
            const size_t s = static_cast<size_t>(k);
            m_terminal.plates[s] = Part(scene, "mission_console_plate", plateMesh, kSteelMaterial, plan.terminal, turn, {ConsoleX(k), kSwitchRow, face - 0.004f});
            m_terminal.levers[s] = Mover(scene, "mission_console_lever", leverMesh, kSteelMaterial, plan.terminal, turn, {ConsoleX(k), kSwitchRow, face - 0.008f},
                                         {1.0f, 0.0f, 0.0f}, -2.64f, -0.5f, 11.0f);
            Control(interactions, m_terminal.plates[s], InteractionKind::Terminal, k + 1, {0.0f, 0.0f, -0.02f}, 1.9f, true);
        }
    }
    else
    {
        // In the terminal's own frame: the focus is turned with it.
        Control(interactions, m_terminal.body, InteractionKind::Terminal, 0, {0.0f, 0.0f, -size.z * 0.5f}, 2.2f);
    }

    // Down a cave, on a stand of its own: a rugged steel case on the chamber's floor, its lid's seam round it, the terminal on top.
    if (plan.cave >= 0)
    {
        const glm::vec3 stand{MissionSpec::kStandTop.x, MissionSpec::kStandHeight, MissionSpec::kStandTop.z};
        const glm::vec3 seam{stand.x + 0.01f, 0.04f, stand.z + 0.01f};
        const MeshHandle caseMesh = meshes.Upload(Primitives::Box(stand), "mission_station_case");
        const MeshHandle seamMesh = meshes.Upload(Primitives::Box(seam), "mission_station_seam");
        const glm::vec3 at = plan.terminal - glm::vec3(0.0f, size.y * 0.5f + stand.y * 0.5f, 0.0f);
        Part(scene, "mission_station", caseMesh, kPanelMaterial, at, turn, glm::vec3(0.0f));
        Collider(physics, stand, at, turn);
        Part(scene, "mission_station_seam", seamMesh, kGlassMaterial, at, turn, {0.0f, stand.y * 0.5f - 0.12f, 0.0f}, false);
    }
}

void MissionProps::BuildKeypad(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const SitePlan& site,
                               const MissionPlan& plan)
{
    const glm::quat turn = ThingTurn(plan.terminalYaw);
    const glm::vec3 at = plan.terminal + turn * kPadAt;
    const glm::quat padTurn = turn * glm::angleAxis(kPadTilt, glm::vec3(1.0f, 0.0f, 0.0f));
    m_keypad.body = Part(scene, "mission_keypad", meshes.Upload(Primitives::Box(kPadSize), "mission_keypad"), kTerminalMaterial, at, padTurn, glm::vec3(0.0f));
    Collider(physics, kPadSize, at, padTurn);
    Control(interactions, m_keypad.body, InteractionKind::Device, static_cast<int>(Device::Keypad), {0.0f, kPadSize.y * 0.5f, 0.0f}, 2.2f);

    // Its keys, each pressed by hand; their labels printed on them, all one piece.
    const MeshHandle keyMesh = meshes.Upload(Primitives::Box({0.034f, 0.012f, 0.03f}), "mission_keypad_key");
    MeshData labels;
    for (int k = 0; k < MissionRules::kKeys; ++k)
    {
        const glm::vec3 key = KeyAt(k);
        const Material& material = k == MissionRules::kKeyClear ? kRedMaterial : k == MissionRules::kKeyEnter ? kEnterMaterial : kLeverMaterial;
        m_keypad.keys[static_cast<size_t>(k)] = Part(scene, "mission_keypad_key", keyMesh, material, at, padTurn, key, false);
        Control(interactions, m_keypad.keys[static_cast<size_t>(k)], InteractionKind::Terminal, MissionRules::kKeyPayload + k, glm::vec3(0.0f), 1.9f, true);
        const float height = k >= 10 ? 0.0065f : 0.012f;
        labels.Append(Lettering::Mesh(KeyLabel(k), height), glm::translate(glm::mat4(1.0f), key + glm::vec3(0.0f, 0.0072f, 0.0f)) * kLaidFlat);
    }
    Part(scene, "mission_keypad_labels", meshes.Upload(labels, "mission_keypad_labels"), Material::Diffuse({0.82f, 0.82f, 0.78f}, 0.5f), at, padTurn,
         glm::vec3(0.0f), false);
    // Its lamp, at the back: red while it is locked, green once it has let them in.
    m_keypad.lamp = Part(scene, "mission_keypad_lamp", meshes.Upload(Primitives::Box({0.03f, 0.008f, 0.012f}), "mission_keypad_lamp"), kGlassMaterial, at,
                         padTurn, {0.0f, kPadSize.y * 0.5f + 0.003f, kPadSize.z * 0.5f - 0.018f}, false);

    // And beside the terminal, on its bench, a small square of paper stuck there by whoever worked here: where they left the code
    // (you, 2026-11-30: written down next to the terminal where they left it; FIX 824). What it says is the game's to put in words.
    {
        Material sticky = Material::Diffuse({0.96f, 0.88f, 0.36f}, 0.85f);
        sticky.emissive = {0.12f, 0.1f, 0.03f};
        const glm::vec3 spot = plan.terminal + turn * glm::vec3(0.4f, -MissionSpec::kTerminalSize.y * 0.5f + 0.003f, -0.12f);
        m_hintNote = Part(scene, "mission_hint_note", meshes.Upload(TopQuad(0.17f, 0.1f), "mission_hint_note"), sticky, spot,
                          turn * glm::angleAxis(0.35f, glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(0.0f), false);
        Control(interactions, m_hintNote, InteractionKind::Generic, 0, glm::vec3(0.0f), 2.2f);
        // (What kind of room, which floor, and the building's name where it is another: "CODE - LAB / FLOOR 2 / BLOCK C".)
        std::string room = "OFFICE";
        std::string floor = "";
        std::string building = "";
        if (plan.clueBuilding >= 0 && plan.clueBuilding < static_cast<int>(site.buildings.size()))
        {
            const FacilityLayout& kept = site.buildings[static_cast<size_t>(plan.clueBuilding)];
            if (plan.clueRoom >= 0 && plan.clueRoom < static_cast<int>(kept.rooms.size()))
            {
                room = FacilityLayout::PurposeName(kept.rooms[static_cast<size_t>(plan.clueRoom)].purpose);
            }
            const int up = plan.clueFloor - kept.ground;
            floor = up == 0 ? "GROUND FLOOR" : up > 0 ? "FLOOR " + std::to_string(up + 1) : "BASEMENT " + std::to_string(-up);
            // (Said either way, so it is never a guess which building: this one, or the other's name.)
            building = plan.clueBuilding != plan.building ? kept.outside.label : std::string("THIS BUILDING");
        }
        for (char& c : room)
        {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        std::string roomWords = room;
        for (size_t c = 1; c < roomWords.size(); ++c)
        {
            roomWords[c] = static_cast<char>(std::tolower(static_cast<unsigned char>(roomWords[c])));
        }
        m_hintText = "Left the code in the " + roomWords + (floor.empty() ? std::string() : ", " + floor) +
                     (building.empty() ? std::string() : ", " + building) + ".";
        MeshData scrawl;
        scrawl.Append(Lettering::Mesh(("CODE - " + room).c_str(), 0.009f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, 0.025f}) * kLaidFlat);
        scrawl.Append(Lettering::Mesh(floor.c_str(), 0.009f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, 0.0f}) * kLaidFlat);
        if (!building.empty())
        {
            scrawl.Append(Lettering::Mesh(building.c_str(), 0.009f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, -0.025f}) * kLaidFlat);
        }
        Part(scene, "mission_hint_writing", meshes.Upload(scrawl, "mission_hint_writing"), Material::Diffuse({0.08f, 0.08f, 0.2f}, 0.6f), spot,
             turn * glm::angleAxis(0.35f, glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(0.0f), false);
    }

    // The note with the code on it: a sheet of paper on another bench, a little askew, the code written large under what it is -- big
    // enough to read standing at the bench, a couple of metres off.
    m_note.turn = ThingTurn(plan.clueYaw + (static_cast<float>(plan.code % 7u) - 3.0f) * 0.07f);
    m_note.at = plan.clue;
    // (A bright yellow pad, under a desk lamp left on -- seen from the doorway, even in the dark: you, 2026-11-23.)
    Material paper = Material::Diffuse({0.95f, 0.85f, 0.3f}, 0.85f);
    paper.emissive = {0.22f, 0.19f, 0.06f};
    m_note.paper = Part(scene, "mission_note", meshes.Upload(TopQuad(0.297f, 0.21f), "mission_note"), paper, m_note.at, m_note.turn, glm::vec3(0.0f), false);
    Control(interactions, m_note.paper, InteractionKind::Device, static_cast<int>(Device::Note), glm::vec3(0.0f), 2.6f);
    {
        const glm::quat lampTurn = ThingTurn(plan.clueYaw);
        const glm::vec3 base = plan.clue + lampTurn * glm::vec3(0.32f, 0.0f, 0.06f);
        Part(scene, "mission_note_lamp", meshes.Upload(Boxes({{{0.12f, 0.02f, 0.12f}, {0.0f, 0.01f, 0.0f}}, {{0.02f, 0.32f, 0.02f}, {0.0f, 0.17f, 0.0f}},
                                                              {{0.03f, 0.03f, 0.22f}, {0.0f, 0.33f, -0.1f}}}),
                                                       "mission_note_lamp"),
             kLeverMaterial, base, lampTurn, glm::vec3(0.0f));
        Material bulb = Material::Diffuse({1.0f, 0.95f, 0.8f}, 0.3f);
        bulb.emissive = {3.0f, 2.6f, 1.8f};
        Part(scene, "mission_note_bulb", meshes.Upload(Primitives::Box({0.07f, 0.02f, 0.09f}), "mission_note_bulb"), bulb, base, lampTurn, {0.0f, 0.31f, -0.2f}, false);
    }
    char code[8];
    std::snprintf(code, sizeof(code), "%04u", static_cast<unsigned>(plan.code));
    MeshData writing;
    writing.Append(Lettering::Mesh("ACCESS CODE", 0.02f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, 0.055f}) * kLaidFlat);
    writing.Append(Lettering::Mesh(code, 0.06f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, -0.025f}) * kLaidFlat);
    Part(scene, "mission_note_writing", meshes.Upload(writing, "mission_note_writing"), Material::Diffuse({0.06f, 0.07f, 0.16f}, 0.6f), m_note.at,
         m_note.turn, glm::vec3(0.0f), false);
}

void MissionProps::BuildFuseBox(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan)
{
    const glm::vec3 size = MissionSpec::kFuseBoxSize;
    const glm::quat turn = ThingTurn(plan.fuseBoxYaw);
    const glm::vec3 at = plan.fuseBox;
    m_fuseBox.at = at;
    m_fuseBox.turn = turn;
    m_fuseBox.built = true;
    const float wall = 0.008f;
    // The box: a steel tray off the wall -- its back, its four sides -- and the plate along its bottom the isolator is on.
    const float stripTop = kCoverMiddle - kCoverSize.y * 0.5f;
    const float strip = stripTop + size.y * 0.5f;
    const MeshHandle trayMesh = meshes.Upload(Boxes({{{size.x, size.y, wall}, {0.0f, 0.0f, size.z * 0.5f - wall * 0.5f}},
                                                     {{wall, size.y, size.z}, {size.x * 0.5f - wall * 0.5f, 0.0f, 0.0f}},
                                                     {{wall, size.y, size.z}, {-size.x * 0.5f + wall * 0.5f, 0.0f, 0.0f}},
                                                     {{size.x, wall, size.z}, {0.0f, size.y * 0.5f - wall * 0.5f, 0.0f}},
                                                     {{size.x, wall, size.z}, {0.0f, -size.y * 0.5f + wall * 0.5f, 0.0f}},
                                                     {{size.x, strip, wall}, {0.0f, -size.y * 0.5f + strip * 0.5f, -size.z * 0.5f + wall * 0.5f}}}),
                                              "mission_fusebox");
    m_fuseBox.body = Part(scene, "mission_fusebox", trayMesh, kBoxMaterial, at, turn, glm::vec3(0.0f));
    Collider(physics, size, at, turn);
    Control(interactions, m_fuseBox.body, InteractionKind::Device, static_cast<int>(Device::FuseBox), {0.0f, 0.0f, -size.z * 0.5f}, 2.2f);

    // Inside: the rail, the fuse holders on it -- each a base and a carrier that swings down open on its foot -- and their labels.
    Part(scene, "mission_fusebox_rail", meshes.Upload(Primitives::Box({0.3f, 0.035f, 0.008f}), "mission_fusebox_rail"), kSteelMaterial, at, turn,
         {0.0f, kFuseRow, 0.03f});
    const MeshHandle baseMesh = meshes.Upload(Primitives::Box({0.05f, 0.11f, 0.03f}), "mission_fusebox_holder");
    const MeshHandle carrierMesh = meshes.Upload(Boxes({{{0.042f, 0.09f, 0.014f}, {0.0f, 0.045f, -0.007f}}, {{0.016f, 0.012f, 0.01f}, {0.0f, 0.082f, -0.018f}}}),
                                                 "mission_fusebox_carrier");
    MeshData labels;
    for (int f = 0; f < MissionSpec::kFuses; ++f)
    {
        const size_t s = static_cast<size_t>(f);
        Part(scene, "mission_fusebox_holder", baseMesh, kPlasticMaterial, at, turn, {FuseX(f), kFuseRow, 0.012f});
        m_fuseBox.carriers[s] = Mover(scene, "mission_fusebox_carrier", carrierMesh, kLeverMaterial, at, turn, {FuseX(f), kFuseRow - 0.045f, -0.003f},
                                      {1.0f, 0.0f, 0.0f}, -1.15f, 0.0f, 7.0f);
        Control(interactions, m_fuseBox.carriers[s].entity, InteractionKind::Terminal, MissionRules::kBoxPayload + MissionRules::kBoxFuse + f,
                {0.0f, 0.0f, 0.0f}, 1.9f, true);
        char label[16];
        std::snprintf(label, sizeof(label), "F%d", f + 1);
        labels.Append(Lettering::Mesh(label, 0.012f), glm::translate(glm::mat4(1.0f), {FuseX(f), kFuseRow + 0.09f, 0.0275f}));
        labels.Append(Lettering::Mesh(kFuseLabels[f], 0.0072f), glm::translate(glm::mat4(1.0f), {FuseX(f), kFuseRow - 0.075f, 0.0275f}));
    }
    // Along the bottom: what it is, and the isolator -- a red handle on a yellow plate, up for on, across for off.
    labels.Append(Lettering::Mesh("TERMINAL SUPPLY", 0.0085f),
                  glm::translate(glm::mat4(1.0f), {0.055f, -size.y * 0.5f + strip * 0.5f, -size.z * 0.5f - 0.0005f}));
    Part(scene, "mission_fusebox_labels", meshes.Upload(labels, "mission_fusebox_labels"), Material::Diffuse({0.85f, 0.85f, 0.8f}, 0.5f), at, turn,
         glm::vec3(0.0f), false);
    const glm::vec3 isolatorAt{-0.11f, -size.y * 0.5f + strip * 0.5f, -size.z * 0.5f - 0.004f};
    Part(scene, "mission_fusebox_isolator_plate", meshes.Upload(Primitives::Box({0.075f, 0.075f, 0.008f}), "mission_fusebox_isolator_plate"), kYellowMaterial,
         at, turn, isolatorAt, false);
    m_fuseBox.isolator = Mover(scene, "mission_fusebox_isolator",
                               meshes.Upload(Boxes({{{0.03f, 0.03f, 0.014f}, {0.0f, 0.0f, -0.007f}}, {{0.016f, 0.066f, 0.016f}, {0.0f, 0.0f, -0.02f}}}),
                                             "mission_fusebox_isolator"),
                               kRedMaterial, at, turn, isolatorAt + glm::vec3(0.0f, 0.0f, -0.004f), {0.0f, 0.0f, 1.0f}, glm::half_pi<float>(), 0.0f, 6.0f);
    Control(interactions, m_fuseBox.isolator.entity, InteractionKind::Terminal, MissionRules::kBoxPayload + MissionRules::kBoxIsolator, {0.0f, 0.0f, 0.0f}, 1.9f,
            true);

    // The cover, on its hinge at its left (the viewer's), swinging out towards whoever opens it; the spare fuse in a clip inside it,
    // going with it; and its four screws.
    const glm::vec3 hinge{kCoverSize.x * 0.5f, kCoverMiddle, kCoverFront};
    m_fuseBox.cover = Mover(scene, "mission_fusebox_cover",
                            meshes.Upload(Boxes({{kCoverSize, {-kCoverSize.x * 0.5f, 0.0f, 0.0f}}}), "mission_fusebox_cover"), kBoxMaterial, at, turn,
                            hinge, {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 2.4f);
    MeshData spare = Primitives::Cylinder(0.0075f, 0.04f, 10);
    MeshData spareFuse;
    spareFuse.Append(spare, glm::translate(glm::mat4(1.0f), {-kCoverSize.x * 0.72f, -0.12f, kCoverSize.z * 0.5f + 0.008f}) *
                                glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
    m_fuseBox.spare = Mover(scene, "mission_fusebox_spare", meshes.Upload(spareFuse, "mission_fusebox_spare"), kPlasticMaterial, at, turn, hinge,
                            {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 2.4f);
    const MeshHandle screwMesh = meshes.Upload(Primitives::Box({0.013f, 0.013f, 0.006f}), "mission_fusebox_screw");
    for (int s = 0; s < 4; ++s)
    {
        const glm::vec3 screw{(s % 2 == 0 ? 1.0f : -1.0f) * (kCoverSize.x * 0.5f - 0.02f), kCoverMiddle + (s < 2 ? 1.0f : -1.0f) * (kCoverSize.y * 0.5f - 0.02f),
                              kCoverFront - kCoverSize.z * 0.5f - 0.003f};
        m_fuseBox.screws[static_cast<size_t>(s)] = Part(scene, "mission_fusebox_screw", screwMesh, kSteelMaterial, at, turn, screw, false);
        Control(interactions, m_fuseBox.screws[static_cast<size_t>(s)], InteractionKind::Terminal, MissionRules::kBoxPayload + MissionRules::kBoxScrew + s,
                {0.0f, 0.0f, 0.0f}, 1.9f, true);
    }
}

void MissionProps::ShowFuseBox(Scene& scene, InteractionSystem& interactions, const MissionState& state, float dt)
{
    const bool open = MissionRules::BoxOpen(state);
    const bool workable = Workable(Device::FuseBox, state);
    Swing(scene, m_fuseBox.cover, open, dt);
    Swing(scene, m_fuseBox.spare, open, dt);
    SetVisible(scene, m_fuseBox.spare.entity, !state.boxSpared);
    for (int s = 0; s < 4; ++s)
    {
        const bool out = ((state.boxScrews >> s) & 1u) != 0u;
        SetVisible(scene, m_fuseBox.screws[static_cast<size_t>(s)], !out);
        interactions.SetEnabled(m_fuseBox.screws[static_cast<size_t>(s)], workable && !out);
    }
    Swing(scene, m_fuseBox.isolator, state.boxIsolator, dt);
    interactions.SetEnabled(m_fuseBox.isolator.entity, workable);
    for (int f = 0; f < MissionSpec::kFuses; ++f)
    {
        const size_t s = static_cast<size_t>(f);
        Swing(scene, m_fuseBox.carriers[s], ((state.boxFuses >> f) & 1u) != 0u, dt);
        interactions.SetEnabled(m_fuseBox.carriers[s].entity, workable && open);
    }
    Offer(interactions, m_fuseBox.body, workable, "Use", "supply box");
}

void MissionProps::BuildCabinet(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan)
{
    // Its own frame: its foot on the ground, its front out along -z, the viewer's left +x. A concrete plinth; on it a steel
    // cabinet -- its back, sides, top (a little over) and bottom -- and inside, the panel its switches are on.
    const glm::vec3 size = MissionSpec::kCabinetSize;
    const float plinth = MissionSpec::kCabinetPlinth;
    const glm::quat turn = ThingTurn(plan.cabinetYaw);
    const glm::vec3 at = plan.cabinet;
    m_cabinet.at = at;
    m_cabinet.turn = turn;
    m_cabinet.built = true;
    const Material enamel = Material::Metal({0.16f, 0.25f, 0.19f}, 0.55f); // (a feeder pillar's green)
    const float wall = 0.012f;
    const float middle = plinth + size.y * 0.5f;
    Part(scene, "mission_cabinet_plinth", meshes.Upload(Primitives::Box({size.x + 0.1f, plinth + 0.2f, size.z + 0.1f}), "mission_cabinet_plinth"),
         Material::Diffuse({0.42f, 0.41f, 0.39f}, 0.9f), at, turn, {0.0f, plinth * 0.5f - 0.1f, 0.0f});
    m_cabinet.body = Part(scene, "mission_cabinet",
                          meshes.Upload(Boxes({{{size.x, size.y, wall}, {0.0f, middle, size.z * 0.5f - wall * 0.5f}},
                                               {{wall, size.y, size.z}, {size.x * 0.5f - wall * 0.5f, middle, 0.0f}},
                                               {{wall, size.y, size.z}, {-size.x * 0.5f + wall * 0.5f, middle, 0.0f}},
                                               {{size.x + 0.04f, 0.03f, size.z + 0.05f}, {0.0f, plinth + size.y + 0.015f, -0.01f}},
                                               {{size.x, wall, size.z}, {0.0f, plinth + wall * 0.5f, 0.0f}}}),
                                        "mission_cabinet"),
                          enamel, at, turn, glm::vec3(0.0f));
    const float panel = size.z * 0.5f - 0.06f; // (the panel's face, inside)
    // Solid from its back to just behind its panel, so its switches are not behind its own collision.
    const float solid = size.z * 0.5f - panel;
    Collider(physics, {size.x, size.y + plinth, solid}, at + turn * glm::vec3(0.0f, (size.y + plinth) * 0.5f, size.z * 0.5f - solid * 0.5f), turn);
    Control(interactions, m_cabinet.body, InteractionKind::Device, static_cast<int>(Device::Cabinet), {0.0f, middle, -size.z * 0.5f}, 2.4f);
    Part(scene, "mission_cabinet_panel", meshes.Upload(Primitives::Box({size.x - 0.06f, size.y - 0.1f, 0.01f}), "mission_cabinet_panel"), kPanelMaterial, at,
         turn, {0.0f, middle, panel + 0.005f});

    // The switches: each feed's on its own yellow plate, a red handle up for on and across for off; the changeover between them,
    // a black handle on a white plate turned from the main (A, to the viewer's left) through off (0, up) to the standby (B).
    const float row = middle + 0.12f;
    const MeshHandle plateMesh = meshes.Upload(Primitives::Box({0.12f, 0.12f, 0.01f}), "mission_cabinet_plate");
    const MeshHandle handleMesh =
        meshes.Upload(Boxes({{{0.04f, 0.04f, 0.02f}, {0.0f, 0.0f, -0.01f}}, {{0.024f, 0.1f, 0.024f}, {0.0f, 0.0f, -0.03f}}}), "mission_cabinet_handle");
    const glm::vec3 mainAt{0.25f, row, panel - 0.005f};
    const glm::vec3 standbyAt{-0.25f, row, panel - 0.005f};
    const glm::vec3 changeAt{0.0f, row, panel - 0.005f};
    Part(scene, "mission_cabinet_plate", plateMesh, kYellowMaterial, at, turn, mainAt, false);
    Part(scene, "mission_cabinet_plate", plateMesh, kYellowMaterial, at, turn, standbyAt, false);
    Part(scene, "mission_cabinet_plate", meshes.Upload(Primitives::Box({0.16f, 0.16f, 0.01f}), "mission_cabinet_change_plate"), kPlasticMaterial, at, turn,
         changeAt, false);
    m_cabinet.main = Mover(scene, "mission_cabinet_main", handleMesh, kRedMaterial, at, turn, mainAt + glm::vec3(0.0f, 0.0f, -0.005f), {0.0f, 0.0f, 1.0f},
                           glm::half_pi<float>(), 0.0f, 6.0f);
    m_cabinet.standby = Mover(scene, "mission_cabinet_standby", handleMesh, kRedMaterial, at, turn, standbyAt + glm::vec3(0.0f, 0.0f, -0.005f),
                              {0.0f, 0.0f, 1.0f}, glm::half_pi<float>(), 0.0f, 6.0f);
    m_cabinet.changeover = Mover(scene, "mission_cabinet_changeover",
                                 meshes.Upload(Boxes({{{0.05f, 0.05f, 0.022f}, {0.0f, 0.0f, -0.011f}}, {{0.026f, 0.075f, 0.026f}, {0.0f, 0.03f, -0.035f}}}),
                                               "mission_cabinet_changeover"),
                                 kLeverMaterial, at, turn, changeAt + glm::vec3(0.0f, 0.0f, -0.005f), {0.0f, 0.0f, 1.0f}, -0.9f, 0.9f, 4.0f);
    Control(interactions, m_cabinet.main.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetMain, glm::vec3(0.0f), 2.0f,
            true);
    Control(interactions, m_cabinet.standby.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetStandby, glm::vec3(0.0f),
            2.0f, true);
    Control(interactions, m_cabinet.changeover.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetChangeover,
            glm::vec3(0.0f), 2.0f, true);
    // Each feed's lamp over its switch, and the building's over the changeover.
    const MeshHandle lampMesh = meshes.Upload(Primitives::Box({0.03f, 0.03f, 0.012f}), "mission_cabinet_lamp");
    m_cabinet.mainLamp = Part(scene, "mission_cabinet_lamp", lampMesh, kGlassMaterial, at, turn, mainAt + glm::vec3(0.0f, 0.13f, -0.004f), false);
    m_cabinet.standbyLamp = Part(scene, "mission_cabinet_lamp", lampMesh, kGlassMaterial, at, turn, standbyAt + glm::vec3(0.0f, 0.13f, -0.004f), false);
    m_cabinet.busLamp = Part(scene, "mission_cabinet_lamp", lampMesh, kGlassMaterial, at, turn, changeAt + glm::vec3(0.0f, 0.15f, -0.004f), false);
    // What each is.
    MeshData words;
    const auto word = [&](const char* text, float height, const glm::vec3& where)
    { words.Append(Lettering::Mesh(text, height), glm::translate(glm::mat4(1.0f), where)); };
    word("A  MAIN", 0.022f, mainAt + glm::vec3(0.0f, -0.11f, -0.001f));
    word("B  STANDBY", 0.022f, standbyAt + glm::vec3(0.0f, -0.11f, -0.001f));
    word("SUPPLY", 0.022f, changeAt + glm::vec3(0.0f, -0.13f, -0.001f));
    word("A", 0.018f, changeAt + glm::vec3(0.062f, 0.052f, -0.0065f));
    word("0", 0.018f, changeAt + glm::vec3(0.0f, 0.066f, -0.0065f));
    word("B", 0.018f, changeAt + glm::vec3(-0.062f, 0.052f, -0.0065f));
    Part(scene, "mission_cabinet_words", meshes.Upload(words, "mission_cabinet_words"), kLeverMaterial, at, turn, glm::vec3(0.0f), false);

    // The door, on its hinge at its left (the viewer's), with its warning plate on it.
    const glm::vec3 hinge{size.x * 0.5f, middle, -size.z * 0.5f - 0.01f};
    const glm::vec3 doorSize{size.x - 0.01f, size.y - 0.02f, 0.02f};
    m_cabinet.door = Mover(scene, "mission_cabinet_door",
                           meshes.Upload(Boxes({{doorSize, {-doorSize.x * 0.5f, 0.0f, 0.0f}}, {{0.03f, 0.12f, 0.03f}, {-doorSize.x + 0.06f, 0.0f, -0.02f}}}),
                                         "mission_cabinet_door"),
                           enamel, at, turn, hinge, {0.0f, 1.0f, 0.0f}, 0.0f, -1.9f, 2.0f);
    m_cabinet.doorPlate = Mover(scene, "mission_cabinet_door_plate", meshes.Upload(Boxes({{{0.32f, 0.14f, 0.004f}, {-doorSize.x * 0.5f, 0.32f, -0.012f}}}),
                                                                                        "mission_cabinet_door_plate"),
                                kYellowMaterial, at, turn, hinge, {0.0f, 1.0f, 0.0f}, 0.0f, -1.9f, 2.0f);
    MeshData danger;
    danger.Append(Lettering::Mesh("DANGER", 0.04f), glm::translate(glm::mat4(1.0f), {-doorSize.x * 0.5f, 0.345f, -0.0145f}));
    danger.Append(Lettering::Mesh("400 VOLTS", 0.03f), glm::translate(glm::mat4(1.0f), {-doorSize.x * 0.5f, 0.285f, -0.0145f}));
    m_cabinet.doorWords = Mover(scene, "mission_cabinet_door_words", meshes.Upload(danger, "mission_cabinet_door_words"), kLeverMaterial, at, turn, hinge,
                                {0.0f, 1.0f, 0.0f}, 0.0f, -1.9f, 2.0f);
    Control(interactions, m_cabinet.door.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetDoor,
            {-doorSize.x + 0.06f, 0.0f, -0.02f}, 2.0f, true);
}

void MissionProps::ShowCabinet(Scene& scene, InteractionSystem& interactions, const MissionState& state, float dt)
{
    const bool workable = Workable(Device::Cabinet, state);
    Swing(scene, m_cabinet.door, state.cabinetOpen, dt);
    Swing(scene, m_cabinet.doorPlate, state.cabinetOpen, dt);
    Swing(scene, m_cabinet.doorWords, state.cabinetOpen, dt);
    Swing(scene, m_cabinet.main, state.feedMain, dt);
    Swing(scene, m_cabinet.standby, state.feedStandby, dt);
    SwingTo(scene, m_cabinet.changeover, static_cast<float>(state.changeover) * 0.5f, dt);
    // The main feed's lamp dark (its cable cut), the standby's lit; the building's lit once it is fed.
    SetGlow(scene, m_cabinet.mainLamp, glm::vec3(0.0f));
    SetGlow(scene, m_cabinet.standbyLamp, glm::vec3(0.75f, 0.5f, 0.08f));
    SetGlow(scene, m_cabinet.busLamp, state.fed ? Good() : glm::vec3(0.0f));
    interactions.SetEnabled(m_cabinet.door.entity, workable && !state.cabinetOpen);
    interactions.SetEnabled(m_cabinet.main.entity, workable && state.cabinetOpen);
    interactions.SetEnabled(m_cabinet.standby.entity, workable && state.cabinetOpen);
    interactions.SetEnabled(m_cabinet.changeover.entity, workable && state.cabinetOpen);
    Offer(interactions, m_cabinet.body, workable, "Use", "feeder cabinet");
}

void MissionProps::BuildTransmitter(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                                    const glm::vec3& foot, uint32_t seed)
{
    const glm::vec3 box = MissionSpec::kTransmitterSize;
    // (Turned by its seed, so it does not always sit square to the world.)
    const glm::quat turn = ThingTurn(static_cast<float>((seed * 2654435761u) >> 20) * 0.0015f);
    const glm::vec3 at = foot + glm::vec3(0.0f, box.y * 0.5f - 0.04f, 0.0f);
    const float bottom = -box.y * 0.5f;
    const glm::vec3 body{box.x, kCaseTop - bottom, box.z};
    const glm::vec3 bodyMiddle{0.0f, (kCaseTop + bottom) * 0.5f, 0.0f};
    m_transmitter.body = Part(scene, "mission_transmitter", meshes.Upload(Primitives::Box(body), "mission_transmitter_case"), kCaseMaterial, at, turn, bodyMiddle);
    m_transmitter.at = at;
    m_transmitter.turn = turn;
    Control(interactions, m_transmitter.body, InteractionKind::Device, static_cast<int>(Device::Transmitter), {0.0f, body.y * 0.5f, 0.0f}, 2.4f);
    Collider(physics, body, at + turn * bodyMiddle, turn);

    // Its panel, under the lid: two switches and their lamps.
    if (!m_caseTexture.IsValid() && textures != nullptr)
    {
        ScreenCanvas canvas(256, 176);
        DrawCasePanel(canvas);
        m_caseTexture = textures->CreateDynamic(canvas.width, canvas.height, "mission_transmitter_panel");
        textures->Update(m_caseTexture, canvas.image);
    }
    Material panel = Pictured(m_caseTexture, 0.0f);
    panel.emissiveTextured = false;
    Part(scene, "mission_transmitter_panel", meshes.Upload(TopQuad(kCasePanel.x, kCasePanel.y), "mission_transmitter_panel"), panel, at, turn,
         {0.0f, kCaseTop + 0.001f, 0.0f}, false);
    const MeshHandle baseMesh = meshes.Upload(Primitives::Box({0.08f, 0.012f, 0.08f}), "mission_transmitter_switch");
    const MeshHandle leverMesh = meshes.Upload(Boxes({{{0.018f, 0.065f, 0.018f}, {0.0f, 0.0325f, 0.0f}}, {{0.03f, 0.02f, 0.03f}, {0.0f, 0.065f, 0.0f}}}),
                                               "mission_transmitter_lever");
    const MeshHandle ledMesh = meshes.Upload(Primitives::Box({0.022f, 0.01f, 0.022f}), "mission_transmitter_led");
    m_transmitter.senderBase = Part(scene, "mission_transmitter_switch", baseMesh, kSteelMaterial, at, turn, kSenderAt + glm::vec3(0.0f, 0.006f, 0.0f));
    m_transmitter.powerBase = Part(scene, "mission_transmitter_switch", baseMesh, kSteelMaterial, at, turn, kPowerAt + glm::vec3(0.0f, 0.006f, 0.0f));
    // (Thrown away from whoever stands at it for on, toward them for off.)
    m_transmitter.sender = Mover(scene, "mission_transmitter_lever", leverMesh, kYellowMaterial, at, turn, kSenderAt + glm::vec3(0.0f, 0.012f, 0.0f),
                                 {1.0f, 0.0f, 0.0f}, -0.5f, 0.5f, 9.0f);
    m_transmitter.power = Mover(scene, "mission_transmitter_lever", leverMesh, kRedMaterial, at, turn, kPowerAt + glm::vec3(0.0f, 0.012f, 0.0f),
                                {1.0f, 0.0f, 0.0f}, -0.5f, 0.5f, 9.0f);
    m_transmitter.senderLed = Part(scene, "mission_transmitter_led", ledMesh, kGlassMaterial, at, turn, {kSenderAt.x, kCaseTop + 0.004f, 0.065f}, false);
    m_transmitter.powerLed = Part(scene, "mission_transmitter_led", ledMesh, kGlassMaterial, at, turn, {kPowerAt.x, kCaseTop + 0.004f, 0.065f}, false);
    Control(interactions, m_transmitter.senderBase, InteractionKind::Terminal, MissionRules::kCaseSender, {0.0f, 0.04f, 0.0f}, 1.9f, true);
    Control(interactions, m_transmitter.powerBase, InteractionKind::Terminal, MissionRules::kCasePower, {0.0f, 0.04f, 0.0f}, 1.9f, true);

    // Its lid, hung along the back and lifted over, its latches at the front.
    const float lidHigh = box.y * 0.5f - kCaseTop;
    const MeshHandle lidMesh = meshes.Upload(Boxes({{{box.x, lidHigh, box.z}, {0.0f, lidHigh * 0.5f, -box.z * 0.5f}},
                                                    {{0.06f, 0.05f, 0.02f}, {box.x * 0.31f, 0.01f, -box.z - 0.01f}},
                                                    {{0.06f, 0.05f, 0.02f}, {-box.x * 0.31f, 0.01f, -box.z - 0.01f}}}),
                                             "mission_transmitter_lid");
    m_transmitter.lid = Mover(scene, "mission_transmitter_lid", lidMesh, kCaseMaterial, at, turn, {0.0f, kCaseTop, box.z * 0.5f}, {1.0f, 0.0f, 0.0f},
                              0.0f, 1.9f, 1.4f);
    Control(interactions, m_transmitter.lid.entity, InteractionKind::Terminal, MissionRules::kCaseLid, {0.0f, lidHigh, -box.z * 0.85f}, 2.4f, true);

    // The whip aerial up from a mount on its side, and the beacon lamp round its foot.
    const glm::vec3 mount{-box.x * 0.5f - 0.03f, 0.0f, box.z * 0.3f};
    Part(scene, "mission_transmitter_mount", meshes.Upload(Primitives::Box({0.06f, 0.1f, 0.06f}), "mission_transmitter_mount"), kSteelMaterial, at, turn, mount);
    Part(scene, "mission_transmitter_aerial", meshes.Upload(Primitives::Box({0.025f, MissionSpec::kAerialHeight, 0.025f}), "mission_transmitter_aerial"),
         kSteelMaterial, at, turn, mount + glm::vec3(0.0f, 0.05f + MissionSpec::kAerialHeight * 0.5f, 0.0f));
    m_transmitter.beacon = Part(scene, "mission_transmitter_lamp", meshes.Upload(Primitives::Box({0.07f, 0.06f, 0.07f}), "mission_transmitter_lamp"),
                                kGlassMaterial, at, turn, mount + glm::vec3(0.0f, 0.08f, 0.0f), false);
    m_transmitter.built = true;
}

void MissionProps::Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions)
{
    for (const Entity entity : m_controls)
    {
        interactions.Unregister(entity);
    }
    m_controls.clear();
    for (const Entity entity : m_parts)
    {
        scene.Destroy(entity);
    }
    m_parts.clear();
    for (const BodyHandle body : m_colliders)
    {
        physics.DestroyBody(body);
    }
    m_colliders.clear();
    m_board = Board{};
    m_terminal = Terminal{};
    m_transmitter = Transmitter{};
    m_keypad = Keypad{};
    m_note = Note{};
    m_hintNote = Entity{};
    m_hintText.clear();
    m_fuseBox = FuseBox{};
    m_cabinet = Cabinet{};
    m_secured = false;
    m_hovered = Entity{};
    m_survey.clear();
    m_rack = RackBay{};
    m_donor = DonorBay{};
    m_plant = Plant{};
    m_beacon = BeaconRig{};
    m_outcrops.clear();
    m_outcropAt.clear();
    m_outcropTurn.clear();
    m_drill = DrillRig{};
    m_coldCase = ColdCase{};
    m_crateSlots.clear();
    if (m_console.IsValid())
    {
        interactions.Unregister(m_console);
    }
    m_console = Entity{};
    m_consoleScreen = Entity{};
}

void MissionProps::Show(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time)
{
    using Stage = MissionState::Stage;
    const float dt = m_lastTime < 0.0f ? 0.0f : std::clamp(time - m_lastTime, 0.0f, 0.1f);
    m_lastTime = time;
    const bool live = state.stage != Stage::None && state.stage != Stage::Over;

    if (m_board.built)
    {
        ShowBoard(scene, interactions, state, time, dt);
    }
    if (m_terminal.body.IsValid())
    {
        ShowTerminal(scene, interactions, textures, state, time, dt);
    }
    if (m_transmitter.built)
    {
        ShowTransmitter(scene, interactions, state, time, dt);
    }
    if (m_fuseBox.built)
    {
        ShowFuseBox(scene, interactions, state, dt);
    }
    if (m_cabinet.built)
    {
        ShowCabinet(scene, interactions, state, dt);
    }

    if (!m_survey.empty())
    {
        ShowMarkers(scene, interactions, state, time, dt);
    }
    if (m_rack.built)
    {
        ShowRack(scene, interactions, state, time, dt);
    }
    if (m_plant.built)
    {
        ShowPlant(scene, interactions, state, dt);
    }
    if (m_beacon.built)
    {
        ShowBeacon(scene, interactions, textures, state, time, dt);
    }
    if (!m_outcrops.empty())
    {
        ShowOutcrops(scene, interactions, state, time, dt);
    }

    // The shuttle's console: steady, or counting down in red.
    if (m_console.IsValid())
    {
        const glm::vec3 glow = state.Launching() ? glm::vec3(0.8f, 0.1f, 0.06f) * (0.6f + 0.4f * std::abs(std::sin(time * 3.2f)))
                                                 : glm::vec3(0.05f, 0.1f, 0.16f);
        SetGlow(scene, m_consoleScreen, live ? glow : glm::vec3(0.02f));
        m_consoleLive = live;
        Offer(interactions, m_console, live, state.Launching() ? "Hold departure" : "Leave site", "");
    }
}

void MissionProps::ShowBoard(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt)
{
    // Worked until the power is back; then left as it was left -- its door open, a faulted circuit's breaker off.
    const bool workable = MissionRules::CanRestorePower(state);
    Swing(scene, m_board.door, state.boardOpen, dt);
    Swing(scene, m_board.main, state.boardMain, dt);
    for (int i = 0; i < MissionSpec::kBoardBreakers; ++i)
    {
        const size_t s = static_cast<size_t>(i);
        const bool on = ((state.boardOn >> i) & 1u) != 0u;
        Swing(scene, m_board.levers[s], on, dt);
        SetGlow(scene, m_board.leds[s], MissionRules::BreakerLive(state, i) ? Good() : glm::vec3(0.0f));
        interactions.SetEnabled(m_board.breakers[s], workable && state.boardOpen);
    }
    // The supply lamp: green with the main switch on, red without -- slowly pulsing.
    SetGlow(scene, m_board.mainLamp,
            state.boardMain ? Good() : Bad() * (0.6f + 0.4f * std::sin(time * 4.0f)));
    interactions.SetEnabled(m_board.mainBase, workable && state.boardOpen);
    interactions.SetEnabled(m_board.door.entity, workable && !state.boardOpen);
    Offer(interactions, m_board.box, workable, "Use", "breaker board");
}

void MissionProps::ShowTerminal(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time,
                                float dt)
{
    using Stage = MissionState::Stage;
    const bool live = state.stage != Stage::None && state.stage != Stage::Over;
    // The screen: dark without power, lit with it, and drawn into whenever what it shows changes.
    const bool lit = state.powered && state.supplied && state.stage != Stage::None;
    if (MissionPlan::AtConsole(m_kind))
    {
        const bool workable = state.stage == Stage::Find || state.stage == Stage::Downloading;
        for (int k = 0; k < MissionRules::kConsoleSystems; ++k)
        {
            const size_t s = static_cast<size_t>(k);
            const bool on = ((state.device >> k) & 1u) != 0u;
            Swing(scene, m_terminal.levers[s], on, dt);
            interactions.SetEnabled(m_terminal.plates[s], workable);
        }
        Offer(interactions, m_terminal.body, workable, "Use", "console");
    }
    else if (!state.powered || !state.supplied)
    {
        Offer(interactions, m_terminal.body, live, "Use", "(no power)");
    }
    else if (m_secured && !state.unlocked)
    {
        Offer(interactions, m_terminal.body, state.stage == Stage::Find, "Use", "terminal (secured)");
    }
    else
    {
        Offer(interactions, m_terminal.body, state.stage == Stage::Find, "Download", "");
    }
    if (m_secured)
    {
        // Locked and lit, pressing the terminal is coming up to its keypad; otherwise it is the terminal's own.
        const bool locked = state.powered && state.supplied && !state.unlocked;
        if (Interactable* interactable = interactions.Find(m_terminal.body))
        {
            interactable->kind = locked ? InteractionKind::Device : InteractionKind::Terminal;
            interactable->payload = locked ? static_cast<int>(Device::Keypad) : 0;
        }
        const bool keys = Workable(Device::Keypad, state);
        for (const Entity key : m_keypad.keys)
        {
            interactions.SetEnabled(key, keys);
        }
        Offer(interactions, m_keypad.body, keys, "Use", "keypad");
        SetGlow(scene, m_keypad.lamp, !lit ? glm::vec3(0.0f)
                                      : state.unlocked ? Good()
                                                       : Bad() * (0.65f + 0.35f * std::sin(time * 3.0f)));
        Offer(interactions, m_note.paper, live, "Look at", "note");
        Offer(interactions, m_hintNote, live, "Read", "note");
    }
    SetGlow(scene, m_terminal.screen, glm::vec3(lit ? 1.15f : 0.0f));
    DrawScreen(textures, state, time);
}

void MissionProps::DrawScreen(TextureLibrary* textures, const MissionState& state, float time)
{
    using Stage = MissionState::Stage;
    if (textures == nullptr || !m_screenTexture.IsValid())
    {
        return;
    }
    const bool restore = MissionPlan::AtConsole(m_kind);
    const bool lit = state.powered && state.supplied && state.stage != Stage::None;
    const bool tripped = restore && (state.device & MissionState::kConsoleTripped) != 0;
    const bool lost = !restore && state.stage == Stage::Downloading && !state.attended;
    const int blink = (tripped || lost) && std::fmod(time, 1.0f) < 0.5f ? 1 : 0;
    const int amount = static_cast<int>(state.progress * (restore ? 300.0f : 100.0f));
    char key[96];
    std::snprintf(key, sizeof(key), "%d %d %d %d %d %d %d %d", lit ? 1 : 0, static_cast<int>(state.stage), state.attended ? 1 : 0, amount,
                  static_cast<int>(state.device), blink, static_cast<int>(state.typedCount), state.unlocked ? 1 : 0);
    if (m_terminal.drawn == key)
    {
        return;
    }
    m_terminal.drawn = key;

    const Rgb green{96, 236, 150};
    const Rgb dim{36, 92, 60};
    const Rgb amber{255, 176, 64};
    const Rgb red{255, 72, 52};
    ScreenCanvas canvas(kScreenWide, kScreenHigh);
    if (!lit)
    {
        canvas.Clear({3, 4, 4});
        textures->Update(m_screenTexture, canvas.image);
        return;
    }
    canvas.Clear({5, 13, 10});
    const int w = kScreenWide;
    const auto bar = [&](int y, float fill, Rgb colour)
    {
        canvas.Box(10.0f, static_cast<float>(y), static_cast<float>(w - 10), static_cast<float>(y + 9), dim);
        canvas.Fill(12.0f, static_cast<float>(y + 2), 12.0f + (static_cast<float>(w) - 24.0f) * std::clamp(fill, 0.0f, 1.0f), static_cast<float>(y + 7),
                    colour);
    };
    if (restore)
    {
        canvas.Text(10, 8, "LIFE SUPPORT", green, 2);
        canvas.Line(8.0f, 26.0f, static_cast<float>(w - 8), 26.0f, dim);
        for (int k = 0; k < MissionRules::kConsoleSystems; ++k)
        {
            const int y = 33 + k * 30;
            const bool on = ((state.device >> k) & 1u) != 0u;
            const float pressure = std::clamp(state.progress * 3.0f - static_cast<float>(k), 0.0f, 1.0f);
            canvas.Text(10, y, kSystemLabels[k], on ? green : dim, 2);
            const char* status = !on ? "OFF" : pressure >= 1.0f ? "UP" : "RUN";
            canvas.Text(w - 10 - canvas.TextWidth(status, 2), y, status, !on ? dim : pressure >= 1.0f ? green : amber, 2);
            bar(y + 16, pressure, pressure >= 1.0f ? green : amber);
        }
        const unsigned systems = state.device & 7u;
        const char* line = "START 1, 2, 3 IN TURN";
        Rgb colour = dim;
        if (state.stage == Stage::Carry || state.stage == Stage::Over)
        {
            line = "LIFE SUPPORT ONLINE";
            colour = green;
        }
        else if (tripped)
        {
            line = blink != 0 ? "TRIPPED - START AGAIN" : "";
            colour = red;
        }
        else if (systems != 0 && !state.attended)
        {
            line = "STAND BY THE CONSOLE";
            colour = amber;
        }
        else if (systems != 0 && state.progress * 3.0f >= static_cast<float>(std::popcount(systems)) - 1e-3f)
        {
            line = "AT PRESSURE - NEXT";
            colour = green;
        }
        else if (systems != 0)
        {
            line = "PRESSURISING";
            colour = amber;
        }
        Centred(canvas, w / 2, kScreenHigh - 16, line, colour, 1);
    }
    else
    {
        canvas.Text(10, 8, "DATA TERMINAL", green, 2);
        canvas.Line(8.0f, 26.0f, static_cast<float>(w - 8), 26.0f, dim);
        switch (state.stage)
        {
        case Stage::Find:
            if (m_secured && !state.unlocked)
            {
                // Secured: a box for each figure of the code, filled as they are typed.
                Centred(canvas, w / 2, 36, "SECURED", amber, 3);
                Centred(canvas, w / 2, 66, "ENTER ACCESS CODE", dim, 1);
                for (int f = 0; f < 4; ++f)
                {
                    const float x = static_cast<float>(w / 2 - 70 + f * 36);
                    canvas.Box(x, 86.0f, x + 32.0f, 122.0f, f < state.typedCount ? amber : dim);
                    if (f < state.typedCount)
                    {
                        canvas.Fill(x + 10.0f, 98.0f, x + 22.0f, 110.0f, amber);
                    }
                }
                Centred(canvas, w / 2, 134, "THEN ENT", dim, 1);
                break;
            }
            Centred(canvas, w / 2, 50, "READY", green, 4);
            Centred(canvas, w / 2, 100, "PRESS TO COPY", dim, 2);
            break;
        case Stage::Downloading:
        {
            char percent[16];
            std::snprintf(percent, sizeof(percent), "%d%%", std::min(amount, 99));
            Centred(canvas, w / 2, 36, lost ? "LINK LOST" : "COPYING", lost ? red : amber, 3);
            Centred(canvas, w / 2, 70, percent, lost ? dim : amber, 3);
            bar(102, state.progress, lost ? dim : amber);
            if (lost && blink != 0)
            {
                Centred(canvas, w / 2, 124, "STAY AT THE TERMINAL", red, 1);
            }
            break;
        }
        case Stage::Carry:
        case Stage::Over:
            Centred(canvas, w / 2, 44, "COPY", green, 3);
            Centred(canvas, w / 2, 72, "COMPLETE", green, 3);
            Centred(canvas, w / 2, 112, "TAKE THE DRIVE", dim, 2);
            break;
        case Stage::None: break;
        }
    }
    canvas.Lines();
    textures->Update(m_screenTexture, canvas.image);
}

void MissionProps::ShowTransmitter(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt)
{
    using Stage = MissionState::Stage;
    const bool open = (state.device & MissionState::kLidOpen) != 0;
    const bool powered = (state.device & MissionState::kPowerOff) == 0 && state.stage != Stage::None;
    // (Sending once it is on the air again too, brought back: MissionPlan::Kind::Revive.)
    const bool sending = powered && (state.device & MissionState::kSenderOff) == 0 && state.stage != Stage::None;
    Swing(scene, m_transmitter.lid, open, dt);
    Swing(scene, m_transmitter.sender, (state.device & MissionState::kSenderOff) == 0, dt);
    Swing(scene, m_transmitter.power, (state.device & MissionState::kPowerOff) == 0, dt);
    // The beacon: a double flash of red while it sends, as a beacon's; steady amber with only its power on; dark once off.
    const float beat = std::fmod(time, 1.6f);
    const glm::vec3 beacon = sending ? Bad() * (beat < 0.12f || (beat > 0.26f && beat < 0.38f) ? 1.0f : 0.06f)
                             : powered ? glm::vec3(0.7f, 0.42f, 0.08f)
                                       : glm::vec3(0.0f);
    SetGlow(scene, m_transmitter.beacon, beacon);
    SetGlow(scene, m_transmitter.senderLed, sending ? glm::vec3(0.9f, 0.55f, 0.08f) * (0.6f + 0.4f * std::sin(time * 23.0f)) : glm::vec3(0.0f));
    SetGlow(scene, m_transmitter.powerLed, powered ? Good() : glm::vec3(0.0f));
    const bool workable = state.stage == Stage::Find;
    interactions.SetEnabled(m_transmitter.lid.entity, workable && !open);
    interactions.SetEnabled(m_transmitter.senderBase, workable && open);
    interactions.SetEnabled(m_transmitter.powerBase, workable && open);
    Offer(interactions, m_transmitter.body, workable, "Use", "transmitter");
}

bool MissionProps::View(Device device, glm::vec3& eye, glm::vec3& target) const
{
    // Each from where somebody working it would have their head: square on to the board, a little over the console's switches,
    // and over the case looking down into it.
    switch (device)
    {
    case Device::Board:
        if (!m_board.box.IsValid())
        {
            return false;
        }
        target = m_board.at + m_board.turn * glm::vec3(0.0f, 0.0f, 0.0f);
        eye = m_board.at + m_board.turn * glm::vec3(0.0f, 0.02f, -0.82f);
        return true;
    case Device::Console:
        if (!m_terminal.body.IsValid() || !MissionPlan::AtConsole(m_kind))
        {
            return false;
        }
        target = m_terminal.at + m_terminal.turn * glm::vec3(0.0f, -0.04f, -0.18f);
        eye = m_terminal.at + m_terminal.turn * glm::vec3(0.0f, 0.2f, -0.78f);
        return true;
    case Device::Transmitter:
        if (!m_transmitter.body.IsValid())
        {
            return false;
        }
        target = m_transmitter.at + m_transmitter.turn * glm::vec3(0.0f, kCaseTop, -0.02f);
        eye = m_transmitter.at + m_transmitter.turn * glm::vec3(0.0f, 0.72f, -0.5f);
        return true;
    case Device::Keypad:
        if (!m_keypad.body.IsValid())
        {
            return false;
        }
        // Over the keypad, the terminal's screen in sight beside it.
        target = m_terminal.at + m_terminal.turn * glm::vec3(-0.35f, -0.12f, -0.12f);
        eye = m_terminal.at + m_terminal.turn * glm::vec3(-0.36f, 0.17f, -0.5f);
        return true;
    case Device::Cabinet:
        if (!m_cabinet.built)
        {
            return false;
        }
        // Standing in front of it, looking in at its switches.
        target = m_cabinet.at + m_cabinet.turn * glm::vec3(0.0f, MissionSpec::kCabinetPlinth + MissionSpec::kCabinetSize.y * 0.56f, 0.0f);
        eye = m_cabinet.at + m_cabinet.turn * glm::vec3(0.0f, 1.45f, -0.95f);
        return true;
    case Device::FuseBox:
        if (!m_fuseBox.built)
        {
            return false;
        }
        // Square on to it, its isolator and its holders both in sight.
        target = m_fuseBox.at + m_fuseBox.turn * glm::vec3(0.0f, -0.03f, 0.0f);
        eye = m_fuseBox.at + m_fuseBox.turn * glm::vec3(-0.03f, 0.05f, -0.55f);
        return true;
    case Device::Note:
        if (!m_note.paper.IsValid())
        {
            return false;
        }
        target = m_note.at;
        eye = m_note.at + m_note.turn * glm::vec3(0.0f, 0.5f, -0.24f);
        return true;
    case Device::Rack:
        if (!m_rack.built)
        {
            return false;
        }
        // Square on to the bay, a little over it -- or, the copy unit connected on the floor in front of it, back and down to it.
        if (m_rack.archive && m_rack.unitShown)
        {
            target = m_rack.at + m_rack.turn * glm::vec3(0.0f, -0.62f, -0.3f);
            eye = m_rack.at + m_rack.turn * glm::vec3(0.0f, 0.12f, -1.3f);
            return true;
        }
        target = m_rack.at + m_rack.turn * glm::vec3(0.0f, -0.02f, 0.0f);
        eye = m_rack.at + m_rack.turn * glm::vec3(0.0f, 0.22f, -0.72f);
        return true;
    case Device::Beacon:
        if (!m_beacon.built)
        {
            return false;
        }
        // In front of its box on the mast, its dish up over it in sight.
        target = m_beacon.at + m_beacon.turn * glm::vec3(0.0f, 1.55f, 0.0f);
        eye = m_beacon.at + m_beacon.turn * glm::vec3(0.15f, 1.75f, -1.15f);
        return true;
    case Device::Filler:
    case Device::Pump:
    case Device::Valves:
    {
        if (!m_plant.built)
        {
            return false;
        }
        // Square on to it, a little over it.
        const glm::vec3& at = device == Device::Filler ? m_plant.fillerAt : device == Device::Pump ? m_plant.pumpAt : m_plant.valvesAt;
        const glm::quat& turn = device == Device::Filler ? m_plant.fillerTurn : device == Device::Pump ? m_plant.pumpTurn : m_plant.valvesTurn;
        // (The pump from a little to one side and over it, its lever out towards whoever works it in sight.)
        if (device == Device::Pump)
        {
            target = at + turn * glm::vec3(0.0f, 0.06f, -0.18f);
            eye = at + turn * glm::vec3(0.3f, 0.32f, -0.95f);
            return true;
        }
        target = at + turn * glm::vec3(0.0f, -0.02f, 0.0f);
        eye = at + turn * glm::vec3(0.0f, 0.12f, device == Device::Valves ? -1.05f : -0.75f);
        return true;
    }
    case Device::Donor:
        if (!m_donor.built)
        {
            return false;
        }
        target = m_donor.at + m_donor.turn * glm::vec3(0.0f, -0.02f, 0.0f);
        eye = m_donor.at + m_donor.turn * glm::vec3(0.0f, 0.22f, -0.68f);
        return true;
    case Device::Drill:
    {
        // In front of it and a little to the lever's side, its carriage, its switch and its latch in sight, the mark on its column below.
        if (!m_drill.built || m_drill.drawnAt < 0)
        {
            return false;
        }
        const glm::vec3& at = m_outcropAt[static_cast<size_t>(m_drill.drawnAt)];
        const glm::quat& turn = m_outcropTurn[static_cast<size_t>(m_drill.drawnAt)];
        target = at + turn * glm::vec3(0.04f, 1.32f - m_drill.shownDrop * 0.5f, 0.0f);
        eye = at + turn * glm::vec3(0.32f, 1.62f, -0.95f);
        return true;
    }
    case Device::None:
    case Device::ShipTerminal: break;
    }
    return false;
}

std::vector<std::pair<Entity, glm::vec3>> MissionProps::Controls(Device device, const Scene& scene, const InteractionSystem& interactions, bool workableOnly) const
{
    std::vector<std::pair<Entity, glm::vec3>> controls;
    for (const Entity entity : m_controls)
    {
        const Transform* transform = scene.GetTransform(entity);
        const Interactable* interactable = interactions.Find(entity);
        if (transform != nullptr && interactable != nullptr && DeviceOf(entity) == device && (!workableOnly || interactable->enabled))
        {
            controls.emplace_back(entity, transform->position + transform->rotation * interactable->focusOffset);
        }
    }
    return controls;
}

std::vector<glm::vec3> MissionProps::ControlPoints(Device device, const Scene& scene, const InteractionSystem& interactions) const
{
    std::vector<glm::vec3> points;
    for (const auto& [entity, at] : Controls(device, scene, interactions, false))
    {
        points.push_back(at);
    }
    return points;
}

MissionProps::Device MissionProps::DeviceOf(Entity entity) const
{
    if (!entity.IsValid())
    {
        return Device::None;
    }
    if (m_board.box.IsValid() &&
        (entity == m_board.door.entity || entity == m_board.mainBase ||
         std::find(m_board.breakers.begin(), m_board.breakers.end(), entity) != m_board.breakers.end()))
    {
        return Device::Board;
    }
    if (m_terminal.body.IsValid() && std::find(m_terminal.plates.begin(), m_terminal.plates.end(), entity) != m_terminal.plates.end())
    {
        return Device::Console;
    }
    if (m_transmitter.body.IsValid() &&
        (entity == m_transmitter.lid.entity || entity == m_transmitter.senderBase || entity == m_transmitter.powerBase))
    {
        return Device::Transmitter;
    }
    if (m_keypad.body.IsValid() && std::find(m_keypad.keys.begin(), m_keypad.keys.end(), entity) != m_keypad.keys.end())
    {
        return Device::Keypad;
    }
    if (m_cabinet.built && (entity == m_cabinet.door.entity || entity == m_cabinet.main.entity || entity == m_cabinet.standby.entity ||
                            entity == m_cabinet.changeover.entity))
    {
        return Device::Cabinet;
    }
    if (m_rack.built && (entity == m_rack.cover.entity || entity == m_rack.sled || entity == m_rack.board || entity == m_rack.port || entity == m_rack.unit))
    {
        return Device::Rack;
    }
    if (m_donor.built && (entity == m_donor.hatch.entity || entity == m_donor.board))
    {
        return Device::Donor;
    }
    if (m_drill.built && (entity == m_drill.switchBase || entity == m_drill.feedLever || entity == m_drill.latch))
    {
        return Device::Drill;
    }
    if (m_beacon.built && (entity == m_beacon.bearingKnob || entity == m_beacon.tiltKnob || entity == m_beacon.switchBase))
    {
        return Device::Beacon;
    }
    if (m_plant.built)
    {
        if (entity == m_plant.cap.entity || entity == m_plant.mouth)
        {
            return Device::Filler;
        }
        if (entity == m_plant.lever.entity)
        {
            return Device::Pump;
        }
        for (const Moving& wheel : m_plant.wheels)
        {
            if (entity == wheel.entity)
            {
                return Device::Valves;
            }
        }
    }
    if (m_fuseBox.built)
    {
        const auto carrier = [&](const Moving& part) { return part.entity == entity; };
        if (entity == m_fuseBox.isolator.entity || std::find(m_fuseBox.screws.begin(), m_fuseBox.screws.end(), entity) != m_fuseBox.screws.end() ||
            std::any_of(m_fuseBox.carriers.begin(), m_fuseBox.carriers.end(), carrier))
        {
            return Device::FuseBox;
        }
    }
    return Device::None;
}

bool MissionProps::Workable(Device device, const MissionState& state) const
{
    switch (device)
    {
    case Device::Board: return m_board.box.IsValid() && MissionRules::CanRestorePower(state);
    case Device::Console:
        return MissionPlan::AtConsole(m_kind) && state.supplied && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading);
    case Device::Transmitter: return m_transmitter.body.IsValid() && state.stage == MissionState::Stage::Find;
    case Device::Keypad: return m_secured && !state.unlocked && state.powered && state.supplied && state.stage == MissionState::Stage::Find;
    case Device::FuseBox: return m_fuseBox.built && !state.supplied && state.stage == MissionState::Stage::Find;
    case Device::Cabinet:
        return m_cabinet.built && !state.fed && state.stage != MissionState::Stage::None && state.stage != MissionState::Stage::Over;
    case Device::Note: return m_note.paper.IsValid() && state.stage != MissionState::Stage::None && state.stage != MissionState::Stage::Over;
    case Device::Rack:
        return m_rack.built && (state.stage == MissionState::Stage::Find || ((state.rack & MissionState::kRackUnit) != 0u && state.stage == MissionState::Stage::Carry));
    case Device::Beacon: return m_beacon.built && state.stage == MissionState::Stage::Find && MissionRules::NextBeaconPart(state) >= 2;
    case Device::Drill: return m_drill.built && state.stage == MissionState::Stage::Find && state.drillAt != 0;
    case Device::Filler: return m_plant.built && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading) && (state.plant & MissionState::kFueled) == 0u;
    case Device::Pump: return m_plant.built && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading) && state.primed < MissionSpec::kPrimeStrokes;
    case Device::Valves: return m_plant.built && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading);
    case Device::Donor: return m_donor.built && state.stage == MissionState::Stage::Find && (state.rack & MissionState::kDonorTaken) == 0u;
    case Device::None:
    case Device::ShipTerminal: break;
    }
    return false;
}

glm::vec3 MissionProps::Good() const
{
    return m_colourSafe ? glm::vec3(0.1f, 0.5f, 0.95f) : glm::vec3(0.1f, 0.85f, 0.25f);
}

glm::vec3 MissionProps::Bad() const
{
    return m_colourSafe ? glm::vec3(0.95f, 0.45f, 0.02f) : glm::vec3(0.95f, 0.08f, 0.05f);
}

void MissionProps::Hover(Scene& scene, Entity entity)
{
    if (entity == m_hovered)
    {
        return;
    }
    if (m_hovered.IsValid())
    {
        SetGlow(scene, m_hovered, glm::vec3(0.0f));
    }
    m_hovered = entity;
    if (m_hovered.IsValid())
    {
        SetGlow(scene, m_hovered, glm::vec3(0.16f, 0.12f, 0.04f));
    }
}

void MissionProps::ShowControls(Scene& scene, Device device, float strength)
{
    for (const Entity entity : m_controls)
    {
        if (entity != m_hovered && DeviceOf(entity) == device)
        {
            SetGlow(scene, entity, glm::vec3(0.12f, 0.09f, 0.03f) * std::clamp(strength, 0.0f, 1.0f));
        }
    }
}

void MissionProps::Reach(InteractionSystem& interactions, bool aboard)
{
    if (m_console.IsValid())
    {
        if (Interactable* interactable = interactions.Find(m_console))
        {
            interactable->enabled = m_consoleLive && aboard;
        }
    }
}

// --- A survey's markers (Phase 6) ---------------------------------------------------------------------------------------------

namespace
{

// A marker, in its own frame (its foot on the ground, up +y, whoever works it standing at its -z): its stake from under the ground up
// to its head, the collar its legs hang from, and the legs -- each a sleeve, a clamp at the sleeve's foot and a leg sliding out of it.
constexpr float kStakeLow = -0.25f;
constexpr float kStakeHigh = 1.05f;
constexpr float kCollarHeight = 0.8f;
constexpr float kSleeveLength = 0.45f;
constexpr float kSlideLength = 0.75f;
constexpr float kFoldedReach = 0.76f;  // (a leg folded: its slide in, hanging along the stake)
constexpr float kOutReach = 1.0f;      // (kicked out, slid out to its shortest -- each clamp's step longer)
constexpr float kReachStep = 0.05f;
constexpr float kDipStep = 0.05f;      // (the ground down under a foot, a step)
constexpr glm::vec3 kHeadSize{0.2f, 0.12f, 0.14f};
constexpr float kHeadHeight = 1.11f;
constexpr float kVialRadius = 0.04f;

const Material kMarkerPaint = Material::Diffuse({0.85f, 0.42f, 0.06f}, 0.5f);   // survey orange
const Material kMarkerTube = Material::Metal({0.7f, 0.71f, 0.72f}, 0.32f);       // aluminium
const Material kFlagCloth = Material::Diffuse({0.95f, 0.35f, 0.05f}, 0.85f);

glm::vec3 LegDirection(int leg)
{
    const glm::vec2 way = MissionRules::LegWay(leg);
    return {way.x, 0.0f, way.y};
}

} // namespace

Entity MissionProps::PointFlag(int marker) const
{
    return marker >= 0 && marker < static_cast<int>(m_survey.size()) ? m_survey[static_cast<size_t>(marker)].pin : Entity{};
}

void MissionProps::BuildMarkers(Scene& scene, MeshLibrary& meshes, InteractionSystem& interactions, const MissionPlan& plan)
{
    const MeshHandle pinMesh = meshes.Upload(Primitives::Box({0.012f, 0.62f, 0.012f}), "survey_pin");
    const MeshHandle flagMesh = meshes.Upload(Primitives::Box({0.2f, 0.12f, 0.004f}), "survey_flag");
    const MeshHandle stakeMesh = meshes.Upload(Primitives::Box({0.034f, kStakeHigh - kStakeLow, 0.034f}), "survey_stake");
    const MeshHandle collarMesh = meshes.Upload(Primitives::Box({0.075f, 0.055f, 0.075f}), "survey_collar");
    const MeshHandle headMesh = meshes.Upload(Primitives::Box(kHeadSize), "survey_head");
    const MeshHandle lampMesh = meshes.Upload(Primitives::Box({0.034f, 0.034f, 0.01f}), "survey_lamp");
    const MeshHandle baseMesh = meshes.Upload(Primitives::Box({0.04f, 0.04f, 0.012f}), "survey_switch");
    const MeshHandle leverMesh = meshes.Upload(Boxes({{{0.012f, 0.012f, 0.045f}, {0.0f, 0.0f, -0.0225f}}, {{0.018f, 0.018f, 0.012f}, {0.0f, 0.0f, -0.045f}}}), "survey_lever");
    const MeshHandle vialMesh = meshes.Upload(Primitives::Cylinder(kVialRadius, 0.01f, 24), "survey_vial");
    const MeshHandle ringMesh = meshes.Upload(Primitives::Cylinder(0.014f, 0.002f, 20), "survey_ring");
    const MeshHandle bubbleMesh = meshes.Upload(Primitives::Sphere(0.009f, 12, 8), "survey_bubble");
    const MeshHandle sleeveMesh = meshes.Upload(Primitives::Box({0.024f, kSleeveLength, 0.024f}), "survey_sleeve");
    const MeshHandle clampMesh = meshes.Upload(Primitives::Box({0.042f, 0.05f, 0.042f}), "survey_clamp");
    const MeshHandle slideMesh = meshes.Upload(Primitives::Box({0.016f, kSlideLength, 0.016f}), "survey_slide");
    Material glass = kGlassMaterial;
    Material ring = Material::Diffuse({0.1f, 0.1f, 0.1f}, 0.4f);
    Material bubble = Material::Diffuse({0.85f, 0.95f, 0.75f}, 0.2f);
    bubble.emissive = {0.25f, 0.3f, 0.2f};
    Material vial = Material::Diffuse({0.55f, 0.75f, 0.35f}, 0.15f); // (the green of a level's spirit)
    vial.emissive = {0.06f, 0.09f, 0.03f};
    for (size_t m = 0; m < std::min<size_t>(plan.markers.size(), MissionSpec::kMaxMarkers); ++m)
    {
        SurveyMarker one;
        one.foot = plan.markers[m];
        // (Turned by its seed and which it is: each stands its own way.)
        const uint32_t h = (plan.seed * 2654435761u) ^ (static_cast<uint32_t>(m + 1) * 0x9E3779B9u);
        one.turn = ThingTurn(static_cast<float>((h >> 8) & 0xFFFFu) / 65535.0f * glm::two_pi<float>());
        // The point's flag on its pin, pushed into the ground where the marker goes.
        one.pin = Part(scene, "survey_pin", pinMesh, kSteelMaterial, one.foot, one.turn, {0.0f, 0.26f, 0.0f});
        one.flag = Part(scene, "survey_flag", flagMesh, kFlagCloth, one.foot, one.turn, {0.1f, 0.5f, 0.0f});
        Control(interactions, one.pin, InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerStake,
                {0.0f, 0.1f, 0.0f}, 2.4f);
        // The marker, out of sight until it is planted.
        one.stake = Part(scene, "survey_stake", stakeMesh, kMarkerPaint, one.foot, one.turn, glm::vec3(0.0f));
        one.collar = Part(scene, "survey_collar", collarMesh, kMarkerTube, one.foot, one.turn, glm::vec3(0.0f));
        one.head = Part(scene, "survey_head", headMesh, kMarkerPaint, one.foot, one.turn, glm::vec3(0.0f));
        one.lamp = Part(scene, "survey_lamp", lampMesh, glass, one.foot, one.turn, glm::vec3(0.0f), false);
        one.switchBase = Part(scene, "survey_switch", baseMesh, kLeverMaterial, one.foot, one.turn, glm::vec3(0.0f), false);
        one.lever = Part(scene, "survey_lever", leverMesh, kSteelMaterial, one.foot, one.turn, glm::vec3(0.0f), false);
        one.vial = Part(scene, "survey_vial", vialMesh, vial, one.foot, one.turn, glm::vec3(0.0f), false);
        one.ring = Part(scene, "survey_ring", ringMesh, ring, one.foot, one.turn, glm::vec3(0.0f), false);
        one.bubble = Part(scene, "survey_bubble", bubbleMesh, bubble, one.foot, one.turn, glm::vec3(0.0f), false);
        for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
        {
            const size_t l = static_cast<size_t>(leg);
            one.sleeves[l] = Part(scene, "survey_sleeve", sleeveMesh, kMarkerPaint, one.foot, one.turn, glm::vec3(0.0f));
            one.clamps[l] = Part(scene, "survey_clamp", clampMesh, kLeverMaterial, one.foot, one.turn, glm::vec3(0.0f));
            one.slides[l] = Part(scene, "survey_slide", slideMesh, kMarkerTube, one.foot, one.turn, glm::vec3(0.0f));
            // (Worked as it stands, by whoever looks at the part and presses: no close-up -- FIX 759.)
            Control(interactions, one.sleeves[l], InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerLeg + leg,
                    glm::vec3(0.0f), 2.2f, false);
            Control(interactions, one.clamps[l], InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerClamp + leg,
                    glm::vec3(0.0f), 2.2f, false);
        }
        Control(interactions, one.stake, InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerStake,
                {0.0f, -0.15f, 0.0f}, 2.2f, false);
        Control(interactions, one.switchBase, InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerSwitch,
                glm::vec3(0.0f), 2.2f, false);
        for (const Entity part : {one.stake, one.collar, one.head, one.lamp, one.switchBase, one.lever, one.vial, one.ring, one.bubble})
        {
            SetVisible(scene, part, false);
        }
        for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
        {
            const size_t l = static_cast<size_t>(leg);
            SetVisible(scene, one.sleeves[l], false);
            SetVisible(scene, one.clamps[l], false);
            SetVisible(scene, one.slides[l], false);
        }
        m_survey.push_back(one);
    }
}

bool MissionProps::MarkerPart(Entity entity) const
{
    for (const SurveyMarker& one : m_survey)
    {
        if (entity == one.stake || entity == one.switchBase || std::find(one.sleeves.begin(), one.sleeves.end(), entity) != one.sleeves.end() ||
            std::find(one.clamps.begin(), one.clamps.end(), entity) != one.clamps.end())
        {
            return true;
        }
    }
    return false;
}

void MissionProps::BuildCrate(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const VehicleProp& shuttle, size_t markers)
{
    // On the right-hand bench at the back of the cabin, strapped down: an open crate the length of a marker, lying in it side by side.
    // (In the shuttle's frame: its cabin from x -1.9 to 1.9, its deck 0.7 up, the bench's top 0.45 over that, from z -3.2 to 1.3.)
    if (!shuttle.Built())
    {
        return;
    }
    const CinePose& home = shuttle.Home();
    const glm::vec3 size{0.64f, 0.3f, 1.38f};
    const glm::vec3 middle{1.55f, 0.7f + 0.45f + size.y * 0.5f, 0.56f};
    const float wall = 0.025f;
    const MeshHandle crateMesh =
        meshes.Upload(Boxes({{{size.x, wall, size.z}, {0.0f, -size.y * 0.5f + wall * 0.5f, 0.0f}},
                             {{wall, size.y, size.z}, {size.x * 0.5f - wall * 0.5f, 0.0f, 0.0f}},
                             {{wall, size.y, size.z}, {-size.x * 0.5f + wall * 0.5f, 0.0f, 0.0f}},
                             {{size.x - wall * 2.0f, size.y, wall}, {0.0f, 0.0f, size.z * 0.5f - wall * 0.5f}},
                             {{size.x - wall * 2.0f, size.y, wall}, {0.0f, 0.0f, -size.z * 0.5f + wall * 0.5f}},
                             // (Its straps across it, over the bench's edge.)
                             {{size.x + 0.01f, 0.012f, 0.05f}, {0.0f, size.y * 0.5f - 0.02f, size.z * 0.3f}},
                             {{size.x + 0.01f, 0.012f, 0.05f}, {0.0f, size.y * 0.5f - 0.02f, -size.z * 0.3f}}}),
                      "survey_crate");
    const glm::vec3 at = home.Apply(middle);
    Part(scene, "survey_crate", crateMesh, kCaseMaterial, at, home.rotation, glm::vec3(0.0f));
    // Solid: its floor and its sides, for what is put in it to lie in it.
    Collider(physics, {size.x, wall, size.z}, home.Apply(middle + glm::vec3(0.0f, -size.y * 0.5f + wall * 0.5f, 0.0f)), home.rotation);
    Collider(physics, {wall, size.y, size.z}, home.Apply(middle + glm::vec3(size.x * 0.5f - wall * 0.5f, 0.0f, 0.0f)), home.rotation);
    Collider(physics, {wall, size.y, size.z}, home.Apply(middle + glm::vec3(-size.x * 0.5f + wall * 0.5f, 0.0f, 0.0f)), home.rotation);
    Collider(physics, {size.x, size.y, wall}, home.Apply(middle + glm::vec3(0.0f, 0.0f, size.z * 0.5f - wall * 0.5f)), home.rotation);
    Collider(physics, {size.x, size.y, wall}, home.Apply(middle + glm::vec3(0.0f, 0.0f, -size.z * 0.5f + wall * 0.5f)), home.rotation);
    // Where its markers lie: three across, a second row over the first.
    m_crateTurn = home.rotation;
    for (size_t m = 0; m < markers; ++m)
    {
        const float across = (static_cast<float>(m % 3) - 1.0f) * 0.19f;
        const float up = -size.y * 0.5f + wall + 0.08f + static_cast<float>(m / 3) * 0.15f;
        m_crateSlots.push_back(home.Apply(middle + glm::vec3(across, up, 0.0f)));
    }
}

void MissionProps::PlaceOn(Scene& scene, Entity entity, const glm::vec3& foot, const glm::quat& frame, const glm::vec3& local, const glm::quat& spin) const
{
    if (Transform* transform = scene.GetTransform(entity))
    {
        transform->position = foot + frame * local;
        transform->rotation = frame * spin;
    }
}

void MissionProps::ShowMarkers(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt)
{
    using Stage = MissionState::Stage;
    const bool live = state.stage != Stage::None && state.stage != Stage::Over;
    const bool enough = MissionRules::MarkersWorking(state) >= MissionSpec::kMarkersNeeded;
    const auto ease = [&](float& value, float target, float rate)
    {
        value = value < target ? std::min(value + dt * rate, target) : std::max(value - dt * rate, target);
    };
    for (size_t m = 0; m < m_survey.size(); ++m)
    {
        SurveyMarker& one = m_survey[m];
        const MissionState::Marker& marker = state.survey[m];
        const bool planted = (marker.setup & MissionState::kPlanted) != 0u;
        const bool packed = (marker.setup & MissionState::kPacked) != 0u;
        const bool fallen = (marker.setup & MissionState::kFallen) != 0u;
        const bool on = (marker.setup & MissionState::kOn) != 0u;
        const bool taken = ((state.readings >> m) & 1u) != 0u;
        const bool working = MissionRules::MarkerWorking(marker);
        const int index = static_cast<int>(m);

        // The point's flag: there until a marker is planted at it; pressed to plant one.
        SetVisible(scene, one.pin, !planted && !packed);
        SetVisible(scene, one.flag, !planted && !packed);
        Offer(interactions, one.pin, live && !planted && !packed, "Plant marker", "at survey point");

        // The marker: out of sight until planted, and again once packed.
        if (planted != one.shown)
        {
            one.shown = planted;
            for (const Entity part : {one.stake, one.collar, one.head, one.lamp, one.switchBase, one.lever, one.vial, one.ring, one.bubble})
            {
                SetVisible(scene, part, planted);
            }
            for (size_t l = 0; l < one.sleeves.size(); ++l)
            {
                SetVisible(scene, one.sleeves[l], planted);
                SetVisible(scene, one.clamps[l], planted);
                SetVisible(scene, one.slides[l], planted);
            }
            // (Pushed in from where it was held, a quarter of a metre, as it is shown.)
            one.plant = planted ? 0.0f : -1.0f;
        }
        if (!planted)
        {
            continue;
        }
        // What is shown, a little at a time: pushed in, its legs out and slid to their lengths, its switch over, fallen over.
        ease(one.plant, 1.0f, 2.5f);
        ease(one.fall, fallen ? 1.0f : 0.0f, fallen ? 3.0f : 1.6f);
        ease(one.lever01, on ? 1.0f : 0.0f, 9.0f);
        for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
        {
            const size_t l = static_cast<size_t>(leg);
            const bool legOut = (marker.setup & (MissionState::kLegOut << leg)) != 0u;
            ease(one.out[l], legOut ? 1.0f : 0.0f, 3.0f);
            const float reach = kOutReach + kReachStep * static_cast<float>(MissionRules::LegLength(marker, leg));
            ease(one.reach[l], legOut ? reach : kFoldedReach, 0.8f);
        }
        const glm::vec2 lean = MissionRules::MarkerLean(marker);
        one.lean += (lean - one.lean) * std::min(dt * 6.0f, 1.0f);

        // Its frame: its foot, sunk as it is pushed in; turned its way, then leaning as its legs have it (standing on them) -- or
        // fallen over away from whoever works it, pulled half out of the ground.
        const float leanAmount = glm::length(one.lean) * glm::smoothstep(0.0f, 1.0f, (one.out[0] + one.out[1] + one.out[2]) / 3.0f);
        glm::quat tilt{1.0f, 0.0f, 0.0f, 0.0f};
        if (glm::length(one.lean) > 1.0e-3f)
        {
            const glm::vec3 toward = glm::normalize(glm::vec3(one.lean.x, 0.0f, one.lean.y));
            tilt = glm::angleAxis(leanAmount * 0.03f, glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), toward)));
        }
        const float fall = one.fall * one.fall * (3.0f - 2.0f * one.fall);
        const glm::quat frame = one.turn * glm::slerp(tilt, glm::angleAxis(1.5f, glm::vec3(1.0f, 0.0f, 0.0f)), fall);
        const glm::vec3 foot = one.foot + glm::vec3(0.0f, (1.0f - one.plant) * 0.25f + fall * (0.04f - kStakeLow * 0.0f), 0.0f) +
                               one.turn * glm::vec3(0.0f, 0.0f, fall * -kStakeLow);
        const glm::quat none{1.0f, 0.0f, 0.0f, 0.0f};
        PlaceOn(scene, one.stake, foot, frame, {0.0f, (kStakeLow + kStakeHigh) * 0.5f, 0.0f}, none);
        PlaceOn(scene, one.collar, foot, frame, {0.0f, kCollarHeight, 0.0f}, none);
        PlaceOn(scene, one.head, foot, frame, {0.0f, kHeadHeight, 0.0f}, none);
        PlaceOn(scene, one.lamp, foot, frame, {0.055f, kHeadHeight + 0.012f, -kHeadSize.z * 0.5f - 0.004f}, none);
        PlaceOn(scene, one.switchBase, foot, frame, {-0.05f, kHeadHeight, -kHeadSize.z * 0.5f - 0.005f}, none);
        PlaceOn(scene, one.lever, foot, frame, {-0.05f, kHeadHeight, -kHeadSize.z * 0.5f - 0.01f},
                glm::angleAxis(glm::mix(-0.55f, 0.55f, one.lever01), glm::vec3(1.0f, 0.0f, 0.0f)));
        const float top = kHeadHeight + kHeadSize.y * 0.5f;
        PlaceOn(scene, one.vial, foot, frame, {0.0f, top + 0.005f, 0.0f}, none);
        PlaceOn(scene, one.ring, foot, frame, {0.0f, top + 0.011f, 0.0f}, none);
        // The bubble: to the high side of the vial -- away from the way it leans -- and in the ring when it is level.
        glm::vec2 bubble = -one.lean * 0.012f;
        if (glm::length(bubble) > kVialRadius - 0.012f)
        {
            bubble = glm::normalize(bubble) * (kVialRadius - 0.012f);
        }
        PlaceOn(scene, one.bubble, foot, frame, {bubble.x, top + 0.013f, bubble.y}, none);
        // Each leg from the collar: folded, hanging along the stake; kicked out, swung out until its foot is on the ground -- the
        // ground under it as far down as it is there.
        for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
        {
            const size_t l = static_cast<size_t>(leg);
            const glm::vec3 way = LegDirection(leg);
            const float reach = one.reach[l];
            const float drop = kCollarHeight + kDipStep * static_cast<float>(MissionRules::GroundUnder(marker, leg));
            const float outAngle = std::acos(std::clamp(drop / std::max(reach, 0.01f), 0.0f, 1.0f));
            const float angle = glm::mix(0.07f, std::max(outAngle, 0.1f), one.out[l] * one.out[l] * (3.0f - 2.0f * one.out[l]));
            const glm::vec3 down = way * std::sin(angle) - glm::vec3(0.0f, std::cos(angle), 0.0f);
            const glm::quat spin = glm::rotation(glm::vec3(0.0f, -1.0f, 0.0f), down);
            const glm::vec3 hinge = glm::vec3(0.0f, kCollarHeight, 0.0f) + way * 0.035f;
            PlaceOn(scene, one.sleeves[l], foot, frame, hinge + down * (kSleeveLength * 0.5f), spin);
            PlaceOn(scene, one.clamps[l], foot, frame, hinge + down * kSleeveLength, spin);
            PlaceOn(scene, one.slides[l], foot, frame, hinge + down * (reach - kSlideLength * 0.5f), spin);
            // (Its legs not while it is reading -- a nudge would spoil it -- but folded again once its reading is taken, to pack it.)
            const bool legOut = (marker.setup & (MissionState::kLegOut << leg)) != 0u;
            const bool adjustable = live && !fallen && (!working || taken);
            Offer(interactions, one.sleeves[l], adjustable, legOut ? "Fold" : "Kick out", "leg");
            Offer(interactions, one.clamps[l], adjustable && !taken && legOut, "Lengthen", "leg");
        }
        Offer(interactions, one.stake, live && (fallen || MissionRules::MarkerPackable(state, index)), fallen ? "Stand up" : "Pack up", "marker");
        Offer(interactions, one.switchBase, live && !fallen, on ? "Switch off" : "Switch on", "marker");

        // Its lamp: dark while off; switched on, a quick amber blink while it cannot read (its legs, its level, fallen); blue and slow
        // while it waits for enough others; a bright blink each second while it reads; and steady once its reading is taken.
        glm::vec3 glow{0.0f};
        if (on && live)
        {
            const glm::vec3 waiting = m_colourSafe ? glm::vec3(0.5f, 0.5f, 0.48f) : glm::vec3(0.12f, 0.35f, 0.8f);
            glow = taken     ? Good()
                   : !working ? glm::vec3(0.95f, 0.55f, 0.05f) * (std::fmod(time * 3.0f, 1.0f) < 0.5f ? 1.0f : 0.1f)
                   : !enough  ? waiting * (0.6f + 0.4f * std::sin(time * 2.0f + static_cast<float>(m)))
                              : waiting * (std::fmod(time + static_cast<float>(m) * 0.3f, 1.0f) < 0.18f ? 2.2f : 0.7f);
        }
        else if (taken)
        {
            glow = Good() * 0.5f;
        }
        SetGlow(scene, one.lamp, glow);
    }
}

// --- A server rack's drive bay (Phase 6) -----------------------------------------------------------------------------------------

namespace
{

// The bay, in its own frame (its middle; its front out along -z): its cover hinged along its foot, the drive's sled in its left half
// with the board on top of it, the port and the lamp on the right.
constexpr glm::vec3 kSledSize{0.2f, 0.09f, 0.13f};
constexpr glm::vec3 kSledAt{-0.1f, -0.02f, 0.0f};
constexpr glm::vec3 kPortAt{0.12f, -0.035f, -0.075f};
constexpr glm::vec3 kUnitSize{0.45f, 0.3f, 0.32f};
constexpr glm::vec3 kUnitLocal{0.0f, -MissionSpec::kBayHeight + 0.15f, -0.45f}; // (its middle, on the floor in front of the rack)
const Material kBoardGood = Material::Diffuse({0.1f, 0.34f, 0.14f}, 0.4f);
const Material kBoardBurnt = Material::Diffuse({0.09f, 0.06f, 0.04f}, 0.8f);
const Material kRackSteel = Material::Metal({0.12f, 0.13f, 0.14f}, 0.45f);

// The bay's housing: open at the front.
MeshData Housing()
{
    const glm::vec3 b = MissionSpec::kBaySize;
    return Boxes({{{b.x, b.y, 0.01f}, {0.0f, 0.0f, b.z * 0.5f - 0.005f}},
                  {{0.01f, b.y, b.z}, {b.x * 0.5f - 0.005f, 0.0f, 0.0f}},
                  {{0.01f, b.y, b.z}, {-b.x * 0.5f + 0.005f, 0.0f, 0.0f}},
                  {{b.x, 0.01f, b.z}, {0.0f, b.y * 0.5f - 0.005f, 0.0f}},
                  {{b.x, 0.01f, b.z}, {0.0f, -b.y * 0.5f + 0.005f, 0.0f}}});
}

// A cover hinged along its foot, made about its hinge: a panel with a pull at its top.
MeshData Cover()
{
    const glm::vec3 b = MissionSpec::kBaySize;
    return Boxes({{{b.x - 0.02f, b.y - 0.01f, 0.01f}, {0.0f, (b.y - 0.01f) * 0.5f, 0.0f}}, {{0.08f, 0.014f, 0.02f}, {0.0f, b.y - 0.03f, -0.012f}}});
}

} // namespace

glm::vec3 MissionProps::UnitAt() const
{
    return m_rack.at + m_rack.turn * kUnitLocal;
}

void MissionProps::BuildRack(Scene& scene, MeshLibrary& meshes, InteractionSystem& interactions, const MissionPlan& plan)
{
    const glm::vec3 b = MissionSpec::kBaySize;
    const MeshHandle housingMesh = meshes.Upload(Housing(), "rack_bay");
    const MeshHandle coverMesh = meshes.Upload(Cover(), "rack_bay_cover");
    m_rack.built = true;
    m_rack.damaged = plan.data == MissionPlan::Data::Damaged;
    m_rack.archive = plan.data == MissionPlan::Data::Archive;
    m_rack.at = plan.terminal;
    m_rack.turn = ThingTurn(plan.terminalYaw);
    const glm::vec3& at = m_rack.at;
    const glm::quat& turn = m_rack.turn;
    m_rack.housing = Part(scene, "rack_bay", housingMesh, kRackSteel, at, turn, glm::vec3(0.0f));
    Control(interactions, m_rack.housing, InteractionKind::Device, static_cast<int>(Device::Rack), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
    m_rack.cover = Mover(scene, "rack_bay_cover", coverMesh, kPanelMaterial, at, turn, {0.0f, -b.y * 0.5f + 0.005f, -b.z * 0.5f - 0.006f},
                         {1.0f, 0.0f, 0.0f}, 0.0f, -1.45f, 4.0f);
    Control(interactions, m_rack.cover.entity, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackCover, {0.0f, b.y * 0.8f, 0.0f}, 1.9f,
            true);
    // The drive on its sled, its handle out at the front; its board along its top.
    const MeshHandle sledMesh = meshes.Upload(Boxes({{kSledSize, glm::vec3(0.0f)}, {{0.12f, 0.03f, 0.02f}, {0.0f, 0.0f, -kSledSize.z * 0.5f - 0.01f}}}), "rack_sled");
    m_rack.sled = Part(scene, "rack_sled", sledMesh, kLeverMaterial, at, turn, kSledAt);
    Control(interactions, m_rack.sled, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackSled, {0.0f, 0.0f, -kSledSize.z * 0.5f}, 1.9f, true);
    m_rack.board = Part(scene, "rack_board", meshes.Upload(Primitives::Box({0.17f, 0.006f, 0.11f}), "rack_board"), m_rack.damaged ? kBoardBurnt : kBoardGood, at,
                        turn, kSledAt + glm::vec3(0.0f, kSledSize.y * 0.5f + 0.004f, 0.0f), false);
    Control(interactions, m_rack.board, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackSlot, glm::vec3(0.0f), 1.9f, true);
    m_rack.led = Part(scene, "rack_led", meshes.Upload(Primitives::Box({0.018f, 0.018f, 0.008f}), "rack_led"), kGlassMaterial, at, turn,
                      {0.18f, 0.05f, -b.z * 0.5f + 0.01f}, false);
    // The port, its surround yellow: what the copy unit's cable goes into.
    m_rack.port = Part(scene, "rack_port", meshes.Upload(Primitives::Box({0.06f, 0.035f, 0.012f}), "rack_port"), kYellowMaterial, at, turn, kPortAt, false);
    Control(interactions, m_rack.port, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackPort, glm::vec3(0.0f), 1.9f, true);
    if (m_rack.archive)
    {
        // The copy unit, out of sight until it is connected: on the floor in front of the rack, its cable up to the port.
        m_rack.unit = Part(scene, "rack_unit", meshes.Upload(Primitives::Box(kUnitSize), "rack_unit"), Material::Diffuse({0.24f, 0.27f, 0.2f}, 0.6f), at, turn,
                           kUnitLocal);
        Control(interactions, m_rack.unit, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackUnit, {0.0f, kUnitSize.y * 0.5f, 0.0f}, 2.2f,
                true);
        m_rack.unitLed = Part(scene, "rack_unit_led", meshes.Upload(Primitives::Box({0.03f, 0.012f, 0.03f}), "rack_unit_led"), kGlassMaterial, at, turn,
                              kUnitLocal + glm::vec3(0.15f, kUnitSize.y * 0.5f + 0.006f, -0.1f), false);
        const glm::vec3 from = kPortAt + glm::vec3(0.0f, 0.0f, -0.01f);
        const glm::vec3 to = kUnitLocal + glm::vec3(0.1f, kUnitSize.y * 0.5f, 0.05f);
        const glm::vec3 along = to - from;
        m_rack.cable = scene.CreateMeshEntity("rack_cable", Transform{}, meshes.Upload(Primitives::Box({0.012f, glm::length(along), 0.012f}), "rack_cable"),
                                              Material::Diffuse({0.04f, 0.04f, 0.04f}, 0.6f));
        m_parts.push_back(m_rack.cable);
        if (Transform* transform = scene.GetTransform(m_rack.cable))
        {
            transform->position = at + turn * ((from + to) * 0.5f);
            transform->rotation = turn * glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(along));
        }
        for (const Entity part : {m_rack.unit, m_rack.unitLed, m_rack.cable})
        {
            SetVisible(scene, part, false);
        }
    }
    // A damaged drive's spare: another rack's service hatch, a board behind it.
    if (m_rack.damaged)
    {
        m_donor.built = true;
        m_donor.at = plan.donor;
        m_donor.turn = ThingTurn(plan.donorYaw);
        m_donor.housing = Part(scene, "rack_donor", housingMesh, kRackSteel, m_donor.at, m_donor.turn, glm::vec3(0.0f));
        Control(interactions, m_donor.housing, InteractionKind::Device, static_cast<int>(Device::Donor), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
        m_donor.hatch = Mover(scene, "rack_donor_hatch", coverMesh, kPanelMaterial, m_donor.at, m_donor.turn, {0.0f, -b.y * 0.5f + 0.005f, -b.z * 0.5f - 0.006f},
                              {1.0f, 0.0f, 0.0f}, 0.0f, -1.45f, 4.0f);
        Control(interactions, m_donor.hatch.entity, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kDonorHatch, {0.0f, b.y * 0.8f, 0.0f}, 1.9f,
                true);
        m_donor.board = Part(scene, "rack_donor_board", meshes.Upload(Primitives::Box({0.17f, 0.006f, 0.11f}), "rack_board"), kBoardGood, m_donor.at, m_donor.turn,
                             {0.0f, -0.03f, -0.01f}, false);
        Control(interactions, m_donor.board, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kDonorBoard, glm::vec3(0.0f), 1.9f, true);
    }
}

void MissionProps::ShowRack(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt)
{
    using Stage = MissionState::Stage;
    const bool find = state.stage == Stage::Find;
    const bool cover = (state.rack & MissionState::kRackCover) != 0u;
    const bool sledOut = (state.rack & MissionState::kRackSled) != 0u;
    const bool good = (state.rack & MissionState::kRackBoard) != 0u;
    const bool unit = (state.rack & MissionState::kRackUnit) != 0u;
    const bool pulled = !m_rack.archive && (state.stage == Stage::Carry || state.stage == Stage::Over);
    Swing(scene, m_rack.cover, cover, dt);
    // The sled: in, drawn out to its board, gone once pulled.
    m_rack.sledOut += ((sledOut ? 1.0f : 0.0f) - m_rack.sledOut) * std::min(dt * 6.0f, 1.0f);
    const glm::vec3 sledAt = kSledAt + glm::vec3(0.0f, 0.0f, -m_rack.sledOut * 0.13f);
    if (Transform* transform = scene.GetTransform(m_rack.sled))
    {
        transform->position = m_rack.at + m_rack.turn * sledAt;
    }
    if (Transform* transform = scene.GetTransform(m_rack.board))
    {
        transform->position = m_rack.at + m_rack.turn * (sledAt + glm::vec3(0.0f, kSledSize.y * 0.5f + 0.004f, 0.0f));
    }
    SetVisible(scene, m_rack.sled, !pulled);
    SetVisible(scene, m_rack.board, !pulled);
    if (MeshRenderer* renderer = scene.GetMeshRenderer(m_rack.board); renderer != nullptr && good && m_rack.damaged)
    {
        renderer->material = kBoardGood;
    }
    // Its lamp: green, the drive good; flashing red, faulted; blue blinking as it copies; dark with no power or once pulled.
    const bool powered = state.powered && state.fed;
    glm::vec3 led{0.0f};
    if (powered && !pulled)
    {
        led = !good ? Bad() * (std::fmod(time * 2.5f, 1.0f) < 0.5f ? 1.0f : 0.1f)
              : unit && state.stage == Stage::Downloading ? glm::vec3(0.15f, 0.4f, 0.95f) * (std::fmod(time * 4.0f, 1.0f) < 0.5f ? 1.0f : 0.2f)
                                                          : Good();
    }
    SetGlow(scene, m_rack.led, led);
    if (m_rack.archive)
    {
        if (unit != m_rack.unitShown)
        {
            m_rack.unitShown = unit;
            for (const Entity part : {m_rack.unit, m_rack.unitLed, m_rack.cable})
            {
                SetVisible(scene, part, unit);
            }
        }
        // The unit's lamp: blinking amber as it copies, green once it is done.
        SetGlow(scene, m_rack.unitLed, !unit ? glm::vec3(0.0f) : state.stage == Stage::Downloading ? glm::vec3(0.9f, 0.55f, 0.08f) * (std::fmod(time * 3.0f, 1.0f) < 0.5f ? 1.0f : 0.15f)
                                                                                                    : Good());
        interactions.SetEnabled(m_rack.unit, unit && state.stage == Stage::Carry);
    }
    interactions.SetEnabled(m_rack.cover.entity, find && !unit && !sledOut);
    interactions.SetEnabled(m_rack.sled, find && cover && !m_rack.archive);
    interactions.SetEnabled(m_rack.board, find && m_rack.damaged && sledOut && !good);
    interactions.SetEnabled(m_rack.port, find && m_rack.archive && cover && !unit);
    Offer(interactions, m_rack.housing, find || (unit && state.stage == Stage::Carry), "Use", "drive bay");
    if (m_donor.built)
    {
        const bool hatch = (state.rack & MissionState::kDonorHatch) != 0u;
        const bool taken = (state.rack & MissionState::kDonorTaken) != 0u;
        Swing(scene, m_donor.hatch, hatch, dt);
        SetVisible(scene, m_donor.board, !taken);
        interactions.SetEnabled(m_donor.hatch.entity, find && !taken);
        interactions.SetEnabled(m_donor.board, find && hatch && !taken);
        Offer(interactions, m_donor.housing, find && !taken, "Use", "rack's service hatch");
    }
}

// --- A plant's chain (Phase 6) ---------------------------------------------------------------------------------------------------

namespace
{

const Material kFuelRed = Material::Diffuse({0.55f, 0.1f, 0.06f}, 0.5f);
const Material kPipeGrey = Material::Metal({0.42f, 0.44f, 0.45f}, 0.4f);
const Material kGaugeFace = Material::Diffuse({0.9f, 0.9f, 0.86f}, 0.4f);
const char* const kValveLetters[MissionSpec::kPlantValves] = {"A", "B", "C", "D"};
float ValveX(int v)
{
    return (1.5f - static_cast<float>(v)) * 0.2f;
}

} // namespace

void MissionProps::BuildPlant(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                              const MissionPlan& plan)
{
    m_plant.built = true;
    m_plant.scrubber = plan.kind == MissionPlan::Kind::Restore;
    // A station's CO2 scrubber, where a plant's filler is: a grey cabinet on the wall, its door hinged on its left, inside it the spent
    // cartridge standing in its slot (brown with what it has taken out of the air); the lamp of its gauge on its face.
    if (m_plant.scrubber)
    {
        const glm::vec3 b = MissionSpec::kFillerSize;
        m_plant.fillerAt = plan.filler;
        m_plant.fillerTurn = ThingTurn(plan.fillerYaw);
        const glm::vec3& at = m_plant.fillerAt;
        const glm::quat& turn = m_plant.fillerTurn;
        const float front = -b.z * 0.5f;
        // Its box, open at the front: back, sides, top, foot.
        m_plant.tank = Part(scene, "plant_scrubber", meshes.Upload(Boxes({{{b.x, b.y, 0.012f}, {0.0f, 0.0f, b.z * 0.5f - 0.006f}},
                                                                          {{0.012f, b.y, b.z}, {b.x * 0.5f - 0.006f, 0.0f, 0.0f}},
                                                                          {{0.012f, b.y, b.z}, {-b.x * 0.5f + 0.006f, 0.0f, 0.0f}},
                                                                          {{b.x, 0.012f, b.z}, {0.0f, b.y * 0.5f - 0.006f, 0.0f}},
                                                                          {{b.x, 0.012f, b.z}, {0.0f, -b.y * 0.5f + 0.006f, 0.0f}}}),
                                                                   "plant_scrubber"),
                            kPanelMaterial, at, turn, glm::vec3(0.0f));
        Collider(physics, b, at, turn);
        Control(interactions, m_plant.tank, InteractionKind::Device, static_cast<int>(Device::Filler), {0.0f, 0.0f, front}, 2.2f);
        // The slot: a collar at the cabinet's middle the cartridge stands in, and the cartridges.
        const glm::vec3 slot{0.06f, -0.02f, 0.0f};
        m_plant.mouth = Part(scene, "plant_scrubber_slot", meshes.Upload(Primitives::Cylinder(0.08f, 0.03f, 18), "plant_scrubber_slot"), kPipeGrey, at, turn,
                             slot + glm::vec3(0.0f, -0.13f, 0.0f));
        Control(interactions, m_plant.mouth, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerPour, {0.0f, 0.13f, -0.06f}, 1.9f, true);
        const MeshHandle cartridge = meshes.Upload(Primitives::Cylinder(0.065f, 0.26f, 18), "plant_scrubber_cartridge");
        m_plant.spent = Part(scene, "plant_scrubber_spent", cartridge, Material::Diffuse({0.36f, 0.24f, 0.14f}, 0.7f), at, turn, slot, false);
        m_plant.fresh = Part(scene, "plant_scrubber_fresh", cartridge, Material::Diffuse({0.72f, 0.8f, 0.86f}, 0.45f), at, turn, slot, false);
        // Its door, hung on the viewer's left and swung out toward them, its handle at the other edge.
        const MeshHandle doorMesh = meshes.Upload(Boxes({{{b.x, b.y, 0.014f}, {-b.x * 0.5f, 0.0f, 0.0f}}, {{0.02f, 0.09f, 0.025f}, {-b.x + 0.05f, 0.0f, -0.02f}}}),
                                                  "plant_scrubber_door");
        m_plant.cap = Mover(scene, "plant_scrubber_door", doorMesh, kPanelMaterial, at, turn, {b.x * 0.5f, 0.0f, front - 0.007f}, {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 2.0f);
        Control(interactions, m_plant.cap.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerCap, {-b.x * 0.75f, 0.0f, -0.02f}, 2.2f, true);
        m_plant.fuelLamp = Part(scene, "plant_fuel_lamp", meshes.Upload(Primitives::Box({0.04f, 0.04f, 0.01f}), "plant_fuel_lamp"), kGlassMaterial, at, turn,
                                {b.x * 0.5f + 0.04f, b.y * 0.3f, front + 0.02f}, false);
    }
    // The filler: a tank on the wall, its cap on its top at the front on a hinge, and the lamp of its gauge beside it.
    else
    {
        const glm::vec3 b = MissionSpec::kFillerSize;
        m_plant.fillerAt = plan.filler;
        m_plant.fillerTurn = ThingTurn(plan.fillerYaw);
        const glm::vec3& at = m_plant.fillerAt;
        const glm::quat& turn = m_plant.fillerTurn;
        m_plant.tank = Part(scene, "plant_tank", meshes.Upload(Primitives::Box(b), "plant_tank"), kFuelRed, at, turn, glm::vec3(0.0f));
        Collider(physics, b, at, turn);
        Control(interactions, m_plant.tank, InteractionKind::Device, static_cast<int>(Device::Filler), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
        const glm::vec3 neck{0.12f, b.y * 0.5f, -0.02f};
        m_plant.mouth = Part(scene, "plant_filler_neck", meshes.Upload(Primitives::Cylinder(0.05f, 0.06f, 16), "plant_filler_neck"), kPipeGrey, at, turn,
                             neck + glm::vec3(0.0f, 0.03f, 0.0f));
        Control(interactions, m_plant.mouth, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerPour, {0.0f, 0.04f, 0.0f}, 1.9f, true);
        const MeshHandle capMesh = meshes.Upload(Boxes({{{0.12f, 0.03f, 0.12f}, {0.0f, 0.015f, -0.06f}}}), "plant_filler_cap");
        m_plant.cap = Mover(scene, "plant_filler_cap", capMesh, kSteelMaterial, at, turn, neck + glm::vec3(0.0f, 0.06f, 0.06f), {1.0f, 0.0f, 0.0f}, 0.0f, 1.9f, 4.0f);
        Control(interactions, m_plant.cap.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerCap, {0.0f, 0.03f, -0.06f}, 1.9f, true);
        m_plant.fuelLamp = Part(scene, "plant_fuel_lamp", meshes.Upload(Primitives::Box({0.04f, 0.04f, 0.01f}), "plant_fuel_lamp"), kGlassMaterial, at, turn,
                                {-0.15f, 0.06f, -b.z * 0.5f - 0.005f}, false);
    }
    // The pump: its body on the wall, its gauge on its face (a needle swung round as it is primed), its lever out from its top.
    {
        const glm::vec3 b = MissionSpec::kPumpSize;
        m_plant.pumpAt = plan.pump;
        m_plant.pumpTurn = ThingTurn(plan.pumpYaw);
        const glm::vec3& at = m_plant.pumpAt;
        const glm::quat& turn = m_plant.pumpTurn;
        m_plant.pumpBody = Part(scene, "plant_pump", meshes.Upload(Primitives::Box(b), "plant_pump"), kPipeGrey, at, turn, glm::vec3(0.0f));
        Collider(physics, b, at, turn);
        Control(interactions, m_plant.pumpBody, InteractionKind::Device, static_cast<int>(Device::Pump), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
        Part(scene, "plant_gauge", meshes.Upload(Boxes({{{0.13f, 0.13f, 0.01f}, glm::vec3(0.0f)}}), "plant_gauge"), kGaugeFace, at, turn,
             {0.0f, -0.08f, -b.z * 0.5f - 0.006f}, false);
        m_plant.needle = Mover(scene, "plant_needle", meshes.Upload(Boxes({{{0.006f, 0.05f, 0.004f}, {0.0f, 0.025f, 0.0f}}}), "plant_needle"), kRedMaterial, at, turn,
                               {0.0f, -0.1f, -b.z * 0.5f - 0.013f}, {0.0f, 0.0f, 1.0f}, 1.2f, -1.2f, 2.0f);
        const MeshHandle leverMesh = meshes.Upload(Boxes({{{0.03f, 0.03f, 0.42f}, {0.0f, 0.0f, -0.21f}}, {{0.05f, 0.05f, 0.1f}, {0.0f, 0.0f, -0.42f}}}), "plant_lever");
        m_plant.lever = Mover(scene, "plant_lever", leverMesh, kLeverMaterial, at, turn, {0.0f, b.y * 0.5f - 0.03f, -b.z * 0.5f}, {1.0f, 0.0f, 0.0f}, -0.45f, 0.5f, 3.0f);
        Control(interactions, m_plant.lever.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kPumpLever, {0.0f, 0.0f, -0.38f}, 1.9f, true);
    }
    // The valves: a manifold along the wall, four handwheels out from it -- each turned a quarter to open -- and the plate over it with
    // their letters and their line-up.
    {
        const glm::vec3 b = MissionSpec::kManifoldSize;
        m_plant.valvesAt = plan.valves;
        m_plant.valvesTurn = ThingTurn(plan.valvesYaw);
        const glm::vec3& at = m_plant.valvesAt;
        const glm::quat& turn = m_plant.valvesTurn;
        m_plant.manifold = Part(scene, "plant_manifold", meshes.Upload(Boxes({{{b.x, 0.08f, 0.08f}, {0.0f, -0.05f, 0.02f}}}), "plant_manifold"), kPipeGrey, at, turn,
                                glm::vec3(0.0f));
        Control(interactions, m_plant.manifold, InteractionKind::Device, static_cast<int>(Device::Valves), {0.0f, 0.0f, -0.05f}, 2.4f);
        const MeshHandle stemMesh = meshes.Upload(Primitives::Box({0.025f, 0.025f, 0.08f}), "plant_valve_stem");
        const MeshHandle wheelMesh = meshes.Upload(Boxes({{{0.13f, 0.02f, 0.018f}, glm::vec3(0.0f)}, {{0.02f, 0.13f, 0.018f}, glm::vec3(0.0f)},
                                                          {{0.13f, 0.016f, 0.016f}, {0.0f, 0.058f, 0.0f}}, {{0.13f, 0.016f, 0.016f}, {0.0f, -0.058f, 0.0f}},
                                                          {{0.016f, 0.13f, 0.016f}, {0.058f, 0.0f, 0.0f}}, {{0.016f, 0.13f, 0.016f}, {-0.058f, 0.0f, 0.0f}}}),
                                                   "plant_valve_wheel");
        for (int v = 0; v < MissionSpec::kPlantValves; ++v)
        {
            Part(scene, "plant_valve_stem", stemMesh, kPipeGrey, at, turn, {ValveX(v), -0.05f, -0.06f});
            Moving& wheel = m_plant.wheels[static_cast<size_t>(v)];
            wheel = Mover(scene, "plant_valve_wheel", wheelMesh, kRedMaterial, at, turn, {ValveX(v), -0.05f, -0.105f}, {0.0f, 0.0f, 1.0f}, 0.0f, glm::half_pi<float>(), 3.0f);
            Control(interactions, wheel.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kValve + v, glm::vec3(0.0f), 1.9f, true);
        }
        // The plate: each valve's letter over it, and what it is to be.
        if (!m_valvePlate.IsValid() && textures != nullptr)
        {
            m_valvePlate = textures->CreateDynamic(256, 64, "plant_valve_plate");
        }
        if (textures != nullptr)
        {
            ScreenCanvas canvas(256, 64);
            canvas.Clear({214, 186, 40});
            for (int v = 0; v < MissionSpec::kPlantValves; ++v)
            {
                // (Its frame's +x is the viewer's left: letters laid out to match the wheels under them.)
                const int x = static_cast<int>((b.x * 0.5f - ValveX(v)) / b.x * 256.0f);
                Centred(canvas, x, 8, kValveLetters[v], {20, 18, 10}, 3);
                Centred(canvas, x, 40, ((plan.lineUp >> v) & 1u) != 0u ? "OPEN" : "SHUT", {20, 18, 10}, 2);
            }
            textures->Update(m_valvePlate, canvas.image);
        }
        Material plate = Pictured(m_valvePlate, 0.0f);
        plate.emissiveTextured = false;
        Part(scene, "plant_valve_plate", meshes.Upload(FrontQuad(b.x, 0.16f), "plant_valve_plate"), plate, at, turn, {0.0f, 0.1f, -0.004f}, false);
    }
}

void MissionProps::ShowPlant(Scene& scene, InteractionSystem& interactions, const MissionState& state, float dt)
{
    const bool live = state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading;
    const bool open = (state.plant & MissionState::kFillerOpen) != 0u;
    const bool fueled = (state.plant & MissionState::kFueled) != 0u;
    Swing(scene, m_plant.cap, open, dt);
    SetGlow(scene, m_plant.fuelLamp, fueled ? Good() : Bad() * 0.6f);
    interactions.SetEnabled(m_plant.cap.entity, live);
    interactions.SetEnabled(m_plant.mouth, live && open && !fueled);
    Offer(interactions, m_plant.tank, live && !fueled, "Use", m_plant.scrubber ? "scrubber" : "generator filler");
    if (m_plant.scrubber)
    {
        SetVisible(scene, m_plant.spent, (state.plant & MissionState::kSpentOut) == 0u);
        SetVisible(scene, m_plant.fresh, fueled);
    }
    // A stroke of the lever for each one worked: down and back up.
    if (state.primed != m_plant.strokesShown)
    {
        m_plant.strokesShown = state.primed;
        m_plant.stroke = 0.0f;
    }
    m_plant.stroke = std::min(m_plant.stroke + dt * 2.5f, 1.0f);
    SwingTo(scene, m_plant.lever, 1.0f - std::abs(1.0f - m_plant.stroke * 2.0f), dt * 20.0f);
    SwingTo(scene, m_plant.needle, static_cast<float>(state.primed) / static_cast<float>(MissionSpec::kPrimeStrokes), dt);
    const bool primed = state.primed >= MissionSpec::kPrimeStrokes;
    interactions.SetEnabled(m_plant.lever.entity, live && !primed);
    Offer(interactions, m_plant.pumpBody, live && !primed, "Use", "pump");
    for (int v = 0; v < MissionSpec::kPlantValves; ++v)
    {
        Moving& wheel = m_plant.wheels[static_cast<size_t>(v)];
        Swing(scene, wheel, ((state.valves >> v) & 1u) != 0u, dt);
        interactions.SetEnabled(wheel.entity, live);
    }
    Offer(interactions, m_plant.manifold, live, "Use", "valves");
}

// --- A beacon, and samples' outcrops (Phase 6) ---------------------------------------------------------------------------------

namespace
{

constexpr float kMastHigh = 3.2f;
constexpr float kBoxHigh = 1.45f;
const Material kRockGrey = Material::Diffuse({0.33f, 0.31f, 0.29f}, 0.9f);

void DrawAim(ScreenCanvas& canvas, const char* heading, int bearing, int tilt)
{
    canvas.Clear({18, 22, 26});
    char line[32];
    Centred(canvas, canvas.width / 2, 6, heading, {200, 210, 200}, 2);
    std::snprintf(line, sizeof(line), "%03d DEG", bearing * 360 / MissionSpec::kAimSteps);
    Centred(canvas, canvas.width / 2, 30, line, {120, 235, 150}, 3);
    std::snprintf(line, sizeof(line), "UP %02d DEG", tilt * 10);
    Centred(canvas, canvas.width / 2, 64, line, {120, 235, 150}, 3);
}

} // namespace

void MissionProps::BuildBeacon(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, InteractionSystem& interactions, const MissionPlan& plan)
{
    m_beacon.built = true;
    m_beacon.aimBearing = plan.aimBearing;
    m_beacon.aimTilt = plan.aimTilt;
    m_beacon.at = plan.markers.front();
    m_beacon.turn = ThingTurn(static_cast<float>((plan.seed * 2654435761u) >> 20) * 0.0015f);
    const glm::vec3& at = m_beacon.at;
    const glm::quat& turn = m_beacon.turn;
    // Its place: a flag on a pin, until its mast goes up there.
    m_beacon.pin = Part(scene, "beacon_pin", meshes.Upload(Primitives::Box({0.012f, 0.62f, 0.012f}), "survey_pin"), kSteelMaterial, at, turn, {0.0f, 0.26f, 0.0f});
    m_beacon.flag = Part(scene, "beacon_flag", meshes.Upload(Primitives::Box({0.2f, 0.12f, 0.004f}), "survey_flag"), Material::Diffuse({0.95f, 0.35f, 0.05f}, 0.85f), at,
                         turn, {0.1f, 0.5f, 0.0f});
    Control(interactions, m_beacon.pin, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconFit, {0.0f, 0.1f, 0.0f}, 2.6f);
    // The mast, and three guys from near its top down to the ground round it.
    m_beacon.mast.push_back(Part(scene, "beacon_mast", meshes.Upload(Primitives::Box({0.1f, kMastHigh, 0.1f}), "beacon_mast"), kSteelMaterial, at, turn,
                                 {0.0f, kMastHigh * 0.5f, 0.0f}));
    for (int g = 0; g < 3; ++g)
    {
        const float a = static_cast<float>(g) * glm::two_pi<float>() / 3.0f + 0.4f;
        const glm::vec3 top{0.0f, kMastHigh - 0.4f, 0.0f};
        const glm::vec3 foot{std::sin(a) * 1.8f, 0.0f, std::cos(a) * 1.8f};
        const glm::vec3 along = top - foot;
        const Entity guy = Part(scene, "beacon_guy", meshes.Upload(Primitives::Box({0.012f, glm::length(along), 0.012f}), "beacon_guy"), kLeverMaterial, at, turn,
                                (top + foot) * 0.5f, false);
        if (Transform* transform = scene.GetTransform(guy))
        {
            transform->rotation = turn * glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(along));
        }
        m_beacon.mast.push_back(guy);
    }
    // The dish (made facing -z, turned as it is aimed), and its feed out in front of it.
    {
        MeshData dish;
        dish.Append(Primitives::Cylinder(0.5f, 0.06f, 24), glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
        dish.Append(Primitives::Box({0.03f, 0.03f, 0.45f}), glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -0.24f)));
        dish.Append(Primitives::Box({0.08f, 0.08f, 0.08f}), glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -0.48f)));
        m_beacon.dish = Part(scene, "beacon_dish", meshes.Upload(dish, "beacon_dish"), Material::Diffuse({0.86f, 0.86f, 0.84f}, 0.45f), at, turn,
                             {0.0f, kMastHigh + 0.1f, 0.0f});
    }
    m_beacon.cell = Part(scene, "beacon_cell", meshes.Upload(Primitives::Box({0.3f, 0.34f, 0.24f}), "beacon_cell"), Material::Diffuse({0.2f, 0.24f, 0.3f}, 0.5f), at,
                         turn, {0.35f, 0.17f, 0.15f});
    // Its control box on the mast, facing whoever stands at it: the plate over it with its aim; on it the readout, the two knobs, the
    // switch and the lamp.
    m_beacon.box = Part(scene, "beacon_box", meshes.Upload(Primitives::Box({0.34f, 0.3f, 0.12f}), "beacon_box"), kCaseMaterial, at, turn, {0.0f, kBoxHigh, -0.11f});
    Control(interactions, m_beacon.box, InteractionKind::Device, static_cast<int>(Device::Beacon), {0.0f, 0.0f, -0.06f}, 2.4f);
    if (textures != nullptr)
    {
        if (!m_beaconPlate.IsValid())
        {
            m_beaconPlate = textures->CreateDynamic(192, 96, "beacon_plate");
        }
        if (!m_beaconReadout.IsValid())
        {
            m_beaconReadout = textures->CreateDynamic(192, 96, "beacon_readout");
        }
        ScreenCanvas canvas(192, 96);
        DrawAim(canvas, "AIM", plan.aimBearing, plan.aimTilt);
        textures->Update(m_beaconPlate, canvas.image);
    }
    Material plate = Pictured(m_beaconPlate, 0.0f);
    plate.emissiveTextured = false;
    m_beacon.mast.push_back(Part(scene, "beacon_plate", meshes.Upload(FrontQuad(0.26f, 0.13f), "beacon_plate"), plate, at, turn, {0.0f, kBoxHigh + 0.24f, -0.172f}, false));
    m_beacon.mast.push_back(Part(scene, "beacon_plate_back", meshes.Upload(Primitives::Box({0.28f, 0.15f, 0.01f}), "beacon_plate_back"), kLeverMaterial, at, turn,
                                 {0.0f, kBoxHigh + 0.24f, -0.165f}));
    m_beacon.readout = Part(scene, "beacon_readout", meshes.Upload(FrontQuad(0.18f, 0.09f), "beacon_readout"), Pictured(m_beaconReadout, 0.8f), at, turn,
                            {-0.06f, kBoxHigh + 0.07f, -0.172f}, false);
    const MeshHandle knobMesh = meshes.Upload(Primitives::Cylinder(0.03f, 0.03f, 16), "beacon_knob");
    const glm::quat facing = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    m_beacon.bearingKnob = Part(scene, "beacon_knob", knobMesh, kLeverMaterial, at, turn * facing, glm::vec3(0.0f));
    m_beacon.tiltKnob = Part(scene, "beacon_knob", knobMesh, kLeverMaterial, at, turn * facing, glm::vec3(0.0f));
    if (Transform* transform = scene.GetTransform(m_beacon.bearingKnob))
    {
        transform->position = at + turn * glm::vec3(0.1f, kBoxHigh + 0.07f, -0.185f);
    }
    if (Transform* transform = scene.GetTransform(m_beacon.tiltKnob))
    {
        transform->position = at + turn * glm::vec3(0.1f, kBoxHigh - 0.06f, -0.185f);
    }
    Control(interactions, m_beacon.bearingKnob, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconBearing, glm::vec3(0.0f), 1.9f, true);
    Control(interactions, m_beacon.tiltKnob, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconTilt, glm::vec3(0.0f), 1.9f, true);
    m_beacon.switchBase = Part(scene, "beacon_switch", meshes.Upload(Primitives::Box({0.05f, 0.05f, 0.012f}), "beacon_switch"), kLeverMaterial, at, turn,
                               {-0.1f, kBoxHigh - 0.08f, -0.176f}, false);
    m_beacon.lever = Mover(scene, "beacon_lever", meshes.Upload(Boxes({{{0.014f, 0.014f, 0.05f}, {0.0f, 0.0f, -0.025f}}}), "beacon_lever"), kRedMaterial, at, turn,
                           {-0.1f, kBoxHigh - 0.08f, -0.182f}, {1.0f, 0.0f, 0.0f}, -0.55f, 0.55f, 9.0f);
    Control(interactions, m_beacon.switchBase, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconSwitch, glm::vec3(0.0f), 1.9f, true);
    m_beacon.lamp = Part(scene, "beacon_lamp", meshes.Upload(Primitives::Box({0.03f, 0.03f, 0.01f}), "beacon_lamp"), kGlassMaterial, at, turn,
                         {0.0f, kBoxHigh - 0.1f, -0.172f}, false);
}

void MissionProps::ShowBeacon(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time, float dt)
{
    const bool find = state.stage == MissionState::Stage::Find;
    const int next = MissionRules::NextBeaconPart(state);
    const bool mast = next > 0;
    const bool dish = next > 1;
    const bool cell = next > 2;
    const bool on = (state.beacon & MissionState::kBeaconOn) != 0u;
    SetVisible(scene, m_beacon.pin, !mast);
    SetVisible(scene, m_beacon.flag, !mast);
    for (const Entity part : m_beacon.mast)
    {
        SetVisible(scene, part, mast);
    }
    for (const Entity part : {m_beacon.box, m_beacon.bearingKnob, m_beacon.tiltKnob, m_beacon.switchBase, m_beacon.lever.entity, m_beacon.lamp, m_beacon.readout})
    {
        SetVisible(scene, part, mast);
    }
    SetVisible(scene, m_beacon.dish, dish);
    SetVisible(scene, m_beacon.cell, cell);
    // (The pin stands where the mast goes, offered for whichever part is wanted next -- and, once the mast is up, the mast's foot.)
    static const char* const kFit[] = {"Fit mast", "Fit dish", "Fit power cell"};
    Offer(interactions, m_beacon.pin, find && next < MissionSpec::kBeaconParts, next < MissionSpec::kBeaconParts ? kFit[next] : "", "");
    if (mast)
    {
        if (Interactable* interactable = interactions.Find(m_beacon.pin))
        {
            interactable->focusOffset = glm::vec3(0.0f, 0.9f, 0.0f);
        }
    }
    // The dish, turned round and up a little at a time to where its knobs have it.
    const float bearing = static_cast<float>(state.bearing) * glm::two_pi<float>() / static_cast<float>(MissionSpec::kAimSteps);
    const float tilt = glm::radians(10.0f * static_cast<float>(state.tilt));
    const auto ease = [&](float& shown, float wanted)
    {
        const float off = std::remainder(wanted - shown, glm::two_pi<float>());
        shown += off * std::min(dt * 4.0f, 1.0f);
    };
    ease(m_beacon.shownBearing, bearing);
    ease(m_beacon.shownTilt, tilt);
    if (Transform* transform = scene.GetTransform(m_beacon.dish))
    {
        transform->rotation = glm::angleAxis(-m_beacon.shownBearing, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(m_beacon.shownTilt, glm::vec3(1.0f, 0.0f, 0.0f));
    }
    Swing(scene, m_beacon.lever, on, dt);
    // Its readout: where it points now, redrawn as it changes.
    const int now = state.bearing * 16 + state.tilt;
    if (now != m_beacon.drawn && textures != nullptr && m_beaconReadout.IsValid())
    {
        m_beacon.drawn = now;
        ScreenCanvas canvas(192, 96);
        DrawAim(canvas, "NOW", state.bearing, state.tilt);
        textures->Update(m_beaconReadout, canvas.image);
    }
    // Its lamp: dark off; amber on but not aimed; green, pulsing, sending.
    const bool aimed = state.bearing == m_beacon.aimBearing && state.tilt == m_beacon.aimTilt;
    SetGlow(scene, m_beacon.lamp, !on ? glm::vec3(0.0f) : aimed ? Good() * (0.6f + 0.4f * std::sin(time * 4.0f)) : glm::vec3(0.9f, 0.55f, 0.08f));
    interactions.SetEnabled(m_beacon.bearingKnob, find && dish);
    interactions.SetEnabled(m_beacon.tiltKnob, find && dish);
    interactions.SetEnabled(m_beacon.switchBase, find && cell);
    Offer(interactions, m_beacon.box, find && dish, "Use", "beacon");
}

void MissionProps::BuildOutcrops(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan,
                                 const VehicleProp& shuttle)
{
    Material vein = Material::Diffuse({0.35f, 0.75f, 0.85f}, 0.25f);
    vein.emissive = {0.05f, 0.25f, 0.32f};
    for (size_t m = 0; m < plan.markers.size() && m < static_cast<size_t>(MissionSpec::kSampleSites); ++m)
    {
        Outcrop out;
        const glm::vec3 at = plan.markers[m];
        const uint32_t h = (plan.seed * 2654435761u) ^ (static_cast<uint32_t>(m + 1) * 0x9E3779B9u);
        const glm::quat turn = ThingTurn(static_cast<float>((h >> 8) & 0xFFFFu) / 65535.0f * glm::two_pi<float>());
        // A knot of rock pushed up out of the ground, veined with what is wanted, glowing faintly.
        const glm::vec3 rocks[4] = {{0.0f, 0.35f, 0.0f}, {0.55f, 0.22f, 0.2f}, {-0.45f, 0.25f, -0.25f}, {0.15f, 0.18f, -0.55f}};
        const glm::vec3 sizes[4] = {{1.0f, 0.9f, 0.9f}, {0.6f, 0.55f, 0.6f}, {0.7f, 0.6f, 0.55f}, {0.5f, 0.4f, 0.5f}};
        // (Boulders, rounded and flattened, half sunk; their veins thin seams across them, tilted -- not boxes: rock as it lies.)
        for (int r = 0; r < 4; ++r)
        {
            const glm::quat lie = turn * glm::angleAxis(0.3f * static_cast<float>(r), glm::vec3(0.0f, 1.0f, 0.0f)) *
                                  glm::angleAxis(0.15f * static_cast<float>(r % 3) - 0.1f, glm::vec3(1.0f, 0.0f, 0.0f));
            MeshData boulder;
            boulder.Append(Primitives::Sphere(1.0f, 12, 8), glm::scale(glm::mat4(1.0f), sizes[r] * 0.55f));
            const Entity rock = Part(scene, "outcrop_rock", meshes.Upload(boulder, "outcrop_rock"), kRockGrey, at, lie, rocks[r] - glm::vec3(0.0f, sizes[r].y * 0.15f, 0.0f));
            out.rock.push_back(rock);
            MeshData seam;
            seam.Append(Primitives::Sphere(1.0f, 12, 8), glm::rotate(glm::mat4(1.0f), 0.4f, glm::vec3(0.0f, 0.0f, 1.0f)) *
                                                             glm::scale(glm::mat4(1.0f), glm::vec3(sizes[r].x * 0.57f, 0.03f, sizes[r].z * 0.57f)));
            out.veins.push_back(Part(scene, "outcrop_vein", meshes.Upload(seam, "outcrop_vein"), vein, at, lie, rocks[r] - glm::vec3(0.0f, sizes[r].y * 0.1f, 0.0f), false));
        }
        Control(interactions, out.rock.front(), InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kSampleSet + static_cast<int>(m), {0.0f, 0.5f, 0.0f},
                2.6f);
        out.pin = Part(scene, "outcrop_pin", meshes.Upload(Primitives::Box({0.012f, 0.62f, 0.012f}), "survey_pin"), kSteelMaterial, at, turn, {0.8f, 0.26f, -0.6f});
        out.flag = Part(scene, "outcrop_flag", meshes.Upload(Primitives::Box({0.2f, 0.12f, 0.004f}), "survey_flag"), Material::Diffuse({0.2f, 0.55f, 0.95f}, 0.85f),
                        at, turn, {0.9f, 0.5f, -0.6f});
        out.hole = Part(scene, "outcrop_hole", meshes.Upload(Primitives::Cylinder(0.05f, 0.04f, 12), "outcrop_hole"), Material::Diffuse({0.02f, 0.02f, 0.02f}, 0.9f),
                        at, turn, {0.0f, 0.71f, 0.0f}, false);
        SetVisible(scene, out.hole, false);
        m_outcrops.push_back(out);
        m_outcropAt.push_back(at);
        m_outcropTurn.push_back(turn);
    }
    if (m_outcrops.empty())
    {
        return;
    }

    // The core drill, made once and shown on whichever outcrop it stands (on the main rock's top, 0.72 up): its base plate and the two
    // legs that brace it back to the ground; a column at the back with the mark the carriage comes down to at the core's depth, and the
    // handle it is carried by on top; the carriage -- motor over it, barrel under it, its switch, lamp and latch on the front, its feed
    // lever out to the right -- run down the column as the bit goes in; a rack of three tubes on the plate's left for the cores.
    m_drill.built = true;
    const glm::vec3 nowhere = m_outcropAt.front();
    const glm::quat level{1.0f, 0.0f, 0.0f, 0.0f};
    const Material yellow = Material::Diffuse({0.78f, 0.6f, 0.1f}, 0.55f);
    Material mark = Material::Diffuse({0.3f, 0.75f, 0.85f}, 0.4f);
    mark.emissive = {0.08f, 0.3f, 0.36f};
    const auto part = [&](const char* name, const MeshData& mesh, const Material& material, const glm::vec3& local, bool onCarriage,
                          const glm::quat& spin = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        const Entity entity = Part(scene, name, meshes.Upload(mesh, name), material, nowhere, level, local, onCarriage);
        m_drill.parts.push_back({entity, local, spin, onCarriage});
        SetVisible(scene, entity, false);
        return entity;
    };
    constexpr float kTop = 1.5f; // (the carriage's middle, its bit not yet in)
    part("drill_base", Boxes({{{0.5f, 0.04f, 0.42f}, {0.0f, 0.0f, 0.0f}}}), kLeverMaterial, {0.0f, 0.74f, 0.0f}, false);
    for (const float side : {-1.0f, 1.0f})
    {
        // (Down and out behind to the ground.)
        part("drill_leg", Boxes({{{0.035f, 0.85f, 0.035f}, {0.0f, 0.0f, 0.0f}}}), kSteelMaterial, {side * 0.3f, 0.36f, 0.32f}, false,
             glm::angleAxis(-0.35f, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(side * 0.25f, glm::vec3(0.0f, 0.0f, 1.0f)));
    }
    part("drill_column", Boxes({{{0.07f, 1.1f, 0.07f}, {0.0f, 0.0f, 0.0f}}}), kSteelMaterial, {0.0f, 1.31f, 0.12f}, false);
    part("drill_mark", Boxes({{{0.075f, 0.02f, 0.075f}, {0.0f, 0.0f, 0.0f}}}), mark, {0.0f, kTop - 0.36f - 0.12f, 0.12f}, false);
    m_drill.handle = part("drill_handle", Boxes({{{0.3f, 0.03f, 0.03f}, {0.0f, 0.09f, 0.0f}}, {{0.03f, 0.09f, 0.03f}, {-0.135f, 0.045f, 0.0f}}, {{0.03f, 0.09f, 0.03f}, {0.135f, 0.045f, 0.0f}}}),
                          kLeverMaterial, {0.0f, 1.86f, 0.12f}, false);
    m_drill.carriage = part("drill_carriage", Boxes({{{0.22f, 0.24f, 0.2f}, {0.0f, 0.0f, 0.0f}}, {{0.12f, 0.05f, 0.06f}, {0.0f, 0.0f, 0.12f}}}), yellow, {0.0f, kTop, 0.0f}, true);
    {
        MeshData motor;
        motor.Append(Primitives::Cylinder(0.08f, 0.16f, 16), glm::mat4(1.0f));
        part("drill_motor", motor, kLeverMaterial, {0.0f, kTop + 0.2f, 0.0f}, true);
        MeshData barrel;
        barrel.Append(Primitives::Cylinder(0.04f, 0.6f, 14), glm::mat4(1.0f));
        part("drill_barrel", barrel, kSteelMaterial, {0.0f, kTop - 0.42f, 0.0f}, true);
    }
    m_drill.lamp = part("drill_lamp", Boxes({{{0.03f, 0.03f, 0.01f}, {0.0f, 0.0f, 0.0f}}}), kGlassMaterial, {-0.06f, kTop + 0.06f, -0.102f}, true);
    m_drill.switchBase = part("drill_switch", Boxes({{{0.05f, 0.05f, 0.012f}, {0.0f, 0.0f, 0.0f}}}), kLeverMaterial, {0.05f, kTop + 0.06f, -0.106f}, true);
    m_drill.switchLever = part("drill_switch_lever", Boxes({{{0.014f, 0.014f, 0.05f}, {0.0f, 0.0f, -0.025f}}}), kRedMaterial, {0.05f, kTop + 0.06f, -0.112f}, true);
    m_drill.latch = part("drill_latch", Boxes({{{0.07f, 0.04f, 0.03f}, {0.0f, 0.0f, 0.0f}}}), kRedMaterial, {0.0f, kTop - 0.16f, -0.055f}, true);
    m_drill.feedLever = part("drill_feed", Boxes({{{0.025f, 0.025f, 0.38f}, {0.0f, 0.0f, -0.19f}}, {{0.045f, 0.045f, 0.1f}, {0.0f, 0.0f, -0.38f}}}), kLeverMaterial,
                             {0.13f, kTop, 0.0f}, true);
    for (int t = 0; t < MissionSpec::kSampleSites; ++t)
    {
        MeshData tube;
        tube.Append(Primitives::Cylinder(0.026f, 0.22f, 10), glm::mat4(1.0f));
        m_drill.tubes[static_cast<size_t>(t)] = part("drill_core", tube, Material::Diffuse({0.75f, 0.8f, 0.85f}, 0.3f), {-0.21f, 0.87f, -0.09f + 0.09f * static_cast<float>(t)}, false);
    }
    Control(interactions, m_drill.carriage, InteractionKind::Device, static_cast<int>(Device::Drill), {0.0f, 0.0f, -0.1f}, 2.4f);
    Control(interactions, m_drill.switchBase, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillMotor, glm::vec3(0.0f), 1.9f, true);
    Control(interactions, m_drill.feedLever, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillFeed, {0.0f, 0.0f, -0.38f}, 1.9f, true);
    Control(interactions, m_drill.latch, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillCore, glm::vec3(0.0f), 1.9f, true);
    Control(interactions, m_drill.handle, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillPack, {0.0f, 0.09f, 0.0f}, 2.4f);

    // The cold case, strapped down on the cabin's right-hand bench forward of where things are left: white, its lid blue, a lamp for each
    // core in it on the side facing the cabin.
    if (shuttle.Built())
    {
        const CinePose& home = shuttle.Home();
        const glm::vec3 size{0.4f, 0.26f, 0.5f};
        const glm::vec3 middle{1.55f, 0.7f + 0.45f + size.y * 0.5f + 0.002f, -0.55f};
        m_coldCase.at = home.Apply(middle);
        m_coldCase.body = Part(scene, "cold_case", meshes.Upload(Boxes({{size, {0.0f, 0.0f, 0.0f}}}), "cold_case"), Material::Diffuse({0.86f, 0.88f, 0.9f}, 0.5f),
                               m_coldCase.at, home.rotation, glm::vec3(0.0f));
        Part(scene, "cold_case_lid", meshes.Upload(Boxes({{{size.x + 0.01f, 0.04f, size.z + 0.01f}, {0.0f, 0.0f, 0.0f}}}), "cold_case_lid"),
             Material::Diffuse({0.15f, 0.35f, 0.7f}, 0.45f), m_coldCase.at, home.rotation, {0.0f, size.y * 0.5f, 0.0f});
        for (int l = 0; l < MissionSpec::kSampleSites; ++l)
        {
            m_coldCase.lamps[static_cast<size_t>(l)] = Part(scene, "cold_case_lamp", meshes.Upload(Boxes({{{0.01f, 0.03f, 0.03f}, {0.0f, 0.0f, 0.0f}}}), "cold_case_lamp"),
                                                            kGlassMaterial, m_coldCase.at, home.rotation, {-size.x * 0.5f - 0.004f, 0.05f, -0.08f + 0.08f * static_cast<float>(l)}, false);
        }
        Collider(physics, size, m_coldCase.at, home.rotation);
        Control(interactions, m_coldCase.body, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kColdCase, {-size.x * 0.5f, 0.0f, 0.0f}, 2.2f);
    }
}

void MissionProps::ShowOutcrops(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt)
{
    const bool find = state.stage == MissionState::Stage::Find;
    const int rigAt = state.drillAt == 0 ? -1 : std::min<int>(state.drillAt - 1, static_cast<int>(m_outcrops.size()) - 1);
    for (size_t m = 0; m < m_outcrops.size(); ++m)
    {
        const Outcrop& out = m_outcrops[m];
        const bool cored = ((state.cored >> m) & 1u) != 0u;
        SetVisible(scene, out.hole, cored && rigAt != static_cast<int>(m));
        SetVisible(scene, out.flag, !cored);
        SetVisible(scene, out.pin, !cored);
        Offer(interactions, out.rock.front(), find && !cored && state.drillAt == 0, "Set up drill", "");
    }
    // The cold case's lamps: one lit for each core in it.
    for (size_t l = 0; l < m_coldCase.lamps.size(); ++l)
    {
        SetGlow(scene, m_coldCase.lamps[l], ((state.cased >> l) & 1u) != 0u ? Good() : glm::vec3(0.0f));
    }
    if (m_coldCase.body.IsValid())
    {
        Offer(interactions, m_coldCase.body, find && MissionRules::LooseCores(state) != 0u, "Put cores in", "cold case");
    }
    if (!m_drill.built)
    {
        return;
    }
    // The drill: where it stands, its carriage as far down the column as its bit is in, eased there.
    const bool shown = rigAt >= 0;
    if (rigAt != m_drill.drawnAt)
    {
        m_drill.drawnAt = rigAt;
        m_drill.shownDrop = 0.36f * static_cast<float>(state.depth) / static_cast<float>(MissionSpec::kCoreDepth);
        m_drill.lastDepth = state.depth;
    }
    if (state.depth > m_drill.lastDepth)
    {
        m_drill.feedSwing = 1.0f;
    }
    m_drill.lastDepth = state.depth;
    const float drop = 0.36f * static_cast<float>(state.depth) / static_cast<float>(MissionSpec::kCoreDepth);
    m_drill.shownDrop += (drop - m_drill.shownDrop) * std::min(dt * 6.0f, 1.0f);
    m_drill.feedSwing = std::max(m_drill.feedSwing - dt * 2.5f, 0.0f);
    m_drill.switchShown += ((state.motor ? 1.0f : 0.0f) - m_drill.switchShown) * std::min(dt * 14.0f, 1.0f);
    // (Running, it shakes a little.)
    const float shake = state.motor ? 0.0025f * std::sin(time * 83.0f) : 0.0f;
    const glm::vec3 at = shown ? m_outcropAt[static_cast<size_t>(rigAt)] : glm::vec3(0.0f);
    const glm::quat turn = shown ? m_outcropTurn[static_cast<size_t>(rigAt)] : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const uint8_t loose = MissionRules::LooseCores(state);
    for (const DrillPart& piece : m_drill.parts)
    {
        bool visible = shown;
        for (size_t t = 0; t < m_drill.tubes.size(); ++t)
        {
            if (piece.entity == m_drill.tubes[t])
            {
                visible = shown && ((loose >> t) & 1u) != 0u;
            }
        }
        SetVisible(scene, piece.entity, visible);
        if (!shown)
        {
            continue;
        }
        glm::quat spin = piece.spin;
        if (piece.entity == m_drill.feedLever)
        {
            // Up a little at rest; pulled down on a feed and let come back.
            const float pull = std::sin(std::min(m_drill.feedSwing, 1.0f) * glm::pi<float>());
            spin = glm::angleAxis(0.35f - 0.9f * pull, glm::vec3(1.0f, 0.0f, 0.0f));
        }
        else if (piece.entity == m_drill.switchLever)
        {
            spin = glm::angleAxis(0.55f - 1.1f * m_drill.switchShown, glm::vec3(1.0f, 0.0f, 0.0f));
        }
        if (Transform* transform = scene.GetTransform(piece.entity))
        {
            const glm::vec3 local = piece.local - (piece.onCarriage ? glm::vec3(shake, m_drill.shownDrop, 0.0f) : glm::vec3(0.0f));
            transform->position = at + turn * local;
            transform->rotation = turn * spin;
        }
    }
    // Its lamp: dark, off and cool; green running; amber hot (one more feed binds it); red, flashing, bound; dim amber cooling, off.
    glm::vec3 glow{0.0f};
    if (state.bound)
    {
        glow = Bad() * (0.5f + 0.5f * std::abs(std::sin(time * 6.0f)));
    }
    else if (state.heat + 1 >= MissionSpec::kDrillBinds)
    {
        glow = glm::vec3(0.95f, 0.55f, 0.06f);
    }
    else if (state.motor)
    {
        glow = Good();
    }
    else if (state.heat > 0)
    {
        glow = glm::vec3(0.4f, 0.24f, 0.03f);
    }
    SetGlow(scene, m_drill.lamp, glow);
    const bool working = find && shown;
    Offer(interactions, m_drill.carriage, working, "Use", "core drill");
    Offer(interactions, m_drill.handle, working && !state.motor, "Pack up drill", "");
    interactions.SetEnabled(m_drill.switchBase, working && !state.bound);
    interactions.SetEnabled(m_drill.feedLever, working && state.motor && state.depth < MissionSpec::kCoreDepth);
    interactions.SetEnabled(m_drill.latch, working && !state.motor && state.depth >= MissionSpec::kCoreDepth);
}


} // namespace pred
