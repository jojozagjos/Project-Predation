$input v_texcoord0, v_texcoord1, v_color0

// Sprite::Look: v_texcoord0 = uv, look, frame (0 to 1); v_texcoord1 = seed, glow, clear

#include <bgfx_shader.sh>

SAMPLER2D(s_flame, 0);
SAMPLER2D(s_fireball, 1);
SAMPLER2D(s_puff, 2);
SAMPLER2D(s_spray, 3);

float hash(float n)
{
	return fract(sin(n * 12.9898 + 4.1414) * 43758.5453);
}

// Where in a sheet of eight by eight a frame's own place is
vec2 cell(vec2 uv, float frame)
{
	return (vec2(mod(frame, 8.0), floor(frame / 8.0)) + clamp(uv, 0.004, 0.996)) / 8.0;
}

// Red-hot through orange to nearly white
vec3 burning(float heat)
{
	return vec3(6.0 * smoothstep(0.02, 0.5, heat) * (0.25 + pow(heat, 1.6)), 2.77 * pow(heat, 2.3), 0.84 * pow(heat, 4.5));
}

// How far outside a broken piece's edges, below nought within it
vec2 broken(vec2 p, float seed)
{
	float far = -1.0;
	float which = 0.0;
	for (int k = 0; k < 5; ++k)
	{
		float n = float(k);
		float a = (n + 0.75 * hash(seed + n * 1.7)) * 1.25664;
		float d = dot(p, vec2(cos(a), sin(a))) - (0.3 + 0.5 * hash(seed + n * 3.1 + 9.0));
		if (d > far)
		{
			far = d;
			which = n;
		}
	}
	return vec2(far, which);
}

