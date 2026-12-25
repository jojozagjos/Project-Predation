#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Weapons/WeaponTypes.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <memory>
#include <string>
#include <vector>

namespace pred
{
// The shape of a weapon, and the handful of points on it that other systems need
struct WeaponVisual
{
    // One drawn piece
    struct Part
    {
        std::string name;
        MeshData mesh;
        glm::vec3 low{0.0f};
        glm::vec3 high{0.0f};
        Material material;
        glm::mat4 rest{1.0f};
        // The part it goes with (itself, unless it has a parent)
        std::string moves;
        // The second magazine, only seen in a clip that moves it
        bool spare = false;
        // Which of the rounds on its side this is, from 1
        int rack = 0;
        // The rounds in a magazine, gone once it is empty
        bool rounds = false;
    };

    std::vector<Part> parts;
    int magazinePart = -1;

    glm::vec3 magazineSeated{0.0f}; // where the magazine sits when it is in
    // The point on the weapon that the carry puts where it wants the weapon
    glm::vec3 carryPoint{0.0f};
    // Where the trigger hand closes
    glm::vec3 triggerGrip{0.0f};
    // How the weapon is turned in that hand
    glm::quat gripRotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 supportGrip{0.0f};    // where the support hand goes
    // The underside of the weapon below that, where a palm holds it up, and how wide it is there
    glm::vec3 supportUnder{0.0f};
    float supportWide = 0.03f;
    // The trigger hand's grip: how wide it is across
    float gripWide = 0.03f;
    glm::vec3 muzzle{0.0f};         // where a round appears to leave
    // Where a burner's pilot flame is
    glm::vec3 pilot{0.0f};
    bool hasPilot = false;
    // Where the sight line leaves the weapon
    glm::vec3 sightPoint{0.0f};
    // Where the eye is when aiming, on the sights' line, for a weapon held to the cheek
    glm::vec3 eyePoint{0.0f};
    bool hasEye = false;
    glm::quat sightRotation{1.0f, 0.0f, 0.0f, 0.0f};
    // The furthest point back along the weapon, which in first person is the point nearest the camera
    glm::vec3 rearPoint{0.0f};

    // Present only for authored models, and only so their animation clips can be played
    std::shared_ptr<const ModelAsset> asset;

    // Everything merged into one mesh, for the inventory icon and for a weapon lying on the floor
    MeshData Combined() const;
};

// Rereads the named points from a model into a visual that already has its geometry
void ApplyWeaponSockets(WeaponVisual& visual, const ModelAsset& model,
                        const WeaponDefinition& definition);

WeaponVisual BuildWeaponVisual(const WeaponDefinition& definition, TextureLibrary* textures = nullptr);

// A fitting by itself
std::vector<WeaponVisual::Part> FittingParts(const std::string& model, TextureLibrary* textures = nullptr);

// The same, from a model already in memory
WeaponVisual BuildWeaponVisualFrom(const ModelAsset& model, const WeaponDefinition& definition,
                                   TextureLibrary* textures = nullptr);

// Which of the sockets a weapon cannot be held or fired without are absent from a model
std::vector<std::string> MissingWeaponSockets(const ModelAsset& model);

// A rough weapon shape built from a definition's dimensions
ModelAsset StarterWeaponModel(const WeaponDefinition& definition);

bool ExportWeaponModel(const WeaponDefinition& definition, const std::string& modelName);

// Forgets every model read from disk
void ForgetWeaponModels();
// How many times that has been done, for whatever keeps something made from one
uint32_t WeaponModelsForgotten();

// A copy of a model for playing its clips
std::shared_ptr<const ModelAsset> AnimationCopy(const ModelAsset& model);

// A weapon's model, read once and shared
std::shared_ptr<const ModelAsset> LoadWeaponModel(const std::string& name);

// Sets how long a weapon's reloads take from its model's "reload" and "reload_empty" clips
bool ApplyClipTimings(WeaponDefinition& definition, const ModelAsset& model);

} // namespace pred
