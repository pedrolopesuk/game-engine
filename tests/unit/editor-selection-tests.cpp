#include "projects/fps-editor/editor-transactions.hpp"
#include "projects/fps-editor/multi-edit.hpp"
#include "projects/fps-editor/placement.hpp"
#include "projects/fps-editor/selection-set.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace fps::editor;
using fps::scene::Entity;
using fps::scene::Scene;
using fps::scene::Transform;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::abs(a - b) < 1e-4f;
}

bool same(const std::vector<std::uint64_t> &ids, std::vector<std::uint64_t> expected) {
    return ids == expected;
}

std::uint64_t addActor(Scene &scene, const char *name, fps::core::Vec3 position) {
    return scene.create(name, Transform{position, {1, 1, 1}, {}}, true, {1, 1, 1, 1}, 1, 0);
}

void viewportClicks() {
    SelectionSet selection;
    selection.viewportClick(5, false, false);
    require(same(selection.ids(), {5}) && selection.primary() == 5, "click selects only that");
    selection.viewportClick(7, true, false);
    require(same(selection.ids(), {5, 7}) && selection.primary() == 7,
            "Shift+click adds and becomes primary");
    selection.viewportClick(9, false, true);
    require(same(selection.ids(), {5, 7, 9}) && selection.primary() == 9, "Ctrl+click adds");
    selection.viewportClick(7, true, false);
    require(same(selection.ids(), {5, 9}) && selection.primary() == 9,
            "Shift+click on a selected actor removes it");
    selection.viewportClick(9, false, true);
    require(same(selection.ids(), {5}) && selection.primary() == 5,
            "removing the primary promotes the previous actor");
    selection.viewportClick(0, true, false);
    require(same(selection.ids(), {5}), "Shift+click on empty space keeps the selection");
    selection.viewportClick(0, false, true);
    require(same(selection.ids(), {5}), "Ctrl+click on empty space keeps the selection");
    selection.viewportClick(0, false, false);
    require(selection.empty() && selection.primary() == 0, "click on empty space clears");
    selection.viewportClick(3, false, false);
    selection.viewportClick(4, true, false);
    selection.viewportClick(3, false, false);
    require(same(selection.ids(), {3}), "plain click on a selected actor selects only it");
}

void outlinerClicks() {
    const std::vector<std::uint64_t> rows{10, 11, 12, 13, 14};
    SelectionSet selection;
    selection.outlinerClick(rows, 11, false, false);
    selection.outlinerClick(rows, 13, true, false);
    require(same(selection.ids(), {11, 12, 13}) && selection.primary() == 13,
            "Shift+click selects the visible range");
    require(selection.anchor() == 11, "range keeps its anchor");
    selection.outlinerClick(rows, 10, true, false);
    require(same(selection.ids(), {11, 10}) && selection.primary() == 10,
            "range upwards from the same anchor replaces the range");
    selection.outlinerClick(rows, 14, false, true);
    require(same(selection.ids(), {11, 10, 14}) && selection.primary() == 14, "Ctrl+click adds");
    selection.outlinerClick(rows, 10, false, true);
    require(same(selection.ids(), {11, 14}), "Ctrl+click toggles off");
    selection.outlinerClick(rows, 12, true, false);
    require(same(selection.ids(), {10, 11, 12}) && selection.primary() == 12,
            "Ctrl+click moves the anchor for the next range");
    selection.outlinerClick(rows, 12, false, false);
    require(same(selection.ids(), {12}), "plain click selects only the row");

    SelectionSet fresh;
    fresh.outlinerClick(rows, 13, true, false);
    require(same(fresh.ids(), {13}), "range without an anchor selects the row");
    fresh.outlinerClick(std::vector<std::uint64_t>{20, 13}, 20, true, false);
    require(same(fresh.ids(), {13, 20}), "range uses the order given, not id order");
}

