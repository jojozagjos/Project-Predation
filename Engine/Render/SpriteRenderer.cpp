#include "Engine/Render/SpriteRenderer.h"

#include "Engine/Core/Workers.h"

#include "Engine/Render/Renderer.h"

#include "Engine/Render/ShaderLibrary.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pred
{
namespace
{
struct Corner
{
    float x, y, z;
    float u, v, look, frame;
    float seed, glow, clear, spare;
    float r, g, b, a;
};

} // namespace

bool SpriteRenderer::Init(ShaderLibrary& shaders)
{
    m_program = shaders.LoadProgram("vs_sprite", "fs_sprite");
    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord1, 4, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Float)
        .end();
    static constexpr const char* kSamplers[] = {"s_flame", "s_fireball", "s_puff", "s_spray"};
    for (size_t i = 0; i < m_samplers.size(); ++i)
    {
        m_samplers[i] = bgfx::createUniform(kSamplers[i], bgfx::UniformType::Sampler);
    }
    return bgfx::isValid(m_program);
}

void SpriteRenderer::Shutdown()
{
    for (bgfx::UniformHandle& sampler : m_samplers)
    {
        if (bgfx::isValid(sampler))
        {
            bgfx::destroy(sampler);
            sampler = BGFX_INVALID_HANDLE;
        }
    }
    if (bgfx::isValid(m_program))
    {
        bgfx::destroy(m_program);
        m_program = BGFX_INVALID_HANDLE;
    }
}

void SpriteRenderer::Draw(bgfx::ViewId view, uint64_t depthTest, const glm::vec3& eye, std::vector<Sprite>& sprites)
{
    if (!bgfx::isValid(m_program) || sprites.empty())
    {
        return;
    }
    const glm::vec3 from = view == Renderer::kViewTranslucent ? eye : glm::vec3(0.0f);
    // Farthest first
    m_order.resize(sprites.size());
    for (uint32_t i = 0; i < static_cast<uint32_t>(sprites.size()); ++i)
    {
        m_order[i] = {glm::dot(sprites[i].at - eye, sprites[i].at - eye), i};
    }
    std::sort(m_order.begin(), m_order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    const uint32_t wanted = static_cast<uint32_t>(std::min<size_t>(sprites.size(), 16000));
    uint32_t count = wanted;
    while (count > 0 && (bgfx::getAvailTransientVertexBuffer(count * 4, m_layout) < count * 4 || bgfx::getAvailTransientIndexBuffer(count * 6) < count * 6))
    {
        count /= 2;
    }
    if (count == 0)
    {
        return;
    }
    bgfx::TransientVertexBuffer vertices;
    bgfx::TransientIndexBuffer indices;
    bgfx::allocTransientVertexBuffer(&vertices, count * 4, m_layout);
    bgfx::allocTransientIndexBuffer(&indices, count * 6);
    auto* corner = reinterpret_cast<Corner*>(vertices.data);
    auto* index = reinterpret_cast<uint16_t*>(indices.data);
    // When fewer fit than were asked for, the nearest are the ones kept
    const size_t first = sprites.size() - count;
    const auto one = [&](uint32_t i)
    {
        const Sprite& sprite = sprites[m_order[first + i].second];
        const glm::vec3 toEye = eye - sprite.at;
        // Never finer than the picture can show, fainter instead
        const bool fine = sprite.look >= Sprite::Look::Drop;
        const float least = fine ? glm::length(toEye) * 0.0014f : 0.0f;
        const float size = std::max(sprite.size, least);
        const float alpha = sprite.alpha * (fine ? sprite.size / size : 1.0f);
        glm::vec3 across;
        glm::vec3 up;
        if (glm::dot(sprite.across, sprite.across) > 0.0f)
        {
            up = sprite.along * (std::max(sprite.length, least) * 0.5f);
            across = sprite.across * (size * 0.5f);
        }
        else if (sprite.length > 0.0f)
        {
            // A streak: along its way, as wide as it is across
            up = sprite.along * (sprite.length * 0.5f);
            const glm::vec3 side = glm::cross(sprite.along, toEye);
            const float sideLength = glm::length(side);
            across = (sideLength > 1.0e-5f ? side / sideLength : glm::vec3(1.0f, 0.0f, 0.0f)) * (size * 0.5f);
        }
        else
        {
            const glm::vec3 forward = glm::length(toEye) > 1.0e-5f ? glm::normalize(-toEye) : glm::vec3(0.0f, 0.0f, -1.0f);
            const glm::vec3 right = std::abs(forward.y) < 0.99f ? glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)))
                                                                : glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 over = glm::cross(right, forward);
            const float c = std::cos(sprite.turn) * size * 0.5f;
            const float s = std::sin(sprite.turn) * size * 0.5f;
            across = right * c + over * s;
            up = over * c - right * s;
        }
        const glm::vec3 at = sprite.at - from;
        const glm::vec3 points[4] = {at - across - up, at + across - up, at + across + up, at - across + up};
        const float uv[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
        for (int c = 0; c < 4; ++c)
        {
            corner[i * 4 + c] = {points[c].x, points[c].y, points[c].z, uv[c][0], uv[c][1], static_cast<float>(sprite.look), sprite.frame,
                                 sprite.seed, sprite.glow, sprite.clear, 0.0f, sprite.colour.r, sprite.colour.g, sprite.colour.b, alpha};
        }
        const auto base = static_cast<uint16_t>(i * 4);
        const uint16_t quad[6] = {base, static_cast<uint16_t>(base + 1), static_cast<uint16_t>(base + 2),
                                  base, static_cast<uint16_t>(base + 2), static_cast<uint16_t>(base + 3)};
        std::copy(quad, quad + 6, index + i * 6);
    };
    constexpr uint32_t kEach = 1024;
    Workers::Get().Run(static_cast<int>((count + kEach - 1) / kEach),
                       [&](int job)
                       {
                           const uint32_t begin = static_cast<uint32_t>(job) * kEach;
                           for (uint32_t i = begin; i < std::min(begin + kEach, count); ++i)
                           {
                               one(i);
                           }
                       });
    bgfx::setVertexBuffer(0, &vertices);
    bgfx::setIndexBuffer(&indices);
    bgfx::setState(BGFX_STATE_WRITE_RGB | depthTest | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA) | BGFX_STATE_MSAA);
    for (size_t i = 0; i < m_samplers.size(); ++i)
    {
        if (bgfx::isValid(m_sheets[i]))
        {
            bgfx::setTexture(static_cast<uint8_t>(i), m_samplers[i], m_sheets[i], BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
        }
    }
    bgfx::submit(view, m_program);
}

} // namespace pred
