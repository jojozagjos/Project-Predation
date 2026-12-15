#include "Engine/Application.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Config.h"
#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Core/SystemInfo.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Debug/FrameStats.h"

#include <SDL3/SDL.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <string_view>

namespace pred
{
namespace
{

CVar<int> cv_fixedHz{"app.fixed_hz", 60, "Fixed simulation tick rate in Hz"};
CVar<int> cv_maxFrames{"app.max_frames", 0, "Exit after this many frames (0 = run until closed)"};
CVar<float> cv_timeScale{"app.time_scale", 1.0f, "How fast the game's time runs (0.05 to 4): slowed right down, to watch a movement through frame by frame"};
CVar<int> cv_width{"r.width", 1600, "Window width", CVarFlags::Archive};
CVar<int> cv_height{"r.height", 900, "Window height", CVarFlags::Archive};
CVar<bool> cv_fullscreen{"r.fullscreen", false, "Fullscreen window (applied at startup)", CVarFlags::Archive};
CVar<bool> cv_vsync{"r.vsync", true, "Vertical sync", CVarFlags::Archive};
CVar<int> cv_msaa{"r.msaa", 0, "MSAA samples: 0, 2, 4, 8, 16", CVarFlags::Archive};
// A cap on the frame rate, 0 for none. With v-sync off an uncapped game renders as fast as it can, which
// is a hot, loud machine drawing frames nobody's screen can show.
CVar<int> cv_maxFps{"r.max_fps", 0, "Most frames a second, 0 for no limit", CVarFlags::Archive};
CVar<bool> cv_muteUnfocused{"audio.mute_unfocused", false, "Silence the game while its window is behind another",
                            CVarFlags::Archive};
CVar<std::string> cv_backend{"r.backend", "auto", "Render backend: auto, dx11, dx12, vulkan, opengl",
                             CVarFlags::Archive};
CVar<bool> cv_renderDebug{"r.debug", false, "Enable graphics API validation (slow, applied at startup)"};
CVar<bool> cv_bgfxStats{"r.bgfx_stats", false, "Show bgfx's built-in statistics text"};
CVar<bool> cv_overlay{"debug.overlay", false, "Show the F3 debug overlay"};
CVar<bool> cv_physicsEnabled{"physics.enabled", true, "Step the physics simulation"};
CVar<int> cv_physicsSteps{"physics.collision_steps", 1, "Jolt collision steps per simulation tick"};
CVar<float> cv_audioVolume{"audio.volume", 0.8f, "How loud everything is, 0 to 1", CVarFlags::Archive};
CVar<int> cv_audioRate{"audio.sample_rate", 48000, "Output sample rate in Hz", CVarFlags::Archive};

std::string TimestampForFile()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y%m%d-%H%M%S", &local);
    return buffer;
}

} // namespace

// ---------------------------------------------------------------------------
// Command line
// ---------------------------------------------------------------------------

const char* CommandLine::Usage()
{
    return "Project Predation\n"
           "  --assets <dir>        Use this Assets directory\n"
           "  --frames <n>          Exit after n frames (useful for automated checks)\n"
           "  --screenshot <file>   Save a PNG screenshot before exiting (with --frames, use n >= 4)\n"
           "  --backend <name>      auto | dx11 | dx12 | vulkan | opengl\n"
           "  --log-level <level>   trace | debug | info | warn | error | critical | off\n"
           "  --set <cvar>=<value>  Override a cvar (repeatable)\n"
           "  +<cvar> <value>       Same as --set\n"
           "  --exec \"<command>\"    Run a console command at startup (repeatable).\n"
           "                        \"wait <frames>\" holds the ones after it that long\n"
           "  --help                Show this text\n";
}

