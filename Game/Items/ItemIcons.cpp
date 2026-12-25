#include "Game/Items/ItemIcons.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/Scene/Scene.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponDatabase.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
// A three-quarter view from above and to one side
const glm::vec3 kViewDirection = glm::normalize(glm::vec3(0.62f, 0.48f, 1.0f));
constexpr float kVerticalFov = 0.5236f; // 30 degrees

// Lit for legibility
Environment IconEnvironment()
{
    Environment environment;
    environment.sunDirection = glm::normalize(glm::vec3(-0.4f, -0.7f, -0.55f));
    environment.sunColor = {1.0f, 0.98f, 0.94f};
    environment.sunIntensity = 2.6f;
    environment.ambientSky = {0.34f, 0.36f, 0.42f};
    environment.ambientGround = {0.14f, 0.14f, 0.16f};
    environment.fogStart = 1.0e6f;
    environment.fogEnd = 1.0e7f;
    return environment;
}

// What a weapon is loaded with, its rounds or its magazine
bool Loaded(const WeaponVisual& visual, const WeaponVisual::Part& part)
{
    const bool shell = std::any_of(visual.parts.begin(), visual.parts.end(), [](const WeaponVisual::Part& each) { return each.name == "shell"; });
    return shell ? part.name == "shell" : part.name == "magazine" || part.name == "magazine_rounds" || part.name == "block";
}

} // namespace

ItemIcons::~ItemIcons()
{
    Shutdown();
}

