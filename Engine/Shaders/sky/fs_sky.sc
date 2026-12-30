$input v_ray

#include <bgfx_shader.sh>

uniform vec4 u_skyZenith;
uniform vec4 u_skyHorizon; // rgb; w = how high the eye is over the air
uniform vec4 u_skyGround;
uniform vec4 u_skySun;
uniform vec4 u_skySunColor; // rgb, w = how bright
uniform vec4 u_skySun2;      // a second sun (a companion star)
uniform vec4 u_skySun2Color;
uniform vec4 u_skyGrade;
uniform vec4 u_skySpace;
uniform vec4 u_skyPlanet;
uniform vec4 u_skyAir;
// How it looks (Shaders/planet/planet_surface.sh)
uniform vec4 u_planetA;
uniform vec4 u_planetB;
uniform vec4 u_planetC;
uniform vec4 u_planetD;
uniform vec4 u_planetE;
// The rest of a system, further off
uniform vec4 u_skyBodies[24];
uniform vec4 u_skyRings;     // x, y = the planet's rings, inside and outside
uniform vec4 u_skyRingColor;
uniform vec4 u_skyClouds;    // x = how far it is closed over, y = the ice cloud over it, z = how far the cloud has drifted, w = lightning
uniform vec4 u_skyBolt;
uniform mat4 u_skyStarTurn;  // a world direction into the stars' own
uniform vec4 u_skyNebula;
uniform vec4 u_skyTorch[4];   // the torch, as fs_mesh has it (u_lights[0..3])
uniform vec4 u_skyUp;         // xyz = which way is up (Environment::skyUp)
uniform vec4 u_skyFog;
uniform vec4 u_skyOwnRings;

#include "planet/planet_surface.sh"

// The planet's own frame on the sky
void SkyPlanetFrame(vec3 toPlanet, out vec3 pole, out vec3 east, out vec3 third)
{
	vec3 across = cross(toPlanet, vec3(1.0, 0.0, 0.0));
	across = dot(across, across) < 0.01 ? cross(toPlanet, vec3(0.0, 0.0, 1.0)) : across;
	pole = normalize(normalize(across) - toPlanet * 0.38);
	east = normalize(cross(pole, toPlanet));
	third = cross(east, pole);
}

// Noise over directions, for the planet's ground and cloud and the faint band of the galaxy
float SkyHash(vec3 p)
{
	p = fract(p * 0.3183099 + vec3(0.71, 0.113, 0.419));
	p *= 17.0;
	return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float SkyNoise(vec3 p)
{
	vec3 i = floor(p);
	vec3 f = fract(p);
	// Eased in and out to the fifth power
	f = f * f * f * (f * (f * 6.0 - vec3_splat(15.0)) + vec3_splat(10.0));
	float a = SkyHash(i);
	float b = SkyHash(i + vec3(1.0, 0.0, 0.0));
	float c = SkyHash(i + vec3(0.0, 1.0, 0.0));
	float d = SkyHash(i + vec3(1.0, 1.0, 0.0));
	float e = SkyHash(i + vec3(0.0, 0.0, 1.0));
	float g = SkyHash(i + vec3(1.0, 0.0, 1.0));
	float h = SkyHash(i + vec3(0.0, 1.0, 1.0));
	float k = SkyHash(i + vec3(1.0, 1.0, 1.0));
	return mix(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), mix(mix(e, g, f.x), mix(h, k, f.x), f.y), f.z);
}

// A bolt's way across as it comes down: straight from one corner to the next, larger ones and smaller
float BoltCorners(float x, float seed)
{
	float i = floor(x);
	return mix(SkyHash(vec3(i, seed, 3.7)), SkyHash(vec3(i + 1.0, seed, 3.7)), x - i) - 0.5;
}

float BoltWay(float y, float seed)
{
	return BoltCorners(y * 4.0, seed) * 0.22 + BoltCorners(y * 13.0, seed + 1.0) * 0.075 + BoltCorners(y * 41.0, seed + 2.0) * 0.024 + BoltCorners(y * 117.0, seed + 3.0) * 0.008;
}

float BoltLine(float off, float wide)
{
	return exp(-off * off / (wide * wide)) * 5.0 + 0.55 * exp(-off / (wide * 5.0)) + 0.1 * exp(-off / (wide * 40.0));
}

// `at`: across and up, its top at 1. `down`: how far it has felt its way down, `bright`: how hard it strikes
vec3 SkyBolt(vec2 at, float pixel, float seed, float down, float bright)
{
	float wide = max(pixel * 0.9, 0.0016);
	float front = 1.0 - down;
	float slope = 1.35; // as steep as its corners are, for how far off it is rather than how far across
	float off = abs(at.x - BoltWay(at.y, seed)) / slope;
	// Under its foot, how far from that
	off = length(vec2(abs(at.y < front ? at.x - BoltWay(front, seed) : off * slope) / slope, max(front - at.y, 0.0)));
	float main = BoltLine(off, wide * mix(0.7, 1.15, min(bright, 1.0)));
	float side = 0.0;
	LOOP
	for (int i = 0; i < 7; ++i)
	{
		float own = seed + 11.0 + float(i) * 5.3;
		float from = 0.93 - 0.115 * float(i) - 0.08 * SkyHash(vec3(own, 1.0, 2.0));
		float reach = 0.1 + 0.26 * SkyHash(vec3(own, 5.0, 2.0));
		float along = (from - at.y) / reach;
		if (along > 0.0 && along < 1.0 && at.y > front)
		{
			float turn = SkyHash(vec3(own, 9.0, 4.0)) < 0.5 ? -1.0 : 1.0;
			float way = BoltWay(from, seed) + turn * (from - at.y) * (0.45 + 0.7 * SkyHash(vec3(own, 7.0, 4.0))) + (BoltWay(at.y * 1.7, own) - BoltWay(from * 1.7, own)) * 0.55;
			side = max(side, BoltLine(abs(at.x - way) / slope, wide * mix(0.8, 0.35, along)) * (1.0 - along * 0.75));
		}
	}
	// Dim and blue as it feels its way, its foot the brightest; then white all the way up
	float foot = exp(-max(at.y - front, 0.0) * 24.0) * step(0.001, front);
	vec3 feeling = vec3(0.45, 0.5, 1.0) * (main * (0.05 + 0.3 * foot) + side * 0.045) * step(0.001, down) * step(0.001, front);
	return feeling + vec3(0.86, 0.9, 1.0) * (main + side * 0.35 * min(bright, 1.0)) * bright;
}

