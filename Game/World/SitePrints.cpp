#include "Game/World/SitePrints.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/ScreenCanvas.h"

#include <glm/geometric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <queue>
#include <set>

namespace pred
{
namespace
{
using Purpose = FacilityLayout::Purpose;
using CellKind = FacilityLayout::Cell;
using Strings = std::vector<std::string>;

constexpr int kSheetWide = 2048;
constexpr int kPad = 8;

constexpr Rgb kPaper{233, 231, 223};
constexpr Rgb kBlack{27, 27, 27};
constexpr Rgb kFaint{102, 102, 102};
constexpr Rgb kInk{31, 47, 107};
constexpr Rgb kRed{179, 38, 30};
constexpr Rgb kGreen{29, 122, 60};
constexpr Rgb kGlass{7, 16, 20};
constexpr Rgb kBar{18, 50, 60};
constexpr Rgb kLit{207, 231, 236};
constexpr Rgb kDim{143, 180, 189};
constexpr Rgb kLine{120, 199, 216};
constexpr Rgb kWarn{224, 160, 60};

// Where everything is on the models' sheet, and the letters (prints/make.mjs)
struct Type
{
    std::map<std::string, std::array<float, 4>> prints;
    int cellWide = 80;
    int cellHigh = 76;
    int base = 52;
    int inset = 12;
    int size = 48;
    int columns = 25;
    std::array<std::vector<float>, 4> wide;
    // How much ink there is over and to the left of each place, so any box of it is four looks
    std::vector<uint32_t> ink;
    int inkWide = 0;
    int inkHigh = 0;
    struct Box
    {
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
    };
    std::vector<Box> bounds;

    float Ink(float x, float y) const
    {
        x = std::clamp(x, 0.0f, static_cast<float>(inkWide - 1));
        y = std::clamp(y, 0.0f, static_cast<float>(inkHigh - 1));
        const int ix = std::min(static_cast<int>(x), inkWide - 2);
        const int iy = std::min(static_cast<int>(y), inkHigh - 2);
        const float fx = x - static_cast<float>(ix);
        const float fy = y - static_cast<float>(iy);
        const uint32_t* row = &ink[static_cast<size_t>(iy) * static_cast<size_t>(inkWide) + static_cast<size_t>(ix)];
        // From the corner over it, to keep the numbers small
        const uint32_t from = row[0];
        const auto at = [&](size_t i) { return static_cast<float>(row[i] - from); };
        const auto w = static_cast<size_t>(inkWide);
        return (at(1) * fx) * (1.0f - fy) + (at(w) * (1.0f - fx) + at(w + 1) * fx) * fy;
    }
    // How much of a box is ink, nought to one
    float Cover(float x0, float y0, float x1, float y1) const
    {
        const auto corner = [&](float x, float y)
        {
            const int ix = std::clamp(static_cast<int>(x), 0, inkWide - 2);
            const int iy = std::clamp(static_cast<int>(y), 0, inkHigh - 2);
            return static_cast<double>(ink[static_cast<size_t>(iy) * static_cast<size_t>(inkWide) + static_cast<size_t>(ix)]) + static_cast<double>(Ink(x, y));
        };
        const double sum = corner(x1, y1) - corner(x0, y1) - corner(x1, y0) + corner(x0, y0);
        return static_cast<float>(std::clamp(sum / (255.0 * static_cast<double>((x1 - x0) * (y1 - y0))), 0.0, 1.0));
    }
};

const Type& TheType()
{
    static const Type type = []
    {
        Type made;
        const std::filesystem::path folder = Paths::AssetsRoot() / "Textures";
        std::ifstream file(folder / "prints.json");
        const nlohmann::json root = nlohmann::json::parse(file, nullptr, false);
        if (root.is_discarded() || !root.contains("prints") || !root.contains("type"))
        {
            PRED_LOG_ERROR(Asset, "No list of the prints: {}", (folder / "prints.json").string());
            return made;
        }
        for (const auto& [name, box] : root["prints"].items())
        {
            made.prints[name] = {box[0].get<float>(), box[1].get<float>(), box[2].get<float>(), box[3].get<float>()};
        }
        const nlohmann::json& letters = root["type"];
        made.cellWide = letters["cell"][0];
        made.cellHigh = letters["cell"][1];
        made.base = letters["base"];
        made.inset = letters["inset"];
        made.size = letters["size"];
        made.columns = letters["columns"];
        for (size_t i = 0; i < made.wide.size() && i < letters["faces"].size(); ++i)
        {
            made.wide[i] = letters["faces"][i]["wide"].get<std::vector<float>>();
        }
        ImageData image;
        if (!LoadImageFile((folder / "print_type.png").string(), image))
        {
            PRED_LOG_ERROR(Asset, "No letters to write the pages with");
            return made;
        }
        made.inkWide = image.width + 1;
        made.inkHigh = image.height + 1;
        made.ink.assign(static_cast<size_t>(made.inkWide) * static_cast<size_t>(made.inkHigh), 0);
        for (int y = 0; y < image.height; ++y)
        {
            uint32_t run = 0;
            for (int x = 0; x < image.width; ++x)
            {
                run += image.pixels[static_cast<size_t>((y * image.width + x) * 4)];
                made.ink[static_cast<size_t>((y + 1) * made.inkWide + x + 1)] = made.ink[static_cast<size_t>(y * made.inkWide + x + 1)] + run;
            }
        }
        for (int n = 0; n < 4 * 95; ++n)
        {
            const int cx = (n % made.columns) * made.cellWide;
            const int cy = (n / made.columns) * made.cellHigh;
            Type::Box box{made.cellWide, made.cellHigh, 0, 0};
            for (int y = 0; y < made.cellHigh && cy + y < image.height; ++y)
            {
                for (int x = 0; x < made.cellWide && cx + x < image.width; ++x)
                {
                    if (image.pixels[static_cast<size_t>(((cy + y) * image.width + cx + x) * 4)] > 8)
                    {
                        box = {std::min(box.x0, x), std::min(box.y0, y), std::max(box.x1, x + 1), std::max(box.y1, y + 1)};
                    }
                }
            }
            made.bounds.push_back(box);
        }
        return made;
    }();
    return type;
}

enum Face : size_t
{
    Sans,
    Bold,
    Hand,
    Mono
};

// A page being made: a picture, and what writes on it
struct Press
{
    ScreenCanvas canvas;

    Press(const glm::ivec2& size, Rgb back) : canvas(size.x, size.y) { canvas.Clear(back); }

