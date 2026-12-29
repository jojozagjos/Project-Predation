// The things carried for finding the way

#include "Game/PredationGame.h"

#include "Engine/Render/TextureLibrary.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/Items/ItemAppearance.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>

namespace pred
{
namespace
{
constexpr int kScreenWide = 384;
constexpr float kScreenEvery = 1.0f / 15.0f;
// How much of the plan round you the map shows, across
constexpr float kMapAcrossMapped = 36.0f;
constexpr float kMapAcrossUnmapped = 22.0f;
constexpr float kMapAcrossShip = 34.0f;
constexpr float kMotionMetres = 25.0f;
constexpr float kFanHalf = glm::radians(45.0f);

// A device's glass, its ink and what stands out on it
struct Face
{
    Rgb glass;
    Rgb ink;
    Rgb dim;
    Rgb faint;
    Rgb lit;
};
// Every handheld screen the same green
constexpr Face kPlanFace{{3, 12, 7}, {112, 238, 152}, {42, 104, 64}, {14, 40, 24}, {226, 255, 214}};
constexpr Face kRadarFace = kPlanFace;
constexpr Face kFinderFace = kPlanFace;
constexpr Rgb kWhite{238, 246, 244};
constexpr float kOreMetres = 90.0f;
constexpr Rgb kCrew{236, 220, 120};

// As tall as the screen on the thing is, for its width (ScreenMesh)
int ScreenHigh(const ItemDefinition& item)
{
    const glm::vec2 size = ScreenSize(item);
    return static_cast<int>(std::lround(static_cast<float>(kScreenWide) * size.y / size.x / 4.0f)) * 4;
}

int FitScale(const ScreenCanvas& canvas, const std::string& text, int scale, int room)
{
    while (scale > 1 && canvas.TextWidth(text.c_str(), scale) > room)
    {
        --scale;
    }
    return scale;
}

void Middled(ScreenCanvas& canvas, float x, int y, const std::string& text, Rgb colour, int scale)
{
    canvas.Text(static_cast<int>(x) - canvas.TextWidth(text.c_str(), scale) / 2, y, text.c_str(), colour, scale);
}

// Its name along the top
void Header(ScreenCanvas& canvas, const Face& face, const std::string& name)
{
    canvas.Fill(0.0f, 0.0f, static_cast<float>(canvas.width), 42.0f, face.faint);
    canvas.Fill(0.0f, 42.0f, static_cast<float>(canvas.width), 44.0f, face.dim);
    const int scale = FitScale(canvas, name, 3, canvas.width - 32);
    canvas.Text(16, 22 - (7 * scale) / 2, name.c_str(), face.ink, scale);
}

// The fan the trackers look out through, its rings marked in metres
struct Fan
{
    glm::vec2 apex;
    float reach = 0.0f;

