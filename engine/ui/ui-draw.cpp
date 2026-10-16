#include "engine/ui/ui-rich-text.hpp"
#include "engine/ui/ui-runtime-internal.hpp"

#include <algorithm>
#include <cmath>

namespace fps::ui {
namespace {

constexpr float pi = 3.14159265358979f;

float toLinear(float value) {
    return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
}

struct Rgba {
    float r = 1, g = 1, b = 1, a = 1;
};

Rgba linear(const Color &color, float opacity) {
    return {toLinear(color[0]), toLinear(color[1]), toLinear(color[2]),
            std::clamp(color[3] * opacity, 0.0f, 1.0f)};
}

struct PathPoint {
    float x = 0, y = 0, nx = 0, ny = 0;
};

struct GeometryCanvas final : UiCanvas {
    UiDrawList &list;
    UiFont &font;
    UvRect white;
    RenderTransform transform;
    std::optional<Rect> clip;

    GeometryCanvas(UiDrawList &target, UiFont &atlasFont, const UvRect &whiteUv)
        : list(target), font(atlasFont), white(whiteUv) {}

    void setTransform(const RenderTransform &pixels) override {
        transform = pixels;
    }
    void setClip(const std::optional<Rect> &pixels) override {
        clip = pixels;
    }

    UiVertex vertex(float x, float y, const UvRect &uv, float u, float v, const Rgba &c,
                    float alpha) const {
        return {x,   y,          uv.u0 + (uv.u1 - uv.u0) * u, uv.v0 + (uv.v1 - uv.v0) * v, c.r, c.g,
                c.b, c.a * alpha};
    }

    std::uint32_t push(UiVertex v) {
        const Vec2 moved = transform.isIdentity() ? Vec2{v.x, v.y} : transform.apply({v.x, v.y});
        v.x = moved.x;
        v.y = moved.y;
        list.vertices.push_back(v);
        return static_cast<std::uint32_t>(list.vertices.size() - 1);
    }
    void triangle(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        if (!clip) {
            list.indices.insert(list.indices.end(), {a, b, c});
            return;
        }
        const auto clipped =
            clipPolygonToRect({list.vertices[a], list.vertices[b], list.vertices[c]}, *clip);
        if (clipped.size() < 3)
            return;
        const auto base = static_cast<std::uint32_t>(list.vertices.size());
        list.vertices.insert(list.vertices.end(), clipped.begin(), clipped.end());
        for (std::uint32_t i = 1; i + 1 < clipped.size(); ++i)
            list.indices.insert(list.indices.end(), {base, base + i, base + i + 1});
    }

    std::uint32_t flat(float x, float y, const Rgba &color, float alpha = 1) {
        return push(vertex(x, y, white, .5f, .5f, color, alpha));
    }

    void quad(const Rect &r, const Rgba &color) {
        const auto a = flat(r.x, r.y, color), b = flat(r.right(), r.y, color),
                   c = flat(r.right(), r.bottom(), color), d = flat(r.x, r.bottom(), color);
        triangle(a, b, c);
        triangle(a, c, d);
    }

    void textured(const Rect &r, const UvRect &uv, const Rgba &color) {
        const auto a = push({r.x, r.y, uv.u0, uv.v0, color.r, color.g, color.b, color.a});
        const auto b = push({r.right(), r.y, uv.u1, uv.v0, color.r, color.g, color.b, color.a});
        const auto c =
            push({r.right(), r.bottom(), uv.u1, uv.v1, color.r, color.g, color.b, color.a});
        const auto d = push({r.x, r.bottom(), uv.u0, uv.v1, color.r, color.g, color.b, color.a});
        triangle(a, b, c);
        triangle(a, c, d);
    }

    static int segmentsFor(float radius) {
        return std::clamp(static_cast<int>(std::ceil(std::sqrt(std::max(radius, 0.0f)) * 2.2f)), 3,
                          14);
    }

