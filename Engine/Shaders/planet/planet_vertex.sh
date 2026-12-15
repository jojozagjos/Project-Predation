// The planets' vertex shader
uniform vec4 u_planetLight; // xyz towards the light, in the world
uniform vec4 u_planetTrace; // a body worked out exactly (fs_planet)

#ifdef PLANET_BEHIND
uniform vec4 u_planetBehind;
#endif

void main()
{
	// Worked out exactly in fs_planet, the sphere's facets are only what is drawn over
	vec4 world = mul(u_model[0], vec4(a_position * (u_planetTrace.w > 0.0 ? 1.0015 : 1.0), 1.0));
	v_worldPos = world.xyz;
	v_objectPos = a_position;
	v_normal = mul(u_model[0], vec4(a_normal, 0.0)).xyz;
	v_texcoord0 = a_texcoord0;
	// The way to the light in the body's own frame (its turn undone)
	v_lightObj = mul(vec4(u_planetLight.xyz, 0.0), u_model[0]).xyz;
	gl_Position = mul(u_viewProj, world);
#ifdef PLANET_BEHIND
	// The world under a site
	gl_Position.z = u_planetBehind.y * gl_Position.w;
#endif
}
