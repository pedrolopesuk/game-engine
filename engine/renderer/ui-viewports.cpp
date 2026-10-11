#include "engine/renderer/ui-viewports.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fps::renderer::detail {
namespace {

void check(VkResult result, std::string_view operation) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error("renderer UI viewport " + std::string(operation) +
                                 " failed (VkResult=" + std::to_string(result) +
                                 "); check graphics driver/validation logs");
    }
}

#define FPS_UIVP_INSTANCE_FUNCTIONS(X)                                                             \
    X(vkGetPhysicalDeviceSurfaceSupportKHR)                                                        \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)                                                   \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR)                                                        \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)                                                   \
    X(vkDestroySurfaceKHR)                                                                         \
    X(vkGetDeviceProcAddr)

#define FPS_UIVP_DEVICE_FUNCTIONS(X)                                                               \
    X(vkDeviceWaitIdle)                                                                            \
    X(vkCreateSwapchainKHR)                                                                        \
    X(vkDestroySwapchainKHR)                                                                       \
    X(vkGetSwapchainImagesKHR)                                                                     \
    X(vkAcquireNextImageKHR)                                                                       \
    X(vkQueuePresentKHR)                                                                           \
    X(vkQueueSubmit)                                                                               \
    X(vkCreateImageView)                                                                           \
    X(vkDestroyImageView)                                                                          \
    X(vkCreateRenderPass)                                                                          \
    X(vkDestroyRenderPass)                                                                         \
    X(vkCreateFramebuffer)                                                                         \
    X(vkDestroyFramebuffer)                                                                        \
    X(vkCreateSemaphore)                                                                           \
    X(vkDestroySemaphore)                                                                          \
    X(vkCreateFence)                                                                               \
    X(vkDestroyFence)                                                                              \
    X(vkWaitForFences)                                                                             \
    X(vkResetFences)                                                                               \
    X(vkAllocateCommandBuffers)                                                                    \
    X(vkFreeCommandBuffers)                                                                        \
    X(vkResetCommandBuffer)                                                                        \
    X(vkBeginCommandBuffer)                                                                        \
    X(vkEndCommandBuffer)                                                                          \
    X(vkCmdBeginRenderPass)                                                                        \
    X(vkCmdEndRenderPass)                                                                          \
    X(vkCmdBindPipeline)                                                                           \
    X(vkCmdSetViewport)                                                                            \
    X(vkCmdSetScissor)                                                                             \
    X(vkCmdBindVertexBuffers)                                                                      \
    X(vkCmdBindIndexBuffer)                                                                        \
    X(vkCmdBindDescriptorSets)                                                                     \
    X(vkCmdDrawIndexed)                                                                            \
    X(vkCreateBuffer)                                                                              \
    X(vkDestroyBuffer)                                                                             \
    X(vkGetBufferMemoryRequirements)                                                               \
    X(vkAllocateMemory)                                                                            \
    X(vkFreeMemory)                                                                                \
    X(vkBindBufferMemory)                                                                          \
    X(vkMapMemory)                                                                                 \
    X(vkUnmapMemory)

template <typename Function>
Function load(PFN_vkGetInstanceProcAddr address, VkInstance instance, const char *name) {
    const auto function = reinterpret_cast<Function>(address(instance, name));
    if (!function)
        throw std::runtime_error(std::string("renderer missing Vulkan entry point: ") + name);
    return function;
}

} // namespace

struct UiViewports::Functions {
#define FPS_UIVP_DECLARE(name) PFN_##name name = nullptr;
    FPS_UIVP_INSTANCE_FUNCTIONS(FPS_UIVP_DECLARE)
    FPS_UIVP_DEVICE_FUNCTIONS(FPS_UIVP_DECLARE)
#undef FPS_UIVP_DECLARE
};

