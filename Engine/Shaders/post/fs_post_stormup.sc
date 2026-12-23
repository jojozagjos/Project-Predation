$input v_texcoord0

#include <bgfx_shader.sh>
#include "storm.sh"

// The march brought up to the picture's size, never across an edge in it

SAMPLER2D(s_scene, 0);

void main()
{
	vec2 uv = v_texcoord0;
	vec2 small = max(floor((u_postTexel.zw + vec2_splat(1.0)) * 0.5), vec2_splat(1.0));
	float here = StormSeen(uv).w;
	vec2 at = uv * small - vec2_splat(0.5);
	vec2 corner = floor(at);
	vec2 f = at - corner;
	vec4 sum = vec4_splat(0.0);
	float weights = 0.0;
	float closest = 1.0e8;
	for (int i = 0; i < 4; ++i)
	{
		vec2 o = vec2(i == 1 || i == 3 ? 1.0 : 0.0, i > 1 ? 1.0 : 0.0);
		vec2 cell = clamp(corner + o, vec2_splat(0.0), small - vec2_splat(1.0));
		float there = StormSmall(cell).w;
		float near = mix(1.0 - f.x, f.x, o.x) * mix(1.0 - f.y, f.y, o.y) + 0.02;
		float apart = abs(there - here) / max(min(here, there), 1.0);
		float weight = near / (0.02 + apart);
		sum += texture2DLod(s_scene, (cell + vec2_splat(0.5)) / small, 0.0) * weight;
		weights += weight;
		closest = min(closest, apart);
	}
	// None of them as far off as this is: the likest a little further round
	if (closest > 0.3)
	{
		for (int i = 0; i < 12; ++i)
		{
			float turn = float(i) * 2.3999632;
			vec2 cell = clamp(floor(at + vec2_splat(0.5) + vec2(cos(turn), sin(turn)) * (1.6 + 0.35 * float(i))), vec2_splat(0.0), small - vec2_splat(1.0));
			float there = StormSmall(cell).w;
			float apart = abs(there - here) / max(min(here, there), 1.0);
			if (apart < closest)
			{
				closest = apart;
				sum = texture2DLod(s_scene, (cell + vec2_splat(0.5)) / small, 0.0);
				weights = 1.0;
			}
		}
	}
	gl_FragColor = sum / max(weights, 1.0e-6);
}
