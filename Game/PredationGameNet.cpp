#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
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

// Playing together

namespace pred
{
bool PredationGame::PlayerPositionIfKnown(uint8_t player, glm::vec3& out) const
{
    if (player == LocalPlayerId())
    {
        out = m_player.State().position;
        return true;
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.id == player)
        {
            out = remote.position;
            return true;
        }
    }
    return false;
}

glm::vec3 PredationGame::PlayerPosition(uint8_t player) const
{
    glm::vec3 where{0.0f};
    return PlayerPositionIfKnown(player, where) ? where : m_player.State().position;
}

void PredationGame::ServeClientRequests()
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }

    for (const NetHost::InteractRequest& request : m_host.TakeInteractRequests())
    {
        // Going up to a device, or stepping away from it
        if (request.kind == static_cast<uint8_t>(InteractionKind::Device))
        {
            HoldDevice(request.index & 0x3Fu, request.player, (request.index & 0x40u) == 0u);
            continue;
        }
        // Every kind there is, up to the deploy button
        if (request.kind > static_cast<uint8_t>(InteractionKind::Deploy) && request.kind != static_cast<uint8_t>(InteractionKind::Lift) &&
            request.kind != static_cast<uint8_t>(InteractionKind::Seat) && request.kind != static_cast<uint8_t>(InteractionKind::Deposit) &&
            request.kind != static_cast<uint8_t>(InteractionKind::ShuttleDoor))
        {
            continue;
        }
        const auto kind = static_cast<InteractionKind>(request.kind);
        // A crate's asking carries what the weapon is short of over its index
        int index = request.index;
        if (kind == InteractionKind::AmmoCrate)
        {
            m_ammoAsked = index >> kAmmoCrateBits;
            m_ammoAskedFor = static_cast<ItemId>(request.item);
            index &= kAmmoCrateIndices - 1;
        }

        const glm::vec3 from = ReachesFrom(request.player);
        const auto within = [&](const Interactable& one)
        {
            const Transform* stands = m_scene.GetTransform(one.entity);
            if (stands == nullptr || !one.enabled)
            {
                return false;
            }
            const glm::vec3 at = stands->position + stands->rotation * one.focusOffset;
            return glm::distance(at, from) <= one.range + 1.0f && one.FacedFrom(at, from);
        };
        const Interactable* target = m_interactions.FindByPayload(kind, index, within);
        // What this machine offers its own player says nothing of theirs; these check for themselves
        const bool checksItself = kind == InteractionKind::Seat || kind == InteractionKind::Terminal || kind == InteractionKind::Launch;
        if (target == nullptr || (!target->enabled && !checksItself))
        {
            continue;
        }
        const Transform* transform = m_scene.GetTransform(target->entity);
        if (transform == nullptr)
        {
            continue;
        }
        const glm::vec3 focus = transform->position + transform->rotation * target->focusOffset;
        const bool ownSeat = kind == InteractionKind::Seat && SeatOf(request.player) == (request.index >= kChairs ? request.index : request.index % kSeats);
        const bool fromCabin = kind == InteractionKind::Launch && (index != 0 ? m_ship.Shuttle() : m_facility.Shuttle()).Aboard(PlayerPosition(request.player) + glm::vec3(0.0f, 1.0f, 0.0f));
        if (kind == InteractionKind::Launch && !fromCabin)
        {
            continue;
        }
        if (!ownSeat && !fromCabin && (glm::distance(focus, from) > target->range + 1.0f || !target->FacedFrom(focus, from)))
        {
            PRED_LOG_DEBUG(Network, "Player {} asked for something out of reach: {:.1f} m from it at {:.1f} {:.1f} {:.1f} (its reach {:.1f})", request.player,
                           glm::distance(focus, from), from.x, from.y, from.z, target->range);
            continue;
        }
        if (m_missionProps.DeviceOf(target->entity) != MissionProps::Device::None)
        {
            ShareReach(request.player, focus, m_missionProps.GripOf(target->entity));
        }
        PerformInteraction(kind, index, request.player);
    }

    // A shot's other pellets come with its number again
    int lastShooter = -1;
    uint32_t lastShot = 0;
    for (const NetHost::ShotRequest& request : m_host.TakeShotRequests())
    {
        const bool pellet = static_cast<int>(request.player) == lastShooter && request.shot.shotNumber == lastShot;
        lastShooter = request.player;
        lastShot = request.shot.shotNumber;
        // The client has already played the shot for itself
        const WeaponDefinition* definition = WeaponHeldBy(request.player);
        FireEvent shot;
        shot.origin = request.shot.origin;
        shot.direction = glm::normalize(request.shot.direction);
        shot.range = definition != nullptr ? definition->range : 60.0f;
        shot.damage = definition != nullptr ? definition->damage : 20.0f;
        shot.sequence = request.shot.shotNumber;

        const bool flame = definition != nullptr && definition->flame;
        ShotResult result = flame ? ResolveShot(m_app->GetPhysics(), shot) : ShotThroughGlass(shot, request.player);
        // Rewound to the moment this client says it was looking at
        ResolvePlayerHits(shot, request.player, result, m_host.PosesAt(request.shot.renderTick));
        AsClientSaw(request.shot, shot, result);
        if (flame)
        {
            result.surface = result.surface && !Living(result.body);
        }
        else
        {
            OnShotResolved(result, shot.origin, request.player);
        }

        WorldEventMessage event;
        event.kind = WorldEventKind::ShotFired;
        event.player = request.player;
        event.position = MuzzleOf(request.player, shot.origin, shot.direction);
        event.direction = result ? result.position : shot.origin + shot.direction * shot.range;
        event.flag = result.hit;
        event.flag2 = result.surface;
        event.amount = pellet ? 1.0f : 0.0f;
        m_host.Broadcast(event);
        if (flame)
        {
            FlamePuff(request.player, *definition, event.position, shot.origin, event.direction, result.surface, result.normal, result.body);
            continue;
        }

        Tracer tracer;
        tracer.from = event.position;
        tracer.origin = shot.origin;
        tracer.to = event.direction;
        tracer.hit = event.flag;
        tracer.surface = event.flag2;
        tracer.normal = SurfaceNormalAt(m_app->GetPhysics(), tracer.origin, tracer.to, &tracer.body);
        AddTracer(tracer);
        PlayImpact(tracer);
        if (pellet)
        {
            continue;
        }
        PlayGunshot(definition, event.position, false);
        QueueSound(0.4f, "Weapons/casing", PlayerPosition(request.player) + glm::vec3(0.0f, 0.05f, 0.0f), 0.4f);

        if (RemoteAvatar* avatar = AvatarFor(request.player))
        {
            avatar->weaponKick = 1.0f;
            avatar->weaponCycle = 0.0f;
        }
    }

    for (NetHost::DropRequest request : m_host.TakeDropRequests())
    {
        // Only what the host handed them, or what they said they had
        if (!m_host.TakeCarried(request.player, request.drop.item, request.drop.count))
        {
            if (!ToldToHave(request.player, static_cast<ItemId>(request.drop.item), request.drop.count))
            {
                PRED_LOG_WARN(Network, "Player {} tried to put down something they never picked up", request.player);
                continue;
            }
            m_host.SetCarried(request.player, request.drop.item, 0);
        }
        // Where they asked, but not through a wall from where they stand
        request.drop.position = ClearDropPoint(PlayerPosition(request.player) + glm::vec3(0.0f, 1.55f, 0.0f), request.drop.position);
        const int index = m_world.SpawnPickup(
            m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items,
            static_cast<ItemId>(request.drop.item), request.drop.count, request.drop.position,
            request.drop.velocity, LoadFromWire(request.drop.rounds),
            LoadFromWire(request.drop.reserve), -1, SideFromWire(request.drop.side));
        if (index < 0)
        {
            continue;
        }
        m_host.Broadcast(PickupSpawnedEvent(static_cast<uint16_t>(index), request.drop.item,
                                            request.drop.count, request.drop.rounds,
                                            request.drop.reserve, request.drop.position,
                                            request.drop.velocity, request.drop.side));
    }

    for (const NetHost::ItemUseRequest& request : m_host.TakeItemUses())
    {
        HandleItemUse(request.player, request.use);
    }

    m_host.SetVoiceEverywhere(CinematicFilmed() || m_screen != Screen::Playing || m_voiceLinked);

    for (const NetHost::LockerRequest& request : m_host.TakeLockerAsks())
    {
        ServeLocker(request.player, request.ask);
    }

    // The world's console commands, sent by a client (developer builds)
    for (const NetHost::CommandRequest& request : m_host.TakeCommands())
    {
#if PRED_DEV_TOOLS
        static const char* const kWorldCommands[] = {"spawn_creature", "grab_me", "creature_clear", "creature_climb", "site_weather", "site_storm"};
        const std::string name = request.line.substr(0, request.line.find(' '));
        if (std::find_if(std::begin(kWorldCommands), std::end(kWorldCommands), [&](const char* world) { return name == world; }) ==
            std::end(kWorldCommands))
        {
            PRED_LOG_WARN(Network, "Player {} asked to run '{}', which is not one of the world's commands", request.player, name);
            continue;
        }
        PRED_LOG_INFO(Network, "Running '{}' for player {}", request.line, request.player);
        m_commandFrom = request.player;
        m_app->GetConsole().Execute(request.line);
        m_commandFrom = 0xFF;
#else
        (void)request;
#endif
    }

    for (const uint8_t player : m_host.TakeJoined())
    {
        // The game's rules first
        SendRules(player);
        SendCampaign(player);
        // No seat kept for them from somebody before them with their number
        m_mission.aboard = static_cast<uint8_t>(m_mission.aboard & ~(1u << player));
        FreeSeatOf(player);
        // Put where everybody is now
        const glm::vec3 place = ArrivalFor(player);
        m_host.RespawnPlayer(player, place);
        WorldEventMessage event;
        event.kind = WorldEventKind::PlayerRespawned;
        event.player = player;
        event.position = place;
        m_host.SendTo(player, event);
        SendWorldToPlayer(player);
        BringBack(player);
    }

    for (const NetHost::Departure& departure : m_host.TakeDeparted())
    {
        for (const auto& [item, count] : KeepLeaver(departure))
        {
            const int index = m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(),
                                                  m_interactions, m_items, static_cast<ItemId>(item),
                                                  count, departure.position + glm::vec3(0.0f, 0.4f, 0.0f),
                                                  glm::vec3(0.0f));
            if (index < 0)
            {
                continue;
            }
            WorldEventMessage event;
            event.kind = WorldEventKind::PickupSpawned;
            event.index = static_cast<uint16_t>(index);
            event.item = item;
            event.other = static_cast<uint8_t>(count);
            event.position = departure.position + glm::vec3(0.0f, 0.4f, 0.0f);
            m_host.Broadcast(event);
        }
        ForgetPlayer(departure.player);
    }
}

