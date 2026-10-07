#include "engine/audio/audio-module.hpp"

namespace fps::audio {

modules::ModuleDescriptor moduleDescriptor() {
    return {.id = "audio",
            .domain = modules::ModuleDomain::Runtime,
            .dependencies = {"resources"},
            .assetTypes = {"audio/wav"},
            .editorTools = {"audio.asset-inspector"},
            .runtimeFeatures = {"audio.playback"}};
}

} // namespace fps::audio
