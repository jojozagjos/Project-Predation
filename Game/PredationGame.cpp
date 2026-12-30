#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/SkyRenderer.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/ModelYard.h"
#include "Game/World/TestMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Surfaces.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Platform/Window.h"
#include "Engine/Audio/SoundDesign.h"

#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

namespace pred
{
extern CVar<float> cv_ambienceVolume;
// Every recording of a sound that is on disk
SoundVariants LoadSoundVariants(AudioEngine& audio, const char* name)
{
    SoundVariants variants;
    const std::filesystem::path folder = Paths::AssetsRoot() / "Audio" / name;
    std::error_code ec;
    if (std::filesystem::is_directory(folder, ec))
    {
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
        {
            if (!entry.is_regular_file())
            {
                continue;
            }
            std::string extension = entry.path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (extension == ".wav")
            {
                files.push_back(entry.path());
            }
        }
        std::sort(files.begin(), files.end());
        const auto read = [](const std::filesystem::path& path)
        {
            SoundData data;
            std::ifstream wav(path, std::ios::binary);
            if (!wav)
            {
                return data;
            }
            const std::string bytes((std::istreambuf_iterator<char>(wav)),
                                    std::istreambuf_iterator<char>());
            std::string error;
            if (!LoadWav(bytes.data(), bytes.size(), data, error))
            {
                PRED_LOG_WARN(Gameplay, "{}: {}", path.string(), error);
                return SoundData{};
            }
            TrimTrailingSilence(data);
            return data;
        };
        std::vector<std::future<SoundData>> reading;
        for (const std::filesystem::path& path : files)
        {
            reading.push_back(LoadingThread([&read, path] { return read(path); }));
        }
        for (size_t i = 0; i < files.size(); ++i)
        {
            SoundData data = LoadingAwait(reading[i]);
            if (data.samples.empty())
            {
                continue;
            }
            const SoundId id =
                audio.Add(std::string("recorded/") + name + "/" + files[i].filename().string(),
                          std::move(data));
            if (id != kInvalidSound)
            {
                variants.ids.push_back(id);
            }
        }
    }

    if (!variants.ids.empty())
    {
        PRED_LOG_INFO(Gameplay, "{}: {} recording(s) from Assets/Audio/{}", name, variants.ids.size(),
                      name);
        return variants;
    }
    PRED_LOG_WARN(Gameplay, "No wav files in Assets/Audio/{}; that sound will be silent", name);
    return variants;
}

bool PredationGame::OnInit(Application& app)
{
    m_app = &app;

    // The surface texture sets, for the maps to lay on as they are built
    Surfaces::SetLibrary(&app.GetTextures());
    Surfaces::PrefetchRemembered(Paths::UserDataDir() / "Cache" / "surfaces.txt");
    {
        // The world last gone to
        LoadingPlace start;
        start.Read(LastLoadingPlace());
        start.title = "Predation";
        app.SetLoadingPlace(std::move(start));
    }
    app.StartLoading("start");
    app.ShowLoading("Loading", 0.05f);
    m_scene.Record(&m_testMap);
    BuildTestMap(m_scene, app.GetMeshes(), &app.GetPhysics());
    m_scene.Record(nullptr);
    // The creature lab, far off to the east in the same world
    BuildLabMap(m_scene, app.GetMeshes(), &app.GetPhysics(), &m_levelLights);
    app.ShowLoading("Loading the ship", 0.2f);
    // The ship, off on its own, where everybody is between deployments
    m_ship.Build(m_scene, app.GetMeshes(), app.GetPhysics(), &m_levelLights);
    // Before the site's, which are taken off the end for another site
    app.ShowLoading("Loading the world", 0.4f);
    m_facility.Build(SiteSpec::kDefaultSeed, m_scene, app.GetMeshes(), app.GetPhysics(), &m_levelLights);
    app.ShowLoading("Loading", 0.6f);


    PlayerConfig config;
    config.LoadFromFile(PlayerConfigPath());
    if (!m_player.Init(app.GetPhysics(), config, m_spawnPoint))
    {
        PRED_LOG_ERROR(Gameplay, "Player controller failed to initialize");
        return false;
    }
    // The water to swim in, for this body and the host's of everybody else's
    m_player.SetWater(&m_swimWater);
    m_host.SetWater(&m_swimWater);
    m_restful = [this](const glm::vec3& at) { return m_ship.Contains(at); };
    m_player.SetRestful(&m_restful);
    m_host.SetRestful(&m_restful);
    m_player.SetLadders(&m_ladders);
    m_host.SetLadders(&m_ladders);

    // The pool of bullet holes, made once and moved about thereafter
    {
        m_bulletHoleShape = BuildBulletHoleShape();
        const Material holeMaterial = Material::Diffuse({0.05f, 0.045f, 0.04f}, 0.95f);
        m_bulletHoles.reserve(kMaxBulletHoles);
        m_bulletHoleMeshes.reserve(kMaxBulletHoles);
        m_bulletHoleAttachments.assign(kMaxBulletHoles, HoleAttachment{});
        for (size_t i = 0; i < kMaxBulletHoles; ++i)
        {
            const MeshHandle mesh =
                app.GetMeshes().Upload(m_bulletHoleShape, "bullet_hole_" + std::to_string(i));
            m_bulletHoleMeshes.push_back(mesh);
            const Entity hole =
                m_scene.CreateMeshEntity("bullet_hole", Transform{}, mesh, holeMaterial);
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(hole))
            {
                // Hidden until it is used, and never a shadow caster
                renderer->visible = false;
                renderer->castsShadow = false;
                renderer->keepSmall = true;
            }
            m_bulletHoles.push_back(hole);
        }
    }

    // Its textures before it is built
    m_body.SetTextureLibrary(app.GetTextures());
    m_body.Build(m_scene, app.GetMeshes(), m_player.Config());
    m_body.SetWater(&m_swimWater);

    app.ShowLoading("Loading sounds", 0.7f);
    // Every sound the game makes, from a file on disk
    {
        AudioEngine& audio = app.GetAudio();
        // Every folder in Assets/Audio holding wavs is a sound
        std::error_code ec;
        const std::filesystem::path root = Paths::AssetsRoot() / "Audio";
        for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
        {
            if (ec || !it->is_directory())
            {
                continue;
            }
            const std::string name = std::filesystem::relative(it->path(), root, ec).generic_string();
            if (name.rfind("Footsteps", 0) == 0)
            {
                it.disable_recursion_pending();
                continue;
            }
            bool holdsSound = false;
            for (const auto& file : std::filesystem::directory_iterator(it->path(), ec))
            {
                holdsSound = holdsSound || (file.is_regular_file() && file.path().extension() == ".wav");
            }
            if (!holdsSound || m_soundBank.count(name) != 0)
            {
                continue;
            }
            m_soundBank.emplace(name, LoadSoundVariants(audio, name.c_str()));
            m_soundKeys[SoundKey(name)] = name;
        }
        m_sounds.gunshot = Sounds("Weapons/shot");
        m_sounds.step = Sounds("Player/step");
        m_sounds.land = Sounds("Player/land");
        m_sounds.door = Sounds("World/door");
        m_sounds.locker = Sounds("World/locker");
        m_sounds.pickup = Sounds("World/pickup");
        m_sounds.hurt = Sounds("Player/hurt");
        m_sounds.death = Sounds("Player/death");
    }

    LoadFootsteps(app.GetAudio());

    app.ShowLoading("Loading equipment", 0.85f);
    m_items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json");
    m_weaponData.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json");
    ApplyWeaponClipTimings();
    m_body.PrepareWeapons(m_scene, app.GetMeshes(), m_weaponData.All());
    // The devices' screens first
    BuildDeviceFaces();
    m_itemIcons.Build(m_items, app.GetMeshes(), app.GetRenderer(), &m_weaponData, &app.GetTextures());
    m_world.SetTextures(app.GetTextures());
    m_world.Build(m_scene, app.GetMeshes(), app.GetPhysics(), m_interactions, m_items, &m_weaponData);
    // A game starts aboard
    m_spawnPoint = m_ship.Spawn(0);
    m_spawnYaw = m_ship.SpawnYaw();
    BuildShipControls();
    BuildStands();
    RegisterSeats(0);
    RegisterShuttleDoors(0);
    LoadBriefing();
    // Somebody joining is made where they belong now
    m_host.SetSpawnFor([this](uint8_t player) { return ArrivalFor(player); });
    LoadMissionData();
    LoadUniverseData();
    m_planets.Init(app.GetShaders());
    m_sprites.Init(app.GetShaders());
    {
        TextureLibrary& textures = app.GetTextures();
        const auto sheet = [&](const std::string& name)
        { return textures.Get(textures.LoadSurfaceMap((Paths::AssetsRoot() / "Textures" / "effects" / (name + ".png")).string(), "effects/" + name)); };
        m_sprites.SetSheets({sheet("flame"), sheet("fireball"), sheet("puff"), sheet("spray")});
    }
    m_water.Init(app.GetShaders());
    // What is blended over the picture, drawn in the order it is given
    bgfx::setViewMode(Renderer::kViewTranslucent, bgfx::ViewMode::Sequential);
    // The light's shadows
    cv_sunShadows.Set(true);
    cv_skyShadows.Set(true);
    cv_spotShadows.Set(true);
    if (cv_shadowDistance.Get() < 20.0f)
    {
        cv_shadowDistance.Set(20.0f);
    }
    LoadCinematics();
    app.GetPhysics().OptimizeBroadPhase();
    BuildNavigation();

    ReportMapOverlaps(0.01f);

    // Editing player.json on disk applies immediately
    app.GetFileWatcher().Watch(PlayerConfigPath(),
                               [this](const std::filesystem::path&) { ReloadPlayerConfig(); });
    // Creatures.json
    {
        const std::filesystem::path tuningFile = Paths::AssetsRoot() / "Data" / "creatures.json";
        const auto reloadTuning = [tuningFile](const std::filesystem::path&)
        {
            CreatureTuning tuning;
            if (LoadCreatureTuning(tuningFile, tuning))
            {
                SetTuning(tuning);
                PRED_LOG_INFO(AI, "Creature tuning read from {}", tuningFile.string());
            }
        };
        reloadTuning(tuningFile);
        app.GetFileWatcher().Watch(tuningFile, reloadTuning);
    }

    m_lookYaw = 0.0f;
    m_lookPitch = 0.0f;
    m_camera.position = {0.0f, 3.2f, 22.0f};

    m_editor.Init(app);

    RegisterCommands();
    RegisterNetCommands();
    RegisterCreatureCommands();
    RegisterDroneCommands();
    RegisterSiteCommands();
    RegisterPerfCommands();
    RegisterMissionCommands();
    RegisterCinematicCommands();
    RegisterShipCommands();
    RegisterLoadoutCommands();
    RegisterSuitLockerCommands();
    RegisterCampaignCommands();
    // The game opens at the menu, with the world already built behind it
    std::snprintf(m_joinAddress, sizeof(m_joinAddress), "%s", cv_lastAddress.Get().c_str());
    std::snprintf(m_playerName, sizeof(m_playerName), "%s", cv_playerName.Get().c_str());
    m_joinPort = std::clamp(cv_lastPort.Get(), 1024, 65535);
    if (app.FirstRun() && !app.IsScripted())
    {
        UseRecommendedGraphics();
    }
    ReturnToTitle();
    UpdateMouseCapture();

    PRED_LOG_INFO(Gameplay,
                  "Controls: WASD move, Space jump, Ctrl crouch, Z prone, Shift sprint, Alt "
                  "walk, Q and E lean. Left mouse fires, right mouse aims, R reloads. "
                  "F interact, G drop, 1 to 6 and the wheel select, Tab inventory. "
                  "P cycles first person, third person and free camera; in third person hold middle "
                  "mouse to orbit. F3 overlay, F5 respawn, backtick console, "
                  "Escape frees the cursor.");
#if PRED_DEV_TOOLS
    PRED_LOG_INFO(Gameplay, "Developer build: the model editor is on the title screen, or type "
                            "\"editor\" in the console.");
#endif
    if (!cv_crouchToggle.Get())
    {
        PRED_LOG_INFO(Gameplay, "Crouch and prone are hold-to-activate. Set input.crouch_toggle to "
                                "true in the console to make them toggle instead.");
    }
    app.ShowLoading("Ready", 1.0f);
    Surfaces::RememberUsed(Paths::UserDataDir() / "Cache" / "surfaces.txt");
    return true;
}

void PredationGame::ReloadPlayerConfig()
{
    PlayerConfig config;
    if (config.LoadFromFile(PlayerConfigPath()))
    {
        m_player.Config() = config;
        m_player.ApplyConfigToCharacter();
    }
}

// World replication

uint8_t PredationGame::LocalPlayerId() const
{
    return m_sessionMode == SessionMode::Client ? m_client.PlayerId() : 0;
}

bool PredationGame::PerformInteraction(InteractionKind kind, int index, uint8_t player)
{
    switch (kind)
    {
    case InteractionKind::Door:
    {
        if (!m_world.ToggleDoor(index, m_interactions))
        {
            // Locked: only a keycard in the hand, swiped at it
            if (const WorldObjects::Door* locked = m_world.GetDoor(index); locked != nullptr && locked->locked)
            {
                ShareSound("World/door_locked", locked->hinge + glm::vec3(0.0f, 1.0f, 0.0f), 0.8f);
            }
            return false;
        }
        if (const WorldObjects::Door* opened = m_world.GetDoor(index); opened != nullptr)
        {
            if (opened->partner < 0)
            {
                PlaySound(m_sounds.door.Pick(), opened->hinge, 0.8f);
            }
            MakeNoise(NoiseKind::Door, opened->hinge, NoiseReach::kDoor, player);
        }
        if (m_sessionMode == SessionMode::Host)
        {
            const WorldObjects::Door* door = m_world.GetDoor(index);
            WorldEventMessage event;
            event.kind = WorldEventKind::DoorMoved;
            event.index = static_cast<uint16_t>(index);
            // Opening: on its way, or an airlock's waiting for its air to cycle
            event.flag = door != nullptr && (std::abs(door->target - door->closedYaw) > 1e-3f || door->openIn >= 0.0f);
            m_host.Broadcast(event);
        }
        return true;
    }

    case InteractionKind::Pickup:
    {
        WorldObjects::Pickup* pickup = m_world.GetPickup(index);
        if (pickup == nullptr || !pickup->alive)
        {
            return false;
        }
        // Only the player who asked gets it in their bag
        glm::vec3 pickupAt{0.0f};
        if (const Transform* where = m_scene.GetTransform(pickup->entity); where != nullptr)
        {
            pickupAt = where->position;
        }
        const bool mine = player == LocalPlayerId();
        const int wanted = pickup->count;
        int stored = wanted;
        if (mine)
        {
            stored = m_inventory.Add(m_items, pickup->item, pickup->count, pickup->rounds,
                                     pickup->reserve, pickup->side);
            if (stored <= 0)
            {
                m_app->GetConsole().Print(NoRoomFor(pickup->item));
                return false;
            }
        }

        if (stored >= wanted)
        {
            const ItemId taken = pickup->item;
            PlaySound(m_sounds.pickup.Pick(), pickupAt, 0.6f);
            MakeNoise(NoiseKind::Item, pickupAt, NoiseReach::kItem * 0.5f, player);
            m_world.ConsumePickup(index, m_scene, m_app->GetPhysics(), m_interactions);
            if (m_sessionMode == SessionMode::Host)
            {
                // Remembered, so the same client cannot later put down more than it took
                if (player != 0)
                {
                    m_host.NoteCarried(player, static_cast<uint16_t>(taken), wanted);
                }
                WorldEventMessage event;
                event.kind = WorldEventKind::PickupTaken;
                event.index = static_cast<uint16_t>(index);
                event.player = player;
                m_host.Broadcast(event);
            }
        }
        else
        {
            // Partial pickup
            pickup->count -= stored;
            if (Interactable* interactable = m_interactions.Find(pickup->entity))
            {
                const ItemDefinition* definition = m_items.Get(pickup->item);
                interactable->name = definition != nullptr
                                         ? definition->name + " x" + std::to_string(pickup->count)
                                         : "Item";
            }
        }
        return true;
    }

    case InteractionKind::HidingSpot:
    {
        // One interaction, both directions
        WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(index);
        if (spot == nullptr)
        {
            return false;
        }
        const bool leaving = spot->occupied && spot->occupant == player;
        if (spot->occupied && !leaving)
        {
            return false; // somebody else is in there
        }
        // Not one standing in the water up to a hiding face
        if (!leaving && m_facility.Built())
        {
            float surface = 0.0f;
            if (m_facility.WaterAt(spot->insidePosition + glm::vec3(0.0f, 1.2f, 0.0f), surface) > 0.0f)
            {
                if (player == LocalPlayerId())
                {
                    m_app->GetConsole().Print("It's flooded in there.");
                }
                return false;
            }
        }
        // A locker door is a door
        bool low = player == LocalPlayerId() && m_player.State().stance != PlayerStance::Standing;
        if (player != LocalPlayerId() && m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : m_host.Remotes())
            {
                low = low || (remote.id == player && remote.stance != PlayerStance::Standing);
            }
        }
        PlaySound(m_sounds.locker.Pick(), spot->insidePosition, low ? 0.45f : 0.8f);
        MakeNoise(NoiseKind::Door, spot->insidePosition, NoiseReach::kDoor * (low ? 0.3f : 0.7f), player);

        if (leaving)
        {
            spot->occupied = false;
            spot->occupant = 0;
            m_world.SetDoorOpen(spot->doorIndex, true, m_interactions);
            m_interactions.SetVerb(spot->entity, "Hide");
            if (player == LocalPlayerId())
            {
                LeaveHidingSpot();
            }
            else if (m_sessionMode == SessionMode::Host)
            {
                m_host.PinPlayer(player, false, LockerOut(*spot), spot->insideYaw);
            }
        }
        else if (player == LocalPlayerId())
        {
            EnterHidingSpot(index);
            spot->occupant = player;
        }
        else
        {
            // Somebody else got in
            spot->occupied = true;
            spot->occupant = player;
            m_world.SetDoorOpen(spot->doorIndex, false, m_interactions);
            if (m_sessionMode == SessionMode::Host)
            {
                m_host.PinPlayer(player, true, spot->insidePosition, spot->insideYaw);
            }
        }

        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::LockerUsed;
            event.index = static_cast<uint16_t>(index);
            event.player = player;
            event.flag = !leaving;
            m_host.Broadcast(event);
        }
        return true;
    }

    case InteractionKind::AmmoCrate:
    {
        const AmmoNeed need = player == LocalPlayerId() ? AmmunitionShort() : AmmoNeed{m_ammoAskedFor, m_ammoAsked};
        return ServeAmmunition(index, player, need.rounds, need.gun);
    }

    case InteractionKind::Terminal:
    case InteractionKind::Breaker:
    case InteractionKind::Launch:
    case InteractionKind::Deploy:
        return PerformMissionInteraction(kind, index, player);

    // A seat in a shuttle
    case InteractionKind::Seat:
        return PerformSeatInteraction(index, player);

    // A deposit out on the site
    case InteractionKind::Deposit:
        return PerformDepositInteraction(index, player);

    case InteractionKind::Lift:
        return PerformLiftInteraction(index, player);

    // A shuttle's back door (PredationGameShuttle.cpp)
    case InteractionKind::ShuttleDoor:
        return PerformShuttleDoorInteraction(index, player);

    case InteractionKind::Generic:
    default:
        return false;
    }
}

// Damage

void PredationGame::UpdateRespawns(float dt)
{
    // Death is a pause
    if (m_sessionMode == SessionMode::Client)
    {
        // Only the countdown on the screen
        m_respawnTimer = std::max(m_respawnTimer - dt, 0.0f);
        return;
    }

    // Every death comes back, whatever caused it
    if (!m_player.State().alive && m_respawnTimer <= 0.0f)
    {
        KillPlayer(LocalPlayerId(), glm::vec3(0.0f));
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& other : m_host.Remotes())
        {
            const auto timer = m_remoteRespawnTimers.find(other.id);
            const bool clockRunning = timer != m_remoteRespawnTimers.end() && timer->second > 0.0f;
            if (!clockRunning && m_host.HealthOf(other.id) <= 0.0f)
            {
                KillPlayer(other.id, glm::vec3(0.0f));
            }
        }
    }

    // A client does not decide when it comes back, and this ran everywhere
    if (m_sessionMode != SessionMode::Client && !m_player.State().alive && !m_playingDrone && m_respawnTimer > 0.0f)
    {
        m_respawnTimer -= dt;
        if (m_respawnTimer <= 0.0f)
        {
            RespawnLocalPlayer(m_spawnPoint);
            if (m_sessionMode == SessionMode::Host)
            {
                WorldEventMessage event;
                event.kind = WorldEventKind::PlayerRespawned;
                event.player = 0;
                event.position = m_spawnPoint;
                m_host.Broadcast(event);
            }
        }
    }

    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    for (auto& entry : m_remoteRespawnTimers)
    {
        if (entry.second <= 0.0f)
        {
            continue;
        }
        entry.second -= dt;
        if (entry.second > 0.0f)
        {
            continue;
        }
        m_host.RespawnPlayer(entry.first, m_spawnPoint);
        WorldEventMessage event;
        event.kind = WorldEventKind::PlayerRespawned;
        event.player = entry.first;
        event.position = m_spawnPoint;
        m_host.Broadcast(event);
    }
}

void PredationGame::UpdateSpectating()
{
    // Dead, you watch a teammate through their own eyes
    if (m_player.State().alive)
    {
        m_spectating = -1;
        m_spectateEyeHeight = 0.0f;
        return;
    }
    // Driving a drone, there is its camera instead
    if (m_supportDrone.Active())
    {
        m_spectating = -1;
        return;
    }

    const std::vector<RemotePlayerView>& remotes = RemotePlayers();
    const auto living = [&](int id)
    {
        for (const RemotePlayerView& remote : remotes)
        {
            if (remote.id == id && remote.alive)
            {
                return true;
            }
        }
        return false;
    };

    if (m_spectateNext && m_spectating >= 0)
    {
        // The next living player after the one being watched, wrapping
        for (size_t step = 1; step <= remotes.size(); ++step)
        {
            size_t at = 0;
            for (size_t i = 0; i < remotes.size(); ++i)
            {
                if (static_cast<int>(remotes[i].id) == m_spectating)
                {
                    at = i;
                    break;
                }
            }
            const RemotePlayerView& candidate = remotes[(at + step) % remotes.size()];
            if (candidate.alive)
            {
                m_spectating = candidate.id;
                break;
            }
        }
    }
    m_spectateNext = false;

    if (m_spectating >= 0 && living(m_spectating))
    {
        return;
    }
    m_spectating = -1;
    for (const RemotePlayerView& remote : remotes)
    {
        if (remote.alive)
        {
            m_spectating = remote.id;
            break;
        }
    }
}

float PredationGame::TorchIntensity() const
{
    return cv_torchIntensity.Get();
}

float PredationGame::TorchRange() const
{
    return cv_torchRange.Get();
}

float PredationGame::TorchInnerAngle() const
{
    return cv_torchInner.Get();
}

float PredationGame::TorchOuterAngle() const
{
    return cv_torchOuter.Get();
}

// The front end

void PredationGame::ResetWorld()
{
    // Everything that can be used up is put back
    RemoveAllDrones();
    m_deadForGood = false;
    m_wipeTimer = 0.0f;
    // Its panes and doors as they were, unless they are new
    if (m_screen == Screen::Playing)
    {
        ClearOutpostInteriors();
    }
    RebuildWorldObjects();
    ResetMission();
    ClearFlares();
    ClearFire();
    m_torchCharge = 1.0f;

    m_inventory.Clear();
    m_weapon = WeaponState{};
    m_heldItem = kInvalidItem;
    m_body.ClearHeldItem(m_scene);
    m_hidingSpot = -1;
    m_lockerStep.t = -1.0f;
    m_tracers.clear();
    ClearBulletHoles();
    ClearFallenMagazines();
    m_remoteRespawnTimers.clear();
    m_respawnTimer = 0.0f;
    ClearCorpses();
    m_spectating = -1;
    m_deathImpulse = glm::vec3(0.0f);
    m_localCollapsed = false;
    m_body.Revive();
    RespawnLocalPlayer(m_spawnPoint);
    PRED_LOG_INFO(Gameplay, "World reset");
}

float PredationGame::SiteClouds(const Body& body, const SiteMap& ground, Environment& environment)
{
    const SiteMap::Look& look = ground.GetLook();
    const Weather::Kind kind = Weather::KindOf(look.weather);
    const float amount = std::clamp(look.weatherAmount, 0.0f, 1.0f);
    const float fair = 0.2f + 0.3f * static_cast<float>((ground.Seed() * 2246822519u) >> 24) / 255.0f;
    float cover = body.weather == "fog" ? 0.9f : fair;
    float dark = body.weather == "fog" ? 0.35f : 0.0f;
    if (kind == Weather::Kind::Rain)
    {
        cover = 0.92f + 0.08f * glm::smoothstep(0.3f, 0.8f, amount);
        dark = 0.3f + 0.65f * amount;
    }
    else if (kind == Weather::Kind::Snow)
    {
        cover = 0.85f + 0.15f * amount;
        dark = 0.2f + 0.3f * amount;
    }
    else if (kind == Weather::Kind::Ash)
    {
        cover = 0.95f;
        dark = 0.8f;
    }
    else if (kind == Weather::Kind::Dust)
    {
        cover = 0.15f;
        dark = 0.3f;
    }
    // Rain's is ragged and a thunderstorm's in dark rolls, snow's and fog's smooth
    const float storm = kind == Weather::Kind::Rain   ? glm::mix(0.35f, 1.0f, glm::smoothstep(0.55f, 0.95f, amount))
                        : kind == Weather::Kind::Ash  ? glm::mix(0.55f, 1.0f, amount)
                        : kind == Weather::Kind::Snow ? glm::mix(0.28f, 0.5f, glm::smoothstep(0.5f, 1.0f, amount))
                                                      : 0.0f;
    const float air = glm::smoothstep(0.015f, 0.3f, body.air);
    // Gathering as a spell of it comes on and breaking up as it eases
    const float gathered = kind == Weather::Kind::None ? 1.0f : glm::smoothstep(0.0f, 0.1f, amount);
    const float usual = body.weather == "fog" ? 0.35f : 0.0f;
    environment.cloudCover = glm::mix(fair, cover, gathered) * air;
    environment.cloudDark = glm::mix(usual, dark, gathered);
    environment.cloudStorm = storm * gathered;
    // The same cloud as a deck of it in the sky, in three dimensions
    {
        const bool towering = body.weather == "storm" || body.weather == "ash_storm";
        const bool lid = body.weather == "fog";
        environment.deckCover = environment.cloudCover;
        environment.deckBase = lid ? 260.0f : kind == Weather::Kind::Rain || kind == Weather::Kind::Snow ? 650.0f : towering ? 520.0f : 1150.0f;
        environment.deckTop = environment.deckBase + (towering ? 2600.0f : lid ? 700.0f : kind != Weather::Kind::None ? 1500.0f : 800.0f);
        environment.deckDensity = (towering ? 0.012f : kind != Weather::Kind::None ? 0.009f : 0.006f) * glm::mix(1.0f, 1.3f, environment.cloudDark);
        environment.cloudCover = 0.0f;
    }
    return gathered;
}

void PredationGame::BuildModelYard()
{
    if (ModelYard::Places().empty())
    {
        ModelYard::Build(m_scene, m_app->GetMeshes(), &m_app->GetPhysics(), &m_app->GetTextures(), m_items, m_weaponData, m_resourceRules);
    }
}

void PredationGame::GoToMap(MapChoice map)
{
    FinishSite();
    m_soiled.clear();
    m_settled.clear();
    float yaw = 0.0f;
    std::string arrived;
    switch (map)
    {
    case MapChoice::TestMap:
        BuildModelYard();
        m_spawnPoint = glm::vec3(0.0f, 0.5f, TestMapSpec::kSpawnZ);
        yaw = glm::pi<float>(); // south, across it
        arrived = "In the testing area. The creature lab is through the gate to the north, every model in the game to the east.";
        break;
    case MapChoice::Lab:
        m_spawnPoint = LabSpec::kSpawn;
        yaw = 0.0f; // north, into it
        arrived = "In the creature lab, at the north end of the testing area.";
        break;
    case MapChoice::Ship:
        m_shipReady = false;
        m_spawnPoint = ShipArrival(LocalPlayerId(), yaw);
        arrived = "Aboard the ship.";
        break;
    case MapChoice::Facility:
    {
        // The ship is over its planet now, and its shuttle has gone down
        m_shipOrbiting = m_facility.Seed();
        m_shipReady = false;
        if (m_campaignOpen && IsAuthority() && m_campaign.body >= 0 && !m_campaign.travel.underway)
        {
            m_campaign.region = m_campaign.travel.region;
            m_campaign.Learn(m_campaign.system, m_campaign.body, CampaignState::kKnownVisited);
                CampaignChanged();
        }
        if (m_mission.stage == MissionState::Stage::Over && IsAuthority() && m_screen == Screen::Playing)
        {
            ChangeFacility(m_facility.Seed());
        }
        // In the shuttle on the pad, facing its ramp
        m_spawnPoint = MissionArrival(LocalPlayerId());
        CinePose arrival;
        yaw = m_facility.Shuttle().Socket("arrival", arrival)
                  ? std::atan2((arrival.rotation * glm::vec3(0.0f, 0.0f, -1.0f)).x, -(arrival.rotation * glm::vec3(0.0f, 0.0f, -1.0f)).z)
                  : m_facility.SpawnYaw();
        arrived = "At the site planned from seed " + std::to_string(m_facility.Seed()) + ": " +
                  std::to_string(m_facility.Plan().buildings.size()) + " buildings.";
        break;
    }
    }
    if (m_map == MapChoice::Facility && map != MapChoice::Facility)
    {
        HandInJobThings();
    }
    m_map = map;
    m_spawnYaw = yaw;
    if (m_screen != Screen::Playing)
    {
        // From the menu
        StopSession();
        m_sessionMode = SessionMode::Offline;
        m_enteringMap = true;
        EnterWorld();
        m_enteringMap = false;
        if (map == MapChoice::Facility)
        {
            m_spawnPoint = MissionArrival(LocalPlayerId());
            RespawnLocalPlayer(m_spawnPoint);
            CinePose arrival;
            if (m_facility.Shuttle().Socket("arrival", arrival))
            {
                const glm::vec3 faces = arrival.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
                yaw = std::atan2(faces.x, -faces.z);
            }
        }
        m_lookYaw = yaw;
        m_lookPitch = 0.0f;
        m_player.State().yaw = m_lookYaw;
        RequestNavRebuild();
        return;
    }
    if (!IsAuthority())
    {
        m_app->GetConsole().PrintError("Only the host can take everybody somewhere else.");
        return;
    }
    if (map == MapChoice::Ship)
    {
        RemoveAllDrones();
        ClearOrders();
        if (m_campaignOpen)
        {
            // Back aboard from an expedition
            m_campaign.region = -1;
            ChooseLandingRegion(m_campaign.travel.region);
            CrewBackAboard();
            SaveCampaign(true, "back aboard");
        }
    }
    SpawnCreatures();
    RespawnLocalPlayer(m_spawnPoint);
    RequestNavHere();
    m_lookYaw = yaw;
    m_player.State().yaw = m_lookYaw;
    if (m_sessionMode == SessionMode::Host)
    {
        // Where they are first, then who stands where in it and what is seen of getting there
        SendShipState();
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            // At the site, each in their own place in the shuttle
            const glm::vec3 place = ArrivalFor(remote.id);
            m_host.RespawnPlayer(remote.id, place);
            WorldEventMessage event;
            event.kind = WorldEventKind::PlayerRespawned;
            event.player = remote.id;
            event.position = place;
            m_host.Broadcast(event);
        }
    }
    m_app->GetConsole().Print(arrived);
    // Going in is shown, when it is gone into in the shuttle (go_to_site)
    const bool flying = m_arriveFlying;
    m_arriveFlying = false;
    if (map == MapChoice::Facility && flying && HasCinematic(SiteFlight("surface_insertion")))
    {
        PlayCinematic(SiteFlight("surface_insertion"));
    }
}

void PredationGame::ChangeFacility(uint16_t seed, bool slowly)
{
    FinishSite();
    // The creatures' map may still be reading the one that goes
    while (m_navRebuilding && m_navGathered != nullptr && !*m_navGathered)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (seed == 0)
    {
        seed = 1;
    }
    m_siteToBuild = 0;
    m_siteBuildIn = 0;
    ClearWindowAir();
    KeepSite();
    m_faunaPlaced = false;
    m_siteKey = m_campaignOpen && m_campaign.travel.region >= 0 ? CampaignState::RegionKey(m_campaign.system, m_campaign.body, m_campaign.travel.region) : std::string();
    m_facility.SetLook(SiteLookHere(seed));
    m_climateAmount = m_facility.GetLook().weatherAmount;
    m_lastWadable = glm::vec3(0.0f);
    ClearBurns();
    m_weatherHeld = false;
    m_weatherSet = false;
    // An outpost's buildings first
    ClearOutpostInteriors();
    m_siteBegun = std::chrono::steady_clock::now();
    m_siteBuildTime = 0.0;
    if (slowly && m_map == MapChoice::Ship && m_screen == Screen::Playing)
    {
        m_siteWork.Start([this, seed] { m_facility.Build(seed, m_scene, m_app->GetMeshes(), m_app->GetPhysics(), &m_levelLights); });
        return;
    }
    m_facility.Build(seed, m_scene, m_app->GetMeshes(), m_app->GetPhysics(), &m_levelLights);
    SiteObjects();
    SiteMade();
}

