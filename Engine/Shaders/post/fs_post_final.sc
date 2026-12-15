$input v_texcoord0

#include <bgfx_shader.sh>
#define AIR_NOISE_TEXTURE 5
#include "post/cloud_deck.sh"

SAMPLER2D(s_scene, 0);
SAMPLER2D(s_bloom, 1);
SAMPLER2D(s_adapt, 2); // the brightness the eye has adapted to, as its logarithm (fs_post_adapt)
SAMPLER2D(s_ao, 3);    // how open each point is (fs_post_ao, smoothed): 1 open, 0 shut in
uniform vec4 u_postTexel; // zw = the screen, in pixels
uniform vec4 u_postTone;  // x = exposure, y = contrast, z = how much glow, w = saturation
uniform vec4 u_postLens;  // x = vignette, y = grain, z = water on the lens (0 to 1), w = seconds
uniform vec4 u_postMood;  // x = fear, 0 to 1; y = cold in the shadows; z = warmth in the highlights; w = a red flash
uniform vec4 u_postAdapt; // x = the brightness the picture is set for, y = how far the eye adapts away from it (0 none), z, w = how
                          // much darker and brighter that can make it at most
uniform vec4 u_aoParams; // x = how much the shut-in parts are darkened (0: none)
uniform vec4 u_postSun;  // xy = where the sun is in the picture (as its texture runs), z = 1 when it is ahead, w = how much it flares
SAMPLER2D(s_depth, 4);    // the scene's depth, for the air thick with weather to be drawn through
uniform vec4 u_postFire;     // x = how hard the air burns round the craft (0: none), zw = where it flies, as the texture runs
uniform vec4 u_postFlip;  // x = 1 when the picture's first row is its bottom; y = 1 to smooth its edges (FXAA)
uniform vec4 u_postVisor;     // through a helmet's visor: x = how dark its rim is (0: no helmet on), y = frost on it, z = breath misting it
uniform vec4 u_postVisorTint; // rgb = the glass's colour, w = how much of it there is
uniform vec4 u_postVisorMove; // xy = how far the helmet has shifted across the view, lagging behind the head; z = how worn its glass is, w = one over how wide its opening is
uniform mat4 u_aoInvProj; // the picture's projection, back
uniform mat4 u_airView;
uniform vec4 u_aoFog;     // x = where the fog starts, y = where it is all fog (metres from the eye): as the scene's
uniform vec4 u_waterline;       // at the surface of water: x the surface over the eye, yz its slope (x, z), w 1 to draw its line
uniform vec4 u_waterlineColour; // rgb the murk below the line, w how far one sees in it   // the view's turn, undone: the view's directions into the world's
uniform vec4 u_air;       // x = how thick the air is with weather at the thickest, a share of the light taken each metre (0: clear);
                          // y = how far out it is drawn, metres; z = how high the eye is over the ground
uniform vec4 u_airColour; // rgb = its colour, lit
uniform vec4 u_airAt;     // xyz = where the eye is in its clouds (where it is, less how far they have rolled); w = how far out it begins
uniform vec4 u_cloud;        // the cloud deck: x = its underside, y = its top (heights), z = how much of the sky it covers (0: none), w = how thick
uniform vec4 u_cloudSun;     // xyz = the way towards the sun, w = its strength
uniform vec4 u_cloudLight;   // rgb = the sun's colour, w = how far the clouds have drifted (metres)
uniform vec4 u_cloudAmbient; // rgb = the sky's light in them, w = the height of the ground under them
uniform vec4 u_cloudAt;      // xyz = where the eye is
uniform vec4 u_cloudRing;    // z = which way lightning's bolt is, w = the world's radius (metres; 0 not known)

