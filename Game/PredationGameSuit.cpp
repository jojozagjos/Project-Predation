// The suit
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace pred
{
namespace
{
// The top bit of a player's word (WorldEventKind::Suits)
constexpr uint64_t kWorkClothes = 1ull << 63;
} // namespace

// How everybody's is made up

SuitChoice PredationGame::MySuit() const
{
    // "<campaign>=<bits>;...", the latest first
    const std::string& made = cv_suit.Get();
    const std::string mine = SuitCampaign() + "=";
    for (size_t at = 0; at < made.size();)
    {
        const size_t end = std::min(made.find(';', at), made.size());
        if (made.compare(at, mine.size(), mine) == 0)
        {
            const SuitChoice choice = SuitChoice::From(std::strtoull(made.c_str() + at + mine.size(), nullptr, 10));
            return m_campaignOpen ? choice.Allowed(m_campaign.suitParts) : choice;
        }
        at = end + 1;
    }
    return {};
}

std::string PredationGame::SuitCampaign() const
{
    return m_campaignOpen ? std::to_string(m_campaign.universeSeed) : std::string("0");
}

void PredationGame::SetMySuit(const SuitChoice& choice)
{
    // This campaign's first, and the last few others' kept after it
    constexpr int kKept = 12;
    const std::string mine = SuitCampaign() + "=";
    const std::string was = cv_suit.Get();
    std::string made = mine + std::to_string(choice.Bits());
    int kept = 1;
    for (size_t at = 0; at < was.size() && kept < kKept;)
    {
        const size_t end = std::min(was.find(';', at), was.size());
        const std::string entry = was.substr(at, end - at);
        if (entry.find('=') != std::string::npos && entry.compare(0, mine.size(), mine) != 0)
        {
            made += ";" + entry;
            ++kept;
        }
        at = end + 1;
    }
    cv_suit.Set(made);
}

void PredationGame::PutSuitOn(bool on)
{
    m_workClothes = !on;
    Suit::Reset(m_suits[LocalPlayerId()]);
    if (on && m_campaignOpen && IsAuthority() && !m_campaign.suited)
    {
        m_campaign.suited = true;
        CampaignChanged();
    }
}

bool PredationGame::SuitWorn(uint8_t player) const
{
    if (player == LocalPlayerId())
    {
        return !m_workClothes;
    }
    return player >= kMaxPlayers || (m_suitBits[player] & kWorkClothes) == 0;
}

std::map<std::string, int> PredationGame::SuitTiersOf(uint8_t player) const
{
    // What the crew has had fitted is on every suit
    std::map<std::string, int> tiers;
    for (const char* upgrade : {"plating", "insulation", "seals"})
    {
        tiers[upgrade] = m_campaignOpen ? m_campaign.Upgrade(upgrade) : 0;
    }
    // The lamp and the cell that feeds it
    tiers["lamp_head"] = tiers["lamp_cell"] = m_campaignOpen ? m_campaign.Upgrade("lamp") : 0;
    SuitChoice worn = SuitOf(player);
    if (m_suitTierPreview >= 0)
    {
        for (auto& [upgrade, tier] : tiers)
        {
            tier = m_suitTierPreview;
        }
        worn.parts.fill(static_cast<uint8_t>(std::min(m_suitTierPreview, SuitChoice::kKinds - 1)));
    }
    worn.AddTo(tiers);
    return tiers;
}

SuitChoice PredationGame::SuitOf(uint8_t player) const
{
    if (player == LocalPlayerId() || player >= kMaxPlayers)
    {
        return player == LocalPlayerId() ? MySuit() : SuitChoice{};
    }
    const SuitChoice choice = SuitChoice::From(m_suitBits[player]);
    return m_campaignOpen ? choice.Allowed(m_campaign.suitParts) : choice;
}

SuitRatings PredationGame::SuitRatingsOf(uint8_t player) const
{
    const auto tier = [&](const char* upgrade) { return m_campaignOpen ? m_campaign.Upgrade(upgrade) : 0; };
    return SuitRatings::For(tier("insulation"), tier("seals"), tier("plating"), SuitWorn(player), SuitFitOf(player));
}

SuitFit PredationGame::SuitFitOf(uint8_t player) const
{
    SuitFit fit = SuitWorn(player) ? SuitOf(player).Fit() : SuitFit{};
    // Rested: the ship's quarters
    fit[SuitFit::Stamina] *= ShipLevel("quarters") > 0 ? 1.25f : 1.0f;
    return fit;
}

void PredationGame::FitSuits()
{
    // Its jets, with air to spare for them
    const auto fitOf = [this](uint8_t id)
    {
        SuitFit fit = SuitFitOf(id);
        bool& spent = m_jetsSpent[id];
        const float air = SuitWorn(id) ? m_suits[id].air : 0.0f;
        spent = air < (spent ? 0.35f : 0.15f);
        fit[SuitFit::Jets] = spent ? 0.0f : 1.0f;
        return fit;
    };
    // Each player moves as their suit lets them
    m_player.SetFit(fitOf(LocalPlayerId()));
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id != LocalPlayerId())
            {
                m_host.SetFitOf(remote.id, fitOf(remote.id));
            }
        }
    }
}

