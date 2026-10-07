#include "engine/resources/asset-registry.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "Usage: fps_validate_assets <project-assets-directory>\n";
        return 2;
    }
    try {
        const std::filesystem::path root = argv[1];
        fps::resources::ResourceManager manager(root);
        fps::resources::AssetRegistry registry(manager, root);
        registry.scan();
        const auto issues = registry.validate([](const auto &asset) {
            const auto name = asset.path.filename().string();
            if (std::any_of(name.begin(), name.end(),
                            [](unsigned char c) { return std::isspace(c) != 0; }))
                return std::string("asset filename must not contain whitespace");
            return std::string{};
        });
        std::cout << "Scanned " << registry.assets().size() << " supported assets; "
                  << issues.size() << " validation issue(s).\n";
        for (const auto &issue : issues)
            std::cout << "ERROR " << issue.assetId << ": " << issue.message << '\n';
        return issues.empty() ? 0 : 1;
    } catch (const std::exception &error) {
        std::cerr << "Asset validation failed: " << error.what() << '\n';
        return 2;
    }
}
