#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::scene {

struct DocumentMigration {
    std::uint32_t fromVersion = 0;
    std::function<std::string(std::string_view)> apply;
};

// Negotiate a text document's signature/version, apply every adjacent migration in memory,
// and return a document whose header declares currentVersion.
std::string migrateVersionedDocument(std::string_view document, std::string_view signature,
                                     std::uint32_t currentVersion,
                                     const std::vector<DocumentMigration> &migrations);

} // namespace fps::scene
