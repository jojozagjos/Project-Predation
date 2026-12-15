#include "Game/Player/SuitAsset.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/ScreenCanvas.h"

#include <glm/common.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <thread>
#include <vector>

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
    key += static_cast<char>('0' + std::clamp(pattern, 0, 9));
    key += trying ? "t" : "";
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
        // (The work clothes: grey overalls, black gloves and boots -- you, 2026-12-14 -- a hood, a neck warmer and goggles.)
        {"Overall", {0.2f, 0.205f, 0.21f}},   {"WorkTrim", {0.06f, 0.06f, 0.065f}},    {"WorkHard", {0.07f, 0.072f, 0.076f}},
        {"WorkBoot", {0.028f, 0.028f, 0.03f}}, {"WorkGlove", {0.03f, 0.03f, 0.032f}}, {"WorkKnit", {0.15f, 0.155f, 0.16f}},
        {"WorkWarm", {0.05f, 0.052f, 0.056f}}, {"WorkFrame", {0.035f, 0.035f, 0.04f}}, {"WorkGlass", {0.28f, 0.11f, 0.015f}},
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

// The cloth's two maps, read once: every look's texture is made from them.
struct ClothMaps
{
    ImageData mask;
    ImageData detail;
    bool ok = false;
};
const ClothMaps& TheClothMaps()
{
    static const ClothMaps maps = []
    {
        ClothMaps read;
        const std::filesystem::path folder = Paths::AssetsRoot() / "Textures" / "suit";
        read.ok = LoadImageFile((folder / "suit_cloth_panel.png").string(), read.mask) && LoadImageFile((folder / "suit_cloth_d.png").string(), read.detail) &&
                  read.mask.width == read.detail.width && read.mask.height == read.detail.height;
        return read;
    }();
    return maps;
}

// What a pattern puts on the cloth at each point of its texture: 0 nothing, 85 the plates' colour, 170 the trim's, 255 the dark. Worked
// out from where on the suit that point is -- how far along an arm or a leg -- by going over the cloth's triangles in the texture. Kept.
enum class PatternInk : uint8_t
{
    None = 0,
    Second,
    Trim,
    Dark
};
PatternInk PatternAt(int pattern, const glm::vec3& at, bool arm, const SuitAsset& suit)
{
    // Along the limb from the shoulder or the hip, in the pose it was modelled in.
    const float side = at.x < 0.0f ? -1.0f : 1.0f;
    const float turn = glm::radians(arm ? suit.armDegrees : suit.legDegrees);
    const glm::vec3 from = arm ? glm::vec3(side * 0.207f, 1.472f, 0.0f) : glm::vec3(side * 0.099f, 0.954f, 0.0f);
    const float along = glm::dot(at - from, glm::vec3(side * std::sin(turn), -std::cos(turn), 0.0f));
    const auto within = [&](float a, float b) { return along >= a && along < b; };
    switch (pattern)
    {
    case 1: // two-tone: the sleeves, and the legs below the knee
        return along > (arm ? 0.035f : 0.45f) ? PatternInk::Second : PatternInk::None;
    case 2: // stripes: a pair round each
        if (arm ? within(0.12f, 0.15f) || within(0.168f, 0.183f) : within(0.2f, 0.24f) || within(0.262f, 0.281f))
        {
            return PatternInk::Trim;
        }
        return PatternInk::None;
    case 3: // hazard banding: slanting bars of the trim on the dark
        if (arm ? within(0.1f, 0.18f) : within(0.18f, 0.28f))
        {
            const float slant = (along + at.z * 0.9f) / 0.055f;
            return slant - std::floor(slant) < 0.5f ? PatternInk::Trim : PatternInk::Dark;
        }
        return PatternInk::None;
    default: return PatternInk::None;
    }
}

