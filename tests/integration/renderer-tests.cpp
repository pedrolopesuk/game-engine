#include "engine/animation/animation-system.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/log.hpp"
#include "engine/platform/window-native.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/lighting.hpp"
#include "engine/renderer/renderer.hpp"
#include "engine/resources/image.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/scene.hpp"

#include "tests/unit/no-crt-dialogs.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {

void require(bool condition, std::string_view description) {
    if (!condition) {
        throw std::runtime_error(std::string(description));
    }
}

void pump(fps::platform::Window &window) {
    while (window.pollEvent()) {
    }
}

void renderFrames(fps::platform::Window &window, fps::renderer::Renderer &renderer, int count) {
    for (int i = 0; i < count; ++i) {
        pump(window);
        renderer.render();
    }
}

void put32(std::vector<std::uint8_t> &bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

std::string makeGpuTriangle(const std::filesystem::path &assets) {
    const auto source =
        std::filesystem::temp_directory_path() /
        ("fps-renderer-model-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(source);
    std::vector<std::uint8_t> binary;
    for (const float value : {-1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f})
        put32(binary, std::bit_cast<std::uint32_t>(value));
    binary.insert(binary.end(), {0, 0, 1, 0, 2, 0});
    {
        std::ofstream file(source / "triangle.bin", std::ios::binary);
        file.write(reinterpret_cast<const char *>(binary.data()),
                   static_cast<std::streamsize>(binary.size()));
    }
    {
        std::ofstream file(source / "triangle.gltf", std::ios::binary);
        file << "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
                "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{"
                "\"POSITION\":0},\"indices\":1}]}],"
                "\"buffers\":[{\"uri\":\"triangle.bin\",\"byteLength\":42}],"
                "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,"
                "\"byteOffset\":36,\"byteLength\":6}],"
                "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":"
                "\"VEC3\",\"min\":[-1,0,0],\"max\":[1,1,0]},{\"bufferView\":1,\"componentType\":"
                "5123,\"count\":3,\"type\":\"SCALAR\"}]} ";
    }
    const auto reference = fps::resources::importMesh(source, "triangle.gltf", assets);
    std::error_code error;
    std::filesystem::remove_all(source, error);
    return reference;
}

std::string makeGpuPng(const std::filesystem::path &assets) {
    const auto source =
        std::filesystem::temp_directory_path() /
        ("fps-renderer-image-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(source);
    const std::vector<std::uint8_t> png{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
        0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
        0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
        0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99,
        0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
    {
        std::ofstream file(source / "pixel.png", std::ios::binary);
        file.write(reinterpret_cast<const char *>(png.data()),
                   static_cast<std::streamsize>(png.size()));
    }
    const auto reference = fps::resources::importImage(source, "pixel.png", assets);
    std::error_code error;
    std::filesystem::remove_all(source, error);
    return reference;
}

void modifyBitmapAndAdvanceStamp(const std::filesystem::path &path) {
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    if (!file)
        throw std::runtime_error("could not open cached imported bitmap for reload test");
    file.seekg(54);
    char pixel = 0;
    if (!file.read(&pixel, 1))
        throw std::runtime_error("could not read cached imported bitmap pixel");
    pixel ^= 0x7f;
    file.seekp(54);
    if (!file.write(&pixel, 1))
        throw std::runtime_error("could not change cached imported bitmap pixel");
    file.close();
    std::error_code error;
    const auto stamp = std::filesystem::last_write_time(path, error);
    if (error)
        throw std::runtime_error("could not read cached imported bitmap timestamp");
    std::filesystem::last_write_time(path, stamp + std::chrono::seconds(3), error);
    if (error)
        throw std::runtime_error("could not advance cached imported bitmap timestamp");
}

std::array<float, 2> projectToNormalizedScreen(const fps::core::Camera &camera,
                                               fps::core::Vec3 point, float aspect) {
    const auto matrix = fps::core::cameraMatrix(camera, aspect);
    const float x = matrix.at(0, 0) * point.x + matrix.at(0, 1) * point.y +
                    matrix.at(0, 2) * point.z + matrix.at(0, 3);
    const float y = matrix.at(1, 0) * point.x + matrix.at(1, 1) * point.y +
                    matrix.at(1, 2) * point.z + matrix.at(1, 3);
    const float w = matrix.at(3, 0) * point.x + matrix.at(3, 1) * point.y +
                    matrix.at(3, 2) * point.z + matrix.at(3, 3);
    if (!(w > 0))
        throw std::runtime_error("shadow comparison point must be in front of the camera");
    return {x / w * 0.5f + 0.5f, y / w * 0.5f + 0.5f};
}

float luminance(const std::array<float, 4> &pixel) {
    return pixel[0] * 0.2126f + pixel[1] * 0.7152f + pixel[2] * 0.0722f;
}

} // namespace

// ADR 0060: a UI-only swapchain on a secondary OS window renders frames, survives a resize and a
// minimize round trip, and is destroyed cleanly, all with zero validation messages.
void secondaryUiViewport(fps::platform::Window &window, fps::renderer::Renderer &renderer) {
    const auto before = renderer.statistics();
    fps::platform::SecondaryWindowConfig config;
    config.title = "GPU test - secondary UI viewport";
    config.width = 320;
    config.height = 240;
    const auto id = window.createWindow(config);
    require(id != fps::platform::mainWindowId && window.hasWindow(id),
            "a secondary window must be created");
    // The shared atlas must exist; the main renderer tests upload one earlier in this run.
    std::vector<std::uint8_t> atlas(4 * 4 * 4, 255);
    renderer.setUiTexture(4, 4, atlas);
    const auto viewport = renderer.createUiViewport(id);
    const std::vector<fps::renderer::UiVertex> vertices{{-0.5f, -0.5f, 0, 0, 1, 0, 0, 1},
                                                        {0.5f, -0.5f, 1, 0, 0, 1, 0, 1},
                                                        {0.0f, 0.5f, 0.5f, 1, 0, 0, 1, 1}};
    const std::vector<std::uint32_t> indices{0, 1, 2};
    const auto presentFrames = [&](int count) {
        int presented = 0;
        for (int i = 0; i < count; ++i) {
            pump(window);
            if (renderer.renderUiViewport(viewport, vertices, indices))
                ++presented;
            renderer.render();
        }
        return presented;
    };
    require(presentFrames(12) >= 6, "the secondary swapchain must present frames");
    const auto mid = renderer.statistics();
    require(mid.uiViewports == 1 && mid.uiViewportFrames >= before.uiViewportFrames + 6,
            "statistics must count the viewport and its frames");
    const auto waitsBefore = mid.uiViewportDeviceIdleWaits;
    presentFrames(30);
    require(renderer.statistics().uiViewportDeviceIdleWaits == waitsBefore,
            "steady-state viewport frames must not stall the device");
    window.setWindowSize(id, 480, 360);
    int resizedPresented = 0;
    for (int i = 0; i < 20; ++i) {
        pump(window);
        if (renderer.renderUiViewport(viewport, vertices, indices))
            ++resizedPresented;
        renderer.render();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(resizedPresented >= 5, "the viewport must keep presenting after a resize");
    require(renderer.statistics().uiViewportSwapchainRecreations >
                mid.uiViewportSwapchainRecreations,
            "a resize must rebuild the viewport swapchain");
    // An empty batch still clears and presents.
    (void)renderer.renderUiViewport(viewport, {}, {});
    renderer.destroyUiViewport(viewport);
    window.destroyWindow(id);
    require(renderer.statistics().uiViewports == 0, "destroying the viewport releases it");
    renderFrames(window, renderer, 4);
    const auto after = renderer.statistics();
    require(after.validationErrors == 0 && after.validationWarnings == 0,
            "the secondary UI viewport reported validation errors/warnings");
}

int main(int argc, char **argv) {
    try {
        const bool strict = argc == 2 && std::string_view(argv[1]) == "--require-validation";
        if (argc > 2 || (argc == 2 && !strict)) {
            throw std::invalid_argument("Usage: fps_renderer_tests [--require-validation]");
        }
        fps::core::Log log(std::nullopt);
        fps::platform::WindowConfig config;
        config.title = "FPS Engine - GPU integration test";
        config.vulkan = true;
        fps::platform::Window window(config);
        auto *native = fps::platform::detail::WindowAccess::sdlWindow(window);
        std::string gpuMeshReference;
        std::string gpuTextureReference;
        std::string gpuPngReference;
        for (int cycle = 0; cycle < 2; ++cycle) {
            fps::renderer::Renderer renderer(window, log, strict);
            renderer.setHud({.crosshair = true,
                             .magazine = 7,
                             .reserve = 21,
                             .targetHealth = 0,
                             .playerHealth = 0});
            renderFrames(window, renderer, 120);
            const auto original = renderer.statistics();
            require(original.presentedFrames >= 100, "clear frames were not presented");
            require(original.drawCalls == 13,
                    "scene must submit floor, five objects, four walls and three targets");
            require(original.textureUploads == 1, "scene must upload one shared texture");
            require(original.framePasses == 5, "frame graph must run sun shadow, local shadows, "
                                               "scene, HUD and composite without editor UI");
            require(original.sunCascades == 3 &&
                        original.shadowDrawCalls == original.drawCalls * original.sunCascades &&
                        original.shadowPassMilliseconds > 0,
                    "sun pass must draw every starter mesh into each of the three cascades and "
                    "expose its record time");
            {
                int windowWidth = 0, windowHeight = 0;
                require(SDL_GetWindowSizeInPixels(native, &windowWidth, &windowHeight) &&
                            original.renderWidth == static_cast<unsigned>(windowWidth) &&
                            original.renderHeight == static_cast<unsigned>(windowHeight),
                        "the scene renders at the window size by default");
            }
            require(original.graphBarriers >= original.presentedFrames,
                    "every frame must record the graph's scene-color -> shader-read barrier");
            std::vector<std::uint8_t> uiPixels(4 * 4 * 4, 255);
            renderer.setUiTexture(4, 4, uiPixels);
            const std::vector<fps::renderer::UiVertex> uiVertices{{-0.4f, -0.4f, 0, 0, 1, 1, 1, 1},
                                                                  {0.4f, -0.4f, 1, 0, 1, 1, 1, 1},
                                                                  {0.4f, 0.4f, 1, 1, 1, 1, 1, 1},
                                                                  {-0.4f, 0.4f, 0, 1, 1, 1, 1, 1}};
            const std::vector<std::uint32_t> uiIndices{0, 1, 2, 2, 3, 0};
            renderer.drawUi(uiVertices, uiIndices);
            renderFrames(window, renderer, 8);
            require(renderer.statistics().framePasses == 6,
                    "frame graph must add editor UI after the sun, local shadows, scene, HUD and "
                    "composite passes");
            // Non-default final-image controls run through the composite pass under strict
            // validation; invalid settings are rejected without changing the active ones.
            fps::renderer::PostProcessSettings graded;
            graded.exposure = 1.5f;
            graded.tonemapper = fps::renderer::Tonemapper::AcesFitted;
            graded.contrast = 1.1f;
            graded.saturation = 0.8f;
            graded.vignette = 0.35f;
            renderer.setAntiAliasingMethod(fps::renderer::AntiAliasingMethod::Fxaa);
            renderer.setPostProcess(graded);
            renderFrames(window, renderer, 6);
            bool rejected = false;
            try {
                renderer.setPostProcess({0.0f});
            } catch (const std::invalid_argument &) {
                rejected = true;
            }
            require(rejected && renderer.postProcess() == graded,
                    "invalid post-process settings must be rejected and leave the active ones");
            renderer.setAntiAliasingMethod(fps::renderer::AntiAliasingMethod::Off);
            renderFrames(window, renderer, 2);
            require(renderer.antiAliasingMethod() == fps::renderer::AntiAliasingMethod::Off,
                    "the project-level anti-aliasing method disables the composite FXAA filter");
            renderer.setAntiAliasingMethod(fps::renderer::AntiAliasingMethod::Fxaa);
            renderer.setPostProcess({});
            renderFrames(window, renderer, 2);
            require(renderer.statistics().validationErrors == 0 &&
                        renderer.statistics().validationWarnings == 0,
                    "graded composite must stay validation-clean");
            // Real depth-map acceptance: a lit cube projects a hard caster shadow onto a
            // checker-textured plane. The two floor points are one checker period apart so their
            // albedo is equivalent; the scene HDR readback isolates shadowing from display FXAA.
            fps::scene::Scene shadowScene;
            shadowScene.create("floor", {{0, 0, 0}, {12, .1f, 12}}, true, {1, 1, 1, 1}, 1, 0);
            shadowScene.create("shadow-caster", {{0, .55f, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1,
                               0);
            renderer.setScenario(shadowScene.entities());
            fps::scene::WorldLighting testLighting;
            testLighting.sunDirection = {.70710678f, .70710678f, 0};
            testLighting.sunColor = {1, 1, 1};
            testLighting.sunIntensity = 1.5f;
            testLighting.skyAmbient = {.12f, .12f, .12f};
            testLighting.groundAmbient = {.08f, .08f, .08f};
            renderer.setWorldLighting(testLighting);
            fps::core::Camera shadowCamera;
            shadowCamera.position = {0, 6, 6};
            shadowCamera.pitch = -.75f;
            renderer.setCamera(shadowCamera);
            renderFrames(window, renderer, 1);
            require(renderer.statistics().shadowDrawCalls >= 2,
                    "sun cascades must draw the plane and the caster");
            const auto capture = [&](fps::core::Vec3 point) {
                const auto uv = projectToNormalizedScreen(shadowCamera, point, 1280.0f / 720.0f);
                require(uv[0] > 0 && uv[0] < 1 && uv[1] > 0 && uv[1] < 1,
                        "shadow comparison floor point must be on screen");
                renderer.requestScenePixelReadback(uv[0], uv[1]);
                renderFrames(window, renderer, 1);
                return renderer.readScenePixel();
            };
            renderFrames(window, renderer, 3);
            const auto shadowPixel = capture({-.5f, .051f, 0});
            const auto litPixel = capture({2.5f, .051f, 0});
            require(renderer.statistics().shadowDrawCalls == 0 &&
                        renderer.statistics().sunShadowCachedCascades ==
                            renderer.statistics().sunCascades,
                    "a static scene seen from a still camera reuses every cached sun cascade");
            require(luminance(shadowPixel) + .02f < luminance(litPixel),
                    "pixel under the cube's sun shadow must be darker than lit floor");
            // Orthographic projection (ADR 0062): the same scene seen along parallel rays must
            // still shadow the floor (cascades fitted to the box), and a red box in front of a
            // green wall must occlude it at its true position with no perspective shrink.
            {
                fps::core::Camera orthoCamera;
                orthoCamera.position = {0, 24, 0};
                orthoCamera.pitch = -1.5707963f;
                orthoCamera.orthographic = true;
                orthoCamera.orthographicWidth = 12;
                renderer.setCamera(orthoCamera);
                renderFrames(window, renderer, 4);
                const auto orthoCapture = [&](const fps::core::Camera &view,
                                              fps::core::Vec3 point) {
                    const auto uv = projectToNormalizedScreen(view, point, 1280.0f / 720.0f);
                    require(uv[0] > 0 && uv[0] < 1 && uv[1] > 0 && uv[1] < 1,
                            "orthographic sample point must be on screen");
                    renderer.requestScenePixelReadback(uv[0], uv[1]);
                    renderFrames(window, renderer, 1);
                    return renderer.readScenePixel();
                };
                const auto orthoShadow = orthoCapture(orthoCamera, {-.5f, .051f, 0});
                const auto orthoLit = orthoCapture(orthoCamera, {2.5f, .051f, 0});
                require(luminance(orthoShadow) + .02f < luminance(orthoLit),
                        "orthographic top view must show the cube's sun shadow on the floor");
                fps::scene::Scene depthScene;
                depthScene.create("green-wall", {{0, 0, -5}, {10, 6, .2f}}, true, {.1f, 1, .1f, 1},
                                  1, 0);
                depthScene.create("red-box", {{0, 0, 5}, {2, 2, 2}}, true, {1, .1f, .1f, 1}, 1, 0);
                renderer.setScenario(depthScene.entities());
                fps::core::Camera sideCamera;
                sideCamera.position = {0, 0, 30};
                sideCamera.yaw = 0;
                sideCamera.pitch = 0;
                sideCamera.orthographic = true;
                sideCamera.orthographicWidth = 12;
                sideCamera.farPlane = 100;
                renderer.setCamera(sideCamera);
                renderFrames(window, renderer, 4);
                const auto boxPixel = orthoCapture(sideCamera, {0, 0, 5});
                const auto wallPixel = orthoCapture(sideCamera, {3.5f, 0, -5});
                require(boxPixel[0] > boxPixel[1] * 2 && wallPixel[1] > wallPixel[0] * 2,
                        "orthographic depth test: the red box occludes the green wall only where "
                        "it overlaps it");
                // The box is 2 m wide: a point 1.5 m to the side shows the wall, 0.5 m shows red,
                // at the box's true (undistorted) size even though it is 25 m nearer.
                const auto insideBox = orthoCapture(sideCamera, {.9f, 0, 5});
                const auto outsideBox = orthoCapture(sideCamera, {1.5f, 0, 5});
                require(insideBox[0] > insideBox[1] * 2 && outsideBox[1] > outsideBox[0] * 2,
                        "orthographic size must not depend on distance");
                require(renderer.statistics().validationErrors == 0,
                        "orthographic frames must stay validation-clean");
                renderer.setScenario(shadowScene.entities());
                renderer.setCamera(shadowCamera);
                renderFrames(window, renderer, 4);
            }
            // ADR 0053 cascaded sun shadows, scalability and video settings. A large plane with a
            // caster near the camera and another ~53 m away: both shadows must resolve (by
            // different cascades), the per-light cascade fields and the Shadows level must bound
            // them, and snapped cascades must stay cached while the camera creeps.
            {
                using fps::renderer::QualityLevel;
                int pixelWidth = 0, pixelHeight = 0;
                require(SDL_GetWindowSizeInPixels(native, &pixelWidth, &pixelHeight) &&
                            pixelWidth > 0 && pixelHeight > 0,
                        "cascade test needs the window size");
                const float aspect =
                    static_cast<float>(pixelWidth) / static_cast<float>(pixelHeight);
                fps::scene::Scene cascadeScene;
                cascadeScene.create("floor", {{0, 0, -20}, {200, .1f, 200}}, true, {1, 1, 1, 1}, 1,
                                    0);
                cascadeScene.create("near-caster", {{0, .55f, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1,
                                    0);
                cascadeScene.create("far-caster", {{0, .55f, -45}, {1, 1, 1}}, true, {1, 1, 1, 1},
                                    1, 0);
                renderer.setWorldLighting(testLighting);
                renderer.setScenario(cascadeScene.entities());
                fps::core::Camera cascadeCamera;
                cascadeCamera.position = {0, 3, 8};
                cascadeCamera.yaw = 0;
                cascadeCamera.pitch = -.2f;
                renderer.setCamera(cascadeCamera);
                renderFrames(window, renderer, 3);
                const auto sampleAt = [&](fps::core::Vec3 point) {
                    const auto uv = projectToNormalizedScreen(cascadeCamera, point, aspect);
                    require(uv[0] > 0 && uv[0] < 1 && uv[1] > 0 && uv[1] < 1,
                            "cascade comparison floor point must be on screen");
                    renderer.requestScenePixelReadback(uv[0], uv[1]);
                    renderFrames(window, renderer, 1);
                    return luminance(renderer.readScenePixel());
                };
                // The same floor pixels, unshadowed: the checker albedo cancels in every ratio.
                const fps::core::Vec3 nearPoint{-1.0f, .051f, 0}, farPoint{-1.0f, .051f, -45};
                fps::scene::WorldLighting unshadowedSun = testLighting;
                unshadowedSun.castShadows = false;
                renderer.setWorldLighting(unshadowedSun);
                renderFrames(window, renderer, 3);
                const float nearBase = sampleAt(nearPoint);
                const float farBase = sampleAt(farPoint);
                renderer.setWorldLighting(testLighting);
                renderFrames(window, renderer, 3);
                require(renderer.statistics().sunCascades == 3,
                        "the default sun uses three cascades");
                require(sampleAt(nearPoint) < nearBase * .5f,
                        "the near cascade resolves the near caster's shadow");
                require(sampleAt(farPoint) < farBase * .5f,
                        "a far cascade resolves the 45 m caster's shadow");

                // Per-light cascade fields: a Directional Light 30 m shadow distance leaves the
                // far caster unshadowed but keeps the near one, and its count sets the cascades.
                const auto withSun = [&](int cascades, float distance, bool shadows = true) {
                    auto lit = cascadeScene;
                    const auto id =
                        lit.create("sun", {{0, 20, 0}, {1, 1, 1}, {0, 0, -.785398f}}, false,
                                   {1, 1, 1, 1}, 1, 0, fps::scene::disabledCollider());
                    fps::scene::LightComponent sun;
                    sun.type = fps::scene::LightType::Directional;
                    sun.intensity = 1.5f;
                    sun.castShadows = shadows;
                    sun.numCascades = cascades;
                    sun.dynamicShadowDistance = distance;
                    lit.find(id)->light = sun;
                    renderer.setScenario(lit.entities());
                    renderFrames(window, renderer, 3);
                };
                withSun(2, 30);
                require(renderer.statistics().sunCascades == 2, "Num Cascades follows the light");
                require(sampleAt(nearPoint) < nearBase * .5f,
                        "inside Dynamic Shadow Distance the shadow is drawn");
                require(std::abs(sampleAt(farPoint) - farBase) < .02f,
                        "beyond Dynamic Shadow Distance there is no sun shadow");
                withSun(4, 100);
                require(renderer.statistics().sunCascades == 3,
                        "High caps the light's four cascades at three");
                require(sampleAt(farPoint) < farBase * .5f,
                        "a longer Dynamic Shadow Distance reaches the far caster");
                renderer.setQuality(fps::renderer::resolveQuality(
                    fps::renderer::scalabilityPreset(QualityLevel::Epic)));
                renderFrames(window, renderer, 3);
                require(renderer.statistics().sunCascades == 4,
                        "Epic allows the light's four cascades");
                require(sampleAt(farPoint) < farBase * .5f && sampleAt(nearPoint) < nearBase * .5f,
                        "four cascades resolve both shadows");
                renderer.setQuality(fps::renderer::resolveQuality(
                    fps::renderer::scalabilityPreset(QualityLevel::High)));

                // The Shadows level caps the cascades and scales the distance.
                renderer.setQuality(fps::renderer::resolveQuality(
                    fps::renderer::scalabilityPreset(QualityLevel::Low)));
                // Low also drops sky reflections, so it needs its own unshadowed baseline.
                withSun(4, 100, false);
                const float lowNearBase = sampleAt(nearPoint);
                const float lowFarBase = sampleAt(farPoint);
                withSun(4, 100, true);
                require(renderer.statistics().sunCascades == 1, "Low allows a single sun cascade");
                require(sampleAt(nearPoint) < lowNearBase * .5f,
                        "Low still shadows the near caster");
                require(std::abs(sampleAt(farPoint) - lowFarBase) < .02f,
                        "Low halves the shadow distance below the far caster");
                for (const auto level : {QualityLevel::Cinematic, QualityLevel::Epic,
                                         QualityLevel::Medium, QualityLevel::High}) {
                    renderer.setQuality(
                        fps::renderer::resolveQuality(fps::renderer::scalabilityPreset(level)));
                    renderFrames(window, renderer, 3);
                }
                require(renderer.quality() ==
                                fps::renderer::resolveQuality(
                                    fps::renderer::scalabilityPreset(QualityLevel::High)) &&
                            renderer.statistics().sunCascades == 3,
                        "restoring High restores three cascades");

                // Snapped cascades stay cached while the camera creeps by a couple of centimetres.
                withSun(3, 80);
                int fullyCached = 0, mostlyCached = 0;
                for (int step = 0; step < 40; ++step) {
                    cascadeCamera.position.x += .0005f;
                    renderer.setCamera(cascadeCamera);
                    renderFrames(window, renderer, 1);
                    const auto cached = renderer.statistics().sunShadowCachedCascades;
                    fullyCached += cached == 3;
                    mostlyCached += cached >= 2;
                }
                require(fullyCached >= 30 && mostlyCached >= 37,
                        "sub-texel camera movement keeps the texel-snapped cascades cached");
                // A real move (eight metres) re-renders the cascades.
                cascadeCamera.position.x += 8.f;
                renderer.setCamera(cascadeCamera);
                renderFrames(window, renderer, 1);
                require(renderer.statistics().sunShadowCachedCascades < 3 &&
                            renderer.statistics().shadowDrawCalls > 0,
                        "moving the camera re-renders the cascades that moved");
                cascadeCamera.position.x -= 8.f;
                renderer.setCamera(cascadeCamera);
                renderFrames(window, renderer, 2);

                // Hybrid cache: a moving caster (no static collider) shares the cascades with the
                // static scene. The static casters are cached per cascade and copied in; only
                // the mover is redrawn each frame, and both shadows resolve.
                const fps::core::Vec3 moverPoint{-5.0f, .051f, 0};
                renderer.setScenario(cascadeScene.entities());
                renderFrames(window, renderer, 3);
                const float moverBase = sampleAt(moverPoint);
                auto mixed = cascadeScene;
                const auto moverId =
                    mixed.create("mover", {{-4, .55f, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0,
                                 fps::scene::disabledCollider());
                renderer.setScenario(mixed.entities());
                renderFrames(window, renderer, 1);
                require(renderer.statistics().sunShadowStaticRenders >=
                            renderer.statistics().sunCascades - 1,
                        "the first frame with a mover builds the static caster caches");
                for (int step = 1; step <= 6; ++step) {
                    mixed.find(moverId)->transform.position = {-4, .55f,
                                                               .01f * static_cast<float>(step)};
                    renderer.setScenario(mixed.entities());
                    renderFrames(window, renderer, 1);
                    const auto moving = renderer.statistics();
                    require(moving.sunShadowStaticRenders == 0 &&
                                moving.sunShadowCachedCascades == 0 &&
                                moving.shadowDrawCalls >= 1 &&
                                moving.shadowDrawCalls <= moving.sunCascades,
                            "a moving caster redraws only itself; the static casters come from the "
                            "cache");
                }
                mixed.find(moverId)->transform.position = {-4, .55f, 0};
                renderer.setScenario(mixed.entities());
                renderFrames(window, renderer, 2);
                require(sampleAt(nearPoint) < nearBase * .5f,
                        "the cached static shadow survives the copy next to a mover");
                require(sampleAt(moverPoint) < moverBase * .5f,
                        "the mover's own shadow is added on top of the cached static shadows");
                renderer.setScenario(cascadeScene.entities());
                renderFrames(window, renderer, 3);

                // Resolution scale: the scene renders smaller, the shadows still resolve and the
                // composite resamples without validation complaints.
                renderer.setResolutionScale(50);
                renderFrames(window, renderer, 3);
                require(renderer.statistics().renderWidth ==
                                (static_cast<unsigned>(pixelWidth) + 1) / 2 &&
                            renderer.statistics().renderHeight ==
                                (static_cast<unsigned>(pixelHeight) + 1) / 2,
                        "r.ScreenPercentage 50 halves the scene target");
                require(sampleAt(nearPoint) < nearBase * .5f,
                        "the half-resolution scene still shows the sun shadow");
                renderer.setResolutionScale(100);
                renderFrames(window, renderer, 3);
                require(renderer.statistics().renderWidth == static_cast<unsigned>(pixelWidth),
                        "100 percent restores the full-size scene target");
                bool badScale = false;
                try {
                    renderer.setResolutionScale(10);
                } catch (const std::invalid_argument &) {
                    badScale = true;
                }
                require(badScale && renderer.resolutionScale() == 100,
                        "an out-of-range resolution scale is rejected");
                auto unusable = renderer.quality();
                unusable.maxCascades = 0;
                bool badQuality = false;
                try {
                    renderer.setQuality(unusable);
                } catch (const std::invalid_argument &) {
                    badQuality = true;
                }
                require(badQuality && renderer.quality().maxCascades == 3,
                        "unusable quality values are rejected and leave the active ones");

                // Frame-rate limit.
                renderer.setMaxFps(60);
                const auto limitStart = std::chrono::steady_clock::now();
                renderFrames(window, renderer, 20);
                const auto limited = std::chrono::steady_clock::now() - limitStart;
                require(limited >= std::chrono::milliseconds(300) && renderer.maxFps() == 60,
                        "t.MaxFPS 60 paces 20 frames to at least ~0.33 s");
                renderer.setMaxFps(0);
                bool badFps = false;
                try {
                    renderer.setMaxFps(-1);
                } catch (const std::invalid_argument &) {
                    badFps = true;
                }
                require(badFps && renderer.maxFps() == 0,
                        "a negative frame-rate limit is rejected");

                // GPU timestamps report the shadow, scene and present passes.
                renderFrames(window, renderer, 4);
                const auto timing = renderer.statistics();
                require(timing.gpuSceneMilliseconds + timing.gpuShadowMilliseconds +
                                timing.gpuPresentMilliseconds >
                            0,
                        "GPU pass timings are reported");

                // Global Illumination off flattens the hemispheric ambient.
                fps::scene::WorldLighting ambientOnly = testLighting;
                ambientOnly.sunIntensity = 0;
                ambientOnly.castShadows = false;
                renderer.setWorldLighting(ambientOnly);
                renderer.setScenario(cascadeScene.entities());
                renderFrames(window, renderer, 3);
                const float hemispheric = sampleAt({2.5f, .051f, 0});
                auto flat = fps::renderer::scalabilityPreset(QualityLevel::High);
                flat[fps::renderer::ScalabilityGroup::GlobalIllumination] = QualityLevel::Low;
                renderer.setQuality(fps::renderer::resolveQuality(flat));
                renderFrames(window, renderer, 3);
                const float flatAmbient = sampleAt({2.5f, .051f, 0});
                require(flatAmbient < hemispheric * .92f && flatAmbient > hemispheric * .75f,
                        "Global Illumination Off uses a flat ambient (mean of sky and ground)");
                renderer.setQuality(fps::renderer::resolveQuality(
                    fps::renderer::scalabilityPreset(QualityLevel::High)));
                renderer.setWorldLighting(testLighting);
                renderFrames(window, renderer, 3);
                require(renderer.statistics().validationErrors == 0 &&
                            renderer.statistics().validationWarnings == 0,
                        "cascades, scalability and video settings must stay validation-clean");
                renderer.setCamera(shadowCamera);
                renderer.setScenario(shadowScene.entities());
                renderFrames(window, renderer, 2);
            }
            // ADR 0050 local lights: each comparison reads the same floor pixel with and without
            // the light, so the checker albedo cancels out and only the light's contribution
            // remains. The sun is off so local lights are the only direct light.
            {
                fps::scene::Scene lightScene;
                lightScene.create("floor", {{0, 0, 0}, {12, .1f, 12}}, true, {1, 1, 1, 1}, 1, 0);
                fps::scene::WorldLighting dark = testLighting;
                dark.sunIntensity = 0;
                dark.castShadows = false;
                renderer.setWorldLighting(dark);
                renderer.setScenario(lightScene.entities());
                renderFrames(window, renderer, 2);
                // The window may have been resized by an earlier cycle: project with its aspect.
                int pixelWidth = 0, pixelHeight = 0;
                require(SDL_GetWindowSizeInPixels(native, &pixelWidth, &pixelHeight) &&
                            pixelWidth > 0 && pixelHeight > 0,
                        "light test needs the window size");
                const auto sample = [&](fps::core::Vec3 point) {
                    const auto uv = projectToNormalizedScreen(shadowCamera, point,
                                                              static_cast<float>(pixelWidth) /
                                                                  static_cast<float>(pixelHeight));
                    require(uv[0] > 0 && uv[0] < 1 && uv[1] > 0 && uv[1] < 1,
                            "light comparison floor point must be on screen");
                    renderer.requestScenePixelReadback(uv[0], uv[1]);
                    renderFrames(window, renderer, 1);
                    return renderer.readScenePixel();
                };
                const fps::core::Vec3 centre{0, .051f, 0}, edge{.8f, .051f, 0},
                    outside{2, .051f, 0}, far{4.5f, .051f, 0};
                const auto baseCentre = luminance(sample(centre));
                const auto baseEdge = luminance(sample(edge));
                const auto baseOutside = luminance(sample(outside));
                const auto baseFar = luminance(sample(far));
                require(renderer.statistics().visibleLights == 0,
                        "a scenario without lights shades no local lights");
                const auto withLight = [&](fps::scene::LightComponent light,
                                           fps::scene::Transform transform) {
                    auto lit = lightScene;
                    const auto id = lit.create("light", transform, false, {1, 1, 1, 1}, 1, 0,
                                               fps::scene::disabledCollider());
                    lit.find(id)->light = light;
                    renderer.setScenario(lit.entities());
                    renderFrames(window, renderer, 2);
                };
                fps::scene::LightComponent point;
                point.intensity = 5;
                point.radius = 3;
                withLight(point, {{0, 1, 0}, {1, 1, 1}});
                require(renderer.statistics().visibleLights == 1 &&
                            renderer.statistics().localLightCandidates == 1,
                        "one point light must be selected and uploaded");
                require(luminance(sample(centre)) > baseCentre + .2f,
                        "a point light must brighten the floor under it");
                require(std::abs(luminance(sample(far)) - baseFar) < .01f,
                        "a point light must add nothing beyond its attenuation radius");
                fps::scene::LightComponent spot;
                spot.type = fps::scene::LightType::Spot;
                spot.intensity = 40;
                spot.radius = 6;
                spot.innerConeDegrees = 10;
                spot.outerConeDegrees = 20;
                withLight(spot, {{0, 3, 0}, {1, 1, 1}});
                const float spotCentre = luminance(sample(centre)) - baseCentre;
                const float spotEdge = luminance(sample(edge)) - baseEdge;
                const float spotOutside = luminance(sample(outside)) - baseOutside;
                require(spotCentre > .2f && spotEdge > .01f && spotCentre > spotEdge * 1.2f,
                        "a spot light must be full inside its inner cone and fade at the edge");
                require(std::abs(spotOutside) < .01f,
                        "a spot light must add nothing outside its outer cone");
                fps::scene::LightComponent sun;
                sun.type = fps::scene::LightType::Directional;
                sun.intensity = 1.5f;
                withLight(sun, {{0, 6, 0}, {1, 1, 1}});
                require(luminance(sample(far)) > baseFar + .1f &&
                            renderer.statistics().visibleLights == 0,
                        "a Directional Light actor must replace the disabled World Settings sun");
                // ADR 0051 clustered lighting: 196 small point lights on a grid. Every cluster
                // lists only the few lights that reach it, and the shaded result equals the sum of
                // the individual lights (checked against the CPU falloff).
                {
                    constexpr float spacing = .8f, lampRadius = .9f, lampHeight = .5f;
                    std::vector<fps::core::Vec3> positions;
                    for (int ix = -7; ix < 7; ++ix)
                        for (int iz = -7; iz < 7; ++iz)
                            positions.push_back({(static_cast<float>(ix) + .5f) * spacing,
                                                 lampHeight,
                                                 (static_cast<float>(iz) + .5f) * spacing});
                    require(positions.size() == 196, "the cluster test uses 196 lights");
                    fps::scene::LightComponent lamp;
                    lamp.intensity = 2;
                    lamp.radius = lampRadius;
                    lamp.sourceRadius = .05f;
                    const auto lightsAt = [&](std::span<const fps::core::Vec3> where) {
                        auto many = lightScene;
                        for (const auto &position : where) {
                            const auto id =
                                many.create("lamp", {position, {1, 1, 1}}, false, {1, 1, 1, 1}, 1,
                                            0, fps::scene::disabledCollider());
                            many.find(id)->light = lamp;
                        }
                        renderer.setScenario(many.entities());
                        renderFrames(window, renderer, 2);
                    };
                    // A floor point between four lamps, so several overlap there.
                    const fps::core::Vec3 between{0, .051f, 0};
                    const auto expectedSum = [&](std::span<const fps::core::Vec3> where) {
                        double sum = 0;
                        for (const auto &position : where) {
                            const float dx = position.x - between.x, dy = position.y - between.y,
                                        dz = position.z - between.z;
                            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
                            sum += fps::renderer::localLightAttenuation(distance, lampRadius,
                                                                        lamp.sourceRadius) *
                                   (dy / distance);
                        }
                        return sum;
                    };
                    const auto fromEverything = expectedSum(positions);
                    // The same four-lamp neighbourhood on its own, as the unit of comparison.
                    const std::vector<fps::core::Vec3> neighbours{
                        positions[7 * 14 + 7], positions[7 * 14 + 6], positions[6 * 14 + 7],
                        positions[6 * 14 + 6]};
                    const double fromNeighbours = expectedSum(neighbours);
                    require(fromEverything > 0 &&
                                std::abs(fromEverything - fromNeighbours) < fromNeighbours * 1e-4,
                            "only the four nearest lamps reach the sample point");
                    lightsAt(neighbours);
                    const float fourLamps = luminance(sample(between)) - baseCentre;
                    require(fourLamps > .05f, "four overlapping lamps must light the floor");
                    lightsAt(positions);
                    const auto &stats = renderer.statistics();
                    require(stats.visibleLights == 196 && stats.localLightCandidates == 196,
                            "all 196 lamps fit the 256-light limit");
                    require(stats.clusterOverflow == 0 && stats.clusterOccupied > 0 &&
                                stats.clusterMaxLights < 40 && stats.clusterAssignments < 196u * 60,
                            "clusters hold a bounded number of lamps, not all 196");
                    const float allLamps = luminance(sample(between)) - baseCentre;
                    require(std::abs(allLamps - fourLamps) < fourLamps * .12f + .005f,
                            "196 clustered lamps must shade the pixel like its four neighbours");
                    // A lamp-free corner of the floor stays dark: the cluster there is empty.
                    const fps::core::Vec3 corner{0, .051f, -5.95f};
                    lightsAt(std::span<const fps::core::Vec3>{});
                    const float cornerDark = luminance(sample(corner));
                    lightsAt(positions);
                    require(std::abs(luminance(sample(corner)) - cornerDark) < .01f,
                            "a pixel beyond every lamp's radius is unaffected by the 196 lights");
                    // Moving every lamp keeps the result correct (the clusters are rebuilt).
                    std::vector<fps::core::Vec3> shifted = positions;
                    for (auto &position : shifted)
                        position.x += spacing * 3;
                    lightsAt(shifted);
                    require(renderer.statistics().clusterOverflow == 0 &&
                                std::abs((luminance(sample(between)) - baseCentre) - fourLamps) <
                                    fourLamps * .12f + .005f,
                            "shifting the lamp grid by whole cells leaves a symmetric pixel the "
                            "same");
                }
                // ADR 0051 local light shadows: shadowed vs lit floor points, with and without
                // the light's Cast Shadows flag, for a Spot (one map) and a Point (six faces).
                {
                    fps::scene::Scene blocker = lightScene;
                    const auto blockerId = blocker.create("blocker", {{0, 1.5f, 0}, {1, 1, 1}},
                                                          true, {1, 1, 1, 1}, 1, 0);
                    fps::renderer::RendererStats firstFrame;
                    const auto lightWith = [&](fps::scene::LightComponent light,
                                               fps::scene::Transform transform) {
                        auto lit = blocker;
                        const auto id = lit.create("light", transform, false, {1, 1, 1, 1}, 1, 0,
                                                   fps::scene::disabledCollider());
                        lit.find(id)->light = light;
                        renderer.setScenario(lit.entities());
                        renderFrames(window, renderer, 1);
                        firstFrame = renderer.statistics();
                        renderFrames(window, renderer, 2);
                    };
                    const fps::core::Vec3 underCube{0, .051f, 0}, beside{1.6f, .051f, 0.2f},
                        side{-1.7f, .051f, 0};
                    renderer.setScenario(blocker.entities());
                    renderFrames(window, renderer, 2);
                    const auto darkUnder = luminance(sample(underCube));
                    const auto darkBeside = luminance(sample(beside));
                    const auto darkSide = luminance(sample(side));

                    fps::scene::LightComponent shadowSpot;
                    shadowSpot.type = fps::scene::LightType::Spot;
                    shadowSpot.intensity = 160;
                    shadowSpot.radius = 10;
                    shadowSpot.innerConeDegrees = 35;
                    shadowSpot.outerConeDegrees = 50;
                    shadowSpot.castShadows = false;
                    lightWith(shadowSpot, {{0, 4, 0}, {1, 1, 1}});
                    const float unshadowedUnder = luminance(sample(underCube)) - darkUnder;
                    const float unshadowedBeside = luminance(sample(beside)) - darkBeside;
                    require(unshadowedUnder > .15f && unshadowedBeside > .15f &&
                                renderer.statistics().shadowedLights == 0 &&
                                renderer.statistics().localShadowDrawCalls == 0,
                            "without Cast Shadows a spot light reaches the floor under a blocker "
                            "and draws no shadow map");
                    shadowSpot.castShadows = true;
                    lightWith(shadowSpot, {{0, 4, 0}, {1, 1, 1}});
                    require(renderer.statistics().shadowedLights == 1 &&
                                renderer.statistics().shadowLayersUsed == 1 &&
                                firstFrame.localShadowDrawCalls >= 2 &&
                                renderer.statistics().shadowFallbacks == 0,
                            "a shadow-casting spot light renders one shadow map layer");
                    const float spotUnder = luminance(sample(underCube)) - darkUnder;
                    const float spotBeside = luminance(sample(beside)) - darkBeside;
                    require(spotUnder < unshadowedUnder * .35f,
                            "the spot light's shadow map darkens the floor under the blocker");
                    require(std::abs(spotBeside - unshadowedBeside) < unshadowedBeside * .08f,
                            "floor outside the shadow keeps the spot light's unshadowed value");

                    fps::scene::LightComponent shadowPoint;
                    shadowPoint.intensity = 70;
                    shadowPoint.radius = 9;
                    shadowPoint.sourceRadius = .1f;
                    shadowPoint.castShadows = false;
                    lightWith(shadowPoint, {{3, 2.2f, 0}, {1, 1, 1}});
                    const float pointOpen = luminance(sample(side)) - darkSide;
                    const float pointBeside = luminance(sample(beside)) - darkBeside;
                    require(pointOpen > .1f, "an unshadowed point light lights the far side");
                    shadowPoint.castShadows = true;
                    lightWith(shadowPoint, {{3, 2.2f, 0}, {1, 1, 1}});
                    require(renderer.statistics().shadowedLights == 1 &&
                                renderer.statistics().shadowLayersUsed == 6 &&
                                firstFrame.localShadowDrawCalls >= 6,
                            "a shadow-casting point light renders six cube faces");
                    const float pointShadowed = luminance(sample(side)) - darkSide;
                    const float pointBesideShadowed = luminance(sample(beside)) - darkBeside;
                    require(pointShadowed < pointOpen * .35f,
                            "the point light's cube shadow darkens the floor behind the blocker");
                    require(std::abs(pointBesideShadowed - pointBeside) < pointBeside * .08f,
                            "floor on the light's side of the blocker stays lit");

                    // Cached layers: an unchanged scene redraws no shadow map; moving the blocker
                    // redraws every face it can affect and the shadow follows it.
                    require(renderer.statistics().localShadowDrawCalls == 0 &&
                                renderer.statistics().localShadowCachedLayers == 6,
                            "a static scene reuses the cached cube shadow map");
                    {
                        auto moved = blocker;
                        moved.find(blockerId)->transform.position = {0, 1.5f, 1.6f};
                        const auto id =
                            moved.create("light", {{3, 2.2f, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1,
                                         0, fps::scene::disabledCollider());
                        moved.find(id)->light = shadowPoint;
                        renderer.setScenario(moved.entities());
                        renderFrames(window, renderer, 1);
                        require(renderer.statistics().localShadowDrawCalls >= 1 &&
                                    renderer.statistics().localShadowCachedLayers < 6,
                                "moving a caster redraws only the cube faces it touches");
                        renderFrames(window, renderer, 2);
                        const float afterMove = luminance(sample(side)) - darkSide;
                        require(afterMove > pointShadowed * 2 + .05f,
                                "the old shadow is gone once the caster moved away");
                    }
                    // Budget: three shadow-casting point lights, one slot allowed.
                    auto three = blocker;
                    for (const float x : {-3.f, 3.f, 0.f}) {
                        const auto id =
                            three.create("light", {{x, 2.5f, x == 0 ? 3.f : -3.f}, {1, 1, 1}},
                                         false, {1, 1, 1, 1}, 1, 0, fps::scene::disabledCollider());
                        three.find(id)->light = shadowPoint;
                    }
                    renderer.setShadowSettings({1, 512, 24});
                    renderer.setScenario(three.entities());
                    renderFrames(window, renderer, 3);
                    require(renderer.statistics().shadowCandidates == 3 &&
                                renderer.statistics().shadowedLights == 1 &&
                                renderer.statistics().shadowFallbacks == 2,
                            "only the budgeted number of lights get shadows; the rest fall back");
                    renderer.setShadowSettings({8, 1024, 12});
                    renderFrames(window, renderer, 3);
                    require(renderer.statistics().shadowedLights == 2 &&
                                renderer.statistics().shadowLayersUsed == 12 &&
                                renderer.statistics().shadowFallbacks == 1,
                            "a larger resolution and 12 layers fit two cube shadow maps");
                    renderer.setShadowSettings({8, 512, 24});
                    renderFrames(window, renderer, 3);
                    require(renderer.statistics().shadowedLights == 3 &&
                                renderer.statistics().shadowFallbacks == 0,
                            "restoring the default budget shadows all three lights");
                    bool rejectedSettings = false;
                    try {
                        renderer.setShadowSettings({1, 8, 4});
                    } catch (const std::invalid_argument &) {
                        rejectedSettings = true;
                    }
                    require(rejectedSettings && renderer.shadowSettings().resolution == 512,
                            "invalid shadow settings are rejected and leave the active ones");
                }
                // ADR 0051 multiple directional lights and the Sky Light ambient.
                {
                    const auto directional = [&](std::size_t count) {
                        auto sunScene = lightScene;
                        for (std::size_t index = 0; index < count; ++index) {
                            fps::scene::LightComponent dirLight;
                            dirLight.type = fps::scene::LightType::Directional;
                            dirLight.intensity = 1;
                            const auto id = sunScene.create(
                                "sun", {{0, 6, static_cast<float>(index)}, {1, 1, 1}}, false,
                                {1, 1, 1, 1}, 1, 0, fps::scene::disabledCollider());
                            sunScene.find(id)->light = dirLight;
                        }
                        renderer.setScenario(sunScene.entities());
                        renderFrames(window, renderer, 2);
                        return luminance(sample(centre));
                    };
                    renderer.setScenario(lightScene.entities());
                    renderFrames(window, renderer, 2);
                    const float ambientOnly = luminance(sample(centre));
                    const float oneSun = directional(1) - ambientOnly;
                    require(oneSun > .1f && renderer.statistics().extraDirectionalLights == 0,
                            "one directional light is the primary sun only");
                    const float twoSuns = directional(2) - ambientOnly;
                    require(renderer.statistics().extraDirectionalLights == 1 &&
                                std::abs(twoSuns - oneSun * 2) < oneSun * .1f,
                            "a second directional light adds its own lighting");
                    const float fourSuns = directional(4) - ambientOnly;
                    require(renderer.statistics().extraDirectionalLights == 3 &&
                                renderer.statistics().ignoredDirectionalLights == 0 &&
                                std::abs(fourSuns - oneSun * 4) < oneSun * .15f,
                            "four directional lights all contribute");
                    const float fiveSuns = directional(5) - ambientOnly;
                    require(renderer.statistics().extraDirectionalLights == 3 &&
                                renderer.statistics().ignoredDirectionalLights == 1 &&
                                std::abs(fiveSuns - fourSuns) < oneSun * .05f,
                            "a fifth directional light is ignored (and counted)");

                    // Sky Light: a pure red specified skyLight replaces the grey World Settings
                    // ambient.
                    auto skyScene = lightScene;
                    const auto skyId =
                        skyScene.create("skyLight", {{0, 8, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1,
                                        0, fps::scene::disabledCollider());
                    fps::scene::LightComponent skyLight;
                    skyLight.type = fps::scene::LightType::Sky;
                    skyLight.skySource = fps::scene::SkyLightSource::SpecifiedColor;
                    skyLight.color = {1, 0, 0, 1};
                    skyLight.lowerColor = {0, 0, 0, 1};
                    skyLight.intensity = 1;
                    skyScene.find(skyId)->light = skyLight;
                    renderer.setScenario(lightScene.entities());
                    renderFrames(window, renderer, 2);
                    const auto greyPixel = sample(centre);
                    renderer.setScenario(skyScene.entities());
                    renderFrames(window, renderer, 2);
                    const auto redPixel = sample(centre);
                    require(redPixel[0] > greyPixel[0] * 2 && redPixel[1] < greyPixel[1] * .1f &&
                                redPixel[2] < greyPixel[2] * .1f,
                            "a Sky Light replaces the World Settings ambient with its colour");
                    skyLight.enabled = false;
                    skyScene.find(skyId)->light = skyLight;
                    renderer.setScenario(skyScene.entities());
                    renderFrames(window, renderer, 2);
                    const auto fallback = sample(centre);
                    require(std::abs(fallback[0] - greyPixel[0]) < .005f &&
                                std::abs(fallback[1] - greyPixel[1]) < .005f,
                            "World Settings ambient is the fallback without an active Sky Light");

                    // ADR 0054 Material editor preview: an unsaved material drives the floor, and
                    // a value-only change (emissive) rebuilds its material set.
                    auto materialScene = lightScene;
                    for (const auto &entity : materialScene.entities())
                        if (entity.name == "floor")
                            materialScene.find(entity.id)->materialAsset =
                                "materials/editor-preview.fpsmat";
                    fps::scene::MaterialAsset glowing;
                    glowing.name = "Preview";
                    glowing.uvMode = fps::scene::MaterialUvMode::WorldTriplanar;
                    glowing.emissive = {2, 0, 0};
                    renderer.setMaterialPreview("materials/editor-preview.fpsmat", glowing);
                    renderer.setScenario(materialScene.entities());
                    renderFrames(window, renderer, 2);
                    const auto glowPixel = sample(centre);
                    glowing.emissive = {0, 0, 0};
                    renderer.setMaterialPreview("materials/editor-preview.fpsmat", glowing);
                    renderFrames(window, renderer, 2);
                    const auto plainPixel = sample(centre);
                    require(glowPixel[0] > plainPixel[0] + .3f &&
                                std::abs(glowPixel[1] - plainPixel[1]) < .02f,
                            "a material preview's emissive change reaches the screen");
                    renderer.setMaterialPreview("materials/editor-preview.fpsmat", std::nullopt);
                    renderer.setScenario(lightScene.entities());
                    renderFrames(window, renderer, 1);
                }
                require(renderer.statistics().validationErrors == 0 &&
                            renderer.statistics().validationWarnings == 0,
                        "local lights must stay validation-clean");
            }
            renderer.setWorldLighting(fps::scene::WorldLighting{});
            renderer.setCamera(fps::core::Camera{});
            renderer.setScenario({});
            renderFrames(window, renderer, 2);
            // Editor scenario path: a selected entity draws with a highlight; a constrained
            // viewport must not trip synchronization validation.
            auto scenario = fps::scene::Scene::defaultArena();
            renderer.setScenario(scenario.entities());
            renderer.setSelectedEntity(scenario.entities().front().id);
            renderer.setViewportRect(200, 10, 600, 400);
            renderFrames(window, renderer, 8);
            require(renderer.statistics().drawCalls == 14,
                    "scenario must draw meshes plus selected hull");
            auto missingResourceScene = scenario;
            const auto missingActor = missingResourceScene.entities().front().id;
            missingResourceScene.find(missingActor)->textureAsset = "imports/missing-texture.bmp";
            renderer.setScenario(missingResourceScene.entities());
            renderFrames(window, renderer, 2);
            const auto missingResource =
                renderer.resourceManager().inspect(renderer.resourceManager().identify(
                    fps::resources::ResourceKind::Image, "imports/missing-texture.bmp"));
            require(missingResource.state == fps::resources::ResourceState::Missing &&
                        renderer.statistics().drawCalls == 12,
                    "a missing scene resource must be diagnosed and skip only its actor draw");
            renderer.setScenario(scenario.entities());
            renderFrames(window, renderer, 2);
            require(renderer.statistics().drawCalls == 14,
                    "restoring a valid scenario must recover other scene rendering");
            if (cycle == 0) {
                const auto gpuTestAssets =
                    std::filesystem::temp_directory_path() /
                    ("fps-renderer-gpu-assets-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
                std::filesystem::create_directory(gpuTestAssets);
                std::filesystem::copy_file(fps::platform::executableDirectory() / "assets" /
                                               "checker.bmp",
                                           gpuTestAssets / "checker.bmp");
                renderer.setAssetRoot(gpuTestAssets);
                gpuMeshReference = makeGpuTriangle(gpuTestAssets);
                auto importedScenario = scenario;
                const auto model = importedScenario.create("gpu_model", {{3, 1, 0}, {2, 1, .01f}},
                                                           true, {.8f, .9f, 1, 1}, 1, 0);
                importedScenario.find(model)->meshAsset = gpuMeshReference;
                renderer.setScenario(importedScenario.entities());
                renderer.setSelectedEntity(model);
                renderFrames(window, renderer, 8);
                require(renderer.statistics().drawCalls == 15,
                        "static imported geometry and its selected outline must use actual GPU "
                        "indexed draws");
                gpuTextureReference =
                    fps::resources::importBitmap(gpuTestAssets, "checker.bmp", gpuTestAssets);
                importedScenario.find(model)->textureAsset = gpuTextureReference;
                renderer.setScenario(importedScenario.entities());
                renderFrames(window, renderer, 8);
                require(renderer.statistics().textureUploads == 2,
                        "BMP scene texture assignment must upload one cached image material");
                const auto beforeTextureReload = renderer.statistics();
                modifyBitmapAndAdvanceStamp(gpuTestAssets / gpuTextureReference);
                renderer.setScenario(importedScenario.entities());
                // Already-uploaded assets are re-checked for source edits at most every 250 ms.
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                renderFrames(window, renderer, 8);
                require(
                    renderer.statistics().textureUploads == 3,
                    "editing a cached source in place must reload the CPU resource and GPU image");
                require(renderer.statistics().deviceIdleWaits ==
                                beforeTextureReload.deviceIdleWaits &&
                            renderer.statistics().deferredReleases >
                                beforeTextureReload.deferredReleases,
                        "texture hot-reload must retire the old image/descriptor after in-flight "
                        "frames instead of stalling the device");
                gpuPngReference = makeGpuPng(gpuTestAssets);
                importedScenario.find(model)->textureAsset = gpuPngReference;
                renderer.setScenario(importedScenario.entities());
                renderFrames(window, renderer, 8);
                require(renderer.statistics().textureUploads == 4,
                        "PNG scene texture assignment must upload one cached image material");
                require(renderer.statistics().validationErrors == 0 &&
                            renderer.statistics().validationWarnings == 0,
                        "imported mesh vertex/index buffers must be valid under Vulkan "
                        "synchronization validation");

                const auto projectAssets =
                    fps::platform::executableDirectory().parent_path().parent_path().parent_path() /
                    "projects/fps-sandbox/assets";
                renderer.setAssetRoot(projectAssets);
                const std::string flagPath = "gameobjects/animated-flag.fpsmesh";
                const auto flag = renderer.resourceManager().loadMesh(flagPath);
                require(flag && !flag.data->skeleton.empty() && !flag.data->animations.empty(),
                        "GPU animation fixture must load the authored skeletal mesh and clip");
                auto flagScene = fps::scene::Scene{};
                const auto flagEntity = flagScene.create(
                    "GPU_animated_banner", {{0, 1, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
                flagScene.find(flagEntity)->meshAsset = flagPath;
                renderer.setScenario(flagScene.entities());
                fps::animation::AnimationSystem playback;
                playback.play(flagEntity, flag.data, {flag.data->animations.front().name, 1, true});
                playback.advance(.5);
                const auto deformed = playback.deform(flagEntity);
                renderer.setAnimatedMesh(flagEntity, flagPath, deformed);
                renderer.setSelectedEntity(flagEntity);
                renderFrames(window, renderer, 8);
                require(renderer.statistics().drawCalls == 2 &&
                            renderer.statistics().validationErrors == 0 &&
                            renderer.statistics().validationWarnings == 0,
                        "CPU-skinned vertices and selection hull must draw under strict Vulkan "
                        "validation");
                // Per-frame skinned updates are staged and uploaded per frame slot after its
                // fence wait: no full-device stall, still validation- and sync-clean.
                const auto beforeUpdates = renderer.statistics();
                for (int frame = 0; frame < 24; ++frame) {
                    playback.advance(1.0 / 60.0);
                    renderer.setAnimatedMesh(flagEntity, flagPath, playback.deform(flagEntity));
                    renderFrames(window, renderer, 1);
                }
                const auto afterUpdates = renderer.statistics();
                require(afterUpdates.deviceIdleWaits == beforeUpdates.deviceIdleWaits,
                        "per-frame CPU-skinned updates must not stall the whole device");
                require(afterUpdates.presentedFrames >= beforeUpdates.presentedFrames + 20,
                        "animated update frames must keep presenting");
                // Removing and recreating the override while frames are in flight retires the
                // old buffers instead of waiting for the device.
                renderer.setAnimatedMesh(flagEntity, flagPath, {});
                renderer.setAnimatedMesh(flagEntity, flagPath, playback.deform(flagEntity));
                renderFrames(window, renderer, 4);
                const auto afterReplace = renderer.statistics();
                require(afterReplace.deviceIdleWaits == beforeUpdates.deviceIdleWaits,
                        "replacing a CPU-skinned override must not stall the whole device");
                require(afterReplace.deferredReleases > afterUpdates.deferredReleases,
                        "in-flight skinned buffers must be retired through deferred release");
                require(afterReplace.validationErrors == 0 && afterReplace.validationWarnings == 0,
                        "deferred release and per-slot uploads must stay validation-clean "
                        "including synchronization validation");
                renderer.setAnimatedMesh(flagEntity, flagPath, {});
                renderer.setSelectedEntity(0);
                renderer.setScenario({});
                renderFrames(window, renderer, 2);
                renderer.setAssetRoot(gpuTestAssets);
                std::error_code cleanupError;
                std::filesystem::remove_all(gpuTestAssets, cleanupError);
            }
            renderer.setSelectedEntity(0);
            renderer.setScenario({});
            renderer.setViewportRect(0, 0, 0, 0);
            renderFrames(window, renderer, 4);
            fps::core::Camera camera;
            camera.position.x = 2;
            camera.yaw = 0.3f;
            renderer.setCamera(camera);
            renderFrames(window, renderer, 8);
            require(!strict || original.validationEnabled, "strict test requires validation");
            require(!strict || original.synchronizationValidation,
                    "strict GPU acceptance requires synchronization validation");
            require(SDL_SetWindowSize(native, 800 + cycle * 32, 600), "native resize failed");
            SDL_Delay(100);
            renderer.requestResize();
            renderFrames(window, renderer, 8);
            require(renderer.statistics().swapchainRecreations > original.swapchainRecreations,
                    "resize must recreate the swapchain");
            require(SDL_MinimizeWindow(native), "native minimize failed");
            SDL_Delay(100);
            pump(window);
            require((SDL_GetWindowFlags(native) & SDL_WINDOW_MINIMIZED) != 0,
                    "native window did not minimize");
            require(!renderer.render(), "minimized window must skip rendering");
            require(SDL_RestoreWindow(native), "native restore failed");
            SDL_Delay(100);
            renderer.requestResize();
            renderFrames(window, renderer, 8);
            // r.VSync: off by default; on must rebuild the swapchain with FIFO and keep presenting.
            require(!renderer.vSync() && !renderer.statistics().presentMode.empty(),
                    "VSync must default off with a reported present mode");
            const auto beforeVSync = renderer.statistics();
            renderer.setVSync(true);
            renderFrames(window, renderer, 4);
            require(renderer.statistics().presentMode == "fifo" &&
                        renderer.statistics().swapchainRecreations >
                            beforeVSync.swapchainRecreations,
                    "VSync on must recreate the swapchain with FIFO presentation");
            renderer.setVSync(false);
            renderFrames(window, renderer, 4);
            if (cycle == 0)
                secondaryUiViewport(window, renderer);
            renderer.finish();
            const auto final = renderer.statistics();
            require(final.presentedFrames > original.presentedFrames,
                    "restored window must resume presentation");
            require(final.validationErrors == 0 && final.validationWarnings == 0,
                    "GPU scenario reported validation errors/warnings");
            require(
                final.textureUploads == (cycle == 0 ? 4u : 1u),
                "only resource revisions may upload textures; frames and resize must reuse cache");
        }
        std::cout << "GPU clear/resize/minimize/restore/reinitialization checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
