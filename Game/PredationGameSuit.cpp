// The suit (Phase 9). How each player has theirs made up (SuitChoice), kept by them and told to everybody; what has been fitted to it
// at an outpost, shown on everybody's and worn by everybody; and the suit against the world (Suit): what each world throws at whoever is
// out on it, the suit's state for everybody, and the harm when something has beaten it -- given out by whoever decides what hurts, as
// burns are. What it tells its wearer is on the visor and in the ears: frost, breath on the glass, a leak's hiss, a Geiger counter.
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
// The top bit of a player's word (WorldEventKind::Suits): in work clothes, the suit not on.
constexpr uint64_t kWorkClothes = 1ull << 63;
} // namespace

// --- How everybody's is made up ------------------------------------------------------------------------------------------------------

SuitChoice PredationGame::MySuit() const
{
    // ("<campaign>=<bits>;...", the latest first: a new campaign starts in the suit as issued, whatever was worn in the last one.)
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
    // This campaign's first, and the last few others' kept after it.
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
    // What the crew has had fitted is on every suit; which kind of each part is each player's own.
    std::map<std::string, int> tiers;
    for (const char* upgrade : {"plating", "insulation", "seals"})
    {
        tiers[upgrade] = m_campaignOpen ? m_campaign.Upgrade(upgrade) : 0;
    }
    // (The lamp and the cell that feeds it: one refit, two places on the suit.)
    tiers["lamp_head"] = tiers["lamp_cell"] = m_campaignOpen ? m_campaign.Upgrade("lamp") : 0;
    SuitOf(player).AddTo(tiers);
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
    // (Rested: the ship's quarters.)
    fit[SuitFit::Stamina] *= ShipLevel("quarters") > 0 ? 1.25f : 1.0f;
    return fit;
}

