#include "Game/Weapons/WeaponDatabase.h"

#include "Engine/Core/JsonText.h"

#include "Engine/Core/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace pred
{
namespace
{
glm::vec3 ReadVec3(const nlohmann::json& node, const glm::vec3& fallback)
{
    if (!node.is_array() || node.size() != 3)
    {
        return fallback;
    }
    return glm::vec3(node[0].get<float>(), node[1].get<float>(), node[2].get<float>());
}

template <typename T>
void ReadField(const nlohmann::json& node, const char* name, T& target)
{
    if (const auto it = node.find(name); it != node.end() && !it->is_null())
    {
        target = it->get<T>();
    }
}

} // namespace

const char* FireModeName(FireMode mode)
{
    switch (mode)
    {
    case FireMode::Auto:
        return "auto";
    case FireMode::Burst:
        return "burst";
    case FireMode::Single:
    default:
        return "single";
    }
}

FireMode FireModeFromString(const std::string& name)
{
    if (name == "auto")
    {
        return FireMode::Auto;
    }
    if (name == "burst")
    {
        return FireMode::Burst;
    }
    return FireMode::Single;
}

WeaponId WeaponDatabase::Add(WeaponDefinition definition)
{
    if (m_weapons.empty())
    {
        // Slot 0 stands for "no weapon"
        m_weapons.push_back(WeaponDefinition{});
    }
    if (definition.key.empty())
    {
        PRED_LOG_ERROR(Gameplay, "Weapon definition has no key, ignored");
        return kInvalidWeapon;
    }
    if (const auto it = m_byKey.find(definition.key); it != m_byKey.end())
    {
        PRED_LOG_WARN(Gameplay, "Duplicate weapon key '{}', the later one replaces it", definition.key);
        definition.id = it->second;
        m_weapons[static_cast<size_t>(it->second)] = definition;
        return definition.id;
    }

    definition.id = static_cast<WeaponId>(m_weapons.size());
    m_byKey.emplace(definition.key, definition.id);
    if (!definition.item.empty())
    {
        m_byItem.emplace(definition.item, definition.id);
    }
    m_weapons.push_back(std::move(definition));
    return m_weapons.back().id;
}

bool WeaponDatabase::LoadFromFile(const std::filesystem::path& file)
{
    std::ifstream stream(file);
    if (!stream.is_open())
    {
        PRED_LOG_WARN(Gameplay, "No weapons file at {}, using built-in defaults", file.string());
        AddBuiltinDefaults();
        return false;
    }

    nlohmann::json json;
    try
    {
        stream >> json;
    }
    catch (const std::exception& error)
    {
        PRED_LOG_ERROR(Gameplay, "Weapons file {} is not valid JSON: {}", file.string(), error.what());
        AddBuiltinDefaults();
        return false;
    }

    const auto weapons = json.find("weapons");
    if (weapons == json.end() || !weapons->is_array())
    {
        PRED_LOG_ERROR(Gameplay, "Weapons file {} has no 'weapons' array", file.string());
        AddBuiltinDefaults();
        return false;
    }

    for (const auto& node : *weapons)
    {
        WeaponDefinition definition;
        ReadField(node, "key", definition.key);
        for (const std::string& key :
             UnknownKeys(node, {"key", "name", "item", "model", "fire_mode", "burst_count", "rounds_per_minute", "magazine",
                                "reserve", "reload_seconds", "reload_empty_seconds", "reload_sounds", "reload_empty_sounds",
                                "damage", "range", "spread_hip", "spread_aim", "spread_per_shot", "spread_max",
                                "spread_recover", "recoil_pitch", "recoil_yaw", "recoil_rise",
                                "shake_amount", "shake_damping", "shake_stiffness", "aim_seconds", "aim_speed_scale", "size",
                                "color", "muzzle_forward", "pellets", "pellet_spread", "load_singly", "side_rounds", "cycle_sounds", "scope_zoom", "flame"}))
        {
            m_warnings.push_back(definition.key + ": " + key);
            PRED_LOG_WARN(Gameplay, "weapons.json: '{}' has a key nothing reads, '{}' -- a typo?", definition.key, key);
        }
        ReadField(node, "name", definition.name);
        ReadField(node, "item", definition.item);
        ReadField(node, "model", definition.model);
        if (definition.name.empty())
        {
            definition.name = definition.key;
        }

        std::string mode = FireModeName(definition.mode);
        ReadField(node, "fire_mode", mode);
        definition.mode = FireModeFromString(mode);

        ReadField(node, "burst_count", definition.burstCount);
        ReadField(node, "rounds_per_minute", definition.roundsPerMinute);
        ReadField(node, "magazine", definition.magazineSize);
        ReadField(node, "reserve", definition.reserveOnPickup);
        ReadField(node, "side_rounds", definition.sideRounds);
        ReadField(node, "reload_seconds", definition.reloadSeconds);
        ReadField(node, "reload_empty_seconds", definition.reloadEmptySeconds);
        ReadField(node, "damage", definition.damage);
        ReadField(node, "pellets", definition.pellets);
        definition.pellets = std::clamp(definition.pellets, 1, 16);
        ReadField(node, "pellet_spread", definition.pelletSpread);
        ReadField(node, "load_singly", definition.loadSingly);
        ReadField(node, "scope_zoom", definition.scopeZoom);
        ReadField(node, "flame", definition.flame);
        ReadField(node, "range", definition.range);
        ReadField(node, "spread_hip", definition.spreadHip);
        ReadField(node, "spread_aim", definition.spreadAim);
        ReadField(node, "spread_per_shot", definition.spreadPerShot);
        ReadField(node, "spread_max", definition.spreadMax);
        ReadField(node, "spread_recover", definition.spreadRecover);
        ReadField(node, "recoil_pitch", definition.recoilPitch);
        ReadField(node, "recoil_yaw", definition.recoilYaw);
        ReadField(node, "recoil_rise", definition.recoilRise);
        ReadField(node, "shake_amount", definition.shakeAmount);
        ReadField(node, "shake_stiffness", definition.shakeStiffness);
        ReadField(node, "shake_damping", definition.shakeDamping);
        ReadField(node, "aim_seconds", definition.aimSeconds);
        ReadField(node, "aim_speed_scale", definition.aimSpeedScale);
        ReadField(node, "muzzle_forward", definition.muzzleForward);

        // The reload's sounds, each at a fraction of the way through it
        const auto readCues = [&](const char* field, std::vector<WeaponSoundCue>& cues)
        {
            if (const auto it = node.find(field); it != node.end() && it->is_array())
            {
                for (const auto& cue : *it)
                {
                    WeaponSoundCue read;
                    ReadField(cue, "at", read.at);
                    ReadField(cue, "sound", read.sound);
                    if (const auto push = cue.find("push"); push != cue.end() && push->is_array() && push->size() == 3)
                    {
                        read.push = {(*push)[0].get<float>(), (*push)[1].get<float>(), (*push)[2].get<float>()};
                    }
                    if (!read.sound.empty() || read.push != glm::vec3(0.0f))
                    {
                        cues.push_back(read);
                    }
                }
            }
        };
        readCues("reload_sounds", definition.reloadSounds);
        readCues("reload_empty_sounds", definition.reloadEmptySounds);
        readCues("cycle_sounds", definition.cycleSounds);
        if (definition.reloadSounds.empty())
        {
            definition.reloadSounds = {{0.18f, "Weapons/sidearm_mag_out"}, {0.72f, "Weapons/sidearm_mag_in"}};
        }
        if (definition.reloadEmptySounds.empty())
        {
            definition.reloadEmptySounds = {{0.16f, "Weapons/sidearm_mag_out"}, {0.62f, "Weapons/sidearm_mag_in"}, {0.84f, "Weapons/sidearm_slide"}};
        }

        if (const auto it = node.find("size"); it != node.end())
        {
            definition.size = ReadVec3(*it, definition.size);
        }
        if (const auto it = node.find("color"); it != node.end())
        {
            definition.color = ReadVec3(*it, definition.color);
        }

        Add(std::move(definition));
    }

    if (m_weapons.size() <= 1)
    {
        PRED_LOG_WARN(Gameplay, "Weapons file {} defined nothing usable", file.string());
        AddBuiltinDefaults();
        return false;
    }

    m_fittings.clear();
    for (const auto& node : json.value("fittings", nlohmann::json::array()))
    {
        WeaponFitting fitting;
        ReadField(node, "key", fitting.key);
        ReadField(node, "name", fitting.name);
        ReadField(node, "model", fitting.model);
        ReadField(node, "fits", fitting.fits);
        ReadField(node, "cost", fitting.cost);
        ReadField(node, "noise", fitting.noise);
        ReadField(node, "damage", fitting.damage);
        ReadField(node, "kick", fitting.kick);
        ReadField(node, "aim_seconds", fitting.aimSeconds);
        ReadField(node, "spread_hip", fitting.spreadHip);
        ReadField(node, "unseen", fitting.unseen);
        ReadField(node, "hides_flash", fitting.hidesFlash);
        std::erase_if(fitting.fits, [&](const std::string& weapon) { return IdOf(weapon) == kInvalidWeapon; });
        if (!fitting.key.empty() && !fitting.fits.empty())
        {
            m_fittings.push_back(std::move(fitting));
        }
    }

    PRED_LOG_INFO(Gameplay, "Loaded {} weapons from {}", m_weapons.size() - 1, file.string());
    return true;
}

bool WeaponDatabase::Fit(const std::string& weapon, const std::string& fitting)
{
    WeaponDefinition* definition = Mutable(IdOf(weapon));
    if (definition == nullptr || definition->fitting == fitting)
    {
        return false;
    }
    const auto on = std::find_if(m_fittings.begin(), m_fittings.end(), [&](const WeaponFitting& each)
                                 { return each.key == fitting && std::find(each.fits.begin(), each.fits.end(), weapon) != each.fits.end(); });
    if (on == m_fittings.end() && definition->fitting.empty())
    {
        return false;
    }
    const Plain& plain = m_plain.try_emplace(definition->id, Plain{definition->damage, definition->recoilPitch, definition->recoilYaw, definition->aimSeconds, definition->spreadHip})
                             .first->second;
    const WeaponFitting with = on != m_fittings.end() ? *on : WeaponFitting{};
    definition->fitting = with.key;
    definition->fittingModel = with.model;
    definition->noise = with.noise;
    definition->hidesFlash = with.hidesFlash;
    definition->unseen = with.unseen;
    definition->damage = plain.damage * with.damage;
    definition->recoilPitch = plain.recoilPitch * with.kick;
    definition->recoilYaw = plain.recoilYaw * with.kick;
    definition->aimSeconds = plain.aimSeconds * with.aimSeconds;
    definition->spreadHip = plain.spreadHip * with.spreadHip;
    return true;
}

void WeaponDatabase::AddBuiltinDefaults()
{
    if (m_weapons.size() > 1)
    {
        return;
    }
    WeaponDefinition sidearm;
    sidearm.key = "sidearm";
    sidearm.name = "CIRRA Sidearm";
    sidearm.item = "sidearm";
    Add(std::move(sidearm));
}

const WeaponDefinition* WeaponDatabase::Get(WeaponId id) const
{
    if (id <= kInvalidWeapon || static_cast<size_t>(id) >= m_weapons.size())
    {
        return nullptr;
    }
    return &m_weapons[static_cast<size_t>(id)];
}

WeaponDefinition* WeaponDatabase::Mutable(WeaponId id)
{
    if (id <= kInvalidWeapon || static_cast<size_t>(id) >= m_weapons.size())
    {
        return nullptr;
    }
    return &m_weapons[static_cast<size_t>(id)];
}

const WeaponDefinition* WeaponDatabase::Find(const std::string& key) const
{
    return Get(IdOf(key));
}

WeaponId WeaponDatabase::IdOf(const std::string& key) const
{
    const auto it = m_byKey.find(key);
    return it == m_byKey.end() ? kInvalidWeapon : it->second;
}

WeaponId WeaponDatabase::ForItem(const std::string& itemKey) const
{
    const auto it = m_byItem.find(itemKey);
    return it == m_byItem.end() ? kInvalidWeapon : it->second;
}

} // namespace pred