    explicit Fan(const ScreenCanvas& canvas)
        : apex(static_cast<float>(canvas.width) * 0.5f, static_cast<float>(canvas.height) - 34.0f), reach((static_cast<float>(canvas.width) * 0.5f - 16.0f) / std::sin(kFanHalf))
    {
    }
    glm::vec2 At(float bearing, float share) const { return apex + glm::vec2(std::sin(bearing), -std::cos(bearing)) * (reach * share); }
    void Draw(ScreenCanvas& canvas, const Face& face, std::initializer_list<std::pair<float, const char*>> rings) const
    {
        // A little light in it, more the further out
        for (int y = static_cast<int>(apex.y - reach); y < static_cast<int>(apex.y); ++y)
        {
            for (int x = 0; x < canvas.width; ++x)
            {
                const glm::vec2 off{static_cast<float>(x) + 0.5f - apex.x, apex.y - static_cast<float>(y) - 0.5f};
                const float away = glm::length(off) / reach;
                if (away < 1.0f && std::abs(off.x) < off.y)
                {
                    canvas.Mix(x, y, face.faint, 0.25f + 0.6f * away * away);
                }
            }
        }
        for (int ray = -2; ray <= 2; ++ray)
        {
            const bool edge = std::abs(ray) == 2;
            const float bearing = kFanHalf * static_cast<float>(ray) * 0.5f;
            canvas.Stroke(At(bearing, 0.06f), At(bearing, 1.0f), edge ? 2.5f : 1.0f, edge ? face.ink : face.dim, edge ? 1.0f : 0.6f);
        }
        for (const auto& [share, name] : rings)
        {
            const bool edge = share >= 1.0f;
            canvas.Ring(apex, reach * share, edge ? 2.5f : 1.2f, edge ? face.ink : face.dim, 1.0f, -kFanHalf, kFanHalf);
            const glm::vec2 at = At(kFanHalf, share);
            canvas.Text(static_cast<int>(at.x) - canvas.TextWidth(name, 2) + (edge ? 10 : 6), static_cast<int>(at.y) + 12, name, face.dim, 2);
        }
    }
};

void Glow(ScreenCanvas& canvas, const glm::vec2& at, float radius, Rgb colour, float bright)
{
    canvas.Disc(at, radius * 3.2f, colour, 0.5f * bright, true);
    canvas.Disc(at, radius, colour, 0.35f + 0.65f * bright);
    canvas.Disc(at, radius * 0.45f, kWhite, bright);
}

Rgb Dimmed(Rgb colour, float by)
{
    const auto part = [by](uint8_t value) { return static_cast<uint8_t>(std::lround(static_cast<float>(value) * by)); };
    return {part(colour.r), part(colour.g), part(colour.b)};
}

// An ore's colour as bright as a screen has it, and its name in a word
Rgb OreColour(const ResourceDef& ore)
{
    const glm::vec3 bright = ore.color * (245.0f / std::max({ore.color.r, ore.color.g, ore.color.b, 0.01f}));
    return {static_cast<uint8_t>(bright.r), static_cast<uint8_t>(bright.g), static_cast<uint8_t>(bright.b)};
}
std::string OreName(const ResourceDef& ore)
{
    std::string name = ore.name.substr(0, ore.name.find(' '));
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return name;
}

} // namespace

void PredationGame::BuildDeviceFaces()
{
    // What a device's screen shows lying on a bench or in the bag
    TextureLibrary& textures = m_app->GetTextures();
    for (const char* key : {"site_map", "objective_tracker", "motion_tracker", "direction_finder", "wide_tracker", "ore_tracker", "radio"})
    {
        const ItemDefinition* item = m_items.Get(m_items.IdOf(key));
        if (item == nullptr || item->device.empty())
        {
            continue;
        }
        const int high = ScreenHigh(*item);
        const Face& face = item->device == "map" ? kPlanFace : item->device == "finder" ? kFinderFace : kRadarFace;
        ScreenCanvas canvas(kScreenWide, high);
        canvas.Clear(face.glass);
        if (item->device == "map")
        {
            constexpr std::array<glm::vec4, 6> kRooms{glm::vec4(48, 90, 180, 210), glm::vec4(180, 90, 336, 170), glm::vec4(180, 170, 230, 420), glm::vec4(230, 170, 336, 300),
                                                      glm::vec4(48, 210, 180, 330), glm::vec4(230, 300, 336, 420)};
            for (size_t i = 0; i < kRooms.size(); ++i)
            {
                const glm::vec4& room = kRooms[i];
                canvas.Fill(room.x, room.y, room.z, room.w, i == 2 ? Rgb{10, 24, 32} : Rgb{18, 44, 57});
                canvas.Stroke({room.x, room.y}, {room.z, room.y}, 3.0f, face.ink);
                canvas.Stroke({room.z, room.y}, {room.z, room.w}, 3.0f, face.ink);
                canvas.Stroke({room.z, room.w}, {room.x, room.w}, 3.0f, face.ink);
                canvas.Stroke({room.x, room.w}, {room.x, room.y}, 3.0f, face.ink);
            }
            Header(canvas, face, "SITE MAP");
        }
        else if (item->device == "radio")
        {
            canvas.Text(20, high / 2 - 35, "CH 1", face.dim, 10);
        }
        else if (item->device == "wide")
        {
            const float round = (static_cast<float>(high) - 44.0f) * 0.5f - 10.0f;
            const glm::vec2 hub{round + 14.0f, 44.0f + round + 10.0f};
            canvas.Ring(hub, round, 2.5f, face.ink);
            canvas.Ring(hub, round * 0.55f, 1.2f, face.dim);
            canvas.Disc(hub, 5.0f, face.ink);
            Header(canvas, face, "OBJECTIVES");
        }
        else if (item->device == "ore")
        {
            const Fan fan(canvas);
            fan.Draw(canvas, face, {{0.33f, ""}, {0.66f, ""}, {1.0f, ""}});
            int marked = 0;
            for (const char* ore : {"res_iron", "res_copper", "res_helium3"})
            {
                if (const ResourceDef* def = m_resourceRules.Find(ore))
                {
                    const glm::vec2 at = fan.At(glm::radians(-24.0f + 22.0f * static_cast<float>(marked)), marked == 1 ? 0.8f : 0.5f);
                    canvas.FillQuad(at + glm::vec2(0.0f, -10.0f), at + glm::vec2(10.0f, 0.0f), at + glm::vec2(0.0f, 10.0f), at + glm::vec2(-10.0f, 0.0f), OreColour(*def));
                }
                ++marked;
            }
            Header(canvas, face, "ORE");
        }
        else if (item->device == "finder")
        {
            const glm::vec2 hub{static_cast<float>(kScreenWide) * 0.5f, 216.0f};
            canvas.Ring(hub, 148.0f, 3.0f, face.ink);
            canvas.Stroke(hub, hub + glm::vec2(52.0f, -118.0f), 5.0f, face.ink);
            canvas.Disc(hub, 10.0f, face.ink);
            Header(canvas, face, "DIRECTION FINDER");
        }
        else
        {
            const Fan fan(canvas);
            fan.Draw(canvas, face, {{0.33f, ""}, {0.66f, ""}, {1.0f, ""}});
            Glow(canvas, fan.At(0.2f, 0.6f), 9.0f, face.ink, 0.9f);
            Header(canvas, face, item->device == "motion" ? "MOTION" : "OBJECTIVE");
        }
        canvas.Lines();
        const TextureHandle texture = textures.CreateDynamic(kScreenWide, high, "device_face_" + item->device);
        textures.Update(texture, canvas.image);
        SetDeviceFace(item->device, texture);
    }
}

bool PredationGame::SiteOffline() const
{
    return m_facility.Built() && m_missionPlan.Valid() && m_mission.stage == MissionState::Stage::Find && !m_mission.found && !m_missionPlan.TrackerWorks();
}

std::vector<glm::vec3> PredationGame::ObjectivePlaces() const
{
    std::vector<glm::vec3> places;
    using Stage = MissionState::Stage;
    if (!m_facility.Built() || !m_missionPlan.Valid() || m_mission.stage == Stage::None || m_mission.stage == Stage::Over)
    {
        return places;
    }
    if (m_mission.stage == Stage::Carry)
    {
        places.push_back(m_facility.Shuttle().Home().position + glm::vec3(0.0f, 1.0f, 0.0f));
        return places;
    }
    const bool known = m_missionPlan.mapGiven || m_mission.found;
    if (m_missionPlan.AtMarkers())
    {
        for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
        {
            if (m_missionPlan.kind != MissionPlan::Kind::Survey || ((m_mission.readings >> m) & 1u) == 0u)
            {
                places.push_back(m_missionPlan.markers[m] + glm::vec3(0.0f, 1.0f, 0.0f));
            }
        }
        return places;
    }
    if (m_missionPlan.kind == MissionPlan::Kind::Samples)
    {
        for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
        {
            if (((m_mission.cored >> m) & 1u) == 0u)
            {
                places.push_back(m_missionPlan.markers[m] + glm::vec3(0.0f, 0.5f, 0.0f));
            }
        }
        return places;
    }
    if (m_missionPlan.kind == MissionPlan::Kind::Beacon)
    {
        if (!m_missionPlan.markers.empty())
        {
            places.push_back(m_missionPlan.markers.front() + glm::vec3(0.0f, 1.0f, 0.0f));
        }
        return places;
    }
    if (known)
    {
        places.push_back(m_missionPlan.terminal);
        glm::vec3 board;
        float yaw = 0.0f;
        if (m_missionPlan.powerOut && !m_mission.powered && MissionBreakerAt(board, yaw))
        {
            places.push_back(board);
        }
        if (m_missionPlan.Faulted() && !m_mission.supplied)
        {
            places.push_back(m_missionPlan.fuseBox);
        }
        if (m_missionPlan.chain && !MissionRules::PlantReady(m_mission, m_missionPlan))
        {
            places.push_back(m_missionPlan.filler);
            places.push_back(m_missionPlan.pump);
            places.push_back(m_missionPlan.valves);
        }
        if (m_missionPlan.AtRack() && m_missionPlan.data == MissionPlan::Data::Damaged && (m_mission.rack & MissionState::kDonorTaken) == 0u)
        {
            places.push_back(m_missionPlan.donor);
        }
    }
    if (m_missionPlan.feedCut && !m_mission.fed)
    {
        places.push_back(m_missionPlan.cabinet + glm::vec3(0.0f, 0.9f, 0.0f));
    }
    if (m_missionPlan.Secured() && !m_mission.unlocked && (m_mission.seen & MissionState::kSeenNote) != 0u)
    {
        places.push_back(m_missionPlan.clue);
    }
    return places;
}

bool PredationGame::ObjectiveTargetRaw(const glm::vec3& here, glm::vec3& at) const
{
    if (m_ship.Contains(here))
    {
        // Or, with contracts on offer and none taken on
        const bool offered = Contracts::Offered(m_campaign) > 0 &&
                             std::none_of(m_campaign.contracts.begin(), m_campaign.contracts.end(), [](const CampaignState::Contract& contract)
                                          { return contract.status == CampaignState::Contract::Status::Accepted; });
        at = m_shipReady                                                          ? m_ship.Shuttle().Home().position
             : m_campaignOpen && offered && !m_campaign.plan.set && m_terminalScreen.IsValid() ? m_ship.OpsTerminal().position
                                                                                  : m_ship.BriefingConsole().position;
        return true;
    }
    if (!m_facility.Built() || !m_facility.Contains(here) || !m_missionPlan.Valid())
    {
        return false;
    }
    // A beacon: its next part where it lies, or the high point it goes up on once somebody has it
    if (m_missionPlan.kind == MissionPlan::Kind::Beacon && m_mission.stage == MissionState::Stage::Find && !m_missionPlan.markers.empty())
    {
        const int next = MissionRules::NextBeaconPart(m_mission);
        at = m_missionPlan.markers.front() + glm::vec3(0.0f, 1.0f, 0.0f);
        if (next < MissionSpec::kBeaconParts && !CrewCarries(m_beaconItems[static_cast<size_t>(next)]))
        {
            float best = 1.0e9f;
            for (const WorldObjects::Pickup& pickup : m_world.Pickups())
            {
                const Transform* lies = pickup.alive && pickup.item == m_beaconItems[static_cast<size_t>(next)] ? m_scene.GetTransform(pickup.entity) : nullptr;
                if (lies != nullptr && glm::distance(lies->position, here) < best)
                {
                    best = glm::distance(lies->position, here);
                    at = lies->position;
                }
            }
            if (best >= 1.0e9f && !m_missionProps.CrateSlots().empty())
            {
                at = m_missionProps.CrateSlots().front().at;
            }
        }
        return true;
    }
    if (m_missionPlan.kind == MissionPlan::Kind::Samples && m_mission.stage == MissionState::Stage::Find)
    {
        if (m_mission.drillAt != 0 && static_cast<size_t>(m_mission.drillAt - 1) < m_missionPlan.markers.size())
        {
            at = m_missionPlan.markers[static_cast<size_t>(m_mission.drillAt - 1)] + glm::vec3(0.0f, 1.2f, 0.0f);
            return true;
        }
        if (!CrewCarries(m_drillItem))
        {
            at = m_missionProps.CrateSlots().empty() ? m_missionPlan.terminal : m_missionProps.CrateSlots().front().at;
            for (const WorldObjects::Pickup& pickup : m_world.Pickups())
            {
                if (pickup.alive && pickup.item == m_drillItem)
                {
                    if (const Transform* where = m_scene.GetTransform(pickup.entity))
                    {
                        at = where->position;
                    }
                }
            }
            return true;
        }
        float best = 1.0e9f;
        for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
        {
            const float d = glm::distance(here, m_missionPlan.markers[m]);
            if (((m_mission.cored >> m) & 1u) == 0u && d < best)
            {
                best = d;
                at = m_missionPlan.markers[m] + glm::vec3(0.0f, 0.5f, 0.0f);
            }
        }
        if (best >= 1.0e9f)
        {
            at = m_missionProps.ColdCaseAt();
        }
        return true;
    }
    // The step at the top of what the crew is told to do
    using Step = Objectives::Kind;
    Objectives::Graph steps = m_objectives;
    Objectives::Update(steps, m_mission, m_missionFoundNoPower);
    const std::vector<int> open = steps.Open();
    const Step now = open.empty() ? Step::Carry : steps.steps[static_cast<size_t>(open.front())].def->kind;
    if (m_mission.stage == MissionState::Stage::Find && !m_missionPlan.AtMarkers())
    {
        float yaw = 0.0f;
        if (now == Step::RestorePower && MissionBreakerAt(at, yaw))
        {
            return true;
        }
        if (now == Step::Route)
        {
            at = m_missionPlan.cabinet + glm::vec3(0.0f, 0.9f, 0.0f);
            return true;
        }
        if (now == Step::Repair)
        {
            at = m_missionPlan.fuseBox;
            return true;
        }
        if (now == Step::Code && (m_mission.seen & MissionState::kSeenNote) != 0u && !m_hintRead)
        {
            at = m_missionPlan.clue;
            return true;
        }
    }
    // A plant's chain
    if ((now == Step::Fuel || now == Step::Prime || now == Step::Valves) && m_mission.stage == MissionState::Stage::Find && (m_missionPlan.mapGiven || m_mission.found))
    {
        if (now == Step::Fuel)
        {
            const bool fuelCarried = CrewCarries(m_fuelItem);
            at = fuelCarried ? m_missionPlan.filler : m_missionPlan.fuelCan;
            for (const WorldObjects::Pickup& pickup : m_world.Pickups())
            {
                if (!fuelCarried && pickup.alive && pickup.item == m_fuelItem)
                {
                    if (const Transform* where = m_scene.GetTransform(pickup.entity))
                    {
                        at = where->position;
                    }
                }
            }
        }
        else
        {
            at = now == Step::Prime ? m_missionPlan.pump : m_missionPlan.valves;
        }
        return true;
    }
    // The data in a server rack
    if (m_missionPlan.AtRack() && (m_mission.stage == MissionState::Stage::Find || m_mission.stage == MissionState::Stage::Downloading ||
                                   (m_mission.stage == MissionState::Stage::Carry && (m_mission.rack & MissionState::kRackUnit) != 0u)))
    {
        at = m_missionPlan.terminal;
        if (m_mission.stage == MissionState::Stage::Find && m_missionPlan.data == MissionPlan::Data::Damaged && (m_mission.rack & MissionState::kRackBoard) == 0u &&
            (m_mission.rack & MissionState::kDonorTaken) == 0u && !CrewCarries(m_boardItem))
        {
            at = m_missionPlan.donor;
        }
        if (m_mission.stage == MissionState::Stage::Find && m_missionPlan.data == MissionPlan::Data::Archive && (m_mission.rack & MissionState::kRackUnit) == 0u &&
            !CrewCarries(m_copyItem) && !m_missionProps.CrateSlots().empty())
        {
            at = m_missionProps.CrateSlots().front().at;
        }
        return m_missionPlan.mapGiven || m_mission.found || at != m_missionPlan.terminal;
    }
    // A survey: carrying a marker, the nearest point with none planted
    if (m_missionPlan.kind == MissionPlan::Kind::Survey && m_mission.stage == MissionState::Stage::Find)
    {
        const bool carrying = m_markerItem != kInvalidItem && m_inventory.CountOf(m_markerItem) > 0;
        const auto nearest = [&](auto wanted)
        {
            float best = 1.0e9f;
            for (int m = 0; m < m_mission.markers; ++m)
            {
                const float distance = glm::distance(here, m_missionPlan.markers[static_cast<size_t>(m)]);
                if (wanted(m_mission.survey[static_cast<size_t>(m)], m) && distance < best)
                {
                    best = distance;
                    at = m_missionPlan.markers[static_cast<size_t>(m)] + glm::vec3(0.0f, 1.0f, 0.0f);
                }
            }
            return best < 1.0e9f;
        };
        const auto empty = [](const MissionState::Marker& one, int) { return (one.setup & (MissionState::kPlanted | MissionState::kPacked)) == 0u; };
        if (carrying && nearest(empty))
        {
            return true;
        }
        if (nearest(empty))
        {
            // One to fetch, wherever it lies; else the point somebody else is taking theirs to
            float best = 1.0e9f;
            for (const WorldObjects::Pickup& pickup : m_world.Pickups())
            {
                const Transform* lies = pickup.alive && pickup.item == m_markerItem ? m_scene.GetTransform(pickup.entity) : nullptr;
                if (lies != nullptr && glm::distance(lies->position, here) < best)
                {
                    best = glm::distance(lies->position, here);
                    at = lies->position;
                }
            }
            return true;
        }
        if (nearest([](const MissionState::Marker& one, int) { return (one.setup & MissionState::kPlanted) != 0u && !MissionRules::MarkerWorking(one); }))
        {
            return true;
        }
        return nearest([&](const MissionState::Marker&, int m) { return ((m_mission.readings >> m) & 1u) == 0u; });
    }
    // A signal: its transmitter, the one marker
    if (m_missionPlan.AtTransmitter() && (m_mission.stage == MissionState::Stage::Find || m_mission.stage == MissionState::Stage::Downloading))
    {
        if (!m_mission.found)
        {
            return false;
        }
        at = m_missionPlan.markers.front() + glm::vec3(0.0f, 1.0f, 0.0f);
        return true;
    }
    switch (m_mission.stage)
    {
    case MissionState::Stage::Find:
    {
        if (!m_missionPlan.mapGiven && !m_mission.found)
        {
            return false;
        }
        at = m_missionPlan.terminal;
        return true;
    }
    case MissionState::Stage::Downloading:
        at = m_missionPlan.terminal;
        return true;
    case MissionState::Stage::Carry:
        at = m_facility.Shuttle().Home().position;
        return true;
    case MissionState::Stage::None:
    case MissionState::Stage::Over:
        break;
    }
    return false;
}

void PredationGame::DrawMapScreen(ImageData& out, int high, const glm::vec3& here, float yaw) const
{
    const Face& face = kPlanFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    const float middle = kScreenWide * 0.5f;

    const bool aboard = m_ship.Contains(here);
    const bool atSite = m_facility.Built() && m_facility.Contains(here) && m_missionPlan.Valid();
    if (!aboard && !atSite)
    {
        Header(canvas, face, "SITE MAP");
        Middled(canvas, middle, high / 2 - 10, "NO MAP DATA", face.dim, 3);
        canvas.Lines();
        out = std::move(canvas.image);
        return;
    }
    const float across = aboard ? kMapAcrossShip : (m_missionPlan.mapGiven || m_mission.found ? kMapAcrossMapped : kMapAcrossUnmapped);
    const float scale = static_cast<float>(kScreenWide) / across;
    // Turned with whoever holds it, the way they face up the screen
    const glm::vec2 ahead{std::sin(yaw), -std::cos(yaw)};
    const glm::vec2 side{std::cos(yaw), std::sin(yaw)};
    const glm::vec2 centre{middle, static_cast<float>(high) * 0.52f};
    const auto at = [&](float x, float z)
    {
        const glm::vec2 offset{x - here.x, z - here.z};
        return centre + glm::vec2(glm::dot(offset, side), -glm::dot(offset, ahead)) * scale;
    };
    const auto shown = [&](const glm::vec2& p, float room)
    { return p.x > -room && p.y > 44.0f - room && p.x < static_cast<float>(kScreenWide) + room && p.y < static_cast<float>(high) + room; };
    const auto quad = [&](float x0, float z0, float x1, float z1, Rgb fill)
    {
        if (shown(at((x0 + x1) * 0.5f, (z0 + z1) * 0.5f), std::max(std::abs(x1 - x0), std::abs(z1 - z0)) * scale))
        {
            canvas.FillQuad(at(x0, z0), at(x1, z0), at(x1, z1), at(x0, z1), fill);
        }
    };
    const auto wall = [&](float x0, float z0, float x1, float z1, float wide, Rgb colour)
    {
        const glm::vec2 a = at(x0, z0);
        const glm::vec2 b = at(x1, z1);
        if (shown((a + b) * 0.5f, glm::distance(a, b)))
        {
            canvas.Stroke(a, b, wide, colour);
        }
    };
    // Ground, marked every ten metres
    if (!aboard)
    {
        const float reach = across * 1.1f;
        for (float x = std::ceil((here.x - reach) / 10.0f) * 10.0f; x < here.x + reach; x += 10.0f)
        {
            for (float z = std::ceil((here.z - reach) / 10.0f) * 10.0f; z < here.z + reach; z += 10.0f)
            {
                const glm::vec2 p = at(x, z);
                if (shown(p, 4.0f))
                {
                    canvas.Stroke(p - glm::vec2(4.0f, 0.0f), p + glm::vec2(4.0f, 0.0f), 1.5f, face.dim, 0.7f);
                    canvas.Stroke(p - glm::vec2(0.0f, 4.0f), p + glm::vec2(0.0f, 4.0f), 1.5f, face.dim, 0.7f);
                }
            }
        }
    }
    constexpr Rgb kRoom{14, 44, 26};
    constexpr Rgb kHall{8, 24, 14};
    constexpr Rgb kMine{30, 86, 50};
    std::string title = "OUTSIDE";
    if (aboard)
    {
        // The one deck
        title = "SHIP";
        for (const glm::vec4& room : ShipMap::DeckPlan(0))
        {
            const glm::vec4 r{ShipSpec::kOrigin.x + room.x, ShipSpec::kOrigin.z + room.y, ShipSpec::kOrigin.x + room.z, ShipSpec::kOrigin.z + room.w};
            const bool mine = here.x > r.x && here.x < r.z && here.z > r.y && here.z < r.w;
            quad(r.x, r.y, r.z, r.w, mine ? kMine : kRoom);
            wall(r.x, r.y, r.z, r.y, 2.5f, face.ink);
            wall(r.z, r.y, r.z, r.w, 2.5f, face.ink);
            wall(r.z, r.w, r.x, r.w, 2.5f, face.ink);
            wall(r.x, r.w, r.x, r.y, 2.5f, face.ink);
        }
    }
    else
    {
        const SitePlan& site = m_facility.Plan();
        // The pad
        const glm::vec3 pad = site.ShuttleBase();
        if (const glm::vec2 p = at(pad.x, pad.z); shown(p, 8.0f * scale))
        {
            canvas.Ring(p, 7.0f * scale, 2.0f, face.dim);
        }
        // A ship's rooms, those on the deck you are on
        if (site.hull.ship != nullptr)
        {
            const AdriftPlan& ship = *site.hull.ship;
            const glm::vec3 mine = site.hull.Local(here);
            const auto inside = [&](const AdriftPlan::Room& room)
            { return mine.x > room.low.x && mine.x < room.high.x && mine.z > room.low.z && mine.z < room.high.z && mine.y > room.low.y - 0.6f && mine.y < room.high.y; };
            float deck = 0.0f;
            for (const AdriftPlan::Room& room : ship.rooms)
            {
                if (inside(room))
                {
                    deck = room.low.y;
                    title = "SHIP";
                }
            }
            for (const AdriftPlan::Room& room : ship.rooms)
            {
                if (std::abs(room.low.y - deck) > 0.5f)
                {
                    continue;
                }
                glm::vec2 corners[4];
                for (size_t k = 0; k < 4; ++k)
                {
                    const glm::vec3 corner = site.hull.World({k == 0 || k == 3 ? room.low.x : room.high.x, room.low.y, k < 2 ? room.low.z : room.high.z});
                    corners[k] = {corner.x, corner.z};
                }
                const glm::vec2 middleOf = (corners[0] + corners[2]) * 0.5f;
                if (!shown(at(middleOf.x, middleOf.y), glm::distance(corners[0], corners[2]) * scale))
                {
                    continue;
                }
                canvas.FillQuad(at(corners[0].x, corners[0].y), at(corners[1].x, corners[1].y), at(corners[2].x, corners[2].y), at(corners[3].x, corners[3].y), inside(room) ? kMine : kRoom);
                for (size_t k = 0; k < 4; ++k)
                {
                    wall(corners[k].x, corners[k].y, corners[(k + 1) % 4].x, corners[(k + 1) % 4].y, 2.5f, face.ink);
                }
            }
        }
        for (const FacilityLayout& building : site.buildings)
        {
            glm::vec2 lo;
            glm::vec2 hi;
            SitePlan::Footprint(building, 0.0f, lo, hi);
            if (site.hull.ship != nullptr)
            {
                break;
            }
            if (!shown(at((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f), glm::length(hi - lo) * 0.5f * scale))
            {
                continue;
            }
            int floor = building.ground;
            int mine = -1;
            const auto cellX = [&](int x) { return building.origin.x + static_cast<float>(x) * FacilityLayout::kCell; };
            const auto cellZ = [&](int z) { return building.origin.z + static_cast<float>(z) * FacilityLayout::kCell; };
            if (here.x > lo.x && here.x < hi.x && here.z > lo.y && here.z < hi.y)
            {
                floor = std::clamp(static_cast<int>(std::floor((here.y - building.origin.y + 0.5f) / FacilityLayout::kStorey)), 0, building.floors - 1);
                const int x = static_cast<int>(std::floor((here.x - building.origin.x) / FacilityLayout::kCell));
                const int z = static_cast<int>(std::floor((here.z - building.origin.z) / FacilityLayout::kCell));
                mine = x >= 0 && z >= 0 && x < building.width && z < building.depth ? building.RoomAt(floor, x, z) : -1;
                title = mine >= 0 ? FacilityMap::RoomNumber(building, mine) + " " + FacilityMap::RoomName(building.rooms[static_cast<size_t>(mine)])
                                  : building.outside.label + "  FLOOR " + FacilityMap::FloorLabel(building, floor);
            }
            const auto cellOf = [&](int x, int z)
            { return x >= 0 && z >= 0 && x < building.width && z < building.depth ? building.At(floor, x, z) : FacilityLayout::Cell::Solid; };
            const auto open = [&](int x, int z)
            {
                const FacilityLayout::Cell cell = cellOf(x, z);
                return cell == FacilityLayout::Cell::Room || cell == FacilityLayout::Cell::Corridor || cell == FacilityLayout::Cell::Stair;
            };
            for (int z = 0; z < building.depth; ++z)
            {
                for (int x = 0; x < building.width; ++x)
                {
                    if (!open(x, z))
                    {
                        continue;
                    }
                    const FacilityLayout::Cell cell = cellOf(x, z);
                    quad(cellX(x), cellZ(z), cellX(x + 1), cellZ(z + 1),
                         mine >= 0 && building.RoomAt(floor, x, z) == mine ? kMine : cell == FacilityLayout::Cell::Room ? kRoom : kHall);
                }
            }
            // The ways between its floors: a flight's treads and an arrow up it or down, a ladder's rungs, a lift's car crossed through
            for (const FacilityLayout::Stairwell& well : building.stairwells)
            {
                if (floor < well.floor || floor > well.Top())
                {
                    continue;
                }
                const glm::vec2 low{cellX(well.min.x), cellZ(well.min.y)};
                const glm::vec2 far{cellX(well.max.x + 1), cellZ(well.max.y + 1)};
                const float length = well.alongX ? far.x - low.x : far.y - low.y;
                const auto put = [&](float along, float across)
                {
                    const float a = well.rising ? along : length - along;
                    return low + (well.alongX ? glm::vec2(a, across) : glm::vec2(across, a));
                };
                const auto line = [&](float a0, float c0, float a1, float c1, float wide, Rgb colour)
                {
                    const glm::vec2 p = put(a0, c0);
                    const glm::vec2 q = put(a1, c1);
                    wall(p.x, p.y, q.x, q.y, wide, colour);
                };
                constexpr float kWide = FacilityLayout::kCell;
                constexpr float kIn = 0.45f;
                if (well.way == FacilityLayout::Stairwell::Way::Flight)
                {
                    constexpr float kFrom = 1.0f;
                    const float to = kFrom + static_cast<float>(FacilityMap::kSteps) * FacilityMap::kStepRun;
                    const float middleOf = kWide * 0.5f;
                    constexpr int kTreads = 9;
                    for (int tread = 0; tread <= kTreads; ++tread)
                    {
                        const float a = glm::mix(kFrom, to, static_cast<float>(tread) / static_cast<float>(kTreads));
                        line(a, kIn, a, kWide - kIn, tread == 0 || tread == kTreads ? 2.5f : 1.5f, tread == 0 || tread == kTreads ? face.ink : face.dim);
                    }
                    line(kFrom, kIn, to, kIn, 2.0f, face.ink);
                    line(kFrom, kWide - kIn, to, kWide - kIn, 2.0f, face.ink);
                    const bool up = floor == well.floor;
                    const float tail = up ? kFrom + 0.4f : to - 0.4f;
                    const float head = up ? to - 0.5f : kFrom + 0.5f;
                    const float back = up ? -0.7f : 0.7f;
                    line(tail, middleOf, head, middleOf, 3.0f, face.lit);
                    line(head, middleOf, head + back, middleOf - 0.5f, 3.0f, face.lit);
                    line(head, middleOf, head + back, middleOf + 0.5f, 3.0f, face.lit);
                }
                else if (well.way == FacilityLayout::Stairwell::Way::Ladder)
                {
                    line(0.6f, 1.0f, length - 0.6f, 1.0f, 2.0f, face.ink);
                    line(0.6f, kWide - 1.0f, length - 0.6f, kWide - 1.0f, 2.0f, face.ink);
                    for (float a = 0.8f; a < length - 0.6f; a += 0.45f)
                    {
                        line(a, 1.0f, a, kWide - 1.0f, 2.0f, face.dim);
                    }
                }
                else
                {
                    line(kIn, kIn, length - kIn, kIn, 2.0f, face.ink);
                    line(kIn, kWide - kIn, length - kIn, kWide - kIn, 2.0f, face.ink);
                    line(kIn, kIn, kIn, kWide - kIn, 2.0f, face.ink);
                    line(length - kIn, kIn, length - kIn, kWide - kIn, 2.0f, face.ink);
                    line(kIn, kIn, length - kIn, kWide - kIn, 1.5f, face.dim);
                    line(kIn, kWide - kIn, length - kIn, kIn, 1.5f, face.dim);
                }
            }
            // A wall wherever the next cell along is not open, or is another room's
            for (int z = 0; z < building.depth; ++z)
            {
                for (int x = 0; x < building.width; ++x)
                {
                    if (!open(x, z))
                    {
                        continue;
                    }
                    const int room = building.RoomAt(floor, x, z);
                    const auto shut = [&](int nx, int nz) { return !open(nx, nz) || building.RoomAt(floor, nx, nz) != room; };
                    if (!open(x - 1, z))
                    {
                        wall(cellX(x), cellZ(z), cellX(x), cellZ(z + 1), 3.0f, face.ink);
                    }
                    if (!open(x, z - 1))
                    {
                        wall(cellX(x), cellZ(z), cellX(x + 1), cellZ(z), 3.0f, face.ink);
                    }
                    if (shut(x + 1, z))
                    {
                        wall(cellX(x + 1), cellZ(z), cellX(x + 1), cellZ(z + 1), 3.0f, face.ink);
                    }
                    if (shut(x, z + 1))
                    {
                        wall(cellX(x), cellZ(z + 1), cellX(x + 1), cellZ(z + 1), 3.0f, face.ink);
                    }
                }
            }
            // The doorways through them, and the ways out
            const auto doorway = [&](const glm::ivec2& cell, int way, Rgb colour)
            {
                const glm::vec2 mid = way == 0 ? glm::vec2(cellX(cell.x + 1), cellZ(cell.y) + FacilityLayout::kCell * 0.5f)
                                               : glm::vec2(cellX(cell.x) + FacilityLayout::kCell * 0.5f, cellZ(cell.y + 1));
                const glm::vec2 half = way == 0 ? glm::vec2(0.0f, 0.62f) : glm::vec2(0.62f, 0.0f);
                wall(mid.x - half.x, mid.y - half.y, mid.x + half.x, mid.y + half.y, 5.0f, colour);
            };
            for (const FacilityLayout::Door& door : building.doors)
            {
                if (door.floor == floor)
                {
                    doorway(door.cell, door.side, door.locked ? face.lit : kRoom);
                }
            }
            for (const FacilityLayout::Exit& exit : building.exits)
            {
                if (floor == building.ground)
                {
                    const glm::ivec2 cell = exit.side == 0 ? exit.cell - glm::ivec2(1, 0) : exit.side == 2 ? exit.cell - glm::ivec2(0, 1) : exit.cell;
                    doorway(cell, exit.side < 2 ? 0 : 1, {120, 232, 150});
                }
            }
            // Its rooms' numbers, as on their doors
            for (size_t r = 0; r < building.rooms.size(); ++r)
            {
                const FacilityLayout::Room& room = building.rooms[r];
                const glm::vec2 p = at((cellX(room.min.x) + cellX(room.max.x + 1)) * 0.5f, (cellZ(room.min.y) + cellZ(room.max.y + 1)) * 0.5f);
                if (room.floor == floor && shown(p, 20.0f) && glm::distance(p, centre) > 24.0f)
                {
                    Middled(canvas, p.x, static_cast<int>(p.y) - 7, FacilityMap::RoomNumber(building, static_cast<int>(r)), static_cast<int>(r) == mine ? kWhite : face.dim, 2);
                }
            }
        }
        // The way home, along the edge while it is off the plan
        if (m_facility.Shuttle().Built())
        {
            const glm::vec3 parked = m_facility.Shuttle().Home().position;
            glm::vec2 p = at(parked.x, parked.z);
            const glm::vec2 lo{22.0f, 66.0f};
            const glm::vec2 hi{static_cast<float>(kScreenWide) - 22.0f, static_cast<float>(high) - 22.0f};
            if (p.x < lo.x || p.y < lo.y || p.x > hi.x || p.y > hi.y)
            {
                const glm::vec2 to = p - centre;
                const float shareX = to.x > 0.0f ? (hi.x - centre.x) / to.x : to.x < 0.0f ? (lo.x - centre.x) / to.x : 1.0e6f;
                const float shareY = to.y > 0.0f ? (hi.y - centre.y) / to.y : to.y < 0.0f ? (lo.y - centre.y) / to.y : 1.0e6f;
                p = centre + to * std::min(shareX, shareY);
                const glm::vec2 d = glm::normalize(to);
                const glm::vec2 n{-d.y, d.x};
                canvas.FillQuad(p + d * 12.0f, p - d * 8.0f + n * 10.0f, p - d * 8.0f, p - d * 8.0f - n * 10.0f, face.lit);
            }
            else
            {
                canvas.FillQuad(p + glm::vec2(0.0f, -11.0f), p + glm::vec2(11.0f, 0.0f), p + glm::vec2(0.0f, 11.0f), p + glm::vec2(-11.0f, 0.0f), face.lit);
                canvas.Ring(p, 16.0f, 2.0f, face.lit);
            }
        }
    }
    // Everybody else
    const auto crew = [&](const glm::vec3& where)
    {
        if (glm::distance(where, here) > 0.3f)
        {
            const glm::vec2 p = at(where.x, where.z);
            canvas.Disc(p, 8.0f, face.glass);
            canvas.Disc(p, 5.5f, kCrew);
        }
    };
    for (const RemotePlayerView& other : RemotePlayers())
    {
        if (other.alive)
        {
            crew(other.position);
        }
    }
    if (m_player.State().alive)
    {
        crew(m_player.State().position);
    }
    // You, and the way you look
    constexpr int kLook = 74;
    for (int y = static_cast<int>(centre.y) - kLook; y < static_cast<int>(centre.y); ++y)
    {
        for (int x = static_cast<int>(centre.x) - kLook; x <= static_cast<int>(centre.x) + kLook; ++x)
        {
            const glm::vec2 off{static_cast<float>(x) + 0.5f - centre.x, centre.y - static_cast<float>(y) - 0.5f};
            const float away = glm::length(off) / static_cast<float>(kLook);
            if (away < 1.0f && std::abs(off.x) < off.y * 0.7f)
            {
                canvas.Mix(x, y, kWhite, 0.2f * (1.0f - away));
            }
        }
    }
    canvas.Disc(centre, 15.0f, face.glass, 0.7f);
    const glm::vec2 tip = centre + glm::vec2(0.0f, -13.0f);
    const glm::vec2 notch = centre + glm::vec2(0.0f, 5.0f);
    canvas.FillQuad(tip, centre + glm::vec2(9.0f, 10.0f), notch, notch, kWhite);
    canvas.FillQuad(tip, notch, notch, centre + glm::vec2(-9.0f, 10.0f), kWhite);
    Header(canvas, face, title);
    // North, at the top right, and ten metres along the foot
    const glm::vec2 hub{static_cast<float>(kScreenWide) - 30.0f, 74.0f};
    const glm::vec2 north{-std::sin(yaw), -std::cos(yaw)};
    const glm::vec2 over{-north.y, north.x};
    canvas.Disc(hub, 21.0f, face.glass, 0.85f);
    canvas.Ring(hub, 20.0f, 1.5f, face.dim);
    canvas.FillQuad(hub + north * 16.0f, hub + over * 6.0f, hub, hub - over * 6.0f, face.ink);
    canvas.FillQuad(hub - north * 16.0f, hub + over * 6.0f, hub, hub - over * 6.0f, face.dim);
    const float foot = static_cast<float>(high) - 18.0f;
    const float ten = 16.0f + 10.0f * scale;
    canvas.Stroke({16.0f, foot}, {ten, foot}, 2.0f, face.ink);
    canvas.Stroke({16.0f, foot - 6.0f}, {16.0f, foot}, 2.0f, face.ink);
    canvas.Stroke({ten, foot - 6.0f}, {ten, foot}, 2.0f, face.ink);
    canvas.Text(22, static_cast<int>(foot) - 20, "10 M", face.ink, 2);
    if (!aboard && !m_missionPlan.mapGiven && !m_mission.found)
    {
        canvas.Fill(0.0f, 46.0f, static_cast<float>(kScreenWide), 94.0f, face.glass);
        Middled(canvas, middle, 50, "SITE NETWORK DOWN", face.lit, 2);
        Middled(canvas, middle, 72, "NEARBY ROOMS ONLY", face.ink, 2);
    }
    canvas.Lines();
    out = std::move(canvas.image);
}

void PredationGame::DrawTrackerScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const
{
    const Face& face = kRadarFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    const Fan fan(canvas);
    const float middle = kScreenWide * 0.5f;
    // Its rings crowd together further out
    const auto shareOf = [](float metres) { return std::clamp(std::log(1.0f + metres) / std::log(151.0f), 0.1f, 1.0f); };
    fan.Draw(canvas, face, {{shareOf(10.0f), "10"}, {shareOf(40.0f), "40"}, {1.0f, "150"}});
    const auto bearingTo = [&](const glm::vec3& place, float& metres)
    {
        const glm::vec2 to{place.x - here.x, place.z - here.z};
        metres = glm::length(to);
        return std::remainder(std::atan2(to.x, -to.y) - yaw, glm::two_pi<float>());
    };
    glm::vec3 target{0.0f};
    std::string where;
    const bool found = ObjectiveTargetFrom(here, target, &where);
    if (found)
    {
        float metres = 0.0f;
        const float bearing = bearingTo(target, metres);
        if (std::abs(bearing) <= kFanHalf)
        {
            const glm::vec2 p = fan.At(bearing, shareOf(metres));
            canvas.Stroke(fan.At(bearing, 0.06f), p, 2.0f, face.lit, 0.25f + 0.3f * flash);
            canvas.Ring(p, 12.0f + 16.0f * (1.0f - flash), 2.0f, face.lit, flash);
            Glow(canvas, p, 8.0f, face.lit, 0.55f + 0.45f * flash);
        }
        else
        {
            // Off the fan: which way to turn
            const float way = bearing > 0.0f ? 1.0f : -1.0f;
            for (int mark = 0; mark < 3; ++mark)
            {
                const glm::vec2 tip{middle + way * (124.0f + 20.0f * static_cast<float>(mark)), fan.apex.y - 40.0f};
                const float lit = std::clamp(0.3f + flash * (1.2f - 0.3f * static_cast<float>(mark)), 0.0f, 1.0f);
                canvas.Stroke(tip - glm::vec2(way * 13.0f, 15.0f), tip, 5.0f, face.lit, lit);
                canvas.Stroke(tip - glm::vec2(way * 13.0f, -15.0f), tip, 5.0f, face.lit, lit);
            }
        }
        char number[16];
        std::snprintf(number, sizeof(number), "%d", static_cast<int>(std::lround(metres)));
        const int from = static_cast<int>(middle) - (canvas.TextWidth(number, 9) + 34) / 2;
        canvas.Text(from, 62, number, face.ink, 9);
        canvas.Text(from + canvas.TextWidth(number, 9) + 14, 97, "M", face.dim, 4);
        // On another floor
        const float rise = target.y - here.y;
        if (std::abs(rise) > 2.4f)
        {
            const float way = rise > 0.0f ? -1.0f : 1.0f;
            const glm::vec2 tip{static_cast<float>(from) - 34.0f, 93.0f + way * 16.0f};
            canvas.FillQuad(tip, tip + glm::vec2(17.0f, -way * 30.0f), tip + glm::vec2(0.0f, -way * 30.0f), tip + glm::vec2(-17.0f, -way * 30.0f), face.lit);
        }
    }
    else
    {
        const std::string text = where.empty() ? "NO SIGNAL" : where;
        const bool offline = where.empty() && SiteOffline();
        Middled(canvas, middle, offline ? 64 : 80, text, face.lit, FitScale(canvas, text, 4, kScreenWide - 32));
        if (offline)
        {
            Middled(canvas, middle, 104, "SITE NETWORK DOWN", face.ink, 2);
        }
    }
    Header(canvas, face, found && !where.empty() ? where : std::string("OBJECTIVE"));
    canvas.Lines();
    out = std::move(canvas.image);
}

void PredationGame::DrawWideScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const
{
    const Face& face = kRadarFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    struct Place
    {
        glm::vec3 at;
        float metres;
        float bearing;
        bool now;
    };
    std::vector<Place> places;
    const auto add = [&](const glm::vec3& at, bool now)
    {
        if (std::any_of(places.begin(), places.end(), [&](const Place& other) { return glm::distance(other.at, at) < 1.0f; }))
        {
            return;
        }
        const glm::vec2 to{at.x - here.x, at.z - here.z};
        // Out of its range
        if (!now && glm::length(to) > 2000.0f)
        {
            return;
        }
        places.push_back({at, glm::length(to), std::remainder(std::atan2(to.x, -to.y) - yaw, glm::two_pi<float>()), now});
    };
    glm::vec3 target{0.0f};
    if (ObjectiveTargetFrom(here, target))
    {
        add(target, true);
    }
    for (const glm::vec3& place : ObjectivePlaces())
    {
        add(place, false);
    }
    std::sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.metres < b.metres; });