void PredationGame::SenseSuit(SensedPlayer& sensed) const
{
    const SuitFit fit = SuitFitOf(static_cast<uint8_t>(sensed.id));
    const bool moving = glm::length(glm::vec2(sensed.velocity.x, sensed.velocity.z)) > 0.6f;
    sensed.seen = fit[moving ? SuitFit::SeenMoving : SuitFit::Seen];
}

void PredationGame::DressBody(PlayerBody& body, uint8_t player)
{
    body.SetSuitLook(m_scene, SuitOf(player).Look());
    body.SetSuitTiers(SuitTiersOf(player));
    body.SetSuited(SuitWorn(player));
}

void PredationGame::UpdateSuitChoices()
{
    const uint64_t mine = MySuit().Bits() | (m_workClothes ? kWorkClothes : 0ull);
    if (m_sessionMode != m_suitToldTo)
    {
        m_suitToldTo = m_sessionMode;
        m_suitTold = ~0ull;
        m_suitBits.fill(SuitChoice{}.Bits()); // As issued until they say
    }
    if (mine == m_suitTold || (m_sessionMode == SessionMode::Client && !m_client.Connected()))
    {
        return;
    }
    m_suitTold = mine;
    if (m_sessionMode == SessionMode::Client)
    {
        AskCampaign(CampaignAction::WearSuit, static_cast<int>(static_cast<uint32_t>(mine)), static_cast<int>(static_cast<uint32_t>(mine >> 32)));
        return;
    }
    m_suitBits[LocalPlayerId()] = mine;
    BroadcastSuits();
}

void PredationGame::WearSuit(uint8_t player, uint64_t bits)
{
    if (player >= kMaxPlayers || m_suitBits[player] == bits)
    {
        return;
    }
    m_suitBits[player] = SuitChoice::From(bits).Bits() | (bits & kWorkClothes);
    if (m_campaignOpen && !m_campaign.suited && (bits & kWorkClothes) == 0)
    {
        m_campaign.suited = true;
        CampaignChanged();
    }
    BroadcastSuits();
}

