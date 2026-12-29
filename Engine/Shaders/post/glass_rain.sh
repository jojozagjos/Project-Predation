#ifndef GLASS_RAIN_SH
#define GLASS_RAIN_SH

// Rain on something clear: the panes (fs_mesh) and the visor (fs_post_final)

float RainHash(vec2 p)
{
	p = fract(p * vec2(0.1031, 0.1030));
	p += dot(p, p.yx + 33.33);
	return fract((p.x + p.y) * p.x);
}

// Beads of water in squares: xy where in one, z how much of one is here. `tail`: what each draws out behind it as it goes, in squares
vec3 GlassBeads(vec2 cell, float pixel, float many, float least, float most, float time, vec2 tail)
{
	float far = min(length(tail), 2.2);
	vec2 back = far > 1.0e-3 ? normalize(tail) : vec2(0.0, 1.0);
	int looks = far > 0.12 ? 5 : 1;
	float going = smoothstep(0.05, 0.6, far);
	vec3 water = vec3_splat(0.0);
	LOOP
	for (int i = 0; i < 5; ++i)
	{
		if (i >= looks)
		{
			break;
		}
		vec2 square = floor(cell - back * (far * float(i) * 0.25));
		vec2 id = mod(square, 512.0);
		// Each lands, grows and is gone again, another somewhere else after it
		float own = RainHash(id + vec2(17.0, 5.0));
		float turn = time * mix(0.09, 0.2, own) + own * 61.0;
		float age = fract(turn);
		// Without a sine, which goes to pieces on a site's large coordinates
		vec4 h = fract((id + mod(floor(turn), 97.0) * vec2(3.0, 7.0)).xyxy * vec4(0.1031, 0.1030, 0.0973, 0.1099));
		h += dot(h, h.wzxy + vec4_splat(33.33));
		h = fract((h.xxyz + h.yzzw) * h.zywx);
		float size = mix(least, most, h.z * h.z) * smoothstep(0.0, 0.05, age) * mix(0.75, 1.0, age) * (1.0 - smoothstep(0.9, 1.0, age));
		// Kept inside its square, a large one hanging lower and longer
		vec2 d = cell - square - vec2_splat(0.5) - (h.xy - 0.5) * (1.0 - 2.6 * size);
		float behind = clamp(dot(d, back), 0.0, far);
		d -= back * behind;
		float hang = h.z * h.z * 0.45 * (1.0 - going);
		d.y *= d.y > 0.0 ? 1.0 - hang * 0.8 : 1.0 - hang * 0.2;
		d.x *= 1.0 + hang * 0.3 + 0.25 * (h.x - 0.5) * (1.0 - going);
		// None of them quite round
		float round = atan2(d.y, d.x + 1.0e-5);
		d *= 1.0 + (0.09 * sin(round * 2.0 + h.x * 6.3) + 0.06 * sin(round * 3.0 + h.y * 6.3) + 0.03 * sin(round * 5.0 + h.z * 19.0)) * (1.0 - going);
		float drawn = behind / max(far, 1.0e-3);
		// Its head whole, a thin wet line behind it
		float trail = going * smoothstep(0.0, 0.2, drawn);
		float wide = size * (1.0 - 0.5 * trail - 0.4 * trail * drawn);
		float soft = clamp(pixel, wide * 0.12, 0.3);
		float here = (1.0 - smoothstep(wide - soft, wide + soft, length(d))) * step(1.0 - many, h.w) * step(0.004, size) * (1.0 - trail * (0.5 + 0.5 * drawn));
		water = here > water.z ? vec3(d / max(wide, 0.004), here) : water;
	}
	return water;
}

