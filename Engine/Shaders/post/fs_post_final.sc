$input v_texcoord0

#include <bgfx_shader.sh>
#define AIR_NOISE_TEXTURE 5
#include "post/cloud_deck.sh"

SAMPLER2D(s_scene, 0);
SAMPLER2D(s_bloom, 1);
SAMPLER2D(s_adapt, 2);
SAMPLER2D(s_ao, 3);    // how open each point is (fs_post_ao, smoothed)
uniform vec4 u_postTexel; // zw = the screen, in pixels
uniform vec4 u_postTone;  // x = exposure, y = contrast, z = how much glow
uniform vec4 u_postLens;
uniform vec4 u_postMood;  // x = fear, 0 to 1
uniform vec4 u_postAdapt;
uniform vec4 u_aoParams;
uniform vec4 u_postSun;
SAMPLER2D(s_depth, 4);
uniform vec4 u_postFire;     // x = how hard the air burns round the craft
uniform vec4 u_postFlip;
uniform vec4 u_postVisor;     // through a helmet's visor
uniform vec4 u_postVisorTint;
uniform vec4 u_postVisorMove;
uniform mat4 u_aoInvProj; // the picture's projection, back
// Weather in the distance (fs_post_storm), a = what is seen through it
SAMPLER2D(s_storm, 6);
uniform vec4 u_stormOn;
uniform mat4 u_airView;
uniform vec4 u_aoFog;
uniform vec4 u_waterline;       // at the surface of water
uniform vec4 u_waterlineColour;
uniform vec4 u_air;
uniform vec4 u_airColour; // rgb = its colour, lit
uniform vec4 u_airAt;     // xyz = where the eye is in its clouds
uniform vec4 u_cloud;        // the cloud deck
uniform vec4 u_cloudSun;
uniform vec4 u_cloudLight;
uniform vec4 u_cloudAmbient;
uniform vec4 u_cloudAt;
uniform vec4 u_cloudRing;

// The picture's edges smoothed (FXAA, the quick kind)
float FxaaLuma(vec3 c)
{
	c = c / (vec3_splat(1.0) + c);
	return dot(c, vec3(0.299, 0.587, 0.114));
}

vec3 Fxaa(vec2 uv)
{
	vec2 px = u_postTexel.xy;
	vec3 nw = texture2DLod(s_scene, uv + vec2(-px.x, -px.y), 0.0).rgb;
	vec3 ne = texture2DLod(s_scene, uv + vec2(px.x, -px.y), 0.0).rgb;
	vec3 sw = texture2DLod(s_scene, uv + vec2(-px.x, px.y), 0.0).rgb;
	vec3 se = texture2DLod(s_scene, uv + vec2(px.x, px.y), 0.0).rgb;
	vec3 m = texture2DLod(s_scene, uv, 0.0).rgb;
	float lnw = FxaaLuma(nw);
	float lne = FxaaLuma(ne);
	float lsw = FxaaLuma(sw);
	float lse = FxaaLuma(se);
	float lm = FxaaLuma(m);
	float lowest = min(lm, min(min(lnw, lne), min(lsw, lse)));
	float highest = max(lm, max(max(lnw, lne), max(lsw, lse)));
	if (highest - lowest < max(0.0312, highest * 0.125))
	{
		return m;
	}
	vec2 dir = vec2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));
	float reduce = max((lnw + lne + lsw + lse) * (0.25 * 0.125), 1.0 / 128.0);
	float rcpMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
	dir = clamp(dir * rcpMin, vec2_splat(-8.0), vec2_splat(8.0)) * px;
	vec3 a = 0.5 * (texture2DLod(s_scene, uv + dir * (1.0 / 3.0 - 0.5), 0.0).rgb + texture2DLod(s_scene, uv + dir * (2.0 / 3.0 - 0.5), 0.0).rgb);
	vec3 b = a * 0.5 + 0.25 * (texture2DLod(s_scene, uv - dir * 0.5, 0.0).rgb + texture2DLod(s_scene, uv + dir * 0.5, 0.0).rgb);
	float lb = FxaaLuma(b);
	return (lb < lowest || lb > highest) ? a : b;
}

float CloudDensity(vec3 w, float detail)
{
	return DeckDensity(w, detail, u_cloud, u_cloudLight.w);
}

