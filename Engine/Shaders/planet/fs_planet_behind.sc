$input v_objectPos, v_normal, v_worldPos, v_texcoord0, v_lightObj

// fs_planet for the world under a site, round its land
#define PLANET_BEHIND 1
#include <bgfx_shader.sh>
#include "planet/planet_surface.sh"
#include "planet/far_land.sh"
#include "post/cloud_deck.sh"
#include "planet/planet_fragment.sh"
