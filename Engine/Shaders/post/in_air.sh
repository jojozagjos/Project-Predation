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
uniform vec4 u_stormOn; // y = rain coming down in the distance, z = how full of weather or fog the sky is, w = how much of that is dust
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
uniform vec4 u_cloudRing;    // x = how much of it is drawn, y = how rough underneath, z = where the lightning is, w = the world's radius

float CloudDensity(vec3 w, float detail)
{
	return DeckDensity(w, detail, u_cloud, u_cloudLight.w);
}

// How far a storm's cloud hangs down at a place under it, 0 to 1, its finer lumps lost with distance
float HangingCloud(vec2 q, float fine)
{
	vec2 bend = vec2(AirNoise(vec3(q * 0.8, 11.3)), AirNoise(vec3(q * 0.8 + vec2_splat(4.4), 2.1))) - vec2_splat(0.5);
	q += bend * 0.95;
	float broad = AirNoise(vec3(q * 0.55, 3.1));
	float lumps = 1.0 - abs(AirNoise(vec3(q * 1.45 + vec2_splat(5.7), 7.9)) * 2.0 - 1.0);
	float small = 1.0 - abs(AirNoise(vec3(q * 3.6 + vec2_splat(1.3) + bend, 1.7)) * 2.0 - 1.0);
	float torn = AirNoise(vec3(q * 8.7 + vec2_splat(2.9), 5.3)) * 0.6 + AirNoise(vec3(q * 19.0 + vec2_splat(7.7), 9.1)) * 0.4;
	return broad * 0.42 + lumps * 0.28 + mix(0.5, small, fine) * 0.19 + mix(0.5, torn, fine * fine) * 0.11;
}