void PredationGame::ForgetPlayer(uint8_t player)
{
    ReleaseGrip(player, "left the game");
    // Their seat in the shuttle, if they had one
    FreeSeatOf(player);
    // The map, if they were at it
    LeaveMap(player);
    m_crewKeys.erase(player);
    m_crewKits.erase(player);
    m_voiceMemory.Forget(player);
    std::erase(m_overheard, static_cast<int>(player));
    m_grabImmunity.erase(player);

    for (size_t i = 0; i < m_world.HidingSpots().size(); ++i)
    {
        WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(static_cast<int>(i));
        if (spot == nullptr || !spot->occupied || spot->occupant != player)
        {
            continue;
        }
        spot->occupied = false;
        spot->occupant = 0;
        m_world.SetDoorOpen(spot->doorIndex, true, m_interactions);
        m_interactions.SetVerb(spot->entity, "Hide");
        PRED_LOG_INFO(Gameplay, "Player {} left locker {} behind them", player, i);
        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::LockerUsed;
            event.index = static_cast<uint16_t>(i);
            event.player = player;
            event.flag = false;
            m_host.Broadcast(event);
        }
    }
}

bool PredationGame::OfTheSite(const WorldEventMessage& event) const
{
    switch (event.kind)
    {
    case WorldEventKind::DoorMoved:
    case WorldEventKind::DoorUnlocked:
    case WorldEventKind::PickupTaken:
    {
        // What lies loose aboard stays as the site is made
        const WorldObjects::Pickup* pickup = event.index >= WorldObjects::kLooseFrom ? m_world.GetPickup(event.index) : nullptr;
        return pickup == nullptr || !pickup->alive;
    }
    case WorldEventKind::PickupSpawned:
        return event.index < WorldObjects::kLooseFrom || !ShipMap::Aboard(event.position);
    case WorldEventKind::LockerUsed:
    case WorldEventKind::AmmoTaken:
    case WorldEventKind::ItemSpent:
    case WorldEventKind::Mission:
    case WorldEventKind::Lift:
    case WorldEventKind::Deposit:
    case WorldEventKind::Survey:
    case WorldEventKind::DeviceHeld:
    case WorldEventKind::WindowBroken:
    case WorldEventKind::IceCracked:
    case WorldEventKind::IceShot:
    case WorldEventKind::GasLit:
    case WorldEventKind::PowerCut:
        return true;
    default:
        return false;
    }
}

void PredationGame::SendWorldToPlayer(uint8_t player)
{
    FinishSite();
    // The campaign before anything
    SendCampaign(player);
    SendSiteChoices(player);
    SendSiteWeather(player);
    // Which facility first
    {
        WorldEventMessage facility;
        facility.kind = WorldEventKind::FacilityChanged;
        facility.item = m_facility.Seed();
        facility.amount = ComplicationBudget();
        facility.quiet = true;
        m_host.SendTo(player, facility);
    }
    // How the mission stands on it
    BroadcastMission(true, player);
    BroadcastSurvey(true, player);
    for (int device = 0; device < static_cast<int>(m_deviceUsers.size()); ++device)
    {
        if (m_deviceUsers[static_cast<size_t>(device)] != 0)
        {
            SendDeviceHolder(device, player);
        }
    }
    BroadcastTerminal(player);
    BroadcastSeats(player);
    BroadcastSuits(player);
    BroadcastShuttleDoors(0, player);
    BroadcastShuttleDoors(1, player);
    // How much is left in each deposit out on the site
    for (int deposit = 0; deposit < static_cast<int>(m_deposits.size()); ++deposit)
    {
        SendDeposit(deposit, player);
    }
    SendShipState(player);
    SendMapHolder(player);
    SendLiftsTo(player);
    SendWindowsTo(player);
    SendIceTo(player);
    SendGasTo(player);
    SendPowerTo(player);

    // Somebody who has just walked in has to be told what has already happened
    for (size_t i = 0; i < m_world.Doors().size(); ++i)
    {
        const WorldObjects::Door& door = m_world.Doors()[i];
        if (!door.IsOpen())
        {
            continue;
        }
        WorldEventMessage event;
        event.kind = WorldEventKind::DoorMoved;
        event.index = static_cast<uint16_t>(i);
        event.flag = true;
        event.quiet = true;
        m_host.SendTo(player, event);
    }

    // Every slot, in both directions
    for (size_t i = 0; i < std::min<size_t>(m_world.Pickups().size(), WorldObjects::kLooseFrom); ++i)
    {
        if (m_world.Pickups()[i].alive)
        {
            continue;
        }
        WorldEventMessage event;
        event.kind = WorldEventKind::PickupTaken;
        event.index = static_cast<uint16_t>(i);
        event.player = 0;
        event.quiet = true;
        m_host.SendTo(player, event);
    }

    for (size_t i = 0; i < m_world.Pickups().size(); ++i)
    {
        const WorldObjects::Pickup& pickup = m_world.Pickups()[i];
        if (!pickup.alive)
        {
            continue;
        }
        WorldEventMessage event;
        event.kind = WorldEventKind::PickupSpawned;
        event.index = static_cast<uint16_t>(i);
        event.item = static_cast<uint16_t>(pickup.item);
        event.other = static_cast<uint8_t>(pickup.count);
        event.rounds = LoadToWire(pickup.rounds);
        event.reserve = LoadToWire(pickup.reserve);
        event.side = SideToWire(pickup.side);
        event.position = m_app->GetPhysics().IsValid(pickup.body)
                             ? m_app->GetPhysics().GetTransform(pickup.body).position
                             : pickup.netPosition;
        event.quiet = true;
        m_host.SendTo(player, event);
    }

    for (size_t i = 0; i < m_world.HidingSpots().size(); ++i)
    {
        if (!m_world.HidingSpots()[i].occupied)
        {
            continue;
        }
        WorldEventMessage event;
        event.kind = WorldEventKind::LockerUsed;
        event.index = static_cast<uint16_t>(i);
        event.player = 0;
        event.flag = true;
        event.quiet = true;
        m_host.SendTo(player, event);
    }
    for (size_t i = 0; i < m_world.Doors().size(); ++i)
    {
        if (!m_world.Doors()[i].locked && !m_world.Doors()[i].IsOpen())
        {
            WorldEventMessage unlocked;
            unlocked.kind = WorldEventKind::DoorUnlocked;
            unlocked.index = static_cast<uint16_t>(i);
            unlocked.quiet = true;
            m_host.SendTo(player, unlocked);
        }
    }
    for (const BurningFlare& flare : m_burningFlares)
    {
        if (flare.burn > 0.0f)
        {
            WorldEventMessage burning;
            burning.kind = WorldEventKind::FlareThrown;
            burning.player = 0;
            burning.position = m_app->GetPhysics().GetTransform(flare.body).position + glm::vec3(0.0f, 0.1f, 0.0f);
            burning.amount = flare.burn;
            burning.quiet = true;
            m_host.SendTo(player, burning);
        }
    }
    for (const auto& [holder, left] : m_flareHeldBy)
    {
        WorldEventMessage lit;
        lit.kind = WorldEventKind::ItemUsed;
        lit.player = holder;
        lit.item = static_cast<uint16_t>(m_items.IdOf("flare"));
        lit.index = ItemUseMessage::Finish;
        lit.amount = left;
        lit.quiet = true;
        m_host.SendTo(player, lit);
    }
}

