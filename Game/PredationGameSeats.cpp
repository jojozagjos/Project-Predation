// Sitting down

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
// The seats, by the shuttle's parts
constexpr const char* kSeatParts[4] = {"seat_left", "seat_right", "seat_rear_left", "seat_rear_right"};
// A seat's cushion is this high (its part's box)
constexpr float kCushion = 0.45f;
constexpr float kEyeOverSeat = 0.78f;
// The hips a little over its top, back from its middle
constexpr float kHipsOverSeat = 0.09f;
constexpr float kEyeForward = 0.16f;
constexpr float kHipsBack = 0.07f;
// How far round and up and down a seated head turns, from looking straight ahead
constexpr float kLookAround = glm::radians(95.0f);
constexpr float kLookDown = glm::radians(60.0f);
constexpr float kLookUp = glm::radians(55.0f);
// Everybody seated in the hangar
constexpr float kSeatedLaunchSeconds = 4.0f;
constexpr float kBayPumpSeconds = 5.5f;  // the bay's air pumped back into its tanks
constexpr float kBayAbortSeconds = 3.0f;
// How far through sitting down the seat is met
constexpr float kSatAt = 0.8f;

// The eyes on the way between standing and sitting, carried as the body is
glm::vec3 SitEye(float in, const glm::vec3& stood, const glm::vec3& sat, const glm::quat& turn)
{
    float across = 1.0f;
    float down = 1.0f;
    float lean = 0.0f;
    PlayerBody::SitPath(in, across, down, lean);
    glm::vec3 ahead = turn * glm::vec3(0.0f, 0.0f, -1.0f);
    ahead.y = 0.0f;
    const float reach = 0.6f;
    return glm::mix(stood, sat, glm::vec3(across, down, across)) + ahead * (reach * std::sin(lean) * 0.6f) -
           glm::vec3(0.0f, reach * (1.0f - std::cos(lean)), 0.0f);
}

} // namespace

VehicleProp& PredationGame::SeatShuttle()
{
    return m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle();
}

bool PredationGame::SeatPose(int seat, glm::vec3& eye, glm::quat& turn, glm::vec3& stand)
{
    if (seat >= kChairs)
    {
        const ShipMap::Chair* chair = ChairAt(seat);
        if (chair == nullptr)
        {
            return false;
        }
        const ShipMap::Chair& at = *chair;
        turn = at.at.rotation;
        eye = at.at.Apply({0.0f, kEyeOverSeat, -kEyeForward});
        stand = at.at.Apply({0.0f, 0.02f - at.high, -0.6f});
        const uint8_t sitter = SitterIn(seat);
        if (sitter < kMaxPlayers && glm::distance(m_standTo[sitter], at.at.position) < 2.5f)
        {
            stand = m_standTo[sitter];
        }
        return true;
    }
    if (seat < 0 || seat >= kSeats)
    {
        return false;
    }
    const Transform* at = m_scene.GetTransform(SeatShuttle().Part(kSeatParts[seat]));
    if (at == nullptr)
    {
        return false;
    }
    turn = at->rotation;
    eye = at->position + at->rotation * glm::vec3(0.0f, kCushion * 0.5f + kEyeOverSeat, -kEyeForward);
    stand = at->position + at->rotation * glm::vec3(0.0f, -kCushion * 0.5f + 0.02f, 0.0f);
    if (const Transform* middle = m_scene.GetTransform(SeatShuttle().Part("seat_riser")))
    {
        const glm::vec3 right = at->rotation * glm::vec3(1.0f, 0.0f, 0.0f);
        stand -= right * glm::dot(at->position - middle->position, right);
    }
    return true;
}