    static float Wide(Face face, float size, const std::string& text)
    {
        const Type& type = TheType();
        float wide = 0.0f;
        for (const char c : text)
        {
            const int letter = static_cast<unsigned char>(c) - 32;
            if (letter >= 0 && letter < static_cast<int>(type.wide[face].size()))
            {
                wide += type.wide[face][static_cast<size_t>(letter)];
            }
        }
        return wide * size / static_cast<float>(type.size);
    }
    // From `x`, its feet at `y`. Gives back where it ended
    float Write(Face face, float x, float y, float size, const std::string& text, Rgb colour, float climb = 0.0f)
    {
        const Type& type = TheType();
        if (type.ink.empty())
        {
            return x;
        }
        const float k = size / static_cast<float>(type.size);
        for (const char c : text)
        {
            const int letter = static_cast<unsigned char>(c) - 32;
            if (letter < 0 || letter >= 95)
            {
                continue;
            }
            const int n = static_cast<int>(face) * 95 + letter;
            const Type::Box& box = type.bounds[static_cast<size_t>(n)];
            if (box.x1 > box.x0)
            {
                const auto cellX = static_cast<float>((n % type.columns) * type.cellWide);
                const auto cellY = static_cast<float>((n / type.columns) * type.cellHigh);
                const float left = x - static_cast<float>(type.inset) * k;
                const float top = y - static_cast<float>(type.base) * k;
                for (int py = static_cast<int>(std::floor(top + static_cast<float>(box.y0) * k)); py <= static_cast<int>(top + static_cast<float>(box.y1) * k); ++py)
                {
                    const float v = cellY + (static_cast<float>(py) - top) / k;
                    for (int px = static_cast<int>(std::floor(left + static_cast<float>(box.x0) * k)); px <= static_cast<int>(left + static_cast<float>(box.x1) * k); ++px)
                    {
                        const float u = cellX + (static_cast<float>(px) - left) / k;
                        canvas.Mix(px, py, colour, type.Cover(u, v, u + 1.0f / k, v + 1.0f / k));
                    }
                }
            }
            const float step = type.wide[face][static_cast<size_t>(letter)] * k;
            x += step;
            y -= step * climb;
        }
        return x;
    }
    void Middle(Face face, float x, float y, float size, const std::string& text, Rgb colour) { Write(face, x - Wide(face, size, text) * 0.5f, y, size, text, colour); }
    void Right(Face face, float x, float y, float size, const std::string& text, Rgb colour) { Write(face, x - Wide(face, size, text), y, size, text, colour); }
    // Words laid out in lines no wider than `wide`. Gives back where the next line would stand
    float Lines(Face face, float x, float y, float size, float wide, float step, const std::string& text, Rgb colour)
    {
        std::string line;
        size_t at = 0;
        while (at <= text.size())
        {
            const size_t next = std::min(text.find(' ', at), text.size());
            const std::string word = text.substr(at, next - at);
            const std::string longer = line.empty() ? word : line + " " + word;
            if (!line.empty() && Wide(face, size, longer) > wide)
            {
                Write(face, x, y, size, line, colour);
                y += step;
                line = word;
            }
            else
            {
                line = longer;
            }
            at = next + 1;
        }
        Write(face, x, y, size, line, colour);
        return y + step;
    }
    void Tick(float x, float y, float size, Rgb colour)
    {
        canvas.Stroke({x, y - size * 0.35f}, {x + size * 0.32f, y}, 1.8f, colour);
        canvas.Stroke({x + size * 0.32f, y}, {x + size * 0.95f, y - size * 0.85f}, 1.8f, colour);
    }
    void Rule(float x0, float y0, float x1, float y1, float wide, Rgb colour) { canvas.Stroke({x0, y0}, {x1, y1}, wide, colour); }
    void Arrow(const glm::vec2& from, const glm::vec2& to, float wide, Rgb colour)
    {
        canvas.Stroke(from, to, wide, colour);
        const glm::vec2 d = glm::normalize(to - from);
        const glm::vec2 n{-d.y, d.x};
        canvas.Stroke(to, to - d * wide * 4.0f + n * wide * 2.4f, wide, colour);
        canvas.Stroke(to, to - d * wide * 4.0f - n * wide * 2.4f, wide, colour);
    }
    // A table ruled out, its first row its heads. Gives back its foot
    float Table(float x, float y, const std::vector<float>& columns, float row, int rows, const Strings& heads)
    {
        float wide = 0.0f;
        for (const float column : columns)
        {
            wide += column;
        }
        const float foot = y + row * static_cast<float>(rows + 1);
        canvas.Fill(x, y, x + wide, y + row, {211, 209, 199});
        for (int r = 0; r <= rows + 1; ++r)
        {
            const float line = y + row * static_cast<float>(r);
            canvas.Fill(x, line, x + wide + 1.0f, line + 1.0f, kFaint);
        }
        float at = x;
        for (size_t c = 0; c <= columns.size(); ++c)
        {
            canvas.Fill(at, y, at + 1.0f, foot, kFaint);
            if (c < columns.size())
            {
                if (c < heads.size())
                {
                    Write(Bold, at + 7.0f, y + row * 0.5f + 5.0f, 13.0f, heads[c], kBlack);
                }
                at += columns[c];
            }
        }
        return foot;
    }
};

// Its own draws for one page
struct Draws
{
    uint32_t roll;
    uint32_t Next()
    {
        roll += 0x9E3779B9u;
        uint32_t z = roll;
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        return z ^ (z >> 16);
    }
    int Of(int count) { return count <= 1 ? 0 : static_cast<int>(Next() % static_cast<uint32_t>(count)); }
    int Between(int low, int high) { return low + Of(high - low + 1); }
    bool Chance(float p) { return static_cast<float>(Next() & 0xFFFFu) < p * 65536.0f; }
    template <class T> const T& From(const std::vector<T>& list) { return list[static_cast<size_t>(Of(static_cast<int>(list.size())))]; }
    template <class T> void Shuffle(std::vector<T>& list)
    {
        for (size_t i = list.size(); i > 1; --i)
        {
            std::swap(list[i - 1], list[static_cast<size_t>(Of(static_cast<int>(i)))]);
        }
    }
};

std::string Clock(int minutes)
{
    const int h = (minutes / 60) % 24;
    const int m = minutes % 60;
    return std::string(h < 10 ? "0" : "") + std::to_string(h) + (m < 10 ? ":0" : ":") + std::to_string(m);
}

std::string Capital(std::string text)
{
    bool first = true;
    for (char& c : text)
    {
        c = static_cast<char>(first ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
        first = false;
    }
    return text;
}

// What there is in a building to write about
struct Facts
{
    const FacilityLayout& layout;
    std::string label;
    std::vector<int> rooms; // any with a number on its door
    bool lift = false;
    bool outpost = false; // a working outpost's, not a job site's
    int water;
    int fuel;

    explicit Facts(const FacilityLayout& from) : layout(from), label(from.outside.label.empty() ? std::string("BLOCK A") : from.outside.label)
    {
        for (size_t r = 0; r < layout.rooms.size(); ++r)
        {
            rooms.push_back(static_cast<int>(r));
        }
        lift = std::any_of(layout.stairwells.begin(), layout.stairwells.end(), [](const FacilityLayout::Stairwell& well) { return well.way == FacilityLayout::Stairwell::Way::Lift; });
        outpost = layout.outside.outpost;
        Draws draw{layout.seed ^ 0xFAC7u};
        water = draw.Between(41, 88);
        fuel = draw.Between(18, 76);
    }
    // As it is said in a line of small print: BLOCK A, Block A
    std::string Building() const { return label.rfind("BLOCK ", 0) == 0 ? "Block " + label.substr(6) : Capital(label); }
    std::string Number(int room) const { return FacilityMap::RoomNumber(layout, room); }
    std::string Name(int room) const { return Capital(FacilityMap::RoomName(layout.rooms[static_cast<size_t>(room)])); }
    Purpose For(int room) const { return layout.rooms[static_cast<size_t>(room)].purpose; }
    std::vector<int> Of(std::initializer_list<Purpose> purposes) const
    {
        std::vector<int> found;
        for (const int room : rooms)
        {
            if (std::find(purposes.begin(), purposes.end(), For(room)) != purposes.end())
            {
                found.push_back(room);
            }
        }
        return found;
    }
    bool Has(std::initializer_list<Purpose> purposes) const { return !Of(purposes).empty(); }
    std::string Any(Draws& draw) const { return rooms.empty() ? std::string("the hall") : Number(draw.From(rooms)); }
    std::string Where(Draws& draw, std::initializer_list<Purpose> purposes) const
    {
        const std::vector<int> found = Of(purposes);
        return found.empty() ? Any(draw) : Number(draw.From(found));
    }
};

// What somebody on a shift writes down: what went wrong and what they did about it, in order, and a few odd things between
struct Shift
{
    std::vector<Strings> troubles;
    Strings odd;
};

Shift ShiftOf(const Facts& facts, Draws& draw)
{
    Shift shift;
    const std::string some = facts.Any(draw);
    const std::string other = facts.Any(draw);
    shift.troubles = {{"light flickering in " + some, "changed the tube, still doing it", "its the fitting. left it off"},
                      {some + " door wont shut", "planed the bottom, shuts now"},
                      {"water down to " + std::to_string(facts.water) + "% in one day", "found it. faucet left on in " + other},
                      {"cant find the key for " + some, "it was in the door"},
                      {"freezing in " + some, "vent was stuck open"}};
    shift.odd = {"round done, all ok", "round done", "radio check ok", "swept " + other + ", needed it", "knee bad, only did this floor", "who has the big flashlight", "nothing", "changed 2 air filters", "quiet"};
    if (facts.outpost)
    {
        shift.troubles.push_back({"ship in early on pad " + std::to_string(draw.Between(1, 4)), "pad clear"});
        shift.troubles.push_back({"fuel truck has a flat", "tire pumped up, wont last"});
        shift.odd.insert(shift.odd.end(), {"windsock ripped again", "2 yard lights out", "gate locked"});
    }
    const auto trouble = [&](std::initializer_list<Purpose> purposes, std::initializer_list<const char*> lines)
    {
        if (facts.Has(purposes))
        {
            const std::string where = facts.Where(draw, purposes);
            Strings each;
            for (std::string line : lines)
            {
                if (const size_t at = line.find('@'); at != std::string::npos)
                {
                    line.replace(at, 1, where);
                }
                each.push_back(line);
            }
            shift.troubles.push_back(each);
        }
    };
    trouble({Purpose::Plant}, {"generator cut out, 40 sec", "fuel filter filthy, changed it"});
    trouble({Purpose::PumpRoom}, {"pump 2 making that noise again", "greased it", "noise is back"});
    trouble({Purpose::Washroom}, {"no hot water", "heater had tripped. reset it", "tripped again. left it off"});
    trouble({Purpose::Kitchen}, {"fridge was open all night", "threw out the milk and the chicken"});
    trouble({Purpose::Store, Purpose::Warehouse}, {"delivery, nobody here to sign", "signed it myself. 2 boxes short"});
    trouble({Purpose::Servers}, {"rack 3 at 41 C", "rag stuck in the fan. 29 now"});
    trouble({Purpose::Lab, Purpose::WetLab}, {"funny smell in @", "someone left a jar open"});
    trouble({Purpose::Workshop}, {"vice in @ is broken", "used a clamp"});
    trouble({Purpose::Control}, {"screen 2 dead in @", "it was unplugged"});
    trouble({Purpose::Quarters}, {"bunk in @ collapsed", "put it on blocks for tonight"});
    if (facts.Has({Purpose::Mess}))
    {
        shift.odd.emplace_back("drinks machine ate my money");
    }
    if (facts.lift)
    {
        shift.troubles.push_back({"elevator stuck at the bottom", "reset it", "stuck again, use the stairs"});
    }
    draw.Shuffle(shift.troubles);
    draw.Shuffle(shift.odd);
    return shift;
}

constexpr float kMargin = 24.0f;
constexpr float kPageWide = 332.0f;

void ShiftLog(Press& p, const Facts& facts, Draws& draw)
{
    p.Write(Bold, kMargin, 46.0f, 23.0f, "SHIFT LOG", kBlack);
    p.Write(Sans, kMargin, 66.0f, 13.0f, facts.Building() + "    Sheet " + std::to_string(draw.Between(3, 48)), kFaint);
    constexpr float kRow = 28.0f;
    const std::vector<float> columns{66.0f, kPageWide - 66.0f};
    p.Table(kMargin, 80.0f, columns, kRow, 14, {"TIME", "ENTRY"});
    const Shift shift = ShiftOf(facts, draw);
    // The troubles one inside another, as they came
    Strings lines;
    const int troubles = std::min(draw.Between(1, 3), static_cast<int>(shift.troubles.size()));
    std::vector<size_t> told(static_cast<size_t>(troubles), 0);
    size_t odd = 0;
    for (int left = troubles; left > 0;)
    {
        const int which = draw.Of(troubles);
        const Strings& trouble = shift.troubles[static_cast<size_t>(which)];
        size_t& next = told[static_cast<size_t>(which)];
        if (next >= trouble.size())
        {
            continue;
        }
        if (odd < shift.odd.size() && draw.Chance(0.35f))
        {
            lines.push_back(shift.odd[odd++]);
        }
        lines.push_back(trouble[next++]);
        left -= next == trouble.size() ? 1 : 0;
    }
    // Each has their own way of writing the time and starting off
    const int writer = draw.Of(3);
    lines.insert(lines.begin(), writer == 0 ? "on" : writer == 1 ? "started" : "on. nobody here to hand over");
    if (draw.Chance(0.6f))
    {
        lines.emplace_back(writer == 0 ? "off" : writer == 1 ? "finished. keys on the hook" : "off, 10 min late");
    }
    const auto written = [&](int minutes)
    {
        const std::string clock = Clock(minutes % 1440);
        return writer == 0 ? clock : writer == 1 ? clock.substr(0, 2) + clock.substr(3) : (clock[0] == '0' ? clock.substr(1, 1) : clock.substr(0, 2)) + "." + clock.substr(3);
    };
    int at = draw.Of(3) * 480 + 358 + draw.Of(9);
    for (int i = 0; i < std::min(static_cast<int>(lines.size()), 14); ++i)
    {
        const float y = 80.0f + kRow * static_cast<float>(i + 1) + 20.0f + 0.7f * static_cast<float>(draw.Between(-2, 2));
        p.Write(Hand, kMargin + 6.0f + static_cast<float>(draw.Of(5)), y, 14.5f, written(at), kInk);
        p.Write(Hand, kMargin + 72.0f + static_cast<float>(draw.Of(7)), y, 14.5f, lines[static_cast<size_t>(i)], kInk, 0.004f * static_cast<float>(draw.Between(-3, 4)));
        at += draw.Chance(0.3f) ? draw.Between(3, 18) : draw.Between(26, 95);
    }
}

void DailyChecks(Press& p, const Facts& facts, Draws& draw)
{
    p.Write(Bold, kMargin, 46.0f, 23.0f, "DAILY CHECKS", kBlack);
    p.Write(Sans, kMargin, 66.0f, 13.0f, facts.Building() + ".  Tick when done.", kFaint);
    std::vector<std::pair<std::string, std::string>> items{{"Air pressure", "ok"},
                                                           {"Oxygen", "ok"},
                                                           {"Water level", std::to_string(facts.water)},
                                                           {"Air filters", draw.Chance(0.5f) ? "new" : "ok"}};
    if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
    {
        const std::string plant = " " + facts.Where(draw, {Purpose::Plant, Purpose::PumpRoom});
        items.insert(items.end(), {{"Main pump" + plant, "ok"}, {"Standby pump" + plant, draw.Chance(0.4f) ? "slow" : "ok"}, {"Generator fuel", std::to_string(facts.fuel)}, {"Generator oil", draw.Chance(0.4f) ? "low" : "ok"}});
    }
    if (facts.Has({Purpose::Kitchen}))
    {
        items.emplace_back("Fridge " + facts.Where(draw, {Purpose::Kitchen}), "4 C");
    }
    if (facts.lift)
    {
        items.emplace_back("Elevator", "ok");
    }
    items.emplace_back("Emergency lamps", "ok");
    items.emplace_back("Extinguishers", std::to_string(std::max<int>(2, static_cast<int>(facts.rooms.size()) / 3)));
    items.emplace_back("First aid box", "ok");
    items.emplace_back("Outer doors", std::to_string(std::max<size_t>(1, facts.layout.exits.size())));
    items.emplace_back("Radio", "ok");
    constexpr float kRow = 28.0f;
    p.Table(kMargin, 80.0f, {190.0f, 46.0f, kPageWide - 236.0f}, kRow, static_cast<int>(items.size()), {"ITEM", "", "READING"});
    const int done = draw.Between(static_cast<int>(items.size()) / 2, static_cast<int>(items.size()));
    for (int i = 0; i < static_cast<int>(items.size()); ++i)
    {
        const float y = 80.0f + kRow * static_cast<float>(i + 1) + 19.0f;
        p.Write(Sans, kMargin + 7.0f, y, 14.0f, items[static_cast<size_t>(i)].first, kBlack);
        if (i < done)
        {
            p.Tick(kMargin + 204.0f, y, 13.0f, kInk);
            p.Write(Hand, kMargin + 246.0f, y + 1.0f, 14.5f, items[static_cast<size_t>(i)].second, kInk);
        }
    }
}

Strings Goods(const Facts& facts)
{
    Strings goods{"air filters 300mm", "pump seals", "light tubes", "hose, 10m or longer", "gloves, large", "oil 5L", "flashlight batteries", "stepladder", "tape", "16A fuses", "rope", "flashlight bulbs", "trash bags"};
    if (facts.Has({Purpose::Lab, Purpose::WetLab}))
    {
        goods.insert(goods.end(), {"sample jars, small", "box of slides", "thin gloves"});
    }
    if (facts.Has({Purpose::Kitchen, Purpose::Mess}))
    {
        goods.insert(goods.end(), {"tea", "rice, big bag", "washing up liquid"});
    }
    if (facts.Has({Purpose::Servers, Purpose::Control}))
    {
        goods.insert(goods.end(), {"network cable 5m", "120mm fan"});
    }
    if (facts.Has({Purpose::Medbay}))
    {
        goods.insert(goods.end(), {"band-aids", "big dressings"});
    }
    if (facts.Has({Purpose::Workshop}))
    {
        goods.insert(goods.end(), {"6mm drill bits", "wood screws"});
    }
    return goods;
}

void StoresRequest(Press& p, const Facts& facts, Draws& draw)
{
    p.Write(Bold, kMargin, 46.0f, 23.0f, "STORES REQUEST", kBlack);
    p.Write(Sans, kMargin, 66.0f, 13.0f, "Form 12", kFaint);
    constexpr float kRow = 28.0f;
    const float foot = p.Table(kMargin, 80.0f, {60.0f, kPageWide - 60.0f}, kRow, 10, {"QTY", "ITEM"});
    Strings goods = Goods(facts);
    draw.Shuffle(goods);
    const int count = draw.Between(4, 9);
    for (int i = 0; i < count; ++i)
    {
        const float y = 80.0f + kRow * static_cast<float>(i + 1) + 20.0f;
        p.Write(Hand, kMargin + 10.0f, y, 14.5f, std::to_string(draw.Chance(0.6f) ? draw.Between(1, 6) : draw.Between(2, 6) * 4), kInk);
        p.Write(Hand, kMargin + 68.0f, y, 14.5f, goods[static_cast<size_t>(i)], kInk);
    }
    float x = p.Write(Sans, kMargin, foot + 38.0f, 15.0f, "Deliver to ", kBlack);
    p.Write(Hand, x + 6.0f, foot + 38.0f, 16.0f, facts.Where(draw, {Purpose::Store, Purpose::Warehouse, Purpose::Workshop, Purpose::Office}), kInk);
    x = p.Write(Sans, kMargin, foot + 70.0f, 15.0f, "Requested by ", kBlack);
    p.Write(Hand, x + 6.0f, foot + 70.0f, 16.0f, std::string(1, static_cast<char>('A' + draw.Of(3))) + " shift", kInk);
}

void RoomList(Press& p, const Facts& facts, Draws& draw)
{
    std::vector<int> floors;
    for (const int room : facts.rooms)
    {
        const int floor = facts.layout.rooms[static_cast<size_t>(room)].floor;
        if (std::find(floors.begin(), floors.end(), floor) == floors.end())
        {
            floors.push_back(floor);
        }
    }
    const int floor = floors.empty() ? 0 : draw.From(floors);
    std::vector<int> on;
    for (const int room : facts.rooms)
    {
        if (facts.layout.rooms[static_cast<size_t>(room)].floor == floor)
        {
            on.push_back(room);
        }
    }
    p.Write(Bold, kMargin, 46.0f, 23.0f, "KEYS, FLOOR " + FacilityMap::FloorLabel(facts.layout, floor), kBlack);
    p.Write(Sans, kMargin, 66.0f, 13.0f, facts.Building() + ".  Sign keys out and in.", kFaint);
    const int rows = std::min(static_cast<int>(on.size()), 15);
    p.Table(kMargin, 80.0f, {66.0f, 156.0f, kPageWide - 222.0f}, 27.0f, rows, {"ROOM", "", "OUT TO"});
    for (int i = 0; i < rows; ++i)
    {
        const int room = on[static_cast<size_t>(i)];
        const float y = 80.0f + 27.0f * static_cast<float>(i + 1) + 19.0f;
        p.Write(Bold, kMargin + 7.0f, y, 14.0f, facts.Number(room), kBlack);
        p.Write(Sans, kMargin + 73.0f, y, 14.0f, facts.Name(room), kBlack);
        const bool locked = std::any_of(facts.layout.doors.begin(), facts.layout.doors.end(), [&](const FacilityLayout::Door& door) { return door.room == room && door.locked; });
        if (locked)
        {
            p.Write(Sans, kMargin + 229.0f, y, 13.0f, "Keycard", kRed);
        }
        else if (draw.Chance(0.35f))
        {
            p.Write(Hand, kMargin + 229.0f, y + 1.0f, 14.5f, std::string(1, static_cast<char>('A' + draw.Of(3))) + " shift", kInk);
        }
    }
}

void Procedure(Press& p, const Facts& facts, Draws& draw)
{
    struct Job
    {
        std::string title;
        Strings steps;
        std::string last;
    };
    std::vector<Job> jobs;
    const std::string plant = facts.Where(draw, {Purpose::Plant, Purpose::PumpRoom});
    if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
    {
        jobs.push_back({"PUMP, " + plant + ": RESTARTING AFTER A LOSS OF POWER",
                        {"Check that the suction valve is open and the delivery valve is shut.", "Bleed the casing until water runs clear.", "Switch the isolator on. Wait for the green lamp.",
                         "Press START and hold for three seconds.", "Open the delivery valve slowly. The gauge should rise to 4 bar and stay there.", "Enter the time and the reading in the log."},
                        "Do not leave the pump running against a shut valve for more than one minute."});
        jobs.push_back({"GENERATOR, " + plant + ": STARTING BY HAND",
                        {"Check the oil and the fuel.", "Open the louvres.", "Turn the key to HEAT and count to ten.", "Turn it to START. Let go when it runs.", "Let it warm for five minutes before closing the main switch."},
                        "Stop it at once if the oil lamp stays on."});
    }
    jobs.push_back({"DOORS: OPENING WITHOUT POWER",
                    {"Break the cover beside the frame.", "Pull the red handle down and hold it.", "Push the leaf across with your other hand.", "Wedge it. It will shut itself when the power is back."},
                    "Never put your hand in the gap while the handle is up."});
    if (facts.Has({Purpose::Lab, Purpose::WetLab}))
    {
        jobs.push_back({"LAB, " + facts.Where(draw, {Purpose::Lab, Purpose::WetLab}) + ": IF SOMETHING IS SPILT",
                        {"Leave the room and shut the door.", "Put on gloves and a mask.", "Cover the spill with sand from the bucket.", "Bag the sand and the gloves."},
                        "Do not wash anything down the sink."});
    }
    if (facts.Has({Purpose::Servers}))
    {
        jobs.push_back({"SERVERS, " + facts.Where(draw, {Purpose::Servers}) + ": SHUTTING DOWN",
                        {"Tell the duty desk.", "Shut the racks down in order, highest number first.", "Wait until every green lamp is out.", "Open the isolator by the door.", "Leave the fans running for ten minutes."},
                        "Do not pull a drive while its lamp is lit."});
    }
    if (facts.Has({Purpose::Kitchen}))
    {
        jobs.push_back({"KITCHEN, " + facts.Where(draw, {Purpose::Kitchen}) + ": LAST ONE OUT",
                        {"Turn the burners and the oven off at the wall.", "Empty the trash.", "Cover what goes back in the fridge and write the day on it.", "Wipe the counters down.", "Put the lights out."},
                        "Anything left without a label is thrown away."});
    }
    if (facts.lift)
    {
        jobs.push_back({"ELEVATOR: SOMEBODY STUCK",
                        {"Switch the elevator off at the landing.", "Wind the car level with the floor by hand.", "Open the landing door with the key."},
                        "Nobody climbs out between floors."});
    }
    const Job& job = draw.From(jobs);
    float y = p.Lines(Bold, kMargin, 44.0f, 20.0f, kPageWide, 25.0f, job.title, kBlack) + 8.0f;
    for (size_t i = 0; i < job.steps.size(); ++i)
    {
        p.Write(Sans, kMargin, y, 15.5f, std::to_string(i + 1) + ".", kBlack);
        y = p.Lines(Sans, kMargin + 24.0f, y, 15.5f, kPageWide - 24.0f, 20.0f, job.steps[i], kBlack) + 8.0f;
    }
    p.Lines(Bold, kMargin, y + 8.0f, 15.5f, kPageWide, 20.0f, job.last, kBlack);
}

void Rota(Press& p, const Facts& facts, Draws& draw)
{
    static const std::array<const char*, 7> kDays{"MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"};
    const bool cleaning = draw.Chance(0.5f);
    constexpr float kRow = 34.0f;
    if (cleaning)
    {
        p.Write(Bold, kMargin, 46.0f, 23.0f, "CLEANING", kBlack);
        p.Write(Sans, kMargin, 66.0f, 13.0f, facts.Building() + ".  Sign it when it is done.", kFaint);
        p.Table(kMargin, 80.0f, {62.0f, 180.0f, kPageWide - 242.0f}, kRow, 7, {"", "ROOM", "DONE"});
        std::vector<int> rooms = facts.rooms;
        draw.Shuffle(rooms);
        const int done = draw.Between(2, 6);
        for (int i = 0; i < 7; ++i)
        {
            const float y = 80.0f + kRow * static_cast<float>(i + 1) + 22.0f;
            p.Write(Bold, kMargin + 7.0f, y, 15.0f, kDays[static_cast<size_t>(i)], kBlack);
            if (!rooms.empty())
            {
                const int room = rooms[static_cast<size_t>(i) % rooms.size()];
                p.Write(Sans, kMargin + 69.0f, y, 15.0f, facts.Number(room) + "  " + facts.Name(room), kBlack);
            }
            if (i < done)
            {
                p.Write(Hand, kMargin + 252.0f, y + 1.0f, 16.0f, std::string(1, static_cast<char>('A' + draw.Of(3))), kInk);
            }
        }
        p.Lines(Sans, kMargin, 390.0f, 15.0f, kPageWide, 21.0f, "Rinse the mops.", kBlack);
        return;
    }
    p.Write(Bold, kMargin, 46.0f, 23.0f, "SHIFT ROTA", kBlack);
    p.Table(kMargin, 62.0f, {74.0f, 86.0f, 86.0f, kPageWide - 246.0f}, kRow, 7, {"", "06-14", "14-22", "22-06"});
    const int turn = draw.Of(3);
    const int rest = draw.Of(7);
    for (int i = 0; i < 7; ++i)
    {
        const float y = 62.0f + kRow * static_cast<float>(i + 1) + 22.0f;
        p.Write(Bold, kMargin + 7.0f, y, 15.0f, kDays[static_cast<size_t>(i)], kBlack);
        for (int k = 0; k < 3; ++k)
        {
            const std::string crew = i == rest && k == 0 ? "off" : std::string(1, static_cast<char>('A' + (k + turn + i / 2) % 3));
            p.Write(Sans, kMargin + 81.0f + 86.0f * static_cast<float>(k), y, 16.0f, crew, kBlack);
        }
    }
    const std::vector<int> mess = facts.Of({Purpose::Mess, Purpose::Kitchen});
    p.Write(Bold, kMargin, 372.0f, 16.0f, mess.empty() ? std::string("MEALS") : "MEALS, " + facts.Number(mess.front()), kBlack);
    const int early = draw.Between(0, 2) * 15;
    const std::array<std::pair<const char*, int>, 3> meals{{{"Breakfast", 330 + early}, {"Dinner", 780 + early}, {"Supper", 1290 + early}}};
    for (size_t i = 0; i < meals.size(); ++i)
    {
        const float y = 400.0f + 28.0f * static_cast<float>(i);
        p.Write(Sans, kMargin + 4.0f, y, 16.0f, meals[i].first, kBlack);
        p.Write(Sans, kMargin + 190.0f, y, 16.0f, Clock(meals[i].second), kBlack);
        p.Rule(kMargin, y + 8.0f, kMargin + kPageWide, y + 8.0f, 1.0f, kFaint);
    }
}

void Extinguishers(Press& p, const Facts& facts, Draws& draw)
{
    p.Write(Bold, kMargin, 46.0f, 23.0f, "EXTINGUISHERS", kBlack);
    p.Write(Sans, kMargin, 66.0f, 13.0f, facts.Building() + ".  Weigh each one monthly.", kFaint);
    std::vector<int> rooms = facts.rooms;
    draw.Shuffle(rooms);
    const int rows = std::min<int>(static_cast<int>(rooms.size()), 12);
    rooms.resize(static_cast<size_t>(rows));
    std::sort(rooms.begin(), rooms.end());
    p.Table(kMargin, 80.0f, {66.0f, 154.0f, kPageWide - 220.0f}, 29.0f, rows, {"ROOM", "", "KG"});
    for (int i = 0; i < rows; ++i)
    {
        const float y = 80.0f + 29.0f * static_cast<float>(i + 1) + 20.0f;
        p.Write(Bold, kMargin + 7.0f, y, 14.0f, facts.Number(rooms[static_cast<size_t>(i)]), kBlack);
        p.Write(Sans, kMargin + 73.0f, y, 14.0f, facts.Name(rooms[static_cast<size_t>(i)]), kBlack);
        const bool light = draw.Chance(0.15f);
        p.Write(Hand, kMargin + 228.0f, y + 1.0f, 14.5f, light ? "3.1, refill" : std::to_string(draw.Between(90, 99) / 10) + "." + std::to_string(draw.Of(10)), light ? kRed : kInk);
    }
}

void Note(Press& p, const Facts& facts, int which)
{
    // The building's notes all drawn from one list, shuffled the same for each, so no two say the same
    Draws building{facts.layout.seed ^ 0x5E7Eu};
    std::vector<Strings> all;
    if (facts.outpost)
    {
        all = {{"pad 2", "closed"}, {"fuel bowser", "06:00"}, {"sign the", "keys out"}, {"boots off", "past here"}, {"radio ch 4", "not ch 6"}, {"yard shut", "sundays"},
               {"parts in", facts.Any(building)}, {"crew in", "at 18:00"}, {"DO NOT", "TURN OFF"}, {"ship due", "thursday"}, {"stores", "closed 12-1"}, {"spare keys", facts.Any(building)}};
    }
    else
    {
        all = {{"lamp out", facts.Any(building)}, {"KEEP THIS", "DOOR SHUT"}, {"filters", "due friday"}, {"key is in", facts.Any(building)},
               {"meeting 14:00", facts.Where(building, {Purpose::Mess, Purpose::Office, Purpose::Lobby})}, {"use the", "other door"},
               {"fuel " + std::to_string(facts.fuel) + "%", "ask again"}, {"trash out", "thursday"}, {"call stores", "before 10"}, {"moved to", facts.Any(building)}, {"DO NOT", "TURN OFF"}};
    }
    if (facts.Has({Purpose::Kitchen, Purpose::Mess}))
    {
        all.push_back({"kettle", "broken"});
        all.push_back({"trash day", "tuesday"});
    }
    if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
    {
        all.push_back({"pump 2", "still noisy"});
    }
    if (facts.Has({Purpose::Washroom}))
    {
        all.push_back({"shower cold", facts.Where(building, {Purpose::Washroom})});
    }
    if (facts.lift)
    {
        all.push_back({"elevator slow", "use stairs"});
    }
    building.Shuffle(all);
    const Strings& lines = all[static_cast<size_t>(which) % all.size()];
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const float size = std::min(25.0f, 128.0f / std::max(Press::Wide(Hand, 1.0f, lines[i]), 0.01f));
        p.Middle(Hand, static_cast<float>(p.canvas.width) * 0.5f, 66.0f + 42.0f * static_cast<float>(i), size, lines[i], {32, 36, 44});
    }
}

// Down a binder's back, read from its side
void Spine(Press& p, const Facts& facts, int which, Draws& draw)
{
    static const std::array<const char*, 7> kWords{"LOGS", "PLANT", "STORES", "SAFETY", "ROTAS", "KEYS", "CHECKS"};
    const std::string word = which < 7 ? std::string(kWords[static_cast<size_t>(which)]) : facts.Any(draw);
    const int wide = p.canvas.width;
    const int high = p.canvas.height;
    Press flat({high, wide}, kPaper);
    flat.Middle(Bold, static_cast<float>(high) * 0.5f, static_cast<float>(wide) * 0.5f + 12.0f, 34.0f, word, kBlack);
    for (int y = 0; y < high; ++y)
    {
        for (int x = 0; x < wide; ++x)
        {
            std::memcpy(&p.canvas.image.pixels[static_cast<size_t>((y * wide + x) * 4)], &flat.canvas.image.pixels[static_cast<size_t>(((wide - 1 - x) * high + y) * 4)], 4);
        }
    }
}

// One floor drawn to fit in a box
struct FloorPlan
{
    const FacilityLayout& layout;
    int floor;
    glm::vec2 from{0.0f};  // of cells, at its corner
    glm::vec2 corner{0.0f};
    float scale = 1.0f;    // of a cell