PredationGame::RemoteAvatar* PredationGame::AvatarFor(uint8_t id)
{
    for (auto& candidate : m_avatars)
    {
        if (candidate->id == id)
        {
            return candidate.get();
        }
    }
    return nullptr;
}

void PredationGame::ApplyWorldEvent(const WorldEventMessage& event)
{
    switch (event.kind)
    {
    case WorldEventKind::DoorMoved:
        m_world.SetDoorOpen(event.index, event.flag, m_interactions, event.quiet);
        if (const WorldObjects::Door* moved = m_world.GetDoor(event.index); moved != nullptr && moved->partner < 0 && !event.quiet)
        {
            PlaySound(m_sounds.door.Pick(), moved->hinge, 0.8f);
        }
        break;

    case WorldEventKind::PickupTaken:
    {
        // This is the host answering
        const WorldObjects::Pickup* pickup = m_world.GetPickup(event.index);
        if (pickup != nullptr && pickup->alive && event.player == LocalPlayerId())
        {
            const int stored = m_inventory.Add(m_items, pickup->item, pickup->count, pickup->rounds,
                                               pickup->reserve, pickup->side);
            if (stored < pickup->count)
            {
                // The bag filled between asking and being answered
                PRED_LOG_WARN(Gameplay, "Only had room for {} of {}", stored, pickup->count);
                DropIntoWorld(pickup->item, pickup->count - std::max(stored, 0), pickup->rounds, pickup->reserve, m_player.State().position + glm::vec3(0.0f, 0.8f, 0.0f),
                              glm::vec3(0.0f), pickup->side);
            }
        }
        if (!event.quiet)
        {
            PlaySound(m_sounds.pickup.Pick(), event.position, 0.6f, 1.0f, event.player != LocalPlayerId());
        }
        m_world.ConsumePickup(event.index, m_scene, m_app->GetPhysics(), m_interactions);
        break;
    }

    case WorldEventKind::LockerGave:
    {
        Inventory::Slot what;
        what.item = static_cast<ItemId>(event.item);
        what.count = event.other;
        what.rounds = LoadFromWire(event.rounds);
        what.reserve = LoadFromWire(event.reserve);
        what.side = SideFromWire(event.side);
        int slot = -1;
        if (event.flag && !m_lockerSlots.empty())
        {
            slot = m_lockerSlots.front();
            m_lockerSlots.erase(m_lockerSlots.begin());
        }
        if (what.count > 0)
        {
            PutOnBelt(what, slot);
        }
        else
        {
            PlayUiTick("UI/back", 0.5f, 0.8f);
        }
        break;
    }

    case WorldEventKind::PickupSpawned:
        // At the index the host chose
        m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items,
                            static_cast<ItemId>(event.item), static_cast<int>(event.other),
                            event.position, event.direction, LoadFromWire(event.rounds),
                            LoadFromWire(event.reserve), static_cast<int>(event.index), SideFromWire(event.side));
        if (glm::length(event.direction) < 0.01f)
        {
            LayAlongShelf(static_cast<int>(event.index));
        }
        for (size_t slot = 0; slot < m_missionProps.CrateSlots().size(); ++slot)
        {
            if (glm::distance(m_missionProps.CrateSlots()[slot].at, event.position) < 0.02f)
            {
                LieInCrate(static_cast<int>(event.index), slot);
            }
        }
        if (static_cast<ItemId>(event.item) == m_driveItem)
        {
            SettleDrive(static_cast<int>(event.index), event.position);
        }
        break;

    case WorldEventKind::LockerUsed:
        if (WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(event.index))
        {
            spot->occupied = event.flag;
            spot->occupant = event.flag ? event.player : 0;
            m_world.SetDoorOpen(spot->doorIndex, !event.flag, m_interactions);
            // Including when it is about us
            if (event.player == LocalPlayerId() && m_sessionMode != SessionMode::Host)
            {
                if (event.flag)
                {
                    EnterHidingSpot(static_cast<int>(event.index));
                }
                else if (m_hidingSpot == static_cast<int>(event.index))
                {
                    LeaveHidingSpot();
                }
            }
            if (!event.flag)
            {
                m_interactions.SetVerb(spot->entity, "Hide");
            }
        }
        break;

    case WorldEventKind::AmmoTaken:
        m_world.DrawFromAmmoCrate(event.index, static_cast<int>(std::lround(event.amount)), m_interactions, m_scene);
        if (event.player == LocalPlayerId())
        {
            GiveAmmunition(event.index, event.item, m_ammoWanted);
        }
        break;

    case WorldEventKind::ShotFired:
        if (event.player != LocalPlayerId())
        {
            // Somebody else's round
            Tracer tracer;
            tracer.from = event.position;
            tracer.origin = event.position;
            tracer.to = event.direction;
            tracer.hit = event.flag;
            tracer.surface = event.flag2;
            tracer.normal = SurfaceNormalAt(m_app->GetPhysics(), tracer.origin, tracer.to, &tracer.body);
            if (const WeaponDefinition* theirs = WeaponHeldBy(event.player); theirs != nullptr && theirs->flame)
            {
                FlamePuff(event.player, *theirs, tracer.from, tracer.origin, tracer.to, tracer.surface, tracer.normal, tracer.body);
                break;
            }
            AddTracer(tracer);
            PlayImpact(tracer);
            // A shot's other pellets make no sound of their own
            if (event.amount < 0.5f)
            {
                PlayGunshot(WeaponHeldBy(event.player), event.position, false);
                MuzzleSmoke(tracer.from, glm::normalize(tracer.to - tracer.from + glm::vec3(1.0e-5f)));
                QueueSound(0.4f, "Weapons/casing", PlayerPosition(event.player) + glm::vec3(0.0f, 0.05f, 0.0f), 0.4f);
            }

            // Their weapon kicks and flashes
            if (RemoteAvatar* avatar = AvatarFor(event.player))
            {
                avatar->weaponKick = 1.0f;
                avatar->weaponCycle = 0.0f;
            }
        }
        break;

    case WorldEventKind::PlayerDamaged:
        if (event.player == LocalPlayerId())
        {
            m_player.State().health = std::max(m_player.State().health - event.amount, 0.0f);
            PlaySound(m_sounds.hurt.Pick(), m_player.State().position, 0.8f, 1.0f, false);
        }
        else
        {
            PlayerSound(event.player, "Player/hurt", 0.8f);
        }
        break;

    case WorldEventKind::PlayerDied:
        if (event.player == LocalPlayerId())
        {
            m_player.State().health = 0.0f;
            m_player.State().alive = false;
            m_respawnTimer = event.amount;
            m_deadForGood = event.flag;
            m_deathImpulse = event.direction;
            PlaySound(m_sounds.death.Pick(), m_player.State().position, 1.0f, 1.0f, false);
        }
        else
        {
            PlayerSound(event.player, "Player/death", 1.0f);
            if (RemoteAvatar* avatar = AvatarFor(event.player))
            {
                avatar->deathPush = event.direction;
            }
        }
        break;

    case WorldEventKind::Lift:
        ApplyLiftEvent(event);
        break;

    case WorldEventKind::Rules:
        ApplyRules(event);
        break;

    case WorldEventKind::MapHeld:
        // Somebody else got to it first
        m_mapHolder = event.player;
        if (m_mapOpen && m_mapHolder == kNobody)
        {
            AskCampaign(CampaignAction::HoldMap, 1);
        }
        else if (m_mapOpen && m_mapHolder != LocalPlayerId())
        {
            m_mapDragButton = -1;
            PRED_LOG_INFO(Gameplay, "{} has the navigation map: watching", NameOfPlayer(m_mapHolder));
        }
        break;

    case WorldEventKind::DroneHit:
        OnDroneHitEvent(event);
        break;

    case WorldEventKind::EverybodyDown:
        m_everybodyDownFor = event.amount;
        break;

    case WorldEventKind::Deposit:
        ApplyDepositEvent(event);
        break;

    case WorldEventKind::Seats:
        ApplySeatsEvent(event);
        break;

    case WorldEventKind::ShuttleDoors:
        ApplyShuttleDoorsEvent(event);
        break;

    case WorldEventKind::WindowBroken:
        if (GlassAtOutpost() && event.index >= PaneCount() && !m_outpostInteriors.Done())
        {
            m_panesToBreak.push_back(event);
            break;
        }
        ShowWindowBroken(event.index, event.position, event.direction, event.quiet);
        break;

    case WorldEventKind::IceShot:
        AddShotIce({event.position.x, event.position.z}, event.amount * 0.5f);
        break;

    case WorldEventKind::IceCracked:
        if (std::vector<SiteMap::IcePlace>& places = m_facility.Ice(); event.index < places.size() && places[event.index].shown <= 0.0f)
        {
            places[event.index].ice.Strike({event.position.x, event.position.z});
        }
        ShowIce(event.index, event.amount, event.quiet);
        break;

    case WorldEventKind::GasLit:
        HearGas(event.index, event.amount, event.quiet);
        break;

    case WorldEventKind::PowerCut:
        ShowPowerCut(event.index, event.flag, event.quiet);
        break;

    case WorldEventKind::Suits:
        ApplySuitsEvent(event);
        break;

    case WorldEventKind::Terminal:
        ApplyTerminalEvent(event);
        break;

    case WorldEventKind::Mission:
        ApplyMissionEvent(event);
        break;

    case WorldEventKind::Survey:
        ApplySurveyEvent(event);
        break;

    case WorldEventKind::ItemSpent:
        if (event.player == LocalPlayerId())
        {
            RemoveOne(static_cast<ItemId>(event.item));
        }
        break;

    case WorldEventKind::Reached:
        if (event.player != LocalPlayerId())
        {
            ShowReach(event.player, event.position, static_cast<WorkGrip>(std::min<uint16_t>(event.item, static_cast<uint16_t>(WorkGrip::Point))));
        }
        break;

    case WorldEventKind::DeviceHeld:
        m_deviceUsers[event.index % m_deviceUsers.size()] = event.player;
        break;

    case WorldEventKind::GiantSound:
        if (const auto found = m_soundKeys.find(event.item); found != m_soundKeys.end())
        {
            PlayGiant(found->second, event.position, event.amount, event.direction.x);
            PRED_LOG_DEBUG(Audio, "The host's giant: {}", found->second);
        }
        break;

    case WorldEventKind::Cinematic:
        // The host has started one (or stopped it)
        if (!event.flag)
        {
            StopCinematic(true);
            break;
        }
        for (const auto& entry : m_cinematics)
        {
            if (SoundKey(entry.first) == event.item)
            {
                if (entry.first.starts_with("ship_new") && event.index < std::size(kShipKinds))
                {
                    // Which ship, should the campaign not have been read yet
                    m_campaign.ship = kShipKinds[event.index].id;
                    ApplyShipKind(m_campaign.ship);
                }
                StartCinematic(entry.first, event.amount, event.flag2);
                break;
            }
        }
        break;

    case WorldEventKind::CorpseCarried:
        // The body lying there is in that creature's jaws now
        if (Corpse* corpse = CorpseNear(event.position, 3.0f); corpse != nullptr)
        {
            corpse->carriedBy = event.index;
            for (const std::unique_ptr<Creature>& creature : m_creatures)
            {
                if (creature->NetId() == event.index)
                {
                    corpse->carryYaw = creature->Yaw();
                }
            }
        }
        break;

    case WorldEventKind::CorpseDropped:
        for (Corpse& corpse : m_corpses)
        {
            if (corpse.carriedBy == static_cast<int>(event.index))
            {
                corpse.carriedBy = -1;
                PlaceCorpse(corpse, event.position, 0.0f);
            }
        }
        break;

    case WorldEventKind::CorpseBitten:
        // The host's creature bit the body there
        if (Corpse* corpse = CorpseNear(event.position, 2.5f); corpse != nullptr)
        {
            MarkBite(*corpse, event.position);
            corpse->meat = event.amount;
        }
        break;

    case WorldEventKind::FacilityChanged:
        // The host has built another facility
        m_hostBudget = event.amount;
        m_hostBudgetSet = true;
        if (event.item != m_facility.Seed() || !event.quiet)
        {
            for (NetClient::Document& document : m_client.TakeDocuments())
            {
                ApplyDocument(document.kind, document.text);
            }
            ChangeFacility(event.item, !event.quiet);
        }
        break;

    case WorldEventKind::ItemUsed:
        OnItemUsedEvent(event);
        break;

    case WorldEventKind::FlareThrown:
        // Our own was put in the world the moment it left the hand
        if (event.player != LocalPlayerId() || event.quiet)
        {
            ThrowFlare(event.player, event.position, event.direction, event.amount, false);
            if (!event.quiet)
            {
                PlayerSound(event.player, "Items/flare_throw", 0.7f);
            }
        }
        break;

    case WorldEventKind::DoorUnlocked:
        if (WorldObjects::Door* door = m_world.GetDoor(event.index); door != nullptr)
        {
            door->locked = false;
            if (!event.quiet)
            {
                PlayNamed("Items/keycard_accept", door->hinge + glm::vec3(0.0f, 1.2f, 0.0f), 0.8f);
            }
        }
        break;

    case WorldEventKind::ShipState:
        if (static_cast<MapChoice>(event.index) != MapChoice::Ship)
        {
            FinishSite();
        }
        m_map = static_cast<MapChoice>(event.index);
        if (m_map == MapChoice::TestMap)
        {
            BuildModelYard();
        }
        m_shipOrbiting = event.item;
        m_shipReady = event.flag;
        m_shipTravel = event.flag2 ? std::max(event.amount, 0.01f) : 0.0f;
        m_shipTravelTotal = event.flag2 ? std::max(event.direction.x, m_shipTravel) : 0.0f;
        m_hostHazard = static_cast<int>(event.direction.z) & 7;
        m_launchAsked = (static_cast<int>(event.direction.z) & 8) != 0;
        // The orders as the host has them
        if (static_cast<OrderState>(event.other) != m_order || event.rounds != m_orderSite)
        {
            const OrderState was = m_order;
            m_order = static_cast<OrderState>(event.other);
            m_orderSite = event.rounds;
            PrepareBriefing(m_orderSite);
            if (m_order == OrderState::Briefing && was != OrderState::Briefing)
            {
                JumpBriefing(event.direction.y);
            }
        }
        // Another part of it picked
        else if (m_order == OrderState::Briefing && std::abs(event.direction.y - m_briefingAt) > 1.0f)
        {
            JumpBriefing(event.direction.y);
        }
        break;

    case WorldEventKind::PlayerRespawned:
        if (event.player == LocalPlayerId())
        {
            FinishSite();
            RespawnLocalPlayer(event.position);
            if (m_joinVeil < 0.0f)
            {
                // The line run out first
                m_joinVeil = -1.0e-3f;
            }
        }
        break;

    case WorldEventKind::Sound:
        HearSharedSound(event);
        break;

    case WorldEventKind::Count:
        break;
    }
}