void PredationGame::UpdateSiteWork()
{
    if (m_siteHalfMade)
    {
        SiteMade();
        return;
    }
    if (!m_siteWork.Running())
    {
        return;
    }
    constexpr double kEachFrame = 2.0;
    const auto from = std::chrono::steady_clock::now();
    m_siteWork.Step(kEachFrame);
    m_siteBuildTime += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    if (!m_siteWork.Running())
    {
        SiteObjects();
    }
}

void PredationGame::FinishSite()
{
    if (m_siteWork.Running())
    {
        m_siteWork.Finish();
        SiteObjects();
    }
    if (m_siteHalfMade)
    {
        SiteMade();
    }
}

void PredationGame::SiteObjects()
{
    // Its doors, lockers, crates and items went with it
    RebuildWorldObjects(true);
    m_siteHalfMade = true;
}

void PredationGame::SiteMade()
{
    m_siteHalfMade = false;
    const uint16_t seed = m_facility.Seed();
    const auto built = std::chrono::steady_clock::now();
    // Everybody told of the site before its mission starts
    if (m_sessionMode == SessionMode::Host)
    {
        SendSiteChoices();
        WorldEventMessage event;
        event.kind = WorldEventKind::FacilityChanged;
        event.item = seed;
        event.amount = ComplicationBudget();
        m_host.Broadcast(event);
    }
    RestoreWindows();
    if (m_sessionMode == SessionMode::Host)
    {
        SendWindowsTo(-1);
        SendIceTo(-1);
    }
    ResetMission();
    ClearBulletHoles();
    ClearFallenMagazines();
    ClearFlares();
    ClearFire();
    ClearCorpses();
    ++m_siteEpoch;
    RequestNavRebuild();
    {
        const auto [vertices, indices] = m_app->GetMeshes().MostBuffers();
        PRED_LOG_DEBUG(Gameplay, "Site {}: as many as {} vertex buffers and {} index buffers at once, of {}", seed, vertices, indices, bgfx::getCaps()->limits.maxVertexBuffers);
    }
    PRED_LOG_INFO(Gameplay, "Site {} made in {:.0f} ms ({:.0f} of it the site itself; {:.0f} ms a little each frame, {:.0f} the longest)", seed,
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_siteBegun).count(),
                  std::chrono::duration<double, std::milli>(built - m_siteBegun).count(), m_siteBuildTime, m_siteBuildTime > 0.0 ? m_siteWork.Longest() : 0.0);
    if (const std::string slow = m_siteWork.Slowest(); m_siteBuildTime > 0.0 && !slow.empty())
    {
        PRED_LOG_DEBUG(Gameplay, "Site: without a rest {}", slow);
    }
    for (const WorldEventMessage& event : std::exchange(m_siteEvents, {}))
    {
        ApplyWorldEvent(event);
    }
}

void PredationGame::RebuildWorldObjects(bool keepLoose)
{
    m_hidingSpot = -1;
    m_lockerStep.t = -1.0f;
    {
        PRED_PROFILE_SCOPE("Objects: outpost");
        StopOutpost();
    }
    {
        PRED_PROFILE_SCOPE("Objects: clear");
        std::vector<bool> lay;
        for (const WorldObjects::Pickup& pickup : m_world.Pickups())
        {
            lay.push_back(pickup.alive);
        }
        m_world.Clear(m_scene, m_app->GetPhysics(), m_interactions, keepLoose ? [](const glm::vec3& at) { return ShipMap::Aboard(at); } : std::function<bool(const glm::vec3&)>{});
        // Loose things left outside her are gone for everybody
        for (size_t i = WorldObjects::kLooseFrom; keepLoose && m_sessionMode == SessionMode::Host && i < lay.size(); ++i)
        {
            if (lay[i] && (i >= m_world.Pickups().size() || !m_world.Pickups()[i].alive))
            {
                WorldEventMessage event;
                event.kind = WorldEventKind::PickupTaken;
                event.index = static_cast<uint16_t>(i);
                event.player = kNobody;
                event.quiet = true;
                m_host.Broadcast(event);
            }
        }
    }
    PRED_PROFILE_SCOPE("Objects: made");
    m_world.Build(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, &m_weaponData);
    m_world.AddFacility(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, m_ship.Placements());
    m_facilityDoorsFirst = m_world.Doors().size(); // The site's own doors from here on
    m_world.AddFacility(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, m_facility.Placements());
    // The outpost's, whose buildings still stand
    if (m_outpostInteriors.Planned())
    {
        m_interiorDoorsFrom = m_world.DoorCount();
        for (const WorldObjects::Placements& doors : m_outpostInteriors.Doors())
        {
            m_world.AddFacility(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, doors);
        }
    }
}

void PredationGame::BuildShipControls()
{
    // Every entity they make written down as it is made
    m_scene.Record(&m_shipControls);
    BuildDeployConsole();
    BuildShipTerminal();
    BuildHelm();
    BuildHatchControls();
    BuildLoadoutLocker();
    BuildSuitLocker();
    BuildBriefingScreens();
    BuildShipPanels();
    m_scene.Record(nullptr);
}

void PredationGame::ClearShipControls()
{
    for (const Entity entity : m_shipControls)
    {
        m_interactions.Unregister(entity);
        m_scene.Destroy(entity);
    }
    m_shipControls.clear();
}

void PredationGame::ApplyShipKind(const std::string& id)
{
    const ShipKind* kind = FindShipKind(id);
    if (kind == nullptr || std::string(ShipMap::Kind().id) == kind->id)
    {
        return;
    }
    const bool landed = m_map == MapChoice::Ship && ShipLanded();
    const bool aboard = ShipMap::Aboard(m_player.State().position) || m_ship.InHangar(m_player.State().position);
    if (m_campaignOpen && IsAuthority())
    {
        StowLoose(Stock());
    }
    ClearShipControls();
    m_ship.SetKind(m_scene, m_app->GetMeshes(), kind->id);
    BuildShipControls();
    RebuildWorldObjects();
    BuildLifts();
    m_spawnPoint = m_ship.Spawn(0);
    m_spawnYaw = m_ship.SpawnYaw();
    if (landed && !aboard && !ShipMap::Aboard(m_player.State().position) && !m_ship.InHangar(m_player.State().position))
    {
        // Clear of her, where it stands
    }
    else if (landed)
    {
        // By her way in, to walk aboard
        float yaw = 0.0f;
        m_player.Teleport(ShipArrival(LocalPlayerId(), yaw));
        m_lookYaw = yaw;
        m_lookPitch = 0.0f;
        m_player.State().yaw = yaw;
    }
    else if (aboard)
    {
        m_player.Teleport(m_ship.Spawn(LocalPlayerId()));
        m_lookYaw = m_ship.SpawnYaw();
        m_player.State().yaw = m_lookYaw;
    }
    RequestNavRebuild();
    PRED_LOG_INFO(Gameplay, "The ship is now the {} ({})", kind->registered, kind->id);
}

void PredationGame::EnterWorld()
{
    FinishSite();
    PRED_LOG_INFO(Gameplay, "Entering the world");
    if (!m_app->Loading())
    {
        m_app->StartLoading("settling");
    }
    m_settling = 5.0f;
    m_worldEven = false;
    m_evenFrames = 0;
    // Read now, not as somebody dies
    DroneRig::Paint();
    // A new game starts aboard, whatever the last one was doing
    if (!m_enteringMap)
    {
        m_map = MapChoice::Ship;
        // A campaign with the ship standing at an outpost starts outside it
        if (ShipLanded())
        {
            m_outpostAtOnce = true;
            UpdateShipGround();
        }
        m_spawnPoint = ShipArrival(LocalPlayerId(), m_spawnYaw);
    }
    // A new game starts from the beginning
    ResetWorld();
    m_lookYaw = m_spawnYaw;
    m_lookPitch = 0.0f;
    m_player.State().yaw = m_lookYaw;
    // Out in space
    m_shipOrbiting = m_map == MapChoice::Facility ? m_facility.Seed() : 0;
    m_shipReady = false;
    m_cineGoTo.reset();
    ClearOrders();
    m_screen = Screen::Playing;
    if (m_campaignOpen && IsAuthority() && !m_campaign.travel.underway && m_campaign.body >= 0)
    {
        ArriveAtBody();
    }
    m_paused = false;
    m_titleStatus.clear();
    SetCameraMode(CameraMode::FirstPerson);
    m_wantMouseCaptured = true;
    SpawnCreatures();
    if (!m_enteringMap)
    {
        ResumeMoment();
    }
}

// The key an action is on, as the player has it bound, for putting in a sentence
std::string KeyFor(const Input& input, const char* action)
{
    const auto found = input.Bindings().find(action);
    if (found == input.Bindings().end() || found->second.empty())
    {
        return "unbound";
    }
    return Input::BindingName(found->second.front());
}

// Finding games

// Multiplayer

// How loud a step is for the stance it is taken in

void PredationGame::UpdateMantleStow()
{
    const bool climbing = m_player.State().mantling || m_player.State().climbing || m_body.ArmsAreClimbing();
    if (climbing == m_mantleStowing)
    {
        return;
    }
    m_mantleStowing = climbing;
    if (climbing)
    {
        m_mantleStowedSlot = m_inventory.SelectedSlot();
        if (m_mantleStowedSlot != Inventory::kNoSlot)
        {
            m_inventory.SelectSlot(Inventory::kNoSlot);
        }
    }
    else if (m_mantleStowedSlot != Inventory::kNoSlot)
    {
        m_inventory.SelectSlot(m_mantleStowedSlot);
        m_mantleStowedSlot = Inventory::kNoSlot;
    }
}

void PredationGame::RespawnLocalPlayer(const glm::vec3& position)
{
    m_player.Respawn(position);
    CleanPerson(LocalPlayerId());
    // Standing, whatever you were doing when you died
    m_crouchToggleState = false;
    m_proneToggleState = false;
    m_forceCrouch = false;
    m_forceProne = false;
    m_sprintToggleState = false;
    // Upright rather than in a heap
    if (m_localCollapsed)
    {
        LeaveCorpse(m_body, LocalPlayerId());
    }
    m_localCollapsed = false;
    m_body.Revive();
    m_deathImpulse = glm::vec3(0.0f);
    m_spectating = -1;
    m_deadForGood = false;
    m_everybodyDownFor = 0.0f;
    m_playingDrone = false;
}

void PredationGame::LeaveCorpse(const PlayerBody& body, uint8_t player)
{
    if (const auto fell = m_fellInSite.find(player); fell != m_fellInSite.end() && fell->second != m_siteEpoch)
    {
        return;
    }
    constexpr size_t kMostCorpses = 6;
    if (m_corpses.size() >= kMostCorpses)
    {
        DestroyCorpse(m_corpses.front());
        m_corpses.erase(m_corpses.begin());
    }
    Corpse corpse;
    corpse.player = player;
    corpse.made = body.LeaveCorpse(m_scene, corpse.at);
    corpse.id = m_nextCorpseId++;
    for (const PlayerBody::CorpsePart& part : corpse.made)
    {
        const Transform* where = m_scene.GetTransform(part.entity);
        corpse.parts.push_back(part.entity);
        corpse.offsets.push_back(where != nullptr ? where->position - corpse.at : glm::vec3(0.0f));
        corpse.turns.push_back(where != nullptr ? where->rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    }
    if (!corpse.parts.empty())
    {
        PRED_LOG_INFO(Gameplay, "Player {} left a body at {:.1f} {:.1f} {:.1f}", player, corpse.at.x, corpse.at.y, corpse.at.z);
        m_corpses.push_back(std::move(corpse));
    }
}

void PredationGame::DestroyCorpse(Corpse& corpse)
{
    for (const PlayerBody::CorpsePart& part : corpse.made)
    {
        m_scene.Destroy(part.entity);
        if (part.own.IsValid())
        {
            m_app->GetMeshes().Release(part.own);
        }
    }
    for (size_t i = 0; i < corpse.marks.size(); ++i)
    {
        m_scene.Destroy(corpse.marks[i]);
        m_app->GetMeshes().Release(corpse.markMeshes[i]);
    }
    for (const Corpse::Pool& pool : corpse.pools)
    {
        m_scene.Destroy(pool.entity);
        m_app->GetMeshes().Release(pool.mesh);
    }
}

void PredationGame::ClearCorpses()
{
    for (Corpse& corpse : m_corpses)
    {
        DestroyCorpse(corpse);
    }
    m_corpses.clear();
    for (const auto& [id, morsel] : m_morsels)
    {
        m_scene.Destroy(morsel.entity);
    }
    m_morsels.clear();
}

void PredationGame::OnShutdown()
{
    if (m_navRebuild.valid())
    {
        m_navRebuild.wait();
    }
    FinishSite();
    CloseCampaign();
    StopSession();
    DestroyEditorFirstPerson();
    DestroySystemMapTarget();
    m_planets.Shutdown();
    m_sprites.Shutdown();
    m_water.Shutdown();
    m_editor.Shutdown(m_editorScene);
    if (m_editorBodyBuilt)
    {
        m_editorBody.Destroy(m_editorScene);
        m_editorBodyBuilt = false;
    }
    m_itemIcons.Shutdown();
    ClearFallenMagazines();
    // Here, while the scene still exists
    ClearWindowAir();
    ClearCreatures();
    m_microphone.Stop(); // While there is still a sound system to give it back to
    m_body.Destroy(m_scene);
    m_lockerSuit.Destroy(m_scene);
    m_player.Shutdown();
    m_scene.Clear();
    PRED_LOG_INFO(Gameplay, "Game shutdown");
}

void PredationGame::OnEvent(const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        // Clicking back into the world re-captures
        if (!m_wantMouseCaptured && !m_paused && !m_app->IsConsoleOpen() &&
            !m_app->IsUiCapturingMouse() && !m_cineEditor.IsOpen() && !DeviceOpen())
        {
            m_wantMouseCaptured = true;
        }
        break;
    case SDL_EVENT_DROP_FILE:
        // Adding an asset, in one gesture
        if (event.drop.data != nullptr)
        {
            OnFileDropped(event.drop.data);
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_windowFocused = false;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        m_windowFocused = true;
        break;
    default:
        break;
    }
}

void PredationGame::UpdateMouseCapture()
{
    // Relative mode hides the cursor and feeds deltas
    const bool shouldCapture = m_wantMouseCaptured && m_windowFocused && !m_paused &&
                               !m_app->IsConsoleOpen() && m_screen == Screen::Playing;

    if (shouldCapture != m_mouseCaptured)
    {
        m_mouseCaptured = shouldCapture;
        m_app->GetWindow().SetRelativeMouse(shouldCapture);
        if (shouldCapture)
        {
            m_discardNextMouseDelta = true;
        }
    }
}

Creature* PredationGame::CreatureHoldingMe()
{
    if (IsAuthority())
    {
        const auto grip = m_grips.find(LocalPlayerId());
        return grip != m_grips.end() ? CreatureById(grip->second.creature) : nullptr;
    }
    if (m_sessionMode == SessionMode::Client && m_client.HeldByHost())
    {
        return CreatureById(m_client.HeldByCreature());
    }
    return nullptr;
}

std::optional<HeldPose> PredationGame::HeldPoseOf(uint8_t by, const glm::vec3& feet, float yaw)
{
    if (by == kGiantHolder)
    {
        // Round the waist, the legs loose
        HeldPose pose;
        pose.yaw = yaw;
        pose.floor = feet.y - 50.0f;
        pose.grip = feet + glm::vec3(0.0f, 0.94f + HeldPose::kHipsToGrip, 0.0f) + pose.Front() * HeldPose::kDeep;
        return pose;
    }
    const Creature* holder = by != kNotHeld ? CreatureById(by) : nullptr;
    if (holder == nullptr || !holder->Alive())
    {
        return std::nullopt;
    }
    // At the end of its snout, only the teeth in
    const glm::vec3 mouth = holder->MouthAt() + holder->Forward() * (holder->Anatomy().headLength * 0.4f);
    const RayHit under = m_app->GetPhysics().RayCastStatic({feet.x, std::max(mouth.y, feet.y + 0.5f), feet.z}, glm::vec3(0.0f, -1.0f, 0.0f), 6.0f);
    return HeldPose::By(mouth, holder->Forward(), under ? under.position.y : feet.y);
}

void PredationGame::UpdateGrabbedView(float dt)
{
    // Held: your head is turned to the thing that has you
    Creature* holder = m_player.State().alive ? CreatureHoldingMe() : nullptr;
    const bool held = holder != nullptr;
    if (held && !m_wasHeld)
    {
        m_grabFlash = 1.0f;
        m_heldFor = 0.0f;
    }
    m_wasHeld = held;
    const bool gripped = held || HeldLocally(); // A giant's hold has no face to be turned to
    m_grabFlash = std::max(m_grabFlash - dt * 1.6f, 0.0f);
    m_struggleKick = std::max(m_struggleKick - dt * 5.0f, 0.0f);
    const bool jump = m_app->GetInput().IsActionDown("jump") && !m_paused && !m_app->IsConsoleOpen();
    if (gripped && jump && !m_struggleJumpWasDown)
    {
        m_struggleKick = 1.0f;
        m_struggleSide = -m_struggleSide;
    }
    m_struggleJumpWasDown = jump;
    if (!held)
    {
        return;
    }
    m_heldFor += dt;
    const glm::vec3 eye = m_player.View().eyePosition;
    if (m_heldFor <= dt * 1.5f || glm::distance(m_heldLookAt, eye) > 30.0f)
    {
        m_heldLookAt = holder->Eye();
    }
    m_heldLookAt += (holder->Eye() - m_heldLookAt) * (1.0f - std::exp(-3.0f * dt));
    glm::vec3 toFace = m_heldLookAt - eye;
    if (glm::length(toFace) < 0.05f)
    {
        return;
    }
    toFace = glm::normalize(toFace) * std::max(glm::length(toFace), 2.0f);
    const glm::vec3 direction = glm::normalize(toFace);
    const float pitch = std::asin(std::clamp(direction.y, -0.85f, 0.85f));
    const float pull = 1.0f - std::exp(-2.5f * dt);
    if (glm::length(glm::vec2(direction.x, direction.z)) > 0.35f)
    {
        const float turn = std::remainder(std::atan2(direction.x, -direction.z) - m_lookYaw, glm::two_pi<float>());
        if (std::abs(turn) > glm::radians(2.0f))
        {
            m_lookYaw += turn * pull;
        }
    }
    if (std::abs(pitch - m_lookPitch) > glm::radians(2.0f))
    {
        m_lookPitch += (pitch - m_lookPitch) * pull;
    }
}

void PredationGame::SampleLook(float dt)
{
    Input& input = m_app->GetInput();
    // Sitting in the shuttle
    if (m_mySeat >= 0 && m_cameraMode == CameraMode::FirstPerson)
    {
        if (m_mouseCaptured && !m_app->IsConsoleOpen() && !m_discardNextMouseDelta)
        {
            const glm::vec2 turned = input.MouseDelta();
            const float sensitivity = glm::radians(cv_mouseSensitivity.Get());
            SeatLook(turned, sensitivity, (cv_invertY.Get() ? turned.y : -turned.y) * sensitivity);
        }
        m_discardNextMouseDelta = false;
        return;
    }
    // Nor while the camera eases back from a device up close
    if (!m_mouseCaptured || m_app->IsConsoleOpen() || CinematicHoldsPlayers() || DeviceOpen())
    {
        return;
    }

    const glm::vec2 delta = input.MouseDelta();
    if (m_discardNextMouseDelta)
    {
        m_discardNextMouseDelta = false;
        return;
    }
    // Slower with the sights up, by as much as the player asked
    float sighted = glm::mix(1.0f, std::clamp(cv_aimSensitivity.Get(), 0.1f, 2.0f), m_weapon.aim);
    // Magnified, the view turns as much slower
    if (const float scope = ScopeView(); scope > 0.0f)
    {
        sighted /= glm::mix(1.0f, EquippedWeapon()->scopeZoom, scope);
    }
    const float sensitivity = glm::radians(cv_mouseSensitivity.Get()) * sighted;
    const float vertical = (cv_invertY.Get() ? delta.y : -delta.y) * sensitivity;
    const float limit = glm::radians(m_player.Config().maxPitchDegrees);
    const float downLimit = m_player.State().stance == PlayerStance::Prone && !m_player.State().swimming
                                ? glm::radians(m_player.Config().pronePitchDownDegrees)
                                : limit;

    if (m_cameraMode == CameraMode::ThirdPerson && input.IsActionDown("orbit"))
    {
        m_orbitYaw += delta.x * sensitivity;
        m_orbitPitch = std::clamp(m_orbitPitch + vertical, -limit, limit);
        return;
    }

    m_lookYaw += delta.x * sensitivity;
    // The lower limit soft
    m_lookPitch = std::clamp(m_lookPitch + vertical, std::min(-downLimit, m_lookPitch), limit);
    if (m_lookPitch < -downLimit)
    {
        m_lookPitch += (-downLimit - m_lookPitch) * (1.0f - std::exp(-4.0f * dt));
    }
    if (const WorldObjects::HidingSpot* spot = m_hidingSpot >= 0 && m_lockerStep.t < 0.0f && m_cameraMode != CameraMode::Fly ? m_world.GetHidingSpot(m_hidingSpot) : nullptr)
    {
        const float across = std::remainder(m_lookYaw - spot->insideYaw, glm::two_pi<float>());
        m_lookYaw = spot->insideYaw + std::clamp(across, -glm::radians(kLockerLookYawDegrees), glm::radians(kLockerLookYawDegrees));
        m_lookPitch = std::clamp(m_lookPitch, -glm::radians(kLockerLookDownDegrees), glm::radians(kLockerLookUpDegrees));
    }
    if (m_lookYaw > glm::pi<float>())
    {
        m_lookYaw -= glm::two_pi<float>();
    }
    else if (m_lookYaw < -glm::pi<float>())
    {
        m_lookYaw += glm::two_pi<float>();
    }
}

PlayerInput PredationGame::BuildPlayerInput()
{
    Input& input = m_app->GetInput();
    PlayerInput result;
    const glm::vec2 aimed = AimAngles();
    result.yaw = aimed.x;
    result.pitch = aimed.y;

    if (m_app->IsConsoleOpen() || m_screen != Screen::Playing || m_paused || CinematicHoldsPlayers() || m_mapOpen)
    {
        // Console open, paused, at the title, or held by a cinematic
        m_jumpLatch = false;
        m_crouchPressLatch = false;
        m_pronePressLatch = false;
        return result;
    }

    result.move.y = (input.IsActionDown("move_forward") ? 1.0f : 0.0f) -
                    (input.IsActionDown("move_back") ? 1.0f : 0.0f);
    result.move.x = (input.IsActionDown("move_right") ? 1.0f : 0.0f) -
                    (input.IsActionDown("move_left") ? 1.0f : 0.0f);
    result.move += m_debugMove;

    // The latch carries a press that landed between two fixed ticks
    result.jump = m_jumpLatch;
    m_jumpLatch = false;

    result.sprint = cv_sprintToggle.Get() ? m_sprintToggleState : input.IsActionDown("sprint");
    result.jumpHeld = input.IsActionDown("jump");
    result.crouchDown = input.IsActionDown("crouch");

    if (cv_crouchToggle.Get())
    {
        if (m_crouchPressLatch)
        {
            m_crouchToggleState = !m_crouchToggleState;
            m_proneToggleState = false;
        }
        if (m_pronePressLatch)
        {
            m_proneToggleState = !m_proneToggleState;
            m_crouchToggleState = false;
        }
    }
    m_crouchPressLatch = false;
    m_pronePressLatch = false;

    result.crouchHeld = cv_crouchToggle.Get() ? m_crouchToggleState : input.IsActionDown("crouch");
    result.proneHeld = cv_crouchToggle.Get() ? m_proneToggleState : input.IsActionDown("prone");
    result.walk = input.IsActionDown("walk");

    result.lean = cv_leanToggle.Get() ? m_leanToggleState
                                      : (input.IsActionDown("lean_right") ? 1.0f : 0.0f) - (input.IsActionDown("lean_left") ? 1.0f : 0.0f);

    if (m_forceLeanOn)
    {
        result.lean = m_forceLean;
    }

    // Debug override from the `stance` console command
    result.crouchHeld = result.crouchHeld || m_forceCrouch;
    result.proneHeld = result.proneHeld || m_forceProne;
    return result;
}

const char* PredationGame::CameraModeName() const
{
    switch (m_cameraMode)
    {
    case CameraMode::ThirdPerson:
        return "third person";
    case CameraMode::Fly:
        return "free camera";
    case CameraMode::FirstPerson:
    default:
        return "first person";
    }
}

void PredationGame::NextCamera()
{
    SetCameraMode(m_cameraMode == CameraMode::FirstPerson ? CameraMode::ThirdPerson : m_cameraMode == CameraMode::ThirdPerson ? CameraMode::Fly : CameraMode::FirstPerson);
}

void PredationGame::SetCameraMode(CameraMode mode)
{
    // The free camera starts where you are, looking where you look
    if (mode == CameraMode::Fly && m_cameraMode != CameraMode::Fly && m_screen != Screen::Title)
    {
        m_camera.position = m_renderEye;
        m_camera.yaw = m_lookYaw;
        m_camera.pitch = m_lookPitch;
    }
    m_cameraMode = mode;
    // Orbit is an inspection tool
    m_orbitYaw = 0.0f;
    m_orbitPitch = 0.0f;
    if (m_app != nullptr)
    {
        m_app->GetConsole().Print(std::string("Camera: ") + CameraModeName());
    }
}

const SoundVariants& PredationGame::Sounds(const std::string& name) const
{
    static const SoundVariants kSilence;
    const auto found = m_soundBank.find(name);
    return found != m_soundBank.end() ? found->second : kSilence;
}

void PredationGame::ShowReach(uint8_t player, const glm::vec3& at, WorkGrip grip)
{
    // This machine's own hands are UpdateDevice's
    if (RemoteAvatar* avatar = AvatarFor(player); avatar != nullptr && avatar->built)
    {
        avatar->body.ReachTo(at, at - avatar->view.eyePosition, grip, 0.3f);
    }
}

void PredationGame::ShareReach(uint8_t player, const glm::vec3& at, WorkGrip grip)
{
    ShowReach(player, at, grip);
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::Reached;
        event.player = player;
        event.item = static_cast<uint16_t>(grip);
        event.position = at;
        m_host.Broadcast(event);
    }
}

void PredationGame::UpdateViewMotion(float dt)
{
    if (dt <= 0.0f)
    {
        return;
    }
    const PlayerBody::Doing doing = m_body.HandsDoing();
    if (doing.any)
    {
        // Over with it as it is tipped, and down to what the other hand is at
        m_viewMotion.turnTo += glm::vec3(std::sin(glm::radians(doing.turn.x)) * 2.4f + doing.shift.y * 9.0f - glm::length(doing.hand) * 2.2f,
                                         -std::sin(glm::radians(doing.turn.y)) * 2.0f + doing.shift.x * 6.0f + doing.hand.x * 2.0f,
                                         -std::sin(glm::radians(doing.turn.z)) * 2.4f);
    }
    // Into the shoulder and out again
    if (EquippedWeapon() != nullptr && !doing.any)
    {
        m_viewMotion.Kick(glm::vec3(-6.0f, 0.0f, 9.0f) * (m_weapon.aim - m_aimWas));
    }
    m_aimWas = m_weapon.aim;
    // Up close, after the hand and what it moves
    if (DeviceOpen() && m_devicePress > 0.0f)
    {
        if (const Transform* at = m_scene.GetTransform(m_deviceWorked))
        {
            const std::optional<MissionProps::Edge> edge = m_missionProps.EdgeOf(m_scene, m_deviceWorked);
            const glm::vec3 ahead = glm::normalize(m_deviceTarget - m_deviceEye);
            const glm::vec3 right = glm::normalize(glm::cross(ahead, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-6f));
            const glm::vec3 to = (edge.has_value() ? edge->at : at->position) - m_deviceTarget;
            m_viewMotion.turnTo += glm::vec3(to.y * 3.0f, glm::dot(to, right) * 3.0f, glm::dot(to, right) * 1.2f);
        }
    }
    m_viewMotion.Update(dt);
}

void PredationGame::TryInteract()
{
    // A nod to what is picked up
    if (const InteractionSystem::Focus& at = m_interactions.CurrentFocus(); m_hidingSpot < 0 && at.valid && at.kind == InteractionKind::Pickup)
    {
        m_viewMotion.Punch({-0.25f, 0.0f, 0.08f});
    }
    const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
    if (m_hidingSpot >= 0)
    {
        // Leaving is the same interaction as entering
        const int spot = m_hidingSpot;
        if (m_sessionMode == SessionMode::Client)
        {
            m_client.SendInteract(static_cast<uint8_t>(InteractionKind::HidingSpot),
                                  static_cast<uint8_t>(spot));
        }
        else
        {
            PerformInteraction(InteractionKind::HidingSpot, spot, LocalPlayerId());
        }
        return;
    }
    if (!focus.valid)
    {
        return;
    }
    // A mission device
    if (focus.kind == InteractionKind::Device)
    {
        EnterDevice(static_cast<MissionProps::Device>(focus.payload));
        return;
    }
    // A locked door, the card already in the hand
    if (focus.kind == InteractionKind::Door)
    {
        const WorldObjects::Door* door = m_world.GetDoor(focus.payload);
        const ItemDefinition* held = m_items.Get(m_heldItem);
        if (door != nullptr && door->locked && held != nullptr && held->use.kind == ItemUseKind::Unlock)
        {
            if (!m_itemUse.active)
            {
                StartItemUse(*held);
            }
            return;
        }
    }
    // A survey point's flag, with no marker to plant there
    const size_t markerAt = static_cast<size_t>(focus.payload / MissionRules::kMarkerControls);
    const bool planted = markerAt < m_mission.survey.size() && (m_mission.survey[markerAt].setup & MissionState::kPlanted) != 0u;
    if (focus.kind == InteractionKind::Terminal && m_missionPlan.kind == MissionPlan::Kind::Survey &&
        focus.payload % MissionRules::kMarkerControls == MissionRules::kMarkerStake && !planted && !Carries(LocalPlayerId(), m_markerItem))
    {
        return;
    }
    // The note stuck beside a locked terminal
    if (focus.entity.IsValid() && focus.entity == m_missionProps.HintNote())
    {
        m_deviceNote = "A note stuck by the terminal: \"" + m_missionProps.HintText() + "\"";
        m_deviceNoteFor = 6.0f;
        m_hintRead = true;
        return;
    }
    // The loadout locker is everybody's own
    if (focus.kind == InteractionKind::Loadout)
    {
        // What comes out of it goes on a suit
        if (!SuitWorn(LocalPlayerId()) && KitFrom() != Loadouts::Source::Everything)
        {
            PlayNamed("UI/back", m_renderEye, 0.5f, 0.7f, false);
            return;
        }
        m_loadoutOpen ? CloseLoadout() : OpenLoadout();
        return;
    }
    if (focus.kind == InteractionKind::SuitLocker)
    {
        OpenSuitLocker();
        return;
    }
    // The boarding door
    if (focus.kind == InteractionKind::Hatch)
    {
        if (m_campaignOpen)
        {
            AskCampaign(CampaignAction::Door, m_campaign.doorOpen ? 0 : 1);
            PlayNamed("UI/confirm", m_renderEye, 0.5f, 0.8f, false);
        }
        return;
    }
    // The helm: setting out on the course plotted, asked of the host
    if (focus.kind == InteractionKind::Helm)
    {
        if (m_campaignOpen)
        {
            SetOut();
        }
        return;
    }
    // Is the navigation console, in a campaign
    if (focus.kind == InteractionKind::Deploy && focus.payload == 0 && m_campaignOpen)
    {
        // Somebody else at it already
        m_mapOpen ? CloseSystemMap() : OpenSystemMap();
        return;
    }
    if (focus.kind == InteractionKind::Terminal && !(m_mission.powered && m_mission.supplied))
    {
        m_missionFoundNoPower = true;
        PlayNamed("World/terminal_dead", m_missionPlan.terminal, 0.7f);
        return;
    }

    // A client asks
    if (m_sessionMode == SessionMode::Client)
    {
        // The one thing worth checking before asking
        if (focus.kind == InteractionKind::Pickup)
        {
            const WorldObjects::Pickup* pickup = m_world.GetPickup(focus.payload);
            if (pickup != nullptr && !m_inventory.CanAdd(m_items, pickup->item, 1))
            {
                m_app->GetConsole().Print(NoRoomFor(pickup->item));
                return;
            }
        }
        // A crate: which gun, and what it is short of
        if (focus.kind == InteractionKind::AmmoCrate)
        {
            const AmmoNeed need = AmmunitionShort();
            if (need.rounds <= 0 || focus.payload >= kAmmoCrateIndices)
            {
                PlayUiTick("UI/back", 0.5f, 0.8f);
                return;
            }
            m_ammoWanted = need.gun;
            m_client.SendInteract(static_cast<uint8_t>(focus.kind), static_cast<uint16_t>(focus.payload | (std::min(need.rounds, 127) << kAmmoCrateBits)), static_cast<uint16_t>(need.gun));
            return;
        }
        m_client.SendInteract(static_cast<uint8_t>(focus.kind), static_cast<uint16_t>(focus.payload));
        return;
    }

    PerformInteraction(focus.kind, focus.payload, LocalPlayerId());
}

