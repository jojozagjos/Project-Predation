#ifndef FAR_LAND_SH
#define FAR_LAND_SH

// The land far off, past where a site's own is made: the same colour as its land seen from up high on average (the fog it fades
// into: SiteFarSeen), broken into what that land is made of -- woods, open ground, bare ground -- in patches kilometres across, and
// the lie of its hills shaded by the sun. Worked out from where on the ground it is, so the far edge of the site's land (fs_mesh)
// and the world past it to the horizon (the globe under the site, fs_planet_behind) are the one land, drawn the same: high over a site, the land went on to the horizon
// as one flat sheet of the fog's colour, as if the world ended at its edge (you, 2026-12-07: make it look like there is stuff
// everywhere, not just round the site).

// How lost in the air what is `far` off is, seen from `high` over the land down to `low` over it: so much air along the way as there is
// on average between the two, forty kilometres of it as thick as at the ground taking most of the view.
#define FAR_AIR_THINS (1.0 / 7000.0)

// How thick, on average along a straight way from `high` to `low` over the ground, something is that thins with the height by `thins`.
float FarThick(float high, float low, float thins)
{
	float drop = max(abs(high - low) * thins, 1.0e-3);
	return exp(-max(min(high, low), 0.0) * thins) * (1.0 - exp(-drop)) / drop;
}

float FarHaze(float far, float high, float low)
{
	return 1.0 - exp(-far * FarThick(high, low, FAR_AIR_THINS) / 38000.0);
}

float FarHash(vec2 p)
{
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float FarNoise(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(FarHash(i), FarHash(i + vec2(1.0, 0.0)), u.x), mix(FarHash(i + vec2(0.0, 1.0)), FarHash(i + vec2(1.0, 1.0)), u.x), u.y);
}

// Noise in up to `octaves` octaves from `wave` metres down, each one finer than a pixel covers (`foot`, metres) left out -- to its
// average, not to nothing, so the far land does not shimmer or darken as it goes off towards the horizon. (And not worked out at all
// once they are: from high up, most of them.)
float FarFbm(vec2 p, float wave, float foot, int octaves)
{
	float sum = 0.0;
	float amp = 0.5;
	for (int i = 0; i < 5; ++i)
	{
		float keep = 1.0 - smoothstep(0.35, 1.0, foot / wave);
		if (i >= octaves || keep <= 0.0)
		{
			break;
		}
		sum += (FarNoise(p / wave + vec2_splat(float(i) * 17.3)) - 0.5) * amp * keep;
		amp *= 0.55;
		wave *= 0.47;
		p = vec2(p.x * 0.8 - p.y * 0.6, p.x * 0.6 + p.y * 0.8);
	}
	// (Over what all of them would weigh, so the octaves left out count as their average.)
	return sum / 0.5 * (1.0 - 0.55) / (1.0 - pow(0.55, float(octaves))) + 0.5;
}

// The land at `xz` (world metres, the site's own seed already added), round the colour it is on average (`base`): `foot` how much
// ground a pixel covers there, `sun` which way the light is, `amount` how much of the pattern (0: the sea, its own colour).
vec3 FarLand(vec2 xz, vec3 base, float foot, vec3 sun, float amount)
{
	// Bent about, so the patches run in winding shapes -- along valleys, round hills -- not in noise's round blobs.
	vec2 warp = vec2(FarFbm(xz, 9000.0, foot, 2), FarFbm(xz + vec2(5200.0, 1300.0), 9000.0, foot, 2)) - vec2_splat(0.5);
	vec2 q = xz + warp * 7000.0;
	float fine = FarFbm(q + vec2(800.0, 0.0), 900.0, foot, 4) - 0.5;
	// (Woods in patches of every size, a few big tracts and many copses, their edges ragged -- of one size and sharp-edged, the land
	// looked like camouflage.)
	float cover = FarFbm(q, 5000.0, foot, 3) * 0.65 + FarFbm(q + vec2(2100.0, 700.0), 1500.0, foot, 3) * 0.35 + fine * 0.6;
	float dry = FarFbm(q + vec2(17000.0, 3000.0), 14000.0, foot, 3) + fine * 0.25;
	float woods = smoothstep(0.36, 0.68, cover);
	float bare = smoothstep(0.55, 0.72, dry) * (1.0 - woods);
	// Woods darker and cooler than the open ground round them, the open ground a little paler and warmer; bare ground the colour
	// of its earth -- about as bright, on the whole, as the colour all of it is on average.
	vec3 colour = base * mix(vec3(1.06, 1.03, 0.93), vec3(0.8, 0.84, 0.78), woods);
	float lum = dot(base, vec3(0.3, 0.59, 0.11));
	colour = mix(colour, vec3_splat(lum) * vec3(1.22, 1.06, 0.86), bare * 0.4);
	// (And the whole of it a shade lighter or darker, greener or browner, over tens of kilometres: one land, not one tile.)
	float broad = FarFbm(xz + vec2(41000.0, 23000.0), 30000.0, foot, 2) - 0.5;
	colour *= vec3(1.0 + broad * 0.25, 1.0 + broad * 0.18, 1.0 + broad * 0.05);
	// The hills: a height worked out the same way, its slope towards the sun lit, away from it shaded -- and the woods thicker
	// darker in the hollows, as they grow.
	float dx = max(foot * 1.5, 180.0);
	float h0 = FarFbm(xz + vec2(3100.0, 9100.0), 6000.0, foot, 3);
	float hx = FarFbm(xz + vec2(3100.0 + dx, 9100.0), 6000.0, foot, 3);
	float hz = FarFbm(xz + vec2(3100.0, 9100.0 + dx), 6000.0, foot, 3);
	vec2 slope = vec2(hx - h0, hz - h0) * (900.0 / dx);
	vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
	float facing = dot(normal, sun) - sun.y;
	float shade = clamp(1.0 + facing * 1.3, 0.65, 1.35) * mix(1.0, 0.85, woods * (1.0 - h0));
	colour *= shade;
	return mix(base, colour, amount);
}

#endif