void PredationGame::SendDynamicBodies()
{
    if (m_sessionMode != SessionMode::Host || m_host.ConnectedCount() == 0)
    {
        return;
    }

    // At the snapshot rate
    m_worldStateTimer += 1.0f / 60.0f;
    constexpr float kInterval = 1.0f / 30.0f;
    if (m_worldStateTimer < kInterval)
    {
        return;
    }
    m_worldStateTimer = std::fmod(m_worldStateTimer, kInterval);

    // Loose objects are sent as state
    WorldStateMessage state;
    PhysicsWorld& physics = m_app->GetPhysics();

    const std::vector<WorldObjects::Pickup>& pickups = m_world.Pickups();
    const auto send = [&](size_t i, bool moving)
    {
        const WorldObjects::Pickup& pickup = pickups[i];
        if (state.count >= kMaxDynamicBodies || !pickup.alive || !physics.IsValid(pickup.body) || physics.IsActive(pickup.body) != moving)
        {
            return;
        }
        const Transform transform = physics.GetTransform(pickup.body);
        DynamicBodyState& entry = state.bodies[state.count++];
        entry.id = static_cast<uint16_t>(i);
        entry.position = transform.position;
        entry.rotation = transform.rotation;
    };
    // What moves first, then the still ones a few at a time, each list taken up where it was left
    if (const size_t count = pickups.size(); count > 0)
    {
        size_t last = m_movingSentTo;
        for (size_t k = 0; k < count && state.count < kMaxDynamicBodies; ++k)
        {
            last = (m_movingSentTo + k) % count;
            send(last, true);
        }
        m_movingSentTo = (last + 1) % count;
        last = m_stillSentTo;
        for (size_t k = 0; k < count && state.count < kMaxDynamicBodies; ++k)
        {
            last = (m_stillSentTo + k) % count;
            send(last, false);
        }
        m_stillSentTo = (last + 1) % count;
    }

    m_host.SendWorldState(state);
    // The creatures go at the same rate, for the same reason
    SendCreatureState();
    SendLimps(kInterval);
}