void PredationGame::DropSelected()
{
    if (m_hidingSpot >= 0)
    {
        return;
    }
    const Inventory::Slot slot = m_inventory.Selected();
    if (slot.IsEmpty())
    {
        return;
    }

    // What this one is carrying goes with it
    const bool inHand = m_inventory.SelectedSlot() == m_ammoSlot && m_weapon.HasWeapon();
    const int rounds = inHand ? m_weapon.rounds : slot.rounds;
    const int reserve = inHand ? m_weapon.reserve : slot.reserve;
    const int side = inHand ? m_weapon.side : slot.side;

    const int removed = m_inventory.RemoveFromSlot(m_inventory.SelectedSlot(), 1);
    if (removed <= 0)
    {
        return;
    }
    if (inHand)
    {
        m_weapon = WeaponState{};
        m_ammoSlot = Inventory::kNoSlot;
    }

    const PlayerView& view = m_player.View();
    const glm::vec3 origin = ClearDropPoint(view.eyePosition, view.eyePosition + view.Forward() * 0.6f);
    const glm::vec3 throwVelocity = view.Forward() * 2.5f;

    DropIntoWorld(slot.item, removed, rounds, reserve, origin, throwVelocity, side);
}

glm::vec3 PredationGame::ClearDropPoint(const glm::vec3& eye, const glm::vec3& wanted) const
{
    const glm::vec3 along = wanted - eye;
    const float length = glm::length(along);
    if (length < 1e-3f)
    {
        return wanted;
    }
    const glm::vec3 direction = along / length;
    constexpr float kRoom = 0.35f; // about half the largest thing carried
    const RayHit hit = m_app->GetPhysics().RayCastStatic(eye, direction, length + kRoom);
    if (!hit)
    {
        return wanted;
    }
    return eye + direction * std::max(hit.distance - kRoom, 0.05f);
}

int PredationGame::DropIntoWorld(ItemId item, int count, int rounds, int reserve,
                                 const glm::vec3& origin, const glm::vec3& velocity, int side)
{
    if (m_sessionMode == SessionMode::Client)
    {
        DropMessage message;
        message.item = static_cast<uint16_t>(item);
        message.count = static_cast<uint8_t>(count);
        message.rounds = LoadToWire(rounds);
        message.reserve = LoadToWire(reserve);
        message.side = SideToWire(side);
        message.position = origin;
        message.velocity = velocity;
        m_client.SendDrop(message);
        return -1;
    }

    const int index =
        m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items,
                            item, count, origin, velocity, rounds, reserve, -1, side);
    MakeNoise(NoiseKind::Item, origin, NoiseReach::kItem, -1);

    // Everyone else has to see it land, and it has to be there to pick up
    if (m_sessionMode == SessionMode::Host && index >= 0)
    {
        m_host.Broadcast(PickupSpawnedEvent(static_cast<uint16_t>(index), static_cast<uint16_t>(item),
                                            static_cast<uint8_t>(count), LoadToWire(rounds),
                                            LoadToWire(reserve), origin, velocity, SideToWire(side)));
    }
    return index;
}

void PredationGame::HandTo(uint8_t player, ItemId item, const glm::vec3& origin)
{
    const int index = DropIntoWorld(item, 1, -1, -1, origin, glm::vec3(0.0f));
    if (index >= 0)
    {
        PerformInteraction(InteractionKind::Pickup, index, player);
    }
}

void PredationGame::SettleDrive(int pickup, const glm::vec3& at)
{
    if (m_missionPlan.AtRack() || !m_missionPlan.HasDrive())
    {
        return;
    }
    const glm::vec3 out = m_missionPlan.lean * glm::vec3(-std::sin(m_missionPlan.terminalYaw), 0.0f, -std::cos(m_missionPlan.terminalYaw));
    const glm::vec3 inside = m_missionPlan.driveAt + out * (MissionSpec::kDriveIn - MissionSpec::kDriveOut);
    const bool already = glm::distance(at, m_missionPlan.driveAt) < 0.02f;
    if (already || glm::distance(at, inside) < 0.02f)
    {
        m_world.SlideOut(pickup, m_app->GetPhysics(), inside, m_missionPlan.driveAt, m_missionPlan.lean * glm::angleAxis(m_missionPlan.terminalYaw, glm::vec3(0.0f, 1.0f, 0.0f)), already);
    }
}

// Everything you were carrying goes on the floor where you fell
void PredationGame::DropEverything()
{
    const glm::vec3 at = m_player.State().position + glm::vec3(0.0f, 0.35f, 0.0f);
    for (int i = 0; i < m_inventory.SlotCount(); ++i)
    {
        const Inventory::Slot slot = m_inventory.At(i);
        if (slot.IsEmpty())
        {
            continue;
        }
        // Whatever was in the hand carries its live magazine
        const bool inHand = i == m_ammoSlot && m_weapon.HasWeapon();
        const int rounds = inHand ? m_weapon.rounds : slot.rounds;
        const int reserve = inHand ? m_weapon.reserve : slot.reserve;
        const int side = inHand ? m_weapon.side : slot.side;

        const float angle = glm::two_pi<float>() * static_cast<float>(i) /
                            static_cast<float>(std::max(m_inventory.SlotCount(), 1));
        const glm::vec3 scatter{std::cos(angle) * 1.2f, 1.4f, std::sin(angle) * 1.2f};
        DropIntoWorld(slot.item, slot.count, rounds, reserve, at, scatter, side);
    }

    m_inventory.Clear();
    m_weapon = WeaponState{};
    m_ammoSlot = Inventory::kNoSlot;
}

void PredationGame::EnterHidingSpot(int index)
{
    WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(index);
    // Taken by somebody else, no. Taken by us is how a client hears it
    if (spot == nullptr || (spot->occupied && spot->occupant != LocalPlayerId()))
    {
        return;
    }

    spot->occupied = true;
    spot->occupant = LocalPlayerId();
    m_hidingSpot = index;
    // Held, and stepped in turning round; the door shut behind (UpdateLockerStep)
    const glm::vec3 feet = m_player.State().position;
    m_player.Attach(feet, m_lookYaw);
    m_lockerStep = {0.0f, false, spot->doorIndex, feet, spot->insidePosition, m_lookYaw, spot->insideYaw};
    m_interactions.SetVerb(spot->entity, "Leave");
    m_app->GetConsole().Print("Hidden. Press " + KeyFor(m_app->GetInput(), "interact") + " to leave.");
}

void PredationGame::PressInteract()
{
    // Sitting, it is getting up
    if (m_mySeat >= 0 && m_interactions.CurrentFocus().valid && !DeviceOpen())
    {
        TryInteract();
        return;
    }
    if (m_mySeat >= 0 && !DeviceOpen())
    {
        GetUp();
        return;
    }
    // Up close to a device, it is stepping back from it
    if (DeviceOpen())
    {
        LeaveDevice();
        return;
    }
    // Alive it opens doors, and so does a drone
    if (Hands())
    {
        TryInteract();
    }
    else if (!m_supportDrone.Active())
    {
        m_spectateNext = true;
    }
}

void PredationGame::GetUp()
{
    if (m_mySeat >= 0)
    {
        const int payload = m_mySeat >= kChairs ? m_mySeat : (m_map == MapChoice::Facility ? kSeats : 0) + m_mySeat;
        if (m_sessionMode == SessionMode::Client)
        {
            m_client.SendInteract(static_cast<uint8_t>(InteractionKind::Seat), static_cast<uint16_t>(payload));
        }
        else
        {
            PerformSeatInteraction(payload, LocalPlayerId());
        }
    }
}

void PredationGame::LeaveHidingSpot()
{
    WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(m_hidingSpot);
    m_hidingSpot = -1;
    if (spot == nullptr)
    {
        return;
    }
    spot->occupied = false;
    m_world.SetDoorOpen(spot->doorIndex, true, m_interactions);
    m_interactions.SetVerb(spot->entity, "Hide");
    // The door swung open pushes whoever is in it out a little
    m_lockerStep = {0.0f, true, spot->doorIndex, m_player.State().position, LockerOut(*spot), m_lookYaw, m_lookYaw};
}

glm::vec3 PredationGame::LockerOut(const WorldObjects::HidingSpot& spot) const
{
    glm::vec3 out = spot.exitPosition - spot.insidePosition;
    out.y = 0.0f;
    if (glm::length(out) < 0.01f)
    {
        return spot.exitPosition;
    }
    out = glm::normalize(out);
    constexpr float kPush = 0.35f;
    constexpr float kClear = 0.4f;
    float push = kPush;
    if (const RayHit hit = m_app->GetPhysics().RayCast(spot.exitPosition + glm::vec3(0.0f, 1.0f, 0.0f), out, kPush + kClear))
    {
        push = std::max(hit.distance - kClear, 0.0f);
    }
    return spot.exitPosition + out * push;
}

void PredationGame::UpdateLockerStep(float dt)
{
    LockerStep& step = m_lockerStep;
    if (step.t < 0.0f)
    {
        return;
    }
    if (!m_player.State().alive)
    {
        step.t = -1.0f;
        return;
    }
    // Out only once its door has swung most of the way open
    if (const WorldObjects::Door* door = step.leaving ? m_world.GetDoor(step.door) : nullptr; door != nullptr && step.t <= 0.0f)
    {
        const float swing = door->openYaw - door->closedYaw;
        if (std::abs(swing) > 1e-3f && (door->angle - door->closedYaw) / swing < 0.6f)
        {
            return;
        }
    }
    step.t = std::min(step.t + dt / (step.leaving ? 0.45f : 0.75f), 1.0f);
    const float t = step.t;
    // In: a step and a turn, easy at both ends. Out: shoved, fast and then slowing
    const float k = step.leaving ? 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t) : t * t * (3.0f - 2.0f * t);
    const glm::vec3 at = glm::mix(step.from, step.to, k) - glm::vec3(0.0f, 0.05f * std::sin(glm::pi<float>() * t), 0.0f);
    const float yaw = step.fromYaw + std::remainder(step.toYaw - step.fromYaw, glm::two_pi<float>()) * k;
    m_player.Attach(at, yaw);
    m_player.State().yaw = yaw;
    m_lookYaw = yaw;
    if (!step.leaving)
    {
        m_lookPitch *= 1.0f - k;
    }
    if (t < 1.0f)
    {
        return;
    }
    step.t = -1.0f;
    if (step.leaving)
    {
        m_player.Detach(step.to);
    }
    else
    {
        m_world.SetDoorOpen(step.door, false, m_interactions);
    }
}

