find_package(Catch2 3 CONFIG REQUIRED)

add_executable(PredationTests
    CoreTests.cpp
    BriefingTests.cpp
    LoadoutTests.cpp
    PlayerTests.cpp
    AnimationTests.cpp
    SuitTests.cpp
    BodyPoseTests.cpp
    ShadowTests.cpp
    InteractionTests.cpp
    WeaponTests.cpp
    FlamesTests.cpp
    AudioTests.cpp
    SoundDesignTests.cpp
    LightTests.cpp
    NetTests.cpp
    NetSessionTests.cpp
    NetUdpTests.cpp
    LanDiscoveryTests.cpp
    BulletHoleTests.cpp
    PortMapperTests.cpp
    NavigationTests.cpp
    CreatureTests.cpp
    GiantTests.cpp
    JoinedTests.cpp
    AnatomyTests.cpp
    WoundTests.cpp
    CreatureBodyTests.cpp
    CreatureLabTests.cpp
    LobbyTests.cpp
    PhysicsTests.cpp
    AssetTests.cpp
    EditorTests.cpp
    SupportDroneTests.cpp
    SiteTests.cpp
    MissionTests.cpp
    CinematicTests.cpp
    ShipTests.cpp
    MimicTests.cpp
    TacticLearnerTests.cpp
    FacilityTests.cpp
    FacilityCreatureTests.cpp
    LiftTests.cpp
    ItemUseTests.cpp
    DataFileTests.cpp
    CampaignTests.cpp
    ContractTests.cpp
    ArmouryTests.cpp
)
pred_set_warnings(PredationTests)
pred_precompile(PredationTests)
target_link_libraries(PredationTests PRIVATE Predation::GameLib Catch2::Catch2WithMain)
set_target_properties(PredationTests PROPERTIES FOLDER "Tests")

include(Catch)
catch_discover_tests(PredationTests)
