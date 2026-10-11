#include "projects/fps-editor/viewport-nav.hpp"
#include "projects/fps-editor/viewport-tools.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << __FILE__ << ':' << __LINE__ << " check failed: " #condition "\n";         \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)

namespace {
bool near(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

fps::core::Vec3 pivotPoint(const fps::core::Camera &camera) {
    return fps::editor::nav::pivotOf(camera).point;
}
} // namespace

int main() {
    namespace nav = fps::editor::nav;
    using fps::core::Camera;
    using fps::core::Vec3;

    // Click-to-align keeps the pivot and looks along the clicked axis.
    {
        Camera cam;
        cam.position = {-13, 11, 20};
        cam.yaw = -0.56f;
        cam.pitch = -0.4f;
        const auto pivot = nav::pivotOf(cam);
        nav::alignToAxis(cam, 0, true); // view from +X: look toward -X
        const auto f1 = nav::forward(cam);
        CHECK(near(f1.x, -1) && near(f1.y, 0) && near(f1.z, 0));
        CHECK(near(cam.position.x + f1.x * pivot.distance, pivot.point.x, 1e-2f) &&
              near(cam.position.y + f1.y * pivot.distance, pivot.point.y, 1e-2f) &&
              near(cam.position.z + f1.z * pivot.distance, pivot.point.z, 1e-2f));
        nav::alignToAxis(cam, 2, true); // front
        CHECK(near(nav::forward(cam).z, -1));
        nav::alignToAxis(cam, 1, true); // top: exactly down, not clamped to the free-look limit
        CHECK(near(nav::forward(cam).y, -1, 1e-5f));
        CHECK(std::string(nav::viewName(cam)) == "Top");
        // Top squares the yaw to a world axis (up on screen is -Z for yaw 0).
        const float quarter = std::abs(std::remainder(cam.yaw, 1.5707963f));
        CHECK(quarter < 1e-4f);
        nav::alignToAxis(cam, 1, false);
        CHECK(std::string(nav::viewName(cam)) == "Bottom");
        nav::alignToAxis(cam, 2, true);
        CHECK(std::string(nav::viewName(cam)) == "Front");
        nav::alignToAxis(cam, 2, false);
        CHECK(std::string(nav::viewName(cam)) == "Back");
        nav::alignToAxis(cam, 0, true);
        CHECK(std::string(nav::viewName(cam)) == "Right");
        nav::alignToAxis(cam, 0, false);
        CHECK(std::string(nav::viewName(cam)) == "Left");
        cam.yaw += .3f;
        CHECK(std::string(nav::viewName(cam)) == "User");
        // +X of a front view points right on screen, +Y up, +Z toward the viewer.
        nav::alignToAxis(cam, 2, true);
        const auto px = nav::projectAxis(cam, {1, 0, 0});
        const auto py = nav::projectAxis(cam, {0, 1, 0});
        const auto pz = nav::projectAxis(cam, {0, 0, 1});
        CHECK(px.x > 0.99f && py.y > 0.99f && pz.depth < -0.99f);
    }

    // Snapping: a second click on the same end flips to the opposite end; auto-ortho switches the
    // projection while keeping the pivot, and the setting off keeps perspective.
    {
        Camera cam;
        const float aspect = 16.f / 9.f;
        const auto pivot = pivotPoint(cam);
        nav::snapToAxis(cam, 1, true, true, aspect);
        CHECK(cam.orthographic && std::string(nav::viewName(cam)) == "Top");
        const auto top = pivotPoint(cam);
        CHECK(near(top.x, pivot.x, 1e-2f) && near(top.y, pivot.y, 1e-2f) &&
              near(top.z, pivot.z, 1e-2f));
        nav::snapToAxis(cam, 1, true, true, aspect); // same end again: opposite
        CHECK(std::string(nav::viewName(cam)) == "Bottom");
        nav::snapToAxis(cam, 1, true, true, aspect);
        CHECK(std::string(nav::viewName(cam)) == "Top");
        Camera keep;
        nav::snapToAxis(keep, 2, true, false, aspect);
        CHECK(!keep.orthographic && std::string(nav::viewName(keep)) == "Front");
    }

    // The pivot of a perspective camera is where its view ray meets the ground; looking up or
    // away from the ground falls back to a fixed distance ahead. Orthographic cameras sit a fixed
    // distance behind it.
    {
        Camera cam;
        cam.position = {2, 10, -3};
        cam.pitch = -std::asin(.6f); // sin = .6 -> ground hit at 10 / .6 along the ray
        const auto pivot = nav::pivotOf(cam);
        CHECK(near(pivot.point.y, 0, 1e-3f) && near(pivot.distance, 10.f / .6f, 1e-2f));
        cam.pitch = .2f;
        CHECK(near(nav::pivotOf(cam).distance, nav::defaultPivotDistance));
        cam.pitch = -.0001f;
        CHECK(near(nav::pivotOf(cam).distance, nav::defaultPivotDistance));
        cam.position = {0, 500, 0};
        cam.pitch = -1.5f;
        CHECK(nav::pivotOf(cam).distance <= 80.f);
        cam.orthographic = true;
        CHECK(near(nav::pivotOf(cam).distance, nav::orthoPivotDistance));
        // Dragging with a fixed pivot keeps it put even when the ray leaves the ground.
        Camera drag;
        drag.position = {0, 10, 0};
        drag.pitch = -.3f;
        const auto fixed = nav::pivotOf(drag);
        for (int i = 0; i < 30; ++i)
            nav::orbit(drag, 0, -6, fixed); // look up past the horizon
        const auto f = nav::forward(drag);
        CHECK(f.y > 0);
        CHECK(near(drag.position.x + f.x * fixed.distance, fixed.point.x, 1e-2f) &&
              near(drag.position.y + f.y * fixed.distance, fixed.point.y, 1e-2f));
    }

    // Gizmo hit testing: the nearest end (smallest depth) under the pointer wins; misses are -1.
    {
        const std::array<nav::GizmoEndHit, 3> ends{{{100, 100, 0.9f, 10},  // behind
                                                    {104, 100, -0.8f, 10}, // in front, overlapping
                                                    {160, 100, 0.f, 8}}};
        CHECK(nav::hitTestGizmo(ends.data(), 3, 102, 100) == 1);
        CHECK(nav::hitTestGizmo(ends.data(), 3, 92, 100) == 0);
        CHECK(nav::hitTestGizmo(ends.data(), 3, 160, 107) == 2);
        CHECK(nav::hitTestGizmo(ends.data(), 3, 160, 109) == -1);
        CHECK(nav::hitTestGizmo(ends.data(), 3, 0, 0) == -1);
        // Drawn ends come from projectAxis: in a front view +X is right of centre, -X left.
        Camera cam;
        nav::alignToAxis(cam, 2, true);
        const auto plusX = nav::projectAxis(cam, nav::axisVector(0, true));
        const auto minusX = nav::projectAxis(cam, nav::axisVector(0, false));
        CHECK(plusX.x > .99f && minusX.x < -.99f);
    }

    // Pan / dolly / orbit.
    {
        Camera cam;
        nav::alignToAxis(cam, 2, true);
        const auto before = cam.position;
        nav::pan(cam, 10, 0);
        CHECK(cam.position.x < before.x);
        nav::dolly(cam, -10);
        CHECK(cam.position.z < before.z);
        Camera orb;
        const auto pivot = pivotPoint(orb);
        nav::orbit(orb, 40, 20);
        const auto after = pivotPoint(orb);
        CHECK(near(after.x, pivot.x, 1e-2f) && near(after.z, pivot.z, 1e-2f));
    }

    // Orthographic: entering keeps the framing at the pivot, zoom changes the width instead of the
    // position, pan moves content one pixel per pixel, leaving restores perspective.
    {
        Camera cam;
        cam.verticalFov = 1.f;
        const float aspect = 2.f;
        const auto pivot = pivotPoint(cam);
        const float pivotDistance = nav::pivotOf(cam).distance;
        const float widthAtPivot = 2.f * std::tan(.5f) * aspect * pivotDistance;
        nav::enterOrthographic(cam, aspect);
        CHECK(cam.orthographic && near(cam.orthographicWidth, widthAtPivot, 1e-3f));
        const auto orthoPivot = pivotPoint(cam);
        CHECK(near(orthoPivot.x, pivot.x, 1e-2f) && near(orthoPivot.y, pivot.y, 1e-2f) &&
              near(orthoPivot.z, pivot.z, 1e-2f));
        const auto position = cam.position;
        const float width = cam.orthographicWidth;
        nav::dolly(cam, -20);
        CHECK(cam.orthographicWidth < width && cam.position == position);
        nav::dolly(cam, 20);
        CHECK(near(cam.orthographicWidth, width, 1e-3f));
        nav::pan(cam, 100, 0, 0.02f, 1000);
        const float moved = position.x - cam.position.x;
        const auto right = nav::right(cam);
        CHECK(near(std::abs(moved), width / 1000.f * 100.f * std::abs(right.x), 1e-3f));
        cam.position = position;
        nav::leaveOrthographic(cam, aspect);
        CHECK(!cam.orthographic);
        const auto leftPivot = pivotPoint(cam);
        CHECK(near(leftPivot.x, pivot.x, 1e-2f) && near(leftPivot.y, pivot.y, 1e-2f) &&
              near(leftPivot.z, pivot.z, 1e-2f));
        CHECK(near(cam.position.x, pivotPoint(cam).x - nav::forward(cam).x * pivotDistance, 1e-2f));
    }

    // Orthographic picking and projection in the editor viewport.
    {
        using namespace fps::editor;
        const Viewport viewport{100, 50, 800, 400};
        Camera cam;
        cam.position = {0, 0, 30};
        cam.yaw = 0;
        cam.pitch = 0;
        cam.orthographic = true;
        cam.orthographicWidth = 16; // 50 px per metre

        // Parallel rays: every pixel shoots along the view direction.
        const auto centre = viewportRay(cam, viewport, {500, 250});
        const auto corner = viewportRay(cam, viewport, {100, 50});
        CHECK(near(centre.direction.z, -1) && near(corner.direction.z, -1));
        CHECK(near(centre.origin.x, 0) && near(centre.origin.y, 0));
        CHECK(near(corner.origin.x, -8, 1e-3f) && near(corner.origin.y, 4, 1e-3f));
        CHECK(near(corner.origin.z, 30));

        // Project and ray are inverse of each other.
        const auto screen = project(cam, viewport, {3, -2, -7});
        CHECK(screen && near(screen->x, 500 + 3 * 50, 1e-2f) &&
              near(screen->y, 250 + 2 * 50, 1e-2f));
        const auto back = viewportRay(cam, viewport, *screen);
        CHECK(near(back.origin.x, 3, 1e-3f) && near(back.origin.y, -2, 1e-3f));

        // A box at x = 3 is picked at its screen position, and the nearer of two boxes on the
        // same ray wins regardless of distance (no perspective).
        fps::scene::Scene world;
        const auto behind =
            world.create("far", {{3, -2, -10}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
        const auto nearBox =
            world.create("near", {{3, -2, 10}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
        CHECK(pick(world.entities(), cam, viewport, *screen) == nearBox);
        // 0.16 m right of the centre still hits the 1 m box; 0.8 m right misses.
        CHECK(pick(world.entities(), cam, viewport, {screen->x + 8, screen->y}) == nearBox);
        CHECK(pick(world.entities(), cam, viewport, {screen->x + 40, screen->y}) == 0);
        (void)behind;

        // Gizmo handles keep a constant size in pixels: one pixel is a fixed world length.
        CHECK(near(worldPerPixel(cam, viewport, 5), 0.02f, 1e-5f) &&
              near(worldPerPixel(cam, viewport, 500), 0.02f, 1e-5f));
        Camera perspective;
        CHECK(worldPerPixel(perspective, viewport, 20) > worldPerPixel(perspective, viewport, 5));

        // Frame Selected fits the selection and keeps the orthographic distance.
        fps::scene::Transform target;
        target.position = {4, 1, 0};
        target.scale = {4, 4, 4};
        frameCamera(cam, target, viewport.width / viewport.height);
        CHECK(near(cam.position.x, 4, 1e-3f) && near(cam.position.y, 1, 1e-3f));
        CHECK(near(cam.position.z, orthoViewDistance, 1e-3f));
        CHECK(cam.orthographicWidth >= 2 * std::sqrt(48.f) * .5f * 2.f);
    }

    // Absolute gizmo views: every dot maps to a fixed view whatever the camera did before, the
    // pivot and distance never drift across snaps, and the facing dot toggles to the opposite.
    {
        struct Case {
            int axis;
            bool positive;
            const char *name;
        };
        const Case cases[]{{0, true, "Right"},   {0, false, "Left"}, {1, true, "Top"},
                           {1, false, "Bottom"}, {2, true, "Front"}, {2, false, "Back"}};
        const float aspect = 16.f / 9.f;
        Camera cam;
        cam.position = {7, 5, -9};
        cam.yaw = 2.1f;
        cam.pitch = -.7f;
        nav::GizmoPivot pivot;
        nav::SnapAnimation anim;
        nav::ensureGizmoPivot(pivot, cam, nullptr);
        const auto point = pivot.point;
        const float distance = pivot.distance;
        // A pseudo-random walk over all six dots, with free orbits in between.
        unsigned seed = 7;
        for (int step = 0; step < 60; ++step) {
            seed = seed * 1103515245u + 12345u;
            const auto &c = cases[(seed >> 16) % 6];
            if (step % 3 == 0)
                nav::orbitAbout(cam, static_cast<float>((seed >> 8) % 90) - 45,
                                static_cast<float>((seed >> 4) % 60) - 30, pivot.point);
            nav::rememberGizmoView(pivot, cam);
            const bool wasFacing = nav::isAlignedTo(cam, c.axis, c.positive);
            nav::beginSnap(cam, anim, pivot, c.axis, c.positive, false, aspect, nullptr);
            while (nav::stepSnap(cam, anim, 0.05f)) {
            }
            nav::rememberGizmoView(pivot, cam);
            // Lands exactly on the absolute view (or the opposite one when it was facing us).
            const bool expectPositive = wasFacing ? !c.positive : c.positive;
            CHECK(nav::isAlignedTo(cam, c.axis, expectPositive));
            float yaw = 0, pitch = 0;
            nav::canonicalView(c.axis, expectPositive, yaw, pitch);
            CHECK(near(cam.pitch, pitch, 1e-5f) &&
                  near(std::remainder(cam.yaw - yaw, 6.2831853f), 0, 1e-5f));
            // The pivot point stays on the view axis at the same distance, with no drift.
            const auto f = nav::forward(cam);
            CHECK(near(cam.position.x + f.x * distance, point.x, 1e-3f) &&
                  near(cam.position.y + f.y * distance, point.y, 1e-3f) &&
                  near(cam.position.z + f.z * distance, point.z, 1e-3f));
            CHECK(near(pivot.distance, distance, 1e-6f) && pivot.point == point);
        }
        // Canonical conventions.
        nav::beginSnap(cam, anim, pivot, 1, true, false, aspect, nullptr);
        while (nav::stepSnap(cam, anim, 0.05f)) {
        }
        nav::rememberGizmoView(pivot, cam);
        CHECK(std::string(nav::viewName(cam)) == "Top" ||
              std::string(nav::viewName(cam)) == "Bottom");
        nav::beginSnap(cam, anim, pivot, 1, true, false, aspect, nullptr);
        while (nav::stepSnap(cam, anim, 0.05f)) {
        }
        nav::rememberGizmoView(pivot, cam);
        const auto first = std::string(nav::viewName(cam));
        nav::beginSnap(cam, anim, pivot, 1, true, false, aspect, nullptr); // facing dot toggles
        while (nav::stepSnap(cam, anim, 0.05f)) {
        }
        CHECK(first != std::string(nav::viewName(cam)));
        // Side views keep world up on screen.
        nav::beginSnap(cam, anim, pivot, 0, true, false, aspect, nullptr);
        while (nav::stepSnap(cam, anim, 0.05f)) {
        }
        CHECK(near(nav::up(cam).y, 1.f, 1e-4f));
        // A move by anything else (fly, pan) re-derives the pivot from the new view.
        nav::rememberGizmoView(pivot, cam);
        cam.position.x += 5;
        nav::ensureGizmoPivot(pivot, cam, nullptr);
        CHECK(!(pivot.point == point));
        // With a selection the pivot is its centre, kept across snaps.
        const Vec3 selection{3, 1, 3};
        cam.position = {-6, 4, 8};
        nav::ensureGizmoPivot(pivot, cam, &selection);
        CHECK(pivot.point == selection);
        const float selectionDistance = pivot.distance;
        for (int i = 0; i < 6; ++i) {
            nav::beginSnap(cam, anim, pivot, i / 2, i % 2 == 0, false, aspect, &selection);
            while (nav::stepSnap(cam, anim, 0.05f)) {
            }
            nav::rememberGizmoView(pivot, cam);
            CHECK(pivot.point == selection && near(pivot.distance, selectionDistance, 1e-6f));
        }
        // Overlapping dots: the front-most (smallest depth) one is hit.
        const std::array<nav::GizmoEndHit, 2> stacked{{{50, 50, 0.99f, 9}, {50, 50, -0.99f, 9}}};
        CHECK(nav::hitTestGizmo(stacked.data(), 2, 50, 50) == 1);
    }

    std::cout << "Viewport navigation tests passed\n";
    return 0;
}
