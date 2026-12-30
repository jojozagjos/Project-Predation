#include "Engine/Core/JsonText.h"
#include "Engine/Net/BitStream.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/ItemAppearance.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/Net/Protocol.h"
#include "Game/Weapons/WeaponDatabase.h"
#include "Game/World/LabMap.h"
#include "Game/World/PaneBreak.h"
#include "Game/World/TestMap.h"
#include "Game/World/WorldObjects.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>

using namespace pred;

// Using items

namespace
{
std::filesystem::path ItemsFile()
{
    return std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json";
}

} // namespace

TEST_CASE("What an item's use does, by its name", "[items][use]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    const std::map<std::string, ItemUseKind> expected{{"medkit", ItemUseKind::Heal},
                                                      {"battery", ItemUseKind::Recharge},
                                                      {"keycard", ItemUseKind::Unlock},
                                                      {"flare", ItemUseKind::Flare},
                                                      {"radio", ItemUseKind::Tune}};
    for (const auto& [key, kind] : expected)
    {
        const ItemDefinition* item = items.Find(key);
        REQUIRE(item != nullptr);
        INFO(key);
        CHECK(item->use.kind == kind);
        CHECK(item->use.seconds > 0.2f);
        // A hand that moves, and comes back to where it started
        REQUIRE(item->use.motion.size() >= 3);
        CHECK(item->use.motion.front().t == 0.0f);
        CHECK(item->use.motion.back().t == 1.0f);
        CHECK(glm::length(item->use.motion.front().offset) < 0.001f);
    }
    CHECK(items.Find("medkit")->use.consumed);
    CHECK(items.Find("medkit")->use.amount > 20.0f);
    CHECK_FALSE(items.Find("keycard")->use.consumed);
    // A flare is struck and then thrown
    const ItemUse& flare = items.Find("flare")->use;
    REQUIRE_FALSE(flare.secondMotion.empty());
    CHECK(glm::distance(flare.motion.back().offset, flare.secondMotion.front().offset) < 0.001f);
    CHECK(flare.amount >= 30.0f);
}

TEST_CASE("Every item worked by hand has the pieces its use moves", "[items][use][models]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(ItemsFile().parent_path() / "weapons.json"));
    int moving = 0;
    for (const ItemDefinition& item : items.All())
    {
        if (item.key.empty() || weapons.ForItem(item.key) != kInvalidWeapon)
        {
            continue;
        }
        INFO(item.key);
        // Only what there is something to do with
        if (item.use.kind == ItemUseKind::None)
        {
            CHECK(item.use.motion.empty());
            continue;
        }
        CHECK(item.use.motion.size() >= 3);
        const std::vector<ItemPart> parts = ItemParts(item, nullptr, nullptr);
        for (const ItemUse::Piece& piece : item.use.pieces)
        {
            INFO(piece.name);
            CHECK(std::any_of(parts.begin(), parts.end(), [&](const ItemPart& part) { return part.moves == piece.name; }));
            // At rest to begin with
            REQUIRE(piece.motion.size() >= 2);
            CHECK(glm::length(piece.motion.front().offset) + glm::length(piece.motion.front().turn) < 1e-4f);
            // And at the end, unless it was used up: whole turns are rest too
            const ItemMotionKey& last = piece.motion.back();
            for (int k = 0; k < 3; ++k)
            {
                // A radio's knob stays a channel on
                CHECK(std::abs(std::remainder(last.turn[k], item.use.kind == ItemUseKind::Tune ? 45.0f : 180.0f)) < 1e-3f);
            }
            CHECK(glm::length(last.offset) < 1e-4f);
            ++moving;
        }
        // The left hand comes from nowhere and goes back there, and never off to somewhere past an arm's reach of it
        if (!item.use.left.empty())
        {
            CHECK(item.use.left.front().shown == 0.0f);
            CHECK(item.use.left.back().shown == 0.0f);
            for (const ItemMotionKey& key : item.use.left)
            {
                CHECK(glm::length(key.offset) < 0.45f);
            }
        }
    }
    CHECK(moving >= 3);
}

