#pragma once

#include "Engine/LoadingPicture.h"
#include "Engine/Assets/FileWatcher.h"
#include "Engine/Core/Time.h"
#include "Engine/Debug/Console.h"
#include "Engine/Debug/DebugOverlay.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Audio/AudioEngine.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Platform/Input.h"
#include "Engine/Platform/Window.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/Render/SkyRenderer.h"
#include "Engine/Render/PostProcess.h"
#include "Engine/Render/ShaderLibrary.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

union SDL_Event;

struct ImDrawList;

namespace pred
{
class Application;

// The game plugs into the engine loop through this interface
class Game
{
public:
    virtual ~Game() = default;

    virtual bool OnInit(Application& app) = 0;
    virtual void OnShutdown() {}

    virtual void OnEvent(const SDL_Event& event) {}
    virtual void OnFixedUpdate(double fixedDt) {}
    virtual void OnUpdate(double dt, double alpha) {}
    virtual void OnRender() {}
    virtual void OnImGui() {}
};

struct CommandLine
{
    std::filesystem::path assetsDir;
    std::optional<int> maxFrames;
    std::filesystem::path screenshotPath;
    std::optional<std::string> backend;
    std::optional<std::string> logLevel;
    std::vector<std::pair<std::string, std::string>> overrides;
    // Console commands run once, immediately after the game initializes
    std::vector<std::string> execCommands;
    bool showHelp = false;
    bool hidden = false;
    bool noWindowFocus = false;

    static CommandLine Parse(int argc, char** argv);
    static const char* Usage();
};

class Application
{
public:
    Application();
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    int Run(Game& game, int argc, char** argv);
    void RequestQuit() { m_quitRequested = true; }
    // The simulation held still
    void SetSimulationHeld(bool held) { m_simulationHeld = held; }
    // A loading of some kind from the beginning: how long the last of its kind took is how fast its line goes
    void StartLoading(const std::string& kind);
    bool Loading() const { return !m_loadingKind.empty(); }
    // While the game is getting ready; at 1 the line is run out to its end before this returns
    void ShowLoading(const std::string& what, float progress);
    // The game's own frames again, with the picture painted over them until the line is out (PaintLoading)
    void CarryLoadingOn();
    // The line taken on in one of those frames, to its end or as far as it should be by now. True once it is all the way
    bool RunLoading(float seconds, bool out);
    // Where it says it is going, from the next one on
    void SetLoadingPlace(LoadingPlace place) { m_loadingPicture.Set(std::move(place)); }
    // How it looks, over whatever is drawn; `doing` instead of what it last said
    void PaintLoading(ImDrawList* draw, const char* doing = nullptr, float progress = -1.0f);
    // Run once this frame is done with, before the next
    void BetweenFrames(std::function<void()> work) { m_between = std::move(work); }

    Window& GetWindow() { return m_window; }
    Input& GetInput() { return m_input; }
    Renderer& GetRenderer() { return m_renderer; }
    ShaderLibrary& GetShaders() { return m_shaders; }
    DebugDraw& GetDebugDraw() { return m_debugDraw; }
    Console& GetConsole() { return m_console; }
    FileWatcher& GetFileWatcher() { return m_fileWatcher; }
    MeshLibrary& GetMeshes() { return m_meshes; }
    TextureLibrary& GetTextures() { return m_textures; }
    SceneRenderer& GetSceneRenderer() { return m_sceneRenderer; }
    SkyRenderer& GetSkyRenderer() { return m_skyRenderer; }
    PostProcess& GetPostProcess() { return m_postProcess; }
    PhysicsWorld& GetPhysics() { return m_physics; }
    // Everything that makes a noise
    AudioEngine& GetAudio() { return m_audio; }

    // Reported by the game each frame so the F3 overlay can show world statistics
    void SetEntityCount(size_t count) { m_entityCount = count; }

    uint64_t FrameIndex() const { return m_frameIndex; }

    bool IsConsoleOpen() const { return m_console.IsOpen(); }
    // Run from a script (--exec or --frames)
    // Nothing was saved of the player's settings yet
    bool FirstRun() const { return m_firstRun; }
    bool IsScripted() const { return !m_commandLine.execCommands.empty() || m_commandLine.maxFrames.has_value(); }
    // True while an ImGui window is under the cursor or has keyboard focus
    bool IsUiCapturingMouse() const;
    bool IsUiCapturingKeyboard() const;
    bool IsOverlayVisible() const;
    void SetOverlayVisible(bool visible);
    const DebugOverlay& GetOverlay() const { return m_overlay; }

    void ReloadConfig();
    void TakeScreenshot(const std::filesystem::path& pngPath);

private:
    bool InitSubsystems(const CommandLine& commandLine);
    void ShutdownSubsystems();
    void PumpEvents(Game& game);
    bool HandleHotkey(const SDL_Event& event);
    void RegisterCoreCommands();
    void ApplyCommandLineOverrides();

    Window m_window;
    Input m_input;
    Renderer m_renderer;
    ShaderLibrary m_shaders;
    MeshLibrary m_meshes;
    TextureLibrary m_textures;
    SceneRenderer m_sceneRenderer;
    SkyRenderer m_skyRenderer;
    PostProcess m_postProcess;
    AudioEngine m_audio;
    PhysicsWorld m_physics;
    DebugDraw m_debugDraw;
    ImGuiLayer m_imgui;
    Console m_console;
    DebugOverlay m_overlay;
    FileWatcher m_fileWatcher;

    FrameClock m_clock;
    // The loading screen (ShowLoading)
    void DrawLoading();
    std::function<void()> m_between;
    LoadingPicture m_loadingPicture;
    std::string m_loadingWhat;
    // How far the line should be, and how long the last of this kind took (0 not known)
    float LoadingGoal() const;
    void KeepLoadingTime();
    std::string m_loadingKind;
    double m_loadingBegan = 0.0;
    double m_loadingUsual = 0.0;
    double m_loadingLongest = 0.0; // between two pictures
    float m_loadingAt = 0.0f;
    float m_loadingShown = 0.0f;
    double m_loadingSince = 0.0;
    double m_loadingDrawn = 0.0;
    double m_loadingPainted = 0.0;
    FixedStepAccumulator m_fixedStep;
    CommandLine m_commandLine;
    std::vector<std::string> m_execQueue;
    size_t m_execNext = 0;
    int m_execWait = 0;
    // "sleep <seconds>"
    double m_execSleepUntil = 0.0;
    void RunExecQueue();
    std::filesystem::path m_userSettingsFile;
    bool m_firstRun = false;

    uint64_t m_frameIndex = 0;
    double m_frameStart = 0.0;
    size_t m_entityCount = 0;
    int m_fixedStepsLastFrame = 0;
    bool m_simulationHeld = false;
    bool m_quitRequested = false;
    bool m_subsystemsInitialized = false;
    bool m_sdlInitialized = false;
    bool m_swallowNextGraveText = false;
};

} // namespace pred
