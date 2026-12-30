#pragma once

#include "Engine/Render/TextureLibrary.h"

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace pred
{
struct Material
{
    glm::vec3 baseColor{0.75f, 0.75f, 0.78f};
    float metallic = 0.0f;
    float roughness = 0.85f;
    glm::vec3 emissive{0.0f};
    // How much of a flat mirror.s reflection this surface shows, 0 to 1
    float reflectivity = 0.0f;

    // Multiplied into the base colour
    TextureHandle baseColorTexture;
    // The glow painted by the texture
    bool emissiveTextured = false;
    // Or the glow times the colour painted on each vertex
    bool emissiveByColour = false;

    TextureHandle normalTexture;
    // Or, with no surface set laid on (surfaceScale 0), a normal map by the mesh's own coordinates
    bool normalByUV = false;
    // Woven cloth, laid by the same coordinates: how many of its squares go across the whole of them
    float weave = 0.0f;
    // And that map holding more: red and green the normal, blue how metallic, alpha how rough
    bool normalPacked = false;
    float surfaceScale = 0.0f;
    // How much of the set's own colour shows
    float surfaceKeep = 1.0f;
    // Whether the set is natural ground, whose repeat is hidden by blending it with a larger
    bool surfaceNatural = false;
    // Laid on the thing itself
    bool surfaceOnThing = false;
    // Or on a skinned thing as it is at rest (MeshLibrary::CreateSkinned), by each vertex's uv.x of it
    bool surfaceOnRest = false;
    // Worn paint
    float surfaceWear = 0.0f;
    glm::vec3 bareMetal{0.62f, 0.63f, 0.64f};
    // A second set where the surface is steep
    TextureHandle steepColorTexture;
    TextureHandle steepNormalTexture;
    float steepScale = 0.0f;
    glm::vec3 steepTint{1.0f};
    // A second ground set across the first, in patches
    TextureHandle blendColorTexture;
    TextureHandle blendNormalTexture;
    float blendScale = 0.0f;
    glm::vec3 blendTint{1.0f};
    float blendShare = 0.0f;
    float blendShore = 0.0f;

    // Living tissue that grows, beats and dies across its surface
    glm::vec4 organic{0.0f};
    // x = where the beat is (0..1), y = how hard it beats
    glm::vec4 organicBeat{0.0f};
    // Cut out by its base colour texture's alpha, seen from both sides
    bool cutout = false;
    // Not a plant
    bool still = false;
    // A trunk: bends with the wind as far as its vertices' alpha says (SiteScatter::Bends)
    bool bends = false;
    // A plant under the sea, going with the water; its card's foot at the picture's bottom
    bool undersea = false;
    // See-through
    float glass = 0.0f;
    // What rain is on it carried along by the air and its own weight: how far, and how fast, in its own frame
    glm::vec3 slid{0.0f};
    glm::vec3 slides{0.0f};
    // Glass that is a glow over the world
    bool glassDepth = false;
    // Ground cover (a cut-out card too): in its own colours or the grass's, and as shapes for close by or as cards
    bool cover = false;
    bool bloom = false;
    bool shaped = false;
    // A mark laid on a surface
    bool decal = false;
    // Blood thrown onto whatever is drawn there instead, where the picture's depth can be read: its kind (1 a splash, 2 a drop, 3 drips, 4 a pool), seed, width and age in seconds
    glm::vec4 mark{0.0f};
    // Ground that takes the marks of what goes over it (GroundMarks), or what grows on it
    bool soft = false;
    // How much it has been out in the weather, 0 to 1
    float weathering = 1.0f;
    // What a walker has picked up off the ground (not on tissue): its colour and how far up from the feet it has come,
    // the height of those feet in the world, and how much there is all over
    glm::vec4 soil{0.0f};
    float soilFrom = 0.0f;
    float soilOver = 0.0f;
    // Water standing on it and soaked into it, 0 to 1; 1 more while it is still being rained on (not on tissue)
    float drenched = 0.0f;
    // How far up from the feet (soilFrom) that goes, metres; 2 and over all of it
    float drenchedUp = 2.0f;
    // The outside of something large that stands over open ground: its underside takes the light that comes back up off it
    bool overGround = false;
    // Drawn this many metres nearer the eye than it is (lit where it is)
    float drawnNearer = 0.0f;

    static Material Diffuse(const glm::vec3& color, float roughness = 0.85f)
    {
        Material material;
        material.baseColor = color;
        material.roughness = roughness;
        return material;
    }

    // A mirror: polished metal that also shows the planar reflection
    static Material Mirror(const glm::vec3& color, float reflectivity = 0.85f)
    {
        Material material;
        material.baseColor = color;
        material.metallic = 1.0f;
        material.roughness = 0.04f;
        material.reflectivity = reflectivity;
        return material;
    }

    static Material Metal(const glm::vec3& color, float roughness = 0.35f)
    {
        Material material;
        material.baseColor = color;
        material.metallic = 1.0f;
        material.roughness = roughness;
        return material;
    }

    static Material Emissive(const glm::vec3& color, float strength = 1.0f)
    {
        Material material;
        material.baseColor = color;
        material.emissive = color * strength;
        return material;
    }
};

} // namespace pred
