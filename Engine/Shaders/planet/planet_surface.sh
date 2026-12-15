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

// Ridges: sharp crests where the noise crosses its middle
float PlanetRidges(vec3 p)
{
	float value = 0.0;
	float amount = 0.5;
	for (int octave = 0; octave < 4; ++octave)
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

float PlanetRelief(vec3 n, vec4 a, float seed, float craters)
{
	vec3 offset = vec3(seed * 1.7, seed * 0.9, seed * 2.3);
	float continents = PlanetContinents(n, offset);
	float shore = 0.5 + (a.w - 0.5) * 0.36;
	float land = a.w > 0.001 ? smoothstep(shore - 0.01, shore + 0.06, continents) : 1.0;
	float ridges = PlanetRidges(n * 6.0 + offset * 0.5);
	float height = land * (0.35 * continents + 0.65 * ridges * smoothstep(0.35, 0.75, continents + 0.2));
	// The large craters only, for the light
	if (craters > 0.0)
	{
		height = height * (1.0 - craters * 0.5) + PlanetCraterCells(n * 4.0 + vec3_splat(seed), seed).x * craters * 0.5;
	}
	return height;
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
	const float e = 0.005;
	float h0 = PlanetRelief(n, a, seed, craters);
	float h1 = PlanetRelief(normalize(n + t1 * e), a, seed, craters);
	float h2 = PlanetRelief(normalize(n + t2 * e), a, seed, craters);
	return normalize(n - (t1 * (h1 - h0) + t2 * (h2 - h0)) * (strength / e) * 0.02);
}

// The colour of the ground or sea under the cloud (rgb), and how much cloud is over it (w)
vec4 PlanetAlbedo(vec3 n, vec4 a, vec4 b, vec4 c, vec4 d, float seed, float drift, float craters, out float sea)
{
	vec3 offset = vec3(seed * 1.7, seed * 0.9, seed * 2.3);
	sea = 0.0;
	if (d.w > 0.5)
	{
		// A gas giant
		vec3 flow = vec3(n.x * 3.0, n.y * 11.0, n.z * 3.0) + offset;
		float turbulence = PlanetFbmN(flow, 6);
		float eddies = PlanetFbmN(flow * 3.0 + vec3_splat(turbulence * 2.0), 4);
		float band = sin(n.y * 17.0 + turbulence * 7.0 + eddies * 1.5 + seed) * 0.5 + 0.5;
		float fine = sin(n.y * 61.0 + turbulence * 13.0 + eddies * 4.0) * 0.5 + 0.5;
		vec3 colour = mix(a.rgb, b.rgb, band);
		colour = mix(colour, colour * 1.18, fine * 0.35);
		colour *= 0.92 + 0.16 * eddies;
		float storm = smoothstep(0.74, 0.82, PlanetFbmN(n * 5.0 + offset * 2.0, 5));
		colour = mix(colour, b.rgb * 0.7 + vec3(0.1, 0.05, 0.03), storm * 0.6);
		return vec4(colour, 0.0);
	}
	float continents = PlanetContinents(n, offset);
	float detail = PlanetFbmN(n * 8.5 + offset * 1.3, 6);
	float shore = 0.5 + (a.w - 0.5) * 0.36;
	float land = a.w > 0.001 ? smoothstep(shore - 0.004, shore + 0.004, continents) : 1.0;
	vec3 ground = mix(a.rgb, b.rgb, smoothstep(0.3, 0.7, detail));
	// Highlands lighter, lowlands by the coast darker and a little greener-brown
	float height = smoothstep(shore, shore + 0.3, continents);
	ground = mix(ground * 0.85, ground * 1.12, height);
	ground *= 0.84 + 0.32 * PlanetFbmN(n * 40.0 + offset, 4);
	if (craters > 0.0)
	{
		// Dark old plains in the low ground, the craters' floors shaded and their rims and fresh rays bright
		vec2 crater = PlanetCraters(n, seed);
		float maria = smoothstep(0.42, 0.36, PlanetFbmN(n * 1.6 + offset * 0.4, 5));
		ground *= 1.0 - maria * 0.35 * craters;
		ground *= 1.0 + clamp(crater.x, -0.8, 0.6) * 0.35 * craters;
		ground = mix(ground, ground * 1.6 + vec3_splat(0.08), crater.y * 0.5 * craters);
	}
	vec3 water = c.rgb * (0.6 + 0.5 * smoothstep(shore - 0.16, shore, continents));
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
		float banks = PlanetFbmN(m * 3.4 + offset * 3.1 + swirl * 0.8, 6);
		float zonal = PlanetFbmN(vec3(m.x * 2.6, m.y * 9.0, m.z * 2.6) + offset * 1.3 + swirl * 0.5, 5);
		// The equator's belt in clumps
		float clumps = PlanetFbmN(m * 9.0 + offset * 2.3, 4);
		float field = mix(mix(banks, zonal, 0.3 + 0.45 * track), clumps, equator * 0.7);
		float bias = equator * 0.13 + track * (0.12 + storms * 0.08) + polar * 0.05 - subtropic * 0.22;
		float cover = 0.72 - c.w * 0.42;
		cloud = smoothstep(cover - 0.1, cover + 0.16, field + bias);
		// The great storms
		for (int k = 0; k < 6; ++k)
		{
			float fk = float(k);
			if (PlanetHash(vec3(seed * 0.37, fk * 3.1, 7.7)) > 0.1 + storms * 0.65)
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
