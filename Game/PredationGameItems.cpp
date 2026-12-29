// Using what is in your hand

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
CVar<float> cv_torchMinutes{"game.torch_minutes", 8.0f, "How many minutes a full torch cell lasts"};
// How far in front of you somebody can be and still be the one a medical kit is used on
constexpr float kHealReach = 2.2f;
constexpr float kDoorReach = 2.6f;
constexpr size_t kMostFlares = 12;
const glm::vec3 kFlareGlow{2.4f, 0.32f, 0.12f};
// The rest of it, lit by its own fire while it is held
const glm::vec3 kFlareHeld{0.22f, 0.04f, 0.015f};
// How far through striking it the fire catches
constexpr float kFlareCatches = 0.68f;

// The radio on its way up to the helmet, its key held in once it is there
ItemPose RadioRaised(float raised)
{
    ItemPose pose;
    pose.offset = glm::vec3(-0.08f, 0.01f, -0.12f) * raised;
    pose.turn = glm::vec3(18.0f, -18.0f, 0.0f) * raised;
    pose.pieces.push_back({"key", glm::vec3(0.003f * glm::smoothstep(0.75f, 1.0f, raised), 0.0f, 0.0f), glm::vec3(0.0f), true});
    static const char kTalking = 0;
    pose.move = raised > 0.0f ? &kTalking : nullptr;
    return pose;
}

float Unit()
{
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}

} // namespace

// Your own hands

ItemPose PredationGame::WithRadio(ItemPose pose) const
{
    const ItemPose raised = RadioRaised(glm::smoothstep(0.0f, 1.0f, m_radioRaise));
    pose.offset += raised.offset;
    pose.turn += raised.turn;
    pose.pieces.insert(pose.pieces.end(), raised.pieces.begin(), raised.pieces.end());
    const auto knob = std::find_if(pose.pieces.begin(), pose.pieces.end(), [](const ItemPose::Piece& piece) { return piece.name == "knob"; });
    if (knob != pose.pieces.end())
    {
        knob->turn.y += m_radioKnob;
    }
    else
    {
        pose.pieces.push_back({"knob", glm::vec3(0.0f), glm::vec3(0.0f, m_radioKnob, 0.0f), true});
    }
    return pose;
}

float PredationGame::TorchStrength() const
{
    // Out while its cell is changed, and catching as the fresh one goes home
    if (const ItemDefinition* item = m_itemUse.active ? m_items.Get(m_itemUse.item) : nullptr; item != nullptr && item->use.kind == ItemUseKind::Recharge)
    {
        const float through = m_itemUse.time / std::max(m_itemUse.seconds, 0.05f);
        if (through > 0.84f)
        {
            return through < 0.88f || (through > 0.9f && through < 0.92f) ? 0.35f : 1.0f;
        }
        if (through > 0.3f)
        {
            return 0.0f;
        }
    }
    // Full until the last fifth of the cell, then fading
    if (m_torchCharge > 0.2f)
    {
        return 1.0f;
    }
    // Flat, the second cell of the suit's last lamp
    if (m_torchCharge <= 0.0f)
    {
        return LampGlows() ? 0.12f : 0.0f;
    }
    float strength = 0.3f + 0.7f * (m_torchCharge / 0.2f);
    if (m_torchCharge < 0.07f)
    {
        const float t = static_cast<float>(m_time);
        const float stutter = std::sin(t * 23.0f) * std::sin(t * 7.3f + 1.0f);
        strength *= stutter > 0.55f ? 0.2f : 1.0f;
    }
    return strength;
}

