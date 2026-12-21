#include "Engine/Assets/ModelAsset.h"
#include "Engine/Core/Paths.h"
#include "Tools/ModelEditor/ModelEditor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace pred;

// The parts of the editor that are arithmetic
namespace
{
ModelEditor MakeEditorWithParts()
{
    ModelEditor editor;
    ModelAsset model;
    model.name = "picking";

    // Three boxes in a row down +Z, a quarter of a metre apart
    for (int i = 0; i < 3; ++i)
    {
        ModelPart part;
        part.name = "part" + std::to_string(i);
        part.shape = PartShape::Box;
        part.size = glm::vec3(0.1f);
        part.position = {0.0f, 0.0f, static_cast<float>(i) * 0.25f};
        model.parts.push_back(part);
    }

    ModelSocket grip;
    grip.name = "grip";
    grip.position = {0.0f, 0.0f, 0.25f};
    model.sockets.push_back(grip);

    editor.SetModelForTesting(std::move(model));
    return editor;
}

} // namespace

TEST_CASE("Clicking a part in the viewport selects that part", "[editor]")
{
    ModelEditor editor = MakeEditorWithParts();

    // Straight down the row from in front
    CHECK(editor.PartUnderRay({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}) == 2);

    // From behind, the far end of the row is nearest
    CHECK(editor.PartUnderRay({0.0f, 0.0f, -2.0f}, {0.0f, 0.0f, 1.0f}) == 0);

    // From the side, aimed at the middle box only
    CHECK(editor.PartUnderRay({2.0f, 0.0f, 0.25f}, {-1.0f, 0.0f, 0.0f}) == 1);

    // Past everything
    CHECK(editor.PartUnderRay({2.0f, 0.0f, 5.0f}, {-1.0f, 0.0f, 0.0f}) == -1);

    // A ray pointing away from the model finds nothing
    CHECK(editor.PartUnderRay({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, 1.0f}) == -1);
}

TEST_CASE("A hidden part cannot be clicked", "[editor]")
{
    ModelEditor editor = MakeEditorWithParts();
    REQUIRE(editor.PartUnderRay({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}) == 2);

    ModelAsset model = editor.Model();
    model.parts[2].visible = false;
    editor.SetModelForTesting(std::move(model));

    CHECK(editor.PartUnderRay({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}) == 1);
}

TEST_CASE("Turning the model takes the sockets with it", "[editor]")
{
    ModelEditor editor = MakeEditorWithParts();

    editor.TransformModel(glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {0.0f, 1.0f, 0.0f}));

    const ModelAsset& turned = editor.Model();
    REQUIRE(turned.sockets.size() == 1);
    // A quarter turn left about Y sends +Z off along +X
    CHECK(turned.sockets[0].position.x == Catch::Approx(0.25f).margin(0.001));
    CHECK(std::abs(turned.sockets[0].position.z) < 0.001f);

    CHECK(turned.parts[1].position.x == Catch::Approx(0.25f).margin(0.001));

    CHECK(editor.PartUnderRay({2.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}) == 2);
}

TEST_CASE("Rescaling the model rescales what is on it", "[editor]")
{
    ModelEditor editor = MakeEditorWithParts();
    editor.TransformModel(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)));

    const ModelAsset& scaled = editor.Model();
    CHECK(scaled.sockets[0].position.z == Catch::Approx(0.5f).margin(0.001));
    CHECK(scaled.parts[2].position.z == Catch::Approx(1.0f).margin(0.001));
}

TEST_CASE("Undo puts back what an edit changed", "[editor][undo]")
{
    // An editor without undo is one nobody dares experiment in
    ModelEditor editor = MakeEditorWithParts();
    const size_t before = editor.Model().parts.size();

    REQUIRE_FALSE(editor.CanUndo());
    REQUIRE_FALSE(editor.CanRedo());

    editor.PushUndo("a turn");
    editor.TransformModel(glm::translate(glm::mat4(1.0f), {0.0f, 1.0f, 0.0f}));
    CHECK(editor.Model().parts[0].position.y == Catch::Approx(1.0f).margin(0.001));

    REQUIRE(editor.CanUndo());
    REQUIRE(editor.Undo());
    CHECK(editor.Model().parts[0].position.y == Catch::Approx(0.0f).margin(0.001));
    CHECK(editor.Model().parts.size() == before);

    // Forward again
    REQUIRE(editor.CanRedo());
    REQUIRE(editor.Redo());
    CHECK(editor.Model().parts[0].position.y == Catch::Approx(1.0f).margin(0.001));
}

