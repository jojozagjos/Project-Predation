find_package(SDL3 CONFIG REQUIRED)
find_package(bgfx CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(Jolt CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(Opus CONFIG REQUIRED)
find_package(recastnavigation CONFIG REQUIRED)
find_package(meshoptimizer CONFIG REQUIRED)
find_path(STB_INCLUDE_DIRS "stb_image_write.h" REQUIRED)

set(PRED_ENGINE_SOURCES
    Application.h
    Application.cpp
    LoadingPicture.cpp

    Core/BuildInfo.h
    Core/Log.h
    Core/Log.cpp
    Core/CrashLog.h
    Core/CrashLog.cpp
    Core/CVar.h
    Core/CVar.cpp
    Core/Config.h
    Core/JsonText.h
    Core/Config.cpp
    Core/JsonText.cpp
    Core/Time.h
    Core/Loading.h
    Core/Loading.cpp
    Core/SlicedWork.h
    Core/SlicedWork.cpp
    Core/Background.h
    Core/Background.cpp
    Core/Paths.h
    Core/Paths.cpp
    Core/SystemInfo.h
    Core/SystemInfo.cpp
    Core/Math.h

    Audio/Sound.h
    Audio/Sound.cpp
    Audio/SoundDesign.h
    Audio/SoundDesign.cpp
    Audio/AudioEngine.h
    Audio/AudioEngine.cpp
    Audio/VoiceCapture.h
    Audio/VoiceCapture.cpp
    Audio/VoiceCodec.h
    Audio/VoiceCodec.cpp

    Animation/Skeleton.h
    Animation/Skeleton.cpp
    Animation/IK.h
    Animation/IK.cpp

    Scene/Entity.h
    Scene/Scene.h
    Scene/Scene.cpp

    Physics/PhysicsLayers.h
    Physics/PhysicsWorld.h
    Physics/PhysicsWorld.cpp
    Physics/CharacterController.h
    Physics/CharacterController.cpp

    Platform/Window.h
    Platform/Window.cpp
    Platform/Input.h
    Platform/Input.cpp

    Render/Renderer.h
    Render/Renderer.cpp
    Render/ShaderLibrary.h
    Render/ShaderLibrary.cpp
    Render/DebugDraw.h
    Render/DebugDraw.cpp
    Render/Camera.h
    Render/Camera.cpp
    Render/Material.h
    Render/Mesh.h
    Render/Mesh.cpp
    Render/Primitives.h
    Render/SurfaceNets.h
    Render/Sdf.h
    Render/Primitives.cpp
    Render/SurfaceNets.cpp
    Render/MeshSimplify.h
    Render/MeshVertex.h
    Render/MeshLevels.h
    Render/MeshLevels.cpp
    Render/MeshSimplify.cpp
    Core/ParallelFor.h
    Core/Workers.h
    Core/Workers.cpp
    Render/SceneRenderer.h
    Render/OcclusionBuffer.cpp
    Render/SceneRenderer.cpp
    Render/PlanetLook.h
    Render/PlanetRenderer.h
    Render/PlanetRenderer.cpp
    Render/SkyRenderer.h
    Render/SkyRenderer.cpp
    Render/SpriteRenderer.h
    Render/SpriteRenderer.cpp
    Render/WaterRenderer.h
    Render/WaterRenderer.cpp
    Render/Waves.h
    Render/Waves.cpp
    Render/DepthConvention.h
    Render/DepthConvention.cpp
    Render/PostProcess.h
    Render/PostProcess.cpp
    Render/ShadowMap.h
    Render/ShadowMap.cpp
    Render/LampShadows.cpp
    Render/StbImpl.cpp

    Debug/ImGuiLayer.h
    Debug/ImGuiLayer.cpp
    Debug/DebugCategories.h
    Debug/DebugCategories.cpp
    Debug/Console.h
    Debug/Console.cpp
    Debug/FrameStats.h
    Debug/FrameStats.cpp
    Debug/DebugOverlay.h
    Debug/DebugOverlay.cpp

    Net/BitStream.h
    Net/BitStream.cpp
    Net/Transport.h
    Net/UdpTransport.cpp
    Net/LoopbackTransport.cpp
    Net/SocketSystem.h
    Net/SocketSystem.cpp
    Net/LobbyProtocol.h
    Net/LobbyProtocol.cpp
    Net/Http.h
    Net/Http.cpp
    Net/LobbyClient.h
    Net/LobbyClient.cpp
    Navigation/NavMesh.h
    Navigation/NavMesh.cpp
    Net/PortMapper.h
    Net/PortMapper.cpp
    Net/LanDiscovery.h
    Net/LanDiscovery.cpp

    Assets/MeshImport.h
    Assets/MeshImport.cpp
    Assets/GltfImport.h
    Assets/GltfImport.cpp
    Render/TextureLibrary.h
    Render/TextureLibrary.cpp
    Assets/ModelAsset.h
    Assets/ModelAsset.cpp
    Assets/FileWatcher.h
    Assets/FileWatcher.cpp
)

add_library(PredationEngine STATIC ${PRED_ENGINE_SOURCES})
add_library(Predation::Engine ALIAS PredationEngine)
pred_set_warnings(PredationEngine)
pred_precompile(PredationEngine)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${PRED_ENGINE_SOURCES})

# Includes are written as "Engine/Core/Log.h" from the repository root.
target_include_directories(PredationEngine PUBLIC ${CMAKE_SOURCE_DIR})
target_include_directories(PredationEngine PRIVATE ${STB_INCLUDE_DIRS})

target_link_libraries(PredationEngine
    PUBLIC
        SDL3::SDL3
        bgfx::bgfx
        bgfx::bx
        Jolt::Jolt
        imgui::imgui
        spdlog::spdlog
        nlohmann_json::nlohmann_json
        glm::glm
        Opus::opus
)

# Navigation, private: its headers include one called DebugDraw.h, and nothing outside the one file
# that builds and queries the navmesh should be able to reach them by accident.
target_link_libraries(PredationEngine PRIVATE RecastNavigation::Recast RecastNavigation::Detour meshoptimizer::meshoptimizer)

if(WIN32)
    target_link_libraries(PredationEngine PUBLIC psapi ws2_32 iphlpapi winhttp dbghelp dxgi)
else()
    # Sockets are in libc here, so there is no equivalent of ws2_32 to name. Threads and the dynamic
    # loader are: bgfx opens its graphics driver at run time rather than linking against one, which
    # is what lets the same binary use Vulkan on a machine that has it and OpenGL on one that does
    # not.
    find_package(Threads REQUIRED)
    target_link_libraries(PredationEngine PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

target_compile_definitions(PredationEngine
    PUBLIC
        GLM_ENABLE_EXPERIMENTAL
        BX_CONFIG_DEBUG=$<IF:$<CONFIG:Debug>,1,0>
        PRED_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
        PRED_GENERATED_ASSETS_DIR="${PRED_GENERATED_ASSETS_DIR}"
)

# Compile all engine shaders for every supported backend profile.
pred_compile_shaders(
    TARGET PredationEngineShaders
    SHADER_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/Shaders
    OUTPUT_DIR ${PRED_GENERATED_ASSETS_DIR}
)

# The build's number and commit, stamped in at every build (cmake/PredBuildInfo.cmake): made once now so the file exists,
# then again before every build of the engine, rewritten only when it changes.
set(PRED_BUILD_INFO_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/BuildInfo.cpp")
set(PRED_BUILD_INFO_ARGS -DSOURCE_DIR=${CMAKE_SOURCE_DIR} -DOUTPUT=${PRED_BUILD_INFO_CPP} -DVERSION=${PROJECT_VERSION}
    -P ${CMAKE_SOURCE_DIR}/cmake/PredBuildInfo.cmake)
execute_process(COMMAND ${CMAKE_COMMAND} ${PRED_BUILD_INFO_ARGS})
add_custom_target(PredationBuildInfo
    COMMAND ${CMAKE_COMMAND} ${PRED_BUILD_INFO_ARGS}
    BYPRODUCTS ${PRED_BUILD_INFO_CPP}
    COMMENT "Stamping the build number")
target_sources(PredationEngine PRIVATE ${PRED_BUILD_INFO_CPP})
add_dependencies(PredationEngine PredationBuildInfo)
