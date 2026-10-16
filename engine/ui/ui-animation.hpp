#pragma once

// Widget animations (ADR 0063, part 11). An animation is a named list of tracks; each track drives
// one render property of one widget in the blueprint through keyframes. Pure data and sampling: no
// renderer or script types. The runtime (ui-runtime.cpp) plays animations and writes sampled values
// into the widgets it draws.
//
// Tracks: opacity, translation-x, translation-y, scale-x, scale-y, angle (one value each), tint
// (r g b a, drives the widget's `color`), visibility (0 Visible .. 4 SelfHitTestInvisible; held
// between keys, never blended). Scalar tracks blend between keys with the easing of the earlier
// key.

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

enum class AnimTrack : int {
    Opacity,
    TranslationX,
    TranslationY,
    ScaleX,
    ScaleY,
    Angle,
    Tint,
    Visibility
};
inline constexpr int animTrackCount = 8;

enum class AnimEasing : int { Linear, EaseIn, EaseOut, EaseInOut };

struct AnimKey {
    float time = 0;                         // seconds from the start of the animation
    std::array<float, 4> value{};           // [0] for scalar tracks, all four for tint
    AnimEasing easing = AnimEasing::Linear; // of the segment that starts at this key
    bool operator==(const AnimKey &) const = default;
};

struct AnimTrackData {
    std::string widget;
    AnimTrack track = AnimTrack::Opacity;
    std::vector<AnimKey> keys; // strictly increasing times
    bool operator==(const AnimTrackData &) const = default;
};

struct WidgetAnimation {
    std::string name;
    float duration = 1; // seconds
    std::vector<AnimTrackData> tracks;
    bool operator==(const WidgetAnimation &) const = default;
};

std::string_view animTrackName(AnimTrack track) noexcept;
std::optional<AnimTrack> parseAnimTrack(std::string_view name) noexcept;
// Tint keys carry four values; every other track carries one.
int animTrackValueCount(AnimTrack track) noexcept;
std::string_view animEasingName(AnimEasing easing) noexcept;
std::optional<AnimEasing> parseAnimEasing(std::string_view name) noexcept;

// Maps linear progress t in [0, 1] through the easing curve.
float applyAnimEasing(AnimEasing easing, float t) noexcept;

// The track's value at `time`, clamped to the first and last key. Visibility holds the earlier key.
std::array<float, 4> sampleAnimTrack(const AnimTrackData &track, float time);

// Keyframe editing for the Designer. Keys stay sorted by time with no two at the same time.
// Sets a key, replacing the one at the same time.
void setAnimKey(AnimTrackData &track, const AnimKey &key);
// Moves key `index` to `time`; returns its new index, or nullopt when another key is at `time` or
// `index` is out of range (nothing changes).
std::optional<std::size_t> moveAnimKey(AnimTrackData &track, std::size_t index, float time);
void removeAnimKey(AnimTrackData &track, std::size_t index);

} // namespace fps::ui
