$input v_worldPos, v_normal, v_texcoord0, v_color0, v_organic, v_localPos, v_localNormal, v_fromEye

#include <bgfx_shader.sh>

// The world's depth on its own, before any of it is shaded (Renderer::kViewDepth)
void main()
{
	gl_FragColor = vec4_splat(0.0);
}