CommandLine CommandLine::Parse(int argc, char** argv)
{
    CommandLine result;
    auto nextValue = [&](int& i) -> const char* { return (i + 1 < argc) ? argv[++i] : nullptr; };

    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h" || arg == "/?")
        {
            result.showHelp = true;
        }
        else if (arg == "--assets")
        {
            if (const char* value = nextValue(i))
            {
                result.assetsDir = value;
            }
        }
        else if (arg == "--frames")
        {
            if (const char* value = nextValue(i))
            {
                result.maxFrames = std::atoi(value);
            }
        }
        else if (arg == "--screenshot")
        {
            if (const char* value = nextValue(i))
            {
                result.screenshotPath = value;
            }
        }
        else if (arg == "--backend")
        {
            if (const char* value = nextValue(i))
            {
                result.backend = value;
            }
        }
        else if (arg == "--log-level")
        {
            if (const char* value = nextValue(i))
            {
                result.logLevel = value;
            }
        }
        else if (arg == "--set")
        {
            if (const char* value = nextValue(i))
            {
                const std::string_view text = value;
                const size_t eq = text.find('=');
                if (eq != std::string_view::npos)
                {
                    result.overrides.emplace_back(std::string(text.substr(0, eq)), std::string(text.substr(eq + 1)));
                }
                else
                {
                    std::fprintf(stderr, "--set expects <cvar>=<value>, got '%s'\n", value);
                }
            }
        }
        else if (arg == "--exec")
        {
            if (const char* value = nextValue(i))
            {
                result.execCommands.emplace_back(value);
            }
        }
        else if (!arg.empty() && arg[0] == '+')
        {
            if (const char* value = nextValue(i))
            {
                result.overrides.emplace_back(std::string(arg.substr(1)), std::string(value));
            }
        }
        else
        {
            std::fprintf(stderr, "Unknown argument: %s\n", argv[i]);
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Application
// ---------------------------------------------------------------------------

Application::Application() = default;

Application::~Application()
{
    ShutdownSubsystems();
}

int Application::Run(Game& game, int argc, char** argv)
{
    m_commandLine = CommandLine::Parse(argc, argv);
    if (m_commandLine.showHelp)
    {
        std::printf("%s", CommandLine::Usage());
        return 0;
    }

    Paths::Init(argc > 0 ? argv[0] : nullptr, m_commandLine.assetsDir);

    Log::InitOptions logOptions;
    logOptions.logFile = Paths::UserDataDir() / "Logs" / "predation.log";
    Log::Init(logOptions);
    if (m_commandLine.logLevel)
    {
        Log::SetGlobalLevel(spdlog::level::from_str(*m_commandLine.logLevel));
    }

    // Which of the two builds this is, said once and in the log, because the difference is invisible
    // from the outside until somebody goes looking for a menu entry that is not there.
#if PRED_DEV_TOOLS
    PRED_LOG_INFO(Engine, "Project Predation {} ({}) starting (developer build)", BuildInfo::Label(), BuildInfo::Commit());
#else
    PRED_LOG_INFO(Engine, "Project Predation {} ({}) starting (shipping build)", BuildInfo::Label(), BuildInfo::Commit());
#endif
    PRED_LOG_INFO(Engine, "Paths: {}", Paths::Describe());
    SystemInfo::PreferThisProcess();
    PRED_LOG_INFO(Engine, "CPU: {} ({} threads), RAM {:.1f} GB", SystemInfo::CpuName(), SystemInfo::HardwareThreads(),
                  static_cast<double>(SystemInfo::TotalPhysicalMemoryBytes()) / (1024.0 * 1024.0 * 1024.0));

    m_userSettingsFile = Paths::UserDataDir() / "settings.json";
    Config::LoadFile(Paths::AssetsRoot() / "Config" / "defaults.json");
    Config::LoadFile(m_userSettingsFile);
    ApplyCommandLineOverrides();
    if (m_commandLine.maxFrames)
    {
        cv_maxFrames.Set(*m_commandLine.maxFrames);
    }

    if (!InitSubsystems(m_commandLine))
    {
        PRED_LOG_CRITICAL(Engine, "Subsystem initialization failed");
        ShutdownSubsystems();
        Log::Shutdown();
        return 1;
    }

    if (!game.OnInit(*this))
    {
        PRED_LOG_CRITICAL(Engine, "Game initialization failed");
        ShutdownSubsystems();
        Log::Shutdown();
        return 1;
    }

    m_execQueue = m_commandLine.execCommands;
    m_console.SetEchoToLog(!m_execQueue.empty());
    m_execNext = 0;
    m_execWait = 0;
    RunExecQueue();

    PRED_LOG_INFO(Engine, "Entering main loop");
    FrameStats& stats = FrameStats::Instance();
    bool screenshotRequested = false;

    while (!m_quitRequested)
    {
        stats.BeginFrame();
        const double dt = m_clock.Tick() * static_cast<double>(std::clamp(cv_timeScale.Get(), 0.05f, 4.0f));
        RunExecQueue();

        {
            PRED_PROFILE_SCOPE("Events");
            PumpEvents(game);
        }
        if (m_quitRequested)
        {
            break;
        }

        {
            PRED_PROFILE_SCOPE("FixedUpdate");
            m_fixedStep.SetStep(1.0 / static_cast<double>(std::max(1, cv_fixedHz.Get())));
            m_fixedStepsLastFrame = m_fixedStep.Accumulate(m_simulationHeld ? 0.0 : dt);
            for (int i = 0; i < m_fixedStepsLastFrame; ++i)
            {
                // Gameplay decides first, then physics resolves what it asked for. Both run at the
                // fixed rate so the simulation stays reproducible and network-predictable.
                game.OnFixedUpdate(m_fixedStep.Step());
                if (cv_physicsEnabled.Get())
                {
                    PRED_PROFILE_SCOPE("Fixed: physics");
                    m_physics.Step(static_cast<float>(m_fixedStep.Step()));
                }
            }
        }

        {
            PRED_PROFILE_SCOPE("Update");
            game.OnUpdate(dt, m_fixedStep.Alpha());
        }

        const int maxFrames = cv_maxFrames.Get();
        if (maxFrames > 0 && !m_commandLine.screenshotPath.empty() && !screenshotRequested &&
            m_frameIndex + 2 >= static_cast<uint64_t>(maxFrames))
        {
            TakeScreenshot(m_commandLine.screenshotPath);
            screenshotRequested = true;
        }

        size_t debugLines = 0;
        {
            PRED_PROFILE_SCOPE("Render");
            // Into post-processing's target when it has one, and finished onto the screen by it after.
            const bgfx::FrameBufferHandle sceneTarget =
                m_postProcess.Prepare(m_renderer.Width(), m_renderer.Height(), m_renderer.Msaa());
            m_renderer.SetSceneTarget(sceneTarget);
            m_sceneRenderer.SetLinearOutput(bgfx::isValid(sceneTarget));
            m_skyRenderer.SetLinearOutput(bgfx::isValid(sceneTarget));
            m_renderer.BeginFrame();
            game.OnRender();
            debugLines = m_debugDraw.PendingLineCount();
            m_debugDraw.Flush(Renderer::kViewDebug);
            m_postProcess.Apply(static_cast<float>(m_clock.ElapsedSeconds()), m_renderer.OriginBottomLeft());
        }

        {
            PRED_PROFILE_SCOPE("ImGui");
            m_imgui.BeginFrame();
            if (cv_overlay.Get())
            {
                DebugOverlay::Info info;
                info.renderer = &m_renderer;
                info.stats = &stats;
                info.fixedStepsLastFrame = m_fixedStepsLastFrame;
                info.fixedStepHz = 1.0 / m_fixedStep.Step();
                info.droppedFixedTime = m_fixedStep.DroppedTimeLastFrame();
                info.entityCount = m_entityCount;
                info.debugLineCount = debugLines;
                info.meshesDrawn = m_sceneRenderer.LastStats().meshesSubmitted;
                info.trianglesDrawn = m_sceneRenderer.LastStats().trianglesSubmitted;
                info.physicsBodies = m_physics.GetStats().bodyCount;
                info.physicsActiveBodies = m_physics.GetStats().activeBodyCount;
                info.physicsStepMs = m_physics.GetStats().lastStepMs;
                info.physicsEnabled = cv_physicsEnabled.Get();
                m_overlay.Draw(info);
            }
            // (In the interface's own units, scaled with the window -- ImGuiLayer -- not the window's pixels.)
            const ImVec2 shown = ImGui::GetIO().DisplaySize;
            m_console.Draw(static_cast<int>(shown.x), static_cast<int>(shown.y));
            game.OnImGui();
            m_imgui.EndFrame();
        }

        {
            PRED_PROFILE_SCOPE("Present");
            m_renderer.EndFrame();
        }

        m_fileWatcher.Poll(m_clock.ElapsedSeconds());

        // Held to the cap, if there is one: slept most of the way and waited out the last millisecond,
        // because a sleep on Windows can overshoot by that much and a cap that misses by a millisecond
        // every frame is a stutter.
        if (const int cap = cv_maxFps.Get(); cap > 0 && m_commandLine.execCommands.empty())
        {
            const double frame = 1.0 / static_cast<double>(cap);
            const double target = m_frameStart + frame;
            double now = m_clock.ElapsedSeconds();
            if (target - now > 0.002)
            {
                std::this_thread::sleep_for(std::chrono::duration<double>(target - now - 0.0015));
            }
            while (m_clock.ElapsedSeconds() < target)
            {
                std::this_thread::yield();
            }
            now = m_clock.ElapsedSeconds();
        }
        m_frameStart = m_clock.ElapsedSeconds();

        stats.EndFrame();
        ++m_frameIndex;

        if (maxFrames > 0 && m_frameIndex >= static_cast<uint64_t>(maxFrames))
        {
            PRED_LOG_INFO(Engine, "Reached app.max_frames ({}), exiting", maxFrames);
            m_quitRequested = true;
        }
    }

    // Said out loud at the end of every run, so a headless one answers the only performance
    // question that matters here without anyone having to watch an overlay. Sixty is the floor.
    const float averageMs = stats.AverageFrameMs();
    PRED_LOG_INFO(Engine, "Main loop finished after {} frames, {:.2f} ms average ({:.0f} FPS)",
                  m_frameIndex, averageMs, averageMs > 0.0f ? 1000.0f / averageMs : 0.0f);
    game.OnShutdown();
    ShutdownSubsystems();
    PRED_LOG_INFO(Engine, "Shutdown complete");
    Log::Shutdown();
    return 0;
}

bool Application::IsUiCapturingMouse() const
{
    return m_imgui.WantCaptureMouse();
}

bool Application::IsUiCapturingKeyboard() const
{
    return m_imgui.WantCaptureKeyboard();
}

bool Application::IsOverlayVisible() const
{
    return cv_overlay.Get();
}

void Application::SetOverlayVisible(bool visible)
{
    cv_overlay.Set(visible);
}

void Application::ReloadConfig()
{
    Config::LoadFile(Paths::AssetsRoot() / "Config" / "defaults.json");
    Config::LoadFile(m_userSettingsFile);
    ApplyCommandLineOverrides();
    m_console.Print("Config reloaded", Console::kColorMuted);
}

void Application::TakeScreenshot(const std::filesystem::path& pngPath)
{
    m_renderer.RequestScreenshot(pngPath);
    PRED_LOG_INFO(Engine, "Screenshot requested: {}", pngPath.string());
}

void Application::ApplyCommandLineOverrides()
{
    for (const auto& [name, value] : m_commandLine.overrides)
    {
        Config::ApplyOverride(name, value, "command line");
    }
}

bool Application::InitSubsystems(const CommandLine& commandLine)
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
    {
        PRED_LOG_CRITICAL(Platform, "SDL_Init failed: {}", SDL_GetError());
        return false;
    }
    m_sdlInitialized = true;
    PRED_LOG_INFO(Platform, "SDL {}.{}.{}", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION);

    WindowDesc windowDesc;
    windowDesc.title = "Project Predation";
    windowDesc.width = std::max(320, cv_width.Get());
    windowDesc.height = std::max(240, cv_height.Get());
    windowDesc.fullscreen = cv_fullscreen.Get();
    if (!m_window.Create(windowDesc))
    {
        return false;
    }

    int pixelWidth = 0;
    int pixelHeight = 0;
    m_window.GetSizeInPixels(pixelWidth, pixelHeight);

    RendererDesc rendererDesc;
    rendererDesc.nativeWindowHandle = m_window.NativeHandle();
    rendererDesc.nativeDisplay = m_window.NativeDisplay();
    rendererDesc.width = pixelWidth;
    rendererDesc.height = pixelHeight;
    rendererDesc.vsync = cv_vsync.Get();
    rendererDesc.msaa = cv_msaa.Get();
    rendererDesc.backend = commandLine.backend.value_or(cv_backend.Get());
    rendererDesc.debug = cv_renderDebug.Get();
    if (!m_renderer.Init(rendererDesc))
    {
        return false;
    }
    SetHeldPulse([](void* context) { static_cast<Renderer*>(context)->ShowAgain(); }, &m_renderer);
    m_renderer.SetBgfxStatsOverlay(cv_bgfxStats.Get());
    cv_vsync.OnChange([this](CVarBase&) { m_renderer.SetVSync(cv_vsync.Get()); });
    // The display, as it is changed rather than at the next start: a setting that only applies after a
    // restart is a setting nobody can judge.
    cv_msaa.OnChange([this](CVarBase&) { m_renderer.SetMsaa(cv_msaa.Get()); });
    cv_fullscreen.OnChange([this](CVarBase&) { m_window.SetFullscreen(cv_fullscreen.Get()); });
    cv_width.OnChange([this](CVarBase&) { m_window.SetSize(cv_width.Get(), cv_height.Get()); });
    cv_height.OnChange([this](CVarBase&) { m_window.SetSize(cv_width.Get(), cv_height.Get()); });
    cv_bgfxStats.OnChange([this](CVarBase&) { m_renderer.SetBgfxStatsOverlay(cv_bgfxStats.Get()); });

    m_shaders.Init(m_renderer.ShaderProfileDir());
    if (!m_debugDraw.Init(m_shaders))
    {
        return false;
    }
    if (!m_sceneRenderer.Init(m_shaders))
    {
        return false;
    }
    // Optional: a machine that cannot build it gets the clear colour behind the world, which is what
    // was there before there was a sky at all.
    m_skyRenderer.Init(m_shaders);
    m_postProcess.Init(m_shaders);
    // Before anything can be drawn: the first entry is the white pixel every untextured material
    // samples, so a draw with no texture of its own still has one bound.
    m_textures.Init();
    m_sceneRenderer.SetTextures(m_textures);
    // So the reflection pass can draw the same sky behind itself that the world has. Without it a
    // mirror shows a flat clear colour everywhere the world does not reach.
    m_sceneRenderer.SetSky(m_skyRenderer);

    PhysicsWorld::Settings physicsSettings;
    physicsSettings.collisionSteps = std::max(1, cv_physicsSteps.Get());
    if (!m_physics.Init(physicsSettings))
    {
        return false;
    }
    // Not checked, deliberately. A machine with no sound card, or one running this over a remote
    // desktop, still plays the game; the engine holds its sounds and its voices either way and
    // simply mixes nothing. Refusing to start over it would be the tail wagging the dog.
    {
        AudioEngine::Settings audioSettings;
        audioSettings.sampleRate = std::clamp(cv_audioRate.Get(), 8000, 192000);
        m_audio.Init(audioSettings);
        m_audio.SetMasterGain(cv_audioVolume.Get());
        cv_audioVolume.OnChange([this](CVarBase&) { m_audio.SetMasterGain(cv_audioVolume.Get()); });
    }

    if (!m_imgui.Init(m_window, m_renderer, m_shaders))
    {
        return false;
    }

    m_console.Init();
    m_console.AttachLogSink();
    RegisterCoreCommands();

    // The shipped bindings, then whatever the player has rebound on top.
    //
    // Two files rather than one, and the player's holds only what they changed. A copy of the whole
    // set would go stale the first time an action was added to the game: it would arrive unbound for
    // everybody who had ever touched a key, because their file was written before it existed.
    const std::filesystem::path bindingsFile = Paths::AssetsRoot() / "Config" / "input.json";
    m_input.LoadBindings(bindingsFile);
    m_input.MergeBindings(Paths::UserBindings());
    m_fileWatcher.Watch(bindingsFile,
                        [this](const std::filesystem::path& path)
                        {
                            m_input.LoadBindings(path);
                            m_input.MergeBindings(Paths::UserBindings());
                        });
    m_fileWatcher.Watch(Paths::AssetsRoot() / "Config" / "defaults.json",
                        [this](const std::filesystem::path&) { ReloadConfig(); });

    m_subsystemsInitialized = true;
    return true;
}

void Application::ShutdownSubsystems()
{
    // Not from a scripted run: a test that turns the exposure up to see something in the dark should not
    // leave the player's own game four times too bright. Only a game somebody played saves what they set.
    const bool scripted = !m_commandLine.execCommands.empty() || m_commandLine.maxFrames.has_value();
    if (m_subsystemsInitialized && !scripted)
    {
        Config::SaveArchive(m_userSettingsFile);
    }
    else if (m_subsystemsInitialized)
    {
        PRED_LOG_INFO(Engine, "A scripted run: settings left as they were");
    }
    cv_vsync.ClearOnChange();
    cv_msaa.ClearOnChange();
    cv_fullscreen.ClearOnChange();
    cv_width.ClearOnChange();
    cv_height.ClearOnChange();
    cv_bgfxStats.ClearOnChange();
    cv_audioVolume.ClearOnChange();
    // First of everything, and before SDL is shut down. The audio device runs a thread of its own
    // that is inside the mixer whenever it likes, so it has to be stopped while the thing it is
    // mixing still exists. Left to the destructor it ran after SDL_Quit had already taken the
    // subsystem out from under it.
    m_audio.Shutdown();
    m_fileWatcher.Clear();
    m_console.Shutdown();
    m_imgui.Shutdown();
    m_debugDraw.Shutdown();
    m_physics.Shutdown();
    m_postProcess.Shutdown();
    m_skyRenderer.Shutdown();
    m_sceneRenderer.Shutdown();
    // GPU buffers must go before the shader library and the device itself.
    m_meshes.Shutdown();
    m_textures.Shutdown();
    m_shaders.Shutdown();
    SetHeldPulse(nullptr, nullptr);
    m_renderer.Shutdown();
    m_window.Destroy();
    if (m_sdlInitialized)
    {
        SDL_Quit();
        m_sdlInitialized = false;
    }
    m_subsystemsInitialized = false;
}

void Application::RunExecQueue()
{
    if (m_execWait > 0)
    {
        --m_execWait;
        return;
    }
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (now < m_execSleepUntil)
    {
        return;
    }
    while (m_execNext < m_execQueue.size())
    {
        const std::string& command = m_execQueue[m_execNext++];
        // Not a console command, so a typo in it is not "unknown command" in the middle of a run
        // but simply a number of frames.
        if (command.rfind("wait", 0) == 0 && (command.size() == 4 || command[4] == ' '))
        {
            const int frames = command.size() > 5 ? std::atoi(command.c_str() + 5) : 1;
            m_execWait = std::max(frames, 1);
            PRED_LOG_INFO(Engine, "--exec: waiting {} frames", m_execWait);
            --m_execWait;
            return;
        }
        if (command.rfind("sleep ", 0) == 0)
        {
            const double seconds = std::max(std::atof(command.c_str() + 6), 0.0);
            m_execSleepUntil = now + seconds;
            PRED_LOG_INFO(Engine, "--exec: sleeping {:.1f} s", seconds);
            return;
        }
        PRED_LOG_INFO(Engine, "--exec: {}", command);
        m_console.Execute(command);
    }
}

void Application::ShowLoading(const std::string& what, float progress)
{
    m_loadingWhat = what;
    m_loadingAt = std::max(progress, m_loadingAt);
    m_loadingSince = m_clock.ElapsedSeconds();
    // Up until it is done, the work between the steps keeps it moving (LoadingPulse).
    if (progress < 1.0f)
    {
        SetLoadingPulse(
            [](void* context)
            {
                auto* self = static_cast<Application*>(context);
                if (self->m_clock.ElapsedSeconds() - self->m_loadingDrawn >= 1.0 / 60.0)
                {
                    self->DrawLoading();
                }
            },
            this);
    }
    else
    {
        SetLoadingPulse(nullptr, nullptr);
        m_loadingShown = 1.0f;
    }
    DrawLoading();
}

void Application::DrawLoading()
{
    // The window kept answering (dragged, or closed: that is seen once the loading is done) -- nothing else of the input.
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        {
            m_quitRequested = true;
        }
        else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
        {
            m_renderer.Resize(event.window.data1, event.window.data2);
        }
    }
    // The line: never back, and never a jump -- eased on towards where its step began, and on past it while the step takes
    // its time, a little less far the longer (the next step is somewhere ahead; it should not be passed).
    const double now = m_clock.ElapsedSeconds();
    const auto since = static_cast<float>(now - m_loadingSince);
    const float creep = std::min(0.12f, 1.0f - m_loadingAt) * (1.0f - std::exp(-since / 1.5f));
    const float goal = m_loadingAt + creep;
    const auto step = static_cast<float>(std::min(now - m_loadingDrawn, 0.1));
    m_loadingShown = std::max(m_loadingShown, m_loadingShown + (goal - m_loadingShown) * std::min(step * 6.0f, 1.0f));
    m_loadingDrawn = now;
    const std::string& what = m_loadingWhat;
    const float progress = m_loadingShown;
    // A frame of its own, as the boot cards that follow it look: black, what is being made ready low on the right with three
    // dots walking beside it, and a hairline along the foot of the screen filling as it goes.
    m_renderer.SetSceneTarget(BGFX_INVALID_HANDLE);
    m_renderer.BeginFrame();
    m_imgui.BeginFrame();
    // (The whole screen in the interface's own units -- scaled with the window, ImGuiLayer -- not the window's pixels: on a window
    // shorter than the interface is laid out for, it fell short of the right and the bottom: you, 2026-11-17.)
    const ImVec2 shown = ImGui::GetIO().DisplaySize;
    const float width = shown.x;
    const float height = shown.y;
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##PredationLoading", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav))
    {
        const float w = width;
        const float h = height;
        const auto t = static_cast<float>(m_clock.ElapsedSeconds());
        ImDrawList* draw = ImGui::GetWindowDrawList();
        for (int i = 0; i < 3; ++i)
        {
            const float lit = 0.25f + 0.75f * std::max(0.0f, std::sin(t * 5.0f - static_cast<float>(i) * 0.9f));
            draw->AddCircleFilled(ImVec2(w - 90.0f + static_cast<float>(i) * 16.0f, h - 60.0f), 3.0f, IM_COL32(236, 236, 236, static_cast<int>(lit * 255.0f)), 12);
        }
        std::string words = what;
        std::transform(words.begin(), words.end(), words.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        const float fontSize = ImGui::GetFontSize() * 0.95f;
        const float wordsWidth = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, words.c_str()).x;
        draw->AddText(ImGui::GetFont(), fontSize, ImVec2(w - 110.0f - wordsWidth, h - 68.0f), IM_COL32(236, 236, 236, 178), words.c_str());
        draw->AddRectFilled(ImVec2(0.0f, h - 2.0f), ImVec2(w * std::clamp(progress, 0.0f, 1.0f), h), IM_COL32(236, 236, 236, 204));
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    m_imgui.EndFrame();
    m_renderer.EndFrame();
}

void Application::PumpEvents(Game& game)
{
    m_input.BeginFrame();
    // A captured mouse belongs to the game, and the UI is told so before it sees any of this frame's
    // events (see ImGuiLayer::SetMouseIgnored for what went wrong when it was not).
    m_imgui.SetMouseIgnored(m_window.IsRelativeMouse());

    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        switch (event.type)
        {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            m_quitRequested = true;
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            m_renderer.Resize(event.window.data1, event.window.data2);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            m_audio.SetMuted(cv_muteUnfocused.Get());
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            m_audio.SetMuted(false);
            break;
        default:
            break;
        }

        const bool consumed = HandleHotkey(event);
        if (!consumed)
        {
            m_imgui.ProcessEvent(event);
        }
        m_input.HandleEvent(event);
        game.OnEvent(event);
    }

    // While the mouse is captured the OS cursor does not move, so ImGui's idea of where the pointer
    // is freezes wherever it last was. If that happened to be over a panel, it reports wanting the
    // mouse for ever, and the game stops receiving any mouse movement at all: opening the debug
    // overlay would silently take mouse look away until the pointer was released and moved. A
    // captured mouse belongs to the game, full stop.
    const bool captured = m_window.IsRelativeMouse();
    m_input.SetBlocked(m_console.IsOpen() || m_imgui.WantCaptureKeyboard(),
                       !captured && m_imgui.WantCaptureMouse());
}