TEST_CASE("A piece of an item turns about its own hinge", "[items][use][models]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    const std::vector<ItemPart> parts = ItemParts(*items.Find("medkit"), nullptr, nullptr);
    const auto lid = std::find_if(parts.begin(), parts.end(), [](const ItemPart& part) { return part.moves == "lid"; });
    REQUIRE(lid != parts.end());
    // Along its back edge
    CHECK(lid->pivot.z > 0.07f);
    CHECK(std::abs(lid->pivot.y) < 0.01f);
}

TEST_CASE("A use as it is partway", "[items][use]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    const ItemUse& kit = items.Find("medkit")->use;
    const auto lidAt = [&](float t)
    {
        const ItemPose pose = PoseOf(kit, false, t);
        const auto lid = std::find_if(pose.pieces.begin(), pose.pieces.end(), [](const ItemPose::Piece& piece) { return piece.name == "lid"; });
        REQUIRE(lid != pose.pieces.end());
        return lid->turn.x;
    };
    CHECK(lidAt(0.0f) == Catch::Approx(0.0f));
    CHECK(lidAt(0.28f) > 90.0f);
    CHECK(PoseOf(kit, false, 0.28f).left > 0.9f);
    CHECK(PoseOf(kit, false, 0.28f).shown);
    CHECK(PoseOf(kit, false, 0.28f).place == Catch::Approx(0.0f));
    // The case put down, its cartridge home in the raised arm
    const ItemPose home = PoseOf(kit, false, 0.6f);
    CHECK_FALSE(home.shown);
    CHECK(home.arm == Catch::Approx(1.0f));
    CHECK(home.place == Catch::Approx(2.0f));
    CHECK(home.out == Catch::Approx(0.0f).margin(0.001f));
    CHECK(PoseOf(kit, false, 1.0f).arm == Catch::Approx(0.0f));
    // Used up, it is gone from the hand
    CHECK_FALSE(PoseOf(kit, false, 1.0f).shown);
    // A flare being thrown has lost its cap already
    const ItemPose thrown = PoseOf(items.Find("flare")->use, true, 0.3f);
    REQUIRE(thrown.pieces.size() == 1);
    CHECK_FALSE(thrown.pieces.front().shown);
    CHECK(thrown.left == 0.0f);
}