    FloorPlan(const FacilityLayout& of, int on, const glm::vec2& lo, const glm::vec2& hi, float most) : layout(of), floor(on)
    {
        glm::ivec2 least{layout.width, layout.depth};
        glm::ivec2 last{0};
        for (int z = 0; z < layout.depth; ++z)
        {
            for (int x = 0; x < layout.width; ++x)
            {
                if (Walked(x, z))
                {
                    least = glm::min(least, glm::ivec2(x, z));
                    last = glm::max(last, glm::ivec2(x + 1, z + 1));
                }
            }
        }
        if (last.x <= least.x)
        {
            least = {0, 0};
            last = {1, 1};
        }
        const glm::vec2 span(last - least);
        scale = std::min({(hi.x - lo.x) / span.x, (hi.y - lo.y) / span.y, most});
        from = glm::vec2(least);
        corner = (lo + hi - span * scale) * 0.5f;
    }
    bool Walked(int x, int z) const
    {
        if (x < 0 || z < 0 || x >= layout.width || z >= layout.depth)
        {
            return false;
        }
        const CellKind cell = layout.At(floor, x, z);
        return cell == CellKind::Room || cell == CellKind::Corridor || cell == CellKind::Stair;
    }
    glm::vec2 At(const glm::vec2& cell) const { return corner + (cell - from) * scale; }
    bool Wall(int x, int z, int side) const
    {
        const glm::ivec2 next = side == 0 ? glm::ivec2(x + 1, z) : glm::ivec2(x, z + 1);
        const bool here = Walked(x, z);
        const bool there = Walked(next.x, next.y);
        if (!here && !there)
        {
            return false;
        }
        return here != there || layout.RoomAt(floor, x, z) != layout.RoomAt(floor, next.x, next.y);
    }
    const FacilityLayout::Door* DoorAt(int x, int z, int side) const
    {
        for (const FacilityLayout::Door& door : layout.doors)
        {
            if (door.floor == floor && door.cell == glm::ivec2(x, z) && door.side == side)
            {
                return &door;
            }
        }
        return nullptr;
    }
    struct Look
    {
        Rgb room;
        Rgb hall;
        Rgb wall;
        Rgb words;
        float thick = 3.0f;
        Face face = Bold;
        float letters = 15.0f;
        bool names = false;
        bool floors = true; // filled
        float shake = 0.0f;
    };
    void Draw(Press& p, const Look& look, Draws& draw) const
    {
        const auto shaken = [&](glm::vec2 at)
        {
            if (look.shake > 0.0f)
            {
                at += glm::vec2(static_cast<float>(draw.Between(-10, 10)), static_cast<float>(draw.Between(-10, 10))) * 0.1f * look.shake;
            }
            return at;
        };
        for (int z = 0; z < layout.depth; ++z)
        {
            for (int x = 0; x < layout.width; ++x)
            {
                if (!Walked(x, z))
                {
                    continue;
                }
                const glm::vec2 a = At({x, z});
                const glm::vec2 b = At({x + 1, z + 1});
                const CellKind cell = layout.At(floor, x, z);
                if (look.floors)
                {
                    p.canvas.Fill(a.x, a.y, b.x, b.y, cell == CellKind::Room ? look.room : look.hall);
                }
                if (cell == CellKind::Stair)
                {
                    const int well = layout.WellAt(floor, x, z);
                    const bool car = well >= 0 && layout.stairwells[static_cast<size_t>(well)].way == FacilityLayout::Stairwell::Way::Lift;
                    if (car)
                    {
                        p.canvas.Stroke(a, b, 1.2f, look.wall);
                        p.canvas.Stroke({a.x, b.y}, {b.x, a.y}, 1.2f, look.wall);
                    }
                    else
                    {
                        const bool alongX = well >= 0 && layout.stairwells[static_cast<size_t>(well)].alongX;
                        for (int tread = 1; tread < 5; ++tread)
                        {
                            const float t = static_cast<float>(tread) / 5.0f;
                            p.canvas.Stroke(alongX ? glm::vec2(a.x + (b.x - a.x) * t, a.y) : glm::vec2(a.x, a.y + (b.y - a.y) * t),
                                            alongX ? glm::vec2(a.x + (b.x - a.x) * t, b.y) : glm::vec2(b.x, a.y + (b.y - a.y) * t), 1.2f, look.wall);
                        }
                    }
                }
            }
        }
        // Walls in straight runs, broken at the doorways
        for (int side = 0; side < 2; ++side)
        {
            const int lines = side == 0 ? layout.width : layout.depth;
            const int along = side == 0 ? layout.depth : layout.width;
            for (int line = -1; line < lines; ++line)
            {
                float start = -1.0f;
                const auto finish = [&](float end)
                {
                    if (start >= 0.0f && end > start)
                    {
                        const auto where = [&](float t) { return side == 0 ? At({static_cast<float>(line + 1), t}) : At({t, static_cast<float>(line + 1)}); };
                        p.canvas.Stroke(shaken(where(start)), shaken(where(end)), look.thick, look.wall);
                    }
                    start = -1.0f;
                };
                for (int i = 0; i < along; ++i)
                {
                    const glm::ivec2 c = side == 0 ? glm::ivec2(line, i) : glm::ivec2(i, line);
                    if (!Wall(c.x, c.y, side))
                    {
                        finish(static_cast<float>(i));
                        continue;
                    }
                    start = start < 0.0f ? static_cast<float>(i) : start;
                    bool way = DoorAt(c.x, c.y, side) != nullptr;
                    for (const FacilityLayout::Exit& exit : layout.exits)
                    {
                        const glm::ivec2 at = exit.side == 0 ? exit.cell - glm::ivec2(1, 0) : exit.side == 2 ? exit.cell - glm::ivec2(0, 1) : exit.cell;
                        way = way || (floor == layout.ground && at == c && (exit.side < 2 ? 0 : 1) == side);
                    }
                    if (way)
                    {
                        finish(static_cast<float>(i) + 0.3f);
                        start = static_cast<float>(i) + 0.7f;
                    }
                }
                finish(static_cast<float>(along));
            }
        }
        // Numbers, and names where there is the room
        for (size_t r = 0; r < layout.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = layout.rooms[r];
            if (room.floor != floor)
            {
                continue;
            }
            const glm::vec2 lo = At(glm::vec2(room.min));
            const glm::vec2 hi = At(glm::vec2(room.max + glm::ivec2(1)));
            const std::string number = FacilityMap::RoomNumber(layout, static_cast<int>(r));
            const float wide = hi.x - lo.x - look.thick * 2.0f;
            const float size = std::min(look.letters, look.letters * wide / std::max(Press::Wide(look.face, look.letters, number), 1.0f));
            const glm::vec2 mid = (lo + hi) * 0.5f;
            const std::string name = FacilityMap::RoomName(room);
            const float small = std::max(size * 0.62f, 8.5f);
            const bool named = look.names && Press::Wide(Sans, small, name) < wide && hi.y - lo.y > size * 2.4f;
            if (size < 7.0f)
            {
                continue; // Too small to read
            }
            p.Middle(look.face, mid.x, mid.y + size * (named ? 0.05f : 0.36f), size, number, look.words);
            if (named)
            {
                p.Middle(Sans, mid.x, mid.y + size * 0.15f + small, small, name, look.words);
            }
        }
    }
    // From a cell to the nearest way out of the building, or to the stairs towards it
    std::vector<glm::vec2> WayOut(const glm::ivec2& start) const
    {
        if (!Walked(start.x, start.y))
        {
            return {};
        }
        const auto index = [&](const glm::ivec2& c) { return static_cast<size_t>(c.y * layout.width + c.x); };
        std::vector<glm::ivec2> came(static_cast<size_t>(layout.width * layout.depth), glm::ivec2(-1));
        std::queue<glm::ivec2> open;
        open.push(start);
        came[index(start)] = start;
        const auto out = [&](const glm::ivec2& c) -> const FacilityLayout::Exit*
        {
            for (const FacilityLayout::Exit& exit : layout.exits)
            {
                if (!exit.bay && floor == layout.ground && exit.cell == c)
                {
                    return &exit;
                }
            }
            return nullptr;
        };
        const auto stairs = [&](const glm::ivec2& c)
        {
            const int well = floor != layout.ground ? layout.WellAt(floor, c.x, c.y) : -1;
            if (well < 0)
            {
                return false;
            }
            const FacilityLayout::Stairwell& way = layout.stairwells[static_cast<size_t>(well)];
            return way.way != FacilityLayout::Stairwell::Way::Lift && (floor > layout.ground ? way.floor < floor : way.Top() > floor);
        };
        while (!open.empty())
        {
            const glm::ivec2 c = open.front();
            open.pop();
            const FacilityLayout::Exit* exit = out(c);
            if (exit != nullptr || stairs(c))
            {
                std::vector<glm::vec2> path;
                for (glm::ivec2 at = c;; at = came[index(at)])
                {
                    path.push_back(glm::vec2(at) + glm::vec2(0.5f));
                    if (at == start)
                    {
                        break;
                    }
                }
                std::reverse(path.begin(), path.end());
                if (exit != nullptr)
                {
                    static const std::array<glm::vec2, 4> kOut{glm::vec2(-1.0f, 0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, -1.0f), glm::vec2(0.0f, 1.0f)};
                    path.push_back(path.back() + kOut[static_cast<size_t>(exit->side)] * 1.05f);
                }
                return path;
            }
            static const std::array<glm::ivec2, 4> kNext{glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)};
            for (const glm::ivec2& step : kNext)
            {
                const glm::ivec2 next = c + step;
                if (!Walked(next.x, next.y) || came[index(next)].x >= 0)
                {
                    continue;
                }
                const glm::ivec2 low = glm::min(c, next);
                const int side = step.x != 0 ? 0 : 1;
                if (Wall(low.x, low.y, side) && DoorAt(low.x, low.y, side) == nullptr)
                {
                    continue;
                }
                came[index(next)] = c;
                open.push(next);
            }
        }
        return {};
    }
};

void Evacuation(Press& p, const Facts& facts, int board)
{
    const FacilityLayout& layout = facts.layout;
    const auto wide = static_cast<float>(p.canvas.width);
    const auto high = static_cast<float>(p.canvas.height);
    const FacilityLayout::Fitted* fitted = board >= 0 && board < static_cast<int>(layout.fittings.size()) ? &layout.fittings[static_cast<size_t>(board)] : nullptr;
    const int floor = fitted != nullptr ? fitted->floor : layout.ground;
    p.canvas.Fill(0.0f, 0.0f, wide, 52.0f, kGreen);
    p.Write(Bold, 46.0f, 36.0f, 27.0f, "FIRE AND EVACUATION", {245, 245, 240});
    p.Right(Bold, wide - 46.0f, 35.0f, 21.0f, facts.label + "   FLOOR " + FacilityMap::FloorLabel(layout, floor), {245, 245, 240});

    Draws draw{layout.seed};
    const FloorPlan plan(layout, floor, {46.0f, 78.0f}, {wide - 46.0f, high - 92.0f}, 46.0f);
    FloorPlan::Look look{{250, 249, 244}, {214, 228, 214}, {30, 32, 34}, {60, 62, 66}};
    look.thick = std::clamp(plan.scale * 0.12f, 2.0f, 3.6f);
    look.letters = std::clamp(plan.scale * 0.62f, 10.0f, 17.0f);
    look.names = true;
    plan.Draw(p, look, draw);
    // The ways out
    if (floor == layout.ground)
    {
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            if (exit.bay)
            {
                continue;
            }
            static const std::array<glm::vec2, 4> kOut{glm::vec2(-1.0f, 0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, -1.0f), glm::vec2(0.0f, 1.0f)};
            const glm::vec2 outward = kOut[static_cast<size_t>(exit.side)];
            const glm::vec2 at = plan.At(glm::vec2(exit.cell) + glm::vec2(0.5f) + outward * 0.5f) + outward * glm::vec2(23.0f, 12.0f);
            p.canvas.Fill(at.x - 20.0f, at.y - 9.0f, at.x + 20.0f, at.y + 9.0f, kGreen);
            p.Middle(Bold, at.x, at.y + 5.0f, 13.0f, "EXIT", {245, 245, 240});
        }
    }
    const float foot = high - 48.0f;
    if (fitted != nullptr)
    {
        const std::vector<glm::vec2> way = plan.WayOut(glm::ivec2(fitted->at));
        // In dashes along it
        constexpr float kOn = 11.0f;
        constexpr float kOff = 7.0f;
        float along = 0.0f;
        for (size_t i = 0; i + 1 < way.size(); ++i)
        {
            const glm::vec2 a = plan.At(way[i]);
            const glm::vec2 b = plan.At(way[i + 1]);
            const float length = glm::distance(a, b);
            for (float t = 0.0f; t < length; t += 1.5f)
            {
                if (std::fmod(along + t, kOn + kOff) < kOn)
                {
                    p.canvas.Stroke(a + (b - a) * (t / length), a + (b - a) * (std::min(t + 1.5f, length) / length), 4.0f, kGreen);
                }
            }
            along += length;
        }
        if (way.size() > 1)
        {
            const glm::vec2 end = plan.At(way.back());
            p.Arrow(end - glm::normalize(end - plan.At(way[way.size() - 2])) * 8.0f, end, 4.0f, kGreen);
        }
        const glm::vec2 you = plan.At(glm::ivec2(fitted->at).x >= 0 ? glm::vec2(glm::ivec2(fitted->at)) + glm::vec2(0.5f) : fitted->at);
        p.canvas.Disc(you, 9.0f, {250, 249, 244});
        p.canvas.Disc(you, 7.0f, kRed);
    }
    p.canvas.Disc({30.0f, foot - 5.0f}, 7.0f, kRed);
    p.Write(Sans, 44.0f, foot, 16.0f, "You are here", kBlack);
    p.canvas.Stroke({160.0f, foot - 5.0f}, {186.0f, foot - 5.0f}, 4.0f, kGreen);
    p.Write(Sans, 196.0f, foot, 16.0f, floor == layout.ground ? "Way out" : "Way to the stairs", kBlack);
    p.Write(Sans, 22.0f, foot + 26.0f, 16.0f, std::string("Leave by the nearest way out. ") + (facts.lift ? "Do not use the elevator. " : "") + "Meet at the landing pad.", kBlack);
}