void PredationGame::FitSuits()
{
    // Each player moves as their suit lets them: this one's, and on the host everybody's, the same there as on their own machine.
    m_player.SetFit(SuitFitOf(LocalPlayerId()));
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id != LocalPlayerId())
            {
                m_host.SetFitOf(remote.id, SuitFitOf(remote.id));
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
    // Mine told when it changes, or the game joined does: to the host, which tells everybody.
    const uint64_t mine = MySuit().Bits() | (m_workClothes ? kWorkClothes : 0ull);
    if (m_sessionMode != m_suitToldTo)
    {
        m_suitToldTo = m_sessionMode;
        m_suitTold = ~0ull;
        m_suitBits.fill(0);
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

// --- Against the world ---------------------------------------------------------------------------------------------------------------

SuitConditions PredationGame::SuitConditionsAt(const glm::vec3& at) const
{
    SuitConditions out;
    // Aboard the ship, at an outpost (air is kept over all of one), anywhere else but a site: under cover.
    if (!m_facility.Built() || !m_facility.Contains(at))
    {
        out.sheltered = true;
        return out;
    }
    const SiteMap::Look& look = m_facility.GetLook();
    const glm::vec3 chest = at + glm::vec3(0.0f, 1.1f, 0.0f);
    float surface = 0.0f;
    const bool underWater = m_facility.WaterAt(chest, surface) > 0.0f && chest.y < surface;
    const bool indoors = m_facility.Indoors(chest) || m_facility.Sealed(chest) || m_facility.Shuttle().Aboard(at);
    // (A half-fallen building has no air of its own; a flooded one is as cold as it is, but there is no breathing in it.)
    out.sheltered = indoors && !underWater && !m_facility.InRuin(at);
    out.breathable = look.air == "breathable" && !underWater;
    out.toxic = look.air == "toxic" && !underWater;
    // The cold: a frozen world's, harder the colder it is there and in a blizzard; the heat: a scorching world's, and beside lava,
    // whatever the world. (Under a roof, however broken, neither the wind nor the sun gets at anybody.)
    const Weather::Kind falling = Weather::KindOf(look.weather);
    const float storm = std::clamp(look.weatherAmount, 0.0f, 1.0f);
    if (!indoors)
    {
        out.cold = glm::smoothstep(-15.0f, -90.0f, look.temperature) * 0.75f;
        if (falling == Weather::Kind::Snow && look.temperature < 5.0f)
        {
            out.cold += glm::smoothstep(0.5f, 1.0f, storm) * 0.5f;
        }
        out.heat = glm::smoothstep(45.0f, 120.0f, look.temperature) * 0.75f;
    }
    if (look.liquid == SiteMap::Look::Liquid::Lava && m_facility.Terrain().HasWater())
    {
        // How near the nearest lava is, within a few metres every way.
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
        out.heat += 0.9f * (1.0f - glm::smoothstep(1.0f, 9.0f, nearest));
    }
    out.cold = std::clamp(out.cold, 0.0f, 1.0f);
    out.heat = std::clamp(out.heat, 0.0f, 1.0f);
    // Radiation: on worlds with no air to stop it and on storm-beaten ones, in spells that come and go over the hours -- the same for
    // everybody, by the campaign's clock. (Water stops it.)
    const float exposedTo = underWater ? 0.0f : look.airless ? 0.9f : look.biome == "stormworld" ? 0.6f : look.biome == "crystalline" ? 0.35f : 0.0f;
    if (exposedTo > 0.0f)
    {
        out.radiation = exposedTo * glm::smoothstep(0.35f, 0.85f, Weather::SpellAt(m_facility.Seed() ^ 0x5AD1A7u, m_campaign.clock));
    }
    return out;
}

void PredationGame::UpdateSuits(float dt)
{
    const bool deciding = IsAuthority();
    // Everybody alive, where they are -- or, on a client, only its own player (for what the visor shows; the host hurts).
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
    // A client tears its own when it is hurt (the host does so for everybody as it hurts them: ApplyPlayerDamage).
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
        const SuitConditions out = SuitConditionsAt(at);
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
        // Given out a few at a time, not a sliver every frame.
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
    // What the suit tells its wearer by ear: air going out through a tear, the counter ticking, and the alarm when one of them is near
    // beating it.
    if (!m_player.State().alive || m_screen != Screen::Playing || !SuitWorn(LocalPlayerId()))
    {
        return;
    }
    const SuitState& suit = m_suits[LocalPlayerId()];
    const bool leaking = suit.breach > 0.04f && !m_suitOutside.breathable && !m_suitOutside.sheltered;
    m_suitHissIn -= dt;
    if (leaking && m_suitHissIn <= 0.0f)
    {
        m_suitHissIn = 0.85f;
        PlayNamed("Player/suit_leak", m_player.State().position, 0.12f + 0.3f * suit.breach, 0.95f + 0.1f * Random01(), false);
    }
    // Ticks as they fall, not evenly: so many a second on average.
    const float ticks = m_suitOutside.radiation * (m_suitOutside.sheltered ? 0.15f : 1.0f) * 16.0f;
    if (ticks > 0.05f && Random01() < ticks * dt)
    {
        PlayNamed("Player/geiger", m_player.State().position, 0.16f, 0.94f + 0.12f * Random01(), false);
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
    // The helmet a little behind the head as it turns, and settling after it.
    const glm::vec2 look{m_lookYaw, m_lookPitch};
    const float dt = std::clamp(m_lastFrameSeconds, 0.001f, 0.1f);
    const glm::vec2 turned{std::remainder(look.x - m_visorLooked.x, 6.2831853f), look.y - m_visorLooked.y};
    m_visorLooked = look;
    const glm::vec2 wanted = glm::clamp(-turned / dt * glm::vec2(0.006f, 0.008f), glm::vec2(-0.022f), glm::vec2(0.022f));
    m_visorShift += (wanted - m_visorShift) * (1.0f - std::exp(-9.0f * dt));
    // Seen out of the helmet, alive (bare-headed in the work clothes: none): the visor's tint and its rim, and whatever is on the glass.
    post.visorRim = 0.0f;
    post.visorFrost = 0.0f;
    post.visorMist = 0.0f;
    if (!throughIt || m_workClothes || !cv_visor.Get() || !m_player.State().alive)
    {
        m_visorShift = glm::vec2(0.0f);
        return;
    }
    float amount = 0.0f;
    const glm::vec3 tint = SuitChoice::VisorTint(MySuit().visor, amount);
    post.visorTint = glm::vec4(tint, amount);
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
