$input a_position
$output v_ray

#include <bgfx_shader.sh>

uniform mat4 u_skyRays; // clip space back to a world direction
uniform vec4 u_skyDepth; // x where in the depth it is drawn

// One triangle covering the screen, with the direction each pixel looks in carried across it
void main()
{
	gl_Position = vec4(a_position.xy, u_skyDepth.x, 1.0);
	vec4 ray = mul(u_skyRays, vec4(a_position.xy, 1.0, 1.0));
	v_ray = ray.xyz / ray.w;
}
