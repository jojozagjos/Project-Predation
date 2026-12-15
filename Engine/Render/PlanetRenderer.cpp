#include "Engine/Render/PlanetRenderer.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"

#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pred
{

namespace
{

constexpr int kRings = 48;    // the sphere's rings from pole to pole
constexpr int kSegments = 96; // and its segments round
constexpr int kRingSegments = 160;
constexpr float kTau = 6.28318530718f;
// A body's face baked: longitude across, from the pole down; a strip of rows a frame; a body this many pixels across or
// more drawn from it; at most so many kept (the least lately wanted let go).
constexpr int kBakeWidth = 2048;
constexpr int kBakeHeight = 1024;
constexpr int kBakeStrip = 128;
constexpr float kBakedFrom = 48.0f;
constexpr size_t kBakedKept = 6;

} // namespace

bool PlanetRenderer::Init(ShaderLibrary& shaders)
{
    m_program = shaders.LoadProgram("vs_planet", "fs_planet");
    m_behindProgram = shaders.LoadProgram("vs_planet_behind", "fs_planet_behind");
    m_lineProgram = shaders.LoadProgram("vs_debug", "fs_debug");
    m_bakeProgram = shaders.LoadProgram("vs_planet_bake", "fs_planet_bake");
    m_sSurface = bgfx::createUniform("s_planetSurface", bgfx::UniformType::Sampler);
    m_sDetail = bgfx::createUniform("s_planetDetail", bgfx::UniformType::Sampler);
    if (!bgfx::isValid(m_program))
    {
        PRED_LOG_WARN(Render, "PlanetRenderer: no planet program; the system map will be empty");
        return false;
    }
    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    m_lineLayout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    // A unit sphere: rings of latitude, segments of longitude, a vertex where each meets.
    std::vector<Vertex> vertices;
    for (int ring = 0; ring <= kRings; ++ring)
    {
        const float v = static_cast<float>(ring) / static_cast<float>(kRings);
        const float polar = v * kTau * 0.5f;
        for (int segment = 0; segment <= kSegments; ++segment)
        {
            const float u = static_cast<float>(segment) / static_cast<float>(kSegments);
            const float around = u * kTau;
            const glm::vec3 p{std::sin(polar) * std::cos(around), std::cos(polar), std::sin(polar) * std::sin(around)};
            vertices.push_back({p.x, p.y, p.z, p.x, p.y, p.z, u, v});
        }
    }
    std::vector<uint16_t> indices;
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int segment = 0; segment < kSegments; ++segment)
        {
            const auto a = static_cast<uint16_t>(ring * (kSegments + 1) + segment);
            const auto b = static_cast<uint16_t>(a + kSegments + 1);
            indices.insert(indices.end(), {a, static_cast<uint16_t>(a + 1), b, b, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(b + 1)});
        }
    }
    m_sphereVertices = bgfx::createVertexBuffer(bgfx::copy(vertices.data(), static_cast<uint32_t>(vertices.size() * sizeof(Vertex))), m_layout);
    m_sphereIndices = bgfx::createIndexBuffer(bgfx::copy(indices.data(), static_cast<uint32_t>(indices.size() * sizeof(uint16_t))));

    m_uA = bgfx::createUniform("u_planetA", bgfx::UniformType::Vec4);
    m_uB = bgfx::createUniform("u_planetB", bgfx::UniformType::Vec4);
    m_uC = bgfx::createUniform("u_planetC", bgfx::UniformType::Vec4);
    m_uD = bgfx::createUniform("u_planetD", bgfx::UniformType::Vec4);
    m_uE = bgfx::createUniform("u_planetE", bgfx::UniformType::Vec4);
    m_uLight = bgfx::createUniform("u_planetLight", bgfx::UniformType::Vec4);
    m_uLightColor = bgfx::createUniform("u_planetLightColor", bgfx::UniformType::Vec4);
    m_uMode = bgfx::createUniform("u_planetMode", bgfx::UniformType::Vec4);
    m_uRingPole = bgfx::createUniform("u_planetRingPole", bgfx::UniformType::Vec4);
    m_uRingSize = bgfx::createUniform("u_planetRingSize", bgfx::UniformType::Vec4);
    m_uEye = bgfx::createUniform("u_planetEye", bgfx::UniformType::Vec4);
    m_uTrace = bgfx::createUniform("u_planetTrace", bgfx::UniformType::Vec4);
    m_uBehind = bgfx::createUniform("u_planetBehind", bgfx::UniformType::Vec4);
    m_uBehindFog = bgfx::createUniform("u_planetBehindFog", bgfx::UniformType::Vec4);
    m_uFar = bgfx::createUniform("u_planetFar", bgfx::UniformType::Vec4, 7);
    m_uFarTurn = bgfx::createUniform("u_planetFarTurn", bgfx::UniformType::Mat4);
    m_uSite = bgfx::createUniform("u_planetSite", bgfx::UniformType::Vec4);
    m_uSiteColor = bgfx::createUniform("u_planetSiteColor", bgfx::UniformType::Vec4);
    return true;
}

