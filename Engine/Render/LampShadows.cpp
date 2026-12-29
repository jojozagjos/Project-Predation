#include "Engine/Render/LampShadows.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Workers.h"
#include "Engine/Render/Mesh.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace pred
{
glm::vec3 LampFaceForward(int face)
{
    switch (face)
    {
    case 0: return {1.0f, 0.0f, 0.0f};
    case 1: return {-1.0f, 0.0f, 0.0f};
    case 2: return {0.0f, 1.0f, 0.0f};
    case 3: return {0.0f, -1.0f, 0.0f};
    case 4: return {0.0f, 0.0f, 1.0f};
    default: return {0.0f, 0.0f, -1.0f};
    }
}

glm::vec3 LampFaceUp(int face)
{
    // Anything not along the face itself
    switch (face)
    {
    case 2: return {0.0f, 0.0f, 1.0f};
    case 3: return {0.0f, 0.0f, -1.0f};
    default: return {0.0f, 1.0f, 0.0f};
    }
}

float LampBeamWide(const PunctualLight& light)
{
    return light.outerAngle < 59.0f && light.bounce <= 0.0f ? std::tan(glm::radians(std::max(light.outerAngle, light.innerAngle + 0.5f))) * 1.06f : 0.0f;
}

namespace
{
glm::vec3 BeamUp(const glm::vec3& way)
{
    return std::abs(way.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
}

bool BeamSees(const glm::vec3& way, float wide, const glm::vec3& from, float radius)
{
    const float deep = glm::dot(from, way);
    const float off = glm::length(from - way * deep);
    return deep > -radius && off <= std::max(deep, 0.0f) * wide * 1.4143f + radius * std::sqrt(1.0f + 2.0f * wide * wide);
}

// Whether a lamp's face
bool FaceSees(int face, const glm::vec3& from, float radius)
{
    const glm::vec3 forward = LampFaceForward(face);
    const glm::vec3 up = LampFaceUp(face);
    const float deep = glm::dot(from, forward);
    const float slack = radius * 1.4143f;
    return deep > -radius && std::abs(glm::dot(from, up)) - deep <= slack && std::abs(glm::dot(from, glm::cross(forward, up))) - deep <= slack;
}

} // namespace

bool LampShadows::Init(bgfx::ProgramHandle depthProgram)
{
    if (!bgfx::isValid(depthProgram))
    {
        return false;
    }
    // Half floats when the card can draw into them
    const auto renderable = [](bgfx::TextureFormat::Enum format)
    { return (bgfx::getCaps()->formats[format] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) != 0; };
    const bgfx::TextureFormat::Enum format = renderable(bgfx::TextureFormat::R16F) ? bgfx::TextureFormat::R16F : bgfx::TextureFormat::R32F;
    if (!renderable(format))
    {
        PRED_LOG_WARN(Render, "LampShadows: this GPU cannot render to a float target; lamps are kept in their rooms by boxes");
        return false;
    }
    m_program = depthProgram;
    m_uRange = bgfx::createUniform("u_shadowRange", bgfx::UniformType::Vec4);
    // Point sampled, clamped
    m_texture = bgfx::createTexture2D(kHalf * 2, kHalf, false, 1, format,
                                      BGFX_TEXTURE_RT | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT |
                                          BGFX_SAMPLER_MIP_POINT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
    if (!bgfx::isValid(m_texture))
    {
        return false;
    }
    const bgfx::TextureHandle depth =
        bgfx::createTexture2D(kHalf * 2, kHalf, false, 1, bgfx::TextureFormat::D16, BGFX_TEXTURE_RT_WRITE_ONLY);
    const bgfx::TextureHandle attachments[] = {m_texture, depth};
    m_frameBuffer = bgfx::createFrameBuffer(2, attachments, true);
    if (!bgfx::isValid(m_frameBuffer))
    {
        m_texture = BGFX_INVALID_HANDLE;
        return false;
    }
    m_slots.assign(kSlots, Slot{});
    m_slotsOf.clear();
    PRED_LOG_INFO(Render, "Lamp shadows ready: {} lamps of six {}-texel faces, {} of {}", kFineSlots, kFineTile, kCoarseSlots, kCoarseTile);
    return true;
}

void LampShadows::Shutdown()
{
    if (bgfx::isValid(m_frameBuffer))
    {
        bgfx::destroy(m_frameBuffer);
    }
    m_frameBuffer = BGFX_INVALID_HANDLE;
    m_texture = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_uRange))
    {
        bgfx::destroy(m_uRange);
    }
    m_uRange = BGFX_INVALID_HANDLE;
    m_slots.clear();
    m_slotsOf.clear();
}

int LampShadows::SlotFor(uint32_t key) const
{
    if (key == 0)
    {
        return -1;
    }
    const auto found = m_slotsOf.find(key);
    if (found == m_slotsOf.end())
    {
        return -1;
    }
    for (const int slot : found->second)
    {
        // Drawn in an earlier frame
        if (slot >= 0 && m_slots[static_cast<size_t>(slot)].drawn && m_slots[static_cast<size_t>(slot)].drawnFrame < m_frame)
        {
            return slot;
        }
    }
    return -1;
}

void LampShadows::Invalidate(const glm::vec3& at, float radius)
{
    for (Slot& slot : m_slots)
    {
        if (slot.key != 0 && glm::distance(slot.position, at) < slot.range + radius)
        {
            if (slot.wide > 0.0f)
            {
                slot.faces = 1u;
                slot.dirty = true;
                continue;
            }
            slot.faces = slot.dirty || !slot.drawn ? slot.faces : 0u;
            slot.dirty = true;
            for (int face = 0; face < 6; ++face)
            {
                slot.faces |= FaceSees(face, at - slot.position, radius) ? 1u << face : 0u;
            }
        }
    }
}

void LampShadows::Aim(Slot& slot, const PunctualLight& light)
{
    slot.position = light.position;
    slot.range = light.range;
    slot.wide = LampBeamWide(light);
    slot.way = glm::length(light.direction) > 1.0e-4f ? glm::normalize(light.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    slot.allFrom = light.shadowsAllFrom;
    slot.faces = slot.wide > 0.0f ? 1u : 0x3Fu;
}

int LampShadows::Take(const PunctualLight& light, bool fine)
{
    const size_t which = fine ? 0 : 1;
    if (const auto found = m_slotsOf.find(light.shadowKey); found != m_slotsOf.end() && found->second[which] >= 0)
    {
        return found->second[which];
    }
    // A free one, or else the one longest out of use
    int slot = -1;
    uint64_t oldest = UINT64_MAX;
    for (int i = fine ? 0 : kFineSlots; i < (fine ? kFineSlots : kSlots); ++i)
    {
        const Slot& at = m_slots[static_cast<size_t>(i)];
        const uint64_t used = at.key == 0 ? 0 : at.usedFrame;
        if (used < m_frame && used < oldest)
        {
            oldest = used;
            slot = i;
        }
    }
    if (slot < 0)
    {
        return -1;
    }
    Slot& taken = m_slots[static_cast<size_t>(slot)];
    if (const auto before = m_slotsOf.find(taken.key); taken.key != 0 && before != m_slotsOf.end())
    {
        before->second[which] = -1;
        if (before->second[1 - which] < 0)
        {
            m_slotsOf.erase(before);
        }
    }
    taken = Slot{};
    taken.key = light.shadowKey;
    m_slotsOf.try_emplace(light.shadowKey, std::array<int, 2>{-1, -1}).first->second[which] = slot;
    return slot;
}

glm::vec4 LampShadows::Params() const
{
    const bgfx::Caps* caps = bgfx::getCaps();
    return {static_cast<float>(kFineSlots), caps->originBottomLeft ? 1.0f : 0.0f, 0.0f, 0.0f};
}

void LampShadows::Update(const std::vector<PunctualLight>& lights, const glm::vec3& focus, bgfx::ViewId firstView,
                         const Scene& scene, const MeshLibrary& meshes)
{
    ++m_frame;
    if (!Ready())
    {
        return;
    }
    // The lamps that could matter, nearest first
    std::vector<std::pair<float, const PunctualLight*>> wanted;
    for (const PunctualLight& light : lights)
    {
        if (light.shadowKey == 0 || light.range <= 0.0f)
        {
            continue;
        }
        // Which way you look does not matter, so lamps don't change as you turn, and one that has a fine shadow keeps it until
        // another is clearly nearer
        const float away = glm::distance(light.position, focus) - light.range;
        const auto found = m_slotsOf.find(light.shadowKey);
        const int fine = found != m_slotsOf.end() ? found->second[0] : -1;
        const bool held = fine >= 0 && m_slots[static_cast<size_t>(fine)].usedFrame + 1 >= m_frame;
        wanted.emplace_back(held ? away - 4.0f : away, &light);
    }
    std::sort(wanted.begin(), wanted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (wanted.size() > static_cast<size_t>(kCoarseSlots))
    {
        wanted.resize(static_cast<size_t>(kCoarseSlots));
    }

    // Those wanting drawing: ones with no shadow at all, then the one drawn longest ago
    std::vector<std::pair<uint64_t, int>> waiting;
    const auto keep = [&](const PunctualLight* light, bool fine)
    {
        const int slot = Take(*light, fine);
        if (slot < 0)
        {
            return;
        }
        Slot& chosen = m_slots[static_cast<size_t>(slot)];
        chosen.usedFrame = m_frame;
        // A lamp that has moved or changed its reach is drawn again where it is now, its old shadow kept until then
        const float wide = LampBeamWide(*light);
        const bool turned = wide > 0.0f && (light->shadowsAllFrom > 0.0f || std::abs(chosen.wide - wide) > 1.0e-4f ||
                                            glm::dot(chosen.way, glm::normalize(light->direction + glm::vec3(0.0f, -1.0e-5f, 0.0f))) < 0.999998f);
        if (chosen.drawn && (turned || glm::distance(chosen.position, light->position) > 0.04f || std::abs(chosen.range - light->range) > 0.01f))
        {
            Aim(chosen, *light);
            chosen.dirty = true;
        }
        if (!chosen.drawn)
        {
            Aim(chosen, *light);
        }
        if (!chosen.drawn || chosen.dirty)
        {
            // One with the other kind to show meanwhile can wait
            const int other = m_slotsOf[light->shadowKey][fine ? 1 : 0];
            const bool standsIn = other >= 0 && m_slots[static_cast<size_t>(other)].drawn && (!fine || !chosen.drawn);
            waiting.emplace_back((chosen.drawn ? chosen.lastFrame : 0) + (standsIn ? 90u : 0u), slot);
        }
    };
    for (size_t i = 0; i < wanted.size(); ++i)
    {
        if (i < static_cast<size_t>(kFineSlots))
        {
            keep(wanted[i].second, true);
        }
        keep(wanted[i].second, false);
    }
    std::stable_sort(waiting.begin(), waiting.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    int views = 0;
    m_drawing.clear();
    for (const auto& [last, slot] : waiting)
    {
        const int faces = std::popcount(m_slots[static_cast<size_t>(slot)].faces);
        if (views + faces <= kViewsNeeded)
        {
            views += faces;
            m_drawing.push_back(slot);
        }
    }
    if (m_drawing.empty())
    {
        return;
    }
    Gather(scene, meshes);
    views = 0;
    for (size_t lamp = 0; lamp < m_drawing.size(); ++lamp)
    {
        Slot& chosen = m_slots[static_cast<size_t>(m_drawing[lamp])];
        views += Draw(m_drawing[lamp], static_cast<bgfx::ViewId>(firstView + views), static_cast<int>(lamp));
        // A lamp drawn for the first time is used from the next frame
        if (!chosen.drawn)
        {
            chosen.drawnFrame = m_frame;
        }
        chosen.lastFrame = m_frame;
        chosen.drawn = true;
        chosen.dirty = false;
        chosen.faces = 0;
    }
}

void LampShadows::Gather(const Scene& scene, const MeshLibrary& meshes)
{
    constexpr uint32_t kEach = 1024;
    const int jobs = static_cast<int>((scene.SlotCount() + kEach - 1) / kEach);
    m_reached.resize(std::max(m_reached.size(), static_cast<size_t>(jobs)));
    for (std::vector<Reached>& some : m_reached)
    {
        some.clear();
    }
    Workers::Get().Run(jobs,
        [&](int job)
        {
            std::vector<Reached>& out = m_reached[static_cast<size_t>(job)];
            const uint32_t begin = static_cast<uint32_t>(job) * kEach;
            scene.ForEachShadowCaster(begin, begin + kEach,
                [&](Entity, const Transform& transform, const MeshRenderer& renderer)
                {
                    if (!renderer.castsShadow || renderer.material.cutout)
                    {
                        return;
                    }
                    const Mesh* mesh = meshes.Get(renderer.mesh);
                    if (mesh == nullptr || !mesh->IsValid())
                    {
                        return;
                    }
                    Reached found;
                    found.mesh = mesh;
                    const bool sized = mesh->bounds.IsValid();
                    if (sized)
                    {
                        const glm::vec3 size = glm::abs(transform.scale);
                        found.scale = std::max({size.x, size.y, size.z, 1.0e-4f});
                        found.centre = transform.position + transform.rotation * (transform.scale * (mesh->bounds.min + mesh->bounds.max) * 0.5f);
                        found.radius = glm::length(mesh->bounds.max - mesh->bounds.min) * 0.5f * found.scale;
                    }
                    bool placed = false;
                    for (size_t lamp = 0; lamp < m_drawing.size(); ++lamp)
                    {
                        const Slot& slot = m_slots[static_cast<size_t>(m_drawing[lamp])];
                        const float reach = std::max(slot.range, std::max(slot.allFrom, 0.05f) + 0.5f);
                        // The level only, but for a beam that has everything in it
                        if ((!renderer.levelGeometry && slot.allFrom <= 0.0f) || (sized && glm::distance(found.centre, slot.position) > reach + found.radius))
                        {
                            continue;
                        }
                        if (!placed)
                        {
                            found.model = transform.Matrix();
                            placed = true;
                        }
                        Reached& kept = out.emplace_back(found);
                        kept.lamp = static_cast<int>(lamp);
                        kept.centre = sized ? found.centre : slot.position;
                        kept.radius = sized ? found.radius : reach;
                    }
                });
        });
}

int LampShadows::Draw(int slotIndex, bgfx::ViewId firstView, int lamp)
{
    const Slot& slot = m_slots[static_cast<size_t>(slotIndex)];
    const bgfx::Caps* caps = bgfx::getCaps();
    const bool beam = slot.wide > 0.0f;
    const float nearPlane = std::max(slot.allFrom, 0.05f);
    const float farPlane = std::max(slot.range, nearPlane + 0.5f);
    const float angle = beam ? 2.0f * std::atan(slot.wide) : glm::radians(90.0f);
    const glm::mat4 projection = caps->homogeneousDepth ? glm::perspectiveRH_NO(angle, 1.0f, nearPlane, farPlane) : glm::perspectiveRH_ZO(angle, 1.0f, nearPlane, farPlane);
    std::array<int, 6> views{-1, -1, -1, -1, -1, -1};
    int count = 0;
    for (int face = 0; face < 6; ++face)
    {
        if ((slot.faces & (1u << face)) == 0u)
        {
            continue;
        }
        views[static_cast<size_t>(face)] = firstView + count++;
        const bgfx::ViewId view = static_cast<bgfx::ViewId>(views[static_cast<size_t>(face)]);
        const bool fine = slotIndex < kFineSlots;
        const uint16_t wide = fine ? kFineTile : kCoarseTile;
        const int across = kHalf / wide;
        const int tile = (fine ? slotIndex : slotIndex - kFineSlots) * 6 + face;
        const uint16_t x = static_cast<uint16_t>((fine ? 0 : kHalf) + (tile % across) * wide);
        const uint16_t y = static_cast<uint16_t>((tile / across) * wide);
        const glm::mat4 lookAt =
            beam ? glm::lookAtRH(slot.position, slot.position + slot.way, BeamUp(slot.way))
                 : glm::lookAtRH(slot.position, slot.position + LampFaceForward(face), LampFaceUp(face));
        bgfx::setViewFrameBuffer(view, m_frameBuffer);
        bgfx::setViewRect(view, x, y, wide, wide);
        bgfx::setViewScissor(view, x, y, wide, wide);
        // Zero is "as far as this lamp reaches"
        bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, 1.0f, 0);
        bgfx::setViewTransform(view, glm::value_ptr(lookAt), glm::value_ptr(projection));
        bgfx::touch(view);
    }
    const float range[4] = {farPlane, 0.0f, 0.0f, 0.0f};
    // As fine as its shadow can show
    const float error = slotIndex < kFineSlots ? 0.008f : 0.02f;
    for (const std::vector<Reached>& some : m_reached)
    {
        for (const Reached& caster : some)
        {
            if (caster.lamp != lamp)
            {
                continue;
            }
            const int level = caster.mesh->LevelWithin(error / caster.scale);
            for (int face = 0; face < 6; ++face)
            {
                const int view = views[static_cast<size_t>(face)];
                if (view < 0 || !(beam ? BeamSees(slot.way, slot.wide, caster.centre - slot.position, caster.radius) : FaceSees(face, caster.centre - slot.position, caster.radius)))
                {
                    continue;
                }
                bgfx::setUniform(m_uRange, range);
                bgfx::setTransform(glm::value_ptr(caster.model));
                caster.mesh->Bind(level);
                // Both sides
                bgfx::setState(BGFX_STATE_WRITE_R | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
                bgfx::submit(static_cast<bgfx::ViewId>(view), m_program);
            }
        }
    }
    return count;
}

} // namespace pred