TEST_CASE("A use's motion is eased between its keys", "[items][use]")
{
    std::vector<ItemMotionKey> keys{{0.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
                                    {0.5f, {0.2f, 0.4f, 0.0f}, {90.0f, 0.0f, 0.0f}},
                                    {1.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}};
    CHECK(SampleMotion(keys, 0.5f).offset.y == Catch::Approx(0.4f));
    CHECK(SampleMotion(keys, 0.25f).offset.y == Catch::Approx(0.2f));
    CHECK(SampleMotion(keys, 0.125f).offset.y < 0.1f);
    CHECK(SampleMotion(keys, 2.0f).offset.y == Catch::Approx(0.0f));
    CHECK(glm::length(SampleMotion({}, 0.5f).offset) == 0.0f);
}

TEST_CASE("Data files are written the way a person would write them", "[json]")
{
    const nlohmann::json value = {
        {"offset", {-0.10599999874830246, 0.0, 1.5}},
        {"name", "flare"},
        {"keys", nlohmann::json::array({nlohmann::json::array({0.0, 1.0}), nlohmann::json::array({0.5, 2.25})})}};
    const std::string text = JsonText(value);
    INFO(text);
    CHECK(text.find("[-0.106, 0.0, 1.5]") != std::string::npos);
    CHECK(text.find("0.10599999") == std::string::npos);
    CHECK(text.find("[0.5, 2.25]") != std::string::npos);
    const nlohmann::json back = nlohmann::json::parse(text);
    CHECK(back["offset"][0].get<double>() == Catch::Approx(-0.106));
    CHECK(back["name"] == "flare");
}

TEST_CASE("Using an item, a flare thrown and a door unlocked travel intact", "[items][net][protocol]")
{
    ItemUseMessage sent;
    sent.phase = ItemUseMessage::Throw;
    sent.item = 5;
    sent.target = 2;
    sent.door = 300;
    sent.position = {3.0f, 1.2f, -4.0f};
    sent.velocity = {0.0f, 2.5f, 11.0f};
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::ItemUse);
    WriteItemUse(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    MessageType type = MessageType::Count;
    REQUIRE(ReadMessageHeader(reader, type));
    CHECK(type == MessageType::ItemUse);
    ItemUseMessage received;
    REQUIRE(ReadItemUse(reader, received));
    CHECK(received.phase == ItemUseMessage::Throw);
    CHECK(received.item == 5);
    CHECK(received.target == 2);
    CHECK(received.door == 300);
    CHECK(glm::distance(received.position, sent.position) < 0.02f);
    CHECK(glm::distance(received.velocity, sent.velocity) < 0.2f);

    for (const WorldEventKind kind : {WorldEventKind::ItemUsed, WorldEventKind::FlareThrown, WorldEventKind::DoorUnlocked})
    {
        WorldEventMessage event;
        event.kind = kind;
        event.player = 3;
        event.item = 4;
        event.index = kind == WorldEventKind::DoorUnlocked ? 12 : 1;
        event.other = 2;
        event.amount = 45.0f;
        event.position = {1.0f, 2.0f, 3.0f};
        event.direction = {0.0f, 3.0f, 8.0f};
        BitWriter eventWriter;
        WriteMessageHeader(eventWriter, MessageType::WorldEvent);
        WriteWorldEvent(eventWriter, event);
        const std::vector<uint8_t>& eventBytes = eventWriter.Finish();
        BitReader eventReader(eventBytes.data(), eventBytes.size());
        MessageType eventType = MessageType::Count;
        REQUIRE(ReadMessageHeader(eventReader, eventType));
        WorldEventMessage back;
        REQUIRE(ReadWorldEvent(eventReader, back));
        CHECK(back.kind == kind);
        CHECK(back.player == 3);
        if (kind == WorldEventKind::DoorUnlocked)
        {
            CHECK(back.index == 12);
        }
        else
        {
            CHECK(back.amount == Catch::Approx(45.0f).margin(0.2f));
        }
        if (kind == WorldEventKind::ItemUsed)
        {
            CHECK(back.item == 4);
            CHECK(back.index == 1);
            CHECK(back.other == 2);
        }
        if (kind == WorldEventKind::FlareThrown)
        {
            CHECK(glm::distance(back.position, event.position) < 0.02f);
        }
    }
}

TEST_CASE("A window broken is told whole: which, where, and whether it was only being caught up on", "[net][windows]")
{
    WorldEventMessage event;
    event.kind = WorldEventKind::WindowBroken;
    event.index = 1207;
    event.quiet = true;
    event.position = {41.0f, 2.5f, -88.0f};
    event.direction = {0.0f, 1.0f, 9.0f};
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::WorldEvent);
    WriteWorldEvent(writer, event);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    MessageType type = MessageType::Count;
    REQUIRE(ReadMessageHeader(reader, type));
    WorldEventMessage back;
    REQUIRE(ReadWorldEvent(reader, back));
    CHECK(back.kind == WorldEventKind::WindowBroken);
    CHECK(back.index == 1207);
    CHECK(back.quiet);
    CHECK(glm::distance(back.position, event.position) < 0.05f);
    CHECK(glm::distance(back.direction, event.direction) < 0.3f);
}

TEST_CASE("How far the ice has cracked is told whole, and how thick the gas was that went up", "[net][ice]")
{
    const WorldEventKind kind = GENERATE(WorldEventKind::IceCracked, WorldEventKind::GasLit);
    WorldEventMessage event;
    event.kind = kind;
    event.index = 13;
    event.amount = 1.0f;
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::WorldEvent);
    WriteWorldEvent(writer, event);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    MessageType type = MessageType::Count;
    REQUIRE(ReadMessageHeader(reader, type));
    WorldEventMessage back;
    REQUIRE(ReadWorldEvent(reader, back));
    CHECK(back.kind == kind);
    CHECK(back.index == 13);
    CHECK_FALSE(back.quiet);
    CHECK(back.amount == 1.0f);
}