void PredationGame::UpdateItemUse(float dt)
{
    const bool alive = m_player.State().alive && m_screen == Screen::Playing;

    if (m_torchOn && alive)
    {
        // Longer with each cell canister fitted to the suit's pack
        constexpr float kLasts[] = {1.0f, 1.25f, 1.6f, 2.0f};
        const float lasts = cv_torchMinutes.Get() * 60.0f * kLasts[std::clamp(m_campaignOpen ? m_campaign.Upgrade("lamp") : 0, 0, 3)] * SuitFitOf(LocalPlayerId())[SuitFit::LampCell];
        m_torchCharge = std::max(m_torchCharge - dt / std::max(lasts, 1.0f), 0.0f);
        if (m_torchCharge <= 0.0f && !LampGlows())
        {
            m_torchOn = false;
            PlayNamed("Player/torch_off", m_player.State().position, 0.45f, 0.8f, false);
            m_app->GetConsole().Print("The flashlight has gone out. It needs a fresh battery.");
        }
    }

    const ItemDefinition* held = m_heldItem != kInvalidItem ? m_items.Get(m_heldItem) : nullptr;

    // A struck flare burns down in the hand
    if (m_flareBurn > 0.0f)
    {
        m_flareBurn -= dt;
        const bool stillHeld = held != nullptr && held->use.kind == ItemUseKind::Flare && alive;
        if (!stillHeld || m_flareBurn <= 0.0f)
        {
            if (m_flareBurn > 0.0f)
            {
                const glm::vec3 feet = m_player.State().position + glm::vec3(0.0f, 0.3f, 0.0f);
                ItemUseMessage drop;
                drop.phase = ItemUseMessage::Throw;
                drop.item = static_cast<uint16_t>(m_items.IdOf("flare"));
                drop.position = feet;
                drop.velocity = glm::vec3(0.0f, -0.5f, 0.0f);
                if (m_sessionMode == SessionMode::Client)
                {
                    m_client.SendItemUse(drop);
                }
                else
                {
                    ThrowFlare(LocalPlayerId(), feet, drop.velocity, m_flareBurn, true);
                }
            }
            m_flareBurn = 0.0f;
            m_flareHeldBy.erase(LocalPlayerId());
            // Burnt out or let go of, it is gone from the bag either way
            const int from = m_flareSlot >= 0 ? m_flareSlot : m_inventory.SelectedSlot();
            const ItemId flare = m_items.IdOf("flare");
            if (from >= 0 && !m_inventory.At(from).IsEmpty() && m_inventory.At(from).item == flare)
            {
                m_inventory.RemoveFromSlot(from, 1);
            }
            m_flareSlot = -1;
        }
    }
    // A device's glow is its screen's, which UpdateDevices sets
    if (held == nullptr || held->device.empty())
    {
        m_body.SetHeldItemGlow(m_scene, FlareLit() ? kFlareHeld * (0.8f + 0.2f * Unit())
                                                          : (held != nullptr ? held->color * held->emissive : glm::vec3(0.0f)));
    }

    // Spitting in the hand
    if (FlareLit() && Unit() < dt * 30.0f)
    {
        const Transform& flare = m_body.HeldItemPlace();
        const glm::vec3 out = flare.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        Burst(flare.position + out * 0.11f, out, 2, Particles::FlareSparks());
        if (std::rand() % 4 == 0)
        {
            Burst(flare.position + out * 0.16f, {0.0f, 1.0f, 0.0f}, 1, Particles::FlareSmoke());
        }
    }

    // The radio, brought up to the helmet while it is talked into and kept there between words
    m_radioTalked = TalkingOnRadio() ? (m_voiceSending ? 0.7f : std::max(m_radioTalked - dt, 0.0f)) : 0.0f;
    m_radioRaise += std::clamp((m_radioTalked > 0.0f && !m_itemUse.active ? 1.0f : 0.0f) - m_radioRaise, -dt / 0.4f, dt / 0.35f);
    m_radioKnob += std::clamp(static_cast<float>(m_radioChannel - 1) * 45.0f - m_radioKnob, -dt * 520.0f, dt * 520.0f);

    if (m_itemUse.active)
    {
        const ItemDefinition* item = m_items.Get(m_itemUse.item);
        // Anything else in the hand, or nobody left to hold it
        if (item == nullptr || m_heldItem != m_itemUse.item || !alive || m_hidingSpot >= 0)
        {
            StopItemUse();
            return;
        }
        const float before = m_itemUse.time / std::max(m_itemUse.seconds, 0.05f);
        m_itemUse.time += dt;
        const float t = m_itemUse.time / std::max(m_itemUse.seconds, 0.05f);
        ItemPose used = PoseOf(item->use, m_itemUse.second, t);
        used.onOther = m_itemUse.target != 0xFF;
        m_body.SetHeldItemPose(item->use.kind == ItemUseKind::Tune ? WithRadio(used) : used);
        if (!m_itemUse.second)
        {
            const glm::vec3 push = PlayCues(item->use, before, t, m_body.HeldItemOrigin(), 0.6f);
            m_viewMotion.Punch(push);
            if (item->use.kind == ItemUseKind::Tune && push != glm::vec3(0.0f))
            {
                // At the click of its knob
                m_radioChannel = (m_radioChannel - 1 + m_radioStep + kRadioChannels) % kRadioChannels + 1;
            }
        }
        // A flare leaves the hand partway through the throw
        if (item->use.kind == ItemUseKind::Flare && m_itemUse.second && !m_itemUse.released && t >= 0.6f)
        {
            m_itemUse.released = true;
            m_viewMotion.Punch({-0.5f, 0.0f, -0.2f});
            const PlayerView& view = m_player.View();
            const glm::vec3 from = m_body.HeldItemOrigin();
            const glm::vec3 velocity = view.Forward() * 11.0f + glm::vec3(0.0f, 2.5f, 0.0f) + m_player.State().velocity * 0.6f;
            const float burn = std::max(m_flareBurn, 1.0f);
            m_flareBurn = 0.0f;
            if (m_sessionMode == SessionMode::Client)
            {
                ItemUseMessage thrown;
                thrown.phase = ItemUseMessage::Throw;
                thrown.item = static_cast<uint16_t>(item->id);
                thrown.position = from;
                thrown.velocity = velocity;
                m_client.SendItemUse(thrown);
                // Seen leaving the hand here, at once
                ThrowFlare(LocalPlayerId(), from, velocity, burn, false);
            }
            else
            {
                ThrowFlare(LocalPlayerId(), from, velocity, burn, true);
            }
            PlayNamed(item->use.secondSound, from, 0.8f);
        }
        if (t >= 1.0f)
        {
            FinishItemUse();
        }
        return;
    }

    const auto posed = [&](const ItemPose& pose) { return held != nullptr && held->use.kind == ItemUseKind::Tune ? WithRadio(pose) : pose; };
    if (held != nullptr && m_holdUse >= 0.0f)
    {
        m_body.SetHeldItemPose(PoseOf(held->use, false, m_holdUse));
    }
    else if (held != nullptr && m_itemStow < 1.0f)
    {
        m_body.SetHeldItemPose(posed(PoseOf(held->stow, false, 1.0f - m_itemStow)));
    }
    else if (held != nullptr && m_itemDraw < 1.0f)
    {
        const float before = m_itemDraw;
        m_itemDraw = held->draw.motion.empty() ? 1.0f : std::min(m_itemDraw + dt / held->draw.seconds, 1.0f);
        m_radioRaise = 0.0f;
        m_body.SetHeldItemPose(posed(PoseOf(held->draw, false, m_itemDraw)));
        m_viewMotion.Punch(PlayCues(held->draw, before, m_itemDraw, m_body.HeldItemOrigin(), 0.35f));
    }
    else
    {
        m_body.SetHeldItemPose(m_flareBurn > 0.0f && held != nullptr ? PoseOf(held->use, false, 1.0f) : posed(ItemPose{}));
    }
    // Near enough out to go straight on into being used
    const bool ready = m_itemDraw >= 0.85f && m_itemStow >= 1.0f;
    // The radio's knob goes either way
    const bool back = held != nullptr && held->use.kind == ItemUseKind::Tune && m_app->GetInput().WasActionPressed("aim");
    const bool pressed = (back || m_app->GetInput().WasActionPressed("fire")) && !m_clickSpent && !m_paused && !m_inventoryOpen && !LockerOpen() &&
                         !ImGui::GetIO().WantCaptureMouse && !m_app->IsConsoleOpen() && !CinematicHoldsPlayers();
    if (pressed)
    {
        m_radioStep = back ? -1 : 1;
        m_useAsked = 0.6f;
    }
    m_useAsked = m_itemStow < 1.0f ? 0.0f : std::max(m_useAsked - dt, 0.0f);
    if ((pressed || m_useAsked > 0.0f) && ready && alive && held != nullptr && held->use.kind != ItemUseKind::None && !m_weapon.HasWeapon() &&
        m_hidingSpot < 0 && !m_body.ArmsAreClimbing())
    {
        m_useAsked = 0.0f;
        StartItemUse(*held);
        if (m_itemUse.active)
        {
            m_itemDraw = 1.0f;
        }
    }
}

