#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"
#include "Game/Campaign/Armoury.h"

#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
#include <imgui.h>
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/TestMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Surfaces.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Platform/Window.h"
#include "Engine/Audio/SoundDesign.h"

#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

// Shooting and being shot

namespace pred
{
glm::vec3 PredationGame::MuzzleOf(uint8_t player, const glm::vec3& eye, const glm::vec3& direction) const
{
    // Where that player's weapon is being drawn on this machine
    for (const auto& avatar : m_avatars)
    {
        if (avatar->id == player && avatar->body.HasWeapon())
        {
            return avatar->body.MuzzlePoint();
        }
    }
    return eye + direction * 0.45f - glm::vec3(0.0f, 0.12f, 0.0f);
}

std::vector<NetHost::PlayerPose> PredationGame::PosesNow() const
{
    // Who is where at this instant
    std::vector<NetHost::PlayerPose> poses;
    poses.push_back({LocalPlayerId(), m_player.State().position, m_player.State().stance,
                     m_player.State().alive});
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        poses.push_back({remote.id, remote.position, remote.stance, remote.alive});
    }
    return poses;
}

void PredationGame::ResolvePlayerHits(const FireEvent& shot, uint8_t shooter, ShotResult& worldHit,
                                      const std::vector<NetHost::PlayerPose>& poses)
{
    if (!cv_friendlyFire.Get())
    {
        return;
    }

    const float maxDistance = worldHit ? worldHit.distance : shot.range;
    const float radius = m_player.Config().radius;

    uint8_t bestPlayer = kMaxPlayers;
    float bestDistance = maxDistance;
    glm::vec3 bestPoint{0.0f};

    const auto testPlayer = [&](uint8_t id, const glm::vec3& feet, PlayerStance stance)
    {
        if (id == shooter)
        {
            return;
        }
        const float height = m_player.Config().HeightForStance(stance);
        // The capsule as a segment from its lower to its upper centre
        const glm::vec3 low = feet + glm::vec3(0.0f, radius, 0.0f);
        const glm::vec3 high = feet + glm::vec3(0.0f, std::max(height - radius, radius), 0.0f);

        // Closest approach between the shot ray and the capsule's axis
        const glm::vec3 axis = high - low;
        const glm::vec3 toLow = low - shot.origin;
        const float axisLengthSq = glm::dot(axis, axis);
        const float rayDotAxis = glm::dot(shot.direction, axis);
        const float rayDotToLow = glm::dot(shot.direction, toLow);
        const float axisDotToLow = glm::dot(axis, toLow);

        const float denominator = axisLengthSq - rayDotAxis * rayDotAxis;
        float alongRay = 0.0f;
        float alongAxis = 0.0f;
        if (std::abs(denominator) > 1e-5f)
        {
            alongRay = (rayDotToLow * axisLengthSq - axisDotToLow * rayDotAxis) / denominator;
            alongAxis = (alongRay * rayDotAxis - axisDotToLow) / std::max(axisLengthSq, 1e-5f);
        }
        else
        {
            alongRay = rayDotToLow;
        }
        alongRay = std::clamp(alongRay, 0.0f, bestDistance);
        alongAxis = std::clamp(alongAxis, 0.0f, 1.0f);

        const glm::vec3 onRay = shot.origin + shot.direction * alongRay;
        const glm::vec3 onAxis = low + axis * alongAxis;
        if (glm::distance(onRay, onAxis) > radius || alongRay <= 0.05f || alongRay >= bestDistance)
        {
            return;
        }
        bestPlayer = id;
        bestDistance = alongRay;
        bestPoint = onRay;
    };

    for (const NetHost::PlayerPose& pose : poses)
    {
        if (pose.alive)
        {
            testPlayer(pose.id, pose.position, pose.stance);
        }
    }

    if (bestPlayer >= kMaxPlayers)
    {
        return;
    }

    worldHit.hit = true;
    worldHit.position = bestPoint;
    worldHit.distance = bestDistance;
    // A person is not somewhere a hole can stay
    worldHit.surface = false;
    ApplyPlayerDamage(bestPlayer, shot.damage, shooter, shot.direction);
}

