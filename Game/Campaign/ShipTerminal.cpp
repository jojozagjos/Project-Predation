#include "Game/Campaign/ShipTerminal.h"
#include "Game/World/HullPattern.h"

#include "Game/Campaign/Travel.h"
#include "Game/Player/SuitChoice.h"

#include <glm/common.hpp>
#include <glm/exponential.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace pred
{
const std::vector<ShipTerminal::Recipe>& ShipTerminal::Recipes()
{
    static const std::vector<Recipe> kRecipes{{"battery", 2, "res_copper", 1, 1},
                                              {"flare", 2, "res_helium3", 1, 1},
                                              {"medkit", 1, "res_biomass", 1, 2},
                                              {"ammo:sidearm", 24, "res_iron", 1, 3},
                                              {"ammo:carbine", 30, "res_iron", 2, 3}};
    return kRecipes;
}

int ShipTerminal::YardShip::FlightMinutes(int drive) const
{
    // Half an astronomical unit
    return std::max(static_cast<int>(std::lround(Travel::Seconds(0.5f, Travel::Drive(drive, pace)) / 60.0f)), 1);
}

namespace
{
const Rgb kBack{7, 10, 12};
const Rgb kPanel{12, 17, 20};
const Rgb kHeader{24, 17, 9};
const Rgb kAmber{255, 176, 64};
const Rgb kAmberDim{110, 74, 30};
const Rgb kPicked{40, 29, 12};
const Rgb kHot{22, 29, 33};
const Rgb kText{216, 222, 224};
const Rgb kDim{128, 140, 146};
const Rgb kFaint{46, 56, 62};
const Rgb kGreen{110, 222, 154};
const Rgb kGreenDim{50, 110, 76};
const Rgb kRed{240, 98, 78};
const Rgb kCredits = kGreen; // every amount of credits

// Everything on it is written in letters twice a letter's dots or bigger
constexpr int kListX0 = 16;
constexpr int kListX1 = 408;
constexpr int kTop = 96;
constexpr int kRowHigh = 54;
constexpr int kDetailX0 = 424;
constexpr int kDetailX1 = ShipTerminal::kWide - 16;
constexpr int kBottom = ShipTerminal::kHigh - 12;
constexpr int kIn = 16; // a panel's words in from its edge
// A line of words, and a letter of it, at that size
constexpr int kLine = 20;
constexpr int kLetter = 12;

// The paint page's wheel, in screen colours
constexpr glm::vec2 kWheelAt{178.0f, 372.0f};
constexpr float kWheelRadius = 124.0f;
constexpr int kValueX0 = 336;
constexpr int kValueX1 = 372;

// Round the wheel from its top, 0 to 1
float HueAt(const glm::vec2& from)
{
    const float turn = std::atan2(from.x, -from.y) / glm::two_pi<float>();
    return turn < 0.0f ? turn + 1.0f : turn;
}

glm::vec3 FromHsv(const glm::vec3& hsv)
{
    const auto channel = [&](float offset)
    {
        const float k = glm::fract(hsv.x + offset) * 6.0f;
        return hsv.z * glm::mix(1.0f, std::clamp(std::abs(k - 3.0f) - 1.0f, 0.0f, 1.0f), hsv.y);
    };
    return {channel(1.0f), channel(2.0f / 3.0f), channel(1.0f / 3.0f)};
}

glm::vec3 ToHsv(const glm::vec3& c)
{
    const float most = std::max({c.r, c.g, c.b});
    const float spread = most - std::min({c.r, c.g, c.b});
    if (spread < 1.0e-4f)
    {
        return {0.0f, 0.0f, most};
    }
    const float hue = most == c.r ? (c.g - c.b) / spread : most == c.g ? 2.0f + (c.b - c.r) / spread : 4.0f + (c.r - c.g) / spread;
    return {glm::fract(hue / 6.0f + 1.0f), spread / most, most};
}

// As the screen's letters have it
std::string Up(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text)
    {
        const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (Glyph(u) != nullptr || u == ' ')
        {
            out.push_back(u);
        }
    }
    return out;
}

// An amount with its thousands marked off
std::string Money(int64_t amount)
{
    std::string digits = std::to_string(std::abs(amount));
    for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3)
    {
        digits.insert(static_cast<size_t>(at), ",");
    }
    return (amount < 0 ? "-" : "") + digits;
}
std::string Credits(int64_t amount) { return Money(amount) + " CREDITS"; }

// Cut to so many letters, with dots where it was cut
std::string Fit(const std::string& text, int letters)
{
    return static_cast<int>(text.size()) <= letters ? text : text.substr(0, static_cast<size_t>(std::max(letters - 2, 0))) + "..";
}

// Into lines of so many letters at most, broken between words
std::vector<std::string> Wrap(const std::string& text, int letters)
{
    std::vector<std::string> lines;
    std::string line;
    size_t at = 0;
    while (at < text.size())
    {
        size_t end = text.find(' ', at);
        end = end == std::string::npos ? text.size() : end;
        std::string word = text.substr(at, end - at);
        at = end + 1;
        while (static_cast<int>(word.size()) > letters)
        {
            if (!line.empty())
            {
                lines.push_back(line);
                line.clear();
            }
            lines.push_back(word.substr(0, static_cast<size_t>(letters)));
            word = word.substr(static_cast<size_t>(letters));
        }
        if (line.empty())
        {
            line = word;
        }
        else if (static_cast<int>(line.size() + 1 + word.size()) <= letters)
        {
            line += " " + word;
        }
        else
        {
            lines.push_back(line);
            line = word;
        }
    }
    if (!line.empty())
    {
        lines.push_back(line);
    }
    return lines;
}

// The campaign's clock as the log keeps it
std::string Stamp(double clock)
{
    const long long seconds = std::max(static_cast<long long>(clock), 0LL);
    char text[32];
    std::snprintf(text, sizeof(text), "DAY %lld  %02lld:%02lld", seconds / 86400 + 1, (seconds / 3600) % 24, (seconds / 60) % 60);
    return text;
}

// A while left, in words
std::string Left(double seconds)
{
    const int minutes = std::max(static_cast<int>(std::ceil(seconds / 60.0)), 1);
    return minutes < 60 ? std::to_string(minutes) + " MIN" : std::to_string(minutes / 60) + " H " + std::to_string(minutes % 60) + " MIN";
}

bool Visited(const CampaignState& campaign, const std::string& key)
{
    const auto found = campaign.regionChanges.find(key);
    return found != campaign.regionChanges.end() && found->second.is_object() && found->second.value("visited", false);
}

int CountOf(const std::map<std::string, int>& in, const std::string& key)
{
    const auto it = in.find(key);
    return it == in.end() ? 0 : std::max(it->second, 0);
}

} // namespace

std::vector<const CampaignState::Contract*> ShipTerminal::ContractRows(const CampaignState& campaign)
{
    // Those taken on first, then those on offer, each newest first
    std::vector<const CampaignState::Contract*> rows;
    for (const CampaignState::Contract& contract : campaign.contracts)
    {
        if (!contract.Closed())
        {
            rows.push_back(&contract);
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const CampaignState::Contract* a, const CampaignState::Contract* b)
                     { return a->status != b->status ? a->status == CampaignState::Contract::Status::Accepted : a->offered > b->offered; });
    return rows;
}

std::vector<const CampaignState::LogEntry*> ShipTerminal::LeadRows(const CampaignState& campaign)
{
    std::vector<const CampaignState::LogEntry*> rows;
    for (auto it = campaign.log.rbegin(); it != campaign.log.rend(); ++it)
    {
        if (it->kind == "lead")
        {
            rows.push_back(&*it);
        }
    }
    // Those not yet been to first
    std::stable_sort(rows.begin(), rows.end(), [&campaign](const CampaignState::LogEntry* a, const CampaignState::LogEntry* b)
                     { return !Visited(campaign, a->subject) && Visited(campaign, b->subject); });
    return rows;
}

std::vector<std::pair<std::string, int>> ShipTerminal::CargoRows(const CampaignState& campaign)
{
    std::vector<std::pair<std::string, int>> rows;
    for (const auto& [key, count] : campaign.cargo)
    {
        if (count > 0)
        {
            rows.push_back({key, count});
        }
    }
    return rows;
}

std::vector<int> ShipTerminal::Entries(const CampaignState& campaign, Page page, std::vector<std::string>* headings) const
{
    std::vector<int> entries;
    std::vector<std::string> names;
    const auto under = [&](const std::string& name)
    {
        if (names.empty() || names.back() != name)
        {
            names.push_back(name);
            entries.push_back(-static_cast<int>(names.size()));
        }
    };
    if (m_armoury != nullptr && page == Page::Refit)
    {
        const std::vector<ArmouryRules::Upgrade>& upgrades = m_armoury->Upgrades();
        for (const char* group : {"ship", "rooms", "crew"})
        {
            for (int i = 0; i < static_cast<int>(upgrades.size()); ++i)
            {
                const ArmouryRules::Upgrade& upgrade = upgrades[static_cast<size_t>(i)];
                // A room's system only once its module is in a slot
                const ArmouryRules::Module* needed = m_armoury->Needed(upgrade.key);
                if (upgrade.group == group && (needed == nullptr || campaign.Modules(needed->key) > 0))
                {
                    under(Up(group));
                    entries.push_back(i);
                }
            }
        }
    }
    else if (m_armoury != nullptr && page == Page::Stores)
    {
        // Under their headings, in the order the headings first come
        const std::vector<ArmouryRules::Good>& goods = m_armoury->Goods();
        const std::string wanted = Up(m_search);
        std::vector<std::string> groups;
        for (const ArmouryRules::Good& good : goods)
        {
            if (std::find(groups.begin(), groups.end(), good.group) == groups.end())
            {
                groups.push_back(good.group);
            }
        }
        for (const std::string& group : groups)
        {
            for (int i = 0; i < static_cast<int>(goods.size()); ++i)
            {
                const ArmouryRules::Good& good = goods[static_cast<size_t>(i)];
                if (good.group != group)
                {
                    continue;
                }
                const std::string name = !good.name.empty() ? good.name : m_nameOf ? m_nameOf(good.key) : good.key;
                if (!wanted.empty() && Up(name).find(wanted) == std::string::npos && Up(group).find(wanted) == std::string::npos)
                {
                    continue;
                }
                under(Up(group));
                entries.push_back(i);
            }
        }
    }
    else if (m_armoury != nullptr && page == Page::Suit)
    {
        const std::vector<ArmouryRules::SuitThing>& things = m_armoury->SuitThings();
        for (int i = 0; i < static_cast<int>(things.size()); ++i)
        {
            const std::string& key = things[static_cast<size_t>(i)].key;
            under(Up(key.substr(0, key.find(':'))));
            entries.push_back(i);
        }
    }
    else if (m_armoury != nullptr && page == Page::Guns)
    {
        const std::vector<ArmouryRules::GunThing>& things = m_armoury->GunThings();
        for (int i = 0; i < static_cast<int>(things.size()); ++i)
        {
            under(Up(things[static_cast<size_t>(i)].name));
            entries.push_back(i);
        }
    }
    if (headings != nullptr)
    {
        *headings = std::move(names);
    }
    return entries;
}