glm::vec3 PredationGame::PlayCues(const ItemUse& motion, float before, float now, const glm::vec3& at, float gain)
{
    glm::vec3 push{0.0f};
    for (const ItemUse::Cue& cue : motion.cues)
    {
        if (cue.at > before && cue.at <= now)
        {
            if (!cue.sound.empty())
            {
                PlayNamed(cue.sound, at, gain);
            }
            push += cue.push;
        }
    }
    return push;
}

void PredationGame::StartItemUse(const ItemDefinition& item)
{
    ItemUseState use;
    use.item = item.id;
    use.seconds = item.use.seconds;
    const PlayerView& view = m_player.View();
    switch (item.use.kind)
    {
    case ItemUseKind::Heal:
    {
        // On whoever is right in front of you, close enough to reach
        float best = kHealReach;
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            const glm::vec3 chest = remote.position + glm::vec3(0.0f, 1.1f, 0.0f);
            const glm::vec3 toward = chest - view.eyePosition;
            const float distance = glm::length(toward);
            // Only somebody who actually needs it
            if (!remote.alive || remote.health >= PlayerState::kMaxHealth - 0.5f || distance > best || distance < 1e-3f ||
                glm::dot(toward / distance, view.Forward()) < 0.75f)
            {
                continue;
            }
            best = distance;
            use.target = remote.id;
        }
        if (use.target == 0xFF && m_player.State().health >= PlayerState::kMaxHealth - 0.5f)
        {
            m_app->GetConsole().Print("You are not hurt.");
            return;
        }
        break;
    }
    case ItemUseKind::Recharge:
        if (m_torchCharge > 0.97f)
        {
            m_app->GetConsole().Print("The flashlight battery is still full.");
            return;
        }
        break;
    case ItemUseKind::Unlock:
    {
        // The locked door you are looking at, if you are close enough to reach it
        const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
        if (focus.valid && focus.kind == InteractionKind::Door && focus.distance < kDoorReach)
        {
            if (const WorldObjects::Door* door = m_world.GetDoor(focus.payload); door != nullptr && door->locked)
            {
                use.door = static_cast<uint16_t>(focus.payload);
            }
        }
        // Nothing locked in front of you
        if (use.door == ItemUseMessage::kNoDoor)
        {
            return;
        }
        break;
    }
    case ItemUseKind::Flare:
        // Struck already
        if (m_flareBurn > 0.0f)
        {
            use.second = true;
            use.seconds = item.use.secondSeconds;
        }
        break;
    case ItemUseKind::Tune:
    case ItemUseKind::None:
        break;
    }
    use.active = true;
    m_itemUse = use;
    if (!use.second)
    {
        PlayNamed(item.use.startSound, m_body.HeldItemOrigin(), 0.7f);
    }
    TellItemUse(ItemUseMessage::Start, item);
}

