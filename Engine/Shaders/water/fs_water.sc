$input v_worldPos, v_texcoord0, v_wave, v_flow

#include <bgfx_shader.sh>
#include "planet/far_land.sh"

// The water's surface (WaterRenderer), blended over the picture already drawn

// Weather between it and the eye (fs_post_storm): xy = one pixel, z = 1 there is some
SAMPLER2D(s_waterStorm, 0);
uniform vec4 u_waterStorm;
SAMPLER2D(s_waterLast, 1);
#define LAST_PICTURE s_waterLast
#include "post/last_mirror.sh"
uniform vec4 u_waterEye;       // xyz = the eye, w = seconds (the waves' clock)
uniform vec4 u_waterSky;
uniform vec4 u_waterHorizon;
uniform vec4 u_waterSun;
uniform vec4 u_waterSunColor;
uniform vec4 u_waterSecondSun;   // xyz = towards a second sun, w = whether there is one
uniform vec4 u_waterSecondShare; // rgb = how much of the sunlight is its
uniform vec4 u_waterAmbient;
uniform vec4 u_waterFog;
uniform vec4 u_waterHaze;      // x = one over the haze's scale height
uniform vec4 u_waterFarHaze;   // the air far off, as fs_mesh's u_farHaze
uniform vec4 u_waterRim;
uniform vec4 u_waterFogParams;
uniform vec4 u_waterTint;      // rgb = the water's own colour, deep
uniform vec4 u_waterTorchAt;    // xyz = the torch, w = how far it reaches
uniform vec4 u_waterTorchAim;
uniform vec4 u_waterTorchLight;
uniform vec4 u_waterKind;
uniform vec4 u_waterLift;
uniform vec4 u_waterRipples[16];
uniform vec4 u_waterPosts[8];    // what stands up through it (a platform's legs)
uniform vec4 u_waterLamps[16];  // the lamps near by, two each
uniform vec4 u_waves[10];       // the big waves, as vs_water has them (Waves)
uniform vec4 u_waveParams;      // x = how many, y = how sharp their crests
uniform vec4 u_waterPass;       // x = 1 drawing its depth alone, 0 its colour

float WaterHash(vec2 p)
{
	p = fract(p * vec2(0.1031, 0.1030));
	p += dot(p, p.yx + 33.33);
	return fract((p.x + p.y) * p.x);
}

