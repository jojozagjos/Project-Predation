$input a_position, a_color0
$output v_color0, v_worldPos

// A mark laid on a surface (Material::decal)

#include <bgfx_shader.sh>

uniform vec4 u_viewOrigin; // where the view is drawn from

void main()
{
	vec4 at = mul(u_model[0], vec4(a_position, 1.0));
	v_worldPos = at.xyz + u_viewOrigin.xyz;
	gl_Position = mul(u_viewProj, at);
	v_color0 = a_color0;
}
