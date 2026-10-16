#include "engine/scene/builtin-shapes.hpp"
#include "engine/scene/scene.hpp"
#include "projects/fps-editor/viewport-tools.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Function> void rejects(Function function, const char *cause) {
    try {
        function();
    } catch (const std::exception &error) {
        require(
            std::string(error.what()).find(cause) != std::string::npos,
            (std::string("rejection did not identify the cause; wanted '") + cause + "'").c_str());
        return;
    }
    throw std::runtime_error(std::string("invalid scene data was accepted; expected ") + cause);
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-scene-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "new fixture root required");
    }
    ~TemporaryRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

} // namespace

int main() {
    try {
        using namespace fps;
        {
            // A root entity's world transform is its own transform. Re-decomposing the matrix
            // returned (pi, -0.9, pi) for yaw -2.2, so read-modify-write of one angle flipped a
            // bot's orientation every other frame (flicker, ADR 0067).
            scene::Scene yawScene;
            const auto id = yawScene.create("YawActor", {}, false, {1, 1, 1, 1}, 1, 0);
            for (int frame = 0; frame < 6; ++frame) {
                auto transform = yawScene.worldTransform(id);
                transform.rotation.y = -2.2455f;
                yawScene.setWorldTransform(id, transform);
                const auto after = yawScene.worldTransform(id).rotation;
                require(after.x == 0 && after.z == 0 && after.y == -2.2455f,
                        "root world transform must keep the authored Euler rotation");
            }
        }
        auto transformed =
            editor::applyDrag({}, editor::TransformTool::Rotate, 2, {0, 0, 1}, 1.5707963f, 1);
        const auto rotatedX = editor::transformDirection(
            core::modelMatrix({}, {1, 1, 1}, transformed.rotation), {1, 0, 0});
        require(std::abs(rotatedX.x) < .001f && std::abs(rotatedX.y - 1) < .001f,
                "rotation must affect the actual model matrix");
        const auto enlarged =
            editor::applyDrag({}, editor::TransformTool::Scale, 0, {1, 0, 0}, 1, 1);
        require(enlarged.scale.x > 2.7f && enlarged.scale.y == 1 && enlarged.scale.z == 1,
                "scale handle must change only its local axis");
        const auto uniform =
            editor::applyDrag({}, editor::TransformTool::Scale, 0, {1, 0, 0}, 1, 1, true);
        require(uniform.scale.x == uniform.scale.y && uniform.scale.y == uniform.scale.z,
                "shift-scale must be uniform");
        const auto tiny =
            editor::applyDrag({}, editor::TransformTool::Scale, 0, {1, 0, 0}, -100, 1);
        require(tiny.scale.x == .01f, "scale must stay positive during large drags");
        const auto snapped =
            editor::applyDrag({}, editor::TransformTool::Move, 0, {1, 0, 0}, 1.24f, 1, false, .5f);
        require(std::abs(snapped.position.x - 1.0f) < .001f && snapped.position.y == 0,
                "snapping must round the moved axis and leave other axes untouched");
        const auto freeMove =
            editor::applyDrag({}, editor::TransformTool::Move, 0, {1, 0, 0}, 1.24f, 1, false, 0);
        require(std::abs(freeMove.position.x - 1.24f) < .001f,
                "snapStep 0 must keep free movement");
        const auto rayHit =
            editor::intersectBox({{0, 0, 5}, {0, 0, -1}}, {{0, 0, 0}, {2, 2, 2}}, .1f);
        require(
            rayHit && std::abs(rayHit->distance - 4) < .001f && rayHit->normal.z > .99f,
            "viewport model drop ray must hit nearest box surface and return its outward normal");
        require(!editor::intersectBox({{3, 0, 5}, {0, 0, -1}}, {{0, 0, 0}, {2, 2, 2}}, .1f),
                "viewport model drop ray must reject box misses");
        scene::Transform spun;
        spun.rotation = {0, 0, 1.5707963f};
        const auto worldX = editor::gizmoAxis(spun, editor::TransformTool::Move, 0, false);
        const auto localX = editor::gizmoAxis(spun, editor::TransformTool::Move, 0, true);
        require(worldX.x == 1 && localX.y > .99f && std::abs(localX.x) < .01f,
                "local gizmo axes must rotate with the entity while world axes stay fixed");
        core::Camera flight;
        flight.position = {};
        flight.pitch = 0;
        editor::flyCamera(flight, {}, {0, 0, 1}, .5f, false);
        require(std::abs(flight.position.z + 2) < .001f, "editor flight must move forward");
        editor::flyCamera(flight, {30, 20}, {}, 0, false);
        require(flight.yaw < 0 && flight.pitch < 0,
                "editor mouse look must follow engine conventions");
        core::Camera camera;
        camera.position = {0, 0, 5};
        camera.pitch = 0;
        const editor::Viewport viewport{30, 100, 800, 400};
        const editor::Point center{430, 300};
        scene::Scene rotatedScene;
        const auto rotatedId = rotatedScene.create(
            "rotated", {{0, 0, 0}, {4, .4f, .4f}, {0, 0, 1.5707963f}}, true, {1, 1, 1, 1}, 1, 0);
        const auto upper = editor::project(camera, viewport, {0, 1, 0});
        const auto rightPoint = editor::project(camera, viewport, {1, 0, 0});
        require(upper && rightPoint &&
                    editor::pick(rotatedScene.entities(), camera, viewport, *upper) == rotatedId &&
                    editor::pick(rotatedScene.entities(), camera, viewport, *rightPoint) == 0,
                "picking must intersect the rotated box, not its unrotated bounds");
        const auto angleA =
            editor::rotationAngle(editor::viewportRay(camera, viewport, *upper), {}, {0, 0, 1});
        const auto angleB = editor::rotationAngle(
            editor::viewportRay(camera, viewport, *rightPoint), {}, {0, 0, 1});
        require(angleA && angleB && std::abs(std::abs(*angleB - *angleA) - 1.5707963f) < .001f,
                "rotation-ring drag must measure the angle in its plane");
        scene::Scene pickScene;
        const auto rear =
            pickScene.create("rear", {{0, 0, -3}, {2, 2, 2}}, true, {1, 1, 1, 1}, 1, 0);
        const auto front =
            pickScene.create("front", {{0, 0, 0}, {2, 2, 2}}, true, {1, 1, 1, 1}, 1, 0);
        require(editor::pick(pickScene.entities(), camera, viewport, center) == front,
                "viewport pick must choose nearest surface, not entity order");
        require(editor::pick(pickScene.entities(), camera, viewport, {31, 101}) == 0,
                "empty viewport click must clear selection");
        const auto projection = editor::project(camera, viewport, {0, 0, 0});
        require(projection && std::abs(projection->x - center.x) < .001f &&
                    std::abs(projection->y - center.y) < .001f,
                "projection must honor viewport offsets and aspect");
        require(!editor::project(camera, viewport, {0, 0, 6}),
                "behind-camera point must be rejected");
        require(std::abs(editor::segmentDistance({5, 3}, {0, 0}, {10, 0}) - 3) < .001f,
                "move-handle picking must measure perpendicular pixel distance");
        const auto hull = editor::outline(*pickScene.find(front), camera, viewport);
        require(hull.size() == 4, "front-facing cube outline must be its four-edge silhouette");
        for (const auto point : hull) {
            require(point.x != center.x && point.y != center.y,
                    "outline must surround object rather than brighten its surface");
        }
        const auto axisStart = editor::axisCoordinate(editor::viewportRay(camera, viewport, center),
                                                      {0, 0, 0}, {1, 0, 0});
        const auto axisEnd = editor::axisCoordinate(
            editor::viewportRay(camera, viewport, {500, 300}), {0, 0, 0}, {1, 0, 0});
        require(axisStart && axisEnd && std::abs(*axisStart) < .001f && *axisEnd > .9f,
                "dragging X handle right must move actor in positive world X");
        require(!editor::axisCoordinate(editor::viewportRay(camera, viewport, center), {0, 0, 0},
                                        {0, 0, 1}),
                "end-on axis must be rejected rather than producing extreme movement");
        pickScene.find(front)->transform.position.x = 4;
        require(editor::pick(pickScene.entities(), camera, viewport, center) == rear,
                "picking must follow edited transforms");
        pickScene.find(rear)->mesh = false;
        require(editor::pick(pickScene.entities(), camera, viewport, center) == 0,
                "hidden mesh must not be selectable");
        auto clippedEntity = *pickScene.find(front);
        clippedEntity.transform = {{0, 0, 5}, {2, 2, 2}};
        require(!editor::outline(clippedEntity, camera, viewport).empty(),
                "box crossing the near plane must retain a clipped outline");
        clippedEntity.transform.position.z = 200;
        require(editor::outline(clippedEntity, camera, viewport).empty(),
                "behind-camera box must not produce an outline");
        camera.yaw = .4f;
        camera.pitch = -.2f;
        const auto visiblePoint =
            editor::add(camera.position, editor::scale(editor::forward(camera), 6));
        const auto rotatedProjection = editor::project(camera, viewport, visiblePoint);
        require(rotatedProjection && std::abs(rotatedProjection->x - center.x) < .001f &&
                    std::abs(rotatedProjection->y - center.y) < .001f,
                "picking and projection must agree with camera yaw/pitch");
        const auto ray = editor::viewportRay(camera, viewport, {620, 220});
        const auto rayProjection = editor::project(
            camera, viewport, editor::add(ray.origin, editor::scale(ray.direction, 5)));
        require(rayProjection && std::abs(rayProjection->x - 620) < .001f &&
                    std::abs(rayProjection->y - 220) < .001f,
                "off-center ray must reproject to the pointer after yaw/pitch");
        auto scene = scene::Scene::defaultArena();
        require(scene.entities().size() == 13, "default arena must expose 13 entities");
        require(std::count_if(scene.entities().begin(), scene.entities().end(),
                              [](const scene::Entity &e) { return e.target != 0; }) == 3,
                "three entities must be flagged as targets");
        const auto id = scene.create("extra", {{1, 2, 3}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
        require(scene.entities().size() == 14 && scene.find(id) != nullptr, "create/find failed");
        require(scene.destroy(id) && !scene.destroy(id),
                "destroy must succeed once then report missing");
        require(scene.find(id) == nullptr, "destroyed entity must not be found");
        rejects([&] { scene.create("", {}, true, {1, 1, 1, 1}, 1, 0); }, "name/transform");
        rejects([&] { scene.create("bad", {{0, 0, 0}, {0, 1, 1}}, true, {1, 1, 1, 1}, 1, 0); },
                "positive scale");
        rejects([&] { scene.create("bad", {{0, 0, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 0, 0); },
                "tiling");

        TemporaryRoot root;
        const auto file = root.path / "arena.fps";
        {
            scene::Scene hierarchy;
            const auto parent = hierarchy.create(
                "parent", {{3, 0, 0}, {2, 2, 2}, {0, 0, 1.5707963f}}, true, {1, 1, 1, 1}, 1, 0);
            const auto child =
                hierarchy.create("child", {{1, 0, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
            hierarchy.setParent(child, parent, false);
            auto world = hierarchy.worldTransform(child);
            require(std::abs(world.position.x - 3) < .001f &&
                        std::abs(world.position.y - 2) < .001f && world.scale.x == 2,
                    "child must inherit parent translation, rotation and scale");
            const auto grandchild =
                hierarchy.create("grandchild", {{0, 1, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
            hierarchy.setParent(grandchild, child, false);
            const auto inherited = hierarchy.worldTransform(grandchild);
            require(std::abs(inherited.position.x - 1) < .001f &&
                        std::abs(inherited.position.y - 2) < .001f,
                    "nested hierarchy must compose all ancestor transforms");
            rejects([&] { hierarchy.setParent(parent, grandchild); }, "cycle");
            rejects([&] { hierarchy.setParent(child, child); }, "cycle");
            rejects([&] { hierarchy.setParent(child, 999); }, "does not exist");
            require(hierarchy.find(parent)->parent == 0 && hierarchy.find(child)->parent == parent,
                    "rejected reparent must preserve original hierarchy");
            world.position = {7, 4, 0};
            hierarchy.setWorldTransform(child, world);
            require(std::abs(hierarchy.worldTransform(child).position.x - 7) < .001f,
                    "viewport world edits must convert back to local transforms");
            hierarchy.setParent(child, 0);
            require(hierarchy.find(child)->parent == 0 &&
                        std::abs(hierarchy.worldTransform(child).position.y - 4) < .001f,
                    "detach must preserve world pose");
            hierarchy.setParent(child, parent);
            hierarchy.save(root.path / "hierarchy.fps");
            const auto reloaded = scene::Scene::load(root.path / "hierarchy.fps");
            require(reloaded.find(child)->parent == parent &&
                        reloaded.find(grandchild)->parent == child &&
                        std::abs(reloaded.worldTransform(child).position.x - 7) < .001f,
                    "version-4 save/load must preserve parent ids and world poses");
            const auto grandchildBefore = hierarchy.worldTransform(grandchild);
            require(hierarchy.destroy(child), "parent deletion must succeed");
            require(hierarchy.find(grandchild)->parent == 0 &&
                        std::abs(hierarchy.worldTransform(grandchild).position.x -
                                 grandchildBefore.position.x) < .001f,
                    "parent deletion must detach surviving children at their world poses");
            // A rotated child under nonuniform scale can create shear. Reject rather than
            // approximating a different shape in rendering or physics.
            hierarchy.setParent(grandchild, parent, false);
            auto rotated = hierarchy.find(grandchild)->transform;
            rotated.rotation.y = .4f;
            rotated.rotation.z = .3f;
            hierarchy.setLocalTransform(grandchild, rotated);
            auto stretched = hierarchy.find(parent)->transform;
            stretched.scale = {2, 1, 1};
            rejects([&] { hierarchy.setLocalTransform(parent, stretched); }, "shear");
            require(hierarchy.find(parent)->transform.scale.y == 2,
                    "invalid parent scaling must roll back");
            const auto flattened = hierarchy.worldEntities();
            require(std::all_of(flattened.begin(), flattened.end(),
                                [](const scene::Entity &entity) { return entity.parent == 0; }),
                    "runtime world copies must retain ids but clear parent references");
            // Check composed/reparented orientations by geometry, including Euler gimbal lock.
            for (const auto pitch : {.4f, 1.5707963f, -1.5707963f, 1.5707f}) {
                scene::Scene poses;
                const scene::Transform a{{2, 3, 4}, {2, 2, 2}, {.2f, -.3f, .7f}};
                const scene::Transform b{{1, 2, 3}, {1, 2, 3}, {.6f, pitch, -.8f}};
                const auto p = poses.create("p", a, true, {1, 1, 1, 1}, 1, 0);
                const auto c = poses.create("c", b, true, {1, 1, 1, 1}, 1, 0);
                poses.setParent(c, p, false);
                const auto expected =
                    core::multiply(core::modelMatrix(a.position, a.scale, a.rotation),
                                   core::modelMatrix(b.position, b.scale, b.rotation));
                poses.setParent(c, 0);
                const auto detached = poses.worldTransform(c);
                const auto actual =
                    core::modelMatrix(detached.position, detached.scale, detached.rotation);
                for (std::size_t index = 0; index < actual.values.size(); ++index) {
                    require(std::abs(actual.values[index] - expected.values[index]) < .0001f,
                            "keep-world detach must preserve full model matrix, not Euler values");
                }
            }
        }
        const auto modelId =
            scene.create("model", {{0, 0, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
        scene.find(modelId)->meshAsset = "imports/model-0123456789abcdef.fpsmesh";
        scene.find(modelId)->textureAsset = "imports/texture-0123456789abcdef.bmp";
        scene.find(scene.entities()[1].id)->transform.rotation = {.1f, .2f, .3f};
        scene.save(file);
        std::ifstream firstSaveInput(file, std::ios::binary);
        const std::string firstSave{std::istreambuf_iterator<char>(firstSaveInput),
                                    std::istreambuf_iterator<char>()};
        firstSaveInput.close();
        scene.save(file);
        std::ifstream secondSaveInput(file, std::ios::binary);
        const std::string secondSave{std::istreambuf_iterator<char>(secondSaveInput),
                                     std::istreambuf_iterator<char>()};
        secondSaveInput.close();
        require(firstSave == secondSave, "repeated scene saves must be byte deterministic");
        require(!std::filesystem::exists(root.path / "arena.fps.tmp"),
                "save must not leave a temp file");
        const auto loaded = scene::Scene::load(file);
        require(loaded.sameContent(scene), "scene content equality must survive save/load");
        auto changed = loaded;
        changed.find(changed.entities().front().id)->tint[0] *= .5f;
        require(!changed.sameContent(loaded),
                "authored changes must differ from the saved baseline");
        require(loaded.entities().size() == scene.entities().size(), "round-trip lost entities");
        require(loaded.entities()[1].transform.rotation.y == .2f,
                "version-2 scenes must preserve rotation without float precision loss");
        require(loaded.entities().front().id == scene.entities().front().id,
                "round-trip changed entity ids");
        require(loaded.entities().back().target == scene.entities().back().target,
                "round-trip changed target flags");
        require(loaded.find(modelId)->meshAsset == "imports/model-0123456789abcdef.fpsmesh",
                "scene v5 must preserve portable cooked mesh references");
        require(loaded.find(modelId)->textureAsset == "imports/texture-0123456789abcdef.bmp",
                "scene v6 must preserve portable texture assignments");
        require(loaded.entities()[1].collider.shape == scene::ColliderShape::Box &&
                    loaded.entities()[1].collider.target == scene.entities()[1].collider.target,
                "collider settings must survive a version-3 save/load round-trip");
        const auto copy = loaded;
        auto mutableCopy = copy;
        mutableCopy.destroy(mutableCopy.entities().front().id);
        require(copy.entities().size() == loaded.entities().size(),
                "value copy must not share entity storage");

        auto write = [&](const std::string &text) {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << text;
        };
        write("fps-scene 99\n");
        rejects([&] { scene::Scene::load(file); },
                "unsupported version 99 for fps-scene; expected 1..22");
        write("fps-scene 1\nentity 1 old\ntransform 0 0 0 1 1 1\nmesh 1 1 1 1 1 1 7\nend\n");
        const auto legacy = scene::Scene::load(file);
        require(legacy.entities().front().transform.rotation.x == 0,
                "version-1 scene migration must supply zero rotation");
        require(legacy.entities().front().collider.shape == scene::ColliderShape::Box &&
                    legacy.entities().front().collider.target == 7,
                "version-1/2 target must migrate to a matching static box collider");
        write("fps-scene 1\r\nentity 2 crlf\r\ntransform 0 0 0 1 1 1\r\n"
              "mesh 1 1 1 1 1 1 0\r\nend\r\n");
        require(scene::Scene::load(file).find(2)->collider.collisionEnabled,
                "legacy CRLF scene records must migrate like LF records");
        write("fps-scene 2\nentity 4 v2\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\nend\n");
        auto version2 = scene::Scene::load(file);
        require(version2.entities().front().id == 4 &&
                    version2.entities().front().transform.rotation.x == 0 &&
                    version2.entities().front().collider.shape == scene::ColliderShape::Box &&
                    version2.entities().front().collider.collisionEnabled,
                "version-2 migration must preserve IDs and supply rotation/collider defaults");
        require(version2.create("next", {}, true, {1, 1, 1, 1}, 1, 0) == 6,
                "entities created after migration must continue above the highest loaded ID");
        write("fps-scene 2\nentity 1 bad\ntransform 0 0 0 1 1 1 0 0\nmesh 1 1 1 1 1 1 0\nend\n");
        rejects([&] { scene::Scene::load(file); }, "malformed transform");
        write("fps-scene 3\nentity 1 bad\ntransform 0 0 0 1 1 1 0 0 0\nmesh 1 1 1 1 1 1 0\n"
              "collider 9 0 1 1 0\nend\n");
        rejects([&] { scene::Scene::load(file); }, "malformed collider");
        write("fps-scene 3\nentity 1 nocoll\ntransform 0 0 0 1 1 1 0 0 0\nmesh 1 1 1 1 1 1 0\n"
              "collider 0 2 0 0 0\nend\n");
        const auto authored = scene::Scene::load(file);
        require(authored.entities().front().collider.shape == scene::ColliderShape::None &&
                    authored.entities().front().collider.motion == scene::ColliderMotion::Dynamic &&
                    !authored.entities().front().collider.collisionEnabled,
                "version-3 collider settings must round-trip exactly");
        write("fps-scene 3\nentity 5 v3\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 0 0 0 0 0\nend\n");
        require(scene::Scene::load(file).find(5)->parent == 0,
                "version-3 migration must supply a root parent");
        require(authored.entities().front().parent == 0 && legacy.entities().front().parent == 0,
                "version-1/2/3 scenes must migrate to root entities");
        const std::string v4Entity = "entity 1 child\ntransform 0 0 0 1 1 1 0 0 0\n"
                                     "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0\n";
        write("fps-scene 4\n" + v4Entity + "parent 9\nend\n");
        rejects([&] { scene::Scene::load(file); }, "parent does not exist");
        write("fps-scene 4\n" + v4Entity + "parent 1\nend\n");
        rejects([&] { scene::Scene::load(file); }, "cycle");
        write("fps-scene 4\n" + v4Entity + "parent nope\nend\n");
        rejects([&] { scene::Scene::load(file); }, "malformed parent");
        write("fps-scene 4\n" + v4Entity +
              "parent 2\nend\n"
              "entity 2 parent\ntransform 3 0 0 1 1 1 0 0 0\nmesh 1 1 1 1 1 1 0\n"
              "collider 1 0 1 1 0\nparent 0\nend\n");
        require(scene::Scene::load(file).worldTransform(1).position.x == 3,
                "forward parent references must resolve after load");
        write("fps-scene 4\nentity 6 v4\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 0 0 0 0 0\nparent 0\nend\n");
        require(scene::Scene::load(file).find(6)->meshAsset.empty(),
                "version-4 migration must supply the empty mesh reference");
        write("fps-scene 5\nentity 1 model\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0\nparent 0\n"
              "asset \"../outside.fpsmesh\"\nend\n");
        rejects([&] { scene::Scene::load(file); }, "outside project root");
        write("fps-scene 5\nentity 1 model\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0\nparent 0\n"
              "asset \"imports/model.fpsmesh\"\nend\n");
        require(scene::Scene::load(file).find(1)->meshAsset == "imports/model.fpsmesh",
                "scene v5 mesh paths must validate and load");
        write("fps-scene 5\nentity 7 v5\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 0 0 0 0 0\nparent 0\n"
              "asset \"\"\nend\n");
        require(scene::Scene::load(file).find(7)->textureAsset.empty(),
                "version-5 migration must supply the empty texture reference");
        write("fps-scene 6\nentity 1 model\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0\nparent 0\n"
              "asset \"imports/model.fpsmesh\"\ntexture \"../outside.bmp\"\nend\n");
        rejects([&] { scene::Scene::load(file); }, "outside project root");
        write("fps-scene 6\nentity 8 v6\ntransform 0 0 0 1 1 1 0 0 0\n"
              "mesh 1 1 1 1 1 1 0\ncollider 0 0 0 0 0\nparent 0\n"
              "asset \"\"\ntexture \"\"\nend\n");
        const auto version6 = scene::Scene::load(file);
        require(version6.find(8)->gameObject == std::nullopt,
                "version-6 migration must supply empty Game Object data");
        // v8: physics material and collision channels on scene colliders.
        const std::string v7Entity = "fps-scene 7\nentity 9 v7\ntransform 0 0 0 1 1 1 0 0 0\n"
                                     "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0\nparent 0\n"
                                     "asset \"\"\ntexture \"\"\ngameobject \"\"\n"
                                     "weapon-overrides 0\nend\n";
        write(v7Entity);
        const auto version7 = scene::Scene::load(file);
        const auto &migratedCollider = version7.find(9)->collider;
        require(migratedCollider.friction == .2f && migratedCollider.restitution == 0 &&
                    migratedCollider.physicalMaterial.empty() && migratedCollider.layer == 1 &&
                    migratedCollider.mask == 0xffffffffu && migratedCollider.massKg == 0 &&
                    migratedCollider.linearDamping == .05f &&
                    migratedCollider.angularDamping == .05f && migratedCollider.enableGravity,
                "version-7 migration must supply default physics material and channels");
        auto physical = version7;
        auto &authoredCollider = physical.find(9)->collider;
        authoredCollider.friction = 1.25f;
        authoredCollider.restitution = .5f;
        authoredCollider.physicalMaterial = "physics/materials/metal.fpsphysmat";
        authoredCollider.layer = 1u << 4;
        authoredCollider.mask = 0x0000000bu;
        require(!physical.sameContent(version7),
                "physics material edits must mark content changed");
        physical.save(file);
        const auto reloadedPhysical = scene::Scene::load(file);
        require(reloadedPhysical.sameContent(physical),
                "physics material and channels must survive a version-8 save/load");
        const auto v8Entity = [](const std::string &collider) {
            return "fps-scene 8\nentity 9 bad\ntransform 0 0 0 1 1 1 0 0 0\n"
                   "mesh 1 1 1 1 1 1 0\n" +
                   collider +
                   "\nparent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\n"
                   "weapon-overrides 0\nend\n";
        };
        write(v8Entity("collider 1 0 1 1 0 9 0 0 1 1"));
        rejects([&] { scene::Scene::load(file); }, "friction must be 0..4");
        write(v8Entity("collider 1 0 1 1 0 1 0 0 3 1"));
        rejects([&] { scene::Scene::load(file); }, "single channel bit");
        // v9: body physics (mass override, damping, gravity) on scene colliders.
        write(v8Entity("collider 1 2 1 1 0 0.5 0.25 2 1 7"));
        const auto version8 = scene::Scene::load(file);
        const auto &migrated8 = version8.find(9)->collider;
        require(migrated8.friction == .5f && migrated8.mask == 7 && migrated8.massKg == 0 &&
                    migrated8.linearDamping == .05f && migrated8.angularDamping == .05f &&
                    migrated8.enableGravity,
                "version-8 migration must keep material data and supply body physics defaults");
        auto heavy = version8;
        auto &heavyCollider = heavy.find(9)->collider;
        heavyCollider.massKg = 250.5f;
        heavyCollider.linearDamping = 3;
        heavyCollider.angularDamping = 9.5f;
        heavyCollider.enableGravity = false;
        require(!heavy.sameContent(version8), "body physics edits must mark content changed");
        heavy.save(file);
        const auto reloadedHeavy = scene::Scene::load(file);
        require(reloadedHeavy.sameContent(heavy) &&
                    reloadedHeavy.find(9)->collider.massKg == 250.5f &&
                    !reloadedHeavy.find(9)->collider.enableGravity,
                "body physics must survive a version-9 save/load");
        const auto v9Entity = [](const std::string &collider) {
            return "fps-scene 9\nentity 9 bad\ntransform 0 0 0 1 1 1 0 0 0\n"
                   "mesh 1 1 1 1 1 1 0\n" +
                   collider +
                   "\nparent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\n"
                   "weapon-overrides 0\nend\n";
        };
        for (const auto *bad : {"collider 1 2 1 1 0 0.2 0 0 1 1 0.001 0.05 0.05 1",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 200000 0.05 0.05 1",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 0 11 0.05 1",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 0 0.05 -1 1",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 0 0.05 0.05 2"}) {
            write(v9Entity(bad));
            rejects([&] { scene::Scene::load(file); }, "mass must be 0 (automatic)");
        }
        // v10 (ADR 0039): air drag + initial velocity on colliders, optional world-physics.
        write(v9Entity("collider 1 2 1 1 0 0.2 0 0 1 1 12 0.5 0.5 0"));
        const auto version9 = scene::Scene::load(file);
        const auto &migrated9 = version9.find(9)->collider;
        require(migrated9.massKg == 12 && !migrated9.enableGravity &&
                    migrated9.dragCoefficient == 0 && migrated9.initialVelocity.x == 0 &&
                    migrated9.initialVelocity.y == 0 && migrated9.initialVelocity.z == 0 &&
                    version9.world().physics == scene::WorldPhysics{} &&
                    version9.world().physics.gravity == -9.81f &&
                    version9.world().physics.airDensity == 1.225f,
                "version-9 migration must keep body physics and supply drag/velocity defaults");
        auto launched = version9;
        launched.find(9)->collider.dragCoefficient = .47f;
        launched.find(9)->collider.initialVelocity = {3, -2.5f, 1000};
        launched.world().physics = {-1.62f, 1000};
        require(!launched.sameContent(version9), "drag/velocity edits must mark content changed");
        launched.save(file);
        const auto reloadedLaunched = scene::Scene::load(file);
        require(reloadedLaunched.sameContent(launched) &&
                    reloadedLaunched.find(9)->collider.initialVelocity.z == 1000 &&
                    reloadedLaunched.world().physics.gravity == -1.62f,
                "drag, initial velocity and world physics must survive a version-10 save/load");
        const auto v10Entity = [](const std::string &collider) {
            return "fps-scene 10\nentity 9 bad\ntransform 0 0 0 1 1 1 0 0 0\n"
                   "mesh 1 1 1 1 1 1 0\n" +
                   collider +
                   "\nparent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\n"
                   "weapon-overrides 0\nend\n";
        };
        for (const auto *bad : {"collider 1 2 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 -0.1 0 0 0",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 5.5 0 0 0",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 0 1001 0 0",
                                "collider 1 2 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 0 0 0 -1001"}) {
            write(v10Entity(bad));
            rejects([&] { scene::Scene::load(file); }, "drag coefficient must be 0..5");
        }
        for (const auto *bad : {"fps-scene 10\nworld-physics -101 1.225\n",
                                "fps-scene 10\nworld-physics 101 1.225\n"}) {
            write(bad);
            rejects([&] { scene::Scene::load(file); }, "gravity is outside");
        }
        write("fps-scene 10\nworld-physics -9.81 -1\n");
        rejects([&] { scene::Scene::load(file); }, "air density is outside");
        write("fps-scene 10\nworld-physics -9.81\n");
        rejects([&] { scene::Scene::load(file); }, "malformed world-physics line");
        auto badWorld = version9;
        badWorld.world().physics.airDensity = 2001;
        rejects([&] { badWorld.save(file); }, "air density is outside");
        // v11 (ADR 0041): editor-only "Solid in Editor" flag; v10 migrates to not solid.
        write(v10Entity("collider 1 0 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 0 0 0 0"));
        const auto version10 = scene::Scene::load(file);
        require(!version10.find(9)->solidInEditor,
                "version-10 migration must default Solid in Editor to off");
        auto solid = version10;
        solid.find(9)->solidInEditor = true;
        require(!solid.sameContent(version10), "Solid in Editor edits must mark content changed");
        solid.save(file);
        {
            std::ifstream saved(file, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(saved),
                                   std::istreambuf_iterator<char>()};
            require(text.rfind("fps-scene 22\n", 0) == 0 &&
                        text.find("\neditor 1\ndestructible 0\nexplosive 0\nphysical-material "
                                  "\"\"\ncollider-overrides 0\nlight 0\naudio 0\nplayer-start "
                                  "0 -1\npost-process-volume 0\nend\n") != std::string::npos,
                    "scene v15 must write the editor, destructible, explosive and "
                    "physical-material records before end");
        }
        const auto reloadedSolid = scene::Scene::load(file);
        require(reloadedSolid.sameContent(solid) && reloadedSolid.find(9)->solidInEditor,
                "Solid in Editor must survive a version-12 save/load");
        for (const auto *bad : {"editor 2", "editor", "editor 1 1", "solid 1"}) {
            write("fps-scene 12\nentity 9 bad\ntransform 0 0 0 1 1 1 0 0 0\n"
                  "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 0 0 0 0\n"
                  "parent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\nweapon-overrides 0\n" +
                  std::string(bad) + "\nend\n");
            rejects([&] { scene::Scene::load(file); }, "malformed editor line");
        }
        // ADR 0040: built-in shape mesh references.
        auto shapes = version9;
        for (const auto shape : scene::builtinShapes) {
            shapes.find(9)->meshAsset = std::string(scene::builtinShapeReference(shape));
            shapes.save(file);
            const auto reloadedShape = scene::Scene::load(file);
            require(reloadedShape.find(9)->meshAsset == scene::builtinShapeReference(shape) &&
                        scene::builtinShapeFromReference(reloadedShape.find(9)->meshAsset) == shape,
                    "built-in shape ids must survive save/load");
        }
        require(scene::builtinShapeFromReference("") == scene::BuiltinShape::Cube &&
                    version9.find(9)->meshAsset.empty(),
                "a legacy empty mesh reference must stay the built-in cube");
        require(!scene::builtinShapeFromReference("builtin:torus") &&
                    !scene::builtinShapeFromReference("meshes/a.fpsmesh") &&
                    scene::isBuiltinMeshReference("builtin:torus"),
                "unknown built-in ids and project meshes must not resolve to a shape");
        {
            std::string invalid = v10Entity("collider 1 0 1 1 0 0.2 0 0 1 1 0 0.05 0.05 1 0 0 0 0");
            invalid.replace(invalid.find("asset \"\""), 8, "asset \"builtin:torus\"");
            write(invalid);
            rejects([&] { scene::Scene::load(file); }, "unknown built-in mesh");
        }
        shapes.find(9)->meshAsset = "builtin:torus";
        rejects([&] { shapes.save(file); }, "unknown built-in mesh");
        // Legacy scenes receive modern lighting defaults and migrate their global grade into an
        // Unbound Post Process Volume. Level anti-aliasing becomes transient project migration
        // data.
        require(version7.world() == scene::WorldSettings{},
                "legacy scenes without world records get the modern world defaults");
        const auto &defaultLighting = version7.world().lighting;
        require(defaultLighting.sunDirection.y > .7f &&
                    defaultLighting.sunColor.x > defaultLighting.sunColor.y &&
                    defaultLighting.sunColor.y > defaultLighting.sunColor.z &&
                    defaultLighting.skyAmbient.y > 0 && defaultLighting.skyAmbient.y <= .25f &&
                    defaultLighting.groundAmbient.y < .1f && defaultLighting.castShadows,
                "legacy defaults must include an elevated warm sun, sky ambient and shadows");
        require(version7.entities().size() == 2 && version7.find(10)->postProcessVolume &&
                    version7.find(10)->postProcessVolume->mode ==
                        scene::PostProcessVolumeMode::Unbound &&
                    version7.find(10)->postProcessVolume->exposure == 1 &&
                    version7.find(10)->postProcessVolume->contrast > 1 &&
                    version7.legacyAntiAliasing() == true,
                "legacy world grade and FXAA must migrate to an Unbound volume and project hint");
        auto graded = version7;
        auto &grade = *graded.find(10)->postProcessVolume;
        grade.exposure = 1.5f;
        grade.tonemapper = 2;
        grade.contrast = 1.1f;
        grade.saturation = .8f;
        grade.vignette = .35f;
        grade.overrides = scene::postProcessVolumeImplementedFields;
        graded.world().lighting.sunDirection = {0.25f, 0.91f, -0.35f};
        graded.world().lighting.sunColor = {1.2f, 0.85f, 0.62f};
        graded.world().lighting.sunIntensity = 2.75f;
        graded.world().lighting.skyAmbient = {0.3f, 0.4f, 0.7f};
        graded.world().lighting.groundAmbient = {0.12f, 0.11f, 0.09f};
        graded.world().lighting.horizonColor = {0.55f, 0.7f, 0.9f};
        graded.world().lighting.zenithColor = {0.05f, 0.18f, 0.4f};
        graded.world().lighting.castShadows = false;
        require(!graded.sameContent(version7),
                "world lighting and volume edits must mark content changed");
        graded.save(file);
        const auto reloadedGraded = scene::Scene::load(file);
        require(reloadedGraded.world() == graded.world() &&
                    reloadedGraded.find(10)->postProcessVolume ==
                        graded.find(10)->postProcessVolume,
                "world lighting and volume settings must survive save/load");
        graded.find(10)->postProcessVolume->exposure = 0;
        rejects([&] { graded.save(file); }, "post-process volume exposure is out of range");
        write("fps-scene 8\nworld-post 1 7 1 1 0\n");
        rejects([&] { scene::Scene::load(file); },
                "migrated post-process tonemapper is out of range");
        write("fps-scene 8\nworld-post 1 0 1 1\n");
        rejects([&] { scene::Scene::load(file); },
                "cannot migrate malformed version-20 world-post");
        write("fps-scene 11\nworld-post 1 0 1 1 0\n");
        const auto migratedLighting = scene::Scene::load(file);
        require(migratedLighting.world().lighting == scene::WorldLighting{} &&
                    migratedLighting.entities().size() == 1 &&
                    migratedLighting.entities()[0].postProcessVolume &&
                    migratedLighting.legacyAntiAliasing() == true,
                "legacy scene defaults and explicit FXAA must migrate to the new owners");
        write("fps-scene 20\nworld-post 1 2 1.08 1 0 0\n");
        auto migratedNoAa = scene::Scene::load(file);
        require(migratedNoAa.legacyAntiAliasing() == false,
                "a legacy per-level FXAA-off flag must migrate to Project Settings as None");
        migratedNoAa.save(file);
        {
            std::ifstream saved(file, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(saved),
                                   std::istreambuf_iterator<char>()};
            require(text.find("world-post") == std::string::npos &&
                        text.find("legacy-aa-migration 0\n") != std::string::npos,
                    "saving removes legacy World Settings and retains AA migration context");
        }
        require(
            scene::Scene::load(file).legacyAntiAliasing() == false,
            "legacy AA migration context survives a scene save until Project Settings is saved");
        write("fps-scene 12\nworld-light 0 0 0 1 1 1 1 1 .2 .3 .4 .1 .1 .1 .4 .5 .6 .1 .2 .3\n");
        rejects([&] { scene::Scene::load(file); }, "sun direction must be finite and non-zero");
        write("fps-scene 12\nworld-light 0 .707 .707 1 1 1 1 2 .2 .3 .4 .1 .1 .1 .4 .5 .6 .1 .2 "
              ".3\n");
        rejects([&] { scene::Scene::load(file); }, "malformed world-light line");
        write("not-a-scene 1\n");
        rejects([&] { scene::Scene::load(file); }, "fps-scene header");
        write("fps-scene 1\nentity 1 a\ntransform 0 0 0 1 1 1\nmesh 1 1 1 1 1 1 0\nend\n"
              "entity 1 b\ntransform 0 0 0 1 1 1\nmesh 1 1 1 1 1 1 0\nend\n");
        rejects([&] { scene::Scene::load(file); }, "unique and increasing");
        write("fps-scene 1\nentity 1 a\ntransform 0 0 0 0 1 1\nmesh 1 1 1 1 1 1 0\nend\n");
        rejects([&] { scene::Scene::load(file); }, "positive scale");
        rejects([&] { scene::Scene::load(root.path / "missing.fps"); }, "could not be opened");

        scene::Scene ids;
        const auto firstId = ids.create("first", {}, true, {1, 1, 1, 1}, 1, 0);
        const auto secondId = ids.create("second", {}, true, {1, 1, 1, 1}, 1, 0);
        require(ids.destroy(firstId), "stable-ID fixture must delete its first entity");
        const auto thirdId = ids.create("third", {}, true, {1, 1, 1, 1}, 1, 0);
        require(firstId == 1 && secondId == 2 && thirdId == 3,
                "scene-local entity IDs must be monotonic and never reused after deletion");
        ids.save(file);
        std::ifstream orderedInput(file, std::ios::binary);
        const std::string orderedText{std::istreambuf_iterator<char>(orderedInput),
                                      std::istreambuf_iterator<char>()};
        require(orderedText.find("entity 2 second") < orderedText.find("entity 3 third"),
                "scene output must be ordered by stable entity ID");

        std::cout << "Scene create/destroy/find, versioned atomic save/load, corruption rejection "
                     "and independence checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