bool PredationGame::SeatHips(int seat, glm::vec3& hips, glm::quat& turn, float& high)
{
    if (seat >= kChairs)
    {
        const ShipMap::Chair* chair = ChairAt(seat);
        if (chair == nullptr)
        {
            return false;
        }
        const ShipMap::Chair& at = *chair;
        turn = at.at.rotation;
        hips = at.at.Apply({0.0f, kHipsOverSeat, kHipsBack});
        high = at.high + kHipsOverSeat;
        return true;
    }
    if (seat < 0 || seat >= kSeats)
    {
        return false;
    }
    const Transform* at = m_scene.GetTransform(SeatShuttle().Part(kSeatParts[seat]));
    if (at == nullptr)
    {
        return false;
    }
    turn = at->rotation;
    hips = at->position + at->rotation * glm::vec3(0.0f, kCushion * 0.5f + kHipsOverSeat, kHipsBack);
    high = kCushion + kHipsOverSeat;
    return true;
}

void PredationGame::RegisterSeats(int shuttle)
{
    // Each seat something to sit in, its payload which seat of which shuttle
    const VehicleProp& prop = shuttle == 0 ? m_ship.Shuttle() : m_facility.Shuttle();
    for (int seat = 0; seat < kSeats; ++seat)
    {
        Entity& registered = m_seatParts[static_cast<size_t>(shuttle)][static_cast<size_t>(seat)];
        if (registered.IsValid())
        {
            m_interactions.Unregister(registered);
        }
        registered = prop.Part(kSeatParts[seat]);
        if (!registered.IsValid())
        {
            continue;
        }
        Interactable interactable;
        interactable.entity = registered;
        interactable.kind = InteractionKind::Seat;
        interactable.payload = shuttle * kSeats + seat;
        interactable.verb = "Sit";
        interactable.name = "";
        interactable.focusOffset = {0.0f, kCushion * 0.5f, 0.0f};
        interactable.range = 2.0f;
        m_interactions.Register(interactable);
    }
}

void PredationGame::RegisterChairs()
{
    // The ship's, or a site's, again whenever they are made again
    m_chairsOf = m_map;
    m_chairs.clear();
    if (m_map == MapChoice::Ship)
    {
        m_chairsMade = m_ship.ChairsMade();
        m_chairs = m_ship.Chairs();
        for (const FacilityMap::Blueprint::Seat& seat : m_outpostInteriors.Seats())
        {
            m_chairs.push_back({{seat.at, seat.turn}, seat.high, true});
        }
        m_outpostSeats = m_outpostInteriors.Seats().size();
    }
    else if (m_map == MapChoice::Facility)
    {
        m_chairsMade = m_facility.SeatsMade();
        for (const FacilityMap::Blueprint::Seat& seat : m_facility.Seats())
        {
            m_chairs.push_back({{seat.at, seat.turn}, seat.high, true});
        }
    }
    for (const Entity part : m_chairParts)
    {
        m_interactions.Unregister(part);
        m_scene.Destroy(part);
    }
    m_chairParts.clear();
    for (size_t chair = 0; chair < m_chairs.size(); ++chair)
    {
        const Entity part = m_scene.Create("chair_" + std::to_string(chair));
        if (Transform* at = m_scene.GetTransform(part))
        {
            at->position = m_chairs[chair].at.position;
            at->rotation = m_chairs[chair].at.rotation;
        }
        Interactable interactable;
        interactable.entity = part;
        interactable.kind = InteractionKind::Seat;
        interactable.payload = kChairs + static_cast<int>(chair);
        interactable.verb = "Sit";
        interactable.focusOffset = {0.0f, 0.1f, 0.0f};
        interactable.range = m_map == MapChoice::Ship ? 1.8f : 1.6f;
        m_interactions.Register(interactable);
        m_chairParts.push_back(part);
    }
}

uint8_t PredationGame::SitterIn(int seat) const
{
    for (uint8_t player = 0; player < kMaxPlayers; ++player)
    {
        if (SeatOf(player) == seat)
        {
            return player;
        }
    }
    return kMaxPlayers;
}

const ShipMap::Chair* PredationGame::ChairAt(int seat) const
{
    const int chair = seat - kChairs;
    return chair >= 0 && chair < static_cast<int>(m_chairs.size()) && m_chairsOf == m_map ? &m_chairs[static_cast<size_t>(chair)] : nullptr;
}

