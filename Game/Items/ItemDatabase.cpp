#include "Game/Items/ItemDatabase.h"
#include "Engine/Core/JsonText.h"

#include "Engine/Core/Log.h"

#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace pred
{
namespace
{
ItemShape ParseShape(const std::string& text)
{
    if (text == "cylinder")
    {
        return ItemShape::Cylinder;
    }
    if (text == "sphere")
    {
        return ItemShape::Sphere;
    }
    return ItemShape::Box;
}

glm::vec3 ReadVec3(const nlohmann::json& node, const glm::vec3& fallback)
{
    if (!node.is_array() || node.size() != 3)
    {
        return fallback;
    }
    return glm::vec3(node[0].get<float>(), node[1].get<float>(), node[2].get<float>());
}

} // namespace

ItemId ItemDatabase::Add(ItemDefinition definition)
{
    if (m_items.empty())
    {
        m_items.push_back(ItemDefinition{});
    }
    if (definition.key.empty())
    {
        PRED_LOG_ERROR(Gameplay, "Item definition has no key, ignored");
        return kInvalidItem;
    }
    if (const auto it = m_byKey.find(definition.key); it != m_byKey.end())
    {
        PRED_LOG_WARN(Gameplay, "Duplicate item key '{}', replacing the earlier definition",
                      definition.key);
        definition.id = it->second;
        m_items[static_cast<size_t>(definition.id)] = definition;
        return definition.id;
    }

    definition.id = static_cast<ItemId>(m_items.size());
    m_byKey[definition.key] = definition.id;
    m_items.push_back(std::move(definition));
    return m_items.back().id;
}

namespace
{
// A motion as it is written
std::vector<ItemMotionKey> ReadMotion(const nlohmann::json& keys)
{
    std::vector<ItemMotionKey> motion;
    if (!keys.is_array())
    {
        return motion;
    }
    for (const nlohmann::json& key : keys)
    {
        if (!key.is_array() || key.size() < 7)
        {
            continue;
        }
        ItemMotionKey read;
        read.t = std::clamp(key[0].get<float>(), 0.0f, 1.0f);
        read.offset = {key[1].get<float>(), key[2].get<float>(), key[3].get<float>()};
        read.turn = {key[4].get<float>(), key[5].get<float>(), key[6].get<float>()};
        read.shown = key.size() > 7 ? key[7].get<float>() : 1.0f;
        motion.push_back(read);
    }
    std::sort(motion.begin(), motion.end(), [](const ItemMotionKey& a, const ItemMotionKey& b) { return a.t < b.t; });
    return motion;
}

// The left hand's: when, how far it has come, and the point on the item
std::vector<ItemMotionKey> ReadLeft(const nlohmann::json& keys)
{
    std::vector<ItemMotionKey> motion;
    for (const nlohmann::json& key : keys)
    {
        if (key.is_array() && key.size() == 5)
        {
            motion.push_back({key[0].get<float>(), {key[2].get<float>(), key[3].get<float>(), key[4].get<float>()}, glm::vec3(0.0f), key[1].get<float>()});
        }
    }
    return motion;
}

// How it is moved, its pieces, the left hand and what is heard
void ReadHandling(const nlohmann::json& from, ItemUse& out)
{
    out.motion = ReadMotion(from.value("motion", nlohmann::json::array()));
    const nlohmann::json pieces = from.value("pieces", nlohmann::json::object());
    for (const auto& [name, keys] : pieces.items())
    {
        out.pieces.push_back({name, ReadMotion(keys)});
    }
    out.left = ReadLeft(from.value("left", nlohmann::json::array()));
    const std::string grip = from.value("left_grip", std::string());
    out.leftGrip = grip == "fist" ? WorkGrip::Fist : grip == "point" ? WorkGrip::Point : WorkGrip::Pinch;
    for (const nlohmann::json& cue : from.value("sounds", nlohmann::json::array()))
    {
        out.cues.push_back({cue.value("at", 0.0f), cue.value("sound", std::string()), ReadVec3(cue.value("push", nlohmann::json()), {-0.08f, 0.0f, 0.04f})});
    }
    if (const auto port = from.find("port"); port != from.end())
    {
        out.port.pieces = port->value("pieces", std::vector<std::string>());
        out.port.nose = ReadVec3(port->value("nose", nlohmann::json()), glm::vec3(0.0f));
        out.port.ready = ReadVec3(port->value("ready", nlohmann::json()), glm::vec3(0.0f));
        out.port.away = ReadVec3(port->value("away", nlohmann::json()), glm::vec3(0.0f));
        for (const nlohmann::json& key : port->value("keys", nlohmann::json::array()))
        {
            if (key.is_array() && key.size() == 5)
            {
                out.portMotion.push_back({key[0].get<float>(), {key[1].get<float>(), key[2].get<float>(), key[3].get<float>()}, glm::vec3(0.0f), key[4].get<float>()});
            }
        }
    }
}

nlohmann::json WriteMotion(const std::vector<ItemMotionKey>& motion)
{
    nlohmann::json keys = nlohmann::json::array();
    for (const ItemMotionKey& key : motion)
    {
        keys.push_back({key.t, key.offset.x, key.offset.y, key.offset.z, key.turn.x, key.turn.y, key.turn.z});
        if (key.shown < 1.0f)
        {
            keys.back().push_back(key.shown);
        }
    }
    return keys;
}

} // namespace

const char* ItemUseKindName(ItemUseKind kind)
{
    switch (kind)
    {
    case ItemUseKind::Heal:
        return "heal";
    case ItemUseKind::Recharge:
        return "recharge";
    case ItemUseKind::Unlock:
        return "unlock";
    case ItemUseKind::Flare:
        return "flare";
    case ItemUseKind::Tune:
        return "tune";
    case ItemUseKind::None:
        break;
    }
    return "none";
}

ItemUseKind ItemUseKindFromString(const std::string& name)
{
    for (const ItemUseKind kind : {ItemUseKind::Heal, ItemUseKind::Recharge, ItemUseKind::Unlock, ItemUseKind::Flare,
                                   ItemUseKind::Tune})
    {
        if (name == ItemUseKindName(kind))
        {
            return kind;
        }
    }
    return ItemUseKind::None;
}

ItemMotionKey SampleMotion(const std::vector<ItemMotionKey>& keys, float t)
{
    if (keys.empty())
    {
        return ItemMotionKey{};
    }
    t = std::clamp(t, 0.0f, 1.0f);
    if (t <= keys.front().t)
    {
        return keys.front();
    }
    for (size_t i = 1; i < keys.size(); ++i)
    {
        if (t <= keys[i].t)
        {
            const float span = std::max(keys[i].t - keys[i - 1].t, 1e-4f);
            const float u = (t - keys[i - 1].t) / span;
            const float u2 = u * u;
            const float u3 = u2 * u;
            // Straight on through a key on its way, at rest where it turns back, and never past one
            const auto along = [&](const auto& value)
            {
                const auto slope = [&](size_t k)
                {
                    if (k == 0 || k + 1 >= keys.size())
                    {
                        return 0.0f;
                    }
                    const float h0 = std::max(keys[k].t - keys[k - 1].t, 1e-4f);
                    const float h1 = std::max(keys[k + 1].t - keys[k].t, 1e-4f);
                    const float d0 = (value(keys[k]) - value(keys[k - 1])) / h0;
                    const float d1 = (value(keys[k + 1]) - value(keys[k])) / h1;
                    if (d0 * d1 <= 0.0f)
                    {
                        return 0.0f;
                    }
                    const float w0 = 2.0f * h1 + h0;
                    const float w1 = h1 + 2.0f * h0;
                    return (w0 + w1) / (w0 / d0 + w1 / d1);
                };
                return value(keys[i - 1]) * (2.0f * u3 - 3.0f * u2 + 1.0f) + slope(i - 1) * span * (u3 - 2.0f * u2 + u) +
                       value(keys[i]) * (3.0f * u2 - 2.0f * u3) + slope(i) * span * (u3 - u2);
            };
            ItemMotionKey out;
            out.t = t;
            for (int axis = 0; axis < 3; ++axis)
            {
                out.offset[axis] = along([axis](const ItemMotionKey& key) { return key.offset[axis]; });
                out.turn[axis] = along([axis](const ItemMotionKey& key) { return key.turn[axis]; });
            }
            out.shown = along([](const ItemMotionKey& key) { return key.shown; });
            return out;
        }
    }
    return keys.back();
}

ItemPose BlendPoses(const ItemPose& from, const ItemPose& to, float share)
{
    const auto turned = [share](const glm::vec3& a, const glm::vec3& b)
    {
        return glm::degrees(glm::eulerAngles(glm::slerp(glm::quat(glm::radians(a)), glm::quat(glm::radians(b)), share)));
    };
    ItemPose out;
    out.move = to.move;
    out.offset = glm::mix(from.offset, to.offset, share);
    out.turn = turned(from.turn, to.turn);
    // Another one in place of what has gone comes into sight with the hand down
    out.shown = to.shown && (from.shown || share > 0.9f);
    // Each move brings the other hand over from nothing itself
    out.left = std::min(from.left * (1.0f - share) + to.left, 1.0f);
    out.leftAt = from.left <= 0.001f ? to.leftAt : to.left <= 0.001f ? from.leftAt : glm::mix(from.leftAt, to.leftAt, share);
    out.leftGrip = from.left * (1.0f - share) > to.left * share ? from.leftGrip : to.leftGrip;
    out.port = to.port != nullptr ? to.port : from.port;
    out.place = glm::mix(from.place, to.place, share);
    out.out = glm::mix(from.out, to.out, share);
    out.twist = glm::mix(from.twist, to.twist, share);
    out.arm = glm::mix(from.arm, to.arm, share);
    out.onOther = to.onOther || (from.onOther && share < 1.0f);
    const auto named = [](const ItemPose& pose, const std::string& name)
    {
        for (const ItemPose::Piece& piece : pose.pieces)
        {
            if (piece.name == name)
            {
                return piece;
            }
        }
        return ItemPose::Piece{name};
    };
    for (const ItemPose* pose : {&from, &to})
    {
        for (const ItemPose::Piece& piece : pose->pieces)
        {
            if (std::any_of(out.pieces.begin(), out.pieces.end(), [&](const ItemPose::Piece& each) { return each.name == piece.name; }))
            {
                continue;
            }
            const ItemPose::Piece a = named(from, piece.name);
            const ItemPose::Piece b = named(to, piece.name);
            out.pieces.push_back({piece.name, glm::mix(a.offset, b.offset, share), turned(a.turn, b.turn), share < 0.5f ? a.shown : b.shown});
        }
    }
    return out;
}

ItemPose PoseOf(const ItemUse& use, bool second, float t)
{
    ItemPose pose;
    const ItemMotionKey whole = SampleMotion(second ? use.secondMotion : use.motion, t);
    pose.move = second ? &use.secondMotion : &use.motion;
    pose.offset = whole.offset;
    pose.turn = whole.turn;
    pose.shown = whole.shown > 0.5f;
    // A flare thrown is still without its cap; anything else's second half leaves its pieces alone
    const float pieceAt = !second ? t : use.kind == ItemUseKind::Flare ? 1.0f : 0.0f;
    for (const ItemUse::Piece& piece : use.pieces)
    {
        const ItemMotionKey key = SampleMotion(piece.motion, pieceAt);
        pose.pieces.push_back({piece.name, key.offset, key.turn, key.shown > 0.5f});
    }
    if (!second && !use.left.empty())
    {
        const ItemMotionKey hand = SampleMotion(use.left, t);
        pose.left = hand.shown;
        pose.leftAt = hand.offset;
        pose.leftGrip = use.leftGrip;
    }
    if (!second && !use.portMotion.empty())
    {
        const ItemMotionKey port = SampleMotion(use.portMotion, t);
        pose.port = &use.port;
        pose.place = port.offset.x;
        pose.out = port.offset.y;
        pose.twist = port.offset.z;
        pose.arm = port.shown;
    }
    return pose;
}

bool ItemDatabase::LoadFromFile(const std::filesystem::path& file)
{
    std::ifstream stream(file);
    if (!stream.is_open())
    {
        PRED_LOG_WARN(Gameplay, "Item database not found, using built-in items: {}", file.string());
        AddBuiltinDefaults();
        return false;
    }

    const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false, true);
    if (json.is_discarded() || !json.contains("items") || !json["items"].is_array())
    {
        PRED_LOG_ERROR(Gameplay, "Item database is invalid (expected {{\"items\": [...]}}): {}",
                       file.string());
        AddBuiltinDefaults();
        return false;
    }

    m_items.clear();
    m_byKey.clear();

    for (const auto& entry : json["items"])
    {
        if (!entry.is_object() || !entry.contains("key"))
        {
            PRED_LOG_WARN(Gameplay, "Item entry without a key, ignored");
            continue;
        }

        ItemDefinition definition;
        definition.key = entry["key"].get<std::string>();
        for (const std::string& key :
             UnknownKeys(entry, {"key", "handle", "name", "max_stack", "mass", "shape", "size", "color", "roughness", "metallic",
                                 "emissive", "hold_offset", "hold_rotation", "hold_hand", "hold_support", "hold_at", "hold_grip", "use", "draw", "stow", "device", "body", "loadout", "blurb", "two_handed", "water", "job"}))
        {
            m_warnings.push_back(definition.key + ": " + key);
            PRED_LOG_WARN(Gameplay, "items.json: '{}' has a key nothing reads, '{}' -- a typo?", definition.key, key);
        }
        if (const auto use = entry.find("use"); use != entry.end())
        {
            for (const std::string& key :
                 UnknownKeys(*use, {"kind", "seconds", "amount", "consumed", "start_sound", "done_sound", "motion",
                                    "second_seconds", "second_motion", "second_sound", "pieces", "left", "left_grip", "sounds", "port"}))
            {
                m_warnings.push_back(definition.key + ".use: " + key);
                PRED_LOG_WARN(Gameplay, "items.json: '{}' use has a key nothing reads, '{}' -- a typo?", definition.key, key);
            }
        }
        definition.name = entry.value("name", definition.key);
        definition.maxStack = std::max(1, entry.value("max_stack", 1));
        definition.mass = entry.value("mass", 1.0f);
        definition.water = std::max(entry.value("water", 2.0f), 0.05f);
        definition.shape = ParseShape(entry.value("shape", std::string("box")));
        definition.roughness = entry.value("roughness", 0.7f);
        definition.metallic = entry.value("metallic", 0.0f);
        definition.emissive = entry.value("emissive", 0.0f);
        if (entry.contains("size"))
        {
            definition.size = ReadVec3(entry["size"], definition.size);
        }
        if (entry.contains("color"))
        {
            definition.color = ReadVec3(entry["color"], definition.color);
        }
        if (entry.contains("hold_offset"))
        {
            definition.holdOffset = ReadVec3(entry["hold_offset"], definition.holdOffset);
        }
        if (entry.contains("hold_rotation"))
        {
            definition.holdRotation = ReadVec3(entry["hold_rotation"], definition.holdRotation);
        }
        if (entry.contains("hold_hand"))
        {
            definition.holdHand = ReadVec3(entry["hold_hand"], definition.holdHand);
        }
        if (entry.contains("hold_support"))
        {
            definition.holdSupport = ReadVec3(entry["hold_support"], glm::vec3(0.0f));
        }
        if (entry.contains("handle"))
        {
            definition.handle = ReadVec3(entry["handle"], glm::vec3(0.0f));
        }
        if (entry.contains("hold_at"))
        {
            definition.holdAt = ReadVec3(entry["hold_at"], glm::vec3(0.0f));
        }
        if (const std::string grip = entry.value("hold_grip", std::string()); !grip.empty())
        {
            definition.holdGrip = grip == "fist" ? HoldGrip::Fist : grip == "edge" ? HoldGrip::Edge : HoldGrip::Side;
        }
        definition.device = entry.value("device", std::string());
        definition.body = entry.value("body", std::string());
        definition.loadoutMax = std::max(0, entry.value("loadout", 0));
        definition.job = entry.value("job", false);
        definition.blurb = entry.value("blurb", std::string());
        definition.twoHanded = entry.value("two_handed", false);
        for (const auto& [name, out] : {std::pair{"draw", &definition.draw}, std::pair{"stow", &definition.stow}})
        {
            if (const auto move = entry.find(name); move != entry.end() && move->is_object())
            {
                out->seconds = std::max(move->value("seconds", 0.5f), 0.05f);
                ReadHandling(*move, *out);
            }
        }
        if (const auto use = entry.find("use"); use != entry.end() && use->is_object())
        {
            ItemUse& out = definition.use;
            out.kind = ItemUseKindFromString(use->value("kind", std::string("none")));
            out.seconds = std::max(use->value("seconds", 1.0f), 0.05f);
            out.amount = use->value("amount", 0.0f);
            out.consumed = use->value("consumed", false);
            out.startSound = use->value("start_sound", std::string());
            out.doneSound = use->value("done_sound", std::string());
            out.secondSeconds = std::max(use->value("second_seconds", 0.5f), 0.05f);
            out.secondSound = use->value("second_sound", std::string());
            out.secondMotion = ReadMotion(use->value("second_motion", nlohmann::json::array()));
            ReadHandling(*use, out);
            if (out.kind == ItemUseKind::None && use->contains("kind"))
            {
                PRED_LOG_WARN(Gameplay, "Item '{}' has a use of a kind nothing knows: '{}'", definition.key,
                              use->value("kind", std::string()));
            }
        }
        Add(std::move(definition));
    }

    PRED_LOG_INFO(Gameplay, "Loaded {} item definitions from {}", Count(), file.string());
    return Count() > 0;
}

