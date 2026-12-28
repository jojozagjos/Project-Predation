#include "Game/World/Weather.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pred
{
namespace
{
// The box the weather fills round the eye
constexpr glm::vec3 kBigBox{34.0f, 16.0f, 34.0f};
constexpr float kBigAbove = 11.0f;

// How each kind falls and looks
struct KindLook
{
    int pieces;
    int far;    // of them, in a wider box round it
    int low;    // of them, along the ground
    int wisps;
    float fallFrom, fallTo;
    float sizeFrom, sizeTo;
    float alpha;
    float blow;
    float gale; // metres a second the weather itself brings
    float swirl;
    bool streak;
    float streakTime;
    float glow;
    glm::vec3 color;
    float air;
    float reach; // of the box
};
constexpr float kFarBox = 2.3f;

const KindLook& LookOf(Weather::Kind kind)
{
    static const KindLook kSnow{8200, 3000, 500, 26, 0.8f, 1.7f, 0.012f, 0.03f, 1.0f, 1.0f, 4.5f, 0.3f, false, 0.0f, 0.0f, {0.92f, 0.94f, 0.97f}, 0.06f, 0.55f};
    static const KindLook kRain{2200, 900, 0, 0, 8.0f, 11.0f, 0.012f, 0.02f, 0.45f, 1.6f, 3.0f, 0.0f, true, 0.06f, 0.0f, {0.72f, 0.76f, 0.82f}, 0.012f, 0.55f};
    static const KindLook kDust{6200, 1500, 2400, 46, -0.15f, 0.35f, 0.005f, 0.015f, 1.0f, 2.0f, 9.0f, 0.8f, true, 0.013f, 0.0f, {0.6f, 0.5f, 0.38f}, 0.06f, 0.55f};
    static const KindLook kAsh{4800, 1500, 500, 0, 0.3f, 0.8f, 0.012f, 0.034f, 0.95f, 0.8f, 2.0f, 0.6f, false, 0.0f, 0.06f, {0.16f, 0.16f, 0.17f}, 0.04f, 0.6f};
    switch (kind)
    {
    case Weather::Kind::Rain:
        return kRain;
    case Weather::Kind::Dust:
        return kDust;
    case Weather::Kind::Ash:
        return kAsh;
    default:
        return kSnow;
    }
}

} // namespace

Weather::Kind Weather::KindOf(const std::string& particles)
{
    return particles == "snow" ? Kind::Snow : particles == "rain" ? Kind::Rain : particles == "dust" ? Kind::Dust : particles == "ash" ? Kind::Ash : Kind::None;
}

float Weather::Thickens(Kind kind)
{
    return kind == Kind::Dust || kind == Kind::Snow ? 0.93f : kind == Kind::Ash ? 0.85f : kind == Kind::Rain ? 0.45f : 0.0f;
}

float Weather::SeenThrough(Kind kind, float amount, float clear, float gust)
{
    if (kind == Kind::None || amount <= 0.0f)
    {
        return clear;
    }
    const float closest = kind == Kind::Dust ? 45.0f : kind == Kind::Snow ? 70.0f : kind == Kind::Ash ? 90.0f : 1100.0f;
    const float heavy = std::pow(std::min(amount, 1.0f) * Thickens(kind) / 0.93f, 0.8f) * glm::mix(0.9f, 1.1f, gust);
    const float clearTo = std::max(clear, closest + 1.0f);
    return std::max(std::exp(glm::mix(std::log(clearTo), std::log(closest), std::clamp(heavy, 0.0f, 1.0f))), 25.0f);
}

float Weather::GustAt(float seconds)
{
    return 0.7f + 0.6f * std::sin(seconds * 0.31f) * std::sin(seconds * 0.77f + 1.3f) + 0.35f * std::max(std::sin(seconds * 0.13f), 0.0f);
}

namespace
{
// Smooth noise along time
float Noise(uint32_t seed, double t, uint32_t salt)
{
    const double step = std::floor(t);
    const auto value = [&](double at)
    {
        uint32_t h = static_cast<uint32_t>(static_cast<int64_t>(at)) * 2654435761u ^ (seed + salt) * 2246822519u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        return static_cast<float>(h >> 8) / static_cast<float>(1u << 24);
    };
    const float f = static_cast<float>(t - step);
    const float eased = f * f * (3.0f - 2.0f * f);
    return value(step) + (value(step + 1.0) - value(step)) * eased;
}

// The spells, about a quarter of an hour apart, and how hard within them
glm::vec2 Spell(uint32_t seed, double clock)
{
    return {Noise(seed, clock / 900.0, 0x51u) * 0.75f + Noise(seed, clock / 300.0, 0x3au) * 0.25f, 0.55f + 0.75f * Noise(seed, clock / 240.0, 0x9cu)};
}
} // namespace

float Weather::SpellAt(uint32_t seed, double clock)
{
    const glm::vec2 spell = Spell(seed, clock);
    return glm::smoothstep(0.28f, 0.62f, spell.x) * spell.y;
}

float Weather::ShowerAt(uint32_t seed, double clock)
{
    const glm::vec2 spell = Spell(seed, clock);
    return glm::smoothstep(0.4f, 0.41f, spell.x) * (0.4f + 0.6f * glm::smoothstep(0.41f, 0.6f, spell.x)) * spell.y;
}

namespace
{
constexpr double kFrontEvery = 1500.0;

float Roll(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x8DA6B343u ^ b * 0xD8163841u;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

// One stretch of time's front: when it gets here and how long it blows, or nothing
bool FrontOf(uint32_t seed, int64_t slot, double& here, float& blows)
{
    const uint32_t key = seed * 31u + static_cast<uint32_t>(slot);
    here = (static_cast<double>(slot) + 0.1 + 0.65 * Roll(key, 2u)) * kFrontEvery;
    blows = 130.0f + 130.0f * Roll(key, 3u);
    return Roll(key, 1u) < 0.6f;
}
} // namespace

Weather::Front Weather::FrontAt(uint32_t seed, double clock)
{
    Front front;
    const auto now = static_cast<int64_t>(std::floor(clock / kFrontEvery));
    for (int64_t slot = now - 1; slot <= now + 1; ++slot)
    {
        double here = 0.0;
        float blows = 0.0f;
        if (!FrontOf(seed, slot, here, blows) || clock > here + blows)
        {
            continue;
        }
        const float due = static_cast<float>(here - clock);
        if (due < front.due)
        {
            front.due = due;
            // All of it at once, then slowly gone
            front.strength = glm::smoothstep(0.0f, 8.0f, -due) * (1.0f - glm::smoothstep(blows - 45.0f, blows, -due));
        }
    }
    return front;
}

double Weather::NextFront(uint32_t seed, double clock)
{
    for (auto slot = static_cast<int64_t>(std::floor(clock / kFrontEvery));; ++slot)
    {
        double here = 0.0;
        float blows = 0.0f;
        if (FrontOf(seed, slot, here, blows) && here > clock)
        {
            return here;
        }
    }
}

void Weather::Make(Kind kind, const glm::vec3& eye)
{
    m_pieces.clear();
    m_wisps.clear();
    m_kind = kind;
    if (kind == Kind::None)
    {
        return;
    }
    const auto random = [this]()
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>(m_seed >> 8) / static_cast<float>(1u << 24);
    };
    const KindLook& look = LookOf(kind);
    const glm::vec3 box = kBigBox * look.reach;
    const float above = kBigAbove * look.reach;
    const int glows = static_cast<int>(std::round(static_cast<float>(look.pieces) * look.glow));
    for (int i = 0; i < look.pieces; ++i)
    {
        Piece piece;
        piece.low = i < look.low;
        piece.reach = !piece.low && i % look.pieces >= look.pieces - look.far ? kFarBox : 1.0f;
        piece.glow = i >= look.pieces - glows;
        piece.at = eye + glm::vec3((random() - 0.5f) * box.x, above - random() * box.y, (random() - 0.5f) * box.z) * piece.reach;
        piece.fall = piece.low ? 0.0f : look.fallFrom + random() * (look.fallTo - look.fallFrom);
        piece.sway = random() * 6.2831853f;
        piece.size = look.sizeFrom + random() * (look.sizeTo - look.sizeFrom);
        piece.alpha = look.alpha * (0.7f + 0.3f * random());
        if (piece.low)
        {
            // Along the ground
            piece.size *= 0.7f;
        }
        if (piece.glow)
        {
            piece.size = 0.012f;
        }
        // Mostly just over it
        piece.height = 0.02f + random() * random() * random() * (kind == Kind::Dust ? 1.4f : 0.7f);
        m_pieces.push_back(piece);
    }
    for (size_t i = m_pieces.size(); i > 1; --i)
    {
        std::swap(m_pieces[i - 1], m_pieces[std::min(static_cast<size_t>(random() * static_cast<float>(i)), i - 1)]);
    }
}

void Weather::Update(const glm::vec3& eye, float ground, float dt, Kind kind, float intensity, const glm::vec3& tint, const glm::vec3& wind,
                     const Light& light, float detail, const std::function<bool(const glm::vec3&, float)>& indoors)
{
    m_sprites.clear();
    m_air = Air{};
    if (kind != m_kind)
    {
        Make(kind, eye);
    }
    if (kind == Kind::None || intensity <= 0.0f)
    {
        return;
    }
    const KindLook& look = LookOf(kind);
    const glm::vec3 box = kBigBox * look.reach;
    const float above = kBigAbove * look.reach;
    m_clock += dt;
    const float gust = GustAt(m_clock);
    // Dust is only there
    glm::vec3 blown = wind;
    if (kind == Kind::Dust && glm::length(blown) < 1.2f)
    {
        blown = (glm::length(blown) > 1.0e-4f ? glm::normalize(blown) : glm::vec3(0.8f, 0.0f, 0.6f)) * 1.2f;
    }
    const float amount = std::clamp(intensity, 0.0f, 1.0f);
    const glm::vec3 blows = glm::length(blown) > 1.0e-4f ? glm::normalize(blown) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 blowing = (blown * look.blow + blows * (look.gale * amount)) * gust;
    const int falling = static_cast<int>(m_pieces.size());
    const float drawn = std::clamp(detail, 0.1f, 1.0f);
    const int shown = static_cast<int>(static_cast<float>(falling) * std::min(0.15f + 1.1f * amount, 1.0f) * drawn);
    // Its own colour
    const glm::vec3 own = kind == Kind::Dust ? tint * glm::vec3(0.9f, 0.82f, 0.7f) : look.color;
    // The ground looked for under a few of them a frame, those that have none first
    int looks = 48;
    // The air thick with it only in a heavy fall, thicker in the gusts
    m_air.thickness = look.air * glm::smoothstep(0.4f, 1.0f, amount) * glm::mix(0.75f, 1.25f, std::clamp(gust - 0.4f, 0.0f, 1.2f) / 1.2f);
    m_air.colour = glm::mix(light.fogColour, own * light.light, 0.4f);
    m_air.drift = blowing * (kind == Kind::Dust || kind == Kind::Snow ? 2.2f : 0.8f);
    // How far it has rolled, kept
    m_airMoved = glm::mod(m_airMoved + m_air.drift * dt, glm::vec3(20000.0f));
    m_air.moved = m_airMoved;
    m_air.overGround = eye.y - ground;
    const auto fogged = [&](const glm::vec3& colour, const glm::vec3& at)
    {
        const float distance = glm::length(at - eye);
        const float fog = std::clamp((distance - light.fogStart) / std::max(light.fogEnd - light.fogStart, 0.01f), 0.0f, 1.0f);
        return glm::mix(colour, light.fogColour, fog);
    };
    int index = 0;
    // What the torch puts on something in the air
    const bool lampOn = std::max({light.lamp.x, light.lamp.y, light.lamp.z}) > 0.0f;
    const auto lampOnto = [&](const glm::vec3& at)
    {
        const glm::vec3 to = at - light.lampAt;
        const float far = glm::length(to);
        if (!lampOn || far > light.lampRange || far < 0.05f)
        {
            return glm::vec3(0.0f);
        }
        const float cone = glm::smoothstep(light.lampOuter, std::max(light.lampInner, light.lampOuter + 0.001f), glm::dot(to / far, light.lampForward));
        const float end = 1.0f - far / light.lampRange;
        return light.lamp * (cone * end * end / (1.0f + far * far));
    };
    for (Piece& piece : m_pieces)
    {
        glm::vec3 local = piece.at - eye;
        if (piece.low)
        {
            // Low over the ground, streaming with the wind, lifting and settling
            piece.at += blowing * (kind == Kind::Dust ? 1.0f : 1.3f) * dt;
            local = piece.at - eye;
        }
        else
        {
            const float swayX = std::sin(m_clock * 1.3f + piece.sway) * look.swirl;
            const float swayZ = std::cos(m_clock * 1.1f + piece.sway * 1.7f) * look.swirl;
            piece.at += glm::vec3(blowing.x + swayX, -piece.fall, blowing.z + swayZ) * dt;
            local = piece.at - eye;
            // Below, it starts again at the top
            const float tall = box.y * piece.reach;
            const float top = above * piece.reach;
            if (local.y < top - tall)
            {
                local.y += tall;
            }
            else if (local.y > top)
            {
                local.y -= tall;
            }
        }
        // Round again at the other side of the box when it leaves it
        const glm::vec2 wide{box.x * piece.reach, box.z * piece.reach};
        if (std::abs(local.x) > wide.x * 0.5f || std::abs(local.z) > wide.y * 0.5f)
        {
            local.x = std::fmod(local.x + wide.x * 100.5f, wide.x) - wide.x * 0.5f;
            local.z = std::fmod(local.z + wide.y * 100.5f, wide.y) - wide.y * 0.5f;
            piece.at.x = eye.x + local.x;
            piece.at.z = eye.z + local.z;
            piece.ground = kNoGround;
        }
        if (!piece.low)
        {
            piece.at.y = eye.y + local.y;
        }
        const bool out = index++ >= shown;
        if (piece.low)
        {
            const bool turn = static_cast<size_t>(index) % 90u == m_groundTurn % 90u;
            if (!out && looks > 0 && (piece.ground == kNoGround || turn) && m_groundUnder)
            {
                --looks;
                glm::vec3 from = piece.at;
                from.y = ground + 1.0f;
                if (!m_groundUnder(from, piece.ground))
                {
                    piece.ground = kNoGround;
                }
            }
            if (piece.ground == kNoGround)
            {
                continue;
            }
            piece.at.y = piece.ground + piece.height * (1.0f + 0.5f * std::sin(m_clock * 2.3f + piece.sway));
        }
        if (out || indoors(piece.at, 0.3f))
        {
            continue;
        }
        Sprite sprite;
        sprite.at = piece.at;
        sprite.size = piece.size;
        // Faded close to the eye
        const float fromEye = glm::length(piece.at - eye);
        sprite.alpha = piece.alpha * (kind == Kind::Snow ? glm::smoothstep(0.35f, 0.9f, fromEye) : glm::smoothstep(0.3f, 1.4f, fromEye));
        // And at the edge of where they are kept, so none is seen to start or stop
        const float rim = std::max(std::abs(piece.at.x - eye.x) / wide.x, std::abs(piece.at.z - eye.z) / wide.y) * 2.0f;
        sprite.alpha *= 1.0f - glm::smoothstep(0.72f, 0.98f, rim);
        if (sprite.alpha < 0.01f)
        {
            continue;
        }
        if (look.streak)
        {
            // Smeared along the way it is going over the moment the eye sees it
            const glm::vec3 velocity = piece.low ? blowing : glm::vec3(blowing.x, -piece.fall, blowing.z);
            sprite.length = std::min(glm::length(velocity) * look.streakTime, fromEye * 0.12f);
            // Never finer than a pixel, only fainter
            const float least = fromEye * (kind == Kind::Dust ? 0.0024f : 0.0014f);
            if (sprite.size < least)
            {
                sprite.alpha *= std::max(sprite.size / least, kind == Kind::Dust ? 0.6f : 0.35f);
                sprite.size = least;
            }
            sprite.length = std::max(sprite.length, sprite.size);
            sprite.along = glm::normalize(velocity);
            if (indoors(piece.at, sprite.length * 0.5f))
            {
                continue;
            }
        }
        if (piece.glow)
        {
            // An ember: its own light, flickering, unlit by anything
            sprite.colour = glm::vec3(3.0f, 1.1f, 0.22f) * (0.6f + 0.4f * std::sin(m_clock * 9.0f + piece.sway * 5.0f));
            sprite.alpha = 1.0f;
        }
        else
        {
            glm::vec3 lit = own * light.light;
            if (kind == Kind::Snow)
            {
                // Turning over as it comes down, it catches the light and loses it
                const float turning = 0.72f + 0.28f * std::sin(m_clock * (2.0f + piece.fall * 2.5f) + piece.sway * 3.0f);
                lit = glm::max(lit * 1.5f, light.fogColour * 2.1f) * turning + own * glm::min(lampOnto(piece.at), glm::vec3(1.6f)) * (0.5f + turning);
                const float least = fromEye * 0.0026f;
                if (sprite.size < least)
                {
                    sprite.alpha *= std::max(sprite.size / least, 0.6f);
                    sprite.size = least;
                }
                // Blown hard, smeared a little the way it is going
                const glm::vec3 velocity = piece.low ? blowing * 1.3f : glm::vec3(blowing.x, -piece.fall, blowing.z);
                const float speed = glm::length(velocity);
                if (speed > 4.0f)
                {
                    sprite.length = std::max(sprite.size, std::min(speed * 0.007f, fromEye * 0.05f));
                    sprite.along = velocity / speed;
                }
            }
            else if (kind == Kind::Ash)
            {
                const float least = fromEye * 0.002f;
                sprite.alpha *= std::clamp(sprite.size / least, 0.5f, 1.0f);
                sprite.size = std::max(sprite.size, least);
            }
            else if (look.streak)
            {
                // Each grain its own: dust some in shade and some catching the light, or none would show against the ground it came from
                const float one = std::fmod(piece.sway * 7.3f, 3.0f);
                lit *= kind != Kind::Dust ? 0.65f + 0.1f * one : one < 1.2f ? 0.45f : one < 2.2f ? 1.0f : 1.7f;
                lit += own * glm::min(lampOnto(piece.at) * 0.35f, glm::vec3(0.5f));
            }
            sprite.colour = fogged(lit, piece.at);
        }
        m_sprites.push_back(sprite);
    }
    ++m_groundTurn;
    if (look.wisps > 0)
    {
        Wisps(eye, blowing, amount, dt, own * light.light, indoors, fogged);
    }
    // Rain landing
    if (kind == Kind::Rain)
    {
        Splashes(eye, amount, drawn, dt, own * light.light, indoors, fogged);
    }
}

void Weather::Wisps(const glm::vec3& eye, const glm::vec3& blowing, float amount, float dt, const glm::vec3& colour,
                    const std::function<bool(const glm::vec3&, float)>& indoors, const std::function<glm::vec3(const glm::vec3&, const glm::vec3&)>& fogged)
{
    const auto unit = [this]
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>((m_seed >> 8) & 0xFFFFu) / 65535.0f;
    };
    const float hard = glm::smoothstep(0.25f, 0.85f, amount);
    const auto wanted = static_cast<size_t>(std::round(static_cast<float>(LookOf(m_kind).wisps) * hard));
    if (m_wisps.size() < wanted)
    {
        m_wisps.resize(wanted);
    }
    const float speed = std::max(glm::length(blowing), 0.1f);
    size_t kept = 0;
    for (size_t i = 0; i < m_wisps.size(); ++i)
    {
        Wisp wisp = m_wisps[i];
        wisp.age += dt;
        if (wisp.age >= wisp.life)
        {
            if (kept >= wanted)
            {
                continue;
            }
            // A new one, upwind enough that most of its way is past the eye
            const float a = unit() * 6.2831853f;
            const float out = 4.0f + 26.0f * std::sqrt(unit());
            const bool first = wisp.life <= 0.0f;
            wisp = Wisp{};
            wisp.life = 1.6f + 2.2f * unit();
            wisp.age = first ? wisp.life * unit() : 0.0f;
            wisp.at = eye + glm::vec3(std::cos(a) * out, 0.0f, std::sin(a) * out) - blowing / speed * std::min(speed * wisp.life * 0.4f, 14.0f);
            wisp.size = 1.4f + 2.6f * unit();
            wisp.turn = unit() * 6.2831853f;
            wisp.turns = (unit() - 0.5f) * 0.9f;
            wisp.frame = 0.3f + 0.25f * unit();
            glm::vec3 from = wisp.at;
            if (!m_groundUnder || !m_groundUnder(from, wisp.ground))
            {
                wisp.ground = kNoGround;
            }
        }
        // Slower than the wind over it, dragged on the ground
        wisp.at += blowing * (0.75f * dt);
        if ((i + m_groundTurn) % 12u == 0u && m_groundUnder)
        {
            glm::vec3 from = wisp.at;
            float under = 0.0f;
            from.y = wisp.ground == kNoGround ? eye.y : wisp.ground + 0.5f;
            wisp.ground = m_groundUnder(from, under) ? under : kNoGround;
        }
        m_wisps[kept++] = wisp;
        if (wisp.ground == kNoGround)
        {
            continue;
        }
        const float t = wisp.age / wisp.life;
        // Down onto the ground it has come over, not in one step
        const float want = wisp.ground + wisp.size * (0.16f + 0.25f * t);
        Wisp& moved = m_wisps[kept - 1];
        moved.at.y = wisp.age <= dt * 1.5f || std::abs(want - wisp.at.y) > 3.0f ? want : glm::mix(wisp.at.y, want, std::min(dt * 5.0f, 1.0f));
        const float away = glm::distance(moved.at, eye);
        Sprite sprite;
        sprite.at = moved.at;
        sprite.size = wisp.size * (0.7f + 0.9f * t);
        sprite.look = Sprite::Look::Puff;
        sprite.frame = std::min(wisp.frame + 0.45f * t, 1.0f);
        sprite.turn = wisp.turn + wisp.turns * wisp.age;
        sprite.alpha = (m_kind == Kind::Dust ? 0.5f : 0.38f) * hard * std::sin(std::min(t, 1.0f) * 3.14159265f) * glm::smoothstep(sprite.size * 0.5f, sprite.size * 1.6f, away) *
                       (1.0f - glm::smoothstep(24.0f, 34.0f, away));
        if (sprite.alpha < 0.01f || indoors(sprite.at, sprite.size * 0.5f))
        {
            continue;
        }
        sprite.colour = fogged(colour * (m_kind == Kind::Dust ? 1.25f : 0.95f), sprite.at);
        m_sprites.push_back(sprite);
    }
    m_wisps.resize(kept);
}

