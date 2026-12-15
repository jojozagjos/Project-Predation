#pragma once

#include <bgfx/bgfx.h>

#include <glm/vec3.hpp>

#include <cstdint>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
// CPU-side image, before upload
struct ImageData
{
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // rgba8, row major, top row first

    bool IsValid() const
    {
        return width > 0 && height > 0 &&
               pixels.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    }
};

// Decodes PNG, JPEG or anything else stb reads, from memory or from a file
bool DecodeImage(const uint8_t* bytes, size_t count, ImageData& out);
bool LoadImageFile(const std::string& file, ImageData& out);
// Writes an image out as a PNG
bool WritePng(const std::string& file, const ImageData& image);

struct TextureHandle
{
    static constexpr uint16_t kInvalid = 0xffff;
    uint16_t index = kInvalid;

    bool IsValid() const { return index != kInvalid; }
    bool operator==(const TextureHandle& other) const = default;
};

// Owns every uploaded texture for the lifetime of the renderer
class TextureLibrary
{
public:
    void Init();
    void Shutdown();

    TextureHandle White() const { return TextureHandle{0}; }
    // A normal map that bends nothing
    TextureHandle FlatNormal() const { return TextureHandle{1}; }
    // A surface map
    TextureHandle LoadSurfaceMap(const std::string& file, const std::string& name);
    // A set's colour map, as LoadSurfaceMap, with its roughness map in its alpha
    TextureHandle LoadSurfaceColour(const std::string& file, const std::string& roughnessFile, const std::string& name);
    void PrefetchSurface(const std::string& file, const std::string& roughnessFile, bool packRoughness, const std::string& name);
    // A surface map's average colour, in linear light
    glm::vec3 MeanColour(TextureHandle handle) const;
    // Uploads, or returns what is already under that name
    TextureHandle Upload(const ImageData& image, const std::string& name);
    TextureHandle UploadCutout(const ImageData& image, const std::string& name);
    // Reads a file and uploads it
    TextureHandle LoadFromFile(const std::string& file, const std::string& name);
    TextureHandle Find(const std::string& name) const;
    // One that is drawn into again and again
    TextureHandle CreateDynamic(int width, int height, const std::string& name);
    void Update(TextureHandle handle, const ImageData& image);
    // The same of a big picture just made, given up to it
    void Update(TextureHandle handle, ImageData&& image);
    void Release(TextureHandle handle);

    bgfx::TextureHandle Get(TextureHandle handle) const;
    size_t Count() const { return m_textures.size(); }

private:
    // A surface map made ready to upload
    struct PreparedSurface
    {
        bool ok = false;
        int width = 0;
        int height = 0;
        uint8_t mips = 0;
        std::vector<uint8_t> all;
        glm::vec3 mean{1.0f};
    };
    static PreparedSurface PrepareSurface(const std::string& file, const std::string& roughnessFile, bool packRoughness);
    // What LoadSurfaceMap and LoadSurfaceColour share
    TextureHandle LoadSurface(const std::string& file, const std::string& roughnessFile, bool packRoughness, const std::string& name);
    // Those being made on other threads, by name
    std::unordered_map<std::string, std::future<PreparedSurface>> m_pending;

    struct Entry
    {
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        std::string name;
        uint64_t print = 0; // what Update last put in it, as a number
    };

    std::vector<Entry> m_textures;
    std::unordered_map<std::string, uint16_t> m_byName;
    std::unordered_map<uint16_t, glm::vec3> m_means;
};

} // namespace pred