void main()
{
	vec2 uv = v_texcoord0.xy;
	vec2 p = uv * 2.0 - 1.0;
	float look = floor(v_texcoord0.z + 0.5);
	float frame = v_texcoord0.w;
	float seed = v_texcoord1.x;
	float glow = v_texcoord1.y;
	float wet = v_texcoord1.z;
	float r = length(p);
	vec3 colour = v_color0.rgb;
	float alpha = v_color0.a;
	vec3 added = vec3_splat(0.0);

	float at = clamp(frame, 0.0, 1.0) * 63.0;
	float first = floor(at);
	float next = min(first + 1.0, 63.0);
	vec4 near;
	vec4 then;

	if (look < 0.5)
	{
		alpha *= 1.0 - smoothstep(0.25, 1.0, r);
	}
	else if (look < 2.5)
	{
		// Fire: a flame burning on, or a gout of it
		if (look < 1.5)
		{
			at = fract(frame) * 64.0;
			first = min(floor(at), 63.0);
			next = mod(first + 1.0, 64.0);
			near = texture2D(s_flame, cell(uv, first));
			then = texture2D(s_flame, cell(uv, next));
		}
		else
		{
			near = texture2D(s_fireball, cell(uv, first));
			then = texture2D(s_fireball, cell(uv, next));
		}
		vec4 fire = mix(near, then, fract(at));
		added = burning(fire.r) * colour * alpha;
		float smoke = fire.g * 0.5 * (1.0 - smoothstep(0.1, 0.5, fire.r) * 0.75);
		colour = vec3_splat(0.035) * mix(0.4, 1.0, fire.b) * wet;
		alpha *= smoke;
	}
	else if (look < 3.5)
	{
		near = texture2D(s_puff, cell(uv, first));
		then = texture2D(s_puff, cell(uv, next));
		vec4 puff = mix(near, then, fract(at));
		alpha *= puff.g;
		colour *= mix(0.38, 1.12, puff.b);
	}
	else if (look < 4.5)
	{
		// Liquid thrown out of a place, thinning till only its thickest is left
		float n = floor(hash(seed) * 16.0);
		vec2 base = (vec2(mod(n, 4.0), floor(n / 4.0)) + clamp(uv, 0.002, 0.998)) / 4.0;
		vec4 here = texture2D(s_spray, base);
		float e = 1.0 / 1024.0;
		vec2 slope = vec2(here.r - texture2D(s_spray, base + vec2(e, 0.0)).r, here.r - texture2D(s_spray, base + vec2(0.0, e)).r) * 4.0;
		vec3 n3 = normalize(vec3(slope, 1.0));
		float shine = pow(max(dot(n3, normalize(vec3(-0.4, -0.55, 0.73))), 0.0), 40.0);
		float gone = frame * 0.75;
		float body = here.g * smoothstep(gone, gone + 0.12, here.r + 0.1);
		float mist = here.b * 0.4 * (1.0 - frame);
		vec3 deep = colour * mix(1.0, 0.45, here.r) * mix(1.0, 1.3, wet);
		added = vec3_splat(shine * 0.5) * dot(colour, vec3_splat(0.6)) * body * alpha;
		float cover = body * mix(0.95, 0.45, wet);
		colour = mix(colour, deep, body);
		alpha *= cover + mist * (1.0 - cover);
	}
	else if (look < 5.5)
	{
		// A drop: round, dark at its rim, the light caught in it
		float inside = 1.0 - smoothstep(0.82, 1.0, r);
		vec3 n3 = vec3(p, sqrt(max(1.0 - r * r, 0.0)));
		float shine = pow(max(dot(n3, normalize(vec3(-0.45, -0.6, 0.66))), 0.0), 30.0);
		added = vec3_splat(shine * (0.35 + wet)) * max(max(colour.r, colour.g), colour.b) * inside * alpha;
		colour *= mix(1.0, 0.5 + 0.7 * n3.z, 0.8);
		alpha *= inside * mix(1.0, 0.25 + 0.5 * r * r, wet);
	}
	else if (look < 6.5)
	{
		// A piece of glass: nearly nothing but its broken edges and what flashes off it
		vec2 b = broken(p, seed);
		float soft = max(fwidth(b.x), 0.01);
		float inside = 1.0 - smoothstep(-soft, soft, b.x);
		float edge = smoothstep(-0.16, -0.02, b.x);
		added = colour * (0.05 + 0.55 * edge + glow) * inside * alpha;
		colour *= 0.35;
		alpha *= inside * (0.12 + 0.3 * edge);
	}
	else if (look < 7.5)
	{
		// Something hot and quick: thin, brightest at its head
		float along = 1.0 - uv.y;
		float core = exp(-p.x * p.x * 9.0) * smoothstep(0.0, 0.75, along) * (1.0 - smoothstep(0.86, 1.0, along));
		added = colour * core * alpha;
		alpha = 0.0;
	}
	else if (look > 8.5)
	{
		// A bubble: nearly nothing but its rim, and the light caught high on one side and thrown on the other
		float soft = max(fwidth(r), 0.02);
		float inside = 1.0 - smoothstep(1.0 - soft * 2.0, 1.0, r);
		float rim = smoothstep(0.45, 0.97, r);
		float over = 0.55 + 0.45 * clamp(-p.y, 0.0, 1.0);
		float shine = 1.0 - smoothstep(0.08, 0.26, length(p - vec2(-0.32, -0.42)));
		float thrown = (1.0 - smoothstep(0.1, 0.4, length(p - vec2(0.3, 0.45)))) * 0.35;
		added = colour * (rim * rim * over + shine * 1.6 + thrown) * inside * alpha;
		alpha *= inside * 0.12;
	}
	else
	{
		// A chip broken off something, a facet to each edge
		vec2 b = broken(p, seed);
		float soft = max(fwidth(b.x), 0.02);
		alpha *= 1.0 - smoothstep(-soft, soft, b.x);
		colour *= 0.6 + 0.65 * hash(seed + b.y * 5.3) + 0.15 * smoothstep(-0.5, 0.0, b.x);
	}

	vec3 rgb = colour * alpha + added;
	// Alight in itself: laid over what is behind rather than hiding it
	alpha *= look < 0.5 ? 1.0 - glow : 1.0;
	if (alpha < 0.002 && max(max(rgb.r, rgb.g), rgb.b) < 0.002)
	{
		discard;
	}
	gl_FragColor = vec4(rgb, alpha);
}
