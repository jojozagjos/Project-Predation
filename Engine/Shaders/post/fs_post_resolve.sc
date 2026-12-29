$input v_texcoord0

#include <bgfx_shader.sh>

// The picture gathered over frames, each drawn a part of a pixel aside from the last (Renderer::SetJitter)

SAMPLER2D(s_scene, 0); // this frame (fs_post_compose)
SAMPLER2D(s_bloom, 1); // the last, gathered
SAMPLER2D(s_depth, 4);
uniform vec4 u_postTexel; // xy = one pixel, zw = the screen in pixels
uniform vec4 u_postFlip;
uniform vec4 u_aoParams;  // z = the depth of nothing, w = depth runs from -1
uniform mat4 u_taaPast;    // where a point of this picture was in the last
uniform mat4 u_taaCarried; // and one that is carried along with the eye
uniform vec4 u_taa;        // x = how much of this frame, y = the depth nearer than which it is held in the hands, z = and is carried along

vec3 Squeeze(vec3 c)
{
	return c / (1.0 + max(c.r, max(c.g, c.b)));
}

vec3 Release(vec3 c)
{
	return c / max(1.0 - max(c.r, max(c.g, c.b)), 1.0e-4);
}

vec3 ToYcc(vec3 c)
{
	return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25)));
}

vec3 FromYcc(vec3 c)
{
	float t = c.x - c.z;
	return vec3(t + c.y, c.x + c.z, t - c.y);
}

vec3 Last(vec2 uv)
{
	return Squeeze(texture2DLod(s_bloom, uv, 0.0).rgb);
}

// Catmull-Rom, in five looks
vec3 LastSharp(vec2 uv)
{
	vec2 at = uv * u_postTexel.zw;
	vec2 mid = floor(at - vec2_splat(0.5)) + vec2_splat(0.5);
	vec2 f = at - mid;
	vec2 w0 = f * (vec2_splat(-0.5) + f * (vec2_splat(1.0) - 0.5 * f));
	vec2 w1 = vec2_splat(1.0) + f * f * (vec2_splat(-2.5) + 1.5 * f);
	vec2 w2 = f * (vec2_splat(0.5) + f * (vec2_splat(2.0) - 1.5 * f));
	vec2 w3 = f * f * (vec2_splat(-0.5) + 0.5 * f);
	vec2 w12 = w1 + w2;
	vec2 p0 = (mid - vec2_splat(1.0)) * u_postTexel.xy;
	vec2 p12 = (mid + w2 / w12) * u_postTexel.xy;
	vec2 p3 = (mid + vec2_splat(2.0)) * u_postTexel.xy;
	float a = w12.x * w0.y;
	float b = w0.x * w12.y;
	float c = w12.x * w12.y;
	float d = w3.x * w12.y;
	float e = w12.x * w3.y;
	vec3 sum = Last(vec2(p12.x, p0.y)) * a + Last(vec2(p0.x, p12.y)) * b + Last(p12) * c + Last(vec2(p3.x, p12.y)) * d + Last(vec2(p12.x, p3.y)) * e;
	return max(sum / (a + b + c + d + e), vec3_splat(0.0));
}

void main()
{
	vec2 uv = v_texcoord0;
	vec2 px = u_postTexel.xy;
	float nearer = u_aoParams.z < 0.5 ? 1.0 : -1.0;

	// Everything round it, how far that spreads, and the nearest of it, which its edge moves with
	vec3 middle = vec3_splat(0.0);
	vec3 sum = vec3_splat(0.0);
	vec3 squares = vec3_splat(0.0);
	vec3 lowest = vec3_splat(1.0e6);
	vec3 highest = vec3_splat(-1.0e6);
	float over = 0.0;
	float depth = texture2DLod(s_depth, uv, 0.0).r;
	float own = depth;
	vec2 from = uv;
	for (int y = -1; y <= 1; ++y)
	{
		for (int x = -1; x <= 1; ++x)
		{
			vec2 at = uv + vec2(float(x), float(y)) * px;
			vec4 c = texture2DLod(s_scene, at, 0.0);
			vec3 v = ToYcc(Squeeze(c.rgb));
			sum += v;
			squares += v * v;
			lowest = min(lowest, v);
			highest = max(highest, v);
			over = max(over, c.a);
			if (x == 0 && y == 0)
			{
				middle = v;
			}
			float d = texture2DLod(s_depth, at, 0.0).r;
			if ((d - depth) * nearer > 0.0)
			{
				depth = d;
				from = at;
			}
		}
	}
	vec3 mean = sum / 9.0;
	vec3 spread = sqrt(max(squares / 9.0 - mean * mean, vec3_splat(0.0)));

	// Where it was
	vec2 was = uv;
	if ((depth - u_taa.y) * nearer < 0.0)
	{
		vec4 clip = vec4(from.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? from.y * 2.0 - 1.0 : 1.0 - from.y * 2.0, u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0);
		vec4 before = (depth - u_taa.z) * nearer > 0.0 ? mul(u_taaCarried, clip) : mul(u_taaPast, clip);
		vec2 ndc = before.xy / max(before.w, 1.0e-6);
		was = uv + vec2(ndc.x * 0.5 + 0.5, u_postFlip.x > 0.5 ? ndc.y * 0.5 + 0.5 : 0.5 - ndc.y * 0.5) - from;
	}
	float share = u_taa.x;
	if (was.x < 0.0 || was.x > 1.0 || was.y < 0.0 || was.y > 1.0)
	{
		share = 1.0;
	}
	vec3 past = ToYcc(LastSharp(was));
	// Nothing in it that is not there now
	// Freer where the picture hardly moves, so what is finer than a pixel settles in place of flickering
	float still = share < 1.0 ? 1.0 - smoothstep(0.05, 1.0, length((was - uv) * u_postTexel.zw)) : 0.0;
	vec3 slack = (highest - lowest) * 0.35 * still;
	spread *= mix(1.25, 2.4, still);
	vec3 low = max(lowest - slack, mean - spread);
	vec3 high = min(highest + slack, mean + spread);
	vec3 half = max((high - low) * 0.5, vec3_splat(1.0e-6));
	vec3 heart = (high + low) * 0.5;
	vec3 off = past - heart;
	vec3 units = abs(off / half);
	float outside = max(units.x, max(units.y, units.z));
	past = outside > 1.0 ? heart + off / outside : past;
	share = max(share, over * 0.7);
	gl_FragColor = vec4(Release(clamp(FromYcc(mix(past, middle, share)), vec3_splat(0.0), vec3_splat(0.9999))), own);
}
