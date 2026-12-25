#include "Game/Weapons/WeaponAppearance.h"

#include "Engine/Core/Paths.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <unordered_map>

namespace pred
{
namespace
{
// A part of a procedurally built weapon, described the same way the editor describes one
ModelPart MakePart(const char* name, const glm::vec3& size, const glm::vec3& centre,
                   const glm::vec3& colour, float pitchDegrees = 0.0f)
{
    ModelPart part;
    part.name = name;
    part.shape = PartShape::Box;
    part.size = size;
    part.position = centre;
    part.rotation = {pitchDegrees, 0.0f, 0.0f};
    part.color = colour;
    part.roughness = 0.42f;
    part.metallic = 0.6f;
    return part;
}

// What is drawn when a weapon's model is missing or will not load
ModelAsset MissingModel(const WeaponDefinition& definition)
{
    ModelAsset model;
    model.name = "missing";

    const float length = std::max(definition.size.z, 0.12f);
    const float height = std::max(definition.size.y, 0.06f);
    const float width = std::max(definition.size.x, 0.03f);
    constexpr glm::vec3 kMagenta{1.0f, 0.0f, 0.8f};

    // An upright bar and a block under it
    ModelPart bar = MakePart("missing_bar", {width * 0.5f, height * 1.6f, length * 0.10f},
                             {0.0f, height * 0.9f, 0.0f}, kMagenta);
    bar.emissive = 0.6f;
    bar.metallic = 0.0f;
    bar.roughness = 1.0f;
    model.parts.push_back(std::move(bar));

    ModelPart dot = MakePart("missing_dot", {width * 0.5f, height * 0.35f, length * 0.10f},
                             {0.0f, -height * 0.25f, 0.0f}, kMagenta);
    dot.emissive = 0.6f;
    dot.metallic = 0.0f;
    dot.roughness = 1.0f;
    model.parts.push_back(std::move(dot));

    ModelSocket grip;
    grip.name = "grip";
    model.sockets.push_back(grip);

    ModelSocket support;
    support.name = "support";
    support.position = {0.0f, height * 0.16f, length * 0.30f};
    model.sockets.push_back(support);

    ModelSocket muzzle;
    muzzle.name = "muzzle";
    muzzle.position = {0.0f, height * 0.32f, length * 0.5f};
    model.sockets.push_back(muzzle);

    ModelSocket sight;
    sight.name = "sight";
    sight.position = {0.0f, height * 0.6f, 0.0f};
    model.sockets.push_back(sight);

    return model;
}

ModelAsset StarterModelImpl(const WeaponDefinition& definition)
{
    ModelAsset model;
    model.name = definition.key;

    const float length = std::max(definition.size.z, 0.12f);
    const float height = std::max(definition.size.y, 0.06f);
    const float width = std::max(definition.size.x, 0.03f);
    const bool longArm = length > 0.36f;
    const glm::vec3 colour = definition.color;

    model.parts.push_back(MakePart("receiver", {width, height * 0.44f, length * 0.46f},
                                   {0.0f, height * 0.34f, length * 0.10f}, colour));
    model.parts.push_back(MakePart("grip", {width * 0.78f, height * 0.82f, length * 0.13f},
                                   {0.0f, -height * 0.30f, -length * 0.02f}, colour * 0.85f, -14.0f));

    if (longArm)
    {
        model.parts.push_back(MakePart("handguard", {width * 0.86f, height * 0.34f, length * 0.30f},
                                       {0.0f, height * 0.30f, length * 0.42f}, colour * 0.92f));
        model.parts.push_back(MakePart("barrel", {width * 0.34f, height * 0.22f, length * 0.24f},
                                       {0.0f, height * 0.32f, length * 0.68f}, colour * 0.8f));
        model.parts.push_back(MakePart("stock", {width * 0.80f, height * 0.50f, length * 0.30f},
                                       {0.0f, height * 0.30f, -length * 0.28f}, colour * 0.9f));
    }
    else
    {
        model.parts.push_back(MakePart("slide", {width * 0.92f, height * 0.30f, length * 0.44f},
                                       {0.0f, height * 0.42f, length * 0.28f}, colour));
    }

    const float sightBase = height * (longArm ? 0.56f : 0.60f);
    const float sightBlock = height * 0.20f;
    model.parts.push_back(MakePart("rear_sight", {width * 0.32f, sightBlock, length * 0.09f},
                                   {0.0f, sightBase + sightBlock * 0.5f, length * (longArm ? 0.16f : 0.30f)},
                                   colour * 0.7f));
    model.parts.push_back(MakePart("front_sight", {width * 0.16f, sightBlock * 0.9f, length * 0.04f},
                                   {0.0f, sightBase + sightBlock * 0.45f, length * (longArm ? 0.62f : 0.44f)},
                                   colour * 0.7f));

    const float magazineDepth = height * (longArm ? 1.05f : 0.86f);
    const glm::vec3 seated{0.0f, -height * 0.10f, length * (longArm ? 0.14f : 0.0f)};
    ModelPart magazine = MakePart("magazine", {width * 0.70f, magazineDepth, length * 0.13f},
                                  seated + glm::vec3(0.0f, -magazineDepth * 0.5f, 0.0f), colour * 0.75f, -6.0f);
    model.parts.push_back(std::move(magazine));

    ModelSocket grip;
    grip.name = "grip";
    model.sockets.push_back(grip);

    ModelSocket support;
    support.name = "support";
    support.position = {0.0f, height * 0.16f, longArm ? length * 0.42f : length * 0.16f};
    model.sockets.push_back(support);

    ModelSocket muzzle;
    muzzle.name = "muzzle";
    muzzle.position = {0.0f, height * 0.32f, length * (longArm ? 0.80f : 0.50f)};
    model.sockets.push_back(muzzle);

    ModelSocket magazineWell;
    magazineWell.name = "magazine";
    magazineWell.position = seated;
    model.sockets.push_back(magazineWell);

    ModelSocket sight;
    sight.name = "sight";
    sight.position = {0.0f, sightBase + sightBlock, length * (longArm ? 0.16f : 0.30f)};
    model.sockets.push_back(sight);

    return model;
}

WeaponVisual FromModel(const ModelAsset& model, const WeaponDefinition& definition,
                       std::shared_ptr<const ModelAsset> shared, TextureLibrary* textures)
{
    WeaponVisual visual;
    visual.asset = std::move(shared);

    for (const ModelPart& part : model.parts)
    {
        WeaponVisual::Part built;
        built.name = part.name;
        built.mesh = model.BuildPartMesh(part);
        const AABB bounds = built.mesh.ComputeBounds();
        built.low = bounds.min;
        built.high = bounds.max;
        built.material.baseColor = part.color;
        built.material.roughness = part.roughness;
        built.material.metallic = part.metallic;
        built.material.emissive = part.color * part.emissive;
        // The image the part names, read once and shared by name
        if (textures != nullptr && !part.texture.empty())
        {
            if (const auto resolved = Paths::Resolve(part.texture))
            {
                built.material.baseColorTexture = textures->LoadFromFile(resolved->string(), part.texture);
            }
            // Its relief and its shine, where it has them
            const std::string surface = part.texture.substr(0, part.texture.rfind('.')) + "_surface.png";
            if (const auto resolved = Paths::Resolve(surface); resolved && std::filesystem::exists(*resolved))
            {
                built.material.normalTexture = textures->LoadFromFile(resolved->string(), surface);
                built.material.normalByUV = true;
                built.material.normalPacked = true;
            }
        }
        built.rest = part.LocalMatrix();
        built.moves = part.parent.empty() ? part.name : part.parent;
        built.spare = part.name.size() > 4 && part.name.ends_with("_new");
        built.rounds = part.name.ends_with("_rounds");
        built.rack = part.name.starts_with("rack_") ? std::atoi(part.name.c_str() + 5) : 0;
        if (part.name == "magazine")
        {
            visual.magazinePart = static_cast<int>(visual.parts.size());
        }
        visual.parts.push_back(std::move(built));
    }

    ApplyWeaponSockets(visual, model, definition);
    return visual;
}

} // namespace

void ApplyWeaponSockets(WeaponVisual& visual, const ModelAsset& model,
                        const WeaponDefinition& definition)
{
    // Sockets are the contract between a model and the hands that hold it
    const float length = std::max(definition.size.z, 0.12f);
    const float height = std::max(definition.size.y, 0.06f);

    if (const ModelSocket* socket = model.FindSocket("grip"))
    {
        visual.triggerGrip = socket->position;
        visual.gripRotation = socket->Rotation();
    }
    if (const ModelSocket* socket = model.FindSocket("carry"))
    {
        visual.carryPoint = socket->position;
        if (socket->rotation != glm::vec3(0.0f))
        {
            visual.gripRotation = socket->Rotation();
        }
    }
    else
    {
        visual.carryPoint = visual.triggerGrip;
    }
    if (const ModelSocket* socket = model.FindSocket("support"))
    {
        visual.supportGrip = socket->position;
    }
    else
    {
        visual.supportGrip = {0.0f, height * 0.16f, length * 0.42f};
    }
    if (const ModelSocket* socket = model.FindSocket("muzzle"))
    {
        visual.muzzle = socket->position;
    }
    else
    {
        visual.muzzle = {0.0f, height * 0.32f, length * 0.8f};
    }
    if (const ModelSocket* socket = model.FindSocket("pilot"))
    {
        visual.pilot = socket->position;
        visual.hasPilot = true;
    }
    if (const ModelSocket* socket = model.FindSocket("magazine"))
    {
        visual.magazineSeated = socket->position;
    }
    if (const ModelSocket* socket = model.FindSocket("sight"))
    {
        visual.sightPoint = socket->position;
        // Never the carry's turn: sighted, the barrel points where the eye does
        visual.sightRotation = socket->Rotation();
    }
    else
    {
        visual.sightPoint = {0.0f, height * 0.76f, visual.triggerGrip.z + length * 0.20f};
        visual.sightRotation = visual.gripRotation;
    }
    if (const ModelSocket* socket = model.FindSocket("eye"))
    {
        visual.eyePoint = socket->position;
        visual.hasEye = true;
        // Sighted down, the weapon is turned only as its eye point says
        visual.sightRotation = socket->Rotation();
    }

    {
        float back = 0.0f;
        bool any = false;
        for (const WeaponVisual::Part& part : visual.parts)
        {
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                const glm::vec3 inWeapon = glm::vec3(part.rest * glm::vec4(vertex.position, 1.0f));
                if (!any || inWeapon.z < back)
                {
                    back = inWeapon.z;
                    any = true;
                }
            }
        }
        visual.rearPoint = {0.0f, visual.triggerGrip.y, any ? back : visual.triggerGrip.z};
    }
    // The weapon's shape across it at the support hand and at the grip
    {
        const auto section = [&](float z, float reachZ, float middleX, float aboveY, float& lowest, float& wide)
        {
            float lo = 1.0e9f;
            float left = 1.0e9f;
            float right = -1.0e9f;
            const auto take = [&](const glm::vec3& p)
            {
                if (p.y > aboveY)
                {
                    return;
                }
                left = std::min(left, p.x);
                right = std::max(right, p.x);
                if (std::abs(p.x - middleX) < 0.045f)
                {
                    lo = std::min(lo, p.y);
                }
            };
            for (const WeaponVisual::Part& part : visual.parts)
            {
                if (part.name == "magazine")
                {
                    continue;
                }
                const auto at = [&](uint32_t i) { return glm::vec3(part.rest * glm::vec4(part.mesh.vertices[i].position, 1.0f)); };
                // Where its faces cross the slice, so long faces with no corners near count too
                for (size_t t = 0; t + 2 < part.mesh.indices.size(); t += 3)
                {
                    const glm::vec3 c[3] = {at(part.mesh.indices[t]), at(part.mesh.indices[t + 1]), at(part.mesh.indices[t + 2])};
                    for (int e = 0; e < 3; ++e)
                    {
                        const glm::vec3& a = c[e];
                        const glm::vec3& b = c[(e + 1) % 3];
                        if (std::abs(a.z - z) <= reachZ)
                        {
                            take(a);
                        }
                        for (const float cut : {z - reachZ, z, z + reachZ})
                        {
                            if ((a.z - cut) * (b.z - cut) < 0.0f)
                            {
                                take(glm::mix(a, b, (cut - a.z) / (b.z - a.z)));
                            }
                        }
                    }
                }
            }
            if (lo < 1.0e8f)
            {
                lowest = lo;
            }
            if (right > left)
            {
                wide = std::clamp(right - left, 0.015f, 0.09f);
            }
        };
        float under = visual.supportGrip.y - 0.03f;
        section(visual.supportGrip.z, 0.03f, visual.muzzle.x, visual.muzzle.y + 0.01f, under, visual.supportWide);
        // A handguard is never deeper than a hand's grip round it
        under = std::max(under, visual.supportGrip.y - 0.035f);
        visual.supportUnder = {visual.muzzle.x, under, visual.supportGrip.z};
        float gripLow = 0.0f;
        section(visual.triggerGrip.z, 0.02f, visual.triggerGrip.x, visual.triggerGrip.y + 0.01f, gripLow, visual.gripWide);
    }
}