const std::vector<PatternInk>& PatternMap(int pattern, int width, int height)
{
    static std::map<int, std::vector<PatternInk>> made;
    std::vector<PatternInk>& map = made[pattern];
    const SuitAsset* suit = SharedSuitAsset();
    if (!map.empty() || suit == nullptr)
    {
        return map;
    }
    map.assign(static_cast<size_t>(width) * static_cast<size_t>(height), PatternInk::None);
    std::vector<bool> armBone(suit->bones.size(), false);
    std::vector<bool> legBone(suit->bones.size(), false);
    for (size_t b = 0; b < suit->bones.size(); ++b)
    {
        armBone[b] = suit->bones[b].find("_arm_") != std::string::npos || suit->bones[b].rfind("hand_", 0) == 0 || suit->bones[b].rfind("shoulder_", 0) == 0;
        legBone[b] = suit->bones[b].find("_leg_") != std::string::npos || suit->bones[b].rfind("foot_", 0) == 0;
    }
    for (const SuitPartAsset& part : suit->parts)
    {
        if (part.atlas != 1)
        {
            continue;
        }
        const auto share = [&](uint32_t v, const std::vector<bool>& bones)
        {
            if (part.weights.empty())
            {
                return part.bone >= 0 && bones[static_cast<size_t>(part.bone)] ? 1.0f : 0.0f;
            }
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                sum += bones[part.weights[v].bone[static_cast<size_t>(k)]] ? part.weights[v].weight[static_cast<size_t>(k)] : 0.0f;
            }
            return sum;
        };
        for (size_t t = 0; t + 2 < part.mesh.indices.size(); t += 3)
        {
            glm::vec2 uv[3];
            glm::vec3 at[3];
            float arm = 0.0f;
            float leg = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                const uint32_t v = part.mesh.indices[t + static_cast<size_t>(k)];
                uv[k] = part.mesh.vertices[v].uv * glm::vec2(static_cast<float>(width), static_cast<float>(height));
                at[k] = part.mesh.vertices[v].position;
                arm = std::max(arm, share(v, armBone));
                leg = std::max(leg, share(v, legBone));
            }
            if (std::max(arm, leg) < 0.15f)
            {
                continue;
            }
            const float area = (uv[1].x - uv[0].x) * (uv[2].y - uv[0].y) - (uv[2].x - uv[0].x) * (uv[1].y - uv[0].y);
            if (std::abs(area) < 1e-6f)
            {
                continue;
            }
            // (A few pixels past its edges, so no seam shows the plain cloth.)
            constexpr float kPast = 3.0f;
            const int x0 = std::max(static_cast<int>(std::floor(std::min({uv[0].x, uv[1].x, uv[2].x}) - kPast)), 0);
            const int x1 = std::min(static_cast<int>(std::ceil(std::max({uv[0].x, uv[1].x, uv[2].x}) + kPast)), width - 1);
            const int y0 = std::max(static_cast<int>(std::floor(std::min({uv[0].y, uv[1].y, uv[2].y}) - kPast)), 0);
            const int y1 = std::min(static_cast<int>(std::ceil(std::max({uv[0].y, uv[1].y, uv[2].y}) + kPast)), height - 1);
            const float slack = kPast * std::max({glm::length(uv[1] - uv[0]), glm::length(uv[2] - uv[1]), glm::length(uv[0] - uv[2])}) / std::abs(area);
            for (int y = y0; y <= y1; ++y)
            {
                for (int x = x0; x <= x1; ++x)
                {
                    const glm::vec2 p{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
                    const float b = ((p.x - uv[0].x) * (uv[2].y - uv[0].y) - (uv[2].x - uv[0].x) * (p.y - uv[0].y)) / area;
                    const float c = ((uv[1].x - uv[0].x) * (p.y - uv[0].y) - (p.x - uv[0].x) * (uv[1].y - uv[0].y)) / area;
                    const float a = 1.0f - b - c;
                    const bool inside = a >= 0.0f && b >= 0.0f && c >= 0.0f;
                    PatternInk& ink = map[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
                    if (inside || (a >= -slack && b >= -slack && c >= -slack && ink == PatternInk::None))
                    {
                        ink = PatternAt(pattern, at[0] * a + at[1] * b + at[2] * c, arm >= leg, *suit);
                    }
                }
            }
        }
    }
    return map;
}

