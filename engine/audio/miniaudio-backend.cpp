#include "engine/audio/audio-backend.hpp"

#include <miniaudio.h>

#include <memory>

namespace fps::audio::detail {

class MiniaudioBackend final : public AudioBackend {
  public:
    bool start(void *callbackUserData, MixCallback callback, std::string &diagnostic) override {
        if (deviceReady) {
            diagnostic = "audio device is already initialized";
            return false;
        }
        auto config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = 2;
        config.sampleRate = 48000;
        config.dataCallback = [](ma_device *device, void *output, const void *, ma_uint32 frames) {
            auto *self = static_cast<MiniaudioBackend *>(device->pUserData);
            if (self && self->mix)
                self->mix(self->userData, static_cast<float *>(output), frames);
        };
        config.pUserData = this;
        mix = callback;
        this->userData = callbackUserData;
        const auto initialized = ma_device_init(nullptr, &config, &device);
        if (initialized != MA_SUCCESS) {
            diagnostic = "miniaudio could not initialize a playback device (result " +
                         std::to_string(static_cast<int>(initialized)) +
                         "); connect/enable an audio device or disable audio";
            mix = nullptr;
            this->userData = nullptr;
            return false;
        }
        deviceReady = true;
        const auto started = ma_device_start(&device);
        if (started != MA_SUCCESS) {
            diagnostic = "miniaudio could not start the playback device (result " +
                         std::to_string(static_cast<int>(started)) + ")";
            stop();
            return false;
        }
        return true;
    }

    void stop() noexcept override {
        if (deviceReady) {
            (void)ma_device_stop(&device);
            ma_device_uninit(&device);
            deviceReady = false;
        }
        mix = nullptr;
        userData = nullptr;
    }

    ~MiniaudioBackend() override {
        stop();
    }

  private:
    ma_device device{};
    bool deviceReady = false;
    MixCallback mix = nullptr;
    void *userData = nullptr;
};

std::unique_ptr<AudioBackend> createAudioBackend() {
    return std::make_unique<MiniaudioBackend>();
}

} // namespace fps::audio::detail