    // Its rings crowd together further out
    const Fan fan(canvas);
    const auto shareOf = [](float metres) { return std::clamp(std::log(1.0f + metres) / std::log(401.0f), 0.1f, 1.0f); };
    fan.Draw(canvas, face, {{shareOf(10.0f), "10"}, {shareOf(60.0f), "60"}, {1.0f, "400"}});
    const float middle = kScreenWide * 0.5f;
    // The nearest of them told across the top, three to the screen
    constexpr size_t kTold = 3;
    const size_t told = std::min(places.size(), kTold);
    const float each = static_cast<float>(kScreenWide - 24) / static_cast<float>(std::max<size_t>(told, 1));
    std::array<std::string, kTold> numbers;
    int large = 4;
    for (size_t p = 0; p < told; ++p)
    {
        numbers[p] = std::string(1, static_cast<char>('A' + static_cast<int>(p))) + " " + std::to_string(std::lround(places[p].metres));
        large = std::min(large, FitScale(canvas, numbers[p], 4, static_cast<int>(each) - 14));
    }
    int behind[2] = {0, 0};
    for (size_t p = 0; p < places.size(); ++p)
    {
        const Place& place = places[p];
        const Rgb ink = place.now ? face.lit : face.ink;
        const char letter[2] = {static_cast<char>('A' + static_cast<int>(std::min<size_t>(p, 25))), 0};
        const bool ahead = std::abs(place.bearing) <= kFanHalf;
        const float side = place.bearing > 0.0f ? 1.0f : -1.0f;
        // Off the fan: in the corner on the side to turn to
        const glm::vec2 at = ahead ? fan.At(place.bearing, shareOf(place.metres))
                                   : glm::vec2(middle + side * (middle - 20.0f - 26.0f * static_cast<float>(behind[side > 0.0f ? 1 : 0]++)), fan.apex.y - 18.0f);
        if (place.now)
        {
            canvas.Ring(at, 13.0f + 9.0f * (1.0f - flash), 2.0f, face.lit, flash);
        }
        canvas.Disc(at, 11.0f, ink);
        canvas.Text(static_cast<int>(at.x) - canvas.TextWidth(letter, 2) / 2 + 1, static_cast<int>(at.y) - 7, letter, face.glass, 2);
        if (p >= told)
        {
            continue;
        }
        const float centre = 12.0f + each * (static_cast<float>(p) + 0.5f);
        const int from = static_cast<int>(centre) - canvas.TextWidth(numbers[p].c_str(), large) / 2;
        canvas.Text(from, 56 + (4 - large) * 4, numbers[p].c_str(), ink, large);
        // On another floor
        if (const float rise = place.at.y - here.y; std::abs(rise) > 2.4f)
        {
            const float way = rise > 0.0f ? -1.0f : 1.0f;
            const glm::vec2 tip{static_cast<float>(from) - 14.0f, 69.0f + way * 9.0f};
            canvas.FillQuad(tip, tip + glm::vec2(9.0f, -way * 17.0f), tip + glm::vec2(0.0f, -way * 17.0f), tip + glm::vec2(-9.0f, -way * 17.0f), ink);
        }
    }
    if (places.empty())
    {
        const bool offline = SiteOffline();
        Middled(canvas, middle, offline ? 64 : 80, "NO SIGNAL", face.lit, 4);
        if (offline)
        {
            Middled(canvas, middle, 104, "SITE NETWORK DOWN", face.ink, 2);
        }
    }
    Header(canvas, face, "OBJECTIVES");
    canvas.Lines();
    out = std::move(canvas.image);
}