bool ItemIcons::Build(const ItemDatabase& items, MeshLibrary& meshes, const Renderer& renderer,
                      const WeaponDatabase* weapons, TextureLibrary* textures, int cellPixels)
{
    Shutdown();

    m_cellPixels = std::clamp(cellPixels, 32, 256);

    for (const ItemDefinition& definition : items.All())
    {
        if (definition.id == kInvalidItem)
        {
            continue; // index 0 is the placeholder for "no item"
        }

        std::vector<ItemPart> parts = ItemParts(definition, weapons, textures);
        Entry entry;
        entry.item = definition.id;
        entry.key = definition.key;
        MeshData whole;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (parts[i].mesh.indices.empty())
            {
                continue;
            }
            whole.Append(parts[i].mesh, parts[i].transform);
            Entry::Part part;
            part.mesh = meshes.Upload(parts[i].mesh, "icon_" + definition.key + "_" + std::to_string(i));
            part.material = parts[i].material;
            part.transform = parts[i].transform;
            entry.parts.push_back(part);
        }
        if (entry.parts.empty())
        {
            continue;
        }

        // Seen from the side when it is a weapon or anything long
        const AABB bounds = whole.ComputeBounds();
        const glm::vec3 size = bounds.max - bounds.min;
        const bool weapon = weapons != nullptr && weapons->Get(weapons->ForItem(definition.key)) != nullptr;
        const bool longways = weapon || size.z > 2.0f * std::max(size.x, size.y);
        const glm::vec3 direction =
            longways ? glm::normalize(glm::vec3(-1.0f, 0.28f, 0.18f)) : kViewDirection;

        const glm::vec3 centre = (bounds.min + bounds.max) * 0.5f;
        const glm::vec3 right = glm::normalize(glm::cross(-direction, glm::vec3(0.0f, 1.0f, 0.0f)));
        const glm::vec3 up = glm::cross(right, -direction);
        float halfWidth = 1e-3f;
        float halfDepth = 1e-3f;
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 point{(corner & 1) ? bounds.max.x : bounds.min.x,
                                  (corner & 2) ? bounds.max.y : bounds.min.y,
                                  (corner & 4) ? bounds.max.z : bounds.min.z};
            const glm::vec3 offset = point - centre;
            halfWidth = std::max({halfWidth, std::abs(glm::dot(offset, right)),
                                 std::abs(glm::dot(offset, up))});
            halfDepth = std::max(halfDepth, std::abs(glm::dot(offset, direction)));
        }
        entry.across = std::max(glm::length(glm::vec2(size.x, size.z)), 1e-3f);
        entry.tall = std::max(size.y, 1e-3f);
        const float radius = std::max(glm::length(size) * 0.5f, 1e-3f);
        const float distance = halfWidth / std::tan(kVerticalFov * 0.5f) * 1.12f + halfDepth;

        entry.focus = centre;
        entry.eye = centre + direction * distance;
        entry.nearPlane = std::max(distance - radius * 2.0f, radius * 0.01f);
        entry.farPlane = distance + radius * 2.0f;
        m_entries.push_back(entry);
        if (weapon)
        {
            Entry load;
            load.key = "ammo:" + definition.key;
            MeshData all;
            const WeaponVisual visual = BuildWeaponVisual(*weapons->Get(weapons->ForItem(definition.key)), textures);
            for (size_t i = 0; i < visual.parts.size(); ++i)
            {
                const WeaponVisual::Part& part = visual.parts[i];
                if (!Loaded(visual, part) || part.mesh.indices.empty())
                {
                    continue;
                }
                // A few shells side by side, one magazine
                for (int k = 0; k < (part.name == "shell" ? 3 : 1); ++k)
                {
                    const glm::mat4 place = glm::translate(glm::mat4(1.0f), {0.03f * static_cast<float>(k), 0.0f, 0.0f}) * part.rest;
                    all.Append(part.mesh, place);
                    load.parts.push_back({meshes.Upload(part.mesh, "load_" + definition.key + "_" + std::to_string(i)), part.material, place});
                }
            }
            if (!load.parts.empty())
            {
                const AABB box = all.ComputeBounds();
                load.focus = (box.min + box.max) * 0.5f;
                load.across = std::max(glm::length(glm::vec2(box.max.x - box.min.x, box.max.z - box.min.z)), 1e-3f);
                load.tall = std::max(box.max.y - box.min.y, 1e-3f);
                m_loads.push_back(std::move(load));
            }
            // And the gun with each thing that goes on it
            for (const WeaponFitting& fitting : weapons->Fittings())
            {
                if (std::find(fitting.fits.begin(), fitting.fits.end(), definition.key) == fitting.fits.end())
                {
                    continue;
                }
                WeaponDefinition with = *weapons->Get(weapons->ForItem(definition.key));
                with.fittingModel = fitting.model;
                Entry fitted;
                fitted.key = fitting.key + ":" + definition.key;
                MeshData gun;
                const WeaponVisual look = BuildWeaponVisual(with, textures);
                for (size_t i = 0; i < look.parts.size(); ++i)
                {
                    const WeaponVisual::Part& part = look.parts[i];
                    if (part.spare || part.mesh.indices.empty())
                    {
                        continue;
                    }
                    gun.Append(part.mesh, part.rest);
                    fitted.parts.push_back({meshes.Upload(part.mesh, "fitted_" + definition.key + "_" + std::to_string(i)), part.material, part.rest});
                }
                const AABB box = gun.ComputeBounds();
                fitted.focus = (box.min + box.max) * 0.5f;
                fitted.across = std::max(glm::length(glm::vec2(box.max.x - box.min.x, box.max.z - box.min.z)), 1e-3f);
                fitted.tall = std::max(box.max.y - box.min.y, 1e-3f);
                m_loads.push_back(std::move(fitted));
            }
        }
    }

    if (m_entries.empty())
    {
        return true; // nothing to draw is not a failure
    }

    if (m_entries.size() > Renderer::kViewOffscreenCount)
    {
        // Each cell needs its own view
        PRED_LOG_WARN(Render, "Item icons: {} items but only {} offscreen views; the rest have no icon",
                      m_entries.size(), Renderer::kViewOffscreenCount);
        m_entries.resize(Renderer::kViewOffscreenCount);
    }

    m_columns = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(m_entries.size()))));
    const int rows = static_cast<int>((m_entries.size() + m_columns - 1) / static_cast<size_t>(m_columns));
    m_size = m_cellPixels * std::max(m_columns, rows);

    const auto dimension = static_cast<uint16_t>(m_size);
    constexpr uint64_t kColorFlags = BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
    bgfx::TextureHandle attachments[2];
    attachments[0] =
        bgfx::createTexture2D(dimension, dimension, false, 1, bgfx::TextureFormat::BGRA8, kColorFlags);
    attachments[1] = bgfx::createTexture2D(dimension, dimension, false, 1, Depth::Format(), BGFX_TEXTURE_RT_WRITE_ONLY);
    if (!bgfx::isValid(attachments[0]) || !bgfx::isValid(attachments[1]))
    {
        PRED_LOG_ERROR(Render, "Item icons: could not create a {}x{} render target", m_size, m_size);
        Shutdown();
        return false;
    }

    m_framebuffer = bgfx::createFrameBuffer(2, attachments, true);
    if (!bgfx::isValid(m_framebuffer))
    {
        PRED_LOG_ERROR(Render, "Item icons: could not create the render target framebuffer");
        Shutdown();
        return false;
    }
    m_texture = attachments[0];

    // UVs are worked out once, here
    const float cell = static_cast<float>(m_cellPixels) / static_cast<float>(m_size);
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        const auto column = static_cast<float>(i % static_cast<size_t>(m_columns));
        const auto row = static_cast<float>(i / static_cast<size_t>(m_columns));
        m_entries[i].icon.uv0 = {column * cell, row * cell};
        m_entries[i].icon.uv1 = {(column + 1.0f) * cell, (row + 1.0f) * cell};
        m_entries[i].icon.valid = true;
    }

    PRED_LOG_INFO(Render, "Item icons: {} items in a {}x{} atlas", m_entries.size(), m_size, m_size);
    return true;
}

