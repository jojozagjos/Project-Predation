// The body of the planets' fragment shader

// The system map's bodies (PlanetRenderer)
uniform vec4 u_planetA;          // ground colour A, sea's share
uniform vec4 u_planetB;          // ground colour B, ice
uniform vec4 u_planetC;          // sea colour, cloud
uniform vec4 u_planetD;          // cloud colour, 1 for a gas giant
uniform vec4 u_planetE;          // the air's colour, how much air
uniform vec4 u_planetLight;      // xyz towards the light, w how bright
uniform vec4 u_planetLightColor;
uniform vec4 u_planetMode;
uniform vec4 u_planetEye;        // xyz where the camera is, w exposure
uniform vec4 u_planetRingPole;
uniform vec4 u_planetTrace;
uniform vec4 u_planetBehind;
uniform vec4 u_planetBehindFog;
uniform mat4 u_planetFarTurn;
uniform vec4 u_planetFar[7];     // the land past a site's rim
uniform vec4 u_planetTowns[4]; // where people have lights on: which way, and how bright
uniform vec4 u_planetWeather[16]; // over parts of it: which way and how much, then its colour and how wide, below nothing for a storm
uniform vec4 u_planetSite;
uniform vec4 u_planetSiteColor;
uniform vec4 u_planetRingSize;
// A body's face baked (fs_planet_bake)
SAMPLER2D(s_planetSurface, 0);
SAMPLER2D(s_planetDetail, 1);

// A baked map where a direction on the body is. Near a pole a pixel takes in many of its columns, all of them the same small place: only as
// many are taken as the ground is wide there
vec4 Baked(sampler2D map, vec3 d)
{
	float u = atan2(d.z, d.x) / 6.28318530718 + 0.5;
	float other = fract(u + 0.5) - 0.5;
	u = fwidth(u) <= fwidth(other) + 0.001 ? u : other;
	vec2 at = vec2(u, acos(clamp(d.y, -1.0, 1.0)) / 3.14159265359);
	vec2 narrow = vec2(max(sqrt(max(1.0 - d.y * d.y, 0.0)), 0.004), 1.0);
	return texture2DGrad(map, at, dFdx(at) * narrow, dFdy(at) * narrow);
}

// A star's colours, from its coolest gas to its hottest
void StarColours(vec3 star, out vec3 low, out vec3 mid, out vec3 high)
{
	// A yellow or red one goes down through orange to a dull red, a blue one to a deep blue
	float warm = clamp((star.r - star.b) * 2.2 + 0.35, 0.0, 1.0);
	low = star * star * star * mix(vec3(0.5, 0.6, 0.75), vec3(0.62, 0.13, 0.022), warm);
	mid = star * star * mix(vec3(0.8, 0.9, 1.0), vec3(1.05, 0.47, 0.13), warm);
	high = mix(star, vec3(1.0, 0.96, 0.86), 0.45) * mix(vec3_splat(1.0), vec3(1.05, 0.9, 0.62), warm);
}

// The weather over the land at `n`: its colour, and how much of the ground it hides
vec4 WeatherOver(vec3 n)
{
	vec4 over = vec4_splat(0.0);
	float foot = length(fwidth(n));
	for (int i = 0; i < 8; ++i)
	{
		vec4 at = u_planetWeather[i * 2];
		vec4 look = u_planetWeather[i * 2 + 1];
		float wide = abs(look.w);
		float near = dot(n, at.xyz);
		if (at.w > 0.01 && near > cos(min(wide * 1.7, 1.5)))
		{
			float apart = acos(clamp(near, -1.0, 1.0)) / wide;
			vec3 east = normalize(cross(vec3(0.0, 1.0, 0.0), at.xyz) + vec3(1.0e-4, 0.0, 0.0));
			vec3 north = cross(at.xyz, east);
			vec2 flat_ = vec2(dot(n, east), dot(n, north)) / wide;
			float shape;
			vec3 seed = at.xyz * 17.0;
			if (look.w < 0.0)
			{
				// Wound round its middle, its arms thinning outwards
				float turned = 3.4 * exp(-apart * 1.5) + 0.25 * apart;
				vec2 wound = vec2(flat_.x * cos(turned) - flat_.y * sin(turned), flat_.x * sin(turned) + flat_.y * cos(turned));
				float arms = PlanetFbmN(vec3(wound * vec2(1.6, 4.2), 0.0) + seed, 4);
				float fine = foot * 40.0 / wide < 1.0 ? PlanetFbmN(vec3(wound * vec2(7.0, 15.0), 1.0) + seed, 3) : 0.5;
				shape = smoothstep(0.32, 0.62, arms * 0.72 + fine * 0.28 + 0.34 * exp(-apart * apart * 2.2) - 0.2 * smoothstep(0.6, 1.5, apart));
				shape *= 1.0 - smoothstep(0.8, 1.6, apart);
			}
			else
			{
				float broken = PlanetFbmN(vec3(flat_ * 2.6, 0.0) + seed, 5);
				shape = smoothstep(0.36, 0.62, broken + 0.22 * (1.0 - apart)) * (1.0 - smoothstep(0.55, 1.5, apart + (broken - 0.5) * 0.8));
			}
			shape *= at.w;
			over = vec4(mix(over.rgb, look.rgb, shape / max(shape + over.a * (1.0 - shape), 1.0e-3)), shape + over.a * (1.0 - shape));
		}
	}
	return over;
}

