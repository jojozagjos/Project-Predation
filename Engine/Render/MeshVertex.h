#pragma once

#include <bgfx/bgfx.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>

namespace pred
{
// The single static-mesh vertex format
struct MeshVertex
{
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{0.0f};
    // Multiplied into the material's colour, in linear space
    uint32_t color = 0xffffffffu;

    static const bgfx::VertexLayout& Layout();
    static void InitLayout();
};
} // namespace pred
