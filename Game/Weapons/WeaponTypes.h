#pragma once

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
using WeaponId = int;
inline constexpr WeaponId kInvalidWeapon = 0;

enum class FireMode : uint8_t
{
    Single, // one round per pull
    Auto,   // keeps firing while held
    Burst   // a fixed count per pull
};

const char* FireModeName(FireMode mode);
FireMode FireModeFromString(const std::string& name);

// A weapon's tuning, loaded from weapons.json
struct WeaponSoundCue
{
    float at = 0.0f;
    std::string sound; // a folder in Assets/Audio
    glm::vec3 push{0.0f}; // the view with it: up, right and rolled right, in degrees at its furthest
};

struct WeaponDefinition
{
    WeaponId id = kInvalidWeapon;
    std::string key;
    std::string name; // shown to the player
    std::string item;  // the inventory item that carries this weapon
    // Names a file in Assets/Models
    std::string model;

    FireMode mode = FireMode::Single;
    int burstCount = 3;
    float roundsPerMinute = 320.0f;
    int magazineSize = 12;
    int reserveOnPickup = 36;
    int sideRounds = 0; // of those, how many it holds on its own side
    float reloadSeconds = 1.9f;
    // Reloading a magazine that ran dry
    float reloadEmptySeconds = 0.0f;
    float ReloadSecondsFrom(bool empty) const
    {
        return empty && reloadEmptySeconds > 0.0f ? reloadEmptySeconds : reloadSeconds;
    }
    // What is heard during each reload, from "reload_sounds" and "reload_empty_sounds"
    std::vector<WeaponSoundCue> reloadSounds;
    std::vector<WeaponSoundCue> reloadEmptySounds;
    // Over working the action between shots, 'at' a share of the time between them
    std::vector<WeaponSoundCue> cycleSounds;
    const std::vector<WeaponSoundCue>& ReloadSoundsFrom(bool empty) const
    {
        return empty && !reloadEmptySounds.empty() ? reloadEmptySounds : reloadSounds;
    }

    float damage = 24.0f; // each pellet's, for a weapon that fires several
    float range = 60.0f;
    // Magnification of a scope looked through when aimed in first person, 0 for open sights
    float scopeZoom = 0.0f;
    // Loaded a round at a time, each reload_seconds, until full or the trigger is pulled
    bool loadSingly = false;
    // Throws burning fuel: each round a tenth of a second of it
    bool flame = false;
    // Pellets a shot, and how far they spread round where it went
    int pellets = 1;
    float pelletSpread = 0.0f;

    // Cone half-angles in degrees
    float spreadHip = 3.0f;
    float spreadAim = 0.55f;
    float spreadPerShot = 0.6f; // added while firing, decays back
    float spreadMax = 6.0f;
    float spreadRecover = 5.0f;

    // Recoil kicks the view
    float recoilPitch = 1.4f;
    float recoilYaw = 0.35f;
    // How fast the view chases the kick, as a rate
    float recoilRise = 26.0f;
    // The shove, in degrees, and how quickly it settles
    float shakeAmount = 1.1f;
    float shakeStiffness = 220.0f;
    float shakeDamping = 22.0f;

    float aimSeconds = 0.22f;   // time to raise the sights
    float aimSpeedScale = 0.5f; // movement speed multiplier while aimed

    // Placeholder appearance, in the same spirit as the item shapes
    glm::vec3 size{0.07f, 0.16f, 0.46f};
    glm::vec3 color{0.16f, 0.17f, 0.19f};
    float muzzleForward = 0.30f; // from the grip to the muzzle, along the barrel

    // What is fitted to it (WeaponDatabase::Fit), and what that does
    std::string fitting;
    std::string fittingModel;
    float noise = 1.0f;      // how far its shots are heard, of what they were
    bool hidesFlash = false; // and little of a flash
    float unseen = 1.0f;     // its damage to what has not found the shooter, times this
};

// Something that goes on a gun, from weapons.json's "fittings"
struct WeaponFitting
{
    std::string key;
    std::string name;
    std::string model;             // in Assets/Models, its middle line along z from where it meets the muzzle
    std::vector<std::string> fits; // weapons, by key
    int cost = 0;
    // What is left of each with it on
    float noise = 1.0f;
    float damage = 1.0f;
    float kick = 1.0f;
    float aimSeconds = 1.0f;
    float spreadHip = 1.0f;
    float unseen = 1.0f; // damage to what has not found the shooter
    bool hidesFlash = false;
};

// Everything the weapon simulation needs from the player this tick
struct WeaponInput
{
    bool trigger = false;
    bool aim = false;
    bool reload = false;
    // How fast the hands holding it are, and how much of its kick gets through to them
    float hands = 1.0f;
    float kick = 1.0f;
};

// The weapon's simulation state
struct WeaponState
{
    WeaponId weapon = kInvalidWeapon;
    int rounds = 0;  // in the magazine
    int reserve = 0; // spare rounds carried
    int side = 0;    // of those, how many are on the gun's side

    float fireCooldown = 0.0f;
    float reloadRemaining = 0.0f; // > 0 while reloading
    // How long this reload takes in all, and whether the magazine was empty when it began
    float reloadTotal = 0.0f;
    bool reloadFromEmpty = false;
    float aim = 0.0f;             // 0 hip, 1 fully aimed
    float bloom = 0.0f;           // extra spread from sustained fire, degrees

    // Recoil still owed to the view, in degrees, and how much of it is being handed over this tick
    float recoilPitch = 0.0f; // owed, not yet given to the view
    float recoilYaw = 0.0f;
    float kickPitch = 0.0f; // degrees to add to the view this tick
    float kickYaw = 0.0f;
    // A shove that is given back
    float shakePitch = 0.0f;
    float shakeYaw = 0.0f;
    float shakeVelocityPitch = 0.0f;
    float shakeVelocityYaw = 0.0f;

    bool triggerWasDown = false;
    int burstRemaining = 0;
    // Counts every round this weapon has fired
    uint32_t shotCount = 0;

    bool HasWeapon() const { return weapon != kInvalidWeapon; }
    bool IsReloading() const { return reloadRemaining > 0.0f; }
    bool CanFire() const { return HasWeapon() && rounds > 0 && fireCooldown <= 0.0f && !IsReloading(); }
};

// A round leaving the barrel
struct FireEvent
{
    uint32_t sequence = 0;
    WeaponId weapon = kInvalidWeapon;
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f}; // already deviated by spread
    float damage = 0.0f;
    float range = 0.0f;
    // One of a shot's other pellets: it makes no sound of its own
    bool pellet = false;
};

} // namespace pred
