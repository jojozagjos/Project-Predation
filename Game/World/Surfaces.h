#pragma once

#include "Engine/Render/Material.h"
#include "Engine/Render/TextureLibrary.h"

#include <filesystem>
#include <string>

namespace pred
{
class TextureLibrary;

// Surface texture sets
namespace Surfaces
{
// The foliage atlas (Foliage::Atlas), made and uploaded the first time it is wanted
TextureHandle FoliageAtlas();
// A cut-out picture of Assets/Textures (Tools/CreatureSkins/cards.js)
TextureHandle Card(const std::string& name);
// Every page, label and screen the props carry (Assets/Models/Source/Props/prints)
TextureHandle Prints();
// A building's own sheet of them (SitePrints), and given back when it is taken away
TextureHandle OwnPrints(ImageData&& sheet);
void ReleasePrints(TextureHandle sheet);
// What shows in a deposit: `ore` its key in the hold
Material Ore(const std::string& ore, const glm::vec3& colour);

// Where the sets are uploaded
void SetLibrary(TextureLibrary* textures);

void Prefetch(const std::string& set);
// Every set the last run asked for, written down when it had started (RememberUsed)
void PrefetchRemembered(const std::filesystem::path& file);
void RememberUsed(const std::filesystem::path& file);

// `material` with the named set laid on it, repeating every `metres`
Material Apply(Material material, const std::string& name, float metres, float keep = 1.0f, bool natural = false);
// A second set where it is steep, on a material with a set laid on it already
Material ApplySteep(Material material, const std::string& name, float metres);
// A second ground set across the first in patches, `share` of it about (Material::blendShare)
Material ApplyBlend(Material material, const std::string& name, float metres, const glm::vec3& colour, float share, float shore);
// A model's own painted picture, laid by its own coordinates: Assets/Textures/<name>.png, and its relief and shine (skin.py)
Material Skin(const std::string& name);
// `material` painted and worn
Material ApplyWorn(Material material, const std::string& name, float metres, float wear);

// What a step on something sounds like
uint32_t StepOf(const Material& material);
uint32_t StepOfSet(const std::string& name, bool metal);
const char* StepName(uint32_t tag);
// Whether the ground at (x, z) on a site is one of the outcrops of its rock showing through it
bool OutcropAt(float x, float z, float normalUp);
// Whether it is the second ground set laid across the first there; `lean` is SiteTerrain::SecondLean
bool BlendAt(float x, float z, float y, float share, float waterLevel, float shore, float lean = 0.0f);
// Whether a set is loose stuff that gathers in the hollows, not what shows bare on the crests
bool GathersLow(const std::string& name);

} // namespace Surfaces

} // namespace pred
