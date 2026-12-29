#pragma once

#include "Game/Mission/SiteNames.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace pred
{
// A deployment's briefing, as the briefing room's screen plays it

// What is known about a site before anybody has been there
struct BriefingFacts
{
    SiteTitle title;
    SiteConditions conditions;
    bool mapGiven = true;
    std::string mission;
    std::string variant;
    std::vector<std::string> kit;
    int hazard = 1;
    std::string climate; // the world in a few words
    bool space = false;  // a station or a ship adrift: no world underfoot, and no weather
};

struct BriefingSegment
{
    std::string clip; // a phrase: the recording's name
    std::string text; // and what it says
    // Or something of the site's, said in its own words
    std::string say;
};

struct BriefingSlide
{
    std::string show; // what the screen shows while it plays
    float minSeconds = 3.0f;
    std::vector<BriefingSegment> line;
};

class BriefingScript
{
public:
    // The script from the file
    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);
    static BriefingScript Default();

    std::vector<BriefingSlide> slides;
    // Said for whether the site's map came with the order
    BriefingSegment mapGiven;
    BriefingSegment mapMissing;
    // Each mission kind's objective (by its template's id)
    std::map<std::string, BriefingSegment> objectives;
    float gap = 0.15f;            // between one recording and the next
    float secondsPerWord = 0.36f;
};

// Something said
struct Spoken
{
    std::string text;
    std::vector<std::string> clips;
};
Spoken Expand(const BriefingSegment& segment, const BriefingFacts& facts, const BriefingScript& script);
// A number as recordings
std::vector<std::string> NumberClips(int number);
// A word's recording
std::string WordClip(const std::string& word);

// The briefing laid out in time
struct BriefingTimeline
{
    struct Cue
    {
        float at = 0.0f;
        std::string clip;
    };
    struct Caption
    {
        float from = 0.0f;
        float to = 0.0f;
        std::string text;
    };
    struct Part
    {
        float from = 0.0f;
        float to = 0.0f;
        std::string show;
    };
    std::vector<Cue> cues;
    std::vector<Caption> captions;
    std::vector<Part> parts;
    float length = 0.0f;

    const Part* PartAt(float time) const;
    const Caption* CaptionAt(float time) const;
};
// `clipSeconds` says how long a recording is, or less than nought when there is none yet
BriefingTimeline BuildBriefing(const BriefingScript& script, const BriefingFacts& facts,
                               const std::function<float(const std::string&)>& clipSeconds);

} // namespace pred
