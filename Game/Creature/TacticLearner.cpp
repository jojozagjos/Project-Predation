#include "Game/Creature/TacticLearner.h"

#include "Game/Creature/CreatureBrain.h"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <cstdio>

namespace pred
{
namespace
{
// How much one outcome moves the value
constexpr float kLearningRate = 0.2f;
// How far the value can tilt a choice either way
constexpr float kLean = 0.4f;

} // namespace

TacticLearner::Tactic TacticLearner::Of(Behavior behavior)
{
    switch (behavior)
    {
    case Behavior::Hunt:
    case Behavior::Attack:
        return Charge;
    case Behavior::Stalk:
        return Shadow;
    case Behavior::Ambush:
        return LieInWait;
    case Behavior::Flank:
        return GoRound;
    case Behavior::Lure:
        return CallIn;
    default:
        return Count;
    }
}

const char* TacticLearner::Name(Tactic tactic)
{
    switch (tactic)
    {
    case Charge:
        return "charging";
    case Shadow:
        return "stalking";
    case LieInWait:
        return "lying in wait";
    case GoRound:
        return "going round";
    case CallIn:
        return "luring";
    case Count:
        break;
    }
    return "?";
}

void TacticLearner::Reward(Tactic tactic, float amount)
{
    if (tactic >= Count)
    {
        return;
    }
    m_value[tactic] += kLearningRate * (std::clamp(amount, -2.0f, 2.0f) - m_value[tactic]);
    ++m_tries[tactic];
}

float TacticLearner::Weight(Tactic tactic) const
{
    if (tactic >= Count)
    {
        return 1.0f;
    }
    return std::clamp(1.0f + kLean * m_value[tactic], 1.0f - kLean, 1.0f + kLean);
}

void TacticLearner::SawMoving(bool lit, bool running, float seconds)
{
    // Over a couple of minutes of it
    const float share = std::clamp(seconds / 120.0f, 0.0f, 1.0f);
    m_habits.lit += ((lit ? 1.0f : 0.0f) - m_habits.lit) * share;
    m_habits.runs += ((running ? 1.0f : 0.0f) - m_habits.runs) * share;
    m_habits.hides *= 1.0f - share * 0.05f;
}

void TacticLearner::SawHide()
{
    m_habits.hides += (1.0f - m_habits.hides) * 0.25f;
}

float TacticLearner::LockersOpened(float hides) { return hides < 0.4f ? 0.0f : std::min((hides - 0.3f) * 1.2f, 0.8f); }

void TacticLearner::SawShoot(float metres)
{
    m_habits.range += (std::clamp(metres, 0.0f, 60.0f) - m_habits.range) * 0.08f;
    ++m_habits.shots;
}

float TacticLearner::Suits(Behavior behavior) const
{
    const float far = m_habits.shots >= 5 ? std::clamp((m_habits.range - 9.0f) / 14.0f, -0.4f, 1.0f) : 0.0f;
    const float lit = m_habits.lit - 0.5f;
    const float runs = m_habits.runs - 0.3f;
    switch (behavior)
    {
    case Behavior::Stalk:
        // A light is easy to follow; somebody running is not
        return 1.0f + 0.3f * lit - 0.2f * runs;
    case Behavior::Ambush:
        // They come fast and without looking, and cannot shoot it from far off there
        return 1.0f + 0.35f * runs + 0.2f * std::max(far, 0.0f);
    case Behavior::Flank:
        return 1.0f + 0.35f * std::max(far, 0.0f);
    case Behavior::Hunt:
        // Not straight at them over open ground, if they shoot well from far off
        return 1.0f - 0.25f * far;
    case Behavior::Search:
        return 1.0f + 0.25f * m_habits.hides;
    default:
        return 1.0f;
    }
}

nlohmann::json TacticLearner::ToJson() const
{
    nlohmann::json out = nlohmann::json::object();
    for (int t = 0; t < Count; ++t)
    {
        out[Name(static_cast<Tactic>(t))] = {{"value", m_value[static_cast<size_t>(t)]}, {"tries", m_tries[static_cast<size_t>(t)]}};
    }
    out["crew"] = {{"hides", m_habits.hides}, {"lit", m_habits.lit}, {"runs", m_habits.runs}, {"range", m_habits.range}, {"shots", m_habits.shots}};
    return out;
}

void TacticLearner::FromJson(const nlohmann::json& json)
{
    Reset();
    if (!json.is_object())
    {
        return;
    }
    for (int t = 0; t < Count; ++t)
    {
        const auto it = json.find(Name(static_cast<Tactic>(t)));
        if (it != json.end() && it->is_object())
        {
            m_value[static_cast<size_t>(t)] = std::clamp(it->value("value", 0.0f), -2.0f, 2.0f);
            m_tries[static_cast<size_t>(t)] = std::max(it->value("tries", 0), 0);
        }
    }
    if (const auto crew = json.find("crew"); crew != json.end() && crew->is_object())
    {
        const Habits fresh;
        m_habits.hides = std::clamp(crew->value("hides", fresh.hides), 0.0f, 1.0f);
        m_habits.lit = std::clamp(crew->value("lit", fresh.lit), 0.0f, 1.0f);
        m_habits.runs = std::clamp(crew->value("runs", fresh.runs), 0.0f, 1.0f);
        m_habits.range = std::clamp(crew->value("range", fresh.range), 0.0f, 60.0f);
        m_habits.shots = std::max(crew->value("shots", 0), 0);
    }
}

void TacticLearner::Reset()
{
    m_value.fill(0.0f);
    m_tries.fill(0);
    m_habits = Habits{};
}

std::string TacticLearner::Describe() const
{
    std::string text;
    for (int i = 0; i < Count; ++i)
    {
        char line[64];
        std::snprintf(line, sizeof(line), "%s%s %+.2f (%d)", text.empty() ? "" : ", ", Name(static_cast<Tactic>(i)),
                      m_value[static_cast<size_t>(i)], m_tries[static_cast<size_t>(i)]);
        text += line;
    }
    return text;
}

} // namespace pred
