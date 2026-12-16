#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace pred
{
// What a site is called on its title card
struct SiteTitle
{
    std::string planet;
    std::string site;
    // The parts they are made of, for saying them word by word
    std::string catalogue;
    int catalogueNumber = 0;
    std::string numeral; // which planet of its star, as a Roman numeral
    std::string qualifier;
    std::string kind;
    int siteNumber = 0;
    std::string region;
};

// A Roman numeral's value
int NumeralValue(const std::string& numeral);

// The parts of a campaign's own names, for saying them word by word
SiteTitle TitleFrom(const std::string& planet, const std::string& site);

// A site's weather, from its seed and how far can be seen there
struct SiteConditions
{
    int temperature = -20; // degrees Celsius
    int wind = 8;          // metres a second
    int seen = 2000;       // metres that can be seen, or 0 for as far as there is
    bool air = true;       // whether there is any
};
SiteConditions ConditionsFor(uint32_t seed, float fogEnd);
// How far can be seen, in metres or kilometres
std::string SeenText(const SiteConditions& conditions);

class SiteNames
{
public:
    // The lists from the file
    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);
    SiteTitle For(uint32_t seed) const;

    std::vector<std::string> catalogues{"KEPLER"};
    int catalogueLow = 10;
    int catalogueHigh = 999;
    std::vector<std::string> planets{"I", "II", "III", "IV", "V", "VI"};
    std::vector<std::string> qualifiers{"POLAR"};
    std::vector<std::string> kinds{"RESEARCH FACILITY"};
    int siteLow = 1;
    int siteHigh = 24;
    std::vector<std::string> regions{"NORTH CRYOSPHERE"};
};

struct IntercomLine
{
    std::string sound;    // e.g. "Intercom/arrival_01"
    std::string subtitle;
    float seconds = 0.0f; // how long the subtitle stays
};

class IntercomLines
{
public:
    static const std::vector<std::string>& Moments();

    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);
    // One of the lines for a moment, the same one on every machine for the same seed
    const IntercomLine* Pick(const std::string& moment, uint32_t seed) const;
    size_t Count() const;
    // How long a line's subtitle stays up
    static float SecondsFor(const IntercomLine& line);

private:
    std::map<std::string, std::vector<IntercomLine>> m_lines;
};

} // namespace pred