void Weather::Splashes(const glm::vec3& eye, float amount, float detail, float dt, const glm::vec3& colour,
                       const std::function<bool(const glm::vec3&, float)>& indoors, const std::function<glm::vec3(const glm::vec3&, const glm::vec3&)>& fogged)
{
    const auto unit = [this]
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>((m_seed >> 8) & 0xFFFFu) / 65535.0f;
    };
    // New ones, scattered over the ground within a dozen metres
    m_splashDue += dt * (120.0f + 700.0f * amount) * detail;
    int made = 0;
    while (m_splashDue >= 1.0f && made < 160)
    {
        m_splashDue -= 1.0f;
        ++made;
        const float angle = unit() * 6.2831853f;
        const float out = 0.5f + 9.0f * unit(); // Thicker near
        glm::vec3 at{eye.x + std::cos(angle) * out, eye.y, eye.z + std::sin(angle) * out};
        float surface = 0.0f;
        if (!m_groundUnder || !m_groundUnder(at, surface))
        {
            continue;
        }
        at.y = surface + 0.01f;
        if (indoors(at + glm::vec3(0.0f, 0.4f, 0.0f), 0.0f))
        {
            continue;
        }
        Splash splash;
        splash.at = at;
        splash.life = 0.14f + 0.12f * unit();
        splash.size = 0.05f + 0.07f * unit() * (0.5f + amount);
        splash.lean = unit() * 6.2831853f;
        m_splashes.push_back(splash);
    }
    m_splashDue = std::min(m_splashDue, 8.0f);
    for (size_t i = 0; i < m_splashes.size();)
    {
        Splash& splash = m_splashes[i];
        splash.age += dt;
        if (splash.age >= splash.life)
        {
            m_splashes[i] = m_splashes.back();
            m_splashes.pop_back();
            continue;
        }
        const float t = splash.age / splash.life;
        const glm::vec3 lit = fogged(colour * 1.4f, splash.at);
        // The ring: spreading flat out from where it landed, fading
        Sprite ring;
        ring.at = splash.at;
        ring.size = splash.size * (0.4f + 1.4f * t);
        ring.alpha = 0.4f * (1.0f - t);
        ring.colour = lit;
        m_sprites.push_back(ring);
        // The spray
        for (int k = 0; k < 2; ++k)
        {
            const float a = splash.lean + static_cast<float>(k) * 3.14159265f;
            const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
            Sprite drop;
            drop.at = splash.at + out * (splash.size * 1.2f * t) + glm::vec3(0.0f, splash.size * 2.2f * t * (1.0f - t), 0.0f);
            drop.size = splash.size * 0.18f;
            drop.length = splash.size * 0.5f;
            drop.along = glm::normalize(out * 0.6f + glm::vec3(0.0f, 1.0f - 2.0f * t, 0.0f));
            drop.alpha = 0.7f * (1.0f - t);
            drop.colour = lit;
            m_sprites.push_back(drop);
        }
        ++i;
    }
}

} // namespace pred