// In metres across it and up it: xy where in a drop, z how much of one is here. `slid`: how far the air and its own weight have
// carried what is on it, `slides`: metres a second
vec3 GlassRain(vec2 at, float rain, float time, vec2 slid, vec2 slides)
{
	float pixel = max(length(fwidth(at)), 1.0e-5);
	float going = smoothstep(0.01, 0.35, length(slides));
	// Their ways never quite straight
	vec2 bent = at + going * 0.004 * vec2(sin(at.y * 37.0) + 0.6 * sin(at.y * 83.0 + 1.3), sin(at.x * 41.0));
	vec2 tail = -slides * 0.06;
	// Beads standing on it, more of them the wetter it is; the larger the sooner carried off
	vec3 water = GlassBeads((bent - slid * 0.45) * 27.0 + vec2(3.7, 1.9), pixel * 27.0, rain * 0.5, 0.08, 0.2, time, tail * 0.45 * 27.0);
	water.z *= 0.8;
	// The finest between them
	vec3 fine = GlassBeads((bent - slid * 0.2) * 61.0 + vec2(5.1, 2.3), pixel * 61.0, rain * 0.62, 0.05, 0.2, time * 0.7, tail * 0.2 * 61.0);
	water = fine.z * 0.7 > water.z ? vec3(fine.xy, fine.z * 0.7) : water;
	vec3 large = GlassBeads((bent - slid) * 11.0, pixel * 11.0, rain * 0.6, 0.07, 0.2, time, tail * 11.0);
	water = large.z > water.z ? large : water;
	{
		vec3 more = GlassBeads((bent - slid * 0.72) * 19.0 + vec2(8.3, 4.1), pixel * 19.0, rain * 0.4, 0.06, 0.16, time, tail * 0.72 * 19.0);
		water = more.z * 0.9 > water.z ? vec3(more.xy, more.z * 0.9) : water;
	}
	// Runs down it, each line its own pace and only ever down
	float lane = floor(at.x * 9.0);
	float hl = fract(sin(lane * 91.7) * 43758.5453);
	if (hl > 0.6 && rain > 0.3 && going < 0.99)
	{
		float along = fract(hl * 5.0 - at.y * 0.8 - time * (0.08 + 0.2 * hl));
		float x = (fract(at.x * 9.0) - 0.5 - 0.1 * sin(at.y * 11.0 + hl * 40.0)) / 9.0;
		float r = 0.0045;
		// Its foot, and the wet line it leaves thinning up behind it
		float up = (1.0 - along) / 0.8;
		float wide = r * mix(1.0, 0.25, smoothstep(0.0, 0.03, up)) * (1.0 - smoothstep(0.05, 0.26, up));
		float shown = smoothstep(0.3, 0.6, rain) * (1.0 - going);
		float run = (1.0 - smoothstep(wide - pixel * 0.5, wide + pixel * 0.5, abs(x))) * step(0.0005, wide) * shown;
		float foot = 1.0 - smoothstep(r - pixel * 0.5, r + pixel * 0.5, length(vec2(x, up - r)));
		water = mix(water, vec3(clamp(x / r, -1.0, 1.0), 0.0, 1.0), run * 0.35);
		water = mix(water, vec3(vec2(x, up - r) / r, 1.0), foot * shown);
	}
	// Too far off to tell one bead from the next
	water.z *= 1.0 - smoothstep(0.006, 0.03, pixel);
	return water;
}

// A drop is a lens: what is past it all in small and upside down. Which way from it to look for what shows at `d` in it, of its reach
vec2 DropBend(vec2 d)
{
	return -d * (0.5 + 0.5 * min(dot(d, d), 1.0));
}

// What shows there, `sky` the light from over it: dark at the rim, where it is bent too far to get through, most of it at the top,
// the light gathered at its foot, and the sky mirrored in it
vec3 DropLook(vec3 seen, vec3 sky, vec2 d)
{
	float r = clamp(length(d), 0.001, 1.0);
	float high = d.y / r;
	float rim = smoothstep(0.55, 1.0, r);
	seen *= 1.0 - rim * rim * mix(0.3, 0.8, smoothstep(-0.8, 0.7, high));
	float foot = smoothstep(0.4, 0.8, r) * (1.0 - smoothstep(0.86, 1.0, r)) * smoothstep(0.35, 1.0, -high);
	seen += (sky * 0.45 + seen * 0.3) * foot;
	float glint = 1.0 - smoothstep(0.07, 0.17, length((d - vec2(-0.32, 0.46)) * vec2(0.85, 1.35)));
	return seen + sky * (0.85 * glint + 0.05);
}

#endif
