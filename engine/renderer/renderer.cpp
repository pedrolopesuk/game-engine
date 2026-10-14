#include "engine/renderer/renderer.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/log.hpp"
#include "engine/platform/window-native.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/cascades.hpp"
#include "engine/renderer/frame-graph.hpp"
#include "engine/renderer/hud-font.hpp"
#include "engine/renderer/ibl.hpp"
#include "engine/renderer/lighting.hpp"
#include "engine/renderer/scalability.hpp"
#include "engine/renderer/ui-viewports.hpp"
#include "engine/resources/builtin-mesh.hpp"
#include "engine/resources/image.hpp"
#include "engine/resources/mesh.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/arena.hpp"
#include "engine/scene/builtin-shapes.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/material-asset.hpp"
#include "engine/scene/scene-lights.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fps::renderer {
namespace {

void check(VkResult result, std::string_view operation) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error("renderer " + std::string(operation) +
                                 " failed (VkResult=" + std::to_string(result) +
                                 "); check graphics driver/validation logs");
    }
}

std::string quoted(std::string text) {
    for (auto &character : text) {
        if (character == '\n' || character == '\r' || character == '\t') {
            character = ' ';
        }
    }
    std::ostringstream output;
    output << std::quoted(text);
    return output.str();
}

template <typename Function>
Function load(PFN_vkGetInstanceProcAddr address, VkInstance instance, const char *name) {
    const auto function = reinterpret_cast<Function>(address(instance, name));
    if (!function) {
        throw std::runtime_error(std::string("renderer missing Vulkan entry point: ") + name);
    }
    return function;
}

#define FPS_INSTANCE_FUNCTIONS(X)                                                                  \
    X(vkDestroyInstance)                                                                           \
    X(vkEnumeratePhysicalDevices)                                                                  \
    X(vkGetPhysicalDeviceProperties)                                                               \
    X(vkGetPhysicalDeviceMemoryProperties)                                                         \
    X(vkGetPhysicalDeviceFormatProperties)                                                         \
    X(vkGetPhysicalDeviceFeatures)                                                                 \
    X(vkGetPhysicalDeviceQueueFamilyProperties)                                                    \
    X(vkGetPhysicalDeviceSurfaceSupportKHR)                                                        \
    X(vkEnumerateDeviceExtensionProperties)                                                        \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)                                                   \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR)                                                        \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)                                                   \
    X(vkCreateDevice)                                                                              \
    X(vkGetDeviceProcAddr)                                                                         \
    X(vkDestroySurfaceKHR)

#define FPS_DEVICE_FUNCTIONS(X)                                                                    \
    X(vkDestroyDevice)                                                                             \
    X(vkGetDeviceQueue)                                                                            \
    X(vkDeviceWaitIdle)                                                                            \
    X(vkCreateSwapchainKHR)                                                                        \
    X(vkDestroySwapchainKHR)                                                                       \
    X(vkGetSwapchainImagesKHR)                                                                     \
    X(vkCreateImageView)                                                                           \
    X(vkDestroyImageView)                                                                          \
    X(vkCreateRenderPass)                                                                          \
    X(vkDestroyRenderPass)                                                                         \
    X(vkCreateFramebuffer)                                                                         \
    X(vkDestroyFramebuffer)                                                                        \
    X(vkCreateCommandPool)                                                                         \
    X(vkDestroyCommandPool)                                                                        \
    X(vkAllocateCommandBuffers)                                                                    \
    X(vkFreeCommandBuffers)                                                                        \
    X(vkResetCommandBuffer)                                                                        \
    X(vkBeginCommandBuffer)                                                                        \
    X(vkEndCommandBuffer)                                                                          \
    X(vkCmdBeginRenderPass)                                                                        \
    X(vkCmdEndRenderPass)                                                                          \
    X(vkCreateSemaphore)                                                                           \
    X(vkDestroySemaphore)                                                                          \
    X(vkCreateFence)                                                                               \
    X(vkDestroyFence)                                                                              \
    X(vkWaitForFences)                                                                             \
    X(vkResetFences)                                                                               \
    X(vkAcquireNextImageKHR)                                                                       \
    X(vkQueueSubmit)                                                                               \
    X(vkQueuePresentKHR)                                                                           \
    X(vkCreateBuffer)                                                                              \
    X(vkDestroyBuffer)                                                                             \
    X(vkGetBufferMemoryRequirements)                                                               \
    X(vkAllocateMemory)                                                                            \
    X(vkFreeMemory)                                                                                \
    X(vkBindBufferMemory)                                                                          \
    X(vkMapMemory)                                                                                 \
    X(vkUnmapMemory)                                                                               \
    X(vkCreateImage)                                                                               \
    X(vkDestroyImage)                                                                              \
    X(vkGetImageMemoryRequirements)                                                                \
    X(vkBindImageMemory)                                                                           \
    X(vkCreateShaderModule)                                                                        \
    X(vkDestroyShaderModule)                                                                       \
    X(vkCreatePipelineLayout)                                                                      \
    X(vkDestroyPipelineLayout)                                                                     \
    X(vkCreateGraphicsPipelines)                                                                   \
    X(vkDestroyPipeline)                                                                           \
    X(vkCmdBindPipeline)                                                                           \
    X(vkCmdSetViewport)                                                                            \
    X(vkCmdSetScissor)                                                                             \
    X(vkCmdBindVertexBuffers)                                                                      \
    X(vkCmdBindIndexBuffer)                                                                        \
    X(vkCmdPushConstants)                                                                          \
    X(vkCmdDrawIndexed)                                                                            \
    X(vkCmdCopyImageToBuffer)                                                                      \
    X(vkCmdPipelineBarrier)                                                                        \
    X(vkCmdCopyBufferToImage)                                                                      \
    X(vkCmdBlitImage)                                                                              \
    X(vkCreateSampler)                                                                             \
    X(vkDestroySampler)                                                                            \
    X(vkCreateDescriptorSetLayout)                                                                 \
    X(vkDestroyDescriptorSetLayout)                                                                \
    X(vkCreateDescriptorPool)                                                                      \
    X(vkDestroyDescriptorPool)                                                                     \
    X(vkAllocateDescriptorSets)                                                                    \
    X(vkFreeDescriptorSets)                                                                        \
    X(vkUpdateDescriptorSets)                                                                      \
    X(vkCmdBindDescriptorSets)                                                                     \
    X(vkCmdDraw)                                                                                   \
    X(vkCmdCopyImage)                                                                              \
    X(vkCreateQueryPool)                                                                           \
    X(vkDestroyQueryPool)                                                                          \
    X(vkCmdResetQueryPool)                                                                         \
    X(vkCmdWriteTimestamp)                                                                         \
    X(vkGetQueryPoolResults)

} // namespace

struct Renderer::Impl {
    static constexpr std::size_t framesInFlight = 2;
    SDL_Window *window;
    platform::Window &platformWindow;
    // Secondary-window UI swapchains (ADR 0060); created on first use, destroyed before the
    // device.
    std::unique_ptr<detail::UiViewports> uiViewports;
    VkColorSpaceKHR swapchainColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    core::Log &log;
    std::filesystem::path assetRoot;
    resources::ResourceManager resourceManager;
    RendererStats stats;
    std::atomic<std::uint32_t> errors{0};
    std::atomic<std::uint32_t> warnings{0};
    PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    PFN_vkCreateDebugUtilsMessengerEXT createMessenger = nullptr;
    PFN_vkDestroyDebugUtilsMessengerEXT destroyMessenger = nullptr;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    std::uint32_t graphicsFamily = 0;
    std::uint32_t presentFamily = 0;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    VkQueue presentQueue = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipeline selectionPipeline = VK_NULL_HANDLE;
    VkPipeline skyPipeline = VK_NULL_HANDLE;
    VkPipelineLayout overlayLayout = VK_NULL_HANDLE;
    VkPipeline overlayPipeline = VK_NULL_HANDLE;
    VkShaderModule vertexShader = VK_NULL_HANDLE;
    VkShaderModule fragmentShader = VK_NULL_HANDLE;
    VkShaderModule skyVertex = VK_NULL_HANDLE;
    VkShaderModule skyFragment = VK_NULL_HANDLE;
    VkShaderModule overlayVertex = VK_NULL_HANDLE;
    VkShaderModule overlayFragment = VK_NULL_HANDLE;
    HudState hud;
    std::array<std::array<float, 4>, scene::arenaTargets.size()> targetTints{};
    struct OverlayPush {
        std::array<float, 4> rect;
        std::array<float, 4> color;
    };
    static_assert(sizeof(OverlayPush) == 32);
    VkPipelineLayout uiLayout = VK_NULL_HANDLE;
    VkPipeline uiPipeline = VK_NULL_HANDLE;
    VkShaderModule uiVertex = VK_NULL_HANDLE;
    VkShaderModule uiFragment = VK_NULL_HANDLE;
    VkDescriptorSetLayout uiSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool uiPool = VK_NULL_HANDLE;
    // One sampled RGBA atlas with its descriptor set. `uiTexture` serves the editor UI and debug
    // overlays; `gameUiTexture` serves the game UI (ADR 0055), drawn below the editor UI.
    struct UiTexture {
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        bool ready = false;
    };
    UiTexture uiTexture;
    UiTexture gameUiTexture;
    std::vector<UiVertex> uiVertices;
    std::vector<std::uint32_t> uiIndices;
    std::vector<UiVertex> gameUiVertices;
    std::vector<std::uint32_t> gameUiIndices;
    VkBuffer meshBuffer = VK_NULL_HANDLE;
    VkDeviceMemory meshMemory = VK_NULL_HANDLE;
    VkDeviceSize indexOffset = 0;
    VkImage texture = VK_NULL_HANDLE;
    VkDeviceMemory textureMemory = VK_NULL_HANDLE;
    VkImageView textureView = VK_NULL_HANDLE;
    // Engine fallbacks for empty material slots (ADR 0054): opaque white as colour and as data.
    struct UploadedImage {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        std::uint32_t levels = 1;
    };
    UploadedImage whiteColor;
    UploadedImage whiteData;
    UploadedImage flatNormal; // tangent-space +Z
    // Image-based lighting (ADR 0054): GGX-prefiltered sky reflection cube (lighting binding 5)
    // and split-sum BRDF table (binding 6), rebuilt when the sky or Reflections size changes.
    static constexpr std::uint32_t brdfLutSize = 64;
    UploadedImage environmentCube;
    UploadedImage brdfLut;
    VkSampler environmentSampler = VK_NULL_HANDLE;
    SkyGradient environmentSky{};
    unsigned environmentSize = 0;
    // One repeating trilinear sampler per anisotropy level 1, 2, 4, 8, 16 (ADR 0054); levels
    // above the GPU limit or without the samplerAnisotropy feature clamp down.
    static constexpr std::size_t samplerLevels = 5;
    std::array<VkSampler, samplerLevels> textureSamplers{};
    bool anisotropySupported = false;
    float deviceMaxAnisotropy = 1;
    VkDescriptorSetLayout materialLayout = VK_NULL_HANDLE;
    VkDescriptorPool materialPool = VK_NULL_HANDLE;
    // Material sets (ADR 0054): one per resolved surface, keyed by materialKey. `material` is
    // the engine default surface used by the built-in arena.
    static constexpr std::uint32_t maxMaterials = 256;
    static constexpr const char *defaultMaterialKey = "|engine-default";
    // std140 mirror of scene.frag's Material block.
    struct MaterialParameters {
        std::array<float, 4> baseColor{};
        std::array<float, 4> emissive{};
        std::array<float, 4> surface{};
        std::array<float, 4> options{};
        std::array<float, 4> sides{};
        bool operator==(const MaterialParameters &) const = default;
    };
    struct GpuMaterial {
        MaterialParameters parameters;
        VkDescriptorSet descriptor = VK_NULL_HANDLE;
        VkBuffer buffer = VK_NULL_HANDLE; // MaterialParameters uniform
        VkDeviceMemory memory = VK_NULL_HANDLE;
        std::array<VkImageView, 5> views{}; // base colour, ORM, emissive, opacity, normal
        VkSampler sampler = VK_NULL_HANDLE;
    };
    std::unordered_map<std::string, GpuMaterial> gpuMaterials;
    scene::MaterialAsset engineMaterial; // assets/default.fpsmat beside the executable
    std::unordered_map<std::string, scene::MaterialAsset> projectMaterials; // by .fpsmat path
    std::unordered_map<std::string, scene::MaterialAsset> materialPreviews; // editor overrides
    VkDescriptorSet material = VK_NULL_HANDLE;
    struct GpuTexture {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDeviceSize bytes = 0;
        std::uint64_t revision = 0;
        std::uint32_t sizeCap = 0; // Textures level cap the upload was built under (ADR 0053)
    };
    std::unordered_map<std::string, GpuTexture> importedTextures;
    VkDeviceSize importedTextureBytes = 0;
    std::unordered_map<std::string, std::string> reportedAssetFailures;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    struct Depth {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    // Cascaded sun shadow maps (ADR 0053): a depth array with one layer per cascade, a view and
    // framebuffer per layer, rebuilt when the cascade count or the map resolution changes. The
    // render pass is shared with the local light shadow maps.
    struct SunShadowConfig {
        std::uint32_t layers = 1;
        std::uint32_t resolution = 2048;
        bool operator==(const SunShadowConfig &) const = default;
    };
    SunShadowConfig appliedSunShadow;
    Depth shadowDepth; // image/memory + the whole-array view
    std::vector<VkImageView> sunShadowLayerViews;
    std::vector<VkFramebuffer> sunShadowFramebuffers;
    std::vector<std::uint64_t> sunShadowLayerKeys; // fingerprint each cascade was last drawn from
    std::uint64_t shadowIndexCount = 0; // indices submitted by drawShadowCaster since reset
    // Static casters of each cascade are cached here (same size as the cascades) and copied in
    // when moving casters share a cascade; `shadowLoadRenderPass` then draws them on top.
    Depth sunStaticDepth;
    std::vector<VkImageView> sunStaticLayerViews;
    std::vector<VkFramebuffer> sunStaticFramebuffers;
    std::vector<std::uint64_t> sunStaticLayerKeys;
    bool sunStaticReady = false;
    VkRenderPass shadowLoadRenderPass = VK_NULL_HANDLE;
    struct SunCaster {
        const scene::Entity *entity = nullptr;
        float reach = 0;
        bool animated = false;
        bool dynamic = false;
        std::uint64_t hash = 0;
    };
    std::vector<SunCaster> sunCasterInfos;
    std::vector<const scene::Entity *> sunStaticCasters;
    std::vector<const scene::Entity *> sunDynamicCasters;
    VkRenderPass shadowRenderPass = VK_NULL_HANDLE;
    VkSampler shadowSampler = VK_NULL_HANDLE;
    // This frame's sun cascades (empty count = no sun shadow) and the settings they came from.
    CascadeSet cascadeSet;
    CascadeSettings sunCascadeSettings;
    bool sunShadowActive = false;
    VkDescriptorSetLayout lightingLayout = VK_NULL_HANDLE;
    VkDescriptorPool lightingPool = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, framesInFlight> lightingSets{};
    std::array<VkBuffer, framesInFlight> lightingBuffers{};
    std::array<VkDeviceMemory, framesInFlight> lightingMemory{};
    bool shadowInitialized = false;
    // Point/Spot shadow maps (ADR 0051): one depth array, a view and framebuffer per layer.
    ShadowSettings shadowSettings;        // requested budget
    ShadowSettings appliedShadowSettings; // what the current array was built from
    Depth localShadowDepth;               // image/memory + the whole-array view
    std::vector<VkImageView> localShadowLayerViews;
    std::vector<VkFramebuffer> localShadowFramebuffers;
    VkSampler localShadowSampler = VK_NULL_HANDLE;
    VkShaderModule localShadowVertex = VK_NULL_HANDLE;
    VkPipelineLayout localShadowLayout = VK_NULL_HANDLE;
    VkPipeline localShadowPipeline = VK_NULL_HANDLE;
    bool localShadowInitialized = false;
    // Frame's shadow work: one render pass per layer (a Spot map, or one Point cube face).
    struct LocalShadowPass {
        std::uint32_t layer = 0;
        core::Mat4 viewProjection;
        core::Vec3 lightPosition;
        float radius = 0;
    };
    std::vector<LocalShadowPass> localShadowPasses;
    // Cached shadow layers (ADR 0051): the fingerprint of what each layer was last drawn from.
    std::vector<std::uint64_t> localShadowLayerKeys;
    std::vector<const scene::Entity *> localShadowCasters;
    // Clustered forward lighting buffers, one pair per frame slot (host visible, storage).
    std::array<VkBuffer, framesInFlight> localLightBuffers{};
    std::array<VkDeviceMemory, framesInFlight> localLightMemory{};
    std::array<VkBuffer, framesInFlight> clusterBuffers{};
    std::array<VkDeviceMemory, framesInFlight> clusterMemory{};
    ClusterGrid clusterGrid;
    scene::LightingSetup lightingSetup;
    scene::WorldLighting frameLighting; // effective lighting of the frame being recorded
    std::vector<Depth> depths;
    // Offscreen scene color per swapchain image. The scene render pass (scene, HUD, editor UI)
    // targets it; the composite pass samples it into the swapchain image. The frame graph's
    // color-attachment -> shader-read transition between them is recorded as an explicit barrier.
    std::vector<Depth> sceneColors;
    VkFormat swapchainFormat = VK_FORMAT_UNDEFINED;
    // Scene color format: RGBA16F (HDR) when the GPU can render, blend and sample it; otherwise the
    // swapchain format (LDR). Exposure/tonemapping then operate on clamped values.
    VkFormat sceneFormat = VK_FORMAT_UNDEFINED;
    bool swapchainSrgb = true;
    PostProcessSettings post;
    scene::WorldLighting worldLighting;
    std::vector<LocalLight> localLightScratch;
    VkBuffer pixelReadbackBuffer = VK_NULL_HANDLE;
    VkDeviceMemory pixelReadbackMemory = VK_NULL_HANDLE;
    bool pixelReadbackRequested = false;
    bool pixelReadbackAvailable = false;
    float pixelReadbackX = 0;
    float pixelReadbackY = 0;
    VkRenderPass presentRenderPass = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> presentFramebuffers;
    VkPipelineLayout compositeLayout = VK_NULL_HANDLE;
    VkPipeline compositePipeline = VK_NULL_HANDLE;
    VkShaderModule compositeVertex = VK_NULL_HANDLE;
    VkShaderModule compositeFragment = VK_NULL_HANDLE;
    VkSampler compositeSampler = VK_NULL_HANDLE;
    VkDescriptorPool compositePool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> compositeSets;
    core::Camera camera;
    struct Vertex {
        core::Vec3 position;
        core::Vec3 normal;
        std::array<float, 2> uv;
    };
    struct Push {
        core::Mat4 model;
        std::array<float, 4> tint;
        std::array<float, 4> uvScale;
        std::array<float, 4> material;
    };
    struct alignas(16) FrameLighting {
        core::Mat4 viewProjection;
        std::array<float, 4> sunDirectionIntensity{};
        std::array<float, 4> sunColorShadow{};
        std::array<float, 4> skyAmbient{};
        std::array<float, 4> groundAmbient{};
        // ADR 0053 quality: x = sky reflections on, y = flat ambient (Global Illumination off),
        // z = sun shadow PCF radius in texels, w = unused.
        std::array<float, 4> qualityParameters{};
        std::array<float, 4> horizonColor{};
        std::array<float, 4> zenithColor{};
        std::array<float, 4> cameraForward{};
        std::array<float, 4> cameraRight{};
        std::array<float, 4> cameraUp{};
        std::array<float, 4> cameraParameters{};
        std::array<float, 4> viewportOrigin{};
        // ADR 0051: camera position + local light count, cluster grid depth parameters, local
        // shadow parameters and the additional (non-primary) directional lights.
        std::array<float, 4> cameraPosition{};
        std::array<float, 4> clusterParameters{};
        std::array<float, 4> localShadowParameters{};
        std::array<float, 4> extraSunInfo{};
        std::array<std::array<float, 4>, 3> extraSunDirection{};
        std::array<std::array<float, 4>, 3> extraSunColor{};
        // ADR 0053 cascaded sun shadows: per-cascade orthographic matrix, far view depth of each
        // cascade, {cascade count, transition fraction, 0, 0} and per cascade {texel size in
        // metres, 1 / depth range in metres, 0, 0}.
        std::array<core::Mat4, maxShadowCascades> cascadeViewProjection;
        std::array<float, 4> cascadeSplits{};
        std::array<float, 4> cascadeParameters{};
        std::array<std::array<float, 4>, maxShadowCascades> cascadeTexel{};
    };
    // One local light in the std430 light buffer read by scene.frag (144 bytes).
    struct GpuLocalLight {
        std::array<float, 4> positionRadius{};
        std::array<float, 4> colorIntensity{};
        std::array<float, 4> directionSpot{};
        std::array<float, 4> parameters{};
        std::array<float, 4> shadowParameters{};
        core::Mat4 shadowMatrix;
    };
    std::vector<GpuLocalLight> gpuLights;
    static constexpr VkDeviceSize localLightBufferBytes = maxVisibleLights * 144;
    static constexpr VkDeviceSize clusterBufferBytes =
        static_cast<VkDeviceSize>(clusterCount) * 8 +
        static_cast<VkDeviceSize>(clusterCount) * maxLightsPerCluster * 4;
    static_assert(sizeof(Vertex) == 32 && sizeof(Push) == 112 && sizeof(FrameLighting) == 768 &&
                  sizeof(GpuLocalLight) == 144);
    VkExtent2D extent{};
    // Size of the offscreen scene color and depth: the swapchain extent scaled by the resolution
    // scale (r.ScreenPercentage). The composite pass resamples it to `extent`.
    VkExtent2D renderExtent{};
    // Scalability (ADR 0053).
    ResolvedQuality quality;
    AntiAliasingMethod antiAliasingMethod = AntiAliasingMethod::Fxaa;
    float resolutionScalePercent = 100;
    float appliedResolutionScalePercent = 100;
    float maxFps = 0;
    std::chrono::steady_clock::time_point framePacing{};
    // GPU timestamps (stats.gpu*Milliseconds): four per frame slot (frame start, after the shadow
    // passes, after the scene pass, frame end), read back once the slot's fence has signalled.
    static constexpr std::uint32_t timestampsPerFrame = 4;
    VkQueryPool timestampPool = VK_NULL_HANDLE;
    double timestampPeriodMilliseconds = 0;
    std::array<bool, 2> timestampsRecorded{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> framebuffers;
    // Presentation completion semaphores belong to acquired images, not frame slots.
    // Reacquiring the image guarantees its prior presentation wait has consumed the semaphore.
    std::vector<VkSemaphore> presentationReady;
    struct Frame {
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkBuffer uiVertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory uiVertexMemory = VK_NULL_HANDLE;
        VkDeviceSize uiVertexCapacity = 0;
        VkBuffer uiIndexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory uiIndexMemory = VK_NULL_HANDLE;
        VkDeviceSize uiIndexCapacity = 0;
    };
    std::array<Frame, framesInFlight> frames{};
    std::size_t currentFrame = 0;
    // Frame-lifetime tracking. Every frame submission gets a monotonically increasing index;
    // a fence wait on a slot proves its submission, and (queue submission order) every earlier
    // one, has completed. Buffers retired while frames are in flight are released only once all
    // submissions recorded before the retirement have completed, so no per-frame path needs a
    // full-device stall.
    std::uint64_t submittedFrames = 0;
    std::uint64_t completedFrames = 0;
    std::array<std::uint64_t, framesInFlight> slotSubmission{};
    struct RetiredBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        std::uint64_t releaseAfter = 0;
        // Optional image resources retired together (imported texture replacement).
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDescriptorSet descriptor = VK_NULL_HANDLE;
    };
    std::vector<RetiredBuffer> retiredBuffers;
    bool resizeRequested = true;
    bool vSyncEnabled = false;
    std::vector<scene::Entity> scenario;
    struct GpuMesh {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize indexOffset = 0;
        VkDeviceSize hullOffset = 0;
        VkDeviceSize bytes = 0;
        std::uint32_t indices = 0;
        std::uint32_t hullIndices = 0;
        std::uint64_t revision = 0;
    };
    std::unordered_map<std::string, GpuMesh> importedMeshes;
    std::chrono::steady_clock::time_point lastResourceRevisionCheck{};
    std::unordered_map<std::string, GpuMesh> builtinMeshes; // "builtin:<shape>" -> geometry
    // CPU-skinned meshes keep one buffer per frame slot. New vertices are staged on the CPU and
    // copied into a slot's buffer only after that slot's fence wait, so an update never writes
    // memory a submitted frame may still be reading.
    struct AnimatedGpuMesh {
        std::string asset;
        std::array<GpuMesh, framesInFlight> slots{};
        std::size_t vertexCount = 0;
        std::vector<resources::MeshVertex> pending;
        std::array<bool, framesInFlight> slotStale{};
    };
    std::unordered_map<std::uint64_t, AnimatedGpuMesh> animatedMeshes;
    VkDeviceSize importedMeshBytes = 0;
    bool useScenario = false;
    std::unordered_set<std::uint64_t> selectedEntities;
    bool viewportConstrained = false;
    VkRect2D viewportRect{};

#define FPS_DECLARE(name) PFN_##name name = nullptr;
    FPS_INSTANCE_FUNCTIONS(FPS_DECLARE)
    FPS_DEVICE_FUNCTIONS(FPS_DECLARE)
#undef FPS_DECLARE

    Impl(platform::Window &owner, core::Log &log)
        : window(platform::detail::WindowAccess::sdlWindow(owner)), platformWindow(owner), log(log),
          assetRoot(platform::executableDirectory() / "assets"), resourceManager(assetRoot) {}

    void clearImportedResources() {
        reportedAssetFailures.clear();
        projectMaterials.clear();
        if (!device ||
            (importedMeshes.empty() && importedTextures.empty() && animatedMeshes.empty()))
            return;
        waitDeviceIdle("wait before clearing project resource cache");
        releaseAllRetiredBuffers();
        for (const auto &[key, mesh] : importedMeshes) {
            (void)key;
            if (mesh.buffer)
                vkDestroyBuffer(device, mesh.buffer, nullptr);
            if (mesh.memory)
                vkFreeMemory(device, mesh.memory, nullptr);
        }
        importedMeshes.clear();
        importedMeshBytes = 0;
        for (const auto &[entity, animated] : animatedMeshes) {
            (void)entity;
            for (const auto &slot : animated.slots) {
                if (slot.buffer)
                    vkDestroyBuffer(device, slot.buffer, nullptr);
                if (slot.memory)
                    vkFreeMemory(device, slot.memory, nullptr);
            }
        }
        animatedMeshes.clear();
        // Project materials sample the textures released below; the engine default only uses
        // engine textures and stays.
        for (auto cached = gpuMaterials.begin(); cached != gpuMaterials.end();) {
            if (cached->first == defaultMaterialKey) {
                ++cached;
                continue;
            }
            destroyRetired({cached->second.buffer, cached->second.memory, 0, VK_NULL_HANDLE,
                            VK_NULL_HANDLE, cached->second.descriptor});
            cached = gpuMaterials.erase(cached);
        }
        for (const auto &[key, cachedTexture] : importedTextures) {
            (void)key;
            if (cachedTexture.view)
                vkDestroyImageView(device, cachedTexture.view, nullptr);
            if (cachedTexture.image)
                vkDestroyImage(device, cachedTexture.image, nullptr);
            if (cachedTexture.memory)
                vkFreeMemory(device, cachedTexture.memory, nullptr);
        }
        importedTextures.clear();
        importedTextureBytes = 0;
    }

    void reportAssetFailure(const std::string &key, const std::exception &error) {
        const auto detail = error.what();
        const auto previous = reportedAssetFailures.find(key);
        if (previous != reportedAssetFailures.end() && previous->second == detail)
            return;
        reportedAssetFailures[key] = detail;
        log.warning("subsystem=renderer event=resource-failed resource=" + quoted(key) +
                    " detail=" + quoted(detail));
        log.flush();
    }

    ~Impl() {
        cleanup();
    }

    static VKAPI_ATTR VkBool32 VKAPI_CALL
    debugMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                 const VkDebugUtilsMessengerCallbackDataEXT *data, void *user) noexcept {
        auto &self = *static_cast<Impl *>(user);
        const bool error = (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0;
        if (error) {
            ++self.errors;
        } else {
            ++self.warnings;
        }
        try {
            const auto message = "subsystem=renderer event=vulkan-validation detail=" +
                                 quoted(data && data->pMessage ? data->pMessage : "no message");
            if (error) {
                self.log.error(message);
            } else {
                self.log.warning(message);
            }
        } catch (...) {
            // Exceptions must never escape a Vulkan C callback, including logger sink failures.
            ++self.errors;
            std::fputs("renderer validation callback logging failed\n", stderr);
        }
        return VK_FALSE;
    }

    VkDebugUtilsMessengerCreateInfoEXT messengerInfo() {
        VkDebugUtilsMessengerCreateInfoEXT info{};
        info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        info.pfnUserCallback = debugMessage;
        info.pUserData = this;
        return info;
    }

    void initialize(bool requireValidation) {
        getInstanceProcAddr =
            reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        if (!getInstanceProcAddr) {
            throw std::runtime_error(std::string("renderer Vulkan loader unavailable: ") +
                                     SDL_GetError());
        }
        const auto createInstance =
            load<PFN_vkCreateInstance>(getInstanceProcAddr, nullptr, "vkCreateInstance");
        const auto enumerateLayers = load<PFN_vkEnumerateInstanceLayerProperties>(
            getInstanceProcAddr, nullptr, "vkEnumerateInstanceLayerProperties");
        const auto enumerateExtensions = load<PFN_vkEnumerateInstanceExtensionProperties>(
            getInstanceProcAddr, nullptr, "vkEnumerateInstanceExtensionProperties");
        std::uint32_t count = 0;
        check(enumerateLayers(&count, nullptr), "enumerate instance layers");
        std::vector<VkLayerProperties> layers(count);
        check(enumerateLayers(&count, layers.data()), "read instance layers");
        const bool hasLayer = std::any_of(layers.begin(), layers.end(), [](const auto &layer) {
            return std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0;
        });
        check(enumerateExtensions(nullptr, &count, nullptr), "enumerate instance extensions");
        std::vector<VkExtensionProperties> available(count);
        check(enumerateExtensions(nullptr, &count, available.data()), "read instance extensions");
        const bool hasDebug =
            std::any_of(available.begin(), available.end(), [](const auto &extension) {
                return std::strcmp(extension.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0;
            });
        // Validation (and synchronization validation) costs several ms per frame, so optimized
        // builds only enable it when a caller requires it or FPS_ENGINE_VULKAN_VALIDATION=1.
#ifdef NDEBUG
        const char *validationOverride = SDL_getenv("FPS_ENGINE_VULKAN_VALIDATION");
        const bool wantValidation =
            requireValidation || (validationOverride && validationOverride[0] == '1');
#else
        const bool wantValidation = true;
#endif
        stats.validationEnabled = wantValidation && hasLayer && hasDebug;
        if (hasLayer) {
            check(enumerateExtensions("VK_LAYER_KHRONOS_validation", &count, nullptr),
                  "enumerate validation extensions");
            std::vector<VkExtensionProperties> validationExtensions(count);
            check(enumerateExtensions("VK_LAYER_KHRONOS_validation", &count,
                                      validationExtensions.data()),
                  "read validation extensions");
            stats.synchronizationValidation =
                stats.validationEnabled &&
                std::any_of(validationExtensions.begin(), validationExtensions.end(),
                            [](const auto &extension) {
                                return std::strcmp(extension.extensionName,
                                                   VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME) == 0;
                            });
        }
        if (requireValidation && !stats.validationEnabled) {
            throw std::runtime_error("renderer validation required but unavailable; install the "
                                     "Vulkan SDK with VK_LAYER_KHRONOS_validation");
        }
        if (!stats.validationEnabled && wantValidation) {
            log.warning(
                "subsystem=renderer event=validation-unavailable action=install-vulkan-sdk");
        }
        Uint32 extensionCount = 0;
        const auto sdlExtensions = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
        if (!sdlExtensions) {
            throw std::runtime_error(std::string("renderer surface extension query failed: ") +
                                     SDL_GetError());
        }
        std::vector<const char *> extensions(sdlExtensions, sdlExtensions + extensionCount);
        if (stats.validationEnabled) {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            if (stats.synchronizationValidation) {
                extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
            }
        }
        const char *validationLayer = "VK_LAYER_KHRONOS_validation";
        VkApplicationInfo application{};
        application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        application.pApplicationName = "FPS Sandbox";
        application.pEngineName = "FPS Engine";
        application.apiVersion = VK_API_VERSION_1_1;
        auto debug = messengerInfo();
        const VkValidationFeatureEnableEXT synchronization =
            VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
        VkValidationFeaturesEXT validation{};
        validation.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
        validation.pNext = &debug;
        validation.enabledValidationFeatureCount = 1;
        validation.pEnabledValidationFeatures = &synchronization;
        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &application;
        info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();
        if (stats.validationEnabled) {
            info.enabledLayerCount = 1;
            info.ppEnabledLayerNames = &validationLayer;
            info.pNext = stats.synchronizationValidation ? static_cast<void *>(&validation)
                                                         : static_cast<void *>(&debug);
        }
        check(createInstance(&info, nullptr, &instance), "create Vulkan 1.1 instance");
#define FPS_LOAD_INSTANCE(name) name = load<PFN_##name>(getInstanceProcAddr, instance, #name);
        FPS_INSTANCE_FUNCTIONS(FPS_LOAD_INSTANCE)
#undef FPS_LOAD_INSTANCE
        if (stats.validationEnabled) {
            createMessenger = load<PFN_vkCreateDebugUtilsMessengerEXT>(
                getInstanceProcAddr, instance, "vkCreateDebugUtilsMessengerEXT");
            destroyMessenger = load<PFN_vkDestroyDebugUtilsMessengerEXT>(
                getInstanceProcAddr, instance, "vkDestroyDebugUtilsMessengerEXT");
            check(createMessenger(instance, &debug, nullptr, &messenger),
                  "create validation messenger");
            log.info(
                "subsystem=renderer event=validation-enabled layer=VK_LAYER_KHRONOS_validation");
            if (stats.synchronizationValidation) {
                log.info("subsystem=renderer event=synchronization-validation-enabled");
            }
        }
        if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface)) {
            throw std::runtime_error(std::string("renderer Vulkan surface creation failed: ") +
                                     SDL_GetError());
        }
        selectDevice();
        createLogicalDevice();
        createFrames();
        createSceneResources();
        recreateSwapchain();
        log.info("subsystem=renderer event=initialized api=Vulkan-1.1 device=" +
                 quoted(stats.deviceName));
        log.flush();
    }

