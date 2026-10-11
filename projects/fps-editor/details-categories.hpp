#pragma once

// Details panel categories (vertical icon tab strip) and the section-to-category mapping.

#include <string_view>

namespace fps::editor::ui {

// 0 shows every section.
enum DetailCategory {
    DetailAll,
    DetailObject,
    DetailRender,
    DetailPhysics,
    DetailWorld,
    DetailGameplay,
    DetailCount
};

constexpr int sectionCategory(std::string_view label) {
    const auto starts = [&](std::string_view prefix) {
        return label.substr(0, prefix.size()) == prefix;
    };
    if (starts("World Settings"))
        return DetailWorld;
    if (starts("Rendering") || starts("Light"))
        return DetailRender;
    if (starts("Collision") || starts("Physical Material") || starts("Destructible") ||
        starts("Explosive"))
        return DetailPhysics;
    if (starts("Gameplay") || starts("Sound Emitter") || starts("Advanced"))
        return DetailGameplay;
    return DetailObject;
}

constexpr bool sectionVisible(int activeCategory, int sectionCategoryId) {
    return activeCategory == DetailAll || activeCategory == sectionCategoryId;
}

} // namespace fps::editor::ui
