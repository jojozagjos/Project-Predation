#pragma once

#include "Game/Mission/Briefing.h"
#include "Game/World/ScreenCanvas.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <string>
#include <vector>

namespace pred
{
struct SitePlan;

// What the briefing room's two screens draw while a briefing plays
namespace BriefingPicture
{
constexpr int kWide = 1056;
constexpr int kHigh = 364;

constexpr Rgb kBack{5, 9, 13};
constexpr Rgb kText{205, 226, 238};
constexpr Rgb kSoft{110, 150, 172};
constexpr Rgb kFaintLine{28, 44, 56};
constexpr Rgb kAccent{120, 195, 235};
constexpr Rgb kWarn{240, 170, 80};

// A planet, lit from one side
struct Globe
{
    glm::vec3 groundA{0.5f};
    glm::vec3 groundB{0.4f};
    glm::vec3 ocean{0.1f, 0.2f, 0.35f};
    float sea = 0.0f;
    float ice = 0.0f;
    float cloud = 0.0f;
    glm::vec3 cloudColour{0.95f};
    bool gas = false;
    bool air = true;
    float seed = 0.0f;
};

// One moment of it
struct Moment
{
    const BriefingFacts* facts = nullptr;
    const SitePlan* plan = nullptr;
    Globe globe;
    std::string planet;
    std::string site;
    std::string climate; // the world in a few words
    std::string hour;    // the hour at the site
    glm::vec2 latLon{0.0f};
    int hazard = 1;
    int pay = 0;
    std::vector<std::string> objective;
    std::vector<std::string> kit;
    // Where it is in the briefing
    std::string show;
    float since = 0.0f;
    float clock = 0.0f;
    bool finished = false;
};

// The strip along the top half's top (heading and clock), and how far along something is under the bottom half
void Frame(ScreenCanvas& canvas, bool left, const char* heading, const std::string& right, float progress);
void Centred(ScreenCanvas& canvas, const std::string& text, int y, Rgb colour, int scale);
void Draw(ScreenCanvas& canvas, bool left, const Moment& moment);
// Its parts along the foot of the bottom half, each to play it from: where one is (left, top, right, bottom)
glm::vec4 PartBox(int part, int count);
const char* PartName(const std::string& show);
void Parts(ScreenCanvas& canvas, const std::vector<std::string>& shows, int playing, int pointed);
// A slide coming in over the last one, `done` of the way across
void Wipe(ScreenCanvas& canvas, const ImageData& before, float done);
constexpr float kWipeSeconds = 0.45f;

} // namespace BriefingPicture
} // namespace pred