void PredationGame::ApplyPlayerDamage(uint8_t player, float amount, uint8_t killer,
                                      const glm::vec3& direction, const char* cause)
{
    if (m_sessionMode == SessionMode::Client)
    {
        return; // clients never decide damage
    }

    const std::string_view why = cause != nullptr ? cause : "";
    if (!Suit::IsExposure(cause) && why != "lava" && why != "acid" && why != "fire" && why != "steam" && why != "console")
    {
        const SuitRatings ratings = SuitRatingsOf(player);
        amount *= ratings.hits;
        Suit::Tear(m_suits[player], amount, ratings);
        // Its last plates
        const float health = player == 0 ? m_player.State().health : m_host.HealthOf(player);
        if (ratings.saves && !m_suits[player].saved && health > 1.0f && amount >= health)
        {
            m_suits[player].saved = true;
            amount = health - 1.0f;
        }
    }
    else if (why == "lava" || why == "acid" || why == "fire" || why == "steam")
    {
        amount *= SuitRatingsOf(player).burns;
    }
    m_downHurt = m_downHurt || (amount > 0.5f && AtSite());

    float remaining = 0.0f;
    if (player == 0)
    {
        m_player.ApplyDamage(amount, cause);
        remaining = m_player.State().health;
    }
    else
    {
        // Into the controller the host is simulating for them
        m_host.ApplyDamageTo(player, amount, cause);
        remaining = m_host.HealthOf(player);
    }

    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::PlayerDamaged;
        event.player = player;
        event.other = killer;
        event.amount = amount;
        m_host.Broadcast(event);
    }
    // Heard here
    if (remaining > 0.0f)
    {
        PlayerSound(player, "Player/hurt", 0.8f);
    }

    if (remaining <= 0.0f)
    {
        KillPlayer(player, direction);
    }
}

void PredationGame::KillPlayer(uint8_t player, const glm::vec3& direction)
{
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::PlayerDied;
        event.player = player;
        event.direction = DeathPush(direction);
        event.amount = DeathIsPermanent() ? 0.0f : RespawnSecondsForDeath();
        event.flag = DeathIsPermanent();
        m_host.Broadcast(event);
    }
    if (player == LocalPlayerId())
    {
        m_player.State().alive = false;
        m_player.State().health = 0.0f;
        m_deathImpulse = DeathPush(direction);
        m_respawnTimer = RespawnSecondsForDeath();
        m_deadForGood = DeathIsPermanent();
        m_spectating = -1;
    }
    else if (m_sessionMode == SessionMode::Host)
    {
        m_remoteRespawnTimers[player] = RespawnSecondsForDeath();
        if (RemoteAvatar* avatar = AvatarFor(player))
        {
            avatar->deathPush = DeathPush(direction);
        }
    }
    if (m_sessionMode != SessionMode::Client)
    {
        PlayerSound(player, "Player/death", 1.0f);
    }
    PRED_LOG_INFO(Gameplay, "Player {} died", player);
}

void PredationGame::ApplyWeaponClipTimings()
{
    for (const WeaponDefinition& weapon : m_weaponData.All())
    {
        WeaponDefinition* editable = m_weaponData.Mutable(weapon.id);
        const std::shared_ptr<const ModelAsset> model = LoadWeaponModel(weapon.model);
        if (editable != nullptr && model != nullptr && ApplyClipTimings(*editable, *model))
        {
            PRED_LOG_INFO(Gameplay, "{} reloads in {:.2f} s ({:.2f} s from empty), from its model's clips",
                          editable->key, editable->reloadSeconds, editable->ReloadSecondsFrom(true));
        }
    }
}

float PredationGame::ReloadProgress() const
{
    // 0 at the start of a reload, 1 at the end
    if (!m_weapon.IsReloading())
    {
        return 0.0f;
    }
    // Against how long this particular reload takes, which the state knows
    const float seconds = std::max(m_weapon.reloadTotal, 0.01f);
    return glm::clamp(1.0f - m_weapon.reloadRemaining / seconds, 0.0f, 1.0f);
}

const WeaponDefinition* PredationGame::EquippedWeapon() const
{
    return m_weaponData.Get(m_weapon.weapon);
}

const SoundVariants& PredationGame::GunshotFor(const WeaponDefinition* weapon) const
{
    // Each weapon its own report, from Assets/Audio/Weapons/<key>_shot/
    if (weapon != nullptr)
    {
        const SoundVariants& own = Sounds("Weapons/" + weapon->key + (weapon->hidesFlash ? "_muffled" : "_shot"));
        if (!own.ids.empty())
        {
            return own;
        }
    }
    return m_sounds.gunshot;
}

