cmake_minimum_required(VERSION 3.25)
project(fps_engine VERSION 0.1.0 LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "FPS Engine requires a 64-bit toolchain. Use the x64 developer shell.")
endif()

include(CTest)
include(cmake/BuildOptions.cmake)
include(cmake/CompilerWarnings.cmake)

# Debug keeps symbols and asserts but optimises the per-frame hot modules (physics, animation,
# character, gameplay), like Unreal's optimised engine modules in DebugGame. /RTC1 forbids /O2,
# so it is dropped from Debug; turn FPS_OPTIMIZE_HOT_DEBUG off to step those modules line by line.
option(FPS_OPTIMIZE_HOT_DEBUG "Optimise per-frame hot modules in Debug builds" ON)
if(MSVC AND FPS_OPTIMIZE_HOT_DEBUG)
    foreach(flags CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
        string(REPLACE "/RTC1" "" ${flags} "${${flags}}")
    endforeach()
endif()
function(fps_optimize_hot_in_debug)
    if(MSVC AND FPS_OPTIMIZE_HOT_DEBUG)
        foreach(target IN LISTS ARGN)
            target_compile_options(${target} PRIVATE $<$<CONFIG:Debug>:/O2 /Ob2>)
        endforeach()
    endif()
endfunction()

include(cmake/Dependencies.cmake)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(FPS_CHECKER "${CMAKE_BINARY_DIR}/assets/checker.bmp")
add_custom_command(OUTPUT "${FPS_CHECKER}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build-checker.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets/checker.json" "${FPS_CHECKER}"
    DEPENDS scripts/build-checker.py projects/fps-sandbox/assets/checker.json
    VERBATIM)
set(FPS_PLAYER_CONFIG "${CMAKE_BINARY_DIR}/assets/player.cfg")
add_custom_command(OUTPUT "${FPS_PLAYER_CONFIG}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets/player.cfg" "${FPS_PLAYER_CONFIG}"
    DEPENDS projects/fps-sandbox/assets/player.cfg VERBATIM)
set(FPS_WEAPON_CONFIG "${CMAKE_BINARY_DIR}/assets/weapon.cfg")
add_custom_command(OUTPUT "${FPS_WEAPON_CONFIG}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets/weapon.cfg" "${FPS_WEAPON_CONFIG}"
    DEPENDS projects/fps-sandbox/assets/weapon.cfg VERBATIM)
set(FPS_INPUT_ACTIONS "${CMAKE_BINARY_DIR}/assets/input-actions.fpsinput")
add_custom_command(OUTPUT "${FPS_INPUT_ACTIONS}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets/input-actions.fpsinput"
            "${FPS_INPUT_ACTIONS}"
    DEPENDS projects/fps-sandbox/assets/input-actions.fpsinput VERBATIM)
set(FPS_DEFAULT_MATERIAL "${CMAKE_BINARY_DIR}/assets/default.fpsmat")
add_custom_command(OUTPUT "${FPS_DEFAULT_MATERIAL}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets/materials/default.fpsmat"
            "${FPS_DEFAULT_MATERIAL}"
    DEPENDS projects/fps-sandbox/assets/materials/default.fpsmat VERBATIM)
set(FPS_STARTER_WEAPON "${CMAKE_BINARY_DIR}/assets/test-rifle.fpsobj")
add_custom_command(OUTPUT "${FPS_STARTER_WEAPON}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets/test-rifle.fpsobj"
            "${FPS_STARTER_WEAPON}"
    DEPENDS projects/fps-sandbox/assets/test-rifle.fpsobj VERBATIM)
add_custom_target(fps_assets DEPENDS "${FPS_CHECKER}" "${FPS_PLAYER_CONFIG}" "${FPS_WEAPON_CONFIG}"
    "${FPS_INPUT_ACTIONS}" "${FPS_STARTER_WEAPON}" "${FPS_DEFAULT_MATERIAL}")

# Keep the editable reference project beside the development executable. The project remains
# ordinary source content; this copy is only the runnable build-tree counterpart.
add_custom_target(fps_starter_project ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox"
            "${CMAKE_BINARY_DIR}/starter-project"
    VERBATIM)

add_library(fps_core STATIC
    engine/core/command-line.cpp
    engine/core/camera.cpp
    engine/core/input.cpp
    engine/core/log.cpp
    engine/core/timing.cpp
    engine/modules/module-registry.cpp
)
target_include_directories(fps_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_core PUBLIC cxx_std_20)
set_target_properties(fps_core PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(fps_core PRIVATE spdlog::spdlog)
fps_target_warnings(fps_core)

add_library(fps_platform STATIC engine/platform/window.cpp)
target_include_directories(fps_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_platform PUBLIC cxx_std_20)
target_compile_definitions(fps_platform PRIVATE SDL_MAIN_HANDLED)
target_link_libraries(fps_platform PRIVATE SDL3::SDL3-static)
target_link_libraries(fps_platform PUBLIC fps_core)
set_target_properties(fps_platform PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_platform)

add_library(fps_input STATIC
    engine/input/action-map.cpp
    engine/input/input-manager.cpp
)
target_include_directories(fps_input PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_input PUBLIC cxx_std_20)
target_link_libraries(fps_input PUBLIC fps_core)
set_target_properties(fps_input PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_input)

add_library(fps_cgltf STATIC engine/resources/cgltf-implementation.cpp)
target_include_directories(fps_cgltf SYSTEM PUBLIC ${cgltf_SOURCE_DIR})
target_compile_features(fps_cgltf PUBLIC cxx_std_20)
add_library(fps_stb_image STATIC engine/resources/stb-image-implementation.cpp)
target_include_directories(fps_stb_image SYSTEM PUBLIC ${stb_SOURCE_DIR})
target_compile_features(fps_stb_image PUBLIC cxx_std_20)
set_target_properties(fps_stb_image PROPERTIES CXX_EXTENSIONS OFF)

add_library(fps_resources STATIC engine/resources/image.cpp engine/resources/mesh.cpp
    engine/resources/audio-clip.cpp engine/resources/navigation-data.cpp
    engine/resources/data-table.cpp engine/resources/builtin-mesh.cpp
    engine/resources/resource-manager.cpp)
target_include_directories(fps_resources PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_resources PUBLIC cxx_std_20)
target_link_libraries(fps_resources PRIVATE SDL3::SDL3-static fps_cgltf fps_stb_image PUBLIC fps_core)
set_target_properties(fps_resources PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_resources)

add_library(fps_asset_registry STATIC engine/resources/asset-registry.cpp)
target_include_directories(fps_asset_registry PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_asset_registry PUBLIC cxx_std_20)
target_link_libraries(fps_asset_registry PUBLIC fps_game_objects fps_ui fps_ai)
set_target_properties(fps_asset_registry PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_asset_registry)

file(GLOB FPS_RECAST_SOURCES CONFIGURE_DEPENDS "${recastnavigation_SOURCE_DIR}/Recast/Source/*.cpp")
file(GLOB FPS_DETOUR_SOURCES CONFIGURE_DEPENDS "${recastnavigation_SOURCE_DIR}/Detour/Source/*.cpp")
add_library(fps_recast STATIC ${FPS_RECAST_SOURCES})
target_include_directories(fps_recast SYSTEM PUBLIC "${recastnavigation_SOURCE_DIR}/Recast/Include")
target_compile_features(fps_recast PUBLIC cxx_std_20)
set_target_properties(fps_recast PROPERTIES CXX_EXTENSIONS OFF)
add_library(fps_detour STATIC ${FPS_DETOUR_SOURCES})
target_include_directories(fps_detour SYSTEM PUBLIC "${recastnavigation_SOURCE_DIR}/Detour/Include")
target_compile_features(fps_detour PUBLIC cxx_std_20)
set_target_properties(fps_detour PROPERTIES CXX_EXTENSIONS OFF)

add_library(fps_navigation STATIC engine/navigation/navigation-system.cpp)
target_include_directories(fps_navigation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_navigation PUBLIC cxx_std_20)
target_link_libraries(fps_navigation PUBLIC fps_resources PRIVATE fps_recast fps_detour)
set_target_properties(fps_navigation PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_navigation)

# Editor-only Dear ImGui core (private). No SDL/Vulkan backend is compiled: the editor converts
# ImGui draw data into the renderer's engine-typed UI geometry, so Vulkan stays private.
add_library(fps_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
)
target_include_directories(fps_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR})
target_compile_features(fps_imgui PUBLIC cxx_std_20)
set_target_properties(fps_imgui PROPERTIES CXX_EXTENSIONS OFF)

find_program(FPS_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin"
    "C:/VulkanSDK/1.3.296.0/Bin")
if(NOT FPS_GLSLC)
    message(FATAL_ERROR "glslc is required for scene shaders. Install Vulkan SDK 1.3.296.0 or set FPS_GLSLC.")
endif()
set(FPS_SHADER_OUTPUTS)
foreach(shader scene overlay ui composite sky)
    foreach(stage vert frag)
        set(output "${CMAKE_BINARY_DIR}/shaders/${shader}.${stage}.spv")
        add_custom_command(OUTPUT "${output}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/shaders"
            COMMAND "${FPS_GLSLC}" --target-env=vulkan1.1 -Werror
                    "${CMAKE_CURRENT_SOURCE_DIR}/engine/renderer/shaders/${shader}.${stage}" -o "${output}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/engine/renderer/shaders/${shader}.${stage}"
            VERBATIM)
        list(APPEND FPS_SHADER_OUTPUTS "${output}")
    endforeach()
endforeach()
foreach(depthShader local-shadow)
set(output "${CMAKE_BINARY_DIR}/shaders/${depthShader}.vert.spv")
add_custom_command(OUTPUT "${output}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/shaders"
    COMMAND "${FPS_GLSLC}" --target-env=vulkan1.1 -Werror
            "${CMAKE_CURRENT_SOURCE_DIR}/engine/renderer/shaders/${depthShader}.vert" -o "${output}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/engine/renderer/shaders/${depthShader}.vert"
    VERBATIM)
list(APPEND FPS_SHADER_OUTPUTS "${output}")
endforeach()
add_custom_target(fps_shaders DEPENDS ${FPS_SHADER_OUTPUTS})
# Graphics-API-free frame graph: pass ordering, culling and resource state transitions.
add_library(fps_frame_graph STATIC engine/renderer/frame-graph.cpp
    engine/renderer/post-process.cpp engine/renderer/post-process-volumes.cpp
    engine/renderer/lighting.cpp engine/renderer/cascades.cpp
    engine/renderer/scalability.cpp engine/renderer/ibl.cpp)
target_include_directories(fps_frame_graph PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_frame_graph PUBLIC cxx_std_20)
target_link_libraries(fps_frame_graph PUBLIC fps_core)
set_target_properties(fps_frame_graph PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_frame_graph)

add_library(fps_renderer STATIC engine/renderer/renderer.cpp engine/renderer/ui-viewports.cpp)
add_dependencies(fps_renderer fps_shaders fps_assets)
target_include_directories(fps_renderer PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_renderer PUBLIC cxx_std_20)
target_compile_definitions(fps_renderer PRIVATE VK_NO_PROTOTYPES)
target_link_libraries(fps_renderer PUBLIC fps_frame_graph PRIVATE fps_platform fps_core fps_resources fps_scene SDL3::SDL3-static Vulkan::Headers)
set_target_properties(fps_renderer PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_renderer)

add_library(fps_scene STATIC engine/scene/scene.cpp engine/scene/versioned-document.cpp
    engine/scene/gameplay-assets.cpp)
target_include_directories(fps_scene PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_scene PUBLIC cxx_std_20)
target_link_libraries(fps_scene PUBLIC fps_core)
set_target_properties(fps_scene PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_scene)

# Video / user settings (ADR 0053): user.fpsvideo, Unreal-named console variables, settings menu
# model. No Vulkan; the editor and the sandbox apply the result to the renderer and window.
add_library(fps_video_settings STATIC engine/renderer/video-settings.cpp)
target_include_directories(fps_video_settings PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_video_settings PUBLIC cxx_std_20)
target_link_libraries(fps_video_settings PUBLIC fps_frame_graph PRIVATE fps_scene)
set_target_properties(fps_video_settings PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_video_settings)

add_library(fps_script STATIC engine/script/script.cpp)
target_include_directories(fps_script PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_script PUBLIC cxx_std_20)
target_link_libraries(fps_script PUBLIC fps_scene)
set_target_properties(fps_script PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_script)

# Runtime UI framework (ADR 0055): `.fpsui` widget assets, layout, interaction, drawing into plain
# vertex lists, the TrueType font atlas and the widget/settings script nodes. No Vulkan or window:
# hosts feed input and upload the geometry. stb_truetype is the only third-party code.
add_library(fps_stb_truetype STATIC engine/ui/stb-truetype-implementation.cpp)
target_include_directories(fps_stb_truetype SYSTEM PUBLIC ${stb_SOURCE_DIR})
target_compile_features(fps_stb_truetype PUBLIC cxx_std_20)
set_target_properties(fps_stb_truetype PROPERTIES CXX_EXTENSIONS OFF)

add_library(fps_ui STATIC engine/ui/ui-asset.cpp engine/ui/ui-font.cpp engine/ui/ui-layout.cpp
    engine/ui/ui-runtime.cpp engine/ui/ui-draw.cpp engine/ui/ui-script.cpp
    engine/ui/ui-text-edit.cpp engine/ui/ui-rich-text.cpp engine/ui/ui-style.cpp
    engine/ui/ui-animation.cpp engine/ui/ui-list.cpp)
target_include_directories(fps_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_ui PUBLIC cxx_std_20)
target_link_libraries(fps_ui PUBLIC fps_scene fps_script fps_video_settings PRIVATE fps_stb_truetype)
set_target_properties(fps_ui PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_ui)

# Game UI host shared by the sandbox and editor Play (ADR 0055): font, game-mode graph, input
# routing and upload of the UI geometry to the renderer's game UI layer.
add_library(fps_game_ui STATIC engine/ui/game-ui.cpp)
target_include_directories(fps_game_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_game_ui PUBLIC cxx_std_20)
target_link_libraries(fps_game_ui PUBLIC fps_ui fps_renderer PRIVATE fps_resources fps_scene)
set_target_properties(fps_game_ui PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_game_ui)

add_library(fps_gameplay_graphs STATIC gameplay/graph-runtime.cpp)
target_include_directories(fps_gameplay_graphs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_gameplay_graphs PUBLIC cxx_std_20)
target_link_libraries(fps_gameplay_graphs PUBLIC fps_game_objects fps_script)
set_target_properties(fps_gameplay_graphs PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_gameplay_graphs)

add_library(fps_game_objects STATIC engine/scene/game-object-blueprint.cpp
    engine/scene/property-reflection.cpp engine/scene/material-import.cpp)
target_include_directories(fps_game_objects PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_game_objects PUBLIC cxx_std_20)
target_link_libraries(fps_game_objects PUBLIC fps_scene fps_resources)
set_target_properties(fps_game_objects PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_game_objects)

add_library(fps_animation STATIC engine/animation/animation-system.cpp
    engine/animation/animation-graph.cpp engine/animation/pose-math.cpp
    engine/animation/rotation-frame.cpp)
target_include_directories(fps_animation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_animation PUBLIC cxx_std_20)
target_link_libraries(fps_animation PUBLIC fps_resources fps_scene)
set_target_properties(fps_animation PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_animation)

add_library(fps_audio STATIC engine/audio/audio-system.cpp engine/audio/miniaudio-backend.cpp
    engine/audio/spatial-audio.cpp engine/audio/audio-module.cpp)
target_include_directories(fps_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_audio PUBLIC cxx_std_20)
target_link_libraries(fps_audio PUBLIC fps_resources PRIVATE miniaudio)
set_target_properties(fps_audio PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_audio)

add_library(fps_physics STATIC engine/physics/world.cpp engine/physics/body-sync.cpp)
target_include_directories(fps_physics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_physics PUBLIC cxx_std_20)
target_link_libraries(fps_physics PUBLIC fps_core fps_scene PRIVATE Jolt)
set_target_properties(fps_physics PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_physics)

add_library(fps_ai STATIC engine/ai/blackboard.cpp engine/ai/behavior-tree.cpp
    engine/ai/behavior-tree-runtime.cpp engine/ai/perception.cpp)
target_include_directories(fps_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_ai PUBLIC cxx_std_20)
target_link_libraries(fps_ai PUBLIC fps_scene)
set_target_properties(fps_ai PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_ai)

add_library(fps_gameplay STATIC engine/gameplay/gameplay-content.cpp
    engine/gameplay/destruction.cpp engine/gameplay/gameplay-tags.cpp
    engine/gameplay/gameplay-framework.cpp engine/gameplay/damage.cpp
    engine/gameplay/projectiles.cpp engine/gameplay/inventory.cpp engine/gameplay/pickups.cpp
    engine/gameplay/match-flow.cpp engine/gameplay/match-hud.cpp engine/gameplay/death-flow.cpp)
target_include_directories(fps_gameplay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_gameplay PUBLIC cxx_std_20)
target_link_libraries(fps_gameplay PUBLIC fps_core fps_physics fps_resources fps_scene fps_game_objects
    fps_script fps_ai)
set_target_properties(fps_gameplay PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_gameplay)

add_library(fps_vfx STATIC engine/vfx/effects.cpp)
target_include_directories(fps_vfx PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_vfx PUBLIC cxx_std_20)
target_link_libraries(fps_vfx PUBLIC fps_gameplay fps_animation fps_scene)
set_target_properties(fps_vfx PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_vfx)

add_library(fps_audio_cues STATIC engine/audio/sound-cue-player.cpp)
target_include_directories(fps_audio_cues PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fps_audio_cues PUBLIC cxx_std_20)
target_link_libraries(fps_audio_cues PUBLIC fps_audio fps_gameplay fps_resources)
set_target_properties(fps_audio_cues PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_audio_cues)

add_library(fps_player STATIC gameplay/fps/player.cpp gameplay/fps/combat.cpp gameplay/fps/bot.cpp
    gameplay/fps/weapon-loadout.cpp gameplay/fps/bot-squad.cpp gameplay/fps/held-weapon.cpp)
target_link_libraries(fps_player PUBLIC fps_core fps_physics fps_gameplay fps_game_objects
    fps_navigation fps_animation PRIVATE fps_frame_graph)
set_target_properties(fps_player PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_player)

# Player body/rifle presentation shared by editor Play and the sandbox (ADR 0044).
add_library(fps_character STATIC gameplay/fps/character-presentation.cpp
    gameplay/fps/weapon-feedback.cpp gameplay/fps/world-markers.cpp)
target_link_libraries(fps_character PUBLIC fps_player fps_animation fps_vfx)
set_target_properties(fps_character PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_character)
fps_optimize_hot_in_debug(Jolt fps_resources fps_animation fps_physics fps_gameplay fps_vfx
    fps_player fps_character)

add_library(fps_application STATIC projects/fps-sandbox/application.cpp)
target_link_libraries(fps_application PUBLIC fps_core fps_scene PRIVATE fps_platform fps_renderer fps_player)
target_link_libraries(fps_application PRIVATE fps_animation fps_audio fps_gameplay_graphs fps_input
    fps_character fps_audio_cues)
target_link_libraries(fps_application PRIVATE fps_navigation fps_video_settings fps_game_ui)
set_target_properties(fps_application PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_application)

add_executable(fps_sandbox projects/fps-sandbox/main.cpp)
target_link_libraries(fps_sandbox PRIVATE fps_application)
add_dependencies(fps_sandbox fps_starter_project)
target_compile_definitions(fps_sandbox PRIVATE FPS_ENGINE_VERSION="${PROJECT_VERSION}")
set_target_properties(fps_sandbox PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_sandbox)

add_executable(fps_package_nav tools/package-nav.cpp)
target_link_libraries(fps_package_nav PRIVATE fps_game_objects fps_navigation)
set_target_properties(fps_package_nav PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_package_nav)

add_executable(fps_validate_assets tools/validate-assets.cpp)
target_link_libraries(fps_validate_assets PRIVATE fps_asset_registry)
set_target_properties(fps_validate_assets PROPERTIES CXX_EXTENSIONS OFF)
fps_target_warnings(fps_validate_assets)

add_executable(fps_editor projects/fps-editor/main.cpp projects/fps-editor/content-browser.cpp
    projects/fps-editor/viewport-backend.cpp projects/fps-editor/editor-commands.cpp
    projects/fps-editor/editor-menus.cpp projects/fps-editor/scene-panel.cpp)
target_link_libraries(fps_editor PRIVATE fps_core fps_scene fps_renderer fps_platform fps_player
    fps_resources fps_asset_registry fps_animation fps_audio fps_navigation fps_gameplay_graphs
    fps_character fps_audio_cues
    fps_imgui fps_input fps_video_settings fps_game_ui fps_ui SDL3::SDL3-static)
set_target_properties(fps_editor PROPERTIES CXX_EXTENSIONS OFF)
add_custom_command(TARGET fps_editor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-editor/assets/lucide-icons.ttf
        $<TARGET_FILE_DIR:fps_editor>/editor-assets/lucide-icons.ttf
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-editor/assets/LUCIDE-LICENSE.txt
        $<TARGET_FILE_DIR:fps_editor>/editor-assets/LUCIDE-LICENSE.txt)
target_compile_definitions(fps_editor PRIVATE SDL_MAIN_HANDLED FPS_ENGINE_VERSION="${PROJECT_VERSION}")
fps_target_warnings(fps_editor)
# The editor translation unit exceeds the default COFF section limit.
if(MSVC)
    target_compile_options(fps_editor PRIVATE /bigobj)
endif()

# Target domains are also written to a small graph consumed by the build-graph checker. All
# libraries are runtime-capable by default; editor toolkit and the editor executable are explicit.
get_property(FPS_DIRECTORY_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
set_property(TARGET fps_imgui PROPERTY FPS_MODULE_DOMAIN Editor)
set_property(TARGET fps_editor PROPERTY FPS_MODULE_DOMAIN Editor)
set_property(TARGET fps_sandbox PROPERTY FPS_MODULE_DOMAIN Runtime)
set(FPS_MODULE_GRAPH "${CMAKE_BINARY_DIR}/fps-module-graph.txt")
file(WRITE "${FPS_MODULE_GRAPH}" "")
foreach(target IN LISTS FPS_DIRECTORY_TARGETS)
    get_target_property(domain ${target} FPS_MODULE_DOMAIN)
    if(NOT domain)
        get_target_property(type ${target} TYPE)
        if(type STREQUAL "STATIC_LIBRARY")
            set(domain Runtime)
        else()
            set(domain Test)
        endif()
    endif()
    get_target_property(links ${target} LINK_LIBRARIES)
    get_target_property(interfaceLinks ${target} INTERFACE_LINK_LIBRARIES)
    if(NOT links)
        set(links "")
    endif()
    if(NOT interfaceLinks)
        set(interfaceLinks "")
    endif()
    file(APPEND "${FPS_MODULE_GRAPH}" "${target}|${domain}|${links};${interfaceLinks}\n")
endforeach()
execute_process(
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-module-boundaries.py"
            --graph "${FPS_MODULE_GRAPH}" --check-only
    RESULT_VARIABLE FPS_MODULE_CHECK_RESULT
    OUTPUT_VARIABLE FPS_MODULE_CHECK_OUTPUT
    ERROR_VARIABLE FPS_MODULE_CHECK_ERROR)
if(NOT FPS_MODULE_CHECK_RESULT EQUAL 0)
    message(FATAL_ERROR "Runtime/editor target boundary violation:\n${FPS_MODULE_CHECK_OUTPUT}${FPS_MODULE_CHECK_ERROR}")
endif()

if(BUILD_TESTING)
    add_test(NAME architecture.module-boundaries
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-module-boundaries.py
                --graph "${FPS_MODULE_GRAPH}" --self-test)
    add_executable(fps_editor_layout_tests tests/unit/editor-layout-tests.cpp)
    target_include_directories(fps_editor_layout_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(fps_editor_layout_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_layout_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_layout_tests)
    add_test(NAME editor.layout COMMAND fps_editor_layout_tests)
    add_executable(fps_editor_architecture_tests tests/unit/editor-architecture-tests.cpp
        projects/fps-editor/content-browser.cpp projects/fps-editor/editor-commands.cpp)
    target_include_directories(fps_editor_architecture_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(fps_editor_architecture_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_architecture_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_architecture_tests)
    add_test(NAME editor.architecture COMMAND fps_editor_architecture_tests)
    add_executable(fps_editor_context_tests tests/unit/editor-context-tests.cpp)
    target_include_directories(fps_editor_context_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(fps_editor_context_tests PRIVATE fps_scene)
    target_compile_features(fps_editor_context_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_context_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_context_tests)
    add_test(NAME editor.context-actions COMMAND fps_editor_context_tests)
    add_executable(fps_editor_drag_field_tests tests/unit/editor-drag-field-tests.cpp)
    target_include_directories(fps_editor_drag_field_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(fps_editor_drag_field_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_drag_field_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_drag_field_tests)
    add_test(NAME editor.drag-fields COMMAND fps_editor_drag_field_tests)
    add_executable(fps_editor_blueprint_host_tests tests/unit/editor-blueprint-host-tests.cpp)
    target_include_directories(fps_editor_blueprint_host_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(fps_editor_blueprint_host_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_blueprint_host_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_blueprint_host_tests)
    add_test(NAME editor.blueprint-host COMMAND fps_editor_blueprint_host_tests)
    add_executable(fps_editor_asset_window_tests tests/unit/editor-asset-window-tests.cpp)
    target_include_directories(fps_editor_asset_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(fps_editor_asset_window_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_asset_window_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_asset_window_tests)
    add_test(NAME editor.asset-windows COMMAND fps_editor_asset_window_tests)
    add_executable(fps_editor_content_folder_tests tests/unit/editor-content-folder-tests.cpp)
    target_include_directories(fps_editor_content_folder_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(fps_editor_content_folder_tests PRIVATE fps_asset_registry)
    set_target_properties(fps_editor_content_folder_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_content_folder_tests)
    add_test(NAME editor.content-folders
        COMMAND fps_editor_content_folder_tests "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox")
    add_executable(fps_editor_content_tests tests/unit/editor-content-tests.cpp
        projects/fps-editor/content-browser.cpp)
    target_include_directories(fps_editor_content_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(fps_editor_content_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_content_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_content_tests)
    add_test(NAME editor.content-browser COMMAND fps_editor_content_tests)

    add_executable(fps_editor_widget_designer_tests tests/unit/editor-widget-designer-tests.cpp)
    target_include_directories(fps_editor_widget_designer_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(fps_editor_widget_designer_tests PRIVATE fps_ui fps_game_objects)
    target_compile_features(fps_editor_widget_designer_tests PRIVATE cxx_std_20)
    set_target_properties(fps_editor_widget_designer_tests PROPERTIES CXX_EXTENSIONS OFF)
    fps_target_warnings(fps_editor_widget_designer_tests)
    add_test(NAME editor.widget-designer COMMAND fps_editor_widget_designer_tests)
    set_tests_properties(editor.widget-designer PROPERTIES TIMEOUT 60)

    add_executable(fps_core_tests tests/unit/core-tests.cpp)
    target_link_libraries(fps_core_tests PRIVATE fps_core)
    fps_target_warnings(fps_core_tests)
    add_test(NAME core.command-line COMMAND fps_core_tests)
    add_executable(fps_input_timing_tests tests/unit/input-timing-tests.cpp)
    target_link_libraries(fps_input_timing_tests PRIVATE fps_core)
    fps_target_warnings(fps_input_timing_tests)
    add_test(NAME core.input-timing COMMAND fps_input_timing_tests)
    add_executable(fps_camera_tests tests/unit/camera-tests.cpp)
    target_link_libraries(fps_camera_tests PRIVATE fps_core)
    fps_target_warnings(fps_camera_tests)
    add_test(NAME core.camera COMMAND fps_camera_tests)
    add_executable(fps_frame_graph_tests tests/unit/frame-graph-tests.cpp)
    target_link_libraries(fps_frame_graph_tests PRIVATE fps_frame_graph)
    fps_target_warnings(fps_frame_graph_tests)
    add_test(NAME renderer.frame-graph COMMAND fps_frame_graph_tests)
    add_executable(fps_ibl_tests tests/unit/ibl-tests.cpp)
    target_link_libraries(fps_ibl_tests PRIVATE fps_frame_graph fps_scene)
    fps_target_warnings(fps_ibl_tests)
    add_test(NAME renderer.ibl COMMAND fps_ibl_tests)
    add_executable(fps_post_process_tests tests/unit/post-process-tests.cpp)
    target_link_libraries(fps_post_process_tests PRIVATE fps_frame_graph)
    fps_target_warnings(fps_post_process_tests)
    add_test(NAME renderer.post-process COMMAND fps_post_process_tests)
    add_executable(fps_lighting_tests tests/unit/lighting-tests.cpp)
    target_link_libraries(fps_lighting_tests PRIVATE fps_frame_graph)
    fps_target_warnings(fps_lighting_tests)
    add_test(NAME renderer.lighting COMMAND fps_lighting_tests)
    add_executable(fps_cascade_tests tests/unit/cascade-tests.cpp)
    target_link_libraries(fps_cascade_tests PRIVATE fps_frame_graph)
    fps_target_warnings(fps_cascade_tests)
    add_test(NAME renderer.cascades COMMAND fps_cascade_tests)
    add_executable(fps_ui_tests tests/unit/ui-tests.cpp)
    target_link_libraries(fps_ui_tests PRIVATE fps_ui)
    fps_target_warnings(fps_ui_tests)
    add_test(NAME ui.framework COMMAND fps_ui_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(ui.framework PROPERTIES TIMEOUT 60)
    add_executable(fps_video_settings_tests tests/unit/video-settings-tests.cpp)
    target_link_libraries(fps_video_settings_tests PRIVATE fps_video_settings)
    fps_target_warnings(fps_video_settings_tests)
    add_test(NAME renderer.video-settings COMMAND fps_video_settings_tests)
    add_executable(fps_image_tests tests/unit/image-tests.cpp)
    target_link_libraries(fps_image_tests PRIVATE fps_resources)
    add_dependencies(fps_image_tests fps_assets)
    fps_target_warnings(fps_image_tests)
    add_test(NAME resources.image COMMAND fps_image_tests "${CMAKE_BINARY_DIR}/assets")
    set_tests_properties(resources.image PROPERTIES TIMEOUT 30)
    add_executable(fps_resource_manager_tests tests/unit/resource-manager-tests.cpp)
    target_link_libraries(fps_resource_manager_tests PRIVATE fps_resources fps_scene)
    fps_target_warnings(fps_resource_manager_tests)
    add_test(NAME resources.lifecycle COMMAND fps_resource_manager_tests)
    add_executable(fps_third_party_asset_tests tests/unit/third-party-asset-tests.cpp)
    target_link_libraries(fps_third_party_asset_tests PRIVATE fps_resources)
    fps_target_warnings(fps_third_party_asset_tests)
    add_executable(fps_character_tests tests/unit/character-presentation-tests.cpp)
    target_link_libraries(fps_character_tests PRIVATE fps_character)
    fps_target_warnings(fps_character_tests)
    add_test(NAME gameplay.character-presentation COMMAND fps_character_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    add_executable(fps_held_weapon_tests tests/unit/held-weapon-tests.cpp)
    target_link_libraries(fps_held_weapon_tests PRIVATE fps_character)
    fps_target_warnings(fps_held_weapon_tests)
    add_test(NAME gameplay.held-weapon COMMAND fps_held_weapon_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.held-weapon PROPERTIES TIMEOUT 60)
    add_executable(fps_weapon_feedback_tests tests/unit/weapon-feedback-tests.cpp)
    target_link_libraries(fps_weapon_feedback_tests PRIVATE fps_audio_cues fps_character)
    fps_target_warnings(fps_weapon_feedback_tests)
    add_test(NAME gameplay.weapon-feedback COMMAND fps_weapon_feedback_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.weapon-feedback PROPERTIES TIMEOUT 60)
    add_executable(fps_gameplay_content_tests tests/unit/gameplay-content-tests.cpp)
    target_link_libraries(fps_gameplay_content_tests PRIVATE fps_player fps_asset_registry)
    fps_target_warnings(fps_gameplay_content_tests)
    add_test(NAME gameplay.content-assets COMMAND fps_gameplay_content_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.content-assets PROPERTIES TIMEOUT 60)
    add_executable(fps_light_tests tests/unit/light-tests.cpp)
    target_link_libraries(fps_light_tests PRIVATE fps_character fps_frame_graph)
    fps_target_warnings(fps_light_tests)
    add_test(NAME rendering.lights COMMAND fps_light_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(rendering.lights PROPERTIES TIMEOUT 30)
    add_executable(fps_destruction_tests tests/unit/destruction-tests.cpp)
    target_link_libraries(fps_destruction_tests PRIVATE fps_gameplay fps_game_objects)
    fps_target_warnings(fps_destruction_tests)
    add_test(NAME gameplay.destruction COMMAND fps_destruction_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.destruction PROPERTIES TIMEOUT 60)
    add_executable(fps_weapons_tests tests/unit/weapons-tests.cpp)
    target_link_libraries(fps_weapons_tests PRIVATE fps_player)
    fps_target_warnings(fps_weapons_tests)
    add_test(NAME gameplay.weapons COMMAND fps_weapons_tests)
    set_tests_properties(gameplay.weapons PROPERTIES TIMEOUT 30)
    add_executable(fps_inventory_tests tests/unit/inventory-tests.cpp)
    target_link_libraries(fps_inventory_tests PRIVATE fps_gameplay)
    fps_target_warnings(fps_inventory_tests)
    add_test(NAME gameplay.inventory COMMAND fps_inventory_tests)
    set_tests_properties(gameplay.inventory PROPERTIES TIMEOUT 30)
    add_test(NAME resources.third-party-assets COMMAND fps_third_party_asset_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(resources.lifecycle PROPERTIES TIMEOUT 30)
    add_executable(fps_builtin_mesh_tests tests/unit/builtin-mesh-tests.cpp)
    target_link_libraries(fps_builtin_mesh_tests PRIVATE fps_resources fps_scene)
    fps_target_warnings(fps_builtin_mesh_tests)
    add_test(NAME resources.builtin-meshes COMMAND fps_builtin_mesh_tests)
    set_tests_properties(resources.builtin-meshes PROPERTIES TIMEOUT 30)
    add_executable(fps_asset_registry_tests tests/unit/asset-registry-tests.cpp)
    target_link_libraries(fps_asset_registry_tests PRIVATE fps_asset_registry)
    fps_target_warnings(fps_asset_registry_tests)
    add_test(NAME resources.asset-registry
        COMMAND fps_asset_registry_tests "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox")
    set_tests_properties(resources.asset-registry PROPERTIES TIMEOUT 30)
    add_test(NAME tools.asset-validation-failure
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/asset-validation-failure.py
                $<TARGET_FILE:fps_validate_assets>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/asset-registry-broken/assets)
    set_tests_properties(tools.asset-validation-failure PROPERTIES TIMEOUT 30)
    add_executable(fps_audio_resource_tests tests/unit/audio-resource-tests.cpp)
    target_link_libraries(fps_audio_resource_tests PRIVATE fps_resources)
    fps_target_warnings(fps_audio_resource_tests)
    add_test(NAME resources.audio COMMAND fps_audio_resource_tests)
    set_tests_properties(resources.audio PROPERTIES TIMEOUT 30)
    add_executable(fps_scene_tests tests/unit/scene-tests.cpp)
    target_link_libraries(fps_scene_tests PRIVATE fps_scene)
    fps_target_warnings(fps_scene_tests)
    add_test(NAME core.scene COMMAND fps_scene_tests)
    add_executable(fps_material_asset_tests tests/unit/material-asset-tests.cpp)
    target_link_libraries(fps_material_asset_tests PRIVATE fps_scene)
    fps_target_warnings(fps_material_asset_tests)
    add_test(NAME core.material-asset COMMAND fps_material_asset_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    add_executable(fps_editor_placement_tests tests/unit/editor-placement-tests.cpp)
    target_link_libraries(fps_editor_placement_tests PRIVATE fps_scene)
    fps_target_warnings(fps_editor_placement_tests)
    add_test(NAME editor.placement COMMAND fps_editor_placement_tests)
    set_tests_properties(editor.placement PROPERTIES TIMEOUT 30)
    add_executable(fps_editor_selection_tests tests/unit/editor-selection-tests.cpp)
    target_link_libraries(fps_editor_selection_tests PRIVATE fps_game_objects)
    fps_target_warnings(fps_editor_selection_tests)
    add_test(NAME editor.selection COMMAND fps_editor_selection_tests)
    add_executable(fps_editor_viewport_nav_tests tests/unit/editor-viewport-nav-tests.cpp)
    target_include_directories(fps_editor_viewport_nav_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(fps_editor_viewport_nav_tests PRIVATE fps_scene)
    fps_target_warnings(fps_editor_viewport_nav_tests)
    add_test(NAME editor.viewport-nav COMMAND fps_editor_viewport_nav_tests)
    set_tests_properties(editor.viewport-nav PROPERTIES TIMEOUT 30)
    set_tests_properties(editor.selection PROPERTIES TIMEOUT 30)
    add_executable(fps_script_tests tests/unit/script-tests.cpp)
    target_link_libraries(fps_script_tests PRIVATE fps_script)
    fps_target_warnings(fps_script_tests)
    add_test(NAME gameplay.script COMMAND fps_script_tests)
    set_tests_properties(gameplay.script PROPERTIES TIMEOUT 30)
    add_executable(fps_graph_runtime_tests tests/unit/graph-runtime-tests.cpp)
    target_link_libraries(fps_graph_runtime_tests PRIVATE fps_gameplay_graphs)
    fps_target_warnings(fps_graph_runtime_tests)
    add_test(NAME gameplay.graph-runtime COMMAND fps_graph_runtime_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.graph-runtime PROPERTIES TIMEOUT 30)
    set_tests_properties(core.scene PROPERTIES TIMEOUT 30)
    add_executable(fps_module_registry_tests tests/unit/module-registry-tests.cpp)
    target_link_libraries(fps_module_registry_tests PRIVATE fps_audio)
    fps_target_warnings(fps_module_registry_tests)
    add_test(NAME architecture.module-registration COMMAND fps_module_registry_tests)
    set_tests_properties(architecture.module-registration PROPERTIES TIMEOUT 30)
    add_executable(fps_game_object_tests tests/unit/game-object-tests.cpp)
    target_link_libraries(fps_game_object_tests PRIVATE fps_game_objects)
    add_dependencies(fps_game_object_tests fps_assets)
    fps_target_warnings(fps_game_object_tests)
    add_test(NAME gameplay.game-objects COMMAND fps_game_object_tests "${CMAKE_BINARY_DIR}/assets")
    set_tests_properties(gameplay.game-objects PROPERTIES TIMEOUT 30)
    add_executable(fps_gameplay_data_tests tests/unit/gameplay-data-tests.cpp)
    target_link_libraries(fps_gameplay_data_tests PRIVATE fps_player)
    fps_target_warnings(fps_gameplay_data_tests)
    add_test(NAME gameplay.tags-and-data-tables COMMAND fps_gameplay_data_tests)
    set_tests_properties(gameplay.tags-and-data-tables PROPERTIES TIMEOUT 30)
    add_executable(fps_gameplay_framework_tests tests/unit/gameplay-framework-tests.cpp)
    target_link_libraries(fps_gameplay_framework_tests PRIVATE fps_gameplay)
    add_dependencies(fps_gameplay_framework_tests fps_starter_project)
    fps_target_warnings(fps_gameplay_framework_tests)
    add_test(NAME gameplay.framework COMMAND fps_gameplay_framework_tests
        "${CMAKE_BINARY_DIR}/starter-project/assets")
    set_tests_properties(gameplay.framework PROPERTIES TIMEOUT 30)
    add_executable(fps_match_rules_tests tests/unit/match-rules-tests.cpp)
    target_link_libraries(fps_match_rules_tests PRIVATE fps_gameplay)
    fps_target_warnings(fps_match_rules_tests)
    add_test(NAME gameplay.match-rules COMMAND fps_match_rules_tests)
    set_tests_properties(gameplay.match-rules PROPERTIES TIMEOUT 30)
    add_executable(fps_death_flow_tests tests/unit/death-flow-tests.cpp)
    target_link_libraries(fps_death_flow_tests PRIVATE fps_gameplay fps_ui)
    fps_target_warnings(fps_death_flow_tests)
    add_test(NAME gameplay.death-flow COMMAND fps_death_flow_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.death-flow PROPERTIES TIMEOUT 30)
    add_executable(fps_ai_tests tests/unit/ai-tests.cpp)
    target_link_libraries(fps_ai_tests PRIVATE fps_ai)
    add_dependencies(fps_ai_tests fps_starter_project)
    fps_target_warnings(fps_ai_tests)
    add_test(NAME gameplay.ai COMMAND fps_ai_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox/assets")
    set_tests_properties(gameplay.ai PROPERTIES TIMEOUT 30)
    add_executable(fps_editor_ai_tests tests/unit/editor-ai-tests.cpp)
    target_link_libraries(fps_editor_ai_tests PRIVATE fps_ai)
    fps_target_warnings(fps_editor_ai_tests)
    add_test(NAME editor.ai COMMAND fps_editor_ai_tests)
    set_tests_properties(editor.ai PROPERTIES TIMEOUT 30)
    add_executable(fps_animation_tests tests/unit/animation-tests.cpp)
    target_link_libraries(fps_animation_tests PRIVATE fps_animation)
    fps_target_warnings(fps_animation_tests)
    add_test(NAME gameplay.animation COMMAND fps_animation_tests)
    set_tests_properties(gameplay.animation PROPERTIES TIMEOUT 30)
    add_executable(fps_audio_tests tests/unit/audio-system-tests.cpp)
    target_link_libraries(fps_audio_tests PRIVATE fps_audio)
    fps_target_warnings(fps_audio_tests)
    add_test(NAME gameplay.audio COMMAND fps_audio_tests)
    set_tests_properties(gameplay.audio PROPERTIES TIMEOUT 30)
    add_executable(fps_navigation_tests tests/unit/navigation-tests.cpp)
    target_link_libraries(fps_navigation_tests PRIVATE fps_navigation)
    fps_target_warnings(fps_navigation_tests)
    add_test(NAME gameplay.navigation COMMAND fps_navigation_tests)
    set_tests_properties(gameplay.navigation PROPERTIES TIMEOUT 30)
    add_executable(fps_editor_asset_tests tests/unit/editor-asset-tests.cpp)
    target_link_libraries(fps_editor_asset_tests PRIVATE fps_ui fps_scene fps_player fps_resources
        fps_navigation fps_animation fps_script fps_game_objects fps_imgui)
    add_dependencies(fps_editor_asset_tests fps_assets)
    fps_target_warnings(fps_editor_asset_tests)
    add_test(NAME editor.assets COMMAND fps_editor_asset_tests "${CMAKE_BINARY_DIR}/assets")
    set_tests_properties(editor.assets PROPERTIES TIMEOUT 30)
    add_executable(fps_editor_blueprint_tests tests/unit/editor-blueprint-tests.cpp)
    target_link_libraries(fps_editor_blueprint_tests PRIVATE fps_game_objects)
    fps_target_warnings(fps_editor_blueprint_tests)
    add_test(NAME editor.blueprints COMMAND fps_editor_blueprint_tests)
    set_tests_properties(editor.blueprints PROPERTIES TIMEOUT 30)
    add_executable(fps_player_tests tests/integration/player-tests.cpp)
    target_link_libraries(fps_player_tests PRIVATE fps_player)
    add_dependencies(fps_player_tests fps_assets)
    fps_target_warnings(fps_player_tests)
    add_test(NAME integration.player COMMAND fps_player_tests "${CMAKE_BINARY_DIR}/assets")
    set_tests_properties(integration.player PROPERTIES TIMEOUT 30)
    add_executable(fps_bot_behavior_tests tests/integration/bot-behavior-tests.cpp)
    target_link_libraries(fps_bot_behavior_tests PRIVATE fps_player fps_animation fps_navigation
        fps_game_objects fps_gameplay)
    fps_target_warnings(fps_bot_behavior_tests)
    add_test(NAME gameplay.bot-behavior COMMAND fps_bot_behavior_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox")
    set_tests_properties(gameplay.bot-behavior PROPERTIES TIMEOUT 120)
    add_executable(fps_starter_project_tests tests/integration/starter-project-tests.cpp)
    target_link_libraries(fps_starter_project_tests PRIVATE fps_player fps_animation fps_audio
        fps_navigation fps_game_objects fps_script fps_gameplay_graphs)
    fps_target_warnings(fps_starter_project_tests)
    add_test(NAME integration.starter-project
        COMMAND fps_starter_project_tests "${CMAKE_CURRENT_SOURCE_DIR}/projects/fps-sandbox")
    set_tests_properties(integration.starter-project PROPERTIES TIMEOUT 30)
    add_test(NAME integration.application
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/application-test.py
                $<TARGET_FILE:fps_sandbox>)
    add_test(NAME integration.package-smoke
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/package-smoke-test.py
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/package.py
                $<TARGET_FILE:fps_sandbox> $<TARGET_FILE:fps_package_nav>
                ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(fps_platform_tests tests/integration/platform-tests.cpp)
    target_link_libraries(fps_platform_tests PRIVATE fps_application fps_platform SDL3::SDL3-static)
    target_compile_definitions(fps_platform_tests PRIVATE SDL_MAIN_HANDLED)
    fps_target_warnings(fps_platform_tests)
    add_test(NAME integration.platform COMMAND fps_platform_tests)
    add_executable(fps_input_tests tests/unit/input-framework-tests.cpp)
    target_link_libraries(fps_input_tests PRIVATE fps_input fps_platform SDL3::SDL3-static)
    target_compile_definitions(fps_input_tests PRIVATE SDL_MAIN_HANDLED)
    fps_target_warnings(fps_input_tests)
    add_test(NAME integration.input-framework COMMAND fps_input_tests)
    add_executable(fps_renderer_tests tests/integration/renderer-tests.cpp)
    target_link_libraries(fps_renderer_tests PRIVATE fps_renderer fps_platform fps_core fps_animation
        SDL3::SDL3-static)
    fps_target_warnings(fps_renderer_tests)
    if(FPS_ENABLE_GPU_TESTS)
        add_test(NAME integration.renderer COMMAND fps_renderer_tests --require-validation)
        add_test(NAME integration.renderer-failures
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/renderer-failure-test.py
                    $<TARGET_FILE:fps_sandbox>)
        set_tests_properties(integration.renderer integration.renderer-failures
            PROPERTIES TIMEOUT 60 LABELS "gpu")
    endif()
    set_tests_properties(core.command-line core.input-timing integration.application
        integration.package-smoke integration.platform integration.input-framework
        PROPERTIES TIMEOUT 30)
    set_tests_properties(integration.platform PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
    set_tests_properties(integration.input-framework PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
endif()