const ResourceDef* PredationGame::OreIn(const Deposit& deposit) const
{
    // What is dug, not what grows or what is left indoors
    return deposit.units > 0 && deposit.key != "res_biomass" && deposit.key.rfind("res_", 0) == 0 ? m_resourceRules.Find(deposit.key) : nullptr;
}

std::vector<const ResourceDef*> PredationGame::OreKinds() const
{
    std::vector<const ResourceDef*> kinds;
    for (const Deposit& deposit : m_deposits)
    {
        if (const ResourceDef* ore = OreIn(deposit); ore != nullptr && std::find(kinds.begin(), kinds.end(), ore) == kinds.end())
        {
            kinds.push_back(ore);
        }
    }
    // Always in the same order
    std::sort(kinds.begin(), kinds.end(), [](const ResourceDef* a, const ResourceDef* b) { return a->value < b->value; });
    return kinds;
}

std::vector<PredationGame::OreMark> PredationGame::OreMarks(const glm::vec3& here, float yaw) const
{
    std::vector<OreMark> marks;
    for (const Deposit& deposit : m_deposits)
    {
        const float metres = glm::distance(deposit.at, here);
        const ResourceDef* ore = metres <= kOreMetres ? OreIn(deposit) : nullptr;
        if (ore == nullptr)
        {
            continue;
        }
        // Strongest straight ahead, a trace of it from behind
        const float bearing = std::remainder(std::atan2(deposit.at.x - here.x, -(deposit.at.z - here.z)) - yaw, glm::two_pi<float>());
        const float ahead = metres < 2.5f ? 1.0f : glm::mix(0.12f, 1.0f, std::pow(std::max(std::cos(bearing), 0.0f), 3.0f));
        marks.push_back({ore, metres, bearing, std::pow(1.0f - metres / kOreMetres, 1.4f) * ahead});
    }
    std::sort(marks.begin(), marks.end(), [](const OreMark& a, const OreMark& b) { return a.metres < b.metres; });
    return marks;
}