void PredationGame::BroadcastSuits(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::Suits;
    for (size_t wearer = 0; wearer < kMaxPlayers; ++wearer)
    {
        event.suits[wearer] = m_suitBits[wearer];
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

void PredationGame::ApplySuitsEvent(const WorldEventMessage& event)
{
    for (size_t wearer = 0; wearer < kMaxPlayers; ++wearer)
    {
        m_suitBits[wearer] = event.suits[wearer];
    }
}

// Against the world

SuitConditions PredationGame::SuitConditionsAt(const glm::vec3& at, bool carryingHot) const
{
    SuitConditions out;
    const auto weathered = [&](const SiteMap::Look& look)
    {
        const float storm = std::clamp(look.weatherAmount, 0.0f, 1.0f);
        out.cold = glm::smoothstep(-15.0f, -90.0f, look.temperature) * 0.75f;
        if (Weather::KindOf(look.weather) == Weather::Kind::Snow && look.temperature < 5.0f)
        {
            const float blown = glm::smoothstep(0.5f, 1.0f, storm) * 0.5f;
            out.storm = blown > out.cold * 0.5f;
            out.cold += blown;
        }
        out.heat = glm::smoothstep(45.0f, 120.0f, look.temperature) * 0.75f;
    };
    // Out in the open at an outpost: its weather, but always its air
    if (OutpostStanding() && m_outpostGround.Contains(at) && !(m_facility.Built() && m_facility.Contains(at)))
    {
        out.sheltered = UnderOutpostRoof(at + glm::vec3(0.0f, 1.1f, 0.0f), 0.0f);
        if (!out.sheltered)
        {
            weathered(m_outpostGround.GetLook());
            out.cold = std::clamp(out.cold, 0.0f, 1.0f);
            out.heat = std::clamp(out.heat, 0.0f, 1.0f);
        }
        return out;
    }
    // Aboard the ship, anywhere else but a site
    if (!m_facility.Built() || !m_facility.Contains(at))
    {
        out.sheltered = true;
        return out;
    }
    if (m_facility.Plan().InSpace())
    {
        // Air wherever it is running, but for the dock, open to nothing
        const bool in = m_facility.Indoors(at + glm::vec3(0.0f, 0.6f, 0.0f)) || m_facility.Shuttle().Aboard(at);
        out.sheltered = in && (m_facility.Shuttle().Aboard(at) ? m_shuttleDoors[1].air > 0.4f : HullNow().air) && OpenToOutside(at + glm::vec3(0.0f, 0.6f, 0.0f)) < 0.05f;
        out.breathable = false;
        out.cold = out.sheltered ? 0.0f : 0.35f;
        return out;
    }
    const SiteMap::Look& look = m_facility.GetLook();
    const glm::vec3 chest = at + glm::vec3(0.0f, 1.1f, 0.0f);
    float surface = 0.0f;
    const bool underWater = m_facility.WaterAt(chest, surface) > 0.0f && chest.y < surface;
    const bool indoors = m_facility.Indoors(chest) || m_facility.Sealed(chest) || m_facility.Shuttle().Aboard(at);
    // A half-fallen building has no air of its own
    // In the water under the ice, to the neck or not
    float level = 0.0f;
    const glm::vec3 shin = at + glm::vec3(0.0f, 0.15f, 0.0f);
    out.soaked = look.liquid == SiteMap::Look::Liquid::Ice && m_facility.WaterAt(shin, level) > 0.0f && shin.y < level;
    out.sheltered = indoors && !underWater && !out.soaked && !m_facility.InRuin(at) && !m_facility.InShed(chest) && OpenToOutside(chest) < 0.05f;
    out.breathable = look.air == "breathable" && !underWater;
    out.toxic = look.air == "toxic" && !underWater;
    if (!indoors)
    {
        weathered(look);
    }
    if (!indoors && !underWater)
    {
        out.cold *= 1.0f - VentWarmth(at);
    }
    if (out.soaked)
    {
        out.cold = 1.0f;
        out.heat = 0.0f;
    }
    if (look.liquid == SiteMap::Look::Liquid::Lava && m_facility.Terrain().HasWater())
    {
        // How near the nearest lava is, within a few metres every way
        float nearest = 9.0f;
        for (int k = 0; k < 8; ++k)
        {
            const float a = 0.785398f * static_cast<float>(k);
            for (const float far : {1.5f, 3.5f, 6.0f, 9.0f})
            {
                if (far < nearest && m_facility.Terrain().WaterDepth(at.x + std::cos(a) * far, at.z + std::sin(a) * far) > 0.02f)
                {
                    nearest = far;
                }
            }
        }
        const float near = 0.9f * (1.0f - glm::smoothstep(1.0f, 9.0f, nearest));
        out.lava = near > out.heat;
        out.heat += near;
    }
    out.cold = std::clamp(out.cold, 0.0f, 1.0f);
    out.heat = std::clamp(out.heat, 0.0f, 1.0f);
    out.radiation = m_facility.Shuttle().Aboard(at) ? 0.0f : RadiationAt(chest, carryingHot);
    return out;
}

float PredationGame::RadiationAt(const glm::vec3& chest, bool carrying) const
{
    constexpr float kCell = 0.9f;
    constexpr float kDrum = 0.55f;
    constexpr float kReach = 5.0f;
    float most = carrying ? kCell : 0.0f;
    const auto from = [&](const glm::vec3& place, float strength)
    {
        const glm::vec3 to = place - chest;
        const float away = glm::length(to);
        const float felt = strength * (1.0f - glm::smoothstep(1.0f, kReach, away));
        // Not through a wall
        if (felt > most && (away < 1.0f || !m_app->GetPhysics().RayCastStatic(chest, to / away, away - 0.6f)))
        {
            most = felt;
        }
    };
    for (const glm::vec3& drum : m_hotDrums)
    {
        from(drum, kDrum);
    }
    if (m_hotItem != kInvalidItem)
    {
        for (const WorldObjects::Pickup& pickup : m_world.Pickups())
        {
            const Transform* where = pickup.alive && pickup.item == m_hotItem ? m_scene.GetTransform(pickup.entity) : nullptr;
            if (where != nullptr && !m_facility.Shuttle().Aboard(where->position))
            {
                from(where->position + glm::vec3(0.0f, 0.3f, 0.0f), kCell);
            }
        }
    }
    return most;
}

void PredationGame::UpdateSuits(float dt)
{
    const bool deciding = IsAuthority();
    std::vector<std::pair<uint8_t, glm::vec3>> here;
    if (m_player.State().alive)
    {
        here.emplace_back(LocalPlayerId(), m_player.State().position);
    }
    else
    {
        Suit::Reset(m_suits[LocalPlayerId()]);
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id == LocalPlayerId())
            {
                continue;
            }
            if (remote.alive)
            {
                here.emplace_back(remote.id, remote.position);
            }
            else
            {
                Suit::Reset(m_suits[remote.id]);
            }
        }
    }
    // A client tears its own when it is hurt
    if (!deciding)
    {
        const float health = m_player.State().health;
        if (health < m_suitHealthSeen - 0.5f && m_suitOut.perSecond <= 0.0f)
        {
            Suit::Tear(m_suits[LocalPlayerId()], m_suitHealthSeen - health, SuitRatingsOf(LocalPlayerId()));
        }
        m_suitHealthSeen = health;
    }
    for (const auto& [id, at] : here)
    {
        SuitConditions out = SuitConditionsAt(at, Carries(id, m_hotItem));
        if (id == LocalPlayerId())
        {
            out.jets = m_player.State().jetting;
        }
        else if (m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : m_host.Remotes())
            {
                out.jets = out.jets || (remote.id == id && remote.jetting);
            }
        }
        const SuitHarm harm = Suit::Step(m_suits[id], out, dt, SuitRatingsOf(id));
        if (id == LocalPlayerId())
        {
            m_suitOutside = out;
            m_suitOut = harm;
        }
        if (!deciding)
        {
            continue;
        }
        // Given out a few at a time
        float& owed = m_suitHarm[id];
        owed += harm.perSecond * dt;
        if (owed >= 3.0f)
        {
            ApplyPlayerDamage(id, owed, kNoKiller, glm::vec3(0.0f, -1.0f, 0.0f), harm.cause);
            owed = 0.0f;
        }
        else if (harm.perSecond <= 0.0f)
        {
            owed = 0.0f;
        }
    }
    UpdateSuitSounds(dt);
}

