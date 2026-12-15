#pragma once

#include "Engine/Assets/ModelAsset.h"

#include <filesystem>
#include <string>
#include <vector>

namespace pred
{
// Reads a glTF 2.0 binary file into an editable model
struct GltfImportOptions
{
    // The longest side the model is scaled to, in metres
    float targetSize = 0.6f;
    // Turned about each axis, in degrees, before anything else
    glm::vec3 rotationDegrees{0.0f};
    // Slides the origin to the middle of the model's footprint first
    bool centre = true;
    // Where the images embedded in the file are written
    std::filesystem::path textureDirectory;
    std::string texturePrefix;
    // Parts to leave out, by name, before the model is scaled and centred
    std::vector<std::string> skipParts;
    // Read as the model was made, for one made for the game
    bool asAuthored = false;
};

// Returns false and leaves `out` untouched when the file cannot be read or holds no triangles
bool LoadGlbModel(const std::filesystem::path& file, const GltfImportOptions& options, ModelAsset& out,
                  std::string* error = nullptr);

// True when the extension is one LoadGlbModel will take
bool IsGltfFile(const std::filesystem::path& file);

} // namespace pred
