#include "Game/Player/SuitAsset.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/ScreenCanvas.h"

#include <glm/common.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>

namespace pred
{

namespace
{

struct Reader
{
    const std::vector<uint8_t>& data;
    size_t at = 0;
    bool ok = true;

    template <typename T>
    T Get()
    {
        T value{};
        if (at + sizeof(T) > data.size())
        {
            ok = false;
            return value;
        }
        std::memcpy(&value, data.data() + at, sizeof(T));
        at += sizeof(T);
        return value;
    }
    std::string Text()
    {
        const uint8_t length = Get<uint8_t>();
        if (at + length > data.size())
        {
            ok = false;
            return {};
        }
        std::string text(reinterpret_cast<const char*>(data.data() + at), length);
        at += length;
        return text;
    }
    const uint8_t* Bytes(size_t count)
    {
        if (at + count > data.size())
        {
            ok = false;
            return nullptr;
        }
        const uint8_t* start = data.data() + at;
        at += count;
        return start;
    }
};

#pragma pack(push, 1)
struct FileVertex
{
    float position[3];
    float normal[3];
    float uv[2];
    uint8_t colour[4]; // what it is made of (a role), how rough (0 to 255), unused, unused
    uint8_t joints[4];
    uint8_t weights[4];
};
#pragma pack(pop)
static_assert(sizeof(FileVertex) == 44, "suit.psuit's vertex is 44 bytes");

constexpr uint32_t kVersion = 4;

} // namespace

bool SuitAsset::Load(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return false;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Reader in{data};
    const uint8_t* magic = in.Bytes(4);
    const uint32_t version = in.Get<uint32_t>();
    if (magic == nullptr || std::memcmp(magic, "PSUT", 4) != 0 || version != kVersion)
    {
        PRED_LOG_ERROR(Asset, "Suit: {} is not a suit file this game reads (version {}, wants {})", path, version, kVersion);
        return false;
    }
    bones.resize(in.Get<uint32_t>());
    for (std::string& bone : bones)
    {
        bone = in.Text();
    }
    armDegrees = in.Get<float>();
    legDegrees = in.Get<float>();
    roles.resize(in.Get<uint32_t>());
    for (std::string& role : roles)
    {
        role = in.Text();
    }
    parts.resize(in.Get<uint32_t>());
    for (SuitPartAsset& part : parts)
    {
        part.name = in.Text();
        part.atlas = in.Get<uint8_t>();
        part.finish = static_cast<SuitPartAsset::Finish>(std::min<uint8_t>(in.Get<uint8_t>(), 2));
        part.bone = in.Get<int32_t>();
        part.upgrade = in.Text();
        part.tierMin = in.Get<int32_t>();
        part.tierMax = in.Get<int32_t>();
        part.print = in.Text();
        part.printAspect = in.Get<float>();
        const uint32_t vertexCount = in.Get<uint32_t>();
        const uint32_t indexCount = in.Get<uint32_t>();
        const uint8_t* vertexBytes = in.Bytes(static_cast<size_t>(vertexCount) * sizeof(FileVertex));
        const uint8_t* indexBytes = in.Bytes(static_cast<size_t>(indexCount) * 4);
        if (!in.ok || static_cast<size_t>(part.bone + 1) > bones.size())
        {
            PRED_LOG_ERROR(Asset, "Suit: {} ends part way through, or is wrong in, its part '{}'", path, part.name);
            return false;
        }
        part.mesh.vertices.resize(vertexCount);
        part.roles.resize(vertexCount);
        part.roughness.resize(vertexCount);
        part.hand.resize(vertexCount);
        if (part.bone < 0)
        {
            part.weights.resize(vertexCount);
        }
        for (uint32_t v = 0; v < vertexCount; ++v)
        {
            FileVertex source;
            std::memcpy(&source, vertexBytes + static_cast<size_t>(v) * sizeof(FileVertex), sizeof(FileVertex));
            MeshVertex& vertex = part.mesh.vertices[v];
            vertex.position = {source.position[0], source.position[1], source.position[2]};
            vertex.normal = {source.normal[0], source.normal[1], source.normal[2]};
            vertex.uv = {source.uv[0], source.uv[1]};
            part.roles[v] = source.colour[0] < roles.size() ? source.colour[0] : 0;
            part.roughness[v] = source.colour[1];
            part.hand[v] = source.colour[2] <= 2 ? source.colour[2] : 0;
            if (part.bone < 0)
            {
                SkinWeights& weights = part.weights[v];
                for (int k = 0; k < 4; ++k)
                {
                    weights.bone[static_cast<size_t>(k)] = std::min<uint8_t>(source.joints[k], static_cast<uint8_t>(bones.size() - 1));
                    weights.weight[static_cast<size_t>(k)] = static_cast<float>(source.weights[k]) / 255.0f;
                }
            }
        }
        part.mesh.indices.resize(indexCount);
        std::memcpy(part.mesh.indices.data(), indexBytes, static_cast<size_t>(indexCount) * 4);
        for (const uint32_t index : part.mesh.indices)
        {
            if (index >= vertexCount)
            {
                PRED_LOG_ERROR(Asset, "Suit: {}'s part '{}' points past its own corners", path, part.name);
                return false;
            }
        }
        if (in.Get<uint8_t>() != 0)
        {
            const uint8_t* gripBytes = in.Bytes(static_cast<size_t>(vertexCount) * 6 * sizeof(float));
            if (gripBytes == nullptr)
            {
                PRED_LOG_ERROR(Asset, "Suit: {} ends part way through its part '{}''s grip", path, part.name);
                return false;
            }
            part.gripMove.resize(vertexCount);
            part.gripTurn.resize(vertexCount);
            for (uint32_t v = 0; v < vertexCount; ++v)
            {
                float six[6];
                std::memcpy(six, gripBytes + static_cast<size_t>(v) * sizeof(six), sizeof(six));
                part.gripMove[v] = {six[0], six[1], six[2]};
                part.gripTurn[v] = {six[3], six[4], six[5]};
            }
        }
        else
        {
            std::fill(part.hand.begin(), part.hand.end(), static_cast<uint8_t>(0));
        }
    }
    size_t triangles = 0;
    for (const SuitPartAsset& part : parts)
    {
        triangles += part.mesh.indices.size() / 3;
    }
    PRED_LOG_INFO(Asset, "Suit: {} meshes, {} triangles, {} bones, A-pose arms {:.0f} legs {:.0f} degrees, from {}", parts.size(), triangles,
                  bones.size(), armDegrees, legDegrees, path);
    return true;
}

std::string SuitLook::Key() const
{
    // Each colour to the byte, in turn.
    std::string key;
    char hex[8];
    for (const glm::vec3& colour : {cloth, panel, accent, plate, plateDark, visor})
    {
        std::snprintf(hex, sizeof(hex), "%02x%02x%02x", static_cast<int>(colour.r * 255.0f), static_cast<int>(colour.g * 255.0f),
                      static_cast<int>(colour.b * 255.0f));
        key += hex;
    }
    return key;
}

const SuitAsset* SharedSuitAsset()
{
    static std::unique_ptr<SuitAsset> asset;
    static bool tried = false;
    if (!tried)
    {
        tried = true;
        auto loaded = std::make_unique<SuitAsset>();
        const std::string path = (Paths::AssetsRoot() / "Models" / "Suit" / "suit.psuit").string();
        if (loaded->Load(path))
        {
            asset = std::move(loaded);
        }
        else
        {
            PRED_LOG_WARN(Asset, "Suit: could not read {}; the crew are drawn plain", path);
        }
    }
    return asset.get();
}

namespace
{

// A role's colour in a look: the look's where it says (the plates, the accent, the visor), what it is made of otherwise. The cloth
// and the printed patches are white here: their colours are in their textures.
glm::vec3 RoleColour(const std::string& role, const SuitLook& look)
{
    static const std::map<std::string, glm::vec3> kFixed = {
        {"Rubber", {0.045f, 0.045f, 0.048f}}, {"BootSole", {0.018f, 0.018f, 0.02f}}, {"Strap", {0.025f, 0.026f, 0.03f}},
        {"Pad", {0.1f, 0.115f, 0.14f}},       {"Glove", {0.055f, 0.052f, 0.05f}},    {"Fitting", {0.35f, 0.35f, 0.36f}},
        {"LampLens", {0.9f, 0.9f, 0.85f}},    {"Hose", {0.03f, 0.03f, 0.032f}},
    };
    if (role == "HardShell")
    {
        return look.plate;
    }
    if (role == "HardDark")
    {
        return look.plateDark;
    }
    if (role == "HardAccent" || role == "Tank")
    {
        return look.accent;
    }
    if (role == "Visor")
    {
        return look.visor;
    }
    const auto found = kFixed.find(role);
    return found != kFixed.end() ? found->second : glm::vec3(1.0f);
}

uint32_t Pack(const glm::vec3& colour, uint8_t alpha)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    // Little-endian RGBA8: red in the lowest byte, as the vertex layout reads it.
    return channel(colour.r) | (channel(colour.g) << 8) | (channel(colour.b) << 16) | (static_cast<uint32_t>(alpha) << 24);
}

// The cloth's colour texture for a look: its panel mask (red: the dark panels, green: the accent lines) coloured, times its detail
// (the weave's light and dark, the folds' shade).
TextureHandle ClothColour(const SuitLook& look, TextureLibrary& textures)
{
    const std::string name = "suit_cloth_colour_" + look.Key();
    if (const TextureHandle made = textures.Find(name); made.IsValid())
    {
        return made;
    }
    const std::filesystem::path folder = Paths::AssetsRoot() / "Textures" / "suit";
    ImageData mask;
    ImageData detail;
    if (!LoadImageFile((folder / "suit_cloth_panel.png").string(), mask) || !LoadImageFile((folder / "suit_cloth_d.png").string(), detail) ||
        mask.width != detail.width || mask.height != detail.height)
    {
        PRED_LOG_WARN(Asset, "Suit: the cloth's panel or detail map is missing or does not match the other");
        return TextureHandle{};
    }
    // (The colours are linear and the detail was saved as gamma; the texture is read as gamma: worked in linear, put back.)
    const auto decode = [](uint8_t value) { return std::pow(static_cast<float>(value) / 255.0f, 2.2f); };
    const auto encode = [](float linear) { return static_cast<uint8_t>(std::clamp(std::pow(std::max(linear, 0.0f), 1.0f / 2.2f), 0.0f, 1.0f) * 255.0f + 0.5f); };
    ImageData image = mask;
    for (size_t p = 0; p + 3 < image.pixels.size(); p += 4)
    {
        const float dark = static_cast<float>(mask.pixels[p]) / 255.0f;
        const float accent = static_cast<float>(mask.pixels[p + 1]) / 255.0f;
        const glm::vec3 colour = glm::mix(glm::mix(look.cloth, look.panel, dark), look.accent, accent) * decode(detail.pixels[p]);
        image.pixels[p] = encode(colour.r);
        image.pixels[p + 1] = encode(colour.g);
        image.pixels[p + 2] = encode(colour.b);
        image.pixels[p + 3] = 255;
    }
    return textures.UploadCutout(image, name);
}

int PowerOfTwoNear(float value)
{
    int power = 16;
    while (power < 1024 && static_cast<float>(power) * 1.41f < value)
    {
        power *= 2;
    }
    return power;
}

} // namespace

