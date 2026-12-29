$input v_texcoord0

#include <bgfx_shader.sh>
#include "storm.sh"
#include "beams.sh"

// Marched at half the picture's size: rgb = its light, a = how much of what is behind comes through

uniform vec4 u_stormAmounts[16]; // how much of it lies along the way it goes, a cell each
uniform vec4 u_stormWay;         // xy = the way it goes, z = where along the cells the middle is, w = metres a cell
uniform vec4 u_stormMiddle;      // xyz = the middle, on its ground, w = how far it has come, metres
uniform vec4 u_stormAt;          // xyz = the eye, w = how far out it starts
uniform vec4 u_stormBody;        // x = how high it stands, y = how it billows, z = how far it leans, w = 1 it falls in streaks
uniform vec4 u_stormThick;       // x = at its thickest, y = what one step less is, z = its share, w = as thick as the air at the eye is drawn already
uniform vec4 u_stormLight;       // rgb = lit, w = how dark its creases
uniform vec4 u_stormSun;         // xyz = toward it, w = how strong
uniform vec4 u_stormHaze;        // rgb = the air's colour far off, w = how far

float Cell(float k)
{
	vec4 four = u_stormAmounts[int(floor(k * 0.25))];
	float m = k - 4.0 * floor(k * 0.25);
	return m < 0.5 ? four.x : m < 1.5 ? four.y : m < 2.5 ? four.z : four.w;
}

float AmountAlong(float a)
{
	float i = clamp(u_stormWay.z - a / u_stormWay.w, 0.0, 62.999);
	float k = floor(i);
	return mix(Cell(k), Cell(k + 1.0), i - k);
}

float Billow(vec3 q)
{
	return 1.0 - min(abs(AirNoise(q) * 2.0 - 1.0) * 1.7, 1.0);
}

// How deep inside it a point is, 0 to 1, and in y how much of it there is there
vec2 Within(vec3 p, out vec3 own)
{
	vec2 from = p.xz - u_stormMiddle.xz;
	float a = dot(from, u_stormWay.xy);
	float b = from.x * -u_stormWay.y + from.y * u_stormWay.x;
	float h = p.y - u_stormMiddle.y;
	own = vec3(a - u_stormMiddle.w, h, b);
	float off = smoothstep(150.0, 900.0, abs(b));
	// Its front never a straight line, and trailing off at its sides
	float bent = (AirNoise(vec3(b / 410.0, 2.5, own.x / 4096.0)) - 0.5) * (70.0 + 420.0 * off) + b * b * 0.00005;
	float high = max(h, 0.0) / u_stormBody.x;
	// Rain's cloud goes ahead of it, everything else's top hangs back
	float lean = u_stormBody.w > 0.5 ? -u_stormBody.z * smoothstep(0.26, 0.4, high) : u_stormBody.z * high * high;
	float amount = AmountAlong(a + bent + lean);
	if (amount <= 0.001)
	{
		return vec2_splat(0.0);
	}
	float top = mix(0.62 + 0.76 * AirNoise(vec3(own.x / 512.0, 7.5, own.z / 512.0)), 1.0, u_stormBody.w) * (0.45 + 0.55 * min(amount * 1.6, 1.0));
	float roof = 1.0 - smoothstep(0.45, 1.0, high / top);
	return vec2(min(min(amount * 5.0, 1.0), roof), amount);
}

// Each of sixteen neighbours a different way along its first step, for fs_post_stormsmooth to bring together
float Dither(vec2 pixel)
{
	vec2 p = mod(floor(pixel), 4.0);
	vec2 a = mod(p, 2.0);
	vec2 b = floor(p * 0.5);
	float low = 2.0 * a.x + 3.0 * a.y - 4.0 * a.x * a.y;
	float high = 2.0 * b.x + 3.0 * b.y - 4.0 * b.x * b.y;
	return (low * 4.0 + high + 0.5) / 16.0;
}

float Density(vec3 own, float body, float fine, float away)
{
	if (u_stormBody.w > 0.5)
	{
		// Shafts of it, slanted by the wind, thicker and thinner
		vec3 q = vec3((own.x + own.y * 0.35) / 128.0, own.y / 2048.0, own.z / 128.0);
		float shafts = AirNoise(q) * 0.6 + AirNoise(q * 4.0 + vec3(3.0, 0.0, 5.0)) * 0.4;
		// Told apart only from well outside them
		float falling = body * mix(1.0, 0.45 + 1.1 * smoothstep(0.25, 0.8, shafts), smoothstep(350.0, 1500.0, away));
		// The dark cloud it falls out of (u_stormLight.w: how much of that is not yet overhead)
		float base = u_stormBody.x * (0.3 + 0.1 * AirNoise(vec3(own.x / 380.0, 1.5, own.z / 380.0)));
		if (u_stormLight.w <= 0.0 || own.y < base)
		{
			return falling;
		}
		vec3 r = vec3(own.x, own.y * 1.6 - u_postFlip.w, own.z);
		float n = Billow(r / 512.0) * 0.55 + Billow(r / 205.0 + vec3(4.0, 9.0, 2.0)) * 0.3 + (fine > 0.0 ? Billow(r / 85.0 + vec3(1.0, 5.0, 8.0)) * 0.15 : 0.075);
		float cloud = clamp((body - 0.72 * (1.0 - n)) * 2.2, 0.0, 1.0);
		return max(falling, cloud * cloud * smoothstep(0.0, 45.0, own.y - base) * 5.0 * u_stormLight.w);
	}
	vec3 rolled = vec3(own.x, own.y - u_postFlip.w, own.z);
	float n = Billow(rolled / 256.0) * 0.46 + Billow(rolled / 128.0 + vec3(4.0, 9.0, 2.0)) * 0.3;
	n += fine > 0.0 ? Billow(rolled / 64.0 + vec3(1.0, 5.0, 8.0)) * 0.16 + Billow(rolled / 32.0 + vec3(6.0, 3.0, 7.0)) * 0.08 * fine : 0.12;
	return clamp((body - u_stormBody.y * (1.0 - n)) * 3.5, 0.0, 1.0);
}

