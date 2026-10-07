#pragma once

// Pure input rules shared by every numeric field in the editor, so the editor loop and tests use
// one implementation: which platform key transitions reach ImGui, and the Blender-style pointer
// wrap applied while a drag field is being dragged.

namespace fps::editor {

// Key presses reach ImGui only while a text field wants them (otherwise they drive editor and
// game shortcuts), but releases and modifier keys always do. A release dropped because the field
// committed on that key's press would leave ImGui believing the key is still held: the next text
// edit then sees Enter/Tab/Esc auto-repeat and exits immediately. Modifiers must always be known
// so Ctrl+click on a drag field turns it into a text field.
constexpr bool forwardKeyToUi(bool wantTextInput, bool pressed, bool modifier) {
    return wantTextInput || !pressed || modifier;
}

// Drag speed relative to each field's authored per-pixel speed. A plain drag is 4x the authored
// speed: authored speeds were tuned for ImGui's default, which needed ~250 px for one unit of
// location; 4x covers a typical inspector range in one wrap of the screen. Shift is precise at
// 1/10 of the plain drag. ImGui's own Shift=fast/Alt=slow tweaks are disabled on every field.
inline constexpr float dragFastMultiplier = 4.0f;
inline constexpr float dragPreciseMultiplier = 0.1f;
// ImGui's fallback when a bounded field passes speed 0 (DragSpeedDefaultRatio).
inline constexpr float dragDefaultRangeRatio = 0.01f;

constexpr float dragModifierScale(bool precise) {
    return precise ? dragFastMultiplier * dragPreciseMultiplier : dragFastMultiplier;
}

// Effective per-pixel speed handed to ImGui for an authored speed and bounds.
constexpr float dragFieldSpeed(float authoredSpeed, double minimum, double maximum, bool precise) {
    float base = authoredSpeed;
    if (base == 0 && maximum > minimum)
        base = static_cast<float>((maximum - minimum) * dragDefaultRangeRatio);
    return base * dragModifierScale(precise);
}

// Alt + click (a single left press while Alt is held) on a numeric field resets it to its
// default value; the press starts neither a drag nor text editing.
constexpr bool dragFieldResetRequested(bool alt, bool clicked) {
    return alt && clicked;
}

// Hover hint shown on every numeric drag field (U+00B7 middle dot is in the default font range).
inline constexpr const char *dragFieldHint =
    "Drag: fast \xC2\xB7 Shift+drag: precise \xC2\xB7 Double-click: type \xC2\xB7 "
    "Alt+click: reset";

// Text shown in a field whose value differs between the selected actors (ADR 0042). ASCII, as
// the editor font only carries Latin-1 glyphs.
inline constexpr const char *mixedValueText = "--";

struct DragWrap {
    bool warped = false;
    float x = 0;
    float y = 0;
    // New position minus old one; compensate pointer history by this so motion stays continuous.
    float offsetX = 0;
    float offsetY = 0;
};

namespace detail {
// Wraps one axis inside [low, high] once the pointer reaches an edge band of `margin` pixels.
constexpr float wrapAxis(float value, float low, float high, float margin) {
    const float inner = low + margin;
    const float outer = high - margin;
    const float span = outer - inner;
    if (span <= 4)
        return value;
    const auto clampInside = [&](float v) {
        return v < inner + 1 ? inner + 1 : (v > outer - 1 ? outer - 1 : v);
    };
    if (value <= inner)
        return clampInside(value + span - 2);
    if (value >= outer)
        return clampInside(value - span + 2);
    return value;
}
} // namespace detail

// Pointer (x, y) inside the client rectangle [left, right) x [top, bottom): when it reaches an
// edge band it jumps to just inside the opposite edge, keeping any overshoot.
constexpr DragWrap wrapDragPointer(float x, float y, float left, float top, float right,
                                   float bottom, float margin = 2) {
    DragWrap wrap;
    wrap.x = detail::wrapAxis(x, left, right - 1, margin);
    wrap.y = detail::wrapAxis(y, top, bottom - 1, margin);
    wrap.offsetX = wrap.x - x;
    wrap.offsetY = wrap.y - y;
    wrap.warped = wrap.offsetX != 0 || wrap.offsetY != 0;
    return wrap;
}

// A drag accumulates the offsets of every wrap; the pointer's unwrapped travel is position minus
// accumulated offset, so values follow total hand motion with no jump at a wrap.
struct DragWrapTracker {
    bool active = false;
    float startX = 0;
    float startY = 0;
    float accumulatedX = 0;
    float accumulatedY = 0;

    void begin(float x, float y) {
        active = true;
        startX = x;
        startY = y;
        accumulatedX = accumulatedY = 0;
    }
    void add(const DragWrap &wrap) {
        accumulatedX += wrap.offsetX;
        accumulatedY += wrap.offsetY;
    }
    float travelX(float x) const {
        return x - accumulatedX - startX;
    }
    float travelY(float y) const {
        return y - accumulatedY - startY;
    }
    void end() {
        *this = {};
    }
};

} // namespace fps::editor