// Screens
void ScreenHead(Press& p, const std::string& title, const std::string& side)
{
    p.canvas.Fill(0.0f, 0.0f, static_cast<float>(p.canvas.width), 34.0f, kBar);
    p.Write(Mono, 14.0f, 24.0f, 19.0f, title, kLit);
    p.Right(Mono, static_cast<float>(p.canvas.width) - 14.0f, 24.0f, 17.0f, side, kDim);
}

void Chart(Press& p, const glm::vec2& lo, const glm::vec2& hi, Draws& draw, Rgb colour, float rough, float wide)
{
    float y = (lo.y + hi.y) * 0.5f;
    glm::vec2 last{lo.x, y};
    const int steps = static_cast<int>((hi.x - lo.x) / 8.0f);
    for (int i = 1; i <= steps; ++i)
    {
        const float jump = (static_cast<float>(draw.Of(1000)) / 1000.0f - 0.5f) * rough;
        y = std::clamp(y + jump + ((lo.y + hi.y) * 0.5f - y) * 0.12f, lo.y + 4.0f, hi.y - 4.0f);
        const glm::vec2 next{lo.x + (hi.x - lo.x) * static_cast<float>(i) / static_cast<float>(steps), y};
        p.canvas.Stroke(last, next, wide, colour);
        last = next;
    }
}

