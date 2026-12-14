$input v_texcoord0

#include <bgfx_shader.sh>

// The shut-in-ness (fs_post_ao) smoothed: the average of the pixels round each one -- only those at much the same depth, so
// the shade of a corner does not spread across the edge of a thing in front of it. It was worked out for every other pixel: this puts it
// back at the picture's own size.

SAMPLER2D(s_scene, 0); // what fs_post_ao made: how open, and how far off
SAMPLER2D(s_bloom, 1); // the scene's depth
uniform vec4 u_postTexel; // xy = one pixel of the picture
uniform vec4 u_postFlip;
uniform mat4 u_aoInvProj;
uniform vec4 u_aoParams;  // w = 1 when depth runs -1 to 1

void main()
{
	vec2 uv = v_texcoord0;
	float z = texture2DLod(s_bloom, uv, 0.0).r;
	z = u_aoParams.w > 0.5 ? z * 2.0 - 1.0 : z;
	float here = 1.0 / (mul(u_aoInvProj, vec4(0.0, 0.0, 1.0, 0.0)).w * z + mul(u_aoInvProj, vec4(0.0, 0.0, 0.0, 1.0)).w);
	float scale = 1.0 / max(here * 0.02, 0.01);
	// The sixteen worked out round it, four at a time: a whole turn of fs_post_ao's noise.
	vec2 texel = u_postTexel.xy * 2.0;
	vec2 middle = (floor(uv / texel - vec2_splat(0.5)) + vec2_splat(1.0)) * texel;
	float sum = 0.0;
	float weights = 0.0;
	for (int i = 0; i < 4; ++i)
	{
		vec2 corner = middle + vec2(i == 1 || i == 3 ? 1.0 : -1.0, i > 1 ? 1.0 : -1.0) * texel;
		vec4 weight = vec4_splat(1.0) / (vec4_splat(0.02) + abs(textureGather(s_scene, corner, 1) - vec4_splat(here)) * scale);
		sum += dot(textureGather(s_scene, corner, 0), weight);
		weights += dot(weight, vec4_splat(1.0));
	}
	gl_FragColor = vec4_splat(sum / max(weights, 1.0e-5));
}