void PredationGame::PlayGunshot(const WeaponDefinition* weapon, const glm::vec3& at, bool own)
{
    const bool muffled = weapon != nullptr && weapon->hidesFlash;
    AudioEngine::PlayDesc desc;
    desc.sound = GunshotFor(weapon).Pick();
    if (desc.sound == kInvalidSound)
    {
        return;
    }
    desc.position = at;
    desc.positioned = !own;
    desc.gain = 1.3f * std::clamp(cv_effectsVolume.Get(), 0.0f, 2.0f);
    desc.pitch = 0.98f + 0.04f * Random01();
    desc.occlusion = own ? 0.0f : OcclusionAt(at);
    // Carries across a site, unless it is muffled
    desc.nearDistance = muffled ? 3.0f : 7.0f;
    desc.farDistance = muffled ? 50.0f : 220.0f;
    // Dry in your own hands, and next to nothing of the room round anybody else's
    desc.reverbSend = own ? 0.0f : 0.25f;
    m_app->GetAudio().Play(desc);
}

const WeaponDefinition* PredationGame::WeaponHeldBy(uint8_t player) const
{
    if (player == LocalPlayerId())
    {
        return EquippedWeapon();
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.id == player)
        {
            const ItemDefinition* item = m_items.Get(static_cast<ItemId>(remote.heldItem));
            return item != nullptr ? m_weaponData.Get(m_weaponData.ForItem(item->key)) : nullptr;
        }
    }
    return nullptr;
}

void PredationGame::SyncEquippedWeapon()
{
    // The selected slot decides what is in your hands
    const int slotNow = m_inventory.SelectedSlot();
    const Inventory::Slot slot = m_inventory.Selected();
    const ItemDefinition* item = m_items.Get(slot.item);
    const WeaponId wanted = item != nullptr ? m_weaponData.ForItem(item->key) : kInvalidWeapon;

    const ItemId heldNow = (item != nullptr && wanted == kInvalidWeapon) ? item->id : kInvalidItem;

    if (slotNow == m_ammoSlot && wanted == m_weapon.weapon && heldNow == m_heldItem)
    {
        // Nothing is changing hands
        m_weaponHolster = 1.0f;
        m_itemStow = 1.0f;
        return;
    }

    // A weapon already in the hands goes away before the next thing comes out
    if (m_weapon.HasWeapon() && m_weaponHolster > 0.0f)
    {
        // Quicker with something else to take up
        const bool swapping = wanted != kInvalidWeapon || heldNow != kInvalidItem;
        const float seconds = std::max(m_body.WeaponClipSeconds("unequip"), 0.2f) * (swapping ? 0.75f : 1.0f);
        m_weaponHolster = std::max(m_weaponHolster - m_lastFrameSeconds / (m_mantleStowing ? std::min(seconds, kClimbStowSeconds) : seconds), 0.0f);
        if (m_weaponHolster > 0.0f)
        {
            return;
        }
    }

    // So does an item, unless it has left the bag
    if (const ItemDefinition* held = m_items.Get(m_heldItem); held != nullptr && !held->stow.motion.empty() && heldNow != m_heldItem && m_itemStow > 0.0f &&
                                                              m_flareBurn <= 0.0f && m_player.State().alive && Carries(LocalPlayerId(), m_heldItem))
    {
        if (m_itemStow >= 1.0f)
        {
            StopItemUse();
            PlayNamed("Weapons/holster", m_body.HeldItemOrigin(), 0.18f, 1.15f, false);
        }
        // Quicker for a weapon
        const float seconds = held->stow.seconds * (wanted != kInvalidWeapon ? 0.65f : 1.0f);
        m_itemStow = std::max(m_itemStow - m_lastFrameSeconds / (m_mantleStowing ? std::min(seconds, kClimbStowSeconds) : seconds), 0.0f);
        if (m_itemStow > 0.0f)
        {
            return;
        }
    }
    m_itemStow = 1.0f;

    // Anything that is not a weapon is still carried in a hand
    if (heldNow != m_heldItem || heldNow != kInvalidItem)
    {
        m_itemDraw = 0.0f;
    }
    if (heldNow != m_heldItem)
    {
        m_heldItem = heldNow;
        if (heldNow == kInvalidItem)
        {
            m_body.ClearHeldItem(m_scene);
        }
        else
        {
            m_body.SetHeldItem(m_scene, m_app->GetMeshes(), item->key,
                               ItemParts(*item, nullptr, nullptr));
            m_body.SetHeldItemHold(item->Hold());
            m_body.SetHeldItemPose(PoseOf(item->draw, false, 0.0f));
            PlayNamed("Weapons/draw", m_player.State().position, 0.2f, 1.1f, false);
        }
    }
    m_weaponHolster = 1.0f;

    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        m_inventory.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve, m_weapon.side);
    }
    m_ammoSlot = slotNow;

    m_weaponDraw = 0.0f;

    if (wanted == kInvalidWeapon)
    {
        m_weapon = WeaponState{};
        return;
    }
    if (const WeaponDefinition* definition = m_weaponData.Get(wanted))
    {
        // Rounds do not carry between weapons
        WeaponSim::Equip(*definition, m_weapon);
        // Unless this particular one has been carried before
        if (slot.rounds >= 0)
        {
            m_weapon.rounds = slot.rounds;
            m_weapon.reserve = slot.reserve;
            m_weapon.side = std::min(slot.side < 0 ? definition->sideRounds : slot.side, std::max(slot.reserve, 0));
        }
        PRED_LOG_INFO(Gameplay, "Equipped {} ({} rounds, {} spare)", definition->name, m_weapon.rounds,
                      m_weapon.reserve);
    }
}