void PredationGame::OnFixedUpdate(double fixedDt)
{
    const auto dt = static_cast<float>(fixedDt);
    m_world.Update(m_scene, m_app->GetPhysics(), m_interactions, dt);
    UpdateLockerStep(dt);
    UpdateFloating(dt);
    UpdateKnocks(dt);
    // An airlock cycling (WorldObjects::SetDoorOpen)
    {
        const std::vector<WorldObjects::Door>& doors = m_world.Doors();
        const std::vector<WorldObjects::Chamber>& airlocks = m_world.Chambers();
        m_airlockWas.resize(airlocks.size());
        for (size_t i = 0; i < airlocks.size(); ++i)
        {
            const WorldObjects::Chamber& airlock = airlocks[i];
            AirlockHeard& was = m_airlockWas[i];
            const float through = airlock.Cycling(doors);
            const glm::vec3 middle = airlock.middle + glm::vec3(0.0f, 1.2f, 0.0f);
            if (was.through < 0.0f && through >= 0.0f)
            {
                PlayNamed(airlock.Filling(doors) ? "World/airlock_fill" : "World/airlock_drain", middle, 0.85f, 1.0f, true);
            }
            was.through = through;
            for (int d = 0; d < 2; ++d)
            {
                const WorldObjects::Door& door = doors[static_cast<size_t>(d == 0 ? airlock.inner : airlock.outer)];
                const bool open = door.target != door.closedYaw;
                const bool asked = door.openIn >= 0.0f;
                const glm::vec3 at = door.hinge + glm::vec3(0.0f, 1.2f, 0.0f);
                if (asked && !was.asked[d])
                {
                    PlayNamed("World/airlock_lever", at, 0.8f, 1.0f, true);
                }
                if (open && !was.open[d])
                {
                    PlayNamed("World/airlock_open", at, 0.9f, 1.0f, true);
                }
                if (door.angle == door.closedYaw && !was.shut[d])
                {
                    PlayNamed("World/airlock_shut", at, 0.9f, 1.0f, true);
                }
                was.asked[d] = asked;
                was.open[d] = open;
                was.shut[d] = door.angle == door.closedYaw;
            }
        }
    }

    PlayerInput input = BuildPlayerInput();
    if (m_screen == Screen::Title || DeviceOpen() || m_suitLockerOpen)
    {
        input = PlayerInput{};
        input.yaw = m_player.State().yaw;
        input.pitch = m_player.State().pitch;
    }
    m_lastInput = input;
    // Dead counts as restrained
    const bool restrained = m_hidingSpot >= 0 || m_mySeat >= 0 || m_cameraMode == CameraMode::Fly || !m_player.State().alive ||
                            HeldLocally();

    WeaponInput weaponInput;
    if (!restrained && !m_inventoryOpen && !LockerOpen() && !m_mapOpen && !DeviceOpen() && !CinematicHoldsPlayers())
    {
        Input& raw = m_app->GetInput();
        // Held, or pressed since the last tick
        // Not until the weapon is out
        const bool drawn = m_weaponDraw >= 1.0f && m_weaponHolster >= 1.0f;
        weaponInput.trigger = drawn && ((raw.IsActionDown("fire") && !m_clickSpent) || m_firePressLatch || m_debugTriggerTicks > 0);
        // A burner will not burn under water, nor with no air
        if (const WeaponDefinition* burner = EquippedWeapon(); burner != nullptr && burner->flame && weaponInput.trigger && Smothered(DrawnMuzzle()))
        {
            // Its igniter, and the gas going nowhere
            if (!m_smotheredWas)
            {
                PlaySound(Sounds("Weapons/flamethrower_no_air").Pick(), DrawnMuzzle(), m_earInVacuum ? 1.4f : 0.6f, 1.0f, false);
            }
            m_smotheredWas = true;
            weaponInput.trigger = false;
        }
        else
        {
            m_smotheredWas = false;
        }
        // Only where the sights would mean anything
        weaponInput.aim = drawn && (((cv_aimToggle.Get() ? m_aimToggleState : raw.IsActionDown("aim")) && !m_clickSpent) || m_debugAim) && m_body.AimHasRoom();
        // The press itself is noticed in OnUpdate, once per frame, and held here
        weaponInput.reload = m_reloadLatch > 0;
    }
    {
        const SuitFit fit = SuitFitOf(LocalPlayerId());
        weaponInput.hands = fit[SuitFit::Reloads];
        weaponInput.kick = fit[SuitFit::Recoil];
    }
    m_firePressLatch = false;
    m_debugTriggerTicks = std::max(m_debugTriggerTicks - 1, 0);

    m_shots.clear();
    if (const WeaponDefinition* definition = EquippedWeapon())
    {
        WeaponSim::Step(*definition, weaponInput, m_weapon, MuzzlePosition(), AimDirection(), dt, m_shots);
        input.speedScale = 1.0f - (1.0f - definition->aimSpeedScale) * m_weapon.aim;
    }
    else
    {
        WeaponSim::Step(WeaponDefinition{}, weaponInput, m_weapon, MuzzlePosition(), AimDirection(), dt,
                        m_shots);
    }

    // A click, and nothing
    if (weaponInput.trigger && !m_dryTriggerWas && EquippedWeapon() != nullptr && m_weapon.rounds <= 0 &&
        m_weapon.reserve <= 0 && !m_weapon.IsReloading())
    {
        PlayNamed("Weapons/" + EquippedWeapon()->key + "_dry_fire", MuzzlePosition(), 0.6f, 1.0f, false);
    }
    m_dryTriggerWas = weaponInput.trigger;

    // Whatever the weapon just kicked goes into the player's own aim
    ApplyRecoilToView();

    // Single player, so this process is the authority
    ResolveShots();

    // The request is held for half a second
    m_reloadLatch = m_weapon.IsReloading() ? 0 : std::max(m_reloadLatch - 1, 0);

    if (m_hidingSpot >= 0 || m_mySeat >= 0)
    {
        // Hidden: the player can still look around, and that is all
        input.move = glm::vec2(0.0f);
        input.jump = false;
        input.lean = 0.0f;
        input.crouchHeld = false;
        input.proneHeld = false;
        m_crouchToggleState = false;
        m_proneToggleState = false;
        m_forceCrouch = false;
        m_forceProne = false;
    }
    if (m_mySeat >= 0)
    {
        glm::vec3 seatEye;
        glm::quat turn;
        glm::vec3 stand;
        if (SeatPose(m_mySeat, seatEye, turn, stand))
        {
            const glm::quat look = turn * glm::angleAxis(m_seatLookYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(m_seatLookPitch, glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::vec3 ahead = look * glm::vec3(0.0f, 0.0f, -1.0f);
            input.yaw = std::atan2(ahead.x, -ahead.z);
            input.pitch = std::asin(std::clamp(ahead.y, -0.99f, 0.99f));
        }
    }
    if (m_cameraMode == CameraMode::Fly)
    {
        // The free camera is an inspection tool
        input.move = m_debugMove;
        input.jump = false;
        input.yaw = m_player.State().yaw;
        input.pitch = m_player.State().pitch;
    }

    // The water to swim in, as the site has it now
    UpdateWater();
    UpdateHull(dt);
    UpdateLockouts();
    UpdateAirlocks(static_cast<float>(fixedDt));
    // Wading: slower the deeper the water (or acid)
    using Liquid = SiteMap::Look::Liquid;
    const Liquid liquid = WaterLand().GetLook().liquid;
    if (WaterLand().Built() && WaterLand().Contains(m_player.State().position))
    {
        const glm::vec3 at = m_player.State().position;
        float surface = 0.0f;
        bool flooded = false;
        const float water = WaterLand().WaterAt(at, surface, &flooded);
        const float depth = flooded                                              ? surface - at.y
                            : liquid == Liquid::Water || liquid == Liquid::Acid ? std::min(water, surface - at.y)
                                                                                 : 0.0f;
        const float slowed = depth > 0.05f ? glm::mix(1.0f, 0.45f, glm::smoothstep(0.1f, 0.9f, depth)) : 1.0f;
        // Jumping out of it is no quicker than wading
        m_wading = m_player.State().grounded || m_player.State().swimming ? slowed : std::min(m_wading, slowed);
        input.speedScale *= m_wading;
    }
    else
    {
        m_wading = 1.0f;
    }

    // The lifts first
    UpdateLifts(dt);

    // A client by its look, as the host has only that to go by
    m_player.SetBodyHeading(m_sessionMode == SessionMode::Client ? std::numeric_limits<float>::quiet_NaN() : m_body.BodyYaw());
    FitSuits();
    if (!StepSession(input, dt))
    {
        m_player.Step(input, dt);
    }
    // Nor further round an outpost than its ground goes (BuildOutpostGround)
    const bool carried = m_mySeat >= 0 || m_cine.Active();
    if (!carried && OutpostStanding() && m_player.State().alive && m_outpostGround.Contains(m_player.State().position))
    {
        const glm::vec3 at = m_player.State().position;
        const glm::vec3 kept = m_outpostGround.WithinRoam(at);
        if (glm::distance(glm::vec2(at.x, at.z), glm::vec2(kept.x, kept.z)) > 1.0e-3f)
        {
            m_player.Teleport(kept);
            if (m_time - m_roamToldAt > 4.0)
            {
                m_roamToldAt = m_time;
                ShowCampaignNotice("Out of the ship's comms range. Turn back.");
            }
        }
    }
    // No further round a site than anybody may go (SiteTerrain::kRoam)
    if (!carried && m_facility.Built() && m_player.State().alive && m_facility.Contains(m_player.State().position))
    {
        const glm::vec3 at = m_player.State().position;
        const glm::vec3 kept = m_facility.WithinRoam(at);
        if (glm::distance(at, kept) > 1.0e-3f)
        {
            m_player.Teleport(kept);
            if (m_time - m_roamToldAt > 4.0)
            {
                m_roamToldAt = m_time;
                ShowCampaignNotice("Out of the shuttle's comms range. Turn back.");
            }
        }
        // Water is swum in (PlayerController::StepSwim)
        const float depth = std::min(m_facility.Terrain().WaterDepth(at.x, at.z), m_facility.Terrain().WaterSurface(at.x, at.z) - at.y);
        if (liquid != Liquid::Ice && liquid != Liquid::Lava)
        {
            if (liquid == Liquid::Acid && depth > 1.0f && glm::length(m_lastWadable) > 0.0f)
            {
                m_player.Teleport(m_lastWadable);
            }
            else if (depth < 0.8f && m_player.State().grounded)
            {
                m_lastWadable = at;
            }
        }
    }
    // The suit against the world, for everybody (PredationGameSuit.cpp)
    UpdateSuits(dt);
    UpdateDrone(input, dt);
    if (m_sessionMode == SessionMode::Host)
    {
        m_host.SetPlayerDrone(0, LocalDroneState());
    }
    else if (m_sessionMode == SessionMode::Client)
    {
        m_client.SetDrone(LocalDroneState());
    }

    UpdateHostLost();
    UpdateRespawns(dt);
    // A navigation rebuild finished on a worker thread goes in here
    FinishNavRebuild();
    {
        PRED_PROFILE_SCOPE("Fixed: creatures");
        // Not while a cinematic holds the world
        if (!CinematicHoldsWorld())
        {
            UpdateCreatures(dt);
        }
    }
    UpdateDroneThreats(dt);
    UpdateWipe(dt);
    FitBelt();
    UpdateSeen(dt);
    UpdateMission(dt);
    UpdateShip();

    // The toggles mirror the stance the body is actually in, every tick
    const bool swimming = m_player.State().swimming;
    if (cv_crouchToggle.Get() && !swimming)
    {
        if (m_toggleSwimming)
        {
            m_crouchToggleState = false;
            m_proneToggleState = false;
        }
        else
        {
            m_crouchToggleState = m_player.State().stance == PlayerStance::Crouching;
            m_proneToggleState = m_player.State().stance == PlayerStance::Prone;
        }
    }
    m_toggleSwimming = swimming;
}

void PredationGame::OnUpdate(double dt, double alpha)
{
    // Paused alone
    {
        const bool held = m_paused && m_sessionMode == SessionMode::Offline && m_screen == Screen::Playing;
        if (held != m_worldHeld)
        {
            m_worldHeld = held;
            m_app->SetSimulationHeld(held);
            m_app->GetAudio().SetWorldHeld(held);
        }
    }
    const double frame = dt;
    dt = m_worldHeld ? 0.0 : dt;
    m_time += dt;
    // Begun from the title's MULTIPLAYER
    if (m_openWhenPlaying && m_screen == Screen::Playing)
    {
        m_openWhenPlaying = false;
        OpenToMultiplayer();
    }
    // Made as soon as the ship is over it
    if (IsAuthority() && m_campaignOpen && m_siteToBuild != 0 && m_shipReady && m_map == MapChoice::Ship && !m_cine.Active() &&
        Travel::SecondsToOver(m_campaign) <= 0.0f)
    {
        ChangeFacility(m_siteToBuild, true);
    }
    if (m_arriveBeside && m_siteToBuild == 0 && !m_siteWork.Running() && m_facility.Built() && IsAuthority() && m_screen == Screen::Playing && !m_cine.Active())
    {
        m_arriveBeside = false;
        if (m_map == MapChoice::Ship && m_facility.Plan().InSpace() && m_shipOrbiting == m_facility.Seed() && !m_campaign.travel.underway)
        {
            if (const char* film = m_facility.Plan().hull.ship != nullptr ? "ship_arrive_drifter" : "ship_arrive_hull"; HasCinematic(film))
            {
                PlayCinematic(film, 0.0f, true);
            }
        }
    }
    // Down onto a hub's field once the ship is over it and it is made
    if (m_portToLand >= 0 && IsAuthority() && m_campaignOpen && m_map == MapChoice::Ship && !m_cine.Active() && Travel::SecondsToOver(m_campaign) <= 0.0f &&
        !m_outpostWork.Running())
    {
        const StarSystem* system = CurrentSystem();
        const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
        const int region = m_portToLand;
        m_portToLand = -1;
        if (body != nullptr && !m_campaign.landed && !m_campaign.travel.underway && m_campaign.travel.region == region && RegionIsPort(*body, region))
        {
            LandAtPort(*body, region);
        }
    }
    if (m_siteBuildIn > 0 && --m_siteBuildIn == 0 && m_siteToBuild != 0)
    {
        ChangeFacility(m_siteToBuild, true);
    }
    UpdateSiteWork();
    UpdatePerfReport();
    m_world.Show(m_scene, static_cast<float>(alpha));

    Application& app = *m_app;
    Input& input = app.GetInput();
    Renderer& renderer = app.GetRenderer();
    const auto deltaSeconds = static_cast<float>(dt);
    // A frame that took long enough to be seen as a stutter
    if (frame > 0.03 && (m_screen == Screen::Playing || m_screen == Screen::Title))
    {
        // With what took the time in it, the longest parts first
        std::vector<FrameStats::Timing> parts = FrameStats::Instance().Timings();
        std::sort(parts.begin(), parts.end(), [](const FrameStats::Timing& a, const FrameStats::Timing& b) { return a.milliseconds > b.milliseconds; });
        std::string where;
        for (size_t i = 0; i < parts.size() && i < 3; ++i)
        {
            where += fmt::format("{}{} {:.0f}", i > 0 ? ", " : "", parts[i].name, parts[i].milliseconds);
            where += parts[i].idle > 1.0 ? fmt::format(" ({:.0f} waiting)", parts[i].idle) : "";
        }
        PRED_LOG_INFO(Engine, "Long frame: {:.0f} ms{} [{}]", frame * 1000.0, m_cine.Active() ? " (in a cinematic)" : m_screen == Screen::Title ? " (title)" : "",
                      where);
    }

    {
        LapTimer laps;
        UpdateCampaign(deltaSeconds);
        laps.Mark("Update: campaign");
        UpdateContracts(deltaSeconds);
        laps.Mark("Update: contracts");
        UpdateShipTerminal(deltaSeconds);
        laps.Mark("Update: terminal");
        UpdateStands(deltaSeconds);
        laps.Mark("Update: workshop");
    }
    {
        PRED_PROFILE_SCOPE("Update: travel");
        // The ship the campaign has (bought at a yard), and every ladder to climb
        ApplyShipKind(m_campaignOpen ? m_campaign.ship : std::string("promise"));
        m_ladders = m_facility.Ladders();
        m_ladders.insert(m_ladders.end(), m_ship.Ladders().begin(), m_ship.Ladders().end());
        m_ladders.insert(m_ladders.end(), m_outpostInteriors.Ladders().begin(), m_outpostInteriors.Ladders().end());
        UpdateTravel(deltaSeconds);
        // The shuttle bay's pressure and its doors, through cinematics too
        m_ship.UpdateBay(m_scene, m_app->GetMeshes(), deltaSeconds, DoorwayBlocked(&ShipMap::InBayDoorway), !m_cine.Active() && !m_bayLaunching);
    }

    // Input that is sampled per frame
    LapTimer laps;
    SampleLook(deltaSeconds);
    UpdateGrabbedView(deltaSeconds);

    // The editor drives its own camera and hides the world
    if (m_editor.IsOpen())
    {
        const bool wantLook = input.IsMouseDown(MouseButton::Right) &&
                              (m_editorLooking || !app.IsUiCapturingMouse());
        if (wantLook != m_editorLooking)
        {
            m_editorLooking = wantLook;
            m_wantMouseCaptured = wantLook;
            UpdateMouseCapture();
        }
        if (m_editorLooking && !m_discardNextMouseDelta)
        {
            const glm::vec2 delta = input.MouseDelta();
            const float sensitivity = glm::radians(cv_mouseSensitivity.Get());
            m_lookYaw += delta.x * sensitivity;
            m_lookPitch = std::clamp(m_lookPitch - delta.y * sensitivity, glm::radians(-89.0f),
                                     glm::radians(89.0f));
        }
        m_discardNextMouseDelta = false;

        m_editor.Camera().yaw = m_lookYaw;
        m_editor.Camera().pitch = m_lookPitch;
        m_editor.Camera().moveSpeed = m_editor.CameraSpeed();
        m_editor.Camera().ctrlMovesDown = false;
        const bool typing = ImGui::GetIO().WantCaptureKeyboard;
        if (!typing)
        {
            m_editor.Camera().Update(input, deltaSeconds, false);
            const float vertical = (input.IsActionDown("lean_right") ? 1.0f : 0.0f) -
                                   (input.IsActionDown("lean_left") ? 1.0f : 0.0f);
            m_editor.Camera().position.y += vertical * m_editor.CameraSpeed() * deltaSeconds;
        }
        m_editor.Update(m_editorScene, app.GetMeshes(), deltaSeconds);
        UpdateEditorBody(deltaSeconds);

        // The editor knows how big the model is and the game owns the camera
        glm::vec3 framePosition{0.0f};
        glm::vec3 frameTarget{0.0f};
        if (m_editor.TakeFrameRequest(framePosition, frameTarget))
        {
            m_camera.position = framePosition;
            const glm::vec3 toTarget = frameTarget - framePosition;
            if (glm::length(toTarget) > 1e-4f)
            {
                const glm::vec3 look = glm::normalize(toTarget);
                m_lookYaw = std::atan2(look.x, -look.z);
                m_lookPitch = std::asin(std::clamp(look.y, -1.0f, 1.0f));
            }
            m_editor.Camera().position = m_camera.position;
        }

        m_camera = m_editor.Camera();

        // Pointing at the viewport
        if (!m_editorLooking && (!app.IsUiCapturingMouse() || m_editor.Dragging()))
        {
            const float width = static_cast<float>(std::max<int>(renderer.Width(), 1));
            const float height = static_cast<float>(std::max<int>(renderer.Height(), 1));
            const glm::vec2 pointer = input.MousePosition();

            const float aspect = width / height;
            const float halfHorizontal = std::tan(glm::radians(cv_fov.Get()) * 0.5f);
            const float halfVertical = halfHorizontal / aspect;
            const float x = (pointer.x / width) * 2.0f - 1.0f;
            const float y = 1.0f - (pointer.y / height) * 2.0f;

            const glm::vec3 forward = m_camera.Forward();
            const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
            const glm::vec3 up = glm::cross(right, forward);
            const glm::vec3 direction = glm::normalize(forward + right * (x * halfHorizontal) +
                                                       up * (y * halfVertical));
            // A press either grabs a handle or selects
            if (input.WasMousePressed(MouseButton::Left))
            {
                if (!m_editor.BeginDrag(m_camera.position, direction))
                {
                    m_editor.SelectUnderRay(m_camera.position, direction);
                }
            }
            else if (m_editor.Dragging())
            {
                if (input.IsMouseDown(MouseButton::Left))
                {
                    m_editor.UpdateDrag(m_camera.position, direction);
                }
                else
                {
                    m_editor.EndDrag();
                }
            }
        }

        if (!app.IsConsoleOpen() && !app.IsUiCapturingKeyboard())
        {
            const bool control =
                input.IsKeyDown(SDL_SCANCODE_LCTRL) || input.IsKeyDown(SDL_SCANCODE_RCTRL);
            const bool shift =
                input.IsKeyDown(SDL_SCANCODE_LSHIFT) || input.IsKeyDown(SDL_SCANCODE_RSHIFT);
            if (control && input.WasKeyPressed(SDL_SCANCODE_Z))
            {
                if (shift)
                {
                    m_editor.Redo();
                }
                else
                {
                    m_editor.Undo();
                }
            }
            if (control && input.WasKeyPressed(SDL_SCANCODE_Y))
            {
                m_editor.Redo();
            }
            if (!control && input.WasKeyPressed(SDL_SCANCODE_F))
            {
                m_editor.FrameModel();
            }
        }
    }

    // The cinematic editor has the pointer and the keys while it is open
    UpdateCinematicEditor(deltaSeconds);

    // Nothing bound to a game key does anything at the menu
    const bool dead = !m_player.State().alive;
    if (!app.IsConsoleOpen() && m_screen == Screen::Playing && dead && !CinematicHoldsPlayers())
    {
        if (input.WasActionPressed("jump"))
        {
            m_jumpLatch = true;
        }
        if (input.WasActionPressed("flashlight") && m_supportDrone.Active())
        {
            m_supportDrone.lightOn = !m_supportDrone.lightOn;
            PlayNamed(m_supportDrone.lightOn ? "Player/torch_on" : "Player/torch_off", m_supportDrone.Position(), 0.4f, 1.2f, true);
        }
        if (input.WasActionPressed("interact") && !m_paused)
        {
            PressInteract();
        }
#if PRED_DEV_TOOLS
        if (input.WasActionPressed("toggle_camera"))
        {
            NextCamera();
        }
        if (input.WasActionPressed("respawn"))
        {
            RespawnLocalPlayer(m_spawnPoint);
        }
#endif
    }

    // Nor does anything while dead
#if PRED_DEV_TOOLS
    // The mouse to the F3 menu and back, the game going on behind it
    if (m_screen == Screen::Playing && !m_paused && app.IsOverlayVisible() && input.WasActionPressed("tools_mouse"))
    {
        m_wantMouseCaptured = !m_wantMouseCaptured;
    }
#endif
    // A click begun on a menu does nothing in the world, the button still down as the menu goes
    if (m_screen != Screen::Playing || m_paused || m_inventoryOpen || LockerOpen() || m_mapOpen || app.IsConsoleOpen() || !m_wantMouseCaptured)
    {
        m_clickSpent = true;
    }
    else if (!input.IsActionDownRaw("fire") && !input.IsActionDownRaw("aim"))
    {
        m_clickSpent = false;
    }
    if (!app.IsConsoleOpen() && m_screen == Screen::Playing && !dead && !m_paused && !CinematicHoldsPlayers())
    {
        if (input.WasActionPressed("jump"))
        {
            m_jumpLatch = true;
        }
        // The same for the weapon
        if (input.WasActionPressed("reload"))
        {
            m_reloadLatch = 30;
        }
        // Not a click that was aimed at a menu
        if (input.WasActionPressed("fire") && !m_clickSpent && !m_paused && !m_inventoryOpen && !LockerOpen() && !m_mapOpen && !DeviceOpen() && !CinematicHoldsPlayers() &&
            !ImGui::GetIO().WantCaptureMouse)
        {
            m_firePressLatch = true;
        }
        if (input.WasActionPressed("crouch"))
        {
            m_crouchPressLatch = true;
        }
        if (input.WasActionPressed("prone"))
        {
            m_pronePressLatch = true;
        }
        if (input.WasActionPressed("sprint") && cv_sprintToggle.Get())
        {
            m_sprintToggleState = !m_sprintToggleState;
        }
        if (cv_aimToggle.Get())
        {
            m_aimToggleState = EquippedWeapon() != nullptr && m_aimToggleState != input.WasActionPressed("aim");
        }
        if (cv_leanToggle.Get())
        {
            for (const float side : {-1.0f, 1.0f})
            {
                if (input.WasActionPressed(side < 0.0f ? "lean_left" : "lean_right"))
                {
                    m_leanToggleState = m_leanToggleState == side ? 0.0f : side;
                }
            }
            // Running or swimming straightens you up
            m_leanToggleState = input.IsActionDown("sprint") || m_player.State().swimming ? 0.0f : m_leanToggleState;
        }
        // Not with the navigation open
        if (input.WasActionPressed("interact") && !m_mapOpen && !m_suitLockerOpen)
        {
            PressInteract();
        }
        if (input.WasActionPressed("drop") && !DeviceOpen())
        {
            DropSelected();
        }
        if (input.WasActionPressed("inventory") && !DeviceOpen())
        {
            m_loadoutOpen = false;
            m_suitLockerOpen = false;
            m_inventoryOpen = !m_inventoryOpen;
            // The panel is clickable
            m_wantMouseCaptured = !m_inventoryOpen;
        }
        // Nothing changes hands while both of them are on a ledge
        const int bigSlot = m_inventory.TwoHandedSlot(m_items);
        if (bigSlot != Inventory::kNoSlot)
        {
            if (m_inventory.SelectedSlot() != bigSlot)
            {
                m_inventory.SelectSlot(bigSlot);
            }
            bool tried = std::abs(input.WheelDelta()) > 0.1f;
            for (int slot = 0; slot < std::min(m_inventory.SlotCount(), 8); ++slot)
            {
                tried = tried || (slot != bigSlot && input.WasActionPressed("slot_" + std::to_string(slot + 1)));
            }
            if (tried)
            {
                const ItemDefinition* big = m_items.Get(m_inventory.At(bigSlot).item);
                m_app->GetConsole().Print("Both hands are full: put the " + (big != nullptr ? big->name : std::string("load")) + " down first (drop).");
            }
        }
        else if (HandsAreFree() && !DeviceOpen() && !m_mapOpen && !LockerOpen() && !m_inventoryOpen && !ImGui::GetIO().WantCaptureMouse)
        {
            for (int slot = 0; slot < std::min(m_inventory.SlotCount(), 8); ++slot)
            {
                if (input.WasActionPressed("slot_" + std::to_string(slot + 1)))
                {
                    // Pressing the number for what is already out puts it away again
                    m_inventory.SelectSlot(m_inventory.SelectedSlot() == slot ? Inventory::kNoSlot
                                                                              : slot);
                }
            }
            if (const float wheel = input.WheelDelta(); std::abs(wheel) > 0.1f)
            {
                m_inventory.SelectNext(wheel > 0.0f ? -1 : 1);
            }
        }
#if PRED_DEV_TOOLS
        if (input.WasActionPressed("toggle_camera"))
        {
            NextCamera();
        }
#endif
        // Sitting: jumping up out of the seat is getting up
        if (m_mySeat >= 0 && input.WasActionPressed("jump") && !m_paused && !DeviceOpen())
        {
            GetUp();
        }
        const bool lampKey = input.WasActionPressed("flashlight") && SuitWorn(LocalPlayerId());
        if (lampKey && !m_torchOn && m_torchCharge <= 0.0f && !LampGlows())
        {
            PlayNamed("Player/torch_off", m_player.State().position, 0.45f, 0.8f, false);
            m_app->GetConsole().Print("The flashlight is dead. It needs a fresh battery.");
        }
        else if (lampKey)
        {
            m_torchOn = !m_torchOn;
            PlayNamed(m_torchOn ? "Player/torch_on" : "Player/torch_off", m_player.State().position, 0.45f, 1.0f, false);
        }
#if PRED_DEV_TOOLS
        if (input.WasActionPressed("respawn"))
        {
            RespawnLocalPlayer(m_spawnPoint);
        }
#endif
    }
    // Alive or dead
    if (!app.IsConsoleOpen() && m_screen == Screen::Playing && !CinematicFilmed() && !m_cineEditor.IsOpen())
    {
        if (input.WasActionPressed("quit_capture"))
        {
            // Escape opens the pause menu and frees the pointer
            if (m_paused && m_settingsOpen)
            {
                m_settingsOpen = false;
            }
            else if (DeviceOpen() && !m_paused)
            {
                LeaveDevice();
            }
            else if (m_loadoutOpen)
            {
                CloseLoadout();
            }
            else if (m_suitLockerOpen)
            {
                CloseSuitLocker();
            }
            else if (m_mapOpen)
            {
                CloseSystemMap();
            }
            else if (m_inventoryOpen)
            {
                m_inventoryOpen = false;
                m_wantMouseCaptured = true;
            }
            else
            {
                m_paused = !m_paused;
                m_wantMouseCaptured = !m_paused;
            }
        }
    }

    // Escape leaves the editor for the menu
    if (!app.IsConsoleOpen() && m_screen == Screen::Editor &&
        input.WasActionPressed("quit_capture") && !m_editorLooking)
    {
        ReturnToTitle();
    }
    UpdateMouseCapture();

    {
        const Creature* holder = CreatureHoldingMe();
        const bool giant = holder == nullptr && HeldLocally();
        m_player.FollowHold(m_player.State().alive ? HeldPoseOf(giant ? kGiantHolder : holder != nullptr ? holder->NetId() : kNotHeld, m_player.State().position, m_lookYaw)
                                                   : std::nullopt,
                            deltaSeconds);
    }
    m_player.UpdateView(deltaSeconds, static_cast<float>(alpha));
    if (cv_eyeLog.Get())
    {
        const PlayerView& eye = m_player.View();
        PRED_LOG_INFO(Gameplay, "eye {:.3f} over feet (wanted {:.3f}), feet y {:.3f} xz {:.2f} {:.2f}", eye.eyePosition.y - eye.renderPosition.y,
                      eye.eyeHeight + eye.stepOffset + eye.landingDip + eye.bobOffset, eye.renderPosition.y, eye.renderPosition.x, eye.renderPosition.z);
    }

    UpdateDroneVisuals(deltaSeconds);
    laps.Mark("Update: input, view");
    {
        PRED_PROFILE_SCOPE("Update: cinematic");
        UpdateCinematic(deltaSeconds);
        m_ship.PlaceFittings(m_scene);
        // Who sits where, after the cinematic has moved the shuttle this frame
        UpdateSeats(deltaSeconds);
        // The shuttles' back doors, where they are wanted
        UpdateShuttleDoors(deltaSeconds);
        // What rides in the shuttles with them
        UpdateShuttleScreens(deltaSeconds);
        UpdateAirScreens();
        CarryInShuttles();
        // The heat round them going into the air
        UpdatePlasma(deltaSeconds);
    }
    {
        PRED_PROFILE_SCOPE("Update: devices");
        UpdateDevices(deltaSeconds);
    }
    {
        PRED_PROFILE_SCOPE("Update: ship travel");
        UpdateShipTravel(deltaSeconds);
    }
    {
        PRED_PROFILE_SCOPE("Update: orders");
        UpdateOrders(deltaSeconds);
    }
    laps.Mark(nullptr);
    UpdateParticles(WorldSeconds(deltaSeconds));
    laps.Mark("Update: particles");
    m_splashes.Update(WorldSeconds(deltaSeconds));
    // Swimming at the surface, a splash with each stroke
    {
        const double now = m_campaign.clock;
        const double before = m_splashClock;
        m_splashClock = now;
        const auto strokes = [&](const PlayerState& state, const glm::vec3& at, int id)
        {
            const float speed = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
            if (!state.swimming || !m_swimWaterSet || speed < 0.5f || now <= before)
            {
                return;
            }
            const float surface = m_swimWater.SurfaceAt(at);
            // Under it, the strokes slower, heard as the water pushed past
            const bool under = at.y + m_player.Config().swimEyeHeight < surface - 0.2f;
            const double beat = under ? 1.1 : 0.75;
            const double offset = static_cast<double>(id) * 0.31;
            if (std::floor((now + offset) / beat) != std::floor((before + offset) / beat))
            {
                const float pitch = 0.94f + 0.12f * glm::fract(static_cast<float>(now) * 3.7f + static_cast<float>(id) * 0.37f);
                if (under)
                {
                    PlayNamed("Player/swim_under", at, 0.45f + 0.1f * speed, pitch, true);
                    return;
                }
                const glm::vec3 ahead{std::sin(state.yaw), 0.0f, -std::cos(state.yaw)};
                const glm::vec3 where = at + ahead * 0.6f;
                const glm::vec3 top{where.x, m_swimWater.SurfaceAt(where), where.z};
                m_splashes.Emit(top, 0.3f + 0.15f * speed, glm::vec3(0.8f, 0.85f, 0.9f));
                AddRipple(top, 0.9f);
                // A stroke as a stroke sounds
                PlayNamed("Player/water_in", top, 0.1f + 0.05f * speed, pitch * 1.55f, true);
                PlayNamed("Player/wade", top + ahead * 0.3f, 0.2f + 0.06f * speed, pitch * 1.08f, true);
            }
        };
        // Going into it, heard and seen
        const auto into = [&](const PlayerState& state, const glm::vec3& at, int id)
        {
            const bool was = m_wasSwimming[id];
            m_wasSwimming[id] = state.swimming;
            if (!state.swimming || was || !m_swimWaterSet)
            {
                return;
            }
            const glm::vec3 top{at.x, m_swimWater.SurfaceAt(at), at.z};
            const float hard = std::clamp(-state.velocity.y / 6.0f, 0.0f, 1.0f);
            PlayNamed("Player/water_in", top, 0.15f + 0.75f * hard, 0.95f + 0.1f * glm::fract(at.x * 7.3f + at.z * 3.1f), true);
            m_splashes.Emit(top, 0.3f + 0.9f * hard, glm::vec3(0.8f, 0.85f, 0.9f));
            AddRipple(top, 0.5f + 0.5f * hard);
        };
        into(m_player.State(), m_player.State().position, LocalPlayerId());
        for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
        {
            into(avatar->state, avatar->drawn, avatar->id);
        }
        // Coming up out of it, with your head
        if (m_underwaterBefore > 0.5f && m_underwater <= 0.5f && m_player.State().swimming)
        {
            PlayNamed("Player/surface", m_renderEye, 0.6f, 1.0f, false);
        }
        m_underwaterBefore = m_underwater;
        // Under it, the suit's breath let out every few seconds
        if (m_underwater > 0.5f && m_player.State().alive)
        {
            if (now >= m_exhaleAt)
            {
                const float wobble = glm::fract(static_cast<float>(now) * 1.37f);
                PlayNamed("Player/swim_under", m_renderEye, 0.28f + 0.08f * wobble, 0.6f + 0.08f * wobble, false);
                m_exhaleAt = now + 4.0 + 1.6 * static_cast<double>(wobble);
            }
        }
        else
        {
            m_exhaleAt = now + 1.8;
        }
        // Anybody in the water with it up their body, swimming or wading
        const auto wake = [&](const PlayerState& state, const glm::vec3& at, int id)
        {
            if (!m_swimWaterSet || now <= before || m_swimWater.depth(at) <= 0.0f)
            {
                return;
            }
            const float surface = m_swimWater.SurfaceAt(at);
            if (at.y > surface - 0.05f || at.y + m_player.Config().swimEyeHeight < surface - 0.3f)
            {
                return; // Dry, or wholly under it
            }
            const float speed = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
            const double beat = speed > 0.3f ? 0.2 : 1.3;
            const double offset = static_cast<double>(id) * 0.17;
            if (std::floor((now + offset) / beat) != std::floor((before + offset) / beat))
            {
                AddRipple(at, speed > 0.3f ? std::min(0.3f + 0.25f * speed, 0.8f) : 0.2f);
            }
        };
        strokes(m_player.State(), m_player.State().position, LocalPlayerId());
        wake(m_player.State(), m_player.State().position, LocalPlayerId());
        for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
        {
            strokes(avatar->state, avatar->drawn, avatar->id);
            wake(avatar->state, avatar->drawn, avatar->id);
        }
    }
    // The organism's rhythm, where its signs are plain
    {
        const float signs = m_facility.Built() ? m_facility.SignStrength() : 0.0f;
        const float pulse = signs > 0.5f ? Signs::Pulse(m_campaign.clock, m_universeData.signRhythm) : 0.0f;
        constexpr double kSwellEvery = 6.0;
        const double swellCycle = m_campaign.clock / kSwellEvery;
        const glm::vec4 beat{static_cast<float>(swellCycle - std::floor(swellCycle)), glm::mix(0.25f, 0.6f, glm::smoothstep(0.15f, 0.9f, signs)) * (1.0f + 1.5f * pulse),
                             1.0f / 7.0f, 0.0f};
        for (const Entity entity : m_facility.SignEntities())
        {
            if (MeshRenderer* sign = m_scene.GetMeshRenderer(entity))
            {
                sign->material.emissive = glm::vec3(0.0f);
                sign->material.organicBeat = beat;
            }
        }
        m_levelLights.SetCalm(cv_calmFlashes.Get());
        m_levelLights.SetDim(1.0f - 0.35f * pulse * glm::smoothstep(0.65f, 1.0f, signs));
    }
    // The site's weather, blowing with its wind
    {
        // The ground the eye is over
        const Environment& sky = m_scene.GetEnvironment();
        const float cloudBase = (sky.deckCover > 0.0f ? sky.deckBase : 1500.0f) + 150.0f;
        const bool comingDown = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Overhead(m_renderEye) &&
                                m_renderEye.y - m_facility.Plan().origin.y < cloudBase;
        SiteMap* place = m_facility.Built() && (m_facility.Contains(m_renderEye) || comingDown) ? &m_facility
                         : OutpostStanding() && m_outpostGround.Contains(m_renderEye) ? &m_outpostGround
                                                                                              : nullptr;
        const bool atSite = place == &m_facility;
        // How much of its weather is coming down just now, where the eye is
        const bool settles = m_weatherHeld && place != nullptr && m_screen == Screen::Playing && place->Seed() == m_surfaceWeatherSite;
        if (settles)
        {
            const bool same = Weather::KindOf(place->GetLook().weather) == Weather::KindOf(m_weatherWanted);
            m_weatherField.Settle(same ? m_weatherWantedAmount : 0.0f, WorldSeconds(deltaSeconds));
        }
        else
        {
            m_weatherField.Clear();
        }
        for (SiteMap* each : {&m_facility, &m_outpostGround})
        {
            if (!each->Built())
            {
                continue;
            }
            if (m_weatherHeld)
            {
                EaseHeldWeather(*each, WorldSeconds(deltaSeconds));
                continue;
            }
            if (each != place || m_screen != Screen::Playing)
            {
                each->SetWeatherAmount(SiteWeatherAt(*each, m_campaign.clock));
                continue;
            }
            const float angle = SiteMap::WindAngle(each->Seed());
            const glm::vec2 way{std::cos(angle), std::sin(angle)};
            each->SetWeatherAmount(SiteWeatherAt(*each, WeatherField::ClockAt(m_renderEye, each->Plan().landing, way, m_campaign.clock)));
            if (Weather::KindOf(each->GetLook().weather) != Weather::Kind::None && !each->GetLook().airless && !each->Terrain().Submerged())
            {
                m_weatherField.Lay(each->Plan().landing, way, m_campaign.clock, [&](double clock) { return SiteWeatherAt(*each, clock); });
            }
        }
        const SiteMap& here = place != nullptr ? *place : m_facility;
        const SiteMap::Look& look = here.GetLook();
        const bool falling = m_screen == Screen::Playing && place != nullptr;
        const uint32_t seed = here.Seed();
        const float windAngle = SiteMap::WindAngle(seed);
        const float windSpeed = falling ? static_cast<float>(PlaceConditions(here.Plan().sky.fogEnd).wind) * 0.12f : 0.0f;
        float ground = m_renderEye.y - 1.7f;
        if (falling)
        {
            if (const RayHit below = m_app->GetPhysics().RayCastStatic(m_renderEye, {0.0f, -1.0f, 0.0f}, 60.0f))
            {
                ground = below.position.y;
            }
        }
        laps.Mark("Update: effects");
        // Not while the shuttle is still out in space diving at the world
        const bool diving = m_cine.Active() && m_cine.Playing().name == "ship_launch";
        m_facility.ShowFarLand(m_scene, m_renderEye, m_map == MapChoice::Facility && !diving && m_screen != Screen::Title);
        if (m_outpostGroundMade)
        {
            m_outpostGround.ShowFarLand(m_scene, m_renderEye, m_map == MapChoice::Ship && !m_outpostHeld);
        }
        laps.Mark("Update: far land");
        // On a flight, round where it goes from or comes down to, not grown again all the way along it
        const auto grownRound = [&](const glm::vec3& pad)
        {
            const glm::vec3 eye = m_cameraMode == CameraMode::Fly ? m_camera.position : m_renderEye;
            return m_cine.Active() && glm::distance(eye, pad) > 60.0f ? pad : eye;
        };
        // Round an outpost the ship stands at
        if (OutpostStanding())
        {
            m_outpostGround.UpdateCover(m_scene, m_app->GetMeshes(), grownRound(ShipSpec::kOrigin),
                                        std::clamp(cv_grass.Get(), 0.0f, 1.5f));
            if (!atSite)
            {
                const bool stormy = Weather::KindOf(m_outpostGround.GetLook().weather) != Weather::Kind::None;
                DisturbWildlife(WorldSeconds(deltaSeconds), glm::smoothstep(-0.05f, 0.15f, -m_scene.GetEnvironment().sunDirection.y), stormy ? std::clamp(m_climateAmount, 0.0f, 1.0f) : 0.0f);
            }
        }
        // The grass round the eye, where the world grows it
        if (atSite)
        {
            m_facility.UpdateCover(m_scene, m_app->GetMeshes(), grownRound(m_facility.ShuttleHome().position),
                                   std::clamp(cv_grass.Get(), 0.0f, 1.5f));
            // Its birds and fish
            const Environment& heavens = m_scene.GetEnvironment();
            const float daylight = glm::smoothstep(-0.05f, 0.15f, -heavens.sunDirection.y);
            const float storm = Weather::KindOf(look.weather) != Weather::Kind::None ? std::clamp(m_climateAmount, 0.0f, 1.0f) : 0.0f;
            DisturbWildlife(WorldSeconds(deltaSeconds), daylight, storm);
            const std::vector<glm::vec3>& flocks = m_facility.Animals().FlockCentres();
            if (m_wildlifeFollow >= 0 && m_cameraMode == CameraMode::Fly && static_cast<size_t>(m_wildlifeFollow) < flocks.size())
            {
                const glm::vec3 flock = flocks[static_cast<size_t>(m_wildlifeFollow)];
                m_camera.position = flock + glm::vec3(m_wildlifeFollowMetres * 0.7f, m_wildlifeFollowMetres * 0.2f, m_wildlifeFollowMetres * 0.7f);
                m_editor.Camera().position = m_camera.position;
                const glm::vec3 toward = glm::normalize(flock - m_camera.position);
                m_lookYaw = std::atan2(toward.x, -toward.z);
                m_lookPitch = std::asin(std::clamp(toward.y, -1.0f, 1.0f));
            }
        }
        m_shotsHeard.clear();
        laps.Mark("Update: grass, wildlife");
        // The plants sway with it
        m_windClock += WorldSeconds(deltaSeconds);
        const float plantWind = falling ? static_cast<float>(PlaceConditions(here.Plan().sky.fogEnd).wind) * Weather::GustAt(m_windClock) : 0.0f;
        // The windsock by the pad, filled by it
        const SiteMap::Look& sockLook = here.GetLook();
        const Weather::Kind sockWeather = Weather::KindOf(sockLook.weather);
        const float stormy = sockWeather == Weather::Kind::None ? 0.0f : std::clamp(sockLook.weatherAmount, 0.0f, 1.0f) * (sockWeather == Weather::Kind::Rain ? 6.0f : 9.0f);
        const float sockWind = (plantWind + stormy * Weather::GustAt(m_windClock)) / 8.0f;
        m_facility.PoseWindsock(m_scene, m_app->GetMeshes(), windAngle, sockWind, m_windClock);
        m_outpostGround.PoseWindsock(m_scene, m_app->GetMeshes(), windAngle, sockWind, m_windClock);
        UpdateOutpostLife(deltaSeconds);
        m_scene.GetEnvironment().wind = glm::vec2(std::cos(windAngle), std::sin(windAngle)) * plantWind;
        m_scene.GetEnvironment().windClock = m_windClock;
        m_scene.GetEnvironment().stormWind = falling ? stormy * m_stormNear * Weather::GustAt(m_windClock) : 0.0f;
        BrushCover(deltaSeconds);
        // What the weather leaves on things
        {
            const Weather::Kind kind = Weather::KindOf(look.weather);
            const bool built = place != nullptr;
            const auto wetFor = [&](float amount) { return built && kind == Weather::Kind::Rain ? std::clamp(amount * 1.3f, 0.0f, 1.0f) : 0.0f; };
            const auto snowFor = [&](float amount)
            { return built ? std::max(kind == Weather::Kind::Snow || kind == Weather::Kind::Dust || kind == Weather::Kind::Ash ? std::min(amount, 1.0f) : 0.0f, look.biome == "frozen" ? 0.55f : 0.0f) : 0.0f; };
            const auto towards = [](float& value, float to, float up, float down, float seconds)
            {
                const float step = (to > value ? up : down) * seconds;
                value = to > value ? std::min(value + step, to) : std::max(value - step, to);
            };
            constexpr float kWetting = 1.0f / 60.0f;
            constexpr float kDrying = 1.0f / 400.0f;
            constexpr float kSnowing = 1.0f / 300.0f;
            constexpr float kMelting = 1.0f / 900.0f;
            const bool anew = seed != m_surfaceWeatherSite;
            if (anew)
            {
                m_surfaceWeatherSite = seed;
                m_surfaceWet = 0.0f;
                m_surfaceSnow = snowFor(0.0f);
                for (double back = 3600.0; back > 0.0; back -= 20.0)
                {
                    const float then = m_weatherHeld ? look.weatherAmount : SiteWeatherAt(here, m_campaign.clock - back);
                    towards(m_surfaceWet, wetFor(then), kWetting, kDrying, 20.0f);
                    towards(m_surfaceSnow, snowFor(then), kSnowing, kMelting, 20.0f);
                }
                // The shuttle comes down into it now
                m_shuttleOut = 0.0f;
                m_shelterWet = m_surfaceWet;
                m_shelterSnow = m_surfaceSnow;
            }
            towards(m_surfaceWet, wetFor(look.weatherAmount), kWetting, kDrying, deltaSeconds);
            towards(m_surfaceSnow, snowFor(look.weatherAmount), kSnowing, kMelting, deltaSeconds);
            // Under the shuttle it dries as it does anywhere
            towards(m_shelterWet, 0.0f, 0.0f, kDrying, deltaSeconds);
            m_shelterSnow = std::min(m_shelterSnow, m_surfaceSnow);
            m_shuttleOut += deltaSeconds;
            Environment& surface = m_scene.GetEnvironment();
            surface.wetness = falling ? m_surfaceWet : 0.0f;
            surface.snowCover = falling ? m_surfaceSnow : 0.0f;
            // Or the sand or the ash that has blown in
            const bool snows = kind == Weather::Kind::Snow || look.biome == "frozen";
            if (snows || kind == Weather::Kind::Ash || kind == Weather::Kind::Dust)
            {
                // Over what lies there of another kind, as it comes down
                const glm::vec4 falls = snows ? glm::vec4(0.78f, 0.8f, 0.84f, 1.0f) : kind == Weather::Kind::Ash ? glm::vec4(0.17f, 0.165f, 0.16f, 0.0f) : glm::vec4(look.Dust(), 0.0f);
                const float laid = anew || m_surfaceSnow < 0.02f ? 1.0f : std::clamp(look.weatherAmount * 3.0f * kSnowing * deltaSeconds, 0.0f, 1.0f);
                m_coverColour = glm::mix(m_coverColour, falls, laid);
            }
            m_coverSnowy = m_coverColour.w > 0.5f;
            surface.cover = m_coverColour;
            const bool overSite = (m_map == MapChoice::Ship && OutpostStanding()) || atSite || (m_map == MapChoice::Facility && m_facility.Built() && m_facility.Overhead(m_renderEye));
            surface.waterLevel = overSite && WaterLand().Terrain().HasWater() ? WaterLand().Terrain().WaterLevel() : -1.0e9f;
            surface.waterReach = SiteLightReach();
            surface.waterClock = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
            // Wetting its shore (not lava), and washing up it only where it is the sea
            const bool sea = WaterLand().GetLook().water == SiteTerrain::Water::Coast || WaterLand().GetLook().water == SiteTerrain::Water::Island;
            // 3: the site on the sea's floor
            surface.waterWets = WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Lava ? 0.0f : WaterLand().Terrain().Submerged() ? 3.0f : sea ? 2.0f : 1.0f;
            // Mist lying in the low ground (Environment::mistTop)
            {
                const SiteMap::Look& misty = m_facility.GetLook();
                float mist = 0.0f;
                if (atSite && !misty.airless)
                {
                    const StarSystem* system = CurrentSystem();
                    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
                    const float hour = body != nullptr ? LocalHour(*system, *body, m_campaign.travel.region) : 12.0f;
                    const float morning = glm::smoothstep(3.5f, 5.5f, hour) * (1.0f - glm::smoothstep(8.5f, 11.0f, hour));
                    if (misty.biome == "jungle")
                    {
                        mist = 0.5f + 0.4f * morning;
                    }
                    else if (misty.biome == "temperate" || misty.biome == "oceanic")
                    {
                        mist = 0.6f * morning;
                    }
                    // Thick in the hollows whenever the site is foggy
                    mist = std::max(mist, m_fogginess * 0.75f);
                }
                surface.mistTop = mist > 0.0f ? m_facility.Plan().origin.y + (misty.biome == "jungle" ? 0.6f : -0.4f) : -1.0e9f;
                surface.mistAmount = mist;
            }
            VehicleProp& shuttle = m_facility.Shuttle();
            if (atSite && shuttle.Built())
            {
                // Wet soon and snowed on slowly as it has been out longer
                shuttle.SetWeathering(m_scene, std::min(m_shuttleOut * kSnowing, 0.99f));
                // Its ramp and what is in its drone lockers only once they are open to it
                const ShuttleDoors& doors = m_shuttleDoors[1];
                m_rampOut = doors.at >= Shuttle::kRampShut ? 0.0f : m_rampOut + (doors.at <= 0.0f ? deltaSeconds : 0.0f);
                shuttle.SetWeatheringOf(m_scene, "fx_ramp_hinge", std::min(m_rampOut / 160.0f, 0.99f));
                shuttle.SetWeatheringOf(m_scene, "dock_", 0.0f);
                if (deltaSeconds > 1.0e-4f)
                {
                    const CinePose& now = shuttle.Shown();
                    const glm::vec3 went = (now.position - m_shuttleWasAt) / deltaSeconds;
                    const float speed = glm::length(went);
                    m_shuttleWasAt = now.position;
                    if (speed < 2000.0f)
                    {
                        // Its weight as the craft leans, its slowness as the craft gathers way, and the air going back over it
                        const glm::quat own = glm::inverse(now.rotation);
                        const glm::vec3 down{0.0f, -9.81f, 0.0f};
                        glm::vec3 gathers = (went - m_shuttleWent) / deltaSeconds;
                        gathers *= std::min(1.0f, 12.0f / std::max(glm::length(gathers), 1.0e-3f));
                        const float fast = std::min(speed / 60.0f, 2.0f);
                        const glm::vec3 air = speed > 0.1f ? (own * (-went / speed) + glm::vec3(0.0f, 0.25f, 0.0f)) * (14.0f * fast * fast) : glm::vec3(0.0f);
                        const glm::vec3 push = own * down - down - own * gathers * glm::smoothstep(0.5f, 4.0f, speed) + air;
                        m_shuttleWent = went;
                        m_glassPush += (push - m_glassPush) * (1.0f - std::exp(-3.0f * deltaSeconds));
                        // It clings, the less once it shakes
                        const float hard = glm::length(m_glassPush);
                        const float clings = 1.2f - 0.9f * glm::smoothstep(2.0f, 12.0f, speed);
                        const glm::vec3 slides = hard > clings ? m_glassPush / hard * std::min((hard - clings) * 0.05f, 2.4f) : own * glm::vec3(0.0f, -0.008f * m_surfaceWet, 0.0f);
                        m_glassSlid = m_surfaceWet < 0.005f ? glm::vec3(0.0f) : m_glassSlid + slides * deltaSeconds;
                        shuttle.SetSliding(m_scene, m_glassSlid, slides);
                    }
                }
                const glm::vec3 middle = shuttle.Middle();
                surface.shelter = {middle.x, middle.z, shuttle.Reach()};
                surface.shelterWet = std::min(m_shelterWet, 1.0f);
                surface.shelterSnow = m_shelterSnow;
            }
            else
            {
                surface.shelter = glm::vec3(0.0f);
                surface.shelterWet = surface.shelterSnow = 0.0f;
            }
            m_stormNow = falling ? look.weatherAmount : 0.0f;
            UpdateBlownIn(deltaSeconds, glm::vec3(std::cos(windAngle), 0.0f, std::sin(windAngle)) * windSpeed, kind, m_stormNow, anew);
            UpdateSettling(deltaSeconds);
            UpdateLightning(deltaSeconds, falling ? (kind == Weather::Kind::Rain   ? glm::smoothstep(0.75f, 0.95f, look.weatherAmount)
                                                     : kind == Weather::Kind::Ash ? 0.6f * glm::smoothstep(0.85f, 1.0f, look.weatherAmount)
                                                                                  : 0.0f)
                                                  : 0.0f);
        }
        laps.Mark("Update: wet, wind");
        // Lit and fogged as last frame's world was (the light changes slowly)
        const Environment& environment = m_scene.GetEnvironment();
        Weather::Light light;
        light.light = environment.ambientSky * 1.4f + environment.ambientGround * 0.4f + environment.sunColor * environment.sunIntensity * 0.35f;
        light.light += glm::vec3(0.75f, 0.8f, 1.0f) * m_lightningFlash * 1.2f;
        light.fogColour = environment.fogColor;
        light.fogStart = environment.fogStart;
        light.fogEnd = environment.fogEnd;
        if (const PunctualLight& torch = environment.lights[0]; m_torchOn && torch.intensity > 0.0f)
        {
            light.lampAt = torch.position;
            light.lampForward = glm::normalize(torch.direction);
            light.lamp = torch.color * torch.intensity;
            light.lampRange = torch.range;
            light.lampInner = std::cos(glm::radians(torch.innerAngle));
            light.lampOuter = std::cos(glm::radians(torch.outerAngle));
        }
        // Where the rain lands, for its splashes
        m_weather.SetGround(
            [this](const glm::vec3& at, float& surface)
            {
                const RayHit hit = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 3.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 30.0f);
                if (!hit)
                {
                    return false;
                }
                surface = hit.position.y;
                return true;
            });
        m_weather.Update(m_renderEye, ground, WorldSeconds(deltaSeconds), Weather::KindOf(look.weather), falling ? look.weatherAmount : 0.0f, look.Dust(),
                         glm::vec3(std::cos(windAngle), 0.0f, std::sin(windAngle)) * windSpeed, light, cv_weatherDetail.Get(),
                         [this, atSite](const glm::vec3& at, float reach)
                         {
                             // From under a roof nothing may reach in at all
                             const float margin = glm::mix(reach, std::min(reach, 0.6f), m_eyeOutdoors);
                             if (atSite && m_facility.InCavern(at) > 0.0f && m_facility.Plan().cavern.Hole(at.x, at.z) + margin > 0.0f)
                             {
                                 return true;
                             }
                             return atSite ? m_facility.Indoors(at, margin) || m_facility.Shuttle().Within(at, 0.4f + margin) || m_facility.UnderDeck(at, margin)
                                           : UnderOutpostRoof(at, margin, true);
                         });
        UpdateWindowAir(m_screen == Screen::Playing ? WorldSeconds(deltaSeconds) : 0.0f, glm::vec3(std::cos(windAngle), 0.0f, std::sin(windAngle)) * windSpeed,
                        Weather::KindOf(look.weather), falling ? look.weatherAmount : 0.0f, look.Dust());
        laps.Mark("Update: weather");
    }

    glm::mat4 view;
    glm::vec3 viewPosition;
    switch (m_cameraMode)
    {
    case CameraMode::Fly:
        if (m_screen == Screen::Title)
        {
            UpdateTitleCamera(deltaSeconds);
        }
        else
        {
            m_camera.yaw = m_lookYaw;
            m_camera.pitch = m_lookPitch;
            m_camera.moveSpeed = cv_flySpeed.Get();
            m_camera.Update(input, deltaSeconds, false); // look is applied above, this only moves
        }
        view = m_camera.View();
        viewPosition = m_camera.position;
        break;

    case CameraMode::ThirdPerson:
    {
        // Orbits the torso along the look direction, or the drone driven
        const bool drone = m_supportDrone.Active();
        const glm::vec3 focus = drone ? m_supportDrone.ShownPosition() + glm::vec3(0.0f, 0.38f, 0.0f) : (m_body.GetPose().GlobalPosition(m_body.Rig().head) +
                                 m_body.GetPose().GlobalPosition(m_body.Rig().pelvis)) *
                                0.5f +
                                (m_mySeat >= 0 || m_standBlend < 1.0f ? glm::vec3(0.0f) : m_player.View().renderPosition - m_bodyPosedAt);
        const float orbitYaw = m_lookYaw + m_orbitYaw;
        const float orbitPitch = std::clamp(m_lookPitch + m_orbitPitch, glm::radians(-85.0f),
                                            glm::radians(85.0f));
        const float cp = std::cos(orbitPitch);
        const glm::vec3 lookDirection{std::sin(orbitYaw) * cp, std::sin(orbitPitch),
                                      -std::cos(orbitYaw) * cp};

        // Pull the camera in when something is in the way
        constexpr float kCameraSkin = 0.25f;
        m_thirdPersonDistance = drone ? 1.7f : std::clamp(cv_thirdDistance.Get(), 0.5f, 20.0f);
        float distance = m_thirdPersonDistance;
        const RayHit blocked =
            drone ? app.GetPhysics().RayCastStatic(focus, -lookDirection, m_thirdPersonDistance + kCameraSkin)
                  : app.GetPhysics().RayCast(focus, -lookDirection, m_thirdPersonDistance + kCameraSkin);
        if (blocked)
        {
            distance = std::max(0.35f, blocked.distance - kCameraSkin);
        }

        viewPosition = focus - lookDirection * distance;
        // Never let the orbit drop the camera through the floor
        if (!drone)
        {
            viewPosition.y = std::max(viewPosition.y, m_player.View().renderPosition.y + 0.4f);
        }
        view = glm::lookAtRH(viewPosition, focus, glm::vec3(0.0f, 1.0f, 0.0f));
        break;
    }

    case CameraMode::FirstPerson:
    default:
    {
        // Dead and driving a drone
        if (m_supportDrone.Active())
        {
            view = m_supportDrone.Picture(viewPosition);
            break;
        }
        // Dead, the camera moves to a living teammate's eyes
        const RemotePlayerView* watched = nullptr;
        if (m_spectating >= 0)
        {
            for (const RemotePlayerView& remote : RemotePlayers())
            {
                if (remote.id == m_spectating)
                {
                    watched = &remote;
                    break;
                }
            }
        }

        // Their body is already being posed on this machine every frame
        RemoteAvatar* avatar = watched != nullptr ? AvatarFor(watched->id) : nullptr;
        if (avatar != nullptr)
        {
            PlayerView spectated = avatar->view;
            spectated.yaw = avatar->lookYaw;
            spectated.pitch = avatar->lookPitch;
            view = spectated.ViewMatrix();
            viewPosition = spectated.eyePosition;
            m_spectateEyeHeight = avatar->view.eyeHeight;
        }
        else if (watched != nullptr)
        {
            // No body for them yet, on the frame they joined
            const float target = m_player.Config().EyeHeightForStance(watched->stance);
            m_spectateEyeHeight =
                m_spectateEyeHeight <= 0.0f
                    ? target
                    : m_spectateEyeHeight + (target - m_spectateEyeHeight) *
                                                (1.0f - std::exp(-m_player.Config().eyeTransitionSpeed *
                                                                 deltaSeconds));

            const glm::vec3 leanRight{std::cos(watched->yaw), 0.0f, std::sin(watched->yaw)};
            PlayerView spectated;
            spectated.eyePosition = watched->position + glm::vec3(0.0f, m_spectateEyeHeight, 0.0f) +
                                    m_player.Config().LeanEyeShift(watched->leanAmount, leanRight);
            spectated.yaw = watched->yaw;
            spectated.pitch = watched->pitch;
            spectated.leanRoll =
                glm::radians(m_player.Config().leanAngleDegrees) * watched->leanAmount;
            view = spectated.ViewMatrix();
            viewPosition = spectated.eyePosition;
        }
        else
        {
            // The weapon's shove, on the camera and on nothing else
            PlayerView shaken = m_player.View();
            const float shake = std::clamp(cv_cameraShake.Get(), 0.0f, 1.0f);
            shaken.pitch += glm::radians(m_weapon.shakePitch) * shake;
            shaken.yaw += glm::radians(m_weapon.shakeYaw) * shake;
            // Held: jolted about as it carries you, and jerked with every struggle
            if (m_wasHeld)
            {
                const float t = static_cast<float>(m_time);
                const float steady = m_giantHeld == static_cast<int>(LocalPlayerId()) ? 0.15f : 1.0f;
                const float carried = (0.6f + 0.4f * std::sin(t * 2.1f)) * steady;
                shaken.pitch += glm::radians(0.9f * std::sin(t * 3.4f) * carried + 5.0f * m_struggleKick) * shake;
                shaken.yaw += glm::radians(0.7f * std::sin(t * 2.3f + 1.0f) * carried) * shake;
                shaken.leanRoll += glm::radians(2.5f * std::sin(t * 1.3f) * steady + 9.0f * m_struggleKick * m_struggleSide) * shake;
                shaken.eyePosition.y += 0.02f * std::sin(t * 3.9f) * carried * shake;
            }
            // Hurt by a fall: knocked over to a side
            if (const float since = static_cast<float>(m_time - m_fallHurtAt); m_fallHurt > 0.0f && since < 1.2f)
            {
                const float knocked = m_fallHurt * std::exp(-4.0f * since) * (1.0f - glm::smoothstep(0.6f, 1.2f, since));
                shaken.leanRoll += glm::radians(9.0f * knocked) * shake;
                shaken.pitch -= glm::radians(7.0f * m_fallHurt * std::exp(-4.5f * since)) * shake;
            }
            else
            {
                m_fallHurt = 0.0f;
            }
            if (m_tremor > 0.0f)
            {
                const float lifted = m_giantHeld == static_cast<int>(LocalPlayerId()) ? 0.2f : 1.0f; // Off the ground, in its grip
                const glm::vec3 jolt = Shaking(static_cast<float>(m_time), 26.0f) * (m_tremor * m_tremor) * lifted;
                shaken.eyePosition += jolt * 0.06f * shake;
                shaken.pitch += glm::radians(jolt.x * 0.8f) * shake;
            }
            if (m_shipPush > 0.02f && m_map == MapChoice::Ship && ShipMap::Aboard(shaken.eyePosition))
            {
                // Under way, the drive through the deck
                shaken.eyePosition += Shaking(static_cast<float>(m_time), 21.0f) * (0.0016f * m_shipPush * shake);
            }
            const float bob = std::clamp(cv_headBob.Get(), 0.0f, 1.0f);
            shaken.eyePosition.y -= shaken.bobOffset * (1.0f - bob) + shaken.landingDip * (1.0f - shake);
            view = shaken.ViewMatrix();
            viewPosition = shaken.eyePosition;
        }
        break;
    }
    }

    CinematicCamera(view, viewPosition, deltaSeconds, cv_fov.Get());
    // Sitting in the shuttle
    if (SeatedCamera(view, viewPosition))
    {
        m_cineFov = 0.0f;
    }
    // Up close to a mission device
    DeviceCamera(view, viewPosition);
    SuitLockerCamera(view, viewPosition);
    // The head goes with the hands
    UpdateViewMotion(deltaSeconds);
    if (m_cameraMode == CameraMode::FirstPerson && m_player.State().alive && !m_supportDrone.Active() && !CinematicFilmed() && m_suitLockerBlend <= 0.0f)
    {
        view = m_viewMotion.On(view, std::clamp(cv_cameraShake.Get(), 0.0f, 1.0f) * (1.0f - 0.75f * (DeviceOpen() ? 0.0f : m_weapon.aim)));
    }

    // Where the picture is actually taken from this frame
    m_renderEye = viewPosition;
    // Out of the view itself, whichever camera made it
    m_renderForward = -glm::vec3(glm::inverse(view)[2]);
    // The test map, nowhere to be seen from space or a site
    if (const bool near = glm::length(m_renderEye) < 1000.0f; near != m_testMapShown)
    {
        m_testMapShown = near;
        for (const Entity entity : m_testMap)
        {
            if (MeshRenderer* drawn = m_scene.GetMeshRenderer(entity))
            {
                drawn->visible = near;
            }
        }
    }

    // What is in the player's hands has to be settled before the body is posed
    laps.Mark("Update: effects");
    UpdateMantleStow();
    SyncEquippedWeapon();
    UpdateItemUse(m_lastFrameSeconds);
    m_world.SetHaveKeycard(m_heldItem != kInvalidItem && m_heldItem == m_items.IdOf("keycard"));
    // Inside a locker there is nowhere to hold a rifle
    const WeaponDefinition* weapon = m_hidingSpot >= 0 ? nullptr : EquippedWeapon();
    m_body.SetWeapon(m_scene, app.GetMeshes(), weapon);
    if (weapon != nullptr)
    {
        PlayerBody::WeaponPose pose;
        pose.aim = m_weapon.aim;
        pose.reloading = m_weapon.IsReloading();
        pose.reloadEmpty = m_weapon.reloadFromEmpty;
        pose.emptyHold = !m_weapon.IsReloading() && m_weapon.rounds <= 0 && EquippedWeapon() != nullptr;
        // Runs 0 at the start of the reload to 1 at the end
        pose.reload = pose.reloading ? ReloadProgress() : -1.0f;
        pose.singly = weapon->loadSingly;
        pose.side = m_weapon.side;
        pose.rounds = m_weapon.rounds;
        pose.magazine = weapon->magazineSize;
        pose.kick = m_weaponKick;
        pose.draw = m_weaponDraw;
        pose.holster = m_weaponHolster;
        // Working the action until the next round is ready
        if (m_weapon.fireCooldown > 0.0f && m_weapon.rounds > 0)
        {
            pose.cycle = 1.0f - m_weapon.fireCooldown * weapon->roundsPerMinute / 60.0f;
        }
        if (!m_heldClip.empty())
        {
            pose.clip = m_heldClip;
            pose.clipProgress = m_heldClipAt;
        }
        m_body.SetWeaponPose(pose);
    }

    // The kick is presentation
    m_weaponKick = std::max(m_weaponKick - deltaSeconds * 7.0f, 0.0f);
    // Drawing a weapon runs 0 to 1 over its own moment
    {
        const float equipSeconds = m_body.WeaponClipSeconds("equip");
        m_weaponDraw = std::min(m_weaponDraw + deltaSeconds / (equipSeconds > 0.05f ? equipSeconds : 0.31f), 1.0f);
    }
    m_lastFrameSeconds = deltaSeconds;

    // The body follows the simulation every frame
    const bool cameraAway = (CinematicFilmed() && !(Seated(LocalPlayerId()) && m_cameraMode == CameraMode::FirstPerson)) || m_cineHandBack > m_cineHandBackTotal * 0.1f;
    m_body.Tuning().hideHead = (m_cameraMode == CameraMode::FirstPerson || (DeviceOpen() && m_deviceBlend > 0.5f)) && m_player.State().alive && !cameraAway;
    // Nor any of it in the way of what it is working on
    m_body.Tuning().itemAway = m_deviceBlend > 0.4f && !m_deviceLeaving && m_missionProps.TakesHeld(m_device);
    m_body.Tuning().scoped = (ScopeView() > 0.0f || (DeviceOpen() && m_deviceBlend > 0.0f && m_mySeat >= 0)) && !cameraAway;

    // Death hands the body over to the ragdoll, once
    if (!m_player.State().alive && !m_localCollapsed)
    {
        m_body.Collapse(m_deathImpulse);
        m_localCollapsed = true;
        m_fellInSite[LocalPlayerId()] = m_siteEpoch;
        // The bag goes on the floor
        DropEverything();
    }
    else if (m_player.State().alive && m_localCollapsed)
    {
        LeaveCorpse(m_body, LocalPlayerId());
        m_body.Revive();
        m_localCollapsed = false;
    }

    laps.Mark("Update: weapon in hand");
    m_body.SetSuitPrint(m_scene, PlayerName(), LocalPlayerId() + 1);
    UpdateSuitChoices();
    DressBody(m_body, LocalPlayerId());
    UpdateSuitLocker(deltaSeconds);
    m_body.Tuning().visible = m_suitLockerBlend <= 0.0f;
    m_body.SetLampLit(m_scene, m_torchOn && m_player.State().alive);
    laps.Mark("Update: suit");
    // Up close to a device, the body comes with the eye
    PlayerState posed = m_player.State();
    PlayerView bodyView = m_player.View();
    if (DeviceOpen() && m_deviceBlend > 0.0f && m_mySeat < 0 && posed.alive && m_cameraMode == CameraMode::FirstPerson)
    {
        // Within an arm's length of it, which the eye may not be
        const float closer = std::clamp(glm::distance(m_deviceEye, m_deviceTarget) - 0.6f, 0.0f, 0.5f) * DeviceEase();
        glm::vec3 in = m_renderForward * closer - glm::vec3(0.0f, 0.6f * closer, 0.0f) + m_deviceLean;
        // Never so far that its own shoulders come into the picture
        const glm::vec3 flat = glm::normalize(glm::vec3(m_renderForward.x, 0.0f, m_renderForward.z) + glm::vec3(1e-6f));
        const float dip = std::sqrt(std::max(1.0f - m_renderForward.y * m_renderForward.y, 0.0f));
        const glm::vec3 lift = glm::vec3(0.0f, dip, 0.0f) - flat * m_renderForward.y;
        const glm::vec3 neck = in + flat * 0.12f - glm::vec3(0.0f, 0.16f, 0.0f);
        const float widest = std::tan(m_renderVerticalFov * 0.5f);
        if (const float over = glm::dot(neck, m_renderForward) * widest + glm::dot(neck, lift); over > 0.0f)
        {
            in -= flat * (over / std::max(widest * dip - m_renderForward.y, 0.2f));
        }
        const glm::vec3 moved = m_renderEye - bodyView.eyePosition + in;
        posed.position += moved;
        posed.velocity = glm::vec3(0.0f);
        bodyView.eyePosition += moved;
        bodyView.renderPosition += moved;
        bodyView.yaw = std::atan2(m_renderForward.x, -m_renderForward.z);
        bodyView.pitch = std::asin(std::clamp(m_renderForward.y, -1.0f, 1.0f));
    }
    FollowDevice(deltaSeconds);
    m_body.SetHeldBy(m_player.Hold().Held() ? std::optional(m_player.Hold().Pose()) : std::nullopt);
    m_body.Update(m_scene, posed, bodyView, m_player.Config(), app.GetPhysics(), deltaSeconds);
    m_bodyPosedAt = m_player.View().renderPosition;
    HearAfloat(deltaSeconds);
    laps.Mark("Update: own body");

    UpdateSpectating();

    // Everyone else, driven the same way from replicated state
    if (m_sessionMode != SessionMode::Offline)
    {
        m_client.UpdateInterpolation(deltaSeconds);
        SyncRemoteAvatars(deltaSeconds);
    }
    // The loose items, which the host owns and everyone else follows
    if (m_sessionMode == SessionMode::Client)
    {
        m_world.FollowNetworkState(m_app->GetPhysics(), deltaSeconds);
    }

    // A join finishes when the host answers and has started the game
    if (m_screen == Screen::Title && m_sessionMode == SessionMode::Client && m_client.Connected() &&
        m_client.HostStarted())
    {
        m_app->StartLoading("join");
        EnterWorld();
        // Only now ask what has already happened
        m_client.SendReady();
        m_joinVeil = -10.0f;
    }

    const float aspect = renderer.Height() > 0
                             ? static_cast<float>(renderer.Width()) / static_cast<float>(renderer.Height())
                             : 16.0f / 9.0f;
    // A cinematic may want its own lens and to see much further
    const float horizontal = glm::radians(glm::mix(m_cineFov > 0.0f ? m_cineFov : cv_fov.Get(), m_suitLockerFov, glm::smoothstep(0.0f, 1.0f, m_suitLockerBlend)));
    float verticalFov = 2.0f * std::atan(std::tan(horizontal * 0.5f) / aspect);
    if (const float scope = ScopeView(); scope > 0.0f && m_cineFov <= 0.0f)
    {
        verticalFov = 2.0f * std::atan(std::tan(verticalFov * 0.5f) / glm::mix(1.0f, EquippedWeapon()->scopeZoom, scope));
    }
    // On the stage, where the ship is only ever filmed from metres off
    const bool onStage = glm::distance(m_renderEye, ShipSpec::kStage) < ShipSpec::kStageReach;
    const bool titleShot = m_screen == Screen::Title;
    const float nearPlane = titleShot ? 2.0f : m_cineFar > 0.0f ? (onStage ? 2.0f : 0.25f) : m_supportDrone.Active() ? 0.025f : 0.05f;
    // Out to the horizon at a site
    const bool comingIn = m_cine.Active() && m_cine.Playing().name.starts_with("surface_insertion") && m_map == MapChoice::Facility;
    const float farPlane = titleShot ? 4000.0f : m_cineFar > 0.0f ? m_cineFar : comingIn ? 80000.0f : 16000.0f;
    const glm::mat4 projection = Depth::Perspective(verticalFov, aspect, nearPlane, farPlane);
    renderer.SetCamera(view, projection, viewPosition);
    m_renderVerticalFov = verticalFov;
    m_renderAspect = aspect;
    m_viewProjection = projection * view;

    // Where the eye actually is and which way it faces
    const glm::vec3 eyePosition = viewPosition;
    const glm::vec3 eyeForward = -glm::vec3(view[0][2], view[1][2], view[2][2]);

    laps.Mark("Update: others, camera");
    Environment& environment = m_scene.GetEnvironment();
    // Fog laid over what the sky and the weather make of the air
    const auto thicken = [](Environment& in, float foggy)
    {
        if (foggy <= 0.01f)
        {
            return;
        }
        // Down to sixty or seventy metres at its thickest
        const float thick = glm::smoothstep(0.05f, 0.65f, foggy);
        const float clearTo = std::max(in.fogEnd, 66.0f);
        in.fogEnd = std::exp(glm::mix(std::log(clearTo), std::log(65.0f), thick));
        in.fogStart = std::min(in.fogStart, glm::mix(in.fogStart, 2.0f, thick));
        const glm::vec3 lit = glm::clamp(in.ambientSky * 1.6f + in.sunColor * in.sunIntensity * 0.12f, glm::vec3(0.0f),
                                         glm::vec3(1.0f));
        in.fogColor = glm::mix(in.fogColor, glm::mix(lit, glm::vec3(glm::dot(lit, glm::vec3(0.333f))), 0.6f), thick * 0.8f);
        in.skyHaze = std::max(in.skyHaze, thick);
        in.sunIntensity *= glm::mix(1.0f, 0.45f, thick);
        // A bank of it lying on the land, a hundred metres or so deep
        const float bank = glm::mix(500.0f, 90.0f, thick);
        in.fogHeight = in.fogHeight > 1.0f ? std::min(in.fogHeight, bank) : bank;
    };
    environment.skySunDirection = glm::vec3(0.0f);
    environment.skySun = 1.0f;
    environment.skyAir = 0.0f;
    environment.skyHaze = 0.0f;
    environment.skyAbove = 1.0f;
    environment.sunDisc = 0.0047f;
    environment.eclipse = 0.0f;
    environment.sunHider = glm::vec4(0.0f);
    environment.airHaze = 0.03f;
    environment.cloudCover = 0.0f;
    environment.deckCover = 0.0f;
    environment.cloudDark = 0.0f;
    environment.cloudStorm = 0.0f;
    environment.highCloud = 0.0f;
    environment.lightning = 0.0f;
    environment.bolt = glm::vec4(0.0f);
    environment.fogStart = 12.0f;
    environment.fogEnd = 90.0f;
    environment.sunIntensity = cv_sunIntensity.Get();
    // Out at the site it is night
    {
        // Or high over it, coming down to it in the shuttle
        const bool atSite = m_screen == Screen::Playing && m_facility.Built() &&
                            (m_facility.Contains(m_renderEye) || (m_map == MapChoice::Facility && m_facility.Overhead(m_renderEye)));
        // In the open air or under a roof
        {
            const bool atOutpost = !atSite && m_screen == Screen::Playing && OutpostStanding() && m_outpostGround.Contains(m_renderEye);
            // In the cave the site stands in, but for where its hole is over it
            const float cave = atSite ? m_facility.InCavern(m_renderEye) * (1.0f - m_facility.Plan().cavern.Lit(m_renderEye.x, m_renderEye.z)) : 0.0f;
            const float outdoors = cave > 0.5f || (atSite && m_facility.Indoors(m_renderEye)) ||
                                           (atOutpost && UnderOutpostRoof(m_renderEye, 0.0f))
                                       ? 0.0f
                                       : 1.0f;
            const bool cut = glm::distance(m_renderEye, m_eyeOutdoorsAt) > 3.0f;
            // Over a moment through a door, and at once where the eye was put somewhere else
            constexpr float kThroughSeconds = 1.8f;
            constexpr float kStormSeconds = 3.0f;
            const auto go = [&](float& share, float to, float seconds)
            {
                const float most = cut ? 1.0f : m_lastFrameSeconds / seconds;
                share += std::clamp(to - share, -most, most);
            };
            const bool cabin = atSite && m_facility.Shuttle().Aboard(m_renderEye);
            go(m_outdoorsShare, outdoors, kThroughSeconds);
            go(m_stormShown, cabin ? 1.0f : outdoors, kStormSeconds);
            go(m_stormNear, cabin ? 0.0f : outdoors, kStormSeconds);
            m_eyeOutdoors = glm::smoothstep(0.0f, 1.0f, m_outdoorsShare);
            m_eyeOutdoorsAt = m_renderEye;
            environment.eyeOutdoors = m_eyeOutdoors;
        }
        // The title is in space too
        const bool title = m_screen == Screen::Title;
        // Out in the shuttle as well, however far below her
        const bool inSpace = m_screen == Screen::Playing && m_map == MapChoice::Ship && !OnGround();
        // A site in space is under the same sky as the ship beside it
        const bool hull = atSite && m_facility.Plan().InSpace();
        // Down at an outpost, aboard her is under the same sky as outside
        const bool inShip = hull || (!atSite && (title || inSpace || (m_ship.Contains(m_renderEye) && !(OnGround() && OutpostStanding()))));
        m_facility.ShowHull(m_scene, m_renderEye);
        ShowStation(m_lastFrameSeconds);
        m_ship.ShowFor(m_scene, m_renderEye, title);
        m_ship.LightBayDoors(m_scene, m_levelLights);
        environment.stars = 0.0f;
        environment.starTurn = glm::mat3(1.0f);
        environment.fogFromAmount = 0.0f;
        environment.farLand = 0.0f;
        environment.planetRadius = 0.0f;
        environment.horizonDip = 0.0f;
        environment.skyUp = glm::vec3(0.0f, 1.0f, 0.0f);
        environment.farHaze = glm::vec4(0.0f);
        environment.ownRings = glm::vec4(0.0f);
        environment.planetAirWarm = 0.0f;
        environment.fogHeight = 0.0f;
        // The system's own nebula over its stars, from its number
        {
            const uint64_t which = m_campaignOpen ? m_campaign.system : 0x5EEDull;
            uint32_t h = static_cast<uint32_t>(which ^ (which >> 32)) * 0x9E3779B1u;
            h ^= h >> 15;
            h *= 0x85EBCA6Bu;
            h ^= h >> 13;
            static const glm::vec3 kNebulae[] = {{0.9f, 0.32f, 0.38f}, {0.35f, 0.5f, 0.95f}, {0.3f, 0.8f, 0.7f}, {0.65f, 0.4f, 0.85f}};
            environment.nebulaColor = kNebulae[h % 4u];
            environment.nebula = (h >> 8) % 5u == 0u ? 0.0f : 0.5f + 0.5f * static_cast<float>((h >> 12) & 0xFFu) / 255.0f;
            environment.nebulaSeed = static_cast<float>((h >> 20) & 0x3FFu) * 0.37f;
            const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
            const uint64_t seed = system != nullptr ? system->seed : which;
            const SkySight sight = SightOf(which, seed);
            environment.sight = glm::vec4(sight.towards, sight.size);
            environment.sightLook = {static_cast<float>(sight.kind), sight.turn, static_cast<float>(std::fmod(m_campaign.clock, 7200.0)), sight.own};
        }
        if (inShip)
        {
            const glm::vec3 towardsSun = glm::normalize(glm::vec3(0.8f, 0.18f, 0.55f));
            environment.sunDirection = -towardsSun;
            environment.sunColor = {1.0f, 0.95f, 0.88f};
            environment.sunIntensity = 1.7f;
            environment.ambientSky = {0.05f, 0.054f, 0.066f};
            environment.ambientGround = {0.032f, 0.032f, 0.036f};
            // Into a hull's own dark, and out of it, over a moment
            m_hullInside += ((hull && m_facility.InHull(m_renderEye) ? 1.0f : 0.0f) - m_hullInside) * (1.0f - std::exp(-2.2f * m_lastFrameSeconds));
            if (hull)
            {
                environment.ambientSky = glm::mix(environment.ambientSky, glm::vec3(0.022f, 0.024f, 0.029f), m_hullInside);
                environment.ambientGround = glm::mix(environment.ambientGround, glm::vec3(0.013f, 0.0135f, 0.0155f), m_hullInside);
            }
            environment.fogColor = {0.0f, 0.0f, 0.0f};
            environment.fogStart = 5000.0f;
            environment.fogEnd = 20000.0f;
            environment.stars = 1.0f;
            // Over a site, its planet
            const float journey = m_shipTravelTotal > 0.0f ? 1.0f - m_shipTravel / m_shipTravelTotal : 1.0f;
            const float nearing = m_shipTravel > 0.0f ? glm::smoothstep(0.45f, 1.0f, journey) : 1.0f;
            const uint32_t planetSeed = m_shipTravel > 0.0f ? m_facility.Seed() : m_shipOrbiting;
            if (planetSeed != 0 && nearing > 0.0f)
            {
                const uint32_t seed = planetSeed;
                const float tint = static_cast<float>((seed * 2654435761u) >> 24) / 255.0f;
                // Under way, dead ahead of the bow
                environment.planetDirection = m_shipTravel > 0.0f ? glm::normalize(ShipSpec::kTravelHeading)
                                                                  : glm::normalize(glm::vec3(0.12f, -0.42f, -0.9f));
                environment.planetRadius = glm::mix(0.01f, 0.6f, nearing * nearing);
                environment.planet = PlanetLook::Plain(glm::mix(glm::vec3(0.46f, 0.52f, 0.6f), glm::vec3(0.58f, 0.6f, 0.62f), tint), 0.7f);
            }
            for (glm::vec4& body : environment.skyBodies)
            {
                body = glm::vec4(0.0f);
            }
            if (m_campaignOpen && !title)
            {
                SetSpaceSky(environment);
                HandOverSky(environment);
                // Standing at an outpost
                if (OnGround() && !(m_facility.Built() && m_facility.Plan().InSpace() && m_map == MapChoice::Facility))
                {
                    environment.starTurn = glm::mat3(1.0f);
                    SetGroundSky(environment);
                }
            }
            if (title)
            {
                // Out among the stars, nothing near
                const glm::vec3 ahead{-std::sin(kTitleAngle), 0.0f, -std::cos(kTitleAngle)};
                const glm::vec3 right{std::cos(kTitleAngle), 0.0f, -std::sin(kTitleAngle)};
                environment.sunDirection = -glm::normalize(right * 0.9f + glm::vec3(0.0f, 0.3f, 0.0f) + ahead * 0.55f);
                environment.sunIntensity = 2.2f;
                environment.sunColor = glm::vec3(1.0f);
                environment.planetRadius = 0.0f;
                environment.sight = glm::vec4(0.0f);
                environment.planetAirWarm = 0.0f;
            }
        }
        else if (m_skyInShip && !atSite)
        {
            const Environment usual;
            environment.sunDirection = usual.sunDirection;
            environment.sunColor = usual.sunColor;
            environment.ambientSky = usual.ambientSky;
            environment.ambientGround = usual.ambientGround;
            environment.fogColor = usual.fogColor;
        }
        m_skyInShip = inShip;
        const bool atOutpost = !atSite && m_campaignOpen && m_map == MapChoice::Ship && OnGround() && OutpostStanding();
        SiteMap& groundMap = atSite ? m_facility : m_outpostGround;
        const StarSystem* siteSystem = ((atSite && !hull) || atOutpost) && m_campaignOpen ? CurrentSystem() : nullptr;
        const Body* siteBody = siteSystem != nullptr ? siteSystem->Find(atSite ? m_campaign.body : m_groundBody) : nullptr;
        const int siteRegion = atSite ? m_campaign.travel.region : m_groundRegion;
        // A test's airless site, on a world that has air
        Body emptied;
        if (atSite && siteBody != nullptr && !m_siteBiomePreview.empty() && m_facility.GetLook().airless && siteBody->air > 0.0f)
        {
            emptied = *siteBody;
            emptied.air = 0.0f;
            emptied.clouds = 0.0f;
            emptied.groundA = emptied.groundB = m_facility.GetLook().ground;
            siteBody = &emptied;
        }
        if (siteBody != nullptr && siteRegion >= 0 && siteRegion < static_cast<int>(siteBody->regions.size()))
        {
            // In a campaign, the sky of the world it is on, at the hour it is there
            SetSkyOver(*siteSystem, *siteBody, siteRegion, environment);
            // The sky as it is over any weather
            const glm::vec3 clearFog = environment.fogColor;
            const glm::vec3 clearSky = environment.ambientSky;
            const glm::vec3 clearGround = environment.ambientGround;
            const float clearSun = environment.sunIntensity;
            if (siteBody->air >= 0.015f)
            {
                float visibility = 1.0f;
                if (const WeatherDef* weather = m_universeData.Weather(siteBody->weather))
                {
                    visibility *= weather->visibility;
                }
                if (const AtmosphereDef* atmosphere = m_universeData.Atmosphere(siteBody->atmosphere))
                {
                    visibility *= atmosphere->visibility;
                }
                environment.fogStart = 60.0f * visibility;
                environment.fogEnd = std::clamp(4500.0f * visibility, 800.0f, 6500.0f);
                // The air thinner up high
                environment.fogHeight = 1100.0f;
            }
            else
            {
                const glm::vec3 world = glm::mix(siteBody->groundA, siteBody->groundB, 0.4f);
                const float sunUp = std::max(-environment.sunDirection.y, 0.0f);
                environment.fogColor = world * (environment.sunColor * environment.sunIntensity * glm::mix(0.05f, 0.27f, sunUp) + environment.ambientSky);
                // All of it gone into that colour before its edge, SiteTerrain::kFar out
                environment.fogStart = 6500.0f;
                environment.fogEnd = 10500.0f;
            }
            // The ship going up from a pad or down to one
            if (m_cine.Active() && !atSite && (m_cine.Playing().name == "ship_takeoff" || m_cine.Playing().name == "ship_land"))
            {
                environment.skyAbove = std::exp(-std::max(m_renderEye.y, 0.0f) / 7000.0f);
            }
            // The weather thickens it far more
            const SiteMap::Look& look = groundMap.GetLook();
            const Weather::Kind kind = Weather::KindOf(look.weather);
            if (kind != Weather::Kind::None && look.weatherAmount > 0.0f && siteBody->air >= 0.015f)
            {
                const float amount = std::clamp(look.weatherAmount, 0.0f, 1.0f);
                const float gust = std::clamp((Weather::GustAt(static_cast<float>(std::fmod(m_campaign.clock, 10000.0))) - 0.4f) / 1.2f, 0.0f, 1.0f);
                environment.fogEnd = Weather::SeenThrough(kind, amount, environment.fogEnd, gust);
                environment.fogStart = std::min(environment.fogStart, environment.fogEnd * 0.08f);
                const float thick = amount * Weather::Thickens(kind);
                environment.fogColor = glm::mix(environment.fogColor, WeatherColour(look), thick);
                if (environment.fogHeight > 1.0f)
                {
                    environment.fogHeight = glm::mix(environment.fogHeight, 380.0f, std::min(thick * 1.6f, 1.0f));
                }
                environment.sunIntensity *= glm::mix(1.0f, 0.4f, thick);
                environment.skyHaze = std::min(thick * 1.15f, 1.0f);
            }
            if (atSite)
            {
                // The stars as they lie over the place
                glm::mat3 bodyToSite;
                glm::vec3 centre;
                float radius = 0.0f;
                if (SiteGlobe(bodyToSite, centre, radius))
                {
                    const double apart = glm::length(glm::dvec3(m_renderEye) - glm::dvec3(centre));
                    const double over = apart - static_cast<double>(radius);
                    environment.horizonDip = over > 0.0 ? static_cast<float>(std::sqrt(over * (apart + radius)) / apart) : 0.0f;
                    glm::mat3 fromBody;
                    for (int i = 0; i < 3; ++i)
                    {
                        glm::vec3 axis{0.0f};
                        axis[i] = 1.0f;
                        fromBody[i] = siteSystem->FromOver(siteBody->index, axis, m_campaign.clock);
                    }
                    environment.starTurn = fromBody * glm::transpose(bodyToSite);
                }
                // High over it, coming down or going back up
                if (m_cine.Active() && m_mySeat >= 0 && (m_cine.Playing().name.starts_with("surface_insertion") || m_cine.Playing().name.starts_with("surface_extraction")))
                {
                    environment.skyAbove = std::exp(-std::max(m_renderEye.y - groundMap.Plan().origin.y, 0.0f) / 7000.0f);
                }
                const float high = std::max(m_renderEye.y - groundMap.Plan().origin.y, 1.0f);
                environment.farColor = SiteFarSeen();
                environment.farOffset = SiteFarOffset(groundMap.Seed());
                environment.farHaze.w = siteBody->air >= 0.015f ? 1.0f : 0.0f;
                const bool diving = m_cine.Active() && m_cine.Playing().name.starts_with("surface_insertion") && m_mySeat >= 0;
                if (diving || high > 150.0f)
                {
                    // High up, the land seen to its rim and fading away there
                    {
                        const float rim = glm::smoothstep(150.0f, 900.0f, high);
                        const float through = glm::smoothstep(60.0f, 600.0f, high) * (1.0f - glm::smoothstep(0.05f, 0.65f, m_fogginess));
                        environment.fogStart = glm::mix(environment.fogStart, std::max(environment.fogStart, high * 1.5f), through);
                        environment.fogEnd = glm::mix(environment.fogEnd, std::max(environment.fogEnd, high * 6.0f), through);
                        const SitePlan& plan = groundMap.Plan();
                        environment.fogFrom = plan.origin + glm::vec3(plan.size * 0.5f, 0.0f, plan.size * 0.5f);
                        environment.fogFromAmount = rim;
                        environment.fogFromReach = diving ? glm::mix(300.0f, 11000.0f, glm::smoothstep(0.0f, 7.0f, m_cine.Time())) : 11000.0f;
                        const SiteTerrain::Water water = groundMap.GetLook().water;
                        const bool sea = water == SiteTerrain::Water::Coast || water == SiteTerrain::Water::Island || water == SiteTerrain::Water::Seabed;
                        environment.farLand = sea ? 0.0f : rim;
                    }
                }
            }
            // Clouds, by the weather
            {
                const float gathered = SiteClouds(*siteBody, groundMap, environment);
                const float amount = std::clamp(look.weatherAmount, 0.0f, 1.0f);
                // Under a heavy, dark sky the whole of the day is dimmer and greyer
                const float overcast = std::max(environment.deckCover, environment.cloudCover);
                const float gloom = overcast * glm::mix(0.6f, 1.0f, environment.cloudDark);
                // Through cloud the sky's light is grey, whatever colour its air is
                const float skyGrey = glm::dot(environment.ambientSky, glm::vec3(0.2126f, 0.7152f, 0.0722f));
                environment.ambientSky = glm::mix(environment.ambientSky, glm::vec3(skyGrey) * glm::vec3(0.98f, 1.0f, 1.04f), 0.8f * std::max(gloom, 0.7f * overcast));
                environment.ambientSky *= glm::mix(1.0f, 0.38f, gloom);
                environment.ambientGround *= glm::mix(1.0f, 0.42f, gloom);
                environment.sunIntensity *= glm::mix(1.0f, 0.06f, gloom * overcast);
                environment.fogEnd *= glm::mix(1.0f, 0.6f, gloom);
                environment.fogStart = std::min(environment.fogStart, environment.fogEnd * 0.08f);
                const float grey = glm::dot(environment.fogColor, glm::vec3(0.2126f, 0.7152f, 0.0722f));
                environment.fogColor = glm::mix(environment.fogColor, glm::vec3(grey), 0.6f * gloom) * glm::mix(1.0f, 0.45f, gloom);
                environment.skyHaze = std::max(environment.skyHaze, 0.7f * gloom);
                // Fog, by the weather and the place, coming and going
                {
                    const float hour = LocalHour(*siteSystem, *siteBody, siteRegion);
                    m_wallHour = hour;
                    const float morning = glm::smoothstep(3.0f, 5.5f, hour) * (1.0f - glm::smoothstep(8.5f, 11.5f, hour));
                    const float night = 1.0f - glm::smoothstep(5.0f, 7.0f, hour) * (1.0f - glm::smoothstep(19.0f, 21.0f, hour));
                    const std::string& biome = look.biome;
                    const bool wetLand = groundMap.Terrain().HasWater() && !groundMap.Terrain().Submerged();
                    const float damp = (biome == "jungle" || biome == "oceanic" ? 0.8f
                                        : biome == "temperate" ? 0.55f
                                        : biome == "toxic" ? 0.5f
                                        : biome == "stormworld" ? 0.45f
                                        : biome == "frozen" ? 0.35f
                                                             : 0.1f) +
                                       (wetLand ? 0.3f : 0.0f);
                    const double clock = m_campaign.clock;
                    const float drift = 0.5f + 0.5f * std::sin(static_cast<float>(std::fmod(clock / 173.0, glm::two_pi<double>())) +
                                                              static_cast<float>(groundMap.Seed() % 97u));
                    float foggy = 0.0f;
                    if (siteBody->weather == "fog")
                    {
                        foggy = 0.55f + 0.45f * drift; // Its banks rolling in and out
                    }
                    if (kind == Weather::Kind::Rain)
                    {
                        foggy = std::max(foggy, 0.12f * amount + 0.12f * damp * amount); // A little mist off wet ground, no more
                    }
                    else if (kind == Weather::Kind::Snow)
                    {
                        foggy = std::max(foggy, 0.55f * amount);
                    }
                    foggy = std::max(foggy, std::min(damp, 1.0f) * morning * (0.15f + 0.25f * drift));
                    foggy = std::max(foggy, std::min(damp, 1.0f) * night * 0.3f * drift);
                    foggy *= glm::smoothstep(0.03f, 0.3f, siteBody->air) * (groundMap.Terrain().Submerged() ? 0.0f : 1.0f) * FirstDaysClear(m_campaign.clock);
                    if (cv_siteFog.Get() >= 0.0f)
                    {
                        foggy = std::clamp(cv_siteFog.Get(), 0.0f, 1.0f);
                    }
                    thicken(environment, foggy);
                    m_fogginess = foggy;
                }
                // Amber glass, seen through
                environment.fogEnd *= glm::mix(SuitFitOf(LocalPlayerId())[SuitFit::Haze], 1.0f, glm::smoothstep(250.0f, 2000.0f, environment.fogEnd));
                // The sky closed over, for the stars below
                const float closedOver = std::max(glm::smoothstep(0.3f, 0.85f, environment.deckCover), kind == Weather::Kind::None ? 0.0f : gathered);
                environment.deckCover *= glm::smoothstep(0.02f, 0.14f, environment.fogEnd / std::max(environment.deckBase, 1.0f));
                // No stars through an overcast at night
                const float high = m_renderEye.y - groundMap.Plan().origin.y;
                const float under = 1.0f - glm::smoothstep(environment.deckBase, environment.deckTop, high);
                environment.stars *= 1.0f - closedOver * under;
                environment.cloudCover = closedOver * under;
                // More of the ice cloud over some places than others, and none seen past a sky closed over
                const float often = static_cast<float>((groundMap.Seed() * 3266489917u) >> 24) / 255.0f;
                environment.highCloud = glm::smoothstep(0.15f, 0.8f, often) * (1.0f - closedOver);
                // High over all of it, the weather is down there
                const float over = 1.0f - std::sqrt(std::clamp(environment.skyAbove, 0.0f, 1.0f));
                environment.fogColor = glm::mix(environment.fogColor, clearFog, over);
                environment.ambientSky = glm::mix(environment.ambientSky, clearSky, over);
                environment.ambientGround = glm::mix(environment.ambientGround, clearGround, over);
                environment.sunIntensity = glm::mix(environment.sunIntensity, clearSun, over);
            }
            // Lightning
            environment.lightning = m_lightningFlash;
            environment.bolt = m_lightningBolt;
            if (atSite)
            {
                HandOverSky(environment);
            }
        }
        else if (hull)
        {
            m_wallHour = m_siteHour >= 0.0f ? m_siteHour : 11.0f;
        }
        else if (atSite)
        {
            const SitePlan::Sky& sky = m_facility.Plan().sky;
            environment.sunDirection = sky.sunDirection;
            environment.sunColor = sky.sunColor;
            environment.sunIntensity = sky.sunIntensity;
            environment.ambientSky = sky.ambientSky;
            environment.ambientGround = sky.ambientGround;
            environment.fogColor = sky.fogColor;
            environment.fogStart = sky.fogStart;
            environment.fogEnd = sky.fogEnd;
            // Set to an hour (day_hour)
            m_wallHour = m_siteHour >= 0.0f ? m_siteHour : 11.0f;
            if (m_siteHour >= 0.0f)
            {
                const float angle = (m_siteHour - 12.0f) / 24.0f * glm::two_pi<float>();
                const glm::vec3 towardsSun = glm::normalize(glm::vec3(std::sin(angle), std::cos(angle) * 0.85f, 0.35f));
                const float day = glm::smoothstep(-0.12f, 0.2f, towardsSun.y);
                environment.sunDirection = -towardsSun;
                environment.sunIntensity = sky.sunIntensity * glm::smoothstep(-0.02f, 0.15f, towardsSun.y);
                environment.sunColor = glm::mix(glm::vec3(1.0f, 0.55f, 0.3f), sky.sunColor, glm::smoothstep(0.05f, 0.4f, towardsSun.y));
                environment.ambientSky = sky.ambientSky * glm::mix(0.03f, 1.0f, day);
                environment.ambientGround = sky.ambientGround * glm::mix(0.03f, 1.0f, day);
                environment.fogColor = sky.fogColor * glm::mix(0.04f, 1.0f, day);
                environment.stars = 1.0f - glm::smoothstep(-0.27f, -0.06f, towardsSun.y);
            }
        }
        else if (m_skyAtSite && !inShip)
        {
            const Environment usual;
            environment.sunDirection = usual.sunDirection;
            environment.sunColor = usual.sunColor;
            environment.ambientSky = usual.ambientSky;
            environment.ambientGround = usual.ambientGround;
            environment.fogColor = usual.fogColor;
        }
        m_skyAtSite = atSite;
        // Down in the cave the site stands in, the day is only what comes in at its hole
        if (const float cave = atSite ? m_facility.InCavern(m_renderEye) : 0.0f; cave > 0.0f)
        {
            const glm::vec3 day = environment.ambientSky + environment.sunColor * environment.sunIntensity * std::max(-environment.sunDirection.y, 0.0f) * 0.25f;
            const float bright = glm::dot(day, glm::vec3(0.2126f, 0.7152f, 0.0722f));
            m_cavernSky = environment.ambientSky;
            const glm::vec3 dim = glm::mix(day, glm::vec3(bright), 0.75f) * 0.05f + glm::vec3(0.0035f, 0.0036f, 0.0038f);
            environment.ambientSky = glm::mix(environment.ambientSky, dim * 1.6f, cave);
            environment.ambientGround = glm::mix(environment.ambientGround, dim, cave);
            environment.fogColor = glm::mix(environment.fogColor, dim * 0.3f, cave);
            environment.fogStart = glm::mix(environment.fogStart, 25.0f, cave);
            environment.fogEnd = glm::mix(environment.fogEnd, 520.0f, cave);
            environment.fogHeight = glm::mix(environment.fogHeight, 5000.0f, cave);
            environment.lightning *= 1.0f - cave;
            environment.skyHaze *= 1.0f - cave;
            environment.eyeOutdoors = m_facility.Indoors(m_renderEye) ? m_eyeOutdoors : std::max(m_eyeOutdoors, cave);
        }
        if (m_cine.Active())
        {
            const CinematicSampler sampler = m_cine.Sampler();
            const float fog = sampler.FogScale(m_cine.Time());
            environment.fogStart *= fog;
            environment.fogEnd *= fog;
            const float light = sampler.AmbientScale(m_cine.Time());
            environment.ambientSky *= light;
            environment.ambientGround *= light;
            environment.sunIntensity *= atSite ? light : 1.0f;
        }
        // The fog as asked for, last, over everything above
        if (atSite)
        {
            if (const float asked = cv_siteFog.Get(); asked >= 0.0f)
            {
                if (!m_campaignOpen || siteBody == nullptr)
                {
                    thicken(environment, std::min(asked, 1.0f));
                }
                // None at all: nor the planet's own haze, nor the cloud's gloom
                const float clear = 1.0f - glm::smoothstep(0.0f, 0.1f, asked);
                environment.fogEnd = glm::mix(environment.fogEnd, std::max(environment.fogEnd, 20000.0f), clear);
                environment.fogStart = glm::mix(environment.fogStart, std::max(environment.fogStart, 4000.0f), clear);
                environment.skyHaze *= 1.0f - clear;
            }
            const float scale = std::max(cv_siteFogScale.Get(), 0.01f);
            environment.fogStart *= scale;
            environment.fogEnd *= scale;
            m_facility.SetClocks(m_scene, m_wallHour);
        }
        else if (m_map == MapChoice::Ship)
        {
            m_outpostInteriors.SetClocks(m_scene, m_wallHour);
        }
        else if (m_screen == Screen::Playing && m_map == MapChoice::TestMap)
        {
            environment.fogStart = 60.0f;
            environment.fogEnd = 700.0f;
        }
    }
    m_openDaylight = glm::smoothstep(0.01f, 0.16f, glm::dot(environment.ambientSky, glm::vec3(0.2126f, 0.7152f, 0.0722f)) +
                                                       environment.sunIntensity * std::max(-environment.sunDirection.y, 0.0f) * 0.5f);
    if (m_map == MapChoice::Ship && OnGround())
    {
        m_ship.LightField(environment.sunIntensity * std::max(-environment.sunDirection.y, 0.0f), deltaSeconds);
    }
    // Turned up or down by hand (F3's Light tab), last
    environment.sunIntensity *= std::max(cv_sunScale.Get(), 0.0f);
    environment.ambientSky *= std::max(cv_skyLightScale.Get(), 0.0f);
    environment.ambientGround *= std::max(cv_skyLightScale.Get(), 0.0f);
    if (cv_fogStart.Get() >= 0.0f)
    {
        environment.fogStart = cv_fogStart.Get();
    }
    if (cv_fogEnd.Get() >= 0.0f)
    {
        environment.fogEnd = std::max(cv_fogEnd.Get(), environment.fogStart + 1.0f);
    }
    if (m_screen == Screen::Playing && m_facility.Built() && m_facility.Contains(m_renderEye))
    {
        environment.airHaze = glm::mix(0.1f, std::clamp(28.0f / std::max(environment.fogEnd, 1.0f), 0.04f, 1.5f), std::clamp(environment.eyeOutdoors, 0.0f, 1.0f));
    }
    // Under water
    m_underwater = 0.0f;
    m_viewUnder = 0.0f;
    m_waterline = glm::vec4(0.0f);
    environment.eyeInMedium = 0.0f;
    if (m_screen == Screen::Playing && m_swimWaterSet && m_swimWater.depth(m_renderEye) > 0.0f)
    {
        // Counted under from a little over the surface worked out here
        m_underwater = std::clamp((m_swimWater.SurfaceAt(m_renderEye) + 0.12f - m_renderEye.y) / 0.06f, 0.0f, 1.0f);
        const float surface = m_swimWater.SurfaceAt(m_renderEye);
        // Under as soon as the eye is: nothing is seen clearly from in the water
        m_viewUnder = m_renderEye.y < surface + 0.004f ? 1.0f : 0.0f;
        const float over = surface - m_renderEye.y;
        if (m_viewUnder < 0.5f && over > -0.9f)
        {
            constexpr float kAcross = 0.3f;
            const float slopeX = (m_swimWater.SurfaceAt(m_renderEye + glm::vec3(kAcross, 0.0f, 0.0f)) - m_swimWater.SurfaceAt(m_renderEye - glm::vec3(kAcross, 0.0f, 0.0f))) / (2.0f * kAcross);
            const float slopeZ = (m_swimWater.SurfaceAt(m_renderEye + glm::vec3(0.0f, 0.0f, kAcross)) - m_swimWater.SurfaceAt(m_renderEye - glm::vec3(0.0f, 0.0f, kAcross))) / (2.0f * kAcross);
            m_waterline = glm::vec4(over, slopeX, slopeZ, 1.0f);
        }
    }
    // Or in a dry room of a building on the sea's floor
    const bool sealed = m_screen == Screen::Playing && m_facility.Built() && m_facility.Sealed(m_renderEye);
    m_eyeSealed = sealed;
    // In an airlock on the sea's floor with the sea let into it
    bool inLockout = false;
    if (m_screen == Screen::Playing && m_facility.Built() && m_facility.Terrain().Submerged() && m_renderEye.y < m_facility.Terrain().WaterLevel())
    {
        for (const SiteMap::Lockout& lockout : m_facility.Lockouts())
        {
            const glm::vec3 margin{1.2f, 0.2f, 1.2f};
            if (lockout.level > 0.5f && glm::all(glm::greaterThanEqual(m_renderEye, lockout.min - margin)) &&
                glm::all(glm::lessThanEqual(m_renderEye, lockout.max + margin)))
            {
                inLockout = true;
                break;
            }
        }
    }
    environment.fogBehind = m_viewUnder > 0.5f || sealed || inLockout;
    const float sea = std::max({m_viewUnder, sealed ? 1.0f : 0.0f, inLockout ? 1.0f : 0.0f});
    if (sea > 0.0f)
    {
        glm::vec3 tint;
        float clarity = 1.0f;
        SiteWaterLook(tint, clarity);
        // Or in a building's flood
        float floodSurface = 0.0f;
        bool standing = false;
        if (WaterLand().Built())
        {
            WaterLand().WaterAt(m_renderEye, floodSurface, &standing);
        }
        const bool flood = m_viewUnder > 0.0f && standing && !inLockout && (sealed || !WaterLand().Terrain().Submerged());
        const bool openSea = !flood && WaterLand().Terrain().HasWater() &&
                             (WaterLand().GetLook().water == SiteTerrain::Water::Coast || WaterLand().GetLook().water == SiteTerrain::Water::Island ||
                              WaterLand().GetLook().water == SiteTerrain::Water::Seabed);
        // On the sea's floor, how far under the sea itself
        const float below = WaterLand().Terrain().Submerged() ? std::max(WaterLand().Terrain().WaterLevel() - m_renderEye.y, 0.0f)
                                                             : std::max(m_swimWater.SurfaceAt(m_renderEye) - m_renderEye.y, 0.0f);
        const float reach = SiteLightReach();
        const float down = openSea ? std::exp(-below / (reach * 1.3f)) : 1.0f;
        // Under a frozen lake, what the ice lets down, and more of it by a hole through it
        float iced = 1.0f;
        if (!flood && WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Ice)
        {
            float nearest = 1.0e9f;
            for (const SiteMap::IcePlace& place : m_facility.Ice())
            {
                nearest = place.ice.Open() ? std::min(nearest, glm::distance(place.ice.at, glm::vec2(m_renderEye.x, m_renderEye.z)) - place.ice.reach) : nearest;
            }
            iced = glm::mix(0.5f, 0.14f, glm::smoothstep(-1.0f, 12.0f, nearest));
        }
        const glm::vec3 lit = flood ? environment.ambientSky * 0.6f + glm::vec3(0.02f)
                                    : (environment.ambientSky + environment.sunColor * environment.sunIntensity * std::max(environment.sunDirection.y * -1.0f, 0.1f) * 0.4f) * down;
        // Its own deep colour and some of the sky's, as it looks from above
        const float airFog = std::clamp(m_fogginess, 0.0f, 1.0f);
        const glm::vec3 murk = flood ? tint * 5.0f * lit : glm::mix(tint * 5.0f * lit, environment.fogColor * 0.45f * down, 0.45f * (1.0f - airFog));
        environment.fogColor = glm::mix(environment.fogColor, murk, sea);
        environment.fogStart = glm::mix(environment.fogStart, 0.0f, sea);
        // A flood is still water that has stood a long time, silted
        environment.fogEnd = glm::mix(environment.fogEnd, flood ? 3.0f + clarity * 3.0f : 9.0f + clarity * 16.0f, sea);
        environment.skyHaze = std::max(environment.skyHaze, sea);
        environment.eyeInMedium = m_viewUnder;
        environment.airHaze = std::max(environment.airHaze, 0.8f * m_viewUnder);
        // The sun reaches down dimmed, scattered on the way
        environment.sunIntensity *= glm::mix(1.0f, openSea ? 0.6f : 0.3f * std::exp(-below / std::max(clarity * 2.0f, 0.5f)), sea);
        environment.ambientSky = flood ? environment.ambientSky : glm::mix(environment.ambientSky, (environment.ambientSky * 0.6f + murk * 0.8f) * (openSea ? down : 1.0f), sea);
        environment.ambientGround *= openSea ? glm::mix(1.0f, down, sea) : 1.0f;
        if (iced < 1.0f)
        {
            environment.fogColor = glm::mix(environment.fogColor, murk * glm::vec3(0.7f, 0.9f, 1.0f) * iced, sea);
            environment.sunIntensity *= glm::mix(1.0f, iced * 0.6f, sea);
            environment.ambientSky *= glm::mix(1.0f, iced, sea);
            environment.ambientGround *= glm::mix(1.0f, iced, sea);
        }
        // A storm's lightning seen from down there
        environment.lightning *= glm::mix(1.0f, openSea ? down * 0.5f : 0.2f, sea);
    }
    app.GetAudio().SetSubmerged(m_underwater);
    environment.exposure = cv_exposure.Get();
    environment.contrast = cv_contrast.Get();
    laps.Mark("Update: sky, weather");
    UpdateGroundMarks(deltaSeconds);
    laps.Mark("Update: ground");

    // The finishing pass
    {
        PostProcess::Settings& post = app.GetPostProcess().GetSettings();
        post.enabled = cv_post.Get();
        post.ambientOcclusion = std::clamp(cv_ambientOcclusion.Get(), 0.0f, 1.0f);
        post.fogStart = m_scene.GetEnvironment().fogStart;
        post.fogEnd = m_scene.GetEnvironment().fogEnd;
        post.projection = projection;
        post.view = view;
        post.temporal = cv_taa.Get();
        post.eye = viewPosition;
        // The hands and what is in them; a craft everybody rides in
        post.heldNear = m_cameraMode == CameraMode::FirstPerson && !m_cine.Active() && m_screen == Screen::Playing ? 0.75f : 0.0f;
        const bool riding = InMovingShuttle();
        post.carriedNear = riding ? 9.0f : 0.0f;
        // How the craft was against how it is, a frame apart
        {
            const CinePose craft = (m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle()).Shown();
            const glm::dmat4 now = glm::translate(glm::dmat4(1.0), glm::dvec3(craft.position)) * glm::dmat4(glm::mat4_cast(craft.rotation));
            post.carry = riding && m_ridingBefore ? m_craftWas * glm::inverse(now) : glm::dmat4(1.0);
            m_craftWas = now;
            m_ridingBefore = riding;
        }
        // The air thick with the weather out there
        {
            const Weather::Air& air = m_weather.AirNow();
            post.air = air.thickness * std::max(cv_weatherAir.Get(), 0.0f) * (cv_siteFog.Get() < 0.0f ? 1.0f : glm::smoothstep(0.0f, 0.1f, cv_siteFog.Get())) * glm::smoothstep(0.0f, 1.0f, m_stormShown) * (1.0f - m_viewUnder);
            post.airFrom = 9.5f * (1.0f - glm::smoothstep(0.0f, 1.0f, m_stormNear)); // Past the cabin
            post.underwater = m_viewUnder;
            // Water on the visor
            {
                // Dry again wherever the eye was put somewhere else, and wet only by being under it a while
                const bool moved = glm::distance(m_renderEye, m_lensAt) > 20.0f;
                m_lensAt = m_renderEye;
                m_lensUnder = m_underwater > 0.5f && !moved ? m_lensUnder + deltaSeconds : 0.0f;
                m_visorRain = moved ? 0.0f : m_visorRain;
                m_wetLens = m_lensUnder > 0.15f ? 1.0f : moved ? 0.0f : std::max(m_wetLens - deltaSeconds / 5.0f, 0.0f);
                if (WaterLand().Built() && WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Water)
                {
                    for (const Fall& fall : WaterLand().Terrain().Falls())
                    {
                        m_wetLens = std::max(m_wetLens, fall.On(m_renderEye - glm::vec3(0.0f, 0.2f, 0.0f), 0.4f));
                    }
                }
                float rain = 0.0f;
                if (const SiteMap* ground = m_screen == Screen::Playing ? GroundHere(m_renderEye) : nullptr)
                {
                    const SiteMap::Look& look = ground->GetLook();
                    rain = Weather::KindOf(look.weather) == Weather::Kind::Rain ? std::clamp(look.weatherAmount, 0.0f, 1.0f) * m_stormNear * m_eyeOutdoors : 0.0f;
                }
                // Gathering on it in a few seconds, slower to dry, running off in a couple under anything overhead
                const bool inside = m_eyeOutdoors < 0.35f || (!OutpostStanding() && m_ship.Contains(m_renderEye)) || InMovingShuttle()
                                    || (rain > 0.0f && m_app->GetPhysics().RayCastStatic(m_renderEye, {0.0f, 1.0f, 0.0f}, 30.0f)) || (m_facility.Shuttle().Built() && m_facility.Shuttle().Aboard(m_renderEye));
                rain = inside ? 0.0f : rain;
                m_visorRain += (rain - m_visorRain) * (1.0f - std::exp(-deltaSeconds / (rain > m_visorRain ? 4.0f : inside ? 2.2f : 9.0f)));
                m_visorRain = rain <= 0.0f && m_visorRain < 0.01f ? 0.0f : m_visorRain;
                post.wetLens = m_viewUnder > 0.5f || CinematicFilmed() ? 0.0f : std::max(m_wetLens, m_visorRain * 0.15f);
            }
            // At the surface, the water's line across the picture
            post.waterline = m_waterline;
            if (m_waterline.w > 0.0f)
            {
                glm::vec3 tint;
                float clarity = 1.0f;
                SiteWaterLook(tint, clarity);
                const Environment& seen = m_scene.GetEnvironment();
                const glm::vec3 lit = seen.ambientSky + seen.sunColor * seen.sunIntensity * std::max(-seen.sunDirection.y, 0.1f) * 0.4f;
                post.waterlineColour = glm::mix(tint * 5.0f * lit, seen.fogColor * 0.45f, 0.45f);
                post.waterlineReach = 9.0f + clarity * 16.0f;
            }
            post.airColour = air.colour;
            post.airAt = eyePosition - air.moved;
            post.airOverGround = air.overGround;
        }
        // A test's deck over whatever site this is, the bare test map too
        if (m_deckPreview.x >= 0.0f && m_map == MapChoice::Facility)
        {
            environment.deckCover = m_deckPreview.x;
            environment.deckBase = m_deckPreview.y;
            environment.deckTop = m_deckPreview.y + m_deckPreview.z;
            environment.deckDensity = m_deckPreview.w;
        }
        // The cloud deck over a site (none anywhere else)
        {
            const Environment& seen = m_scene.GetEnvironment();
            // Or round an outpost the ship stands at
            const bool overOutpost = m_map == MapChoice::Ship && m_campaignOpen && OnGround() && OutpostStanding() && cv_clouds.Get();
            const bool overSite = (m_map == MapChoice::Facility && m_facility.Built() && !m_facility.Plan().InSpace() && cv_clouds.Get()) || overOutpost;
            const SiteMap& deckOver = overOutpost ? m_outpostGround : m_facility;
            // Not from under the water, where the deck was drawn through the surface
            post.cloudCover = overSite && m_viewUnder < 0.5f && !m_eyeSealed ? seen.deckCover : 0.0f;
            const float ground = deckOver.Built() ? deckOver.Plan().origin.y : 0.0f;
            post.cloudBase = seen.deckBase + ground;
            post.cloudTop = seen.deckTop + ground;
            post.cloudGround = ground;
            post.cloudDensity = seen.deckDensity;
            post.cloudSun = -seen.sunDirection;
            post.cloudSunColour = seen.sunColor;
            post.cloudSunStrength = seen.sunIntensity;
            post.cloudAmbient = seen.ambientSky * glm::mix(1.6f, 0.7f, seen.cloudDark) + seen.fogColor * 0.25f;
            post.cloudEye = m_renderEye;
            post.cloudDrift = static_cast<float>(std::fmod(m_campaignOpen ? m_campaign.clock : m_lightClock, 20000.0) * 3.0);
            // Each place under a sky of its own
            post.cloudDrift += deckOver.Built() ? static_cast<float>((deckOver.Plan().seed * 2654435761u) >> 16) : 0.0f;
            post.cloudStorm = seen.cloudStorm;
            {
                const SiteMap::Look& fall = deckOver.GetLook();
                const Weather::Kind falling = Weather::KindOf(fall.weather);
                post.cloudRain = falling == Weather::Kind::Rain ? seen.cloudStorm : 0.0f;
                const bool open = overSite && m_viewUnder < 0.5f && !m_eyeSealed;
                post.skyBanks = open ? std::max(seen.skyHaze, SkyRenderer::ClosedIn(seen)) * (1.0f - std::sqrt(1.0f - std::clamp(seen.skyAbove, 0.0f, 1.0f))) : 0.0f;
                post.skyDust = falling == Weather::Kind::Dust ? glm::smoothstep(0.0f, 0.3f, std::clamp(fall.weatherAmount, 0.0f, 1.0f)) : 0.0f;
            }
            post.cloudFlash = seen.lightning;
            post.cloudBoltYaw = seen.bolt.x;
            // Its shadows on the land under it, wherever the deck is over the place
            m_scene.GetEnvironment().deckShadow = glm::vec4(post.cloudBase, post.cloudTop, overSite ? seen.deckCover : 0.0f, post.cloudDrift);
            {
                glm::mat3 bodyToSite;
                glm::vec3 centre;
                float radius = 0.0f;
                post.cloudAmount = overOutpost ? 1.0f : DeckNear();
                post.cloudWorldRadius = SiteGlobe(bodyToSite, centre, radius) ? radius : 0.0f;
            }
        }
        // The air burning round the shuttle going in (UpdatePlasma)
        {
            post.fire = glm::length(m_plasmaFlying) > 0.5f ? m_plasmaHeat * m_plasmaHeat : 0.0f;
            const glm::vec4 clip = projection * view * glm::vec4(m_plasmaFlying, 0.0f);
            post.fireFrom = clip.w > 1.0e-4f ? glm::vec3(clip.x / clip.w, clip.y / clip.w, 1.0f) : glm::vec3(0.0f, -1.6f, 1.0f);
        }
        // Where the sun is in the picture, for its flare
        {
            const glm::vec4 clip = projection * view * glm::vec4(-m_scene.GetEnvironment().sunDirection, 0.0f);
            post.sunAhead = clip.w > 1.0e-4f ? glm::vec3(clip.x / clip.w, clip.y / clip.w, 1.0f) : glm::vec3(0.0f);
            post.lensFlare = std::max(cv_lensFlare.Get(), 0.0f) * (1.0f - m_scene.GetEnvironment().eclipse) * (1.0f - std::clamp(m_scene.GetEnvironment().skyHaze, 0.0f, 1.0f));
        }
        // Editing a cinematic, the picture is in the editor's preview
        glm::vec2 previewMin;
        glm::vec2 previewMax;
        if (m_cineEditor.Preview(previewMin, previewMax))
        {
            const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
            post.outX = static_cast<int>(previewMin.x * scale.x);
            post.outY = static_cast<int>(previewMin.y * scale.y);
            post.outWidth = static_cast<int>((previewMax.x - previewMin.x) * scale.x);
            post.outHeight = static_cast<int>((previewMax.y - previewMin.y) * scale.y);
        }
        else
        {
            post.outWidth = post.outHeight = 0;
        }
        post.exposure = environment.exposure;
        post.contrast = environment.contrast;
        post.bloom = std::clamp(cv_bloom.Get(), 0.0f, 3.0f);
        post.grain = cv_grain.Get() ? 0.035f : 0.0f;
        post.antialias = cv_fxaa.Get();
        post.vignette = std::clamp(cv_vignette.Get(), 0.0f, 0.9f);
        post.adapt = std::clamp(cv_eyeAdapt.Get(), 0.0f, 1.0f);
        post.adaptReference = std::max(cv_eyeReference.Get(), 1.0e-4f);
        post.deltaSeconds = m_lastFrameSeconds;
        float fear = 0.0f;
        if (m_player.State().alive && m_screen == Screen::Playing)
        {
            const glm::vec3 me = m_player.State().position;
            for (const std::unique_ptr<Creature>& creature : m_creatures)
            {
                if (!creature->Alive() || creature->Down())
                {
                    continue;
                }
                const Behavior doing = creature->Doing();
                const bool after = doing == Behavior::Hunt || doing == Behavior::Attack || doing == Behavior::Drag ||
                                   doing == Behavior::Stalk || doing == Behavior::Search;
                const float near = std::clamp(1.0f - glm::distance(creature->Position(), me) / 14.0f, 0.0f, 1.0f);
                fear = std::max(fear, near * (after ? 1.0f : 0.45f));
            }
            if (m_grips.count(LocalPlayerId()) != 0 || (m_sessionMode == SessionMode::Client && m_client.HeldByHost()))
            {
                fear = 1.0f;
            }
            fear = std::max(fear, std::clamp(1.0f - m_player.State().health / 40.0f, 0.0f, 1.0f) * 0.6f);
        }
        const float rate = fear > m_fearShown ? 3.0f : 0.4f;
        m_fearShown += (fear - m_fearShown) * (1.0f - std::exp(-rate * m_lastFrameSeconds));
        post.fear = m_fearShown;
        post.flash = m_grabFlash;
        ShowVisor(post, m_screen == Screen::Playing && m_body.Tuning().hideHead && m_spectating < 0 && m_suitLockerBlend <= 0.0f);
    }

    // The flashlight, carried at the shoulder
    {
        PunctualLight& torch = environment.lights[0];
        // Not while dead
        const bool torchLit = m_torchOn && SuitWorn(LocalPlayerId()) && m_screen == Screen::Playing &&
                              m_player.State().alive && m_spectating < 0 && !CinematicFilmed();
        if (SuitLockerLamps(torch, environment.lights[1]))
        {
            // At the suit locker
        }
        else if (DroneLamp(torch))
        {
            // Dead and driving a drone
        }
        else if (torchLit)
        {
            // Held by the player
            glm::vec3 torchEye = eyePosition;
            glm::vec3 torchForward = eyeForward;
            if (m_cameraMode == CameraMode::ThirdPerson)
            {
                const float pitch = m_lookPitch;
                torchEye = m_body.GetPose().GlobalPosition(m_body.Rig().head);
                torchForward = {std::sin(m_lookYaw) * std::cos(pitch), std::sin(pitch), -std::cos(m_lookYaw) * std::cos(pitch)};
            }
            const glm::vec3 across = glm::cross(torchForward, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 right =
                glm::length(across) > 1e-3f ? glm::normalize(across) : glm::vec3(0.0f);

            // Aimed where the view is, every frame
            float ahead = cv_torchRange.Get();
            float nearest = ahead;
            nearest = TorchMeets(torchEye, torchForward, ahead, true);
            ahead = nearest < ahead ? std::max(nearest, 2.5f) : ahead;
            // Anything else in front of it
            nearest = std::min(nearest, 0.3f + TorchMeets(torchEye + torchForward * 0.3f, torchForward, nearest, false));
            nearest = std::min(nearest, NearestAvatarAlong(torchEye, torchForward, nearest));
            // Held out in front
            constexpr float kClearOf = 0.3f;
            const float heldOut = std::clamp(std::min(nearest, m_torchNear > 0.0f ? m_torchNear : nearest) - kClearOf, 0.05f, cv_torchReach.Get());
            const float aside = heldOut / cv_torchReach.Get();
            const glm::vec3 held = torchEye + torchForward * heldOut + (right * 0.10f - glm::vec3(0.0f, 0.10f, 0.0f)) * aside;
            const glm::vec3 lens = glm::mix(held, torchEye + glm::vec3(0.0f, 0.06f, 0.0f) - torchForward * 0.1f, DeviceOpen() ? DeviceEase() : 0.0f);
            m_torchNear = m_torchNear <= 0.0f ? nearest : glm::mix(m_torchNear, nearest, std::min(m_lastFrameSeconds * kTorchDims, 1.0f));
            m_torchAhead = m_torchAhead <= 0.0f ? ahead : std::exp(glm::mix(std::log(m_torchAhead), std::log(ahead), std::min(m_lastFrameSeconds * 3.0f, 1.0f)));
            const glm::vec3 toward = torchEye + torchForward * m_torchAhead - lens;
            const glm::vec3 wanted = glm::length(toward) > 1e-3f ? glm::normalize(toward) : torchForward;

            // Ahead of the weapon
            torch.position = lens;
            torch.direction = wanted;
            torch.color = glm::vec3(1.0f, 0.97f, 0.88f);
            // Up close to a device, a hand's breadth off it
            const float toLit = std::max(m_torchNear - heldOut, kClearOf);
            const float closeness = TorchDimmed(toLit);
            torch.intensity = cv_torchIntensity.Get() * TorchStrength() * glm::mix(1.0f, 0.05f, DeviceOpen() ? DeviceEase() : 0.0f) * closeness;
            torch.range = cv_torchRange.Get();
            torch.innerAngle = cv_torchInner.Get();
            torch.outerAngle = cv_torchOuter.Get();
            // The suit's lamp, as fitted
            if (const int lamp = m_campaignOpen ? m_campaign.Upgrade("lamp") : 0; lamp > 0)
            {
                torch.intensity *= lamp > 2 ? 1.8f : 1.33f;
                torch.range *= lamp > 2 ? 1.5f : 1.33f;
                if (lamp > 1)
                {
                    torch.innerAngle += 6.0f;
                    torch.outerAngle += 12.0f;
                }
            }
        }
        else
        {
            torch.intensity = 0.0f;
        }
        torch.sourceRadius = cv_torchSourceRadius.Get();
    }

    // The flash throws light
    {
        PunctualLight& flash = environment.lights[1];
        // Only while there is somebody alive holding a weapon to flash
        const float strength = m_body.MuzzleFlashStrength();
        if (strength > 0.001f && m_screen == Screen::Playing && m_player.State().alive && m_body.HasWeapon() && m_suitLockerBlend <= 0.0f)
        {
            flash.position = m_body.MuzzlePoint();
            flash.direction = glm::vec3(0.0f, -1.0f, 0.0f);
            flash.color = glm::vec3(1.0f, 0.86f, 0.62f);
            flash.intensity = cv_flashIntensity.Get() * (cv_calmFlashes.Get() ? 0.25f : 1.0f) * strength * (Drowned(flash.position) ? 0.0f : 1.0f);
            flash.range = cv_flashRange.Get();
            flash.innerAngle = 180.0f;
            flash.outerAngle = 180.0f;
            // Its brightness held from climbing within most of a metre
            flash.sourceRadius = 0.9f;
        }
        else if (m_suitLockerBlend <= 0.0f)
        {
            flash.intensity = 0.0f;
        }
    }

    // Everybody else's torches and muzzle flashes
    {
        struct Candidate
        {
            PunctualLight light;
            float score = 0.0f;
        };
        std::vector<Candidate> candidates;
        std::vector<PunctualLight> othersTorches;
        const auto consider = [&](const PunctualLight& light)
        {
            if (light.intensity <= 0.0f || light.range <= 0.0f)
            {
                return;
            }
            const float distance = glm::length(light.position - eyePosition);
            candidates.push_back({light, light.intensity / std::max(distance * distance, 0.05f)});
        };

        // The two already filled in above keep their meaning
        consider(environment.lights[0]);
        if (!candidates.empty())
        {
            // The first light is the one with the fine shadow: never passed about between torches
            candidates.back().score = 1.0e5f;
        }
        consider(environment.lights[1]);

        for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
        {
            if (avatar == nullptr || !avatar->built || !avatar->state.alive)
            {
                continue;
            }
            if (avatar->torchOn && !CinematicFilmed())
            {
                // From their eye, pointing where they are looking
                const glm::vec3 forward = avatar->view.Forward();
                glm::vec3 from = avatar->view.eyePosition;
                if (const int seat = SeatOf(avatar->id); seat >= 0)
                {
                    glm::vec3 seatEye;
                    glm::quat seatTurn;
                    glm::vec3 stand;
                    if (SeatPose(seat, seatEye, seatTurn, stand))
                    {
                        from = seatEye;
                    }
                }
                PunctualLight torch;
                // Out of the helmet's lamp, clear of the helmet
                from = avatar->body.LampPoint(m_scene).value_or(from);
                constexpr float out = 0.12f;
                const RayHit wall = m_app->GetPhysics().RayCastStatic(from, forward, out + 0.3f);
                torch.position = from + forward * (wall ? std::max(wall.distance - 0.3f, 0.05f) : out);
                torch.direction = forward;
                torch.color = glm::vec3(1.0f, 0.97f, 0.88f);
                float& near = m_othersTorchNear.try_emplace(avatar->id, 1.5f).first->second;
                near = glm::mix(near, TorchMeets(torch.position, forward, 2.0f, true), std::min(m_lastFrameSeconds * kTorchDims, 1.0f));
                torch.intensity = cv_torchIntensity.Get() * TorchDimmed(near);
                torch.range = cv_torchRange.Get();
                torch.innerAngle = cv_torchInner.Get();
                torch.outerAngle = cv_torchOuter.Get();
                torch.sourceRadius = std::min(cv_torchSourceRadius.Get(), 0.2f);
                // Among the lamps, which each have a shadow of their own
                torch.shadowKey = 0x70C40000u + avatar->id;
                torch.bounce = 0.0f;
                othersTorches.push_back(torch);
            }

            const float strength = avatar->body.MuzzleFlashStrength();
            if (strength > 0.001f && avatar->body.HasWeapon())
            {
                PunctualLight flash;
                flash.position = avatar->body.MuzzlePoint();
                flash.direction = glm::vec3(0.0f, -1.0f, 0.0f);
                flash.color = glm::vec3(1.0f, 0.86f, 0.62f);
                flash.intensity = cv_flashIntensity.Get() * (cv_calmFlashes.Get() ? 0.25f : 1.0f) * strength * (Drowned(flash.position) ? 0.0f : 1.0f);
                flash.range = cv_flashRange.Get();
                flash.innerAngle = 180.0f;
                flash.outerAngle = 180.0f;
                // Its brightness held from climbing within most of a metre
            flash.sourceRadius = 0.9f;
                consider(flash);
            }
        }

        // A giant's searchlights, everything in their beams throwing a shadow
        for (size_t which = 0; m_giant && which < m_giant->LampCount(); ++which)
        {
            if (PunctualLight lamp; GiantLamp(which, lamp))
            {
                othersTorches.push_back(lamp);
            }
        }

        // Everybody else's drone lamps
        for (const auto& [owner, proxy] : m_remoteDrones)
        {
            if (proxy.Active() && proxy.lightOn && !proxy.Disabled())
            {
                PunctualLight lamp;
                DroneLampFor(owner, proxy, lamp);
                lamp.shadowKey = 0x70C50000u + owner;
                lamp.bounce = 0.0f;
                othersTorches.push_back(lamp);
            }
        }

        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.score > b.score; });

        // The level's own lamps, lit or flickering or not at all
        {
            std::vector<glm::vec3> creeping;
            for (const auto& creature : m_creatures)
            {
                const Behavior doing = creature->Doing();
                if (creature->Alive() && (doing == Behavior::Stalk || doing == Behavior::Ambush || doing == Behavior::Lure))
                {
                    creeping.push_back(creature->Position() + glm::vec3(0.0f, 1.5f, 0.0f));
                }
            }
            m_levelLights.Disturb(std::move(creeping), 6.5f);
        }
        m_levelLights.Update(m_scene, m_lightClock);
        m_levelLights.UpdateDoorways(m_world);
        // A door swinging changes what the lamps round it can see
        m_doorWasMoving.resize(m_world.Doors().size(), false);
        for (size_t d = 0; d < m_world.Doors().size(); ++d)
        {
            const WorldObjects::Door& door = m_world.Doors()[d];
            const bool moving = door.IsMoving();
            if (moving || m_doorWasMoving[d])
            {
                app.GetSceneRenderer().InvalidateLampShadows(door.hinge, door.panelOffset.x * 2.0f + 0.3f);
            }
            m_doorWasMoving[d] = moving;
        }
        environment.sceneLights.clear();
        PRED_PROFILE_SCOPE("Update: gather lamps");
        m_levelLights.Gather(environment.sceneLights);
        // The ship filmed from outside: her rooms' own lamps are not to light the hull that flies past them
        if (m_cine.Active() && m_cineFilm && !m_wayInShown && m_ship.StageHull().Built() && !m_ship.StageHull().Hidden())
        {
            glm::vec3 low;
            glm::vec3 high;
            ShipMap::RoomBounds(low, high);
            std::erase_if(environment.sceneLights, [&](const PunctualLight& light) { return glm::all(glm::greaterThan(light.position, low)) && glm::all(glm::lessThan(light.position, high)); });
        }
        for (PunctualLight& lamp : environment.sceneLights)
        {
            lamp.intensity *= std::max(cv_lampScale.Get(), 0.0f);
        }
        environment.sceneLights.insert(environment.sceneLights.end(), othersTorches.begin(), othersTorches.end());
        GatherItemLights(environment.sceneLights);
        GatherFireLights(environment.sceneLights);
        GatherGasLights(environment.sceneLights);
        GatherShuttleLights(environment.sceneLights, deltaSeconds);
        AirlockLights(environment.sceneLights);
        // The day coming down a hole into a cave
        for (const SitePlan::Cave& cave : m_facility.Built() ? m_facility.Plan().caves : std::vector<SitePlan::Cave>{})
        {
            if (cave.sink.w > 0.0f && glm::distance(glm::vec3(cave.sink), m_renderEye) < 90.0f)
            {
                PunctualLight day;
                day.position = glm::vec3(cave.sink) + glm::vec3(0.0f, 3.2f, 0.0f);
                day.color = environment.ambientSky + environment.sunColor * (environment.sunIntensity * 0.12f * std::max(-environment.sunDirection.y, 0.0f));
                day.intensity = 9.0f * cave.sink.w;
                day.range = 20.0f;
                day.innerAngle = 180.0f;
                day.outerAngle = 180.0f;
                day.sourceRadius = cave.sink.w * 0.7f;
                day.bounce = 0.25f;
                environment.sceneLights.push_back(day);
                // And what comes off the heap into the cave round it
                day.intensity = 3.2f * cave.sink.w;
                day.range = 14.0f;
                day.sourceRadius = 1.5f;
                for (int k = 0; k < 3; ++k)
                {
                    const float angle = static_cast<float>(k) * 2.0943951f;
                    const glm::vec2 out = glm::vec2(cave.sink.x, cave.sink.z) + glm::vec2(std::cos(angle), std::sin(angle)) * (cave.sink.w + 1.4f);
                    day.position = {out.x, cave.HeapAt(out.x, out.y) + 1.6f, out.y};
                    environment.sceneLights.push_back(day);
                }
            }
        }
        // And into the cave a site stands in, off the floor under it up over its roof and walls
        if (m_facility.Built() && m_facility.InCavern(m_renderEye) > 0.0f)
        {
            const float high = std::max(-environment.sunDirection.y, 0.0f);
            PunctualLight day;
            day.position = m_facility.Plan().landing + glm::vec3(0.0f, 7.0f, 0.0f);
            day.direction = glm::vec3(0.0f, 1.0f, 0.0f);
            day.color = m_cavernSky + environment.sunColor * (environment.sunIntensity * 0.3f * high * high);
            day.intensity = 600.0f;
            day.range = 120.0f;
            day.innerAngle = 40.0f;
            day.outerAngle = 88.0f;
            day.sourceRadius = 12.0f;
            day.bounce = 0.3f;
            environment.sceneLights.push_back(day);
        }
        // Only the lamps whose light reaches anywhere near the eye
        {
            constexpr float kReach = 250.0f;
            constexpr float kFadeFrom = 170.0f;
            std::vector<PunctualLight>& lamps = environment.sceneLights;
            const glm::vec3 eye = m_renderEye;
            lamps.erase(std::remove_if(lamps.begin(), lamps.end(), [&](const PunctualLight& lamp) { return glm::distance(lamp.position, eye) - lamp.range > kReach; }),
                        lamps.end());
            for (PunctualLight& lamp : lamps)
            {
                const float out = glm::distance(lamp.position, eye) - lamp.range;
                if (out > kFadeFrom)
                {
                    lamp.intensity *= 1.0f - (out - kFadeFrom) / (kReach - kFadeFrom);
                }
            }
            std::sort(lamps.begin(), lamps.end(), [&](const PunctualLight& a, const PunctualLight& b)
                      { return glm::distance(a.position, eye) - a.range < glm::distance(b.position, eye) - b.range; });
        }
        for (size_t i = 0; i < kMaxPunctualLights; ++i)
        {
            if (i < candidates.size())
            {
                environment.lights[i] = candidates[i].light;
            }
            else
            {
                environment.lights[i] = PunctualLight{};
                environment.lights[i].intensity = 0.0f;
            }
        }
        GatherBeams(environment);
    }

    // Behind everything
    if (m_viewUnder > 0.5f || m_eyeSealed)
    {
        const glm::vec3 murk = glm::clamp(m_scene.GetEnvironment().fogColor, glm::vec3(0.0f), glm::vec3(1.0f));
        const auto byte = [](float v) { return static_cast<uint32_t>(v * 255.0f + 0.5f); };
        renderer.SetClearColor((byte(murk.r) << 24) | (byte(murk.g) << 16) | (byte(murk.b) << 8) | 0xffu);
    }
    else
    {
        renderer.SetClearColor(0x11131aff);
    }

    laps.Mark("Update: finish, lights");
    UpdateDevice(deltaSeconds);
    // Navigation let go of however it was closed
    m_mapReleaseIn = std::max(m_mapReleaseIn - deltaSeconds, 0.0f);
    if (!m_mapOpen && m_mapHolder == LocalPlayerId() && m_campaignOpen && m_sessionMode != SessionMode::Offline && m_mapReleaseIn <= 0.0f)
    {
        m_mapReleaseIn = 1.0f;
        AskCampaign(CampaignAction::HoldMap, 0);
    }
    if (m_hidingSpot >= 0 || !Hands() || DeviceOpen() || (m_mySeat >= 0 && (m_mySeat >= kChairs ? CinematicFilmed() : m_cine.Active())))
    {
        m_interactions.ClearFocus();
    }
    else if (m_mySeat >= 0)
    {
        // From a seat, whatever is in reach but what is got into
        const bool shuttle = m_mySeat < kSeats;
        m_missionProps.Reach(m_interactions, shuttle && m_map == MapChoice::Facility, shuttle ? 5.0f : 2.2f);
        m_interactions.UpdateFocus(m_scene, app.GetPhysics(), m_renderEye, m_renderForward);
        const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
        if (focus.valid && (focus.kind == InteractionKind::HidingSpot || focus.kind == InteractionKind::Seat || focus.kind == InteractionKind::Lift))
        {
            m_interactions.ClearFocus();
        }
    }
    else if (!m_player.State().alive)
    {
        m_interactions.UpdateFocus(m_scene, app.GetPhysics(), m_supportDrone.Eye(), m_supportDrone.LookDirection());
        const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
        if (m_cameraMode == CameraMode::Fly || (focus.valid && !DroneWorks(focus.kind)))
        {
            m_interactions.ClearFocus();
        }
    }
    else
    {
        const PlayerView& playerView = m_player.View();
        // The shuttle's console only from aboard it
        m_missionProps.Reach(m_interactions, m_facility.Shuttle().Aboard(playerView.eyePosition));
        m_interactions.UpdateFocus(m_scene, app.GetPhysics(), playerView.eyePosition,
                                   playerView.Forward());
    }

    laps.Mark("Update: reach");
    AgeTracers(deltaSeconds);
    // Marks left on anything the physics moves go where it goes
    FollowBulletHoles();
    // Beacons and the lobby, out and in
    UpdateDiscovery(deltaSeconds);
    // Before the voice and the rest
    UpdateRebinding();
    UpdateVoice(deltaSeconds);
    UpdateMicrophoneTest(deltaSeconds);
    UpdateSounds(deltaSeconds);
    laps.Mark("Update: net, sound");
    TakeThrownMagazines(m_body);
    UpdateFallenMagazines(deltaSeconds);
    UpdateCreatureVisuals(deltaSeconds);
    UpdateFlares(deltaSeconds);
    UpdateFire(deltaSeconds);
    laps.Mark("Update: creatures, props");
    app.GetSceneRenderer().SetWireframe(cv_wireframe.Get());
    app.GetSceneRenderer().SetDetail(cv_detail.Get());

    // Occlusion settings, pushed every frame
    ShadowSettings& shadows = app.GetSceneRenderer().Shadows();
    const float high = m_map == MapChoice::Facility && m_facility.Built() && !m_facility.Plan().InSpace() ? m_renderEye.y - m_facility.Terrain().Height(m_renderEye.x, m_renderEye.z) : 0.0f;
    // Nor with no sun to cast them
    const Environment& lit = m_scene.GetEnvironment();
    // On the ground only over the horizon; out in space it can be under the ship
    const bool sunCasts = (lit.sunDirection.y < -0.01f || m_skyInShip) && lit.sunIntensity > 0.08f;
    shadows.sunEnabled = cv_sunShadows.Get() && sunCasts;
    shadows.sunFar = 1.0f - glm::smoothstep(170.0f, 330.0f, high);
    shadows.skyEnabled = cv_skyShadows.Get();
    // Diving out of the bay, no longer under the ship
    // Seen from outside in space, with light from every side and no sky over her
    const bool inVoid = m_skyInShip && !OnGround();
    const bool outside = inVoid && !m_ship.Contains(m_renderEye) && !(m_facility.Built() && m_map == MapChoice::Facility && (m_facility.InHull(m_renderEye) || m_facility.Shuttle().Aboard(m_renderEye)));
    m_skyClear += ((outside ? 1.0f : 0.0f) - m_skyClear) * (CinematicFilmed() ? 1.0f : 1.0f - std::exp(-2.2f * m_lastFrameSeconds));
    shadows.skyOpen = m_mySeat >= 0 && m_cine.Active() && m_cine.Playing().name.starts_with("ship_launch")
                          ? 0.5f * (m_cine.Playing().name == "ship_launch" ? glm::smoothstep(0.1f, 0.6f, LaunchDive()) : glm::smoothstep(9.0f, 12.0f, m_cine.Time()))
                          : m_skyClear;
    shadows.farReach = inVoid ? 900.0f : 360.0f;
    app.GetSceneRenderer().SetLampShadowsEnabled(cv_lampShadows.Get());
    shadows.distance = std::clamp(cv_shadowDistance.Get(), 10.0f, 160.0f);
    // What light there is in a cave the site stands in is the same all through it
    shadows.indoorLight = glm::mix(std::clamp(cv_indoorLight.Get(), 0.0f, 1.0f), 1.0f, m_facility.InCavern(m_renderEye));
    // In a hull, all there is of it
    if (m_facility.Built() && m_facility.Plan().InSpace() && m_map == MapChoice::Facility)
    {
        shadows.indoorLight = glm::mix(shadows.indoorLight, 1.0f, m_hullInside);
    }
    shadows.skyOnlyAt = m_facility.InCavern(m_renderEye) > 0.5f ? glm::vec3(m_facility.Plan().landing.x, m_facility.Plan().landing.z, SiteCavern::kHoleAcross) : glm::vec3(0.0f);
    shadows.sunBias = cv_sunShadowBias.Get();
    shadows.sunNormalOffset = cv_sunShadowOffset.Get();
    shadows.skyBias = cv_skyShadowBias.Get();
    shadows.skyNormalOffset = cv_skyShadowOffset.Get();
    shadows.spotEnabled = cv_spotShadows.Get();
    shadows.debugView = std::clamp(cv_occlusionDebug.Get(), 0, 4);
    app.SetEntityCount(m_scene.EntityCount());
}