namespace
{
// Brought up from low at the side and put away the same way, for a model made without its own
void AddMissingHandling(ModelAsset& model)
{
    const ModelSocket* grip = model.FindSocket("grip");
    const ModelSocket* support = model.FindSocket("support");
    const bool longGun = grip != nullptr && support != nullptr && support->position.z - grip->position.z > 0.08f;
    const auto clip = [](const char* name, float seconds, const AnimationKey& from, const AnimationKey& to)
    {
        AnimationClip made;
        made.name = name;
        made.duration = seconds;
        AnimationTrack root;
        root.part = "root";
        AnimationKey first = from;
        first.time = 0.0f;
        AnimationKey last = to;
        last.time = seconds;
        root.keys = {first, last};
        made.tracks.push_back(std::move(root));
        return made;
    };
    AnimationKey low;
    low.position = longGun ? glm::vec3(0.03f, -0.2f, -0.14f) : glm::vec3(0.02f, -0.16f, -0.08f);
    low.rotation = longGun ? glm::vec3(-38.0f, 0.0f, 36.0f) : glm::vec3(-50.0f, 0.0f, 22.0f);
    const AnimationKey held;
    if (model.FindClip("equip") == nullptr)
    {
        AnimationClip equip = clip("equip", longGun ? 0.62f : 0.45f, low, held);
        // Settling as it comes up
        AnimationKey settle;
        settle.time = equip.duration * 0.7f;
        settle.position = {0.0f, 0.01f, 0.0f};
        settle.rotation = {3.0f, 0.0f, -2.0f};
        equip.tracks.front().keys.insert(equip.tracks.front().keys.begin() + 1, settle);
        model.clips.push_back(std::move(equip));
    }
    if (model.FindClip("unequip") == nullptr)
    {
        model.clips.push_back(clip("unequip", longGun ? 0.45f : 0.35f, held, low));
    }
}

// Loaded models are shared
std::unordered_map<std::string, std::shared_ptr<const ModelAsset>>& ModelCache()
{
    static std::unordered_map<std::string, std::shared_ptr<const ModelAsset>> cache;
    return cache;
}

} // namespace

