#ifndef LAST_MIRROR_SH
#define LAST_MIRROR_SH

// What a smooth thing gives back, looked for in the last picture (its depth in its alpha, fs_post_resolve).
// LAST_PICTURE is the sampler it is in

uniform mat4 u_wasClip;  // from where the eye was, into that picture
uniform vec4 u_wasEye;   // xyz = where that was, w = 1 there is one
uniform vec4 u_wasDepth; // x over depth less y is how far off, z = 1 for a picture bottom up, w = this frame's share of the dither

vec2 LastAt(vec4 clip)
{
	vec2 ndc = clip.xy / clip.w;
	return vec2(ndc.x * 0.5 + 0.5, u_wasDepth.z > 0.5 ? ndc.y * 0.5 + 0.5 : 0.5 - ndc.y * 0.5);
}

float LastFar(vec2 uv)
{
	return u_wasDepth.x / max(texture2DLod(LAST_PICTURE, uv, 0.0).a - u_wasDepth.y, 1.0e-7);
}

// About what is that way, for what is too rough to show it: the last picture stands in for all round it, whichever way it faces
vec3 LastRound(vec3 way, float rough, vec2 pixel)
{
	vec4 b = mul(u_wasClip, vec4(way, 0.0));
	vec2 off = b.xy / (abs(b.w) + length(b.xy) + 1.0e-4) * 0.42;
	vec2 at = vec2(0.5 + off.x, u_wasDepth.z > 0.5 ? 0.5 + off.y : 0.5 - off.y);
	float turn = 6.2831853 * fract(52.9829189 * fract(0.06711056 * pixel.x + 0.00583715 * pixel.y) + u_wasDepth.w);
	vec2 arm = vec2(cos(turn), sin(turn)) * (0.02 + 0.11 * rough);
	vec3 sum = min(texture2DLod(LAST_PICTURE, at + arm, 0.0).rgb, vec3_splat(1.5));
	sum += min(texture2DLod(LAST_PICTURE, at - arm, 0.0).rgb, vec3_splat(1.5));
	return sum * 0.5;
}

// a = how sure of it
vec4 LastMirror(vec3 from, vec3 way, float reach, float thick, vec2 pixel)
{
	vec4 a = mul(u_wasClip, vec4(from - u_wasEye.xyz, 1.0));
	vec4 b = mul(u_wasClip, vec4(way, 0.0));
	float jitter = fract(52.9829189 * fract(0.06711056 * pixel.x + 0.00583715 * pixel.y) + u_wasDepth.w);
	float before = 0.0;
	vec2 uv = vec2_splat(-1.0);
	bool found = false;
	LOOP
	for (int i = 0; i < 16; ++i)
	{
		float s = (float(i) + 0.25 + jitter * 0.75) / 16.0;
		float t = reach * s * s;
		vec4 clip = a + b * t;
		vec2 at = LastAt(clip);
		if (clip.w < 0.05 || at.x < 0.0 || at.x > 1.0 || at.y < 0.0 || at.y > 1.0)
		{
			return vec4_splat(0.0);
		}
		float over = clip.w - LastFar(at);
		uv = at;
		if (over > 0.0)
		{
			if (over < thick + (t - before) * 1.3)
			{
				float in_ = t;
				for (int k = 0; k < 4; ++k)
				{
					float half_ = (before + in_) * 0.5;
					vec4 there = a + b * half_;
					vec2 thereAt = LastAt(there);
					if (there.w > LastFar(thereAt))
					{
						in_ = half_;
						uv = thereAt;
					}
					else
					{
						before = half_;
					}
				}
				found = true;
				break;
			}
		}
		before = t;
	}
	// Past everything, the sky
	if (!found)
	{
		if (b.w < 1.0e-3)
		{
			return vec4_splat(0.0);
		}
		uv = LastAt(b);
	}
	if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
	{
		return vec4_splat(0.0);
	}
	vec4 seen = texture2DLod(LAST_PICTURE, uv, 0.0);
	if (!found && u_wasDepth.x / max(seen.a - u_wasDepth.y, 1.0e-7) < 3000.0)
	{
		return vec4_splat(0.0);
	}
	vec2 rim = min(uv, vec2_splat(1.0) - uv);
	return vec4(min(seen.rgb, vec3_splat(12.0)), smoothstep(0.0, 0.1, rim.x) * smoothstep(0.0, 0.12, rim.y));
}

#endif