void PredationGame::TakeThrownMagazines(PlayerBody& body)
{
    constexpr size_t kMost = 14;
    PhysicsWorld& physics = m_app->GetPhysics();
    for (const PlayerBody::ThrownMagazine& thrown : body.TakeThrown())
    {
        Transform at;
        at.position = thrown.position + thrown.rotation * thrown.centre;
        at.rotation = thrown.rotation;
        FallenMagazine fallen;
        fallen.body = physics.CreateBox(glm::max(thrown.half, glm::vec3(0.008f)), at, BodyMotion::Dynamic, 1800.0f, PhysicsLayer::Debris);
        if (!fallen.body.IsValid())
        {
            continue;
        }
        fallen.centre = thrown.centre;
        physics.SetLinearVelocity(fallen.body, thrown.velocity);
        physics.SetAngularVelocity(fallen.body, thrown.spin);
        for (const PlayerBody::ThrownMagazine::Piece& piece : thrown.pieces)
        {
            Transform placed;
            placed.position = thrown.position;
            placed.rotation = thrown.rotation;
            Material bare = piece.material;
            bare.weathering = 0.0f;
            fallen.pieces.push_back(m_scene.CreateMeshEntity("magazine", placed, piece.mesh, bare));
        }
        if (m_fallenMagazines.size() >= kMost)
        {
            m_fallenMagazines.front().age = 1.0e6f;
        }
        m_fallenMagazines.push_back(std::move(fallen));
    }
}

