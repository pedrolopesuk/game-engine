#pragma once

// Renderer-private: UI-only swapchains for secondary OS windows (ADR 0060). Each viewport owns
// a surface, a swapchain, framebuffers and two frame slots; it draws one batch of UI geometry
// (an ImGui platform viewport) with the main renderer's UI pipeline and font atlas. Vulkan and
// SDL types stay inside the renderer; the public surface is Renderer::createUiViewport & co.

#include "engine/renderer/renderer.hpp"

#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

struct SDL_Window;

namespace fps::renderer::detail {

struct UiViewportDevice {
    PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    std::uint32_t graphicsFamily = 0;
    std::uint32_t presentFamily = 0;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    VkQueue presentQueue = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    // Format/color space of the main swapchain; secondary swapchains must match so the main UI
    // pipeline stays render-pass compatible.
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    std::function<std::uint32_t(std::uint32_t, VkMemoryPropertyFlags)> memoryType;
};

// The main renderer's current UI pipeline objects; they are recreated with its swapchain so the
// handles are passed on every render call instead of being cached.
struct UiViewportShared {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkDescriptorSet atlas = VK_NULL_HANDLE;
    bool atlasReady = false;
    VkFormat format = VK_FORMAT_UNDEFINED;
};

struct UiViewportCounters {
    std::uint32_t viewports = 0;
    std::uint64_t presentedFrames = 0;
    std::uint64_t swapchainRecreations = 0;
    std::uint64_t deviceIdleWaits = 0;
};

class UiViewports {
  public:
    explicit UiViewports(const UiViewportDevice &device);
    ~UiViewports();
    UiViewports(const UiViewports &) = delete;
    UiViewports &operator=(const UiViewports &) = delete;

    std::uint32_t create(SDL_Window *window);
    void destroy(std::uint32_t id);
    bool contains(std::uint32_t id) const;
    // Draws and presents one batch. False when the window is minimized/zero-sized or the
    // swapchain was out of date (it is rebuilt on the next call); hard failures throw.
    bool render(std::uint32_t id, const UiViewportShared &shared,
                std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices);
    const UiViewportCounters &counters() const {
        return counters_;
    }

  private:
    static constexpr std::size_t slotCount = 2;
    struct Slot {
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
        VkBuffer indexBuffer = VK_NULL_HANDLE;
        VkDeviceMemory indexMemory = VK_NULL_HANDLE;
        VkDeviceSize vertexCapacity = 0;
        VkDeviceSize indexCapacity = 0;
    };
    struct Viewport {
        SDL_Window *window = nullptr;
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        VkExtent2D extent{};
        bool outOfDate = true;
        std::vector<VkImage> images;
        std::vector<VkImageView> views;
        std::vector<VkFramebuffer> framebuffers;
        std::vector<VkSemaphore> presentationReady;
        std::array<Slot, slotCount> slots{};
        std::size_t current = 0;
    };

    struct Functions;
    void destroySwapchain(Viewport &viewport) noexcept;
    void destroyViewport(Viewport &viewport) noexcept;
    bool recreateSwapchain(Viewport &viewport);
    void ensureCapacity(Slot &slot, VkDeviceSize vertexBytes, VkDeviceSize indexBytes);
    void createRenderPass();

    UiViewportDevice d_;
    std::unique_ptr<Functions> f_;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    std::unordered_map<std::uint32_t, Viewport> viewports_;
    std::uint32_t nextId_ = 1;
    UiViewportCounters counters_;
};

} // namespace fps::renderer::detail