    // Outline of `rect` pulled in by `inset` pixels (negative grows it), corners rounded by
    // `radius - inset`, with outward normals.
    static std::vector<PathPoint> path(const Rect &rect, float radius, float inset, int segments) {
        const Rect r{rect.x + inset, rect.y + inset, std::max(0.0f, rect.w - 2 * inset),
                     std::max(0.0f, rect.h - 2 * inset)};
        const float rad = std::clamp(radius - inset, 0.0f, std::min(r.w, r.h) * .5f);
        const float cx[4] = {r.x + rad, r.right() - rad, r.right() - rad, r.x + rad};
        const float cy[4] = {r.y + rad, r.y + rad, r.bottom() - rad, r.bottom() - rad};
        const float start[4] = {pi, pi * 1.5f, 0, pi * .5f};
        std::vector<PathPoint> points;
        points.reserve(static_cast<std::size_t>(4 * (segments + 1)));
        for (int corner = 0; corner < 4; ++corner)
            for (int step = 0; step <= segments; ++step) {
                const float angle = start[corner] + pi * .5f * static_cast<float>(step) /
                                                        static_cast<float>(segments);
                const float c = std::cos(angle), s = std::sin(angle);
                points.push_back({cx[corner] + rad * c, cy[corner] + rad * s, c, s});
            }
        return points;
    }

    // Triangle strip between two paths of equal size; each path has its own alpha scale.
    void strip(const std::vector<PathPoint> &a, float alphaA, const std::vector<PathPoint> &b,
               float alphaB, const Rgba &color) {
        const auto n = a.size();
        std::vector<std::uint32_t> ia(n), ib(n);
        for (std::size_t i = 0; i < n; ++i) {
            ia[i] = flat(a[i].x, a[i].y, color, alphaA);
            ib[i] = flat(b[i].x, b[i].y, color, alphaB);
        }
        for (std::size_t i = 0; i < n; ++i) {
            const auto j = (i + 1) % n;
            triangle(ia[i], ia[j], ib[j]);
            triangle(ia[i], ib[j], ib[i]);
        }
    }

    // Anti-aliased rounded rectangle: a fan over the 0.5px-inset outline plus a 1px alpha fringe.
    void fillRoundedRgba(const Rect &rect, float radius, const Rgba &color) {
        if (color.a <= 0 || rect.w <= 0 || rect.h <= 0)
            return;
        const int segments = segmentsFor(radius);
        const auto inner = path(rect, radius, .5f, segments);
        const auto outer = path(rect, radius, -.5f, segments);
        const auto centre = flat(rect.x + rect.w * .5f, rect.y + rect.h * .5f, color);
        std::vector<std::uint32_t> ring(inner.size());
        for (std::size_t i = 0; i < inner.size(); ++i)
            ring[i] = flat(inner[i].x, inner[i].y, color);
        for (std::size_t i = 0; i < inner.size(); ++i)
            triangle(centre, ring[i], ring[(i + 1) % inner.size()]);
        strip(outer, 0, inner, 1, color);
    }

    void ringRoundedRgba(const Rect &rect, float radius, float thickness, const Rgba &color) {
        if (color.a <= 0 || thickness <= 0)
            return;
        const int segments = segmentsFor(radius);
        const auto l0 = path(rect, radius, -.5f, segments);
        const auto l1 = path(rect, radius, .5f, segments);
        const auto l2 = path(rect, radius, thickness - .5f, segments);
        const auto l3 = path(rect, radius, thickness + .5f, segments);
        strip(l0, 0, l1, 1, color);
        strip(l1, 1, l2, 1, color);
        strip(l2, 1, l3, 0, color);
    }

    void circleRgba(float cx, float cy, float radius, const Rgba &color) {
        fillRoundedRgba({cx - radius, cy - radius, radius * 2, radius * 2}, radius, color);
    }

    void lineRgba(float x0, float y0, float x1, float y1, float thickness, const Rgba &color) {
        const float dx = x1 - x0, dy = y1 - y0;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length <= 0)
            return;
        const float nx = -dy / length * thickness * .5f, ny = dx / length * thickness * .5f;
        const auto a = flat(x0 + nx, y0 + ny, color), b = flat(x1 + nx, y1 + ny, color),
                   c = flat(x1 - nx, y1 - ny, color), d = flat(x0 - nx, y0 - ny, color);
        triangle(a, b, c);
        triangle(a, c, d);
    }