void PredationGame::UpdateFallenMagazines(float dt)
{
    constexpr float kLie = 120.0f;
    PhysicsWorld& physics = m_app->GetPhysics();
    for (FallenMagazine& fallen : m_fallenMagazines)
    {
        fallen.age += dt;
        if (!physics.IsValid(fallen.body))
        {
            continue;
        }
        const Transform at = physics.GetTransform(fallen.body);
        for (const Entity piece : fallen.pieces)
        {
            if (Transform* transform = m_scene.GetTransform(piece))
            {
                transform->position = at.position - at.rotation * fallen.centre;
                transform->rotation = at.rotation;
            }
        }
        // Its first knock on the floor
        const float speed = glm::length(physics.GetLinearVelocity(fallen.body));
        if (!fallen.landed && fallen.speed > 1.2f && speed < fallen.speed * 0.8f)
        {
            fallen.landed = true;
            PlayNamed("Weapons/carbine_mag_out", at.position, 0.5f, 0.83f, true);
        }
        fallen.speed = speed;
    }
    std::erase_if(m_fallenMagazines, [&](const FallenMagazine& fallen)
                  {
                      if (fallen.age < kLie)
                      {
                          return false;
                      }
                      physics.DestroyBody(fallen.body);
                      for (const Entity piece : fallen.pieces)
                      {
                          m_scene.Destroy(piece);
                      }
                      return true;
                  });
}