TEST_CASE("Every item is taken out and put away in a way of its own", "[items]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(ItemsFile().parent_path() / "weapons.json"));
    std::vector<const ItemDefinition*> held;
    for (const ItemDefinition& item : items.All())
    {
        if (item.id == kInvalidItem || weapons.ForItem(item.key) != kInvalidWeapon)
        {
            continue;
        }
        INFO(item.key);
        REQUIRE(item.draw.motion.size() >= 3);
        REQUIRE(item.stow.motion.size() >= 3);
        CHECK(item.draw.seconds < 1.3f);
        CHECK(item.stow.seconds < 0.7f);
        // From out of sight to just as it is held, and back
        for (const ItemUse* move : {&item.draw, &item.stow})
        {
            CHECK(move->motion.front().t == 0.0f);
            CHECK(move->motion.back().t == 1.0f);
        }
        const ItemMotionKey& up = item.draw.motion.back();
        const ItemMotionKey& down = item.stow.motion.front();
        // Whole turns are no turn
        CHECK(glm::length(up.offset) + glm::length(glm::mod(up.turn, 360.0f)) == 0.0f);
        CHECK(glm::length(down.offset) + glm::length(down.turn) == 0.0f);
        CHECK(item.draw.motion.front().offset.y < -0.15f);
        CHECK(item.stow.motion.back().offset.y < -0.2f);
        held.push_back(&item);
    }
    CHECK(held.size() > 30);
    // No two alike
    const auto apart = [](const ItemUse& a, const ItemUse& b)
    {
        float most = 0.0f;
        for (int i = 0; i <= 10; ++i)
        {
            const ItemMotionKey x = SampleMotion(a.motion, static_cast<float>(i) * 0.1f);
            const ItemMotionKey y = SampleMotion(b.motion, static_cast<float>(i) * 0.1f);
            most = std::max(most, glm::distance(x.offset, y.offset) * 100.0f + glm::distance(x.turn, y.turn));
        }
        return most;
    };
    for (size_t i = 0; i < held.size(); ++i)
    {
        for (size_t k = i + 1; k < held.size(); ++k)
        {
            INFO(held[i]->key << " and " << held[k]->key);
            CHECK(apart(held[i]->draw, held[k]->draw) > 12.0f);
            CHECK(apart(held[i]->stow, held[k]->stow) > 6.0f);
        }
    }
}

TEST_CASE("What moves on an item as it is taken out is in its model and ends where it belongs", "[items]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    int moving = 0;
    for (const ItemDefinition& item : items.All())
    {
        for (const ItemUse* move : {&item.draw, &item.stow})
        {
            for (const ItemUse::Piece& piece : move->pieces)
            {
                INFO(item.key << " " << piece.name);
                const std::vector<ItemPart> parts = ItemParts(item, nullptr, nullptr);
                CHECK(std::any_of(parts.begin(), parts.end(), [&](const ItemPart& part) { return part.moves == piece.name; }));
                REQUIRE(piece.motion.size() >= 2);
                const ItemMotionKey& held = move == &item.draw ? piece.motion.back() : piece.motion.front();
                CHECK(glm::length(held.offset) + glm::length(glm::mod(held.turn, 360.0f)) == 0.0f);
                ++moving;
            }
        }
    }
    CHECK(moving >= 10);
}

TEST_CASE("One move of an item runs into the next without a jump", "[items]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(ItemsFile()));
    const ItemUse& draw = items.Find("wide_tracker")->draw;
    const ItemPose half = PoseOf(draw, false, 0.4f);
    const ItemPose rest;
    REQUIRE_FALSE(half.pieces.empty());
    // From just where it was, to just where it goes
    const ItemPose first = BlendPoses(half, rest, 0.0f);
    CHECK(glm::distance(first.offset, half.offset) < 1e-4f);
    CHECK(first.left == Catch::Approx(half.left));
    REQUIRE(first.pieces.size() == half.pieces.size());
    const auto turn = [](const glm::vec3& degrees) { return glm::quat(glm::radians(degrees)); };
    CHECK(std::abs(glm::dot(turn(first.pieces[0].turn), turn(half.pieces[0].turn))) > 0.999f);
    const ItemPose last = BlendPoses(half, rest, 1.0f);
    CHECK(glm::length(last.offset) < 1e-4f);
    CHECK(std::abs(glm::dot(turn(last.pieces[0].turn), turn(glm::vec3(0.0f)))) > 0.999f);
    // The next one of what was used up is not seen until the hand is down
    ItemPose gone;
    gone.shown = false;
    CHECK_FALSE(BlendPoses(gone, rest, 0.5f).shown);
    CHECK(BlendPoses(gone, rest, 1.0f).shown);
}