void main()
{
	vec2 uv = v_texcoord0;
	vec4 seen = StormSmall(floor(uv * max(floor((u_postTexel.zw + vec2_splat(1.0)) * 0.5), vec2_splat(1.0))));
	vec3 way = seen.xyz;
	vec3 eye = u_stormAt.xyz;
	float t = u_stormAt.w;
	float end = min(seen.w, 5200.0);
	// Only as high as it stands
	float over = u_stormMiddle.y + u_stormBody.x * 1.4;
	if (way.y > 1.0e-4)
	{
		end = min(end, (over - eye.y) / way.y);
	}
	else if (eye.y > over)
	{
		t = way.y < -1.0e-4 ? max(t, (over - eye.y) / way.y) : 1.0e7;
	}
	float jitter = Dither(gl_FragCoord.xy);
	float through = 1.0;
	vec3 light = vec3_splat(0.0);
	float before = 0.0;
	float step = max(9.0, t * 0.05);
	t += step * jitter;
	for (int i = 0; i < 72; ++i)
	{
		if (t >= end || through < 0.012)
		{
			break;
		}
		vec3 own;
		vec2 within = Within(eye + way * t, own);
		float fine = 1.0 - smoothstep(500.0, 1400.0, t);
		float d = within.x > 0.0 ? Density(own, within.x, fine, t) : 0.0;
		if (d > 0.0 && before <= 0.0 && (u_stormBody.w < 0.5 || d > 1.8))
		{
			// Back to where it begins, so its face is one surface whatever the step was
			float out_ = max(t - step, u_stormAt.w);
			float in_ = t;
			for (int k = 0; k < 5; ++k)
			{
				float half_ = (out_ + in_) * 0.5;
				vec3 there;
				vec2 body = Within(eye + way * half_, there);
				if (body.x > 0.0 && Density(there, body.x, fine, half_) > 0.0)
				{
					in_ = half_;
				}
				else
				{
					out_ = half_;
				}
			}
			t = in_;
			step = min(step, 14.0);
			within = Within(eye + way * t, own);
			d = max(Density(own, within.x, fine, t), 0.04);
		}
		before = d;
		float thick = u_stormThick.x * exp(-(1.0 - pow(within.y, 0.8) * u_stormThick.z) * u_stormThick.y) * d - u_stormThick.w;
		if (d > 0.0 && thick > 0.0)
		{
			float gone = exp(-thick * step);
			// Lit on the side the light comes from, dark in its creases and at its foot
			float shade = 1.0;
			if (u_stormLight.w > 0.0)
			{
				vec3 aside = own + vec3(dot(u_stormSun.xz, u_stormWay.xy), u_stormSun.y, u_stormSun.z * u_stormWay.x - u_stormSun.x * u_stormWay.y) * 34.0;
				float beyond = Density(aside, within.x, fine, t);
				float relief = clamp(0.5 + (d - beyond) * 0.8, 0.0, 1.0);
				float foot = 0.72 + 0.28 * smoothstep(0.0, 0.5, own.y / u_stormBody.x);
				shade = foot * (1.0 - u_stormLight.w * 0.55 * (1.0 - relief) + u_stormSun.w * 0.5 * relief * relief);
				if (u_stormBody.w > 0.5)
				{
					// Dark under its cloud, darker in it, its top still in the light
					float up = own.y / u_stormBody.x;
					float cloud = smoothstep(0.3, 0.42, up);
					relief = clamp(0.5 + (d - beyond) * 0.14, 0.0, 1.0);
					shade = mix(1.0, mix(0.4, 0.26 + 0.28 * relief + (0.25 + 0.3 * u_stormSun.w) * smoothstep(0.5, 0.95, up), cloud), u_stormLight.w);
				}
			}
			vec3 colour = mix(u_stormLight.rgb * shade, u_stormHaze.rgb, smoothstep(u_stormHaze.w * 0.15, u_stormHaze.w, t) * 0.85);
			light += colour * through * (1.0 - gone);
			through *= gone;
		}
		step = clamp(t * 0.055, 9.0, 220.0);
		step = d > 0.0 && u_stormBody.w < 0.5 ? min(step, 26.0) : step;
		t += step;
	}
	// Never the last hair of what is behind it
	through = through < 0.02 ? 0.0 : through;
	gl_FragColor = vec4(light + BeamsAlong(way, min(seen.w, 80.0), jitter), through);
}
