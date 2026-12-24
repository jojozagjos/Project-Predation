#include "Game/Creature/SpawnWords.h"

#include "Game/Creature/CreatureAnatomy.h"
#include "Game/Creature/Giant.h"

#include <algorithm>
#include <cctype>

namespace pred
{
std::vector<Console::CommandInfo> SpawnWords(const std::vector<std::string>& typed)
{
    std::vector<Console::CommandInfo> out;
    const auto has = [&](const std::string& word) { return std::find(typed.begin() + (typed.empty() ? 0 : 1), typed.end(), word) != typed.end(); };
    const auto number = [](const std::string& word) { return !word.empty() && std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isdigit(c) || c == '.'; }); };
    // One of a kind, unless one of them is there
    const auto one = [&](const std::vector<std::string>& words, const char* what)
    {
        if (std::none_of(words.begin(), words.end(), has))
        {
            for (const std::string& word : words)
            {
                out.push_back({word, what, {}});
            }
        }
    };
    const auto each = [&](std::initializer_list<const char*> words, const char* what)
    {
        for (const char* word : words)
        {
            out.push_back({word, what, {}});
        }
    };
    const bool walker = has("giant");
    const bool swimmer = has("leviathan");
    const bool big = walker || swimmer;
    if (typed.size() > 1 && typed.back() == "pack")
    {
        each({"2", "3", "4", "5"}, "how many");
        return out;
    }
    if (typed.size() > 1 && typed.back() == "ahead")
    {
        big ? each({"40", "90", "150", "250"}, "metres off") : each({"4", "7", "12", "25"}, "metres off");
    }
    else if (typed.size() > 2 && typed[typed.size() - 2] == "ahead" && number(typed.back()) && !big)
    {
        each({"0", "90", "180", "270"}, "degrees turned");
    }
    if (!big)
    {
        // Only one of these fits what is there already
        const bool ordinary = std::any_of(typed.begin() + (typed.empty() ? 0 : 1), typed.end(), [](const std::string& word)
                                          {
                                              static const char* const kOrdinary[] = {"tiny", "small", "usual", "big", "four", "six", "two", "crawler", "person", "plain", "arms", "swollen", "longneck",
                                                                                      "predator", "territorial", "timid", "curious", "asleep", "hungry", "tired", "pack"};
                                              return std::any_of(std::begin(kOrdinary), std::end(kOrdinary), [&](const char* each) { return word == each; });
                                          });
        if (!ordinary)
        {
            each({"giant", "leviathan"}, "instead of a creature");
        }
        one({"tiny", "small", "usual", "big"}, "size");
        one({"four", "six", "two", "crawler", "person"}, "body");
        one({"plain", "arms", "swollen", "longneck"}, "deformity");
        one({"predator", "territorial", "timid", "curious"}, "temperament");
        one({"asleep", "hungry", "tired"}, "to begin with");
        one({"pack"}, "several of a kind");
    }
    else
    {
        one(Giant::Shapes(walker ? GiantKind::Walker : GiantKind::Swimmer), "shape");
        if (walker)
        {
            one({"light"}, "carries a searchlight");
        }
    }
    one({"ahead"}, "in front of you");
    std::vector<std::string> colours;
    for (int k = 0; k < static_cast<int>(ColourFamily::Count); ++k)
    {
        const std::string name = ColourFamilyName(static_cast<ColourFamily>(k));
        colours.push_back(name.substr(0, name.find(' ')));
    }
    one(colours, "colours");
    return out;
}
} // namespace pred