void PredationGame::FinishItemUse()
{
    const ItemDefinition* item = m_items.Get(m_itemUse.item);
    const ItemUseState use = m_itemUse;
    m_itemUse = ItemUseState{};
    m_body.SetHeldItemPose({});
    if (item == nullptr)
    {
        return;
    }
    // The next one of them is taken out, unless this one is still in the hand
    if (item->use.consumed && (use.second || item->use.kind != ItemUseKind::Flare))
    {
        m_itemDraw = 0.0f;
        m_body.SetHeldItemPose(PoseOf(item->draw, false, 0.0f));
    }
    if (use.second)
    {
        // Thrown: it left the hand already, and the flare in the bag with it
        const Inventory::Slot& slot = m_inventory.Selected();
        if (item->use.kind == ItemUseKind::Flare && !slot.IsEmpty() && slot.item == item->id)
        {
            m_inventory.RemoveFromSlot(m_inventory.SelectedSlot(), 1);
        }
        return;
    }
    PlayNamed(item->use.doneSound, m_body.HeldItemOrigin(), 0.75f);
    bool usedUp = item->use.consumed;
    switch (item->use.kind)
    {
    case ItemUseKind::Recharge:
        // This player's own torch
        m_torchCharge = std::min(m_torchCharge + std::max(item->use.amount, 0.0f), 1.0f);
        m_app->GetConsole().Print("A fresh battery in the flashlight.");
        break;
    case ItemUseKind::Tune:
        break;
    case ItemUseKind::Flare:
        // Struck: it burns in the hand until it is thrown
        m_flareBurn = std::max(item->use.amount, 1.0f);
        m_flareSlot = m_inventory.SelectedSlot();
        usedUp = false;
        break;
    default:
        break;
    }
    ItemUseMessage finished;
    finished.phase = ItemUseMessage::Finish;
    finished.item = static_cast<uint16_t>(item->id);
    finished.target = use.target;
    finished.door = use.door;
    if (m_sessionMode == SessionMode::Client)
    {
        m_client.SendItemUse(finished);
    }
    else
    {
        HandleItemUse(LocalPlayerId(), finished);
    }
    if (usedUp)
    {
        const Inventory::Slot& slot = m_inventory.Selected();
        if (!slot.IsEmpty() && slot.item == item->id)
        {
            m_inventory.RemoveFromSlot(m_inventory.SelectedSlot(), 1);
        }
    }
}

void PredationGame::StopItemUse()
{
    if (!m_itemUse.active)
    {
        return;
    }
    if (const ItemDefinition* item = m_items.Get(m_itemUse.item))
    {
        TellItemUse(ItemUseMessage::Stop, *item);
    }
    m_itemUse = ItemUseState{};
    m_body.SetHeldItemPose({});
}

void PredationGame::TellItemUse(uint8_t phase, const ItemDefinition& item, float amount)
{
    // Only the moving of the hand, for everybody else to see
    if (m_sessionMode == SessionMode::Client)
    {
        ItemUseMessage message;
        message.phase = phase;
        message.item = static_cast<uint16_t>(item.id);
        message.door = m_itemUse.door;
        m_client.SendItemUse(message);
    }
    else if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::ItemUsed;
        event.player = LocalPlayerId();
        event.item = static_cast<uint16_t>(item.id);
        event.index = phase;
        event.other = m_itemUse.second ? 1 : 0;
        event.amount = amount;
        m_host.Broadcast(event);
    }
}

// The host deciding what a use did

void PredationGame::HandleItemUse(uint8_t player, const ItemUseMessage& use)
{
    if (!IsAuthority())
    {
        return;
    }
    const ItemDefinition* item = m_items.Get(static_cast<ItemId>(use.item));
    if (item == nullptr || item->use.kind == ItemUseKind::None)
    {
        return;
    }
    const bool local = player == LocalPlayerId();
    // Somebody else has to actually have one
    if (!local && m_sessionMode == SessionMode::Host && m_host.CarriedCount(player, use.item) <= 0)
    {
        PRED_LOG_WARN(Gameplay, "Player {} used a {} they do not have", player, item->key);
        return;
    }
    glm::vec3 at{0.0f};
    const bool placed = PlayerPositionIfKnown(player, at);

    WorldEventMessage event;
    event.kind = WorldEventKind::ItemUsed;
    event.player = player;
    event.item = use.item;
    event.index = use.phase;

    switch (use.phase)
    {
    case ItemUseMessage::Start:
    case ItemUseMessage::Stop:
        if (!local)
        {
            // Their hand, as this machine draws them
            if (use.phase == ItemUseMessage::Start)
            {
                // A flare already burning is thrown
                const bool second = item->use.kind == ItemUseKind::Flare && m_flareHeldBy.count(player) != 0;
                const bool onOther = use.target != 0xFF && use.target != player;
                m_remoteUses[player] = {item->id, second, 0.0f, second ? item->use.secondSeconds : item->use.seconds, onOther};
                PlayerSound(player, second ? item->use.secondSound : item->use.startSound, 0.7f);
                event.other = second ? 1 : onOther ? 2 : 0;
            }
            else
            {
                m_remoteUses.erase(player);
            }
        }
        break;

    case ItemUseMessage::Finish:
    {
        event.other = use.target;
        switch (item->use.kind)
        {
        case ItemUseKind::Heal:
        {
            // On somebody close enough to reach and alive, or else on themselves
            uint8_t target = use.target == 0xFF ? player : use.target;
            glm::vec3 them{0.0f};
            if (target != player && (!PlayerPositionIfKnown(target, them) || !placed || glm::distance(them, at) > kHealReach + 1.0f))
            {
                target = player;
            }
            const float health = target == LocalPlayerId() ? m_player.State().health
                                 : m_sessionMode == SessionMode::Host ? m_host.HealthOf(target)
                                                                     : PlayerState::kMaxHealth;
            if (health >= PlayerState::kMaxHealth - 0.5f)
            {
                return; // nobody hurt
            }
            ApplyHeal(player, target, item->use.amount);
            event.other = target;
            event.amount = item->use.amount;
            break;
        }
        case ItemUseKind::Unlock:
            if (use.door != ItemUseMessage::kNoDoor)
            {
                const WorldObjects::Door* door = m_world.GetDoor(use.door);
                if (door != nullptr && door->locked && placed && glm::distance(door->hinge, at) < kDoorReach + 1.5f)
                {
                    UnlockDoor(use.door, player);
                }
            }
            break;
        case ItemUseKind::Flare:
            m_flareHeldBy[player] = std::max(item->use.amount, 1.0f);
            event.amount = item->use.amount;
            break;
        default:
            break;
        }
        if (!local)
        {
            m_remoteUses.erase(player);
            PlayerSound(player, item->use.doneSound, 0.75f);
            // One fewer of it in their tally
            if (item->use.consumed && item->use.kind != ItemUseKind::Flare && m_sessionMode == SessionMode::Host)
            {
                m_host.TakeCarried(player, use.item, 1);
            }
        }
        break;
    }

    case ItemUseMessage::Throw:
    {
        const float burn = m_flareHeldBy.count(player) != 0 ? m_flareHeldBy[player] : item->use.amount;
        m_flareHeldBy.erase(player);
        m_remoteUses.erase(player);
        if (!local)
        {
            // Not from further away than they are standing
            glm::vec3 from = use.position;
            if (placed && glm::distance(from, at + glm::vec3(0.0f, 1.2f, 0.0f)) > 2.5f)
            {
                from = at + glm::vec3(0.0f, 1.2f, 0.0f);
            }
            const glm::vec3 velocity = glm::length(use.velocity) > 20.0f ? glm::normalize(use.velocity) * 20.0f : use.velocity;
            ThrowFlare(player, from, velocity, burn, true);
            if (m_sessionMode == SessionMode::Host)
            {
                m_host.TakeCarried(player, use.item, 1);
            }
        }
        return; // announced by ThrowFlare
    }

    default:
        return;
    }

    if (m_sessionMode == SessionMode::Host)
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::ApplyHeal(uint8_t user, uint8_t target, float amount)
{
    if (target == LocalPlayerId())
    {
        m_player.Heal(amount);
    }
    else if (m_sessionMode == SessionMode::Host)
    {
        m_host.HealPlayer(target, amount);
    }
    PRED_LOG_INFO(Gameplay, "Player {} patched up player {} for {:.0f}", user, target, amount);
    if (target != user && target == LocalPlayerId())
    {
        m_app->GetConsole().Print("Somebody has patched you up.");
    }
}

void PredationGame::UnlockDoor(int door, uint8_t player)
{
    WorldObjects::Door* opened = m_world.GetDoor(door);
    if (opened == nullptr || !opened->locked)
    {
        return;
    }
    opened->locked = false;
    PlayNamed("Items/keycard_accept", opened->hinge + glm::vec3(0.0f, 1.2f, 0.0f), 0.8f);
    PRED_LOG_INFO(Gameplay, "Player {} unlocked door {}", player, door);
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::DoorUnlocked;
        event.index = static_cast<uint16_t>(door);
        event.player = player;
        m_host.Broadcast(event);
    }
    // Open it
    PerformInteraction(InteractionKind::Door, door, player);
}