void PlanetRenderer::Shutdown()
{
    for (Baked& baked : m_baked)
    {
        Forget(baked);
    }
    m_baked.clear();
    for (bgfx::UniformHandle* handle : {&m_uA, &m_uB, &m_uC, &m_uD, &m_uE, &m_uLight, &m_uLightColor, &m_uMode, &m_uEye, &m_uRingPole, &m_uRingSize, &m_uTrace, &m_uBehind, &m_uBehindFog, &m_uFar, &m_uFarTurn, &m_uSite, &m_uSiteColor, &m_sSurface, &m_sDetail})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_sphereVertices))
    {
        bgfx::destroy(m_sphereVertices);
    }
    if (bgfx::isValid(m_sphereIndices))
    {
        bgfx::destroy(m_sphereIndices);
    }
    m_sphereVertices = BGFX_INVALID_HANDLE;
    m_sphereIndices = BGFX_INVALID_HANDLE;
    // The programs belong to the shader library.
    m_program = BGFX_INVALID_HANDLE;
    m_behindProgram = BGFX_INVALID_HANDLE;
    m_lineProgram = BGFX_INVALID_HANDLE;
    m_bakeProgram = BGFX_INVALID_HANDLE;
}

void PlanetRenderer::SetCamera(const glm::vec3& eye, float exposure, float pixelsPerRadian)
{
    m_eye = eye;
    m_exposure = exposure;
    m_pixelsPerRadian = pixelsPerRadian;
}

void PlanetRenderer::NewFrame()
{
    ++m_frame;
    m_bakedThisFrame = false;
}

void PlanetRenderer::Forget(Baked& baked)
{
    // The target owns its two maps.
    if (bgfx::isValid(baked.target))
    {
        bgfx::destroy(baked.target);
    }
    baked.target = BGFX_INVALID_HANDLE;
    baked.surface = BGFX_INVALID_HANDLE;
    baked.detail = BGFX_INVALID_HANDLE;
}

