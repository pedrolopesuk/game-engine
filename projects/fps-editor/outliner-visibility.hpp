#pragma once

// Editor-session Outliner toggles (ADR 0061): the eye hides an actor (and its children) in the
// editor viewport, the lock makes it unselectable by viewport picking. Neither is written to the
// scene file and neither affects Play.

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace fps::editor {

struct OutlinerVisibility {
    std::unordered_set<std::uint64_t> hidden;
    std::unordered_set<std::uint64_t> locked;

    static bool toggle(std::unordered_set<std::uint64_t> &set, std::uint64_t id) {
        if (set.erase(id) > 0)
            return false;
        set.insert(id);
        return true;
    }

    // True when `id` or any ancestor is in `set`.
    static bool inherited(const std::unordered_set<std::uint64_t> &set,
                          const std::vector<scene::Entity> &entities, std::uint64_t id) {
        for (std::size_t depth = 0; id != 0 && depth < entities.size() + 1; ++depth) {
            if (set.count(id) > 0)
                return true;
            const auto found = std::find_if(entities.begin(), entities.end(),
                                            [&](const scene::Entity &e) { return e.id == id; });
            if (found == entities.end())
                return false;
            id = found->parent;
        }
        return false;
    }

    bool isHidden(const std::vector<scene::Entity> &entities, std::uint64_t id) const {
        return inherited(hidden, entities, id);
    }
    bool isLocked(const std::vector<scene::Entity> &entities, std::uint64_t id) const {
        return inherited(locked, entities, id);
    }

    // Render list for the editor viewport: hidden actors lose their mesh and light.
    void applyToRender(std::vector<scene::Entity> &entities) const {
        if (hidden.empty())
            return;
        const auto reference = entities;
        for (auto &entity : entities)
            if (isHidden(reference, entity.id)) {
                entity.mesh = false;
                entity.light.reset();
            }
    }

    // Entities viewport picking may hit: not hidden, not locked.
    std::vector<scene::Entity> pickable(const std::vector<scene::Entity> &entities) const {
        if (hidden.empty() && locked.empty())
            return entities;
        std::vector<scene::Entity> result;
        for (const auto &entity : entities)
            if (!isHidden(entities, entity.id) && !isLocked(entities, entity.id))
                result.push_back(entity);
        return result;
    }
};

} // namespace fps::editor
