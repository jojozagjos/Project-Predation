#pragma once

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

namespace pred
{

class Application;

// The game plugs into the engine loop through this interface.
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
    // Console commands run once, immediately after the game initializes. Makes headless
    // verification scriptable: position the camera, spawn things, then screenshot.
    std::vector<std::string> execCommands;
    bool showHelp = false;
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
    // The simulation held still -- no fixed steps, no physics -- while the game is paused with nobody else in it; the frame goes on
    // (the menu, the picture). Let go, it carries on from where it was, with no steps owed for the time it was held.
    void SetSimulationHeld(bool held) { m_simulationHeld = held; }
    bool SimulationHeld() const { return m_simulationHeld; }
    // While the game is getting ready, before its first frame: a loading screen saying what it is making ready (`what`) and
    // how far along it is (0 to 1), drawn now, and the window kept answering.
    void ShowLoading(const std::string& what, float progress);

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
    // Everything that makes a noise. Present whether or not the machine has a sound card: with no
    // device it takes the sounds, holds the voices, and mixes nothing.
    AudioEngine& GetAudio() { return m_audio; }

    // Reported by the game each frame so the F3 overlay can show world statistics.
    void SetEntityCount(size_t count) { m_entityCount = count; }

    double FixedStepSeconds() const { return m_fixedStep.Step(); }
    double TimeSeconds() const { return m_clock.ElapsedSeconds(); }
    uint64_t FrameIndex() const { return m_frameIndex; }

    bool IsConsoleOpen() const { return m_console.IsOpen(); }
    // Run from a script (--exec or --frames) rather than by somebody at the keyboard.
    bool IsScripted() const { return !m_commandLine.execCommands.empty() || m_commandLine.maxFrames.has_value(); }
    // True while an ImGui window is under the cursor or has keyboard focus. Game code should not
    // act on input that the debug UI is already consuming.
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
    // The loading screen (ShowLoading): what it says, how far along the step it is on began, and how far its line is drawn
    // -- eased, and creeping on while the step takes its time -- and when its step began and its last frame was drawn.
    void DrawLoading();
    std::string m_loadingWhat;
    float m_loadingAt = 0.0f;
    float m_loadingShown = 0.0f;
    double m_loadingSince = 0.0;
    double m_loadingDrawn = 0.0;
    FixedStepAccumulator m_fixedStep;
    CommandLine m_commandLine;
    // The --exec commands not yet run, and how many frames until the next one may be.
    //
    // `wait <frames>` in the list holds everything after it, so a headless run can be a little
    // script: drop a ball, let it land, then shoot it. Without it every command ran before the
    // first frame, which is before the view has turned, before a weapon is in the hand and before
    // anything has had a physics step -- so nothing that depends on the world having moved could
    // be checked without a person at the keyboard.
    std::vector<std::string> m_execQueue;
    size_t m_execNext = 0;
    int m_execWait = 0;
    // "sleep <seconds>": a wait by the clock rather than by frames, for two machines run side by side whose frame
    // rates differ -- a host and a guest scripted to meet at the same moment.
    double m_execSleepUntil = 0.0;
    void RunExecQueue();
    std::filesystem::path m_userSettingsFile;

    uint64_t m_frameIndex = 0;
    double m_frameStart = 0.0; // when the last frame's cap let go, for the next one's
    size_t m_entityCount = 0;
    int m_fixedStepsLastFrame = 0;
    bool m_simulationHeld = false;
    bool m_quitRequested = false;
    bool m_subsystemsInitialized = false;
    bool m_sdlInitialized = false;
    bool m_swallowNextGraveText = false;
};

} // namespace pred
