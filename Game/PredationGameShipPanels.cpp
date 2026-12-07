// The ship's lesser screens (you, 2026-12-07: think where each screen goes, nothing cut off, make them look like screens):
// the helm's either side of its course screen, the stations behind the seats, the boarding hatch's and the bay's. Where each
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

// A labelled bar: what, the value as text at the right, and the bar under them.
void Gauge(ScreenCanvas& canvas, int y, const char* label, const std::string& value, float fill, Rgb colour)
{
    canvas.Text(kMargin, y, label, kSoft, 1);
    canvas.Text(kPanelWide - kMargin - canvas.TextWidth(value.c_str(), 1), y, value.c_str(), kText, 1);
    const float top = static_cast<float>(y + 10);
    canvas.Fill(static_cast<float>(kMargin), top, static_cast<float>(kPanelWide - kMargin), top + 4.0f, kFaint);
    canvas.Fill(static_cast<float>(kMargin), top, kMargin + (kPanelWide - 2.0f * kMargin) * std::clamp(fill, 0.0f, 1.0f), top + 4.0f, colour);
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
        screen.high = std::max(static_cast<int>(std::lround(kPanelWide * panel.size.y / panel.size.x)), 48);
        screen.texture = textures.CreateDynamic(kPanelWide, screen.high, "ship_panel_" + std::to_string(index++));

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
        AddScreenHousing(m_scene, meshes, at, panel.size, flat ? ScreenHousingStyle{0.035f, 0.05f, 0.03f + panel.size.y * 0.42f, true}
                                                               : ScreenHousingStyle{0.045f, 0.065f, 0.04f, true});
        m_shipPanels.push_back(screen);
    }
    m_shipPanelsDrawnAt = -10.0f;
}

