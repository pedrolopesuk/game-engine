#include "engine/audio/audio-module.hpp"
#include "engine/modules/module-registry.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
} // namespace

int main() {
    try {
        fps::modules::ModuleRegistry registry;
        registry.registerModule({.id = "resources"});
        registry.registerModule(fps::audio::moduleDescriptor());
        registry.validate();
        require(registry.hasAssetType("audio/wav") &&
                    registry.hasEditorTool("audio.asset-inspector") &&
                    registry.hasRuntimeFeature("audio.playback"),
                "audio module must register its real resource, editor and runtime contributions");

        bool duplicateModule = false;
        try {
            registry.registerModule({.id = "audio"});
        } catch (const std::invalid_argument &error) {
            duplicateModule =
                std::string(error.what()).find("duplicate module id 'audio'") != std::string::npos;
        }
        require(duplicateModule, "duplicate module ids must have an actionable diagnostic");

        fps::modules::ModuleRegistry missingDependency;
        missingDependency.registerModule(fps::audio::moduleDescriptor());
        bool missingRejected = false;
        try {
            missingDependency.validate();
        } catch (const std::invalid_argument &error) {
            missingRejected =
                std::string(error.what()).find("requires missing module 'resources'") !=
                std::string::npos;
        }
        require(missingRejected, "missing module dependencies must be diagnosed");

        fps::modules::ModuleRegistry duplicateContribution;
        duplicateContribution.registerModule({.id = "one", .assetTypes = {"audio/wav"}});
        duplicateContribution.registerModule({.id = "two", .assetTypes = {"audio/wav"}});
        bool contributionRejected = false;
        try {
            duplicateContribution.validate();
        } catch (const std::invalid_argument &error) {
            contributionRejected =
                std::string(error.what()).find("duplicate asset type") != std::string::npos;
        }
        require(contributionRejected, "duplicate contributions must be diagnosed");
        std::cout << "Static module registration and diagnostics passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