void Grid(Press& p, const glm::vec2& lo, const glm::vec2& hi)
{
    for (int i = 0; i <= 8; ++i)
    {
        const float x = lo.x + (hi.x - lo.x) * static_cast<float>(i) / 8.0f;
        p.Rule(x, lo.y, x, hi.y, 1.0f, {29, 58, 68});
    }
    for (int i = 0; i <= 4; ++i)
    {
        const float y = lo.y + (hi.y - lo.y) * static_cast<float>(i) / 4.0f;
        p.Rule(lo.x, y, hi.x, y, 1.0f, {29, 58, 68});
    }
}

void Screen(Press& p, const Facts& facts, int which, Draws& draw)
{
    const auto wide = static_cast<float>(p.canvas.width);
    const auto high = static_cast<float>(p.canvas.height);
    const auto row = [&](int i) { return 60.0f + 26.0f * static_cast<float>(i); };
    switch (which % 8)
    {
    case 0:
    case 4:
    {
        ScreenHead(p, "EVENT LOG", facts.label);
        int at = draw.Between(300, 700);
        Strings what{"Shift change", "Radio check", "Water level " + std::to_string(facts.water) + "%", "Outer door opened", "Outer door closed"};
        for (int i = 0; i < 5; ++i)
        {
            const std::string room = facts.Any(draw);
            what.push_back("Door " + room + (draw.Chance(0.5f) ? " opened" : " closed"));
            what.push_back("Lights on, " + room);
        }
        what.push_back("Lamp fault, " + facts.Any(draw));
        what.push_back("Door " + facts.Any(draw) + " left open");
        if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
        {
            what.push_back("Pump 2 vibration high");
            what.push_back("Pump 1 started");
        }
        if (facts.lift)
        {
            what.push_back("Elevator fault, reset");
        }
        draw.Shuffle(what);
        for (int i = 0; i < 8; ++i)
        {
            const std::string& line = what[static_cast<size_t>(i)];
            const bool wrong = line.find("fault") != std::string::npos || line.find("high") != std::string::npos || line.find("left open") != std::string::npos;
            p.Write(Mono, 14.0f, row(i), 18.0f, Clock(at), kDim);
            p.Write(Mono, 86.0f, row(i), 18.0f, line, wrong ? kWarn : kLit);
            at += draw.Between(1, 70);
        }
        break;
    }
    case 1:
    {
        ScreenHead(p, "STATUS", facts.label);
        struct Meter
        {
            const char* name;
            int share;
            std::string reading;
            bool wrong;
        };
        std::vector<Meter> meters{{"AIR", 84, "101 kPa", false},
                                  {"OXYGEN", 70, "20.9 %", false},
                                  {"WATER", facts.water, std::to_string(facts.water) + " %", facts.water < 50},
                                  {"FUEL", facts.fuel, std::to_string(facts.fuel) + " %", facts.fuel < 35}};
        const int heat = draw.Between(14, 22);
        const int power = draw.Between(60, 190);
        meters.push_back({"HEAT", heat * 3, std::to_string(heat) + " C", false});
        meters.push_back({"POWER", power / 2, std::to_string(power) + " kW", false});
        if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
        {
            meters.push_back({"PUMP 1", 78, "2900", false});
            meters.push_back({"PUMP 2", 0, "STOP", true});
        }
        for (size_t i = 0; i < meters.size(); ++i)
        {
            const float y = row(static_cast<int>(i));
            p.Write(Mono, 14.0f, y, 18.0f, meters[i].name, kLit);
            p.canvas.Fill(120.0f, y - 13.0f, 350.0f, y + 1.0f, {79, 118, 131});
            p.canvas.Fill(121.0f, y - 12.0f, 349.0f, y, kGlass);
            p.canvas.Fill(121.0f, y - 12.0f, 121.0f + 228.0f * static_cast<float>(meters[i].share) / 100.0f, y, meters[i].wrong ? Rgb{208, 138, 36} : Rgb{79, 163, 181});
            p.Write(Mono, 366.0f, y, 18.0f, meters[i].reading, meters[i].wrong ? kWarn : kLit);
        }
        break;
    }
    case 2:
    case 6:
    {
        static const std::array<std::pair<const char*, const char*>, 4> kCharts{{{"PRESSURE, 24 H", "KPA"}, {"POWER, 24 H", "KW"}, {"TEMPERATURE, 24 H", "C"}, {"WATER, 24 H", "%"}}};
        const auto& [title, unit] = kCharts[static_cast<size_t>(draw.Of(4))];
        ScreenHead(p, title, unit);
        const glm::vec2 lo{18.0f, 50.0f};
        const glm::vec2 hi{wide - 18.0f, high - 34.0f};
        Grid(p, lo, hi);
        Chart(p, lo, hi, draw, kLine, 42.0f, 2.6f);
        Chart(p, lo, hi, draw, {208, 138, 36}, 24.0f, 1.8f);
        for (int i = 0; i <= 4; ++i)
        {
            p.Middle(Mono, lo.x + 10.0f + (hi.x - lo.x - 20.0f) * static_cast<float>(i) / 4.0f, high - 12.0f, 15.0f, (i < 2 ? "0" : "") + std::to_string(i * 6), kDim);
        }
        break;
    }
    case 3:
    {
        const std::vector<int> stores = facts.Of({Purpose::Store, Purpose::Warehouse});
        ScreenHead(p, "STORES", stores.empty() ? facts.label : facts.Number(draw.From(stores)));
        p.Write(Mono, 14.0f, row(0), 16.0f, "CODE", kDim);
        p.Write(Mono, 86.0f, row(0), 16.0f, "ITEM", kDim);
        p.Write(Mono, 400.0f, row(0), 16.0f, "LEFT", kDim);
        Strings goods = Goods(facts);
        draw.Shuffle(goods);
        int code = draw.Between(2010, 2060);
        for (int i = 1; i < 9; ++i)
        {
            const int left = draw.Chance(0.15f) ? 0 : draw.Chance(0.6f) ? draw.Between(1, 12) : draw.Between(13, 160);
            p.Write(Mono, 14.0f, row(i), 18.0f, std::to_string(code), left == 0 ? kWarn : kLit);
            p.Write(Mono, 86.0f, row(i), 18.0f, goods[static_cast<size_t>(i - 1)], left == 0 ? kWarn : kLit);
            p.Write(Mono, 400.0f, row(i), 18.0f, std::to_string(left), left == 0 ? kWarn : kLit);
            code += draw.Between(1, 40);
        }
        break;
    }
    case 5:
    {
        ScreenHead(p, "DOORS", facts.label);
        std::vector<int> rooms = facts.rooms;
        draw.Shuffle(rooms);
        rooms.resize(std::min<size_t>(rooms.size(), 16));
        std::sort(rooms.begin(), rooms.end());
        for (size_t i = 0; i < rooms.size(); ++i)
        {
            const float x = i < 8 ? 14.0f : wide * 0.5f + 8.0f;
            const float y = row(static_cast<int>(i % 8));
            const bool locked = std::any_of(facts.layout.doors.begin(), facts.layout.doors.end(), [&](const FacilityLayout::Door& door) { return door.room == rooms[i] && door.locked; });
            p.Write(Mono, x, y, 18.0f, facts.Number(rooms[i]), kLit);
            p.Write(Mono, x + 76.0f, y, 18.0f, locked ? "KEYCARD" : draw.Chance(0.2f) ? "OPEN" : "SHUT", locked ? kWarn : kDim);
        }
        break;
    }
    default:
        p.Middle(Mono, wide * 0.5f, 92.0f, 25.0f, "DUTY DESK", kLit);
        p.Middle(Mono, wide * 0.5f, 120.0f, 17.0f, facts.label, kDim);
        for (const float x : {wide * 0.5f - 126.0f, wide * 0.5f + 126.0f})
        {
            p.Rule(x, 142.0f, x, 180.0f, 2.0f, kLine);
        }
        p.Rule(wide * 0.5f - 126.0f, 142.0f, wide * 0.5f + 126.0f, 142.0f, 2.0f, kLine);
        p.Rule(wide * 0.5f - 126.0f, 180.0f, wide * 0.5f + 126.0f, 180.0f, 2.0f, kLine);
        p.Write(Mono, wide * 0.5f - 114.0f, 168.0f, 21.0f, "ID", kLit);
        p.canvas.Fill(wide * 0.5f - 80.0f, 151.0f, wide * 0.5f - 68.0f, 171.0f, kLit);
        p.Middle(Mono, wide * 0.5f, 212.0f, 16.0f, "Touch card or type number", kDim);
        break;
    }
}