void PredationGame::ClearFallenMagazines()
{
    for (FallenMagazine& fallen : m_fallenMagazines)
    {
        fallen.age = 1.0e6f;
    }
    UpdateFallenMagazines(0.0f);
}

void PredationGame::OnRender()
{
    Application& app = *m_app;

    m_itemIcons.Render(app.GetSceneRenderer(), app.GetMeshes());
    RenderAttachmentGun();

    // The editor draws its own scene
    if (m_screen == Screen::Editor)
    {
        // The panel first, into its own target
        app.GetSceneRenderer().SetHiddenRegions({});
        app.GetSceneRenderer().ShowRooms();
        app.GetSceneRenderer().SetOnlyNear(glm::vec3(0.0f), 0.0f);
        RenderEditorFirstPerson();
        app.GetSceneRenderer().Draw(Renderer::kViewMain, m_editorScene, app.GetMeshes(),
                                    m_camera.position);
        DrawDebugOverlays();
        return;
    }

    // A new frame for the planets
    m_planets.NewFrame();
    // The world the crew is at, left or is going to always ready, whatever the map shows
    if (const StarSystem* system = m_campaignOpen && m_screen == Screen::Playing ? CurrentSystem() : nullptr)
    {
        for (const int at : {m_campaign.body, m_campaign.travel.from, m_campaign.travel.target})
        {
            if (const Body* body = system->Find(at); body != nullptr && body->kind != BodyKind::Station)
            {
                m_planets.Keep(LookNow(*body));
            }
        }
    }
    // The system map into its own target, before the UI that shows it
    RenderSystemMap();
    RenderPlanetShot();
    // Over the whole screen, its own picture
    if (m_mapOpen && m_campaignOpen && m_planets.IsValid() && m_screen == Screen::Playing)
    {
        DrawDebugOverlays();
        return;
    }

    const glm::vec3 viewPosition = m_renderEye;
    SetShutRoom();
    // The title is its world and nothing else, wherever was left for it
    app.GetSceneRenderer().SetOnlyNear(ShipSpec::kStage, m_screen == Screen::Title ? ShipSpec::kStageReach : 0.0f);
    // Depth from the sun and depth from overhead, both fitted around the eye
    PRED_PROFILE_SCOPE("Render: submit");
    // Flying in the shuttle
    const bool carried = m_cine.Active() && m_mySeat >= 0 && m_cameraMode == CameraMode::FirstPerson && SeatShuttle().Built();
    // Filmed, the maps go with the craft nearest the camera, so its edges in them stay still on it
    const bool filmed = m_cine.Active() && m_cineFilm;
    glm::vec3 shadowAnchor = carried ? SeatShuttle().Shown().position : glm::vec3(0.0f);
    if (filmed)
    {
        float nearest = 400.0f;
        for (const VehicleProp* craft : {&m_ship.StageHull(), &m_ship.Shuttle(), &m_facility.Shuttle()})
        {
            const float away = craft->Built() ? glm::distance(craft->Shown().position, viewPosition) : nearest;
            if (away < nearest)
            {
                nearest = away;
                shadowAnchor = craft->Shown().position;
            }
        }
    }
    // Each place drawn only to an eye near it, its shadows as well
    {
        std::vector<std::pair<glm::vec3, glm::vec3>> hidden;
        const auto far = [&](glm::vec3 low, glm::vec3 high, float reach)
        {
            const glm::vec2 eye{m_renderEye.x, m_renderEye.z};
            const glm::vec2 nearest = glm::clamp(eye, glm::vec2(low.x, low.z), glm::vec2(high.x, high.z));
            if (glm::distance(eye, nearest) > reach)
            {
                low.y = -1.0e6f;
                high.y = 1.0e6f;
                hidden.emplace_back(low, high);
            }
        };
        if (m_facility.Built())
        {
            glm::vec3 low;
            glm::vec3 high;
            m_facility.Bounds(low, high);
            // Further while the shuttle is coming down to it or going up from it
            far(low, high, m_map == MapChoice::Facility && m_cine.Active() ? 60000.0f : 2500.0f);
        }
        for (const auto& rooms : m_facility.BehindHull())
        {
            hidden.push_back(rooms);
        }
        {
            glm::vec3 low = ShipSpec::kOrigin - glm::vec3(500.0f);
            glm::vec3 high = ShipSpec::kOrigin + glm::vec3(500.0f);
            if (OutpostStanding())
            {
                m_outpostGround.Bounds(low, high);
            }
            far(low, high, m_map == MapChoice::TestMap ? 300.0f : 1200.0f);
        }
        // The testing area never from anywhere but itself
        far({-150.0f, 0.0f, -200.0f}, {260.0f, 0.0f, 150.0f}, m_map == MapChoice::TestMap || m_map == MapChoice::Lab ? 600.0f : -1.0f);
        // Filmed taking off from an outpost or setting down on one
        if (StageAtShip())
        {
            glm::vec3 low;
            glm::vec3 high;
            ShipMap::RoomBounds(low, high);
            app.GetSceneRenderer().SetHiddenRooms(low, high);
        }
        else
        {
            app.GetSceneRenderer().ShowRooms();
        }
        app.GetSceneRenderer().SetHiddenRegions(std::move(hidden));
    }
    app.GetSceneRenderer().SetBehindGlass(app.GetPostProcess().Solid());
    app.GetSceneRenderer().SetShadowsMoving(filmed);
    // Whatever has moved since the last frame
    std::vector<glm::vec4> movers = m_outpostLife.Flying();
    size_t kept = 0;
    const auto moving = [&](bool there, const glm::vec3& at, float reach)
    {
        m_shadowWas.resize(std::max(m_shadowWas.size(), kept + 1), at);
        glm::vec3& was = m_shadowWas[kept++];
        if (there && glm::distance(was, at) > 0.002f)
        {
            movers.push_back(glm::vec4(at, reach));
        }
        was = at;
    };
    for (const VehicleProp* craft : {&m_ship.StageHull(), &m_ship.Shuttle(), &m_facility.Shuttle()})
    {
        moving(craft->Built(), craft->Shown().position, craft == &m_ship.StageHull() ? 30.0f : 9.0f);
    }
    moving(m_supportDrone.Active(), m_supportDrone.Position(), 1.0f);
    for (const auto& [owner, drone] : m_remoteDrones)
    {
        moving(drone.Active(), drone.Position(), 1.0f);
    }
    app.GetSceneRenderer().SetShadowMovers(movers);
    app.GetSceneRenderer().SetShadowAnchor(shadowAnchor);
    app.GetSceneRenderer().RenderShadows(Renderer::kViewSunShadow, Renderer::kViewSunNearShadow, Renderer::kViewSunFarShadow, Renderer::kViewSkyShadow,
                                         Renderer::kViewSpotShadow, m_scene, app.GetMeshes(),
                                         viewPosition);

    app.GetSkyRenderer().SetBrightness(cv_skyBrightness.Get());
    // The air far off the very colour the sky is over the horizon
    if (Environment& air = m_scene.GetEnvironment(); air.farHaze.w > 0.0f)
    {
        air.farHaze = glm::vec4(app.GetSkyRenderer().Horizon(air), air.farHaze.w);
    }
    // The testing area's mirrors have one side
    const float inFront = glm::dot(viewPosition, glm::vec3(TestMapSpec::kMirrorPlane)) + TestMapSpec::kMirrorPlane.w;
    glm::vec4 siteMirror{0.0f};
    const auto mirrors = m_map == MapChoice::Ship ? m_outpostInteriors.Mirrors() : m_facility.Mirrors();
    if (cv_reflections.Get() && !mirrors.empty() && m_screen == Screen::Playing)
    {
        const glm::vec3 forward = -glm::vec3(glm::inverse(app.GetRenderer().ViewMatrix())[2]);
        const float reach = std::min(cv_reflectionDistance.Get(), 26.0f);
        float best = 1.0e9f;
        for (const auto& [centre, axis] : mirrors)
        {
            const glm::vec3 toEye = viewPosition - centre;
            const float distance = glm::length(toEye);
            const glm::vec3 out = glm::dot(axis, toEye) >= 0.0f ? axis : -axis;
            const float facing = distance > 1e-3f ? glm::dot(forward, -toEye / distance) : 1.0f;
            if (distance >= reach || glm::dot(out, toEye) < 0.07f * distance || facing < 0.45f)
            {
                continue;
            }
            const float score = distance * (2.0f - facing);
            if (score >= best)
            {
                continue;
            }
            // Not one behind a wall
            const glm::vec3 across = glm::normalize(glm::cross(out, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-6f));
            bool seen = distance < 0.6f;
            for (int ray = 0; ray < 9 && !seen; ++ray)
            {
                const glm::vec3 at = centre + out * 0.06f + across * (static_cast<float>(ray % 3 - 1) * 0.4f) + glm::vec3(0.0f, static_cast<float>(ray / 3 - 1) * 0.35f, 0.0f);
                const float far = glm::distance(at, viewPosition);
                seen = !m_app->GetPhysics().RayCastStatic(viewPosition, (at - viewPosition) / std::max(far, 1e-4f), far);
            }
            if (!seen)
            {
                continue;
            }
            best = score;
            // Across its face, a few millimetres out from its middle
            siteMirror = glm::vec4(out, -glm::dot(out, centre + out * 0.003f));
        }
    }
    if (cv_reflections.Get() && m_map == MapChoice::TestMap && inFront > 0.05f && inFront < cv_reflectionDistance.Get())
    {
        app.GetSceneRenderer().RenderReflection(
            Renderer::kViewReflectionSky, Renderer::kViewReflection, m_scene, app.GetMeshes(),
            TestMapSpec::kMirrorPlane, app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix(),
            viewPosition);
    }
    else if (glm::length(glm::vec3(siteMirror)) > 0.5f)
    {
        app.GetSceneRenderer().RenderReflection(Renderer::kViewReflectionSky, Renderer::kViewReflection, m_scene, app.GetMeshes(), siteMirror,
                                                app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix(), viewPosition, 30.0f);
    }
    else
    {
        // Explicitly, rather than by leaving it alone
        app.GetSceneRenderer().NoReflection();
    }
    // The sky behind the world, where none of it is, and the bodies in it
    app.GetSkyRenderer().Draw(Renderer::kViewSky, m_scene.GetEnvironment(), app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix(), true);
    if (!m_scene.GetEnvironment().fogBehind)
    {
        DrawSpaceBodies();
        DrawSiteGlobe();
    }
    app.GetSceneRenderer().SetCullFrustum(app.GetRenderer().ProjectionMatrix() * app.GetRenderer().ViewMatrix());
    if (m_skyInShip)
    {
        app.GetSceneRenderer().SetDrawRegion(m_renderEye, 1200.0f);
    }
    app.GetSceneRenderer().SetOutOfDoors((m_facility.Built() && m_facility.Contains(m_renderEye)) ? !m_facility.Indoors(m_renderEye) : GlassAtOutpost() && !m_outpostInteriors.Indoors(m_renderEye));
    glm::vec2 ownLow{-1.0e9f};
    glm::vec2 ownHigh{1.0e9f};
    const bool atSite = m_facility.Built() && m_facility.Contains(m_renderEye);
    if (!(atSite ? m_facility.Plan().BoxRound(m_renderEye, ownLow, ownHigh) : GlassAtOutpost() && m_outpostInteriors.BoxRound(m_renderEye, ownLow, ownHigh)))
    {
        ownLow = glm::vec2(-1.0e9f);
        ownHigh = glm::vec2(1.0e9f);
    }
    app.GetSceneRenderer().SetOwnBuilding(ownLow, ownHigh);
    if (cv_occlusion.Get() && m_facility.Built() && m_facility.Contains(m_renderEye))
    {
        PRED_PROFILE_SCOPE("Render: what walls hide");
        m_facility.FillOccluders(app.GetSceneRenderer().Occluders(), app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix(), m_renderEye);
    }
    else if (cv_occlusion.Get() && m_map == MapChoice::Ship && GlassAtOutpost() && !m_cine.Active() && (Docked() || m_outpostGround.Contains(m_renderEye)))
    {
        PRED_PROFILE_SCOPE("Render: what walls hide");
        m_outpostInteriors.FillOccluders(app.GetSceneRenderer().Occluders(), app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix(), m_renderEye);
    }
    if (cv_clusteredLights.Get())
    {
        app.GetSceneRenderer().SetClusterCamera(app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix());
    }
#if PRED_DEV_TOOLS
    app.GetSceneRenderer().SetFullbright(cv_fullbright.Get());
#else
    app.GetSceneRenderer().SetFullbright(false);
#endif
    const PostProcess::Last last = cv_mirrored.Get() ? app.GetPostProcess().LastPicture() : PostProcess::Last{};
    const PostProcess::Last aboard = InMovingShuttle() ? app.GetPostProcess().Carried(last) : last;
    app.GetSceneRenderer().SetLastPicture(aboard.picture, aboard.clip, aboard.eye, aboard.depth);
    const auto givesBack = [&](WaterRenderer::Look& water)
    {
        water.last = last.picture;
        water.lastClip = last.clip;
        water.lastEye = last.eye;
        water.lastDepth = last.depth;
    };
    app.GetSceneRenderer().Draw(Renderer::kViewMain, m_scene, app.GetMeshes(), viewPosition);
    // The marks on its surfaces
    app.GetSceneRenderer().DrawDecals(Renderer::kViewDecals);
    app.GetSceneRenderer().DrawGlass(Renderer::kViewTranslucent, viewPosition, WaterLand().Built() && WaterLand().Terrain().HasWater() ? WaterLand().Terrain().WaterLevel() : -1.0e9f, true);
    // The weather over the land, over all of that
    const bgfx::TextureHandle storm = [&]
    {
        PRED_PROFILE_SCOPE("Render: weather");
        return DrawWeatherField();
    }();
    if (!bgfx::isValid(storm))
    {
        app.GetPostProcess().DrawBeams();
    }
    // The site's water, if it has any and the eye is over its land
    if (const Mesh* water = WaterLand().WaterMesh().IsValid() ? app.GetMeshes().Get(WaterLand().WaterMesh()) : nullptr)
    {
        const SitePlan& plan = WaterLand().Plan();
        const glm::vec2 middle{plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f};
        if (m_screen != Screen::Title && glm::distance(glm::vec2(viewPosition.x, viewPosition.z), middle) < (m_map == MapChoice::Facility || &WaterLand() == &m_outpostGround ? 60000.0f : 2500.0f))
        {
            const SiteMap::Look& look = WaterLand().GetLook();
            WaterRenderer::Look waterLook;
            SiteWaterLook(waterLook.tint, waterLook.clarity);
            waterLook.below = m_viewUnder > 0.5f;
            waterLook.ripples = look.liquid == SiteMap::Look::Liquid::Ice ? IceNear() : RipplesNear(viewPosition);
            waterLook.rain = Weather::KindOf(look.weather) == Weather::Kind::Rain ? std::clamp(look.weatherAmount, 0.0f, 1.0f) : 0.0f;
            // Or lava, acid or ice in its place
            switch (look.liquid)
            {
            case SiteMap::Look::Liquid::Lava: waterLook.kind = 1; break;
            case SiteMap::Look::Liquid::Acid:
                waterLook.kind = 2;
                waterLook.rain = std::max(waterLook.rain, 0.25f);
                break;
            case SiteMap::Look::Liquid::Ice: waterLook.kind = 3; break;
            default: break;
            }
            waterLook.wind = glm::length(m_scene.GetEnvironment().wind) + 2.0f;
            waterLook.seconds = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
            // The same waves the swimmers ride
            waterLook.waves = m_seaWaves;
            waterLook.posts = WaterLand().SeaPosts();
            waterLook.fineMiddle = WaterLand().Terrain().WaterMiddle();
            waterLook.fineReach = WaterLand().Terrain().WaterFineReach();
            waterLook.skyBrightness = cv_skyBrightness.Get();
            waterLook.linear = app.GetPostProcess().Active();
            waterLook.storm = storm;
            givesBack(waterLook);
            {
                // The low cloud over the far sea is what it meets, and is lost into (fs_post_final's deck)
                const Environment& seen = m_scene.GetEnvironment();
                const float cover = app.GetPostProcess().Active() && WaterLand().Built() && cv_clouds.Get() ? seen.deckCover : 0.0f;
                waterLook.overcast = (seen.ambientSky * glm::mix(1.6f, 0.7f, seen.cloudDark) + seen.fogColor * 0.25f) * 0.6f +
                                     seen.sunColor * seen.sunIntensity * (0.2f + 0.25f * std::max(-seen.sunDirection.y, 0.0f));
                waterLook.overcastShare = cover * glm::smoothstep(0.45f, 0.85f, cover);
            }
            waterLook.pixel = {1.0f / static_cast<float>(std::max(app.GetRenderer().SceneWidth(), 1)), 1.0f / static_cast<float>(std::max(app.GetRenderer().SceneHeight(), 1))};
            // The water in the ice's holes under what stands out over it
            if (const Mesh* holes = WaterLand().IceHoles().IsValid() ? app.GetMeshes().Get(WaterLand().IceHoles()) : nullptr)
            {
                WaterRenderer::Look holeLook = waterLook;
                holeLook.kind = 0;
                holeLook.ripples = RipplesNear(viewPosition);
                holeLook.wind *= 0.4f;
                m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *holes, m_scene.GetEnvironment(), viewPosition, holeLook);
            }
            m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *water, m_scene.GetEnvironment(), viewPosition, waterLook);
            // The tops of the ice afloat in them
            for (const SiteMap::IcePlace& place : WaterLand().Ice())
            {
                const Mesh* tops = place.topMesh.IsValid() && glm::distance(place.ice.at, glm::vec2(viewPosition.x, viewPosition.z)) < 150.0f ? app.GetMeshes().Get(place.topMesh) : nullptr;
                if (tops != nullptr)
                {
                    m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *tops, m_scene.GetEnvironment(), viewPosition, waterLook);
                }
            }
        }
    }
    // The water standing in its flooded buildings
    if (const Mesh* flood = m_facility.IndoorWaterMesh().IsValid() ? app.GetMeshes().Get(m_facility.IndoorWaterMesh()) : nullptr)
    {
        WaterRenderer::Look floodLook;
        SiteWaterLook(floodLook.tint, floodLook.clarity);
        // Gone stale where it has stood
        floodLook.tint = glm::mix(floodLook.tint, glm::vec3(0.035f, 0.04f, 0.026f), 0.6f);
        floodLook.clarity *= 0.5f;
        floodLook.wind = 0.0f;
        floodLook.seconds = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
        floodLook.below = m_viewUnder > 0.5f;
        floodLook.roofed = true;
        floodLook.ripples = RipplesNear(viewPosition);
        floodLook.skyBrightness = cv_skyBrightness.Get();
        floodLook.linear = app.GetPostProcess().Active();
        givesBack(floodLook);
        m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *flood, m_scene.GetEnvironment(), viewPosition, floodLook);
    }
    // The sea in each lockout, as full as it is now
    for (const SiteMap::Lockout& lockout : m_facility.Lockouts())
    {
        const Mesh* sheet = lockout.water.IsValid() ? app.GetMeshes().Get(lockout.water) : nullptr;
        if (sheet == nullptr || lockout.level < 0.01f)
        {
            continue;
        }
        WaterRenderer::Look look;
        SiteWaterLook(look.tint, look.clarity);
        look.wind = 0.0f;
        look.seconds = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
        look.below = m_viewUnder > 0.5f;
        look.roofed = true;
        look.ripples = RipplesNear(viewPosition);
        look.skyBrightness = cv_skyBrightness.Get();
        look.linear = app.GetPostProcess().Active();
        givesBack(look);
        look.lift = lockout.level * (lockout.max.y - lockout.min.y) - 0.02f;
        m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *sheet, m_scene.GetEnvironment(), viewPosition, look);
    }
    // The panes with water past them, what runs down them over it
    app.GetSceneRenderer().DrawGlass(Renderer::kViewTranslucent, viewPosition);
    if (m_screen == Screen::Title)
    {
        DrawDebugOverlays();
        return;
    }
    PRED_PROFILE_SCOPE("Render: in the air");
    // The air with something in it
    {
        PRED_PROFILE_SCOPE("Air: weather");
        m_airSprites = m_weather.Sprites();
        const Environment& lit = m_scene.GetEnvironment();
        const glm::vec3 light = lit.ambientSky * 1.4f + lit.ambientGround * 0.4f + lit.sunColor * lit.sunIntensity * 0.35f;
        m_splashes.Sprites(m_airSprites, light, lit.fogColor, lit.fogStart, lit.fogEnd, viewPosition);
    }
    if (m_facility.Built())
    {
        Vents::Plumes(m_facility.GetVents(), m_facility.GetLook().biome, std::fmod(m_campaign.clock, 86400.0),
                      glm::vec3(m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y),
                      m_scene.GetEnvironment(), viewPosition, m_airSprites);
        Vents::Plumes(m_facility.WreckSmoke(), glm::vec3(0.16f, 0.15f, 0.14f), 0.34f, std::fmod(m_campaign.clock, 86400.0), glm::vec3(m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y),
                      m_scene.GetEnvironment(), viewPosition, m_airSprites);
        AcidFumes(m_airSprites, viewPosition);
    }
    if (WaterLand().Built())
    {
        if (WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Water)
        {
            for (const Fall& fall : WaterLand().Terrain().Falls())
            {
                fall.Spray(std::fmod(m_campaign.clock, 86400.0), glm::vec3(m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y),
                           m_scene.GetEnvironment(), viewPosition, m_airSprites);
            }
        }
    }
    if (m_facility.Built())
    {
        Vents::Jets(m_facility.GetVents(), m_campaign.clock, glm::vec3(m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y),
                    m_scene.GetEnvironment(), viewPosition, m_airSprites);
    }
    // An outpost's
    if (OutpostStanding())
    {
        const glm::vec3 wind{m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y};
        const double seconds = std::fmod(m_campaign.clock, 86400.0);
        Vents::Plumes(m_outpostSmoke, glm::vec3(0.32f, 0.31f, 0.3f), 0.2f, seconds, wind, m_scene.GetEnvironment(), viewPosition, m_airSprites);
        Vents::Plumes(m_outpostSteam, glm::vec3(0.88f), 0.12f, seconds, wind, m_scene.GetEnvironment(), viewPosition, m_airSprites);
    }
    RampSteam(m_airSprites);
    AirlockSteam(m_airSprites);
    JetSprites(m_airSprites);
    ExhaustSprites(m_airSprites);
    FireSprites(m_airSprites);
    GasSprites(m_airSprites);
    ShotSprites(m_airSprites);
    {
        PRED_PROFILE_SCOPE("Air: particles");
        m_particles.Sprites(m_airSprites, [this](const glm::vec3& at) { return AirLight(at); }, viewPosition);
    }
    GiantBeam(m_airSprites, viewPosition);
    // None of it under water
    if (m_viewUnder > 0.5f || m_eyeSealed)
    {
        m_airSprites.clear();
        if (m_viewUnder > 0.5f && m_swimWaterSet)
        {
            // What is in the water itself
            const Environment& lit = m_scene.GetEnvironment();
            m_particles.Sprites(m_airSprites, [&](const glm::vec3&) { return lit.fogColor * 2.2f; }, viewPosition);
            std::erase_if(m_airSprites, [this](const Sprite& sprite) { return m_swimWater.depth(sprite.at) <= 0.0f; });
            for (Sprite& sprite : m_airSprites)
            {
                const float away = glm::distance(sprite.at, viewPosition);
                sprite.colour = glm::mix(sprite.colour, lit.fogColor, std::clamp((away - lit.fogStart) / std::max(lit.fogEnd - lit.fogStart, 1.0e-3f), 0.0f, 1.0f));
                sprite.alpha *= glm::smoothstep(0.25f, 0.9f, away);
            }
            MarineSnow(m_airSprites);
        }
    }
    else if (m_swimWaterSet)
    {
        const float surface = m_swimWater.level + m_seaWaves.Highest();
        m_airSprites.erase(std::remove_if(m_airSprites.begin(), m_airSprites.end(),
                                          [&](const Sprite& sprite)
                                          { return sprite.at.y < surface + 0.05f && m_swimWater.depth(sprite.at) > 0.0f && sprite.at.y < m_swimWater.SurfaceAt(sprite.at); }),
                           m_airSprites.end());
        // A big soft one over it
        for (Sprite& sprite : m_airSprites)
        {
            const float half = sprite.size * 0.5f;
            if (half > 0.3f && sprite.at.y - half < surface && m_swimWater.depth(sprite.at) > -half)
            {
                sprite.alpha *= glm::smoothstep(0.0f, half, sprite.at.y - surface);
                sprite.at.y = surface + half;
            }
        }
    }
    if (bgfx::isValid(storm))
    {
        PRED_PROFILE_SCOPE("Air: through the storm");
        const SiteMap::Look& look = GroundHere(m_renderEye)->GetLook();
        for (Sprite& sprite : m_airSprites)
        {
            if (glm::distance(sprite.at, viewPosition) > 40.0f)
            {
                sprite.alpha *= m_weatherField.Through(viewPosition, sprite.at, Weather::KindOf(look.weather), look.weatherAmount);
            }
        }
    }
    {
        PRED_PROFILE_SCOPE("Render: sprites");
        m_sprites.Draw(Renderer::kViewTranslucent, Depth::Test(), viewPosition, m_airSprites);
    }
    DrawDebugOverlays();
}

