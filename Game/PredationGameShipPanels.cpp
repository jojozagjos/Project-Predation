// The ship's lesser screens (you, 2026-12-07: think where each screen goes, nothing cut off, make them look like screens):
// the helm's either side of its course screen, the boarding hatch's and the bay's. Where each
// is comes from the ship (ShipMap::Panels), so another ship lays out its own; what each shows is drawn here, from the ship's
// own state, twice a second while anybody is aboard to see it. Every one is housed as every screen is (ScreenHousing).
//
// Laid out to fit: each picture keeps a margin inside its bezel that nothing is drawn in, and a line too long for its
// width is drawn smaller, then cut short, rather than run off the edge.

#include "Game/PredationGame.h"

#include "Engine/Render/TextureLibrary.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/World/ScreenHousing.h"

#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace pred
{

namespace
{

constexpr int kPanelWide = 256;
constexpr int kMargin = 10; // nothing drawn nearer the bezel than this
constexpr float kPanelRedraw = 0.5f;

constexpr Rgb kBack{5, 9, 13};
constexpr Rgb kHeader{10, 18, 26};
constexpr Rgb kText{205, 226, 238};
constexpr Rgb kSoft{110, 150, 172};
constexpr Rgb kFaint{28, 44, 56};
constexpr Rgb kAccent{120, 195, 235};
constexpr Rgb kGood{110, 220, 150};
constexpr Rgb kWarn{240, 170, 80};

std::string Caps(std::string text)
{
    for (char& c : text)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

// A line of text kept inside the margins: at its size when it fits, smaller when it does not, and cut short (with a dot)
// only when even the small size will not go.
void Fitted(ScreenCanvas& canvas, int x, int y, std::string text, Rgb colour, int scale, int right = kPanelWide - kMargin)
{
    const int room = right - x;
    while (scale > 1 && canvas.TextWidth(text.c_str(), scale) > room)
    {
        --scale;
    }
    while (text.size() > 2 && canvas.TextWidth(text.c_str(), scale) > room)
    {
        text.resize(text.size() - 2);
        text += ".";
    }
    canvas.Text(x, y, text.c_str(), colour, scale);
}

void Heading(ScreenCanvas& canvas, const char* title, const std::string& status, Rgb statusColour)
{
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kPanelWide), 24.0f, kHeader);
    canvas.Line(0.0f, 24.0f, static_cast<float>(kPanelWide), 24.0f, kFaint);
    const int statusWide = canvas.TextWidth(status.c_str(), 1);
    canvas.Text(kPanelWide - kMargin - statusWide, 9, status.c_str(), statusColour, 1);
    Fitted(canvas, kMargin, 6, title, kAccent, 2, kPanelWide - kMargin - statusWide - 8);
}

} // namespace

void PredationGame::BuildShipPanels()
{
    MeshLibrary& meshes = m_app->GetMeshes();
    TextureLibrary& textures = m_app->GetTextures();
    m_shipPanels.clear();
    int index = 0;
    for (const ShipMap::Panel& panel : m_ship.Panels())
    {
        ShipPanelScreen screen;
        screen.page = panel.page;
        // As tall as the panel is for its width, so nothing drawn is stretched.
        screen.wide = screen.page == ShipMap::PanelPage::Chart ? kPanelWide * 2 : kPanelWide;
        screen.high = std::max(static_cast<int>(std::lround(screen.wide * panel.size.y / panel.size.x)), 48);
        screen.texture = textures.CreateDynamic(screen.wide, screen.high, "ship_panel_" + std::to_string(index++));

        MeshData quad;
        const float w = panel.size.x * 0.5f;
        const float h = panel.size.y * 0.5f;
        const glm::vec3 normal{0.0f, 0.0f, 1.0f};
        quad.vertices.push_back(MeshVertex{{-w, h, 0.0f}, normal, {0.0f, 0.0f}});
        quad.vertices.push_back(MeshVertex{{w, h, 0.0f}, normal, {1.0f, 0.0f}});
        quad.vertices.push_back(MeshVertex{{w, -h, 0.0f}, normal, {1.0f, 1.0f}});
        quad.vertices.push_back(MeshVertex{{-w, -h, 0.0f}, normal, {0.0f, 1.0f}});
        quad.indices = {0, 3, 2, 0, 2, 1};
        Transform at;
        at.position = panel.pose.position;
        at.rotation = panel.pose.rotation;
        Material picture = Material::Diffuse(glm::vec3(1.0f), 0.3f);
        picture.baseColorTexture = screen.texture;
        picture.emissive = glm::vec3(1.15f);
        picture.emissiveTextured = true;
        // Set into a console, the housing is shallow; on a wall it stands off it. Lying face up under the windscreen, smooth glass
        // showed the daylight as white patches over the picture; a console screen's glass is matte for it, as real ones are.
        const bool table = panel.page == ShipMap::PanelPage::Chart; // (let into the navigation table's top)
        const bool flat = std::abs((panel.pose.rotation * glm::vec3(0.0f, 0.0f, 1.0f)).y) > 0.7f; // (tipped up, still mostly up)
        MakeScreenGlass(picture, flat ? 0.3f : 0.22f);
        char name[48];
        std::snprintf(name, sizeof(name), "ship_panel_%dx%d", static_cast<int>(panel.size.x * 1000.0f), static_cast<int>(panel.size.y * 1000.0f));
        const Entity entity = m_scene.CreateMeshEntity("ship_panel", at, meshes.Upload(quad, name), picture);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->castsShadow = false;
        }
        // A console screen's case goes down to the console under its raised far edge.
        AddScreenHousing(m_scene, meshes, at, panel.size, table  ? ScreenHousingStyle{0.03f, 0.03f, 0.03f, false}
                                                       : flat ? ScreenHousingStyle{0.035f, 0.05f, 0.03f + panel.size.y * 0.42f, true}
                                                               : ScreenHousingStyle{0.045f, 0.065f, 0.04f, true});
        m_shipPanels.push_back(screen);
    }
    m_shipPanelsDrawnAt = -10.0f;
}