void primaryAndBridge() {
    SelectionSet selection;
    selection.viewportClick(1, false, false);
    selection.viewportClick(2, true, false);
    selection.viewportClick(3, true, false);
    selection.setPrimary(1);
    require(same(selection.ids(), {2, 3, 1}) && selection.primary() == 1,
            "setPrimary keeps membership");
    selection.setPrimary(99);
    require(selection.primary() == 1, "setPrimary ignores unselected ids");
    selection.adopt(1);
    require(selection.size() == 3, "adopting the current primary changes nothing");
    selection.adopt(2);
    require(selection.size() == 3 && selection.primary() == 2,
            "adopting a selected id makes it primary");
    selection.adopt(42);
    require(same(selection.ids(), {42}), "adopting a new id replaces the selection");
    selection.adopt(0);
    require(selection.empty(), "adopting 0 clears");

    selection.viewportClick(1, false, false);
    selection.viewportClick(2, true, false);
    selection.viewportClick(3, true, false);
    selection.prune([](std::uint64_t id) { return id != 3; });
    require(same(selection.ids(), {1, 2}) && selection.primary() == 2,
            "prune drops deleted ids and promotes a new primary");
}

void rootsSkipSelectedDescendants() {
    Scene scene;
    const auto parent = addActor(scene, "Parent", {0, 0, 0});
    const auto child = addActor(scene, "Child", {1, 0, 0});
    const auto other = addActor(scene, "Other", {5, 0, 0});
    scene.setParent(child, parent);
    const std::vector<std::uint64_t> ids{child, other, parent};
    const auto roots = selectionRoots(scene, ids);
    require(roots == std::vector<std::uint64_t>({other, parent}),
            "a child of a selected parent is not a root");
    const std::vector<std::uint64_t> childOnly{child};
    require(selectionRoots(scene, childOnly) == childOnly, "an unselected parent is ignored");
}

void followPrimaryTransforms() {
    Transform member{{10, 0, 0}, {2, 1, 1}, {0, .5f, 0}};
    const Transform before{{0, 0, 0}, {1, 1, 1}, {0, 0, 0}};
    const Transform moved{{1, 2, 3}, {1, 1, 1}, {0, 0, 0}};
    const auto translated = followPrimary(member, before, moved);
    require(near(translated.position.x, 11) && near(translated.position.y, 2) &&
                near(translated.position.z, 3),
            "members move by the primary's translation");
    require(near(translated.rotation.y, .5f) && near(translated.scale.x, 2),
            "a move leaves rotation and scale alone");
    const Transform rotated{{0, 0, 0}, {1, 1, 1}, {0, .25f, 0}};
    require(near(followPrimary(member, before, rotated).rotation.y, .75f),
            "members turn by the same angle about their own pivot");
    const Transform scaled{{0, 0, 0}, {1.5f, 1, 1}, {0, 0, 0}};
    const auto grown = followPrimary(member, before, scaled);
    require(near(grown.scale.x, 3) && near(grown.scale.y, 1), "members scale by the same factor");
    require(near(grown.position.x, 10), "scaling keeps each member in place");
}

void groupClampUsesMostRestrictiveStop() {
    // Two boxes 4 units apart on X; a wall at x = 6.5 only stops the right-hand box.
    const std::vector<Aabb> moving{{{-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f}},
                                   {{3.5f, 0, -0.5f}, {4.5f, 1, 0.5f}}};
    const std::vector<Aabb> walls{{{6.5f, 0, -5}, {7.5f, 3, 5}}};
    const auto allowed = clampGroupMove(moving, {5, 0, 0}, walls);
    require(near(allowed.x, 2) && near(allowed.y, 0) && near(allowed.z, 0),
            "the group stops where its first box touches");
    const auto free = clampGroupMove(moving, {0, 0, 3}, walls);
    require(near(free.z, 3), "unblocked motion is unchanged");
    const std::vector<Aabb> single{moving[1]};
    require(
        near(clampGroupMove(single, {5, 0, 0}, walls).x, clampMove(moving[1], {5, 0, 0}, walls).x),
        "one box matches the single-actor clamp");
}