void Overview(Press& p, const Facts& facts, Draws& draw)
{
    const auto wide = static_cast<float>(p.canvas.width);
    const auto high = static_cast<float>(p.canvas.height);
    const FacilityLayout& layout = facts.layout;
    p.canvas.Fill(0.0f, 0.0f, wide, 46.0f, kBar);
    p.Write(Mono, 20.0f, 32.0f, 25.0f, facts.label + "  FLOOR " + FacilityMap::FloorLabel(layout, layout.ground), kLit);
    p.Right(Mono, wide - 20.0f, 31.0f, 21.0f, "ALL SYSTEMS", kDim);
    const FloorPlan plan(layout, layout.ground, {22.0f, 64.0f}, {wide - 280.0f, high - 120.0f}, 44.0f);
    FloorPlan::Look look{{12, 34, 43}, {9, 24, 31}, kLine, kLit};
    look.thick = 2.4f;
    look.face = Mono;
    look.letters = std::clamp(plan.scale * 0.6f, 11.0f, 18.0f);
    look.names = true;
    plan.Draw(p, look, draw);
    const glm::vec2 lo{22.0f, high - 104.0f};
    const glm::vec2 hi{wide - 290.0f, high - 14.0f};
    Grid(p, lo, hi);
    Chart(p, lo, hi, draw, kLine, 30.0f, 2.2f);
    std::vector<std::pair<std::string, std::string>> readings{{"AIR", "101 kPa"}, {"OXYGEN", "20.9 %"}, {"WATER", std::to_string(facts.water) + " %"}, {"FUEL", std::to_string(facts.fuel) + " %"}, {"HEAT", std::to_string(draw.Between(14, 22)) + " C"},
                                                              {"POWER", std::to_string(draw.Between(60, 190)) + " kW"}, {"DOORS", std::to_string(layout.doors.size())}, {"ROOMS", std::to_string(layout.rooms.size())}};
    if (facts.lift)
    {
        readings.emplace_back("ELEVATOR", "READY");
    }
    if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
    {
        readings.emplace_back("PUMP 1", "RUN");
    }
    const float step = (high - 70.0f) / static_cast<float>(readings.size());
    for (size_t i = 0; i < readings.size(); ++i)
    {
        const float y = 64.0f + step * static_cast<float>(i) + step * 0.62f;
        const bool low = readings[i].first == "FUEL" && facts.fuel < 35;
        p.Write(Mono, wide - 254.0f, y, 22.0f, readings[i].first, low ? kWarn : kLit);
        p.Right(Mono, wide - 20.0f, y, 22.0f, readings[i].second, low ? kWarn : kLit);
        p.Rule(wide - 254.0f, y + step * 0.3f, wide - 20.0f, y + step * 0.3f, 1.0f, {35, 67, 77});
    }
}

