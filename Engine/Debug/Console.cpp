#include "Engine/Debug/Console.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Debug/ImGuiLayer.h"

#include <imgui.h>
#include <spdlog/sinks/base_sink.h>

#include <algorithm>
#include <cstring>

namespace pred
{
namespace
{

uint32_t ColorForLevel(spdlog::level::level_enum level)
{
    switch (level)
    {
    case spdlog::level::trace:
        return 0xff707070;
    case spdlog::level::debug:
        return Console::kColorMuted;
    case spdlog::level::info:
        return Console::kColorDefault;
    case spdlog::level::warn:
        return Console::kColorWarning;
    case spdlog::level::err:
        return Console::kColorError;
    case spdlog::level::critical:
        return 0xffff50ff;
    default:
        return Console::kColorDefault;
    }
}

// Set while a line passes between the console and the log, either way: the console's own line written to the log is not printed
// by the sink a second time, and a log line the sink prints is not written to the log again (doing so re-entered the sink).
thread_local bool t_echoing = false;

class ConsoleLogSink final : public spdlog::sinks::base_sink<std::mutex>
{
public:
    explicit ConsoleLogSink(Console& console) : m_console(console) {}

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override
    {
        if (t_echoing)
        {
            return;
        }
        spdlog::memory_buf_t formatted;
        base_sink<std::mutex>::formatter_->format(msg, formatted);
        std::string text(formatted.data(), formatted.size());
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
        {
            text.pop_back();
        }
        t_echoing = true;
        m_console.Print(std::move(text), ColorForLevel(msg.level));
        t_echoing = false;
    }

