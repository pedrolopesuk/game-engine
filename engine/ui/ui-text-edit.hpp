#pragma once

// Text editing model for Editable Text (ADR 0063): a UTF-8 string with a caret and a selection
// anchor. Positions are byte offsets that always sit on code point boundaries; input is sanitised
// to valid UTF-8 without control characters, so a broken IME or clipboard string cannot corrupt
// the text. Pure and testable: no layout, no drawing, no clipboard.

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace fps::ui {

// True when `text` is well-formed UTF-8 (no overlong forms, surrogates or truncated sequences).
bool validUtf8(std::string_view text) noexcept;
// Keeps the well-formed code points of `text` except control characters (newlines included).
std::string sanitizeTextInput(std::string_view text);
std::size_t codePointCount(std::string_view text) noexcept;

struct TextEdit {
    std::string text;
    std::size_t caret = 0;  // byte offset of the insertion point
    std::size_t anchor = 0; // other end of the selection (== caret when nothing is selected)

    bool hasSelection() const noexcept {
        return caret != anchor;
    }
    // Selected byte range [first, second), ordered.
    std::pair<std::size_t, std::size_t> selection() const noexcept;
    std::string selectedText() const;

    // Replaces the selection with `input` (sanitised). `maxCodePoints` 0 = unlimited; the input is
    // cut at the last code point that fits.
    void insert(std::string_view input, std::size_t maxCodePoints = 0);
    void backspace();
    void deleteForward();
    // Removes and returns the selection.
    std::string cut();
    void moveLeft(bool extend = false);
    void moveRight(bool extend = false);
    void home(bool extend = false);
    void end(bool extend = false);
    void selectAll();
    // Re-establishes boundary and range invariants after `text` was replaced from outside.
    void normalize() noexcept;
};

} // namespace fps::ui
