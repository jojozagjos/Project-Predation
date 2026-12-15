#pragma once

#include <cstdint>
#include <string_view>

namespace pred
{
// Toggleable debug visualization categories
enum class DebugCategory : uint8_t
{
    AI,
    Navigation,
    Perception,
    Animation,
    Physics,
    Network,
    Rendering,
    Audio,
    Player,
    // Shots: where a round was traced from, where it went, and what it found
    Combat,
    Count
};

class DebugCategories
{
public:
    static const char* Name(DebugCategory category);
    static bool Parse(std::string_view name, DebugCategory& out);
    static bool IsEnabled(DebugCategory category);
    static void SetEnabled(DebugCategory category, bool enabled);
    static void DrawImGui();
};

} // namespace pred
