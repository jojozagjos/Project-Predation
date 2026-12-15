#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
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
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

namespace pred
{

extern CVar<float> cv_ambienceVolume;
// Every recording of a sound that is on disk.
//
// The folder is the registration. Assets/Audio/<name>/ holding any number of wav files means the
// game plays those and picks a different one each time; an empty folder, or no folder, means that
// sound is silent. Nothing has to be listed anywhere and nothing has to be rebuilt, which is the
// point: a sound can be replaced by somebody who does not build the game, and adding a second and
// third file is the whole of how a sound stops repeating.
//
// Trailing silence is trimmed, as it is for footsteps, because a downloaded pack usually carries
// some and it delays every sound after it in a queue by however long it is.
// `loopable`: made to go round and round without a seam -- its first second (the bang of starting) left off, and its end run into its
// start over the last part of a second -- for a sound kept going as long as something runs (an engine).
SoundVariants LoadSoundVariants(AudioEngine& audio, const char* name, bool loopable = false)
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
        // Sorted, so the order a machine happens to list a directory in cannot change which sound
        // is which between two runs on two machines.
        std::sort(files.begin(), files.end());
        for (const std::filesystem::path& path : files)
        {
            std::ifstream wav(path, std::ios::binary);
            if (!wav)
            {
                continue;
            }
            const std::string bytes((std::istreambuf_iterator<char>(wav)),
                                    std::istreambuf_iterator<char>());
            SoundData data;
            std::string error;
            if (!LoadWav(bytes.data(), bytes.size(), data, error))
            {
                PRED_LOG_WARN(Gameplay, "{}: {}", path.string(), error);
                continue;
            }
            TrimTrailingSilence(data);
            if (loopable)
            {
                const size_t skip = std::min(static_cast<size_t>(data.sampleRate), data.samples.size() / 4);
                const size_t fade = static_cast<size_t>(data.sampleRate * 6 / 10);
                if (data.samples.size() > skip + fade * 3)
                {
                    std::vector<float> kept(data.samples.begin() + static_cast<std::ptrdiff_t>(skip), data.samples.end());
                    const size_t n = kept.size() - fade;
                    for (size_t i = 0; i < fade; ++i)
                    {
                        const float t = static_cast<float>(i) / static_cast<float>(fade);
                        kept[i] = kept[i] * t + kept[n + i] * (1.0f - t);
                    }
                    kept.resize(n);
                    data.samples = std::move(kept);
                }
            }
            const SoundId id =
                audio.Add(std::string(loopable ? "loop/" : "recorded/") + name + "/" + path.filename().string(),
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
    // No file, no sound, and said so rather than quietly substituting something.
    //
    // This used to fall back to a recipe synthesised at startup, which meant a missing or misnamed
    // file was inaudible as a problem: the game made a noise, just not the one anybody had put
    // there. Silence and a line in the log is the honest version, and it is the one that tells
    // somebody replacing a sound that they have put it in the wrong place.
    PRED_LOG_WARN(Gameplay, "No wav files in Assets/Audio/{}; that sound will be silent", name);
    return variants;
}


bool PredationGame::OnInit(Application& app)
{
    m_app = &app;

    // The surface texture sets, for the maps to lay on as they are built.
    Surfaces::SetLibrary(&app.GetTextures());
    // ... and every one the last start used, begun reading side by side now, so building the maps below waits on them only
    // as far as it has to.
    Surfaces::PrefetchRemembered(Paths::UserDataDir() / "Cache" / "surfaces.txt");
    // (And a loading screen saying how far along it is, rather than an empty window, until the first frame.)
    app.ShowLoading("Loading", 0.05f);
    BuildTestMap(m_scene, app.GetMeshes(), &app.GetPhysics());
    // And the creature lab, far off to the east in the same world.
    BuildLabMap(m_scene, app.GetMeshes(), &app.GetPhysics(), &m_levelLights);
    app.ShowLoading("Loading the ship", 0.2f);
    // And the ship, off on its own, where everybody is between deployments.
    m_ship.Build(m_scene, app.GetMeshes(), app.GetPhysics(), &m_levelLights);
    app.ShowLoading("Loading the world", 0.4f);
    // And the generated facility between them, the default one until a host asks for another.
    m_facility.Build(SiteSpec::kDefaultSeed, m_scene, app.GetMeshes(), app.GetPhysics(), &m_levelLights);
    app.ShowLoading("Loading", 0.6f);


    m_propSphereMesh = app.GetMeshes().Upload(Primitives::Sphere(kPropRadius, 20, 14), "prop_sphere");
    m_propBoxMesh = app.GetMeshes().Upload(Primitives::Box(glm::vec3(kPropSize)), "prop_box");

    PlayerConfig config;
    config.LoadFromFile(PlayerConfigPath());
    if (!m_player.Init(app.GetPhysics(), config, m_spawnPoint))
    {
        PRED_LOG_ERROR(Gameplay, "Player controller failed to initialize");
        return false;
    }
    // The water to swim in (kept up to date as sites come and go: UpdateWater), for this body and the host's of everybody else's.
    m_player.SetWater(&m_swimWater);
    m_host.SetWater(&m_swimWater);
    // And the ladders of whatever site is built, the list kept in place by the site as it comes and goes.
    m_player.SetLadders(&m_ladders);
    m_host.SetLadders(&m_ladders);

    // The pool of bullet holes, made once and moved about thereafter.
    //
    // Creating an entity per round would grow the scene without limit across a match and put a mesh
    // upload on the frame a trigger is pulled. A fixed ring costs its whole size up front, never
    // allocates again, and the oldest hole quietly becomes the newest.
    {
        // Each slot has a mesh of its own, because a hole that wraps what it landed on is a
        // different shape on every surface. They start as the flat crater, which is also what any
        // of them is before it is first used.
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
                // Hidden until it is used, and never a shadow caster: a decal lying on a wall would
                // otherwise shadow the wall it is lying on.
                renderer->visible = false;
                renderer->castsShadow = false;
            }
            m_bulletHoles.push_back(hole);
        }
    }

    // (Its textures before it is built: the suit is made from them.)
    m_body.SetTextureLibrary(app.GetTextures());
    m_body.Build(m_scene, app.GetMeshes(), m_player.Config());

    app.ShowLoading("Loading sounds", 0.7f);
    // Every sound the game makes, from a file on disk. Nothing is generated at run time any more.
    //
    // They used to be built from recipes in sounds.json at startup, which was the right call while
    // there was nobody to record anything and the wrong one to keep: a recipe cannot be opened in
    // an editor, sent to anybody, or replaced without learning what `bite` means. Every sound is now
    // a wav in Assets/Audio/<name>/, and replacing one is dropping a file on top of another file --
    // no build, no JSON, no restart beyond the next run.
    //
    // The recipes and the synthesiser are still in the engine, reached only by the `sound_bake`
    // console command that produced these files. That is where a generated sound belongs: in the
    // thing that makes the placeholder, not in the thing that ships.
    {
        AudioEngine& audio = app.GetAudio();
        // Every folder in Assets/Audio holding wavs is a sound, named by where it is: Creature/growl is
        // Assets/Audio/Creature/growl/. A new sound is a new folder and nothing else. The footsteps are
        // their own thing, listed in footsteps.json by surface.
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
        // The engines running -- the shuttle's in flight, the ship's coming down and going up -- as a loop: the engine's recording
        // made to go round without a seam (UpdateEngineSounds), not the same roar started again and again.
        m_soundBank["World/engine_loop"] = LoadSoundVariants(audio, "World/shuttle_launch", true);
        // And the handful reached for every frame, by name once here rather than looked up each time.
        m_sounds.gunshot = Sounds("Weapons/shot");
        m_sounds.dryFire = Sounds("Weapons/dry_fire");
        m_sounds.reloadOut = Sounds("Weapons/mag_out");
        m_sounds.reloadIn = Sounds("Weapons/mag_in");
        m_sounds.step = Sounds("Player/step");
        m_sounds.land = Sounds("Player/land");
        m_sounds.door = Sounds("World/door");
        m_sounds.locker = Sounds("World/locker");
        m_sounds.pickup = Sounds("World/pickup");
        m_sounds.drop = Sounds("World/drop");
        m_sounds.hurt = Sounds("Player/hurt");
        m_sounds.death = Sounds("Player/death");
    }

    LoadFootsteps(app.GetAudio());

    app.ShowLoading("Loading equipment", 0.85f);
    m_items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json");
    // Weapons load before the icons, because a weapon item draws its icon from the weapon's own
    // model and would otherwise fall back to the placeholder block.
    m_weaponData.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json");
    ApplyWeaponClipTimings();
    // The devices' screens first: their icons show them.
    BuildDeviceFaces();
    m_itemIcons.Build(m_items, app.GetMeshes(), app.GetRenderer(), &m_weaponData, &app.GetTextures());
    m_world.SetTextures(app.GetTextures());
    m_world.Build(m_scene, app.GetMeshes(), app.GetPhysics(), m_interactions, m_items, &m_weaponData);
    // A game starts aboard.
    m_spawnPoint = m_ship.Spawn(0);
    m_spawnYaw = m_ship.SpawnYaw();
    // The ship's deployment console, standing in the testing area until there is a ship -- before the walkable surface is
    // worked out, which has to go round it -- and what sites are called and what the intercom says.
    BuildShipControls();
    BuildStands();
    RegisterSeats(0);
    RegisterShuttleDoors(0);
    LoadBriefing();
    // Somebody joining is made where they belong now: aboard, at the site, or at the spawn.
    m_host.SetSpawnFor([this](uint8_t player) { return ArrivalFor(player); });
    LoadMissionData();
    LoadUniverseData();
    m_planets.Init(app.GetShaders());
    m_sprites.Init(app.GetShaders());
    m_water.Init(app.GetShaders());
    // What is blended over the picture, drawn in the order it is given: the water, then the weather over it.
    bgfx::setViewMode(Renderer::kViewTranslucent, bgfx::ViewMode::Sequential);
    // The light's shadows -- the sun's, the torch's, a roof keeping the sky out -- are not settings: an older settings file
    // that turned one off (the old Low preset did) has it on again.
    cv_sunShadows.Set(true);
    cv_skyShadows.Set(true);
    cv_spotShadows.Set(true);
    // And anything saved from before the map was made bigger comes up to the shortest the settings offer: 24 m of shadow
    // in a level you can see a hundred metres across reads as shadows simply not working.
    if (cv_shadowDistance.Get() < 40.0f)
    {
        cv_shadowDistance.Set(40.0f);
    }
    LoadCinematics();
    app.GetPhysics().OptimizeBroadPhase();
    // The walkable surface the creature moves over, worked out from the level's solid geometry.
    // Once, here: the level does not change shape, and building it takes a noticeable fraction of
    // a second.
    BuildNavigation();

    // Checked once the whole level exists, so a piece placed on top of another is caught here
    // rather than by walking into it. 10 mm is below anything anyone would notice.
    ReportMapOverlaps(0.01f);

    // Editing player.json on disk applies immediately, without a rebuild or a restart.
    app.GetFileWatcher().Watch(PlayerConfigPath(),
                               [this](const std::filesystem::path&) { ReloadPlayerConfig(); });
    // And creatures.json: what every creature's mind shares, tuned while watching one.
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

    // Yaw 0 looks down -Z, which is where the test map is from the spawn point.
    m_lookYaw = 0.0f;
    m_lookPitch = 0.0f;
    m_camera.position = {0.0f, 3.2f, 22.0f};

    m_editor.Init(app);

    RegisterCommands();
    RegisterNetCommands();
    RegisterCreatureCommands();
    RegisterDroneCommands();
    RegisterMissionCommands();
    RegisterCinematicCommands();
    RegisterShipCommands();
    RegisterLoadoutCommands();
    RegisterSuitLockerCommands();
    RegisterCampaignCommands();
    // The game opens at the menu, with the world already built behind it.
    std::snprintf(m_joinAddress, sizeof(m_joinAddress), "%s", cv_lastAddress.Get().c_str());
    std::snprintf(m_playerName, sizeof(m_playerName), "%s", cv_playerName.Get().c_str());
    m_joinPort = std::clamp(cv_lastPort.Get(), 1024, 65535);
    ReturnToTitle();
    UpdateMouseCapture();

    PRED_LOG_INFO(Gameplay,
                  "Controls: WASD move, Space jump, Ctrl or C crouch, Z prone, Shift sprint, Alt "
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
    // What this start read, for the next to begin reading at once (PrefetchRemembered).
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

// --- World replication -------------------------------------------------------------------------
//
// One rule decides every question here: the host owns the world. A client that opens a door has
// asked to open it, and what it draws is what the host sends back. Offline the local player is the
// host, so single player and hosting are the same code with nobody to send to.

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
            // Locked: only a keycard in the hand, swiped at it, opens it (StartItemUse).
            if (const WorldObjects::Door* locked = m_world.GetDoor(index); locked != nullptr && locked->locked)
            {
                ShareSound("World/door_locked", locked->hinge + glm::vec3(0.0f, 1.0f, 0.0f), 0.8f);
            }
            return false;
        }
        // Heard by whoever did it, which is where every interaction sound in this function was
        // missing from.
        //
        // The sounds existed and were only ever played from the network event handlers -- the code
        // that runs on a machine being *told* something happened. The machine that actually did it
        // never runs those, so the player opening a door heard nothing, and in a solo game, where
        // there are no events at all, nothing made any sound ever. A client is not double-served
        // either: it sends a request and returns without performing, so it only hears the event.
        if (const WorldObjects::Door* opened = m_world.GetDoor(index); opened != nullptr)
        {
            PlaySound(m_sounds.door.Pick(), opened->hinge, 0.8f);
            MakeNoise(NoiseKind::Door, opened->hinge, NoiseReach::kDoor, player);
        }
        if (m_sessionMode == SessionMode::Host)
        {
            const WorldObjects::Door* door = m_world.GetDoor(index);
            WorldEventMessage event;
            event.kind = WorldEventKind::DoorMoved;
            event.index = static_cast<uint16_t>(index);
            // (Opening: on its way, or an airlock's waiting for its air to cycle.)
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
        // Only the player who asked gets it in their bag. Everyone else just sees it disappear,
        // which is all there is to see from outside.
        // Taken before the pickup is consumed, because consuming it destroys the entity this reads.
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
            // The magazine comes with it, so a rifle dropped with three rounds left is picked up
            // with three rather than refilled by the act of taking it.
            stored = m_inventory.Add(m_items, pickup->item, pickup->count, pickup->rounds,
                                     pickup->reserve);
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
                // Remembered, so the same client cannot later put down more than it took.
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
            // Partial pickup: leave the remainder on the floor rather than silently eating it.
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
        // One interaction, both directions: get in if it is empty, get out if you are the one in it.
        //
        // It used to be "get in" only. Leaving was a local call that told nobody, so everybody else
        // kept the locker shut and occupied for the rest of the match, and the player who had been
        // inside it could never be seen to come out. Making it a toggle means the same message, the
        // same path and the same broadcast carry both halves.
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
        // (Not one standing in the water up to a hiding face: nobody hides holding their breath, and from a swim it went wrong.)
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
        // A locker door is a door. Getting in where it can hear is how to be found in there -- but eased shut, low, it carries a
        // good deal less far than one pulled to standing.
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
                m_host.PinPlayer(player, false, spot->exitPosition, spot->insideYaw);
            }
        }
        else if (player == LocalPlayerId())
        {
            EnterHidingSpot(index);
            spot->occupant = player;
        }
        else
        {
            // Somebody else got in. The door swings and the locker is taken -- and, on the host, their
            // body is pinned inside it, because the host is what decides where they are. Without that
            // the host went on walking them about outside a locker everybody could see was shut, and
            // their own machine was pulled back out of it a moment later.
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
        if (player == LocalPlayerId())
        {
            TakeAmmunition(index);
        }
        else if (!m_world.DrawFromAmmoCrate(index, m_interactions))
        {
            return false;
        }
        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::AmmoTaken;
            event.index = static_cast<uint16_t>(index);
            event.player = player;
            m_host.Broadcast(event);
        }
        return true;
    }

    case InteractionKind::Terminal:
    case InteractionKind::Breaker:
    case InteractionKind::Launch:
    case InteractionKind::Deploy:
        return PerformMissionInteraction(kind, index, player);

    // A seat in a shuttle: sitting down in it, or getting up (PredationGameSeats.cpp).
    case InteractionKind::Seat:
        return PerformSeatInteraction(index, player);

    // A deposit out on the site: a sample taken out of it (PredationGameResources.cpp).
    case InteractionKind::Deposit:
        return PerformDepositInteraction(index, player);

    case InteractionKind::Lift:
        return PerformLiftInteraction(index, player);

    // A shuttle's back door (PredationGameShuttle.cpp).
    case InteractionKind::ShuttleDoor:
        return PerformShuttleDoorInteraction(index, player);

    case InteractionKind::Generic:
    default:
        return false;
    }
}

// --- Damage ------------------------------------------------------------------------------------

