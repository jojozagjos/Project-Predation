#include "Game/World/Weather.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{

namespace
{

// The box the weather fills round the eye: wide, and taller above than below. (Smaller for what is fine and close --
// dust, ash -- so it is thick where it is seen.)
constexpr glm::vec3 kBigBox{34.0f, 16.0f, 34.0f};
constexpr float kBigAbove = 11.0f;

// How each kind falls and looks. `pieces` at the most (fewer as there is less of it); `low` of them blown along the
// ground rather than falling; `fall` metres a second, from and to; `size` metres across, from and to; `alpha` how much it
// hides; `blow` how much of the wind it takes; `swirl` how far it wanders;
// `streak` drawn along the way it is going, `streakTime` how long a moment it is smeared over; `glow` the share that are
// embers; `air` how thick the air is with it at the heaviest (Air: a share of the light taken each metre).
struct KindLook
{
    int pieces;
    int low;
    float fallFrom, fallTo;
    float sizeFrom, sizeTo;
    float alpha;
    float blow;
    float swirl;
    bool streak;
    float streakTime;
    float glow;
    glm::vec3 color;
    float air;
    float reach = 1.0f; // of the box
};

const KindLook& LookOf(Weather::Kind kind)
{
    // (Snow small and thick: a centimetre or two across and a great many of them close round the eye. Four to nine centimetres wide, they
    // were flat cards drifting by -- taken out in FIX 829, and missed: you, 2026-12-13.)
    static const KindLook kSnow{3800, 260, 0.8f, 1.7f, 0.016f, 0.034f, 1.0f, 1.0f, 0.3f, false, 0.0f, 0.0f, {0.92f, 0.94f, 0.97f}, 0.06f, 0.5f};
    static const KindLook kRain{1500, 0, 8.0f, 11.0f, 0.018f, 0.026f, 0.5f, 1.6f, 0.0f, true, 0.07f, 0.0f, {0.72f, 0.76f, 0.82f}, 0.012f, 0.55f};
    static const KindLook kDust{1100, 650, -0.15f, 0.35f, 0.02f, 0.04f, 0.6f, 2.6f, 0.8f, true, 0.022f, 0.0f, {0.6f, 0.5f, 0.38f}, 0.06f, 0.55f};
    static const KindLook kAsh{760, 140, 0.3f, 0.8f, 0.04f, 0.09f, 0.85f, 0.8f, 0.6f, false, 0.0f, 0.08f, {0.16f, 0.16f, 0.17f}, 0.04f, 0.7f};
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

float Weather::GustAt(float seconds)
{
    return 0.7f + 0.6f * std::sin(seconds * 0.31f) * std::sin(seconds * 0.77f + 1.3f) + 0.35f * std::max(std::sin(seconds * 0.13f), 0.0f);
}

float Weather::SpellAt(uint32_t seed, double clock)
{
    // Smooth noise along time: a value at each step, eased between.
    const auto noise = [seed](double t, uint32_t salt)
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
    };
    // The spells, about a quarter of an hour apart; and within them, how hard, every few minutes.
    const float spell = noise(clock / 900.0, 0x51u) * 0.75f + noise(clock / 300.0, 0x3au) * 0.25f;
    const float hard = noise(clock / 240.0, 0x9cu);
    return glm::smoothstep(0.28f, 0.62f, spell) * (0.55f + 0.75f * hard);
}

void Weather::Make(Kind kind, const glm::vec3& eye)
{
    m_pieces.clear();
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
        piece.glow = i >= look.pieces - glows;
        piece.at = eye + glm::vec3((random() - 0.5f) * box.x, above - random() * box.y, (random() - 0.5f) * box.z);
        piece.fall = piece.low ? 0.0f : look.fallFrom + random() * (look.fallTo - look.fallFrom);
        piece.sway = random() * 6.2831853f;
        piece.size = look.sizeFrom + random() * (look.sizeTo - look.sizeFrom);
        piece.alpha = look.alpha * (0.7f + 0.3f * random());
        if (piece.low)
        {
            // Along the ground: sand snaking across it in ribbons; a little snow skittering.
            piece.size = kind == Kind::Dust ? 0.06f + random() * 0.08f : piece.size * 0.7f;
            piece.alpha *= kind == Kind::Dust ? 0.55f : 1.0f;
        }
        if (piece.glow)
        {
            piece.size = 0.025f;
        }
        // Mostly just over it; now and then lifted higher (dust higher than snow).
        piece.height = 0.05f + random() * random() * (kind == Kind::Dust ? 4.0f : 0.7f);
        m_pieces.push_back(piece);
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
    // Dust is only there because the wind is lifting it: never less than a stiff breeze.
    glm::vec3 blown = wind;
    if (kind == Kind::Dust && glm::length(blown) < 1.2f)
    {
        blown = (glm::length(blown) > 1.0e-4f ? glm::normalize(blown) : glm::vec3(0.8f, 0.0f, 0.6f)) * 1.2f;
    }
    const glm::vec3 blowing = blown * gust * look.blow;
    const float amount = std::clamp(intensity, 0.0f, 1.0f);
    // As much of it as there is: a light fall is a third of a heavy one.
    const int falling = static_cast<int>(m_pieces.size());
    const float drawn = std::clamp(detail, 0.1f, 1.0f);
    const int shown = static_cast<int>(static_cast<float>(falling) * (0.35f + 0.65f * amount) * drawn);
    // Its own colour: dust the ground it was lifted from, a little browner.
    const glm::vec3 own = kind == Kind::Dust ? tint * glm::vec3(0.9f, 0.82f, 0.7f) : look.color;
    // The air thick with it only in a heavy fall, thicker in the gusts; the colour of the fog it brings with some of its own in
    // it, lit; its clouds rolling with the wind (a sandstorm's and a blizzard's fast).
    m_air.thickness = look.air * glm::smoothstep(0.4f, 1.0f, amount) * glm::mix(0.75f, 1.25f, std::clamp(gust - 0.4f, 0.0f, 1.2f) / 1.2f);
    m_air.colour = glm::mix(light.fogColour, own * light.light, 0.4f);
    m_air.drift = blowing * (kind == Kind::Dust || kind == Kind::Snow ? 2.2f : 0.8f);
    // (How far it has rolled, kept: the drift itself changes with the gusts, and the clouds must not jump when it does.)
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
    // What the torch puts on something in the air: only in its beam, less the further out.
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
            // Low over the ground, streaming with the wind, lifting and settling.
            piece.at += blowing * 3.2f * dt;
            piece.at.y = ground + piece.height + 0.12f * std::sin(m_clock * 2.3f + piece.sway);
            local = piece.at - eye;
        }
        else
        {
            const float swayX = std::sin(m_clock * 1.3f + piece.sway) * look.swirl;
            const float swayZ = std::cos(m_clock * 1.1f + piece.sway * 1.7f) * look.swirl;
            piece.at += glm::vec3(blowing.x + swayX, -piece.fall, blowing.z + swayZ) * dt;
            local = piece.at - eye;
            // Below, it starts again at the top (and what rises, at the bottom).
            if (local.y < above - box.y)
            {
                local.y += box.y;
            }
            else if (local.y > above)
            {
                local.y -= box.y;
            }
        }
        // Round again at the other side of the box when it leaves it.
        local.x = std::fmod(local.x + box.x * 1.5f, box.x) - box.x * 0.5f;
        local.z = std::fmod(local.z + box.z * 1.5f, box.z) - box.z * 0.5f;
        piece.at.x = eye.x + local.x;
        piece.at.z = eye.z + local.z;
        if (!piece.low)
        {
            piece.at.y = eye.y + local.y;
        }
        // Only as many as there is weather for, and not indoors.
        if (index++ >= shown || indoors(piece.at, 0.3f))
        {
            continue;
        }
        Sprite sprite;
        sprite.at = piece.at;
        sprite.size = piece.size;
        // Faded close to the eye: a flake or a grain a hand's breadth from it would fill the view as a blot.
        const float fromEye = glm::length(piece.at - eye);
        sprite.alpha = piece.alpha * (kind == Kind::Snow ? glm::smoothstep(0.35f, 0.9f, fromEye) : glm::smoothstep(0.5f, 2.0f, fromEye));
        if (look.streak)
        {
            // Smeared along the way it is going over the moment the eye sees it: rain as streaks leaning with the wind, sand
            // as streaks blowing past.
            const glm::vec3 velocity = piece.low ? blowing * 3.2f : glm::vec3(blowing.x, -piece.fall, blowing.z);
            // (Never long against how far off it is: smeared across half the view, close streaks all seem to pour out of
            // the one point the wind comes from.)
            sprite.length = std::min(glm::length(velocity) * look.streakTime * (piece.low ? 1.8f : 1.0f), fromEye * 0.12f);
            sprite.along = glm::normalize(velocity);
            if (indoors(piece.at, sprite.length * 0.5f))
            {
                continue;
            }
        }
        if (piece.glow)
        {
            // An ember: its own light, flickering, unlit by anything.
            sprite.colour = glm::vec3(3.0f, 1.1f, 0.22f) * (0.6f + 0.4f * std::sin(m_clock * 9.0f + piece.sway * 5.0f));
            sprite.alpha = 1.0f;
        }
        else
        {
            // (Snow lit through as the air full of it is -- never darker than the white it falls through: by the dim light of the sky
            // alone, a blizzard's flakes were dark blue specks against its glow.)
            glm::vec3 lit = own * light.light;
            if (kind == Kind::Snow)
            {
                // Turning over as it comes down, it catches the light and loses it; bright where the torch finds it. (A far one never
                // under a pixel or so across, fainter for it: smaller, they came and went as they moved.)
                const float turning = 0.72f + 0.28f * std::sin(m_clock * (2.0f + piece.fall * 2.5f) + piece.sway * 3.0f);
                lit = glm::max(lit * 1.5f, light.fogColour * 2.1f) * turning + own * glm::min(lampOnto(piece.at), glm::vec3(1.6f)) * (0.5f + turning);
                const float least = fromEye * 0.0032f;
                if (sprite.size < least)
                {
                    sprite.alpha *= std::max(sprite.size / least, 0.6f);
                    sprite.size = least;
                }
                // (Blown hard, smeared a little the way it is going.)
                const glm::vec3 velocity = piece.low ? blowing * 3.2f : glm::vec3(blowing.x, -piece.fall, blowing.z);
                const float speed = glm::length(velocity);
                if (speed > 4.0f)
                {
                    sprite.length = std::max(sprite.size, std::min(speed * 0.007f, fromEye * 0.05f));
                    sprite.along = velocity / speed;
                }
            }
            else if (look.streak)
            {
                lit += own * glm::min(lampOnto(piece.at) * 0.35f, glm::vec3(0.5f));
            }
            sprite.colour = fogged(lit, piece.at);
        }
        m_sprites.push_back(sprite);
    }
    // Rain landing: splashes on the ground round the eye, as many as it is raining hard.
    if (kind == Kind::Rain)
    {
        Splashes(eye, amount, drawn, dt, own * light.light, indoors, fogged);
    }
}

void Weather::Splashes(const glm::vec3& eye, float amount, float detail, float dt, const glm::vec3& colour,
                       const std::function<bool(const glm::vec3&, float)>& indoors, const std::function<glm::vec3(const glm::vec3&, const glm::vec3&)>& fogged)
{
    const auto unit = [this]
    {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>((m_seed >> 8) & 0xFFFFu) / 65535.0f;
    };
    // New ones, scattered over the ground within a dozen metres -- the near ones are what is seen -- never under a roof.
    m_splashDue += dt * (120.0f + 700.0f * amount) * detail;
    int made = 0;
    while (m_splashDue >= 1.0f && made < 160)
    {
        m_splashDue -= 1.0f;
        ++made;
        const float angle = unit() * 6.2831853f;
        const float out = 0.5f + 9.0f * unit(); // (thicker near: what is seen of them is close)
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
        // The ring: spreading flat out from where it landed, fading.
        Sprite ring;
        ring.at = splash.at;
        ring.size = splash.size * (0.4f + 1.4f * t);
        ring.alpha = 0.4f * (1.0f - t);
        ring.colour = lit;
        m_sprites.push_back(ring);
        // And the spray: two droplets thrown up and out, falling back.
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
