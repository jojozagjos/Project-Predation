#include "Game/Mission/MissionProps.h"

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/World/Lettering.h"
#include "Game/World/PropKit.h"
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
const Material kGlassMaterial = Material::Diffuse({0.03f, 0.035f, 0.04f}, 0.25f);
const Material kLeverMaterial = Material::Diffuse({0.05f, 0.05f, 0.055f}, 0.45f);
const Material kRedMaterial = Material::Diffuse({0.62f, 0.07f, 0.04f}, 0.45f);
const Material kYellowMaterial = Material::Diffuse({0.78f, 0.62f, 0.08f}, 0.45f);
const Material kSteelMaterial = Material::Metal({0.62f, 0.62f, 0.64f}, 0.3f);
const Material kEnterMaterial = Material::Diffuse({0.06f, 0.3f, 0.12f}, 0.45f); // a keypad's enter key

const glm::quat kNoTurn{1.0f, 0.0f, 0.0f, 0.0f};

// The board
constexpr float kBreakerPitch = 0.085f;
constexpr float kBreakerRow = -0.02f;
constexpr float kMainRow = 0.24f;
float BreakerX(int i)
{
    return (2.5f - static_cast<float>(i)) * kBreakerPitch;
}
// The terminal's screen, and a station's switches under it
constexpr glm::vec2 kScreen{0.44f, 0.26f};
constexpr int kScreenWide = 256;
constexpr int kScreenHigh = 152;
constexpr float kSwitchRow = -0.155f;
float ConsoleX(int k)
{
    return 0.14f - 0.14f * static_cast<float>(k);
}
// The transmitter
constexpr float kCaseTop = 0.115f;
constexpr glm::vec2 kCasePanel{0.64f, 0.44f};
constexpr glm::vec3 kSenderAt{0.14f, kCaseTop, -0.06f};
constexpr glm::vec3 kPowerAt{-0.14f, kCaseTop, -0.06f};

const char* const kSystemLabels[MissionRules::kConsoleSystems] = {"1 SCRUBBERS", "2 PUMPS", "3 FANS"};
const char* const kHullLabels[MissionRules::kConsoleSystems] = {"1 GRAVITY", "2 SCRUBBERS", "3 FANS"};

// A secured terminal's keypad, on the bench at the terminal's right hand (in the terminal's frame)
constexpr glm::vec3 kPadAt{-0.43f, -0.168f, -0.1f};
constexpr float kPadTilt = -0.26f;
constexpr glm::vec3 kPadSize{0.16f, 0.04f, 0.2f};
constexpr float kKeyPitchX = 0.044f;
constexpr float kKeyPitchZ = 0.04f;
// Where a key is on the case's top, and what is printed on it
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
// A faulted terminal's supply box
constexpr glm::vec3 kCoverSize{0.35f, 0.37f, 0.012f};
constexpr float kCoverMiddle = 0.07f; // Its middle, up the box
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

// Lettering (made facing -z) laid on a thing's top, to be read from its -z side
const glm::mat4 kLaidFlat = glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));

glm::quat ThingTurn(float yaw)
{
    // As a thing is turned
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

// Boxes, each its size and its middle, made into one mesh
MeshData Boxes(std::initializer_list<std::pair<glm::vec3, glm::vec3>> boxes)
{
    MeshData mesh;
    for (const auto& [size, middle] : boxes)
    {
        mesh.Append(Primitives::Box(size), glm::translate(glm::mat4(1.0f), middle));
    }
    return mesh;
}

// A flat picture, `w` by `h`, to be seen from -z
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

// The same lying flat, face up, to be read standing at its -z side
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

// A picture on something
Material Pictured(TextureHandle texture, float glow)
{
    Material material = Material::Diffuse(glm::vec3(1.0f), 0.4f);
    material.baseColorTexture = texture;
    material.emissive = glm::vec3(glow);
    material.emissiveTextured = true;
    return material;
}

// Text centred on `x`
void Centred(ScreenCanvas& canvas, int x, int y, const char* text, Rgb colour, int scale)
{
    canvas.Text(x - canvas.TextWidth(text, scale) / 2, y, text, colour, scale);
}

// The board's plate, behind its switches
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
    // The warning along its foot
    canvas.Fill(0.0f, static_cast<float>(v(-0.27f)), static_cast<float>(canvas.width), static_cast<float>(v(-0.33f)), {214, 170, 28});
    Centred(canvas, canvas.width / 2, v(-0.27f) + 7, "ISOLATE BEFORE WORK", {20, 18, 10}, 1);
}

// The transmitter's panel, under its lid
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

Entity MissionProps::Model(Scene& scene, const char* name, const Material& own, const glm::vec3& at, const glm::quat& turn, const glm::vec3& local,
                           bool shadow)
{
    // What is the game's own to colour first, where there is any of it
    using Kind = FacilityMap::Piece::Kind;
    const std::vector<PropKit::Part>& parts = PropKit::Find(name);
    size_t first = 0;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        if (parts[i].kind == Kind::Own)
        {
            first = i;
        }
    }
    const bool lent = !parts.empty() && parts[first].kind == Kind::Own;
    const auto put = [&](size_t i)
    {
        const MeshHandle mesh = i < parts.size() ? m_meshes->Upload(parts[i].mesh, "prop_" + std::string(name) + "_" + std::to_string(i)) : MeshHandle{};
        return Part(scene, name, mesh, i < parts.size() && parts[i].kind != Kind::Own ? FacilityMap::PartMaterial(parts[i].kind) : own, at, turn, local,
                    shadow && (i >= parts.size() || parts[i].kind != Kind::Glass));
    };
    const Entity leader = put(first);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        if (i != first)
        {
            m_riders.push_back({put(i), leader, !lent, FacilityMap::PartMaterial(parts[i].kind).emissive});
        }
    }
    return leader;
}

Entity MissionProps::Model(Scene& scene, const char* name, const glm::vec3& at, const glm::quat& turn, const glm::vec3& local, bool shadow)
{
    return Model(scene, name, kSteelMaterial, at, turn, local, shadow);
}

void MissionProps::CarryRiders(Scene& scene)
{
    for (const Rider& rider : m_riders)
    {
        const Transform* leads = scene.GetTransform(rider.leader);
        Transform* transform = scene.GetTransform(rider.entity);
        const MeshRenderer* shown = scene.GetMeshRenderer(rider.leader);
        MeshRenderer* renderer = scene.GetMeshRenderer(rider.entity);
        if (leads == nullptr || transform == nullptr || shown == nullptr || renderer == nullptr)
        {
            continue;
        }
        transform->position = leads->position;
        transform->rotation = leads->rotation;
        renderer->visible = shown->visible;
        // Lit under the pointer all together
        if (rider.glows)
        {
            renderer->material.emissive = rider.light + shown->material.emissive;
        }
    }
}

MissionProps::Moving MissionProps::Mover(Scene& scene, const char* name, MeshHandle mesh, const Material& material, const glm::vec3& at,
                                         const glm::quat& turn, const glm::vec3& pivot, const glm::vec3& axis, float off, float on, float speed)
{
    return Turning(Part(scene, name, mesh, material, at, turn, pivot), at, turn, pivot, axis, off, on, speed);
}

MissionProps::Moving MissionProps::Mover(Scene& scene, const char* name, const Material& own, const glm::vec3& at, const glm::quat& turn,
                                         const glm::vec3& pivot, const glm::vec3& axis, float off, float on, float speed)
{
    return Turning(Model(scene, name, own, at, turn, pivot), at, turn, pivot, axis, off, on, speed);
}

MissionProps::Moving MissionProps::Mover(Scene& scene, const char* name, const glm::vec3& at, const glm::quat& turn, const glm::vec3& pivot,
                                         const glm::vec3& axis, float off, float on, float speed)
{
    return Turning(Model(scene, name, at, turn, pivot), at, turn, pivot, axis, off, on, speed);
}

MissionProps::Moving MissionProps::Turning(Entity entity, const glm::vec3& at, const glm::quat& turn, const glm::vec3& pivot, const glm::vec3& axis,
                                           float off, float on, float speed)
{
    Moving part;
    part.entity = entity;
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
    // Eased at both ends, as a hand moves a thing
    const float eased = part.t * part.t * (3.0f - 2.0f * part.t);
    if (Transform* transform = scene.GetTransform(part.entity))
    {
        transform->rotation = part.turn * glm::angleAxis(part.off + (part.on - part.off) * eased, part.axis);
        transform->position = part.at + part.turn * part.pivot;
    }
}

AABB MissionProps::BoxOf(const Scene& scene, Entity entity) const
{
    AABB box;
    const auto take = [&](Entity part)
    {
        const MeshRenderer* renderer = scene.GetMeshRenderer(part);
        const Mesh* mesh = renderer != nullptr ? m_meshes->Get(renderer->mesh) : nullptr;
        if (mesh != nullptr && mesh->bounds.IsValid())
        {
            box.min = glm::min(box.min, mesh->bounds.min);
            box.max = glm::max(box.max, mesh->bounds.max);
        }
    };
    take(entity);
    for (const Rider& rider : m_riders)
    {
        if (rider.leader == entity)
        {
            take(rider.entity);
        }
    }
    return box;
}

void MissionProps::Control(const Scene& scene, InteractionSystem& interactions, Entity entity, InteractionKind kind, int payload, const glm::vec3& focus, float range,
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
    // Pointed at anywhere on it, its riders too
    if (const AABB box = BoxOf(scene, entity); box.IsValid())
    {
        interactable.boxMin = box.min;
        interactable.boxMax = box.max;
    }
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
    m_meshes = &meshes;
    m_kind = plan.kind;
    m_hull = plan.hull;
    m_lastTime = -1.0f;

    BuildCrate(scene, meshes, physics, shuttle, plan);
    if (plan.AtRack()) // The data in a server rack
    {
        BuildRack(scene, meshes, interactions, plan);
    }
    else if (plan.building >= 0) // A terminal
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

    // The breaker board of the building whose power is out, to be worked
    if (plan.powerOut && plan.building >= 0 && plan.building < static_cast<int>(site.buildings.size()))
    {
        glm::vec3 at;
        float yaw = 0.0f;
        if (BreakerPanel(site.buildings[static_cast<size_t>(plan.building)], at, yaw))
        {
            BuildBoard(scene, meshes, textures, physics, interactions, at, yaw, site.buildings[static_cast<size_t>(plan.building)].board.lean);
        }
    }

    // A survey's markers
    if (plan.kind == MissionPlan::Kind::Survey)
    {
        BuildMarkers(scene, meshes, interactions, plan);
    }
    // A beacon's place and its parts' crate
    if (plan.kind == MissionPlan::Kind::Beacon && !plan.markers.empty())
    {
        BuildBeacon(scene, meshes, textures, interactions, plan);
    }
    if (plan.kind == MissionPlan::Kind::Samples)
    {
        BuildOutcrops(scene, meshes, physics, interactions, plan, shuttle);
    }
    // A signal's transmitter
    if (plan.AtTransmitter() && !plan.markers.empty())
    {
        BuildTransmitter(scene, meshes, textures, physics, interactions, plan.markers.front(), plan.seed);
    }

    // The shuttle's console, at the front of its cabin, to press
    m_console = shuttle.Part("console");
    m_consoleScreen = shuttle.Part("fx_console_screen");
    if (plan.Valid() && m_console.IsValid())
    {
        Interactable interactable;
        interactable.entity = m_console;
        interactable.kind = InteractionKind::Launch;
        interactable.range = 2.2f;
        interactions.Register(interactable);
    }
    else
    {
        m_console = Entity{};
    }
}