int ShipTerminal::RowCount(const CampaignState& campaign, Page page) const
{
    switch (page)
    {
    case Page::Contracts: return static_cast<int>(ContractRows(campaign).size());
    case Page::Leads: return static_cast<int>(LeadRows(campaign).size());
    case Page::Cargo: return static_cast<int>(CargoRows(campaign).size());
    case Page::Stores:
    case Page::Refit:
    case Page::Suit:
    case Page::Guns: return static_cast<int>(Entries(campaign, page).size());
    case Page::Modules: return m_armoury != nullptr ? static_cast<int>(m_armoury->Modules().size()) : 0;
    case Page::Yard: return static_cast<int>(m_yard.size());
    case Page::Fitting: return Slots(campaign);
    case Page::Paint: return kPainted;
    case Page::Make: return static_cast<int>(Recipes().size());
    case Page::Analyse: return static_cast<int>(m_samples.size());
    case Page::Record: return static_cast<int>(campaign.history.size());
    case Page::Ship:
    case Page::Debrief:
    case Page::Count: break;
    }
    return 0;
}

void ShipTerminal::SetSearch(std::string text, bool typing)
{
    std::string kept;
    for (const char c : text)
    {
        if (c >= 32 && c < 127 && kept.size() < kSearchLetters)
        {
            kept.push_back(c);
        }
    }
    m_search = std::move(kept);
    m_typing = typing;
}

const ShipTerminal::YardShip* ShipTerminal::Flown(const CampaignState& campaign) const
{
    const auto it = std::find_if(m_yard.begin(), m_yard.end(), [&](const YardShip& ship) { return ship.id == campaign.ship; });
    return it != m_yard.end() ? &*it : nullptr;
}

int ShipTerminal::Slots(const CampaignState& campaign) const
{
    const YardShip* ship = Flown(campaign);
    return ship != nullptr ? ship->slots : 0;
}

// Linear: greys, earths, greens, blues, reds and the bright ones of warning paint
const std::array<glm::vec3, 24> ShipTerminal::kPaints{{
    {0.62f, 0.61f, 0.57f}, {0.4f, 0.41f, 0.41f},  {0.26f, 0.27f, 0.285f}, {0.15f, 0.155f, 0.165f}, {0.09f, 0.095f, 0.1f},  {0.035f, 0.037f, 0.04f},
    {0.5f, 0.43f, 0.3f},   {0.3f, 0.235f, 0.15f}, {0.14f, 0.09f, 0.055f}, {0.2f, 0.21f, 0.1f},     {0.1f, 0.135f, 0.07f},  {0.035f, 0.075f, 0.05f},
    {0.2f, 0.29f, 0.33f},  {0.09f, 0.17f, 0.23f}, {0.035f, 0.08f, 0.17f}, {0.02f, 0.035f, 0.08f},  {0.05f, 0.22f, 0.22f},  {0.09f, 0.4f, 0.36f},
    {0.36f, 0.06f, 0.035f}, {0.17f, 0.03f, 0.025f}, {0.75f, 0.21f, 0.03f}, {0.92f, 0.52f, 0.14f},   {0.85f, 0.66f, 0.08f},  {0.82f, 0.82f, 0.8f},
}};

glm::vec3& ShipTerminal::PaintOf(CampaignState::Colors& colors, int part)
{
    switch (part)
    {
    case 0: return colors.primary;
    case 1: return colors.secondary;
    case 2: return colors.accent;
    case 3: return colors.shuttleHull;
    default: return colors.shuttleTrim;
    }
}

void ShipTerminal::PutPaint(CampaignState::Colors& colors, int press)
{
    const int part = PaintedPart(press);
    if (part == kPattern)
    {
        colors.pattern = std::clamp(press & 0xFFFFFF, 0, HullPattern::kCount - 1);
    }
    else if (part >= 0 && part < kPainted)
    {
        PaintOf(colors, part) = PaintedColour(press);
    }
}

int ShipTerminal::PaintPress(int part, const glm::vec3& linear)
{
    const glm::ivec3 shown = glm::ivec3(glm::round(glm::sqrt(glm::clamp(linear, 0.0f, 1.0f)) * 255.0f));
    return (part << 24) | (shown.r << 16) | (shown.g << 8) | shown.b;
}

glm::vec3 ShipTerminal::PaintedColour(int press)
{
    const glm::vec3 shown = glm::vec3(static_cast<float>((press >> 16) & 0xFF), static_cast<float>((press >> 8) & 0xFF), static_cast<float>(press & 0xFF)) / 255.0f;
    return shown * shown;
}

std::string ShipTerminal::Does(const std::string& upgrade, int level)
{
    if (upgrade == "travel")
    {
        return level <= 0 ? "THIS SYSTEM ONLY" : std::to_string(static_cast<int>(Travel::CrossingRange(level))) + " LIGHT YEARS";
    }
    if (upgrade == "sensors")
    {
        return std::to_string(static_cast<int>(Travel::ChartRange(level))) + " LIGHT YEARS";
    }
    if (upgrade == "hold")
    {
        return std::to_string(Armoury::HoldRoom(level)) + " SAMPLES";
    }
    if (upgrade == "medbay")
    {
        return level <= 0 ? "NONE" : level == 1 ? "TREATS CREW" : "TREATS CREW, HALF RECOVERY COST";
    }
    if (upgrade == "fabricator")
    {
        return level <= 0 ? "NONE" : level == 1 ? "BATTERIES, FLARES" : level == 2 ? "BATTERIES, FLARES, MEDKITS" : "ALL SUPPLIES";
    }
    if (upgrade == "lab" || upgrade == "armoury" || upgrade == "quarters")
    {
        return level <= 0 ? "NONE" : "FITTED";
    }
    return std::string();
}

void ShipTerminal::SetPages(std::vector<Page> pages, std::string title)
{
    if (!pages.empty())
    {
        m_pages = std::move(pages);
    }
    m_title = std::move(title);
}

ShipTerminal::View ShipTerminal::Clamped(const CampaignState& campaign, View view) const
{
    view.page = static_cast<Page>(std::min(static_cast<int>(view.page), static_cast<int>(Page::Count) - 1));
    // One of the pages it shows
    if (std::find(m_pages.begin(), m_pages.end(), view.page) == m_pages.end())
    {
        view = {m_pages.front(), 0, 0};
    }
    const int rows = RowCount(campaign, view.page);
    view.selected = std::clamp(view.selected, 0, std::max(rows - 1, 0));
    if (view.page == Page::Fitting)
    {
        // Its scroll is the module picked
        view.scroll = std::clamp(view.scroll, 0, m_armoury != nullptr ? std::max(static_cast<int>(m_armoury->Modules().size()) - 1, 0) : 0);
        if (m_armoury != nullptr && !m_armoury->Modules().empty() && CountOf(campaign.ownedModules, m_armoury->Modules()[static_cast<size_t>(view.scroll)].key) == 0)
        {
            for (int m = 0; m < static_cast<int>(m_armoury->Modules().size()); ++m)
            {
                if (CountOf(campaign.ownedModules, m_armoury->Modules()[static_cast<size_t>(m)].key) > 0)
                {
                    view.scroll = m;
                    break;
                }
            }
        }
        return view;
    }
    view.count = std::clamp(view.count, 1, kMostAtOnce);
    // Never on a heading
    if (const std::vector<int> entries = Entries(campaign, view.page); !entries.empty() && entries[static_cast<size_t>(view.selected)] < 0)
    {
        view.selected += view.selected + 1 < rows ? 1 : -1;
    }
    view.scroll = std::clamp(view.scroll, 0, std::max(rows - kRows, 0));
    return view;
}

ShipTerminal::Press ShipTerminal::WheelPress(const CampaignState& campaign, const View& view, int hoverY, bool up) const
{
    const int step = up ? -1 : 1;
    if (hoverY >= 0 && hoverY < kTop - 8)
    {
        const auto on = std::find(m_pages.begin(), m_pages.end(), view.page);
        const int next = static_cast<int>(on - m_pages.begin()) + step;
        return on != m_pages.end() && next >= 0 && next < static_cast<int>(m_pages.size())
                   ? Press{Press::Kind::Page, static_cast<int>(m_pages[static_cast<size_t>(next)])}
                   : Press{};
    }
    const int rows = RowCount(campaign, view.page);
    if (view.page == Page::Fitting)
    {
        const int row = view.selected + step;
        return row >= 0 && row < rows ? Press{Press::Kind::Select, row} : Press{};
    }
    const int to = std::clamp(view.scroll + step * 2, 0, std::max(rows - kRows, 0));
    return to != view.scroll ? Press{Press::Kind::Scroll, to} : Press{};
}

bool ShipTerminal::GrabBar(int x, int y)
{
    if (m_bar.rows <= kRows || x < m_bar.x0 || x > m_bar.x1 || y < m_bar.y0 || y > m_bar.y1)
    {
        return false;
    }
    m_held = y >= m_bar.at && y <= m_bar.at + m_bar.thumb ? y - m_bar.at : m_bar.thumb / 2;
    return true;
}

ShipTerminal::Press ShipTerminal::DragBar(int y) const
{
    const int most = m_bar.rows - kRows;
    const int run = m_bar.y1 - m_bar.y0 - m_bar.thumb;
    if (most <= 0 || run <= 0)
    {
        return {};
    }
    const float along = static_cast<float>(y - m_held - m_bar.y0) / static_cast<float>(run);
    return {Press::Kind::Scroll, std::clamp(static_cast<int>(std::lround(along * static_cast<float>(most))), 0, most)};
}

ShipTerminal::Press ShipTerminal::Hit(int x, int y) const
{
    for (auto it = m_buttons.rbegin(); it != m_buttons.rend(); ++it)
    {
        if (x >= it->x0 && x <= it->x1 && y >= it->y0 && y <= it->y1)
        {
            return it->press;
        }
    }
    if (m_wheel.shown)
    {
        const glm::vec2 from = (glm::vec2(static_cast<float>(x), static_cast<float>(y)) - kWheelAt) / kWheelRadius;
        glm::vec3 hsv = m_wheel.hsv;
        if (glm::length(from) <= 1.06f)
        {
            hsv.x = HueAt(from);
            hsv.y = std::min(glm::length(from), 1.0f);
        }
        else if (x >= kValueX0 - 4 && x <= kValueX1 + 4 && std::abs(static_cast<float>(y) - kWheelAt.y) <= kWheelRadius + 6.0f)
        {
            hsv.z = std::clamp((kWheelAt.y + kWheelRadius - static_cast<float>(y)) / (2.0f * kWheelRadius), 0.08f, 0.95f);
        }
        else
        {
            return {};
        }
        const glm::vec3 shown = FromHsv(hsv);
        return {Press::Kind::Paint, PaintPress(m_wheel.part, shown * shown)};
    }
    return {};
}

void ShipTerminal::DrawIdle(ScreenCanvas& canvas, const std::string& under)
{
    m_buttons.clear();
    m_pictureComing = false;
    m_moving = false;
    canvas.Clear(kBack);
    const std::string title = Up(m_title);
    const int wide = canvas.TextWidth(title.c_str(), 5);
    const int x = (kWide - wide) / 2;
    canvas.Text(x, kHigh / 2 - 30, title.c_str(), kDim, 5);
    canvas.Fill(static_cast<float>(x), static_cast<float>(kHigh / 2 + 20), static_cast<float>(x + wide), static_cast<float>(kHigh / 2 + 23), kAmber);
    if (!under.empty())
    {
        const std::string line = Up(under);
        canvas.Text((kWide - canvas.TextWidth(line.c_str(), 4)) / 2, kHigh / 2 + 48, line.c_str(), kAmber, 4);
    }
}