void PredationGame::DrawChart(ScreenCanvas& canvas, const std::string& state)
{
    // The system the ship is in, from over it: its orbits drawn closer together the further out they are, or the inner worlds would be
    // lost in their star; where each world is in its own by now; the ship; and the course it is on or has had plotted.
    const float wide = static_cast<float>(canvas.width);
    const float high = static_cast<float>(canvas.height);
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const bool crossing = m_campaignOpen && m_campaign.travel.interstellar;
    for (float x = 32.0f; x < wide; x += 32.0f)
    {
        canvas.Line(x, 0.0f, x, high, {8, 15, 21});
    }
    for (float y = high * 0.5f - 96.0f; y < high; y += 32.0f)
    {
        canvas.Line(0.0f, y, wide, y, {8, 15, 21});
    }
    if (m_order == OrderState::Incoming && std::fmod(m_orderClock, 1.0f) < 0.6f)
    {
        canvas.Text(kMargin, canvas.height - kMargin - 14, "ORDERS IN", kWarn, 2);
    }
    canvas.Text(canvas.width - kMargin - canvas.TextWidth(state.c_str(), 1), kMargin, state.c_str(), kSoft, 1);
    if (system == nullptr || crossing)
    {
        canvas.Text(kMargin, kMargin, crossing ? "BETWEEN STARS" : "NO CHART", kText, 2);
        return;
    }
    canvas.Text(kMargin, kMargin, Caps(system->name).c_str(), kText, 2);
    float furthest = 0.1f;
    for (const Body& body : system->bodies)
    {
        furthest = std::max(furthest, body.parent < 0 ? body.orbit : 0.0f);
    }
    const glm::vec2 middle{wide * 0.5f, high * 0.5f};
    const glm::vec2 reach{wide * 0.45f, high * 0.43f};
    const auto out = [&](float au) { return au <= 0.0f ? 0.0f : 0.1f + 0.9f * std::pow(std::min(au / furthest, 1.15f), 0.6f); };
    const auto place = [&](const glm::vec3& au)
    {
        const glm::vec2 flat{au.x, au.z};
        const float far = glm::length(flat);
        return far < 1e-5f ? middle : middle + flat / far * out(far) * reach;
    };
    const auto dot = [&](const glm::vec2& at, float radius, Rgb colour)
    {
        for (float y = -std::floor(radius); y <= radius; y += 1.0f)
        {
            const float half = std::sqrt(std::max(radius * radius - y * y, 0.0f));
            for (float x = -std::round(half); x <= half; x += 1.0f)
            {
                canvas.Put(static_cast<int>(std::lround(at.x + x)), static_cast<int>(std::lround(at.y + y)), colour); // (clipped)
            }
        }
    };
    const auto seen = [](const glm::vec3& c, float least)
    {
        const glm::vec3 shown = glm::clamp(glm::mix(c / std::max({c.r, c.g, c.b, 0.01f}), glm::vec3(1.0f), 0.15f) * least, 0.0f, 1.0f) * 255.0f;
        return Rgb{static_cast<uint8_t>(shown.r), static_cast<uint8_t>(shown.g), static_cast<uint8_t>(shown.b)};
    };
    const bool underway = m_campaign.travel.underway;
    const int target = underway ? m_campaign.travel.target : m_campaign.plan.set && !m_campaign.plan.toSystem ? m_campaign.plan.body : -1;
    for (const Body& body : system->bodies)
    {
        if (body.parent >= 0)
        {
            continue;
        }
        const float r = out(body.orbit);
        glm::vec2 last = middle + glm::vec2(r, 0.0f) * reach;
        for (int i = 1; i <= 72; ++i)
        {
            const float a = static_cast<float>(i) / 72.0f * glm::two_pi<float>();
            const glm::vec2 next = middle + glm::vec2(std::cos(a), std::sin(a)) * r * reach;
            canvas.Line(last.x, last.y, next.x, next.y, {44, 74, 96});
            last = next;
        }
    }
    dot(middle, 5.0f, seen(system->starColor, 1.0f));
    glm::vec2 ship = place(Travel::ShipPosition(m_campaign, *system));
    if (const Body* there = system->Find(target))
    {
        const glm::vec2 to = place(system->Position(there->parent >= 0 ? there->parent : target, m_campaign.clock));
        const glm::vec2 way = to - ship;
        const float length = glm::length(way);
        for (float t = std::fmod(m_orderClock * 8.0f, 8.0f); t < length; t += 8.0f)
        {
            const glm::vec2 a = ship + way * (t / length);
            const glm::vec2 b = ship + way * (std::min(t + 4.0f, length) / length);
            canvas.Line(a.x, a.y, b.x, b.y, kWarn);
        }
    }
    for (size_t i = 0; i < system->bodies.size(); ++i)
    {
        const Body& body = system->bodies[i];
        if (body.parent >= 0)
        {
            continue;
        }
        const glm::vec2 at = place(system->Position(static_cast<int>(i), m_campaign.clock));
        const float radius = std::clamp(2.0f + body.radius * 0.35f, 2.0f, 6.0f);
        dot(at, radius, seen(body.oceanAmount > 0.4f ? body.ocean : body.groundA, 0.85f));
    }
    // The ship: a small bright cross, beside the world it is at.
    if (!underway)
    {
        ship += glm::vec2(8.0f, -8.0f);
    }
    canvas.Line(ship.x - 4.0f, ship.y, ship.x + 4.0f, ship.y, kAccent);
    canvas.Line(ship.x, ship.y - 4.0f, ship.x, ship.y + 4.0f, kAccent);
}

