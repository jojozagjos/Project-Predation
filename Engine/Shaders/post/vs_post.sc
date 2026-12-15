$input a_position
$output v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_postFlip;

void main()
{
	gl_Position = vec4(a_position.xy, 0.0, 1.0);
	vec2 uv = a_position.xy * 0.5 + vec2_splat(0.5);
	v_texcoord0 = vec2(uv.x, u_postFlip.x > 0.5 ? uv.y : 1.0 - uv.y);
}
