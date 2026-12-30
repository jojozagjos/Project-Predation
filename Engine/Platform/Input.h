#pragma once

#include <SDL3/SDL_scancode.h>
#include <glm/vec2.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

union SDL_Event;

namespace pred
{
enum class MouseButton : uint8_t
{
    Left,
    Right,
    Middle,
    X1,
    X2,
    Count
};

// Raw keyboard/mouse state plus named actions bound from Assets/Config/input.json
class Input
{
public:
    struct Binding
    {
        enum class Kind : uint8_t
        {
            Key,
            Mouse
        };
        Kind kind = Kind::Key;
        int code = 0; // SDL_Scancode or MouseButton
    };

    void BeginFrame();
    void HandleEvent(const SDL_Event& event);
    // Lets go of any key still down here that is up on the keyboard itself: its release went to another window
    void DropReleased();
    void SetBlocked(bool keyboard, bool mouse);

    // Raw state (not affected by blocking)
    bool IsKeyDownRaw(SDL_Scancode key) const;
    bool WasKeyPressedRaw(SDL_Scancode key) const;
    bool WasKeyReleasedRaw(SDL_Scancode key) const;

    // Filtered state
    bool IsKeyDown(SDL_Scancode key) const;
    bool WasKeyPressed(SDL_Scancode key) const;
    bool IsMouseDown(MouseButton button) const;
    bool WasMousePressed(MouseButton button) const;
    bool WasMousePressedRaw(MouseButton button) const;
    glm::vec2 MouseDelta() const;
    glm::vec2 MousePosition() const;
    float WheelDelta() const;

    // Actions
    bool LoadBindings(const std::filesystem::path& file);
    // Merges a file over what is already bound
    bool MergeBindings(const std::filesystem::path& file);
    // Writes the actions named in `only` out as a bindings file
    bool SaveBindings(const std::filesystem::path& file,
                      const std::vector<std::string>& only = {}) const;
    void ClearBindings();
    void BindAction(std::string_view action, const Binding& binding);
    // Replaces everything bound to an action, its keys taken off whatever else had them
    void SetAction(std::string_view action, const std::vector<Binding>& bindings);
    bool IsActionDown(std::string_view action) const;
    // The same with a menu open, for what works through one
    bool IsActionDownRaw(std::string_view action) const;
    bool WasActionPressed(std::string_view action) const;
    bool ActionHasKey(std::string_view action, SDL_Scancode key) const;
    // An action held down for so long without its key, for the console
    void HoldAction(std::string_view action, float seconds);
    const std::unordered_map<std::string, std::vector<Binding>>& Bindings() const { return m_actions; }

    // Parses names such as "W", "F3", "Space", "Left Shift", "Grave", "Mouse1", "LMB"
    static bool ParseBinding(std::string_view name, Binding& out);
    static std::string BindingName(const Binding& binding);

private:
    std::array<bool, SDL_SCANCODE_COUNT> m_keyDown{};
    std::array<bool, SDL_SCANCODE_COUNT> m_keyPressed{};
    std::array<bool, SDL_SCANCODE_COUNT> m_keyReleased{};
    std::array<bool, static_cast<size_t>(MouseButton::Count)> m_mouseDown{};
    std::array<bool, static_cast<size_t>(MouseButton::Count)> m_mousePressed{};
    glm::vec2 m_mouseDelta{0.0f};
    glm::vec2 m_mousePosition{0.0f};
    float m_wheelDelta = 0.0f;
    bool m_keyboardBlocked = false;
    bool m_mouseBlocked = false;

    std::unordered_map<std::string, std::vector<Binding>> m_actions;

    struct HeldAction
    {
        std::chrono::steady_clock::time_point until;
        bool fresh = true;
        bool started = false;
    };
    std::unordered_map<std::string, HeldAction> m_heldActions;

    const HeldAction* Held(std::string_view action) const;
    bool BindingDown(const Binding& binding) const;
    bool BindingPressed(const Binding& binding) const;
};

} // namespace pred
