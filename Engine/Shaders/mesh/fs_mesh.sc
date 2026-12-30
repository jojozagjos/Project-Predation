$input v_worldPos, v_normal, v_texcoord0, v_color0, v_organic, v_localPos, v_localNormal, v_fromEye

#include <bgfx_shader.sh>
#include "planet/far_land.sh"
#include "post/cloud_deck.sh"
#include "post/glass_rain.sh"

SAMPLER2D(s_baseColor, 0);     // multiplied into the albedo
SAMPLER2D(s_normalMap, 10);    // a surface set's normal map (OpenGL style)
SAMPLER2D(s_blendColor, 11);
SAMPLER2D(s_steepColor, 12);
SAMPLER2D(s_steepNormal, 13);
SAMPLER2D(s_blendNormal, 14);
uniform vec4 u_blendParams;
uniform vec4 u_blendShape;       // x = how much of the ground it is, about
uniform vec4 u_steepParams;      // xyz = its tint, w = repeats a metre
uniform vec4 u_wearParams;
uniform vec4 u_surfaceParams;

uniform vec4 u_baseColor;       // rgb = albedo
uniform vec4 u_materialParams;
uniform vec4 u_emissive;        // rgb = emissive radiance
uniform vec4 u_lightDirection;  // xyz = direction towards the light
uniform vec4 u_lightColor;      // rgb = colour, w = intensity
uniform vec4 u_secondSun;       // xyz = direction towards a second sun, w = whether there is one
uniform vec4 u_secondShare;     // rgb = how much of the light above is the second one's
uniform vec4 u_ambientSky;      // rgb = light from above
uniform vec4 u_ambientGround;   // rgb = bounce from below
uniform vec4 u_fogColor;
uniform vec4 u_mist;
// A room shut off from outside: its low and high corners, w of the first how far it is shut
uniform vec4 u_ownBuilding; // the building the eye is in: x and z from, and to
uniform vec4 u_shutRoom[2];
uniform vec4 u_fogFrom;
uniform vec4 u_deck;            // the cloud deck over the place (cloud_deck.sh)
uniform vec4 u_farColor;
uniform vec4 u_farHaze;
uniform vec4 u_farLand;
uniform vec4 u_fogParams;
uniform vec4 u_surfaceWeather;
uniform vec4 u_shelter;
// What has blown in through doors and windows (Environment::blownIn)
uniform vec4 u_blown[12];
// What is pressed into soft ground (GroundMarks): [0] x and y = the near and the far map to a metre, z = a texel of the near one, w = how wet it is
// [1] rgb = what pressed ground is coloured by, w = how rough it is, of what it was
// [2] is the colour of what lies on things, w 1 for snow and 0 for blown sand or ash
uniform vec4 u_marks[3];
uniform vec4 u_groundParams;    // x = 1 with anything pressed into the ground
uniform vec4 u_cameraPosition;
uniform vec4 u_output;          // y = 1 with the picture behind glass in s_blendColor for it, zw = one over the picture's size
uniform mat4 u_thing;           // how the thing lies, where a surface is laid on the thing itself
uniform vec4 u_grade;

// Lights that have a place
#define MAX_LIGHTS 12
uniform vec4 u_lights[MAX_LIGHTS * 6];

// The two depth maps, and what turns a world position into a lookup in each
uniform mat4 u_sunShadowMtx;
uniform vec4 u_sunShadowAxis;
uniform vec4 u_sunShadowParams;
uniform mat4 u_skyShadowMtx;
uniform vec4 u_skyShadowAxis;
uniform vec4 u_skyShadowParams;
SAMPLER2D(s_sunShadow, 1);
SAMPLER2D(s_skyShadow, 2);
uniform mat4 u_spotShadowMtx;
uniform vec4 u_spotShadowAxis;
uniform vec4 u_spotShadowParams;
// How much world one texel of each map covers, in metres
uniform vec4 u_shadowTexelWorld;
SAMPLER2D(s_spotShadow, 3);

// Soft patches over the ground, 0 to 1, a patch a unit across
float SurfaceHash(vec2 p)
{
	p = fract(p * vec2(0.1031, 0.1030));
	p += dot(p, p.yx + 33.33);
	return fract((p.x + p.y) * p.x);
}

