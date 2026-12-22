$input v_texcoord0

#include <bgfx_shader.sh>

// Laid over the picture so far

SAMPLER2D(s_scene, 0);

void main()
{
	gl_FragColor = texture2DLod(s_scene, v_texcoord0, 0.0);
}
