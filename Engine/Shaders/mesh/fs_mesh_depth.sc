$input v_worldPos, v_normal, v_texcoord0, v_color0, v_organic, v_localPos, v_localNormal

#include <bgfx_shader.sh>

// The world's depth on its own, before any of it is shaded (Renderer::kViewDepth): with vs_mesh itself in front of it, so each
// point comes out at exactly the depth it has when it is shaded. (Every input is named though none is read: the two have to match.)
void main()
{
	gl_FragColor = vec4_splat(0.0);
}
