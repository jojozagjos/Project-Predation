$input a_position, a_normal, a_texcoord0
$output v_objectPos, v_normal, v_worldPos, v_texcoord0, v_lightObj

#define PLANET_BEHIND 1
#include <bgfx_shader.sh>

#include "planet/planet_vertex.sh"
