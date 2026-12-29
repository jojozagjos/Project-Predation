$input v_texcoord0

#include <bgfx_shader.sh>
#include "storm.sh"

// Sixteen neighbours of the march, each begun a little further along, brought to one; never across an edge

SAMPLER2D(s_scene, 0);

void main()
{
	vec2 small = max(floor((u_postTexel.zw + vec2_splat(1.0)) * 0.5), vec2_splat(1.0));
	vec2 cell = floor(v_texcoord0 * small);
	float here = StormSmall(cell).w;
	vec4 sum = vec4_splat(0.0);
	float weights = 0.0;
	for (int i = 0; i < 16; ++i)
	{
		float row = floor(float(i) * 0.25);
		vec2 by = clamp(cell + vec2(float(i) - row * 4.0 - 2.0, row - 2.0), vec2_splat(0.0), small - vec2_splat(1.0));
		vec2 at = (by + vec2_splat(0.5)) / small;
		float there = StormSeen(at).w;
		float weight = abs(there - here) < 0.12 * min(here, there) + 1.0 ? 1.0 : 0.0;
		sum += texture2DLod(s_scene, at, 0.0) * weight;
		weights += weight;
	}
	gl_FragColor = weights > 0.5 ? sum / weights : texture2DLod(s_scene, v_texcoord0, 0.0);
}