bool Application::HandleHotkey(const SDL_Event& event)
{
    if (event.type == SDL_EVENT_KEY_DOWN)
    {
        if (event.key.repeat)
        {
            return false;
        }
        const SDL_Scancode key = event.key.scancode;
        if (m_input.ActionHasKey("console", key))
        {
            m_console.Toggle();
            m_swallowNextGraveText = true;
            return true;
        }
        m_swallowNextGraveText = false;
        if (m_input.ActionHasKey("debug_overlay", key))
        {
            cv_overlay.Set(!cv_overlay.Get());
            return true;
        }
        if (m_input.ActionHasKey("screenshot", key))
        {
            TakeScreenshot(Paths::UserDataDir() / "Screenshots" / (TimestampForFile() + ".png"));
            return true;
        }
    }
    else if (event.type == SDL_EVENT_KEY_UP)
    {
        const SDL_Scancode key = event.key.scancode;
        if (m_input.ActionHasKey("console", key) || m_input.ActionHasKey("debug_overlay", key) ||
            m_input.ActionHasKey("screenshot", key))
        {
            return true;
        }
    }
    else if (event.type == SDL_EVENT_TEXT_INPUT && m_swallowNextGraveText)
    {
        m_swallowNextGraveText = false;
        if (event.text.text != nullptr && std::strcmp(event.text.text, "`") == 0)
        {
            return true;
        }
    }
    return false;
}

