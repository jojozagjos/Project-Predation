#ifndef STORM_SH
#define STORM_SH

// The weather crossing the land (PostProcess::Storm)

#define AIR_NOISE_TEXTURE 5
#include "cloud_deck.sh"

SAMPLER2D(s_depth, 4);    // the scene's
uniform vec4 u_postTexel; // xy = one pixel, zw = the picture in pixels
uniform vec4 u_postFlip;
uniform mat4 u_aoInvProj;
uniform mat4 u_airView;
uniform vec4 u_aoParams;

// How far off what is drawn at `uv` is, and which way it lies
vec4 StormSeen(vec2 uv)
{
	float depth = texture2DLod(s_depth, uv, 0.0).r;
	vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
	vec4 middle = mul(u_aoInvProj, vec4(ndc, 0.5, 1.0));
	vec4 there = mul(u_aoInvProj, vec4(ndc, u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0));
	float far = abs(depth - u_aoParams.z) < 1.0e-7 ? 1.0e6 : length(there.xyz / there.w);
	return vec4(normalize(mul(u_airView, vec4(normalize(middle.xyz / middle.w), 0.0)).xyz), far);
}

#endif