glm::vec3 PredationGame::BesideChair(const ShipMap::Chair& chair, const glm::vec3& from) const
{
    const PhysicsWorld& physics = m_app->GetPhysics();
    const glm::vec3 seat = chair.at.position;
    const float floor = seat.y - chair.high;
    const glm::vec3 front = chair.at.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 right = chair.at.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
    glm::vec3 towards = from - seat;
    towards.y = 0.0f;
    towards = glm::length(towards) > 0.05f ? glm::normalize(towards) : front;
    const auto clear = [&](const glm::vec3& spot)
    {
        // The way to it over the seat, and room to stand there
        const glm::vec3 over = seat + glm::vec3(0.0f, 0.62f, 0.0f);
        const glm::vec3 way = glm::vec3(spot.x, over.y, spot.z) - over;
        if (physics.RayCastStatic(over, glm::normalize(way), glm::length(way) + 0.2f))
        {
            return false;
        }
        for (const float high : {0.4f, 1.0f, 1.6f})
        {
            for (int k = 0; k < 8; ++k)
            {
                const float a = glm::two_pi<float>() * static_cast<float>(k) / 8.0f;
                if (physics.RayCastStatic(spot + glm::vec3(0.0f, high, 0.0f), {std::cos(a), 0.0f, std::sin(a)}, 0.31f))
                {
                    return false;
                }
            }
        }
        const RayHit ground = physics.RayCastStatic(spot + glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 1.4f);
        return ground && std::abs(ground.position.y - floor) < 0.2f;
    };
    for (const float off : {0.6f, 0.78f, 0.95f})
    {
        for (const glm::vec3& way : {towards, right, -right, front, glm::normalize(front + right), glm::normalize(front - right), -front})
        {
            const glm::vec3 spot = glm::vec3(seat.x, floor + 0.02f, seat.z) + way * off;
            if (clear(spot))
            {
                return spot;
            }
        }
    }
    return from;
}

bool PredationGame::PerformSeatInteraction(int payload, uint8_t player)
{
    if (!IsAuthority())
    {
        return false;
    }
    const int seat = payload >= kChairs ? payload : payload % kSeats;
    if (seat < 0 || (seat >= kChairs && (ChairAt(seat) == nullptr || !ChairAt(seat)->here)))
    {
        return false;
    }
    // Getting up from one's own seat
    if (SeatOf(player) == seat)
    {
        if (seat < kChairs && m_cine.Active())
        {
            return false;
        }
        SeatPlayer(player, -1);
        return true;
    }
    if (SitterIn(seat) != kMaxPlayers || (seat < kChairs && !SuitWorn(player)))
    {
        return false; // Somebody else's
    }
    SeatPlayer(player, seat);
    return true;
}

void PredationGame::SeatPlayer(uint8_t player, int seat)
{
    if (player >= kMaxPlayers)
    {
        return;
    }
    std::array<uint16_t, kMaxPlayers> seats = m_seats;
    seats[player] = seat >= 0 ? static_cast<uint16_t>(seat) : kNoSeat;
    ApplySeats(seats);
    BroadcastSeats();
    PRED_LOG_INFO(Gameplay, "Player {} {}", player, seat >= 0 ? "sat down in seat " + std::to_string(seat) : std::string("stood up"));
}

void PredationGame::SeatAboard(uint8_t aboard)
{
    // The host, as the shuttle goes
    std::array<uint16_t, kMaxPlayers> seats = m_seats;
    for (uint8_t player = 0; player < kMaxPlayers; ++player)
    {
        // Anybody sitting in it who is not aboard, left behind as it goes
        const bool going = ((aboard >> player) & 1u) != 0u;
        if (!going && Seated(player))
        {
            seats[player] = kNoSeat;
        }
        for (uint16_t seat = 0; seat < kSeats && going && !Seated(player); ++seat)
        {
            if (std::find(seats.begin(), seats.end(), seat) == seats.end())
            {
                seats[player] = seat;
                break;
            }
        }
    }
    if (seats != m_seats)
    {
        ApplySeats(seats);
        BroadcastSeats();
    }
}

