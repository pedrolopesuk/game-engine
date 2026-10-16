#pragma once

// Rich Text markup (ADR 0063, part 6): a pure parser for inline <b>, <i> and <color=#hex> tags.
// The parser has no renderer or font dependency so the markup rules are unit tested directly.
//
// Markup:
//   <b>...</b>                 bold (nestable)
//   <i>...</i>                 italic (nestable)
//   <color=#RGB>...</color>    colour; #RGB, #RRGGBB or #RRGGBBAA (nestable, innermost wins)
//   \<                         a literal '<'
// Unknown tags and close tags without a matching open tag are errors. Open tags still open at the
// end of the text are closed implicitly.

#include "engine/scene/asset-schema.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

struct RichTextRun {
    std::string text; // UTF-8
    bool bold = false;
    bool italic = false;
    std::optional<scene::Color> color; // unset = the widget's colour
};

struct RichTextResult {
    std::vector<RichTextRun> runs;
    std::string error;           // empty when the markup is valid
    std::size_t errorOffset = 0; // byte offset of the offending '<' or '</'
    bool ok() const noexcept {
        return error.empty();
    }
};

RichTextResult parseRichText(std::string_view markup);
// The visible text of the runs with all styling removed.
std::string richTextPlain(const std::vector<RichTextRun> &runs);
// The text a Rich Text widget shows and measures: the plain runs, or the raw markup when invalid.
std::string richTextVisible(std::string_view markup);
// Parses `#RGB`, `#RRGGBB` or `#RRGGBBAA` (case-insensitive hex digits) into floats in 0..1.
std::optional<scene::Color> parseHexColor(std::string_view text);

} // namespace fps::ui