void PredationGame::UpdateSuitSounds(float dt)
{
    // What the suit tells its wearer by ear
    if (!m_player.State().alive || m_screen != Screen::Playing || !SuitWorn(LocalPlayerId()))
    {
        return;
    }
    const SuitState& suit = m_suits[LocalPlayerId()];
    const bool leaking = suit.breach > 0.04f && !m_suitOutside.breathable && !m_suitOutside.sheltered;
    // The tear seen: its air blowing out of the side it is on, less as it closes
    m_suitTornSide = suit.breach > m_suitTorn + 0.02f && m_suitTorn < 0.04f ? (Random01() < 0.5f ? -1.0f : 1.0f) : m_suitTornSide;
    if (m_suitTorn > 0.04f && suit.breach <= 0.04f && !m_suitOutside.breathable && !m_suitOutside.sheltered)
    {
        m_suitSealedAt = m_time;
        PlayNamed("Player/suit_sealed", m_player.State().position, 0.3f, 1.0f, false);
    }
    m_suitTorn = suit.breach;
    m_suitVapourIn -= dt;
    if (leaking && m_suitVapourIn <= 0.0f)
    {
        m_suitVapourIn = 0.03f;
        const glm::vec3 ahead{std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)};
        const glm::vec3 right{std::cos(m_lookYaw), 0.0f, std::sin(m_lookYaw)};
        const glm::vec3 side = right * m_suitTornSide;
        const glm::vec3 at = m_player.State().position + glm::vec3(0.0f, m_renderEye.y - m_player.State().position.y - 0.42f, 0.0f) + side * 0.24f + ahead * 0.3f;
        ParticleLook vapour = Particles::SuitVapour();
        vapour.alpha *= glm::mix(0.35f, 1.0f, std::min(suit.breach * 2.0f, 1.0f));
        m_particles.Emit(at, glm::normalize(side + ahead * 0.55f + glm::vec3(0.0f, 0.35f, 0.0f)), 1, vapour);
    }
    m_suitHissIn -= dt;
    if (leaking && m_suitHissIn <= 0.0f)
    {
        m_suitHissIn = 0.85f;
        PlayNamed("Player/suit_leak", m_player.State().position, 0.08f + 0.34f * suit.breach, 1.15f - 0.25f * std::min(suit.breach * 2.0f, 1.0f), false);
    }
    // Its dose meter, one clean note at a time, sooner the harder it falls
    m_suitTickIn -= dt;
    if (m_suitOutside.radiation > 0.03f && m_suitTickIn <= 0.0f)
    {
        m_suitTickIn = glm::mix(5.0f, 1.6f, std::min(m_suitOutside.radiation / 0.9f, 1.0f));
        PlayNamed("Player/dose_note", m_player.State().position, 0.16f, 1.0f, false);
    }
    const float worst = std::max({leaking ? 0.5f + 0.5f * (1.0f - suit.air) : 0.0f, std::abs(suit.warmth) * 0.95f, suit.dose * 1.3f});
    m_suitAlarmIn -= dt;
    if (worst > 0.62f && m_suitAlarmIn <= 0.0f)
    {
        m_suitAlarmIn = m_suitOut.perSecond > 0.0f ? 1.6f : 4.5f;
        PlayNamed("Player/suit_alarm", m_player.State().position, 0.2f, 1.0f, false);
    }
}

