#include "Engine/Assets/GltfImport.h"
#include "Engine/Assets/ModelAsset.h"
#include "Engine/Core/Paths.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponDatabase.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <filesystem>
#include <string>

using namespace pred;

namespace
{
std::filesystem::path SourceModel(const char* name)
{
    // Source art lives beside the models it produced, in the same folders
    return std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Models" / "Source" / "Weapons" / name;
}

} // namespace

TEST_CASE("A downloaded weapon imports as separable parts", "[assets][gltf]")
{
    const std::filesystem::path file = SourceModel("m4a1_carbine.glb");
    INFO("reading " << file.string());
    REQUIRE(std::filesystem::exists(file));
    REQUIRE(IsGltfFile(file));

    GltfImportOptions options;
    options.targetSize = 0.72f; // a short carbine, near enough
    std::string error;
    ModelAsset model;
    REQUIRE(LoadGlbModel(file, options, model, &error));
    INFO("importer said: " << error);

    // Separate parts
    CHECK(model.parts.size() > 1);

    size_t triangles = 0;
    for (const ModelPart& part : model.parts)
    {
        INFO("part " << part.name);
        CHECK(part.shape == PartShape::Mesh);
        CHECK_FALSE(part.name.empty());
        CHECK(part.mesh.vertices.size() >= 3);
        CHECK(part.mesh.indices.size() % 3 == 0);
        triangles += part.mesh.TriangleCount();

        for (const uint32_t index : part.mesh.indices)
        {
            REQUIRE(index < part.mesh.vertices.size());
        }
    }
    CHECK(triangles > 100);
}

TEST_CASE("An imported model is scaled to something a person can hold", "[assets][gltf]")
{
    // Downloads arrive in wildly different units
    for (const char* name : {"m4a1_carbine.glb", "beretta_92fs.glb"})
    {
        const std::filesystem::path file = SourceModel(name);
        REQUIRE(std::filesystem::exists(file));

        GltfImportOptions options;
        options.targetSize = 0.5f;
        ModelAsset model;
        REQUIRE(LoadGlbModel(file, options, model));

        glm::vec3 low{1e9f};
        glm::vec3 high{-1e9f};
        for (const ModelPart& part : model.parts)
        {
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
        }

        const glm::vec3 extent = high - low;
        const float longest = std::max({extent.x, extent.y, extent.z});
        INFO(name << " came out " << extent.x << " by " << extent.y << " by " << extent.z);
        CHECK(longest > 0.49f);
        CHECK(longest < 0.51f);

        const glm::vec3 centre = (low + high) * 0.5f;
        CHECK(glm::length(centre) < 0.01f);
    }
}

TEST_CASE("The importer turns a model when asked", "[assets][gltf]")
{
    const std::filesystem::path file = SourceModel("beretta_92fs.glb");
    REQUIRE(std::filesystem::exists(file));

    GltfImportOptions upright;
    upright.targetSize = 0.3f;
    ModelAsset straight;
    REQUIRE(LoadGlbModel(file, upright, straight));

    GltfImportOptions turned = upright;
    turned.rotationDegrees = {0.0f, 90.0f, 0.0f};
    ModelAsset sideways;
    REQUIRE(LoadGlbModel(file, turned, sideways));

    REQUIRE(straight.parts.size() == sideways.parts.size());
    REQUIRE(!straight.parts.empty());
    REQUIRE(straight.parts[0].mesh.vertices.size() == sideways.parts[0].mesh.vertices.size());

    // A quarter turn about Y sends what was along +X off along -Z
    const AABB before = straight.parts[0].mesh.ComputeBounds();
    const AABB after = sideways.parts[0].mesh.ComputeBounds();
    const glm::vec3 wide = before.max - before.min;
    const glm::vec3 tall = after.max - after.min;
    INFO("before " << wide.x << "," << wide.y << "," << wide.z << "  after " << tall.x << "," << tall.y
                   << "," << tall.z);
    CHECK(std::abs(tall.z - wide.x) < 0.01f);
    CHECK(std::abs(tall.x - wide.z) < 0.01f);
    CHECK(std::abs(tall.y - wide.y) < 0.01f);
}