glm::vec3 PredationGame::WeatherColour(const SiteMap::Look& look) const
{
    const Environment& environment = m_scene.GetEnvironment();
    const Weather::Kind kind = Weather::KindOf(look.weather);
    const glm::vec3 lit = environment.ambientSky + environment.sunColor * environment.sunIntensity * 0.25f;
    const glm::vec3 stuff = kind == Weather::Kind::Dust   ? look.Dust() * glm::vec3(0.9f, 0.82f, 0.7f)
                            : kind == Weather::Kind::Snow ? glm::vec3(0.8f, 0.83f, 0.87f)
                            : kind == Weather::Kind::Ash  ? glm::vec3(0.2f, 0.19f, 0.19f)
                                                          : glm::vec3(0.5f, 0.54f, 0.58f);
    const float daylight = glm::smoothstep(0.0f, 0.3f, -environment.sunDirection.y);
    const float glows = glm::mix(0.8f, kind == Weather::Kind::Snow ? 2.2f : kind == Weather::Kind::Dust ? 1.5f : 1.0f, daylight);
    return glm::min(stuff * lit * glows, glm::vec3(1.0f));
}

void PredationGame::GatherBeams(Environment& environment)
{
    PostProcess::Air air;
    environment.airApart = false;
    if (!cv_beams.Get() || !m_app->GetPostProcess().AirShows() || environment.airHaze <= 0.001f || m_screen == Screen::Title)
    {
        m_app->GetPostProcess().SetAir(std::move(air));
        return;
    }
    environment.airApart = true;
    const glm::vec3 eye = m_renderEye;
    const auto beam = [&](const PunctualLight& light, float strength, float size)
    {
        PostProcess::Beam made;
        made.at = light.position;
        made.range = light.range;
        made.light = light.color * (light.intensity * strength);
        made.way = glm::length(light.direction) > 1.0e-4f ? glm::normalize(light.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
        const bool round = light.outerAngle >= 179.0f;
        made.cosInner = round ? -1.0f : std::cos(glm::radians(std::clamp(light.innerAngle, 0.0f, 180.0f)));
        made.cosOuter = round ? -2.0f : std::cos(glm::radians(std::clamp(std::max(light.outerAngle, light.innerAngle + 0.5f), 0.0f, 180.0f)));
        made.size = size;
        if (light.bounded)
        {
            made.low = light.boundsMin;
            made.high = light.boundsMax;
        }
        air.beams.push_back(made);
    };
    // The torch, as long as it is carried by the eye
    const PunctualLight& torch = environment.lights[0];
    if (torch.intensity > 0.0f && torch.range > 0.0f && torch.outerAngle < 89.0f && glm::distance(torch.position, eye) < 8.0f)
    {
        beam(torch, 2.2f, 3.0f);
        air.beams.back().range = std::min(torch.range, 34.0f);
    }
    // The lamps about, those that would show most
    struct Seen
    {
        const PunctualLight* light = nullptr;
        float score = 0.0f;
        float near = 0.0f;
    };
    std::vector<Seen> seen;
    for (const PunctualLight& light : environment.sceneLights)
    {
        if (light.intensity <= 0.05f || light.range > 60.0f || light.fallbackFor != 0)
        {
            continue;
        }
        const glm::vec3 to = light.position - eye;
        const float away = glm::length(to);
        const float reach = std::max(light.range * 2.2f, 24.0f);
        const float near = 1.0f - glm::smoothstep(reach * 0.7f, reach, away);
        if (near <= 0.0f || (away > light.range && glm::dot(to, m_renderForward) < -light.range))
        {
            continue;
        }
        seen.push_back({&light, light.intensity * near / (away * away + 9.0f), near});
    }
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.score > b.score; });
    const size_t room = PostProcess::kBeams - air.beams.size();
    // None that comes or goes as another passes it
    const float least = seen.size() > room ? seen[room].score : 0.0f;
    for (size_t i = 0; i < std::min(seen.size(), room); ++i)
    {
        const PunctualLight& light = *seen[i].light;
        const float in = std::clamp((seen[i].score - least) / std::max(seen[i].score, 1.0e-6f) * 3.0f, 0.0f, 1.0f);
        beam(light, seen[i].near * in * 8.0f * std::sqrt(7.0f / std::max(light.intensity, 3.0f)), std::max(light.sourceRadius, 0.35f));
    }
    air.eye = eye;
    air.thick = 0.0035f * std::clamp(environment.airHaze, 0.0f, 1.5f) * (1.0f + 1.2f * std::clamp(environment.eyeInMedium, 0.0f, 1.0f));
    air.drift = static_cast<float>(std::fmod(m_campaign.clock * 0.12, 4096.0));
    air.water = std::clamp(environment.eyeInMedium, 0.0f, 1.0f);
    air.waterReach = std::max(environment.waterReach * 0.5f, 0.8f);
    m_app->GetPostProcess().SetAir(std::move(air));
}

bgfx::TextureHandle PredationGame::DrawCavernDay(float in)
{
    const SiteCavern& cavern = m_facility.Plan().cavern;
    const Environment& lit = m_scene.GetEnvironment();
    PostProcess::DayShaft shaft;
    shaft.eye = m_renderEye;
    shaft.hole = m_facility.Plan().landing;
    shaft.hole.y = cavern.Floor() + SiteCavern::kHigh - 4.0f;
    shaft.radius = SiteCavern::kHoleAcross;
    shaft.floor = cavern.Floor() - 3.0f;
    shaft.top = cavern.Floor() + SiteCavern::kLand;
    shaft.toSun = -lit.sunDirection;
    // Low in the sky, most of it falls on the sides of the hole
    const float up = std::max(shaft.toSun.y, 0.02f);
    const float aside = (SiteCavern::kLand - SiteCavern::kHigh) * std::sqrt(std::max(1.0f - up * up, 0.0f)) / up;
    shaft.sunShare = std::clamp(1.0f - aside / (2.0f * shaft.radius), 0.0f, 1.0f) * in;
    shaft.sun = lit.sunColor * lit.sunIntensity;
    shaft.sky = m_cavernSky * in;
    shaft.skyThick = 1.0f + 3.0f * std::clamp(m_stormNow, 0.0f, 1.0f);
    shaft.day = glm::smoothstep(-0.05f, 0.2f, -lit.sunDirection.y);
    shaft.drift = static_cast<float>(std::fmod(m_campaign.clock, 40960.0));
    return m_app->GetPostProcess().DrawDayShaft(shaft);
}

bgfx::TextureHandle PredationGame::DrawWeatherField()
{
    const SiteMap* here = GroundHere(m_renderEye);
    if (const float in = here == &m_facility && m_screen != Screen::Title ? m_facility.InCavern(m_renderEye) : 0.0f; in > 0.0f)
    {
        return DrawCavernDay(in);
    }
    if (here == nullptr || m_screen == Screen::Title || !m_weatherField.Laid() || m_viewUnder > 0.5f || m_eyeSealed)
    {
        return BGFX_INVALID_HANDLE;
    }
    const SiteMap::Look& look = here->GetLook();
    PostProcess::Storm storm = m_weatherField.Drawn(Weather::KindOf(look.weather), std::clamp(look.weatherAmount, 0.0f, 1.0f));
    if (!storm.on)
    {
        return BGFX_INVALID_HANDLE;
    }
    const Environment& lit = m_scene.GetEnvironment();
    storm.eye = m_renderEye;
    storm.light = WeatherColour(look) + glm::vec3(0.75f, 0.8f, 1.0f) * lit.lightning * 0.25f;
    storm.toSun = -lit.sunDirection;
    storm.sun = std::clamp(lit.sunIntensity * 0.7f, 0.0f, 1.0f) * glm::smoothstep(0.0f, 0.15f, -lit.sunDirection.y);
    storm.haze = lit.fogColor;
    // Dark against the sky from as far off as it is seen
    storm.hazeEnd = lit.fogEnd * (Weather::KindOf(look.weather) == Weather::Kind::Rain ? 3.0f : 1.0f);
    storm.from = glm::mix(45.0f, 20.0f, std::clamp(m_eyeOutdoors, 0.0f, 1.0f));
    return m_app->GetPostProcess().DrawStorm(storm);
}

Weather::Front PredationGame::SiteFront(const SiteMap& site, double clock) const
{
    const SiteMap::Look& look = site.GetLook();
    if (m_weatherHeld || m_climateAmount < 0.15f || Weather::KindOf(look.weather) == Weather::Kind::None || look.airless || site.Terrain().Submerged() || FirstDaysClear(clock) < 0.5f)
    {
        return {};
    }
    return Weather::FrontAt(site.Seed(), clock);
}

float PredationGame::SiteWeatherAt(const SiteMap& site, double clock) const
{
    const float spell = m_climateAmount * Weather::ShowerAt(site.Seed(), clock) * FirstDaysClear(clock);
    return std::clamp(std::max(spell, SiteFront(site, clock).strength), 0.0f, 1.0f);
}

void PredationGame::AddRipple(const glm::vec3& at, float strength, float after)
{
    const double now = m_campaign.clock;
    // Not another on top of one just made there
    for (const Ripple& ripple : m_ripples)
    {
        if (now - ripple.born < 0.12 && glm::distance(ripple.at, glm::vec2(at.x, at.z)) < 0.3f)
        {
            return;
        }
    }
    m_ripples.erase(std::remove_if(m_ripples.begin(), m_ripples.end(), [&](const Ripple& ripple) { return now - ripple.born > 5.0; }),
                    m_ripples.end());
    m_ripples.push_back({{at.x, at.z}, now + static_cast<double>(after), std::clamp(strength, 0.0f, 1.0f)});
    if (strength > 0.45f)
    {
        m_facility.ShoveIce(at, glm::vec2(0.0f), 0.25f * strength);
    }
}

void PredationGame::AddWake(const glm::vec3& at, float radius)
{
    m_ripples.push_back({{at.x, at.z}, m_campaign.clock, std::clamp(radius, 1.01f, 12.0f)});
}

std::vector<glm::vec4> PredationGame::RipplesNear(const glm::vec3& eye) const
{
    const double now = m_campaign.clock;
    std::vector<glm::vec4> near;
    for (const Ripple& ripple : m_ripples)
    {
        const float age = static_cast<float>(now - ripple.born);
        if (age >= 0.0f && age < 5.0f)
        {
            near.push_back({ripple.at.x, ripple.at.y, age, ripple.strength});
        }
    }
    std::sort(near.begin(), near.end(), [&](const glm::vec4& a, const glm::vec4& b)
              { return glm::distance(glm::vec2(a), glm::vec2(eye.x, eye.z)) < glm::distance(glm::vec2(b), glm::vec2(eye.x, eye.z)); });
    if (near.size() > static_cast<size_t>(WaterRenderer::kMostRipples))
    {
        near.resize(static_cast<size_t>(WaterRenderer::kMostRipples));
    }
    return near;
}

void PredationGame::UpdateLightning(float dt, float storm)
{
    const auto hash = [](uint32_t a, uint32_t b)
    {
        uint32_t h = a * 0x8DA6B343u ^ b * 0xD8163841u;
        h ^= h >> 13;
        h *= 0x5BD1E995u;
        h ^= h >> 15;
        return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    };
    const double now = m_campaign.clock;
    bool strike = false;
    float distance = 0.0f;
    float yaw = 0.0f;
    float shape = 0.0f;
    if (storm > 0.0f && m_lightningClock >= 0.0 && now > m_lightningClock && now - m_lightningClock < 2.0)
    {
        const double stretch = glm::mix(45.0, 9.0, static_cast<double>(storm));
        const uint32_t site = m_facility.Seed();
        for (auto k = static_cast<int64_t>(std::floor(m_lightningClock / stretch)); k <= static_cast<int64_t>(std::floor(now / stretch)); ++k)
        {
            const auto slot = static_cast<uint32_t>(k);
            const double at = (static_cast<double>(k) + 0.1 + 0.8 * hash(site, slot * 5u)) * stretch;
            if (at > m_lightningClock && at <= now)
            {
                strike = true;
                distance = 400.0f + 5600.0f * std::pow(hash(site, slot * 5u + 1u), 1.4f);
                yaw = hash(site, slot * 5u + 2u) * glm::two_pi<float>();
                shape = hash(site, slot * 5u + 3u) * 100.0f;
            }
        }
    }
    // A clock that has jumped
    m_lightningClock = now;
    // One asked for (lightning_now), on this machine only, to look at
    if (m_lightningIn <= 0.0f)
    {
        m_lightningIn = 1.0f;
        const auto random = [] { return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); };
        strike = true;
        distance = m_lightningAim.y > 0.0f ? m_lightningAim.y : 400.0f + 5600.0f * std::pow(random(), 1.4f);
        yaw = m_lightningAim.x >= 0.0f ? glm::radians(m_lightningAim.x) : random() * glm::two_pi<float>();
        shape = random() * 100.0f;
        m_lightningAim = glm::vec2(-1.0f);
    }
    if (strike)
    {
        PRED_LOG_DEBUG(Gameplay, "Lightning {:.0f} m off at {:.0f} degrees", distance, glm::degrees(yaw));
        m_lightningAge = 0.0f;
        m_lightningDistance = distance;
        m_lightningSeed = shape;
        // Up to the cloud base, a kilometre and some up
        const float top = 1100.0f / std::sqrt(1100.0f * 1100.0f + distance * distance);
        m_lightningBolt = {yaw, top, shape, 0.0f};
        // Close by, whatever is out in it starts
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (IsAuthority() && distance < 1300.0f && creature->Alive() && !m_facility.Indoors(creature->Position()))
            {
                creature->Brain().OnBang(creature->Position() + glm::vec3(std::sin(yaw), 0.4f, -std::cos(yaw)) * 40.0f, 0.4f, "lightning", m_creatureClock);
            }
        }
        // The thunder, as long after as sound takes to come that far
        const float near = 1.0f - glm::smoothstep(400.0f, 6000.0f, distance);
        const glm::vec3 towards{std::sin(yaw), 0.3f, -std::cos(yaw)};
        QueueSound(distance / 343.0f, distance < 1300.0f ? "Weather/thunder_near" : "Weather/thunder", m_renderEye + towards * 2.0f,
                   glm::mix(0.1f, 0.42f, near), false);
    }
    m_lightningFlash = 0.0f;
    m_lightningBolt.w = 0.0f;
    if (m_lightningAge < 0.0f)
    {
        return;
    }
    // In one to four strokes a tenth of a second or so apart
    // First it feels its way down, a step at a time
    m_lightningAge += dt;
    constexpr float kLeader = 0.32f;
    const int strokes = 1 + static_cast<int>(std::fmod(m_lightningSeed * 7.31f, 4.0f));
    float flash = 0.0f;
    float bolt = 0.0f;
    for (int i = 0; i < strokes; ++i)
    {
        const float at = kLeader + static_cast<float>(i) * 0.11f + std::fmod(m_lightningSeed * (3.7f + static_cast<float>(i)), 0.05f);
        const float since = m_lightningAge - at;
        if (since >= 0.0f)
        {
            const float strength = i == 0 ? 1.0f : 0.55f + 0.4f * std::fmod(m_lightningSeed * (1.9f + static_cast<float>(i)), 1.0f);
            flash += strength * std::exp(-since / 0.045f);
            bolt += strength * (0.8f * std::exp(-since / 0.045f) + 0.2f * std::exp(-since / 0.2f));
        }
    }
    const float struck = m_lightningAge - kLeader;
    flash += struck >= 0.0f ? 0.12f * std::exp(-struck / 0.35f) : 0.015f;
    const float bright = std::clamp(1.2f - m_lightningDistance / 6000.0f, 0.3f, 1.0f);
    // One soft light, not strokes of it
    m_lightningFlash = cv_calmFlashes.Get() ? (struck >= 0.0f ? 0.25f * bright * std::exp(-struck / 0.5f) : 0.0f) : flash * bright;
    const float shown = std::min(bolt, 1.5f) * std::clamp(1.4f - m_lightningDistance / 6000.0f, 0.3f, 1.0f);
    // By whole numbers how far down it has come, in hundredths, and the rest how bright it is, of two
    const float steps = std::floor(std::clamp(m_lightningAge / kLeader, 0.0f, 1.0f) * 16.0f) / 16.0f;
    m_lightningBolt.w = std::floor(steps * 100.0f) + std::min(shown * 0.5f, 0.99f);
    if (m_lightningAge > 1.6f)
    {
        m_lightningAge = -1.0f;
    }
}

} // namespace pred