TEST_CASE("Undo has a floor and a ceiling", "[editor][undo]")
{
    ModelEditor editor = MakeEditorWithParts();

    CHECK_FALSE(editor.Undo());
    CHECK_FALSE(editor.Redo());

    for (int i = 0; i < 60; ++i)
    {
        editor.PushUndo("a change");
    }
    CHECK(editor.UndoDepth() <= 24);

    // Doing something new is what makes the way forward stop existing
    REQUIRE(editor.Undo());
    REQUIRE(editor.CanRedo());
    editor.PushUndo("something else");
    CHECK_FALSE(editor.CanRedo());
}

TEST_CASE("A socket can be selected and dragged along an axis", "[editor]")
{
    // Moving a grip is the single most common thing anyone does in here
    ModelEditor editor = MakeEditorWithParts();
    const glm::vec3 socketAt = editor.Model().sockets[0].position;

    // Straight at the socket from in front
    REQUIRE(editor.SelectUnderRay({socketAt.x, socketAt.y, socketAt.z + 1.0f}, {0.0f, 0.0f, -1.0f}));
    glm::vec3 selected{0.0f};
    REQUIRE(editor.SelectionPosition(selected));
    CHECK(glm::distance(selected, socketAt) < 0.001f);

    // Grab the X handle, which runs from the socket towards +X
    const glm::vec3 grabAt = socketAt + glm::vec3(ModelEditor::kHandleLength * 0.5f, 0.0f, 0.0f);
    REQUIRE(editor.BeginDrag(grabAt + glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, -1.0f, 0.0f}));
    CHECK(editor.Dragging());

    // Move the pointer ray along +X and the socket follows
    editor.UpdateDrag(grabAt + glm::vec3(0.2f, 1.0f, 0.0f), {0.0f, -1.0f, 0.0f});
    CHECK(editor.Model().sockets[0].position.x == Catch::Approx(socketAt.x + 0.2f).margin(0.005));
    // Only along that axis
    CHECK(editor.Model().sockets[0].position.y == Catch::Approx(socketAt.y).margin(0.001));
    CHECK(editor.Model().sockets[0].position.z == Catch::Approx(socketAt.z).margin(0.001));

    editor.EndDrag();
    CHECK_FALSE(editor.Dragging());

    // The drag recorded itself
    REQUIRE(editor.CanUndo());
    REQUIRE(editor.Undo());
    CHECK(editor.Model().sockets[0].position.x == Catch::Approx(socketAt.x).margin(0.001));
}

TEST_CASE("A click away from any handle selects instead of dragging", "[editor]")
{
    // The handles sit on top of the thing they move
    ModelEditor editor = MakeEditorWithParts();
    REQUIRE(editor.SelectUnderRay({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}));

    // Well off to the side of everything
    CHECK_FALSE(editor.BeginDrag({3.0f, 3.0f, 3.0f}, glm::normalize(glm::vec3(0.0f, -1.0f, 0.0f))));
    CHECK_FALSE(editor.Dragging());
}

