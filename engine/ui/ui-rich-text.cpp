#include "engine/ui/ui-rich-text.hpp"

#include <cctype>
#include <vector>

namespace fps::ui {
namespace {

int hexValue(char c) noexcept {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// Returns the byte length of the UTF-8 sequence starting with `lead` (1 for invalid lead bytes so
// the parser always advances).
std::size_t utf8Length(unsigned char lead) noexcept {
    if (lead >= 0xF0 && lead < 0xF8)
        return 4;
    if (lead >= 0xE0)
        return lead < 0xF0 ? 3 : 1;
    if (lead >= 0xC0)
        return 2;
    return 1;
}

struct Styles {
    int bold = 0;
    int italic = 0;
    std::vector<scene::Color> colors;
};

RichTextResult fail(RichTextResult &result, std::string message, std::size_t offset) {
    result.runs.clear();
    result.error = std::move(message);
    result.errorOffset = offset;
    return result;
}

} // namespace

std::optional<scene::Color> parseHexColor(std::string_view text) {
    if (text.empty() || text.front() != '#')
        return std::nullopt;
    const std::string_view digits = text.substr(1);
    if (digits.size() != 3 && digits.size() != 6 && digits.size() != 8)
        return std::nullopt;
    for (const char c : digits)
        if (hexValue(c) < 0)
            return std::nullopt;
    const bool shortForm = digits.size() == 3;
    const std::size_t step = shortForm ? 1 : 2;
    float channels[4] = {0, 0, 0, 1};
    const std::size_t count = digits.size() == 8 ? 4 : 3;
    for (std::size_t i = 0; i < count; ++i) {
        const int high = hexValue(digits[i * step]);
        const int low = shortForm ? high : hexValue(digits[i * step + 1]);
        const int value = shortForm ? high * 17 : high * 16 + low;
        channels[i] = static_cast<float>(value) / 255.0f;
    }
    return scene::Color{channels[0], channels[1], channels[2], channels[3]};
}

std::string richTextPlain(const std::vector<RichTextRun> &runs) {
    std::string plain;
    for (const auto &run : runs)
        plain += run.text;
    return plain;
}

RichTextResult parseRichText(std::string_view markup) {
    RichTextResult result;
    Styles styles;
    std::string pending;
    auto flush = [&] {
        if (pending.empty())
            return;
        RichTextRun run;
        run.text = std::move(pending);
        run.bold = styles.bold > 0;
        run.italic = styles.italic > 0;
        if (!styles.colors.empty())
            run.color = styles.colors.back();
        result.runs.push_back(std::move(run));
        pending.clear();
    };

    std::size_t i = 0;
    while (i < markup.size()) {
        const char c = markup[i];
        if (c == '\\' && i + 1 < markup.size() && markup[i + 1] == '<') {
            pending += '<';
            i += 2;
            continue;
        }
        if (c != '<') {
            const std::size_t length = utf8Length(static_cast<unsigned char>(c));
            pending += markup.substr(i, length);
            i += length;
            continue;
        }
        const std::size_t start = i;
        const std::size_t close = markup.find('>', i);
        if (close == std::string_view::npos)
            return fail(result, "unterminated tag (write '\\<' for a literal '<')", start);
        const std::string_view tag = markup.substr(i + 1, close - i - 1);
        i = close + 1;
        if (tag == "b" || tag == "i") {
            flush();
            (tag == "b" ? styles.bold : styles.italic)++;
        } else if (tag == "/b" || tag == "/i") {
            int &depth = tag == "/b" ? styles.bold : styles.italic;
            if (depth == 0)
                return fail(result,
                            "closing tag </" + std::string(tag.substr(1)) +
                                "> has no matching open tag",
                            start);
            flush();
            depth--;
        } else if (tag.substr(0, 6) == "color=") {
            const auto color = parseHexColor(tag.substr(6));
            if (!color)
                return fail(result,
                            "invalid colour '" + std::string(tag.substr(6)) +
                                "' (use #RGB, #RRGGBB or #RRGGBBAA)",
                            start);
            flush();
            styles.colors.push_back(*color);
        } else if (tag == "/color") {
            if (styles.colors.empty())
                return fail(result, "</color> has no matching <color=...>", start);
            flush();
            styles.colors.pop_back();
        } else {
            return fail(result, "unknown tag <" + std::string(tag) + ">", start);
        }
    }
    flush();
    return result;
}

} // namespace fps::ui

namespace fps::ui {

std::string richTextVisible(std::string_view markup) {
    const auto result = parseRichText(markup);
    return result.ok() ? richTextPlain(result.runs) : std::string(markup);
}

} // namespace fps::ui