namespace
{
uint32_t s_forgotten = 0;
}

void ForgetWeaponModels()
{
    ModelCache().clear();
    ++s_forgotten;
}

uint32_t WeaponModelsForgotten()
{
    return s_forgotten;
}

std::shared_ptr<const ModelAsset> LoadWeaponModel(const std::string& name)
{
    if (name.empty())
    {
        return nullptr;
    }
    auto& cache = ModelCache();
    if (const auto found = cache.find(name); found != cache.end())
    {
        return found->second;
    }
    auto loaded = std::make_shared<ModelAsset>();
    const std::filesystem::path file = ModelPath(name);
    if (file.empty() || !loaded->LoadFromFile(file))
    {
        return nullptr;
    }
    // Checked once, when it is read
    for (const std::string& socket : MissingWeaponSockets(*loaded))
    {
        PRED_LOG_ERROR(Gameplay, "Model '{}' has no '{}' socket; the weapon will be held wrong", name, socket);
    }
    AddMissingHandling(*loaded);
    return cache.emplace(name, std::move(loaded)).first->second;
}

bool ApplyClipTimings(WeaponDefinition& definition, const ModelAsset& model)
{
    bool changed = false;
    if (const AnimationClip* reload = model.FindClip("reload"); reload != nullptr && reload->duration > 0.05f)
    {
        changed = changed || definition.reloadSeconds != reload->duration;
        definition.reloadSeconds = reload->duration;
    }
    if (const AnimationClip* empty = model.FindClip("reload_empty"); empty != nullptr && empty->duration > 0.05f)
    {
        changed = changed || definition.reloadEmptySeconds != empty->duration;
        definition.reloadEmptySeconds = empty->duration;
    }
    return changed;
}

