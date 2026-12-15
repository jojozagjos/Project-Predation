$input v_depth, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_shadowRange;
SAMPLER2D(s_cutout, 0);

// As fs_shadow, for a leaf on a card
void main()
{
	if (texture2D(s_cutout, v_texcoord0).a < 0.5)
	{
		discard;
	}
	gl_FragColor = vec4(u_shadowRange.x - v_depth.x, 0.0, 0.0, 1.0);
}
