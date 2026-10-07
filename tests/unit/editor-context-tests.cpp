#include "projects/fps-editor/collision-settings.hpp"
#include "projects/fps-editor/context-actions.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace {
using namespace fps;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::abs(a - b) < 1e-4f;
}

bool samePosition(core::Vec3 a, core::Vec3 b) {
    return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
}

struct Fixture {
    scene::Scene scene;
    std::uint64_t parent = 0;
    std::uint64_t child = 0;
    std::uint64_t grandchild = 0;
    Fixture() {
        parent = scene.create("Parent", {{2, 0, 0}, {1, 1, 1}, {}}, true, {1, 0, 0, 1}, 1, 0);
        child = scene.create("Child", {{0, 1, 0}, {1, 1, 1}, {}}, true, {0, 1, 0, 1}, 2, 0);
        grandchild = scene.create("Grandchild", {{0, 0, 1}, {1, 1, 1}, {}}, true, {}, 1, 0);
        scene.setParent(child, parent, false);
        scene.setParent(grandchild, child, false);
        scene.find(child)->meshAsset = "meshes/crate.fpsmesh";
        scene.find(child)->gameObject = scene::GameObjectInstance{"gameobjects/crate.fpsobj", {}};
    }
};

void duplicateCopiesWholeSubtree() {
    Fixture f;
    const auto before = f.scene.entities().size();
    const auto copy = editor::duplicateSubtree(f.scene, f.child, {0.5f, 0, 0});
    require(f.scene.entities().size() == before + 2, "duplicate copies the child and grandchild");
    const auto *duplicated = f.scene.find(copy);
    require(duplicated && duplicated->parent == f.parent, "duplicate keeps the original parent");
    require(duplicated->name == "Child_2", "duplicate gets a unique name");
    require(duplicated->meshAsset == "meshes/crate.fpsmesh" && duplicated->gameObject &&
                duplicated->gameObject->blueprintResource == "gameobjects/crate.fpsobj",
            "duplicate keeps mesh and Blueprint instance references");
    require(samePosition(f.scene.worldTransform(copy).position, {2.5f, 1, 0}),
            "duplicate is offset in world space");
    const auto descendants = editor::subtree(f.scene, copy);
    require(descendants.size() == 2, "duplicated root has its own grandchild copy");
    require(samePosition(f.scene.worldTransform(descendants[1]).position, {2.5f, 1, 1}),
            "duplicated grandchild keeps its local offset");
    require(f.scene.find(f.grandchild)->parent == f.child, "original hierarchy is untouched");
}

void copyPasteRoundTrip() {
    Fixture f;
    const auto clipboard = editor::copySubtree(f.scene, f.child);
    require(clipboard.entities.size() == 2 && clipboard.entities[0].parent == 0,
            "copied root is detached with its world transform");
    require(samePosition(clipboard.entities[0].transform.position, {2, 1, 0}),
            "copied root stores its world position");
    const auto pasted = editor::pasteClipboard(f.scene, clipboard, 0, {0, 0, 3});
    require(f.scene.find(pasted)->parent == 0, "paste at root");
    require(samePosition(f.scene.worldTransform(pasted).position, {2, 1, 3}),
            "paste applies the world offset");
    const auto again = editor::pasteClipboard(f.scene, clipboard, f.parent);
    require(f.scene.find(again)->parent == f.parent, "paste under an explicit parent");
    require(samePosition(f.scene.worldTransform(again).position, {2, 1, 0}),
            "paste under a parent keeps the copied world pose");
    bool rejected = false;
    try {
        (void)editor::pasteClipboard(f.scene, {}, 0);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected, "pasting an empty clipboard fails");
    rejected = false;
    const auto count = f.scene.entities().size();
    try {
        (void)editor::pasteClipboard(f.scene, clipboard, 9999);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected && f.scene.entities().size() == count,
            "pasting under a missing parent fails without changing the scene");
}