void PredationGame::DrawOreScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const
{
    const Face& face = kRadarFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    const Fan fan(canvas);
    fan.Draw(canvas, face, {{30.0f / kOreMetres, "30"}, {60.0f / kOreMetres, "60"}, {1.0f, "90"}});
    // Over and back, a glow behind it
    constexpr float kSweepSeconds = 1.6f;
    const float over = std::fmod(m_deviceClock / kSweepSeconds, 2.0f);
    const float way = over < 1.0f ? 1.0f : -1.0f;
    const float sweep = kFanHalf * (over < 1.0f ? over * 2.0f - 1.0f : 3.0f - over * 2.0f);
    for (int trail = 0; trail < 14; ++trail)
    {
        const float at = sweep - way * glm::radians(1.4f) * static_cast<float>(trail);
        if (std::abs(at) <= kFanHalf)
        {
            canvas.Stroke(fan.At(at, 0.06f), fan.At(at, 0.99f), trail == 0 ? 3.0f : 6.0f, face.ink, trail == 0 ? 0.9f : 0.2f * (1.0f - static_cast<float>(trail) / 14.0f));
        }
    }
    const std::vector<OreMark> marks = OreMarks(here, yaw);
    const std::vector<const ResourceDef*> kinds = OreKinds();
    // What it is pointed at, or else the nearest in sight of it
    const OreMark* picked = nullptr;
    float best = 1.0e9f;
    for (const OreMark& mark : marks)
    {
        const float off = std::abs(mark.bearing) / glm::radians(8.0f);
        const float score = mark.metres / kOreMetres + (off < 1.0f ? 0.5f * off : 2.0f + off);
        if (std::abs(mark.bearing) <= kFanHalf && score < best)
        {
            best = score;
            picked = &mark;
        }
    }
    // Farthest first, so the near ones lie over them
    for (auto mark = marks.rbegin(); mark != marks.rend(); ++mark)
    {
        if (std::abs(mark->bearing) > kFanHalf)
        {
            continue;
        }
        const Rgb colour = OreColour(*mark->ore);
        const glm::vec2 at = fan.At(mark->bearing, std::max(mark->metres / kOreMetres, 0.08f));
        // Lit as the sweep goes by it, then fading
        const float gone = (sweep - mark->bearing) * way;
        const float since = gone >= 0.0f ? gone : 2.0f * kFanHalf + gone + 2.0f * (kFanHalf + mark->bearing * way);
        const float lit = std::clamp(1.0f - 0.55f * since / kFanHalf, 0.45f, 1.0f);
        const float size = 9.0f;
        canvas.Disc(at, size * 2.6f, colour, 0.45f * lit, true);
        canvas.FillQuad(at + glm::vec2(0.0f, -size), at + glm::vec2(size, 0.0f), at + glm::vec2(0.0f, size), at + glm::vec2(-size, 0.0f), Dimmed(colour, lit));
        if (&*mark == picked)
        {
            canvas.Ring(at, 17.0f + 6.0f * (1.0f - flash), 2.5f, face.lit, 0.55f + 0.45f * flash);
        }
    }
    const float middle = kScreenWide * 0.5f;
    if (picked != nullptr)
    {
        const std::string name = OreName(*picked->ore);
        char number[16];
        std::snprintf(number, sizeof(number), "%d", static_cast<int>(std::lround(picked->metres)));
        const Rgb colour = OreColour(*picked->ore);
        const int scale = FitScale(canvas, name, 5, 200);
        canvas.Text(18, 80 - (7 * scale) / 2, name.c_str(), colour, scale);
        canvas.Text(kScreenWide - 46 - canvas.TextWidth(number, 7), 56, number, face.ink, 7);
        canvas.Text(kScreenWide - 38, 84, "M", face.dim, 3);
    }
    else if (!marks.empty())
    {
        // Off the fan: which way to turn
        const float turn = marks.front().bearing > 0.0f ? 1.0f : -1.0f;
        for (int mark = 0; mark < 3; ++mark)
        {
            const glm::vec2 tip{middle + turn * (124.0f + 20.0f * static_cast<float>(mark)), fan.apex.y - 40.0f};
            const float lit = std::clamp(0.3f + flash * (1.2f - 0.3f * static_cast<float>(mark)), 0.0f, 1.0f);
            canvas.Stroke(tip - glm::vec2(turn * 13.0f, 15.0f), tip, 5.0f, face.lit, lit);
            canvas.Stroke(tip - glm::vec2(turn * 13.0f, -15.0f), tip, 5.0f, face.lit, lit);
        }
    }
    else
    {
        Middled(canvas, middle, 70, kinds.empty() ? "NO ORE" : "NONE NEAR", face.dim, 4);
    }
    // Every kind there is on the site, near or not
    if (!kinds.empty())
    {
        canvas.Text(18, 116, "ON SITE", face.dim, 2);
        for (size_t k = 0; k < kinds.size() && k < 4; ++k)
        {
            const Rgb colour = OreColour(*kinds[k]);
            const glm::vec2 at{27.0f + 180.0f * static_cast<float>(k % 2), 148.0f + 26.0f * static_cast<float>(k / 2)};
            constexpr float kSize = 8.0f;
            canvas.FillQuad(at + glm::vec2(0.0f, -kSize), at + glm::vec2(kSize, 0.0f), at + glm::vec2(0.0f, kSize), at + glm::vec2(-kSize, 0.0f), colour);
            const std::string name = OreName(*kinds[k]);
            const int scale = FitScale(canvas, name, 3, 150);
            canvas.Text(static_cast<int>(at.x) + 17, static_cast<int>(at.y) - (7 * scale) / 2, name.c_str(), colour, scale);
        }
    }
    Header(canvas, face, "ORE");
    canvas.Lines();
    out = std::move(canvas.image);
}

