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

    void Reset();
    // Kept with the campaign
    nlohmann::json ToJson() const;
    void FromJson(const nlohmann::json& json);
    std::string Describe() const;

private:
    std::array<float, Count> m_value{};
    std::array<int, Count> m_tries{};
};

} // namespace pred