void renameResetUnparentCreateChild() {
    Fixture f;
    require(editor::renameEntity(f.scene, f.child, "Crate"), "valid rename succeeds");
    require(f.scene.find(f.child)->name == "Crate", "rename applies");
    require(!editor::renameEntity(f.scene, f.child, "has space"), "whitespace names fail");
    require(!editor::renameEntity(f.scene, f.child, ""), "empty names fail");
    require(!editor::renameEntity(f.scene, 9999, "Ghost"), "missing entities fail");
    require(f.scene.find(f.child)->name == "Crate", "failed renames keep the old name");

    const auto world = f.scene.worldTransform(f.grandchild).position;
    editor::unparent(f.scene, f.grandchild);
    require(f.scene.find(f.grandchild)->parent == 0, "unparent moves to root");
    require(samePosition(f.scene.worldTransform(f.grandchild).position, world),
            "unparent keeps the world pose");

    f.scene.setLocalTransform(f.child, {{5, 5, 5}, {2, 2, 2}, {0.3f, 0, 0}});
    editor::resetTransform(f.scene, f.child);
    const auto &local = f.scene.find(f.child)->transform;
    require(samePosition(local.position, {}) && samePosition(local.scale, {1, 1, 1}) &&
                samePosition(local.rotation, {}),
            "reset transform restores the identity local transform");

    const auto created = editor::createEmptyChild(f.scene, f.parent);
    require(f.scene.find(created)->parent == f.parent, "new child is parented");
    require(samePosition(f.scene.worldTransform(created).position, {2, 0, 0}),
            "new child sits at its parent's origin");
}

void uniqueNames() {
    scene::Scene scene;
    (void)scene.create("Wall", {}, true, {1, 1, 1, 1}, 1, 0);
    (void)scene.create("Wall_2", {}, true, {1, 1, 1, 1}, 1, 0);
    require(editor::uniqueEntityName(scene, "Wall") == "Wall_3", "first unused suffix");
    require(editor::uniqueEntityName(scene, "Floor") == "Floor", "free names are kept");
    require(editor::uniqueEntityName(scene, "bad name") == "Actor", "invalid bases fall back");
    const std::string longName(64, 'x');
    (void)scene.create(longName, {}, true, {1, 1, 1, 1}, 1, 0);
    const auto unique = editor::uniqueEntityName(scene, longName);
    require(unique.size() <= 64 && unique != longName && editor::validEntityName(unique),
            "suffixing a 64-character name stays valid");
}
void collisionPresentation() {
    using editor::CollisionEnabled;
    for (int i = 0; i < 4; ++i) {
        bool physics = false;
        bool query = false;
        editor::applyCollisionEnabled(static_cast<CollisionEnabled>(i), physics, query);
        require(editor::collisionEnabled(physics, query) == static_cast<CollisionEnabled>(i),
                "collision enabled round-trips through the two engine switches");
    }
    bool physics = true;
    bool query = true;
    editor::applyCollisionEnabled(CollisionEnabled::QueryOnly, physics, query);
    require(!physics && query, "query only answers traces without blocking movement");
    require(editor::collisionChannelIndex(1) == 0u, "default world layer is channel 0");
    require(editor::collisionChannelIndex(1u << 5) == 5u, "single bits map to their channel");
    require(!editor::collisionChannelIndex(0) && !editor::collisionChannelIndex(3),
            "zero or multi-bit layers have no single channel");
    const std::uint32_t mask = 0xffffffffu;
    const auto cleared = editor::withCollisionResponse(mask, 2, false);
    require(cleared == (mask & ~4u), "clearing one response keeps every other bit");
    require(editor::withCollisionResponse(cleared, 2, true) == mask,
            "setting it restores the mask");
    require(editor::withCollisionResponse(0x80000000u, 0, true) == 0x80000001u,
            "custom high bits outside the named channels are preserved");
}
} // namespace

int main() {
    try {
        duplicateCopiesWholeSubtree();
        copyPasteRoundTrip();
        renameResetUnparentCreateChild();
        uniqueNames();
        collisionPresentation();
        std::cout << "editor context action tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "editor context action test failed: " << error.what() << '\n';
        return 1;
    }
}
