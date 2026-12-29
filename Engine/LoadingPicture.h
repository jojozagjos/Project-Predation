#pragma once

#include "Engine/Render/PlanetLook.h"
#include "Engine/Render/PlanetRenderer.h"

#include <bgfx/bgfx.h>

#include <filesystem>
#include <string>
#include <vector>

struct ImDrawList;

namespace pred
{
class Renderer;
class ShaderLibrary;

// Where a loading screen says it is going: its name, a line or two under it, how it looks from space, and its star
struct LoadingPlace
{
    std::string title;
    std::vector<std::string> under;
    PlanetLook look;
    glm::vec3 starColor{1.0f, 0.95f, 0.88f};

    // How it looks, kept for the next time the game starts
    bool Read(const std::filesystem::path& file);
    void Write(const std::filesystem::path& file) const;
};

// The world being gone to, from close above its night side: its star comes up over the edge of it as the loading goes on
class LoadingPicture
{
public:
    void Set(LoadingPlace place);
    void Draw(Renderer& renderer, ShaderLibrary& shaders, ImDrawList* draw, float width, float height, float time, const std::string& doing,
              float progress);
    // What it drew with let go of, until the next time
    void Release();

private:
    bool Ready(ShaderLibrary& shaders, int width, int height);

    LoadingPlace m_place;
    PlanetRenderer m_planet;
    bgfx::FrameBufferHandle m_buffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_texture = BGFX_INVALID_HANDLE;
    int m_width = 0;
    int m_height = 0;
};

} // namespace pred
