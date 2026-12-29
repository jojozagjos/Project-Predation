// What stands far off in a system's sky (Environment::sight): a black hole, a pulsar, a burst star's shell, another galaxy, a cluster

uniform vec4 u_skySight[2]; // towards it, how big; which, how it is turned, a clock, its own number

// Across it from its middle, 1 at its edge
vec2 SightAcross(vec3 ray, vec3 to, float size, float turn)
{
	vec3 side = normalize(cross(to, vec3(0.13, 0.97, 0.21)));
	vec3 over = cross(side, to);
	vec3 at = ray / max(dot(ray, to), 0.05);
	vec2 flat_ = vec2(dot(at, side), dot(at, over)) / size;
	float c = cos(turn);
	float s = sin(turn);
	return vec2(flat_.x * c - flat_.y * s, flat_.x * s + flat_.y * c);
}

// The hot gas round a black hole, where the light goes through its disc. In radii of the hole
vec3 HoleDisc(vec3 at, vec3 way, vec3 pole, float clock, out float cover)
{
	float r = length(at);
	vec3 round_ = cross(pole, at / r);
	vec3 side = normalize(cross(pole, vec3(0.31, 0.2, 0.93)));
	float angle = atan2(dot(at, cross(pole, side)), dot(at, side)) - clock * 0.05;
	float streaks = SkyFine(vec3(r * 3.6, cos(angle) * 2.2, sin(angle) * 2.2), 5);
	float body = smoothstep(2.7, 3.3, r) * (1.0 - smoothstep(5.0, 9.0, r));
	cover = clamp(body * (0.35 + 1.3 * smoothstep(0.3, 0.7, streaks)), 0.0, 1.0);
	float heat = pow(3.0 / r, 1.6);
	vec3 colour = mix(vec3(1.0, 0.33, 0.1), vec3(1.0, 0.86, 0.68), clamp(heat, 0.0, 1.0));
	// The side coming this way far the brighter
	float speed = 0.62 / sqrt(max(r - 1.0, 0.5));
	float toward = 1.0 / max(1.0 + speed * dot(round_, way), 0.35);
	return colour * heat * (0.4 + 1.1 * streaks) * toward * toward * toward * 1.5;
}

// Light going by a black hole. `ray` comes out as where it came from
vec3 SightHole(inout vec3 ray, vec3 to, float size, float turn, float clock, inout float through)
{
	const float kReach = 18.0;
	float away = 2.6 / size;
	float middle = dot(to, ray) * away;
	vec3 nearest = ray * middle - to * away;
	float missed = length(nearest);
	if (missed >= kReach || middle <= 0.0)
	{
		return vec3_splat(0.0);
	}
	vec3 pole = normalize(cross(to, vec3(cos(turn), sin(turn), 0.3)) + to * 0.17);
	vec3 at = nearest - ray * sqrt(kReach * kReach - missed * missed);
	vec3 way = ray;
	vec3 turning = cross(at, way);
	float swing = dot(turning, turning);
	vec3 light = vec3_splat(0.0);
	float side = dot(at, pole);
	LOOP
	for (int i = 0; i < 90; ++i)
	{
		float r = length(at);
		if (r < 1.02 || (r > kReach && dot(at, way) > 0.0))
		{
			break;
		}
		float go = clamp(r * 0.11, 0.05, 1.4);
		way -= at * (1.5 * swing / (r * r * r * r * r)) * go;
		vec3 next = at + way * go;
		float nextSide = dot(next, pole);
		if (side * nextSide < 0.0)
		{
			vec3 hit = mix(at, next, side / (side - nextSide));
			float hitR = length(hit);
			if (hitR > 2.6 && hitR < 9.0)
			{
				float cover;
				vec3 glow = HoleDisc(hit, normalize(way), pole, clock, cover);
				light += glow * cover * through;
				through *= 1.0 - cover * 0.85;
			}
		}
		at = next;
		side = nextSide;
	}
	if (length(at) < 1.6)
	{
		through = 0.0;
	}
	ray = normalize(way);
	return light;
}

vec3 SightPulsar(vec3 ray, vec3 to, float size, float turn, float clock, float turned)
{
	vec2 q = SightAcross(ray, to, size, turn);
	float r = length(q);
	if (r > 3.0 || dot(ray, to) < 0.0)
	{
		return vec3_splat(0.0);
	}
	float point_ = max(turned / size, 0.012);
	vec3 light = vec3(0.75, 0.86, 1.0) * (exp(-r * r / (point_ * point_)) * 9.0 + exp(-r / 0.05) * 0.5);
	// Its two beams, swung round
	float spin = clock * 0.7;
	vec3 beam = normalize(vec3(sin(spin) * 0.55, 1.0, cos(spin) * 0.55));
	float along = dot(q, beam.xy) / dot(beam.xy, beam.xy);
	float off = length(q - beam.xy * along);
	float wide = 0.015 + 0.06 * abs(along);
	light += vec3(0.45, 0.62, 1.0) * exp(-off * off / (wide * wide)) * exp(-abs(along) * 2.2) * (0.35 + 0.35 * abs(beam.z)) * (1.0 - smoothstep(1.8, 2.8, r));
	// The gas it has thrown off, in rings about its middle
	vec2 ring = vec2(q.x, q.y * 2.6);
	float rr = length(ring);
	float gas = SkyFine(vec3(q * 3.0, u_skySight[1].w), 6);
	light += vec3(0.35, 0.5, 0.95) * (exp(-pow((rr - 0.55) / 0.09, 2.0)) + 0.6 * exp(-pow((rr - 0.95) / 0.14, 2.0))) * gas * 0.22;
	light += vec3(0.5, 0.35, 0.75) * exp(-r * r * 1.4) * smoothstep(0.35, 0.8, gas) * 0.07;
	return light;
}

