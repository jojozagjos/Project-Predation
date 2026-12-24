$input v_texcoord0

#include <bgfx_shader.sh>
#include "post/in_air.sh"

SAMPLER2D(s_scene, 0);
SAMPLER2D(s_bloom, 1); // the solid world, before anything seen through was drawn over it

// The picture with the air in it, for fs_post_resolve. a = how much of a pixel is something seen through, which cannot be followed
void main()
{
	vec2 uv = v_texcoord0;
	vec3 color = texture2DLod(s_scene, uv, 0.0).rgb;
	vec3 solid = texture2DLod(s_bloom, uv, 0.0).rgb;
	if (u_stormOn.x > 0.5)
	{
		vec4 storm = texture2DLod(s_storm, uv, 0.0);
		solid = solid * storm.a + storm.rgb;
	}
	vec3 apart = abs(color - solid);
	vec3 most = max(max(color, solid), vec3_splat(1.0e-5));
	float over = max(max(apart.r / most.r, apart.g / most.g), apart.b / most.b);
	over = smoothstep(0.08, 0.5, over);
	gl_FragColor = vec4(min(InAir(uv, color, gl_FragCoord, over), vec3_splat(6.0e4)), over);
}