void PredationGame::FreeSeatOf(uint8_t player)
{
    if (SeatOf(player) >= 0)
    {
        std::array<uint16_t, kMaxPlayers> seats = m_seats;
        seats[player] = kNoSeat;
        ApplySeats(seats);
        BroadcastSeats();
    }
}

void PredationGame::BroadcastSeats(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    // Two to a number
    WorldEventMessage event;
    event.kind = WorldEventKind::Seats;
    for (uint8_t sitter = 0; sitter < kMaxPlayers; ++sitter)
    {
        event.packed[sitter / 2] |= static_cast<uint32_t>(m_seats[sitter]) << (sitter % 2 * 16);
    }
    event.quiet = player >= 0;
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::ApplySeatsEvent(const WorldEventMessage& event)
{
    std::array<uint16_t, kMaxPlayers> seats{};
    for (uint8_t player = 0; player < kMaxPlayers; ++player)
    {
        seats[player] = static_cast<uint16_t>((event.packed[player / 2] >> (player % 2 * 16)) & 0xFFFFu);
    }
    ApplySeats(seats);
}

void PredationGame::ApplySeats(const std::array<uint16_t, kMaxPlayers>& seats)
{
    glm::vec3 eye{0.0f};
    glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 stand{0.0f};
    // Where this player gets up to, while the seat is still theirs
    const bool up = m_mySeat >= 0 && SeatPose(m_mySeat, eye, turn, stand);
    for (uint8_t player = 0; player < kMaxPlayers; ++player)
    {
        if (const ShipMap::Chair* chair = seats[player] != m_seats[player] && seats[player] != kNoSeat ? ChairAt(seats[player]) : nullptr)
        {
            m_standTo[player] = BesideChair(*chair, player == LocalPlayerId() ? m_player.State().position : PlayerPosition(player));
        }
    }
    m_seats = seats;
    const int seat = SeatOf(LocalPlayerId());
    if (seat == m_mySeat)
    {
        return;
    }
    const glm::vec3 upTo = stand;
    const glm::quat upFrom = turn;
    if (seat >= 0 && SeatPose(seat, eye, turn, stand))
    {
        // Sitting down
        if (m_mySeat < 0)
        {
            m_sitFrom = m_player.View().eyePosition;
            m_sitFromTurn = glm::normalize(glm::quat_cast(glm::mat3(glm::inverse(m_player.View().ViewMatrix()))));
            m_sitBlend = 0.0f;
        }
        m_seatLookYaw = 0.0f;
        m_seatLookPitch = glm::radians(-6.0f);
        m_player.Attach(stand, m_lookYaw);
        // What was in the hands put away to sit
        m_inventory.SelectSlot(Inventory::kNoSlot);
    }
    else if (m_mySeat >= 0)
    {
        if (up)
        {
            const glm::vec3 ahead = (m_standBlend >= 1.0f ? m_standFromTurn : upFrom) * glm::vec3(0.0f, 0.0f, -1.0f);
            m_lookYaw = std::atan2(ahead.x, -ahead.z);
            m_lookPitch = std::asin(std::clamp(ahead.y, -0.9f, 0.9f));
            m_player.Detach(upTo);
            m_standBlend = 0.0f;
        }
        else
        {
            m_player.Detach(m_player.State().position);
        }
        m_body.SetVisible(m_scene, !m_cineHidBodies);
    }
    m_mySeat = seat;
}

void PredationGame::UpdateSeats(float dt)
{
    const int made = m_map == MapChoice::Ship ? m_ship.ChairsMade() : m_map == MapChoice::Facility ? m_facility.SeatsMade() : 0;
    if (m_chairsOf != m_map || m_chairsMade != made)
    {
        // Nobody stays in one that is gone
        for (uint8_t player = 0; player < kMaxPlayers && IsAuthority(); ++player)
        {
            if (SeatOf(player) >= kChairs)
            {
                FreeSeatOf(player);
            }
        }
        RegisterChairs();
        m_chairsMade = made;
    }
    // More of them as an outpost's buildings are made: whoever is sitting stays sitting
    else if (m_map == MapChoice::Ship && m_outpostSeats != m_outpostInteriors.Seats().size())
    {
        RegisterChairs();
    }
    for (uint8_t player = 0; player < kMaxPlayers && IsAuthority(); ++player)
    {
        if (SeatOf(player) >= kChairs && (ChairAt(SeatOf(player)) == nullptr || !ChairAt(SeatOf(player))->here))
        {
            FreeSeatOf(player);
        }
    }
    // Seats offered while free
    for (size_t chair = 0; chair < m_chairParts.size(); ++chair)
    {
        if (Interactable* interactable = m_interactions.Find(m_chairParts[chair]))
        {
            interactable->enabled = m_mySeat < 0 && m_chairs[chair].here && SitterIn(kChairs + static_cast<int>(chair)) == kMaxPlayers;
        }
    }
    for (size_t shuttle = 0; shuttle < 2; ++shuttle)
    {
        for (size_t seat = 0; seat < kSeats; ++seat)
        {
            if (Interactable* interactable = m_interactions.Find(m_seatParts[shuttle][seat]))
            {
                const bool free = SitterIn(static_cast<int>(seat)) == kMaxPlayers;
                interactable->enabled = free && m_mySeat < 0;
                // Nobody goes down to a site in work clothes
                interactable->verb = SuitWorn(LocalPlayerId()) ? "Sit" : "Suit needed";
            }
        }
    }
    // Sitting: held in the seat as the shuttle moves, the body sitting in it
    const auto sit = [this](PlayerBody& body, int seat, bool show)
    {
        glm::vec3 hips;
        glm::quat turn;
        float high = 0.0f;
        if (seat >= 0 && SeatHips(seat, hips, turn, high))
        {
            body.SetSeat(true, hips, turn, high);
            body.SetVisible(m_scene, show);
        }
        else
        {
            body.SetSeat(false, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.0f);
        }
    };
    if (m_mySeat >= 0)
    {
        glm::vec3 eye;
        glm::quat turn;
        glm::vec3 stand;
        if (SeatPose(m_mySeat, eye, turn, stand))
        {
            m_player.Attach(stand, m_lookYaw);
        }
        const bool down = m_sitBlend >= kSatAt;
        m_sitBlend = std::min(m_sitBlend + dt / PlayerBody::kSitSeconds, 1.0f);
        if (!down && m_sitBlend >= kSatAt)
        {
            PlayNamed("Player/land", stand, 0.22f, 0.65f);
        }
    }
    else
    {
        m_standBlend = std::min(m_standBlend + dt / PlayerBody::kSitSeconds, 1.0f);
        if (!m_player.State().alive)
        {
            m_mySeat = -1;
        }
    }
    sit(m_body, m_mySeat, true);
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (RemoteAvatar* avatar = AvatarFor(remote.id))
        {
            sit(avatar->body, SeatOf(remote.id), true);
        }
        // The host's copy of them held in their seat as the shuttle goes
        if (m_sessionMode != SessionMode::Host || remote.id >= kMaxPlayers)
        {
            continue;
        }
        glm::vec3 eye;
        glm::quat turn;
        glm::vec3 stand;
        if (SeatPose(SeatOf(remote.id), eye, turn, stand))
        {
            m_host.PinPlayer(remote.id, true, stand, 0.0f);
            m_seatPinned[remote.id] = true;
            m_seatPinnedAt[remote.id] = stand;
        }
        else if (m_seatPinned[remote.id])
        {
            m_seatPinned[remote.id] = false;
            m_host.PinPlayer(remote.id, false, m_seatPinnedAt[remote.id] + glm::vec3(0.0f, 0.05f, 0.0f), 0.0f);
        }
    }

    UpdateBayLaunch(dt);
    if (!IsAuthority())
    {
        return;
    }
    // Nobody keeps a seat they cannot be in
    if (!m_player.State().alive)
    {
        FreeSeatOf(LocalPlayerId());
    }
    for (uint8_t player = 0; player < kMaxPlayers; ++player)
    {
        if (player != LocalPlayerId() &&
            std::none_of(RemotePlayers().begin(), RemotePlayers().end(), [player](const RemotePlayerView& r) { return r.id == player && r.alive; }))
        {
            FreeSeatOf(player);
        }
    }
    if (m_launchAsked && (!ShuttleShut(0) || !m_shipReady || m_cine.Active()))
    {
        m_launchAsked = false;
        SendShipState();
    }
    const bool ready = ReadyToLaunch();
    if (!ready)
    {
        m_seatLaunchIn = -1.0f;
        return;
    }
    if (m_seatLaunchIn < 0.0f)
    {
        m_seatLaunchIn = kSeatedLaunchSeconds;
        ShareSound("World/terminal_beep", m_ship.Shuttle().Home().position + glm::vec3(0.0f, 1.5f, 0.0f), 0.6f);
        PRED_LOG_INFO(Gameplay, "Everybody is seated: the shuttle sets out in {:.0f} s", kSeatedLaunchSeconds);
    }
    m_seatLaunchIn = std::max(m_seatLaunchIn - dt, 0.0f);
    // Not before the bay is empty
    if (m_seatLaunchIn <= 0.0f && m_ship.BayPressure() <= 0.0f)
    {
        m_seatLaunchIn = -1.0f;
        LaunchFromShip(LocalPlayerId());
    }
}