void PredationGame::DrawRadioScreen(ImageData& out, int high, const glm::vec3& here) const
{
    const Face& face = kPlanFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    canvas.Text(18, 24, "CH", face.dim, 6);
    char number[8];
    std::snprintf(number, sizeof(number), "%d", m_radioChannel);
    canvas.Text(112, 18, number, face.ink, 15);
    const bool sending = TalkingOnRadio() && m_voiceSending;
    const bool hearing = !sending && m_radioHeard > 0.0f;
    // How strongly it comes in
    float strength = 0.0f;
    if (glm::vec3 from{0.0f}; hearing && PlayerPositionIfKnown(m_radioFrom, from))
    {
        strength = RadioStrength(from, here);
    }
    for (int bar = 0; bar < 5; ++bar)
    {
        const float x = 236.0f + 26.0f * static_cast<float>(bar);
        const bool on = sending || static_cast<float>(bar) < strength * 5.0f;
        canvas.Fill(x, 118.0f - 18.0f * static_cast<float>(bar + 1), x + 18.0f, 118.0f, on ? face.lit : face.faint);
    }
    canvas.Fill(0.0f, static_cast<float>(high) - 100.0f, static_cast<float>(kScreenWide), static_cast<float>(high) - 97.0f, face.dim);
    // Who is on it, or that it waits
    const std::string text = sending ? "SENDING" : hearing ? NameOfPlayer(m_radioFrom) : "STANDBY";
    if (sending)
    {
        canvas.Fill(0.0f, static_cast<float>(high) - 97.0f, static_cast<float>(kScreenWide), static_cast<float>(high), face.ink);
    }
    const int scale = FitScale(canvas, text, 7, kScreenWide - 36);
    Middled(canvas, kScreenWide * 0.5f, high - 48 - (7 * scale) / 2, text, sending ? face.glass : hearing ? face.lit : face.dim, scale);
    canvas.Lines();
    out = std::move(canvas.image);
}

