$input v_texcoord0

#include <bgfx_shader.sh>

// How shut in each point of the picture is (ambient occlusion)

SAMPLER2D(s_scene, 0); // the scene's depth
uniform vec4 u_postTexel; // xy = one pixel, zw = the screen in pixels
uniform vec4 u_postFlip;
uniform mat4 u_aoProj;    // the picture's projection, and back
uniform mat4 u_aoInvProj;
uniform vec4 u_aoParams;
uniform vec4 u_aoFog;

vec3 ViewAt(vec2 uv)
{
	float depth = texture2DLod(s_scene, uv, 0.0).r;
	vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
	// The way the whole matrix comes out for a plain perspective
	float z = u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth;
	float far = 1.0 / (mul(u_aoInvProj, vec4(0.0, 0.0, 1.0, 0.0)).w * z + mul(u_aoInvProj, vec4(0.0, 0.0, 0.0, 1.0)).w);
	return vec3(ndc.x * mul(u_aoInvProj, vec4(1.0, 0.0, 0.0, 0.0)).x, ndc.y * mul(u_aoInvProj, vec4(0.0, 1.0, 0.0, 0.0)).y, -1.0) * far;
}

vec2 ScreenOf(vec3 at)
{
	vec4 clip = mul(u_aoProj, vec4(at, 1.0));
	vec2 ndc = clip.xy / clip.w;
	return vec2(ndc.x * 0.5 + 0.5, u_postFlip.x > 0.5 ? ndc.y * 0.5 + 0.5 : 0.5 - ndc.y * 0.5);
}

void main()
{
	vec2 uv = v_texcoord0 - 0.5 * u_postTexel.xy;
	float depth = texture2DLod(s_scene, uv, 0.0).r;
	if (abs(depth - u_aoParams.z) < 1.0e-7)
	{
		gl_FragColor = vec4(1.0, 1.0e4, 0.0, 0.0);
		return;
	}
	vec3 here = ViewAt(uv);
	// Nothing to find far off
	if (-here.z > 70.0)
	{
		gl_FragColor = vec4(1.0, -here.z, 0.0, 0.0);
		return;
	}
	// Which way it faces, from its neighbours
	vec2 across = vec2(u_postTexel.x, 0.0);
	vec2 up = vec2(0.0, u_postTexel.y);
	vec3 right = ViewAt(uv + across) - here;
	vec3 left = here - ViewAt(uv - across);
	vec3 above = ViewAt(uv + up) - here;
	vec3 below = here - ViewAt(uv - up);
	vec3 dx = abs(right.z) < abs(left.z) ? right : left;
	vec3 dy = abs(above.z) < abs(below.z) ? above : below;
	vec3 n = normalize(cross(dx, dy));
	if (dot(n, here) > 0.0)
	{
		n = -n;
	}
	vec3 t = normalize(cross(n, abs(n.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 b = cross(n, t);

	// A dozen points in the half of the world it faces, out to the radius, more of them near
	float radius = u_aoParams.y;
	float turn = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 6.2831853;
	float shut = 0.0;
	for (int i = 0; i < 12; ++i)
	{
		float fi = float(i);
		float angle = turn + fi * 2.3999632;
		float rise = 0.15 + 0.85 * fract(fi * 0.618034 + turn * 0.159);
		float level = sqrt(1.0 - rise * rise);
		vec3 way = t * (cos(angle) * level) + b * (sin(angle) * level) + n * rise;
		float share = (fi + 0.5) / 12.0;
		vec3 probe = here + way * (radius * mix(0.12, 1.0, share * share));
		vec2 at = ScreenOf(probe);
		if (at.x < 0.0 || at.x > 1.0 || at.y < 0.0 || at.y > 1.0)
		{
			continue;
		}
		vec3 there = ViewAt(at);
		// Shut in where the picture has a surface in front of the probe
		float inFront = there.z - probe.z;
		float close = 1.0 - smoothstep(radius, radius * 3.0, abs(there.z - here.z));
		shut += step(0.015, inFront) * close;
	}
	float open = 1.0 - shut / 12.0;
	// Less of it far off, where a fraction of a metre is a pixel or two
	open = mix(open, 1.0, smoothstep(35.0, 70.0, -here.z));
	open = mix(open, 1.0, clamp((length(here) - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0e-3), 0.0, 1.0));
	gl_FragColor = vec4(open, -here.z, 0.0, 0.0);
}