void PredationGame::ShowVisor(PostProcess::Settings& post, bool throughIt)
{
    // The helmet a little behind the head as it turns, and settling after it
    const glm::vec2 look{m_lookYaw, m_lookPitch};
    const float dt = std::clamp(m_lastFrameSeconds, 0.001f, 0.1f);
    const glm::vec2 turned{std::remainder(look.x - m_visorLooked.x, 6.2831853f), look.y - m_visorLooked.y};
    m_visorLooked = look;
    const glm::vec2 wanted = glm::clamp(-turned / dt * glm::vec2(0.006f, 0.008f), glm::vec2(-0.022f), glm::vec2(0.022f));
    m_visorShift += (wanted - m_visorShift) * (1.0f - std::exp(-9.0f * dt));
    // Seen out of the helmet, alive
    post.visorRim = 0.0f;
    post.visorFrost = 0.0f;
    post.visorMist = 0.0f;
    if (!throughIt || m_workClothes || !cv_visor.Get() || !m_player.State().alive)
    {
        m_visorShift = glm::vec2(0.0f);
        return;
    }
    post.visorRim = 1.0f;
    post.visorShift = m_visorShift;
    post.visorWear = 1.0f;
    post.visorView = SuitFitOf(LocalPlayerId())[SuitFit::View];
    const auto found = m_suits.find(LocalPlayerId());
    if (found == m_suits.end())
    {
        return;
    }
    const SuitState& suit = found->second;
    post.visorFrost = glm::smoothstep(0.5f, 1.0f, -suit.warmth);
    post.visorMist = std::max({glm::smoothstep(0.4f, 0.95f, suit.warmth), 0.8f * (1.0f - glm::smoothstep(0.0f, 0.35f, suit.air)),
                               0.4f * (1.0f - glm::smoothstep(0.0f, 0.3f, m_player.State().stamina))});
}

} // namespace pred