void PredationGame::ApplyDynamicBodies(const WorldStateMessage& state)
{
    // Recorded, not applied
    for (uint8_t i = 0; i < state.count; ++i)
    {
        const DynamicBodyState& entry = state.bodies[i];
        m_world.SetNetworkState(entry.id, entry.position, entry.rotation);
    }
}

void PredationGame::UpdateHostLost()
{
    // The host has gone
    if (m_sessionMode != SessionMode::Client || !m_client.HostLost())
    {
        return;
    }
    PRED_LOG_INFO(Network, "The host left: back to the title");
    ReturnToTitle();
    m_titlePage = TitlePage::Browse;
    m_titleStatus = "The host left the game.";
}

std::string PredationGame::LobbyName() const
{
    if (m_lobbyName[0] != '\0')
    {
        return m_lobbyName;
    }
    return PlayerName() + "'s game";
}

bool PredationGame::LobbyServerConfigured() const
{
    return !LobbyServerAddress().empty() || !g_lobbyOverride.empty();
}

void PredationGame::StartBrowsing()
{
    if (!m_browser.Running() && !m_browser.Start() && m_titleStatus.empty())
    {
        m_titleStatus = m_browser.Message();
    }
}

void PredationGame::StopBrowsing()
{
    m_browser.Stop();
}

void PredationGame::UpdateDiscovery(float frameDeltaSeconds)
{
    m_browser.Tick(frameDeltaSeconds);

    // Said in the log when the list changes
    for (const LanLobby& lobby : m_browser.Lobbies())
    {
        const std::string where = lobby.address + ":" + std::to_string(lobby.port);
        if (std::find(m_seenOnLan.begin(), m_seenOnLan.end(), where) == m_seenOnLan.end())
        {
            m_seenOnLan.push_back(where);
            PRED_LOG_INFO(Network, "Found a game on this network: {} at {} ({}/{}, protocol {})",
                          lobby.name, where, lobby.players, lobby.maxPlayers, lobby.protocol);
        }
    }
    m_seenOnLan.erase(std::remove_if(m_seenOnLan.begin(), m_seenOnLan.end(),
                                     [this](const std::string& where)
                                     {
                                         for (const LanLobby& lobby : m_browser.Lobbies())
                                         {
                                             if (where == lobby.address + ":" +
                                                              std::to_string(lobby.port))
                                             {
                                                 return false;
                                             }
                                         }
                                         PRED_LOG_INFO(Network, "That game is gone: {}", where);
                                         return true;
                                     }),
                      m_seenOnLan.end());

    // The public list

    UpdateJoining(frameDeltaSeconds);

    const int players =
        1 + (m_sessionMode == SessionMode::Host ? static_cast<int>(m_host.ConnectedCount()) : 0);
    if (m_sessionMode == SessionMode::Host && m_lobby.GetRole() == LobbyClient::Role::Host)
    {
        m_lobby.SetStatus(static_cast<uint8_t>(std::min(players, 15)), m_host.Started(), LobbyName());
        // The router's outside address, once it has agreed to let people in
        if (!m_portsAnnounced && m_ports.Status() == PortMapper::State::Open)
        {
            m_portsAnnounced = true;
            LobbyEndpoint outside;
            if (!IsInsideAddress(m_ports.ExternalAddress()) &&
                LobbyEndpoint::Parse(m_ports.ExternalAddress(), static_cast<uint16_t>(m_hostPort), outside))
            {
                m_lobby.AddCandidate(outside);
            }
        }
        // The host's transport is polled by the session
        m_lobby.Poll(frameDeltaSeconds, m_host.GetTransport());
    }

    if (m_beacon.Running())
    {
        LanLobby mine;
        mine.name = LobbyName();
        mine.port = static_cast<uint16_t>(m_hostPort);
        mine.players = static_cast<uint8_t>(std::min(players, 15));
        mine.maxPlayers = kMaxPlayers;
        mine.started = m_sessionMode == SessionMode::Host && m_host.Started();
        mine.protocol = kProtocolVersion;
        m_beacon.Describe(mine);
        m_beacon.Tick(frameDeltaSeconds);
    }
}

void PredationGame::StartHosting()
{
    StopSession();
    StopBrowsing();
    NetHost::Config config;
    config.port = static_cast<uint16_t>(m_hostPort);
    config.name = PlayerName();
    auto transport = CreateUdpTransport();
    transport->SetConditions(m_simulatedConditions);
    if (!m_host.Start(std::move(transport), config, m_app->GetPhysics(), m_player.Config(),
                      m_spawnPoint))
    {
        m_titleStatus = "Could not open port " + std::to_string(m_hostPort) +
                        ". Something else on this machine is probably already using it.";
        return;
    }
    m_sessionMode = SessionMode::Host;
    m_host.SetStarted(false);

    if (LobbyServerConfigured())
    {
        m_lobby.Host(LobbySettings(), LobbyName(), kMaxPlayers,
                     static_cast<uint16_t>(m_hostPort));
    }
    // The router asked to let people straight in
    m_ports.Open(static_cast<uint16_t>(m_hostPort));
    m_portsAnnounced = false;

    m_inLobby = true;
    m_titleStatus.clear();
}

void PredationGame::StartTheGame()
{
    // Between frames, with the loading screen up for as long as it takes
    m_app->BetweenFrames(
        [this]
        {
            const LoadingPlace place = PlaceToLoad();
            if (m_campaignOpen)
            {
                place.Write(LastLoadingPlace());
            }
            m_app->SetLoadingPlace(place);
            m_app->StartLoading(!m_campaignOpen ? "world" : m_campaign.landed ? "campaign_landed" : "campaign_orbit");
            m_app->ShowLoading("Loading", 0.0f);
            StartTheGameNow();
            m_app->CarryLoadingOn();
        });
}