PlanetRenderer::Baked* PlanetRenderer::BakedFor(const PlanetLook& look)
{
    if (!bgfx::isValid(m_bakeProgram))
    {
        return nullptr;
    }
    // Which look it is: the numbers that make its face (not its rings, nor its air's colour, which are drawn over it every
    // frame -- but how much air, which decides its craters).
    const float numbers[] = {look.groundA.x, look.groundA.y, look.groundA.z, look.groundB.x, look.groundB.y, look.groundB.z, look.ocean.x,
                             look.ocean.y, look.ocean.z, look.oceanAmount, look.ice, look.clouds, look.cloudColor.x, look.cloudColor.y,
                             look.cloudColor.z, look.air, look.gas ? 1.0f : -look.storms, look.seed};
    uint64_t key = 1469598103934665603ull;
    for (const float number : numbers)
    {
        uint32_t bits = 0;
        std::memcpy(&bits, &number, sizeof(bits));
        key = (key ^ bits) * 1099511628211ull;
    }
    auto found = std::find_if(m_baked.begin(), m_baked.end(), [&](const Baked& baked) { return baked.key == key; });
    if (found == m_baked.end())
    {
        // Somebody new: room made for it, and its two maps made, mipmapped so it is as smooth far off as near.
        if (m_baked.size() >= kBakedKept)
        {
            auto oldest = std::min_element(m_baked.begin(), m_baked.end(), [](const Baked& a, const Baked& b) { return a.wanted < b.wanted; });
            Forget(*oldest);
            m_baked.erase(oldest);
        }
        Baked baked;
        baked.key = key;
        const uint64_t flags = BGFX_TEXTURE_RT | BGFX_SAMPLER_V_CLAMP;
        baked.surface = bgfx::createTexture2D(kBakeWidth, kBakeHeight, true, 1, bgfx::TextureFormat::RGBA8, flags);
        baked.detail = bgfx::createTexture2D(kBakeWidth, kBakeHeight, true, 1, bgfx::TextureFormat::RGBA16F, flags);
        if (!bgfx::isValid(baked.surface) || !bgfx::isValid(baked.detail))
        {
            return nullptr;
        }
        bgfx::Attachment attachments[2];
        attachments[0].init(baked.surface);
        attachments[1].init(baked.detail);
        baked.target = bgfx::createFrameBuffer(2, attachments, true);
        m_baked.push_back(baked);
        found = m_baked.end() - 1;
    }
    found->wanted = m_frame;
    if (found->rows < kBakeHeight && !m_bakedThisFrame)
    {
        BakeStrip(*found, look);
        m_bakedThisFrame = true;
    }
    return &*found;
}

void PlanetRenderer::BakeStrip(Baked& baked, const PlanetLook& look)
{
    if (bgfx::getAvailTransientVertexBuffer(6, m_layout) < 6)
    {
        return;
    }
    const bgfx::ViewId view = Renderer::kViewPlanetBake;
    bgfx::setViewFrameBuffer(view, baked.target);
    bgfx::setViewRect(view, 0, 0, kBakeWidth, kBakeHeight);
    bgfx::setViewClear(view, BGFX_CLEAR_NONE, 0, 1.0f, 0);
    // Over the whole of the maps, the first row at the top of the picture -- however the texture's rows run.
    const bool bottomUp = bgfx::getCaps()->originBottomLeft;
    bgfx::TransientVertexBuffer quad;
    bgfx::allocTransientVertexBuffer(&quad, 6, m_layout);
    const glm::vec2 corners[4] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
    const int order[6] = {0, 1, 2, 0, 2, 3};
    auto* out = reinterpret_cast<Vertex*>(quad.data);
    for (int i = 0; i < 6; ++i)
    {
        const glm::vec2 c = corners[order[i]];
        const float v = bottomUp ? 0.5f + c.y * 0.5f : 0.5f - c.y * 0.5f;
        out[i] = {c.x, c.y, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f + c.x * 0.5f, v};
    }
    SetLook(look, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(1.0f), 0.0f, 0.0f);
    const int first = baked.rows;
    const int y = bottomUp ? kBakeHeight - first - kBakeStrip : first;
    bgfx::setScissor(0, static_cast<uint16_t>(std::max(y, 0)), kBakeWidth, kBakeStrip);
    bgfx::setVertexBuffer(0, &quad);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::submit(view, m_bakeProgram);
    baked.rows += kBakeStrip;
    baked.doneFrame = m_frame;
}

void PlanetRenderer::SetOutput(bool linear, uint64_t depthTest)
{
    m_linear = linear;
    m_depthTest = depthTest;
}

