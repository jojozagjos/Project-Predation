$input v_texcoord0

#include <bgfx_shader.sh>
#include "storm.sh"
#include "beams.sh"

// Only the lamps' light in the air, with no weather to be seen
void main()
{
	vec4 seen = StormSmall(floor(v_texcoord0 * max(floor((u_postTexel.zw + vec2_splat(1.0)) * 0.5), vec2_splat(1.0))));
	// Each of sixteen neighbours its own sixteenth, which the smoothing brings to one
	vec2 cell = mod(floor(gl_FragCoord.xy), vec2_splat(4.0));
	vec2 fine = mod(cell, vec2_splat(2.0));
	vec2 broad = floor(cell * 0.5);
	float jitter = (4.0 * (2.0 * abs(fine.x - fine.y) + fine.y) + 2.0 * abs(broad.x - broad.y) + broad.y + 0.5) / 16.0;
	gl_FragColor = vec4(BeamsAlong(seen.xyz, seen.w, jitter), 1.0);
}
