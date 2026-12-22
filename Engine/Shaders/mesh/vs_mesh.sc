$input a_position, a_normal, a_texcoord0, a_color0, a_texcoord1, a_texcoord2
$output v_worldPos, v_normal, v_texcoord0, v_color0, v_organic, v_localPos, v_localNormal

#include <bgfx_shader.sh>

uniform vec4 u_organic;     // see Material::organic
uniform vec4 u_organicBeat; // see Material::organicBeat
uniform vec4 u_materialParams; // w = 1 cut out (Material::cutout)
uniform vec4 u_wind;           // xy = the wind, metres a second along x and z
uniform vec4 u_surfaceWeather;
uniform vec4 u_surfaceParams;  // w = 2 laid on a body as it is at rest (Material::surfaceOnRest)

// A swell with no edge to it
float organicBump(float t, float at, float width)
{
	float x = (t - at) / width;
	float s = sin(clamp(x, 0.0, 1.0) * 3.14159265);
	return s * s;
}

void main()
{
	vec3 position = a_position;
	v_organic = vec2(1.0, 0.0);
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
		float beat = fract(u_organicBeat.x - along * u_organicBeat.z);
		float swell = (organicBump(beat, 0.0, 0.3) + 0.5 * organicBump(beat, 0.22, 0.3)) * u_organicBeat.y * (1.0 - dead);
		// What hangs from it
		float hanging = 1.0 - step(0.0, height);
		swell *= 1.0 - hanging;
		height = abs(height);
		float thickness = grown * (1.0 + 0.4 * swell) * (1.0 - rotted);
		position -= a_normal * height * (1.0 - thickness) * (1.0 - hanging);
		position.y += height * (1.0 - grown * (1.0 - rotted)) * hanging;
		v_organic = vec2(grown * (1.0 - rotted), dead);
	}
	vec4 worldPosition = mul(u_model[0], vec4(position, 1.0));
	vec4 colour = a_color0;
	// Ground cover (Material::cover, materialParams.w 2)
	if (u_materialParams.w > 1.5)
	{
		vec3 eye = mul(u_invView, vec4(0.0, 0.0, 0.0, 1.0)).xyz;
		float far = length(worldPosition.xz - eye.xz);
		// Each tuft comes in over a short way as the eye nears where its share is reached
		float comesIn = 30.0 / sqrt(max(a_color0.r, 1.0e-4));
		float grown = clamp((comesIn - far) / (0.06 * comesIn), 0.0, 1.0) * (1.0 - smoothstep(105.0, 120.0, far));
		// A little sunk where snow lies, the snow round its foot
		worldPosition.y -= u_surfaceWeather.y * 0.1;
		float up = 1.0 - fract(a_texcoord0.y * 2.0);
		// Further off, all of a shade
		float shade = mix(mix(0.5, 1.0, smoothstep(0.0, 0.7, up)) * (0.6 + 0.8 * a_color0.b), 0.82, smoothstep(25.0, 70.0, far));
		colour = vec4(vec3_splat(shade), grown);
	}
	// A plant's card
	if (u_materialParams.w > 0.5 && abs(u_materialParams.w - 1.25) > 0.1)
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

	vec3 toEye = mul(u_invView, vec4(0.0, 0.0, 0.0, 1.0)).xyz - worldPosition.xyz;
	vec3 drawnAt = worldPosition.xyz + toEye * (u_organicBeat.w / max(length(toEye), 1.0e-3));
	gl_Position = mul(u_viewProj, vec4(drawnAt, 1.0));
}