    void flush_() override {}

private:
    Console& m_console;
};

std::string JoinFrom(const std::vector<std::string>& args, size_t start)
{
    std::string result;
    for (size_t i = start; i < args.size(); ++i)
    {
        if (i > start)
        {
            result += ' ';
        }
        result += args[i];
    }
    return result;
}

} // namespace

void Console::Init()
{
    RegisterBuiltins();
}

void Console::Shutdown()
{
    DetachLogSink();
    m_commands.clear();
}

void Console::RegisterCommand(std::string name, std::string description, CommandFn fn, std::string usage)
{
    if (m_commands.contains(name))
    {
        PRED_LOG_WARN(Debug, "Console command '{}' re-registered", name);
    }
    m_commands[std::move(name)] = Command{std::move(description), std::move(usage), std::move(fn)};
}

bool Console::UnregisterCommand(const std::string& name)
{
    return m_commands.erase(name) > 0;
}

bool Console::HasCommand(std::string_view name) const
{
    return m_commands.contains(std::string(name));
}

std::vector<Console::CommandInfo> Console::Commands() const
{
    std::vector<CommandInfo> result;
    result.reserve(m_commands.size());
    for (const auto& [name, command] : m_commands)
    {
        result.push_back({name, command.description, command.usage});
    }
    std::sort(result.begin(), result.end(), [](const CommandInfo& a, const CommandInfo& b) { return a.name < b.name; });
    return result;
}

std::vector<std::string> Console::Tokenize(std::string_view line)
{
    std::vector<std::string> tokens;
    std::string current;
    bool inQuotes = false;
    bool hasToken = false;
    for (const char c : line)
    {
        if (c == '"')
        {
            inQuotes = !inQuotes;
            hasToken = true;
            continue;
        }
        if (!inQuotes && (c == ' ' || c == '\t'))
        {
            if (hasToken)
            {
                tokens.push_back(current);
                current.clear();
                hasToken = false;
            }
            continue;
        }
        current += c;
        hasToken = true;
    }
    if (hasToken)
    {
        tokens.push_back(current);
    }
    return tokens;
}

void Console::Execute(std::string_view line)
{
    const std::vector<std::string> args = Tokenize(line);
    if (args.empty())
    {
        return;
    }

    Print("> " + std::string(line), kColorCommand);
    if (m_history.empty() || m_history.back() != line)
    {
        m_history.emplace_back(line);
    }
    m_historyPos = -1;

    const std::string& name = args[0];
    if (const auto it = m_commands.find(name); it != m_commands.end())
    {
        // (A command given a word where it reads a number -- std::stoull and its kind throw -- says so, rather than ending the game.)
        try
        {
            it->second.fn(args);
        }
        catch (const std::exception& error)
        {
            PrintError("'" + name + "' could not do that: " + error.what() + (it->second.usage.empty() ? std::string() : "  (" + it->second.usage + ")"));
        }
        return;
    }

    if (CVarBase* var = CVarRegistry::Instance().Find(name); var != nullptr)
    {
        if (args.size() == 1)
        {
            Print(var->Name() + " = " + var->GetString() + "  (" + CVarTypeName(var->Type()) +
                  ", default " + var->GetDefaultString() + ") " + var->Description());
        }
        else if (var->HasFlag(CVarFlags::ReadOnly))
        {
            PrintError(var->Name() + " is read-only");
        }
        else if (var->SetFromString(JoinFrom(args, 1)))
        {
            Print(var->Name() + " = " + var->GetString());
        }
        else
        {
            PrintError("Cannot parse '" + JoinFrom(args, 1) + "' as " + CVarTypeName(var->Type()));
        }
        return;
    }

    PrintError("Unknown command or cvar: " + name + "  (try 'help')");
}

void Console::Print(std::string text, uint32_t colorABGR)
{
    if (m_echoToLog && !t_echoing)
    {
        t_echoing = true;
        if (colorABGR == kColorError)
        {
            PRED_LOG_ERROR(Debug, "console: {}", text);
        }
        else if (colorABGR == kColorWarning)
        {
            PRED_LOG_WARN(Debug, "console: {}", text);
        }
        else
        {
            PRED_LOG_INFO(Debug, "console: {}", text);
        }
        t_echoing = false;
    }
    std::lock_guard lock(m_linesMutex);
    m_lines.push_back({std::move(text), colorABGR});
    while (m_lines.size() > m_maxLines)
    {
        m_lines.pop_front();
    }
    m_scrollToBottom = true;
}

void Console::Clear()
{
    std::lock_guard lock(m_linesMutex);
    m_lines.clear();
}

void Console::SetOpen(bool open)
{
    if (m_open == open)
    {
        return;
    }
    m_open = open;
    if (open)
    {
        m_reclaimFocus = true;
        m_scrollToBottom = true;
    }
}

void Console::AttachLogSink()
{
    if (m_logSink)
    {
        return;
    }
    auto sink = std::make_shared<ConsoleLogSink>(*this);
    sink->set_pattern("[%H:%M:%S] [%n] %v");
    m_logSink = sink;
    Log::AddSink(m_logSink);
}

void Console::DetachLogSink()
{
    if (m_logSink)
    {
        Log::RemoveSink(m_logSink);
        m_logSink.reset();
    }
}

void Console::Draw(int displayWidth, int displayHeight)
{
    if (!m_open)
    {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(displayWidth), static_cast<float>(displayHeight) * 0.45f));
    ImGui::SetNextWindowBgAlpha(0.94f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoScrollbar;
    // In the fixed-width font, so commands, numbers and columns line up.
    ImFont* mono = ImGuiLayer::MonoFont();
    if (mono != nullptr)
    {
        ImGui::PushFont(mono, 0.0f);
    }
    if (!ImGui::Begin("##PredationConsole", nullptr, flags))
    {
        ImGui::End();
        if (mono != nullptr)
        {
            ImGui::PopFont();
        }
        return;
    }

    const float footerHeight = ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("##ConsoleScroll", ImVec2(0.0f, -footerHeight), ImGuiChildFlags_None,
                          ImGuiWindowFlags_HorizontalScrollbar))
    {
        std::lock_guard lock(m_linesMutex);
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_lines.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                const Line& line = m_lines[static_cast<size_t>(i)];
                ImGui::PushStyleColor(ImGuiCol_Text, line.color);
                ImGui::TextUnformatted(line.text.c_str());
                ImGui::PopStyleColor();
            }
        }
        if (m_scrollToBottom || ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
        {
            ImGui::SetScrollHereY(1.0f);
        }
        m_scrollToBottom = false;
    }
    ImGui::EndChild();
    ImGui::Separator();

    const ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue |
                                           ImGuiInputTextFlags_CallbackCompletion |
                                           ImGuiInputTextFlags_CallbackEdit |
                                           ImGuiInputTextFlags_CallbackHistory;
    ImGui::PushItemWidth(-1.0f);
    if (ImGui::InputText("##ConsoleInput", m_inputBuffer, sizeof(m_inputBuffer), inputFlags,
                         &Console::TextEditCallbackStub, this))
    {
        Execute(m_inputBuffer);
        m_inputBuffer[0] = '\0';
        m_reclaimFocus = true;
    }
    ImGui::PopItemWidth();
    ImGui::SetItemDefaultFocus();
    if (m_reclaimFocus)
    {
        ImGui::SetKeyboardFocusHere(-1);
        m_reclaimFocus = false;
    }

    const ImVec2 consolePos = ImGui::GetWindowPos();
    const ImVec2 consoleSize = ImGui::GetWindowSize();
    ImGui::End();
    if (mono != nullptr)
    {
        ImGui::PopFont();
    }

    DrawSuggestions(consolePos.x, consolePos.y + consoleSize.y, consoleSize.x);
}

