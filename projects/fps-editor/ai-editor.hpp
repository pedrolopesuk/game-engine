#pragma once

// Pure, testable editing operations for the Behavior Tree and Blackboard asset editors (issue #78).
// These are the document-level manipulations the ImGui panels will call; they keep every edit on
// the versioned asset model so the GUI never mutates serialized text directly. No ImGui or window
// dependency, matching the editor's existing selection/placement helpers.

#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fps::editor {

// A path of child indices from the root (empty = the root node).
using NodePath = std::vector<std::size_t>;

inline bool behaviorTreeDebugMatchesAsset(std::string_view editorAsset,
                                          std::string_view runtimeAsset) noexcept {
    return !editorAsset.empty() && editorAsset == runtimeAsset;
}

const ai::BehaviorTreeNode *findNode(const ai::BehaviorTreeAsset &asset, const NodePath &path);
ai::BehaviorTreeNode *findNode(ai::BehaviorTreeAsset &asset, const NodePath &path);

// --- Blackboard --------------------------------------------------------------------------------

// Rejects empty/invalid names, duplicate names and unknown types (leaves the asset unchanged).
bool addKey(ai::BlackboardAsset &asset, std::string name, ai::BlackboardKeyType type);
bool removeKey(ai::BlackboardAsset &asset, std::size_t index);
bool renameKey(ai::BlackboardAsset &asset, std::size_t index, std::string name);

// --- Behavior tree structure --------------------------------------------------------------------

// Inserts a node as the `index`-th child of the node at `parentPath`. Tasks reject children.
bool addChild(ai::BehaviorTreeAsset &asset, const NodePath &parentPath, std::size_t index,
              ai::BehaviorTreeNode node);
bool removeChild(ai::BehaviorTreeAsset &asset, const NodePath &parentPath, std::size_t index);
bool reorderChild(ai::BehaviorTreeAsset &asset, const NodePath &parentPath, std::size_t from,
                  std::size_t to);
bool addDecorator(ai::BehaviorTreeAsset &asset, const NodePath &path, ai::BehaviorTreeNode node);
bool removeDecorator(ai::BehaviorTreeAsset &asset, const NodePath &path, std::size_t index);
bool addService(ai::BehaviorTreeAsset &asset, const NodePath &path, ai::BehaviorTreeNode node);
bool removeService(ai::BehaviorTreeAsset &asset, const NodePath &path, std::size_t index);

// --- Implementations ----------------------------------------------------------------------------

inline ai::BehaviorTreeNode *findNode(ai::BehaviorTreeAsset &asset, const NodePath &path) {
    ai::BehaviorTreeNode *node = &asset.root;
    for (const std::size_t child : path) {
        if (child >= node->children.size())
            return nullptr;
        node = &node->children[child];
    }
    return node;
}

inline const ai::BehaviorTreeNode *findNode(const ai::BehaviorTreeAsset &asset,
                                            const NodePath &path) {
    const ai::BehaviorTreeNode *node = &asset.root;
    for (const std::size_t child : path) {
        if (child >= node->children.size())
            return nullptr;
        node = &node->children[child];
    }
    return node;
}

inline bool addKey(ai::BlackboardAsset &asset, std::string name, ai::BlackboardKeyType type) {
    if (name.empty() || name.find_first_of("\"\r\n ") != std::string::npos)
        return false;
    for (const auto &entry : asset.entries)
        if (entry.name == name)
            return false;
    asset.entries.push_back({std::move(name), type});
    return true;
}

inline bool removeKey(ai::BlackboardAsset &asset, std::size_t index) {
    if (index >= asset.entries.size())
        return false;
    asset.entries.erase(asset.entries.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

inline bool renameKey(ai::BlackboardAsset &asset, std::size_t index, std::string name) {
    if (index >= asset.entries.size() || name.empty() ||
        name.find_first_of("\"\r\n ") != std::string::npos)
        return false;
    for (std::size_t i = 0; i < asset.entries.size(); ++i)
        if (i != index && asset.entries[i].name == name)
            return false;
    asset.entries[index].name = std::move(name);
    return true;
}

inline bool addChild(ai::BehaviorTreeAsset &asset, const NodePath &parentPath, std::size_t index,
                     ai::BehaviorTreeNode node) {
    auto *parent = findNode(asset, parentPath);
    if (!parent || ai::isTask(parent->type))
        return false;
    if (index > parent->children.size())
        index = parent->children.size();
    parent->children.insert(parent->children.begin() + static_cast<std::ptrdiff_t>(index),
                            std::move(node));
    return true;
}

inline bool removeChild(ai::BehaviorTreeAsset &asset, const NodePath &parentPath,
                        std::size_t index) {
    auto *parent = findNode(asset, parentPath);
    if (!parent || index >= parent->children.size())
        return false;
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

inline bool reorderChild(ai::BehaviorTreeAsset &asset, const NodePath &parentPath, std::size_t from,
                         std::size_t to) {
    auto *parent = findNode(asset, parentPath);
    if (!parent || from >= parent->children.size() || to >= parent->children.size())
        return false;
    auto node = std::move(parent->children[from]);
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(from));
    parent->children.insert(parent->children.begin() + static_cast<std::ptrdiff_t>(to),
                            std::move(node));
    return true;
}

inline bool addDecorator(ai::BehaviorTreeAsset &asset, const NodePath &path,
                         ai::BehaviorTreeNode node) {
    auto *parent = findNode(asset, path);
    if (!parent || !ai::isDecorator(node.type))
        return false;
    parent->decorators.push_back(std::move(node));
    return true;
}

inline bool removeDecorator(ai::BehaviorTreeAsset &asset, const NodePath &path, std::size_t index) {
    auto *parent = findNode(asset, path);
    if (!parent || index >= parent->decorators.size())
        return false;
    parent->decorators.erase(parent->decorators.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

inline bool addService(ai::BehaviorTreeAsset &asset, const NodePath &path,
                       ai::BehaviorTreeNode node) {
    auto *parent = findNode(asset, path);
    if (!parent || !ai::isService(node.type))
        return false;
    parent->services.push_back(std::move(node));
    return true;
}

inline bool removeService(ai::BehaviorTreeAsset &asset, const NodePath &path, std::size_t index) {
    auto *parent = findNode(asset, path);
    if (!parent || index >= parent->services.size())
        return false;
    parent->services.erase(parent->services.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

} // namespace fps::editor