void PredationGame::OnItemUsedEvent(const WorldEventMessage& event)
{
    if (event.player == LocalPlayerId())
    {
        return; // our own hands are ours
    }
    const ItemDefinition* item = m_items.Get(static_cast<ItemId>(event.item));
    if (item == nullptr)
    {
        return;
    }
    switch (event.index)
    {
    case ItemUseMessage::Start:
    {
        const bool second = event.other == 1 && !item->use.secondMotion.empty();
        m_remoteUses[event.player] = {item->id, second, 0.0f, second ? item->use.secondSeconds : item->use.seconds, event.other == 2};
        if (!event.quiet)
        {
            PlayerSound(event.player, second ? item->use.secondSound : item->use.startSound, 0.7f);
        }
        break;
    }
    case ItemUseMessage::Stop:
        m_remoteUses.erase(event.player);
        break;
    case ItemUseMessage::Finish:
        m_remoteUses.erase(event.player);
        if (!event.quiet)
        {
            PlayerSound(event.player, item->use.doneSound, 0.75f);
        }
        if (item->use.kind == ItemUseKind::Flare)
        {
            m_flareHeldBy[event.player] = std::max(event.amount, 1.0f);
        }
        if (item->use.kind == ItemUseKind::Heal && event.other == LocalPlayerId() && !event.quiet)
        {
            m_app->GetConsole().Print("Somebody has patched you up.");
        }
        break;
    default:
        break;
    }
}