// Where the player is pointing, with the weapon's kick on top
glm::vec2 PredationGame::AimAngles() const
{
    // Just where the player is looking
    return {m_lookYaw, std::clamp(m_lookPitch, glm::radians(-89.0f), glm::radians(89.0f))};
}

// Hands this tick's recoil to the player's own aim, where it stays
void PredationGame::ApplyRecoilToView()
{
    if (std::abs(m_weapon.kickPitch) < 1e-5f && std::abs(m_weapon.kickYaw) < 1e-5f)
    {
        return;
    }
    m_lookPitch = std::clamp(m_lookPitch + glm::radians(m_weapon.kickPitch), glm::radians(-89.0f),
                             glm::radians(89.0f));
    m_lookYaw += glm::radians(m_weapon.kickYaw);
    if (m_lookYaw > glm::pi<float>())
    {
        m_lookYaw -= glm::two_pi<float>();
    }
    else if (m_lookYaw < -glm::pi<float>())
    {
        m_lookYaw += glm::two_pi<float>();
    }
}

glm::vec3 PredationGame::AimDirection() const
{
    // Rounds leave along the same line the camera looks down
    const glm::vec2 aimed = AimAngles();
    const float cp = std::cos(aimed.y);
    return {std::sin(aimed.x) * cp, std::sin(aimed.y), -std::cos(aimed.x) * cp};
}

glm::vec3 PredationGame::MuzzlePosition() const
{
    const WeaponDefinition* definition = EquippedWeapon();
    const glm::vec3 eye = m_player.View().eyePosition;
    if (definition == nullptr)
    {
        return eye;
    }
    // From the eye rather than from the model's barrel
    return eye + AimDirection() * (definition->muzzleForward * 0.5f);
}

glm::vec3 PredationGame::DrawnMuzzle() const
{
    if (m_hidingSpot < 0 && m_body.HasWeapon())
    {
        return m_body.MuzzlePoint();
    }
    return MuzzlePosition();
}

float PredationGame::ScopeView() const
{
    const WeaponDefinition* weapon = EquippedWeapon();
    if (weapon == nullptr || weapon->scopeZoom <= 1.0f || m_cameraMode != CameraMode::FirstPerson ||
        !m_player.State().alive || m_weapon.IsReloading() || DeviceOpen())
    {
        return 0.0f;
    }
    // Only once the eye is right up to it
    return glm::clamp((m_weapon.aim - 0.8f) / 0.2f, 0.0f, 1.0f);
}

