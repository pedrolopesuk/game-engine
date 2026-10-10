#pragma once

// Editor context-menu scene operations (duplicate, copy/paste, rename, reset, reparent, create
// child). Pure document edits on fps::scene::Scene with no UI dependency, so menus, shortcuts and
// tests share one implementation. Callers record undo history before invoking them.

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fps::editor {

// A copied subtree. entities[0] is the root, stored with its world transform and parent 0; every
// other entry keeps its local transform and the original id of its parent inside the subtree.
struct EntityClipboard {
    std::vector<scene::Entity> entities;
    [[nodiscard]] bool empty() const noexcept {
        return entities.empty();
    }
};

// Root first, then descendants depth-first in scene order.
inline std::vector<std::uint64_t> subtree(const scene::Scene &scene, std::uint64_t root) {
    std::vector<std::uint64_t> result;
    if (!scene.find(root))
        return result;
    std::vector<std::uint64_t> stack{root};
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        result.push_back(id);
        const auto &entities = scene.entities();
        for (auto it = entities.rbegin(); it != entities.rend(); ++it)
            if (it->parent == id)
                stack.push_back(it->id);
    }
    return result;
}

inline EntityClipboard copySubtree(const scene::Scene &scene, std::uint64_t root) {
    EntityClipboard clipboard;
    for (const auto id : subtree(scene, root)) {
        auto entity = *scene.find(id);
        if (id == root) {
            entity.transform = scene.worldTransform(id);
            entity.parent = 0;
        }
        clipboard.entities.push_back(std::move(entity));
    }
    return clipboard;
}

// Valid actor names match the Inspector rule: 1-64 characters without whitespace.
inline bool validEntityName(const std::string &name) {
    return !name.empty() && name.size() <= 64 &&
           std::none_of(name.begin(), name.end(),
                        [](unsigned char character) { return std::isspace(character) != 0; });
}

// `base`, or `base_2`, `base_3`... - the first name no entity uses. Long bases are truncated so the
// result stays a valid entity name.
inline std::string uniqueEntityName(const scene::Scene &scene, std::string base) {
    if (!validEntityName(base))
        base = "Actor";
    const auto taken = [&](const std::string &candidate) {
        return std::any_of(scene.entities().begin(), scene.entities().end(),
                           [&](const scene::Entity &entity) { return entity.name == candidate; });
    };
    if (!taken(base))
        return base;
    for (int suffix = 2;; ++suffix) {
        const auto tail = "_" + std::to_string(suffix);
        const auto candidate = base.substr(0, 64 - tail.size()) + tail;
        if (!taken(candidate))
            return candidate;
    }
}

// Recreates the clipboard with fresh ids under `parent` (0 = root), moving the root by `offset`
// in world space. Returns the new root id; the scene is unchanged if anything fails.
inline std::uint64_t pasteClipboard(scene::Scene &scene, const EntityClipboard &clipboard,
                                    std::uint64_t parent, core::Vec3 offset = {}) {
    if (clipboard.empty())
        throw std::invalid_argument("clipboard is empty");
    if (parent != 0 && !scene.find(parent))
        throw std::invalid_argument("paste parent no longer exists");
    auto edited = scene;
    std::unordered_map<std::uint64_t, std::uint64_t> remap;
    for (std::size_t i = 0; i < clipboard.entities.size(); ++i) {
        const auto &source = clipboard.entities[i];
        auto transform = source.transform;
        if (i == 0) {
            transform.position.x += offset.x;
            transform.position.y += offset.y;
            transform.position.z += offset.z;
        }
        const auto id = edited.create(uniqueEntityName(edited, source.name), transform, source.mesh,
                                      source.tint, source.tiling, source.target, source.collider);
        auto *created = edited.find(id);
        created->meshAsset = source.meshAsset;
        created->textureAsset = source.textureAsset;
        created->materialAsset = source.materialAsset;
        created->gameObject = source.gameObject;
        remap[source.id] = id;
        if (i == 0) {
            if (parent != 0)
                edited.setParent(id, parent, true);
        } else {
            const auto mapped = remap.find(source.parent);
            if (mapped == remap.end())
                throw std::invalid_argument("clipboard subtree is not root-first");
            edited.setParent(id, mapped->second, false);
        }
    }
    const auto root = remap.at(clipboard.entities.front().id);
    scene = std::move(edited);
    return root;
}

// Duplicates `id` and its descendants next to the original (same parent), offset in world space.
inline std::uint64_t duplicateSubtree(scene::Scene &scene, std::uint64_t id,
                                      core::Vec3 offset = {0.5f, 0, 0}) {
    const auto *entity = scene.find(id);
    if (!entity)
        throw std::invalid_argument("entity to duplicate no longer exists");
    const auto parent = entity->parent;
    return pasteClipboard(scene, copySubtree(scene, id), parent, offset);
}

inline bool renameEntity(scene::Scene &scene, std::uint64_t id, const std::string &name) {
    auto *entity = scene.find(id);
    if (!entity || !validEntityName(name))
        return false;
    entity->name = name;
    return true;
}

// Local position/rotation to zero and scale to one.
inline void resetTransform(scene::Scene &scene, std::uint64_t id) {
    if (!scene.find(id))
        throw std::invalid_argument("entity to reset no longer exists");
    scene.setLocalTransform(id, scene::Transform{});
}

// Moves the entity to the root while keeping its world pose.
inline void unparent(scene::Scene &scene, std::uint64_t id) {
    const auto *entity = scene.find(id);
    if (!entity)
        throw std::invalid_argument("entity to unparent no longer exists");
    if (entity->parent != 0)
        scene.setParent(id, 0, true);
}

// New default cube actor parented at the origin of `parent`.
inline std::uint64_t createEmptyChild(scene::Scene &scene, std::uint64_t parent) {
    if (!scene.find(parent))
        throw std::invalid_argument("parent no longer exists");
    const auto id = scene.create(uniqueEntityName(scene, "Actor"), scene::Transform{}, true,
                                 {1, 1, 1, 1}, 1, 0);
    scene.setParent(id, parent, false);
    return id;
}

} // namespace fps::editor
