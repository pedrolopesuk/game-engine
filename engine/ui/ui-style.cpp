#include "engine/ui/ui-style.hpp"

#include "engine/ui/ui-rich-text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace fps::ui {
namespace {

struct Token {
    std::string text;
    bool quoted = false;
};

// Splits one line into words; "quoted" words keep spaces and drop the quotes. Stops at '#'
// outside quotes (a comment).
std::vector<Token> tokenize(const std::string &line, int number) {
    std::vector<Token> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        const char c = line[i];
        if (c == ' ' || c == '\t' || c == '\r') {
            ++i;
            continue;
        }
        if (c == '#' && (i + 1 == line.size() || line[i + 1] == ' ' || line[i + 1] == '\t'))
            break;
        if (c == '"') {
            const auto close = line.find('"', i + 1);
            if (close == std::string::npos)
                throw std::runtime_error("ui style line " + std::to_string(number) +
                                         ": unterminated string");
            tokens.push_back({line.substr(i + 1, close - i - 1), true});
            i = close + 1;
            continue;
        }
        const auto end =
            line.find_first_of(std::string{' ', static_cast<char>(9), static_cast<char>(13)}, i);
        tokens.push_back({line.substr(i, end == std::string::npos ? end : end - i), false});
        i = end == std::string::npos ? line.size() : end;
    }
    return tokens;
}

[[noreturn]] void fail(int number, const std::string &reason) {
    throw std::runtime_error("ui style line " + std::to_string(number) + ": " + reason);
}

float parseNumber(const Token &token, int number, float low, float high, const char *key) {
    char *end = nullptr;
    const float value = std::strtof(token.text.c_str(), &end);
    if (token.text.empty() || end != token.text.c_str() + token.text.size() ||
        !std::isfinite(value) || value < low || value > high)
        fail(number, std::string(key) + " must be a number from " + std::to_string(low) + " to " +
                         std::to_string(high));
    return value;
}

scene::Color parseColorToken(const Token &token, int number, const char *key) {
    const auto color = parseHexColor(token.text);
    if (!color || token.quoted)
        fail(number, std::string(key) + " must be a hex colour (#RGB, #RRGGBB or #RRGGBBAA)");
    return *color;
}

std::string validImagePath(const Token &token, int number) {
    const std::filesystem::path path(token.text);
    if (token.text.empty() || path.is_absolute() || path.has_root_path() ||
        token.text.find_first_of("\\\r\n\"") != std::string::npos)
        fail(number, "image must be a project-relative path");
    for (const auto &part : path)
        if (part == ".." || part == ".")
            fail(number, "image must be a project-relative path");
    return token.text;
}

std::string hex(const scene::Color &color) {
    std::ostringstream out;
    out << '#';
    for (const float channel : color) {
        const int value = static_cast<int>(std::lround(std::clamp(channel, 0.0f, 1.0f) * 255.0f));
        static const char digits[] = "0123456789abcdef";
        out << digits[value >> 4] << digits[value & 15];
    }
    return out.str();
}

std::string number(float value) {
    std::ostringstream out;
    out.precision(6);
    out << value;
    return out.str();
}

int stateIndex(const std::string &name, int line) {
    if (name == "normal")
        return 0;
    if (name == "hovered")
        return 1;
    if (name == "pressed")
        return 2;
    if (name == "disabled")
        return 3;
    fail(line, "unknown state '" + name + "'");
}

// The states a resolved state reads, most specific first.
std::vector<int> chainFor(StyleState state) {
    switch (state) {
    case StyleState::Hovered:
        return {1, 0};
    case StyleState::Pressed:
        return {2, 1, 0};
    case StyleState::Disabled:
        return {3, 0};
    case StyleState::Normal:
        break;
    }
    return {0};
}

} // namespace

