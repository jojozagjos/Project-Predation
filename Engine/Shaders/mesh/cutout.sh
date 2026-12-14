// Whether a point of a plant's card is not there: where its picture is not -- and less of it the nearer the card is to edge on, by
// the way the card itself faces (not its normal, which a crown or a tuft bends), so no card shows as a hard thin line. And ground cover
// thinning out with distance (vs_mesh, Material::cover): its tufts going from it in a fine scatter of pixels by how far each is gone
// (its colour's alpha) -- not sinking into the ground, which is seen as growing. The same for its depth, drawn first, and its picture.
bool CutAway(float alpha, vec3 at, vec3 eye, float kind, float there, vec2 pixel)
{
	vec3 cardFacing = normalize(cross(dFdx(at), dFdy(at)));
	float sideOn = 1.0 - smoothstep(0.08, 0.32, abs(dot(cardFacing, normalize(eye - at))));
	return alpha < 0.5 + 0.4 * sideOn || (kind > 1.5 && fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))) >= there);
}
