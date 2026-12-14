$input v_worldPos, v_normal, v_texcoord0, v_color0, v_organic, v_localPos, v_localNormal

#include <bgfx_shader.sh>

SAMPLER2D(s_baseColor, 0);
uniform vec4 u_materialParams; // w = Material::cutout, as fs_mesh has it
uniform vec4 u_cameraPosition;

#include "cutout.sh"

// The depth of plants' cards before any of them is shaded, as fs_mesh_depth has everything else's: leaves lie many deep, and shaded
// one over another each was lit and then covered up.
void main()
{
	if (CutAway(texture2D(s_baseColor, v_texcoord0).a, v_worldPos, u_cameraPosition.xyz, u_materialParams.w, v_color0.a, gl_FragCoord.xy))
	{
		discard;
	}
	gl_FragColor = vec4_splat(0.0);
}
