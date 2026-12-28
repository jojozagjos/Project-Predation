#ifndef IN_AIR_SH
#define IN_AIR_SH

// What lies between the eye and the picture: the dark of corners, thick weather, the cloud deck

#define AIR_NOISE_TEXTURE 5
#include "post/cloud_deck.sh"

SAMPLER2D(s_adapt, 2);
SAMPLER2D(s_ao, 3);    // how open each point is (fs_post_ao, smoothed)
SAMPLER2D(s_depth, 4);
// Weather in the distance (fs_post_storm), a = what is seen through it
SAMPLER2D(s_storm, 6);
uniform vec4 u_stormOn;
uniform vec4 u_postAdapt;
uniform vec4 u_postFlip;  // y = how its edges are smoothed, z = 1 once this is in the picture, w = which way the dither is this frame
uniform vec4 u_aoParams;
uniform mat4 u_aoInvProj; // the picture's projection, back
uniform mat4 u_airView;
uniform vec4 u_aoFog;
uniform vec4 u_air;
uniform vec4 u_airColour; // rgb = its colour, lit
uniform vec4 u_airAt;     // xyz = where the eye is in its clouds
uniform vec4 u_cloud;        // the cloud deck
uniform vec4 u_cloudSun;
uniform vec4 u_cloudLight;
uniform vec4 u_cloudAmbient;
uniform vec4 u_cloudAt;
uniform vec4 u_cloudRing;

float CloudDensity(vec3 w, float detail)
{
	return DeckDensity(w, detail, u_cloud, u_cloudLight.w);
}

// `over`: how much of the pixel is something seen through, over what is shut in
vec3 InAir(vec2 uv, vec3 color, vec4 pixel, float over)
{
	// Darker where it is shut in
	if (u_aoParams.x > 0.0)
	{
		float open = mix(texture2D(s_ao, uv).r, 1.0, over);
		float setFor = u_postAdapt.y > 0.0 ? exp(texture2D(s_adapt, vec2_splat(0.5)).r) : u_postAdapt.x;
		float lit = dot(color, vec3(0.2126, 0.7152, 0.0722)) / max(setFor, 1.0e-4);
		color *= mix(1.0, open, u_aoParams.x * (1.0 - 0.75 * smoothstep(1.5, 6.0, lit)));
	}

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
		float t = from + step * fract(52.9829189 * fract(0.06711056 * pixel.x + 0.00583715 * pixel.y) + u_postFlip.w);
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
			float t = enter + step * fract(52.9829189 * fract(0.06711056 * pixel.x + 0.00583715 * pixel.y) + u_postFlip.w);
			float through = 1.0;
			vec3 gathered = vec3_splat(0.0);
			float towardSun = dot(way, u_cloudSun.xyz);
			float lining = 0.55 + 0.25 * towardSun;
			float ahead = 1.6 * pow(max(towardSun, 0.0), 6.0);
			// Close by the sun, the thin edges of it burn
			float rim = 3.5 * pow(max(towardSun, 0.0), 60.0) + 0.5 * pow(max(towardSun, 0.0), 14.0);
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
					// Straight through it, or scattered round inside it
					float sunlit = max(exp(-shade * u_cloud.w * 170.0), 0.55 * exp(-shade * u_cloud.w * 45.0));
					float powder = 1.0 - 0.55 * exp(-d * u_cloud.w * 900.0);
					float thin = exp(-shade * u_cloud.w * 420.0) * (1.0 - 0.7 * d);
					float high = clamp((p.y - u_cloud.x) / max(u_cloud.y - u_cloud.x, 1.0), 0.0, 1.0);
					vec3 lit = u_cloudLight.rgb * u_cloudSun.w * ((sunlit * lining + exp(-shade * u_cloud.w * 170.0) * ahead * 0.7) * powder * 0.95 + thin * rim) + u_cloudAmbient.rgb * (0.45 + 0.4 * high);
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
			// The sun behind it, spread through what is not too thick to let it
			float glow = (pow(max(through, 0.0001), 0.25) - through) * smoothstep(0.02, 0.3, through);
			gathered += u_cloudLight.rgb * u_cloudSun.w * glow * (2.2 * pow(max(towardSun, 0.0), 300.0) + 0.25 * pow(max(towardSun, 0.0), 40.0)) * (sky && eye.y < u_cloud.x ? 1.0 : 0.0);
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
		// Shafts of it down through the gaps, looking towards it from under them
		if (eye.y < u_cloud.x && u_cloudSun.y > 0.06 && u_cloud.z > 0.15)
		{
			float facing = pow(max(dot(way, u_cloudSun.xyz), 0.0), 3.0);
			if (facing > 0.02)
			{
				float reach = min(far, 3600.0);
				float hop = reach / 7.0;
				float at = hop * fract(52.9829189 * fract(0.06711056 * pixel.x + 0.00583715 * pixel.y) + u_postFlip.w);
				float lit = 0.0;
				for (int i = 0; i < 7; ++i)
				{
					vec3 p = eye + way * at;
					lit += p.y < u_cloud.x ? DeckShade(p, u_cloudSun.xyz, u_cloud, u_cloudLight.w) - 0.3 : 0.0;
					at += hop;
				}
				// None under a clear sky or a whole lid of it
				float broken = smoothstep(0.15, 0.4, u_cloud.z) * (1.0 - smoothstep(0.8, 0.97, u_cloud.z));
				// Brighter down a shaft and darker between two
				float share = clamp(lit / 4.9, 0.0, 1.0);
				float air = facing * broken * (1.0 - exp(-reach / 1600.0));
				color *= 1.0 - 0.3 * air * (1.0 - share);
				color += u_cloudLight.rgb * u_cloudSun.w * air * share * share * 0.34;
			}
		}
		color = mix(cloudless, color, curve * u_cloudRing.x * (u_stormOn.x > 0.5 ? texture2DLod(s_storm, uv, 0.0).a : 1.0));
	}
	return color;
}

#endif
