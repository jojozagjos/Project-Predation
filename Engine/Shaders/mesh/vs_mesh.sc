$input a_position, a_normal, a_texcoord0, a_color0, a_texcoord1, a_texcoord2
$output v_worldPos, v_normal, v_texcoord0, v_color0, v_organic, v_localPos, v_localNormal, v_fromEye

#include <bgfx_shader.sh>

uniform vec4 u_organic;     // see Material::organic
uniform vec4 u_organicBeat; // see Material::organicBeat
uniform vec4 u_materialParams; // w = 1 cut out (Material::cutout)
uniform vec4 u_wind;           // xy = the wind, metres a second along x and z
uniform vec4 u_viewOrigin;     // where the view is drawn from; u_model is from there
uniform vec4 u_surfaceWeather;
uniform vec4 u_groundParams;   // x = 1 with anything pressed into the ground
uniform vec4 u_marks[3];
uniform vec4 u_walkers[13];    // [0] x = how many, y = 1 with shapes close by; then each one's place, w = how far about it things are pushed
SAMPLER2D(s_reflection, 4);    // on soft ground, what is pressed into it
uniform vec4 u_surfaceParams;  // w = 2 laid on a body as it is at rest (Material::surfaceOnRest)

// A squeeze going by: quick to fill, slow to ease
float organicBump(float t, float at, float width)
{
	float x = clamp((t - at) / width, 0.0, 1.0);
	return smoothstep(0.0, 0.22, x) * pow(1.0 - x, 1.7) * 1.55;
}