float Hash(vec2 p)
{
	return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

// The picture, finished
void main()
{
	vec2 uv = v_texcoord0;
	// Under water (u_air.w), the picture as seen through it
	float water = clamp(u_air.w, 0.0, 1.0);
	if (water > 0.0)
	{
		float t = u_postLens.w;
		uv += water * 0.0011 * vec2(sin(uv.y * 31.0 + t * 1.9) + 0.5 * sin(uv.y * 77.0 - t * 2.7),
		                            cos(uv.x * 27.0 + t * 1.5) + 0.5 * cos(uv.x * 61.0 + t * 2.3));
	}
	// Water on the lens (u_postLens.z)
	float dropRim = 0.0;
	if (u_postLens.z > 0.001)
	{
		float wet = u_postLens.z;
		float aspect = u_postTexel.y / max(u_postTexel.x, 1.0e-6);
		float down = u_postFlip.x > 0.5 ? 1.0 : -1.0; // Which way down runs in the picture
		vec2 bend = vec2_splat(0.0);
		for (int layer = 0; layer < 2; ++layer)
		{
			float scale = layer == 0 ? 7.0 : 13.0;
			vec2 q = vec2(uv.x * aspect, uv.y) * scale + vec2(float(layer) * 3.7, 0.0);
			float column = floor(q.x);
			float pace = fract(sin(column * 12.9898 + float(layer) * 7.1) * 43758.5453);
			q.y += down * u_postLens.w * (0.04 + 0.35 * pace * pace);
			vec2 cell = floor(q);
			vec2 f = fract(q) - vec2_splat(0.5);
			float h = fract(sin(dot(cell, vec2(127.1, 311.7)) + float(layer) * 19.0) * 43758.5453);
			if (h < wet * (layer == 0 ? 0.55 : 0.8))
			{
				vec2 c = (vec2(fract(h * 17.0), fract(h * 29.0)) - vec2_splat(0.5)) * 0.6;
				float r = (layer == 0 ? 0.16 : 0.1) + 0.14 * fract(h * 7.0);
				vec2 d = f - c;
				d.y *= 0.85;
				float len = length(d);
				float inside = 1.0 - smoothstep(r * 0.8, r, len);
				bend += d / r * inside * (0.01 / scale * 7.0);
				dropRim += smoothstep(r * 0.55, r, len) * inside;
				// Its trail, above it, thin and fading
				float above = (f.y - c.y) * -down;
				float trail = (1.0 - smoothstep(0.015, 0.04, abs(f.x - c.x))) * step(0.0, above) * (1.0 - smoothstep(0.0, 0.45, above)) * step(0.45, fract(h * 3.0));
				bend += vec2(0.0015, 0.0) * trail;
			}
		}
		uv -= bend;
	}
	// Through a visor, bent a little towards its edges, where the glass curves away round the head
	if (u_postVisor.x > 0.0)
	{
		vec2 off = uv * 2.0 - vec2_splat(1.0);
		off *= off;
		uv = vec2_splat(0.5) + (uv - vec2_splat(0.5)) * (1.0 - 0.014 * dot(off * off, vec2_splat(1.0)) * u_postVisor.x);
	}
	vec2 fromMiddle = uv - vec2_splat(0.5);
	float edge = dot(fromMiddle, fromMiddle) * 2.0; // 0 in the middle, 1 in the corners

	// No colour fringe towards the edges any more
	vec3 color = u_postFlip.y > 0.5 ? Fxaa(uv) : texture2D(s_scene, uv).rgb;
	// Softened
	if (water > 0.0)
	{
		vec2 px = u_postTexel.xy * 1.6;
		vec3 around = texture2D(s_scene, uv + vec2(px.x, 0.0)).rgb + texture2D(s_scene, uv - vec2(px.x, 0.0)).rgb +
		             texture2D(s_scene, uv + vec2(0.0, px.y)).rgb + texture2D(s_scene, uv - vec2(0.0, px.y)).rgb;
		color = mix(color, around * 0.25, 0.45 * water);
	}
	// At the surface, neither under the water nor out of it
	if (u_waterline.w > 0.0)
	{
		vec2 lineNdc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
		vec4 lineMiddle = mul(u_aoInvProj, vec4(lineNdc, 0.5, 1.0));
		// Where the pixel's ray meets a plane just in front of the lens
		vec3 lineView = lineMiddle.xyz / lineMiddle.w;
		const float kNear = 0.12;
		vec3 lineAt = mul(u_airView, vec4(lineView * (kNear / max(abs(lineView.z), 1.0e-4)), 0.0)).xyz;
		float under = u_waterline.x + dot(u_waterline.yz, lineAt.xz) - lineAt.y;
		float below = smoothstep(-0.006, 0.006, under) * u_waterline.w;
		if (below > 0.0)
		{
			float lineDepth = texture2DLod(s_depth, uv, 0.0).r;
			vec4 lineThere = mul(u_aoInvProj, vec4(lineNdc, u_aoParams.w > 0.5 ? lineDepth * 2.0 - 1.0 : lineDepth, 1.0));
			float lineFar = abs(lineDepth - u_aoParams.z) < 1.0e-7 ? 1.0e6 : length(lineThere.xyz / lineThere.w);
			float lost = 1.0 - exp(-lineFar / max(u_waterlineColour.w * 0.45, 0.5));
			vec2 lineWobble = 0.0015 * vec2(sin(uv.y * 31.0 + u_postLens.w * 1.9), cos(uv.x * 27.0 + u_postLens.w * 1.5));
			vec3 seen = texture2D(s_scene, uv + lineWobble).rgb;
			float soakLine = max(u_waterlineColour.w * 0.45, 0.5);
			seen *= exp(-min(lineFar, 60.0) / soakLine * vec3(0.9, 0.35, 0.2));
			color = mix(color, mix(seen, u_waterlineColour.rgb, max(lost, 0.4)), below);
		}
		// The line itself, where the water stands against the lens
		color += u_waterlineColour.rgb * 1.5 * (1.0 - smoothstep(0.0, 0.004, abs(under))) * u_waterline.w;
	}
	// Darker where it is shut in
	if (u_aoParams.x > 0.0)
	{
		float open = texture2D(s_ao, uv).r;
		float setFor = u_postAdapt.y > 0.0 ? exp(texture2D(s_adapt, vec2_splat(0.5)).r) : u_postAdapt.x;
		float lit = dot(color, vec3(0.2126, 0.7152, 0.0722)) / max(setFor, 1.0e-4);
		color *= mix(1.0, open, u_aoParams.x * (1.0 - 0.75 * smoothstep(1.5, 6.0, lit)));
	}
	color += texture2D(s_bloom, uv).rgb * u_postTone.z;
	// A drop's rim catching a little light, its middle clear
	color *= 1.0 + 0.04 * min(dropRim, 1.0);

	// The air thick with weather
	if (u_air.x > 0.0)
	{
		float depth = texture2DLod(s_depth, uv, 0.0).r;
		vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
		// Which way it lies, from any depth on the line
		vec4 middle = mul(u_aoInvProj, vec4(ndc, 0.5, 1.0));
		vec4 there = mul(u_aoInvProj, vec4(ndc, u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0));
		float far = abs(depth - u_aoParams.z) < 1.0e-7 ? 1.0e6 : length(there.xyz / there.w);
		vec3 way = normalize(mul(u_airView, vec4(normalize(middle.xyz / middle.w), 0.0)).xyz);
		// From as far out as it begins
		float from = min(u_airAt.w, far);
		float step = max(min(far, u_air.y + from) - from, 0.0) / 8.0;
		// Started a different way into the first step each pixel
		float t = from + step * fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
		float through = 1.0;
		for (int i = 0; i < 8; ++i)
		{
			vec3 p = way * t;
			vec3 q = (u_airAt.xyz + p) * vec3(0.06, 0.12, 0.06);
			float n = AirNoise(q) * 0.65 + AirNoise(q * 2.3 + vec3(7.1, 3.3, 1.7)) * 0.35;
			float high = max(p.y + u_air.z, 0.0);
			through *= exp(-u_air.x * (0.08 + 2.4 * smoothstep(0.42, 0.75, n)) * exp(-high / 9.0) * step);
			t += step;
		}
		color = color * through + u_airColour.rgb * (1.0 - through);
	}

	// The cloud deck
	if (u_cloud.z > 0.0)
	{
		vec3 cloudless = color;
		float depth = texture2DLod(s_depth, uv, 0.0).r;
		vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
		vec4 middle = mul(u_aoInvProj, vec4(ndc, 0.5, 1.0));
		vec4 there = mul(u_aoInvProj, vec4(ndc, u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0));
		float far = abs(depth - u_aoParams.z) < 1.0e-7 ? 1.0e6 : length(there.xyz / there.w);
		vec3 way = normalize(mul(u_airView, vec4(normalize(middle.xyz / middle.w), 0.0)).xyz);
		vec3 eye = u_cloudAt.xyz;
		float enter = 0.0;
		float leave = 0.0;
		if (abs(way.y) > 1.0e-4)
		{
			float a = (u_cloud.x - eye.y) / way.y;
			float b = (u_cloud.y - eye.y) / way.y;
			enter = max(min(a, b), 0.0);
			leave = min(max(a, b), min(far, 800000.0));
		}
		else if (eye.y > u_cloud.x && eye.y < u_cloud.y)
		{
			leave = min(far, 30000.0);
		}
		// Looking near level at a deck too far off to reach
		bool sky = far > 1.0e5;
		// How much of the far cloud is a sheet of it along the horizon
		float filled = smoothstep(0.45, 0.85, u_cloud.z);
		// The world curving away
		float curve = 1.0;
		if (sky && u_cloudRing.w > 1.0)
		{
			if (eye.y < u_cloud.x)
			{
				curve = smoothstep(-0.004, 0.0, way.y);
			}
			else if (eye.y > u_cloud.y)
			{
				float deckDip = sqrt(2.0 * (eye.y - u_cloud.y) / u_cloudRing.w);
				curve = smoothstep(deckDip * 0.85, deckDip * 1.1, -way.y);
			}
		}
		// Its shadows on the world under it past the land drawn round the site, seen from over it
		if (sky && eye.y > u_cloud.y && way.y < -1.0e-4)
		{
			float toGround = (u_cloudAmbient.w - eye.y) / way.y;
			float shade = DeckShade(eye + way * toGround, u_cloudSun.xyz, u_cloud, u_cloudLight.w);
			color *= 1.0 - 0.6 * (1.0 - shade) * (1.0 - smoothstep(100000.0, 300000.0, toGround));
		}
		if (sky && leave <= enter && (eye.y < u_cloud.x || (eye.y > u_cloud.y && way.y < 1.0e-4)))
		{
			vec3 farCloud = u_cloudAmbient.rgb * 0.6 + u_cloudLight.rgb * u_cloudSun.w * (0.2 + 0.25 * max(u_cloudSun.y, 0.0));
			color = mix(color, farCloud, u_cloud.z * filled * (u_aoFog.y >= 1.0 ? 0.0 : 1.0));
		}
		if (leave > enter)
		{
			// No more than fourteen kilometres of it marched
			float whole = leave;
			leave = min(leave, enter + 14000.0);
			float steps = eye.y > u_cloud.y ? 16.0 : 24.0;
			float step = min((leave - enter) / mix(steps, 10.0, smoothstep(4000.0, 30000.0, enter)), 300.0);
			float detail = 1.0 - smoothstep(150.0, 560.0, step);
			float t = enter + step * fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
			float through = 1.0;
			vec3 gathered = vec3_splat(0.0);
			float towardSun = dot(way, u_cloudSun.xyz);
			float lining = 0.55 + 1.6 * pow(max(towardSun, 0.0), 6.0) + 0.25 * towardSun;
			for (int i = 0; i < 48; ++i)
			{
				if (t >= leave)
				{
					break;
				}
				vec3 p = eye + way * t;
				float d = CloudDensity(p, detail) * (1.0 - clamp((t - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0));
				if (d > 0.002)
				{
					// The sun through what of it lies towards the sun, from this point
					float shade = CloudDensity(p + u_cloudSun.xyz * 90.0, 0.0) + 0.8 * CloudDensity(p + u_cloudSun.xyz * 300.0, 0.0);
					float sunlit = exp(-shade * u_cloud.w * 170.0);
					float powder = 1.0 - 0.55 * exp(-d * u_cloud.w * 900.0);
					float high = clamp((p.y - u_cloud.x) / max(u_cloud.y - u_cloud.x, 1.0), 0.0, 1.0);
					vec3 lit = u_cloudLight.rgb * u_cloudSun.w * sunlit * lining * powder * 0.95 + u_cloudAmbient.rgb * (0.3 + 0.5 * high);
					// Lightning in it
					if (u_cloudAt.w > 0.0)
					{
						vec2 flat = p.xz - eye.xz;
						float toward = pow(0.5 + 0.5 * cos(atan2(flat.x, -flat.y) - u_cloudRing.z), 2.0);
						lit += vec3(0.8, 0.85, 1.0) * u_cloudAt.w * (0.5 + 0.9 * (1.0 - high)) * mix(0.4, 1.0, toward) * 2.2;
					}
					float keep = exp(-d * u_cloud.w * step);
					gathered += through * (1.0 - keep) * lit;
					through *= keep;
					if (through < 0.02)
					{
						break;
					}
				}
				t += step;
			}
			// Far off, lost in the haze of the air between
			float hazeFrom = eye.y > u_cloud.y ? 60000.0 : 18000.0;
			float haze = smoothstep(hazeFrom, hazeFrom * 4.0, length(way.xz) * enter);
			vec3 farCloud = u_cloudAmbient.rgb * 0.6 + u_cloudLight.rgb * u_cloudSun.w * (0.2 + 0.25 * max(u_cloudSun.y, 0.0)) + vec3(0.8, 0.85, 1.0) * u_cloudAt.w * 0.6;
			// What lies past the part marched
			float rest = whole - leave;
			// No more of it than there is cloud to fill it
			float restKeep = 1.0 - filled * (1.0 - exp(-max(u_cloud.z - 0.2, 0.05) * 0.35 * u_cloud.w * rest));
			// In the light the march found in it, where it found any
			vec3 found = (1.0 - through) > 0.05 ? gathered / (1.0 - through) : farCloud;
			vec3 marched = color * through * restKeep + gathered + mix(found, farCloud, 0.3) * through * (1.0 - restKeep);
			color = mix(marched, mix(color, farCloud, u_cloud.z * filled), haze);
			float fogged = clamp((enter - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0);
			color = mix(color, cloudless, fogged);
		}
		color = mix(cloudless, color, curve * u_cloudRing.x * (u_stormOn.x > 0.5 ? texture2DLod(s_storm, uv, 0.0).a : 1.0));
	}

	// The air burning round a craft going in, seen out of its windows
	if (u_postFire.x > 0.0)
	{
		float depth = texture2DLod(s_depth, uv, 0.0).r;
		vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
		vec4 there = mul(u_aoInvProj, vec4(ndc, u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0));
		float far = abs(depth - u_aoParams.z) < 1.0e-7 ? 1.0e6 : length(there.xyz / there.w);
		float outside = smoothstep(4.5, 9.0, far);
		vec2 d = (uv - u_postFire.zw) * vec2(u_postTexel.z / max(u_postTexel.w, 1.0), 1.0);
		float r = length(d);
		vec2 around = d / max(r, 1.0e-4);
		float t = u_postLens.w;
		// A boiling glow over the whole view
		float boil = AirNoise(vec3(d * 2.2, t * 0.8)) * 0.6 + AirNoise(vec3(d * 5.1 + vec2(4.1, 1.3), t * 1.6)) * 0.4;
		float flow = AirNoise(vec3(around * 1.6 + vec2(3.0, 5.0), r * 2.6 - t * 2.2));
		// The flow fades out straight ahead, where which way round has no meaning
		float streak = AirNoise(vec3(around * 7.0 + vec2(1.0, 2.0), r * 1.3 - t * 4.5));
		float tongue = smoothstep(0.32, 0.78, boil * 0.5 + mix(boil, flow * 0.6 + streak * 0.4, smoothstep(0.0, 0.2, r)) * 0.6);
		float edge = smoothstep(0.05, 0.7, r);
		float low = u_postFlip.x > 0.5 ? 1.0 - uv.y : uv.y;
		float under = mix(0.45, 1.0, smoothstep(0.1, 1.0, low));
		float glow = u_postFire.x * (0.16 + 0.84 * tongue) * mix(0.6, 1.0, edge) * under * (0.9 + 0.1 * sin(t * 27.0 + boil * 6.0));
		vec3 fire = mix(vec3(0.9, 0.16, 0.05), vec3(1.0, 0.4, 0.07), smoothstep(0.1, 0.5, glow));
		fire = mix(fire, vec3(1.0, 0.85, 0.55), smoothstep(0.8, 1.0, glow));
		float cover = clamp(glow * 1.5, 0.0, 0.9);
		// As bright as the eye is set for the light
		float setFor = u_postAdapt.y > 0.0 ? exp(texture2D(s_adapt, vec2_splat(0.5)).r) : u_postAdapt.x;
		color = mix(color, fire * setFor * (4.0 + 10.0 * glow), cover * outside);
	}

	// A soft lens flare off the sun
	if (u_postSun.z > 0.5 && u_postSun.w > 0.0 && all(greaterThan(u_postSun.xy, vec2_splat(-0.05))) && all(lessThan(u_postSun.xy, vec2_splat(1.05))))
	{
		float setFor = u_postAdapt.y > 0.0 ? exp(texture2D(s_adapt, vec2_splat(0.5)).r) : u_postAdapt.x;
		vec2 tap = u_postTexel.xy * 3.0;
		float seen = 0.0;
		for (int i = 0; i < 5; ++i)
		{
			vec2 offset = i == 0 ? vec2_splat(0.0) : vec2(i == 1 ? tap.x : i == 2 ? -tap.x : 0.0, i == 3 ? tap.y : i == 4 ? -tap.y : 0.0);
			vec3 there = texture2DLod(s_scene, clamp(u_postSun.xy + offset, vec2_splat(0.0), vec2_splat(1.0)), 0.0).rgb;
			seen += smoothstep(1.8, 4.0, dot(there, vec3(0.2126, 0.7152, 0.0722)) / max(setFor, 1.0e-4)) * 0.2;
		}
		// Only as much of it as comes through the cloud between
		if (u_cloud.z > 0.0)
		{
			vec3 sunWay = normalize(u_cloudSun.xyz);
			vec3 from = u_cloudAt.xyz;
			if (abs(sunWay.y) > 1.0e-3)
			{
				float a = (u_cloud.x - from.y) / sunWay.y;
				float b = (u_cloud.y - from.y) / sunWay.y;
				float enterSun = max(min(a, b), 0.0);
				float leaveSun = min(max(a, b), enterSun + 20000.0);
				float stepSun = max(leaveSun - enterSun, 0.0) / 10.0;
				float thick = 0.0;
				for (int s = 0; s < 10; ++s)
				{
					thick += CloudDensity(from + sunWay * (enterSun + stepSun * (float(s) + 0.5)), 0.0) * stepSun;
				}
				seen *= exp(-thick * u_cloud.w);
			}
		}
		float aspect = u_postTexel.z / max(u_postTexel.w, 1.0);
		vec2 axis = vec2_splat(0.5) - u_postSun.xy;
		vec3 flare = vec3_splat(0.0);
		for (int k = 0; k < 4; ++k)
		{
			float fk = float(k);
			float along = k == 0 ? 0.55 : k == 1 ? 1.0 : k == 2 ? 1.35 : 1.8;
			float radius = k == 0 ? 0.035 : k == 1 ? 0.07 : k == 2 ? 0.025 : 0.11;
			vec3 tint = k == 0 ? vec3(1.0, 0.8, 0.55) : k == 1 ? vec3(0.55, 0.75, 1.0) : k == 2 ? vec3(0.9, 0.6, 1.0) : vec3(0.5, 0.9, 0.7);
			vec2 apart = (uv - (u_postSun.xy + axis * along)) * vec2(aspect, 1.0);
			flare += tint * smoothstep(radius, radius * 0.55, length(apart)) * (k == 3 ? 0.35 : 0.6) / (1.0 + fk * 0.2);
		}
		color += flare * seen * u_postSun.w * setFor * 1.5;
	}

	if (u_postAdapt.y > 0.0)
	{
		float adapted = exp(texture2D(s_adapt, vec2_splat(0.5)).r);
		color *= clamp(pow(u_postAdapt.x / max(adapted, 1.0e-4), u_postAdapt.y), u_postAdapt.z, u_postAdapt.w);
	}

	// Exposure, the Narkowicz approximation of the ACES curve, gamma, and contrast about middle grey
	color *= max(u_postTone.x, 0.0);
	color = clamp((color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14), 0.0, 1.0);
	color = pow(color, vec3_splat(1.0 / 2.2));
	color = clamp((color - vec3_splat(0.5)) * max(u_postTone.y, 0.0) + vec3_splat(0.5), 0.0, 1.0);

	// The grade
	float fear = clamp(u_postMood.x, 0.0, 1.0);
	float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
	color = mix(vec3_splat(luma), color, max(u_postTone.w * (1.0 - 0.4 * fear), 0.0));
	color += vec3(-0.018, 0.006, 0.03) * u_postMood.y * (1.0 - smoothstep(0.0, 0.45, luma));
	color += vec3(0.03, 0.012, -0.02) * u_postMood.z * smoothstep(0.5, 1.0, luma);

	// The edges, darker
	float pulse = 0.5 + 0.5 * sin(u_postLens.w * 7.2);
	float vignette = u_postLens.x + fear * (0.35 + 0.2 * pulse);
	color *= 1.0 - clamp(edge, 0.0, 1.0) * clamp(vignette, 0.0, 0.95);
	color += vec3(0.045, 0.0, 0.0) * fear * clamp(edge * 1.5 - 0.4, 0.0, 1.0);

	// Through the visor
	if (u_postVisor.x > 0.0)
	{
		float wide = u_postTexel.z / max(u_postTexel.w, 1.0);
		float up = u_postFlip.x > 0.5 ? uv.y : 1.0 - uv.y;
		vec2 q = vec2(uv.x * 2.0 - 1.0, up * 2.0 - 1.0) - u_postVisorMove.xy;
		// How near the rim
		vec2 far = abs(q) / vec2(1.0, q.y > 0.0 ? 0.985 + 0.02 * (1.0 - q.x * q.x) : 1.0);
		float square = mix(4.2, 8.0, smoothstep(-0.35, 0.35, q.y));
		float near = pow(pow(far.x, square) + pow(far.y, square), 1.0 / square) * u_postVisorMove.w;
		vec3 round = texture2D(s_bloom, uv).rgb * 2.0 + (u_postAdapt.y > 0.0 ? vec3_splat(exp(texture2D(s_adapt, vec2_splat(0.5)).r)) : vec3_splat(u_postAdapt.x));
		vec3 lit = pow(clamp(round * max(u_postTone.x, 0.0), 0.0, 1.0), vec3_splat(1.0 / 2.2));
		float slant = near * near * near;
		color *= mix(vec3_splat(1.0), u_postVisorTint.rgb, min(u_postVisorTint.w * (0.85 + 0.55 * slant), 1.0));
		// What is bright there, and what is bright on the other side of the view, as the glass has it
		vec3 bright = texture2D(s_bloom, uv).rgb * max(u_postTone.x, 0.0);
		vec3 back = texture2D(s_bloom, vec2(1.0 - uv.x, uv.y)).rgb * max(u_postTone.x, 0.0);
		bright = bright / (vec3_splat(1.0) + bright);
		back = back / (vec3_splat(1.0) + back);
		vec2 g = vec2(q.x * wide, q.y);
		// Worked out only where there is light enough behind them to show them at all
		BRANCH if (u_postVisorMove.z > 0.0 && max(bright.r, max(bright.g, bright.b)) > 0.012)
		{
			vec2 g1 = vec2(g.x * 0.94 + g.y * 0.34, g.y * 0.94 - g.x * 0.34);
			vec2 g2 = vec2(g.x * 0.5 - g.y * 0.87, g.y * 0.5 + g.x * 0.87);
			float hairs = smoothstep(0.8, 0.96, AirNoise(vec3(g1.x * 2.1, g1.y * 210.0, 4.7))) * smoothstep(0.5, 0.72, AirNoise(vec3(g1 * 3.1, 8.2))) +
			              smoothstep(0.84, 0.97, AirNoise(vec3(g2.x * 2.6, g2.y * 190.0, 1.9))) * smoothstep(0.56, 0.75, AirNoise(vec3(g2 * 2.7, 2.6)));
			float dust = smoothstep(0.82, 0.97, AirNoise(vec3(g * 105.0, 6.1))) * smoothstep(0.35, 0.8, AirNoise(vec3(g * 5.0, 3.3)));
			float smear = smoothstep(0.45, 0.95, AirNoise(vec3(g1 * vec2(1.3, 4.2), 7.7))) * (0.6 + 0.4 * AirNoise(vec3(g1 * vec2(7.0, 60.0), 5.5)));
			color += bright * (hairs * 0.2 + dust * 0.16 + smear * 0.07) * (0.35 + 0.65 * slant) * u_postVisorMove.z;
		}
		color += back * 0.1 * slant * (1.0 - clamp(color, 0.0, 1.0));
		if (u_postVisor.y > 0.0)
		{
			vec2 p = g * 0.5 + vec2(0.5 * wide, 0.5);
			vec2 bent = p * 17.0 + vec2(AirNoise(vec3(p * 6.0, 3.1)), AirNoise(vec3(p * 6.0, 9.4))) * 3.0;
			float needles = 1.0 - abs(AirNoise(vec3(bent * vec2(1.0, 2.6), 1.3)) * 2.0 - 1.0);
			float across = 1.0 - abs(AirNoise(vec3(bent * vec2(2.9, 1.2) + vec2_splat(7.0), 5.2)) * 2.0 - 1.0);
			float grains = AirNoise(vec3(p * 160.0, 2.2));
			float feathers = max(pow(needles, 3.0), pow(across, 3.0));
			// Thick and all but white at the rim, then only the feathers' tips
			float grown = near - (1.12 - u_postVisor.y * 0.5) + (feathers - 0.5) * 0.3 + (grains - 0.5) * 0.1;
			float cover = smoothstep(0.0, 0.16, grown);
			vec3 ice = (lit * 1.25 + vec3_splat(0.05)) * vec3(0.88, 0.96, 1.0) * (0.6 + 0.35 * feathers + 0.25 * grains);
			color = mix(color, clamp(ice, 0.0, 1.0), cover * 0.82);
		}
		if (u_postVisor.z > 0.0)
		{
			float patches = AirNoise(vec3(g * 1.2 + vec2_splat(1.2), u_postLens.w * 0.05));
			float mist = smoothstep(0.35, 1.15, near * 0.75 + (0.5 - up) * 0.5 + patches * 0.35) * u_postVisor.z;
			color = mix(color, clamp(lit * 0.95 + vec3_splat(0.03), 0.0, 1.0), mist * 0.8);
		}
		// The helmet round it, out of focus
		float from = near - 1.0;
		// Its shade on the glass just inside it
		color *= 1.0 - 0.28 * smoothstep(-0.13, -0.01, from) * u_postVisor.x;
		BRANCH if (from > -0.022)
		{
			vec3 beside = texture2DLod(s_bloom, vec2_splat(0.5) + (uv - vec2_splat(0.5)) * 0.86, 0.0).rgb * max(u_postTone.x, 0.0);
			beside = pow(beside / (vec3_splat(1.0) + beside), vec3_splat(1.0 / 2.2));
			// The seal a rounded bead between the glass and the padding
			float over = smoothstep(-0.022, 0.004, from) * u_postVisor.x;
			float pad = AirNoise(vec3(g * 9.0, 2.4)) * 0.5 + AirNoise(vec3(g * 34.0, 5.8)) * 0.5;
			float bead = clamp((from + 0.012) / 0.05, 0.0, 1.0);
			float behind = smoothstep(0.034, 0.056, from);
			vec3 shone = lit * 0.45 + beside * 0.55;
			vec3 seal = vec3(0.012, 0.013, 0.014) + shone * (0.05 + 0.2 * exp(-pow((bead - 0.3) / 0.2, 2.0)));
			vec3 lining = vec3(0.02, 0.021, 0.023) + shone * (0.05 + 0.09 * pad) * smoothstep(0.05, 0.1, from) * (1.0 - 0.6 * smoothstep(0.12, 0.4, from));
			vec3 helmet = mix(seal, lining, behind) * (0.75 + 0.35 * clamp(-q.y, -1.0, 1.0));
			color = mix(color, helmet, over);
		}
	}

	// A red flash
	color = mix(color, vec3(0.55, 0.02, 0.02) * (0.4 + 0.6 * edge), clamp(u_postMood.w, 0.0, 1.0) * (0.35 + 0.4 * edge));

	// Grain, more in the dark than the light, different every frame
	float grain = Hash(uv * u_postTexel.zw + vec2_splat(fract(u_postLens.w * 13.37) * 311.0)) - 0.5;
	color += vec3_splat(grain * u_postLens.y * (1.0 - 0.6 * luma));

	// The dither that stops smooth dark gradients banding
	float dither = fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
	color += vec3_splat((dither - 0.5) / 255.0);
	gl_FragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