void PredationGame::UpdateRespawns(float dt)
{
    // Death is a pause, not an end. Offline and as a host the clock is run here; a client is told
    // when it comes back, because whether it is alive is not its own decision to make.
    if (m_sessionMode == SessionMode::Client)
    {
        // Only the countdown on the screen. The host still says when.
        m_respawnTimer = std::max(m_respawnTimer - dt, 0.0f);
        return;
    }

    // Every death comes back, whatever caused it. A fall kills inside the player's own controller
    // rather than through KillPlayer, so it started no clock: somebody who fell to their death lay
    // there until they found the developer key, and a guest who did the same lay there for good.
    // So any body that is dead with no clock running is given one here, the same way as any other
    // death, and everybody is told.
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

    // A client does not decide when it comes back, and this ran everywhere.
    //
    // Both ends counted the same seconds and each revived the player it owned, which agrees only
    // while both ends agree that the player died in the first place. A client that killed itself
    // locally, on fall damage from a climb the host had not run the same way, then revived itself
    // too: alive and playing on its own screen and lying on the floor for good on everybody else's.
    // Dying and coming back are the host's to say, like everything else about the world.
    if (m_sessionMode != SessionMode::Client && !m_player.State().alive && m_respawnTimer > 0.0f)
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
    // Dead, you watch a teammate through their own eyes. A free camera is deliberately not offered:
    // it would show you where the creature is, which is the one thing being dead should not tell
    // you. Cycling is by the interact key, because there is nothing else to press.
    if (m_player.State().alive)
    {
        m_spectating = -1;
        m_spectateEyeHeight = 0.0f;
        return;
    }
    // Driving a drone, there is its camera instead.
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

    // Asked to watch somebody else, which is the only control a dead player has.
    if (m_spectateNext && m_spectating >= 0)
    {
        // The next living player after the one being watched, wrapping. Everybody is on the same
        // roster in the same order, so "next" means the same thing on every machine.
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

// --- The front end ---------------------------------------------------------------------------
//
// The world is built and simulating behind the menu rather than being loaded when you press a
// button, so the menu has a moving backdrop and starting a game is instant. That also means there
// is only ever one world, which is what keeps hosting, joining and leaving from needing their own
// loading paths.

void PredationGame::ResetWorld()
{
    // Everything that can be used up is put back. Starting a game has to start a game: doors shut,
    // lockers empty, crates full, and every item back on the bench, including the ones somebody
    // walked off with last time.
    RemoveAllDrones();
    m_deadForGood = false;
    m_wipeTimer = 0.0f;
    ClearOutpostInteriors(); // (made again as they were, one after another: UpdateShipGround)
    RebuildWorldObjects();
    ResetMission();
    ClearFlares();
    m_torchCharge = 1.0f;

    m_inventory.Clear();
    m_weapon = WeaponState{};
    m_heldItem = kInvalidItem;
    m_body.ClearHeldItem(m_scene);
    m_hidingSpot = -1;
    m_tracers.clear();
    ClearBulletHoles();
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
    const float air = glm::smoothstep(0.015f, 0.3f, body.air);
    // Gathering as a spell of it comes on and breaking up as it eases: between the fair-weather sky and its own.
    // (Gathered before anything falls from it: drizzle out of a clear sky does not happen -- by a tenth of its strength the
    // sky is its own.)
    const float gathered = kind == Weather::Kind::None ? 1.0f : glm::smoothstep(0.0f, 0.1f, amount);
    const float usual = body.weather == "fog" ? 0.35f : 0.0f;
    environment.cloudCover = glm::mix(fair, cover, gathered) * air;
    environment.cloudDark = glm::mix(usual, dark, gathered);
    // The same cloud as a deck of it in the sky, in three dimensions (drawn by the post pass): fair-weather billows
    // high, a low grey lid in fog, a thick grey one in rain or snow, a towering dark one in a storm, ash's heavy and
    // brown -- and most of the sky's own painted clouds given over to it.
    {
        const bool storm = body.weather == "storm" || body.weather == "ash_storm";
        const bool lid = body.weather == "fog";
        environment.deckCover = environment.cloudCover;
        environment.deckBase = lid ? 260.0f : kind == Weather::Kind::Rain || kind == Weather::Kind::Snow ? 650.0f : storm ? 520.0f : 1150.0f;
        environment.deckTop = environment.deckBase + (storm ? 2600.0f : lid ? 700.0f : kind != Weather::Kind::None ? 1500.0f : 800.0f);
        environment.deckDensity = (storm ? 0.012f : kind != Weather::Kind::None ? 0.009f : 0.006f) * glm::mix(1.0f, 1.3f, environment.cloudDark);
        // (The sky's own painted cloud gone altogether: the deck is the only cloud -- you, 2026-11-15.)
        environment.cloudCover = 0.0f;
    }
    return gathered;
}

void PredationGame::GoToMap(MapChoice map)
{
    float yaw = 0.0f;
    std::string arrived;
    switch (map)
    {
    case MapChoice::TestMap:
        if (ModelYard::Places().empty())
        {
            ModelYard::Build(m_scene, m_app->GetMeshes(), &m_app->GetPhysics(), &m_app->GetTextures(), m_items, m_weaponData);
        }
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
        // The ship is over its planet now, and its shuttle has gone down.
        m_shipOrbiting = m_facility.Seed();
        m_shipReady = false;
        if (m_campaignOpen && IsAuthority() && m_campaign.body >= 0 && !m_campaign.travel.underway)
        {
            m_campaign.region = m_campaign.travel.region;
            m_campaign.Learn(m_campaign.system, m_campaign.body, CampaignState::kKnownVisited);
            CampaignChanged();
        }
        // A deployment that is over is not gone back to: the site is put back as it was, its data on its terminal.
        if (m_mission.stage == MissionState::Stage::Over && IsAuthority() && m_screen == Screen::Playing)
        {
            ChangeFacility(m_facility.Seed());
        }
        // In the shuttle on the pad, facing its ramp: where the insertion hands everybody control.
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
    m_map = map;
    m_spawnYaw = yaw;
    if (m_screen != Screen::Playing)
    {
        // From the menu: a game of your own, there.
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
    // Everybody goes, and the creatures start again from wherever creatures come from there -- once there
    // is a way about the place they have gone to: the navigation is only ever of where the players are.
    if (map == MapChoice::Ship)
    {
        RemoveAllDrones();
        ClearOrders();
        if (m_campaignOpen)
        {
            // Back aboard from an expedition: over the same place, the shuttle ready to go down again; and a moment worth
            // saving at.
            m_campaign.region = -1;
            ChooseLandingRegion(m_campaign.travel.region);
            SaveCampaign(true, "back aboard");
        }
    }
    SpawnCreatures();
    RespawnLocalPlayer(m_spawnPoint);
    RequestNavRebuild();
    m_lookYaw = yaw;
    m_player.State().yaw = m_lookYaw;
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            // At the site, each in their own place in the shuttle; aboard, each in their own place in the briefing room.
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
    // Going in is shown, when it is gone into in the shuttle (go_to_site): out of the heat high over the site, down onto the
    // pad, its ramp down. Gone to any other way (the developer's facility, a game begun there) it is simply there.
    const bool flying = m_arriveFlying;
    m_arriveFlying = false;
    if (map == MapChoice::Facility && flying && HasCinematic("surface_insertion"))
    {
        PlayCinematic("surface_insertion");
    }
}

void PredationGame::ChangeFacility(uint16_t seed)
{
    if (seed == 0)
    {
        seed = 1;
    }
    // (Whatever was waiting to be made is not, now this one is.)
    m_siteToBuild = 0;
    m_siteBuildIn = 0;
    m_facility.SetLook(SiteLookHere());
    m_climateAmount = m_facility.GetLook().weatherAmount;
    m_lastWadable = glm::vec3(0.0f);
    m_weatherHeld = false;
    // (An outpost's buildings first: their doors and lamps, last of all, go before the site's are made again.)
    ClearOutpostInteriors();
    const auto started = std::chrono::steady_clock::now();
    m_facility.Build(seed, m_scene, m_app->GetMeshes(), m_app->GetPhysics(), &m_levelLights);
    const auto built = std::chrono::steady_clock::now();
    // Its doors, lockers, crates and items went with it; everything that can be used up comes back with
    // the new one, in the same order on every machine. What people are carrying they keep.
    RebuildWorldObjects();
    // Everybody told of the site before its mission starts: the mission's kit (the shuttle's tools, a survey's markers...) is put
    // out as it starts, and a client building the site after being told of it cleared what it had been given -- the kit only the
    // host's (you, 2026-11-29; FIX 758).
    if (m_sessionMode == SessionMode::Host)
    {
        SendSiteChoices(); // (what it was made as, before which it is: the same site everywhere)
        WorldEventMessage event;
        event.kind = WorldEventKind::FacilityChanged;
        event.item = seed;
        event.amount = ComplicationBudget();
        m_host.Broadcast(event);
    }
    ResetMission();
    ClearBulletHoles();
    ClearFlares();
    ClearCorpses();
    ++m_siteEpoch;
    RequestNavRebuild();
    PRED_LOG_INFO(Gameplay, "Site {} made in {:.0f} ms ({:.0f} of it the site itself)", seed,
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(),
                  std::chrono::duration<double, std::milli>(built - started).count());
}

void PredationGame::RebuildWorldObjects()
{
    m_hidingSpot = -1;
    m_world.Clear(m_scene, m_app->GetPhysics(), m_interactions);
    m_world.Build(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, &m_weaponData);
    m_world.AddFacility(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, m_ship.Placements());
    m_facilityDoorsFirst = m_world.Doors().size(); // (the site's own doors from here on: its lockouts' among them)
    m_world.AddFacility(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, m_facility.Placements());
}

void PredationGame::BuildShipControls()
{
    // (Every entity they make written down as it is made: Scene::Record.)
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
    const bool aboard = ShipMap::Aboard(m_player.State().position);
    ClearShipControls();
    m_ship.SetKind(m_scene, m_app->GetMeshes(), kind->id);
    BuildShipControls();
    RebuildWorldObjects();
    BuildLifts();
    m_spawnPoint = m_ship.Spawn(0);
    m_spawnYaw = m_ship.SpawnYaw();
    if (aboard)
    {
        m_player.Teleport(m_ship.Spawn(LocalPlayerId()));
        m_lookYaw = m_ship.SpawnYaw();
        m_player.State().yaw = m_lookYaw;
    }
    else if (m_map == MapChoice::Ship && ShipLanded())
    {
        // Bought at a yard, standing out on the pad: anybody where the new one now stands is out by her way in instead.
        const glm::vec3 local = m_player.State().position - ShipSpec::kOrigin;
        if (local.x > ShipSpec::kLargestShip.x && local.x < ShipSpec::kLargestShip.z && local.z > ShipSpec::kLargestShip.y && local.z < ShipSpec::kLargestShip.w)
        {
            float yaw = 0.0f;
            m_player.Teleport(ShipArrival(LocalPlayerId(), yaw));
            m_lookYaw = yaw;
            m_player.State().yaw = yaw;
        }
    }
    RequestNavRebuild();
    PRED_LOG_INFO(Gameplay, "The ship is now the {} ({})", kind->registered, kind->id);
}

void PredationGame::EnterWorld()
{
    PRED_LOG_INFO(Gameplay, "Entering the world");
    // A new game starts aboard, whatever the last one was doing -- unless it is going somewhere in particular.
    if (!m_enteringMap)
    {
        m_map = MapChoice::Ship;
        // A campaign with the ship standing at an outpost starts outside it, on the bay's floor by its stair -- the station
        // there to stand on first (ShipArrival).
        if (ShipLanded())
        {
            UpdateShipGround();
        }
        m_spawnPoint = ShipArrival(LocalPlayerId(), m_spawnYaw);
    }
    // A new game starts from the beginning. The world has been simulating behind the menu, and
    // whatever was done to it last time is still done.
    ResetWorld();
    m_lookYaw = m_spawnYaw;
    m_lookPitch = 0.0f;
    m_player.State().yaw = m_lookYaw;
    // Out in space -- unless this game begins by going down to a site, when the ship is over its planet.
    m_shipOrbiting = m_map == MapChoice::Facility ? m_facility.Seed() : 0;
    m_shipReady = false;
    m_cineGoTo.reset();
    ClearOrders();
    m_screen = Screen::Playing;
    // A campaign carries on from where the ship is: over a body, looked at and somewhere chosen to go down.
    if (m_campaignOpen && IsAuthority() && !m_campaign.travel.underway && m_campaign.body >= 0)
    {
        ArriveAtBody();
    }
    m_paused = false;
    m_titleStatus.clear();
    SetCameraMode(CameraMode::FirstPerson);
    m_wantMouseCaptured = true;
    // Made after the players are placed, so it can be put somewhere far from them. Only by
    // whoever runs the game; a client is shown the host's.
    SpawnCreatures();
}



// The key an action is on, as the player has it bound, for putting in a sentence.
//
// Text that names a key has to name the one the player actually pressed. "[F] Open" after
// somebody has moved Interact to E is a prompt that is wrong about the one thing it is for, and
// every one of these was written with the shipped binding typed into it.
std::string KeyFor(const Input& input, const char* action)
{
    const auto found = input.Bindings().find(action);
    if (found == input.Bindings().end() || found->second.empty())
    {
        return "unbound";
    }
    return Input::BindingName(found->second.front());
}

// --- Finding games ------------------------------------------------------------------------------
//
// Two ways a game can be reachable, and the player is asked about neither of them.
//
// What used to be here was four pages of questions: over the internet or by address, and if by
// address then which address, and what port, and had the router agreed to forward it. All of that
// is true and none of it is the player's problem. A game over the internet is joined by the code its
// host gives out; a game on your own network announces itself and is simply in the list, joined by
// clicking the row. There is no public list: a campaign is played among friends.




// --- Multiplayer -----------------------------------------------------------------------------
//
// The host runs the real simulation for everyone. A client predicts its own movement from local
// input and interpolates everybody else. Nothing a client sends is written into the world: the host
// runs the same movement code against its own physics and what comes out is what happened.

// How loud a step is for the stance it is taken in.
//
// Crouching is quieter and crawling quieter still, which is what anybody expects and what makes
// moving carefully worth doing. It matters more than it sounds: this is the first piece of the
// thing that will eventually decide whether the creature heard you, and putting the numbers in one
// place now means the hunt reads the same value the player hears.

void PredationGame::UpdateMantleStow()
{
    // Climbing takes both hands, so whatever was in them is put away for the duration and taken
    // back out at the top.
    //
    // Done through the selected slot rather than by hiding the model, so it is the same put-away
    // and the same bring-up as any other swap: the weapon goes down, the arms are free for the
    // climb, and it comes back up afterwards. Hiding it instead would have left the simulation
    // thinking a rifle was in hands that were holding a ledge.
    // The hands stay empty until they are off the ledge, not until the climb ends.
    //
    // The arms go on fading out of the climb for a moment after the body arrives at the top, which
    // is them letting go. Putting a weapon back in them during that fade means the hand is being
    // asked to be on a ledge and on a handguard at once: what came out was the weapon appearing in
    // mid air and the hands snapping across to it. It is a fifth of a second of waiting.
    // (Swimming does not: what is in your hands is held on, and used, in the water.)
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
    // Standing, whatever you were doing when you died.
    //
    // The controller already comes back standing, and it was put straight back down again: crouch
    // and prone are toggles, the toggle still held whatever it held when the player was killed, and
    // the very next tick of input asked for it. So dying prone meant coming back to life lying on
    // the floor of the spawn room, which is not a thing anybody chose.
    m_crouchToggleState = false;
    m_proneToggleState = false;
    m_forceCrouch = false;
    m_forceProne = false;
    m_sprintToggleState = false;
    // And upright rather than in a heap. The body is a ragdoll from the moment it is killed, and
    // its bones stay wherever they fell until something puts them back: coming back to life without
    // clearing it gave the new body its corpse's arms and legs for the first few frames, which is
    // where the legs over the head came from.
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
        for (const Entity entity : m_corpses.front().parts)
        {
            m_scene.Destroy(entity);
        }
        for (const Entity mark : m_corpses.front().marks)
        {
            m_scene.Destroy(mark);
        }
        m_corpses.erase(m_corpses.begin());
    }
    Corpse corpse;
    corpse.player = player;
    corpse.parts = body.LeaveCorpse(m_scene, corpse.at);
    corpse.id = m_nextCorpseId++;
    for (const Entity part : corpse.parts)
    {
        const Transform* where = m_scene.GetTransform(part);
        const MeshRenderer* renderer = m_scene.GetMeshRenderer(part);
        corpse.offsets.push_back(where != nullptr ? where->position - corpse.at : glm::vec3(0.0f));
        corpse.turns.push_back(where != nullptr ? where->rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        corpse.sizes.push_back(where != nullptr ? where->scale : glm::vec3(1.0f));
        corpse.looks.push_back(renderer != nullptr ? renderer->material : Material{});
        corpse.flesh.push_back(1.0f);
        corpse.gone.push_back(false);
    }
    if (!corpse.parts.empty())
    {
        PRED_LOG_INFO(Gameplay, "Player {} left a body at {:.1f} {:.1f} {:.1f}", player, corpse.at.x, corpse.at.y, corpse.at.z);
        m_corpses.push_back(std::move(corpse));
    }
}

void PredationGame::ClearCorpses()
{
    for (const Corpse& corpse : m_corpses)
    {
        for (const Entity entity : corpse.parts)
        {
            m_scene.Destroy(entity);
        }
        for (const Entity mark : corpse.marks)
        {
            m_scene.Destroy(mark);
        }
    }
    m_corpses.clear();
}

void PredationGame::OnShutdown()
{
    // A navigation rebuild still going on its worker is building into a mesh this game owns, and logs when it is done:
    // let it finish before any of that goes. Quitting within a second or two of arriving somewhere -- while the site's
    // navigation was still being built -- crashed on the way out.
    if (m_navRebuild.valid())
    {
        m_navRebuild.wait();
    }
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
    ClearProps();
    // Here, while the scene still exists. Left to the destructor, they went after it: members are
    // destroyed in the reverse of the order they are declared, m_creatures is declared long before
    // m_scene, and each creature then took its pieces out of a scene that had already been freed.
    // Every run with a creature in it crashed on the way out.
    ClearCreatures();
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
        // Clicking back into the world re-captures. Clicking an ImGui window must not, or dragging
        // a slider would yank the pointer away mid-drag.
        //
        // Nor while paused. The pause menu is a small box in the middle of the screen, so most of
        // the window is not over it, and a click out there was reading as "back to the game": the
        // pointer vanished, the view started turning, and the menu was still up in front of it.
        // Leaving the pause menu is a thing you do on purpose, with Escape or with Resume.
        // Nor up close to a device or the ship's terminal: its switches and buttons are clicked with the pointer, which vanished
        // under the first click.
        if (!m_wantMouseCaptured && !m_paused && !m_app->IsConsoleOpen() &&
            !m_app->IsUiCapturingMouse() && !m_cineEditor.IsOpen() && !DeviceOpen())
        {
            m_wantMouseCaptured = true;
        }
        break;
    case SDL_EVENT_DROP_FILE:
        // Adding an asset, in one gesture.
        //
        // It used to mean finding the file in Explorer, copying its path, switching to the game,
        // opening the editor, pasting the path into a box and pressing a button. The window can
        // simply be handed the file. Dropped with the editor closed it opens the editor on it,
        // because somebody dragging a model at the title screen has said what they want clearly
        // enough.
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
    // Relative mode hides the cursor and feeds deltas, which is right for looking around and wrong
    // for everything else. The console suspends capture without discarding the player's intent, so
    // closing it hands the mouse straight back to the game.
    //
    // ImGui's hover state deliberately does not appear here. Under relative mode the OS cursor
    // stops moving, so ImGui's idea of the pointer freezes wherever it last was; if that happened
    // to be over a panel, testing it here would release capture, let the cursor reappear over the
    // same panel, and oscillate. Whether the UI is hovered only matters when deciding to re-capture
    // on a click, which is handled in OnEvent.
    // The menu is pointed at, so the pointer is never taken while it is up. Said here as well as
    // where the click is handled, because this is the one place capture is actually decided and a
    // rule that matters this much should not depend on every caller having remembered it.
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

void PredationGame::UpdateGrabbedView(float dt)
{
    // Held: your head is turned to the thing that has you -- you can still look away a little, and it
    // pulls you back -- and every struggle jerks the view.
    Creature* holder = m_player.State().alive ? CreatureHoldingMe() : nullptr;
    const bool held = holder != nullptr;
    if (held && !m_wasHeld)
    {
        m_grabFlash = 1.0f;
        m_heldFor = 0.0f;
    }
    m_wasHeld = held;
    m_grabFlash = std::max(m_grabFlash - dt * 1.6f, 0.0f);
    m_struggleKick = std::max(m_struggleKick - dt * 5.0f, 0.0f);
    const bool jump = m_app->GetInput().IsActionDown("jump") && !m_paused && !m_app->IsConsoleOpen();
    if (held && jump && !m_struggleJumpWasDown)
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
    // (Steadily: you, 2026-11-16 -- held, the view flipped back and forth. Carried, its eye is a hand's breadth from yours, often
    // straight over it, and the way to it swung right round with every jolt of the two of you. Now what is looked at is its eye eased
    // along, never nearer than a couple of metres out along the way to it; nearly overhead, the view is not turned round after it,
    // only tipped up; and a wobble of a degree or two is left alone.)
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
    // Sitting in the shuttle: looking round from the seat, a cinematic carrying it or not. (Seen from outside -- a developer's
    // third person or free camera -- the pointer turns that camera, as it does standing.)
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
    // (Nor while the camera eases back from a device up close: turned meanwhile, it jumped to wherever that came to as it got there.)
    if (!m_mouseCaptured || m_app->IsConsoleOpen() || CinematicHoldsPlayers() || DeviceOpen())
    {
        return;
    }

    const glm::vec2 delta = input.MouseDelta();
    if (m_discardNextMouseDelta)
    {
        // The first report after relative mode is enabled can carry the distance from wherever the
        // cursor happened to be, which snaps the view somewhere arbitrary.
        m_discardNextMouseDelta = false;
        return;
    }
    // Slower with the sights up, by as much as the player asked: a small correction at a distance is
    // a small movement of the hand, and at full sensitivity it overshoots.
    const float sighted = glm::mix(1.0f, std::clamp(cv_aimSensitivity.Get(), 0.1f, 2.0f), m_weapon.aim);
    const float sensitivity = glm::radians(cv_mouseSensitivity.Get()) * sighted;
    const float vertical = (cv_invertY.Get() ? delta.y : -delta.y) * sensitivity;
    const float limit = glm::radians(m_player.Config().maxPitchDegrees);
    // Lying down, the eye is a third of a metre off the floor and there is a body in the way.
    // Looking straight down from there puts the camera through the ground and shows the underside
    // of the level, so the downward half of the range is cut to what a neck could manage anyway.
    // (Not swimming, though the body lies along the water: nothing under the eye there, and diving straight down is looked down at.)
    const float downLimit = m_player.State().stance == PlayerStance::Prone && !m_player.State().swimming
                                ? glm::radians(m_player.Config().pronePitchDownDegrees)
                                : limit;

    // Holding the look button in third person orbits the camera instead of turning the character,
    // which is the only way to see the animation from the front.
    if (m_cameraMode == CameraMode::ThirdPerson && input.IsActionDown("orbit"))
    {
        m_orbitYaw += delta.x * sensitivity;
        m_orbitPitch = std::clamp(m_orbitPitch + vertical, -limit, limit);
        return;
    }

    m_lookYaw += delta.x * sensitivity;
    // (The lower limit soft: never pushed further down past it, and eased back up to it from below -- clamped, a view below it
    // (come down there out of prone, or as the stance changed for a moment crawling over a lip) was thrown up to it on the next
    // movement of the mouse: the camera snapping up, looking down crawling (you, 2026-12-07).)
    m_lookPitch = std::clamp(m_lookPitch + vertical, std::min(-downLimit, m_lookPitch), limit);
    if (m_lookPitch < -downLimit)
    {
        m_lookPitch += (-downLimit - m_lookPitch) * (1.0f - std::exp(-4.0f * dt));
    }
    // Shut in a locker there is only the door in front of you and the slits in it: the view goes a little
    // way either side and up and down, to look out along them, and no further. Turning round in there
    // to stare at the back of it was never something a body in a locker could do.
    // Not the free camera, which is not a body in a locker but somebody looking round the level.
    if (const WorldObjects::HidingSpot* spot = m_hidingSpot >= 0 && m_cameraMode != CameraMode::Fly ? m_world.GetHidingSpot(m_hidingSpot) : nullptr)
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
    // Where the player is pointing, plus whatever the weapon has kicked it by.
    //
    // The recoil was already here and it only moved the rounds: the barrel climbed and the camera
    // did not, so a burst walked off the target while the crosshair sat still. That is the wrong way
    // round -- what a player feels as recoil is the view moving, and the rounds following it is what
    // makes the crosshair keep telling the truth while it does.
    //
    // Added to the input rather than to the camera alone, so it reaches the three places that have
    // to agree: the view, the body everybody else sees, and the shot. A head that does not kick when
    // the weapon does looks like somebody else is firing.
    //
    // It is an offset that decays to nothing, so it never moves where the player is actually aiming.
    // Pulling down against it works the way it should: the mouse moves m_lookPitch, the recoil
    // recovers to zero on top of it, and the two do not fight.
    const glm::vec2 aimed = AimAngles();
    result.yaw = aimed.x;
    result.pitch = aimed.y;

    if (m_app->IsConsoleOpen() || m_screen != Screen::Playing || m_paused || CinematicHoldsPlayers() || m_mapOpen)
    {
        // Console open, paused, at the title, or held by a cinematic: keep looking where we are and stop everything else.
        //
        // The console case was here already. The paused one was not, and the pause screen is not a
        // screenshot of the game -- it is the game with a window over it, still running, still
        // reading the keyboard. So WASD walked the character around behind the menu while the player
        // was reading it, and anything else bound to a key did whatever it does. A pause that the
        // character walks through is not a pause.
        m_jumpLatch = false;
        m_crouchPressLatch = false;
        m_pronePressLatch = false;
        return result;
    }

    result.move.y = (input.IsActionDown("move_forward") ? 1.0f : 0.0f) -
                    (input.IsActionDown("move_back") ? 1.0f : 0.0f);
    result.move.x = (input.IsActionDown("move_right") ? 1.0f : 0.0f) -
                    (input.IsActionDown("move_left") ? 1.0f : 0.0f);
    // Console-driven movement, so animation can be inspected in a headless capture.
    result.move += m_debugMove;

    // The latch carries a press that landed between two fixed ticks.
    result.jump = m_jumpLatch;
    m_jumpLatch = false;

    result.sprint = cv_sprintToggle.Get() ? m_sprintToggleState : input.IsActionDown("sprint");
    result.jumpHeld = input.IsActionDown("jump");
    result.crouchDown = input.IsActionDown("crouch");

    // Toggles are applied here, in the tick, so a press can never fall between two of them.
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

    result.lean = (input.IsActionDown("lean_right") ? 1.0f : 0.0f) -
                  (input.IsActionDown("lean_left") ? 1.0f : 0.0f);

    if (m_forceLeanOn)
    {
        result.lean = m_forceLean;
    }

    // Debug override from the `stance` console command.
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

void PredationGame::SetCameraMode(CameraMode mode)
{
    // The free camera starts where you are, looking where you look, not wherever it was last left.
    if (mode == CameraMode::Fly && m_cameraMode != CameraMode::Fly && m_screen != Screen::Title)
    {
        m_camera.position = m_renderEye;
        m_camera.yaw = m_lookYaw;
        m_camera.pitch = m_lookPitch;
    }
    m_cameraMode = mode;
    // Orbit is an inspection tool, not a persistent state; entering third person starts behind the
    // character rather than wherever it was last left.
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





void PredationGame::TryInteract()
{
    const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
    if (m_hidingSpot >= 0)
    {
        // Leaving is the same interaction as entering, so it takes the same road: a client asks,
        // the host decides and tells everybody. Done as a local call it told nobody, and every
        // other machine kept the locker shut and occupied for the rest of the match.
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
    // A mission device: the camera up to it, to be worked by hand. Here only: nothing is asked of the host until a switch is thrown.
    if (focus.kind == InteractionKind::Device)
    {
        EnterDevice(static_cast<MissionProps::Device>(focus.payload));
        return;
    }
    // A survey point's flag, with no marker to plant there: nothing to ask the host.
    // (Only where none is planted yet: pressed to pack one up -- or stand one back up -- it said a marker was wanted: you, 2026-11-30; FIX 825.)
    const size_t markerAt = static_cast<size_t>(focus.payload / MissionRules::kMarkerControls);
    const bool planted = markerAt < m_mission.survey.size() && (m_mission.survey[markerAt].setup & MissionState::kPlanted) != 0u;
    if (focus.kind == InteractionKind::Terminal && m_missionPlan.kind == MissionPlan::Kind::Survey &&
        focus.payload % MissionRules::kMarkerControls == MissionRules::kMarkerStake && !planted && !Carries(LocalPlayerId(), m_markerItem))
    {
        return;
    }
    // The note stuck beside a locked terminal (FIX 824): read, here -- what it says, on the screen a while.
    if (focus.entity.IsValid() && focus.entity == m_missionProps.HintNote())
    {
        m_deviceNote = "A note stuck by the terminal: \"" + m_missionProps.HintText() + "\"";
        m_deviceNoteFor = 6.0f;
        m_hintRead = true;
        return;
    }
    // The loadout locker is everybody's own: its screen opens here, and only what is drawn from it is told to the host.
    if (focus.kind == InteractionKind::Loadout)
    {
        // (What comes out of it goes on a suit: nothing to hang it on in work clothes.)
        if (!SuitWorn(LocalPlayerId()))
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
    // The boarding door: opened (only on the ground) or shut, asked of the host. Shut with somebody in it, it waits until
    // they are clear (ShipMap::UpdateHatch).
    if (focus.kind == InteractionKind::Hatch)
    {
        if (m_campaignOpen)
        {
            AskCampaign(CampaignAction::Door, m_campaign.doorOpen ? 0 : 1);
            PlayNamed("UI/confirm", m_renderEye, 0.5f, 0.8f, false);
        }
        return;
    }
    // The helm: setting out on the course plotted, asked of the host.
    if (focus.kind == InteractionKind::Helm)
    {
        if (m_campaignOpen)
        {
            SetOut();
        }
        return;
    }
    // So is the navigation console, in a campaign: the map opens here, and what is chosen on it is asked of the host.
    if (focus.kind == InteractionKind::Deploy && focus.payload == 0 && m_campaignOpen)
    {
        // (Somebody else at it already: it opens here as well, watching what they do with it -- MapWatched.)
        m_mapOpen ? CloseSystemMap() : OpenSystemMap();
        return;
    }
    // A terminal with no power does nothing, and there is nothing to ask the host: it clicks, and the objective says
    // what to do about it.
    if (focus.kind == InteractionKind::Terminal && !(m_mission.powered && m_mission.supplied))
    {
        m_missionFoundNoPower = true;
        PlayNamed("World/terminal_dead", m_missionPlan.terminal, 0.7f);
        return;
    }

    // A client asks; it does not act. Everything in the world belongs to the host, so what happens
    // next arrives as an event and is applied the same way another player's interaction would be.
    if (m_sessionMode == SessionMode::Client)
    {
        // The one thing worth checking before asking: whether there is room. The host cannot know
        // what is in this player's bag, so if it hands over something that will not fit the item is
        // gone. Checking here costs nothing and is the same answer the offline path gives.
        if (focus.kind == InteractionKind::Pickup)
        {
            const WorldObjects::Pickup* pickup = m_world.GetPickup(focus.payload);
            if (pickup != nullptr && !m_inventory.CanAdd(m_items, pickup->item, 1))
            {
                m_app->GetConsole().Print(NoRoomFor(pickup->item));
                return;
            }
        }
        // And the same for a crate: asking when the weapon is already full spends the crate for nothing.
        if (focus.kind == InteractionKind::AmmoCrate && !CanTakeAmmunition())
        {
            m_app->GetConsole().Print(EquippedWeapon() == nullptr ? "Nothing to load"
                                                                  : "Already carrying full spare magazines");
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

    // What this one is carrying goes with it. For the weapon in hand that is the live state rather
    // than the slot's copy, which is only written back when something else comes out.
    const bool inHand = m_inventory.SelectedSlot() == m_ammoSlot && m_weapon.HasWeapon();
    const int rounds = inHand ? m_weapon.rounds : slot.rounds;
    const int reserve = inHand ? m_weapon.reserve : slot.reserve;

    const int removed = m_inventory.RemoveFromSlot(m_inventory.SelectedSlot(), 1);
    if (removed <= 0)
    {
        return;
    }
    if (inHand)
    {
        // The weapon has left the hand, so the state that was riding on it belongs to nothing now.
        m_weapon = WeaponState{};
        m_ammoSlot = Inventory::kNoSlot;
    }

    const PlayerView& view = m_player.View();
    const glm::vec3 origin = ClearDropPoint(view.eyePosition, view.eyePosition + view.Forward() * 0.6f);
    const glm::vec3 throwVelocity = view.Forward() * 2.5f;

    DropIntoWorld(slot.item, removed, rounds, reserve, origin, throwVelocity);
}

glm::vec3 PredationGame::ClearDropPoint(const glm::vec3& eye, const glm::vec3& wanted) const
{
    // Short of anything solid between the eye and where it was going to be: dropped facing a wall it was made on the
    // wall's far side, and anything could be put through one.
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

// Puts one thing on the floor, wherever it came from.
//
// A client asks to put it down and waits to be told. Dropping locally made an item nobody else had:
// it could not be picked up, the indices the two machines used stopped agreeing, and dropping the
// same thing twice made two of it.
void PredationGame::DropIntoWorld(ItemId item, int count, int rounds, int reserve,
                                  const glm::vec3& origin, const glm::vec3& velocity)
{
    if (m_sessionMode == SessionMode::Client)
    {
        DropMessage message;
        message.item = static_cast<uint16_t>(item);
        message.count = static_cast<uint8_t>(count);
        message.rounds = LoadToWire(rounds);
        message.reserve = LoadToWire(reserve);
        message.position = origin;
        message.velocity = velocity;
        m_client.SendDrop(message);
        return;
    }

    const int index =
        m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items,
                            item, count, origin, velocity, rounds, reserve);
    MakeNoise(NoiseKind::Item, origin, NoiseReach::kItem, -1);

    // Everyone else has to see it land, and it has to be there to pick up. The throw is sent too,
    // so it arcs on their screen rather than appearing on the floor.
    if (m_sessionMode == SessionMode::Host && index >= 0)
    {
        m_host.Broadcast(PickupSpawnedEvent(static_cast<uint8_t>(index), static_cast<uint16_t>(item),
                                            static_cast<uint8_t>(count), LoadToWire(rounds),
                                            LoadToWire(reserve), origin, velocity));
    }
}

// Everything you were carrying goes on the floor where you fell.
//
// Death is meant to matter, and the way it matters most in an extraction game is that what you were
// carrying stops being yours. Scattered rather than stacked, so a kill leaves a spread of things to
// pick through rather than one pile occupying a single point.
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
        // Whatever was in the hand carries its live magazine; the rest carry the slot's copy.
        const bool inHand = i == m_ammoSlot && m_weapon.HasWeapon();
        const int rounds = inHand ? m_weapon.rounds : slot.rounds;
        const int reserve = inHand ? m_weapon.reserve : slot.reserve;

        const float angle = glm::two_pi<float>() * static_cast<float>(i) /
                            static_cast<float>(std::max(m_inventory.SlotCount(), 1));
        const glm::vec3 scatter{std::cos(angle) * 1.2f, 1.4f, std::sin(angle) * 1.2f};
        DropIntoWorld(slot.item, slot.count, rounds, reserve, at, scatter);
    }

    m_inventory.Clear();
    m_weapon = WeaponState{};
    m_ammoSlot = Inventory::kNoSlot;
}

void PredationGame::EnterHidingSpot(int index)
{
    WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(index);
    // Taken by somebody else, no. Taken by us is how a client hears it: the host said yes, and the news
    // marks the locker occupied -- by us -- before it gets here. Refusing that as "occupied" was why a
    // client never really got into a locker: pinned in it by the host, but looking about freely.
    if (spot == nullptr || (spot->occupied && spot->occupant != LocalPlayerId()))
    {
        return;
    }

    spot->occupied = true;
    spot->occupant = LocalPlayerId();
    m_hidingSpot = index;
    // Attached, not teleported. A locker is barely wider than the player's capsule, so left to
    // simulate normally Jolt pushes them straight back out through the side of it.
    m_player.Attach(spot->insidePosition, spot->insideYaw);
    m_lookYaw = spot->insideYaw;
    // Eyes to the slits.
    m_lookPitch = 0.0f;
    // The door swings shut behind the player, which is most of what makes hiding feel like hiding.
    m_world.SetDoorOpen(spot->doorIndex, false, m_interactions);
    m_interactions.SetVerb(spot->entity, "Leave");
    m_app->GetConsole().Print("Hidden. Press " + KeyFor(m_app->GetInput(), "interact") + " to leave.");
}

void PredationGame::PressInteract()
{
    // Sitting, it is getting up (asked of the host: not while the shuttle flies).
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
        return;
    }
    // Up close to a device, it is stepping back from it.
    if (DeviceOpen())
    {
        LeaveDevice();
        return;
    }
    // Alive it opens doors; dead it is the only control there is, so it moves you to the next teammate. A
    // free camera is deliberately not offered: it would show a dead player where the creature is, which is
    // the one thing being dead should not tell them.
    if (m_player.State().alive)
    {
        TryInteract();
    }
    else if (!m_supportDrone.Active())
    {
        m_spectateNext = true;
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
    m_player.Detach(spot->exitPosition);
}

void PredationGame::OnFixedUpdate(double fixedDt)
{
    const auto dt = static_cast<float>(fixedDt);
    m_world.Update(m_scene, m_app->GetPhysics(), m_interactions, dt);
    // An airlock cycling (WorldObjects::SetDoorOpen): the air let out with a hiss and a mist through its vents over both doors, its
    // lights red; then, the air cycled, the latch going and the door swinging. Heard and seen by everybody, as each copy of the
    // airlock cycles the same.
    {
        const std::vector<WorldObjects::Door>& doors = m_world.Doors();
        m_airlockWas.resize(doors.size(), -1.0f);
        for (size_t i = 0; i < doors.size(); ++i)
        {
            const WorldObjects::Door& door = doors[i];
            if (door.partner < 0)
            {
                continue;
            }
            const float was = m_airlockWas[i];
            m_airlockWas[i] = door.openIn;
            const glm::vec3 top = (door.lampAt[0] + door.lampAt[1]) * 0.5f;
            if (was < 0.0f && door.openIn >= 0.0f)
            {
                PlayNamed("World/airlock_cycle", top, 0.8f, 1.0f, true);
            }
            if (door.openIn >= 0.0f && std::floor(door.openIn * 4.0f) != std::floor(std::max(was, 0.0f) * 4.0f))
            {
                for (const glm::vec3& lamp : door.lampAt)
                {
                    m_splashes.Emit(lamp + glm::vec3(0.0f, 0.1f, 0.0f), 0.35f, glm::vec3(0.85f, 0.88f, 0.9f));
                }
            }
            if (was >= 0.0f && door.openIn < 0.0f && door.target == door.openYaw)
            {
                PlayNamed("World/airlock_open", top, 0.9f, 1.0f, true);
            }
        }
    }

    PlayerInput input = BuildPlayerInput();
    // (And up close to a mission device, the body stands where it was while the hands work it.)
    if (m_screen == Screen::Title || DeviceOpen() || m_suitLockerOpen)
    {
        // The world keeps simulating behind the menu so the backdrop is alive and starting a game
        // is instant, but nothing the player does at the menu reaches the character.
        input = PlayerInput{};
        input.yaw = m_player.State().yaw;
        input.pitch = m_player.State().pitch;
    }
    m_lastInput = input;
    // Dead counts as restrained: a body on the floor does not fire, aim or reload.
    const bool restrained = m_hidingSpot >= 0 || m_mySeat >= 0 || m_cameraMode == CameraMode::Fly || !m_player.State().alive ||
                            HeldLocally();

    // The weapon runs before the movement, because aiming down the sights slows the player and the
    // controller needs that this tick rather than next.
    WeaponInput weaponInput;
    if (!restrained && !m_inventoryOpen && !LockerOpen() && !m_mapOpen && !DeviceOpen() && !CinematicHoldsPlayers())
    {
        Input& raw = m_app->GetInput();
        // Held, or pressed since the last tick: a click that goes down and up between two ticks
        // is still a shot.
        weaponInput.trigger = raw.IsActionDown("fire") || m_firePressLatch || m_debugTriggerTicks > 0;
        // And only where the sights would mean anything. Against a wall the body refuses to raise
        // them, so the simulation refuses too: otherwise the player would be walking at aiming
        // pace and shooting at aiming accuracy while looking at a weapon held at their hip.
        weaponInput.aim = (raw.IsActionDown("aim") || m_debugAim) && m_body.AimHasRoom();
        // The press itself is noticed in OnUpdate, once per frame, and held here. Asking "was it
        // pressed" from inside a fixed tick only works on the frames that have a tick in them, and
        // at a couple of hundred frames a second most do not: the key went down on a frame with no
        // tick, the frame after no longer counted it as pressed, and so three presses in four did
        // nothing at all.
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

    // A click, and nothing: the trigger pulled with no rounds in it and none to put in.
    if (weaponInput.trigger && !m_dryTriggerWas && EquippedWeapon() != nullptr && m_weapon.rounds <= 0 &&
        m_weapon.reserve <= 0 && !m_weapon.IsReloading())
    {
        PlayNamed("Weapons/dry_fire", MuzzlePosition(), 0.6f, 1.0f, false);
    }
    m_dryTriggerWas = weaponInput.trigger;

    // Whatever the weapon just kicked goes into the player's own aim, where it stays for them to
    // pull back down. Straight after the step, so the same tick that fires is the tick that moves.
    ApplyRecoilToView();

    // Single player, so this process is the authority. When there is a host, a client stops here and
    // sends m_shots instead; nothing above this line ever touches another player's health.
    ResolveShots();

    // The request is held for half a second rather than one tick, so pressing reload part way
    // through a shot still takes effect once the weapon can accept it.
    m_reloadLatch = m_weapon.IsReloading() ? 0 : std::max(m_reloadLatch - 1, 0);

    if (m_hidingSpot >= 0 || m_mySeat >= 0)
    {
        // Hidden: the player can still look around, and that is all. Crouching or going prone
        // inside a locker put the body through the floor of it, and there is nowhere to lean to.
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
    // Seated, the way the head is turned in the seat is the way this player looks -- sent with everything else, so the others see
    // the head go round (it stayed the way they faced as they sat: 2026-11-17, played together).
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
        // The free camera is an inspection tool, not a different game mode. The player keeps
        // simulating underneath it, standing still and holding its own facing, so the body stays
        // alive and stances can be examined from outside. Skipping the step entirely froze the
        // player and made every stance look identical. (Moved only by the console's move, to watch a walk or a crawl from outside.)
        input.move = m_debugMove;
        input.jump = false;
        input.yaw = m_player.State().yaw;
        input.pitch = m_player.State().pitch;
    }

    // The water to swim in, as the site has it now.
    UpdateWater();
    UpdateLockouts(static_cast<float>(fixedDt));
    UpdateAirlocks(static_cast<float>(fixedDt));
    // Wading: slower the deeper the water (or acid), about half pace by the knees. (Ice is walked on; lava is not walked in.)
    // The same in the water standing in a flooded building.
    using Liquid = SiteMap::Look::Liquid;
    const Liquid liquid = m_facility.GetLook().liquid;
    if (m_facility.Built() && m_facility.Contains(m_player.State().position))
    {
        const glm::vec3 at = m_player.State().position;
        float surface = 0.0f;
        bool flooded = false;
        const float water = m_facility.WaterAt(at, surface, &flooded);
        const float depth = flooded                                              ? surface - at.y
                            : liquid == Liquid::Water || liquid == Liquid::Acid ? std::min(water, surface - at.y)
                                                                                 : 0.0f;
        if (depth > 0.05f)
        {
            input.speedScale *= glm::mix(1.0f, 0.45f, glm::smoothstep(0.1f, 0.9f, depth));
        }
    }

    // The lifts first: whoever rides one is where its car is this tick.
    UpdateLifts(dt);

    // In a session the host and the client each own how the local player is stepped: the host runs
    // it directly and then everyone else, the client runs it inside prediction so that the first
    // guess and every replay of it go through exactly the same code.
    m_player.SetBodyHeading(m_body.BodyYaw());
    FitSuits();
    if (!StepSession(input, dt))
    {
        m_player.Step(input, dt);
    }
    // Nor further round an outpost than its ground goes (BuildOutpostGround): the land runs on past it, seen, not walked -- told
    // so as at a site, by the ship's comms (the limit to be reworked, with the walls round it). (The one bit of text of this kind
    // kept: you, 2026-12-07.)
    // (Never anybody being flown in or out -- sitting in the shuttle as it comes down, aboard the ship as it does: carried in from far
    // out, they were taken for walking past the edge, put back, and told so.)
    const bool carried = m_mySeat >= 0 || m_cine.Active();
    if (!carried && m_outpostGround.Built() && m_player.State().alive && m_outpostGround.Contains(m_player.State().position))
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
    // No further round a site than anybody may go (SiteTerrain::kRoam): the land goes on to the horizon, the shuttle's comms do
    // not -- turned back at the edge, and told so.
    if (!carried && m_facility.Built() && m_player.State().alive && m_facility.Contains(m_player.State().position))
    {
        const glm::vec3 at = m_player.State().position;
        const glm::vec3 kept = m_facility.WithinRoam(at);
        if (glm::distance(glm::vec2(at.x, at.z), glm::vec2(kept.x, kept.z)) > 1.0e-3f)
        {
            m_player.Teleport(kept);
            if (m_time - m_roamToldAt > 4.0)
            {
                m_roamToldAt = m_time;
                ShowCampaignNotice("Out of the shuttle's comms range. Turn back.");
            }
        }
        // Water is swum in (PlayerController::StepSwim). Acid no deeper than the waist: put back where it was last shallow
        // enough, and it burns through the suit for as long as it is waded in. Lava can be walked into, and burns as long as
        // anybody is in it (below). Frozen, it is ground like any other.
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
    // Burns, by whoever decides what hurts, for everybody from where they are: waded in acid, or in lava -- only in it, not
    // near it (by its heat a third of a metre over its level, the ground metres back from a gentle shore burnt), and fast:
    // a few seconds at the ankles, a moment deeper. Given out a few at a time, not a sliver every frame.
    if (IsAuthority() && m_facility.Built() && (liquid == Liquid::Acid || liquid == Liquid::Lava))
    {
        std::vector<std::pair<uint8_t, glm::vec3>> here;
        if (m_player.State().alive)
        {
            here.emplace_back(LocalPlayerId(), m_player.State().position);
        }
        if (m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : m_host.Remotes())
            {
                if (remote.id != LocalPlayerId() && remote.alive)
                {
                    here.emplace_back(remote.id, remote.position);
                }
            }
        }
        for (const auto& [id, at] : here)
        {
            if (!m_facility.Contains(at))
            {
                continue;
            }
            // (Over the feet: on a rock in it, nobody burns.)
            const float depth = std::min(m_facility.Terrain().WaterDepth(at.x, at.z), m_facility.Terrain().WaterSurface(at.x, at.z) - at.y);
            const bool burning = depth > (liquid == Liquid::Acid ? 0.05f : 0.02f);
            float& burn = m_liquidBurns[id];
            burn += burning ? dt * (liquid == Liquid::Acid ? 8.0f : 35.0f + 150.0f * std::min(depth, 1.0f)) : 0.0f;
            if (burn >= 4.0f)
            {
                ApplyPlayerDamage(id, burn, kNoKiller, glm::vec3(0.0f, -1.0f, 0.0f), liquid == Liquid::Lava ? "lava" : "acid");
                burn = 0.0f;
            }
        }
    }
    // The suit against the world, for everybody (PredationGameSuit.cpp).
    UpdateSuits(dt);
    // Dead, the same input drives the drone, and its owner tells everybody where it is.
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
    // A navigation rebuild finished on a worker thread goes in here, between ticks, before anything
    // plans a route this tick.
    FinishNavRebuild();
    {
        PRED_PROFILE_SCOPE("Fixed: creatures");
        // Not while a cinematic holds the world: nobody is in it to be hunted.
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

    // The toggles mirror the stance the body is actually in, every tick, not just when a change is
    // refused. They are a request, and the body is the answer; a request that has been answered is
    // spent. Anything else lets the two drift apart, and then the next press asks for the stance you
    // are already in and nothing happens.
    //
    // On a client this matters twice over. The host owns the stance, and reconciliation writes its
    // answer over the prediction: with the toggle left alone, a client could hold "standing" while
    // the host held "prone", stand up locally every tick and be pulled back down by the next
    // snapshot. Spamming the key was the quickest way to get there.
    // (While swimming, left as they are -- a swimmer's body is a short one, and read back as prone it would lie down on the
    // shore -- and let go of when out of the water: you come out of it on your feet.)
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
    // Paused alone (you, 2026-11-30: paused in a solo game, the lights, the sounds and the rest went on): the world held where it is --
    // its simulation, every sound of it, its clocks (the day, the lamps' flicker, the wind, the weather) -- until the game goes on.
    // (With others in it the world cannot stop for one of them.) FIX 800.
    {
        const bool held = m_paused && m_sessionMode == SessionMode::Offline && m_screen == Screen::Playing;
        if (held != m_worldHeld)
        {
            m_worldHeld = held;
            m_app->SetSimulationHeld(held);
            m_app->GetAudio().SetWorldHeld(held);
        }
    }
    m_time += dt;
    // Begun from the title's MULTIPLAYER: opened to others as soon as it is being played.
    if (m_openWhenPlaying && m_screen == Screen::Playing)
    {
        m_openWhenPlaying = false;
        OpenToMultiplayer();
    }
    // Made as soon as the ship is over it -- before anybody can launch for it, so the going down (and the cinematic of it) is
    // never held up while it is made. (On the host; everybody else is told: FacilityChanged.)
    if (IsAuthority() && m_campaignOpen && m_siteToBuild != 0 && m_shipReady && m_map == MapChoice::Ship && !m_cine.Active() &&
        Travel::SecondsToOver(m_campaign) <= 0.0f)
    {
        ChangeFacility(m_siteToBuild);
    }
    // The site waiting for the shuttle, made now it is on its way down (LaunchFromShip).
    if (m_siteBuildIn > 0 && --m_siteBuildIn == 0 && m_siteToBuild != 0)
    {
        ChangeFacility(m_siteToBuild);
    }
    UpdatePerfReport();

    Application& app = *m_app;
    Input& input = app.GetInput();
    Renderer& renderer = app.GetRenderer();
    const auto deltaSeconds = static_cast<float>(dt);
    // A frame that took long enough to be seen as a stutter, in the log with when it was, so it can be found.
    if (dt > 0.03 && (m_screen == Screen::Playing || m_screen == Screen::Title))
    {
        // With what took the time in it, the longest parts first.
        std::vector<FrameStats::Timing> parts = FrameStats::Instance().Timings();
        std::sort(parts.begin(), parts.end(), [](const FrameStats::Timing& a, const FrameStats::Timing& b) { return a.milliseconds > b.milliseconds; });
        std::string where;
        for (size_t i = 0; i < parts.size() && i < 3; ++i)
        {
            where += fmt::format("{}{} {:.0f}", i > 0 ? ", " : "", parts[i].name, parts[i].milliseconds);
        }
        PRED_LOG_INFO(Engine, "Long frame: {:.0f} ms{} [{}]", dt * 1000.0, m_cine.Active() ? " (in a cinematic)" : m_screen == Screen::Title ? " (title)" : "",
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
        // The ship the campaign has (bought at a yard), and every ladder to climb: the site's, then the ship's.
        ApplyShipKind(m_campaignOpen ? m_campaign.ship : std::string("promise"));
        m_ladders = m_facility.Ladders();
        m_ladders.insert(m_ladders.end(), m_ship.Ladders().begin(), m_ship.Ladders().end());
        UpdateTravel(deltaSeconds);
        // The shuttle bay's pressure and its doors, through cinematics too (the return fills it again); left sealed by neither a
        // cinematic nor a launch getting ready, it fills again by itself.
        m_ship.UpdateBay(m_scene, m_app->GetMeshes(), deltaSeconds, DoorwayBlocked(&ShipMap::InBayDoorway), !m_cine.Active() && !m_bayLaunching);
    }

    // --- Input that is sampled per frame, not per tick ------------------------------------------
    LapTimer laps;
    SampleLook(deltaSeconds);
    UpdateGrabbedView(deltaSeconds);

    // The editor drives its own camera and hides the world, so nothing below has to know it exists.
    //
    // The cursor stays free, because everything in an editor is done by pointing at it. Holding the
    // right button takes the mouse for as long as it is held and turns the camera, then hands it
    // straight back. Keeping the mouse locked the whole time, as this used to, made every panel
    // unreachable; releasing it without this made the camera impossible to turn.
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
        // WASD moves whenever the editor has the keyboard, held button or not: an editor where you
        // have to hold a mouse button to walk is one you cannot drive with one hand.
        //
        // Ctrl is left out of it. The fly camera takes Ctrl as "down", and in here Ctrl is the
        // modifier on undo and redo, so every Ctrl+Z sank the view. Q and E do up and down instead,
        // which is where an editor usually puts them, and Space still lifts.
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

        // The editor knows how big the model is and the game owns the camera, so framing is asked
        // for rather than done. A model that opens off screen looks exactly like one that failed to
        // load, and either way the first thing anyone does is go hunting for it.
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

        // Pointing at the viewport: grabbing a handle, dragging it, or selecting what is under it.
        // The game owns the camera and the pointer and the editor owns the model, so the ray is
        // built here and every question about it answered there. Not while the right button is
        // held, because that is looking around, and not over a panel, because that belongs to the
        // panel.
        if (!m_editorLooking && (!app.IsUiCapturingMouse() || m_editor.Dragging()))
        {
            const float width = static_cast<float>(std::max<int>(renderer.Width(), 1));
            const float height = static_cast<float>(std::max<int>(renderer.Height(), 1));
            const glm::vec2 pointer = input.MousePosition();

            // From the pointer through the near plane, in the same projection the frame was drawn
            // with. Working it out from the field of view rather than by unprojecting a matrix keeps
            // this readable, and the two agree because both start from the same cvar.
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
            // A press either grabs a handle or selects. Grabbing wins, because the handles sit on
            // top of the thing they move and a click on one is never a click on it.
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

        // Undo. Ctrl+Z and Ctrl+Y, because those are the two every editor uses and an editor that
        // does not have them is one nobody dares experiment in.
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

    // The cinematic editor has the pointer and the keys while it is open: the players are held meanwhile.
    UpdateCinematicEditor(deltaSeconds);

    // Nothing bound to a game key does anything at the menu. The menu is pointed at and typed into,
    // and a stray W while filling in an address must not make the character walk.
    //
    // Dead, what is still yours: the pause menu, the drone -- its hop is the jump key, its lamp the torch key --
    // and, without one, whose view to watch (interact). Everything else waits for a body.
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
        if (input.WasActionPressed("respawn"))
        {
            RespawnLocalPlayer(m_spawnPoint);
        }
#endif
    }

    // Nor does anything while dead. A body on the floor was still picking things up, opening doors,
    // getting into lockers, dropping its inventory and changing what it had in hand: none of the
    // actions asked whether the player was alive, because the camera moves to a teammate and it
    // looked as though nothing was being driven any more. Movement is already refused by the
    // controller; this is everything else.
#if PRED_DEV_TOOLS
    // The mouse to the F3 menu and back, the game going on behind it.
    if (m_screen == Screen::Playing && !m_paused && app.IsOverlayVisible() && input.WasActionPressed("tools_mouse"))
    {
        m_wantMouseCaptured = !m_wantMouseCaptured;
    }
#endif
    if (!app.IsConsoleOpen() && m_screen == Screen::Playing && !dead && !m_paused && !CinematicHoldsPlayers())
    {
        if (input.WasActionPressed("jump"))
        {
            m_jumpLatch = true;
        }
        // The same for the weapon. Reload is held for half a second so a press part way through a
        // shot still takes once the weapon can accept it; a fire press only until the next tick.
        if (input.WasActionPressed("reload"))
        {
            m_reloadLatch = 30;
        }
        // Not a click that was aimed at a menu: the one that pressed Resume must not also fire.
        if (input.WasActionPressed("fire") && !m_paused && !m_inventoryOpen && !LockerOpen() && !m_mapOpen && !DeviceOpen() && !CinematicHoldsPlayers() &&
            !ImGui::GetIO().WantCaptureMouse)
        {
            m_firePressLatch = true;
        }
        // Latched rather than applied here, for the same reason a jump is. Fixed updates run before
        // this function every frame, so a stance toggled here was not seen by the simulation until
        // the frame after, and on a frame with no fixed step at all it could be missed entirely.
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
        // (Not with the navigation open: F there picks out what to look at -- MapView -- and the console it was opened at
        // took the same press as a use, and shut it.)
        if (input.WasActionPressed("interact") && !m_mapOpen && !m_suitLockerOpen)
        {
            PressInteract();
        }
        if (input.WasActionPressed("drop"))
        {
            DropSelected();
        }
        if (input.WasActionPressed("inventory"))
        {
            m_loadoutOpen = false;
            m_suitLockerOpen = false;
            m_inventoryOpen = !m_inventoryOpen;
            // The panel is clickable, so it needs the pointer back.
            m_wantMouseCaptured = !m_inventoryOpen;
        }
        // Nothing changes hands while both of them are on a ledge. The climb has put away whatever
        // was out and will take it back out at the top; letting a number key run in the middle of
        // that would leave the wrong thing in the hands when the climb finished, because the climb
        // restores what it took rather than what is selected now.
        // Something big carried in both hands (Phase 8: a copy unit, a fuel can, a beacon's part): it is what is in them -- nothing
        // else taken out, no weapon raised, until it is put down (drop).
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
        // (Not while working a screen or a device up close, a map or a panel: the wheel there scrolls it, not the belt -- you, 2026-11-29;
        // FIX 771.)
        else if (HandsAreFree() && !DeviceOpen() && !m_mapOpen && !LockerOpen() && !m_inventoryOpen && !ImGui::GetIO().WantCaptureMouse)
        {
            for (int slot = 0; slot < std::min(m_inventory.SlotCount(), 8); ++slot)
            {
                if (input.WasActionPressed("slot_" + std::to_string(slot + 1)))
                {
                    // Pressing the number for what is already out puts it away again. One key for
                    // both, because a separate holster key is one nobody finds.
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
            // Cycles first person, third person, fly. Third person exists so the body animation can
            // actually be watched, which is impossible from inside the head.
            SetCameraMode(m_cameraMode == CameraMode::FirstPerson    ? CameraMode::ThirdPerson
                          : m_cameraMode == CameraMode::ThirdPerson ? CameraMode::Fly
                                                                    : CameraMode::FirstPerson);
        }
#endif
        // Sitting: jumping up out of the seat is getting up.
        if (m_mySeat >= 0 && input.WasActionPressed("jump") && !m_paused)
        {
            PressInteract();
        }
        // (The lamp is the suit's: none in work clothes -- you, 2026-12-14.)
        const bool lampKey = input.WasActionPressed("flashlight") && SuitWorn(LocalPlayerId());
        if (lampKey && !m_torchOn && m_torchCharge <= 0.0f && !LampGlows())
        {
            PlayNamed("Player/torch_off", m_player.State().position, 0.45f, 0.8f, false);
            m_app->GetConsole().Print("The torch cell is flat. It needs a fresh battery.");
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
    // Alive or dead -- but not while a cinematic has the picture: nothing opens over one.
    if (!app.IsConsoleOpen() && m_screen == Screen::Playing && !CinematicFilmed() && !m_cineEditor.IsOpen())
    {
        if (input.WasActionPressed("quit_capture"))
        {
            // Escape opens the pause menu and frees the pointer; Escape again closes it and takes
            // the pointer back. It used to leave the game outright on the second press, which meant
            // there was no way to let go of the mouse for a moment without ending up at the title
            // screen, and no way to leave deliberately either: the same key did both.
            //
            // Settings is a page inside the pause menu, so Escape there goes back one step rather
            // than all the way out. Escape should undo the last thing you opened, and dropping
            // straight into the game from three levels in is a surprise every time.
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

    // Escape leaves the editor for the menu. It is a place rather than an overlay, so leaving it is
    // going somewhere else rather than switching something off.
    if (!app.IsConsoleOpen() && m_screen == Screen::Editor &&
        input.WasActionPressed("quit_capture") && !m_editorLooking)
    {
        ReturnToTitle();
    }
    UpdateMouseCapture();

    // --- Camera -----------------------------------------------------------------------------------
    // Always update the player's view, even while flying. It is presentation-only, and the body is
    // placed from its interpolated position, so skipping it would leave the body behind at the
    // origin whenever the free camera is active.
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
        // The ship's gear and stair where the cinematic has put the ship this frame, not where it was the last (FIX 840).
        m_ship.PlaceFittings(m_scene);
        // Who sits where, after the cinematic has moved the shuttle this frame: the seats carry their eyes and bodies with it.
        UpdateSeats(deltaSeconds);
        // The shuttles' back doors, where they are wanted (and shown so, wherever the cinematic has the shuttle).
        UpdateShuttleDoors(deltaSeconds);
        // And what rides in the shuttles with them: their screens.
        UpdateShuttleScreens(deltaSeconds);
        // And the heat round them going into the air.
        UpdatePlasma(deltaSeconds);
        // And the rain on the shuttle's windscreen.
        UpdateWindscreenRain(deltaSeconds);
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
        UpdateStowing(deltaSeconds);
    }
    laps.Mark(nullptr);
    m_particles.Update(m_scene, deltaSeconds);
    m_splashes.Update(WorldSeconds(deltaSeconds));
    // Swimming at the surface, a splash with each stroke -- for everybody, each on a beat of their own.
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
            // (Under it, the strokes slower, heard as the water pushed past -- nothing thrown up.)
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
                // A stroke as a stroke sounds: the hand going in -- a small splash, the recording of a body going in made small and
                // quick -- and the arm pulled through after it, soft (recordings: Assets/Audio/README.md). Not a foot wading.
                PlayNamed("Player/water_in", top, 0.1f + 0.05f * speed, pitch * 1.55f, true);
                PlayNamed("Player/wade", top + ahead * 0.3f, 0.2f + 0.06f * speed, pitch * 1.08f, true);
            }
        };
        // Going into it, heard and seen: a splash as hard as the body came down into it -- falling or jumping in, a great one;
        // walking on into it until swimming, hardly any.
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
        // And coming up out of it, with your head: the water streaming off, heard close.
        if (m_underwaterBefore > 0.5f && m_underwater <= 0.5f && m_player.State().swimming)
        {
            PlayNamed("Player/surface", m_renderEye, 0.6f, 1.0f, false);
        }
        m_underwaterBefore = m_underwater;
        // Under it, the suit's breath let out every few seconds: the bubbles streaming up past the helmet, heard close and low -- as a
        // diver hears their own (the bubble recordings, slowed: Assets/Audio/README.md).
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
            m_exhaleAt = now + 1.8; // (the first breath out a little after going under)
        }
        // And anybody in the water with it up their body, swimming or wading: rings going out from them, a wake behind them as
        // they go (one every fifth of a second), now and then one standing still, as a body in water is never quite still.
        const auto wake = [&](const PlayerState& state, const glm::vec3& at, int id)
        {
            if (!m_swimWaterSet || now <= before || m_swimWater.depth(at) <= 0.0f)
            {
                return;
            }
            const float surface = m_swimWater.SurfaceAt(at);
            if (at.y > surface - 0.05f || at.y + m_player.Config().swimEyeHeight < surface - 0.3f)
            {
                return; // (dry, or wholly under it)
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
    // The organism's rhythm, where its signs are plain (Signs::Pulse, by the campaign's clock, so the same moment for everybody
    // and on every world): its formations swelling harder with it, and the lamps dipping with it where it is strongest. Nothing
    // said about it. (No light of their own: they glowed, and should not -- you, 2026-11-16.)
    {
        const float signs = m_facility.Built() ? m_facility.SignStrength() : 0.0f;
        const float pulse = signs > 0.5f ? Signs::Pulse(m_campaign.clock, m_universeData.signRhythm) : 0.0f;
        // And all the time a slow swell running out along each formation's branches from its knot, one after another every
        // few metres, as something moving through it would -- plainer the plainer they are, and harder as the rhythm comes.
        constexpr double kSwellEvery = 6.0; // seconds between one swell leaving the knot and the next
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
        m_levelLights.SetDim(1.0f - 0.35f * pulse * glm::smoothstep(0.65f, 1.0f, signs));
    }
    // The site's weather, blowing with its wind -- not indoors, and not in the shuttle's cabin.
    {
        // How much of its weather is coming down just now: its spells come and go (Weather::SpellAt), by the campaign's clock --
        // at the site, and round the outpost the ship stands at.
        if (!m_weatherHeld)
        {
            for (SiteMap* each : {&m_facility, &m_outpostGround})
            {
                if (each->Built())
                {
                    each->SetWeatherAmount(std::clamp(m_climateAmount * Weather::SpellAt(each->Seed(), m_campaign.clock) * FirstDaysClear(m_campaign.clock), 0.0f, 1.0f));
                }
            }
        }
        // The ground the eye is over -- the site's or the outpost's -- and its weather; none anywhere else. (Coming down to the site in
        // the shuttle, from as soon as it is under the cloud the weather comes out of: rain on the windows all the way down.)
        const Environment& sky = m_scene.GetEnvironment();
        const float cloudBase = (sky.deckCover > 0.0f ? sky.deckBase : 1500.0f) + 150.0f;
        const bool comingDown = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Overhead(m_renderEye) &&
                                m_renderEye.y - m_facility.Plan().origin.y < cloudBase;
        SiteMap* place = m_facility.Built() && (m_facility.Contains(m_renderEye) || comingDown) ? &m_facility
                         : m_outpostGround.Built() && m_outpostGround.Contains(m_renderEye) ? &m_outpostGround
                                                                                              : nullptr;
        const bool atSite = place == &m_facility;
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
        // (Not while the shuttle is still out in space diving at the world: the site's sky is not round it yet.)
        const bool diving = m_cine.Active() && m_cine.Playing().name == "ship_launch";
        m_facility.ShowFarLand(m_scene, m_renderEye, m_map == MapChoice::Facility && !diving);
        m_outpostGround.ShowFarLand(m_scene, m_renderEye, m_map == MapChoice::Ship);
        // (And round an outpost the ship stands at.)
        if (m_outpostGround.Built())
        {
            m_outpostGround.UpdateCover(m_scene, m_app->GetMeshes(), m_cameraMode == CameraMode::Fly ? m_camera.position : m_renderEye,
                                        std::clamp(cv_grass.Get(), 0.0f, 1.5f));
        }
        // The grass round the eye, where the world grows it.
        if (atSite)
        {
            m_facility.UpdateCover(m_scene, m_app->GetMeshes(), m_cameraMode == CameraMode::Fly ? m_camera.position : m_renderEye,
                                   std::clamp(cv_grass.Get(), 0.0f, 1.5f));
            // Its birds and fish: out by day, in their roosts at night and in a storm.
            const Environment& heavens = m_scene.GetEnvironment();
            const float daylight = glm::smoothstep(-0.05f, 0.15f, -heavens.sunDirection.y);
            const float storm = Weather::KindOf(look.weather) != Weather::Kind::None ? std::clamp(m_climateAmount, 0.0f, 1.0f) : 0.0f;
            m_facility.UpdateWildlife(m_scene, m_app->GetMeshes(), m_campaign.clock, WorldSeconds(deltaSeconds), m_renderEye, daylight, storm, m_shotsHeard);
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
        // And the plants sway with it: the wind itself, gusting (Environment::wind).
        m_windClock += WorldSeconds(deltaSeconds);
        const float plantWind = falling ? static_cast<float>(PlaceConditions(here.Plan().sky.fogEnd).wind) * Weather::GustAt(m_windClock) : 0.0f;
        // And the windsock by the pad, filled by it: straight out by eight metres a second -- and by the weather, a storm or a blizzard
        // filling it as the calm wind of a fine day does not (FIX 777).
        const SiteMap::Look& sockLook = here.GetLook();
        const Weather::Kind sockWeather = Weather::KindOf(sockLook.weather);
        const float stormy = sockWeather == Weather::Kind::None ? 0.0f : std::clamp(sockLook.weatherAmount, 0.0f, 1.0f) * (sockWeather == Weather::Kind::Rain ? 6.0f : 9.0f);
        const float sockWind = (plantWind + stormy * Weather::GustAt(m_windClock)) / 8.0f;
        m_facility.PoseWindsock(m_scene, m_app->GetMeshes(), windAngle, sockWind, m_windClock);
        m_outpostGround.PoseWindsock(m_scene, m_app->GetMeshes(), windAngle, sockWind, m_windClock);
        m_scene.GetEnvironment().wind = glm::vec2(std::cos(windAngle), std::sin(windAngle)) * plantWind;
        m_scene.GetEnvironment().windClock = m_windClock;
        // And what the weather leaves on things: wet in rain, getting so over a minute and drying over several; snow lying
        // as it falls, over a few minutes, and going slower still -- and on a frozen world, old snow on everything that faces
        // up whatever the sky is doing. A site just arrived at is as wet or snowed on as the last hour's weather has left it.
        {
            const Weather::Kind kind = Weather::KindOf(look.weather);
            const bool built = place != nullptr;
            const auto wetFor = [&](float amount) { return built && kind == Weather::Kind::Rain ? std::clamp(amount * 1.3f, 0.0f, 1.0f) : 0.0f; };
            const auto snowFor = [&](float amount)
            { return built ? std::max(kind == Weather::Kind::Snow ? std::min(amount, 1.0f) : 0.0f, look.biome == "frozen" ? 0.55f : 0.0f) : 0.0f; };
            const auto towards = [](float& value, float to, float up, float down, float seconds)
            {
                const float step = (to > value ? up : down) * seconds;
                value = to > value ? std::min(value + step, to) : std::max(value - step, to);
            };
            constexpr float kWetting = 1.0f / 60.0f;
            constexpr float kDrying = 1.0f / 400.0f;
            constexpr float kSnowing = 1.0f / 300.0f;
            constexpr float kMelting = 1.0f / 900.0f;
            if (seed != m_surfaceWeatherSite)
            {
                m_surfaceWeatherSite = seed;
                m_surfaceWet = 0.0f;
                m_surfaceSnow = snowFor(0.0f);
                for (double back = 3600.0; back > 0.0; back -= 20.0)
                {
                    const float then = m_weatherHeld ? look.weatherAmount : m_climateAmount * Weather::SpellAt(seed, m_campaign.clock - back) * FirstDaysClear(m_campaign.clock - back);
                    towards(m_surfaceWet, wetFor(then), kWetting, kDrying, 20.0f);
                    towards(m_surfaceSnow, snowFor(then), kSnowing, kMelting, 20.0f);
                }
                // The shuttle comes down into it now: the ground under it kept as it is, and itself dry and clean.
                m_shuttleOut = 0.0f;
                m_shelterWet = m_surfaceWet;
                m_shelterSnow = m_surfaceSnow;
            }
            towards(m_surfaceWet, wetFor(look.weatherAmount), kWetting, kDrying, deltaSeconds);
            towards(m_surfaceSnow, snowFor(look.weatherAmount), kSnowing, kMelting, deltaSeconds);
            // Under the shuttle it dries as it does anywhere, and the snow there goes as it goes everywhere else.
            towards(m_shelterWet, 0.0f, 0.0f, kDrying, deltaSeconds);
            m_shelterSnow = std::min(m_shelterSnow, m_surfaceSnow);
            m_shuttleOut += deltaSeconds;
            Environment& surface = m_scene.GetEnvironment();
            surface.wetness = falling ? m_surfaceWet : 0.0f;
            surface.snowCover = falling ? m_surfaceSnow : 0.0f;
            // (The water's level is the land's, not the weather's: from over the site at any height -- above the cloud, coming down --
            // so its beaches are sand from the first sight of them, not grass to the water's edge until under the cloud: you,
            // 2026-11-23.)
            const bool overSite = atSite || (m_map == MapChoice::Facility && m_facility.Built() && m_facility.Overhead(m_renderEye));
            surface.waterLevel = overSite && m_facility.Terrain().HasWater() ? m_facility.Terrain().WaterLevel() : -1.0e9f;
            surface.waterReach = SiteLightReach();
            surface.waterClock = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
            // Wetting its shore (not lava), and washing up it only where it is the sea: a lake lies still at its edge.
            const bool sea = m_facility.GetLook().water == SiteTerrain::Water::Coast || m_facility.GetLook().water == SiteTerrain::Water::Island;
            // (3: the site on the sea's floor -- all of it under the water, wet and darkened whatever is over it.)
            surface.waterWets = m_facility.GetLook().liquid == SiteMap::Look::Liquid::Lava ? 0.0f : m_facility.Terrain().Submerged() ? 3.0f : sea ? 2.0f : 1.0f;
            // Mist lying in the low ground (Environment::mistTop): in a jungle's hollows always, and where things grow, in the
            // cool of the early morning, burning off as the sun climbs -- down in the hollows and the stream beds, the ground
            // the site stands on clear of it but in a jungle.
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
                    // And thick in the hollows whenever the site is foggy (its sky: m_fogginess).
                    mist = std::max(mist, m_fogginess * 0.75f);
                }
                surface.mistTop = mist > 0.0f ? m_facility.Plan().origin.y + (misty.biome == "jungle" ? 0.6f : -0.4f) : -1.0e9f;
                surface.mistAmount = mist;
            }
            VehicleProp& shuttle = m_facility.Shuttle();
            if (atSite && shuttle.Built())
            {
                // Wet soon and snowed on slowly as it has been out longer (short of the ground's 1: it is not the ground).
                shuttle.SetWeathering(m_scene, std::min(m_shuttleOut * kSnowing, 0.99f));
                const glm::vec3 middle = shuttle.Middle();
                surface.shelter = {middle.x, middle.z, shuttle.Reach()};
                surface.shelterWet = std::min(m_shelterWet, 1.0f);
                surface.shelterSnow = m_shelterSnow;
                // What lies inside its cabin -- its tools on their shelf, a drive left on the floor -- is out of the weather: not the ground
                // under it, kept as it was when it came down (it had the snow of the landing on its tops).
                for (const WorldObjects::Pickup& pickup : m_world.Pickups())
                {
                    if (!pickup.alive)
                    {
                        continue;
                    }
                    const Transform* at = m_scene.GetTransform(pickup.entity);
                    const float weathering = at != nullptr && shuttle.Aboard(at->position) ? 0.0f : 1.0f;
                    for (const Entity part : pickup.parts)
                    {
                        if (MeshRenderer* piece = m_scene.GetMeshRenderer(part); piece != nullptr && piece->material.weathering != weathering)
                        {
                            piece->material.weathering = weathering;
                        }
                    }
                }
            }
            else
            {
                surface.shelter = glm::vec3(0.0f);
                surface.shelterWet = surface.shelterSnow = 0.0f;
            }
            // (How bad the weather is out there, for the creatures: in a storm they go in -- you, 2026-11-14.)
            m_stormNow = falling ? look.weatherAmount : 0.0f;
            UpdateLightning(deltaSeconds, falling ? (kind == Weather::Kind::Rain   ? glm::smoothstep(0.75f, 0.95f, look.weatherAmount)
                                                     : kind == Weather::Kind::Ash ? 0.6f * glm::smoothstep(0.85f, 1.0f, look.weatherAmount)
                                                                                  : 0.0f)
                                                  : 0.0f);
        }
        // Lit and fogged as last frame's world was (the light changes slowly).
        const Environment& environment = m_scene.GetEnvironment();
        Weather::Light light;
        light.light = environment.ambientSky * 1.4f + environment.ambientGround * 0.4f + environment.sunColor * environment.sunIntensity * 0.55f;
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
        // (Where the rain lands, for its splashes: whatever is under a point, looking down from over the eye.)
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
        m_weather.Update(m_renderEye, ground, WorldSeconds(deltaSeconds), Weather::KindOf(look.weather), falling ? look.weatherAmount : 0.0f, look.ground,
                         glm::vec3(std::cos(windAngle), 0.0f, std::sin(windAngle)) * windSpeed, light, cv_weatherDetail.Get(),
                         [this, atSite](const glm::vec3& at, float reach)
                         {
                             // From under a roof nothing may reach in at all; from outside, a wall hides whatever goes
                             // through it, and only what would show in a doorway matters (eased between, as the fog is).
                             const float margin = glm::mix(reach, std::min(reach, 0.6f), m_eyeOutdoors);
                             // (Nor under the landing platform's deck over the sea: the rain fell through it -- FIX 732.)
                             return atSite ? m_facility.Indoors(at, margin) || m_facility.Shuttle().Within(at, 0.4f + margin) || m_facility.UnderDeck(at, margin)
                                           : UnderOutpostRoof(at, margin);
                         });
    }

    glm::mat4 view;
    glm::vec3 viewPosition;
    switch (m_cameraMode)
    {
    case CameraMode::Fly:
        if (m_screen == Screen::Title)
        {
            // The menu drives the camera itself, and typing an address into it must not fly it.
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
        // Orbits the torso along the look direction. Framing on the body itself, rather than a fixed
        // height above the feet, keeps the character centred in every stance; a constant height
        // works for standing and then looks straight over the top of them once they lie down. The
        // body follows the interpolated position, so the camera inherits that and does not judder.
        const glm::vec3 focus = (m_body.GetPose().GlobalPosition(m_body.Rig().head) +
                                 m_body.GetPose().GlobalPosition(m_body.Rig().pelvis)) *
                                0.5f +
                                (m_player.View().renderPosition - m_bodyPosedAt);
        const float orbitYaw = m_lookYaw + m_orbitYaw;
        const float orbitPitch = std::clamp(m_lookPitch + m_orbitPitch, glm::radians(-85.0f),
                                            glm::radians(85.0f));
        const float cp = std::cos(orbitPitch);
        const glm::vec3 lookDirection{std::sin(orbitYaw) * cp, std::sin(orbitPitch),
                                      -std::cos(orbitYaw) * cp};

        // Pull the camera in when something is in the way, so it does not end up inside a wall or a
        // pillar with the player hidden behind it.
        constexpr float kCameraSkin = 0.25f;
        m_thirdPersonDistance = std::clamp(cv_thirdDistance.Get(), 0.5f, 20.0f);
        float distance = m_thirdPersonDistance;
        const RayHit blocked =
            app.GetPhysics().RayCast(focus, -lookDirection, m_thirdPersonDistance + kCameraSkin);
        if (blocked)
        {
            distance = std::max(0.35f, blocked.distance - kCameraSkin);
        }

        viewPosition = focus - lookDirection * distance;
        // Never let the orbit drop the camera through the floor. Looking down at a prone character
        // puts the camera below a focus that is itself only a few centimetres up, and the occlusion
        // ray then pulls it hard into the body. The player's own feet are the ground reference.
        viewPosition.y = std::max(viewPosition.y, m_player.View().renderPosition.y + 0.4f);
        view = glm::lookAtRH(viewPosition, focus, glm::vec3(0.0f, 1.0f, 0.0f));
        break;
    }

    case CameraMode::FirstPerson:
    default:
    {
        // Dead and driving a drone: its camera is the only eye left.
        if (m_supportDrone.Active())
        {
            view = m_supportDrone.ViewMatrix();
            viewPosition = m_supportDrone.Eye();
            break;
        }
        // Dead, the camera moves to a living teammate's eyes. Their look angles come from the
        // snapshot, so you see what they see rather than steering a camera of your own.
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

        // Their body is already being posed on this machine every frame, and it is anchored to an
        // eye that eases between stance heights exactly as your own does. Taking that eye rather
        // than working a second one out here is what stops the camera and the head it is inside
        // disagreeing: they were computed separately, so crouching moved one before the other and
        // the camera spent the difference inside the skull.
        RemoteAvatar* avatar = watched != nullptr ? AvatarFor(watched->id) : nullptr;
        if (avatar != nullptr)
        {
            PlayerView spectated = avatar->view;
            // The same eased angles their body is posed with, not the raw ones off the wire. Taking
            // the wire's meant the camera and the head it is inside were looking in slightly
            // different directions, and the difference arrived in steps.
            spectated.yaw = avatar->lookYaw;
            spectated.pitch = avatar->lookPitch;
            view = spectated.ViewMatrix();
            viewPosition = spectated.eyePosition;
            m_spectateEyeHeight = avatar->view.eyeHeight;
        }
        else if (watched != nullptr)
        {
            // No body for them yet, on the frame they joined. Eased, so the fallback does not snap
            // either.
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
        {
            // The weapon's shove, on the camera and on nothing else.
            //
            // It never touches the look angles, so it cannot move where the player is aiming and
            // cannot fight them for the mouse: rounds still go exactly where the crosshair was. It
            // is the jolt a shot gives the head, and it is over in a fraction of a second.
            PlayerView shaken = m_player.View();
            const float shake = std::clamp(cv_cameraShake.Get(), 0.0f, 1.0f);
            shaken.pitch += glm::radians(m_weapon.shakePitch) * shake;
            shaken.yaw += glm::radians(m_weapon.shakeYaw) * shake;
            // Held: jolted about as it carries you, and jerked with every struggle.
            if (m_wasHeld)
            {
                const float t = static_cast<float>(m_time);
                // (Carried up there by a giant, held steady in its hand or its jaws: hardly jolted at all -- you, 2026-11-15: the
                // picture shook the whole time.)
                const float steady = m_giantHeld == static_cast<int>(LocalPlayerId()) ? 0.15f : 1.0f;
                const float carried = (0.6f + 0.4f * std::sin(t * 2.1f)) * steady;
                // (A slow sway as it moves, not a fast judder: at eleven and seven times a second it read as the picture flipping
                // back and forth -- you, 2026-11-16.)
                shaken.pitch += glm::radians(0.9f * std::sin(t * 3.4f) * carried + 5.0f * m_struggleKick) * shake;
                shaken.yaw += glm::radians(0.7f * std::sin(t * 2.3f + 1.0f) * carried) * shake;
                shaken.leanRoll += glm::radians(2.5f * std::sin(t * 1.3f) * steady + 9.0f * m_struggleKick * m_struggleSide) * shake;
                shaken.eyePosition.y += 0.02f * std::sin(t * 3.9f) * carried * shake;
            }
            // A giant's feet coming down near by: the ground shaking under you, the picture with it.
            if (m_tremor > 0.0f)
            {
                const float lifted = m_giantHeld == static_cast<int>(LocalPlayerId()) ? 0.2f : 1.0f; // (off the ground, in its grip)
                const glm::vec3 jolt = Shaking(static_cast<float>(m_time), 26.0f) * (m_tremor * m_tremor) * lifted;
                shaken.eyePosition += jolt * 0.06f * shake;
                shaken.pitch += glm::radians(jolt.x * 0.8f) * shake;
            }
            // The step's dip and a landing's drop are taken back out of the picture as far as the
            // player asked -- the picture only. The body still anchors itself to the real eye, which is
            // what lowers the hips far enough for a leg to reach its next step.
            const float bob = std::clamp(cv_headBob.Get(), 0.0f, 1.0f);
            shaken.eyePosition.y -= shaken.bobOffset * (1.0f - bob) + shaken.landingDip * (1.0f - shake);
            view = shaken.ViewMatrix();
        }
            viewPosition = m_player.View().eyePosition;
        }
        break;
    }
    }

    // A cinematic playing takes the picture, and hands it back to whichever of those it would have been.
    CinematicCamera(view, viewPosition, deltaSeconds, cv_fov.Get());
    // Up close to a mission device: the camera eased up to it.
    DeviceCamera(view, viewPosition);
    // And brought round to the suit locker while a suit is being made up at it.
    SuitLockerCamera(view, viewPosition);
    // Sitting in the shuttle: the seat's eye, carried with it as it flies (over a cinematic's own picture), the player's own lens.
    if (SeatedCamera(view, viewPosition))
    {
        m_cineFov = 0.0f;
    }

    // Where the picture is actually taken from this frame -- the eye, the free camera, or, dead, the
    // teammate being watched. Everything drawn from the camera reads this rather than working it out
    // again: the shadow maps used to be fitted round the local player's own eye, so spectating somebody
    // across the map left them standing in a place with no shadows at all.
    m_renderEye = viewPosition;
    // Out of the view itself, whichever camera made it. The ears were on the fly camera, which in first
    // person is left wherever it was last used -- at the spawn, facing north -- so every sound was heard
    // from there: from one side, whichever way the player turned.
    m_renderForward = -glm::vec3(glm::inverse(view)[2]);

    // What is in the player's hands has to be settled before the body is posed, not after. Deciding
    // it afterwards left a newly equipped weapon sitting at the world origin for one frame, which
    // reads as the gun flying in from the middle of the map.
    //
    // The selected slot decides what is held, so this is checked every frame rather than hooked
    // onto each of the several places a slot can change. A climb is one of those places: it puts
    // whatever was out away and takes it back at the top, which has to happen before the sync sees
    // the slot rather than a frame after it.
    laps.Mark("Update: effects");
    UpdateMantleStow();
    SyncEquippedWeapon();
    UpdateItemUse(m_lastFrameSeconds);
    m_world.SetHaveKeycard(m_heldItem != kInvalidItem && m_heldItem == m_items.IdOf("keycard"));
    // Inside a locker there is nowhere to hold a rifle: it is stowed rather than drawn, because a
    // metre of barrel held in front of the chest goes straight through the door.
    const WeaponDefinition* weapon = m_hidingSpot >= 0 ? nullptr : EquippedWeapon();
    m_body.SetWeapon(m_scene, app.GetMeshes(), weapon);
    if (weapon != nullptr)
    {
        PlayerBody::WeaponPose pose;
        pose.aim = m_weapon.aim;
        pose.reloading = m_weapon.IsReloading();
        pose.reloadEmpty = m_weapon.reloadFromEmpty;
        pose.emptyHold = !m_weapon.IsReloading() && m_weapon.rounds <= 0 && EquippedWeapon() != nullptr;
        // Runs 0 at the start of the reload to 1 at the end, so the animation does not have to know
        // how long any particular weapon takes.
        pose.reload = pose.reloading ? ReloadProgress() : -1.0f;
        pose.kick = m_weaponKick;
        pose.draw = m_weaponDraw;
        pose.holster = m_weaponHolster;
        m_body.SetWeaponPose(pose);
    }

    // The kick is presentation, so it decays per frame rather than per tick. Firing sets it to one
    // in ResolveShots, which is the only place that knows a round actually left the barrel.
    m_weaponKick = std::max(m_weaponKick - deltaSeconds * 7.0f, 0.0f);
    // Drawing a weapon runs 0 to 1 over its own moment, so swapping is a movement rather than a
    // substitution.
    m_weaponDraw = std::min(m_weaponDraw + deltaSeconds * 3.2f, 1.0f);
    m_lastFrameSeconds = deltaSeconds;
    if (m_holdReportIn > 0 && --m_holdReportIn == 0)
    {
        ReportHold();
    }

    // The body follows the simulation every frame. Its head is only drawn from the fly camera,
    // because in first person the camera sits inside it -- and not while a cinematic has the picture, or is still
    // bringing it back to the eyes: the body was seen from outside, headless, until the camera got there.
    // (Sitting in the shuttle in first person, the eye is the seat's, a cinematic or not.)
    const bool cameraAway = (CinematicFilmed() && !(Seated(LocalPlayerId()) && m_cameraMode == CameraMode::FirstPerson)) || m_cineHandBack > m_cineHandBackTotal * 0.1f;
    m_body.Tuning().hideHead = m_cameraMode == CameraMode::FirstPerson && m_player.State().alive && !cameraAway;

    // Death hands the body over to the ragdoll, once. Everything below it is animation, and that is
    // exactly what stops.
    if (!m_player.State().alive && !m_localCollapsed)
    {
        m_body.Collapse(m_deathImpulse);
        m_localCollapsed = true;
        m_fellInSite[LocalPlayerId()] = m_siteEpoch;
        // And the bag goes on the floor. Once, on the frame the player goes down, which is what the
        // collapse latch is already for.
        DropEverything();
    }
    else if (m_player.State().alive && m_localCollapsed)
    {
        LeaveCorpse(m_body, LocalPlayerId());
        m_body.Revive();
        m_localCollapsed = false;
    }

    m_body.SetSuitPrint(m_scene, PlayerName(), LocalPlayerId() + 1);
    UpdateSuitChoices();
    DressBody(m_body, LocalPlayerId());
    UpdateSuitLocker(deltaSeconds);
    m_body.Tuning().visible = m_suitLockerBlend <= 0.0f; // (out of the way of the camera stood where it is)
    m_body.SetLampLit(m_scene, m_torchOn && m_player.State().alive);
    m_body.Update(m_scene, m_player.State(), m_player.View(), m_player.Config(), app.GetPhysics(),
                  deltaSeconds);
    m_bodyPosedAt = m_player.View().renderPosition;
    laps.Mark("Update: own body");
    // (feet_check: how far the feet go while the player stands still -- they should not.)
    if (m_feetCheckLeft > 0.0f)
    {
        const glm::vec3 velocity = m_player.State().velocity;
        const bool still = glm::length(glm::vec2(velocity.x, velocity.z)) < 0.05f;
        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 foot = m_body.GetPose().GlobalPosition(m_body.Rig().foot[side]);
            if (still && m_feetCheckHad)
            {
                m_feetCheckMoved += glm::length(foot - m_feetCheckLast[side]);
                m_feetCheckRose += std::abs(foot.y - m_feetCheckLast[side].y);
            }
            m_feetCheckLast[side] = foot;
        }
        // And the eye: the most it moved in one frame, which is a snap if it is much over what easing gives.
        const float eye = m_player.View().eyePosition.y;
        if (m_feetCheckHad)
        {
            m_feetCheckEyeJump = std::max(m_feetCheckEyeJump, std::abs(eye - m_feetCheckEye));
        }
        m_feetCheckEye = eye;
        m_feetCheckHad = true;
        m_feetCheckStill += still ? deltaSeconds : 0.0f;
        m_feetCheckLeft -= deltaSeconds;
        if (m_feetCheckLeft <= 0.0f)
        {
            char line[200];
            std::snprintf(line, sizeof(line), "feet_check: %.3f m moved (%.3f m up and down) over %.1f s standing still; the eye's biggest move in a frame %.3f m",
                          m_feetCheckMoved, m_feetCheckRose, m_feetCheckStill, m_feetCheckEyeJump);
            app.GetConsole().Print(line);
            PRED_LOG_INFO(Gameplay, "{}", line);
        }
    }

    UpdateSpectating();

    // Everyone else, driven the same way from replicated state.
    if (m_sessionMode != SessionMode::Offline)
    {
        m_client.UpdateInterpolation(deltaSeconds);
        SyncRemoteAvatars(deltaSeconds);
    }
    // And the loose items, which the host owns and everyone else follows.
    if (m_sessionMode == SessionMode::Client)
    {
        m_world.FollowNetworkState(m_app->GetPhysics(), deltaSeconds);
    }

    // A join finishes when the host answers and has started the game. Until then the guest waits in
    // the lobby, and goes in with everybody else the moment the host presses Start.
    if (m_screen == Screen::Title && m_sessionMode == SessionMode::Client && m_client.Connected() &&
        m_client.HostStarted())
    {
        EnterWorld();
        // And only now ask what has already happened. The world this answer describes exists as of
        // this line; asked any earlier, the answer arrives before there is anything to apply it to
        // and the build that follows wipes it.
        m_client.SendReady();
        // Covered until the host has put us where everybody is: none of the catching up seen (the ship going on to where it
        // is now, the site being made under it).
        m_joinVeil = -10.0f;
    }

    const float aspect = renderer.Height() > 0
                             ? static_cast<float>(renderer.Width()) / static_cast<float>(renderer.Height())
                             : 16.0f / 9.0f;
    // A cinematic may want its own lens and to see much further: a planet from orbit, a ship coming in from far off.
    const float horizontal = glm::radians(glm::mix(m_cineFov > 0.0f ? m_cineFov : cv_fov.Get(), m_suitLockerFov, glm::smoothstep(0.0f, 1.0f, m_suitLockerBlend)));
    const float verticalFov = 2.0f * std::atan(std::tan(horizontal * 0.5f) / aspect);
    // On the stage, where the ship is only ever filmed from metres off, the near plane further out: the depth buffer then
    // has far more to give the far end, and the ship's plates do not fight each other a few hundred metres away.
    const bool onStage = glm::distance(m_renderEye, ShipSpec::kStage) < ShipSpec::kStageReach;
    const bool titleShot = m_screen == Screen::Title;
    const float nearPlane = titleShot ? 2.0f : m_cineFar > 0.0f ? (onStage ? 2.0f : 0.25f) : 0.05f;
    // Out to the horizon at a site (SiteTerrain::kFar and a little more).
    // (Coming down into a site from high up, the land seen from thirty kilometres and more: drawn that far.)
    const bool comingIn = m_cine.Active() && m_cine.Playing().name == "surface_insertion" && m_map == MapChoice::Facility;
    const float farPlane = titleShot ? 3000.0f : m_cineFar > 0.0f ? m_cineFar : comingIn ? 80000.0f : 16000.0f;
    const glm::mat4 projection = Depth::Perspective(verticalFov, aspect, nearPlane, farPlane);
    renderer.SetCamera(view, projection);
    m_renderVerticalFov = verticalFov;
    m_renderAspect = aspect;
    // Kept for the HUD, which puts some of what it says on things in the world.
    m_viewProjection = projection * view;

    // Where the eye actually is and which way it faces, whichever camera is driving.
    //
    // m_camera is the free-flying inspection camera and is not where the player is looking unless
    // that is the mode. Taking both out of the view matrix instead works for first person, third
    // person, the free camera and spectating somebody else, because it is the matrix all four of
    // them produced.
    const glm::vec3 eyePosition = viewPosition;
    const glm::vec3 eyeForward = -glm::vec3(view[0][2], view[1][2], view[2][2]);

    // --- World ------------------------------------------------------------------------------------
    laps.Mark("Update: others, camera");
    Environment& environment = m_scene.GetEnvironment();
    environment.skySunDirection = glm::vec3(0.0f);
    environment.skySun = 1.0f;
    environment.skyAir = 0.0f;
    environment.skyHaze = 0.0f;
    environment.skyAbove = 1.0f;
    environment.sunDisc = 0.0047f;
    environment.airHaze = 0.03f;
    environment.cloudCover = 0.0f;
    environment.deckCover = 0.0f;
    environment.cloudDark = 0.0f;
    environment.lightning = 0.0f;
    environment.bolt = glm::vec4(0.0f);
    environment.fogStart = 12.0f;
    environment.fogEnd = 90.0f;
    environment.sunIntensity = cv_sunIntensity.Get();
    // Out at the site it is night: its own sky, fog and light, while the picture is taken from there.
    {
        // (Or high over it, coming down to it in the shuttle: its sky all the way down, not some other.)
        const bool atSite = m_screen == Screen::Playing && m_facility.Built() &&
                            (m_facility.Contains(m_renderEye) || (m_map == MapChoice::Facility && m_facility.Overhead(m_renderEye)));
        // In the open air or under a roof (a building, the shuttle's cabin): how the fog falls on what is seen (Environment).
        // Eased over about half a second, so walking through a door the air thins rather than vanishing; a cut (the camera
        // somewhere else entirely) takes it at once.
        {
            const bool atOutpost = !atSite && m_screen == Screen::Playing && m_outpostGround.Built() && m_outpostGround.Contains(m_renderEye);
            // (Not the shuttle's cabin, all windows: from in there what is out past them was fogged as a building's rooms are from inside
            // one -- whatever stood under the trees' crowns, the sky shut out over it, left all but clear and darkened, black trunks
            // against the white of a blizzard: you, 2026-11-30; FIX 787. The cabin itself is too near to be fogged.)
            const float outdoors = (atSite && m_facility.Indoors(m_renderEye)) ||
                                           (atOutpost && UnderOutpostRoof(m_renderEye, 0.0f))
                                       ? 0.0f
                                       : 1.0f;
            const bool cut = glm::distance(m_renderEye, m_eyeOutdoorsAt) > 3.0f;
            m_eyeOutdoors = cut ? outdoors : m_eyeOutdoors + (outdoors - m_eyeOutdoors) * std::min(m_lastFrameSeconds * 5.0f, 1.0f);
            m_eyeOutdoorsAt = m_renderEye;
            environment.eyeOutdoors = m_eyeOutdoors;
        }
        // The title is in space too.
        const bool title = m_screen == Screen::Title;
        const bool inShip = !atSite && (title || m_ship.Contains(m_renderEye));
        // One ship in the picture, the one it is taken of.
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
        // The system's own nebula over its stars, from its number: one of a few kinds -- the red of glowing hydrogen, the
        // blue of dust lit by stars, a green-teal, a dusky violet -- and in some systems none worth seeing.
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
        }
        if (inShip)
        {
            // Space: black, the stars, a hard sun low off the starboard quarter, and -- over a site -- its planet below
            // ahead, the colour of its ice. The dark inside is the lamps' to light.
            const glm::vec3 towardsSun = glm::normalize(glm::vec3(0.8f, 0.18f, 0.55f));
            environment.sunDirection = -towardsSun;
            environment.sunColor = {1.0f, 0.95f, 0.88f};
            environment.sunIntensity = 1.7f;
            environment.ambientSky = {0.05f, 0.054f, 0.066f};
            environment.ambientGround = {0.032f, 0.032f, 0.036f};
            environment.fogColor = {0.0f, 0.0f, 0.0f};
            environment.fogStart = 5000.0f;
            environment.fogEnd = 20000.0f;
            environment.stars = 1.0f;
            // Over a site, its planet; under way to one, it comes up ahead over the second half of the journey, from a
            // point to as big as it is from orbit.
            const float journey = m_shipTravelTotal > 0.0f ? 1.0f - m_shipTravel / m_shipTravelTotal : 1.0f;
            const float nearing = m_shipTravel > 0.0f ? glm::smoothstep(0.45f, 1.0f, journey) : 1.0f;
            const uint32_t planetSeed = m_shipTravel > 0.0f ? m_facility.Seed() : m_shipOrbiting;
            if (planetSeed != 0 && nearing > 0.0f)
            {
                const uint32_t seed = planetSeed;
                const float tint = static_cast<float>((seed * 2654435761u) >> 24) / 255.0f;
                // Under way, dead ahead of the bow, which is pointed at it; in orbit, below ahead.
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
                // (Standing at an outpost -- or filmed taking off from it or setting down: the stage is where the ship stands -- its sky.)
                if (ShipLanded() || GroundCinematic())
                {
                    environment.starTurn = glm::mat3(1.0f);
                    SetGroundSky(environment);
                }
            }
            if (title)
            {
                // The title's planet: an ice world below the ship, the way the camera looks, its day side towards the
                // sun off to the right and night coming across it -- its ground and cloud there to be seen.
                const glm::vec3 ahead{-std::sin(kTitleAngle), 0.0f, -std::cos(kTitleAngle)};
                const glm::vec3 right{std::cos(kTitleAngle), 0.0f, -std::sin(kTitleAngle)};
                const glm::vec3 titleSun = glm::normalize(right * 0.9f + glm::vec3(0.0f, 0.3f, 0.0f) + ahead * 0.55f);
                environment.sunDirection = -titleSun;
                environment.sunIntensity = 2.2f;
                environment.planetDirection = glm::normalize(ahead * 0.55f + glm::vec3(0.0f, -0.83f, 0.0f));
                environment.planetRadius = 0.92f;
                environment.planet = PlanetLook::Plain({0.6f, 0.67f, 0.76f}, 0.9f);
                environment.planet.groundA = {0.74f, 0.79f, 0.86f};
                environment.planet.groundB = {0.42f, 0.48f, 0.57f};
                environment.planet.ice = 0.4f;
                environment.planet.clouds = 0.35f;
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
        // And round an outpost the ship stands at, its weather in its sky as at a site: its cloud, the gloom under it, the distance
        // lost in rain or snow -- it had rained out of a clear sky there.
        const bool atOutpost = !atSite && m_campaignOpen && m_map == MapChoice::Ship && (ShipLanded() || GroundCinematic()) && m_outpostGround.Built();
        SiteMap& groundMap = atSite ? m_facility : m_outpostGround;
        const StarSystem* siteSystem = (atSite || atOutpost) && m_campaignOpen ? CurrentSystem() : nullptr;
        const Body* siteBody = siteSystem != nullptr ? siteSystem->Find(atSite ? m_campaign.body : m_groundBody) : nullptr;
        const int siteRegion = atSite ? m_campaign.travel.region : m_groundRegion;
        if (siteBody != nullptr && siteRegion >= 0 && siteRegion < static_cast<int>(siteBody->regions.size()))
        {
            // In a campaign, the sky of the world it is on, at the hour it is there -- and the land round the site seen out to the
            // horizon on a clear day (SiteTerrain::FarMesh), hazier the thicker its air and its weather; no haze at all without air.
            SetSkyOver(*siteSystem, *siteBody, siteRegion, environment);
            // (The sky as it is over any weather: what it is seen as from high up, below.)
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
                // The air thinner up high: from a shuttle coming down the site and the land round it are seen a long way.
                environment.fogHeight = 1100.0f;
            }
            else
            {
                // Without air nothing hides the edge of the land made round the site (a dozen kilometres out): past it, the world's
                // own ground goes on curving away to its horizon -- the globe below (DrawSiteGlobe), the same world the shuttle dived
                // at from orbit. The land's last few kilometres -- past anything anybody walks to -- run into the colour of its ground
                // in the light, which the globe round the land is drawn in too: no line where the one meets the other.
                const glm::vec3 world = glm::mix(siteBody->groundA, siteBody->groundB, 0.4f);
                const float sunUp = std::max(-environment.sunDirection.y, 0.0f);
                environment.fogColor = world * (environment.sunColor * environment.sunIntensity * glm::mix(0.15f, 0.55f, sunUp) + environment.ambientSky);
                // (All of it gone into that colour before its edge, SiteTerrain::kFar out: the globe round it is that colour too.)
                environment.fogStart = 4000.0f;
                environment.fogEnd = 10500.0f;
            }
            // And the weather thickens it far more: a sandstorm or a blizzard down to a few tens of metres, the fog the
            // colour of what is in the air, the day dimmed under it, and how far anybody can see coming and going with the
            // gusts.
            const SiteMap::Look& look = groundMap.GetLook();
            const Weather::Kind kind = Weather::KindOf(look.weather);
            if (kind != Weather::Kind::None && look.weatherAmount > 0.0f && siteBody->air >= 0.015f)
            {
                const float amount = std::clamp(look.weatherAmount, 0.0f, 1.0f);
                const float thickens = kind == Weather::Kind::Dust ? 0.93f : kind == Weather::Kind::Snow ? 0.93f : kind == Weather::Kind::Ash ? 0.85f : 0.45f;
                const float gust = std::clamp((Weather::GustAt(static_cast<float>(std::fmod(m_campaign.clock, 10000.0))) - 0.4f) / 1.2f, 0.0f, 1.0f);
                // (Down to a blizzard's few tens of metres at its heaviest -- taken on a log scale, as the eye judges distance: at its
                // heaviest a snowfall only came down to three hundred-odd metres, and hardly looked like one: you, 2026-11-16.)
                // (Rain hardly a fog at all: the far hills greyed in a downpour, a kilometre or so, the near ground clear -- you, 2026-11-16:
                // rain should not really have any fog.)
                const float closest = kind == Weather::Kind::Dust ? 45.0f : kind == Weather::Kind::Snow ? 70.0f : kind == Weather::Kind::Ash ? 90.0f : 1100.0f;
                const float heavy = std::pow(amount * thickens / 0.93f, 0.8f) * glm::mix(0.9f, 1.1f, gust);
                const float clearTo = std::max(environment.fogEnd, closest + 1.0f);
                environment.fogEnd = std::max(std::exp(glm::mix(std::log(clearTo), std::log(closest), std::clamp(heavy, 0.0f, 1.0f))), 25.0f);
                environment.fogStart = std::min(environment.fogStart, environment.fogEnd * 0.08f);
                const glm::vec3 lit = environment.ambientSky + environment.sunColor * environment.sunIntensity * 0.25f;
                const glm::vec3 stuff = kind == Weather::Kind::Dust   ? look.ground * glm::vec3(0.9f, 0.82f, 0.7f)
                                        : kind == Weather::Kind::Snow ? glm::vec3(0.8f, 0.83f, 0.87f)
                                        : kind == Weather::Kind::Ash  ? glm::vec3(0.2f, 0.19f, 0.19f)
                                                                      : glm::vec3(0.5f, 0.54f, 0.58f);
                const float thick = amount * thickens;
                // (Snow and dust in the air are lit through: pale, filling the view, not a darkness -- a blizzard was a dark blue murk. By
                // day: at night there is nothing to light it through, and it glowed, brighter than anything round it -- you, 2026-11-29;
                // FIX 764.)
                const float daylight = glm::smoothstep(0.0f, 0.3f, -environment.sunDirection.y);
                const float glows = glm::mix(0.8f, kind == Weather::Kind::Snow ? 2.2f : kind == Weather::Kind::Dust ? 1.5f : 1.0f, daylight);
                environment.fogColor = glm::mix(environment.fogColor, glm::min(stuff * lit * glows, glm::vec3(1.0f)), thick);
                // (And it hangs low, under the cloud it falls from: seen down through from high above, far less of it than along the
                // ground -- coming down, the land and the sea under it were one flat grey sheet until the shuttle was low.)
                if (environment.fogHeight > 1.0f)
                {
                    environment.fogHeight = glm::mix(environment.fogHeight, 380.0f, std::min(thick * 1.6f, 1.0f));
                }
                environment.sunIntensity *= glm::mix(1.0f, 0.4f, thick);
                // (The sky lost in it as the distance is: at its heaviest, nothing of it but the grey.)
                environment.skyHaze = std::min(thick * 1.15f, 1.0f);
            }
            if (atSite)
            {
                // The stars as they lie over the place: the system's sky turned onto the site's (the world's tilt and its day's turn,
                // then the place on it) -- the stars the shuttle dived through, where they were in its windows.
                glm::mat3 bodyToSite;
                glm::vec3 centre;
                float radius = 0.0f;
                if (SiteGlobe(bodyToSite, centre, radius))
                {
                    // The horizon where the world under the land curves away from the eye (the globe, DrawSiteGlobe).
                    // (In doubles: a few metres over a world thousands of kilometres across.)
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
                // High over it, coming down or going back up: less and less of the air over the eye -- the sky darker overhead, the
                // stars, the sun's disc and the worlds in it showing through, as from space a moment before. (The sky went straight to
                // the ground's daylight blue at thirty kilometres up, and the planets, the stars and the sun's disc were gone with it.)
                if (m_cine.Active() && m_mySeat >= 0 && (m_cine.Playing().name == "surface_insertion" || m_cine.Playing().name == "surface_extraction"))
                {
                    environment.skyAbove = std::exp(-std::max(m_renderEye.y - groundMap.Plan().origin.y, 0.0f) / 7000.0f);
                }
                const float high = std::max(m_renderEye.y - groundMap.Plan().origin.y, 1.0f);
                // The land past the site's own, as the dive's last moment had it (SetFarWorld), and the air over it.
                environment.farColor = SiteFarSeen();
                environment.farOffset = SiteFarOffset(groundMap.Seed());
                environment.farHaze.w = siteBody->air >= 0.015f ? 1.0f : 0.0f;
                const bool diving = m_cine.Active() && m_cine.Playing().name == "surface_insertion" && m_mySeat >= 0;
                // (However the eye comes to be high over it -- the ship coming down on its own cutscene, a camera flown up -- not only on
                // the shuttle's dive: from the ship landing, the land stood as a square, a pale plain past it -- you, 2026-11-22.)
                if (diving || high > 150.0f)
                {
                    // High up, the land seen to its rim and fading away there (measured from the site's middle), the globe round it seen
                    // through: on every world. (Faded into a colour meant to be the globe's, its square edge showed against the globe.)
                    {
                        const float rim = glm::smoothstep(150.0f, 900.0f, high);
                        // Looking down from high up is through a good deal less of the haze than looking along the ground (and the
                        // land is a long way off): the fog put out with the height, or from a few kilometres up the whole land was one
                        // flat sheet of the fog's colour, the land coming up out of it only as the shuttle came down.
                        // (Eased in with the height, so it comes on with no step where it begins.)
                        // (Not a fog bank lying on the land, though: that thins with the height as it is (fogHeight, below), the land
                        // under it lost in it from above as it is from in it. Put out with the height, coming down through one the land
                        // was a grey sheet, then all at once clear, then lost in the fog again -- you, 2026-11-22.)
                        const float through = glm::smoothstep(60.0f, 600.0f, high) * (1.0f - glm::smoothstep(0.05f, 0.65f, m_fogginess));
                        environment.fogStart = glm::mix(environment.fogStart, std::max(environment.fogStart, high * 1.5f), through);
                        environment.fogEnd = glm::mix(environment.fogEnd, std::max(environment.fogEnd, high * 6.0f), through);
                        const SitePlan& plan = groundMap.Plan();
                        environment.fogFrom = plan.origin + glm::vec3(plan.size * 0.5f, 0.0f, plan.size * 0.5f);
                        environment.fogFromAmount = rim;
                        // (Just come into its sky, the land made round the site coming up out of that from its middle out.)
                        environment.fogFromReach = diving ? glm::mix(300.0f, 11000.0f, glm::smoothstep(0.0f, 7.0f, m_cine.Time())) : 11000.0f;
                        // And past it, the land the site's comes round to, on to the horizon (far_land.sh): woods, open ground and
                        // bare in patches, the lie of the hills -- not round the sea, which is the sea's own colour all the way.
                        const SiteTerrain::Water water = groundMap.GetLook().water;
                        const bool sea = water == SiteTerrain::Water::Coast || water == SiteTerrain::Water::Island || water == SiteTerrain::Water::Seabed;
                        environment.farLand = sea ? 0.0f : rim;
                    }
                }
            }
            // Clouds, by the weather: a few fair-weather ones on a clear day (more or fewer by the world), a grey lid in fog,
            // rain or snow, low and dark in a storm, ash's heavy and brown-black; little over a dust storm, whose haze is the
            // sky. Fewer the thinner the air, none without it.
            {
                const float gathered = SiteClouds(*siteBody, groundMap, environment);
                const float amount = std::clamp(look.weatherAmount, 0.0f, 1.0f);
                // And under a heavy, dark sky the whole of the day is dimmer and greyer -- the light from above, the sun through
                // it, the air and the haze over the horizon -- not a white sky over a storm.
                // (By the deck's cover -- the painted cloud is thinned for it above -- an overcast sky dim and flat even when its
                // cloud is not dark, the sun hardly through it, and the distance lost sooner in the grey.)
                const float overcast = std::max(environment.deckCover, environment.cloudCover);
                const float gloom = overcast * glm::mix(0.6f, 1.0f, environment.cloudDark);
                environment.ambientSky *= glm::mix(1.0f, 0.38f, gloom);
                environment.ambientGround *= glm::mix(1.0f, 0.42f, gloom);
                environment.sunIntensity *= glm::mix(1.0f, 0.06f, gloom * overcast);
                environment.fogEnd *= glm::mix(1.0f, 0.6f, gloom);
                environment.fogStart = std::min(environment.fogStart, environment.fogEnd * 0.08f);
                const float grey = glm::dot(environment.fogColor, glm::vec3(0.2126f, 0.7152f, 0.0722f));
                environment.fogColor = glm::mix(environment.fogColor, glm::vec3(grey), 0.6f * gloom) * glm::mix(1.0f, 0.45f, gloom);
                environment.skyHaze = std::max(environment.skyHaze, 0.7f * gloom);
                // Fog, by the weather and the place (you, 2026-11-16: tied to the weather, and wherever it fits), coming and going: on a
                // world of fog its banks rolling in and thinning out; rain and snow closing in the distance as they come on, and the
                // fog lying after rain; the damp of the early morning where it is damp -- by the sea, by lakes, in jungle and temperate
                // country -- and a freezing fog on cold mornings; a light haze over damp ground at night. Worked out from the
                // campaign's clock and the place, so everybody has the same.
                {
                    const float hour = LocalHour(*siteSystem, *siteBody, siteRegion);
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
                        foggy = 0.55f + 0.45f * drift; // (its banks rolling in and out)
                    }
                    if (kind == Weather::Kind::Rain)
                    {
                        foggy = std::max(foggy, 0.12f * amount + 0.12f * damp * amount); // (a little mist off wet ground, no more)
                    }
                    else if (kind == Weather::Kind::Snow)
                    {
                        foggy = std::max(foggy, 0.55f * amount);
                    }
                    foggy = std::max(foggy, std::min(damp, 1.0f) * morning * (0.55f + 0.45f * drift));
                    foggy = std::max(foggy, std::min(damp, 1.0f) * night * 0.3f * drift);
                    foggy *= glm::smoothstep(0.03f, 0.3f, siteBody->air) * (groundMap.Terrain().Submerged() ? 0.0f : 1.0f) * FirstDaysClear(m_campaign.clock);
                    if (cv_siteFog.Get() >= 0.0f)
                    {
                        foggy = std::clamp(cv_siteFog.Get(), 0.0f, 1.0f);
                    }
                    if (foggy > 0.01f)
                    {
                        // Down to sixty or seventy metres at its thickest, the colour of fog lit by the sky it is under.
                        // (Taken down on a log scale, as the eye judges distance: half thick, a few hundred metres, not most of the way.)
                        const float thick = glm::smoothstep(0.05f, 0.65f, foggy);
                        const float clearTo = std::max(environment.fogEnd, 66.0f);
                        environment.fogEnd = std::exp(glm::mix(std::log(clearTo), std::log(65.0f), thick));
                        environment.fogStart = std::min(environment.fogStart, glm::mix(environment.fogStart, 2.0f, thick));
                        const glm::vec3 lit = glm::clamp(environment.ambientSky * 1.6f + environment.sunColor * environment.sunIntensity * 0.12f, glm::vec3(0.0f),
                                                         glm::vec3(1.0f));
                        environment.fogColor = glm::mix(environment.fogColor, glm::mix(lit, glm::vec3(glm::dot(lit, glm::vec3(0.333f))), 0.6f), thick * 0.8f);
                        environment.skyHaze = std::max(environment.skyHaze, thick);
                        environment.sunIntensity *= glm::mix(1.0f, 0.45f, thick);
                        // A bank of it lying on the land, a hundred metres or so deep: thinning above that, so a hill stands up out of
                        // it, and from high over it, its top is seen -- the land lost under it -- not the whole sky thick with it.
                        const float bank = glm::mix(500.0f, 90.0f, thick);
                        environment.fogHeight = environment.fogHeight > 1.0f ? std::min(environment.fogHeight, bank) : bank;
                    }
                    m_fogginess = foggy;
                }
                // Amber glass, seen through: further into fog, snow and dust (SuitFit). What is far off anyway is no further.
                environment.fogEnd *= glm::mix(SuitFitOf(LocalPlayerId())[SuitFit::Haze], 1.0f, glm::smoothstep(250.0f, 2000.0f, environment.fogEnd));
                // (The sky closed over, for the stars below: the deck as it is before the fog takes it.)
                const float closedOver = std::max(glm::smoothstep(0.3f, 0.85f, environment.deckCover), kind == Weather::Kind::None ? 0.0f : gathered);
                // The cloud deck lost in the fog with everything else when the fog closes in well under it: drawn over the picture after
                // the fog, it stood dark over a blizzard, the sky seen through the snow (you, 2026-11-16).
                environment.deckCover *= glm::smoothstep(0.08f, 0.45f, environment.fogEnd / std::max(environment.deckBase, 1.0f));
                // And no stars through an overcast at night: under the deck they go as it closes over (above it, coming down, they
                // are all there still).
                const float high = m_renderEye.y - groundMap.Plan().origin.y;
                const float under = 1.0f - glm::smoothstep(environment.deckBase, environment.deckTop, high);
                // (By the deck before the fog took it, and by any weather falling out of it: with the deck gone into a blizzard's or a
                // downpour's grey the stars shone through it -- you, 2026-11-16.)
                environment.stars *= 1.0f - closedOver * under;
                // And the sky's painted cloud -- the deck as seen from under it and far off -- gone as the eye climbs up through the deck
                // (leaving in the shuttle): above it the cloud is the deck below, not still a cloudy sky overhead.
                environment.cloudCover *= under;
                // High over all of it, the weather is down there: the light, the sky and the air along the horizon as they are without it --
                // as the dive had them a moment before, the sky going grey as the shuttle comes down into it.
                const float over = 1.0f - std::sqrt(std::clamp(environment.skyAbove, 0.0f, 1.0f));
                environment.fogColor = glm::mix(environment.fogColor, clearFog, over);
                environment.ambientSky = glm::mix(environment.ambientSky, clearSky, over);
                environment.ambientGround = glm::mix(environment.ambientGround, clearGround, over);
                environment.sunIntensity = glm::mix(environment.sunIntensity, clearSun, over);
            }
            // And lightning: the world under the open sky lit by it, cold and white, for the moment it lasts -- what is under a
            // roof only through its doors and windows (the ambient is the sky's, which a roof keeps out) -- and the sky with it.
            // (Environment::lightning: the renderer adds it to the light from the sky, and the sky draws its own.)
            environment.lightning = m_lightningFlash;
            environment.bolt = m_lightningBolt;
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
            // Set to an hour (day_hour): the sun across the sky from the east at six to the west at eighteen, under the ground at night,
            // and the light of the sky, the ground's and the fog's going with it.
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
                environment.stars = 1.0f - day;
            }
        }
        else if (m_skyAtSite)
        {
            const Environment usual;
            environment.sunDirection = usual.sunDirection;
            environment.sunColor = usual.sunColor;
            environment.ambientSky = usual.ambientSky;
            environment.ambientGround = usual.ambientGround;
            environment.fogColor = usual.fogColor;
        }
        m_skyAtSite = atSite;
        // A cinematic can see further through the fog, and lift the dark a little at the site, for a shot of the place.
        if (m_cine.Active())
        {
            const CinematicSampler sampler = m_cine.Sampler();
            const float fog = sampler.FogScale(m_cine.Time());
            environment.fogStart *= fog;
            environment.fogEnd *= fog;
            if (atSite)
            {
                const float light = sampler.AmbientScale(m_cine.Time());
                environment.ambientSky *= light;
                environment.ambientGround *= light;
                environment.sunIntensity *= light;
            }
        }
        // The fog as asked for, last, over everything above: pushed out at a site (r.site_fog_scale), and set outright anywhere
        // (r.fog_start, r.fog_end, below).
        if (atSite)
        {
            const float scale = std::max(cv_siteFogScale.Get(), 0.01f);
            environment.fogStart *= scale;
            environment.fogEnd *= scale;
        }
    }
    // How light the open air is (for the creatures' eyes: m_openDaylight): the sky's light and the sun's on the ground, by day 1, at
    // night none -- dimmed under a storm.
    m_openDaylight = glm::smoothstep(0.01f, 0.16f, glm::dot(environment.ambientSky, glm::vec3(0.2126f, 0.7152f, 0.0722f)) +
                                                       environment.sunIntensity * std::max(-environment.sunDirection.y, 0.0f) * 0.5f);
    // Turned up or down by hand (F3's Light tab), last.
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
    // How hazy the air is where the eye is, for light to show in (Environment::airHaze): as thick as the fog out at a site --
    // a sandstorm's, a fog's -- and some dust in the air of its buildings; the ship's and the outposts' clean.
    if (m_screen == Screen::Playing && m_facility.Built() && m_facility.Contains(m_renderEye))
    {
        environment.airHaze = glm::mix(0.1f, std::clamp(28.0f / std::max(environment.fogEnd, 1.0f), 0.04f, 1.5f), std::clamp(environment.eyeOutdoors, 0.0f, 1.0f));
    }
    // Under water: the eye below the surface of a site's water. Murk all round in the water's own colour, lit from above,
    // a few metres to see by (further the clearer it is), nothing of the sky -- and everything heard dull through it.
    m_underwater = 0.0f;
    m_viewUnder = 0.0f;
    m_waterline = glm::vec4(0.0f);
    environment.eyeInMedium = 0.0f;
    if (m_screen == Screen::Playing && m_swimWaterSet && m_swimWater.depth(m_renderEye) > 0.0f)
    {
        // (Counted under from a little over the surface worked out here: the surface drawn is the waves laid over a grid, a few
        // centimetres off that between its corners -- the eye in a trough under the crests either side of it was under the water
        // drawn while counted out of it, and saw down through it to the floor as if through air.)
        m_underwater = std::clamp((m_swimWater.SurfaceAt(m_renderEye) + 0.12f - m_renderEye.y) / 0.06f, 0.0f, 1.0f);
        // (The picture under once the whole lens is -- a few centimetres down -- and while the surface crosses it, the line of the water drawn
        // across it by the surface there and how it slopes.)
        const float surface = m_swimWater.SurfaceAt(m_renderEye);
        m_viewUnder = std::clamp((surface - 0.08f - m_renderEye.y) / 0.04f, 0.0f, 1.0f);
        const float over = surface - m_renderEye.y;
        if (m_viewUnder < 0.5f && over > -0.9f)
        {
            constexpr float kAcross = 0.3f;
            const float slopeX = (m_swimWater.SurfaceAt(m_renderEye + glm::vec3(kAcross, 0.0f, 0.0f)) - m_swimWater.SurfaceAt(m_renderEye - glm::vec3(kAcross, 0.0f, 0.0f))) / (2.0f * kAcross);
            const float slopeZ = (m_swimWater.SurfaceAt(m_renderEye + glm::vec3(0.0f, 0.0f, kAcross)) - m_swimWater.SurfaceAt(m_renderEye - glm::vec3(0.0f, 0.0f, kAcross))) / (2.0f * kAcross);
            m_waterline = glm::vec4(over, slopeX, slopeZ, 1.0f);
        }
    }
    // (Or in a dry room of a building on the sea's floor: the sea outside its windows looked out at through the water as from in it,
    // its murk and its dim light -- but the eye in air: none of what being under water does to what is heard and seen close.)
    const bool sealed = m_screen == Screen::Playing && m_facility.Built() && m_facility.Sealed(m_renderEye);
    m_eyeSealed = sealed;
    // In an airlock on the sea's floor with the sea let into it -- or in its doorway, between it and the sea -- the sea itself: as murky
    // and as lit as out in it, the same the moment the outer door is passed and all the way through (you, 2026-11-23: swimming in and
    // out of airlocks, a sudden change in the light, the water clear for a second, and nothing seen out of the door). Counted as a
    // building's stale flood, it was a few metres' murk in there and the open sea's tens out of it, and the doorway between was neither.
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
        // (Or in a building's flood: the same water, but lit by nothing but what little comes down the stairs and the torch --
        // no sky over it to brighten it from above. On the sea's floor, only inside a building: the sea under one, up its moon pool's
        // column, is the sea.)
        float floodSurface = 0.0f;
        bool standing = false;
        if (m_facility.Built())
        {
            m_facility.WaterAt(m_renderEye, floodSurface, &standing);
        }
        const bool flood = m_viewUnder > 0.0f && standing && !inLockout && (sealed || !m_facility.Terrain().Submerged());
        // How deep the eye is in the open sea, and how far the day reaches down through it there: on the sea's floor, the light
        // and the murk round it dimmed by the depth (twelve metres down about a third of the day's; fifty, next to nothing).
        const bool openSea = !flood && m_facility.Terrain().HasWater() &&
                             (m_facility.GetLook().water == SiteTerrain::Water::Coast || m_facility.GetLook().water == SiteTerrain::Water::Island ||
                              m_facility.GetLook().water == SiteTerrain::Water::Seabed);
        // (On the sea's floor, how far under the sea itself -- not under a moon pool's surface a couple of metres up: swum in under a
        // building, the light jumped to the shallows' as the pool's column was come into.)
        const float below = m_facility.Terrain().Submerged() ? std::max(m_facility.Terrain().WaterLevel() - m_renderEye.y, 0.0f)
                                                             : std::max(m_swimWater.SurfaceAt(m_renderEye) - m_renderEye.y, 0.0f);
        const float reach = SiteLightReach();
        const float down = openSea ? std::exp(-below / (reach * 1.3f)) : 1.0f;
        const glm::vec3 lit = flood ? environment.ambientSky * 0.6f + glm::vec3(0.02f)
                                    : (environment.ambientSky + environment.sunColor * environment.sunIntensity * std::max(environment.sunDirection.y * -1.0f, 0.1f) * 0.4f) * down;
        // (Its own deep colour and some of the sky's, as it looks from above: a lake's own colour alone was green under a blue
        // surface.)
        // (But not a fog's: the fog is in the air over the water, not down in it -- only the dimmer day through it. Taken in, a foggy day's
        // pale grey was all through the water: you, 2026-11-22.)
        const float airFog = std::clamp(m_fogginess, 0.0f, 1.0f);
        const glm::vec3 murk = flood ? tint * 5.0f * lit : glm::mix(tint * 5.0f * lit, environment.fogColor * 0.45f * down, 0.45f * (1.0f - airFog));
        environment.fogColor = glm::mix(environment.fogColor, murk, sea);
        environment.fogStart = glm::mix(environment.fogStart, 0.0f, sea);
        // (A flood is still water that has stood a long time, silted: a few metres to see by at most.)
        // (Out in the sea, further than it was -- 5 to 11 m, too murky to see anything in it until it was on you: 9 to 25 now.)
        environment.fogEnd = glm::mix(environment.fogEnd, flood ? 3.0f + clarity * 3.0f : 9.0f + clarity * 16.0f, sea);
        environment.skyHaze = std::max(environment.skyHaze, sea);
        environment.eyeInMedium = m_viewUnder;
        environment.airHaze = std::max(environment.airHaze, 0.8f * m_viewUnder);
        // The sun reaches down dimmed, scattered on the way: its shadows faint down there, not as sharp as in air; the light mostly
        // the water's own glow from above. (The open sea's dimming with depth is each surface's own -- fs_mesh, by waterReach --
        // so not counted twice here; a lake's, murky, here as it always was.)
        environment.sunIntensity *= glm::mix(1.0f, openSea ? 0.6f : 0.3f * std::exp(-below / std::max(clarity * 2.0f, 0.5f)), sea);
        environment.ambientSky = flood ? environment.ambientSky : glm::mix(environment.ambientSky, (environment.ambientSky * 0.6f + murk * 0.8f) * (openSea ? down : 1.0f), sea);
        environment.ambientGround *= openSea ? glm::mix(1.0f, down, sea) : 1.0f;
        // A storm's lightning seen from down there: what of the flash comes down through the water -- a faint brightening, not the
        // whole of the water lit at once.
        environment.lightning *= glm::mix(1.0f, openSea ? down * 0.5f : 0.2f, sea);
    }
    app.GetAudio().SetSubmerged(m_underwater);
    environment.exposure = cv_exposure.Get();
    environment.contrast = cv_contrast.Get();
    // The prints in soft ground near the eye, for the ground to be drawn pressed in by them.
    m_footprints.Gather(environment, eyePosition, m_campaign.clock);
    laps.Mark("Update: sky, weather");

    // The finishing pass. Fear: something close and after you, or with hold of you, closes the edges
    // of the picture in and drains it, and it lets go slowly.
    {
        PostProcess::Settings& post = app.GetPostProcess().GetSettings();
        post.enabled = cv_post.Get();
        post.ambientOcclusion = std::clamp(cv_ambientOcclusion.Get(), 0.0f, 1.0f);
        post.fogStart = m_scene.GetEnvironment().fogStart;
        post.fogEnd = m_scene.GetEnvironment().fogEnd;
        post.projection = projection;
        post.view = view;
        // The air thick with the weather out there: not indoors, not under water -- but from the shuttle's cabin, out past its walls:
        // the storm seen through its windows, as thick as from the ramp (it was clear from in there, and thick the moment one stepped out).
        {
            const Weather::Air& air = m_weather.AirNow();
            const bool cabin = m_screen == Screen::Playing && m_facility.Built() && m_facility.Shuttle().Aboard(m_renderEye);
            post.air = air.thickness * std::max(cv_weatherAir.Get(), 0.0f) * (cabin ? 1.0f : std::clamp(m_eyeOutdoors, 0.0f, 1.0f)) * (1.0f - m_viewUnder);
            post.airFrom = cabin ? 3.0f : 0.0f;
            post.underwater = m_viewUnder;
            // Water on the visor (you, 2026-11-22: make it look more wet at the surface): coming up out of the water it streams with it,
            // running off over a few seconds; out in rain, a few drops always. (Under, none: the lens is in it.)
            {
                m_wetLens = m_underwater > 0.5f ? 1.0f : std::max(m_wetLens - deltaSeconds / 5.0f, 0.0f);
                float rain = 0.0f;
                if (m_screen == Screen::Playing && m_facility.Built() && m_facility.Contains(m_renderEye))
                {
                    const SiteMap::Look& look = m_facility.GetLook();
                    rain = Weather::KindOf(look.weather) == Weather::Kind::Rain && !cabin ? std::clamp(look.weatherAmount, 0.0f, 1.0f) * std::clamp(m_eyeOutdoors, 0.0f, 1.0f) : 0.0f;
                }
                // (None in a cutscene: the camera filming it is not your visor -- you, 2026-11-22.)
                post.wetLens = m_viewUnder > 0.5f || CinematicFilmed() ? 0.0f : std::max(m_wetLens, rain * 0.2f);
            }
            // At the surface, the water's line across the picture, and the murk below it as it is seen from under it.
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
        // (A test's deck over whatever site this is, the bare test map too, whatever its world's weather: site_deck.)
        if (m_deckPreview.x >= 0.0f && m_map == MapChoice::Facility)
        {
            environment.deckCover = m_deckPreview.x;
            environment.deckBase = m_deckPreview.y;
            environment.deckTop = m_deckPreview.y + m_deckPreview.z;
            environment.deckDensity = m_deckPreview.w;
        }
        // The cloud deck over a site (none anywhere else): lit by the sun and the sky as they are there, drifting with a light wind,
        // closing over past where the site's land is made.
        {
            const Environment& seen = m_scene.GetEnvironment();
            // (Or round an outpost the ship stands at -- and filmed taking off from it or setting down on it.)
            const bool overOutpost = m_map == MapChoice::Ship && m_campaignOpen && (ShipLanded() || GroundCinematic()) && m_outpostGround.Built() && cv_clouds.Get();
            const bool overSite = (m_map == MapChoice::Facility && m_facility.Built() && cv_clouds.Get()) || overOutpost;
            const SiteMap& deckOver = overOutpost ? m_outpostGround : m_facility;
            // (Not from under the water, where the deck was drawn through the surface. There from the first moment over the site -- the
            // burning air, which records its own distance, is never drawn over by it -- not thinned away until the fire died and then
            // appearing.)
            // (Nor from a dry room on the sea's floor: drawn wherever nothing else was, it filled the top of every window down there with
            // pale cloud over the murk -- FIX 832.)
            post.cloudCover = overSite && m_viewUnder < 0.5f && !m_eyeSealed ? seen.deckCover : 0.0f;
            // (Its heights over the site's own ground, wherever on a world that is.)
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
            post.cloudFlash = seen.lightning;
            post.cloudBoltYaw = seen.bolt.x;
            // Its shadows on the land under it, wherever the deck is over the place (seen from under the water too: the sun on the
            // land is kept off by it all the same).
            m_scene.GetEnvironment().deckShadow = glm::vec4(post.cloudBase, post.cloudTop, overSite ? seen.deckCover : 0.0f, post.cloudDrift);
            {
                glm::mat3 bodyToSite;
                glm::vec3 centre;
                float radius = 0.0f;
                post.cloudWorldRadius = SiteGlobe(bodyToSite, centre, radius) ? radius : 0.0f;
            }
        }
        // (No picture kept and dissolved out of between the shuttle climbing away from the site and its coming in under the ship: a
        // cut from the one shot to the next, as between any two. Dissolved, the two were on the screen at once for a second and
        // more -- you, 2026-12-01: a frame that lingers, double.)
        // The air burning round the shuttle going in (UpdatePlasma): how hard, and the way it flies in the picture.
        {
            post.fire = glm::length(m_plasmaFlying) > 0.5f ? m_plasmaHeat * m_plasmaHeat : 0.0f;
            const glm::vec4 clip = projection * view * glm::vec4(m_plasmaFlying, 0.0f);
            post.fireFrom = clip.w > 1.0e-4f ? glm::vec3(clip.x / clip.w, clip.y / clip.w, 1.0f) : glm::vec3(0.0f, -1.6f, 1.0f);
        }
        // Where the sun is in the picture, for its flare: its direction, a point at no distance at all, through the camera.
        {
            const glm::vec4 clip = projection * view * glm::vec4(-m_scene.GetEnvironment().sunDirection, 0.0f);
            post.sunAhead = clip.w > 1.0e-4f ? glm::vec3(clip.x / clip.w, clip.y / clip.w, 1.0f) : glm::vec3(0.0f);
            post.lensFlare = std::max(cv_lensFlare.Get(), 0.0f);
        }
        // Editing a cinematic, the picture is in the editor's preview: the whole of it, smaller.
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

    // The flashlight, carried at the shoulder rather than screwed to the eye.
    //
    // A torch held in the hand is the honest version and it is also the one that fights everything
    // else: the hand moves with the weapon, the weapon moves with the wall corrections, and the beam
    // would swing around the room every time the gun was nudged. Carried near the eye it points
    // roughly where the player is looking, which is what anybody wants from a torch.
    //
    // "Roughly", because it does not point exactly there. A torch is a thing with weight held in a
    // hand on the end of an arm, and none of that turns at the speed of a wrist on a mouse. The beam
    // trails the view and catches up, which is most of what makes a light read as carried rather
    // than as a property of the camera -- and in a dark room it is the difference between a beam
    // that sweeps a wall and a spot that is simply always in the middle of the screen.
    //
    // Offset down and to the side so the beam has some parallax against the walls: exactly on the
    // eye, every surface is lit face-on and the room reads flat.
    {
        PunctualLight& torch = environment.lights[0];
        // Not while dead, and not while looking out of somebody else's head.
        //
        // Spectating puts the camera at the spectated player's eye, and this light is placed from
        // that eye -- so a dead player's own torch was being hung on the person they were watching,
        // on top of that person's torch, at the same place and pointing the same way. Two lights in
        // one spot is twice the brightness, which is what "when you die it stacks your flashlight
        // when spectating" was. A corpse does not hold a torch.
        // Nor while a cinematic has the camera: hung on its eye, the torch lit the shot.
        const bool torchLit = m_torchOn && SuitWorn(LocalPlayerId()) && m_screen == Screen::Playing &&
                              m_player.State().alive && m_spectating < 0 && !CinematicFilmed();
        if (SuitLockerLamps(torch, environment.lights[1]))
        {
            // At the suit locker: its own lamps on the suit, in the torch's place and the muzzle flash's.
        }
        else if (DroneLamp(torch))
        {
            // Dead and driving a drone: the lamp on its mast, in the torch's place.
        }
        else if (torchLit)
        {
            // Held by the player, not by the camera: in third person the camera is behind them, and a torch hung on it lit
            // their own back white and everything round them.
            glm::vec3 torchEye = eyePosition;
            glm::vec3 torchForward = eyeForward;
            if (m_cameraMode == CameraMode::ThirdPerson)
            {
                const float pitch = m_lookPitch;
                torchEye = m_body.GetPose().GlobalPosition(m_body.Rig().head);
                torchForward = {std::sin(m_lookYaw) * std::cos(pitch), std::sin(pitch), -std::cos(m_lookYaw) * std::cos(pitch)};
            }
            // Straight up or straight down leaves no sideways direction to offset along, and
            // normalising that zero vector would put the torch at NaN and take the whole frame's
            // shading with it. The offset simply goes away at the poles, which is where it matters
            // least: the beam is on the floor or the ceiling and has no wall to rake across.
            const glm::vec3 across = glm::cross(torchForward, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 right =
                glm::length(across) > 1e-3f ? glm::normalize(across) : glm::vec3(0.0f);

            // Aimed where the view is, every frame (you, 2026-11-16: turn it to where you are looking -- a lamp worn on the head, not one
            // swinging after the view on an arm, which left it lighting where you had been looking).
            // Aimed in at what is in the middle of the view, from where it is held to the side: so the spot is round the
            // crosshair on whatever wall it is looking at, not always a hand's width off it.
            // (Up close to a mission device, held up by the face: from out at arm's length its spot was a coin on the board.)
            float ahead = cv_torchRange.Get();
            float nearest = ahead;
            // (Through any window: its glass is not what is lit.)
            const auto past = [&](const glm::vec3& from, float reach, const auto& cast)
            {
                float gone = 0.0f;
                for (int pane = 0; pane < 4; ++pane)
                {
                    const RayHit hit = cast(from + torchForward * gone, reach - gone);
                    if (!hit)
                    {
                        return reach;
                    }
                    if (!m_facility.IsGlass(hit.body))
                    {
                        return gone + hit.distance;
                    }
                    gone += hit.distance + 0.03f;
                    if (gone >= reach)
                    {
                        return reach;
                    }
                }
                return gone;
            };
            nearest = past(torchEye, ahead, [&](const glm::vec3& from, float reach) { return m_app->GetPhysics().RayCastStatic(from, torchForward, reach); });
            ahead = nearest < ahead ? std::max(nearest, 2.5f) : ahead;
            // (And anything else in front of it -- a door, a locker, a crate, a note's board: only the level counted, so a door a hand
            // away was lit as if the wall behind it were what was near. From a little in front of the eye, clear of its own body.)
            nearest = std::min(nearest, 0.3f + past(torchEye + torchForward * 0.3f, nearest, [&](const glm::vec3& from, float reach) { return m_app->GetPhysics().RayCast(from, torchForward, reach); }));
            // (And the others: a player stood in front of it took the whole beam at full strength and shone -- you, 2026-12-01.)
            nearest = std::min(nearest, NearestAvatarAlong(torchEye, torchForward, nearest));
            // Held out in front -- but never past what is nearer than that: there, the light was behind what it lit, and went out (you,
            // 2026-12-01). Kept a little short of it.
            constexpr float kClearOf = 0.3f;
            const float heldOut = std::clamp(std::min(nearest, m_torchNear > 0.0f ? m_torchNear : nearest) - kClearOf, 0.05f, cv_torchReach.Get());
            const float aside = heldOut / cv_torchReach.Get();
            const glm::vec3 held = torchEye + torchForward * heldOut + (right * 0.10f - glm::vec3(0.0f, 0.10f, 0.0f)) * aside;
            const glm::vec3 lens = glm::mix(held, torchEye + glm::vec3(0.0f, 0.06f, 0.0f) - torchForward * 0.1f, DeviceOpen() ? m_deviceBlend : 0.0f);
            // (How close what it lights is, eased: up close, a bright light falling off as the square of the distance turned whatever it
            // was on -- a sign, a note, a label -- to white. Dimmed as it nears, as eyes and cameras do: you, 2026-11-29; FIX 764.)
            m_torchNear = m_torchNear <= 0.0f ? nearest : glm::mix(m_torchNear, nearest, std::min(m_lastFrameSeconds * 6.0f, 1.0f));
            // (Eased to, not jumped to: the view's middle passing the edge of a pillar, from the wall beyond to the pillar and back,
            // swung the beam across by the width of the hand it is held in -- it snapped to the pillar: you, 2026-11-17.)
            m_torchAhead = m_torchAhead <= 0.0f ? ahead : std::exp(glm::mix(std::log(m_torchAhead), std::log(ahead), std::min(m_lastFrameSeconds * 3.0f, 1.0f)));
            const glm::vec3 toward = torchEye + torchForward * m_torchAhead - lens;
            const glm::vec3 wanted = glm::length(toward) > 1e-3f ? glm::normalize(toward) : torchForward;

            // Ahead of the weapon, not level with the eye.
            //
            // A light beside the eye has the player's own rifle a hand span in front of its lens and
            // square in the middle of its beam, and an inverse square at that range blows the weapon
            // to white however the falloff is softened. Real weapon lights are clamped near the
            // muzzle for exactly this reason: put the source past the thing you are holding and the
            // thing you are holding stops being the brightest object in the room.
            torch.position = lens;
            torch.direction = wanted;
            torch.color = glm::vec3(1.0f, 0.97f, 0.88f);
            // (Up close to a device, a hand's breadth off it rather than across a room: a fraction of the light is plenty.)
            // (Gently, and never below about a third: as the square of the distance it all but went out a metre from a wall, and felt
            // broken -- you, 2026-11-30; FIX 798.)
            // Dimmed as the square of how far the lens is from what it lights, inside a metre and a half: so the spot stays as bright
            // up close as across a room, rather than going white on a wall (you, 2026-12-01). (Measured from the lens, drawn back above,
            // not the eye: from the eye, with the lens out near the wall, it all but went out -- FIX 798.)
            const float toLit = std::max(m_torchNear - heldOut, kClearOf);
            const float closeness = std::clamp((toLit * toLit) / (1.5f * 1.5f), 0.03f, 1.0f);
            torch.intensity = cv_torchIntensity.Get() * TorchStrength() * (glm::mix(1.0f, 0.05f, DeviceOpen() ? m_deviceBlend : 0.0f)) * closeness;
            torch.range = cv_torchRange.Get();
            torch.innerAngle = cv_torchInner.Get();
            torch.outerAngle = cv_torchOuter.Get();
            // The suit's lamp, as fitted (Phase 9): brighter and further; a wider beam; then a second beside it.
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

    // And the flash throws light, which is most of what sells it.
    //
    // A muzzle flash that does not light anything is a picture stuck on the end of the barrel: the
    // room stays exactly as dark as it was while a fire the size of a fist burns in the middle of
    // it. One frame of a wall, a hand and the ceiling lit from below is worth more than any amount
    // of work on the shape, and in a dark corridor it is the only thing that tells you where you
    // are.
    //
    // A bulb rather than a cone -- an explosion at the crown throws light everywhere, including back
    // down the weapon and onto the player's own arms. Short range, because it is small and brief;
    // very bright, because for the moment it exists it is the brightest thing in the level.
    {
        PunctualLight& flash = environment.lights[1];
        // Only while there is somebody alive holding a weapon to flash. A player killed in the moment
        // after firing left the flash at whatever brightness it had reached, and it stayed there for
        // good -- a light burning on the floor where the weapon fell.
        const float strength = m_body.MuzzleFlashStrength();
        if (strength > 0.001f && m_screen == Screen::Playing && m_player.State().alive && m_body.HasWeapon() && m_suitLockerBlend <= 0.0f)
        {
            flash.position = m_body.MuzzlePoint();
            flash.direction = glm::vec3(0.0f, -1.0f, 0.0f);
            flash.color = glm::vec3(1.0f, 0.86f, 0.62f);
            flash.intensity = cv_flashIntensity.Get() * strength;
            flash.range = cv_flashRange.Get();
            flash.innerAngle = 180.0f;
            flash.outerAngle = 180.0f;
            // (Its brightness held from climbing within most of a metre: it burns a hand span from the weapon, and held only within a
            // third of a metre it put three hundred times its own on the weapon and the ground under it -- a blaze whose bloom washed over
            // the whole picture, the dark land to its horizon lit up by every shot.)
            flash.sourceRadius = 0.9f;
        }
        else if (m_suitLockerBlend <= 0.0f)
        {
            flash.intensity = 0.0f;
        }
    }

    // And everybody else's torches and muzzle flashes, into whatever slots are left.
    //
    // Without this, a light is visible only to the player carrying it. Two people standing in the
    // same dark room saw two different rooms: each one's own torch lit the walls for them and for
    // nobody else, and a shot fired beside you lit nothing. That is the largest way two machines
    // disagreed about what the world looks like, and none of it was the renderer -- the lights were
    // simply never in anybody else's scene.
    //
    // There are four slots and up to seven things that want one, so they compete. The score is what
    // a light actually contributes at the eye -- its brightness over the square of how far away it
    // is -- which puts your own torch first by a mile, because it is at the eye, and picks the
    // nearest of everybody else's after that. Cutting the faintest is the one choice that cannot be
    // noticed.
    {
        struct Candidate
        {
            PunctualLight light;
            float score = 0.0f;
        };
        std::vector<Candidate> candidates;
        const auto consider = [&](const PunctualLight& light)
        {
            if (light.intensity <= 0.0f || light.range <= 0.0f)
            {
                return;
            }
            const float distance = glm::length(light.position - eyePosition);
            candidates.push_back({light, light.intensity / std::max(distance * distance, 0.05f)});
        };

        // The two already filled in above keep their meaning; they are re-entered here so they
        // compete on the same terms as everyone else's rather than being special.
        consider(environment.lights[0]);
        consider(environment.lights[1]);

        for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
        {
            if (avatar == nullptr || !avatar->built || !avatar->state.alive)
            {
                continue;
            }
            if (avatar->torchOn && !CinematicFilmed())
            {
                // From their eye, pointing where they are looking. Not eased the way the local one
                // is: that easing is about the weight of a thing held in your own hand, and from
                // outside it is a beam that already lags behind their head by a network round trip.
                const glm::vec3 forward = avatar->view.Forward();
                // (Sitting: from the seat's eye here, the shuttle carrying it as it is carried on this machine -- not from where they last
                // stood as the host had them, which, carried down to a site, could be back up in the ship: you, 2026-11-22, the torches
                // of the others sitting did not show.)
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
                // (Out past their hands, its source small: a hand's breadth in front of them with a source as big as the local torch's,
                // it lit their own arms, rifle and chest as a glow -- every player with a torch on seemed to shine: you, 2026-11-30; FIX 822.)
                PunctualLight torch;
                torch.position = from + forward * std::max(cv_torchReach.Get(), 1.15f);
                torch.direction = forward;
                torch.color = glm::vec3(1.0f, 0.97f, 0.88f);
                torch.intensity = cv_torchIntensity.Get();
                torch.range = cv_torchRange.Get();
                torch.innerAngle = cv_torchInner.Get();
                torch.outerAngle = cv_torchOuter.Get();
                torch.sourceRadius = std::min(cv_torchSourceRadius.Get(), 0.2f);
                consider(torch);
            }

            const float strength = avatar->body.MuzzleFlashStrength();
            if (strength > 0.001f && avatar->body.HasWeapon())
            {
                PunctualLight flash;
                flash.position = avatar->body.MuzzlePoint();
                flash.direction = glm::vec3(0.0f, -1.0f, 0.0f);
                flash.color = glm::vec3(1.0f, 0.86f, 0.62f);
                flash.intensity = cv_flashIntensity.Get() * strength;
                flash.range = cv_flashRange.Get();
                flash.innerAngle = 180.0f;
                flash.outerAngle = 180.0f;
                // (Its brightness held from climbing within most of a metre: it burns a hand span from the weapon, and held only within a
            // third of a metre it put three hundred times its own on the weapon and the ground under it -- a blaze whose bloom washed over
            // the whole picture, the dark land to its horizon lit up by every shot.)
            flash.sourceRadius = 0.9f;
                consider(flash);
            }
        }

        // Everybody else's drone lamps.
        for (const auto& [owner, proxy] : m_remoteDrones)
        {
            if (proxy.Active() && proxy.lightOn && !proxy.Disabled())
            {
                PunctualLight lamp;
                DroneLampFor(proxy, lamp);
                consider(lamp);
            }
        }

        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.score > b.score; });

        // And the level's own lamps, lit or flickering or not at all, for each surface to choose from -- troubled by any creature
        // creeping near them (stalking, lying in wait, luring): a tell, and a fright.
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
        // A door swinging changes what the lamps round it can see: theirs are drawn again while it moves, and
        // once more when it has stopped, so the last drawing is of the door where it came to rest.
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
        for (PunctualLight& lamp : environment.sceneLights)
        {
            lamp.intensity *= std::max(cv_lampScale.Get(), 0.0f);
        }
        GatherItemLights(environment.sceneLights);
        GatherShuttleLights(environment.sceneLights, deltaSeconds);
        // Only the lamps whose light reaches anywhere near the eye, the nearest first. An outpost has hundreds out across it: all
        // of them were lit for every pixel round them, more than the lighting takes (the rest left out as they came, near ones
        // too), and every pixel paid for lamps a quarter of a mile off -- the frame rate fell at outposts, most of all with the
        // rain's work on top. (Their lamps' own glow is drawn whatever: it is their light on things that is left off, far off.)
        {
            // (Out to a quarter of a kilometre, and faded out over the last part of it rather than gone at a line: at a hundred and
            // fifty metres a lit doorway, a corner, went dark all at once as you walked away -- you, 2026-11-23; FIX 725.)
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
    }

    // Behind everything: the dark, or under water the water's own murk (the sky is not drawn there) -- and from a dry room on the
    // sea's floor, out of its windows.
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

    // What the player can reach, decided by where they are looking rather than by proximity -- and nothing at all dead (a
    // drone or a spectator is not where the body is, and cannot pick anything up).
    // Up close to a mission device, it is the pointer that works it (UpdateDevice), and nothing else is offered.
    laps.Mark("Update: finish, lights");
    UpdateDevice(deltaSeconds);
    if (m_hidingSpot >= 0 || !m_player.State().alive || DeviceOpen() || m_mySeat >= 0)
    {
        m_interactions.ClearFocus();
    }
    else
    {
        const PlayerView& playerView = m_player.View();
        // (The shuttle's console only from aboard it: from out on the pad its prompt came through the hull.)
        m_missionProps.Reach(m_interactions, m_facility.Shuttle().Aboard(playerView.eyePosition));
        m_interactions.UpdateFocus(m_scene, app.GetPhysics(), playerView.eyePosition,
                                   playerView.Forward());
    }

    laps.Mark("Update: reach");
    AgeTracers(deltaSeconds);
    // Marks left on anything the physics moves go where it goes.
    FollowBulletHoles();
    // Beacons and the lobby, out and in. Here rather than on the browser screen because the outgoing half belongs
    // to a running game: somebody hosting has to stay findable after they go in, which is exactly
    // when the screen that would have ticked it has stopped being drawn.
    UpdateDiscovery(deltaSeconds);
    // Before the voice and the rest: while a key is being rebound, that key press belongs to the
    // settings screen and to nothing else.
    UpdateRebinding();
    UpdateVoice(deltaSeconds);
    UpdateMicrophoneTest(deltaSeconds);
    UpdateSounds(deltaSeconds);
    laps.Mark("Update: net, sound");
    SyncDynamicProps();
    UpdateCreatureVisuals(deltaSeconds);
    UpdateFlares(deltaSeconds);
    laps.Mark("Update: creatures, props");
    app.GetSceneRenderer().SetWireframe(cv_wireframe.Get());

    // Occlusion settings, pushed every frame rather than when they change, so the console and the
    // graphics page move the same numbers and neither has to tell the renderer it did.
    ShadowSettings& shadows = app.GetSceneRenderer().Shadows();
    // (Not from high over the ground -- coming down to a site: the maps reach a few hundred metres round the eye, and from up there
    // their square was seen drawn on the land below, filling in as it came up.)
    const float high = m_map == MapChoice::Facility && m_facility.Built() ? m_renderEye.y - m_facility.Terrain().Height(m_renderEye.x, m_renderEye.z) : 0.0f;
    // (Nor with no sun to cast them: down at night, or lost behind an overcast -- their maps cost a good part of a frame for shadows
    // nobody could see.)
    const Environment& lit = m_scene.GetEnvironment();
    const bool sunCasts = lit.sunDirection.y < -0.01f && lit.sunIntensity > 0.08f;
    shadows.sunEnabled = cv_sunShadows.Get() && high < 260.0f && sunCasts;
    shadows.skyEnabled = cv_skyShadows.Get();
    app.GetSceneRenderer().SetLampShadowsEnabled(cv_lampShadows.Get());
    shadows.distance = std::clamp(cv_shadowDistance.Get(), 10.0f, 160.0f);
    shadows.indoorLight = std::clamp(cv_indoorLight.Get(), 0.0f, 1.0f);
    shadows.sunBias = cv_sunShadowBias.Get();
    shadows.sunNormalOffset = cv_sunShadowOffset.Get();
    shadows.skyBias = cv_skyShadowBias.Get();
    shadows.skyNormalOffset = cv_skyShadowOffset.Get();
    shadows.spotEnabled = cv_spotShadows.Get();
    shadows.debugView = std::clamp(cv_occlusionDebug.Get(), 0, 4);
    app.SetEntityCount(m_scene.EntityCount());
}

void PredationGame::SpawnProp(bool sphere, float impulse)
{
    PhysicsWorld& physics = m_app->GetPhysics();

    const glm::vec3 origin = m_cameraMode == CameraMode::Fly ? m_camera.position : m_player.View().eyePosition;
    const glm::vec3 forward = m_cameraMode == CameraMode::Fly ? m_camera.Forward() : m_player.View().Forward();

    Transform transform;
    // Spread successive props over a small grid: dropping several into the same point leaves them
    // deeply interpenetrating, and the separation impulse flings them across the map.
    //
    // Counted from the middle of the grid, so the first one lands where the view is pointing. It
    // used to start in a corner, which put a single dropped ball most of a metre to the side and
    // most of a metre closer than it was asked for -- under the gun, out of sight.
    const int index = static_cast<int>(m_props.size());
    const int cell = (index + 4) % 9;
    constexpr float spread = 0.9f;
    const glm::vec3 jitter{static_cast<float>(cell % 3 - 1) * spread,
                           static_cast<float>(index / 9) * spread,
                           static_cast<float>(cell / 3 - 1) * spread};
    transform.position = origin + forward * 2.5f + jitter;

    const BodyHandle body = sphere
                                ? physics.CreateSphere(kPropRadius, transform, BodyMotion::Dynamic, 400.0f)
                                : physics.CreateBox(glm::vec3(kPropSize * 0.5f), transform,
                                                    BodyMotion::Dynamic, 400.0f);
    if (!body.IsValid())
    {
        m_app->GetConsole().PrintError("Could not create a physics body for the prop");
        return;
    }
    physics.SetLinearVelocity(body, forward * impulse);

    const Entity entity = m_scene.CreateMeshEntity("prop", transform,
                                                   sphere ? m_propSphereMesh : m_propBoxMesh, kPropMaterial);
    m_props.push_back(DynamicProp{entity, body});
}

void PredationGame::ClearProps()
{
    PhysicsWorld& physics = m_app->GetPhysics();
    for (const DynamicProp& prop : m_props)
    {
        physics.DestroyBody(prop.body);
        m_scene.Destroy(prop.entity);
    }
    m_props.clear();
}

void PredationGame::SyncDynamicProps()
{
    PhysicsWorld& physics = m_app->GetPhysics();
    for (const DynamicProp& prop : m_props)
    {
        Transform* transform = m_scene.GetTransform(prop.entity);
        if (transform != nullptr && physics.IsValid(prop.body))
        {
            *transform = physics.GetTransform(prop.body);
        }
    }
}

void PredationGame::OnRender()
{
    Application& app = *m_app;

    // Inventory icons are drawn into their own offscreen target before the world is. It happens on
    // one frame only, because items do not change; the reserved view ids sort ahead of the UI that
    // samples the result.
    m_itemIcons.Render(app.GetSceneRenderer(), app.GetMeshes());

    // The editor draws its own scene. The level is not behind it, which is the point of it being a
    // place rather than a mode: a model is judged against an empty floor.
    if (m_screen == Screen::Editor)
    {
        // The panel first, into its own target: its view id sorts ahead of everything on screen, so
        // what the UI samples this frame is this frame's picture rather than the last one's.
        app.GetSceneRenderer().SetHiddenRegions({});
        RenderEditorFirstPerson();
        // (None of the world's places left out of it: the testing area round the world's middle, hidden whenever the world's eye was
        // far from it, hid the editor's model, its body and its floor, which stand at the middle too -- you, 2026-11-30: the model
        // editor renders nothing; FIX 827. Cleared above, for its panel too.)
        app.GetSceneRenderer().Draw(Renderer::kViewMain, m_editorScene, app.GetMeshes(),
                                    m_camera.position);
        DrawDebugOverlays();
        return;
    }

    // A new frame for the planets: at most one more strip of one body's face baked (PlanetRenderer).
    m_planets.NewFrame();
    // The system map into its own target, before the UI that shows it.
    RenderSystemMap();
    // Over the whole screen, its own picture: the world behind it is not drawn. (Standing at an outpost the world went on being
    // drawn in full under the map -- four times what the map itself costs, a frame of 15 ms where the map alone is 1.5.)
    if (m_mapOpen && m_campaignOpen && m_planets.IsValid() && m_screen == Screen::Playing)
    {
        DrawDebugOverlays();
        return;
    }

    const glm::vec3 viewPosition = m_renderEye;
    // Depth from the sun and depth from overhead, both fitted around the eye, before anything is
    // shaded. This is where a room with a roof on it becomes dark: nothing declares it dark, the
    // roof is simply between it and the sky.
    PRED_PROFILE_SCOPE("Render: submit");
    // (Flying in the shuttle: the shadows its own.)
    const bool carried = m_cine.Active() && m_mySeat >= 0 && m_cameraMode == CameraMode::FirstPerson && SeatShuttle().Built();
    app.GetSceneRenderer().SetShadowAnchor(carried ? SeatShuttle().Shown().position : glm::vec3(0.0f));
    app.GetSceneRenderer().RenderShadows(Renderer::kViewSunShadow, Renderer::kViewSunNearShadow, Renderer::kViewSunFarShadow, Renderer::kViewSkyShadow,
                                         Renderer::kViewSpotShadow, m_scene, app.GetMeshes(),
                                         viewPosition);

    // And the mirrors, which is the world drawn a second time from a camera reflected across their
    // plane. Skipped entirely when the eye is behind them or too far away to see one: this is a
    // whole extra pass over the scene, and it is worth nothing at all from the wrong side.
    //
    // The near limit is generous rather than tight. A mirror going flat as you back away from it is
    // far more noticeable than a mirror you cannot make out, so this is set to where the panels are
    // a few pixels across rather than to where the reflection stops being informative.
    app.GetSkyRenderer().SetBrightness(cv_skyBrightness.Get());
    // (The air far off the very colour the sky is over the horizon: no line between them.)
    if (Environment& air = m_scene.GetEnvironment(); air.farHaze.w > 0.0f)
    {
        air.farHaze = glm::vec4(app.GetSkyRenderer().Horizon(air), air.farHaze.w);
    }
    const float inFront =
        glm::dot(viewPosition, glm::vec3(TestMapSpec::kMirrorPlane)) + TestMapSpec::kMirrorPlane.w;
    // Only in the testing area, where the mirrors are: their plane runs on for ever, and the ship -- a long way from them but
    // close in front of the plane -- drew the whole world a second time for nothing.
    // At a site, the nearest of its buildings' mirrors the eye is in front of and looking towards (SiteMap::Mirrors): the room drawn
    // again across its plane, and it shows it -- the others, in other planes, their haze. (One plane a frame: a pass of the world each.)
    glm::vec4 siteMirror{0.0f};
    if (cv_reflections.Get() && m_facility.Built() && m_screen == Screen::Playing)
    {
        const glm::vec3 forward = -glm::vec3(glm::inverse(app.GetRenderer().ViewMatrix())[2]);
        // (Out to sixteen metres, at a slant too, and whichever is most nearly where the eye looks, not only the nearest: seen across
        // a room or through a doorway a mirror was left blank -- you, 2026-11-23.)
        const float reach = std::min(cv_reflectionDistance.Get(), 16.0f);
        float best = 1.0e9f;
        for (const auto& [centre, axis] : m_facility.Mirrors())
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
            best = score;
            // (Across its face, a few millimetres out from its middle: the box is a sliver.)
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
        // Explicitly, rather than by leaving it alone: a stale reflection from wherever the camera
        // was standing last time it saw one is worse than no reflection at all.
        app.GetSceneRenderer().NoReflection();
    }
    // The sky behind the world, where none of it is (the world is drawn first: Renderer::kViewMain), and the bodies in it --
    // From under water, what is behind everything is the water (and from a room on the sea's floor, its windows on the sea): the sky's
    // pass draws its murk there instead (Environment::fogBehind), finished as the world is, and none of the bodies.
    app.GetSkyRenderer().Draw(Renderer::kViewSky, m_scene.GetEnvironment(), app.GetRenderer().ViewMatrix(), app.GetRenderer().ProjectionMatrix(), true);
    if (!m_scene.GetEnvironment().fogBehind)
    {
        DrawSpaceBodies();
        DrawSiteGlobe();
    }
    app.GetSceneRenderer().SetCullFrustum(app.GetRenderer().ProjectionMatrix() * app.GetRenderer().ViewMatrix());
    // Out in space the camera sees for kilometres, and the site and the testing area are only one or two away: not in
    // the picture, only the ship and what is round it (the shuttle leaving showed the site hanging in space behind it).
    if (m_skyInShip)
    {
        app.GetSceneRenderer().SetDrawRegion(m_renderEye, 1200.0f);
    }
    // And each place drawn only to an eye near it -- the site (within a couple of kilometres, at any height: the shuttle coming
    // down), the ship and the ground round it where it stands, the testing area -- not the others, which are kilometres off
    // across the one world, with their ground, trees, grass and buildings; nor their shadows.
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
            // (Further while the shuttle is coming down to it or going up from it: its run in begins forty-odd kilometres out, and the
            // land was not there under it at all until it was within a couple of them.)
            far(low, high, m_map == MapChoice::Facility && m_cine.Active() ? 60000.0f : 2500.0f);
        }
        {
            glm::vec3 low = ShipSpec::kOrigin - glm::vec3(500.0f);
            glm::vec3 high = ShipSpec::kOrigin + glm::vec3(500.0f);
            if (m_outpostGround.Built())
            {
                m_outpostGround.Bounds(low, high);
            }
            far(low, high, 1200.0f);
        }
        far({-70.0f, 0.0f, -125.0f}, {70.0f, 0.0f, 60.0f}, 600.0f);
        // Filmed taking off from an outpost or setting down on one (the stage where the ship stands): nothing of the ship's inside --
        // its rooms' screens, its cargo, its fittings -- left hanging in the air where it stood. Only its outside, which is never
        // hidden so (ShipMap::ShowFor).
        if (GroundCinematic())
        {
            hidden.emplace_back(ShipSpec::kOrigin + glm::vec3(-9.0f, -2.5f, -26.0f), ShipSpec::kOrigin + glm::vec3(9.0f, 11.0f, 36.0f));
        }
        app.GetSceneRenderer().SetHiddenRegions(std::move(hidden));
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
    app.GetSceneRenderer().Draw(Renderer::kViewMain, m_scene, app.GetMeshes(), viewPosition);
    // The marks on its surfaces -- stains, soot, damp -- over it (Material::decal), before anything see-through.
    app.GetSceneRenderer().DrawDecals(Renderer::kViewTranslucent);
    app.GetSceneRenderer().DrawGlass(Renderer::kViewTranslucent);
    // The site's water, if it has any and the eye is over its land, blended over the world: its colour by its world -- a sea
    // blue-green and clear, a lake browner, a jungle's murky -- rain on it as falls there, waves with its wind.
    if (const Mesh* water = m_facility.WaterMesh().IsValid() ? app.GetMeshes().Get(m_facility.WaterMesh()) : nullptr)
    {
        const SitePlan& plan = m_facility.Plan();
        const glm::vec2 middle{plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f};
        // (As far off as its land is drawn: coming down to it -- the run in begins tens of kilometres out -- the sea was not there until
        // the shuttle was within a couple of kilometres, the sea's floor showing in its place: you, 2026-11-17.)
        // (Never behind the title: the last site's sea stayed there under the ship after leaving an ocean world -- you, 2026-11-29; FIX 762.)
        if (m_screen != Screen::Title && glm::distance(glm::vec2(viewPosition.x, viewPosition.z), middle) < (m_map == MapChoice::Facility ? 60000.0f : 2500.0f))
        {
            const SiteMap::Look& look = m_facility.GetLook();
            WaterRenderer::Look waterLook;
            SiteWaterLook(waterLook.tint, waterLook.clarity);
            waterLook.below = m_viewUnder > 0.5f;
            waterLook.ripples = RipplesNear(viewPosition);
            waterLook.rain = Weather::KindOf(look.weather) == Weather::Kind::Rain ? std::clamp(look.weatherAmount, 0.0f, 1.0f) : 0.0f;
            // Or lava, acid or ice in its place: acid yellow-green and thick, bubbling (the rings rain leaves, always there).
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
            // (The same waves the swimmers ride: UpdateWater.)
            waterLook.waves = m_seaWaves;
            waterLook.posts = m_facility.SeaPosts();
            waterLook.fineMiddle = m_facility.Terrain().WaterMiddle();
            waterLook.fineReach = m_facility.Terrain().WaterFineReach();
            waterLook.skyBrightness = cv_skyBrightness.Get();
            waterLook.linear = app.GetPostProcess().Active();
            m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *water, m_scene.GetEnvironment(), viewPosition, waterLook);
        }
    }
    // And the water standing in its flooded buildings, the same water as the site's own -- its colour and how clear it is,
    // drawn the same -- but still under the roof: no waves, no rain on it.
    if (const Mesh* flood = m_facility.IndoorWaterMesh().IsValid() ? app.GetMeshes().Get(m_facility.IndoorWaterMesh()) : nullptr)
    {
        WaterRenderer::Look floodLook;
        SiteWaterLook(floodLook.tint, floodLook.clarity);
        // (Gone stale where it has stood: darker, browner and siltier than it is out in the open.)
        floodLook.tint = glm::mix(floodLook.tint, glm::vec3(0.035f, 0.04f, 0.026f), 0.6f);
        floodLook.clarity *= 0.5f;
        floodLook.wind = 0.0f;
        floodLook.seconds = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
        floodLook.below = m_viewUnder > 0.5f;
        floodLook.roofed = true;
        floodLook.ripples = RipplesNear(viewPosition);
        floodLook.skyBrightness = cv_skyBrightness.Get();
        floodLook.linear = app.GetPostProcess().Active();
        m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *flood, m_scene.GetEnvironment(), viewPosition, floodLook);
    }
    // And the sea in each lockout, as full as it is now: its sheet raised to that (SiteMap::Lockout), the sea's own water, still, under
    // its roof. (None drawn once it is all but drained.)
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
        look.lift = lockout.level * (lockout.max.y - lockout.min.y) - 0.02f;
        m_water.Draw(Renderer::kViewTranslucent, Depth::Test(), *sheet, m_scene.GetEnvironment(), viewPosition, look);
    }
    // The air with something in it -- the weather's flakes, streaks and puffs -- over the world and the sky, blended.
    // (And the plumes of the site's vents, by the clock, with the weather's.)
    m_airSprites = m_weather.Sprites();
    // And the water thrown up by feet and strokes, lit and fogged as the weather is.
    {
        const Environment& lit = m_scene.GetEnvironment();
        const glm::vec3 light = lit.ambientSky * 1.4f + lit.ambientGround * 0.4f + lit.sunColor * lit.sunIntensity * 0.55f;
        m_splashes.Sprites(m_airSprites, light, lit.fogColor, lit.fogStart, lit.fogEnd, viewPosition);
    }
    if (m_facility.Built())
    {
        Vents::Plumes(m_facility.GetVents(), m_facility.GetLook().biome, std::fmod(m_campaign.clock, 86400.0),
                      glm::vec3(m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y),
                      m_scene.GetEnvironment(), viewPosition, m_airSprites);
    }
    // And an outpost's: its stacks' smoke and the steam off its roofs, drifting with the wind.
    if (m_outpostGround.Built())
    {
        const glm::vec3 wind{m_scene.GetEnvironment().wind.x, 0.0f, m_scene.GetEnvironment().wind.y};
        const double seconds = std::fmod(m_campaign.clock, 86400.0);
        Vents::Plumes(m_outpostSmoke, glm::vec3(0.32f, 0.31f, 0.3f), 0.2f, seconds, wind, m_scene.GetEnvironment(), viewPosition, m_airSprites);
        Vents::Plumes(m_outpostSteam, glm::vec3(0.88f), 0.12f, seconds, wind, m_scene.GetEnvironment(), viewPosition, m_airSprites);
    }
    // None of it under water: not seen from under it at all, and from above, nothing falling on past its surface -- under it, what the
    // water itself carries instead.
    if (m_viewUnder > 0.5f || m_eyeSealed)
    {
        m_airSprites.clear();
        if (m_viewUnder > 0.5f && m_swimWaterSet)
        {
            MarineSnow(m_airSprites);
        }
    }
    else if (m_swimWaterSet)
    {
        // (Its highest crests for the big soft ones, which stand over a stretch of it.)
        const float surface = m_swimWater.level + m_seaWaves.Highest();
        m_airSprites.erase(std::remove_if(m_airSprites.begin(), m_airSprites.end(),
                                          [&](const Sprite& sprite)
                                          { return m_swimWater.depth(sprite.at) > 0.0f && sprite.at.y < m_swimWater.SurfaceAt(sprite.at); }),
                           m_airSprites.end());
        // And a big soft one over it -- a puff of mist in the rain -- kept clear of it: its card through the surface showed
        // as a blot cut off flat along the water. Lifted until its edge is over it, and fainter the lower it was.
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
    m_sprites.Draw(Renderer::kViewTranslucent, Depth::Test(), viewPosition, m_airSprites);
    DrawDebugOverlays();
}

void PredationGame::AddRipple(const glm::vec3& at, float strength, float after)
{
    const double now = m_campaign.clock;
    // (Not another on top of one just made there: a ring is a ring.)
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
    // Where and when every strike is comes from the campaign's clock and the site, not from this machine's dice: everybody
    // sees the same bolt at the same moment and hears the same thunder after it. A storm's time is cut into stretches, as
    // long as the storm is bad (forty-five seconds to nine), and in each one strike at a time of its own, somewhere of its
    // own -- mostly far off, now and then close.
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
    // (A clock that has jumped -- a day skipped, the host's arriving -- is not a storm's worth of strikes at once.)
    m_lightningClock = now;
    // And one asked for (lightning_now), on this machine only, to look at.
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
        // Up to the cloud base, a kilometre and some up: high in the sky close by, low over the horizon far off.
        const float top = 1100.0f / std::sqrt(1100.0f * 1100.0f + distance * distance);
        m_lightningBolt = {yaw, top, shape, 0.0f};
        // The thunder, as long after as sound takes to come that far: a crack close by, a long roll far off, quieter the
        // further.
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
    // In one to four strokes a tenth of a second or so apart, each a hard flash dying in a few hundredths, the sky glowing a
    // little after; as bright as it is near.
    m_lightningAge += dt;
    const int strokes = 1 + static_cast<int>(std::fmod(m_lightningSeed * 7.31f, 4.0f));
    float flash = 0.0f;
    float bolt = 0.0f;
    for (int i = 0; i < strokes; ++i)
    {
        const float at = static_cast<float>(i) * 0.085f + std::fmod(m_lightningSeed * (3.7f + static_cast<float>(i)), 0.05f);
        const float since = m_lightningAge - at;
        if (since >= 0.0f)
        {
            const float strength = i == 0 ? 1.0f : 0.55f + 0.4f * std::fmod(m_lightningSeed * (1.9f + static_cast<float>(i)), 1.0f);
            flash += strength * std::exp(-since / 0.045f);
            bolt += strength * std::exp(-since / 0.03f);
        }
    }
    flash += 0.12f * std::exp(-m_lightningAge / 0.35f);
    const float bright = std::clamp(1.2f - m_lightningDistance / 6000.0f, 0.3f, 1.0f);
    m_lightningFlash = flash * bright;
    m_lightningBolt.w = std::min(bolt, 1.5f) * std::clamp(1.4f - m_lightningDistance / 6000.0f, 0.3f, 1.0f);
    if (m_lightningAge > 1.2f)
    {
        m_lightningAge = -1.0f;
    }
}

} // namespace pred
