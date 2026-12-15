$input v_depth

#include <bgfx_shader.sh>

uniform vec4 u_shadowRange;

void main()
{
	// Stored upside down
	gl_FragColor = vec4(u_shadowRange.x - v_depth.x, 0.0, 0.0, 1.0);
}
