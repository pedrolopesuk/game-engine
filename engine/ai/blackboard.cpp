#include "engine/ai/blackboard.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <charconv>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace fps::ai {
namespace {

[[noreturn]] void fail(const std::string &message) {
    throw std::runtime_error(message);
}

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

void appendString(std::ostringstream &out, const std::string &value) {
    out << std::quoted(value);
}

} // namespace

const char *blackboardKeyTypeName(BlackboardKeyType type) noexcept {
    switch (type) {
    case BlackboardKeyType::Bool:
        return "bool";
    case BlackboardKeyType::Int:
        return "int";
    case BlackboardKeyType::Float:
        return "float";
    case BlackboardKeyType::Vector:
        return "vector";
    case BlackboardKeyType::Entity:
        return "entity";
    case BlackboardKeyType::Name:
        return "name";
    }
    return "unknown";
}

std::optional<BlackboardKeyType> blackboardKeyTypeFromName(std::string_view name) {
    if (name == "bool")
        return BlackboardKeyType::Bool;
    if (name == "int")
        return BlackboardKeyType::Int;
    if (name == "float")
        return BlackboardKeyType::Float;
    if (name == "vector")
        return BlackboardKeyType::Vector;
    if (name == "entity")
        return BlackboardKeyType::Entity;
    if (name == "name")
        return BlackboardKeyType::Name;
    return std::nullopt;
}

BlackboardAsset parseBlackboard(std::string_view text) {
    if (text.size() > 1024 * 1024)
        fail("blackboard exceeds 1 MiB limit");
    const auto migrated =
        scene::migrateVersionedDocument(text, "fps-blackboard", blackboardFormatVersion, {});
    std::istringstream input(migrated);
    input.imbue(std::locale::classic());
    std::string line;
    if (!std::getline(input, line))
        fail("fps-blackboard document is empty");
    {
        std::istringstream header(line);
        std::string signature;
        std::uint32_t version = 0;
        if (!(header >> signature >> version) || signature != "fps-blackboard" ||
            version != blackboardFormatVersion)
            fail("expected 'fps-blackboard 1' header");
    }

    BlackboardAsset asset;
    std::size_t number = 1;
    while (std::getline(input, line)) {
        ++number;
        const auto content = trim(line);
        if (content.empty() || content.front() == '#')
            continue;
        std::istringstream record{std::string(content)};
        record.imbue(std::locale::classic());
        std::string key;
        record >> key;
        if (key == "name") {
            std::string name;
            if (!(record >> std::quoted(name)) || !(record >> std::ws).eof())
                fail("fps-blackboard line " + std::to_string(number) +
                     ": malformed 'name' value; expected a quoted string");
            asset.name = std::move(name);
            continue;
        }
        if (key != "key")
            fail("fps-blackboard line " + std::to_string(number) + ": unknown field '" + key + "'");
        std::string typeName;
        std::string entryName;
        if (!(record >> typeName >> std::quoted(entryName)) || !(record >> std::ws).eof())
            fail("fps-blackboard line " + std::to_string(number) +
                 ": expected 'key <type> \"<name>\"'");
        const auto type = blackboardKeyTypeFromName(typeName);
        if (!type)
            fail("fps-blackboard line " + std::to_string(number) + ": unknown key type '" +
                 typeName + "'");
        asset.entries.push_back({std::move(entryName), *type});
    }
    if (input.bad())
        fail("fps-blackboard document read failed");

    const auto errors = validateBlackboard(asset);
    if (!errors.empty())
        fail("fps-blackboard invalid: " + errors.front());
    return asset;
}

std::string serializeBlackboard(const BlackboardAsset &asset) {
    const auto errors = validateBlackboard(asset);
    if (!errors.empty())
        throw std::invalid_argument("cannot save fps-blackboard: " + errors.front());
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << "fps-blackboard " << blackboardFormatVersion << '\n';
    text << "name ";
    appendString(text, asset.name);
    text << '\n';
    for (const auto &entry : asset.entries) {
        text << "key " << blackboardKeyTypeName(entry.type) << ' ';
        appendString(text, entry.name);
        text << '\n';
    }
    return text.str();
}

std::vector<std::string> validateBlackboard(const BlackboardAsset &asset) {
    std::vector<std::string> errors;
    if (asset.name.empty())
        errors.push_back("name: must not be empty");
    if (asset.name.find_first_of("\"\r\n") != std::string::npos)
        errors.push_back("name: must be a single line without quotes");
    if (asset.entries.size() > 64)
        errors.push_back("key: at most 64 keys are supported");
    for (const auto &entry : asset.entries) {
        if (entry.name.empty())
            errors.push_back("key: a key name must not be empty");
        else if (entry.name.find_first_of("\"\r\n ") != std::string::npos)
            errors.push_back("key '" + entry.name + "': names must be single words without quotes");
        if (std::count_if(asset.entries.begin(), asset.entries.end(),
                          [&](const BlackboardEntry &other) { return other.name == entry.name; }) >
            1)
            errors.push_back("key '" + entry.name + "': duplicate key name");
    }
    return errors;
}

// --- Runtime instance --------------------------------------------------------------------------

