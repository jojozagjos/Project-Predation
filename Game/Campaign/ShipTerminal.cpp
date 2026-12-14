#include "Game/Campaign/ShipTerminal.h"
#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace pred
{

namespace
{

// A solid box as the screens show things in three dimensions (FIX 814, you: more 3D on the screens -- the refit and the stores): its
// eight corners turned about the upright by `turn` and tipped towards the eye, flat-shaded by the way each face looks, the faces
// towards the eye drawn. `centre` and `size` in the model's own units; `scale` pixels to a unit; `at` the screen point of the model's
// middle.
void SpinBox(ScreenCanvas& canvas, const glm::vec2& at, float scale, float turn, const glm::vec3& centre, const glm::vec3& size, const glm::vec3& colour)
{
    const float c = std::cos(turn);
    const float s = std::sin(turn);
    constexpr float kTip = 0.42f;
    const float ct = std::cos(kTip);
    const float st = std::sin(kTip);
    const auto view = [&](const glm::vec3& p)
    {
        const glm::vec3 r{p.x * c - p.z * s, p.y, p.x * s + p.z * c};
        return glm::vec3(r.x, r.y * ct - r.z * st, r.y * st + r.z * ct); // (z towards the eye)
    };
    const auto screen = [&](const glm::vec3& v) { return glm::vec2(at.x + v.x * scale, at.y - v.y * scale); };
    const glm::vec3 h = size * 0.5f;
    struct Face
    {
        glm::vec3 normal;
        glm::vec3 corners[4];
    };
    const Face faces[6] = {
        {{1, 0, 0}, {{h.x, -h.y, -h.z}, {h.x, h.y, -h.z}, {h.x, h.y, h.z}, {h.x, -h.y, h.z}}},
        {{-1, 0, 0}, {{-h.x, -h.y, h.z}, {-h.x, h.y, h.z}, {-h.x, h.y, -h.z}, {-h.x, -h.y, -h.z}}},
        {{0, 1, 0}, {{-h.x, h.y, -h.z}, {-h.x, h.y, h.z}, {h.x, h.y, h.z}, {h.x, h.y, -h.z}}},
        {{0, -1, 0}, {{-h.x, -h.y, h.z}, {-h.x, -h.y, -h.z}, {h.x, -h.y, -h.z}, {h.x, -h.y, h.z}}},
        {{0, 0, 1}, {{-h.x, -h.y, h.z}, {h.x, -h.y, h.z}, {h.x, h.y, h.z}, {-h.x, h.y, h.z}}},
        {{0, 0, -1}, {{h.x, -h.y, -h.z}, {-h.x, -h.y, -h.z}, {-h.x, h.y, -h.z}, {h.x, h.y, -h.z}}}};
    const glm::vec3 light = glm::normalize(glm::vec3(0.5f, 0.8f, 0.6f));
    for (const Face& face : faces)
    {
        const glm::vec3 n = view(face.normal);
        if (n.z <= 0.0f)
        {
            continue;
        }
        const float shade = 0.35f + 0.65f * std::max(glm::dot(n, light), 0.0f);
        const glm::vec3 lit = glm::clamp(colour * shade, 0.0f, 1.0f);
        const Rgb rgb{static_cast<uint8_t>(lit.r * 255.0f), static_cast<uint8_t>(lit.g * 255.0f), static_cast<uint8_t>(lit.b * 255.0f)};
        canvas.FillQuad(screen(view(centre + face.corners[0])), screen(view(centre + face.corners[1])), screen(view(centre + face.corners[2])),
                        screen(view(centre + face.corners[3])), rgb);
    }
}

// Several boxes as one model, drawn far to near so the near hide the far.
struct ModelBox
{
    glm::vec3 centre;
    glm::vec3 size;
    glm::vec3 colour;
};

void SpinModel(ScreenCanvas& canvas, const glm::vec2& at, float scale, float turn, std::vector<ModelBox> boxes)
{
    const float c = std::cos(turn);
    const float s = std::sin(turn);
    std::sort(boxes.begin(), boxes.end(), [&](const ModelBox& a, const ModelBox& b) { return a.centre.x * s + a.centre.z * c < b.centre.x * s + b.centre.z * c; });
    for (const ModelBox& box : boxes)
    {
        SpinBox(canvas, at, scale, turn, box.centre, box.size, box.colour);
    }
}

} // namespace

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

int64_t ShipTerminal::TradeIn(const CampaignState& campaign) const
{
    for (const YardShip& ship : m_yard)
    {
        if (ship.id == campaign.ship)
        {
            return ship.price / 2;
        }
    }
    return 0;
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
    static const std::array<const char*, 8> kPageNames{"CONTRACTS", "FINDINGS", "DEBRIEF", "CARGO", "STORES", "REFIT", "SHIP YARD", "FITTING"};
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
    const auto lines = [&](const std::string& body, Rgb colour, int most)
    {
        int n = 0;
        for (const std::string& line : Wrap(Up(body), letters))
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
        else if (words.plotted(c.system, c.body, c.region))
        {
            note(c.status == Status::Accepted ? "TAKEN ON - COURSE PLOTTED" : "COURSE PLOTTED", kAmber);
        }
        else if (c.status == Status::Offered)
        {
            action("TAKE ON AND PLOT COURSE", {Press::Kind::Accept, static_cast<int>(c.id)});
        }
        else
        {
            action("PLOT COURSE", {Press::Kind::Plot, static_cast<int>(c.id)});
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
        // What it is, turning, at the panel's right.
        {
            glm::vec3 size{0.2f};
            glm::vec3 colour{0.6f};
            const bool rounds = good.key.rfind("ammo:", 0) == 0;
            if (rounds || !words.stockLook || !words.stockLook(good.key, size, colour))
            {
                size = {0.3f, 0.16f, 0.18f};
                colour = {0.45f, 0.42f, 0.28f};
            }
            const float biggest = std::max({size.x, size.y, size.z, 0.01f});
            canvas.Box(kDetailX1 - 182.0f, kBottom - 190.0f, kDetailX1 - 12.0f, kBottom - 56.0f, kFaint);
            SpinBox(canvas, {kDetailX1 - 97.0f, kBottom - 120.0f}, 70.0f / biggest, static_cast<float>(words.seconds) * 0.8f, glm::vec3(0.0f), size,
                    glm::clamp(colour * 1.3f, 0.0f, 1.0f));
        }
        section("IN THE ARMOURY");
        text(kDetailX0 + 14, y, std::to_string(held(good.key)), held(good.key) > 0 ? kText : kRed, 2);
        y += 18;
        section("DRAWN AT THE LOADOUT LOCKER");
        lines("Out of the armoury until handed back. Used up or left on a site: gone.", kDim, 3);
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
                 const int ship = m_armoury->Ceiling(campaign, upgrade.key);
                 text(x, yy + 19, "TIER " + std::to_string(tier) + " OF " + std::to_string(most) + (ship < most ? ", THIS SHIP " + std::to_string(ship) : std::string()),
                      kDim, 1);
             });
        details();
        const ArmouryRules::Upgrade& upgrade = upgrades[static_cast<size_t>(view.selected)];
        const int tier = campaign.Upgrade(upgrade.key);
        // What it goes on, turning, at the panel's foot on the right: the ship (or for the crew's, a suit), the part it upgrades lit.
        {
            const std::string& k = upgrade.key;
            const bool crew = k == "webbing" || k == "lamp_head" || k == "lamp_cell" || k == "plating" || k == "insulation" || k == "seals" || k == "tracker" || k == "motion";
            const glm::vec3 base{0.3f, 0.42f, 0.5f};
            const glm::vec3 lit{1.0f, 0.62f, 0.2f};
            const auto part = [&](bool on) { return on ? lit : base; };
            std::vector<ModelBox> model;
            if (crew)
            {
                model = {{{0.0f, -0.55f, 0.0f}, {0.5f, 0.9f, 0.3f}, base},                      // legs
                         {{0.0f, 0.3f, 0.0f}, {0.62f, 0.8f, 0.36f}, part(k == "webbing" || k == "plating" || k == "insulation" || k == "seals")}, // torso, and what is worn on it
                         {{0.0f, 0.95f, 0.02f}, {0.36f, 0.4f, 0.36f}, part(k == "lamp_head")},   // helmet and its lamp
                         {{0.0f, 0.35f, -0.3f}, {0.46f, 0.6f, 0.24f}, part(k == "lamp_cell")},     // pack
                         {{0.42f, 0.25f, 0.18f}, {0.16f, 0.2f, 0.28f}, part(k == "tracker" || k == "motion")}}; // a device held
            }
            else
            {
                model = {{{0.0f, 0.0f, 0.0f}, {0.8f, 0.6f, 2.2f}, part(k == "hold")},                         // hull and hold
                         {{0.0f, 0.12f, 1.35f}, {0.6f, 0.4f, 0.6f}, part(k == "medbay" || k == "fabricator")},  // forward section
                         {{0.0f, 0.05f, -1.35f}, {0.7f, 0.5f, 0.5f}, part(k == "travel")},                      // drive
                         {{0.0f, 0.5f, 0.6f}, {0.12f, 0.5f, 0.12f}, part(k == "sensors")},                     // mast
                         {{0.0f, -0.42f, 0.2f}, {0.5f, 0.24f, 0.9f}, part(k == "shuttle" || k == "locker")}};  // shuttle under
            }
            canvas.Box(kDetailX1 - 182.0f, kBottom - 190.0f, kDetailX1 - 12.0f, kBottom - 56.0f, kFaint);
            SpinModel(canvas, {kDetailX1 - 97.0f, kBottom - 118.0f}, crew ? 50.0f : 44.0f, static_cast<float>(words.seconds) * 0.6f + 0.8f, model);
        }
        heading(Up(upgrade.name) + "  TIER " + std::to_string(tier));
        lines(upgrade.blurb, kDim, 2);
        if (tier >= static_cast<int>(upgrade.tiers.size()))
        {
            note("FULLY UPGRADED", kGreen);
            break;
        }
        const ArmouryRules::Tier& next = upgrade.tiers[static_cast<size_t>(tier)];
        section("NEXT TIER");
        lines(next.says, kText, 2);
        section("TAKES");
        text(kDetailX0 + 14, y, std::to_string(next.cost) + " CREDITS", campaign.credits >= next.cost ? kText : kRed, 2);
        y += 18;
        for (const auto& [key, count] : next.cargo)
        {
            const auto it = campaign.cargo.find(key);
            const int have = it == campaign.cargo.end() ? 0 : it->second;
            const std::string what = words.resourceName ? words.resourceName(key) : key;
            text(kDetailX0 + 14, y, Fit(Up(std::to_string(count) + " " + what + " (HOLD " + std::to_string(have) + ")"), letters), have >= count ? kText : kRed, 2);
            y += 18;
        }
        if (!next.part.empty())
        {
            const ArmouryRules::Part* part = m_armoury->FindPart(next.part);
            const int have = campaign.Components(next.part);
            text(kDetailX0 + 14, y, Fit(Up("A " + (part != nullptr ? part->name : next.part) + " (HAVE " + std::to_string(have) + ")"), letters),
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
        // The other ships, smallest first: what each is, how far its hull takes the refits, and what it costs with the crew's own
        // traded in. Every refit fitted goes with the crew into the new one.
        if (m_yard.empty())
        {
            break;
        }
        const int64_t tradeIn = TradeIn(campaign);
        const auto cost = [&](const YardShip& ship) { return std::max<int64_t>(ship.price - tradeIn, 0); };
        list(static_cast<int>(m_yard.size()),
             [&](int row, int x, int yy, bool)
             {
                 const YardShip& ship = m_yard[static_cast<size_t>(row)];
                 const bool ours = ship.id == campaign.ship;
                 rowName(x, yy, Up(ship.name), ours ? kGreen : kText);
                 text(x, yy + 19, Fit(Up(ship.maker), 30), kDim, 1);
                 const std::string price = ours ? std::string("YOURS") : std::to_string(cost(ship)) + " CR";
                 text(kListX1 - 14 - canvas.TextWidth(price.c_str(), 1), yy + 19, price, ours ? kGreen : kAmber, 1);
             });
        details();
        const YardShip& ship = m_yard[static_cast<size_t>(view.selected)];
        heading(Up(ship.name));
        text(kDetailX0 + 14, y, Fit(Up(ship.maker), letters * 2), kDim, 1);
        y += 14;
        lines(ship.summary, kText, 6);
        section("SLOTS FOR MODULES");
        text(kDetailX0 + 14, y, std::to_string(ship.slots), kText, 2);
        y += 18;
        if (ship.id == campaign.ship)
        {
            note("YOUR SHIP", kGreen);
            break;
        }
        section("PRICE");
        text(kDetailX0 + 14, y,
             std::to_string(ship.price) + (tradeIn > 0 ? " LESS " + std::to_string(tradeIn) + " TRADE-IN" : std::string()), kText, 2);
        y += 18;
        section("REFITS AND MODULES");
        lines("Every refit goes into her, and every module she has room for.", kDim, 2);
        if (words.outpost.empty())
        {
            note("BOUGHT AT AN OUTPOST", kDim);
        }
        else if (campaign.credits < cost(ship))
        {
            note("NOT ENOUGH CREDITS", kRed);
        }
        else
        {
            action("BUY - " + std::to_string(cost(ship)) + " CREDITS", {Press::Kind::BuyShip, view.selected});
        }
        break;
    }

    case Page::Fitting:
    {
        // The crew's ship's slots: what is in each, taken out for half its price; and in an empty one, the modules this yard sells.
        if (m_armoury == nullptr)
        {
            break;
        }
        const int slots = Slots(campaign);
        const auto fitted = [&](int slot) -> const ArmouryRules::Module*
        {
            return slot < static_cast<int>(campaign.modules.size()) ? m_armoury->FindModule(campaign.modules[static_cast<size_t>(slot)]) : nullptr;
        };
        list(slots,
             [&](int row, int x, int yy, bool)
             {
                 const ArmouryRules::Module* module = fitted(row);
                 rowName(x, yy, "SLOT " + std::to_string(row + 1), kText);
                 text(x, yy + 19, module != nullptr ? Up(module->name) : std::string("EMPTY"), module != nullptr ? kAmber : kDim, 1);
             });
        details();
        if (slots == 0)
        {
            heading("NO SLOTS");
            lines("This ship has no slots for modules. A bigger one, bought at a yard, has.", kDim, 3);
            break;
        }
        if (const ArmouryRules::Module* module = fitted(view.selected))
        {
            heading("SLOT " + std::to_string(view.selected + 1) + ": " + Up(module->name));
            lines(module->blurb, kDim, 3);
            const std::string why = Armoury::CannotRemove(campaign, *m_armoury, view.selected);
            if (words.outpost.empty())
            {
                note("CHANGED AT AN OUTPOST", kDim);
            }
            else if (!why.empty())
            {
                note(why, kRed);
            }
            else
            {
                action("TAKE OUT - " + std::to_string(module->cost / 2) + " CREDITS BACK", {Press::Kind::Remove, view.selected});
            }
            break;
        }
        heading("SLOT " + std::to_string(view.selected + 1) + ": EMPTY");
        if (words.outpost.empty())
        {
            note("FITTED AT AN OUTPOST", kDim);
            break;
        }
        // What this yard sells, a row each: its name and what it does, and what it costs (or why not).
        const std::vector<int> range = m_armoury->YardRange(words.outpost);
        for (const int m : range)
        {
            const ArmouryRules::Module& module = m_armoury->Modules()[static_cast<size_t>(m)];
            const int top = y;
            text(kDetailX0 + 14, top, Up(module.name), kText, 2);
            // (What it does in the small letters, on as many lines as it takes -- two at most, none of it cut off.)
            int line = top + 18;
            for (const std::string& part : Wrap(Up(module.blurb), (kDetailX1 - kDetailX0 - 190) / 6))
            {
                text(kDetailX0 + 14, line, part, kDim, 1);
                line += 10;
            }
            const std::string why = Armoury::CannotInstall(campaign, *m_armoury, words.outpost, slots, view.selected, module.key);
            if (why.empty())
            {
                button(kDetailX1 - 150, top - 2, kDetailX1 - 14, top + 26, std::to_string(module.cost) + " CR",
                       {Press::Kind::Install, view.selected * kModuleStride + m}, true);
            }
            else
            {
                const std::string price = std::to_string(module.cost) + " CR";
                text(kDetailX1 - 14 - canvas.TextWidth(price.c_str(), 2), top + 2, price, kRed, 2);
            }
            y = std::max(top + 40, line + 8);
        }
        if (static_cast<int>(range.size()) < static_cast<int>(m_armoury->Modules().size()))
        {
            lines("Other yards sell other modules.", kDim, 1);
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
