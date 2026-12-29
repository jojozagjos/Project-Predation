#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace pred::PlanetLand
{
// How high the continents are there
float Continents(const glm::vec3& n, float seed);
float Shore(float oceanAmount);
// Ground there, by `margin` clear of the shore
// How much of the sun's disc another covers, both as angles on the sky and `apart` between their middles
float SunHidden(float sun, float other, float apart);
bool Land(const glm::vec3& n, float seed, float oceanAmount, float margin = 0.02f);

// The look's seed for a body's
float LookSeed(unsigned long long bodySeed);

// From latitude and longitude in degrees to the unit sphere, the pole up (the map's Globe)
glm::vec3 Globe(const glm::vec2& latLon);

// The nearest place to `latLon` that is ground
glm::vec2 Nearest(const glm::vec2& latLon, float seed, float oceanAmount, bool wantSea, float minLat = -80.0f, float maxLat = 80.0f,
                  float reach = 60.0f);

} // namespace pred::PlanetLand