void Application::RegisterCoreCommands()
{
    m_console.RegisterCommand("quit", "Exit the application",
                              [this](const std::vector<std::string>&) { RequestQuit(); });
    m_console.RegisterCommand("exit", "Exit the application",
                              [this](const std::vector<std::string>&) { RequestQuit(); });

    m_console.RegisterCommand("reload_config", "Reload defaults.json and user settings",
                              [this](const std::vector<std::string>&) { ReloadConfig(); });

    m_console.RegisterCommand(
        "screenshot", "Save a PNG screenshot to the user Screenshots folder",
        [this](const std::vector<std::string>& args)
        {
            const std::string name = args.size() > 1 ? args[1] : TimestampForFile();
            TakeScreenshot(Paths::UserDataDir() / "Screenshots" / (name + ".png"));
        },
        "screenshot [name]");

#if PRED_DEV_TOOLS
    // A scripted pointer and keys for the UI, for testing panels from --exec with nobody at the machine. Positions are
    // the UI's, from the top left of the window.
    m_console.RegisterCommand(
        "ui_move", "Put the scripted UI pointer somewhere: ui_move <x> <y>",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 3)
            {
                m_imgui.ScriptPointer(std::strtof(args[1].c_str(), nullptr), std::strtof(args[2].c_str(), nullptr));
            }
        },
        "ui_move <x> <y>");
    const auto button = [](const std::vector<std::string>& args) { return args.size() >= 2 ? std::atoi(args[1].c_str()) : 0; };
    m_console.RegisterCommand(
        "ui_down", "Press a scripted UI mouse button: ui_down [0 left, 1 right, 2 middle]",
        [this, button](const std::vector<std::string>& args) { m_imgui.ScriptButton(button(args), true); }, "ui_down [button]");
    m_console.RegisterCommand(
        "ui_up", "Let go of a scripted UI mouse button: ui_up [button]",
        [this, button](const std::vector<std::string>& args) { m_imgui.ScriptButton(button(args), false); }, "ui_up [button]");
    m_console.RegisterCommand(
        "ui_click", "Click the scripted UI pointer: ui_click [button] [2 for a double click]",
        [this, button](const std::vector<std::string>& args)
        {
            const int times = args.size() >= 3 ? std::max(std::atoi(args[2].c_str()), 1) : 1;
            for (int i = 0; i < times; ++i)
            {
                m_imgui.ScriptButton(button(args), true);
                m_imgui.ScriptButton(button(args), false);
            }
        },
        "ui_click [button] [times]");
    m_console.RegisterCommand(
        "ui_wheel", "Turn the scripted UI mouse wheel: ui_wheel <y> [x]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 2)
            {
                m_imgui.ScriptWheel(args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f, std::strtof(args[1].c_str(), nullptr));
            }
        },
        "ui_wheel <y> [x]");
    m_console.RegisterCommand(
        "ui_key", "Press a key in the UI by its name: ui_key <name> [ctrl] [shift] [alt]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                return;
            }
            const auto has = [&](const char* mod) { return std::find(args.begin() + 2, args.end(), mod) != args.end(); };
            if (!m_imgui.ScriptKey(args[1], has("ctrl"), has("shift"), has("alt")))
            {
                m_console.PrintError("No UI key called " + args[1]);
            }
        },
        "ui_key <name> [ctrl] [shift] [alt]");
    m_console.RegisterCommand(
        "ui_text", "Type into the UI field that has the keyboard: ui_text <text>",
        [this](const std::vector<std::string>& args)
        {
            std::string text;
            for (size_t i = 1; i < args.size(); ++i)
            {
                text += (i > 1 ? " " : "") + args[i];
            }
            m_imgui.ScriptText(text);
        },
        "ui_text <text>");