TEST_CASE("A file that is not a glb is refused rather than half read", "[assets][gltf]")
{
    GltfImportOptions options;
    ModelAsset model;
    std::string error;

    CHECK_FALSE(LoadGlbModel(std::filesystem::path(PRED_SOURCE_DIR) / "does_not_exist.glb", options,
                             model, &error));
    CHECK_FALSE(error.empty());
    CHECK(model.parts.empty());

    error.clear();
    CHECK_FALSE(LoadGlbModel(std::filesystem::path(PRED_SOURCE_DIR) / "README.md", options, model, &error));
    CHECK_FALSE(error.empty());
    CHECK(model.parts.empty());
}

TEST_CASE("An imported model survives a trip through the model file", "[assets][gltf]")
{
    // The importer is only half of it
    const std::filesystem::path file = SourceModel("beretta_92fs.glb");
    REQUIRE(std::filesystem::exists(file));

    GltfImportOptions options;
    options.targetSize = 0.24f;
    ModelAsset imported;
    REQUIRE(LoadGlbModel(file, options, imported));
    imported.name = "round_trip_test";

    const std::filesystem::path saved =
        std::filesystem::temp_directory_path() / "pred_round_trip_test.json";
    REQUIRE(imported.SaveToFile(saved));

    ModelAsset reopened;
    REQUIRE(reopened.LoadFromFile(saved));
    std::filesystem::remove(saved);

    REQUIRE(reopened.parts.size() == imported.parts.size());
    for (size_t i = 0; i < imported.parts.size(); ++i)
    {
        INFO("part " << i << " " << imported.parts[i].name);
        CHECK(reopened.parts[i].name == imported.parts[i].name);
        CHECK(reopened.parts[i].shape == PartShape::Mesh);
        REQUIRE(reopened.parts[i].mesh.vertices.size() == imported.parts[i].mesh.vertices.size());
        REQUIRE(reopened.parts[i].mesh.indices.size() == imported.parts[i].mesh.indices.size());

        // Positions to within a tenth of a millimetre
        for (size_t v = 0; v < imported.parts[i].mesh.vertices.size(); v += 37)
        {
            const glm::vec3 before = imported.parts[i].mesh.vertices[v].position;
            const glm::vec3 after = reopened.parts[i].mesh.vertices[v].position;
            REQUIRE(glm::distance(before, after) < 0.0001f);
        }
    }
}

TEST_CASE("The shipped weapon models are the size of the weapons they belong to", "[assets][weapons]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE_FALSE(ModelPath("m4a1_carbine").empty());

    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" /
                                 "weapons.json"));
    REQUIRE_FALSE(weapons.All().empty());

    for (const WeaponDefinition& definition : weapons.All())
    {
        INFO("weapon " << definition.key << " wearing model '" << definition.model << "'");
        const WeaponVisual visual = BuildWeaponVisual(definition);
        REQUIRE_FALSE(visual.parts.empty());

        const AABB bounds = visual.Combined().ComputeBounds();
        const glm::vec3 extent = bounds.max - bounds.min;
        INFO("extent " << extent.x << " by " << extent.y << " by " << extent.z);

        CHECK(extent.z > 0.12f);
        // A long shotgun is a little over a metre and a quarter
        CHECK(extent.z < 1.30f);
        CHECK(extent.y < 0.60f);
        CHECK(extent.x < 0.30f);

        // The barrel runs down +Z
        CHECK(extent.z > extent.x);
        CHECK(extent.z > extent.y);

        // Where the sockets sit is reported
        if (visual.muzzle.z <= visual.triggerGrip.z)
        {
            WARN(definition.key << " has its muzzle behind its grip: muzzle z " << visual.muzzle.z
                                << ", grip z " << visual.triggerGrip.z
                                << ". Held as it is, the player holds it by the barrel.");
        }
        if (visual.supportGrip.z <= visual.triggerGrip.z)
        {
            WARN(definition.key << " has its support socket behind its grip: support z "
                                << visual.supportGrip.z << ", grip z " << visual.triggerGrip.z);
        }
        if (visual.muzzle.z > bounds.max.z + 0.05f)
        {
            WARN(definition.key << " has its muzzle socket " << (visual.muzzle.z - bounds.max.z) * 100.0f
                                << " cm past the end of its geometry, so rounds appear in mid air.");
        }
    }
}

