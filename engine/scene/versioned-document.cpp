#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <charconv>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fps::scene {
namespace {

struct Header {
    std::string_view body;
    std::uint32_t version = 0;
};

[[noreturn]] void reject(std::string message) {
    throw std::runtime_error(std::move(message));
}

Header parseHeader(std::string_view document, std::string_view expectedSignature) {
    const auto newline = document.find('\n');
    const auto line = document.substr(0, newline);
    std::istringstream input{std::string(line)};
    std::string signature;
    std::string versionText;
    std::string trailing;
    if (!(input >> signature >> versionText) || (input >> trailing) ||
        signature != expectedSignature)
        reject("expected " + std::string(expectedSignature) + " header");
    std::uint32_t version = 0;
    const auto parsed =
        std::from_chars(versionText.data(), versionText.data() + versionText.size(), version);
    if (parsed.ec != std::errc{} || parsed.ptr != versionText.data() + versionText.size())
        reject("malformed " + std::string(expectedSignature) + " version '" + versionText + "'");
    return {newline == std::string_view::npos ? std::string_view{} : document.substr(newline + 1),
            version};
}

} // namespace

std::string migrateVersionedDocument(std::string_view document, std::string_view signature,
                                     std::uint32_t currentVersion,
                                     const std::vector<DocumentMigration> &migrations) {
    if (currentVersion == 0)
        reject("invalid current version for " + std::string(signature));
    const auto header = parseHeader(document, signature);
    if (header.version == 0 || header.version > currentVersion) {
        reject("unsupported version " + std::to_string(header.version) + " for " +
               std::string(signature) + "; expected 1.." + std::to_string(currentVersion));
    }
    std::string body(header.body);
    for (auto version = header.version; version < currentVersion; ++version) {
        const auto migration = std::find_if(migrations.begin(), migrations.end(),
                                            [version](const DocumentMigration &candidate) {
                                                return candidate.fromVersion == version;
                                            });
        if (migration == migrations.end() || !migration->apply)
            reject("no migration registered for " + std::string(signature) + " version " +
                   std::to_string(version) + " -> " + std::to_string(version + 1));
        body = migration->apply(body);
    }
    return std::string(signature) + " " + std::to_string(currentVersion) + "\n" + body;
}

} // namespace fps::scene