    void selectDevice() {
        std::uint32_t count = 0;
        check(vkEnumeratePhysicalDevices(instance, &count, nullptr), "enumerate GPUs");
        std::vector<VkPhysicalDevice> candidates(count);
        check(vkEnumeratePhysicalDevices(instance, &count, candidates.data()), "read GPUs");
        int bestScore = -1;
        for (const auto candidate : candidates) {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(candidate, &properties);
            if (properties.apiVersion < VK_API_VERSION_1_1) {
                continue;
            }
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, families.data());
            auto graphics = std::numeric_limits<std::uint32_t>::max();
            auto present = graphics;
            for (std::uint32_t i = 0; i < count; ++i) {
                VkBool32 canPresent = VK_FALSE;
                check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &canPresent),
                      "query presentation support");
                const bool canDraw = families[i].queueCount > 0 &&
                                     (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
                if (canDraw && canPresent) {
                    graphics = present = i;
                    break;
                }
                if (canDraw && graphics == std::numeric_limits<std::uint32_t>::max()) {
                    graphics = i;
                }
                if (canPresent && present == std::numeric_limits<std::uint32_t>::max()) {
                    present = i;
                }
            }
            if (graphics == std::numeric_limits<std::uint32_t>::max() ||
                present == std::numeric_limits<std::uint32_t>::max()) {
                continue;
            }
            check(vkEnumerateDeviceExtensionProperties(candidate, nullptr, &count, nullptr),
                  "enumerate GPU extensions");
            std::vector<VkExtensionProperties> extensions(count);
            check(
                vkEnumerateDeviceExtensionProperties(candidate, nullptr, &count, extensions.data()),
                "read GPU extensions");
            if (!std::any_of(extensions.begin(), extensions.end(), [](const auto &extension) {
                    return std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) ==
                           0;
                })) {
                continue;
            }
            check(vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface, &count, nullptr),
                  "query surface formats");
            if (count == 0) {
                continue;
            }
            check(vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface, &count, nullptr),
                  "query present modes");
            if (count == 0) {
                continue;
            }
            const int score =
                properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 1000 : 100;
            if (score > bestScore) {
                bestScore = score;
                physicalDevice = candidate;
                graphicsFamily = graphics;
                presentFamily = present;
                stats.deviceName = properties.deviceName;
            }
        }
        if (!physicalDevice) {
            throw std::runtime_error(
                "renderer found no Vulkan 1.1 GPU with graphics/presentation/swapchain support; "
                "update the graphics driver");
        }
    }

    void createLogicalDevice() {
        const float priority = 1;
        const std::array families{graphicsFamily, presentFamily};
        std::array<VkDeviceQueueCreateInfo, 2> queues{};
        const std::uint32_t queueCount = graphicsFamily == presentFamily ? 1 : 2;
        for (std::uint32_t i = 0; i < queueCount; ++i) {
            queues[i].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queues[i].queueFamilyIndex = families[i];
            queues[i].queueCount = 1;
            queues[i].pQueuePriorities = &priority;
        }
        const char *extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        info.queueCreateInfoCount = queueCount;
        info.pQueueCreateInfos = queues.data();
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = &extension;
        VkPhysicalDeviceFeatures supported{};
        vkGetPhysicalDeviceFeatures(physicalDevice, &supported);
        VkPhysicalDeviceFeatures enabled{};
        enabled.samplerAnisotropy = supported.samplerAnisotropy;
        info.pEnabledFeatures = &enabled;
        anisotropySupported = supported.samplerAnisotropy == VK_TRUE;
        if (anisotropySupported) {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(physicalDevice, &properties);
            deviceMaxAnisotropy = properties.limits.maxSamplerAnisotropy;
        }
        check(vkCreateDevice(physicalDevice, &info, nullptr, &device), "create logical GPU device");
#define FPS_LOAD_DEVICE(name)                                                                      \
    name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));                       \
    if (!name) {                                                                                   \
        throw std::runtime_error("renderer missing device entry point: " #name);                   \
    }
        FPS_DEVICE_FUNCTIONS(FPS_LOAD_DEVICE)
#undef FPS_LOAD_DEVICE
        vkGetDeviceQueue(device, graphicsFamily, 0, &graphicsQueue);
        vkGetDeviceQueue(device, presentFamily, 0, &presentQueue);
    }

    std::uint32_t memoryType(std::uint32_t bits, VkMemoryPropertyFlags required) {
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice, &properties);
        for (std::uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
            if ((bits & (1u << i)) &&
                (properties.memoryTypes[i].propertyFlags & required) == required) {
                return i;
            }
        }
        throw std::runtime_error("renderer has no compatible GPU memory type");
    }

    void allocate(const VkMemoryRequirements &requirements, VkMemoryPropertyFlags flags,
                  VkDeviceMemory &memory) {
        VkMemoryAllocateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        info.allocationSize = requirements.size;
        info.memoryTypeIndex = memoryType(requirements.memoryTypeBits, flags);
        check(vkAllocateMemory(device, &info, nullptr, &memory), "allocate GPU memory");
    }

    // Counted full-device stall for rare, non-per-frame paths (asset-root change, texture reload,
    // swapchain recreation). Shutdown/finish waits are not counted.
    void waitDeviceIdle(std::string_view operation) {
        check(vkDeviceWaitIdle(device), operation);
        ++stats.deviceIdleWaits;
    }

    // Releases the buffer now when no frame has been submitted since the last completion
    // proof; otherwise defers it until every frame submitted so far has completed.
    void retireBuffer(VkBuffer buffer, VkDeviceMemory memory) noexcept {
        if (!buffer && !memory)
            return;
        if (submittedFrames == completedFrames) {
            if (buffer)
                vkDestroyBuffer(device, buffer, nullptr);
            if (memory)
                vkFreeMemory(device, memory, nullptr);
            return;
        }
        try {
            retiredBuffers.push_back({buffer, memory, submittedFrames});
            ++stats.deferredReleases;
        } catch (...) {
            // Out of host memory while deferring: fall back to a correct (but stalling) release.
            if (vkDeviceWaitIdle(device) != VK_SUCCESS)
                std::fputs("renderer GPU wait failed during deferred-release fallback\n", stderr);
            if (buffer)
                vkDestroyBuffer(device, buffer, nullptr);
            if (memory)
                vkFreeMemory(device, memory, nullptr);
        }
    }

    void destroyRetired(const RetiredBuffer &retired) noexcept {
        if (retired.descriptor)
            (void)vkFreeDescriptorSets(device, materialPool, 1, &retired.descriptor);
        if (retired.view)
            vkDestroyImageView(device, retired.view, nullptr);
        if (retired.image)
            vkDestroyImage(device, retired.image, nullptr);
        if (retired.buffer)
            vkDestroyBuffer(device, retired.buffer, nullptr);
        if (retired.memory)
            vkFreeMemory(device, retired.memory, nullptr);
    }

    // Same frame-lifetime rule as retireBuffer, for a replaced imported texture: its descriptor
    // may still be bound by frames in flight.
    void retireTexture(const GpuTexture &replaced) noexcept {
        retire({VK_NULL_HANDLE, replaced.memory, submittedFrames, replaced.image, replaced.view,
                VK_NULL_HANDLE});
    }

    // Destroys now when no frame is in flight, otherwise after the frames submitted so far.
    void retire(const RetiredBuffer &retired) noexcept {
        if (submittedFrames == completedFrames) {
            destroyRetired(retired);
            return;
        }
        try {
            retiredBuffers.push_back(retired);
            ++stats.deferredReleases;
        } catch (...) {
            if (vkDeviceWaitIdle(device) != VK_SUCCESS)
                std::fputs("renderer GPU wait failed during deferred-release fallback\n", stderr);
            destroyRetired(retired);
        }
    }

    void retireMesh(GpuMesh &mesh) noexcept {
        retireBuffer(mesh.buffer, mesh.memory);
        mesh.buffer = VK_NULL_HANDLE;
        mesh.memory = VK_NULL_HANDLE;
    }

    void releaseCompletedBuffers() noexcept {
        auto keep = retiredBuffers.begin();
        for (auto &retired : retiredBuffers) {
            if (retired.releaseAfter <= completedFrames) {
                destroyRetired(retired);
            } else {
                *keep++ = retired;
            }
        }
        retiredBuffers.erase(keep, retiredBuffers.end());
    }

    // Only valid once the device is idle (shutdown or after an explicit idle wait).
    void releaseAllRetiredBuffers() noexcept {
        completedFrames = submittedFrames;
        releaseCompletedBuffers();
    }

    void releaseAnimatedMesh(AnimatedGpuMesh &animated) noexcept {
        for (auto &slot : animated.slots) {
            importedMeshBytes -= slot.bytes;
            slot.bytes = 0;
            retireMesh(slot);
        }
    }

    // Called after the current slot's fence wait: that slot's buffers are no longer read by
    // the GPU, so staged skinned vertices can be written in place.
    void uploadStaleAnimatedSlots(std::size_t slot) {
        for (auto &[entity, animated] : animatedMeshes) {
            (void)entity;
            if (!animated.slotStale[slot])
                continue;
            auto &gpu = animated.slots[slot];
            void *mapped = nullptr;
            check(vkMapMemory(device, gpu.memory, 0, VK_WHOLE_SIZE, 0, &mapped),
                  "map CPU-skinned vertex buffer");
            std::memcpy(mapped, animated.pending.data(),
                        animated.pending.size() * sizeof(resources::MeshVertex));
            vkUnmapMemory(device, gpu.memory);
            animated.slotStale[slot] = false;
        }
    }

    GpuMesh &importedMesh(const std::string &asset) {
        const auto failureKey = assetRoot.generic_string() + "|mesh|" + asset;
        if (asset.empty() || asset.size() > 256 || asset.find("..") != std::string::npos ||
            std::filesystem::path(asset).is_absolute()) {
            throw std::runtime_error(
                "renderer mesh reference must be a project-relative cooked asset");
        }
        const auto resource = resourceManager.loadMesh(asset);
        if (!resource)
            throw std::runtime_error(resource.info.diagnostic.describe());
        reportedAssetFailures.erase(failureKey);
        const auto key = resource.info.id.value;
        if (const auto found = importedMeshes.find(key); found != importedMeshes.end()) {
            if (found->second.revision == resource.info.revision)
                return found->second;
            // In-flight frames may still draw the old revision; defer its release.
            importedMeshBytes -= found->second.bytes;
            retireMesh(found->second);
            importedMeshes.erase(found);
        }
        const auto &mesh = *resource.data;
        const VkDeviceSize vertexBytes = mesh.vertices.size() * sizeof(Vertex);
        const VkDeviceSize indexBytes = mesh.indices.size() * sizeof(std::uint32_t);
        const VkDeviceSize hullBytes = indexBytes;
        if (vertexBytes == 0 || indexBytes == 0 ||
            vertexBytes + indexBytes + hullBytes > 64 * 1024 * 1024 ||
            importedMeshBytes + vertexBytes + indexBytes + hullBytes > 256 * 1024 * 1024) {
            throw std::runtime_error("renderer cooked mesh exceeds GPU upload bounds");
        }
        GpuMesh gpu;
        VkBufferCreateInfo create{};
        create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        create.size = vertexBytes + indexBytes + hullBytes;
        create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device, &create, nullptr, &gpu.buffer), "create imported mesh buffer");
        try {
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, gpu.buffer, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     gpu.memory);
            check(vkBindBufferMemory(device, gpu.buffer, gpu.memory, 0),
                  "bind imported mesh buffer");
            void *mapped = nullptr;
            check(vkMapMemory(device, gpu.memory, 0, VK_WHOLE_SIZE, 0, &mapped),
                  "map imported mesh buffer");
            std::memcpy(mapped, mesh.vertices.data(), static_cast<std::size_t>(vertexBytes));
            std::memcpy(static_cast<char *>(mapped) + vertexBytes, mesh.indices.data(),
                        static_cast<std::size_t>(indexBytes));
            std::vector<std::uint32_t> reversed = mesh.indices;
            for (std::size_t triangle = 0; triangle < reversed.size(); triangle += 3) {
                std::swap(reversed[triangle + 1], reversed[triangle + 2]);
            }
            std::memcpy(static_cast<char *>(mapped) + vertexBytes + indexBytes, reversed.data(),
                        static_cast<std::size_t>(hullBytes));
            vkUnmapMemory(device, gpu.memory);
            gpu.indexOffset = vertexBytes;
            gpu.hullOffset = vertexBytes + indexBytes;
            gpu.bytes = vertexBytes + indexBytes + hullBytes;
            gpu.indices = static_cast<std::uint32_t>(mesh.indices.size());
            gpu.hullIndices = static_cast<std::uint32_t>(reversed.size());
            gpu.revision = resource.info.revision;
            const auto [inserted, fresh] = importedMeshes.emplace(key, gpu);
            if (!fresh)
                throw std::runtime_error("renderer imported-mesh cache key collision");
            importedMeshBytes += gpu.bytes;
            return inserted->second;
        } catch (...) {
            if (gpu.buffer)
                vkDestroyBuffer(device, gpu.buffer, nullptr);
            if (gpu.memory)
                vkFreeMemory(device, gpu.memory, nullptr);
            throw;
        }
    }

    // ADR 0040: non-cube built-in shapes are generated once and live for the renderer's lifetime
    // (the cube keeps its dedicated 16-bit buffer). Project cache clears never release them.
    void createBuiltinMeshes() {
        for (const auto shape : scene::builtinShapes) {
            if (shape == scene::BuiltinShape::Cube)
                continue;
            const auto mesh = resources::generateBuiltinMesh(shape);
            const VkDeviceSize vertexBytes = mesh.vertices.size() * sizeof(Vertex);
            const VkDeviceSize indexBytes = mesh.indices.size() * sizeof(std::uint32_t);
            GpuMesh gpu;
            VkBufferCreateInfo create{};
            create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            create.size = vertexBytes + 2 * indexBytes;
            create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &create, nullptr, &gpu.buffer),
                  "create built-in mesh buffer");
            // Track before allocating so shutdown releases partial work on failure.
            auto &stored = builtinMeshes[std::string(scene::builtinShapeReference(shape))];
            stored = gpu;
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, stored.buffer, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     stored.memory);
            check(vkBindBufferMemory(device, stored.buffer, stored.memory, 0),
                  "bind built-in mesh buffer");
            void *mapped = nullptr;
            check(vkMapMemory(device, stored.memory, 0, VK_WHOLE_SIZE, 0, &mapped),
                  "map built-in mesh buffer");
            std::memcpy(mapped, mesh.vertices.data(), static_cast<std::size_t>(vertexBytes));
            std::memcpy(static_cast<char *>(mapped) + vertexBytes, mesh.indices.data(),
                        static_cast<std::size_t>(indexBytes));
            auto reversed = mesh.indices;
            for (std::size_t triangle = 0; triangle < reversed.size(); triangle += 3)
                std::swap(reversed[triangle + 1], reversed[triangle + 2]);
            std::memcpy(static_cast<char *>(mapped) + vertexBytes + indexBytes, reversed.data(),
                        static_cast<std::size_t>(indexBytes));
            vkUnmapMemory(device, stored.memory);
            stored.indexOffset = vertexBytes;
            stored.hullOffset = vertexBytes + indexBytes;
            stored.bytes = create.size;
            stored.indices = static_cast<std::uint32_t>(mesh.indices.size());
            stored.hullIndices = stored.indices;
        }
    }

    // Built-in non-cube shape for a "builtin:" reference; nullptr for the cube and project meshes.
    const GpuMesh *builtinMesh(const std::string &reference) const {
        if (!scene::isBuiltinMeshReference(reference))
            return nullptr;
        const auto found = builtinMeshes.find(reference);
        if (found != builtinMeshes.end())
            return &found->second;
        if (scene::builtinShapeFromReference(reference) == scene::BuiltinShape::Cube)
            return nullptr;
        throw std::runtime_error("renderer built-in mesh is unknown: " + reference);
    }

    // Empty and "builtin:cube" both draw the fallback cube buffer.
    static bool drawsFallbackCube(const std::string &reference) {
        return scene::builtinShapeFromReference(reference) == scene::BuiltinShape::Cube;
    }

    void setAnimatedMesh(std::uint64_t entity, const std::string &asset,
                         std::span<const resources::MeshVertex> vertices) {
        if (!entity)
            throw std::invalid_argument("animated renderer mesh requires a stable entity id");
        const auto existing = animatedMeshes.find(entity);
        if (vertices.empty()) {
            if (existing != animatedMeshes.end()) {
                releaseAnimatedMesh(existing->second);
                animatedMeshes.erase(existing);
            }
            return;
        }
        const auto resource = resourceManager.loadMesh(asset);
        if (!resource)
            throw std::runtime_error(resource.info.diagnostic.describe());
        const auto &source = *resource.data;
        if (source.skeleton.empty() || source.vertices.size() != vertices.size() ||
            source.indices.empty())
            throw std::invalid_argument(
                "CPU-skinned vertices do not match a skeletal mesh resource");
        if (existing != animatedMeshes.end() && existing->second.asset == asset &&
            existing->second.vertexCount == vertices.size()) {
            // Stage only; each slot's buffer is rewritten after its own fence wait in render().
            existing->second.pending.assign(vertices.begin(), vertices.end());
            existing->second.slotStale.fill(true);
            return;
        }
        if (existing != animatedMeshes.end()) {
            releaseAnimatedMesh(existing->second);
            animatedMeshes.erase(existing);
        }
        const VkDeviceSize vertexBytes = vertices.size_bytes();
        const VkDeviceSize indexBytes = source.indices.size() * sizeof(std::uint32_t);
        const VkDeviceSize hullBytes = indexBytes;
        const VkDeviceSize totalBytes = vertexBytes + indexBytes + hullBytes;
        const VkDeviceSize allSlotBytes = totalBytes * framesInFlight;
        if (totalBytes > 64 * 1024 * 1024 || importedMeshBytes + allSlotBytes > 256 * 1024 * 1024)
            throw std::runtime_error("CPU-skinned mesh exceeds renderer GPU cache bounds");
        auto reversed = source.indices;
        for (std::size_t triangle = 0; triangle < reversed.size(); triangle += 3)
            std::swap(reversed[triangle + 1], reversed[triangle + 2]);
        AnimatedGpuMesh animated{};
        animated.asset = asset;
        animated.vertexCount = vertices.size();
        animated.pending.assign(vertices.begin(), vertices.end());
        try {
            // Fresh buffers are not referenced by any submitted frame yet, so every slot can be
            // filled immediately; nothing is stale.
            for (auto &gpu : animated.slots) {
                VkBufferCreateInfo create{};
                create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                create.size = totalBytes;
                create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
                create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                check(vkCreateBuffer(device, &create, nullptr, &gpu.buffer),
                      "create CPU-skinned mesh buffer");
                VkMemoryRequirements requirements{};
                vkGetBufferMemoryRequirements(device, gpu.buffer, &requirements);
                allocate(requirements,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         gpu.memory);
                check(vkBindBufferMemory(device, gpu.buffer, gpu.memory, 0),
                      "bind CPU-skinned mesh buffer");
                void *mapped = nullptr;
                check(vkMapMemory(device, gpu.memory, 0, VK_WHOLE_SIZE, 0, &mapped),
                      "map CPU-skinned mesh buffer");
                std::memcpy(mapped, vertices.data(), static_cast<std::size_t>(vertexBytes));
                std::memcpy(static_cast<char *>(mapped) + vertexBytes, source.indices.data(),
                            static_cast<std::size_t>(indexBytes));
                std::memcpy(static_cast<char *>(mapped) + vertexBytes + indexBytes, reversed.data(),
                            static_cast<std::size_t>(hullBytes));
                vkUnmapMemory(device, gpu.memory);
                gpu.indexOffset = vertexBytes;
                gpu.hullOffset = vertexBytes + indexBytes;
                gpu.bytes = totalBytes;
                gpu.indices = static_cast<std::uint32_t>(source.indices.size());
                gpu.hullIndices = gpu.indices;
            }
            const auto [inserted, fresh] = animatedMeshes.emplace(entity, std::move(animated));
            if (!fresh)
                throw std::runtime_error("CPU-skinned entity cache insertion failed");
            (void)inserted;
            importedMeshBytes += allSlotBytes;
        } catch (...) {
            // Never submitted: destroy directly.
            for (auto &gpu : animated.slots) {
                if (gpu.buffer)
                    vkDestroyBuffer(device, gpu.buffer, nullptr);
                if (gpu.memory)
                    vkFreeMemory(device, gpu.memory, nullptr);
            }
            throw;
        }
    }

    void removeMissingAnimatedMeshes(std::span<const scene::Entity> entities) {
        for (auto iterator = animatedMeshes.begin(); iterator != animatedMeshes.end();) {
            if (std::none_of(entities.begin(), entities.end(),
                             [&](const auto &entity) { return entity.id == iterator->first; })) {
                releaseAnimatedMesh(iterator->second);
                iterator = animatedMeshes.erase(iterator);
            } else {
                ++iterator;
            }
        }
    }

    void loadShader(const char *name, VkShaderModule &module) {
        const auto path = platform::executableDirectory() / "shaders" / name;
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            throw std::runtime_error(
                "renderer shader missing: " + std::string(name) +
                "; rebuild fps_shaders and keep the shaders directory beside the executable");
        }
        const auto size = file.tellg();
        if (size < 20 || size > 1024 * 1024 || size % 4 != 0) {
            throw std::runtime_error("renderer invalid SPIR-V size: " + std::string(name) +
                                     "; rebuild fps_shaders");
        }
        std::vector<std::uint32_t> words(static_cast<std::size_t>(size) / 4);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char *>(words.data()),
                       static_cast<std::streamsize>(size)) ||
            words[0] != 0x07230203u) {
            throw std::runtime_error("renderer invalid SPIR-V data: " + std::string(name) +
                                     "; rebuild fps_shaders");
        }
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = static_cast<std::size_t>(size);
        info.pCode = words.data();
        check(vkCreateShaderModule(device, &info, nullptr, &module), "create scene shader module");
    }

    // Mip levels an upload in `format` gets (ADR 0054): the full chain when the GPU can blit and
    // linearly filter that format, otherwise one level.
    std::uint32_t uploadMipLevels(VkFormat format, std::uint32_t width, std::uint32_t height) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
        constexpr VkFormatFeatureFlags blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                              VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        return (properties.optimalTilingFeatures & blit) == blit ? textureMipLevels(width, height)
                                                                 : 1;
    }

    // Records the staging copy into mip 0, a linear blit chain down to the last level and the
    // transition of every level to shader-read.
    void recordTextureUpload(VkCommandBuffer commands, VkBuffer staging, VkImage image,
                             std::uint32_t width, std::uint32_t height, std::uint32_t levels) {
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(commands, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &copy);
        auto mipWidth = static_cast<std::int32_t>(width);
        auto mipHeight = static_cast<std::int32_t>(height);
        for (std::uint32_t level = 1; level < levels; ++level) {
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 1, 0, 1};
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                 &barrier);
            const auto nextWidth = std::max(mipWidth / 2, 1);
            const auto nextHeight = std::max(mipHeight / 2, 1);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
            blit.srcOffsets[1] = {mipWidth, mipHeight, 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
            blit.dstOffsets[1] = {nextWidth, nextHeight, 1};
            vkCmdBlitImage(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            mipWidth = nextWidth;
            mipHeight = nextHeight;
        }
        // Levels 0..n-2 were blit sources; the last level is still a transfer destination.
        std::array<VkImageMemoryBarrier, 2> finals{barrier, barrier};
        finals[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels - 1, 0, 1};
        finals[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        finals[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        finals[1].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, levels - 1, 1, 0, 1};
        finals[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        finals[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        for (auto &transition : finals) {
            transition.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            transition.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        }
        const bool mipped = levels > 1;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                             mipped ? 2 : 1, mipped ? finals.data() : &finals[1]);
    }

    // Repeating trilinear samplers for every anisotropy level (ADR 0054).
    void createTextureSamplers() {
        for (std::size_t level = 0; level < samplerLevels; ++level) {
            VkSamplerCreateInfo sampling{};
            sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
            sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
            sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            sampling.addressModeU = sampling.addressModeV = sampling.addressModeW =
                VK_SAMPLER_ADDRESS_MODE_REPEAT;
            sampling.maxLod = VK_LOD_CLAMP_NONE;
            const auto requested = static_cast<float>(1u << level);
            if (anisotropySupported && requested > 1) {
                sampling.anisotropyEnable = VK_TRUE;
                sampling.maxAnisotropy = std::min(requested, deviceMaxAnisotropy);
            }
            check(vkCreateSampler(device, &sampling, nullptr, &textureSamplers[level]),
                  "create repeating texture sampler");
        }
    }

    // Sampler level for the current Textures quality (log2 of the anisotropy, 1 -> 0).
    std::size_t samplerLevel() const noexcept {
        std::size_t level = 0;
        for (auto samples = quality.maxAnisotropy; samples > 1 && level + 1 < samplerLevels;
             samples /= 2)
            ++level;
        return level;
    }

    // Uploads tightly packed RGBA8 pixels as a mipmapped, sampled 2D image in `format` (sRGB for
    // colour, UNORM for data, ADR 0054) and waits for the copy. Nothing leaks on failure.
    UploadedImage uploadImage(const resources::Image &pixels, VkFormat format) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
        constexpr VkFormatFeatureFlags required =
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if ((properties.optimalTilingFeatures & required) != required)
            throw std::runtime_error(format == VK_FORMAT_R8G8B8A8_SRGB
                                         ? "renderer GPU cannot sample uploaded sRGB bitmaps"
                                         : "renderer GPU cannot sample uploaded linear bitmaps");
        UploadedImage result;
        result.levels = uploadMipLevels(format, pixels.width, pixels.height);
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        try {
            VkBufferCreateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer.size = pixels.pixels.size();
            buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &buffer, nullptr, &staging),
                  "create texture staging buffer");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, staging, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     stagingMemory);
            check(vkBindBufferMemory(device, staging, stagingMemory, 0),
                  "bind texture staging buffer");
            void *mapped = nullptr;
            check(vkMapMemory(device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped),
                  "map texture staging buffer");
            std::memcpy(mapped, pixels.pixels.data(), pixels.pixels.size());
            vkUnmapMemory(device, stagingMemory);

            VkImageCreateInfo image{};
            image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
            image.imageType = VK_IMAGE_TYPE_2D;
            image.format = format;
            image.extent = {pixels.width, pixels.height, 1};
            image.mipLevels = result.levels;
            image.arrayLayers = 1;
            image.samples = VK_SAMPLE_COUNT_1_BIT;
            image.tiling = VK_IMAGE_TILING_OPTIMAL;
            image.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                          VK_IMAGE_USAGE_SAMPLED_BIT;
            image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateImage(device, &image, nullptr, &result.image), "create texture image");
            vkGetImageMemoryRequirements(device, result.image, &requirements);
            allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, result.memory);
            check(vkBindImageMemory(device, result.image, result.memory, 0), "bind texture image");

            VkCommandBufferAllocateInfo commandAllocation{};
            commandAllocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            commandAllocation.commandPool = commandPool;
            commandAllocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            commandAllocation.commandBufferCount = 1;
            check(vkAllocateCommandBuffers(device, &commandAllocation, &commands),
                  "allocate texture upload command");
            VkCommandBufferBeginInfo begin{};
            begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            check(vkBeginCommandBuffer(commands, &begin), "begin texture upload");
            recordTextureUpload(commands, staging, result.image, pixels.width, pixels.height,
                                result.levels);
            check(vkEndCommandBuffer(commands), "end texture upload");
            VkFenceCreateInfo fenceInfo{};
            fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            check(vkCreateFence(device, &fenceInfo, nullptr, &fence), "create texture fence");
            VkSubmitInfo submit{};
            submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &commands;
            check(vkQueueSubmit(graphicsQueue, 1, &submit, fence), "submit texture upload");
            check(vkWaitForFences(device, 1, &fence, VK_TRUE, 5'000'000'000ULL),
                  "wait for texture upload");
            vkDestroyFence(device, fence, nullptr);
            fence = VK_NULL_HANDLE;
            vkFreeCommandBuffers(device, commandPool, 1, &commands);
            commands = VK_NULL_HANDLE;
            vkDestroyBuffer(device, staging, nullptr);
            staging = VK_NULL_HANDLE;
            vkFreeMemory(device, stagingMemory, nullptr);
            stagingMemory = VK_NULL_HANDLE;

            VkImageViewCreateInfo view{};
            view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = result.image;
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = format;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, result.levels, 0, 1};
            check(vkCreateImageView(device, &view, nullptr, &result.view), "create texture view");
            return result;
        } catch (...) {
            if (fence) {
                (void)vkDeviceWaitIdle(device);
                vkDestroyFence(device, fence, nullptr);
            }
            if (commands)
                vkFreeCommandBuffers(device, commandPool, 1, &commands);
            if (staging)
                vkDestroyBuffer(device, staging, nullptr);
            if (stagingMemory)
                vkFreeMemory(device, stagingMemory, nullptr);
            destroyImage(result);
            throw;
        }
    }

    void destroyImage(UploadedImage &image) noexcept {
        if (image.view)
            vkDestroyImageView(device, image.view, nullptr);
        if (image.image)
            vkDestroyImage(device, image.image, nullptr);
        if (image.memory)
            vkFreeMemory(device, image.memory, nullptr);
        image = {};
    }

    void createTexture() {
        const auto pixels =
            resources::loadBitmap(platform::executableDirectory() / "assets", "checker.bmp");
        auto checker = uploadImage(pixels, VK_FORMAT_R8G8B8A8_SRGB);
        texture = checker.image;
        textureMemory = checker.memory;
        textureView = checker.view;
        // Engine fallbacks for empty material slots (ADR 0054).
        const resources::Image white{1, 1, {255, 255, 255, 255}};
        whiteColor = uploadImage(white, VK_FORMAT_R8G8B8A8_SRGB);
        whiteData = uploadImage(white, VK_FORMAT_R8G8B8A8_UNORM);
        flatNormal =
            uploadImage(resources::Image{1, 1, {128, 128, 255, 255}}, VK_FORMAT_R8G8B8A8_UNORM);
        createTextureSamplers();
        std::array<VkDescriptorSetLayoutBinding, 6> bindings{};
        for (std::uint32_t binding = 0; binding < bindings.size(); ++binding)
            bindings[binding] = {binding,
                                 binding == 4 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                              : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount = static_cast<std::uint32_t>(bindings.size());
        layout.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &layout, nullptr, &materialLayout),
              "create material layout");
        // Live materials plus headroom for as many replaced ones that stay allocated until the
        // frames in flight that may bind them have completed.
        constexpr std::uint32_t maxSets = 2 * maxMaterials;
        const std::array<VkDescriptorPoolSize, 2> poolSizes{
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 5 * maxSets},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, maxSets}};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        pool.maxSets = maxSets;
        pool.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
        pool.pPoolSizes = poolSizes.data();
        check(vkCreateDescriptorPool(device, &pool, nullptr, &materialPool),
              "create material pool");
        // The engine default surface (ADR 0054) replaces the roughness/metallic constants that
        // used to live here; it ships beside the executable like the checker.
        const auto engineAssets = platform::executableDirectory() / "assets";
        engineMaterial = scene::resolveMaterial("default.fpsmat", [&](const std::string &path) {
            return scene::readTextAsset(engineAssets / path);
        });
        material = ensureMaterial(defaultMaterialKey, engineMaterial);
        ++stats.textureUploads;
        log.info("subsystem=renderer event=texture-uploaded asset=checker.bmp width=" +
                 std::to_string(pixels.width) + " height=" + std::to_string(pixels.height) +
                 " bytes=" + std::to_string(pixels.pixels.size()) +
                 " mips=" + std::to_string(checker.levels) + " materials=1");
    }

    static std::string textureKey(const std::string &id, bool linear) {
        return linear ? id + "|linear" : id;
    }

    // Uploads (or returns the cached) project bitmap for a material slot: colour slots sample
    // as sRGB, data slots (ORM, opacity) as linear UNORM (ADR 0054).
    VkImageView importedTexture(const std::string &asset, bool linear) {
        const auto failureKey = assetRoot.generic_string() + "|image|" + asset;
        if (asset.empty() || asset.size() > 256 || asset.find("..") != std::string::npos ||
            std::filesystem::path(asset).is_absolute())
            throw std::runtime_error("renderer texture reference must be project-relative");
        const auto resource = resourceManager.loadImage(asset);
        if (!resource)
            throw std::runtime_error(resource.info.diagnostic.describe());
        reportedAssetFailures.erase(failureKey);
        const auto key = textureKey(resource.info.id.value, linear);
        auto found = importedTextures.find(key);
        const bool replacing = found != importedTextures.end();
        if (replacing && found->second.revision == resource.info.revision &&
            found->second.sizeCap == quality.maxTextureSize)
            return found->second.view;
        if (!replacing && importedTextures.size() >= 128)
            throw std::runtime_error("renderer texture cache limit is 128 project bitmaps");
        // Textures level (ADR 0053): bitmaps larger than the cap upload at a reduced size.
        const auto &source = *resource.data;
        const auto target = cappedTextureSize(source.width, source.height, quality.maxTextureSize);
        resources::Image reduced;
        const bool downscaled = target.width != source.width || target.height != source.height;
        if (downscaled) {
            reduced.width = target.width;
            reduced.height = target.height;
            reduced.pixels = downscaleRgba8(source.pixels, source.width, source.height, target);
        }
        const auto &pixels = downscaled ? reduced : source;
        const VkDeviceSize byteCount = pixels.pixels.size();
        const auto previousBytes = replacing ? found->second.bytes : 0;
        if (importedTextureBytes - previousBytes + byteCount > 256 * 1024 * 1024)
            throw std::runtime_error("renderer imported-texture cache limit is 256 MiB");
        auto uploaded =
            uploadImage(pixels, linear ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R8G8B8A8_SRGB);
        GpuTexture gpu;
        gpu.image = uploaded.image;
        gpu.memory = uploaded.memory;
        gpu.view = uploaded.view;
        gpu.revision = resource.info.revision;
        gpu.sizeCap = quality.maxTextureSize;
        gpu.bytes = byteCount;
        try {
            if (replacing) {
                // Frames in flight may still sample the previous revision; retire it.
                const auto previous = found->second;
                found->second = gpu;
                importedTextureBytes = importedTextureBytes - previous.bytes + byteCount;
                retireTexture(previous);
            } else {
                const auto [entry, inserted] = importedTextures.emplace(key, gpu);
                if (!inserted)
                    throw std::runtime_error("imported texture cache key collision");
                importedTextureBytes += byteCount;
            }
        } catch (...) {
            destroyImage(uploaded);
            throw;
        }
        ++stats.textureUploads;
        log.info("subsystem=renderer event=texture-imported asset=" + asset + " width=" +
                 std::to_string(pixels.width) + " height=" + std::to_string(pixels.height) +
                 " source-width=" + std::to_string(source.width) + " source-height=" +
                 std::to_string(source.height) + " mips=" + std::to_string(uploaded.levels) +
                 (linear ? " color-space=linear" : " color-space=srgb"));
        return gpu.view;
    }

    VkImageView cachedTextureView(const std::string &asset, bool linear) const {
        const auto id = resourceManager.identify(resources::ResourceKind::Image, asset);
        const auto found = importedTextures.find(textureKey(id.value, linear));
        if (found == importedTextures.end())
            throw std::runtime_error("renderer texture resource was not prepared before drawing: " +
                                     id.value);
        return found->second.view;
    }

    // Imported art keeps its authored UV layout; primitives use the world-space grid (ADR 0044).
    static bool usesMeshUv(const scene::Entity &entity) {
        return !drawsFallbackCube(entity.meshAsset) &&
               !scene::isBuiltinMeshReference(entity.meshAsset);
    }

    static std::string materialKey(const scene::Entity &entity) {
        return entity.materialAsset + '|' + entity.textureAsset +
               (usesMeshUv(entity) ? "|mesh" : "|grid");
    }

    // A project .fpsmat with its parent chain resolved; re-read when `reload` (the 250 ms
    // resource recheck) so edits on disk show up while the editor runs.
    const scene::MaterialAsset &projectMaterial(const std::string &path, bool reload) {
        // An editor preview (unsaved Material editor values) wins over the file on disk.
        if (const auto preview = materialPreviews.find(path); preview != materialPreviews.end())
            return preview->second;
        const auto found = projectMaterials.find(path);
        if (found != projectMaterials.end() && !reload)
            return found->second;
        auto resolved = scene::resolveMaterial(path, [&](const std::string &file) {
            if (file.empty() || !scene::validAssetReference(file, ".fpsmat"))
                throw std::runtime_error("material reference must be a project-relative .fpsmat");
            return scene::readTextAsset(assetRoot / file);
        });
        return projectMaterials.insert_or_assign(path, std::move(resolved)).first->second;
    }

    // The entity's surface (ADR 0054): its material asset, or the engine default with the UV mode
    // of its mesh kind; a non-empty entity texture overrides the Base Color texture.
    scene::MaterialAsset resolvedMaterial(const scene::Entity &entity, bool reload = false) {
        auto shading = engineMaterial;
        if (entity.materialAsset.empty())
            shading.uvMode = usesMeshUv(entity) ? scene::MaterialUvMode::Mesh
                                                : scene::MaterialUvMode::WorldTriplanar;
        else
            shading = projectMaterial(entity.materialAsset, reload);
        if (!entity.textureAsset.empty())
            shading.baseColorTexture = entity.textureAsset;
        return shading;
    }

    // Descriptor set for one resolved surface; rebuilt (the old one retired) when a texture view
    // or the Textures sampler level changes.
    VkDescriptorSet ensureMaterial(const std::string &key, const scene::MaterialAsset &shading) {
        const auto slot = [&](const std::string &path, bool linear, VkImageView fallback) {
            return path.empty() ? fallback : cachedTextureView(path, linear);
        };
        const std::array<VkImageView, 5> slotViews{
            shading.baseColorTexture.empty() ? textureView
                                             : cachedTextureView(shading.baseColorTexture, false),
            slot(shading.ormTexture, true, whiteData.view),
            slot(shading.emissiveTexture, false, whiteColor.view),
            slot(shading.opacityTexture, true, whiteData.view),
            slot(shading.normalTexture, true, flatNormal.view)};
        const auto sampler = textureSamplers[samplerLevel()];
        const MaterialParameters parameters{
            shading.baseColor,
            {shading.emissive[0], shading.emissive[1], shading.emissive[2], 0},
            {shading.roughness, shading.metallic, shading.occlusionStrength, shading.opacity},
            {shading.alphaCutoff, static_cast<float>(shading.blendMode),
             shading.uvMode == scene::MaterialUvMode::WorldTriplanar ? 1.f : 0.f, shading.uvTiling},
            {shading.twoSided ? 1.f : 0.f, shading.normalStrength, 0, 0}};
        // Value edits (hot reload, editor preview) rebuild the set like texture changes do.
        auto found = gpuMaterials.find(key);
        if (found != gpuMaterials.end() && found->second.views == slotViews &&
            found->second.sampler == sampler && found->second.parameters == parameters)
            return found->second.descriptor;
        if (found == gpuMaterials.end() && gpuMaterials.size() >= maxMaterials)
            throw std::runtime_error("renderer material limit is " + std::to_string(maxMaterials) +
                                     " surfaces");
        GpuMaterial gpu;
        gpu.views = slotViews;
        gpu.sampler = sampler;
        gpu.parameters = parameters;
        try {
            VkBufferCreateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer.size = sizeof(parameters);
            buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &buffer, nullptr, &gpu.buffer),
                  "create material parameters");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, gpu.buffer, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     gpu.memory);
            check(vkBindBufferMemory(device, gpu.buffer, gpu.memory, 0),
                  "bind material parameters");
            void *mapped = nullptr;
            check(vkMapMemory(device, gpu.memory, 0, VK_WHOLE_SIZE, 0, &mapped),
                  "map material parameters");
            std::memcpy(mapped, &parameters, sizeof(parameters));
            vkUnmapMemory(device, gpu.memory);
            VkDescriptorSetAllocateInfo allocation{};
            allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            allocation.descriptorPool = materialPool;
            allocation.descriptorSetCount = 1;
            allocation.pSetLayouts = &materialLayout;
            check(vkAllocateDescriptorSets(device, &allocation, &gpu.descriptor),
                  "allocate material");
            std::array<VkDescriptorImageInfo, 5> imageInfos{};
            std::array<VkWriteDescriptorSet, 6> writes{};
            for (std::uint32_t binding = 0; binding < writes.size(); ++binding) {
                writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[binding].dstSet = gpu.descriptor;
                writes[binding].dstBinding = binding;
                writes[binding].descriptorCount = 1;
            }
            // Bindings 0-3 and 5 are the texture slots; binding 4 is the Material uniform.
            for (std::size_t index = 0; index < imageInfos.size(); ++index) {
                const auto binding = index < 4 ? index : 5;
                imageInfos[index] = {sampler, slotViews[index],
                                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                writes[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[binding].pImageInfo = &imageInfos[index];
            }
            const VkDescriptorBufferInfo uniform{gpu.buffer, 0, sizeof(parameters)};
            writes[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[4].pBufferInfo = &uniform;
            vkUpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()), writes.data(),
                                   0, nullptr);
        } catch (...) {
            destroyRetired(
                {gpu.buffer, gpu.memory, 0, VK_NULL_HANDLE, VK_NULL_HANDLE, gpu.descriptor});
            throw;
        }
        if (found != gpuMaterials.end()) {
            retire({found->second.buffer, found->second.memory, submittedFrames, VK_NULL_HANDLE,
                    VK_NULL_HANDLE, found->second.descriptor});
            found->second = gpu;
        } else {
            gpuMaterials.emplace(key, gpu);
        }
        return gpu.descriptor;
    }

    VkDescriptorSet materialFor(const scene::Entity &entity) {
        if (entity.textureAsset.size() > 256)
            throw std::runtime_error("renderer texture reference exceeds the path limit");
        const auto found = gpuMaterials.find(materialKey(entity));
        if (found == gpuMaterials.end())
            throw std::runtime_error("renderer material was not prepared before drawing");
        return found->second.descriptor;
    }

    const GpuMesh &cachedMesh(const std::string &asset) const {
        if (asset.empty() || asset.size() > 256)
            throw std::runtime_error("renderer mesh reference is empty or exceeds the path limit");
        const auto id = resourceManager.identify(resources::ResourceKind::Mesh, asset);
        const auto found = importedMeshes.find(id.value);
        if (found == importedMeshes.end())
            throw std::runtime_error("renderer mesh resource was not prepared before drawing: " +
                                     id.value);
        return found->second;
    }

    void prepareScenarioResources() {
        // Asking the ResourceManager for a revision stats the source file, and scenes repeat the
        // same few assets across many entities, so a frame used to spend ~3.7 ms here. Each
        // unique asset is checked once; assets already on the GPU are re-checked for hot reload
        // at most every 250 ms, while assets not yet uploaded are imported immediately.
        const auto now = std::chrono::steady_clock::now();
        const bool recheck = now - lastResourceRevisionCheck >= std::chrono::milliseconds(250);
        if (recheck)
            lastResourceRevisionCheck = now;
        std::unordered_map<std::string, const scene::Entity *> surfaces;
        std::unordered_set<std::string> meshes;
        for (const auto &entity : scenario) {
            if (!entity.mesh)
                continue;
            surfaces.try_emplace(materialKey(entity), &entity);
            if (!entity.meshAsset.empty() && !scene::isBuiltinMeshReference(entity.meshAsset))
                meshes.insert(entity.meshAsset);
        }
        // Colour slots upload as sRGB, data slots as linear (ADR 0054).
        std::set<std::pair<std::string, bool>> textures;
        const auto addTexture = [&](const std::string &path, bool linear) {
            if (!path.empty())
                textures.emplace(path, linear);
        };
        for (const auto &[key, entity] : surfaces) {
            try {
                const auto shading = resolvedMaterial(*entity, recheck);
                addTexture(shading.baseColorTexture, false);
                addTexture(shading.emissiveTexture, false);
                addTexture(shading.ormTexture, true);
                addTexture(shading.opacityTexture, true);
                addTexture(shading.normalTexture, true);
            } catch (const std::exception &error) {
                reportAssetFailure(assetRoot.generic_string() + "|material|" + key, error);
            }
        }
        for (const auto &[imageAsset, linear] : textures) {
            if (!recheck && textureCached(imageAsset, linear))
                continue;
            try {
                (void)importedTexture(imageAsset, linear);
            } catch (const std::exception &error) {
                reportAssetFailure(assetRoot.generic_string() + "|image|" + imageAsset, error);
            }
        }
        for (const auto &[key, entity] : surfaces) {
            try {
                (void)ensureMaterial(key, resolvedMaterial(*entity));
            } catch (const std::exception &error) {
                reportAssetFailure(assetRoot.generic_string() + "|material|" + key, error);
            }
        }
        material = ensureMaterial(defaultMaterialKey, engineMaterial);
        for (const auto &meshAsset : meshes) {
            if (!recheck && meshCached(meshAsset))
                continue;
            try {
                (void)importedMesh(meshAsset);
            } catch (const std::exception &error) {
                reportAssetFailure(assetRoot.generic_string() + "|mesh|" + meshAsset, error);
            }
        }
    }

    bool textureCached(const std::string &asset, bool linear) const {
        return importedTextures.contains(textureKey(
            resourceManager.identify(resources::ResourceKind::Image, asset).value, linear));
    }
    bool meshCached(const std::string &asset) const {
        return importedMeshes.contains(
            resourceManager.identify(resources::ResourceKind::Mesh, asset).value);
    }

    void createUiDescriptors() {
        if (!uiSetLayout) {
            const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                       1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
            VkDescriptorSetLayoutCreateInfo layout{};
            layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            layout.bindingCount = 1;
            layout.pBindings = &binding;
            check(vkCreateDescriptorSetLayout(device, &layout, nullptr, &uiSetLayout),
                  "create UI layout");
        }
        if (!uiPool) {
            const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2};
            VkDescriptorPoolCreateInfo pool{};
            pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            pool.maxSets = 2;
            pool.poolSizeCount = 1;
            pool.pPoolSizes = &size;
            check(vkCreateDescriptorPool(device, &pool, nullptr, &uiPool), "create UI pool");
        }
    }

    void allocateUiSet(UiTexture &target) {
        if (target.set)
            return;
        VkDescriptorSetAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocation.descriptorPool = uiPool;
        allocation.descriptorSetCount = 1;
        allocation.pSetLayouts = &uiSetLayout;
        check(vkAllocateDescriptorSets(device, &allocation, &target.set), "allocate UI set");
    }

    void uploadUiTexture(UiTexture &target, std::uint32_t width, std::uint32_t height,
                         std::span<const std::uint8_t> rgba) {
        if (width == 0 || height == 0 ||
            rgba.size() != static_cast<std::size_t>(width) * height * 4) {
            throw std::invalid_argument("UI texture requires width*height*4 RGBA bytes");
        }
        waitDeviceIdle("wait before UI texture upload");
        if (target.view) {
            vkDestroyImageView(device, target.view, nullptr);
            target.view = VK_NULL_HANDLE;
        }
        if (target.sampler) {
            vkDestroySampler(device, target.sampler, nullptr);
            target.sampler = VK_NULL_HANDLE;
        }
        if (target.image) {
            vkDestroyImage(device, target.image, nullptr);
            target.image = VK_NULL_HANDLE;
        }
        if (target.memory) {
            vkFreeMemory(device, target.memory, nullptr);
            target.memory = VK_NULL_HANDLE;
        }
        constexpr auto format = VK_FORMAT_R8G8B8A8_UNORM;
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = rgba.size();
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        check(vkCreateBuffer(device, &buffer, nullptr, &staging), "create UI staging buffer");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, staging, &requirements);
        allocate(requirements,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                 stagingMemory);
        check(vkBindBufferMemory(device, staging, stagingMemory, 0), "bind UI staging memory");
        void *mapped = nullptr;
        check(vkMapMemory(device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped), "map UI staging");
        std::memcpy(mapped, rgba.data(), rgba.size());
        vkUnmapMemory(device, stagingMemory);
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = format;
        image.extent = {width, height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &image, nullptr, &target.image), "create UI image");
        vkGetImageMemoryRequirements(device, target.image, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, target.memory);
        check(vkBindImageMemory(device, target.image, target.memory, 0), "bind UI image");
        const auto commands = frames[0].commands;
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(commands, &begin), "begin UI upload");
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = target.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = image.extent;
        vkCmdCopyBufferToImage(commands, staging, target.image,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        check(vkEndCommandBuffer(commands), "end UI upload");
        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        VkFence fence = VK_NULL_HANDLE;
        check(vkCreateFence(device, &fenceInfo, nullptr, &fence), "create UI upload fence");
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commands;
        check(vkQueueSubmit(graphicsQueue, 1, &submit, fence), "submit UI upload");
        check(vkWaitForFences(device, 1, &fence, VK_TRUE, 5'000'000'000ULL), "wait for UI upload");
        vkDestroyFence(device, fence, nullptr);
        vkDestroyBuffer(device, staging, nullptr);
        vkFreeMemory(device, stagingMemory, nullptr);
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = target.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device, &view, nullptr, &target.view), "create UI view");
        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW =
            VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(device, &sampling, nullptr, &target.sampler), "create UI sampler");
        createUiDescriptors();
        allocateUiSet(target);
        const VkDescriptorImageInfo sampled{target.sampler, target.view,
                                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = target.set;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &sampled;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        target.ready = true;
    }

    void ensureUiCapacity(Frame &frame, VkDeviceSize vertexBytes, VkDeviceSize indexBytes) {
        if (frame.uiVertexCapacity >= vertexBytes && frame.uiIndexCapacity >= indexBytes) {
            return;
        }
        // These buffers belong to this frame slot only. render() calls this after the slot's
        // fence wait, so the GPU no longer reads them; no device-wide stall is needed.
        if (frame.uiVertexBuffer) {
            vkDestroyBuffer(device, frame.uiVertexBuffer, nullptr);
            vkFreeMemory(device, frame.uiVertexMemory, nullptr);
        }
        if (frame.uiIndexBuffer) {
            vkDestroyBuffer(device, frame.uiIndexBuffer, nullptr);
            vkFreeMemory(device, frame.uiIndexMemory, nullptr);
        }
        const auto make = [&](VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer &buffer,
                              VkDeviceMemory &memory) {
            VkBufferCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            info.size = size;
            info.usage = usage;
            info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &info, nullptr, &buffer), "create UI dynamic buffer");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, buffer, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     memory);
            check(vkBindBufferMemory(device, buffer, memory, 0), "bind UI dynamic buffer");
        };
        // Grows in 64 KiB steps to amortize reallocation without per-frame growth.
        const VkDeviceSize grow = 64 * 1024;
        frame.uiVertexCapacity =
            std::max<VkDeviceSize>((vertexBytes + grow - 1) / grow * grow, grow);
        frame.uiIndexCapacity = std::max<VkDeviceSize>((indexBytes + grow - 1) / grow * grow, grow);
        frame.uiVertexBuffer = VK_NULL_HANDLE;
        frame.uiVertexMemory = VK_NULL_HANDLE;
        frame.uiIndexBuffer = VK_NULL_HANDLE;
        frame.uiIndexMemory = VK_NULL_HANDLE;
        make(frame.uiVertexCapacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, frame.uiVertexBuffer,
             frame.uiVertexMemory);
        make(frame.uiIndexCapacity, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, frame.uiIndexBuffer,
             frame.uiIndexMemory);
    }

    void createSceneResources() {
        constexpr std::array<core::Vec3, 8> corners{{{-.5f, -.5f, -.5f},
                                                     {.5f, -.5f, -.5f},
                                                     {.5f, .5f, -.5f},
                                                     {-.5f, .5f, -.5f},
                                                     {-.5f, -.5f, .5f},
                                                     {.5f, -.5f, .5f},
                                                     {.5f, .5f, .5f},
                                                     {-.5f, .5f, .5f}}};
        constexpr std::array<std::array<int, 4>, 6> faces{
            {{0, 1, 2, 3}, {4, 5, 6, 7}, {1, 5, 6, 2}, {0, 4, 7, 3}, {3, 2, 6, 7}, {0, 1, 5, 4}}};
        constexpr std::array<core::Vec3, 6> normals{
            {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}}};
        std::array<Vertex, 24> vertices{};
        std::array<std::uint16_t, 36> indices{};
        constexpr std::array<int, 6> triangles{0, 1, 2, 2, 3, 0};
        constexpr std::array<std::array<float, 2>, 4> uvs{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
        for (std::size_t face = 0; face < 6; ++face) {
            for (std::size_t corner = 0; corner < 4; ++corner) {
                vertices[face * 4 + corner] = {
                    corners[static_cast<std::size_t>(faces[face][corner])], normals[face],
                    uvs[corner]};
            }
            for (std::size_t i = 0; i < 6; ++i) {
                indices[face * 6 + i] = static_cast<std::uint16_t>(face * 4 + triangles[i]);
            }
            // Outward winding is required by the selection hull's front-face culling.
            if (face == 0 || face == 2 || face == 4) {
                std::swap(indices[face * 6 + 1], indices[face * 6 + 2]);
                std::swap(indices[face * 6 + 4], indices[face * 6 + 5]);
            }
        }
        indexOffset = sizeof(vertices);
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = sizeof(vertices) + sizeof(indices);
        buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device, &buffer, nullptr, &meshBuffer),
              "create primitive mesh buffer");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, meshBuffer, &requirements);
        allocate(requirements,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                 meshMemory);
        check(vkBindBufferMemory(device, meshBuffer, meshMemory, 0), "bind mesh memory");
        void *mapped = nullptr;
        check(vkMapMemory(device, meshMemory, 0, VK_WHOLE_SIZE, 0, &mapped),
              "map mesh upload memory");
        std::memcpy(mapped, vertices.data(), sizeof(vertices));
        std::memcpy(static_cast<char *>(mapped) + sizeof(vertices), indices.data(),
                    sizeof(indices));
        vkUnmapMemory(device, meshMemory);
        createBuiltinMeshes();
        loadShader("scene.vert.spv", vertexShader);
        loadShader("scene.frag.spv", fragmentShader);
        loadShader("local-shadow.vert.spv", localShadowVertex);
        loadShader("sky.vert.spv", skyVertex);
        loadShader("sky.frag.spv", skyFragment);
        loadShader("overlay.vert.spv", overlayVertex);
        loadShader("overlay.frag.spv", overlayFragment);
        loadShader("ui.vert.spv", uiVertex);
        loadShader("ui.frag.spv", uiFragment);
        loadShader("composite.vert.spv", compositeVertex);
        loadShader("composite.frag.spv", compositeFragment);
        VkSamplerCreateInfo compositeSampling{};
        compositeSampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        compositeSampling.magFilter = VK_FILTER_LINEAR;
        compositeSampling.minFilter = VK_FILTER_LINEAR;
        compositeSampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        compositeSampling.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        compositeSampling.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        compositeSampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(device, &compositeSampling, nullptr, &compositeSampler),
              "create composite sampler");
        for (std::size_t i = 0; i < targetTints.size(); ++i) {
            targetTints[i] = scene::arenaTargets[i].tint;
        }
        createTexture();
        const VkPushConstantRange overlayRange{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(OverlayPush)};
        VkPipelineLayoutCreateInfo overlayCreate{};
        overlayCreate.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        overlayCreate.pushConstantRangeCount = 1;
        overlayCreate.pPushConstantRanges = &overlayRange;
        check(vkCreatePipelineLayout(device, &overlayCreate, nullptr, &overlayLayout),
              "create overlay pipeline layout");
        for (const auto format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
            if ((properties.optimalTilingFeatures &
                 (VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) ==
                (VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                 VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
                depthFormat = format;
                break;
            }
        }
        if (depthFormat == VK_FORMAT_UNDEFINED) {
            throw std::runtime_error(
                "renderer has no depth format supporting both shadow attachments and sampling");
        }
        createShadowRenderPass();
        createSunShadowTargets({CascadeSettings{}.count, 2048});
        createLocalShadowResources(shadowSettings);
        const VkPushConstantRange localShadowRange{VK_SHADER_STAGE_VERTEX_BIT, 0, 128};
        VkPipelineLayoutCreateInfo localShadowLayoutInfo{};
        localShadowLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        localShadowLayoutInfo.pushConstantRangeCount = 1;
        localShadowLayoutInfo.pPushConstantRanges = &localShadowRange;
        check(vkCreatePipelineLayout(device, &localShadowLayoutInfo, nullptr, &localShadowLayout),
              "create local shadow pipeline layout");
        createImageBasedLighting();
        createLightingResources();
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Push)};
        VkPipelineLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &range;
        const std::array layouts{materialLayout, lightingLayout};
        layout.setLayoutCount = static_cast<std::uint32_t>(layouts.size());
        layout.pSetLayouts = layouts.data();
        check(vkCreatePipelineLayout(device, &layout, nullptr, &pipelineLayout),
              "create scene pipeline layout");
        log.info("subsystem=renderer event=mesh-uploaded vertices=24 indices=36");
    }

    void createDepth(Depth &depth) {
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = depthFormat;
        image.extent = {renderExtent.width, renderExtent.height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &image, nullptr, &depth.image), "create depth image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, depth.image, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, depth.memory);
        check(vkBindImageMemory(device, depth.image, depth.memory, 0), "bind depth memory");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = depth.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = depthFormat;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device, &view, nullptr, &depth.view), "create depth view");
    }

    // Render pass shared by the sun cascades and the local light shadow maps, and the sampler
    // of the sun depth array (nearest, white border: outside a cascade is lit).
    void createShadowRenderPass() {
        const auto createPass = [&](VkAttachmentLoadOp loadOp, VkRenderPass &pass,
                                    const char *operation) {
            VkAttachmentDescription attachment{};
            attachment.format = depthFormat;
            attachment.samples = VK_SAMPLE_COUNT_1_BIT;
            attachment.loadOp = loadOp;
            attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            attachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            VkAttachmentReference depthReference{0,
                                                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
            VkSubpassDescription subpass{};
            subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            subpass.pDepthStencilAttachment = &depthReference;
            VkSubpassDependency dependency{};
            dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
            dependency.dstSubpass = 0;
            dependency.srcStageMask =
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            dependency.srcAccessMask =
                VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            dependency.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                      VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            dependency.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                       VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
            VkRenderPassCreateInfo renderPassInfo{};
            renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
            renderPassInfo.attachmentCount = 1;
            renderPassInfo.pAttachments = &attachment;
            renderPassInfo.subpassCount = 1;
            renderPassInfo.pSubpasses = &subpass;
            renderPassInfo.dependencyCount = 1;
            renderPassInfo.pDependencies = &dependency;
            check(vkCreateRenderPass(device, &renderPassInfo, nullptr, &pass), operation);
        };
        createPass(VK_ATTACHMENT_LOAD_OP_CLEAR, shadowRenderPass, "create shadow render pass");
        // Same attachment and dependencies but keeps the depth already in the layer: used to
        // add the moving casters on top of the copied static cache (compatible with the first).
        createPass(VK_ATTACHMENT_LOAD_OP_LOAD, shadowLoadRenderPass,
                   "create shadow overlay render pass");

        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.magFilter = VK_FILTER_NEAREST;
        sampling.minFilter = VK_FILTER_NEAREST;
        sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampling.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sampling.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sampling.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        sampling.maxLod = 0;
        check(vkCreateSampler(device, &sampling, nullptr, &shadowSampler),
              "create sun shadow sampler");
    }

    // Sun shadow depth array (ADR 0053): `layers` square cascades of `resolution` texels, one
    // framebuffer per layer, sampled in scene.frag as a sampler2DArray.
    void createSunShadowTargets(const SunShadowConfig &config) {
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = depthFormat;
        image.extent = {config.resolution, config.resolution, 1};
        image.mipLevels = 1;
        image.arrayLayers = config.layers;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                      VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &image, nullptr, &shadowDepth.image), "create sun shadow map");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, shadowDepth.image, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, shadowDepth.memory);
        check(vkBindImageMemory(device, shadowDepth.image, shadowDepth.memory, 0),
              "bind sun shadow map memory");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = shadowDepth.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        view.format = depthFormat;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, config.layers};
        check(vkCreateImageView(device, &view, nullptr, &shadowDepth.view),
              "create sun shadow map view");
        sunShadowLayerViews.assign(config.layers, VK_NULL_HANDLE);
        sunShadowFramebuffers.assign(config.layers, VK_NULL_HANDLE);
        sunShadowLayerKeys.assign(config.layers, 0);
        for (std::uint32_t layer = 0; layer < config.layers; ++layer) {
            VkImageViewCreateInfo layerView = view;
            layerView.viewType = VK_IMAGE_VIEW_TYPE_2D;
            layerView.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, layer, 1};
            check(vkCreateImageView(device, &layerView, nullptr, &sunShadowLayerViews[layer]),
                  "create sun shadow cascade view");
            VkFramebufferCreateInfo framebuffer{};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = shadowRenderPass;
            framebuffer.attachmentCount = 1;
            framebuffer.pAttachments = &sunShadowLayerViews[layer];
            framebuffer.width = config.resolution;
            framebuffer.height = config.resolution;
            framebuffer.layers = 1;
            check(vkCreateFramebuffer(device, &framebuffer, nullptr, &sunShadowFramebuffers[layer]),
                  "create sun shadow cascade framebuffer");
        }
        // The static-caster cache: a second array, drawn into per layer and copied from.
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        check(vkCreateImage(device, &image, nullptr, &sunStaticDepth.image),
              "create sun static shadow cache");
        vkGetImageMemoryRequirements(device, sunStaticDepth.image, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, sunStaticDepth.memory);
        check(vkBindImageMemory(device, sunStaticDepth.image, sunStaticDepth.memory, 0),
              "bind sun static shadow cache memory");
        sunStaticLayerViews.assign(config.layers, VK_NULL_HANDLE);
        sunStaticFramebuffers.assign(config.layers, VK_NULL_HANDLE);
        sunStaticLayerKeys.assign(config.layers, 0);
        for (std::uint32_t layer = 0; layer < config.layers; ++layer) {
            VkImageViewCreateInfo layerView = view;
            layerView.image = sunStaticDepth.image;
            layerView.viewType = VK_IMAGE_VIEW_TYPE_2D;
            layerView.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, layer, 1};
            check(vkCreateImageView(device, &layerView, nullptr, &sunStaticLayerViews[layer]),
                  "create sun static cache view");
            VkFramebufferCreateInfo framebuffer{};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = shadowRenderPass;
            framebuffer.attachmentCount = 1;
            framebuffer.pAttachments = &sunStaticLayerViews[layer];
            framebuffer.width = config.resolution;
            framebuffer.height = config.resolution;
            framebuffer.layers = 1;
            check(vkCreateFramebuffer(device, &framebuffer, nullptr, &sunStaticFramebuffers[layer]),
                  "create sun static cache framebuffer");
        }
        sunStaticReady = false;
        appliedSunShadow = config;
        shadowInitialized = false;
    }

    void destroySunShadowTargets() noexcept {
        for (const auto framebuffer : sunStaticFramebuffers)
            if (framebuffer)
                vkDestroyFramebuffer(device, framebuffer, nullptr);
        sunStaticFramebuffers.clear();
        for (const auto view : sunStaticLayerViews)
            if (view)
                vkDestroyImageView(device, view, nullptr);
        sunStaticLayerViews.clear();
        if (sunStaticDepth.image)
            vkDestroyImage(device, sunStaticDepth.image, nullptr);
        if (sunStaticDepth.memory)
            vkFreeMemory(device, sunStaticDepth.memory, nullptr);
        sunStaticDepth = {};
        for (const auto framebuffer : sunShadowFramebuffers)
            if (framebuffer)
                vkDestroyFramebuffer(device, framebuffer, nullptr);
        sunShadowFramebuffers.clear();
        for (const auto view : sunShadowLayerViews)
            if (view)
                vkDestroyImageView(device, view, nullptr);
        sunShadowLayerViews.clear();
        if (shadowDepth.view)
            vkDestroyImageView(device, shadowDepth.view, nullptr);
        if (shadowDepth.image)
            vkDestroyImage(device, shadowDepth.image, nullptr);
        if (shadowDepth.memory)
            vkFreeMemory(device, shadowDepth.memory, nullptr);
        shadowDepth = {};
    }

    void writeSunShadowDescriptors() {
        const VkDescriptorImageInfo shadow{shadowSampler, shadowDepth.view,
                                           VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        for (const auto set : lightingSets) {
            VkWriteDescriptorSet write{};
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = set;
            write.dstBinding = 1;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = &shadow;
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }
    }

    // Depth array for Point/Spot shadow maps (ADR 0051): `layers` square maps of `resolution`
    // texels, one framebuffer per layer, sampled in scene.frag as a sampler2DArray. The array is
    // always at least one layer so the descriptor stays valid with a zero budget.
    void createLocalShadowResources(const ShadowSettings &settings) {
        const std::uint32_t layers = std::max(settings.layers, 1u);
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = depthFormat;
        image.extent = {settings.resolution, settings.resolution, 1};
        image.mipLevels = 1;
        image.arrayLayers = layers;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &image, nullptr, &localShadowDepth.image),
              "create local light shadow array");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, localShadowDepth.image, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, localShadowDepth.memory);
        check(vkBindImageMemory(device, localShadowDepth.image, localShadowDepth.memory, 0),
              "bind local light shadow array memory");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = localShadowDepth.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        view.format = depthFormat;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers};
        check(vkCreateImageView(device, &view, nullptr, &localShadowDepth.view),
              "create local light shadow array view");
        localShadowLayerViews.assign(layers, VK_NULL_HANDLE);
        localShadowFramebuffers.assign(layers, VK_NULL_HANDLE);
        localShadowLayerKeys.assign(layers, 0);
        for (std::uint32_t layer = 0; layer < layers; ++layer) {
            auto layerView = view;
            layerView.viewType = VK_IMAGE_VIEW_TYPE_2D;
            layerView.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, layer, 1};
            check(vkCreateImageView(device, &layerView, nullptr, &localShadowLayerViews[layer]),
                  "create local light shadow layer view");
            VkFramebufferCreateInfo framebuffer{};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = shadowRenderPass;
            framebuffer.attachmentCount = 1;
            framebuffer.pAttachments = &localShadowLayerViews[layer];
            framebuffer.width = settings.resolution;
            framebuffer.height = settings.resolution;
            framebuffer.layers = 1;
            check(
                vkCreateFramebuffer(device, &framebuffer, nullptr, &localShadowFramebuffers[layer]),
                "create local light shadow framebuffer");
        }
        if (!localShadowSampler) {
            VkSamplerCreateInfo sampling{};
            sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
            sampling.magFilter = VK_FILTER_NEAREST;
            sampling.minFilter = VK_FILTER_NEAREST;
            sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            sampling.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampling.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampling.maxLod = 0;
            check(vkCreateSampler(device, &sampling, nullptr, &localShadowSampler),
                  "create local light shadow sampler");
        }
        appliedShadowSettings = settings;
        localShadowInitialized = false;
    }

    void destroyLocalShadowResources() noexcept {
        for (const auto framebuffer : localShadowFramebuffers)
            if (framebuffer)
                vkDestroyFramebuffer(device, framebuffer, nullptr);
        localShadowFramebuffers.clear();
        for (const auto view : localShadowLayerViews)
            if (view)
                vkDestroyImageView(device, view, nullptr);
        localShadowLayerViews.clear();
        if (localShadowDepth.view)
            vkDestroyImageView(device, localShadowDepth.view, nullptr);
        if (localShadowDepth.image)
            vkDestroyImage(device, localShadowDepth.image, nullptr);
        if (localShadowDepth.memory)
            vkFreeMemory(device, localShadowDepth.memory, nullptr);
        localShadowDepth = {};
    }

    void writeLocalShadowDescriptors() {
        const VkDescriptorImageInfo shadow{localShadowSampler, localShadowDepth.view,
                                           VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        for (std::size_t slot = 0; slot < framesInFlight; ++slot) {
            VkWriteDescriptorSet write{};
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = lightingSets[slot];
            write.dstBinding = 4;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = &shadow;
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }
    }

    // Point/Spot shadow budget after scalability (ADR 0053): the project budget scaled by the
    // Shadows level. High reproduces the project values.
    ShadowSettings effectiveLocalShadowSettings() const {
        const auto scaled = scaleLocalShadowBudget(
            {shadowSettings.maxShadowedLights, shadowSettings.resolution, shadowSettings.layers},
            quality);
        return {scaled.maxLights, scaled.resolution, scaled.layers};
    }

    // The frame's lighting: scenario lights replace World Settings (ADR 0050, 0051) and the
    // primary Directional Light's cascade settings, limited by the Shadows scalability level
    // (cascade count cap, distance scale), become the sun cascades (ADR 0053).
    void gatherFrameLighting() {
        lightingSetup = useScenario ? scene::gatherLightingSetup(scenario) : scene::LightingSetup{};
        frameLighting = scene::effectiveWorldLighting(worldLighting, lightingSetup);
        CascadeSettings cascades;
        if (lightingSetup.sun) {
            const auto &light = *lightingSetup.sun->light;
            cascades = {static_cast<unsigned>(light.numCascades), light.dynamicShadowDistance,
                        light.cascadeDistributionExponent, light.cascadeTransitionFraction};
        }
        cascades.count = std::clamp(cascades.count, 1u, quality.maxCascades);
        cascades.distance = std::clamp(cascades.distance * quality.shadowDistanceScale,
                                       minCascadeDistance, maxCascadeDistance);
        sunCascadeSettings = cascades;
    }

    // Applies changed shadow settings before the frame's commands are recorded: the sun cascade
    // count/resolution (Shadows level, Directional Light) and the local light budget. Waits for
    // the GPU (a rare settings change, counted as a device idle wait) and rebuilds the arrays.
    void applyShadowSettings() {
        gatherFrameLighting();
        const SunShadowConfig wantedSun{sunCascadeSettings.count, quality.sunShadowResolution};
        const auto wantedLocal = effectiveLocalShadowSettings();
        const bool sunChanged = !(wantedSun == appliedSunShadow);
        const bool localChanged = !(wantedLocal == appliedShadowSettings);
        if (!sunChanged && !localChanged)
            return;
        check(vkDeviceWaitIdle(device), "wait before rebuilding shadow maps");
        ++stats.deviceIdleWaits;
        if (sunChanged) {
            destroySunShadowTargets();
            createSunShadowTargets(wantedSun);
            writeSunShadowDescriptors();
            log.info("subsystem=renderer event=sun-shadows-rebuilt cascades=" +
                     std::to_string(wantedSun.layers) +
                     " resolution=" + std::to_string(wantedSun.resolution));
        }
        if (localChanged) {
            destroyLocalShadowResources();
            createLocalShadowResources(wantedLocal);
            writeLocalShadowDescriptors();
            log.info("subsystem=renderer event=local-shadows-rebuilt lights=" +
                     std::to_string(wantedLocal.maxShadowedLights) +
                     " resolution=" + std::to_string(wantedLocal.resolution) +
                     " layers=" + std::to_string(wantedLocal.layers));
        }
    }

    void createLocalShadowPipeline() {
        VkPipelineShaderStageCreateInfo stage{};
        stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
        stage.module = localShadowVertex;
        stage.pName = "main";
        const VkVertexInputBindingDescription binding{0, sizeof(Vertex),
                                                      VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attribute{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        VkPipelineVertexInputStateCreateInfo vertex{};
        vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex.vertexBindingDescriptionCount = 1;
        vertex.pVertexBindingDescriptions = &binding;
        vertex.vertexAttributeDescriptionCount = 1;
        vertex.pVertexAttributeDescriptions = &attribute;
        VkPipelineInputAssemblyStateCreateInfo assembly{};
        assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{};
        viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{};
        raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        // Receivers add their own texel-scaled bias; this only removes self-shadow acne from the
        // map's own rasterisation.
        raster.depthBiasEnable = VK_TRUE;
        raster.depthBiasConstantFactor = 1.0f;
        raster.depthBiasSlopeFactor = 1.5f;
        raster.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo samples{};
        samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{};
        depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth.depthTestEnable = VK_TRUE;
        depth.depthWriteEnable = VK_TRUE;
        depth.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendStateCreateInfo blend{};
        blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{};
        dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
        dynamic.pDynamicStates = dynamicStates.data();
        VkGraphicsPipelineCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        info.stageCount = 1;
        info.pStages = &stage;
        info.pVertexInputState = &vertex;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = localShadowLayout;
        info.renderPass = shadowRenderPass;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr,
                                        &localShadowPipeline),
              "create local light shadow pipeline");
    }

    VkBuffer createHostStorageBuffer(VkDeviceSize size, VkDeviceMemory &memory,
                                     const char *operation) {
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = size;
        buffer.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VkBuffer result = VK_NULL_HANDLE;
        check(vkCreateBuffer(device, &buffer, nullptr, &result), operation);
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, result, &requirements);
        allocate(requirements,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                 memory);
        check(vkBindBufferMemory(device, result, memory, 0), operation);
        return result;
    }

    // Uploads linear float texels (already half-packed) as a sampled image with `levels` mips
    // and `layers` array layers (6 + cube-compatible for a cube map). `data[level]` holds every
    // layer of that level back to back.
    UploadedImage uploadHalfImage(std::uint32_t width, std::uint32_t height, std::uint32_t layers,
                                  VkFormat format,
                                  const std::vector<std::vector<std::uint16_t>> &data, bool cube) {
        const auto levels = static_cast<std::uint32_t>(data.size());
        VkDeviceSize total = 0;
        for (const auto &level : data)
            total += level.size() * sizeof(std::uint16_t);
        UploadedImage result;
        result.levels = levels;
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        try {
            VkBufferCreateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer.size = total;
            buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &buffer, nullptr, &staging),
                  "create lighting texture staging buffer");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, staging, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     stagingMemory);
            check(vkBindBufferMemory(device, staging, stagingMemory, 0),
                  "bind lighting texture staging buffer");
            void *mapped = nullptr;
            check(vkMapMemory(device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped),
                  "map lighting texture staging buffer");
            std::vector<VkBufferImageCopy> copies;
            VkDeviceSize offset = 0;
            for (std::uint32_t level = 0; level < levels; ++level) {
                std::memcpy(static_cast<std::uint8_t *>(mapped) + offset, data[level].data(),
                            data[level].size() * sizeof(std::uint16_t));
                VkBufferImageCopy copy{};
                copy.bufferOffset = offset;
                copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, layers};
                copy.imageExtent = {std::max(width >> level, 1u), std::max(height >> level, 1u), 1};
                copies.push_back(copy);
                offset += data[level].size() * sizeof(std::uint16_t);
            }
            vkUnmapMemory(device, stagingMemory);

            VkImageCreateInfo image{};
            image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
            image.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
            image.imageType = VK_IMAGE_TYPE_2D;
            image.format = format;
            image.extent = {width, height, 1};
            image.mipLevels = levels;
            image.arrayLayers = layers;
            image.samples = VK_SAMPLE_COUNT_1_BIT;
            image.tiling = VK_IMAGE_TILING_OPTIMAL;
            image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateImage(device, &image, nullptr, &result.image),
                  "create lighting texture image");
            vkGetImageMemoryRequirements(device, result.image, &requirements);
            allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, result.memory);
            check(vkBindImageMemory(device, result.image, result.memory, 0),
                  "bind lighting texture image");

            VkCommandBufferAllocateInfo commandAllocation{};
            commandAllocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            commandAllocation.commandPool = commandPool;
            commandAllocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            commandAllocation.commandBufferCount = 1;
            check(vkAllocateCommandBuffers(device, &commandAllocation, &commands),
                  "allocate lighting texture upload command");
            VkCommandBufferBeginInfo begin{};
            begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            check(vkBeginCommandBuffer(commands, &begin), "begin lighting texture upload");
            VkImageMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = result.image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, layers};
            vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                 &barrier);
            vkCmdCopyBufferToImage(commands, staging, result.image,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   static_cast<std::uint32_t>(copies.size()), copies.data());
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                                 1, &barrier);
            check(vkEndCommandBuffer(commands), "end lighting texture upload");
            VkFenceCreateInfo fenceInfo{};
            fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            check(vkCreateFence(device, &fenceInfo, nullptr, &fence),
                  "create lighting texture fence");
            VkSubmitInfo submit{};
            submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &commands;
            check(vkQueueSubmit(graphicsQueue, 1, &submit, fence), "submit lighting texture");
            check(vkWaitForFences(device, 1, &fence, VK_TRUE, 5'000'000'000ULL),
                  "wait for lighting texture upload");
            vkDestroyFence(device, fence, nullptr);
            fence = VK_NULL_HANDLE;
            vkFreeCommandBuffers(device, commandPool, 1, &commands);
            commands = VK_NULL_HANDLE;
            vkDestroyBuffer(device, staging, nullptr);
            staging = VK_NULL_HANDLE;
            vkFreeMemory(device, stagingMemory, nullptr);
            stagingMemory = VK_NULL_HANDLE;
            VkImageViewCreateInfo view{};
            view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = result.image;
            view.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
            view.format = format;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, layers};
            check(vkCreateImageView(device, &view, nullptr, &result.view),
                  "create lighting texture view");
            return result;
        } catch (...) {
            if (fence) {
                (void)vkDeviceWaitIdle(device);
                vkDestroyFence(device, fence, nullptr);
            }
            if (commands)
                vkFreeCommandBuffers(device, commandPool, 1, &commands);
            if (staging)
                vkDestroyBuffer(device, staging, nullptr);
            if (stagingMemory)
                vkFreeMemory(device, stagingMemory, nullptr);
            destroyImage(result);
            throw;
        }
    }

    static std::vector<std::uint16_t> packHalves(const std::vector<float> &values) {
        std::vector<std::uint16_t> packed(values.size());
        std::transform(values.begin(), values.end(), packed.begin(), toHalf);
        return packed;
    }

    // Split-sum BRDF table and its clamped linear sampler (ADR 0054); built once.
    void createImageBasedLighting() {
        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
        sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW =
            VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampling.maxLod = VK_LOD_CLAMP_NONE;
        check(vkCreateSampler(device, &sampling, nullptr, &environmentSampler),
              "create image-based lighting sampler");
        brdfLut = uploadHalfImage(brdfLutSize, brdfLutSize, 1, VK_FORMAT_R16G16_SFLOAT,
                                  {packHalves(environmentBrdfLut(brdfLutSize))}, false);
        captureEnvironment();
    }

    // Prefilters the current sky into the reflection cube at the Reflections capture size.
    void captureEnvironment() {
        const auto sky = reflectionGradient();
        const auto size = quality.reflectionCaptureSize;
        const auto start = std::chrono::steady_clock::now();
        const auto cube = prefilterSky(sky, size);
        std::vector<std::vector<std::uint16_t>> levels;
        levels.reserve(cube.levels);
        for (const auto &level : cube.mips)
            levels.push_back(packHalves(level));
        auto uploaded = uploadHalfImage(size, size, 6, VK_FORMAT_R16G16B16A16_SFLOAT, levels, true);
        if (environmentCube.image) {
            // Every frame's lighting set samples the cube; replace it only when the GPU is idle.
            waitDeviceIdle("wait before replacing the sky reflection capture");
            destroyImage(environmentCube);
        }
        environmentCube = uploaded;
        environmentSky = sky;
        environmentSize = size;
        if (lightingSets[0])
            writeEnvironmentDescriptors();
        const auto milliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        log.info("subsystem=renderer event=sky-reflection-captured size=" + std::to_string(size) +
                 " mips=" + std::to_string(cube.levels) +
                 " ms=" + std::to_string(static_cast<int>(milliseconds)));
    }

    // The Sky Light's reflection source (scene::reflectionSky) as an IBL gradient.
    SkyGradient reflectionGradient() const {
        const auto source = scene::reflectionSky(frameLighting, lightingSetup);
        return {{source.horizon.x, source.horizon.y, source.horizon.z},
                {source.zenith.x, source.zenith.y, source.zenith.z},
                {source.ground.x, source.ground.y, source.ground.z}};
    }

    void ensureEnvironment() {
        const auto sky = reflectionGradient();
        if (sky != environmentSky || quality.reflectionCaptureSize != environmentSize)
            captureEnvironment();
    }

    void writeEnvironmentDescriptors() {
        const VkDescriptorImageInfo cube{environmentSampler, environmentCube.view,
                                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo table{environmentSampler, brdfLut.view,
                                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        for (const auto set : lightingSets) {
            std::array<VkWriteDescriptorSet, 2> writes{};
            for (std::uint32_t index = 0; index < writes.size(); ++index) {
                writes[index].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[index].dstSet = set;
                writes[index].dstBinding = 5 + index;
                writes[index].descriptorCount = 1;
                writes[index].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            }
            writes[0].pImageInfo = &cube;
            writes[1].pImageInfo = &table;
            vkUpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()), writes.data(),
                                   0, nullptr);
        }
    }

    void createLightingResources() {
        const std::array<VkDescriptorSetLayoutBinding, 7> bindings{{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
             nullptr},
            {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
             nullptr},
            {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
             nullptr},
            {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
             nullptr},
        }};
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount = static_cast<std::uint32_t>(bindings.size());
        layout.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device, &layout, nullptr, &lightingLayout),
              "create lighting descriptor layout");
        const std::array<VkDescriptorPoolSize, 3> sizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, static_cast<std::uint32_t>(framesInFlight)},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
             static_cast<std::uint32_t>(framesInFlight * 4)},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, static_cast<std::uint32_t>(framesInFlight * 2)},
        }};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = static_cast<std::uint32_t>(framesInFlight);
        pool.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
        pool.pPoolSizes = sizes.data();
        check(vkCreateDescriptorPool(device, &pool, nullptr, &lightingPool),
              "create lighting descriptor pool");
        const std::vector<VkDescriptorSetLayout> layouts(framesInFlight, lightingLayout);
        VkDescriptorSetAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocation.descriptorPool = lightingPool;
        allocation.descriptorSetCount = static_cast<std::uint32_t>(layouts.size());
        allocation.pSetLayouts = layouts.data();
        check(vkAllocateDescriptorSets(device, &allocation, lightingSets.data()),
              "allocate frame lighting descriptors");

        for (std::size_t slot = 0; slot < framesInFlight; ++slot) {
            VkBufferCreateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer.size = sizeof(FrameLighting);
            buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &buffer, nullptr, &lightingBuffers[slot]),
                  "create frame lighting buffer");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, lightingBuffers[slot], &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     lightingMemory[slot]);
            check(vkBindBufferMemory(device, lightingBuffers[slot], lightingMemory[slot], 0),
                  "bind frame lighting buffer");
            const VkDescriptorBufferInfo uniform{lightingBuffers[slot], 0, sizeof(FrameLighting)};
            const VkDescriptorImageInfo shadow{shadowSampler, shadowDepth.view,
                                               VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
            localLightBuffers[slot] = createHostStorageBuffer(
                localLightBufferBytes, localLightMemory[slot], "create local light buffer");
            clusterBuffers[slot] = createHostStorageBuffer(clusterBufferBytes, clusterMemory[slot],
                                                           "create light cluster buffer");
            const VkDescriptorBufferInfo lightsInfo{localLightBuffers[slot], 0,
                                                    localLightBufferBytes};
            const VkDescriptorBufferInfo clustersInfo{clusterBuffers[slot], 0, clusterBufferBytes};
            const VkDescriptorImageInfo localShadow{
                localShadowSampler, localShadowDepth.view,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
            std::array<VkWriteDescriptorSet, 5> writes{};
            writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[0].dstSet = lightingSets[slot];
            writes[0].dstBinding = 0;
            writes[0].descriptorCount = 1;
            writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[0].pBufferInfo = &uniform;
            writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[1].dstSet = lightingSets[slot];
            writes[1].dstBinding = 1;
            writes[1].descriptorCount = 1;
            writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[1].pImageInfo = &shadow;
            writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[2].dstSet = lightingSets[slot];
            writes[2].dstBinding = 2;
            writes[2].descriptorCount = 1;
            writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[2].pBufferInfo = &lightsInfo;
            writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[3].dstSet = lightingSets[slot];
            writes[3].dstBinding = 3;
            writes[3].descriptorCount = 1;
            writes[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[3].pBufferInfo = &clustersInfo;
            writes[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[4].dstSet = lightingSets[slot];
            writes[4].dstBinding = 4;
            writes[4].descriptorCount = 1;
            writes[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[4].pImageInfo = &localShadow;
            vkUpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()), writes.data(),
                                   0, nullptr);
        }
        writeEnvironmentDescriptors();
    }

    void requestPixelReadback(float x, float y) {
        if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || x > 1 || y < 0 || y > 1)
            throw std::invalid_argument("scene pixel readback coordinates must be within 0..1");
        if (pixelReadbackRequested || pixelReadbackAvailable)
            throw std::logic_error("read the previous scene pixel before requesting another");
        if (!pixelReadbackBuffer) {
            VkBufferCreateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer.size = 8;
            buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &buffer, nullptr, &pixelReadbackBuffer),
                  "create scene pixel readback buffer");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, pixelReadbackBuffer, &requirements);
            allocate(requirements,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     pixelReadbackMemory);
            check(vkBindBufferMemory(device, pixelReadbackBuffer, pixelReadbackMemory, 0),
                  "bind scene pixel readback buffer");
        }
        pixelReadbackX = x;
        pixelReadbackY = y;
        pixelReadbackRequested = true;
    }

    std::array<float, 4> readPixel() {
        if (!pixelReadbackAvailable)
            throw std::logic_error(
                "no rendered scene pixel is available; request one before render");
        finish();
        void *mapped = nullptr;
        check(vkMapMemory(device, pixelReadbackMemory, 0, 8, 0, &mapped),
              "map scene pixel readback buffer");
        std::array<float, 4> result{};
        if (sceneFormat == VK_FORMAT_R16G16B16A16_SFLOAT) {
            std::array<std::uint16_t, 4> channels{};
            std::memcpy(channels.data(), mapped, sizeof(channels));
            for (std::size_t i = 0; i < channels.size(); ++i) {
                const auto half = channels[i];
                const auto exponent = static_cast<int>((half >> 10) & 0x1f);
                const float mantissa = static_cast<float>(half & 0x3ff) / 1024.0f;
                float value = exponent == 0    ? std::ldexp(mantissa, -14)
                              : exponent == 31 ? (mantissa == 0 ? INFINITY : NAN)
                                               : std::ldexp(1.0f + mantissa, exponent - 15);
                if ((half & 0x8000) != 0)
                    value = -value;
                result[i] = value;
            }
        } else {
            const auto *bytes = static_cast<const std::uint8_t *>(mapped);
            const bool blueFirst =
                sceneFormat == VK_FORMAT_B8G8R8A8_SRGB || sceneFormat == VK_FORMAT_B8G8R8A8_UNORM;
            const bool srgb = sceneFormat == VK_FORMAT_B8G8R8A8_SRGB ||
                              sceneFormat == VK_FORMAT_R8G8B8A8_SRGB ||
                              sceneFormat == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                const auto index = blueFirst ? 2 - channel : channel;
                float value = static_cast<float>(bytes[index]) / 255.0f;
                if (srgb)
                    value = value <= 0.04045f ? value / 12.92f
                                              : std::pow((value + 0.055f) / 1.055f, 2.4f);
                result[channel] = value;
            }
            result[3] = static_cast<float>(bytes[3]) / 255.0f;
        }
        vkUnmapMemory(device, pixelReadbackMemory);
        pixelReadbackAvailable = false;
        return result;
    }

    void createPipeline() {
        std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
        for (auto &stage : stages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertexShader;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragmentShader;
        const VkVertexInputBindingDescription binding{0, sizeof(Vertex),
                                                      VK_VERTEX_INPUT_RATE_VERTEX};
        const std::array<VkVertexInputAttributeDescription, 3> attributes{
            {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
             {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
             {2, 0, VK_FORMAT_R32G32_SFLOAT, 24}}};
        VkPipelineVertexInputStateCreateInfo vertex{};
        vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex.vertexBindingDescriptionCount = 1;
        vertex.pVertexBindingDescriptions = &binding;
        vertex.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
        vertex.pVertexAttributeDescriptions = attributes.data();
        VkPipelineInputAssemblyStateCreateInfo assembly{};
        assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{};
        viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{};
        raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo samples{};
        samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{};
        depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth.depthTestEnable = VK_TRUE;
        depth.depthWriteEnable = VK_TRUE;
        depth.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState color{};
        color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{};
        blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend.attachmentCount = 1;
        blend.pAttachments = &color;
        const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{};
        dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamicStates.data();
        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages.data();
        pipelineInfo.pVertexInputState = &vertex;
        pipelineInfo.pInputAssemblyState = &assembly;
        pipelineInfo.pViewportState = &viewport;
        pipelineInfo.pRasterizationState = &raster;
        pipelineInfo.pMultisampleState = &samples;
        pipelineInfo.pDepthStencilState = &depth;
        pipelineInfo.pColorBlendState = &blend;
        pipelineInfo.pDynamicState = &dynamic;
        pipelineInfo.layout = pipelineLayout;
        pipelineInfo.renderPass = renderPass;
        check(
            vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline),
            "create scene graphics pipeline");
        auto selectionRaster = raster;
        selectionRaster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        selectionRaster.cullMode = VK_CULL_MODE_FRONT_BIT;
        auto selectionDepth = depth;
        selectionDepth.depthWriteEnable = VK_FALSE;
        auto selectionInfo = pipelineInfo;
        selectionInfo.pRasterizationState = &selectionRaster;
        selectionInfo.pDepthStencilState = &selectionDepth;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &selectionInfo, nullptr,
                                        &selectionPipeline),
              "create selection outline pipeline");
        VkPipelineVertexInputStateCreateInfo overlayVertexInput{};
        overlayVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        std::array<VkPipelineShaderStageCreateInfo, 2> overlayStages{};
        for (auto &stage : overlayStages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        overlayStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        overlayStages[0].module = overlayVertex;
        overlayStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        overlayStages[1].module = overlayFragment;
        depth.depthTestEnable = VK_FALSE;
        depth.depthWriteEnable = VK_FALSE;
        VkGraphicsPipelineCreateInfo overlayInfo = pipelineInfo;
        overlayInfo.pStages = overlayStages.data();
        overlayInfo.pVertexInputState = &overlayVertexInput;
        overlayInfo.pDepthStencilState = &depth;
        overlayInfo.layout = overlayLayout;
        // HUD and editor UI draw after post-processing, straight onto the swapchain image.
        overlayInfo.renderPass = presentRenderPass;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &overlayInfo, nullptr,
                                        &overlayPipeline),
              "create overlay graphics pipeline");
        createUiDescriptors();
        VkPipelineLayoutCreateInfo uiLayoutInfo{};
        uiLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        uiLayoutInfo.setLayoutCount = 1;
        uiLayoutInfo.pSetLayouts = &uiSetLayout;
        check(vkCreatePipelineLayout(device, &uiLayoutInfo, nullptr, &uiLayout),
              "create UI pipeline layout");
        std::array<VkPipelineShaderStageCreateInfo, 2> uiStages{};
        for (auto &stage : uiStages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        uiStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        uiStages[0].module = uiVertex;
        uiStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        uiStages[1].module = uiFragment;
        const VkVertexInputBindingDescription uiBinding{0, sizeof(UiVertex),
                                                        VK_VERTEX_INPUT_RATE_VERTEX};
        const std::array<VkVertexInputAttributeDescription, 3> uiAttributes{
            {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0},
             {1, 0, VK_FORMAT_R32G32_SFLOAT, 8},
             {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}}};
        VkPipelineVertexInputStateCreateInfo uiVertexInput{};
        uiVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        uiVertexInput.vertexBindingDescriptionCount = 1;
        uiVertexInput.pVertexBindingDescriptions = &uiBinding;
        uiVertexInput.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(uiAttributes.size());
        uiVertexInput.pVertexAttributeDescriptions = uiAttributes.data();
        VkPipelineColorBlendAttachmentState uiBlend{};
        uiBlend.blendEnable = VK_TRUE;
        uiBlend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        uiBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        uiBlend.colorBlendOp = VK_BLEND_OP_ADD;
        uiBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        uiBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        uiBlend.alphaBlendOp = VK_BLEND_OP_ADD;
        uiBlend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                 VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo uiBlendState{};
        uiBlendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        uiBlendState.attachmentCount = 1;
        uiBlendState.pAttachments = &uiBlend;
        VkGraphicsPipelineCreateInfo uiInfo = pipelineInfo;
        uiInfo.pStages = uiStages.data();
        uiInfo.pVertexInputState = &uiVertexInput;
        uiInfo.pDepthStencilState = &depth;
        uiInfo.pColorBlendState = &uiBlendState;
        uiInfo.layout = uiLayout;
        uiInfo.renderPass = presentRenderPass;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &uiInfo, nullptr, &uiPipeline),
              "create UI graphics pipeline");
        createCompositePipeline(raster, samples, viewport);
        createSkyPipeline();
        createLocalShadowPipeline();
    }

    void createSkyPipeline() {
        std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
        for (auto &stage : stages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = skyVertex;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = skyFragment;
        VkPipelineVertexInputStateCreateInfo noVertices{};
        noVertices.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        VkPipelineInputAssemblyStateCreateInfo assembly{};
        assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{};
        viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{};
        raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo samples{};
        samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{};
        depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth.depthTestEnable = VK_FALSE;
        depth.depthWriteEnable = VK_FALSE;
        VkPipelineColorBlendAttachmentState color{};
        color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{};
        blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend.attachmentCount = 1;
        blend.pAttachments = &color;
        const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{};
        dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
        dynamic.pDynamicStates = dynamicStates.data();
        VkGraphicsPipelineCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        info.stageCount = static_cast<std::uint32_t>(stages.size());
        info.pStages = stages.data();
        info.pVertexInputState = &noVertices;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = pipelineLayout;
        info.renderPass = renderPass;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &skyPipeline),
              "create gradient sky pipeline");
    }

    // Matches the push_constant block in shaders/composite.frag.
    struct CompositePush {
        float exposure = 1;
        float contrast = 1;
        float saturation = 1;
        float vignette = 0;
        std::array<float, 2> inverseExtent{};       // 1 / scene target size (FXAA texel)
        std::array<float, 2> outputInverseExtent{}; // 1 / swapchain size (output pixel to uv)
        std::int32_t tonemapper = 0;
        std::int32_t fxaa = 0;
        std::int32_t outputIsSrgb = 1;
    };
    static_assert(sizeof(CompositePush) == 44);

    // Fullscreen copy of the offscreen scene color into the swapchain image. Shares the UI's
    // single combined-image-sampler set layout; built against the present render pass.
    void createCompositePipeline(const VkPipelineRasterizationStateCreateInfo &raster,
                                 const VkPipelineMultisampleStateCreateInfo &samples,
                                 const VkPipelineViewportStateCreateInfo &viewport) {
        if (!compositeLayout) {
            VkPipelineLayoutCreateInfo layout{};
            layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            layout.setLayoutCount = 1;
            layout.pSetLayouts = &uiSetLayout;
            const VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(CompositePush)};
            layout.pushConstantRangeCount = 1;
            layout.pPushConstantRanges = &range;
            check(vkCreatePipelineLayout(device, &layout, nullptr, &compositeLayout),
                  "create composite pipeline layout");
        }
        std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
        for (auto &stage : stages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = compositeVertex;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = compositeFragment;
        VkPipelineVertexInputStateCreateInfo noVertices{};
        noVertices.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        VkPipelineInputAssemblyStateCreateInfo assembly{};
        assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineColorBlendAttachmentState opaque{};
        opaque.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{};
        blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend.attachmentCount = 1;
        blend.pAttachments = &opaque;
        const std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{};
        dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
        dynamic.pDynamicStates = dynamicStates.data();
        VkGraphicsPipelineCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        info.stageCount = static_cast<std::uint32_t>(stages.size());
        info.pStages = stages.data();
        info.pVertexInputState = &noVertices;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = compositeLayout;
        info.renderPass = presentRenderPass;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr,
                                        &compositePipeline),
              "create composite graphics pipeline");
    }

    // Engine resource state -> Vulkan image layout/access/stage for explicit frame graph barriers.
    struct VulkanState {
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkAccessFlags access = 0;
        VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    };

    static VulkanState vulkanState(ResourceState state) {
        switch (state) {
        case ResourceState::Undefined:
            return {};
        case ResourceState::ColorAttachment:
            return {VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
        case ResourceState::DepthAttachment:
            return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT};
        case ResourceState::DepthRead:
            return {VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT};
        case ResourceState::ShaderRead:
            return {VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT};
        case ResourceState::TransferSource:
            return {VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT};
        case ResourceState::TransferDestination:
            return {VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT};
        case ResourceState::Present:
            return {VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT};
        }
        throw std::logic_error("renderer frame graph state has no Vulkan mapping");
    }

    void recordTransition(VkCommandBuffer commands, VkImage image, VkImageAspectFlags aspect,
                          const FrameTransition &transition, std::uint32_t layers = 1) {
        const auto from = vulkanState(transition.from);
        const auto to = vulkanState(transition.to);
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcAccessMask = from.access;
        barrier.dstAccessMask = to.access;
        barrier.oldLayout = from.layout;
        barrier.newLayout = to.layout;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {aspect, 0, 1, 0, layers};
        vkCmdPipelineBarrier(commands, from.stage, to.stage, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        ++stats.graphBarriers;
    }

    // Scene viewport in scene-target pixels: the full target, or the editor's viewport rectangle
    // scaled by the resolution scale.
    VkRect2D sceneScissor() const {
        if (!viewportConstrained)
            return VkRect2D{{0, 0}, renderExtent};
        if (renderExtent.width == extent.width && renderExtent.height == extent.height)
            return viewportRect;
        const double scaleX = static_cast<double>(renderExtent.width) / extent.width;
        const double scaleY = static_cast<double>(renderExtent.height) / extent.height;
        const auto x0 = static_cast<std::int32_t>(std::floor(viewportRect.offset.x * scaleX));
        const auto y0 = static_cast<std::int32_t>(std::floor(viewportRect.offset.y * scaleY));
        const auto x1 = std::min<std::int32_t>(
            static_cast<std::int32_t>(renderExtent.width),
            static_cast<std::int32_t>(
                std::ceil((viewportRect.offset.x + static_cast<double>(viewportRect.extent.width)) *
                          scaleX)));
        const auto y1 = std::min<std::int32_t>(
            static_cast<std::int32_t>(renderExtent.height),
            static_cast<std::int32_t>(std::ceil(
                (viewportRect.offset.y + static_cast<double>(viewportRect.extent.height)) *
                scaleY)));
        return VkRect2D{{x0, y0},
                        {static_cast<std::uint32_t>(std::max(x1 - x0, 1)),
                         static_cast<std::uint32_t>(std::max(y1 - y0, 1))}};
    }

    // The scene's rectangle on the swapchain image: the full image, or the editor's viewport
    // rectangle. The HUD draws in the present pass, so it is not scaled by the resolution scale.
    VkRect2D presentScissor() const {
        return viewportConstrained ? viewportRect : VkRect2D{{0, 0}, extent};
    }

    // The camera with its far plane scaled by View Distance (ADR 0053).
    core::Camera viewDistanceCamera() const {
        auto result = camera;
        result.farPlane =
            std::max(camera.farPlane * quality.viewDistanceScale, camera.nearPlane * 2.0f);
        return result;
    }

    Bounds shadowBounds() const {
        std::optional<Bounds> bounds;
        const auto include = [&](core::Vec3 position, core::Vec3 scale) {
            const float radius =
                std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)}) * 0.9f;
            includeBox(bounds, position, {radius, radius, radius});
        };
        if (useScenario) {
            for (const auto &entity : scenario)
                if (entity.mesh)
                    include(entity.transform.position, entity.transform.scale);
        } else {
            for (const auto &box : scene::arenaBoxes)
                include(box.position, box.scale);
            for (const auto &target : scene::arenaTargets)
                include(target.position, target.scale);
        }
        if (!bounds)
            includeBox(bounds, camera.position, {8, 8, 8});
        return *bounds;
    }

    // World Settings, replaced by the scenario's primary Directional Light and Sky Light actors
    // (ADR 0050, ADR 0051). Valid for the frame being recorded; refreshed by updateFrameLighting.
    const scene::WorldLighting &activeLighting() const {
        return frameLighting;
    }

    // Gathers enabled Point/Spot lights from the scenario and keeps the most important ones.
    std::vector<LocalLight> visibleLocalLights(core::Vec3 forward) {
        localLightScratch.clear();
        stats.localLightCandidates = 0;
        if (!useScenario)
            return {};
        for (const auto &entity : scenario) {
            if (!entity.light || !entity.light->enabled ||
                (entity.light->type != scene::LightType::Point &&
                 entity.light->type != scene::LightType::Spot) ||
                scene::lightError(*entity.light))
                continue;
            const auto &light = *entity.light;
            constexpr float degrees = 3.14159265f / 180.0f;
            LocalLight local;
            local.position = entity.transform.position;
            local.direction = scene::lightForward(entity.transform);
            local.color = {light.color[0], light.color[1], light.color[2]};
            local.intensity = light.intensity;
            local.radius = light.radius;
            local.sourceRadius = light.sourceRadius;
            local.spot = light.type == scene::LightType::Spot;
            local.cosOuter = std::cos(light.outerConeDegrees * degrees);
            local.cosInner =
                std::max(std::cos(light.innerConeDegrees * degrees), local.cosOuter + 1e-4f);
            local.castShadows = light.castShadows;
            local.shadowBias = light.shadowBias;
            local.shadowSlopeBias = light.shadowSlopeBias;
            localLightScratch.push_back(local);
        }
        stats.localLightCandidates = static_cast<std::uint32_t>(localLightScratch.size());
        return selectLights(localLightScratch, camera.position, forward);
    }

    void updateFrameLighting(std::size_t slot) {
        const auto lightingStart = std::chrono::steady_clock::now();
        const auto &lit = frameLighting;
        scene::WorldSettings world;
        world.lighting = lit;
        scene::validateWorldSettings(world);
        const float directionLength = std::sqrt(lit.sunDirection.x * lit.sunDirection.x +
                                                lit.sunDirection.y * lit.sunDirection.y +
                                                lit.sunDirection.z * lit.sunDirection.z);
        const core::Vec3 direction{lit.sunDirection.x / directionLength,
                                   lit.sunDirection.y / directionLength,
                                   lit.sunDirection.z / directionLength};
        const auto scissor = sceneScissor();
        const float aspect =
            static_cast<float>(scissor.extent.width) / static_cast<float>(scissor.extent.height);
        // View Distance (ADR 0053) scales the camera far plane.
        const core::Camera viewCamera = viewDistanceCamera();
        FrameLighting data{};
        data.viewProjection = core::cameraMatrix(viewCamera, aspect);
        data.sunDirectionIntensity = {direction.x, direction.y, direction.z, lit.sunIntensity};
        data.sunColorShadow = {lit.sunColor.x, lit.sunColor.y, lit.sunColor.z,
                               lit.castShadows ? 1.0f : 0.0f};
        data.skyAmbient = {lit.skyAmbient.x, lit.skyAmbient.y, lit.skyAmbient.z, 0};
        data.groundAmbient = {lit.groundAmbient.x, lit.groundAmbient.y, lit.groundAmbient.z, 0};
        data.qualityParameters = {quality.reflections == ReflectionMode::SkyOnly ? 1.0f : 0.0f,
                                  quality.globalIllumination == GlobalIlluminationMode::Off ? 1.0f
                                                                                            : 0.0f,
                                  static_cast<float>(quality.pcfRadius),
                                  // w = last mip of the sky reflection cube (ADR 0054)
                                  static_cast<float>(environmentCube.levels - 1)};
        data.horizonColor = {lit.horizonColor.x, lit.horizonColor.y, lit.horizonColor.z, 0};
        data.zenithColor = {lit.zenithColor.x, lit.zenithColor.y, lit.zenithColor.z, 0};
        const float cosPitch = std::cos(camera.pitch);
        const core::Vec3 forward{-std::sin(camera.yaw) * cosPitch, std::sin(camera.pitch),
                                 -std::cos(camera.yaw) * cosPitch};
        const core::Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
        const core::Vec3 up{-right.z * forward.y, right.z * forward.x - right.x * forward.z,
                            right.x * forward.y};
        // cameraForward.w = 1 for an orthographic view (parallel view rays; ADR 0062).
        data.cameraForward = {forward.x, forward.y, forward.z, camera.orthographic ? 1.0f : 0.0f};
        const float orthoHalfWidth = camera.orthographicWidth * 0.5f;
        const float orthoHalfHeight = core::orthographicHeight(camera, aspect) * 0.5f;
        data.cameraRight = {right.x, right.y, right.z, 0};
        data.cameraUp = {up.x, up.y, up.z, 0};
        data.cameraParameters = {aspect, std::tan(camera.verticalFov * 0.5f),
                                 static_cast<float>(scissor.extent.width),
                                 static_cast<float>(scissor.extent.height)};
        data.viewportOrigin = {static_cast<float>(scissor.offset.x),
                               static_cast<float>(scissor.offset.y), 0, 0};
        // Cascaded sun shadows (ADR 0053): texel-snapped cascades around the camera frustum.
        sunShadowActive = lit.castShadows && sunCascadeSettings.count > 0;
        if (!sunShadowActive)
            cascadeSet = {};
        if (sunShadowActive) {
            const auto bounds = shadowBounds();
            const core::Vec3 half{(bounds.maximum.x - bounds.minimum.x) * 0.5f,
                                  (bounds.maximum.y - bounds.minimum.y) * 0.5f,
                                  (bounds.maximum.z - bounds.minimum.z) * 0.5f};
            const float sceneRadius =
                std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
            const CascadeView cascadeView{camera.position,
                                          forward,
                                          right,
                                          up,
                                          std::tan(camera.verticalFov * 0.5f),
                                          aspect,
                                          camera.orthographic,
                                          orthoHalfWidth,
                                          orthoHalfHeight};
            // Cascades are fitted with slack and kept while the camera stays inside them, so a
            // far cascade keeps its matrix (and its cached depth) for many frames of movement.
            const CascadeSet previousCascades = cascadeSet;
            // An orthographic view has no perspective foreshortening: split linearly.
            auto cascadeSettings = sunCascadeSettings;
            if (camera.orthographic)
                cascadeSettings.exponent = minCascadeExponent;
            cascadeSet = buildCascades(cascadeView, camera.nearPlane, viewCamera.farPlane,
                                       cascadeSettings, direction, appliedSunShadow.resolution,
                                       std::ceil(std::min(sceneRadius, 1000.0f) / 8.0f) * 8.0f,
                                       &previousCascades, cascadeFitSlack);
            for (unsigned index = 0; index < cascadeSet.count; ++index) {
                const auto &cascade = cascadeSet.cascades[index];
                data.cascadeViewProjection[index] = cascade.viewProjection;
                data.cascadeSplits[index] = cascade.splitFar;
                data.cascadeTexel[index] = {cascade.texelWorldSize, 1.0f / cascade.depthRange, 0,
                                            0};
            }
            data.cascadeParameters = {static_cast<float>(cascadeSet.count),
                                      cascadeSet.transitionFraction, 0, 0};
        }
        data.sunColorShadow[3] = sunShadowActive ? 1.0f : 0.0f;
        stats.sunCascades = cascadeSet.count;
        // Additional directional lights (ADR 0051) light without shadows.
        data.extraSunInfo = {static_cast<float>(lightingSetup.extraCount), 0, 0, 0};
        for (std::size_t extra = 0; extra < lightingSetup.extraCount; ++extra) {
            const auto &entity = *lightingSetup.extraDirectional[extra];
            const auto travel = scene::lightForward(entity.transform);
            data.extraSunDirection[extra] = {-travel.x, -travel.y, -travel.z,
                                             std::clamp(entity.light->intensity, 0.f, 16.f)};
            data.extraSunColor[extra] = {entity.light->color[0], entity.light->color[1],
                                         entity.light->color[2], 0};
        }
        stats.extraDirectionalLights = static_cast<std::uint32_t>(lightingSetup.extraCount);
        stats.ignoredDirectionalLights =
            static_cast<std::uint32_t>(lightingSetup.ignoredDirectional);

        // Clustered forward lights (ADR 0051): rank, allocate shadow layers, assign to froxels.
        const auto locals = visibleLocalLights(forward);
        stats.visibleLights = static_cast<std::uint32_t>(locals.size());
        const auto shadows = allocateLocalShadows(locals, appliedShadowSettings.maxShadowedLights,
                                                  appliedShadowSettings.layers);
        stats.shadowCandidates = shadows.candidates;
        stats.shadowedLights = shadows.shadowed;
        stats.shadowLayersUsed = shadows.layersUsed;
        stats.shadowFallbacks = shadows.fallbacks;
        localShadowPasses.clear();
        const unsigned shadowResolution = appliedShadowSettings.resolution;
        gpuLights.resize(locals.size());
        for (std::size_t index = 0; index < locals.size(); ++index) {
            const auto &light = locals[index];
            auto &gpu = gpuLights[index];
            const int layer = shadows.baseLayer[index];
            gpu.positionRadius = {light.position.x, light.position.y, light.position.z,
                                  light.radius};
            gpu.colorIntensity = {light.color.x, light.color.y, light.color.z, light.intensity};
            gpu.directionSpot = {light.direction.x, light.direction.y, light.direction.z,
                                 light.spot ? 1.0f : 0.0f};
            gpu.parameters = {light.cosInner, light.cosOuter, light.sourceRadius,
                              static_cast<float>(layer)};
            float spotTanHalf = 0;
            gpu.shadowMatrix = core::identity();
            if (layer >= 0 && light.spot) {
                gpu.shadowMatrix = spotShadowMatrix(light);
                // The matrix scales x/y by 1 / tan(half fov); recover it for the texel size.
                spotTanHalf =
                    1.0f / std::sqrt(gpu.shadowMatrix.at(0, 0) * gpu.shadowMatrix.at(0, 0) +
                                     gpu.shadowMatrix.at(0, 1) * gpu.shadowMatrix.at(0, 1) +
                                     gpu.shadowMatrix.at(0, 2) * gpu.shadowMatrix.at(0, 2));
                localShadowPasses.push_back({static_cast<std::uint32_t>(layer), gpu.shadowMatrix,
                                             light.position, light.radius});
            } else if (layer >= 0) {
                for (unsigned face = 0; face < pointShadowFaces; ++face)
                    localShadowPasses.push_back({static_cast<std::uint32_t>(layer) + face,
                                                 pointShadowMatrix(light, face, shadowResolution),
                                                 light.position, light.radius});
            }
            gpu.shadowParameters = {light.shadowBias, light.shadowSlopeBias, spotTanHalf, 0};
        }
        const std::array<float, 4> viewUp{up.x, up.y, up.z, 0};
        ClusterView clusterView;
        clusterView.position = camera.position;
        clusterView.forward = forward;
        clusterView.right = right;
        clusterView.up = {viewUp[0], viewUp[1], viewUp[2]};
        clusterView.tanHalfY = std::tan(camera.verticalFov * 0.5f);
        clusterView.aspect = aspect;
        clusterView.orthographic = camera.orthographic;
        clusterView.orthoHalfWidth = orthoHalfWidth;
        clusterView.orthoHalfHeight = orthoHalfHeight;
        clusterView.nearPlane = viewCamera.nearPlane;
        clusterView.farPlane = viewCamera.farPlane;
        assignLightsToClusters(locals, clusterView, clusterGrid);
        stats.clusterOccupied = clusterGrid.occupied;
        stats.clusterMaxLights = clusterGrid.maxCount;
        stats.clusterAssignments = clusterGrid.assignments;
        stats.clusterOverflow = clusterGrid.overflow;
        data.cameraPosition = {camera.position.x, camera.position.y, camera.position.z,
                               static_cast<float>(locals.size())};
        data.clusterParameters = {viewCamera.nearPlane, viewCamera.farPlane,
                                  static_cast<float>(clusterGridZ) /
                                      std::log(viewCamera.farPlane / viewCamera.nearPlane),
                                  0};
        data.localShadowParameters = {1.0f / static_cast<float>(shadowResolution),
                                      static_cast<float>(shadowResolution),
                                      pointShadowTanHalf(shadowResolution), localShadowNear};
        const auto upload = [&](VkDeviceMemory memory, const void *source, std::size_t bytes,
                                const char *operation) {
            void *mapped = nullptr;
            check(vkMapMemory(device, memory, 0, bytes, 0, &mapped), operation);
            std::memcpy(mapped, source, bytes);
            vkUnmapMemory(device, memory);
        };
        upload(lightingMemory[slot], &data, sizeof(data), "map frame lighting buffer");
        if (!gpuLights.empty())
            upload(localLightMemory[slot], gpuLights.data(),
                   gpuLights.size() * sizeof(GpuLocalLight), "map local light buffer");
        // Ranges first, then the light index list they point into.
        const std::size_t rangeBytes = clusterGrid.ranges.size() * sizeof(std::uint32_t);
        const std::size_t indexBytes = clusterGrid.indices.size() * sizeof(std::uint32_t);
        void *mapped = nullptr;
        check(vkMapMemory(device, clusterMemory[slot], 0, rangeBytes + indexBytes, 0, &mapped),
              "map light cluster buffer");
        std::memcpy(mapped, clusterGrid.ranges.data(), rangeBytes);
        if (indexBytes)
            std::memcpy(static_cast<char *>(mapped) + rangeBytes, clusterGrid.indices.data(),
                        indexBytes);
        vkUnmapMemory(device, clusterMemory[slot]);
        stats.lightingCpuMilliseconds = std::chrono::duration<double, std::milli>(
                                            std::chrono::steady_clock::now() - lightingStart)
                                            .count();
    }

    void drawSky(VkCommandBuffer commands) {
        const auto scissor = sceneScissor();
        const VkViewport viewport{static_cast<float>(scissor.offset.x),
                                  static_cast<float>(scissor.offset.y),
                                  static_cast<float>(scissor.extent.width),
                                  static_cast<float>(scissor.extent.height),
                                  0,
                                  1};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1,
                                &lightingSets[currentFrame], 0, nullptr);
        vkCmdDraw(commands, 3, 1, 0, 0);
    }

    // Draws one caster into the bound depth-only shadow pipeline with `viewProjection` pushed next
    // to its model matrix (shared by the sun cascades and the local light maps).
    void drawShadowCaster(VkCommandBuffer commands, const scene::Entity &entity,
                          const core::Mat4 &viewProjection, std::uint32_t &draws) {
        const VkDeviceSize offset = 0;
        struct ShadowPush {
            core::Mat4 model;
            core::Mat4 viewProjection;
        };
        const auto draw = [&](VkBuffer buffer, VkDeviceSize indicesOffset, VkIndexType indexType,
                              std::uint32_t indexCount, const scene::Transform &transform) {
            vkCmdBindVertexBuffers(commands, 0, 1, &buffer, &offset);
            vkCmdBindIndexBuffer(commands, buffer, indicesOffset, indexType);
            const ShadowPush push{
                core::modelMatrix(transform.position, transform.scale, transform.rotation),
                viewProjection};
            vkCmdPushConstants(commands, localShadowLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                               sizeof(push), &push);
            vkCmdDrawIndexed(commands, indexCount, 1, 0, 0, 0);
            ++draws;
            shadowIndexCount += indexCount;
        };
        try {
            if (drawsFallbackCube(entity.meshAsset)) {
                draw(meshBuffer, indexOffset, VK_INDEX_TYPE_UINT16, 36, entity.transform);
            } else if (const auto *builtin = builtinMesh(entity.meshAsset)) {
                draw(builtin->buffer, builtin->indexOffset, VK_INDEX_TYPE_UINT32, builtin->indices,
                     entity.transform);
            } else {
                const auto animated = animatedMeshes.find(entity.id);
                const auto &mesh = animated == animatedMeshes.end()
                                       ? cachedMesh(entity.meshAsset)
                                       : animated->second.slots[currentFrame];
                draw(mesh.buffer, mesh.indexOffset, VK_INDEX_TYPE_UINT32, mesh.indices,
                     entity.transform);
            }
        } catch (const std::exception &) {
            // Missing/invalid source resources follow the same skip-one-actor path as the
            // visible scene; the resource failure is already reported there.
        }
    }

    // One layer's image barrier (depth aspect) for the cascade cache copies.
    void layerBarrier(VkCommandBuffer commands, VkImage image, std::uint32_t layer,
                      std::uint32_t layers, VkImageLayout from, VkImageLayout to,
                      VkPipelineStageFlags sourceStage, VkAccessFlags sourceAccess,
                      VkPipelineStageFlags destinationStage, VkAccessFlags destinationAccess) {
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcAccessMask = sourceAccess;
        barrier.dstAccessMask = destinationAccess;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, layer, layers};
        vkCmdPipelineBarrier(commands, sourceStage, destinationStage, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        ++stats.graphBarriers;
    }

    // Per-frame facts about every potential sun caster, computed once and shared by the cascades:
    // bounding sphere radius, whether it moves (so it cannot live in the static cache) and a
    // fingerprint of everything that decides what it draws.
    void prepareSunCasters() {
        sunCasterInfos.clear();
        for (const auto &entity : scenario) {
            // Emissive effect meshes (muzzle flashes, tracers) cast no shadow.
            if (!entity.mesh || entity.tint[3] > 1.5f)
                continue;
            SunCaster info;
            info.entity = &entity;
            info.animated = animatedMeshes.contains(entity.id);
            // Static: a placed collider that never moves. Everything else (skinned or moving
            // bodies, effect debris, actors without a collider) is redrawn every time it changes.
            info.dynamic = info.animated ||
                           entity.collider.motion != scene::ColliderMotion::Static ||
                           entity.collider.shape == scene::ColliderShape::None;
            const auto &scale = entity.transform.scale;
            info.reach = (info.animated ? 0.9f : 0.55f) *
                         std::sqrt(scale.x * scale.x + scale.y * scale.y + scale.z * scale.z);
            std::uint64_t hash = 14695981039346656037ull;
            mixHash(hash, &entity.id, sizeof(entity.id));
            mixHash(hash, &entity.transform, sizeof(entity.transform));
            mixHash(hash, entity.meshAsset.data(), entity.meshAsset.size());
            if (!info.animated && !drawsFallbackCube(entity.meshAsset) &&
                !scene::isBuiltinMeshReference(entity.meshAsset)) {
                const auto imported = importedMeshes.find(
                    resourceManager.identify(resources::ResourceKind::Mesh, entity.meshAsset)
                        .value);
                if (imported != importedMeshes.end())
                    mixHash(hash, &imported->second.revision, sizeof(imported->second.revision));
            }
            info.hash = hash;
            sunCasterInfos.push_back(info);
        }
    }

    // Cascaded sun shadow maps (ADR 0053): one depth-only render pass per cascade. A caster is
    // drawn into a cascade only when its bounding sphere overlaps the cascade's box. Like
    // Unreal's cached shadow maps, work is reused where it is valid:
    //  - a cascade whose (texel-snapped) matrix and casters are unchanged since it was drawn is
    //    not touched at all;
    //  - otherwise, when moving casters (a skinned character, bodies) share it with static
    //    ones, the static casters live in a per-cascade cache that is re-rendered only when the
    //    matrix or a static caster changed; each frame the cache is copied into the cascade and
    //    only the moving casters are drawn on top.
    void drawSunShadowMaps(VkCommandBuffer commands) {
        const auto start = std::chrono::steady_clock::now();
        std::uint32_t draws = 0;
        std::uint32_t cached = 0;
        std::uint32_t staticRenders = 0;
        shadowIndexCount = 0;
        if (sunShadowActive) {
            const std::uint32_t resolution = appliedSunShadow.resolution;
            const std::uint32_t layers = appliedSunShadow.layers;
            VkClearValue clear{};
            clear.depthStencil = {1, 0};
            const VkViewport viewport{
                0, 0, static_cast<float>(resolution), static_cast<float>(resolution), 0, 1};
            const VkRect2D scissor{{0, 0}, {resolution, resolution}};
            if (useScenario)
                prepareSunCasters();
            if (!sunStaticReady) {
                layerBarrier(commands, sunStaticDepth.image, 0, layers, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                             VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                             VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                 VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
                sunStaticReady = true;
            }
            const auto beginPass = [&](VkRenderPass pass, VkFramebuffer framebuffer) {
                VkRenderPassBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                begin.renderPass = pass;
                begin.framebuffer = framebuffer;
                begin.renderArea.extent = {resolution, resolution};
                begin.clearValueCount = 1;
                begin.pClearValues = &clear;
                vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(commands, 0, 1, &viewport);
                vkCmdSetScissor(commands, 0, 1, &scissor);
                vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, localShadowPipeline);
            };
            for (unsigned cascade = 0; cascade < cascadeSet.count; ++cascade) {
                const auto &projection = cascadeSet.cascades[cascade].viewProjection;
                sunStaticCasters.clear();
                sunDynamicCasters.clear();
                std::uint64_t staticKey = 14695981039346656037ull;
                std::uint64_t dynamicKey = 14695981039346656037ull;
                mixHash(staticKey, projection.values.data(),
                        projection.values.size() * sizeof(float));
                mixHash(staticKey, &resolution, sizeof(resolution));
                bool animatedInRange = false;
                if (useScenario) {
                    for (const auto &info : sunCasterInfos) {
                        if (!sphereInViewProjection(projection, info.entity->transform.position,
                                                    info.reach))
                            continue;
                        if (info.dynamic) {
                            sunDynamicCasters.push_back(info.entity);
                            mixHash(dynamicKey, &info.hash, sizeof(info.hash));
                            animatedInRange |= info.animated;
                        } else {
                            sunStaticCasters.push_back(info.entity);
                            mixHash(staticKey, &info.hash, sizeof(info.hash));
                        }
                    }
                }
                staticKey |= 1; // 0 means "never drawn"
                std::uint64_t finalKey = staticKey;
                mixHash(finalKey, &dynamicKey, sizeof(dynamicKey));
                finalKey |= 1;
                if (!useScenario || animatedInRange)
                    finalKey = 0; // skinned casters (and the unfingerprinted built-in scene) move
                if (finalKey != 0 && sunShadowLayerKeys.at(cascade) == finalKey) {
                    ++cached;
                    continue;
                }
                sunShadowLayerKeys.at(cascade) = finalKey;
                const bool split = useScenario && !sunDynamicCasters.empty();
                if (!split) {
                    // Everything is static, or the built-in scene: draw straight into the cascade.
                    beginPass(shadowRenderPass, sunShadowFramebuffers.at(cascade));
                    if (useScenario) {
                        for (const auto *caster : sunStaticCasters)
                            drawShadowCaster(commands, *caster, projection, draws);
                    } else {
                        scene::Entity cube;
                        for (const auto &box : scene::arenaBoxes) {
                            cube.transform = {
                                {box.position.x, box.position.y, box.position.z}, box.scale, {}};
                            drawShadowCaster(commands, cube, projection, draws);
                        }
                        for (const auto &target : scene::arenaTargets) {
                            cube.transform = {
                                {target.position.x, target.position.y, target.position.z},
                                target.scale,
                                {}};
                            drawShadowCaster(commands, cube, projection, draws);
                        }
                    }
                    vkCmdEndRenderPass(commands);
                    continue;
                }
                // Static cache: re-render only when the matrix or a static caster changed.
                const bool staticRendered = sunStaticLayerKeys.at(cascade) != staticKey;
                if (staticRendered) {
                    sunStaticLayerKeys.at(cascade) = staticKey;
                    ++staticRenders;
                    beginPass(shadowRenderPass, sunStaticFramebuffers.at(cascade));
                    for (const auto *caster : sunStaticCasters)
                        drawShadowCaster(commands, *caster, projection, draws);
                    vkCmdEndRenderPass(commands);
                }
                // Copy the cached static depth into the cascade, then add the moving casters.
                const auto attachment = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                constexpr VkPipelineStageFlags fragmentTests =
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                constexpr VkAccessFlags attachmentAccess =
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                layerBarrier(commands, sunStaticDepth.image, cascade, 1, attachment,
                             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                             VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
                layerBarrier(commands, shadowDepth.image, cascade, 1, attachment,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, fragmentTests, attachmentAccess,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
                VkImageCopy copy{};
                copy.srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, cascade, 1};
                copy.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, cascade, 1};
                copy.extent = {resolution, resolution, 1};
                vkCmdCopyImage(commands, sunStaticDepth.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               shadowDepth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                layerBarrier(commands, sunStaticDepth.image, cascade, 1,
                             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, attachment,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                             fragmentTests, attachmentAccess);
                layerBarrier(commands, shadowDepth.image, cascade, 1,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, attachment,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                             fragmentTests, attachmentAccess);
                beginPass(shadowLoadRenderPass, sunShadowFramebuffers.at(cascade));
                for (const auto *caster : sunDynamicCasters)
                    drawShadowCaster(commands, *caster, projection, draws);
                vkCmdEndRenderPass(commands);
            }
        }
        stats.shadowDrawCalls = draws;
        stats.sunShadowCachedCascades = cached;
        stats.sunShadowStaticRenders = staticRenders;
        stats.sunShadowTriangles = shadowIndexCount / 3;
        stats.shadowPassMilliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        shadowInitialized = true;
    }

    static void mixHash(std::uint64_t &hash, const void *data, std::size_t bytes) {
        const auto *source = static_cast<const unsigned char *>(data);
        for (std::size_t index = 0; index < bytes; ++index) {
            hash ^= source[index];
            hash *= 1099511628211ull; // FNV-1a
        }
    }

    // Depth maps of the frame's shadowed Point/Spot lights (ADR 0051): one render pass per layer.
    // A caster is drawn only when its bounding sphere can reach the light's influence sphere and
    // overlaps the layer's frustum. Emissive effect meshes (muzzle flashes, tracers) cast no
    // shadow. Like Unreal's cached shadow maps for stationary lights, a layer is re-rendered only
    // when its light matrix or any caster inside it changed since the layer was last drawn, so a
    // static scene costs nothing per frame; animated casters in range force a redraw.
    void drawLocalShadowMaps(VkCommandBuffer commands) {
        const auto start = std::chrono::steady_clock::now();
        std::uint32_t draws = 0;
        std::uint32_t cached = 0;
        if (useScenario && !localShadowPasses.empty()) {
            const std::uint32_t resolution = appliedShadowSettings.resolution;
            VkClearValue clear{};
            clear.depthStencil = {1, 0};
            const VkViewport viewport{
                0, 0, static_cast<float>(resolution), static_cast<float>(resolution), 0, 1};
            const VkRect2D scissor{{0, 0}, {resolution, resolution}};
            for (const auto &pass : localShadowPasses) {
                // Select the casters and fingerprint them (and the light) in one scene walk.
                localShadowCasters.clear();
                std::uint64_t key = 14695981039346656037ull;
                mixHash(key, pass.viewProjection.values.data(),
                        pass.viewProjection.values.size() * sizeof(float));
                mixHash(key, &pass.radius, sizeof(pass.radius));
                mixHash(key, &resolution, sizeof(resolution));
                bool animatedInRange = false;
                for (const auto &entity : scenario) {
                    if (!entity.mesh || entity.tint[3] > 1.5f)
                        continue;
                    // Normalised meshes fit the unit cube, so a sphere around the scaled extents
                    // bounds them; animated (CPU-skinned) meshes get extra room.
                    const bool animated = animatedMeshes.contains(entity.id);
                    const auto &scale = entity.transform.scale;
                    const float reach =
                        (animated ? 0.9f : 0.55f) *
                        std::sqrt(scale.x * scale.x + scale.y * scale.y + scale.z * scale.z);
                    const float dx = entity.transform.position.x - pass.lightPosition.x;
                    const float dy = entity.transform.position.y - pass.lightPosition.y;
                    const float dz = entity.transform.position.z - pass.lightPosition.z;
                    const float limit = pass.radius + reach;
                    if (dx * dx + dy * dy + dz * dz > limit * limit ||
                        !sphereInViewProjection(pass.viewProjection, entity.transform.position,
                                                reach))
                        continue;
                    localShadowCasters.push_back(&entity);
                    animatedInRange |= animated;
                    mixHash(key, &entity.id, sizeof(entity.id));
                    mixHash(key, &entity.transform, sizeof(entity.transform));
                    mixHash(key, entity.meshAsset.data(), entity.meshAsset.size());
                    if (!animated && !drawsFallbackCube(entity.meshAsset) &&
                        !scene::isBuiltinMeshReference(entity.meshAsset)) {
                        const auto imported = importedMeshes.find(
                            resourceManager
                                .identify(resources::ResourceKind::Mesh, entity.meshAsset)
                                .value);
                        if (imported != importedMeshes.end())
                            mixHash(key, &imported->second.revision,
                                    sizeof(imported->second.revision));
                    }
                }
                key |= 1; // 0 means "never drawn"
                if (animatedInRange)
                    key = 0; // skinned casters move every frame
                if (key != 0 && localShadowLayerKeys.at(pass.layer) == key) {
                    ++cached;
                    continue;
                }
                localShadowLayerKeys.at(pass.layer) = key;
                VkRenderPassBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                begin.renderPass = shadowRenderPass;
                begin.framebuffer = localShadowFramebuffers.at(pass.layer);
                begin.renderArea.extent = {resolution, resolution};
                begin.clearValueCount = 1;
                begin.pClearValues = &clear;
                vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(commands, 0, 1, &viewport);
                vkCmdSetScissor(commands, 0, 1, &scissor);
                vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, localShadowPipeline);
                for (const auto *caster : localShadowCasters)
                    drawShadowCaster(commands, *caster, pass.viewProjection, draws);
                vkCmdEndRenderPass(commands);
            }
        }
        stats.localShadowDrawCalls = draws;
        stats.localShadowCachedLayers = cached;
        stats.localShadowPassMilliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        localShadowInitialized = true;
    }

    void drawScene(VkCommandBuffer commands) {
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                &material, 0, nullptr);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1,
                                &lightingSets[currentFrame], 0, nullptr);
        const auto scissor = sceneScissor();
        const VkViewport viewport{static_cast<float>(scissor.offset.x),
                                  static_cast<float>(scissor.offset.y),
                                  static_cast<float>(scissor.extent.width),
                                  static_cast<float>(scissor.extent.height),
                                  0,
                                  1};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        const VkDeviceSize offset = 0;
        // Near orange cube precedes a farther blue cube; depth must win over draw order.
        const auto draw = [&](VkDescriptorSet image, VkBuffer buffer, VkDeviceSize indicesOffset,
                              VkIndexType indexType, std::uint32_t indexCount, core::Vec3 position,
                              core::Vec3 scale, const std::array<float, 4> &tint, float tiling,
                              core::Vec3 rotation = {}) {
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                    &image, 0, nullptr);
            vkCmdBindVertexBuffers(commands, 0, 1, &buffer, &offset);
            vkCmdBindIndexBuffer(commands, buffer, indicesOffset, indexType);
            const Push push{core::modelMatrix(position, scale, rotation),
                            tint,
                            {tiling, tiling, 0, 0},
                            // z = world-grid texture scale; the surface (roughness, metallic, UV
                            // mode) comes from the material set (ADR 0054).
                            {0, 0, tiling / 8.0f, 0}};
            vkCmdPushConstants(commands, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                               sizeof(push), &push);
            vkCmdDrawIndexed(commands, indexCount, 1, 0, 0, 0);
        };
        stats.viewDistanceCulled = 0;
        if (useScenario) {
            std::uint32_t count = 0;
            std::unordered_set<std::uint64_t> failedEntities;
            // View Distance below 1 (ADR 0053) also skips scenery entirely beyond the scaled far
            // plane, saving its vertex work; selected actors stay visible in the editor.
            const bool cullByDistance = quality.viewDistanceScale < 1.0f;
            const float viewDistance = camera.farPlane * quality.viewDistanceScale;
            for (const auto &entity : scenario) {
                if (!entity.mesh) {
                    continue;
                }
                if (cullByDistance && !selectedEntities.contains(entity.id)) {
                    const auto &scale = entity.transform.scale;
                    const float reach =
                        (animatedMeshes.contains(entity.id) ? 0.9f : 0.55f) *
                        std::sqrt(scale.x * scale.x + scale.y * scale.y + scale.z * scale.z);
                    const float dx = entity.transform.position.x - camera.position.x;
                    const float dy = entity.transform.position.y - camera.position.y;
                    const float dz = entity.transform.position.z - camera.position.z;
                    const float limit = viewDistance + reach;
                    if (dx * dx + dy * dy + dz * dz > limit * limit) {
                        ++stats.viewDistanceCulled;
                        continue;
                    }
                }
                try {
                    if (drawsFallbackCube(entity.meshAsset)) {
                        draw(materialFor(entity), meshBuffer, indexOffset, VK_INDEX_TYPE_UINT16, 36,
                             entity.transform.position, entity.transform.scale, entity.tint,
                             entity.tiling, entity.transform.rotation);
                    } else if (const auto *builtin = builtinMesh(entity.meshAsset)) {
                        draw(materialFor(entity), builtin->buffer, builtin->indexOffset,
                             VK_INDEX_TYPE_UINT32, builtin->indices, entity.transform.position,
                             entity.transform.scale, entity.tint, entity.tiling,
                             entity.transform.rotation);
                    } else {
                        const auto animated = animatedMeshes.find(entity.id);
                        const auto &mesh = animated == animatedMeshes.end()
                                               ? cachedMesh(entity.meshAsset)
                                               : animated->second.slots[currentFrame];
                        draw(materialFor(entity), mesh.buffer, mesh.indexOffset,
                             VK_INDEX_TYPE_UINT32, mesh.indices, entity.transform.position,
                             entity.transform.scale, entity.tint, entity.tiling,
                             entity.transform.rotation);
                    }
                    ++count;
                } catch (const std::exception &error) {
                    failedEntities.insert(entity.id);
                    (void)error;
                }
            }
            // Inverted hull, drawn after scene depth: only the expanded silhouette survives.
            for (const auto &entity : scenario) {
                if (!entity.mesh || !selectedEntities.contains(entity.id) ||
                    failedEntities.contains(entity.id)) {
                    continue;
                }
                vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, selectionPipeline);
                VkDescriptorSet selectedMaterial = material;
                try {
                    selectedMaterial = materialFor(entity);
                } catch (const std::exception &error) {
                    (void)error;
                    break;
                }
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout,
                                        0, 1, &selectedMaterial, 0, nullptr);
                VkBuffer selectedBuffer = meshBuffer;
                VkDeviceSize selectedIndexOffset = indexOffset;
                VkIndexType selectedIndexType = VK_INDEX_TYPE_UINT16;
                std::uint32_t selectedIndexCount = 36;
                const GpuMesh *builtin = nullptr;
                try {
                    builtin = builtinMesh(entity.meshAsset);
                } catch (const std::exception &error) {
                    (void)error;
                    break;
                }
                if (builtin) {
                    selectedBuffer = builtin->buffer;
                    selectedIndexOffset = builtin->hullOffset;
                    selectedIndexType = VK_INDEX_TYPE_UINT32;
                    selectedIndexCount = builtin->hullIndices;
                } else if (!drawsFallbackCube(entity.meshAsset)) {
                    const auto animated = animatedMeshes.find(entity.id);
                    const auto &mesh = animated == animatedMeshes.end()
                                           ? cachedMesh(entity.meshAsset)
                                           : animated->second.slots[currentFrame];
                    selectedBuffer = mesh.buffer;
                    selectedIndexOffset = mesh.hullOffset;
                    selectedIndexType = VK_INDEX_TYPE_UINT32;
                    selectedIndexCount = mesh.hullIndices;
                }
                vkCmdBindVertexBuffers(commands, 0, 1, &selectedBuffer, &offset);
                vkCmdBindIndexBuffer(commands, selectedBuffer, selectedIndexOffset,
                                     selectedIndexType);
                const Push push{core::modelMatrix(entity.transform.position, entity.transform.scale,
                                                  entity.transform.rotation),
                                {1.f, .32f, .015f, 1.f},
                                {4.f / static_cast<float>(scissor.extent.width),
                                 4.f / static_cast<float>(scissor.extent.height), 1, 0},
                                {0, 0, 0, 0}};
                vkCmdPushConstants(commands, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                                   sizeof(push), &push);
                vkCmdDrawIndexed(commands, selectedIndexCount, 1, 0, 0, 0);
                ++count;
                break;
            }
            stats.drawCalls = count;
            return;
        }
        for (const auto &object : scene::arenaBoxes) {
            draw(material, meshBuffer, indexOffset, VK_INDEX_TYPE_UINT16, 36, object.position,
                 object.scale, object.tint, object.tiling);
        }
        for (std::size_t i = 0; i < scene::arenaTargets.size(); ++i) {
            draw(material, meshBuffer, indexOffset, VK_INDEX_TYPE_UINT16, 36,
                 scene::arenaTargets[i].position, scene::arenaTargets[i].scale, targetTints[i],
                 scene::arenaTargets[i].tiling);
        }
        stats.drawCalls =
            static_cast<std::uint32_t>(scene::arenaBoxes.size() + scene::arenaTargets.size());
    }

    void drawHud(VkCommandBuffer commands) {
        if (!hud.crosshair) {
            return;
        }
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, overlayPipeline);
        // The HUD follows the scene's constrained viewport so crosshair/ammo stay inside the
        // rendered game area; NDC (0,0) maps to the scissor centre.
        const auto scissor = presentScissor();
        const VkViewport viewport{static_cast<float>(scissor.offset.x),
                                  static_cast<float>(scissor.offset.y),
                                  static_cast<float>(scissor.extent.width),
                                  static_cast<float>(scissor.extent.height),
                                  0,
                                  1};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        const auto drawQuad = [&](float centerX, float centerY, float halfWidth, float halfHeight,
                                  const std::array<float, 4> &fill) {
            const OverlayPush quad{{centerX, centerY, halfWidth, halfHeight}, fill};
            vkCmdPushConstants(commands, overlayLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(quad),
                               &quad);
            vkCmdDraw(commands, 6, 1, 0, 0);
        };
        const auto drawGlyphs = [&](const std::string &text, float x, float y, float scale,
                                    const std::array<float, 4> &fill) {
            const float px = .007f * scale;
            const float ph = .012f * scale;
            for (const char character : text) {
                const auto bits = hudGlyph(character);
                for (int row = 0; row < 5; ++row)
                    for (int col = 0; col < 3; ++col)
                        if ((bits & (1u << ((4 - row) * 3 + (2 - col)))) != 0)
                            drawQuad(x + (col + .5f) * px, y + (row + .5f) * ph, px * .5f, ph * .5f,
                                     fill);
                x += px * 4;
            }
        };
        const bool hit = hud.hitMarkerSeconds > 0;
        const std::array<float, 4> color =
            hit ? std::array<float, 4>{1.f, .25f, .2f, 1}
                : (hud.outOfAmmo ? std::array<float, 4>{1.f, .65f, .15f, 1}
                                 : std::array<float, 4>{.9f, .95f, .9f, 1});
        const float thickness = hit ? .0075f : .0035f;
        const float length = hit ? .03f : .018f;
        const float gap = hit ? .0f : .008f;
        const std::array<OverlayPush, 4> bars{{
            {{-(gap + length * .5f), 0, length * .5f, thickness}, color},
            {{gap + length * .5f, 0, length * .5f, thickness}, color},
            {{0, gap + length * .5f, thickness, length * .5f}, color},
            {{0, -(gap + length * .5f), thickness, length * .5f}, color},
        }};
        for (const auto &bar : bars) {
            vkCmdPushConstants(commands, overlayLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(bar),
                               &bar);
            vkCmdDraw(commands, 6, 1, 0, 0);
        }
        if (hud.reloadProgress >= 0) {
            const float width = .14f;
            const std::array<OverlayPush, 2> progress{{
                {{0, -.06f, width * .5f, .008f}, {.12f, .12f, .12f, 1}},
                {{-width * .5f + width * .5f * hud.reloadProgress, -.06f,
                  width * .5f * hud.reloadProgress, .006f},
                 {.95f, .9f, .55f, 1}},
            }};
            for (const auto &bar : progress) {
                if (bar.rect[2] <= 0) {
                    continue;
                }
                vkCmdPushConstants(commands, overlayLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                                   sizeof(bar), &bar);
                vkCmdDraw(commands, 6, 1, 0, 0);
            }
        }
        const auto drawText = [&](const std::string &text, float x, float y,
                                  const std::array<float, 4> &fill) {
            drawGlyphs(text, x, y, 1.0f, fill);
        };
        const std::array<float, 4> label{.85f, .9f, .85f, 1};
        const std::array<float, 4> warning{1.f, .65f, .15f, 1};
        if (hud.magazine >= 0) {
            const auto ammo =
                std::to_string(hud.magazine) + "/" + std::to_string(std::max(hud.reserve, 0));
            drawText(ammo, .52f, -.9f, hud.outOfAmmo ? warning : label);
        }
        if (hud.targetHealth >= 0) {
            drawText(std::to_string(hud.targetHealth), -.92f, -.78f, label);
        }
        if (hud.playerHealth >= 0) {
            drawText(std::to_string(hud.playerHealth), -.92f, -.9f,
                     hud.playerHealth == 0 ? warning : label);
        }
    }

    void createFrames() {
        VkCommandPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = graphicsFamily;
        check(vkCreateCommandPool(device, &pool, nullptr, &commandPool), "create command pool");
        std::array<VkCommandBuffer, 2> commands{};
        VkCommandBufferAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocation.commandPool = commandPool;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = static_cast<std::uint32_t>(commands.size());
        check(vkAllocateCommandBuffers(device, &allocation, commands.data()),
              "allocate frame commands");
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkFenceCreateInfo fence{};
        fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (std::size_t i = 0; i < frames.size(); ++i) {
            frames[i].commands = commands[i];
            check(vkCreateSemaphore(device, &semaphore, nullptr, &frames[i].acquired),
                  "create acquisition semaphore");
            check(vkCreateFence(device, &fence, nullptr, &frames[i].fence), "create frame fence");
        }
        // GPU frame timing, when the graphics queue and device support timestamps.
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physicalDevice, &properties);
        std::uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &familyCount, families.data());
        if (graphicsFamily < familyCount && families[graphicsFamily].timestampValidBits >= 36 &&
            properties.limits.timestampPeriod > 0) {
            VkQueryPoolCreateInfo query{};
            query.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            query.queryType = VK_QUERY_TYPE_TIMESTAMP;
            query.queryCount = static_cast<std::uint32_t>(framesInFlight) * timestampsPerFrame;
            check(vkCreateQueryPool(device, &query, nullptr, &timestampPool),
                  "create GPU timestamp pool");
            timestampPeriodMilliseconds = properties.limits.timestampPeriod * 1e-6;
        }
    }

    void destroySwapchain() noexcept {
        for (const auto framebuffer : framebuffers) {
            if (framebuffer) {
                vkDestroyFramebuffer(device, framebuffer, nullptr);
            }
        }
        framebuffers.clear();
        for (const auto framebuffer : presentFramebuffers) {
            if (framebuffer)
                vkDestroyFramebuffer(device, framebuffer, nullptr);
        }
        presentFramebuffers.clear();
        if (compositePipeline)
            vkDestroyPipeline(device, compositePipeline, nullptr);
        compositePipeline = VK_NULL_HANDLE;
        if (localShadowPipeline)
            vkDestroyPipeline(device, localShadowPipeline, nullptr);
        localShadowPipeline = VK_NULL_HANDLE;
        if (skyPipeline)
            vkDestroyPipeline(device, skyPipeline, nullptr);
        skyPipeline = VK_NULL_HANDLE;
        if (compositePool)
            vkDestroyDescriptorPool(device, compositePool, nullptr);
        compositePool = VK_NULL_HANDLE;
        compositeSets.clear();
        for (const auto &target : sceneColors) {
            if (target.view)
                vkDestroyImageView(device, target.view, nullptr);
            if (target.image)
                vkDestroyImage(device, target.image, nullptr);
            if (target.memory)
                vkFreeMemory(device, target.memory, nullptr);
        }
        sceneColors.clear();
        if (presentRenderPass)
            vkDestroyRenderPass(device, presentRenderPass, nullptr);
        presentRenderPass = VK_NULL_HANDLE;
        if (pipeline) {
            vkDestroyPipeline(device, pipeline, nullptr);
        }
        pipeline = VK_NULL_HANDLE;
        if (selectionPipeline) {
            vkDestroyPipeline(device, selectionPipeline, nullptr);
            selectionPipeline = VK_NULL_HANDLE;
        }
        if (overlayPipeline) {
            vkDestroyPipeline(device, overlayPipeline, nullptr);
        }
        overlayPipeline = VK_NULL_HANDLE;
        if (uiPipeline) {
            vkDestroyPipeline(device, uiPipeline, nullptr);
        }
        uiPipeline = VK_NULL_HANDLE;
        if (uiLayout) {
            vkDestroyPipelineLayout(device, uiLayout, nullptr);
        }
        uiLayout = VK_NULL_HANDLE;
        for (const auto &depth : depths) {
            if (depth.view) {
                vkDestroyImageView(device, depth.view, nullptr);
            }
            if (depth.image) {
                vkDestroyImage(device, depth.image, nullptr);
            }
            if (depth.memory) {
                vkFreeMemory(device, depth.memory, nullptr);
            }
        }
        depths.clear();
        for (const auto view : views) {
            if (view) {
                vkDestroyImageView(device, view, nullptr);
            }
        }
        views.clear();
        for (const auto semaphore : presentationReady) {
            if (semaphore) {
                vkDestroySemaphore(device, semaphore, nullptr);
            }
        }
        presentationReady.clear();
        if (renderPass) {
            vkDestroyRenderPass(device, renderPass, nullptr);
        }
        renderPass = VK_NULL_HANDLE;
        if (swapchain) {
            vkDestroySwapchainKHR(device, swapchain, nullptr);
        }
        swapchain = VK_NULL_HANDLE;
        images.clear();
    }

    void createSceneColor(Depth &target) {
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = sceneFormat;
        image.extent = {renderExtent.width, renderExtent.height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &image, nullptr, &target.image), "create scene color image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, target.image, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, target.memory);
        check(vkBindImageMemory(device, target.image, target.memory, 0), "bind scene color memory");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = target.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = sceneFormat;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device, &view, nullptr, &target.view), "create scene color view");
    }

    void createPresentRenderPass(VkFormat format) {
        VkAttachmentDescription attachment{};
        attachment.format = format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        // The composite triangle overwrites every pixel.
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &reference;
        // Swapchain acquisition is waited at color-attachment output; order the layout
        // transition and writes after it.
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo pass{};
        pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        pass.attachmentCount = 1;
        pass.pAttachments = &attachment;
        pass.subpassCount = 1;
        pass.pSubpasses = &subpass;
        pass.dependencyCount = 1;
        pass.pDependencies = &dependency;
        check(vkCreateRenderPass(device, &pass, nullptr, &presentRenderPass),
              "create present render pass");
    }

    void createCompositeDescriptors(std::uint32_t count) {
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = count;
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &size;
        check(vkCreateDescriptorPool(device, &pool, nullptr, &compositePool),
              "create composite descriptor pool");
        compositeSets.assign(count, VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> layouts(count, uiSetLayout);
        VkDescriptorSetAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocation.descriptorPool = compositePool;
        allocation.descriptorSetCount = count;
        allocation.pSetLayouts = layouts.data();
        check(vkAllocateDescriptorSets(device, &allocation, compositeSets.data()),
              "allocate composite descriptor sets");
    }

    void writeCompositeDescriptor(std::uint32_t image) {
        const VkDescriptorImageInfo info{compositeSampler, sceneColors[image].view,
                                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = compositeSets[image];
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &info;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }

    // FIFO is the only mode Vulkan guarantees; with VSync off prefer tear-free MAILBOX, then
    // IMMEDIATE, and fall back to FIFO when the surface offers neither.
    VkPresentModeKHR choosePresentMode() {
        VkPresentModeKHR chosen = VK_PRESENT_MODE_FIFO_KHR;
        if (!vSyncEnabled) {
            std::uint32_t modeCount = 0;
            check(vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &modeCount,
                                                            nullptr),
                  "query present modes");
            std::vector<VkPresentModeKHR> modes(modeCount);
            check(vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &modeCount,
                                                            modes.data()),
                  "read present modes");
            const auto offered = [&](VkPresentModeKHR mode) {
                return std::find(modes.begin(), modes.end(), mode) != modes.end();
            };
            if (offered(VK_PRESENT_MODE_MAILBOX_KHR))
                chosen = VK_PRESENT_MODE_MAILBOX_KHR;
            else if (offered(VK_PRESENT_MODE_IMMEDIATE_KHR))
                chosen = VK_PRESENT_MODE_IMMEDIATE_KHR;
        }
        stats.presentMode = chosen == VK_PRESENT_MODE_MAILBOX_KHR     ? "mailbox"
                            : chosen == VK_PRESENT_MODE_IMMEDIATE_KHR ? "immediate"
                                                                      : "fifo";
        return chosen;
    }

    // t.MaxFPS pacing: sleeps (then spins the last stretch) until the frame interval since the
    // previous paced frame has elapsed. A frame that overran its slot resets the schedule rather
    // than racing to catch up.
    void limitFrameRate() {
        const auto now = std::chrono::steady_clock::now();
        if (!(maxFps > 0.0f)) {
            framePacing = now;
            return;
        }
        const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / static_cast<double>(maxFps)));
        auto target = framePacing + interval;
        if (target < now - interval)
            target = now; // far behind (first frame, a stall): restart the schedule
        if (now < target) {
            const auto remaining =
                std::chrono::duration_cast<std::chrono::nanoseconds>(target - now).count();
            // SDL_DelayPrecise sleeps most of the interval and spins the rest.
            SDL_DelayPrecise(static_cast<std::uint64_t>(remaining));
        }
        framePacing = std::max(target, std::chrono::steady_clock::now() - interval);
    }

    bool recreateSwapchain() {
        if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
            return false;
        }
        int width = 0;
        int height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &width, &height)) {
            throw std::runtime_error(std::string("renderer drawable-size query failed: ") +
                                     SDL_GetError());
        }
        if (width <= 0 || height <= 0) {
            return false;
        }
        VkSurfaceCapabilitiesKHR capabilities{};
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &capabilities),
              "query surface capabilities");
        extent = capabilities.currentExtent;
        if (extent.width == std::numeric_limits<std::uint32_t>::max()) {
            extent.width =
                std::clamp(static_cast<std::uint32_t>(width), capabilities.minImageExtent.width,
                           capabilities.maxImageExtent.width);
            extent.height =
                std::clamp(static_cast<std::uint32_t>(height), capabilities.minImageExtent.height,
                           capabilities.maxImageExtent.height);
        }
        if (extent.width == 0 || extent.height == 0) {
            return false;
        }
        if ((capabilities.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) == 0) {
            throw std::runtime_error("renderer surface does not support color attachments");
        }
        {
            // Resolution scale (r.ScreenPercentage): the scene renders at a scaled size and the
            // composite pass resamples it to the swapchain.
            VkPhysicalDeviceProperties deviceProperties{};
            vkGetPhysicalDeviceProperties(physicalDevice, &deviceProperties);
            const auto limit = deviceProperties.limits.maxImageDimension2D;
            const double scale = static_cast<double>(resolutionScalePercent) / 100.0;
            renderExtent = {
                std::clamp(static_cast<std::uint32_t>(std::lround(extent.width * scale)), 1u,
                           limit),
                std::clamp(static_cast<std::uint32_t>(std::lround(extent.height * scale)), 1u,
                           limit)};
            appliedResolutionScalePercent = resolutionScalePercent;
        }
        std::uint32_t count = 0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &count, nullptr),
              "query swapchain formats");
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &count, formats.data()),
              "read swapchain formats");
        if (formats.empty()) {
            throw std::runtime_error("renderer surface has no supported swapchain format");
        }
        auto format = formats.front();
        for (const auto candidate : formats) {
            if (candidate.format == VK_FORMAT_B8G8R8A8_SRGB &&
                candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                format = candidate;
                break;
            }
        }
        if (format.format == VK_FORMAT_UNDEFINED) {
            format.format = VK_FORMAT_B8G8R8A8_SRGB;
        }
        swapchainFormat = format.format;
        swapchainColorSpace = format.colorSpace;
        swapchainSrgb = format.format == VK_FORMAT_B8G8R8A8_SRGB ||
                        format.format == VK_FORMAT_R8G8B8A8_SRGB ||
                        format.format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
        {
            constexpr VkFormatFeatureFlags offscreen =
                VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
            const auto supports = [&](VkFormat candidate) {
                VkFormatProperties properties{};
                vkGetPhysicalDeviceFormatProperties(physicalDevice, candidate, &properties);
                return (properties.optimalTilingFeatures & offscreen) == offscreen;
            };
            const auto previous = sceneFormat;
            if (supports(VK_FORMAT_R16G16B16A16_SFLOAT))
                sceneFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
            else if (supports(format.format))
                sceneFormat = format.format;
            else
                throw std::runtime_error(
                    "renderer GPU cannot render, blend, sample and read back an offscreen scene "
                    "color format; update the graphics driver");
            if (sceneFormat != previous)
                log.info(std::string("subsystem=renderer event=scene-color-format format=") +
                         (sceneFormat == VK_FORMAT_R16G16B16A16_SFLOAT ? "rgba16f-hdr"
                                                                       : "swapchain-ldr"));
        }
        auto imageCount = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount != 0) {
            imageCount = std::min(imageCount, capabilities.maxImageCount);
        }
        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        constexpr std::array alphaModes{
            VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR};
        for (const auto mode : alphaModes) {
            if ((capabilities.supportedCompositeAlpha & mode) != 0) {
                alpha = mode;
                break;
            }
        }
        waitDeviceIdle("wait before swapchain recreation");
        destroySwapchain();
        const std::array families{graphicsFamily, presentFamily};
        VkSwapchainCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        info.surface = surface;
        info.minImageCount = imageCount;
        info.imageFormat = format.format;
        info.imageColorSpace = format.colorSpace;
        info.imageExtent = extent;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        info.imageSharingMode = graphicsFamily == presentFamily ? VK_SHARING_MODE_EXCLUSIVE
                                                                : VK_SHARING_MODE_CONCURRENT;
        if (graphicsFamily != presentFamily) {
            info.queueFamilyIndexCount = 2;
            info.pQueueFamilyIndices = families.data();
        }
        info.preTransform = capabilities.currentTransform;
        info.compositeAlpha = alpha;
        info.presentMode = choosePresentMode();
        info.clipped = VK_TRUE;
        check(vkCreateSwapchainKHR(device, &info, nullptr, &swapchain), "create swapchain");
        check(vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr),
              "query swapchain images");
        images.resize(count);
        check(vkGetSwapchainImagesKHR(device, swapchain, &count, images.data()),
              "read swapchain images");
        views.resize(count, VK_NULL_HANDLE);
        framebuffers.resize(count, VK_NULL_HANDLE);
        presentationReady.resize(count, VK_NULL_HANDLE);
        depths.resize(count);
        sceneColors.resize(count);
        presentFramebuffers.resize(count, VK_NULL_HANDLE);
        VkAttachmentDescription attachment{};
        attachment.format = sceneFormat;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        // The scene pass renders offscreen; the frame graph moves the image to shader-read for the
        // composite pass with an explicit barrier.
        attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentDescription depthAttachment{};
        depthAttachment.format = depthFormat;
        depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        const std::array attachments{attachment, depthAttachment};
        VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depthReference{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &reference;
        subpass.pDepthStencilAttachment = &depthReference;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                  VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependency.srcAccessMask =
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstAccessMask =
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo pass{};
        pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        pass.attachmentCount = 2;
        pass.pAttachments = attachments.data();
        pass.subpassCount = 1;
        pass.pSubpasses = &subpass;
        pass.dependencyCount = 1;
        pass.pDependencies = &dependency;
        check(vkCreateRenderPass(device, &pass, nullptr, &renderPass), "create clear render pass");
        createPresentRenderPass(format.format);
        createPipeline();
        createCompositeDescriptors(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            VkImageViewCreateInfo view{};
            view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = images[i];
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = format.format;
            view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            view.subresourceRange.levelCount = 1;
            view.subresourceRange.layerCount = 1;
            check(vkCreateImageView(device, &view, nullptr, &views[i]),
                  "create swapchain image view");
            VkFramebufferCreateInfo framebuffer{};
            createDepth(depths[i]);
            createSceneColor(sceneColors[i]);
            const std::array framebufferViews{sceneColors[i].view, depths[i].view};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = renderPass;
            framebuffer.attachmentCount = 2;
            framebuffer.pAttachments = framebufferViews.data();
            framebuffer.width = renderExtent.width;
            framebuffer.height = renderExtent.height;
            framebuffer.layers = 1;
            check(vkCreateFramebuffer(device, &framebuffer, nullptr, &framebuffers[i]),
                  "create clear framebuffer");
            VkFramebufferCreateInfo presentFramebuffer = framebuffer;
            presentFramebuffer.width = extent.width;
            presentFramebuffer.height = extent.height;
            presentFramebuffer.renderPass = presentRenderPass;
            presentFramebuffer.attachmentCount = 1;
            presentFramebuffer.pAttachments = &views[i];
            check(
                vkCreateFramebuffer(device, &presentFramebuffer, nullptr, &presentFramebuffers[i]),
                "create present framebuffer");
            writeCompositeDescriptor(i);
            VkSemaphoreCreateInfo semaphore{};
            semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            check(vkCreateSemaphore(device, &semaphore, nullptr, &presentationReady[i]),
                  "create presentation semaphore");
        }
        resizeRequested = false;
        ++stats.swapchainRecreations;
        log.info(
            "subsystem=renderer event=swapchain-created width=" + std::to_string(extent.width) +
            " height=" + std::to_string(extent.height) + " images=" + std::to_string(count) +
            " scene-width=" + std::to_string(renderExtent.width) +
            " scene-height=" + std::to_string(renderExtent.height));
        return true;
    }

    // Reads the GPU pass times a frame slot recorded the last time it was used.
    void readGpuTimestamps(std::size_t slot) {
        if (!timestampPool || !timestampsRecorded[slot])
            return;
        std::array<std::uint64_t, timestampsPerFrame> ticks{};
        const auto result = vkGetQueryPoolResults(
            device, timestampPool, static_cast<std::uint32_t>(slot) * timestampsPerFrame,
            timestampsPerFrame, sizeof(ticks), ticks.data(), sizeof(std::uint64_t),
            VK_QUERY_RESULT_64_BIT);
        timestampsRecorded[slot] = false;
        if (result != VK_SUCCESS)
            return;
        const auto milliseconds = [&](std::uint64_t from, std::uint64_t to) {
            return to > from ? static_cast<double>(to - from) * timestampPeriodMilliseconds : 0.0;
        };
        stats.gpuShadowMilliseconds = milliseconds(ticks[0], ticks[1]);
        stats.gpuSceneMilliseconds = milliseconds(ticks[1], ticks[2]);
        stats.gpuPresentMilliseconds = milliseconds(ticks[2], ticks[3]);
    }

    bool render() {
        if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
            resizeRequested = true;
            return false;
        }
        if ((resizeRequested || !swapchain) && !recreateSwapchain()) {
            return false;
        }
        // Detect/reload file revisions before recording commands. Replacing a GPU resource while a
        // frame command buffer refers to its old buffer/image would violate Vulkan lifetimes.
        prepareScenarioResources();
        ensureEnvironment();
        auto &frame = frames[currentFrame];
        constexpr std::uint64_t timeout = 5'000'000'000ULL;
        check(vkWaitForFences(device, 1, &frame.fence, VK_TRUE, timeout), "wait for frame fence");
        // This slot's last submission (and every earlier one) is complete: retire what it held
        // and refresh its CPU-skinned vertex copies before recording reuses them.
        completedFrames = std::max(completedFrames, slotSubmission[currentFrame]);
        readGpuTimestamps(currentFrame);
        releaseCompletedBuffers();
        uploadStaleAnimatedSlots(currentFrame);
        std::uint32_t image = 0;
        const auto acquired = vkAcquireNextImageKHR(device, swapchain, timeout, frame.acquired,
                                                    VK_NULL_HANDLE, &image);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
            resizeRequested = true;
            return false;
        }
        if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
            check(acquired, "acquire swapchain image");
        }
        applyShadowSettings();
        updateFrameLighting(currentFrame);
        stats.renderWidth = renderExtent.width;
        stats.renderHeight = renderExtent.height;
        stats.shadowDrawCalls = 0;
        stats.shadowPassMilliseconds = 0;
        check(vkResetCommandBuffer(frame.commands, 0), "reset frame commands");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(frame.commands, &begin), "begin frame commands");
        const std::uint32_t timestampBase =
            static_cast<std::uint32_t>(currentFrame) * timestampsPerFrame;
        if (timestampPool) {
            vkCmdResetQueryPool(frame.commands, timestampPool, timestampBase, timestampsPerFrame);
            // Written at an early-fragment-test stage, which the submission's acquire semaphore
            // wait covers, so the first interval excludes time spent waiting for the swapchain.
            vkCmdWriteTimestamp(frame.commands, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                                timestampPool, timestampBase);
        }
        std::array<VkClearValue, 2> clears{};
        clears[0].color = {{0.025f, 0.09f, 0.18f, 1.0f}};
        clears[1].depthStencil = {1, 0};
        VkRenderPassBeginInfo pass{};
        pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass = renderPass;
        pass.framebuffer = framebuffers.at(image);
        pass.renderArea.extent = renderExtent;
        pass.clearValueCount = 2;
        pass.pClearValues = clears.data();
        // The frame graph is the authoritative pass list, order and transition source. The scene
        // renders into the offscreen HDR color (its render pass realizes the attachment
        // transitions). The composite pass reads it - the compiled color-attachment -> shader-read
        // transition is recorded as an explicit barrier - and post-processes it into the
        // swapchain image. HUD and editor UI are written after composite into the same present
        // render pass, so post-processing never touches interface pixels.
        FrameGraph graph;
        const auto backbuffer = graph.createResource(
            {"backbuffer", true, ResourceState::Undefined, ResourceState::Present});
        const auto shadowMap = graph.createResource(
            {"sun-shadow", true,
             shadowInitialized ? ResourceState::DepthRead : ResourceState::Undefined,
             ResourceState::DepthRead});
        const auto localShadowMap = graph.createResource(
            {"local-shadows", true,
             localShadowInitialized ? ResourceState::DepthRead : ResourceState::Undefined,
             ResourceState::DepthRead});
        const auto sceneColor = graph.createResource({"scene-color"});
        const auto depthTarget = graph.createResource({"scene-depth"});
        bool scenePassOpen = false;
        bool presentPassOpen = false;
        bool pixelReadbackRecorded = false;
        graph.addPass(
            "sun-shadow", {{shadowMap, ResourceState::DepthAttachment, true}},
            [&](const CompiledFramePass &entry) {
                for (const auto &transition : entry.before)
                    if (transition.resource == shadowMap && transition.from != transition.to)
                        recordTransition(frame.commands, shadowDepth.image,
                                         VK_IMAGE_ASPECT_DEPTH_BIT, transition,
                                         static_cast<std::uint32_t>(sunShadowLayerViews.size()));
                drawSunShadowMaps(frame.commands);
            });
        graph.addPass(
            "local-shadows", {{localShadowMap, ResourceState::DepthAttachment, true}},
            [&](const CompiledFramePass &entry) {
                for (const auto &transition : entry.before)
                    if (transition.resource == localShadowMap && transition.from != transition.to)
                        recordTransition(frame.commands, localShadowDepth.image,
                                         VK_IMAGE_ASPECT_DEPTH_BIT, transition,
                                         static_cast<std::uint32_t>(localShadowLayerViews.size()));
                drawLocalShadowMaps(frame.commands);
                if (timestampPool)
                    vkCmdWriteTimestamp(frame.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                        timestampPool, timestampBase + 1);
            });
        graph.addPass(
            "scene",
            {{sceneColor, ResourceState::ColorAttachment, true},
             {depthTarget, ResourceState::DepthAttachment, true},
             {shadowMap, ResourceState::DepthRead, false},
             {localShadowMap, ResourceState::DepthRead, false}},
            [&](const CompiledFramePass &entry) {
                for (const auto &transition : entry.before) {
                    if (transition.resource == shadowMap && transition.from != transition.to)
                        recordTransition(frame.commands, shadowDepth.image,
                                         VK_IMAGE_ASPECT_DEPTH_BIT, transition,
                                         static_cast<std::uint32_t>(sunShadowLayerViews.size()));
                    if (transition.resource == localShadowMap && transition.from != transition.to)
                        recordTransition(frame.commands, localShadowDepth.image,
                                         VK_IMAGE_ASPECT_DEPTH_BIT, transition,
                                         static_cast<std::uint32_t>(localShadowLayerViews.size()));
                }
                vkCmdBeginRenderPass(frame.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
                scenePassOpen = true;
                drawSky(frame.commands);
                drawScene(frame.commands);
            });
        if (pixelReadbackRequested) {
            graph.addPass(
                "scene-pixel-readback", {{sceneColor, ResourceState::TransferSource, false}},
                [&](const CompiledFramePass &entry) {
                    if (scenePassOpen) {
                        vkCmdEndRenderPass(frame.commands);
                        scenePassOpen = false;
                    }
                    for (const auto &transition : entry.before)
                        if (transition.resource == sceneColor && transition.from != transition.to)
                            recordTransition(frame.commands, sceneColors.at(image).image,
                                             VK_IMAGE_ASPECT_COLOR_BIT, transition);
                    VkBufferImageCopy copy{};
                    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    copy.imageOffset = {
                        static_cast<std::int32_t>(std::min(
                            static_cast<std::uint32_t>(pixelReadbackX * renderExtent.width),
                            renderExtent.width - 1)),
                        static_cast<std::int32_t>(std::min(
                            static_cast<std::uint32_t>(pixelReadbackY * renderExtent.height),
                            renderExtent.height - 1)),
                        0};
                    copy.imageExtent = {1, 1, 1};
                    vkCmdCopyImageToBuffer(frame.commands, sceneColors.at(image).image,
                                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                           pixelReadbackBuffer, 1, &copy);
                    VkBufferMemoryBarrier hostRead{};
                    hostRead.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
                    hostRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    hostRead.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
                    hostRead.srcQueueFamilyIndex = hostRead.dstQueueFamilyIndex =
                        VK_QUEUE_FAMILY_IGNORED;
                    hostRead.buffer = pixelReadbackBuffer;
                    hostRead.offset = 0;
                    hostRead.size = 8;
                    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                         VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &hostRead, 0,
                                         nullptr);
                    pixelReadbackRecorded = true;
                },
                true);
        }
        graph.addPass(
            "composite",
            {{sceneColor, ResourceState::ShaderRead, false},
             {backbuffer, ResourceState::ColorAttachment, true}},
            [&](const CompiledFramePass &entry) {
                if (scenePassOpen) {
                    vkCmdEndRenderPass(frame.commands);
                    scenePassOpen = false;
                }
                for (const auto &transition : entry.before) {
                    // Backbuffer transitions are realized by the present render pass.
                    if (transition.resource == sceneColor && transition.from != transition.to)
                        recordTransition(frame.commands, sceneColors.at(image).image,
                                         VK_IMAGE_ASPECT_COLOR_BIT, transition);
                }
                if (timestampPool)
                    vkCmdWriteTimestamp(frame.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                        timestampPool, timestampBase + 2);
                recordComposite(frame.commands, image);
                presentPassOpen = true;
            });
        graph.addPass("hud", {{backbuffer, ResourceState::ColorAttachment, true}},
                      [&](const CompiledFramePass &) { drawHud(frame.commands); });
        const bool drawEditorUi = uiTexture.ready && !uiIndices.empty() && !uiVertices.empty();
        const bool drawGameUi =
            gameUiTexture.ready && !gameUiIndices.empty() && !gameUiVertices.empty();
        const bool drawUiPass = drawEditorUi || drawGameUi;
        if (drawUiPass)
            graph.addPass("editor-ui", {{backbuffer, ResourceState::ColorAttachment, true}},
                          [&](const CompiledFramePass &) { recordUi(frame); });
        const auto compiled = graph.execute();
        stats.framePasses = static_cast<std::uint32_t>(compiled.order.size());
        if (presentPassOpen)
            vkCmdEndRenderPass(frame.commands);
        if (scenePassOpen)
            throw std::logic_error("renderer frame graph left the scene render pass open");
        if (timestampPool)
            vkCmdWriteTimestamp(frame.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestampPool,
                                timestampBase + 3);
        check(vkEndCommandBuffer(frame.commands), "end frame commands");
        const auto recordedSlot = currentFrame;
        const bool presented = submitAndPresent(frame, image, acquired);
        timestampsRecorded[recordedSlot] = timestampPool != VK_NULL_HANDLE;
        if (pixelReadbackRecorded) {
            pixelReadbackRequested = false;
            pixelReadbackAvailable = true;
        }
        return presented;
    }

    void recordComposite(VkCommandBuffer commands, std::uint32_t image) {
        VkRenderPassBeginInfo present{};
        present.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        present.renderPass = presentRenderPass;
        present.framebuffer = presentFramebuffers.at(image);
        present.renderArea.extent = extent;
        vkCmdBeginRenderPass(commands, &present, VK_SUBPASS_CONTENTS_INLINE);
        const VkViewport fullViewport{
            0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
        const VkRect2D fullScissor{{0, 0}, extent};
        vkCmdSetViewport(commands, 0, 1, &fullViewport);
        vkCmdSetScissor(commands, 0, 1, &fullScissor);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, compositePipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeLayout, 0, 1,
                                &compositeSets.at(image), 0, nullptr);
        // Scalability limits scene grading; AA is independently gated by Project Settings and
        // sg.AntiAliasingQuality (ADR 0058).
        const auto effectivePost = applyQuality(post, quality);
        CompositePush push;
        push.exposure = effectivePost.exposure;
        push.contrast = effectivePost.contrast;
        push.saturation = effectivePost.saturation;
        push.vignette = effectivePost.vignette;
        push.inverseExtent = {1.0f / static_cast<float>(renderExtent.width),
                              1.0f / static_cast<float>(renderExtent.height)};
        push.outputInverseExtent = {1.0f / static_cast<float>(extent.width),
                                    1.0f / static_cast<float>(extent.height)};
        push.tonemapper = static_cast<std::int32_t>(effectivePost.tonemapper);
        push.fxaa = antiAliasingEnabled(antiAliasingMethod, quality) ? 1 : 0;
        push.outputIsSrgb = swapchainSrgb ? 1 : 0;
        vkCmdPushConstants(commands, compositeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push),
                           &push);
        vkCmdDraw(commands, 3, 1, 0, 0);
        // The present pass stays open for the HUD and editor UI passes; render() ends it.
    }

    void recordUi(Frame &frame) {
        // Game UI (ADR 0055) first, then the editor UI / debug overlay above it. Both share one
        // dynamic vertex and index buffer; the second batch is addressed with a vertex offset.
        const bool drawGame =
            gameUiTexture.ready && !gameUiIndices.empty() && !gameUiVertices.empty();
        const bool drawEditor = uiTexture.ready && !uiIndices.empty() && !uiVertices.empty();
        const auto gameVertexCount = drawGame ? gameUiVertices.size() : 0;
        const auto gameIndexCount = drawGame ? gameUiIndices.size() : 0;
        const auto editorVertexCount = drawEditor ? uiVertices.size() : 0;
        const auto editorIndexCount = drawEditor ? uiIndices.size() : 0;
        const VkDeviceSize vertexBytes = (gameVertexCount + editorVertexCount) * sizeof(UiVertex);
        const VkDeviceSize indexBytes = (gameIndexCount + editorIndexCount) * sizeof(std::uint32_t);
        ensureUiCapacity(frame, vertexBytes, indexBytes);
        void *vertexData = nullptr;
        check(vkMapMemory(device, frame.uiVertexMemory, 0, vertexBytes, 0, &vertexData),
              "map UI vertex buffer");
        auto *vertexOut = static_cast<UiVertex *>(vertexData);
        if (drawGame)
            std::memcpy(vertexOut, gameUiVertices.data(), gameVertexCount * sizeof(UiVertex));
        if (drawEditor)
            std::memcpy(vertexOut + gameVertexCount, uiVertices.data(),
                        editorVertexCount * sizeof(UiVertex));
        vkUnmapMemory(device, frame.uiVertexMemory);
        void *indexData = nullptr;
        check(vkMapMemory(device, frame.uiIndexMemory, 0, indexBytes, 0, &indexData),
              "map UI index buffer");
        auto *indexOut = static_cast<std::uint32_t *>(indexData);
        if (drawGame)
            std::memcpy(indexOut, gameUiIndices.data(), gameIndexCount * sizeof(std::uint32_t));
        if (drawEditor)
            std::memcpy(indexOut + gameIndexCount, uiIndices.data(),
                        editorIndexCount * sizeof(std::uint32_t));
        vkUnmapMemory(device, frame.uiIndexMemory);
        const VkViewport fullViewport{
            0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
        const VkRect2D fullScissor{{0, 0}, extent};
        vkCmdSetViewport(frame.commands, 0, 1, &fullViewport);
        vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(frame.commands, 0, 1, &frame.uiVertexBuffer, &offset);
        vkCmdBindIndexBuffer(frame.commands, frame.uiIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
        if (drawGame) {
            // The game UI stays inside the constrained viewport (the editor's Play viewport).
            const auto scissor = presentScissor();
            vkCmdSetScissor(frame.commands, 0, 1, &scissor);
            vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, uiLayout, 0, 1,
                                    &gameUiTexture.set, 0, nullptr);
            vkCmdDrawIndexed(frame.commands, static_cast<std::uint32_t>(gameIndexCount), 1, 0, 0,
                             0);
        }
        if (drawEditor) {
            vkCmdSetScissor(frame.commands, 0, 1, &fullScissor);
            vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, uiLayout, 0, 1,
                                    &uiTexture.set, 0, nullptr);
            vkCmdDrawIndexed(frame.commands, static_cast<std::uint32_t>(editorIndexCount), 1,
                             static_cast<std::uint32_t>(gameIndexCount),
                             static_cast<std::int32_t>(gameVertexCount), 0);
        }
    }

    bool submitAndPresent(Frame &frame, std::uint32_t image, VkResult acquired) {
        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                               VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &frame.acquired;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &frame.commands;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &presentationReady.at(image);
        // Reset only after successful acquisition/recording; out-of-date does not orphan a fence.
        check(vkResetFences(device, 1, &frame.fence), "reset frame fence");
        check(vkQueueSubmit(graphicsQueue, 1, &submit, frame.fence), "submit clear frame");
        slotSubmission[currentFrame] = ++submittedFrames;
        VkPresentInfoKHR present{};
        present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &presentationReady.at(image);
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain;
        present.pImageIndices = &image;
        const auto result = vkQueuePresentKHR(presentQueue, &present);
        currentFrame = (currentFrame + 1) % frames.size();
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR ||
            acquired == VK_SUBOPTIMAL_KHR) {
            resizeRequested = true;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR &&
            result != VK_ERROR_OUT_OF_DATE_KHR) {
            check(result, "present clear frame");
        }
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            return false;
        }
        ++stats.presentedFrames;
        return true;
    }

    void finish() {
        check(vkDeviceWaitIdle(device), "wait for renderer shutdown");
        if (errors.load() != 0) {
            throw std::runtime_error(
                "renderer Vulkan validation errors were reported; inspect validation logs");
        }
    }

    void cleanup() noexcept {
        if (device && vkDeviceWaitIdle) {
            const auto result = vkDeviceWaitIdle(device);
            if (result != VK_SUCCESS) {
                std::fputs("renderer GPU wait failed during cleanup\n", stderr);
            }
            uiViewports.reset();
            destroySwapchain();
            if (timestampPool)
                vkDestroyQueryPool(device, timestampPool, nullptr);
            for (const auto &frame : frames) {
                if (frame.acquired) {
                    vkDestroySemaphore(device, frame.acquired, nullptr);
                }
                if (frame.fence) {
                    vkDestroyFence(device, frame.fence, nullptr);
                }
                if (frame.uiVertexBuffer) {
                    vkDestroyBuffer(device, frame.uiVertexBuffer, nullptr);
                    vkFreeMemory(device, frame.uiVertexMemory, nullptr);
                }
                if (frame.uiIndexBuffer) {
                    vkDestroyBuffer(device, frame.uiIndexBuffer, nullptr);
                    vkFreeMemory(device, frame.uiIndexMemory, nullptr);
                }
            }
            if (commandPool) {
                vkDestroyCommandPool(device, commandPool, nullptr);
            }
            if (meshBuffer) {
                vkDestroyBuffer(device, meshBuffer, nullptr);
            }
            for (auto &[path, mesh] : importedMeshes) {
                (void)path;
                if (mesh.buffer)
                    vkDestroyBuffer(device, mesh.buffer, nullptr);
                if (mesh.memory)
                    vkFreeMemory(device, mesh.memory, nullptr);
            }
            importedMeshes.clear();
            for (auto &[reference, mesh] : builtinMeshes) {
                (void)reference;
                if (mesh.buffer)
                    vkDestroyBuffer(device, mesh.buffer, nullptr);
                if (mesh.memory)
                    vkFreeMemory(device, mesh.memory, nullptr);
            }
            builtinMeshes.clear();
            for (auto &[entity, animated] : animatedMeshes) {
                (void)entity;
                for (const auto &slot : animated.slots) {
                    if (slot.buffer)
                        vkDestroyBuffer(device, slot.buffer, nullptr);
                    if (slot.memory)
                        vkFreeMemory(device, slot.memory, nullptr);
                }
            }
            releaseAllRetiredBuffers();
            animatedMeshes.clear();
            importedMeshBytes = 0;
            if (meshMemory) {
                vkFreeMemory(device, meshMemory, nullptr);
            }
            if (pipelineLayout) {
                vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
            }
            destroyImage(environmentCube);
            destroyImage(brdfLut);
            if (environmentSampler)
                vkDestroySampler(device, environmentSampler, nullptr);
            environmentSampler = VK_NULL_HANDLE;
            if (lightingPool)
                vkDestroyDescriptorPool(device, lightingPool, nullptr);
            lightingPool = VK_NULL_HANDLE;
            for (std::size_t slot = 0; slot < framesInFlight; ++slot) {
                if (lightingBuffers[slot])
                    vkDestroyBuffer(device, lightingBuffers[slot], nullptr);
                if (lightingMemory[slot])
                    vkFreeMemory(device, lightingMemory[slot], nullptr);
            }
            for (std::size_t slot = 0; slot < framesInFlight; ++slot) {
                if (localLightBuffers[slot])
                    vkDestroyBuffer(device, localLightBuffers[slot], nullptr);
                if (localLightMemory[slot])
                    vkFreeMemory(device, localLightMemory[slot], nullptr);
                if (clusterBuffers[slot])
                    vkDestroyBuffer(device, clusterBuffers[slot], nullptr);
                if (clusterMemory[slot])
                    vkFreeMemory(device, clusterMemory[slot], nullptr);
            }
            destroyLocalShadowResources();
            if (localShadowSampler)
                vkDestroySampler(device, localShadowSampler, nullptr);
            if (localShadowLayout)
                vkDestroyPipelineLayout(device, localShadowLayout, nullptr);
            if (lightingLayout)
                vkDestroyDescriptorSetLayout(device, lightingLayout, nullptr);
            destroySunShadowTargets();
            if (shadowLoadRenderPass)
                vkDestroyRenderPass(device, shadowLoadRenderPass, nullptr);
            if (shadowRenderPass)
                vkDestroyRenderPass(device, shadowRenderPass, nullptr);
            if (shadowSampler)
                vkDestroySampler(device, shadowSampler, nullptr);
            if (pixelReadbackBuffer)
                vkDestroyBuffer(device, pixelReadbackBuffer, nullptr);
            if (pixelReadbackMemory)
                vkFreeMemory(device, pixelReadbackMemory, nullptr);
            if (overlayLayout) {
                vkDestroyPipelineLayout(device, overlayLayout, nullptr);
            }
            if (materialPool) {
                vkDestroyDescriptorPool(device, materialPool, nullptr);
            }
            if (materialLayout) {
                vkDestroyDescriptorSetLayout(device, materialLayout, nullptr);
            }
            for (const auto textureSampler : textureSamplers)
                if (textureSampler)
                    vkDestroySampler(device, textureSampler, nullptr);
            if (textureView) {
                vkDestroyImageView(device, textureView, nullptr);
            }
            if (texture) {
                vkDestroyImage(device, texture, nullptr);
            }
            if (textureMemory) {
                vkFreeMemory(device, textureMemory, nullptr);
            }
            for (auto &[path, image] : importedTextures) {
                (void)path;
                if (image.view)
                    vkDestroyImageView(device, image.view, nullptr);
                if (image.image)
                    vkDestroyImage(device, image.image, nullptr);
                if (image.memory)
                    vkFreeMemory(device, image.memory, nullptr);
            }
            importedTextures.clear();
            importedTextureBytes = 0;
            for (auto &[key, cached] : gpuMaterials) {
                (void)key;
                if (cached.buffer)
                    vkDestroyBuffer(device, cached.buffer, nullptr);
                if (cached.memory)
                    vkFreeMemory(device, cached.memory, nullptr);
            }
            gpuMaterials.clear();
            destroyImage(whiteColor);
            destroyImage(whiteData);
            destroyImage(flatNormal);
            if (vertexShader) {
                vkDestroyShaderModule(device, vertexShader, nullptr);
            }
            if (fragmentShader) {
                vkDestroyShaderModule(device, fragmentShader, nullptr);
            }
            if (localShadowVertex)
                vkDestroyShaderModule(device, localShadowVertex, nullptr);
            if (skyVertex)
                vkDestroyShaderModule(device, skyVertex, nullptr);
            if (skyFragment)
                vkDestroyShaderModule(device, skyFragment, nullptr);
            if (overlayVertex) {
                vkDestroyShaderModule(device, overlayVertex, nullptr);
            }
            if (overlayFragment) {
                vkDestroyShaderModule(device, overlayFragment, nullptr);
            }
            if (uiVertex) {
                vkDestroyShaderModule(device, uiVertex, nullptr);
            }
            if (uiFragment) {
                vkDestroyShaderModule(device, uiFragment, nullptr);
            }
            if (compositeLayout)
                vkDestroyPipelineLayout(device, compositeLayout, nullptr);
            if (compositeSampler)
                vkDestroySampler(device, compositeSampler, nullptr);
            if (compositeVertex)
                vkDestroyShaderModule(device, compositeVertex, nullptr);
            if (compositeFragment)
                vkDestroyShaderModule(device, compositeFragment, nullptr);
            if (uiPool) {
                vkDestroyDescriptorPool(device, uiPool, nullptr);
            }
            if (uiSetLayout) {
                vkDestroyDescriptorSetLayout(device, uiSetLayout, nullptr);
            }
            for (auto *atlas : {&uiTexture, &gameUiTexture}) {
                if (atlas->sampler)
                    vkDestroySampler(device, atlas->sampler, nullptr);
                if (atlas->view)
                    vkDestroyImageView(device, atlas->view, nullptr);
                if (atlas->image)
                    vkDestroyImage(device, atlas->image, nullptr);
                if (atlas->memory)
                    vkFreeMemory(device, atlas->memory, nullptr);
            }
        }
        if (device && vkDestroyDevice) {
            vkDestroyDevice(device, nullptr);
        }
        if (surface && vkDestroySurfaceKHR) {
            vkDestroySurfaceKHR(instance, surface, nullptr);
        }
        try {
            if (instance) {
                log.info("subsystem=renderer event=shutdown presented=" +
                         std::to_string(stats.presentedFrames) +
                         " validation-errors=" + std::to_string(errors.load()) +
                         " validation-warnings=" + std::to_string(warnings.load()));
            }
        } catch (...) {
            std::fputs("renderer shutdown logging failed\n", stderr);
        }
        if (messenger && destroyMessenger) {
            destroyMessenger(instance, messenger, nullptr);
        }
        if (instance && vkDestroyInstance) {
            vkDestroyInstance(instance, nullptr);
        }
    }
};

