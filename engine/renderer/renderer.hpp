#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace fps::core {
class Log;
struct Camera;
} // namespace fps::core
namespace fps::platform {
class Window;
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
};

// Single main-thread Vulkan backend. Window and log must outlive this owner. Constructor
// failures unwind all initialized GPU resources; destruction waits for in-flight GPU work.
// No Vulkan/SDL types enter this public API. Owns primitive mesh/shader/depth/material resources.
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
    void setCamera(const core::Camera &camera);
    RendererStats statistics() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::renderer