TEST_CASE("A pane of glass cracks into pieces that fill it exactly, and all of them come down", "[windows][glass]")
{
    const glm::vec2 half{1.1f, 0.7f};
    for (uint32_t seed = 1; seed < 40; ++seed)
    {
        const glm::vec2 struck{(static_cast<float>(seed % 7u) - 3.0f) * 0.4f, (static_cast<float>(seed % 5u) - 2.0f) * 0.4f};
        const std::vector<std::vector<glm::vec2>> pieces = PaneBreak::Pieces(half, struck, seed);
        float area = 0.0f;
        for (const std::vector<glm::vec2>& piece : pieces)
        {
            float twice = 0.0f;
            for (size_t k = 0; k < piece.size(); ++k)
            {
                const glm::vec2& a = piece[k];
                const glm::vec2& b = piece[(k + 1) % piece.size()];
                twice += a.x * b.y - a.y * b.x;
                CHECK(std::abs(a.x) <= half.x + 1.0e-3f);
                CHECK(std::abs(a.y) <= half.y + 1.0e-3f);
            }
            area += std::abs(twice) * 0.5f;
        }
        INFO("seed " << seed << ", " << pieces.size() << " pieces");
        CHECK(pieces.size() > 20);
        CHECK(pieces.size() < 160);
        CHECK(area == Catch::Approx(4.0f * half.x * half.y).epsilon(0.02));
    }

    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    PaneBreak::Sheet sheet;
    sheet.centre = {0.0f, 1.5f, 0.0f};
    sheet.size = half * 2.0f;
    for (const bool burst : {false, true})
    {
        PaneBreak pane(scene, meshes, sheet, {0.2f, 1.6f, 0.0f}, 1.0f, burst, 7);
        std::vector<PaneBreak::Landing> landed;
        // Not all at once
        for (int i = 0; i < 12; ++i)
        {
            pane.Update(1.0f / 60.0f, 9.81f, landed);
        }
        CHECK(static_cast<int>(landed.size()) < pane.PieceCount() / 2);
        bool falling = true;
        for (int i = 0; i < 600 && falling; ++i)
        {
            falling = pane.Update(1.0f / 60.0f, 9.81f, landed);
        }
        CHECK_FALSE(falling);
        CHECK(pane.Standing() == (static_cast<int>(landed.size()) < pane.PieceCount()));
        CHECK_FALSE((burst && pane.Standing()));
        if (!burst)
        {
            // Shot, a hole in it and most of it still up; shot again, a second hole
            const float before = pane.StandingShare();
            CHECK(before > 0.5f);
            CHECK(before < 0.99f);
            CHECK_FALSE(pane.Shot({0.2f, 1.6f, -1.0f}, {0.2f, 1.6f, 1.0f}));
            CHECK(pane.Shot({-0.8f, 1.2f, -1.0f}, {-0.8f, 1.2f, 1.0f}));
            CHECK(pane.StandingShare() < before);
        }
        // And what the frame held, knocked out of it
        pane.LetGo();
        for (int i = 0; i < 600 && pane.Update(1.0f / 60.0f, 9.81f, landed); ++i)
        {
        }
        CHECK_FALSE(pane.Standing());
        CHECK(static_cast<int>(landed.size()) == pane.PieceCount());
    }
}

TEST_CASE("Which building's power went out, or came back, is told whole", "[net][power]")
{
    const bool out = GENERATE(true, false);
    WorldEventMessage event;
    event.kind = WorldEventKind::PowerCut;
    event.index = 11;
    event.flag = out;
    event.quiet = !out;
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::WorldEvent);
    WriteWorldEvent(writer, event);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    MessageType type = MessageType::Count;
    REQUIRE(ReadMessageHeader(reader, type));
    WorldEventMessage back;
    REQUIRE(ReadWorldEvent(reader, back));
    CHECK(back.kind == WorldEventKind::PowerCut);
    CHECK(back.index == 11);
    CHECK(back.flag == out);
    CHECK(back.quiet == !out);
}