#undef FPS_INSTANCE_FUNCTIONS
#undef FPS_DEVICE_FUNCTIONS

Renderer::Renderer(platform::Window &window, core::Log &log, bool requireValidation)
    : impl(std::make_unique<Impl>(window, log)) {
    impl->initialize(requireValidation);
}

Renderer::~Renderer() = default;

bool Renderer::render() {
    const bool presented = impl->render();
    if (presented)
        impl->limitFrameRate();
    return presented;
}

void Renderer::requestResize() {
    impl->resizeRequested = true;
}

void Renderer::setVSync(bool enabled) {
    if (impl->vSyncEnabled == enabled)
        return;
    impl->vSyncEnabled = enabled;
    impl->resizeRequested = true;
}

bool Renderer::vSync() const {
    return impl->vSyncEnabled;
}

void Renderer::setCamera(const core::Camera &camera) {
    core::cameraMatrix(camera, 1);
    impl->camera = camera;
}

void Renderer::setTargetTints(std::span<const std::array<float, 4>> tints) {
    if (tints.empty()) {
        return;
    }
    if (tints.size() != impl->targetTints.size()) {
        throw std::invalid_argument("target tint count must match the arena's target count");
    }
    for (std::size_t i = 0; i < tints.size(); ++i) {
        impl->targetTints[i] = tints[i];
    }
}