float PredationGame::SignalStrength(const glm::vec3& here, float yaw, float& seems) const
{
    // A transmitter still sending, heard out to a few hundred metres
    seems = 0.0f;
    const bool live = m_missionPlan.AtTransmitter() && !m_missionPlan.markers.empty() && m_mission.stage != MissionState::Stage::None &&
                      m_mission.stage != MissionState::Stage::Over;
    const bool sending = live && (m_mission.device & (MissionState::kSenderOff | MissionState::kPowerOff)) == 0u;
    const bool failing = live && !sending && m_missionPlan.kind == MissionPlan::Kind::Revive;
    if ((!sending && !failing) || !AtSite())
    {
        return 0.0f;
    }
    if (failing && std::fmod(m_lightClock, 4.8) > 1.4)
    {
        return 0.0f;
    }
    const glm::vec3 source = m_missionPlan.markers.front() + glm::vec3(0.0f, 0.5f, 0.0f);
    const glm::vec2 to{source.x - here.x, source.z - here.z};
    const float distance = glm::length(glm::vec3(source - here));
    float strength = std::clamp(1.0f - std::log(1.0f + distance) / std::log(1.0f + (failing ? 220.0f : 420.0f)), 0.0f, 1.0f) * (failing ? 0.6f : 1.0f);
    // Under different roofs, or a floor or two apart
    if (std::abs(source.y - here.y) > 3.0f)
    {
        strength *= 0.7f;
    }
    const float t = m_deviceClock;
    const float wander = (std::sin(t * 1.7f) + std::sin(t * 2.9f + 1.0f) + 0.6f * std::sin(t * 4.3f + 2.0f)) / 2.6f;
    const float spread = glm::radians(glm::mix(75.0f, 3.0f, strength * strength));
    seems = std::remainder(std::atan2(to.x, -to.y) - yaw + wander * spread, glm::two_pi<float>());
    return strength;
}

void PredationGame::DrawMotionScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const
{
    const Face& face = kRadarFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    const Fan fan(canvas);
    fan.Draw(canvas, face, {{8.0f / kMotionMetres, "8"}, {16.0f / kMotionMetres, "16"}, {1.0f, "25"}});
    // The pulse going out, a glow left behind it
    const float pulse = 1.0f - flash;
    for (int trail = 0; flash > 0.0f && trail < 7; ++trail)
    {
        const float share = pulse - static_cast<float>(trail) * 0.022f;
        if (share > 0.05f)
        {
            canvas.Ring(fan.apex, fan.reach * share, trail == 0 ? 3.5f : 5.0f, face.ink, trail == 0 ? 0.9f : 0.22f * (1.0f - static_cast<float>(trail) / 7.0f), -kFanHalf, kFanHalf);
        }
    }
    int seen = 0;
    float nearest = kMotionMetres;
    const auto blip = [&](const glm::vec3& at, float size)
    {
        const glm::vec2 to{at.x - here.x, at.z - here.z};
        const float distance = glm::length(to);
        const float bearing = std::remainder(std::atan2(to.x, -to.y) - yaw, glm::two_pi<float>());
        if (distance > kMotionMetres || distance < 0.5f || std::abs(bearing) > kFanHalf)
        {
            return;
        }
        // Lit as the pulse goes by it, then fading
        const float share = distance / kMotionMetres;
        const float since = pulse >= share ? pulse - share : 1.0f + pulse - share;
        Glow(canvas, fan.At(bearing, share), size, face.lit, std::clamp(1.0f - since * 0.8f, 0.25f, 1.0f));
        nearest = std::min(nearest, distance);
        ++seen;
    };
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && creature->Speed() > 0.4f)
        {
            blip(creature->Position(), 9.0f);
        }
    }
    if (m_giant != nullptr && !m_giant->Dead())
    {
        blip(m_giant->Position(), 17.0f);
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.alive && glm::length(glm::vec2(remote.velocity.x, remote.velocity.z)) > 0.6f)
        {
            blip(remote.position, 7.0f);
        }
    }
    if (seen > 0)
    {
        char number[16];
        std::snprintf(number, sizeof(number), "%d", static_cast<int>(std::lround(nearest)));
        const int from = kScreenWide / 2 - (canvas.TextWidth(number, 9) + 34) / 2;
        canvas.Text(from, 62, number, face.lit, 9);
        canvas.Text(from + canvas.TextWidth(number, 9) + 14, 97, "M", face.dim, 4);
    }
    else
    {
        Middled(canvas, kScreenWide * 0.5f, 78, "STILL", face.dim, 5);
    }
    Header(canvas, face, seen > 1 ? std::to_string(seen) + " MOVING" : std::string("MOTION"));
    canvas.Lines();
    out = std::move(canvas.image);
}

