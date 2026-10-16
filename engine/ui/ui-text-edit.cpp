#include "engine/ui/ui-text-edit.hpp"

#include <algorithm>

namespace fps::ui {
namespace {

bool isContinuation(unsigned char byte) noexcept {
    return (byte & 0xC0) == 0x80;
}

// Length of the well-formed sequence starting at `pos`, 0 when it is malformed.
std::size_t sequenceLength(std::string_view text, std::size_t pos) noexcept {
    const auto lead = static_cast<unsigned char>(text[pos]);
    std::size_t length = 0;
    unsigned char minimumSecond = 0x80, maximumSecond = 0xBF;
    if (lead < 0x80) {
        return 1;
    } else if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        if (lead == 0xE0)
            minimumSecond = 0xA0; // no overlong forms
        else if (lead == 0xED)
            maximumSecond = 0x9F; // no surrogates
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        if (lead == 0xF0)
            minimumSecond = 0x90;
        else if (lead == 0xF4)
            maximumSecond = 0x8F;
    } else {
        return 0;
    }
    if (pos + length > text.size())
        return 0;
    for (std::size_t i = 1; i < length; ++i) {
        const auto byte = static_cast<unsigned char>(text[pos + i]);
        const unsigned char low = i == 1 ? minimumSecond : 0x80;
        const unsigned char high = i == 1 ? maximumSecond : 0xBF;
        if (byte < low || byte > high)
            return 0;
    }
    return length;
}

} // namespace

bool validUtf8(std::string_view text) noexcept {
    for (std::size_t pos = 0; pos < text.size();) {
        const auto length = sequenceLength(text, pos);
        if (length == 0)
            return false;
        pos += length;
    }
    return true;
}

std::string sanitizeTextInput(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t pos = 0; pos < text.size();) {
        const auto length = sequenceLength(text, pos);
        if (length == 0) {
            ++pos; // skip one byte of a malformed sequence
            continue;
        }
        const auto byte = static_cast<unsigned char>(text[pos]);
        const bool control = length == 1 && (byte < 0x20 || byte == 0x7F);
        if (!control)
            out.append(text.substr(pos, length));
        pos += length;
    }
    return out;
}

std::size_t codePointCount(std::string_view text) noexcept {
    std::size_t count = 0;
    for (const char c : text)
        if (!isContinuation(static_cast<unsigned char>(c)))
            ++count;
    return count;
}

std::pair<std::size_t, std::size_t> TextEdit::selection() const noexcept {
    return {std::min(caret, anchor), std::max(caret, anchor)};
}

std::string TextEdit::selectedText() const {
    const auto [first, last] = selection();
    return text.substr(first, last - first);
}

void TextEdit::insert(std::string_view input, std::size_t maxCodePoints) {
    if (hasSelection())
        cut();
    std::string clean = sanitizeTextInput(input);
    if (maxCodePoints > 0) {
        const std::size_t used = codePointCount(text);
        const std::size_t room = maxCodePoints > used ? maxCodePoints - used : 0;
        std::size_t kept = 0, bytes = 0;
        for (std::size_t pos = 0; pos < clean.size() && kept < room;) {
            const auto length = sequenceLength(clean, pos);
            if (length == 0)
                break;
            pos += length;
            bytes = pos;
            ++kept;
        }
        clean.resize(bytes);
    }
    text.insert(caret, clean);
    caret += clean.size();
    anchor = caret;
}

void TextEdit::backspace() {
    if (hasSelection()) {
        cut();
        return;
    }
    if (caret == 0)
        return;
    std::size_t start = caret - 1;
    while (start > 0 && isContinuation(static_cast<unsigned char>(text[start])))
        --start;
    text.erase(start, caret - start);
    caret = anchor = start;
}

void TextEdit::deleteForward() {
    if (hasSelection()) {
        cut();
        return;
    }
    if (caret >= text.size())
        return;
    std::size_t stop = caret + 1;
    while (stop < text.size() && isContinuation(static_cast<unsigned char>(text[stop])))
        ++stop;
    text.erase(caret, stop - caret);
    anchor = caret;
}

std::string TextEdit::cut() {
    const auto [first, last] = selection();
    std::string removed = text.substr(first, last - first);
    text.erase(first, last - first);
    caret = anchor = first;
    return removed;
}

void TextEdit::moveLeft(bool extend) {
    if (!extend && hasSelection()) {
        caret = anchor = selection().first;
        return;
    }
    if (caret > 0) {
        --caret;
        while (caret > 0 && isContinuation(static_cast<unsigned char>(text[caret])))
            --caret;
    }
    if (!extend)
        anchor = caret;
}

void TextEdit::moveRight(bool extend) {
    if (!extend && hasSelection()) {
        caret = anchor = selection().second;
        return;
    }
    if (caret < text.size()) {
        ++caret;
        while (caret < text.size() && isContinuation(static_cast<unsigned char>(text[caret])))
            ++caret;
    }
    if (!extend)
        anchor = caret;
}

void TextEdit::home(bool extend) {
    caret = 0;
    if (!extend)
        anchor = 0;
}

void TextEdit::end(bool extend) {
    caret = text.size();
    if (!extend)
        anchor = caret;
}

void TextEdit::selectAll() {
    anchor = 0;
    caret = text.size();
}

void TextEdit::normalize() noexcept {
    const auto fix = [this](std::size_t pos) {
        pos = std::min(pos, text.size());
        while (pos > 0 && pos < text.size() &&
               isContinuation(static_cast<unsigned char>(text[pos])))
            --pos;
        return pos;
    };
    caret = fix(caret);
    anchor = fix(anchor);
}

} // namespace fps::ui
