#pragma once

// Field reflection for engine-owned text assets (ADR 0048). Each asset struct exposes
// `template <typename V> void visit(V &v)` that calls `v.field("key", member, meta)` once per
// authored value. One description drives the text reader/writer, range validation and the
// editor's Details-style forms, so a new field is added in exactly one place.

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fps::scene {

// Inclusive random range sampled per spawned item; min == max is a constant.
struct FloatRange {
    float min = 0;
    float max = 0;
    bool operator==(const FloatRange &) const = default;
};

using Color = std::array<float, 4>;
// Three authored components (metres, radians or a unit-less direction, see the field's meaning).
using Float3 = std::array<float, 3>;
// Two authored components (UI sizes, anchors, alignment).
using Float2 = std::array<float, 2>;

struct EnumName {
    const char *name;
    int value;
};

struct FieldMeta {
    const char *label = nullptr;
    const char *tooltip = nullptr;
    float minimum = -std::numeric_limits<float>::max();
    float maximum = std::numeric_limits<float>::max();
    // Resource strings: required extension (e.g. ".fpsfx"); empty strings mean "none".
    const char *extension = nullptr;
    std::span<const EnumName> enumNames{};
    const char *category = nullptr;
    // Plain (non-resource) strings: longest accepted value. Text labels raise it above 64.
    std::size_t maxLength = 64;
    // Four-component values that are rectangles/margins, not colours (editor forms draw four
    // number fields instead of a colour picker).
    bool vector4 = false;
};

[[noreturn]] inline void assetFail(const std::string &message) {
    throw std::runtime_error(message);
}

// Project-relative resource reference: empty, or a normalized relative path with `extension`
// (".fpsmesh/.glb/.gltf" accepted when extension is "mesh"; "builtin:" ids accepted for meshes).
inline bool validAssetReference(const std::string &value, const char *extension) {
    if (value.empty() || !extension)
        return true;
    if (std::string_view(extension) == "mesh" && value.rfind("builtin:", 0) == 0)
        return value.size() <= 64;
    const std::filesystem::path path(value);
    if (value.size() > 256 || path.is_absolute() || path.has_root_path() ||
        value.find_first_of("\\\r\n\"") != std::string::npos)
        return false;
    for (const auto &part : path)
        if (part == ".." || part == ".")
            return false;
    const auto actual = path.extension().string();
    if (std::string_view(extension) == "font")
        return actual == ".ttf" || actual == ".otf" || actual == ".fpsfont";
    if (std::string_view(extension) == "mesh")
        return actual == ".fpsmesh" || actual == ".glb" || actual == ".gltf";
    if (std::string_view(extension) == "image")
        return actual == ".png" || actual == ".jpg" || actual == ".jpeg" || actual == ".bmp";
    return actual == extension;
}

namespace schema {

inline std::string formatFloat(float value) {
    char buffer[64]{};
    const auto converted = std::to_chars(std::begin(buffer), std::end(buffer), value);
    if (converted.ec != std::errc{})
        assetFail("could not serialize a number");
    return std::string(buffer, converted.ptr);
}

// Writes `key value` lines.
struct Writer {
    std::ostream &out;
    std::string indent;
    void field(const char *key, bool &value, const FieldMeta & = {}) {
        out << indent << key << ' ' << (value ? 1 : 0) << '\n';
    }
    void field(const char *key, int &value, const FieldMeta & = {}) {
        out << indent << key << ' ' << value << '\n';
    }
    void field(const char *key, float &value, const FieldMeta & = {}) {
        out << indent << key << ' ' << formatFloat(value) << '\n';
    }
    void field(const char *key, FloatRange &value, const FieldMeta & = {}) {
        out << indent << key << ' ' << formatFloat(value.min) << ' ' << formatFloat(value.max)
            << '\n';
    }
    void field(const char *key, Color &value, const FieldMeta & = {}) {
        out << indent << key;
        for (const float channel : value)
            out << ' ' << formatFloat(channel);
        out << '\n';
    }
    void field(const char *key, Float2 &value, const FieldMeta & = {}) {
        out << indent << key;
        for (const float component : value)
            out << ' ' << formatFloat(component);
        out << '\n';
    }
    void field(const char *key, Float3 &value, const FieldMeta & = {}) {
        out << indent << key;
        for (const float component : value)
            out << ' ' << formatFloat(component);
        out << '\n';
    }
    void field(const char *key, std::string &value, const FieldMeta & = {}) {
        out << indent << key << ' ' << std::quoted(value) << '\n';
    }
    void field(const char *key, std::vector<std::string> &values, const FieldMeta & = {}) {
        for (const auto &value : values)
            out << indent << key << ' ' << std::quoted(value) << '\n';
    }
    template <typename E>
        requires std::is_enum_v<E>
    void field(const char *key, E &value, const FieldMeta &meta) {
        for (const auto &name : meta.enumNames)
            if (name.value == static_cast<int>(value)) {
                out << indent << key << ' ' << name.name << '\n';
                return;
            }
        assetFail(std::string("cannot serialize unknown ") + key + " value");
    }
};

// Parses one `key rest` line into the matching field. `matched` reports whether `key` belonged to
// this struct; duplicate single-valued keys are rejected through `seen`.
struct Reader {
    std::string_view key;
    std::istringstream &rest;
    std::vector<std::string> &seen;
    bool matched = false;

    bool claim(const char *candidate, bool repeated = false) {
        if (matched || key != candidate)
            return false;
        matched = true;
        if (!repeated) {
            for (const auto &name : seen)
                if (name == candidate)
                    assetFail(std::string("duplicate field '") + candidate + "'");
            seen.emplace_back(candidate);
        }
        return true;
    }
    template <typename T> void read(T &value, const char *name) {
        if (!(rest >> value))
            assetFail(std::string("malformed '") + name + "' value");
    }
    void finish(const char *name) {
        if (!(rest >> std::ws).eof())
            assetFail(std::string("unexpected trailing data after '") + name + "'");
    }
    void field(const char *name, bool &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        int number = 0;
        read(number, name);
        if (number != 0 && number != 1)
            assetFail(std::string("'") + name + "' must be 0 or 1");
        value = number == 1;
        finish(name);
    }
    void field(const char *name, int &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        read(value, name);
        finish(name);
    }
    void field(const char *name, float &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        read(value, name);
        finish(name);
    }
    void field(const char *name, FloatRange &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        read(value.min, name);
        rest >> std::ws;
        if (rest.eof())
            value.max = value.min; // a single value is a constant range
        else
            read(value.max, name);
        finish(name);
    }
    void field(const char *name, Color &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        for (auto &channel : value)
            read(channel, name);
        finish(name);
    }
    void field(const char *name, Float2 &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        for (auto &component : value)
            read(component, name);
        finish(name);
    }
    void field(const char *name, Float3 &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        for (auto &component : value)
            read(component, name);
        finish(name);
    }
    void field(const char *name, std::string &value, const FieldMeta & = {}) {
        if (!claim(name))
            return;
        if (!(rest >> std::quoted(value)))
            assetFail(std::string("malformed '") + name + "' value; expected a quoted string");
        finish(name);
    }
    void field(const char *name, std::vector<std::string> &values, const FieldMeta & = {}) {
        if (!claim(name, true))
            return;
        std::string value;
        if (!(rest >> std::quoted(value)))
            assetFail(std::string("malformed '") + name + "' value; expected a quoted string");
        finish(name);
        values.push_back(std::move(value));
    }
    template <typename E>
        requires std::is_enum_v<E>
    void field(const char *name, E &value, const FieldMeta &meta) {
        if (!claim(name))
            return;
        std::string text;
        read(text, name);
        finish(name);
        for (const auto &entry : meta.enumNames)
            if (text == entry.name) {
                value = static_cast<E>(entry.value);
                return;
            }
        // Numeric values are accepted for hand-written files.
        int number = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
        if (parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size())
            for (const auto &entry : meta.enumNames)
                if (entry.value == number) {
                    value = static_cast<E>(number);
                    return;
                }
        assetFail(std::string("unknown '") + name + "' value '" + text + "'");
    }
};

// Range/enum/reference validation; collects the first error per field as "key: message".
struct Validator {
    std::vector<std::string> errors;
    std::string prefix;

    void report(const char *key, const std::string &message) {
        errors.push_back(prefix + key + ": " + message);
    }
    bool inRange(float value, const FieldMeta &meta) {
        return std::isfinite(value) && value >= meta.minimum && value <= meta.maximum;
    }
    void field(const char *, bool &, const FieldMeta & = {}) {}
    void field(const char *key, int &value, const FieldMeta &meta = {}) {
        if (static_cast<float>(value) < meta.minimum || static_cast<float>(value) > meta.maximum)
            report(key, "outside " + formatFloat(meta.minimum) + ".." + formatFloat(meta.maximum));
    }
    void field(const char *key, float &value, const FieldMeta &meta = {}) {
        if (!inRange(value, meta))
            report(key, "must be finite and within " + formatFloat(meta.minimum) + ".." +
                            formatFloat(meta.maximum));
    }
    void field(const char *key, FloatRange &value, const FieldMeta &meta = {}) {
        if (!inRange(value.min, meta) || !inRange(value.max, meta) || value.min > value.max)
            report(key, "range must be finite, min <= max and within " + formatFloat(meta.minimum) +
                            ".." + formatFloat(meta.maximum));
    }
    void field(const char *key, Color &value, const FieldMeta &meta = {}) {
        for (const float channel : value)
            if (!inRange(channel, meta)) {
                report(key, "colour channels must be finite and within " +
                                formatFloat(meta.minimum) + ".." + formatFloat(meta.maximum));
                return;
            }
    }
    void field(const char *key, Float2 &value, const FieldMeta &meta = {}) {
        for (const float component : value)
            if (!inRange(component, meta)) {
                report(key, "components must be finite and within " + formatFloat(meta.minimum) +
                                ".." + formatFloat(meta.maximum));
                return;
            }
    }
    void field(const char *key, Float3 &value, const FieldMeta &meta = {}) {
        for (const float component : value)
            if (!inRange(component, meta)) {
                report(key, "components must be finite and within " + formatFloat(meta.minimum) +
                                ".." + formatFloat(meta.maximum));
                return;
            }
    }
    void field(const char *key, std::string &value, const FieldMeta &meta = {}) {
        if (meta.extension) {
            if (!validAssetReference(value, meta.extension))
                report(key, std::string("must be empty or a project-relative ") + meta.extension +
                                " path");
        } else if (value.size() > meta.maxLength ||
                   value.find_first_of("\"\r\n") != std::string::npos)
            report(key, "must be at most " + std::to_string(meta.maxLength) +
                            " single-line characters without quotes");
    }
    void field(const char *key, std::vector<std::string> &values, const FieldMeta &meta = {}) {
        if (values.size() > 16)
            report(key, "at most 16 entries are supported");
        for (auto &value : values)
            if (value.empty() || !validAssetReference(value, meta.extension)) {
                report(key, std::string("entries must be project-relative ") +
                                (meta.extension ? meta.extension : "") + " paths");
                return;
            }
    }
    template <typename E>
        requires std::is_enum_v<E>
    void field(const char *key, E &value, const FieldMeta &meta) {
        for (const auto &entry : meta.enumNames)
            if (entry.value == static_cast<int>(value))
                return;
        report(key, "is not a supported value");
    }
};

// Collects every non-empty resource reference with its extension (dependency walking).
struct ReferenceCollector {
    std::vector<std::pair<std::string, std::string>> references; // path, extension
    template <typename T> void field(const char *, T &, const FieldMeta & = {}) {}
    void field(const char *, std::string &value, const FieldMeta &meta = {}) {
        if (meta.extension && !value.empty() && value.rfind("builtin:", 0) != 0)
            references.emplace_back(value, meta.extension);
    }
    void field(const char *, std::vector<std::string> &values, const FieldMeta &meta = {}) {
        for (const auto &value : values)
            if (meta.extension && !value.empty())
                references.emplace_back(value, meta.extension);
    }
};

template <typename T> void write(std::ostream &out, T &value, std::string indent = {}) {
    Writer writer{out, std::move(indent)};
    value.visit(writer);
}

// Applies one `key rest...` record to `value`; false when the key is not one of its fields.
template <typename T>
bool readRecord(T &value, std::string_view key, std::istringstream &rest,
                std::vector<std::string> &seen) {
    Reader reader{key, rest, seen};
    value.visit(reader);
    return reader.matched;
}

template <typename T> std::vector<std::string> validate(T &value, std::string prefix = {}) {
    Validator validator;
    validator.prefix = std::move(prefix);
    value.visit(validator);
    return std::move(validator.errors);
}

} // namespace schema
} // namespace fps::scene