UiStyle parseUiStyle(std::string_view text) {
    UiStyle style;
    std::istringstream in{std::string(text)};
    std::string raw;
    int number = 0;
    bool sawHeader = false;
    while (std::getline(in, raw)) {
        ++number;
        const auto tokens = tokenize(raw, number);
        if (tokens.empty())
            continue;
        const auto &key = tokens[0].text;
        if (!sawHeader) {
            if (key != "fps-ui-style" || tokens.size() != 2 || tokens[1].text != "1")
                fail(number, "expected 'fps-ui-style 1' (unsupported version or missing header)");
            sawHeader = true;
            continue;
        }
        const auto need = [&](std::size_t count) {
            if (tokens.size() != count)
                fail(number, "'" + key + "' takes " + std::to_string(count - 1) + " value(s)");
        };
        if (key == "name") {
            need(2);
            style.name = tokens[1].text;
        } else if (key == "font-size") {
            need(2);
            style.fontSize = parseNumber(tokens[1], number, 1, 256, "font-size");
        } else if (key == "padding") {
            need(5);
            std::array<float, 4> padding{};
            for (std::size_t i = 0; i < 4; ++i)
                padding[i] = parseNumber(tokens[i + 1], number, 0, 1024, "padding");
            style.padding = padding;
        } else if (key == "corner-radius") {
            need(2);
            style.cornerRadius = parseNumber(tokens[1], number, 0, 256, "corner-radius");
        } else if (key == "border-width") {
            need(2);
            style.borderWidth = parseNumber(tokens[1], number, 0, 64, "border-width");
        } else if (key == "state") {
            if (tokens.size() < 2 || tokens.size() % 2 != 0)
                fail(number, "'state' takes a name and key/value pairs");
            const int index = stateIndex(tokens[1].text, number);
            style.stateWritten[index] = true;
            auto &fields = style.states[index];
            for (std::size_t i = 2; i < tokens.size(); i += 2) {
                const auto &field = tokens[i].text;
                const auto &value = tokens[i + 1];
                if (field == "background")
                    fields.background = parseColorToken(value, number, "background");
                else if (field == "foreground")
                    fields.foreground = parseColorToken(value, number, "foreground");
                else if (field == "border")
                    fields.border = parseColorToken(value, number, "border");
                else if (field == "image")
                    fields.image = validImagePath(value, number);
                else
                    fail(number, "unknown state field '" + field + "'");
            }
        } else {
            fail(number, "unknown key '" + key + "'");
        }
    }
    if (!sawHeader)
        throw std::runtime_error("ui style: missing 'fps-ui-style 1' header");
    return style;
}

std::string writeUiStyle(const UiStyle &style) {
    std::ostringstream out;
    out << "fps-ui-style 1\n";
    if (!style.name.empty())
        out << "name \"" << style.name << "\"\n";
    if (style.fontSize)
        out << "font-size " << number(*style.fontSize) << '\n';
    if (style.padding) {
        const auto &p = *style.padding;
        out << "padding " << number(p[0]) << ' ' << number(p[1]) << ' ' << number(p[2]) << ' '
            << number(p[3]) << '\n';
    }
    if (style.cornerRadius)
        out << "corner-radius " << number(*style.cornerRadius) << '\n';
    if (style.borderWidth)
        out << "border-width " << number(*style.borderWidth) << '\n';
    static const char *names[] = {"normal", "hovered", "pressed", "disabled"};
    for (int i = 0; i < styleStateCount; ++i) {
        if (!style.stateWritten[i])
            continue;
        const auto &fields = style.states[i];
        out << "state " << names[i];
        if (fields.background)
            out << " background " << hex(*fields.background);
        if (fields.foreground)
            out << " foreground " << hex(*fields.foreground);
        if (fields.border)
            out << " border " << hex(*fields.border);
        if (!fields.image.empty())
            out << " image \"" << fields.image << '"';
        out << '\n';
    }
    return out.str();
}

ResolvedStyle resolveUiStyle(const UiStyle &style, StyleState state,
                             const ResolvedStyle &fallback) {
    ResolvedStyle result = fallback;
    const auto chain = chainFor(state);
    // The first state in the chain that sets a field wins; then the style's base field.
    for (const int index : chain) {
        const auto &fields = style.states[index];
        if (fields.background) {
            result.background = *fields.background;
            break;
        }
    }
    for (const int index : chain) {
        const auto &fields = style.states[index];
        if (fields.foreground) {
            result.foreground = *fields.foreground;
            break;
        }
    }
    for (const int index : chain) {
        const auto &fields = style.states[index];
        if (fields.border) {
            result.border = *fields.border;
            break;
        }
    }
    for (const int index : chain) {
        if (!style.states[index].image.empty()) {
            result.image = style.states[index].image;
            break;
        }
    }
    if (style.fontSize)
        result.fontSize = *style.fontSize;
    if (style.padding)
        result.padding = *style.padding;
    if (style.cornerRadius)
        result.cornerRadius = *style.cornerRadius;
    if (style.borderWidth)
        result.borderWidth = *style.borderWidth;
    return result;
}

} // namespace fps::ui
