// The planets' vertex shader (vs_planet, and vs_planet_behind: the same, its depth put behind everything else).
uniform vec4 u_planetLight; // xyz towards the light, in the world
uniform vec4 u_planetTrace; // a body worked out exactly (fs_planet): its middle, w its radius; w nought for none

#ifdef PLANET_BEHIND
uniform vec4 u_planetBehind; // y = the depth just in front of the cleared one
#endif

void main()
{
	// Worked out exactly in fs_planet, the sphere's facets are only what is drawn over: made a little bigger, so they lie wholly
	// round the true sphere (its edge seen against the sky is never cut by one).
	vec4 world = mul(u_model[0], vec4(a_position * (u_planetTrace.w > 0.0 ? 1.0015 : 1.0), 1.0));
	v_worldPos = world.xyz;
	v_objectPos = a_position;
	v_normal = mul(u_model[0], vec4(a_normal, 0.0)).xyz;
	v_texcoord0 = a_texcoord0;
	// The way to the light in the body's own frame (its turn undone): for its cloud's shadows and relief (fs_planet).
	v_lightObj = mul(vec4(u_planetLight.xyz, 0.0), u_model[0]).xyz;
	gl_Position = mul(u_viewProj, world);
#ifdef PLANET_BEHIND
	// The world under a site: behind all its land wherever that is, near or far -- never a sheet over it. Here and not for each pixel
	// (which put off the hardware's depth test till each had been worked out, under all the land in the picture: 3.5 ms a frame).
	gl_Position.z = u_planetBehind.y * gl_Position.w;
#endif
}