void MissionProps::DressBoard(Board& board, Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, const glm::vec3& at, float yaw, const glm::quat& lean)
{
    const glm::vec3 size = MissionSpec::kBreakerSize;
    const glm::quat turn = lean * ThingTurn(yaw);
    const float front = -size.z * 0.5f;
    const float back = size.z * 0.5f - 0.01f; // the face of its back plate, inside
    // Its box, open at the front
    board.box = Model(scene, "mission_board", at, turn, glm::vec3(0.0f));
    board.at = at;
    board.turn = turn;
    Collider(physics, size, at, turn);

    // The plate its switches are on, labelled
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

    // The main switch
    const glm::vec3 mainBlock{0.12f, 0.15f, 0.04f};
    board.mainBase = Model(scene, "mission_board_main", at, turn, {0.0f, kMainRow, back - mainBlock.z * 0.5f});
    board.main = Mover(scene, "mission_board_main_lever", at, turn, {0.0f, kMainRow, back - mainBlock.z},
                         {1.0f, 0.0f, 0.0f}, -2.69f, -0.45f, 3.5f);
    board.mainLamp = Model(scene, "mission_board_lamp", kGlassMaterial, at, turn, {-0.2f, kMainRow + 0.03f, back - 0.006f}, false);

    // The breakers
    const glm::vec3 breaker{0.06f, 0.13f, 0.045f};
    for (int i = 0; i < MissionSpec::kBoardBreakers; ++i)
    {
        const size_t s = static_cast<size_t>(i);
        const float x = BreakerX(i);
        board.breakers[s] = Model(scene, "mission_board_breaker", at, turn, {x, kBreakerRow, back - breaker.z * 0.5f});
        board.levers[s] = Mover(scene, "mission_board_breaker_lever", at, turn, {x, kBreakerRow, back - breaker.z},
                                  {1.0f, 0.0f, 0.0f}, -2.59f, -0.55f, 11.0f);
        board.leds[s] = Model(scene, "mission_board_led", kGlassMaterial, at, turn, {x, kBreakerRow + 0.09f, back - 0.004f}, false);
    }

    // Its door, hung on the viewer's left and swung out toward them
    board.door = Mover(scene, "mission_board_door", at, turn, {size.x * 0.5f, 0.0f, front - 0.008f},
                         {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 1.7f);
    board.built = true;
}

void MissionProps::BuildBoard(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                              const glm::vec3& at, float yaw, const glm::quat& lean)
{
    DressBoard(m_board, scene, meshes, textures, physics, at, yaw, lean);
    const glm::vec3 size = MissionSpec::kBreakerSize;
    Control(scene, interactions, m_board.box, InteractionKind::Device, static_cast<int>(Device::Board), {0.0f, 0.0f, -size.z * 0.5f}, 2.2f);
    Control(scene, interactions, m_board.mainBase, InteractionKind::Breaker, MissionRules::kBoardMain, {0.0f, 0.0f, -0.05f}, 1.9f, true);
    for (int i = 0; i < MissionSpec::kBoardBreakers; ++i)
    {
        Control(scene, interactions, m_board.breakers[static_cast<size_t>(i)], InteractionKind::Breaker, MissionRules::kBoardBreaker + i, {0.0f, 0.0f, -0.03f}, 1.9f, true);
    }
    Control(scene, interactions, m_board.door.entity, InteractionKind::Breaker, MissionRules::kBoardDoor, {-size.x * 0.75f, 0.0f, -0.02f}, 2.2f, true);
}

int MissionProps::AddBox(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions, const glm::vec3& at, float yaw,
                         int payload, const glm::quat& lean)
{
    Board& board = m_boxes.emplace_back();
    DressBoard(board, scene, meshes, textures, physics, at, yaw, lean);
    Control(scene, interactions, board.box, InteractionKind::Breaker, payload, {0.0f, 0.0f, -MissionSpec::kBreakerSize.z * 0.5f}, 2.2f);
    return static_cast<int>(m_boxes.size()) - 1;
}

void MissionProps::ShowBox(Scene& scene, InteractionSystem& interactions, int box, bool out, float time, float dt)
{
    if (box < 0 || box >= static_cast<int>(m_boxes.size()))
    {
        return;
    }
    Board& board = m_boxes[static_cast<size_t>(box)];
    board.opened = board.opened || out;
    Swing(scene, board.door, board.opened, dt * 2.0f);
    Swing(scene, board.main, !out, dt);
    for (size_t i = 0; i < board.levers.size(); ++i)
    {
        Swing(scene, board.levers[i], true, dt);
        SetGlow(scene, board.leds[i], out ? glm::vec3(0.0f) : Good());
    }
    SetGlow(scene, board.mainLamp, out ? Bad() * (0.6f + 0.4f * std::sin(time * 4.0f)) : Good());
    Offer(interactions, board.box, out, "Switch on", "breaker box");
}

void MissionProps::BuildTerminal(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                                 const MissionPlan& plan)
{
    const glm::vec3 size = MissionSpec::kTerminalSize;
    const glm::quat turn = plan.lean * ThingTurn(plan.terminalYaw);
    m_terminal.body = Model(scene, "mission_terminal", plan.terminal, turn, glm::vec3(0.0f));
    Collider(physics, size, plan.terminal, turn);

    // Its screen, drawn into as the mission goes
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
        // A station's console
        const float face = -size.z * 0.5f;
        Control(scene, interactions, m_terminal.body, InteractionKind::Device, static_cast<int>(Device::Console), {0.0f, 0.0f, face}, 2.2f);
        for (int k = 0; k < MissionRules::kConsoleSystems; ++k)
        {
            const size_t s = static_cast<size_t>(k);
            m_terminal.plates[s] = Model(scene, "mission_console_plate", plan.terminal, turn, {ConsoleX(k), kSwitchRow, face - 0.004f});
            m_terminal.levers[s] = Mover(scene, "mission_console_lever", plan.terminal, turn, {ConsoleX(k), kSwitchRow, face - 0.008f},
                                         {1.0f, 0.0f, 0.0f}, -2.64f, -0.5f, 11.0f);
            Control(scene, interactions, m_terminal.plates[s], InteractionKind::Terminal, k + 1, {0.0f, 0.0f, -0.02f}, 1.9f, true);
        }
    }
    else
    {
        // In the terminal's own frame
        Control(scene, interactions, m_terminal.body, InteractionKind::Terminal, 0, {0.0f, 0.0f, -size.z * 0.5f}, 2.2f);
        // The slot its drive comes out of, and the lamp by it
        const float face = -size.z * 0.5f;
        Part(scene, "mission_terminal_slot_rim", meshes.Upload(Primitives::Box({0.196f, 0.074f, 0.006f}), "mission_terminal_slot_rim"), kLeverMaterial,
             plan.terminal, turn, {0.0f, -MissionSpec::kSlotDrop, face - 0.002f}, false);
        Part(scene, "mission_terminal_slot", meshes.Upload(Primitives::Box({0.168f, 0.056f, 0.002f}), "mission_terminal_slot"),
             Material::Diffuse({0.004f, 0.004f, 0.004f}, 0.9f), plan.terminal, turn, {0.0f, -MissionSpec::kSlotDrop, face - 0.0052f}, false);
        m_terminal.slotLamp = Part(scene, "mission_terminal_slot_lamp", meshes.Upload(Primitives::Box({0.012f, 0.012f, 0.005f}), "mission_terminal_slot_lamp"),
                                   kGlassMaterial, plan.terminal, turn, {-0.12f, -MissionSpec::kSlotDrop, face - 0.003f}, false);
    }

    if (plan.stand)
    {
        const glm::vec3 stand{MissionSpec::kStandTop.x, MissionSpec::kStandHeight, MissionSpec::kStandTop.z};
        const glm::vec3 at = plan.terminal - plan.lean * glm::vec3(0.0f, size.y * 0.5f + stand.y * 0.5f, 0.0f);
        Model(scene, "mission_station", at, turn, glm::vec3(0.0f));
        Collider(physics, stand, at, turn);
        Model(scene, "mission_station_seam", at, turn, {0.0f, stand.y * 0.5f - 0.12f, 0.0f}, false);
    }
}