MeshData SuitMesh(const SuitAsset& suit, const SuitPartAsset& part, const SuitLook& look)
{
    std::vector<uint32_t> byRole(suit.roles.size());
    for (size_t r = 0; r < suit.roles.size(); ++r)
    {
        byRole[r] = Pack(RoleColour(suit.roles[r], look), 0);
    }
    MeshData mesh = part.mesh;
    for (size_t v = 0; v < mesh.vertices.size(); ++v)
    {
        const uint32_t colour = part.print.empty() ? byRole[part.roles[v]] : Pack(glm::vec3(1.0f), 0);
        mesh.vertices[v].color = colour | (static_cast<uint32_t>(part.roughness[v]) << 24);
    }
    return mesh;
}

Material SuitMaterial(const SuitPartAsset& part, const SuitLook& look, TextureLibrary& textures)
{
    // White, and as rough as it can be: each corner's colour and roughness say the rest.
    Material material = Material::Diffuse(glm::vec3(1.0f), 1.0f);
    // Not rained or snowed on: it would be white the moment it stepped out (Material::weathering).
    material.weathering = 0.0f;
    if (!part.print.empty())
    {
        // (Kept clear of the plate or the sleeve it lies on as they bend: Material::drawnNearer.)
        material.drawnNearer = 0.004f;
        return material;
    }
    const std::filesystem::path folder = Paths::AssetsRoot() / "Textures" / "suit";
    const std::string atlas = part.atlas == 1 ? "suit_cloth" : "suit_gear";
    material.baseColorTexture = part.atlas == 1 ? ClothColour(look, textures)
                                                : textures.LoadSurfaceMap((folder / (atlas + "_d.png")).string(), atlas + "_d");
    material.normalTexture = textures.LoadSurfaceMap((folder / (atlas + "_n.png")).string(), atlas + "_n");
    material.normalByUV = material.normalTexture.IsValid();
    // (A lamp's lens is dark until the lamp is switched on: PlayerBody::SetLampLit.)
    if (part.finish == SuitPartAsset::Finish::Glass)
    {
        material.metallic = 0.6f;
    }
    return material;
}