void PredationGame::UpdateRemoteItemUse(RemoteAvatar& avatar, uint8_t id, float dt)
{
    // Burning in their hand, it glows there
    auto held = m_flareHeldBy.find(id);
    if (held != m_flareHeldBy.end())
    {
        held->second -= dt;
        if (held->second <= 0.0f)
        {
            m_flareHeldBy.erase(held);
            held = m_flareHeldBy.end();
        }
    }
    // Not a device's
    if (const ItemDefinition* item = m_items.Get(static_cast<ItemId>(avatar.heldItem)); item == nullptr || item->device.empty())
    {
        avatar.body.SetHeldItemGlow(m_scene, held != m_flareHeldBy.end() ? kFlareHeld : item != nullptr ? item->color * item->emissive : glm::vec3(0.0f));
    }

    const auto found = m_remoteUses.find(id);
    if (found == m_remoteUses.end())
    {
        const bool lit = held != m_flareHeldBy.end();
        // Up at the helmet while their voice is coming over it
        bool talking = false;
        for (const std::unique_ptr<Speaker>& speaker : m_speakers)
        {
            talking = talking || (speaker->id == id && speaker->radioFor > 0.0f);
        }
        const bool radio = talking && static_cast<ItemId>(avatar.heldItem) == m_items.IdOf("radio");
        avatar.radioTalked = radio ? 0.6f : std::max(avatar.radioTalked - dt, 0.0f);
        avatar.radioRaise += std::clamp((avatar.radioTalked > 0.0f ? 1.0f : 0.0f) - avatar.radioRaise, -dt / 0.4f, dt / 0.35f);
        const ItemDefinition* carried = m_items.Get(static_cast<ItemId>(avatar.heldItem));
        if (carried != nullptr && avatar.itemStow < 1.0f)
        {
            avatar.body.SetHeldItemPose(PoseOf(carried->stow, false, 1.0f - avatar.itemStow));
            return;
        }
        if (carried != nullptr && avatar.itemDraw < 1.0f && !carried->draw.motion.empty())
        {
            const float was = avatar.itemDraw;
            avatar.itemDraw = std::min(avatar.itemDraw + dt / carried->draw.seconds, 1.0f);
            avatar.body.SetHeldItemPose(PoseOf(carried->draw, false, avatar.itemDraw));
            PlayCues(carried->draw, was, avatar.itemDraw, avatar.body.HeldItemOrigin(), 0.35f);
            return;
        }
        avatar.body.SetHeldItemPose(lit && carried != nullptr ? PoseOf(carried->use, false, 1.0f) : RadioRaised(glm::smoothstep(0.0f, 1.0f, avatar.radioRaise)));
        return;
    }
    RemoteUse& use = found->second;
    const float before = use.time / std::max(use.seconds, 0.05f);
    use.time += dt;
    const ItemDefinition* item = m_items.Get(use.item);
    const float t = use.time / std::max(use.seconds, 0.05f);
    if (item == nullptr || t > 1.3f)
    {
        m_remoteUses.erase(found);
        avatar.itemDraw = item != nullptr && item->use.consumed ? 0.0f : 1.0f;
        avatar.body.SetHeldItemPose(item != nullptr && item->use.consumed ? PoseOf(item->draw, false, 0.0f) : ItemPose{});
        return;
    }
    ItemPose used = PoseOf(item->use, use.second, t);
    used.onOther = use.onOther;
    avatar.body.SetHeldItemPose(std::move(used));
    for (const ItemUse::Cue& cue : item->use.cues)
    {
        if (!use.second && cue.at > before && cue.at <= t && !cue.sound.empty())
        {
            PlayerSound(id, cue.sound, 0.6f);
        }
    }
}

// Flares

void PredationGame::ThrowFlare(uint8_t player, const glm::vec3& from, const glm::vec3& velocity, float burn, bool announce)
{
    const ItemDefinition* item = m_items.Find("flare");
    if (item == nullptr)
    {
        return;
    }
    // One fewer: the oldest burnt-out one, and then the oldest of all
    if (m_burningFlares.size() >= kMostFlares)
    {
        auto oldest = std::find_if(m_burningFlares.begin(), m_burningFlares.end(), [](const BurningFlare& f) { return f.burn <= 0.0f; });
        if (oldest == m_burningFlares.end())
        {
            oldest = m_burningFlares.begin();
        }
        for (const Entity part : oldest->parts)
        {
            m_scene.Destroy(part);
        }
        m_app->GetPhysics().DestroyBody(oldest->body);
        m_app->GetAudio().Stop(oldest->hiss);
        m_burningFlares.erase(oldest);
    }
    // Its cap was pulled off to strike it
    std::vector<ItemPart> parts = ItemParts(*item, nullptr, nullptr);
    std::erase_if(parts, [](const ItemPart& part) { return part.moves == "cap"; });
    for (size_t i = m_flareMeshes.size(); i < parts.size(); ++i)
    {
        m_flareMeshes.push_back(m_app->GetMeshes().Upload(parts[i].mesh, "flare_" + std::to_string(i)));
    }
    BurningFlare flare;
    Transform where;
    where.position = from;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        if (parts[i].glows)
        {
            parts[i].material.emissive = kFlareGlow;
        }
        parts[i].material.weathering = 0.0f;
        flare.parts.push_back(m_scene.CreateMeshEntity("flare", where, m_flareMeshes[i], parts[i].material));
        flare.tip = parts[i].glows ? flare.parts.back() : flare.tip;
    }
    PhysicsWorld& physics = m_app->GetPhysics();
    flare.body = physics.CreateBox(item->size * 0.5f, where, BodyMotion::Dynamic, 500.0f, PhysicsLayer::Debris);
    physics.SetLinearVelocity(flare.body, velocity);
    physics.SetAngularVelocity(flare.body, glm::vec3(Unit() - 0.5f, Unit() - 0.5f, Unit() - 0.5f) * 14.0f);
    flare.burn = std::max(burn, 0.5f);
    AudioEngine::PlayDesc hiss;
    hiss.sound = Sounds("Items/flare_burn").Pick();
    hiss.position = from;
    hiss.loop = true;
    hiss.gain = 0.5f;
    hiss.nearDistance = 1.5f;
    hiss.farDistance = 18.0f;
    if (hiss.sound != kInvalidSound)
    {
        flare.hiss = m_app->GetAudio().Play(hiss);
    }
    m_burningFlares.push_back(flare);
    m_flareHeldBy.erase(player);
    PRED_LOG_INFO(Gameplay, "Player {} threw a flare, burning for {:.0f} s", player, burn);

    if (announce && m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::FlareThrown;
        event.player = player;
        event.position = from;
        event.direction = velocity;
        event.amount = burn;
        m_host.Broadcast(event);
    }
}