void Renderer::setHud(const HudState &hud) {
    impl->hud = hud;
}

void Renderer::setAssetRoot(const std::filesystem::path &assetRoot) {
    const auto canonical = std::filesystem::canonical(assetRoot);
    if (!std::filesystem::is_directory(canonical))
        throw std::runtime_error("renderer asset root must be an existing directory");
    if (canonical == impl->assetRoot)
        return;
    impl->clearImportedResources();
    impl->resourceManager.setProjectRoot(canonical);
    impl->assetRoot = canonical;
}

resources::ResourceManager &Renderer::resourceManager() {
    return impl->resourceManager;
}

void Renderer::setUiTexture(std::uint32_t width, std::uint32_t height,
                            std::span<const std::uint8_t> rgba) {
    impl->uploadUiTexture(impl->uiTexture, width, height, rgba);
}

void Renderer::setGameUiTexture(std::uint32_t width, std::uint32_t height,
                                std::span<const std::uint8_t> rgba) {
    impl->uploadUiTexture(impl->gameUiTexture, width, height, rgba);
}

void Renderer::drawGameUi(std::span<const UiVertex> vertices,
                          std::span<const std::uint32_t> indices) {
    impl->gameUiVertices.assign(vertices.begin(), vertices.end());
    impl->gameUiIndices.assign(indices.begin(), indices.end());
}

