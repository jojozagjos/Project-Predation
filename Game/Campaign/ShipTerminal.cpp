#include "Game/Campaign/ShipTerminal.h"

#include "Game/Campaign/Travel.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace pred
{

bool ShipTerminal::Fabricates(const std::string& resource, int tier, std::string& stock, int& count)
{
    // (Tier 1: cells and flares; 2: medical kits; 3: rounds.)
    struct Recipe
    {
        const char* resource;
        int tier;
        const char* stock;
        int count;
    };
    static const Recipe kRecipes[] = {{"res_copper", 1, "battery", 2},        {"res_sulfur", 1, "flare", 2},
                                      {"res_biomass", 2, "medkit", 1},       {"res_iron", 3, "ammo:sidearm", 24},
                                      {"res_helium3", 3, "ammo:carbine", 30}, {"res_rare_earth", 3, "ammo:carbine", 30}};
    for (const Recipe& recipe : kRecipes)
    {
        if (resource == recipe.resource && tier >= recipe.tier)
        {
            stock = recipe.stock;
            count = recipe.count;
            return true;
        }
    }
    return false;
}
namespace
{

const Rgb kBack{7, 11, 13};
const Rgb kPanel{13, 19, 22};
const Rgb kHeader{26, 17, 7};
const Rgb kAmber{255, 176, 64};
const Rgb kAmberDim{110, 74, 30};
const Rgb kPicked{44, 30, 10};
const Rgb kText{214, 222, 226};
const Rgb kDim{112, 124, 130};
const Rgb kFaint{48, 58, 64};
const Rgb kGreen{98, 226, 150};
const Rgb kRed{240, 92, 72};

constexpr int kListX0 = 14;
constexpr int kListX1 = 296;
constexpr int kTop = 80;
// How many of the big letters fit beside a page's picture.
constexpr int kBeside = 18;
constexpr int kRowHigh = 40;
constexpr int kDetailX0 = 312;
constexpr int kDetailX1 = ShipTerminal::kWide - 14;
constexpr int kBottom = ShipTerminal::kHigh - 12;

// As the screen's letters have it: capitals, figures and a few marks; anything else left out.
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

// Cut to so many letters, with dots where it was cut.
std::string Fit(const std::string& text, int letters)
{
    return static_cast<int>(text.size()) <= letters ? text : text.substr(0, static_cast<size_t>(std::max(letters - 2, 0))) + "..";
}

// Into lines of so many letters at most, broken between words.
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

// The campaign's clock as the log keeps it: the day, and the time on it.
std::string Stamp(double clock)
{
    const long long seconds = std::max(static_cast<long long>(clock), 0LL);
    char text[32];
    std::snprintf(text, sizeof(text), "DAY %lld  %02lld:%02lld", seconds / 86400 + 1, (seconds / 3600) % 24, (seconds / 60) % 60);
    return text;
}

bool Visited(const CampaignState& campaign, const std::string& key)
{
    const auto found = campaign.regionChanges.find(key);
    return found != campaign.regionChanges.end() && found->second.is_object() && found->second.value("visited", false);
}

// A lead's area, from its log entry's subject ("system:body:region"); false when it is not one.
bool LeadArea(const CampaignState::LogEntry& entry, uint64_t& system, int& body, int& region)
{
    unsigned long long s = 0;
    if (std::sscanf(entry.subject.c_str(), "%llu:%d:%d", &s, &body, &region) != 3)
    {
        return false;
    }
    system = s;
    return true;
}

} // namespace

std::vector<const CampaignState::Contract*> ShipTerminal::ContractRows(const CampaignState& campaign)
{
    using Status = CampaignState::Contract::Status;
    std::vector<const CampaignState::Contract*> rows;
    for (const CampaignState::Contract& contract : campaign.contracts)
    {
        if (!contract.Closed())
        {
            rows.push_back(&contract);
        }
    }
    // Taken on first, then on offer, each newest first; then the last few done, newest first.
    std::stable_sort(rows.begin(), rows.end(), [](const CampaignState::Contract* a, const CampaignState::Contract* b)
                     { return a->status != b->status ? a->status == Status::Accepted : a->offered > b->offered; });
    std::vector<const CampaignState::Contract*> done;
    for (const CampaignState::Contract& contract : campaign.contracts)
    {
        if (contract.Closed())
        {
            done.push_back(&contract);
        }
    }
    std::sort(done.begin(), done.end(), [](const CampaignState::Contract* a, const CampaignState::Contract* b) { return a->done > b->done; });
    for (size_t i = 0; i < done.size() && i < 5; ++i)
    {
        rows.push_back(done[i]);
    }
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
    // Those not yet been to first.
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

int ShipTerminal::RowCount(const CampaignState& campaign, Page page) const
{
    switch (page)
    {
    case Page::Contracts: return static_cast<int>(ContractRows(campaign).size());
    case Page::Leads: return static_cast<int>(LeadRows(campaign).size());
    case Page::Cargo: return static_cast<int>(CargoRows(campaign).size());
    case Page::Stores: return m_armoury != nullptr ? static_cast<int>(m_armoury->Goods().size()) : 0;
    case Page::Refit: return m_armoury != nullptr ? static_cast<int>(m_armoury->Upgrades().size()) : 0;
    case Page::Yard: return static_cast<int>(m_yard.size());
    case Page::Fitting: return Slots(campaign);
    case Page::Paint: return kPainted;
    case Page::Debrief:
    case Page::Count: break;
    }
    return 0;
}

int ShipTerminal::Slots(const CampaignState& campaign) const
{
    for (const YardShip& ship : m_yard)
    {
        if (ship.id == campaign.ship)
        {
            return ship.slots;
        }
    }
    return 0;
}

// (Linear: greys, earths, greens, blues, reds and the bright ones of warning paint -- what is put on working machines.)
const std::array<glm::vec3, 24> ShipTerminal::kPaints{{
    {0.62f, 0.61f, 0.57f}, {0.4f, 0.41f, 0.41f},  {0.26f, 0.27f, 0.285f}, {0.15f, 0.155f, 0.165f}, {0.09f, 0.095f, 0.1f},  {0.035f, 0.037f, 0.04f},
    {0.5f, 0.43f, 0.3f},   {0.3f, 0.235f, 0.15f}, {0.14f, 0.09f, 0.055f}, {0.2f, 0.21f, 0.1f},     {0.1f, 0.135f, 0.07f},  {0.035f, 0.075f, 0.05f},
    {0.2f, 0.29f, 0.33f},  {0.09f, 0.17f, 0.23f}, {0.035f, 0.08f, 0.17f}, {0.02f, 0.035f, 0.08f},  {0.05f, 0.22f, 0.22f},  {0.09f, 0.4f, 0.36f},
    {0.36f, 0.06f, 0.035f}, {0.17f, 0.03f, 0.025f}, {0.75f, 0.21f, 0.03f}, {0.92f, 0.52f, 0.14f},   {0.85f, 0.66f, 0.08f},  {0.82f, 0.82f, 0.8f},
}};

glm::vec3& ShipTerminal::PaintOf(CampaignState::Colors& colors, int part)
{
    return part == 0 ? colors.primary : part == 1 ? colors.secondary : colors.accent;
}

std::string ShipTerminal::Does(const std::string& upgrade, int level)
{
    if (upgrade == "travel")
    {
        return level <= 0 ? "THIS SYSTEM ONLY" : "CROSSES " + std::to_string(static_cast<int>(Travel::CrossingRange(level))) + " LY";
    }
    if (upgrade == "sensors")
    {
        return "CHARTS " + std::to_string(static_cast<int>(Travel::ChartRange(level))) + " LY";
    }
    if (upgrade == "hold")
    {
        return "HOLDS " + std::to_string(Armoury::HoldRoom(level)) + " SAMPLES";
    }
    if (upgrade == "medbay")
    {
        return level <= 0 ? "NO BEDS" : level == 1 ? "CREW PATCHED UP ABOARD" : "AND LOST CREW FOR HALF";
    }
    if (upgrade == "fabricator")
    {
        return level <= 0 ? "MAKES NOTHING" : level == 1 ? "MAKES CELLS, FLARES" : level == 2 ? "AND MEDICAL KITS" : "AND ROUNDS";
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
    // (One of the pages it shows: the first, otherwise.)
    if (std::find(m_pages.begin(), m_pages.end(), view.page) == m_pages.end())
    {
        view = {m_pages.front(), 0, 0};
    }
    const int rows = RowCount(campaign, view.page);
    view.selected = std::clamp(view.selected, 0, std::max(rows - 1, 0));
    if (view.page == Page::Fitting)
    {
        // (Its scroll is the module picked.)
        view.scroll = std::clamp(view.scroll, 0, m_armoury != nullptr ? std::max(static_cast<int>(m_armoury->Modules().size()) - 1, 0) : 0);
        return view;
    }
    view.scroll = std::clamp(view.scroll, 0, std::max(rows - kRows, 0));
    return view;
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
    return {};
}

void ShipTerminal::Draw(ScreenCanvas& canvas, const CampaignState& campaign, const View& shown, const Words& words, int hoverX, int hoverY)
{
    using Status = CampaignState::Contract::Status;
    m_buttons.clear();
    m_pictureComing = false;
    m_moving = false;
    const std::string before = m_pictured;
    m_pictured.clear();
    const View view = Clamped(campaign, shown);
    const auto over = [&](int x0, int y0, int x1, int y1) { return hoverX >= x0 && hoverX <= x1 && hoverY >= y0 && hoverY <= y1; };
    const auto box = [&](int x0, int y0, int x1, int y1, Rgb colour)
    { canvas.Box(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1), static_cast<float>(y1), colour); };
    const auto fill = [&](int x0, int y0, int x1, int y1, Rgb colour)
    { canvas.Fill(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1), static_cast<float>(y1), colour); };
    const auto text = [&](int x, int y, const std::string& line, Rgb colour, int scale) { canvas.Text(x, y, Up(line).c_str(), colour, scale); };
    // A list row's name: at its size when it fits the row, in the small letters (twice as many to the row) when it does not, and
    // only cut short past that -- long names were cut at 21 letters (you, 2026-12-07: nothing cut off).
    const auto rowName = [&](int x, int y, const std::string& line, Rgb colour)
    {
        if (static_cast<int>(line.size()) <= 21)
        {
            text(x, y, line, colour, 2);
        }
        else
        {
            text(x, y + 4, Fit(line, 43), colour, 1);
        }
    };
    // A button: lit under the pointer, and what pressing it asks.
    const auto button = [&](int x0, int y0, int x1, int y1, const std::string& label, Press press, bool strong)
    {
        const bool hot = over(x0, y0, x1, y1);
        fill(x0, y0, x1, y1, strong ? (hot ? Rgb{70, 46, 14} : kPicked) : (hot ? Rgb{28, 36, 40} : kPanel));
        box(x0, y0, x1, y1, strong ? kAmber : hot ? kDim : kFaint);
        const std::string shown = Up(label);
        canvas.Text((x0 + x1 - canvas.TextWidth(shown.c_str(), 2)) / 2, (y0 + y1) / 2 - 7, shown.c_str(), strong ? kAmber : kText, 2);
        m_buttons.push_back({x0, y0, x1, y1, press});
    };

    canvas.Clear(kBack);
    // Along the top: what it is, and the ship's credits.
    fill(0, 0, kWide, 32, kHeader);
    text(14, 9, m_title, kAmber, 2);
    const std::string credits = "CREDITS " + std::to_string(campaign.credits);
    text(kWide - 14 - canvas.TextWidth(credits.c_str(), 2), 9, credits, kText, 2);
    // The pages, as tabs.
    // (Those it shows, as wide as there is room for: six across, a hundred and twenty-four apart.)
    static const std::array<const char*, 9> kPageNames{"CONTRACTS", "FINDINGS", "DEBRIEF", "CARGO", "STORES", "UPGRADES", "SHIPS", "MODULES", "PAINT"};
    const int across = static_cast<int>(m_pages.size());
    const int stride = std::min((kWide - 28 + 6) / std::max(across, 1), 190);
    for (int i = 0; i < across; ++i)
    {
        const Page page = m_pages[static_cast<size_t>(i)];
        const char* name = kPageNames[static_cast<size_t>(page)];
        const int x0 = 14 + i * stride;
        const int x1 = x0 + stride - 6;
        const bool on = view.page == page;
        const bool hot = over(x0, 40, x1, 68);
        fill(x0, 40, x1, 68, on ? kPicked : hot ? Rgb{24, 30, 34} : kPanel);
        box(x0, 40, x1, 68, on ? kAmber : kFaint);
        canvas.Text((x0 + x1 - canvas.TextWidth(name, 2)) / 2, 47, name, on ? kAmber : kDim, 2);
        m_buttons.push_back({x0, 40, x1, 68, {Press::Kind::Page, static_cast<int>(page)}});
    }

    // The list down the left: its rows, the picked one lit, and up and down below it when there are more than fit.
    const auto list = [&](int count, const std::function<void(int row, int x, int y, bool picked)>& draw)
    {
        fill(kListX0, kTop, kListX1, kBottom, kPanel);
        box(kListX0, kTop, kListX1, kBottom, kFaint);
        if (count == 0)
        {
            text(kListX0 + 12, kTop + 14, "NOTHING YET", kDim, 2);
            return;
        }
        for (int i = 0; i < kRows && view.scroll + i < count; ++i)
        {
            const int row = view.scroll + i;
            const int y0 = kTop + 4 + i * kRowHigh;
            const int y1 = y0 + kRowHigh - 4;
            const bool picked = row == view.selected;
            if (picked || over(kListX0 + 4, y0, kListX1 - 4, y1))
            {
                fill(kListX0 + 4, y0, kListX1 - 4, y1, picked ? kPicked : Rgb{22, 28, 32});
            }
            if (picked)
            {
                fill(kListX0 + 4, y0, kListX0 + 7, y1, kAmber);
            }
            draw(row, kListX0 + 14, y0 + 5, picked);
            m_buttons.push_back({kListX0 + 4, y0, kListX1 - 4, y1, {Press::Kind::Select, row}});
        }
        if (count > kRows)
        {
            const int y0 = kBottom - 26;
            const int middle = (kListX0 + kListX1) / 2;
            button(kListX0 + 6, y0, middle - 3, kBottom - 4, "UP", {Press::Kind::Scroll, -1}, false);
            button(middle + 3, y0, kListX1 - 6, kBottom - 4, "DOWN", {Press::Kind::Scroll, 1}, false);
        }
    };
    // The details down the right: lines of text from the top, a section's name over each part.
    int y = kTop + 14;
    const int letters = (kDetailX1 - kDetailX0 - 28) / 12;
    // A name too long for one line goes onto a second rather than being cut short (you, 2026-12-07: "SURVEY SITE 28, VAL.." --
    // nothing cut off the screens); only a third would be, and no name runs to one.
    const auto heading = [&](const std::string& title)
    {
        const std::vector<std::string> wrapped = Wrap(title, letters);
        for (size_t i = 0; i < std::min<size_t>(wrapped.size(), 2); ++i)
        {
            text(kDetailX0 + 14, y, i == 1 && wrapped.size() > 2 ? Fit(wrapped[1] + " " + wrapped[2], letters) : wrapped[i], kAmber, 2);
            y += 22;
        }
    };
    const auto section = [&](const std::string& name)
    {
        y += 6;
        text(kDetailX0 + 14, y, name, kDim, 1);
        y += 12;
    };
    const auto lines = [&](const std::string& body, Rgb colour, int most, bool beside = false)
    {
        int n = 0;
        for (const std::string& line : Wrap(Up(body), beside ? kBeside : letters))
        {
            if (n++ >= most)
            {
                break;
            }
            text(kDetailX0 + 14, y, line, colour, 2);
            y += 18;
        }
    };
    // How hard it looks: the rating, coloured by it, and the worst of the reasons.
    const auto difficulty = [&](uint64_t system, int body, int region, int most)
    {
        if (!words.difficulty)
        {
            return;
        }
        const std::string rating = words.difficulty(system, body, region);
        if (rating.empty())
        {
            return;
        }
        section("RISK");
        const bool hard = rating.find("DANGEROUS") != std::string::npos || rating.find("LETHAL") != std::string::npos;
        text(kDetailX0 + 14, y, rating, hard ? kAmber : kText, 2);
        y += 18;
        if (words.difficultyWhy)
        {
            const std::vector<std::string> why = words.difficultyWhy(system, body, region);
            for (size_t i = 0; i < why.size() && static_cast<int>(i) < most; ++i)
            {
                text(kDetailX0 + 14, y, Fit(Up(why[i]), letters * 2 - 2), kDim, 1);
                y += 11;
            }
        }
    };
    const auto details = [&]
    {
        fill(kDetailX0, kTop, kDetailX1, kBottom, kPanel);
        box(kDetailX0, kTop, kDetailX1, kBottom, kFaint);
    };
    // What the page is about, turning, at the foot of the details on the right, under the words that run the whole way across (drawn
    // where they end): what is written after it keeps to its left (kBeside letters).
    const auto turning = [&](const std::string& what, int left, int top, int right, int bottom)
    {
        const ScreenModel* model = words.picture ? words.picture(what) : nullptr;
        if (model == nullptr || model->Empty())
        {
            return model;
        }
        fill(left, top, right, bottom, Rgb{9, 14, 17});
        box(left, top, right, bottom, kFaint);
        m_pictured = what;
        if (what != before)
        {
            model->Restart();
            m_picturedAt = -1.0;
        }
        const double since = m_picturedAt < 0.0 || words.seconds < m_picturedAt ? 0.0 : words.seconds - m_picturedAt;
        const float in = std::clamp(static_cast<float>(since) / 0.25f, 0.0f, 1.0f);
        m_pictureComing = !model->Draw(canvas, left + 3, top + 3, right - 3, bottom - 3, static_cast<float>(since) * 0.7f + 0.6f, in * in * (3.0f - 2.0f * in));
        if (m_picturedAt < 0.0 && !m_pictureComing)
        {
            m_picturedAt = words.seconds;
        }
        m_moving = true;
        return model;
    };
    const auto picture = [&](const std::string& what)
    { turning(what, kDetailX0 + 14 + kBeside * 12 + 6, std::max(y + 8, kTop + 130), kDetailX1 - 12, kBottom - 54); };
    const auto action = [&](const std::string& label, Press press)
    { button(kDetailX0 + 14, kBottom - 46, kDetailX1 - 14, kBottom - 12, label, press, true); };
    const auto note = [&](const std::string& line, Rgb colour)
    {
        const std::string shown = Up(line);
        canvas.Text((kDetailX0 + kDetailX1 - canvas.TextWidth(shown.c_str(), 2)) / 2, kBottom - 36, shown.c_str(), colour, 2);
    };

    switch (view.page)
    {
    case Page::Contracts:
    {
        const std::vector<const CampaignState::Contract*> rows = ContractRows(campaign);
        list(static_cast<int>(rows.size()),
             [&](int row, int x, int yy, bool)
             {
                 const CampaignState::Contract& c = *rows[static_cast<size_t>(row)];
                 rowName(x, yy, Up(words.area(c.system, c.body, c.region)), c.Closed() ? kDim : kText);
                 const char* tag = c.status == Status::Accepted ? "TAKEN ON" : c.status == Status::Done ? "DONE" : c.status == Status::Failed ? "FAILED" : "OFFERED";
                 text(x, yy + 19, tag, c.status == Status::Accepted ? kAmber : c.status == Status::Done ? kGreen : c.status == Status::Failed ? kRed : kDim, 1);
                 const std::string pays = std::to_string(c.reward) + " CR";
                 text(kListX1 - 14 - canvas.TextWidth(pays.c_str(), 1), yy + 19, pays, kDim, 1);
             });
        details();
        if (rows.empty())
        {
            text(kDetailX0 + 14, y, "NO CONTRACTS ON OFFER.", kDim, 2);
            break;
        }
        const CampaignState::Contract& c = *rows[static_cast<size_t>(view.selected)];
        heading(Up(words.area(c.system, c.body, c.region)));
        text(kDetailX0 + 14, y, Up(words.world(c.system, c.body)), kDim, 1);
        y += 14;
        // (How many are in hand, of as many as may be -- once there may be more than one. The first ones, set and one at a time, say nothing
        // of being so: you, 2026-12-14.)
        const int taken = static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const CampaignState::Contract* other) { return other->status == Status::Accepted; }));
        if (words.atOnce > 1 && !c.Closed())
        {
            text(kDetailX0 + 14, y, std::to_string(taken) + " OF " + std::to_string(words.atOnce) + " TAKEN ON", taken >= words.atOnce ? kAmber : kDim, 1);
            y += 12;
        }
        section("WANTED");
        lines(words.wanted(c.kind), kText, 4);
        if (const std::string read = words.read(c.system, c.body, c.region); !read.empty())
        {
            section("SCAN");
            lines(read, kDim, 3);
        }
        difficulty(c.system, c.body, c.region, 2);
        section("PAYS");
        text(kDetailX0 + 14, y, std::to_string(c.reward) + " CREDITS", kGreen, 2);
        y += 18;
        if (c.status == Status::Done)
        {
            note("DONE AND PAID", kGreen);
        }
        else if (c.status == Status::Failed)
        {
            note("FAILED - NOT PAID", kRed);
        }
        else if (c.status == Status::Offered)
        {
            // (On offer it can be taken on wherever the course is plotted to.)
            if (taken >= words.atOnce)
            {
                note(words.atOnce == 1 ? "ANOTHER IS TAKEN ON" : std::to_string(taken) + " TAKEN ON ALREADY", kAmber);
            }
            else
            {
                action("TAKE ON AND PLOT COURSE", {Press::Kind::Accept, static_cast<int>(c.id)});
            }
        }
        else
        {
            // In hand: its course, and (but for a starter one) giving it up.
            const bool plotted = words.plotted(c.system, c.body, c.region);
            if (c.set >= 0)
            {
                if (plotted)
                {
                    note("TAKEN ON - COURSE PLOTTED", kAmber);
                }
                else
                {
                    action("PLOT COURSE", {Press::Kind::Plot, static_cast<int>(c.id)});
                }
            }
            else
            {
                const int split = kDetailX1 - 14 - 118;
                if (plotted)
                {
                    text(kDetailX0 + 14, kBottom - 36, "COURSE PLOTTED", kAmber, 2);
                }
                else
                {
                    button(kDetailX0 + 14, kBottom - 46, split - 8, kBottom - 12, "PLOT COURSE", {Press::Kind::Plot, static_cast<int>(c.id)}, true);
                }
                button(split, kBottom - 46, kDetailX1 - 14, kBottom - 12, "GIVE UP", {Press::Kind::GiveUp, static_cast<int>(c.id)}, false);
            }
        }
        break;
    }

    case Page::Leads:
    {
        const std::vector<const CampaignState::LogEntry*> rows = LeadRows(campaign);
        list(static_cast<int>(rows.size()),
             [&](int row, int x, int yy, bool)
             {
                 const CampaignState::LogEntry& e = *rows[static_cast<size_t>(row)];
                 // (A note found, as it was found: not the ship's word on it -- FIX 743.)
                 rowName(x, yy, Up(e.title), kText);
                 text(x, yy + 19, Stamp(e.time), kDim, 1);
             });
        details();
        if (rows.empty())
        {
            text(kDetailX0 + 14, y, "NOTHING FOUND YET.", kDim, 2);
            y += 26;
            lines("Missions done sometimes point somewhere else. Those are kept here.", kDim, 4);
            break;
        }
        const CampaignState::LogEntry& e = *rows[static_cast<size_t>(view.selected)];
        heading(Up(e.title));
        text(kDetailX0 + 14, y, Stamp(e.time), kDim, 1);
        y += 14;
        // A clue as it was found -- what the note says, nothing more: not whether anybody has been there, nor the ship's read of it
        // (you, 2026-11-24: findings are clues, notes and the like; FIX 743).
        section("NOTE");
        lines(e.text, kText, 12);
        break;
    }

    case Page::Cargo:
    {
        // What is in the hold: samples brought back from the sites, each kind and how much, what it all fetches -- and selling it
        // at an outpost (later, upgrades built from it).
        const std::vector<std::pair<std::string, int>> rows = CargoRows(campaign);
        const auto name = [&](const std::string& key) { return words.resourceName ? words.resourceName(key) : key; };
        const auto value = [&](const std::string& key) { return words.resourceValue ? words.resourceValue(key) : 0; };
        list(static_cast<int>(rows.size()),
             [&](int row, int x, int yy, bool)
             {
                 const auto& [key, count] = rows[static_cast<size_t>(row)];
                 rowName(x, yy, Up(name(key)), kText);
                 text(x, yy + 19, "x " + std::to_string(count), kDim, 1);
                 const std::string worth = std::to_string(value(key) * count) + " CR";
                 text(kListX1 - 14 - canvas.TextWidth(worth.c_str(), 1), yy + 19, worth, kDim, 1);
             });
        details();
        int64_t total = 0;
        for (const auto& [key, count] : rows)
        {
            total += static_cast<int64_t>(value(key)) * count;
        }
        if (rows.empty())
        {
            heading("THE HOLD IS EMPTY");
            lines("Samples taken out of deposits on a site and carried aboard the shuttle as it leaves come here.", kDim, 5);
            break;
        }
        const auto& [key, count] = rows[static_cast<size_t>(view.selected)];
        heading(Up(name(key)));
        section("IN THE HOLD");
        text(kDetailX0 + 14, y, std::to_string(count) + (count == 1 ? " SAMPLE" : " SAMPLES"), kText, 2);
        y += 18;
        section("EACH FETCHES");
        text(kDetailX0 + 14, y, std::to_string(value(key)) + " CREDITS", kText, 2);
        y += 18;
        section("THE WHOLE HOLD");
        text(kDetailX0 + 14, y, std::to_string(total) + " CREDITS", kGreen, 2);
        y += 18;
        // Research: one studied, out of the hold -- and from then on the charts show which worlds it is found on.
        {
            const auto studied = campaign.studied.find(key);
            section("RESEARCH");
            lines(studied != campaign.studied.end() ? "Studied: the charts show which worlds it is found on." : "Not yet studied. Study one to find out where it is found.",
                  studied != campaign.studied.end() ? kGreen : kDim, 2);
            button(kDetailX0 + 14, kBottom - 90, kDetailX1 - 14, kBottom - 56, "STUDY ONE", {Press::Kind::Study, view.selected}, false);
        }
        // The Fabricator (Phase 8): one of it made into the armoury's supplies.
        {
            const auto fitted = campaign.upgrades.find("fabricator");
            std::string made;
            int many = 0;
            if (fitted != campaign.upgrades.end() && Fabricates(key, fitted->second, made, many))
            {
                const std::string what = words.stockName ? words.stockName(made) : made;
                button(kDetailX0 + 14, kBottom - 130, kDetailX1 - 14, kBottom - 96, Fit("MAKE " + std::to_string(many) + " " + Up(what), letters),
                       {Press::Kind::Make, view.selected}, false);
            }
        }
        if (words.canSell && words.canSell())
        {
            action("SELL ALL - " + std::to_string(total) + " CREDITS", {Press::Kind::Sell, 0});
        }
        else
        {
            note("SOLD AT AN OUTPOST", kDim);
        }
        break;
    }

    case Page::Stores:
    {
        // The armoury: how many of each thing are in it, and -- at an outpost -- more bought, a pack at a time, where it is sold there.
        if (m_armoury == nullptr || m_armoury->Goods().empty())
        {
            break;
        }
        const std::vector<ArmouryRules::Good>& goods = m_armoury->Goods();
        const std::vector<ArmouryRules::Offer> shelf = words.outpost.empty() ? std::vector<ArmouryRules::Offer>{} : m_armoury->Shelf(words.outpost);
        const auto offer = [&](int good) -> const ArmouryRules::Offer*
        {
            const auto it = std::find_if(shelf.begin(), shelf.end(), [&](const ArmouryRules::Offer& o) { return o.good == good; });
            return it != shelf.end() ? &*it : nullptr;
        };
        const auto name = [&](const ArmouryRules::Good& good)
        { return !good.name.empty() ? good.name : words.stockName ? words.stockName(good.key) : good.key; };
        const auto held = [&](const std::string& key)
        {
            const auto it = campaign.stock.find(key);
            return it == campaign.stock.end() ? 0 : std::max(it->second, 0);
        };
        list(static_cast<int>(goods.size()),
             [&](int row, int x, int yy, bool)
             {
                 const ArmouryRules::Good& good = goods[static_cast<size_t>(row)];
                 rowName(x, yy, Up(name(good)), kText);
                 text(x, yy + 19, "IN ARMOURY " + std::to_string(held(good.key)), held(good.key) > 0 ? kDim : kRed, 1);
                 if (const ArmouryRules::Offer* o = offer(row))
                 {
                     const std::string price = std::to_string(o->price) + " CR";
                     text(kListX1 - 14 - canvas.TextWidth(price.c_str(), 1), yy + 19, price, kAmber, 1);
                 }
             });
        details();
        const ArmouryRules::Good& good = goods[static_cast<size_t>(view.selected)];
        heading(Up(name(good)));
        lines("Drawn at the loadout locker. Out of the armoury until handed back; used up or left on a site, gone.", kDim, 3);
        picture("good:" + good.key);
        section("IN THE ARMOURY");
        text(kDetailX0 + 14, y, std::to_string(held(good.key)), held(good.key) > 0 ? kText : kRed, 2);
        y += 18;
        if (words.outpost.empty())
        {
            note("BOUGHT AT AN OUTPOST", kDim);
            break;
        }
        const ArmouryRules::Offer* o = offer(view.selected);
        if (o == nullptr)
        {
            note("NOT SOLD AT THIS OUTPOST", kDim);
            break;
        }
        section("HERE");
        text(kDetailX0 + 14, y, (good.pack > 1 ? std::to_string(good.pack) + " FOR " : std::string()) + std::to_string(o->price) + " CREDITS", kText, 2);
        y += 18;
        if (campaign.credits >= o->price)
        {
            action("BUY - " + std::to_string(o->price) + " CREDITS", {Press::Kind::Buy, view.selected});
        }
        else
        {
            note("NOT ENOUGH CREDITS", kRed);
        }
        break;
    }

    case Page::Refit:
    {
        // The ship's upgrades: each at its tier, what the next does and what it takes -- credits, samples from the hold, a part found
        // on a site -- and fitted at an outpost.
        if (m_armoury == nullptr || m_armoury->Upgrades().empty())
        {
            break;
        }
        const std::vector<ArmouryRules::Upgrade>& upgrades = m_armoury->Upgrades();
        list(static_cast<int>(upgrades.size()),
             [&](int row, int x, int yy, bool)
             {
                 const ArmouryRules::Upgrade& upgrade = upgrades[static_cast<size_t>(row)];
                 const int tier = campaign.Upgrade(upgrade.key);
                 rowName(x, yy, Up(upgrade.name), kText);
                 const int most = static_cast<int>(upgrade.tiers.size());
                 const int ship = m_armoury->Hull(campaign.ship, upgrade.key);
                 text(x, yy + 19, "TIER " + std::to_string(tier) + " OF " + std::to_string(most) + (ship < most ? ", THIS SHIP " + std::to_string(ship) : std::string()),
                      kDim, 1);
             });
        details();
        const ArmouryRules::Upgrade& upgrade = upgrades[static_cast<size_t>(view.selected)];
        const int tier = campaign.Upgrade(upgrade.key);
        const std::string shows = "upgrade:" + upgrade.key + ":" + std::to_string(std::min(tier + 1, static_cast<int>(upgrade.tiers.size())));
        heading(Up(upgrade.name) + "  TIER " + std::to_string(tier));
        lines(upgrade.blurb, kDim, 3);
        if (tier >= static_cast<int>(upgrade.tiers.size()))
        {
            picture(shows);
            note("FULLY UPGRADED", kGreen);
            break;
        }
        const ArmouryRules::Tier& next = upgrade.tiers[static_cast<size_t>(tier)];
        section("NEXT TIER");
        lines(next.says, kText, 2);
        picture(shows);
        if (!Does(upgrade.key, 0).empty() && tier < m_armoury->Hull(campaign.ship, upgrade.key))
        {
            CampaignState with = campaign;
            with.upgrades[upgrade.key] = tier + 1;
            section("COMES TO");
            lines(Does(upgrade.key, m_armoury->Level(campaign, upgrade.key)) + " > " + Does(upgrade.key, m_armoury->Level(with, upgrade.key)), kGreen, 3, true);
        }
        section("TAKES");
        text(kDetailX0 + 14, y, std::to_string(next.cost) + " CREDITS", campaign.credits >= next.cost ? kText : kRed, 2);
        y += 18;
        for (const auto& [key, count] : next.cargo)
        {
            const auto it = campaign.cargo.find(key);
            const int have = it == campaign.cargo.end() ? 0 : it->second;
            // (How many are in the hold, of how many it takes.)
            const std::string what = words.resourceName ? words.resourceName(key) : key;
            text(kDetailX0 + 14, y, Fit(Up(std::to_string(have) + "/" + std::to_string(count) + " " + what), kBeside), have >= count ? kText : kRed, 2);
            y += 18;
        }
        if (!next.part.empty())
        {
            const ArmouryRules::Part* part = m_armoury->FindPart(next.part);
            const int have = campaign.Components(next.part);
            text(kDetailX0 + 14, y, Fit(Up(std::to_string(have) + "/1 " + (part != nullptr ? part->name : next.part)), kBeside),
                 have > 0 ? kText : kRed, 2);
            y += 18;
        }
        const std::string why = Armoury::CannotFit(campaign, *m_armoury, upgrade.key);
        if (words.outpost.empty())
        {
            note("FITTED AT AN OUTPOST", kDim);
        }
        else if (!why.empty())
        {
            note(why, kRed);
        }
        else
        {
            action("FIT - " + std::to_string(next.cost) + " CREDITS", {Press::Kind::Fit, view.selected});
        }
        break;
    }

    case Page::Yard:
    {
        // Every ship, smallest first: what she looks like in the crew's paint, how many refits her hull takes and slots she has, and
        // what she costs. One bought is theirs for good; any of theirs can be taken out instead, as she was left.
        if (m_yard.empty())
        {
            break;
        }
        list(static_cast<int>(m_yard.size()),
             [&](int row, int x, int yy, bool)
             {
                 const YardShip& ship = m_yard[static_cast<size_t>(row)];
                 const bool flown = ship.id == campaign.ship;
                 const bool theirs = campaign.Owns(ship.id);
                 rowName(x, yy, Up(ship.name), flown ? kGreen : kText);
                 text(x, yy + 19, Fit(Up(ship.maker), 30), kDim, 1);
                 const std::string price = flown ? std::string("FLOWN NOW") : theirs ? std::string("YOURS") : std::to_string(ship.price) + " CR";
                 text(kListX1 - 14 - canvas.TextWidth(price.c_str(), 1), yy + 19, price, theirs ? kGreen : kAmber, 1);
             });
        details();
        const YardShip& ship = m_yard[static_cast<size_t>(view.selected)];
        turning("ship:" + ship.id, kDetailX0 + 8, kTop + 8, kDetailX1 - 8, kTop + 168);
        y = kTop + 178;
        heading(Up(ship.name));
        text(kDetailX0 + 14, y, Fit(Up(ship.maker), letters * 2), kDim, 1);
        y += 18;
        // How far each thing can be taken in her, beside what the crew's own takes: a mark to each refit, or slot.
        const YardShip* own = nullptr;
        for (const YardShip& other : m_yard)
        {
            own = other.id == campaign.ship ? &other : own;
        }
        int words0 = y;
        const auto marks = [&](const char* name, int count, int most, int now)
        {
            text(kDetailX0 + 14, y + 2, name, kDim, 1);
            for (int i = 0; i < most; ++i)
            {
                const int x0 = kDetailX0 + 74 + i * 15;
                fill(x0, y, x0 + 11, y + 10, i < count ? (i < now ? kAmber : kGreen) : kPanel);
                box(x0, y, x0 + 11, y + 10, i < count ? kAmberDim : kFaint);
            }
            y += 16;
        };
        if (m_armoury != nullptr)
        {
            for (const auto& [name, key, most] : {std::tuple{"DRIVE", "travel", 4}, std::tuple{"SENSORS", "sensors", 3}, std::tuple{"HOLD", "hold", 3}})
            {
                marks(name, std::min(m_armoury->Hull(ship.id, key), most), most, own != nullptr ? m_armoury->Hull(own->id, key) : 0);
            }
        }
        marks("SLOTS", ship.slots, 8, own != nullptr ? own->slots : 0);
        for (const std::string& line : Wrap(Up(ship.summary), (kDetailX1 - 14 - (kDetailX0 + 216)) / 6))
        {
            text(kDetailX0 + 216, words0 + 2, line, kText, 1);
            words0 += 10;
        }
        if (ship.id == campaign.ship)
        {
            note("THE SHIP YOU FLY", kGreen);
        }
        else if (words.outpost.empty())
        {
            note(campaign.Owns(ship.id) ? "TAKEN OUT AT AN OUTPOST" : "BOUGHT AT AN OUTPOST", kDim);
        }
        else if (campaign.Owns(ship.id))
        {
            action("FLY THIS SHIP", {Press::Kind::TakeShip, view.selected});
        }
        else if (campaign.credits < ship.price)
        {
            note(std::to_string(ship.price) + " CREDITS - NOT ENOUGH", kRed);
        }
        else
        {
            action("BUY - " + std::to_string(ship.price) + " CREDITS", {Press::Kind::TakeShip, view.selected});
        }
        break;
    }

    case Page::Fitting:
    {
        // The crew's ship from above with her slots marked on her, one picked by pressing it; under her what she can do as she is; and
        // down the right the modules -- bought once, put in whichever slot is picked and taken out again for nothing -- with what the one
        // picked would make of her.
        if (m_armoury == nullptr || m_armoury->Modules().empty())
        {
            break;
        }
        constexpr int kShipX1 = 452;
        constexpr int kShipY1 = kTop + 246;
        constexpr int kSideX0 = 460;
        const int slots = Slots(campaign);
        const auto fitted = [&](int slot) -> const ArmouryRules::Module*
        { return slot < static_cast<int>(campaign.modules.size()) ? m_armoury->FindModule(campaign.modules[static_cast<size_t>(slot)]) : nullptr; };
        fill(kListX0, kTop, kShipX1, kBottom, kPanel);
        box(kListX0, kTop, kShipX1, kBottom, kFaint);
        const ScreenModel* ship = turning("slots", kListX0 + 6, kTop + 6, kShipX1 - 6, kShipY1);
        for (int i = 0; i < slots && i < static_cast<int>(words.slots.size()); ++i)
        {
            float at[2];
            if (ship == nullptr || !ship->Where(words.slots[static_cast<size_t>(i)], kShipX1 - kListX0 - 18, kShipY1 - kTop - 12, at[0], at[1]))
            {
                break;
            }
            const int x = kListX0 + 9 + static_cast<int>(at[0]);
            const int yy = kTop + 9 + static_cast<int>(at[1]);
            const bool picked = i == view.selected;
            const bool full = fitted(i) != nullptr;
            const bool hot = over(x - 13, yy - 12, x + 13, yy + 12);
            fill(x - 13, yy - 12, x + 13, yy + 12, picked ? kAmber : full ? kAmberDim : hot ? Rgb{40, 50, 56} : kPanel);
            box(x - 13, yy - 12, x + 13, yy + 12, picked || hot ? kAmber : full ? kAmber : kDim);
            const std::string number = std::to_string(i + 1);
            canvas.Text(x - canvas.TextWidth(number.c_str(), 2) / 2, yy - 7, number.c_str(), picked ? kBack : full ? kAmber : kText, 2);
            m_buttons.push_back({x - 13, yy - 12, x + 13, yy + 12, {Press::Kind::Select, i}});
        }
        // What she can do: a figure lit for a moment when it changes.
        static const std::array<std::pair<const char*, const char*>, 5> kFigures{
            {{"DRIVE", "travel"}, {"SENSORS", "sensors"}, {"HOLD", "hold"}, {"MEDBAY", "medbay"}, {"WORKSHOP", "fabricator"}}};
        for (size_t i = 0; i < kFigures.size(); ++i)
        {
            const int yy = kShipY1 + 12 + static_cast<int>(i) * 20;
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
                fill(kListX0 + 6, yy - 3, kShipX1 - 6, yy + 16, Rgb{14, 44, 28});
            }
            text(kListX0 + 14, yy + 2, kFigures[i].first, kDim, 1);
            text(kListX0 + 90, yy, reads, lit ? kGreen : level > 0 ? kText : kDim, 2);
        }

        fill(kSideX0, kTop, kDetailX1, kBottom, kPanel);
        box(kSideX0, kTop, kDetailX1, kBottom, kFaint);
        const ArmouryRules::Module* here = fitted(view.selected);
        text(kSideX0 + 12, kTop + 10, slots == 0 ? std::string("NO SLOTS") : "SLOT " + std::to_string(view.selected + 1), kAmber, 2);
        if (slots > 0)
        {
            const std::string holds = here != nullptr ? Up(here->name) : "EMPTY";
            text(kDetailX1 - 12 - canvas.TextWidth(holds.c_str(), 2), kTop + 10, holds, here != nullptr ? kText : kDim, 2);
        }
        const std::vector<ArmouryRules::Module>& modules = m_armoury->Modules();
        const std::vector<int> range = words.outpost.empty() ? std::vector<int>{} : m_armoury->YardRange(words.outpost);
        const auto owned = [&](const std::string& key)
        {
            const auto it = campaign.ownedModules.find(key);
            return it == campaign.ownedModules.end() ? 0 : it->second;
        };
        y = kTop + 34;
        for (int m = 0; m < static_cast<int>(modules.size()); ++m)
        {
            const ArmouryRules::Module& module = modules[static_cast<size_t>(m)];
            const int y1 = y + 34;
            const bool picked = m == view.scroll;
            if (picked || over(kSideX0 + 4, y, kDetailX1 - 4, y1))
            {
                fill(kSideX0 + 4, y, kDetailX1 - 4, y1, picked ? kPicked : Rgb{22, 28, 32});
            }
            if (picked)
            {
                fill(kSideX0 + 4, y, kSideX0 + 7, y1, kAmber);
            }
            text(kSideX0 + 14, y + 4, Up(module.name), kText, 2);
            // Where theirs are, and how many there are to fit; or what one costs here.
            std::string in;
            for (int i = 0; i < slots; ++i)
            {
                if (fitted(i) == &module)
                {
                    in += (in.empty() ? "IN SLOT " : ", ") + std::to_string(i + 1);
                }
            }
            const int spare = campaign.Spare(module.key);
            text(kSideX0 + 14, y + 23, in.empty() ? (owned(module.key) > 0 ? "YOURS" : "NOT OWNED") : in, in.empty() ? kDim : kAmber, 1);
            const std::string right = spare > 0 ? std::to_string(spare) + " TO FIT"
                                      : owned(module.key) >= module.most ? std::string()
                                      : std::find(range.begin(), range.end(), m) != range.end() ? std::to_string(module.cost) + " CR"
                                                                                                : std::string("NOT SOLD HERE");
            text(kDetailX1 - 12 - canvas.TextWidth(right.c_str(), 1), y + 23, right, spare > 0 ? kGreen : kDim, 1);
            m_buttons.push_back({kSideX0 + 4, y, kDetailX1 - 4, y1, {Press::Kind::Module, m}});
            y = y1 + 2;
        }
        // The one picked: what it is, and what it would make of her in the slot picked.
        const ArmouryRules::Module& module = modules[static_cast<size_t>(view.scroll)];
        y += 8;
        for (const std::string& line : Wrap(Up(module.blurb), (kDetailX1 - kSideX0 - 26) / 6))
        {
            text(kSideX0 + 14, y, line, kDim, 1);
            y += 10;
        }
        y += 5;
        const bool isHere = here == &module;
        CampaignState with = campaign;
        with.ownedModules[module.key] = std::max(owned(module.key), std::min(with.Modules(module.key) + 1, module.most));
        if (isHere)
        {
            Armoury::TakeOut(with, view.selected);
        }
        else
        {
            Armoury::PutIn(with, slots, view.selected, module.key);
        }
        const auto change = [&](const std::string& upgrade)
        {
            const int now = m_armoury->Level(campaign, upgrade);
            const int then = m_armoury->Level(with, upgrade);
            if (now != then && y < kBottom - 62)
            {
                text(kSideX0 + 14, y, then > now ? "BECOMES" : "WOULD BE", kDim, 1);
                text(kSideX0 + 14, y + 9, Does(upgrade, then), then > now ? kGreen : kRed, 2);
                y += 28;
            }
        };
        change(module.raises);
        if (here != nullptr && !isHere)
        {
            change(here->raises);
        }
        const auto press = [&](const std::string& label, Press wanted) { button(kSideX0 + 12, kBottom - 42, kDetailX1 - 12, kBottom - 10, label, wanted, true); };
        const auto says = [&](const std::string& line, Rgb colour)
        {
            const std::string shown = Up(line);
            const int scale = canvas.TextWidth(shown.c_str(), 2) < kDetailX1 - kSideX0 - 16 ? 2 : 1;
            canvas.Text((kSideX0 + kDetailX1 - canvas.TextWidth(shown.c_str(), scale)) / 2, kBottom - 33, shown.c_str(), colour, scale);
        };
        const std::string slot = "SLOT " + std::to_string(view.selected + 1);
        if (words.outpost.empty())
        {
            says("AT AN OUTPOST", kDim);
        }
        else if (slots == 0)
        {
            says("A BIGGER SHIP HAS SLOTS", kDim);
        }
        else if (isHere)
        {
            press("TAKE OUT", {Press::Kind::Remove, view.selected});
        }
        else if (campaign.Spare(module.key) > 0)
        {
            press("FIT IN " + slot, {Press::Kind::Install, view.selected * kModuleStride + view.scroll});
        }
        else if (const std::string why = Armoury::CannotBuyModule(campaign, *m_armoury, words.outpost, module.key); why.empty())
        {
            press("BUY - " + std::to_string(module.cost) + " CREDITS", {Press::Kind::BuyModule, view.scroll});
        }
        else if (campaign.Modules(module.key) > 0)
        {
            press("MOVE TO " + slot, {Press::Kind::Install, view.selected * kModuleStride + view.scroll});
        }
        else
        {
            says(why, kRed);
        }
        break;
    }

    case Page::Paint:
    {
        // The ship in her paint, turning; down the left the parts it goes on, and the yard's paints for the one picked.
        const auto screen = [](const glm::vec3& linear)
        {
            const glm::vec3 shown = glm::sqrt(glm::clamp(linear, 0.0f, 1.0f)) * 255.0f;
            return Rgb{static_cast<uint8_t>(shown.r), static_cast<uint8_t>(shown.g), static_cast<uint8_t>(shown.b)};
        };
        fill(kListX0, kTop, kListX1, kBottom, kPanel);
        box(kListX0, kTop, kListX1, kBottom, kFaint);
        CampaignState::Colors colors = campaign.colors;
        static const std::array<const char*, kPainted> kParts{"HULL", "TRIM", "ACCENTS"};
        for (int part = 0; part < kPainted; ++part)
        {
            const int y0 = kTop + 8 + part * 38;
            const bool picked = part == view.selected;
            fill(kListX0 + 6, y0, kListX1 - 6, y0 + 34, picked ? kPicked : over(kListX0 + 6, y0, kListX1 - 6, y0 + 34) ? Rgb{22, 28, 32} : kPanel);
            box(kListX0 + 6, y0, kListX1 - 6, y0 + 34, picked ? kAmber : kFaint);
            text(kListX0 + 18, y0 + 10, kParts[static_cast<size_t>(part)], picked ? kAmber : kText, 2);
            fill(kListX1 - 76, y0 + 7, kListX1 - 16, y0 + 27, screen(PaintOf(colors, part)));
            m_buttons.push_back({kListX0 + 6, y0, kListX1 - 6, y0 + 34, {Press::Kind::Select, part}});
        }
        const glm::vec3 now = PaintOf(colors, view.selected);
        for (int i = 0; i < static_cast<int>(kPaints.size()); ++i)
        {
            const int x0 = kListX0 + 9 + (i % 6) * 45;
            const int y0 = kTop + 134 + (i / 6) * 56;
            const bool on = glm::distance(now, kPaints[static_cast<size_t>(i)]) < 0.004f;
            fill(x0, y0, x0 + 39, y0 + 50, screen(kPaints[static_cast<size_t>(i)]));
            if (on || over(x0, y0, x0 + 39, y0 + 50))
            {
                for (int k = 1; k <= 3; ++k)
                {
                    box(x0 - k, y0 - k, x0 + 38 + k, y0 + 49 + k, on ? kAmber : kDim);
                }
            }
            if (!words.outpost.empty())
            {
                m_buttons.push_back({x0, y0, x0 + 39, y0 + 50, {Press::Kind::Paint, view.selected * kPaintStride + i}});
            }
        }
        details();
        turning("ship:" + campaign.ship, kDetailX0 + 8, kTop + 8, kDetailX1 - 8, kBottom - 30);
        for (const YardShip& ship : m_yard)
        {
            if (ship.id == campaign.ship)
            {
                const std::string name = Up(ship.name);
                canvas.Text((kDetailX0 + kDetailX1 - canvas.TextWidth(name.c_str(), 2)) / 2, kBottom - 22, name.c_str(), kAmber, 2);
            }
        }
        break;
    }

    case Page::Debrief:
    case Page::Count:
    {
        // The whole width: the last expedition, how it went, who came back, what it paid and what it added to the log.
        fill(kListX0, kTop, kDetailX1, kBottom, kPanel);
        box(kListX0, kTop, kDetailX1, kBottom, kFaint);
        const CampaignState::Debrief& d = campaign.debrief;
        const int x = kListX0 + 16;
        int yy = kTop + 14;
        if (!d.any)
        {
            text(x, yy, "NO EXPEDITION YET.", kDim, 2);
            break;
        }
        text(x, yy, "LAST EXPEDITION   " + Stamp(d.time), kDim, 1);
        yy += 14;
        text(x, yy, Fit(Up(words.area(d.system, d.body, d.region)), 60), kAmber, 2);
        yy += 20;
        text(x, yy, Up(words.world(d.system, d.body)), kDim, 1);
        yy += 20;
        text(x, yy, "RESULT", kDim, 1);
        text(x + 120, yy - 3, Up(words.result(d.kind, d.success)), d.success ? kGreen : kRed, 2);
        yy += 24;
        text(x, yy, "PAID", kDim, 1);
        // (The contract's pay, and on top of it what the optional goal's records drive paid, and a survey's markers brought back.)
        const int64_t all = d.paid + d.extra + d.kit;
        text(x + 120, yy - 3, all > 0 ? std::to_string(all) + " CREDITS" : std::string("NOTHING"), all > 0 ? kGreen : kDim, 2);
        if (d.extra > 0 || d.kit > 0)
        {
            std::string including = "incl. ";
            if (d.extra > 0)
            {
                including += std::to_string(d.extra) + " for the records drive";
            }
            if (d.kit > 0)
            {
                including += std::string(d.extra > 0 ? ", " : "") + std::to_string(d.kit) + " for " + std::to_string(d.kitBack) + " markers";
            }
            text(x + 440, yy, Up(including), kDim, 1);
        }
        yy += 26;
        text(x, yy, "CREW", kDim, 1);
        int crewY = yy - 3;
        for (int p = 0; p < 8; ++p)
        {
            if (((d.crew >> p) & 1u) == 0u)
            {
                continue;
            }
            const bool back = ((d.aboard >> p) & 1u) != 0u;
            text(x + 120, crewY, Fit(Up(words.player(p)), 24), kText, 2);
            text(x + 440, crewY, back ? "BACK ABOARD" : "LEFT BEHIND", back ? kGreen : kRed, 2);
            crewY += 20;
        }
        yy = std::max(crewY, yy + 20) + 8;
        // What else it found: leads and anything else new (the expedition's own entry and its contract's are what is above).
        text(x, yy, "FOUND", kDim, 1);
        int logY = yy - 3;
        for (const uint32_t id : d.entries)
        {
            for (const CampaignState::LogEntry& e : campaign.log)
            {
                if (e.id == id && e.kind != "expedition" && e.kind != "contract" && logY < kBottom - 24)
                {
                    text(x + 120, logY, Fit(Up((e.kind == "lead" ? "FINDING: " : "") + e.title), 50), e.kind == "lead" ? kAmber : kText, 2);
                    logY += 20;
                }
            }
        }
        if (logY == yy - 3)
        {
            text(x + 120, logY, "NOTHING NEW", kDim, 2);
        }
        break;
    }
    }
    canvas.Lines();
}

} // namespace pred