void Whiteboard(Press& p, const Facts& facts, int which, Draws& draw)
{
    constexpr Rgb kPen{34, 38, 42};
    constexpr Rgb kPenRed{163, 35, 27};
    constexpr Rgb kPenBlue{28, 74, 140};
    const auto wide = static_cast<float>(p.canvas.width);
    const auto high = static_cast<float>(p.canvas.height);
    const auto headed = [&](float x, float y, float size, const std::string& text)
    {
        const float end = p.Write(Hand, x, y, size, text, kPenRed);
        p.Rule(x, y + size * 0.2f, end, y + size * 0.16f, 4.0f, kPenRed);
    };
    const auto list = [&](float x, float y, int most)
    {
        Strings jobs{"lamp, " + facts.Any(draw), "door, " + facts.Any(draw), "change filters", "count the stores", "fuel: ask for " + std::to_string(draw.Between(2, 6)), "sweep " + facts.Any(draw), "test alarm", "clear " + facts.Any(draw)};
        if (facts.Has({Purpose::Plant, Purpose::PumpRoom}))
        {
            jobs.push_back("seals, pump 2");
            jobs.push_back("oil, " + facts.Where(draw, {Purpose::Plant, Purpose::PumpRoom}));
        }
        if (facts.Has({Purpose::Washroom}))
        {
            jobs.push_back("faucet, " + facts.Where(draw, {Purpose::Washroom}));
        }
        if (facts.Has({Purpose::Lab, Purpose::WetLab}))
        {
            jobs.push_back("wipe down " + facts.Where(draw, {Purpose::Lab, Purpose::WetLab}));
        }
        draw.Shuffle(jobs);
        const int done = draw.Between(1, 3);
        for (int i = 0; i < std::min(most, static_cast<int>(jobs.size())); ++i)
        {
            const float end = p.Write(Hand, x, y, 33.0f, jobs[static_cast<size_t>(i)], kPen, 0.01f * static_cast<float>(draw.Between(-1, 2)));
            if (i < done)
            {
                p.Rule(x - 6.0f, y - 10.0f, end + 8.0f, y - 14.0f, 3.5f, kPen);
            }
            y += 60.0f;
        }
    };
    if (which == 0)
    {
        // This floor drawn out by hand, with what is where
        headed(40.0f, 64.0f, 42.0f, facts.label + ", FLOOR " + FacilityMap::FloorLabel(facts.layout, facts.layout.ground));
        const FloorPlan plan(facts.layout, facts.layout.ground, {40.0f, 110.0f}, {wide * 0.66f, high - 34.0f}, 56.0f);
        FloorPlan::Look look{{}, {}, kPenBlue, kPen};
        look.floors = false;
        look.face = Hand;
        look.thick = 4.0f;
        look.letters = std::clamp(plan.scale * 0.62f, 13.0f, 24.0f);
        look.shake = 2.4f;
        plan.Draw(p, look, draw);
        std::vector<int> rooms;
        for (const int room : facts.rooms)
        {
            if (facts.layout.rooms[static_cast<size_t>(room)].floor == facts.layout.ground)
            {
                rooms.push_back(room);
            }
        }
        draw.Shuffle(rooms);
        static const std::array<const char*, 6> kWhy{"lamp", "damp", "no heat", "door", "key?", "clear out"};
        float y = 150.0f;
        for (size_t i = 0; i < std::min<size_t>(rooms.size(), 5); ++i, y += 66.0f)
        {
            const FacilityLayout::Room& room = facts.layout.rooms[static_cast<size_t>(rooms[i])];
            const glm::vec2 mid = plan.At((glm::vec2(room.min) + glm::vec2(room.max + glm::ivec2(1))) * 0.5f);
            if (i < 2)
            {
                p.canvas.Ring(mid, std::max(plan.scale * 0.75f, 18.0f), 3.5f, kPenRed);
            }
            p.Write(Hand, wide * 0.7f, y, 32.0f, facts.Number(rooms[i]) + "  " + kWhy[static_cast<size_t>(draw.Of(6))], i < 2 ? kPenRed : kPen);
        }
        return;
    }
    if (which == 1)
    {
        headed(44.0f, 66.0f, 46.0f, "THIS WEEK");
        list(44.0f, 140.0f, 7);
        // How the water goes round
        const std::array<std::pair<glm::vec2, std::string>, 4> boxes{{{{610.0f, 150.0f}, "TANK"}, {{850.0f, 150.0f}, "PUMP"}, {{850.0f, 350.0f}, "FILTER"}, {{610.0f, 350.0f}, "FAUCETS"}}};
        for (const auto& [mid, word] : boxes)
        {
            const glm::vec2 half{78.0f, 42.0f};
            const std::array<glm::vec2, 4> round{mid - half, mid + glm::vec2(half.x, -half.y - 4.0f), mid + half, mid + glm::vec2(-half.x, half.y + 4.0f)};
            for (size_t i = 0; i < 4; ++i)
            {
                p.canvas.Stroke(round[i], round[(i + 1) % 4], 4.5f, kPenBlue);
            }
            p.Middle(Hand, mid.x, mid.y + 12.0f, 32.0f, word, kPenBlue);
        }
        p.Arrow({694.0f, 148.0f}, {764.0f, 150.0f}, 4.5f, kPenRed);
        p.Arrow({850.0f, 200.0f}, {852.0f, 298.0f}, 4.5f, kPenRed);
        p.Arrow({764.0f, 350.0f}, {696.0f, 352.0f}, 4.5f, kPenRed);
        p.Write(Hand, 696.0f, 128.0f, 23.0f, std::to_string(draw.Between(3, 5)) + " bar", kPenRed);
        p.Write(Hand, 520.0f, 500.0f, 32.0f, std::to_string(facts.water + 5) + "% > " + std::to_string(facts.water + 3) + "% > " + std::to_string(facts.water) + "% ?", kPen);
        return;
    }
    headed(44.0f, 66.0f, 46.0f, "TO DO");
    list(44.0f, 140.0f, 7);
    // Who has which rooms
    headed(560.0f, 66.0f, 38.0f, "ROUNDS");
    const float x0 = 560.0f;
    const float y0 = 100.0f;
    for (int i = 0; i <= 6; ++i)
    {
        p.Rule(x0, y0 + 66.0f * static_cast<float>(i), x0 + 390.0f, y0 + 66.0f * static_cast<float>(i) - 3.0f, 3.0f, kPenBlue);
    }
    for (const float x : {0.0f, 170.0f, 390.0f})
    {
        p.Rule(x0 + x, y0, x0 + x + 2.0f, y0 + 396.0f, 3.0f, kPenBlue);
    }
    for (int i = 0; i < 6; ++i)
    {
        const float y = y0 + 66.0f * static_cast<float>(i) + 43.0f;
        p.Write(Hand, x0 + 20.0f, y, 30.0f, facts.Any(draw), kPen);
        if (draw.Chance(0.75f))
        {
            p.Write(Hand, x0 + 190.0f, y, 30.0f, std::string(1, static_cast<char>('A' + draw.Of(3))) + "  " + Clock(draw.Between(12, 47) * 30), kPenBlue);
        }
    }
}
} // namespace