MeshData WeaponVisual::Combined() const
{
    MeshData combined;
    for (const Part& part : parts)
    {
        combined.Append(part.mesh, part.rest);
    }
    return combined;
}

std::shared_ptr<const ModelAsset> AnimationCopy(const ModelAsset& model)
{
    // Everything a clip needs
    auto copy = std::make_shared<ModelAsset>();
    copy->name = model.name;
    copy->sockets = model.sockets;
    copy->clips = model.clips;
    copy->parts.reserve(model.parts.size());
    for (const ModelPart& part : model.parts)
    {
        ModelPart light = part;
        light.mesh = MeshData{};
        copy->parts.push_back(std::move(light));
    }
    return copy;
}

WeaponVisual BuildWeaponVisualFrom(const ModelAsset& model, const WeaponDefinition& definition,
                                   TextureLibrary* textures)
{
    // With its clips
    return FromModel(model, definition, AnimationCopy(model), textures);
}

std::vector<std::string> MissingWeaponSockets(const ModelAsset& model)
{
    // The sockets a weapon cannot be held or fired without
    static constexpr const char* kRequired[] = {"grip", "support", "muzzle", "sight"};
    std::vector<std::string> missing;
    for (const char* name : kRequired)
    {
        if (model.FindSocket(name) == nullptr)
        {
            missing.emplace_back(name);
        }
    }
    return missing;
}

