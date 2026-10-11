include(FetchContent)

# spdlog 1.15.3, MIT. Full commit pins prevent tag movement from changing builds.
# Each dependency is pinned and admitted alongside its first working engine consumer.
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG 6fa36017cfd5731d617e1a934f0e5ea9c4445b13
    GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(spdlog)

# SDL 3.2.28, zlib license. Static linking avoids an undeployed SDL DLL.
# SDL supplies window/events and Vulkan surface integration, not engine rendering.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG 7f3ae3d57459e59943a4ecfefc8f6277ec6bf540
    GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(SDL3)

# Vulkan-Headers 1.3.296. Runtime entry points come from SDL's installed Vulkan loader.
set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(VulkanHeaders
    GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
    GIT_TAG 29f979ee5aa58b7b005f805ea8df7a855c39ff37
    GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(VulkanHeaders)

# Jolt 5.3.0, MIT. Reviewed library-only build; keep parent flags/runtime and SSE2 baseline.
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(DOUBLE_PRECISION OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
foreach(feature SSE4_1 SSE4_2 AVX AVX2 AVX512 LZCNT TZCNT F16C FMADD)
    set(USE_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(JoltPhysics
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG 0373ec0dd762e4bc2f6acdb08371ee84fa23c6db
    GIT_PROGRESS TRUE
    SOURCE_SUBDIR Build
)
FetchContent_MakeAvailable(JoltPhysics)
set_property(TARGET Jolt PROPERTY SYSTEM TRUE)

# Dear ImGui 1.91.9b docking branch (tag v1.91.9b-docking), MIT. Docking + multi-viewport (ADR 0060).
# No upstream CMake; editor-only, never linked into gameplay/runtime.
FetchContent_Declare(ImGui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG 4806a1924ff6181180bf5e4b8b79ab4394118875
    GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(ImGui)

# cgltf 1.15, MIT, dependency-free parser. Populate headers only; no upstream scripts/tests.
FetchContent_Declare(cgltf
    GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
    GIT_TAG 360db1a95480fe102ae9c69b27c5d101167ff5ba
    GIT_PROGRESS TRUE
    SOURCE_SUBDIR fps-header-only
)
FetchContent_MakeAvailable(cgltf)

# stb, pinned header-only: stb_image (PNG/JPEG decoder; the engine owns validation, bounds and
# pixels) and stb_truetype (UI glyph rasteriser, engine/ui/ui-font.cpp).
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 2c980bb59875b0d32144a71867fbdebb2f77cd20
    GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(stb)

# miniaudio 0.11.22, MIT No Attribution. Pin the peeled immutable upstream release commit.
# The engine uses only the low-level playback device; its WAV decoder is deliberately disabled.
set(MINIAUDIO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_EXTRA_NODES ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_LIBVORBIS ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_LIBOPUS ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_DECODING ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_ENCODING ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_WAV ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_FLAC ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_MP3 ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_RESOURCE_MANAGER ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_NODE_GRAPH ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_ENGINE ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_GENERATION ON CACHE BOOL "" FORCE)
FetchContent_Declare(miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 350784a9467a79d0fa65802132668e5afbcf3777
    GIT_PROGRESS TRUE
)
FetchContent_MakeAvailable(miniaudio)

# Recast & Detour 1.6.0, zlib license. Fetch source-only and build just the static bake/query
# libraries; the upstream SDL demo, Catch2 tests, crowd and tile-cache systems are not consumers yet.
FetchContent_Declare(recastnavigation
    GIT_REPOSITORY https://github.com/recastnavigation/recastnavigation.git
    GIT_TAG 6dc1667f580357e8a2154c28b7867bea7e8ad3a7
    GIT_PROGRESS TRUE
)
FetchContent_GetProperties(recastnavigation)
if(NOT recastnavigation_POPULATED)
    # We consume only Recast and Detour source targets, not the upstream CMake project (which
    # also builds its SDL demo, tests, crowd and tile-cache libraries). CMP0169 is available in
    # newer CMake but this project's minimum is 3.25, where Populate is the supported path.
    if(POLICY CMP0169)
        cmake_policy(PUSH)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Populate(recastnavigation)
    if(POLICY CMP0169)
        cmake_policy(POP)
    endif()
endif()