void PredationGame::DrawScope()
{
    const float scope = ScopeView();
    if (scope <= 0.0f)
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList(const_cast<ImGuiViewport*>(viewport));
    const ImVec2 centre{viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f};
    const float height = viewport->Size.y;
    // The ring closes in as the eye comes up to it
    const float radius = height * 0.46f * glm::mix(1.7f, 1.0f, scope);
    const int alpha = static_cast<int>(255.0f * scope);
    const float band = viewport->Size.x * 1.5f;
    draw->AddCircle(centre, radius + band * 0.5f, IM_COL32(0, 0, 0, alpha), 128, band);
    // The tube's dark edge
    draw->AddCircle(centre, radius - 6.0f, IM_COL32(0, 0, 0, alpha * 120 / 255), 128, 14.0f);
    draw->AddCircle(centre, radius - 16.0f, IM_COL32(0, 0, 0, alpha * 40 / 255), 128, 10.0f);

    // Fine cross, heavy posts out to the edge
    const ImU32 ink = IM_COL32(0, 0, 0, alpha);
    const float post = radius * 0.5f;
    draw->AddLine({centre.x - post, centre.y}, {centre.x + post, centre.y}, ink, 1.4f);
    draw->AddLine({centre.x, centre.y - post}, {centre.x, centre.y + post}, ink, 1.4f);
    draw->AddLine({centre.x - radius, centre.y}, {centre.x - post, centre.y}, ink, 5.0f);
    draw->AddLine({centre.x + post, centre.y}, {centre.x + radius, centre.y}, ink, 5.0f);
    draw->AddLine({centre.x, centre.y + post}, {centre.x, centre.y + radius}, ink, 5.0f);
    draw->AddLine({centre.x, centre.y - radius}, {centre.x, centre.y - post}, ink, 5.0f);
}

void PredationGame::AgeTracers(float dt)
{
    for (Tracer& tracer : m_tracers)
    {
        tracer.age += dt;
    }
    std::erase_if(m_tracers, [](const Tracer& tracer) { return tracer.age > kTracerSeconds; });
}

void PredationGame::ResolveShots()
{
    if (m_shots.empty())
    {
        return;
    }
    PhysicsWorld& physics = m_app->GetPhysics();
    const WeaponDefinition* held = EquippedWeapon();
    const bool flame = held != nullptr && held->flame;
    m_weaponKick = flame ? 0.0f : 1.0f;
    // A different flash every shot
    m_body.SetMuzzleFlashShape(
        glm::two_pi<float>() * static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX),
        0.78f + 0.44f * static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX));
    for (size_t i = 0; i < m_shots.size(); ++i)
    {
        if (m_shots[i].pellet || flame)
        {
            continue;
        }
        PlayGunshot(held, MuzzlePosition(), true);
        MuzzleSmoke(DrawnMuzzle(), m_shots[i].direction);
        // The brass, a moment later, at your feet
        QueueSound(0.35f + 0.3f * static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX), "Weapons/casing",
                   m_player.State().position + glm::vec3(0.35f, 0.05f, 0.0f), 0.35f);
    }

    for (const FireEvent& shot : m_shots)
    {
        if (m_sessionMode == SessionMode::Client)
        {
            // Fired for feel and sent up
            ShotMessage message;
            message.shotNumber = shot.sequence;
            message.origin = shot.origin;
            message.direction = shot.direction;
            // The moment this client was drawing everyone else at
            message.renderTick = m_client.RenderTick();
            ShotResult predicted = flame ? ResolveShot(physics, shot) : ShotThroughGlass(shot, LocalPlayerId());
            if (const Creature* struck = CreatureForBody(predicted.body))
            {
                message.beast = static_cast<uint8_t>(struck->NetId() + 1);
                message.part = static_cast<uint8_t>(std::clamp(struck->PartOf(predicted.body), 0, 255));
            }
            else if (Living(predicted.body))
            {
                message.beast = ShotMessage::kGiant;
                message.part = static_cast<uint8_t>(std::clamp(m_giant->PartOf(predicted.body), 0, 255));
            }
            m_client.SendShot(message);
            if (flame)
            {
                FlamePuff(LocalPlayerId(), *held, DrawnMuzzle(), shot.origin, predicted ? predicted.position : shot.origin + shot.direction * shot.range,
                          predicted.surface && !Living(predicted.body), predicted.normal, predicted.body);
                continue;
            }
            if (Living(predicted.body))
            {
                predicted.surface = false;
            }
            Tracer tracer;
            // Traced from the eye so that what is under the crosshair is hit
            tracer.from = DrawnMuzzle();
            tracer.origin = shot.origin;
            tracer.to = predicted ? predicted.position : shot.origin + shot.direction * shot.range;
            tracer.hit = predicted.hit;
            tracer.surface = predicted.surface;
            tracer.body = predicted.body;
            tracer.normal = predicted.normal;
            AddTracer(tracer);
            PlayImpact(tracer);
            continue;
        }

        ShotResult result = flame ? ResolveShot(physics, shot) : ShotThroughGlass(shot, LocalPlayerId());
        ResolvePlayerHits(shot, LocalPlayerId(), result, PosesNow());
        const bool struckCreature = !flame && OnShotResolved(result, shot.origin, LocalPlayerId());

        Tracer tracer;
        tracer.from = DrawnMuzzle();
        tracer.origin = shot.origin;
        tracer.to = result ? result.position : shot.origin + shot.direction * shot.range;
        tracer.hit = result.hit;
        tracer.surface = result.surface;
        tracer.body = result.body;
        tracer.normal = result.normal;
        if (flame)
        {
            tracer.surface = result.surface && !Living(result.body);
            FlamePuff(LocalPlayerId(), *held, tracer.from, shot.origin, tracer.to, tracer.surface, result.normal, result.body);
        }
        else
        {
            AddTracer(tracer);
            PlayImpact(tracer);
        }

        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::ShotFired;
            event.player = 0;
            event.position = DrawnMuzzle();
            event.direction = tracer.to;
            event.flag = tracer.hit;
            event.flag2 = tracer.surface;
            event.amount = shot.pellet ? 1.0f : 0.0f;
            m_host.Broadcast(event);
        }

        if (!result || flame)
        {
            continue;
        }
        // Anything loose is shoved by what hit it
        if (!struckCreature && physics.IsValid(result.body))
        {
            physics.AddImpulse(result.body, shot.direction * (result.damage * 0.35f));
        }
    }
}

