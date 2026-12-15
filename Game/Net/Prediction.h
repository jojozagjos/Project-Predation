#pragma once

#include "Game/Player/PlayerTypes.h"

#include <cstdint>
#include <vector>

namespace pred
{
// One tick the client ran before the host had seen it, kept so it can be run again
struct PredictedTick
{
    uint32_t sequence = 0;
    PlayerInput input;
    PlayerState state;
};

// The client's record of what it guessed
class PredictionBuffer
{
public:
    // Two seconds at 60 Hz
    static constexpr size_t kCapacity = 128;

    void Clear();

    void Record(uint32_t sequence, const PlayerInput& input, const PlayerState& state);

    // What the client thought it would be at that tick
    const PredictedTick* Find(uint32_t sequence) const;

    // Overwrites the remembered result of a tick after it has been replayed
    void UpdateState(uint32_t sequence, const PlayerState& state);

    // Everything strictly after `sequence`, oldest first
    std::vector<PredictedTick> After(uint32_t sequence) const;

    // Forgets everything up to and including `sequence`
    void DropTo(uint32_t sequence);

    size_t Size() const { return m_ticks.size(); }
    bool Empty() const { return m_ticks.empty(); }
    uint32_t OldestSequence() const;
    uint32_t NewestSequence() const;

private:
    // Kept in ascending sequence order, oldest at the front
    std::vector<PredictedTick> m_ticks;
};

// How far the host and the client are allowed to differ before it is worth correcting
struct ReconciliationSettings
{
    // Below this the guess counts as right
    float positionTolerance = 0.03f;
    // Past this the client has diverged so far that smoothing would look worse than a snap
    float snapDistance = 2.0f;
    // How quickly the leftover visual error is blended away, per second
    float errorDecayRate = 12.0f;
};

struct ReconciliationResult
{
    bool corrected = false;
    bool snapped = false;
    float errorDistance = 0.0f;
    uint32_t replayedTicks = 0;
};

} // namespace pred