float SkyFbm(vec3 p)
{
	float value = 0.0;
	float amount = 0.5;
	LOOP
	for (int octave = 0; octave < 5; ++octave)
	{
		value += amount * SkyNoise(p);
		// Turned between octaves
		p = mul(mat3(0.00, 0.80, 0.60, -0.80, 0.36, -0.48, -0.60, -0.48, 0.64), p) * 2.03 + vec3(1.7, 9.2, 3.1);
		amount *= 0.5;
	}
	return value;
}

// The same, finer still
float SkyFine(vec3 p, int octaves)
{
	float value = 0.0;
	float amount = 0.5;
	LOOP
	for (int octave = 0; octave < 8; ++octave)
	{
		if (octave >= octaves)
		{
			break;
		}
		value += amount * SkyNoise(p);
		p = mul(mat3(0.00, 0.80, 0.60, -0.80, 0.36, -0.48, -0.60, -0.48, 0.64), p) * 2.03 + vec3(1.7, 9.2, 3.1);
		amount *= 0.55;
	}
	return value;
}

// A star's colour by how hot it is, 0 to 1: most of them near white
vec3 StarColour(float hot)
{
	vec3 cool = mix(vec3(1.0, 0.56, 0.3), vec3(1.0, 0.86, 0.7), smoothstep(0.0, 0.3, hot));
	return mix(cool, mix(vec3(1.0, 0.97, 0.94), vec3(0.62, 0.75, 1.0), smoothstep(0.6, 1.0, hot)), smoothstep(0.25, 0.5, hot));
}

// One size of star, `many` to a unit of the sky. `share`: how many of the places for one have it, `power`: how few of them are bright.
// `turned`: how far across the ray goes in a pixel
vec3 StarLayer(vec3 ray, float turned, float many, float share, float power, float glow)
{
	vec3 p = ray * many;
	// No bigger than a pixel or so, the same light however it is spread
	float spread = many * sqrt(0.00035 * 0.00035 + 0.3 * turned * turned);
	float held = 0.00062 * many / spread;
	vec3 base = floor(p - vec3_splat(0.5));
	vec3 light = vec3_splat(0.0);
	LOOP
	for (int i = 0; i < 8; ++i)
	{
		vec3 cell = base + vec3(float(i & 1), float((i >> 1) & 1), float((i >> 2) & 1));
		float h = SkyHash(cell + vec3_splat(many));
		if (h < share)
		{
			vec3 jitter = vec3(SkyHash(cell + vec3_splat(7.1)), SkyHash(cell + vec3_splat(3.7)), SkyHash(cell + vec3_splat(11.3)));
			// Fixed in its cell, and on the sky itself
			vec3 centre = normalize(cell + vec3_splat(0.5) + (jitter - vec3_splat(0.5)) * 0.6) * many;
			// Each only as near the shell as its cell is
			float in_ = 1.0 - smoothstep(0.35, 0.5, abs(length(cell + vec3_splat(0.5)) - many));
			float bright = in_ * (0.03 + pow(SkyHash(cell + vec3_splat(2.9)), power) * 7.0);
			vec3 off = p - centre;
			float d = length(off);
			float star = exp(-d * d / (2.0 * spread * spread)) * held * held;
			star += glow * bright * exp(-d / (many * 0.0016)) * 0.006;
			light += StarColour(SkyHash(cell + vec3_splat(5.3))) * star * bright;
		}
	}
	return light;
}

// A star from space, with no air to spread it: a small hard disc darker and redder at its rim, and its light spilled round it as an eye sees a light far too bright
// to look at. `wide`: its radius on the sky; `shown`: how much of it nothing is in front of
vec3 SpaceSun(vec3 ray, vec3 way, float wide, vec3 tint, float power, float shown)
{
	float angle = acos(clamp(dot(ray, way), -1.0, 1.0));
	float pixel = max(length(fwidth(ray)), 0.00005);
	float r = max(wide, pixel * 2.5);
	float mu = sqrt(max(1.0 - (angle / r) * (angle / r), 0.0));
	float disc = 1.0 - smoothstep(r - pixel, r + pixel, angle);
	vec3 white = mix(tint, vec3(1.0, 0.985, 0.96), 0.72);
	vec3 face = mix(tint * vec3(1.0, 0.8, 0.62), white, 0.35 + 0.65 * mu) * (0.5 + 0.5 * mu);
	float off = max(angle - r, 0.0);
	float near = exp(-off / (r * 0.7 + pixel * 2.0));
	float glare = near * 6.0 + exp(-off / (r * 2.6 + 0.003)) * 0.7 + exp(-off / 0.035) * 0.1 + exp(-off / 0.12) * 0.018;
	return (face * disc * 90.0 * shown + mix(tint, white, near) * glare * (0.03 + 0.97 * shown)) * power;
}