void PredationGame::StartTheGameNow()
{
    m_inLobby = false;
    if (m_sessionMode == SessionMode::Host)
    {
        // Everybody in the lobby goes in with the host
        m_host.SetStarted(true);
    }
    EnterWorld();
}

bool PredationGame::JoinAddress(const std::string& address, int port)
{
    if (address.empty())
    {
        m_titleStatus = "Nothing to join.";
        return false;
    }
    // A join by code has a transport already, and it has to be that one
    std::unique_ptr<Transport> transport = std::move(m_joinTransport);
    StopSession();
    if (transport == nullptr)
    {
        transport = CreateUdpTransport();
        transport->SetConditions(m_simulatedConditions);
    }

    NetClient::Config config;
    if (!m_client.Connect(std::move(transport), address, static_cast<uint16_t>(port), PlayerName(),
                          config, MyKey()))
    {
        m_titleStatus = "Could not reach " + address + ":" + std::to_string(port) +
                        ". Check they are still hosting and that their firewall is letting the "
                        "game through.";
        return false;
    }

    std::snprintf(m_joinAddress, sizeof(m_joinAddress), "%s", address.c_str());
    m_joinPort = port;
    cv_lastAddress.Set(m_joinAddress);
    cv_lastPort.Set(m_joinPort);
    m_sessionMode = SessionMode::Client;
    // A client predicts where it will be, never whether it is alive
    m_player.SetDecidesDamage(false);
    m_titleStatus.clear();
    StopBrowsing();
    return true;
}

bool PredationGame::JoinCode(uint32_t code)
{
    if (!LobbyServerConfigured())
    {
        m_titleStatus = "Codes need a lobby server, and none is set. Join by address instead, or set "
                        "the lobby server in Settings.";
        return false;
    }
    StopSession();
    StopBrowsing();
    m_joinTransport = CreateUdpTransport();
    m_joinTransport->SetConditions(m_simulatedConditions);
    if (!m_joinTransport->Open(0))
    {
        m_titleStatus = "Could not open a network port on this machine.";
        m_joinTransport.reset();
        return false;
    }
    m_lobby.Join(LobbySettings(), code, m_joinTransport->LocalPort());
    m_titleStatus.clear();
    return true;
}

void PredationGame::UpdateJoining(float frameDeltaSeconds)
{
    if (m_joinTransport == nullptr || m_lobby.GetRole() != LobbyClient::Role::Guest)
    {
        return;
    }
    // Nothing else polls this transport yet
    std::vector<NetPacket> none;
    m_joinTransport->Poll(frameDeltaSeconds, none);
    m_lobby.Poll(frameDeltaSeconds, m_joinTransport.get());
    if (m_lobby.Status() == LobbyClient::State::Reached)
    {
        // Through both routers
        const LobbyEndpoint host = m_lobby.Reached();
        JoinAddress(host.AddressText(), host.port);
    }
}

bool PredationGame::JoinTyped(const std::string& text)
{
    // One box, and the game works out which of the two it was handed
    uint32_t code = 0;
    if (EncodeLobbyCode(text, code))
    {
        return JoinCode(code);
    }

    // An address, then, with the port on the end of it if there is one
    std::string address = text;
    address.erase(0, address.find_first_not_of(" \t\r\n"));
    address.erase(address.find_last_not_of(" \t\r\n") + 1);
    int port = m_joinPort;
    if (const size_t colon = address.rfind(':'); colon != std::string::npos)
    {
        const int typed = std::atoi(address.c_str() + colon + 1);
        if (typed >= 1024 && typed <= 65535)
        {
            port = typed;
        }
        address = address.substr(0, colon);
    }
    if (address.empty())
    {
        m_titleStatus = "Nothing to join. Paste the code or address they sent you.";
        return false;
    }
    return JoinAddress(address, port);
}