std::string blackboardValueToString(const BlackboardValue &value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    if (std::holds_alternative<bool>(value))
        out << (std::get<bool>(value) ? "true" : "false");
    else if (std::holds_alternative<std::int64_t>(value))
        out << std::get<std::int64_t>(value);
    else if (std::holds_alternative<float>(value))
        out << std::get<float>(value);
    else if (std::holds_alternative<core::Vec3>(value)) {
        const auto v = std::get<core::Vec3>(value);
        out << v.x << ' ' << v.y << ' ' << v.z;
    } else if (std::holds_alternative<std::uint64_t>(value))
        out << std::get<std::uint64_t>(value);
    else if (std::holds_alternative<std::string>(value))
        out << std::get<std::string>(value);
    return out.str();
}

Blackboard::Blackboard(const BlackboardAsset &asset) {
    for (const auto &entry : asset.entries) {
        BlackboardValue value;
        switch (entry.type) {
        case BlackboardKeyType::Bool:
            value = false;
            break;
        case BlackboardKeyType::Int:
            value = std::int64_t{0};
            break;
        case BlackboardKeyType::Float:
            value = 0.f;
            break;
        case BlackboardKeyType::Vector:
            value = core::Vec3{};
            break;
        case BlackboardKeyType::Entity:
            value = std::uint64_t{0};
            break;
        case BlackboardKeyType::Name:
            value = std::string{};
            break;
        }
        entries_.push_back(entry);
        values_.push_back(std::move(value));
    }
}

std::size_t Blackboard::index(std::string_view key) const noexcept {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].name == key)
            return i;
    return static_cast<std::size_t>(-1);
}

bool Blackboard::has(std::string_view key) const noexcept {
    return index(key) != static_cast<std::size_t>(-1);
}

BlackboardKeyType Blackboard::type(std::string_view key) const {
    const auto i = index(key);
    if (i == static_cast<std::size_t>(-1))
        fail("blackboard has no key '" + std::string(key) + "'");
    return entries_[i].type;
}

bool Blackboard::set(std::string_view key, BlackboardValue value) {
    const auto i = index(key);
    if (i == static_cast<std::size_t>(-1))
        return false;
    const auto matches = [&](auto &&marker) {
        using T = std::decay_t<decltype(marker)>;
        if (!std::holds_alternative<T>(value))
            return false;
        values_[i] = std::get<T>(value);
        return true;
    };
    switch (entries_[i].type) {
    case BlackboardKeyType::Bool:
        return matches(bool{});
    case BlackboardKeyType::Int:
        return matches(std::int64_t{});
    case BlackboardKeyType::Float:
        return matches(float{});
    case BlackboardKeyType::Vector:
        return matches(core::Vec3{});
    case BlackboardKeyType::Entity:
        return matches(std::uint64_t{});
    case BlackboardKeyType::Name:
        return matches(std::string{});
    }
    return false;
}

bool Blackboard::setBool(std::string_view key, bool value) {
    return set(key, value);
}
bool Blackboard::setInt(std::string_view key, std::int64_t value) {
    return set(key, value);
}
bool Blackboard::setFloat(std::string_view key, float value) {
    return set(key, value);
}
bool Blackboard::setVector(std::string_view key, core::Vec3 value) {
    return set(key, value);
}
bool Blackboard::setEntity(std::string_view key, std::uint64_t value) {
    return set(key, value);
}
bool Blackboard::setName(std::string_view key, std::string value) {
    return set(key, value);
}

std::optional<BlackboardValue> Blackboard::get(std::string_view key) const {
    const auto i = index(key);
    if (i == static_cast<std::size_t>(-1))
        return std::nullopt;
    return values_[i];
}

bool Blackboard::getBool(std::string_view key, bool fallback) const {
    const auto value = get(key);
    return value && std::holds_alternative<bool>(*value) ? std::get<bool>(*value) : fallback;
}
std::int64_t Blackboard::getInt(std::string_view key, std::int64_t fallback) const {
    const auto value = get(key);
    return value && std::holds_alternative<std::int64_t>(*value) ? std::get<std::int64_t>(*value)
                                                                 : fallback;
}
float Blackboard::getFloat(std::string_view key, float fallback) const {
    const auto value = get(key);
    return value && std::holds_alternative<float>(*value) ? std::get<float>(*value) : fallback;
}
core::Vec3 Blackboard::getVector(std::string_view key, core::Vec3 fallback) const {
    const auto value = get(key);
    return value && std::holds_alternative<core::Vec3>(*value) ? std::get<core::Vec3>(*value)
                                                               : fallback;
}
std::uint64_t Blackboard::getEntity(std::string_view key, std::uint64_t fallback) const {
    const auto value = get(key);
    return value && std::holds_alternative<std::uint64_t>(*value) ? std::get<std::uint64_t>(*value)
                                                                  : fallback;
}
std::string Blackboard::getName(std::string_view key, std::string fallback) const {
    const auto value = get(key);
    return value && std::holds_alternative<std::string>(*value) ? std::get<std::string>(*value)
                                                                : std::move(fallback);
}

const std::vector<BlackboardEntry> &Blackboard::entries() const noexcept {
    return entries_;
}

std::size_t Blackboard::size() const noexcept {
    return entries_.size();
}

void Blackboard::clear() noexcept {
    entries_.clear();
    values_.clear();
}

} // namespace fps::ai