// The sky as it is seen from somewhere in a galaxy. `turned`: how far across the ray goes in a pixel
vec3 SkyStars(vec3 ray, float turned)
{
	vec3 plane = normalize(vec3(0.35, 0.82, 0.45));
	vec3 core = normalize(cross(plane, vec3(0.2, 0.1, 0.97)));
	vec3 bend = vec3(SkyNoise(ray * 2.3), SkyNoise(ray * 2.3 + vec3_splat(5.2)), SkyNoise(ray * 2.3 + vec3_splat(9.7))) - vec3_splat(0.5);
	float across = dot(ray, plane) + bend.x * 0.09;
	float toCore = dot(ray, core);
	float near = smoothstep(-0.5, 1.0, toCore);
	// Its disc, thicker and brighter towards its middle, and the bulge there
	float disc = exp(-abs(across) / mix(0.075, 0.13, near)) * mix(0.25, 1.0, near * near);
	float bulge = exp(-(across * across * 26.0 + max(1.0 - toCore, 0.0) * 7.0));
	float crowds = SkyFine(ray * 5.0 + bend * 1.6, 7);
	float light = (disc * 0.75 + bulge * 0.95) * (0.25 + 1.5 * smoothstep(0.3, 0.8, crowds));
	// The dust before it, in lanes and threads along its middle, reddening what comes through
	vec3 q = ray + bend * 0.12;
	float lanes = SkyFine((q - plane * dot(q, plane)) * 6.0 + plane * (across * 17.0) + vec3(4.1, 1.7, 2.2), 8);
	float threads = 1.0 - abs(SkyFine(q * 13.0 + vec3(8.3, 2.9, 6.1), 6) * 2.0 - 1.0);
	float dust = smoothstep(0.42, 0.78, lanes + (threads - 0.7) * 0.35) * exp(-across * across * 85.0) * 4.2 * (0.35 + 0.65 * near);
	vec3 through = exp(-dust * vec3(0.72, 1.0, 1.4));
	vec3 tint = mix(vec3(0.66, 0.76, 1.0), vec3(1.0, 0.82, 0.6), clamp(bulge * 1.3 + near * 0.35, 0.0, 1.0));
	vec3 sky = tint * light * 0.14 * through;
	// Where new stars light the gas round them, small and only by the dust
	float lit = smoothstep(0.72, 0.9, SkyFine(ray * 9.0 + vec3(2.2, 6.4, 1.8), 5)) * exp(-across * across * 60.0);
	sky += vec3(1.0, 0.26, 0.34) * lit * 0.07 * (0.4 + 0.6 * crowds);
	float shown = (through.x + through.y) * 0.5;
	// Its stars: a very few bright, thousands faint, and past counting where it is thickest
	sky += StarLayer(ray, turned, 34.0, 0.14, 22.0, 1.0) * 1.1;
	sky += StarLayer(ray, turned, 120.0, 0.07 + 0.1 * light * shown, 18.0, 0.2) * 0.45;
	sky += StarLayer(ray, turned, 330.0, 0.08 + 0.6 * min(light, 1.0) * shown, 9.0, 0.0) * (0.05 + 0.07 * shown);
	// The nebula: thin gas in folds and threads, dark dust across it, nothing where it is thinnest
	if (u_skyNebula.w > 0.001)
	{
		vec3 at = ray * 1.9 + vec3_splat(u_skyRings.w);
		vec3 fold = vec3(SkyFine(at * 1.3, 4), SkyFine(at * 1.3 + vec3_splat(3.1), 4), SkyFine(at * 1.3 + vec3_splat(6.7), 4)) - vec3_splat(0.47);
		float shape = SkyFine(at + fold * 1.7, 8);
		float body = smoothstep(0.5, 0.86, shape);
		float wisps = pow(1.0 - abs(SkyFine(at * 3.1 + fold * 3.4, 7) * 1.9 - 1.0), 5.0);
		float dark = smoothstep(0.5, 0.75, SkyFine(at * 2.4 + fold * 2.6 + vec3_splat(12.4), 7));
		vec3 inner = mix(u_skyNebula.rgb, vec3(0.75, 0.85, 1.0), 0.35);
		vec3 outer = mix(u_skyNebula.rgb * vec3(1.0, 0.55, 0.6), vec3(0.8, 0.22, 0.2), 0.3);
		vec3 gas = mix(outer, inner, smoothstep(0.1, 0.8, body)) * body * (0.35 + 1.1 * wisps);
		sky = sky * (1.0 - 0.55 * body * dark) + gas * (1.0 - 0.82 * dark) * u_skyNebula.w * 0.085;
	}
	return sky;
}

#include "sky/sky_sights.sh"

uniform vec4 u_skyHider; // the world over the sun, from the ground: towards it, how big

