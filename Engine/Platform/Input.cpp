#include "Engine/Platform/Input.h"
#include "Engine/Core/JsonText.h"

#include "Engine/Core/Log.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>

namespace pred
{
namespace
{
std::string ToLower(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

const std::unordered_map<std::string, SDL_Scancode>& KeyAliases()
{
    static const std::unordered_map<std::string, SDL_Scancode> aliases = {
        {"grave", SDL_SCANCODE_GRAVE},   {"tilde", SDL_SCANCODE_GRAVE},     {"`", SDL_SCANCODE_GRAVE},
        {"esc", SDL_SCANCODE_ESCAPE},    {"enter", SDL_SCANCODE_RETURN},    {"lshift", SDL_SCANCODE_LSHIFT},
        {"rshift", SDL_SCANCODE_RSHIFT}, {"shift", SDL_SCANCODE_LSHIFT},    {"lctrl", SDL_SCANCODE_LCTRL},
        {"rctrl", SDL_SCANCODE_RCTRL},   {"ctrl", SDL_SCANCODE_LCTRL},      {"lalt", SDL_SCANCODE_LALT},
        {"ralt", SDL_SCANCODE_RALT},     {"alt", SDL_SCANCODE_LALT},        {"space", SDL_SCANCODE_SPACE},
        {"tab", SDL_SCANCODE_TAB},       {"backspace", SDL_SCANCODE_BACKSPACE},
    };
    return aliases;
}

const std::unordered_map<std::string, MouseButton>& MouseAliases()
{
    static const std::unordered_map<std::string, MouseButton> aliases = {
        {"mouse1", MouseButton::Left},  {"mouse2", MouseButton::Right}, {"mouse3", MouseButton::Middle},
        {"mouse4", MouseButton::X1},    {"mouse5", MouseButton::X2},    {"lmb", MouseButton::Left},
        {"rmb", MouseButton::Right},    {"mmb", MouseButton::Middle},   {"leftmouse", MouseButton::Left},
        {"rightmouse", MouseButton::Right},
    };
    return aliases;
}

MouseButton FromSdlButton(uint8_t button)
{
    switch (button)
    {
    case SDL_BUTTON_LEFT:
        return MouseButton::Left;
    case SDL_BUTTON_RIGHT:
        return MouseButton::Right;
    case SDL_BUTTON_MIDDLE:
        return MouseButton::Middle;
    case SDL_BUTTON_X1:
        return MouseButton::X1;
    case SDL_BUTTON_X2:
        return MouseButton::X2;
    default:
        return MouseButton::Count;
    }
}

} // namespace

void Input::BeginFrame()
{
    m_keyPressed.fill(false);
    m_keyReleased.fill(false);
    m_mousePressed.fill(false);
    m_mouseDelta = glm::vec2(0.0f);
    m_wheelDelta = 0.0f;
    // Pressed for one whole frame
    for (auto it = m_heldActions.begin(); it != m_heldActions.end();)
    {
        HeldAction& held = it->second;
        held.fresh = !held.started;
        held.started = true;
        it = !held.fresh && std::chrono::steady_clock::now() >= held.until ? m_heldActions.erase(it) : std::next(it);
    }
}

void Input::HoldAction(std::string_view action, float seconds)
{
    HeldAction& held = m_heldActions[std::string(action)];
    held = {};
    held.until = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
}

const Input::HeldAction* Input::Held(std::string_view action) const
{
    const auto it = m_heldActions.find(std::string(action));
    return it != m_heldActions.end() && it->second.started ? &it->second : nullptr;
}

void Input::HandleEvent(const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_EVENT_KEY_DOWN:
    {
        const SDL_Scancode code = event.key.scancode;
        if (code > SDL_SCANCODE_UNKNOWN && code < SDL_SCANCODE_COUNT && !event.key.repeat)
        {
            m_keyDown[code] = true;
            m_keyPressed[code] = true;
        }
        break;
    }
    case SDL_EVENT_KEY_UP:
    {
        const SDL_Scancode code = event.key.scancode;
        if (code > SDL_SCANCODE_UNKNOWN && code < SDL_SCANCODE_COUNT)
        {
            m_keyDown[code] = false;
            m_keyReleased[code] = true;
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        m_mouseDelta += glm::vec2(event.motion.xrel, event.motion.yrel);
        m_mousePosition = glm::vec2(event.motion.x, event.motion.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    {
        const MouseButton button = FromSdlButton(event.button.button);
        if (button != MouseButton::Count)
        {
            m_mouseDown[static_cast<size_t>(button)] = true;
            m_mousePressed[static_cast<size_t>(button)] = true;
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        const MouseButton button = FromSdlButton(event.button.button);
        if (button != MouseButton::Count)
        {
            m_mouseDown[static_cast<size_t>(button)] = false;
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        m_wheelDelta += event.wheel.y;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        // Keys released while unfocused never arrive
        m_keyDown.fill(false);
        m_mouseDown.fill(false);
        break;
    default:
        break;
    }
}

void Input::DropReleased()
{
#ifdef _WIN32
    const auto held = [](SDL_Scancode code) -> std::optional<bool>
    {
        int key = 0;
        switch (code)
        {
        case SDL_SCANCODE_LALT: key = VK_LMENU; break;
        case SDL_SCANCODE_RALT: key = VK_RMENU; break;
        case SDL_SCANCODE_LCTRL: key = VK_LCONTROL; break;
        case SDL_SCANCODE_RCTRL: key = VK_RCONTROL; break;
        case SDL_SCANCODE_LSHIFT: key = VK_LSHIFT; break;
        case SDL_SCANCODE_RSHIFT: key = VK_RSHIFT; break;
        case SDL_SCANCODE_SPACE: key = VK_SPACE; break;
        case SDL_SCANCODE_TAB: key = VK_TAB; break;
        default:
        {
            // Letters and numbers by what the keyboard's own layout has there
            const SDL_Keycode at = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
            if (at >= 'a' && at <= 'z')
            {
                key = static_cast<int>(at) - 'a' + 'A';
            }
            else if (at >= '0' && at <= '9')
            {
                key = static_cast<int>(at);
            }
            break;
        }
        }
        return key != 0 ? std::optional<bool>((GetAsyncKeyState(key) & 0x8000) != 0) : std::nullopt;
    };
    for (size_t i = 0; i < m_keyDown.size(); ++i)
    {
        // Pressed only this frame, it may be a tap already over
        if (!m_keyDown[i] || m_keyPressed[i])
        {
            continue;
        }
        const auto code = static_cast<SDL_Scancode>(i);
        if (!held(code).value_or(true))
        {
            m_keyDown[i] = false;
            m_keyReleased[i] = true;
            PRED_LOG_INFO(Engine, "{} was let go of outside the window", SDL_GetScancodeName(code));
        }
    }
#endif
}

void Input::SetBlocked(bool keyboard, bool mouse)
{
    m_keyboardBlocked = keyboard;
    m_mouseBlocked = mouse;
}

bool Input::IsKeyDownRaw(SDL_Scancode key) const
{
    return key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT && m_keyDown[key];
}

bool Input::WasKeyPressedRaw(SDL_Scancode key) const
{
    return key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT && m_keyPressed[key];
}

bool Input::WasKeyReleasedRaw(SDL_Scancode key) const
{
    return key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT && m_keyReleased[key];
}

bool Input::IsKeyDown(SDL_Scancode key) const
{
    return !m_keyboardBlocked && IsKeyDownRaw(key);
}

bool Input::WasKeyPressed(SDL_Scancode key) const
{
    return !m_keyboardBlocked && WasKeyPressedRaw(key);
}

bool Input::IsMouseDown(MouseButton button) const
{
    return !m_mouseBlocked && button != MouseButton::Count && m_mouseDown[static_cast<size_t>(button)];
}

// Ignoring the block, for the one caller that has to see a click while a settings window has the mouse
bool Input::WasMousePressedRaw(MouseButton button) const
{
    return button != MouseButton::Count && m_mousePressed[static_cast<size_t>(button)];
}

bool Input::WasMousePressed(MouseButton button) const
{
    return !m_mouseBlocked && button != MouseButton::Count && m_mousePressed[static_cast<size_t>(button)];
}

glm::vec2 Input::MouseDelta() const
{
    return m_mouseBlocked ? glm::vec2(0.0f) : m_mouseDelta;
}

glm::vec2 Input::MousePosition() const
{
    return m_mousePosition;
}

float Input::WheelDelta() const
{
    return m_mouseBlocked ? 0.0f : m_wheelDelta;
}

void Input::SetAction(std::string_view action, const std::vector<Binding>& bindings)
{
    const std::string key(action);
    if (bindings.empty())
    {
        m_actions[key].clear();
        return;
    }
    for (auto& [other, theirs] : m_actions)
    {
        if (other != key)
        {
            std::erase_if(theirs, [&](const Binding& each) { return std::any_of(bindings.begin(), bindings.end(), [&](const Binding& mine) { return mine.kind == each.kind && mine.code == each.code; }); });
        }
    }
    m_actions[key] = bindings;
}

bool Input::SaveBindings(const std::filesystem::path& file,
                         const std::vector<std::string>& only) const
{
    nlohmann::json actions = nlohmann::json::object();
    for (const auto& [action, bindings] : m_actions)
    {
        if (!only.empty() && std::find(only.begin(), only.end(), action) == only.end())
        {
            continue;
        }
        nlohmann::json names = nlohmann::json::array();
        for (const Binding& binding : bindings)
        {
            names.push_back(BindingName(binding));
        }
        actions[action] = std::move(names);
    }

    nlohmann::json root;
    root["actions"] = std::move(actions);

    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream stream(file, std::ios::trunc);
    if (!stream.is_open())
    {
        PRED_LOG_ERROR(Platform, "Could not write input bindings to {}", file.string());
        return false;
    }
    stream << JsonText(root);
    PRED_LOG_INFO(Platform, "Saved {} rebound action(s) to {}", root["actions"].size(), file.string());
    return true;
}

bool Input::MergeBindings(const std::filesystem::path& file)
{
    std::ifstream stream(file);
    if (!stream.is_open())
    {
        return false;
    }
    const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false, true);
    if (json.is_discarded() || !json.is_object() || !json.contains("actions") ||
        !json["actions"].is_object())
    {
        PRED_LOG_WARN(Platform, "Ignoring malformed input overrides at {}", file.string());
        return false;
    }
    int changed = 0;
    for (const auto& [action, keys] : json["actions"].items())
    {
        if (!keys.is_array())
        {
            continue;
        }
        // The file replaces this action outright
        std::vector<Binding> bindings;
        for (const auto& keyName : keys)
        {
            Binding binding;
            if (keyName.is_string() && ParseBinding(keyName.get<std::string>(), binding))
            {
                bindings.push_back(binding);
            }
        }
        SetAction(action, bindings);
        ++changed;
    }
    PRED_LOG_INFO(Platform, "Applied {} rebound action(s) from {}", changed, file.string());
    return true;
}

bool Input::LoadBindings(const std::filesystem::path& file)
{
    std::ifstream stream(file);
    if (!stream.is_open())
    {
        PRED_LOG_ERROR(Platform, "Input bindings file not found: {}", file.string());
        return false;
    }
    const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false, true);
    if (json.is_discarded() || !json.is_object() || !json.contains("actions") || !json["actions"].is_object())
    {
        PRED_LOG_ERROR(Platform, "Input bindings file is invalid (expected {{\"actions\": {{...}}}}): {}",
                       file.string());
        return false;
    }

    ClearBindings();
    int bound = 0;
    int failed = 0;
    for (const auto& [action, keys] : json["actions"].items())
    {
        if (!keys.is_array())
        {
            PRED_LOG_WARN(Platform, "Input action '{}' must be an array of key names", action);
            ++failed;
            continue;
        }
        for (const auto& keyName : keys)
        {
            Binding binding;
            if (keyName.is_string() && ParseBinding(keyName.get<std::string>(), binding))
            {
                BindAction(action, binding);
                ++bound;
            }
            else
            {
                PRED_LOG_WARN(Platform, "Input action '{}': unknown key name '{}'", action, keyName.dump());
                ++failed;
            }
        }
    }
    PRED_LOG_INFO(Platform, "Loaded input bindings from {} ({} bindings, {} problems)", file.string(), bound,
                  failed);
    return failed == 0;
}

void Input::ClearBindings()
{
    m_actions.clear();
}

void Input::BindAction(std::string_view action, const Binding& binding)
{
    m_actions[std::string(action)].push_back(binding);
}

bool Input::IsActionDown(std::string_view action) const
{
    if (Held(action) != nullptr)
    {
        return true;
    }
    const auto it = m_actions.find(std::string(action));
    if (it == m_actions.end())
    {
        return false;
    }
    return std::any_of(it->second.begin(), it->second.end(), [this](const Binding& b) { return BindingDown(b); });
}

bool Input::IsActionDownRaw(std::string_view action) const
{
    const auto it = m_actions.find(std::string(action));
    return it != m_actions.end() && std::any_of(it->second.begin(), it->second.end(),
                                                [this](const Binding& b)
                                                {
                                                    return b.kind == Binding::Kind::Key ? IsKeyDownRaw(static_cast<SDL_Scancode>(b.code))
                                                                                        : static_cast<size_t>(b.code) < m_mouseDown.size() && m_mouseDown[static_cast<size_t>(b.code)];
                                                });
}

bool Input::WasActionPressed(std::string_view action) const
{
    if (const HeldAction* held = Held(action); held != nullptr && held->fresh)
    {
        return true;
    }
    const auto it = m_actions.find(std::string(action));
    if (it == m_actions.end())
    {
        return false;
    }
    return std::any_of(it->second.begin(), it->second.end(), [this](const Binding& b) { return BindingPressed(b); });
}

bool Input::ActionHasKey(std::string_view action, SDL_Scancode key) const
{
    const auto it = m_actions.find(std::string(action));
    if (it == m_actions.end())
    {
        return false;
    }
    return std::any_of(it->second.begin(), it->second.end(),
                       [key](const Binding& b) { return b.kind == Binding::Kind::Key && b.code == key; });
}

bool Input::ParseBinding(std::string_view name, Binding& out)
{
    const std::string lower = ToLower(name);
    if (lower.empty())
    {
        return false;
    }

    if (const auto mouse = MouseAliases().find(lower); mouse != MouseAliases().end())
    {
        out.kind = Binding::Kind::Mouse;
        out.code = static_cast<int>(mouse->second);
        return true;
    }
    if (const auto alias = KeyAliases().find(lower); alias != KeyAliases().end())
    {
        out.kind = Binding::Kind::Key;
        out.code = alias->second;
        return true;
    }

    const SDL_Scancode code = SDL_GetScancodeFromName(std::string(name).c_str());
    if (code == SDL_SCANCODE_UNKNOWN)
    {
        return false;
    }
    out.kind = Binding::Kind::Key;
    out.code = code;
    return true;
}

std::string Input::BindingName(const Binding& binding)
{
    if (binding.kind == Binding::Kind::Mouse)
    {
        return "Mouse" + std::to_string(binding.code + 1);
    }
    const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(binding.code));
    return (name != nullptr && *name != '\0') ? name : "Unknown";
}

bool Input::BindingDown(const Binding& binding) const
{
    return binding.kind == Binding::Kind::Key ? IsKeyDown(static_cast<SDL_Scancode>(binding.code))
                                              : IsMouseDown(static_cast<MouseButton>(binding.code));
}

bool Input::BindingPressed(const Binding& binding) const
{
    return binding.kind == Binding::Kind::Key ? WasKeyPressed(static_cast<SDL_Scancode>(binding.code))
                                              : WasMousePressed(static_cast<MouseButton>(binding.code));
}

} // namespace pred