void sharedSectionsAndMixed() {
    Scene scene;
    const auto a = addActor(scene, "A", {0, 1, 2});
    const auto b = addActor(scene, "B", {0, 5, 2});
    scene.find(b)->collider.friction = .8f;
    scene.find(b)->collider.mask &= ~2u;
    std::vector<const Entity *> plain{scene.find(a), scene.find(b)};
    const auto shared = sharedSections(plain);
    require(shared.rendering && shared.collision && !shared.gameObject,
            "plain actors share Rendering and Collision");
    const auto mixed = mixedFields(plain);
    require(!mixed.position[0] && mixed.position[1] && !mixed.position[2],
            "only the differing location axis is mixed");
    require(mixed.collider.friction && !mixed.collider.restitution, "collider fields compare");
    require(mixed.collider.maskBits == 2u, "only the differing response bit is mixed");
    require(!mixed.meshAsset && !mixed.solidInEditor, "equal fields are not mixed");

    const auto instance = scene.create("I", Transform{}, false, {1, 1, 1, 1}, 1, 0);
    scene.setGameObjectInstance(instance, "objects/crate.fpsobj");
    const auto other = scene.create("J", Transform{}, false, {1, 1, 1, 1}, 1, 0);
    scene.setGameObjectInstance(other, "objects/crate.fpsobj");
    std::vector<const Entity *> instances{scene.find(instance), scene.find(other)};
    const auto instanceShared = sharedSections(instances);
    require(instanceShared.gameObject && !instanceShared.rendering,
            "instances of one Blueprint share its section, not Rendering");
    scene.setGameObjectInstance(other, "objects/barrel.fpsobj");
    instances = {scene.find(instance), scene.find(other)};
    require(!sharedSections(instances).gameObject, "different Blueprints share no section");
    std::vector<const Entity *> mixedKinds{scene.find(a), scene.find(instance)};
    const auto kinds = sharedSections(mixedKinds);
    require(!kinds.rendering && !kinds.collision && !kinds.gameObject,
            "a plain actor plus an instance shares only Transform");
    std::vector<const Entity *> one{scene.find(a)};
    require(!mixedFields(one).position[1], "one actor is never mixed");
}

