$input a_position, a_color0
$output v_color0, v_worldPos

// The box a mark is thrown through onto what is drawn in it (Material::mark)

#include <bgfx_shader.sh>

void main()
{
	vec4 at = mul(u_model[0], vec4(a_position, 1.0));
	v_worldPos = at.xyz;
	gl_Position = mul(u_viewProj, at);
	v_color0 = a_color0;
}
