#pragma once

#include "engine/renderer/cascades.hpp"
#include "engine/renderer/post-process.hpp"
#include "engine/renderer/scalability.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/scene/material-asset.hpp"
#include "engine/scene/scene.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fps::core {
class Log;
struct Camera;
} // namespace fps::core
namespace fps::platform {
class Window;
}
namespace fps::resources {
class ResourceManager;
}

namespace fps::renderer {

struct RendererStats {
    std::string deviceName;
    std::uint64_t presentedFrames = 0;
    std::uint64_t swapchainRecreations = 0;
    std::uint32_t validationWarnings = 0;
    std::uint32_t validationErrors = 0;
    bool validationEnabled = false;
    bool synchronizationValidation = false;
    std::uint32_t drawCalls = 0;
    std::uint32_t textureUploads = 0;
    // Full-device stalls (vkDeviceWaitIdle) taken outside shutdown. Per-frame paths such as
    // CPU-skinned vertex updates, mesh reloads and UI buffer growth must not add to this.
    std::uint64_t deviceIdleWaits = 0;
    // GPU buffers whose release was deferred until the frames that used them completed.
    std::uint64_t deferredReleases = 0;
    // Passes executed by the last frame graph (sun shadow, scene, composite, HUD, optional UI).
    std::uint32_t framePasses = 0;
    // Scene mesh submissions in the sun depth pass and CPU command-recording time for that pass.
    std::uint32_t shadowDrawCalls = 0;
    double shadowPassMilliseconds = 0;
    // Explicit image barriers recorded from frame graph transitions (cumulative).
    std::uint64_t graphBarriers = 0;
    // True when the scene renders to RGBA16F (HDR); false on the LDR swapchain-format fallback.
    bool hdrSceneColor = false;
    // Present mode of the live swapchain: "fifo" (VSync), "mailbox" or "immediate".
    std::string presentMode;
    // ADR 0050: enabled Point/Spot lights in the scenario last frame, and how many of them the
    // per-frame selection kept for shading (at most renderer::maxVisibleLights).
    std::uint32_t localLightCandidates = 0;
    std::uint32_t visibleLights = 0;
    // ADR 0051 clustered forward lighting (16 x 9 x 24 froxels): clusters holding at least one
    // light, the largest per-cluster count, stored light-cluster pairs and pairs dropped by the
    // per-cluster cap, last frame.
    std::uint32_t clusterOccupied = 0;
    std::uint32_t clusterMaxLights = 0;
    std::uint64_t clusterAssignments = 0;
    std::uint64_t clusterOverflow = 0;
    // Local light shadows: lights that asked for a shadow, got one, the layers they use, and the
    // requests that fell back to unshadowed because the budget or layers ran out.
    std::uint32_t shadowCandidates = 0;
    std::uint32_t shadowedLights = 0;
    std::uint32_t shadowLayersUsed = 0;
    std::uint32_t shadowFallbacks = 0;
    std::uint32_t localShadowDrawCalls = 0;
    // Shadow layers whose casters and light were unchanged, so last frame's map was reused.
    std::uint32_t localShadowCachedLayers = 0;
    double localShadowPassMilliseconds = 0;
    // CPU time gathering, ranking, clustering and uploading lights last frame.
    double lightingCpuMilliseconds = 0;
    // Directional lights lighting the scene beyond the primary sun, and ones beyond the limit.
    std::uint32_t extraDirectionalLights = 0;
    std::uint32_t ignoredDirectionalLights = 0;
    // ADR 0053: sun cascades rendered or reused last frame (draw calls and CPU recording time of
    // the cascades are `shadowDrawCalls` / `shadowPassMilliseconds`), and the scene target size
    // after the resolution scale.
    std::uint32_t sunCascades = 0;
    std::uint32_t sunShadowCachedCascades = 0;
    // Cascades whose static-caster cache was re-rendered last frame (the others reused it), and
    // triangles submitted to the sun cascades.
    std::uint32_t sunShadowStaticRenders = 0;
    std::uint64_t sunShadowTriangles = 0;
    std::uint32_t renderWidth = 0;
    std::uint32_t renderHeight = 0;
    // Scene meshes skipped last frame because they lie beyond the View Distance.
    std::uint32_t viewDistanceCulled = 0;
    // GPU time of the last completed frame's passes in milliseconds (timestamp queries), 0 when
    // the device offers none: sun and local shadow passes, scene, composite + HUD.
    double gpuShadowMilliseconds = 0;
    double gpuSceneMilliseconds = 0;
    double gpuPresentMilliseconds = 0;
    // ADR 0060: UI-only swapchains of secondary OS windows (editor asset editors), frames
    // presented on them, swapchain rebuilds (resize/out-of-date) and the device-idle waits they
    // took (viewport creation/destruction/resize only, never steady-state frames).
    std::uint32_t uiViewports = 0;
    std::uint64_t uiViewportFrames = 0;
    std::uint64_t uiViewportSwapchainRecreations = 0;
    std::uint64_t uiViewportDeviceIdleWaits = 0;
};

// Screen-space UI vertex (NDC position, font UV, straight-alpha RGBA). The editor converts
// ImGui draw data into these so no ImGui/Vulkan types enter the renderer's public API.
struct UiVertex {
    float x = 0;
    float y = 0;
    float u = 0;
    float v = 0;
    float r = 1;
    float g = 1;
    float b = 1;
    float a = 1;
};

// Point/Spot light shadow budget (ADR 0051), mirrored from project settings: at most
// `maxShadowedLights` lights get a shadow map per frame, from a pool of `layers` square depth
// layers of `resolution` texels (a Spot uses one layer, a Point six). Changing the resolution or
// layer count recreates the pool on the next frame.
struct ShadowSettings {
    std::uint32_t maxShadowedLights = 8;
    std::uint32_t resolution = 512;
    std::uint32_t layers = 24;
    bool operator==(const ShadowSettings &) const = default;
};

// Gameplay readouts. The shipped HUD is a `.fpsui` widget (ADR 0055) that binds to these values;
// the renderer's pixel HUD below only draws when no HUD widget is active.
struct HudState {
    bool crosshair = true;
    float hitMarkerSeconds = 0;
    // -1 hides the bar; 0..1 shows reload progress under the crosshair.
    float reloadProgress = -1;
    bool outOfAmmo = false;
    // Drawn numeric readouts; negative hides that readout.
    int magazine = -1;
    int reserve = -1;
    int targetHealth = -1;
    int playerHealth = -1;
    // ADR 0064 HUD bindings: the equipped weapon's display name (empty hides it) and the live
    // crosshair spread in radians (bloom plus recoil).
    std::string weaponName;
    float crosshairSpread = 0;
};

// Single main-thread Vulkan backend. Window and log must outlive this owner. Constructor
// failures unwind all initialized GPU resources; destruction waits for in-flight GPU work.
// No Vulkan/SDL types enter this public API. Owns built-in/cached static meshes, shaders, depth and
// material resources; editor scenario entities may reference project-relative cooked meshes.
class Renderer {
  public:
    Renderer(platform::Window &window, core::Log &log, bool requireValidation = false);
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    // Returns false when minimized, zero-sized, or rebuilding after out-of-date acquisition.
    // Hard Vulkan failures throw an operation-specific exception; never silently disable rendering.
    bool render();
    // Explicit completion check reports device/validation failures before success is returned.
    void finish();
    void requestResize();
    // Matches Unreal's r.VSync: off by default (uncapped, MAILBOX or IMMEDIATE when the surface
    // offers them); on locks presentation to the display refresh (FIFO). Rebuilds the swapchain
    // on the next frame when the value changes.
    void setVSync(bool enabled);
    bool vSync() const;
    void setCamera(const core::Camera &camera);
    // Per-target tint overrides (same order as scene::arenaTargets); empty keeps authored tints.
    void setTargetTints(std::span<const std::array<float, 4>> tints);
    void setHud(const HudState &hud);
    // Project-owned asset root used for imported meshes and material textures.
    void setAssetRoot(const std::filesystem::path &assetRoot);
    // Engine-owned CPU resource cache shared with editor diagnostics. Renderer uploads remain
    // GPU-owned.
    resources::ResourceManager &resourceManager();
    // Editor-only UI geometry. Uploads a straight-alpha RGBA font/UI atlas and submits indexed
    // triangles for the next render; no per-frame GPU allocation beyond a bounded dynamic buffer.
    void setUiTexture(std::uint32_t width, std::uint32_t height,
                      std::span<const std::uint8_t> rgba);
    void drawUi(std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices);
    // Game UI (ADR 0055): a second atlas and geometry layer drawn inside the constrained
    // viewport below the editor UI. Vertices are NDC of the full window, like drawUi. Uploading
    // a new atlas waits for the device, so hosts upload only when the atlas changed.
    void setGameUiTexture(std::uint32_t width, std::uint32_t height,
                          std::span<const std::uint8_t> rgba);
    void drawGameUi(std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices);
    // Editor scene override: draw mesh entities from an editable scene instead of the built-in
    // arena. An empty span restores the built-in confirm-scene.
    void setScenario(std::span<const scene::Entity> entities);
    // Live Material editor preview (ADR 0054): actors using the project `.fpsmat` at `path` render
    // with `material` (fully resolved) instead of the file until it is cleared with nullopt.
    void setMaterialPreview(const std::string &path,
                            const std::optional<scene::MaterialAsset> &material);
    // CPU-skinned per-entity vertex replacement for the active frame. Empty data removes the
    // override and returns that entity to its immutable ResourceManager mesh snapshot.
    void setAnimatedMesh(std::uint64_t entity, const std::string &asset,
                         std::span<const resources::MeshVertex> vertices);
    // Depth-tested, thin selected-mesh silhouette; 0 clears. Scenario path only.
    void setSelectedEntity(std::uint64_t id);
    // Multi-selection (ADR 0042): every listed entity gets the same silhouette; empty clears.
    void setSelectedEntities(std::span<const std::uint64_t> ids);
    // Confine the 3D scene (and optional UI) to a pixel rectangle for a contained editor viewport.
    // Zero width/height clears the constraint and uses the full attachment. Coordinates are in
    // framebuffer pixels with the origin at the top-left.
    void setViewportRect(std::uint32_t x, std::uint32_t y, std::uint32_t width,
                         std::uint32_t height);
    // Final-image controls applied by the composite pass. Throws std::invalid_argument for
    // non-finite or out-of-range values (see post-process.hpp); takes effect on the next frame.
    void setPostProcess(const PostProcessSettings &settings);
    PostProcessSettings postProcess() const;
    // Project Settings > Rendering chooses the supported image filter. The Anti-Aliasing
    // scalability group can disable it at Low; future methods remain reserved.
    void setAntiAliasingMethod(AntiAliasingMethod method);
    AntiAliasingMethod antiAliasingMethod() const;
    // Engine scalability (ADR 0053): the resolved quality of the eight scalability groups
    // (shadows, view distance, anti-aliasing, post processing, reflections, global illumination,
    // textures). Takes effect on the next frame; changing the Shadows level or the cascade
    // settings of the sun rebuilds the shadow maps, changing the Textures level re-uploads
    // imported bitmaps at the new size cap. The Effects level is applied by gameplay (FX pools).
    void setQuality(const ResolvedQuality &quality);
    ResolvedQuality quality() const;
    // r.ScreenPercentage: the scene renders at this percentage (25..200) of the window size and
    // is resampled by the composite pass; HUD and editor UI stay at full resolution. Rebuilds
    // the scene targets on the next frame when changed. Throws std::invalid_argument outside
    // 25..200.
    void setResolutionScale(float percent);
    float resolutionScale() const;
    // t.MaxFPS: presented frames are paced to at most this rate; 0 (default) is unlimited.
    // Throws std::invalid_argument for a negative or non-finite rate.
    void setMaxFps(float framesPerSecond);
    float maxFps() const;
    // Per-scene directional sun, ambient hemispheres, sky gradient and shadow-casting policy.
    // A Directional Light actor in the scenario replaces the sun part (ADR 0050); Point and Spot
    // light actors in the scenario are shaded as local lights.
    void setWorldLighting(const scene::WorldLighting &settings);
    // Local light shadow budget; throws std::invalid_argument outside 0..32 lights, 64..4096
    // texels and 0..96 layers. Takes effect on the next frame.
    void setShadowSettings(const ShadowSettings &settings);
    ShadowSettings shadowSettings() const;
    // Secondary-window UI (ADR 0060). A UI viewport is a UI-only swapchain attached to a window
    // created with platform::Window::createWindow; it draws editor UI geometry with the same
    // pipeline and font atlas as the main window, in the NDC of its own window. Create and
    // destroy on the main thread; destroying waits for the GPU once. Ids are never reused.
    using UiViewportId = std::uint32_t;
    UiViewportId createUiViewport(std::uint32_t platformWindow);
    void destroyUiViewport(UiViewportId viewport);
    // Draws and presents one batch. False while the window is minimized or the swapchain is
    // rebuilding after a resize/out-of-date result (retry next frame); hard failures throw.
    bool renderUiViewport(UiViewportId viewport, std::span<const UiVertex> vertices,
                          std::span<const std::uint32_t> indices);
    // Explicit one-pixel HDR scene readback for GPU diagnostics and renderer acceptance tests.
    // Coordinates are normalized within the rendered image; call readScenePixel after a frame.
    void requestScenePixelReadback(float normalizedX, float normalizedY);
    std::array<float, 4> readScenePixel();
    RendererStats statistics() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::renderer
