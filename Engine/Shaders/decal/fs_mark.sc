$input v_color0, v_worldPos

// Blood on whatever is drawn there: multiplied into the lit picture, bright where it shines while it is wet

#include <bgfx_shader.sh>

SAMPLER2D(s_markDepth, 0);
uniform vec4 u_fogParams; // x = start distance, y = end distance
uniform vec4 u_mark[5];   // its three axes (w = size, how deep it reaches, seed), where it is from the eye (w = kind), then age, which way is down across it, and 1 for depth from -1

float Hash(vec2 p)
{
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float Noise(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(Hash(i), Hash(i + vec2(1.0, 0.0)), f.x), mix(Hash(i + vec2(0.0, 1.0)), Hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

float Join(float a, float b, float k)
{
	float h = max(k - abs(a - b), 0.0) / k;
	return min(a, b) - h * h * k * 0.25;
}

// From `a` to `b`, `ra` thick there and `rb` at its end
float Run(vec2 p, vec2 a, vec2 b, float ra, float rb)
{
	vec2 ab = b - a;
	float t = clamp(dot(p - a, ab) / max(dot(ab, ab), 1.0e-6), 0.0, 1.0);
	return length(p - a - ab * t) - mix(ra, rb, t * t);
}

// How far outside it a point is, its whole width 1
float Shape(vec2 p, float kind, float seed, float age, vec2 down)
{
	float ragged = 0.012 * (Noise(p * 26.0 + vec2_splat(seed)) - 0.5) + 0.03 * (Noise(p * 8.0 + vec2_splat(seed * 1.7)) - 0.5);
	float d = 1.0;
	if (kind < 1.5)
	{
		// A splash, flung toward +y
		d = length(p * vec2(1.0, 0.82) - vec2(0.0, 0.01)) - 0.095 - 0.03 * Hash(vec2(seed, 1.0));
		for (int i = 0; i < 9; i++)
		{
			float n = float(i);
			float a = (Hash(vec2(seed, n + 3.0)) + Hash(vec2(seed, n + 23.0)) - 1.0) * 2.6;
			vec2 way = vec2(sin(a), cos(a));
			float onward = 0.5 + 0.5 * way.y;
			float far = 0.12 + Hash(vec2(seed, n + 40.0)) * (0.05 + 0.2 * onward);
			float thick = 0.004 + 0.008 * Hash(vec2(seed, n + 60.0));
			d = Join(d, Run(p, way * 0.05, way * far, thick * 2.2, thick), 0.03);
			d = Join(d, length(p - way * far) - thick * 1.5, 0.012);
			// What came off its end
			float beyond = far + 0.03 + 0.15 * Hash(vec2(seed, n + 80.0)) * onward;
			vec2 off = p - way * beyond;
			off = vec2(dot(off, vec2(way.y, -way.x)), dot(off, way) * 0.55);
			d = min(d, length(off) - 0.003 - 0.011 * Hash(vec2(seed, n + 100.0)));
		}
		// Fine spatter round it
		vec2 cell = floor(p * 24.0);
		vec2 within = fract(p * 24.0) - 0.5;
		float chance = Hash(cell + vec2_splat(seed * 3.1));
		float share = smoothstep(0.42, 0.12, length(p - vec2(0.0, 0.07))) * 0.32;
		if (chance < share)
		{
			vec2 at = (vec2(Hash(cell + vec2_splat(7.7)), Hash(cell + vec2_splat(3.3))) - 0.5) * 0.6;
			d = min(d, (length(within - at) - 0.05 - 0.13 * Hash(cell + vec2_splat(9.1))) / 24.0);
		}
	}
	else if (kind < 2.5)
	{
		d = length(p) - 0.4;
	}
	else if (kind < 3.5)
	{
		// Drips along the way it was walking
		for (int i = 0; i < 8; i++)
		{
			float n = float(i);
			float r = Hash(vec2(seed, n + 1.0));
			vec2 at = vec2((Hash(vec2(seed, n + 11.0)) + Hash(vec2(seed, n + 21.0)) - 1.0) * 0.2, (Hash(vec2(seed, n + 31.0)) - 0.5) * 0.8);
			d = Join(d, length((p - at) * vec2(1.0, 0.85)) - 0.014 - 0.05 * r * r, 0.02);
		}
	}
	else
	{
		// A pool
		vec2 way = normalize(p + vec2(1.0e-4, 0.0));
		d = length(p) - 0.31 - 0.1 * Noise(way * 1.6 + vec2_splat(seed)) - 0.035 * Noise(way * 5.0 + vec2_splat(seed * 2.0));
		ragged *= 0.5;
	}
	// Down a wall, further as time goes on
	if (length(down) > 0.4 && kind < 2.5)
	{
		vec2 side = vec2(down.y, -down.x);
		float most = kind < 1.5 ? 0.1 : 0.2;
		for (int k = 0; k < 5; k++)
		{
			float n = float(k);
			float r = Hash(vec2(seed, n + 140.0));
			vec2 from = side * (Hash(vec2(seed, n + 150.0)) - 0.5) * most * 2.0;
			float far = (0.08 + 0.32 * r * r) * (1.0 - exp(-age * (0.25 + 0.5 * r)));
			float bend = 0.006 * sin(dot(p, down) * 60.0 + n * 2.0);
			d = Join(d, Run(p + side * bend, from, from + down * far, 0.009, 0.004 + 0.005 * r), 0.022);
			d = Join(d, length(p - from - down * far) - 0.0075 * (0.6 + r), 0.008);
		}
	}
	return d + ragged;
}

void main()
{
	vec2 uv = gl_FragCoord.xy * u_viewTexel.xy;
	float depth = texture2DLod(s_markDepth, uv, 0.0).r;
#if BGFX_SHADER_LANGUAGE_GLSL
	vec2 ndc = uv * 2.0 - 1.0;
#else
	vec2 ndc = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
#endif
	vec4 there = mul(u_invViewProj, vec4(ndc, u_mark[4].w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0));
	vec3 at = there.xyz / there.w;
	vec3 off = at - u_mark[3].xyz;
	float high = dot(off, u_mark[1].xyz);
	vec2 p = vec2(dot(off, u_mark[0].xyz), dot(off, u_mark[2].xyz));
	// Which way what it lies on faces
	vec3 face = cross(dFdx(at), dFdy(at));
	face = normalize(dot(face, at) > 0.0 ? -face : face);
	float up = dot(face, u_mark[1].xyz);
	// Round a corner it goes on as far as it goes down the side
	vec2 lean = vec2(dot(face, u_mark[0].xyz), dot(face, u_mark[2].xyz));
	p += lean * abs(high) * (1.0 - smoothstep(0.35, 0.8, up));
	float size = u_mark[0].w;
	p /= size;
	float deep = u_mark[1].w;
	if (abs(high) > deep || max(abs(p.x), abs(p.y)) > 0.5 || up < -0.35)
	{
		discard;
	}
	float kind = u_mark[3].w;
	float seed = u_mark[2].w;
	float age = u_mark[4].x;
	vec2 down = u_mark[4].yz;
	float soft = clamp(length(at) * 0.0016 / size, 0.0015, 0.05);
	float d = Shape(p, kind, seed, age, down);
	float covers = 1.0 - smoothstep(-soft, soft, d);
	if (covers < 0.004)
	{
		discard;
	}
	covers *= 1.0 - smoothstep(deep * 0.7, deep, abs(high));
	float inside = clamp(-d * (kind > 3.5 ? 14.0 : 26.0), 0.0, 1.0);
	float dry = 1.0 - exp(-age / (kind > 3.5 ? 420.0 : 110.0));
	// Thin at its edge and red, deep and dark within, browner as it dries, with a darker rim
	float thick = 0.35 + 0.65 * inside * (0.8 + 0.4 * Noise(p * 14.0 + vec2_splat(seed)));
	thick = mix(thick, max(thick * 0.85, 1.0 - inside * 1.6), dry * 0.55);
	vec3 passes = exp(-vec3(0.85, 3.4, 3.7) * (0.35 + 1.25 * thick));
	passes = mix(passes, passes * vec3(0.62, 0.95, 0.8) + vec3(0.0, 0.004, 0.002), dry);
	float wet = (1.0 - dry) * inside;
	if (wet > 0.02 && length(at) < 14.0)
	{
		float e = 0.012;
		vec2 slope = vec2(Shape(p + vec2(e, 0.0), kind, seed, age, down), Shape(p + vec2(0.0, e), kind, seed, age, down)) - vec2_splat(d);
		slope *= (1.0 - smoothstep(0.0, 0.05, -d)) / e;
		vec3 n = normalize(face + (u_mark[0].xyz * slope.x + u_mark[2].xyz * slope.y) * 0.45);
		vec3 toEye = -normalize(at);
		float facing = max(dot(n, toEye), 0.0);
		// Light from over it, and what the eye carries
		float over = pow(max(dot(reflect(-toEye, n), vec3(0.18, 0.96, 0.21)), 0.0), 40.0);
		passes += vec3_splat(wet * (0.55 * pow(facing, 160.0) + 0.5 * over + 0.45 * pow(1.0 - facing, 5.0)));
	}
	float far = length(at);
	float fog = clamp((far - u_fogParams.x) / max(u_fogParams.y - u_fogParams.x, 1.0e-4), 0.0, 1.0);
	gl_FragColor = vec4(mix(vec3_splat(1.0), passes, covers * (1.0 - fog)), 1.0);
}