bool PredationGame::PressShipLaunch(uint8_t player)
{
    const Transform* console = m_scene.GetTransform(m_ship.Shuttle().Part("console"));
    const glm::vec3 at = console != nullptr ? console->position : m_ship.Shuttle().Home().position;
    if (!m_launchAsked && (!m_shipReady || !ShuttleShut(0) || m_cine.Active()))
    {
        // Nowhere to go, or the ramp down
        ShareSound("World/terminal_dead", at, 0.5f);
        return false;
    }
    m_launchAsked = !m_launchAsked;
    ShareSound("World/terminal_beep", at, 0.6f);
    PRED_LOG_INFO(Gameplay, "Player {} {} the launch from the ship", player, m_launchAsked ? "started" : "held");
    SendShipState();
    return true;
}

bool PredationGame::ReadyToLaunch() const
{
    int everybody = m_player.State().alive ? 1 : 0;
    int seated = m_player.State().alive && Seated(LocalPlayerId()) ? 1 : 0;
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        everybody += remote.alive ? 1 : 0;
        seated += remote.alive && Seated(remote.id) ? 1 : 0;
    }
    return m_map == MapChoice::Ship && m_shipReady && !m_cine.Active() && everybody > 0 && seated == everybody && m_launchAsked && ShuttleShut(0) &&
           Travel::SecondsToOver(m_campaign) <= 0.0f;
}

