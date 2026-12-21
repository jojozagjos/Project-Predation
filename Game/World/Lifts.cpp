#include "Game/World/Lifts.h"

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/World/Lettering.h"
#include "Game/World/PropKit.h"

#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace pred
{
namespace
{
constexpr float kHalfShaft = FacilityLayout::kCell * 0.5f - FacilitySpec::kHalfWall; // the shaft inside its walls, half across
constexpr float kCarHalf = FacilitySpec::kLiftCarWidth * 0.5f;
// The car's front
constexpr float kCarFront = kHalfShaft - 0.03f;
constexpr float kCarTop = FacilitySpec::kLiftCarHeight;
constexpr float kWall = 0.05f;
constexpr float kHalfDoor = FacilitySpec::kLiftDoorWidth * 0.5f;
// Each stop's doors
constexpr float kLeaf = kHalfDoor + 0.02f;
constexpr float kLeafThick = 0.05f;
constexpr float kDoorLine = -FacilityLayout::kCell * 0.5f;

// Its brushed steel: no mirror for its lamps
const Material kSteelMaterial = Material::Metal({0.5f, 0.51f, 0.52f}, 0.62f);
const Material kDarkMaterial = Material::Metal({0.2f, 0.205f, 0.21f}, 0.55f);
const Material kPressMaterial = Material::Metal({0.62f, 0.63f, 0.64f}, 0.45f);
const Material kLightMaterial = Material::Emissive({1.0f, 0.97f, 0.9f}, 2.5f);
const Material kMarkMaterial = Material::Diffuse({0.03f, 0.03f, 0.035f}, 0.6f);
const Material kButtonMaterial = Material::Emissive({1.0f, 0.75f, 0.35f}, 1.2f);
const Material kDisplayMaterial = Material::Emissive({1.0f, 0.55f, 0.12f}, 2.0f);
const Material& MaterialFor(FacilityMap::Piece::Kind kind)
{
    switch (kind)
    {
    case FacilityMap::Piece::Kind::Steel: return kSteelMaterial;
    case FacilityMap::Piece::Kind::DarkSteel: return kDarkMaterial;
    default: return FacilityMap::PartMaterial(kind);
    }
}

} // namespace

namespace LiftRules
{
Pressed Press(LiftState& state, int stop, bool powered)
{
    const bool asked = std::find(state.queue.begin(), state.queue.end(), stop) != state.queue.end();
    if (state.phase == LiftState::Phase::Moving)
    {
        if (!powered || stop == state.to || asked)
        {
            return Pressed::Nothing;
        }
        state.queue.push_back(stop);
        return Pressed::Queued;
    }
    if (stop == state.at)
    {
        if (state.phase == LiftState::Phase::Shut || state.phase == LiftState::Phase::Closing)
        {
            state.phase = LiftState::Phase::Opening;
        }
        state.hold = kHoldSeconds;
        return Pressed::Opened;
    }
    if (!powered || asked)
    {
        return Pressed::Nothing;
    }
    state.queue.push_back(stop);
    // Stood open
    if (state.phase == LiftState::Phase::Open)
    {
        state.hold = std::min(state.hold, 1.0f);
    }
    return Pressed::Queued;
}

float TripSeconds(const FacilityMap::Lift& lift, int from, int to)
{
    const float rise = std::abs(lift.stops[static_cast<size_t>(to)] - lift.stops[static_cast<size_t>(from)]);
    // Eased in and out (CarHeight)
    return 0.6f + 1.5f * rise / kSpeed;
}

float CarHeight(const FacilityMap::Lift& lift, const LiftState& state)
{
    const float from = lift.stops[static_cast<size_t>(state.at)];
    if (state.phase != LiftState::Phase::Moving)
    {
        return from;
    }
    const float to = lift.stops[static_cast<size_t>(state.to)];
    const float s = std::clamp(state.travelled / TripSeconds(lift, state.at, state.to), 0.0f, 1.0f);
    return from + (to - from) * s * s * (3.0f - 2.0f * s);
}

Ticked Tick(LiftState& state, const FacilityMap::Lift& lift, float dt, bool authority, bool powered, bool blocked)
{
    Ticked ticked;
    switch (state.phase)
    {
    case LiftState::Phase::Opening:
        state.doors = std::min(state.doors + dt / kDoorSeconds, 1.0f);
        if (state.doors >= 1.0f)
        {
            state.phase = LiftState::Phase::Open;
            state.hold = std::max(state.hold, kHoldSeconds * (state.queue.empty() ? 1.0f : 0.4f));
        }
        break;
    case LiftState::Phase::Open:
        state.hold -= dt;
        if (state.hold <= 0.0f && !blocked)
        {
            state.phase = LiftState::Phase::Closing;
        }
        break;
    case LiftState::Phase::Closing:
        if (blocked)
        {
            state.phase = LiftState::Phase::Opening;
            state.hold = kHoldSeconds * 0.5f;
            break;
        }
        state.doors = std::max(state.doors - dt / kDoorSeconds, 0.0f);
        if (state.doors <= 0.0f)
        {
            state.phase = LiftState::Phase::Shut;
        }
        break;
    case LiftState::Phase::Shut:
        while (authority && powered && !state.queue.empty())
        {
            const int next = state.queue.front();
            state.queue.erase(state.queue.begin());
            if (next == state.at)
            {
                OpenAt(state, next);
                break;
            }
            if (next >= 0 && next < static_cast<int>(lift.stops.size()))
            {
                Depart(state, state.at, next);
                ticked.departed = true;
                break;
            }
        }
        break;
    case LiftState::Phase::Moving:
        state.travelled += dt;
        if (state.travelled >= TripSeconds(lift, state.at, state.to))
        {
            state.at = state.to;
            state.travelled = 0.0f;
            state.phase = LiftState::Phase::Opening;
            state.hold = kHoldSeconds;
            ticked.arrived = true;
        }
        break;
    }
    return ticked;
}

void Depart(LiftState& state, int from, int to)
{
    state.at = from;
    state.to = to;
    state.phase = LiftState::Phase::Moving;
    state.travelled = 0.0f;
    state.doors = 0.0f;
}

void OpenAt(LiftState& state, int stop)
{
    state.at = stop;
    if (state.phase != LiftState::Phase::Open)
    {
        state.phase = LiftState::Phase::Opening;
    }
    state.hold = kHoldSeconds;
}

void RestAt(LiftState& state, int stop)
{
    state = LiftState{};
    state.at = stop;
}

} // namespace LiftRules

glm::vec3 Lifts::At(const Built& lift, float height, const glm::vec3& local) const
{
    return glm::vec3(lift.def.centre.x, height, lift.def.centre.z) + lift.turn * local;
}

void Lifts::Build(const std::vector<FacilityMap::Lift>& lifts, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                  InteractionSystem& interactions)
{
    Clear(scene, physics, interactions);
    m_group = physics.NewOverlapGroup();
    m_up = meshes.Upload(Lettering::Mesh("^", 0.085f), "lift_arrow_up");
    m_down = meshes.Upload(Lettering::Mesh("~", 0.085f), "lift_arrow_down");
    for (size_t l = 0; l < lifts.size(); ++l)
    {
        const FacilityMap::Lift& def = lifts[l];
        if (def.stops.size() < 2)
        {
            continue;
        }
        Built lift;
        lift.def = def;
        lift.turn = glm::angleAxis(std::atan2(-def.out.x, -def.out.z), glm::vec3(0.0f, 1.0f, 0.0f));
        const float bottom = def.stops.front();
        // One of its models (structures.py), its parts put in `into`
        const auto model = [&](const char* name, const glm::vec3& local, float height, std::vector<Part>& into, float yaw = 0.0f)
        {
            int index = 0;
            for (const PropKit::Part& part : PropKit::Find(name))
            {
                Transform transform;
                transform.position = At(lift, height, local);
                transform.rotation = lift.turn * glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                into.push_back({scene.CreateMeshEntity(name, transform, meshes.Upload(part.mesh, std::string(name) + "_" + std::to_string(index++)), MaterialFor(part.kind)), local, yaw});
            }
        };
        // A round thing lying flat against a wall, or under a ceiling
        const auto disc = [&](const char* name, const glm::vec3& local, float radius, float thick, const glm::quat& lie, const Material& material, float height)
        {
            Transform transform;
            transform.position = At(lift, height, local);
            transform.rotation = lift.turn;
            MeshData round;
            round.Append(Primitives::Cylinder(radius, thick, 28), glm::mat4_cast(lie));
            return Part{scene.CreateMeshEntity(name, transform, meshes.Upload(round, name), material), local};
        };
        const auto solid = [&](const glm::vec3& lo, const glm::vec3& hi)
        {
            Transform transform;
            transform.position = At(lift, bottom, (lo + hi) * 0.5f);
            transform.rotation = lift.turn;
            const BodyHandle body = physics.CreateBox((hi - lo) * 0.5f, transform, BodyMotion::Kinematic);
            physics.SetOverlapGroup(body, m_group);
            lift.carBodies.push_back(body);
            lift.carBodyLocal.push_back((lo + hi) * 0.5f);
        };

        const glm::vec3 floorLo{-kCarHalf, -FacilitySpec::kLiftCarFloor, -kCarFront};
        const glm::vec3 floorHi{kCarHalf, 0.0f, kCarHalf};
        model("lift_car", glm::vec3(0.0f), bottom, lift.car);
        solid(floorLo, floorHi);
        const glm::vec3 backLo{-kCarHalf, 0.0f, kCarHalf - kWall};
        const glm::vec3 backHi{kCarHalf, kCarTop, kCarHalf};
        solid(backLo, backHi);
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 lo{side < 0.0f ? -kCarHalf : kCarHalf - kWall, 0.0f, -kCarFront};
            const glm::vec3 hi{side < 0.0f ? -kCarHalf + kWall : kCarHalf, kCarTop, kCarHalf - kWall};
            solid(lo, hi);
            const glm::vec3 frontLo{side < 0.0f ? -kCarHalf + kWall : kHalfDoor, 0.0f, -kCarFront};
            const glm::vec3 frontHi{side < 0.0f ? -kHalfDoor : kCarHalf - kWall, kCarTop, -kCarFront + kWall};
            solid(frontLo, frontHi);
        }
        // Its roof and the header over its doorway felt as well as seen
        solid({-kCarHalf, kCarTop, -kCarFront}, {kCarHalf, kCarTop + 0.06f, kCarHalf});
        solid({-kHalfDoor, FacilitySpec::kLiftDoorHeight, -kCarFront}, {kHalfDoor, kCarTop, -kCarFront + kWall});
        const glm::quat level(1.0f, 0.0f, 0.0f, 0.0f);
        for (const float x : {-0.6f, 0.6f})
        {
            for (const float z : {-0.72f, 0.6f})
            {
                lift.car.push_back(disc("lift_car_lamp", {x, kCarTop - 0.051f, z}, 0.078f, 0.004f, level, kLightMaterial, bottom));
            }
        }
        // Its buttons, on the panel by the doorway, looking in
        const glm::quat upright = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
        constexpr float kPanelX = 0.88f;
        const float panelZ = -kCarFront + kWall + 0.014f;
        const size_t stops = def.stops.size();
        for (size_t s = 0; s <= stops; ++s)
        {
            const bool open = s == stops;
            const float y = open ? 1.0f : 1.0f + 0.12f * static_cast<float>(s + 1);
            Part button = disc(open ? "lift_button_open" : "lift_button", {kPanelX, y, panelZ + 0.005f}, 0.03f, 0.014f, upright, kPressMaterial, bottom);
            // Lit round its edge, and what it is for on it
            lift.car.push_back(disc("lift_button_ring", {kPanelX, y, panelZ + 0.002f}, 0.035f, 0.006f, upright, kButtonMaterial, bottom));
            const std::string words = open ? std::string("<>") : StopLabel(def, static_cast<int>(s));
            Transform face;
            const glm::vec3 local{kPanelX, y, panelZ + 0.0125f};
            face.position = At(lift, bottom, local);
            lift.car.push_back({scene.CreateMeshEntity("lift_button_words", face, meshes.Upload(Lettering::Mesh(words, 0.026f), "lift_button_words_" + words), kMarkMaterial), local, glm::pi<float>()});
            Interactable interactable;
            interactable.entity = button.entity;
            interactable.kind = InteractionKind::Lift;
            interactable.verb = open ? "Open" : "Go to";
            interactable.name = open ? "" : StopNameOf(def, static_cast<int>(s));
            interactable.range = 1.8f;
            interactable.payload = Payload(m_lifts.size(), open ? kOpenButton : static_cast<int>(s));
            interactable.faces = lift.turn * glm::vec3(0.0f, 0.0f, 1.0f);
            interactions.Register(interactable);
            lift.buttons.push_back(button);
        }

        for (size_t s = 0; s < stops; ++s)
        {
            const float floor = def.stops[s];
            std::vector<Part> left;
            std::vector<Part> right;
            model("lift_leaf", {0.0f, 0.0f, kDoorLine}, floor, left, glm::pi<float>());
            model("lift_leaf", {0.0f, 0.0f, kDoorLine}, floor, right);
            lift.doors.emplace_back(std::move(left), std::move(right));
            lift.shut.push_back(BodyHandle{});
            const glm::vec3 call{kHalfDoor + 0.31f, 1.18f, kDoorLine - FacilitySpec::kHalfWall - 0.014f};
            const Entity entity = disc("lift_call", call + glm::vec3(0.0f, 0.0f, -0.003f), 0.029f, 0.014f, upright, kPressMaterial, floor).entity;
            lift.rings.push_back(disc("lift_call_ring", call, 0.034f, 0.006f, upright, kButtonMaterial, floor).entity);
            Interactable interactable;
            interactable.entity = entity;
            interactable.kind = InteractionKind::Lift;
            interactable.verb = "Call lift";
            interactable.name = "";
            interactable.range = 2.0f;
            interactable.payload = Payload(m_lifts.size(), static_cast<int>(s), true);
            interactable.faces = lift.turn * glm::vec3(0.0f, 0.0f, -1.0f);
            interactions.Register(interactable);
            lift.calls.push_back(entity);
        }
        // Its displays
        for (size_t s = 0; s < stops; ++s)
        {
            const std::string label = StopLabel(def, static_cast<int>(s));
            lift.labels.push_back(meshes.Upload(Lettering::Mesh(label, 0.085f), "lift_label_" + label));
        }
        const float indicator = FacilitySpec::kLiftDoorHeight + 0.25f;
        const float landingFace = kDoorLine - FacilitySpec::kHalfWall - 0.0265f;
        for (size_t s = 0; s < stops; ++s)
        {
            Transform shown;
            shown.position = At(lift, def.stops[s], {-0.05f, indicator, landingFace});
            shown.rotation = lift.turn;
            lift.landing.push_back(scene.CreateMeshEntity("lift_display", shown, lift.labels[0], kDisplayMaterial));
            Transform arrow = shown;
            arrow.position = At(lift, def.stops[s], {0.11f, indicator, landingFace});
            lift.landingArrows.push_back(scene.CreateMeshEntity("lift_display", arrow, m_up, kDisplayMaterial));
        }
        // Inside, on a display over the doorway, facing in
        const float header = 2.365f;
        const float headerFace = -kCarFront + kWall;
        const glm::quat inward = lift.turn * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::vec3 carFace{0.0f, header, headerFace + 0.0245f};
        Transform inside;
        inside.position = At(lift, bottom, carFace + glm::vec3(0.05f, 0.0f, 0.0f));
        inside.rotation = inward;
        lift.carShow = {scene.CreateMeshEntity("lift_display", inside, lift.labels[0], kDisplayMaterial), carFace + glm::vec3(0.05f, 0.0f, 0.0f)};
        inside.position = At(lift, bottom, carFace + glm::vec3(-0.11f, 0.0f, 0.0f));
        lift.carShowArrow = {scene.CreateMeshEntity("lift_display", inside, m_up, kDisplayMaterial), carFace + glm::vec3(-0.11f, 0.0f, 0.0f)};
        for (const std::vector<Part>* parts : {&lift.car, &lift.buttons})
        {
            for (const Part& part : *parts)
            {
                if (const MeshRenderer* renderer = scene.GetMeshRenderer(part.entity); renderer != nullptr && renderer->material.emissive != glm::vec3(0.0f))
                {
                    lift.glows.emplace_back(part.entity, renderer->material.emissive);
                }
            }
        }
        for (const Entity call : lift.rings)
        {
            if (const MeshRenderer* renderer = scene.GetMeshRenderer(call); renderer != nullptr && renderer->material.emissive != glm::vec3(0.0f))
            {
                lift.glows.emplace_back(call, renderer->material.emissive);
            }
        }
        m_lifts.push_back(std::move(lift));
    }
    Show(scene, physics);
}

