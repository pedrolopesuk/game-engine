#include "engine/renderer/renderer.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/log.hpp"
#include "engine/platform/window-native.hpp"
#include "engine/platform/window.hpp"
#include "engine/resources/image.hpp"
#include "engine/scene/arena.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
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
    X(vkCmdPipelineBarrier)                                                                        \
    X(vkCmdCopyBufferToImage)                                                                      \
    X(vkCreateSampler)                                                                             \
    X(vkDestroySampler)                                                                            \
    X(vkCreateDescriptorSetLayout)                                                                 \
    X(vkDestroyDescriptorSetLayout)                                                                \
    X(vkCreateDescriptorPool)                                                                      \
    X(vkDestroyDescriptorPool)                                                                     \
    X(vkAllocateDescriptorSets)                                                                    \
    X(vkUpdateDescriptorSets)                                                                      \
    X(vkCmdBindDescriptorSets)

} // namespace

struct Renderer::Impl {
    SDL_Window *window;
    core::Log &log;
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
    VkShaderModule vertexShader = VK_NULL_HANDLE;
    VkShaderModule fragmentShader = VK_NULL_HANDLE;
    VkBuffer meshBuffer = VK_NULL_HANDLE;
    VkDeviceMemory meshMemory = VK_NULL_HANDLE;
    VkDeviceSize indexOffset = 0;
    VkImage texture = VK_NULL_HANDLE;
    VkDeviceMemory textureMemory = VK_NULL_HANDLE;
    VkImageView textureView = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout materialLayout = VK_NULL_HANDLE;
    VkDescriptorPool materialPool = VK_NULL_HANDLE;
    VkDescriptorSet material = VK_NULL_HANDLE;
    // Owned during initialization too, so a failed upload unwinds after device completion.
    VkBuffer uploadBuffer = VK_NULL_HANDLE;
    VkDeviceMemory uploadMemory = VK_NULL_HANDLE;
    VkFence uploadFence = VK_NULL_HANDLE;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    struct Depth {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    std::vector<Depth> depths;
    core::Camera camera;
    struct Vertex {
        core::Vec3 position;
        core::Vec3 normal;
        std::array<float, 2> uv;
    };
    struct Push {
        core::Mat4 mvp;
        std::array<float, 4> tint;
        std::array<float, 4> uvScale;
    };
    static_assert(sizeof(Vertex) == 32 && sizeof(Push) == 96);
    VkExtent2D extent{};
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
    };
    std::array<Frame, 2> frames{};
    std::size_t currentFrame = 0;
    bool resizeRequested = true;

#define FPS_DECLARE(name) PFN_##name name = nullptr;
    FPS_INSTANCE_FUNCTIONS(FPS_DECLARE)
    FPS_DEVICE_FUNCTIONS(FPS_DECLARE)
#undef FPS_DECLARE

