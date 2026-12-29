#include "Engine/LoadingPicture.h"

#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <system_error>

namespace pred
{
namespace
{
constexpr float kTau = glm::two_pi<float>();
constexpr float kFar = 1.62f;        // from its middle, in its radii
constexpr float kFieldOfView = 0.62f; // up and down
constexpr float kAbove = 0.075f;     // the middle of the picture over its edge, radians
constexpr float kRoll = 0.14f;
constexpr float kAside = 0.3f;       // its star, to the right of the middle
constexpr float kStarFrom = -0.09f;  // over its edge when the loading starts and when it is done
constexpr float kStarTo = 0.055f;
constexpr float kStarAway = 40.0f;
constexpr float kStarSize = 0.011f;

float Hash(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(y) * 0xD8163841u;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

ImU32 Ink(const glm::vec3& c, float alpha)
{
    const auto channel = [](float v) { return static_cast<int>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return IM_COL32(channel(c.r), channel(c.g), channel(c.b), channel(alpha));
}

std::string Upper(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

// A round glow, brightest in the middle and nothing at its edge
void Glow(ImDrawList* draw, const ImVec2& at, float radius, const glm::vec3& colour, float alpha)
{
    constexpr int kRound = 72;
    constexpr int kRings = 10;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    draw->PrimReserve(kRound * kRings * 6, (kRound + 1) * (kRings + 1));
    const auto first = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
    for (int ring = 0; ring <= kRings; ++ring)
    {
        const float out = static_cast<float>(ring) / kRings;
        const float left = 1.0f - out;
        const ImU32 ink = Ink(colour, alpha * left * left * left);
        for (int k = 0; k <= kRound; ++k)
        {
            const float a = kTau * static_cast<float>(k) / kRound;
            draw->PrimWriteVtx({at.x + std::cos(a) * radius * out, at.y + std::sin(a) * radius * out}, uv, ink);
        }
    }
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int k = 0; k < kRound; ++k)
        {
            const int a = ring * (kRound + 1) + k;
            const int b = a + kRound + 1;
            for (const int i : {a, a + 1, b, b, a + 1, b + 1})
            {
                draw->PrimWriteIdx(static_cast<ImDrawIdx>(first + i));
            }
        }
    }
}
// Every number of how a place looks, in turn
template <typename Place, typename Each>
void EachNumber(Place& place, const Each& each)
{
    auto& look = place.look;
    for (auto* colour : {&look.groundA, &look.groundB, &look.ocean, &look.cloudColor, &look.airColor, &look.ringColor, &place.starColor})
    {
        each(colour->x);
        each(colour->y);
        each(colour->z);
    }
    for (auto* number : {&look.oceanAmount, &look.ice, &look.clouds, &look.storms, &look.air, &look.airHeight, &look.seed, &look.rings.x, &look.rings.y})
    {
        each(*number);
    }
}
} // namespace

bool LoadingPlace::Read(const std::filesystem::path& file)
{
    std::ifstream in(file);
    LoadingPlace read = *this;
    int gas = 0;
    in >> gas;
    EachNumber(read, [&in](float& number) { in >> number; });
    if (!in)
    {
        return false;
    }
    read.look.gas = gas != 0;
    *this = read;
    return true;
}

void LoadingPlace::Write(const std::filesystem::path& file) const
{
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out.precision(9);
    out << (look.gas ? 1 : 0);
    EachNumber(*this, [&out](const float& number) { out << ' ' << number; });
}

void LoadingPicture::Set(LoadingPlace place)
{
    m_place = std::move(place);
}

bool LoadingPicture::Ready(ShaderLibrary& shaders, int width, int height)
{
    if (!m_planet.IsValid() && !m_planet.Init(shaders))
    {
        return false;
    }
    if (bgfx::isValid(m_buffer) && width == m_width && height == m_height)
    {
        return true;
    }
    if (bgfx::isValid(m_buffer))
    {
        bgfx::destroy(m_buffer);
        m_buffer = BGFX_INVALID_HANDLE;
    }
    m_width = width;
    m_height = height;
    const bgfx::TextureHandle made[2] = {bgfx::createTexture2D(static_cast<uint16_t>(width), static_cast<uint16_t>(height), false, 1, bgfx::TextureFormat::BGRA8,
                                                               BGFX_TEXTURE_RT_MSAA_X4 | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP),
                                         bgfx::createTexture2D(static_cast<uint16_t>(width), static_cast<uint16_t>(height), false, 1, bgfx::TextureFormat::D24S8,
                                                               BGFX_TEXTURE_RT_MSAA_X4 | BGFX_TEXTURE_RT_WRITE_ONLY)};
    if (!bgfx::isValid(made[0]) || !bgfx::isValid(made[1]))
    {
        return false;
    }
    m_buffer = bgfx::createFrameBuffer(2, made, true);
    m_texture = made[0];
    return bgfx::isValid(m_buffer);
}

void LoadingPicture::Release()
{
    m_planet.Shutdown();
    if (bgfx::isValid(m_buffer))
    {
        bgfx::destroy(m_buffer);
    }
    m_buffer = BGFX_INVALID_HANDLE;
    m_texture = BGFX_INVALID_HANDLE;
}

void LoadingPicture::Draw(Renderer& renderer, ShaderLibrary& shaders, ImDrawList* draw, float width, float height, float time, const std::string& doing,
                          float progress)
{
    progress = std::clamp(progress, 0.0f, 1.0f);
    draw->AddRectFilled({0.0f, 0.0f}, {width, height}, IM_COL32(2, 3, 4, 255));
    if (width < 8.0f || height < 8.0f)
    {
        return;
    }
    // From over its night side, looking at its edge
    const glm::vec3 eye{0.0f, 0.0f, kFar};
    const float edge = std::asin(1.0f / kFar);
    const float towards = edge + kAbove;
    const glm::vec3 forward{0.0f, std::sin(towards), -std::cos(towards)};
    const glm::vec3 upright{0.0f, std::cos(towards), std::sin(towards)};
    const glm::vec3 sideways{1.0f, 0.0f, 0.0f};
    const glm::vec3 up = upright * std::cos(kRoll) + sideways * std::sin(kRoll);
    const glm::vec3 right = glm::cross(forward, up);
    const float tall = std::tan(kFieldOfView * 0.5f);
    const float share = height > 0.0f ? width / height : 1.0f;
    const auto seen = [&](const glm::vec3& way, ImVec2& at)
    {
        const float deep = glm::dot(way, forward);
        if (deep < 0.05f)
        {
            return false;
        }
        at = {width * (0.5f + 0.5f * glm::dot(way, right) / (deep * tall * share)), height * (0.5f - 0.5f * glm::dot(way, up) / (deep * tall))};
        return true;
    };
    // Its star along the edge a little to the right, and coming up over it
    const float over = glm::mix(kStarFrom, kStarTo, progress);
    const float down = edge + over;
    const glm::vec3 star = glm::normalize(glm::vec3(std::sin(down) * std::sin(kAside), std::sin(down) * std::cos(kAside), -std::cos(down)));
    const glm::vec3 warm = glm::mix(m_place.starColor, glm::vec3(1.0f), 0.35f);

    if (Ready(shaders, std::max(renderer.Width(), 8), std::max(renderer.Height(), 8)))
    {
        const glm::mat4 view = glm::lookAt(eye, eye + forward, up);
        const glm::mat4 projection = renderer.HomogeneousDepth() ? glm::perspectiveRH_NO(kFieldOfView, share, 0.05f, 100.0f) : glm::perspectiveRH_ZO(kFieldOfView, share, 0.05f, 100.0f);
        const bgfx::ViewId id = Renderer::kViewMapPhoto;
        bgfx::setViewFrameBuffer(id, m_buffer);
        bgfx::setViewRect(id, 0, 0, static_cast<uint16_t>(m_width), static_cast<uint16_t>(m_height));
        bgfx::setViewTransform(id, glm::value_ptr(view), glm::value_ptr(projection));
        bgfx::setViewClear(id, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x020304ff, 1.0f, 0);
        bgfx::touch(id);
        m_planet.NewFrame();
        m_planet.SetAtOnce(true);
        m_planet.SetCamera(eye, 1.35f, static_cast<float>(m_height) / kFieldOfView);
        m_planet.SetOutput(false, BGFX_STATE_DEPTH_TEST_LESS);
        glm::mat4 model = glm::rotate(glm::mat4(1.0f), 0.9f, glm::vec3(1.0f, 0.0f, 0.25f));
        model = glm::rotate(model, m_place.look.seed + time * 0.006f, glm::vec3(0.0f, 1.0f, 0.0f));
        m_planet.Body(id, model, m_place.look, star, warm * 1.5f, time * 0.012f);
        m_planet.Rings(id, model, m_place.look, star, warm * 1.5f);
        m_planet.Star(id, id, eye + star * kStarAway, kStarSize * kStarAway, m_place.starColor, right, up, time);
        draw->AddImage(static_cast<ImTextureID>(ImGuiLayer::TextureId(m_texture)), {0.0f, 0.0f}, {width, height});
        // Its night side darker the nearer it is
        draw->AddRectFilledMultiColor({0.0f, height * 0.5f}, {width, height}, IM_COL32(2, 3, 4, 0), IM_COL32(2, 3, 4, 0), IM_COL32(2, 3, 4, 235), IM_COL32(2, 3, 4, 235));
    }
    // Stars, but for where the world and its air are
    const float covered = std::cos(edge + 0.02f);
    for (int i = 0; i < 7000; ++i)
    {
        // Half of them in a band across the sky
        const float spread = Hash(i, 1) + Hash(i, 5) + Hash(i, 6) - 1.5f;
        const float high = i % 2 == 0 ? 2.0f * Hash(i, 1) - 1.0f : std::clamp(spread * 0.3f - 0.1f, -1.0f, 1.0f);
        const float round = kTau * Hash(i, 2);
        const float flat = std::sqrt(std::max(1.0f - high * high, 0.0f));
        const glm::vec3 way{flat * std::cos(round), flat * std::sin(round), high};
        ImVec2 at;
        if (-way.z > covered || !seen(way, at) || at.x < 0.0f || at.y < 0.0f || at.x > width || at.y > height)
        {
            continue;
        }
        const float lit = Hash(i, 3);
        const float big = (0.7f + 1.1f * lit * lit * lit) * height / 1080.0f;
        const float near = glm::dot(way, star);
        const float washed = 1.0f - 0.85f * progress * glm::smoothstep(0.86f, 0.995f, near);
        draw->AddCircleFilled(at, std::max(big, 0.7f), Ink(glm::mix(glm::vec3(0.78f, 0.85f, 1.0f), glm::vec3(1.0f, 0.88f, 0.76f), Hash(i, 4)), (0.2f + 0.75f * lit * lit * lit * lit) * washed), 8);
    }
    // The glare of it, once it is up
    ImVec2 at;
    const float out = glm::smoothstep(-0.02f, 0.035f, over);
    if (out > 0.0f && seen(star, at))
    {
        Glow(draw, at, height * 0.9f, warm, 0.16f * out);
        Glow(draw, at, height * 0.3f, warm, 0.34f * out);
        Glow(draw, at, height * 0.085f, glm::vec3(1.0f), 0.9f * out);
    }
    // The words, down in the corner
    ImFont* font = ImGui::GetFont();
    const float s = height / 1080.0f;
    const float left = 84.0f * s;
    const auto write = [&](float x, float y, float size, ImU32 ink, const std::string& text)
    {
        draw->AddText(font, size, {x + 1.5f * s, y + 1.5f * s}, IM_COL32(0, 0, 0, 170), text.c_str());
        draw->AddText(font, size, {x, y}, ink, text.c_str());
    };
    float y = height - 150.0f * s - 30.0f * s * static_cast<float>(m_place.under.size());
    write(left, y, 50.0f * s, IM_COL32(240, 241, 243, 255), Upper(m_place.title));
    y += 64.0f * s;
    for (const std::string& line : m_place.under)
    {
        write(left, y, 21.0f * s, IM_COL32(176, 183, 192, 255), line);
        y += 30.0f * s;
    }
    const float size = 21.0f * s;
    write(width - left - font->CalcTextSizeA(size, FLT_MAX, 0.0f, doing.c_str()).x, y - 30.0f * s, size, IM_COL32(176, 183, 192, 255), doing);
    y = height - 66.0f * s;
    const float thick = std::max(2.0f * s, 1.0f);
    draw->AddRectFilled({left, y}, {width - left, y + thick}, IM_COL32(200, 208, 218, 46));
    draw->AddRectFilled({left, y}, {left + (width - 2.0f * left) * progress, y + thick}, IM_COL32(240, 241, 243, 230));
}

} // namespace pred