void PredationGame::UpdateBayLaunch(float dt)
{
    // The launch has begun
    if (m_cine.Active())
    {
        m_bayLaunching = false;
        return;
    }
    const glm::vec3 bay = m_ship.Shuttle().Home().position + glm::vec3(0.0f, 2.5f, 0.0f);
    if (!ReadyToLaunch())
    {
        // Somebody up before it was empty
        if (m_bayLaunching)
        {
            m_bayLaunching = false;
            m_ship.PumpBay(false, kBayAbortSeconds);
            PlayNamed("World/airlock_cycle", bay, 0.8f, 1.1f);
        }
        return;
    }
    if (!m_bayLaunching)
    {
        // Everybody seated
        m_bayLaunching = true;
        m_bayHissIn = 0.0f;
        m_ship.SealBay();
        PlayNamed("World/door", ShipMap::ToWorld({0.0f, 1.2f, 3.4f}), 1.0f, 0.8f);
        PRED_LOG_INFO(Gameplay, "Everybody is seated: the bay is sealed, to be pumped down");
        return;
    }
    // Both shut: the pumps start, and are heard until it is empty
    if (m_ship.BayDoorsShut() && m_ship.BayPressure() > 0.0f && !m_ship.BayPumping())
    {
        m_ship.PumpBay(true, kBayPumpSeconds);
    }
    if (m_ship.BayPumping())
    {
        m_bayHissIn -= dt;
        if (m_bayHissIn <= 0.0f)
        {
            m_bayHissIn = 2.3f;
            PlayNamed("World/airlock_cycle", bay, 0.9f, 0.9f);
        }
    }
}