void main()
{
	vec3 ray = normalize(v_ray);

	// Two gradients meeting at the horizon
	float level = dot(ray, u_skyUp.xyz);
	float up = level + max(u_skyGrade.z, 0.0);
	float height = pow(clamp(up, 0.0, 1.0), 0.45);
	// High up the air is a band low over the horizon, a few degrees of it
	height = mix(height, 1.0 - exp(-max(up, 0.0) * 26.0), smoothstep(0.2, 1.0, u_skyHorizon.w));
	vec3 color = mix(u_skyHorizon.rgb, u_skyZenith.rgb, height);
	// Below the horizon it turns towards the ground colour over a few degrees
	color = mix(color, mix(u_skyGround.rgb, u_skyFog.rgb, 0.9), clamp(-up * 30.0, 0.0, 1.0));

	// The sun, as a glow
	float toSun = max(dot(ray, normalize(u_skySun.xyz)), 0.0);
	float offSun = acos(clamp(toSun, -1.0, 1.0));
	float sunPixel = max(length(fwidth(ray)), 0.00005);
	// Its disc, too bright to look at, and the air round it lit by it, strongest close in
	// A little over its size
	float sunWide = clamp(u_skyRings.z, 0.0065, 0.03);
	float sunFace = 1.0 - smoothstep(sunWide - sunPixel, sunWide + sunPixel, offSun);
	float offEdge = max(offSun - sunWide, 0.0);
	float aureole = exp(-offEdge / (sunWide * 1.6)) * 1.3 + exp(-offEdge / 0.045) * 0.34 + exp(-offEdge / 0.16) * 0.11 + exp(-offEdge / 0.55) * 0.035;
	vec3 sunWhite = mix(u_skySunColor.rgb, vec3(1.0, 0.97, 0.9), 0.55);
	// In space there is no horizon and no air to light
	float inSpace = step(0.001, u_skySpace.x) * (1.0 - smoothstep(0.0, 0.25, u_skyAir.w));
	// Through air at night the sky is still a sky
	color += u_skyAir.rgb * (0.035 * u_skyAir.w * u_skySpace.x) * exp(-max(up, 0.0) * 7.0) * step(-0.05, up);
	color = mix(color, vec3(0.0006, 0.0007, 0.001), inSpace);
	// Through a storm's haze, a pale smudge
	float haze = clamp(u_skyZenith.w, 0.0, 1.0);
	float spread = pow(toSun, max(u_skySun.w, 1.0) * 0.08);
	// Behind another world, only the thin light round it, in streamers, and what of its face is past the edge
	float hidden = clamp(u_skyRingColor.w, 0.0, 1.0);
	aureole *= 1.0 - 0.97 * hidden;
	// No sun through a sky closed over
	float open = 1.0 - clamp(u_skyClouds.x, 0.0, 1.0);
	sunFace *= open * open;
	aureole *= open;
	vec3 sunSide = normalize(cross(normalize(u_skySun.xyz), vec3(0.13, 1.0, 0.07)));
	vec3 sunTop = cross(sunSide, normalize(u_skySun.xyz));
	vec2 fromSun = vec2(dot(ray, sunSide), dot(ray, sunTop));
	vec2 roundSun = normalize(fromSun + vec2_splat(1.0e-6));
	// The world over it, as much bigger as the sun is drawn
	float uncovered = 1.0;
	if (u_skyHider.w > 0.0 && dot(u_skyHider.xyz, u_skySun.xyz) > 0.0)
	{
		float grown = sunWide / max(u_skyRings.z, 0.0005);
		float edge = u_skyHider.w * grown;
		uncovered = smoothstep(edge - sunPixel, edge + sunPixel, length(fromSun - vec2(dot(u_skyHider.xyz, sunSide), dot(u_skyHider.xyz, sunTop)) * grown));
	}
	sunFace *= uncovered;
	float streamers = 1.0;
	float corona = 0.0;
	BRANCH if (offSun < sunWide * 14.0 + 0.2)
	{
		streamers = 0.55 + 0.9 * SkyFbm(vec3(roundSun * 5.0, 3.7));
		corona = smoothstep(0.86, 1.0, hidden) * uncovered * (exp(-offEdge / (sunWide * 0.45)) * 0.75 + exp(-offEdge / (sunWide * 2.4)) * 0.3 * streamers * streamers);
	}
	vec3 sunBehind = (sunWhite * sunFace * 24.0 * (1.0 - haze) + vec3(0.86, 0.92, 1.0) * corona * (1.0 - haze)) * u_skySunColor.w * clamp(up * 4.0 + 0.4, 0.0, 1.0) * step(0.001, u_skySun.w) * (1.0 - inSpace);
	color += sunBehind;
	vec3 sunLight = mix(mix(u_skySunColor.rgb, sunWhite, exp(-offEdge / 0.05)) * aureole, u_skySunColor.rgb * spread * 0.12, haze);
	color += sunLight * u_skySunColor.w * clamp(up * 4.0 + 0.4, 0.0, 1.0) * step(0.001, u_skySun.w) * (1.0 - inSpace);
	// Sunset and sunrise, through air
	BRANCH if (u_skyAir.w > 0.01 && inSpace < 1.0)
	{
		vec3 sunWay = normalize(u_skySun.xyz);
		float sunUp = dot(sunWay, u_skyUp.xyz);
		vec3 flatRay = normalize(ray - u_skyUp.xyz * level + vec3_splat(1.0e-5));
		vec3 flatSun = normalize(sunWay - u_skyUp.xyz * sunUp + vec3_splat(1.0e-5));
		float round = dot(flatRay, flatSun) * 0.5 + 0.5;
		// The air up there is lit a good while after the ground is not
		float still = smoothstep(-0.27, 0.0, sunUp);
		float low = smoothstep(0.45, 0.04, sunUp) * still;
		float set = smoothstep(0.03, -0.17, sunUp);
		// What is left of white light after so much of this air: gold, then red
		vec3 taken = pow(max(u_skyAir.rgb, vec3_splat(0.02)), vec3_splat(2.5));
		taken /= max((taken.r + taken.g + taken.b) / 3.0, 1.0e-4);
		vec3 gold = exp(-taken * mix(0.85, 1.25, set));
		vec3 red = exp(-taken * mix(1.9, 2.9, set));
		gold /= max(gold.r, max(gold.g, gold.b));
		red /= max(red.r, max(red.g, red.b));
		float high = max(up, 0.0);
		float air = clamp(u_skyAir.w * 1.5, 0.0, 1.0) * (1.0 - haze * 0.85) * (1.0 - inSpace) * smoothstep(-0.04, 0.0, up);
		float band = exp(-high * mix(8.0, 11.0, set));
		float over = exp(-high * mix(3.6, 4.6, set));
		float side = 0.08 + 0.92 * pow(round, 5.0);
		color += (red * band * 0.95 + gold * max(over - band, 0.0) * 0.5) * (low * side * air * mix(0.75, 0.42, set));
		color += gold * (pow(toSun, 9.0) * 0.28 * low * air * (1.0 - set));
		// Opposite, the world's own shadow going up into the air, rose over it
		float rise = 0.03 + 0.5 * max(-sunUp, 0.0);
		float away = pow(1.0 - round, 1.5) * low * smoothstep(0.08, -0.03, sunUp) * air;
		color += vec3(0.5, 0.26, 0.3) * (exp(-pow((high - rise - 0.07) / 0.06, 2.0)) * away * 0.15);
		color *= 1.0 - 0.3 * away * smoothstep(rise + 0.03, rise - 0.03, high);

		// Ice cloud very high up, combed out by the wind
		BRANCH if (up > 0.015 && haze < 0.95 && u_skyClouds.y > 0.01)
		{
			float when = u_skyClouds.z * 0.000013;
			// Along the wind the cloud under it goes on, slower for being so much higher
			vec2 wind = vec2(0.9439, 0.3304);
			vec2 flat = ray.xz / (up + 0.1);
			vec2 at = vec2(dot(flat, wind) + u_skyClouds.z * 0.00013, dot(flat, vec2(-wind.y, wind.x)));
			vec2 bent = (vec2(SkyNoise(vec3(at * 0.9, when * 5.0)), SkyNoise(vec3(at.yx * 0.9 + vec2_splat(4.3), when * 5.0))) - vec2_splat(0.5)) * 0.42;
			at += bent;
			float combed = SkyFbm(vec3(at.x * 0.7, at.y * 3.1, when * 9.0 + 1.7));
			float sheet = SkyNoise(vec3(at * 0.55 + vec2_splat(when * 11.0), 7.1));
			float ice = smoothstep(0.46, 0.92, combed + (sheet - 0.5) * 0.85 + (SkyNoise(vec3(when * 17.0, 3.3, 8.1)) - 0.62) * 0.6) * smoothstep(0.015, 0.16, up) * (0.4 + 0.6 * sheet);
			float daylight = smoothstep(-0.12, 0.12, sunUp);
			vec3 onIce = mix(red, mix(gold, vec3_splat(1.0), smoothstep(0.1, 0.4, sunUp)), smoothstep(-0.12, 0.1, sunUp));
			vec3 lit = onIce * (0.62 * smoothstep(-0.2, 0.02, sunUp) * (1.0 - 0.94 * hidden) * (0.55 + 0.45 * round + 0.6 * pow(toSun, 12.0) * daylight)) + color * 0.6;
			color = mix(color, max(lit, color), ice * 0.62 * u_skyClouds.y * (1.0 - smoothstep(0.03, 0.4, u_skyHorizon.w)) * (1.0 - haze) * (1.0 - inSpace) * smoothstep(0.02, 0.3, u_skyAir.w));
		}
	}
	// In space, as big as the star really is from here
	if (inSpace > 0.001)
	{
		color += (SpaceSun(ray, normalize(u_skySun.xyz), u_skyRings.z, u_skySunColor.rgb, u_skySunColor.w, 1.0 - hidden) + mix(u_skySunColor.rgb, vec3(1.0, 0.98, 0.95), 0.75) * corona * u_skySunColor.w) * inSpace;
	}

	// A second sun, where the system has a companion star (u_skySun2)
	if (u_skySun2.w > 0.0 && u_skySun2Color.w > 0.0)
	{
		vec3 sun2Dir = normalize(u_skySun2.xyz);
		float to2 = max(dot(ray, sun2Dir), 0.0);
		float sharp2 = max(u_skySun.w, 1.0);
		float pixel2 = max(length(fwidth(ray)), 0.00005);
		float angle2 = acos(clamp(dot(ray, sun2Dir), -1.0, 1.0));
		float r2 = max(u_skySun2.w, pixel2 * 1.8);
		float disc2 = 1.0 - smoothstep(r2 - pixel2, r2 + pixel2, angle2);
		float above2 = clamp(dot(sun2Dir, vec3(0.0, 1.0, 0.0)) * 4.0 + 0.4, 0.0, 1.0) * clamp(up * 4.0 + 0.4, 0.0, 1.0);
		vec3 glow2 = u_skySun2Color.rgb * u_skySun2Color.w * mix(pow(to2, sharp2 * 1.6) * 0.25 + pow(to2, sharp2 * 40.0), pow(to2, sharp2 * 0.1) * 0.08, haze);
		vec3 face2 = mix(u_skySun2Color.rgb, vec3(1.0, 0.99, 0.97), 0.6) * disc2 * u_skySun2Color.w;
		color += (glow2 + face2 * 6.0 * (1.0 - haze)) * above2 * (1.0 - inSpace);
		// Far off it is still a sun, and not one more star
		color += SpaceSun(ray, sun2Dir, u_skySun2.w, u_skySun2Color.rgb, 0.55 * pow(min(u_skySun2Color.w / 0.55, 1.0), 0.4), 1.0) * inSpace;
	}

	// A planet: a sphere one unit away, as big on the sky as it is asked to be, lit by the sun
	float starsShow = 1.0;
	// Seen up through air, what lies beyond it
	float transmit = mix(1.0, mix(0.3, 0.8, smoothstep(0.0, 0.35, up)), clamp(u_skyAir.w * 2.0, 0.0, 1.0)) * (1.0 - haze);
	transmit = mix(transmit, 1.0, inSpace);
	if (u_skySpace.y > 0.0)
	{
		vec3 toPlanet = normalize(u_skyPlanet.xyz);
		vec3 towardsSun = normalize(u_skySun.xyz);
		vec3 air = mix(u_planetE.rgb, vec3(1.0, 0.68, 0.36), u_skyPlanet.w) * u_skySpace.z;
		float radius = sin(u_skySpace.y);
		float along = dot(ray, toPlanet);
		float hit = along * along - (1.0 - radius * radius);
		if (hit > 0.0 && along > 0.0)
		{
			vec3 normal = (ray * (along - sqrt(hit)) - toPlanet) / radius;
			float lit = dot(normal, towardsSun);
			// Its ground, seas, ice and cloud, as the system map draws it
			float sea = 0.0;
			// In the planet's own frame, its poles at the top and bottom of it as seen
			vec3 pole;
			vec3 east;
			vec3 third;
			SkyPlanetFrame(toPlanet, pole, east, third);
			vec3 local = vec3(dot(normal, east), dot(normal, pole), dot(normal, third));
			vec4 surface = PlanetAlbedo(local, u_planetA, u_planetB, u_planetC, u_planetD, u_planetE.w, 0.0, 0.0, sea);
			// The lie of the land in the light
			vec3 bumped = PlanetBump(local, u_planetA, u_planetD, u_planetE.w, 1.0, 0.0);
			vec3 bumpedWorld = normalize(east * bumped.x + pole * bumped.y + third * bumped.z);
			float relief = clamp(1.0 + (dot(bumpedWorld, towardsSun) - lit) * 1.3, 0.6, 1.35);
			vec3 ground = mix(surface.rgb * relief, u_planetD.rgb, surface.w);
			// The shadow of its own rings across its face
			float ringShade = 1.0;
			if (u_skyRings.y > 0.0)
			{
				float sunUp = dot(towardsSun, pole);
				float tRing = abs(sunUp) > 0.0001 ? -dot(normal, pole) / sunUp : -1.0;
				if (tRing > 0.0)
				{
					float rr = length(normal + towardsSun * tRing);
					float outerR = min(u_skyRings.y, 0.8 / max(radius, 0.001));
					float innerR = u_skyRings.x * outerR / max(u_skyRings.y, 0.001);
					float acrossShade = (rr - innerR) / max(outerR - innerR, 0.001);
					ringShade = acrossShade > 0.0 && acrossShade < 1.0 ? 1.0 - 0.85 * PlanetRingThick(acrossShade, u_planetE.w, 0.004) : 1.0;
				}
			}
			vec3 planet = ground * smoothstep(-0.05, 0.4, lit) * u_skySunColor.w * 1.6 * ringShade;
			// Seen from on it
			float onIt = smoothstep(-0.9, -0.97, toPlanet.y);
			planet += ground * u_skyGround.rgb * 2.2 * onIt;
			planet = mix(planet, u_skyFog.rgb, mix(0.85, 0.97, clamp(u_skyGround.w, 0.0, 1.0)) * onIt);
			planet += u_skySunColor.rgb * u_skySunColor.w * pow(max(dot(reflect(-towardsSun, normal), -ray), 0.0), 60.0) * sea *
					  (1.0 - surface.w) * step(0.0, lit) * 0.6;
			float edge = pow(1.0 - max(dot(normal, -ray), 0.0), 4.0);
			planet += air * edge * smoothstep(-0.25, 0.25, lit);
			// Its night side is a disc
			float night = 1.0 - smoothstep(-0.05, 0.4, lit);
			color = max(color - sunBehind, vec3_splat(0.0));
			sunBehind = vec3_splat(0.0);
			vec3 behind = color * (1.0 - inSpace) * (1.0 - 0.45 * night * transmit) + planet * max(u_skySpace.w, 0.0) * transmit;
			// Seen from on it, the world below in place of the sky's own below the horizon
			color = mix(behind, mix(color, planet * max(u_skySpace.w, 0.0), transmit), onIt);
			starsShow = 0.0;
		}
		else
		{
			float beyond = max(acos(clamp(along, -1.0, 1.0)) - u_skySpace.y, 0.0) / max(u_skySpace.y * 0.035, 0.0001);
			vec3 edgeDirection = normalize(ray - toPlanet * along);
			color += air * exp(-beyond) * 0.6 * max(u_skySpace.w, 0.0) * smoothstep(-0.3, 0.3, dot(edgeDirection, towardsSun));
			// The sun behind it, its light bent red through the air all round its edge
			color += vec3(1.0, 0.36, 0.13) * (exp(-beyond * 1.6) * hidden * clamp(u_skySpace.z * 1.5, 0.0, 1.0) * 0.9 * u_skySunColor.w * max(u_skySpace.w, 0.0) * transmit);
		}
		// Its rings, in front of it or behind it, through them the stars
		if (u_skyRings.y > 0.0)
		{
			vec3 pole;
			vec3 east;
			vec3 third;
			SkyPlanetFrame(toPlanet, pole, east, third);
			float facing = dot(ray, pole);
			if (abs(facing) > 0.00001)
			{
				float t = dot(toPlanet, pole) / facing;
				float planetT = (hit > 0.0 && along > 0.0) ? along - sqrt(hit) : 1.0e9;
				if (t > 0.0 && t < planetT)
				{
					vec3 at = ray * t;
					float r = length(at - toPlanet) / radius;
					// No further out than most of the way to the eye
					float outer = min(u_skyRings.y, 0.8 / max(radius, 0.001));
					float inner = u_skyRings.x * outer / max(u_skyRings.y, 0.001);
					if (r > inner && r < outer)
					{
						float across = (r - inner) / max(outer - inner, 0.001);
						float bands = PlanetRingThick(across, u_planetE.w, fwidth(across));
						float edgeOn = smoothstep(0.01, 0.08, abs(facing));
						float alpha = min(bands * 1.1, 0.95) * edgeOn;
						vec3 q = toPlanet - at;
						float sunAlong = dot(q, towardsSun);
						float shadowed = sunAlong > 0.0 && length(q - towardsSun * sunAlong) < radius ? 1.0 : 0.0;
						float light = (0.35 + 0.65 * abs(dot(pole, towardsSun))) * (1.0 - shadowed * 0.92);
						vec3 ringColour = u_skyRingColor.rgb * (0.75 + 0.5 * bands) * light * u_skySunColor.w * 1.6;
						alpha *= transmit;
						color = mix(color, ringColour * max(u_skySpace.w, 0.0), alpha);
						starsShow *= 1.0 - alpha;
					}
				}
			}
		}
	}
	// The other planets and moons
	if (starsShow > 0.5 && u_skySpace.x > 0.001)
	{
		vec3 towardsLight = normalize(u_skySun.xyz);
		// Next to nothing of the small ones by day
		float byDay = 1.0 - 0.94 * smoothstep(-0.12, 0.06, dot(towardsLight, u_skyUp.xyz)) * clamp(u_skyAir.w * 1.5, 0.0, 1.0) * (1.0 - inSpace);
		float pixelAngle = max(length(fwidth(ray)), 0.00005);
		LOOP
		for (int i = 0; i < 12; ++i)
		{
			vec4 place = u_skyBodies[i * 2];
			if (place.w <= 0.0)
			{
				continue;
			}
			vec4 look = u_skyBodies[i * 2 + 1];
			vec3 toBody = normalize(place.xyz);
			float bodyRadius = sin(place.w);
			float bodyAlong = dot(ray, toBody);
			float bodyHit = bodyAlong * bodyAlong - (1.0 - bodyRadius * bodyRadius);
			// Smaller than a pixel or two it is a point (below)
			if (bodyHit > 0.0 && bodyAlong > 0.0 && place.w > pixelAngle * 1.5)
			{
				vec3 bodyNormal = (ray * (bodyAlong - sqrt(bodyHit)) - toBody) / bodyRadius;
				float bodyLit = dot(bodyNormal, towardsLight);
				// Not a flat disc
				float seed = dot(look.rgb, vec3(17.3, 31.7, 7.9));
				float mottle = SkyFbm(bodyNormal * 3.5 + vec3_splat(seed));
				float fine = SkyFbm(bodyNormal * 11.0 + vec3_splat(seed * 1.7));
				vec3 albedo = look.rgb * (0.78 + 0.5 * (mottle - 0.5) + 0.25 * (fine - 0.5));
				if (look.w < 0.05)
				{
					albedo *= mix(0.6, 1.0, smoothstep(0.42, 0.58, SkyFbm(bodyNormal * 2.2 + vec3_splat(seed * 3.1))));
				}
				else
				{
					float swirl = SkyFbm(vec3(bodyNormal.x * 4.0, bodyNormal.y * 9.0, bodyNormal.z * 4.0) + vec3_splat(seed * 0.7));
					albedo = mix(albedo, vec3_splat(0.92), smoothstep(0.55, 0.75, swirl) * min(look.w * 2.0, 0.7));
				}
				albedo *= 0.65 + 0.35 * max(dot(bodyNormal, -ray), 0.0);
				vec3 shade = albedo * (smoothstep(-0.08, 0.35, bodyLit) * u_skySunColor.w * 1.8 + 0.01);
				shade += vec3(0.4, 0.6, 1.0) * look.w * pow(1.0 - max(dot(bodyNormal, -ray), 0.0), 3.0) * smoothstep(-0.2, 0.3, bodyLit);
				color = max(color - sunBehind, vec3_splat(0.0)) * (1.0 - inSpace) + shade * max(u_skySpace.w, 0.0) * transmit;
				starsShow = 0.0;
				sunBehind = vec3_splat(0.0);
			}
			else
			{
				float angle = acos(clamp(bodyAlong, -1.0, 1.0));
				float bright = length(place.xyz);
				// How much of its face is lit, seen from here
				float phase = max(dot(toBody, towardsLight) * -0.5 + 0.5, 0.12);
				vec3 tint = mix(look.rgb, vec3_splat(1.0), 0.35);
				// A point, spread over at least a pixel and a half so it never flickers
				float spread = max(pixelAngle * 0.9, place.w);
				float glint = exp(-angle * angle / (2.0 * spread * spread)) * (1.0 - smoothstep(1.0, 3.0, place.w / pixelAngle));
				float halo = exp(-max(angle - place.w, 0.0) / (pixelAngle * 5.0 + place.w * 1.5));
				color += tint * (glint * 2.2 + halo * 0.07) * bright * phase * max(u_skySpace.w, 0.0) * transmit * byDay;
			}
		}
	}
	// The rings of the world underfoot, from its ground
	if (u_skyOwnRings.w > 0.5 && u_skyRings.y > 0.0 && up > 0.0)
	{
		vec3 pole = normalize(u_skyOwnRings.xyz);
		// The world's middle, a radius below (in its radii)
		vec3 centre = vec3(0.0, -1.0, 0.0);
		float facing = dot(ray, pole);
		float t = abs(facing) > 0.00001 ? dot(centre, pole) / facing : -1.0;
		if (t > 0.0)
		{
			vec3 at = ray * t;
			float r = length(at - centre);
			if (r > u_skyRings.x && r < u_skyRings.y)
			{
				float across = (r - u_skyRings.x) / max(u_skyRings.y - u_skyRings.x, 0.001);
				float bands = PlanetRingThick(across, u_planetE.w, fwidth(across));
				float alpha = min(bands * 1.1, 0.95);
				vec3 sunWay = normalize(u_skySun.xyz);
				vec3 q = centre - at;
				float sunAlong = dot(q, sunWay);
				float shadowed = sunAlong > 0.0 && length(q - sunWay * sunAlong) < 1.0 ? 1.0 : 0.0;
				float light = (0.35 + 0.65 * abs(dot(pole, sunWay))) * (1.0 - shadowed * 0.92);
				vec3 ringColour = u_skyRingColor.rgb * (0.75 + 0.5 * bands) * light * u_skySunColor.w * 1.6;
				color += ringColour * alpha * (1.0 - 0.8 * haze) * smoothstep(0.0, 0.04, up);
				starsShow *= 1.0 - alpha;
			}
		}
	}
	// Seen through air the stars dim and go low down, where there is the most of it to look through
	float through = mix(1.0, smoothstep(-0.02, 0.35, up), clamp(u_skyAir.w * 4.0, 0.0, 1.0));
	// In space, none near the sun
	float nearSun = acos(clamp(dot(ray, normalize(u_skySun.xyz)), -1.0, 1.0));
	float starsNearSun = mix(1.0, smoothstep(0.08, 0.7, nearSun), inSpace * step(0.0, u_skySunColor.w - 0.01));
	float starry = u_skySpace.x * starsShow * starsNearSun * max(u_skySpace.w, 0.0) * through * (1.0 - haze) * (1.0 - smoothstep(0.7, 0.95, u_skyClouds.x));
	float turned = length(fwidth(ray));
	if (starry > 0.001)
	{
		vec3 starRay = normalize(mul(u_skyStarTurn, vec4(ray, 0.0)).xyz);
		float past = 1.0;
		vec3 sight = SkySight(starRay, turned, past);
		color += sight * starry;
		if (past > 0.001)
		{
			color += SkyStars(starRay, turned) * (starry * past);
		}
	}

	// Lightning lights the whole sky, most round where it struck
	float flashHere = mix(0.6, 1.0, pow(0.5 + 0.5 * cos(atan2(ray.x, -ray.z) - u_skyBolt.x), 2.0));
	// A flash lights the whole sky
	color += vec3(0.6, 0.65, 0.8) * u_skyClouds.w * flashHere * 0.35 * (1.0 - inSpace) * step(-0.05, up);
	// The bolt itself, while it strikes
	if (u_skyBolt.w > 0.001 && up > -0.01 && up < u_skyBolt.y)
	{
		float yaw = atan2(ray.x, -ray.z) - u_skyBolt.x;
		yaw -= 6.2831853 * floor((yaw + 3.14159265) / 6.2831853);
		float down = clamp(floor(u_skyBolt.w) / 100.0, 0.0, 1.0);
		float bright = fract(u_skyBolt.w) * 2.0;
		// Everything by its own height, so that one close by is large
		vec2 at = vec2(yaw * sqrt(max(1.0 - up * up, 0.05)), up) / u_skyBolt.y;
		float pixel = max(length(fwidth(ray)) / u_skyBolt.y, 1.0e-5);
		color += SkyBolt(at, pixel, u_skyBolt.z, down, bright) * smoothstep(1.0, 0.86, at.y) * (1.0 - 0.6 * haze) * (1.0 - inSpace);
	}

	// Under water, no sky at all behind everything
	if (u_skyFog.w > 0.5)
	{
		color = u_skyFog.rgb;
	}

	// The torch's beam in the air it shines through, as fs_mesh draws it in front of everything else
	if (u_skyTorch[1].w > 0.001)
	{
		float sealedSea = u_skyFog.w > 0.5 && u_skyTorch[3].z < 0.5 ? 1.0 : 0.0;
		float medium = max(u_skyTorch[3].z, sealedSea);
		float soak = max(u_skyTorch[3].w * 0.5, 0.8);
		float reach = min(u_skyTorch[0].w, mix(30.0, 7.0, medium));
		vec3 aim = normalize(u_skyTorch[2].xyz);
		float lit = 0.0;
		for (int i = 0; i < 16; ++i)
		{
			float u = (float(i) + 0.5) / 16.0;
			float t = 0.5 + u * u * max(reach - 0.5, 0.0);
			vec3 fromLight = ray * t - u_skyTorch[0].xyz;
			float d = length(fromLight);
			float cone = clamp((dot(fromLight / max(d, 1e-3), aim) - u_skyTorch[3].x) / max(u_skyTorch[2].w - u_skyTorch[3].x, 1e-4), 0.0, 1.0);
			float window = clamp(1.0 - pow(d / max(u_skyTorch[0].w, 1e-3), 4.0), 0.0, 1.0);
			float absorbed = mix(1.0, exp(-2.0 * t / soak), medium);
			lit += cone * cone * window * absorbed * 2.0 * u / max(d * d, 9.0);
		}
		vec3 tint = mix(vec3_splat(1.0), vec3(0.55, 0.85, 1.0), medium);
		color += u_skyTorch[1].rgb * tint * lit * (max(reach - 0.5, 0.0) / 16.0) * u_skyTorch[1].w * 0.0035 * (1.0 + 1.2 * u_skyTorch[3].z) * 0.5 * (1.0 - 0.75 * sealedSea);
	}

	// High over a site whose land fades away at its rim (u_skyGround.w), under the horizon
	color = mix(color, u_skyFog.rgb, clamp(-up * 300.0 + 0.5, 0.0, 1.0) * clamp(u_skyGround.w, 0.0, 1.0));

	// For post-processing to finish, as linear light
	if (u_skyGrade.w > 0.5)
	{
		gl_FragColor = vec4(color, 1.0);
		return;
	}

	// Through the same curve the world goes through
	color *= max(u_skyGrade.x, 0.0);
	color = clamp((color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14), 0.0, 1.0);
	color = pow(color, vec3_splat(1.0 / 2.2));
	color = clamp((color - vec3_splat(0.5)) * max(u_skyGrade.y, 0.0) + vec3_splat(0.5), 0.0, 1.0);

	// The same dither the world gets
	float dither = fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
	color += vec3_splat((dither - 0.5) / 255.0);

	gl_FragColor = vec4(color, 1.0);
}
