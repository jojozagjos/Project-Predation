#pragma once

#include "Game/Items/ItemAppearance.h"
#include "Game/Items/ItemDatabase.h"

#include <bgfx/bgfx.h>
#include <glm/vec2.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{
class MeshLibrary;
class Renderer;
class SceneRenderer;
class WeaponDatabase;

// Inventory icons, drawn as the items themselves
class ItemIcons
{
public:
    struct Icon
    {
        glm::vec2 uv0{0.0f, 0.0f};
        glm::vec2 uv1{1.0f, 1.0f};
        bool valid = false;
    };

    ~ItemIcons();

    // Uploads a mesh per item and creates the render target
    bool Build(const ItemDatabase& items, MeshLibrary& meshes, const Renderer& renderer,
               const WeaponDatabase* weapons = nullptr, TextureLibrary* textures = nullptr,
               int cellPixels = 128);
    void Shutdown();
    void Invalidate() { m_rendered = false; }

    // Must be called inside a frame, before the UI is submitted
    void Render(SceneRenderer& sceneRenderer, const MeshLibrary& meshes);

    bool IsReady() const { return m_rendered; }
    bgfx::TextureHandle Texture() const { return m_texture; }
    // Returns nullptr for an item with no icon
    const Icon* Find(ItemId item) const;
    // One of them on its own, turned this far round, into a square picture; "ammo:<weapon>" is what it is loaded with
    bool Turning(const std::string& key, bgfx::ViewId view, float turn, SceneRenderer& sceneRenderer, const MeshLibrary& meshes);
    bgfx::TextureHandle TurningTexture() const { return m_turnTexture; }
    static constexpr uint16_t kTurnSize = 320;

private:
    struct Entry
    {
        ItemId item = kInvalidItem;
        std::string key;
        float across = 1.0f;
        float tall = 1.0f;
        // What is drawn, part by part
        struct Part
        {
            MeshHandle mesh;
            Material material;
            glm::mat4 transform{1.0f};
        };
        std::vector<Part> parts;
        glm::vec3 eye{0.0f};
        glm::vec3 focus{0.0f};
        float nearPlane = 0.01f;
        float farPlane = 10.0f;
        Icon icon;
    };

    std::vector<Entry> m_entries;
    std::vector<Entry> m_loads; // what each weapon is loaded with
    bgfx::FrameBufferHandle m_turnBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_turnTexture = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_framebuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_texture = BGFX_INVALID_HANDLE;
    int m_cellPixels = 128;
    int m_columns = 1;
    int m_size = 128;
    bool m_rendered = false;
};

} // namespace pred
