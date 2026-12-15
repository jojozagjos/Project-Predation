$input a_position
$output v_depth

#include <bgfx_shader.sh>

// The depth pass, run once from the sun and once from straight overhead
void main()
{
	vec4 worldPosition = mul(u_model[0], vec4(a_position, 1.0));
	gl_Position = mul(u_viewProj, worldPosition);
	// The view matrix here is the light's
	v_depth = vec4(-mul(u_view, worldPosition).z, 0.0, 0.0, 1.0);
}
