#ifndef BEAMS_SH
#define BEAMS_SH

// The light of lamps on what hangs in the air (PostProcess::Beam)

uniform vec4 u_beamHow;    // x = how many, y = how thick the air is, z = how far the dust has drifted, w = how much of it is water
uniform vec4 u_beamEye;    // xyz = the eye, w = how far light goes in the water
uniform vec4 u_beams[40];  // five a lamp: place and reach; light and cos inside; way and cos outside; its room, low (w how big it is) and high

vec3 BeamsAlong(vec3 way, float end, float jitter)
{
	vec3 sum = vec3_splat(0.0);
	int count = int(u_beamHow.x + 0.5);
	LOOP
	for (int k = 0; k < 8; ++k)
	{
		if (k >= count)
		{
			break;
		}
		vec4 at = u_beams[k * 5];
		vec4 light = u_beams[k * 5 + 1];
		vec4 aim = u_beams[k * 5 + 2];
		vec4 low = u_beams[k * 5 + 3];
		vec3 high = u_beams[k * 5 + 4].xyz;
		// Where along the way it is within reach, and in its room
		vec3 from = u_beamEye.xyz - at.xyz;
		float middle = -dot(from, way);
		float past = dot(from, from) - middle * middle;
		float half_ = at.w * at.w - past;
		if (half_ <= 0.0)
		{
			continue;
		}
		half_ = sqrt(half_);
		vec3 over = vec3_splat(1.0) / (way + (step(vec3_splat(0.0), way) * 2.0 - vec3_splat(1.0)) * 1.0e-5);
		vec3 a = (low.xyz - u_beamEye.xyz) * over;
		vec3 b = (high - u_beamEye.xyz) * over;
		vec3 near = min(a, b);
		vec3 far = max(a, b);
		float t0 = max(max(middle - half_, 0.1), max(near.x, max(near.y, near.z)));
		float t1 = min(min(middle + half_, end), min(far.x, min(far.y, far.z)));
		if (t1 <= t0)
		{
			continue;
		}
		// Even steps of the angle seen from the lamp, so most fall close by it
		float away = sqrt(max(past, 0.02));
		float turn0 = atan((t0 - middle) / away);
		float turn1 = atan((t1 - middle) / away);
		float lit = 0.0;
		for (int i = 0; i < 6; ++i)
		{
			float t = middle + away * tan(mix(turn0, turn1, (float(i) + jitter) / 6.0));
			vec3 p = from + way * t;
			float d2 = max(dot(p, p), 1.0e-4);
			float d = sqrt(d2);
			float cone = clamp((dot(p, aim.xyz) / d - aim.w) / max(light.w - aim.w, 1.0e-3), 0.0, 1.0);
			if (cone > 0.0)
			{
				float window = 1.0 - min(d2 * d2 / (at.w * at.w * at.w * at.w), 1.0);
				vec3 q = (p + at.xyz) * 0.55 + vec3(u_beamHow.z, -u_beamHow.z * 0.35, u_beamHow.z * 0.6);
				float dust = 0.35 + 1.3 * AirNoise(q);
				float soaked = mix(1.0, exp(-(d + t) / max(u_beamEye.w, 0.8)), u_beamHow.w);
				// Forward the most
				float toward = 0.55 + 1.6 * pow(max(-dot(p, way) / d, 0.0), 5.0);
				lit += cone * cone * window * window * dust * soaked * toward * (d2 / max(d2, low.w * low.w));
			}
		}
		sum += light.rgb * (lit / 6.0 * (turn1 - turn0) / away);
	}
	return sum * u_beamHow.y * mix(vec3_splat(1.0), vec3(0.55, 0.85, 1.0), u_beamHow.w);
}

#endif