TEST_CASE("A textured model keeps its textures through the model file", "[assets][gltf]")
{
    // The images are written out beside the model and named from it
    ModelAsset model;
    model.name = "texture_round_trip";
    ModelPart plain;
    plain.name = "plain";
    model.parts.push_back(plain);
    ModelPart painted;
    painted.name = "painted";
    painted.texture = "Models/Textures/texture_round_trip_0.png";
    model.parts.push_back(painted);

    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / "pred_texture_round_trip.json";
    REQUIRE(model.SaveToFile(file));
    ModelAsset reopened;
    REQUIRE(reopened.LoadFromFile(file));
    std::filesystem::remove(file);

    REQUIRE(reopened.parts.size() == 2);
    CHECK(reopened.parts[0].texture.empty());
    CHECK(reopened.parts[1].texture == "Models/Textures/texture_round_trip_0.png");
}

TEST_CASE("The shipped weapons are not facing backwards", "[assets][weapons]")
{
    // A rifle carries its magazine and its grip behind the middle
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    for (const char* name : {"m4a1_carbine", "beretta_92fs", "r700_rifle", "m870_shotgun"})
    {
        ModelAsset model;
        REQUIRE(model.LoadFromFile(ModelPath(name)));

        glm::vec3 low{1e9f};
        glm::vec3 high{-1e9f};
        for (const ModelPart& part : model.parts)
        {
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
        }
        const glm::vec3 extent = high - low;

        double lowestAlong = 0.0;
        size_t counted = 0;
        for (const ModelPart& part : model.parts)
        {
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                if (vertex.position.y < low.y + extent.y * 0.06f)
                {
                    lowestAlong += vertex.position.z;
                    ++counted;
                }
            }
        }
        REQUIRE(counted > 0);
        const ModelSocket* grip = model.FindSocket("grip");
        const glm::quat hold = grip != nullptr ? grip->Rotation() : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        const glm::vec3 held =
            hold * glm::vec3(0.0f, 0.0f, static_cast<float>(lowestAlong / static_cast<double>(counted)));
        // Reported rather than asserted, for the same reason as the sockets above
        if (held.z >= 0.0f)
        {
            WARN(name << " looks like it is facing backwards: its lowest mass, which on a weapon is "
                         "the grip and the magazine, sits at z "
                      << held.z << " as held. Turn it round, or turn its grip socket.");
        }
    }
}

TEST_CASE("A dropped weapon keeps the pieces it was made of", "[assets][weapons]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" /
                                 "weapons.json"));
    const WeaponDefinition* carbine = weapons.Find("carbine");
    REQUIRE(carbine != nullptr);

    const WeaponVisual visual = BuildWeaponVisual(*carbine);
    INFO("carbine is " << visual.parts.size() << " parts");
    CHECK(visual.parts.size() > 1);

    int named = 0;
    for (const WeaponVisual::Part& part : visual.parts)
    {
        INFO("part " << part.name);
        CHECK(part.mesh.vertices.size() >= 3);
        if (part.material.baseColorTexture.IsValid())
        {
            ++named;
        }
    }
    // No renderer here
    CHECK(named == 0);
    CHECK(visual.Combined().vertices.size() > visual.parts.front().mesh.vertices.size());
}

TEST_CASE("A weapon whose model is missing is unmistakable about it", "[assets][weapon]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    WeaponDefinition broken;
    broken.key = "test_broken";
    broken.model = "no_such_model_exists_anywhere";
    broken.size = {0.06f, 0.14f, 0.60f};

    const WeaponVisual visual = BuildWeaponVisual(broken);
    REQUIRE_FALSE(visual.parts.empty());
    for (const WeaponVisual::Part& part : visual.parts)
    {
        INFO("part " << part.name);
        // Magenta, glowing
        CHECK(part.material.baseColor.r > 0.9f);
        CHECK(part.material.baseColor.g < 0.1f);
        CHECK(part.material.baseColor.b > 0.5f);
        CHECK(glm::length(part.material.emissive) > 0.1f);
    }

    // Still held properly
    CHECK(visual.muzzle.z > visual.triggerGrip.z);
}