    Impl(platform::Window &owner, core::Log &log)
        : window(platform::detail::WindowAccess::sdlWindow(owner)), log(log) {}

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
        stats.validationEnabled = hasLayer && hasDebug;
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
        if (!stats.validationEnabled) {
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

    void releaseUpload() noexcept {
        if (uploadFence) {
            vkDestroyFence(device, uploadFence, nullptr);
        }
        if (uploadBuffer) {
            vkDestroyBuffer(device, uploadBuffer, nullptr);
        }
        if (uploadMemory) {
            vkFreeMemory(device, uploadMemory, nullptr);
        }
        uploadFence = VK_NULL_HANDLE;
        uploadBuffer = VK_NULL_HANDLE;
        uploadMemory = VK_NULL_HANDLE;
    }

    void createTexture() {
        const auto pixels =
            resources::loadBitmap(platform::executableDirectory() / "assets", "checker.bmp");
        constexpr auto format = VK_FORMAT_R8G8B8A8_SRGB;
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
        constexpr VkFormatFeatureFlags required =
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if ((properties.optimalTilingFeatures & required) != required) {
            throw std::runtime_error(
                "renderer GPU does not support sampled RGBA8 sRGB texture uploads");
        }
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = pixels.pixels.size();
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(device, &buffer, nullptr, &uploadBuffer),
              "create texture staging buffer");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, uploadBuffer, &requirements);
        allocate(requirements,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                 uploadMemory);
        check(vkBindBufferMemory(device, uploadBuffer, uploadMemory, 0),
              "bind texture staging memory");
        void *mapped = nullptr;
        check(vkMapMemory(device, uploadMemory, 0, VK_WHOLE_SIZE, 0, &mapped),
              "map texture staging memory");
        std::memcpy(mapped, pixels.pixels.data(), pixels.pixels.size());
        vkUnmapMemory(device, uploadMemory);
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = format;
        image.extent = {pixels.width, pixels.height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device, &image, nullptr, &texture), "create texture image");
        vkGetImageMemoryRequirements(device, texture, &requirements);
        allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, textureMemory);
        check(vkBindImageMemory(device, texture, textureMemory, 0), "bind texture memory");

        const auto commands = frames[0].commands;
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(commands, &begin), "begin texture upload");
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = image.extent;
        vkCmdCopyBufferToImage(commands, uploadBuffer, texture,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        check(vkEndCommandBuffer(commands), "end texture upload");
        VkFenceCreateInfo fence{};
        fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        check(vkCreateFence(device, &fence, nullptr, &uploadFence), "create texture upload fence");
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commands;
        check(vkQueueSubmit(graphicsQueue, 1, &submit, uploadFence), "submit texture upload");
        check(vkWaitForFences(device, 1, &uploadFence, VK_TRUE, 5'000'000'000ULL),
              "wait for texture upload");
        releaseUpload();

        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = texture;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device, &view, nullptr, &textureView), "create texture view");
        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.magFilter = sampling.minFilter = VK_FILTER_NEAREST;
        sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW =
            VK_SAMPLER_ADDRESS_MODE_REPEAT;
        check(vkCreateSampler(device, &sampling, nullptr, &sampler),
              "create repeating texture sampler");
        const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                   VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount = 1;
        layout.pBindings = &binding;
        check(vkCreateDescriptorSetLayout(device, &layout, nullptr, &materialLayout),
              "create material layout");
        const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = 1;
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &poolSize;
        check(vkCreateDescriptorPool(device, &pool, nullptr, &materialPool),
              "create material pool");
        VkDescriptorSetAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocation.descriptorPool = materialPool;
        allocation.descriptorSetCount = 1;
        allocation.pSetLayouts = &materialLayout;
        check(vkAllocateDescriptorSets(device, &allocation, &material), "allocate shared material");
        const VkDescriptorImageInfo sampled{sampler, textureView,
                                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = material;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &sampled;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        ++stats.textureUploads;
        log.info("subsystem=renderer event=texture-uploaded asset=checker.bmp width=" +
                 std::to_string(pixels.width) + " height=" + std::to_string(pixels.height) +
                 " bytes=" + std::to_string(pixels.pixels.size()) + " materials=1");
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
        loadShader("scene.vert.spv", vertexShader);
        loadShader("scene.frag.spv", fragmentShader);
        createTexture();
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Push)};
        VkPipelineLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &range;
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &materialLayout;
        check(vkCreatePipelineLayout(device, &layout, nullptr, &pipelineLayout),
              "create scene pipeline layout");
        for (const auto format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
            if ((properties.optimalTilingFeatures &
                 VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) {
                depthFormat = format;
                break;
            }
        }
        if (depthFormat == VK_FORMAT_UNDEFINED) {
            throw std::runtime_error("renderer has no supported depth attachment format");
        }
        log.info("subsystem=renderer event=mesh-uploaded vertices=24 indices=36");
    }

    void createDepth(Depth &depth) {
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = depthFormat;
        image.extent = {extent.width, extent.height, 1};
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
    }

    void drawScene(VkCommandBuffer commands) {
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                &material, 0, nullptr);
        const VkViewport viewport{
            0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
        const VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &meshBuffer, &offset);
        vkCmdBindIndexBuffer(commands, meshBuffer, indexOffset, VK_INDEX_TYPE_UINT16);
        // Near orange cube precedes a farther blue cube; depth must win over draw order.
        const auto &objects = scene::arenaBoxes;
        const auto viewProjection = core::cameraMatrix(
            camera, static_cast<float>(extent.width) / static_cast<float>(extent.height));
        for (std::size_t i = 0; i < objects.size(); ++i) {
            const auto &object = objects[i];
            const float tiling = object.tiling;
            const Push push{
                core::multiply(viewProjection, core::modelMatrix(object.position, object.scale)),
                object.tint,
                {tiling, tiling, 0, 0}};
            vkCmdPushConstants(commands, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                               sizeof(push), &push);
            vkCmdDrawIndexed(commands, 36, 1, 0, 0, 0);
        }
        stats.drawCalls = static_cast<std::uint32_t>(objects.size());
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
    }

    void destroySwapchain() noexcept {
        for (const auto framebuffer : framebuffers) {
            if (framebuffer) {
                vkDestroyFramebuffer(device, framebuffer, nullptr);
            }
        }
        framebuffers.clear();
        if (pipeline) {
            vkDestroyPipeline(device, pipeline, nullptr);
        }
        pipeline = VK_NULL_HANDLE;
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
        check(vkDeviceWaitIdle(device), "wait before swapchain recreation");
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
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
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
        VkAttachmentDescription attachment{};
        attachment.format = format.format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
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
        createPipeline();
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
            const std::array framebufferViews{views[i], depths[i].view};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = renderPass;
            framebuffer.attachmentCount = 2;
            framebuffer.pAttachments = framebufferViews.data();
            framebuffer.width = extent.width;
            framebuffer.height = extent.height;
            framebuffer.layers = 1;
            check(vkCreateFramebuffer(device, &framebuffer, nullptr, &framebuffers[i]),
                  "create clear framebuffer");
            VkSemaphoreCreateInfo semaphore{};
            semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            check(vkCreateSemaphore(device, &semaphore, nullptr, &presentationReady[i]),
                  "create presentation semaphore");
        }
        resizeRequested = false;
        ++stats.swapchainRecreations;
        log.info(
            "subsystem=renderer event=swapchain-created width=" + std::to_string(extent.width) +
            " height=" + std::to_string(extent.height) + " images=" + std::to_string(count));
        return true;
    }

    bool render() {
        if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
            resizeRequested = true;
            return false;
        }
        if ((resizeRequested || !swapchain) && !recreateSwapchain()) {
            return false;
        }
        auto &frame = frames[currentFrame];
        constexpr std::uint64_t timeout = 5'000'000'000ULL;
        check(vkWaitForFences(device, 1, &frame.fence, VK_TRUE, timeout), "wait for frame fence");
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
        check(vkResetCommandBuffer(frame.commands, 0), "reset frame commands");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(frame.commands, &begin), "begin frame commands");
        std::array<VkClearValue, 2> clears{};
        clears[0].color = {{0.025f, 0.09f, 0.18f, 1.0f}};
        clears[1].depthStencil = {1, 0};
        VkRenderPassBeginInfo pass{};
        pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass = renderPass;
        pass.framebuffer = framebuffers.at(image);
        pass.renderArea.extent = extent;
        pass.clearValueCount = 2;
        pass.pClearValues = clears.data();
        vkCmdBeginRenderPass(frame.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
        drawScene(frame.commands);
        vkCmdEndRenderPass(frame.commands);
        check(vkEndCommandBuffer(frame.commands), "end frame commands");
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
            destroySwapchain();
            for (const auto &frame : frames) {
                if (frame.acquired) {
                    vkDestroySemaphore(device, frame.acquired, nullptr);
                }
                if (frame.fence) {
                    vkDestroyFence(device, frame.fence, nullptr);
                }
            }
            if (commandPool) {
                vkDestroyCommandPool(device, commandPool, nullptr);
            }
            if (meshBuffer) {
                vkDestroyBuffer(device, meshBuffer, nullptr);
            }
            if (meshMemory) {
                vkFreeMemory(device, meshMemory, nullptr);
            }
            if (pipelineLayout) {
                vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
            }
            if (materialPool) {
                vkDestroyDescriptorPool(device, materialPool, nullptr);
            }
            if (materialLayout) {
                vkDestroyDescriptorSetLayout(device, materialLayout, nullptr);
            }
            if (sampler) {
                vkDestroySampler(device, sampler, nullptr);
            }
            if (textureView) {
                vkDestroyImageView(device, textureView, nullptr);
            }
            if (texture) {
                vkDestroyImage(device, texture, nullptr);
            }
            if (textureMemory) {
                vkFreeMemory(device, textureMemory, nullptr);
            }
            releaseUpload();
            if (vertexShader) {
                vkDestroyShaderModule(device, vertexShader, nullptr);
            }
            if (fragmentShader) {
                vkDestroyShaderModule(device, fragmentShader, nullptr);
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
    return impl->render();
}

void Renderer::requestResize() {
    impl->resizeRequested = true;
}

void Renderer::setCamera(const core::Camera &camera) {
    core::cameraMatrix(camera, 1);
    impl->camera = camera;
}

RendererStats Renderer::statistics() const {
    auto stats = impl->stats;
    stats.validationErrors = impl->errors.load();
    stats.validationWarnings = impl->warnings.load();
    return stats;
}

void Renderer::finish() {
    impl->finish();
}

} // namespace fps::renderer
