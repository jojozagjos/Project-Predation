#include "Game/World/Surfaces.h"

#include "Game/World/Foliage.h"

#include "Engine/Core/Paths.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

namespace pred
{
namespace Surfaces
{
namespace
{
TextureLibrary* g_textures = nullptr;

// Which set each base colour texture laid on is, for what a step on it sounds like
std::vector<std::string> g_setOf;
// Every set asked for since the game started, in order
std::vector<std::string> g_used;

std::string File(const std::string& set, const char* kind)
{
    const std::filesystem::path folder = Paths::AssetsRoot() / "Textures" / set;
    for (const char* extension : {".png", ".jpg", ".jpeg"})
    {
        const std::filesystem::path file = folder / (set + "_" + kind + extension);
        if (std::filesystem::exists(file))
        {
            return file.string();
        }
    }
    return std::string();
}

// The map of a set
TextureHandle Map(const std::string& set, const char* kind)
{
    if (std::find(g_used.begin(), g_used.end(), set) == g_used.end())
    {
        g_used.push_back(set);
    }
    const std::string file = File(set, kind);
    if (file.empty())
    {
        return TextureHandle{};
    }
    if (std::string(kind) == "BaseColor")
    {
        const TextureHandle handle = g_textures->LoadSurfaceColour(file, File(set, "Roughness"), "surface/" + set + "/" + kind);
        if (handle.IsValid())
        {
            g_setOf.resize(std::max<size_t>(g_setOf.size(), static_cast<size_t>(handle.index) + 1));
            g_setOf[handle.index] = set;
        }
        return handle;
    }
    // How high it stands in its alpha, all of it level where there is no such map
    return g_textures->LoadSurfaceColour(file, File(set, "Height"), "surface/" + set + "/" + kind);
}

} // namespace

void SetLibrary(TextureLibrary* textures)
{
    g_textures = textures;
}

TextureHandle FoliageAtlas()
{
    if (g_textures == nullptr)
    {
        return TextureHandle{};
    }
    // Slow to draw, so only once
    const TextureHandle made = g_textures->Find("foliage_atlas");
    return made.IsValid() ? made : g_textures->UploadCutout(Foliage::Atlas(), "foliage_atlas");
}

TextureHandle Card(const std::string& name)
{
    if (g_textures == nullptr)
    {
        return TextureHandle{};
    }
    if (const TextureHandle made = g_textures->Find("card/" + name); made.IsValid())
    {
        return made;
    }
    ImageData image;
    if (!LoadImageFile((Paths::AssetsRoot() / "Textures" / (name + ".png")).string(), image))
    {
        return TextureHandle{};
    }
    return g_textures->UploadCutout(image, "card/" + name);
}

TextureHandle Prints()
{
    if (g_textures == nullptr)
    {
        return TextureHandle{};
    }
    return g_textures->LoadSurfaceMap((Paths::AssetsRoot() / "Textures" / "prints.png").string(), "prints");
}

TextureHandle OwnPrints(ImageData&& sheet)
{
    if (g_textures == nullptr || !sheet.IsValid())
    {
        return TextureHandle{};
    }
    static uint32_t made = 0;
    const TextureHandle handle = g_textures->CreateDynamic(sheet.width, sheet.height, "site_prints_" + std::to_string(made++));
    g_textures->Update(handle, std::move(sheet));
    return handle;
}

void ReleasePrints(TextureHandle sheet)
{
    if (g_textures != nullptr)
    {
        g_textures->Release(sheet);
    }
}

Material Ore(const std::string& ore, const glm::vec3& colour)
{
    Material vein = Material::Diffuse(colour, 0.85f);
    if (ore == "res_crystal")
    {
        vein.roughness = 0.12f;
        vein.emissive = colour * 0.08f;
        vein.weathering = 0.0f;
        return vein;
    }
    if (ore == "res_iron" || ore == "res_copper")
    {
        vein.roughness = 0.45f;
        vein.metallic = 0.4f;
    }
    vein = Apply(vein, ore == "res_helium3" ? "regolith" : "rock_cliff", 0.8f, 0.25f);
    vein.weathering = 0.0f;
    return vein;
}

void Prefetch(const std::string& set)
{
    if (g_textures == nullptr)
    {
        return;
    }
    if (const std::string colour = File(set, "BaseColor"); !colour.empty())
    {
        g_textures->PrefetchSurface(colour, File(set, "Roughness"), true, "surface/" + set + "/BaseColor");
    }
    if (const std::string normal = File(set, "Normal"); !normal.empty())
    {
        g_textures->PrefetchSurface(normal, File(set, "Height"), true, "surface/" + set + "/Normal");
    }
}

void PrefetchRemembered(const std::filesystem::path& file)
{
    std::ifstream in(file);
    std::string set;
    while (std::getline(in, set))
    {
        if (!set.empty() && set.find_first_of("/\\.") == std::string::npos)
        {
            Prefetch(set);
        }
    }
}

void RememberUsed(const std::filesystem::path& file)
{
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file, std::ios::trunc);
    for (const std::string& set : g_used)
    {
        out << set << '\n';
    }
}

Material Apply(Material material, const std::string& name, float metres, float keep, bool natural)
{
    if (g_textures == nullptr || metres <= 0.0f)
    {
        return material;
    }
    const TextureHandle colour = Map(name, "BaseColor");
    if (!colour.IsValid())
    {
        return material;
    }
    material.baseColorTexture = colour;
    const glm::vec3 mean = g_textures->MeanColour(colour);
    const glm::vec3 drawn = glm::mix(glm::vec3(glm::dot(mean, glm::vec3(0.2126f, 0.7152f, 0.0722f))), mean, std::clamp(keep, 0.0f, 1.0f));
    material.baseColor /= glm::max(drawn, glm::vec3(0.02f));
    material.surfaceKeep = keep;
    material.surfaceNatural = natural;
    material.normalTexture = Map(name, "Normal");
    material.surfaceScale = metres;
    return material;
}

Material Skin(const std::string& name)
{
    Material material = Material::Diffuse(glm::vec3(1.0f), 0.6f);
    if (g_textures == nullptr)
    {
        return material;
    }
    const std::filesystem::path folder = Paths::AssetsRoot() / "Textures";
    material.baseColorTexture = g_textures->LoadFromFile((folder / (name + ".png")).string(), "skin/" + name);
    material.normalTexture = g_textures->LoadFromFile((folder / (name + "_surface.png")).string(), "skin/" + name + "_surface");
    material.normalByUV = material.normalTexture.IsValid();
    material.normalPacked = material.normalByUV;
    return material;
}

Material ApplyWorn(Material material, const std::string& name, float metres, float wear)
{
    if (g_textures == nullptr || metres <= 0.0f || wear <= 0.0f)
    {
        return material;
    }
    const TextureHandle colour = Map(name, "BaseColor");
    if (!colour.IsValid())
    {
        return material;
    }
    const glm::vec3 mean = g_textures->MeanColour(colour);
    material.baseColor /= std::max(std::max(mean.r, std::max(mean.g, mean.b)), 0.05f);
    material.baseColorTexture = colour;
    material.normalTexture = Map(name, "Normal");
    material.surfaceScale = metres;
    material.surfaceKeep = 0.0f;
    material.surfaceWear = wear;
    return material;
}

Material ApplySteep(Material material, const std::string& name, float metres)
{
    if (g_textures == nullptr || metres <= 0.0f || material.surfaceScale <= 0.0f)
    {
        return material;
    }
    const TextureHandle colour = Map(name, "BaseColor");
    if (!colour.IsValid())
    {
        return material;
    }
    material.steepColorTexture = colour;
    material.steepNormalTexture = Map(name, "Normal");
    material.steepScale = metres;
    // The material's colour is already over the first set's average
    const glm::vec3 first = g_textures->MeanColour(material.baseColorTexture);
    const glm::vec3 firstDrawn = glm::mix(glm::vec3(glm::dot(first, glm::vec3(0.2126f, 0.7152f, 0.0722f))), first, material.surfaceKeep);
    const glm::vec3 own = g_textures->MeanColour(colour);
    const glm::vec3 ownDrawn = glm::mix(glm::vec3(glm::dot(own, glm::vec3(0.2126f, 0.7152f, 0.0722f))), own, 0.35f);
    material.steepTint = firstDrawn / glm::max(ownDrawn, glm::vec3(0.02f));
    return material;
}

Material ApplyBlend(Material material, const std::string& name, float metres, const glm::vec3& colour, float share, float shore)
{
    if (g_textures == nullptr || metres <= 0.0f || material.surfaceScale <= 0.0f || (share <= 0.0f && shore <= 0.0f))
    {
        return material;
    }
    const TextureHandle texture = Map(name, "BaseColor");
    if (!texture.IsValid())
    {
        return material;
    }
    material.blendColorTexture = texture;
    material.blendNormalTexture = Map(name, "Normal");
    material.blendScale = metres;
    material.blendShare = share;
    material.blendShore = shore;
    // Its own colour, over this set's average as drawn
    const glm::vec3 mean = g_textures->MeanColour(texture);
    const glm::vec3 drawn = glm::mix(glm::vec3(glm::dot(mean, glm::vec3(0.2126f, 0.7152f, 0.0722f))), mean, material.surfaceKeep);
    material.blendTint = colour / glm::max(drawn, glm::vec3(1.0e-3f));
    return material;
}

namespace
{
// The footstep surfaces, as numbered for a body's tag
constexpr const char* kSteps[] = {"concrete", "stone", "metal", "gravel", "wood", "snow", "sand", "grass", "dirt", "ice"};

} // namespace

uint32_t StepOfSet(const std::string& name, bool metal)
{
    struct Sounds
    {
        const char* set;
        const char* step;
    };
    static constexpr Sounds kSounds[] = {
        {"snow_02", "snow"},          {"regolith", "gravel"},       {"rock_ground", "gravel"},  {"sand", "sand"},
        {"basalt", "gravel"},         {"wet_rock", "gravel"},       {"grass_dirt", "grass"},    {"jungle_floor", "grass"},
        {"toxic_crust", "dirt"},      {"storm_flats", "gravel"},    {"crystal_ground", "ice"},  {"rock_cliff", "stone"},
        {"soil_cliff", "dirt"},       {"ice_cliff", "ice"},         {"concrete_slab", "concrete"}, {"pavement", "concrete"},
        {"asphalt", "concrete"},      {"blast_wall", "concrete"},   {"facility_floor", "concrete"}, {"facility_wall", "concrete"},
        {"concrete_pillar", "concrete"}, {"plant_grime", "concrete"}, {"deck_plate", "metal"},   {"facility_stairs", "metal"},
        {"metal_grate", "metal"},     {"tabletop", "wood"},       {"fabric_cushion", "wood"},
    };
    std::string step = metal ? "metal" : "concrete";
    for (const Sounds& sounds : kSounds)
    {
        if (name == sounds.set)
        {
            step = sounds.step;
            break;
        }
    }
    // Any other set of plate, panel or paint
    if (!name.empty() && step == "concrete" && (name.find("metal") != std::string::npos || name.find("hull") != std::string::npos ||
                                                name.find("panel") != std::string::npos || name.find("plat") != std::string::npos ||
                                                name.find("cladding") != std::string::npos || name.find("crate") != std::string::npos ||
                                                name.find("shell") != std::string::npos || name.find("roof") != std::string::npos))
    {
        step = "metal";
    }
    for (size_t i = 0; i < std::size(kSteps); ++i)
    {
        if (step == kSteps[i])
        {
            return static_cast<uint32_t>(i) + 1u;
        }
    }
    return 1u;
}

uint32_t StepOf(const Material& material)
{
    const bool metal = material.metallic > 0.3f;
    if (material.surfaceScale > 0.0f && material.baseColorTexture.IsValid() && material.baseColorTexture.index < g_setOf.size())
    {
        return StepOfSet(g_setOf[material.baseColorTexture.index], metal);
    }
    return StepOfSet(std::string(), metal);
}

namespace
{
// As fs_mesh's SurfaceHash and SurfacePatches
float PatchHash(float x, float z)
{
    const auto fract = [](float v) { return v - std::floor(v); };
    float px = fract(x * 0.1031f);
    float pz = fract(z * 0.1030f);
    const float d = px * (pz + 33.33f) + pz * (px + 33.33f);
    px += d;
    pz += d;
    return fract((px + pz) * px);
}

float Patches(float x, float z)
{
    const float ix = std::floor(x);
    const float iz = std::floor(z);
    float fx = x - ix;
    float fz = z - iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    const float a = PatchHash(ix, iz);
    const float b = PatchHash(ix + 1.0f, iz);
    const float c = PatchHash(ix, iz + 1.0f);
    const float d = PatchHash(ix + 1.0f, iz + 1.0f);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz;
}

} // namespace

bool OutcropAt(float x, float z, float normalUp)
{
    const float spread = Patches(x * 0.035f + 7.3f, z * 0.035f + 1.9f) * 0.65f + Patches(x * 0.11f, z * 0.11f) * 0.35f;
    const float rise = std::clamp((0.996f - normalUp) / (0.996f - 0.975f), 0.0f, 1.0f);
    return spread > 0.71f && rise > 0.5f;
}

namespace
{
float BlendLay(float x, float z, float share, float lean)
{
    const float patch = Patches(x * 0.017f + 41.3f, z * 0.017f + 13.7f) * 0.5f + Patches(x * 0.053f + 5.1f, z * 0.053f + 23.9f) * 0.25f +
                        Patches(x * 0.19f + 2.3f, z * 0.19f + 8.8f) * 0.13f + Patches(x * 0.7f + 7.7f, z * 0.7f + 1.1f) * 0.08f +
                        Patches(x * 2.3f + 4.4f, z * 2.3f + 9.2f) * 0.04f;
    return (patch - 0.5f) * 0.75f + lean * 0.22f - (0.5f - std::clamp(share, 0.0f, 1.0f)) * 0.45f;
}

float ShoreLay(float x, float z, float y, float waterLevel, float shore)
{
    // From the water up to about `shore` metres above it
    return (waterLevel + shore * (0.6f + 0.8f * Patches(x * 0.13f + 3.3f, z * 0.13f + 6.1f)) - y) * 0.25f;
}

} // namespace

bool GathersLow(const std::string& name)
{
    return name == "regolith" || name == "sand" || name == "jungle_floor" || name == "storm_flats";
}

bool BlendAt(float x, float z, float y, float share, float waterLevel, float shore, float lean)
{
    const float lay = share > 0.0f ? BlendLay(x, z, share, lean) : -1.0f;
    return std::max(lay, shore > 0.0f ? ShoreLay(x, z, y, waterLevel, shore) : -1.0f) > 0.0f;
}

const char* StepName(uint32_t tag)
{
    return tag >= 1 && tag <= std::size(kSteps) ? kSteps[tag - 1] : nullptr;
}

} // namespace Surfaces

} // namespace pred
