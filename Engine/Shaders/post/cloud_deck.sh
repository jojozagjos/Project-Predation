#ifndef CLOUD_DECK_SH
#define CLOUD_DECK_SH

// The cloud deck: drawn by the picture's last pass (fs_post_final), and the shadow it casts on whatever is under it (fs_mesh) -- the
// one deck, worked out the same in both.

// Value noise in three dimensions, for the clouds of it: a number to each whole point, eased between; over again every kAirPeriod
// of them, as the texture of those numbers is (PostProcess makes it by the same sum).
#define kAirPeriod 64.0
#ifdef AIR_NOISE_TEXTURE
SAMPLER3D(s_airNoise, AIR_NOISE_TEXTURE);

float AirNoise(vec3 p)
{
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return texture3DLod(s_airNoise, (i + f + vec3_splat(0.5)) / kAirPeriod, 0.0).x;
}
#else
float AirHash(vec3 p)
{
	p = mod(p, vec3_splat(kAirPeriod));
	p = fract(p * 0.1031);
	p += dot(p, p.zyx + 31.32);
	return fract((p.x + p.y) * p.z);
}

float AirNoise(vec3 p)
{
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float a = mix(AirHash(i), AirHash(i + vec3(1.0, 0.0, 0.0)), f.x);
	float b = mix(AirHash(i + vec3(0.0, 1.0, 0.0)), AirHash(i + vec3(1.0, 1.0, 0.0)), f.x);
	float c = mix(AirHash(i + vec3(0.0, 0.0, 1.0)), AirHash(i + vec3(1.0, 0.0, 1.0)), f.x);
	float d = mix(AirHash(i + vec3(0.0, 1.0, 1.0)), AirHash(i + vec3(1.0, 1.0, 1.0)), f.x);
	return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}
#endif

// The deck's density at a point of the world: billows of noise thinned to how much of the sky it covers, flat underneath and rounded
// on top, drifting with the wind -- the same out past where the site's land is made, on to the horizon. `deck`: x its underside, y
// its top (heights), z how much of the sky it covers; `drift` how far the wind has carried it (metres); `detail` how much of its
// finer billows (0 to 1).
float DeckDensity(vec3 w, float detail, vec4 deck, float drift)
{
	float h = (w.y - deck.x) / max(deck.y - deck.x, 1.0);
	if (h <= 0.0 || h >= 1.0)
	{
		return 0.0;
	}
	// Heaped up: the higher in the deck, the more of the noise it takes to make cloud there -- rounded tops over a flat underside, a
	// field of separate billows rather than one slab the same all through.
	float least = (1.0 - deck.z) + 0.32 * h * h - 0.06;
	vec3 q = vec3((w.x + drift) * 0.0009, w.y * 0.0013, (w.z + drift * 0.35) * 0.0009);
	float n = AirNoise(q) * 0.62;
	// (The finer billows only where they count: none of them worked out at all far off, nor where the most they could add would not
	// make it cloud, or the most they could take away leave it less than all of one.)
	if (n + 0.46 * detail <= least)
	{
		return 0.0;
	}
	if (detail > 0.0)
	{
		n += AirNoise(q * 2.13 + vec3(1.7, 9.2, 3.1)) * 0.38 * detail;
		if (n + 0.08 * detail <= least)
		{
			return 0.0;
		}
		if (n - 0.08 * detail < least + 0.25)
		{
			n += (AirNoise(q * 5.7 + vec3(8.3, 2.8, 5.9)) - 0.5) * 0.16 * detail;
		}
	}
	// (Not thinned away past where the site's land is made, seen from over the deck: the land goes on past it now (far_land.sh), and
	// the cloud over it with it -- thinned, from high up there were clouds over the site and none anywhere else: you, 2026-12-07.)
	float profile = smoothstep(0.0, 0.08, h) * smoothstep(1.0, 0.8, h);
	return clamp((n - least) * 4.0, 0.0, 1.0) * profile;
}

// How much of the sun gets through the deck to a point under it (1: all): the cloud on the line from it to the sun, a third of the way
// up into the deck, where the billows are broadest -- a cloud's shadow moving over the land with it.
float DeckShade(vec3 at, vec3 towardSun, vec4 deck, float drift)
{
	if (deck.z <= 0.0 || towardSun.y < 0.03 || at.y >= deck.x)
	{
		return 1.0;
	}
	float into = (deck.x + (deck.y - deck.x) * 0.3 - at.y) / towardSun.y;
	return 1.0 - 0.7 * smoothstep(0.0, 0.35, DeckDensity(at + towardSun * into, 0.6, deck, drift));
}

#endif