void ItemDatabase::AddBuiltinDefaults()
{
    if (Count() > 0)
    {
        return;
    }
    ItemDefinition sample;
    sample.key = "sample_container";
    sample.name = "Sample Container";
    sample.color = {0.55f, 0.62f, 0.45f};
    Add(sample);
}

const ItemDefinition* ItemDatabase::Get(ItemId id) const
{
    if (id <= kInvalidItem || static_cast<size_t>(id) >= m_items.size())
    {
        return nullptr;
    }
    return &m_items[static_cast<size_t>(id)];
}

ItemDefinition* ItemDatabase::Mutable(ItemId id)
{
    if (id <= kInvalidItem || static_cast<size_t>(id) >= m_items.size())
    {
        return nullptr;
    }
    return &m_items[static_cast<size_t>(id)];
}

bool ItemDatabase::SaveHoldPlacements(const std::filesystem::path& file) const
{
    // Read, change two fields per item, write back
    nlohmann::json json;
    {
        std::ifstream stream(file);
        if (!stream.is_open())
        {
            PRED_LOG_ERROR(Gameplay, "Cannot open {} to write hold placements", file.string());
            return false;
        }
        try
        {
            stream >> json;
        }
        catch (const std::exception& error)
        {
            PRED_LOG_ERROR(Gameplay, "{} is not valid JSON: {}", file.string(), error.what());
            return false;
        }
    }

    const auto items = json.find("items");
    if (items == json.end() || !items->is_array())
    {
        PRED_LOG_ERROR(Gameplay, "{} has no 'items' array", file.string());
        return false;
    }

    const auto write = [](nlohmann::json& node, const char* key, const glm::vec3& value)
    { node[key] = nlohmann::json::array({value.x, value.y, value.z}); };

    for (nlohmann::json& entry : *items)
    {
        const std::string key = entry.value("key", std::string());
        const ItemDefinition* definition = Find(key);
        if (definition == nullptr)
        {
            continue;
        }
        write(entry, "hold_offset", definition->holdOffset);
        write(entry, "hold_rotation", definition->holdRotation);
        if (definition->holdHand != glm::vec3(0.0f) || entry.contains("hold_hand"))
        {
            write(entry, "hold_hand", definition->holdHand);
        }
        if (definition->use.kind != ItemUseKind::None && entry.contains("use"))
        {
            nlohmann::json& use = entry["use"];
            use["seconds"] = definition->use.seconds;
            use["motion"] = WriteMotion(definition->use.motion);
            if (!definition->use.secondMotion.empty())
            {
                use["second_seconds"] = definition->use.secondSeconds;
                use["second_motion"] = WriteMotion(definition->use.secondMotion);
            }
        }
    }

    std::ofstream out(file);
    if (!out.is_open())
    {
        PRED_LOG_ERROR(Gameplay, "Cannot write {}", file.string());
        return false;
    }
    out << JsonText(json);
    PRED_LOG_INFO(Gameplay, "Wrote hold placements to {}", file.string());
    return true;
}