void PlanetRenderer::SetLook(const PlanetLook& look, const glm::vec3& towardsLight, const glm::vec3& lightColor, float mode, float drift)
{
    const glm::vec4 a{look.groundA, look.oceanAmount};
    const glm::vec4 b{look.groundB, look.ice};
    const glm::vec4 c{look.ocean, look.clouds};
    const glm::vec4 d{look.cloudColor, look.gas ? 1.0f : -std::clamp(look.storms, 0.0f, 1.0f)};
    const glm::vec4 e{mode > 2.5f ? look.ringColor : look.airColor, look.air};
    const glm::vec4 light{glm::length(towardsLight) > 0.0f ? glm::normalize(towardsLight) : glm::vec3(0.0f, 1.0f, 0.0f), 1.6f};
    const glm::vec4 colour{lightColor, m_linear ? 1.0f : 0.0f};
    const glm::vec4 modeVec{mode, look.seed, drift, 0.0f};
    const glm::vec4 eye{m_eye, m_exposure};
    bgfx::setUniform(m_uA, glm::value_ptr(a));
    bgfx::setUniform(m_uB, glm::value_ptr(b));
    bgfx::setUniform(m_uC, glm::value_ptr(c));
    bgfx::setUniform(m_uD, glm::value_ptr(d));
    bgfx::setUniform(m_uE, glm::value_ptr(e));
    bgfx::setUniform(m_uLight, glm::value_ptr(light));
    bgfx::setUniform(m_uLightColor, glm::value_ptr(colour));
    bgfx::setUniform(m_uMode, glm::value_ptr(modeVec));
    bgfx::setUniform(m_uEye, glm::value_ptr(eye));
    // No rings' shadow unless a body says otherwise (Body).
    const glm::vec4 none{0.0f};
    bgfx::setUniform(m_uRingPole, glm::value_ptr(none));
    bgfx::setUniform(m_uRingSize, glm::value_ptr(none));
    bgfx::setUniform(m_uTrace, glm::value_ptr(none));
    bgfx::setUniform(m_uSite, glm::value_ptr(m_site));
    bgfx::setUniform(m_uBehind, glm::value_ptr(m_behind));
    bgfx::setUniform(m_uBehindFog, glm::value_ptr(m_behindFog));
    bgfx::setUniform(m_uFar, m_far, 7);
    bgfx::setUniform(m_uFarTurn, glm::value_ptr(m_farTurn));
    bgfx::setUniform(m_uSiteColor, glm::value_ptr(m_siteColor));
}

void PlanetRenderer::SetSite(const glm::vec3& middle, const glm::vec3& colour, float all, float gone)
{
    m_site = glm::vec4(glm::normalize(middle), std::cos(std::clamp(all, 1.0e-5f, 3.0f)));
    m_siteColor = glm::vec4(colour, std::cos(std::clamp(std::max(gone, all * 1.01f), 1.0e-5f, 3.1f)));
}

void PlanetRenderer::SetBehind(bool behind, float depth, const glm::vec4& fog, float everywhere, float space)
{
    m_behind = glm::vec4(behind ? 1.0f : 0.0f, depth, behind ? everywhere : 0.0f, behind ? space : 0.0f);
    m_behindFog = behind ? fog : glm::vec4(0.0f);
    if (!behind)
    {
        std::fill(std::begin(m_far), std::end(m_far), glm::vec4(0.0f));
    }
}

void PlanetRenderer::SetFarLand(const glm::vec4& eye, const glm::vec4& fog, const glm::vec4& haze, const glm::vec3& fogColor, const glm::mat3& turn)
{
    m_far[0] = eye;
    m_far[1] = fog;
    m_far[2] = haze;
    m_far[3] = glm::vec4(fogColor, m_far[3].w);
    m_farTurn = glm::mat4(turn);
}

void PlanetRenderer::SetFarDeck(const glm::vec4& deck, const glm::vec4& lie, const glm::vec3& lit, float all, float gone)
{
    m_far[3].w = std::cos(all);
    m_far[4] = deck;
    m_far[5] = lie;
    m_far[6] = glm::vec4(lit, std::cos(gone));
}

void PlanetRenderer::ClearSite()
{
    m_site = glm::vec4(0.0f);
    m_siteColor = glm::vec4(0.0f);
}