TEST_CASE("The selection outline follows the part rather than its nominal size", "[editor]")
{
    // An imported mesh keeps its size at one
    ModelPart imported;
    imported.name = "imported";
    imported.shape = PartShape::Mesh;
    imported.size = glm::vec3(1.0f);
    for (const glm::vec3 corner : {glm::vec3(-0.03f, -0.02f, -0.2f), glm::vec3(0.03f, 0.02f, 0.2f),
                                   glm::vec3(0.0f, 0.0f, 0.0f)})
    {
        MeshVertex vertex;
        vertex.position = corner;
        imported.mesh.vertices.push_back(vertex);
    }
    imported.mesh.indices = {0, 1, 2};

    const AABB bounds = ModelEditor::PartBounds(imported);
    const glm::vec3 extent = bounds.max - bounds.min;
    INFO("outline came out " << extent.x << " by " << extent.y << " by " << extent.z);
    CHECK(extent.x == Catch::Approx(0.06f).margin(0.001));
    CHECK(extent.y == Catch::Approx(0.04f).margin(0.001));
    CHECK(extent.z == Catch::Approx(0.4f).margin(0.001));

    ModelPart box;
    box.shape = PartShape::Box;
    box.size = {0.2f, 0.3f, 0.4f};
    const AABB boxBounds = ModelEditor::PartBounds(box);
    CHECK((boxBounds.max - boxBounds.min).y == Catch::Approx(0.3f).margin(0.001));
}

TEST_CASE("The editor takes a model file dropped on the window", "[editor][import]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    SECTION("only files it can actually read")
    {
        CHECK(ModelEditor::IsImportableModel("weapon.glb"));
        CHECK(ModelEditor::IsImportableModel("weapon.obj"));
        CHECK(ModelEditor::IsImportableModel("weapon.gltf"));
        CHECK(ModelEditor::IsImportableModel("WEAPON.GLB"));
        CHECK(ModelEditor::IsImportableModel("Weapon.Obj"));
        CHECK_FALSE(ModelEditor::IsImportableModel("notes.txt"));
        CHECK_FALSE(ModelEditor::IsImportableModel("texture.png"));
        CHECK_FALSE(ModelEditor::IsImportableModel("model.json"));
        CHECK_FALSE(ModelEditor::IsImportableModel("no_extension"));
    }

    SECTION("a dropped model arrives with its parts and its name")
    {
        const std::filesystem::path source =
            std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Models" / "Source" / "Weapons" /
            "beretta_92fs.glb";
        REQUIRE(std::filesystem::exists(source));

        ModelEditor editor;
        REQUIRE(editor.DropFile(source.string()));
        CHECK_FALSE(editor.Model().parts.empty());
        CHECK(editor.Model().name == "beretta_92fs");

        // Already inside the assets tree
        CHECK(editor.LastImportSource().empty());
        CHECK(std::filesystem::file_size(source) > 1000);
    }

    SECTION("something that is not a model is refused rather than swallowed")
    {
        ModelEditor editor;
        CHECK_FALSE(editor.DropFile(
            (std::filesystem::path(PRED_SOURCE_DIR) / "README.md").string()));
        CHECK(editor.Model().parts.empty());
    }
}

TEST_CASE("A part is turned by dragging round a ring", "[editor]")
{
    ModelEditor editor = MakeEditorWithParts();
    // From the side, at the first box, clear of the socket
    REQUIRE(editor.SelectUnderRay({2.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}));
    glm::vec3 at{0.0f};
    REQUIRE(editor.SelectionPosition(at));
    // Whichever part the ray found first
    size_t chosen = 0;
    for (size_t i = 0; i < editor.Model().parts.size(); ++i)
    {
        if (glm::distance(editor.Model().parts[i].position, at) < 1e-4f)
        {
            chosen = i;
        }
    }
    const glm::vec3 before = editor.Model().parts[chosen].rotation;

    // The Y ring lies flat, in the plane of X and Z
    const float r = ModelEditor::kRingRadius;
    const glm::vec3 down{0.0f, -1.0f, 0.0f};
    REQUIRE(editor.BeginDrag(at + glm::vec3(0.0f, 1.0f, r), down));
    CHECK(editor.Dragging());
    // A quarter of the way round, to +X
    editor.UpdateDrag(at + glm::vec3(r * std::sin(0.5f), 1.0f, r * std::cos(0.5f)), down);
    editor.UpdateDrag(at + glm::vec3(r, 1.0f, 0.0f), down);
    editor.EndDrag();
    const glm::vec3 after = editor.Model().parts[chosen].rotation;
    INFO("turned from " << before.y << " to " << after.y);
    CHECK(std::abs(std::abs(after.y - before.y) - 90.0f) < 0.5f);
    CHECK(std::abs(after.x) < 0.5f);
    CHECK(std::abs(after.z) < 0.5f);
    REQUIRE(editor.Undo());
    CHECK(std::abs(editor.Model().parts[chosen].rotation.y - before.y) < 0.01f);
}