TextureHandle SuitPrint(const std::string& print, const std::string& text, float aspect, TextureLibrary& textures)
{
    aspect = std::clamp(aspect, 0.25f, 8.0f);
    std::string shown;
    for (const char c : text)
    {
        shown += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    char name[96];
    std::snprintf(name, sizeof(name), "suit_print_%s_%s_%d", print.c_str(), shown.c_str(), static_cast<int>(aspect * 100.0f));
    if (const TextureHandle made = textures.Find(name); made.IsValid())
    {
        return made;
    }
    // Drawn with square pixels at twice the size kept, then taken down to a texture whose sides are powers of two (so it has its
    // smaller copies): the edges smoothed, and stretched across the patch's own shape when it is put on.
    const int wide = 512;
    const int high = std::max(16, static_cast<int>(std::lround(static_cast<float>(wide) / aspect)));
    ScreenCanvas canvas(wide, high);
    // A stitched patch: the dark ground, a light edge round it.
    const Rgb ground{30, 32, 34};
    const Rgb thread{196, 198, 192};
    const Rgb orange{238, 116, 30};
    canvas.Clear(ground);
    const float edge = static_cast<float>(high) * 0.06f;
    canvas.Fill(0.0f, 0.0f, static_cast<float>(wide), edge, {84, 86, 86});
    canvas.Fill(0.0f, static_cast<float>(high) - edge, static_cast<float>(wide), static_cast<float>(high), {84, 86, 86});
    canvas.Fill(0.0f, 0.0f, edge, static_cast<float>(high), {84, 86, 86});
    canvas.Fill(static_cast<float>(wide) - edge, 0.0f, static_cast<float>(wide), static_cast<float>(high), {84, 86, 86});
    if (print == "logo")
    {
        KestrelStation::DrawLogo(canvas, static_cast<float>(wide) * 0.1f, static_cast<float>(high) * 0.22f, static_cast<float>(wide) * 0.8f,
                                 static_cast<float>(high) * 0.56f, thread, orange);
    }
    else if (!shown.empty())
    {
        // As big as fits inside the edge.
        const int byWidth = static_cast<int>((static_cast<float>(wide) * 0.84f) / (static_cast<float>(shown.size()) * 6.0f));
        const int byHeight = static_cast<int>((static_cast<float>(high) * 0.62f) / 7.0f);
        const int scale = std::max(1, std::min(byWidth, byHeight));
        canvas.Text((wide - canvas.TextWidth(shown.c_str(), scale)) / 2, (high - 7 * scale) / 2, shown.c_str(), thread, scale);
    }
    ImageData image;
    image.width = PowerOfTwoNear(static_cast<float>(wide) * 0.5f);
    image.height = PowerOfTwoNear(static_cast<float>(high) * 0.5f);
    image.pixels.assign(static_cast<size_t>(image.width * image.height * 4), 255);
    // Each pixel kept the average of the drawn ones under it, four by four.
    constexpr int kSamples = 4;
    for (int y = 0; y < image.height; ++y)
    {
        for (int x = 0; x < image.width; ++x)
        {
            int sum[3] = {0, 0, 0};
            for (int sy = 0; sy < kSamples; ++sy)
            {
                for (int sx = 0; sx < kSamples; ++sx)
                {
                    const float u = (static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSamples) / static_cast<float>(image.width);
                    const float v = (static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSamples) / static_cast<float>(image.height);
                    const int px = std::min(wide - 1, static_cast<int>(u * static_cast<float>(wide)));
                    const int py = std::min(high - 1, static_cast<int>(v * static_cast<float>(high)));
                    const uint8_t* source = &canvas.image.pixels[static_cast<size_t>((py * wide + px) * 4)];
                    sum[0] += source[0];
                    sum[1] += source[1];
                    sum[2] += source[2];
                }
            }
            uint8_t* target = &image.pixels[static_cast<size_t>((y * image.width + x) * 4)];
            for (int c = 0; c < 3; ++c)
            {
                target[c] = static_cast<uint8_t>(sum[c] / (kSamples * kSamples));
            }
        }
    }
    return textures.UploadCutout(image, name);
}

} // namespace pred
