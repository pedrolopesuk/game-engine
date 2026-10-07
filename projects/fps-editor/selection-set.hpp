#pragma once

// Level editor multi-selection (ADR 0042): an ordered set of entity ids whose last entry is the
// primary (last clicked) entity, plus the click rules shared by the viewport and the Outliner and
// the "follow the primary" transform used when the gizmo moves the whole selection. Pure logic with
// no UI dependency so the editor loop and tests share one implementation.

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace fps::editor {

class SelectionSet {
  public:
    // Selection order; the primary is the last entry.
    [[nodiscard]] const std::vector<std::uint64_t> &ids() const noexcept {
        return ids_;
    }
    [[nodiscard]] std::uint64_t primary() const noexcept {
        return ids_.empty() ? 0 : ids_.back();
    }
    // Last plainly or Ctrl/Shift-toggled row: the fixed end of an Outliner Shift+click range.
    [[nodiscard]] std::uint64_t anchor() const noexcept {
        return anchor_;
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return ids_.size();
    }
    [[nodiscard]] bool empty() const noexcept {
        return ids_.empty();
    }
    [[nodiscard]] bool multiple() const noexcept {
        return ids_.size() > 1;
    }
    [[nodiscard]] bool contains(std::uint64_t id) const {
        return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
    }

    void clear() noexcept {
        ids_.clear();
        anchor_ = 0;
    }
    // Only `id` (0 clears).
    void selectOnly(std::uint64_t id) {
        ids_.clear();
        if (id != 0)
            ids_.push_back(id);
        anchor_ = id;
    }
    // Adds `id` as the new primary (moving it to the end when already selected).
    void add(std::uint64_t id) {
        if (id == 0)
            return;
        remove(id);
        ids_.push_back(id);
    }
    void remove(std::uint64_t id) {
        ids_.erase(std::remove(ids_.begin(), ids_.end(), id), ids_.end());
        if (anchor_ == id)
            anchor_ = primary();
    }
    // Selected -> removed (the previous entry becomes primary); otherwise added as primary.
    void toggle(std::uint64_t id) {
        if (id == 0)
            return;
        if (contains(id)) {
            remove(id);
        } else {
            add(id);
        }
        anchor_ = id;
    }
    // Makes an already selected id the primary without changing membership.
    void setPrimary(std::uint64_t id) {
        if (contains(id))
            add(id);
    }
    // Replaces the selection with every id between the anchor and `id` in `order` (the visible
    // row order), inclusive; `id` becomes primary and the anchor stays. Without a visible anchor
    // this is a plain selection of `id`.
    void selectRange(std::span<const std::uint64_t> order, std::uint64_t id) {
        const auto from = std::find(order.begin(), order.end(), anchor_);
        const auto to = std::find(order.begin(), order.end(), id);
        if (anchor_ == 0 || from == order.end() || to == order.end()) {
            selectOnly(id);
            return;
        }
        const auto anchor = anchor_;
        ids_.clear();
        const auto first = std::min(from, to);
        const auto last = std::max(from, to);
        for (auto it = first; it <= last; ++it)
            if (*it != id)
                ids_.push_back(*it);
        ids_.push_back(id);
        anchor_ = anchor;
    }
    // Drops ids that no longer exist (after undo, delete or a document reload).
    template <typename Exists> void prune(const Exists &exists) {
        ids_.erase(
            std::remove_if(ids_.begin(), ids_.end(), [&](std::uint64_t id) { return !exists(id); }),
            ids_.end());
        if (anchor_ != 0 && !exists(anchor_))
            anchor_ = primary();
    }
    // Single-selection accessor bridge: legacy code paths assign one `selected` id (create,
    // paste, console select, context menus). A different id becomes the primary: kept with the
    // rest when it is already selected, otherwise it replaces the selection; 0 clears.
    void adopt(std::uint64_t id) {
        if (id == 0) {
            clear();
        } else if (id != primary()) {
            if (contains(id))
                setPrimary(id);
            else
                selectOnly(id);
        }
    }

    // Viewport click on `hit` (0 = empty space). Plain click selects only the hit (clears on
    // empty space); Shift or Ctrl toggles the hit and leaves the selection alone on empty space.
    void viewportClick(std::uint64_t hit, bool shift, bool ctrl) {
        if (shift || ctrl) {
            toggle(hit);
        } else {
            selectOnly(hit);
        }
    }
    // Outliner row click: Ctrl toggles, Shift selects the visible range from the anchor, plain
    // click selects only the row.
    void outlinerClick(std::span<const std::uint64_t> visibleOrder, std::uint64_t row, bool shift,
                       bool ctrl) {
        if (ctrl) {
            toggle(row);
        } else if (shift) {
            selectRange(visibleOrder, row);
        } else {
            selectOnly(row);
        }
    }

  private:
    std::vector<std::uint64_t> ids_;
    std::uint64_t anchor_ = 0;
};

// Selected ids none of whose ancestors are selected, in selection order (primary last when it is
// a root). Group operations (move, delete-free edits, duplicate, copy, drop) act on these so a
// selected child is not transformed or duplicated twice through its selected parent.
inline std::vector<std::uint64_t> selectionRoots(const scene::Scene &scene,
                                                 std::span<const std::uint64_t> ids) {
    std::vector<std::uint64_t> roots;
    for (const auto id : ids) {
        const auto *entity = scene.find(id);
        if (!entity)
            continue;
        bool nested = false;
        for (auto parent = entity->parent; parent != 0 && !nested;) {
            nested = std::find(ids.begin(), ids.end(), parent) != ids.end();
            const auto *ancestor = scene.find(parent);
            parent = ancestor ? ancestor->parent : 0;
        }
        if (!nested)
            roots.push_back(id);
    }
    return roots;
}

// Applies the primary's gizmo change to another selected actor's world transform: the same
// translation, the same per-axis Euler rotation change about the actor's own pivot, and the same
// per-axis scale factor (clamped to the editor's 0.01..1000 range).
inline scene::Transform followPrimary(scene::Transform member,
                                      const scene::Transform &primaryBefore,
                                      const scene::Transform &primaryAfter) {
    member.position.x += primaryAfter.position.x - primaryBefore.position.x;
    member.position.y += primaryAfter.position.y - primaryBefore.position.y;
    member.position.z += primaryAfter.position.z - primaryBefore.position.z;
    const float *rotationBefore = &primaryBefore.rotation.x;
    const float *rotationAfter = &primaryAfter.rotation.x;
    const float *scaleBefore = &primaryBefore.scale.x;
    const float *scaleAfter = &primaryAfter.scale.x;
    float *rotation = &member.rotation.x;
    float *scale = &member.scale.x;
    for (int axis = 0; axis < 3; ++axis) {
        const float turn = rotationAfter[axis] - rotationBefore[axis];
        if (turn != 0)
            rotation[axis] = std::remainder(rotation[axis] + turn, 6.2831853f);
        if (scaleAfter[axis] != scaleBefore[axis] && scaleBefore[axis] != 0)
            scale[axis] =
                std::clamp(scale[axis] * (scaleAfter[axis] / scaleBefore[axis]), .01f, 1000.f);
    }
    return member;
}

} // namespace fps::editor