void PredationGame::DrawShipPanels()
{
    if (m_shipPanels.empty() || m_orderClock - m_shipPanelsDrawnAt < kPanelRedraw ||
        glm::distance(m_renderEye, ShipSpec::kOrigin) > ShipSpec::kReach)
    {
        return;
    }
    m_shipPanelsDrawnAt = m_orderClock;

    // What every page reads, worked out once.
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const bool crossing = m_campaignOpen && m_campaign.travel.interstellar;
    const bool underway = m_campaignOpen && (m_campaign.travel.underway || crossing);
    const bool landed = ShipLanded();
    const std::string state = !m_campaignOpen ? "STANDING BY" : crossing ? "CROSSING" : underway ? "UNDER WAY" : landed ? "LANDED" : "HOLDING";
    // A gauge that is alive: the readings wander a little about where they sit, as real ones do.
    const float wander = 0.5f + 0.5f * std::sin(m_orderClock * 0.7f);
    char text[64];

    for (ShipPanelScreen& screen : m_shipPanels)
    {
        ScreenCanvas canvas(kPanelWide, screen.high);
        canvas.Clear(kBack);
        const int bottom = screen.high - kMargin;
        // Rows below the heading, spaced to the height there is.
        const int rows = 4;
        const int first = 32;
        const int step = std::max((bottom - first - 12) / rows, 14);
        // The big lines a size down where the rows are close, so no line runs into the one under it.
        const int big = step >= 22 ? 2 : 1;
        const int large = step >= 22 ? 3 : 2;
        switch (screen.page)
        {
        case ShipMap::PanelPage::Drive:
        {
            Heading(canvas, "DRIVE", underway ? "ACTIVE" : "IDLE", underway ? kGood : kSoft);
            Fitted(canvas, kMargin, first, state, underway ? kText : kSoft, big);
            const float reactor = (underway ? 0.78f : 0.16f) + 0.03f * wander;
            std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(reactor * 100.0f));
            Gauge(canvas, first + step, "REACTOR", text, reactor, kAccent);
            const float thrust = underway ? 0.62f + 0.04f * wander : 0.0f;
            std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(thrust * 100.0f));
            Gauge(canvas, first + 2 * step, "THRUST", text, thrust, underway ? kGood : kFaint);
            if (underway && !crossing)
            {
                const int left = static_cast<int>(std::ceil(TravelTimeLeft()));
                std::snprintf(text, sizeof(text), "ARRIVING %d:%02d", left / 60, left % 60);
                Fitted(canvas, kMargin, first + 3 * step, text, kText, 1);
            }
            break;
        }
        case ShipMap::PanelPage::Navigation:
        {
            Heading(canvas, "NAVIGATION", state, underway ? kGood : kSoft);
            const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
            Fitted(canvas, kMargin, first, system != nullptr ? Caps(system->name) : "NO CHART", kText, big);
            Fitted(canvas, kMargin, first + step, body != nullptr ? Caps(body->name) : "OPEN SPACE", kSoft, big);
            canvas.Text(kMargin, first + 2 * step, "COURSE", kSoft, 1);
            Fitted(canvas, kMargin, first + 2 * step + 10, m_campaignOpen && m_campaign.plan.set ? Caps(PlanName()) : "NONE PLOTTED",
                   m_campaignOpen && m_campaign.plan.set ? kWarn : kSoft, big);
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
            Heading(canvas, "COMMS", m_campaignOpen ? "LINK OK" : "NO LINK", m_campaignOpen ? kGood : kWarn);
            std::snprintf(text, sizeof(text), "CONTRACTS OFFERED  %d", offered);
            Fitted(canvas, kMargin, first, text, offered > 0 ? kText : kSoft, 1);
            std::snprintf(text, sizeof(text), "CONTRACTS TAKEN    %d", taken);
            Fitted(canvas, kMargin, first + step, text, taken > 0 ? kText : kSoft, 1);
            canvas.Text(kMargin, first + 2 * step, "CREDITS", kSoft, 1);
            std::snprintf(text, sizeof(text), "%lld", static_cast<long long>(m_campaignOpen ? m_campaign.credits : 0));
            Fitted(canvas, kMargin, first + 2 * step + 10, text, kText, big);
            break;
        }
        case ShipMap::PanelPage::LifeSupport:
        {
            Heading(canvas, "LIFE SUPPORT", "NOMINAL", kGood);
            std::snprintf(text, sizeof(text), "%.1f%%", 20.8f + 0.2f * wander);
            Gauge(canvas, first, "OXYGEN", text, 0.84f + 0.02f * wander, kGood);
            std::snprintf(text, sizeof(text), "%.2f%%", 0.04f + 0.01f * wander);
            Gauge(canvas, first + step, "CARBON DIOXIDE", text, 0.06f + 0.02f * wander, kAccent);
            std::snprintf(text, sizeof(text), "%d KPA", 101);
            Gauge(canvas, first + 2 * step, "PRESSURE", text, 0.7f, kAccent);
            std::snprintf(text, sizeof(text), "%d C", 21);
            Gauge(canvas, first + 3 * step, "TEMPERATURE", text, 0.5f, kAccent);
            break;
        }
        case ShipMap::PanelPage::Hatch:
        {
            const bool open = m_ship.AirlockOpen();
            Heading(canvas, "BOARDING HATCH", landed ? "LANDED" : "IN FLIGHT", kSoft);
            const char* word = open ? "OPEN" : "SHUT";
            canvas.Text(kPanelWide / 2 - canvas.TextWidth(word, large + 1) / 2, first + 4, word, open ? kWarn : kGood, large + 1);
            Gauge(canvas, first + 2 * step + 4, "CABIN PRESSURE", "101 KPA", 0.7f, kAccent);
            break;
        }
        case ShipMap::PanelPage::Bay:
        {
            const bool away = ShuttleFlying();
            int aboard = 0;
            int everybody = 0;
            ShuttleAboard(aboard, everybody);
            Heading(canvas, "SHUTTLE BAY", away ? "SHUTTLE AWAY" : "SHUTTLE DOCKED", away ? kWarn : kGood);
            Fitted(canvas, kMargin, first + 2, away ? "SHUTTLE AWAY" : "SHUTTLE DOCKED", away ? kWarn : kText, large);
            std::snprintf(text, sizeof(text), "CREW IN THE SHUTTLE  %d OF %d", aboard, std::max(everybody, 1));
            Fitted(canvas, kMargin, first + step + 10, text, kSoft, 1);
            Fitted(canvas, kMargin, first + 2 * step + 6, away ? "FLOOR DOORS OPEN" : "FLOOR DOORS SHUT", away ? kWarn : kSoft, big);
            break;
        }
        }
        canvas.Lines();
        m_app->GetTextures().Update(screen.texture, canvas.image);
    }
}

} // namespace pred