WeaponVisual BuildWeaponVisual(const WeaponDefinition& definition, TextureLibrary* textures)
{
    // No quiet substitutions in here
    if (definition.model.empty())
    {
        PRED_LOG_ERROR(Gameplay, "Weapon '{}' names no model. Add \"model\" to it in weapons.json.",
                       definition.key);
        const ModelAsset marker = MissingModel(definition);
        return FromModel(marker, definition, nullptr, textures);
    }

    const std::shared_ptr<const ModelAsset> model = LoadWeaponModel(definition.model);
    if (model == nullptr)
    {
        PRED_LOG_ERROR(Gameplay, "Weapon '{}' names model '{}', which did not load from {}", definition.key,
                       definition.model, ModelPath(definition.model).string());
        const ModelAsset marker = MissingModel(definition);
        return FromModel(marker, definition, nullptr, textures);
    }
    WeaponVisual visual = FromModel(*model, definition, model, textures);
    if (!definition.fittingModel.empty())
    {
        // On the end of the barrel, which is then that much longer
        float along = 0.0f;
        for (WeaponVisual::Part& part : FittingParts(definition.fittingModel, textures))
        {
            along = std::max(along, part.high.z);
            part.rest = glm::translate(glm::mat4(1.0f), visual.muzzle) * part.rest;
            visual.parts.push_back(std::move(part));
        }
        visual.muzzle.z += along;
    }
    return visual;
}

std::vector<WeaponVisual::Part> FittingParts(const std::string& model, TextureLibrary* textures)
{
    static std::unordered_map<std::string, std::shared_ptr<const ModelAsset>> read;
    std::shared_ptr<const ModelAsset>& asset = read[model];
    if (asset == nullptr)
    {
        auto loaded = std::make_shared<ModelAsset>();
        const std::filesystem::path file = ModelPath(model);
        if (file.empty() || !loaded->LoadFromFile(file))
        {
            PRED_LOG_ERROR(Gameplay, "The fitting '{}' has no model to load", model);
            return {};
        }
        asset = std::move(loaded);
    }
    return FromModel(*asset, WeaponDefinition{}, nullptr, textures).parts;
}

ModelAsset StarterWeaponModel(const WeaponDefinition& definition)
{
    return StarterModelImpl(definition);
}

bool ExportWeaponModel(const WeaponDefinition& definition, const std::string& modelName)
{
    ModelAsset model = StarterModelImpl(definition);
    model.name = modelName;
    return model.SaveToFile(ModelPathFor(modelName, "Weapons"));
}

} // namespace pred