void PlanetRenderer::Body(bgfx::ViewId view, const glm::mat4& model, const PlanetLook& look, const glm::vec3& towardsLight,
                          const glm::vec3& lightColor, float drift)
{
    if (!IsValid())
    {
        return;
    }
    // How many pixels across it is: big enough, and it is drawn from its baked face once that is all there (and was finished
    // on an earlier frame than this, since this frame's strip is drawn after it).
    const float radius = glm::length(glm::vec3(model[0]));
    const float distance = glm::length(glm::vec3(model[3]) - m_eye);
    const float across = 2.0f * std::asin(std::clamp(radius / std::max(distance, 1.0e-6f), 0.0f, 1.0f)) * m_pixelsPerRadian;
    const Baked* baked = across >= kBakedFrom ? BakedFor(look) : nullptr;
    const bool fromMaps = baked != nullptr && baked->rows >= kBakeHeight && baked->doneFrame < m_frame;
    SetLook(look, towardsLight, lightColor, fromMaps ? 4.0f : 0.0f, drift);
    // Its rings' shadow across it: they lie round its middle, square to its pole -- the model's up.
    if (look.rings.y > look.rings.x && look.rings.x > 0.0f)
    {
        const glm::vec4 pole{glm::normalize(glm::vec3(model[1])), 0.0f};
        const glm::vec4 size{look.rings.x, look.rings.y, look.seed, 0.0f};
        bgfx::setUniform(m_uRingPole, glm::value_ptr(pole));
        bgfx::setUniform(m_uRingSize, glm::value_ptr(size));
    }
    // Worked out exactly, pixel by pixel, rather than by its facets (fs_planet): the true sphere, wherever it is drawn.
    {
        const glm::vec4 trace{glm::vec3(model[3]), radius};
        bgfx::setUniform(m_uTrace, glm::value_ptr(trace));
    }
    if (fromMaps)
    {
        bgfx::setTexture(0, m_sSurface, baked->surface, BGFX_SAMPLER_V_CLAMP);
        bgfx::setTexture(1, m_sDetail, baked->detail, BGFX_SAMPLER_V_CLAMP);
    }
    bgfx::setTransform(glm::value_ptr(model));
    bgfx::setVertexBuffer(0, m_sphereVertices);
    bgfx::setIndexBuffer(m_sphereIndices);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | m_depthTest |
                   BGFX_STATE_MSAA);
    // (Behind everything else in the picture, its own depth set so: SetBehind.)
    bgfx::submit(view, m_behind.x > 0.5f && bgfx::isValid(m_behindProgram) ? m_behindProgram : m_program);

    // Its air seen edge on, round it against space: the sunlight scattered in the thin shell of it over the ground, a glowing band
    // all round the edge -- brightest right at the edge on the day side, thinning out into space, round the night side only a
    // thin line where the light comes through it from behind (bright looking towards the star). Thicker and brighter the more air
    // it has; none without. A square facing the eye in the plane its edge is seen in, the world itself (nearer) hiding the part
    // over its face (fs_planet's mode 5).
    // (None from in its sky, which has its own over its horizon: SetBehind.)
    const float shown = m_behind.x > 0.5f ? m_behind.w : 1.0f;
    if (look.air > 0.015f && shown > 0.001f && distance > radius * 1.001f && bgfx::getAvailTransientVertexBuffer(6, m_layout) >= 6)
    {
        const glm::vec3 centre = glm::vec3(model[3]);
        const glm::vec3 towardsEye = (m_eye - centre) / distance;
        const glm::vec3 side = glm::normalize(std::abs(towardsEye.y) < 0.99f ? glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), towardsEye) : glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), towardsEye));
        const glm::vec3 up = glm::cross(towardsEye, side);
        // The edge as seen: a circle nearer the eye than the middle, a little smaller than the world.
        const float edgeAt = radius * radius / distance;
        const float edge = radius * std::sqrt(std::max(1.0f - (radius / distance) * (radius / distance), 0.0f));
        // (Seen from near -- over it, its edge a horizon -- as high over that as the air is there, far off as it is: a band a few degrees
        // up, widening the lower the eye, rather than a line.)
        const float high = (0.014f + 0.03f * std::clamp(look.air, 0.0f, 1.5f)) * std::clamp(look.airHeight, 0.4f, 3.0f);
        const float angle = std::asin(std::min(radius / distance, 0.9999999f));
        const float tangent = std::max(distance * std::cos(angle), 1.0e-9f);
        const float rise = std::min(angle + std::atan(high * 0.25f * radius / tangent), glm::radians(88.6f));
        const float shell = std::max(1.0f + high, rise > angle ? std::tan(rise) / std::tan(angle) : 1.0f);
        const glm::vec3 middle = centre + towardsEye * edgeAt;
        const float size = edge * shell;
        bgfx::TransientVertexBuffer quad;
        bgfx::allocTransientVertexBuffer(&quad, 6, m_layout);
        const glm::vec3 corners[4] = {middle - side * size - up * size, middle + side * size - up * size, middle + side * size + up * size,
                                      middle - side * size + up * size};
        const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
        const int order[6] = {0, 1, 2, 0, 2, 3};
        auto* out = reinterpret_cast<Vertex*>(quad.data);
        for (int i = 0; i < 6; ++i)
        {
            const glm::vec3& p = corners[order[i]];
            out[i] = {p.x, p.y, p.z, towardsEye.x, towardsEye.y, towardsEye.z, uvs[order[i]].x, uvs[order[i]].y};
        }
        SetLook(look, towardsLight, lightColor * shown, 5.0f, drift);
        // (Its middle, and how far out the shell goes in edges, where the halo needs them.)
        const glm::vec4 modeVec{5.0f, look.seed, drift, shell};
        const glm::vec4 where{centre, radius};
        bgfx::setUniform(m_uMode, glm::value_ptr(modeVec));
        bgfx::setUniform(m_uRingPole, glm::value_ptr(where));
        const glm::mat4 identity(1.0f);
        bgfx::setTransform(glm::value_ptr(identity));
        bgfx::setVertexBuffer(0, &quad);
        bgfx::setState(BGFX_STATE_WRITE_RGB | m_depthTest | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA);
        bgfx::submit(view, m_program, 1);
    }
}