float SurfacePatches(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (vec2_splat(3.0) - f * 2.0);
	float a = SurfaceHash(i);
	float b = SurfaceHash(i + vec2(1.0, 0.0));
	float c = SurfaceHash(i + vec2(0.0, 1.0));
	float d = SurfaceHash(i + vec2(1.0, 1.0));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// The same, without the squares it is made on showing
float SurfaceClouds(vec2 p)
{
	float a = SurfacePatches(p);
	float b = SurfacePatches(mul(mat2(0.6, -0.8, 0.8, 0.6), p) * 1.7 + vec2(5.2, 1.3));
	return clamp((a * 0.6 + b * 0.4 - 0.5) * 1.6 + 0.5, 0.0, 1.0);
}

// Ice crystals packed together, each fanned out in needles from its own middle
float IceCrystals(vec2 p)
{
	vec2 cell = floor(p);
	float first = 9.0;
	vec2 from = vec2_splat(0.0);
	float own = 0.0;
	for (int j = -1; j <= 1; ++j)
	{
		for (int i = -1; i <= 1; ++i)
		{
			vec2 at = cell + vec2(float(i), float(j));
			vec2 middle = vec2(SurfaceHash(at + vec2(3.0, 7.0)), SurfaceHash(at + vec2(31.0, 13.0)));
			vec2 away = p - at - middle;
			float d = dot(away, away);
			if (d < first)
			{
				first = d;
				from = away;
				own = middle.x;
			}
		}
	}
	float r = sqrt(first);
	vec2 way = from / max(r, 1.0e-4);
	return SurfacePatches(way * 6.0 + vec2(own * 50.0 + 20.0, r * 2.2 + 20.0)) * 0.6 + SurfacePatches(way * 15.0 + vec2(own * 20.0 + 40.0, r * 5.0 + 40.0)) * 0.4;
}

// Ice grown over glass in feathers, each a stem with barbs slanting off it and finer ones off those, the thickest here
float IceFerns(vec2 p)
{
	vec2 cell = floor(p);
	float most = 0.0;
	for (int j = -1; j <= 1; ++j)
	{
		for (int i = -1; i <= 1; ++i)
		{
			vec2 at = cell + vec2(float(i), float(j));
			float own = SurfaceHash(at + vec2(3.0, 7.0));
			vec2 away = p - at - vec2(own, SurfaceHash(at + vec2(31.0, 13.0)));
			// Next to each other they grow much the same way
			float turn = SurfacePatches(at * 0.31 + vec2(17.0, 5.0)) * 9.0 + (own - 0.5) * 1.6;
			float c = cos(turn);
			float s = sin(turn);
			vec2 q = vec2(away.x * c + away.y * s, away.y * c - away.x * s);
			// Curling over to one side as it goes
			q.x += (own - 0.5) * 0.7 * q.y * q.y;
			float along = q.y * 0.55 + 0.5;
			float off = abs(q.x);
			float wide = (0.16 + 0.3 * own) * smoothstep(0.0, 0.3, along) * (1.0 - smoothstep(0.35, 1.0, along));
			float body = 1.0 - smoothstep(wide * 0.1, wide + 0.02, off + 0.12 * (SurfacePatches(p * 9.0) - 0.5));
			float barbs = 0.5 + 0.5 * cos((q.y - off * 0.75) * 76.0 + own * 9.0);
			float finer = 0.5 + 0.5 * cos((q.y * 0.6 + off) * 170.0);
			float stem = 1.0 - smoothstep(0.01, 0.05, off);
			most = max(most, body * (0.22 + 0.4 * barbs + 0.2 * finer * barbs + 0.45 * stem) * (0.8 + 0.2 * own));
		}
	}
	return clamp(most, 0.0, 1.0);
}

// Frost on a pane, in metres across it: x how much of it is here, y how white
vec2 PaneFrost(vec2 at, float amount)
{
	float pixel = max(length(fwidth(at)), 1.0e-5);
	float grown = smoothstep(0.2, 0.7, SurfaceClouds(at * 2.3) + amount * 0.3);
	if (grown * amount < 0.002)
	{
		return vec2_splat(0.0);
	}
	vec2 bent = at + 0.015 * vec2(SurfacePatches(at * 14.0) - 0.5, SurfacePatches(at * 14.0 + vec2(9.0, 4.0)) - 0.5);
	// Too far off to tell one from the next
	float large = 1.0 - smoothstep(0.004, 0.014, pixel);
	float small = 1.0 - smoothstep(0.0015, 0.005, pixel);
	float feathers = small > 0.0 ? mix(0.35, max(IceFerns(bent * 7.0), 0.85 * IceFerns(bent * 15.0 + vec2(4.0, 2.0))), small) : 0.35;
	float crystals = (large > 0.0 ? mix(0.5, IceCrystals(bent * 16.0), large) : 0.5) * 0.55 + (small > 0.0 ? mix(0.5, IceCrystals(bent * 55.0 + vec2(4.0, 2.0)), small) : 0.5) * 0.45;
	float ice = crystals * 0.62 + feathers * 0.38;
	// Thick where it is well grown, thinning out to the last feathers
	float cover = smoothstep(0.95 - grown, 1.3 - grown, ice + 0.12);
	return vec2(clamp(cover * mix(0.35, 1.25, ice), 0.0, 1.0) * amount, clamp(ice * 1.5 - 0.15, 0.0, 1.0));
}

// What is left on a pane nobody has washed: hazy patches, and the runs of old water down it
float PaneFilm(vec2 at)
{
	float haze = smoothstep(0.35, 0.85, SurfaceClouds(at * 1.1 + vec2(3.0, 8.0)));
	float runs = smoothstep(0.52, 0.8, SurfaceClouds(vec2(at.x * 17.0, at.y * 0.9)));
	return haze * 0.1 + runs * (0.02 + 0.07 * haze) + 0.02;
}

// The planar reflection
SAMPLER2D(s_reflection, 4);
// The near sun map
uniform mat4 u_sunNearShadowMtx;
uniform vec4 u_sunNearShadowAxis;
uniform vec4 u_sunNearShadowParams;
SAMPLER2D(s_sunNearShadow, 5);
// The sun over the whole of a site, coarse
uniform mat4 u_sunFarShadowMtx;
uniform vec4 u_sunFarShadowAxis;
uniform vec4 u_sunFarShadowParams;
uniform vec4 u_sunFarShadowTexel; // x = how much world a texel covers, yzw = where the sky comes in past the sky's map (ShadowSettings::skyOnlyAt)
SAMPLER2D(s_sunFarShadow, 15);
// xyz = the plane's normal, w = its offset
uniform vec4 u_clipPlane;
// x = whether a reflection is available to sample at all
uniform vec4 u_reflectParams;
#define LAST_PICTURE s_reflection
#include "post/last_mirror.sh"

float PlainHash(vec2 p)
{
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}
uniform vec4 u_mirrorPlane; // the plane the reflection was drawn across

// On soft ground (materialParams.z -1) the same slot holds the map of what is pressed into it.
// How far up, and how pressed, at a place; `close` 1 by the near map, 0 by the far one
vec2 MarkAt(vec2 at, float close)
{
	vec2 near = close > 0.001 ? texture2DLod(s_reflection, at * u_marks[0].x, 0.0).xy : vec2_splat(0.0);
	vec2 far = close < 0.999 ? texture2DLod(s_reflection, at * u_marks[0].y, 0.0).zw : vec2_splat(0.0);
	return mix(far, near, close);
}

// The lamps' shadows
uniform vec4 u_lampShadowParams;
// Living tissue (Material::organic)
uniform vec4 u_organic;     // Not tissue, x under nought is how wet it is (Material::drenched) and yzw = the colour of what it has picked up (Material::soil)
uniform vec4 u_organicBeat; // and how far up that has come, the height it is from, and how much is all over
SAMPLER2D(s_lampShadow, 6);

// The lamps, clustered (the main view)
uniform vec4 u_clusterParams;
// x = the nearest depth sliced, y = slices / log(far / near)
uniform vec4 u_clusterDepth;
// xyz = which way the camera looks
uniform vec4 u_clusterForward;
SAMPLER2D(s_lightData, 7);
SAMPLER2D(s_clusterGrid, 8); // one texel a cell, a row a slice
SAMPLER2D(s_lightIndex, 9);
// x = 1: every surface its own colour, lit by nothing and fogged by nothing
uniform vec4 u_fullbright;
#define LIGHT_INDEX_ROW 256
#define MOST_CLUSTER_LIGHTS 160

// bgfx gives HLSL a struct for a sampler and GLSL the built-in type

#define PI 3.14159265359

#include "cutout.sh"

// How much of a light reaches this surface
#define KERNEL_NAME lightReachesSharp
#define KERNEL_TAPS 5
#define KERNEL_PAIRS 3
#define KERNEL_RADIUS 2.0
#include "shadow_kernel.sh"

// The torch's, narrower again
#define KERNEL_NAME lightReachesSpot
#define KERNEL_TAPS 3
#define KERNEL_PAIRS 2
#define KERNEL_RADIUS 1.0
#include "shadow_kernel.sh"

#define KERNEL_NAME lightReachesWide
#define KERNEL_TAPS 3
#define KERNEL_PAIRS 2
#define KERNEL_RADIUS 1.0
#include "shadow_kernel.sh"

// How much sky reaches a surface
#define SKY_REACH 1.15

float skyMapReaching(vec3 P, vec3 N, float slack)
{
	if (u_sunFarShadowTexel.w > 0.0)
	{
		vec4 on = mul(u_skyShadowMtx, vec4(P, 1.0));
		vec2 off = abs(on.xy / on.w - vec2_splat(0.5));
		if (max(off.x, off.y) > 0.49)
		{
			return 1.0 - smoothstep(u_sunFarShadowTexel.w * 0.8, u_sunFarShadowTexel.w * 1.2, length(P.xz - u_sunFarShadowTexel.yz));
		}
	}
	// Past the map's edge there is still the roof of the building the eye is in
	if (u_ownBuilding.z > u_ownBuilding.x && P.x > u_ownBuilding.x && P.z > u_ownBuilding.y && P.x < u_ownBuilding.z && P.z < u_ownBuilding.w)
	{
		vec4 on = mul(u_skyShadowMtx, vec4(P, 1.0));
		vec2 off = abs(on.xy / on.w - vec2_splat(0.5));
		if (max(off.x, off.y) > 0.44)
		{
			return 0.0;
		}
	}
	// A wall or the underside of a slope, judged from a little out in front of it: not by its own skin
	// Never a body or what it holds, whose feet that would put in the ground
	float under = u_surfaceParams.w > 1.5 || u_blendShape.z > 0.5 ? 0.0 : 1.0 - smoothstep(-0.2, 0.4, N.y);
	P += N * (0.35 * under);
	slack *= 1.0 - 0.7 * under;
	float here = lightReachesWide(s_skyShadow, u_skyShadowMtx, u_skyShadowAxis, u_skyShadowParams,
	                              P, N, slack);

	vec3 sideways = vec3(N.x, 0.0, N.z);
	float lateral = length(sideways);
	// Facing straight up or straight down there is no sideways to probe along
	if (lateral < 0.05 || here > 0.999)
	{
		return here;
	}
	sideways /= lateral;

	// Three probes at increasing distance, averaged
	float open = 0.0;
	open += lightReachesWide(s_skyShadow, u_skyShadowMtx, u_skyShadowAxis, u_skyShadowParams,
	                         P + sideways * (0.30 * lateral), N, slack);
	open += lightReachesWide(s_skyShadow, u_skyShadowMtx, u_skyShadowAxis, u_skyShadowParams,
	                         P + sideways * (0.70 * lateral), N, slack);
	open += lightReachesWide(s_skyShadow, u_skyShadowMtx, u_skyShadowAxis, u_skyShadowParams,
	                         P + sideways * (SKY_REACH * lateral), N, slack);
	open *= 1.0 / 3.0;
	return mix(here, max(here, open), lateral);
}

float skyReaching(vec3 P, vec3 N, float slack)
{
	return mix(1.0, skyMapReaching(P, N, slack), clamp(u_skyShadowParams.z * 2.0 - 1.0, 0.0, 1.0));
}

// How much slack a surface needs before it stops shadowing itself
float shadowSlack(float base, float NoL, float mostSlope, float texelWorld, float reachTexels)
{
	// How much depth the surface crosses inside the filter's reach
	float slope = min(sqrt(max(1.0 - NoL * NoL, 0.0)) / max(NoL, 0.08), mostSlope);
	return base + texelWorld * reachTexels * slope * 2.0;
}

// The sun, from one map
float causticNet(vec2 p, float t)
{
	vec2 cell = floor(p);
	vec2 f = fract(p);
	float d1 = 8.0;
	float d2 = 8.0;
	for (int j = -1; j <= 1; j++)
	{
		for (int i = -1; i <= 1; i++)
		{
			vec2 g = vec2(float(i), float(j));
			vec2 h = fract(sin(vec2(dot(cell + g, vec2(127.1, 311.7)), dot(cell + g, vec2(269.5, 183.3)))) * 43758.5453);
			vec2 o = vec2(0.5, 0.5) + 0.4 * sin(vec2(t, t) * vec2(0.7, 0.9) + 6.2831 * h);
			float d = length(g + o - f);
			if (d < d1)
			{
				d2 = d1;
				d1 = d;
			}
			else if (d < d2)
			{
				d2 = d;
			}
		}
	}
	float e = d2 - d1;
	return exp(-e * e * 700.0) + 0.25 * exp(-e * e * 60.0);
}
float caustics(vec2 xz, float t, float pixel)
{
	// Bent as the waves over it bend the light, at two sizes
	xz += 0.45 * sin(xz.yx * vec2(0.9, 1.15) + vec2(t * 0.6, t * 0.5)) + 0.15 * sin(xz * vec2(2.7, 2.3) + vec2(t * 0.9, -t * 0.7));
	float big = causticNet(xz / 1.5, t);
	float small = causticNet(vec2(xz.x * 0.6 - xz.y * 0.8, xz.x * 0.8 + xz.y * 0.6) / 0.85 + vec2(17.0, 31.0), t * 1.3);
	// Brightest where the two cross, as two focused sheets of light add up
	float net = big * 0.5 + small * 0.4 + big * small * 0.8;
	float fade = 1.0 - smoothstep(0.05, 0.2, pixel);
	return net * fade + 0.12 * (1.0 - fade);
}

// Where to look from, stood off the surface by what the map's grain can hide of it
vec3 standOff(vec3 P, vec3 N, float NoL, float texelWorld)
{
	return P + N * min(texelWorld * 3.5 * sqrt(max(1.0 - NoL * NoL, 0.0)), 0.35);
}

float sunReaching(vec3 P, vec3 N, float NoL)
{
	// Light running along a surface gives it nothing
	float grazing = smoothstep(0.0, 0.07, NoL);
	if (grazing <= 0.0)
	{
		return 0.0;
	}
	// Three maps of the same sun
	vec4 nearProjected = mul(u_sunNearShadowMtx, vec4(P, 1.0));
	vec2 nearUv = nearProjected.xy / nearProjected.w;
	vec2 fromEdge = min(nearUv, vec2_splat(1.0) - nearUv);
	float nearWeight = clamp((min(fromEdge.x, fromEdge.y) - 0.07) / 0.08, 0.0, 1.0);

	float near = 1.0;
	if (nearWeight > 0.0)
	{
		near = lightReachesSharp(s_sunNearShadow, u_sunNearShadowMtx, u_sunNearShadowAxis, u_sunNearShadowParams, standOff(P, N, NoL, u_shadowTexelWorld.w),
		                         N, shadowSlack(u_sunNearShadowParams.y, NoL, 6.0, u_shadowTexelWorld.w, 2.0));
		if (nearWeight >= 1.0)
		{
			return near * grazing;
		}
	}
	// The main map, as far as it reaches, and past it the site's
	vec4 mainProjected = mul(u_sunShadowMtx, vec4(P, 1.0));
	vec2 mainUv = mainProjected.xy / mainProjected.w;
	vec2 mainEdge = min(mainUv, vec2_splat(1.0) - mainUv);
	float mainWeight = clamp((min(mainEdge.x, mainEdge.y) - 0.04) / 0.08, 0.0, 1.0);
	float far = 1.0;
	if (mainWeight > 0.0)
	{
		far = lightReachesSharp(s_sunShadow, u_sunShadowMtx, u_sunShadowAxis, u_sunShadowParams, standOff(P, N, NoL, u_shadowTexelWorld.x), N,
		                        shadowSlack(u_sunShadowParams.y, NoL, 6.0, u_shadowTexelWorld.x, 2.0));
	}
	if (mainWeight < 1.0)
	{
		float site = lightReachesSharp(s_sunFarShadow, u_sunFarShadowMtx, u_sunFarShadowAxis, u_sunFarShadowParams, standOff(P, N, NoL, u_sunFarShadowTexel.x), N,
		                               shadowSlack(u_sunFarShadowParams.y, NoL, 6.0, u_sunFarShadowTexel.x, 2.0));
		far = mix(site, far, mainWeight);
	}
	// Weaker from high over the land (ShadowSettings::sunFar)
	far = mix(1.0, far, clamp(u_sunShadowParams.z * 2.0 - 1.0, 0.0, 1.0));
	return mix(far, near, nearWeight) * grazing;
}

// How much of a lamp reaches a surface, from the lamp's own shadow
float lampReaches(float slot, vec3 lamp, float range, vec3 P, vec3 N, vec3 way, float wide)
{
	vec3 v = P - lamp;
	// A narrow beam's one tile covers so much less (LampBeamWide)
	float grain = wide > 0.0 ? wide : 1.0;
	v += N * (0.01 + (slot < u_lampShadowParams.x - 0.5 ? 0.012 : 0.024) * grain * max(max(abs(v.x), abs(v.y)), abs(v.z)));
	vec3 a = abs(v);
	float face = 0.0;
	float major;
	vec2 ndc;
	if (wide > 0.0)
	{
		vec3 s = normalize(cross(way, abs(way.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
		major = dot(v, way);
		ndc = vec2(dot(v, s), dot(v, cross(s, way)));
	}
	// Which side of the cube round it, and how that side lies
	else if (a.x >= a.y && a.x >= a.z)
	{
		face = v.x > 0.0 ? 0.0 : 1.0;
		major = a.x;
		ndc = vec2(v.x > 0.0 ? v.z : -v.z, v.y);
	}
	else if (a.y >= a.z)
	{
		face = v.y > 0.0 ? 2.0 : 3.0;
		major = a.y;
		ndc = vec2(v.x, v.y > 0.0 ? v.z : -v.z);
	}
	else
	{
		face = v.z > 0.0 ? 4.0 : 5.0;
		major = a.z;
		ndc = vec2(v.z > 0.0 ? -v.x : v.x, v.y);
	}
	major = max(major, 1e-4);
	ndc /= major * grain;

	// Fine tiles in the left half of the atlas, coarse ones in the right (LampShadows)
	bool fine = slot < u_lampShadowParams.x - 0.5;
	float tile = (fine ? slot : slot - u_lampShadowParams.x) * 6.0 + face;
	float across = fine ? 16.0 : 32.0;
	float ty = floor((tile + 0.5) / across);
	float tx = tile - ty * across;
	float norm = 1.0 / across;
	float texel = fine ? 1.0 / 256.0 : 1.0 / 128.0;
	bool bottomUp = u_lampShadowParams.y > 0.5;

	float bias = 0.012 + major * (fine ? 0.01 : 0.02) * mix(grain, 1.0, 0.12);
	// Sixteen readings, the four-by-four texels round the point
	float size = 1.0 / texel;
	vec2 local = vec2(ndc.x * 0.5 + 0.5, bottomUp ? ndc.y * 0.5 + 0.5 : 0.5 - ndc.y * 0.5);
	vec2 at = local * size - 0.5;
	vec2 base = floor(at);
	vec2 frac = at - base;
	float lit = 0.0;
	float ahead = range + bias - major;
	for (int k = 0; k < 4; ++k)
	{
		vec2 pair = vec2(k == 1 || k == 3 ? 1.0 : 0.0, k > 1 ? 1.0 : 0.0);
		vec2 corner = clamp(base + pair * 2.0, vec2_splat(1.0), vec2_splat(size - 1.0)) * texel;
		vec2 uv = vec2((tx + corner.x) * norm * 0.5 + (fine ? 0.0 : 0.5), bottomUp ? 1.0 - (ty + 1.0 - corner.y) * norm : (ty + corner.y) * norm);
		vec2 wx = pair.x < 0.5 ? vec2(1.0 - frac.x, 1.0) : vec2(1.0, frac.x);
		vec2 wy = pair.y < 0.5 ? vec2(1.0 - frac.y, 1.0) : vec2(1.0, frac.y);
		lit += dot(step(textureGather(s_lampShadow, uv, 0), vec4_splat(ahead)), vec4(wx.x * wy.y, wx.y * wy.y, wx.y * wy.x, wx.x * wy.x));
	}
	return lit * (1.0 / 9.0);
}

// GGX / Trowbridge-Reitz normal distribution
float distributionGGX(float NoH, float roughness)
{
	float a = roughness * roughness;
	float a2 = a * a;
	float d = NoH * NoH * (a2 - 1.0) + 1.0;
	return a2 / max(PI * d * d, 1e-6);
}

// Height-correlated Smith visibility term (already divided by the 4*NoL*NoV denominator)
float visibilitySmith(float NoV, float NoL, float roughness)
{
	float a = roughness * roughness;
	float a2 = a * a;
	float lambdaV = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
	float lambdaL = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
	return 0.5 / max(lambdaV + lambdaL, 1e-6);
}

vec3 fresnelSchlick(vec3 f0, float VoH)
{
	float f = pow(clamp(1.0 - VoH, 0.0, 1.0), 5.0);
	return f0 + (vec3_splat(1.0) - f0) * f;
}

// What one light that has a place adds
vec3 shadeLight(vec4 posRange, vec4 colorIntensity, vec4 dirInner, vec4 outerOn, vec4 boxMin, vec4 boxMax, bool torch,
                vec3 P, vec3 N, vec3 V, float NoV, float roughness, vec3 f0, vec3 diffuse, vec3 diffuseColor)
{
	if (outerOn.y < 0.5)
	{
		return vec3_splat(0.0);
	}
	// Kept in its room, when it has one
	if (boxMin.w > 0.5 && (any(lessThan(P, boxMin.xyz)) || any(greaterThan(P, boxMax.xyz))))
	{
		return vec3_splat(0.0);
	}
	vec3 toLight = posRange.xyz - P;
	float distance = length(toLight);
	if (distance > posRange.w)
	{
		return vec3_splat(0.0);
	}
	vec3 Lp = toLight / max(distance, 1e-4);

	// No hotter right beside it than this far off, or a ceiling lamp burns its own ceiling white
	float attenuation = 1.0 / max(distance * distance, max(outerOn.z * outerOn.z, torch ? 0.0 : 0.55));
	float window = clamp(1.0 - pow(distance / posRange.w, 4.0), 0.0, 1.0);
	attenuation *= window * window;
	// The last of its reach, where there is too little left of it to see
	if (attenuation * colorIntensity.w < 2.0e-4)
	{
		return vec3_splat(0.0);
	}

	float cosAngle = dot(-Lp, normalize(dirInner.xyz));
	float cone = clamp((cosAngle - outerOn.x) / max(dirInner.w - outerOn.x, 1e-4), 0.0, 1.0);
	// Squared, so the edge of the beam softens rather than ending on a line
	cone *= cone;
	float NoLp = max(dot(N, Lp), 0.0);
	// Facing away from it, or outside its beam, and none of it bounced
	if (cone * NoLp <= 0.0 && (torch || boxMax.w <= 0.0))
	{
		return vec3_splat(0.0);
	}

	// A lamp with a shadow of its own, looked up only where it shines straight on the surface: in a room, what is bounced comes from all round
	float lampLit = 1.0;
	bool roomy = boxMin.w > 0.5;
	float straight = cone * NoLp;
	BRANCH if (!torch && outerOn.w > -0.5 && (straight > 0.0 || !roomy))
	{
		vec3 way = normalize(dirInner.xyz);
		float wide = outerOn.x > 0.515038 && boxMax.w <= 0.0 ? sqrt(max(1.0 - outerOn.x * outerOn.x, 0.0)) / outerOn.x * 1.06 : 0.0;
		if (wide > 0.0 && dot(P - posRange.xyz, way) <= 0.0)
		{
			return vec3_splat(0.0);
		}
		lampLit = lampReaches(outerOn.w, posRange.xyz, posRange.w, P, N, way, wide);
	}
	// A little of every lamp's light has bounced off the room before it arrives (its share in boxMax.w)
	vec3 color = vec3_splat(0.0);
	if (!torch)
	{
		// None of it on the outside of the roof it hangs under
		float above = boxMin.w > 0.5 ? 0.0 : clamp(-cosAngle * 4.0, 0.0, 1.0) * clamp(-dot(N, Lp) * 4.0, 0.0, 1.0);
		// Its own shade keeps none of what bounces off the ground from the ceiling close over it
		float hung = smoothstep(0.5, 0.9, dot(N, normalize(dirInner.xyz))) * clamp(-cosAngle * 6.0, 0.0, 1.0) * (1.0 - smoothstep(0.8, 1.2, -cosAngle * distance));
		// Spread over the ceiling it hangs from, not a glare round it
		float spread = 1.35 * window * window / (distance * distance + 2.5);
		color += diffuseColor * colorIntensity.rgb * colorIntensity.w * spread * boxMax.w * (roomy ? mix(0.8, 0.55 + 0.45 * lampLit, smoothstep(0.0, 0.15, straight)) : max(lampLit, hung * 0.8)) * (1.0 - above);
	}

	if (cone * NoLp <= 0.0)
	{
		return color;
	}

	vec3 Hp = normalize(Lp + V);
	float NoHp = max(dot(N, Hp), 0.0);
	float VoHp = max(dot(V, Hp), 0.0);
	// Given back as wide as the lamp is, not as a point
	float broad = sqrt(min(roughness * roughness + 0.32 * outerOn.z / max(distance, 0.3), 1.0));
	float Dp = distributionGGX(NoHp, broad);
	float Visp = visibilitySmith(NoV, NoLp, roughness);
	vec3 Fp = fresnelSchlick(f0, VoHp);
	float reaches = lampLit;
	if (torch)
	{
		reaches = lightReachesSpot(s_spotShadow, u_spotShadowMtx, u_spotShadowAxis, u_spotShadowParams, P, N,
		                           shadowSlack(u_spotShadowParams.y, NoLp, 4.0, u_shadowTexelWorld.z, 1.0));
	}
	vec3 lightRadiance = colorIntensity.rgb * colorIntensity.w * attenuation * cone * reaches;
	return color + (diffuse + Dp * Visp * Fp) * lightRadiance * NoLp;
}

// The lamps that reach this point of the view, from the cluster it falls in
vec3 waterPath(vec3 from, vec3 P)
{
	if (u_mist.z < 0.5 || u_shelter.w < -1.0e8 || P.y > u_shelter.w)
	{
		return vec3_splat(1.0);
	}
	float k = length(P - from) / max(u_groundParams.w * 0.5, 0.8);
	return exp(-k * vec3(1.5, 0.8, 0.55));
}

// bgfx's own (u_viewProj, u_model, u_viewRect) are left out of this shader: with any of them all its uniforms are sent again for every draw
uniform mat4 u_clusterViewProj; // from the eye

vec3 clusteredLights(vec3 P, vec3 N, vec3 V, float NoV, float roughness, vec3 f0, vec3 diffuse, vec3 diffuseColor)
{
	vec4 clip = mul(u_clusterViewProj, vec4(P - u_cameraPosition.xyz, 1.0));
	vec2 ndc = clip.xy / max(clip.w, 1e-4);
	float across = clamp(floor((ndc.x * 0.5 + 0.5) * u_clusterParams.x), 0.0, u_clusterParams.x - 1.0);
	float up = clamp(floor((ndc.y * 0.5 + 0.5) * u_clusterParams.y), 0.0, u_clusterParams.y - 1.0);
	float depth = max(dot(P - u_cameraPosition.xyz, u_clusterForward.xyz), u_clusterDepth.x);
	float slice = clamp(floor(log(depth / u_clusterDepth.x) * u_clusterDepth.y), 0.0, u_clusterParams.z - 1.0);
	vec4 cell = texelFetch(s_clusterGrid, ivec2(int(across + up * u_clusterParams.x), int(slice)), 0);
	int first = int(cell.x + 0.5);
	int count = int(cell.y + 0.5);
	vec3 color = vec3_splat(0.0);
	vec3 here = P - u_cameraPosition.xyz;
	for (int k = 0; k < MOST_CLUSTER_LIGHTS; ++k)
	{
		if (k >= count)
		{
			break;
		}
		// Where it is from the eye, roughly, and which it is with how far it reaches (SceneRenderer::PackReference)
		int at = first + k;
		int row = at / LIGHT_INDEX_ROW;
		vec4 rough = texelFetch(s_lightIndex, ivec2(at - row * LIGHT_INDEX_ROW, row), 0);
		int packed = int(rough.w * 65535.0 + 0.5);
		int light = packed / 128;
		float reach = float(packed - light * 128) * 0.25;
		vec3 apart = (rough.xyz - vec3_splat(0.5)) * 1024.0 - here;
		// Too far off to reach this point, for all that it reaches some of its cell
		BRANCH if (dot(apart, apart) < reach * reach || reach > 31.7)
		{
			vec4 place = texelFetch(s_lightData, ivec2(0, light), 0);
			// Nor out of the room it is kept in, its reach written below nought where it is kept in one
			bool kept = place.w < 0.0;
			vec4 boxLow = vec4_splat(0.0);
			vec4 boxHigh = vec4_splat(0.0);
			BRANCH if (kept)
			{
				boxLow = texelFetch(s_lightData, ivec2(3, light), 0);
				boxHigh = texelFetch(s_lightData, ivec2(4, light), 0);
			}
			BRANCH if (!kept || (all(greaterThanEqual(P, boxLow.xyz)) && all(lessThanEqual(P, boxHigh.xyz))))
			{
				vec4 tint = texelFetch(s_lightData, ivec2(1, light), 0);
				vec4 beam = texelFetch(s_lightData, ivec2(2, light), 0);
				// Its shadow's slot, its bounce and its size, in one number
				float slot = floor(tint.w / 4096.0);
				float rest = tint.w - slot * 4096.0;
				float bounce = floor(rest / 64.0);
				vec3 way = vec3(beam.xy, 1.0 - abs(beam.x) - abs(beam.y));
				way.xy = way.z >= 0.0 ? way.xy : (vec2_splat(1.0) - abs(way.yx)) * vec2(way.x >= 0.0 ? 1.0 : -1.0, way.y >= 0.0 ? 1.0 : -1.0);
				boxLow.w = kept ? 1.0 : 0.0;
				boxHigh.w = bounce * 0.005;
				place.w = abs(place.w);
				float most = max(max(tint.r, tint.g), max(tint.b, 1.0e-6));
				color += shadeLight(place, vec4(tint.rgb / most, most), vec4(normalize(way), beam.z), vec4(beam.w, 1.0, (rest - bounce * 64.0 + 1.0) * 0.02, slot - 1.0),
				                    boxLow, boxHigh, false, P, N, V, NoV, roughness, f0, diffuse, diffuseColor) * waterPath(place.xyz, P);
			}
		}
	}
	return color;
}

// How deep natural ground lies under its own top here, in metres: its three copies as the colours are laid
#define GROUND_DEEP 0.1
float GroundDeep(vec2 uv, vec3 w, float lod)
{
	float deep = 0.0;
	BRANCH if (w.x > 0.02)
	{
		deep += (1.0 - texture2DLod(s_normalMap, uv, lod).a) * w.x;
	}
	BRANCH if (w.y > 0.02)
	{
		deep += (1.0 - texture2DLod(s_normalMap, mul(mat2(0.788, -0.616, 0.616, 0.788), uv) * 0.41 + vec2(0.37, 0.71), lod - 1.29).a) * w.y;
	}
	BRANCH if (w.z > 0.02)
	{
		deep += (1.0 - texture2DLod(s_normalMap, mul(mat2(0.326, 0.946, -0.946, 0.326), uv) * 0.67 + vec2(0.13, 0.29), lod - 0.58).a) * w.z;
	}
	return deep * GROUND_DEEP;
}

// The set on a side of something, its colour linear; on rock, a second larger copy across the first in patches so that no repeat shows
vec4 OnSide(vec2 uv, vec2 dx, vec2 dy, vec2 place, out vec3 bump)
{
	bump = texture2DGrad(s_normalMap, uv, dx, dy).xyz * 2.0 - 1.0;
	vec4 c = texture2DGrad(s_baseColor, uv, dx, dy);
	c.rgb = pow(c.rgb, vec3_splat(2.2));
	if (u_surfaceParams.z > 0.5)
	{
		vec2 wide = mul(mat2(0.921, -0.390, 0.390, 0.921), uv) * 0.43 + vec2(0.37, 0.71);
		vec2 dxW = mul(mat2(0.921, -0.390, 0.390, 0.921), dx) * 0.43;
		vec2 dyW = mul(mat2(0.921, -0.390, 0.390, 0.921), dy) * 0.43;
		float inWide = smoothstep(0.3, 0.7, SurfaceClouds(place * 0.13));
		vec3 other = texture2DGrad(s_normalMap, wide, dxW, dyW).xyz * 2.0 - 1.0;
		other.xy = mul(mat2(0.921, 0.390, -0.390, 0.921), other.xy);
		bump = normalize(mix(bump, other, inWide));
		vec4 w = texture2DGrad(s_baseColor, wide, dxW, dyW);
		c = mix(c, vec4(pow(w.rgb, vec3_splat(2.2)), w.a), inWide);
		c.rgb *= 0.8 + 0.4 * SurfaceClouds(place * 0.041 + vec2_splat(17.0));
	}
	return c;
}

// The steep rock on a side of something, its colour linear and its roughness: a turned copy across it in patches, and far off one far larger
vec4 RockSide(vec2 uv, vec2 dx, vec2 dy, float other, float far, out vec3 bump)
{
	vec2 at = vec2(-uv.y, uv.x) * 0.43 + vec2(0.31, 0.57);
	vec2 ox = vec2(-dx.y, dx.x) * 0.43;
	vec2 oy = vec2(-dy.y, dy.x) * 0.43;
	vec4 c = mix(texture2DGrad(s_steepColor, uv, dx, dy), texture2DGrad(s_steepColor, at, ox, oy), other);
	c.rgb = pow(c.rgb, vec3_splat(2.2));
	// The turned copy's bumps turned back
	vec3 q = texture2DGrad(s_steepNormal, at, ox, oy).xyz * 2.0 - 1.0;
	bump = mix(texture2DGrad(s_steepNormal, uv, dx, dy).xyz * 2.0 - 1.0, vec3(q.y, -q.x, q.z), other);
	if (far > 0.0)
	{
		mat2 turn = mat2(0.829, -0.559, 0.559, 0.829);
		vec2 wide = mul(turn, uv) * 0.137 + vec2(0.73, 0.19);
		vec2 wx = mul(turn, dx) * 0.137;
		vec2 wy = mul(turn, dy) * 0.137;
		vec4 w = texture2DGrad(s_steepColor, wide, wx, wy);
		c = mix(c, vec4(pow(w.rgb, vec3_splat(2.2)), w.a), far);
		vec3 n = texture2DGrad(s_steepNormal, wide, wx, wy).xyz * 2.0 - 1.0;
		n.xy = mul(mat2(0.829, 0.559, -0.559, 0.829), n.xy);
		bump = mix(bump, n, far);
	}
	return c;
}

void main()
{
	// Thrown away if it is behind the mirror
	if (u_clipPlane.w != 0.0 || dot(u_clipPlane.xyz, u_clipPlane.xyz) > 0.0)
	{
		if (dot(v_worldPos, u_clipPlane.xyz) + u_clipPlane.w < 0.0)
		{
			discard;
		}
	}

	if (u_organic.x > 0.5 && v_organic.x < 0.02)
	{
		discard;
	}
	// Glass (u_materialParams.w below nought)
	vec3 glassWater = vec3_splat(0.0);
	vec4 glassWays = vec4_splat(0.0); // across it and up it, as they lie on the screen
	float glassAlpha = u_materialParams.w < -0.5 ? clamp(-u_materialParams.w - 1.0, 0.0, 1.0) * texture2D(s_baseColor, v_texcoord0).a : 1.0;
	// A leaf on a card
	bool cutout = u_materialParams.w > 0.5;
	if (cutout && CutAway(texture2D(s_baseColor, v_texcoord0).a, v_worldPos, u_cameraPosition.xyz, u_materialParams.w, v_color0.a, gl_FragCoord.xy))
	{
		discard;
	}
	vec3 N = normalize(v_normal);
	// A surface set laid on from every side at once ("triplanar")
	vec3 surfaceAlbedo = vec3_splat(1.0);
	float surfaceRough = 1.0;
	// Where worn paint is worn through to the metal (0 to 1)
	float bare = 0.0;
	// What the relief of the ground keeps from the sun, and from the sky
	float reliefSun = 1.0;
	float reliefSky = 1.0;
	// On something that moves, laid on the thing itself
	bool onThing = u_surfaceParams.w > 0.5;
	if (u_surfaceParams.x > 0.0)
	{
		if (onThing)
		{
			N = normalize(v_localNormal);
		}
		vec3 facing = abs(N);
		if (u_surfaceParams.z > 0.5)
		{
			// Ground that stands otherwise than its smoothed normal says: laid on as it stands, not drawn out along it
			vec3 face = abs(normalize(cross(dFdx(v_fromEye), dFdy(v_fromEye)) + N * 1e-12));
			vec3 off = facing - face;
			facing = mix(facing, face, smoothstep(0.14, 0.45, max(off.x, max(off.y, off.z))));
		}
		vec3 blend = pow(facing, vec3_splat(4.0));
		blend /= max(blend.x + blend.y + blend.z, 1e-4);
		// Only the sides that show
		blend *= step(vec3_splat(0.03), blend);
		blend /= max(blend.x + blend.y + blend.z, 1e-4);
		vec3 at = (onThing ? v_localPos : v_worldPos) * u_surfaceParams.x;
		// Each side's picture the right way up
		vec2 uvX = vec2(at.z, -at.y);
		vec2 uvY = vec2(at.x, -at.z);
		vec2 uvZ = vec2(at.x, -at.y);
		// How each changes across the pixel, from the eye, where the steps between positions are finest
		vec3 fine = (onThing ? v_localPos : v_fromEye) * u_surfaceParams.x;
		vec3 dx = dFdx(fine);
		vec3 dy = dFdy(fine);
		vec2 dxX = vec2(dx.z, -dx.y);
		vec2 dyX = vec2(dy.z, -dy.y);
		vec2 dxY = vec2(dx.x, -dx.z);
		vec2 dyY = vec2(dy.x, -dy.z);
		vec2 dxZ = vec2(dx.x, -dx.y);
		vec2 dyZ = vec2(dy.x, -dy.y);
		vec3 s = sign(N);
		vec3 albedoSum = vec3_splat(0.0);
		float roughSum = 0.0;
		vec3 normalSum = vec3_splat(0.0);
		if (blend.x > 0.0)
		{
			vec3 nX = vec3_splat(0.0);
			vec4 c = OnSide(uvX, dxX, dyX, v_worldPos.zy, nX);
			// Whiteout blend
			nX = vec3(nX.xy * vec2(s.x, 1.0) + N.zy, abs(nX.z) * N.x);
			albedoSum += c.rgb * blend.x;
			roughSum += c.a * blend.x;
			normalSum += nX.zyx * blend.x;
		}
		if (blend.y > 0.0)
		{
			float inWide = 0.0;
			float inOther = 0.0;
			vec3 copies = vec3(1.0, 0.0, 0.0);
			vec2 uvFlat = uvY;
			if (u_surfaceParams.z > 0.5)
			{
				inWide = smoothstep(0.25, 0.75, SurfaceClouds(v_worldPos.xz * 0.11));
				inOther = smoothstep(0.25, 0.75, SurfaceClouds(v_worldPos.xz * 0.073 + vec2(9.1, 4.3)));
				copies = vec3((1.0 - inWide) * (1.0 - inOther), inWide * (1.0 - inOther), inOther);
				// Looked down into, close by
				float relief = smoothstep(15.0, 7.0, length(v_fromEye)) * smoothstep(0.75, 0.9, N.y);
				BRANCH if (relief > 0.0 && !onThing)
				{
					float most = min((1.0 - texture2DLod(s_normalMap, vec2_splat(0.5), 12.0).a) * GROUND_DEEP * 2.6, GROUND_DEEP);
					if (most > 0.002)
					{
						float lod = max(0.5 * log2(max(length(dxY) * length(dyY), 1.0e-14)) + log2(float(textureSize(s_normalMap, 0).x)), 0.0);
						vec3 look = normalize(u_cameraPosition.xyz - v_worldPos);
						float down = max(dot(look, N), 0.2);
						vec2 slide = -(look - N * dot(look, N)).xz / down * vec2(1.0, -1.0) * u_surfaceParams.x * relief;
						float steps = floor(mix(12.0, 6.0, smoothstep(0.3, 0.9, down)));
						float step_ = most / steps;
						float at_ = 0.0;
						float was = GroundDeep(uvY, copies, lod);
						float under = was;
						for (int i = 0; i < 12; ++i)
						{
							if (under <= at_ || at_ >= most)
							{
								break;
							}
							was = under - at_;
							at_ += step_;
							under = GroundDeep(uvY + slide * at_, copies, lod);
						}
						// Between the last two looks
						float past = max(at_ - under, 0.0);
						at_ -= at_ > 0.0 ? step_ * past / max(past + max(was, 0.0), 1.0e-5) : 0.0;
						uvY += slide * at_;
						float here = GroundDeep(uvY, copies, lod);
						// Its own stones and ridges between it and the sun
						vec3 sun = normalize(u_lightDirection.xyz);
						if (u_lightColor.w > 0.0 && sun.y > 0.02)
						{
							vec2 toward = sun.xz / max(length(sun.xz), 0.001) * vec2(1.0, -1.0) * u_surfaceParams.x;
							float rise = sun.y / max(length(sun.xz), 0.05);
							float over = 0.0;
							for (int k = 1; k <= 4; ++k)
							{
								float reach = 0.006 * float(k * k);
								over = max(over, here - GroundDeep(uvY + toward * reach, copies, lod) - reach * rise);
							}
							reliefSun = 1.0 - relief * blend.y * smoothstep(0.0, 0.008, over);
						}
						// Less of the sky down in it
						float sunk = max(here - GroundDeep(uvY, copies, max(lod + 3.0, 6.0)), 0.0);
						reliefSky = 1.0 - 0.55 * relief * blend.y * sunk / (sunk + 0.006);
					}
				}
			}
			vec3 nY = texture2DGrad(s_normalMap, uvY, dxY, dyY).xyz * 2.0 - 1.0;
			vec4 groundSample = texture2DGrad(s_baseColor, uvY, dxY, dyY);
			vec3 groundAlbedo = pow(groundSample.rgb, vec3_splat(2.2));
			float groundRough = groundSample.a;
			// On the ground, which is where a repeat shows
			if (u_surfaceParams.z > 0.5)
			{
				// Two more copies, each turned and at its own size
				vec2 wide = mul(mat2(0.788, -0.616, 0.616, 0.788), uvY) * 0.41 + vec2(0.37, 0.71);
				vec2 dxW = mul(mat2(0.788, -0.616, 0.616, 0.788), dxY) * 0.41;
				vec2 dyW = mul(mat2(0.788, -0.616, 0.616, 0.788), dyY) * 0.41;
				vec2 other = mul(mat2(0.326, 0.946, -0.946, 0.326), uvY) * 0.67 + vec2(0.13, 0.29);
				vec2 dxO = mul(mat2(0.326, 0.946, -0.946, 0.326), dxY) * 0.67;
				vec2 dyO = mul(mat2(0.326, 0.946, -0.946, 0.326), dyY) * 0.67;
				float w0 = copies.x;
				float w1 = copies.y;
				float w2 = copies.z;
				// The turned samples' bumps turned back into the ground's frame
				vec3 nWide = texture2DGrad(s_normalMap, wide, dxW, dyW).xyz * 2.0 - 1.0;
				nWide.xy = mul(mat2(0.788, 0.616, -0.616, 0.788), nWide.xy);
				vec3 nOther = texture2DGrad(s_normalMap, other, dxO, dyO).xyz * 2.0 - 1.0;
				nOther.xy = mul(mat2(0.326, -0.946, 0.946, 0.326), nOther.xy);
				nY = normalize(nY * w0 + nWide * w1 + nOther * w2);
				vec3 average = pow(texture2DLod(s_baseColor, vec2_splat(0.5), 12.0).rgb, vec3_splat(2.2));
				// Taken against the ground blurred: never less than it is already, this far off
				float across = max(max(length(dxY), length(dyY)), 1e-7);
				float blurred = log2(across * float(textureSize(s_baseColor, 0).x));
				vec3 marks0 = groundAlbedo - pow(texture2DLod(s_baseColor, uvY, max(7.0, blurred)).rgb, vec3_splat(2.2));
				vec4 wideSample = texture2DGrad(s_baseColor, wide, dxW, dyW);
				vec4 otherSample = texture2DGrad(s_baseColor, other, dxO, dyO);
				vec3 marks1 = pow(wideSample.rgb, vec3_splat(2.2)) - pow(texture2DLod(s_baseColor, wide, max(7.0, blurred - 1.29)).rgb, vec3_splat(2.2));
				vec3 marks2 = pow(otherSample.rgb, vec3_splat(2.2)) - pow(texture2DLod(s_baseColor, other, max(7.0, blurred - 0.58)).rgb, vec3_splat(2.2));
				vec3 blended = marks0 * w0 + marks1 * w1 + marks2 * w2;
				groundAlbedo = max(average + blended / sqrt(w0 * w0 + w1 * w1 + w2 * w2), vec3_splat(0.0));
				groundRough = groundRough * w0 + wideSample.a * w1 + otherSample.a * w2;
				// A second ground across the first
				if (u_blendParams.w > 0.0)
				{
					vec2 xz = v_worldPos.xz;
					float lay = -1.0;
					if (u_blendShape.x > 0.0)
					{
						// Large patches, their edges ragged down to the size of a footprint
						float field = SurfacePatches(xz * 0.017 + vec2(41.3, 13.7)) * 0.5 + SurfacePatches(xz * 0.053 + vec2(5.1, 23.9)) * 0.25 +
						              SurfacePatches(xz * 0.19 + vec2(2.3, 8.8)) * 0.13 + SurfacePatches(xz * 0.7 + vec2(7.7, 1.1)) * 0.08 +
						              SurfacePatches(xz * 2.3 + vec2(4.4, 9.2)) * 0.04;
						// Where the lie of the land puts it, on the crests or in the hollows (SiteTerrain::SecondLean)
						float lean = abs(v_texcoord0.y + 8191.0) < 0.5 ? v_texcoord0.x : 0.0;
						lay = (field - 0.5) * 0.75 + lean * 0.22 - (0.5 - u_blendShape.x) * 0.45;
					}
					if (u_blendShape.y > 0.0 && u_shelter.w > -1.0e8)
					{
						lay = max(lay, (u_shelter.w + u_blendShape.y * (0.6 + 0.8 * SurfacePatches(xz * 0.13 + vec2(3.3, 6.1))) - v_worldPos.y) * 0.25);
					}
					// Along a stream's banks and into its bed, its gravel and silt
					lay = max(lay, clamp((1.0 - v_color0.a) * 1.7, 0.0, 1.0) * 1.3 - 0.25);
					if (lay > -0.1)
					{
						float ratio = u_blendParams.w / u_surfaceParams.x;
						vec2 bY = uvFlat * ratio;
						vec2 bdx = dxY * ratio;
						vec2 bdy = dyY * ratio;
						vec2 bO = vec2(-bY.y, bY.x) * 0.43 + vec2(0.31, 0.57);
						vec2 odx = vec2(-bdx.y, bdx.x) * 0.43;
						vec2 ody = vec2(-bdy.y, bdy.x) * 0.43;
						vec4 b0 = texture2DGrad(s_blendColor, bY, bdx, bdy);
						vec4 b1 = texture2DGrad(s_blendColor, bO, odx, ody);
						vec3 bAverage = pow(texture2DLod(s_blendColor, vec2_splat(0.5), 12.0).rgb, vec3_splat(2.2));
						float bBlurred = log2(across * ratio * float(textureSize(s_blendColor, 0).x));
						vec3 bMarks0 = pow(b0.rgb, vec3_splat(2.2)) - pow(texture2DLod(s_blendColor, bY, max(7.0, bBlurred)).rgb, vec3_splat(2.2));
						vec3 bMarks1 = pow(b1.rgb, vec3_splat(2.2)) - pow(texture2DLod(s_blendColor, bO, max(7.0, bBlurred - 1.22)).rgb, vec3_splat(2.2));
						vec3 bAlbedo = max(bAverage + (bMarks0 * (1.0 - inWide) + bMarks1 * inWide) / sqrt((1.0 - inWide) * (1.0 - inWide) + inWide * inWide),
						                   vec3_splat(0.0));
						// Its own colour (u_blendParams.xyz, over its average)
						vec3 target = mix(vec3_splat(dot(bAlbedo, vec3(0.2126, 0.7152, 0.0722))), bAlbedo, u_surfaceParams.y) * u_blendParams.xyz;
						vec3 want = target / max(u_baseColor.rgb * v_color0.rgb, vec3_splat(0.002));
						float wantLuma = dot(want, vec3(0.2126, 0.7152, 0.0722));
						bAlbedo = max((want - wantLuma * (1.0 - u_surfaceParams.y)) / max(u_surfaceParams.y, 0.05), vec3_splat(0.0));
						vec3 q = texture2DGrad(s_blendNormal, bO, odx, ody).xyz * 2.0 - 1.0;
						vec3 bN = mix(texture2DGrad(s_blendNormal, bY, bdx, bdy).xyz * 2.0 - 1.0, vec3(q.y, -q.x, q.z), inWide);
						float higher = dot(mix(b0.rgb, b1.rgb, inWide) - groundSample.rgb, vec3(0.2126, 0.7152, 0.0722));
						float into = smoothstep(-0.015, 0.015, lay + clamp(higher * 0.2, -0.05, 0.05));
						groundAlbedo = mix(groundAlbedo, bAlbedo, into);
						reliefSun = mix(reliefSun, 1.0, into);
						reliefSky = mix(reliefSky, 1.0, into);
						groundRough = mix(groundRough, mix(b0.a, b1.a, inWide), into);
						nY = normalize(mix(nY, bN, into));
					}
				}
				// Lighter and darker by patches larger still
				groundAlbedo *= (0.84 + 0.32 * SurfaceClouds(v_worldPos.xz * 0.023 + vec2_splat(17.0))) *
				                (0.93 + 0.14 * SurfaceClouds(v_worldPos.xz * 0.061 + vec2(3.7, 11.0)));
			}
			nY = vec3(nY.xy * vec2(s.y, 1.0) + N.xz, abs(nY.z) * N.y);
			albedoSum += groundAlbedo * blend.y;
			roughSum += groundRough * blend.y;
			normalSum += nY.xzy * blend.y;
		}
		if (blend.z > 0.0)
		{
			vec3 nZ = vec3_splat(0.0);
			vec4 c = OnSide(uvZ, dxZ, dyZ, v_worldPos.xy + vec2_splat(71.0), nZ);
			nZ = vec3(nZ.xy * vec2(-s.z, 1.0) + N.xy, abs(nZ.z) * N.z);
			albedoSum += c.rgb * blend.z;
			roughSum += c.a * blend.z;
			normalSum += nZ.xyz * blend.z;
		}
		surfaceAlbedo = mix(vec3_splat(dot(albedoSum, vec3(0.2126, 0.7152, 0.0722))), albedoSum, u_surfaceParams.y);
		if (u_wearParams.w > 0.0)
		{
			// Worn paint
			float high = max(albedoSum.r, max(albedoSum.g, albedoSum.b));
			float low = min(albedoSum.r, min(albedoSum.g, albedoSum.b));
			float saturation = (high - low) / max(high, 1e-3);
			vec3 placed = onThing ? v_localPos : v_worldPos;
			float patches = SurfacePatches(placed.xz * 0.09 + placed.yy * 0.05 + vec2(3.1, 7.7));
			// Worn only in some places
			float worn = smoothstep(1.05 - u_wearParams.w, 1.25 - u_wearParams.w, patches);
			bare = smoothstep(0.55, 0.25, saturation) * worn;
			float paintShade = clamp(high, 0.02, 1.0);
			surfaceAlbedo = mix(vec3_splat(paintShade), u_wearParams.xyz / max(u_baseColor.rgb, vec3_splat(0.04)), bare);
			// Grime, darker in the patches it has gathered in
			surfaceAlbedo *= mix(1.0, 0.82, smoothstep(0.55, 0.9, SurfacePatches(placed.xz * 0.21 + placed.yy * 0.17)));
		}
		surfaceRough = roughSum;
		vec3 Ng = N;
		N = normalize(normalSum);
		// Where it is steep, the second set
		float rock = u_steepParams.w > 0.0 ? 1.0 - smoothstep(0.72, 0.94, Ng.y) : 0.0;
		// A stream's bed
		float bed = u_steepParams.w > 0.0 && u_blendParams.w > 0.0 ? clamp((1.0 - v_color0.a) * 1.7, 0.0, 1.0) : 0.0;
		rock = max(rock, smoothstep(0.35, 0.9, bed) * 0.9);
		// Now and then on a gentle rise, an outcrop of it where the ground is thin over it
		if (u_steepParams.w > 0.0)
		{
			float spread = SurfacePatches(v_worldPos.xz * 0.035 + vec2(7.3, 1.9)) * 0.65 + SurfacePatches(v_worldPos.xz * 0.11) * 0.35;
			float grain = dot(surfaceAlbedo, vec3(0.2126, 0.7152, 0.0722));
			rock = max(rock, smoothstep(0.68, 0.74, spread + (grain - 0.5) * 0.08) * smoothstep(0.996, 0.975, Ng.y) * 0.9);
		}
		// Its gradients too, outside the branch
		float steepScale = u_steepParams.w / max(u_surfaceParams.x, 1e-6);
		vec2 sX = uvX * steepScale;
		vec2 sY = uvY * steepScale;
		vec2 sZ = uvZ * steepScale;
		if (rock > 0.001)
		{
			float other = smoothstep(0.35, 0.65, SurfacePatches(vec2(v_worldPos.x + v_worldPos.y * 0.7, v_worldPos.z - v_worldPos.y * 0.6) * 0.09));
			float away = 0.75 * smoothstep(25.0, 130.0, length(v_fromEye));
			vec3 rockAlbedo = vec3_splat(0.0);
			float rockRough = 0.0;
			vec3 rockSum = vec3_splat(0.0);
			if (blend.x > 0.0)
			{
				vec3 r = vec3_splat(0.0);
				vec4 rc = RockSide(sX, dxX * steepScale, dyX * steepScale, other, away, r);
				rockAlbedo += rc.rgb * blend.x;
				rockRough += rc.a * blend.x;
				r = vec3(r.xy * vec2(s.x, 1.0) + Ng.zy, abs(r.z) * Ng.x);
				rockSum += r.zyx * blend.x;
			}
			if (blend.y > 0.0)
			{
				vec3 r = vec3_splat(0.0);
				vec4 rc = RockSide(sY, dxY * steepScale, dyY * steepScale, other, away, r);
				rockAlbedo += rc.rgb * blend.y;
				rockRough += rc.a * blend.y;
				r = vec3(r.xy * vec2(s.y, 1.0) + Ng.xz, abs(r.z) * Ng.y);
				rockSum += r.xzy * blend.y;
			}
			if (blend.z > 0.0)
			{
				vec3 r = vec3_splat(0.0);
				vec4 rc = RockSide(sZ, dxZ * steepScale, dyZ * steepScale, other, away, r);
				rockAlbedo += rc.rgb * blend.z;
				rockRough += rc.a * blend.z;
				r = vec3(r.xy * vec2(-s.z, 1.0) + Ng.xy, abs(r.z) * Ng.z);
				rockSum += r.xyz * blend.z;
			}
			// Lighter and darker over a hillside
			rockAlbedo *= 0.8 + 0.4 * SurfaceClouds(vec2(v_worldPos.x + v_worldPos.y * 0.6, v_worldPos.z - v_worldPos.y * 0.5) * 0.027 + vec2(5.3, 2.9));
			rockAlbedo *= u_steepParams.xyz;
			vec3 rockN = normalize(rockSum);
			rockAlbedo = mix(vec3_splat(dot(rockAlbedo, vec3(0.2126, 0.7152, 0.0722))), rockAlbedo, 0.35);
			surfaceAlbedo = mix(surfaceAlbedo, rockAlbedo, rock);
			surfaceRough = mix(surfaceRough, rockRough, rock);
			N = normalize(mix(N, rockN, rock));
		}
	}
	if (u_surfaceParams.x > 0.0 && onThing)
	{
		if (u_surfaceParams.w > 1.5)
		{
			// Back from the body at rest to the body as it is
			vec3 restN = normalize(v_localNormal);
			restN = vec3(restN.x, restN.z, -restN.y);
			vec3 bumped = vec3(N.x, N.z, -N.y);
			vec3 nowN = normalize(v_normal);
			vec3 axis = cross(restN, nowN);
			float turn = max(dot(restN, nowN), -0.99);
			vec3 turned = bumped * turn + cross(axis, bumped) + axis * (dot(axis, bumped) / (1.0 + turn));
			N = normalize(mix(nowN, turned, v_organic.y));
			surfaceAlbedo = mix(vec3_splat(1.0) / max(u_baseColor.rgb, vec3_splat(0.05)), surfaceAlbedo, v_organic.y);
			surfaceRough = mix(0.75, surfaceRough, v_organic.y);
		}
		else
		{
			N = normalize(mul(u_thing, vec4(N, 0.0)).xyz);
		}
	}
	// Or a model's own baked normal map, by its texture coordinates (Material::normalByUV)
	vec2 packedShine = vec2(-1.0, 0.0);
	float woven = 0.0;
	if (u_surfaceParams.x <= 0.0 && u_blendShape.z > 0.5)
	{
		vec4 mapped = texture2D(s_normalMap, v_texcoord0);
		vec3 mapN = mapped.xyz * 2.0 - 1.0;
		if (u_blendShape.z > 1.5)
		{
			mapN.z = sqrt(max(1.0 - dot(mapN.xy, mapN.xy), 0.04));
			packedShine = mapped.zw;
		}
		if (u_blendShape.w > 0.0)
		{
			// Cloth: threads over and under, a thicker one at each square's edge, gone where they are finer than the picture
			vec2 square = v_texcoord0 * u_blendShape.w;
			vec2 threads = square * 6.0;
			vec2 wide = fwidth(square);
			float squareWide = max(wide.x, wide.y);
			float fine = 1.0 - smoothstep(0.25, 0.7, squareWide * 6.0);
			float grid = 1.0 - smoothstep(0.25, 0.7, squareWide);
			vec2 in_ = fract(threads) - vec2_splat(0.5);
			float over = mod(floor(threads.x) + floor(threads.y), 2.0);
			vec2 round = over > 0.5 ? vec2(in_.x, in_.y * 0.25) : vec2(in_.x * 0.25, in_.y);
			vec2 edge = fract(square) - vec2_splat(0.5);
			vec2 ridge = smoothstep(vec2_splat(0.38), vec2_splat(0.5), abs(edge));
			vec2 ridgeSide = sign(edge) * ridge * (vec2_splat(1.0) - ridge) * 2.0;
			mapN.xy += round * 0.75 * fine - ridgeSide * 0.8 * grid;
			float gap = dot(in_, in_) * 2.0;
			surfaceAlbedo *= 1.0 - 0.3 * (gap - 0.33) * fine + 0.12 * (max(ridge.x, ridge.y) - 0.24) * grid;
			woven = 1.0;
		}
		mapN.y = -mapN.y;
		vec3 dp1 = dFdx(v_fromEye);
		vec3 dp2 = dFdy(v_fromEye);
		vec2 duv1 = dFdx(v_texcoord0);
		vec2 duv2 = dFdy(v_texcoord0);
		vec3 dp2perp = cross(dp2, N);
		vec3 dp1perp = cross(N, dp1);
		vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
		vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
		float invmax = inversesqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
		N = normalize(T * (mapN.x * invmax) + B * (mapN.y * invmax) + N * mapN.z);
	}
	vec3 V = normalize(u_cameraPosition.xyz - v_worldPos);
	// A card is seen from both sides
	if (u_materialParams.w > 1.5)
	{
		// Grass takes the light as the ground it stands on does
		N = normalize(N + vec3(0.0, 1.2, 0.0));
	}
	else if (cutout && dot(N, V) < 0.0)
	{
		N = -N;
	}
	// Pressed into the ground: looked down into, not only shaded
	float printed = 0.0;
	float level0 = -1.0; // how level the ground is under what is pressed into it
	float printShade = reliefSun;
	float printOpen = reliefSky;
	if (u_groundParams.x > 0.5 && u_materialParams.z < -0.5 && !cutout && N.y > 0.4)
	{
		vec2 fromEye = abs(v_worldPos.xz - u_cameraPosition.xz);
		float out_ = max(fromEye.x, fromEye.y);
		float seen = 1.0 - smoothstep(38.0, 47.0, out_);
		if (seen > 0.0)
		{
			float close = 1.0 - smoothstep(8.5, 11.5, out_);
			// Deep to look at a good way past where it is drawn finely
			float relief = 1.0 - smoothstep(26.0, 38.0, out_);
			vec3 up = normalize(v_normal);
			float down = max(dot(V, up), 0.16);
			// How far across the ground a look goes for each metre down into it
			vec2 slide = -(V - up * dot(V, up)).xz / down;
			vec2 at = v_worldPos.xz;
			vec4 coarse = texture2DLod(s_reflection, at * u_marks[0].y, 0.0);
			// What is heaped up between the eye and here
			float raised = max(coarse.z, max(texture2DLod(s_reflection, (at - slide * 0.025) * u_marks[0].y, 0.0).z,
			                   max(texture2DLod(s_reflection, (at - slide * 0.06) * u_marks[0].y, 0.0).z, texture2DLod(s_reflection, (at - slide * 0.12) * u_marks[0].y, 0.0).z)));
			if (relief > 0.001 && (raised > 0.0 || abs(coarse.z) + coarse.w > 0.0))
			{
				float deepest = clamp(-coarse.z * 2.2 + 0.05, 0.05, 0.36);
				float from = -clamp(raised * 1.6 + 0.004, 0.004, 0.24);
				float steps = floor(mix(8.0, 12.0, close) + 14.0 * clamp((deepest - from) * 3.0 - 0.15, 0.0, 1.0));
				float step_ = (deepest - from) / steps;
				float before = from;
				float hit = 0.0;
				for (int i = 0; i <= 26; ++i)
				{
					if (float(i) > steps)
					{
						break;
					}
					float deep = from + step_ * float(i);
					float gap = deep + MarkAt(at + slide * deep, close).x;
					if (gap >= 0.0)
					{
						hit = deep;
						if (i > 0)
						{
							// Closer in on a steep side
							float over = before;
							float under = deep;
							for (int k = 0; k < 4; ++k)
							{
								float middle = 0.5 * (over + under);
								if (middle + MarkAt(at + slide * middle, close).x >= 0.0)
								{
									under = middle;
								}
								else
								{
									over = middle;
								}
							}
							hit = 0.5 * (over + under);
						}
						break;
					}
					before = deep;
					hit = deep;
				}
				at += slide * hit * relief;
			}
			vec2 here = MarkAt(at, close);
			float apart = mix(0.05, u_marks[0].z, close);
			vec2 slope = vec2(MarkAt(at + vec2(apart, 0.0), close).x - MarkAt(at - vec2(apart, 0.0), close).x,
			                  MarkAt(at + vec2(0.0, apart), close).x - MarkAt(at - vec2(0.0, apart), close).x) / (2.0 * apart);
			slope = clamp(slope, vec2_splat(-2.5), vec2_splat(2.5)) * seen;
			level0 = N.y;
			N = normalize(N - vec3(slope.x, 0.0, slope.y));
			printed = here.y * seen;
			// Less of the sky down in it
			float around = 0.25 * (MarkAt(at + vec2(0.09, 0.0), close).x + MarkAt(at - vec2(0.09, 0.0), close).x + MarkAt(at + vec2(0.0, 0.09), close).x + MarkAt(at - vec2(0.0, 0.09), close).x);
			float sunk = max(around - here.x, 0.0);
			printOpen *= 1.0 - 0.6 * seen * sunk / (sunk + 0.03);
			// Its own sides between it and the sun
			vec3 sun = normalize(u_lightDirection.xyz);
			if (relief > 0.001 && u_lightColor.w > 0.0 && sun.y > 0.02)
			{
				float rise = sun.y / max(length(sun.xz), 0.05);
				vec2 toward = sun.xz / max(length(sun.xz), 0.001);
				float over = 0.0;
				for (int k = 1; k <= 5; ++k)
				{
					float reach = 0.014 * float(k * k) * 0.5 + 0.008;
					over = max(over, MarkAt(at + toward * reach, close).x - here.x - reach * rise);
				}
				printShade *= 1.0 - relief * smoothstep(0.0, mix(0.02, 0.008, close), over);
			}
		}
	}
	vec3 L = normalize(u_lightDirection.xyz);
	vec3 H = normalize(L + V);

	float NoL = max(dot(N, L), 0.0);
	float NoV = max(dot(N, V), 1e-4);
	float NoH = max(dot(N, H), 0.0);
	float VoH = max(dot(V, H), 0.0);

	// The texture is always bound
	vec4 sampled = u_surfaceParams.x > 0.0 ? vec4_splat(1.0) : texture2D(s_baseColor, v_texcoord0);
	vec3 textured = sampled.rgb;
	// Downloads arrive with textures authored in gamma space
	textured = pow(textured, vec3_splat(2.2));
	// A blade of grass or a petal close up: dark at its root, a rib along it and fine veins, some gone dry at the tip
	if (abs(u_materialParams.w - 3.0) < 0.1 || u_materialParams.w > 4.5)
	{
		bool blade = u_materialParams.w < 3.5;
		float x = v_texcoord0.x * 2.0 - 1.0;
		float up = 1.0 - fract(v_texcoord0.y * 2.0);
		float fine = 1.0 - smoothstep(0.12, 0.45, fwidth(v_texcoord0.x));
		float veins = mix(0.5, 0.5 + 0.5 * cos(x * 22.0), fine);
		float rib = (1.0 - smoothstep(0.03, 0.2, abs(x))) * fine;
		float patchy = SurfacePatches(vec2(v_worldPos.x * 23.0 + x * 0.6, up * 7.0 + v_worldPos.z * 19.0));
		if (blade)
		{
			textured *= mix(0.66, 1.12, smoothstep(0.0, 0.7, up)) * mix(0.74, 1.08, veins) * mix(0.72, 1.24, patchy) * (1.0 + 0.4 * rib) * mix(1.0, 0.8, smoothstep(0.55, 1.0, abs(x)) * fine);
			textured *= mix(vec3_splat(1.0), vec3(1.6, 1.12, 0.62), smoothstep(0.55, 0.95, up) * smoothstep(0.48, 0.72, patchy));
		}
		else
		{
			// Leaves and stalks by their green: side veins slanting off the rib. Petals: long veins, deeper towards the middle of the flower
			float green = smoothstep(0.0, 0.08, v_color0.g - max(v_color0.r, v_color0.b));
			float slant = mix(0.5, 0.5 + 0.5 * cos(up * 95.0 - abs(x) * 9.0), fine);
			float leaf = mix(0.62, 1.12, slant) * mix(0.72, 1.2, patchy) * (1.0 + 0.45 * rib) * mix(0.6, 1.0, smoothstep(0.0, 0.3, up));
			float long_ = mix(0.5, 0.5 + 0.5 * cos(x * 15.0 + 2.0 * patchy), fine);
			float petal = mix(0.7, 1.06, long_) * mix(0.78, 1.12, patchy) * mix(1.0, 0.82, rib);
			textured *= mix(petal, leaf, green);
			textured *= mix(vec3_splat(1.0), vec3(1.35, 1.05, 0.7), green * smoothstep(0.62, 0.8, patchy));
		}
	}
	// The colour painted on each vertex, white for nearly everything
	vec3 albedo = u_baseColor.rgb * textured * v_color0.rgb * surfaceAlbedo;
	float metallic = clamp(u_materialParams.x, 0.0, 1.0);
	// Clamp roughness away from zero
	float roughness = clamp(u_materialParams.y * (u_materialParams.w > 1.5 ? 1.0 : v_color0.a) * surfaceRough, 0.045, 1.0);
	if (packedShine.x >= 0.0)
	{
		metallic = clamp(packedShine.x, 0.0, 1.0);
		roughness = clamp(packedShine.y, 0.045, 1.0);
	}
	// Cloth throws the light back off its fuzz at the edges, and has no shine
	roughness = mix(roughness, max(roughness, 0.88), woven);
	albedo *= 1.0 + woven * 0.45 * pow(1.0 - NoV, 3.0);
	// Paint worn through
	metallic = mix(metallic, 0.7, bare);
	roughness = mix(roughness, clamp(roughness * 0.75, 0.2, 0.6), bare);

	// How much of the sky reaches this point
	float skySlack = shadowSlack(u_skyShadowParams.y, abs(N.y), 1.0, u_shadowTexelWorld.y, 1.0);
	skySlack = mix(min(skySlack, 0.2), skySlack, smoothstep(0.3, 0.7, abs(N.y)));
	// Grass by the sky straight over it alone
	float skyReaches = skyReaching(v_worldPos, u_materialParams.w > 1.5 ? vec3(0.0, 1.0, 0.0) : N, skySlack);
	vec3 roomLow = step(u_shutRoom[0].xyz, v_worldPos);
	vec3 roomHigh = step(v_worldPos, u_shutRoom[1].xyz);
	float inRoom = u_shutRoom[0].w * roomLow.x * roomLow.y * roomLow.z * roomHigh.x * roomHigh.y * roomHigh.z;
	skyReaches *= 1.0 - inRoom;
	// A pane mirrors all that lies in front of it, not what stands over one spot of it
	bool pane = u_materialParams.w < -0.5;
	if (pane)
	{
		vec3 out_ = normalize(vec3(N.x, max(N.y, 0.0), N.z) + vec3(0.0, 1.0e-3, 0.0));
		skyReaches = (skyReaches + skyReaching(v_worldPos + out_ * 1.2, N, skySlack) + skyReaching(v_worldPos + out_ * 2.6, N, skySlack)) / 3.0;
		skyReaches = smoothstep(0.0, 1.0, skyReaches);
	}
	// Somebody's suit, all that lies on it placed by how it hangs on them at rest: its height up from their feet, and which way it faces
	bool onBody = u_surfaceParams.w > 1.1;
	float bodyUp = u_surfaceParams.w > 1.5 ? v_localPos.z : v_localPos.y;
	float bodyFacing = u_surfaceParams.w > 1.5 ? normalize(v_localNormal).z : normalize(v_localNormal).y;
	// Rained on (u_surfaceWeather.x)
	float puddle = 0.0;
	// The foam of a wave washing up a shore, laid over after the wet
	float foam = 0.0;
	// The ground along open water wet from it, and what is under it dark with it
	bool byWater = u_shelter.w > -1.0e8 && v_worldPos.y < u_shelter.w + 1.0;
	if (u_organic.x < 0.5 && u_baseColor.w > 0.001 && (u_surfaceWeather.x > 0.001 || u_surfaceWeather.y > 0.001 || u_shelter.z > 0.0 || u_blown[0].w != 0.0 || byWater))
	{
		float exposed = u_baseColor.w;
		float open = smoothstep(0.3, 0.8, skyReaches);
		float under = u_baseColor.w > 0.995 && u_shelter.z > 0.0
			? (1.0 - smoothstep(u_shelter.z * 0.8, u_shelter.z, length(v_worldPos.xz - u_shelter.xy))) * (1.0 - open) : 0.0;
		// Fanned out over the floor inside an opening, thinner further in
		vec2 blown = vec2_splat(0.0);
		for (int b = 0; b < 6; b++)
		{
			vec4 from = u_blown[b * 2];
			if (from.w == 0.0)
			{
				break;
			}
			vec4 way = u_blown[b * 2 + 1];
			vec3 off = v_worldPos - from.xyz;
			float along = dot(off.xz, way.xy);
			if (along > -0.6 && along < way.w && abs(off.y) < 1.0)
			{
				float side = abs(off.x * way.y - off.z * way.x);
				float fan = 1.0 - smoothstep(way.z * 0.7, way.z + 0.25 + 0.4 * max(along, 0.0), side);
				float lain = abs(from.w) * fan * (1.0 - max(along, 0.0) / way.w);
				blown = from.w > 0.0 ? vec2(max(blown.x, lain), blown.y) : vec2(blown.x, max(blown.y, lain));
			}
		}
		// Soaked evenly while it rains
		float soaked = u_surfaceWeather.x * open * smoothstep(0.0, 0.15, exposed);
		float drying = SurfaceClouds((onBody ? v_localPos.xz : v_worldPos.xz * 0.21) + vec2(5.1, 1.7));
		float wet = max(smoothstep(drying * 0.6, drying * 0.6 + 0.4, soaked), max(u_surfaceWeather.z * under, smoothstep(drying * 0.5, drying * 0.5 + 0.3, blown.y))) * mix(0.55, 1.0, max(N.y, 0.0));
		// Only out under the sky
		if (byWater && exposed > 0.995 && u_groundParams.z > 0.5 && (open > 0.3 || u_groundParams.z > 2.5))
		{
			// Wet up the shore from the water's edge, and darker still under it
			wet = max(wet, 1.0 - smoothstep(u_shelter.w + 0.05, u_shelter.w + 0.9, v_worldPos.y));
			albedo *= mix(1.0, 0.55, smoothstep(u_shelter.w, u_shelter.w - 0.8, v_worldPos.y));
			// The wash
			float above = v_worldPos.y - u_shelter.w;
			if (u_groundParams.z > 1.5 && above > -0.05 && above < 0.6)
			{
				float t = u_groundParams.y * 0.11 + SurfaceClouds(v_worldPos.xz * 0.015) * 0.8;
				float cycle = fract(t);
				float reach = 0.15 + 0.3 * SurfacePatches(v_worldPos.xz * 0.04 + vec2_splat(floor(t) * 7.31));
				float up = cycle < 0.25 ? smoothstep(0.0, 0.25, cycle) : 1.0 - smoothstep(0.25, 1.0, cycle);
				float edge = reach * up + 0.03 * (SurfacePatches(v_worldPos.xz * 1.7) - 0.5);
				float covered = smoothstep(edge + 0.01, edge - 0.02, above);
				wet = max(wet, covered);
				albedo *= mix(vec3_splat(1.0), vec3(0.7, 0.8, 0.85), covered);
				// Foam at the edge as it comes up, thinning as it goes back
				vec2 lace = vec2(v_worldPos.x * 0.8 - v_worldPos.z * 0.6, v_worldPos.x * 0.6 + v_worldPos.z * 0.8);
				float thick = 0.012 + 0.03 * SurfacePatches(lace * 0.7 + vec2_splat(floor(t) * 3.7));
				float holes = SurfacePatches(lace * 2.3 + vec2_splat(cycle * 1.5)) * 0.65 + SurfacePatches(vec2(lace.y, -lace.x) * 6.1) * 0.35;
				foam = (1.0 - smoothstep(thick * 0.4, thick, abs(above - edge))) * mix(1.0, 0.35, smoothstep(0.25, 0.6, cycle)) * step(0.02, edge)
					* smoothstep(0.34, 0.58, holes);
			}
		}
		// Puddles: only once it is soaked, a few metres across and few, on what is truly flat
		if (!cutout && !onBody)
		{
			vec3 shape = normalize(v_normal);
			// None under open water, nor on the shore it washes over
			float pooled = smoothstep(0.55, 1.0, soaked) * (u_shelter.w > -1.0e8 ? smoothstep(u_shelter.w + 0.3, u_shelter.w + 0.6, v_worldPos.y) : 1.0);
			float lie = SurfaceClouds(v_worldPos.xz * 0.16 + vec2(2.3, 8.1));
			// Few even in the heaviest rain
			float edge = 0.95 - 0.1 * pooled;
			float level = smoothstep(0.985, 0.997, shape.y);
			puddle = pooled * level * smoothstep(edge, edge + 0.025, lie);
			float rim = pooled * level * smoothstep(edge - 0.07, edge, lie) * (1.0 - puddle);
			albedo *= mix(1.0, 0.8, rim) * mix(1.0, 0.35, puddle);
			if (puddle > 0.0)
			{
				N = normalize(mix(N, shape, puddle));
				H = normalize(L + V);
				NoL = max(dot(N, L), 0.0);
				NoV = max(dot(N, V), 1e-4);
				NoH = max(dot(N, H), 0.0);
				VoH = max(dot(V, H), 0.0);
			}
		}
		albedo *= mix(1.0, mix(0.85, 0.55, roughness), wet);
		// Glossed by the wet only where it is a film of water in the air
		float film = u_shelter.w > -1.0e8 ? 1.0 - smoothstep(0.1, 0.5, u_shelter.w - v_worldPos.y) : 1.0;
		roughness = mix(roughness, mix(roughness * 0.45, 0.05, puddle), wet * film);
		albedo = mix(albedo, vec3(0.8, 0.83, 0.85), foam * 0.85);
		roughness = mix(roughness, 0.6, foam);
		float facing = cutout ? 0.45 : smoothstep(0.4, 0.75, max(N.y, level0));
		// A person's suit, and what is carried or lies about
		bool worn = u_surfaceParams.w > 0.5 && exposed < 0.995;
		float lies = max(u_surfaceWeather.y * exposed * open, u_surfaceWeather.w * under) * facing;
		// Its patches where they lie on the thing itself, and drifts only on what is kept clear
		float patches = 1.0 - u_surfaceWeather.y * smoothstep(0.2, 0.7, exposed);
		float snow = smoothstep(0.0, 0.25, lies - 0.35 * SurfaceClouds(v_localPos.xz * 0.6 + vec2_splat(4.0)) * patches);
		float inside = 0.0;
		if (blown.x > 0.0 && !onBody)
		{
			float ragged = 0.6 * SurfaceClouds(v_localPos.xz * 1.7 + vec2_splat(2.0)) + 0.4 * SurfaceClouds(v_localPos.xz * 6.5);
			inside = smoothstep(0.0, 0.16, blown.x * 1.3 - 0.55 * ragged) * facing;
		}
		// On somebody it stays where it came down as they move: caked on what looks up as they stand, in clumps down the sides
		if (worn)
		{
			vec2 lain = vec2(v_localPos.x + v_localPos.y * 0.5, v_localPos.z + v_localPos.y * 0.8);
			float fine = 1.0 - smoothstep(0.0015, 0.005, length(fwidth(lain)));
			float clumps = 0.5 * SurfaceClouds(lain * 8.0 + vec2_splat(4.0)) + 0.3 * SurfaceClouds(lain * 27.0) + 0.2 * mix(0.5, SurfaceClouds(lain * 95.0), fine);
			float reach = smoothstep(-0.3, 0.75, onBody ? bodyFacing : N.y);
			float over = reach * u_surfaceWeather.y * exposed * (onBody ? 1.0 : open) * 1.7 - 0.9 * clumps;
			snow = smoothstep(0.0, 0.07, over);
			// Thicker in from its edge
			float thick = 0.007 * smoothstep(0.0, 0.3, over) + 0.0008 * fine * snow * SurfaceClouds(lain * 210.0);
			vec3 stepX = dFdx(v_worldPos);
			vec3 stepY = dFdy(v_worldPos);
			vec3 besideX = cross(stepY, N);
			vec3 besideY = cross(N, stepX);
			float across = dot(stepX, besideX);
			vec3 slope = (besideX * dFdx(thick) + besideY * dFdy(thick)) * sign(across);
			vec3 raised = max(abs(across), 1.0e-9) * N - slope;
			N = normalize(mix(N, normalize(raised), 0.8));
			H = normalize(L + V);
			NoL = max(dot(N, L), 0.0);
			NoV = max(dot(N, V), 1e-4);
			NoH = max(dot(N, H), 0.0);
			VoH = max(dot(V, H), 0.0);
		}
		snow = max(snow, inside);
		// Trodden thin, the ground shows through it
		snow *= 1.0 - 0.7 * printed * (1.0 - smoothstep(0.3, 0.9, u_surfaceWeather.y));
		// Sand and ash lie thinner, and not on ground that is that already
		snow *= mix(u_materialParams.z < -0.5 ? 0.0 : 0.82, 1.0, u_marks[2].w);
		albedo = mix(albedo, u_marks[2].rgb, snow);
		roughness = mix(roughness, mix(0.92, 0.75, u_marks[2].w), snow);
		metallic = mix(metallic, 0.0, snow);
	}
	// A suit that has been worked in: a film of grime, thicker low down, and its plates rubbed at their edges
	if (u_surfaceParams.w > 1.5 && u_organic.x < 0.5 && !pane && !cutout)
	{
		vec2 at = vec2(v_localPos.x + v_localPos.y * 0.7, v_localPos.z + v_localPos.y * 0.3);
		float smear = smoothstep(0.38, 0.8, SurfaceClouds(at * 6.0));
		float rub = smoothstep(0.45, 0.8, SurfaceClouds(at * 19.0 + vec2(6.0, 2.0)));
		float low = 1.0 - smoothstep(0.05, 1.25, v_localPos.z);
		float grime = clamp((0.2 + 0.4 * low) * smear + 0.12 * rub + 0.1 * low, 0.0, 0.7);
		float fine = length(fwidth(v_localPos));
		float bend = length(fwidth(normalize(v_localNormal))) / max(fine, 1.0e-5);
		float edge = smoothstep(55.0, 150.0, bend) * (1.0 - smoothstep(0.55, 0.75, roughness)) * (0.3 + 0.7 * rub) * (1.0 - smoothstep(0.0015, 0.004, fine));
		albedo = mix(albedo, vec3(0.15, 0.135, 0.115), grime * 0.6);
		albedo = mix(albedo, vec3(0.4, 0.4, 0.39), edge * 0.5);
		roughness = mix(roughness, 0.85, grime);
	}
	// Picked up walking and crawling, thickest at the feet
	if (u_organic.x < 0.5 && !pane && u_organicBeat.x + u_organicBeat.z > 0.001)
	{
		float up = onBody ? bodyUp : v_worldPos.y - u_organicBeat.y;
		float loose = SurfaceClouds(onBody ? vec2(v_localPos.x + v_localPos.y * 0.5, v_localPos.z + v_localPos.y * 0.8) * 9.0 : v_texcoord0 * 9.0);
		float low = u_organicBeat.x * (1.0 - smoothstep(0.05, 0.12 + 1.0 * u_organicBeat.x, up + 0.22 * (loose - 0.5)));
		float soil = 0.85 * clamp(max(low, u_organicBeat.z * mix(0.45, 1.0, loose)), 0.0, 1.0);
		albedo = mix(albedo, u_organic.yzw, soil);
		roughness = mix(roughness, 0.92, soil);
		metallic *= 1.0 - soil;
	}
	// Wet through on the thing itself, beads of it standing there and running down
	if (u_organic.x < -0.001 && !pane)
	{
		// How far up it goes is packed with it (SceneRenderer::LookOf)
		float wetUp = floor(-u_organic.x * 0.5 + 1.0e-4);
		float soaked = -u_organic.x - wetUp * 2.0;
		bool falling = soaked > 1.0;
		soaked -= falling ? 1.0 : 0.0;
		if (wetUp < 99.5)
		{
			vec3 on = onBody ? v_localPos : v_worldPos;
			float edge = (onBody ? bodyUp : v_worldPos.y - u_organicBeat.y) - wetUp * 0.02 - 0.05 * SurfaceClouds(on.xz * 9.0 + on.yy * 3.0);
			soaked *= 1.0 - smoothstep(-0.06, 0.03, edge);
		}
		vec3 spot = u_surfaceParams.w > 1.5 ? vec3(v_localPos.x, v_localPos.z, -v_localPos.y) : u_surfaceParams.w > 0.5 ? v_localPos : v_worldPos;
		vec3 face = u_surfaceParams.w > 1.5 ? vec3(v_localNormal.x, v_localNormal.z, -v_localNormal.y) : u_surfaceParams.w > 0.5 ? v_localNormal : v_normal;
		vec3 n = abs(face);
		vec2 across = n.y > max(n.x, n.z) * 1.4 ? spot.xz : (n.x > n.z ? spot.zy : spot.xy);
		float patchy = SurfaceClouds(across * 5.0);
		float wet = smoothstep(patchy * 0.6, patchy * 0.6 + 0.4, soaked);
		albedo *= mix(1.0, mix(0.88, 0.62, roughness), wet);
		roughness = mix(roughness, max(roughness * 0.5, 0.2), wet);
		// Once out of the rain they stand where they are and go one by one
		vec3 water = GlassRain(across * 5.0, soaked, falling ? u_groundParams.y : 0.0, vec2_splat(0.0), vec2_splat(0.0));
		if (water.z > 0.001)
		{
			// The way across and the way up, in the world
			vec3 stepX = dFdx(v_worldPos);
			vec3 stepY = dFdy(v_worldPos);
			vec2 acrossX = dFdx(across);
			vec2 acrossY = dFdy(across);
			vec3 besideY = cross(stepY, N);
			vec3 besideX = cross(N, stepX);
			vec3 T = besideY * acrossX.x + besideX * acrossY.x;
			vec3 B = besideY * acrossX.y + besideX * acrossY.y;
			float longest = max(dot(T, T), dot(B, B));
			N = longest > 1.0e-20 ? normalize(N + (T * water.x + B * water.y) * (0.9 * water.z / sqrt(longest))) : N;
			H = normalize(L + V);
			NoL = max(dot(N, L), 0.0);
			NoV = max(dot(N, V), 1e-4);
			NoH = max(dot(N, H), 0.0);
			VoH = max(dot(V, H), 0.0);
			albedo *= 1.0 - 0.12 * water.z;
			roughness = mix(roughness, 0.07, water.z);
			metallic *= 1.0 - water.z;
		}
	}
	// Glass out in the weather (not the panes indoors): beads and runs of rain on it, frost in the cold
	float paneFrost = 0.0;
	float paneIce = 0.0;
	if (u_materialParams.w < -0.5 && (u_surfaceWeather.x > 0.001 || u_surfaceWeather.y > 0.001))
	{
		float outside = step(0.001, u_baseColor.w);
		vec3 n = abs(normalize(v_normal));
		vec2 across = n.y > 0.7 ? v_worldPos.xz : (n.x > n.z ? v_worldPos.zy : v_worldPos.xy);
		float rain = u_surfaceWeather.x * outside;
		// Laid out across the pane and up it, on the thing itself where it moves
		bool riding = u_surfaceParams.w > 0.5;
		vec3 face = normalize(riding ? v_localNormal : v_normal);
		vec3 spot = riding ? v_localPos : v_worldPos;
		if (riding)
		{
			n = abs(face);
			across = n.y > 0.7 ? spot.xz : (n.x > n.z ? spot.zy : spot.xy);
		}
		if (rain > 0.001)
		{
			vec3 side = abs(face.y) > 0.98 ? vec3(1.0, 0.0, 0.0) : normalize(cross(vec3(0.0, 1.0, 0.0), face));
			vec3 up = cross(face, side);
			// What is on it carried along with the craft's going (Material::slid)
			glassWater = GlassRain(vec2(dot(spot, side), dot(spot, up)), rain, u_groundParams.y, vec2(dot(u_organic.yzw, side), dot(u_organic.yzw, up)),
			                       vec2(dot(u_organicBeat.xyz, side), dot(u_organicBeat.xyz, up)));
			glassWays = vec4(mul(u_view, vec4(riding ? mul(u_model[0], vec4(side, 0.0)).xyz : side, 0.0)).xy,
			                 mul(u_view, vec4(riding ? mul(u_model[0], vec4(up, 0.0)).xyz : up, 0.0)).xy);
			glassAlpha = mix(glassAlpha, 0.97, glassWater.z);
		}
		// Frost, thickest where the pane's patches catch it
		vec2 ice = PaneFrost(across, clamp(u_surfaceWeather.y * u_marks[2].w * outside, 0.0, 1.0));
		float frost = ice.x;
		paneFrost = smoothstep(0.0, 0.3, frost);
		paneIce = paneFrost;
		glassAlpha = mix(glassAlpha, 0.9, frost);
		albedo = mix(albedo, vec3(0.88, 0.92, 0.96) * mix(0.62, 1.05, ice.y), smoothstep(0.0, 0.3, frost));
		roughness = mix(roughness, mix(0.75, 0.35, ice.y), smoothstep(0.0, 0.3, frost));
	}
	// A film of dirt, but a craft's glass is kept clean
	if (pane && u_surfaceParams.w < 0.5)
	{
		vec3 n = abs(v_normal);
		float film = PaneFilm(n.y > max(n.x, n.z) ? v_worldPos.xz : (n.x > n.z ? v_worldPos.zy : v_worldPos.xy)) * (1.0 - paneFrost);
		albedo = mix(albedo, vec3(0.6, 0.6, 0.57), film);
		roughness = mix(roughness, 0.6, film);
		glassAlpha = glassAlpha + (1.0 - glassAlpha) * film * 0.8;
		paneFrost = max(paneFrost, film);
	}
	if (u_organic.x > 0.5)
	{
		albedo = mix(albedo, vec3(0.42, 0.36, 0.33) * (0.35 + 0.65 * dot(albedo, vec3_splat(0.8))), v_organic.y);
		roughness = mix(roughness, 0.9, v_organic.y);
	}
	// Another shade where it is pressed down, and a gloss where that is wet
	albedo *= mix(vec3_splat(1.0), u_marks[1].rgb, printed);
	roughness = mix(roughness, roughness * u_marks[1].w, printed);

	vec3 diffuseColor = albedo * (1.0 - metallic);
	// Clear glass takes no light on itself, so no shadow falls on it: only what it mirrors, and what frost is on it
	diffuseColor *= pane ? max(paneFrost, smoothstep(0.25, 0.6, dot(albedo, vec3(0.2126, 0.7152, 0.0722)))) : 1.0;
	vec3 f0 = mix(vec3_splat(0.04), albedo, metallic);

	// Direct lighting from the sun
	float D = distributionGGX(NoH, roughness);
	float Vis = visibilitySmith(NoV, NoL, roughness);
	vec3 F = fresnelSchlick(f0, VoH);

	vec3 specular = D * Vis * F;
	vec3 diffuse = diffuseColor / PI;
	vec3 radiance = u_lightColor.rgb * u_lightColor.w;
	// Whatever the roof, the wall or the crate in the way is keeping off this surface, by its own face and not the bumps on it
	vec3 faceN = cutout ? N : normalize(v_normal);
	faceN = dot(faceN, N) < 0.0 ? -faceN : faceN;
	float faceNoL = dot(faceN, L);
	float sunReaches = (NoL > 0.0 && u_lightColor.w > 0.0) || u_grade.w > 0.5 ? sunReaching(v_worldPos, faceN, faceNoL) : 0.0;
	// The cloud deck overhead, its shadows going over the land with it
	if (sunReaches > 0.001 && NoL > 0.0)
	{
		sunReaches *= DeckShade(v_worldPos, u_lightDirection.xyz, u_deck, u_deck.w);
	}
	// Under water, the sun dies away with depth, scattered
	if (u_shelter.w > -1.0e8)
	{
		float under = max(u_shelter.w - v_worldPos.y, 0.0);
		float reach = max(u_groundParams.w, 0.5);
		// The water scatters the light on its way down
		float open = smoothstep(0.55, 0.9, skyReaches);
		if (under > 0.5 && open > 0.0)
		{
			vec3 side = normalize(cross(N, abs(N.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
			vec3 other = cross(N, side);
			float radius = min(under * 0.12, 3.0);
			vec3 lifted = v_worldPos + N * min(radius * 0.15, 0.3);
			float spread = sunReaches;
			spread += sunReaching(lifted + side * radius, faceN, faceNoL);
			spread += sunReaching(lifted - side * radius, faceN, faceNoL);
			spread += sunReaching(lifted + other * radius, faceN, faceNoL);
			spread += sunReaching(lifted - other * radius, faceN, faceNoL);
			spread *= 0.2;
			spread = mix(spread, max(spread, 0.65), smoothstep(2.0, 12.0, under));
			sunReaches = mix(sunReaches, spread, open * smoothstep(0.5, 2.0, under));
		}
		sunReaches *= exp(-under / reach);
		// Gathered by the waves overhead into a net of light moving over what lies there (caustics)
		if (under > 0.02)
		{
			float pixel = length(fwidth(v_worldPos.xz));
			float strength = smoothstep(0.02, 0.4, under) * exp(-under / (reach * 1.5)) * smoothstep(0.1, 0.6, N.y) * open;
			// About as much light on the whole as without it
			sunReaches *= 1.0 + strength * (caustics(v_worldPos.xz, u_groundParams.y, pixel) * 1.5 - 0.18);
		}
	}
	sunReaches *= printShade;
	vec3 color = (diffuse + specular) * radiance * (vec3_splat(1.0) - u_secondShare.rgb) * NoL * sunReaches;
	// A second sun close by the first, behind the same things
	if (u_secondSun.w > 0.5)
	{
		vec3 L2 = normalize(u_secondSun.xyz);
		vec3 H2 = normalize(L2 + V);
		float NoL2 = max(dot(N, L2), 0.0);
		vec3 specular2 = distributionGGX(max(dot(N, H2), 0.0), roughness) * visibilitySmith(NoV, NoL2, roughness) * fresnelSchlick(f0, max(dot(V, H2), 0.0));
		color += (diffuse + specular2) * radiance * u_secondShare.rgb * NoL2 * sunReaches;
	}
	// A leaf lit from behind glows with the light through it
	if (u_materialParams.w > 1.5)
	{
		// Most with the sun low behind it
		float through = pow(max(-dot(V, L), 0.0), 3.0);
		color += diffuseColor * vec3(1.15, 1.1, 0.5) * radiance * through * 0.3 * sunReaches;
	}
	else if (cutout && NoL <= 0.0 && u_lightColor.w > 0.0)
	{
		float behind = max(-dot(N, L), 0.0);
		color += diffuseColor * vec3(1.15, 1.1, 0.6) * radiance * behind * 0.5 * sunReaching(v_worldPos, -N, behind);
	}

	// The lights that have a place
	if (u_clusterParams.w > 0.5)
	{
		color += shadeLight(u_lights[0], u_lights[1], u_lights[2], u_lights[3], u_lights[4], u_lights[5], true,
		                    v_worldPos, N, V, NoV, roughness, f0, diffuse, diffuseColor) * waterPath(u_lights[0].xyz, v_worldPos);
		color += clusteredLights(v_worldPos, N, V, NoV, roughness, f0, diffuse, diffuseColor);
	}
	else
	{
		for (int i = 0; i < MAX_LIGHTS; ++i)
		{
			color += shadeLight(u_lights[i * 6 + 0], u_lights[i * 6 + 1], u_lights[i * 6 + 2], u_lights[i * 6 + 3],
			                    u_lights[i * 6 + 4], u_lights[i * 6 + 5], i == 0,
			                    v_worldPos, N, V, NoV, roughness, f0, diffuse, diffuseColor);
		}
	}

	// Hemispheric ambient stands in for indirect light until there is a real probe system
	float hemisphere = N.y * 0.5 + 0.5;
	vec3 ambient = mix(u_ambientGround.rgb, u_ambientSky.rgb, hemisphere);
	// The sky is blocked by the same geometry that blocks the sun
	ambient *= mix(u_grade.z, 1.0, cutout ? 0.35 + 0.65 * skyReaches : skyReaches);

	color += diffuseColor * ambient;
	// The daylight outside coming through it, whichever side it is looked at from
	color += diffuseColor * u_ambientSky.rgb * (paneIce * (1.0 - skyReaches) * 0.7);
	// The underside of something large, lit off the open ground round it
	BRANCH if (u_steepParams.w < -0.5 && N.y < 0.3)
	{
		vec3 up = vec3(0.0, 1.0, 0.0);
		float open = 0.0;
		open += skyReaching(v_worldPos + vec3(4.0, 0.0, 0.0), up, skySlack) + skyReaching(v_worldPos - vec3(4.0, 0.0, 0.0), up, skySlack);
		open += skyReaching(v_worldPos + vec3(0.0, 0.0, 4.0), up, skySlack) + skyReaching(v_worldPos - vec3(0.0, 0.0, 4.0), up, skySlack);
		open += skyReaching(v_worldPos + vec3(7.0, 0.0, 7.0), up, skySlack) + skyReaching(v_worldPos - vec3(7.0, 0.0, 7.0), up, skySlack);
		open += skyReaching(v_worldPos + vec3(7.0, 0.0, -7.0), up, skySlack) + skyReaching(v_worldPos - vec3(7.0, 0.0, -7.0), up, skySlack);
		color += diffuseColor * u_ambientGround.rgb * (open * 0.125 * 1.6 * (1.0 - skyReaches) * smoothstep(0.3, -0.5, N.y));
	}
	// Lightning: the sky lit up for a moment, cold and white, from above and a little back off the ground
	float flashReaches = u_shelter.w > -1.0e8 ? exp(-max(u_shelter.w - v_worldPos.y, 0.0) / max(u_groundParams.w, 0.5)) : 1.0;
	color += diffuseColor * vec3(0.75, 0.8, 1.0) * u_ambientSky.w * mix(0.8, 2.4, hemisphere) * skyReaches * flashReaches;

	// What the surface reflects of its surroundings
	vec3 reflected = reflect(-V, N);
	reflected = normalize(mix(reflected, N, roughness * roughness));
	// With a horizon in it
	float horizonWidth = 0.04 + roughness * 1.1;
	float reflectedHemisphere = smoothstep(-horizonWidth, horizonWidth, reflected.y);
	vec3 environmentColor = mix(u_ambientGround.rgb, u_ambientSky.rgb, reflectedHemisphere);
	environmentColor += u_fogColor.rgb * (0.35 * exp(-abs(reflected.y) / (0.05 + roughness * 0.6))) * (1.0 - roughness);
	// Occluded like the rest of the ambient
	environmentColor *= mix(u_grade.z, 1.0, skyReaches) * printOpen;
	// Not in the glass, which looks out
	environmentColor += vec3(1.0, 0.96, 0.88) * (pane ? 0.0 : inRoom * u_shutRoom[1].w);
	// Standing water shows the sky brighter than the hemisphere's average
	environmentColor *= 1.0 + 0.25 * puddle;

	// Bare metal has the colours of the place in it
	BRANCH if (u_reflectParams.y > 0.5 && u_materialParams.x > 0.3 && u_materialParams.w > -0.5)
	{
		environmentColor = mix(environmentColor, LastRound(reflected, roughness, gl_FragCoord.xy), 0.65 * smoothstep(0.3, 0.7, u_materialParams.x));
	}

	// What of its surroundings was in the last picture
	BRANCH if (u_reflectParams.y > 0.5 && roughness < 0.32 && u_materialParams.w > -0.5)
	{
		vec3 way = reflect(-V, N);
		way = normalize(way + (vec3(PlainHash(gl_FragCoord.xy + u_wasDepth.w * 71.0), PlainHash(gl_FragCoord.yx + u_wasDepth.w * 37.0 + 11.0), PlainHash(gl_FragCoord.xy + u_wasDepth.w * 53.0 + 29.0)) - vec3_splat(0.5)) * roughness * roughness * 0.9);
		vec4 mirrored = dot(way, N) > 0.0 ? LastMirror(v_worldPos + N * 0.02, way, 16.0, 0.35, gl_FragCoord.xy) : vec4_splat(0.0);
		// A lamp in it no brighter than a surface so rough would spread it
		mirrored.rgb = min(mirrored.rgb, vec3_splat(mix(12.0, 0.9, smoothstep(0.04, 0.26, roughness))));
		// Never darker than the shut room it is in
		mirrored.rgb = mix(mirrored.rgb, max(mirrored.rgb, environmentColor), inRoom);
		environmentColor = mix(environmentColor, mirrored.rgb, mirrored.a * (1.0 - smoothstep(0.14, 0.32, roughness)));
	}

	// How much of that reflection actually leaves the surface
	vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
	vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
	vec4 envFit = roughness * c0 + c1;
	float a004 = min(envFit.x * envFit.x, exp2(-9.28 * NoV)) * envFit.x + envFit.y;
	vec2 envTerm = vec2(-1.04, 1.04) * a004 + envFit.zw;
	color += environmentColor * (f0 * envTerm.x + vec3_splat(envTerm.y));

	// How much of the mirror this surface shows, worked out here and used right at the end
	float mirrorAmount =
		clamp(u_materialParams.z * u_reflectParams.x * (0.82 + 0.18 * pow(1.0 - NoV, 5.0)), 0.0, 1.0) *
		// Only on the plane it was drawn across
		(1.0 - smoothstep(0.02, 0.06, abs(dot(v_worldPos, u_mirrorPlane.xyz) + u_mirrorPlane.w)));

	// A screen glows by its picture, where its alpha says it is a screen
	color += u_emissive.w > 1.5 ? u_emissive.rgb * v_color0.rgb : u_emissive.w > 0.5 ? u_emissive.rgb * textured * sampled.a : u_emissive.rgb;

	// Linear distance fog
	float distanceToCamera = length(u_cameraPosition.xyz - v_worldPos);
	// How much ground a pixel covers, for the far land's pattern
	vec2 farSpan = fwidth(v_worldPos.xz);
	float farFoot = max(farSpan.x, farSpan.y);
	// The haze thinning with height
	float fogDistance = distanceToCamera;
	if (u_fogColor.w > 0.0)
	{
		float k = u_fogColor.w;
		float eyeHigh = max(u_cameraPosition.y, 0.0);
		float pointHigh = max(v_worldPos.y, 0.0);
		float rise = (eyeHigh - pointHigh) * k;
		float thick = abs(rise) > 1.0e-3 ? (exp(-pointHigh * k) - exp(-eyeHigh * k)) / rise : exp(-pointHigh * k);
		fogDistance *= clamp(thick, 0.0, 1.0);
	}
	float fogAmount = clamp((fogDistance - u_fogParams.x) / max(u_fogParams.y - u_fogParams.x, 1e-4), 0.0, 1.0);
	// High ground far off stands clear of the haze lying over the low, on a clear day
	fogAmount = min(fogAmount, 1.0 - 0.5 * smoothstep(20.0, 650.0, v_worldPos.y - u_cameraPosition.y) * smoothstep(600.0, 1800.0, u_fogParams.y) * smoothstep(1500.0, 3500.0, distanceToCamera));
	float fogIndoors = max(mix(0.05, 1.0, smoothstep(0.0, 0.35, skyReaches)), smoothstep(15.0, 40.0, distanceToCamera));
	float fogOutdoors = max(mix(0.35, 1.0, smoothstep(0.0, 0.35, skyReaches)), smoothstep(8.0, 30.0, distanceToCamera));
	float fogWhere = mix(mix(fogIndoors, fogOutdoors, u_fogParams.z), 1.0, u_mist.z);
	// Under water, what is further off loses its red first, then its green, before the murk takes it
	if (u_mist.z > 0.0)
	{
		float soak = max(u_groundParams.w, 1.0);
		color *= mix(vec3_splat(1.0), exp(-distanceToCamera / soak * vec3(0.9, 0.35, 0.2)), u_mist.z);
	}
	// The air it is seen through, indoors, the eye in a building and the thing under its roof
	float indoorAir = (1.0 - u_fogParams.z) * (1.0 - smoothstep(0.0, 0.35, skyReaches)) * (1.0 - u_mist.z);
	vec3 fogTint = mix(u_fogColor.rgb, u_fogColor.rgb * 0.06, indoorAir);
	color = mix(color, fogTint, fogAmount * fogWhere);
	// A bead shows what is past it upside down: the sky at its foot, the land at its top, dark round its rim
	if (glassWater.z > 0.0)
	{
		vec2 in_ = glassWater.xy;
		vec3 sky = u_fogColor.rgb * 1.1 + u_ambientSky.rgb * 0.12;
		vec3 past = mix(sky, u_fogColor.rgb * 0.3, smoothstep(-0.45, 0.6, in_.y));
		if (u_output.y > 0.5)
		{
			// The picture behind the glass, bent
			vec2 bend = DropBend(in_) * 0.16;
			vec2 onScreen = glassWays.xy * bend.x + glassWays.zw * bend.y;
			vec2 at = gl_FragCoord.xy * u_output.zw + vec2(onScreen.x * u_output.z / u_output.w, -onScreen.y);
			at = clamp(vec2_splat(1.0) - abs(vec2_splat(1.0) - abs(at)), vec2_splat(0.002), vec2_splat(0.998));
			vec2 apart = u_output.zw * 1.5;
			past = 0.25 * (texture2DLod(s_blendColor, at + apart * vec2(0.4, 1.0), 0.0).rgb + texture2DLod(s_blendColor, at + apart * vec2(-1.0, 0.4), 0.0).rgb +
			               texture2DLod(s_blendColor, at + apart * vec2(-0.4, -1.0), 0.0).rgb + texture2DLod(s_blendColor, at + apart * vec2(1.0, -0.4), 0.0).rgb);
		}
		color = mix(color, DropLook(past, sky, in_), glassWater.z);
	}
	// Glass gone into the haze shows only the haze already behind it
	glassAlpha *= u_materialParams.w < -0.5 ? 1.0 - fogAmount * fogWhere : 1.0;
	// Seen from a dry room on the sea's floor
	float seaBeyond = 0.0;
	if (u_groundParams.z > 2.5 && u_shelter.w > -1.0e8 && u_cameraPosition.y < u_shelter.w && u_mist.z < 0.5 && skyReaches > 0.25)
	{
		float soak = max(u_groundParams.w * 0.3, 1.5);
		float murk = 1.0 - exp(-max(distanceToCamera - 0.8, 0.0) / soak);
		color = mix(color, u_fogColor.rgb, murk);
		glassAlpha *= u_materialParams.w < -0.5 ? 1.0 - murk : 1.0;
		seaBeyond = 1.0;
	}
	// High over a site, its land coming round to the colour of the world past it on its way out to its rim
	if (u_fogFrom.z > 0.0)
	{
		float outward = smoothstep(u_fogFrom.w * 0.25, u_fogFrom.w * 0.95, length(v_worldPos.xz - u_fogFrom.xy));
		float rimAmount = outward * u_fogFrom.z * smoothstep(300.0, 3000.0, distanceToCamera);
		vec3 rimColour = u_farColor.rgb;
		if (rimAmount > 0.001 && u_farLand.x > 0.0)
		{
			rimColour = FarLand(v_worldPos.xz + u_farLand.yz, u_farColor.rgb, farFoot, u_lightDirection.xyz, u_farLand.x);
		}
		rimColour = mix(rimColour, fogTint, fogAmount * fogWhere);
		color = mix(color, rimColour, rimAmount);
		// All of it through the air between, as the world past it is (fs_planet_behind)
		color = mix(color, u_farHaze.rgb, FarHaze(distanceToCamera, u_cameraPosition.y - u_farLand.w, v_worldPos.y - u_farLand.w) * u_farHaze.w * u_fogFrom.z);
	}
	// Mist lying in the low ground (u_mist)
	if (u_mist.y > 0.001)
	{
		float under = clamp((u_mist.x - v_worldPos.y) / 3.0, 0.0, 1.0);
		float eyeIn = clamp((u_mist.x - u_cameraPosition.y) / 3.0, 0.0, 1.0);
		// How much of the way to it runs through the mist
		float fall = max(abs(v_worldPos.y - u_cameraPosition.y) / max(distanceToCamera, 1e-3), 0.03);
		float path = mix(min(max(u_mist.x - v_worldPos.y, 0.0) / fall, distanceToCamera), distanceToCamera, eyeIn);
		float through = smoothstep(3.0, 8.0, distanceToCamera) * (1.0 - exp(-path / mix(28.0, 14.0, eyeIn)));
		float mist = u_mist.y * through * max(under, eyeIn * smoothstep(0.0, 1.0, under + 0.5)) * fogWhere * (1.0 - u_mist.z);
		color = mix(color, min(u_fogColor.rgb * 1.25 + vec3_splat(0.02), vec3_splat(1.0)), mist * 0.85);
	}
	// The torch's beam, seen in the air it shines through: one carried by the eye, not a lamp far off
	if (u_clusterParams.w > 0.5 && u_lights[3].y > 0.5 && u_fogParams.w > 0.001 && distance(u_lights[0].xyz, u_cameraPosition.xyz) < 8.0)
	{
		vec3 ray = v_worldPos - u_cameraPosition.xyz;
		float medium = max(u_mist.z, seaBeyond);
		float reach = min(length(ray), min(u_lights[0].w, mix(30.0, 7.0, medium)));
		vec3 way = ray / max(length(ray), 1e-4);
		vec3 aim = normalize(u_lights[2].xyz);
		float lit = 0.0;
		// In water the beam is soaked up as it goes, out and back
		float soak = max(u_groundParams.w * 0.5, 0.8);
		for (int i = 0; i < 16; ++i)
		{
			float u = (float(i) + 0.5) / 16.0;
			float t = 0.5 + u * u * max(reach - 0.5, 0.0);
			vec3 fromLight = u_cameraPosition.xyz + way * t - u_lights[0].xyz;
			float d = length(fromLight);
			float cone = clamp((dot(fromLight / max(d, 1e-3), aim) - u_lights[3].x) / max(u_lights[2].w - u_lights[3].x, 1e-4), 0.0, 1.0);
			float window = clamp(1.0 - pow(d / max(u_lights[0].w, 1e-3), 4.0), 0.0, 1.0);
			float absorbed = mix(1.0, exp(-2.0 * t / soak), medium);
			lit += cone * cone * window * absorbed * 2.0 * u / max(d * d, 9.0);
		}
		vec3 tint = mix(vec3_splat(1.0), vec3(0.55, 0.85, 1.0), medium);
		color += u_lights[1].rgb * tint * u_lights[1].w * lit * (max(reach - 0.5, 0.0) / 16.0) * u_fogParams.w * 0.0035 * (1.0 + 1.2 * u_mist.z) *
		         (1.0 - max(fogAmount, medium) * 0.5) * (1.0 - 0.75 * seaBeyond);
	}
	// Fullbright
	if (u_fullbright.x > 0.5)
	{
		color = albedo * (0.55 + 0.45 * abs(dot(N, normalize(vec3(0.3, 0.8, 0.5))))) + u_emissive.rgb;
	}

	// Drawn for post-processing
	if (u_output.x > 0.5 && u_grade.w < 0.5)
	{
		if (mirrorAmount > 0.001)
		{
			vec2 screenAt = gl_FragCoord.xy * u_output.zw;
			color = mix(color, texture2DLod(s_reflection, screenAt, 0.0).rgb, mirrorAmount);
		}
		gl_FragColor = vec4(color, glassAlpha);
		return;
	}

	// Exposure, then a filmic curve, then contrast, then gamma
	color *= max(u_grade.x, 0.0);
	color = clamp((color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14), 0.0, 1.0);

	// Contrast about the middle grey of the encoded range
	color = pow(color, vec3_splat(1.0 / 2.2));
	color = clamp((color - vec3_splat(0.5)) * max(u_grade.y, 0.0) + vec3_splat(0.5), 0.0, 1.0);

	// The mirror, here at the very end
	if (mirrorAmount > 0.001)
	{
		vec2 screen = gl_FragCoord.xy * u_output.zw;
		vec3 mirrored = texture2DLod(s_reflection, screen, 0.0).rgb;
		color = mix(color, mirrored, mirrorAmount);
	}

	if (u_grade.w > 0.5)
	{
		if (u_grade.w > 2.5)
		{
			vec4 tc = mul(u_skyShadowMtx, vec4(v_worldPos + N * u_skyShadowParams.w, 1.0));
			float nearest = texture2DLod(s_skyShadow, tc.xy / tc.w, 0.0).x;
			float here = dot(v_worldPos + N * u_skyShadowParams.w, u_skyShadowAxis.xyz) +
			             u_skyShadowAxis.w;
			// Raw, over the map
			float shown = u_grade.w < 3.5 ? clamp(nearest / 220.0, 0.0, 1.0)
			                              : clamp(v_worldPos.y * 0.2, 0.0, 1.0);
			gl_FragColor = vec4(vec3_splat(shown), 1.0);
			return;
		}
		float shown = u_grade.w < 1.5 ? sunReaches : skyReaches;
		gl_FragColor = vec4(vec3_splat(shown), 1.0);
		return;
	}
	// A little noise, smaller than one step of the output, before it is written
	float dither = fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
	color += vec3_splat((dither - 0.5) / 255.0);

	gl_FragColor = vec4(color, glassAlpha);
}