vec3 SightShell(vec3 ray, vec3 to, float size, float turn, inout float through)
{
	vec2 q = SightAcross(ray, to, size, turn);
	q.y *= 1.18;
	float own = u_skySight[1].w;
	vec2 fold = vec2(SkyFine(vec3(q * 1.6, own), 3), SkyFine(vec3(q * 1.6, own + 4.3), 3)) - vec2_splat(0.48);
	float r = length(q + fold * 0.5);
	if (r > 1.7 || dot(ray, to) < 0.0)
	{
		return vec3_splat(0.0);
	}
	// Thin veils, seen through, gathered towards its rim and gone from parts of it
	float veil = pow(1.0 - abs(SkyFine(vec3(q * 2.6 + fold * 2.5, own + 1.7), 6) * 2.0 - 1.0), 9.0);
	float fine = pow(1.0 - abs(SkyFine(vec3(q * 6.0 + fold * 5.0, own + 5.9), 6) * 2.0 - 1.0), 7.0);
	float patchy = smoothstep(0.38, 0.68, SkyFine(vec3(q * 1.3, own + 8.1), 3));
	float body = smoothstep(0.1, 0.85, r) * (1.0 - smoothstep(0.8, 1.35, r));
	float rim = exp(-pow((r - 0.95) / 0.2, 2.0));
	float threads = veil * 0.8 + fine * 0.35;
	vec3 light = vec3(1.0, 0.42, 0.3) * threads * body * (0.15 + patchy);
	light += vec3(0.35, 0.72, 0.85) * rim * (threads * 0.8 + 0.05) * (0.1 + patchy);
	light += vec3(0.42, 0.36, 0.55) * (1.0 - smoothstep(0.2, 1.3, r)) * 0.05;
	return light * 0.3;
}

vec3 SightGalaxy(vec3 ray, vec3 to, float size, float turn, inout float through)
{
	vec2 q = SightAcross(ray, to, size, turn);
	vec2 disc = vec2(q.x, q.y * 2.4);
	float r = length(disc);
	if (r > 1.6 || dot(ray, to) < 0.0)
	{
		return vec3_splat(0.0);
	}
	float own = u_skySight[1].w;
	float angle = atan2(disc.y, disc.x);
	float ragged = SkyFine(vec3(disc * 4.0, own), 6);
	float arms = 0.5 + 0.5 * cos(2.0 * (angle - log(max(r, 0.02)) * 3.1) + (ragged - 0.5) * 3.0);
	float fade = exp(-r * 3.1) * (1.0 - smoothstep(1.0, 1.5, r));
	float lanes = smoothstep(0.45, 0.75, SkyFine(vec3(disc * 7.0, own + 3.3), 6)) * (1.0 - arms) * smoothstep(0.08, 0.3, r);
	float knots = smoothstep(0.62, 0.82, SkyFine(vec3(disc * 15.0, own + 6.1), 5)) * arms;
	vec3 light = vec3(0.6, 0.74, 1.0) * fade * (0.25 + 1.5 * arms * arms) * (0.5 + ragged);
	light += vec3(1.0, 0.45, 0.55) * knots * fade * 0.7;
	light *= 1.0 - 0.75 * lanes;
	light += vec3(1.0, 0.85, 0.62) * exp(-length(vec2(q.x, q.y * 1.35)) * 9.0) * 1.5;
	return light * 0.4;
}

vec3 SightCluster(vec3 ray, vec3 to, float size, float turned)
{
	float r = length(SightAcross(ray, to, size, 0.0));
	if (r > 3.0 || dot(ray, to) < 0.0)
	{
		return vec3_splat(0.0);
	}
	float crowd = 1.0 / (1.0 + r * r * 7.0) * (1.0 - smoothstep(1.6, 3.0, r));
	vec3 light = StarLayer(ray, turned, 520.0, crowd * 0.95, 7.0, 0.0) * 0.5;
	light += StarLayer(ray, turned, 240.0, crowd * 0.8, 9.0, 0.1) * 0.6;
	return light + vec3(1.0, 0.86, 0.66) * exp(-r * 3.6) * 0.12;
}

// Added over the stars. `ray` bent and `through` dimmed for what is behind
vec3 SkySight(inout vec3 ray, float turned, inout float through)
{
	float which = u_skySight[1].x;
	vec3 to = u_skySight[0].xyz;
	float size = u_skySight[0].w;
	float turn = u_skySight[1].y;
	if (which < 0.5)
	{
		return vec3_splat(0.0);
	}
	if (which < 1.5)
	{
		return SightHole(ray, to, size, turn, u_skySight[1].z, through);
	}
	if (which < 2.5)
	{
		return SightPulsar(ray, to, size, turn, u_skySight[1].z, turned);
	}
	if (which < 3.5)
	{
		return SightShell(ray, to, size, turn, through);
	}
	if (which < 4.5)
	{
		return SightGalaxy(ray, to, size, turn, through);
	}
	return SightCluster(ray, to, size, turned);
}
