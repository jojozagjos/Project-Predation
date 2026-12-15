// The occlusion lookup, kept out of the shading function

float KERNEL_NAME(sampler2D map, mat4 mtx, vec4 axis, vec4 params, vec3 P, vec3 N, float bias)
{
	if (params.z < 0.5)
	{
		return 1.0;
	}

	vec3 sampleAt = P + N * params.w;
	vec4 projected = mul(mtx, vec4(sampleAt, 1.0));
	vec2 uv = projected.xy / projected.w;
	// Outside the map is not "in shadow", it is "not known"
	if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
	{
		return 1.0;
	}
	// Faded out before that edge
	vec2 fromEdge = min(uv, vec2_splat(1.0) - uv);
	float edgeFade = clamp(min(fromEdge.x, fromEdge.y) / 0.05, 0.0, 1.0);
	if (edgeFade <= 0.0)
	{
		return 1.0;
	}
	float here = dot(sampleAt, axis.xyz) + axis.w;

	float size = 1.0 / max(params.x, 1e-6);
	vec2 texel = uv * size - vec2_splat(0.5);
	vec2 frac = texel - floor(texel);
	vec2 base = (floor(texel) + vec2_splat(0.5)) * params.x;

	// A box the width of the kernel with the two end taps sharing one texel between them
	float reached = 0.0;
	float ahead = here + bias;
#if KERNEL_PAIRS > 2
	// Its corners and its middle first
	{
		float reach = 2.0 * params.x;
		vec2 middle = base + vec2_splat(2.0 - (KERNEL_RADIUS - 0.5)) * params.x;
		vec4 some = step(textureGather(map, middle, 0), vec4_splat(ahead)) + step(textureGather(map, middle + vec2(-reach, -reach), 0), vec4_splat(ahead)) +
		            step(textureGather(map, middle + vec2(reach, -reach), 0), vec4_splat(ahead)) +
		            step(textureGather(map, middle + vec2(-reach, reach), 0), vec4_splat(ahead)) +
		            step(textureGather(map, middle + vec2(reach, reach), 0), vec4_splat(ahead));
		float all = dot(some, vec4_splat(1.0));
		if (all < 0.5 || all > 19.5)
		{
			return mix(1.0, all > 0.5 ? 1.0 : 0.0, edgeFade);
		}
	}
#endif
	for (int y = 0; y < KERNEL_PAIRS; ++y)
	{
		vec2 weightY = y == 0 ? vec2(1.0 - frac.y, 1.0) : (y == KERNEL_PAIRS - 1 ? vec2(frac.y, 0.0) : vec2(1.0, 1.0));
		for (int x = 0; x < KERNEL_PAIRS; ++x)
		{
			vec2 weightX = x == 0 ? vec2(1.0 - frac.x, 1.0) : (x == KERNEL_PAIRS - 1 ? vec2(frac.x, 0.0) : vec2(1.0, 1.0));
			vec2 corner = base + (vec2(float(x), float(y)) * 2.0 - vec2_splat(KERNEL_RADIUS - 0.5)) * params.x;
			// Both numbers count from the back of the map
			vec4 lit = step(textureGather(map, corner, 0), vec4_splat(ahead));
			reached += dot(lit, vec4(weightX.x * weightY.y, weightX.y * weightY.y, weightX.y * weightY.x, weightX.x * weightY.x));
		}
	}
	return mix(1.0, reached / float((KERNEL_TAPS - 1) * (KERNEL_TAPS - 1)), edgeFade);
}

#undef KERNEL_NAME
#undef KERNEL_TAPS
#undef KERNEL_PAIRS
#undef KERNEL_RADIUS
