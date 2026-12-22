$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

float hash(vec2 p)
{
	vec3 q = fract(vec3(p.xyx) * 0.1031);
	q += dot(q, q.yzx + 33.33);
	return fract((q.x + q.y) * q.z);
}

float noise(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

// A soft round blot of colour, fading out to nothing at its edge, or torn at it into tongues
void main()
{
	float r = length(v_texcoord0.xy * 2.0 - 1.0);
	float alpha = v_color0.a * (1.0 - smoothstep(0.25, 1.0, r));
	if (v_texcoord0.z > 0.0)
	{
		vec2 p = v_texcoord0.xy * vec2(3.2, 2.2) + vec2(v_texcoord0.w * 17.3, v_texcoord0.w * 5.1);
		float n = noise(p) * 0.6 + noise(p * 2.3 + 7.1) * 0.28 + noise(p * 4.9 + 3.7) * 0.12;
		float body = (1.0 - r) * 1.25 + (n - 0.62) * 1.5;
		alpha = mix(alpha, v_color0.a * smoothstep(0.0, 0.32, body) * (1.0 - smoothstep(0.8, 1.0, r)), v_texcoord0.z);
	}
	if (alpha < 0.002)
	{
		discard;
	}
	gl_FragColor = vec4(v_color0.rgb, alpha);
}
