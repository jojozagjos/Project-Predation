#pragma once

#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/Universe.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// The ship going from one place in a system to another
namespace Travel
{
// What drives her
struct Drive
{
    int tier = 0;
    float pace = 1.0f;
    Drive(int ofTier, float ofPace = 1.0f) : tier(ofTier), pace(ofPace) {}
};
// The pace of the campaign's ship
float Pace(const CampaignState& campaign);

// How hard the ship can push, in astronomical units a second, a second
float Acceleration(Drive drive);
// The most it goes at between worlds, in astronomical units a second
float Cruise(Drive drive);
// About how long a trip of `distance` astronomical units takes, from orbit to orbit
float Seconds(float distance, Drive drive);

inline constexpr double kOrbitSeconds = 960.0;
float OrbitRadius(const Body& body);
// Up off the ground into orbit of the body it stood on, its orbit begun now over the day side
void Lift(CampaignState& campaign);
// Out from the body's middle to the ship, and the way it is going round, at a moment
void OrbitFrame(const CampaignState& campaign, const StarSystem& system, int body, double clock, glm::vec3& out, glm::vec3& along);
// Sets the ship going round its orbit to be over `at` from wherever it is round it now
void MoveOver(CampaignState& campaign, const StarSystem& system, int body, const glm::vec3& at, Drive drive);
// How long until it is over where it is going
float SecondsToOver(const CampaignState& campaign);
// Where over the globe it is now on that way
glm::vec3 OverGlobe(const CampaignState& campaign, double clock);
// Setting out: on round the orbit and out onto its course, how long that takes
// Setting out: on round the orbit and out onto its course, how long that takes
float AlignSeconds(const CampaignState& campaign, const StarSystem& system);
// How far through that it is, 0 to 1
float AlignDone(const CampaignState& campaign, const StarSystem& system);
// Where it is from the middle of the world it is leaving, and the way it is going
glm::vec3 AlignOffset(const CampaignState& campaign, const StarSystem& system, double clock, glm::vec3* heading = nullptr);
// Near a body it pushes gently
float Gentleness(Drive drive);
// How fast it is going against what it is leaving or coming to (astronomical units a second)
float RelativeSpeed(const CampaignState& campaign, const StarSystem& system);
bool Burning(const CampaignState& campaign, const StarSystem& system);

// Where the ship is in its system now, in astronomical units from the star
glm::vec3 ShipPosition(const CampaignState& campaign, const StarSystem& system);

// Sets a course from wherever the ship is for `body`
bool SetCourse(CampaignState& campaign, const StarSystem& system, int body);

// One step of the ship under way, the campaign's clock already moved on by `dt`
bool Step(CampaignState& campaign, const StarSystem& system, float dt, Drive drive);
// How close to the star a course may go, in astronomical units, for a trip between these two places
float StarClearance(const StarSystem& system, const glm::vec3& from, const glm::vec3& to);
// The way the ship will go from where it is to where it is heading, flown ahead
std::vector<glm::vec3> Preview(const CampaignState& campaign, const StarSystem& system, Drive drive, int points);
// How long until it is in orbit where it is going, flown ahead the same way
float TimeLeft(const CampaignState& campaign, const StarSystem& system, Drive drive);

float InterstellarSeconds(float lightYears, Drive drive);
// The drive it takes to cross between the stars at all
inline constexpr int kCrossingTier = 1;
// How far one crossing can go at a drive tier, in light years
float CrossingRange(int tier);
float ChartRange(int sensorTier);
inline constexpr int kInstantTier = 4;
// Past this tier the drive is no faster within a system
inline constexpr int kFastestTier = 6;
bool SetSystemCourse(CampaignState& campaign, Universe& universe, uint64_t toSystem, Drive drive);
// Where the ship is in the galaxy, in light years
glm::vec3 GalaxyPosition(const CampaignState& campaign, Universe& universe);
// How far through a crossing it is, 0 to 1
float CrossingDone(const CampaignState& campaign);
// A crossing begins by leaving the system it is in
inline constexpr float kLeaveSeconds = 20.0f;
float LeavingDone(const CampaignState& campaign);
glm::vec3 LeavingOffset(const CampaignState& campaign);
// True on the step it arrives in the new system
bool StepInterstellar(CampaignState& campaign, Universe& universe);

} // namespace Travel

} // namespace pred
