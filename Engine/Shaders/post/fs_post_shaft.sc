$input v_texcoord0

#include <bgfx_shader.sh>
#include "storm.sh"
#include "beams.sh"

// The day coming down a hole into a cave, lit up in the air: rgb = its light, a = how much of what is behind comes through

uniform vec4 u_stormMiddle; // xyz = the hole's middle, at its lower edge, w = how wide it is from there
uniform vec4 u_stormAt;     // xyz = the eye
uniform vec4 u_stormBody;   // x = the floor's height, y = the top of the hole's, z = the sun's share of it, w = how thick it is with the sky's
uniform vec4 u_stormLight;  // rgb = the sun's
uniform vec4 u_stormSun;    // xyz = toward it
uniform vec4 u_stormHaze;   // rgb = the sky's, w = how far it is day

// How much of a beam `radius` wide along `axis` from the hole lies along the way seen, dust drifting in it
float Beam(vec3 eye, vec3 way, float end, vec3 axis, float radius, float soft, float jitter)
{
	vec3 from = eye - u_stormMiddle.xyz;
	vec3 d = way - axis * dot(way, axis);
	vec3 o = from - axis * dot(from, axis);
	float a = dot(d, d);
	float b = dot(o, d);
	float c = dot(o, o) - radius * radius;
	float inside = b * b - a * c;
	if (a < 1.0e-6 || inside <= 0.0)
	{
		return 0.0;
	}
	float root = sqrt(inside);
	float t0 = max((-b - root) / a, 0.0);
	float t1 = min((-b + root) / a, end);
	// Between the floor and the top of the hole
	float up = abs(way.y) < 1.0e-4 ? 1.0e-4 : way.y;
	float low = (u_stormBody.x - eye.y) / up;
	float high = (u_stormBody.y - eye.y) / up;
	t0 = max(t0, min(low, high));
	t1 = min(t1, max(low, high));
	if (t1 <= t0)
	{
		return 0.0;
	}
	float step = (t1 - t0) / 14.0;
	float sum = 0.0;
	for (int i = 0; i < 14; ++i)
	{
		vec3 p = eye + way * (t0 + (float(i) + jitter) * step);
		vec3 at = p - u_stormMiddle.xyz;
		vec3 off = at - axis * dot(at, axis);
		float edge = 1.0 - smoothstep(radius * soft, radius, length(off));
		vec3 q = vec3(p.x, p.y - u_postFlip.w * 0.25, p.z);
		float dust = 0.35 + 1.5 * smoothstep(0.3, 0.75, AirNoise(q / 300.0) * 0.6 + AirNoise(q / 90.0 + vec3(3.0, 1.0, 7.0)) * 0.4);
		// Thinner the further from the hole it has come
		float fall = exp(-max(u_stormMiddle.y - p.y, 0.0) / 46.0);
		sum += edge * dust * fall;
	}
	return sum * step;
}

void main()
{
	vec4 seen = StormSmall(floor(v_texcoord0 * max(floor((u_postTexel.zw + vec2_splat(1.0)) * 0.5), vec2_splat(1.0))));
	vec3 eye = u_stormAt.xyz;
	float jitter = fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
	float end = min(seen.w, 600.0);
	vec3 light = vec3_splat(0.0);
	float lost = 0.0;
	if (u_stormBody.z > 0.001)
	{
		float sun = Beam(eye, seen.xyz, end, u_stormSun.xyz, u_stormMiddle.w, 0.8, jitter);
		// Brightest looking toward it
		float toward = max(dot(seen.xyz, u_stormSun.xyz), 0.0);
		light += u_stormLight.rgb * (u_stormBody.z * (1.0 - exp(-sun * 0.0055)) * (0.45 + 1.1 * toward * toward * toward));
		lost += sun * 0.0012;
	}
	float sky = Beam(eye, seen.xyz, end, vec3(0.0, 1.0, 0.0), u_stormMiddle.w * 1.25, 0.25, jitter);
	light += u_stormHaze.rgb * (u_stormBody.w * (1.0 - exp(-sky * 0.0035)));
	// The sky itself, to eyes used to the dark
	light += u_stormHaze.rgb * (0.9 * u_stormHaze.w * step(1.0e5, seen.w));
	light += BeamsAlong(seen.xyz, end, jitter);
	gl_FragColor = vec4(light, exp(-lost - sky * 0.0012));
}
