set(PRED_GAME_SOURCES
    # The slowest to compile first, so that nothing is left waiting for them at the end
    World/SiteMap.cpp
    Creature/CreatureSkin.cpp
    PredationGame.h
    PredationGame.cpp
    PredationGameShared.h
    PredationGameShared.cpp
    PredationGameCommands.cpp
    PredationGameNet.cpp
    PredationGameMenus.cpp
    PredationGameHud.cpp
    PredationGameTools.cpp
    PredationGameVoice.cpp
    PredationGameCombat.cpp
    PredationGameEditor.cpp
    PredationGameAudio.cpp
    PredationGameCreatures.cpp
    PredationGameGiants.cpp
    PredationGameItems.cpp
    PredationGameFire.cpp
    PredationGameSounds.cpp
    PredationGameDrone.cpp
    PredationGamePerf.cpp
    PredationGameSiteCommands.cpp
    PredationGameMission.cpp
    PredationGameResources.cpp
    PredationGameLifts.cpp
    PredationGameSurvey.cpp
    PredationGameRack.cpp
    PredationGameWindows.cpp
    PredationGameAcid.cpp
    PredationGameIce.cpp
    PredationGameGeysers.cpp
    PredationGameGas.cpp
    PredationGamePower.cpp
    PredationGameImpacts.cpp
    PredationGameSiteKept.cpp
    PredationGamePlant.cpp
    PredationGameKinds.cpp
    PredationGameArmoury.cpp
    PredationGameWorkshop.cpp
    PredationGamePictures.cpp
    PredationGameSuitHud.cpp
    PredationGameDiscovery.cpp
    PredationGameContracts.cpp
    PredationGameSeats.cpp
    PredationGameShuttle.cpp
    PredationGameCinematics.cpp
    PredationGameShip.cpp
    PredationGameBriefing.cpp
    PredationGameShipPanels.cpp
    PredationGameLoadout.cpp
    PredationGameSuit.cpp
    PredationGameSuitLocker.cpp
    PredationGameDevices.cpp
    PredationGameCampaign.cpp
    PredationGameMap.cpp
    PredationGameSpace.cpp
    PredationGameMapView.cpp
    PredationGameTitle.cpp

    Campaign/Universe.h
    Campaign/Universe.cpp
    Campaign/PlanetLand.cpp
    Campaign/Difficulty.cpp
    Campaign/Resources.cpp
    Campaign/Campaign.h
    Campaign/Campaign.cpp
    Campaign/CampaignStore.h
    Campaign/CampaignStore.cpp
    Campaign/Travel.h
    Campaign/Travel.cpp
    Campaign/Contracts.cpp
    Campaign/ShipTerminal.cpp
    Campaign/ScreenModel.h
    Campaign/ScreenModel.cpp
    Campaign/Armoury.h
    Campaign/Armoury.cpp
    Campaign/SystemMap.h
    Campaign/SystemMap.cpp
    Mission/Mission.h
    Mission/Mission.cpp
    Mission/MissionProps.h
    Mission/MissionProps.cpp
    Mission/Objectives.h
    Mission/Objectives.cpp
    Mission/SiteNames.h
    Mission/SiteSystems.h
    Mission/SiteSystems.cpp
    Mission/SiteNames.cpp
    Mission/Briefing.cpp

    Cinematic/Cinematic.h
    Cinematic/Cinematic.cpp
    Cinematic/CinematicPlayer.h
    Cinematic/CinematicPlayer.cpp
    Cinematic/CinematicEditor.h
    Cinematic/CinematicEditor.cpp

    Player/PlayerTypes.h
    Player/PlayerConfig.cpp
    Player/PlayerController.h
    Player/PlayerController.cpp
    Player/Ragdoll.h
    Player/Ragdoll.cpp
    Player/SupportDrone.h
    Player/DroneRig.cpp
    Player/SupportDrone.cpp
    Player/PlayerBody.h
    Player/PlayerBody.cpp
    Player/HandFit.cpp
    Player/SuitAsset.h
    Player/SuitAsset.cpp
    Player/SuitChoice.h
    Player/SuitChoice.cpp
    Player/SuitFit.cpp
    Player/Suit.h
    Player/Suit.cpp

    Interaction/Interactable.h
    Interaction/InteractionSystem.h
    Interaction/InteractionSystem.cpp

    Items/ItemDatabase.h
    Items/ItemHold.h
    Items/ItemDatabase.cpp
    Items/ItemAppearance.h
    Items/ItemAppearance.cpp
    Items/ItemIcons.h
    Items/ItemIcons.cpp
    Items/Inventory.h
    Items/Inventory.cpp
    Items/Loadout.cpp

    Weapons/WeaponTypes.h
    Weapons/WeaponAppearance.h
    Weapons/WeaponAppearance.cpp
    Weapons/WeaponDatabase.h
    Weapons/WeaponDatabase.cpp
    Weapons/WeaponSystem.h
    Weapons/WeaponSystem.cpp
    Weapons/ShotResolver.h
    Weapons/ShotResolver.cpp
    Creature/Noise.h
    Creature/CreatureTraits.h
    Creature/CreatureTraits.cpp
    Creature/CreatureBrain.h
    Creature/CreatureBrain.cpp
    Creature/CreatureTactics.cpp
    Creature/VoiceMemory.h
    Creature/VoiceMemory.cpp
    Creature/TacticLearner.h
    Creature/TacticLearner.cpp
    Creature/CreatureTuning.h
    Creature/CreatureTuning.cpp
    Creature/CreatureAnatomy.h
    Creature/CreatureAnatomy.cpp
    Creature/CreatureSkin.h
    Creature/CreatureRig.h
    Creature/CreatureRig.cpp
    Creature/CreatureRagdoll.h
    Creature/CreatureRagdoll.cpp
    Creature/Giant.h
    Creature/Giant.cpp
    Creature/GiantShape.cpp
    Creature/GiantStrands.cpp
    Creature/GiantRagdoll.cpp
    Creature/Creature.h
    Creature/Creature.cpp
    Weapons/BulletHole.h
    Weapons/BulletHole.cpp

    Net/Protocol.h
    Net/Protocol.cpp
    Net/Prediction.h
    Net/Prediction.cpp
    Net/NetSession.h
    Net/NetSession.cpp

    World/TestMap.h
    World/ModelYard.cpp
    World/TestMap.cpp
    World/MapBuilder.h
    World/LabMap.h
    World/LabMap.cpp
    World/FacilityLayout.h
    World/FacilityLayout.cpp
    World/FacilityMap.h
    World/FacilityMap.cpp
    World/FacilityFurniture.h
    World/FacilityFurniture.cpp
    World/FacilityOutside.h
    World/FacilityMall.cpp
    World/FacilityOutside.cpp
    World/FacilityRuin.h
    World/FacilityRuin.cpp
    World/SitePlan.h
    World/SitePlan.cpp
    World/SiteTerrain.cpp
    World/SiteMap.h
    World/SitePrints.cpp
    World/SeaFloor.cpp
    World/SiteScatter.cpp
    World/SiteStructures.cpp
    World/SitePads.cpp
    World/Landmark.h
    World/Landmark.cpp
    World/Vents.h
    World/Falls.cpp
    World/SiteTubes.cpp
    World/Vents.cpp
    World/Signs.h
    World/SiteFauna.h
    World/Signs.cpp
    World/SiteCavern.cpp
    World/SiteFauna.cpp
    World/Wildlife.cpp
    World/Spoor.cpp
    World/Foliage.cpp
    World/Cargo.h
    World/Cargo.cpp
    World/Surfaces.h
    World/Surfaces.cpp
    World/Weather.cpp
    World/WeatherField.h
    World/WeatherField.cpp
    World/Footprints.h
    World/Footprints.cpp
    World/PaneBreak.cpp
    World/Wound.cpp
    World/Particles.cpp
    World/Flames.h
    World/Flames.cpp
    World/GasLeaks.cpp
    World/Exhaust.h
    World/Exhaust.cpp
    World/Splashes.h
    World/Splashes.cpp
    World/ShipLayout.h
    World/ShipMap.h
    World/ShipLayout.cpp
    World/BriefingPicture.cpp
    World/CaveWorks.cpp
    World/ThinIce.cpp
    World/SiteRoad.cpp
    World/ShipMap.cpp
    World/WayIn.h
    World/WayIn.cpp
    World/KestrelStation.cpp
    World/Outpost.cpp
    World/OutpostInteriors.h
    World/OutpostInteriors.cpp
    World/Suspension.h
    World/Vehicles.h
    World/PropKit.cpp
    World/Vehicles.cpp
    World/Lifts.h
    World/Lifts.cpp
    World/ScreenHousing.h
    World/ScreenHousing.cpp
    World/Lettering.h
    World/Lettering.cpp
    World/FacilityServices.h
    World/FacilityServices.cpp
    World/FacilityCondition.h
    World/FacilityCondition.cpp
    World/LevelLights.h
    World/LevelLights.cpp
    World/WorldObjects.h
    World/WorldObjects.cpp
)

# Gameplay lives in a library rather than directly in the executable so the tests can link it.
# Movement, and later the creature AI, are exactly the systems most worth testing headlessly.
add_library(PredationGameLib STATIC ${PRED_GAME_SOURCES})
add_library(Predation::GameLib ALIAS PredationGameLib)
pred_set_warnings(PredationGameLib)
pred_precompile(PredationGameLib)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${PRED_GAME_SOURCES})
target_link_libraries(PredationGameLib PUBLIC Predation::Engine Predation::Tools)
set_target_properties(PredationGameLib PROPERTIES FOLDER "Game")

add_executable(ProjectPredation Main.cpp)
add_dependencies(ProjectPredation PredationEngineShaders)
pred_set_warnings(ProjectPredation)
target_link_libraries(ProjectPredation PRIVATE Predation::GameLib)

set_target_properties(ProjectPredation PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    FOLDER "Game")

# A window of its own, no console behind it: what it says goes to its log (%APPDATA%\CIRRA\ProjectPredation\Logs) and the
# in-game console. Still started at main(); run from a terminal with its output redirected, that output is still written.
if(MSVC)
    target_link_options(ProjectPredation PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
endif()
