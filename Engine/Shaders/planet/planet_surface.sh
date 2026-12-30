// A planet's surface from space, from a point on it

float PlanetHash(vec3 p)
{
	// A hash without sin, steady at the large coordinates the fine octaves reach
	p = fract(p * 0.1031);
	p += dot(p, p.zyx + 31.32);
	return fract((p.x + p.y) * p.z);
}

// A direction at a corner of the lattice, from its hash
vec3 PlanetGradient(vec3 i)
{
	float a = PlanetHash(i) * 6.2831853;
	float z = PlanetHash(i + vec3(17.3, 5.1, 9.7)) * 2.0 - 1.0;
	float r = sqrt(max(1.0 - z * z, 0.0));
	return vec3(r * cos(a), r * sin(a), z);
}

// Gradient noise, 0 to 1 about a middle of a half
float PlanetNoise(vec3 p)
{
	vec3 i = floor(p);
	vec3 f = fract(p);
	vec3 u = f * f * f * (f * (f * 6.0 - vec3_splat(15.0)) + vec3_splat(10.0));
	float a = dot(PlanetGradient(i), f);
	float b = dot(PlanetGradient(i + vec3(1.0, 0.0, 0.0)), f - vec3(1.0, 0.0, 0.0));
	float c = dot(PlanetGradient(i + vec3(0.0, 1.0, 0.0)), f - vec3(0.0, 1.0, 0.0));
	float d = dot(PlanetGradient(i + vec3(1.0, 1.0, 0.0)), f - vec3(1.0, 1.0, 0.0));
	float e = dot(PlanetGradient(i + vec3(0.0, 0.0, 1.0)), f - vec3(0.0, 0.0, 1.0));
	float g = dot(PlanetGradient(i + vec3(1.0, 0.0, 1.0)), f - vec3(1.0, 0.0, 1.0));
	float h = dot(PlanetGradient(i + vec3(0.0, 1.0, 1.0)), f - vec3(0.0, 1.0, 1.0));
	float k = dot(PlanetGradient(i + vec3(1.0, 1.0, 1.0)), f - vec3(1.0, 1.0, 1.0));
	float n = mix(mix(mix(a, b, u.x), mix(c, d, u.x), u.y), mix(mix(e, g, u.x), mix(h, k, u.x), u.y), u.z);
	return clamp(0.5 + n * 1.1, 0.0, 1.0);
}

// Each octave turned and scaled from the last
vec3 PlanetNext(vec3 p)
{
	return vec3(1.60 * p.y + 1.20 * p.z, -1.60 * p.x + 0.72 * p.y - 0.96 * p.z, -1.20 * p.x - 0.96 * p.y + 1.28 * p.z) +
	       vec3(1.7, 9.2, 3.1);
}

float PlanetFbmN(vec3 p, int octaves)
{
	float value = 0.0;
	float amount = 0.5;
	float total = 0.0;
	LOOP
	for (int octave = 0; octave < 8; ++octave)
	{
		if (octave >= octaves)
		{
			break;
		}
		value += amount * PlanetNoise(p);
		total += amount;
		p = PlanetNext(p);
		amount *= 0.5;
	}
	return value / total;
}

// Closer than a world's maps hold, the lie of its land at three sizes
float PlanetRelief(vec3 p, vec3 k, float rugged)
{
	float h = 0.0;
	if (k.x > 0.0)
	{
		float r = PlanetFbmN(p * 600.0, 3);
		h += k.x * 0.55 * mix(r * 0.5, 1.0 - abs(r * 2.0 - 1.0), rugged);
	}
	if (k.y > 0.0)
	{
		h += k.y * 0.2 * mix(0.35, 1.0, rugged) * PlanetFbmN(p * 2400.0 + vec3_splat(5.3), 2);
	}
	if (k.z > 0.0)
	{
		h += k.z * 0.07 * mix(0.3, 1.0, rugged) * PlanetFbmN(p * 9000.0 + vec3_splat(9.1), 2);
	}
	return h;
}

float PlanetFbm(vec3 p)
{
	return PlanetFbmN(p, 5);
}