void Console::SetCompleter(const std::string& command, Completer completer)
{
    m_completers[command] = std::move(completer);
}

std::vector<Console::CommandInfo> Console::Suggestions(size_t& wordStart, std::string& usage) const
{
    const std::string_view line(m_inputBuffer);
    const size_t lastSpace = line.rfind(' ');
    wordStart = lastSpace == std::string_view::npos ? 0 : lastSpace + 1;
    const std::string_view typed = line.substr(wordStart);
    // Those that start with what is typed, then those with it anywhere: a half-remembered name found by any part of it.
    std::vector<CommandInfo> starting;
    std::vector<CommandInfo> within;
    const auto offer = [&](const std::string& name, const std::string& description, const std::string& help)
    {
        if (typed.empty() || name.compare(0, typed.size(), typed) == 0)
        {
            starting.push_back({name, description, help});
        }
        else if (name.find(typed) != std::string::npos)
        {
            within.push_back({name, description, help});
        }
    };
    if (wordStart == 0)
    {
        // The command's name.
        if (typed.empty())
        {
            return {};
        }
        for (const auto& [name, command] : m_commands)
        {
            offer(name, command.description, command.usage);
        }
        for (const CVarBase* var : CVarRegistry::Instance().All())
        {
            offer(var->Name(), var->Description(), std::string());
        }
    }
    else
    {
        // One of its arguments: what the command says it can be.
        const std::vector<std::string> words = Tokenize(line.substr(0, wordStart));
        if (words.empty())
        {
            return {};
        }
        if (const auto command = m_commands.find(words[0]); command != m_commands.end())
        {
            usage = command->second.usage.empty() ? command->second.description : command->second.usage;
        }
        else if (const CVarBase* var = CVarRegistry::Instance().Find(words[0]))
        {
            usage = var->Description() + " (now " + var->GetString() + ")";
        }
        if (const auto completer = m_completers.find(words[0]); completer != m_completers.end())
        {
            for (const std::string& value : completer->second(words.size()))
            {
                offer(value, std::string(), std::string());
            }
        }
        // And help, about any command.
        if (words[0] == "help" && words.size() == 1)
        {
            for (const auto& [name, command] : m_commands)
            {
                offer(name, command.description, command.usage);
            }
        }
    }
    const auto byName = [](const CommandInfo& a, const CommandInfo& b) { return a.name < b.name; };
    std::sort(starting.begin(), starting.end(), byName);
    std::sort(within.begin(), within.end(), byName);
    starting.insert(starting.end(), within.begin(), within.end());
    // (Nothing to offer once it is typed out in full.)
    if (starting.size() == 1 && starting[0].name == typed)
    {
        starting.clear();
    }
    return starting;
}