#endif

    m_console.RegisterCommand(
        "debug", "Toggle a debug category: debug <category> [on|off]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                std::string list = "Categories:";
                for (size_t i = 0; i < static_cast<size_t>(DebugCategory::Count); ++i)
                {
                    const auto category = static_cast<DebugCategory>(i);
                    list += ' ';
                    list += DebugCategories::Name(category);
                    list += DebugCategories::IsEnabled(category) ? "(on)" : "(off)";
                }
                m_console.Print(list);
                return;
            }
            DebugCategory category;
            if (!DebugCategories::Parse(args[1], category))
            {
                m_console.PrintError("Unknown debug category: " + args[1]);
                return;
            }
            bool enabled = !DebugCategories::IsEnabled(category);
            if (args.size() > 2)
            {
                enabled = (args[2] == "on" || args[2] == "1" || args[2] == "true");
            }
            DebugCategories::SetEnabled(category, enabled);
            m_console.Print(std::string(DebugCategories::Name(category)) + (enabled ? " on" : " off"));
        },
        "debug <category> [on|off]");

    m_console.RegisterCommand("paths", "Print executable, asset and user directories",
                              [this](const std::vector<std::string>&) { m_console.Print(Paths::Describe()); });

    m_console.RegisterCommand("sysinfo", "Print CPU, memory and renderer information",
                              [this](const std::vector<std::string>&)
                              {
                                  const ProcessMemoryInfo memory = SystemInfo::QueryProcessMemory();
                                  char buffer[512];
                                  std::snprintf(buffer, sizeof(buffer),
                                                "CPU %s (%u threads)  RAM %.1f GB  working set %.1f MB  renderer %s",
                                                SystemInfo::CpuName().c_str(), SystemInfo::HardwareThreads(),
                                                static_cast<double>(SystemInfo::TotalPhysicalMemoryBytes()) /
                                                    (1024.0 * 1024.0 * 1024.0),
                                                static_cast<double>(memory.workingSetBytes) / (1024.0 * 1024.0),
                                                m_renderer.BackendName());
                                  m_console.Print(buffer);
                              });
}

} // namespace pred
