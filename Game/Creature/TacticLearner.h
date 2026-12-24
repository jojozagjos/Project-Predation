#pragma once

#include <array>
#include <cstdint>
#include <string>

#include <nlohmann/json_fwd.hpp>

namespace pred
{
enum class Behavior : uint8_t;

// What the brood learns, over a match, about how to get at these particular people
class TacticLearner
{
public:
    enum Tactic : uint8_t
    {
        Charge,
        Shadow,
        LieInWait,
        GoRound,
        CallIn,
        Count
    };

    // Which tactic a behaviour is, or Count for one that is not a way of getting at somebody
    static Tactic Of(Behavior behavior);
    static const char* Name(Tactic tactic);

    // Something happened to a creature that was, just now, going about somebody this way
    void Reward(Tactic tactic, float amount);

    // How much to lean towards this tactic
    float Weight(Tactic tactic) const;
    float Value(Tactic tactic) const { return m_value[tactic]; }
    int Tries(Tactic tactic) const { return m_tries[tactic]; }

    // What these people are in the habit of, each 0 to 1 but the range
    struct Habits
    {
        float hides = 0.0f; // gets into a locker when something is about
        float lit = 0.5f;   // walks with a light on
        float runs = 0.3f;  // runs rather than walks
        float range = 9.0f; // metres, how far off they shoot from
        int shots = 0;
    };
    const Habits& Crew() const { return m_habits; }
    // Somebody moving about, so many seconds of it, with something near enough to notice
    void SawMoving(bool lit, bool running, float seconds);
    void SawHide();
    // The share of a new site's lockers found standing open, for a crew that hides so often
    static float LockersOpened(float hides);
    void SawShoot(float metres);
    // How much what they do makes a behaviour the better or the worse idea
    float Suits(Behavior behavior) const;

    void Reset();
    // Kept with the campaign
    nlohmann::json ToJson() const;
    void FromJson(const nlohmann::json& json);
    std::string Describe() const;

private:
    std::array<float, Count> m_value{};
    std::array<int, Count> m_tries{};
    Habits m_habits;
};

} // namespace pred