UiViewports::UiViewports(const UiViewportDevice &device)
    : d_(device), f_(std::make_unique<Functions>()) {
#define FPS_UIVP_LOAD_INSTANCE(name)                                                               \
    f_->name = load<PFN_##name>(d_.getInstanceProcAddr, d_.instance, #name);
    FPS_UIVP_INSTANCE_FUNCTIONS(FPS_UIVP_LOAD_INSTANCE)
#undef FPS_UIVP_LOAD_INSTANCE
#define FPS_UIVP_LOAD_DEVICE(name)                                                                 \
    f_->name = reinterpret_cast<PFN_##name>(f_->vkGetDeviceProcAddr(d_.device, #name));            \
    if (!f_->name)                                                                                 \
        throw std::runtime_error("renderer missing Vulkan entry point: " #name);
    FPS_UIVP_DEVICE_FUNCTIONS(FPS_UIVP_LOAD_DEVICE)
#undef FPS_UIVP_LOAD_DEVICE
    createRenderPass();
}

UiViewports::~UiViewports() {
    if (d_.device && f_->vkDeviceWaitIdle)
        f_->vkDeviceWaitIdle(d_.device);
    for (auto &[id, viewport] : viewports_) {
        (void)id;
        destroyViewport(viewport);
    }
    viewports_.clear();
    if (renderPass_)
        f_->vkDestroyRenderPass(d_.device, renderPass_, nullptr);
}

void UiViewports::createRenderPass() {
    VkAttachmentDescription attachment{};
    attachment.format = d_.format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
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
    check(f_->vkCreateRenderPass(d_.device, &pass, nullptr, &renderPass_), "create render pass");
}

std::uint32_t UiViewports::create(SDL_Window *window) {
    if (!window)
        throw std::invalid_argument("UI viewport requires a platform window");
    Viewport viewport;
    viewport.window = window;
    if (!SDL_Vulkan_CreateSurface(window, d_.instance, nullptr, &viewport.surface)) {
        throw std::runtime_error(std::string("renderer UI viewport surface creation failed: ") +
                                 SDL_GetError());
    }
    try {
        VkBool32 supported = VK_FALSE;
        check(f_->vkGetPhysicalDeviceSurfaceSupportKHR(d_.physicalDevice, d_.presentFamily,
                                                       viewport.surface, &supported),
              "query surface support");
        if (!supported) {
            throw std::runtime_error(
                "renderer UI viewport surface is not presentable by the renderer's queue family");
        }
        std::uint32_t count = 0;
        check(f_->vkGetPhysicalDeviceSurfaceFormatsKHR(d_.physicalDevice, viewport.surface, &count,
                                                       nullptr),
              "query surface formats");
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(f_->vkGetPhysicalDeviceSurfaceFormatsKHR(d_.physicalDevice, viewport.surface, &count,
                                                       formats.data()),
              "read surface formats");
        const bool matches = std::any_of(formats.begin(), formats.end(), [&](const auto &format) {
            return format.format == d_.format && format.colorSpace == d_.colorSpace;
        });
        if (!matches) {
            throw std::runtime_error(
                "renderer UI viewport surface does not offer the main swapchain format");
        }
        VkCommandBufferAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocation.commandPool = d_.commandPool;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = 1;
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkFenceCreateInfo fence{};
        fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (auto &slot : viewport.slots) {
            check(f_->vkAllocateCommandBuffers(d_.device, &allocation, &slot.commands),
                  "allocate commands");
            check(f_->vkCreateSemaphore(d_.device, &semaphore, nullptr, &slot.acquired),
                  "create acquisition semaphore");
            check(f_->vkCreateFence(d_.device, &fence, nullptr, &slot.fence), "create fence");
        }
        const auto id = nextId_++;
        viewports_.emplace(id, std::move(viewport));
        counters_.viewports = static_cast<std::uint32_t>(viewports_.size());
        return id;
    } catch (...) {
        destroyViewport(viewport);
        throw;
    }
}

void UiViewports::destroy(std::uint32_t id) {
    const auto found = viewports_.find(id);
    if (found == viewports_.end())
        return;
    // Not a per-frame path: closing an editor window waits for the GPU once so no submitted
    // frame still reads the viewport's images or buffers.
    f_->vkDeviceWaitIdle(d_.device);
    ++counters_.deviceIdleWaits;
    destroyViewport(found->second);
    viewports_.erase(found);
    counters_.viewports = static_cast<std::uint32_t>(viewports_.size());
}

bool UiViewports::contains(std::uint32_t id) const {
    return viewports_.contains(id);
}

void UiViewports::destroySwapchain(Viewport &viewport) noexcept {
    for (auto framebuffer : viewport.framebuffers)
        if (framebuffer)
            f_->vkDestroyFramebuffer(d_.device, framebuffer, nullptr);
    viewport.framebuffers.clear();
    for (auto view : viewport.views)
        if (view)
            f_->vkDestroyImageView(d_.device, view, nullptr);
    viewport.views.clear();
    for (auto semaphore : viewport.presentationReady)
        if (semaphore)
            f_->vkDestroySemaphore(d_.device, semaphore, nullptr);
    viewport.presentationReady.clear();
    viewport.images.clear();
    if (viewport.swapchain)
        f_->vkDestroySwapchainKHR(d_.device, viewport.swapchain, nullptr);
    viewport.swapchain = VK_NULL_HANDLE;
}

// Callers guarantee the GPU is idle for this viewport (destroy/destructor wait first).
void UiViewports::destroyViewport(Viewport &viewport) noexcept {
    destroySwapchain(viewport);
    for (auto &slot : viewport.slots) {
        if (slot.vertexBuffer)
            f_->vkDestroyBuffer(d_.device, slot.vertexBuffer, nullptr);
        if (slot.vertexMemory)
            f_->vkFreeMemory(d_.device, slot.vertexMemory, nullptr);
        if (slot.indexBuffer)
            f_->vkDestroyBuffer(d_.device, slot.indexBuffer, nullptr);
        if (slot.indexMemory)
            f_->vkFreeMemory(d_.device, slot.indexMemory, nullptr);
        if (slot.commands)
            f_->vkFreeCommandBuffers(d_.device, d_.commandPool, 1, &slot.commands);
        if (slot.acquired)
            f_->vkDestroySemaphore(d_.device, slot.acquired, nullptr);
        if (slot.fence)
            f_->vkDestroyFence(d_.device, slot.fence, nullptr);
        slot = {};
    }
    if (viewport.surface)
        f_->vkDestroySurfaceKHR(d_.instance, viewport.surface, nullptr);
    viewport.surface = VK_NULL_HANDLE;
}

bool UiViewports::recreateSwapchain(Viewport &viewport) {
    int pixelWidth = 0, pixelHeight = 0;
    SDL_GetWindowSizeInPixels(viewport.window, &pixelWidth, &pixelHeight);
    if (pixelWidth <= 0 || pixelHeight <= 0 ||
        (SDL_GetWindowFlags(viewport.window) & SDL_WINDOW_MINIMIZED) != 0)
        return false;
    VkSurfaceCapabilitiesKHR capabilities{};
    check(f_->vkGetPhysicalDeviceSurfaceCapabilitiesKHR(d_.physicalDevice, viewport.surface,
                                                        &capabilities),
          "query surface capabilities");
    VkExtent2D extent = capabilities.currentExtent;
    if (extent.width == std::numeric_limits<std::uint32_t>::max()) {
        extent.width =
            std::clamp(static_cast<std::uint32_t>(pixelWidth), capabilities.minImageExtent.width,
                       capabilities.maxImageExtent.width);
        extent.height =
            std::clamp(static_cast<std::uint32_t>(pixelHeight), capabilities.minImageExtent.height,
                       capabilities.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0)
        return false;
    // Resizing is a rare editor event: wait for the GPU, then rebuild. Steady-state frames never
    // reach this path.
    check(f_->vkDeviceWaitIdle(d_.device), "wait before swapchain recreation");
    ++counters_.deviceIdleWaits;
    destroySwapchain(viewport);

    std::uint32_t modeCount = 0;
    check(f_->vkGetPhysicalDeviceSurfacePresentModesKHR(d_.physicalDevice, viewport.surface,
                                                        &modeCount, nullptr),
          "query present modes");
    std::vector<VkPresentModeKHR> modes(modeCount);
    check(f_->vkGetPhysicalDeviceSurfacePresentModesKHR(d_.physicalDevice, viewport.surface,
                                                        &modeCount, modes.data()),
          "read present modes");
    // Mailbox keeps a secondary window from pacing the main frame to its own vsync.
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end())
        presentMode = VK_PRESENT_MODE_MAILBOX_KHR;

    std::uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount != 0)
        imageCount = std::min(imageCount, capabilities.maxImageCount);
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    for (const auto mode :
         {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
          VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}) {
        if ((capabilities.supportedCompositeAlpha & mode) != 0) {
            alpha = mode;
            break;
        }
    }
    const std::array families{d_.graphicsFamily, d_.presentFamily};
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = viewport.surface;
    info.minImageCount = imageCount;
    info.imageFormat = d_.format;
    info.imageColorSpace = d_.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = d_.graphicsFamily == d_.presentFamily ? VK_SHARING_MODE_EXCLUSIVE
                                                                  : VK_SHARING_MODE_CONCURRENT;
    if (d_.graphicsFamily != d_.presentFamily) {
        info.queueFamilyIndexCount = 2;
        info.pQueueFamilyIndices = families.data();
    }
    info.preTransform = capabilities.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = presentMode;
    info.clipped = VK_TRUE;
    check(f_->vkCreateSwapchainKHR(d_.device, &info, nullptr, &viewport.swapchain),
          "create swapchain");
    std::uint32_t count = 0;
    check(f_->vkGetSwapchainImagesKHR(d_.device, viewport.swapchain, &count, nullptr),
          "query swapchain images");
    viewport.images.resize(count);
    check(
        f_->vkGetSwapchainImagesKHR(d_.device, viewport.swapchain, &count, viewport.images.data()),
        "read swapchain images");
    viewport.views.assign(count, VK_NULL_HANDLE);
    viewport.framebuffers.assign(count, VK_NULL_HANDLE);
    viewport.presentationReady.assign(count, VK_NULL_HANDLE);
    for (std::uint32_t i = 0; i < count; ++i) {
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = viewport.images[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = d_.format;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        check(f_->vkCreateImageView(d_.device, &view, nullptr, &viewport.views[i]),
              "create image view");
        VkFramebufferCreateInfo framebuffer{};
        framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer.renderPass = renderPass_;
        framebuffer.attachmentCount = 1;
        framebuffer.pAttachments = &viewport.views[i];
        framebuffer.width = extent.width;
        framebuffer.height = extent.height;
        framebuffer.layers = 1;
        check(f_->vkCreateFramebuffer(d_.device, &framebuffer, nullptr, &viewport.framebuffers[i]),
              "create framebuffer");
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        check(f_->vkCreateSemaphore(d_.device, &semaphore, nullptr, &viewport.presentationReady[i]),
              "create presentation semaphore");
    }
    viewport.extent = extent;
    viewport.outOfDate = false;
    ++counters_.swapchainRecreations;
    return true;
}

void UiViewports::ensureCapacity(Slot &slot, VkDeviceSize vertexBytes, VkDeviceSize indexBytes) {
    if (slot.vertexCapacity >= vertexBytes && slot.indexCapacity >= indexBytes)
        return;
    // The slot's fence was waited by the caller, so the GPU no longer reads these buffers.
    const auto make = [&](VkDeviceSize needed, VkDeviceSize &capacity, VkBufferUsageFlags usage,
                          VkBuffer &buffer, VkDeviceMemory &memory) {
        if (capacity >= needed)
            return;
        if (buffer)
            f_->vkDestroyBuffer(d_.device, buffer, nullptr);
        if (memory)
            f_->vkFreeMemory(d_.device, memory, nullptr);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        capacity = 0;
        // Grows in 64 KiB steps to amortize reallocation; steady-state frames never allocate.
        constexpr VkDeviceSize grow = 64 * 1024;
        const VkDeviceSize size = std::max<VkDeviceSize>((needed + grow - 1) / grow * grow, grow);
        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = size;
        bufferInfo.usage = usage;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(f_->vkCreateBuffer(d_.device, &bufferInfo, nullptr, &buffer), "create buffer");
        VkMemoryRequirements requirements{};
        f_->vkGetBufferMemoryRequirements(d_.device, buffer, &requirements);
        VkMemoryAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex =
            d_.memoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                           VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(f_->vkAllocateMemory(d_.device, &allocation, nullptr, &memory), "allocate buffer");
        check(f_->vkBindBufferMemory(d_.device, buffer, memory, 0), "bind buffer");
        capacity = size;
    };
    make(vertexBytes, slot.vertexCapacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, slot.vertexBuffer,
         slot.vertexMemory);
    make(indexBytes, slot.indexCapacity, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, slot.indexBuffer,
         slot.indexMemory);
}

bool UiViewports::render(std::uint32_t id, const UiViewportShared &shared,
                         std::span<const UiVertex> vertices,
                         std::span<const std::uint32_t> indices) {
    const auto found = viewports_.find(id);
    if (found == viewports_.end())
        throw std::invalid_argument("unknown UI viewport");
    Viewport &viewport = found->second;
    if (shared.format != d_.format || !shared.pipeline)
        return false;
    if ((SDL_GetWindowFlags(viewport.window) & SDL_WINDOW_MINIMIZED) != 0)
        return false;
    if (viewport.swapchain && !viewport.outOfDate) {
        // Detect a resize before acquiring: the surface extent changed under the swapchain.
        VkSurfaceCapabilitiesKHR capabilities{};
        check(f_->vkGetPhysicalDeviceSurfaceCapabilitiesKHR(d_.physicalDevice, viewport.surface,
                                                            &capabilities),
              "query surface capabilities");
        if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max() &&
            (capabilities.currentExtent.width != viewport.extent.width ||
             capabilities.currentExtent.height != viewport.extent.height))
            viewport.outOfDate = true;
    }
    if ((!viewport.swapchain || viewport.outOfDate) && !recreateSwapchain(viewport))
        return false;

    Slot &slot = viewport.slots[viewport.current];
    constexpr std::uint64_t timeout = 5'000'000'000ULL;
    check(f_->vkWaitForFences(d_.device, 1, &slot.fence, VK_TRUE, timeout), "wait for fence");
    std::uint32_t image = 0;
    const auto acquired = f_->vkAcquireNextImageKHR(d_.device, viewport.swapchain, timeout,
                                                    slot.acquired, VK_NULL_HANDLE, &image);
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        viewport.outOfDate = true;
        return false;
    }
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR)
        check(acquired, "acquire swapchain image");

    const bool draw = shared.atlasReady && !vertices.empty() && !indices.empty();
    const VkDeviceSize vertexBytes = vertices.size() * sizeof(UiVertex);
    const VkDeviceSize indexBytes = indices.size() * sizeof(std::uint32_t);
    if (draw) {
        ensureCapacity(slot, vertexBytes, indexBytes);
        void *mapped = nullptr;
        check(f_->vkMapMemory(d_.device, slot.vertexMemory, 0, vertexBytes, 0, &mapped),
              "map vertex buffer");
        std::memcpy(mapped, vertices.data(), static_cast<std::size_t>(vertexBytes));
        f_->vkUnmapMemory(d_.device, slot.vertexMemory);
        check(f_->vkMapMemory(d_.device, slot.indexMemory, 0, indexBytes, 0, &mapped),
              "map index buffer");
        std::memcpy(mapped, indices.data(), static_cast<std::size_t>(indexBytes));
        f_->vkUnmapMemory(d_.device, slot.indexMemory);
    }

    check(f_->vkResetCommandBuffer(slot.commands, 0), "reset commands");
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(f_->vkBeginCommandBuffer(slot.commands, &begin), "begin commands");
    VkClearValue clear{};
    clear.color = {{0.012f, 0.012f, 0.014f, 1.f}};
    VkRenderPassBeginInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = renderPass_;
    pass.framebuffer = viewport.framebuffers[image];
    pass.renderArea = {{0, 0}, viewport.extent};
    pass.clearValueCount = 1;
    pass.pClearValues = &clear;
    f_->vkCmdBeginRenderPass(slot.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    if (draw) {
        f_->vkCmdBindPipeline(slot.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, shared.pipeline);
        const VkViewport area{0,
                              0,
                              static_cast<float>(viewport.extent.width),
                              static_cast<float>(viewport.extent.height),
                              0,
                              1};
        const VkRect2D scissor{{0, 0}, viewport.extent};
        f_->vkCmdSetViewport(slot.commands, 0, 1, &area);
        f_->vkCmdSetScissor(slot.commands, 0, 1, &scissor);
        const VkDeviceSize offset = 0;
        f_->vkCmdBindVertexBuffers(slot.commands, 0, 1, &slot.vertexBuffer, &offset);
        f_->vkCmdBindIndexBuffer(slot.commands, slot.indexBuffer, 0, VK_INDEX_TYPE_UINT32);
        f_->vkCmdBindDescriptorSets(slot.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, shared.layout,
                                    0, 1, &shared.atlas, 0, nullptr);
        f_->vkCmdDrawIndexed(slot.commands, static_cast<std::uint32_t>(indices.size()), 1, 0, 0, 0);
    }
    f_->vkCmdEndRenderPass(slot.commands);
    check(f_->vkEndCommandBuffer(slot.commands), "end commands");

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &slot.acquired;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &slot.commands;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &viewport.presentationReady[image];
    check(f_->vkResetFences(d_.device, 1, &slot.fence), "reset fence");
    check(f_->vkQueueSubmit(d_.graphicsQueue, 1, &submit, slot.fence), "submit");
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &viewport.presentationReady[image];
    present.swapchainCount = 1;
    present.pSwapchains = &viewport.swapchain;
    present.pImageIndices = &image;
    const auto result = f_->vkQueuePresentKHR(d_.presentQueue, &present);
    viewport.current = (viewport.current + 1) % slotCount;
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR ||
        acquired == VK_SUBOPTIMAL_KHR)
        viewport.outOfDate = true;
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR && result != VK_ERROR_OUT_OF_DATE_KHR)
        check(result, "present");
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
        return false;
    ++counters_.presentedFrames;
    return true;
}

#undef FPS_UIVP_INSTANCE_FUNCTIONS
#undef FPS_UIVP_DEVICE_FUNCTIONS

} // namespace fps::renderer::detail