vec3 Develop(vec3 colour)
{
	colour *= max(u_planetEye.w, 0.0);
	// Into the world's picture
	if (u_planetLightColor.w > 0.5)
	{
		return colour;
	}
	colour = clamp((colour * (2.51 * colour + 0.03)) / (colour * (2.43 * colour + 0.59) + 0.14), 0.0, 1.0);
	return pow(colour, vec3_splat(1.0 / 2.2));
}

#ifdef PLANET_BEHIND
// How much cloud the deck over the site has over it at `at`, seen from far above
vec2 SiteCloud(vec3 at)
{
	vec4 deck = u_planetFar[4];
	float farRadius = u_planetFar[1].w;
	float farHigh = max(u_planetFar[0].y, 1.0);
	vec3 farRay = normalize(mul(u_planetFarTurn, vec4(at - u_planetEye.xyz, 0.0)).xyz);
	float farB = farRay.y * (farRadius + farHigh);
	float farC = farHigh * (2.0 * farRadius + farHigh);
	float farDisc = farB * farB - farC;
	float farT = (farDisc > 0.0 && farB < 0.0) ? farC / (-farB + sqrt(farDisc)) : 0.0;
	vec2 place = u_planetFar[0].xz + farRay.xz * farT - u_planetFar[5].xy;
	float foot = length(fwidth(place));
	float usual = smoothstep(0.15, 1.0, deck.z) * 0.9;
	float seen = farRadius > 1.0 ? 1.0 - smoothstep(400.0, 2000.0, foot) : 0.0;
	float clear = 1.0 - smoothstep(60000.0, 240000.0, length(farRay.xz) * farT);
	if (seen <= 0.0 || deck.z <= 0.0)
	{
		return vec2(usual, clear);
	}
	float detail = 1.0;
	float tall = deck.y - deck.x;
	float dense = DeckDensity(vec3(place.x, deck.x + tall * 0.2, place.y), detail, deck, deck.w) + DeckDensity(vec3(place.x, deck.x + tall * 0.5, place.y), detail, deck, deck.w);
	return vec2(mix(usual, 1.0 - exp(-dense * 0.3 * tall * u_planetFar[5].z), seen), clear);
}

vec4 RoundSite(vec3 at, vec3 sun, float siteAmount)
{
	// Round the site, the very colour its land fades into at its rim
	vec3 behindColour = u_planetBehindFog.rgb;
	float farRadius = u_planetFar[1].w;
	float farHigh = max(u_planetFar[0].y, 1.0);
	vec3 farRay = normalize(mul(u_planetFarTurn, vec4(at - u_planetEye.xyz, 0.0)).xyz);
	sun = mul(u_planetFarTurn, vec4(sun, 0.0)).xyz;
	// Where the line from the eye meets the world's round ground, worked out exactly
	float farB = farRay.y * (farRadius + farHigh);
	float farC = farHigh * (2.0 * farRadius + farHigh);
	float farDisc = farB * farB - farC;
	float farT = (farDisc > 0.0 && farB < 0.0) ? farC / (-farB + sqrt(farDisc)) : -1.0;
	vec2 farAt = u_planetFar[0].xz + farRay.xz * max(farT, 0.0);
	vec2 farSpan = fwidth(farAt);
	// Past the world's edge as worked out
	float airFog = farRadius > 1.0 ? u_planetFar[2].w : 0.0;
	if (farRadius > 1.0 && farT <= 0.0)
	{
		behindColour = mix(behindColour, u_planetFar[2].rgb, airFog);
	}
	if (farRadius > 1.0 && farT > 0.0)
	{
		// Through the haze as fs_mesh has it
		float k = u_planetFar[1].z;
		float thick = 0.0;
		float airThick = 0.0;
		{
			float highFrom = farHigh;
			for (int i = 1; i <= 8; ++i)
			{
				float t = farT * float(i) / 8.0;
				float high = i == 8 ? 0.0 : max(length(vec3(farRay.x * t, farHigh + farRadius + farRay.y * t, farRay.z * t)) - farRadius, 0.0);
				thick += FarThick(highFrom, high, k) / 8.0;
				airThick += FarThick(highFrom, high, FAR_AIR_THINS) / 8.0;
				highFrom = high;
			}
		}
		airFog = (1.0 - exp(-farT * airThick / 38000.0)) * u_planetFar[2].w;
		float fog = u_planetBehindFog.w * clamp((farT * thick - u_planetFar[1].x) / max(u_planetFar[1].y - u_planetFar[1].x, 1.0), 0.0, 1.0);
		if (u_planetFar[0].w > 0.0 && siteAmount > 0.001 && max(airFog, fog) < 0.995)
		{
			behindColour = FarLand(farAt, u_planetBehindFog.rgb, max(farSpan.x, farSpan.y), sun, u_planetFar[0].w);
		}
		behindColour = mix(mix(behindColour, u_planetFar[3].rgb, fog), u_planetFar[2].rgb, airFog);
		airFog = max(airFog, fog * u_planetFar[2].w);
	}
	return vec4(behindColour, airFog);
}
#endif