// The underside of a storm's cloud where a line of sight comes to it, as its light is multiplied: dark where it hangs thickest, each lump
// lit from the side the sky is brighter
vec3 UnderCloud(vec2 at, float away)
{
	vec2 q = (at + vec2(1.0, 0.35) * u_cloudLight.w);
	q = vec2(dot(q, vec2(0.9439, 0.3304)) * 0.0021, dot(q, vec2(-0.3304, 0.9439)) * 0.0016);
	float fine = 1.0 - smoothstep(5000.0, 16000.0, away);
	vec2 toLight = normalize(u_cloudSun.xz + vec2(0.35, 0.2));
	float hangs = HangingCloud(q, fine);
	float beside = HangingCloud(q + toLight * 0.13, fine);
	float side = clamp((hangs - beside) * 4.2, -1.0, 1.0);
	float thick = smoothstep(0.38, 0.72, hangs);
	vec3 lit = mix(vec3(1.32, 1.34, 1.33), vec3(0.26, 0.29, 0.325), thick);
	return lit * (1.0 + 0.42 * side);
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
		// From under it the fog on the ground is left behind on the way up to it
		bool below = eye.y < u_cloud.x;
		float upInFog = below ? min(1.0, u_aoFog.y * mix(0.24, 0.1, u_cloudRing.y) / max(way.y * max(enter, 1.0), 1.0)) : 1.0;
		float inFog = mix(1.0, upInFog, smoothstep(220.0, 800.0, u_aoFog.y));
		float rough = below ? u_cloudRing.y : 0.0;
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
			// The rolls under a storm, lost in the distance
			float farOut = smoothstep(5000.0, 19000.0, enter);
			vec3 relief = vec3_splat(1.0);
			if (rough > 0.001)
			{
				// Lumps are as tall as they are wide, so not drawn out towards the horizon as marks on a flat ceiling would be
				vec2 under = way.xz / (way.y * 0.8 + 0.2 + 0.12 * exp(-way.y * 12.0));
				relief = mix(relief, UnderCloud(eye.xz + under * (u_cloud.x - eye.y), enter) * mix(1.0, 0.82, smoothstep(0.2, 0.8, way.y)), rough * (1.0 - farOut));
			}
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
				float d = CloudDensity(p, detail) * (1.0 - clamp((t * inFog - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0));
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
						// From inside it, in some of its billows more than others
						float billow = smoothstep(0.35, 0.75, AirNoise(vec3(p.xz * 0.0013, u_cloudRing.z * 9.0)));
						lit += vec3(0.68, 0.78, 1.0) * u_cloudAt.w * (0.5 + 0.9 * (1.0 - high)) * mix(0.25, 1.0, toward) * (0.3 + 1.5 * billow);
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
			gathered *= relief;
			// Through any cloud the sun is no longer a disc
			if (sky)
			{
				color = min(color, vec3_splat(mix(1.2, 2000.0, through * through * through * through)));
			}
			// The sun behind it, spread through what is not too thick to let it
			float glow = (pow(max(through, 0.0001), 0.25) - through) * smoothstep(0.02, 0.3, through);
			gathered += u_cloudLight.rgb * u_cloudSun.w * glow * (2.2 * pow(max(towardSun, 0.0), 300.0) + 0.25 * pow(max(towardSun, 0.0), 40.0)) * (sky && eye.y < u_cloud.x ? 1.0 : 0.0);
			// Far off, lost in the haze of the air between
			float hazeFrom = eye.y > u_cloud.y ? 60000.0 : 18000.0;
			float haze = smoothstep(hazeFrom, hazeFrom * 4.0, length(way.xz) * enter);
			vec3 farCloud = u_cloudAmbient.rgb * 0.6 + u_cloudLight.rgb * u_cloudSun.w * (0.2 + 0.25 * max(u_cloudSun.y, 0.0)) + vec3(0.8, 0.85, 1.0) * u_cloudAt.w * 0.35;
			// What lies past the part marched
			float rest = whole - leave;
			// No more of it than there is cloud to fill it
			float restKeep = 1.0 - filled * (1.0 - exp(-max(u_cloud.z - 0.2, 0.05) * 0.35 * u_cloud.w * rest));
			// In the light the march found in it, where it found any
			vec3 found = (1.0 - through) > 0.05 ? gathered / (1.0 - through) : farCloud;
			vec3 marched = color * through * restKeep + gathered + mix(found, farCloud, 0.3) * through * (1.0 - restKeep);
			color = mix(marched, mix(color, farCloud, u_cloud.z * filled), haze);
			float fogged = clamp((enter * inFog - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0);
			color = mix(color, cloudless, fogged);
		}
		if (sky && rough > 0.001 && way.y > 0.0)
		{
			// Rain coming down far off: a few broad sheets of it hung from the cloud, darkest where they leave it and lost in the mist at the foot
			vec2 round = normalize(way.xz + vec2_splat(1.0e-5));
			// Barely leaning with the wind
			round += vec2(-round.y, round.x) * way.y * 0.16;
			float when = u_cloudLight.w * 0.00006;
			float sheets = smoothstep(0.4, 0.75, AirNoise(vec3(round * 2.3 + vec2_splat(31.0), when)) * 0.75 + AirNoise(vec3(round * 5.1 + vec2_splat(12.0), when * 2.0)) * 0.25);
			// Thicker and thinner across it, never in lines
			float across = 0.75 + 0.5 * AirNoise(vec3(round * 13.0 + vec2_splat(50.0), 4.4 + way.y * 3.0));
			// Each let down from its own height
			float top = 0.2 + 0.12 * AirNoise(vec3(round * 3.1 + vec2_splat(7.0), 1.9));
			float hung = smoothstep(0.0, 0.04, way.y) * (1.0 - 0.8 * u_stormOn.z) * (1.0 - smoothstep(top * 0.7, top * 1.5, way.y));
			color = mix(color, color * vec3(0.6, 0.63, 0.67), clamp(u_stormOn.y * sheets * across * hung, 0.0, 1.0));
			// Torn scraps of it lower down, going by faster
			float low = u_cloudAmbient.w + (u_cloud.x - u_cloudAmbient.w) * 0.55;
			if (eye.y < low && way.y > 0.03)
			{
				float to = (low - eye.y) / way.y;
				vec3 q = vec3((eye.x + way.x * to + u_cloudLight.w * 2.6) * 0.0031, 2.7, (eye.z + way.z * to + u_cloudLight.w * 0.91) * 0.0044);
				q.xz *= 0.62;
				q += (AirNoise(q * 1.9 + vec3(5.2, 0.7, 1.4)) - 0.5) * vec3(0.35, 0.0, 0.3);
				float scrap = AirNoise(q) * 0.46 + AirNoise(q * 2.6 + vec3(3.1, 1.9, 7.7)) * 0.27 + AirNoise(q * 6.7 + vec3(8.2, 4.1, 2.6)) * 0.17 + AirNoise(q * 15.0 + vec3(1.2, 6.1, 4.6)) * 0.1;
				float cover = smoothstep(0.5, 0.8, scrap) * rough * smoothstep(0.05, 0.28, way.y);
				cover *= 1.0 - clamp((to * inFog - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0);
				color = mix(color, u_cloudAmbient.rgb * 0.42 + vec3(0.8, 0.85, 1.0) * u_cloudAt.w * 0.35, cover * 0.8);
			}
		}
		// Shafts of it down through the gaps, looking towards it from under them
		if (eye.y < u_cloud.x && u_cloudSun.y > 0.06 && u_cloud.z > 0.15)
		{
			float facing = max(pow(max(dot(way, u_cloudSun.xyz), 0.0), 3.0) - 0.02, 0.0) * 1.02;
			if (facing > 0.0)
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
				color *= 1.0 - 0.14 * air * (1.0 - share);
				color += u_cloudLight.rgb * u_cloudSun.w * air * share * share * 0.12;
			}
		}
		color = mix(cloudless, color, curve * u_cloudRing.x * (u_stormOn.x > 0.5 ? texture2DLod(s_storm, uv, 0.0).a : 1.0));
	}

	// Fog, snow and dust up there are never one even sheet: banks of it going over, thicker and thinner
	BRANCH if (u_stormOn.z > 0.01)
	{
		float depth = texture2DLod(s_depth, uv, 0.0).r;
		if (abs(depth - u_aoParams.z) < 1.0e-7)
		{
			vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
			vec4 middle = mul(u_aoInvProj, vec4(ndc, 0.5, 1.0));
			vec3 way = normalize(mul(u_airView, vec4(normalize(middle.xyz / middle.w), 0.0)).xyz);
			if (way.y > 0.0)
			{
				float dust = u_stormOn.w;
				vec2 q = way.xz / (way.y + 0.22) * mix(1.5, 1.1, dust) + (u_cloudAt.xz + vec2(1.0, 0.35) * u_cloudLight.w * mix(1.0, 3.0, dust)) * 0.0045;
				vec2 bend = vec2(AirNoise(vec3(q * 0.7, 4.1)), AirNoise(vec3(q * 0.7 + vec2_splat(3.9), 8.3))) - vec2_splat(0.5);
				q += bend * 1.1;
				float banks = AirNoise(vec3(q, 2.4)) * 0.55 + AirNoise(vec3(q * 2.3 + vec2_splat(6.1), 5.2)) * 0.28 + AirNoise(vec3(q * 5.1 + vec2_splat(1.7), 9.6)) * 0.17;
				float lean = smoothstep(0.0, 0.3, way.y);
				float much = u_stormOn.z * lean;
				color *= 1.0 + (banks - 0.5) * mix(0.75, 1.15, dust) * much;
				// Dust the browner the higher, from the very colour the land is lost in
				color *= mix(vec3_splat(1.0), vec3(0.84, 0.76, 0.68), dust * u_stormOn.z * smoothstep(0.0, 0.7, way.y));
			}
		}
	}
	return color;
}

#endif