void PlanetRenderer::Star(bgfx::ViewId view, bgfx::ViewId glowView, const glm::vec3& at, float radius, const glm::vec3& color,
                          const glm::vec3& cameraRight, const glm::vec3& cameraUp, float time)
{
    if (!IsValid())
    {
        return;
    }
    PlanetLook none;
    glm::mat4 model(radius);
    model[3] = glm::vec4(at, 1.0f);
    SetLook(none, glm::vec3(0.0f, 1.0f, 0.0f), color, 1.0f, time);
    bgfx::setTransform(glm::value_ptr(model));
    bgfx::setVertexBuffer(0, m_sphereVertices);
    bgfx::setIndexBuffer(m_sphereIndices);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | m_depthTest |
                   BGFX_STATE_MSAA);
    bgfx::submit(view, m_program);

    // The glow: a square facing the camera, several times the star's size, added on.
    if (bgfx::getAvailTransientVertexBuffer(6, m_layout) < 6)
    {
        return;
    }
    bgfx::TransientVertexBuffer quad;
    bgfx::allocTransientVertexBuffer(&quad, 6, m_layout);
    const float size = radius * 3.6f;
    const glm::vec3 corners[4] = {at - cameraRight * size - cameraUp * size, at + cameraRight * size - cameraUp * size,
                                  at + cameraRight * size + cameraUp * size, at - cameraRight * size + cameraUp * size};
    const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const int order[6] = {0, 1, 2, 0, 2, 3};
    auto* out = reinterpret_cast<Vertex*>(quad.data);
    for (int i = 0; i < 6; ++i)
    {
        const glm::vec3& p = corners[order[i]];
        out[i] = {p.x, p.y, p.z, 0.0f, 0.0f, 1.0f, uvs[order[i]].x, uvs[order[i]].y};
    }
    SetLook(none, glm::vec3(0.0f, 1.0f, 0.0f), color, 2.0f, time);
    const glm::mat4 identity(1.0f);
    bgfx::setTransform(glm::value_ptr(identity));
    bgfx::setVertexBuffer(0, &quad);
    bgfx::setState(BGFX_STATE_WRITE_RGB | m_depthTest | BGFX_STATE_BLEND_ADD | BGFX_STATE_MSAA);
    bgfx::submit(glowView, m_program);
}