// How finely its land is worked out, the maps of it finer than what is drawn as it is seen
#ifdef PLANET_FINE
#define PLANET_RIDGES 6
#define PLANET_STEP 0.0032
#else
#define PLANET_RIDGES 4
#define PLANET_STEP 0.005
#endif

// Ridges: sharp crests where the noise crosses its middle
float PlanetRidges(vec3 p)
{
	float value = 0.0;
	float amount = 0.5;
	LOOP
	for (int octave = 0; octave < PLANET_RIDGES; ++octave)
	{
		// The crest rounded off a little (a soft abs)
		float x = PlanetNoise(p) * 2.0 - 1.0;
		float r = 1.0 - sqrt(x * x + 0.03);
		value += amount * r * r;
		p = PlanetNext(p);
		amount *= 0.5;
	}
	return value / 0.9375;
}

// Craters on a body with no air to wear them down
vec2 PlanetCraterCells(vec3 p, float seed)
{
	vec3 cell = floor(p);
	vec3 f = fract(p);
	vec3 toward = step(vec3_splat(0.5), f) * 2.0 - vec3_splat(1.0);
	float height = 0.0;
	float fresh = 0.0;
	for (int k = 0; k < 8; ++k)
	{
		vec3 o = vec3(float(k / 4), float((k / 2) - (k / 4) * 2), float(k - (k / 2) * 2));
		vec3 c = cell + o * toward;
		if (PlanetHash(c + vec3_splat(seed)) > 0.5)
		{
			continue;
		}
		vec3 centre = c + vec3(0.2, 0.2, 0.2) + 0.6 * vec3(PlanetHash(c + vec3(1.3, seed, 2.9)), PlanetHash(c + vec3(7.1, 0.4, seed)), PlanetHash(c + vec3(seed, 3.7, 5.3)));
		float radius = 0.18 + 0.22 * PlanetHash(c + vec3(5.5, 5.5, seed));
		float d = length(p - centre) / radius;
		float bowl = d < 1.0 ? -(1.0 - d * d) * 0.8 : 0.0;
		float rim = exp(-(d - 1.0) * (d - 1.0) * 30.0) * 0.45;
		height += bowl + rim;
		float young = step(0.8, PlanetHash(c + vec3(9.9, seed, 9.9)));
		fresh += young * exp(-max(d - 0.9, 0.0) * 2.5) * step(d, 2.4);
	}
	return vec2(height, min(fresh, 1.0));
}

vec2 PlanetCraters(vec3 n, float seed)
{
	vec2 large = PlanetCraterCells(n * 4.0 + vec3_splat(seed), seed);
	vec2 small = PlanetCraterCells(n * 13.0 + vec3(seed * 2.0, 1.7, 3.1), seed + 7.0);
	return vec2(large.x + small.x * 0.45, max(large.y, small.y * 0.7));
}

// How high the ground is, 0 at the sea to about 1 on the tallest ranges
float PlanetContinents(vec3 n, vec3 offset)
{
	vec3 warp = vec3(PlanetFbmN(n * 1.7 + offset + vec3(5.2, 1.3, 7.7), 4), PlanetFbmN(n * 1.7 + offset + vec3(1.1, 8.3, 2.8), 4),
	                 PlanetFbmN(n * 1.7 + offset + vec3(9.4, 4.6, 0.3), 4));
	return PlanetFbmN(n * 2.1 + offset + (warp - vec3_splat(0.5)) * 0.9, 7);
}

// Its coast broken into bays and islands, no further than a landing place keeps from the sea (PlanetLand)
float PlanetCoast(vec3 n, vec3 offset, float continents)
{
#ifdef PLANET_FINE
	return continents + (PlanetFbmN(n * 21.0 + offset * 1.9, 6) - 0.5) * 0.05;
#else
	return continents;
#endif
}

// Its mountains, in long chains with bare country between
float PlanetRanges(vec3 n, vec3 offset)
{
	float belt = 1.0 - abs(PlanetFbmN(n * 1.9 + offset * 0.7 + vec3_splat(3.3), 3) * 2.0 - 1.0);
	return smoothstep(0.62, 0.95, belt);
}

