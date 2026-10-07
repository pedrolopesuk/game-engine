#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace fps::modules {

enum class ModuleDomain { Runtime, Editor, Tooling };

struct ModuleDescriptor {
    std::string id;
    ModuleDomain domain = ModuleDomain::Runtime;
    std::vector<std::string> dependencies;
    std::vector<std::string> assetTypes;
    std::vector<std::string> editorTools;
    std::vector<std::string> runtimeFeatures;
};

// Collects statically linked module descriptors. Validation is explicit so executable composition
// controls initialization order and receives diagnostics before starting module services.
class ModuleRegistry {
  public:
    void registerModule(ModuleDescriptor descriptor);
    void validate() const;
    bool hasRuntimeFeature(std::string_view feature) const noexcept;
    bool hasAssetType(std::string_view assetType) const noexcept;
    bool hasEditorTool(std::string_view tool) const noexcept;
    const std::vector<ModuleDescriptor> &modules() const noexcept;

  private:
    std::vector<ModuleDescriptor> registered;
};

} // namespace fps::modules