void main()
{
	vec3 position = a_position;
	v_organic = vec2(1.0, 0.0);
	float flushed = 0.0;
	if (u_organic.x > 0.5)
	{
		// Grown: a front creeping out from the source, a metre and a bit wide
		float along = a_texcoord0.x;
		float height = a_texcoord0.y;
		float grown = clamp((u_organic.y - along) / 1.2, 0.0, 1.0);
		// Dead from the source outwards, and then rotted away into the surface to nothing
		float dead = clamp((u_organic.z - along) / 1.5, 0.0, 1.0);
		float rotted = u_organic.w > 0.0 ? clamp((u_organic.z - along - 3.0) / u_organic.w, 0.0, 1.0) : 0.0;
		// Each beat, going out across it as a swell
		// No two lengths of it quite together, nor as strong
		float apart = sin(along * 1.9) * 0.6 + sin(along * 0.73 + a_position.x * 0.6) * 0.4;
		float beat = fract(u_organicBeat.x - along * u_organicBeat.z + 0.045 * apart);
		float swell = (organicBump(beat, 0.0, 0.46) + 0.35 * organicBump(beat, 0.5, 0.42)) * u_organicBeat.y * (0.8 + 0.35 * apart) * (1.0 - dead);
		// Breathing, under it all
		swell += 0.09 * sin(u_organicBeat.x * 6.2831853 * 2.0 + a_position.x * 0.5 + a_position.z * 0.37) * step(0.0001, u_organicBeat.y) * (1.0 - dead);
		// What hangs from it
		float hanging = 1.0 - step(0.0, height);
		swell *= 1.0 - hanging;
		flushed = swell;
		height = abs(height);
		float thickness = grown * (1.0 + 0.4 * swell) * (1.0 - rotted);
		position -= a_normal * height * (1.0 - thickness) * (1.0 - hanging);
		position.y += height * (1.0 - grown * (1.0 - rotted)) * hanging;
		v_organic = vec2(grown * (1.0 - rotted), dead);
	}
	vec4 from = mul(u_model[0], vec4(position, 1.0));
	vec4 worldPosition = vec4(from.xyz + u_viewOrigin.xyz, 1.0);
	vec3 still = worldPosition.xyz;
	vec3 eyeFrom = mul(u_invView, vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	vec4 colour = a_color0;
	if (u_organic.x > 0.5)
	{
		// Flushed where it is full
		colour.rgb *= mix(vec3_splat(1.0), vec3(1.22, 0.86, 0.84), clamp(flushed * 1.4, 0.0, 1.0));
	}
	// Ground cover (Material::cover): 2 grass on cards, 3 as blades, 4 flowers on cards, 5 as shapes
	if (u_materialParams.w > 1.5)
	{
		float far = length(from.xz - eyeFrom.xz);
		// Each tuft comes in over a short way as the eye nears where its share is reached
		bool bloom = u_materialParams.w > 3.5;
		bool shaped = abs(u_materialParams.w - 3.0) < 0.1 || u_materialParams.w > 4.5;
		float comesIn = 30.0 / sqrt(max(a_color0.r, 1.0e-4));
		float grown = clamp((comesIn - far) / (0.06 * comesIn), 0.0, 1.0) * (1.0 - smoothstep(105.0, 120.0, far));
		if (bloom)
		{
			grown = 1.0 - smoothstep(38.0, 46.0, far);
		}
		// The shapes close by going over to the cards further off
		float close = 1.0 - smoothstep(10.0, 14.5, far);
		grown = shaped ? close : grown * (1.0 - close * u_walkers[0].y);
		// A little sunk where snow lies, the snow round its foot
		worldPosition.y -= u_surfaceWeather.y * 0.1;
		float up = 1.0 - fract(a_texcoord0.y * 2.0);
		// Trodden flat
		if (u_groundParams.x > 0.5 && u_materialParams.z < -0.5 && far < 47.0)
		{
			vec2 trodden = texture2DLod(s_reflection, worldPosition.xz * u_marks[0].y, 0.0).zw;
			float flat_ = clamp(trodden.y * 1.6, 0.0, 1.0) * (1.0 - smoothstep(38.0, 47.0, far));
			worldPosition.y -= flat_ * (0.03 + 0.16 * up);
			worldPosition.xz += vec2(a_color0.b - 0.5, a_color0.r * 0.3 - 0.1) * flat_ * up * 0.35;
		}
		// Further off, all of a shade
		float shade = mix(mix(0.7, 1.5, up) * (0.65 + 0.7 * a_color0.b), 1.15, smoothstep(25.0, 70.0, far));
		colour = vec4(bloom ? a_color0.rgb : vec3_splat(shade), grown);
		// Out of the way of whoever goes through it
		for (int i = 1; i <= int(u_walkers[0].x + 0.5); i++)
		{
			vec4 walker = u_walkers[i];
			vec2 off = worldPosition.xz - walker.xz;
			float away = length(off);
			float push = (1.0 - smoothstep(walker.w * 0.3, walker.w, away)) * up * (1.0 - smoothstep(0.8, 1.6, abs(worldPosition.y - walker.y)));
			worldPosition.xz += off / max(away, 0.05) * push * walker.w * 0.5;
			worldPosition.y -= push * walker.w * 0.32;
		}
	}
	// A plant's card
	if (abs(u_materialParams.w - 1.4) < 0.05)
	{
		// Under the sea (Material::undersea): slow, back and forth with the swell
		float loose = 1.0 - a_texcoord0.y;
		vec2 along = worldPosition.xz;
		float swell = sin(u_wind.z * 0.6 - dot(along, vec2(0.21, 0.16)));
		float eddy = sin(u_wind.z * 1.5 + dot(along, vec2(1.7, 1.3)) + worldPosition.y * 0.9);
		worldPosition.xz += (vec2(0.8, 0.6) * (swell * 0.15 + 0.05) + vec2(-0.6, 0.8) * eddy * 0.05) * loose * loose;
		worldPosition.y -= 0.04 * swell * swell * loose;
	}
	else if (u_materialParams.w > 0.5 && abs(u_materialParams.w - 1.25) > 0.1)
	{
		float up = 1.0 - fract(a_texcoord0.y * 2.0);
		float strength = max(length(u_wind.xy), 1.5);
		vec2 way = length(u_wind.xy) > 0.01 ? u_wind.xy / length(u_wind.xy) : vec2(0.8, 0.6);
		float t = u_wind.z;
		float wave = 0.6 + 0.4 * sin(t * 1.3 - dot(worldPosition.xz, way) * 0.35);
		float flutter = sin(t * 7.0 + dot(worldPosition.xz, vec2(2.9, 2.3))) * 0.3;
		float bend = min(strength, 18.0) * 0.012 * up * up;
		worldPosition.xz += way * bend * (wave + flutter) + vec2(-way.y, way.x) * bend * flutter * 0.5;
		worldPosition.y -= bend * 0.25 * up;
	}

	v_worldPos = worldPosition.xyz;
	v_localPos = position;
	v_localNormal = a_normal;
	if (u_surfaceParams.w > 1.5)
	{
		// Turned so that what points down in the picture points to its tail
		v_localPos = vec3(a_texcoord1.x, -a_texcoord1.z, a_texcoord1.y);
		v_localNormal = vec3(a_texcoord2.x, -a_texcoord2.z, a_texcoord2.y);
		v_organic = vec2(1.0, a_texcoord0.x);
	}
	v_normal = mul(u_model[0], vec4(a_normal, 0.0)).xyz;
	v_texcoord0 = a_texcoord0;
	v_color0 = colour;

	vec3 at = from.xyz + (worldPosition.xyz - still);
	vec3 toEye = eyeFrom - at;
	v_fromEye = at;
	vec3 drawnAt = at + toEye * (u_organicBeat.w / max(length(toEye), 1.0e-3));
	gl_Position = mul(u_viewProj, vec4(drawnAt, 1.0));
}