void Renderer::drawUi(std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices) {
    impl->uiVertices.assign(vertices.begin(), vertices.end());
    impl->uiIndices.assign(indices.begin(), indices.end());
}

void Renderer::setMaterialPreview(const std::string &path,
                                  const std::optional<scene::MaterialAsset> &material) {
    if (!material) {
        impl->materialPreviews.erase(path);
        impl->projectMaterials.erase(path); // re-read the file next frame
        return;
    }
    const auto errors = scene::validate(*material);
    if (!errors.empty())
        throw std::invalid_argument("material preview is invalid: " + errors.front());
    impl->materialPreviews.insert_or_assign(path, *material);
}

void Renderer::setScenario(std::span<const scene::Entity> entities) {
    std::vector<std::pair<resources::ResourceId, resources::ResourceId>> dependencies;
    for (const auto &entity : entities) {
        if (!entity.meshAsset.empty() && !scene::isBuiltinMeshReference(entity.meshAsset) &&
            !entity.textureAsset.empty())
            dependencies.emplace_back(
                impl->resourceManager.identify(resources::ResourceKind::Mesh, entity.meshAsset),
                impl->resourceManager.identify(resources::ResourceKind::Image,
                                               entity.textureAsset));
    }
    impl->resourceManager.replaceDependencies(dependencies);
    impl->scenario.assign(entities.begin(), entities.end());
    impl->removeMissingAnimatedMeshes(entities);
    impl->useScenario = !impl->scenario.empty();
}

