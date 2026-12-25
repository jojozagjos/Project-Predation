#pragma once

#include "Game/Weapons/WeaponTypes.h"

#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
// Every weapon the game knows about, loaded from weapons.json
class WeaponDatabase
{
public:
    bool LoadFromFile(const std::filesystem::path& file);
    void AddBuiltinDefaults();

    const WeaponDefinition* Get(WeaponId id) const;
    const WeaponDefinition* Find(const std::string& key) const;
    WeaponId IdOf(const std::string& key) const;
    // The weapon an inventory item corresponds to, or invalid if the item is not a weapon
    WeaponId ForItem(const std::string& itemKey) const;

    // Every real weapon
    std::span<const WeaponDefinition> All() const
    {
        return m_weapons.size() > 1 ? std::span<const WeaponDefinition>(m_weapons).subspan(1)
                                    : std::span<const WeaponDefinition>{};
    }
    WeaponDefinition* Mutable(WeaponId id);
    const std::vector<WeaponFitting>& Fittings() const { return m_fittings; }
    // A fitting put on every gun of a kind, or none; true if that is a change
    bool Fit(const std::string& weapon, const std::string& fitting);
    size_t Count() const { return m_weapons.size(); }
    const std::vector<std::string>& Warnings() const { return m_warnings; }

private:
    std::vector<std::string> m_warnings;
    WeaponId Add(WeaponDefinition definition);

    // What a fitting changes, as it is without one
    struct Plain
    {
        float damage, recoilPitch, recoilYaw, aimSeconds, spreadHip;
    };
    std::unordered_map<WeaponId, Plain> m_plain;
    std::vector<WeaponFitting> m_fittings;
    std::vector<WeaponDefinition> m_weapons; // index 0 is a placeholder for kInvalidWeapon
    std::unordered_map<std::string, WeaponId> m_byKey;
    std::unordered_map<std::string, WeaponId> m_byItem;
};

} // namespace pred
