cmake_minimum_required(VERSION 3.16)
project(Strikeforce VERSION 2.13.0 LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# STRIKEFORCE - original competitive 5v5 tactical FPS.
# Milestone 1: engine foundation, window, OpenGL 3.3, logging, input, camera,
# shader loading and a basic 3D scene.
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SF_BUILD_TESTS "Build the engine unit tests" ON)
option(SF_ENABLE_COMBAT "Compile in the Milestone 3 combat systems" ON)
option(SF_STRICT_WARNINGS "Enable strict compiler warnings" ON)
# Shader text on disk may only override the embedded copy in a development
# build. A release binary has no code path that reads a shader file at all.
option(SF_ALLOW_DISK_SHADERS "Allow loading shader text from Assets/Shaders (development only)" OFF)

# --- Third party ------------------------------------------------------------
# --- Version ----------------------------------------------------------------
# The project version above is the only place the build's version is written
# down. Version.h is generated from it, and every surface that names the build
# reports it from that header.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/Engine/Core/Version.h.in
               ${CMAKE_BINARY_DIR}/generated/Core/Version.h @ONLY)

add_library(sf_glad STATIC third_party/glad/src/gl.c)
target_include_directories(sf_glad PUBLIC third_party/glad/include)

add_library(sf_glm INTERFACE)
target_include_directories(sf_glm INTERFACE third_party/glm)

add_library(sf_stb STATIC third_party/stb_impl.c)
target_include_directories(sf_stb PUBLIC third_party/stb)

# --- Platform backend -------------------------------------------------------
if(WIN32)
    set(SF_WINDOW_SOURCE Engine/Platform/Window_GLFW.cpp)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_X11 OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/glfw EXCLUDE_FROM_ALL)
    set(SF_PLATFORM_LIBS glfw)
else()
    # Verification build: EGL surfaceless context, no window manager required.
    set(SF_WINDOW_SOURCE Engine/Platform/Window_Headless.cpp)
    set(SF_PLATFORM_LIBS ${CMAKE_DL_LIBS})
endif()

# --- Engine -----------------------------------------------------------------
set(SF_ENGINE_SOURCES
    Engine/Core/Log.cpp
    Engine/Core/Time.cpp
    Engine/Core/FileSystem.cpp
    Engine/Audio/Audio.cpp
    Engine/Net/Socket.cpp
    Engine/Platform/Input.cpp
    Engine/Physics/Collision.cpp
    Engine/AI/NavMesh.cpp
    Engine/Model/Json.cpp
    Engine/Model/GltfModel.cpp
    ${SF_WINDOW_SOURCE}
    Engine/Graphics/Shader.cpp
    Engine/Graphics/Mesh.cpp
    Engine/Graphics/Texture.cpp
    Engine/Graphics/Camera.cpp
    Engine/Graphics/Frustum.cpp
    Engine/Resources/GpuResources.cpp
    Engine/Resources/BuiltinAssets.cpp
    Engine/Renderer/Renderer.cpp
    Engine/Renderer/DebugOverlay.cpp
    Engine/Renderer/Ui.cpp
    Engine/Scene/Scene.cpp
    Game/PlayerController.cpp
    Game/Weapons.cpp
    Game/CombatSystem.cpp
    Game/Bot.cpp
    Game/SquadIntel.cpp
    Game/BotLoadout.cpp
    Game/BombPlan.cpp
    Game/NetSession.cpp
    Game/Difficulty.cpp
    Game/CharacterModel.cpp
    Game/WeaponModels.cpp
    Game/ImportedWeapon.cpp
    Game/ImportedCharacter.cpp
    Game/Economy.cpp
    Game/Round.cpp
    Game/BuyMenu.cpp
    Game/SmokeField.cpp
    Game/Grenades.cpp
    Engine/Renderer/LineRenderer.cpp
    Engine/Renderer/SmokeRenderer.cpp
    Engine/Debug/FrameStats.cpp
)

add_library(sf_engine STATIC ${SF_ENGINE_SOURCES})
target_include_directories(sf_engine PUBLIC third_party/miniaudio)
if(WIN32)
    target_link_libraries(sf_engine PUBLIC ole32 uuid ksuser winmm ws2_32)
endif()
if(SF_ENABLE_COMBAT)
    target_compile_definitions(sf_engine PUBLIC SF_ENABLE_COMBAT=1)
else()
    target_compile_definitions(sf_engine PUBLIC SF_ENABLE_COMBAT=0)
endif()
if(SF_ALLOW_DISK_SHADERS)
    target_compile_definitions(sf_engine PUBLIC SF_ALLOW_DISK_SHADERS=1)
endif()
target_include_directories(sf_engine PUBLIC Engine third_party ${CMAKE_CURRENT_SOURCE_DIR}
                                   ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(sf_engine PUBLIC sf_glad sf_glm sf_stb ${SF_PLATFORM_LIBS})

if(MSVC)
    target_compile_options(sf_engine PRIVATE /W4)
else()
    target_compile_options(sf_engine PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- Client -----------------------------------------------------------------
add_executable(STRIKEFORCE Client/main.cpp Game/GameApp.cpp Game/MapBuilder.cpp
               Game/Verification.cpp
    Game/Viewmodel.cpp Game/Maps.cpp Game/BotSystem.cpp Game/RoundSystem.cpp
               Game/NetworkSession.cpp Game/PlayerSystem.cpp Game/Settings.cpp
               Game/Input.cpp
               UI/Menu.cpp UI/Hud.cpp UI/Frame.cpp)
target_link_libraries(STRIKEFORCE PRIVATE sf_engine)
target_include_directories(STRIKEFORCE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_custom_command(TARGET STRIKEFORCE POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/Assets
            $<TARGET_FILE_DIR:STRIKEFORCE>/Assets
    COMMENT "Copying Assets next to the executable")

# --- Tests ------------------------------------------------------------------
if(SF_BUILD_TESTS)
    # Viewmodel is header plus one source with no GL dependencies, so the tests
    # can check the reload pose without a context.
    add_executable(sf_tests Tests/test_engine.cpp Game/Viewmodel.cpp)
    target_link_libraries(sf_tests PRIVATE sf_engine)
    target_include_directories(sf_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endif()