void PredationGame::SendRules(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::Rules;
    event.flag = GetSettingBool("game.friendly_fire", true);
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::ApplyRules(const WorldEventMessage& event)
{
    // The host's, for as long as this is its game
    SetSetting("game.friendly_fire", event.flag ? "true" : "false");
}

std::string PredationGame::PlayerName() const
{
    // Trimmed and never empty
    std::string name = m_playerName;
    const size_t first = name.find_first_not_of(" \t");
    const size_t last = name.find_last_not_of(" \t");
    name = first == std::string::npos ? std::string() : name.substr(first, last - first + 1);
    return name.empty() ? std::string("operator") : name;
}

const std::vector<RemotePlayerView>& PredationGame::RemotePlayers() const
{
    static const std::vector<RemotePlayerView> kNone;
    switch (m_sessionMode)
    {
    case SessionMode::Host: return m_host.Remotes();
    case SessionMode::Client: return m_client.Remotes();
    case SessionMode::Offline: break;
    }
    return kNone;
}

void PredationGame::LeaveMap(uint8_t player)
{
    std::erase(m_mapAt, player);
    const uint8_t next = m_mapAt.empty() ? kNobody : m_mapAt.front();
    if (next != m_mapHolder)
    {
        m_mapHolder = next;
        SendMapHolder();
    }
}

void PredationGame::StopSession()
{
    FinishSite();
    m_mapHolder = kNobody;
    m_mapAt.clear();
    m_lobby.Close();
    m_joinTransport.reset();
    m_inLobby = false;
    if (m_sessionMode == SessionMode::Host)
    {
        m_host.Stop();
    }
    else if (m_sessionMode == SessionMode::Client)
    {
        m_client.Disconnect();
    }
    // Shut the door the router was asked to open
    m_ports.Close();

    m_beacon.Stop();
    for (auto& avatar : m_avatars)
    {
        avatar->body.Destroy(m_scene);
    }
    m_avatars.clear();
    m_sessionMode = SessionMode::Offline;
    m_player.SetDecidesDamage(true);
    m_networkTick = 0;
}

bool PredationGame::StepSession(const PlayerInput& input, float dt)
{
    ++m_networkTick;

    // What is in the local player's hands
    const ItemDefinition* held = m_items.Get(m_inventory.Selected().item);
    const uint8_t heldId = held != nullptr ? static_cast<uint8_t>(held->id) : 0;
    // A fraction of the reload
    const float reloadPlay = ReloadProgress();
    // During a reload, whether it began from empty
    const bool emptyNow = m_weapon.IsReloading() ? m_weapon.reloadFromEmpty
                                                 : (m_weapon.rounds <= 0 && EquippedWeapon() != nullptr);

    if (m_sessionMode == SessionMode::Host)
    {
        m_host.SetPlayerHeld(0, heldId, m_weapon.aim, m_weapon.IsReloading(), reloadPlay, emptyNow, static_cast<uint8_t>(std::clamp(m_weapon.side, 0, 7)));
        m_host.SetPlayerTorch(0, m_torchOn);

        // The host is a player too
        m_player.Step(input, dt);
        m_host.Tick(m_networkTick, m_player.State(), dt);
        ServeClientRequests();
        SendDynamicBodies();
        return true;
    }

    if (m_sessionMode == SessionMode::Client)
    {
        m_client.SetHeld(heldId, m_weapon.aim, m_weapon.IsReloading(), reloadPlay, emptyNow, static_cast<uint8_t>(std::clamp(m_weapon.side, 0, 7)));
        m_client.SetTorch(m_torchOn);

        m_client.Tick(input, m_player, dt);
        for (const WorldEventMessage& event : m_client.TakeWorldEvents())
        {
            if (SiteComing() && OfTheSite(event))
            {
                m_siteEvents.push_back(event);
                // The ship's own doors at once as well
                if (event.kind != WorldEventKind::DoorMoved || event.index >= m_facilityDoorsFirst)
                {
                    continue;
                }
            }
            ApplyWorldEvent(event);
        }
        if (m_client.HasWorldState())
        {
            ApplyDynamicBodies(m_client.LatestWorldState());
        }
        if (m_client.CreatureStatesReceived() != m_appliedCreatureStates)
        {
            m_appliedCreatureStates = m_client.CreatureStatesReceived();
            ApplyCreatureState(m_client.LatestCreatureState());
        }
        ApplyLimps();
        return true;
    }

    return false;
}

void PredationGame::SyncRemoteAvatars(float frameDeltaSeconds)
{
    const std::vector<RemotePlayerView>& remotes = RemotePlayers();

    // Anyone who has gone gets their body taken away
    for (size_t i = 0; i < m_avatars.size();)
    {
        const uint8_t id = m_avatars[i]->id;
        const bool present = std::any_of(remotes.begin(), remotes.end(),
                                         [&](const RemotePlayerView& view) { return view.id == id; });
        if (present)
        {
            ++i;
        }
        else
        {
            m_avatars[i]->body.Destroy(m_scene);
            m_avatars.erase(m_avatars.begin() + static_cast<ptrdiff_t>(i));
        }
    }

    const PlayerConfig& config = m_player.Config();
    for (const RemotePlayerView& remote : remotes)
    {
        RemoteAvatar* avatar = nullptr;
        for (auto& candidate : m_avatars)
        {
            if (candidate->id == remote.id)
            {
                avatar = candidate.get();
                break;
            }
        }
        if (avatar == nullptr)
        {
            auto fresh = std::make_unique<RemoteAvatar>();
            fresh->id = remote.id;
            fresh->body.SetTextureLibrary(m_app->GetTextures());
            fresh->body.Build(m_scene, m_app->GetMeshes(), config);
            fresh->body.SetWater(&m_swimWater);
            // Other people have heads
            fresh->body.Tuning().hideHead = false;
            fresh->view.eyeHeight = config.EyeHeightForStance(remote.stance);
            fresh->built = true;
            m_avatars.push_back(std::move(fresh));
            avatar = m_avatars.back().get();
        }

        // Only where they are and what they are doing crosses the wire
        if (!avatar->drawnValid || glm::distance(avatar->drawn, remote.position) > 2.0f)
        {
            avatar->drawn = remote.position;
            avatar->drawnValid = true;
        }
        else
        {
            const float blend = 1.0f - std::exp(-26.0f * frameDeltaSeconds);
            avatar->drawn = glm::mix(avatar->drawn, remote.position, blend);
        }

        {
            const float blend = 1.0f - std::exp(-26.0f * frameDeltaSeconds);
            if (!avatar->lookValid)
            {
                avatar->lookYaw = remote.yaw;
                avatar->lookPitch = remote.pitch;
                avatar->lookValid = true;
            }
            else
            {
                float delta = remote.yaw - avatar->lookYaw;
                while (delta > glm::pi<float>()) delta -= glm::two_pi<float>();
                while (delta < -glm::pi<float>()) delta += glm::two_pi<float>();
                avatar->lookYaw += delta * blend;
                avatar->lookPitch += (remote.pitch - avatar->lookPitch) * blend;
            }
        }

        avatar->state.position = avatar->drawn;
        avatar->state.velocity = remote.velocity;
        avatar->state.yaw = avatar->lookYaw;
        avatar->state.pitch = avatar->lookPitch;
        avatar->state.stance = remote.stance;
        avatar->state.desiredStance = remote.stance;
        avatar->state.leanAmount = remote.leanAmount;
        avatar->state.stridePhase = remote.stridePhase;
        avatar->state.health = remote.health;
        avatar->state.alive = remote.alive;
        avatar->state.grounded = remote.grounded;
        if (remote.mantling)
        {
            avatar->mantleEdge = remote.mantleEdge;
            avatar->mantlePhase = remote.mantlePhase;
        }
        else
        {
            avatar->mantlePhase = 1.0f;
        }
        avatar->state.mantling = remote.mantling;
        avatar->state.swimming = remote.swimming;
        avatar->state.jetting = remote.jetting;
        avatar->state.floating = remote.swimming && m_swimWater.weightless && m_swimWater.weightless(remote.position);
        // On a ladder
        const std::vector<Ladder>& ladders = m_ladders;
        avatar->state.climbing = remote.climbing && remote.ladder < ladders.size();
        if (avatar->state.climbing)
        {
            avatar->state.ladder = remote.ladder;
            avatar->state.ladderFoot = ladders[remote.ladder].foot;
            avatar->state.ladderOut = ladders[remote.ladder].out;
            avatar->state.ladderHeight = ladders[remote.ladder].height;
        }
        avatar->state.mantleDuration = 1.0f;
        avatar->state.mantleTime = avatar->mantlePhase;
        avatar->state.mantleEdge = avatar->mantleEdge;
        avatar->state.mantleFrom = avatar->drawn;
        avatar->state.mantleTo = avatar->drawn;

        // The eye eases towards the stance's height
        const float targetEye = remote.swimming ? config.swimEyeHeight : config.EyeHeightForStance(remote.stance);
        avatar->view.eyeHeight +=
            (targetEye - avatar->view.eyeHeight) *
            (1.0f - std::exp(-config.eyeTransitionSpeed * frameDeltaSeconds));

        avatar->view.renderPosition = avatar->drawn;
        avatar->view.eyePosition = avatar->drawn + glm::vec3(0.0f, avatar->view.eyeHeight, 0.0f);

        // Leaning moves the eye out sideways, and the body is anchored to the eye
        const glm::vec3 leanRight{std::cos(remote.yaw), 0.0f, std::sin(remote.yaw)};
        avatar->view.eyePosition += config.LeanEyeShift(remote.leanAmount, leanRight);
        avatar->hold.Update(remote.alive ? HeldPoseOf(remote.heldBy, avatar->drawn, remote.yaw) : std::nullopt, frameDeltaSeconds);
        avatar->view.eyePosition = avatar->hold.Eye(avatar->view.eyePosition);
        avatar->body.SetHeldBy(avatar->hold.Held() ? std::optional(avatar->hold.Pose()) : std::nullopt);
        // Their torch, which only the wire can say
        avatar->torchOn = remote.torchOn;
        avatar->view.yaw = remote.yaw;
        avatar->view.pitch = remote.pitch;
        avatar->view.leanRoll = glm::radians(config.leanAngleDegrees) * remote.leanAmount;

        // Put in their hands what the snapshot says they are holding, once what they had is put away
        bool stowing = false;
        const auto stowSeconds = [&](float seconds) { return remote.mantling || remote.climbing ? std::min(seconds, kClimbStowSeconds) : seconds; };
        if (const ItemDefinition* had = avatar->heldItem != remote.heldItem && remote.alive ? m_items.Get(static_cast<ItemId>(avatar->heldItem)) : nullptr;
            had != nullptr && !had->stow.motion.empty() && !m_remoteUses.contains(remote.id))
        {
            // Let go of, it is on the floor already
            const std::vector<WorldObjects::Pickup>& pickups = m_world.Pickups();
            const bool dropped = avatar->itemStow >= 1.0f && std::any_of(pickups.begin(), pickups.end(), [&](const WorldObjects::Pickup& pickup)
            {
                const Transform* at = pickup.alive && pickup.item == had->id ? m_scene.GetTransform(pickup.entity) : nullptr;
                return at != nullptr && glm::distance(at->position, remote.position) < 2.5f;
            });
            avatar->itemStow = dropped ? 0.0f : std::max(avatar->itemStow - frameDeltaSeconds / stowSeconds(had->stow.seconds), 0.0f);
            stowing = avatar->itemStow > 0.0f;
        }
        bool holstering = false;
        if (avatar->heldItem != remote.heldItem && remote.alive && avatar->body.HasWeapon())
        {
            avatar->weaponHolster = std::max(avatar->weaponHolster - frameDeltaSeconds / stowSeconds(std::max(avatar->body.WeaponClipSeconds("unequip"), 0.2f)), 0.0f);
            holstering = avatar->weaponHolster > 0.0f;
            stowing = stowing || holstering;
        }
        if (!stowing && avatar->heldItem != remote.heldItem)
        {
            avatar->itemStow = 1.0f;
            avatar->itemDraw = 0.0f;
            avatar->heldItem = remote.heldItem;
            const ItemDefinition* item = m_items.Get(static_cast<ItemId>(remote.heldItem));
            const WeaponDefinition* weapon =
                item != nullptr ? m_weaponData.Get(m_weaponData.ForItem(item->key)) : nullptr;

            avatar->body.SetWeapon(m_scene, m_app->GetMeshes(), weapon);
            if (weapon == nullptr && item != nullptr)
            {
                avatar->body.SetHeldItem(m_scene, m_app->GetMeshes(), item->key,
                                         ItemParts(*item, nullptr, nullptr));
                avatar->body.SetHeldItemHold(item->Hold());
            }
            else
            {
                avatar->body.ClearHeldItem(m_scene);
            }
            // Brought up rather than appearing already shouldered
            avatar->weaponDraw = 0.0f;
        }

        avatar->itemStow = stowing ? avatar->itemStow : 1.0f;
        avatar->weaponHolster = holstering ? avatar->weaponHolster : 1.0f;
        UpdateRemoteItemUse(*avatar, remote.id, frameDeltaSeconds);
        avatar->weaponKick = std::max(avatar->weaponKick - frameDeltaSeconds * 7.0f, 0.0f);
        const WeaponDefinition* held = WeaponHeldBy(remote.id);
        if (held != nullptr)
        {
            avatar->weaponCycle = std::min(avatar->weaponCycle + frameDeltaSeconds * held->roundsPerMinute / 60.0f, 1.0f);
        }
        const float drawSeconds = avatar->body.WeaponClipSeconds("equip");
        avatar->weaponDraw = std::min(avatar->weaponDraw + frameDeltaSeconds / (drawSeconds > 0.05f ? drawSeconds : 0.31f), 1.0f);

        PlayerBody::WeaponPose weaponPose;
        weaponPose.aim = remote.aim;
        weaponPose.reloading = remote.reloading;
        weaponPose.reload = remote.reloadProgress;
        weaponPose.reloadEmpty = remote.reloadEmpty;
        weaponPose.side = remote.side;
        weaponPose.singly = held != nullptr && held->loadSingly;
        weaponPose.magazine = held != nullptr ? held->magazineSize : 1;
        weaponPose.rounds = weaponPose.magazine;
        weaponPose.emptyHold = !remote.reloading && remote.reloadEmpty;
        weaponPose.kick = avatar->weaponKick;
        weaponPose.cycle = avatar->weaponCycle;
        weaponPose.draw = avatar->weaponDraw;
        weaponPose.holster = avatar->weaponHolster;
        avatar->body.SetWeaponPose(weaponPose);

        // Somebody else going down collapses the same way
        if (!remote.alive && !avatar->collapsed)
        {
            avatar->body.Collapse(avatar->deathPush);
            avatar->collapsed = true;
            m_fellInSite[remote.id] = m_siteEpoch;
        }
        else if (remote.alive && avatar->collapsed)
        {
            LeaveCorpse(avatar->body, remote.id);
            avatar->body.Revive();
            CleanPerson(avatar->id);
            avatar->collapsed = false;
        }

        // Spectating puts the camera in their head
        avatar->body.Tuning().hideHead = !m_player.State().alive &&
                                         m_cameraMode == CameraMode::FirstPerson &&
                                         static_cast<int>(avatar->id) == m_spectating;

        avatar->body.SetSuitPrint(m_scene, remote.name, remote.id + 1);
        DressBody(avatar->body, remote.id);
        avatar->body.SetLampLit(m_scene, avatar->torchOn && remote.alive);
        avatar->body.Update(m_scene, avatar->state, avatar->view, config, m_app->GetPhysics(),
                            frameDeltaSeconds);
        TakeThrownMagazines(avatar->body);
    }
}

void PredationGame::DrawNetworkPanel()
{
    ImGui::Text("Session: %s", SessionModeName(m_sessionMode));

    Transport* transport = m_sessionMode == SessionMode::Host     ? m_host.GetTransport()
                           : m_sessionMode == SessionMode::Client ? m_client.GetTransport()
                                                                  : nullptr;

    if (m_sessionMode == SessionMode::Offline)
    {
        ImGui::TextWrapped("Single player. Use net_host in the console to open a game, or net_join "
                           "<address> to enter one.");
    }
    else if (m_sessionMode == SessionMode::Host)
    {
        ImGui::Text("Clients: %d of %d", static_cast<int>(m_host.ConnectedCount()), kMaxPlayers - 1);
        ImGui::Text("Starved ticks: %u", m_host.StarvedTicks());
        ImGui::SetItemTooltip("A starved tick is one where a client's input had not arrived and the "
                              "host repeated the last one.");
    }
    else
    {
        ImGui::Text("%s", m_client.Connected() ? "Connected" : "Joining");
        ImGui::Text("Player %u, tick %u", m_client.PlayerId(), m_client.Sequence());
        ImGui::Text("Corrections: %u", m_client.CorrectionCount());
        const ReconciliationResult& last = m_client.LastReconciliation();
        ImGui::Text("Last error: %.3f m over %u replayed ticks", static_cast<double>(last.errorDistance),
                    last.replayedTicks);
        ImGui::Text("Hidden offset: %.3f m", static_cast<double>(glm::length(m_client.VisualOffset())));
    }

    if (transport != nullptr)
    {
        const NetStats& stats = transport->Stats();
        ImGui::Separator();
        ImGui::Text("Sent %llu packets, %llu bytes", static_cast<unsigned long long>(stats.packetsSent),
                    static_cast<unsigned long long>(stats.bytesSent));
        ImGui::Text("Received %llu packets, %llu bytes",
                    static_cast<unsigned long long>(stats.packetsReceived),
                    static_cast<unsigned long long>(stats.bytesReceived));
        ImGui::Text("Dropped %llu", static_cast<unsigned long long>(stats.packetsDropped));

        ImGui::Separator();
        ImGui::TextUnformatted("Simulated conditions");
        bool changed = ImGui::SliderFloat("Latency ms", &m_simulatedConditions.latencyMs, 0.0f, 300.0f);
        changed |= ImGui::SliderFloat("Jitter ms", &m_simulatedConditions.jitterMs, 0.0f, 150.0f);
        changed |= ImGui::SliderFloat("Loss %", &m_simulatedConditions.lossPercent, 0.0f, 50.0f);
        if (changed)
        {
            transport->SetConditions(m_simulatedConditions);
        }
    }

    ImGui::Separator();
    ImGui::Text("Other players: %d", static_cast<int>(RemotePlayers().size()));
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        ImGui::Text("  %u %s  %.1f %.1f %.1f  %s", remote.id, remote.name.c_str(),
                    static_cast<double>(remote.position.x), static_cast<double>(remote.position.y),
                    static_cast<double>(remote.position.z), PlayerStanceName(remote.stance));
    }
}