ItemHold ItemDefinition::Hold() const
{
    ItemHold hold{holdOffset, holdRotation, holdHand, size, holdAt, holdSupport, HoldGrip::Side};
    if (twoHanded && !hold.support)
    {
        hold.support = holdAt;
    }
    if (holdGrip)
    {
        hold.grip = *holdGrip;
    }
    else if (!twoHanded && ((!device.empty() && device != "radio") || std::min({size.x, size.y, size.z}) < 0.03f))
    {
        hold.grip = HoldGrip::Edge;
    }
    else if (!twoHanded && shape == ItemShape::Cylinder)
    {
        hold.grip = HoldGrip::Fist;
    }
    return hold;
}

const ItemDefinition* ItemDatabase::Find(const std::string& key) const
{
    const auto it = m_byKey.find(key);
    return it == m_byKey.end() ? nullptr : Get(it->second);
}

std::string ItemDatabase::CalledBy(ItemId id) const
{
    const ItemDefinition* item = Get(id);
    if (item == nullptr)
    {
        return {};
    }
    std::string name;
    for (const char c : item->name.rfind("CIRRA ", 0) == 0 ? item->name.substr(6) : item->name)
    {
        name += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
    }
    // Its key where that is the shorter thing to type
    return item->key.rfind("res_", 0) == 0 || name.size() <= item->key.size() ? name : item->key;
}

ItemId ItemDatabase::Called(const std::string& name) const
{
    if (const ItemId id = IdOf(name); id != kInvalidItem)
    {
        return id;
    }
    for (const auto& [key, id] : m_byKey)
    {
        if (CalledBy(id) == name)
        {
            return id;
        }
    }
    return kInvalidItem;
}

ItemId ItemDatabase::IdOf(const std::string& key) const
{
    const auto it = m_byKey.find(key);
    return it == m_byKey.end() ? kInvalidItem : it->second;
}

} // namespace pred