void MissionProps::BuildKeypad(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const SitePlan& site,
                               const MissionPlan& plan)
{
    const glm::quat turn = plan.lean * ThingTurn(plan.terminalYaw);
    const glm::vec3 at = plan.terminal + turn * kPadAt;
    const glm::quat padTurn = turn * glm::angleAxis(kPadTilt, glm::vec3(1.0f, 0.0f, 0.0f));
    m_keypad.body = Model(scene, "mission_keypad", at, padTurn, glm::vec3(0.0f));
    Collider(physics, kPadSize, at, padTurn);
    Control(scene, interactions, m_keypad.body, InteractionKind::Device, static_cast<int>(Device::Keypad), {0.0f, kPadSize.y * 0.5f, 0.0f}, 2.2f);

    // Its keys, each pressed by hand
    MeshData labels;
    for (int k = 0; k < MissionRules::kKeys; ++k)
    {
        const glm::vec3 key = KeyAt(k);
        const Material& material = k == MissionRules::kKeyClear ? kRedMaterial : k == MissionRules::kKeyEnter ? kEnterMaterial : kLeverMaterial;
        m_keypad.keys[static_cast<size_t>(k)] = Model(scene, "mission_keypad_key", material, at, padTurn, key, false);
        Control(scene, interactions, m_keypad.keys[static_cast<size_t>(k)], InteractionKind::Terminal, MissionRules::kKeyPayload + k, glm::vec3(0.0f), 1.9f, true);
        const float height = k >= 10 ? 0.0065f : 0.012f;
        labels.Append(Lettering::Mesh(KeyLabel(k), height), glm::translate(glm::mat4(1.0f), key + glm::vec3(0.0f, 0.0072f, 0.0f)) * kLaidFlat);
    }
    Part(scene, "mission_keypad_labels", meshes.Upload(labels, "mission_keypad_labels"), Material::Diffuse({0.82f, 0.82f, 0.78f}, 0.5f), at, padTurn,
         glm::vec3(0.0f), false);
    // Its lamp, at the back
    m_keypad.lamp = Model(scene, "mission_keypad_lamp", kGlassMaterial, at,
                         padTurn, {0.0f, kPadSize.y * 0.5f + 0.003f, kPadSize.z * 0.5f - 0.018f}, false);

    {
        Material sticky = Material::Diffuse({0.96f, 0.88f, 0.36f}, 0.85f);
        sticky.emissive = {0.12f, 0.1f, 0.03f};
        const glm::vec3 spot = plan.terminal + turn * glm::vec3(0.4f, -MissionSpec::kTerminalSize.y * 0.5f + 0.003f, -0.12f);
        m_hintNote = Part(scene, "mission_hint_note", meshes.Upload(TopQuad(0.17f, 0.1f), "mission_hint_note"), sticky, spot,
                          turn * glm::angleAxis(0.35f, glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(0.0f), false);
        Control(scene, interactions, m_hintNote, InteractionKind::Generic, 0, glm::vec3(0.0f), 2.2f);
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
            floor = up >= 0 ? "FLOOR " + std::to_string(up + 1) : "BASEMENT " + std::to_string(-up);
            // Said either way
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
        scrawl.Append(Lettering::Mesh(("CODE IN " + room).c_str(), 0.009f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, 0.025f}) * kLaidFlat);
        scrawl.Append(Lettering::Mesh(floor.c_str(), 0.009f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, 0.0f}) * kLaidFlat);
        if (!building.empty())
        {
            scrawl.Append(Lettering::Mesh(building.c_str(), 0.009f), glm::translate(glm::mat4(1.0f), {0.0f, 0.0015f, -0.025f}) * kLaidFlat);
        }
        Part(scene, "mission_hint_writing", meshes.Upload(scrawl, "mission_hint_writing"), Material::Diffuse({0.08f, 0.08f, 0.2f}, 0.6f), spot,
             turn * glm::angleAxis(0.35f, glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(0.0f), false);
    }

    // The note with the code on it
    m_note.turn = ThingTurn(plan.clueYaw + (static_cast<float>(plan.code % 7u) - 3.0f) * 0.07f);
    m_note.at = plan.clue;
    Material paper = Material::Diffuse({0.95f, 0.85f, 0.3f}, 0.85f);
    paper.emissive = {0.22f, 0.19f, 0.06f};
    m_note.paper = Part(scene, "mission_note", meshes.Upload(TopQuad(0.297f, 0.21f), "mission_note"), paper, m_note.at, m_note.turn, glm::vec3(0.0f), false);
    Control(scene, interactions, m_note.paper, InteractionKind::Device, static_cast<int>(Device::Note), glm::vec3(0.0f), 2.6f);
    {
        const glm::quat lampTurn = ThingTurn(plan.clueYaw);
        const glm::vec3 base = plan.clue + lampTurn * glm::vec3(0.32f, 0.0f, 0.06f);
        Model(scene, "mission_note_lamp", base, lampTurn, glm::vec3(0.0f));
        Material bulb = Material::Diffuse({1.0f, 0.95f, 0.8f}, 0.3f);
        bulb.emissive = {3.0f, 2.6f, 1.8f};
        Model(scene, "mission_note_bulb", bulb, base, lampTurn, {0.0f, 0.31f, -0.2f}, false);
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
    // The box: a steel tray off the wall
    const float stripTop = kCoverMiddle - kCoverSize.y * 0.5f;
    const float strip = stripTop + size.y * 0.5f;
    m_fuseBox.body = Model(scene, "mission_fusebox", at, turn, glm::vec3(0.0f));
    Collider(physics, size, at, turn);
    Control(scene, interactions, m_fuseBox.body, InteractionKind::Device, static_cast<int>(Device::FuseBox), {0.0f, 0.0f, -size.z * 0.5f}, 2.2f);

    // Inside: the rail, the fuse holders on it
    Model(scene, "mission_fusebox_rail", at, turn,
         {0.0f, kFuseRow, 0.03f});
    MeshData labels;
    for (int f = 0; f < MissionSpec::kFuses; ++f)
    {
        const size_t s = static_cast<size_t>(f);
        Model(scene, "mission_fusebox_holder", at, turn, {FuseX(f), kFuseRow, 0.012f});
        m_fuseBox.carriers[s] = Mover(scene, "mission_fusebox_carrier", at, turn, {FuseX(f), kFuseRow - 0.045f, -0.003f},
                                      {1.0f, 0.0f, 0.0f}, -1.15f, 0.0f, 7.0f);
        Control(scene, interactions, m_fuseBox.carriers[s].entity, InteractionKind::Terminal, MissionRules::kBoxPayload + MissionRules::kBoxFuse + f,
                {0.0f, 0.0f, 0.0f}, 1.9f, true);
        char label[16];
        std::snprintf(label, sizeof(label), "F%d", f + 1);
        labels.Append(Lettering::Mesh(label, 0.012f), glm::translate(glm::mat4(1.0f), {FuseX(f), kFuseRow + 0.09f, 0.0275f}));
        labels.Append(Lettering::Mesh(kFuseLabels[f], 0.0072f), glm::translate(glm::mat4(1.0f), {FuseX(f), kFuseRow - 0.075f, 0.0275f}));
    }
    // Along the bottom
    labels.Append(Lettering::Mesh("TERMINAL SUPPLY", 0.0085f),
                  glm::translate(glm::mat4(1.0f), {0.055f, -size.y * 0.5f + strip * 0.5f, -size.z * 0.5f - 0.0005f}));
    Part(scene, "mission_fusebox_labels", meshes.Upload(labels, "mission_fusebox_labels"), Material::Diffuse({0.85f, 0.85f, 0.8f}, 0.5f), at, turn,
         glm::vec3(0.0f), false);
    const glm::vec3 isolatorAt{-0.11f, -size.y * 0.5f + strip * 0.5f, -size.z * 0.5f - 0.004f};
    Model(scene, "mission_fusebox_isolator_plate",
         at, turn, isolatorAt, false);
    m_fuseBox.isolator = Mover(scene, "mission_fusebox_isolator", at, turn, isolatorAt + glm::vec3(0.0f, 0.0f, -0.004f), {0.0f, 0.0f, 1.0f}, glm::half_pi<float>(), 0.0f, 6.0f);
    Control(scene, interactions, m_fuseBox.isolator.entity, InteractionKind::Terminal, MissionRules::kBoxPayload + MissionRules::kBoxIsolator, {0.0f, 0.0f, 0.0f}, 1.9f,
            true);

    // The cover, on its hinge at its left (the viewer's)
    const glm::vec3 hinge{kCoverSize.x * 0.5f, kCoverMiddle, kCoverFront};
    m_fuseBox.cover = Mover(scene, "mission_fusebox_cover", at, turn,
                            hinge, {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 2.4f);
    MeshData spare = Primitives::Cylinder(0.0075f, 0.04f, 10);
    m_fuseBox.spare = Mover(scene, "mission_fusebox_spare", at, turn, hinge,
                            {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 2.4f);
    for (int s = 0; s < 4; ++s)
    {
        const glm::vec3 screw{(s % 2 == 0 ? 1.0f : -1.0f) * (kCoverSize.x * 0.5f - 0.02f), kCoverMiddle + (s < 2 ? 1.0f : -1.0f) * (kCoverSize.y * 0.5f - 0.02f),
                              kCoverFront - kCoverSize.z * 0.5f - 0.003f};
        m_fuseBox.screws[static_cast<size_t>(s)] = Model(scene, "mission_fusebox_screw", at, turn, screw, false);
        Control(scene, interactions, m_fuseBox.screws[static_cast<size_t>(s)], InteractionKind::Terminal, MissionRules::kBoxPayload + MissionRules::kBoxScrew + s,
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
    // Its own frame
    const glm::vec3 size = MissionSpec::kCabinetSize;
    const float plinth = MissionSpec::kCabinetPlinth;
    const glm::quat turn = ThingTurn(plan.cabinetYaw);
    const glm::vec3 at = plan.cabinet;
    m_cabinet.at = at;
    m_cabinet.turn = turn;
    m_cabinet.built = true;
// A feeder pillar's green
    const float middle = plinth + size.y * 0.5f;
    Model(scene, "mission_cabinet_plinth", at, turn, {0.0f, plinth * 0.5f - 0.1f, 0.0f});
    m_cabinet.body = Model(scene, "mission_cabinet", at, turn, glm::vec3(0.0f));
    const float panel = size.z * 0.5f - 0.06f; // The panel's face, inside
    const float solid = size.z * 0.5f - panel;
    Collider(physics, {size.x, size.y + plinth, solid}, at + turn * glm::vec3(0.0f, (size.y + plinth) * 0.5f, size.z * 0.5f - solid * 0.5f), turn);
    Control(scene, interactions, m_cabinet.body, InteractionKind::Device, static_cast<int>(Device::Cabinet), {0.0f, middle, -size.z * 0.5f}, 2.4f);
    Model(scene, "mission_cabinet_panel", at,
         turn, {0.0f, middle, panel + 0.005f});

    // The switches
    const float row = middle + 0.12f;
    const glm::vec3 mainAt{0.25f, row, panel - 0.005f};
    const glm::vec3 standbyAt{-0.25f, row, panel - 0.005f};
    const glm::vec3 changeAt{0.0f, row, panel - 0.005f};
    Model(scene, "mission_cabinet_plate", at, turn, mainAt, false);
    Model(scene, "mission_cabinet_plate", at, turn, standbyAt, false);
    Model(scene, "mission_cabinet_change_plate", at, turn,
         changeAt, false);
    m_cabinet.main = Mover(scene, "mission_cabinet_main", at, turn, mainAt + glm::vec3(0.0f, 0.0f, -0.005f), {0.0f, 0.0f, 1.0f},
                           glm::half_pi<float>(), 0.0f, 6.0f);
    m_cabinet.standby = Mover(scene, "mission_cabinet_standby", at, turn, standbyAt + glm::vec3(0.0f, 0.0f, -0.005f),
                              {0.0f, 0.0f, 1.0f}, glm::half_pi<float>(), 0.0f, 6.0f);
    m_cabinet.changeover = Mover(scene, "mission_cabinet_changeover", at, turn, changeAt + glm::vec3(0.0f, 0.0f, -0.005f), {0.0f, 0.0f, 1.0f}, -0.9f, 0.9f, 4.0f);
    Control(scene, interactions, m_cabinet.main.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetMain, glm::vec3(0.0f), 2.0f,
            true);
    Control(scene, interactions, m_cabinet.standby.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetStandby, glm::vec3(0.0f),
            2.0f, true);
    Control(scene, interactions, m_cabinet.changeover.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetChangeover,
            glm::vec3(0.0f), 2.0f, true);
    m_cabinet.mainLamp = Model(scene, "mission_cabinet_lamp", kGlassMaterial, at, turn, mainAt + glm::vec3(0.0f, 0.13f, -0.004f), false);
    m_cabinet.standbyLamp = Model(scene, "mission_cabinet_lamp", kGlassMaterial, at, turn, standbyAt + glm::vec3(0.0f, 0.13f, -0.004f), false);
    m_cabinet.busLamp = Model(scene, "mission_cabinet_lamp", kGlassMaterial, at, turn, changeAt + glm::vec3(0.0f, 0.15f, -0.004f), false);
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

    // The door, on its hinge at its left (the viewer's)
    const glm::vec3 hinge{size.x * 0.5f, middle, -size.z * 0.5f - 0.01f};
    const glm::vec3 doorSize{size.x - 0.01f, size.y - 0.02f, 0.02f};
    m_cabinet.door = Mover(scene, "mission_cabinet_door", at, turn, hinge, {0.0f, 1.0f, 0.0f}, 0.0f, -1.9f, 2.0f);
    m_cabinet.doorPlate = Mover(scene, "mission_cabinet_door_plate", at, turn, hinge, {0.0f, 1.0f, 0.0f}, 0.0f, -1.9f, 2.0f);
    MeshData danger;
    danger.Append(Lettering::Mesh("DANGER", 0.04f), glm::translate(glm::mat4(1.0f), {-doorSize.x * 0.5f, 0.345f, -0.0145f}));
    danger.Append(Lettering::Mesh("400 VOLTS", 0.03f), glm::translate(glm::mat4(1.0f), {-doorSize.x * 0.5f, 0.285f, -0.0145f}));
    m_cabinet.doorWords = Mover(scene, "mission_cabinet_door_words", meshes.Upload(danger, "mission_cabinet_door_words"), kLeverMaterial, at, turn, hinge,
                                {0.0f, 1.0f, 0.0f}, 0.0f, -1.9f, 2.0f);
    Control(scene, interactions, m_cabinet.door.entity, InteractionKind::Terminal, MissionRules::kCabinetPayload + MissionRules::kCabinetDoor,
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
    // The main feed's lamp dark (its cable cut), the standby's lit
    SetGlow(scene, m_cabinet.mainLamp, glm::vec3(0.0f));
    SetGlow(scene, m_cabinet.standbyLamp, glm::vec3(0.75f, 0.5f, 0.08f));
    SetGlow(scene, m_cabinet.busLamp, state.fed ? Good() : glm::vec3(0.0f));
    const bool openable = Openable(Device::Cabinet, state);
    interactions.SetEnabled(m_cabinet.door.entity, openable);
    interactions.SetEnabled(m_cabinet.main.entity, workable && state.cabinetOpen);
    interactions.SetEnabled(m_cabinet.standby.entity, workable && state.cabinetOpen);
    interactions.SetEnabled(m_cabinet.changeover.entity, workable && state.cabinetOpen);
    Offer(interactions, m_cabinet.body, workable || openable, "Use", "feeder cabinet");
}

void MissionProps::BuildTransmitter(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                                    const glm::vec3& foot, uint32_t seed)
{
    const glm::vec3 box = MissionSpec::kTransmitterSize;
    // Turned by its seed
    const glm::quat turn = ThingTurn(static_cast<float>((seed * 2654435761u) >> 20) * 0.0015f);
    const glm::vec3 at = foot + glm::vec3(0.0f, box.y * 0.5f - 0.04f, 0.0f);
    const float bottom = -box.y * 0.5f;
    const glm::vec3 body{box.x, kCaseTop - bottom, box.z};
    const glm::vec3 bodyMiddle{0.0f, (kCaseTop + bottom) * 0.5f, 0.0f};
    const size_t inside = m_parts.size();
    m_transmitter.body = Model(scene, "mission_transmitter", at, turn, bodyMiddle);
    m_transmitter.at = at;
    m_transmitter.turn = turn;
    Control(scene, interactions, m_transmitter.body, InteractionKind::Device, static_cast<int>(Device::Transmitter), {0.0f, body.y * 0.5f, 0.0f}, 2.4f);
    Collider(physics, body, at + turn * bodyMiddle, turn);

    // Its panel, under the lid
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
    m_transmitter.senderBase = Model(scene, "mission_transmitter_switch", at, turn, kSenderAt + glm::vec3(0.0f, 0.006f, 0.0f));
    m_transmitter.powerBase = Model(scene, "mission_transmitter_switch", at, turn, kPowerAt + glm::vec3(0.0f, 0.006f, 0.0f));
    // Thrown away from whoever stands at it for on, toward them for off
    m_transmitter.sender = Mover(scene, "mission_transmitter_lever", kYellowMaterial, at, turn, kSenderAt + glm::vec3(0.0f, 0.012f, 0.0f),
                                 {1.0f, 0.0f, 0.0f}, -0.5f, 0.5f, 9.0f);
    m_transmitter.power = Mover(scene, "mission_transmitter_lever", kRedMaterial, at, turn, kPowerAt + glm::vec3(0.0f, 0.012f, 0.0f),
                                {1.0f, 0.0f, 0.0f}, -0.5f, 0.5f, 9.0f);
    m_transmitter.senderLed = Model(scene, "mission_transmitter_led", kGlassMaterial, at, turn, {kSenderAt.x, kCaseTop + 0.004f, 0.065f}, false);
    m_transmitter.powerLed = Model(scene, "mission_transmitter_led", kGlassMaterial, at, turn, {kPowerAt.x, kCaseTop + 0.004f, 0.065f}, false);
    Control(scene, interactions, m_transmitter.senderBase, InteractionKind::Terminal, MissionRules::kCaseSender, {0.0f, 0.04f, 0.0f}, 1.9f, true);
    Control(scene, interactions, m_transmitter.powerBase, InteractionKind::Terminal, MissionRules::kCasePower, {0.0f, 0.04f, 0.0f}, 1.9f, true);

    // All under the lid, out of the weather
    for (size_t i = inside; i < m_parts.size(); ++i)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[i]))
        {
            renderer->material.weathering = 0.0f;
        }
    }

    // Its lid, hung along the back and lifted over, its latches at the front
    const float lidHigh = box.y * 0.5f - kCaseTop;
    m_transmitter.lid = Mover(scene, "mission_transmitter_lid", at, turn, {0.0f, kCaseTop, box.z * 0.5f}, {1.0f, 0.0f, 0.0f},
                              0.0f, 1.9f, 1.4f);
    Control(scene, interactions, m_transmitter.lid.entity, InteractionKind::Terminal, MissionRules::kCaseLid, {0.0f, lidHigh, -box.z * 0.85f}, 2.4f, true);

    const glm::vec3 mount{-box.x * 0.5f - 0.03f, 0.0f, box.z * 0.3f};
    Model(scene, "mission_transmitter_mount", at, turn, mount);
    Model(scene, "mission_transmitter_aerial", at, turn, mount + glm::vec3(0.0f, 0.05f + MissionSpec::kAerialHeight * 0.5f, 0.0f));
    m_transmitter.beacon = Model(scene, "mission_transmitter_lamp",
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
    m_riders.clear();
    for (const BodyHandle body : m_colliders)
    {
        physics.DestroyBody(body);
    }
    m_colliders.clear();
    m_board = Board{};
    m_boxes.clear();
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
    m_crateParts.clear();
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

    // The shuttle's console
    if (m_console.IsValid())
    {
        const glm::vec3 glow = state.Launching() ? glm::vec3(0.8f, 0.1f, 0.06f) * (0.6f + 0.4f * std::abs(std::sin(time * 3.2f)))
                                                 : glm::vec3(0.05f, 0.1f, 0.16f);
        SetGlow(scene, m_consoleScreen, live ? glow : glm::vec3(0.02f));
        m_consoleLive = live;
        Offer(interactions, m_console, live, state.Launching() ? "Hold departure" : "Leave site", "");
    }
    CarryRiders(scene);
}

void MissionProps::ShowBoard(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt)
{
    // Worked until the power is back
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
    // The supply lamp
    SetGlow(scene, m_board.mainLamp,
            state.boardMain ? Good() : Bad() * (0.6f + 0.4f * std::sin(time * 4.0f)));
    interactions.SetEnabled(m_board.mainBase, workable && state.boardOpen);
    const bool openable = Openable(Device::Board, state);
    interactions.SetEnabled(m_board.door.entity, openable);
    Offer(interactions, m_board.box, workable || openable, "Use", "breaker board");
}

void MissionProps::ShowTerminal(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time,
                                float dt)
{
    using Stage = MissionState::Stage;
    const bool live = state.stage != Stage::None && state.stage != Stage::Over;
    // The screen
    const bool lit = state.powered && state.supplied && state.stage != Stage::None;
    // By the slot: amber and blinking as the drive is written, green once it is out
    if (MeshRenderer* renderer = scene.GetMeshRenderer(m_terminal.slotLamp))
    {
        const bool writing = state.stage == Stage::Downloading && std::fmod(time, 0.5f) < 0.3f;
        renderer->material.emissive = !lit ? glm::vec3(0.0f) : writing ? glm::vec3(2.6f, 1.2f, 0.15f) : state.stage == Stage::Carry ? Good() : glm::vec3(0.0f);
    }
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
        // Locked and lit, pressing the terminal is coming up to its keypad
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
    std::snprintf(key, sizeof(key), "%d %d %d %d %d %d %d %d %d", lit ? 1 : 0, static_cast<int>(state.stage), state.attended ? 1 : 0, amount,
                  static_cast<int>(state.device), blink, static_cast<int>(state.typedCount), static_cast<int>(state.typed), state.unlocked ? 1 : 0);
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
            canvas.Text(10, y, m_hull ? kHullLabels[k] : kSystemLabels[k], on ? green : dim, 2);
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
            line = blink != 0 ? "TRIPPED. START AGAIN" : "";
            colour = red;
        }
        else if (systems != 0 && !state.attended)
        {
            line = "STAND BY THE CONSOLE";
            colour = amber;
        }
        else if (systems != 0 && state.progress * 3.0f >= static_cast<float>(std::popcount(systems)) - 1e-3f)
        {
            line = "AT PRESSURE. NEXT";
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
                // Secured: each figure of the code as it is typed
                Centred(canvas, w / 2, 36, "SECURED", amber, 3);
                Centred(canvas, w / 2, 66, "ENTER ACCESS CODE", dim, 1);
                for (int f = 0; f < 4; ++f)
                {
                    const float x = static_cast<float>(w / 2 - 70 + f * 36);
                    canvas.Box(x, 86.0f, x + 32.0f, 122.0f, f < state.typedCount ? amber : dim);
                    if (f < state.typedCount)
                    {
                        int figure = state.typed;
                        for (int after = state.typedCount - 1 - f; after > 0; --after)
                        {
                            figure /= 10;
                        }
                        Centred(canvas, static_cast<int>(x) + 16, 93, KeyLabel(figure % 10), amber, 3);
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
    // Sending once it is on the air again too, brought back
    const bool sending = powered && (state.device & MissionState::kSenderOff) == 0 && state.stage != Stage::None;
    Swing(scene, m_transmitter.lid, open, dt);
    Swing(scene, m_transmitter.sender, (state.device & MissionState::kSenderOff) == 0, dt);
    Swing(scene, m_transmitter.power, (state.device & MissionState::kPowerOff) == 0, dt);
    // The beacon
    const float beat = std::fmod(time, 1.6f);
    const glm::vec3 beacon = sending ? Bad() * (beat < 0.12f || (beat > 0.26f && beat < 0.38f) ? 1.0f : 0.06f)
                             : powered ? glm::vec3(0.7f, 0.42f, 0.08f)
                                       : glm::vec3(0.0f);
    SetGlow(scene, m_transmitter.beacon, beacon);
    SetGlow(scene, m_transmitter.senderLed, sending ? glm::vec3(0.9f, 0.55f, 0.08f) * (0.6f + 0.4f * std::sin(time * 23.0f)) : glm::vec3(0.0f));
    SetGlow(scene, m_transmitter.powerLed, powered ? Good() : glm::vec3(0.0f));
    const bool workable = state.stage == Stage::Find;
    const bool openable = Openable(Device::Transmitter, state);
    interactions.SetEnabled(m_transmitter.lid.entity, openable);
    interactions.SetEnabled(m_transmitter.senderBase, workable && open);
    interactions.SetEnabled(m_transmitter.powerBase, workable && open);
    Offer(interactions, m_transmitter.body, workable || openable, "Use", "transmitter");
}

namespace
{
// A beacon's parts, from its foot
constexpr float kDishHigh = 3.3f;
constexpr float kMastLean = 1.1f; // Leaning on its prop, until its dish is on
constexpr float kSeated = 1.35f;  // A part home, and looked at a moment longer
constexpr glm::vec3 kCellAt{0.35f, 0.17f, 0.15f};
// The cold case's grooves
constexpr float kCoreApart = 0.11f;
constexpr float kCoreLies = -0.045f;
} // namespace

bool MissionProps::View(Device device, glm::vec3& eye, glm::vec3& target) const
{
    // Each from where somebody working it would have their head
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
        // The keypad and the whole screen beside it
        target = m_terminal.at + m_terminal.turn * glm::vec3(-0.2f, -0.1f, -0.13f);
        eye = m_terminal.at + m_terminal.turn * glm::vec3(-0.24f, 0.24f, -0.7f);
        return true;
    case Device::Cabinet:
        if (!m_cabinet.built)
        {
            return false;
        }
        // Standing in front of it, looking in at its switches
        target = m_cabinet.at + m_cabinet.turn * glm::vec3(0.0f, MissionSpec::kCabinetPlinth + MissionSpec::kCabinetSize.y * 0.56f, 0.0f);
        // Nearer with its door out of the way
        eye = m_cabinet.at + m_cabinet.turn * glm::mix(glm::vec3(0.0f, 1.45f, -0.95f), glm::vec3(0.0f, 1.32f, -0.55f), glm::smoothstep(0.6f, 1.0f, m_cabinet.door.t));
        return true;
    case Device::FuseBox:
        if (!m_fuseBox.built)
        {
            return false;
        }
        // Square on to it, its isolator and its holders both in sight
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
        // Square on to the bay, a little over it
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
        // The part being fitted
        if (m_beacon.seen == 0)
        {
            target = m_beacon.at + m_beacon.turn * glm::vec3(0.25f, 0.45f, 0.0f);
            eye = m_beacon.at + m_beacon.turn * glm::vec3(0.1f, 1.45f, -1.25f);
            return true;
        }
        if (m_beacon.seen == 1)
        {
            const glm::vec3 head = m_beacon.at + m_beacon.frame * glm::vec3(0.0f, kDishHigh, 0.0f);
            target = head;
            eye = head + m_beacon.turn * glm::vec3(-0.35f, 0.4f, -1.35f);
            return true;
        }
        if (m_beacon.seen == 2)
        {
            target = m_beacon.at + m_beacon.turn * (kCellAt + glm::vec3(0.0f, 0.1f, 0.0f));
            eye = m_beacon.at + m_beacon.turn * (kCellAt + glm::vec3(-0.12f, 1.05f, -0.95f));
            return true;
        }
        // In front of its box on the mast, its dish up over it in sight
        target = m_beacon.at + m_beacon.turn * glm::vec3(0.0f, 1.55f, 0.0f);
        eye = m_beacon.at + m_beacon.turn * glm::vec3(0.12f, 1.72f, -0.88f);
        return true;
    case Device::Filler:
    case Device::Pump:
    case Device::Valves:
    {
        if (!m_plant.built)
        {
            return false;
        }
        // Square on to it, a little over it
        const glm::vec3& at = device == Device::Filler ? m_plant.fillerAt : device == Device::Pump ? m_plant.pumpAt : m_plant.valvesAt;
        const glm::quat& turn = device == Device::Filler ? m_plant.fillerTurn : device == Device::Pump ? m_plant.pumpTurn : m_plant.valvesTurn;
        // The pump from a little to one side and over it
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
        // In front of it and a little to the lever's side, its carriage
        if (!m_drill.built || m_drill.drawnAt < 0)
        {
            return false;
        }
        const glm::vec3& at = m_outcropAt[static_cast<size_t>(m_drill.drawnAt)];
        const glm::quat& turn = m_outcropTurn[static_cast<size_t>(m_drill.drawnAt)];
        target = at + turn * glm::vec3(0.04f, 1.32f - m_drill.shownDrop * 0.5f, 0.0f);
        eye = at + turn * glm::vec3(0.2f, 1.6f - m_drill.shownDrop * 0.25f, -0.72f);
        return true;
    }
    case Device::ColdCase:
        if (!m_coldCase.body.IsValid())
        {
            return false;
        }
        // Over its open side, down into it
        target = m_coldCase.at + m_coldCase.turn * glm::vec3(0.0f, 0.06f, 0.0f);
        eye = m_coldCase.at + m_coldCase.turn * glm::vec3(-0.36f, 0.72f, 0.0f);
        return true;
    default:
        // A survey's marker: over its bubble, its legs' clamps in sight
        if (const int marker = MarkerOf(device); marker >= 0 && marker < static_cast<int>(m_survey.size()) && m_survey[static_cast<size_t>(marker)].shown)
        {
            const SurveyMarker& one = m_survey[static_cast<size_t>(marker)];
            target = one.stands + one.frame * glm::vec3(0.0f, 0.8f, 0.0f);
            eye = one.stands + one.turn * glm::vec3(0.05f, 1.56f, -0.58f);
            return true;
        }
        break;
    }
    return false;
}

int MissionProps::MarkerOf(Device device)
{
    const int marker = static_cast<int>(device) - static_cast<int>(Device::Marker);
    return marker >= 0 && marker < MissionSpec::kMaxMarkers ? marker : -1;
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
        // A cover standing open has been seen to, and what is not out yet cannot be
        const std::optional<Slab> slab = SlabOf(scene, entity);
        const MeshRenderer* renderer = scene.GetMeshRenderer(entity);
        if ((slab.has_value() && slab->cover->t > 0.5f) || renderer == nullptr || !renderer->visible)
        {
            continue;
        }
        // A beacon's part being fitted, or else its box
        if (device == Device::Beacon && (m_beacon.seen >= 0 || entity == m_beacon.mast || entity == m_beacon.dish || entity == m_beacon.cell))
        {
            continue;
        }
        points.push_back(at);
    }
    return points;
}

std::optional<MissionProps::Slab> MissionProps::SlabOf(const Scene& scene, Entity entity) const
{
    Slab slab;
    for (const Moving* each : {&m_board.door, &m_transmitter.lid, &m_fuseBox.cover, &m_cabinet.door, &m_rack.cover, &m_donor.hatch, &m_plant.cap})
    {
        slab.cover = each->entity.IsValid() && each->entity == entity ? each : slab.cover;
    }
    const MeshRenderer* renderer = slab.cover != nullptr ? scene.GetMeshRenderer(entity) : nullptr;
    const Mesh* mesh = renderer != nullptr ? m_meshes->Get(renderer->mesh) : nullptr;
    if (mesh == nullptr || !mesh->bounds.IsValid())
    {
        return std::nullopt;
    }
    slab.box = mesh->bounds;
    // It turns about its own nought
    const glm::vec3 axis = glm::abs(slab.cover->axis);
    const int along = axis.x > axis.y ? (axis.x > axis.z ? 0 : 2) : axis.y > axis.z ? 1 : 2;
    const auto far = [&](int k) { return std::max(std::abs(slab.box.min[k]), std::abs(slab.box.max[k])); };
    const int a = (along + 1) % 3;
    const int b = (along + 2) % 3;
    slab.across = far(a) > far(b) ? a : b;
    slab.thick = slab.across == a ? b : a;
    slab.box = slab.thick == 1 ? BoxOf(scene, entity) : slab.box;
    return slab;
}

std::optional<MissionProps::Edge> MissionProps::EdgeOf(const Scene& scene, Entity entity) const
{
    const std::optional<Slab> slab = SlabOf(scene, entity);
    const Transform* transform = slab.has_value() ? scene.GetTransform(entity) : nullptr;
    if (transform == nullptr)
    {
        return std::nullopt;
    }
    const int across = slab->across;
    const bool low = std::abs(slab->box.min[across]) > std::abs(slab->box.max[across]);
    glm::vec3 edge = (slab->box.min + slab->box.max) * 0.5f;
    edge[across] = low ? slab->box.min[across] : slab->box.max[across];
    glm::vec3 away(0.0f);
    away[across] = low ? -1.0f : 1.0f;
    // Below the handle of one that stands
    const int along = 3 - across - slab->thick;
    glm::vec3 upright(0.0f);
    upright[along] = 1.0f;
    if (const float up = (transform->rotation * upright).y; std::abs(up) > 0.7f)
    {
        edge[along] -= (up > 0.0f ? 1.0f : -1.0f) * std::min(0.2f, (slab->box.max[along] - slab->box.min[along]) * 0.3f);
    }
    Edge found;
    if (slab->thick == 1)
    {
        // On top of it by its front, and round to that edge as it stands up
        const float up = std::clamp(slab->cover->t, 0.0f, 1.0f);
        edge[1] = glm::mix(slab->box.max.y, (slab->box.min.y + slab->box.max.y) * 0.5f, up);
        edge -= away * (0.04f * (1.0f - up));
        found.top = transform->rotation * glm::normalize(glm::mix(glm::vec3(0.0f, 1.0f, 0.0f), away, up));
    }
    if (slab->thick == 2)
    {
        // Out at its edge for one that drops, in from it a hand's width for one that swings
        glm::vec3 on = edge + away * (std::abs(slab->cover->axis.x) > 0.7f ? 0.025f : -0.06f);
        on.z = slab->box.min.z;
        found.faceAt = transform->position + transform->rotation * on;
        found.face = transform->rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    }
    found.at = transform->position + transform->rotation * edge;
    found.away = transform->rotation * away;
    found.open = std::max(slab->cover->t, 0.0f);
    found.moving = slab->cover->t > 0.0f && slab->cover->t < 1.0f;
    return found;
}

std::optional<MissionProps::Bar> MissionProps::BarOf(const Scene& scene, Entity entity, const glm::vec3& focus, const glm::vec3& from) const
{
    const Transform* transform = scene.GetTransform(entity);
    const AABB box = BoxOf(scene, entity);
    if (transform == nullptr || !box.IsValid())
    {
        return std::nullopt;
    }
    if (entity == m_board.main.entity)
    {
        Bar handle;
        handle.at = {0.0f, 0.0735f, 0.0f};
        handle.axis = {1.0f, 0.0f, 0.0f};
        handle.thick = 0.028f;
        handle.swung = true;
        return handle;
    }
    const glm::vec3 size = box.max - box.min;
    std::array<int, 3> by{0, 1, 2};
    std::sort(by.begin(), by.end(), [&](int a, int b) { return size[a] > size[b]; });
    const float longest = size[by[0]];
    const float middle = size[by[1]];
    const float least = size[by[2]];
    Bar bar;
    if (longest > 0.09f && middle > longest * 0.8f && least < middle * 0.7f)
    {
        // A wheel, by the rim on the hand's side of it
        glm::vec3 toward = glm::inverse(transform->rotation) * from;
        toward[by[2]] = 0.0f;
        if (glm::length(toward) < 1e-3f)
        {
            return std::nullopt;
        }
        toward = glm::normalize(toward);
        glm::vec3 normal(0.0f);
        normal[by[2]] = 1.0f;
        bar.thick = 0.016f;
        bar.at = (box.min + box.max) * 0.5f + toward * (longest * 0.5f - bar.thick * 0.5f);
        // The rim is at the front of it
        const float eyeward = -(glm::inverse(transform->rotation) * from)[by[2]];
        bar.at[by[2]] = (box.min + box.max)[by[2]] * 0.5f + (eyeward < 0.0f ? 0.004f : -0.004f);
        bar.axis = glm::normalize(glm::cross(normal, toward));
        bar.rim = true;
        return bar;
    }
    if (longest > 0.14f && longest > middle * 2.2f)
    {
        bar.axis = glm::vec3(0.0f);
        bar.axis[by[0]] = 1.0f;
        bar.at = focus;
        bar.thick = std::clamp(least, 0.016f, 0.036f);
        return bar;
    }
    return std::nullopt;
}

SolidShape MissionProps::ShapeOf(const Bar& bar)
{
    SolidShape shape;
    const glm::vec3 other = std::abs(bar.axis.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 x = glm::normalize(glm::cross(other, bar.axis));
    const glm::mat4 placed(glm::vec4(x, 0.0f), glm::vec4(glm::cross(bar.axis, x), 0.0f), glm::vec4(bar.axis, 0.0f), glm::vec4(bar.at, 1.0f));
    shape.Add(Primitives::Box({bar.thick, bar.thick, 0.2f}), placed);
    shape.Close();
    return shape;
}

SolidShape MissionProps::HoldOf(const Scene& scene, Entity entity, const glm::vec3& at, const glm::vec3& eye, bool shut) const
{
    SolidShape shape;
    const Transform* transform = scene.GetTransform(entity);
    if (transform == nullptr)
    {
        return shape;
    }
    const glm::mat4 into = glm::inverse(transform->Matrix());
    const glm::vec3 middle(into * glm::vec4(at, 1.0f));
    constexpr float kRound = 0.13f;
    const auto add = [&](const AABB& box, const glm::mat4& placed)
    {
        const glm::vec3 size = glm::max(box.max - box.min, glm::vec3(0.002f));
        shape.Add(Primitives::Box(size), placed * glm::translate(glm::mat4(1.0f), (box.min + box.max) * 0.5f), middle - glm::vec3(kRound), middle + glm::vec3(kRound));
    };
    const auto part = [&](Entity of)
    {
        const Transform* placed = scene.GetTransform(of);
        const MeshRenderer* renderer = scene.GetMeshRenderer(of);
        const Mesh* mesh = renderer != nullptr ? m_meshes->Get(renderer->mesh) : nullptr;
        if (placed != nullptr && mesh != nullptr && mesh->bounds.IsValid())
        {
            add(mesh->bounds, into * placed->Matrix());
        }
    };
    part(entity);
    for (const Rider& rider : m_riders)
    {
        if (rider.leader == entity)
        {
            part(rider.entity);
        }
    }
    if (const std::optional<Slab> slab = shut ? SlabOf(scene, entity) : std::nullopt)
    {
        constexpr float kBack = 0.12f;
        AABB box = slab->box;
        const bool front = glm::vec3(into * glm::vec4(eye, 1.0f))[slab->thick] > (box.min[slab->thick] + box.max[slab->thick]) * 0.5f;
        (front ? box.min : box.max)[slab->thick] += front ? -kBack : kBack;
        add(box, glm::mat4(1.0f));
    }
    shape.Close();
    return shape;
}

WorkGrip MissionProps::GripOf(Entity entity) const
{
    const auto among = [&](std::initializer_list<Entity> these) { return std::find(these.begin(), these.end(), entity) != these.end(); };
    // Levers, wheels, doors and covers
    if (among({m_board.door.entity, m_board.mainBase, m_transmitter.lid.entity, m_cabinet.door.entity, m_rack.cover.entity, m_rack.sled, m_donor.hatch.entity, m_plant.mouth, m_plant.cap.entity,
               m_plant.lever.entity, m_drill.feedLever}))
    {
        return WorkGrip::Fist;
    }
    switch (DeviceOf(entity))
    {
    case Device::Valves:
    case Device::ColdCase: return WorkGrip::Fist;
    // Buttons
    case Device::Console:
    case Device::Keypad: return WorkGrip::Point;
    // Switches, knobs, fuses, screws and plugs
    default: break;
    }
    // A marker's legs
    const int marker = MarkerOf(DeviceOf(entity));
    return entity == m_beacon.mast || (marker >= 0 && entity != m_survey[static_cast<size_t>(marker)].switchBase) ? WorkGrip::Fist : WorkGrip::Pinch;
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
    if (m_beacon.built && (entity == m_beacon.bearingKnob || entity == m_beacon.tiltKnob || entity == m_beacon.switchBase || entity == m_beacon.mast ||
                           entity == m_beacon.dish || entity == m_beacon.cell))
    {
        return Device::Beacon;
    }
    if (m_coldCase.body.IsValid() && std::find(m_coldCase.cores.begin(), m_coldCase.cores.end(), entity) != m_coldCase.cores.end())
    {
        return Device::ColdCase;
    }
    for (size_t m = 0; m < m_survey.size(); ++m)
    {
        const SurveyMarker& one = m_survey[m];
        if (entity == one.switchBase || std::find(one.sleeves.begin(), one.sleeves.end(), entity) != one.sleeves.end() ||
            std::find(one.clamps.begin(), one.clamps.end(), entity) != one.clamps.end())
        {
            return static_cast<Device>(static_cast<size_t>(Device::Marker) + m);
        }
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
    case Device::Beacon: return m_beacon.built && state.stage == MissionState::Stage::Find && (MissionRules::NextBeaconPart(state) >= 2 || m_carriesPart || m_beacon.seen >= 0);
    case Device::Drill: return m_drill.built && state.stage == MissionState::Stage::Find && state.drillAt != 0;
    case Device::Filler: return m_plant.built && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading) && (state.plant & MissionState::kFueled) == 0u;
    case Device::Pump: return m_plant.built && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading) && state.primed < MissionSpec::kPrimeStrokes;
    case Device::Valves: return m_plant.built && (state.stage == MissionState::Stage::Find || state.stage == MissionState::Stage::Downloading);
    case Device::Donor: return m_donor.built && state.stage == MissionState::Stage::Find && (state.rack & MissionState::kDonorTaken) == 0u;
    case Device::ColdCase: return m_coldCase.body.IsValid() && state.stage == MissionState::Stage::Find && m_carriesCore;
    default:
        if (const int marker = MarkerOf(device); marker >= 0 && marker < static_cast<int>(m_survey.size()))
        {
            // Not once it is reading, nor once it is ready to be packed up
            const MissionState::Marker& one = state.survey[static_cast<size_t>(marker)];
            const bool taken = ((state.readings >> marker) & 1u) != 0u;
            return state.stage != MissionState::Stage::None && state.stage != MissionState::Stage::Over && (one.setup & MissionState::kPlanted) != 0u &&
                   (one.setup & MissionState::kFallen) == 0u && (taken ? !MissionRules::MarkerPackable(state, marker) : !MissionRules::MarkerWorking(one));
        }
        break;
    }
    return false;
}

bool MissionProps::Openable(Device device, const MissionState& state) const
{
    if (state.stage == MissionState::Stage::None)
    {
        return false;
    }
    switch (device)
    {
    case Device::Board: return m_board.box.IsValid();
    case Device::Transmitter: return m_transmitter.body.IsValid();
    case Device::Cabinet: return m_cabinet.built;
    default: return false;
    }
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

void MissionProps::Reach(InteractionSystem& interactions, bool aboard, float reach)
{
    if (m_console.IsValid())
    {
        if (Interactable* interactable = interactions.Find(m_console))
        {
            interactable->enabled = m_consoleLive && aboard;
            interactable->range = reach;
        }
    }
}

// A survey's markers

namespace
{
// A marker, in its own frame (its foot on the ground, up +y, whoever works it standing at its -z)
constexpr float kStakeLow = -0.25f;
constexpr float kStakeHigh = 1.05f;
constexpr float kCollarHeight = 0.8f;
constexpr float kSleeveLength = 0.45f;
constexpr float kSlideLength = 0.75f;
constexpr float kFoldedReach = 0.76f;  // A leg folded
constexpr float kOutReach = 1.0f;      // Kicked out, slid out to its shortest
constexpr float kReachStep = 0.05f;
constexpr float kDipStep = 0.05f;      // The ground down under a foot, a step
constexpr glm::vec3 kHeadSize{0.2f, 0.12f, 0.14f};
constexpr float kHeadHeight = 1.11f;
constexpr float kVialRadius = 0.04f;

const Material kFlagCloth = Material::Diffuse({0.95f, 0.35f, 0.05f}, 0.85f);

glm::vec3 LegDirection(int leg)
{
    const glm::vec2 way = MissionRules::LegWay(leg);
    return {way.x, 0.0f, way.y};
}

} // namespace

void MissionProps::BuildMarkers(Scene& scene, MeshLibrary& meshes, InteractionSystem& interactions, const MissionPlan& plan)
{
    const MeshHandle bubbleMesh = meshes.Upload(Primitives::Sphere(0.009f, 12, 8), "survey_bubble");
    Material glass = kGlassMaterial;
    Material ring = Material::Diffuse({0.1f, 0.1f, 0.1f}, 0.4f);
    Material bubble = Material::Diffuse({0.85f, 0.95f, 0.75f}, 0.2f);
    bubble.emissive = {0.25f, 0.3f, 0.2f};
    Material vial = Material::Diffuse({0.55f, 0.75f, 0.35f}, 0.15f); // The green of a level's spirit
    vial.emissive = {0.06f, 0.09f, 0.03f};
    for (size_t m = 0; m < std::min<size_t>(plan.markers.size(), MissionSpec::kMaxMarkers); ++m)
    {
        SurveyMarker one;
        one.foot = plan.markers[m];
        const uint32_t h = (plan.seed * 2654435761u) ^ (static_cast<uint32_t>(m + 1) * 0x9E3779B9u);
        one.turn = ThingTurn(static_cast<float>((h >> 8) & 0xFFFFu) / 65535.0f * glm::two_pi<float>());
        one.pin = Model(scene, "survey_pin", one.foot, one.turn, {0.0f, 0.26f, 0.0f});
        one.flag = Model(scene, "survey_flag", kFlagCloth, one.foot, one.turn, {0.1f, 0.5f, 0.0f});
        Control(scene, interactions, one.pin, InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerStake,
                {0.0f, 0.1f, 0.0f}, 2.4f);
        // The marker, out of sight until it is planted
        one.stake = Model(scene, "survey_stake", one.foot, one.turn, glm::vec3(0.0f));
        one.collar = Model(scene, "survey_collar", one.foot, one.turn, glm::vec3(0.0f));
        one.head = Model(scene, "survey_head", one.foot, one.turn, glm::vec3(0.0f));
        one.lamp = Model(scene, "survey_lamp", glass, one.foot, one.turn, glm::vec3(0.0f), false);
        one.switchBase = Model(scene, "survey_switch", one.foot, one.turn, glm::vec3(0.0f), false);
        one.lever = Model(scene, "survey_lever", one.foot, one.turn, glm::vec3(0.0f), false);
        one.vial = Model(scene, "survey_vial", vial, one.foot, one.turn, glm::vec3(0.0f), false);
        one.ring = Model(scene, "survey_ring", ring, one.foot, one.turn, glm::vec3(0.0f), false);
        one.bubble = Part(scene, "survey_bubble", bubbleMesh, bubble, one.foot, one.turn, glm::vec3(0.0f), false);
        for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
        {
            const size_t l = static_cast<size_t>(leg);
            one.sleeves[l] = Model(scene, "survey_sleeve", one.foot, one.turn, glm::vec3(0.0f));
            one.clamps[l] = Model(scene, "survey_clamp", one.foot, one.turn, glm::vec3(0.0f));
            one.slides[l] = Model(scene, "survey_slide", one.foot, one.turn, glm::vec3(0.0f));
            Control(scene, interactions, one.sleeves[l], InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerLeg + leg,
                    {0.0f, 0.05f, 0.0f}, 2.2f, true);
            // By its upper part: looked down along, the rest of it is over its clamp
            if (Interactable* sleeve = interactions.Find(one.sleeves[l]); sleeve != nullptr)
            {
                sleeve->boxMin.y = glm::mix(sleeve->boxMin.y, sleeve->boxMax.y, 0.45f);
            }
            Control(scene, interactions, one.clamps[l], InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerClamp + leg,
                    glm::vec3(0.0f), 2.2f, true);
        }
        Control(scene, interactions, one.stake, InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerStake,
                {0.0f, -0.15f, 0.0f}, 2.2f, false);
        Control(scene, interactions, one.switchBase, InteractionKind::Terminal, static_cast<int>(m) * MissionRules::kMarkerControls + MissionRules::kMarkerSwitch,
                glm::vec3(0.0f), 2.2f, true);
        Control(scene, interactions, one.head, InteractionKind::Device, static_cast<int>(Device::Marker) + static_cast<int>(m), glm::vec3(0.0f), 2.4f);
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

void MissionProps::BuildCrate(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const VehicleProp& shuttle, const MissionPlan& plan)
{
    // What the work is brought in
    using Kind = MissionPlan::Kind;
    if (!shuttle.Built())
    {
        return;
    }
    const CinePose& home = shuttle.Home();
    const size_t first = m_parts.size();
    constexpr float kDeck = 0.7f;
    constexpr float kWall = 0.025f;
    constexpr float kFoam = 0.012f;
    const glm::vec3 size{0.64f, 0.3f, 1.38f};
    const glm::vec3 middle{1.62f, kDeck + size.y * 0.5f, 0.56f};
    const float bed = -size.y * 0.5f + kWall + kFoam;
    const glm::quat flat{1.0f, 0.0f, 0.0f, 0.0f};
    const auto put = [&](const glm::vec3& at, const glm::quat& turn) { m_crateSlots.push_back({home.Apply(middle + at), home.rotation * turn}); };
    if (plan.kind == Kind::Survey)
    {
        // Three across, a second row on the battens over the first
        const size_t markers = std::min<size_t>(plan.markers.size(), MissionSpec::kMaxMarkers);
        for (size_t m = 0; m < markers; ++m)
        {
            put({(static_cast<float>(m % 3) - 1.0f) * 0.19f, bed + 0.064f + static_cast<float>(m / 3) * 0.15f, 0.0f}, flat);
        }
        Model(scene, markers > 3 ? "survey_battens_both" : "survey_battens", home.Apply(middle), home.rotation, glm::vec3(0.0f));
    }
    else if (plan.kind == Kind::Beacon && !plan.markers.empty())
    {
        // The mast along one side, the dish stood on its edge along the other
        put({-0.2f, bed + 0.07f, 0.0f}, flat);
        put({0.185f, bed + 0.297f, 0.31f}, glm::angleAxis(glm::radians(82.0f), glm::vec3(0.0f, 0.0f, 1.0f)));
        put({0.12f, bed + 0.17f, -0.42f}, flat);
    }
    else if (plan.kind == Kind::Samples)
    {
        put({0.0f, bed + 0.18f, 0.0f}, flat);
    }
    else if (plan.kind == Kind::Signal)
    {
        put({0.0f, bed + 0.026f, 0.1f}, glm::angleAxis(glm::radians(25.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    }
    else if (plan.data == MissionPlan::Data::Archive)
    {
        put({0.0f, bed + 0.15f, 0.0f}, flat);
    }
    if (m_crateSlots.empty())
    {
        return;
    }
    Model(scene, "survey_crate", home.Apply(middle), home.rotation, glm::vec3(0.0f));
    for (size_t i = first; i < m_parts.size(); ++i)
    {
        if (const Transform* at = scene.GetTransform(m_parts[i]))
        {
            const glm::quat back = glm::inverse(home.rotation);
            m_crateParts.emplace_back(m_parts[i], CinePose{back * (at->position - home.position), back * at->rotation});
        }
    }
    const auto solid = [&](const glm::vec3& across, const glm::vec3& at) { Collider(physics, across, home.Apply(middle + at), home.rotation); };
    solid({size.x, kWall, size.z}, {0.0f, -size.y * 0.5f + kWall * 0.5f, 0.0f});
    for (const float side : {-1.0f, 1.0f})
    {
        solid({kWall, size.y, size.z}, {side * (size.x - kWall) * 0.5f, 0.0f, 0.0f});
        solid({size.x, size.y, kWall}, {0.0f, 0.0f, side * (size.z - kWall) * 0.5f});
    }
}

void MissionProps::CarryCrate(Scene& scene, const CinePose& shuttle, bool hidden) const
{
    for (const auto& [entity, local] : m_crateParts)
    {
        if (Transform* transform = scene.GetTransform(entity))
        {
            transform->position = shuttle.Apply(local.position);
            transform->rotation = shuttle.rotation * local.rotation;
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->visible = !hidden;
        }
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

        // The point's flag
        SetVisible(scene, one.pin, !planted && !packed);
        SetVisible(scene, one.flag, !planted && !packed);
        Offer(interactions, one.pin, live && !planted && !packed, "Plant marker", "at survey point");

        // The marker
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
            // Pushed in from where it was held, a quarter of a metre, as it is shown
            one.plant = planted ? 0.0f : -1.0f;
        }
        if (!planted)
        {
            for (const Entity part : {one.stake, one.head, one.switchBase, one.sleeves[0], one.sleeves[1], one.sleeves[2], one.clamps[0], one.clamps[1], one.clamps[2]})
            {
                interactions.SetEnabled(part, false);
            }
            continue;
        }
        // What is shown, a little at a time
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

        // Its frame: its foot, sunk as it is pushed in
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
        one.stands = foot;
        one.frame = frame;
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
        // The bubble
        glm::vec2 bubble = -one.lean * 0.012f;
        if (glm::length(bubble) > kVialRadius - 0.012f)
        {
            bubble = glm::normalize(bubble) * (kVialRadius - 0.012f);
        }
        PlaceOn(scene, one.bubble, foot, frame, {bubble.x, top + 0.013f, bubble.y}, none);
        // Each leg from the collar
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
            // Its legs not while it is reading
            const bool legOut = (marker.setup & (MissionState::kLegOut << leg)) != 0u;
            const bool adjustable = live && !fallen && (!working || taken);
            Offer(interactions, one.sleeves[l], adjustable, legOut ? "Fold" : "Kick out", "leg");
            Offer(interactions, one.clamps[l], adjustable && !taken && legOut, "Lengthen", "leg");
        }
        Offer(interactions, one.stake, live && (fallen || MissionRules::MarkerPackable(state, index)), fallen ? "Stand up" : "Pack up", "marker");
        Offer(interactions, one.switchBase, live && !fallen, on ? "Switch off" : "Switch on", "marker");
        Offer(interactions, one.head, Workable(static_cast<Device>(static_cast<int>(Device::Marker) + index), state), "Set up", "marker");

        // Its lamp: dark while off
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

// A server rack's drive bay

namespace
{
// The bay, in its own frame
constexpr glm::vec3 kSledSize{0.2f, 0.09f, 0.13f};
constexpr glm::vec3 kSledAt{-0.1f, -0.02f, 0.0f};
constexpr glm::vec3 kPortAt{0.12f, -0.035f, -0.075f};
constexpr glm::vec3 kUnitSize{0.45f, 0.3f, 0.32f};
constexpr glm::vec3 kUnitLocal{0.0f, -MissionSpec::kBayHeight + 0.15f, -0.45f}; // Its middle, on the floor in front of the rack
const Material kBoardGood = Material::Diffuse({0.1f, 0.34f, 0.14f}, 0.4f);
const Material kBoardBurnt = Material::Diffuse({0.09f, 0.06f, 0.04f}, 0.8f);

} // namespace

glm::vec3 MissionProps::UnitAt() const
{
    return m_rack.at + m_rack.turn * kUnitLocal;
}

void MissionProps::BuildRack(Scene& scene, MeshLibrary& meshes, InteractionSystem& interactions, const MissionPlan& plan)
{
    const glm::vec3 b = MissionSpec::kBaySize;
    m_rack.built = true;
    m_rack.damaged = plan.data == MissionPlan::Data::Damaged;
    m_rack.archive = plan.data == MissionPlan::Data::Archive;
    m_rack.at = plan.terminal;
    m_rack.turn = plan.lean * ThingTurn(plan.terminalYaw);
    const glm::vec3& at = m_rack.at;
    const glm::quat& turn = m_rack.turn;
    m_rack.housing = Model(scene, "rack_bay", at, turn, glm::vec3(0.0f));
    Control(scene, interactions, m_rack.housing, InteractionKind::Device, static_cast<int>(Device::Rack), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
    m_rack.cover = Mover(scene, "rack_bay_cover", at, turn, {0.0f, -b.y * 0.5f + 0.005f, -b.z * 0.5f - 0.006f},
                         {1.0f, 0.0f, 0.0f}, 0.0f, -1.45f, 4.0f);
    Control(scene, interactions, m_rack.cover.entity, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackCover, {0.0f, b.y * 0.8f, 0.0f}, 1.9f,
            true);
    // The drive on its sled, its handle out at the front
    m_rack.sled = Model(scene, "rack_sled", at, turn, kSledAt);
    Control(scene, interactions, m_rack.sled, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackSled, {0.0f, 0.0f, -kSledSize.z * 0.5f}, 1.9f, true);
    m_rack.board = Model(scene, "rack_board", m_rack.damaged ? kBoardBurnt : kBoardGood, at,
                        turn, kSledAt + glm::vec3(0.0f, kSledSize.y * 0.5f + 0.004f, 0.0f), false);
    Control(scene, interactions, m_rack.board, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackSlot, glm::vec3(0.0f), 1.9f, true);
    m_rack.led = Model(scene, "rack_led", kGlassMaterial, at, turn,
                      {0.18f, 0.05f, -b.z * 0.5f + 0.01f}, false);
    // The port, its surround yellow
    m_rack.port = Model(scene, "rack_port", kYellowMaterial, at, turn, kPortAt, false);
    Control(scene, interactions, m_rack.port, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackPort, glm::vec3(0.0f), 1.9f, true);
    if (m_rack.archive)
    {
        // The copy unit, out of sight until it is connected
        m_rack.unit = Model(scene, "rack_unit", at, turn,
                           kUnitLocal);
        Control(scene, interactions, m_rack.unit, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kRackUnit, {0.0f, kUnitSize.y * 0.5f, 0.0f}, 2.2f,
                true);
        m_rack.unitLed = Model(scene, "rack_unit_led", kGlassMaterial, at, turn,
                              kUnitLocal + glm::vec3(0.15f, kUnitSize.y * 0.5f + 0.006f, -0.1f), false);
        const glm::vec3 from = kPortAt + glm::vec3(0.0f, 0.0f, -0.01f);
        const glm::vec3 to = kUnitLocal + glm::vec3(0.1f, kUnitSize.y * 0.5f, 0.05f);
        const glm::vec3 along = to - from;
        m_rack.cable = scene.CreateMeshEntity("rack_cable", Transform{}, meshes.Upload(Primitives::Cylinder(0.006f, glm::length(along), 8), "rack_cable"),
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
    // A damaged drive's spare
    if (m_rack.damaged)
    {
        m_donor.built = true;
        m_donor.at = plan.donor;
        m_donor.turn = ThingTurn(plan.donorYaw);
        m_donor.housing = Model(scene, "rack_bay", m_donor.at, m_donor.turn, glm::vec3(0.0f));
        Control(scene, interactions, m_donor.housing, InteractionKind::Device, static_cast<int>(Device::Donor), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
        m_donor.hatch = Mover(scene, "rack_bay_cover", m_donor.at, m_donor.turn, {0.0f, -b.y * 0.5f + 0.005f, -b.z * 0.5f - 0.006f},
                              {1.0f, 0.0f, 0.0f}, 0.0f, -1.45f, 4.0f);
        Control(scene, interactions, m_donor.hatch.entity, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kDonorHatch, {0.0f, b.y * 0.8f, 0.0f}, 1.9f,
                true);
        m_donor.board = Model(scene, "rack_board", kBoardGood, m_donor.at, m_donor.turn,
                             {0.0f, -0.03f, -0.01f}, false);
        Control(scene, interactions, m_donor.board, InteractionKind::Terminal, MissionRules::kRackPayload + MissionRules::kDonorBoard, glm::vec3(0.0f), 1.9f, true);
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
    // The sled: in, drawn out to its board, gone once pulled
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
    // Its lamp: green, the drive good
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
        // The unit's lamp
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

// A plant's chain

namespace
{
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
    if (m_plant.scrubber)
    {
        const glm::vec3 b = MissionSpec::kFillerSize;
        m_plant.fillerAt = plan.filler;
        m_plant.fillerTurn = ThingTurn(plan.fillerYaw);
        const glm::vec3& at = m_plant.fillerAt;
        const glm::quat& turn = m_plant.fillerTurn;
        const float front = -b.z * 0.5f;
        // Its box, open at the front
        m_plant.tank = Model(scene, "plant_scrubber", at, turn, glm::vec3(0.0f));
        Collider(physics, b, at, turn);
        Control(scene, interactions, m_plant.tank, InteractionKind::Device, static_cast<int>(Device::Filler), {0.0f, 0.0f, front}, 2.2f);
        // The slot: a collar at the cabinet's middle the cartridge stands in
        const glm::vec3 slot{0.06f, -0.02f, 0.0f};
        m_plant.mouth = Model(scene, "plant_scrubber_slot", at, turn,
                             slot + glm::vec3(0.0f, -0.13f, 0.0f));
        Control(scene, interactions, m_plant.mouth, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerPour, {0.0f, 0.13f, -0.06f}, 1.9f, true);
        m_plant.spent = Model(scene, "plant_scrubber_spent", Material::Diffuse({0.36f, 0.24f, 0.14f}, 0.7f), at, turn, slot, false);
        m_plant.fresh = Model(scene, "plant_scrubber_fresh", Material::Diffuse({0.72f, 0.8f, 0.86f}, 0.45f), at, turn, slot, false);
        // Its door, hung on the viewer's left and swung out toward them
        m_plant.cap = Mover(scene, "plant_scrubber_door", at, turn, {b.x * 0.5f, 0.0f, front - 0.007f}, {0.0f, 1.0f, 0.0f}, 0.0f, -1.95f, 2.0f);
        Control(scene, interactions, m_plant.cap.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerCap, {-b.x * 0.75f, 0.0f, -0.02f}, 2.2f, true);
        m_plant.fuelLamp = Model(scene, "plant_fuel_lamp", kGlassMaterial, at, turn,
                                {b.x * 0.5f + 0.04f, b.y * 0.3f, front + 0.02f}, false);
    }
    // The filler
    else
    {
        const glm::vec3 b = MissionSpec::kFillerSize;
        m_plant.fillerAt = plan.filler;
        m_plant.fillerTurn = ThingTurn(plan.fillerYaw);
        const glm::vec3& at = m_plant.fillerAt;
        const glm::quat& turn = m_plant.fillerTurn;
        m_plant.tank = Model(scene, "plant_tank", at, turn, glm::vec3(0.0f));
        Collider(physics, b, at, turn);
        Control(scene, interactions, m_plant.tank, InteractionKind::Device, static_cast<int>(Device::Filler), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
        const glm::vec3 neck{0.12f, b.y * 0.5f, -0.02f};
        m_plant.mouth = Model(scene, "plant_filler_neck", at, turn,
                             neck + glm::vec3(0.0f, 0.03f, 0.0f));
        Control(scene, interactions, m_plant.mouth, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerPour, {0.0f, 0.04f, 0.0f}, 1.9f, true);
        m_plant.cap = Mover(scene, "plant_filler_cap", at, turn, neck + glm::vec3(0.0f, 0.06f, 0.06f), {1.0f, 0.0f, 0.0f}, 0.0f, 1.9f, 4.0f);
        Control(scene, interactions, m_plant.cap.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kFillerCap, {0.0f, 0.03f, -0.06f}, 1.9f, true);
        m_plant.fuelLamp = Model(scene, "plant_fuel_lamp", kGlassMaterial, at, turn,
                                {-0.15f, 0.06f, -b.z * 0.5f - 0.005f}, false);
    }
    // The pump: its body on the wall, its gauge on its face
    {
        const glm::vec3 b = MissionSpec::kPumpSize;
        m_plant.pumpAt = plan.pump;
        m_plant.pumpTurn = ThingTurn(plan.pumpYaw);
        const glm::vec3& at = m_plant.pumpAt;
        const glm::quat& turn = m_plant.pumpTurn;
        m_plant.pumpBody = Model(scene, "plant_pump", at, turn, glm::vec3(0.0f));
        Collider(physics, b, at, turn);
        Control(scene, interactions, m_plant.pumpBody, InteractionKind::Device, static_cast<int>(Device::Pump), {0.0f, 0.0f, -b.z * 0.5f}, 2.2f);
        Model(scene, "plant_gauge", at, turn,
             {0.0f, -0.08f, -b.z * 0.5f - 0.006f}, false);
        m_plant.needle = Mover(scene, "plant_needle", at, turn,
                               {0.0f, -0.1f, -b.z * 0.5f - 0.013f}, {0.0f, 0.0f, 1.0f}, 1.2f, -1.2f, 2.0f);
        m_plant.lever = Mover(scene, "plant_lever", at, turn, {0.0f, b.y * 0.5f - 0.03f, -b.z * 0.5f}, {1.0f, 0.0f, 0.0f}, -0.45f, 0.5f, 3.0f);
        Control(scene, interactions, m_plant.lever.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kPumpLever, {0.0f, 0.0f, -0.38f}, 1.9f, true);
    }
    // The valves
    {
        const glm::vec3 b = MissionSpec::kManifoldSize;
        m_plant.valvesAt = plan.valves;
        m_plant.valvesTurn = ThingTurn(plan.valvesYaw);
        const glm::vec3& at = m_plant.valvesAt;
        const glm::quat& turn = m_plant.valvesTurn;
        m_plant.manifold = Model(scene, "plant_manifold", at, turn,
                                glm::vec3(0.0f));
        Control(scene, interactions, m_plant.manifold, InteractionKind::Device, static_cast<int>(Device::Valves), {0.0f, 0.0f, -0.05f}, 2.4f);
        for (int v = 0; v < MissionSpec::kPlantValves; ++v)
        {
            Model(scene, "plant_valve_stem", at, turn, {ValveX(v), -0.05f, -0.06f});
            Moving& wheel = m_plant.wheels[static_cast<size_t>(v)];
            wheel = Mover(scene, "plant_valve_wheel", at, turn, {ValveX(v), -0.05f, -0.105f}, {0.0f, 0.0f, 1.0f}, 0.0f, glm::half_pi<float>(), 3.0f);
            Control(scene, interactions, wheel.entity, InteractionKind::Terminal, MissionRules::kPlantPayload + MissionRules::kValve + v, glm::vec3(0.0f), 1.9f, true);
        }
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
                // Its frame's +x is the viewer's left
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
    // A stroke of the lever for each one worked
    if (state.primed != m_plant.strokesShown)
    {
        m_plant.strokesShown = state.primed;
        m_plant.stroke = 0.0f;
    }
    m_plant.stroke = std::min(m_plant.stroke + dt * 1.6f, 1.0f);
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

// A beacon, and samples' outcrops

namespace
{
constexpr float kMastHigh = 3.2f;
constexpr float kBoxHigh = 1.45f;
constexpr float kPropHigh = 2.4f; // Where the mast's prop hangs from

// On its screen, or printed on the plate over it
void DrawAim(ScreenCanvas& canvas, const char* heading, int bearing, int tilt, bool printed = false)
{
    const Rgb ink = printed ? Rgb{24, 26, 28} : Rgb{120, 235, 150};
    canvas.Clear(printed ? Rgb{206, 204, 194} : Rgb{18, 22, 26});
    char line[32];
    Centred(canvas, canvas.width / 2, 6, heading, printed ? ink : Rgb{200, 210, 200}, 2);
    std::snprintf(line, sizeof(line), "%03d DEG", bearing * 360 / MissionSpec::kAimSteps);
    Centred(canvas, canvas.width / 2, 30, line, ink, 3);
    std::snprintf(line, sizeof(line), "UP %02d DEG", tilt * 10);
    Centred(canvas, canvas.width / 2, 64, line, ink, 3);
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
    m_beacon.frame = turn;
    const size_t first = m_parts.size();
    // Its place: a flag on a pin, until its mast goes up there
    m_beacon.pin = Model(scene, "survey_pin", at, turn, {0.0f, 0.26f, 0.0f});
    m_beacon.flag = Model(scene, "survey_flag", Material::Diffuse({0.95f, 0.35f, 0.05f}, 0.85f), at,
                         turn, {0.1f, 0.5f, 0.0f});
    Control(scene, interactions, m_beacon.pin, InteractionKind::Device, static_cast<int>(Device::Beacon), {0.0f, 0.1f, 0.0f}, 2.6f);
    // The mast, and three guys from near its top down to the ground round it
    m_beacon.mast = Model(scene, "beacon_mast", at, turn, {0.0f, kMastHigh * 0.5f, 0.0f});
    Control(scene, interactions, m_beacon.mast, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconFit, {0.0f, 0.6f - kMastHigh * 0.5f, 0.0f},
            2.6f, true);
    m_beacon.prop = Model(scene, "beacon_prop", at, turn, {0.0f, kPropHigh, 0.0f});
    Control(scene, interactions, m_beacon.prop, InteractionKind::Device, static_cast<int>(Device::Beacon), glm::vec3(0.0f), 2.6f);
    for (int g = 0; g < 3; ++g)
    {
        const float a = static_cast<float>(g) * glm::two_pi<float>() / 3.0f + 0.4f;
        const glm::vec3 top{0.0f, kMastHigh - 0.4f, 0.0f};
        const glm::vec3 foot{std::sin(a) * 1.8f, 0.0f, std::cos(a) * 1.8f};
        const glm::vec3 along = top - foot;
        const Entity guy = Part(scene, "beacon_guy", meshes.Upload(Primitives::Cylinder(0.005f, glm::length(along), 6), "beacon_guy"), kLeverMaterial, at, turn,
                                (top + foot) * 0.5f, false);
        if (Transform* transform = scene.GetTransform(guy))
        {
            transform->rotation = turn * glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(along));
        }
        m_beacon.guys.push_back(guy);
    }
    // The dish, and its feed out in front of it
    m_beacon.dish = Model(scene, "beacon_dish", at, turn, {0.0f, kDishHigh, 0.0f});
    m_beacon.cell = Model(scene, "beacon_cell", at, turn, kCellAt);
    for (const Entity part : {m_beacon.dish, m_beacon.cell})
    {
        Control(scene, interactions, part, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconFit, glm::vec3(0.0f), 2.6f, true);
    }
    // Its control box on the mast, facing whoever stands at it
    m_beacon.box = Model(scene, "beacon_box", at, turn, {0.0f, kBoxHigh, -0.11f});
    Control(scene, interactions, m_beacon.box, InteractionKind::Device, static_cast<int>(Device::Beacon), {0.0f, 0.0f, -0.06f}, 2.4f);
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
        DrawAim(canvas, "AIM", plan.aimBearing, plan.aimTilt, true);
        textures->Update(m_beaconPlate, canvas.image);
    }
    Material plate = Pictured(m_beaconPlate, 0.0f);
    plate.emissiveTextured = false;
    m_beacon.rig.push_back({Part(scene, "beacon_plate", meshes.Upload(FrontQuad(0.26f, 0.13f), "beacon_plate"), plate, at, turn, {0.0f, kBoxHigh + 0.24f, -0.172f}, false)});
    m_beacon.rig.push_back({Model(scene, "beacon_plate_back", at, turn, {0.0f, kBoxHigh + 0.24f, -0.165f})});
    m_beacon.readout = Part(scene, "beacon_readout", meshes.Upload(FrontQuad(0.18f, 0.09f), "beacon_readout"), Pictured(m_beaconReadout, 0.8f), at, turn,
                            {-0.06f, kBoxHigh + 0.07f, -0.1735f}, false);
    const glm::quat facing = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    m_beacon.bearingKnob = Model(scene, "beacon_knob", at, turn * facing, glm::vec3(0.0f));
    m_beacon.tiltKnob = Model(scene, "beacon_knob", at, turn * facing, glm::vec3(0.0f));
    if (Transform* transform = scene.GetTransform(m_beacon.bearingKnob))
    {
        transform->position = at + turn * glm::vec3(0.1f, kBoxHigh + 0.07f, -0.185f);
    }
    if (Transform* transform = scene.GetTransform(m_beacon.tiltKnob))
    {
        transform->position = at + turn * glm::vec3(0.1f, kBoxHigh - 0.06f, -0.185f);
    }
    Control(scene, interactions, m_beacon.bearingKnob, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconBearing, glm::vec3(0.0f), 1.9f, true);
    Control(scene, interactions, m_beacon.tiltKnob, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconTilt, glm::vec3(0.0f), 1.9f, true);
    m_beacon.switchBase = Model(scene, "beacon_switch", at, turn,
                               {-0.1f, kBoxHigh - 0.08f, -0.176f}, false);
    m_beacon.lever = Mover(scene, "beacon_lever", at, turn,
                           {-0.1f, kBoxHigh - 0.08f, -0.182f}, {1.0f, 0.0f, 0.0f}, -0.55f, 0.55f, 9.0f);
    Control(scene, interactions, m_beacon.switchBase, InteractionKind::Terminal, MissionRules::kBeaconPayload + MissionRules::kBeaconSwitch, glm::vec3(0.0f), 1.9f, true);
    m_beacon.lamp = Model(scene, "beacon_lamp", kGlassMaterial, at, turn,
                         {0.0f, kBoxHigh - 0.1f, -0.172f}, false);
    for (const Entity part : {m_beacon.mast, m_beacon.box, m_beacon.bearingKnob, m_beacon.tiltKnob, m_beacon.switchBase, m_beacon.lamp, m_beacon.readout})
    {
        m_beacon.rig.push_back({part});
    }
    for (BeaconRig::OnMast& part : m_beacon.rig)
    {
        const Transform* transform = scene.GetTransform(part.entity);
        part.local = glm::inverse(turn) * (transform->position - at);
        part.spin = glm::inverse(turn) * transform->rotation;
    }
    for (size_t i = first; i < m_parts.size(); ++i)
    {
        SetVisible(scene, m_parts[i], false);
    }
}

void MissionProps::ShowBeacon(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time, float dt)
{
    const bool find = state.stage == MissionState::Stage::Find;
    const int next = MissionRules::NextBeaconPart(state);
    const bool dish = next > 1;
    const bool cell = next > 2;
    const bool on = (state.beacon & MissionState::kBeaconOn) != 0u;
    // The part held to its place up close, and each going home as it is let go of
    m_beacon.fitting = find && m_carriesPart && m_worked == Device::Beacon && next < MissionSpec::kBeaconParts ? next : -1;
    m_beacon.seen = m_beacon.fitting;
    for (int part = 0; part < MissionSpec::kBeaconParts; ++part)
    {
        float& seat = m_beacon.seat[static_cast<size_t>(part)];
        const bool fitted = part < next;
        seat = seat < 0.0f ? (fitted ? kSeated : 0.0f) : fitted ? std::min(seat + dt * 1.8f, kSeated) : 0.0f;
        if (fitted && seat < kSeated)
        {
            m_beacon.seen = part;
        }
    }
    const auto away = [&](int part) { return 1.0f - glm::smoothstep(0.0f, 1.0f, m_beacon.seat[static_cast<size_t>(part)]); };
    const auto shown = [&](int part) { return part < next || part == m_beacon.fitting; };
    // Stood up once its dish is on
    const float up = dish && m_beacon.seat[1] >= kSeated ? 1.0f : 0.0f;
    m_beacon.up = dt <= 0.0f ? up : std::clamp(m_beacon.up + (up > 0.5f ? dt / 1.8f : -dt / 1.8f), 0.0f, 1.0f);
    const float risen = glm::smoothstep(0.0f, 1.0f, m_beacon.up);
    m_beacon.frame = m_beacon.turn * glm::angleAxis(glm::mix(-kMastLean, 0.0f, risen), glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::vec3 foot = m_beacon.at + glm::vec3(0.0f, away(0) * 0.3f, 0.0f);
    SetVisible(scene, m_beacon.pin, next == 0);
    SetVisible(scene, m_beacon.flag, next == 0);
    for (const BeaconRig::OnMast& part : m_beacon.rig)
    {
        PlaceOn(scene, part.entity, foot, m_beacon.frame, part.local, part.spin);
        SetVisible(scene, part.entity, shown(0));
    }
    // Its prop hangs straight down from it, and so along it once it is up
    PlaceOn(scene, m_beacon.prop, foot + m_beacon.frame * glm::vec3(0.0f, kPropHigh, 0.05f), m_beacon.turn, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    SetVisible(scene, m_beacon.prop, shown(0));
    SetVisible(scene, m_beacon.lever.entity, shown(0));
    for (const Entity guy : m_beacon.guys)
    {
        SetVisible(scene, guy, m_beacon.up >= 1.0f);
    }
    PlaceOn(scene, m_beacon.dish, m_beacon.at + m_beacon.frame * glm::vec3(0.0f, kDishHigh + away(1) * 0.28f, 0.0f), m_beacon.frame, glm::vec3(0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    SetVisible(scene, m_beacon.dish, shown(1));
    PlaceOn(scene, m_beacon.cell, m_beacon.at, m_beacon.turn, kCellAt + glm::vec3(0.0f, away(2) * 0.3f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    SetVisible(scene, m_beacon.cell, shown(2));
    // To each part's place with it
    static const char* const kPart[] = {"mast", "dish", "power cell", ""};
    const bool fits = find && m_carriesPart && next < MissionSpec::kBeaconParts;
    Offer(interactions, m_beacon.pin, fits && next == 0, "Fit", kPart[0]);
    Offer(interactions, m_beacon.prop, fits && next == 1, "Fit", kPart[1]);
    interactions.SetEnabled(m_beacon.mast, m_beacon.fitting == 0);
    interactions.SetEnabled(m_beacon.dish, m_beacon.fitting == 1);
    interactions.SetEnabled(m_beacon.cell, m_beacon.fitting == 2);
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
        const glm::quat aimed = glm::angleAxis(-m_beacon.shownBearing, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(m_beacon.shownTilt, glm::vec3(1.0f, 0.0f, 0.0f));
        transform->rotation = glm::slerp(m_beacon.frame, aimed, risen);
    }
    Swing(scene, m_beacon.lever, on, dt);
    PlaceOn(scene, m_beacon.lever.entity, foot, m_beacon.frame, m_beacon.lever.pivot,
            glm::angleAxis(glm::mix(m_beacon.lever.off, m_beacon.lever.on, glm::smoothstep(0.0f, 1.0f, m_beacon.lever.t)), m_beacon.lever.axis));
    // Its readout
    const int now = state.bearing * 16 + state.tilt;
    if (now != m_beacon.drawn && textures != nullptr && m_beaconReadout.IsValid())
    {
        m_beacon.drawn = now;
        ScreenCanvas canvas(192, 96);
        DrawAim(canvas, "NOW", state.bearing, state.tilt);
        textures->Update(m_beaconReadout, canvas.image);
    }
    // Its lamp: dark off
    const bool aimed = state.bearing == m_beacon.aimBearing && state.tilt == m_beacon.aimTilt;
    SetGlow(scene, m_beacon.lamp, !on ? glm::vec3(0.0f) : aimed ? Good() * (0.6f + 0.4f * std::sin(time * 4.0f)) : glm::vec3(0.9f, 0.55f, 0.08f));
    const bool box = find && m_beacon.seen < 0 && m_beacon.up >= 1.0f;
    interactions.SetEnabled(m_beacon.bearingKnob, box && dish);
    interactions.SetEnabled(m_beacon.tiltKnob, box && dish);
    interactions.SetEnabled(m_beacon.switchBase, box && cell);
    Offer(interactions, m_beacon.box, find && dish, fits ? "Fit" : "Use", fits ? kPart[2] : "beacon");
}

void MissionProps::BuildOutcrops(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan,
                                 const VehicleProp& shuttle)
{
    static constexpr const char* kOutcrops[] = {"outcrop_0", "outcrop_1", "outcrop_2"};
    Material vein = Material::Diffuse({0.35f, 0.75f, 0.85f}, 0.25f);
    vein.emissive = {0.05f, 0.25f, 0.32f};
    for (size_t m = 0; m < plan.markers.size() && m < static_cast<size_t>(MissionSpec::kSampleSites); ++m)
    {
        Outcrop out;
        const glm::vec3 at = plan.markers[m];
        const uint32_t h = (plan.seed * 2654435761u) ^ (static_cast<uint32_t>(m + 1) * 0x9E3779B9u);
        const glm::quat turn = ThingTurn(static_cast<float>((h >> 8) & 0xFFFFu) / 65535.0f * glm::two_pi<float>());
        // Rock pushed up out of the ground, its top split off level
        out.rock = Model(scene, kOutcrops[(h >> 4) % std::size(kOutcrops)], vein, at, turn, glm::vec3(0.0f));
        Collider(physics, {1.15f, 0.9f, 1.0f}, at + turn * glm::vec3(0.0f, 0.24f, 0.0f), turn);
        Control(scene, interactions, out.rock, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kSampleSet + static_cast<int>(m), {0.0f, 0.78f, 0.0f}, 2.6f);
        out.pin = Model(scene, "survey_pin", at, turn, {0.8f, 0.26f, -0.6f});
        out.flag = Model(scene, "survey_flag", Material::Diffuse({0.2f, 0.55f, 0.95f}, 0.85f),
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

    // The core drill, made once and shown on whichever outcrop it stands
    m_drill.built = true;
    const glm::vec3 nowhere = m_outcropAt.front();
    const glm::quat level{1.0f, 0.0f, 0.0f, 0.0f};
    Material mark = Material::Diffuse({0.3f, 0.75f, 0.85f}, 0.4f);
    mark.emissive = {0.08f, 0.3f, 0.36f};
    // `own`: what the game colours of it, where there is any
    const auto model = [&](const char* name, const glm::vec3& local, bool onCarriage, const glm::quat& spin = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                           const Material& own = kGlassMaterial)
    {
        const Entity entity = Model(scene, name, own, nowhere, level, local, onCarriage);
        m_drill.parts.push_back({entity, local, spin, onCarriage});
        SetVisible(scene, entity, false);
        return entity;
    };
    constexpr float kTop = 1.5f; // The carriage's middle, its bit not yet in
    model("drill_base", {0.0f, 0.74f, 0.0f}, false);
    for (const float side : {-1.0f, 1.0f})
    {
        // Down and out behind to the ground
        model("drill_leg", {side * 0.3f, 0.36f, 0.32f}, false,
             glm::angleAxis(-0.35f, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(side * 0.25f, glm::vec3(0.0f, 0.0f, 1.0f)));
    }
    model("drill_column", {0.0f, 1.31f, 0.12f}, false);
    model("drill_mark", {0.0f, kTop - 0.36f - 0.12f, 0.12f}, false, level, mark);
    m_drill.handle = model("drill_handle", {0.0f, 1.86f, 0.12f}, false);
    m_drill.carriage = model("drill_carriage", {0.0f, kTop, 0.0f}, true);
    {
        model("drill_motor", {0.0f, kTop + 0.2f, 0.0f}, true);
        model("drill_barrel", {0.0f, kTop - 0.42f, 0.0f}, true);
    }
    m_drill.lamp = model("drill_lamp", {-0.06f, kTop + 0.06f, -0.102f}, true);
    m_drill.switchBase = model("drill_switch", {0.05f, kTop + 0.06f, -0.106f}, true);
    m_drill.switchLever = model("drill_switch_lever", {0.05f, kTop + 0.06f, -0.112f}, true);
    m_drill.latch = model("drill_latch", {0.0f, kTop - 0.16f, -0.055f}, true);
    m_drill.feedLever = model("drill_feed",
                             {0.13f, kTop, 0.0f}, true);
    m_drill.core = model("item_rock_core", {-0.21f, 0.91f, 0.0f}, false);
    Control(scene, interactions, m_drill.carriage, InteractionKind::Device, static_cast<int>(Device::Drill), {0.0f, 0.0f, -0.1f}, 2.4f);
    Control(scene, interactions, m_drill.switchBase, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillMotor, glm::vec3(0.0f), 1.9f, true);
    Control(scene, interactions, m_drill.feedLever, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillFeed, {0.0f, 0.0f, -0.38f}, 1.9f, true);
    Control(scene, interactions, m_drill.latch, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillCore, glm::vec3(0.0f), 1.9f, true);
    Control(scene, interactions, m_drill.core, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillCore, glm::vec3(0.0f), 2.4f);
    Control(scene, interactions, m_drill.handle, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kDrillPack, {0.0f, 0.09f, 0.0f}, 2.4f);

    // The cold case, on the cabin's deck aft of the crate
    if (shuttle.Built())
    {
        const CinePose& home = shuttle.Home();
        const glm::vec3 size{0.4f, 0.26f, 0.5f};
        const glm::vec3 middle{1.62f, 0.7f + size.y * 0.5f, 2.12f};
        m_coldCase.at = home.Apply(middle);
        m_coldCase.turn = home.rotation;
        m_coldCase.body = Model(scene, "cold_case", m_coldCase.at, home.rotation, glm::vec3(0.0f));
        // Hinged at its back
        m_coldCase.lid = Mover(scene, "cold_case_lid", m_coldCase.at, home.rotation, {size.x * 0.5f + 0.004f, size.y * 0.5f - 0.014f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.0f, -1.6f, 2.4f);
        for (int l = 0; l < MissionSpec::kSampleSites; ++l)
        {
            m_coldCase.lamps[static_cast<size_t>(l)] = Model(scene, "cold_case_lamp",
                                                            kGlassMaterial, m_coldCase.at, home.rotation, {-size.x * 0.5f - 0.004f, 0.05f, -0.08f + 0.08f * static_cast<float>(l)}, false);
        }
        Collider(physics, size, m_coldCase.at, home.rotation);
        Control(scene, interactions, m_coldCase.body, InteractionKind::Device, static_cast<int>(Device::ColdCase), {-size.x * 0.5f, 0.0f, 0.0f}, 2.2f);
        for (Entity& core : m_coldCase.cores)
        {
            core = Model(scene, "item_rock_core", m_coldCase.at, home.rotation, glm::vec3(0.0f));
            SetVisible(scene, core, false);
            Control(scene, interactions, core, InteractionKind::Terminal, MissionRules::kSamplePayload + MissionRules::kColdCase, glm::vec3(0.0f), 2.2f, true);
        }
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
        Offer(interactions, out.rock, find && !cored && state.drillAt == 0 && m_carriesDrill, "Set up drill", "");
    }
    // The cold case's lamps
    for (size_t l = 0; l < m_coldCase.lamps.size(); ++l)
    {
        SetGlow(scene, m_coldCase.lamps[l], ((state.cased >> l) & 1u) != 0u ? Good() : glm::vec3(0.0f));
    }
    if (m_coldCase.body.IsValid())
    {
        Offer(interactions, m_coldCase.body, find && m_carriesCore, "Open", "cold case");
        Swing(scene, m_coldCase.lid, m_caseOpen || m_worked == Device::ColdCase, dt);
        // Each lying in its groove, the next one held over its own
        const int next = std::countr_one(static_cast<unsigned>(state.cased));
        for (size_t c = 0; c < m_coldCase.cores.size(); ++c)
        {
            float& seat = m_coldCase.seat[c];
            const bool in = ((state.cased >> c) & 1u) != 0u;
            seat = seat < 0.0f ? (in ? 1.0f : 0.0f) : in ? std::min(seat + dt * 2.4f, 1.0f) : 0.0f;
            const bool held = find && m_carriesCore && m_worked == Device::ColdCase && static_cast<int>(c) == next && m_coldCase.lid.t >= 1.0f;
            PlaceOn(scene, m_coldCase.cores[c], m_coldCase.at, m_coldCase.turn,
                    {(static_cast<float>(MissionSpec::kSampleSites - 1) * 0.5f - static_cast<float>(c)) * kCoreApart, kCoreLies + (1.0f - glm::smoothstep(0.0f, 1.0f, seat)) * 0.17f, 0.0f},
                    glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
            SetVisible(scene, m_coldCase.cores[c], held || (in && m_coldCase.lid.t > 0.0f));
            interactions.SetEnabled(m_coldCase.cores[c], held);
        }
    }
    if (!m_drill.built)
    {
        return;
    }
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
    // Running, it shakes a little
    const float shake = state.motor ? 0.0025f * std::sin(time * 83.0f) : 0.0f;
    const glm::vec3 at = shown ? m_outcropAt[static_cast<size_t>(rigAt)] : glm::vec3(0.0f);
    const glm::quat turn = shown ? m_outcropTurn[static_cast<size_t>(rigAt)] : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const bool coreUp = shown && find && MissionRules::CoreUp(state);
    for (const DrillPart& piece : m_drill.parts)
    {
        const bool visible = shown && (piece.entity != m_drill.core || coreUp);
        SetVisible(scene, piece.entity, visible);
        if (!shown)
        {
            continue;
        }
        glm::quat spin = piece.spin;
        if (piece.entity == m_drill.feedLever)
        {
            // Up a little at rest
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
    // Its lamp: dark, off and cool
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
    const bool taken = working && ((state.cored >> rigAt) & 1u) != 0u;
    Offer(interactions, m_drill.carriage, working && !coreUp && !taken, "Use", "core drill");
    Offer(interactions, m_drill.core, coreUp, "Take", "rock core");
    Offer(interactions, m_drill.handle, working && !state.motor && !coreUp, "Pack up drill", "");
    interactions.SetEnabled(m_drill.switchBase, working && !state.bound && (state.motor || (!coreUp && !taken)));
    interactions.SetEnabled(m_drill.feedLever, working && state.motor && state.depth < MissionSpec::kCoreDepth);
    interactions.SetEnabled(m_drill.latch, coreUp);
}

} // namespace pred