void PlanetRenderer::Rings(bgfx::ViewId view, const glm::mat4& model, const PlanetLook& look, const glm::vec3& towardsLight,
                           const glm::vec3& lightColor)
{
    if (!IsValid() || look.rings.y <= look.rings.x || look.rings.x <= 0.0f)
    {
        return;
    }
    const uint32_t count = kRingSegments * 6;
    if (bgfx::getAvailTransientVertexBuffer(count, m_layout) < count)
    {
        return;
    }
    bgfx::TransientVertexBuffer strip;
    bgfx::allocTransientVertexBuffer(&strip, count, m_layout);
    auto* out = reinterpret_cast<Vertex*>(strip.data);
    for (int i = 0; i < kRingSegments; ++i)
    {
        const float a0 = static_cast<float>(i) / kRingSegments * kTau;
        const float a1 = static_cast<float>(i + 1) / kRingSegments * kTau;
        const glm::vec3 d0{std::cos(a0), 0.0f, std::sin(a0)};
        const glm::vec3 d1{std::cos(a1), 0.0f, std::sin(a1)};
        const glm::vec3 p[4] = {d0 * look.rings.x, d0 * look.rings.y, d1 * look.rings.y, d1 * look.rings.x};
        const float t[4] = {0.0f, 1.0f, 1.0f, 0.0f};
        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; ++k)
        {
            const glm::vec3& q = p[order[k]];
            out[i * 6 + k] = {q.x, q.y, q.z, 0.0f, 1.0f, 0.0f, t[order[k]], 0.0f};
        }
    }
    SetLook(look, towardsLight, lightColor, 3.0f, 0.0f);
    bgfx::setTransform(glm::value_ptr(model));
    bgfx::setVertexBuffer(0, &strip);
    bgfx::setState(BGFX_STATE_WRITE_RGB | m_depthTest | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
    bgfx::submit(view, m_program);
}

void PlanetRenderer::Line(const glm::vec3& a, const glm::vec3& b, uint32_t abgr)
{
    m_lines.push_back({a.x, a.y, a.z, abgr});
    m_lines.push_back({b.x, b.y, b.z, abgr});
}

void PlanetRenderer::FlushLines(bgfx::ViewId view)
{
    if (m_lines.empty() || !bgfx::isValid(m_lineProgram))
    {
        m_lines.clear();
        return;
    }
    uint32_t count = static_cast<uint32_t>(m_lines.size());
    count = std::min(count, bgfx::getAvailTransientVertexBuffer(count, m_lineLayout));
    count -= count % 2;
    if (count > 0)
    {
        bgfx::TransientVertexBuffer buffer;
        bgfx::allocTransientVertexBuffer(&buffer, count, m_lineLayout);
        std::memcpy(buffer.data, m_lines.data(), static_cast<size_t>(count) * sizeof(LineVertex));
        const glm::mat4 identity(1.0f);
        bgfx::setTransform(glm::value_ptr(identity));
        bgfx::setVertexBuffer(0, &buffer, 0, count);
        bgfx::setState(BGFX_STATE_WRITE_RGB | m_depthTest | BGFX_STATE_PT_LINES | BGFX_STATE_BLEND_ALPHA |
                       BGFX_STATE_LINEAA | BGFX_STATE_MSAA);
        bgfx::submit(view, m_lineProgram);
    }
    m_lines.clear();
}

} // namespace pred
