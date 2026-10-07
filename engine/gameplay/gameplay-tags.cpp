#include "engine/gameplay/gameplay-tags.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace fps::gameplay {
namespace {
bool validSegment(std::string_view segment) {
    if (segment.empty() ||
        !((segment.front() >= 'A' && segment.front() <= 'Z') ||
          (segment.front() >= 'a' && segment.front() <= 'z') || segment.front() == '_'))
        return false;
    for (const char c : segment)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_'))
            return false;
    return true;
}

bool validName(std::string_view name) {
    std::size_t start = 0;
    while (start < name.size()) {
        const auto dot = name.find('.', start);
        const auto end = dot == std::string_view::npos ? name.size() : dot;
        if (!validSegment(name.substr(start, end - start)))
            return false;
        if (dot == std::string_view::npos)
            return true;
        start = dot + 1;
    }
    return false;
}
} // namespace

TagId GameplayTagRegistry::stableId(std::string_view name) noexcept {
    std::uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : name) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return {hash == 0 ? 1 : hash};
}

void GameplayTagRegistry::load(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("gameplay tag registry: cannot read " + path.string());
    std::string text((std::istreambuf_iterator<char>(input)), {});
    if (text.size() > 256 * 1024)
        throw std::runtime_error("gameplay tag registry exceeds 256 KiB");
    loadText(text);
}

void GameplayTagRegistry::loadText(std::string_view contents) {
    std::istringstream input{std::string(contents)};
    std::string line;
    if (!std::getline(input, line))
        throw std::runtime_error("gameplay tag registry: expected fps-gameplay-tags 1 header");
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    if (line != "fps-gameplay-tags 1")
        throw std::runtime_error("gameplay tag registry: expected fps-gameplay-tags 1 header");
    std::vector<GameplayTag> next;
    std::unordered_map<std::string, TagId> names;
    std::unordered_map<std::uint64_t, std::size_t> ids;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line.front() == '#')
            continue;
        if (!validName(line))
            throw std::runtime_error("gameplay tag registry: invalid canonical tag '" + line + "'");
        const auto id = stableId(line);
        if (names.contains(line))
            throw std::runtime_error("gameplay tag registry: duplicate tag '" + line + "'");
        if (ids.contains(id.value))
            throw std::runtime_error("gameplay tag registry: stable ID collision for '" + line +
                                     "'");
        const auto dot = line.rfind('.');
        const std::string parentName = dot == std::string::npos ? "" : line.substr(0, dot);
        TagId parent{};
        if (!parentName.empty()) {
            const auto found = names.find(parentName);
            if (found == names.end())
                throw std::runtime_error("gameplay tag registry: missing parent '" + parentName +
                                         "' before '" + line + "'");
            parent = found->second;
        }
        ids.emplace(id.value, next.size());
        names.emplace(line, id);
        next.push_back({id, line, parent});
    }
    if (next.empty())
        throw std::runtime_error("gameplay tag registry: no tags were declared");
    ordered = std::move(next);
    byName = std::move(names);
    byId = std::move(ids);
}

TagId GameplayTagRegistry::find(std::string_view name) const {
    const auto found = byName.find(std::string(name));
    return found == byName.end() ? TagId{} : found->second;
}

const GameplayTag *GameplayTagRegistry::get(TagId id) const noexcept {
    const auto found = byId.find(id.value);
    return found == byId.end() ? nullptr : &ordered[found->second];
}

bool GameplayTagRegistry::matches(TagId value, TagId parent) const noexcept {
    if (!value || !parent)
        return false;
    auto *tag = get(value);
    while (tag) {
        if (tag->id == parent)
            return true;
        tag = get(tag->parent);
    }
    return false;
}

// Writes `text` next to `path`, re-validates it with `check`, then atomically replaces `path`.
namespace {
template <typename Check>
void replaceFileAtomically(const std::filesystem::path &path, const std::string &text, Check check,
                           const char *what) {
    auto temporary = path;
    temporary += ".tmp-edit";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file || !(file << text))
            throw std::runtime_error(std::string(what) + ": could not write temporary file");
    }
    try {
        check(temporary);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error(std::string(what) + ": could not replace " + path.string());
    }
}
} // namespace

std::string GameplayTagRegistry::serialize(const std::vector<std::string> &names) {
    std::string text =
        "fps-gameplay-tags 1\n"
        "# Canonical hierarchical project tags. Parent tags must be declared first.\n";
    for (const auto &name : names)
        text += name + "\n";
    GameplayTagRegistry check;
    check.loadText(text);
    return text;
}

void GameplayTagRegistry::save(const std::filesystem::path &path,
                               const std::vector<std::string> &names) {
    replaceFileAtomically(
        path, serialize(names),
        [](const std::filesystem::path &written) {
            GameplayTagRegistry check;
            check.load(written);
        },
        "gameplay tags");
}
} // namespace fps::gameplay