void Renderer::setAnimatedMesh(std::uint64_t entity, const std::string &asset,
                               std::span<const resources::MeshVertex> vertices) {
    impl->setAnimatedMesh(entity, asset, vertices);
}

void Renderer::setSelectedEntity(std::uint64_t id) {
    impl->selectedEntities.clear();
    if (id != 0)
        impl->selectedEntities.insert(id);
}

void Renderer::setSelectedEntities(std::span<const std::uint64_t> ids) {
    impl->selectedEntities.clear();
    for (const auto id : ids)
        if (id != 0)
            impl->selectedEntities.insert(id);
}

void Renderer::setQuality(const ResolvedQuality &quality) {
    if (const char *field = qualityError(quality))
        throw std::invalid_argument(std::string("quality ") + field + " is out of range");
    if (quality.maxTextureSize != impl->quality.maxTextureSize)
        impl->lastResourceRevisionCheck = {}; // re-upload imported bitmaps next frame
    // A new anisotropy level rebuilds the material sets with its sampler next frame.
    impl->quality = quality;
}

ResolvedQuality Renderer::quality() const {
    return impl->quality;
}

void Renderer::setResolutionScale(float percent) {
    if (!std::isfinite(percent) || percent < 25.0f || percent > 200.0f)
        throw std::invalid_argument("resolution scale must be within 25..200 percent");
    impl->resolutionScalePercent = percent;
    if (percent != impl->appliedResolutionScalePercent)
        impl->resizeRequested = true;
}