void PredationGame::UpdateFlares(float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    AudioEngine& audio = m_app->GetAudio();
    for (size_t i = 0; i < m_burningFlares.size();)
    {
        BurningFlare& flare = m_burningFlares[i];
        const Transform body = physics.GetTransform(flare.body);
        for (const Entity part : flare.parts)
        {
            if (Transform* transform = m_scene.GetTransform(part))
            {
                transform->position = body.position;
                transform->rotation = body.rotation;
            }
        }
        if (flare.burn > 0.0f)
        {
            flare.burn -= dt;
            // Heard landing
            flare.noiseIn -= dt;
            if (flare.noiseIn <= 0.0f && flare.noiseIn > -dt)
            {
                MakeNoise(NoiseKind::Impact, body.position, NoiseReach::kImpact, -1);
            }
            audio.SetVoicePosition(flare.hiss, body.position);
            // Spitting sparks as it burns
            if (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX) < dt * 30.0f)
            {
                const glm::vec3 out = body.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
                Burst(body.position + out * 0.095f, out, 2, Particles::FlareSparks());
                if (std::rand() % 4 == 0)
                {
                    Burst(body.position + out * 0.1f, {0.0f, 1.0f, 0.0f}, 1, Particles::FlareSmoke());
                }
            }
            if (flare.burn <= 0.0f)
            {
                audio.Stop(flare.hiss);
                flare.hiss = kInvalidVoice;
                if (MeshRenderer* renderer = m_scene.GetMeshRenderer(flare.tip))
                {
                    renderer->material.emissive = glm::vec3(0.0f);
                }
            }
        }
        else
        {
            flare.spent += dt;
        }
        // Burnt out and cold for a while, it goes
        if (flare.spent > 25.0f)
        {
            for (const Entity part : flare.parts)
            {
                m_scene.Destroy(part);
            }
            physics.DestroyBody(flare.body);
            m_burningFlares.erase(m_burningFlares.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
}

void PredationGame::ClearFlares()
{
    for (BurningFlare& flare : m_burningFlares)
    {
        for (const Entity part : flare.parts)
        {
            m_scene.Destroy(part);
        }
        m_app->GetPhysics().DestroyBody(flare.body);
        m_app->GetAudio().Stop(flare.hiss);
    }
    m_burningFlares.clear();
    m_flareHeldBy.clear();
    m_remoteUses.clear();
    m_flareBurn = 0.0f;
    m_itemUse = ItemUseState{};
}

bool PredationGame::FlareLit() const
{
    if (m_flareBurn > 0.0f)
    {
        return true;
    }
    const ItemDefinition* item = m_itemUse.active && !m_itemUse.second ? m_items.Get(m_itemUse.item) : nullptr;
    return item != nullptr && item->use.kind == ItemUseKind::Flare && m_itemUse.time >= m_itemUse.seconds * kFlareCatches;
}

void PredationGame::FlareEnds(const std::function<void(const Transform&, float)>& each) const
{
    const auto end = [&](Transform place, float strength)
    {
        place.position += place.rotation * glm::vec3(0.0f, 0.105f, 0.0f);
        each(place, strength);
    };
    for (const BurningFlare& flare : m_burningFlares)
    {
        if (flare.burn > 0.0f)
        {
            end(m_app->GetPhysics().GetTransform(flare.body), std::clamp(flare.burn / 3.0f, 0.15f, 1.0f));
        }
    }
    if (FlareLit())
    {
        end(m_body.HeldItemPlace(), 1.0f);
    }
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar->built && m_flareHeldBy.count(avatar->id) != 0)
        {
            end(avatar->body.HeldItemPlace(), 1.0f);
        }
    }
}

void PredationGame::GatherItemLights(std::vector<PunctualLight>& lights) const
{
    // Wide, and stopped by walls: each casts its own shadow
    const auto flareLight = [&](const glm::vec3& at, float strength, uint32_t key)
    {
        PunctualLight light;
        light.position = at;
        light.color = glm::vec3(1.0f, 0.32f, 0.16f);
        const float t = static_cast<float>(m_time) + at.x * 3.1f;
        light.intensity = 3.0f * strength * (0.85f + 0.15f * std::sin(t * 31.0f) * std::sin(t * 17.0f + 2.0f));
        light.range = 16.0f;
        light.innerAngle = 180.0f;
        light.outerAngle = 180.0f;
        light.sourceRadius = 0.45f;
        light.bounce = 0.12f;
        light.shadowKey = 0xF1A00000u + key;
        lights.push_back(light);
    };
    for (const BurningFlare& flare : m_burningFlares)
    {
        if (flare.burn > 0.0f)
        {
            const Transform body = m_app->GetPhysics().GetTransform(flare.body);
            // Guttering in its last seconds
            flareLight(body.position + glm::vec3(0.0f, 0.12f, 0.0f), std::clamp(flare.burn / 3.0f, 0.15f, 1.0f), 0x100u + flare.body.id);
        }
    }
    if (FlareLit())
    {
        flareLight(m_body.HeldItemOrigin() + glm::vec3(0.0f, 0.1f, 0.0f), 1.0f, LocalPlayerId());
    }
    for (const auto& [id, left] : m_flareHeldBy)
    {
        for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
        {
            if (avatar->id == id && avatar->built)
            {
                flareLight(avatar->body.HeldItemOrigin() + glm::vec3(0.0f, 0.1f, 0.0f), 1.0f, id);
            }
        }
    }
}