void Lifts::Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions)
{
    for (Built& lift : m_lifts)
    {
        for (const Part& part : lift.car)
        {
            scene.Destroy(part.entity);
        }
        for (const Part& part : lift.buttons)
        {
            interactions.Unregister(part.entity);
            scene.Destroy(part.entity);
        }
        for (const auto& [left, right] : lift.doors)
        {
            for (const std::vector<Part>* leaf : {&left, &right})
            {
                for (const Part& part : *leaf)
                {
                    scene.Destroy(part.entity);
                }
            }
        }
        for (const Entity call : lift.calls)
        {
            interactions.Unregister(call);
            scene.Destroy(call);
        }
        for (const std::vector<Entity>* shown : {&lift.landing, &lift.landingArrows, &lift.rings})
        {
            for (const Entity entity : *shown)
            {
                scene.Destroy(entity);
            }
        }
        scene.Destroy(lift.carShow.entity);
        scene.Destroy(lift.carShowArrow.entity);
        for (const BodyHandle body : lift.carBodies)
        {
            physics.DestroyBody(body);
        }
        for (const BodyHandle body : lift.shut)
        {
            if (body.IsValid())
            {
                physics.DestroyBody(body);
            }
        }
    }
    m_lifts.clear();
}

void Lifts::Show(Scene& scene, PhysicsWorld& physics)
{
    for (Built& lift : m_lifts)
    {
        const float height = LiftRules::CarHeight(lift.def, lift.state);
        const auto place = [&](const Part& part, float at, const glm::vec3& shift)
        {
            if (Transform* transform = scene.GetTransform(part.entity))
            {
                transform->position = At(lift, at, part.local + shift);
                transform->rotation = lift.turn * glm::angleAxis(part.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            }
        };
        for (const Part& part : lift.car)
        {
            place(part, height, glm::vec3(0.0f));
        }
        for (const Part& part : lift.buttons)
        {
            place(part, height, glm::vec3(0.0f));
        }
        // Its displays
        int shownStop = lift.state.at;
        if (lift.state.phase == LiftState::Phase::Moving)
        {
            for (size_t s = 0; s < lift.def.stops.size(); ++s)
            {
                if (std::abs(lift.def.stops[s] - height) < std::abs(lift.def.stops[static_cast<size_t>(shownStop)] - height))
                {
                    shownStop = static_cast<int>(s);
                }
            }
        }
        const bool going = lift.state.phase == LiftState::Phase::Moving;
        const MeshHandle arrow = lift.state.to > lift.state.at ? m_up : m_down;
        const auto show = [&](Entity entity, MeshHandle mesh, bool visible)
        {
            if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
            {
                renderer->mesh = mesh;
                renderer->visible = visible;
            }
        };
        const MeshHandle label = lift.labels[static_cast<size_t>(shownStop)];
        // Without power its displays are blank and nothing on it is lit
        for (size_t s = 0; s < lift.landing.size(); ++s)
        {
            show(lift.landing[s], label, lift.powered);
            show(lift.landingArrows[s], arrow, going && lift.powered);
        }
        show(lift.carShow.entity, label, lift.powered);
        show(lift.carShowArrow.entity, arrow, going && lift.powered);
        if (lift.powered != lift.shownPowered)
        {
            lift.shownPowered = lift.powered;
            for (const auto& [entity, glow] : lift.glows)
            {
                if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
                {
                    renderer->material.emissive = lift.powered ? glow : glm::vec3(0.0f);
                }
            }
        }
        const glm::quat inward = lift.turn * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
        for (const Part* part : {&lift.carShow, &lift.carShowArrow})
        {
            if (Transform* transform = scene.GetTransform(part->entity))
            {
                transform->position = At(lift, height, part->local);
                transform->rotation = inward;
            }
        }
        for (size_t b = 0; b < lift.carBodies.size(); ++b)
        {
            Transform transform;
            transform.position = At(lift, height, lift.carBodyLocal[b]);
            transform.rotation = lift.turn;
            physics.SetTransform(lift.carBodies[b], transform);
        }
        for (size_t s = 0; s < lift.doors.size(); ++s)
        {
            const bool here = static_cast<int>(s) == lift.state.at && lift.state.phase != LiftState::Phase::Moving;
            const float open = here ? lift.state.doors : 0.0f;
            // Eased, into the wall either side
            const float slide = (kLeaf - 0.04f) * open * open * (3.0f - 2.0f * open);
            const float floor = lift.def.stops[s];
            for (const Part& part : lift.doors[s].first)
            {
                place(part, floor, {-slide, 0.0f, 0.0f});
            }
            for (const Part& part : lift.doors[s].second)
            {
                place(part, floor, {slide, 0.0f, 0.0f});
            }
            // Solid only shut
            const bool solid = open <= 0.0f;
            BodyHandle& body = lift.shut[s];
            if (solid && !body.IsValid())
            {
                Transform transform;
                transform.position = At(lift, floor, {0.0f, FacilitySpec::kLiftDoorHeight * 0.5f, kDoorLine});
                transform.rotation = lift.turn;
                body = physics.CreateBox({kHalfDoor - 0.005f, FacilitySpec::kLiftDoorHeight * 0.5f - 0.005f, kLeafThick * 0.5f}, transform, BodyMotion::Static);
                physics.SetOverlapGroup(body, m_group);
            }
            else if (!solid && body.IsValid())
            {
                physics.DestroyBody(body);
                body = BodyHandle{};
            }
        }
    }
}

glm::vec3 Lifts::CarFloor(size_t lift) const
{
    const Built& built = m_lifts[lift];
    return At(built, LiftRules::CarHeight(built.def, built.state), glm::vec3(0.0f));
}

bool Lifts::InCar(size_t lift, const glm::vec3& feet) const
{
    const Built& built = m_lifts[lift];
    const glm::vec3 floor = CarFloor(lift);
    const glm::vec3 local = glm::inverse(built.turn) * (feet - floor);
    return std::abs(local.x) < kCarHalf && local.z > -kCarFront - 0.05f && local.z < kCarHalf && local.y > -0.4f && local.y < 1.2f;
}

bool Lifts::InDoorway(size_t lift, int stop, const glm::vec3& feet) const
{
    const Built& built = m_lifts[lift];
    const glm::vec3 local = glm::inverse(built.turn) * (feet - At(built, built.def.stops[static_cast<size_t>(stop)], glm::vec3(0.0f)));
    // Across the doorway
    return std::abs(local.x) < kHalfDoor + 0.2f && local.z > kDoorLine - 0.5f && local.z < kDoorLine + 0.35f && std::abs(local.y) < 1.0f;
}

glm::vec3 Lifts::Doorway(size_t lift, int stop) const
{
    const Built& built = m_lifts[lift];
    return At(built, built.def.stops[static_cast<size_t>(stop)], {0.0f, 0.0f, kDoorLine});
}

std::string Lifts::StopLabel(const FacilityMap::Lift& def, int stop)
{
    const int floor = def.lowest + stop - def.ground;
    return floor == 0 ? std::string("G") : floor < 0 ? "B" + std::to_string(-floor) : std::to_string(floor);
}

std::string Lifts::StopNameOf(const FacilityMap::Lift& def, int stop)
{
    const int floor = def.lowest + stop - def.ground;
    return floor == 0 ? "the ground floor" : floor < 0 ? "basement " + std::to_string(-floor) : "floor " + std::to_string(floor);
}

std::string Lifts::StopName(size_t lift, int stop) const
{
    return StopNameOf(m_lifts[lift].def, stop);
}

} // namespace pred
