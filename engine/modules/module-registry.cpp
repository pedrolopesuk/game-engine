#include "engine/modules/module-registry.hpp"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

namespace fps::modules {
namespace {

bool hasValue(const std::vector<ModuleDescriptor> &modules, std::string_view value,
              const std::vector<std::string> ModuleDescriptor::*member) noexcept {
    return std::any_of(modules.begin(), modules.end(), [&](const ModuleDescriptor &module) {
        const auto &values = module.*member;
        return std::find(values.begin(), values.end(), value) != values.end();
    });
}

} // namespace

void ModuleRegistry::registerModule(ModuleDescriptor descriptor) {
    if (descriptor.id.empty())
        throw std::invalid_argument("module id must not be empty");
    if (std::any_of(registered.begin(), registered.end(),
                    [&](const auto &existing) { return existing.id == descriptor.id; }))
        throw std::invalid_argument("duplicate module id '" + descriptor.id + "'");
    registered.push_back(std::move(descriptor));
}

void ModuleRegistry::validate() const {
    std::unordered_set<std::string> moduleIds;
    std::unordered_set<std::string> assetTypes;
    std::unordered_set<std::string> editorTools;
    std::unordered_set<std::string> runtimeFeatures;
    for (const auto &module : registered) {
        moduleIds.insert(module.id);
        const auto validateEntries = [&](const auto &entries, auto &seen, const char *kind) {
            for (const auto &entry : entries) {
                if (entry.empty())
                    throw std::invalid_argument("module '" + module.id + "' has an empty " + kind);
                if (!seen.insert(entry).second)
                    throw std::invalid_argument("duplicate " + std::string(kind) + " '" + entry +
                                                "' registered by module '" + module.id + "'");
            }
        };
        validateEntries(module.assetTypes, assetTypes, "asset type");
        validateEntries(module.editorTools, editorTools, "editor tool");
        validateEntries(module.runtimeFeatures, runtimeFeatures, "runtime feature");
    }
    for (const auto &module : registered)
        for (const auto &dependency : module.dependencies)
            if (!moduleIds.contains(dependency))
                throw std::invalid_argument("module '" + module.id + "' requires missing module '" +
                                            dependency + "'");
}

bool ModuleRegistry::hasRuntimeFeature(std::string_view feature) const noexcept {
    return hasValue(registered, feature, &ModuleDescriptor::runtimeFeatures);
}

bool ModuleRegistry::hasAssetType(std::string_view assetType) const noexcept {
    return hasValue(registered, assetType, &ModuleDescriptor::assetTypes);
}

bool ModuleRegistry::hasEditorTool(std::string_view tool) const noexcept {
    return hasValue(registered, tool, &ModuleDescriptor::editorTools);
}

const std::vector<ModuleDescriptor> &ModuleRegistry::modules() const noexcept {
    return registered;
}

} // namespace fps::modules