void ItemIcons::Shutdown()
{
    if (bgfx::isValid(m_framebuffer))
    {
        bgfx::destroy(m_framebuffer);
        m_framebuffer = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_turnBuffer))
    {
        bgfx::destroy(m_turnBuffer);
        m_turnBuffer = BGFX_INVALID_HANDLE;
    }
    m_turnTexture = BGFX_INVALID_HANDLE;
    m_texture = BGFX_INVALID_HANDLE;
    m_entries.clear();
    m_loads.clear();
    m_rendered = false;
}

void ItemIcons::Render(SceneRenderer& sceneRenderer, const MeshLibrary& meshes)
{
    if (m_rendered || !bgfx::isValid(m_framebuffer) || m_entries.empty())
    {
        return;
    }

    const Environment environment = IconEnvironment();
    const auto cell = static_cast<uint16_t>(m_cellPixels);

    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        const Entry& entry = m_entries[i];

        const auto view = static_cast<bgfx::ViewId>(Renderer::kViewOffscreenFirst + i);
        const auto column = static_cast<uint16_t>(i % static_cast<size_t>(m_columns));
        const auto row = static_cast<uint16_t>(i / static_cast<size_t>(m_columns));

        bgfx::setViewFrameBuffer(view, m_framebuffer);
        bgfx::setViewRect(view, static_cast<uint16_t>(column * cell), static_cast<uint16_t>(row * cell),
                          cell, cell);
        bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, Depth::Clear(), 0);

        const glm::mat4 viewMatrix = glm::lookAtRH(entry.eye, entry.focus, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection = Depth::Perspective(kVerticalFov, 1.0f, entry.nearPlane, entry.farPlane);
        bgfx::setViewTransform(view, glm::value_ptr(viewMatrix), glm::value_ptr(projection));

        for (const Entry::Part& part : entry.parts)
        {
            const Mesh* mesh = meshes.Get(part.mesh);
            if (mesh != nullptr && mesh->IsValid())
            {
                sceneRenderer.DrawOne(view, *mesh, part.material, part.transform, environment,
                                      entry.eye);
            }
        }
    }

    m_rendered = true;
}

bool ItemIcons::Turning(const std::string& key, bgfx::ViewId view, float turn, SceneRenderer& sceneRenderer, const MeshLibrary& meshes)
{
    const Entry* entry = nullptr;
    for (const std::vector<Entry>* all : {&m_entries, &m_loads})
    {
        for (const Entry& each : *all)
        {
            entry = each.key == key ? &each : entry;
        }
    }
    if (entry == nullptr)
    {
        return false;
    }
    if (!bgfx::isValid(m_turnBuffer))
    {
        constexpr uint64_t kFlags = BGFX_TEXTURE_RT_MSAA_X4 | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
        bgfx::TextureHandle attachments[2] = {bgfx::createTexture2D(kTurnSize, kTurnSize, false, 1, bgfx::TextureFormat::BGRA8, kFlags),
                                              bgfx::createTexture2D(kTurnSize, kTurnSize, false, 1, Depth::Format(), BGFX_TEXTURE_RT_MSAA_X4 | BGFX_TEXTURE_RT_WRITE_ONLY)};
        if (!bgfx::isValid(attachments[0]) || !bgfx::isValid(attachments[1]))
        {
            return false;
        }
        m_turnBuffer = bgfx::createFrameBuffer(2, attachments, true);
        m_turnTexture = attachments[0];
    }
    // As near as it can come and still turn inside the frame
    const float half = std::tan(kVerticalFov * 0.5f);
    const float reach = entry->across * 0.5f;
    const float distance = std::max(reach, entry->tall * 0.5f + reach * 0.3f) / half * 1.06f + reach;
    const float round = distance + entry->across + entry->tall;
    const glm::vec3 eye = glm::normalize(glm::vec3(0.0f, 0.32f, 1.0f)) * distance;
    bgfx::setViewFrameBuffer(view, m_turnBuffer);
    bgfx::setViewRect(view, 0, 0, kTurnSize, kTurnSize);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x090d10ff, Depth::Clear(), 0);
    bgfx::setViewTransform(view, glm::value_ptr(glm::lookAtRH(eye, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f))),
                           glm::value_ptr(Depth::Perspective(kVerticalFov, 1.0f, std::max(distance - entry->across - entry->tall, distance * 0.05f), round)));
    bgfx::touch(view);
    const Environment environment = IconEnvironment();
    const glm::mat4 place = glm::rotate(glm::mat4(1.0f), turn, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::translate(glm::mat4(1.0f), -entry->focus);
    for (const Entry::Part& part : entry->parts)
    {
        if (const Mesh* mesh = meshes.Get(part.mesh); mesh != nullptr && mesh->IsValid())
        {
            sceneRenderer.DrawOne(view, *mesh, part.material, place * part.transform, environment, eye);
        }
    }
    return true;
}

const ItemIcons::Icon* ItemIcons::Find(ItemId item) const
{
    for (const Entry& entry : m_entries)
    {
        if (entry.item == item && entry.icon.valid)
        {
            return &entry.icon;
        }
    }
    return nullptr;
}

} // namespace pred