// What is being typed, matched against everything that could be typed, as it is typed: the command's name, then each of
// its arguments, with what each command does beside it and its usage over its arguments. Up and down pick one; Tab or a
// click takes it.
void Console::DrawSuggestions(float x, float y, float width)
{
    size_t wordStart = 0;
    std::string usage;
    const std::vector<CommandInfo> matches = Suggestions(wordStart, usage);
    m_shown.clear();
    if (matches.empty() && usage.empty())
    {
        m_picked = -1;
        return;
    }

    constexpr size_t kMostShown = 10;
    const size_t shown = std::min(matches.size(), kMostShown);
    for (size_t i = 0; i < shown; ++i)
    {
        m_shown.push_back(matches[i].name);
    }
    m_picked = std::min(m_picked, static_cast<int>(shown) - 1);
    const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
    const float rows = static_cast<float>(shown + (matches.size() > shown ? 1 : 0) + (usage.empty() ? 0 : 1));
    const float height = rowHeight * rows + ImGui::GetStyle().WindowPadding.y * 2.0f;

    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::SetNextWindowBgAlpha(0.94f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNavInputs;
    if (ImGui::Begin("##PredationConsoleSuggestions", nullptr, flags))
    {
        if (!usage.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kColorCommand);
            ImGui::TextUnformatted(usage.c_str());
            ImGui::PopStyleColor();
        }
        for (size_t i = 0; i < shown; ++i)
        {
            const CommandInfo& match = matches[i];
            ImGui::PushID(static_cast<int>(i));
            const bool picked = static_cast<int>(i) == m_picked;
            const bool described = !match.description.empty() || !match.usage.empty();
            const float nameWidth = described ? ImGui::GetContentRegionAvail().x * 0.28f : 0.0f;
            if (ImGui::Selectable(match.name.c_str(), picked, ImGuiSelectableFlags_AllowOverlap, ImVec2(nameWidth, 0.0f)))
            {
                std::snprintf(m_inputBuffer + wordStart, sizeof(m_inputBuffer) - wordStart, "%s ", match.name.c_str());
                m_picked = -1;
                m_reclaimFocus = true;
            }
            if (described)
            {
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, kColorMuted);
                ImGui::TextUnformatted(match.usage.empty() ? match.description.c_str() : match.usage.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PopID();
        }
        if (matches.size() > shown)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kColorMuted);
            ImGui::Text("and %zu more", matches.size() - shown);
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
}

int Console::TextEditCallbackStub(ImGuiInputTextCallbackData* data)
{
    return static_cast<Console*>(data->UserData)->TextEditCallback(data);
}

int Console::TextEditCallback(ImGuiInputTextCallbackData* data)
{
    switch (data->EventFlag)
    {
    case ImGuiInputTextFlags_CallbackEdit:
        // Typing again: nothing picked from the list until the arrows pick again.
        m_picked = -1;
        break;
    case ImGuiInputTextFlags_CallbackCompletion:
    {
        // The word under the cursor (the last on the line, as the list has it).
        const char* wordEnd = data->Buf + data->CursorPos;
        const char* wordStart = wordEnd;
        while (wordStart > data->Buf && wordStart[-1] != ' ')
        {
            --wordStart;
        }
        const std::string prefix(wordStart, static_cast<size_t>(wordEnd - wordStart));
        const auto replace = [&](const std::string& with)
        {
            data->DeleteChars(static_cast<int>(wordStart - data->Buf), static_cast<int>(wordEnd - wordStart));
            data->InsertChars(data->CursorPos, with.c_str());
        };
        // The one picked with the arrows, or the only one there is.
        if (m_picked >= 0 && m_picked < static_cast<int>(m_shown.size()))
        {
            replace(m_shown[static_cast<size_t>(m_picked)] + " ");
            m_picked = -1;
            break;
        }
        std::vector<std::string> candidates;
        for (const std::string& name : m_shown)
        {
            if (name.compare(0, prefix.size(), prefix) == 0)
            {
                candidates.push_back(name);
            }
        }
        if (candidates.empty() && m_shown.size() == 1)
        {
            candidates = m_shown; // (matched within the name, not at its start)
        }
        if (candidates.size() == 1)
        {
            replace(candidates[0] + " ");
        }
        else if (candidates.size() > 1)
        {
            // As far as they all agree; the list shows the rest.
            size_t common = candidates[0].size();
            for (const std::string& candidate : candidates)
            {
                size_t i = 0;
                while (i < common && i < candidate.size() && candidate[i] == candidates[0][i])
                {
                    ++i;
                }
                common = i;
            }
            if (common > prefix.size())
            {
                replace(candidates[0].substr(0, common));
            }
        }
        break;
    }
    case ImGuiInputTextFlags_CallbackHistory:
    {
        // With a list showing under what is being typed, the arrows go up and down it; with nothing typed (or going back
        // through what was typed before), through the history.
        if (!m_shown.empty() && data->BufTextLen > 0 && m_historyPos == -1)
        {
            const int count = static_cast<int>(m_shown.size());
            m_picked = data->EventKey == ImGuiKey_DownArrow ? (m_picked + 1) % count : (m_picked <= 0 ? count - 1 : m_picked - 1);
            break;
        }
        const int previous = m_historyPos;
        if (data->EventKey == ImGuiKey_UpArrow)
        {
            if (m_historyPos == -1)
            {
                m_historyPos = static_cast<int>(m_history.size()) - 1;
            }
            else if (m_historyPos > 0)
            {
                --m_historyPos;
            }
        }
        else if (data->EventKey == ImGuiKey_DownArrow)
        {
            if (m_historyPos != -1 && ++m_historyPos >= static_cast<int>(m_history.size()))
            {
                m_historyPos = -1;
            }
        }
        if (previous != m_historyPos)
        {
            const char* text = m_historyPos >= 0 ? m_history[static_cast<size_t>(m_historyPos)].c_str() : "";
            data->DeleteChars(0, data->BufTextLen);
            data->InsertChars(0, text);
        }
        break;
    }
    default:
        break;
    }
    return 0;
}

void Console::RegisterBuiltins()
{
    RegisterCommand(
        "help", "List commands, or describe one command",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() > 1)
            {
                const auto it = m_commands.find(args[1]);
                if (it == m_commands.end())
                {
                    PrintError("No such command: " + args[1]);
                    return;
                }
                Print(args[1] + " - " + it->second.description);
                if (!it->second.usage.empty())
                {
                    Print("  usage: " + it->second.usage, kColorMuted);
                }
                return;
            }
            Print("Commands:", kColorMuted);
            for (const CommandInfo& info : Commands())
            {
                Print("  " + info.name + " - " + info.description);
            }
            Print("Type a cvar name to read it, or '<cvar> <value>' to set it. Tab completes.", kColorMuted);
        },
        "help [command]");

    RegisterCommand("clear", "Clear the console output", [this](const std::vector<std::string>&) { Clear(); });

    RegisterCommand(
        "cvars", "List cvars, optionally filtered by prefix",
        [this](const std::vector<std::string>& args)
        {
            const std::string filter = args.size() > 1 ? args[1] : "";
            int shown = 0;
            for (const CVarBase* var : CVarRegistry::Instance().All())
            {
                if (var->HasFlag(CVarFlags::Hidden) || var->Name().compare(0, filter.size(), filter) != 0)
                {
                    continue;
                }
                std::string flags;
                if (var->HasFlag(CVarFlags::Archive))
                {
                    flags += " [archive]";
                }
                if (var->HasFlag(CVarFlags::ReadOnly))
                {
                    flags += " [readonly]";
                }
                Print("  " + var->Name() + " = " + var->GetString() + flags + "  " + var->Description(),
                      var->IsDefault() ? kColorDefault : kColorCommand);
                ++shown;
            }
            Print(std::to_string(shown) + " cvars", kColorMuted);
        },
        "cvars [prefix]");

    RegisterCommand(
        "set", "Set a cvar value",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 3)
            {
                PrintError("usage: set <cvar> <value>");
                return;
            }
            Execute(args[1] + " " + JoinFrom(args, 2));
        },
        "set <cvar> <value>");

    RegisterCommand(
        "get", "Print a cvar value",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                PrintError("usage: get <cvar>");
                return;
            }
            Execute(args[1]);
        },
        "get <cvar>");

    RegisterCommand(
        "reset", "Reset a cvar to its default",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                PrintError("usage: reset <cvar>");
                return;
            }
            CVarBase* var = CVarRegistry::Instance().Find(args[1]);
            if (var == nullptr)
            {
                PrintError("No such cvar: " + args[1]);
                return;
            }
            var->ResetToDefault();
            Print(var->Name() + " = " + var->GetString());
        },
        "reset <cvar>");

    RegisterCommand(
        "log_level", "Set log level for a category or 'all'",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 3)
            {
                PrintError("usage: log_level <category|all> <trace|debug|info|warn|error|critical|off>");
                return;
            }
            const spdlog::level::level_enum level = spdlog::level::from_str(args[2]);
            if (level == spdlog::level::off && args[2] != "off")
            {
                PrintError("Unknown log level: " + args[2]);
                return;
            }
            if (args[1] == "all")
            {
                Log::SetGlobalLevel(level);
                Print("All log categories set to " + args[2]);
                return;
            }
            LogCategory category;
            if (!ParseLogCategory(args[1], category))
            {
                PrintError("Unknown log category: " + args[1]);
                return;
            }
            Log::SetLevel(category, level);
            Print(std::string(LogCategoryName(category)) + " log level set to " + args[2]);
        },
        "log_level <category|all> <level>");

    RegisterCommand(
        "echo", "Print text", [this](const std::vector<std::string>& args) { Print(JoinFrom(args, 1)); },
        "echo <text>");
}

} // namespace pred
