#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace fps::audio::detail {

class AudioBackend {
  public:
    using MixCallback = void (*)(void *userData, float *stereoOutput,
                                 std::uint32_t frames) noexcept;
    virtual ~AudioBackend() = default;
    virtual bool start(void *userData, MixCallback callback, std::string &diagnostic) = 0;
    virtual void stop() noexcept = 0;
};

std::unique_ptr<AudioBackend> createAudioBackend();

} // namespace fps::audio::detail