const WeaponDefinition* PredationGame::WeaponOf(ItemId item) const
{
    const ItemDefinition* gun = m_items.Get(item);
    return gun != nullptr ? m_weaponData.Get(m_weaponData.ForItem(gun->key)) : nullptr;
}

PredationGame::AmmoNeed PredationGame::AmmunitionShort() const
{
    const bool drawn = EquippedWeapon() != nullptr && m_ammoSlot != Inventory::kNoSlot;
    if (drawn && EquippedWeapon()->reserveOnPickup > m_weapon.reserve)
    {
        return {m_inventory.At(m_ammoSlot).item, EquippedWeapon()->reserveOnPickup - m_weapon.reserve};
    }
    for (int slot = 0; slot < m_inventory.SlotCount(); ++slot)
    {
        const Inventory::Slot& carried = m_inventory.At(slot);
        const WeaponDefinition* weapon = carried.IsEmpty() || (drawn && slot == m_ammoSlot) ? nullptr : WeaponOf(carried.item);
        if (weapon != nullptr && carried.reserve >= 0 && weapon->reserveOnPickup > carried.reserve)
        {
            return {carried.item, weapon->reserveOnPickup - carried.reserve};
        }
    }
    return {};
}

std::pair<std::string, std::string> PredationGame::AmmunitionPrompt(int crateIndex)
{
    const AmmoNeed need = AmmunitionShort();
    const WeaponDefinition* weapon = WeaponOf(need.gun);
    const WorldObjects::AmmoCrate* crate = m_world.GetAmmoCrate(crateIndex);
    std::string left;
    if (crate != nullptr && crate->loads >= 0)
    {
        left = std::to_string(crate->loads) + (crate->loads == 1 ? " magazine left" : " magazines left");
    }
    if (weapon == nullptr)
    {
        bool armed = false;
        for (int slot = 0; slot < m_inventory.SlotCount(); ++slot)
        {
            armed = armed || (!m_inventory.At(slot).IsEmpty() && WeaponOf(m_inventory.At(slot).item) != nullptr);
        }
        return {armed ? "Ammunition full" : "Ammunition", left};
    }
    if (crate != nullptr && FromStock(crate->loads))
    {
        left = std::to_string(std::max(Stock()[Armoury::AmmoKey(weapon->item)], 0)) + " left";
    }
    const int rounds = RoundsInCrate(crateIndex, *weapon, need.rounds);
    if (rounds <= 0)
    {
        return {"None for the " + weapon->name, std::string()};
    }
    return {"Take " + std::to_string(rounds) + " rounds, " + weapon->name, left};
}