SitePrints::SitePrints(const FacilityLayout& layout) : m_layout(layout) {}

const std::vector<SitePrints::Source>& SitePrints::Sources()
{
    static const std::vector<Source> sources = []
    {
        std::vector<Source> made;
        const auto add = [&](Group group, std::initializer_list<const char*> names)
        {
            int order = 0;
            for (const char* name : names)
            {
                if (const auto found = TheType().prints.find(name); found != TheType().prints.end())
                {
                    made.push_back({group, order, {found->second[0], found->second[1]}, {found->second[2], found->second[3]}});
                }
                ++order;
            }
        };
        add(Group::Page, {"page_log", "page_check", "page_stores", "page_text", "page_rota"});
        add(Group::Note, {"note_a", "note_b", "note_c", "note_d"});
        add(Group::Screen, {"scr_log", "scr_status", "scr_chart", "scr_table", "scr_login"});
        add(Group::Whiteboard, {"whiteboard"});
        add(Group::Wallscreen, {"scr_wall"});
        add(Group::Plan, {"page_plan"});
        add(Group::Spine, {"binder_a", "binder_b", "binder_c", "binder_d"});
        return made;
    }();
    return sources;
}

const SitePrints::Source* SitePrints::At(const glm::vec2& uv)
{
    // A corner lies right on its picture's edge, give or take a rounding; the pictures are further apart than this
    constexpr float kSlack = 0.001f;
    for (const Source& source : Sources())
    {
        if (uv.x >= source.lo.x - kSlack && uv.y >= source.lo.y - kSlack && uv.x <= source.hi.x + kSlack && uv.y <= source.hi.y + kSlack)
        {
            return &source;
        }
    }
    return nullptr;
}

glm::ivec2 SitePrints::CellSize(Group group)
{
    switch (group)
    {
    case Group::Page: return {380, 537};
    case Group::Note: return {150, 150};
    case Group::Screen: return {504, 277};
    case Group::Whiteboard: return {1000, 581};
    case Group::Wallscreen: return {1000, 551};
    case Group::Plan: return {744, 526};
    case Group::Spine: return {64, 190};
    }
    return {64, 64};
}

SitePrints::Cell SitePrints::Pick(const Source& source, uint32_t seed, int board) const
{
    // How many different ones of each a building has
    const int pages = std::min(7 + static_cast<int>(m_layout.rooms.size()) / 4, 14);
    const auto of = [&](int count) { return static_cast<int>((seed + static_cast<uint32_t>(source.order)) % static_cast<uint32_t>(count)); };
    switch (source.group)
    {
    case Group::Page: return {source.group, of(pages)};
    case Group::Note: return {source.group, of(10)};
    case Group::Screen: return {source.group, of(8)};
    case Group::Whiteboard: return {source.group, of(3)};
    case Group::Wallscreen: return {source.group, 0};
    case Group::Plan: return {source.group, board};
    case Group::Spine: return {source.group, of(10)};
    }
    return {source.group, 0};
}

void SitePrints::Want(const MeshData& mesh, uint32_t seed, int board)
{
    for (const MeshVertex& vertex : mesh.vertices)
    {
        if (const Source* source = At(vertex.uv))
        {
            m_cells.emplace(Pick(*source, seed, board), glm::ivec2(0));
        }
    }
}

void SitePrints::Settle()
{
    // In shelves, the tallest first
    std::vector<Cell> order;
    for (const auto& [cell, at] : m_cells)
    {
        order.push_back(cell);
    }
    std::stable_sort(order.begin(), order.end(), [](const Cell& a, const Cell& b) { return CellSize(a.first).y > CellSize(b.first).y; });
    int x = 0;
    int y = 0;
    int shelf = 0;
    for (const Cell& cell : order)
    {
        const glm::ivec2 size = CellSize(cell.first) + glm::ivec2(kPad * 2);
        if (x + size.x > kSheetWide)
        {
            x = 0;
            y += shelf;
            shelf = 0;
        }
        m_cells[cell] = {x + kPad, y + kPad};
        x += size.x;
        shelf = std::max(shelf, size.y);
    }
    m_size = order.empty() ? glm::ivec2(0) : glm::ivec2(kSheetWide, (y + shelf + 63) / 64 * 64);
}

void SitePrints::Split(const MeshData& mesh, uint32_t seed, int board, MeshData& kept, MeshData& own) const
{
    std::vector<const Source*> from(mesh.vertices.size());
    for (size_t i = 0; i < mesh.vertices.size(); ++i)
    {
        from[i] = At(mesh.vertices[i].uv);
    }
    std::vector<uint32_t> moved(mesh.vertices.size(), std::numeric_limits<uint32_t>::max());
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        const bool ours = from[mesh.indices[i]] != nullptr;
        MeshData& to = ours ? own : kept;
        for (size_t k = 0; k < 3; ++k)
        {
            const uint32_t index = mesh.indices[i + k];
            if (moved[index] == std::numeric_limits<uint32_t>::max())
            {
                moved[index] = static_cast<uint32_t>(to.vertices.size());
                MeshVertex vertex = mesh.vertices[index];
                if (const Source* source = from[index])
                {
                    const Cell cell = Pick(*source, seed, board);
                    if (const auto found = m_cells.find(cell); found != m_cells.end())
                    {
                        const glm::vec2 share = glm::clamp((vertex.uv - source->lo) / (source->hi - source->lo), 0.0f, 1.0f);
                        vertex.uv = (glm::vec2(found->second) + share * glm::vec2(CellSize(cell.first))) / glm::vec2(m_size);
                    }
                }
                to.vertices.push_back(vertex);
            }
            to.indices.push_back(moved[index]);
        }
    }
}

ImageData SitePrints::Draw() const
{
    ScreenCanvas sheet(m_size.x, m_size.y);
    sheet.Clear({119, 119, 119});
    const Facts facts(m_layout);
    for (const auto& [cell, at] : m_cells)
    {
        const auto [group, which] = cell;
        const glm::ivec2 size = CellSize(group);
        Draws draw{m_layout.seed * 2654435761u ^ (static_cast<uint32_t>(group) * 977u + static_cast<uint32_t>(which) * 131u + 17u)};
        static const std::array<Rgb, 4> kNotes{Rgb{239, 224, 138}, Rgb{239, 224, 138}, Rgb{185, 211, 234}, Rgb{238, 195, 180}};
        const Rgb back = group == Group::Note                                           ? kNotes[static_cast<size_t>(which % 4)]
                         : group == Group::Screen || group == Group::Wallscreen ? kGlass
                         : group == Group::Whiteboard                                   ? Rgb{238, 240, 238}
                                                                                         : kPaper;
        Press press(size, back);
        switch (group)
        {
        case Group::Page:
            switch (which % 7)
            {
            case 0: ShiftLog(press, facts, draw); break;
            case 1: DailyChecks(press, facts, draw); break;
            case 2: Procedure(press, facts, draw); break;
            case 3: Rota(press, facts, draw); break;
            case 4: StoresRequest(press, facts, draw); break;
            case 5: RoomList(press, facts, draw); break;
            default: Extinguishers(press, facts, draw); break;
            }
            break;
        case Group::Note: Note(press, facts, which); break;
        case Group::Screen: Screen(press, facts, which, draw); break;
        case Group::Whiteboard: Whiteboard(press, facts, which, draw); break;
        case Group::Wallscreen: Overview(press, facts, draw); break;
        case Group::Plan: Evacuation(press, facts, which); break;
        case Group::Spine: Spine(press, facts, which, draw); break;
        }
        // With its edges carried out over the space round it, for the smaller pictures of the sheet
        for (int y = -kPad; y < size.y + kPad; ++y)
        {
            const int from = std::clamp(y, 0, size.y - 1);
            const uint8_t* row = &press.canvas.image.pixels[static_cast<size_t>(from * size.x * 4)];
            uint8_t* to = &sheet.image.pixels[static_cast<size_t>(((at.y + y) * m_size.x + at.x - kPad) * 4)];
            for (int x = 0; x < kPad; ++x)
            {
                std::memcpy(to + x * 4, row, 4);
                std::memcpy(to + (kPad + size.x + x) * 4, row + (size.x - 1) * 4, 4);
            }
            std::memcpy(to + kPad * 4, row, static_cast<size_t>(size.x) * 4);
        }
    }
    return std::move(sheet.image);
}

} // namespace pred