bool PredationGame::ForwardToHost(const std::vector<std::string>& args)
{
    if (m_sessionMode != SessionMode::Client || args.empty())
    {
        return false;
    }
    std::string line;
    for (const std::string& arg : args)
    {
        line += (line.empty() ? "" : " ") + arg;
    }
    m_client.SendCommand(line);
    m_app->GetConsole().Print("Asked the host to run: " + line);
    return true;
}

uint8_t PredationGame::CommandPlayer() const
{
    return m_commandFrom != 0xFF ? m_commandFrom : LocalPlayerId();
}

glm::vec3 PredationGame::CommandPosition() const
{
    return m_commandFrom != 0xFF ? PlayerPosition(m_commandFrom) : m_player.State().position;
}

glm::vec3 PredationGame::CommandForward() const
{
    if (m_commandFrom != 0xFF)
    {
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id == m_commandFrom)
            {
                return {std::sin(remote.yaw) * std::cos(remote.pitch), std::sin(remote.pitch), -std::cos(remote.yaw) * std::cos(remote.pitch)};
            }
        }
    }
    return m_player.View().Forward();
}

void PredationGame::DrawConnectionReadout()
{
    if (m_sessionMode == SessionMode::Offline)
    {
        return;
    }
    // Under the frame counter, top right
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 8.0f, 84.0f),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.65f);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs |
                                       ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##connection", nullptr, flags))
    {
        if (m_sessionMode == SessionMode::Client)
        {
            ImGui::Text("Ping %u ms", static_cast<unsigned>(m_client.PingMs()));
        }
        else
        {
            // The host has no ping of its own
            const int players = 1 + static_cast<int>(m_host.ConnectedCount());
            ImGui::Text("Hosting, %d player%s", players, players == 1 ? "" : "s");
            for (const RemotePlayerView& remote : m_host.Remotes())
            {
                if (remote.id != 0)
                {
                    ImGui::Text("%s  %u ms", remote.name.c_str(), static_cast<unsigned>(remote.pingMs));
                }
            }
        }
    }
    ImGui::End();
}

} // namespace pred
