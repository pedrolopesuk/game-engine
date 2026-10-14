#include "tests/unit/no-crt-dialogs.hpp"

#include "engine/ai/behavior-tree.hpp"
#include "engine/ai/blackboard.hpp"
#include "projects/fps-editor/ai-editor.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace {

using namespace fps;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void blackboardEditing() {
    ai::BlackboardAsset asset;
    asset.name = "BB";
    require(editor::addKey(asset, "HasTarget", ai::BlackboardKeyType::Bool), "add a valid key");
    require(!editor::addKey(asset, "HasTarget", ai::BlackboardKeyType::Bool),
            "reject a duplicate key");
    require(!editor::addKey(asset, "", ai::BlackboardKeyType::Float), "reject an empty key");
    require(editor::addKey(asset, "MoveSpeed", ai::BlackboardKeyType::Float), "add a second key");
    require(editor::renameKey(asset, 1, "Speed"), "rename a key");
    require(!editor::renameKey(asset, 1, "HasTarget"), "reject a rename onto an existing key");
    require(editor::removeKey(asset, 1) && asset.entries.size() == 1, "remove a key");
    require(asset.entries[0].name == "HasTarget", "the remaining key is unchanged");
}

void debuggerAssetMatching() {
    require(editor::behaviorTreeDebugMatchesAsset("ai/bot-combat.fpsbt", "ai/bot-combat.fpsbt"),
            "the live debugger should match the same Behavior Tree asset");
    require(!editor::behaviorTreeDebugMatchesAsset("ai/new-tree.fpsbt", "ai/bot-combat.fpsbt"),
            "the live debugger must reject active-node data from a different asset");
    require(!editor::behaviorTreeDebugMatchesAsset("", "ai/bot-combat.fpsbt"),
            "an unsourced tree must not display unrelated active-node highlights");
}

ai::BehaviorTreeNode task(const char *name, ai::NodeType type = ai::NodeType::Wait) {
    ai::BehaviorTreeNode node;
    node.type = type;
    node.name = name;
    return node;
}

void behaviorTreeEditing() {
    ai::BehaviorTreeAsset asset;
    asset.name = "Tree";
    asset.root.type = ai::NodeType::Selector;
    asset.root.name = "Root";

    require(editor::addChild(asset, {}, 0, task("Idle")), "add a child to the root");
    require(editor::addChild(asset, {}, 0, task("Combat")), "insert before the first child");
    require(asset.root.children.size() == 2 && asset.root.children[0].name == "Combat",
            "children are ordered");
    require(editor::reorderChild(asset, {}, 1, 0) && asset.root.children[0].name == "Idle",
            "reorder a child");
    require(editor::removeChild(asset, {}, 0) && asset.root.children.size() == 1, "remove a child");

    // A task rejects children.
    auto *combat = editor::findNode(asset, {});
    require(combat != nullptr && combat->children[0].type == ai::NodeType::Wait,
            "find the task child");
    require(!editor::addChild(asset, {0}, 0, task("Bad")), "a task rejects children");

    ai::BehaviorTreeNode condition = task("Has target", ai::NodeType::BlackboardCondition);
    condition.key = "HasTarget";
    condition.value = true;
    require(editor::addDecorator(asset, {}, std::move(condition)), "attach a decorator");
    require(!editor::addDecorator(asset, {}, task("NotADecorator", ai::NodeType::Wait)),
            "reject a non-decorator");
    require(asset.root.decorators.size() == 1 &&
                asset.root.decorators[0].type == ai::NodeType::BlackboardCondition,
            "decorator attached");

    ai::BehaviorTreeNode service = task("Perceive", ai::NodeType::UpdateTarget);
    service.key = "Target";
    require(editor::addService(asset, {}, std::move(service)), "attach a service");
    require(asset.root.services.size() == 1, "service attached");
    require(editor::removeService(asset, {}, 0) && asset.root.services.empty(), "remove a service");
    require(editor::removeDecorator(asset, {}, 0) && asset.root.decorators.empty(),
            "remove a decorator");
}

} // namespace

int main() {
    try {
        blackboardEditing();
        debuggerAssetMatching();
        behaviorTreeEditing();
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
    return 0;
}
