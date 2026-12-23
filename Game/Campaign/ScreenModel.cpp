#include "Game/Campaign/ScreenModel.h"

#include "Game/World/ScreenCanvas.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace pred
{
namespace
{
constexpr int kFine = 2;
// How fine a thing is kept, as a share of what the picture shows of it
constexpr float kGrain = 1.0f / 170.0f;
} // namespace

void ScreenModel::Add(const MeshData& mesh, const glm::mat4& place, const glm::vec3& colour, bool lit, int paint)
{
    const uint32_t first = static_cast<uint32_t>(m_body->corners.size());
    const glm::mat3 turn = glm::inverseTranspose(glm::mat3(place));
    m_body->corners.reserve(m_body->corners.size() + mesh.vertices.size());
    for (const MeshVertex& vertex : mesh.vertices)
    {
        const glm::vec3 painted{static_cast<float>(vertex.color & 0xFFu) / 255.0f, static_cast<float>((vertex.color >> 8) & 0xFFu) / 255.0f,
                                static_cast<float>((vertex.color >> 16) & 0xFFu) / 255.0f};
        const glm::vec3 normal = turn * vertex.normal;
        const float length = glm::length(normal);
        m_body->corners.push_back({glm::vec3(place * glm::vec4(vertex.position, 1.0f)), length > 1e-6f ? normal / length : glm::vec3(0.0f, 1.0f, 0.0f), (paint > 0 ? glm::vec3(1.0f) : colour) * painted, static_cast<uint8_t>(paint), lit});
    }
    m_body->indices.reserve(m_body->indices.size() + mesh.indices.size());
    for (const uint32_t index : mesh.indices)
    {
        m_body->indices.push_back(first + index);
    }
}

void ScreenModel::Face(const glm::vec3& out)
{
    m_body->sided = true;
    m_body->facing = std::atan2(-out.x, out.z);
}

void ScreenModel::Still(float turn, float tip)
{
    m_body->still = true;
    m_body->facing = turn;
    m_body->tip = tip;
}

void ScreenModel::Finish()
{
    m_nothing = m_body->indices.empty();
    if (!m_nothing)
    {
        m_made = std::async(std::launch::async, [body = m_body] { Simplify(*body); });
    }
}

void ScreenModel::Make(std::function<void(ScreenModel&)> add)
{
    m_nothing = false; // Found out when it is made
    m_made = std::async(std::launch::async,
                        [body = m_body, add = std::move(add)]
                        {
                            ScreenModel into;
                            into.m_body = body;
                            add(into);
                            if (!body->indices.empty())
                            {
                                Simplify(*body);
                            }
                        });
}

bool ScreenModel::Ready() const
{
    if (m_made.valid())
    {
        if (m_made.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return false;
        }
        m_made.get();
        m_nothing = m_body->indices.empty();
    }
    return true;
}

void ScreenModel::Restart() const
{
    m_painting = {};
    m_stale = m_next.valid();
}

bool ScreenModel::Where(const glm::vec3& point, int wide, int high, float& x, float& y) const
{
    if (!Ready() || m_nothing)
    {
        return false;
    }
    const View view = ViewOf(*m_body, wide, high, 0.0f);
    const glm::vec3 p = view.Turned(point - view.centre);
    x = static_cast<float>(wide) * 0.5f + p.x * view.scale;
    y = static_cast<float>(high) * 0.5f - p.y * view.scale;
    return true;
}

glm::vec3 ScreenModel::View::Turned(const glm::vec3& p) const
{
    const glm::vec3 r{p.x * c + p.z * s, p.y, p.z * c - p.x * s};
    return glm::vec3(r.x, r.y * ct - r.z * st, r.y * st + r.z * ct); // Z towards the eye
}

ScreenModel::View ScreenModel::ViewOf(const Body& body, int wide, int high, float turn)
{
    const float turned = body.still ? body.facing : body.sided ? body.facing + std::sin(turn * 0.8f) * 1.15f : turn;
    View view;
    view.centre = body.centre;
    view.c = std::cos(turned);
    view.s = std::sin(turned);
    view.ct = std::cos(body.tip);
    view.st = std::sin(body.tip);
    view.scale = std::min(static_cast<float>(wide) * 0.5f / body.across, static_cast<float>(high) * 0.5f / body.tall) * 0.96f;
    return view;
}

void ScreenModel::Simplify(Body& body)
{
    // What it is framed on
    glm::vec3 low[2]{glm::vec3(FLT_MAX), glm::vec3(FLT_MAX)};
    glm::vec3 high[2]{glm::vec3(-FLT_MAX), glm::vec3(-FLT_MAX)};
    for (const uint32_t index : body.indices)
    {
        const Corner& corner = body.corners[index];
        for (const int which : {0, 1})
        {
            if (which == 0 || corner.lit)
            {
                low[which] = glm::min(low[which], corner.position);
                high[which] = glm::max(high[which], corner.position);
            }
        }
    }
    const bool lit = low[1].x <= high[1].x && !body.still;
    const float whole = glm::length(high[0] - low[0]) * 0.5f;
    body.centre = (low[0] + high[0]) * 0.5f;
    // All of it, however it is turned
    body.across = 0.0f;
    body.tall = 0.0f;
    const float ct = std::cos(body.tip);
    const float st = std::sin(body.tip);
    const float cf = std::cos(body.facing);
    const float sf = std::sin(body.facing);
    for (const uint32_t index : body.indices)
    {
        const glm::vec3 p = body.corners[index].position - body.centre;
        const float round = std::sqrt(p.x * p.x + p.z * p.z);
        body.across = std::max(body.across, body.still ? std::abs(p.x * cf + p.z * sf) : round);
        body.tall = std::max(body.tall, body.still ? std::abs(p.y * ct - (p.z * cf - p.x * sf) * st) : std::abs(p.y) * ct + round * st);
    }
    body.across = std::max(body.across, 1.0e-4f);
    body.tall = std::max(body.tall, 1.0e-4f);
    float reach = std::max(body.across, body.tall);
    if (lit)
    {
        // Never so close that what it is on cannot be told
        const float part = glm::length(high[1] - low[1]) * 0.5f;
        reach = std::clamp(part * 1.35f, whole * 0.27f, whole);
        body.across = std::min(body.across, reach);
        body.tall = std::min(body.tall, reach);
        const glm::vec2 off{(low[1].x + high[1].x - low[0].x - high[0].x) * 0.5f, (low[1].z + high[1].z - low[0].z - high[0].z) * 0.5f};
        if (!body.sided) // Unless it has been said which way
        {
            body.sided = glm::length(off) > part * 0.6f;
            body.facing = std::atan2(-off.x, off.y);
        }
        // It turns about its own upright where all of the thing shows
        const float near = std::clamp(1.0f - reach / whole, 0.0f, 1.0f);
        const glm::vec3 wanted = (low[1] + high[1]) * 0.5f;
        body.centre = {glm::mix(body.centre.x, wanted.x, near * 0.5f), glm::mix(body.centre.y, wanted.y, std::min(near * 1.6f, 1.0f)), glm::mix(body.centre.z, wanted.z, near * 0.5f)};
    }

    // Simplified
    const float grain = std::max(reach * 2.0f * kGrain, 1e-6f);
    std::unordered_map<uint64_t, uint32_t> kept;
    std::vector<Corner> corners;
    std::vector<uint32_t> count;
    std::vector<uint32_t> moved(body.corners.size());
    for (size_t i = 0; i < body.corners.size(); ++i)
    {
        const Corner& corner = body.corners[i];
        const glm::ivec3 cell = glm::ivec3(glm::floor((corner.position - low[0]) / grain)) & glm::ivec3(0x3FFF);
        const uint64_t side = (corner.normal.x > 0.33f ? 2u : corner.normal.x < -0.33f ? 0u : 1u) + 3u * (corner.normal.y > 0.33f ? 2u : corner.normal.y < -0.33f ? 0u : 1u) +
                              9u * (corner.normal.z > 0.33f ? 2u : corner.normal.z < -0.33f ? 0u : 1u);
        const uint64_t shade = static_cast<uint64_t>(std::clamp((corner.colour.r + corner.colour.g * 2.0f + corner.colour.b) * 4.0f, 0.0f, 15.0f));
        const uint64_t key = static_cast<uint64_t>(cell.x) | static_cast<uint64_t>(cell.y) << 14 | static_cast<uint64_t>(cell.z) << 28 | side << 42 | shade << 48 |
                             static_cast<uint64_t>(corner.lit) << 53 | static_cast<uint64_t>(corner.paint) << 54;
        const auto [found, added] = kept.try_emplace(key, static_cast<uint32_t>(corners.size()));
        if (added)
        {
            corners.push_back(corner);
            count.push_back(1);
        }
        else
        {
            Corner& sum = corners[found->second];
            sum.position += corner.position;
            sum.normal += corner.normal;
            sum.colour += corner.colour;
            ++count[found->second];
        }
        moved[i] = found->second;
    }
    for (size_t i = 0; i < corners.size(); ++i)
    {
        const float share = 1.0f / static_cast<float>(count[i]);
        corners[i].position *= share;
        corners[i].colour *= share;
        const float length = glm::length(corners[i].normal);
        corners[i].normal = length > 1e-5f ? corners[i].normal / length : glm::vec3(0.0f, 1.0f, 0.0f);
    }
    std::vector<uint32_t> indices;
    for (size_t i = 0; i + 2 < body.indices.size(); i += 3)
    {
        const uint32_t a = moved[body.indices[i]];
        const uint32_t b = moved[body.indices[i + 1]];
        const uint32_t c = moved[body.indices[i + 2]];
        if (a != b && b != c && c != a)
        {
            indices.insert(indices.end(), {a, b, c});
        }
    }
    body.corners = std::move(corners);
    body.indices = std::move(indices);
}

ScreenModel::Painting ScreenModel::Paint(const Body& body, const std::array<glm::vec3, 3>& paints, int dotsWide, int dotsHigh, float turn)
{
    Painting painting{dotsWide, dotsHigh, std::vector<glm::vec4>(static_cast<size_t>(dotsWide) * static_cast<size_t>(dotsHigh), glm::vec4(0.0f))};
    const int wide = dotsWide * kFine;
    const int high = dotsHigh * kFine;
    const View view = ViewOf(body, wide, high, turn);
    const float scale = view.scale;
    const glm::vec3 key = glm::normalize(glm::vec3(-0.45f, 0.7f, 0.75f));
    const glm::vec3 rim = glm::normalize(glm::vec3(0.8f, 0.25f, -0.35f));
    const glm::vec3 shine = glm::normalize(key + glm::vec3(0.0f, 0.0f, 1.0f));
    struct Dot
    {
        glm::vec3 at; // on the fine picture, and its depth
        glm::vec3 colour;
    };
    static thread_local std::vector<Dot> dots;
    dots.resize(body.corners.size());
    for (size_t i = 0; i < body.corners.size(); ++i)
    {
        const Corner& corner = body.corners[i];
        const glm::vec3 p = view.Turned(corner.position - body.centre);
        const glm::vec3 n = view.Turned(corner.normal);
        const float light = 0.2f + 0.8f * std::max(glm::dot(n, key), 0.0f) + 0.35f * std::max(glm::dot(n, rim), 0.0f);
        const float gleam = std::pow(std::max(glm::dot(n, shine), 0.0f), 24.0f) * 0.22f;
        dots[i].at = {static_cast<float>(wide) * 0.5f + p.x * scale, static_cast<float>(high) * 0.5f - p.y * scale, p.z};
        const glm::vec3 colour = corner.paint > 0 ? corner.colour * paints[corner.paint - 1u] : corner.colour;
        dots[i].colour = colour * light + glm::vec3(gleam) + (corner.lit ? colour * 0.18f : glm::vec3(0.0f));
    }
    static thread_local std::vector<float> depth;
    static thread_local std::vector<glm::vec3> colour;
    depth.assign(static_cast<size_t>(wide) * static_cast<size_t>(high), -FLT_MAX);
    colour.resize(depth.size());
    for (size_t i = 0; i + 2 < body.indices.size(); i += 3)
    {
        const Dot& a = dots[body.indices[i]];
        const Dot& b = dots[body.indices[i + 1]];
        const Dot& d = dots[body.indices[i + 2]];
        const int left = std::max(static_cast<int>(std::floor(std::min({a.at.x, b.at.x, d.at.x}))), 0);
        const int right = std::min(static_cast<int>(std::ceil(std::max({a.at.x, b.at.x, d.at.x}))), wide - 1);
        const int top = std::max(static_cast<int>(std::floor(std::min({a.at.y, b.at.y, d.at.y}))), 0);
        const int bottom = std::min(static_cast<int>(std::ceil(std::max({a.at.y, b.at.y, d.at.y}))), high - 1);
        const float area = (b.at.x - a.at.x) * (d.at.y - a.at.y) - (b.at.y - a.at.y) * (d.at.x - a.at.x);
        if (left > right || top > bottom || std::abs(area) < 1e-6f)
        {
            continue;
        }
        const float over = 1.0f / area;
        for (int y = top; y <= bottom; ++y)
        {
            const float py = static_cast<float>(y) + 0.5f;
            for (int x = left; x <= right; ++x)
            {
                const float px = static_cast<float>(x) + 0.5f;
                const float v = ((px - a.at.x) * (d.at.y - a.at.y) - (py - a.at.y) * (d.at.x - a.at.x)) * over;
                const float w = ((b.at.x - a.at.x) * (py - a.at.y) - (b.at.y - a.at.y) * (px - a.at.x)) * over;
                const float u = 1.0f - v - w;
                if (u < -0.001f || v < -0.001f || w < -0.001f)
                {
                    continue;
                }
                const float z = a.at.z * u + b.at.z * v + d.at.z * w;
                const size_t at = static_cast<size_t>(y) * static_cast<size_t>(wide) + static_cast<size_t>(x);
                if (z > depth[at])
                {
                    depth[at] = z;
                    colour[at] = a.colour * u + b.colour * v + d.colour * w;
                }
            }
        }
    }
    // Brought down to the picture's own dots
    for (int y = 0; y < dotsHigh; ++y)
    {
        for (int x = 0; x < dotsWide; ++x)
        {
            glm::vec3 sum{0.0f};
            int covered = 0;
            for (int fy = 0; fy < kFine; ++fy)
            {
                for (int fx = 0; fx < kFine; ++fx)
                {
                    const size_t at = static_cast<size_t>(y * kFine + fy) * static_cast<size_t>(wide) + static_cast<size_t>(x * kFine + fx);
                    if (depth[at] > -FLT_MAX)
                    {
                        sum += glm::clamp(colour[at], 0.0f, 1.0f);
                        ++covered;
                    }
                }
            }
            if (covered > 0)
            {
                painting.dots[static_cast<size_t>(y) * static_cast<size_t>(dotsWide) + static_cast<size_t>(x)] =
                    glm::vec4(glm::sqrt(sum / static_cast<float>(covered)) * 255.0f, static_cast<float>(covered) / static_cast<float>(kFine * kFine)); // As a screen shows it
            }
        }
    }
    return painting;
}

void ScreenModel::Elsewhere()
{
    m_elsewhere = true;
    m_nothing = false;
}

void ScreenModel::SetShot(int size, std::vector<uint8_t> pixels)
{
    if (size > 1 && pixels.size() >= static_cast<size_t>(size) * static_cast<size_t>(size) * 4)
    {
        m_shotSize = size;
        m_shot = std::move(pixels);
    }
}

bool ScreenModel::Draw(ScreenCanvas& canvas, int x0, int y0, int x1, int y1, float turn, float shown) const
{
    const int wide = x1 - x0;
    const int high = y1 - y0;
    if (wide <= 0 || high <= 0 || Empty())
    {
        return true;
    }
    if (m_elsewhere)
    {
        if (m_shot.empty())
        {
            return false;
        }
        const int side = std::min(wide, high);
        const int left = x0 + (wide - side) / 2;
        const int top = y0 + (high - side) / 2;
        const float each = static_cast<float>(m_shotSize) / static_cast<float>(side);
        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                if (left + x < 0 || top + y < 0 || left + x >= canvas.width || top + y >= canvas.height)
                {
                    continue;
                }
                const float sx = std::clamp((static_cast<float>(x) + 0.5f) * each - 0.5f, 0.0f, static_cast<float>(m_shotSize) - 1.001f);
                const float sy = std::clamp((static_cast<float>(y) + 0.5f) * each - 0.5f, 0.0f, static_cast<float>(m_shotSize) - 1.001f);
                const size_t ix = static_cast<size_t>(sx);
                const size_t iy = static_cast<size_t>(sy);
                const float fx = sx - static_cast<float>(ix);
                const float fy = sy - static_cast<float>(iy);
                const size_t row = static_cast<size_t>(m_shotSize) * 4;
                const uint8_t* p = &m_shot[iy * row + ix * 4];
                uint8_t* pixel = &canvas.image.pixels[static_cast<size_t>(((top + y) * canvas.width + left + x) * 4)];
                for (size_t k = 0; k < 3; ++k)
                {
                    const size_t from = 2 - k;
                    const float up = glm::mix(static_cast<float>(p[from]), static_cast<float>(p[from + 4]), fx);
                    const float down = glm::mix(static_cast<float>(p[from + row]), static_cast<float>(p[from + row + 4]), fx);
                    pixel[k] = static_cast<uint8_t>(glm::mix(static_cast<float>(pixel[k]), glm::mix(up, down, fy), shown));
                }
            }
        }
        return true;
    }
    if (!Ready())
    {
        return false;
    }
    if (m_nothing)
    {
        return true;
    }
    if (m_next.valid() && m_next.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        Painting painted = m_next.get();
        if (!m_stale)
        {
            m_painting = std::move(painted);
        }
        m_stale = false;
    }
    if (!m_next.valid())
    {
        m_next = std::async(std::launch::async, [body = std::shared_ptr<const Body>(m_body), paints = m_paints, wide, high, turn] { return Paint(*body, paints, wide, high, turn); });
    }
    if (m_painting.wide != wide || m_painting.high != high)
    {
        return false;
    }
    // Over what is there
    for (int y = std::max(0, -y0); y < high && y0 + y < canvas.height; ++y)
    {
        for (int x = std::max(0, -x0); x < wide && x0 + x < canvas.width; ++x)
        {
            glm::vec4 dot = m_painting.dots[static_cast<size_t>(y) * static_cast<size_t>(wide) + static_cast<size_t>(x)];
            dot.w *= shown;
            if (dot.w <= 0.0f)
            {
                continue;
            }
            uint8_t* pixel = &canvas.image.pixels[static_cast<size_t>(((y0 + y) * canvas.width + x0 + x) * 4)];
            for (int k = 0; k < 3; ++k)
            {
                pixel[k] = static_cast<uint8_t>(static_cast<float>(pixel[k]) * (1.0f - dot.w) + dot[k] * dot.w);
            }
        }
    }
    return true;
}

} // namespace pred
