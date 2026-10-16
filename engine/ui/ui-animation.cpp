#include "engine/ui/ui-animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace fps::ui {

namespace {
constexpr std::string_view trackNames[animTrackCount] = {
    "opacity", "translation-x", "translation-y", "scale-x",
    "scale-y", "angle",         "tint",          "visibility"};
constexpr std::string_view easingNames[] = {"linear", "ease-in", "ease-out", "ease-in-out"};
} // namespace

std::string_view animTrackName(AnimTrack track) noexcept {
    return trackNames[static_cast<int>(track)];
}

std::optional<AnimTrack> parseAnimTrack(std::string_view name) noexcept {
    for (int i = 0; i < animTrackCount; ++i)
        if (trackNames[i] == name)
            return static_cast<AnimTrack>(i);
    return std::nullopt;
}

int animTrackValueCount(AnimTrack track) noexcept {
    return track == AnimTrack::Tint ? 4 : 1;
}

std::string_view animEasingName(AnimEasing easing) noexcept {
    return easingNames[static_cast<int>(easing)];
}

std::optional<AnimEasing> parseAnimEasing(std::string_view name) noexcept {
    for (int i = 0; i < 4; ++i)
        if (easingNames[i] == name)
            return static_cast<AnimEasing>(i);
    return std::nullopt;
}

float applyAnimEasing(AnimEasing easing, float t) noexcept {
    t = std::clamp(t, 0.f, 1.f);
    switch (easing) {
    case AnimEasing::Linear:
        return t;
    case AnimEasing::EaseIn:
        return t * t;
    case AnimEasing::EaseOut:
        return 1.f - (1.f - t) * (1.f - t);
    case AnimEasing::EaseInOut:
        return t < .5f ? 2.f * t * t : 1.f - std::pow(-2.f * t + 2.f, 2.f) / 2.f;
    }
    return t;
}

std::array<float, 4> sampleAnimTrack(const AnimTrackData &track, float time) {
    const auto &keys = track.keys;
    if (keys.empty())
        return {};
    if (time <= keys.front().time)
        return keys.front().value;
    if (time >= keys.back().time)
        return keys.back().value;
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
        const AnimKey &a = keys[i];
        const AnimKey &b = keys[i + 1];
        if (time >= b.time)
            continue;
        if (track.track == AnimTrack::Visibility)
            return a.value;
        const float span = b.time - a.time;
        const float progress = span > 0 ? (time - a.time) / span : 1.f;
        const float eased = applyAnimEasing(a.easing, progress);
        std::array<float, 4> out{};
        for (std::size_t j = 0; j < 4; ++j)
            out[j] = a.value[j] + (b.value[j] - a.value[j]) * eased;
        return out;
    }
    return keys.back().value;
}

void setAnimKey(AnimTrackData &track, const AnimKey &key) {
    auto found = std::find_if(track.keys.begin(), track.keys.end(),
                              [&](const AnimKey &existing) { return existing.time == key.time; });
    if (found != track.keys.end())
        *found = key;
    else
        track.keys.push_back(key);
    std::sort(track.keys.begin(), track.keys.end(),
              [](const AnimKey &a, const AnimKey &b) { return a.time < b.time; });
}

std::optional<std::size_t> moveAnimKey(AnimTrackData &track, std::size_t index, float time) {
    if (index >= track.keys.size())
        return std::nullopt;
    for (std::size_t i = 0; i < track.keys.size(); ++i)
        if (i != index && track.keys[i].time == time)
            return std::nullopt;
    AnimKey moved = track.keys[index];
    moved.time = time;
    track.keys.erase(track.keys.begin() + static_cast<std::ptrdiff_t>(index));
    const auto position =
        std::upper_bound(track.keys.begin(), track.keys.end(), time,
                         [](float value, const AnimKey &key) { return value < key.time; });
    const auto newIndex = static_cast<std::size_t>(position - track.keys.begin());
    track.keys.insert(position, moved);
    return newIndex;
}

void removeAnimKey(AnimTrackData &track, std::size_t index) {
    if (index < track.keys.size())
        track.keys.erase(track.keys.begin() + static_cast<std::ptrdiff_t>(index));
}

} // namespace fps::ui