void main()
{
	float mode = u_planetMode.x;
	vec3 V = normalize(u_planetEye.xyz - v_worldPos);
	if (mode > 4.5)
	{
		// The air round a world's edge (PlanetRenderer::Body)
		vec2 p = (v_texcoord0 * 2.0 - vec2_splat(1.0)) * u_planetMode.w;
		float beyond = (length(p) - 1.0) / max(u_planetMode.w - 1.0, 1.0e-3);
		if (beyond > 1.0 || beyond < -0.35)
		{
			discard;
		}
		float above = max(beyond, 0.0);
		// Full just inside the edge too
		float density = exp(-above * 3.2) * (1.0 - smoothstep(0.7, 1.0, beyond)) * smoothstep(-0.35, -0.2, beyond);
		// The bright line right at the edge, where a line of sight crosses the most air
		density += 0.9 * exp(-above * 16.0) * smoothstep(-0.35, -0.2, beyond);
		vec3 L = normalize(u_planetLight.xyz);
		vec3 dir = normalize(v_worldPos - u_planetRingPole.xyz);
		float sun = dot(dir, L);
		float day = smoothstep(-0.3, 0.35, sun);
		float behind = pow(max(dot(-V, L), 0.0), 6.0);
		float lit = day + (1.0 - day) * (0.06 + 0.9 * behind) * smoothstep(-0.75, -0.1, sun);
		float thick = clamp(u_planetE.w, 0.0, 1.5);
		// Its colour
		vec3 tint = mix(u_planetE.rgb, vec3_splat(dot(u_planetE.rgb, vec3(0.3, 0.5, 0.2))) * 1.2, 0.12 * exp(-above * 10.0));
		// Orange low down where the day ends, blue over it
		float ends = exp(-(sun + 0.02) * (sun + 0.02) / 0.022) * clamp(thick * 1.4, 0.0, 1.0);
		tint = mix(tint, vec3(1.0, 0.46, 0.17) * max(max(tint.r, tint.g), tint.b) * 1.15, ends * 0.85 * exp(-above * 4.5));
		// Not so bright it is washed out white
		vec3 starlight = mix(vec3_splat(dot(u_planetLightColor.rgb, vec3(0.3, 0.5, 0.2))), u_planetLightColor.rgb, 0.5);
		vec3 colour = tint * starlight * u_planetLight.w * density * lit * (0.2 + 0.3 * min(thick, 1.0));
		gl_FragColor = vec4(Develop(colour), 1.0);
		return;
	}
	if (mode > 2.5 && mode < 3.5)
	{
		// Rings: banded across their width, lit from whichever side the star is on
		float t = v_texcoord0.x;
		float apart = abs(dFdx(t)) + abs(dFdy(t));
		float thick = PlanetRingThick(t, u_planetMode.y, apart);
		vec3 N = normalize(v_normal);
		vec3 L = normalize(u_planetLight.xyz);
		float edgeOn = smoothstep(0.02, 0.12, abs(dot(N, V)));
		float alpha = thick * 0.92 * edgeOn;
		// Seen from the side away from the star only what comes through: the thin parts bright, the thick dark
		float up = dot(N, L);
		float over = up * dot(N, V) > 0.0 ? 1.0 : 0.0;
		float through = mix(1.0 - thick * 0.75, 0.55 + 0.45 * thick, over);
		// Ice throws light on past it
		float past = pow(max(dot(-V, L), 0.0), 8.0) * (1.0 - thick * 0.6);
		float lit = (abs(up) * 0.7 + 0.3) * through + past * 0.9;
		// In the planet's own shadow
		if (u_planetRingPole.w > 0.0)
		{
			vec3 from = (v_worldPos - u_planetRingPole.xyz) / u_planetRingPole.w;
			float along = dot(from, L);
			float clear = length(from - L * along);
			lit *= mix(1.0, smoothstep(0.97, 1.03, clear), step(along, 0.0)) * 0.98 + 0.02;
		}
		float hue = PlanetNoise(vec3(t * 11.0, u_planetMode.y, 12.5));
		vec3 colour = u_planetE.rgb * mix(vec3(0.8, 0.74, 0.68), vec3(1.12, 1.1, 1.08), hue) * lit * u_planetLight.w * u_planetLightColor.rgb;
		gl_FragColor = vec4(Develop(colour), alpha);
		return;
	}
	if (mode > 1.5 && mode < 2.5)
	{
		// The light round a star, even all round it, on a square facing the camera
		vec2 p = v_texcoord0 * 2.0 - vec2_splat(1.0);
		float r = length(p);
		float past = max(r - 0.2, 0.0) / 0.2; // in the star's own radii
		vec3 low;
		vec3 mid;
		vec3 high;
		StarColours(u_planetLightColor.rgb, low, mid, high);
		float corona = exp(-past * 2.4) * 0.26 + exp(-past * 8.0) * 0.45 + exp(-past * 30.0) * 0.4;
		float inside = smoothstep(0.193, 0.203, r);
		vec3 colour = mix(mid, high, exp(-past * 5.0) * 0.6) * corona * mix(0.22, 1.0, inside);
		colour *= smoothstep(1.0, 0.55, r);
		gl_FragColor = vec4(Develop(colour), 1.0);
		return;
	}
	vec3 n = normalize(v_objectPos);
	vec3 N = normalize(v_normal);
	// Seen close
	if (u_planetTrace.w > 0.0 && (mode < 0.5 || (mode > 3.5 && mode < 4.5)))
	{
		vec3 ray = normalize(v_worldPos - u_planetEye.xyz);
		vec3 oc = u_planetEye.xyz - u_planetTrace.xyz;
		float b = dot(oc, ray);
		float c = dot(oc, oc) - u_planetTrace.w * u_planetTrace.w;
		float h = b * b - c;
		if (h < 0.0)
		{
			discard;
		}
		float t = -b - sqrt(h);
		if (t < 0.0)
		{
			discard;
		}
		N = (oc + ray * t) / u_planetTrace.w;
		n = normalize(mul(vec4(N, 0.0), u_model[0]).xyz);
		V = -ray;
	}
#ifdef PLANET_BEHIND
	// Low down over a site all of it is what is round the site, and nothing of the world's own is seen
	if (u_planetBehindFog.w >= 1.0 && u_planetBehind.z >= 1.0)
	{
		gl_FragColor = vec4(Develop(RoundSite(v_worldPos, normalize(u_planetLight.xyz), 1.0).rgb / max(u_planetEye.w, 1e-4)), 1.0);
		return;
	}
#endif
	if (mode > 0.5 && mode < 1.5)
	{
		// A star: hot gas drawn into lanes and whirls, brightest where it is stirred up, dark threads lying over it
		float mu = max(dot(N, V), 0.0);
		float time = u_planetMode.z * 0.05;
		vec3 drift = vec3_splat(time);
		vec3 own = vec3_splat(u_planetMode.y);
		float foot = length(fwidth(n));
		float fine = 1.0 - smoothstep(0.2, 0.7, foot * 90.0);
		float finest = 1.0 - smoothstep(0.2, 0.7, foot * 230.0);
		vec3 stir = vec3(PlanetFbmN(n * 3.4 + drift + own, 4), PlanetFbmN(n * 3.4 + vec3_splat(3.7) - drift, 4), PlanetFbmN(n * 3.4 + vec3_splat(9.1) + own, 4)) - vec3_splat(0.5);
		vec3 at = n + stir * 0.55;
		float broad = PlanetFbmN(at * 2.2 + own, 4);
		float lanes = 1.0 - abs(PlanetFbmN(at * 8.0 + drift, 5) * 2.0 - 1.0);
		float threads = 1.0 - abs(PlanetFbmN((n + stir * 0.3) * 22.0 - drift, 4) * 2.0 - 1.0);
		float cells = mix(0.5, abs(PlanetNoise((n + stir * 0.05) * 90.0 + drift * 2.0) * 2.0 - 1.0), fine);
		float grains = mix(0.5, PlanetNoise((n + stir * 0.05) * 230.0 - drift * 3.0), finest);
		// Where it is stirred up, in two belts either side of its middle
		float belt = smoothstep(0.05, 0.2, abs(n.y)) * smoothstep(0.75, 0.4, abs(n.y));
		float stirred = smoothstep(0.42, 0.78, broad * (0.75 + 0.35 * belt));
		float heat = 0.33 + 0.5 * (broad - 0.45) + 0.22 * pow(lanes, 3.0) * (0.3 + stirred) + 0.2 * (threads - 0.6) + 0.18 * (cells - 0.5) + 0.12 * (grains - 0.5);
		heat += stirred * (0.12 + 0.34 * pow(threads, 5.0));
		// Threads of cooler gas hung over it, and a few spots in the midst of the brightest
		float cool = smoothstep(0.93, 0.985, 1.0 - abs(PlanetFbmN((n + stir * 0.22) * 4.6 + own * 2.0, 4) * 2.0 - 1.0)) * smoothstep(0.45, 0.58, PlanetFbmN(n * 2.6 + own + vec3_splat(4.0), 3));
		heat -= cool * 0.3;
		float spot = smoothstep(0.7, 0.76, PlanetFbmN((n + stir * 0.02) * 13.0 + own, 3)) * stirred * belt;
		heat -= spot * 0.75;
		heat = clamp(heat, 0.0, 1.15);
		vec3 low;
		vec3 mid;
		vec3 high;
		StarColours(u_planetLightColor.rgb, low, mid, high);
		vec3 surface = mix(low * 0.4, low, smoothstep(0.0, 0.22, heat));
		surface = mix(surface, mid, smoothstep(0.16, 0.55, heat));
		surface = mix(surface, high * 1.25, smoothstep(0.52, 1.1, heat));
		// Seen through more of its air towards the edge: deeper, then alight in a thin skin at the very rim
		surface = mix(surface * vec3(0.8, 0.66, 0.6), surface, smoothstep(0.0, 0.7, mu));
		surface += mid * pow(1.0 - mu, 4.0) * 0.75;
		gl_FragColor = vec4(Develop(surface * 1.25), 1.0);
		return;
	}

	float sea = 0.0;
	vec4 surface;
	vec3 bumped;
	// The cloud seen as the three-dimensional thing it is, from a body's maps
	float cloudRelief = 1.0;
	float cloudShadow = 1.0;
	if (mode > 3.5)
	{
		// Read from its maps
		vec4 ground = Baked(s_planetSurface, n);
		vec4 tip = Baked(s_planetDetail, n);
		// Turned as its winds carry it, a world's cloud going round it in a few hours
		float drift = u_planetMode.z * 0.03;
		vec3 m = vec3(n.x * cos(drift) - n.z * sin(drift), n.y, n.x * sin(drift) + n.z * cos(drift));
		// The cloud a layer of its own over the ground
		vec3 Lo = normalize(v_lightObj);
		vec3 Lm = vec3(Lo.x * cos(drift) - Lo.z * sin(drift), Lo.y, Lo.x * sin(drift) + Lo.z * cos(drift));
		vec3 Vo = normalize(mul(vec4(V, 0.0), u_model[0]).xyz);
		vec3 Vm = vec3(Vo.x * cos(drift) - Vo.z * sin(drift), Vo.y, Vo.x * sin(drift) + Vo.z * cos(drift));
		const float kCloudHigh = 0.0025;
		vec3 cloudAt = normalize(m + (Vm - m * dot(Vm, m)) * kCloudHigh / max(dot(Vm, m), 0.2));
		surface = vec4(ground.rgb * ground.rgb, Baked(s_planetDetail, cloudAt).z);
		sea = ground.a;
		vec3 t1 = PlanetEast(n);
		vec3 t2 = cross(n, t1);
		bumped = normalize(n + t1 * tip.x + t2 * tip.y);
		// Seen close
		float texels = length(fwidth(n)) * 2048.0 / 6.28318530718;
		float close = 1.0 - smoothstep(0.35, 1.6, texels);
		vec3 offset = vec3(u_planetMode.y * 1.7, u_planetMode.y * 0.9, u_planetMode.y * 2.3);
		vec3 sunward = normalize(Lm - cloudAt * dot(Lm, cloudAt));
		float billows = 0.0;
		float nearRelief = 1.0;
		if (close > 0.001)
		{
			float grain = PlanetFbmN(n * 170.0 + offset, 4);
			surface.rgb *= mix(1.0, 0.78 + 0.44 * grain, close * (1.0 - sea));
			// Its edges sharp, a cloud's
#ifdef PLANET_BEHIND
			float wisps = PlanetFbmN(cloudAt * 24.0 + offset * 3.0, 4);
			if (u_planetBehind.w > 0.001)
			{
				wisps = mix(wisps, wisps * 0.7 + PlanetFbmN(cloudAt * 70.0 + offset, 2) * 0.3, u_planetBehind.w);
			}
#else
			float wisps = PlanetFbmN(cloudAt * 24.0 + offset * 3.0, 4) * 0.7 + PlanetFbmN(cloudAt * 70.0 + offset, 2) * 0.3;
#endif
			float broken = clamp(surface.w + (wisps - 0.5) * 0.9 * (1.0 - abs(surface.w * 2.0 - 1.0) * 0.5), 0.0, 1.0);
			// Thin and streaked where it is not deep, the ground showing through it
			float streaks = PlanetFbmN(cloudAt * vec3(34.0, 90.0, 34.0) + offset * 1.3 + vec3_splat(wisps * 3.0), 4);
			surface.w = mix(surface.w, smoothstep(0.12, 1.0, broken) * mix(0.45 + 0.75 * streaks, 1.0, smoothstep(0.7, 1.0, broken)), close);
			// Nearer still
			float cloudFoot = length(fwidth(n));
			float nearK = 1.0 - smoothstep(0.1, 0.45, 260.0 * cloudFoot);
			if (nearK > 0.001 && surface.w > 0.01)
			{
				float cells = PlanetFbmN(cloudAt * 260.0 + offset, cloudFoot < 0.0002 ? 5 : 3);
				float cellSun = PlanetFbmN(normalize(cloudAt + sunward * 0.0011) * 260.0 + offset, 3);
				// In some parts close together, in others scattered
				float flock = PlanetFbmN(cloudAt * 38.0 + offset * 1.7, 3);
				surface.w = mix(surface.w, surface.w * smoothstep(0.22, 0.72, cells * 0.75 + flock * 0.75 - 0.25 + (surface.w - 0.6) * 0.2), nearK);
				nearRelief = mix(1.0, clamp(0.86 - (cellSun - cells) * 2.2 + (cells - 0.5) * 0.7, 0.5, 1.2), nearK);
			}
#ifdef PLANET_BEHIND
			float heaped = u_planetBehind.w;
#else
			float heaped = 1.0;
#endif
			// Its tops heaped into billows, each lit on its side towards the star and dark in its own lee
			if (heaped > 0.001)
			{
				vec3 puffSunAt = normalize(cloudAt + sunward * 0.005);
				float puff = PlanetFbmN(cloudAt * 55.0 + offset * 2.0, 3);
				float puffSun = PlanetFbmN(puffSunAt * 55.0 + offset * 2.0, 3);
				billows = clamp((puffSun - puff) * 0.8, -0.12, 0.12) * close * heaped * smoothstep(0.1, 0.6, surface.w);
			}
			float rough = PlanetFbmN(n * 240.0 + offset * 0.5, 3) - 0.5;
			bumped = normalize(bumped + (t1 * rough - t2 * rough * 0.6) * 0.12 * close * (1.0 - sea));
		}
		{
			// Its thicker heart standing higher than its thin edge
			float towards = Baked(s_planetDetail, normalize(cloudAt + sunward * 0.006)).z;
			cloudRelief = mix(clamp(1.0 - (towards - surface.w) * 1.4 + billows, 0.45, 1.3), 1.0, nearRelief < 1.0 || nearRelief > 1.0 ? 0.6 : 0.0) * nearRelief;
			// No heart to what is all edge
			cloudRelief = mix(1.0, cloudRelief, smoothstep(0.25, 0.75, surface.w));
			// The shadow, on the ground under the line to the star through the layer
			float sunUp = max(dot(Lm, m), 0.12);
			vec3 shadowAt = normalize(m + (Lm - m * dot(Lm, m)) * kCloudHigh / sunUp);
			float over = Baked(s_planetDetail, shadowAt).z;
			cloudShadow = 1.0 - 0.65 * smoothstep(0.15, 0.7, over) * (1.0 - surface.w);
		}
	}
	else
	{
		// Cratered as far as it has no air to speak of to wear them away
		float craters = u_planetD.w > 0.5 ? 0.0 : 1.0 - smoothstep(0.02, 0.15, u_planetE.w);
		surface = PlanetAlbedo(n, u_planetA, u_planetB, u_planetC, u_planetD, u_planetMode.y, u_planetMode.z * 0.03, craters, sea);
		// The lie of the land in the light
		bumped = PlanetBump(n, u_planetA, u_planetD, u_planetMode.y, 1.0, craters);
	}
	// Closer still
	if (sea < 0.99)
	{
		float footprint = length(fwidth(n));
		vec3 k = vec3(1.0 - smoothstep(0.15, 0.5, 600.0 * footprint), 1.0 - smoothstep(0.15, 0.5, 2400.0 * footprint), 1.0 - smoothstep(0.15, 0.5, 9000.0 * footprint));
		if (k.x > 0.001)
		{
			vec3 shift = vec3(u_planetMode.y * 3.1, u_planetMode.y * 1.3, u_planetMode.y * 2.7);
			vec3 a1 = normalize(cross(n, abs(n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
			vec3 a2 = cross(n, a1);
			float apart = 0.2 / (k.z > 0.01 ? 9000.0 : k.y > 0.01 ? 2400.0 : 600.0);
			float rugged = smoothstep(0.4, 0.72, PlanetFbmN(n * 45.0 + shift, 3));
			float h0 = PlanetRelief(n + shift, k, rugged);
			float hx = PlanetRelief(n + a1 * apart + shift, k, rugged);
			float hy = PlanetRelief(n + a2 * apart + shift, k, rugged);
			vec2 slope = vec2(hx - h0, hy - h0) / apart;
			float land = 1.0 - sea;
			bumped = normalize(bumped - (a1 * slope.x + a2 * slope.y) * 0.0011 * land * mix(0.45, 1.0, rugged));
			// The crests paler, the low ground darker, as on any land seen from high up
			surface.rgb *= mix(1.0, 0.84 + 0.28 * clamp(h0 / max(0.55 * k.x + 0.2 * k.y + 0.07 * k.z, 0.05), 0.0, 1.0), land * k.x * 0.7);
			// The high ground a shade paler and greyer
			surface.rgb = mix(surface.rgb, vec3_splat(dot(surface.rgb, vec3(0.3, 0.5, 0.2))) * 1.1, rugged * 0.25 * land * k.x);
		}
	}
	vec4 weather = WeatherOver(n);
	surface.w = max(surface.w, weather.a);
	vec3 cloudColour = mix(u_planetD.rgb, weather.rgb, weather.a);
	// The place being come down to, the colour the land round it is from up there (u_planetSite)
	float siteNear = 0.0;
	vec2 siteCloud = vec2_splat(0.0);
#ifdef PLANET_BEHIND
	// The world's cloud giving way to the site's own weather towards the place, clump by clump
	if (u_planetSite.w > 0.0 && u_planetFar[3].w > u_planetFar[6].w)
	{
		float round = smoothstep(u_planetFar[6].w, u_planetFar[3].w, dot(n, u_planetSite.xyz));
		if (round > 0.001)
		{
			float clumps = PlanetFbmN(n * 14.0 + vec3_splat(u_planetMode.y * 5.1), 4);
			float given = smoothstep(clumps - 0.2, clumps + 0.2, round * 1.4 - 0.2);
			siteCloud = u_planetFar[5].w < 0.999 && given > 0.001 ? SiteCloud(v_worldPos) : vec2_splat(0.0);
			siteCloud.x *= given * (1.0 - u_planetFar[5].w);
			surface.w = surface.w * (1.0 - given) + siteCloud.x;
		}
	}
#endif
	if (u_planetSite.w > 0.0 && u_planetSite.w > u_planetSiteColor.w)
	{
		siteNear = smoothstep(u_planetSiteColor.w, u_planetSite.w, dot(n, u_planetSite.xyz));
#ifdef PLANET_BEHIND
		siteNear *= clamp(u_planetBehindFog.w, 0.0, 1.0);
#endif
		// Its craters, its grain and its lie kept, only in the land's colour
		vec3 usual = max((u_planetA.rgb + u_planetB.rgb) * 0.5, vec3_splat(0.02));
		float wantLuma = dot(u_planetSiteColor.rgb, vec3(0.2126, 0.7152, 0.0722));
		float usualLuma = max(dot(usual, vec3(0.2126, 0.7152, 0.0722)), 0.01);
		vec3 tinted = surface.rgb * clamp(wantLuma / usualLuma, 0.7, 1.3);
		// Its land only
		surface.rgb = mix(surface.rgb, tinted, siteNear * (1.0 - sea));
		cloudShadow = mix(cloudShadow, 1.0, siteNear);
	}
	vec3 L = normalize(u_planetLight.xyz);
	float facing = dot(N, L);
	// A soft edge between day and night
	float lit = smoothstep(-0.1, 0.3, facing);
	// On a map its day falls off towards the edge of the light
	float map = u_planetLightColor.w > 0.5 ? 0.0 : 1.0;
	float fall = mix(1.0, 0.3 + 0.7 * sqrt(clamp(facing, 0.0, 1.0)), map);
	lit *= fall;
	// Its rings' shadow across it
	if (u_planetRingSize.y > 0.0)
	{
		vec3 pole = normalize(u_planetRingPole.xyz);
		vec3 here = normalize(N);
		float towards = dot(L, pole);
		float t = abs(towards) > 1.0e-4 ? -dot(here, pole) / towards : -1.0;
		if (t > 0.0)
		{
			float r = length(here + L * t);
			float across = (r - u_planetRingSize.x) / max(u_planetRingSize.y - u_planetRingSize.x, 1.0e-3);
			if (across > 0.0 && across < 1.0)
			{
				lit *= 1.0 - 0.88 * PlanetRingThick(across, u_planetRingSize.z, fwidth(across));
			}
		}
	}
	vec3 bumpedN = normalize(N + (bumped - n));
	// The lower its sun the longer the shade of its mountains
	float low = 1.0 - smoothstep(0.05, 0.55, facing);
	float relief = clamp(1.0 + (dot(bumpedN, L) - facing) * mix(2.0, 5.5, low), mix(0.5, 0.22, low), mix(1.45, 2.0, low));
	vec3 albedo = mix(surface.rgb * relief * cloudShadow, cloudColour * cloudRelief, surface.w);
	vec3 light = u_planetLightColor.rgb * u_planetLight.w;
	// A little light on the night side
	float litCloud = smoothstep(-0.2, 0.25, facing) * fall;
	// Red in the last of its day, as far as it has air
	float dusk = (1.0 - smoothstep(-0.02, 0.3, facing)) * clamp(u_planetE.w * 1.6, 0.0, 1.0) * (1.0 - siteNear);
	vec3 low_ = mix(vec3_splat(1.0), vec3(1.25, 0.62, 0.34), dusk);
	vec3 colour = albedo * (mix(lit, litCloud, surface.w) * light * low_ + vec3_splat(0.05));
	// The air over the day side, a thin blue veil over all of it and thicker towards its edge
	colour = mix(colour, u_planetE.rgb * light * 0.4, clamp(u_planetE.w, 0.0, 1.0) * 0.13 * lit * (1.0 - siteNear));
	colour = mix(colour, u_planetE.rgb * light * 0.55, clamp(u_planetE.w, 0.0, 1.0) * pow(1.0 - max(dot(N, V), 0.0), 2.0) * 0.35 * lit * (1.0 - siteNear));
	// A stormy world's storms flickering with lightning, seen from space on its night side
	float storms = clamp(-u_planetD.w, 0.0, 1.0);
	if (storms > 0.6 && surface.w > 0.4 && u_planetE.w > 0.015)
	{
		float seconds = u_planetMode.z * 50.0; // The cloud drift is the clock times 0.02
		float flash = 0.0;
		for (int k = 0; k < 6; ++k)
		{
			float fk = float(k);
			float t = seconds * 0.7 + fk * 0.618;
			float slot = floor(t);
			float phase = fract(t);
			vec3 at = normalize(vec3(PlanetHash(vec3(slot, fk, 1.3)), PlanetHash(vec3(slot, fk, 7.9)), PlanetHash(vec3(slot, fk, 4.1))) * 2.0 - 1.0);
			float on = step(PlanetHash(vec3(slot, fk, 2.7)), 0.55 * storms);
			float pulse = exp(-phase * 9.0) * (0.65 + 0.35 * sin(phase * 90.0 + fk));
			flash += on * pulse * exp(-(1.0 - dot(n, at)) * 900.0);
		}
		float cloudy = smoothstep(0.35, 0.75, PlanetFbm(n * 40.0 + vec3_splat(u_planetMode.y)) + surface.w * 0.3);
		colour += vec3(0.7, 0.75, 1.0) * flash * cloudy * smoothstep(0.4, 0.8, surface.w) * (1.0 - lit) * 1.2;
	}
	// The lights of where people live
	float townNight = (1.0 - smoothstep(-0.12, 0.08, facing)) * (1.0 - 0.75 * surface.w) * (1.0 - siteNear);
	float townGrain = step(0.72, PlanetHash(floor(n * 900.0))) * 0.8;
	float towns = 0.0;
	LOOP
	for (int k = 0; k < 4; ++k)
	{
		vec3 off = n - u_planetTowns[k].xyz;
		float apart = dot(off, off);
		towns += (exp(-apart * 26000.0) * 1.4 + exp(-apart * 3600.0) * townGrain + 0.08 / (1.0 + apart * 9000.0) * step(apart, 0.004)) * u_planetTowns[k].w;
	}
	colour += vec3(1.0, 0.72, 0.4) * towns * townNight;
	// The sun off open water
	float mirror = max(dot(reflect(-L, N), V), 0.0);
	float open = sea * (1.0 - surface.w) * step(0.0, facing);
	// Smooth water and ruffled, by where the wind is
	float ruffled = open > 0.001 && mirror > 0.6 ? PlanetFbmN(n * 24.0 + vec3_splat(u_planetMode.y), 3) : 0.5;
	float glint = (pow(mirror, mix(620.0, 180.0, ruffled)) * 3.4 + pow(mirror, mix(70.0, 26.0, ruffled)) * 0.75 * (0.5 + ruffled) + pow(mirror, 8.0) * 0.07) * open;
	colour += u_planetE.rgb * light * lit * open * pow(1.0 - max(dot(N, V), 0.0), 4.0) * 0.35;
	colour += light * glint * mix(0.6, 0.25, map);
	// The air at the edge, on the lit side and a little past it
	float edge = pow(1.0 - max(dot(N, V), 0.0), 3.0);
	vec3 rimAir = mix(u_planetE.rgb, vec3(1.0, 0.46, 0.17) * max(max(u_planetE.r, u_planetE.g), u_planetE.b), 0.8 * exp(-(facing + 0.02) * (facing + 0.02) / 0.022) * clamp(u_planetE.w * 1.4, 0.0, 1.0));
	colour += rimAir * u_planetE.w * edge * (smoothstep(-0.3, 0.3, facing) + 0.02) * light * 0.9 * (1.0 - siteNear);
#ifdef PLANET_BEHIND
	float siteAmount = clamp(u_planetBehindFog.w, 0.0, 1.0) * max(siteNear, clamp(u_planetBehind.z, 0.0, 1.0));
	vec4 behind = RoundSite(v_worldPos, L, siteAmount);
	// The rest of the world, past the land round the site, and what is left of its cloud
	colour = mix(colour, u_planetFar[2].rgb / max(u_planetEye.w, 1e-4), behind.w * clamp(u_planetBehindFog.w, 0.0, 1.0));
	colour = mix(colour, behind.rgb / max(u_planetEye.w, 1e-4), siteAmount * (1.0 - surface.w * (1.0 - clamp(u_planetBehind.z, 0.0, 1.0))));
	colour = mix(colour, u_planetFar[6].rgb / max(u_planetEye.w, 1e-4), siteCloud.x * siteCloud.y * siteAmount);
#endif
	gl_FragColor = vec4(Develop(colour), 1.0);
}
