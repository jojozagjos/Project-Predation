// Whether a point of a plant's card is not there
bool CutAway(float alpha, vec3 at, vec3 eye, float kind, float there, vec2 pixel)
{
	vec3 cardFacing = normalize(cross(dFdx(at), dFdy(at)));
	float sideOn = 1.0 - smoothstep(0.08, 0.32, abs(dot(cardFacing, normalize(eye - at))));
	return alpha < 0.5 + 0.4 * sideOn || (kind > 1.5 && fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))) >= there);
}