void PredationGame::UpdateFloating(float dt)
{
    if (!m_swimWaterSet)
    {
        return;
    }
    PhysicsWorld& physics = m_app->GetPhysics();
    constexpr float kGravity = 9.81f;
    const auto bear = [&](BodyHandle body, float water, float tall)
    {
        if (!physics.IsValid(body) || physics.MotionOf(body) != BodyMotion::Dynamic)
        {
            return;
        }
        const glm::vec3 at = physics.GetTransform(body).position;
        if (m_swimWater.depth(at) <= 0.0f)
        {
            return;
        }
        const float half = std::max(tall * 0.5f, 0.02f);
        const float under = std::clamp((m_swimWater.SurfaceAt(at) - (at.y - half)) / (2.0f * half), 0.0f, 1.0f);
        if (under <= 0.0f)
        {
            return;
        }
        // Borne up by the water it puts aside, held back by the water it moves through
        const glm::vec3 velocity = physics.GetLinearVelocity(body);
        const glm::vec3 drag = -velocity * (2.6f * under);
        physics.AddImpulse(body, (glm::vec3(0.0f, kGravity * under / water, 0.0f) + drag) * (physics.MassOf(body) * dt));
        physics.SetAngularVelocity(body, physics.GetAngularVelocity(body) * std::max(1.0f - 2.5f * under * dt, 0.0f));
    };
    if (IsAuthority())
    {
        for (const WorldObjects::Pickup& pickup : m_world.Pickups())
        {
            const ItemDefinition* item = pickup.alive && pickup.slide < 0.0f ? m_items.Get(pickup.item) : nullptr;
            if (item != nullptr)
            {
                // Lying down, on its least side
                const float tall = item->shape == ItemShape::Cylinder ? item->size.x * 2.0f : std::min({item->size.x, item->size.y, item->size.z});
                bear(pickup.body, item->water, tall);
            }
        }
    }
    if (const ItemDefinition* flare = m_items.Find("flare"))
    {
        for (const BurningFlare& burning : m_burningFlares)
        {
            bear(burning.body, flare->water, flare->size.x * 2.0f);
        }
    }
}

void PredationGame::HearKnock(Knock& knock, BodyHandle body, float mass, float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    knock.quiet = std::max(knock.quiet - dt, 0.0f);
    if (!physics.IsValid(body) || !physics.IsActive(body))
    {
        knock.moving = false;
        return;
    }
    const glm::vec3 velocity = physics.GetLinearVelocity(body);
    const glm::vec3 at = physics.GetTransform(body).position;
    const bool wet = m_swimWaterSet && m_swimWater.depth(at) > 0.0f && at.y < m_swimWater.SurfaceAt(at);
    if (knock.moving)
    {
        // Stopped or turned by what it struck, not by its own weight or a hand
        const float struck = glm::length(velocity - knock.velocity);
        if (wet && !knock.wet)
        {
            const float speed = glm::length(knock.velocity);
            if (speed > 1.0f)
            {
                PlayNamed("World/splash", at, glm::clamp(speed * 0.06f, 0.12f, 0.45f), glm::clamp(1.35f - mass * 0.05f, 0.95f, 1.3f));
                knock.quiet = 0.25f;
            }
        }
        else if (struck > 1.1f && knock.quiet <= 0.0f && glm::dot(velocity - knock.velocity, knock.velocity) < 0.0f)
        {
            const int surface = SurfaceIndexAt(at);
            const std::string ground = surface >= 0 ? m_footsteps[static_cast<size_t>(surface)].name : "metal";
            const float loud = glm::clamp(0.12f + (struck - 1.1f) * 0.13f, 0.12f, 0.8f) * (wet ? 0.3f : 1.0f);
            PlayNamed("Items/land_" + ground, at, loud, glm::clamp(1.1f - mass * 0.035f, 0.85f, 1.08f) * (0.96f + 0.08f * glm::fract(at.x * 13.7f + at.z * 7.3f)));
            knock.quiet = 0.09f;
        }
    }
    knock.velocity = velocity;
    knock.wet = wet;
    knock.moving = true;
}

void PredationGame::UpdateKnocks(float dt)
{
    const std::vector<WorldObjects::Pickup>& pickups = m_world.Pickups();
    m_pickupKnocks.resize(pickups.size());
    for (size_t i = 0; i < pickups.size(); ++i)
    {
        const ItemDefinition* item = pickups[i].alive && pickups[i].slide < 0.0f ? m_items.Get(pickups[i].item) : nullptr;
        if (item == nullptr)
        {
            m_pickupKnocks[i] = {};
            continue;
        }
        HearKnock(m_pickupKnocks[i], pickups[i].body, item->mass, dt);
    }
    const ItemDefinition* flare = m_items.Find("flare");
    for (BurningFlare& burning : m_burningFlares)
    {
        HearKnock(burning.knock, burning.body, flare != nullptr ? flare->mass : 0.5f, dt);
    }
}

float PredationGame::FlareLightAt(const glm::vec3& point) const
{
    // Anybody near a burning flare, with nothing between them and it
    float light = 0.0f;
    const PhysicsWorld& physics = m_app->GetPhysics();
    for (const BurningFlare& flare : m_burningFlares)
    {
        if (flare.burn <= 0.0f)
        {
            continue;
        }
        const glm::vec3 at = physics.GetTransform(flare.body).position + glm::vec3(0.0f, 0.15f, 0.0f);
        const glm::vec3 toward = point - at;
        const float distance = glm::length(toward);
        if (distance > 14.0f)
        {
            continue;
        }
        if (distance > 0.5f && physics.RayCastStatic(at, toward / distance, distance - 0.3f))
        {
            continue;
        }
        light = std::max(light, 0.95f * (1.0f - distance / 14.0f) + 0.2f);
    }
    return std::min(light, 1.0f);
}

} // namespace pred
