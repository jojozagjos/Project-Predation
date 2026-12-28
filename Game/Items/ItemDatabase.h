#pragma once

#include "Game/Items/ItemHold.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
using ItemId = int;
inline constexpr ItemId kInvalidItem = 0;

enum class ItemShape : uint8_t
{
    Box,
    Cylinder,
    Sphere
};

enum class ItemUseKind : uint8_t
{
    None,
    Heal,
    Recharge, // a fresh cell in the torch
    Unlock,   // open the locked door in front of you
    Flare,
    // A radio's channel turned on by one
    Tune,  // turn it over in your hands and look at it
};
const char* ItemUseKindName(ItemUseKind kind);
ItemUseKind ItemUseKindFromString(const std::string& name);

// A moment in a use, as far through it as `t` (0 to 1)
struct ItemMotionKey
{
    float t = 0.0f;
    glm::vec3 offset{0.0f};
    glm::vec3 turn{0.0f};
    // Under a half it is out of sight; for the left hand, how far it has come
    float shown = 1.0f;
};
// Where a motion has got to at `t`, eased from one key to the next
ItemMotionKey SampleMotion(const std::vector<ItemMotionKey>& keys, float t);

// Using an item
struct ItemUse
{
    ItemUseKind kind = ItemUseKind::None;
    float seconds = 1.0f;
    float amount = 0.0f;
    bool consumed = false; // gone once the use is done
    std::vector<ItemMotionKey> motion;
    std::string startSound; // as it starts, by name, "Items/medkit_open"
    std::string doneSound;  // as it finishes
    float secondSeconds = 0.5f;
    std::vector<ItemMotionKey> secondMotion;
    std::string secondSound;
    // Its moving pieces, each by its name in the model
    struct Piece
    {
        std::string name;
        std::vector<ItemMotionKey> motion;
    };
    std::vector<Piece> pieces;
    // The left hand: the point on the item it is at, and how far it has come to it
    std::vector<ItemMotionKey> left;
    WorkGrip leftGrip = WorkGrip::Pinch;
    // What is heard partway, by when
    struct Cue
    {
        float at = 0.0f;
        std::string sound;
        glm::vec3 push{0.0f}; // the view with it: up, right and rolled right, in degrees at its furthest
    };
    std::vector<Cue> cues;
    // Its cartridge, and by when: where it is, how far out and turned, and how far the arm is up
    ItemPort port;
    std::vector<ItemMotionKey> portMotion;
};
// The item as it is at `t` of its use, or of the second half of it
ItemPose PoseOf(const ItemUse& use, bool second, float t);

// What an item is, independent of any particular copy of it in the world or in a bag
struct ItemDefinition
{
    ItemId id = kInvalidItem;
    std::string key;  // stable string name used in data files
    std::string name; // shown to the player
    int maxStack = 1;
    float mass = 1.0f;
    // How heavy it is for its size against water: under one it floats, that far out of it; over one it sinks, the faster the more
    float water = 2.0f;

    // Placeholder appearance until there are real meshes
    ItemShape shape = ItemShape::Box;
    glm::vec3 size{0.18f, 0.12f, 0.26f};
    glm::vec3 color{0.6f, 0.6f, 0.62f};
    float roughness = 0.7f;
    float metallic = 0.0f;
    float emissive = 0.0f;
    // How this item sits in the hand
    glm::vec3 holdOffset{0.0f};
    glm::vec3 holdRotation{0.0f}; // euler degrees, X then Y then Z
    // Where the hand itself is brought, from where things are usually carried
    glm::vec3 holdHand{0.0f};
    // Where the other palm closes on it, in the item's frame, for what takes both hands
    std::optional<glm::vec3> holdSupport;
    // Where the right hand takes hold along it, and how; worked out from its shape when the data does not say
    glm::vec3 holdAt{0.0f};
    // The middle of the handle it is lifted by, if it has one, in its own frame
    std::optional<glm::vec3> handle;
    std::optional<HoldGrip> holdGrip;
    ItemHold Hold() const;
    ItemUse use;
    // Taken out, ending as it is held, and put away from there; only their motion, pieces, left hand and sounds are used
    ItemUse draw;
    ItemUse stow;
    // Aboard the ship everything is drawn at the loadout locker instead
    int loadoutMax = 0;
    // Belongs to a job at a site: never carried away from it once that is over
    bool job = false;
    std::string blurb;
    // What it shows while it is held, for the things that are screens
    std::string device;
    // Another item's model it has the body of
    std::string body;
    // Big enough to take both hands to carry
    bool twoHanded = false;
};

// Item definitions loaded from Assets/Data/items.json
class ItemDatabase
{
public:
    bool LoadFromFile(const std::filesystem::path& file);
    // Writes the hold placements back into the file they came from, leaving everything else in it alone
    bool SaveHoldPlacements(const std::filesystem::path& file) const;
    void AddBuiltinDefaults();

    const ItemDefinition* Get(ItemId id) const;
    const ItemDefinition* Find(const std::string& key) const;
    ItemId IdOf(const std::string& key) const;
    // What the console calls it, and what is called that (its key too)
    std::string CalledBy(ItemId id) const;
    ItemId Called(const std::string& name) const;

    const std::vector<ItemDefinition>& All() const { return m_items; }
    const std::vector<std::string>& Warnings() const { return m_warnings; }
    ItemDefinition* Mutable(ItemId id);
    size_t Count() const { return m_items.size(); }

private:
    ItemId Add(ItemDefinition definition);

    std::vector<ItemDefinition> m_items; // index 0 is a placeholder for kInvalidItem
    std::unordered_map<std::string, ItemId> m_byKey;
    std::vector<std::string> m_warnings;
};

} // namespace pred