// The picture's edges smoothed (FXAA, the quick kind): where its brightness steps from one pixel to the next, the step blended along
// the way the edge runs -- so a far pole, a tree, the line of a roof against the sky is not a stair of pixels crawling as the view
// moves (you, 2026-11-17: the game looked noisy far away -- nothing smoothed its edges at all).
float FxaaLuma(vec3 c)
{
	c = c / (vec3_splat(1.0) + c); // (judged as it will be seen, not in the scene's own range: a lamp's glare is not an edge)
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

// The cloud deck's density at a point of the world (cloud_deck.sh), as this deck is.
float CloudDensity(vec3 w, float detail)
{
	return DeckDensity(w, detail, u_cloud, u_cloudLight.w);
}

float Hash(vec2 p)
{
	return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

// The picture, finished: everything the scene wrote was light, in linear units; this is where it
// becomes an image. Glow added, exposed, through the filmic curve, encoded, graded cold in the dark
// and warm in the light, darkened at the edges, and grained like film -- and, with something close,
// the edges close in and drain of colour in time with a pulse.
void main()
{
	vec2 uv = v_texcoord0;
	// Under water (u_air.w), the picture as seen through it: wavering a little, slowly, the way the water moves in front of the eye.
	float water = clamp(u_air.w, 0.0, 1.0);
	if (water > 0.0)
	{
		float t = u_postLens.w;
		uv += water * 0.0011 * vec2(sin(uv.y * 31.0 + t * 1.9) + 0.5 * sin(uv.y * 77.0 - t * 2.7),
		                            cos(uv.x * 27.0 + t * 1.5) + 0.5 * cos(uv.x * 61.0 + t * 2.3));
	}
	// Water on the lens (u_postLens.z): drops, each bending what is behind it, sliding down at their own pace with a thin trail over
	// them -- coming up out of water it streams with it, running off over a few seconds; in rain, a few (you, 2026-11-22: more wet).
	float dropRim = 0.0;
	if (u_postLens.z > 0.001)
	{
		float wet = u_postLens.z;
		float aspect = u_postTexel.y / max(u_postTexel.x, 1.0e-6);
		float down = u_postFlip.x > 0.5 ? 1.0 : -1.0; // (which way down runs in the picture)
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
				// Its trail, above it, thin and fading.
				float above = (f.y - c.y) * -down;
				float trail = (1.0 - smoothstep(0.015, 0.04, abs(f.x - c.x))) * step(0.0, above) * (1.0 - smoothstep(0.0, 0.45, above)) * step(0.45, fract(h * 3.0));
				bend += vec2(0.0015, 0.0) * trail;
			}
		}
		uv -= bend;
	}
	// (Through a visor, bent a little towards its edges, where the glass curves away round the head.)
	if (u_postVisor.x > 0.0)
	{
		vec2 off = uv * 2.0 - vec2_splat(1.0);
		off *= off;
		uv = vec2_splat(0.5) + (uv - vec2_splat(0.5)) * (1.0 - 0.014 * dot(off * off, vec2_splat(1.0)) * u_postVisor.x);
	}
	vec2 fromMiddle = uv - vec2_splat(0.5);
	float edge = dot(fromMiddle, fromMiddle) * 2.0; // 0 in the middle, 1 in the corners

	// (No colour fringe towards the edges any more: it drew things there with red and violet edges.)
	vec3 color = u_postFlip.y > 0.5 ? Fxaa(uv) : texture2D(s_scene, uv).rgb;
	// (And softened: nothing is quite sharp through water.)
	if (water > 0.0)
	{
		vec2 px = u_postTexel.xy * 1.6;
		vec3 around = texture2D(s_scene, uv + vec2(px.x, 0.0)).rgb + texture2D(s_scene, uv - vec2(px.x, 0.0)).rgb +
		             texture2D(s_scene, uv + vec2(0.0, px.y)).rgb + texture2D(s_scene, uv - vec2(0.0, px.y)).rgb;
		color = mix(color, around * 0.25, 0.45 * water);
	}
	// At the surface, neither under the water nor out of it: the water's line across the picture -- where the surface, there at the
	// eye and sloping as it does, cuts the lens -- and below it the picture as from under the water:
	// murky, lost in the water's colour with the distance, wavering, a bright edge along the line itself. A wave going by the eye
	// washes up across the view and down again, not the whole picture flipping under and back (you, 2026-11-17).
	if (u_waterline.w > 0.0)
	{
		vec2 lineNdc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
		vec4 lineMiddle = mul(u_aoInvProj, vec4(lineNdc, 0.5, 1.0));
		// (Where the pixel's ray meets a plane just in front of the lens -- across the lens, not along the ray, or the line
		// came out bowed.)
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
			// (Its colours lost with the distance through the water, its red first and then its green, as from wholly under it -- drawn as
			// in air, and only a quarter lost in the murk, the floor showed through the water half under it as clear as through the air:
			// you, 2026-11-30; FIX 836.)
			float soakLine = max(u_waterlineColour.w * 0.45, 0.5);
			seen *= exp(-min(lineFar, 60.0) / soakLine * vec3(0.9, 0.35, 0.2));
			color = mix(color, mix(seen, u_waterlineColour.rgb, max(lost, 0.4)), below);
		}
		// (The line itself, where the water stands against the lens: a thin brighter edge.)
		color += u_waterlineColour.rgb * 1.5 * (1.0 - smoothstep(0.0, 0.004, abs(under))) * u_waterline.w;
	}
	// Darker where it is shut in -- a corner, under a crate, at a boot -- for the light that comes from all round, not the
	// sun or a lamp straight on it: so less of it the brighter the point is against what the eye is set for.
	if (u_aoParams.x > 0.0)
	{
		float open = texture2D(s_ao, uv).r;
		float setFor = u_postAdapt.y > 0.0 ? exp(texture2D(s_adapt, vec2_splat(0.5)).r) : u_postAdapt.x;
		float lit = dot(color, vec3(0.2126, 0.7152, 0.0722)) / max(setFor, 1.0e-4);
		color *= mix(1.0, open, u_aoParams.x * (1.0 - 0.75 * smoothstep(1.5, 6.0, lit)));
	}
	color += texture2D(s_bloom, uv).rgb * u_postTone.z;
	// (A drop's rim catching a little light, its middle clear.)
	color *= 1.0 + 0.04 * min(dropRim, 1.0);

	// The air thick with weather -- a sandstorm's dust, a blizzard's snow -- in clouds of it, thick and thin, rolling past
	// with the wind: gone through from the eye out to what the picture shows there (or as far as it is drawn), a few
	// steps of it, each taking its share of the light and giving the air's own colour in its place. Thickest low down.
	if (u_air.x > 0.0)
	{
		float depth = texture2DLod(s_depth, uv, 0.0).r;
		vec2 ndc = vec2(uv.x * 2.0 - 1.0, u_postFlip.x > 0.5 ? uv.y * 2.0 - 1.0 : 1.0 - uv.y * 2.0);
		// Which way it lies, from any depth on the line; how far, from the depth there (nothing drawn: as far as it goes).
		vec4 middle = mul(u_aoInvProj, vec4(ndc, 0.5, 1.0));
		vec4 there = mul(u_aoInvProj, vec4(ndc, u_aoParams.w > 0.5 ? depth * 2.0 - 1.0 : depth, 1.0));
		float far = abs(depth - u_aoParams.z) < 1.0e-7 ? 1.0e6 : length(there.xyz / there.w);
		vec3 way = normalize(mul(u_airView, vec4(normalize(middle.xyz / middle.w), 0.0)).xyz);
		// (From as far out as it begins -- from a cabin, past its walls: the storm seen through its windows, not in the cabin.)
		float from = min(u_airAt.w, far);
		float step = max(min(far, u_air.y + from) - from, 0.0) / 8.0;
		// (Started a different way into the first step each pixel, so the steps do not show as bands.)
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

	// The cloud deck: from the eye along the picture's line through the slab of sky it fills, as far as the picture shows (the
	// sky: as far as it goes), in steps -- each where there is cloud taking its share of the light and giving its own, lit by the
	// sun through what of the cloud lies towards it, brighter towards the sun (its silver lining), and by the sky. From the ground
	// a sky of it; from above, a sea of it over the land; going down, through it.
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
			// (Out to well past where the shuttle comes in from: forty-odd kilometres off and thirty up, the deck is further than sixty
			// away along the line down to it, and it came on all at once partway down. And on out to the horizon from up there: stopped
			// at a hundred and fifty, there was a band of bare land between the clouds and the horizon -- you, 2026-12-07.)
			leave = min(max(a, b), min(far, 800000.0));
		}
		else if (eye.y > u_cloud.x && eye.y < u_cloud.y)
		{
			leave = min(far, 30000.0);
		}
		// Looking near level at a deck too far off to reach -- under it towards the horizon, or over it the same way -- all of it far
		// cloud, as the distant part of what is reached is (a bright band of clear sky along the horizon otherwise) -- and, under it, any
		// sky seen level or below level past the edge of the ground and the sea (a bright line along the horizon otherwise).
		bool sky = far > 1.0e5;
		// How much of the far cloud is a sheet of it along the horizon: an overcast all of it, a few fair-weather clouds none, lost in the
		// same haze as the horizon behind them (a pale bar across the sky with a hard edge under it otherwise).
		float filled = smoothstep(0.45, 0.85, u_cloud.z);
		// The world curving away: from under the deck, nothing of it looking down past the level -- the ground there, and past the
		// edge of the land the world going on round to its horizon (the globe), or the sky over that; from over it, nothing looking
		// further out than where the deck itself curves away under the horizon. Faded out over the last of it, not cut. (Painted the
		// far deck's colour, everything seen past the land's edge up to the level was a pale band along the whole horizon, the edge of
		// the map -- you, 2026-12-06.)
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
		// Its shadows on the world under it past the land drawn round the site (the globe: fs_mesh shades the land itself), seen from
		// over it -- dark patches beside each cloud over the land, as from an aircraft. (None: high over the deck the clouds stood on
		// the land like paint.)
		if (sky && eye.y > u_cloud.y && way.y < -1.0e-4)
		{
			float toGround = (u_cloudAmbient.w - eye.y) / way.y;
			float shade = DeckShade(eye + way * toGround, u_cloudSun.xyz, u_cloud, u_cloudLight.w);
			color *= 1.0 - 0.6 * (1.0 - shade) * (1.0 - smoothstep(100000.0, 300000.0, toGround));
		}
		if (sky && leave <= enter && (eye.y < u_cloud.x || (eye.y > u_cloud.y && way.y < 1.0e-4)))
		{
			vec3 farCloud = u_cloudAmbient.rgb * 0.6 + u_cloudLight.rgb * u_cloudSun.w * (0.2 + 0.25 * max(u_cloudSun.y, 0.0));
			// (Lost in the fog as the part marched is, past where the fog ends: beyond reach, all of it -- left as it was, it was a
			// pale line along the horizon over the far deck that had been fogged away just above it -- you, 2026-12-06.)
			color = mix(color, farCloud, u_cloud.z * filled * (u_aoFog.y >= 1.0 ? 0.0 : 1.0));
		}
		if (leave > enter)
		{
			// (No more than fourteen kilometres of it marched -- each step then under six hundred metres, about the size of a billow, and
			// the finest of them left out where the steps are long: past that, as much cloud as there is on average. Marched all the
			// way, the far deck came out speckled, each pixel's few samples landing in and out of billows a kilometre apart.)
			float whole = leave;
			leave = min(leave, enter + 14000.0);
			// (Never steps longer than three hundred metres -- a deck seen far off towards the horizon: at two dozen, each half a
			// kilometre, the far clouds came out as blobs striped with where the steps fell -- and as many more of them as that takes,
			// changing smoothly with how far there is to go: a jump from one count of steps to another drew a line across the sky
			// where it fell -- you, 2026-11-17.)
			// (Fewer of them through a deck a long way off, each pixel a good deal of it: from high over it, two dozen steps at every
			// pixel of a screen full of the deck to the horizon took the picture under sixty a second.)
			// (And fewer from over it, looking down: the way through it short, a hundred metres a step is finer than its billows.)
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
				// (Lost in the fog by how far off it is, each step of it: from in the deck looking level, fourteen kilometres of thin cloud
				// all counted were a white wall along the horizon -- you, 2026-12-06.)
				float d = CloudDensity(p, detail) * (1.0 - clamp((t - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0));
				if (d > 0.002)
				{
					// The sun through what of it lies towards the sun, from this point; the sky's light more at the top.
					// (The sun had a third of the sky's weight in it, and came through hardly any of it: every cloud the same dull slate
					// from above, its tops no brighter in the sun than its sides out of it.)
					float shade = CloudDensity(p + u_cloudSun.xyz * 90.0, 0.0) + 0.8 * CloudDensity(p + u_cloudSun.xyz * 300.0, 0.0);
					float sunlit = exp(-shade * u_cloud.w * 170.0);
					float powder = 1.0 - 0.55 * exp(-d * u_cloud.w * 900.0);
					float high = clamp((p.y - u_cloud.x) / max(u_cloud.y - u_cloud.x, 1.0), 0.0, 1.0);
					vec3 lit = u_cloudLight.rgb * u_cloudSun.w * sunlit * lining * powder * 0.95 + u_cloudAmbient.rgb * (0.3 + 0.5 * high);
					// Lightning in it: lit from inside, through the whole of it, the deeper parts and those towards the strike most.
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
			// Far off, lost in the haze of the air between -- into the grey of more cloud, as much of the sky as it covers, not into the
			// clear sky behind it: from under a storm's deck that left a bright line along the whole horizon.
			// (By how far off it is along the ground, not along the line to it: from high over the deck, looking down through
			// a few kilometres of air to clouds thirty kilometres below, they were lost in a grey wash -- you, 2026-12-07.)
			// (And from over the deck, through the thin air up there, much further: from high up the deck near by was a white wash.)
			float hazeFrom = eye.y > u_cloud.y ? 60000.0 : 18000.0;
			float haze = smoothstep(hazeFrom, hazeFrom * 4.0, length(way.xz) * enter);
			vec3 farCloud = u_cloudAmbient.rgb * 0.6 + u_cloudLight.rgb * u_cloudSun.w * (0.2 + 0.25 * max(u_cloudSun.y, 0.0)) + vec3(0.8, 0.85, 1.0) * u_cloudAt.w * 0.6;
			// What lies past the part marched: as much cloud as covers the sky on average, in its average light.
			float rest = whole - leave;
			// (No more of it than there is cloud to fill it: along the level of a few fair-weather clouds it is mostly clear air.)
			float restKeep = 1.0 - filled * (1.0 - exp(-max(u_cloud.z - 0.2, 0.05) * 0.35 * u_cloud.w * rest));
			// (In the light the march found in it, where it found any: a far fill brighter than the billows before it was a hard line
			// across the deck where the one met the other.)
			vec3 found = (1.0 - through) > 0.05 ? gathered / (1.0 - through) : farCloud;
			vec3 marched = color * through * restKeep + gathered + mix(found, farCloud, 0.3) * through * (1.0 - restKeep);
			color = mix(marched, mix(color, farCloud, u_cloud.z * filled), haze);
			// And lost in the fog with the distance, as the land under it is: through a downpour's murk the far deck was still dark
			// behind trees fogged pale, their outlines cut out against it (you, 2026-11-22: far away it looks pixelated).
			float fogged = clamp((enter - u_aoFog.x) / max(u_aoFog.y - u_aoFog.x, 1.0), 0.0, 1.0) * (u_aoFog.y >= 1.0 ? 1.0 : 0.0);
			color = mix(color, cloudless, fogged);
		}
		color = mix(cloudless, color, curve);
	}

	// The air burning round a craft going in, seen out of its windows: tongues of it streaming out from the way it flies, torn back
	// along the flow and flickering, thin straight ahead (the shock seen face on) and thickest round the edges and under it, deep
	// red where it is thin, orange, and near white where hottest -- the world seen clear between them, never a hole and never a
	// ring. (Pink where it was thin, and as much of it between the tongues as in them, it was the whole sky gone magenta.) Only past
	// what is close round the eye (the cabin is not on fire).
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
		// A boiling glow over the whole view -- its noise worked in the picture itself, so nothing converges anywhere -- with broad
		// tongues carried out from where it flies (from which way round, as a direction, and how far out: no seam round it).
		float boil = AirNoise(vec3(d * 2.2, t * 0.8)) * 0.6 + AirNoise(vec3(d * 5.1 + vec2(4.1, 1.3), t * 1.6)) * 0.4;
		float flow = AirNoise(vec3(around * 1.6 + vec2(3.0, 5.0), r * 2.6 - t * 2.2));
		// (The flow fades out straight ahead, where which way round has no meaning: a pinch there otherwise.)
		float streak = AirNoise(vec3(around * 7.0 + vec2(1.0, 2.0), r * 1.3 - t * 4.5));
		float tongue = smoothstep(0.32, 0.78, boil * 0.5 + mix(boil, flow * 0.6 + streak * 0.4, smoothstep(0.0, 0.2, r)) * 0.6);
		float edge = smoothstep(0.05, 0.7, r);
		float low = u_postFlip.x > 0.5 ? 1.0 - uv.y : uv.y;
		float under = mix(0.45, 1.0, smoothstep(0.1, 1.0, low));
		float glow = u_postFire.x * (0.16 + 0.84 * tongue) * mix(0.6, 1.0, edge) * under * (0.9 + 0.1 * sin(t * 27.0 + boil * 6.0));
		vec3 fire = mix(vec3(0.9, 0.16, 0.05), vec3(1.0, 0.4, 0.07), smoothstep(0.1, 0.5, glow));
		fire = mix(fire, vec3(1.0, 0.85, 0.55), smoothstep(0.8, 1.0, glow));
		float cover = clamp(glow * 1.5, 0.0, 0.9);
		// As bright as the eye is set for the light: it is the brightest thing there is, whatever the world beyond is doing.
		float setFor = u_postAdapt.y > 0.0 ? exp(texture2D(s_adapt, vec2_splat(0.5)).r) : u_postAdapt.x;
		color = mix(color, fire * setFor * (4.0 + 10.0 * glow), cover * outside);
	}

	// A soft lens flare off the sun: a few faint ghosts of it along the line from it through the middle of the picture, as
	// much as the sun itself shows -- the picture there as bright as a sun is (a wall, a hill or a cloud in front of it: none).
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
		// And only as much of it as comes through the cloud between: the deck is drawn over the picture here, after the sun was, so
		// the picture alone said the sun was out behind a sky full of cloud -- and threw its ghosts across it.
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

	// The eye, adapted to what it is looking at: brought partway towards the brightness the picture is set for -- only
	// partway, so a dark room is still dark once the eyes are used to it, and a lit field still bright.
	if (u_postAdapt.y > 0.0)
	{
		float adapted = exp(texture2D(s_adapt, vec2_splat(0.5)).r);
		color *= clamp(pow(u_postAdapt.x / max(adapted, 1.0e-4), u_postAdapt.y), u_postAdapt.z, u_postAdapt.w);
	}

	// Exposure, the Narkowicz approximation of the ACES curve, gamma, and contrast about middle grey.
	color *= max(u_postTone.x, 0.0);
	color = clamp((color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14), 0.0, 1.0);
	color = pow(color, vec3_splat(1.0 / 2.2));
	color = clamp((color - vec3_splat(0.5)) * max(u_postTone.y, 0.0) + vec3_splat(0.5), 0.0, 1.0);

	// The grade.
	float fear = clamp(u_postMood.x, 0.0, 1.0);
	float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
	color = mix(vec3_splat(luma), color, max(u_postTone.w * (1.0 - 0.4 * fear), 0.0));
	color += vec3(-0.018, 0.006, 0.03) * u_postMood.y * (1.0 - smoothstep(0.0, 0.45, luma));
	color += vec3(0.03, 0.012, -0.02) * u_postMood.z * smoothstep(0.5, 1.0, luma);

	// The edges, darker; and closing in with fear, beating.
	float pulse = 0.5 + 0.5 * sin(u_postLens.w * 7.2);
	float vignette = u_postLens.x + fear * (0.35 + 0.2 * pulse);
	color *= 1.0 - clamp(edge, 0.0, 1.0) * clamp(vignette, 0.0, 0.95);
	color += vec3(0.045, 0.0, 0.0) * fear * clamp(edge * 1.5 - 0.4, 0.0, 1.0);

	// Through the visor (you, 2026-12-13: more realistic -- it was a dark round edge and a tint). The glass: its colour, deeper towards the
	// edge where it is looked through aslant; what light does on it -- hairline scratches, dust and a smear or two, seen only where
	// something bright is behind them; and the inside of it, the bright parts of the view faintly back to front. Round it the helmet: the
	// rubber its glass sits in and the dark padding past that, so near the eye they are only soft shapes, taking a little of the light
	// beside them, and shifting a little as the head turns. Frost grows in from the rim in feathers; breath mists it from below and at the
	// edges, clearing towards the middle. All of it lit as the picture round it is, so a dark room's is dark.
	if (u_postVisor.x > 0.0)
	{
		float wide = u_postTexel.z / max(u_postTexel.w, 1.0);
		float up = u_postFlip.x > 0.5 ? uv.y : 1.0 - uv.y;
		vec2 q = vec2(uv.x * 2.0 - 1.0, up * 2.0 - 1.0) - u_postVisorMove.xy;
		// (How near the rim: 1 at it. Wide and square across the brow, its lower corners drawn in round the cheeks, a little lower at the
		// nose than beside it.)
		vec2 far = abs(q) / vec2(1.0, q.y > 0.0 ? 0.985 + 0.02 * (1.0 - q.x * q.x) : 1.0);
		float square = mix(4.2, 8.0, smoothstep(-0.35, 0.35, q.y));
		float near = pow(pow(far.x, square) + pow(far.y, square), 1.0 / square) * u_postVisorMove.w;
		vec3 round = texture2D(s_bloom, uv).rgb * 2.0 + (u_postAdapt.y > 0.0 ? vec3_splat(exp(texture2D(s_adapt, vec2_splat(0.5)).r)) : vec3_splat(u_postAdapt.x));
		vec3 lit = pow(clamp(round * max(u_postTone.x, 0.0), 0.0, 1.0), vec3_splat(1.0 / 2.2));
		float slant = near * near * near;
		color *= mix(vec3_splat(1.0), u_postVisorTint.rgb, min(u_postVisorTint.w * (0.85 + 0.55 * slant), 1.0));
		// What is bright there, and what is bright on the other side of the view, as the glass has it: soft.
		vec3 bright = texture2D(s_bloom, uv).rgb * max(u_postTone.x, 0.0);
		vec3 back = texture2D(s_bloom, vec2(1.0 - uv.x, uv.y)).rgb * max(u_postTone.x, 0.0);
		bright = bright / (vec3_splat(1.0) + bright);
		back = back / (vec3_splat(1.0) + back);
		vec2 g = vec2(q.x * wide, q.y);
		// (Worked out only where there is light enough behind them to show them at all.)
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
			// (On the glass, so it goes with the helmet: laid on the picture, it stood still as the rim round it moved -- you, 2026-12-14.)
			vec2 p = g * 0.5 + vec2(0.5 * wide, 0.5);
			vec2 bent = p * 17.0 + vec2(AirNoise(vec3(p * 6.0, 3.1)), AirNoise(vec3(p * 6.0, 9.4))) * 3.0;
			float needles = 1.0 - abs(AirNoise(vec3(bent * vec2(1.0, 2.6), 1.3)) * 2.0 - 1.0);
			float across = 1.0 - abs(AirNoise(vec3(bent * vec2(2.9, 1.2) + vec2_splat(7.0), 5.2)) * 2.0 - 1.0);
			float grains = AirNoise(vec3(p * 160.0, 2.2));
			float feathers = max(pow(needles, 3.0), pow(across, 3.0));
			// (Thick and all but white at the rim, then only the feathers' tips.)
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
		// The helmet round it, out of focus: its rubber seal, a worn edge along it catching the light beside it, and the padding past it.
		float from = near - 1.0;
		// (Its shade on the glass just inside it.)
		color *= 1.0 - 0.28 * smoothstep(-0.13, -0.01, from) * u_postVisor.x;
		BRANCH if (from > -0.022)
		{
			vec3 beside = texture2DLod(s_bloom, vec2_splat(0.5) + (uv - vec2_splat(0.5)) * 0.86, 0.0).rgb * max(u_postTone.x, 0.0);
			beside = pow(beside / (vec3_splat(1.0) + beside), vec3_splat(1.0 / 2.2));
			// (The seal a rounded bead between the glass and the padding: lit along its top from the glass's side, dark in the crease behind it.)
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

	// A red flash -- the moment something takes hold -- strongest at the edges.
	color = mix(color, vec3(0.55, 0.02, 0.02) * (0.4 + 0.6 * edge), clamp(u_postMood.w, 0.0, 1.0) * (0.35 + 0.4 * edge));

	// Grain, more in the dark than the light, different every frame.
	float grain = Hash(uv * u_postTexel.zw + vec2_splat(fract(u_postLens.w * 13.37) * 311.0)) - 0.5;
	color += vec3_splat(grain * u_postLens.y * (1.0 - 0.6 * luma));

	// And the dither that stops smooth dark gradients banding.
	float dither = fract(52.9829189 * fract(0.06711056 * gl_FragCoord.x + 0.00583715 * gl_FragCoord.y));
	color += vec3_splat((dither - 0.5) / 255.0);
	gl_FragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