TEST_CASE("The sockets a weapon cannot do without are named when they are absent", "[assets][weapon]")
{
    ModelAsset bare;
    bare.name = "bare";
    const std::vector<std::string> missing = MissingWeaponSockets(bare);
    // Not carry and not magazine
    CHECK(missing.size() == 4);

    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    for (const char* name : {"m4a1_carbine", "beretta_92fs", "r700_rifle", "m870_shotgun"})
    {
        ModelAsset shipped;
        REQUIRE(shipped.LoadFromFile(ModelPath(name)));
        INFO("shipped model " << name << " is missing: " << [&]
             {
                 std::string all;
                 for (const std::string& one : MissingWeaponSockets(shipped))
                 {
                     all += one + " ";
                 }
                 return all;
             }());
        CHECK(MissingWeaponSockets(shipped).empty());
    }
}

TEST_CASE("A model is found by name wherever its folder is", "[assets][models]")
{
    // The folders under Models are for people
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    const std::filesystem::path carbine = ModelPath("m4a1_carbine");
    REQUIRE_FALSE(carbine.empty());
    CHECK(std::filesystem::exists(carbine));
    // It is not at the top of the folder any more
    CHECK(carbine.parent_path() != ModelDirectory());

    // The list of what exists finds it there
    const std::vector<std::string> all = ListModels();
    CHECK(std::find(all.begin(), all.end(), "m4a1_carbine") != all.end());
    CHECK(std::find(all.begin(), all.end(), "beretta_92fs") != all.end());

    CHECK(ModelPath("no_model_is_called_this").empty());
}

TEST_CASE("Saving a model makes it findable at once", "[assets][models]")
{
    // "Remember to rescan after you save" is a rule that gets forgotten
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(ModelPath("index_freshness_test").empty());

    ModelAsset model;
    model.name = "index_freshness_test";
    ModelPart part;
    part.name = "body";
    part.shape = PartShape::Box;
    part.size = {0.1f, 0.1f, 0.1f};
    model.parts.push_back(part);

    const std::filesystem::path file = ModelPathFor("index_freshness_test", "Weapons");
    // A folder was chosen for it
    CHECK(file.parent_path().filename() == "Weapons");
    REQUIRE(model.SaveToFile(file));

    CHECK(ModelPath("index_freshness_test") == file);
    std::filesystem::remove(file);
    RescanModels();
    CHECK(ModelPath("index_freshness_test").empty());
}

TEST_CASE("List the parts of a downloaded model", "[.][parts]")
{
    // Hidden
    const char* path = std::getenv("PRED_GLB");
    REQUIRE(path != nullptr);
    GltfImportOptions options;
    options.targetSize = 1.0f;
    ModelAsset model;
    std::string error;
    REQUIRE(LoadGlbModel(path, options, model, &error));
    std::string table = "\n";
    for (const ModelPart& part : model.parts)
    {
        glm::vec3 low{1e9f};
        glm::vec3 high{-1e9f};
        const glm::mat4 rest = part.LocalMatrix();
        for (const MeshVertex& vertex : part.mesh.vertices)
        {
            const glm::vec3 at = glm::vec3(rest * glm::vec4(vertex.position, 1.0f));
            low = glm::min(low, at);
            high = glm::max(high, at);
        }
        char row[256];
        std::snprintf(row, sizeof(row), "%-28s x %6.3f..%6.3f  y %6.3f..%6.3f  z %6.3f..%6.3f  v %zu\n",
                      part.name.c_str(), low.x, high.x, low.y, high.y, low.z, high.z,
                      part.mesh.vertices.size());
        table += row;
    }
    WARN(table);
}