void PredationGame::SeatLook(const glm::vec2& delta, float sensitivity, float vertical)
{
    // Round from the seat, as a head turns
    m_seatLookYaw = std::clamp(m_seatLookYaw - delta.x * sensitivity, -kLookAround, kLookAround);
    m_seatLookPitch = std::clamp(m_seatLookPitch + vertical, -kLookDown, kLookUp);
}

bool PredationGame::SeatedCamera(glm::mat4& view, glm::vec3& eye)
{
    glm::vec3 seatEye;
    glm::quat turn;
    glm::vec3 stand;
    const glm::mat4 own = glm::inverse(view);
    // One of the ship's, in a filmed cinematic
    if (m_mySeat >= kChairs && CinematicFilmed())
    {
        return false;
    }
    if (m_mySeat < 0 || m_cameraMode != CameraMode::FirstPerson || !SeatPose(m_mySeat, seatEye, turn, stand))
    {
        // Just got up
        if (m_standBlend < 1.0f && m_cameraMode == CameraMode::FirstPerson)
        {
            // Up with the body, forward out of the seat and then up
            const float free = glm::smoothstep(0.75f, 1.0f, m_standBlend);
            const float down = std::max(m_lookPitch, glm::mix(-0.75f, -glm::half_pi<float>(), free));
            const glm::quat to = glm::normalize(glm::angleAxis(-m_lookYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(down, glm::vec3(1.0f, 0.0f, 0.0f)));
            glm::vec3 at = SitEye(1.0f - m_standBlend, glm::vec3(own[3]), m_standFrom, m_standFromTurn);
            // Kept out ahead of its own chest, wherever the body has got to
            {
                const PlayerBody::Config& tuning = m_body.Tuning();
                const glm::vec3 facing{std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)};
                const float looking = glm::smoothstep(0.0f, 1.0f, std::clamp(-down / glm::half_pi<float>(), 0.0f, 1.0f));
                const glm::vec3 head = m_body.GetPose().GlobalPosition(m_body.Rig().head) + glm::vec3(0.0f, tuning.eyeAboveHead, 0.0f) +
                                       facing * (tuning.eyeForwardOfHead + (tuning.eyeForwardLookingDown + 0.05f) * looking);
                at = glm::mix(at, head, glm::smoothstep(0.0f, 0.2f, m_standBlend) * (1.0f - glm::smoothstep(0.8f, 1.0f, m_standBlend)));
            }
            view = glm::inverse(glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(glm::slerp(m_standFromTurn, to, glm::smoothstep(0.0f, 0.8f, m_standBlend))));
            eye = at;
        }
        return false;
    }
    // The seat's frame turned by the head
    const glm::quat look = turn * glm::angleAxis(m_seatLookYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(m_seatLookPitch, glm::vec3(1.0f, 0.0f, 0.0f));
    const float ease = glm::smoothstep(0.0f, 0.85f, m_sitBlend);
    glm::vec3 at = SitEye(m_sitBlend, m_sitFrom, seatEye, turn);
    const glm::quat facing = ease < 1.0f ? glm::slerp(m_sitFromTurn, look, ease) : look;
    // Shaken with the shuttle, while a cinematic carries it
    if (m_cine.Active())
    {
        const CinematicSampler sampler = m_cine.Sampler();
        const float shake = sampler.Shake(m_cine.Time());
        if (shake > 0.0f)
        {
            at += look * (Shaking(m_cine.Time(), sampler.ShakeSpeed(m_cine.Time())) * shake * 0.03f);
        }
    }
    // Buffeted going through cloud
    if (m_map == MapChoice::Facility && m_facility.Built())
    {
        const Environment& sky = m_scene.GetEnvironment();
        const float high = at.y - m_facility.Plan().origin.y;
        const float inCloud = sky.deckCover * glm::smoothstep(sky.deckBase - 80.0f, sky.deckBase + 120.0f, high) *
                              (1.0f - glm::smoothstep(sky.deckTop - 120.0f, sky.deckTop + 80.0f, high));
        if (inCloud > 0.01f)
        {
            const float t = static_cast<float>(m_time);
            const float rough = inCloud * glm::mix(0.6f, 1.4f, sky.cloudDark);
            at += facing * glm::vec3(0.018f * std::sin(t * 17.0f) + 0.012f * std::sin(t * 29.0f + 1.7f),
                                     0.026f * std::sin(t * 11.0f + 0.4f) + 0.014f * std::sin(t * 23.0f), 0.0f) * rough;
        }
    }
    view = glm::inverse(glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(facing));
    eye = at;
    // Kept, for getting up from here
    m_standFrom = at;
    m_standFromTurn = facing;
    return true;
}

void PredationGame::GatherShuttleLights(std::vector<PunctualLight>& lights, float dt)
{
    if (m_cameraLight > 0.0f)
    {
        PunctualLight lamp;
        lamp.position = m_camera.position;
        lamp.color = glm::vec3(1.0f, 0.97f, 0.92f);
        lamp.intensity = m_cameraLight;
        lamp.range = 16.0f;
        lamp.innerAngle = 180.0f;
        lamp.outerAngle = 180.0f;
        lamp.sourceRadius = 0.3f;
        lamp.bounce = 0.3f;
        lights.push_back(lamp);
    }
    RampLights(lights);
    // The site shuttle's landing lights
    if (m_plasmaHeat > 0.01f)
    {
        const float t = m_plasmaClock;
        PunctualLight glow;
        glow.position = m_plasmaGlowAt;
        glow.color = glm::vec3(1.0f, 0.5f, 0.24f);
        glow.intensity = 2.6f * m_plasmaHeat * (0.75f + 0.25f * std::sin(t * 31.0f) * std::sin(t * 13.7f + 0.8f));
        glow.range = 16.0f;
        glow.innerAngle = 180.0f;
        glow.outerAngle = 180.0f;
        glow.sourceRadius = 0.8f;
        glow.bounce = 0.2f;
        lights.push_back(glow);
    }
    VehicleProp& shuttle = m_facility.Shuttle();
    // In the far shadow map only near the ground
    if (m_map == MapChoice::Facility && shuttle.Built())
    {
        shuttle.SetFarShadow(m_scene, shuttle.Shown().position.y - m_facility.Plan().origin.y < 150.0f);
    }
    float wanted = 0.0f;
    if (m_map == MapChoice::Facility && shuttle.Built() && !shuttle.Hidden() && m_cine.Active())
    {
        const float high = shuttle.Shown().position.y - m_facility.Plan().origin.y;
        wanted = 1.0f - glm::smoothstep(500.0f, 700.0f, high);
    }
    // Coming up to full over a second, and going out over two
    m_landingLights = wanted > m_landingLights ? std::min(m_landingLights + dt, wanted) : std::max(m_landingLights - dt * 0.5f, wanted);
    if (m_landingLights <= 0.001f || !shuttle.Built())
    {
        return;
    }
    const CinePose& pose = shuttle.Shown();
    for (const float side : {-1.0f, 1.0f})
    {
        PunctualLight beam;
        beam.position = pose.position + pose.rotation * glm::vec3(0.95f * side, 0.55f, -4.3f);
        beam.direction = glm::normalize(pose.rotation * glm::vec3(0.06f * side, -0.5f, -1.0f));
        beam.color = glm::vec3(1.0f, 0.97f, 0.9f);
        beam.intensity = 900.0f * m_landingLights;
        beam.range = 140.0f;
        beam.innerAngle = 9.0f;
        beam.outerAngle = 24.0f;
        beam.sourceRadius = 0.3f;
        beam.bounce = 0.0f;
        lights.push_back(beam);
    }
}

} // namespace pred