int PredationGame::RoundsInCrate(int crateIndex, const WeaponDefinition& weapon, int asked)
{
    const WorldObjects::AmmoCrate* crate = m_world.GetAmmoCrate(crateIndex);
    if (crate == nullptr || asked <= 0)
    {
        return 0;
    }
    if (crate->loads >= 0)
    {
        return std::min(asked, static_cast<int>((static_cast<float>(crate->loads) - crate->used) * static_cast<float>(weapon.magazineSize) + 0.01f));
    }
    return FromStock(crate->loads) ? std::min(asked, std::max(Stock()[Armoury::AmmoKey(weapon.item)], 0)) : asked;
}

bool PredationGame::ServeAmmunition(int crateIndex, uint8_t player, int asked, ItemId gun)
{
    const WeaponDefinition* weapon = Carries(player, gun) ? WeaponOf(gun) : nullptr;
    const int rounds = weapon != nullptr ? RoundsInCrate(crateIndex, *weapon, asked) : 0;
    if (rounds <= 0)
    {
        if (player == LocalPlayerId())
        {
            PlayUiTick("UI/back", 0.5f, 0.8f);
        }
        return false;
    }
    WorldObjects::AmmoCrate* crate = m_world.GetAmmoCrate(crateIndex);
    if (FromStock(crate->loads))
    {
        Stock()[Armoury::AmmoKey(weapon->item)] -= rounds;
        CampaignChanged();
    }
    // A magazine is gone once all of it is, not with the first round out of it
    int loads = 0;
    if (crate->loads > 0)
    {
        const float magazine = static_cast<float>(std::max(weapon->magazineSize, 1));
        const float gone = crate->used + static_cast<float>(rounds) / magazine;
        loads = static_cast<int>(gone + 0.001f);
        crate->used = std::max(gone - static_cast<float>(loads), 0.0f);
        if ((1.0f - crate->used) * magazine < 0.99f)
        {
            ++loads;
            crate->used = 0.0f;
        }
    }
    m_world.DrawFromAmmoCrate(crateIndex, loads, m_interactions, m_scene);
    if (player == LocalPlayerId())
    {
        GiveAmmunition(crateIndex, rounds, gun);
    }
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::AmmoTaken;
        event.index = static_cast<uint16_t>(crateIndex);
        event.player = player;
        event.item = static_cast<uint16_t>(rounds);
        event.amount = static_cast<float>(loads);
        m_host.Broadcast(event);
    }
    PRED_LOG_INFO(Gameplay, "Player {} took {} {} rounds from crate {}", player, rounds, weapon->item, crateIndex);
    return true;
}

// The rounds themselves, once the host has decided
void PredationGame::GiveAmmunition(int crateIndex, int rounds, ItemId gun)
{
    const WeaponDefinition* definition = WeaponOf(gun);
    if (definition == nullptr)
    {
        return;
    }
    if (EquippedWeapon() == definition && m_ammoSlot != Inventory::kNoSlot && m_inventory.At(m_ammoSlot).item == gun)
    {
        m_weapon.reserve = std::min(m_weapon.reserve + rounds, definition->reserveOnPickup);
        // Its side filled first
        m_weapon.side = std::min(definition->sideRounds, m_weapon.reserve);
    }
    else
    {
        for (int slot = 0; slot < m_inventory.SlotCount(); ++slot)
        {
            const Inventory::Slot carried = m_inventory.At(slot);
            if (carried.item == gun && carried.reserve >= 0 && carried.reserve < definition->reserveOnPickup)
            {
                const int reserve = std::min(carried.reserve + rounds, definition->reserveOnPickup);
                m_inventory.SetSlotAmmo(slot, carried.rounds, reserve, std::min(definition->sideRounds, reserve));
                break;
            }
        }
    }
    if (const WorldObjects::AmmoCrate* crate = m_world.GetAmmoCrate(crateIndex); crate != nullptr)
    {
        if (const Transform* where = m_scene.GetTransform(crate->entity); where != nullptr)
        {
            PlaySound(m_sounds.pickup.Pick(), where->position, 0.55f, 0.85f);
        }
    }
}

void PredationGame::AddTracer(Tracer& tracer)
{
    AnchorTracer(tracer);
    m_tracers.push_back(tracer);
    if (m_shotsHeard.size() < 32)
    {
        m_shotsHeard.push_back({tracer.origin, tracer.to});
    }
    // Only seen to start on a client; the host's own do it by their brains
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const float off = IsAuthority() ? 1.0e9f : glm::distance(creature->Position(), tracer.origin);
        if (off < 45.0f)
        {
            creature->Start(tracer.origin, 0.4f * (1.0f - off / 45.0f));
        }
    }
}