float WaterNoise(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (vec2_splat(3.0) - f * 2.0);
	float a = WaterHash(i);
	float b = WaterHash(i + vec2(1.0, 0.0));
	float c = WaterHash(i + vec2(0.0, 1.0));
	float d = WaterHash(i + vec2(1.0, 1.0));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// Torn and uneven, each octave turned so no grid shows
float WaterTorn(vec2 p)
{
	p += (vec2(WaterNoise(p * 0.8 + vec2(3.7, 1.2)), WaterNoise(p.yx * 0.8 + vec2(9.1, 5.4))) - vec2_splat(0.5)) * 1.3;
	float n = WaterNoise(p) * 0.45;
	p = vec2(p.x * 0.8 - p.y * 0.6, p.x * 0.6 + p.y * 0.8) * 2.13;
	n += WaterNoise(p) * 0.28;
	p = vec2(p.x * 0.45 - p.y * 0.89, p.x * 0.89 + p.y * 0.45) * 2.31;
	n += WaterNoise(p) * 0.17;
	p = vec2(p.x * 0.8 + p.y * 0.6, p.y * 0.8 - p.x * 0.6) * 2.07;
	return n + WaterNoise(p) * 0.1;
}

float WaterPlates(vec2 p)
{
	vec2 cell = floor(p);
	float first = 8.0;
	float second = 8.0;
	for (int y = -1; y <= 1; ++y)
	{
		for (int x = -1; x <= 1; ++x)
		{
			vec2 c = cell + vec2(float(x), float(y));
			vec2 seed = c + vec2(WaterHash(c * 1.31 + vec2_splat(2.7)), WaterHash(c * 0.73 + vec2_splat(8.1)));
			float d = length(p - seed);
			second = d < first ? first : min(second, d);
			first = min(first, d);
		}
	}
	return second - first;
}

// How much of a pattern of `frequency` (cycles a metre) is left where one pixel covers `pixel` metres
float WaterKeep(float frequency, float pixel)
{
	return 1.0 - smoothstep(0.18, 0.45, frequency * pixel);
}

// The shore's foam, how broken it is at a place (0 to 1)
float WaterLace(vec2 p, float t, float pixel)
{
	vec2 a = vec2(p.x * 0.8 - p.y * 0.6, p.x * 0.6 + p.y * 0.8);
	vec2 b = vec2(p.x * 0.28 + p.y * 0.96, -p.x * 0.96 + p.y * 0.28);
	float coarse = WaterNoise(a * 1.9 + vec2(t * 0.25, -t * 0.15));
	float fine = mix(0.5, WaterNoise(b * 5.3 - vec2(t * 0.2, t * 0.3)), WaterKeep(5.3, pixel));
	return coarse * 0.62 + fine * 0.38;
}

// How the surface leans here
float WaterChop(vec2 p, float t, float keepQ, float keepR)
{
	vec2 q = vec2(p.x * 0.825 - p.y * 0.565, p.x * 0.565 + p.y * 0.825) * 1.7 + vec2(t * 0.6, t * 0.35);
	vec2 r = vec2(p.x * 0.454 + p.y * 0.891, -p.x * 0.891 + p.y * 0.454) * 3.1 - vec2(t * 0.45, -t * 0.7);
	return WaterNoise(q) * keepQ + WaterNoise(r) * keepR;
}

vec2 WaterSlope(vec2 p, float t, float wind, float rain, float pixel)
{
	vec2 slope = vec2_splat(0.0);
	float strength = 0.25 + 0.06 * min(wind, 15.0);
	// A few long waves, each its own way
	const int kWaves = 6;
	for (int i = 0; i < kWaves; ++i)
	{
		float fi = float(i);
		float angle = fi * 2.399 + 0.4;
		vec2 way = vec2(cos(angle), sin(angle));
		float wavelength = 9.0 / (1.0 + fi * 0.73);
		float k = 6.2831853 / wavelength;
		float speed = sqrt(9.8 / k);
		float height = 0.05 * wavelength / 9.0;
		slope += way * (k * height * cos(dot(p, way) * k - t * speed)) * strength * WaterKeep(1.0 / wavelength, pixel);
	}
	// chop: two layers of noise drifting past each other, each turned off the world's axes
	float e = 0.05;
	float keepQ = WaterKeep(1.7, pixel);
	float keepR = WaterKeep(3.1, pixel) * 0.5;
	if (keepQ > 0.0)
	{
		float n0 = WaterChop(p, t, keepQ, keepR);
		float nx = WaterChop(p + vec2(e, 0.0), t, keepQ, keepR);
		float nz = WaterChop(p + vec2(0.0, e), t, keepQ, keepR);
		slope += vec2(nx - n0, nz - n0) / e * (0.06 / 1.7) * strength;
	}
	// Rain: in cells a third of a metre across, a drop landing now and then and its ring going out
	float keepRain = WaterKeep(6.0, pixel);
	if (rain > 0.01 && keepRain > 0.0)
	{
		vec2 cellSize = vec2_splat(0.35);
		vec2 cell = floor(p / cellSize);
		vec2 inCell = fract(p / cellSize) - vec2_splat(0.5);
		float h = WaterHash(cell * 1.37 + vec2_splat(7.1));
		float age = fract(t * 1.3 + h);
		vec2 off = (vec2(WaterHash(cell + vec2_splat(3.3)), WaterHash(cell + vec2_splat(9.7))) - vec2_splat(0.5)) * 0.5;
		vec2 fromDrop = inCell - off;
		float d = length(fromDrop);
		float ring = sin((d - age * 0.45) * 60.0) * exp(-abs(d - age * 0.45) * 30.0) * (1.0 - age);
		slope += (d > 1.0e-4 ? fromDrop / d : vec2_splat(0.0)) * ring * 0.6 * rain * step(h, 0.3 + 0.7 * rain) * keepRain;
	}
	return slope;
}

// Rings going out from where something moved in the water (u_waterRipples)
vec2 RippleSlope(vec2 p, float pixel)
{
	vec2 slope = vec2_splat(0.0);
	float keep = WaterKeep(3.5, pixel);
	if (keep <= 0.0)
	{
		return slope;
	}
	for (int i = 0; i < 16; ++i)
	{
		if (float(i) < u_waterFogParams.w)
		{
			vec4 ring = u_waterRipples[i];
			vec2 from = p - ring.xy;
			float d = length(from);
			float age = ring.z;
			float front = 0.08 + 0.55 * age - 0.05 * age * age;
			float wave = sin((d - front) * 24.0) * exp(-abs(d - front) * (7.0 - 3.0 * min(age, 1.5))) * exp(-age * 1.2) * min(ring.w, 1.0) / (1.0 + d * 1.5);
			slope += (d > 1.0e-4 ? from / d : vec2_splat(0.0)) * wave * 1.4;
		}
	}
	return slope * keep;
}

void main()
{
	// High over a site, its water coming round at its rim to the colour its land does (fs_mesh)
	float rimFade = u_waterRim.z > 0.0 ? smoothstep(u_waterRim.w * 0.25, u_waterRim.w * 0.95, length(v_worldPos.xz - u_waterRim.xy)) * u_waterRim.z : 0.0;
	float depth = v_texcoord0.x;
	if (depth <= 0.0)
	{
		discard;
	}
	// Its depth alone, first
	if (u_waterPass.x > 0.5)
	{
		if (depth < (u_waterKind.x > 1.5 && u_waterKind.x < 2.5 ? 0.08 : 2.0))
		{
			discard;
		}
		gl_FragColor = vec4_splat(0.0);
		return;
	}
	vec3 toEye = u_waterEye.xyz - v_worldPos;
	float far = length(toEye);
	vec3 V = toEye / max(far, 1.0e-4);
	float t = u_waterEye.w;
	// How much of the surface one pixel covers here, along whichever way it is longest
	vec2 footprint = fwidth(v_worldPos.xz);
	float pixel = max(footprint.x, footprint.y);
	float near = 1.0 - smoothstep(60.0, 400.0, far);
	// The waves by the pixel's area
	float waveArea = sqrt(max(footprint.x * footprint.y, 1.0e-8));
	// On a stream, the ripples and the foam carried on down it
	bool flowing = v_texcoord0.y > 50.0;
	vec2 way = vec2(cos(v_texcoord0.y - 100.0), sin(v_texcoord0.y - 100.0));
	// Gently across it, or the ripples are stretched where one patch's moment runs into the next's
	float stagger = WaterNoise(v_worldPos.xz * 0.06);
	float phase = fract(t * 0.2 + stagger);
	float phase2 = fract(t * 0.2 + stagger + 0.5);
	float mixed = 0.5 + 0.5 * cos(phase * 6.2831853);
	vec2 here = flowing ? v_worldPos.xz - way * phase * 4.5 : v_worldPos.xz;
	vec2 here2 = v_worldPos.xz - way * phase2 * 4.5 + vec2(7.3, 3.1);
	// (On top of the big waves' own lean, from vs_water.)
	bool still = u_waterKind.w > 0.5;
	vec2 slope = still ? (vec2(WaterNoise(v_worldPos.xz * 0.35 + vec2_splat(t * 0.03)), WaterNoise(v_worldPos.xz * 0.35 + vec2(5.2, 1.3) - vec2_splat(t * 0.025))) - vec2_splat(0.5)) * 0.012
	                   : WaterSlope(here, t, u_waterHorizon.w, u_waterSky.w, waveArea) + v_wave.xy * (1.0 - smoothstep(350.0, 1100.0, far));
	if (flowing && !still)
	{
		slope = mix(slope, WaterSlope(here2, t, u_waterHorizon.w, u_waterSky.w, waveArea) + v_wave.xy, mixed);
	}
	if (u_waterKind.x < 2.5)
	{
		slope += RippleSlope(v_worldPos.xz, waveArea);
	}
	vec3 N = normalize(vec3(-slope.x, 1.0, -slope.y));

	// The sky in it, more of it the more glancing the look
	float facing = max(dot(N, V), 0.0);
	// Far off the waves are too small to draw, but still lean every way
	float unseen = still || u_waterKind.x > 0.5 ? 0.0 : (0.07 + 0.012 * min(u_waterHorizon.w, 15.0)) * smoothstep(60.0, 900.0, far);
	facing += unseen * (1.0 - facing);
	float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
	vec3 R = reflect(-V, N);
	R = normalize(R + vec3(0.0, unseen * 1.5, 0.0));
	vec3 sky = mix(u_waterHorizon.rgb, u_waterSky.rgb, pow(clamp(R.y, 0.0, 1.0), 0.45));
	// The land, and what stands on it, given back
	BRANCH if (u_wasEye.w > 0.5 && fresnel > 0.03 && far < 900.0 && (u_waterKind.x < 0.5 || u_waterKind.x > 1.5))
	{
		vec3 back = R;
		back.y = max(back.y, 0.004);
		vec4 mirrored = LastMirror(v_worldPos + vec3(0.0, 0.04, 0.0), normalize(back), mix(30.0, 260.0, smoothstep(5.0, 150.0, far)), 1.2, gl_FragCoord.xy);
		sky = mix(sky, mirrored.rgb, mirrored.a * 0.92);
	}
	// A lightning flash
	float flash = max(u_waterFogParams.z, 0.0);
	sky += vec3(0.75, 0.8, 1.0) * flash * 1.5;
	vec3 L = normalize(u_waterSun.xyz);
	vec3 firstShare = vec3_splat(1.0) - u_waterSecondShare.rgb;
	vec3 L2 = u_waterSecondSun.w > 0.5 ? normalize(u_waterSecondSun.xyz) : L;
	vec3 glint = u_waterSunColor.rgb * (firstShare * pow(max(dot(R, L), 0.0), 600.0) + u_waterSecondShare.rgb * pow(max(dot(R, L2), 0.0), 600.0)) * 40.0 * u_waterSun.w;

	// The big waves' crests here, worked out as they are drawn, each pixel its own
	float crestUp = 0.0;
	float fold = 0.0;
	float heights = 0.0;
	if (u_waterKind.x < 0.5 && !flowing && !still && far < 700.0)
	{
		for (int i = 0; i < 10; ++i)
		{
			if (float(i) >= u_waveParams.x)
			{
				break;
			}
			vec4 wave = u_waves[i];
			float k = 6.2831853 / max(wave.z, 0.01);
			float phaseHere = k * dot(wave.xy, v_worldPos.xz) - sqrt(9.81 * k) * t + float(i) * 1.7;
			float height = wave.w * clamp(depth / max(wave.w * 3.0, 0.01), 0.0, 1.0) * WaterKeep(2.0 / max(wave.z, 0.01), waveArea);
			float s = sin(phaseHere);
			crestUp += height * s;
			fold += u_waveParams.y / max(k * wave.w * u_waveParams.x, 1.0e-4) * k * height * s;
			heights += height;
		}
	}
	float crest = heights > 1.0e-4 ? clamp(crestUp / heights, -1.0, 1.0) : 0.0;
	float pinch = fold / max(u_waveParams.y, 0.2);
	// The sun's glitter
	{
		vec2 at = v_worldPos.xz * 7.0;
		vec2 facet = floor(at);
		float lit = step(0.975, WaterHash(facet + vec2_splat(floor(t * 6.0 + WaterHash(facet * 0.37) * 9.0))));
		float speck = 1.0 - smoothstep(0.08, 0.22, length(fract(at) - vec2(0.5, 0.5) + (vec2(WaterHash(facet + vec2_splat(1.3)), WaterHash(facet + vec2_splat(4.1))) - vec2_splat(0.5)) * 0.4));
		float keep = WaterKeep(7.0, pixel);
		vec3 lobe = firstShare * pow(max(dot(R, L), 0.0), 35.0) + u_waterSecondShare.rgb * pow(max(dot(R, L2), 0.0), 35.0);
		glint += u_waterSunColor.rgb * u_waterSun.w * lobe * mix(0.25, lit * speck * 9.0, keep) * (still ? 0.0 : 1.0);
	}

	// The water itself
	vec3 body = u_waterTint.rgb * (u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * 0.15 * max(L.y, 0.0));
	body += u_waterTint.rgb * vec3(0.75, 0.8, 1.0) * flash * 0.6;
	// Over a pale floor the light comes back up through the shallows, the red of it gone
	bool sea = u_waterKind.x < 0.5 && !flowing && !still;
	if (sea)
	{
		vec3 hue = u_waterTint.rgb / max(max(u_waterTint.r, max(u_waterTint.g, u_waterTint.b)), 1.0e-4);
		float shoal = (1.0 - exp(-depth * 1.1)) * exp(-depth / max(u_waterTint.w * 0.8, 0.6));
		body += hue * hue * vec3(0.8, 1.1, 0.9) * (u_waterAmbient.rgb * 0.5 + u_waterSunColor.rgb * u_waterSun.w * max(L.y, 0.0) * 0.5) * shoal * 0.3;
	}
	// The light falling on the surface itself from the lamps and the torch, for what lies on it
	vec3 onTop = vec3_splat(0.0);
	// The torch on it
	vec3 torchGlint = vec3_splat(0.0);
	vec3 torchHere = vec3_splat(0.0);
	if (u_waterTorchAt.w > 0.0)
	{
		vec3 toTorch = u_waterTorchAt.xyz - v_worldPos;
		float d = length(toTorch);
		vec3 Lt = toTorch / max(d, 1.0e-3);
		float cone = clamp((dot(-Lt, normalize(u_waterTorchAim.xyz)) - u_waterTorchAim.w) / max(u_waterTorchLight.w - u_waterTorchAim.w, 1.0e-4), 0.0, 1.0);
		float reach = cone * cone * clamp(1.0 - pow(d / u_waterTorchAt.w, 4.0), 0.0, 1.0) / max(d * d, 1.0);
		body += u_waterTint.rgb * u_waterTorchLight.rgb * reach * 2.0;
		torchHere = u_waterTorchLight.rgb * reach;
		onTop += u_waterTorchLight.rgb * reach * max(Lt.y, 0.0);
		// A broad sheen round that glint, as water gives a light near by back
		torchGlint = u_waterTorchLight.rgb * reach * (pow(max(dot(R, Lt), 0.0), 120.0) * 4.0 + pow(max(dot(R, Lt), 0.0), 10.0) * 0.35);
	}
	// The lamps near by in it, as a mirror gives them back (u_waterLamps)
	for (int i = 0; i < 8; ++i)
	{
		vec4 lampAt = u_waterLamps[i * 2];
		if (lampAt.w > 0.0)
		{
			vec4 lampLight = u_waterLamps[i * 2 + 1];
			vec3 toLamp = lampAt.xyz - v_worldPos;
			float d = length(toLamp);
			vec3 Ll = toLamp / max(d, 1.0e-3);
			float fall = clamp(1.0 - pow(d / lampAt.w, 4.0), 0.0, 1.0) / max(d * d, lampLight.w * lampLight.w);
			// A lamp on the other side of the surface from the eye
			float lampUnder = step(lampAt.y, v_worldPos.y - 0.1);
			float eyeUnder = step(0.5, u_waterKind.y);
			if (abs(lampUnder - eyeUnder) > 0.5)
			{
				float through = exp(-abs(lampAt.y - v_worldPos.y) / max(u_waterTint.w * 0.6, 0.3));
				body += u_waterTint.rgb * lampLight.rgb * fall * 0.5 * through;
				continue;
			}
			// Sharper the smaller it looks from here
			float sharp = clamp(d / lampLight.w, 4.0, 300.0) * 3.0;
			// Not on still water, which has its mirror image instead, below
			torchGlint += lampLight.rgb * fall * (pow(max(dot(R, Ll), 0.0), sharp) * (sharp + 2.0) * 0.05 + pow(max(dot(R, Ll), 0.0), 10.0) * 0.12) * (still ? 0.0 : 1.0);
			body += u_waterTint.rgb * lampLight.rgb * fall * 0.5;
			onTop += lampLight.rgb * fall * max(Ll.y, 0.0);
			// Still water a mirror
			if (still)
			{
				float size = max(lampLight.w * 0.35 / max(d, 0.1), 0.004);
				vec3 across = normalize(cross(R, vec3(0.0, 1.0, 0.0)) + vec3(1.0e-5, 0.0, 0.0));
				vec3 upward = cross(across, R);
				vec3 miss = Ll - R * dot(R, Ll);
				float sideways = dot(miss, across) / (size * 2.2);
				float lengthways = dot(miss, upward) / (size * 0.8);
				float spread = sideways * sideways + lengthways * lengthways;
				float image = ((1.0 - smoothstep(0.5, 1.0, pow(abs(sideways), 4.0) + pow(abs(lengthways), 4.0))) + exp(-spread * 0.06) * 0.12) * step(0.0, dot(R, Ll));
				float fade = clamp(1.0 - (d - lampAt.w) / (lampAt.w * 3.0), 0.0, 1.0);
				torchGlint += lampLight.rgb * 0.22 * fresnel * fade * image;
			}
		}
	}
	// How much of the floor shows through
	float path = depth / max(V.y, 0.002);
	float through = exp(-path / max(u_waterTint.w, 0.1)) * (1.0 - smoothstep(40.0, 150.0, far));
	// Deep, nothing at all through it
	float alpha = mix(1.0, 0.15, through);
	// Under a roof, water that has stood a long time
	float film = 0.0;
	if (still && u_waterKind.y < 0.5)
	{
		sky = vec3_splat(dot(sky, vec3_splat(0.333))) * vec3(1.0, 0.95, 0.85);
		vec2 drift = v_worldPos.xz + vec2(WaterNoise(v_worldPos.xz * 0.13), WaterNoise(v_worldPos.xz * 0.13 + vec2_splat(3.7))) * 2.5;
		// Long and thin, as dust lies on still water
		float streaks = WaterNoise(vec2(drift.x * 0.35 + drift.y * 0.9, drift.y * 0.35 - drift.x * 0.9) * vec2(0.6, 2.2));
		film = smoothstep(0.5, 0.8, streaks) * 0.45 + smoothstep(0.6, 0.9, WaterNoise(drift * 1.7)) * 0.2 * WaterKeep(1.7, pixel);
		film *= 0.6 + 0.4 * WaterNoise(drift * 0.25);
		film = clamp(film * 0.6, 0.0, 0.3);
	}
	vec3 colour = mix(body, sky, fresnel) + glint + torchGlint;
	alpha = max(alpha, fresnel);
	if (film > 0.0)
	{
		vec3 skin = (u_waterAmbient.rgb * 0.25 + onTop * 0.15) * vec3(0.36, 0.33, 0.28);
		colour = mix(colour, skin + torchGlint * 0.25, film);
		alpha = max(alpha, film * 0.9);
	}

	// Foam along the shore, broken and moving with the water
	float wash = 0.1 + 0.07 * sin(t * 0.9 + WaterNoise(here * 0.15) * 6.0);
	float broken = WaterLace(here, t, pixel);
	if (flowing)
	{
		float wash2 = 0.1 + 0.07 * sin(t * 0.9 + WaterNoise(here2 * 0.15) * 6.0);
		wash = mix(wash, wash2, mixed);
		broken = mix(broken, WaterLace(here2, t, pixel), mixed);
	}
	// None on water that has stood, under a roof
	float shore = still ? 0.0 : 1.0 - smoothstep(wash * 0.4, wash, depth);
	float flecks = still ? 0.0 : (1.0 - smoothstep(0.1, 0.45, depth)) * smoothstep(0.74, 0.86, broken) * 0.35;
	if (flowing && !still)
	{
		// Drawn out into threads down a stream
		vec2 a1 = vec2(dot(here, way), dot(here, vec2(-way.y, way.x)));
		vec2 a2 = vec2(dot(here2, way), dot(here2, vec2(-way.y, way.x)));
		float thread = mix(WaterNoise(a1 * vec2(0.4, 2.3)) * 0.6 + WaterNoise(a1 * vec2(1.5, 5.7)) * 0.4,
		                   WaterNoise(a2 * vec2(0.4, 2.3)) * 0.6 + WaterNoise(a2 * vec2(1.5, 5.7)) * 0.4, mixed);
		flecks = (1.0 - smoothstep(0.1, 0.9, depth)) * smoothstep(0.62, 0.92, thread) * WaterKeep(2.3, pixel) * 0.3;
		shore *= 0.18 + 0.3 * thread;
	}
	// Round whatever stands up through it
	if (!still)
	{
		for (int i = 0; i < 8; ++i)
		{
			vec4 post = u_waterPosts[i];
			if (post.w < 0.5)
			{
				continue;
			}
			vec2 from = v_worldPos.xz - post.xy;
			float d = length(from) - post.z;
			float surge = 0.6 + 0.4 * sin(t * 1.1 + float(i) * 2.3 + dot(from, vec2(0.7, 0.4)));
			float reach = (0.5 + 0.9 * min(v_wave.w, 2.5)) * surge;
			float ring = (1.0 - smoothstep(0.0, reach, d)) * smoothstep(-0.05, 0.05, d);
			float swirl = WaterNoise(vec2(atan2(from.y, from.x) * 3.0, d * 1.5 - t * 0.8) + post.xy) * 0.7 + 0.3;
			shore = max(shore, ring * swirl);
		}
	}
	// Lines of surf coming in over the shallows, each sharp ahead and trailing off behind
	float surf = 0.0;
	BRANCH if (sea && depth < 2.6 && u_waveParams.x > 0.5)
	{
		float high = 0.0;
		for (int i = 0; i < 10; ++i)
		{
			high += float(i) < u_waveParams.x ? u_waves[i].w : 0.0;
		}
		float line_ = depth * 0.75 + t * 0.085 + (WaterNoise(v_worldPos.xz * 0.035) + WaterNoise(v_worldPos.xz * 0.11 + vec2_splat(5.1)) * 0.3) * 0.9 + (WaterNoise(v_worldPos.xz * 0.5 + vec2(0.0, t * 0.1)) - 0.5) * 0.14;
		float s = fract(line_);
		float which = floor(line_);
		float sharp = max(fwidth(line_), 0.02);
		float front = max(exp(-s * 7.0), smoothstep(1.0 - min(sharp * 1.5, 0.3), 1.0, s));
		// Not all along the shore at once
		float runs = smoothstep(0.38, 0.62, WaterNoise(v_worldPos.xz * 0.028 + vec2(which * 3.7, which * 1.9)));
		float where = smoothstep(0.12, 0.4, depth) * (1.0 - smoothstep(1.1, 2.5, depth));
		surf = front * runs * where * smoothstep(0.1, 0.9, high) * smoothstep(0.34, 0.78, front * (broken * 1.05 + 0.14)) * 0.9;
	}
	float foam = max(max(shore * smoothstep(0.42, 0.68, broken + shore * 0.1) * 0.6, flecks), surf);
	colour = mix(colour, (u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * 0.3) * 0.8, foam);
	alpha = max(alpha, foam * 0.8);
	// White water behind something big (AddWake), spreading and breaking up as it settles
	{
		float wake = 0.0;
		float torn = WaterTorn(v_worldPos.xz * 1.1) * 0.6 + WaterTorn(v_worldPos.xz * 3.7 + vec2_splat(2.3)) * 0.4;
		for (int i = 0; i < 16; ++i)
		{
			if (float(i) < u_waterFogParams.w && u_waterRipples[i].w > 1.0)
			{
				vec4 left = u_waterRipples[i];
				float across = left.w * (1.0 + left.z * 0.25);
				float by = 1.0 - smoothstep(0.3, 1.0, length(v_worldPos.xz - left.xy) / across);
				wake = max(wake, by * smoothstep(0.0, 0.25, left.z) * (1.0 - smoothstep(0.5, 5.0, left.z)));
			}
		}
		wake = smoothstep(0.62, 1.0, wake * 0.75 + torn * 0.6) * step(0.001, wake);
		colour = mix(colour, (u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * 0.3) * 0.8, wake * 0.85);
		alpha = max(alpha, wake * 0.85);
	}
	// The sea's foam, out of the wind
	float caps = 0.0;
	if (heights > 1.0e-4)
	{
		float wind = u_waterHorizon.w;
		float breaking = smoothstep(5.0, 14.0, wind);
		float froth = WaterNoise(v_worldPos.xz * 1.3 + vec2(t * 0.4, -t * 0.3)) * 0.6 +
		              mix(0.5, WaterNoise(v_worldPos.xz * 4.1 - vec2(t * 0.2, t * 0.5)), WaterKeep(4.1, pixel)) * 0.4;
		float whitecap = smoothstep(0.55, 0.9, pinch) * breaking;
		whitecap *= smoothstep(0.3, 0.65, froth + whitecap * 0.35);
		vec2 windWay = normalize(u_waves[0].xy + vec2(1.0e-4, 0.0));
		vec2 local = vec2(dot(v_worldPos.xz, windWay), dot(v_worldPos.xz, vec2(-windWay.y, windWay.x)));
		float streak = WaterNoise(local * vec2(0.045, 0.9) - vec2(t * 0.6, 0.0)) * mix(0.5, WaterNoise(local * vec2(0.12, 2.3) + vec2(3.1, 1.7)), WaterKeep(2.3, pixel));
		float streaks = smoothstep(0.35, 0.55, streak) * smoothstep(0.35, 0.7, froth) * smoothstep(12.0, 24.0, wind) * 0.16;
		float patches = smoothstep(0.66, 0.86, WaterNoise(local * 0.08 - vec2(t * 0.3, 0.0)) * 0.6 + froth * 0.4) * breaking * 0.3 * (0.6 + 0.4 * crest);
		caps = max(whitecap, max(streaks, patches)) * (1.0 - smoothstep(250.0, 650.0, far));
		vec3 white = (u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * (0.25 + 0.55 * max(L.y, 0.0)) + onTop * 0.5) * 0.8;
		colour = mix(colour, white, caps * 0.85);
		alpha = max(alpha, caps * 0.85);
		// The light through the crests
		float behind = pow(max(dot(normalize(vec3(-V.x, 0.0, -V.z) + vec3(0.0, 1.0e-4, 0.0)), normalize(vec3(L.x, 0.0, L.z) + vec3(0.0, 1.0e-4, 0.0))), 0.0), 3.0);
		// Only the thin tops of the crests
		float thin = smoothstep(0.35, 1.0, crest) * smoothstep(0.05, 0.6, heights);
		float across = 1.0 - smoothstep(0.06, 0.25, V.y);
		colour += u_waterTint.rgb * vec3(0.8, 1.2, 1.1) * u_waterSunColor.rgb * u_waterSun.w * behind * thin * across * 0.9 * (1.0 - fresnel) * smoothstep(-0.05, 0.25, L.y);
	}
	// The very edge thin
	vec2 edgeAt = vec2(v_worldPos.x * 0.8 - v_worldPos.z * 0.6, v_worldPos.x * 0.6 + v_worldPos.z * 0.8);
	float edgeShift = (WaterNoise(edgeAt * 0.45) - 0.5) * 0.1 + (WaterNoise(edgeAt * 1.6 + vec2(3.7, 1.1)) - 0.5) * 0.05;
	// The foam along it kept, up to its last few centimetres
	alpha = max(alpha * smoothstep(0.0, 0.22, depth + edgeShift), foam * 0.8 * smoothstep(0.0, 0.04, depth + edgeShift));

	// Acid: milky with what it has eaten out of the ground, pale at the shore and deep green out from it, sulphur crusted along its edge and
	// afloat on it, gas coming up through it
	if (u_waterKind.x > 1.5 && u_waterKind.x < 2.5)
	{
		vec2 p = v_worldPos.xz;
		vec2 bent = vec2(WaterNoise(p * 0.045 + vec2(t * 0.006, 3.1)), WaterNoise(p * 0.045 + vec2(7.7, -t * 0.005))) - vec2_splat(0.5);
		vec2 q = p + bent * 16.0;
		float swirl = WaterTorn(q * 0.1 + vec2(t * 0.008, 0.0));
		float vein = 1.0 - abs(WaterTorn(q * 0.23 + bent * 3.0 + vec2_splat(5.0)) * 2.0 - 1.0);
		float down = depth + (swirl - 0.5) * 0.9 * smoothstep(0.1, 0.9, depth);
		vec3 milk = mix(vec3(0.34, 0.33, 0.08), vec3(0.17, 0.24, 0.07), smoothstep(0.08, 0.7, down));
		milk = mix(milk, vec3(0.055, 0.14, 0.07), smoothstep(0.6, 2.2, down));
		milk = mix(milk, vec3(0.018, 0.075, 0.055), smoothstep(1.8, 5.0, down));
		milk = mix(milk, vec3(0.62, 0.66, 0.36), smoothstep(0.86, 1.0, vein) * 0.14 * WaterKeep(0.4, pixel));
		vec3 lit = u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * max(L.y, 0.0) * 0.9 + onTop + torchHere * 0.6 + vec3(0.75, 0.8, 1.0) * flash * 0.6;
		colour = mix(milk * lit, sky * vec3(0.85, 0.9, 0.65), fresnel * 0.55) + torchGlint * 0.7;
		// The sun in it, through the haze that lies on it
		float toSun = max(dot(normalize(R + vec3(bent.x, 0.0, bent.y) * 0.12 + vec3(vein - 0.5, 0.0, swirl - 0.5) * 0.05), L), 0.0);
		colour += u_waterSunColor.rgb * u_waterSun.w * (pow(toSun, 1800.0) * 3.0 + pow(toSun, 90.0) * 0.16);
		// Gas coming up through it in patches: froth, and bubbles that swell and break
		float fizz = smoothstep(0.56, 0.74, WaterNoise(p * 0.13 + vec2(t * 0.02, 11.0)) * 0.7 + WaterNoise(p * 0.5 + vec2_splat(2.0)) * 0.3) * smoothstep(0.05, 0.3, depth);
		// And seething round whoever stands in it
		float seethe = 0.0;
		for (int k = 0; k < 16; ++k)
		{
			if (float(k) < u_waterFogParams.w)
			{
				vec4 who = u_waterRipples[k];
				seethe = max(seethe, (1.0 - smoothstep(0.25, 0.75 + 0.12 * who.z, length(p - who.xy) + (WaterNoise(p * 4.0 + vec2(0.0, t * 0.6)) - 0.5) * 0.35)) * (1.0 - smoothstep(1.2, 3.2, who.z)));
			}
		}
		fizz = max(fizz, seethe);
		float keepFizz = WaterKeep(3.0, pixel);
		if (fizz * keepFizz > 0.01)
		{
			for (int size_ = 0; size_ < 2; ++size_)
			{
				float scale = size_ == 0 ? 1.6 : 4.5;
				vec2 b = p * scale + vec2_splat(float(size_) * 13.7);
				vec2 cell = floor(b);
				float own = WaterHash(cell + vec2_splat(3.1));
				float life = fract(t * (0.35 + 0.5 * WaterHash(cell + vec2_splat(6.4))) + own);
				vec2 at = cell + vec2(0.3, 0.3) + 0.4 * vec2(WaterHash(cell + vec2_splat(5.3)), WaterHash(cell + vec2_splat(1.7)));
				float swell = (0.1 + 0.18 * own) * smoothstep(0.0, 0.7, life);
				float from = length(b - at);
				float there = step(own, fizz * 0.8);
				// Domed until it breaks, then a ring going out
				float dome = (1.0 - smoothstep(swell * 0.85, swell, from)) * step(life, 0.75);
				float rim = dome * smoothstep(swell * 0.6, swell * 0.95, from);
				float shine = 1.0 - smoothstep(0.0, swell * 0.35, length(b - at - vec2(-0.3, 0.3) * swell));
				float out_ = 0.12 + 1.2 * max(life - 0.75, 0.0);
				float ring_ = (1.0 - smoothstep(0.0, 0.06, abs(from - out_))) * step(0.75, life) * (1.0 - smoothstep(0.78, 1.0, life));
				colour += (vec3(0.5, 0.52, 0.32) * lit * (rim * 0.55 + ring_ * 0.3) + sky * shine * step(life, 0.75) * 0.5) * there * keepFizz;
			}
			float froth = smoothstep(0.55, 0.8, WaterTorn(p * 3.1 + vec2(t * 0.15, 0.0))) * smoothstep(0.35, 0.9, fizz);
			colour = mix(colour, vec3(0.72, 0.73, 0.5) * lit, froth * 0.5 * keepFizz);
			float boil = smoothstep(0.38, 0.62, WaterTorn(p * 7.0 + vec2(t * 0.5, -t * 0.35)) + 0.25 * seethe - 0.1) * smoothstep(0.1, 0.6, seethe);
			// In bubbles, small ones packed among larger
			float lace = 0.0;
			for (int each = 0; each < 2; ++each)
			{
				vec2 foamAt = p * (each == 0 ? 17.0 : 38.0) + vec2(WaterNoise(p * 9.0 + vec2(t * 0.7, 0.0)), WaterNoise(p * 9.0 + vec2(5.0, -t * 0.6))) * 1.3;
				lace = max(lace, 1.0 - smoothstep(0.04, 0.24, WaterPlates(foamAt + vec2_splat(float(each) * 7.0))));
			}
			lace = mix(0.55, lace, WaterKeep(26.0, pixel));
			colour = mix(colour, vec3(0.7, 0.71, 0.45) * lit, boil * (0.36 + 0.4 * lace));
		}
		// The crust: in plates grown out from the shore and rafts broken off it
		float ragged = WaterTorn(p * 0.55 + vec2_splat(8.0));
		float shoreCrust = 1.0 - smoothstep(0.24, 0.44, depth + (ragged - 0.5) * 0.55);
		vec2 raftAt = q + vec2(t * 0.03, t * 0.02);
		float rafts = smoothstep(0.64, 0.68, WaterNoise(raftAt * 0.07 + vec2_splat(21.0)) * 0.72 + ragged * 0.28) * smoothstep(0.2, 0.6, depth);
		vec2 plateAt = mix(p, raftAt, step(shoreCrust, 0.5)) * 1.15 + (vec2(WaterNoise(p * 1.9), WaterNoise(p * 1.9 + vec2_splat(4.0))) - vec2_splat(0.5)) * 0.5;
		float seam = WaterPlates(plateAt);
		float crust = max(shoreCrust, rafts) * mix(0.85, smoothstep(0.03, 0.09, seam + (ragged - 0.5) * 0.04), WaterKeep(1.2, pixel));
		if (crust > 0.01)
		{
			float tone = WaterTorn(p * 0.8 + vec2_splat(14.0));
			vec3 sulphur = mix(vec3(0.42, 0.31, 0.045), vec3(0.44, 0.4, 0.22), smoothstep(0.4, 0.7, tone));
			sulphur = mix(sulphur, vec3(0.24, 0.11, 0.03), smoothstep(0.62, 0.8, WaterTorn(p * 0.4 + vec2_splat(3.0))) * 0.7);
			// Thicker in its middle than at its broken edge
			sulphur *= 0.72 + 0.4 * smoothstep(0.03, 0.4, seam) + 0.25 * (mix(0.5, WaterNoise(p * 9.0), WaterKeep(9.0, pixel)) - 0.5);
			colour = mix(colour, sulphur * lit, crust);
		}
		alpha = smoothstep(0.0, 0.07, depth + edgeShift * 0.4);
	}
	// Lava: a crust of cooled rock in plates, drifting slowly as it is carried
	else if (u_waterKind.x > 0.5 && u_waterKind.x < 1.5)
	{
		vec2 p = v_worldPos.xz;
		float tt = t * 0.04;
		// Its own pixel
		float area = sqrt(max(footprint.x * footprint.y, 1.0e-8));
		vec2 warp = vec2(WaterNoise(p * 0.05 + vec2(tt, 0.0)), WaterNoise(p * 0.05 - vec2(0.0, tt) + vec2_splat(5.0)));
		float plates = WaterNoise(p * 0.12 + warp * 3.0 + vec2(tt * 2.0, tt));
		// The fine churn and the cracks' wander only while big enough on the screen
		float keepFine = WaterKeep(0.9, area);
		float rough = WaterNoise(p * 0.9 + warp * 5.0 - vec2_splat(tt * 3.0));
		float fine = mix(0.5, rough, keepFine);
		float heat = smoothstep(0.0, 0.8, depth);
		vec2 wander = vec2(fine, mix(0.5, WaterNoise(p * 0.7 + vec2_splat(4.0)), WaterKeep(0.7, area))) * 0.35;
		float seam = WaterPlates(p * 0.22 + warp * 1.5 + vec2(tt * 1.5, tt * 0.7) + wander);
		float width = 0.025 + 0.08 * fine * fine * (0.4 + heat);
		float drawnWidth = max(width, area * 0.22 * 1.5);
		float crack = (1.0 - smoothstep(0.0, drawnWidth, seam)) * (width / drawnWidth) * smoothstep(0.15, 0.6, plates + 0.3 * heat);
		// The crust along a crack hot too, a dull red fading into the plate (it is thinnest there)
		float halo = exp(-seam / max(drawnWidth * 3.5, 1.0e-3)) * (1.0 - crack) * heat;
		// Here and there the crust gone altogether
		float crusted = mix(0.95, 0.7, heat);
		float open = smoothstep(crusted, crusted + 0.1, rough * 0.5 + plates * 0.5);
		float molten = max(crack * (0.45 + 0.55 * heat), open);
		// Far off, where the plates are only a few pixels, what glows on average and nothing finer
		float detail = WaterKeep(0.15, area);
		float patches = 0.3 + 1.5 * smoothstep(0.45, 0.85, plates + 0.15 * warp.x);
		molten = mix((0.03 + 0.045 * heat) * patches, molten, detail);
		halo *= detail;
		float churn = 0.8 + 0.2 * sin(t * 0.7 + plates * 12.0);
		// Far off, the dull red of most of it
		vec3 hot = mix(vec3(1.6, 0.22, 0.02), vec3(4.5, 1.5, 0.3), fine * heat * detail) * churn * (0.5 + 0.9 * heat);
		vec3 lit = u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * max(L.y, 0.0) * 0.6;
		// The crust black and glassy
		vec3 crust = vec3(0.03, 0.028, 0.027) * lit * (0.7 + 0.6 * fine) + hot * 0.006 + sky * fresnel * 0.12 + glint * 0.3
			+ vec3(0.5, 0.06, 0.005) * halo * (0.3 + 0.7 * churn) * 0.35;
		colour = mix(crust, hot, molten);
		// Along the shore, where the crust tears against the rock and the molten rock wells up between
		float shoreLine = (1.0 - smoothstep(0.03, 0.12, depth)) * smoothstep(0.5, 0.75, WaterNoise(p * 0.8 + vec2(tt * 4.0, 0.0))) * detail;
		colour = mix(colour, hot * 0.7, shoreLine * 0.6);
		alpha = smoothstep(0.0, 0.08, depth);
	}
	else if (u_waterKind.x > 2.5)
	{
		// A piece afloat keeps what it had in the sheet
		vec2 p = v_flow.x < -0.5 ? v_flow.yz : v_worldPos.xz;
		vec2 warp = vec2(WaterNoise(p * 0.017 + vec2(3.1, 7.4)), WaterNoise(p * 0.017 + vec2(9.2, 1.3))) * 22.0;
		vec2 q = vec2(p.x * 0.83 - p.y * 0.56, p.x * 0.56 + p.y * 0.83) + warp;
		// The snow on it, blown into drifts, swept bare between
		float drift = WaterNoise(q * 0.03) * 0.5 + WaterNoise(q * 0.09 + vec2_splat(4.0)) * 0.3 +
		              mix(0.5, WaterNoise(q * 0.37 + vec2_splat(9.0)), WaterKeep(0.37, pixel)) * 0.2;
		drift += (mix(0.5, WaterNoise(q * 1.9 + vec2_splat(6.0)), WaterKeep(1.9, pixel)) - 0.5) * 0.12;
		float snow = smoothstep(0.58, 0.66, drift);
		// Where it is thin: swept bare, black and clear (ThinIce)
		float weak = 0.0;
		float shatter = 0.0;
		float crushed = 0.0;
		float slopped = 0.0;
		for (int i = 0; i < 16; ++i)
		{
			if (float(i) < u_waterFogParams.w)
			{
				vec4 place = u_waterRipples[i];
				// Below nought, shot in sound ice: bare only as it breaks
				float bare = place.z < 0.0 ? 0.75 * smoothstep(0.0, 0.9, place.w) : 1.0;
				place.z = abs(place.z);
				vec2 from = p - place.xy;
				float d = length(from);
				if (d < place.z * 3.0)
				{
					float ragged = (WaterNoise(p * 0.7 + vec2_splat(3.3)) - 0.5) * min(1.6, place.z * 0.7);
					weak = max(weak, (1.0 - smoothstep(place.z * 0.8, place.z * 1.3, d + ragged)) * bare);
					float gone = place.w;
					if (gone > 0.01)
					{
						// Bruised pale as it is loaded, from the middle out
						float reached = smoothstep(0.0, 0.12, gone * 1.25 - 0.3 - d / max(place.z, 0.1) * 0.75 - WaterNoise(p * 0.9 + place.xy) * 0.35);
						shatter = max(shatter, reached * (1.0 - smoothstep(place.z * 0.6, place.z * 1.1, d)) * smoothstep(0.35, 0.75, WaterTorn(p * 2.6)));
						// Crushed white along what is left standing, water thrown over it
						if (gone > 0.99)
						{
							float torn = WaterTorn(p * 3.3 + vec2_splat(1.1));
							float by = 1.0 - smoothstep(place.z * 0.7, place.z * 1.08, d);
							crushed = max(crushed, by * smoothstep(0.4, 0.8, torn) * WaterKeep(2.0, pixel));
							slopped = max(slopped, 1.0 - smoothstep(place.z * 1.0, place.z * 1.7, d + (WaterTorn(p * 0.7) - 0.5) * 1.6));
						}
					}
				}
			}
		}
		snow *= 1.0 - weak * 0.95;
		// Frosted where it is thin, at the shore
		float thin = 1.0 - smoothstep(0.15, 1.6, depth);
		float frost = max(snow, thin * 0.75);
		// The clear: the water's dark through it, darker and bluer the deeper, milky in streaks
		vec3 clearIce = mix(vec3(0.16, 0.24, 0.28), vec3(0.035, 0.07, 0.1), smoothstep(0.5, 8.0, depth));
		float milk = WaterNoise(q * 0.21 + vec2_splat(2.0)) * mix(0.5, WaterNoise(q * 0.8), WaterKeep(0.8, pixel));
		clearIce = mix(clearIce, vec3(0.42, 0.5, 0.56), smoothstep(0.2, 0.55, milk) * 0.35);
		clearIce = mix(clearIce, vec3(0.018, 0.035, 0.05), weak * 0.75);
		// Bubbles caught in it
		float bubbles = 0.0;
		float keepBubbles = WaterKeep(5.0, pixel);
		if (keepBubbles > 0.0)
		{
			vec2 bc = q * 5.0;
			vec2 cell = floor(bc);
			vec2 at = cell + vec2(WaterHash(cell + vec2_splat(5.3)), WaterHash(cell + vec2_splat(1.7))) * 0.6 + vec2_splat(0.2);
			float r = 0.06 + 0.12 * WaterHash(cell + vec2_splat(9.1));
			bubbles = (1.0 - smoothstep(r * 0.6, r, length(bc - at))) * step(0.93, WaterHash(cell)) * keepBubbles * (1.0 - snow) *
			          smoothstep(0.4, 0.7, WaterNoise(q * 0.13 + vec2_splat(1.5)));
		}
		// The cracks
		vec2 jag = (vec2(WaterNoise(q * 0.45 + vec2_splat(2.2)), WaterNoise(q * 0.45 + vec2_splat(8.4))) - vec2_splat(0.5)) * 2.2 +
		           (vec2(WaterNoise(q * 1.7 + vec2_splat(4.1)), WaterNoise(q * 1.7 + vec2_splat(0.6))) - vec2_splat(0.5)) * 0.5 * WaterKeep(1.7, pixel);
		float plateA = WaterPlates((q + jag) * 0.07);
		float plateB = WaterPlates((q + jag) * 0.29 + vec2_splat(5.0));
		float wideA = max(0.0028, pixel * 0.07 * 1.2);
		float wideB = max(0.0045, pixel * 0.29 * 1.2);
		float crackA = (1.0 - smoothstep(0.0, wideA, plateA)) * (1.0 - smoothstep(0.012, 0.05, wideA));
		float crackB = (1.0 - smoothstep(0.0, wideB, plateB)) * (1.0 - smoothstep(0.02, 0.07, wideB)) * smoothstep(0.45, 0.65, WaterNoise(q * 0.05 + vec2_splat(7.0)));
		// Never one even line: opening and closing along it, and the break running down into the ice to one side
		float along = WaterNoise(q * 0.9 + vec2_splat(6.6)) * 0.6 + mix(0.5, WaterNoise(q * 4.3), WaterKeep(4.3, pixel)) * 0.4;
		float cracks = max(crackA * smoothstep(0.2, 0.62, along), crackB * 0.6 * smoothstep(0.32, 0.68, along)) * (1.0 - snow * 0.8);
		float planes = max((1.0 - smoothstep(0.0, 0.055, plateA)) * smoothstep(0.42, 0.75, WaterNoise(q * 0.6 + vec2_splat(12.0))),
		                   (1.0 - smoothstep(0.0, 0.07, plateB)) * smoothstep(0.55, 0.8, WaterNoise(q * 1.1 + vec2_splat(3.0))) * smoothstep(0.45, 0.65, WaterNoise(q * 0.05 + vec2_splat(7.0)))) *
		               mix(0.5, WaterNoise(q * 6.0 + vec2_splat(2.0)), WaterKeep(6.0, pixel)) * (1.0 - snow);
		vec3 ice = mix(clearIce, vec3(0.8, 0.85, 0.9), frost);
		ice = mix(ice, vec3(0.55, 0.66, 0.72), planes * 0.45);
		ice = mix(ice, vec3(0.75, 0.82, 0.88), cracks * 0.75);
		ice = mix(ice, vec3(0.3, 0.38, 0.43), shatter * 0.24);
		ice = mix(ice, vec3(0.85, 0.9, 0.95), bubbles * 0.35);
		ice *= 1.0 - 0.45 * slopped;
		ice = mix(ice, vec3(0.6, 0.78, 0.92), crushed * 0.2);
		vec3 lit = u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * max(L.y, 0.0) + onTop + torchHere * 0.5;
		// Its sheen: the clear glossy, never quite a mirror, the frost and the snow matt
		float keepTilt = WaterKeep(0.6, pixel);
		vec3 level = normalize(vec3((WaterNoise(q * 0.6) - 0.5) * 0.04 * keepTilt, 1.0, (WaterNoise(q * 0.6 + vec2_splat(3.0)) - 0.5) * 0.04 * keepTilt));
		float gloss = max(1.0 - frost, slopped * 0.9) * (1.0 - crushed * 0.8);
		float sheen = 0.02 + 0.98 * pow(1.0 - max(dot(level, V), 0.0), 5.0);
		vec3 Rf = reflect(-V, level);
		vec3 skyIn = mix(u_waterHorizon.rgb, u_waterSky.rgb, pow(clamp(Rf.y, 0.0, 1.0), 0.45));
		colour = mix(ice * lit, skyIn, sheen * mix(0.15, 0.8, gloss));
		float toSun = max(dot(Rf, L), 0.0);
		colour += u_waterSunColor.rgb * u_waterSun.w * (pow(toSun, 300.0) * 5.0 * gloss + pow(toSun, 12.0) * 0.08 * (0.3 + 0.7 * gloss));
		colour += ice * vec3(0.75, 0.8, 1.0) * flash * 0.8 + torchGlint * 0.5 * mix(0.3, 1.0, gloss);
		alpha = smoothstep(0.0, 0.04, depth) * 0.97;
		// From under it: what day comes through, the least under snow
		if (u_waterKind.y > 0.5)
		{
			vec3 day = u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * max(L.y, 0.0) * 0.5;
			float lets = mix(0.16, 0.04, snow) + 0.12 * weak + 0.05 * milk;
			colour = day * vec3(0.35, 0.72, 0.85) * lets + vec3(0.5, 0.75, 0.85) * day * max(cracks * 0.12, broken * 0.4) + vec3(0.4, 0.55, 0.6) * torchHere * 0.35;
			alpha = 1.0;
		}
	}

	// Falling or white water
	if (v_flow.x > 0.01 && u_waterKind.x < 0.5)
	{
		// Strands of it coming down, torn thinner toward its edges
		float u = v_flow.y;
		float pour1 = fract(t * 0.8 + stagger);
		float pour2 = fract(t * 0.8 + stagger + 0.5);
		float blend = 0.5 + 0.5 * cos(pour1 * 6.2831853);
		vec2 strands = vec2_splat(0.0);
		vec2 clumps = vec2_splat(0.0);
		for (int i = 0; i < 2; ++i)
		{
			float v = v_flow.z - (i == 0 ? pour1 : pour2) * 8.0 + float(i) * 17.0;
			float bent = u + (WaterNoise(vec2(u * 0.8 + 11.0, v * 0.16)) - 0.5) * 0.7 + float(i) * 5.0;
			float strand = WaterNoise(vec2(bent * 1.7, v * 0.13)) * 0.4 +
			               mix(0.5, WaterNoise(vec2(bent * 5.1 + 3.0, v * 0.3)), WaterKeep(5.1, pixel)) * 0.35 +
			               mix(0.5, WaterNoise(vec2(bent * 14.0 + 7.0, v * 0.9)), WaterKeep(14.0, pixel)) * 0.25;
			float clump = WaterNoise(vec2(bent * 0.9 + 2.0, v * 0.42)) * 0.6 + WaterNoise(vec2(bent * 2.6, v * 1.1 + 4.0)) * 0.4;
			if (i == 0) { strands.x = strand; clumps.x = clump; } else { strands.y = strand; clumps.y = clump; }
		}
		float strand = smoothstep(0.28, 0.72, mix(strands.x, strands.y, blend));
		float clump = smoothstep(0.42, 0.75, mix(clumps.x, clumps.y, blend));
		vec3 white = (u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * 0.3 + torchHere * 0.8) * 0.72;
		float thick = clamp(strand * 0.75 + clump * 0.45, 0.0, 1.0);
		vec3 pour = mix(body * 1.3 + white * 0.18, white, thick);
		float falling = smoothstep(0.9, 1.0, v_flow.x);
		float churn = smoothstep(0.02, 0.85, v_flow.x) * (1.0 - falling);
		float edge = smoothstep(0.0, 0.3 + 0.9 * (1.0 - strand), depth);
		// White water breaks up into patches as it runs on
		float patches = smoothstep(1.0 - churn, 1.25 - churn * 0.8, thick * 0.75 + broken * 0.5);
		colour = mix(colour, pour, max(falling, patches));
		alpha = mix(max(alpha, patches * 0.85 * smoothstep(0.0, 0.1, depth)), (0.35 + 0.6 * thick) * edge, falling);
	}

	// Frozen falling
	if (v_flow.x > 0.01 && u_waterKind.x > 2.5)
	{
		float u = v_flow.y;
		float down = v_flow.z;
		float columns = WaterNoise(vec2(u * 1.7, down * 0.04)) * 0.65 + WaterNoise(vec2(u * 4.5 + 2.0, down * 0.12)) * 0.35;
		float ridge = abs(fract(columns * 3.0) - 0.5) * 2.0;
		float clear = smoothstep(0.25, 0.75, WaterNoise(vec2(u * 0.6 + 7.0, down * 0.08)));
		vec3 core = vec3(0.32, 0.5, 0.62);
		vec3 rime = vec3(0.8, 0.86, 0.92);
		vec3 hung = mix(rime, core, clear * (1.0 - ridge) * 0.8) * mix(0.72, 1.08, ridge);
		vec3 lit = u_waterAmbient.rgb + u_waterSunColor.rgb * u_waterSun.w * (0.35 + 0.4 * ridge) + torchHere * 0.8;
		float falling = smoothstep(0.2, 0.8, v_flow.x);
		colour = mix(colour, hung * lit + torchGlint * 0.5, falling);
		alpha = mix(alpha, 0.97, falling);
	}

	// From under it
	// A crest over the eye too, but only its underside: the near face of a swell is seen from outside
	bool crestOver = u_waterKind.x < 0.5 && !flowing && v_flow.x < 0.01 && v_worldPos.y > u_waterEye.y + 0.02 && v_worldPos.y < u_waterEye.y + 3.0 &&
	                 dot(vec3(-v_wave.x, 1.0, -v_wave.y), V) < 0.0;
	if ((u_waterKind.y > 0.5 && u_waterKind.x < 2.5) || crestOver)
	{
		float waver = 0.85 + 0.3 * WaterNoise(v_worldPos.xz * 0.8 + slope * 3.0 + vec2(t * 0.4, -t * 0.3));
		// Under a roof, no day over it to come down through it
		colour = u_waterFog.rgb * mix(2.2, 1.15, u_waterKind.w) * waver + u_waterSunColor.rgb * u_waterSun.w * pow(max(dot(-V, L), 0.0), 40.0) * 0.6;
		// Looked up at steeply enough, the surface is a window on the world over it
		if (u_waterKind.w < 0.5)
		{
			vec3 look = -V;
			vec3 aloft = refract(look, -N, 1.33);
			float through = dot(aloft, aloft) > 1.0e-4 ? 1.0 : 0.0;
			float edge = smoothstep(0.6, 0.72, dot(look, N));
			vec3 skyIn = mix(u_waterHorizon.rgb, u_waterSky.rgb, pow(clamp(aloft.y, 0.0, 1.0), 0.45));
			// Its clouds
			vec2 cloudAt = aloft.xz / max(aloft.y, 0.15) * 2.2 + slope * 2.5 + vec2(t * 0.01, t * 0.006);
			float cloud = smoothstep(0.35, 0.95, WaterNoise(cloudAt) * 0.7 + WaterNoise(cloudAt * 1.7 + 5.0) * 0.3);
			skyIn = mix(skyIn, mix(u_waterHorizon.rgb, vec3_splat(1.0), 0.6) * (0.65 + 0.35 * u_waterSun.w), cloud * 0.45);
			skyIn += u_waterSunColor.rgb * u_waterSun.w * pow(max(dot(aloft, L), 0.0), 220.0) * 6.0;
			// Dimmer the deeper the eye
			float depth = max(v_worldPos.y - u_waterEye.y, 0.0);
			float reach = exp(-depth / max(u_waterLift.y, 1.0));
			vec3 window = skyIn * (0.55 + 0.45 * waver) * mix(0.35, 1.0, reach) + u_waterFog.rgb * 0.4;
			// Seen through the water between, its murk over it
			window = mix(window, u_waterFog.rgb * 1.8, clamp(0.3 + 0.45 * (1.0 - reach) + depth / max(u_waterTint.w * 6.0, 1.0), 0.0, 0.85));
			// Just inside its edge the brightest ring, the horizon's light
			vec3 mirror = u_waterFog.rgb * 0.8;
			colour = mix(mirror, mix(colour, window, 0.85), edge * through);
		}
		alpha = 0.95;
	}

	float hazeWay = far;
	if (u_waterHaze.x > 0.0)
	{
		float k = u_waterHaze.x;
		float eyeHigh = max(u_waterEye.y, 0.0);
		float pointHigh = max(v_worldPos.y, 0.0);
		float rise = (eyeHigh - pointHigh) * k;
		float thick = abs(rise) > 1.0e-3 ? (exp(-pointHigh * k) - exp(-eyeHigh * k)) / rise : exp(-pointHigh * k);
		hazeWay *= clamp(thick, 0.0, 1.0);
	}
	float fogAmount = clamp((hazeWay - u_waterFogParams.x) / max(u_waterFogParams.y - u_waterFogParams.x, 1.0e-4), 0.0, 1.0);
	colour = mix(colour, u_waterFog.rgb, fogAmount);
	// From under it, the torch's beam in the water between the eye and this
	if ((u_waterKind.y > 0.5 || crestOver) && u_waterTorchAt.w > 0.0 && u_waterLift.z > 0.001)
	{
		float medium = u_waterLift.w;
		float soak = max(u_waterLift.y * 0.5, 0.8);
		float reach = min(far, min(u_waterTorchAt.w, mix(30.0, 7.0, medium)));
		vec3 way = -toEye / max(far, 1.0e-4);
		vec3 aim = normalize(u_waterTorchAim.xyz);
		float lit = 0.0;
		for (int i = 0; i < 16; ++i)
		{
			float u = (float(i) + 0.5) / 16.0;
			float s = 0.5 + u * u * max(reach - 0.5, 0.0);
			vec3 fromLight = u_waterEye.xyz + way * s - u_waterTorchAt.xyz;
			float d = length(fromLight);
			float cone = clamp((dot(fromLight / max(d, 1.0e-3), aim) - u_waterTorchAim.w) / max(u_waterTorchLight.w - u_waterTorchAim.w, 1.0e-4), 0.0, 1.0);
			float window = clamp(1.0 - pow(d / max(u_waterTorchAt.w, 1.0e-3), 4.0), 0.0, 1.0);
			float absorbed = mix(1.0, exp(-2.0 * s / soak), medium);
			lit += cone * cone * window * absorbed * 2.0 * u / max(d * d, 9.0);
		}
		vec3 tint = mix(vec3_splat(1.0), vec3(0.55, 0.85, 1.0), medium);
		colour += u_waterTorchLight.rgb * tint * lit * (max(reach - 0.5, 0.0) / 16.0) * u_waterLift.z * 0.0035 * (1.0 + 1.2 * medium) * (1.0 - max(fogAmount, medium) * 0.5);
	}

	if (u_waterSunColor.w < 0.5)
	{
		colour *= max(u_waterAmbient.w, 0.0);
		colour = clamp((colour * (2.51 * colour + 0.03)) / (colour * (2.43 * colour + 0.59) + 0.14), 0.0, 1.0);
		colour = pow(colour, vec3_splat(1.0 / 2.2));
	}
	colour = mix(colour, mix(u_waterHaze.yzw, u_waterFog.rgb, fogAmount), rimFade);
	colour = mix(colour, u_waterFarHaze.rgb, FarHaze(far, u_waterEye.y, v_worldPos.y) * u_waterFarHaze.w * u_waterRim.z);
	if (u_waterStorm.z > 0.5)
	{
		vec4 storm = texture2DLod(s_waterStorm, gl_FragCoord.xy * u_waterStorm.xy, 0.0);
		colour = colour * storm.a + storm.rgb;
	}
	gl_FragColor = vec4(colour, clamp(alpha, 0.0, 1.0));
}
