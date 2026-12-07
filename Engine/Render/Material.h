#pragma once

#include "Engine/Render/TextureLibrary.h"

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace pred
{

// Metallic-roughness surface parameters, matching the glTF convention so imported assets map
// directly onto it.
struct Material
{
    glm::vec3 baseColor{0.75f, 0.75f, 0.78f};
    float metallic = 0.0f;
    float roughness = 0.85f;
    glm::vec3 emissive{0.0f};
    // How much of a flat mirror.s reflection this surface shows, 0 to 1.
    //
    // Only meaningful on a surface lying in the mirror plane the renderer was given: this is a
    // planar reflection, which is one flat surface rendered from a camera reflected across it, not
    // a property any surface can have. Anything else with this set shows somebody else.s reflection
    // smeared across it, so it is set by the map on the panels that are mirrors and nowhere else.
    float reflectivity = 0.0f;

    // Multiplied into the base colour. An invalid handle draws the library's single white pixel, so
    // an untextured material is a textured one whose texture happens to be white and the shader
    // needs no branch.
    TextureHandle baseColorTexture;
    // The glow painted by the texture: emissive times what the texture shows there, and times its alpha, a screen lit
    // where its picture is and dark between, and not at all where the alpha is nought. Off, the glow is the same all over.
    bool emissiveTextured = false;
    // Or the glow times the colour painted on each vertex: brighter here, dimmer there, on one mesh (a creature's eye -- its slit bright,
    // its iris round it dim).
    bool emissiveByColour = false;

    // A surface texture set laid on by where things are rather than by their own coordinates: a normal map beside the
    // base colour (its roughness in the colour's alpha), both repeating every `surfaceScale` metres across whatever the
    // material is on, from whichever side it faces (0: off, and the mesh's own coordinates are used as ever). For level
    // geometry, which is boxes whose coordinates only stretch one copy over each face.
    TextureHandle normalTexture;
    // Or, with no surface set laid on (surfaceScale 0), a normal map by the mesh's own coordinates: a model's baked detail -- the crew
    // suit's folds, seams and fittings -- on a lighter mesh than it was sculpted as. (OpenGL style, as Blender bakes them.)
    bool normalByUV = false;
    float surfaceScale = 0.0f;
    // How much of the set's own colour shows (1 all; 0 none, only its light and dark): a photograph's paint and rust
    // fighting the colour asked of the surface is let go of.
    float surfaceKeep = 1.0f;
    // Whether the set is natural ground, whose repeat is hidden by blending it with a larger, turned copy of itself --
    // not for anything laid in a grid (paving, plate), which would come out in diamonds.
    bool surfaceNatural = false;
    // Laid on the thing itself rather than by where it is in the world: for anything that moves, which a set laid on the
    // world would slide across.
    bool surfaceOnThing = false;
    // Worn paint (0: off): the set is read as a photograph of painted metal -- its saturated parts the paint, which takes
    // the material's own colour, its grey parts (chips, scratches) bare metal of `bareMetal`, whatever the paint -- and this
    // much of the wear shows, more in some patches than others (about 1: as the photograph has it).
    float surfaceWear = 0.0f;
    glm::vec3 bareMetal{0.62f, 0.63f, 0.64f};
    // And a second set where the surface is steep -- a world's rock showing through its ground on the slopes -- blended in
    // as the slope passes what anybody can stand on, repeating every `steepScale` metres (0: none), its colour times
    // `steepTint` (the first set's average colour over its own, so each is tinted to the colour asked of it).
    TextureHandle steepColorTexture;
    TextureHandle steepNormalTexture;
    float steepScale = 0.0f;
    glm::vec3 steepTint{1.0f};
    // And a second ground set across the first, in patches -- grass giving way to bare earth, rock breaking through gravel
    // -- their edges ragged by which set stands higher there, repeating every `blendScale` metres (0: none), its colour
    // `blendTint` times the set over its average -- its own, whatever the material's and what is painted under it.
    // `blendShare` of the ground is it, about; and within `blendShore` metres above open water (Environment::waterLevel),
    // all of it: a beach.
    TextureHandle blendColorTexture;
    TextureHandle blendNormalTexture;
    float blendScale = 0.0f;
    glm::vec3 blendTint{1.0f};
    float blendShare = 0.0f;
    float blendShore = 0.0f;

    // Living tissue that grows, beats and dies across its surface -- a nest's skin -- driven from here and
    // from each vertex's texture coordinates: x how far along the growth from its source, y how far it
    // stands off the surface under it. x = on (0 for everything else), y = how far it has grown, z = how
    // far death has come out (negative: alive), w = how far behind the death it has rotted down.
    glm::vec4 organic{0.0f};
    // x = where the beat is (0..1), y = how hard it beats, z = how long the beat takes to cross a metre
    // (in beats); w is drawnNearer (SceneRenderer packs it in).
    glm::vec4 organicBeat{0.0f};
    // Cut out by its base colour texture's alpha (below a half is not there at all), seen from both sides, and lit through
    // from behind a little: a leaf, a blade of grass, on a flat card (Game/World/Foliage). Its shadow is cut out the same.
    bool cutout = false;
    // And not a plant: held still -- a cut-out that is not a leaf or a blade of grass (water on a window) is not bent by the wind.
    bool still = false;
    // See-through: glass, this much of what is behind it hidden by it (0 not glass: solid). Drawn after the world over it,
    // blended, from both sides, catching the light and the sky as glass does, casting no shadow (SceneRenderer::DrawGlass).
    float glass = 0.0f;
    // And glass that is a glow over the world rather than a window (the burning air over a nose): its depth written, so the haze and
    // the cloud worked out after the world, from how far off each point of the picture is, are of where it is -- not of the sky
    // behind it, drawn over it.
    bool glassDepth = false;
    // And ground cover (a cut-out card too): grass drawn round the eye, each tuft growing up out of the ground as the eye
    // nears and sinking back into it going away, by how far off it is now -- its vertices' colour saying which tufts go first
    // (red), how high each point is over the ground (green, in metres over 1.5) and how light its card (blue, 0.6 to 1.4 of
    // the colour); dark at its roots.
    bool cover = false;
    // A mark laid on a surface -- a stain, soot, damp -- rather than a thing: its vertices' colour multiplied into whatever is
    // drawn under it already (fs_decal), after the world, writing no depth. White changes nothing, so its edge fades into the
    // surface whatever that is, and two over each other both darken it -- drawn over it as a solid colour, the pale edge of one
    // laid over another cut a hard line round it.
    bool decal = false;
    // How much it has been out in the weather, 0 to 1: rained and snowed on where the sky reaches it (Environment wetness,
    // snowCover) as the ground is at 1 -- the ground, buildings, the things left lying out -- wet soon and snowed on slowly as
    // it goes up from nought (a shuttle just come down), and never at nought: anything that moves about -- a body, a
    // creature, what is held -- which would be white the moment it stepped outside.
    float weathering = 1.0f;
    // Drawn this many metres nearer the eye than it is (lit where it is): a printed patch lying on a curved plate, whose surface,
    // straight between its corners, bulged up through the patch's middle -- the end of a CIRRA mark sank into the chest (you,
    // 2026-12-07). Kept to a few millimetres, so it never shows over what is really in front of it.
    float drawnNearer = 0.0f;

    static Material Diffuse(const glm::vec3& color, float roughness = 0.85f)
    {
        Material material;
        material.baseColor = color;
        material.roughness = roughness;
        return material;
    }

    // A mirror: polished metal that also shows the planar reflection.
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