void PredationGame::AnchorTracer(Tracer& tracer) const
{
    tracer.anchored = false;
    const PhysicsWorld& physics = m_app->GetPhysics();
    if (!tracer.hit || !tracer.body.IsValid() || !physics.IsValid(tracer.body) ||
        physics.MotionOf(tracer.body) == BodyMotion::Static)
    {
        return;
    }
    const Transform body = physics.GetTransform(tracer.body);
    const glm::quat inverse = glm::inverse(body.rotation);
    tracer.localTo = inverse * (tracer.to - body.position);
    tracer.localNormal = inverse * tracer.normal;
    tracer.anchored = true;
}

void PredationGame::PlaceBulletHole(const glm::vec3& at, const glm::vec3& normal, BodyHandle on)
{
    // Laid onto the surface it hit, wrapped round it
    if (m_bulletHoles.empty() || m_bulletHoleMeshes.size() != m_bulletHoles.size())
    {
        return;
    }

    // Into loose ground, only a little of it thrown out
    if (normal.y > 0.5f && PressBlow(at, 0.045f, 0.03f))
    {
        return;
    }

    const size_t slot = m_nextBulletHole;
    const Entity hole = m_bulletHoles[slot];
    m_nextBulletHole = (m_nextBulletHole + 1) % m_bulletHoles.size();

    Transform* transform = m_scene.GetTransform(hole);
    MeshRenderer* renderer = m_scene.GetMeshRenderer(hole);
    if (transform == nullptr || renderer == nullptr)
    {
        return;
    }

    // Turned to a different angle each time and sized a little differently
    const float spin = glm::two_pi<float>() * static_cast<float>(std::rand()) /
                       static_cast<float>(RAND_MAX);
    const float size = 0.85f + 0.3f * static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);

    PhysicsWorld& physics = m_app->GetPhysics();
    const BulletHolePlacement placed =
        ConformBulletHole(m_bulletHoleShape, physics, at, normal, spin, size);
    renderer->mesh = m_app->GetMeshes().Replace(m_bulletHoleMeshes[slot], placed.mesh);
    transform->position = placed.position;
    transform->rotation = placed.rotation;
    transform->scale = glm::vec3(1.0f);
    renderer->visible = renderer->mesh.IsValid();

    HoleAttachment& attachment = m_bulletHoleAttachments[slot];
    attachment = HoleAttachment{};
    if (on.IsValid() && physics.IsValid(on) && physics.MotionOf(on) != BodyMotion::Static)
    {
        const Transform body = physics.GetTransform(on);
        const glm::quat inverse = glm::inverse(body.rotation);
        attachment.body = on;
        attachment.localPosition = inverse * (transform->position - body.position);
        attachment.localRotation = inverse * transform->rotation;
    }
}

// Every hole that is stuck to something, moved to where that something is now
void PredationGame::FollowBulletHoles()
{
    const PhysicsWorld& physics = m_app->GetPhysics();
    for (size_t i = 0; i < m_bulletHoles.size() && i < m_bulletHoleAttachments.size(); ++i)
    {
        HoleAttachment& attachment = m_bulletHoleAttachments[i];
        if (!attachment.body.IsValid())
        {
            continue;
        }
        MeshRenderer* renderer = m_scene.GetMeshRenderer(m_bulletHoles[i]);
        Transform* transform = m_scene.GetTransform(m_bulletHoles[i]);
        if (renderer == nullptr || transform == nullptr || !renderer->visible)
        {
            continue;
        }
        // The thing it was on has been destroyed
        if (!physics.IsValid(attachment.body))
        {
            renderer->visible = false;
            attachment = HoleAttachment{};
            continue;
        }
        const Transform body = physics.GetTransform(attachment.body);
        transform->position = body.position + body.rotation * attachment.localPosition;
        transform->rotation = body.rotation * attachment.localRotation;
    }
}

// Every hole gone, for a new game
void PredationGame::ClearBulletHoles()
{
    ClearStains();
    for (const Entity hole : m_bulletHoles)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(hole))
        {
            renderer->visible = false;
        }
    }
    m_bulletHoleAttachments.assign(m_bulletHoles.size(), HoleAttachment{});
    m_nextBulletHole = 0;
}

} // namespace pred