void PredationGame::DrawShipPanels()
{
    // (Quicker while the bay is being pumped, so its gauge is seen to fall.)
    if (m_shipPanels.empty() || m_orderClock - m_shipPanelsDrawnAt < (m_ship.BayPumping() ? 0.1f : kPanelRedraw) / static_cast<float>(m_shipPanels.size()) ||
        glm::distance(m_renderEye, ShipSpec::kOrigin) > ShipSpec::kReach || !ScreensTurn())
    {
        return;
    }
    m_shipPanelsDrawnAt = m_orderClock;

    // What every page reads, worked out once.
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const bool crossing = m_campaignOpen && m_campaign.travel.interstellar;
    const bool underway = m_campaignOpen && (m_campaign.travel.underway || crossing);
    const std::string state = !m_campaignOpen ? "STANDING BY" : crossing ? "CROSSING" : underway ? "UNDER WAY" : ShipLanded() ? "LANDED" : "HOLDING";
    char text[64];

    // One of them a turn, round and round.
    m_shipPanelNext = (m_shipPanelNext + 1) % m_shipPanels.size();
    {
        const ShipPanelScreen& screen = m_shipPanels[m_shipPanelNext];
        ScreenCanvas canvas(screen.wide, screen.high);
        canvas.Clear(kBack);
        const int bottom = screen.high - kMargin;
        // Rows below the heading, spaced to the height there is.
        const int rows = 4;
        const int first = 32;
        const int step = std::max((bottom - first - 12) / rows, 14);
        // The big lines a size down where the rows are close, so no line runs into the one under it.
        const int big = step >= 22 ? 2 : 1;
        const int large = step >= 22 ? 3 : 2;
        // Only what is true of the ship and worth a look (you, 2026-12-07: get rid of what we don't need on the screens):
        // no made-up readings.
        switch (screen.page)
        {
        case ShipMap::PanelPage::Chart: DrawChart(canvas, state); break;
        case ShipMap::PanelPage::Navigation:
        {
            Heading(canvas, "NAVIGATION", state, underway ? kGood : kSoft);
            const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
            Fitted(canvas, kMargin, first, system != nullptr ? Caps(system->name) : "NO CHART", kText, big);
            Fitted(canvas, kMargin, first + step, body != nullptr ? Caps(body->name) : "OPEN SPACE", kSoft, big);
            canvas.Text(kMargin, first + 2 * step, "COURSE", kSoft, 1);
            Fitted(canvas, kMargin, first + 2 * step + 10, m_campaignOpen && m_campaign.plan.set ? Caps(PlanName()) : "NONE PLOTTED",
                   m_campaignOpen && m_campaign.plan.set ? kWarn : kSoft, big);
            if (underway && !crossing)
            {
                const int left = static_cast<int>(std::ceil(TravelTimeLeft()));
                std::snprintf(text, sizeof(text), "ARRIVING IN %d:%02d", left / 60, left % 60);
                Fitted(canvas, kMargin, first + 3 * step + 8, text, kText, 1);
            }
            break;
        }
        case ShipMap::PanelPage::Comms:
        {
            int offered = 0;
            int taken = 0;
            if (m_campaignOpen)
            {
                for (const CampaignState::Contract& contract : m_campaign.contracts)
                {
                    offered += contract.status == CampaignState::Contract::Status::Offered ? 1 : 0;
                    taken += contract.status == CampaignState::Contract::Status::Accepted ? 1 : 0;
                }
            }
            Heading(canvas, "CONTRACTS", "", kSoft);
            std::snprintf(text, sizeof(text), "OFFERED  %d", offered);
            Fitted(canvas, kMargin, first, text, offered > 0 ? kText : kSoft, big);
            std::snprintf(text, sizeof(text), "ACCEPTED  %d", taken);
            Fitted(canvas, kMargin, first + step, text, taken > 0 ? kWarn : kSoft, big);
            canvas.Text(kMargin, first + 2 * step, "CREDITS", kSoft, 1);
            std::snprintf(text, sizeof(text), "%lld", static_cast<long long>(m_campaignOpen ? m_campaign.credits : 0));
            Fitted(canvas, kMargin, first + 2 * step + 10, text, kText, big);
            break;
        }
        case ShipMap::PanelPage::Hatch:
        {
            const bool open = m_ship.HatchOpen();
            Heading(canvas, "BOARDING HATCH", "", kSoft);
            const char* word = open ? "OPEN" : "SHUT";
            canvas.Text(kPanelWide / 2 - canvas.TextWidth(word, large + 1) / 2, (first + bottom) / 2 - 7 * (large + 1) / 2, word,
                        open ? kWarn : kGood, large + 1);
            break;
        }
        case ShipMap::PanelPage::Bay:
        {
            // Its air, which is real: the bay is pumped down to launch and filled again after (ShipMap::PumpBay).
            const bool away = ShuttleFlying();
            const float air = m_ship.BayPressure();
            const bool sealed = m_ship.BayLocked();
            int aboard = 0;
            int everybody = 0;
            ShuttleAboard(aboard, everybody);
            Heading(canvas, "SHUTTLE BAY", sealed ? (m_ship.BayFilling() ? "FILLING" : m_ship.BayPumping() ? "PUMPING DOWN" : "SEALED") : "",
                    kWarn);
            std::snprintf(text, sizeof(text), "AIR  %d KPA", static_cast<int>(std::lround(air * 101.0f)));
            Fitted(canvas, kMargin, first, text, air >= 1.0f ? kGood : kWarn, big);
            // The gauge: how much of a full atmosphere is in it.
            const float gaugeY = static_cast<float>(first + step - 4);
            const float gaugeX1 = static_cast<float>(kPanelWide - kMargin);
            canvas.Fill(static_cast<float>(kMargin), gaugeY, gaugeX1, gaugeY + 8.0f, kFaint);
            canvas.Fill(static_cast<float>(kMargin), gaugeY, static_cast<float>(kMargin) + (gaugeX1 - kMargin) * std::clamp(air, 0.0f, 1.0f),
                        gaugeY + 8.0f, air >= 1.0f ? kGood : kWarn);
            Fitted(canvas, kMargin, first + 2 * step - 6, sealed ? "PRESSURE DOORS LOCKED" : "PRESSURE DOORS OPEN", sealed ? kWarn : kSoft, 1);
            std::snprintf(text, sizeof(text), "%s  %d OF %d ABOARD", away ? "SHUTTLE AWAY" : "SHUTTLE DOCKED", aboard, std::max(everybody, 1));
            Fitted(canvas, kMargin, first + 3 * step - 10, text, away ? kWarn : kText, 1);
            Fitted(canvas, kMargin, first + 3 * step + 2, away ? "FLOOR DOORS OPEN" : "FLOOR DOORS SHUT", away ? kWarn : kSoft, 1);
            break;
        }
        }
        canvas.Lines();
        m_app->GetTextures().Update(screen.texture, canvas.image);
    }
}

} // namespace pred