void multiEditWritesOnlyEditedField() {
    Entity before;
    before.transform.position = {1, 2, 3};
    before.collider.friction = .2f;
    before.tint = {1, 1, 1, 1};
    auto after = before;
    after.transform.position.y = 9;
    after.collider.friction = .5f;

    Entity target;
    target.id = 77;
    target.name = "Target";
    target.transform.position = {-4, -5, -6};
    target.collider.friction = .9f;
    target.collider.restitution = .3f;
    target.tint = {0, 1, 0, 1};
    target.parent = 12;
    propagateEdit(before, after, target);
    require(near(target.transform.position.y, 9), "edited axis is written");
    require(near(target.transform.position.x, -4) && near(target.transform.position.z, -6),
            "other axes keep their own values");
    require(near(target.collider.friction, .5f), "edited collider field is written");
    require(near(target.collider.restitution, .3f) && target.tint[0] == 0,
            "unedited fields keep their own values");
    require(target.id == 77 && target.name == "Target" && target.parent == 12,
            "identity, name and parent never propagate");

    // A write that leaves the primary unchanged (Alt+click reset on a mixed axis whose primary
    // value already is the default) still reaches the other actors.
    TransformWrites writes;
    writes.position[0] = true;
    propagateEdit(before, before, target, &writes);
    require(near(target.transform.position.x, 1) && near(target.transform.position.y, 9),
            "written axis copies the primary's value; others stay");

    auto toggled = before;
    toggled.collider.mask = before.collider.mask & ~4u;
    Entity masked;
    masked.collider.mask = 0x0fu & ~1u;
    propagateEdit(before, toggled, masked);
    require(masked.collider.mask == (0x0fu & ~1u & ~4u), "only the toggled response bit changes");

    Entity instanceBefore;
    instanceBefore.gameObject = fps::scene::GameObjectInstance{"objects/gun.fpsobj", {}};
    auto instanceAfter = instanceBefore;
    instanceAfter.gameObject->overrides.weapon.emplace().damage = 40.f;
    Entity instanceTarget = instanceBefore;
    instanceTarget.gameObject->overrides.weapon.emplace().magazine = 12;
    propagateEdit(instanceBefore, instanceAfter, instanceTarget);
    const auto &weapon = instanceTarget.gameObject->overrides.weapon;
    require(weapon && weapon->damage == 40.f && weapon->magazine == 12,
            "an edited instance override is copied, other overrides stay");

    // ADR 0049: collider overrides propagate field by field, including resets.
    using namespace fps::scene;
    ColliderComponent values;
    values.friction = 2;
    values.massKg = 7;
    auto colliderBefore = instanceBefore;
    colliderBefore.gameObject->overrides.collider.set(ColliderFieldMass, values);
    auto colliderAfter = colliderBefore;
    colliderAfter.gameObject->overrides.collider.set(ColliderFieldFriction, values);
    colliderAfter.gameObject->overrides.collider.reset(ColliderFieldMass);
    Entity colliderTarget = instanceBefore;
    ColliderComponent own;
    own.motion = ColliderMotion::Dynamic;
    own.massKg = 3;
    colliderTarget.gameObject->overrides.collider.set(ColliderFieldMotion | ColliderFieldMass, own);
    propagateEdit(colliderBefore, colliderAfter, colliderTarget);
    const auto &propagated = colliderTarget.gameObject->overrides.collider;
    require(propagated.fields == (ColliderFieldMotion | ColliderFieldFriction) &&
                propagated.values.friction == 2 &&
                propagated.values.motion == ColliderMotion::Dynamic,
            "edited collider override fields copy, reset fields clear, others stay");

    // Mixed flags over effective instance colliders.
    std::vector<ColliderComponent> effective(2);
    effective[1].friction = 1;
    effective[1].mask = 1;
    const auto mixedCollider = colliderMixed(effective);
    require(mixedCollider.friction && !mixedCollider.restitution &&
                mixedCollider.maskBits == (0xffffffffu ^ 1u),
            "instance collider mixed flags name the differing fields");
}

void multiMoveIsOneUndoEntry() {
    Scene scene;
    const auto a = addActor(scene, "A", {0, 0, 0});
    const auto b = addActor(scene, "B", {3, 0, 0});
    const auto c = addActor(scene, "C", {0, 0, 7});
    BlueprintDocument blueprint;
    EditorTransactions history;
    const auto before = scene;
    const auto primaryBefore = scene.worldTransform(a);
    auto primaryAfter = primaryBefore;
    // Several drag frames, as the gizmo does; history is recorded once on release.
    for (float x : {.5f, 1.f, 2.f}) {
        primaryAfter.position.x = x;
        for (const auto id : {b, c})
            scene.setWorldTransform(
                id, followPrimary(before.worldTransform(id), primaryBefore, primaryAfter));
        scene.setWorldTransform(a, primaryAfter);
    }
    history.recordScene(before);
    require(near(scene.find(b)->transform.position.x, 5) &&
                near(scene.find(c)->transform.position.x, 2),
            "every selected actor moved with the primary");
    require(history.undo(scene, blueprint), "one undo is available");
    require(!history.canUndo(), "the whole group move is a single entry");
    require(near(scene.find(a)->transform.position.x, 0) &&
                near(scene.find(b)->transform.position.x, 3) &&
                near(scene.find(c)->transform.position.z, 7),
            "one undo restores every actor");
}
} // namespace

int main() {
    try {
        viewportClicks();
        outlinerClicks();
        primaryAndBridge();
        rootsSkipSelectedDescendants();
        followPrimaryTransforms();
        groupClampUsesMostRestrictiveStop();
        sharedSectionsAndMixed();
        multiEditWritesOnlyEditedField();
        multiMoveIsOneUndoEntry();
        std::cout << "editor selection tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "editor selection test failed: " << error.what() << '\n';
        return 1;
    }
}
