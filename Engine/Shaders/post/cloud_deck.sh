#ifndef CLOUD_DECK_SH
#define CLOUD_DECK_SH

// The cloud deck

// Value noise in three dimensions, for the clouds of it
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

// The deck's density at a point of the world
float DeckDensity(vec3 w, float detail, vec4 deck, float drift)
{
	float h = (w.y - deck.x) / max(deck.y - deck.x, 1.0);
	if (h <= 0.0 || h >= 1.0)
	{
		return 0.0;
	}
	// Heaped up: the higher in the deck, the more of the noise it takes to make cloud there
	float least = (1.0 - deck.z) + 0.32 * h * h - 0.06;
	vec3 q = vec3((w.x + drift) * 0.0009, w.y * 0.0013, (w.z + drift * 0.35) * 0.0009);
	float n = AirNoise(q) * 0.62;
	// The finer billows only where they count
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
			n += (AirNoise(q * 5.7 + vec3(8.3, 2.8, 5.9)) - 0.5) * 0.18 * detail;
			// Torn at its edges, close by
			if (detail > 0.7 && n < least + 0.22)
			{
				float torn = (detail - 0.7) / 0.3;
				n += ((AirNoise(q * 14.3 + vec3(2.1, 6.7, 9.4)) - 0.5) * 0.15 + (AirNoise(q * 33.0 + vec3(5.6, 1.9, 3.3)) - 0.5) * 0.085) * torn;
			}
		}
	}
	float profile = smoothstep(0.0, 0.08, h) * smoothstep(1.0, 0.8, h);
	return clamp((n - least) * 6.5, 0.0, 1.0) * profile;
}

// How much of the sun gets through the deck to a point under it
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