float Renderer::resolutionScale() const {
    return impl->resolutionScalePercent;
}

void Renderer::setMaxFps(float framesPerSecond) {
    if (!std::isfinite(framesPerSecond) || framesPerSecond < 0.0f)
        throw std::invalid_argument("frame rate limit must be 0 (unlimited) or positive");
    impl->maxFps = framesPerSecond;
}

float Renderer::maxFps() const {
    return impl->maxFps;
}

void Renderer::setViewportRect(std::uint32_t x, std::uint32_t y, std::uint32_t width,
                               std::uint32_t height) {
    if (width == 0 || height == 0) {
        impl->viewportConstrained = false;
        return;
    }
    impl->viewportRect = {{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)},
                          {width, height}};
    impl->viewportConstrained = true;
}

void Renderer::setPostProcess(const PostProcessSettings &settings) {
    validatePostProcess(settings);
    impl->post = settings;
}

PostProcessSettings Renderer::postProcess() const {
    return impl->post;
}

void Renderer::setAntiAliasingMethod(AntiAliasingMethod method) {
    if (method != AntiAliasingMethod::Off && method != AntiAliasingMethod::Fxaa)
        throw std::invalid_argument("anti-aliasing method is not implemented");
    impl->antiAliasingMethod = method;
}

AntiAliasingMethod Renderer::antiAliasingMethod() const {
    return impl->antiAliasingMethod;
}