TEST_CASE("A clip's hands can be swapped over, mirrored", "[editor]")
{
    ModelEditor editor = MakeEditorWithParts();
    ModelAsset model = editor.Model();
    AnimationClip clip;
    clip.name = "reload";
    clip.duration = 1.0f;
    AnimationTrack left;
    left.part = kLeftHandTrack;
    AnimationKey reach;
    reach.time = 0.5f;
    reach.position = {-0.1f, -0.05f, 0.02f};
    reach.rotation = {10.0f, 20.0f, 30.0f};
    left.keys.push_back(reach);
    clip.tracks.push_back(left);
    AnimationTrack magazine;
    magazine.part = "part1";
    AnimationKey held;
    held.time = 0.5f;
    held.holder = PartHolder::LeftHand;
    held.position = {0.03f, 0.0f, 0.0f};
    magazine.keys.push_back(held);
    clip.tracks.push_back(magazine);
    model.clips.push_back(clip);
    editor.SetModelForTesting(model);

    REQUIRE(editor.MirrorHands());
    const AnimationClip& mirrored = editor.Model().clips[0];
    CHECK(mirrored.tracks[0].part == std::string(kRightHandTrack));
    CHECK(mirrored.tracks[0].keys[0].position.x == Catch::Approx(0.1f));
    CHECK(mirrored.tracks[0].keys[0].position.y == Catch::Approx(-0.05f));
    CHECK(mirrored.tracks[0].keys[0].rotation.x == Catch::Approx(10.0f));
    CHECK(mirrored.tracks[0].keys[0].rotation.y == Catch::Approx(-20.0f));
    CHECK(mirrored.tracks[1].keys[0].holder == PartHolder::RightHand);
    CHECK(mirrored.tracks[1].keys[0].position.x == Catch::Approx(-0.03f));
    // It is one undo
    REQUIRE(editor.Undo());
    CHECK(editor.Model().clips[0].tracks[0].part == std::string(kLeftHandTrack));
}

TEST_CASE("The editor offers a model what it is, and works at its size", "[editor]")
{
    // A model that does not say what it is goes by its folder
    CHECK(ModelEditor::KindOfFolder("Vehicles") == ModelEditor::Kind::Vehicle);
    CHECK(ModelEditor::KindOfFolder("Props") == ModelEditor::Kind::Prop);
    CHECK(ModelEditor::KindOfFolder("Weapons") == ModelEditor::Kind::Weapon);

    ModelEditor rifle;
    ModelAsset gun;
    ModelPart receiver;
    receiver.name = "receiver";
    receiver.size = {0.06f, 0.12f, 0.8f};
    gun.parts.push_back(receiver);
    rifle.SetModelForTesting(gun);
    CHECK(rifle.IsWeapon());
    CHECK(rifle.ToolScale() == Catch::Approx(1.0f));

    ModelEditor carrier;
    ModelAsset ship;
    ship.kind = "vehicle";
    ModelPart hull;
    hull.name = "hull";
    hull.size = {14.0f, 12.0f, 60.0f};
    ship.parts.push_back(hull);
    carrier.SetModelForTesting(ship);
    CHECK_FALSE(carrier.IsWeapon());
    CHECK(carrier.ModelSize() == Catch::Approx(60.0f));
    CHECK(carrier.ToolScale() > 40.0f);
    CHECK(carrier.CameraSpeed() >= 15.0f);

    // Said in the file
    CHECK(std::string(ModelEditor::KindName(ModelEditor::Kind::Vehicle)) == "vehicle");
}