// The cloth's colour texture for a look: its panel mask (red: the dark panels, green: the accent lines) coloured, over the pattern, times
// its detail (the weave's light and dark, the folds' shade).
TextureHandle ClothColour(const SuitLook& look, TextureLibrary& textures)
{
    const std::string name = "suit_cloth_colour_" + look.Key();
    if (const TextureHandle made = textures.Find(name); made.IsValid())
    {
        return made;
    }
    const ClothMaps& maps = TheClothMaps();
    const ImageData& mask = maps.mask;
    const ImageData& detail = maps.detail;
    if (!maps.ok)
    {
        PRED_LOG_WARN(Asset, "Suit: the cloth's panel or detail map is missing or does not match the other");
        return TextureHandle{};
    }
    // (The colours are linear and the detail was saved as gamma; the texture is read as gamma: worked in linear, put back. Both by
    // table: four million points, made again each time a colour is tried on at the suit locker.)
    static const std::array<float, 256> kDecode = []
    {
        std::array<float, 256> table{};
        for (size_t i = 0; i < table.size(); ++i)
        {
            table[i] = std::pow(static_cast<float>(i) / 255.0f, 2.2f);
        }
        return table;
    }();
    static const std::array<uint8_t, 4096> kEncode = []
    {
        std::array<uint8_t, 4096> table{};
        for (size_t i = 0; i < table.size(); ++i)
        {
            table[i] = static_cast<uint8_t>(std::pow(static_cast<float>(i) / 4095.0f, 1.0f / 2.2f) * 255.0f + 0.5f);
        }
        return table;
    }();
    const auto decode = [](uint8_t value) { return kDecode[value]; };
    const auto encode = [](float linear) { return kEncode[static_cast<size_t>(std::clamp(linear, 0.0f, 1.0f) * 4095.0f + 0.5f)]; };
    static const std::vector<PatternInk> kPlain;
    const std::vector<PatternInk>& pattern = look.pattern > 0 ? PatternMap(look.pattern, mask.width, mask.height) : kPlain;
    // (A row at a time, shared out among the processor's threads.)
    const int every = look.trying ? 4 : 1;
    ImageData image;
    image.width = mask.width / every;
    image.height = mask.height / every;
    image.pixels.resize(static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 4);
    const auto row = [&](int y)
    {
        size_t to = static_cast<size_t>(y) * static_cast<size_t>(image.width) * 4;
        for (int x = 0; x < image.width; ++x, to += 4)
        {
            const size_t p = (static_cast<size_t>(y * every) * static_cast<size_t>(mask.width) + static_cast<size_t>(x * every)) * 4;
            const float dark = static_cast<float>(mask.pixels[p]) / 255.0f;
            const float accent = static_cast<float>(mask.pixels[p + 1]) / 255.0f;
            const PatternInk ink = pattern.empty() ? PatternInk::None : pattern[p / 4];
            const glm::vec3& cloth = ink == PatternInk::Second ? look.plate : ink == PatternInk::Trim ? look.accent : ink == PatternInk::Dark ? look.panel : look.cloth;
            const glm::vec3 colour = glm::mix(glm::mix(cloth, look.panel, dark), look.accent, accent) * decode(detail.pixels[p]);
            image.pixels[to] = encode(colour.r);
            image.pixels[to + 1] = encode(colour.g);
            image.pixels[to + 2] = encode(colour.b);
            image.pixels[to + 3] = 255;
        }
    };
    const int threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 8);
    std::vector<std::future<void>> working;
    for (int t = 0; t < threads; ++t)
    {
        working.push_back(std::async(std::launch::async, [&, t]
                                     {
                                         for (int y = t; y < image.height; y += threads)
                                         {
                                             row(y);
                                         }
                                     }));
    }
    for (std::future<void>& part : working)
    {
        part.get();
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
    static constexpr const char* kAtlases[] = {"suit_gear", "suit_cloth", "suit_extra", "suit_clothes"};
    const std::string atlas = kAtlases[std::clamp(part.atlas, 0, 3)];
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

namespace
{
std::map<std::string, int>& LooksWorn()
{
    static std::map<std::string, int> worn;
    return worn;
}
} // namespace

void WearSuitLook(const SuitLook& look)
{
    ++LooksWorn()[look.Key()];
}

bool ShedSuitLook(const SuitLook& look, TextureLibrary& textures)
{
    const std::string key = look.Key();
    const auto found = LooksWorn().find(key);
    if (found != LooksWorn().end() && --found->second <= 0)
    {
        LooksWorn().erase(found);
        // (The company's issue kept: it is what everybody starts in.)
        if (key != SuitLook::Issued().Key())
        {
            textures.Release(textures.Find("suit_cloth_colour_" + key));
            return true;
        }
    }
    return false;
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