void PredationGame::DrawFinderScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const
{
    const Face& face = kFinderFace;
    ScreenCanvas canvas(kScreenWide, high);
    canvas.Clear(face.glass);
    const glm::vec2 hub{static_cast<float>(kScreenWide) * 0.5f, 216.0f};
    constexpr float kRadius = 148.0f;
    float seems = 0.0f;
    const float strength = SignalStrength(here, yaw, seems);
    // How far either way it could be
    if (strength > 0.0f)
    {
        const float spread = glm::radians(glm::mix(60.0f, 4.0f, strength * strength));
        for (int y = static_cast<int>(hub.y - kRadius); y <= static_cast<int>(hub.y + kRadius); ++y)
        {
            for (int x = static_cast<int>(hub.x - kRadius); x <= static_cast<int>(hub.x + kRadius); ++x)
            {
                const glm::vec2 off{static_cast<float>(x) + 0.5f - hub.x, static_cast<float>(y) + 0.5f - hub.y};
                const float away = glm::length(off);
                const float bearing = std::abs(std::remainder(std::atan2(off.x, -off.y) - seems, glm::two_pi<float>()));
                if (away < kRadius - 4.0f && bearing < spread)
                {
                    canvas.Mix(x, y, face.ink, 0.22f * (away / kRadius) * (1.0f - bearing / spread));
                }
            }
        }
    }
    canvas.Ring(hub, kRadius, 3.0f, face.ink);
    canvas.Ring(hub, kRadius * 0.5f, 1.2f, face.dim);
    for (int tick = 0; tick < 36; ++tick)
    {
        const bool large = tick % 9 == 0;
        const float angle = glm::radians(static_cast<float>(tick) * 10.0f);
        const glm::vec2 way{std::sin(angle), -std::cos(angle)};
        canvas.Stroke(hub + way * (kRadius - (large ? 20.0f : tick % 3 == 0 ? 13.0f : 7.0f)), hub + way * (kRadius - 3.0f), large ? 4.0f : 1.5f, large ? face.ink : face.dim);
    }
    if (strength > 0.0f)
    {
        const glm::vec2 way{std::sin(seems), -std::cos(seems)};
        const glm::vec2 over{-way.y, way.x};
        const glm::vec2 tip = hub + way * (kRadius - 24.0f);
        canvas.Stroke(hub - way * 34.0f, tip, 11.0f, face.ink, 0.18f + 0.22f * flash);
        canvas.FillQuad(tip, hub + over * 7.0f, hub - way * 34.0f, hub - over * 7.0f, flash > 0.4f ? face.lit : face.ink);
        canvas.Disc(hub, 11.0f, face.glass);
        canvas.Ring(hub, 11.0f, 3.0f, face.ink);
    }
    else
    {
        canvas.Fill(hub.x - 90.0f, hub.y - 20.0f, hub.x + 90.0f, hub.y + 20.0f, face.glass);
        Middled(canvas, hub.x, static_cast<int>(hub.y) - 10, "NO SIGNAL", face.dim, 3);
    }
    // Its strength, along the foot
    const float foot = static_cast<float>(high) - 22.0f;
    const float room = foot - (hub.y + kRadius) - 20.0f;
    constexpr int kBars = 14;
    const float each = (static_cast<float>(kScreenWide) - 48.0f) / static_cast<float>(kBars);
    for (int b = 0; b < kBars; ++b)
    {
        const float x = 24.0f + static_cast<float>(b) * each;
        const float tall = room * (0.25f + 0.75f * static_cast<float>(b + 1) / static_cast<float>(kBars));
        const bool on = static_cast<float>(b) + 0.5f < strength * static_cast<float>(kBars);
        canvas.Fill(x, foot - tall, x + each - 6.0f, foot, !on ? face.faint : b >= 10 ? face.lit : face.ink);
    }
    Header(canvas, face, "DIRECTION FINDER");
    canvas.Lines();
    out = std::move(canvas.image);
}

void PredationGame::UpdateDevices(float dt)
{
    m_deviceClock += dt;
    if (m_screen != Screen::Playing)
    {
        return;
    }
    // Everybody holding one
    struct Holder
    {
        uint8_t id;
        PlayerBody* body;
        glm::vec3 at;
        float yaw;
        const ItemDefinition* item;
        float lit; // its screen, coming on as it is taken out
    };
    const auto lit = [](float draw, float stow) { return glm::smoothstep(0.62f, 0.72f, draw) * glm::smoothstep(0.6f, 0.75f, stow); };
    std::vector<Holder> holders;
    if (const ItemDefinition* held = m_items.Get(m_heldItem); held != nullptr && !held->device.empty() && m_player.State().alive)
    {
        holders.push_back({LocalPlayerId(), &m_body, m_player.State().position, m_lookYaw, held, lit(m_itemDraw, m_itemStow)});
    }
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar == nullptr || !avatar->built)
        {
            continue;
        }
        const ItemDefinition* held = m_items.Get(static_cast<ItemId>(avatar->heldItem));
        if (held == nullptr || held->device.empty())
        {
            continue;
        }
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id == avatar->id && remote.alive)
            {
                holders.push_back({remote.id, &avatar->body, remote.position, remote.yaw, held, lit(avatar->itemDraw, avatar->itemStow)});
            }
        }
    }
    TextureLibrary& textures = m_app->GetTextures();
    for (const Holder& holder : holders)
    {
        DeviceScreen& screen = m_deviceScreens[holder.id];
        const int high = ScreenHigh(*holder.item);
        TextureHandle& glass = screen.textures[holder.item->device];
        if (!glass.IsValid() || glass.index == 0)
        {
            glass = textures.CreateDynamic(kScreenWide, high, "device_screen_" + holder.item->device + "_" + std::to_string(holder.id));
        }
        const bool wide = holder.item->device == "wide";
        const bool tracker = holder.item->device == "tracker" || wide;
        const bool finder = holder.item->device == "finder";
        const bool motion = holder.item->device == "motion";
        // The motion tracker's pulse, a little over once a second
        if (motion && !CinematicHoldsPlayers() && !m_cine.Active())
        {
            screen.beepIn -= dt;
            if (screen.beepIn <= 0.0f)
            {
                screen.beepIn = 1.2f;
                screen.beepAt = m_deviceClock;
                const bool mine = holder.id == LocalPlayerId();
                PlayNamed("Items/tracker_beep", holder.at, mine ? 0.35f : 0.22f, 0.55f, !mine);
                if (IsAuthority())
                {
                    MakeNoise(NoiseKind::Item, holder.at, 7.0f, holder.id);
                }
            }
        }
        // The finder's
        float seems = 0.0f;
        const float strength = finder ? SignalStrength(holder.at, holder.yaw, seems) : 0.0f;
        if (finder && strength > 0.0f && !CinematicHoldsPlayers() && !m_cine.Active())
        {
            screen.beepIn -= dt;
            if (screen.beepIn <= 0.0f)
            {
                screen.beepIn = glm::mix(1.6f, 0.12f, strength);
                screen.beepAt = m_deviceClock;
                const bool mine = holder.id == LocalPlayerId();
                PlayNamed("Items/tracker_beep", holder.at, mine ? 0.4f : 0.25f, 0.7f + 0.6f * strength, !mine);
            }
        }
        // The ore tracker's count, quicker the stronger it reads
        const bool ore = holder.item->device == "ore";
        if (ore && !CinematicHoldsPlayers() && !m_cine.Active())
        {
            float most = 0.0f;
            for (const OreMark& mark : OreMarks(holder.at, holder.yaw))
            {
                most = std::max(most, mark.strength);
            }
            screen.beepIn -= dt;
            if (most > 0.02f && screen.beepIn <= 0.0f)
            {
                screen.beepIn = glm::mix(1.5f, 0.09f, std::sqrt(most));
                screen.beepAt = m_deviceClock;
                const bool mine = holder.id == LocalPlayerId();
                PlayNamed("Items/tracker_beep", holder.at, mine ? 0.3f : 0.2f, 1.9f, !mine);
            }
        }
        glm::vec3 target;
        // Quiet while a cinematic has everybody
        if (tracker && !CinematicHoldsPlayers() && !m_cine.Active() && ObjectiveTargetFrom(holder.at, target))
        {
            const float distance = glm::length(glm::vec2(target.x - holder.at.x, target.z - holder.at.z));
            screen.beepIn -= dt;
            if (screen.beepIn <= 0.0f)
            {
                screen.beepIn = std::clamp(0.15f + distance / 55.0f, 0.15f, 2.0f);
                screen.beepAt = m_deviceClock;
                const bool mine = holder.id == LocalPlayerId();
                PlayNamed("Items/tracker_beep", holder.at, mine ? 0.45f : 0.3f, 1.0f + 0.4f * std::clamp(1.0f - distance / 40.0f, 0.0f, 1.0f), !mine);
            }
        }
        if (m_deviceClock - screen.drawnAt >= kScreenEvery || screen.device != holder.item->device)
        {
            screen.drawnAt = m_deviceClock;
            screen.device = holder.item->device;
            ImageData picture;
            if (wide)
            {
                DrawWideScreen(picture, high, holder.at, holder.yaw, std::clamp(1.0f - (m_deviceClock - screen.beepAt) / 0.4f, 0.0f, 1.0f));
            }
            else if (tracker)
            {
                DrawTrackerScreen(picture, high, holder.at, holder.yaw, std::clamp(1.0f - (m_deviceClock - screen.beepAt) / 0.25f, 0.0f, 1.0f));
            }
            else if (ore)
            {
                DrawOreScreen(picture, high, holder.at, holder.yaw, std::clamp(1.0f - (m_deviceClock - screen.beepAt) / 0.15f, 0.0f, 1.0f));
            }
            else if (holder.item->device == "radio")
            {
                DrawRadioScreen(picture, high, holder.at);
            }
            else if (finder)
            {
                DrawFinderScreen(picture, high, holder.at, holder.yaw, std::clamp(1.0f - (m_deviceClock - screen.beepAt) / 0.25f, 0.0f, 1.0f));
            }
            else if (motion)
            {
                DrawMotionScreen(picture, high, holder.at, holder.yaw, std::clamp(1.0f - (m_deviceClock - screen.beepAt) / 1.1f, 0.0f, 1.0f));
            }
            else
            {
                DrawMapScreen(picture, high, holder.at, holder.yaw);
            }
            textures.Update(glass, picture);
        }
        // On the device in the hand
        if (MeshRenderer* renderer = holder.body->HeldItemRenderer(m_scene))
        {
            renderer->material.baseColor = glm::vec3(glm::mix(0.03f, 1.0f, holder.lit));
            renderer->material.baseColorTexture = glass;
            renderer->material.emissive = glm::vec3(2.4f * holder.lit);
            renderer->material.emissiveTextured = true;
        }
    }
}

} // namespace pred