float PlanetRelief(vec3 n, vec4 a, float seed, float craters)
{
	vec3 offset = vec3(seed * 1.7, seed * 0.9, seed * 2.3);
	float continents = PlanetCoast(n, offset, PlanetContinents(n, offset));
	float shore = 0.5 + (a.w - 0.5) * 0.36;
	float land = a.w > 0.001 ? smoothstep(shore - 0.01, shore + 0.06, continents) : 1.0;
	float ridges = PlanetRidges(n * 6.0 + offset * 0.5);
	float height = land * (0.35 * continents + 0.65 * ridges * smoothstep(0.35, 0.75, continents + 0.2) * (0.35 + 1.1 * PlanetRanges(n, offset)));
	// The large craters only, for the light
	if (craters > 0.0)
	{
		height = height * (1.0 - craters * 0.5) + PlanetCraterCells(n * 4.0 + vec3_splat(seed), seed).x * craters * 0.5;
	}
	return height;
}

// Along the ground round the poles, the way its maps lie
vec3 PlanetEast(vec3 n)
{
	return normalize(cross(n, vec3(0.0, 1.0, 0.0)) + vec3(1.0e-5, 0.0, 0.0));
}

// The normal turned by the lie of the ground, for the light to show its relief
vec3 PlanetBump(vec3 n, vec4 a, vec4 d, float seed, float strength, float craters)
{
	if (d.w > 0.5 || strength <= 0.0)
	{
		return n;
	}
	vec3 t1 = normalize(cross(n, abs(n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 t2 = cross(n, t1);
	const float e = PLANET_STEP;
	float h0 = PlanetRelief(n, a, seed, craters);
	float h1 = PlanetRelief(normalize(n + t1 * e), a, seed, craters);
	float h2 = PlanetRelief(normalize(n + t2 * e), a, seed, craters);
	return normalize(n - (t1 * (h1 - h0) + t2 * (h2 - h0)) * (strength / e) * 0.02);
}

// How much there is in a ring at a place across it, 0 its inner edge; `apart` how much of it a pixel covers
float PlanetRingThick(float t, float seed, float apart)
{
	float broad = PlanetNoise(vec3(t * 7.0, seed, 0.5));
	float middling = mix(PlanetNoise(vec3(t * 41.0, seed, 3.5)), 0.5, smoothstep(0.3, 1.2, apart * 41.0));
	float fine = mix(PlanetNoise(vec3(t * 170.0, seed, 7.5)), 0.5, smoothstep(0.3, 1.2, apart * 170.0));
	float thick = 0.12 + 0.75 * smoothstep(0.3, 0.62, broad * 0.6 + middling * 0.4) + (middling - 0.5) * 0.35 + (fine - 0.5) * 0.35;
	// Thin inside, and two gaps swept clear in it
	thick *= mix(0.3, 1.0, smoothstep(0.05, 0.3, t));
	float gap = 0.58 + 0.16 * PlanetHash(vec3(seed, 2.0, 5.0));
	thick *= 1.0 - 0.95 * (1.0 - smoothstep(0.016, 0.016 + 0.006 + apart, abs(t - gap)));
	thick *= 1.0 - 0.85 * (1.0 - smoothstep(0.004, 0.004 + 0.003 + apart, abs(t - 0.91)));
	return clamp(thick, 0.0, 1.0) * smoothstep(0.0, 0.03, t) * smoothstep(1.0, 0.985, t);
}

// The colour of the ground or sea under the cloud (rgb), and how much cloud is over it (w)
vec4 PlanetAlbedo(vec3 n, vec4 a, vec4 b, vec4 c, vec4 d, float seed, float drift, float craters, out float sea)
{
	vec3 offset = vec3(seed * 1.7, seed * 0.9, seed * 2.3);
	sea = 0.0;
	if (d.w > 0.5)
	{
		// A gas giant: its winds run in belts, each torn into the next along its edges
		float shear = PlanetFbmN(vec3(n.x * 3.4, n.y * 13.0, n.z * 3.4) + offset, 5) - 0.5;
		vec3 torn = vec3(n.x * 9.0, n.y * 34.0, n.z * 9.0) + offset * 1.7 + vec3(shear * 4.0, shear * 1.5, -shear * 4.0);
		float curls = PlanetFbmN(torn, 5) - 0.5;
		float lat = n.y + shear * 0.075 + curls * 0.022;
		// Its great storms, long along the belts, which part round them
		float spot = 0.0;
		float whirl = 0.0;
		float pale = 0.0;
		LOOP
		for (int k = 0; k < 5; ++k)
		{
			float fk = float(k);
			if (k > 0 && PlanetHash(vec3(seed * 0.71, fk, 3.3)) > 0.6)
			{
				continue;
			}
			float cy = (PlanetHash(vec3(fk * 2.3, seed * 0.13, 8.8)) * 0.35 + 0.2) * (PlanetHash(vec3(seed, fk, 6.1)) < 0.6 ? -1.0 : 1.0);
			float lon = PlanetHash(vec3(fk * 1.9, seed * 0.17, 4.4)) * 6.2831853;
			float wide = k == 0 ? mix(0.13, 0.24, PlanetHash(vec3(seed, 1.1, 2.2))) : mix(0.025, 0.06, PlanetHash(vec3(seed, fk, 2.2)));
			float turned = atan2(n.z, n.x) - lon;
			turned = (fract(turned / 6.2831853 + 0.5) - 0.5) * 6.2831853;
			vec2 at = vec2(turned * sqrt(max(1.0 - n.y * n.y, 0.0)), n.y - cy) / vec2(wide, wide * 0.52);
			float r = length(at) + curls * 0.35;
			if (r < 3.0)
			{
				lat += (n.y - cy) * 0.55 * exp(-r * r * 0.7);
				float inside = 1.0 - smoothstep(0.75, 1.05, r);
				float wound = atan2(at.y, at.x) + 5.0 * r;
				whirl = max(whirl, inside * (0.5 + 0.5 * sin(wound * 2.0 + r * 9.0 + curls * 7.0)));
				pale = max(pale, smoothstep(0.8, 1.05, r) * (1.0 - smoothstep(1.1, 1.6, r)) * (k == 0 ? 0.6 : 0.35));
				spot = max(spot, inside * (k == 0 ? 1.0 : 0.75));
			}
		}
		// Belts of all widths, by how far north they are
		float broad = PlanetNoise(vec3(lat * 6.5, seed * 3.1, 0.5));
		float middling = PlanetNoise(vec3(lat * 17.0, seed * 1.3, 4.5));
		float narrow = PlanetNoise(vec3(lat * 49.0, seed * 0.7, 9.5));
		float band = smoothstep(0.36, 0.64, broad * 0.55 + middling * 0.45);
		vec3 colour = mix(a.rgb, b.rgb, band);
		// Bright zones and dark belts besides
		colour *= mix(0.8, 1.2, smoothstep(0.3, 0.7, middling * 0.6 + narrow * 0.4));
		colour = mix(colour, vec3_splat(dot(colour, vec3(0.3, 0.55, 0.15))) * 1.25, smoothstep(0.6, 0.75, narrow) * 0.4);
		colour *= 1.0 + shear * 0.35 + curls * 0.5;
		// Bluer and greyer towards its poles, their weather in cells and not in belts
		float cap = smoothstep(0.62, 0.95, abs(n.y));
		colour = mix(colour, mix(a.rgb, b.rgb, 0.6) * vec3(0.72, 0.8, 0.92) * (0.75 + 0.6 * PlanetFbmN(n * 14.0 + offset, 4)), cap * 0.7);
		vec3 stormy = mix(b.rgb * vec3(1.1, 0.72, 0.6), a.rgb * 1.05, whirl * 0.45);
		colour = mix(colour, stormy, spot * 0.8);
		colour = mix(colour, a.rgb * 1.15, pale);
		return vec4(max(colour, vec3_splat(0.0)), 0.0);
	}
	float continents = PlanetContinents(n, offset);
	float detail = PlanetFbmN(n * 8.5 + offset * 1.3, 6);
	float shore = 0.5 + (a.w - 0.5) * 0.36;
	float coast = PlanetCoast(n, offset, continents);
	float land = a.w > 0.001 ? smoothstep(shore - 0.004, shore + 0.004, coast) : 1.0;
	// Wet country and dry: the middle and the coasts wet, a belt either side of the middle dry
	float north = abs(n.y);
	float height = smoothstep(shore, shore + 0.3, continents);
	float wetWorld = smoothstep(0.02, 0.3, a.w);
	float dry = PlanetFbmN(n * 2.6 + offset * 1.1 + vec3_splat(6.2), 5);
	dry += wetWorld * (0.2 * exp(-(north - 0.42) * (north - 0.42) / 0.02) - 0.16 * exp(-north * north / 0.02) - 0.08 * smoothstep(0.6, 0.85, north) + 0.14 * (height - 0.35));
	vec3 ground = mix(a.rgb, b.rgb, smoothstep(0.34, 0.66, mix(detail, dry, 0.68)));
	// Highlands lighter, lowlands by the coast darker
	ground = mix(ground * 0.82, ground * 1.14, height);
	// Its ranges bare rock, the valleys between them dark
	float ranges = PlanetRanges(n, offset);
	float ridges = PlanetRidges(n * 6.0 + offset * 0.5);
	float grey = dot(b.rgb, vec3(0.3, 0.5, 0.2));
	ground = mix(ground, mix(b.rgb, vec3_splat(grey), 0.5) * mix(0.6, 1.25, smoothstep(0.2, 0.6, ridges)), ranges * smoothstep(0.12, 0.5, ridges) * 0.7);
	ground *= 0.84 + 0.32 * PlanetFbmN(n * 40.0 + offset, 4);
#ifdef PLANET_FINE
	// Rivers' country: thin dark lines running through the wet lowland
	float veins = 1.0 - abs(PlanetFbmN(n * 13.0 + offset * 2.7 + vec3_splat(detail * 0.8), 5) * 2.0 - 1.0);
	ground *= 1.0 - 0.3 * smoothstep(0.93, 0.99, veins) * wetWorld * (1.0 - height * 0.6);
#endif
	if (craters > 0.0)
	{
		// Dark old plains in the low ground, the craters' floors shaded and their rims and fresh rays bright
		vec2 crater = PlanetCraters(n, seed);
		float maria = smoothstep(0.42, 0.36, PlanetFbmN(n * 1.6 + offset * 0.4, 5));
		ground *= 1.0 - maria * 0.35 * craters;
		ground *= 1.0 + clamp(crater.x, -0.8, 0.6) * 0.35 * craters;
		ground = mix(ground, ground * 1.6 + vec3_splat(0.08), crater.y * 0.5 * craters);
	}
	// Deep water dark, the shelves off its coasts pale
	vec3 water = c.rgb * (0.55 + 0.4 * smoothstep(shore - 0.16, shore, continents));
	float shelf = smoothstep(shore - 0.045, shore - 0.002, coast) * (0.55 + 0.9 * (detail - 0.2));
	water = mix(water, c.rgb * vec3(1.1, 1.5, 1.3) + vec3(0.0, 0.05, 0.05), clamp(shelf, 0.0, 1.0) * 0.6);
	vec3 colour = mix(water, ground, land);
	sea = 1.0 - land;
	// Ice from the poles towards the middle, as far as there is ice
	if (b.w > 0.001)
	{
		float polar = abs(n.y) + (detail - 0.5) * 0.35 + (continents - 0.5) * 0.1;
		float iceLine = 1.0 - b.w * 1.15;
		float ice = smoothstep(iceLine - 0.02, iceLine + 0.02, polar);
		// Not one flat white
		float drifts = PlanetFbmN(n * 15.0 + offset * 0.7, 6);
		vec3 iceColour = mix(vec3(0.66, 0.72, 0.8), vec3(0.93, 0.95, 0.98), smoothstep(0.3, 0.7, drifts));
		// The high ranges white well short of it
		float snow = ranges * smoothstep(0.3, 0.55, ridges) * smoothstep(iceLine - 0.5, iceLine - 0.12, polar) * land;
		ice = max(ice, snow * 0.9);
		colour = mix(colour, iceColour, ice);
		sea *= 1.0 - ice;
	}
	// Cloud as a real world's lies from space (Earth's the pattern)
	float cloud = 0.0;
	if (c.w > 0.001)
	{
		vec3 m = vec3(n.x * cos(drift) - n.z * sin(drift), n.y, n.x * sin(drift) + n.z * cos(drift));
		float storms = clamp(-d.w, 0.0, 1.0);
		// Its belts, by latitude
		float lat = m.y + (PlanetFbmN(m * 1.4 + offset * 0.6, 3) - 0.5) * 0.18;
		float alat = abs(lat);
		float equator = exp(-(lat * lat) / (0.065 * 0.065));
		float subtropic = exp(-((alat - 0.43) * (alat - 0.43)) / (0.12 * 0.12));
		float track = smoothstep(0.5, 0.64, alat) * (1.0 - smoothstep(0.86, 0.96, alat));
		float polar = smoothstep(0.88, 0.97, alat);
		// Its texture
		vec3 swirl = vec3(PlanetFbmN(m * 2.0 + offset * 2.1, 3), PlanetFbmN(m * 2.0 + offset * 1.7, 3), 0.0) - vec3(0.5, 0.5, 0.0);
#ifdef PLANET_FINE
		// Drawn out into long fronts by the winds, and those curled again
		vec3 drawn = vec3(PlanetFbmN(m * 4.6 + offset * 1.9 + swirl * 2.2, 4), PlanetFbmN(m * 4.6 + offset * 0.8 - swirl * 2.2, 4), PlanetFbmN(m * 4.6 + offset * 2.6 + swirl.yxz * 2.2, 4)) - vec3_splat(0.5);
		float banks = PlanetFbmN(m * 3.4 + offset * 3.1 + swirl * 1.3 + drawn * 1.5, 7);
#else
		float banks = PlanetFbmN(m * 3.4 + offset * 3.1 + swirl * 0.8, 6);
#endif
		float zonal = PlanetFbmN(vec3(m.x * 2.6, m.y * 9.0, m.z * 2.6) + offset * 1.3 + swirl * 0.5, 5);
		// The equator's belt in clumps
		float clumps = PlanetFbmN(m * 9.0 + offset * 2.3, 4);
		float field = mix(mix(banks, zonal, 0.3 + 0.45 * track), clumps, equator * 0.7);
		float bias = equator * 0.13 + track * (0.12 + storms * 0.08) + polar * 0.05 - subtropic * 0.22;
		float cover = 0.72 - c.w * 0.42;
		cloud = smoothstep(cover - 0.1, cover + 0.16, field + bias);
		// The great storms
		LOOP
		for (int k = 0; k < 6; ++k)
		{
			float fk = float(k);
			if (PlanetHash(vec3(seed * 0.37, fk * 3.1, 7.7)) > 0.12 + 0.35 * c.w + storms * 0.5)
			{
				continue;
			}
			float north = PlanetHash(vec3(seed, fk, 5.9)) < 0.5 ? -1.0 : 1.0;
			float cy = mix(0.2, 0.7, PlanetHash(vec3(fk, seed, 2.3))) * north;
			float cl = sqrt(1.0 - cy * cy);
			float lon = PlanetHash(vec3(fk * 1.7, seed * 0.11, 9.1)) * 6.2831853;
			vec3 centre = vec3(cl * cos(lon), cy, cl * sin(lon));
			float radius = mix(0.07, 0.15, PlanetHash(vec3(seed, fk, 11.3))) * mix(0.85, 1.3, storms);
			float along = dot(m, centre);
			if (along < cos(radius * 2.4))
			{
				continue;
			}
			float r = acos(clamp(along, -1.0, 1.0)) / radius;
			vec3 t1 = normalize(cross(vec3(0.0, 1.0, 0.0), centre));
			vec3 t2 = cross(centre, t1);
			vec3 rel = m - centre * along;
			float theta = atan2(dot(rel, t2), dot(rel, t1));
			// Two arms on a logarithmic spiral, broken up by the cloud's own grain
			float spiral = sin(2.0 * theta * north + 4.0 * log(max(r, 0.04)) + (PlanetFbmN(m * 16.0 + offset, 3) - 0.5) * 2.4);
			float arms = smoothstep(-0.3, 0.6, spiral) * (1.0 - smoothstep(0.55, 2.3, r));
			float core = 1.0 - smoothstep(0.2, 0.75, r);
			float eye = mix(1.0, smoothstep(0.05, 0.13, r), smoothstep(0.4, 0.8, storms));
			cloud = max(cloud, max(arms * 0.92, core) * eye);
		}
	}
	return vec4(colour, cloud);
}