    // Draws text with the left edge of its first line box at `x` and the top at `y`.
    void textRgba(const std::string &text, int pixelSize, float x, float y, const Rgba &color,
                  UiFont *face = nullptr) {
        UiFont &glyphs = face ? *face : font;
        const float ascent = std::round(glyphs.ascent(pixelSize));
        float pen = x;
        const float baseline = std::round(y + ascent);
        for (std::size_t i = 0; i < text.size();) {
            const auto codepoint = nextCodepoint(text, i);
            if (codepoint == '\n')
                continue;
            const auto &glyph = glyphs.glyph(codepoint, pixelSize);
            if (glyph.width > 0) {
                const auto uv = glyphs.atlas().uv(glyph.texels);
                const float gx = std::round(pen + glyph.xOffset);
                const float gy = baseline + glyph.yOffset;
                textured({gx, gy, glyph.width, glyph.height}, uv, color);
            }
            pen += glyph.advance;
        }
    }

    void fillRounded(const Rect &rect, float radius, const Color &color) override {
        fillRoundedRgba(rect, radius, linear(color, 1));
    }
    void ringRounded(const Rect &rect, float radius, float thickness, const Color &color) override {
        ringRoundedRgba(rect, radius, thickness, linear(color, 1));
    }
    void circle(float centerX, float centerY, float radius, const Color &color) override {
        circleRgba(centerX, centerY, radius, linear(color, 1));
    }
    void line(float x0, float y0, float x1, float y1, float thickness,
              const Color &color) override {
        lineRgba(x0, y0, x1, y1, thickness, linear(color, 1));
    }
    void text(const std::string &value, int pixelSize, float x, float y,
              const Color &color) override {
        textRgba(value, pixelSize, x, y, linear(color, 1));
    }
    void textFace(const std::string &value, int pixelSize, float x, float y, const Color &color,
                  UiFont &face) override {
        textRgba(value, pixelSize, x, y, linear(color, 1), &face);
    }
    void image(const std::string &texture, const Rect &rect, const Color &tintColor) override {
        if (const auto *entry = font.findImage(texture); entry && entry->valid)
            textured(rect, font.atlas().uv(entry->texels), linear(tintColor, 1));
        else
            fillRoundedRgba(
                rect, 0,
                linear({tintColor[0], tintColor[1], tintColor[2], tintColor[3] * .25f}, 1));
    }
};

Color tint(const Color &color, float opacity) {
    return {color[0], color[1], color[2], std::clamp(color[3] * opacity, 0.0f, 1.0f)};
}

struct Frame {
    UiManager::Instance &instance;
    UiCanvas &painter;
    UiFont &font;
    bool hoverHere = false;
    int hover = -1, pressed = -1, focus = -1;
    bool focusVisible = false;
    std::optional<Rect> clip; // pixels: the intersection of the clipping ancestors' rectangles
};

// Intersection of `clip` (nullopt = unclipped) with `bounds`.
std::optional<Rect> intersectClip(const std::optional<Rect> &clip, const Rect &bounds) {
    if (!clip)
        return bounds;
    const float left = std::max(clip->x, bounds.x), top = std::max(clip->y, bounds.y);
    const float right = std::min(clip->right(), bounds.right());
    const float bottom = std::min(clip->bottom(), bounds.bottom());
    return Rect{left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

std::vector<UiVertex> clipAgainstEdge(const std::vector<UiVertex> &in, bool vertical, float edge,
                                      bool keepGreater) {
    const auto coord = [vertical](const UiVertex &v) { return vertical ? v.y : v.x; };
    const auto inside = [&](const UiVertex &v) {
        return keepGreater ? coord(v) >= edge : coord(v) <= edge;
    };
    std::vector<UiVertex> out;
    if (in.empty())
        return out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const UiVertex &current = in[i];
        const UiVertex &previous = in[(i + in.size() - 1) % in.size()];
        const bool currentInside = inside(current), previousInside = inside(previous);
        if (currentInside != previousInside) {
            const float t = (edge - coord(previous)) / (coord(current) - coord(previous));
            out.push_back({previous.x + (current.x - previous.x) * t,
                           previous.y + (current.y - previous.y) * t,
                           previous.u + (current.u - previous.u) * t,
                           previous.v + (current.v - previous.v) * t,
                           previous.r + (current.r - previous.r) * t,
                           previous.g + (current.g - previous.g) * t,
                           previous.b + (current.b - previous.b) * t,
                           previous.a + (current.a - previous.a) * t});
        }
        if (currentInside)
            out.push_back(current);
    }
    return out;
}

Rect scaled(const Rect &r, float s) {
    return {r.x * s, r.y * s, r.w * s, r.h * s};
}

void drawText(UiCanvas &canvas, UiFont &font, const std::string &text, const WidgetProps &props,
              const Rect &rect, float scale, const Color &color, Justify justify, bool wrap,
              float wrapWidth) {
    if (text.empty())
        return;
    const int px = UiFont::clampPixelSize(props.fontSize * scale);
    const float limit = wrap ? (wrapWidth > 0 ? wrapWidth * scale : rect.w) : 0;
    const auto lines = font.wrap(text, px, limit);
    const float lineHeight = font.lineHeight(px);
    const float total = lineHeight * static_cast<float>(lines.size());
    float y = std::round(rect.y + (rect.h - total) * .5f);
    for (const auto &line : lines) {
        const float width = font.measure(line, px);
        float x = rect.x;
        if (justify == Justify::Center)
            x = rect.x + (rect.w - width) * .5f;
        else if (justify == Justify::Right)
            x = rect.right() - width;
        canvas.text(line, px, std::round(x), y, color);
        y += lineHeight;
    }
}

// Rich Text: the plain text is wrapped and aligned like drawText; each line is drawn in segments
// so a run's colour applies to its own characters. Bold and italic are parsed but not drawn yet
// (no bold/italic faces until the font family assets of item 3). Invalid markup draws as raw text.
// Rich Text lines: the plain text is wrapped in the regular face (like drawText), then each line
// is cut into segments by run; a segment is measured and drawn in its own face (bold/italic).
struct RichSegment {
    std::string text;
    UiFont *face = nullptr;
    float width = 0;
    const RichTextRun *run = nullptr;
};
struct RichLine {
    std::vector<RichSegment> segments;
    float width = 0;
};

// Parsed runs; invalid markup becomes one plain run so it is shown raw, as drawText would.
std::vector<RichTextRun> richRunsFor(const std::string &markup) {
    const auto parsed = parseRichText(markup);
    if (parsed.ok())
        return parsed.runs;
    RichTextRun raw;
    raw.text = markup;
    return {raw};
}

std::vector<RichLine> richLines(UiFont &font, const std::vector<RichTextRun> &runs,
                                const std::string &plain, int px, float limit) {
    std::vector<RichLine> result;
    const auto lines = font.wrap(plain, px, limit);
    std::size_t cursor = 0;
    for (const auto &line : lines) {
        std::size_t begin = plain.find(line, cursor);
        if (begin == std::string::npos)
            begin = cursor;
        const std::size_t end = begin + line.size();
        cursor = end;
        RichLine out;
        std::size_t runStart = 0;
        for (const auto &run : runs) {
            const std::size_t runEnd = runStart + run.text.size();
            const std::size_t from = std::max(begin, runStart), to = std::min(end, runEnd);
            if (from < to) {
                RichSegment segment;
                segment.text = plain.substr(from, to - from);
                segment.face = &font.face(run.bold, run.italic);
                segment.width = segment.face->measure(segment.text, px);
                segment.run = &run;
                out.width += segment.width;
                out.segments.push_back(std::move(segment));
            }
            runStart = runEnd;
        }
        result.push_back(std::move(out));
    }
    return result;
}

std::string richPlain(const std::vector<RichTextRun> &runs) {
    std::string plain;
    for (const auto &run : runs)
        plain += run.text;
    return plain;
}

} // namespace

Vec2 measureRichTextBlock(UiFont &font, const std::string &markup, float fontSize, float wrapWidth,
                          float scale) {
    const auto runs = richRunsFor(markup);
    const int px = UiFont::clampPixelSize(fontSize * scale);
    const auto lines = richLines(font, runs, richPlain(runs), px, wrapWidth * scale);
    float width = 0;
    for (const auto &line : lines)
        width = std::max(width, line.width);
    return {width / scale, font.lineHeight(px) * static_cast<float>(lines.size()) / scale};
}

namespace {

// Rich Text: lines are wrapped and aligned like drawText; each run is drawn in its own colour and
// face (bold/italic). Invalid markup draws as raw text.
void drawRichText(UiCanvas &canvas, UiFont &font, const std::string &markup,
                  const WidgetProps &props, const Rect &rect, float scale, const Color &color,
                  float opacity, Justify justify, bool wrap, float wrapWidth) {
    const auto runs = richRunsFor(markup);
    const std::string plain = richPlain(runs);
    if (plain.empty())
        return;
    const int px = UiFont::clampPixelSize(props.fontSize * scale);
    const float limit = wrap ? (wrapWidth > 0 ? wrapWidth * scale : rect.w) : 0;
    const auto lines = richLines(font, runs, plain, px, limit);
    const float lineHeight = font.lineHeight(px);
    const float total = lineHeight * static_cast<float>(lines.size());
    float y = std::round(rect.y + (rect.h - total) * .5f);
    for (const auto &line : lines) {
        float x = rect.x;
        if (justify == Justify::Center)
            x = rect.x + (rect.w - line.width) * .5f;
        else if (justify == Justify::Right)
            x = rect.right() - line.width;
        for (const auto &segment : line.segments) {
            const Color segmentColor =
                segment.run->color ? tint(*segment.run->color, opacity) : color;
            canvas.textFace(segment.text, px, std::round(x), y, segmentColor, *segment.face);
            x += segment.width;
        }
        y += lineHeight;
    }
}

void drawNode(Frame &f, int index, float opacity);

void drawChildren(Frame &f, int index, float opacity) {
    for (const int child : drawOrder(f.instance.tree, index))
        drawNode(f, child, opacity);
}

void drawNode(Frame &f, int index, float opacity) {
    const auto &node = f.instance.tree.nodes[static_cast<std::size_t>(index)];
    const auto &p = node.props;
    if (!node.shown || p.visibility == Visibility::Collapsed || p.visibility == Visibility::Hidden)
        return;
    opacity *= p.renderOpacity;
    if (opacity <= 0)
        return;
    const float s = f.instance.scale;
    const Rect r = scaled(node.rect, s);
    auto &painter = f.painter;
    // The node's world transform (its own and its ancestors') in pixels: the translation is in
    // layout units, so it scales with the DPI factor; the linear part does not.
    const RenderTransform pixels{node.world.a, node.world.b,     node.world.c,
                                 node.world.d, node.world.e * s, node.world.f * s};
    painter.setTransform(pixels);
    painter.setClip(f.clip);
    const bool isHover = f.hoverHere && f.hover == index;
    const bool isPressed = f.pressed == index;
    const bool isFocus = f.focusVisible && f.focus == index;
    const float dim = p.enabled ? 1.0f : .45f;
    switch (p.type) {
    case WidgetType::EditableText:
    case WidgetType::EditableTextBox: {
        // Background (box only), selection, caret, then the text. The caret blinks once a second.
        Rect content = r;
        if (p.type == WidgetType::EditableTextBox) {
            painter.fillRounded(r, p.cornerRadius * s, tint(p.brushColor, opacity));
            content = {r.x + p.padding[0] * s, r.y + p.padding[1] * s,
                       std::max(0.0f, r.w - (p.padding[0] + p.padding[2]) * s),
                       std::max(0.0f, r.h - (p.padding[1] + p.padding[3]) * s)};
        }
        if (f.focus == index) {
            const int px = UiFont::clampPixelSize(p.fontSize * s);
            const float lineHeight = f.font.lineHeight(px);
            const float y = std::round(content.y + (content.h - lineHeight) * .5f);
            // The edit state is the caret and selection kept by the runtime for this widget.
            std::size_t caret = p.text.size(), anchor = p.text.size();
            if (const auto found = f.instance.textEdits.find(p.name);
                found != f.instance.textEdits.end() && found->second.text == p.text) {
                caret = found->second.caret;
                anchor = found->second.anchor;
            }
            const std::size_t first = std::min(caret, anchor), last = std::max(caret, anchor);
            if (first != last) {
                const float x1 = content.x + f.font.measure(p.text.substr(0, first), px);
                const float x2 = content.x + f.font.measure(p.text.substr(0, last), px);
                painter.fillRounded({x1, y, x2 - x1, lineHeight}, 0,
                                    tint(p.focusColor, opacity * .35f));
            }
            if (std::fmod(f.instance.animationSeconds, 1.0f) < .6f) {
                const float cx = content.x + f.font.measure(p.text.substr(0, caret), px);
                painter.fillRounded({cx, y, std::max(1.0f, 2 * s), lineHeight}, 0,
                                    tint(p.color, opacity));
            }
        }
        if (p.text.empty() && !p.hintText.empty())
            drawText(painter, f.font, p.hintText, p, content, s,
                     tint({p.color[0], p.color[1], p.color[2], p.color[3] * .4f}, opacity),
                     Justify::Left, false, 0);
        drawText(painter, f.font, p.text, p, content, s, tint(p.color, opacity), Justify::Left,
                 false, 0);
        break;
    }
    case WidgetType::Throbber: {
        // A ring of dots; the head dot runs around and the dots behind it fade out.
        const int pieces = std::max(3, p.throbberPieces);
        const float cx = r.x + r.w * .5f, cy = r.y + r.h * .5f;
        const float ring = std::min(r.w, r.h) * .5f * .8f;
        const float dot = std::max(1.0f, std::min(r.w, r.h) * .09f);
        const float head = std::fmod(f.instance.animationSeconds * p.throbberSpeed * pieces,
                                     static_cast<float>(pieces));
        const float tau = 6.28318530718f;
        for (int i = 0; i < pieces; ++i) {
            const float behind =
                std::fmod(head - static_cast<float>(i) + static_cast<float>(pieces),
                          static_cast<float>(pieces));
            const float alpha = 1.0f - .85f * behind / static_cast<float>(pieces);
            const float angle = tau * static_cast<float>(i) / static_cast<float>(pieces);
            painter.circle(cx + std::cos(angle) * ring, cy + std::sin(angle) * ring, dot,
                           tint(p.color, opacity * alpha));
        }
        break;
    }
    case WidgetType::ScrollBox: {
        // Scrollbar along the scroll axis, shown only when the content overflows.
        const bool vertical = p.scrollVertical;
        const float viewport = vertical ? node.rect.h : node.rect.w;
        const float maxOffset = node.scrollExtent - viewport;
        const float thickness = p.scrollBarThickness * s;
        if (maxOffset > 0 && thickness > 0) {
            const float length = vertical ? r.h : r.w;
            const Rect track = vertical ? Rect{r.right() - thickness, r.y, thickness, r.h}
                                        : Rect{r.x, r.bottom() - thickness, r.w, thickness};
            const float thumbLength =
                std::clamp(length * viewport / node.scrollExtent, std::min(length, 24 * s), length);
            const float position =
                (length - thumbLength) * std::clamp(node.scrollOffset / maxOffset, 0.0f, 1.0f);
            const Rect thumb = vertical ? Rect{track.x, track.y + position, thickness, thumbLength}
                                        : Rect{track.x + position, track.y, thumbLength, thickness};
            painter.fillRounded(track, thickness * .5f, tint(p.scrollTrackColor, opacity));
            painter.fillRounded(thumb, thickness * .5f, tint(p.scrollBarColor, opacity));
        }
        break;
    }
    case WidgetType::Border:
        painter.fillRounded(r, p.cornerRadius * s, tint(p.brushColor, opacity));
        if (p.outlineThickness > 0)
            painter.ringRounded(r, p.cornerRadius * s, std::max(1.0f, p.outlineThickness * s),
                                tint(p.outlineColor, opacity));
        break;
    case WidgetType::Button: {
        const Color &background = !p.enabled  ? p.disabledColor
                                  : isPressed ? p.pressedColor
                                  : isHover   ? p.hoveredColor
                                              : p.normalColor;
        painter.fillRounded(r, p.cornerRadius * s, tint(background, opacity));
        painter.ringRounded(r, p.cornerRadius * s, std::max(1.0f, s),
                            tint({1, 1, 1, .07f}, opacity));
        if (isFocus)
            painter.ringRounded({r.x - 2 * s, r.y - 2 * s, r.w + 4 * s, r.h + 4 * s},
                                p.cornerRadius * s + 2 * s, std::max(2.0f, 2 * s),
                                tint(p.focusColor, opacity));
        break;
    }
    case WidgetType::Text:
        drawText(painter, f.font, node.displayText, p, r, s, tint(p.color, opacity),
                 p.justification, p.wrap, p.wrapWidth);
        break;
    case WidgetType::RichText:
        drawRichText(painter, f.font, node.displayText, p, r, s, tint(p.color, opacity), opacity,
                     p.justification, p.wrap, p.wrapWidth);
        break;
    case WidgetType::Image:
        painter.image(p.texture, r, tint(p.color, opacity));
        break;
    case WidgetType::Slider: {
        const float handle = sliderHandleRadius * s * (isHover || isPressed ? 1.15f : 1.0f);
        const float left = r.x + sliderHandleRadius * s, right = r.right() - sliderHandleRadius * s;
        const float cy = r.y + r.h * .5f;
        const float range = p.maxValue - p.minValue;
        const float t = range > 0 ? std::clamp((p.value - p.minValue) / range, 0.0f, 1.0f) : 0;
        const float x = left + (right - left) * t;
        const float track = sliderTrackHeight * s;
        painter.fillRounded({left, cy - track * .5f, right - left, track}, track * .5f,
                            tint(p.trackColor, opacity * dim));
        painter.fillRounded({left, cy - track * .5f, x - left, track}, track * .5f,
                            tint(p.fillColor, opacity * dim));
        painter.circle(x, cy, handle, tint({.96f, .97f, 1, 1}, opacity * dim));
        if (isFocus)
            painter.ringRounded({x - handle - 3 * s, cy - handle - 3 * s, (handle + 3 * s) * 2,
                                 (handle + 3 * s) * 2},
                                handle + 3 * s, std::max(2.0f, 2 * s), tint(p.focusColor, opacity));
        break;
    }
    case WidgetType::ProgressBar: {
        const float radius = p.cornerRadius * s;
        painter.fillRounded(r, radius, tint(p.trackColor, opacity));
        const float t = std::clamp(p.value, 0.0f, 1.0f);
        if (t > 0)
            painter.fillRounded({r.x, r.y, std::max(r.h, r.w * t), r.h}, radius,
                                tint(p.fillColor, opacity));
        break;
    }
    case WidgetType::CheckBox: {
        const float box = std::max(16.0f, p.fontSize * 1.15f) * s;
        const Rect boxRect{r.x, r.y + (r.h - box) * .5f, box, box};
        const float radius = 5 * s;
        painter.fillRounded(boxRect, radius,
                            tint(p.checked ? p.fillColor : p.trackColor, opacity * dim));
        painter.ringRounded(boxRect, radius, std::max(1.0f, s),
                            tint({1, 1, 1, isHover ? .35f : .12f}, opacity * dim));
        if (p.checked) {
            const Color mark = tint({.04f, .06f, .1f, 1}, opacity * dim);
            const float u = box;
            painter.line(boxRect.x + u * .26f, boxRect.y + u * .52f, boxRect.x + u * .44f,
                         boxRect.y + u * .70f, std::max(2.0f, 2.2f * s), mark);
            painter.line(boxRect.x + u * .44f, boxRect.y + u * .70f, boxRect.x + u * .76f,
                         boxRect.y + u * .32f, std::max(2.0f, 2.2f * s), mark);
        }
        if (isFocus)
            painter.ringRounded({boxRect.x - 3 * s, boxRect.y - 3 * s, box + 6 * s, box + 6 * s},
                                radius + 3 * s, std::max(2.0f, 2 * s), tint(p.focusColor, opacity));
        drawText(painter, f.font, node.displayText, p,
                 {boxRect.right() + 10 * s, r.y, r.w - box - 10 * s, r.h}, s,
                 tint(p.color, opacity * dim), Justify::Left, false, 0);
        break;
    }
    case WidgetType::ComboBox: {
        painter.fillRounded(
            r, p.cornerRadius * s,
            tint(isHover || isPressed ? p.hoveredColor : p.normalColor, opacity * dim));
        painter.ringRounded(r, p.cornerRadius * s, std::max(1.0f, s),
                            tint({1, 1, 1, .08f}, opacity));
        if (isFocus)
            painter.ringRounded({r.x - 2 * s, r.y - 2 * s, r.w + 4 * s, r.h + 4 * s},
                                p.cornerRadius * s + 2 * s, std::max(2.0f, 2 * s),
                                tint(p.focusColor, opacity));
        const std::string label =
            p.options.empty() ? std::string()
                              : p.options[static_cast<std::size_t>(std::clamp(
                                    p.selectedIndex, 0, static_cast<int>(p.options.size()) - 1))];
        drawText(painter, f.font, label, p, {r.x + 14 * s, r.y, r.w - 14 * s - 30 * s, r.h}, s,
                 tint(p.color, opacity * dim), Justify::Left, false, 0);
        const float ax = r.right() - 20 * s, ay = r.y + r.h * .5f, half = 5 * s;
        const Color chevron = tint({p.color[0], p.color[1], p.color[2], .75f}, opacity * dim);
        painter.line(ax - half, ay - half * .45f, ax, ay + half * .55f, std::max(1.5f, 1.8f * s),
                     chevron);
        painter.line(ax, ay + half * .55f, ax + half, ay - half * .45f, std::max(1.5f, 1.8f * s),
                     chevron);
        break;
    }
    default:
        break;
    }
    // Children clip to this widget's rectangle when it asks for it. The axis-aligned bounds of
    // the transformed rectangle are used: exact for unrotated widgets.
    const auto savedClip = f.clip;
    if (p.clipToBounds) {
        const Vec2 corners[] = {pixels.apply({r.x, r.y}), pixels.apply({r.right(), r.y}),
                                pixels.apply({r.right(), r.bottom()}),
                                pixels.apply({r.x, r.bottom()})};
        float left = corners[0].x, top = corners[0].y, right = left, bottom = top;
        for (const Vec2 &c : corners) {
            left = std::min(left, c.x);
            right = std::max(right, c.x);
            top = std::min(top, c.y);
            bottom = std::max(bottom, c.y);
        }
        f.clip = intersectClip(f.clip, {left, top, right - left, bottom - top});
    }
    drawChildren(f, index, opacity);
    f.clip = savedClip;
}

} // namespace

std::vector<UiVertex> clipPolygonToRect(const std::vector<UiVertex> &polygon, const Rect &rect) {
    auto result = clipAgainstEdge(polygon, false, rect.x, true);
    result = clipAgainstEdge(result, false, rect.right(), false);
    result = clipAgainstEdge(result, true, rect.y, true);
    return clipAgainstEdge(result, true, rect.bottom(), false);
}

void UiManager::draw(UiDrawList &list) {
    auto &font = *fontPtr;
    GeometryCanvas canvas(list, font, font.atlas().uv(font.atlas().white()));
    draw(canvas);
}

void UiManager::draw(UiCanvas &painter) {
    auto &font = *fontPtr;
    for (const auto &handle : order) {
        auto *instance = find(handle);
        if (!instance || !instance->inViewport || instance->tree.nodes.empty())
            continue;
        Frame frame{*instance,
                    painter,
                    font,
                    handle == hoverHandle,
                    hoverNode,
                    handle == pressedHandle ? pressedNode : -1,
                    handle == focusHandle ? focusNode : -1,
                    focusVisible};
        // Draw a hover only while the pointer is actually over this instance.
        drawNode(frame, 0, 1.0f);
    }
    // The open Combo Box popup floats above every widget.
    if (auto *instance = find(popupHandle);
        instance && popupNode >= 0 &&
        static_cast<std::size_t>(popupNode) < instance->tree.nodes.size()) {
        const auto &node = instance->tree.nodes[static_cast<std::size_t>(popupNode)];
        const auto &p = node.props;
        const float s = instance->scale;
        const Rect rect = scaled(comboPopupRect(node, instance->layoutViewport), s);
        painter.fillRounded({rect.x - s, rect.y - s, rect.w + 2 * s, rect.h + 2 * s}, 8 * s,
                            tint({0, 0, 0, .35f}, 1));
        painter.fillRounded(rect, 7 * s, tint({.09f, .10f, .14f, .98f}, 1));
        painter.ringRounded(rect, 7 * s, std::max(1.0f, s), tint({1, 1, 1, .12f}, 1));
        const float itemHeight = comboItemHeight(p) * s;
        for (std::size_t i = 0; i < p.options.size(); ++i) {
            const Rect item{rect.x + comboPopupPadding * s,
                            rect.y + comboPopupPadding * s + itemHeight * static_cast<float>(i),
                            rect.w - comboPopupPadding * 2 * s, itemHeight};
            const bool selected = static_cast<int>(i) == p.selectedIndex;
            if (static_cast<int>(i) == popupHighlight)
                painter.fillRounded(item, 5 * s, tint(p.hoveredColor, 1));
            drawText(painter, font, p.options[i], p,
                     {item.x + 10 * s, item.y, item.w - 20 * s, item.h}, s,
                     tint(selected ? p.focusColor : p.color, 1), Justify::Left, false, 0);
        }
    }
}

} // namespace fps::ui