void Renderer::setWorldLighting(const scene::WorldLighting &settings) {
    scene::WorldSettings world;
    world.lighting = settings;
    scene::validateWorldSettings(world);
    impl->worldLighting = settings;
}

void Renderer::setShadowSettings(const ShadowSettings &settings) {
    if (settings.maxShadowedLights > 32 || settings.resolution < 64 || settings.resolution > 4096 ||
        settings.layers > 96)
        throw std::invalid_argument(
            "shadow settings must be 0..32 lights, 64..4096 texels and 0..96 layers");
    impl->shadowSettings = settings;
}

ShadowSettings Renderer::shadowSettings() const {
    return impl->shadowSettings;
}

void Renderer::requestScenePixelReadback(float normalizedX, float normalizedY) {
    impl->requestPixelReadback(normalizedX, normalizedY);
}

std::array<float, 4> Renderer::readScenePixel() {
    return impl->readPixel();
}

RendererStats Renderer::statistics() const {
    auto stats = impl->stats;
    stats.hdrSceneColor = impl->sceneFormat == VK_FORMAT_R16G16B16A16_SFLOAT;
    stats.validationErrors = impl->errors.load();
    stats.validationWarnings = impl->warnings.load();
    if (impl->uiViewports) {
        const auto &counters = impl->uiViewports->counters();
        stats.uiViewports = counters.viewports;
        stats.uiViewportFrames = counters.presentedFrames;
        stats.uiViewportSwapchainRecreations = counters.swapchainRecreations;
        stats.uiViewportDeviceIdleWaits = counters.deviceIdleWaits;
    }
    return stats;
}

void Renderer::finish() {
    impl->finish();
}

Renderer::UiViewportId Renderer::createUiViewport(std::uint32_t platformWindow) {
    auto *native = platform::detail::WindowAccess::sdlWindow(impl->platformWindow, platformWindow);
    if (!native || platformWindow == 0)
        throw std::invalid_argument("UI viewport requires a secondary platform window");
    if (!impl->uiViewports) {
        if (impl->swapchainFormat == VK_FORMAT_UNDEFINED)
            throw std::runtime_error("renderer UI viewports need an initialized swapchain");
        detail::UiViewportDevice device;
        device.getInstanceProcAddr = impl->getInstanceProcAddr;
        device.instance = impl->instance;
        device.physicalDevice = impl->physicalDevice;
        device.device = impl->device;
        device.graphicsFamily = impl->graphicsFamily;
        device.presentFamily = impl->presentFamily;
        device.graphicsQueue = impl->graphicsQueue;
        device.presentQueue = impl->presentQueue;
        device.commandPool = impl->commandPool;
        device.format = impl->swapchainFormat;
        device.colorSpace = impl->swapchainColorSpace;
        auto *self = impl.get();
        device.memoryType = [self](std::uint32_t bits, VkMemoryPropertyFlags flags) {
            return self->memoryType(bits, flags);
        };
        impl->uiViewports = std::make_unique<detail::UiViewports>(device);
    }
    return impl->uiViewports->create(native);
}

void Renderer::destroyUiViewport(UiViewportId viewport) {
    if (impl->uiViewports)
        impl->uiViewports->destroy(viewport);
}

bool Renderer::renderUiViewport(UiViewportId viewport, std::span<const UiVertex> vertices,
                                std::span<const std::uint32_t> indices) {
    if (!impl->uiViewports)
        throw std::invalid_argument("unknown UI viewport");
    detail::UiViewportShared shared;
    shared.pipeline = impl->uiPipeline;
    shared.layout = impl->uiLayout;
    shared.atlas = impl->uiTexture.set;
    shared.atlasReady = impl->uiTexture.ready;
    shared.format = impl->swapchainFormat;
    return impl->uiViewports->render(viewport, shared, vertices, indices);
}

} // namespace fps::renderer