void ShipTerminal::Draw(ScreenCanvas& canvas, const CampaignState& campaign, const View& shown, const Words& words, int hoverX, int hoverY)
{
    using Status = CampaignState::Contract::Status;
    m_buttons.clear();
    m_pictureComing = false;
    m_moving = false;
    const std::map<std::string, double> before = std::move(m_pictured);
    m_pictured.clear();
    const View view = Clamped(campaign, shown);
    const auto over = [&](int x0, int y0, int x1, int y1) { return hoverX >= x0 && hoverX <= x1 && hoverY >= y0 && hoverY <= y1; };
    const auto box = [&](int x0, int y0, int x1, int y1, Rgb colour)
    { canvas.Box(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1), static_cast<float>(y1), colour); };
    const auto fill = [&](int x0, int y0, int x1, int y1, Rgb colour)
    { canvas.Fill(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1), static_cast<float>(y1), colour); };
    const auto panel = [&](int x0, int y0, int x1, int y1)
    {
        fill(x0, y0, x1, y1, kPanel);
        box(x0, y0, x1, y1, kFaint);
    };
    const auto rule = [&](int x0, int x1, int at) { fill(x0, at, x1, at + 1, kFaint); };
    const auto text = [&](int x, int at, const std::string& line, Rgb colour, int scale = 2) { canvas.Text(x, at, Up(line).c_str(), colour, scale); };
    const auto right = [&](int x, int at, const std::string& line, Rgb colour, int scale = 2)
    {
        const std::string up = Up(line);
        canvas.Text(x - canvas.TextWidth(up.c_str(), scale), at, up.c_str(), colour, scale);
    };
    const auto centred = [&](int x0, int x1, int at, const std::string& line, Rgb colour, int scale = 2)
    {
        const std::string up = Up(line);
        canvas.Text((x0 + x1 - canvas.TextWidth(up.c_str(), scale)) / 2, at, up.c_str(), colour, scale);
    };
    // A button: lit under the pointer, and what pressing it asks
    const auto button = [&](int x0, int y0, int x1, int y1, const std::string& label, Press press, bool strong)
    {
        const bool hot = over(x0, y0, x1, y1);
        fill(x0, y0, x1, y1, strong ? (hot ? kAmber : kPicked) : hot ? kHot : kPanel);
        box(x0, y0, x1, y1, strong ? kAmber : hot ? kDim : kFaint);
        centred(x0, x1, (y0 + y1) / 2 - 7, label, strong ? (hot ? kBack : kAmber) : kText);
        m_buttons.push_back({x0, y0, x1, y1, press});
    };

    m_wheel.shown = false;
    m_bar.rows = 0;
    canvas.Clear(kBack);
    // Along the top
    fill(0, 0, kWide, 40, kHeader);
    text(16, 13, m_title, kAmber);
    right(kWide - 16, 13, Credits(campaign.credits), kCredits);
    // A price, in red where it is more than there is
    const auto costs = [&](int64_t price) { return campaign.credits >= price ? kCredits : kRed; };
    // The pages it has, as tabs
    static const std::array<const char*, static_cast<size_t>(Page::Count)> kPageNames{"CONTRACTS", "FINDINGS", "REPORT", "CARGO", "SHIP",    "SLOTS",
                                                                                      "RECORD",    "STORES",   "SYSTEMS", "SUITS", "ATTACHMENTS", "SHIPS", "MODULES", "PAINT",
                                                                                      "FABRICATE", "ANALYZE"};
    const int across = static_cast<int>(m_pages.size());
    const int stride = std::min((kWide - 32 + 6) / std::max(across, 1), 220);
    for (int i = 0; i < across; ++i)
    {
        const Page page = m_pages[static_cast<size_t>(i)];
        const int x0 = 16 + i * stride;
        const int x1 = x0 + stride - 6;
        const bool on = view.page == page;
        const bool hot = over(x0, 50, x1, 84);
        fill(x0, 50, x1, 84, on ? kPicked : hot ? kHot : kPanel);
        box(x0, 50, x1, 84, on ? kAmber : kFaint);
        const int open = page == Page::Contracts ? RowCount(campaign, page) : 0;
        centred(x0, x1, 60, kPageNames[static_cast<size_t>(page)] + (open > 0 ? " " + std::to_string(open) : std::string()), on ? kAmber : open > 0 ? kText : kDim);
        m_buttons.push_back({x0, 50, x1, 84, {Press::Kind::Page, static_cast<int>(page)}});
    }

    // Down the right edge of a list longer than there is room for
    const auto bar = [&](int edge, int count)
    {
        if (count <= kRows)
        {
            return;
        }
        m_bar = {edge - 14, edge, kTop + 6, kBottom - 6, count, 0, 0};
        const int track = m_bar.y1 - m_bar.y0;
        m_bar.thumb = std::max(track * kRows / count, 28);
        m_bar.at = m_bar.y0 + (track - m_bar.thumb) * view.scroll / (count - kRows);
        const bool hot = over(m_bar.x0, m_bar.y0, m_bar.x1, m_bar.y1);
        fill(edge - 11, m_bar.y0, edge - 4, m_bar.y1, kFaint);
        fill(edge - 11, m_bar.at, edge - 4, m_bar.at + m_bar.thumb, hot ? kAmber : kDim);
    };
    // The list down the left
    std::vector<std::string> headings;
    const std::vector<int> entries = Entries(campaign, view.page, &headings);
    const auto list = [&](int count, const std::function<void(int row, int x, int x1, int y)>& draw)
    {
        panel(kListX0, kTop, kListX1, kBottom);
        const int edge = kListX1 - (count > kRows ? 16 : 6);
        for (int i = 0; i < kRows && view.scroll + i < count; ++i)
        {
            const int row = view.scroll + i;
            const int y0 = kTop + 6 + i * kRowHigh;
            const int y1 = y0 + kRowHigh - 5;
            if (!entries.empty() && entries[static_cast<size_t>(row)] < 0)
            {
                // A heading over the rows under it
                const std::string& heading = headings[static_cast<size_t>(-1 - entries[static_cast<size_t>(row)])];
                text(kListX0 + 14, y1 - 22, heading, kAmber);
                rule(kListX0 + 22 + canvas.TextWidth(heading.c_str(), 2), edge - 8, y1 - 14);
                continue;
            }
            const bool picked = row == view.selected;
            if (picked || over(kListX0 + 6, y0, edge, y1))
            {
                fill(kListX0 + 6, y0, edge, y1, picked ? kPicked : kHot);
            }
            if (picked)
            {
                fill(kListX0 + 6, y0, kListX0 + 10, y1, kAmber);
            }
            draw(row, kListX0 + 20, edge - 8, y0 + 8);
            m_buttons.push_back({kListX0 + 6, y0, edge, y1, {Press::Kind::Select, row}});
        }
        bar(kListX1, count);
    };
    constexpr int kRowLetters = (kListX1 - 24 - kListX0 - 20) / kLetter;
    // The details down the right, a line after another from the top
    constexpr int kX = kDetailX0 + kIn;
    constexpr int kX1 = kDetailX1 - kIn;
    constexpr int kLetters = (kX1 - kX) / kLetter;
    int y = kTop + 18;
    const auto details = [&] { panel(kDetailX0, kTop, kDetailX1, kBottom); };
    // Its name: big where it fits on a line, or on two of the usual size
    const auto heading = [&](const std::string& title)
    {
        const std::string up = Up(title);
        if (canvas.TextWidth(up.c_str(), 3) <= kX1 - kX)
        {
            text(kX, y, up, kAmber, 3);
            y += 30;
            return;
        }
        for (const std::string& line : Wrap(up, kLetters))
        {
            text(kX, y, line, kAmber);
            y += kLine;
        }
        y += 4;
    };
    const auto para = [&](const std::string& body, Rgb colour, int most, int width = 0)
    {
        int n = 0;
        for (const std::string& line : Wrap(Up(body), width > 0 ? width : kLetters))
        {
            if (n++ >= most)
            {
                break;
            }
            text(kX, y, line, colour);
            y += kLine;
        }
    };
    // What something is, and how much
    const auto field = [&](const std::string& label, const std::string& value, Rgb colour = kText)
    {
        constexpr int kOn = 204;
        text(kX, y, label, kDim);
        for (const std::string& line : Wrap(Up(value), (kX1 - kX - kOn) / kLetter))
        {
            text(kX + kOn, y, line, colour);
            y += kLine;
        }
        y += 4;
    };
    // A system's whole ladder: its workshop steps, then the steps its modules add (green)
    const auto stepCount = [&](const ArmouryRules::Upgrade& upgrade)
    {
        int count = static_cast<int>(upgrade.tiers.size());
        for (const ArmouryRules::Module& module : m_armoury->Modules())
        {
            count += module.raises == upgrade.key ? module.most : 0;
        }
        return count;
    };
    // As far as this ship can take a system: its workshop steps (amber), then its modules' (green)
    const auto ladder = [&](int x, int at, const ArmouryRules::Upgrade& upgrade)
    {
        const int hull = std::min(m_armoury->Ceiling(campaign, upgrade.key), static_cast<int>(upgrade.tiers.size()));
        const int had = campaign.Upgrade(upgrade.key);
        for (int i = 0; i < hull; ++i)
        {
            const int x0 = x + i * 22;
            i < had ? fill(x0, at, x0 + 16, at + 13, kAmber) : box(x0, at, x0 + 16, at + 13, kDim);
        }
        int i = hull;
        for (const ArmouryRules::Module& module : m_armoury->Modules())
        {
            for (int k = 0; module.raises == upgrade.key && !module.needed && k < module.most; ++k, ++i)
            {
                const int x0 = x + i * 22 + 8;
                k < campaign.Modules(module.key) ? fill(x0, at, x0 + 16, at + 13, kGreen) : box(x0, at, x0 + 16, at + 13, kGreenDim);
            }
        }
    };
    // What the page is about, turning, in a frame of its own
    const auto turning = [&](const std::string& what, int left, int top, int rightEdge, int bottom)
    {
        const ScreenModel* model = words.picture ? words.picture(what) : nullptr;
        if (model == nullptr || model->Empty())
        {
            return model;
        }
        fill(left, top, rightEdge, bottom, Rgb{9, 13, 16});
        box(left, top, rightEdge, bottom, kFaint);
        const auto had = before.find(what);
        double begun = had != before.end() ? had->second : -1.0;
        if (had == before.end())
        {
            model->Restart();
        }
        const double since = begun < 0.0 || words.seconds < begun ? 0.0 : words.seconds - begun;
        const float in = std::clamp(static_cast<float>(since) / 0.25f, 0.0f, 1.0f);
        const bool drawn = model->Draw(canvas, left + 3, top + 3, rightEdge - 3, bottom - 3, static_cast<float>(since) * 0.7f + 0.6f, in * in * (3.0f - 2.0f * in));
        m_pictureComing = m_pictureComing || !drawn;
        if (begun < 0.0 && drawn)
        {
            begun = words.seconds;
        }
        m_pictured[what] = begun;
        m_moving = true;
        return model;
    };
    // At the foot of the details
    const auto action = [&](const std::string& label, Press press) { button(kX, kBottom - 52, kX1, kBottom - 12, label, press, true); };
    const auto note = [&](const std::string& line, Rgb colour) { centred(kDetailX0, kDetailX1, kBottom - 39, line, colour); };
    const auto thingName = [&](const std::string& thing) { return words.thingName ? words.thingName(thing) : thing; };

    switch (view.page)
    {
    case Page::Contracts:
    {
        const std::vector<const CampaignState::Contract*> rows = ContractRows(campaign);
        const auto hazard = [&](const CampaignState::Contract& c) { return std::clamp(words.risk ? words.risk(c.system, c.body, c.region) : 1, 1, 5); };
        const auto worse = [&](int level) { return level >= 4 ? kRed : level >= 3 ? kAmber : kGreen; };
        list(static_cast<int>(rows.size()),
             [&](int row, int x, int x1, int at)
             {
                 const CampaignState::Contract& c = *rows[static_cast<size_t>(row)];
                 const bool taken = c.status == Status::Accepted;
                 text(x, at, Fit(Up(words.area(c.system, c.body, c.region)), kRowLetters), kText);
                 text(x, at + 21, Money(c.reward) + " CR" + (c.thing.empty() ? "" : c.thing.rfind("module:", 0) == 0 ? " + MODULE" : " + PART"), kGreen);
                 right(x1, at + 21, taken ? "ACCEPTED" : "HAZARD " + std::to_string(hazard(c)), taken ? kAmber : worse(hazard(c)));
             });
        details();
        if (rows.empty())
        {
            text(kX, y, "NO CONTRACTS AVAILABLE", kDim);
            break;
        }
        const CampaignState::Contract& c = *rows[static_cast<size_t>(view.selected)];
        const int taken = static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const CampaignState::Contract* other) { return other->status == Status::Accepted; }));
        heading(words.area(c.system, c.body, c.region));
        para(words.world(c.system, c.body), kDim, 1);
        y += 6;
        para(words.wanted(c.kind), kText, 2);
        y += 8;
        // The world it is on, and the way there beside it
        constexpr int kGlobe = 172;
        turning("planet:" + std::to_string(c.system) + ":" + std::to_string(c.body) + ":" + std::to_string(c.region), kX1 - kGlobe, y, kX1, y + kGlobe);
        const int under = y + kGlobe + 14;
        rule(kX, kX1 - kGlobe - 14, y);
        y += 10;
        // Kept clear of the picture beside it
        const auto fact = [&](const std::string& label, const std::string& value, Rgb colour = kText)
        {
            constexpr int kOn = 158;
            text(kX, y, label, kDim);
            for (const std::string& line : Wrap(Up(value), (kX1 - kGlobe - 14 - kX - kOn) / kLetter))
            {
                text(kX + kOn, y, line, colour);
                y += kLine;
            }
        };
        {
            const int level = hazard(c);
            for (int i = 0; i < 5; ++i)
            {
                const int x0 = kX + 158 + i * 22;
                i < level ? fill(x0, y, x0 + 16, y + 13, worse(level)) : box(x0, y, x0 + 16, y + 13, kFaint);
            }
            text(kX + 158 + 5 * 22 + 6, y, std::to_string(level) + " OF 5", worse(level));
            text(kX, y, "HAZARD CLASS", kDim);
            y += kLine;
        }
        if (words.facts)
        {
            for (const auto& [label, value] : words.facts(c.system, c.body, c.region))
            {
                fact(label, value);
            }
        }
        if (words.journey)
        {
            const auto [distance, time] = words.journey(c.system, c.body);
            fact("DISTANCE", distance);
            fact("TRAVEL TIME", time);
        }
        if (c.status == Status::Offered && c.until > 0.0)
        {
            fact("OFFER CLOSES", Left(c.until - campaign.clock));
        }
        if (!c.after.empty())
        {
            fact("FOLLOWS", c.after);
        }
        // What it pays, in a frame of its own
        {
            const int y0 = std::max({kBottom - 222, under, y + 8});
            const int y1 = kBottom - 64;
            fill(kX, y0, kX1, y1, Rgb{9, 22, 17});
            box(kX, y0, kX1, y1, Rgb{38, 84, 60});
            text(kX + 14, y0 + 12, "PAYMENT", kDim);
            text(kX + 14, y0 + 36, Credits(c.reward), kGreen, 3);
            int at = y0 + 72;
            const bool thing = !c.thing.empty();
            if (thing)
            {
                const std::string key = c.thing.substr(c.thing.find(':') + 1);
                turning((c.thing.rfind("module:", 0) == 0 ? "module:" : "good:") + key, kX1 - 168, y0 + 10, kX1 - 10, y1 - 10);
                text(kX + 14, at, "+ " + thingName(c.thing), kGreen);
                at += 26;
            }
            if (!c.bonus.empty())
            {
                text(kX + 14, at, "BONUS " + Money(c.bonusPay), kCredits);
                at += 22;
                const int room = ((thing ? kX1 - 180 : kX1 - 14) - kX - 14) / kLetter;
                for (const std::string& line : Wrap(Up(words.term ? words.term(c.bonus) : c.bonus), room))
                {
                    if (at <= y1 - 16)
                    {
                        text(kX + 14, at, line, kText);
                    }
                    at += kLine;
                }
            }
        }
        const std::string hands = "ACCEPTED " + std::to_string(taken) + ", MAXIMUM " + std::to_string(words.atOnce);
        if (c.status == Status::Accepted)
        {
            if (c.set >= 0)
            {
                note("ACCEPTED", kAmber);
            }
            else
            {
                text(kX, kBottom - 39, hands, kAmber);
                button(kX1 - 190, kBottom - 52, kX1, kBottom - 12, "GIVE UP", {Press::Kind::GiveUp, static_cast<int>(c.id)}, false);
            }
        }
        else if (taken >= words.atOnce)
        {
            note(hands, kDim);
        }
        else
        {
            text(kX, kBottom - 39, hands, kDim);
            button(kX1 - 230, kBottom - 52, kX1, kBottom - 12, "ACCEPT CONTRACT", {Press::Kind::Accept, static_cast<int>(c.id)}, true);
        }
        break;
    }

    case Page::Leads:
    {
        const std::vector<const CampaignState::LogEntry*> rows = LeadRows(campaign);
        list(static_cast<int>(rows.size()),
             [&](int row, int x, int, int at)
             {
                 const CampaignState::LogEntry& e = *rows[static_cast<size_t>(row)];
                 text(x, at, Fit(Up(e.title), kRowLetters), Visited(campaign, e.subject) ? kDim : kText);
                 text(x, at + 21, Stamp(e.time), kDim);
             });
        details();
        if (rows.empty())
        {
            text(kX, y, "NO FINDINGS", kDim);
            break;
        }
        const CampaignState::LogEntry& e = *rows[static_cast<size_t>(view.selected)];
        heading(e.title);
        para(Stamp(e.time), kDim, 1);
        y += 14;
        para(e.text, kText, 16);
        break;
    }

    case Page::Cargo:
    {
        const std::vector<std::pair<std::string, int>> rows = CargoRows(campaign);
        const auto name = [&](const std::string& key) { return words.resourceName ? words.resourceName(key) : key; };
        const auto value = [&](const std::string& key) { return static_cast<int64_t>(words.resourceValue ? words.resourceValue(key) : 0); };
        list(static_cast<int>(rows.size()),
             [&](int row, int x, int x1, int at)
             {
                 const auto& [key, count] = rows[static_cast<size_t>(row)];
                 text(x, at, Fit(Up(name(key)), kRowLetters), kText);
                 text(x, at + 21, std::to_string(count), kDim);
                 right(x1, at + 21, Money(value(key) * count) + " CR", kCredits);
             });
        details();
        int64_t total = 0;
        int units = 0;
        for (const auto& [key, count] : rows)
        {
            total += value(key) * count;
            units += count;
        }
        const int room = Armoury::HoldRoom(m_armoury != nullptr ? m_armoury->Level(campaign, "hold") : 0);
        if (rows.empty())
        {
            text(kX, y, "HOLD EMPTY", kDim);
            y += 30;
            field("CAPACITY", std::to_string(room));
            break;
        }
        const auto& [key, count] = rows[static_cast<size_t>(view.selected)];
        heading(name(key));
        turning("good:" + key, kX, y + 4, kX1, y + 164);
        y += 184;
        field("IN HOLD", std::to_string(count));
        field("SELLS FOR", Money(value(key)) + " CR EACH", kCredits);
        if (const std::string use = words.resourceUse ? words.resourceUse(key) : std::string(); !use.empty())
        {
            field("USED FOR", use);
        }
        y += 4;
        rule(kX, kX1, y);
        y += 14;
        field("HOLD", std::to_string(units) + " OF " + std::to_string(room));
        field("TOTAL VALUE", Credits(total), kGreen);
        if (words.canSell && words.canSell())
        {
            action("SELL ALL", {Press::Kind::Sell, 0});
        }
        break;
    }

    case Page::Ship:
    {
        const YardShip* ship = Flown(campaign);
        if (ship == nullptr || m_armoury == nullptr)
        {
            break;
        }
        constexpr int kMiddle = 520;
        panel(kListX0, kTop, kMiddle, kBottom);
        turning("ship:" + ship->id + ":" + std::to_string(campaign.colors.pattern), kListX0 + 10, kTop + 10, kMiddle - 10, kTop + 206);
        y = kTop + 222;
        for (const std::string& line : Wrap(Up(ship->name), (kMiddle - kListX0 - 2 * kIn) / kLetter))
        {
            text(kListX0 + kIn, y, line, kAmber);
            y += kLine;
        }
        text(kListX0 + kIn, y, Fit(Up(ship->maker), (kMiddle - kListX0 - 2 * kIn) / kLetter), kDim);
        y += 32;
        int used = 0;
        for (const auto& [key, count] : campaign.cargo)
        {
            used += count;
        }
        const auto figure = [&](const char* label, const std::string& value)
        {
            text(kListX0 + kIn, y, label, kDim);
            constexpr int kOn = 150;
            for (const std::string& line : Wrap(Up(value), (kMiddle - kListX0 - 2 * kIn - kOn) / kLetter))
            {
                text(kListX0 + kIn + kOn, y, line, kText);
                y += kLine;
            }
            y += 4;
        };
        const int drive = m_armoury->Level(campaign, "travel");
        const int minutes = ship->FlightMinutes(drive);
        figure("FLIGHT TIME", std::to_string(minutes) + (minutes == 1 ? " MINUTE" : " MINUTES") + " BETWEEN PLANETS");
        figure("RANGE", drive <= 0 ? Does("travel", drive) : "STARS WITHIN " + Does("travel", drive));
        figure("STAR MAP", "STARS WITHIN " + Does("sensors", m_armoury->Level(campaign, "sensors")));
        figure("CARGO", std::to_string(used) + " OF " + Does("hold", m_armoury->Level(campaign, "hold")));
        figure("SHUTTLE", "LIFTS OFF IN " + std::to_string(30 - 10 * std::clamp(campaign.Upgrade("shuttle"), 0, 2)) + " SECONDS");
        figure("MEDBAY", Does("medbay", m_armoury->Level(campaign, "medbay")));

        constexpr int kSide = kMiddle + 14;
        constexpr int kSideLetters = (kDetailX1 - kSide - 2 * kIn) / kLetter;
        panel(kSide, kTop, kDetailX1, kBottom);
        y = kTop + 18;
        text(kSide + kIn, y, "SYSTEMS", kAmber);
        y += 26;
        for (const ArmouryRules::Upgrade& upgrade : m_armoury->Upgrades())
        {
            if (const ArmouryRules::Module* needed = m_armoury->Needed(upgrade.key); needed != nullptr && campaign.Modules(needed->key) == 0)
            {
                continue;
            }
            text(kSide + kIn, y, upgrade.name, kText);
            int added = 0;
            for (const ArmouryRules::Module& module : m_armoury->Modules())
            {
                added += module.raises == upgrade.key && !module.needed ? module.most : 0;
            }
            const int width = (std::min(m_armoury->Ceiling(campaign, upgrade.key), static_cast<int>(upgrade.tiers.size())) + added) * 22 - 6 + (added > 0 ? 8 : 0);
            ladder(kDetailX1 - kIn - width, y, upgrade);
            y += 21;
        }
        y += 8;
        rule(kSide + kIn, kDetailX1 - kIn, y);
        y += 14;
        const auto fitted = std::count_if(campaign.modules.begin(), campaign.modules.end(), [](const std::string& key) { return !key.empty(); });
        text(kSide + kIn, y, "SLOTS", kAmber);
        right(kDetailX1 - kIn, y, std::to_string(fitted) + " OF " + std::to_string(ship->slots), kText);
        y += 24;
        constexpr int kHalf = (kDetailX1 - kSide - 2 * kIn) / 2;
        for (int slot = 0; slot < ship->slots; ++slot)
        {
            const ArmouryRules::Module* module = slot < static_cast<int>(campaign.modules.size()) ? m_armoury->FindModule(campaign.modules[static_cast<size_t>(slot)]) : nullptr;
            text(kSide + kIn + (slot % 2) * kHalf, y, std::to_string(slot + 1) + " " + Fit(Up(module != nullptr ? module->name : "Empty"), kHalf / kLetter - 3),
                 module != nullptr ? kText : kDim);
            y += slot % 2 == 1 || slot + 1 == ship->slots ? 21 : 0;
        }
        std::string parts;
        for (const auto& [key, count] : campaign.components)
        {
            if (count > 0)
            {
                parts += (parts.empty() ? "" : ", ") + std::to_string(count) + " " + thingName("part:" + key);
            }
        }
        if (!parts.empty())
        {
            y += 8;
            text(kSide + kIn, y, "PARTS HELD", kAmber);
            y += 24;
            for (const std::string& line : Wrap(Up(parts), kSideLetters))
            {
                if (y > kBottom - 18)
                {
                    break;
                }
                text(kSide + kIn, y, line, kText);
                y += kLine;
            }
        }
        break;
    }

    case Page::Fitting:
    {
        // The crew's ship from above with her slots marked on her
        if (m_armoury == nullptr || m_armoury->Modules().empty())
        {
            break;
        }
        constexpr int kShipX1 = 600;
        constexpr int kShipY1 = kTop + 320;
        constexpr int kSideX0 = 614;
        constexpr int kSideLetters = (kDetailX1 - kSideX0 - 2 * kIn) / kLetter;
        const int slots = Slots(campaign);
        const auto fitted = [&](int slot) -> const ArmouryRules::Module*
        { return slot < static_cast<int>(campaign.modules.size()) ? m_armoury->FindModule(campaign.modules[static_cast<size_t>(slot)]) : nullptr; };
        panel(kListX0, kTop, kShipX1, kBottom);
        const ScreenModel* ship = turning("slots", kListX0 + 8, kTop + 8, kShipX1 - 8, kShipY1);
        for (int i = 0; i < slots && i < static_cast<int>(words.slots.size()); ++i)
        {
            float at[2];
            if (ship == nullptr || !ship->Where(words.slots[static_cast<size_t>(i)], kShipX1 - kListX0 - 22, kShipY1 - kTop - 14, at[0], at[1]))
            {
                break;
            }
            const int x = kListX0 + 11 + static_cast<int>(at[0]);
            const int at1 = kTop + 11 + static_cast<int>(at[1]);
            const bool picked = i == view.selected;
            const bool full = fitted(i) != nullptr;
            const bool hot = over(x - 17, at1 - 15, x + 17, at1 + 15);
            fill(x - 17, at1 - 15, x + 17, at1 + 15, picked ? kAmber : full ? kAmberDim : hot ? Rgb{40, 50, 56} : kPanel);
            box(x - 17, at1 - 15, x + 17, at1 + 15, picked || hot || full ? kAmber : kDim);
            centred(x - 17, x + 19, at1 - 7, std::to_string(i + 1), picked ? kBack : full ? kAmber : kText);
            m_buttons.push_back({x - 17, at1 - 15, x + 17, at1 + 15, {Press::Kind::Select, i}});
        }
        static const std::array<std::pair<const char*, const char*>, 5> kFigures{
            {{"RANGE", "travel"}, {"STAR MAP", "sensors"}, {"CARGO", "hold"}, {"MEDBAY", "medbay"}, {"WORKSHOP", "fabricator"}}};
        for (size_t i = 0; i < kFigures.size(); ++i)
        {
            const int at = kShipY1 + 20 + static_cast<int>(i) * 30;
            const int level = m_armoury->Level(campaign, kFigures[i].second);
            const std::string reads = Does(kFigures[i].second, level);
            if (reads != m_figures[i])
            {
                m_figuresAt[i] = m_figures[i].empty() ? -10.0 : words.seconds;
                m_figures[i] = reads;
            }
            const bool lit = words.seconds - m_figuresAt[i] >= 0.0 && words.seconds - m_figuresAt[i] < 2.0;
            m_moving = m_moving || lit;
            if (lit)
            {
                fill(kListX0 + 8, at - 6, kShipX1 - 8, at + 20, Rgb{14, 44, 28});
            }
            text(kListX0 + kIn, at, kFigures[i].first, kDim);
            text(kListX0 + kIn + 120, at, reads, lit ? kGreen : level > 0 ? kText : kDim);
        }

        panel(kSideX0, kTop, kDetailX1, kBottom);
        y = kTop + 18;
        if (slots == 0)
        {
            text(kSideX0 + kIn, y, "NO SLOTS ON THIS SHIP", kDim);
            break;
        }
        const ArmouryRules::Module* here = fitted(view.selected);
        text(kSideX0 + kIn, y, "SLOT " + std::to_string(view.selected + 1), kAmber);
        right(kDetailX1 - kIn, y, here != nullptr ? here->name : "Empty", here != nullptr ? kText : kDim);
        y += 30;
        const std::vector<ArmouryRules::Module>& modules = m_armoury->Modules();
        bool any = false;
        for (int m = 0; m < static_cast<int>(modules.size()); ++m)
        {
            const ArmouryRules::Module& module = modules[static_cast<size_t>(m)];
            if (CountOf(campaign.ownedModules, module.key) == 0)
            {
                continue;
            }
            any = true;
            const int y1 = y + 34;
            const bool picked = m == view.scroll;
            if (picked || over(kSideX0 + 6, y, kDetailX1 - 6, y1))
            {
                fill(kSideX0 + 6, y, kDetailX1 - 6, y1, picked ? kPicked : kHot);
            }
            if (picked)
            {
                fill(kSideX0 + 6, y, kSideX0 + 10, y1, kAmber);
            }
            text(kSideX0 + 20, y + 10, module.name, kText);
            std::string in;
            for (int i = 0; i < slots; ++i)
            {
                if (fitted(i) == &module)
                {
                    in += (in.empty() ? "SLOT " : ",") + std::to_string(i + 1);
                }
            }
            right(kDetailX1 - kIn, y + 10, in.empty() ? "SPARE" : in, in.empty() ? kGreen : kDim);
            m_buttons.push_back({kSideX0 + 6, y, kDetailX1 - 6, y1, {Press::Kind::Module, m}});
            y = y1 + 2;
        }
        if (!any)
        {
            text(kSideX0 + kIn, y, "NO MODULES OWNED", kDim);
            break;
        }
        // The one picked
        const ArmouryRules::Module& module = modules[static_cast<size_t>(view.scroll)];
        y += 8;
        rule(kSideX0 + kIn, kDetailX1 - kIn, y);
        y += 12;
        for (const std::string& line : Wrap(Up(module.blurb), kSideLetters))
        {
            if (y > kBottom - 96)
            {
                break;
            }
            text(kSideX0 + kIn, y, line, kDim);
            y += kLine;
        }
        const bool isHere = here == &module;
        CampaignState with = campaign;
        if (isHere)
        {
            Armoury::TakeOut(with, view.selected);
        }
        else
        {
            Armoury::PutIn(with, slots, view.selected, module.key);
        }
        const auto change = [&](const std::string& upgrade, const std::string& room)
        {
            const int now = m_armoury->Level(campaign, upgrade);
            const int then = m_armoury->Level(with, upgrade);
            if (now != then && !Does(upgrade, then).empty() && y < kBottom - 78)
            {
                y += 4;
                const std::string does = Does(upgrade, then);
                text(kSideX0 + kIn, y, Fit(does == "NONE" ? "NO " + Up(room) : does, kSideLetters), then > now ? kGreen : kRed);
                y += kLine;
            }
        };
        change(module.raises, module.name);
        if (here != nullptr && !isHere)
        {
            change(here->raises, here->name);
        }
        const auto press = [&](const std::string& label, Press wanted) { button(kSideX0 + kIn, kBottom - 52, kDetailX1 - kIn, kBottom - 12, label, wanted, true); };
        if (words.outpost.empty())
        {
            centred(kSideX0, kDetailX1, kBottom - 39, "FITTED AT AN OUTPOST", kDim);
        }
        else if (isHere)
        {
            press("REMOVE", {Press::Kind::Remove, view.selected});
        }
        else
        {
            press((campaign.Spare(module.key) > 0 ? "FIT IN SLOT " : "MOVE TO SLOT ") + std::to_string(view.selected + 1),
                  {Press::Kind::Install, view.selected * kModuleStride + view.scroll});
        }
        break;
    }

    case Page::Record:
    {
        // Every job there has been, the latest first
        panel(kListX0, kTop, kDetailX1, kBottom);
        const int count = static_cast<int>(campaign.history.size());
        if (count == 0)
        {
            centred(kListX0, kDetailX1, (kTop + kBottom) / 2 - 7, "NO JOBS ON RECORD", kDim);
            break;
        }
        constexpr int kWork = 470;
        constexpr int kCrew = 700;
        for (int i = view.scroll; i < std::min(view.scroll + kRows, count); ++i)
        {
            const CampaignState::Job& job = campaign.history[static_cast<size_t>(count - 1 - i)];
            const int y0 = kTop + 4 + (i - view.scroll) * kRowHigh;
            if (i == view.selected)
            {
                fill(kListX0 + 2, y0, kDetailX1 - 16, y0 + kRowHigh - 4, kPicked);
            }
            fill(kListX0 + 2, y0, kListX0 + 6, y0 + kRowHigh - 4, job.done ? kAmber : kRed);
            text(kListX0 + 20, y0 + 8, Fit(Up(job.place), (kWork - kListX0 - 30) / kLetter), kText);
            text(kListX0 + 20, y0 + 29, Fit(Up(job.world), (kWork - kListX0 - 30) / kLetter), kDim);
            text(kWork, y0 + 8, Fit(Up(job.work), (kCrew - kWork - 10) / kLetter), kText);
            text(kWork, y0 + 29, Stamp(job.time), kDim);
            const int lost = job.crew - job.back;
            text(kCrew, y0 + 8, lost > 0 ? std::to_string(lost) + " LOST" : "ALL BACK", lost > 0 ? kRed : kDim);
            right(kDetailX1 - 24, y0 + 8, job.paid > 0 ? Money(job.paid) : "NOT PAID", job.paid > 0 ? kGreen : kDim);
            right(kDetailX1 - 24, y0 + 29, job.done ? "DONE" : "NOT DONE", job.done ? kDim : kRed);
            m_buttons.push_back({kListX0 + 2, y0, kDetailX1 - 16, y0 + kRowHigh - 4, {Press::Kind::Select, i}});
        }
        bar(kDetailX1, count);
        break;
    }

    case Page::Stores:
    {
        // The armoury
        if (m_armoury == nullptr || m_armoury->Goods().empty())
        {
            break;
        }
        const std::vector<ArmouryRules::Good>& goods = m_armoury->Goods();
        const std::vector<ArmouryRules::Offer> shelf =
            words.outpost.empty() ? std::vector<ArmouryRules::Offer>{} : m_armoury->Shelf(words.outpost);
        const auto offer = [&](int good) -> const ArmouryRules::Offer*
        {
            const auto it = std::find_if(shelf.begin(), shelf.end(), [&](const ArmouryRules::Offer& o) { return o.good == good; });
            return it != shelf.end() ? &*it : nullptr;
        };
        const auto name = [&](const ArmouryRules::Good& good)
        { return !good.name.empty() ? good.name : words.stockName ? words.stockName(good.key) : good.key; };
        // A part for the ship is kept in the ship's stores, the rest in the armoury
        const auto have = [&](const ArmouryRules::Good& good)
        { return good.key.rfind("part:", 0) == 0 ? campaign.Components(good.key.substr(5)) : CountOf(campaign.stock, good.key); };
        // The search box, along the top
        {
            constexpr int kBoxX0 = 330;
            constexpr int kBoxX1 = 690;
            const bool hot = over(kBoxX0, 6, kBoxX1, 34);
            fill(kBoxX0, 6, kBoxX1, 34, m_typing ? kPicked : hot ? kHot : kPanel);
            box(kBoxX0, 6, kBoxX1, 34, m_typing ? kAmber : hot ? kDim : kFaint);
            const bool blink = m_typing && std::fmod(words.seconds, 1.0) < 0.5;
            const std::string typed = m_search.empty() && !m_typing ? std::string("SEARCH") : Up(m_search) + (blink ? "_" : "");
            text(kBoxX0 + 12, 13, typed, m_search.empty() && !m_typing ? kDim : kText);
            m_buttons.push_back({kBoxX0, 6, kBoxX1, 34, {Press::Kind::Search, 0}});
            m_moving = m_moving || m_typing;
        }
        if (entries.empty())
        {
            panel(kListX0, kTop, kListX1, kBottom);
            text(kListX0 + 20, kTop + 20, "NOTHING FOUND", kDim);
            details();
            break;
        }
        list(static_cast<int>(entries.size()),
             [&](int row, int x, int x1, int at)
             {
                 const int index = entries[static_cast<size_t>(row)];
                 const ArmouryRules::Good& good = goods[static_cast<size_t>(index)];
                 const int held = have(good);
                 const ArmouryRules::Offer* o = offer(index);
                 text(x, at, Fit(Up(name(good)), kRowLetters), o != nullptr ? kText : kDim);
                 text(x, at + 21, "IN ARMORY " + std::to_string(held), kDim);
                 right(x1, at + 21, o != nullptr ? Money(o->price) + " CR" : "SOLD OUT", o != nullptr ? costs(o->price) : kFaint);
             });
        details();
        const int chosen = entries[static_cast<size_t>(view.selected)];
        const ArmouryRules::Good& good = goods[static_cast<size_t>(chosen)];
        heading(name(good));
        if (words.stockBlurb)
        {
            para(words.stockBlurb(good.key), kDim, 3);
        }
        turning("good:" + good.key, kX, y + 8, kX1, y + 228);
        y += 246;
        field("IN ARMORY", std::to_string(have(good)));
        const ArmouryRules::Offer* o = offer(chosen);
        if (o == nullptr)
        {
            note("SOLD OUT", kDim);
            break;
        }
        field("PRICE", (good.pack > 1 ? std::to_string(good.pack) + " FOR " : std::string()) + Credits(o->price), costs(o->price));
        if (campaign.credits < o->price)
        {
            note("NOT ENOUGH CREDITS", kRed);
            break;
        }
        // How many, and what they come to
        {
            const int most = static_cast<int>(std::clamp<int64_t>(campaign.credits / std::max<int64_t>(o->price, 1), 1, kMostAtOnce));
            const int count = std::min(view.count, most);
            constexpr int kSide = 40;
            constexpr int kMiddle = 60;
            const int y0 = kBottom - 52;
            const int y1 = kBottom - 12;
            const int x2 = kX + kSide + kMiddle;
            if (count > 1)
            {
                button(kX, y0, kX + kSide, y1, "-", {Press::Kind::Amount, count - 1}, false);
            }
            centred(kX + kSide, x2, kBottom - 39, std::to_string(count * good.pack), kText);
            if (count < most)
            {
                button(x2, y0, x2 + kSide, y1, "+", {Press::Kind::Amount, count + 1}, false);
            }
            button(x2 + kSide + 14, y0, kX1, y1, "BUY FOR " + Credits(o->price * count), {Press::Kind::Buy, chosen}, true);
        }
        break;
    }

    case Page::Refit:
    {
        // The ship's systems, step by step
        if (m_armoury == nullptr || m_armoury->Upgrades().empty())
        {
            break;
        }
        const std::vector<ArmouryRules::Upgrade>& upgrades = m_armoury->Upgrades();
        list(static_cast<int>(entries.size()),
             [&](int row, int x, int x1, int at)
             {
                 const ArmouryRules::Upgrade& upgrade = upgrades[static_cast<size_t>(entries[static_cast<size_t>(row)])];
                 const int tier = campaign.Upgrade(upgrade.key);
                 const int most = static_cast<int>(upgrade.tiers.size());
                 text(x, at, Fit(Up(upgrade.name), kRowLetters), kText);
                 ladder(x, at + 22, upgrade);
                 if (tier < most)
                 {
                     right(x1, at + 21, Money(upgrade.tiers[static_cast<size_t>(tier)].cost) + " CR", costs(upgrade.tiers[static_cast<size_t>(tier)].cost));
                 }
             });
        details();
        if (entries.empty())
        {
            break;
        }
        const int item = std::max(entries[static_cast<size_t>(view.selected)], 0);
        const ArmouryRules::Upgrade& upgrade = upgrades[static_cast<size_t>(item)];
        const int tier = campaign.Upgrade(upgrade.key);
        const int most = static_cast<int>(upgrade.tiers.size());
        const std::string shows = "upgrade:" + upgrade.key + ":" + std::to_string(std::min(tier + 1, most));
        heading(upgrade.name);
        para(upgrade.blurb, kDim, 2);
        y += 6;
        // As far as this ship can take it: the workshop's upgrades up to what its hull takes, then its modules'
        const int hull = std::min(m_armoury->Ceiling(campaign, upgrade.key), most);
        std::vector<const ArmouryRules::Module*> raising;
        int moduleSteps = 0;
        int moduleHad = 0;
        for (const ArmouryRules::Module& module : m_armoury->Modules())
        {
            if (module.raises == upgrade.key && !module.needed)
            {
                raising.push_back(&module);
                moduleSteps += module.most;
                moduleHad += std::min(campaign.Modules(module.key), module.most);
            }
        }
        const int reach = hull + moduleSteps;
        const int had = std::min(tier, hull) + moduleHad;
        field("LEVEL", std::to_string(had) + " OF " + std::to_string(reach) + (reach < stepCount(upgrade) ? " ON THIS SHIP" : ""), kAmber);
        {
            constexpr int kGap = 4;
            constexpr int kBetween = 14;
            const int split = hull > 0 && moduleSteps > 0 ? kBetween : 0;
            const int each = std::min((kX1 - kX - kGap * (reach - 1) - split) / std::max(reach, 1), 56);
            for (int i = 0; i < reach; ++i)
            {
                const int x = kX + i * (each + kGap) + (i >= hull ? split : 0);
                const bool workshop = i < hull;
                const bool done = workshop ? i < tier : i - hull < moduleHad;
                const Rgb colour = workshop ? kAmber : kGreen;
                if (done)
                {
                    fill(x, y, x + each, y + 16, colour);
                }
                else
                {
                    box(x, y, x + each, y + 16, workshop ? (i == tier ? kAmber : kDim) : kGreenDim);
                }
            }
            y += 28;
        }
        // What each colour is, and where it is had
        const auto kind = [&](Rgb colour, const std::string& what, const std::string& count, const std::string& where)
        {
            fill(kX, y + 2, kX + 12, y + 14, colour);
            text(kX + 22, y, Fit(what, kLetters - 12), kText);
            right(kX1, y, count, kText);
            y += kLine;
            text(kX + 22, y, where, kDim);
            y += kLine + 4;
        };
        kind(kAmber, "WORKSHOP UPGRADES", std::to_string(std::min(tier, hull)) + " OF " + std::to_string(hull),
             words.outpost.empty() ? "FITTED AT AN OUTPOST WORKSHOP" : "FITTED HERE");
        if (hull < most)
        {
            text(kX + 22, y - 4, "THIS SHIP TAKES " + std::to_string(hull) + " OF THE " + std::to_string(most), kDim);
            y += kLine + 4;
        }
        for (const ArmouryRules::Module* module : raising)
        {
            kind(kGreen, Up(module->name) + " MODULES", std::to_string(std::min(campaign.Modules(module->key), module->most)) + " OF " + std::to_string(module->most),
                 "BOUGHT AND FITTED AT A SHIPYARD");
        }
        y += 2;
        if (tier >= most)
        {
            turning(shows, kX, y + 8, kX1, kBottom - 64);
            note("COMPLETE", kGreen);
            break;
        }
        const ArmouryRules::Tier& next = upgrade.tiers[static_cast<size_t>(tier)];
        field("NEXT UPGRADE", next.says, kGreen);
        y += 4;
        rule(kX, kX1, y);
        y += 14;
        const int top = y;
        const int64_t cost = next.cost;
        constexpr int kBeside = 25;
        text(kX, y, "COST", kDim);
        y += 24;
        text(kX, y, Credits(cost), costs(cost));
        y += 26;
        for (const auto& [key, count] : next.cargo)
        {
            // How many it takes, and how many are in the hold
            const int have = CountOf(campaign.cargo, key);
            para(std::to_string(count) + " " + (words.resourceName ? words.resourceName(key) : key), have >= count ? kText : kRed, 2, kBeside);
            para("IN HOLD " + std::to_string(have), kDim, 1, kBeside);
            y += 4;
        }
        if (!next.part.empty())
        {
            const int have = campaign.Components(next.part);
            para("1 " + thingName("part:" + next.part), have > 0 ? kText : kRed, 2, kBeside);
            para("IN ARMORY " + std::to_string(have), kDim, 1, kBeside);
        }
        turning(shows, kX + kBeside * kLetter + 8, top, kX1, kBottom - 64);
        if (const std::string why = Armoury::CannotFit(campaign, *m_armoury, upgrade.key, words.outpost); !why.empty())
        {
            note(why, kRed);
        }
        else if (!words.outpost.empty())
        {
            action("FIT", {Press::Kind::Fit, item});
        }
        break;
    }

    case Page::Suit:
    {
        // Parts for the suits
        if (m_armoury == nullptr || m_armoury->SuitThings().empty())
        {
            break;
        }
        const std::vector<ArmouryRules::SuitThing>& things = m_armoury->SuitThings();
        const auto owned = [&](const std::string& key) { return std::find(campaign.suitParts.begin(), campaign.suitParts.end(), key) != campaign.suitParts.end(); };
        list(static_cast<int>(entries.size()),
             [&](int row, int x, int x1, int at)
             {
                 const ArmouryRules::SuitThing& thing = things[static_cast<size_t>(entries[static_cast<size_t>(row)])];
                 const bool have = owned(thing.key);
                 text(x, at, Fit(Up(SuitChoice::ThingName(thing.key)), kRowLetters), kText);
                 // What it does most, in short
                 const std::vector<SuitEffect> effects = EffectsOf(SuitChoice::ThingFit(thing.key));
                 if (!effects.empty())
                 {
                     text(x, at + 21, Fit(Up(effects.front().Text()), kRowLetters - 9), effects.front().Good() ? kGreen : kRed);
                 }
                 right(x1, at + 21, have ? "OWNED" : Money(thing.cost) + " CR", have ? kDim : costs(thing.cost));
             });
        details();
        const int item = std::max(entries.empty() ? 0 : entries[static_cast<size_t>(view.selected)], 0);
        const ArmouryRules::SuitThing& thing = things[static_cast<size_t>(item)];
        heading(SuitChoice::ThingName(thing.key));
        const std::vector<SuitEffect> effects = EffectsOf(SuitChoice::ThingFit(thing.key));
        for (const SuitEffect& effect : effects)
        {
            text(kX, y, Up(effect.Text()), effect.Good() ? kGreen : kRed);
            y += kLine;
        }
        if (effects.empty())
        {
            text(kX, y, "LOOKS ONLY", kDim);
            y += kLine;
        }
        const int64_t cost = thing.cost;
        const int top = y + 10;
        turning("suit:" + thing.key, kX, top, kX1, kBottom - 94);
        y = kBottom - 82;
        if (owned(thing.key))
        {
            note("OWNED", kDim);
            break;
        }
        field("PRICE", Credits(cost), costs(cost));
        if (campaign.credits >= cost)
        {
            action("BUY", {Press::Kind::BuySuit, item});
        }
        else
        {
            note("NOT ENOUGH CREDITS", kRed);
        }
        break;
    }

    case Page::Guns:
    {
        if (m_armoury == nullptr || m_armoury->GunThings().empty() || entries.empty())
        {
            break;
        }
        const std::vector<ArmouryRules::GunThing>& things = m_armoury->GunThings();
        const auto owned = [&](const std::string& key) { return std::find(campaign.gunParts.begin(), campaign.gunParts.end(), key) != campaign.gunParts.end(); };
        list(static_cast<int>(entries.size()),
             [&](int row, int x, int x1, int at)
             {
                 const ArmouryRules::GunThing& thing = things[static_cast<size_t>(entries[static_cast<size_t>(row)])];
                 const bool have = owned(thing.key);
                 text(x, at, Fit(Up(thing.gun), kRowLetters), kText);
                 right(x1, at + 21, have ? "OWNED" : Money(thing.cost) + " CR", have ? kDim : costs(thing.cost));
             });
        details();
        const int item = std::max(entries[static_cast<size_t>(view.selected)], 0);
        const ArmouryRules::GunThing& thing = things[static_cast<size_t>(item)];
        heading(thing.name);
        text(kX, y, "FOR " + Up(thing.gun), kText);
        y += kLine;
        for (const ArmouryRules::GunThing::Effect& effect : thing.effects)
        {
            text(kX, y, Up(effect.text), effect.good ? kGreen : kRed);
            y += kLine;
        }
        turning("good:" + thing.key, kX, y + 10, kX1, kBottom - 94);
        y = kBottom - 82;
        if (owned(thing.key))
        {
            note("OWNED", kDim);
            break;
        }
        field("PRICE", Credits(thing.cost), costs(thing.cost));
        if (campaign.credits >= thing.cost)
        {
            action("BUY", {Press::Kind::BuyGun, item});
        }
        else
        {
            note("NOT ENOUGH CREDITS", kRed);
        }
        break;
    }

    case Page::Modules:
    {
        // What the yard has for a ship's slots
        if (m_armoury == nullptr || m_armoury->Modules().empty())
        {
            break;
        }
        const std::vector<ArmouryRules::Module>& modules = m_armoury->Modules();
        const std::vector<int> range = words.outpost.empty() ? std::vector<int>{} : m_armoury->YardRange(words.outpost);
        const auto sold = [&](int m) { return std::find(range.begin(), range.end(), m) != range.end(); };
        list(static_cast<int>(modules.size()),
             [&](int row, int x, int x1, int at)
             {
                 const ArmouryRules::Module& module = modules[static_cast<size_t>(row)];
                 const int owned = CountOf(campaign.ownedModules, module.key);
                 text(x, at, Fit(Up(module.name), kRowLetters), sold(row) || owned > 0 ? kText : kDim);
                 if (owned > 0)
                 {
                     text(x, at + 21, "OWNED " + std::to_string(owned), kDim);
                 }
                 right(x1, at + 21, owned >= module.most ? "" : sold(row) ? Money(module.cost) + " CR" : "NOT STOCKED", sold(row) ? costs(module.cost) : kFaint);
             });
        details();
        const ArmouryRules::Module& module = modules[static_cast<size_t>(view.selected)];
        heading(module.name);
        para(module.blurb, kText, 3);
        // What it does for a system: a step of it, or the way to it at all
        const auto upgradeName = [&](const std::string& key)
        {
            for (const ArmouryRules::Upgrade& upgrade : m_armoury->Upgrades())
            {
                if (upgrade.key == key)
                {
                    return upgrade.name;
                }
            }
            return key;
        };
        if (!module.raises.empty())
        {
            field("ADDS", "ONE STEP OF " + upgradeName(module.raises), kGreen);
        }
        for (const ArmouryRules::Upgrade& upgrade : m_armoury->Upgrades())
        {
            if (m_armoury->Needed(upgrade.key) == &module)
            {
                field("OPENS", upgrade.name + ": IT NEEDS THIS TO WORK", kGreen);
            }
        }
        field("TAKES", "ONE SLOT");
        turning("module:" + module.key, kX, y + 10, kX1, y + 250);
        y += 268;
        field("OWNED", std::to_string(CountOf(campaign.ownedModules, module.key)) + " OF " + std::to_string(module.most));
        field("SHIP SLOTS", std::to_string(Slots(campaign)));
        if (CountOf(campaign.ownedModules, module.key) >= module.most)
        {
            note("OWNED", kDim);
        }
        else if (!sold(view.selected))
        {
            note("NOT STOCKED HERE", kDim);
        }
        else if (const std::string why = Armoury::CannotBuyModule(campaign, *m_armoury, words.outpost, module.key); !why.empty())
        {
            note(why, kRed);
        }
        else
        {
            action("BUY FOR " + Credits(module.cost), {Press::Kind::BuyModule, view.selected});
        }
        break;
    }

    case Page::Yard:
    {
        // Every ship, smallest first, beside the one the crew flies
        if (m_yard.empty())
        {
            break;
        }
        list(static_cast<int>(m_yard.size()),
             [&](int row, int x, int x1, int at)
             {
                 const YardShip& ship = m_yard[static_cast<size_t>(row)];
                 const bool flown = ship.id == campaign.ship;
                 const bool theirs = campaign.Owns(ship.id);
                 text(x, at, Fit(Up(ship.name), kRowLetters), flown ? kAmber : kText);
                 right(x1, at + 21, flown ? "CURRENT SHIP" : theirs ? "OWNED" : Money(ship.price) + " CR", theirs || flown ? kDim : costs(ship.price));
             });
        details();
        const YardShip& ship = m_yard[static_cast<size_t>(view.selected)];
        const YardShip* own = Flown(campaign);
        const bool same = own == &ship || own == nullptr;
        turning("ship:" + ship.id + ":" + std::to_string(campaign.colors.pattern), kX, kTop + 12, kX1, kTop + 176);
        y = kTop + 190;
        para(ship.name, kAmber, 2);
        para(ship.maker, kDim, 1);
        y += 10;
        constexpr int kHers = kX + 190;
        constexpr int kOurs = kX + 384;
        if (!same)
        {
            text(kHers, y, "THIS SHIP", kDim);
            text(kOurs, y, "YOURS", kDim);
            y += 24;
        }
        const auto compare = [&](const char* label, const std::function<std::pair<double, std::string>(const YardShip&)>& of)
        {
            const auto [a, says] = of(ship);
            text(kX, y, label, kDim);
            if (same)
            {
                text(kHers, y, says, kText);
            }
            else
            {
                const auto [b, theirs] = of(*own);
                text(kHers, y, says, a > b ? kGreen : a < b ? kRed : kText);
                text(kOurs, y, theirs, kText);
            }
            y += 22;
        };
        const auto hull = [&](const YardShip& of, const char* key, int most) { return m_armoury != nullptr ? std::min(m_armoury->Hull(of.id, key), most) : 0; };
        compare("FLIGHT TIME",
                [&](const YardShip& of)
                {
                    const int minutes = of.FlightMinutes(hull(of, "travel", campaign.Upgrade("travel")));
                    return std::pair<double, std::string>{-of.pace, std::to_string(minutes) + " MIN"};
                });
        compare("MODULE SLOTS", [](const YardShip& of) { return std::pair<double, std::string>{of.slots, std::to_string(of.slots)}; });
        compare("MAX RANGE",
                [&](const YardShip& of)
                {
                    const int level = hull(of, "travel", 4);
                    return std::pair<double, std::string>{level, level <= 0 ? std::string("NONE") : std::to_string(static_cast<int>(Travel::CrossingRange(level))) + " LY"};
                });
        compare("MAX STAR MAP",
                [&](const YardShip& of)
                {
                    const int level = hull(of, "sensors", 3);
                    return std::pair<double, std::string>{level, std::to_string(static_cast<int>(Travel::ChartRange(level))) + " LY"};
                });
        compare("MAX CARGO",
                [&](const YardShip& of)
                {
                    const int level = hull(of, "hold", 3);
                    return std::pair<double, std::string>{level, std::to_string(Armoury::HoldRoom(level)) + " SAMPLES"};
                });
        y += 4;
        para(ship.trait, kText, 2);
        if (ship.id == campaign.ship)
        {
            note("CURRENT SHIP", kDim);
        }
        else if (words.outpost.empty())
        {
            break;
        }
        else if (campaign.Owns(ship.id))
        {
            action("TAKE THIS SHIP", {Press::Kind::TakeShip, view.selected});
        }
        else if (campaign.credits < ship.price)
        {
            note(Credits(ship.price), kRed);
        }
        else
        {
            action("BUY FOR " + Credits(ship.price), {Press::Kind::TakeShip, view.selected});
        }
        break;
    }

    case Page::Paint:
    {
        // A part picked, its colour from the wheel, and what it is on turning
        const auto screen = [](const glm::vec3& linear)
        {
            const glm::vec3 lit = glm::sqrt(glm::clamp(linear, 0.0f, 1.0f)) * 255.0f;
            return Rgb{static_cast<uint8_t>(lit.r), static_cast<uint8_t>(lit.g), static_cast<uint8_t>(lit.b)};
        };
        panel(kListX0, kTop, kListX1, kBottom);
        CampaignState::Colors colors = campaign.colors;
        static const std::array<const char*, kPainted> kParts{"HULL", "TRIM", "ACCENTS", "HULL", "TRIM"};
        for (int part = 0; part < kPainted; ++part)
        {
            const bool shuttle = part >= 3;
            const int column = shuttle ? (kListX0 + kListX1) / 2 + 4 : kListX0 + 8;
            const int end = shuttle ? kListX1 - 8 : (kListX0 + kListX1) / 2 - 4;
            const int y0 = kTop + 34 + (shuttle ? part - 3 : part) * 36;
            if (part == 0 || part == 3)
            {
                text(column + 4, kTop + 12, shuttle ? "SHUTTLE" : "SHIP", kDim);
            }
            const bool picked = part == view.selected;
            fill(column, y0, end, y0 + 32, picked ? kPicked : over(column, y0, end, y0 + 32) ? kHot : kPanel);
            box(column, y0, end, y0 + 32, picked ? kAmber : kFaint);
            text(column + 12, y0 + 9, kParts[static_cast<size_t>(part)], picked ? kAmber : kText);
            fill(end - 44, y0 + 7, end - 8, y0 + 25, screen(PaintOf(colors, part)));
            m_buttons.push_back({column, y0, end, y0 + 32, {Press::Kind::Select, part}});
        }
        const glm::vec3 now = PaintOf(colors, view.selected);
        // The wheel: hue round it, how strong outward, as bright as the bar beside it says
        const glm::vec3 hsv = ToHsv(glm::sqrt(glm::clamp(now, 0.0f, 1.0f)));
        const auto reach = static_cast<int>(kWheelRadius) + 1;
        for (int dy = -reach; dy <= reach; ++dy)
        {
            for (int dx = -reach; dx <= reach; ++dx)
            {
                const glm::vec2 from = glm::vec2(static_cast<float>(dx), static_cast<float>(dy)) / kWheelRadius;
                const float out = glm::length(from);
                if (out <= 1.0f)
                {
                    const glm::vec3 lit = FromHsv({HueAt(from), out, hsv.z}) * 255.0f;
                    canvas.Put(static_cast<int>(kWheelAt.x) + dx, static_cast<int>(kWheelAt.y) + dy,
                               Rgb{static_cast<uint8_t>(lit.r), static_cast<uint8_t>(lit.g), static_cast<uint8_t>(lit.b)});
                }
            }
        }
        const float angle = hsv.x * glm::two_pi<float>();
        const glm::vec2 at = kWheelAt + glm::vec2(std::sin(angle), -std::cos(angle)) * hsv.y * kWheelRadius;
        const Rgb mark = hsv.z > 0.55f ? kBack : kText;
        for (const float ring : {6.0f, 7.0f})
        {
            canvas.Arc(at.x, at.y, ring, 0.0f, glm::two_pi<float>(), mark);
        }
        const int top = static_cast<int>(kWheelAt.y - kWheelRadius);
        const int high = static_cast<int>(2.0f * kWheelRadius);
        for (int row = 0; row < high; ++row)
        {
            const glm::vec3 lit = FromHsv({hsv.x, hsv.y, 1.0f - static_cast<float>(row) / static_cast<float>(high)}) * 255.0f;
            fill(kValueX0, top + row, kValueX1, top + row + 1, Rgb{static_cast<uint8_t>(lit.r), static_cast<uint8_t>(lit.g), static_cast<uint8_t>(lit.b)});
        }
        const int level = top + static_cast<int>((1.0f - hsv.z) * static_cast<float>(high));
        box(kValueX0 - 4, level - 4, kValueX1 + 4, level + 4, kText);
        // And the yard's own, ready mixed
        for (int i = 0; i < static_cast<int>(kPaints.size()); ++i)
        {
            const int x0 = kListX0 + 12 + (i % 12) * 31;
            const int y0 = kBottom - 84 + (i / 12) * 36;
            const int x1 = x0 + 27;
            const int y1 = y0 + 30;
            const glm::vec3& paint = kPaints[static_cast<size_t>(i)];
            fill(x0, y0, x1, y1, screen(paint));
            box(x0, y0, x1, y1, glm::distance(now, paint) < 0.006f ? kAmber : over(x0, y0, x1, y1) ? kText : kFaint);
            if (!words.outpost.empty())
            {
                m_buttons.push_back({x0, y0, x1, y1, {Press::Kind::Paint, PaintPress(view.selected, paint)}});
            }
        }
        m_wheel = {!words.outpost.empty(), view.selected, hsv};
        if (!words.outpost.empty())
        {
            // In the free place under the shuttle's parts
            button((kListX0 + kListX1) / 2 + 4, kTop + 106, kListX1 - 8, kTop + 138, "DEFAULT", {Press::Kind::PaintDefault, 0}, false);
        }
        details();
        const bool shuttle = view.selected >= 3;
        turning(shuttle ? std::string("shuttle:") : "ship:" + campaign.ship + ":" + std::to_string(colors.pattern), kDetailX0 + 10, kTop + 10, kDetailX1 - 10, shuttle ? kBottom - 40 : kBottom - 84);
        // How the ship's paints lie on her
        for (int i = 0; !shuttle && i < HullPattern::kCount; ++i)
        {
            const int wide = (kDetailX1 - kDetailX0 - 20) / HullPattern::kCount;
            const int x0 = kDetailX0 + 10 + i * wide;
            const int x1 = x0 + wide - 6;
            const int y0 = kBottom - 76;
            const bool on = i == colors.pattern;
            fill(x0, y0, x1, y0 + 32, on ? kPicked : over(x0, y0, x1, y0 + 32) && !words.outpost.empty() ? kHot : kPanel);
            box(x0, y0, x1, y0 + 32, on ? kAmber : kFaint);
            centred(x0, x1, y0 + 9, HullPattern::kNames[static_cast<size_t>(i)], on ? kAmber : words.outpost.empty() ? kDim : kText);
            if (!words.outpost.empty())
            {
                m_buttons.push_back({x0, y0, x1, y0 + 32, {Press::Kind::Paint, (kPattern << 24) | i}});
            }
        }
        if (const YardShip* ship = Flown(campaign); ship != nullptr || shuttle)
        {
            centred(kDetailX0, kDetailX1, kBottom - 27, shuttle ? "SHUTTLE" : ship->name, kAmber);
        }
        break;
    }

    case Page::Make:
    {
        // A Workshop's bench
        const std::vector<Recipe>& recipes = Recipes();
        const int tier = m_armoury != nullptr ? m_armoury->Level(campaign, "fabricator") : 0;
        const auto name = [&](const char* key) { return words.stockName ? words.stockName(key) : std::string(key); };
        list(static_cast<int>(recipes.size()),
             [&](int row, int x, int x1, int at)
             {
                 const Recipe& recipe = recipes[static_cast<size_t>(row)];
                 const bool can = recipe.tier <= tier;
                 text(x, at, Fit(Up(name(recipe.stock)), kRowLetters), can ? kText : kDim);
                 text(x, at + 21, "MAKES " + std::to_string(recipe.count), kDim);
                 if (!can)
                 {
                     right(x1, at + 21, "REFIT " + std::to_string(recipe.tier - 1), kFaint);
                 }
             });
        details();
        const Recipe& recipe = recipes[static_cast<size_t>(view.selected)];
        const int have = CountOf(campaign.cargo, recipe.resource);
        heading(name(recipe.stock));
        turning(std::string("good:") + recipe.stock, kX, y + 4, kX1, y + 224);
        y += 246;
        field("MAKES", std::to_string(recipe.count));
        field("USES", std::to_string(recipe.uses) + " " + (words.resourceName ? words.resourceName(recipe.resource) : recipe.resource), have >= recipe.uses ? kText : kRed);
        field("IN HOLD", std::to_string(have));
        field("IN ARMORY", std::to_string(CountOf(campaign.stock, recipe.stock)));
        if (recipe.tier > tier)
        {
            note("NEEDS FABRICATOR REFIT " + std::to_string(recipe.tier - 1), kDim);
        }
        else if (have < recipe.uses)
        {
            note("NOT ENOUGH IN HOLD", kRed);
        }
        else
        {
            action("MAKE", {Press::Kind::Make, view.selected});
        }
        break;
    }

    case Page::Analyse:
    {
        // A Laboratory's bench
        if (m_samples.empty())
        {
            break;
        }
        const auto name = [&](const std::string& key) { return words.resourceName ? words.resourceName(key) : key; };
        const auto done = [&](const std::string& key) { return campaign.studied.count(key) != 0; };
        list(static_cast<int>(m_samples.size()),
             [&](int row, int x, int, int at)
             {
                 const std::string& key = m_samples[static_cast<size_t>(row)];
                 const int have = CountOf(campaign.cargo, key);
                 text(x, at, Fit(Up(name(key)), kRowLetters), done(key) || have > 0 ? kText : kDim);
                 text(x, at + 21, done(key) ? "ANALYZED" : "IN HOLD " + std::to_string(have), done(key) ? kGreen : kDim);
             });
        details();
        const std::string& key = m_samples[static_cast<size_t>(view.selected)];
        const int have = CountOf(campaign.cargo, key);
        heading(name(key));
        turning("good:" + key, kX, y + 4, kX1, y + 224);
        y += 246;
        field("IN HOLD", std::to_string(have));
        if (done(key))
        {
            field("FOUND ON", words.foundOn ? words.foundOn(key) : std::string());
            note("ANALYZED", kGreen);
        }
        else if (have == 0)
        {
            note("NO SAMPLE IN HOLD", kDim);
        }
        else
        {
            action("ANALYZE ONE", {Press::Kind::Study, view.selected});
        }
        break;
    }

    case Page::Debrief:
    case Page::Count:
    {
        // The last expedition, as an account of it
        panel(kListX0, kTop, kDetailX1, kBottom);
        const CampaignState::Debrief& d = campaign.debrief;
        const int x = kListX0 + 20;
        int at = kTop + 20;
        if (!d.any)
        {
            text(x, at, "NO REPORT ON FILE", kDim);
            break;
        }
        text(x, at, Fit(Up(words.area(d.system, d.body, d.region)), 52), kAmber, 3);
        at += 32;
        text(x, at, words.world(d.system, d.body), kDim);
        right(kDetailX1 - 20, at, Stamp(d.time), kDim);
        at += 28;
        text(x, at, words.result(d.kind, d.success), d.success ? kGreen : kRed);
        at += 30;
        rule(x, kDetailX1 - 20, at);
        at += 18;
        // The account, down the left
        constexpr int kAmounts = 560;
        const int top = at;
        text(x, at, "ACCOUNT", kDim);
        at += 28;
        int64_t total = 0;
        const auto entry = [&](const std::string& what, int64_t amount)
        {
            text(x, at, Fit(Up(what), 34), kText);
            right(kAmounts, at, Money(amount), amount < 0 ? kRed : kCredits);
            total += amount;
            at += 24;
        };
        if (d.paid > 0)
        {
            entry("Contract", d.paid - d.bonus);
        }
        if (!d.term.empty())
        {
            entry(words.term ? words.term(d.term) : d.term, d.bonus);
        }
        if (d.extra > 0)
        {
            entry("Records drive", d.extra);
        }
        if (d.kit > 0)
        {
            entry("Survey markers, " + std::to_string(d.kitBack), d.kit);
        }
        if (d.fee > 0)
        {
            entry("Crew recovery", -d.fee);
        }
        at += 4;
        rule(x, kAmounts, at);
        at += 14;
        text(x, at + 3, "TOTAL", kText);
        right(kAmounts, at, Money(total), total < 0 ? kRed : kGreen, 3);
        at += 42;
        for (const std::string& thing : {d.thing, d.part.empty() ? std::string() : "part:" + d.part})
        {
            if (!thing.empty())
            {
                text(x, at, "+ " + thingName(thing), kGreen);
                at += 24;
            }
        }
        // Who went, and where it points next, down the right
        fill(kAmounts + 24, top, kAmounts + 25, kBottom - 20, kFaint);
        constexpr int kRight = kAmounts + 48;
        at = top;
        text(kRight, at, "CREW", kDim);
        at += 28;
        for (int p = 0; p < 8; ++p)
        {
            if (((d.crew >> p) & 1u) == 0u)
            {
                continue;
            }
            const bool back = ((d.aboard >> p) & 1u) != 0u;
            text(kRight, at, Fit(Up(words.player(p)), 22), kText);
            right(kDetailX1 - 20, at, back ? "ABOARD" : "LOST", back ? kGreen : kRed);
            at += 24;
        }
        at += 14;
        bool found = false;
        for (const uint32_t id : d.entries)
        {
            for (const CampaignState::LogEntry& e : campaign.log)
            {
                if (e.id != id || e.kind != "lead" || at > kBottom - 60)
                {
                    continue;
                }
                if (!found)
                {
                    text(kRight, at, "FOUND", kDim);
                    at += 28;
                    found = true;
                }
                for (const std::string& line : Wrap(Up(e.title), (kDetailX1 - 20 - kRight) / kLetter))
                {
                    text(kRight, at, line, kAmber);
                    at += kLine;
                }
            }
        }
        break;
    }
    }
    canvas.Lines();
}

} // namespace pred
