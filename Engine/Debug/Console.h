#pragma once

#include <spdlog/spdlog.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct ImGuiInputTextCallbackData;

namespace pred
{
// Developer console
class Console
{
public:
    using CommandFn = std::function<void(const std::vector<std::string>& args)>;
    // What could be typed for a command's argument, for the list under the input
    using Completer = std::function<std::vector<std::string>(size_t argument)>;

    struct CommandInfo
    {
        std::string name;
        std::string description;
        std::string usage;
    };
    // The same by the words typed before it, the command's own first, kept in the order given
    using WordCompleter = std::function<std::vector<CommandInfo>(const std::vector<std::string>& words)>;

    static constexpr uint32_t kColorDefault = 0xffe6e6e6;
    static constexpr uint32_t kColorCommand = 0xff8ce6a0;
    static constexpr uint32_t kColorWarning = 0xff5ad2f0;
    static constexpr uint32_t kColorError = 0xff5a5af0;
    static constexpr uint32_t kColorMuted = 0xff8c8c8c;

    void Init();
    void Shutdown();

    void RegisterCommand(std::string name, std::string description, CommandFn fn, std::string usage = "");
    // The values a command's arguments can take, offered as they are typed
    void SetCompleter(const std::string& command, Completer completer);
    void SetWordCompleter(const std::string& command, WordCompleter completer);
    std::vector<CommandInfo> Commands() const; // sorted by name

    // Runs a command line
    void Execute(std::string_view line);

    void Print(std::string text, uint32_t colorABGR = kColorDefault);
    void PrintError(std::string text) { Print(std::move(text), kColorError); }
    void Clear();

    void Draw(int displayWidth, int displayHeight);
    bool IsOpen() const { return m_open; }
    void SetOpen(bool open);
    void Toggle() { SetOpen(!m_open); }

    // Mirrors every log line into the console
    void AttachLogSink();
    // The other way
    void SetEchoToLog(bool echo) { m_echoToLog = echo; }
    void DetachLogSink();

    static std::vector<std::string> Tokenize(std::string_view line);

private:
    struct Line
    {
        std::string text;
        uint32_t color;
    };
    struct Command
    {
        std::string description;
        std::string usage;
        CommandFn fn;
    };

    // The live list of what could be typed, drawn under the input as it is typed
    void DrawSuggestions(float x, float y, float width);
    // Everything that fits the word being typed
    std::vector<CommandInfo> Suggestions(size_t& wordStart, std::string& usage) const;
    void RegisterBuiltins();
    int TextEditCallback(ImGuiInputTextCallbackData* data);
    static int TextEditCallbackStub(ImGuiInputTextCallbackData* data);

    std::unordered_map<std::string, Command> m_commands;
    std::unordered_map<std::string, Completer> m_completers;
    std::unordered_map<std::string, WordCompleter> m_wordCompleters;
    // What the list under the input shows, and which of it is picked
    std::vector<std::string> m_shown;
    int m_picked = -1;
    std::deque<Line> m_lines;
    mutable std::mutex m_linesMutex;
    size_t m_maxLines = 4000;
    bool m_echoToLog = false;

    std::vector<std::string> m_history;
    int m_historyPos = -1;
    char m_inputBuffer[1024] = {};

    bool m_open = false;
    bool m_scrollToBottom = false;
    bool m_reclaimFocus = false;

    spdlog::sink_ptr m_logSink;
};

} // namespace pred
