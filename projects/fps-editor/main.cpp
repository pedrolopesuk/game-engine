#include "engine/animation/animation-system.hpp"
#include "engine/audio/audio-system.hpp"
#include "engine/audio/sound-cue-player.hpp"
#include "engine/core/camera.hpp"
#include "engine/core/log.hpp"
#include "engine/gameplay/death-flow.hpp"
#include "engine/gameplay/gameplay-content.hpp"
#include "engine/gameplay/gameplay-framework.hpp"
#include "engine/gameplay/match-flow.hpp"
#include "engine/gameplay/match-hud.hpp"
#include "engine/input/input-manager.hpp"
#include "engine/navigation/navigation-system.hpp"
#include "engine/physics/body-sync.hpp"
#include "engine/physics/world.hpp"
#include "engine/platform/window-native.hpp"
#include "engine/platform/window.hpp"
#include "engine/renderer/post-process-volumes.hpp"
#include "engine/renderer/renderer.hpp"
#include "engine/renderer/video-settings.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/material-import.hpp"
#include "engine/scene/property-reflection.hpp"
#include "engine/scene/scene-lights.hpp"
#include "engine/scene/scene.hpp"
#include "engine/script/script.hpp"
#include "engine/ui/game-ui.hpp"
#include "gameplay/fps/bot-squad.hpp"
#include "gameplay/fps/character-presentation.hpp"
#include "gameplay/fps/held-weapon.hpp"
#include "gameplay/fps/player.hpp"
#include "gameplay/fps/weapon-feedback.hpp"
#include "gameplay/fps/weapon-loadout.hpp"
#include "gameplay/fps/world-markers.hpp"
#include "gameplay/graph-runtime.hpp"
#include "projects/fps-editor/ai-editor-ui.hpp"
#include "projects/fps-editor/asset-browser.hpp"
#include "projects/fps-editor/asset-editor-host.hpp"
#include "projects/fps-editor/blueprint-document.hpp"
#include "projects/fps-editor/blueprint-host.hpp"
#include "projects/fps-editor/collision-settings.hpp"
#include "projects/fps-editor/content-browser.hpp"
#include "projects/fps-editor/context-actions.hpp"
#include "projects/fps-editor/data-editors.hpp"
#include "projects/fps-editor/drag-field-input.hpp"
#include "projects/fps-editor/editor-commands.hpp"
#include "projects/fps-editor/editor-layout.hpp"
#include "projects/fps-editor/editor-style.hpp"
#include "projects/fps-editor/editor-transactions.hpp"
#include "projects/fps-editor/gameplay-asset-editors.hpp"
#include "projects/fps-editor/multi-edit.hpp"
#include "projects/fps-editor/placement.hpp"
#include "projects/fps-editor/project.hpp"
#include "projects/fps-editor/resolved-instance-cache.hpp"
#include "projects/fps-editor/scene-panel.hpp"
#include "projects/fps-editor/selection-set.hpp"
#include "projects/fps-editor/shape-actors.hpp"
#include "projects/fps-editor/ui-style-editor.hpp"
#include "projects/fps-editor/viewport-icons.hpp"
#include "projects/fps-editor/viewport-nav.hpp"
#include "projects/fps-editor/viewport-tools.hpp"
#include "projects/fps-editor/widget-designer-ui.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#include <cstdlib>
#endif

#include <algorithm>
#include <bit>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Last: pulls in <windows.h> on Windows.
#include "projects/fps-editor/asset-window-host.hpp"
#include "projects/fps-editor/content-folders.hpp"
#include "projects/fps-editor/native-menu.hpp"
#include "projects/fps-editor/viewport-backend.hpp"

namespace {
using namespace fps::editor;

constexpr std::array<fps::core::Vec3, 3> moveAxes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};

struct ViewportDrag {
    std::uint64_t entity = 0;
    int axis = -1;
    fps::scene::Transform origin;
    float coordinate = 0;
    fps::editor::TransformTool tool = fps::editor::TransformTool::Move;
    fps::core::Vec3 direction;
    float length = 1;
    fps::scene::Scene sceneBefore;
    bool dirtyBefore = false;
    // Placement (ADR 0041), captured when a Move drag starts: the dragged subtree's bounds, the
    // Solid in Editor obstacles and the subtree ids excluded from surface picking.
    fps::editor::Aabb movingBounds;
    std::vector<fps::editor::Aabb> solids;
    std::vector<std::uint64_t> excluded;
    std::vector<fps::scene::Entity> surfaceEntities;
    // Multi-selection (ADR 0042): selection roots moved with the primary (`entity`), their world
    // transforms and placement bounds when the drag started.
    std::vector<std::uint64_t> members;
    std::vector<fps::scene::Transform> memberOrigins;
    std::vector<fps::editor::Aabb> memberBounds;
};

// Axis index of the gizmo's centre handle, shown for Move while Surface Snap is on.
constexpr int surfaceHandle = 3;

struct PlacementContext {
    std::vector<std::uint64_t> moving;
    fps::editor::Aabb bounds;
    std::vector<fps::editor::Aabb> rootBounds; // per root, in `roots` order
    std::vector<fps::editor::Aabb> solids;
    std::vector<fps::editor::Aabb> surfaces;
};

// Bounds of the subtrees rooted at `roots` (each: visible meshes, or the root alone when none are
// visible; `bounds` merges them), plus Solid in Editor obstacles and visible surfaces outside
// those subtrees.
PlacementContext placementContext(const fps::scene::Scene &scene,
                                  std::span<const std::uint64_t> roots,
                                  const std::vector<fps::scene::Entity> &world) {
    PlacementContext context;
    std::vector<std::vector<std::uint64_t>> subtrees;
    for (const auto root : roots) {
        subtrees.push_back(fps::editor::subtree(scene, root));
        context.moving.insert(context.moving.end(), subtrees.back().begin(), subtrees.back().end());
    }
    const auto inMoving = [&](std::uint64_t id) {
        return std::find(context.moving.begin(), context.moving.end(), id) != context.moving.end();
    };
    for (std::size_t index = 0; index < roots.size(); ++index) {
        const auto &members = subtrees[index];
        bool hasBounds = false;
        fps::editor::Aabb bounds;
        fps::editor::Aabb rootBounds;
        for (const auto &entity : world) {
            if (std::find(members.begin(), members.end(), entity.id) == members.end())
                continue;
            const auto box = fps::editor::placementBounds(entity);
            if (entity.id == roots[index])
                rootBounds = box;
            if (entity.mesh) {
                bounds = hasBounds ? fps::editor::merged(bounds, box) : box;
                hasBounds = true;
            }
        }
        context.rootBounds.push_back(hasBounds ? bounds : rootBounds);
        context.bounds = index == 0
                             ? context.rootBounds.back()
                             : fps::editor::merged(context.bounds, context.rootBounds.back());
    }
    for (const auto &entity : world) {
        if (inMoving(entity.id))
            continue;
        const auto bounds = fps::editor::placementBounds(entity);
        if (entity.solidInEditor)
            context.solids.push_back(bounds);
        if (entity.mesh)
            context.surfaces.push_back(bounds);
    }
    return context;
}

PlacementContext placementContext(const fps::scene::Scene &scene, std::uint64_t root,
                                  const std::vector<fps::scene::Entity> &world) {
    const std::uint64_t roots[]{root};
    return placementContext(scene, roots, world);
}

enum class PendingDocumentAction { None, Load, OpenScene, OpenProject, CreateProject, Exit };

using EditHistory = fps::editor::EditorTransactions;

struct MoveHandle {
    ImVec2 start;
    ImVec2 end;
    bool visible = false;
    std::vector<ImVec2> ring;
};

std::array<MoveHandle, 3> moveHandles(const fps::scene::Entity &entity,
                                      const fps::core::Camera &camera,
                                      fps::editor::Viewport viewport,
                                      fps::editor::TransformTool tool, bool local = false) {
    std::array<MoveHandle, 3> handles{};
    const auto origin = fps::editor::project(camera, viewport, entity.transform.position);
    if (!origin) {
        return handles;
    }
    const float depth =
        fps::editor::dot(fps::editor::subtract(entity.transform.position, camera.position),
                         fps::editor::forward(camera));
    const float length = 90 * fps::editor::worldPerPixel(camera, viewport, depth);
    for (std::size_t axis = 0; axis < moveAxes.size(); ++axis) {
        const auto direction =
            fps::editor::gizmoAxis(entity.transform, tool, static_cast<int>(axis), local);
        if (tool == fps::editor::TransformTool::Rotate) {
            const auto basis = fps::editor::ringBasis(direction);
            for (int step = 0; step <= 64; ++step) {
                const float angle = static_cast<float>(step) * 6.2831853f / 64;
                const auto point = fps::editor::project(
                    camera, viewport,
                    fps::editor::add(
                        entity.transform.position,
                        fps::editor::scale(
                            fps::editor::add(fps::editor::scale(basis[0], std::cos(angle)),
                                             fps::editor::scale(basis[1], std::sin(angle))),
                            length * .72f)));
                if (!point) {
                    handles[axis].ring.clear();
                    break;
                }
                handles[axis].ring.push_back({point->x, point->y});
            }
            handles[axis].visible = handles[axis].ring.size() == 65;
            continue;
        }
        const auto endpoint = fps::editor::project(
            camera, viewport,
            fps::editor::add(entity.transform.position, fps::editor::scale(direction, length)));
        if (!endpoint) {
            continue;
        }
        const float dx = endpoint->x - origin->x;
        const float dy = endpoint->y - origin->y;
        const float pixels = std::hypot(dx, dy);
        if (pixels < 18) {
            continue;
        }
        handles[axis] = {{origin->x + dx * 12 / pixels, origin->y + dy * 12 / pixels},
                         {endpoint->x, endpoint->y},
                         true};
    }
    return handles;
}

int hoveredHandle(const std::array<MoveHandle, 3> &handles, fps::editor::Point pointer) {
    int hovered = -1;
    float nearest = 8;
    for (int axis = 0; axis < 3; ++axis) {
        const auto &handle = handles[axis];
        if (!handle.visible) {
            continue;
        }
        float distance = 10000;
        if (!handle.ring.empty()) {
            for (std::size_t i = 1; i < handle.ring.size(); ++i) {
                distance =
                    std::min(distance, fps::editor::segmentDistance(
                                           pointer, {handle.ring[i - 1].x, handle.ring[i - 1].y},
                                           {handle.ring[i].x, handle.ring[i].y}));
            }
        } else {
            distance = fps::editor::segmentDistance(pointer, {handle.start.x, handle.start.y},
                                                    {handle.end.x, handle.end.y});
        }
        if (distance < nearest) {
            hovered = axis;
            nearest = distance;
        }
    }
    return hovered;
}

struct InteractOptions {
    fps::editor::TransformTool tool = fps::editor::TransformTool::Move;
    float snapStep = 0;
    bool local = false;
    bool enabled = true;
    bool pointerOverViewport = false;
    bool focused = false;
    bool selectionOnly = false;
    bool surfaceSnap = false;
    // Viewport icons of mesh-less actors (ADR 0050); a click on one selects it before meshes.
    const std::vector<fps::editor::ViewportIcon> *icons = nullptr;
};

// Writes the drag result: the primary's new world transform, and every other selection root
// following it (ADR 0042). Returns false when the scene rejected a transform.
bool applyGroupTransform(fps::scene::Scene &scene, const ViewportDrag &drag,
                         const fps::scene::Transform &primary) {
    try {
        bool primaryIsRoot = false;
        for (std::size_t index = 0; index < drag.members.size(); ++index) {
            if (drag.members[index] == drag.entity) {
                primaryIsRoot = true;
                continue;
            }
            scene.setWorldTransform(
                drag.members[index],
                fps::editor::followPrimary(drag.memberOrigins[index], drag.origin, primary));
        }
        // A primary nested under a selected parent already moved with that parent.
        if (primaryIsRoot || drag.members.empty())
            scene.setWorldTransform(drag.entity, primary);
        return true;
    } catch (const std::exception &error) {
        std::cout << "editor event=transform-rejected detail=" << error.what() << '\n'
                  << std::flush;
        return false;
    }
}

void interactViewport(fps::scene::Scene &scene, fps::editor::SelectionSet &selection,
                      std::uint64_t &selected, const fps::core::Camera &camera,
                      fps::editor::Viewport viewport, ViewportDrag &drag, EditHistory &history,
                      bool &dirty, const InteractOptions &options,
                      const std::function<std::vector<fps::scene::Entity>()> &pickableEntities) {
    const auto &io = ImGui::GetIO();
    const fps::editor::Point pointer{io.MousePos.x, io.MousePos.y};
    if (drag.axis >= 0) {
        auto *entity = scene.find(drag.entity);
        const bool cancelled = !options.enabled || !options.focused ||
                               SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_ESCAPE];
        if (cancelled) {
            scene = drag.sceneBefore;
            dirty = drag.dirtyBefore;
            drag = {};
            return;
        }
        if (!entity || entity->id != selected || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (entity && entity->id == selected) {
                // Record the pre-drag scene so one Ctrl+Z restores the whole move/rotate/scale of
                // every selected actor.
                history.recordScene(drag.sceneBefore);
                dirty = true;
                std::cout << "editor event=transform-committed tool=" << static_cast<int>(drag.tool)
                          << " actors=" << std::max<std::size_t>(1, drag.members.size())
                          << " rotation=" << entity->transform.rotation.x << ','
                          << entity->transform.rotation.y << ',' << entity->transform.rotation.z
                          << " scale=" << entity->transform.scale.x << ','
                          << entity->transform.scale.y << ',' << entity->transform.scale.z << '\n'
                          << std::flush;
            }
            drag = {};
            return;
        }
        const auto ray = fps::editor::viewportRay(camera, viewport, pointer);
        const auto *keys = SDL_GetKeyboardState(nullptr);
        const bool alt = keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT];
        if (drag.axis == surfaceHandle) {
            // Surface Snap: rest the dragged bounds on whatever is under the cursor (ADR 0041).
            const auto hit = fps::editor::raycastSurfaces(ray, drag.surfaceEntities, drag.excluded,
                                                          camera.nearPlane);
            if (hit)
                (void)applyGroupTransform(scene, drag,
                                          fps::editor::placeOnSurface(drag.origin,
                                                                      drag.movingBounds, hit->point,
                                                                      hit->normal));
            return;
        }
        const auto coordinate =
            drag.tool == fps::editor::TransformTool::Rotate
                ? fps::editor::rotationAngle(ray, drag.origin.position, drag.direction)
                : fps::editor::axisCoordinate(ray, drag.origin.position, drag.direction);
        if (coordinate) {
            const float delta = drag.tool == fps::editor::TransformTool::Rotate
                                    ? std::remainder(*coordinate - drag.coordinate, 6.2831853f)
                                    : *coordinate - drag.coordinate;
            auto transform = fps::editor::applyDrag(
                drag.origin, drag.tool, drag.axis, drag.direction, delta, drag.length,
                keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT], options.snapStep,
                options.local);
            // Solid in Editor: translation stops at contact and slides; Alt ignores it. With
            // several actors the most restrictive stop wins (ADR 0042).
            if (fps::editor::placementCollisionActive(drag.tool, alt, !drag.solids.empty())) {
                const auto wanted = fps::editor::subtract(transform.position, drag.origin.position);
                const auto allowed =
                    drag.memberBounds.size() > 1
                        ? fps::editor::clampGroupMove(drag.memberBounds, wanted, drag.solids)
                        : fps::editor::clampMove(drag.movingBounds, wanted, drag.solids);
                transform.position = fps::editor::add(drag.origin.position, allowed);
            }
            (void)applyGroupTransform(scene, drag, transform);
        }
        return;
    }
    if (!options.enabled || !options.focused || !options.pointerOverViewport ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) ||
        !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        return;
    }
    const auto *keys = SDL_GetKeyboardState(nullptr);
    const bool shift = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    const bool ctrl = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
    // A gizmo handle wins over picking (Shift+drag on a Scale handle is uniform scale); elsewhere
    // Shift/Ctrl+click edits the selection.
    if (!options.selectionOnly) {
        if (const auto *entity = scene.find(selected)) {
            auto worldEntity = *entity;
            worldEntity.transform = scene.worldTransform(selected);
            int axis = hoveredHandle(
                moveHandles(worldEntity, camera, viewport, options.tool, options.local), pointer);
            const bool surfaceMove =
                options.surfaceSnap && options.tool == fps::editor::TransformTool::Move;
            if (surfaceMove) {
                if (const auto centre =
                        fps::editor::project(camera, viewport, worldEntity.transform.position);
                    centre && std::abs(pointer.x - centre->x) <= 9 &&
                    std::abs(pointer.y - centre->y) <= 9)
                    axis = surfaceHandle;
            }
            if (axis >= 0) {
                const auto world = pickableEntities();
                const auto roots = fps::editor::selectionRoots(scene, selection.ids());
                auto context = placementContext(scene, roots, world);
                ViewportDrag started;
                started.entity = selected;
                started.axis = axis;
                started.origin = worldEntity.transform;
                started.tool = options.tool;
                started.sceneBefore = scene;
                started.dirtyBefore = dirty;
                started.members = roots;
                for (const auto root : roots)
                    started.memberOrigins.push_back(scene.worldTransform(root));
                started.memberBounds = context.rootBounds;
                // Surface Snap rests the bounds of the primary's own selection root.
                started.movingBounds = context.bounds;
                for (std::size_t index = 0; index < roots.size(); ++index) {
                    const auto members = fps::editor::subtree(scene, roots[index]);
                    if (std::find(members.begin(), members.end(), selected) != members.end())
                        started.movingBounds = context.rootBounds[index];
                }
                started.solids = std::move(context.solids);
                started.excluded = context.moving;
                for (const auto &candidate : world)
                    if (std::find(context.moving.begin(), context.moving.end(), candidate.id) ==
                        context.moving.end())
                        started.surfaceEntities.push_back(candidate);
                if (axis == surfaceHandle) {
                    drag = std::move(started);
                    return;
                }
                const auto direction = fps::editor::gizmoAxis(worldEntity.transform, options.tool,
                                                              axis, options.local);
                const auto ray = fps::editor::viewportRay(camera, viewport, pointer);
                const auto coordinate =
                    options.tool == fps::editor::TransformTool::Rotate
                        ? fps::editor::rotationAngle(ray, worldEntity.transform.position, direction)
                        : fps::editor::axisCoordinate(ray, worldEntity.transform.position,
                                                      direction);
                if (coordinate) {
                    const float depth = fps::editor::dot(
                        fps::editor::subtract(worldEntity.transform.position, camera.position),
                        fps::editor::forward(camera));
                    started.coordinate = *coordinate;
                    started.direction = direction;
                    started.length = 90 * fps::editor::worldPerPixel(camera, viewport, depth);
                    drag = std::move(started);
                    return;
                }
            }
        }
    }
    // Game Object instances keep their mesh in the referenced Blueprint; pick against the same
    // resolved entities the renderer draws, or every Blueprint instance would be unclickable.
    // Click = only the hit; Shift/Ctrl+click toggles it; empty space clears unless modified.
    std::uint64_t hit = 0;
    if (options.icons)
        if (const auto icon = fps::editor::pickIcon(*options.icons, pointer))
            hit = *icon;
    if (hit == 0)
        hit = fps::editor::pick(pickableEntities(), camera, viewport, pointer);
    selection.viewportClick(hit, shift, ctrl);
    selected = selection.primary();
    std::cout << "editor event=selection-changed entity=" << selected
              << " count=" << selection.size() << '\n'
              << std::flush;
}

void drawViewportSelection(const fps::scene::Entity &entity, const fps::core::Camera &camera,
                           fps::editor::Viewport viewport, const ViewportDrag &drag,
                           fps::editor::TransformTool tool, bool local = false,
                           bool surfaceSnap = false) {
    auto *draw = ImGui::GetBackgroundDrawList();
    if (surfaceSnap && tool == fps::editor::TransformTool::Move) {
        // Centre handle: drag it to place the selection on the surface under the cursor.
        if (const auto centre = fps::editor::project(camera, viewport, entity.transform.position)) {
            const auto &mouse = ImGui::GetIO().MousePos;
            const bool hot = drag.axis == surfaceHandle || (std::abs(mouse.x - centre->x) <= 9 &&
                                                            std::abs(mouse.y - centre->y) <= 9);
            draw->AddRectFilled({centre->x - 6, centre->y - 6}, {centre->x + 6, centre->y + 6},
                                hot ? IM_COL32(255, 220, 80, 255) : IM_COL32(235, 235, 240, 220),
                                2);
        }
    }
    draw->PushClipRect({viewport.x, viewport.y},
                       {viewport.x + viewport.width, viewport.y + viewport.height});
    const auto handles = moveHandles(entity, camera, viewport, tool, local);
    const auto &io = ImGui::GetIO();
    const int hovered = hoveredHandle(handles, {io.MousePos.x, io.MousePos.y});
    constexpr ImU32 colors[]{IM_COL32(235, 70, 65, 255), IM_COL32(85, 215, 110, 255),
                             IM_COL32(70, 145, 255, 255)};
    constexpr const char *labels[]{"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        const auto &handle = handles[axis];
        if (!handle.visible) {
            continue;
        }
        const auto color =
            axis == hovered || axis == drag.axis ? IM_COL32(255, 220, 80, 255) : colors[axis];
        if (!handle.ring.empty()) {
            draw->AddPolyline(handle.ring.data(), static_cast<int>(handle.ring.size()), color, 0,
                              1.8f);
            continue;
        }
        draw->AddLine(handle.start, handle.end, color, 2);
        const float dx = handle.end.x - handle.start.x;
        const float dy = handle.end.y - handle.start.y;
        const float length = std::hypot(dx, dy);
        const ImVec2 base{handle.end.x - dx * 10 / length, handle.end.y - dy * 10 / length};
        if (tool == fps::editor::TransformTool::Scale) {
            draw->AddRectFilled({handle.end.x - 4, handle.end.y - 4},
                                {handle.end.x + 4, handle.end.y + 4}, color);
        } else {
            draw->AddTriangleFilled(handle.end,
                                    {base.x - dy * 5 / length, base.y + dx * 5 / length},
                                    {base.x + dy * 5 / length, base.y - dx * 5 / length}, color);
        }
        draw->AddText({handle.end.x + 7, handle.end.y - 8}, color, labels[axis]);
    }
    draw->PopClipRect();
}

// Draws collider wireframes for every collider-enabled entity and dims the rest to show it is
// non-colliding. Purely an editor overlay; the renderer/scene are untouched.
void drawViewportCollision(std::span<const fps::scene::Entity> entities,
                           const fps::core::Camera &camera, fps::editor::Viewport viewport) {
    auto *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({viewport.x, viewport.y},
                       {viewport.x + viewport.width, viewport.y + viewport.height});
    for (const auto &entity : entities) {
        const auto segments = fps::editor::colliderWireframe(entity);
        const bool ignored = entity.collider.shape == fps::scene::ColliderShape::None ||
                             (!entity.collider.collisionEnabled && entity.collider.target == 0);
        const ImU32 color = ignored                       ? IM_COL32(120, 120, 130, 110)
                            : entity.collider.target != 0 ? IM_COL32(255, 90, 90, 200)
                                                          : IM_COL32(90, 220, 255, 200);
        for (const auto &[a, b] : segments) {
            const auto start = fps::editor::project(camera, viewport, a);
            const auto end = fps::editor::project(camera, viewport, b);
            if (start && end) {
                draw->AddLine({start->x, start->y}, {end->x, end->y}, color, 1.4f);
            }
        }
    }
    draw->PopClipRect();
}

void drawViewportNavigation(const fps::navigation::NavigationSystem &navigation,
                            const fps::navigation::PathResult &path,
                            const fps::core::Camera &camera, fps::editor::Viewport viewport,
                            bool stale) {
    auto *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({viewport.x, viewport.y},
                       {viewport.x + viewport.width, viewport.y + viewport.height});
    const auto fill = stale ? IM_COL32(230, 155, 55, 42) : IM_COL32(72, 205, 130, 48);
    const auto edge = stale ? IM_COL32(245, 170, 70, 170) : IM_COL32(90, 230, 150, 190);
    for (const auto &triangle : navigation.debugTriangles()) {
        const auto a = fps::editor::project(camera, viewport, triangle.vertices[0]);
        const auto b = fps::editor::project(camera, viewport, triangle.vertices[1]);
        const auto c = fps::editor::project(camera, viewport, triangle.vertices[2]);
        if (!a || !b || !c)
            continue;
        draw->AddTriangleFilled({a->x, a->y}, {b->x, b->y}, {c->x, c->y}, fill);
        draw->AddTriangle({a->x, a->y}, {b->x, b->y}, {c->x, c->y}, edge, 1.f);
    }
    if (path) {
        for (std::size_t point = 1; point < path.points.size(); ++point) {
            const auto a = fps::editor::project(camera, viewport, path.points[point - 1]);
            const auto b = fps::editor::project(camera, viewport, path.points[point]);
            if (a && b)
                draw->AddLine({a->x, a->y}, {b->x, b->y}, IM_COL32(255, 216, 86, 255), 3.f);
        }
    }
    draw->PopClipRect();
}

void navigateViewport(fps::platform::Window &window, fps::core::Camera &camera,
                      fps::editor::Viewport viewport, const fps::scene::Entity *selected,
                      int &navigation, float wheel, float seconds, bool enabled,
                      bool overViewport) {
    const auto *keys = SDL_GetKeyboardState(nullptr);
    if (!enabled || !window.input().focused() || keys[SDL_SCANCODE_ESCAPE]) {
        if (navigation != 0 && enabled)
            window.setMouseCaptured(false);
        navigation = 0;
        return;
    }
    if (navigation == 0 && overViewport &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            navigation = 1;
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
            navigation = 2;
        else if ((keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) && selected &&
                 ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            navigation = 3;
        if (navigation != 0 && !window.setMouseCaptured(true))
            navigation = 0;
    }
    if (navigation != 0) {
        const int button = navigation == 1   ? ImGuiMouseButton_Right
                           : navigation == 2 ? ImGuiMouseButton_Middle
                                             : ImGuiMouseButton_Left;
        if (!ImGui::IsMouseDown(button)) {
            std::cout << "editor event=camera-navigated mode=" << navigation
                      << " position=" << camera.position.x << ',' << camera.position.y << ','
                      << camera.position.z << '\n'
                      << std::flush;
            window.setMouseCaptured(false);
            navigation = 0;
            return;
        }
        const fps::editor::Point look{window.input().mouseX(), window.input().mouseY()};
        if (navigation == 1) {
            const fps::core::Vec3 movement{
                static_cast<float>(keys[SDL_SCANCODE_D]) - keys[SDL_SCANCODE_A],
                static_cast<float>(keys[SDL_SCANCODE_E]) - keys[SDL_SCANCODE_Q],
                static_cast<float>(keys[SDL_SCANCODE_W]) - keys[SDL_SCANCODE_S]};
            fps::editor::flyCamera(camera, look, movement, std::min(seconds, .1f),
                                   keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]);
        } else if (navigation == 2) {
            const fps::core::Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
            const auto f = fps::editor::forward(camera);
            const fps::core::Vec3 up{-right.z * f.y, right.z * f.x - right.x * f.z, right.x * f.y};
            const auto offset =
                selected ? fps::editor::subtract(camera.position, selected->transform.position)
                         : fps::core::Vec3{0, 0, 5};
            const float distance = std::sqrt(fps::editor::dot(offset, offset));
            const float unit =
                fps::editor::worldPerPixel(camera, viewport, std::max(1.f, distance));
            camera.position = fps::editor::add(
                camera.position, fps::editor::add(fps::editor::scale(right, -look.x * unit),
                                                  fps::editor::scale(up, look.y * unit)));
        } else if (selected) {
            const auto offset =
                fps::editor::subtract(camera.position, selected->transform.position);
            const float radius = std::sqrt(fps::editor::dot(offset, offset));
            fps::editor::flyCamera(camera, look, {}, 0, false);
            camera.position =
                fps::editor::subtract(selected->transform.position,
                                      fps::editor::scale(fps::editor::forward(camera), radius));
        }
    } else if (overViewport && wheel != 0 && camera.orthographic) {
        // Orthographic zoom changes the view size; dollying would not change anything.
        camera.orthographicWidth =
            std::clamp(camera.orthographicWidth * std::pow(.88f, wheel), .5f, 4000.f);
    } else if (overViewport && wheel != 0) {
        camera.position = fps::editor::add(
            camera.position, fps::editor::scale(fps::editor::forward(camera), wheel * .75f));
        std::cout << "editor event=camera-zoomed position=" << camera.position.x << ','
                  << camera.position.y << ',' << camera.position.z << '\n'
                  << std::flush;
    }
}

// Unreal-style Collision editor shared by scene actors, Blueprint collider components and the
// read-only inherited view: shape/motion, one "Collision Enabled" choice mapped onto the engine's
// physics/query switches, object channel, "Responds To" channels and physics material.
template <typename ColliderData>
bool drawCollisionFields(ColliderData &collider, float labelWidth, bool editable,
                         std::optional<float> automaticMass = std::nullopt,
                         const fps::editor::ColliderMixed *mixed = nullptr,
                         std::uint32_t *overridden = nullptr) {
    namespace ui = fps::editor::ui;
    // Fields whose values differ between the selected actors (ADR 0042).
    const fps::editor::ColliderMixed unmixed{};
    const auto &mix = mixed ? *mixed : unmixed;
    // Alt+click resets a field to the component's default-constructed value.
    const ColliderData defaults{};
    bool changed = false;
    // Blueprint instance overrides (ADR 0049): overridden fields get the override color and a
    // reset arrow; edited fields become overrides.
    const ColliderData before = collider;
    std::uint32_t resetFields = 0;
    const auto label = [&](const char *name, std::uint32_t field) {
        if (!overridden)
            ui::propertyLabel(name, labelWidth);
        else if (ui::overridableLabel(name, labelWidth, (*overridden & field) != 0))
            resetFields |= field;
    };
    ImGui::BeginDisabled(!editable);
    static constexpr const char *shapes[]{"None", "Box", "Sphere", "Capsule"};
    static constexpr const char *motions[]{"Static", "Kinematic", "Dynamic"};
    int shape = static_cast<int>(collider.shape);
    label("Shape", fps::scene::ColliderFieldShape);
    ui::setNextFieldMixed(mix.shape);
    if (ui::combo("##collision-shape", &shape, shapes, IM_ARRAYSIZE(shapes))) {
        collider.shape = static_cast<fps::scene::ColliderShape>(shape);
        if (collider.shape == fps::scene::ColliderShape::None) {
            collider.collisionEnabled = false;
            collider.queryEnabled = false;
        } else if (!collider.collisionEnabled && !collider.queryEnabled) {
            collider.collisionEnabled = true;
            collider.queryEnabled = true;
        }
        changed = true;
    }
    int motion = static_cast<int>(collider.motion);
    label("Motion", fps::scene::ColliderFieldMotion);
    ui::setNextFieldMixed(mix.motion);
    if (ui::combo("##collision-motion", &motion, motions, IM_ARRAYSIZE(motions))) {
        collider.motion = static_cast<fps::scene::ColliderMotion>(motion);
        changed = true;
    }
    int enabled = static_cast<int>(
        fps::editor::collisionEnabled(collider.collisionEnabled, collider.queryEnabled));
    label("Collision Enabled", fps::scene::ColliderFieldCollisionEnabled);
    ImGui::BeginDisabled(collider.shape == fps::scene::ColliderShape::None);
    ui::setNextFieldMixed(mix.enabled);
    if (ui::combo("##collision-enabled", &enabled, fps::editor::collisionEnabledNames,
                  IM_ARRAYSIZE(fps::editor::collisionEnabledNames))) {
        fps::editor::applyCollisionEnabled(static_cast<fps::editor::CollisionEnabled>(enabled),
                                           collider.collisionEnabled, collider.queryEnabled);
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Physics blocks movement; Query answers traces, hitscan and overlaps.");

    label("Object Channel", fps::scene::ColliderFieldChannel);
    const auto channel = fps::editor::collisionChannelIndex(collider.layer);
    const char *channelLabel = mix.layer ? fps::editor::mixedValueText
                               : channel && *channel < fps::editor::namedCollisionChannels
                                   ? fps::editor::collisionChannelNames[*channel]
                                   : "Custom channel";
    if (ui::beginCombo("##collision-channel", channelLabel)) {
        for (std::size_t index = 0; index < fps::editor::namedCollisionChannels; ++index) {
            if (ImGui::Selectable(fps::editor::collisionChannelNames[index],
                                  channel && *channel == index)) {
                collider.layer = fps::editor::collisionChannelBit(index);
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Which channel this body belongs to; queries filter by channel.");
    label("Responds To", fps::scene::ColliderFieldResponses);
    ImGui::NewLine();
    if (ImGui::BeginTable("##collision-responses", 2, ImGuiTableFlags_SizingStretchSame)) {
        for (std::size_t index = 0; index < fps::editor::namedCollisionChannels; ++index) {
            ImGui::TableNextColumn();
            bool responds = (collider.mask & fps::editor::collisionChannelBit(index)) != 0;
            ImGui::PushID(static_cast<int>(index));
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,
                                (mix.maskBits & fps::editor::collisionChannelBit(index)) != 0);
            if (ImGui::Checkbox(fps::editor::collisionChannelNames[index], &responds)) {
                collider.mask = fps::editor::withCollisionResponse(collider.mask, index, responds);
                changed = true;
            }
            ImGui::PopItemFlag();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if ((collider.mask >> fps::editor::namedCollisionChannels) != 0)
        ImGui::TextDisabled("Also responds to custom channels 9-32 (preserved).");

    ImGui::Dummy({0, 2});
    ImGui::TextDisabled("Physics Material");
    label("Friction", fps::scene::ColliderFieldFriction);
    ui::setNextFieldMixed(mix.friction);
    changed |= ui::dragFloat("##collision-friction", &collider.friction, defaults.friction, .01f, 0,
                             4, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    label("Restitution", fps::scene::ColliderFieldRestitution);
    ui::setNextFieldMixed(mix.restitution);
    changed |= ui::dragFloat("##collision-restitution", &collider.restitution, defaults.restitution,
                             .01f, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp,
                             "Bounciness: 0 = no bounce, 1 = perfectly elastic.");
    label("Physical Material", fps::scene::ColliderFieldPhysicalMaterial);
    changed |= fps::editor::assetPicker("##collision-physical-material", collider.physicalMaterial,
                                        ".fpsphysmat", "(Project Default)", mix.physicalMaterial);
    ImGui::SetItemTooltip("Physical Material asset: surface type, impact effects and sounds, "
                          "bullet penetration and damage resistance. When set, its friction, "
                          "restitution and density replace the values above in Play.");

    // ADR 0038: body physics only affects simulated (Dynamic) bodies.
    if (collider.motion == fps::scene::ColliderMotion::Dynamic) {
        ImGui::Dummy({0, 2});
        ImGui::TextDisabled("Physics");
        label("Mass (kg)", fps::scene::ColliderFieldMass);
        bool overrideMass = collider.massKg > 0;
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.massKg);
        const bool overrideToggled =
            ImGui::Checkbox("Override##collision-mass-override", &overrideMass);
        ImGui::PopItemFlag();
        if (overrideToggled) {
            collider.massKg = overrideMass ? (automaticMass && *automaticMass >= .01f
                                                  ? std::min(*automaticMass, 100000.f)
                                                  : 1.f)
                                           : 0.f;
            changed = true;
        }
        ImGui::SetItemTooltip("Unchecked: mass is computed from the collider volume at "
                              "1000 kg/m^3. Checked: use the explicit mass below.");
        ImGui::SameLine();
        if (overrideMass) {
            ImGui::SetNextItemWidth(-1);
            ui::setNextFieldMixed(mix.massKg);
            changed |= ui::dragFloat(
                "##collision-mass", &collider.massKg, defaults.massKg, .1f, .01f, 100000, "%.2f",
                ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic,
                "Explicit body mass in kilograms (0.01..100000). Reset returns to automatic.");
        } else if (automaticMass) {
            ImGui::TextDisabled("Auto (%.2f)", *automaticMass);
        } else {
            ImGui::TextDisabled("Auto");
        }
        label("Linear Damping", fps::scene::ColliderFieldLinearDamping);
        ui::setNextFieldMixed(mix.linearDamping);
        changed |=
            ui::dragFloat("##collision-linear-damping", &collider.linearDamping,
                          defaults.linearDamping, .01f, 0, 10, "%.2f", ImGuiSliderFlags_AlwaysClamp,
                          "Drag that slows linear motion (0..10). Engine default 0.05.");
        label("Angular Damping", fps::scene::ColliderFieldAngularDamping);
        ui::setNextFieldMixed(mix.angularDamping);
        changed |= ui::dragFloat("##collision-angular-damping", &collider.angularDamping,
                                 defaults.angularDamping, .01f, 0, 10, "%.2f",
                                 ImGuiSliderFlags_AlwaysClamp,
                                 "Drag that slows spinning (0..10). Engine default 0.05.");
        label("Enable Gravity", fps::scene::ColliderFieldGravity);
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.enableGravity);
        changed |= ImGui::Checkbox("##collision-gravity", &collider.enableGravity);
        ImGui::PopItemFlag();
        ImGui::SetItemTooltip("When off, the body ignores world gravity (floats until pushed).");
        // ADR 0039: air drag and launch velocity.
        label("Drag Coefficient", fps::scene::ColliderFieldDrag);
        ui::setNextFieldMixed(mix.dragCoefficient);
        changed |= ui::dragFloat(
            "##collision-drag", &collider.dragCoefficient, defaults.dragCoefficient, .01f, 0, 5,
            "%.2f", ImGuiSliderFlags_AlwaysClamp,
            "Air drag coefficient (0..5). 0 = no air drag. Sphere ~0.47, cube ~1.05. Drag force "
            "scales with World Settings Air Density, so heavier bodies of the same size fall "
            "faster.");
        label("Initial Velocity", fps::scene::ColliderFieldInitialVelocity);
        float velocity[3]{};
        if constexpr (requires { collider.initialVelocity.x; })
            velocity[0] = collider.initialVelocity.x, velocity[1] = collider.initialVelocity.y,
            velocity[2] = collider.initialVelocity.z;
        else
            velocity[0] = collider.initialVelocityX, velocity[1] = collider.initialVelocityY,
            velocity[2] = collider.initialVelocityZ;
        constexpr float zeroVelocity[3]{};
        if (ui::vectorField("##collision-initial-velocity", velocity, zeroVelocity, .1f, -1000,
                            1000, "%.2f", mix.initialVelocity.data())) {
            for (auto &axis : velocity)
                axis = std::clamp(axis, -1000.f, 1000.f);
            if constexpr (requires { collider.initialVelocity.x; })
                collider.initialVelocity = {velocity[0], velocity[1], velocity[2]};
            else
                collider.initialVelocityX = velocity[0], collider.initialVelocityY = velocity[1],
                collider.initialVelocityZ = velocity[2];
            changed = true;
        }
        ImGui::SetItemTooltip("Linear velocity in m/s the body starts with when Play begins.");
    }
    ImGui::EndDisabled();
    if (overridden) {
        if constexpr (std::is_same_v<ColliderData, fps::scene::ColliderComponent>)
            *overridden |= fps::scene::differingColliderFields(before, collider);
        if (resetFields) {
            *overridden &= ~resetFields;
            changed = true;
        }
    }
    return changed;
}

// Destruction settings (ADR 0048) shared by scene actors, Blueprint components and the read-only
// inherited view: a Destruction Preset asset reference plus per-object overrides. The preset
// (opened from the Content) owns stages, cells, structure and debris tuning.
bool drawDestructibleFields(fps::scene::DestructibleComponent &value, float labelWidth,
                            bool editable, const fps::editor::DestructibleMixed *mixed = nullptr) {
    namespace ui = fps::editor::ui;
    const fps::editor::DestructibleMixed unmixed{};
    const auto &mix = mixed ? *mixed : unmixed;
    const fps::scene::DestructibleComponent defaults{};
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    ui::propertyLabel("Enabled", labelWidth);
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.enabled);
    changed |= ImGui::Checkbox("##destructible-enabled", &value.enabled);
    ImGui::PopItemFlag();
    ImGui::SetItemTooltip("Off keeps the settings but the object never breaks in Play.");
    ui::propertyLabel("Preset", labelWidth);
    changed |= fps::editor::assetPicker("##destructible-preset", value.preset, ".fpsdestruct",
                                        "(choose a preset)", mix.preset);
    ImGui::SetItemTooltip("Destruction Preset asset: mode (fracture, dent or local cells), "
                          "health, damage stages, structure, fragments and debris.");
    ui::propertyLabel("Health Scale", labelWidth);
    ui::setNextFieldMixed(mix.healthScale);
    changed |= ui::dragFloat("##destructible-health-scale", &value.healthScale,
                             defaults.healthScale, .01f, .01f, 100, "x%.2f",
                             ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic,
                             "Multiplies the preset's object and cell health for this object.");
    static constexpr const char *anchors[]{"Preset", "Anchored to ground", "Free standing"};
    int anchor = static_cast<int>(value.anchor);
    ui::propertyLabel("Anchoring", labelWidth);
    ui::setNextFieldMixed(mix.anchor);
    if (ui::combo("##destructible-anchor", &anchor, anchors, IM_ARRAYSIZE(anchors))) {
        value.anchor = static_cast<fps::scene::DestructibleAnchor>(anchor);
        changed = true;
    }
    ImGui::SetItemTooltip("Cells mode: anchored bottom cells carry the structure; free-standing "
                          "objects keep only their largest connected piece.");
    ui::propertyLabel("Cell Size (m)", labelWidth);
    bool overrideCells = value.cellSize > 0;
    if (ImGui::Checkbox("Override##destructible-cell-override", &overrideCells)) {
        value.cellSize = overrideCells ? .5f : 0.f;
        changed = true;
    }
    ImGui::SameLine();
    if (overrideCells) {
        ImGui::SetNextItemWidth(-1);
        ui::setNextFieldMixed(mix.cellSize);
        changed |= ui::dragFloat("##destructible-cell-size", &value.cellSize, .5f, .01f, .1f, 10,
                                 "%.2f m", ImGuiSliderFlags_AlwaysClamp,
                                 "Size of one destruction cell for this object.");
    } else {
        ImGui::TextDisabled("Preset");
    }
    ImGui::EndDisabled();
    return changed;
}

bool drawExplosiveFields(fps::scene::ExplosiveComponent &value, float labelWidth, bool editable,
                         const fps::editor::ExplosiveMixed *mixed = nullptr) {
    namespace ui = fps::editor::ui;
    const fps::editor::ExplosiveMixed unmixed{};
    const auto &mix = mixed ? *mixed : unmixed;
    const fps::scene::ExplosiveComponent defaults{};
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    ui::propertyLabel("Enabled", labelWidth);
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.enabled);
    changed |= ImGui::Checkbox("##explosive-enabled", &value.enabled);
    ImGui::PopItemFlag();
    ImGui::SetItemTooltip("Detonates when the object's destructible is destroyed.");
    const auto number = [&](const char *label, const char *id, float &field, float reset,
                            float speed, float minimum, float maximum, const char *format,
                            bool fieldMixed, const char *tooltip) {
        ui::propertyLabel(label, labelWidth);
        ui::setNextFieldMixed(fieldMixed);
        changed |= ui::dragFloat(id, &field, reset, speed, minimum, maximum, format,
                                 ImGuiSliderFlags_AlwaysClamp, tooltip);
    };
    number("Radius (m)", "##explosive-radius", value.radius, defaults.radius, .05f, .1f, 100,
           "%.2f", mix.radius, "Blast radius for damage and impulse.");
    number("Damage", "##explosive-damage", value.damage, defaults.damage, 1, 0, 100000, "%.0f",
           mix.damage, "Explosive damage at the centre (scaled by each material's resistance).");
    number("Falloff", "##explosive-falloff", value.falloff, defaults.falloff, .02f, 0, 8, "%.2f",
           mix.falloff, "Exponent of (1 - distance / radius). 0 = full damage in the radius.");
    number("Impulse (N s)", "##explosive-impulse", value.impulse, defaults.impulse, 5, 0, 1000000,
           "%.0f", mix.impulse, "Push applied to Dynamic bodies at the centre.");
    number("Delay (s)", "##explosive-delay", value.delay, defaults.delay, .01f, 0, 10, "%.2f",
           mix.delay, "Fuse after destruction; staggers chain reactions.");
    number("Camera Shake", "##explosive-shake", value.shake, defaults.shake, .01f, 0, 4, "%.2f",
           mix.shake, "Shake energy for a viewer at the centre.");
    ui::propertyLabel("Effect", labelWidth);
    changed |= fps::editor::assetPicker("##explosive-effect", value.effect, ".fpsfx", "(None)",
                                        mix.effect);
    ui::propertyLabel("Sound", labelWidth);
    changed |=
        fps::editor::assetPicker("##explosive-sound", value.sound, ".fpscue", "(None)", mix.sound);
    ImGui::EndDisabled();
    return changed;
}

// Light settings (ADR 0050) shared by scene actors, Blueprint components and the read-only
// inherited view. Alt+click on a number resets it to the LightComponent default.
bool drawLightFields(fps::scene::LightComponent &value, float labelWidth, bool editable,
                     const fps::editor::LightMixed *mixed = nullptr,
                     const std::string *warning = nullptr) {
    namespace ui = fps::editor::ui;
    const fps::editor::LightMixed unmixed{};
    const auto &mix = mixed ? *mixed : unmixed;
    const auto defaults = fps::editor::defaultLight(value.type);
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    static constexpr const char *types[]{"Directional (Sun)", "Point", "Spot", "Sky Light"};
    int type = static_cast<int>(value.type);
    ui::propertyLabel("Type", labelWidth);
    ui::setNextFieldMixed(mix.type);
    if (ui::combo("##light-type", &type, types, IM_ARRAYSIZE(types))) {
        value.type = static_cast<fps::scene::LightType>(type);
        if (value.type == fps::scene::LightType::Directional ||
            value.type == fps::scene::LightType::Sky)
            value.intensity = std::min(value.intensity, 16.f);
        changed = true;
    }
    ImGui::SetItemTooltip("Directional lights light the level like the sun (up to four; one is "
                          "the primary sun). Point and Spot are local lights; Sky Light replaces "
                          "the World Settings ambient. Lights aim down the actor's local -Y axis.");
    if (warning && !warning->empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::warning));
        ImGui::TextWrapped("%s", warning->c_str());
        ImGui::PopStyleColor();
    }
    ui::propertyLabel("Enabled", labelWidth);
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.enabled);
    changed |= ImGui::Checkbox("##light-enabled", &value.enabled);
    ImGui::PopItemFlag();
    ui::propertyLabel("Light Colour", labelWidth);
    if (ImGui::ColorEdit3("##light-color", value.color.data(), ImGuiColorEditFlags_NoInputs)) {
        value.color[3] = 1;
        changed = true;
    }
    if (ImGui::IsItemClicked() && ImGui::GetIO().KeyAlt) {
        value.color = defaults.color;
        changed = true;
    }
    if (mix.color) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s  (mixed)", fps::editor::mixedValueText);
    }
    const bool directional = value.type == fps::scene::LightType::Directional;
    const bool sky = value.type == fps::scene::LightType::Sky;
    if (sky) {
        static constexpr const char *sources[]{"Captured Scene Sky", "Specified Colour"};
        int source = static_cast<int>(value.skySource);
        ui::propertyLabel("Source", labelWidth);
        ui::setNextFieldMixed(mix.skySource);
        if (ui::combo("##sky-source", &source, sources, IM_ARRAYSIZE(sources))) {
            value.skySource = static_cast<fps::scene::SkyLightSource>(source);
            changed = true;
        }
        ImGui::SetItemTooltip("Captured Scene Sky: the World Settings sky gradient, tinted by "
                              "Light Colour. Specified Colour: Light Colour itself.");
    }
    ui::propertyLabel(sky ? "Intensity Scale" : "Intensity", labelWidth);
    ui::setNextFieldMixed(mix.intensity);
    changed |= ui::dragFloat(
        "##light-intensity", &value.intensity, defaults.intensity, directional || sky ? .01f : .1f,
        0, directional || sky ? 16.f : 100000.f, "%.2f", ImGuiSliderFlags_AlwaysClamp,
        sky           ? "Scales the sky's ambient light (0..16)."
        : directional ? "Sun intensity (World Settings sun units, 0..16)."
                      : "Radiance at 1 m; falls off with the inverse square "
                        "of distance and reaches zero at the radius.");
    if (sky) {
        ui::propertyLabel("Lower Hemisphere", labelWidth);
        if (ImGui::ColorEdit3("##sky-lower", value.lowerColor.data(),
                              ImGuiColorEditFlags_NoInputs)) {
            value.lowerColor[3] = 1;
            changed = true;
        }
        if (ImGui::IsItemClicked() && ImGui::GetIO().KeyAlt) {
            value.lowerColor = defaults.lowerColor;
            changed = true;
        }
        if (mix.lowerColor) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s  (mixed)", fps::editor::mixedValueText);
        }
        ImGui::TextDisabled("While a Sky Light exists it replaces the World Settings ambient; "
                            "World Settings is the fallback without one.");
    } else if (directional) {
        ui::propertyLabel("Cast Shadows", labelWidth);
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.castShadows);
        changed |= ImGui::Checkbox("##light-shadows", &value.castShadows);
        ImGui::PopItemFlag();
        ui::propertyLabel("Atmosphere Sun", labelWidth);
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.atmosphereSun);
        changed |= ImGui::Checkbox("##light-atmosphere-sun", &value.atmosphereSun);
        ImGui::PopItemFlag();
        ImGui::SetItemTooltip("Marks the primary sun: it replaces the World Settings sun and is "
                              "the only directional light that casts shadows. Without a marked "
                              "light the first directional light is the sun.");
        ImGui::TextDisabled("Up to 4 directional lights light the level; the primary sun casts "
                            "the shadows.");
    } else {
        ui::propertyLabel("Attenuation Radius", labelWidth);
        ui::setNextFieldMixed(mix.radius);
        changed |= ui::dragFloat("##light-radius", &value.radius, defaults.radius, .05f, .1f, 1000,
                                 "%.2f m", ImGuiSliderFlags_AlwaysClamp,
                                 "Distance at which the light fades to zero.");
        ui::propertyLabel("Source Radius", labelWidth);
        ui::setNextFieldMixed(mix.sourceRadius);
        changed |= ui::dragFloat("##light-source", &value.sourceRadius, defaults.sourceRadius, .01f,
                                 0, 10, "%.2f m", ImGuiSliderFlags_AlwaysClamp,
                                 "Size of the emitter; brightness stops rising closer than this.");
    }
    if (value.type == fps::scene::LightType::Spot) {
        ui::propertyLabel("Inner Cone Angle", labelWidth);
        ui::setNextFieldMixed(mix.innerCone);
        changed |= ui::dragFloat("##light-inner", &value.innerConeDegrees,
                                 defaults.innerConeDegrees, .2f, 0, 89, "%.1f deg",
                                 ImGuiSliderFlags_AlwaysClamp, "Full-intensity half angle.");
        ui::propertyLabel("Outer Cone Angle", labelWidth);
        ui::setNextFieldMixed(mix.outerCone);
        changed |= ui::dragFloat("##light-outer", &value.outerConeDegrees,
                                 defaults.outerConeDegrees, .2f, 1, 89, "%.1f deg",
                                 ImGuiSliderFlags_AlwaysClamp, "Half angle where light reaches 0.");
        value.outerConeDegrees = std::max(value.outerConeDegrees, value.innerConeDegrees);
    }
    if (!directional && !sky) {
        ui::propertyLabel("Cast Shadows", labelWidth);
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.castShadows);
        changed |= ImGui::Checkbox("##light-local-shadows", &value.castShadows);
        ImGui::PopItemFlag();
        ImGui::SetItemTooltip(value.type == fps::scene::LightType::Spot
                                  ? "Spot: one perspective shadow map. The most important "
                                    "shadowed lights within the project budget get a slot."
                                  : "Point: six cube-face shadow maps (6 layers of the project "
                                    "budget). Lights beyond the budget are lit without shadows.");
        if (value.castShadows) {
            ui::propertyLabel("Shadow Bias", labelWidth);
            ui::setNextFieldMixed(mix.shadowBias);
            changed |= ui::dragFloat("##light-shadow-bias", &value.shadowBias, defaults.shadowBias,
                                     .005f, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp,
                                     "Depth offset in shadow texels; raise it to remove acne.");
            ui::propertyLabel("Shadow Slope Bias", labelWidth);
            ui::setNextFieldMixed(mix.shadowSlopeBias);
            changed |= ui::dragFloat("##light-shadow-slope", &value.shadowSlopeBias,
                                     defaults.shadowSlopeBias, .005f, 0, 1, "%.2f",
                                     ImGuiSliderFlags_AlwaysClamp,
                                     "Extra offset on grazing surfaces; raise it for stripes on "
                                     "surfaces facing away from the light.");
        }
    }
    ImGui::EndDisabled();
    return changed;
}

// Sound emitter settings (ADR 0050) for Sound Emitter actors and instance overrides.
bool drawAudioFields(fps::scene::AudioEmitterComponent &value, float labelWidth, bool editable,
                     const fps::editor::AudioMixed *mixed = nullptr) {
    namespace ui = fps::editor::ui;
    const fps::editor::AudioMixed unmixed{};
    const auto &mix = mixed ? *mixed : unmixed;
    const fps::scene::AudioEmitterComponent defaults{};
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    ui::propertyLabel("Sound", labelWidth);
    changed |= fps::editor::assetPicker("##audio-clip", value.audioResource, ".wav", "(Silent)",
                                        mix.audioResource);
    ImGui::SetItemTooltip("WAV clip played at the actor's position in Play.");
    ui::propertyLabel("Gain", labelWidth);
    ui::setNextFieldMixed(mix.gain);
    changed |= ui::dragFloat("##audio-gain", &value.gain, defaults.gain, .01f, 0, 4, "%.2f",
                             ImGuiSliderFlags_AlwaysClamp);
    ui::propertyLabel("Loop", labelWidth);
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mix.loop);
    changed |= ImGui::Checkbox("##audio-loop", &value.loop);
    ImGui::PopItemFlag();
    ui::propertyLabel("Inner Radius (m)", labelWidth);
    ui::setNextFieldMixed(mix.minimumDistance);
    changed |= ui::dragFloat("##audio-min", &value.minimumDistance, defaults.minimumDistance, .05f,
                             .01f, 9999, "%.2f", ImGuiSliderFlags_AlwaysClamp,
                             "Full volume inside this distance.");
    ui::propertyLabel("Falloff Distance (m)", labelWidth);
    ui::setNextFieldMixed(mix.maximumDistance);
    changed |=
        ui::dragFloat("##audio-max", &value.maximumDistance, defaults.maximumDistance, .1f, .02f,
                      10000, "%.2f", ImGuiSliderFlags_AlwaysClamp, "Silent beyond this distance.");
    if (value.maximumDistance <= value.minimumDistance)
        value.maximumDistance = std::min(10000.f, value.minimumDistance + .01f);
    static constexpr const char *buses[]{"SFX", "Ambient"};
    int bus = static_cast<int>(value.bus);
    ui::propertyLabel("Bus", labelWidth);
    ui::setNextFieldMixed(mix.bus);
    if (ui::combo("##audio-bus", &bus, buses, IM_ARRAYSIZE(buses))) {
        value.bus = static_cast<fps::scene::AudioEmitterBus>(bus);
        changed = true;
    }
    static constexpr const char *curves[]{"Inverse Distance", "Linear"};
    int curve = static_cast<int>(value.attenuationCurve);
    ui::propertyLabel("Attenuation", labelWidth);
    ui::setNextFieldMixed(mix.attenuationCurve);
    if (ui::combo("##audio-curve", &curve, curves, IM_ARRAYSIZE(curves))) {
        value.attenuationCurve = static_cast<fps::scene::AudioAttenuationCurve>(curve);
        changed = true;
    }
    ui::propertyLabel("Priority", labelWidth);
    ui::setNextFieldMixed(mix.priority);
    changed |= ui::dragInt("##audio-priority", &value.priority, defaults.priority, .2f, -1000, 1000,
                           "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    return changed;
}

bool drawPostProcessVolumeFields(fps::scene::PostProcessVolumeComponent &value, float labelWidth,
                                 bool editable) {
    bool changed = false;
    ImGui::BeginDisabled(!editable);
    const auto defaults = fps::scene::PostProcessVolumeComponent{};
    static constexpr const char *modes[]{"Box", "Unbound"};
    int mode = static_cast<int>(value.mode);
    ui::propertyLabel("Mode", labelWidth);
    if (ui::combo("##ppv-mode", &mode, modes, IM_ARRAYSIZE(modes))) {
        value.mode = static_cast<fps::scene::PostProcessVolumeMode>(mode);
        changed = true;
    }
    ui::propertyLabel("Enabled", labelWidth);
    changed |= ImGui::Checkbox("##ppv-enabled", &value.enabled);
    ui::propertyLabel("Priority", labelWidth);
    changed |= ImGui::DragInt("##ppv-priority", &value.priority, 1, -100000, 100000);
    if (value.mode == fps::scene::PostProcessVolumeMode::Box) {
        ui::propertyLabel("Blend Radius", labelWidth);
        changed |= ImGui::DragFloat("##ppv-radius", &value.blendRadius, .05f, 0, 100000, "%.2f m");
    }
    ui::propertyLabel("Blend Weight", labelWidth);
    changed |= ImGui::SliderFloat("##ppv-weight", &value.blendWeight, 0, 1, "%.2f");
    const auto overrideFloat = [&](const char *label, const char *id, std::uint32_t bit,
                                   float &field, float defaultValue, float low, float high,
                                   const char *format, bool logarithmic = false) {
        bool enabled = (value.overrides & bit) != 0;
        ui::propertyLabel(label, labelWidth);
        if (ImGui::Checkbox((std::string("##ppv-override-") + id).c_str(), &enabled)) {
            if (enabled)
                value.overrides |= bit;
            else
                value.overrides &= ~bit;
            changed = true;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!enabled);
        changed |= ui::dragFloat((std::string("##ppv-value-") + id).c_str(), &field, defaultValue,
                                 .01f, low, high, format,
                                 ImGuiSliderFlags_AlwaysClamp |
                                     (logarithmic ? ImGuiSliderFlags_Logarithmic : 0));
        ImGui::EndDisabled();
    };
    overrideFloat("Exposure", "exposure", fps::scene::PostProcessFieldExposure, value.exposure,
                  defaults.exposure, 1.0f / 64.0f, 64, "%.2f", true);
    bool toneOverride = (value.overrides & fps::scene::PostProcessFieldTonemapper) != 0;
    ui::propertyLabel("Tonemapper", labelWidth);
    if (ImGui::Checkbox("##ppv-override-tonemapper", &toneOverride)) {
        if (toneOverride)
            value.overrides |= fps::scene::PostProcessFieldTonemapper;
        else
            value.overrides &= ~fps::scene::PostProcessFieldTonemapper;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!toneOverride);
    static constexpr const char *tonemappers[]{"None (Clamp)", "Reinhard", "ACES Fitted"};
    int tonemapper = static_cast<int>(value.tonemapper);
    if (ui::combo("##ppv-tonemapper", &tonemapper, tonemappers, IM_ARRAYSIZE(tonemappers))) {
        value.tonemapper = static_cast<std::uint32_t>(tonemapper);
        changed = true;
    }
    ImGui::EndDisabled();
    overrideFloat("Contrast", "contrast", fps::scene::PostProcessFieldContrast, value.contrast,
                  defaults.contrast, 0, 4, "%.2f");
    overrideFloat("Saturation", "saturation", fps::scene::PostProcessFieldSaturation,
                  value.saturation, defaults.saturation, 0, 4, "%.2f");
    overrideFloat("Vignette", "vignette", fps::scene::PostProcessFieldVignette, value.vignette,
                  defaults.vignette, 0, 1, "%.2f");
    ImGui::EndDisabled();
    return changed;
}

// ADR 0050: screen-facing icons for actors without a visible mesh. Drawn with the ImGui draw list
// (no art assets): a dark disc with a glyph per kind, tinted by the light colour, ringed when
// selected.
void drawViewportIcons(std::span<const fps::editor::ViewportIcon> icons,
                       std::span<const fps::scene::Entity> resolved,
                       const fps::editor::SelectionSet &selection, fps::editor::Viewport viewport) {
    auto *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({viewport.x, viewport.y},
                       {viewport.x + viewport.width, viewport.y + viewport.height});
    const auto &mouse = ImGui::GetIO().MousePos;
    for (const auto &icon : icons) {
        const ImVec2 c{icon.centre.x, icon.centre.y};
        const float r = icon.half;
        const bool selected = selection.contains(icon.id);
        const bool hovered = std::abs(mouse.x - c.x) <= r && std::abs(mouse.y - c.y) <= r;
        ImU32 glyph = IM_COL32(235, 235, 240, 255);
        if (icon.kind == fps::editor::ViewportIconKind::PlayerStart)
            glyph = IM_COL32(82, 220, 190, 255);
        else if (icon.kind == fps::editor::ViewportIconKind::PostProcessVolume)
            glyph = IM_COL32(190, 132, 255, 255);
        for (const auto &entity : resolved)
            if (entity.id == icon.id && entity.light) {
                const auto &color = entity.light->color;
                const auto channel = [](float value) {
                    return static_cast<int>(std::clamp(.35f + value * .65f, 0.f, 1.f) * 255);
                };
                glyph = IM_COL32(channel(color[0]), channel(color[1]), channel(color[2]),
                                 entity.light->enabled ? 255 : 120);
            }
        // Occluded icons (behind scene geometry) are faded and not clickable (ADR 0051).
        const auto faded = [&](ImU32 color) {
            if (!icon.occluded)
                return color;
            const auto alpha = static_cast<ImU32>(((color >> IM_COL32_A_SHIFT) & 0xFF) * .28f);
            return (color & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        };
        glyph = faded(glyph);
        const bool lit = hovered && !icon.occluded;
        draw->AddCircleFilled(c, r,
                              faded(lit ? IM_COL32(40, 44, 54, 235) : IM_COL32(22, 24, 30, 205)));
        draw->AddCircle(
            c, r, faded(selected ? IM_COL32(255, 170, 40, 255) : IM_COL32(120, 125, 140, 200)), 0,
            selected ? 2.5f : 1.f);
        const float s = r * .55f;
        switch (icon.kind) {
        case fps::editor::ViewportIconKind::PointLight:
            draw->AddCircleFilled({c.x, c.y - s * .2f}, s * .55f, glyph);
            draw->AddRectFilled({c.x - s * .28f, c.y + s * .35f}, {c.x + s * .28f, c.y + s * .75f},
                                glyph, 1.5f);
            break;
        case fps::editor::ViewportIconKind::SpotLight:
            draw->AddTriangleFilled({c.x, c.y - s * .9f}, {c.x - s * .8f, c.y + s * .7f},
                                    {c.x + s * .8f, c.y + s * .7f}, glyph);
            draw->AddCircleFilled({c.x, c.y - s * .75f}, s * .3f, glyph);
            break;
        case fps::editor::ViewportIconKind::DirectionalLight:
            draw->AddCircleFilled(c, s * .45f, glyph);
            for (int ray = 0; ray < 8; ++ray) {
                const float angle = static_cast<float>(ray) * 3.14159265f / 4;
                const ImVec2 direction{std::cos(angle), std::sin(angle)};
                draw->AddLine({c.x + direction.x * s * .65f, c.y + direction.y * s * .65f},
                              {c.x + direction.x * s, c.y + direction.y * s}, glyph, 1.6f);
            }
            break;
        case fps::editor::ViewportIconKind::SkyLight:
            // A dome over the horizon line with a few rays: the sky hemisphere.
            draw->PathArcTo({c.x, c.y + s * .35f}, s * .75f, 3.14159265f, 6.2831853f, 14);
            draw->PathStroke(glyph, 0, 2.f);
            draw->AddLine({c.x - s * .95f, c.y + s * .35f}, {c.x + s * .95f, c.y + s * .35f}, glyph,
                          1.6f);
            draw->AddCircleFilled({c.x, c.y - s * .1f}, s * .2f, glyph);
            for (const float dx : {-.45f, .45f})
                draw->AddLine({c.x + dx * s, c.y - s * .15f}, {c.x + dx * s * 1.3f, c.y - s * .4f},
                              glyph, 1.4f);
            break;
        case fps::editor::ViewportIconKind::PostProcessVolume:
            draw->AddRect({c.x - s * .65f, c.y - s * .65f}, {c.x + s * .65f, c.y + s * .65f}, glyph,
                          1.f, 0, 2.f);
            draw->AddRect({c.x - s * .32f, c.y - s * .32f}, {c.x + s * .32f, c.y + s * .32f}, glyph,
                          1.f, 0, 1.3f);
            break;
        case fps::editor::ViewportIconKind::AudioEmitter:
            draw->AddRectFilled({c.x - s * .8f, c.y - s * .3f}, {c.x - s * .35f, c.y + s * .3f},
                                glyph);
            draw->AddTriangleFilled({c.x - s * .35f, c.y - s * .3f},
                                    {c.x + s * .1f, c.y - s * .75f},
                                    {c.x + s * .1f, c.y + s * .75f}, glyph);
            draw->AddTriangleFilled({c.x - s * .35f, c.y - s * .3f},
                                    {c.x + s * .1f, c.y + s * .75f},
                                    {c.x - s * .35f, c.y + s * .3f}, glyph);
            draw->PathArcTo({c.x + s * .1f, c.y}, s * .45f, -.9f, .9f, 10);
            draw->PathStroke(glyph, 0, 1.5f);
            draw->PathArcTo({c.x + s * .1f, c.y}, s * .8f, -.9f, .9f, 12);
            draw->PathStroke(glyph, 0, 1.5f);
            break;
        case fps::editor::ViewportIconKind::Actor:
            draw->AddQuad({c.x, c.y - s * .8f}, {c.x + s * .8f, c.y}, {c.x, c.y + s * .8f},
                          {c.x - s * .8f, c.y}, glyph, 1.6f);
            break;
        case fps::editor::ViewportIconKind::PlayerStart:
            draw->AddCircleFilled(c, s * .22f, glyph);
            draw->AddLine({c.x, c.y + s * .12f}, {c.x, c.y + s * .85f}, glyph, 2.f);
            draw->AddLine({c.x, c.y + s * .28f}, {c.x + s * .65f, c.y + s * .05f}, glyph, 2.f);
            draw->AddLine({c.x + s * .65f, c.y + s * .05f}, {c.x, c.y - s * .2f}, glyph, 2.f);
            break;
        }
    }
    draw->PopClipRect();
}

// Wire helpers for selected actors: attenuation, light shapes and Post Process Volume bounds.
void drawViewportComponentHelpers(const fps::scene::Entity &resolved,
                                  const fps::core::Camera &camera, fps::editor::Viewport viewport) {
    auto *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({viewport.x, viewport.y},
                       {viewport.x + viewport.width, viewport.y + viewport.height});
    const auto polyline = [&](const std::vector<fps::core::Vec3> &points, ImU32 color,
                              float thickness) {
        for (std::size_t index = 1; index < points.size(); ++index) {
            const auto a = fps::editor::project(camera, viewport, points[index - 1]);
            const auto b = fps::editor::project(camera, viewport, points[index]);
            if (a && b)
                draw->AddLine({a->x, a->y}, {b->x, b->y}, color, thickness);
        }
    };
    const auto segment = [&](fps::core::Vec3 from, fps::core::Vec3 to, ImU32 color,
                             float thickness) { polyline({from, to}, color, thickness); };
    const auto position = resolved.transform.position;
    if (resolved.audio) {
        for (const auto &circle :
             fps::editor::wireSphere(position, resolved.audio->minimumDistance))
            polyline(circle, IM_COL32(120, 200, 255, 200), 1.2f);
        for (const auto &circle :
             fps::editor::wireSphere(position, resolved.audio->maximumDistance))
            polyline(circle, IM_COL32(60, 120, 230, 170), 1.f);
    }
    if (resolved.light) {
        const auto &light = *resolved.light;
        const auto forward = fps::scene::lightForward(resolved.transform);
        const ImU32 color = IM_COL32(255, 220, 120, 210);
        if (light.type == fps::scene::LightType::Point) {
            for (const auto &circle : fps::editor::wireSphere(position, light.radius))
                polyline(circle, color, 1.2f);
        } else if (light.type == fps::scene::LightType::Spot) {
            for (const auto [degrees, tone] :
                 {std::pair{light.outerConeDegrees, color},
                  std::pair{light.innerConeDegrees, IM_COL32(255, 245, 200, 150)}}) {
                const auto [rim, edges] =
                    fps::editor::wireCone(position, forward, light.radius, degrees);
                polyline(rim, tone, 1.2f);
                for (const auto &[from, to] : edges)
                    segment(from, to, tone, 1.2f);
            }
        } else {
            const auto tip = fps::editor::add(position, fps::editor::scale(forward, 2.5f));
            segment(position, tip, color, 2.5f);
            const auto basis = fps::editor::ringBasis(forward);
            const auto back = fps::editor::add(position, fps::editor::scale(forward, 2.0f));
            for (const auto &side : {basis[0], basis[1], fps::editor::scale(basis[0], -1),
                                     fps::editor::scale(basis[1], -1)})
                segment(tip, fps::editor::add(back, fps::editor::scale(side, .25f)), color, 2.f);
        }
    }
    if (resolved.postProcessVolume &&
        resolved.postProcessVolume->mode == fps::scene::PostProcessVolumeMode::Box) {
        for (const auto &[from, to] : fps::editor::wireBox(resolved.transform))
            segment(from, to, IM_COL32(190, 132, 255, 210), 1.5f);
    }
    draw->PopClipRect();
}

bool drawSplitter(const char *name, fps::editor::EditorRect rect, ImGuiMouseCursor cursor,
                  const std::function<void(ImVec2)> &drag) {
    // Widen only the grab area (3 px each side of the 5 px seam -> 11 px) so splitters are easy
    // to hit; the layout and the drawn seam stay where they are.
    constexpr float grabMargin = 3;
    if (rect.width > rect.height) {
        rect.y -= grabMargin;
        rect.height += grabMargin * 2;
    } else {
        rect.x -= grabMargin;
        rect.width += grabMargin * 2;
    }
    ImGui::SetNextWindowPos({rect.x, rect.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({rect.width, rect.height}, ImGuiCond_Always);
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    // The default 32 px minimum window size would turn the thin splitter into a hit area that
    // covers neighbouring tab strips and panel headers once it is focused.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {1, 1});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin(name, nullptr, flags);
    ImGui::InvisibleButton("##splitter", {rect.width, rect.height});
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    if (hovered || active) {
        ImGui::SetMouseCursor(cursor);
        const bool horizontal = rect.width > rect.height;
        const float middleX = std::floor(rect.x + rect.width * .5f);
        const float middleY = std::floor(rect.y + rect.height * .5f);
        ImGui::GetWindowDrawList()->AddRectFilled(
            horizontal ? ImVec2{rect.x, middleY - 1} : ImVec2{middleX - 1, rect.y},
            horizontal ? ImVec2{rect.x + rect.width, middleY + 1}
                       : ImVec2{middleX + 1, rect.y + rect.height},
            fps::editor::ui::color::accent);
    }
    if (active)
        drag(ImGui::GetIO().MousePos);
    ImGui::End();
    ImGui::PopStyleVar(3);
    return active;
}

struct FolderDialogState {
    std::mutex mutex;
    std::optional<std::string> selected;
    std::string error;
};

enum class FileDialogPurpose {
    None,
    OpenProject,
    OpenScene,
    SaveSceneAs,
    CreateProject,
    CreateBlueprint
};
struct FileDialogState {
    std::mutex mutex;
    FileDialogPurpose purpose = FileDialogPurpose::None;
    bool completed = false;
    std::optional<std::filesystem::path> selected;
    std::string error;
};

std::filesystem::path pathFromUtf8(const std::string &text);

FileDialogState &fileDialogState() {
    static auto *state = new FileDialogState;
    return *state;
}

void fileDialogCallback(void *context, const char *const *paths, int) {
    auto &state = *static_cast<FileDialogState *>(context);
    std::lock_guard lock(state.mutex);
    state.selected.reset();
    state.error.clear();
    if (!paths)
        state.error = SDL_GetError();
    else if (paths[0])
        state.selected = pathFromUtf8(paths[0]);
    state.completed = true;
}

FolderDialogState &folderDialogState() {
    // SDL file-dialog callbacks may arrive on a worker thread after the window begins shutdown.
    static auto *state = new FolderDialogState;
    return *state;
}

void folderDialogCallback(void *context, const char *const *paths, int) {
    auto &state = *static_cast<FolderDialogState *>(context);
    std::lock_guard lock(state.mutex);
    if (!paths)
        state.error = SDL_GetError();
    else if (paths[0])
        state.selected = paths[0];
}

std::filesystem::path editorPreferencesFile() {
    if (const char *overridePath = SDL_getenv("FPS_ENGINE_TEST_PREFS")) {
        const auto directory = std::filesystem::path(overridePath);
        std::filesystem::create_directories(directory);
        return directory / "source-folders.txt";
    }
    const char *folder = SDL_GetPrefPath("FPS Engine", "Editor");
    if (!folder)
        throw std::runtime_error(std::string("editor preferences path failed: ") + SDL_GetError());
    const auto path = std::filesystem::path(folder) / "source-folders.txt";
    SDL_free(const_cast<char *>(folder));
    return path;
}

// ADR 0053: the editor's video / user settings live beside its other preferences (the game keeps
// its own copy in user-settings/); FPS_ENGINE_VIDEO_SETTINGS names another file (tests, profiling).
std::filesystem::path editorVideoSettingsFile() {
    if (const char *overridePath = SDL_getenv("FPS_ENGINE_VIDEO_SETTINGS"))
        return std::filesystem::path(overridePath);
    auto path = editorPreferencesFile();
    path.replace_filename(fps::renderer::videoSettingsFileName);
    return path;
}

std::filesystem::path editorLayoutFile() {
    auto path = editorPreferencesFile();
    path.replace_filename("editor-layout.cfg");
    return path;
}

std::filesystem::path blueprintHostFile() {
    auto path = editorPreferencesFile();
    path.replace_filename("blueprint-host.cfg");
    return path;
}

fps::editor::BlueprintHostSettings loadBlueprintHost(const std::filesystem::path &path) {
    std::ifstream file(path);
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return fps::editor::parseBlueprintHost(text);
}

void saveBlueprintHost(const std::filesystem::path &path,
                       const fps::editor::BlueprintHostSettings &settings) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return;
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file)
            return;
        file << fps::editor::serializeBlueprintHost(settings);
        if (!file)
            return;
    }
    std::filesystem::remove(path, error);
    error.clear();
    std::filesystem::rename(temporary, path, error);
    if (error)
        std::filesystem::remove(temporary, error);
}

// Asset editor window preferences (ADR 0060): host mode and the last desktop rectangle of each
// asset editor window, next to the Blueprint host preference.
std::filesystem::path assetWindowPrefsFile() {
    auto path = editorPreferencesFile();
    path.replace_filename("asset-windows.cfg");
    return path;
}

std::filesystem::path contentFoldersFile() {
    auto path = editorPreferencesFile();
    path.replace_filename("content-folders.cfg");
    return path;
}

fps::editor::AssetWindowPrefs loadAssetWindowPrefs(const std::filesystem::path &path) {
    std::ifstream file(path);
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return fps::editor::parseAssetWindowPrefs(text);
}

void saveAssetWindowPrefs(const std::filesystem::path &path,
                          const fps::editor::AssetWindowPrefs &prefs) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return;
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file)
            return;
        file << fps::editor::serializeAssetWindowPrefs(prefs);
        if (!file)
            return;
    }
    std::filesystem::remove(path, error);
    error.clear();
    std::filesystem::rename(temporary, path, error);
    if (error)
        std::filesystem::remove(temporary, error);
}

void loadEditorLayout(const std::filesystem::path &path,
                      fps::editor::EditorLayoutSettings &settings) {
    std::ifstream file(path);
    std::string signature;
    int version = 0;
    if (!(file >> signature >> version) || signature != "fps-editor-layout" || version != 1)
        return;
    int expanded = 0;
    if (!(file >> settings.rightWidth >> settings.outlinerHeight >> settings.expandedDockHeight >>
          expanded >> settings.bottomTab)) {
        settings = {};
        return;
    }
    if (!std::isfinite(settings.rightWidth) || !std::isfinite(settings.outlinerHeight) ||
        !std::isfinite(settings.expandedDockHeight) || settings.rightWidth < 0 ||
        settings.outlinerHeight < 0 || settings.expandedDockHeight < 0 || settings.bottomTab < 0 ||
        settings.bottomTab > 3) {
        settings = {};
        return;
    }
    settings.dockExpanded = expanded != 0;
    // Optional trailing field: older layout files keep Surface Snap off.
    int surfaceSnap = 0;
    if (file >> surfaceSnap)
        settings.surfaceSnap = surfaceSnap == 1;
    // Legacy trailing field (it was written even when the user never chose); ignored so the
    // setting migrates to off. An explicit choice is stored under the "axis-ortho" key.
    int legacyAutoOrtho = 0;
    std::string key;
    if (file >> legacyAutoOrtho && file >> key && key == "axis-ortho") {
        int explicitChoice = 0;
        if (file >> explicitChoice)
            settings.autoOrthoOnAxisSnap = explicitChoice == 1;
    }
}

void saveEditorLayout(const std::filesystem::path &path,
                      const fps::editor::EditorLayoutSettings &settings) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return;
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    if (!file)
        return;
    file << "fps-editor-layout 1\n"
         << settings.rightWidth << ' ' << settings.outlinerHeight << ' '
         << settings.expandedDockHeight << ' ' << (settings.dockExpanded ? 1 : 0) << ' '
         << settings.bottomTab << ' ' << (settings.surfaceSnap ? 1 : 0) << ' ' << 0
         << " axis-ortho " << (settings.autoOrthoOnAxisSnap ? 1 : 0) << '\n';
    file.close();
    if (!file)
        return;
    std::filesystem::remove(path, error);
    error.clear();
    std::filesystem::rename(temporary, path, error);
    if (error)
        std::filesystem::remove(temporary, error);
}

std::string pathUtf8(const std::filesystem::path &path) {
    const auto encoded = path.u8string();
    return {reinterpret_cast<const char *>(encoded.data()), encoded.size()};
}

std::filesystem::path pathFromUtf8(const std::string &text) {
    std::u8string encoded;
    encoded.reserve(text.size());
    for (const auto character : text)
        encoded.push_back(static_cast<char8_t>(character));
    return std::filesystem::path(encoded);
}

void loadLinkedFolders(fps::editor::AssetBrowser &browser) {
    try {
        std::ifstream file(editorPreferencesFile(), std::ios::binary);
        std::string path;
        while (file >> std::quoted(path)) {
            try {
                browser.addLinkedFolder(pathFromUtf8(path));
            } catch (const std::exception
                         &) { /* Stale/unavailable folders are omitted; user can relink. */
            }
        }
    } catch (const std::exception &) {
        // Preferences are optional; the project asset root remains available.
    }
}

void saveLinkedFolders(const fps::editor::AssetBrowser &browser) {
    const auto path = editorPreferencesFile();
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file)
        throw std::runtime_error("could not save linked-folder preferences");
    for (std::size_t source = 1; source < browser.sourceCount(); ++source)
        file << std::quoted(pathUtf8(browser.sourcePath(source))) << '\n';
    file.close();
    if (!file)
        throw std::runtime_error("could not write linked-folder preferences");
    auto backup = path;
    backup += ".bak";
    std::error_code error;
    const bool existed = std::filesystem::exists(path);
    if (existed) {
        std::filesystem::remove(backup, error);
        error.clear();
        std::filesystem::rename(path, backup, error);
        if (error) {
            std::filesystem::remove(temporary, error);
            throw std::runtime_error("could not preserve existing linked-folder preferences");
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        if (existed) {
            std::error_code restoreError;
            std::filesystem::rename(backup, path, restoreError);
        }
        std::filesystem::remove(temporary, error);
        throw std::runtime_error("could not replace linked-folder preferences");
    }
    if (existed)
        std::filesystem::remove(backup, error);
}

std::string assetIdentity(const fps::editor::AssetEntry &asset) {
    return std::to_string(asset.source) + ":" + asset.relativePath.generic_string();
}

void drawAssetBrowser(fps::editor::AssetBrowser &browser, std::string &selectedPath,
                      std::size_t &selectedSource, std::string &selectedFolder,
                      ImGuiTextFilter &filter, FolderDialogState &folderDialog, SDL_Window *native,
                      std::optional<std::size_t> &batch, fps::core::Log &log, std::string &status,
                      std::filesystem::path &openBlueprintPath,
                      std::filesystem::path &instantiateBlueprintPath,
                      bool &createBlueprintRequested, fps::editor::ContentCollections *collections,
                      std::string &selectedCollection, std::filesystem::path &editDataPath) {
    const auto validate = [&](std::size_t index) {
        browser.validate(index);
        const auto &asset = browser.entries()[index];
        status = std::string("Asset ") + fps::editor::assetStatusName(asset.status) + ": " +
                 asset.relativePath.generic_string();
        log.info(
            "subsystem=editor event=asset-validated path=" + asset.relativePath.generic_string() +
            " status=" + fps::editor::assetStatusName(asset.status) + " detail=" + asset.detail);
        log.flush();
    };
    if (batch) {
        if (*batch < browser.entries().size()) {
            validate((*batch)++); // One synchronous validation per frame, not the whole list.
        } else {
            batch.reset();
        }
    }
    namespace ui = fps::editor::ui;
    static int kindFilter = 0;
    static int validationFilter = 0;
    // Folder tree state (ADR 0060 follow-up): expanded folders persist, folder dialogs are shared
    // by the toolbar button and the folder context menus.
    static std::set<std::string> expandedFolders;
    static bool expandedLoaded = false;
    static bool expandedDirty = false;
    static std::vector<std::string> folderCache;
    static std::size_t folderCacheSource = static_cast<std::size_t>(-1);
    static int folderCacheAge = 1 << 20;
    static int folderDialogMode = 0; // 1 create, 2 rename
    static bool openFolderDialogPopup = false;
    static std::string folderDialogParent, folderDialogTarget, folderDialogError;
    static std::array<char, 80> folderDialogName{};
    if (!expandedLoaded) {
        expandedLoaded = true;
        std::ifstream stateFile(contentFoldersFile());
        const std::string stateText{std::istreambuf_iterator<char>(stateFile),
                                    std::istreambuf_iterator<char>()};
        expandedFolders = fps::editor::parseExpandedFolders(stateText);
    }
    const auto requestFolderDialog = [&](int mode, const std::string &parent,
                                         const std::string &target) {
        folderDialogMode = mode;
        folderDialogParent = parent;
        folderDialogTarget = target;
        folderDialogError.clear();
        folderDialogName.fill('\0');
        if (mode == 2)
            std::snprintf(folderDialogName.data(), folderDialogName.size(), "%s",
                          std::filesystem::path(target).filename().string().c_str());
        openFolderDialogPopup = true;
    };
    const auto inFolder = [&](const fps::editor::AssetEntry &entry) {
        const bool inCollection = !collections || selectedCollection.empty() ||
                                  std::find(collections->members(selectedCollection).begin(),
                                            collections->members(selectedCollection).end(),
                                            entry.relativePath.generic_string()) !=
                                      collections->members(selectedCollection).end();
        const bool kindMatches = kindFilter == 0 || (kindFilter == 1 && entry.type == "Image") ||
                                 (kindFilter == 2 && entry.type == "3D Model") ||
                                 (kindFilter == 3 && entry.type == "Game Object") ||
                                 (kindFilter == 4 && entry.type == "Audio") ||
                                 (kindFilter == 5 && entry.type == "Scene") ||
                                 (kindFilter == 6 && entry.type == "Data Table") ||
                                 (kindFilter == 7 && entry.type == "Visual Script Graph") ||
                                 (kindFilter == 8 && entry.type == "Animation Graph") ||
                                 (kindFilter == 9 && entry.type == "Physical Material") ||
                                 (kindFilter == 10 && entry.type == "Effect") ||
                                 (kindFilter == 11 && entry.type == "Sound Cue") ||
                                 (kindFilter == 12 && entry.type == "Destruction Preset");
        const bool stateMatches =
            validationFilter == 0 ||
            (validationFilter == 1 && entry.status == fps::editor::AssetStatus::Ready) ||
            (validationFilter == 2 && entry.status == fps::editor::AssetStatus::Unchecked) ||
            (validationFilter == 3 && (entry.status == fps::editor::AssetStatus::Failed ||
                                       entry.status == fps::editor::AssetStatus::Missing)) ||
            (validationFilter == 4 && entry.status == fps::editor::AssetStatus::Stale);
        return entry.source == selectedSource && inCollection && kindMatches && stateMatches &&
               (selectedFolder.empty() ||
                entry.relativePath.generic_string().starts_with(selectedFolder + "/"));
    };
    const auto visible = std::count_if(
        browser.entries().begin(), browser.entries().end(),
        [&](const fps::editor::AssetEntry &entry) {
            std::string searchable = entry.relativePath.generic_string() + " " + entry.type + " " +
                                     fps::editor::assetStatusName(entry.status);
            if (collections)
                for (const auto &tag : collections->tags(entry.relativePath.generic_string()))
                    searchable += " " + tag;
            return inFolder(entry) && filter.PassFilter(searchable.c_str());
        });
    const auto typeColor = [](const fps::editor::AssetEntry &asset) -> ImU32 {
        if (asset.status == fps::editor::AssetStatus::Failed ||
            asset.status == fps::editor::AssetStatus::Missing)
            return ui::color::error;
        if (asset.status == fps::editor::AssetStatus::Loading)
            return ui::color::warning;
        if (asset.status == fps::editor::AssetStatus::Stale)
            return ui::color::warning;
        if (asset.type == "Image")
            return IM_COL32(196, 92, 92, 255); // texture red, as engine browsers use
        if (asset.type == "3D Model")
            return IM_COL32(64, 168, 222, 255);
        if (asset.type == "Audio")
            return IM_COL32(168, 116, 220, 255);
        if (asset.type == "Navigation")
            return IM_COL32(84, 190, 128, 255);
        if (asset.type == "Scene")
            return IM_COL32(230, 160, 60, 255);
        if (asset.type == "Unsupported")
            return IM_COL32(110, 110, 110, 255);
        return IM_COL32(110, 190, 120, 255); // tuning/config data
    };
    const auto typeIcon = [](const fps::editor::AssetEntry &asset) {
        if (asset.type == "Image")
            return ui::Icon::Image;
        if (asset.type == "3D Model")
            return ui::Icon::Mesh;
        if (asset.type == "Game Object")
            return ui::Icon::Cube;
        if (asset.type == "Audio" || asset.type == "Sound Cue")
            return ui::Icon::Audio;
        if (asset.type == "Navigation")
            return ui::Icon::Perspective;
        if (asset.type == "Scene")
            return ui::Icon::Scene;
        if (asset.type == "Data Table")
            return ui::Icon::Layers;
        if (asset.type == "Gameplay Tags")
            return ui::Icon::Tag;
        if (asset.type == "Visual Script Graph" || asset.type == "Animation Graph")
            return ui::Icon::Code;
        if (asset.type == "Behavior Tree" || asset.type == "Blackboard")
            return ui::Icon::Brain;
        if (asset.type == "Widget Blueprint")
            return ui::Icon::Palette;
        if (asset.type == "Effect")
            return ui::Icon::Light;
        if (asset.type == "Physical Material" || asset.type == "Destruction Preset" ||
            asset.type == "Player tuning" || asset.type == "Weapon tuning")
            return ui::Icon::Settings;
        return ui::Icon::Document;
    };
    const auto statusColor = [](const fps::editor::AssetEntry &asset) -> ImU32 {
        switch (asset.status) {
        case fps::editor::AssetStatus::Ready:
            return ui::color::success;
        case fps::editor::AssetStatus::Loading:
        case fps::editor::AssetStatus::Stale:
            return ui::color::warning;
        case fps::editor::AssetStatus::Failed:
        case fps::editor::AssetStatus::Missing:
            return ui::color::error;
        default:
            return ui::color::textTertiary;
        }
    };

    const ImVec2 panelOrigin = ImGui::GetCursorScreenPos();
    const ImVec2 panelSize = ImGui::GetContentRegionAvail();
    auto *panelDraw = ImGui::GetWindowDrawList();

    // Toolbar strip: commands left, breadcrumb, search and count right.
    constexpr float stripHeight = 38;
    panelDraw->AddRectFilled(panelOrigin,
                             {panelOrigin.x + panelSize.x, panelOrigin.y + stripHeight},
                             ui::color::toolbar);
    panelDraw->AddRectFilled({panelOrigin.x, panelOrigin.y + stripHeight - 1},
                             {panelOrigin.x + panelSize.x, panelOrigin.y + stripHeight},
                             ui::color::border);
    ImGui::SetCursorScreenPos({panelOrigin.x + 8, panelOrigin.y + 5});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, 6});
    if (ui::toolButton({.id = "add-folder",
                        .icon = ui::Icon::NewFolder,
                        .tooltip = "Link a source folder",
                        .size = {28, 28}}))
        SDL_ShowOpenFolderDialog(folderDialogCallback, &folderDialog, native, nullptr, false);
    ImGui::SameLine();
    if (ui::toolButton({.id = "refresh-assets",
                        .icon = ui::Icon::Reload,
                        .tooltip = "Refresh asset list",
                        .size = {28, 28}})) {
        batch.reset();
        browser.refresh();
        status = browser.scanError().empty() ? "Asset list refreshed" : browser.scanError();
        log.info("subsystem=editor event=assets-refreshed count=" +
                 std::to_string(browser.entries().size()));
        log.flush();
    }
    ImGui::SameLine();
    if (ImGui::Button(batch ? "Cancel Validation" : "Validate All", {0, 28})) {
        if (batch)
            batch.reset();
        else
            batch = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button("New Blueprint", {0, 28}))
        createBlueprintRequested = true;
    ImGui::SameLine();
    // ADR 0048: data-driven gameplay content is created here and edited in Details-style forms.
    ImGui::BeginDisabled(selectedSource != 0);
    if (ImGui::Button("Create", {0, 28}))
        ImGui::OpenPopup("create-gameplay-asset");
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("create-gameplay-asset")) {
        for (const auto kind :
             {fps::editor::GameplayAssetKind::PhysicalMaterial,
              fps::editor::GameplayAssetKind::Effect, fps::editor::GameplayAssetKind::SoundCue,
              fps::editor::GameplayAssetKind::DestructionPreset,
              fps::editor::GameplayAssetKind::ProjectSettings,
              fps::editor::GameplayAssetKind::Character, fps::editor::GameplayAssetKind::Weapon,
              fps::editor::GameplayAssetKind::GameMode,
              fps::editor::GameplayAssetKind::MovementTuning,
              fps::editor::GameplayAssetKind::Material, fps::editor::GameplayAssetKind::Ammo,
              fps::editor::GameplayAssetKind::Projectile, fps::editor::GameplayAssetKind::Item})
            if (ImGui::MenuItem(fps::editor::gameplayAssetLabel(kind))) {
                try {
                    fps::editor::assetCatalog().setRoot(browser.sourcePath(0));
                    const auto created = fps::editor::createGameplayAsset(browser.sourcePath(0),
                                                                          selectedFolder, kind);
                    browser.refresh();
                    editDataPath = created;
                    status = "Created " + created.generic_string();
                } catch (const std::exception &error) {
                    status = std::string("Create failed: ") + error.what();
                }
            }
        if (ImGui::BeginMenu("User Interface")) {
            if (ImGui::MenuItem("Widget Blueprint")) {
                try {
                    const auto created =
                        fps::editor::createWidgetBlueprint(browser.sourcePath(0), selectedFolder);
                    browser.refresh();
                    editDataPath = created;
                    status = "Created " + created.generic_string();
                } catch (const std::exception &error) {
                    status = std::string("Create failed: ") + error.what();
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("AI")) {
            if (ImGui::MenuItem("Behavior Tree")) {
                try {
                    fps::editor::assetCatalog().setRoot(browser.sourcePath(0));
                    const auto created =
                        fps::editor::createBehaviorTreeAsset(browser.sourcePath(0), selectedFolder);
                    browser.refresh();
                    editDataPath = created;
                    status = "Created " + created.generic_string();
                } catch (const std::exception &error) {
                    status = std::string("Create failed: ") + error.what();
                }
            }
            if (ImGui::MenuItem("Blackboard")) {
                try {
                    fps::editor::assetCatalog().setRoot(browser.sourcePath(0));
                    const auto created =
                        fps::editor::createBlackboardAsset(browser.sourcePath(0), selectedFolder);
                    browser.refresh();
                    editDataPath = created;
                    status = "Created " + created.generic_string();
                } catch (const std::exception &error) {
                    status = std::string("Create failed: ") + error.what();
                }
            }
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(selectedSource != 0);
    if (ImGui::Button("New Folder", {0, 28}))
        requestFolderDialog(1, selectedFolder, {});
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (collections) {
        ImGui::SetNextItemWidth(120);
        if (ImGui::BeginCombo("##asset-collection", selectedCollection.empty()
                                                        ? "Collections"
                                                        : selectedCollection.c_str())) {
            for (const auto &[name, _] : collections->collections()) {
                if (ImGui::Selectable(name.c_str(), selectedCollection == name)) {
                    selectedCollection = name;
                    selectedFolder.clear();
                }
            }
            static std::array<char, 96> newCollection{};
            ImGui::SetNextItemWidth(130);
            ImGui::InputTextWithHint("##new-collection", "New collection", newCollection.data(),
                                     newCollection.size());
            ImGui::SameLine();
            if (ImGui::SmallButton("Create") && newCollection[0]) {
                try {
                    collections->create(newCollection.data());
                    collections->save();
                    selectedCollection = newCollection.data();
                    newCollection.fill('\0');
                } catch (const std::exception &error) {
                    status = error.what();
                }
            }
            ImGui::EndCombo();
        }
    }
    ui::toolbarSeparator(28);
    // Breadcrumb: each segment is a link back up the hierarchy.
    {
        const auto crumb = [&](const char *id, const std::string &label, bool current) {
            const ImVec2 size{ImGui::CalcTextSize(label.c_str()).x + 12, 28};
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const bool clicked = ImGui::InvisibleButton(id, size);
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
                ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + size.x, at.y + size.y},
                                                          ui::color::hover, ui::metric::rounding);
            ImGui::GetWindowDrawList()->AddText(
                {at.x + 6, at.y + (size.y - ImGui::GetFontSize()) * .5f},
                current || hovered ? ui::color::textPrimary : ui::color::textSecondary,
                label.c_str());
            return clicked;
        };
        const auto chevron = [] {
            ImGui::SameLine();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::Dummy({12, 28});
            ui::drawIcon(ImGui::GetWindowDrawList(), ui::Icon::ChevronRight, {at.x + 6, at.y + 14},
                         ui::color::textTertiary, 10);
            ImGui::SameLine();
        };
        ImGui::SameLine();
        if (crumb("crumb-root", "Content", false)) {
            selectedFolder.clear();
            selectedPath.clear();
        }
        chevron();
        if (crumb("crumb-source", browser.sourceName(selectedSource), selectedFolder.empty())) {
            selectedFolder.clear();
            selectedPath.clear();
        }
        std::string walked;
        for (const auto &part : std::filesystem::path(selectedFolder)) {
            walked = walked.empty() ? part.generic_string() : walked + "/" + part.generic_string();
            chevron();
            if (crumb(("crumb-" + walked).c_str(), part.string(), walked == selectedFolder)) {
                selectedFolder = walked;
                selectedPath.clear();
            }
        }
    }
    {
        // Right cluster (item count, search, filters) is laid out from the right edge in screen
        // space and degrades in order: drop the count, narrow the search, hide the filters. It
        // never overlaps the breadcrumb on its left, at any width.
        char count[48];
        std::snprintf(count, sizeof(count), "%zu of %zu items", static_cast<std::size_t>(visible),
                      browser.entries().size());
        constexpr float gap = 8, kindWidth = 104, stateWidth = 100, searchMax = 240, searchMin = 96;
        const float rowY = ImGui::GetItemRectMin().y;
        const float leftEnd = ImGui::GetItemRectMax().x + 16;
        const float rightEdge = panelOrigin.x + panelSize.x - 10;
        const float available = std::max(0.f, rightEdge - leftEnd);
        const float countWidth = ImGui::CalcTextSize(count).x;
        bool showKind = true, showState = true, showCount = true;
        float searchWidth = searchMax;
        const auto needed = [&] {
            return searchWidth + (showCount ? countWidth + gap : 0.f) +
                   (showKind ? kindWidth + gap : 0.f) + (showState ? stateWidth + gap : 0.f);
        };
        if (needed() > available)
            showCount = false;
        if (needed() > available)
            searchWidth = std::max(searchMin, searchWidth - (needed() - available));
        if (needed() > available)
            showState = false;
        if (needed() > available)
            showKind = false;
        searchWidth = std::clamp(searchWidth, 40.f, std::max(40.f, available));
        ImGui::SetCursorScreenPos({std::max(leftEnd, rightEdge - needed()), rowY});
        if (showCount) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", count);
            ImGui::SameLine(0, gap);
        }
        ImGui::SetNextItemWidth(searchWidth);
        if (ImGui::InputTextWithHint("##asset-search", "Search assets", filter.InputBuf,
                                     IM_ARRAYSIZE(filter.InputBuf)))
            filter.Build();
        if (!showCount)
            ImGui::SetItemTooltip("%s", count);
        constexpr const char *kindNames[]{"All kinds",
                                          "Images",
                                          "Meshes",
                                          "Blueprints",
                                          "Audio",
                                          "Scenes",
                                          "Tables",
                                          "Script Graphs",
                                          "Animation Graphs",
                                          "Physical Materials",
                                          "Effects",
                                          "Sound Cues",
                                          "Destruction Presets"};
        if (showKind) {
            ImGui::SameLine(0, gap);
            ImGui::SetNextItemWidth(kindWidth);
            ImGui::Combo("##asset-kind", &kindFilter, kindNames, IM_ARRAYSIZE(kindNames));
        }
        constexpr const char *stateNames[]{"All states", "Ready", "Unchecked", "Invalid", "Stale"};
        if (showState) {
            ImGui::SameLine(0, gap);
            ImGui::SetNextItemWidth(stateWidth);
            ImGui::Combo("##asset-state", &validationFilter, stateNames, IM_ARRAYSIZE(stateNames));
        }
    }
    ImGui::PopStyleVar(2);

    // Body: Sources | Grid | Details, separated by 1 px seams.
    const float bodyTop = panelOrigin.y + stripHeight;
    const float bodyHeight = std::max(1.f, panelSize.y - stripHeight);
    const float sourcesWidth = std::clamp(panelSize.x * .16f, 180.f, 260.f);
    const float detailsWidth = std::clamp(panelSize.x * .22f, 240.f, 340.f);
    const float gridWidth = std::max(120.f, panelSize.x - sourcesWidth - detailsWidth);
    panelDraw->AddRectFilled({panelOrigin.x, bodyTop},
                             {panelOrigin.x + sourcesWidth, bodyTop + bodyHeight},
                             IM_COL32(26, 26, 26, 255));
    panelDraw->AddRectFilled({panelOrigin.x + sourcesWidth - 1, bodyTop},
                             {panelOrigin.x + sourcesWidth, bodyTop + bodyHeight},
                             ui::color::border);
    panelDraw->AddRectFilled({panelOrigin.x + sourcesWidth + gridWidth, bodyTop},
                             {panelOrigin.x + sourcesWidth + gridWidth + 1, bodyTop + bodyHeight},
                             ui::color::border);

    // Sources: linked roots, then the selected source's folder tree.
    ImGui::SetCursorScreenPos({panelOrigin.x, bodyTop});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 6});
    ImGui::BeginChild("Asset folders", {sourcesWidth - 1, bodyHeight},
                      ImGuiChildFlags_AlwaysUseWindowPadding);
    const auto sourceRow = [&](const char *id, const std::string &label, ui::Icon icon,
                               float indent, bool current) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        constexpr float rowHeight = 26;
        const bool clicked = ImGui::InvisibleButton(id, {width, rowHeight});
        const bool hovered = ImGui::IsItemHovered();
        auto *draw = ImGui::GetWindowDrawList();
        if (current || hovered)
            draw->AddRectFilled(at, {at.x + width, at.y + rowHeight},
                                current ? ui::color::selected : ui::color::hover);
        ui::drawIcon(draw, icon, {at.x + 16 + indent, at.y + rowHeight * .5f},
                     current ? ui::color::textPrimary : IM_COL32(214, 180, 96, 255), 15);
        draw->AddText({at.x + 30 + indent, at.y + (rowHeight - ImGui::GetFontSize()) * .5f},
                      current ? ui::color::textPrimary : ui::color::textSecondary, label.c_str());
        return clicked;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::SetCursorPosX(10);
    ImGui::PushFont(ui::fonts().caption);
    ImGui::TextDisabled("SOURCES");
    ImGui::PopFont();
    ImGui::Dummy({0, 4});
    const bool editableSource = selectedSource == 0;
    const auto dropOnFolder = [&](const std::string &folder) {
        if (!ImGui::BeginDragDropTarget())
            return;
        if (const auto *payload = ImGui::AcceptDragDropPayload("FPS_ASSET_REF")) {
            const std::string identity(static_cast<const char *>(payload->Data));
            const auto colon = identity.find(':');
            if (colon != std::string::npos && identity.substr(0, colon) == "0" && editableSource) {
                try {
                    const auto moved = fps::editor::moveAssetToFolder(
                        identity.substr(colon + 1), folder,
                        [&](const std::filesystem::path &from, const std::filesystem::path &to) {
                            browser.renameMove(from, to);
                        });
                    folderCacheAge = 1 << 20;
                    if (!moved.empty()) {
                        selectedPath = "0:" + moved.generic_string();
                        status = "Moved " + identity.substr(colon + 1) + " to " +
                                 moved.generic_string() + " (references updated)";
                    }
                } catch (const std::exception &error) {
                    status = std::string("Move failed: ") + error.what();
                }
            } else {
                status = "Only project assets can be moved between folders";
            }
        }
        ImGui::EndDragDropTarget();
    };
    const auto folderMenu = [&](const std::string &folder) {
        if (!editableSource || !ImGui::BeginPopupContextItem("folder-context"))
            return;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            ImGui::CloseCurrentPopup();
        if (ImGui::MenuItem("New Folder"))
            requestFolderDialog(1, folder, {});
        const bool empty =
            !folder.empty() && fps::editor::folderIsEmpty(browser.sourcePath(0), folder);
        if (ImGui::MenuItem("Rename", nullptr, false, empty))
            requestFolderDialog(2, {}, folder);
        if (ImGui::MenuItem("Delete", nullptr, false, empty)) {
            try {
                fps::editor::deleteEmptyFolder(browser.sourcePath(0), folder);
                if (selectedFolder == folder)
                    selectedFolder.clear();
                expandedFolders.erase(folder);
                expandedDirty = true;
                folderCacheAge = 1 << 20;
                status = "Deleted folder " + folder;
            } catch (const std::exception &error) {
                status = std::string("Delete failed: ") + error.what();
            }
        }
        if (!empty && !folder.empty())
            ImGui::TextDisabled("Only empty folders can be renamed or deleted");
        ImGui::EndPopup();
    };
    for (std::size_t source = 0; source < browser.sourceCount(); ++source) {
        const auto id = "##source-" + std::to_string(source);
        if (sourceRow(id.c_str(), browser.sourceName(source), ui::Icon::Folder, 0,
                      selectedSource == source && selectedFolder.empty())) {
            selectedSource = source;
            selectedFolder.clear();
            selectedPath.clear();
        }
        if (source == 0) {
            // The assets root accepts dropped assets and offers New Folder.
            dropOnFolder({});
            ImGui::PushID("folder-root");
            folderMenu({});
            ImGui::PopID();
        }
        if (source != 0 && ImGui::BeginPopupContextItem("linked-source-context")) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
            ImGui::TextDisabled("%s", browser.sourceName(source).c_str());
            if (ImGui::MenuItem("Remove from Sources")) {
                browser.removeLinkedFolder(source);
                browser.refresh();
                saveLinkedFolders(browser);
                selectedSource = 0;
                selectedFolder.clear();
                selectedPath.clear();
                status = "Linked source removed from navigation";
            }
            ImGui::EndPopup();
        }
        if (source != selectedSource)
            continue;
        // Real folders (empty ones included) merged with folders implied by asset paths.
        if (folderCacheSource != selectedSource || ++folderCacheAge > 45) {
            folderCacheSource = selectedSource;
            folderCacheAge = 0;
            std::set<std::string> merged;
            for (const auto &folder : fps::editor::listFolders(browser.sourcePath(selectedSource)))
                merged.insert(folder);
            for (const auto &entry : browser.entries()) {
                if (entry.source != selectedSource)
                    continue;
                for (auto parent = entry.relativePath.parent_path(); !parent.empty();
                     parent = parent.parent_path())
                    merged.insert(parent.generic_string());
            }
            folderCache.assign(merged.begin(), merged.end());
        }
        for (const auto &row :
             fps::editor::visibleFolderRows(folderCache, expandedFolders, selectedFolder)) {
            constexpr float rowHeight = 26;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            const float indent = static_cast<float>(row.depth) * 14;
            const auto folderId = "##folder-" + row.path;
            const bool clicked = ImGui::InvisibleButton(folderId.c_str(), {width, rowHeight});
            const bool hovered = ImGui::IsItemHovered();
            const bool current = selectedFolder == row.path;
            const ImVec2 arrowCenter{at.x + 12 + indent, at.y + rowHeight * .5f};
            const bool onArrow = clicked && row.hasChildren &&
                                 std::abs(ImGui::GetIO().MousePos.x - arrowCenter.x) <= 9;
            dropOnFolder(row.path);
            ImGui::PushID(row.path.c_str());
            folderMenu(row.path);
            ImGui::PopID();
            auto *draw = ImGui::GetWindowDrawList();
            if (current || hovered)
                draw->AddRectFilled(at, {at.x + width, at.y + rowHeight},
                                    current ? ui::color::selected : ui::color::hover);
            if (row.hasChildren)
                ui::drawIcon(draw, row.expanded ? ui::Icon::ChevronDown : ui::Icon::ChevronRight,
                             arrowCenter, ui::color::textTertiary, 10);
            ui::drawIcon(draw, ui::Icon::Folder, {at.x + 30 + indent, at.y + rowHeight * .5f},
                         current ? ui::color::textPrimary : IM_COL32(214, 180, 96, 255), 15);
            draw->AddText({at.x + 44 + indent, at.y + (rowHeight - ImGui::GetFontSize()) * .5f},
                          current ? ui::color::textPrimary : ui::color::textSecondary,
                          row.name.c_str());
            if (onArrow) {
                if (!expandedFolders.erase(row.path))
                    expandedFolders.insert(row.path);
                expandedDirty = true;
            } else if (clicked) {
                selectedFolder = row.path;
                selectedPath.clear();
                if (row.hasChildren && !row.expanded) {
                    expandedFolders.insert(row.path);
                    expandedDirty = true;
                }
            }
        }
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (expandedDirty && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        expandedDirty = false;
        std::error_code ignored;
        std::filesystem::create_directories(contentFoldersFile().parent_path(), ignored);
        std::ofstream stateFile(contentFoldersFile(), std::ios::trunc);
        stateFile << fps::editor::serializeExpandedFolders(expandedFolders);
    }
    if (openFolderDialogPopup) {
        ImGui::OpenPopup("Folder Name##content-folder");
        openFolderDialogPopup = false;
    }
    if (ImGui::BeginPopupModal("Folder Name##content-folder", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(folderDialogMode == 1
                                   ? (folderDialogParent.empty()
                                          ? "New folder in the assets root"
                                          : ("New folder in " + folderDialogParent).c_str())
                                   : ("Rename " + folderDialogTarget).c_str());
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        const bool submitted =
            ImGui::InputText("##folder-name", folderDialogName.data(), folderDialogName.size(),
                             ImGuiInputTextFlags_EnterReturnsTrue);
        const auto problem = fps::editor::folderNameProblem(folderDialogName.data());
        if (!folderDialogError.empty() || (!problem.empty() && folderDialogName[0] != '\0')) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
            ImGui::TextUnformatted(folderDialogError.empty() ? problem.c_str()
                                                             : folderDialogError.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::BeginDisabled(!problem.empty());
        if (ImGui::Button("OK", {90, 0}) || (submitted && problem.empty())) {
            try {
                if (folderDialogMode == 1) {
                    const auto created = fps::editor::createContentFolder(
                        browser.sourcePath(0), folderDialogParent, folderDialogName.data());
                    selectedFolder = created.generic_string();
                    if (!folderDialogParent.empty())
                        expandedFolders.insert(folderDialogParent);
                    expandedDirty = true;
                    status = "Created folder " + created.generic_string();
                } else {
                    const auto renamed = fps::editor::renameEmptyFolder(
                        browser.sourcePath(0), folderDialogTarget, folderDialogName.data());
                    if (selectedFolder == folderDialogTarget)
                        selectedFolder = renamed.generic_string();
                    status = "Renamed folder to " + renamed.generic_string();
                }
                folderCacheAge = 1 << 20;
                folderDialogMode = 0;
                ImGui::CloseCurrentPopup();
            } catch (const std::exception &error) {
                folderDialogError = error.what();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", {90, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            folderDialogMode = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Grid: square cards, thumbnail well, type stripe, name, type and status.
    ImGui::SetCursorScreenPos({panelOrigin.x + sourcesWidth, bodyTop});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 8});
    ImGui::BeginChild("Asset tiles", {gridWidth, bodyHeight},
                      ImGuiChildFlags_AlwaysUseWindowPadding);
    constexpr float cardWidth = 104;
    constexpr float cardHeight = 128;
    constexpr float cardGap = 8;
    const int columns = std::max(
        1, static_cast<int>((ImGui::GetContentRegionAvail().x + cardGap) / (cardWidth + cardGap)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {cardGap, cardGap});
    int column = 0;
    bool any = false;
    for (const auto &asset : browser.entries()) {
        const auto path = asset.relativePath.generic_string();
        if (!inFolder(asset) || !filter.PassFilter(path.c_str()))
            continue;
        any = true;
        if (column != 0)
            ImGui::SameLine();
        column = (column + 1) % columns;
        const auto identity = assetIdentity(asset);
        const bool selectedCard = selectedPath == identity;
        const ImU32 accent = typeColor(asset);
        const auto origin = ImGui::GetCursorScreenPos();
        ImGui::PushID(identity.c_str());
        if (ImGui::InvisibleButton("asset", {cardWidth, cardHeight}))
            selectedPath = identity;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && asset.source == 0) {
            if (asset.type == "Game Object")
                openBlueprintPath = asset.relativePath;
            else if (asset.type == "Data Table" || asset.type == "Gameplay Tags" ||
                     asset.type == "Widget Blueprint" || asset.type == "Blackboard" ||
                     asset.type == "Behavior Tree" ||
                     fps::editor::gameplayAssetKind(asset.relativePath) ||
                     asset.relativePath.extension() == ".fpsuistyle")
                editDataPath = asset.relativePath;
        }
        // Tiles scrolled out of the grid keep their layout slot but emit no draw geometry.
        const bool tileVisible = ImGui::IsItemVisible();
        if (ImGui::BeginPopupContextItem("asset-context")) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
            selectedPath = identity;
            const auto index = static_cast<std::size_t>(&asset - browser.entries().data());
            const bool projectAsset = asset.source == 0;
            ImGui::TextDisabled("%s", asset.relativePath.filename().string().c_str());
            ImGui::Separator();
            if (asset.type == "Game Object" && projectAsset) {
                if (ImGui::MenuItem("Open Blueprint"))
                    openBlueprintPath = asset.relativePath;
                if (ImGui::MenuItem("Instantiate in Scene"))
                    instantiateBlueprintPath = asset.relativePath;
                ImGui::Separator();
            }
            if (asset.type == "Widget Blueprint" && projectAsset &&
                ImGui::MenuItem("Open in UI Designer"))
                editDataPath = asset.relativePath;
            if ((asset.type == "Blackboard" || asset.type == "Behavior Tree") && projectAsset &&
                ImGui::MenuItem(asset.type == "Blackboard" ? "Edit Blackboard"
                                                           : "Edit Behavior Tree"))
                editDataPath = asset.relativePath;
            if ((asset.type == "Data Table" || asset.type == "Gameplay Tags") && projectAsset &&
                ImGui::MenuItem(asset.type == "Data Table" ? "Edit Data Table"
                                                           : "Edit Gameplay Tags"))
                editDataPath = asset.relativePath;
            if (const auto kind = fps::editor::gameplayAssetKind(asset.relativePath);
                kind && projectAsset &&
                ImGui::MenuItem(
                    (std::string("Edit ") + fps::editor::gameplayAssetLabel(*kind)).c_str()))
                editDataPath = asset.relativePath;
            if (ImGui::MenuItem("Validate"))
                validate(index);
            if (ImGui::MenuItem("Show References"))
                status = "Details lists Depends On / Referenced By for " + path;
            if (ImGui::MenuItem("Rename / Move...", nullptr, false, projectAsset))
                status = "Enter a project-relative destination in asset Details for " + path;
            ImGui::Separator();
            if (ImGui::MenuItem("Copy Path"))
                ImGui::SetClipboardText(path.c_str());
            if (ImGui::MenuItem("Reveal in Explorer")) {
                auto folder = (browser.sourcePath(asset.source) / asset.relativePath)
                                  .parent_path()
                                  .generic_string();
                std::string url = "file:///";
                for (const char character : folder)
                    url += character == ' ' ? std::string("%20") : std::string(1, character);
                if (!SDL_OpenURL(url.c_str()))
                    status = std::string("Could not open folder: ") + SDL_GetError();
            }
            if (collections && projectAsset) {
                ImGui::Separator();
                if (ImGui::BeginMenu("Add to Collection", !collections->collections().empty())) {
                    for (const auto &[name, members] : collections->collections()) {
                        (void)members;
                        if (ImGui::MenuItem(name.c_str())) {
                            collections->add(name, path);
                            collections->save();
                            status = "Added " + path + " to " + name;
                        }
                    }
                    ImGui::EndMenu();
                }
                if (!selectedCollection.empty()) {
                    const auto removeLabel = "Remove from " + selectedCollection;
                    if (ImGui::MenuItem(removeLabel.c_str())) {
                        collections->remove(selectedCollection, path);
                        collections->save();
                        status = "Removed " + path + " from " + selectedCollection;
                    }
                }
            }
            ImGui::EndPopup();
        }
        if (!tileVisible) {
            ImGui::PopID();
            continue;
        }
        auto *draw = ImGui::GetWindowDrawList();
        const ImVec2 end{origin.x + cardWidth, origin.y + cardHeight};
        draw->AddRectFilled(origin, end,
                            selectedCard ? ui::color::selected
                            : hovered    ? ui::color::hover
                                         : ui::color::panelRaised,
                            4);
        constexpr float well = 88; // thumbnail band height; spans the full card width
        draw->AddRectFilled(origin, {origin.x + cardWidth, origin.y + well},
                            IM_COL32(18, 18, 18, 255), 4, ImDrawFlags_RoundCornersTop);
        const auto assetIndex = static_cast<std::size_t>(&asset - browser.entries().data());
        const auto *thumbnail = browser.thumbnail(assetIndex);
        if (thumbnail && !thumbnail->blocks.empty()) {
            // Pre-merged colour blocks (built once off-thread), not one rectangle per pixel.
            constexpr float preview = 72;
            constexpr float pixel = preview / fps::editor::AssetThumbnail::extent;
            const float left = origin.x + (cardWidth - preview) * .5f;
            const float top = origin.y + (well - preview) * .5f;
            for (const auto &block : thumbnail->blocks)
                draw->AddRectFilled(
                    {left + block.x0 * pixel, top + block.y0 * pixel},
                    {left + block.x1 * pixel, top + block.y1 * pixel},
                    IM_COL32(block.color[0], block.color[1], block.color[2], block.color[3]));
        } else {
            ui::drawIcon(draw, typeIcon(asset), {origin.x + cardWidth * .5f, origin.y + well * .5f},
                         accent, 36);
        }
        draw->AddRectFilled({origin.x, origin.y + well - 2},
                            {origin.x + cardWidth, origin.y + well}, accent);
        const auto name = asset.relativePath.filename().string();
        draw->PushClipRect({origin.x + 6, origin.y + well}, {end.x - 6, end.y}, true);
        draw->AddText({origin.x + 8, origin.y + well + 4}, ui::color::textPrimary, name.c_str());
        ImFont *caption = ui::fonts().caption;
        draw->AddText(caption, caption->FontSize, {origin.x + 8, origin.y + well + 21},
                      ui::color::textTertiary, asset.type.c_str());
        draw->PopClipRect();
        // Status dot in the thumbnail corner: green ready, red failed, grey unchecked.
        draw->AddCircleFilled({end.x - 10, origin.y + 10}, 4, statusColor(asset));
        if (selectedCard)
            draw->AddRect(origin, end, ui::color::accent, 4, 0, 1.5f);
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("FPS_ASSET_REF", identity.c_str(), identity.size() + 1);
            ImGui::Text("%s", name.c_str());
            if (asset.type == "3D Model")
                ImGui::TextDisabled("Drop into viewport to import and place");
            else if (asset.type == "Image")
                ImGui::TextDisabled("Drop onto a visible or selected mesh actor");
            ImGui::EndDragDropSource();
        }
        if (hovered)
            ImGui::SetTooltip("%s\n%s  -  %s", path.c_str(), asset.type.c_str(),
                              fps::editor::assetStatusName(asset.status));
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    if (!any)
        ImGui::TextDisabled(filter.IsActive() ? "No assets match the search."
                                              : "This folder has no assets.");
    if (!browser.scanError().empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
        ImGui::TextWrapped("%s", browser.scanError().c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // Details: property rows for the selected asset.
    ImGui::SetCursorScreenPos({panelOrigin.x + sourcesWidth + gridWidth + 1, bodyTop});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12, 10});
    ImGui::BeginChild("Asset details", {0, bodyHeight}, ImGuiChildFlags_AlwaysUseWindowPadding);
    const auto found = std::find_if(
        browser.entries().begin(), browser.entries().end(),
        [&](const fps::editor::AssetEntry &entry) { return assetIdentity(entry) == selectedPath; });
    if (found != browser.entries().end()) {
        ImGui::PushFont(ui::fonts().strong);
        ImGui::TextUnformatted(found->relativePath.filename().string().c_str());
        ImGui::PopFont();
        ImGui::Dummy({0, 4});
        const float labelWidth = 76;
        const auto row = [&](const char *label, const char *value, ImU32 valueColor) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::textSecondary));
            ImGui::TextUnformatted(label);
            ImGui::PopStyleColor();
            ImGui::SameLine(labelWidth);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(valueColor));
            ImGui::TextWrapped("%s", value);
            ImGui::PopStyleColor();
        };
        row("Source", browser.sourceName(found->source).c_str(), ui::color::textPrimary);
        row("Path", found->relativePath.generic_string().c_str(), ui::color::textPrimary);
        row("Type", found->type.c_str(), typeColor(*found));
        if (!found->resourceId.empty())
            row("Resource ID", found->resourceId.c_str(), ui::color::textPrimary);
        if (collections && found->source == 0) {
            ImGui::SetNextItemWidth(-1);
            static std::array<char, 96> tagInput{};
            ImGui::InputTextWithHint("##asset-tag", "Add searchable tag", tagInput.data(),
                                     tagInput.size());
            if (ImGui::Button("Save Tag", {ImGui::GetContentRegionAvail().x, 26}) && tagInput[0]) {
                auto tags = collections->tags(found->relativePath.generic_string());
                tags.push_back(tagInput.data());
                collections->setTags(found->relativePath.generic_string(), std::move(tags));
                collections->save();
                tagInput.fill('\0');
            }
            const auto addToCollection = "Add to " + selectedCollection;
            if (!selectedCollection.empty() &&
                ImGui::Button(addToCollection.c_str(), {ImGui::GetContentRegionAvail().x, 26})) {
                collections->add(selectedCollection, found->relativePath.generic_string());
                collections->save();
            }
            static std::array<char, 260> destinationPath{};
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##asset-destination", "New project-relative path",
                                     destinationPath.data(), destinationPath.size());
            if (ImGui::Button("Rename / Move", {ImGui::GetContentRegionAvail().x, 26}) &&
                destinationPath[0]) {
                try {
                    browser.renameMove(found->relativePath, destinationPath.data());
                    selectedPath = destinationPath.data();
                    status = "Moved asset and fixed up authored references";
                    destinationPath.fill('\0');
                } catch (const std::exception &error) {
                    status = std::string("Asset move failed: ") + error.what();
                }
            }
        }
        if (found->source == 0 &&
            (found->type == "Image" || found->type == "3D Model" || found->type == "Game Object" ||
             found->type == "Audio" || found->type == "Navigation" || found->type == "Data Table" ||
             found->type == "Visual Script Graph" || found->type == "Animation Graph")) {
            const auto info =
                browser.resourceInfo(static_cast<std::size_t>(found - browser.entries().begin()));
            if (!info.sourceReferences.empty()) {
                std::string provenance;
                for (const auto &source : info.sourceReferences) {
                    if (!provenance.empty())
                        provenance += ", ";
                    provenance += source;
                }
                row("Source Ref", provenance.c_str(), ui::color::textPrimary);
            }
            if (!info.dependencies.empty()) {
                std::string dependencies;
                for (const auto &dependency : info.dependencies) {
                    if (!dependencies.empty())
                        dependencies += ", ";
                    dependencies += dependency.value;
                }
                row("Depends On", dependencies.c_str(), ui::color::textPrimary);
            }
            if (!info.dependents.empty()) {
                std::string referencers;
                for (const auto &referencer : info.dependents) {
                    if (!referencers.empty())
                        referencers += ", ";
                    referencers += referencer.value;
                }
                row("Referenced By", referencers.c_str(), ui::color::textPrimary);
            }
        }
        row("Status", fps::editor::assetStatusName(found->status), statusColor(*found));
        if (found->source == 0 && !found->resourceId.empty() &&
            ImGui::Button("Show References", {ImGui::GetContentRegionAvail().x, 26})) {
            const auto info =
                browser.resourceInfo(static_cast<std::size_t>(found - browser.entries().begin()));
            status = info.dependents.empty()
                         ? "No registry referencers for " + found->relativePath.generic_string()
                         : "Registry referencers: " + std::to_string(info.dependents.size());
        }
        ImGui::Dummy({0, 6});
        if (found->source == 0 && found->type == "Data Table" &&
            ImGui::Button("Edit Data Table", {ImGui::GetContentRegionAvail().x, 28}))
            editDataPath = found->relativePath;
        if (found->source == 0 && found->type == "Widget Blueprint" &&
            ImGui::Button("Open in UI Designer", {ImGui::GetContentRegionAvail().x, 28}))
            editDataPath = found->relativePath;
        if (found->source == 0 && found->type == "Gameplay Tags" &&
            ImGui::Button("Edit Gameplay Tags", {ImGui::GetContentRegionAvail().x, 28}))
            editDataPath = found->relativePath;
        if (found->source == 0 && found->type == "Project Settings" &&
            ImGui::Button("Edit Project Settings", {ImGui::GetContentRegionAvail().x, 28}))
            editDataPath = found->relativePath;
        if (found->source == 0 && found->type == "Behavior Tree" &&
            ImGui::Button("Edit Behavior Tree", {ImGui::GetContentRegionAvail().x, 28}))
            editDataPath = found->relativePath;
        ImGui::BeginDisabled(batch.has_value());
        if (ImGui::Button("Validate", {ImGui::GetContentRegionAvail().x, 28}))
            validate(static_cast<std::size_t>(found - browser.entries().begin()));
        if (found->source == 0 &&
            (found->type == "Image" || found->type == "3D Model" || found->type == "Game Object" ||
             found->type == "Audio" || found->type == "Navigation" || found->type == "Data Table" ||
             found->type == "Visual Script Graph" || found->type == "Animation Graph") &&
            ImGui::Button("Reload Resource", {ImGui::GetContentRegionAvail().x, 28})) {
            const auto index = static_cast<std::size_t>(found - browser.entries().begin());
            browser.reload(index);
            const auto &reloaded = browser.entries()[index];
            const auto info = browser.resourceInfo(index);
            status = std::string("Resource ") + fps::editor::assetStatusName(reloaded.status) +
                     ": " + reloaded.relativePath.generic_string();
            log.info("subsystem=editor event=resource-reloaded id=" + info.id.value +
                     " state=" + fps::resources::resourceStateName(info.state) +
                     " revision=" + std::to_string(info.revision));
            log.flush();
        }
        if (found->type == "Game Object" && found->source == 0) {
            const auto assetIndex = static_cast<std::size_t>(found - browser.entries().begin());
            ImGui::BeginDisabled(found->status == fps::editor::AssetStatus::Missing ||
                                 found->status == fps::editor::AssetStatus::Failed);
            if (ImGui::Button("Open Blueprint", {ImGui::GetContentRegionAvail().x, 28}))
                openBlueprintPath = found->relativePath;
            if (ImGui::Button("Instantiate in Scene", {ImGui::GetContentRegionAvail().x, 28}))
                instantiateBlueprintPath = found->relativePath;
            ImGui::EndDisabled();
            if (found->status == fps::editor::AssetStatus::Unchecked)
                browser.validate(assetIndex);
        }
        ImGui::EndDisabled();
        if (!found->detail.empty()) {
            ImGui::Dummy({0, 6});
            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::textSecondary));
            ImGui::TextWrapped("%s", found->detail.c_str());
            ImGui::PopStyleColor();
        }
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::textTertiary));
        ImGui::TextWrapped("Select an asset to see its source, type and validation result.");
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    {
        std::lock_guard lock(folderDialog.mutex);
        if (folderDialog.selected) {
            try {
                browser.addLinkedFolder(pathFromUtf8(*folderDialog.selected));
                browser.refresh();
                saveLinkedFolders(browser);
                selectedSource = browser.sourceCount() - 1;
                selectedFolder.clear();
                selectedPath.clear();
                status = "Linked source folder " + browser.sourceName(browser.sourceCount() - 1);
                log.info("subsystem=editor event=source-folder-linked count=" +
                         std::to_string(browser.sourceCount() - 1));
                log.flush();
            } catch (const std::exception &error) {
                status = std::string("Folder link failed: ") + error.what();
            }
            folderDialog.selected.reset();
        }
        if (!folderDialog.error.empty()) {
            status = "Folder picker failed: " + folderDialog.error;
            folderDialog.error.clear();
        }
    }
}

// Maps an SDL keycode to ImGui's named key (letters/digits/punctuation/navigation/editing).
ImGuiKey toImGuiKey(std::uint32_t keycode) {
    if (keycode >= SDLK_A && keycode <= SDLK_Z) {
        return static_cast<ImGuiKey>(ImGuiKey_A + (keycode - SDLK_A));
    }
    if (keycode >= SDLK_0 && keycode <= SDLK_9) {
        return static_cast<ImGuiKey>(ImGuiKey_0 + (keycode - SDLK_0));
    }
    switch (keycode) {
    case SDLK_TAB:
        return ImGuiKey_Tab;
    case SDLK_LEFT:
        return ImGuiKey_LeftArrow;
    case SDLK_RIGHT:
        return ImGuiKey_RightArrow;
    case SDLK_UP:
        return ImGuiKey_UpArrow;
    case SDLK_DOWN:
        return ImGuiKey_DownArrow;
    case SDLK_PAGEUP:
        return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN:
        return ImGuiKey_PageDown;
    case SDLK_HOME:
        return ImGuiKey_Home;
    case SDLK_END:
        return ImGuiKey_End;
    case SDLK_INSERT:
        return ImGuiKey_Insert;
    case SDLK_DELETE:
        return ImGuiKey_Delete;
    case SDLK_BACKSPACE:
        return ImGuiKey_Backspace;
    case SDLK_SPACE:
        return ImGuiKey_Space;
    case SDLK_RETURN:
        return ImGuiKey_Enter;
    case SDLK_KP_ENTER:
        return ImGuiKey_KeypadEnter;
    case SDLK_ESCAPE:
        return ImGuiKey_Escape;
    case SDLK_LSHIFT:
        return ImGuiKey_LeftShift;
    case SDLK_RSHIFT:
        return ImGuiKey_RightShift;
    case SDLK_LCTRL:
        return ImGuiKey_LeftCtrl;
    case SDLK_RCTRL:
        return ImGuiKey_RightCtrl;
    case SDLK_MINUS:
        return ImGuiKey_Minus;
    case SDLK_EQUALS:
        return ImGuiKey_Equal;
    case SDLK_COMMA:
        return ImGuiKey_Comma;
    case SDLK_PERIOD:
        return ImGuiKey_Period;
    case SDLK_SLASH:
        return ImGuiKey_Slash;
    case SDLK_SEMICOLON:
        return ImGuiKey_Semicolon;
    case SDLK_APOSTROPHE:
        return ImGuiKey_Apostrophe;
    case SDLK_LEFTBRACKET:
        return ImGuiKey_LeftBracket;
    case SDLK_RIGHTBRACKET:
        return ImGuiKey_RightBracket;
    case SDLK_BACKSLASH:
        return ImGuiKey_Backslash;
    default:
        return ImGuiKey_None;
    }
}

// Bridges the platform's raw key events to ImGui only while a text field wants them.
struct KeyRouting {
    bool wantTextInput = false;
    bool shift = false;
};
void routeKey(void *context, std::uint32_t keycode, bool pressed) {
    auto &routing = *static_cast<KeyRouting *>(context);
    ImGuiIO &io = ImGui::GetIO();
    const bool shiftKey = keycode == SDLK_LSHIFT || keycode == SDLK_RSHIFT;
    const bool ctrlKey = keycode == SDLK_LCTRL || keycode == SDLK_RCTRL;
    if (shiftKey) {
        routing.shift = pressed;
        io.AddKeyEvent(ImGuiMod_Shift, pressed);
    } else if (ctrlKey) {
        io.AddKeyEvent(ImGuiMod_Ctrl, pressed);
    }
    // Releases always reach ImGui: the press that commits a field (Enter/Tab/Esc) turns
    // WantTextInput off, and a dropped release would leave the key "held" so the next text edit
    // auto-repeats it and exits at once. Shift/Ctrl always reach it so Ctrl+click works. Alt is
    // never forwarded (ImGui would toggle its menu nav layer); fields read it via dragFieldInput.
    if (!fps::editor::forwardKeyToUi(routing.wantTextInput, pressed, shiftKey || ctrlKey)) {
        return;
    }
    if (const auto key = toImGuiKey(keycode); key != ImGuiKey_None) {
        io.AddKeyEvent(key, pressed);
    }
    if (!pressed || !routing.wantTextInput) {
        return;
    }
    unsigned codepoint = 0;
    if (keycode >= SDLK_A && keycode <= SDLK_Z) {
        codepoint = static_cast<unsigned>(routing.shift ? 'A' + (keycode - SDLK_A)
                                                        : 'a' + (keycode - SDLK_A));
    } else if (keycode >= SDLK_0 && keycode <= SDLK_9) {
        constexpr char shifted[] = ")!@#$%^&*(";
        codepoint = routing.shift ? static_cast<unsigned>(shifted[keycode - SDLK_0])
                                  : static_cast<unsigned>('0' + (keycode - SDLK_0));
    } else if (keycode == SDLK_SPACE) {
        codepoint = ' ';
    } else if (keycode == SDLK_MINUS) {
        codepoint = routing.shift ? '_' : '-';
    } else if (keycode == SDLK_PERIOD) {
        codepoint = routing.shift ? '>' : '.';
    } else if (keycode == SDLK_COMMA) {
        codepoint = routing.shift ? '<' : ',';
    } else if (keycode == SDLK_SLASH) {
        codepoint = routing.shift ? '?' : '/';
    } else if (keycode == SDLK_EQUALS) {
        codepoint = routing.shift ? '+' : '=';
    }
    if (codepoint != 0) {
        io.AddInputCharacter(codepoint);
    }
}

} // namespace

int main() {
#if defined(_MSC_VER) && defined(_DEBUG)
    // Automation (FPS_ENGINE_NO_CRT_DIALOGS=1) fails on stderr instead of blocking on a modal
    // CRT assert dialog.
    if (const char *quiet = SDL_getenv("FPS_ENGINE_NO_CRT_DIALOGS"); quiet && quiet[0] == '1') {
        for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
            _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
            _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
        }
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    }
#endif
    try {
        fps::core::Log log(std::nullopt);
        fps::platform::WindowConfig windowConfig;
        windowConfig.title = "FPS Engine - Editor";
        windowConfig.vulkan = true;
        fps::platform::Window window(windowConfig);
        auto *native = fps::platform::detail::WindowAccess::sdlWindow(window);
        // --- Input framework (Play mode controls) ---
        fps::input::InputManager inputManager(&log);
        auto assets = fps::platform::executableDirectory() / "assets";
        auto editorActionsPath = assets / "input-actions.fpsinput";
        std::vector<fps::input::ActionMapError> amapErrors;
        std::vector<std::string> gameplayActionNames;
        if (std::filesystem::exists(editorActionsPath)) {
            const auto actionMap = fps::input::loadActionMap(editorActionsPath, amapErrors);
            inputManager.registerContext("gameplay", 100, actionMap);
            // Menu navigation actions for the game UI (ADR 0055).
            inputManager.registerContext("ui", 200, actionMap);
            if (const auto *gameplayContext = actionMap.findContext("gameplay"))
                for (const auto &action : gameplayContext->actions)
                    gameplayActionNames.push_back(action.name);
        }
        for (const auto &err : amapErrors)
            log.warning("subsystem=input event=action-map-error detail=" + err.message);
        inputManager.pushContext("gameplay");
        inputManager.pushEvent(fps::input::FocusEvent{window.input().focused()});
        window.setInputEventSink(
            [](void *ctx, const fps::input::InputEvent &e) {
                static_cast<fps::input::InputManager *>(ctx)->pushEvent(e);
            },
            &inputManager);
        const auto userSettingsPath = fps::platform::executableDirectory().parent_path() /
                                      "user-settings" / "input-rebinding.fpsinput";
        if (std::filesystem::exists(userSettingsPath))
            inputManager.loadUserBindings(userSettingsPath);
        fps::editor::NativeMenu nativeMenu;
        if (!nativeMenu.attach(native, editorMenuColumns()))
            std::cout << "editor event=native-menu-unavailable\n" << std::flush;
        const auto commandRegistry = fps::editor::makeEditorCommandRegistry();
        int paletteCommand = 0;
        std::array<char, 128> commandPaletteFilter{};
        std::string windowTitle;
        fps::renderer::Renderer renderer(window, log);
        // Video / user settings (ADR 0053), applied to the renderer and window.
        const auto videoSettingsPath = editorVideoSettingsFile();
        std::string videoDiagnostic;
        fps::renderer::VideoSettings videoSettings =
            fps::renderer::loadVideoSettings(videoSettingsPath, videoDiagnostic);
        if (!videoDiagnostic.empty())
            log.warning("subsystem=video event=settings-invalid detail=" + videoDiagnostic);
        if (const char *cvars = SDL_getenv("FPS_ENGINE_VIDEO_CVARS")) {
            // FPS_ENGINE_VIDEO_CVARS="sg.ShadowQuality 0;r.ScreenPercentage 50": this run only.
            std::istringstream commands(cvars);
            std::string command;
            while (std::getline(commands, command, ';')) {
                const auto result = fps::renderer::applyVideoConsoleCommand(videoSettings, command);
                log.info("subsystem=video event=cvar command=\"" + command + "\" result=\"" +
                         (result.handled ? result.message : "not a video console variable") + "\"");
            }
        }
        bool showVideoSettings = false;
        const auto applyVideoSettings = [&] {
            renderer.setQuality(fps::renderer::resolveQuality(videoSettings.scalability));
            renderer.setResolutionScale(videoSettings.resolutionScale);
            renderer.setMaxFps(videoSettings.maxFps);
            renderer.setVSync(videoSettings.vsync);
            if (!window.setDisplayMode(
                    static_cast<fps::platform::DisplayMode>(videoSettings.windowMode)))
                log.warning("subsystem=video event=window-mode-refused mode=" +
                            std::string(fps::renderer::windowModeName(videoSettings.windowMode)));
        };
        const auto changeVideoSettings = [&](const fps::renderer::VideoSettings &next) {
            videoSettings = next;
            applyVideoSettings();
            const auto failure = fps::renderer::saveVideoSettings(videoSettingsPath, videoSettings);
            if (!failure.empty())
                log.warning("subsystem=video event=settings-save-failed detail=" + failure);
        };
        applyVideoSettings();
        fps::audio::AudioSystem audio;
        log.info(audio.status().available
                     ? "subsystem=audio event=initialized backend=miniaudio"
                     : "subsystem=audio event=unavailable detail=" + audio.status().diagnostic);

        auto scene = fps::scene::Scene::defaultArena();
        auto savedScene = scene;
        fps::scene::WeaponComponent weapon;
        fps::scene::Scene runtimeScene;
        struct AnimatedActor {
            std::uint64_t id = 0;
            std::string mesh;
            fps::animation::PlaybackSettings settings;
            std::shared_ptr<const fps::resources::Mesh> resource;
        };
        fps::animation::AnimationSystem animationSystem;
        fps::gameplay::GameplayGraphRuntime graphRuntime;
        std::size_t graphLogCursor = 0;
        std::size_t graphDiagnosticCursor = 0;
        std::vector<AnimatedActor> animatedActors;
        std::unordered_map<std::uint64_t, fps::audio::PlaybackHandle> emitterPlayback;
        std::vector<fps::audio::PlaybackHandle> oneShotPlayback;
        std::shared_ptr<const fps::resources::AudioClip> firingClip;
        bool playing = false;
        std::unique_ptr<fps::core::Camera> playCamera;
        std::unique_ptr<fps::gameplay::Player> player;
        std::unique_ptr<fps::gameplay::GameMode> playGameMode;
        std::string playGameModeAssetPath;
        std::unique_ptr<fps::gameplay::Controller> playController;
        fps::scene::CameraComponent playPawnCamera;
        fps::scene::CharacterComponent playPawnCharacter;
        fps::scene::CharacterAsset playPawnCharacterAsset;
        fps::gameplay::CameraManager playCameraManager;
        std::uint64_t playPawnId = 0;
        fps::gameplay::GameState playGameState;
        std::shared_ptr<fps::gameplay::GameplayScriptContext> playScriptContext;
        fps::gameplay::PlayerConfig playTuning;
        int playRespawnsUsed = 0;
        double playDefeatedSeconds = 0;
        bool playDefeated = false;
        // Play-mode body + rifle presentation shared with the sandbox (ADR 0044).
        std::unique_ptr<fps::gameplay::CharacterPresentation> playCharacter;
        std::vector<fps::scene::Entity> characterEntities;
        // Tracers, flash, impacts, decals, shake and weapon sounds for Play (ADR 0046).
        fps::gameplay::WeaponFeedback playFeedback;
        fps::audio::SoundCuePlayer cuePlayer;
        std::shared_ptr<const fps::gameplay::GameplayContent> playContent;
        fps::editor::ResolvedInstanceCache resolvedInstanceCache;
        std::unique_ptr<fps::gameplay::BotSquad> bot; // every AI opponent in Play (ADR 0065)
        std::unique_ptr<fps::navigation::NavigationSystem> runtimeNavigation;
        std::uint64_t botEntityId = 0;
        fps::gameplay::BotClips playBotClips;        // idle/walk clips of the match bots (ADR 0065)
        fps::scene::WeaponComponent playBotWeapon;   // their weapon, for tracers and fire sound
        fps::gameplay::HeldWeaponSet playBotWeapons; // the weapon each bot holds (ADR 0067)
        std::vector<fps::gameplay::HeldWeaponOwner> playBotOwners;
        // Match rules in Play (ADR 0065): flow, presenter/kill feed, queued events and the
        // bookkeeping that attributes player deaths.
        std::unique_ptr<fps::gameplay::MatchFlow> playMatchFlow;
        fps::gameplay::MatchPresenter playPresenter;
        std::vector<fps::gameplay::MatchEvent> matchEventQueue;
        bool playAliveLastFrame = true;
        std::uint64_t playKiller = 0;
        // Death flow (ADR 0067): the defeated player's screen, camera and respawn input.
        fps::gameplay::DeathFlow playDeathFlow;
        fps::core::Camera playFallenCamera;
        std::uint64_t playDeathKiller = 0;
        std::map<std::uint64_t, fps::core::Vec3>
            playBotFeet; // bot id -> feet, for the orbit camera
        std::array<std::array<float, 4>, 3> targetTints{};
        float hitMarker = 0;
        std::string status = "Ready";
        auto scenePath = SDL_getenv("FPS_ENGINE_TEST_SCENE")
                             ? std::filesystem::path(SDL_getenv("FPS_ENGINE_TEST_SCENE"))
                             : std::filesystem::temp_directory_path() / "fps-editor-scene.fps";
        std::optional<fps::editor::ProjectDocument> projectSession;
        std::unique_ptr<fps::editor::ContentCollections> contentCollections;
        std::filesystem::path pendingDocumentPath;
        fps::editor::BlueprintDocument blueprintDocument;
        fps::editor::AssetEditorHost documentHost;
        std::filesystem::path requestedBlueprintOpen;
        std::filesystem::path requestedBlueprintInstantiate;
        bool requestedBlueprintCreate = false;
        std::filesystem::path pendingBlueprintPath;
        // Component type (GameObjectComponent variant index) the Blueprint editor scrolls to and
        // opens once, set by the Details "Edit Blueprint" buttons (ADR 0049).
        std::optional<std::size_t> blueprintFocusComponent;
        std::filesystem::path blueprintFocusPath;
        bool pendingBlueprintCreate = false;
        bool pendingBlueprintClose = false;
        bool openBlueprintPrompt = false;
        std::string blueprintPromptError;
        const auto projectRelativeScene = [&](const std::filesystem::path &path) {
            if (!projectSession)
                return;
            const auto root = std::filesystem::canonical(projectSession->root());
            const auto canonical = std::filesystem::weakly_canonical(path);
            const auto match =
                std::mismatch(root.begin(), root.end(), canonical.begin(), canonical.end());
            if (match.first != root.end() || canonical.extension() != ".fps")
                throw std::runtime_error(
                    "active project scenes must be .fps files inside the project");
        };

        KeyRouting routing;
        window.setKeySink(routeKey, &routing);
        // Blender-style infinite drag on numeric fields: the OS cursor wraps at window edges and
        // ImGui's pointer history is shifted by the same offset so the value never jumps.
        fps::editor::DragWrapTracker dragWrap;
        ImVec2 pendingPointerWarp{0, 0};

        ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        // Docking and multi-viewports (ADR 0060): asset editors are genuine OS windows whose
        // tabs dock inside each other. Windows dragged out of an editor keep the OS title bar.
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable |
                          ImGuiConfigFlags_DpiEnableScaleFonts;
        io.ConfigViewportsNoDecoration = false;
        io.ConfigDockingTransparentPayload = false;
        fps::editor::ui::loadFonts(
            io,
            std::filesystem::path{SDL_getenv("WINDIR") ? SDL_getenv("WINDIR") : "C:/Windows"} /
                "Fonts",
            fps::platform::executableDirectory() / "editor-assets" / "lucide-icons.ttf");
        fps::editor::ui::applyTheme();
        // Inter, the game UI font, for the UI Designer's preview text (ADR 0055).
        ImFont *designerPreviewFont = nullptr;
        {
            const auto interPath = fps::platform::executableDirectory() / "starter-project" /
                                   "assets" / "fonts" / "Inter.ttf";
            if (std::filesystem::exists(interPath))
                designerPreviewFont =
                    io.Fonts->AddFontFromFileTTF(interPath.string().c_str(), 36.0f);
            io.FontDefault = fps::editor::ui::fonts().regular ? fps::editor::ui::fonts().regular
                                                              : io.FontDefault;
        }
        unsigned char *pixels = nullptr;
        int atlasWidth = 0;
        int atlasHeight = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
        renderer.setUiTexture(
            static_cast<std::uint32_t>(atlasWidth), static_cast<std::uint32_t>(atlasHeight),
            std::span{pixels, static_cast<std::size_t>(atlasWidth) * atlasHeight * 4});
        io.Fonts->SetTexID(static_cast<ImTextureID>(1));
        fps::editor::ViewportBackend viewportBackend(window, renderer);
        const auto assetWindowPrefsPath = assetWindowPrefsFile();
        auto &assetWindowsHost = fps::editor::assetWindows();
        assetWindowsHost.attach(&viewportBackend, loadAssetWindowPrefs(assetWindowPrefsPath));
        auto savedAssetWindowPrefs = assetWindowsHost.prefs();

        fps::core::Camera camera;
        // Viewport navigation overlay state (ADR 0062): the Camera button views through the
        // Player Start and restores this editor camera on the way back.
        bool viewThroughStart = false;
        fps::core::Camera editorCameraBackup;
        bool navLogged = false;
        bool navWasHot = false;
        fps::editor::nav::GizmoPivot navPivot;
        fps::editor::nav::SnapAnimation navSnap;
        // FPS_ENGINE_TEST_VIEW=top|bottom|front|back|right|left|ortho|persp|camera: apply one
        // view command on the first frame (screenshots and manual verification).
        int testViewFrames = 0;
        std::string testView =
            SDL_getenv("FPS_ENGINE_TEST_VIEW") ? SDL_getenv("FPS_ENGINE_TEST_VIEW") : "";
        camera.position = {-13, 11, 20};
        camera.yaw = -0.56f;
        camera.pitch = -0.4f;

        std::uint64_t selected = scene.entities().size() > 1 ? scene.entities()[1].id : 0;
        // Multi-selection (ADR 0042). `selected` stays the primary for single-selection code
        // paths; syncSelection() adopts any id they assign.
        fps::editor::SelectionSet selection;
        selection.selectOnly(selected);
        ViewportDrag viewportDrag;
        EditHistory history;
        std::optional<fps::scene::Scene> inspectorTransactionBefore;
        std::optional<fps::scene::GameObjectBlueprint> blueprintTransactionBefore;
        bool sceneDirty = false;
        PendingDocumentAction pendingDocumentAction = PendingDocumentAction::None;
        std::string documentPromptError;
        bool openDocumentPrompt = false;
        fps::editor::TransformTool activeTool = fps::editor::TransformTool::Move;
        bool selectionMode = false;
        bool showCollision = false;
        // Viewport icons for mesh-less actors (lights, sound emitters), View > Show Icons.
        bool showIcons = true;
        bool showNavigation = false;
        std::optional<fps::resources::NavigationData> navigationData;
        std::unique_ptr<fps::navigation::NavigationSystem> navigationSystem;
        std::uint64_t navigationResourceRevision = 0;
        fps::navigation::PathResult navigationPreview;
        std::string loadedNavigationPath;
        std::string navigationDiagnostic;
        bool navigationStale = false;
        bool localSpace = false;
        constexpr float defaultSnapStep = 0.5f;
        float snapStep = defaultSnapStep;
        float lastSnapStep = snapStep;
        int navigation = 0;
        fps::editor::AssetBrowser assetBrowser(assets, &renderer.resourceManager());
        loadLinkedFolders(assetBrowser);
        fps::editor::EditorLayoutSettings layoutSettings;
        const auto layoutPath = editorLayoutFile();
        loadEditorLayout(layoutPath, layoutSettings);
        const auto blueprintHostPath = blueprintHostFile();
        auto blueprintHost = loadBlueprintHost(blueprintHostPath);
        // Screen rectangle the Blueprint editor occupied last frame (floating window or pane);
        // pointer routing uses it before this frame's windows exist.
        fps::editor::EditorRect blueprintHostRect;
        bool blueprintHostFocused = false;
        bool blueprintHostFocusRequested = false;
        auto savedBlueprintHost = blueprintHost;
        std::string blueprintPreviewMeshPath;
        std::vector<std::pair<fps::core::Vec3, fps::core::Vec3>> blueprintPreviewEdges;
        std::string blueprintPreviewError;
        bool blueprintWindowPlaced = false;
        float blueprintPreviewYaw = .7f;
        float blueprintPreviewPitch = -.45f;
        float blueprintPreviewDistance = 3.2f;
        // A drawer restored open must show its assets without a tab click first.
        if (layoutSettings.dockExpanded && layoutSettings.bottomTab == 0)
            assetBrowser.refresh();
        ImGuiTextFilter outlinerFilter;
        ImGuiTextFilter inspectorFilter;
        std::array<char, 256> consoleInput{};
        std::deque<std::string> consoleLines{"Type help for editor commands."};
        std::deque<std::string> outputLines{"Editor ready"};
        // ADR 0051: lighting warnings already reported, and the per-actor Details warning text.
        std::vector<std::string> lastLightingWarnings;
        std::unordered_map<std::uint64_t, std::string> lightActorWarnings;
        std::string previousOutputStatus = "Ready";
        bool paused = false;
        // Game UI for Play (ADR 0055): created on the first Play frame, destroyed on Stop.
        std::unique_ptr<fps::ui::GameUi> gameUi;
        fps::renderer::HudState lastHud;
        bool uiRequestedStop = false;
        bool uiCursorWasVisible = false;
        bool rightSplitterWasActive = false;
        bool stackSplitterWasActive = false;
        bool dockSplitterWasActive = false;
        auto &folderDialog = folderDialogState();
        auto &fileDialog = fileDialogState();
        std::string selectedAsset;
        // Right-click menus and their keyboard shortcuts raise requests; the shared popups open
        // after the Outliner in one stable ID context (see "Shared right-click menus").
        // One clipboard per copied selection root (ADR 0042).
        std::vector<fps::editor::EntityClipboard> entityClipboard;
        std::filesystem::path requestedDataEdit;
        std::vector<fps::editor::GameplayAssetEditor> gameplayEditors;
        std::vector<fps::editor::UiStyleEditor> uiStyleEditors;
        // UI Designer windows (ADR 0055) and the font they measure text with.
        std::vector<std::unique_ptr<fps::editor::WidgetDesigner>> widgetDesigners;
        std::shared_ptr<fps::ui::UiFont> designerMeasureFont;
        struct WidgetHistoryHost final : fps::editor::WidgetSnapshotHost {
            std::vector<std::unique_ptr<fps::editor::WidgetDesigner>> *designers = nullptr;
            bool exchange(fps::editor::WidgetSnapshot &snapshot) override {
                for (auto &designer : *designers)
                    if (designer->document.id == snapshot.document) {
                        designer->document.exchange(snapshot);
                        return true;
                    }
                return false;
            }
        } widgetHistoryHost;
        widgetHistoryHost.designers = &widgetDesigners;
        fps::editor::DataTableEditor dataTableEditor;
        fps::editor::GameplayTagEditor gameplayTagEditor;
        std::vector<fps::editor::BlackboardEditor> blackboardEditors;
        std::vector<fps::editor::BehaviorTreeEditor> behaviorTreeEditors;
        std::uint64_t contextEntity = 0;
        bool actorContextRequested = false;
        bool sceneContextRequested = false;
        bool renameRequested = false;
        bool duplicateRequested = false;
        bool copyRequested = false;
        bool pasteRequested = false;
        std::array<char, 65> renameBuffer{};
        std::optional<fps::scene::GameObjectComponent> componentClipboard;
        fps::core::Camera rightPressCamera;
        std::size_t selectedAssetSource = 0;
        std::string selectedAssetFolder;
        std::string selectedCollection;
        ImGuiTextFilter assetFilter;
        std::optional<std::size_t> assetValidationBatch;
        const auto openSceneAt = [&](const std::filesystem::path &path) {
            auto loaded = fps::scene::Scene::load(path);
            projectRelativeScene(path);
            if (projectSession) {
                auto candidate = *projectSession;
                candidate.startupScene =
                    std::filesystem::absolute(path).lexically_normal().lexically_relative(
                        candidate.root());
                candidate.save();
                projectSession = std::move(candidate);
            }
            scene = std::move(loaded);
            scenePath = std::filesystem::absolute(path).lexically_normal();
            savedScene = scene;
            selected = 0;
            history.clear();
            inspectorTransactionBefore.reset();
            sceneDirty = false;
            status = "Loaded " + scenePath.filename().string();
            log.info("subsystem=editor event=scene-loaded actors=" +
                     std::to_string(scene.entities().size()));
            log.flush();
        };
        // ADR 0051: the Point/Spot shadow budget comes from project.fpssettings (Lighting).
        const auto applyProjectLightingSettings = [&](const fps::scene::Scene &activeScene) {
            std::vector<std::string> settingsDiagnostics;
            const auto lighting =
                fps::gameplay::loadProjectSettings(renderer.resourceManager(), settingsDiagnostics);
            for (const auto &diagnostic : settingsDiagnostics)
                log.info("subsystem=content event=asset-unavailable detail=" + diagnostic);
            renderer.setShadowSettings({static_cast<std::uint32_t>(lighting.maxShadowedLights),
                                        static_cast<std::uint32_t>(lighting.shadowResolution),
                                        static_cast<std::uint32_t>(lighting.shadowLayers)});
            const auto method = fps::scene::effectiveProjectAntiAliasingMethod(
                lighting, activeScene.legacyAntiAliasing());
            renderer.setAntiAliasingMethod(method == fps::scene::ProjectAntiAliasingMethod::None
                                               ? fps::renderer::AntiAliasingMethod::Off
                                               : fps::renderer::AntiAliasingMethod::Fxaa);
        };
        const auto openProjectAt = [&](const std::filesystem::path &path) {
            auto candidate = fps::editor::ProjectDocument::load(path);
            auto loaded = fps::scene::Scene::load(candidate.sceneFile());
            const auto candidateAssets = std::filesystem::canonical(candidate.assetRoot());
            auto candidateCollections =
                std::make_unique<fps::editor::ContentCollections>(candidate.root());
            candidateCollections->load();
            // Validate both roots before switching the active document/project state.
            renderer.setAssetRoot(candidateAssets);
            assetBrowser.setProjectRoot(candidateAssets);
            assets = candidateAssets;
            scenePath = candidate.sceneFile();
            scene = std::move(loaded);
            savedScene = scene;
            projectSession = std::move(candidate);
            contentCollections = std::move(candidateCollections);
            applyProjectLightingSettings(scene);
            blueprintDocument.open = false;
            selected = 0;
            history.clear();
            inspectorTransactionBefore.reset();
            sceneDirty = false;
            selectedAssetSource = 0;
            selectedAssetFolder.clear();
            selectedAsset.clear();
            status = "Opened project " + projectSession->file.filename().string();
            log.info("subsystem=editor event=project-opened file=" +
                     projectSession->file.generic_string() +
                     " scene=" + projectSession->startupScene.generic_string());
            log.flush();
        };
        const auto navigationAssetPath = [&] {
            std::filesystem::path sceneRelative = scenePath.stem();
            if (projectSession) {
                const auto relative = scenePath.lexically_relative(projectSession->root());
                if (!relative.empty() && !relative.is_absolute() && !relative.has_root_path())
                    sceneRelative = relative;
            }
            if (sceneRelative.empty())
                sceneRelative = "active-scene";
            sceneRelative.replace_extension(".fpsnav");
            return std::filesystem::path("navigation") / sceneRelative;
        };
        const auto resolvedNavigationEntities = [&] {
            auto entities = scene.worldEntities();
            for (auto &entity : entities)
                if (entity.gameObject)
                    entity =
                        fps::scene::resolveGameObjectInstance(renderer.resourceManager(), entity)
                            .entity;
            return entities;
        };
        // Authored entities with Blueprint render/collider/light/audio fields applied through the
        // per-instance cache (ADR 0049/0050). Failed instances keep no mesh so they stay
        // selectable.
        const auto cachedResolvedEntities = [&](const fps::scene::Scene &sourceScene) {
            auto entities = sourceScene.worldEntities();
            for (auto &entity : entities) {
                if (!entity.gameObject)
                    continue;
                std::error_code statError;
                const auto stamp = std::filesystem::last_write_time(
                    renderer.resourceManager().projectRoot() / entity.gameObject->blueprintResource,
                    statError);
                const auto &cached = resolvedInstanceCache.get(
                    entity,
                    statError ? std::nullopt
                              : std::optional<std::filesystem::file_time_type>(stamp),
                    [&](const fps::scene::Entity &instance) {
                        return fps::scene::resolveGameObjectInstance(renderer.resourceManager(),
                                                                     instance)
                            .entity;
                    });
                if (cached.failed) {
                    entity.mesh = false;
                    continue;
                }
                const auto &derived = cached.resolved;
                entity.mesh = derived.mesh;
                entity.meshAsset = derived.meshAsset;
                entity.textureAsset = derived.textureAsset;
                entity.materialAsset = derived.materialAsset;
                entity.tint = derived.tint;
                entity.tiling = derived.tiling;
                entity.collider = derived.collider;
                entity.light = derived.light;
                entity.audio = derived.audio;
                entity.postProcessVolume = derived.postProcessVolume;
            }
            return entities;
        };
        std::chrono::steady_clock::time_point lastNavigationSync{};
        bool autoPlayRequested = false;
        const auto syncNavigationResource = [&] {
            const auto entities = resolvedNavigationEntities();
            const auto signature = fps::navigation::NavigationSystem::sourceSignature(entities);
            assetBrowser.updateNavigationStaleness(signature);
            const auto relative = navigationAssetPath();
            const auto key = relative.generic_string();
            if (loadedNavigationPath != key) {
                loadedNavigationPath = key;
                navigationData.reset();
                navigationSystem.reset();
                navigationResourceRevision = 0;
                navigationPreview = {};
                navigationDiagnostic.clear();
            }
            std::error_code pathError;
            const bool navigationFileExists =
                std::filesystem::is_regular_file(assets / relative, pathError);
            if (pathError) {
                navigationData.reset();
                navigationSystem.reset();
                navigationResourceRevision = 0;
                navigationStale = true;
                navigationDiagnostic =
                    "Navigation asset metadata is inaccessible: " + pathError.message();
                return;
            }
            if (!navigationFileExists) {
                navigationData.reset();
                navigationSystem.reset();
                navigationResourceRevision = 0;
                navigationStale = false;
                navigationDiagnostic = "No baked navigation resource for this scene.";
                return;
            }
            const auto resource = renderer.resourceManager().loadNavigation(relative);
            if (resource) {
                if (!navigationData || resource.info.revision != navigationResourceRevision) {
                    try {
                        auto candidate =
                            std::make_unique<fps::navigation::NavigationSystem>(*resource.data);
                        navigationData = *resource.data;
                        navigationSystem = std::move(candidate);
                    } catch (const std::exception &error) {
                        const auto validation = renderer.resourceManager().reportFailure(
                            resource.info.id, "validate navigation mesh", error.what(),
                            "Repair the baked tile or use Bake Nav to rebuild it.");
                        navigationData.reset();
                        navigationSystem.reset();
                        navigationDiagnostic = validation.diagnostic.describe();
                        navigationStale = true;
                        navigationResourceRevision = resource.info.revision;
                        return;
                    }
                    navigationResourceRevision = resource.info.revision;
                }
                navigationStale = fps::navigation::isStale(*navigationData, entities);
                navigationDiagnostic =
                    navigationStale ? "Navigation data is stale; rebake after scene or agent "
                                      "settings change."
                                    : "Navigation data is current.";
            } else {
                navigationData.reset();
                navigationSystem.reset();
                navigationResourceRevision = 0;
                navigationPreview = {};
                navigationStale = true;
                navigationDiagnostic = resource.info.state == fps::resources::ResourceState::Missing
                                           ? "No baked navigation resource for this scene."
                                           : resource.info.diagnostic.describe();
            }
        };
        const auto bakeNavigation = [&] {
            try {
                const auto entities = resolvedNavigationEntities();
                auto data = fps::navigation::NavigationSystem::bake(entities);
                const auto relative = navigationAssetPath();
                fps::resources::saveNavigationData(assets / relative, data);
                const auto resource = renderer.resourceManager().reloadNavigation(relative);
                if (!resource)
                    throw std::runtime_error(resource.info.diagnostic.describe());
                std::unique_ptr<fps::navigation::NavigationSystem> candidate;
                try {
                    candidate = std::make_unique<fps::navigation::NavigationSystem>(*resource.data);
                } catch (const std::exception &error) {
                    (void)renderer.resourceManager().reportFailure(
                        resource.info.id, "validate baked navigation mesh", error.what(),
                        "Use Bake Nav to rebuild this resource.");
                    throw;
                }
                navigationData = *resource.data;
                navigationSystem = std::move(candidate);
                navigationResourceRevision = resource.info.revision;
                loadedNavigationPath = relative.generic_string();
                navigationStale = false;
                navigationPreview = {};
                showNavigation = true;
                navigationDiagnostic = "Baked " + relative.generic_string();
                assetBrowser.refresh();
                assetBrowser.updateNavigationStaleness(
                    fps::navigation::NavigationSystem::sourceSignature(entities));
                status = navigationDiagnostic;
                log.info("subsystem=navigation event=baked path=" + relative.generic_string() +
                         " tile-bytes=" + std::to_string(navigationData->tileData.size()));
                log.flush();
            } catch (const std::exception &error) {
                navigationDiagnostic = std::string("Navigation bake failed: ") + error.what();
                navigationPreview = {};
                status = navigationDiagnostic;
                log.error("subsystem=navigation event=bake-failed detail=" +
                          std::string(error.what()));
                log.flush();
            }
        };
        const auto previewNavigationRoute = [&] {
            try {
                syncNavigationResource();
            } catch (const std::exception &error) {
                navigationPreview = {};
                navigationDiagnostic = std::string("Navigation query unavailable: ") + error.what();
                status = navigationDiagnostic;
                return;
            }
            if (!navigationSystem || navigationStale) {
                status = navigationDiagnostic;
                return;
            }
            navigationPreview = navigationSystem->findPath({-5, 0, -4}, {5, 0, -4});
            status = navigationPreview
                         ? "Navigation route preview ready"
                         : std::string("Navigation route ") +
                               fps::navigation::queryStatusName(navigationPreview.status) + ": " +
                               navigationPreview.diagnostic;
            log.info(std::string("subsystem=navigation event=path-preview status=") +
                     fps::navigation::queryStatusName(navigationPreview.status) +
                     " points=" + std::to_string(navigationPreview.points.size()) +
                     (navigationPreview.diagnostic.empty()
                          ? std::string{}
                          : " detail=" + navigationPreview.diagnostic));
            log.flush();
        };
        const auto createProjectAt = [&](const std::filesystem::path &path) {
            const auto created = fps::editor::ProjectDocument::create(path);
            openProjectAt(created.file);
        };
        const auto saveSceneAs = [&](const std::filesystem::path &path) {
            const auto absolute = std::filesystem::absolute(path).lexically_normal();
            if (absolute.extension() != ".fps")
                throw std::runtime_error("scene file must use the .fps extension");
            if (projectSession) {
                projectRelativeScene(absolute);
            }
            scene.save(absolute);
            if (projectSession) {
                auto candidate = *projectSession;
                candidate.startupScene = absolute.lexically_relative(candidate.root());
                candidate.save();
                projectSession = std::move(candidate);
            }
            scenePath = absolute;
            savedScene = scene;
            sceneDirty = false;
            status = "Saved " + scenePath.filename().string();
            log.info("subsystem=editor event=scene-saved-as file=" + scenePath.generic_string());
            log.flush();
        };
        const auto openBlueprintAt = [&](const std::filesystem::path &relativePath) {
            auto value =
                fps::scene::loadGameObjectBlueprint(renderer.resourceManager(), relativePath);
            blueprintDocument.load(std::move(value), relativePath);
            history.clear();
            status = "Opened Blueprint " + relativePath.generic_string();
            log.info("subsystem=editor event=blueprint-opened path=" +
                     relativePath.generic_string());
            log.flush();
        };
        const auto saveBlueprint = [&] {
            try {
                blueprintDocument.save(renderer.resourceManager());
                resolvedInstanceCache.invalidate(); // instances pick up the edit immediately
                assetBrowser.refresh();
                status = "Saved Blueprint " + blueprintDocument.relativePath.generic_string();
                log.info("subsystem=editor event=blueprint-saved path=" +
                         blueprintDocument.relativePath.generic_string());
                log.flush();
            } catch (const std::exception &error) {
                status = std::string("Blueprint save failed: ") + error.what();
            }
        };
        const auto createBlueprintAt = [&](const std::filesystem::path &path) {
            const auto absolute = std::filesystem::absolute(path).lexically_normal();
            const auto root = std::filesystem::canonical(assets);
            const auto match =
                std::mismatch(root.begin(), root.end(), absolute.begin(), absolute.end());
            if (match.first != root.end() || absolute.extension() != ".fpsobj")
                throw std::runtime_error(
                    "new Blueprint must be saved as .fpsobj under the project asset root");
            if (std::filesystem::exists(absolute))
                throw std::runtime_error(
                    "Blueprint already exists; select it in Content to open it");
            auto relative = absolute.lexically_relative(root);
            auto name = absolute.stem().string();
            if (name.empty())
                name = "Game Object";
            blueprintDocument.create(relative, std::move(name));
            history.clear();
            saveBlueprint();
            if (blueprintDocument.dirty())
                throw std::runtime_error(status);
        };
        const auto requestOpenBlueprint = [&](const std::filesystem::path &path) {
            if (blueprintDocument.open && blueprintDocument.dirty()) {
                pendingBlueprintPath = path;
                pendingBlueprintCreate = false;
                pendingBlueprintClose = false;
                openBlueprintPrompt = true;
            } else {
                try {
                    openBlueprintAt(path);
                } catch (const std::exception &error) {
                    status = std::string("Blueprint open failed: ") + error.what();
                }
            }
        };
        // Details "Edit Blueprint": opens the instance's Blueprint (asking to save another
        // dirty one first) and focuses the given component type.
        const auto editBlueprint = [&](const std::filesystem::path &path,
                                       std::optional<std::size_t> component) {
            blueprintFocusComponent = component;
            blueprintFocusPath = path;
            if (blueprintDocument.open && blueprintDocument.relativePath == path)
                return;
            requestOpenBlueprint(path);
        };
        // Window <-> Split. The choice becomes the default for the next Blueprint opened.
        const auto setBlueprintHostMode = [&](fps::editor::BlueprintHostMode mode) {
            blueprintHost.mode = mode;
            blueprintWindowPlaced = false;
            blueprintHostFocusRequested = blueprintDocument.open;
            saveBlueprintHost(blueprintHostPath, blueprintHost);
            savedBlueprintHost = blueprintHost;
            status = std::string("Blueprint editor: ") + fps::editor::blueprintHostModeLabel(mode);
            log.info(std::string("subsystem=editor event=blueprint-host mode=") +
                     fps::editor::blueprintHostModeToken(mode));
        };
        const auto closeBlueprint = [&] {
            if (!blueprintDocument.open)
                return;
            if (blueprintDocument.dirty()) {
                pendingBlueprintPath.clear();
                pendingBlueprintCreate = false;
                pendingBlueprintClose = true;
                openBlueprintPrompt = true;
            } else {
                blueprintDocument.open = false;
                history.clear();
            }
        };
        // Opened on the first frame, after the project (and its asset root) is active.
        std::optional<std::filesystem::path> testBlueprint;
        if (const char *blueprintOverride = SDL_getenv("FPS_ENGINE_TEST_BLUEPRINT"))
            testBlueprint = blueprintOverride;
        const auto showFileDialog = [&](FileDialogPurpose purpose, bool saveDialog) {
            static const SDL_DialogFileFilter projectFilter{"FPS Engine Project", "fpsproj"};
            static const SDL_DialogFileFilter sceneFilter{"FPS Engine Scene", "fps"};
            static const SDL_DialogFileFilter blueprintFilter{"Game Object Blueprint", "fpsobj"};
            const auto *filter = (purpose == FileDialogPurpose::OpenProject ||
                                  purpose == FileDialogPurpose::CreateProject)
                                     ? &projectFilter
                                 : purpose == FileDialogPurpose::CreateBlueprint ? &blueprintFilter
                                                                                 : &sceneFilter;
            {
                std::lock_guard lock(fileDialog.mutex);
                fileDialog.purpose = purpose;
                fileDialog.selected.reset();
                fileDialog.error.clear();
                fileDialog.completed = false;
            }
            const auto location = purpose == FileDialogPurpose::CreateBlueprint
                                      ? assets.string()
                                      : scenePath.parent_path().string();
            if (saveDialog)
                SDL_ShowSaveFileDialog(fileDialogCallback, &fileDialog, native, filter, 1,
                                       location.c_str());
            else
                SDL_ShowOpenFileDialog(fileDialogCallback, &fileDialog, native, filter, 1,
                                       location.c_str(), false);
            const char *name = purpose == FileDialogPurpose::OpenProject       ? "open-project"
                               : purpose == FileDialogPurpose::OpenScene       ? "open-scene"
                               : purpose == FileDialogPurpose::SaveSceneAs     ? "save-scene-as"
                               : purpose == FileDialogPurpose::CreateBlueprint ? "create-blueprint"
                                                                               : "create-project";
            log.info(std::string("subsystem=editor event=file-dialog-requested purpose=") + name);
            log.flush();
        };
        if (const char *projectOverride = SDL_getenv("FPS_ENGINE_TEST_PROJECT")) {
            openProjectAt(projectOverride);
        } else if (!SDL_getenv("FPS_ENGINE_TEST_SCENE")) {
            // Like UE opening its template map: start in the bundled starter level when the
            // build ships it next to the executable. Test sessions keep their scratch scene.
            if (const char *base = SDL_GetBasePath()) {
                const auto starter =
                    std::filesystem::path(base) / "starter-project" / "starter.fpsproj";
                std::error_code missing;
                if (std::filesystem::is_regular_file(starter, missing))
                    openProjectAt(starter.string());
            }
        }
        const auto toggleAssetBrowser = [&] {
            if (layoutSettings.dockExpanded && layoutSettings.bottomTab == 0) {
                layoutSettings.dockExpanded = false;
                assetValidationBatch.reset();
            } else {
                const bool wasContent = layoutSettings.bottomTab == 0;
                layoutSettings.bottomTab = 0;
                layoutSettings.dockExpanded = true;
                if (!wasContent)
                    assetBrowser.refresh();
            }
            log.info(std::string("subsystem=editor event=content-drawer state=") +
                     (layoutSettings.dockExpanded ? "open" : "closed"));
            log.flush();
            if (layoutSettings.dockExpanded && layoutSettings.bottomTab == 0) {
                log.info("subsystem=editor event=assets-refreshed count=" +
                         std::to_string(assetBrowser.entries().size()));
                log.flush();
            }
            saveEditorLayout(layoutPath, layoutSettings);
        };
        std::array<bool, SDL_SCANCODE_COUNT> previousKeys{};
        std::uint64_t lastTick = SDL_GetPerformanceCounter();
        bool running = true;
        std::vector<fps::renderer::UiVertex> uiVertices;
        std::vector<std::uint32_t> uiIndices;
        // FPS_ENGINE_PROFILE=1 logs the average CPU split of the frame every two seconds:
        // input/sim prologue, editor UI build, Play tick + scene sync, and renderer submit.
        const bool profileFrames = SDL_getenv("FPS_ENGINE_PROFILE") != nullptr;
        const bool profileOrbit = SDL_getenv("FPS_ENGINE_PROFILE_ORBIT") != nullptr;
        float orbitSpeed = .5f;
        if (const char *speed = SDL_getenv("FPS_ENGINE_PROFILE_ORBIT"))
            if (const float parsed = static_cast<float>(std::atof(speed)); parsed > 1.0f)
                orbitSpeed = parsed;
        float orbitAngle = 0;
        std::array<double, 4> profileTotals{};
        double profileLightingMs = 0; // renderer light gather/cluster/upload CPU time (ADR 0051)
        double profileShadowMs = 0;   // CPU time recording local light shadow passes
        double profileShadowDraws = 0;
        std::array<double, 3> profileGpuMs{}; // GPU shadow, scene and present pass times
        std::uint64_t profileFramesCounted = 0;
        std::uint64_t profileWindowStart = SDL_GetPerformanceCounter();
        std::uint64_t profileMark = 0;
        const auto profileLap = [&](std::size_t section) {
            if (!profileFrames)
                return;
            const auto mark = SDL_GetPerformanceCounter();
            profileTotals[section] += static_cast<double>(mark - profileMark) * 1000.0 /
                                      static_cast<double>(SDL_GetPerformanceFrequency());
            profileMark = mark;
        };
        // FPS_ENGINE_TEST_EXIT_SECONDS=<n> closes the editor after n seconds (automated sessions).
        const double testExitSeconds = SDL_getenv("FPS_ENGINE_TEST_EXIT_SECONDS")
                                           ? std::atof(SDL_getenv("FPS_ENGINE_TEST_EXIT_SECONDS"))
                                           : 0;
        const auto testExitStart = std::chrono::steady_clock::now();
        while (running) {
            if (testExitSeconds > 0 &&
                std::chrono::duration<double>(std::chrono::steady_clock::now() - testExitStart)
                        .count() >= testExitSeconds)
                break;
            const std::uint64_t now = SDL_GetPerformanceCounter();
            profileMark = now;
            const auto frequency = static_cast<double>(SDL_GetPerformanceFrequency());
            io.DeltaTime =
                std::max(static_cast<float>(static_cast<double>(now - lastTick) / frequency),
                         1.0f / 1000.0f);
            lastTick = now;
            int windowWidth = 0;
            int windowHeight = 0;
            SDL_GetWindowSize(native, &windowWidth, &windowHeight);
            io.DisplaySize = {static_cast<float>(windowWidth), static_cast<float>(windowHeight)};
            // `wantTextInput` was set from the previous frame's state, before NewFrame recomputes
            // it.
            window.beginFrame();
            inputManager.beginFrame();
            float wheel = 0;
            while (const auto event = window.pollEvent()) {
                if (event->window != fps::platform::mainWindowId) {
                    // Secondary OS windows (asset editors): ImGui viewport requests and wheel.
                    viewportBackend.handleEvent(*event);
                    if (event->type == fps::platform::WindowEventType::MouseWheel)
                        io.AddMouseWheelEvent(event->wheelX, event->wheelY);
                    continue;
                }
                if (event->type == fps::platform::WindowEventType::Quit) {
                    if (!sceneDirty && !blueprintDocument.dirty()) {
                        running = false;
                    } else if (!sceneDirty && blueprintDocument.dirty()) {
                        pendingDocumentAction = PendingDocumentAction::Exit;
                        pendingBlueprintClose = true;
                        openBlueprintPrompt = true;
                    } else {
                        pendingDocumentAction = PendingDocumentAction::Exit;
                        openDocumentPrompt = true;
                        log.info("subsystem=editor event=unsaved-prompt action=exit");
                        log.flush();
                    }
                } else if (event->type == fps::platform::WindowEventType::Resized) {
                    renderer.requestResize();
                } else if (event->type == fps::platform::WindowEventType::MouseWheel) {
                    wheel += event->wheelY;
                    io.AddMouseWheelEvent(event->wheelX, event->wheelY);
                }
            }
            {
                std::optional<std::filesystem::path> selectedFile;
                FileDialogPurpose purpose = FileDialogPurpose::None;
                std::string dialogError;
                {
                    std::lock_guard lock(fileDialog.mutex);
                    if (fileDialog.completed) {
                        selectedFile = std::move(fileDialog.selected);
                        purpose = fileDialog.purpose;
                        dialogError = std::move(fileDialog.error);
                        fileDialog.completed = false;
                        fileDialog.purpose = FileDialogPurpose::None;
                    }
                }
                if (!dialogError.empty()) {
                    status = "File dialog failed: " + dialogError;
                } else if (selectedFile) {
                    try {
                        if (purpose == FileDialogPurpose::SaveSceneAs) {
                            saveSceneAs(*selectedFile);
                        } else if (purpose == FileDialogPurpose::CreateProject) {
                            pendingDocumentPath = *selectedFile;
                            pendingDocumentAction = PendingDocumentAction::CreateProject;
                            if (blueprintDocument.open && blueprintDocument.dirty()) {
                                pendingBlueprintPath.clear();
                                pendingBlueprintCreate = false;
                                pendingBlueprintClose = true;
                                openBlueprintPrompt = true;
                            } else if (sceneDirty) {
                                openDocumentPrompt = true;
                                log.info(
                                    "subsystem=editor event=unsaved-prompt action=create-project");
                                log.flush();
                            } else {
                                createProjectAt(pendingDocumentPath);
                            }
                        } else if (purpose == FileDialogPurpose::CreateBlueprint) {
                            if (blueprintDocument.open && blueprintDocument.dirty()) {
                                pendingBlueprintPath = *selectedFile;
                                pendingBlueprintCreate = true;
                                pendingBlueprintClose = false;
                                openBlueprintPrompt = true;
                            } else {
                                createBlueprintAt(*selectedFile);
                            }
                        } else if (purpose == FileDialogPurpose::OpenScene ||
                                   purpose == FileDialogPurpose::OpenProject) {
                            pendingDocumentPath = *selectedFile;
                            pendingDocumentAction = purpose == FileDialogPurpose::OpenProject
                                                        ? PendingDocumentAction::OpenProject
                                                        : PendingDocumentAction::OpenScene;
                            if (purpose == FileDialogPurpose::OpenProject &&
                                blueprintDocument.open && blueprintDocument.dirty()) {
                                pendingBlueprintPath.clear();
                                pendingBlueprintCreate = false;
                                pendingBlueprintClose = true;
                                openBlueprintPrompt = true;
                            } else if (sceneDirty) {
                                openDocumentPrompt = true;
                                log.info("subsystem=editor event=unsaved-prompt action=" +
                                         std::string(purpose == FileDialogPurpose::OpenProject
                                                         ? "open-project"
                                                         : "open-scene"));
                                log.flush();
                            } else if (purpose == FileDialogPurpose::OpenProject) {
                                openProjectAt(pendingDocumentPath);
                            } else {
                                openSceneAt(pendingDocumentPath);
                            }
                        }
                    } catch (const std::exception &error) {
                        status = std::string("Document operation failed: ") + error.what();
                        pendingDocumentAction = PendingDocumentAction::None;
                        pendingDocumentPath.clear();
                        openDocumentPrompt = false;
                    }
                } else if (purpose != FileDialogPurpose::None) {
                    const char *name = purpose == FileDialogPurpose::OpenProject   ? "open-project"
                                       : purpose == FileDialogPurpose::OpenScene   ? "open-scene"
                                       : purpose == FileDialogPurpose::SaveSceneAs ? "save-scene-as"
                                       : purpose == FileDialogPurpose::CreateBlueprint
                                           ? "create-blueprint"
                                           : "create-project";
                    status = "File dialog canceled";
                    log.info(std::string("subsystem=editor event=file-dialog-canceled purpose=") +
                             name);
                    log.flush();
                }
            }
            // The pointer is polled in desktop space after the event pump (ADR 0060) so a drag
            // that leaves one window keeps working and a secondary window gets its own hover.
            assetWindowsHost.beginFrame();
            viewportBackend.beginFrame(io);
            if (pendingPointerWarp.x != 0 || pendingPointerWarp.y != 0) {
                // Our own warp is not hand motion: shift last frame's position so MouseDelta
                // (which drives DragFloat) only reflects what the user actually moved.
                if (ImGui::IsMousePosValid(&io.MousePosPrev)) {
                    io.MousePosPrev.x += pendingPointerWarp.x;
                    io.MousePosPrev.y += pendingPointerWarp.y;
                }
                io.MouseClickedPos[ImGuiMouseButton_Left].x += pendingPointerWarp.x;
                io.MouseClickedPos[ImGuiMouseButton_Left].y += pendingPointerWarp.y;
                pendingPointerWarp = {0, 0};
            }
            // Simulation-facing step. A hitch (Play start loading the character, a window drag)
            // must not hand Player a step beyond its 0.25 s fixed-step contract; like the
            // sandbox's clamped frame time, long frames are capped and the excess dropped.
            const float deltaSeconds = std::clamp(io.DeltaTime, 0.f, .1f);
            audio.update(deltaSeconds);
            std::erase_if(emitterPlayback, [&](const auto &entry) {
                const auto state = audio.state(entry.second);
                return state == fps::audio::PlaybackState::Completed ||
                       state == fps::audio::PlaybackState::Stopped ||
                       state == fps::audio::PlaybackState::Invalid;
            });
            std::erase_if(oneShotPlayback, [&](const auto handle) {
                const auto state = audio.state(handle);
                return state == fps::audio::PlaybackState::Completed ||
                       state == fps::audio::PlaybackState::Stopped ||
                       state == fps::audio::PlaybackState::Invalid;
            });
            try {
                // Staleness re-resolves every Blueprint instance and hashes the level (~8 ms on
                // the starter level), so it refreshes twice a second instead of every frame.
                // Bake, load and preview paths still call syncNavigationResource directly.
                const auto navigationClock = std::chrono::steady_clock::now();
                if (navigationClock - lastNavigationSync >= std::chrono::milliseconds(500)) {
                    lastNavigationSync = navigationClock;
                    syncNavigationResource();
                }
            } catch (const std::exception &error) {
                navigationDiagnostic = std::string("Navigation resource error: ") + error.what();
                navigationStale = true;
            }
            const auto *drawerKeys = SDL_GetKeyboardState(nullptr);
            // Keyboard focus belongs to exactly one of our windows (main or an asset editor).
            // Editor-wide shortcuts work from any of them; level shortcuts need the main window.
            const bool appFocused = window.focusedWindow().has_value();
            fps::editor::ui::dragFieldInput().alt =
                appFocused && (drawerKeys[SDL_SCANCODE_LALT] || drawerKeys[SDL_SCANCODE_RALT]);
            if (!playing && window.input().focused() && !io.WantTextInput &&
                viewportDrag.axis < 0 && navigation == 0 &&
                (drawerKeys[SDL_SCANCODE_LCTRL] || drawerKeys[SDL_SCANCODE_RCTRL]) &&
                drawerKeys[SDL_SCANCODE_SPACE] && !previousKeys[SDL_SCANCODE_SPACE]) {
                toggleAssetBrowser();
            }
            auto layout = fps::editor::EditorLayout::calculate(io.DisplaySize.x, io.DisplaySize.y,
                                                               layoutSettings);
            // Split mode docks the Blueprint editor beside the level viewport: the level viewport
            // and its toolbar shrink, so rendering, picking and gizmos follow automatically.
            const auto centralViewport = layout.viewport;
            const auto blueprintSplitLayout =
                blueprintDocument.open &&
                        blueprintHost.mode == fps::editor::BlueprintHostMode::Split
                    ? fps::editor::splitBlueprintCentral(layout.viewportToolbar, layout.viewport,
                                                         blueprintHost.splitRatio)
                    : fps::editor::BlueprintSplitLayout{};
            if (blueprintSplitLayout.active) {
                layout.viewportToolbar = blueprintSplitLayout.levelToolbar;
                layout.viewport = blueprintSplitLayout.levelViewport;
            }
            const float viewportLeft = layout.viewport.x;
            const float viewportTop = layout.viewport.y;
            const float viewportWidth = layout.viewport.width;
            const float viewportHeight = layout.viewport.height;
            // FPS_ENGINE_PROFILE_ORBIT=<radians per second> (1 = default speed 0.5) flies the
            // viewport camera in a 14 m circle around the level so profiling measures a moving
            // camera: the shadow cascades re-fit as it leaves them.
            if (profileOrbit && !playing) {
                orbitAngle += io.DeltaTime * orbitSpeed;
                camera.position = {std::cos(orbitAngle) * 14.f, 3.f, std::sin(orbitAngle) * 14.f};
                const fps::core::Vec3 toCentre{-camera.position.x, 1.f - camera.position.y,
                                               -camera.position.z};
                const float horizontal =
                    std::sqrt(toCentre.x * toCentre.x + toCentre.z * toCentre.z);
                camera.yaw = std::atan2(-toCentre.x, -toCentre.z);
                camera.pitch = std::atan2(toCentre.y, horizontal);
            }
            // Field of view (ADR 0053): the viewport camera follows the horizontal FOV setting.
            if (viewportWidth > 0 && viewportHeight > 0)
                camera.verticalFov = fps::renderer::verticalFovFromHorizontal(
                    videoSettings.fieldOfView, viewportWidth / viewportHeight);
            if (navSnap.active && (viewThroughStart || playing))
                navSnap.active = false;
            if (navSnap.active) {
                fps::editor::nav::stepSnap(camera, navSnap, io.DeltaTime);
                fps::editor::nav::rememberGizmoView(navPivot, camera);
            }
            if (viewThroughStart && playing) {
                camera = editorCameraBackup;
                viewThroughStart = false;
            }
            if (viewThroughStart) {
                // Lock the viewport camera to the lowest-id Player Start, at eye height.
                const fps::scene::Entity *start = nullptr;
                for (const auto &candidate : scene.entities())
                    if (candidate.playerStart && (!start || candidate.id < start->id))
                        start = &candidate;
                if (!start) {
                    camera = editorCameraBackup;
                    viewThroughStart = false;
                } else {
                    const auto transform = scene.worldTransform(start->id);
                    camera.orthographic = false;
                    camera.position = {transform.position.x, transform.position.y + 1.6f,
                                       transform.position.z};
                    camera.yaw = transform.rotation.y;
                    camera.pitch = 0;
                }
            }
            const bool mouseCaptured = window.mouseCaptured();
            // Pointer input goes to the hovered pane only; the floating Blueprint window sits
            // above the level viewport and takes the pointer while hovered.
            const auto pointerPane =
                fps::editor::routeEditorPointer(blueprintDocument.open, layout.viewport,
                                                blueprintHostRect, io.MousePos.x, io.MousePos.y);
            // ImGui's hover state from the last frame decides whether an editor window (panel,
            // popup, floating editor) owns the pointer; the drop-target overlay is not UI.
            const ImGuiContext &uiContext = *ImGui::GetCurrentContext();
            const ImGuiWindow *hoveredUi =
                uiContext.HoveredWindow ? uiContext.HoveredWindow->RootWindow : nullptr;
            const auto isViewportOverlay = [](const ImGuiWindow *uiWindow) {
                return uiWindow && std::strcmp(uiWindow->Name, "Viewport model drop target") == 0;
            };
            const bool uiItemActive = uiContext.ActiveId != 0 && uiContext.ActiveIdWindow &&
                                      !isViewportOverlay(uiContext.ActiveIdWindow->RootWindow);
            const fps::editor::PointerContext pointerContext{
                viewportBackend.hoveredWindow() == fps::platform::mainWindowId,
                hoveredUi && !isViewportOverlay(hoveredUi), uiItemActive};
            const bool pointerOverViewport =
                fps::editor::viewportTakesPointer(pointerPane, pointerContext);
            const bool pointerOverBlueprint =
                pointerPane == fps::editor::EditorPointerPane::Blueprint;
            const bool gameHasInput = playing && !paused && (mouseCaptured || pointerOverViewport);
            const auto stopPlaying = [&] {
                log.info("subsystem=editor event=play-stopped");
                audio.stopAll();
                emitterPlayback.clear();
                oneShotPlayback.clear();
                for (const auto &actor : animatedActors)
                    renderer.setAnimatedMesh(actor.id, actor.mesh, {});
                animatedActors.clear();
                animationSystem = fps::animation::AnimationSystem{};
                runtimeScene = fps::scene::Scene{};
                playCamera.reset();
                player.reset();
                if (playController)
                    playController->unpossess();
                playScriptContext.reset();
                playGameMode.reset();
                playGameModeAssetPath.clear();
                playController.reset();
                playPawnId = 0;
                playRespawnsUsed = 0;
                playDefeatedSeconds = 0;
                playDefeated = false;
                playMatchFlow.reset();
                playPresenter.clearFeed();
                matchEventQueue.clear();
                playGameState = {};
                playPawnCamera = {};
                playPawnCharacter = {};
                playPawnCharacterAsset = {};
                playCameraManager.reset();
                if (playCharacter) {
                    renderer.setAnimatedMesh(fps::gameplay::characterBodyId,
                                             "third-party/quaternius-ual/mannequin.glb", {});
                    playCharacter.reset();
                }
                characterEntities.clear();
                bot.reset();
                playBotWeapons.setRig(std::nullopt, 0);
                graphRuntime.stop();
                runtimeNavigation.reset();
                botEntityId = 0;
                if (gameUi) {
                    gameUi->end();
                    gameUi.reset();
                }
                window.setMouseCaptured(false);
                window.setCursorVisible(true);
                playing = false;
                paused = false;
                status = "Stopped; authored scene restored";
            };
            const auto finishInspectorTransaction = [&] {
                if (inspectorTransactionBefore) {
                    history.recordScene(*inspectorTransactionBefore);
                    inspectorTransactionBefore.reset();
                    sceneDirty = !scene.sameContent(savedScene);
                    log.info("subsystem=editor event=inspector-edit-committed entity=" +
                             std::to_string(selected) +
                             " dirty=" + std::string(sceneDirty ? "true" : "false"));
                    log.flush();
                }
            };
            const auto syncSelection = [&] {
                selection.adopt(selected);
                selection.prune([&](std::uint64_t id) { return scene.find(id) != nullptr; });
                selected = selection.primary();
            };
            const auto selectAll = [&](const std::vector<std::uint64_t> &ids) {
                selection.clear();
                for (const auto id : ids)
                    selection.add(id);
                selected = selection.primary();
            };
            // Deletes every selected actor as one undo entry (children of a deleted actor are
            // kept at their world poses, as for a single delete).
            const auto deleteSelection = [&] {
                syncSelection();
                if (selection.empty())
                    return;
                finishInspectorTransaction();
                history.recordScene(scene);
                const auto count = selection.size();
                for (const auto id : selection.ids())
                    scene.destroy(id);
                selection.clear();
                selected = 0;
                sceneDirty = true;
                status = count == 1 ? "Deleted selected actor"
                                    : "Deleted " + std::to_string(count) + " actors";
            };
            const auto finishBlueprintTransaction = [&] {
                if (blueprintTransactionBefore) {
                    history.recordBlueprint(*blueprintTransactionBefore);
                    blueprintTransactionBefore.reset();
                    log.info("subsystem=editor event=blueprint-edit-committed path=" +
                             blueprintDocument.relativePath.generic_string() +
                             " dirty=" + std::string(blueprintDocument.dirty() ? "true" : "false"));
                    log.flush();
                }
            };
            const auto saveScene = [&] {
                try {
                    scene.save(scenePath);
                    savedScene = scene;
                    sceneDirty = false;
                    status = "Saved " + scenePath.filename().string();
                    log.info("subsystem=editor event=scene-saved actors=" +
                             std::to_string(scene.entities().size()));
                    log.flush();
                } catch (const std::exception &error) {
                    status = std::string("Save failed: ") + error.what();
                }
            };
            const auto reloadScene = [&] {
                if (sceneDirty) {
                    pendingDocumentAction = PendingDocumentAction::Load;
                    openDocumentPrompt = true;
                    log.info("subsystem=editor event=unsaved-prompt action=load");
                    log.flush();
                } else {
                    try {
                        openSceneAt(scenePath);
                    } catch (const std::exception &error) {
                        status = std::string("Load failed: ") + error.what();
                    }
                }
            };
            const auto addActor = [&] {
                finishInspectorTransaction();
                history.recordScene(scene);
                selected =
                    scene.create("box", {{0, 1, 0}, {1, 1, 1}}, true, {.8f, .8f, .8f, 1}, 1, 0);
                sceneDirty = true;
                status = "Added actor #" + std::to_string(selected);
                log.info("subsystem=editor event=actor-created id=" + std::to_string(selected));
                log.flush();
            };
            // Create > Shape (ADR 0040): built-in mesh plus matching static collider at the
            // same spawn point Add Actor uses.
            const auto addShape = [&](fps::scene::BuiltinShape shape) {
                finishInspectorTransaction();
                history.recordScene(scene);
                selected = fps::editor::createShapeActor(scene, shape, {0, 1, 0});
                sceneDirty = true;
                status = "Added " + std::string(fps::scene::builtinShapeName(shape)) + " #" +
                         std::to_string(selected);
                log.info("subsystem=editor event=shape-created shape=" +
                         std::string(fps::scene::builtinShapeName(shape)) +
                         " id=" + std::to_string(selected));
                log.flush();
            };
            // Create > Light / Audio (ADR 0050): mesh-less actors shown by viewport icons.
            const auto addLight = [&](fps::scene::LightType type) {
                finishInspectorTransaction();
                history.recordScene(scene);
                selected = fps::editor::createLightActor(scene, type,
                                                         type == fps::scene::LightType::Directional
                                                             ? fps::core::Vec3{0, 6, 0}
                                                             : fps::core::Vec3{0, 2.5f, 0});
                selection.selectOnly(selected);
                sceneDirty = true;
                status = "Added " + std::string(fps::editor::lightActorName(type)) + " #" +
                         std::to_string(selected);
                log.info("subsystem=editor event=light-created type=" +
                         std::to_string(static_cast<int>(type)) +
                         " id=" + std::to_string(selected));
                log.flush();
            };
            const auto addSoundEmitter = [&] {
                finishInspectorTransaction();
                history.recordScene(scene);
                selected = fps::editor::createSoundEmitterActor(scene, {0, 1.5f, 0});
                selection.selectOnly(selected);
                sceneDirty = true;
                status = "Added SoundEmitter #" + std::to_string(selected) +
                         " (pick a Sound in Details)";
                log.info("subsystem=editor event=sound-emitter-created id=" +
                         std::to_string(selected));
                log.flush();
            };
            const auto addPostProcessVolume = [&] {
                finishInspectorTransaction();
                history.recordScene(scene);
                selected = fps::editor::createPostProcessVolumeActor(scene, {0, 2, 0});
                selection.selectOnly(selected);
                sceneDirty = true;
                status = "Added Post Process Volume #" + std::to_string(selected);
                log.info("subsystem=editor event=post-process-volume-created id=" +
                         std::to_string(selected));
                log.flush();
            };
            const auto addPlayerStart = [&] {
                finishInspectorTransaction();
                history.recordScene(scene);
                selected = scene.create("PlayerStart", {{0, 0, 3}, {1, 1, 1}}, false, {1, 1, 1, 1},
                                        1, 0, fps::scene::disabledCollider());
                scene.find(selected)->playerStart = true;
                selection.selectOnly(selected);
                sceneDirty = true;
                status = "Added PlayerStart #" + std::to_string(selected);
                log.info("subsystem=editor event=player-start-created id=" +
                         std::to_string(selected));
                log.flush();
            };
            // ADR 0051 lighting warnings: ambiguous directional/sky setups and shadow-budget
            // fallbacks. Output Log lines are added when the set changes; Build > Map Check lists
            // them all on demand.
            const auto collectLightingWarnings = [&](std::span<const fps::scene::Entity> entities) {
                auto messages = fps::scene::lightingDiagnostics(entities);
                std::vector<std::pair<int, unsigned>> unboundPriorities;
                for (const auto &entity : entities)
                    if (entity.postProcessVolume && entity.postProcessVolume->enabled &&
                        entity.postProcessVolume->mode ==
                            fps::scene::PostProcessVolumeMode::Unbound) {
                        auto found = std::find_if(unboundPriorities.begin(),
                                                  unboundPriorities.end(), [&](const auto &entry) {
                                                      return entry.first ==
                                                             entity.postProcessVolume->priority;
                                                  });
                        if (found == unboundPriorities.end())
                            unboundPriorities.emplace_back(entity.postProcessVolume->priority, 1);
                        else
                            ++found->second;
                    }
                for (const auto &[priority, count] : unboundPriorities)
                    if (count > 1)
                        messages.push_back(std::to_string(count) +
                                           " enabled Unbound Post Process Volumes share priority " +
                                           std::to_string(priority) +
                                           "; their stable actor-id order decides the blend.");
                const auto stats = renderer.statistics();
                if (stats.shadowFallbacks > 0) {
                    const auto budget = renderer.shadowSettings();
                    messages.push_back(
                        std::to_string(stats.shadowFallbacks) +
                        " shadow-casting local light(s) lit without shadows: budget is " +
                        std::to_string(budget.maxShadowedLights) + " lights / " +
                        std::to_string(budget.layers) +
                        " layers (Project Settings > Lighting; a Point light needs 6 layers)");
                }
                return messages;
            };
            const auto appendOutput = [&](const std::string &line) {
                outputLines.push_back(line);
                while (outputLines.size() > 100)
                    outputLines.pop_front();
            };
            const auto reportLightingWarnings = [&](std::span<const fps::scene::Entity> entities) {
                auto messages = collectLightingWarnings(entities);
                if (messages == lastLightingWarnings)
                    return;
                for (const auto &message : messages)
                    if (std::find(lastLightingWarnings.begin(), lastLightingWarnings.end(),
                                  message) == lastLightingWarnings.end()) {
                        appendOutput("Warning: " + message);
                        log.info("subsystem=editor event=lighting-warning detail=" +
                                 std::string(message));
                        log.flush();
                    }
                if (messages.empty())
                    appendOutput("Lighting warnings cleared");
                lastLightingWarnings = std::move(messages);
            };
            const auto runMapCheck = [&] {
                const auto entities = cachedResolvedEntities(scene);
                const auto messages = collectLightingWarnings(entities);
                appendOutput("Map Check: " + std::to_string(messages.size()) +
                             (messages.size() == 1 ? " warning" : " warnings"));
                for (const auto &message : messages) {
                    appendOutput("Warning: " + message);
                    log.info("subsystem=editor event=map-check-warning detail=" + message);
                }
                log.info("subsystem=editor event=map-check warnings=" +
                         std::to_string(messages.size()));
                log.flush();
                status = messages.empty() ? "Map Check: no problems found"
                                          : "Map Check: " + messages.front();
                layoutSettings.bottomTab = 1; // Output Log
                layoutSettings.dockExpanded = true;
                saveEditorLayout(layoutPath, layoutSettings);
            };
            const auto instantiateBlueprint = [&](const std::filesystem::path &path) {
                try {
                    const auto definition =
                        fps::scene::loadGameObjectBlueprint(renderer.resourceManager(), path);
                    auto candidate = scene;
                    fps::scene::Transform transform{{0, 1, 0}, {1, 1, 1}};
                    if (const auto *current = scene.find(selected))
                        transform.position = current->transform.position;
                    auto instanceName = definition.displayName;
                    for (auto &character : instanceName)
                        if (std::isspace(static_cast<unsigned char>(character)))
                            character = '_';
                    if (instanceName.size() > 64)
                        instanceName.resize(64);
                    const auto id = candidate.create(instanceName, transform, false, {1, 1, 1, 1},
                                                     1, 0, fps::scene::disabledCollider());
                    candidate.setGameObjectInstance(id, path.generic_string());
                    (void)fps::scene::resolveGameObjectInstance(renderer.resourceManager(),
                                                                *candidate.find(id));
                    history.recordScene(scene);
                    scene = std::move(candidate);
                    selected = id;
                    sceneDirty = !scene.sameContent(savedScene);
                    status = "Instantiated " + path.generic_string() + " as entity #" +
                             std::to_string(id);
                    log.info("subsystem=editor event=blueprint-instantiated path=" +
                             path.generic_string() + " entity=" + std::to_string(id));
                    log.flush();
                } catch (const std::exception &error) {
                    status = std::string("Blueprint instantiation failed: ") + error.what();
                }
            };
            const auto undoScene = [&] {
                finishInspectorTransaction();
                finishBlueprintTransaction();
                if (history.undo(scene, blueprintDocument, &widgetHistoryHost)) {
                    sceneDirty = !scene.sameContent(savedScene);
                    status = "Undo";
                    selection.prune([&](std::uint64_t id) { return scene.find(id) != nullptr; });
                    selected = selection.primary();
                }
            };
            const auto redoScene = [&] {
                finishInspectorTransaction();
                finishBlueprintTransaction();
                if (history.redo(scene, blueprintDocument, &widgetHistoryHost)) {
                    sceneDirty = !scene.sameContent(savedScene);
                    status = "Redo";
                    selection.prune([&](std::uint64_t id) { return scene.find(id) != nullptr; });
                    selected = selection.primary();
                }
            };
            const auto startPlaying = [&] {
                try {
                    auto tuning = fps::gameplay::loadPlayerConfig(assets);
                    const auto firing =
                        renderer.resourceManager().loadAudio("audio/rifle-shot.wav");
                    firingClip = firing ? firing.data : nullptr;
                    if (!firing)
                        log.info("subsystem=audio event=firing-resource-unavailable detail=" +
                                 firing.info.diagnostic.describe());
                    auto loadedWeapon = fps::scene::loadWeaponComponent(renderer.resourceManager(),
                                                                        "test-rifle.fpsobj");
                    auto candidateScene = scene;
                    fps::animation::AnimationSystem candidateAnimations;
                    fps::gameplay::GameplayGraphRuntime candidateGraphRuntime;
                    std::vector<AnimatedActor> candidateAnimatedActors;
                    std::vector<std::pair<std::uint64_t, fps::audio::PlaybackHandle>>
                        candidateEmitterPlayback;
                    std::vector<std::uint64_t> blueprintInstances;
                    std::uint64_t candidateBotId = 0;
                    for (const auto &entity : candidateScene.entities())
                        if (entity.gameObject)
                            blueprintInstances.push_back(entity.id);
                    // Resolves one Blueprint instance for Play: its Mesh/Collider data and its
                    // Animation. Match bots (ADR 0065) go through the same path as scene actors.
                    const auto resolveInstance = [&](std::uint64_t entityId) {
                        const auto resolved = fps::scene::resolveGameObjectInstance(
                            renderer.resourceManager(), *candidateScene.find(entityId));
                        if (resolved.composition.resource.value ==
                            "gameobject://gameobjects/starter-bot.fpsobj")
                            candidateBotId = entityId;
                        const fps::scene::MeshComponent *meshComponent = nullptr;
                        const fps::scene::AnimationComponent *animationComponent = nullptr;
                        for (const auto &component : resolved.composition.components) {
                            if (const auto *mesh =
                                    std::get_if<fps::scene::MeshComponent>(&component))
                                meshComponent = mesh;
                            if (const auto *animation =
                                    std::get_if<fps::scene::AnimationComponent>(&component))
                                animationComponent = animation;
                        }
                        if (animationComponent) {
                            const auto mesh =
                                renderer.resourceManager().loadMesh(meshComponent->meshResource);
                            if (!animationComponent->graphResource.empty()) {
                                const auto graphSource = renderer.resourceManager().loadGraph(
                                    fps::resources::ResourceKind::AnimationGraph,
                                    animationComponent->graphResource);
                                if (!graphSource)
                                    throw std::runtime_error(
                                        "Animation graph failed to load: " +
                                        graphSource.info.diagnostic.describe());
                                candidateAnimations.playGraph(
                                    entityId, mesh.data,
                                    fps::animation::loadGraph(assets /
                                                              animationComponent->graphResource));
                            } else {
                                candidateAnimations.play(entityId, mesh.data,
                                                         {animationComponent->clip,
                                                          animationComponent->playbackSpeed,
                                                          animationComponent->loop});
                            }
                            candidateAnimatedActors.push_back(
                                {entityId,
                                 meshComponent->meshResource,
                                 {animationComponent->clip, animationComponent->playbackSpeed,
                                  animationComponent->loop},
                                 mesh.data});
                        }
                        *candidateScene.find(entityId) = resolved.entity;
                    };
                    for (const auto entityId : blueprintInstances)
                        resolveInstance(entityId);
                    // Resolved emitters: Blueprint components and Sound Emitter actors (ADR 0050).
                    for (const auto &entity : candidateScene.entities()) {
                        if (!entity.audio || entity.audio->audioResource.empty())
                            continue;
                        const auto &emitter = *entity.audio;
                        const auto clip =
                            renderer.resourceManager().loadAudio(emitter.audioResource);
                        if (!clip)
                            throw std::runtime_error("AudioEmitterComponent resource failed: " +
                                                     clip.info.diagnostic.describe());
                        const auto started = audio.play(
                            clip, {.position = candidateScene.worldTransform(entity.id).position,
                                   .gain = emitter.gain,
                                   .minimumDistance = emitter.minimumDistance,
                                   .maximumDistance = emitter.maximumDistance,
                                   .attenuationCurve = static_cast<fps::audio::AttenuationCurve>(
                                       emitter.attenuationCurve),
                                   .bus = emitter.bus == fps::scene::AudioEmitterBus::Ambient
                                              ? fps::audio::AudioBus::Ambient
                                              : fps::audio::AudioBus::Sfx,
                                   .priority = emitter.priority,
                                   .spatial = true,
                                   .loop = emitter.loop});
                        if (!started)
                            throw std::runtime_error("could not start authored audio emitter: " +
                                                     started.diagnostic);
                        candidateEmitterPlayback.emplace_back(entity.id, started.handle);
                    }
                    // ADR 0048: content is reloaded at every Play so asset edits apply.
                    std::vector<std::string> contentDiagnostics;
                    const std::array<fps::scene::WeaponComponent, 1> playWeapons{loadedWeapon};
                    for (const auto kind : {fps::resources::ResourceKind::PhysicalMaterial,
                                            fps::resources::ResourceKind::Effect,
                                            fps::resources::ResourceKind::SoundCue,
                                            fps::resources::ResourceKind::DestructionPreset,
                                            fps::resources::ResourceKind::ProjectSettings,
                                            fps::resources::ResourceKind::Character,
                                            fps::resources::ResourceKind::Weapon})
                        for (const auto &info : renderer.resourceManager().resources())
                            if (info.id.kind == kind)
                                (void)renderer.resourceManager().invalidate(info.id);
                    auto candidateContent = fps::gameplay::loadGameplayContent(
                        renderer.resourceManager(), candidateScene.worldEntities(), playWeapons,
                        contentDiagnostics);
                    candidateContent->setEffectPoolScale(
                        fps::renderer::resolveQuality(videoSettings.scalability).effectPoolScale);
                    for (const auto &diagnostic : contentDiagnostics)
                        log.info("subsystem=content event=asset-unavailable detail=" + diagnostic);
                    if (!contentDiagnostics.empty())
                        status = "Content: " + contentDiagnostics.front();
                    std::unique_ptr<fps::gameplay::GameMode> candidateMode;
                    std::unique_ptr<fps::gameplay::Controller> candidateController;
                    fps::scene::CameraComponent candidatePawnCamera;
                    fps::scene::CharacterComponent candidatePawnCharacter;
                    fps::scene::CharacterAsset candidatePawnCharacterAsset;
                    std::uint64_t candidatePawnId = 0;
                    fps::gameplay::GameState candidateGameState;
                    const auto modePath = candidateScene.world().gameModeOverride.empty()
                                              ? candidateContent->settings().defaultGameMode
                                              : candidateScene.world().gameModeOverride;
                    if (!modePath.empty()) {
                        playGameModeAssetPath = modePath;
                        candidateMode = std::make_unique<fps::gameplay::GameMode>(
                            fps::gameplay::loadGameMode(renderer.resourceManager(), modePath));
                        candidateController =
                            candidateMode->defaultController() == fps::scene::ControllerClass::AI
                                ? std::unique_ptr<fps::gameplay::Controller>(
                                      std::make_unique<fps::gameplay::AIController>())
                                : std::unique_ptr<fps::gameplay::Controller>(
                                      std::make_unique<fps::gameplay::PlayerController>());
                        candidateMode->initializeState(candidateGameState);
                        (void)candidateMode->addPlayer(candidateGameState,
                                                       candidateController->controllerId());
                        const auto spawned = candidateMode->spawnDefaultPawn(
                            candidateScene, renderer.resourceManager(), *candidateController,
                            fps::gameplay::spawnTeamOf(candidateGameState,
                                                       candidateController->controllerId()));
                        if (const auto weaponComponent = std::find_if(
                                spawned.composition.components.begin(),
                                spawned.composition.components.end(),
                                [](const auto &part) {
                                    return std::holds_alternative<fps::scene::WeaponComponent>(
                                        part);
                                });
                            weaponComponent != spawned.composition.components.end())
                            loadedWeapon = std::get<fps::scene::WeaponComponent>(*weaponComponent);
                        candidatePawnId = spawned.entity;
                        candidatePawnCamera.mode = candidateMode->asset().cameraMode;
                        const auto pawnComposition = fps::scene::loadGameObjectBlueprint(
                            renderer.resourceManager(), candidateMode->asset().defaultPawn);
                        const fps::scene::MovementComponent *movement = nullptr;
                        const fps::scene::CameraComponent *camera = nullptr;
                        const fps::scene::CharacterComponent *character = nullptr;
                        for (const auto &part : pawnComposition.components) {
                            if (const auto *value =
                                    std::get_if<fps::scene::MovementComponent>(&part))
                                movement = value;
                            if (const auto *value = std::get_if<fps::scene::CameraComponent>(&part))
                                camera = value;
                            if (const auto *value =
                                    std::get_if<fps::scene::CharacterComponent>(&part))
                                character = value;
                        }
                        if (!movement || !camera || !character)
                            throw std::runtime_error("Game Mode default Pawn needs Character, "
                                                     "Camera and Movement components");
                        candidatePawnCamera = *camera;
                        candidatePawnCharacter = *character;
                        const auto characterText = renderer.resourceManager().loadText(
                            fps::resources::ResourceKind::Character, character->characterResource);
                        if (!characterText)
                            throw std::runtime_error("Pawn Character asset failed to load: " +
                                                     characterText.info.diagnostic.describe());
                        candidatePawnCharacterAsset =
                            fps::scene::parseCharacter(characterText.data->contents);
                        candidatePawnCamera.mode = candidateMode->asset().cameraMode;
                        const auto movementTuning = fps::gameplay::loadMovementTuning(
                            renderer.resourceManager(), movement->tuningResource);
                        tuning.speed = movementTuning.walkSpeed;
                        tuning.sprintSpeed = movementTuning.sprintSpeed;
                        tuning.jumpSpeed = movementTuning.jumpSpeed;
                        tuning.gravity = movementTuning.gravity;
                        tuning.acceleration = movementTuning.acceleration;
                        tuning.deceleration = movementTuning.deceleration;
                        tuning.airControl = movementTuning.airControl;
                        tuning.stepHeight = movementTuning.stepHeight;
                        tuning.maxSlopeDegrees = movementTuning.maxSlopeDegrees;
                        tuning.capsuleRadius = character->capsuleRadius;
                        tuning.capsuleHeight = character->capsuleHeight;
                        tuning.movementMode = movement->mode;
                        tuning.spawn = spawned.position;
                        tuning.enableCombat =
                            candidatePawnCamera.mode == fps::scene::CameraMode::FirstPerson;
                        const auto resolvedPawn = fps::scene::resolveGameObjectInstance(
                            renderer.resourceManager(), *candidateScene.find(candidatePawnId));
                        *candidateScene.find(candidatePawnId) = resolvedPawn.entity;
                        const fps::scene::MeshComponent *meshComponent = nullptr;
                        const fps::scene::AnimationComponent *animationComponent = nullptr;
                        for (const auto &part : resolvedPawn.composition.components) {
                            if (const auto *mesh = std::get_if<fps::scene::MeshComponent>(&part))
                                meshComponent = mesh;
                            if (const auto *animation =
                                    std::get_if<fps::scene::AnimationComponent>(&part))
                                animationComponent = animation;
                        }
                        if (candidatePawnCamera.mode != fps::scene::CameraMode::FirstPerson) {
                            if (!meshComponent || !animationComponent)
                                throw std::runtime_error(
                                    "non-FPS Pawn needs a skeletal Mesh and Animation component");
                            const auto mesh =
                                renderer.resourceManager().loadMesh(meshComponent->meshResource);
                            if (!mesh)
                                throw std::runtime_error("Pawn mesh failed to load: " +
                                                         mesh.info.diagnostic.describe());
                            candidateAnimations.play(candidatePawnId, mesh.data,
                                                     {animationComponent->clip,
                                                      animationComponent->playbackSpeed,
                                                      animationComponent->loop});
                            candidateAnimatedActors.push_back(
                                {candidatePawnId,
                                 meshComponent->meshResource,
                                 {animationComponent->clip, animationComponent->playbackSpeed,
                                  animationComponent->loop},
                                 mesh.data});
                        }
                    }
                    for (const auto &missing :
                         cuePlayer.load(renderer.resourceManager(), candidateContent))
                        log.info("subsystem=audio event=cue-clip-unavailable detail=" + missing);
                    // Project settings were re-read for this Play: apply the shadow budget.
                    renderer.setShadowSettings(
                        {static_cast<std::uint32_t>(candidateContent->settings().maxShadowedLights),
                         static_cast<std::uint32_t>(candidateContent->settings().shadowResolution),
                         static_cast<std::uint32_t>(candidateContent->settings().shadowLayers)});
                    // Match bots (ADR 0065): every slot is a copy of the scene bot with its own
                    // team and team-tagged spawn. Without bot slots the scene bot is the single
                    // member.
                    std::vector<fps::gameplay::BotSquadMember> candidateSquadMembers;
                    fps::gameplay::BotClips candidateBotClips;
                    std::optional<fps::gameplay::HeldWeaponRig> candidateBotRig;
                    if (candidateBotId != 0 && candidateMode &&
                        candidateMode->asset().botSlots > 0) {
                        const auto templateEntityId = candidateBotId;
                        candidateBotClips = fps::gameplay::loadBotClips(
                            renderer.resourceManager(),
                            candidateScene.find(templateEntityId)->gameObject->blueprintResource);
                        candidateSquadMembers = fps::gameplay::spawnBotSquadMembers(
                            candidateScene, *candidateMode, candidateGameState, templateEntityId);
                        // The template stops animating; every squad bot resolves and animates
                        // like any other Blueprint instance (mesh, texture, character).
                        candidateAnimations.remove(templateEntityId);
                        std::erase_if(candidateAnimatedActors, [&](const AnimatedActor &actor) {
                            return actor.id == templateEntityId;
                        });
                        for (const auto &member : candidateSquadMembers)
                            resolveInstance(member.entity);
                        {
                            std::vector<std::string> rigDiagnostics;
                            candidateBotRig = fps::gameplay::loadHeldWeaponRig(
                                renderer.resourceManager(), candidateBotClips.characterResource,
                                candidateContent->settings(), rigDiagnostics);
                            for (const auto &diagnostic : rigDiagnostics)
                                log.info("subsystem=bot event=weapon-unavailable detail=" +
                                         diagnostic);
                            if (candidateBotRig)
                                log.info("subsystem=bot event=weapon-attached socket=" +
                                         candidateBotRig->character.weaponSocket +
                                         " weapon=" + candidateBotRig->weapon.name);
                        }
                        if (!candidateSquadMembers.empty())
                            candidateBotId = candidateSquadMembers.front().entity;
                    } else if (candidateBotId != 0) {
                        candidateSquadMembers.push_back(
                            {fps::gameplay::AIController().controllerId(), candidateBotId,
                             candidateScene.find(candidateBotId)->collider.target,
                             candidateScene.worldTransform(candidateBotId).position, -1});
                    }
                    auto candidatePlayer = std::make_unique<fps::gameplay::Player>(
                        candidateScene.worldEntities(), tuning, loadedWeapon,
                        candidateScene.world().physics, candidateContent);
                    {
                        std::vector<std::string> loadoutDiagnostics;
                        auto loadout = fps::gameplay::loadWeaponLoadout(
                            renderer.resourceManager(), candidateContent->settings().defaultLoadout,
                            loadoutDiagnostics);
                        for (const auto &diagnostic : loadoutDiagnostics)
                            log.info("subsystem=gameplay event=weapon-item-unavailable detail=" +
                                     diagnostic);
                        if (!loadout.empty())
                            candidatePlayer->setWeaponLoadout(std::move(loadout));
                        std::vector<std::string> pickupDiagnostics;
                        fps::gameplay::spawnScenePickups(
                            *candidatePlayer, candidateScene.worldEntities(),
                            renderer.resourceManager(), pickupDiagnostics);
                        for (const auto &diagnostic : pickupDiagnostics)
                            log.info("subsystem=gameplay event=pickup-unavailable detail=" +
                                     diagnostic);
                    }
                    std::unique_ptr<fps::gameplay::BotSquad> candidateBot;
                    fps::scene::WeaponComponent botWeapon, candidateBotWeapon;
                    std::unique_ptr<fps::navigation::NavigationSystem> candidateNavigation;
                    if (candidateBotId != 0) {
                        const auto baked =
                            fps::navigation::NavigationSystem::bake(candidateScene.worldEntities());
                        candidateNavigation =
                            std::make_unique<fps::navigation::NavigationSystem>(baked);
                        botWeapon = fps::scene::loadWeaponComponent(
                            renderer.resourceManager(), "gameobjects/starter-bot.fpsobj");
                        // Same source as the packaged game: the project's bot tuning data table.
                        // Reloaded at Play start so edits made in or outside the editor apply.
                        const auto table =
                            renderer.resourceManager().reloadDataTable("bot-tuning.fpstable");
                        if (!table)
                            throw std::runtime_error("bot tuning table failed to load: " +
                                                     table.info.diagnostic.describe());
                        const auto *botRow = table.data->findBotTuning("StarterBot");
                        if (!botRow)
                            throw std::runtime_error(
                                "bot-tuning.fpstable is missing row StarterBot");
                        const auto botConfig = fps::gameplay::botConfigFromTableRow(*botRow);
                        const auto blackboardSource = renderer.resourceManager().loadText(
                            fps::resources::ResourceKind::Blackboard,
                            candidateMode && candidateMode->asset().botSlots > 0 &&
                                    !candidateMode->asset().defaultBlackboard.empty()
                                ? candidateMode->asset().defaultBlackboard
                                : std::string("ai/bot.fpsbb"));
                        if (!blackboardSource)
                            throw std::runtime_error("starter bot blackboard failed to load: " +
                                                     blackboardSource.info.diagnostic.describe());
                        // The Game Mode names the bots' tree and blackboard (ADR 0059); the starter
                        // bot's own assets are the fallback for modes that do not.
                        const std::string botBehaviorTreePath =
                            candidateMode && candidateMode->asset().botSlots > 0 &&
                                    !candidateMode->asset().defaultBehaviorTree.empty()
                                ? candidateMode->asset().defaultBehaviorTree
                                : "ai/bot-combat.fpsbt";
                        const auto treeSource = renderer.resourceManager().loadText(
                            fps::resources::ResourceKind::BehaviorTree, botBehaviorTreePath);
                        if (!treeSource)
                            throw std::runtime_error("starter bot behavior tree failed to load: " +
                                                     treeSource.info.diagnostic.describe());
                        auto botBlackboard =
                            fps::ai::parseBlackboard(blackboardSource.data->contents);
                        auto botTree = fps::ai::parseBehaviorTree(treeSource.data->contents);
                        candidateBot = std::make_unique<fps::gameplay::BotSquad>(
                            candidateScene.worldEntities(), *candidateNavigation,
                            fps::gameplay::BotSquadSettings{
                                botConfig, botWeapon, std::move(botTree), std::move(botBlackboard),
                                botBehaviorTreePath,
                                // Match bots fight the player only (ADR 0065).
                                !(candidateMode && candidateMode->asset().botSlots > 0)},
                            candidateSquadMembers);
                        // A defeated bot respawns at a PlayerStart that fits its team (ADR 0065).
                        candidateBot->setSpawnPicker(
                            [&runtimeScene](const fps::gameplay::BotSquadMember &member,
                                            int respawnIndex) {
                                return fps::gameplay::pickBotSpawn(
                                    runtimeScene, member.team,
                                    respawnIndex + static_cast<int>(member.playerId % 100),
                                    member.spawn);
                            });
                        candidateBotWeapon = botWeapon;
                    }
                    auto initialFrame =
                        candidatePlayer->advance(inputManager.buildInputState("gameplay"), 0);
                    fps::gameplay::CameraManager candidateCameraManager;
                    if (candidateMode &&
                        candidatePawnCamera.mode != fps::scene::CameraMode::FirstPerson)
                        initialFrame.camera = candidateCameraManager.update(
                            initialFrame.state.feet, initialFrame.camera.yaw,
                            initialFrame.camera.pitch, candidatePawnCamera,
                            &candidatePlayer->physicsWorld(), 0);
                    auto candidateCamera = std::make_unique<fps::core::Camera>(initialFrame.camera);
                    runtimeScene = std::move(candidateScene);
                    playContent = candidateContent;
                    playFeedback = fps::gameplay::WeaponFeedback(playContent);
                    playFeedback.setWeapon(loadedWeapon);
                    playFeedback.setScene(runtimeScene.worldEntities());
                    animationSystem = std::move(candidateAnimations);
                    graphRuntime = std::move(candidateGraphRuntime);
                    playGameMode = std::move(candidateMode);
                    playController = std::move(candidateController);
                    playPawnCamera = candidatePawnCamera;
                    playPawnCharacter = candidatePawnCharacter;
                    playPawnCharacterAsset = candidatePawnCharacterAsset;
                    playPawnId = candidatePawnId;
                    playCameraManager.reset();
                    graphLogCursor = 0;
                    graphDiagnosticCursor = 0;
                    animatedActors = std::move(candidateAnimatedActors);
                    emitterPlayback.clear();
                    for (const auto &started : candidateEmitterPlayback)
                        emitterPlayback.emplace(started.first, started.second);
                    player = std::move(candidatePlayer);
                    playTuning = tuning;
                    playRespawnsUsed = 0;
                    playDefeatedSeconds = 0;
                    playDefeated = false;
                    playGameState = std::move(candidateGameState);
                    playMatchFlow.reset();
                    playPresenter.clearFeed();
                    matchEventQueue.clear();
                    playAliveLastFrame = true;
                    playKiller = 0;
                    playDeathKiller = 0;
                    playBotFeet.clear();
                    playDeathFlow.configure(
                        playGameMode ? fps::gameplay::deathFlowRules(playGameMode->asset())
                                     : fps::gameplay::DeathFlowRules{});
                    if (playGameMode) {
                        playMatchFlow = std::make_unique<fps::gameplay::MatchFlow>(*playGameMode);
                        const auto started = playMatchFlow->start(playGameState);
                        matchEventQueue.insert(matchEventQueue.end(), started.begin(),
                                               started.end());
                    }
                    playScriptContext = std::make_shared<fps::gameplay::GameplayScriptContext>();
                    playScriptContext->world = &runtimeScene;
                    playScriptContext->resources = &renderer.resourceManager();
                    playScriptContext->controller = playController.get();
                    playScriptContext->state = &playGameState;
                    playScriptContext->cameraMode = &playPawnCamera.mode;
                    playScriptContext->actorSpawned = [&](std::uint64_t entityId) {
                        const auto *entity = runtimeScene.find(entityId);
                        if (player && entity && entity->collider.collisionEnabled &&
                            entity->collider.shape != fps::scene::ColliderShape::None)
                            (void)player->physicsWorld().addBody(*entity);
                    };
                    playScriptContext->respawn = [&] {
                        if (!playGameMode || !playController ||
                            !playGameMode->canRespawn(playRespawnsUsed) || !playDefeated)
                            return false;
                        const auto defeated = playPawnId;
                        const auto spawned = playGameMode->respawn(
                            runtimeScene, renderer.resourceManager(), *playController, defeated,
                            playRespawnsUsed, playDefeatedSeconds,
                            fps::gameplay::spawnTeamOf(playGameState,
                                                       playController->controllerId()));
                        if (!spawned)
                            return false;
                        ++playRespawnsUsed;
                        if (playMatchFlow)
                            playMatchFlow->playerSpawned(playGameState,
                                                         playController->controllerId());
                        playDefeatedSeconds = 0;
                        playPawnId = spawned->entity;
                        playTuning.spawn = spawned->position;
                        player = std::make_unique<fps::gameplay::Player>(
                            runtimeScene.worldEntities(), playTuning, weapon,
                            runtimeScene.world().physics, playContent);
                        {
                            std::vector<std::string> loadoutDiagnostics;
                            auto loadout = fps::gameplay::loadWeaponLoadout(
                                renderer.resourceManager(), playContent->settings().defaultLoadout,
                                loadoutDiagnostics);
                            for (const auto &diagnostic : loadoutDiagnostics)
                                log.info(
                                    "subsystem=gameplay event=weapon-item-unavailable detail=" +
                                    diagnostic);
                            if (!loadout.empty())
                                player->setWeaponLoadout(std::move(loadout));
                            std::vector<std::string> pickupDiagnostics;
                            fps::gameplay::spawnScenePickups(*player, runtimeScene.worldEntities(),
                                                             renderer.resourceManager(),
                                                             pickupDiagnostics);
                            for (const auto &diagnostic : pickupDiagnostics)
                                log.info("subsystem=gameplay event=pickup-unavailable detail=" +
                                         diagnostic);
                        }
                        playCameraManager.reset();
                        return true;
                    };
                    graphRuntime.start(renderer.resourceManager(), runtimeScene.worldEntities(),
                                       fps::gameplay::makeGameplayBindings(playScriptContext));
                    if (!graphRuntime.diagnostics().empty())
                        status = "Script graph: " + graphRuntime.diagnostics().front();
                    std::vector<std::string> characterDiagnostics;
                    if (!playGameMode ||
                        playPawnCamera.mode == fps::scene::CameraMode::FirstPerson) {
                        auto presentationSettings = playContent->settings();
                        if (!playPawnCharacter.characterResource.empty())
                            presentationSettings.defaultCharacter =
                                playPawnCharacter.characterResource;
                        if (auto characterAssets = fps::gameplay::loadPlayerCharacter(
                                renderer.resourceManager(), presentationSettings,
                                characterDiagnostics))
                            playCharacter = std::make_unique<fps::gameplay::CharacterPresentation>(
                                std::move(*characterAssets));
                    }
                    for (const auto &diagnostic : characterDiagnostics) {
                        std::cout << "editor: " << diagnostic << '\n' << std::flush;
                        log.info("subsystem=character event=asset-diagnostic detail=" + diagnostic);
                        status = "Character: " + diagnostic;
                    }
                    bot = std::move(candidateBot);
                    playBotClips = candidateBotClips;
                    playBotWeapons.setRig(std::move(candidateBotRig), 0xFFFF'FF00'0000'1000ull);
                    playBotOwners.clear();
                    playBotWeapon = candidateBotWeapon;
                    runtimeNavigation = std::move(candidateNavigation);
                    botEntityId = candidateBotId;
                    playCamera = std::move(candidateCamera);
                    weapon = loadedWeapon;
                    hitMarker = 0;
                    paused = false;
                    playing = true;
                    if (layoutSettings.bottomTab == 0)
                        layoutSettings.dockExpanded = false;
                    status = "Playing with Player and Starter Bot runtime";
                    log.info("subsystem=editor event=play-started speed=" +
                             std::to_string(tuning.speed) + " weapon=" + weapon.displayName +
                             " damage=" + std::to_string(weapon.damage) +
                             " magazine=" + std::to_string(initialFrame.weapon.magazine) +
                             " reserve=" + std::to_string(initialFrame.weapon.reserve) +
                             " reload-seconds=" + std::to_string(weapon.reloadSeconds));
                    log.flush();
                } catch (const std::exception &error) {
                    audio.stopAll();
                    stopPlaying();
                    status = std::string("Play failed: ") + error.what();
                    log.info("subsystem=editor event=play-failed detail=" +
                             std::string(error.what()));
                    log.flush();
                }
            };
            // Automated Play smoke tests: FPS_ENGINE_TEST_AUTOPLAY starts Play on the first frame.
            if (!autoPlayRequested && SDL_getenv("FPS_ENGINE_TEST_AUTOPLAY")) {
                autoPlayRequested = true;
                startPlaying();
            }
            if (testBlueprint) {
                requestOpenBlueprint(*testBlueprint);
                testBlueprint.reset();
            }
            // FPS_ENGINE_TEST_OPEN_WIDGET=ui/pause-menu.fpsui opens that Widget Blueprint in the
            // UI Designer on the first frame (visual checks).
            if (static bool widgetOpenRequested = false; !widgetOpenRequested) {
                widgetOpenRequested = true;
                if (const char *widgetPath = SDL_getenv("FPS_ENGINE_TEST_OPEN_WIDGET"))
                    requestedDataEdit = widgetPath;
            }
            const auto togglePause = [&] {
                if (!playing) {
                    status = "Start Play before pausing the simulation";
                    return;
                }
                paused = !paused;
                playGameState.paused = paused;
                for (const auto &actor : animatedActors)
                    animationSystem.pause(actor.id, paused);
                for (const auto &[entityId, handle] : emitterPlayback) {
                    (void)entityId;
                    (void)(paused ? audio.pause(handle) : audio.resume(handle));
                }
                for (const auto handle : oneShotPlayback)
                    (void)(paused ? audio.pause(handle) : audio.resume(handle));
                if (paused)
                    window.setMouseCaptured(false);
                status = paused ? "Simulation paused" : "Simulation resumed";
                log.info(std::string("subsystem=editor event=play-") +
                         (paused ? "paused" : "resumed"));
                log.flush();
            };
            const auto executeConsoleCommand = [&] {
                const std::string command(consoleInput.data());
                if (command.empty())
                    return;
                consoleLines.push_back("> " + command);
                auto next = videoSettings;
                const auto cvar = fps::renderer::applyVideoConsoleCommand(next, command);
                if (cvar.handled) {
                    // r.VSync, r.ScreenPercentage, t.MaxFPS, r.FullScreenMode, fov, scalability
                    // and the sg.* group variables (ADR 0053).
                    if (cvar.changed)
                        changeVideoSettings(next);
                    consoleLines.push_back(cvar.message);
                } else if (command == "help") {
                    consoleLines.push_back(
                        "help save undo redo add delete select <id> play pause stop content clear");
                    for (const auto &line : fps::renderer::videoConsoleHelp())
                        consoleLines.push_back(line);
                } else if (command == "clear") {
                    consoleLines.clear();
                } else if (command == "save") {
                    saveScene();
                    consoleLines.push_back(status);
                } else if (command == "undo" && !playing) {
                    undoScene();
                    consoleLines.push_back(status);
                } else if (command == "redo" && !playing) {
                    redoScene();
                    consoleLines.push_back(status);
                } else if (command == "add" && !playing) {
                    addActor();
                    consoleLines.push_back(status);
                } else if (command == "delete" && !playing && selected != 0) {
                    deleteSelection();
                    consoleLines.push_back(status);
                } else if (command.rfind("select ", 0) == 0 && !playing) {
                    std::uint64_t id = 0;
                    std::istringstream parser(command.substr(7));
                    if (parser >> id && scene.find(id)) {
                        selected = id;
                        consoleLines.push_back("Selected actor #" + std::to_string(id));
                    } else {
                        consoleLines.push_back("No actor found for " + command.substr(7));
                    }
                } else if (command == "play" && !playing) {
                    startPlaying();
                    consoleLines.push_back(status);
                } else if (command == "pause") {
                    togglePause();
                    consoleLines.push_back(status);
                } else if (command == "stop" && playing) {
                    stopPlaying();
                    consoleLines.push_back(status);
                } else if (command == "content") {
                    toggleAssetBrowser();
                    consoleLines.push_back("Content " + std::string(layoutSettings.dockExpanded
                                                                        ? "opened"
                                                                        : "collapsed"));
                } else {
                    consoleLines.push_back("Unknown command or command unavailable in this mode: " +
                                           command);
                }
                while (consoleLines.size() > 80)
                    consoleLines.pop_front();
                consoleInput.fill('\0');
            };

            if (playing && SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_F10])
                stopPlaying();

            const float pixelScale =
                io.DisplaySize.x > 0 ? static_cast<float>(windowWidth) / io.DisplaySize.x : 1.f;
            renderer.setViewportRect(static_cast<std::uint32_t>(viewportLeft * pixelScale),
                                     static_cast<std::uint32_t>(viewportTop * pixelScale),
                                     static_cast<std::uint32_t>(viewportWidth * pixelScale),
                                     static_cast<std::uint32_t>(viewportHeight * pixelScale));

            profileLap(0);
            ImGui::NewFrame();
            syncSelection();
            documentHost.upsert({"scene", scenePath.filename().string() + (sceneDirty ? " *" : ""),
                                 fps::editor::AssetEditorKind::Scene, sceneDirty});
            if (blueprintDocument.open) {
                documentHost.upsert({"blueprint",
                                     blueprintDocument.relativePath.filename().string() +
                                         (blueprintDocument.dirty() ? " *" : ""),
                                     fps::editor::AssetEditorKind::Blueprint,
                                     blueprintDocument.dirty()});
            } else {
                documentHost.close("blueprint");
            }
            // Fixed chrome is never a docking target for asset editor windows.
            constexpr ImGuiWindowFlags fixedPanel =
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoDocking;
            // Fixed-height chrome rows never scroll, even if content is a pixel over.
            constexpr ImGuiWindowFlags chromeBar =
                fixedPanel | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
            const auto projectLabel = projectSession ? projectSession->file.stem().string()
                                                     : std::string("Standalone Session");
            const auto sceneLabel = scenePath.filename().string();
            namespace ui = fps::editor::ui;
            const bool toolsLocked = playing || viewportDrag.axis >= 0 || navigation != 0;
            const auto selectTool = [&](bool selection, fps::editor::TransformTool tool) {
                selectionMode = selection;
                if (!selection)
                    activeTool = tool;
            };
            // Frame Selected (F): the merged placement bounds of every selected actor.
            const auto frameSelection = [&] {
                syncSelection();
                const auto roots = fps::editor::selectionRoots(scene, selection.ids());
                if (roots.empty())
                    return;
                const auto bounds =
                    placementContext(scene, roots, resolvedNavigationEntities()).bounds;
                fps::scene::Transform framed;
                framed.position = fps::editor::center(bounds);
                framed.scale = fps::editor::scale(fps::editor::halfExtents(bounds), 2);
                if (roots.size() == 1)
                    framed = scene.worldTransform(roots.front());
                fps::editor::frameCamera(camera, framed, viewportWidth / viewportHeight);
            };
            // Camera button / Numpad 0: view through the lowest-id Player Start, and back.
            const auto toggleViewThroughStart = [&] {
                if (viewThroughStart) {
                    camera = editorCameraBackup;
                    viewThroughStart = false;
                    status = "Editor camera";
                    return;
                }
                const bool hasStart =
                    std::any_of(scene.entities().begin(), scene.entities().end(),
                                [](const fps::scene::Entity &e) { return e.playerStart; });
                if (!hasStart) {
                    status = "Add a Player Start (Create > Player Start) to view through it";
                    return;
                }
                editorCameraBackup = camera;
                viewThroughStart = true;
                status = "Viewing through the Player Start (Camera button or Numpad 0 to exit)";
            };
            // Drop to Surface (ADR 0041): straight down onto the first visible bounds below. With
            // several actors each selection root drops on its own, lowest first, so stacked
            // actors land on the ones already dropped; one undo entry (ADR 0042).
            const auto dropSelectionToSurface = [&] {
                syncSelection();
                auto roots = fps::editor::selectionRoots(scene, selection.ids());
                if (playing || roots.empty()) {
                    status = "Drop to Surface: select an actor first";
                    return;
                }
                {
                    const auto world = resolvedNavigationEntities();
                    std::vector<std::pair<float, std::uint64_t>> order;
                    for (const auto root : roots)
                        order.emplace_back(placementContext(scene, root, world).bounds.min.y, root);
                    std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) {
                        return a.first < b.first;
                    });
                    for (std::size_t index = 0; index < order.size(); ++index)
                        roots[index] = order[index].second;
                }
                finishInspectorTransaction();
                const auto before = scene;
                std::size_t dropped = 0;
                bool nothingBelow = false;
                try {
                    for (const auto root : roots) {
                        const auto context =
                            placementContext(scene, root, resolvedNavigationEntities());
                        const auto distance =
                            fps::editor::dropDistance(context.bounds, context.surfaces);
                        if (!distance) {
                            nothingBelow = true;
                            continue;
                        }
                        if (*distance <= 0)
                            continue;
                        auto world = scene.worldTransform(root);
                        world.position.y -= *distance;
                        scene.setWorldTransform(root, world);
                        ++dropped;
                        std::cout << "editor event=drop-to-surface entity=" << root
                                  << " distance=" << *distance << '\n'
                                  << std::flush;
                    }
                } catch (const std::exception &error) {
                    scene = before;
                    status = std::string("Drop to Surface failed: ") + error.what();
                    return;
                }
                if (dropped == 0) {
                    status = nothingBelow && roots.size() == 1
                                 ? "Drop to Surface: nothing below the selection"
                                 : "Drop to Surface: already resting on a surface";
                    return;
                }
                history.recordScene(before);
                sceneDirty = true;
                status = roots.size() == 1 ? "Dropped to surface"
                                           : "Dropped " + std::to_string(dropped) + " of " +
                                                 std::to_string(roots.size()) + " actors";
            };
            const auto toggleSurfaceSnap = [&] {
                layoutSettings.surfaceSnap = !layoutSettings.surfaceSnap;
                saveEditorLayout(layoutPath, layoutSettings);
                status = layoutSettings.surfaceSnap
                             ? "Surface Snap on: drag the Move gizmo centre onto a surface"
                             : "Surface Snap off";
            };

            // Native menu: keep enabled/checked state current, then run queued commands.
            nativeMenu.setEnabled(MenuNewProject, !playing);
            nativeMenu.setEnabled(MenuOpenProject, !playing);
            nativeMenu.setEnabled(MenuOpenScene, !playing);
            nativeMenu.setEnabled(MenuSaveScene, !playing);
            nativeMenu.setEnabled(MenuSaveBlueprint, !playing && blueprintDocument.open);
            nativeMenu.setEnabled(MenuCloseBlueprint, !playing && blueprintDocument.open);
            nativeMenu.setEnabled(MenuNewBlueprint, !playing);
            nativeMenu.setEnabled(MenuSaveSceneAs, !playing);
            nativeMenu.setEnabled(MenuReloadScene, !playing);
            nativeMenu.setEnabled(MenuUndo, !playing && history.canUndo());
            nativeMenu.setEnabled(MenuRedo, !playing && history.canRedo());
            nativeMenu.setEnabled(MenuAddActor, !playing);
            for (int create = MenuCreateCube; create <= MenuCreatePlane; ++create)
                nativeMenu.setEnabled(create, !playing);
            nativeMenu.setEnabled(MenuDeleteSelected, !playing && selected != 0);
            nativeMenu.setEnabled(MenuDropToSurface, !playing && selected != 0);
            nativeMenu.setChecked(MenuSurfaceSnap, layoutSettings.surfaceSnap);
            nativeMenu.setChecked(MenuBottomDock, layoutSettings.dockExpanded);
            nativeMenu.setChecked(MenuCollision, showCollision);
            nativeMenu.setChecked(MenuShowIcons, showIcons);
            for (const int create :
                 {MenuCreateDirectionalLight, MenuCreatePointLight, MenuCreateSpotLight,
                  MenuCreateSkyLight, MenuCreateSoundEmitter, MenuCreatePostProcessVolume})
                nativeMenu.setEnabled(create, !playing);
            nativeMenu.setChecked(MenuNavigationOverlay, showNavigation && navigationSystem);
            nativeMenu.setEnabled(MenuNavigationOverlay, navigationSystem != nullptr);
            nativeMenu.setEnabled(MenuBuildNavigation, !playing);
            nativeMenu.setEnabled(MenuPreviewRoute,
                                  !playing && navigationSystem && !navigationStale);
            nativeMenu.setChecked(MenuLocalSpace, localSpace);
            nativeMenu.setChecked(MenuVSync, videoSettings.vsync);
            {
                const auto preset = fps::renderer::matchingPreset(videoSettings.scalability);
                for (int level = 0; level < static_cast<int>(fps::renderer::qualityLevelCount);
                     ++level)
                    nativeMenu.setChecked(MenuScalabilityLow + level,
                                          preset && static_cast<int>(*preset) == level);
            }
            nativeMenu.setEnabled(MenuFrameSelected, !playing && selected != 0);
            nativeMenu.setEnabled(MenuPlay, !playing);
            nativeMenu.setEnabled(MenuPause, playing);
            nativeMenu.setLabel(MenuPause, paused ? "&Resume\tF9" : "&Pause\tF9");
            nativeMenu.setEnabled(MenuStop, playing);
            nativeMenu.setEnabled(MenuProjectSettings, !playing && projectSession.has_value());
            nativeMenu.setEnabled(MenuBehaviorTreeDebugger,
                                  playing && bot && !bot->debug().assetPath.empty());
            auto menuCommands = nativeMenu.takeCommands();
            if (paletteCommand != 0) {
                menuCommands.push_back(paletteCommand);
                paletteCommand = 0;
            }
            for (const int command : menuCommands) {
                const bool editable = !playing;
                switch (command) {
                case MenuNewProject:
                    if (editable)
                        showFileDialog(FileDialogPurpose::CreateProject, true);
                    break;
                case MenuOpenProject:
                    if (editable)
                        showFileDialog(FileDialogPurpose::OpenProject, false);
                    break;
                case MenuOpenScene:
                    if (editable)
                        showFileDialog(FileDialogPurpose::OpenScene, false);
                    break;
                case MenuSaveScene:
                    if (editable)
                        saveScene();
                    break;
                case MenuSaveBlueprint:
                    if (editable && blueprintDocument.open)
                        saveBlueprint();
                    break;
                case MenuCloseBlueprint:
                    if (editable)
                        closeBlueprint();
                    break;
                case MenuToggleBlueprintHost:
                    setBlueprintHostMode(fps::editor::nextBlueprintHostMode(blueprintHost.mode));
                    break;
                case MenuToggleAssetWindows:
                    assetWindowsHost.setMode(
                        fps::editor::otherAssetHostMode(assetWindowsHost.prefs().mode));
                    status = std::string("Asset editors: ") +
                             fps::editor::assetHostModeLabel(assetWindowsHost.prefs().mode);
                    break;
                case MenuNewBlueprint:
                    if (editable)
                        showFileDialog(FileDialogPurpose::CreateBlueprint, true);
                    break;
                case MenuSaveSceneAs:
                    if (editable)
                        showFileDialog(FileDialogPurpose::SaveSceneAs, true);
                    break;
                case MenuReloadScene:
                    if (editable)
                        reloadScene();
                    break;
                case MenuExit: {
                    SDL_Event quit{};
                    quit.type = SDL_EVENT_QUIT;
                    SDL_PushEvent(&quit);
                    break;
                }
                case MenuUndo:
                    if (editable) {
                        undoScene();
                    }
                    break;
                case MenuRedo:
                    if (editable) {
                        redoScene();
                    }
                    break;
                case MenuAddActor:
                    if (editable)
                        addActor();
                    break;
                case MenuCreateCube:
                case MenuCreateSphere:
                case MenuCreateCylinder:
                case MenuCreateCapsule:
                case MenuCreatePlane:
                    if (editable)
                        addShape(static_cast<fps::scene::BuiltinShape>(command - MenuCreateCube));
                    break;
                case MenuCreateDirectionalLight:
                case MenuCreatePointLight:
                case MenuCreateSpotLight:
                case MenuCreateSkyLight:
                    if (editable)
                        addLight(command == MenuCreateDirectionalLight
                                     ? fps::scene::LightType::Directional
                                 : command == MenuCreatePointLight ? fps::scene::LightType::Point
                                 : command == MenuCreateSkyLight   ? fps::scene::LightType::Sky
                                                                   : fps::scene::LightType::Spot);
                    break;
                case MenuMapCheck:
                    runMapCheck();
                    break;
                case MenuCreateSoundEmitter:
                    if (editable)
                        addSoundEmitter();
                    break;
                case MenuCreatePostProcessVolume:
                    if (editable)
                        addPostProcessVolume();
                    break;
                case MenuShowIcons:
                    showIcons = !showIcons;
                    status = showIcons ? "Viewport icons shown" : "Viewport icons hidden";
                    break;
                case MenuDeleteSelected:
                    if (editable && selected != 0)
                        deleteSelection();
                    break;
                case MenuDropToSurface:
                    if (editable)
                        dropSelectionToSurface();
                    break;
                case MenuSurfaceSnap:
                    toggleSurfaceSnap();
                    break;
                case MenuContentDrawer:
                    toggleAssetBrowser();
                    break;
                case MenuAssetSearch:
                    layoutSettings.bottomTab = 0;
                    layoutSettings.dockExpanded = true;
                    saveEditorLayout(layoutPath, layoutSettings);
                    break;
                case MenuAssetShowReferences:
                    layoutSettings.bottomTab = 0;
                    layoutSettings.dockExpanded = true;
                    saveEditorLayout(layoutPath, layoutSettings);
                    status = selectedAsset.empty()
                                 ? "Select a project asset; Details shows registry references."
                                 : "Showing registry references for " + selectedAsset;
                    break;
                case MenuAssetRenameMove:
                    layoutSettings.bottomTab = 0;
                    layoutSettings.dockExpanded = true;
                    saveEditorLayout(layoutPath, layoutSettings);
                    status = selectedAsset.empty()
                                 ? "Select a project asset to rename or move."
                                 : "Enter a project-relative destination in asset Details.";
                    break;
                case MenuBottomDock:
                    layoutSettings.dockExpanded = !layoutSettings.dockExpanded;
                    if (!layoutSettings.dockExpanded)
                        assetValidationBatch.reset();
                    saveEditorLayout(layoutPath, layoutSettings);
                    break;
                case MenuCollision:
                    showCollision = !showCollision;
                    break;
                case MenuBuildNavigation:
                    if (editable)
                        bakeNavigation();
                    break;
                case MenuNavigationOverlay:
                    if (navigationSystem)
                        showNavigation = !showNavigation;
                    else
                        status = "No navigation data: Build > Build Navigation first";
                    break;
                case MenuVSync: {
                    auto next = videoSettings;
                    next.vsync = !next.vsync;
                    changeVideoSettings(next);
                    status = videoSettings.vsync ? "VSync on" : "VSync off";
                    break;
                }
                case MenuPreviewRoute:
                    if (navigationSystem && !navigationStale)
                        previewNavigationRoute();
                    else
                        status = "Build navigation before previewing a route";
                    break;
                case MenuLocalSpace:
                    localSpace = !localSpace;
                    break;
                case MenuScalabilityLow:
                case MenuScalabilityMedium:
                case MenuScalabilityHigh:
                case MenuScalabilityEpic:
                case MenuScalabilityCinematic: {
                    const auto level =
                        static_cast<fps::renderer::QualityLevel>(command - MenuScalabilityLow);
                    auto next = videoSettings;
                    next.scalability = fps::renderer::scalabilityPreset(level);
                    changeVideoSettings(next);
                    status = "Engine Scalability: " +
                             std::string(fps::renderer::qualityLevelName(level));
                    break;
                }
                case MenuVideoSettings:
                    showVideoSettings = true;
                    break;
                case MenuProjectSettings:
                    if (projectSession && !playing) {
                        const auto relative =
                            std::filesystem::path(fps::scene::projectSettingsFile);
                        if (std::filesystem::is_regular_file(assets / relative)) {
                            requestedDataEdit = relative;
                        } else {
                            layoutSettings.bottomTab = 0;
                            layoutSettings.dockExpanded = true;
                            selectedAssetFolder.clear();
                            assetBrowser.refresh();
                            saveEditorLayout(layoutPath, layoutSettings);
                            status = "Project Settings is missing; use Content > Create > Project "
                                     "Settings.";
                        }
                    }
                    break;
                case MenuBehaviorTreeDebugger:
                    if (playing && bot && !bot->debug().assetPath.empty())
                        requestedDataEdit = bot->debug().assetPath;
                    else
                        status =
                            "Start Play with a Starter Bot to open its Behavior Tree debugger.";
                    break;
                case MenuFrameSelected:
                    if (editable)
                        frameSelection();
                    break;
                case MenuPlay:
                    if (!playing)
                        startPlaying();
                    break;
                case MenuPause:
                    if (playing)
                        togglePause();
                    break;
                case MenuStop:
                    if (playing)
                        stopPlaying();
                    break;
                case MenuValidateAssets:
                    layoutSettings.bottomTab = 0;
                    layoutSettings.dockExpanded = true;
                    assetBrowser.refresh();
                    assetValidationBatch = 0;
                    saveEditorLayout(layoutPath, layoutSettings);
                    break;
                case MenuShortcuts:
                    SDL_ShowSimpleMessageBox(
                        SDL_MESSAGEBOX_INFORMATION, "Keyboard Shortcuts",
                        "Viewport: RMB fly (WASD/QE), MMB pan, wheel zoom, Alt+LMB orbit\n"
                        "Tools: Q select, W move, E rotate, R scale, F frame, X space, C snap\n"
                        "Placement: End drop to surface, Alt while moving ignores Solid in "
                        "Editor\n"
                        "Scene: Ctrl+S save, Ctrl+Z undo, Ctrl+Y redo, Ctrl+Shift+A add actor\n"
                        "Blueprint: Ctrl+Shift+B save the open Game Object Blueprint\n"
                        "Play: Alt+P play, F9 pause/resume, F10 stop",
                        native);
                    break;
                case MenuAbout:
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "About FPS Engine",
                                             "FPS Engine Editor " FPS_ENGINE_VERSION, native);
                    break;
                default:
                    break;
                }
            }

            if (ImGui::BeginPopup("Command Palette")) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                    ImGui::CloseCurrentPopup();
                if (ImGui::IsWindowAppearing())
                    ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(380);
                ImGui::InputTextWithHint("##command-search", "Search commands",
                                         commandPaletteFilter.data(), commandPaletteFilter.size());
                ImGui::Separator();
                const auto matches = commandRegistry.search(commandPaletteFilter.data());
                ImGui::BeginChild("Command results", {380, 360}, ImGuiChildFlags_None);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 4});
                bool anyCommand = false;
                for (const char *category : fps::editor::editorCommandCategories) {
                    bool header = false;
                    for (const auto *command : matches) {
                        const auto &group =
                            command->category.empty() ? std::string("General") : command->category;
                        if (group != category)
                            continue;
                        if (!header) {
                            if (anyCommand)
                                ImGui::Dummy({0, 4});
                            ImGui::PushFont(ui::fonts().caption);
                            ImGui::TextDisabled("%s", category);
                            ImGui::PopFont();
                            header = true;
                            anyCommand = true;
                        }
                        ImGui::PushID(command->id);
                        const std::string label =
                            "  " + command->label +
                            (command->shortcut.empty() ? std::string{} : "##" + command->shortcut);
                        if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_None,
                                              {0, 22})) {
                            paletteCommand = command->id;
                            ImGui::CloseCurrentPopup();
                        }
                        if (!command->shortcut.empty()) {
                            ImGui::SameLine(280);
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextDisabled("%s", command->shortcut.c_str());
                        }
                        ImGui::PopID();
                    }
                }
                if (!anyCommand)
                    ImGui::TextDisabled("No matching commands");
                ImGui::PopStyleVar();
                ImGui::EndChild();
                ImGui::EndPopup();
            }
            // The native title bar carries the document identity and unsaved marker.
            {
                const auto title =
                    "FPS Engine - Editor - " + projectLabel + " / " + sceneLabel +
                    (sceneDirty ? " *" : "") +
                    (blueprintDocument.open
                         ? " / " + blueprintDocument.relativePath.filename().string() +
                               (blueprintDocument.dirty() ? " *" : "")
                         : "");
                if (title != windowTitle) {
                    window.setTitle(title);
                    windowTitle = title;
                }
            }

            // Main toolbar: document, history and create commands left; transport centered.
            const float toolbarPad =
                (fps::editor::EditorLayout::toolbarHeight - ui::metric::toolButton) * .5f;
            ImGui::SetNextWindowPos({layout.toolbar.x, layout.toolbar.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.toolbar.width, layout.toolbar.height},
                                     ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, toolbarPad});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ui::metric::buttonGap, 0});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::color::vec(ui::color::toolbar));
            ImGui::Begin("Main Toolbar", nullptr, chromeBar);
            ImGui::BeginDisabled(playing);
            if (ui::toolButton(
                    {.id = "save", .icon = ui::Icon::Save, .tooltip = "Save Scene (Ctrl+S)"}))
                saveScene();
            ImGui::SameLine();
            if (ui::toolButton({.id = "reload",
                                .icon = ui::Icon::Reload,
                                .tooltip = "Reload Scene from disk"}))
                reloadScene();
            ui::toolbarSeparator(ui::metric::toolButton);
            ImGui::BeginDisabled(viewportDrag.axis >= 0 || !history.canUndo());
            if (ui::toolButton({.id = "undo", .icon = ui::Icon::Undo, .tooltip = "Undo (Ctrl+Z)"}))
                undoScene();
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(viewportDrag.axis >= 0 || !history.canRedo());
            if (ui::toolButton({.id = "redo", .icon = ui::Icon::Redo, .tooltip = "Redo (Ctrl+Y)"}))
                redoScene();
            ImGui::EndDisabled();
            ui::toolbarSeparator(ui::metric::toolButton);
            if (ui::toolButton({.id = "add-actor",
                                .icon = ui::Icon::AddActor,
                                .tooltip = "Add Actor (Ctrl+Shift+A)"}))
                addActor();
            ImGui::EndDisabled();

            const float transportWidth = ui::metric::toolButton * 3 + ui::metric::buttonGap * 2;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 24.f,
                                     std::floor(io.DisplaySize.x * .5f - transportWidth * .5f)));
            // Play stays at full strength while running: its active state is the runtime indicator.
            if (ui::toolButton(
                    {.id = "play",
                     .icon = ui::Icon::Play,
                     .tooltip = playing ? "Playing in viewport" : "Play in viewport (Alt+P)",
                     .active = playing,
                     .iconColor = ui::color::success,
                     .activeIconColor = ui::color::success,
                     .activeFill = IM_COL32(36, 58, 42, 255)}) &&
                !playing)
                startPlaying();
            ImGui::SameLine();
            ImGui::BeginDisabled(!playing);
            if (ui::toolButton(
                    {.id = "pause",
                     .icon = ui::Icon::Pause,
                     .tooltip = paused ? "Resume simulation (F9)" : "Pause simulation (F9)",
                     .active = paused,
                     .iconColor = paused ? ui::color::warning : ui::color::textPrimary,
                     .activeIconColor = ui::color::warning,
                     .activeFill = IM_COL32(62, 54, 30, 255)}))
                togglePause();
            ImGui::SameLine();
            if (ui::toolButton({.id = "stop",
                                .icon = ui::Icon::Stop,
                                .tooltip = "Stop and restore the edited scene (F10)",
                                .iconColor = playing ? ui::color::error : ui::color::textPrimary}))
                stopPlaying();
            ImGui::EndDisabled();
            if (playing) {
                ImGui::SameLine(0, 10);
                ImGui::SetCursorPosY(
                    (fps::editor::EditorLayout::toolbarHeight - ImGui::GetTextLineHeight()) * .5f);
                ImGui::PushFont(ui::fonts().strong);
                ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(paused ? ui::color::warning
                                                                           : ui::color::success));
                ImGui::TextUnformatted(paused ? "PAUSED" : "PLAYING");
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
            ui::panelEdges(false, false, true, false);
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
            if (playing && paused && window.mouseCaptured())
                window.setMouseCaptured(false);
            if (playing && !paused && !window.mouseCaptured())
                window.setMouseCaptured(true);

            // Left tool rail: transform tools plus framing, icon-only with tooltips.
            const float railPad =
                (fps::editor::EditorLayout::toolRailWidth - ui::metric::railButton) * .5f;
            ImGui::SetNextWindowPos({layout.toolRail.x, layout.toolRail.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.toolRail.width, layout.toolRail.height},
                                     ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {railPad, 6});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, ui::metric::buttonGap});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::color::vec(ui::color::background));
            ImGui::Begin("Tool Rail", nullptr, chromeBar);
            ImGui::BeginDisabled(toolsLocked);
            struct RailTool {
                const char *id;
                ui::Icon icon;
                const char *tooltip;
                bool selection;
                fps::editor::TransformTool tool;
            };
            constexpr RailTool railTools[]{
                {"select", ui::Icon::Select, "Select (Q)", true, fps::editor::TransformTool::Move},
                {"move", ui::Icon::Move, "Move (W)", false, fps::editor::TransformTool::Move},
                {"rotate", ui::Icon::Rotate, "Rotate (E)", false,
                 fps::editor::TransformTool::Rotate},
                {"scale", ui::Icon::Scale, "Scale (R)", false, fps::editor::TransformTool::Scale}};
            for (const auto &tool : railTools) {
                const bool active =
                    tool.selection ? selectionMode : !selectionMode && activeTool == tool.tool;
                if (ui::toolButton({.id = tool.id,
                                    .icon = tool.icon,
                                    .tooltip = tool.tooltip,
                                    .active = active,
                                    .size = {ui::metric::railButton, ui::metric::railButton},
                                    .iconSize = 18}))
                    selectTool(tool.selection, tool.tool);
            }
            {
                const ImVec2 line = ImGui::GetCursorScreenPos();
                ImGui::Dummy({ui::metric::railButton, 5});
                ImGui::GetWindowDrawList()->AddLine(
                    {line.x + 5, line.y + 2.5f},
                    {line.x + ui::metric::railButton - 5, line.y + 2.5f}, ui::color::separator);
            }
            ImGui::BeginDisabled(selected == 0);
            if (ui::toolButton({.id = "frame",
                                .icon = ui::Icon::Frame,
                                .tooltip = "Frame Selected (F)",
                                .size = {ui::metric::railButton, ui::metric::railButton},
                                .iconSize = 18}))
                frameSelection();
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            ui::panelEdges(false, true, false, false);
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);

            // Viewport toolbar: view description left; transform space, snap and overlays right.
            ImGui::SetNextWindowPos({layout.viewportToolbar.x, layout.viewportToolbar.y},
                                    ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.viewportToolbar.width, layout.viewportToolbar.height},
                                     ImGuiCond_Always);
            constexpr float viewportButton = 28;
            const float viewportBarPad =
                (fps::editor::EditorLayout::viewportToolbarHeight - viewportButton) * .5f;
            // One frame padding sizes every item in the row to the button height, so text,
            // icon buttons and the snap field share a single baseline.
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, viewportBarPad});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ui::metric::buttonGap, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                                {4, (viewportButton - ImGui::GetFontSize()) * .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::color::vec(ui::color::toolbar));
            ImGui::Begin("Viewport Toolbar", nullptr, chromeBar);
            ImGui::AlignTextToFramePadding();
            {
                const float navAspectBar = viewportWidth / std::max(viewportHeight, 1.f);
                const char *projectionLabel = camera.orthographic ? "Orthographic" : "Perspective";
                ImGui::SetNextItemWidth(ImGui::CalcTextSize("Orthographic").x +
                                        ImGui::GetStyle().FramePadding.x * 2 +
                                        ImGui::GetFrameHeight());
                if (ImGui::BeginCombo("##projection", projectionLabel)) {
                    if (ImGui::Selectable("Perspective", !camera.orthographic))
                        fps::editor::nav::leaveOrthographic(camera, navAspectBar);
                    if (ImGui::Selectable("Orthographic", camera.orthographic))
                        fps::editor::nav::enterOrthographic(camera, navAspectBar);
                    ImGui::Separator();
                    if (ImGui::Checkbox("Axis snap switches to Orthographic",
                                        &layoutSettings.autoOrthoOnAxisSnap))
                        status = layoutSettings.autoOrthoOnAxisSnap
                                     ? "Axis views now switch to Orthographic"
                                     : "Axis views keep the current projection";
                    ImGui::EndCombo();
                }
            }
            ImGui::SameLine(0, 14);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::textSecondary));
            ImGui::TextUnformatted("Lit");
            ImGui::PopStyleColor();
            // Engine Scalability dropdown (Unreal's viewport Settings): presets and the panel.
            ImGui::SameLine(0, 14);
            {
                const auto preset = fps::renderer::matchingPreset(videoSettings.scalability);
                const std::string label =
                    "Scalability: " +
                    std::string(preset ? fps::renderer::qualityLevelName(*preset) : "Custom");
                // Same height and arrow as the projection drop-down; width fits the label.
                ImGui::SetNextItemWidth(ImGui::CalcTextSize("Scalability: Medium").x +
                                        ImGui::GetStyle().FramePadding.x * 2 +
                                        ImGui::GetFrameHeight());
                if (ImGui::BeginCombo("##scalability", label.c_str())) {
                    for (unsigned level = 0; level < fps::renderer::qualityLevelCount; ++level) {
                        const auto id = static_cast<fps::renderer::QualityLevel>(level);
                        if (ImGui::Selectable(fps::renderer::qualityLevelName(id).data(),
                                              preset && *preset == id)) {
                            auto next = videoSettings;
                            next.scalability = fps::renderer::scalabilityPreset(id);
                            changeVideoSettings(next);
                            status = "Engine Scalability: " +
                                     std::string(fps::renderer::qualityLevelName(id));
                        }
                    }
                    ImGui::Separator();
                    if (ImGui::Selectable("Video Settings..."))
                        showVideoSettings = true;
                    ImGui::EndCombo();
                }
            }
            // Right group: transform space | collision and navigation overlay toggles. Snap lives
            // in the footer; build actions (navigation) live in the Build menu.
            const float rightGroupWidth =
                viewportButton * 3 + ui::metric::buttonGap * 2 + ui::metric::groupGap + 1;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 16.f,
                                     layout.viewportToolbar.width - rightGroupWidth - 8));
            if (ui::toolButton({.id = "space",
                                .icon = localSpace ? ui::Icon::Local : ui::Icon::World,
                                .tooltip = localSpace ? "Transform space: Local (X)"
                                                      : "Transform space: World (X)",
                                .size = {viewportButton, viewportButton}}))
                localSpace = !localSpace;

            ui::toolbarSeparator(viewportButton);
            if (ui::toolButton({.id = "collision",
                                .icon = ui::Icon::Collision,
                                .tooltip = "Collision overlay",
                                .active = showCollision,
                                .size = {viewportButton, viewportButton}}))
                showCollision = !showCollision;
            ImGui::SameLine();
            ImGui::BeginDisabled(!navigationSystem);
            if (ui::toolButton(
                    {.id = "nav-overlay",
                     .icon = ui::Icon::NavMesh,
                     .tooltip = navigationSystem
                                    ? "Navigation overlay (P)"
                                    : "Navigation overlay (Build > Build Navigation first)",
                     .active = showNavigation && navigationSystem,
                     .size = {viewportButton, viewportButton}}))
                showNavigation = !showNavigation;
            ImGui::EndDisabled();
            ui::panelEdges(false, false, true, false);
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(3);

            // Viewport overlays (ADR 0062): view label and selection path top-left, navigation
            // gizmo with zoom/pan/camera/projection buttons top-right. The label ignores the
            // pointer; the gizmo window takes it, so picking never fires through the controls.
            if (!playing && layout.viewport.width > 260 && layout.viewport.height > 200) {
                constexpr ImGuiWindowFlags overlayFlags =
                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
                    ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollbar;
                const float navAspect = viewportWidth / std::max(viewportHeight, 1.f);
                ImGui::SetNextWindowPos({layout.viewport.x + 10, layout.viewport.y + 8},
                                        ImGuiCond_Always);
                ImGui::SetNextWindowSize({360, 44}, ImGuiCond_Always);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
                ImGui::Begin("Viewport View Label", nullptr,
                             overlayFlags | ImGuiWindowFlags_NoInputs);
                {
                    const std::string viewName =
                        viewThroughStart
                            ? std::string("Player Start Camera")
                            : std::string(fps::editor::nav::viewName(camera)) +
                                  (camera.orthographic ? " Orthographic" : " Perspective");
                    std::string path =
                        "(" + std::to_string(selection.ids().size()) + ") " + sceneLabel;
                    if (const auto *primary = scene.find(selection.primary()))
                        path += " | " + primary->name;
                    auto *draw = ImGui::GetWindowDrawList();
                    const ImVec2 origin = ImGui::GetWindowPos();
                    ImFont *font = ui::fonts().regular;
                    // Plain text with a subtle shadow keeps it readable over a bright sky.
                    const auto shadowed = [&](const std::string &text, float y, ImU32 col) {
                        draw->AddText(font, font->FontSize, {origin.x + 1, origin.y + y + 1},
                                      IM_COL32(0, 0, 0, 190), text.c_str());
                        draw->AddText(font, font->FontSize, {origin.x, origin.y + y}, col,
                                      text.c_str());
                    };
                    shadowed(viewName, 0, ui::color::textPrimary);
                    shadowed(path, 18, ui::color::textSecondary);
                }
                ImGui::End();
                ImGui::PopStyleVar();

                constexpr float gizmoWidth = 104;
                constexpr float gizmoRadius = 34;
                constexpr float gizmoHeight = 100;
                ImGui::SetNextWindowPos({layout.viewport.x + layout.viewport.width - gizmoWidth - 8,
                                         layout.viewport.y + 4},
                                        ImGuiCond_Always);
                ImGui::SetNextWindowSize({gizmoWidth, gizmoHeight}, ImGuiCond_Always);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
                ImGui::Begin("Viewport Navigation", nullptr, overlayFlags);
                // The viewport drop-target window is created later every frame and would sit
                // above this one and take every click; keep the controls on top.
                ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
                {
                    auto *draw = ImGui::GetWindowDrawList();
                    const ImVec2 origin = ImGui::GetWindowPos();
                    const ImVec2 centre{origin.x + gizmoWidth * .5f, origin.y + 50};
                    if (!navLogged) {
                        navLogged = true;
                        std::cout << "editor event=view-overlay gizmo=" << centre.x << ','
                                  << centre.y << " buttons_x=" << centre.x
                                  << " buttons_y=" << origin.y + 114 << ',' << origin.y + 144 << ','
                                  << origin.y + 174 << ',' << origin.y + 204 << '\n'
                                  << std::flush;
                    }
                    ImGui::SetCursorScreenPos({centre.x - 46, centre.y - 46});
                    ImGui::BeginDisabled(viewThroughStart);
                    ImGui::InvisibleButton("##gizmo", {92, 92});
                    ImGui::EndDisabled();
                    const bool gizmoItemHovered = ImGui::IsItemHovered();
                    const ImVec2 mouse = io.MousePos;
                    struct GizmoEnd {
                        int axis;
                        bool positive;
                        ImVec2 position;
                        float depth;
                    };
                    std::array<GizmoEnd, 6> ends{};
                    std::array<fps::editor::nav::GizmoEndHit, 6> hits{};
                    for (int i = 0; i < 6; ++i) {
                        const int axis = i / 2;
                        const bool positive = i % 2 == 0;
                        const auto projected = fps::editor::nav::projectAxis(
                            camera, fps::editor::nav::axisVector(axis, positive));
                        ends[i] = {axis,
                                   positive,
                                   {centre.x + projected.x * gizmoRadius,
                                    centre.y - projected.y * gizmoRadius},
                                   projected.depth};
                        hits[i] = {ends[i].position.x, ends[i].position.y, projected.depth,
                                   positive ? 9.f : 7.f};
                    }
                    const bool gizmoActive = ImGui::IsItemActive();
                    const int hoveredIndex =
                        gizmoItemHovered && !gizmoActive
                            ? fps::editor::nav::hitTestGizmo(hits.data(), 6, mouse.x, mouse.y)
                            : -1;
                    const bool gizmoHot = gizmoItemHovered || gizmoActive;
                    if (gizmoHot && !navWasHot) {
                        // Diagnostic for the automation scripts: where each dot is right now.
                        std::cout << "editor event=view-gizmo-dots";
                        for (const auto &end : ends)
                            std::cout << ' ' << (end.positive ? '+' : '-') << "XYZ"[end.axis] << '='
                                      << end.position.x << ',' << end.position.y;
                        std::cout << " view=" << fps::editor::nav::viewName(camera) << '\n'
                                  << std::flush;
                    }
                    navWasHot = gizmoHot;
                    // Fully transparent at rest; a faint circular backdrop on hover only.
                    if (gizmoHot)
                        draw->AddCircleFilled(centre, gizmoRadius + 12, IM_COL32(255, 255, 255, 26),
                                              40);
                    // Far to near, so far axes draw behind near ones.
                    std::array<int, 6> order{0, 1, 2, 3, 4, 5};
                    std::sort(order.begin(), order.end(),
                              [&](int a, int b) { return ends[a].depth > ends[b].depth; });
                    constexpr ImU32 axisColors[3]{ui::color::axisX, ui::color::axisY,
                                                  ui::color::axisZ};
                    constexpr const char *axisNames[3]{"X", "Y", "Z"};
                    const auto withAlpha = [](ImU32 colour, float alpha) {
                        const auto a = static_cast<ImU32>(std::clamp(alpha, 0.f, 1.f) *
                                                          static_cast<float>(colour >> 24));
                        return (colour & 0x00FFFFFFu) | (a << 24);
                    };
                    ImFont *letterFont = ui::fonts().caption;
                    for (const int i : order) {
                        const auto &end = ends[i];
                        const ImU32 base = axisColors[end.axis];
                        // Depth cue: the far side of an axis is dimmer and smaller.
                        const float near01 = std::clamp(0.5f - end.depth * 0.5f, 0.f, 1.f);
                        const float alpha = 0.55f + 0.45f * near01;
                        const bool hot = i == hoveredIndex;
                        const ImU32 col =
                            hot ? IM_COL32(255, 255, 255, 255) : withAlpha(base, alpha);
                        // Every dot is joined to the centre by a thin line.
                        draw->AddLine(centre, end.position, withAlpha(base, alpha * .85f),
                                      end.positive ? 1.6f : 1.f);
                        if (end.positive) {
                            const float radius = 6.5f + 1.5f * near01;
                            draw->AddCircleFilled(end.position, radius,
                                                  hot ? IM_COL32(255, 255, 255, 255) : col, 20);
                            const char *letter = axisNames[end.axis];
                            const ImVec2 size =
                                letterFont->CalcTextSizeA(letterFont->FontSize, 1e6f, 0, letter);
                            draw->AddText(
                                letterFont, letterFont->FontSize,
                                {end.position.x - size.x * .5f, end.position.y - size.y * .5f},
                                IM_COL32(18, 18, 18, 235), letter);
                        } else {
                            const float radius = 4.f + 1.f * near01;
                            draw->AddCircleFilled(end.position, radius,
                                                  hot ? withAlpha(base, .9f) : withAlpha(base, .3f),
                                                  16);
                            draw->AddCircle(end.position, radius, col, 16, 1.2f);
                        }
                    }
                    // Click an end: animated snap (again: the opposite end). Drag anywhere in the
                    // gizmo: orbit about the selection, or the view pivot when nothing is selected.
                    const auto selectionCentre = scene.find(selected)
                                                     ? std::optional<fps::core::Vec3>(
                                                           scene.worldTransform(selected).position)
                                                     : std::nullopt;
                    const fps::core::Vec3 *selectionPoint =
                        selectionCentre ? &*selectionCentre : nullptr;
                    if (ImGui::IsItemActivated()) {
                        navSnap.active = false;
                        fps::editor::nav::ensureGizmoPivot(navPivot, camera, selectionPoint);
                    }
                    if (gizmoActive && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.f)) {
                        fps::editor::nav::orbitAbout(camera, io.MouseDelta.x, io.MouseDelta.y,
                                                     navPivot.point);
                        fps::editor::nav::rememberGizmoView(navPivot, camera);
                    }
                    // IsMouseDragging is false on the release frame; the max drag distance is not.
                    const bool gizmoDragged =
                        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] > 9.f;
                    if (ImGui::IsItemDeactivated() && gizmoDragged)
                        std::cout << "editor event=view-orbit yaw=" << camera.yaw
                                  << " pitch=" << camera.pitch << " ortho=" << camera.orthographic
                                  << '\n'
                                  << std::flush;
                    if (ImGui::IsItemDeactivated() && !gizmoDragged) {
                        const int clicked =
                            fps::editor::nav::hitTestGizmo(hits.data(), 6, mouse.x, mouse.y);
                        if (clicked >= 0) {
                            fps::editor::nav::beginSnap(camera, navSnap, navPivot,
                                                        ends[clicked].axis, ends[clicked].positive,
                                                        layoutSettings.autoOrthoOnAxisSnap,
                                                        navAspect, selectionPoint);
                            std::cout << "editor event=view-snap axis=" << ends[clicked].axis
                                      << " positive=" << ends[clicked].positive
                                      << " ortho=" << camera.orthographic << '\n'
                                      << std::flush;
                        }
                    }
                }
                ImGui::End();
                ImGui::PopStyleVar();
            }

            // Video Settings panel (ADR 0053): scalability preset and groups, resolution scale,
            // frame-rate limit, VSync, window mode and field of view; saved to user.fpsvideo.
            if (showVideoSettings) {
                // Same OS-window host as the asset editors (ADR 0060).
                assetWindowsHost.prepare("settings:video",
                                         {520, std::max(240.f, layout.viewport.height - 16)},
                                         {layout.viewport.x + 16, layout.viewport.y + 8});
                ImGui::SetNextWindowSizeConstraints({420, 200}, {760, FLT_MAX});
                const bool videoVisible =
                    ImGui::Begin("Video Settings - Settings", &showVideoSettings);
                assetWindowsHost.record("settings:video");
                if (videoVisible) {
                    auto next = videoSettings;
                    const auto levelCombo = [&](const char *label,
                                                fps::renderer::QualityLevel &level) {
                        bool changed = false;
                        if (ImGui::BeginCombo(label,
                                              fps::renderer::qualityLevelName(level).data())) {
                            for (unsigned index = 0; index < fps::renderer::qualityLevelCount;
                                 ++index) {
                                const auto candidate =
                                    static_cast<fps::renderer::QualityLevel>(index);
                                if (ImGui::Selectable(
                                        fps::renderer::qualityLevelName(candidate).data(),
                                        level == candidate)) {
                                    level = candidate;
                                    changed = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                        return changed;
                    };
                    bool changed = false;
                    ImGui::SeparatorText("Engine Scalability");
                    {
                        const auto preset = fps::renderer::matchingPreset(next.scalability);
                        auto level = preset.value_or(fps::renderer::QualityLevel::High);
                        if (ImGui::BeginCombo("Quality Preset (scalability)",
                                              preset ? fps::renderer::qualityLevelName(level).data()
                                                     : "Custom")) {
                            for (unsigned index = 0; index < fps::renderer::qualityLevelCount;
                                 ++index) {
                                const auto candidate =
                                    static_cast<fps::renderer::QualityLevel>(index);
                                if (ImGui::Selectable(
                                        fps::renderer::qualityLevelName(candidate).data(),
                                        preset && *preset == candidate)) {
                                    next.scalability = fps::renderer::scalabilityPreset(candidate);
                                    changed = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                    }
                    for (unsigned group = 0; group < fps::renderer::scalabilityGroupCount;
                         ++group) {
                        const auto id = static_cast<fps::renderer::ScalabilityGroup>(group);
                        const std::string label =
                            std::string(fps::renderer::scalabilityGroupLabel(id)) + " (" +
                            std::string(fps::renderer::scalabilityGroupConsoleName(id)) + ")";
                        changed |= levelCombo(label.c_str(), next.scalability.levels[group]);
                    }
                    ImGui::SeparatorText("Display");
                    changed |= ImGui::SliderFloat(
                        "Resolution Scale (r.ScreenPercentage)", &next.resolutionScale,
                        fps::renderer::minResolutionScale, 200.0f, "%.0f%%");
                    {
                        int limit = static_cast<int>(next.maxFps);
                        if (ImGui::SliderInt("Frame Rate Limit (t.MaxFPS)", &limit, 0, 360,
                                             limit == 0 ? "Unlimited" : "%d")) {
                            next.maxFps =
                                limit > 0 && limit < 10 ? 10.0f : static_cast<float>(limit);
                            changed = true;
                        }
                    }
                    changed |= ImGui::Checkbox("VSync (r.VSync)", &next.vsync);
                    {
                        const auto current = static_cast<unsigned>(next.windowMode);
                        if (ImGui::BeginCombo(
                                "Window Mode (r.FullScreenMode)",
                                fps::renderer::windowModeName(next.windowMode).data())) {
                            for (unsigned mode = 0; mode <= 2; ++mode) {
                                const auto candidate = static_cast<fps::renderer::WindowMode>(mode);
                                if (ImGui::Selectable(
                                        fps::renderer::windowModeName(candidate).data(),
                                        mode == current)) {
                                    next.windowMode = candidate;
                                    changed = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                    }
                    changed |= ImGui::SliderFloat("Field of View (fov)", &next.fieldOfView,
                                                  fps::renderer::minFieldOfView,
                                                  fps::renderer::maxFieldOfView, "%.0f deg");
                    if (ImGui::Button("Reset to Defaults")) {
                        next = fps::renderer::VideoSettings{};
                        changed = true;
                    }
                    if (changed && !fps::renderer::videoSettingsError(next))
                        changeVideoSettings(next);
                    ImGui::SeparatorText("Resolved quality");
                    {
                        const auto resolved =
                            fps::renderer::resolveQuality(videoSettings.scalability);
                        const auto stats = renderer.statistics();
                        ImGui::TextDisabled(
                            "Sun shadows: up to %u cascades, %u px maps, %.0f%% distance",
                            resolved.maxCascades, resolved.sunShadowResolution,
                            resolved.shadowDistanceScale * 100.f);
                        ImGui::TextDisabled(
                            "Local shadows x%.2f lights, x%.2f resolution; view distance %.0f%%",
                            resolved.localShadowLightScale, resolved.localShadowResolutionScale,
                            resolved.viewDistanceScale * 100.f);
                        ImGui::TextDisabled(
                            "Textures capped at %u px; effect pools x%.2f (next Play)",
                            resolved.maxTextureSize, resolved.effectPoolScale);
                        ImGui::TextDisabled(
                            "Scene target %ux%u; GPU shadows %.2f ms, scene %.2f ms",
                            stats.renderWidth, stats.renderHeight, stats.gpuShadowMilliseconds,
                            stats.gpuSceneMilliseconds);
                    }
                }
                ImGui::End();
            }

            // Outliner: title strip, search, then a two-column hierarchy table.
            ImGui::SetNextWindowPos({layout.rightColumn.x, layout.rightColumn.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.outliner.width, layout.outliner.height},
                                     ImGuiCond_Always);
            ImGui::Begin("World Outliner", nullptr, fixedPanel);
            {
                const auto count = std::to_string(scene.entities().size()) + " actors";
                ui::panelHeader("Outliner", count.c_str());
            }
            ui::searchField("##outliner-search", "Search actors", outlinerFilter);
            ImGui::Dummy({0, 2});
            ImGui::BeginDisabled(playing);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {2, 5});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {4, 0});
            constexpr auto outlinerTable = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                           ImGuiTableFlags_BordersInnerV |
                                           ImGuiTableFlags_NoPadOuterX;
            if (ImGui::BeginTable("outliner-table", 2, outlinerTable)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Item Label", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 96);
                // Full-height header row: same height as item rows, labels centered vertically.
                ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ui::color::background);
                for (int column = 0; column < 2; ++column) {
                    ImGui::TableSetColumnIndex(column);
                    if (column == 0) // the table has no outer padding; inset the first label
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 6);
                    ImGui::AlignTextToFramePadding();
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::textSecondary));
                    ImGui::TextUnformatted(ImGui::TableGetColumnName(column));
                    ImGui::PopStyleColor();
                }
                syncSelection();
                fps::editor::OutlinerEvents outlinerEvents;
                drawOutliner(scene, 0, selection, outlinerFilter, outlinerEvents);
                ImGui::EndTable();
                fps::editor::applyOutlinerEvents(selection, outlinerEvents);
                selected = selection.primary();
                if (!playing && outlinerEvents.context != 0) {
                    contextEntity = outlinerEvents.context;
                    actorContextRequested = true;
                }
            }
            if (!playing && !actorContextRequested &&
                ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
                ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsAnyItemHovered())
                sceneContextRequested = true;
            ImGui::PopStyleVar(3);
            ImGui::EndDisabled();
            ui::panelEdges(false, false, false, true);
            ImGui::End();

            // Shared right-click menus. Outliner rows, empty Outliner space, quick viewport
            // right-clicks and shortcuts only raise requests; every popup opens here in one
            // stable ID context, so no request can leave an unreachable popup open.
            const auto applySceneEdit = [&](const std::string &label, const auto &edit) {
                finishInspectorTransaction();
                const auto before = scene;
                try {
                    edit();
                    history.recordScene(before);
                    sceneDirty = true;
                    status = label;
                    std::cout << "editor event=context-action action=\"" << label << "\"\n"
                              << std::flush;
                } catch (const std::exception &error) {
                    scene = before;
                    status = label + " failed: " + error.what();
                }
            };
            const auto pasteOffset = [&] {
                return fps::core::Vec3{snapStep > 0 ? snapStep : 0.5f, 0, 0};
            };
            // Duplicate / Copy / Paste / Delete act on the whole selection (its roots), each as one
            // undo entry; the new actors become the selection (ADR 0042).
            const auto duplicateSelection = [&] {
                syncSelection();
                const auto roots = fps::editor::selectionRoots(scene, selection.ids());
                if (roots.empty())
                    return;
                std::vector<std::uint64_t> created;
                applySceneEdit(roots.size() == 1
                                   ? "Duplicated actor"
                                   : "Duplicated " + std::to_string(roots.size()) + " actors",
                               [&] {
                                   for (const auto root : roots)
                                       created.push_back(fps::editor::duplicateSubtree(
                                           scene, root, pasteOffset()));
                               });
                if (scene.find(created.empty() ? 0 : created.back()))
                    selectAll(created);
            };
            const auto copySelection = [&] {
                syncSelection();
                const auto roots = fps::editor::selectionRoots(scene, selection.ids());
                if (roots.empty())
                    return;
                entityClipboard.clear();
                std::size_t actors = 0;
                for (const auto root : roots) {
                    entityClipboard.push_back(fps::editor::copySubtree(scene, root));
                    actors += entityClipboard.back().entities.size();
                }
                status = roots.size() == 1
                             ? "Copied " + scene.find(roots.front())->name + " (" +
                                   std::to_string(actors) + " actors)"
                             : "Copied " + std::to_string(roots.size()) + " selected actors (" +
                                   std::to_string(actors) + " actors)";
            };
            const auto pasteEntities = [&](std::uint64_t parent) {
                if (entityClipboard.empty()) {
                    status = "Nothing to paste: copy an actor first (Ctrl+C)";
                    return;
                }
                std::vector<std::uint64_t> created;
                applySceneEdit(entityClipboard.size() == 1
                                   ? "Pasted actor"
                                   : "Pasted " + std::to_string(entityClipboard.size()) + " actors",
                               [&] {
                                   for (const auto &clipboard : entityClipboard)
                                       created.push_back(fps::editor::pasteClipboard(
                                           scene, clipboard, parent, pasteOffset()));
                               });
                if (scene.find(created.empty() ? 0 : created.back()))
                    selectAll(created);
            };
            if (!playing) {
                if (duplicateRequested && selected != 0)
                    duplicateSelection();
                if (copyRequested && selected != 0)
                    copySelection();
                if (pasteRequested) {
                    const auto *anchorEntity = scene.find(selected);
                    pasteEntities(anchorEntity ? anchorEntity->parent : 0);
                }
            }
            duplicateRequested = copyRequested = pasteRequested = false;
            if (actorContextRequested) {
                ImGui::OpenPopup("Actor Context");
                actorContextRequested = false;
            }
            if (sceneContextRequested) {
                ImGui::OpenPopup("Scene Context");
                sceneContextRequested = false;
            }
            if (ImGui::BeginPopup("Actor Context")) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                    ImGui::CloseCurrentPopup();
                // Copy what the menu needs: an action can edit the scene and invalidate pointers.
                const auto *entity = scene.find(contextEntity);
                if (!entity || playing) {
                    ImGui::CloseCurrentPopup();
                } else {
                    const auto id = entity->id;
                    const auto parent = entity->parent;
                    const auto name = entity->name;
                    const auto blueprint =
                        entity->gameObject ? entity->gameObject->blueprintResource : std::string{};
                    // The clicked actor is the primary; a multi-selection is kept when the
                    // menu was opened on one of its actors.
                    if (!selection.contains(id))
                        selection.selectOnly(id);
                    selection.setPrimary(id);
                    selected = id;
                    const auto count = selection.size();
                    const auto roots = fps::editor::selectionRoots(scene, selection.ids());
                    const auto selectedIds = selection.ids();
                    const bool anyParented = std::any_of(
                        selectedIds.begin(), selectedIds.end(), [&](std::uint64_t selectedId) {
                            return scene.find(selectedId)->parent != 0;
                        });
                    if (count > 1)
                        ImGui::TextDisabled("%zu actors selected", count);
                    else
                        ImGui::TextDisabled("%s  #%llu", name.c_str(),
                                            static_cast<unsigned long long>(id));
                    ImGui::Separator();
                    if (ImGui::MenuItem("Rename", "F2", false, count == 1))
                        renameRequested = true;
                    if (ImGui::MenuItem("Duplicate", "Ctrl+D"))
                        duplicateSelection();
                    if (ImGui::MenuItem("Copy", "Ctrl+C"))
                        copySelection();
                    if (ImGui::MenuItem("Paste", "Ctrl+V", false, !entityClipboard.empty()))
                        pasteEntities(parent);
                    if (ImGui::MenuItem("Paste as Child", nullptr, false, !entityClipboard.empty()))
                        pasteEntities(id);
                    if (ImGui::MenuItem("Delete", "Del"))
                        deleteSelection();
                    ImGui::Separator();
                    if (ImGui::MenuItem("Frame Selected", "F"))
                        frameSelection();
                    if (ImGui::MenuItem("Drop to Surface", "End"))
                        dropSelectionToSurface();
                    if (ImGui::MenuItem("Reset Transform"))
                        applySceneEdit(count == 1 ? "Reset transform" : "Reset transforms", [&] {
                            for (const auto selectedId : selectedIds)
                                fps::editor::resetTransform(scene, selectedId);
                        });
                    if (ImGui::MenuItem("Unparent", nullptr, false, anyParented))
                        applySceneEdit(count == 1 ? "Unparented actor" : "Unparented actors", [&] {
                            for (const auto selectedId : selectedIds)
                                fps::editor::unparent(scene, selectedId);
                        });
                    if (ImGui::MenuItem("Add Child Actor", nullptr, false, count == 1))
                        applySceneEdit("Added child actor", [&] {
                            selected = fps::editor::createEmptyChild(scene, id);
                        });
                    if (!blueprint.empty()) {
                        ImGui::Separator();
                        if (ImGui::MenuItem("Open Blueprint"))
                            openBlueprintAt(blueprint);
                        if (ImGui::BeginMenu("Open Blueprint As")) {
                            for (const auto mode : {fps::editor::BlueprintHostMode::Separate,
                                                    fps::editor::BlueprintHostMode::Window,
                                                    fps::editor::BlueprintHostMode::Split})
                                if (ImGui::MenuItem(fps::editor::blueprintHostModeLabel(mode),
                                                    nullptr, blueprintHost.mode == mode)) {
                                    setBlueprintHostMode(mode);
                                    requestOpenBlueprint(blueprint);
                                }
                            ImGui::EndMenu();
                        }
                        if (ImGui::MenuItem("Show Blueprint in Content")) {
                            selectedAsset = "0:" + blueprint;
                            layoutSettings.bottomTab = 0;
                            layoutSettings.dockExpanded = true;
                            saveEditorLayout(layoutPath, layoutSettings);
                        }
                        if (ImGui::MenuItem("Copy Blueprint Path"))
                            ImGui::SetClipboardText(blueprint.c_str());
                    }
                }
                ImGui::EndPopup();
            }
            if (ImGui::BeginPopup("Scene Context")) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                    ImGui::CloseCurrentPopup();
                if (playing) {
                    ImGui::CloseCurrentPopup();
                } else {
                    if (ImGui::MenuItem("Add Actor", "Ctrl+Shift+A"))
                        addActor();
                    if (ImGui::BeginMenu("Create")) {
                        if (ImGui::BeginMenu("Shape")) {
                            for (const auto shape : fps::scene::builtinShapes) {
                                auto label = std::string(fps::scene::builtinShapeName(shape));
                                label[0] = static_cast<char>(
                                    std::toupper(static_cast<unsigned char>(label[0])));
                                if (ImGui::MenuItem(label.c_str()))
                                    addShape(shape);
                            }
                            ImGui::EndMenu();
                        }
                        if (ImGui::BeginMenu("Light")) {
                            if (ImGui::MenuItem("Directional Light"))
                                addLight(fps::scene::LightType::Directional);
                            if (ImGui::MenuItem("Point Light"))
                                addLight(fps::scene::LightType::Point);
                            if (ImGui::MenuItem("Spot Light"))
                                addLight(fps::scene::LightType::Spot);
                            if (ImGui::MenuItem("Sky Light"))
                                addLight(fps::scene::LightType::Sky);
                            ImGui::EndMenu();
                        }
                        if (ImGui::BeginMenu("Audio")) {
                            if (ImGui::MenuItem("Sound Emitter"))
                                addSoundEmitter();
                            ImGui::EndMenu();
                        }
                        if (ImGui::BeginMenu("Volume")) {
                            if (ImGui::MenuItem("Post Process Volume"))
                                addPostProcessVolume();
                            ImGui::EndMenu();
                        }
                        if (ImGui::MenuItem("Player Start"))
                            addPlayerStart();
                        ImGui::EndMenu();
                    }
                    if (ImGui::MenuItem("Paste", "Ctrl+V", false, !entityClipboard.empty()))
                        pasteEntities(0);
                    ImGui::Separator();
                    if (ImGui::MenuItem("Build Navigation"))
                        bakeNavigation();
                    if (ImGui::MenuItem("Collision Overlay", nullptr, showCollision))
                        showCollision = !showCollision;
                    if (ImGui::MenuItem("Show Icons", nullptr, showIcons))
                        showIcons = !showIcons;
                }
                ImGui::EndPopup();
            }
            if (renameRequested) {
                renameRequested = false;
                if (const auto *entity = scene.find(selected); entity && !playing) {
                    renameBuffer.fill('\0');
                    std::snprintf(renameBuffer.data(), renameBuffer.size(), "%s",
                                  entity->name.c_str());
                    ImGui::OpenPopup("Rename Actor");
                }
            }
            if (ImGui::BeginPopupModal("Rename Actor", nullptr,
                                       ImGuiWindowFlags_AlwaysAutoResize)) {
                if (ImGui::IsWindowAppearing())
                    ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(280);
                const bool submitted = ImGui::InputText(
                    "##rename-actor", renameBuffer.data(), renameBuffer.size(),
                    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                const bool valid = fps::editor::validEntityName(renameBuffer.data());
                if (!valid) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
                    ImGui::TextUnformatted("Names are 1-64 characters without spaces.");
                    ImGui::PopStyleColor();
                }
                ImGui::BeginDisabled(!valid);
                if (ImGui::Button("Rename", {100, 0}) || (submitted && valid)) {
                    const std::string newName(renameBuffer.data());
                    applySceneEdit("Renamed actor", [&] {
                        if (!fps::editor::renameEntity(scene, selected, newName))
                            throw std::invalid_argument("invalid actor name");
                    });
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Cancel", {100, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            if (!requestedDataEdit.empty()) {
                const auto relative = requestedDataEdit;
                requestedDataEdit.clear();
                const auto absolute = assetBrowser.sourcePath(0) / relative;
                try {
                    if (fps::editor::gameplayAssetKind(relative)) {
                        auto existing = std::find_if(
                            gameplayEditors.begin(), gameplayEditors.end(),
                            [&](const auto &editor) { return editor.relative == relative; });
                        if (existing == gameplayEditors.end()) {
                            fps::editor::GameplayAssetEditor editor;
                            editor.openFile(absolute, relative);
                            if (editor.kind == fps::editor::GameplayAssetKind::ProjectSettings)
                                if (auto *settings = std::get_if<fps::scene::ProjectSettingsAsset>(
                                        &editor.value))
                                    if (settings->antiAliasingMethodMigrated &&
                                        scene.legacyAntiAliasing())
                                        settings->antiAliasingMethod =
                                            fps::scene::effectiveProjectAntiAliasingMethod(
                                                *settings, scene.legacyAntiAliasing());
                            gameplayEditors.push_back(std::move(editor));
                        } else {
                            existing->open = true;
                            ImGui::SetWindowFocus(
                                (std::string(fps::editor::gameplayAssetLabel(existing->kind)) +
                                 " - " + relative.generic_string() + "###gameplay-asset-" +
                                 relative.generic_string())
                                    .c_str());
                        }
                    } else if (relative.extension() == ".fpsuistyle") {
                        const auto existing = std::find_if(
                            uiStyleEditors.begin(), uiStyleEditors.end(),
                            [&](const auto &editor) { return editor.relative == relative; });
                        if (existing == uiStyleEditors.end()) {
                            fps::editor::UiStyleEditor editor;
                            editor.openFile(absolute, relative, assetBrowser.sourcePath(0));
                            uiStyleEditors.push_back(std::move(editor));
                        } else {
                            existing->open = true;
                        }
                    } else if (relative.extension() == ".fpsui") {
                        const auto existing = std::find_if(
                            widgetDesigners.begin(), widgetDesigners.end(),
                            [&](const auto &designer) {
                                return designer->document.id == relative.generic_string();
                            });
                        if (existing == widgetDesigners.end())
                            widgetDesigners.push_back(std::make_unique<fps::editor::WidgetDesigner>(
                                fps::editor::WidgetDocument::load(assetBrowser.sourcePath(0),
                                                                  relative)));
                        else
                            ImGui::SetWindowFocus(
                                ("Widget Blueprint - " + relative.generic_string() +
                                 "###widget-designer-" + relative.generic_string())
                                    .c_str());
                    } else if (relative.extension() == ".fpsbb") {
                        auto existing = std::find_if(
                            blackboardEditors.begin(), blackboardEditors.end(),
                            [&](const auto &editor) { return editor.relative == relative; });
                        if (existing == blackboardEditors.end()) {
                            fps::editor::BlackboardEditor editor;
                            editor.openFile(absolute, relative);
                            blackboardEditors.push_back(std::move(editor));
                        } else {
                            existing->open = true;
                            ImGui::SetWindowFocus(("Blackboard - " + relative.generic_string() +
                                                   "###blackboard-editor-" +
                                                   relative.generic_string())
                                                      .c_str());
                        }
                    } else if (relative.extension() == ".fpsbt") {
                        auto existing = std::find_if(
                            behaviorTreeEditors.begin(), behaviorTreeEditors.end(),
                            [&](const auto &editor) { return editor.relative == relative; });
                        if (existing == behaviorTreeEditors.end()) {
                            fps::editor::BehaviorTreeEditor editor;
                            editor.openFile(absolute, relative);
                            behaviorTreeEditors.push_back(std::move(editor));
                        } else {
                            existing->open = true;
                            ImGui::SetWindowFocus(("Behavior Tree - " + relative.generic_string() +
                                                   "###behavior-tree-editor-" +
                                                   relative.generic_string())
                                                      .c_str());
                        }
                    } else if (relative.extension() == ".fpstable")
                        dataTableEditor.openFile(absolute, relative);
                    else
                        gameplayTagEditor.openFile(absolute, relative);
                } catch (const std::exception &error) {
                    status = "Cannot open " + relative.generic_string() + ": " + error.what();
                }
            }
            const auto reloadEdited = [&](const std::filesystem::path &relative) {
                const auto &entries = assetBrowser.entries();
                for (std::size_t index = 0; index < entries.size(); ++index)
                    if (entries[index].source == 0 && entries[index].relativePath == relative) {
                        assetBrowser.reload(index);
                        break;
                    }
            };
            if (fps::editor::drawDataTableEditor(dataTableEditor, status))
                reloadEdited(dataTableEditor.relative);
            if (fps::editor::drawGameplayTagEditor(gameplayTagEditor, status))
                reloadEdited(gameplayTagEditor.relative);
            for (auto &editor : uiStyleEditors)
                if (fps::editor::drawUiStyleEditor(editor, status))
                    reloadEdited(editor.relative);
            std::erase_if(uiStyleEditors, [](const auto &editor) { return !editor.open; });
            fps::editor::assetCatalog().setRoot(assetBrowser.sourcePath(0));
            for (auto &editor : gameplayEditors) {
                if (fps::editor::drawGameplayAssetEditor(editor, status)) {
                    reloadEdited(editor.relative);
                    fps::editor::assetCatalog().invalidate();
                    if (editor.kind == fps::editor::GameplayAssetKind::ProjectSettings)
                        if (auto *settings =
                                std::get_if<fps::scene::ProjectSettingsAsset>(&editor.value)) {
                            settings->antiAliasingMethodMigrated = false;
                            scene.clearLegacyAntiAliasingMigration();
                            renderer.setAntiAliasingMethod(
                                settings->antiAliasingMethod ==
                                        fps::scene::ProjectAntiAliasingMethod::None
                                    ? fps::renderer::AntiAliasingMethod::Off
                                    : fps::renderer::AntiAliasingMethod::Fxaa);
                        }
                }
                // ADR 0054: unsaved Material edits preview live on every actor using it.
                if (editor.kind != fps::editor::GameplayAssetKind::Material)
                    continue;
                const auto *material = std::get_if<fps::scene::MaterialAsset>(&editor.value);
                const auto path = editor.relative.generic_string();
                if (editor.open && editor.dirty() && material &&
                    fps::scene::validate(*material).empty()) {
                    renderer.setMaterialPreview(path, *material);
                    editor.previewing = true;
                } else if (editor.previewing) {
                    renderer.setMaterialPreview(path, std::nullopt);
                    editor.previewing = false;
                }
            }
            std::erase_if(gameplayEditors, [](const auto &editor) { return !editor.open; });
            for (auto &editor : blackboardEditors)
                if (fps::editor::drawBlackboardEditor(editor, status))
                    reloadEdited(editor.relative);
            std::erase_if(blackboardEditors, [](const auto &editor) { return !editor.open; });
            const fps::ai::Blackboard *liveBlackboard = bot ? bot->blackboard() : nullptr;
            const fps::ai::BehaviorTreeDebugState *liveDebug = bot ? &bot->debug() : nullptr;
            for (auto &editor : behaviorTreeEditors)
                if (fps::editor::drawBehaviorTreeEditor(editor, status, liveBlackboard, liveDebug,
                                                        bot ? botEntityId : 0))
                    reloadEdited(editor.relative);
            std::erase_if(behaviorTreeEditors, [](const auto &editor) { return !editor.open; });
            if (!widgetDesigners.empty()) {
                if (!designerMeasureFont) {
                    const auto interPath = assetBrowser.sourcePath(0) / "fonts" / "Inter.ttf";
                    designerMeasureFont = std::make_shared<fps::ui::UiFont>(
                        std::filesystem::exists(interPath) ? interPath : std::filesystem::path{});
                }
                fps::editor::DesignerServices designerServices;
                designerServices.assetRoot = assetBrowser.sourcePath(0);
                designerServices.history = &history;
                designerServices.status = &status;
                designerServices.measureFont = designerMeasureFont;
                designerServices.previewFont = designerPreviewFont;
                for (auto &designer : widgetDesigners) {
                    if (fps::editor::drawWidgetDesigner(*designer, designerServices)) {
                        reloadEdited(designer->document.relative);
                        // Hot reload: a saved widget updates the running Play session (ADR 0063).
                        if (gameUi && gameUi->running())
                            gameUi->reloadWidget(designer->document.relative.generic_string());
                        if (!designer->document.asset.graph.empty()) {
                            (void)renderer.resourceManager().reloadGraph(
                                fps::resources::ResourceKind::VisualScript,
                                designer->document.asset.graph);
                            reloadEdited(designer->document.asset.graph);
                        }
                        fps::editor::assetCatalog().invalidate();
                    }
                    // Closing with unsaved changes keeps the window: save or revert first.
                    if (!designer->document.open && designer->document.dirty()) {
                        designer->document.open = true;
                        status = "Save or Revert " + designer->document.id + " before closing it";
                    }
                }
                std::erase_if(widgetDesigners,
                              [](const auto &designer) { return !designer->document.open; });
            }

            const fps::editor::Viewport viewport{viewportLeft, viewportTop, viewportWidth,
                                                 viewportHeight};
            fps::scene::Entity navigationEntity;
            if (const auto *entity = scene.find(selected)) {
                navigationEntity = *entity;
                navigationEntity.transform = scene.worldTransform(selected);
            }
            navigateViewport(
                window, camera, viewport, navigationEntity.id != 0 ? &navigationEntity : nullptr,
                navigation, wheel, deltaSeconds,
                !playing && viewportDrag.axis < 0 && !viewThroughStart,
                // An open popup (command palette, menus, dialogs) owns the pointer:
                // its scrolling and clicks must not also drive the viewport camera.
                pointerOverViewport && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId));
            const auto *keys = SDL_GetKeyboardState(nullptr);
            const auto pressed = [&](SDL_Scancode key) { return keys[key] && !previousKeys[key]; };
            if (testViewFrames > 0 || !testView.empty())
                ++testViewFrames;
            if (!testView.empty() && !playing && testViewFrames > 30) {
                const float viewAspect = viewportWidth / std::max(viewportHeight, 1.f);
                namespace nav = fps::editor::nav;
                if (testView == "ortho")
                    nav::enterOrthographic(camera, viewAspect);
                else if (testView == "persp")
                    nav::leaveOrthographic(camera, viewAspect);
                else if (testView == "camera")
                    toggleViewThroughStart();
                else {
                    const std::pair<const char *, std::pair<int, bool>> views[]{
                        {"top", {1, true}},   {"bottom", {1, false}}, {"front", {2, true}},
                        {"back", {2, false}}, {"right", {0, true}},   {"left", {0, false}}};
                    for (const auto &[name, axis] : views)
                        if (testView == name)
                            nav::alignView(camera, axis.first, axis.second, true, viewAspect);
                }
                testView.clear();
            }
            if (playing && pressed(SDL_SCANCODE_F9))
                togglePause();
            if (!playing && (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) &&
                pressed(SDL_SCANCODE_P) && window.input().focused() && !io.WantTextInput)
                startPlaying();
            if (!playing && navigation == 0 && viewportDrag.axis < 0 && pointerOverViewport &&
                window.input().focused() && !io.WantTextInput &&
                !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
                if (pressed(SDL_SCANCODE_Q))
                    selectionMode = true;
                if (pressed(SDL_SCANCODE_W)) {
                    activeTool = fps::editor::TransformTool::Move;
                    selectionMode = false;
                }
                if (pressed(SDL_SCANCODE_E)) {
                    activeTool = fps::editor::TransformTool::Rotate;
                    selectionMode = false;
                }
                if (pressed(SDL_SCANCODE_R)) {
                    activeTool = fps::editor::TransformTool::Scale;
                    selectionMode = false;
                }
                if (pressed(SDL_SCANCODE_W) || pressed(SDL_SCANCODE_E) || pressed(SDL_SCANCODE_R) ||
                    pressed(SDL_SCANCODE_Q)) {
                    std::cout << "editor event=tool-selected tool=" << static_cast<int>(activeTool)
                              << '\n'
                              << std::flush;
                }
                if (pressed(SDL_SCANCODE_F)) {
                    std::cout << "editor event=camera-framed entity=" << selected << '\n'
                              << std::flush;
                    frameSelection();
                }
                if (pressed(SDL_SCANCODE_P) && !keys[SDL_SCANCODE_LALT] &&
                    !keys[SDL_SCANCODE_RALT] && !keys[SDL_SCANCODE_LCTRL] &&
                    !keys[SDL_SCANCODE_RCTRL] && navigationSystem)
                    showNavigation = !showNavigation;
                // Numpad views (ADR 0062), as in other DCC tools: 1 front, 3 right, 7 top
                // (Ctrl = the opposite side), 5 perspective / orthographic, 0 Player Start.
                {
                    const bool ctrlHeld = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
                    const float viewAspect = viewportWidth / std::max(viewportHeight, 1.f);
                    const std::array<std::pair<SDL_Scancode, int>, 3> axisKeys{
                        {{SDL_SCANCODE_KP_1, 2}, {SDL_SCANCODE_KP_3, 0}, {SDL_SCANCODE_KP_7, 1}}};
                    for (const auto &[key, axis] : axisKeys)
                        if (pressed(key) && !viewThroughStart) {
                            fps::editor::nav::alignView(camera, axis, !ctrlHeld,
                                                        layoutSettings.autoOrthoOnAxisSnap,
                                                        viewAspect);
                            status = std::string("View: ") + fps::editor::nav::viewName(camera) +
                                     (camera.orthographic ? " Orthographic" : " Perspective");
                        }
                    if (pressed(SDL_SCANCODE_KP_5) && !viewThroughStart) {
                        if (camera.orthographic)
                            fps::editor::nav::leaveOrthographic(camera, viewAspect);
                        else
                            fps::editor::nav::enterOrthographic(camera, viewAspect);
                    }
                    if (pressed(SDL_SCANCODE_KP_0))
                        toggleViewThroughStart();
                }
                if (pressed(SDL_SCANCODE_X))
                    localSpace = !localSpace;
                if (pressed(SDL_SCANCODE_C))
                    snapStep = snapStep > 0 ? 0 : defaultSnapStep;
                if (pressed(SDL_SCANCODE_END))
                    dropSelectionToSurface();
            }
            // Undo/Redo works anywhere in edit mode, except while typing into a text field.
            if (!playing && navigation == 0 && viewportDrag.axis < 0 && appFocused &&
                !io.WantTextInput) {
                const bool ctrl = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
                const bool shift = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
                // Actor shortcuts stay with the level while the Blueprint editor is focused or
                // hovered, so Delete/F2/Ctrl+D never edit the scene from the Blueprint pane.
                const bool levelKeys =
                    window.input().focused() &&
                    !(blueprintDocument.open && (blueprintHostFocused || pointerOverBlueprint));
                if (levelKeys && ctrl && !shift && pressed(SDL_SCANCODE_D) && selected != 0)
                    duplicateRequested = true;
                if (levelKeys && ctrl && !shift && pressed(SDL_SCANCODE_C) && selected != 0)
                    copyRequested = true;
                if (levelKeys && ctrl && !shift && pressed(SDL_SCANCODE_V))
                    pasteRequested = true;
                if (levelKeys && !ctrl && pressed(SDL_SCANCODE_F2) && selected != 0)
                    renameRequested = true;
                if (ctrl && shift && pressed(SDL_SCANCODE_P)) {
                    commandPaletteFilter.fill('\0');
                    ImGui::OpenPopup("Command Palette");
                }
                if (ctrl && pressed(SDL_SCANCODE_O)) {
                    showFileDialog(keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]
                                       ? FileDialogPurpose::OpenScene
                                       : FileDialogPurpose::OpenProject,
                                   false);
                }
                if (ctrl && pressed(SDL_SCANCODE_S) &&
                    (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]))
                    showFileDialog(FileDialogPurpose::SaveSceneAs, true);
                if (ctrl && (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) &&
                    pressed(SDL_SCANCODE_N))
                    showFileDialog(FileDialogPurpose::CreateProject, true);
                if (ctrl && (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) &&
                    pressed(SDL_SCANCODE_A))
                    addActor();
                if (ctrl && pressed(SDL_SCANCODE_B) &&
                    (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) &&
                    blueprintDocument.open)
                    saveBlueprint();
                if (ctrl && pressed(SDL_SCANCODE_W) &&
                    (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) &&
                    blueprintDocument.open)
                    closeBlueprint();
                if (ctrl && pressed(SDL_SCANCODE_S) && !keys[SDL_SCANCODE_LSHIFT] &&
                    !keys[SDL_SCANCODE_RSHIFT])
                    saveScene();
                if (levelKeys && pressed(SDL_SCANCODE_DELETE) && selected != 0)
                    deleteSelection();
                if (ctrl && (pressed(SDL_SCANCODE_Z) || pressed(SDL_SCANCODE_Y))) {
                    const bool redo = pressed(SDL_SCANCODE_Y) || keys[SDL_SCANCODE_LSHIFT];
                    if (redo) {
                        redoScene();
                    } else {
                        undoScene();
                    }
                }
            }
            std::copy_n(keys, SDL_SCANCODE_COUNT, previousKeys.begin());
            // ADR 0050: icons of mesh-less actors, laid out once per frame for picking and drawing.
            std::vector<fps::scene::Entity> iconEntities;
            std::vector<fps::editor::ViewportIcon> viewportIcons;
            if (!playing && showIcons) {
                iconEntities = cachedResolvedEntities(scene);
                viewportIcons = fps::editor::layoutIcons(iconEntities, camera, viewport);
            }
            InteractOptions options{activeTool,          snapStep,
                                    localSpace,          !playing && navigation == 0,
                                    pointerOverViewport, window.input().focused(),
                                    selectionMode,       layoutSettings.surfaceSnap};
            options.icons = &viewportIcons;
            syncSelection();
            interactViewport(scene, selection, selected, camera, viewport, viewportDrag, history,
                             sceneDirty, options, resolvedNavigationEntities);
            // A quick right-click that did not fly the camera opens the actor (or empty-scene)
            // context menu; holding the right button still flies as before.
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                rightPressCamera = camera;
            if (!playing && pointerOverViewport && viewportDrag.axis < 0 &&
                !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
                ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
                io.MouseDownDurationPrev[ImGuiMouseButton_Right] < .35f &&
                io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16.f &&
                rightPressCamera.yaw == camera.yaw && rightPressCamera.pitch == camera.pitch &&
                rightPressCamera.position.x == camera.position.x &&
                rightPressCamera.position.y == camera.position.y &&
                rightPressCamera.position.z == camera.position.z) {
                const auto hit = fps::editor::pick(resolvedNavigationEntities(), camera, viewport,
                                                   {io.MousePos.x, io.MousePos.y});
                if (hit != 0) {
                    // Right-clicking a selected actor keeps the multi-selection.
                    if (selection.contains(hit))
                        selection.setPrimary(hit);
                    else
                        selection.selectOnly(hit);
                    selected = hit;
                    contextEntity = hit;
                    actorContextRequested = true;
                } else {
                    sceneContextRequested = true;
                }
            }

            ImGui::SetNextWindowPos({layout.inspector.x, layout.inspector.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.inspector.width, layout.inspector.height},
                                     ImGuiCond_Always);
            ImGui::Begin("Inspector", nullptr, fixedPanel);
            syncSelection();
            const std::string detailContext =
                selection.multiple() ? std::to_string(selection.size()) + " actors selected"
                : selected           ? "Actor"
                                     : "No selection";
            ui::panelHeader("Details", detailContext.c_str());
            const ImVec2 inspectorPosition = ImGui::GetWindowPos();
            ImGui::SetCursorScreenPos({inspectorPosition.x + 100, inspectorPosition.y + 1});
            for (const auto &document : documentHost.documents()) {
                const char *kindLabel =
                    document.kind == fps::editor::AssetEditorKind::Scene ? "Scene" : "Blueprint";
                const std::string tabLabel = kindLabel + std::string(document.dirty ? " *" : "");
                const auto *active = documentHost.active();
                const bool current = active && active->id == document.id;
                if (ui::dockTab(tabLabel.c_str(), current, current)) {
                    documentHost.activate(document.id);
                    // The Blueprint document lives in its own host; its tab brings it forward.
                    if (document.kind == fps::editor::AssetEditorKind::Blueprint)
                        blueprintHostFocusRequested = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", document.label.c_str());
                ImGui::SameLine();
            }
            ImGui::SetCursorScreenPos(
                {inspectorPosition.x + ImGui::GetStyle().WindowPadding.x,
                 inspectorPosition.y + fps::editor::ui::metric::panelHeader + 8});
            ui::searchField("##inspector-search", "Search properties", inspectorFilter);
            ImGui::Dummy({0, 2});
            // The property list spans the panel edge to edge so section headers and the scrollbar
            // sit flush with the panel, and everything is clipped to the scroll region.
            // Inset by the 1 px left seam: child windows paint over their parent's edges.
            ImGui::SetCursorPosX(1);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {9, 0});
            ImGui::BeginChild("Inspector Properties", {ImGui::GetWindowWidth() - 1, 0},
                              ImGuiChildFlags_AlwaysUseWindowPadding);
            ImGui::PopStyleVar();
            ImGui::BeginDisabled(playing);
            const auto inspectorFrameScene = scene;
            const auto inspectorFrameBlueprint = blueprintDocument.blueprint;
            bool inspectorChanged = false;
            bool blueprintChanged = false;
            {
                // Nothing selected: the Inspector edits the level's World Settings.
                if (!scene.find(selected)) {
                    const float worldLabelWidth =
                        ui::propertyLabelWidth(ImGui::GetContentRegionAvail().x);
                    const bool showGameplay = !inspectorFilter.IsActive() ||
                                              inspectorFilter.PassFilter("World") ||
                                              inspectorFilter.PassFilter("Game Mode") ||
                                              inspectorFilter.PassFilter("Player Start");
                    if (showGameplay && ui::section("World Settings  /  Gameplay")) {
                        auto &overridePath = scene.world().gameModeOverride;
                        ui::propertyLabel("Game Mode Override", worldLabelWidth);
                        if (fps::editor::assetPicker("##world-game-mode", overridePath,
                                                     ".fpsgamemode", "(Project Default)"))
                            inspectorChanged = true;
                        ImGui::TextDisabled("Empty uses the Game Mode set in Project Settings.");
                    }
                    const bool showLighting =
                        !inspectorFilter.IsActive() || inspectorFilter.PassFilter("World") ||
                        inspectorFilter.PassFilter("Lighting") ||
                        inspectorFilter.PassFilter("Sun") || inspectorFilter.PassFilter("Shadow") ||
                        inspectorFilter.PassFilter("Sky");
                    if (showLighting && ui::section("World Settings  /  Lighting")) {
                        auto &light = scene.world().lighting;
                        const fps::scene::WorldLighting lightDefaults{};
                        const auto vector = [](fps::core::Vec3 value) {
                            return std::array<float, 3>{value.x, value.y, value.z};
                        };
                        const auto field = [&](const char *label, const char *id, auto &value,
                                               const auto &defaults, float speed, float minimum,
                                               float maximum, const char *format) {
                            auto edited = vector(value);
                            const auto reset = vector(defaults);
                            ui::propertyLabel(label, worldLabelWidth);
                            if (!ui::vectorField(id, edited.data(), reset.data(), speed, minimum,
                                                 maximum, format))
                                return false;
                            value = {edited[0], edited[1], edited[2]};
                            return true;
                        };
                        if (field("Sun Direction", "##world-sun-direction", light.sunDirection,
                                  lightDefaults.sunDirection, .005f, -1, 1, "%.3f")) {
                            const auto &direction = light.sunDirection;
                            const float length =
                                std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                          direction.z * direction.z);
                            if (length > .001f) {
                                light.sunDirection = {direction.x / length, direction.y / length,
                                                      direction.z / length};
                                inspectorChanged = true;
                            } else {
                                light.sunDirection = lightDefaults.sunDirection;
                                status = "Sun Direction must not be zero.";
                            }
                        }
                        if (field("Sun Color", "##world-sun-color", light.sunColor,
                                  lightDefaults.sunColor, .01f, 0, 4, "%.2f"))
                            inspectorChanged = true;
                        ui::propertyLabel("Sun Intensity", worldLabelWidth);
                        if (ui::dragFloat("##world-sun-intensity", &light.sunIntensity,
                                          lightDefaults.sunIntensity, .01f, 0, 16, "%.2f",
                                          ImGuiSliderFlags_AlwaysClamp))
                            inspectorChanged = true;
                        if (field("Sky Ambient", "##world-sky-ambient", light.skyAmbient,
                                  lightDefaults.skyAmbient, .01f, 0, 4, "%.2f"))
                            inspectorChanged = true;
                        if (field("Ground Ambient", "##world-ground-ambient", light.groundAmbient,
                                  lightDefaults.groundAmbient, .01f, 0, 4, "%.2f"))
                            inspectorChanged = true;
                        if (field("Horizon Color", "##world-horizon", light.horizonColor,
                                  lightDefaults.horizonColor, .01f, 0, 4, "%.2f"))
                            inspectorChanged = true;
                        if (field("Zenith Color", "##world-zenith", light.zenithColor,
                                  lightDefaults.zenithColor, .01f, 0, 4, "%.2f"))
                            inspectorChanged = true;
                        ui::propertyLabel("Cast Shadows", worldLabelWidth);
                        if (ImGui::Checkbox("##world-cast-shadows", &light.castShadows))
                            inspectorChanged = true;
                        if (ImGui::Button("Reset Lighting",
                                          {ImGui::GetContentRegionAvail().x, 26}) &&
                            !(light == lightDefaults)) {
                            light = lightDefaults;
                            inspectorChanged = true;
                        }
                        ImGui::TextDisabled("2048 px sun map; changes are saved with the scene.");
                    }
                    const bool showPhysics =
                        !inspectorFilter.IsActive() || inspectorFilter.PassFilter("World") ||
                        inspectorFilter.PassFilter("Physics") ||
                        inspectorFilter.PassFilter("Gravity") || inspectorFilter.PassFilter("Air");
                    if (showPhysics && ui::section("World Settings  /  Physics")) {
                        // ADR 0039: level gravity and air density for simulated bodies.
                        auto &physics = scene.world().physics;
                        const fps::scene::WorldPhysics physicsDefaults{};
                        ui::propertyLabel("Gravity", worldLabelWidth);
                        if (ui::dragFloat("##world-gravity", &physics.gravity,
                                          physicsDefaults.gravity, .05f, -100, 100, "%.2f m/s2",
                                          ImGuiSliderFlags_AlwaysClamp,
                                          "Vertical acceleration for Dynamic bodies (-100..100). "
                                          "-9.81 = Earth, -1.62 = Moon, 0 = zero-g, positive = "
                                          "up. The player keeps its own tuned gravity."))
                            inspectorChanged = true;
                        ui::propertyLabel("Air Density", worldLabelWidth);
                        if (ui::dragFloat("##world-air-density", &physics.airDensity,
                                          physicsDefaults.airDensity, .01f, 0, 2000, "%.3f kg/m3",
                                          ImGuiSliderFlags_AlwaysClamp |
                                              ImGuiSliderFlags_Logarithmic,
                                          "Fluid density for air drag (kg/m^3): 0 = vacuum, "
                                          "1.225 = air, ~1000 = water. Only bodies with a Drag "
                                          "Coefficient above 0 feel it."))
                            inspectorChanged = true;
                        if (ImGui::Button("Reset Physics",
                                          {ImGui::GetContentRegionAvail().x, 26}) &&
                            !(physics == physicsDefaults)) {
                            physics = physicsDefaults;
                            inspectorChanged = true;
                        }
                    }
                }
                // Multi-selection (ADR 0042): the primary's fields are drawn, limited to what every
                // selected actor shares; differing values show as mixed, and the fields edited on
                // the primary are copied to the others after the panel is drawn.
                const bool multi = selection.multiple();
                std::vector<const fps::scene::Entity *> selectedEntities;
                for (const auto id : selection.ids())
                    if (const auto *member = scene.find(id))
                        selectedEntities.push_back(member);
                const auto shared = fps::editor::sharedSections(selectedEntities);
                const auto mixed =
                    multi ? fps::editor::mixedFields(selectedEntities) : fps::editor::EntityMixed{};
                // Axes written this frame, even to the primary's current value (Alt+click reset
                // or typing on a mixed axis), so they still reach every selected actor.
                fps::editor::TransformWrites transformWrites;
                if (auto *entity = scene.find(selected)) {
                    // Changing viewport selection must not reuse another actor's active text
                    // buffer.
                    ImGui::PushID(std::to_string(entity->id).c_str());
                    const float labelWidth =
                        ui::propertyLabelWidth(ImGui::GetContentRegionAvail().x);
                    const auto fieldLabel = [&](const char *label) {
                        ui::propertyLabel(label, labelWidth);
                    };
                    const bool showActor =
                        !inspectorFilter.IsActive() || inspectorFilter.PassFilter("Actor") ||
                        inspectorFilter.PassFilter("Name") || inspectorFilter.PassFilter("Parent");
                    if (multi && showActor && ui::section("Actor")) {
                        fieldLabel("Selection");
                        ImGui::TextDisabled("%zu actors selected", selection.size());
                        fieldLabel("Primary");
                        ImGui::TextDisabled("%s  #%llu", entity->name.c_str(),
                                            static_cast<unsigned long long>(entity->id));
                    } else if (showActor && ui::section("Actor")) {
                        fieldLabel("Name");
                        char name[64];
                        std::snprintf(name, sizeof(name), "%s", entity->name.c_str());
                        if (ImGui::InputText("##Name", name, sizeof(name),
                                             ImGuiInputTextFlags_EnterReturnsTrue)) {
                            const std::string editedName(name);
                            const bool valid = !editedName.empty() && editedName.size() <= 64 &&
                                               std::none_of(editedName.begin(), editedName.end(),
                                                            [](unsigned char character) {
                                                                return std::isspace(character) != 0;
                                                            });
                            if (valid) {
                                entity->name = editedName;
                                inspectorChanged = true;
                            } else {
                                status = "Actor names must be 1-63 non-whitespace characters.";
                            }
                        }
                        fieldLabel("Type");
                        const char *type =
                            entity->postProcessVolume ? "Post Process Volume"
                            : entity->gameObject      ? "Game Object Instance"
                            : fps::scene::builtinShapeFromReference(entity->meshAsset)
                                ? "Primitive Actor"
                                : "Static Mesh Actor";
                        ImGui::TextDisabled("%s  #%llu", type,
                                            static_cast<unsigned long long>(entity->id));
                        if (entity->gameObject) {
                            fieldLabel("Blueprint");
                            if (ImGui::Button("Edit Blueprint##actor-header", {-1, 0}))
                                editBlueprint(entity->gameObject->blueprintResource, std::nullopt);
                            ImGui::SetItemTooltip("Open %s in the Blueprint editor. Changes there "
                                                  "reach every instance.",
                                                  entity->gameObject->blueprintResource.c_str());
                        }
                        const auto *parent = scene.find(entity->parent);
                        const auto parentLabel =
                            parent ? parent->name + " #" + std::to_string(parent->id)
                                   : std::string("None (root)");
                        fieldLabel("Parent");
                        if (ui::beginCombo("##parent", parentLabel.c_str())) {
                            const auto reparent = [&](std::uint64_t parentId) {
                                finishInspectorTransaction();
                                const auto before = scene;
                                try {
                                    scene.setParent(entity->id, parentId);
                                    history.recordScene(before);
                                    sceneDirty = true;
                                    status = "Parent changed; world pose preserved";
                                    std::cout << "editor event=parent-changed entity=" << entity->id
                                              << " parent=" << parentId << '\n'
                                              << std::flush;
                                } catch (const std::exception &error) {
                                    status = std::string("Parent change failed: ") + error.what();
                                }
                            };
                            if (ImGui::Selectable("None (root)", entity->parent == 0)) {
                                reparent(0);
                            }
                            for (const auto &candidate : scene.entities()) {
                                if (candidate.id == entity->id) {
                                    continue;
                                }
                                const auto label =
                                    candidate.name + " #" + std::to_string(candidate.id);
                                if (ImGui::Selectable(label.c_str(),
                                                      candidate.id == entity->parent)) {
                                    reparent(candidate.id);
                                }
                            }
                            ImGui::EndCombo();
                        }
                    }
                    const bool showTransform = !inspectorFilter.IsActive() ||
                                               inspectorFilter.PassFilter("Transform") ||
                                               inspectorFilter.PassFilter("Location") ||
                                               inspectorFilter.PassFilter("Rotation") ||
                                               inspectorFilter.PassFilter("Scale");
                    if (showTransform && ui::section("Transform")) {
                        const auto beforeTransform = entity->transform;
                        // Alt+click resets an axis to the default-constructed transform.
                        const fps::scene::Transform defaultTransform{};
                        const auto defaultAngles =
                            fps::editor::scale(defaultTransform.rotation, 57.2957795f);
                        fieldLabel("Location");
                        bool transformEdited =
                            ui::vectorField("location", &entity->transform.position.x,
                                            &defaultTransform.position.x, 0.05f, 0, 0, "%.3f",
                                            mixed.position.data(), transformWrites.position.data());
                        auto angles = fps::editor::scale(entity->transform.rotation, 57.2957795f);
                        fieldLabel("Rotation");
                        if (ui::vectorField("rotation", &angles.x, &defaultAngles.x, .5f, 0, 0,
                                            "%.2f", mixed.rotation.data(),
                                            transformWrites.rotation.data())) {
                            // Only the written axis changes, so the degree round trip never
                            // rewrites the other axes (and never leaks into a multi-edit).
                            for (int axis = 0; axis < 3; ++axis)
                                if (transformWrites.rotation[axis])
                                    (&entity->transform.rotation.x)[axis] =
                                        (&angles.x)[axis] * .0174532925f;
                            transformEdited = true;
                        }
                        fieldLabel("Scale");
                        transformEdited |= ui::vectorField(
                            "scale", &entity->transform.scale.x, &defaultTransform.scale.x, 0.05f,
                            0.01f, 1000, "%.3f", mixed.scale.data(), transformWrites.scale.data());
                        const auto editedTransform = entity->transform;
                        entity->transform = beforeTransform;
                        if (transformEdited) {
                            try {
                                scene.setLocalTransform(entity->id, editedTransform);
                                inspectorChanged = true;
                            } catch (const std::exception &error) {
                                status = std::string("Transform edit failed: ") + error.what();
                            }
                        }
                    }
                    const bool showRendering =
                        !inspectorFilter.IsActive() || inspectorFilter.PassFilter("Rendering") ||
                        inspectorFilter.PassFilter("Material") ||
                        inspectorFilter.PassFilter("Tint") ||
                        inspectorFilter.PassFilter("Texture") || inspectorFilter.PassFilter("Mesh");
                    if (shared.rendering && showRendering && ui::section("Rendering")) {
                        fieldLabel("Static Mesh");
                        // ADR 0040: built-in shapes plus the actor's current project mesh.
                        const auto shapeLabel = [](fps::scene::BuiltinShape shape) {
                            auto label = std::string(fps::scene::builtinShapeName(shape));
                            label[0] = static_cast<char>(
                                std::toupper(static_cast<unsigned char>(label[0])));
                            return label + " (built-in)";
                        };
                        const auto currentShape =
                            fps::scene::builtinShapeFromReference(entity->meshAsset);
                        const auto currentMeshLabel = mixed.meshAsset
                                                          ? std::string(fps::editor::mixedValueText)
                                                      : currentShape ? shapeLabel(*currentShape)
                                                                     : entity->meshAsset;
                        if (ui::beginCombo("##static-mesh", currentMeshLabel.c_str())) {
                            for (const auto shape : fps::scene::builtinShapes) {
                                if (ImGui::Selectable(shapeLabel(shape).c_str(),
                                                      currentShape == shape) &&
                                    currentShape != shape) {
                                    // Legacy empty stays the cube; an explicit pick is stored
                                    // as its builtin id.
                                    entity->meshAsset =
                                        std::string(fps::scene::builtinShapeReference(shape));
                                    inspectorChanged = true;
                                }
                            }
                            if (!currentShape) {
                                ImGui::Separator();
                                ImGui::Selectable(entity->meshAsset.c_str(), true);
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::SetItemTooltip("Mesh drawn for this actor. Project meshes are "
                                              "assigned by dragging a model from the Content "
                                              "Browser. The collider is edited separately.");
                        fieldLabel("Tint");
                        if (ImGui::ColorEdit4("##tint", entity->tint.data(),
                                              ImGuiColorEditFlags_NoInputs))
                            inspectorChanged = true;
                        if (mixed.tint) {
                            ImGui::SameLine();
                            ImGui::TextDisabled("%s  (mixed)", fps::editor::mixedValueText);
                        }
                        fieldLabel("Material");
                        // Blueprint instances render their Blueprint's mesh material.
                        if (entity->gameObject) {
                            ImGui::TextDisabled("%s (Blueprint)",
                                                entity->materialAsset.empty()
                                                    ? "Engine Default"
                                                    : entity->materialAsset.c_str());
                        } else if (fps::editor::assetPicker(
                                       "##render-material", entity->materialAsset, ".fpsmat",
                                       "(Engine Default)", mixed.materialAsset)) {
                            inspectorChanged = true;
                        }
                        ImGui::SetItemTooltip("Material asset (.fpsmat, ADR 0054): base colour, "
                                              "roughness, metallic, emissive and opacity. The "
                                              "texture below overrides its Base Color texture.");
                        fieldLabel("Texture");
                        ImGui::TextWrapped("%s", entity->textureAsset.empty()
                                                     ? "assets/checker.bmp"
                                                     : entity->textureAsset.c_str());
                    }
                    const bool showPhysics = !inspectorFilter.IsActive() ||
                                             inspectorFilter.PassFilter("Physics") ||
                                             inspectorFilter.PassFilter("Collision") ||
                                             inspectorFilter.PassFilter("Shape") ||
                                             inspectorFilter.PassFilter("Motion") ||
                                             inspectorFilter.PassFilter("Channel") ||
                                             inspectorFilter.PassFilter("Friction") ||
                                             inspectorFilter.PassFilter("Material") ||
                                             inspectorFilter.PassFilter("Mass") ||
                                             inspectorFilter.PassFilter("Damping") ||
                                             inspectorFilter.PassFilter("Gravity") ||
                                             inspectorFilter.PassFilter("Drag") ||
                                             inspectorFilter.PassFilter("Velocity");
                    if (shared.collision && showPhysics && ui::section("Collision")) {
                        if (drawCollisionFields(entity->collider, labelWidth, true,
                                                fps::physics::automaticBodyMass(*entity),
                                                multi ? &mixed.collider : nullptr))
                            inspectorChanged = true;
                        ImGui::TextDisabled("%s", entity->collider.shape ==
                                                          fps::scene::ColliderShape::None
                                                      ? "No collider"
                                                      : "Collider uses authored entity bounds.");
                    }
                    // ADR 0049: a Blueprint instance edits its inherited Collider in place. An
                    // edited field becomes an instance override (override color + reset arrow);
                    // every other field keeps following the Blueprint.
                    if (entity->gameObject && shared.gameObject && showPhysics &&
                        ui::section("Collision")) {
                        const auto blueprintPath = entity->gameObject->blueprintResource;
                        const auto inheritedCollider = [&](const fps::scene::Entity &instance)
                            -> std::optional<fps::scene::ColliderComponent> {
                            try {
                                for (const auto &component :
                                     fps::scene::loadGameObjectBlueprint(
                                         renderer.resourceManager(),
                                         instance.gameObject->blueprintResource)
                                         .components)
                                    if (const auto *value =
                                            std::get_if<fps::scene::ColliderComponent>(&component))
                                        return *value;
                            } catch (const std::exception &) {
                                // The Game Object Instance section reports Blueprint errors.
                            }
                            return std::nullopt;
                        };
                        // Overrides as edited, folding the ADR 0048 instance material record in.
                        const auto instanceOverrides = [](const fps::scene::Entity &instance) {
                            auto overrides = instance.gameObject->overrides.collider;
                            if (!instance.collider.physicalMaterial.empty() &&
                                !(overrides.fields & fps::scene::ColliderFieldPhysicalMaterial)) {
                                fps::scene::ColliderComponent legacy;
                                legacy.physicalMaterial = instance.collider.physicalMaterial;
                                overrides.set(fps::scene::ColliderFieldPhysicalMaterial, legacy);
                            }
                            return overrides;
                        };
                        const auto colliderIndex =
                            fps::scene::GameObjectComponent{fps::scene::ColliderComponent{}}
                                .index();
                        const auto base = inheritedCollider(*entity);
                        if (!base) {
                            ImGui::TextWrapped("The Blueprint has no Collider, so this instance "
                                               "does not collide. Add one in the Blueprint.");
                            if (ImGui::Button("Edit Blueprint: Add Collider##collision-edit",
                                              {-1, 0}))
                                editBlueprint(blueprintPath, colliderIndex);
                        } else {
                            auto overrides = instanceOverrides(*entity);
                            auto edited = *base;
                            overrides.applyTo(edited);
                            std::uint32_t fields = overrides.fields;
                            if (ImGui::SmallButton("Edit Blueprint##collision-edit"))
                                editBlueprint(blueprintPath, colliderIndex);
                            ImGui::SetItemTooltip("Open %s in the Blueprint editor at its "
                                                  "Collider.",
                                                  blueprintPath.c_str());
                            ImGui::SameLine();
                            bool resetAll = false;
                            ImGui::BeginDisabled(fields == 0);
                            if (ImGui::SmallButton("Reset all to Blueprint##collision")) {
                                fields = 0;
                                resetAll = true;
                            }
                            ImGui::EndDisabled();
                            if (fields != 0) {
                                ImGui::SameLine();
                                ImGui::PushStyleColor(ImGuiCol_Text,
                                                      ui::color::vec(ui::color::warning));
                                ImGui::Text("%d overridden", std::popcount(fields));
                                ImGui::PopStyleColor();
                            }
                            fps::editor::ColliderMixed instanceMixed;
                            if (multi) {
                                std::vector<fps::scene::ColliderComponent> effective;
                                for (const auto *other : selectedEntities) {
                                    auto value = *base;
                                    instanceOverrides(*other).applyTo(value);
                                    effective.push_back(value);
                                }
                                instanceMixed = fps::editor::colliderMixed(effective);
                            }
                            std::optional<float> automaticMass;
                            try {
                                automaticMass = fps::physics::automaticBodyMass(
                                    fps::scene::resolveGameObjectInstance(
                                        renderer.resourceManager(), *entity)
                                        .entity);
                            } catch (const std::exception &) {
                            }
                            const bool edits =
                                drawCollisionFields(edited, labelWidth, true, automaticMass,
                                                    multi ? &instanceMixed : nullptr, &fields);
                            if (edits || resetAll) {
                                fps::scene::ColliderComponentOverrides next;
                                next.fields = fields;
                                next.values = edited;
                                next.normalize();
                                entity->gameObject->overrides.collider = next;
                                entity->collider.physicalMaterial.clear(); // folded in above
                                inspectorChanged = true;
                            }
                            ImGui::TextDisabled("Highlighted fields override the Blueprint; the "
                                                "arrow resets one.");
                        }
                    }
                    const bool showGameplay = !inspectorFilter.IsActive() ||
                                              inspectorFilter.PassFilter("Gameplay") ||
                                              inspectorFilter.PassFilter("Target");
                    if (showGameplay && ui::section("Gameplay")) {
                        fieldLabel("Target Id");
                        int targetId = static_cast<int>(entity->collider.target);
                        if (mixed.target)
                            ImGui::SetNextItemWidth(-64);
                        const bool targetEdited = ImGui::InputInt("##target-id", &targetId, 0, 0);
                        if (mixed.target) {
                            ImGui::SameLine();
                            ImGui::TextDisabled("(mixed)");
                        }
                        if (targetEdited && targetId >= 0) {
                            entity->collider.target = static_cast<std::uint32_t>(targetId);
                            entity->target =
                                entity->collider.target; // keep the legacy mirror in sync
                            inspectorChanged = true;
                            if (entity->collider.target != 0) {
                                entity->collider.queryEnabled = true;
                            }
                        }
                    }
                    const bool showMaterial = !inspectorFilter.IsActive() ||
                                              inspectorFilter.PassFilter("Physical Material") ||
                                              inspectorFilter.PassFilter("Surface") ||
                                              inspectorFilter.PassFilter("Material");
                    // Instances of different Blueprints share no Collision section, but may
                    // still set one physical material together (ADR 0048 record).
                    if (shared.physicalMaterial && entity->gameObject && !shared.gameObject &&
                        showMaterial && ui::section("Physical Material")) {
                        fieldLabel("Override");
                        if (fps::editor::assetPicker("##instance-physical-material",
                                                     entity->collider.physicalMaterial,
                                                     ".fpsphysmat", "(Blueprint material)",
                                                     mixed.collider.physicalMaterial))
                            inspectorChanged = true;
                        ImGui::SetItemTooltip("Empty: use the Blueprint collider's material (or "
                                              "the project default).");
                    }
                    const bool showDestruction =
                        !inspectorFilter.IsActive() || inspectorFilter.PassFilter("Destructible") ||
                        inspectorFilter.PassFilter("Destruction") ||
                        inspectorFilter.PassFilter("Fracture") ||
                        inspectorFilter.PassFilter("Debris") ||
                        inspectorFilter.PassFilter("Glass") || inspectorFilter.PassFilter("Wood") ||
                        inspectorFilter.PassFilter("Concrete");
                    if (shared.destructible && showDestruction && ui::section("Destructible")) {
                        // ADR 0047: plain actors own their settings; Blueprint instances inherit
                        // the Blueprint's DestructibleComponent unless they override it.
                        std::optional<fps::scene::DestructibleComponent> inherited;
                        if (entity->gameObject) {
                            try {
                                for (const auto &component :
                                     fps::scene::loadGameObjectBlueprint(
                                         renderer.resourceManager(),
                                         entity->gameObject->blueprintResource)
                                         .components)
                                    if (const auto *value =
                                            std::get_if<fps::scene::DestructibleComponent>(
                                                &component))
                                        inherited = *value;
                            } catch (const std::exception &) {
                                // The Game Object Instance section reports Blueprint errors.
                            }
                        }
                        bool own = entity->destructible.has_value();
                        fieldLabel(entity->gameObject ? "Override" : "Destructible");
                        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed.destructible.present);
                        if (ImGui::Checkbox("##destructible-own", &own)) {
                            if (own) {
                                auto initial =
                                    inherited.value_or(fps::scene::DestructibleComponent{});
                                if (initial.preset.empty()) {
                                    const auto &presets =
                                        fps::editor::assetCatalog().files(".fpsdestruct");
                                    if (!presets.empty())
                                        initial.preset = presets.front();
                                }
                                entity->destructible = initial;
                            } else
                                entity->destructible.reset();
                            inspectorChanged = true;
                        }
                        ImGui::PopItemFlag();
                        ImGui::SetItemTooltip(
                            entity->gameObject
                                ? "Checked: this instance uses its own destruction settings "
                                  "instead of the Blueprint's."
                                : "Checked: the actor breaks into physics fragments in Play.");
                        if (entity->destructible) {
                            if (drawDestructibleFields(*entity->destructible, labelWidth, true,
                                                       multi ? &mixed.destructible : nullptr))
                                inspectorChanged = true;
                        } else if (inherited) {
                            auto view = *inherited;
                            (void)drawDestructibleFields(view, labelWidth, false);
                            ImGui::TextDisabled("Inherited from the Blueprint.");
                        } else {
                            ImGui::TextDisabled("Not destructible.");
                        }
                    }
                    const bool showExplosive = !inspectorFilter.IsActive() ||
                                               inspectorFilter.PassFilter("Explosive") ||
                                               inspectorFilter.PassFilter("Explosion");
                    if (shared.explosive && showExplosive && ui::section("Explosive", false)) {
                        // ADR 0048: same inherit/override rule as Destructible.
                        std::optional<fps::scene::ExplosiveComponent> inherited;
                        if (entity->gameObject) {
                            try {
                                for (const auto &component :
                                     fps::scene::loadGameObjectBlueprint(
                                         renderer.resourceManager(),
                                         entity->gameObject->blueprintResource)
                                         .components)
                                    if (const auto *value =
                                            std::get_if<fps::scene::ExplosiveComponent>(&component))
                                        inherited = *value;
                            } catch (const std::exception &) {
                            }
                        }
                        bool own = entity->explosive.has_value();
                        fieldLabel(entity->gameObject ? "Override" : "Explosive");
                        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed.explosive.present);
                        if (ImGui::Checkbox("##explosive-own", &own)) {
                            if (own)
                                entity->explosive =
                                    inherited.value_or(fps::scene::ExplosiveComponent{});
                            else
                                entity->explosive.reset();
                            inspectorChanged = true;
                        }
                        ImGui::PopItemFlag();
                        ImGui::SetItemTooltip("Checked: this actor explodes when its destructible "
                                              "is destroyed (needs a Destructible).");
                        if (entity->explosive) {
                            if (drawExplosiveFields(*entity->explosive, labelWidth, true,
                                                    multi ? &mixed.explosive : nullptr))
                                inspectorChanged = true;
                        } else if (inherited) {
                            auto view = *inherited;
                            (void)drawExplosiveFields(view, labelWidth, false);
                            ImGui::TextDisabled("Inherited from the Blueprint.");
                        } else {
                            ImGui::TextDisabled("Not explosive.");
                        }
                    }
                    // ADR 0050: Light and Sound Emitter settings, with the Destructible/Explosive
                    // inherit/override rule for Blueprint instances.
                    const auto inheritedComponent = [&](auto tag) {
                        using T = decltype(tag);
                        std::optional<T> inherited;
                        if (entity->gameObject) {
                            try {
                                for (const auto &component :
                                     fps::scene::loadGameObjectBlueprint(
                                         renderer.resourceManager(),
                                         entity->gameObject->blueprintResource)
                                         .components)
                                    if (const auto *value = std::get_if<T>(&component))
                                        inherited = *value;
                            } catch (const std::exception &) {
                            }
                        }
                        return inherited;
                    };
                    const bool showLight = !inspectorFilter.IsActive() ||
                                           inspectorFilter.PassFilter("Light") ||
                                           inspectorFilter.PassFilter("Intensity");
                    const auto inheritedLight =
                        showLight ? inheritedComponent(fps::scene::LightComponent{})
                                  : std::optional<fps::scene::LightComponent>{};
                    if (shared.light && showLight &&
                        ui::section("Light", entity->light.has_value() || inheritedLight)) {
                        bool own = entity->light.has_value();
                        fieldLabel(entity->gameObject ? "Override" : "Light");
                        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed.light.present);
                        if (ImGui::Checkbox("##light-own", &own)) {
                            if (own)
                                entity->light = inheritedLight.value_or(
                                    fps::editor::defaultLight(fps::scene::LightType::Point));
                            else
                                entity->light.reset();
                            inspectorChanged = true;
                        }
                        ImGui::PopItemFlag();
                        ImGui::SetItemTooltip(entity->gameObject
                                                  ? "Checked: this instance uses its own light "
                                                    "instead of the Blueprint's."
                                                  : "Checked: this actor emits light.");
                        if (entity->light) {
                            const auto warning = lightActorWarnings.find(entity->id);
                            if (drawLightFields(*entity->light, labelWidth, true,
                                                multi ? &mixed.light : nullptr,
                                                warning == lightActorWarnings.end()
                                                    ? nullptr
                                                    : &warning->second))
                                inspectorChanged = true;
                        } else if (inheritedLight) {
                            auto view = *inheritedLight;
                            const auto warning = lightActorWarnings.find(entity->id);
                            (void)drawLightFields(
                                view, labelWidth, false, nullptr,
                                warning == lightActorWarnings.end() ? nullptr : &warning->second);
                            ImGui::TextDisabled("Inherited from the Blueprint.");
                            if (ImGui::SmallButton("Edit Blueprint##inherited-light"))
                                editBlueprint(
                                    entity->gameObject->blueprintResource,
                                    fps::scene::GameObjectComponent{fps::scene::LightComponent{}}
                                        .index());
                        } else {
                            ImGui::TextDisabled("No light.");
                        }
                    }
                    const bool showAudio = !inspectorFilter.IsActive() ||
                                           inspectorFilter.PassFilter("Audio") ||
                                           inspectorFilter.PassFilter("Sound");
                    const auto inheritedAudio =
                        showAudio ? inheritedComponent(fps::scene::AudioEmitterComponent{})
                                  : std::optional<fps::scene::AudioEmitterComponent>{};
                    if (shared.audio && showAudio &&
                        ui::section("Sound Emitter", entity->audio.has_value() || inheritedAudio)) {
                        bool own = entity->audio.has_value();
                        fieldLabel(entity->gameObject ? "Override" : "Sound Emitter");
                        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed.audio.present);
                        if (ImGui::Checkbox("##audio-own", &own)) {
                            if (own) {
                                fps::scene::AudioEmitterComponent initial;
                                initial.loop = true;
                                initial.maximumDistance = 20;
                                entity->audio = inheritedAudio.value_or(initial);
                            } else
                                entity->audio.reset();
                            inspectorChanged = true;
                        }
                        ImGui::PopItemFlag();
                        ImGui::SetItemTooltip(entity->gameObject
                                                  ? "Checked: this instance uses its own sound "
                                                    "settings instead of the Blueprint's."
                                                  : "Checked: this actor plays a spatial sound "
                                                    "in Play.");
                        if (entity->audio) {
                            if (drawAudioFields(*entity->audio, labelWidth, true,
                                                multi ? &mixed.audio : nullptr))
                                inspectorChanged = true;
                        } else if (inheritedAudio) {
                            auto view = *inheritedAudio;
                            (void)drawAudioFields(view, labelWidth, false);
                            ImGui::TextDisabled("Inherited from the Blueprint.");
                            if (ImGui::SmallButton("Edit Blueprint##inherited-audio"))
                                editBlueprint(entity->gameObject->blueprintResource,
                                              fps::scene::GameObjectComponent{
                                                  fps::scene::AudioEmitterComponent{}}
                                                  .index());
                        } else {
                            ImGui::TextDisabled("No sound.");
                        }
                    }
                    const bool showPostProcessVolume =
                        !inspectorFilter.IsActive() ||
                        inspectorFilter.PassFilter("Post Process Volume") ||
                        inspectorFilter.PassFilter("Exposure") ||
                        inspectorFilter.PassFilter("Tonemapper") ||
                        inspectorFilter.PassFilter("Blend Radius");
                    const auto inheritedPostProcessVolume =
                        showPostProcessVolume
                            ? inheritedComponent(fps::scene::PostProcessVolumeComponent{})
                            : std::optional<fps::scene::PostProcessVolumeComponent>{};
                    if (shared.postProcessVolume && showPostProcessVolume &&
                        ui::section("Post Process Volume",
                                    entity->postProcessVolume.has_value() ||
                                        inheritedPostProcessVolume.has_value())) {
                        bool own = entity->postProcessVolume.has_value();
                        ImGui::BeginDisabled(multi);
                        fieldLabel(entity->gameObject ? "Override" : "Volume");
                        if (ImGui::Checkbox("##post-process-volume-own", &own)) {
                            if (own)
                                entity->postProcessVolume = inheritedPostProcessVolume.value_or(
                                    fps::scene::PostProcessVolumeComponent{});
                            else
                                entity->postProcessVolume.reset();
                            inspectorChanged = true;
                        }
                        ImGui::EndDisabled();
                        if (entity->postProcessVolume) {
                            ImGui::BeginDisabled(multi);
                            inspectorChanged |= drawPostProcessVolumeFields(
                                *entity->postProcessVolume, labelWidth, true);
                            ImGui::EndDisabled();
                            if (multi)
                                ImGui::TextDisabled(
                                    "Edit post-process volumes one actor at a time.");
                        } else if (inheritedPostProcessVolume) {
                            auto view = *inheritedPostProcessVolume;
                            (void)drawPostProcessVolumeFields(view, labelWidth, false);
                            ImGui::TextDisabled("Inherited from the Blueprint.");
                            if (ImGui::SmallButton("Edit Blueprint##inherited-post-process"))
                                editBlueprint(entity->gameObject->blueprintResource,
                                              fps::scene::GameObjectComponent{
                                                  fps::scene::PostProcessVolumeComponent{}}
                                                  .index());
                        } else {
                            ImGui::TextDisabled("No post-process volume.");
                        }
                    }
                    if (entity->gameObject && (!multi || shared.gameObject) &&
                        ui::section("Game Object Instance")) {
                        fieldLabel("Blueprint");
                        ImGui::TextWrapped("%s", entity->gameObject->blueprintResource.c_str());
                        try {
                            (void)fps::scene::resolveGameObjectInstance(renderer.resourceManager(),
                                                                        *entity);
                            const auto definition = fps::scene::loadGameObjectBlueprint(
                                renderer.resourceManager(), entity->gameObject->blueprintResource);
                            for (const auto &component : definition.components) {
                                if (const auto *mesh =
                                        std::get_if<fps::scene::MeshComponent>(&component)) {
                                    ui::section("Mesh  /  inherited");
                                    if (ImGui::SmallButton("Edit Blueprint##inherited-mesh"))
                                        editBlueprint(entity->gameObject->blueprintResource,
                                                      component.index());
                                    fieldLabel("Mesh Resource");
                                    ImGui::TextWrapped("%s", mesh->meshResource.empty()
                                                                 ? "Built-in primitive"
                                                                 : mesh->meshResource.c_str());
                                    fieldLabel("Texture Resource");
                                    ImGui::TextWrapped("%s", mesh->textureResource.empty()
                                                                 ? "Built-in checker"
                                                                 : mesh->textureResource.c_str());
                                    fieldLabel("Tint");
                                    ImGui::TextDisabled("%.2f  %.2f  %.2f  %.2f  inherited",
                                                        mesh->tint[0], mesh->tint[1], mesh->tint[2],
                                                        mesh->tint[3]);
                                    fieldLabel("Tiling");
                                    ImGui::TextDisabled("%.2f  inherited", mesh->tiling);
                                } else if (const auto *collider =
                                               std::get_if<fps::scene::ColliderComponent>(
                                                   &component)) {
                                    (void)collider;
                                    ui::section("Collision  /  inherited");
                                    ImGui::TextDisabled("Edit per instance in Collision above, "
                                                        "or for every instance in the Blueprint.");
                                    if (ImGui::SmallButton("Edit Blueprint##inherited-collider"))
                                        editBlueprint(entity->gameObject->blueprintResource,
                                                      component.index());
                                } else if (const auto *animation =
                                               std::get_if<fps::scene::AnimationComponent>(
                                                   &component)) {
                                    ui::section("Animation  /  inherited");
                                    if (!animation->graphResource.empty()) {
                                        fieldLabel("Animation Graph");
                                        ImGui::TextWrapped("%s  /  inherited",
                                                           animation->graphResource.c_str());
                                    }
                                    fieldLabel("Clip");
                                    ImGui::TextWrapped("%s", animation->clip.c_str());
                                    fieldLabel("Playback Speed");
                                    ImGui::TextDisabled("%.2f  inherited",
                                                        animation->playbackSpeed);
                                    fieldLabel("Loop");
                                    ImGui::TextDisabled("%s  inherited",
                                                        animation->loop ? "Yes" : "No");
                                    const auto meshComponent = std::find_if(
                                        definition.components.begin(), definition.components.end(),
                                        [](const auto &value) {
                                            return std::holds_alternative<
                                                fps::scene::MeshComponent>(value);
                                        });
                                    if (meshComponent != definition.components.end()) {
                                        const auto &inheritedMesh =
                                            std::get<fps::scene::MeshComponent>(*meshComponent);
                                        const auto resource = renderer.resourceManager().loadMesh(
                                            inheritedMesh.meshResource);
                                        if (resource) {
                                            fieldLabel("Skeleton");
                                            ImGui::TextDisabled("%zu joints / %zu clips",
                                                                resource.data->skeleton.size(),
                                                                resource.data->animations.size());
                                        }
                                    }
                                } else if (const auto *emitter =
                                               std::get_if<fps::scene::AudioEmitterComponent>(
                                                   &component)) {
                                    ui::section("Audio Emitter  /  inherited");
                                    fieldLabel("Audio Resource");
                                    ImGui::TextWrapped("%s", emitter->audioResource.c_str());
                                    fieldLabel("Gain");
                                    ImGui::TextDisabled("%.2f  inherited", emitter->gain);
                                    fieldLabel("Loop");
                                    ImGui::TextDisabled("%s  inherited",
                                                        emitter->loop ? "Yes" : "No");
                                    fieldLabel("Distance (m)");
                                    ImGui::TextDisabled("%.2f - %.2f  inherited",
                                                        emitter->minimumDistance,
                                                        emitter->maximumDistance);
                                    const auto resource = renderer.resourceManager().loadAudio(
                                        emitter->audioResource);
                                    if (resource) {
                                        fieldLabel("Duration");
                                        ImGui::TextDisabled("%.2f seconds",
                                                            resource.data->durationSeconds);
                                    }
                                } else if (const auto *script =
                                               std::get_if<fps::scene::ScriptComponent>(
                                                   &component)) {
                                    ui::section("Script  /  inherited");
                                    fieldLabel("Graph Resource");
                                    ImGui::TextWrapped("%s  /  inherited",
                                                       script->graphResource.c_str());
                                }
                            }
                            const auto weaponIt = std::find_if(
                                definition.components.begin(), definition.components.end(),
                                [](const auto &component) {
                                    return std::holds_alternative<fps::scene::WeaponComponent>(
                                        component);
                                });
                            if (weaponIt != definition.components.end()) {
                                const auto &defaults =
                                    std::get<fps::scene::WeaponComponent>(*weaponIt);
                                auto &instance = *entity->gameObject;
                                auto &weaponOverrides = instance.overrides.weapon;
                                const auto editOverride = [&](const char *label, const char *id,
                                                              auto &optional, auto defaultValue,
                                                              auto widget, bool mixedValue) {
                                    bool enabled = optional.has_value();
                                    fieldLabel(label);
                                    if (ImGui::Checkbox((std::string("Override##") + id).c_str(),
                                                        &enabled)) {
                                        if (enabled) {
                                            if (!weaponOverrides)
                                                weaponOverrides.emplace();
                                            optional = defaultValue;
                                        } else {
                                            optional.reset();
                                        }
                                        inspectorChanged = true;
                                    }
                                    ImGui::SameLine();
                                    if (mixedValue) {
                                        ImGui::SameLine();
                                        ImGui::TextDisabled("(mixed)");
                                    }
                                    if (optional) {
                                        auto value = *optional;
                                        ui::setNextFieldMixed(mixedValue);
                                        if (widget((std::string("##override-") + id).c_str(),
                                                   &value, defaultValue)) {
                                            optional = value;
                                            inspectorChanged = true;
                                        }
                                        ImGui::SameLine();
                                        ImGui::TextDisabled("override");
                                    } else {
                                        ImGui::TextDisabled("%.2f  inherited",
                                                            static_cast<double>(defaultValue));
                                    }
                                };
                                // emplace() would rebuild the overrides every frame and wipe saved
                                // values; only create the block when the instance has none.
                                if (!weaponOverrides)
                                    weaponOverrides.emplace();
                                editOverride(
                                    "Damage", "damage", weaponOverrides->damage, defaults.damage,
                                    [](const char *id, auto *value, auto reset) {
                                        return ui::dragFloat(id, value, reset, .25f, .01f, 1000,
                                                             "%.2f");
                                    },
                                    mixed.weapon.damage);
                                editOverride(
                                    "Cadence (s)", "cadence", weaponOverrides->fireInterval,
                                    defaults.fireInterval,
                                    [](const char *id, auto *value, auto reset) {
                                        return ui::dragFloat(id, value, reset, .005f, .001f, 10,
                                                             "%.3f");
                                    },
                                    mixed.weapon.fireInterval);
                                editOverride(
                                    "Magazine", "magazine", weaponOverrides->magazine,
                                    defaults.magazine,
                                    [](const char *id, auto *value, auto reset) {
                                        return ui::dragInt(id, value, reset, 1, 1, 100000);
                                    },
                                    mixed.weapon.magazine);
                                editOverride(
                                    "Reserve", "reserve", weaponOverrides->reserve,
                                    defaults.reserve,
                                    [](const char *id, auto *value, auto reset) {
                                        return ui::dragInt(id, value, reset, 1, 0, 100000);
                                    },
                                    mixed.weapon.reserve);
                                editOverride(
                                    "Reload (s)", "reload", weaponOverrides->reloadSeconds,
                                    defaults.reloadSeconds,
                                    [](const char *id, auto *value, auto reset) {
                                        return ui::dragFloat(id, value, reset, .05f, .01f, 60,
                                                             "%.2f");
                                    },
                                    mixed.weapon.reloadSeconds);
                                editOverride(
                                    "Range", "range", weaponOverrides->range, defaults.range,
                                    [](const char *id, auto *value, auto reset) {
                                        return ui::dragFloat(id, value, reset, .5f, .01f, 1000,
                                                             "%.1f");
                                    },
                                    mixed.weapon.range);
                                if (weaponOverrides && !weaponOverrides->damage &&
                                    !weaponOverrides->fireInterval && !weaponOverrides->magazine &&
                                    !weaponOverrides->reserve && !weaponOverrides->reloadSeconds &&
                                    !weaponOverrides->range)
                                    weaponOverrides.reset();
                            } else {
                                ImGui::TextDisabled("No supported instance override fields.");
                            }
                        } catch (const std::exception &error) {
                            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
                            ImGui::TextWrapped("Blueprint unavailable: %s", error.what());
                            ImGui::PopStyleColor();
                        }
                    }
                    if (!multi && entity->playerStart &&
                        (!inspectorFilter.IsActive() || inspectorFilter.PassFilter("Spawn") ||
                         inspectorFilter.PassFilter("Team"))) {
                        // Team tag for spawn selection (ADR 0065): index into the Game Mode teams.
                        fieldLabel("Spawn Team");
                        int teamChoice = entity->playerStartTeam + 1;
                        if (ImGui::Combo("##player-start-team", &teamChoice,
                                         "Any team\0Team 1\0Team 2\0Team 3\0Team 4\0Team 5\0"
                                         "Team 6\0Team 7\0Team 8\0")) {
                            entity->playerStartTeam = teamChoice - 1;
                            inspectorChanged = true;
                        }
                        ImGui::SetItemTooltip(
                            "Team 1 is the Game Mode's first team. The marker is preferred by that "
                            "team; Any team markers serve every team.");
                    }
                    if ((!inspectorFilter.IsActive() || inspectorFilter.PassFilter("Advanced") ||
                         inspectorFilter.PassFilter("Id") || inspectorFilter.PassFilter("Solid")) &&
                        ui::section("Advanced", false)) {
                        fieldLabel("Solid in Editor");
                        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed.solidInEditor);
                        if (ImGui::Checkbox("##solid-in-editor", &entity->solidInEditor))
                            inspectorChanged = true;
                        ImGui::PopItemFlag();
                        ImGui::SetItemTooltip(
                            "Editor only: Move gizmo drags stop at this actor's bounds instead "
                            "of passing through (hold Alt to ignore). Does not affect Play or "
                            "physics.");
                        if (!multi) {
                            fieldLabel("Entity Id");
                            ImGui::TextDisabled("%llu",
                                                static_cast<unsigned long long>(entity->id));
                        }
                        ImGui::TextDisabled("Scene values are versioned and project-relative.");
                    }
                    ImGui::Dummy({0, 4});
                    const auto deleteLabel =
                        multi ? "Delete " + std::to_string(selection.size()) + " Actors"
                              : std::string("Delete Actor");
                    const bool deletePressed =
                        ImGui::Button(deleteLabel.c_str(), {ImGui::GetContentRegionAvail().x, 0});
                    ImGui::PopID();
                    if (deletePressed)
                        deleteSelection();
                    // Copy the fields edited on the primary this frame to every other selected
                    // actor; the inspector transaction records them as one undo entry.
                    const auto *primaryBefore = inspectorFrameScene.find(selected);
                    const auto *primaryAfter = scene.find(selected);
                    if (multi && inspectorChanged && !deletePressed && primaryBefore &&
                        primaryAfter) {
                        const auto before = *primaryBefore;
                        const auto after = *primaryAfter;
                        for (const auto id : selection.ids()) {
                            auto *target = id == selected ? nullptr : scene.find(id);
                            if (!target)
                                continue;
                            auto edited = *target;
                            fps::editor::propagateEdit(before, after, edited, &transformWrites);
                            const auto local = edited.transform;
                            edited.transform = target->transform;
                            *target = std::move(edited);
                            try {
                                scene.setLocalTransform(id, local);
                            } catch (const std::exception &error) {
                                status = std::string("Transform edit failed: ") + error.what();
                            }
                        }
                    }
                } else {
                    ImGui::Dummy({0, 6});
                    ImGui::TextDisabled("Select an actor in the Outliner or viewport to edit its "
                                        "properties.");
                }
            }
            ImGui::EndDisabled();
            {
                // Fixed seam at the top of the scroll region: rows slide under a clear edge.
                const ImVec2 top = ImGui::GetWindowPos();
                auto *draw = ImGui::GetWindowDrawList();
                draw->PushClipRect(top, {top.x + ImGui::GetWindowWidth(), top.y + 1}, false);
                draw->AddRectFilled(top, {top.x + ImGui::GetWindowWidth(), top.y + 1},
                                    ui::color::border);
                draw->PopClipRect();
            }
            ImGui::EndChild();
            ui::panelEdges(true, false, false, true);
            ImGui::End();
            // Blueprint editor host (ADR 0037, amended by ADR 0060): its own OS window (default),
            // a floating panel inside the main window, or a pane docked beside the level
            // viewport. One host is reused for every Blueprint.
            blueprintHostFocused = false;
            if (!blueprintDocument.open) {
                blueprintHostRect = {};
                blueprintWindowPlaced = false;
                blueprintHostFocusRequested = false;
            } else {
                const bool docked = blueprintSplitLayout.active;
                const bool separateWindow =
                    !docked && blueprintHost.mode == fps::editor::BlueprintHostMode::Separate;
                const auto blueprintKey =
                    "blueprint:" + blueprintDocument.relativePath.generic_string();
                ImGuiWindowFlags hostFlags =
                    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
                // A separate window keeps ImGui's title bar as the tab other editors can dock
                // with; panels in the main window use the custom header alone.
                if (!separateWindow)
                    hostFlags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoDocking;
                if (docked) {
                    const auto &pane = blueprintSplitLayout.pane;
                    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
                    ImGui::SetNextWindowPos({pane.x, pane.y}, ImGuiCond_Always);
                    ImGui::SetNextWindowSize({pane.width, pane.height}, ImGuiCond_Always);
                    hostFlags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
                    blueprintWindowPlaced = false;
                } else if (separateWindow) {
                    // Restores the last desktop rectangle of this Blueprint's window onto a
                    // monitor that still exists; the rest is the OS window's own business.
                    if (!blueprintWindowPlaced) {
                        assetWindowsHost.forget(blueprintKey);
                        blueprintWindowPlaced = true;
                        blueprintHostFocusRequested = true;
                    }
                    assetWindowsHost.prepare(blueprintKey, {760, 620}, {80, 80});
                    ImGui::SetNextWindowSizeConstraints({360, 240}, {FLT_MAX, FLT_MAX});
                } else {
                    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
                    if (!blueprintWindowPlaced) {
                        const auto placed = fps::editor::placeBlueprintWindow(
                            blueprintHost.window, io.DisplaySize.x, io.DisplaySize.y);
                        ImGui::SetNextWindowPos({placed.x, placed.y}, ImGuiCond_Always);
                        ImGui::SetNextWindowSize({placed.width, placed.height}, ImGuiCond_Always);
                        blueprintWindowPlaced = true;
                        blueprintHostFocusRequested = true;
                    }
                    ImGui::SetNextWindowSizeConstraints({360, 240}, {FLT_MAX, FLT_MAX});
                }
                if (blueprintHostFocusRequested) {
                    ImGui::SetNextWindowFocus();
                    blueprintHostFocusRequested = false;
                }
                const std::string hostTitle =
                    fps::editor::assetWindowTitle(
                        blueprintDocument.relativePath.filename().string(), "Blueprint Editor") +
                    (blueprintDocument.dirty() ? " *" : "") + "###blueprint-host";
                // The OS close button (or the tab's X) closes the editor, asking to save first.
                bool hostOpen = true;
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,
                                    docked || separateWindow ? 0.f : 1.f);
                ImGui::Begin(hostTitle.c_str(), separateWindow ? &hostOpen : nullptr, hostFlags);
                ImGui::PopStyleVar();
                if (separateWindow) {
                    assetWindowsHost.record(blueprintKey);
                    if (!hostOpen)
                        closeBlueprint();
                }
                // Content starts below the ImGui title bar when one is shown.
                const float hostInset = ImGui::GetCurrentWindowRead()->TitleBarHeight;
                const ImVec2 hostPosition{ImGui::GetWindowPos().x,
                                          ImGui::GetWindowPos().y + hostInset};
                const ImVec2 hostSize{ImGui::GetWindowSize().x,
                                      ImGui::GetWindowSize().y - hostInset};
                const std::string hostMeta = blueprintDocument.relativePath.filename().string() +
                                             (blueprintDocument.dirty() ? "  *" : "");
                ui::panelHeader("Blueprint", hostMeta.c_str(), hostInset);
                // Header controls, right-aligned: host mode menu, then Close (X).
                constexpr float headerButton = 26;
                const float headerButtonY =
                    hostPosition.y + (ui::metric::panelHeader - headerButton) * .5f;
                const char *toggleLabel = fps::editor::blueprintHostModeLabel(blueprintHost.mode);
                const float toggleWidth = ImGui::CalcTextSize(toggleLabel).x + 32;
                const float closeX = hostPosition.x + hostSize.x - headerButton - 6;
                const float toggleX = closeX - 6 - toggleWidth;
                // Floating panel: the header (left of the buttons) drags the window. Separate
                // windows are moved by the OS title bar.
                if (!docked && !separateWindow) {
                    ImGui::SetCursorScreenPos(hostPosition);
                    ImGui::InvisibleButton(
                        "##blueprint-host-drag",
                        {std::max(1.f, toggleX - hostPosition.x - 4), ui::metric::panelHeader});
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0))
                        ImGui::SetWindowPos({ImGui::GetWindowPos().x + io.MouseDelta.x,
                                             ImGui::GetWindowPos().y + io.MouseDelta.y});
                    if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
                        ImGui::SetTooltip("Drag to move. Right-click for Blueprint options.");
                } else {
                    ImGui::SetCursorScreenPos(hostPosition);
                    ImGui::InvisibleButton(
                        "##blueprint-host-header",
                        {std::max(1.f, toggleX - hostPosition.x - 4), ui::metric::panelHeader});
                }
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    ImGui::OpenPopup("Blueprint Host Menu");
                ImGui::SetCursorScreenPos({toggleX, headerButtonY});
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                                    {8, (headerButton - ImGui::GetFontSize()) * .5f});
                if (ImGui::Button(toggleLabel, {toggleWidth, headerButton}))
                    ImGui::OpenPopup("Blueprint Window Mode");
                ImGui::SetItemTooltip("%s",
                                      fps::editor::blueprintHostModeTooltip(blueprintHost.mode));
                if (ImGui::BeginPopup("Blueprint Window Mode")) {
                    for (const auto mode : {fps::editor::BlueprintHostMode::Separate,
                                            fps::editor::BlueprintHostMode::Window,
                                            fps::editor::BlueprintHostMode::Split})
                        if (ImGui::MenuItem(fps::editor::blueprintHostModeLabel(mode), nullptr,
                                            blueprintHost.mode == mode))
                            setBlueprintHostMode(mode);
                    ImGui::EndPopup();
                }
                ImGui::SetCursorScreenPos({closeX, headerButtonY});
                if (ImGui::Button("##blueprint-host-close", {headerButton, headerButton}))
                    closeBlueprint();
                {
                    const ImVec2 minimum = ImGui::GetItemRectMin();
                    const ImVec2 maximum = ImGui::GetItemRectMax();
                    const ImVec2 center{(minimum.x + maximum.x) * .5f,
                                        (minimum.y + maximum.y) * .5f};
                    const ImU32 cross =
                        ImGui::IsItemHovered() ? ui::color::textPrimary : ui::color::icon;
                    auto *draw = ImGui::GetWindowDrawList();
                    draw->AddLine({center.x - 5, center.y - 5}, {center.x + 5, center.y + 5}, cross,
                                  1.5f);
                    draw->AddLine({center.x - 5, center.y + 5}, {center.x + 5, center.y - 5}, cross,
                                  1.5f);
                }
                ImGui::SetItemTooltip(blueprintDocument.dirty()
                                          ? "Close Blueprint (asks to save changes)  Ctrl+Shift+W"
                                          : "Close Blueprint  Ctrl+Shift+W");
                ImGui::PopStyleVar();
                if (ImGui::BeginPopup("Blueprint Host Menu")) {
                    if (ImGui::BeginMenu("Window Mode")) {
                        for (const auto mode : {fps::editor::BlueprintHostMode::Separate,
                                                fps::editor::BlueprintHostMode::Window,
                                                fps::editor::BlueprintHostMode::Split})
                            if (ImGui::MenuItem(fps::editor::blueprintHostModeLabel(mode), nullptr,
                                                blueprintHost.mode == mode))
                                setBlueprintHostMode(mode);
                        ImGui::EndMenu();
                    }
                    if (ImGui::MenuItem("Save Blueprint", "Ctrl+Shift+B", false, !playing))
                        saveBlueprint();
                    if (ImGui::MenuItem("Close Blueprint", "Ctrl+Shift+W"))
                        closeBlueprint();
                    ImGui::EndPopup();
                }
                ImGui::SetCursorScreenPos({hostPosition.x + ImGui::GetStyle().WindowPadding.x,
                                           hostPosition.y + ui::metric::panelHeader + 6});

                // Wireframe preview: mesh edges, collider volume and a ground grid drawn as an
                // overlay with an orbit camera. Lit rendering stays with the level viewport.
                {
                    const float previewWidth = std::max(1.f, ImGui::GetContentRegionAvail().x);
                    const float previewHeight =
                        std::clamp(ImGui::GetContentRegionAvail().y * .4f, 140.f, 320.f);
                    const ImVec2 previewMin = ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("##blueprint-preview", {previewWidth, previewHeight});
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)) {
                        blueprintPreviewYaw -= io.MouseDelta.x * .01f;
                        blueprintPreviewPitch =
                            std::clamp(blueprintPreviewPitch - io.MouseDelta.y * .01f, -1.4f, 1.4f);
                    }
                    if (ImGui::IsItemHovered() && io.MouseWheel != 0)
                        blueprintPreviewDistance = std::clamp(
                            blueprintPreviewDistance * std::pow(.88f, io.MouseWheel), 1.2f, 12.f);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Drag to orbit, wheel to zoom");
                    const fps::editor::Viewport previewViewport{previewMin.x, previewMin.y,
                                                                previewWidth, previewHeight};
                    fps::core::Camera previewCamera;
                    previewCamera.yaw = blueprintPreviewYaw;
                    previewCamera.pitch = blueprintPreviewPitch;
                    const auto look = fps::editor::forward(previewCamera);
                    previewCamera.position = fps::editor::scale(look, -blueprintPreviewDistance);
                    auto *draw = ImGui::GetWindowDrawList();
                    draw->PushClipRect(previewMin,
                                       {previewMin.x + previewWidth, previewMin.y + previewHeight},
                                       true);
                    draw->AddRectFilled(previewMin,
                                        {previewMin.x + previewWidth, previewMin.y + previewHeight},
                                        ui::color::field);
                    const auto line = [&](fps::core::Vec3 a, fps::core::Vec3 b, ImU32 color,
                                          float thickness) {
                        const auto start = fps::editor::project(previewCamera, previewViewport, a);
                        const auto end = fps::editor::project(previewCamera, previewViewport, b);
                        if (start && end)
                            draw->AddLine({start->x, start->y}, {end->x, end->y}, color, thickness);
                    };
                    for (int step = -4; step <= 4; ++step) {
                        const float offset = static_cast<float>(step) * .5f;
                        const ImU32 gridColor =
                            step == 0 ? IM_COL32(90, 90, 90, 255) : IM_COL32(52, 52, 52, 255);
                        line({offset, -.5f, -2}, {offset, -.5f, 2}, gridColor, 1);
                        line({-2, -.5f, offset}, {2, -.5f, offset}, gridColor, 1);
                    }
                    const fps::scene::MeshComponent *previewMesh = nullptr;
                    const fps::scene::ColliderComponent *previewCollider = nullptr;
                    for (const auto &component : blueprintDocument.blueprint.components) {
                        if (const auto *mesh = std::get_if<fps::scene::MeshComponent>(&component))
                            previewMesh = mesh;
                        if (const auto *collider =
                                std::get_if<fps::scene::ColliderComponent>(&component))
                            previewCollider = collider;
                    }
                    if (previewMesh) {
                        if (previewMesh->meshResource != blueprintPreviewMeshPath) {
                            blueprintPreviewMeshPath = previewMesh->meshResource;
                            blueprintPreviewEdges.clear();
                            blueprintPreviewError.clear();
                            if (!blueprintPreviewMeshPath.empty()) {
                                const auto mesh =
                                    renderer.resourceManager().loadMesh(blueprintPreviewMeshPath);
                                if (!mesh) {
                                    blueprintPreviewError = mesh.info.diagnostic.describe();
                                } else {
                                    // Every triangle edge, thinned evenly past ~12k triangles
                                    // so huge meshes stay interactive.
                                    const auto &vertices = mesh.data->vertices;
                                    const auto &indices = mesh.data->indices;
                                    const std::size_t triangles = indices.size() / 3;
                                    const std::size_t stride =
                                        std::max<std::size_t>(1, triangles / 12000);
                                    for (std::size_t t = 0; t < triangles; t += stride)
                                        for (int corner = 0; corner < 3; ++corner) {
                                            const auto a = indices[t * 3 + corner];
                                            const auto b = indices[t * 3 + (corner + 1) % 3];
                                            if (a < vertices.size() && b < vertices.size())
                                                blueprintPreviewEdges.emplace_back(
                                                    vertices[a].position, vertices[b].position);
                                        }
                                }
                            }
                        }
                        const auto &tint = previewMesh->tint;
                        const ImU32 meshColor = IM_COL32(
                            static_cast<int>(std::clamp(tint[0], 0.f, 1.f) * 200 + 40),
                            static_cast<int>(std::clamp(tint[1], 0.f, 1.f) * 200 + 40),
                            static_cast<int>(std::clamp(tint[2], 0.f, 1.f) * 200 + 40), 220);
                        if (previewMesh->meshResource.empty()) {
                            fps::scene::Entity cube;
                            cube.collider.shape = fps::scene::ColliderShape::Box;
                            for (const auto &[a, b] : fps::editor::colliderWireframe(cube))
                                line(a, b, meshColor, 1.2f);
                        } else {
                            for (const auto &[a, b] : blueprintPreviewEdges)
                                line(a, b, meshColor, 1);
                        }
                    }
                    if (previewCollider &&
                        previewCollider->shape != fps::scene::ColliderShape::None) {
                        fps::scene::Entity volume;
                        volume.collider.shape = previewCollider->shape;
                        for (const auto &[a, b] : fps::editor::colliderWireframe(volume))
                            line(a, b, IM_COL32(90, 220, 255, 200), 1.4f);
                    }
                    const char *previewNote = !blueprintPreviewError.empty() && previewMesh &&
                                                      !previewMesh->meshResource.empty()
                                                  ? blueprintPreviewError.c_str()
                                              : previewMesh || previewCollider
                                                  ? "Wireframe preview"
                                                  : "No Mesh or Collider component to "
                                                    "preview";
                    draw->AddText({previewMin.x + 8, previewMin.y + 6}, ui::color::textTertiary,
                                  previewNote);
                    draw->PopClipRect();
                }
                ImGui::Dummy({0, 4});

                ImGui::SetCursorPosX(1);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {9, 0});
                ImGui::BeginChild("Blueprint Properties", {ImGui::GetWindowWidth() - 2, 0},
                                  ImGuiChildFlags_AlwaysUseWindowPadding);
                ImGui::PopStyleVar();
                if (playing) {
                    // ADR 0049: Play runs on the Blueprints resolved when it started, so edits
                    // stay blocked until Stop rather than half-applying to a live session.
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::warning));
                    ImGui::TextWrapped("Stop Play to edit this Blueprint.");
                    ImGui::PopStyleColor();
                    if (ImGui::Button("Stop Play##blueprint-banner", {-1, 0}))
                        stopPlaying();
                    ImGui::Separator();
                }
                ImGui::BeginDisabled(playing);
                {
                    ImGui::PushID("blueprint-document");
                    const bool focusDocument = blueprintFocusComponent.has_value() &&
                                               blueprintFocusPath == blueprintDocument.relativePath;
                    const float labelWidth =
                        ui::propertyLabelWidth(ImGui::GetContentRegionAvail().x);
                    const auto fieldLabel = [&](const char *label) {
                        ui::propertyLabel(label, labelWidth);
                    };
                    const auto textField = [&](const char *label, std::string &value,
                                               std::size_t capacity = 260) {
                        fieldLabel(label);
                        std::vector<char> text(capacity, '\0');
                        std::snprintf(text.data(), text.size(), "%s", value.c_str());
                        if (ImGui::InputText("##value", text.data(), text.size(),
                                             ImGuiInputTextFlags_EnterReturnsTrue)) {
                            value = text.data();
                            blueprintChanged = true;
                        }
                    };
                    ui::section("Game Object", true);
                    fieldLabel("Name");
                    char displayName[65]{};
                    std::snprintf(displayName, sizeof(displayName), "%s",
                                  blueprintDocument.blueprint.displayName.c_str());
                    if (ImGui::InputText("##blueprint-name", displayName, sizeof(displayName),
                                         ImGuiInputTextFlags_EnterReturnsTrue)) {
                        blueprintDocument.blueprint.displayName = displayName;
                        blueprintChanged = true;
                    }
                    fieldLabel("Resource");
                    ImGui::TextWrapped("%s  [%s]",
                                       blueprintDocument.relativePath.generic_string().c_str(),
                                       renderer.resourceManager()
                                           .identify(fps::resources::ResourceKind::GameObject,
                                                     blueprintDocument.relativePath)
                                           .value.c_str());
                    fieldLabel("Components");
                    ImGui::TextDisabled("%zu typed components",
                                        blueprintDocument.blueprint.components.size());
                    std::optional<std::size_t> removeComponent;
                    for (std::size_t index = 0;
                         index < blueprintDocument.blueprint.components.size(); ++index) {
                        ImGui::PushID(static_cast<int>(index));
                        auto &component = blueprintDocument.blueprint.components[index];
                        const char *componentName = std::visit(
                            [](const auto &value) -> const char * {
                                using T = std::decay_t<decltype(value)>;
                                if constexpr (std::is_same_v<T, fps::scene::MeshComponent>)
                                    return "Mesh";
                                else if constexpr (std::is_same_v<T, fps::scene::ColliderComponent>)
                                    return "Collider";
                                else if constexpr (std::is_same_v<T, fps::scene::WeaponComponent>)
                                    return "Weapon";
                                else if constexpr (std::is_same_v<T,
                                                                  fps::scene::AnimationComponent>)
                                    return "Animation";
                                else if constexpr (std::is_same_v<T, fps::scene::ScriptComponent>)
                                    return "Script";
                                else if constexpr (std::is_same_v<
                                                       T, fps::scene::DestructibleComponent>)
                                    return "Destructible";
                                else if constexpr (std::is_same_v<T,
                                                                  fps::scene::ExplosiveComponent>)
                                    return "Explosive";
                                else if constexpr (std::is_same_v<T, fps::scene::LightComponent>)
                                    return "Light";
                                else if constexpr (std::is_same_v<T,
                                                                  fps::scene::CharacterComponent>)
                                    return "Character";
                                else if constexpr (std::is_same_v<T, fps::scene::CameraComponent>)
                                    return "Camera";
                                else if constexpr (std::is_same_v<T, fps::scene::MovementComponent>)
                                    return "Movement";
                                else if constexpr (std::is_same_v<
                                                       T, fps::scene::PostProcessVolumeComponent>)
                                    return "Post Process Volume";
                                else
                                    return "Audio Emitter";
                            },
                            component);
                        const bool focusThis =
                            focusDocument && *blueprintFocusComponent == component.index();
                        if (focusThis)
                            ImGui::GetStateStorage()->SetBool(ImGui::GetID(componentName), true);
                        const bool componentOpen = ui::section(componentName);
                        if (focusThis) {
                            ImGui::SetScrollHereY(0);
                            blueprintFocusComponent.reset();
                        }
                        if (ImGui::BeginPopupContextItem("component-context")) {
                            if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                                ImGui::CloseCurrentPopup();
                            ImGui::TextDisabled("%s component", componentName);
                            ImGui::Separator();
                            if (ImGui::MenuItem("Reset to Defaults")) {
                                component = std::visit(
                                    [](const auto &value) -> fps::scene::GameObjectComponent {
                                        using T = std::decay_t<decltype(value)>;
                                        if constexpr (std::is_same_v<
                                                          T, fps::scene::AudioEmitterComponent>)
                                            return fps::scene::AudioEmitterComponent{
                                                "audio/signal-loop.wav", 1, false, 1, 50};
                                        else
                                            return T{};
                                    },
                                    component);
                                blueprintChanged = true;
                            }
                            if (ImGui::MenuItem("Copy Values"))
                                componentClipboard = component;
                            const bool compatible =
                                componentClipboard &&
                                componentClipboard->index() == component.index();
                            if (ImGui::MenuItem("Paste Values", nullptr, false, compatible)) {
                                component = *componentClipboard;
                                blueprintChanged = true;
                            }
                            ImGui::Separator();
                            if (ImGui::MenuItem("Remove Component"))
                                removeComponent = index;
                            ImGui::EndPopup();
                        }
                        if (componentOpen) {
                            if (const auto *mesh =
                                    std::get_if<fps::scene::MeshComponent>(&component)) {
                                auto value = *mesh;
                                textField("Mesh Resource", value.meshResource);
                                textField("Texture Resource", value.textureResource);
                                fieldLabel("Tint");
                                blueprintChanged |=
                                    ImGui::ColorEdit4("##blueprint-tint", value.tint.data(),
                                                      ImGuiColorEditFlags_NoInputs);
                                fieldLabel("Tiling");
                                blueprintChanged |= ui::dragFloat(
                                    "##blueprint-tiling", &value.tiling,
                                    fps::scene::MeshComponent{}.tiling, .05f, .01f, 64, "%.2f");
                                component = std::move(value);
                            } else if (auto *collider =
                                           std::get_if<fps::scene::ColliderComponent>(&component)) {
                                blueprintChanged |=
                                    drawCollisionFields(*collider, labelWidth, true);
                            } else if (auto *destructible =
                                           std::get_if<fps::scene::DestructibleComponent>(
                                               &component)) {
                                blueprintChanged |=
                                    drawDestructibleFields(*destructible, labelWidth, true);
                            } else if (auto *explosive =
                                           std::get_if<fps::scene::ExplosiveComponent>(
                                               &component)) {
                                blueprintChanged |=
                                    drawExplosiveFields(*explosive, labelWidth, true);
                            } else if (auto *light =
                                           std::get_if<fps::scene::LightComponent>(&component)) {
                                blueprintChanged |= drawLightFields(*light, labelWidth, true);
                            } else if (auto *weaponComponent =
                                           std::get_if<fps::scene::WeaponComponent>(&component)) {
                                auto reflected = fps::scene::GameObjectComponent{*weaponComponent};
                                // Alt+click resets to the default-constructed component.
                                const auto reflectedDefaults =
                                    fps::scene::GameObjectComponent{fps::scene::WeaponComponent{}};
                                const auto *type = fps::scene::propertyType(reflected);
                                ImGui::TextDisabled("%s properties", type->category);
                                for (std::size_t propertyIndex = 0;
                                     propertyIndex < type->fieldCount; ++propertyIndex) {
                                    const auto &field = type->fields[propertyIndex];
                                    std::string label(field.name);
                                    std::replace(label.begin(), label.end(), '-', ' ');
                                    std::transform(
                                        label.begin(), label.end(), label.begin(), [](char c) {
                                            return static_cast<char>(
                                                std::toupper(static_cast<unsigned char>(c)));
                                        });
                                    const std::string id = "##reflected-" + std::string(field.name);
                                    auto value = field.get(reflected);
                                    bool changed = false;
                                    if (field.type == fps::scene::ComponentPropertyType::String) {
                                        auto text = std::get<std::string>(value);
                                        const auto capacity =
                                            std::string_view(field.name) == "id" ? 49U : 65U;
                                        textField(label.c_str(), text, capacity);
                                        changed =
                                            text != std::get<std::string>(field.get(reflected));
                                        value = std::move(text);
                                    } else if (field.type ==
                                               fps::scene::ComponentPropertyType::Resource) {
                                        auto text = std::get<std::string>(value);
                                        const std::string_view key(field.name);
                                        fieldLabel(label.c_str());
                                        changed = fps::editor::assetPicker(
                                            id.c_str(), text,
                                            key.ends_with("effect") ? ".fpsfx" : ".fpscue");
                                        value = std::move(text);
                                    } else if (field.type ==
                                               fps::scene::ComponentPropertyType::Number) {
                                        float number = static_cast<float>(std::get<double>(value));
                                        fieldLabel(label.c_str());
                                        changed = ui::dragFloat(
                                            id.c_str(), &number,
                                            static_cast<float>(
                                                std::get<double>(field.get(reflectedDefaults))),
                                            .05f,
                                            static_cast<float>(field.minimum.value_or(-100000)),
                                            static_cast<float>(field.maximum.value_or(100000)),
                                            "%.3f");
                                        value = static_cast<double>(number);
                                    } else if (field.type ==
                                               fps::scene::ComponentPropertyType::Integer) {
                                        int number =
                                            static_cast<int>(std::get<std::int64_t>(value));
                                        fieldLabel(label.c_str());
                                        changed = ui::dragInt(
                                            id.c_str(), &number,
                                            static_cast<int>(std::get<std::int64_t>(
                                                field.get(reflectedDefaults))),
                                            1, static_cast<int>(field.minimum.value_or(-100000)),
                                            static_cast<int>(field.maximum.value_or(100000)));
                                        value = static_cast<std::int64_t>(number);
                                    } else if (field.type ==
                                               fps::scene::ComponentPropertyType::Enum) {
                                        int enumSelection =
                                            static_cast<int>(std::get<std::int64_t>(value));
                                        fieldLabel(label.c_str());
                                        if (ui::beginCombo(id.c_str(),
                                                           field.enumValues[enumSelection].name)) {
                                            for (std::size_t option = 0;
                                                 option < field.enumValueCount; ++option) {
                                                const bool isSelected =
                                                    field.enumValues[option].value == enumSelection;
                                                if (ImGui::Selectable(field.enumValues[option].name,
                                                                      isSelected)) {
                                                    enumSelection = static_cast<int>(
                                                        field.enumValues[option].value);
                                                    changed = true;
                                                }
                                            }
                                            ImGui::EndCombo();
                                        }
                                        value = static_cast<std::int64_t>(enumSelection);
                                    }
                                    if (changed) {
                                        (void)fps::scene::setProperty(reflected, field.name, value);
                                        blueprintChanged = true;
                                    }
                                }
                                *weaponComponent = std::get<fps::scene::WeaponComponent>(reflected);
                            } else if (std::holds_alternative<fps::scene::CharacterComponent>(
                                           component) ||
                                       std::holds_alternative<fps::scene::CameraComponent>(
                                           component) ||
                                       std::holds_alternative<fps::scene::MovementComponent>(
                                           component)) {
                                const auto *type = fps::scene::propertyType(component);
                                const auto defaults = std::visit(
                                    [](const auto &value) -> fps::scene::GameObjectComponent {
                                        using T = std::decay_t<decltype(value)>;
                                        return T{};
                                    },
                                    component);
                                ImGui::TextDisabled("%s properties", type->category);
                                for (std::size_t propertyIndex = 0;
                                     propertyIndex < type->fieldCount; ++propertyIndex) {
                                    const auto &field = type->fields[propertyIndex];
                                    std::string label(field.name);
                                    std::replace(label.begin(), label.end(), '-', ' ');
                                    std::transform(
                                        label.begin(), label.end(), label.begin(), [](char c) {
                                            return static_cast<char>(
                                                std::toupper(static_cast<unsigned char>(c)));
                                        });
                                    const std::string id = "##pawn-" + std::string(field.name);
                                    auto value = field.get(component);
                                    bool changed = false;
                                    if (field.type == fps::scene::ComponentPropertyType::Resource) {
                                        auto path = std::get<std::string>(value);
                                        const char *extension =
                                            std::string_view(type->name) == "character" ? ".fpschar"
                                            : std::string_view(type->name) == "movement"
                                                ? ".fpsmove"
                                                : ".fpsui";
                                        fieldLabel(label.c_str());
                                        changed =
                                            fps::editor::assetPicker(id.c_str(), path, extension);
                                        value = std::move(path);
                                    } else if (field.type ==
                                               fps::scene::ComponentPropertyType::Number) {
                                        float number = static_cast<float>(std::get<double>(value));
                                        fieldLabel(label.c_str());
                                        changed = ui::dragFloat(
                                            id.c_str(), &number,
                                            static_cast<float>(
                                                std::get<double>(field.get(defaults))),
                                            .05f,
                                            static_cast<float>(field.minimum.value_or(-100000)),
                                            static_cast<float>(field.maximum.value_or(100000)),
                                            "%.3f");
                                        value = static_cast<double>(number);
                                    } else if (field.type ==
                                               fps::scene::ComponentPropertyType::Enum) {
                                        int selectedValue =
                                            static_cast<int>(std::get<std::int64_t>(value));
                                        fieldLabel(label.c_str());
                                        if (ui::beginCombo(id.c_str(),
                                                           field.enumValues[selectedValue].name)) {
                                            for (std::size_t option = 0;
                                                 option < field.enumValueCount; ++option)
                                                if (ImGui::Selectable(
                                                        field.enumValues[option].name,
                                                        field.enumValues[option].value ==
                                                            selectedValue)) {
                                                    selectedValue = static_cast<int>(
                                                        field.enumValues[option].value);
                                                    changed = true;
                                                }
                                            ImGui::EndCombo();
                                        }
                                        value = static_cast<std::int64_t>(selectedValue);
                                    }
                                    if (changed) {
                                        (void)fps::scene::setProperty(component, field.name, value);
                                        blueprintChanged = true;
                                    }
                                }
                            } else if (auto *animation =
                                           std::get_if<fps::scene::AnimationComponent>(
                                               &component)) {
                                std::string meshPath;
                                for (const auto &item : blueprintDocument.blueprint.components)
                                    if (const auto *candidateMesh =
                                            std::get_if<fps::scene::MeshComponent>(&item))
                                        meshPath = candidateMesh->meshResource;
                                std::optional<
                                    fps::resources::ResourceSnapshot<fps::resources::Mesh>>
                                    meshResource;
                                if (!meshPath.empty()) {
                                    meshResource = renderer.resourceManager().loadMesh(meshPath);
                                    if (!*meshResource)
                                        ImGui::TextDisabled(
                                            "Mesh unavailable: %s",
                                            meshResource->info.diagnostic.message.c_str());
                                }
                                if (meshResource && *meshResource) {
                                    ImGui::TextDisabled("Skeleton: %zu joints  |  Clips: %zu",
                                                        meshResource->data->skeleton.size(),
                                                        meshResource->data->animations.size());
                                    if (ImGui::BeginCombo("##animation-graph",
                                                          animation->graphResource.empty()
                                                              ? "Single Clip"
                                                              : animation->graphResource.c_str())) {
                                        if (ImGui::Selectable("Single Clip",
                                                              animation->graphResource.empty())) {
                                            animation->graphResource.clear();
                                            blueprintChanged = true;
                                        }
                                        for (std::filesystem::recursive_directory_iterator
                                                 it(assets),
                                             end;
                                             it != end; ++it) {
                                            if (!it->is_regular_file() ||
                                                it->path().extension() != ".fpanim")
                                                continue;
                                            const auto relative = it->path()
                                                                      .lexically_relative(assets)
                                                                      .generic_string();
                                            if (ImGui::Selectable(relative.c_str(),
                                                                  animation->graphResource ==
                                                                      relative)) {
                                                animation->graphResource = relative;
                                                blueprintChanged = true;
                                            }
                                        }
                                        ImGui::EndCombo();
                                    }
                                    if (!animation->graphResource.empty()) {
                                        try {
                                            const auto graph = fps::animation::loadGraph(
                                                assets / animation->graphResource);
                                            const auto errors = fps::animation::validateGraph(
                                                graph, *meshResource->data);
                                            if (errors.empty())
                                                ImGui::TextDisabled(
                                                    "Graph validated against this mesh.");
                                            else
                                                ImGui::TextWrapped("Graph error: %s",
                                                                   errors.front().message.c_str());
                                        } catch (const std::exception &error) {
                                            ImGui::TextWrapped("Graph error: %s", error.what());
                                        }
                                    } else if (ImGui::BeginCombo("##animation-clip",
                                                                 animation->clip.c_str())) {
                                        for (const auto &clip : meshResource->data->animations) {
                                            const bool selectedClip = animation->clip == clip.name;
                                            if (ImGui::Selectable(clip.name.c_str(),
                                                                  selectedClip)) {
                                                animation->clip = clip.name;
                                                blueprintChanged = true;
                                            }
                                            if (selectedClip)
                                                ImGui::SetItemDefaultFocus();
                                        }
                                        ImGui::EndCombo();
                                    }
                                    fieldLabel("Duration");
                                    const auto clip =
                                        std::find_if(meshResource->data->animations.begin(),
                                                     meshResource->data->animations.end(),
                                                     [&](const auto &value) {
                                                         return value.name == animation->clip;
                                                     });
                                    ImGui::TextDisabled(clip == meshResource->data->animations.end()
                                                            ? "Select a clip"
                                                            : "%.2f seconds",
                                                        clip == meshResource->data->animations.end()
                                                            ? 0.f
                                                            : clip->duration);
                                }
                                fieldLabel("Playback Speed");
                                blueprintChanged |=
                                    ui::dragFloat("##animation-speed", &animation->playbackSpeed,
                                                  fps::scene::AnimationComponent{}.playbackSpeed,
                                                  .05f, 0, 16, "%.2f");
                                fieldLabel("Loop");
                                blueprintChanged |=
                                    ImGui::Checkbox("##animation-loop", &animation->loop);
                            } else if (auto *volume =
                                           std::get_if<fps::scene::PostProcessVolumeComponent>(
                                               &component)) {
                                blueprintChanged |=
                                    drawPostProcessVolumeFields(*volume, labelWidth, true);
                            } else if (auto *emitter =
                                           std::get_if<fps::scene::AudioEmitterComponent>(
                                               &component)) {
                                textField("Audio Resource", emitter->audioResource);
                                const auto clip =
                                    renderer.resourceManager().loadAudio(emitter->audioResource);
                                if (clip) {
                                    ImGui::TextDisabled("PCM16 mono  |  %u Hz  |  %.2f seconds",
                                                        clip.data->sampleRate,
                                                        clip.data->durationSeconds);
                                } else if (!emitter->audioResource.empty()) {
                                    ImGui::TextWrapped("Audio unavailable: %s",
                                                       clip.info.diagnostic.describe().c_str());
                                }
                                fieldLabel("Gain");
                                const fps::scene::AudioEmitterComponent emitterDefaults{};
                                blueprintChanged |=
                                    ui::dragFloat("##emitter-gain", &emitter->gain,
                                                  emitterDefaults.gain, .02f, 0, 4, "%.2f");
                                fieldLabel("Loop");
                                blueprintChanged |=
                                    ImGui::Checkbox("##emitter-loop", &emitter->loop);
                                fieldLabel("Min Distance (m)");
                                blueprintChanged |= ui::dragFloat(
                                    "##emitter-min-distance", &emitter->minimumDistance,
                                    emitterDefaults.minimumDistance, .05f, .01f, 10000, "%.2f");
                                fieldLabel("Max Distance (m)");
                                blueprintChanged |= ui::dragFloat(
                                    "##emitter-max-distance", &emitter->maximumDistance,
                                    emitterDefaults.maximumDistance, .1f,
                                    emitter->minimumDistance + .01f, 10000, "%.2f");
                                static constexpr const char *buses[]{"SFX", "Ambient"};
                                static constexpr const char *curves[]{"Inverse Distance (natural)",
                                                                      "Linear"};
                                int bus = static_cast<int>(emitter->bus);
                                fieldLabel("Mixer Bus");
                                if (ui::combo("##emitter-bus", &bus, buses, IM_ARRAYSIZE(buses))) {
                                    emitter->bus = static_cast<fps::scene::AudioEmitterBus>(bus);
                                    blueprintChanged = true;
                                }
                                ImGui::SetItemTooltip(
                                    "Routes this emitter through the SFX or Ambient "
                                    "bus before the Master output.");
                                int curve = static_cast<int>(emitter->attenuationCurve);
                                fieldLabel("Attenuation");
                                if (ui::combo("##emitter-curve", &curve, curves,
                                              IM_ARRAYSIZE(curves))) {
                                    emitter->attenuationCurve =
                                        static_cast<fps::scene::AudioAttenuationCurve>(curve);
                                    blueprintChanged = true;
                                }
                                fieldLabel("Priority");
                                blueprintChanged |=
                                    ImGui::SliderInt("##emitter-priority", &emitter->priority, -100,
                                                     100, "%d", ImGuiSliderFlags_AlwaysClamp);
                                ImGui::SetItemTooltip("When all voices are busy, lower-priority "
                                                      "sounds are stolen first.");
                            } else if (auto *script =
                                           std::get_if<fps::scene::ScriptComponent>(&component)) {
                                if (ImGui::BeginCombo("##script-graph",
                                                      script->graphResource.empty()
                                                          ? "Select .fpsgraph"
                                                          : script->graphResource.c_str())) {
                                    for (std::filesystem::recursive_directory_iterator it(assets),
                                         end;
                                         it != end; ++it) {
                                        if (!it->is_regular_file() ||
                                            it->path().extension() != ".fpsgraph")
                                            continue;
                                        const auto relative =
                                            it->path().lexically_relative(assets).generic_string();
                                        if (ImGui::Selectable(relative.c_str(),
                                                              script->graphResource == relative)) {
                                            script->graphResource = relative;
                                            blueprintChanged = true;
                                        }
                                    }
                                    ImGui::EndCombo();
                                }
                                if (!script->graphResource.empty()) {
                                    const auto source = renderer.resourceManager().loadGraph(
                                        fps::resources::ResourceKind::VisualScript,
                                        script->graphResource);
                                    if (!source) {
                                        ImGui::TextWrapped(
                                            "Graph error: %s",
                                            source.info.diagnostic.describe().c_str());
                                    } else {
                                        try {
                                            const auto graph =
                                                fps::script::deserialize(source.data->contents);
                                            const auto program = fps::script::compile(graph);
                                            if (program.valid())
                                                ImGui::TextDisabled(
                                                    "Graph compiled: %zu instructions.",
                                                    program.instructions.size());
                                            else
                                                ImGui::TextWrapped(
                                                    "Compile error at node %llu: %s",
                                                    static_cast<unsigned long long>(
                                                        program.diagnostics.front().nodeId),
                                                    program.diagnostics.front().message.c_str());
                                        } catch (const std::exception &error) {
                                            ImGui::TextWrapped("Graph error: %s", error.what());
                                        }
                                    }
                                }
                            }
                            if (ImGui::Button("Remove Component"))
                                removeComponent = index;
                        }
                        ImGui::PopID();
                    }
                    if (removeComponent) {
                        blueprintDocument.blueprint.components.erase(
                            blueprintDocument.blueprint.components.begin() +
                            static_cast<std::ptrdiff_t>(*removeComponent));
                        blueprintChanged = true;
                    }
                    ImGui::Separator();
                    const auto hasComponent = [&](auto type) {
                        return std::any_of(blueprintDocument.blueprint.components.begin(),
                                           blueprintDocument.blueprint.components.end(),
                                           [&](const auto &item) {
                                               return std::holds_alternative<decltype(type)>(item);
                                           });
                    };
                    if (!hasComponent(fps::scene::ColliderComponent{})) {
                        // No Collider means instances never collide; make adding one obvious.
                        ImGui::TextDisabled("No Collider: instances of this Blueprint do not "
                                            "collide or block traces.");
                        ImGui::PushStyleColor(ImGuiCol_Button, ui::color::vec(ui::color::accent));
                        if (ImGui::Button("Add Collider", {-1, 0})) {
                            blueprintDocument.blueprint.components.emplace_back(
                                fps::scene::ColliderComponent{});
                            blueprintChanged = true;
                        }
                        ImGui::PopStyleColor();
                        if (focusDocument &&
                            *blueprintFocusComponent ==
                                fps::scene::GameObjectComponent{fps::scene::ColliderComponent{}}
                                    .index())
                            ImGui::SetScrollHereY(1);
                    }
                    if (focusDocument)
                        blueprintFocusComponent.reset(); // missing component: shown once
                    if (!hasComponent(fps::scene::MeshComponent{})) {
                        if (ImGui::Button("Add Mesh")) {
                            blueprintDocument.blueprint.components.emplace_back(
                                fps::scene::MeshComponent{});
                            blueprintChanged = true;
                        }
                        ImGui::SameLine();
                    }
                    if (!hasComponent(fps::scene::WeaponComponent{}) &&
                        ImGui::Button("Add Weapon")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::WeaponComponent{});
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::AnimationComponent{})) {
                        if (ImGui::Button("Add Animation")) {
                            blueprintDocument.blueprint.components.emplace_back(
                                fps::scene::AnimationComponent{});
                            blueprintChanged = true;
                        }
                    }
                    if (!hasComponent(fps::scene::AudioEmitterComponent{})) {
                        if (ImGui::Button("Add Audio Emitter")) {
                            blueprintDocument.blueprint.components.emplace_back(
                                fps::scene::AudioEmitterComponent{"audio/signal-loop.wav", 1, false,
                                                                  1, 50});
                            blueprintChanged = true;
                        }
                    }
                    if (!hasComponent(fps::scene::ScriptComponent{}) &&
                        ImGui::Button("Add Script Component")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::ScriptComponent{});
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::DestructibleComponent{}) &&
                        ImGui::Button("Add Destructible")) {
                        fps::scene::DestructibleComponent destructible;
                        const auto &presets = fps::editor::assetCatalog().files(".fpsdestruct");
                        if (!presets.empty())
                            destructible.preset = presets.front();
                        blueprintDocument.blueprint.components.emplace_back(destructible);
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::ExplosiveComponent{}) &&
                        ImGui::Button("Add Explosive")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::ExplosiveComponent{});
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::LightComponent{}) && ImGui::Button("Add Light")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::editor::defaultLight(fps::scene::LightType::Point));
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::PostProcessVolumeComponent{}) &&
                        ImGui::Button("Add Post Process Volume")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::PostProcessVolumeComponent{});
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::CharacterComponent{}) &&
                        ImGui::Button("Add Character")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::CharacterComponent{});
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::CameraComponent{}) &&
                        ImGui::Button("Add Camera")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::CameraComponent{});
                        blueprintChanged = true;
                    }
                    if (!hasComponent(fps::scene::MovementComponent{}) &&
                        ImGui::Button("Add Movement")) {
                        blueprintDocument.blueprint.components.emplace_back(
                            fps::scene::MovementComponent{});
                        blueprintChanged = true;
                    }
                    const auto blueprintErrors = fps::scene::validate(blueprintDocument.blueprint);
                    if (!blueprintErrors.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
                        ImGui::TextWrapped("%s: %s", blueprintErrors.front().code.c_str(),
                                           blueprintErrors.front().message.c_str());
                        ImGui::PopStyleColor();
                    }
                    if (ImGui::Button("Save Blueprint", {ImGui::GetContentRegionAvail().x, 28}))
                        saveBlueprint();
                    ImGui::PopID();
                }
                ImGui::EndDisabled();
                ImGui::EndChild();
                if (docked)
                    ui::panelEdges(false, false, false, true);
                blueprintHostFocused =
                    ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
                // Only a panel in the main window takes part in main-window pointer routing; a
                // separate OS window owns its own pointer.
                blueprintHostRect = separateWindow
                                        ? fps::editor::EditorRect{}
                                        : fps::editor::EditorRect{hostPosition.x, hostPosition.y,
                                                                  hostSize.x, hostSize.y};
                if (!docked && !separateWindow)
                    blueprintHost.window = blueprintHostRect;
                ImGui::End();
                if (docked) {
                    (void)drawSplitter("##blueprint-splitter", blueprintSplitLayout.splitter,
                                       ImGuiMouseCursor_ResizeEW, [&](ImVec2 mouse) {
                                           blueprintHost.splitRatio =
                                               fps::editor::blueprintSplitRatioFromDrag(
                                                   centralViewport, mouse.x);
                                       });
                }
                // Esc closes only the focused Blueprint editor, never an open popup's owner.
                if (fps::editor::blueprintEscapeCloses(
                        blueprintDocument.open, blueprintHostFocused,
                        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId),
                        io.WantTextInput) &&
                    ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                    closeBlueprint();
            }
            // Persist the host preference once a drag/resize settles.
            if (blueprintHost != savedBlueprintHost && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                saveBlueprintHost(blueprintHostPath, blueprintHost);
                savedBlueprintHost = blueprintHost;
            }
            if (assetWindowsHost.takeDirty() || assetWindowsHost.prefs() != savedAssetWindowPrefs) {
                if (!ImGui::IsAnyMouseDown()) {
                    saveAssetWindowPrefs(assetWindowPrefsPath, assetWindowsHost.prefs());
                    savedAssetWindowPrefs = assetWindowsHost.prefs();
                }
            }
            if (inspectorChanged) {
                if (!inspectorTransactionBefore)
                    inspectorTransactionBefore = inspectorFrameScene;
                sceneDirty = !scene.sameContent(savedScene);
            }
            if (inspectorTransactionBefore && !ImGui::IsAnyItemActive())
                finishInspectorTransaction();
            if (blueprintChanged) {
                if (!blueprintTransactionBefore)
                    blueprintTransactionBefore = inspectorFrameBlueprint;
            }
            if (blueprintTransactionBefore && !ImGui::IsAnyItemActive()) {
                history.recordBlueprint(*blueprintTransactionBefore);
                blueprintTransactionBefore.reset();
            }

            if (status != previousOutputStatus) {
                outputLines.push_back(status);
                previousOutputStatus = status;
                while (outputLines.size() > 100)
                    outputLines.pop_front();
            }
            // Bottom dock: flat tab strip integrated with the chrome; panel body below.
            ImGui::SetNextWindowPos({layout.dock.x, layout.dock.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.dock.width, layout.dock.height}, ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            ImGui::Begin("Bottom Dock", nullptr, fixedPanel);
            {
                const ImVec2 strip = ImGui::GetWindowPos();
                auto *draw = ImGui::GetWindowDrawList();
                draw->AddRectFilled(strip,
                                    {strip.x + layout.dock.width, strip.y + ui::metric::dockTab},
                                    ui::color::background);
                // Collapsed, the status bar's top seam already separates the strip.
                if (layoutSettings.dockExpanded)
                    draw->AddRectFilled(
                        {strip.x, strip.y + ui::metric::dockTab - 1},
                        {strip.x + layout.dock.width, strip.y + ui::metric::dockTab},
                        ui::color::border);
            }
            ImGui::SetCursorPos({4, 0});
            constexpr const char *dockTabs[]{"Content", "Output Log", "Console", "Diagnostics"};
            for (int tab = 0; tab < 4; ++tab) {
                if (tab != 0)
                    ImGui::SameLine();
                const bool current = layoutSettings.bottomTab == tab;
                if (ui::dockTab(dockTabs[tab], current && layoutSettings.dockExpanded, current)) {
                    layoutSettings.bottomTab = tab;
                    layoutSettings.dockExpanded = true;
                    if (tab == 0)
                        assetBrowser.refresh();
                    else
                        assetValidationBatch.reset();
                    saveEditorLayout(layoutPath, layoutSettings);
                }
            }
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12.f, layout.dock.width - 34.f));
            ImGui::SetCursorPosY(2);
            if (ui::toolButton(
                    {.id = "dock-toggle",
                     .icon =
                         layoutSettings.dockExpanded ? ui::Icon::ChevronDown : ui::Icon::ChevronUp,
                     .tooltip = layoutSettings.dockExpanded ? "Collapse dock" : "Expand dock",
                     .size = {28, 28},
                     .iconColor = ui::color::textSecondary})) {
                layoutSettings.dockExpanded = !layoutSettings.dockExpanded;
                if (!layoutSettings.dockExpanded)
                    assetValidationBatch.reset();
                saveEditorLayout(layoutPath, layoutSettings);
            }
            ImGui::PopStyleVar();
            if (layoutSettings.dockExpanded) {
                ImGui::SetCursorPos({0, ui::metric::dockTab});
                // The Content lays out its own full-bleed panes; other tabs get padding.
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                                    layoutSettings.bottomTab == 0 && !playing ? ImVec2{0, 0}
                                                                              : ImVec2{8, 6});
                ImGui::BeginChild("Dock Panel", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
                ImGui::PopStyleVar();
                const auto panelCaption = [](const char *text) {
                    ImGui::PushFont(ui::fonts().caption);
                    ImGui::TextDisabled("%s", text);
                    ImGui::PopFont();
                };
                if (layoutSettings.bottomTab == 0) {
                    if (!playing)
                        drawAssetBrowser(assetBrowser, selectedAsset, selectedAssetSource,
                                         selectedAssetFolder, assetFilter, folderDialog, native,
                                         assetValidationBatch, log, status, requestedBlueprintOpen,
                                         requestedBlueprintInstantiate, requestedBlueprintCreate,
                                         contentCollections.get(), selectedCollection,
                                         requestedDataEdit);
                    else
                        ImGui::TextDisabled("Content browsing is paused during Play.");
                } else if (layoutSettings.bottomTab == 1) {
                    panelCaption("Editor operations, newest last");
                    ImGui::BeginChild("Output lines", {0, 0}, ImGuiChildFlags_None);
                    for (const auto &line : outputLines)
                        ImGui::TextWrapped("%s", line.c_str());
                    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
                        ImGui::SetScrollHereY(1.f);
                    ImGui::EndChild();
                } else if (layoutSettings.bottomTab == 2) {
                    panelCaption("Editor console. Type help to list supported commands.");
                    ImGui::BeginChild("Console output", {0, -ImGui::GetFrameHeightWithSpacing()},
                                      ImGuiChildFlags_None);
                    for (const auto &line : consoleLines)
                        ImGui::TextWrapped("%s", line.c_str());
                    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
                        ImGui::SetScrollHereY(1.f);
                    ImGui::EndChild();
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::InputTextWithHint("##console-command", "Enter command",
                                                 consoleInput.data(), consoleInput.size(),
                                                 ImGuiInputTextFlags_EnterReturnsTrue))
                        executeConsoleCommand();
                } else {
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 4});
                    if (ImGui::BeginTable("diagnostics", 2,
                                          ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                              ImGuiTableFlags_SizingFixedFit)) {
                        ImGui::TableSetupColumn("Metric", ImGuiTableColumnFlags_WidthFixed, 110);
                        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
                        const auto row = [](const char *label, const std::string &value,
                                            ImU32 valueColor) {
                            ImGui::TableNextRow();
                            ImGui::TableNextColumn();
                            ImGui::TextDisabled("%s", label);
                            ImGui::TableNextColumn();
                            ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(valueColor));
                            ImGui::TextUnformatted(value.c_str());
                            ImGui::PopStyleColor();
                        };
                        row("Session",
                            std::string(playing ? (paused ? "Paused" : "Playing") : "Edit") +
                                (sceneDirty ? "  (unsaved changes)" : ""),
                            playing ? (paused ? ui::color::warning : ui::color::success)
                                    : ui::color::textPrimary);
                        row("Scene",
                            std::to_string(scene.entities().size()) + " actors, selection #" +
                                std::to_string(selected),
                            ui::color::textPrimary);
                        char frame[64];
                        std::snprintf(frame, sizeof(frame), "%.2f ms  (%.0f FPS)",
                                      deltaSeconds * 1000,
                                      deltaSeconds > 0 ? 1.f / deltaSeconds : 0.f);
                        row("Frame", frame, ui::color::textPrimary);
                        row("Last operation", status, ui::color::textSecondary);
                        ImGui::EndTable();
                    }
                    ImGui::PopStyleVar();
                }
                ImGui::EndChild();
            }
            ui::panelEdges(true, false, false, false);
            ImGui::End();
            if (!requestedBlueprintOpen.empty()) {
                requestOpenBlueprint(requestedBlueprintOpen);
                requestedBlueprintOpen.clear();
            }
            if (!requestedBlueprintInstantiate.empty()) {
                instantiateBlueprint(requestedBlueprintInstantiate);
                requestedBlueprintInstantiate.clear();
            }
            if (requestedBlueprintCreate) {
                showFileDialog(FileDialogPurpose::CreateBlueprint, true);
                requestedBlueprintCreate = false;
            }
            ImGui::PopStyleVar();

            // Status bar: session state, document, last operation; frame timing on the right.
            ImGui::SetNextWindowPos({layout.status.x, layout.status.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({layout.status.width, layout.status.height}, ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                                {10, (fps::editor::EditorLayout::statusHeight - 15) * .5f});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::color::vec(ui::color::background));
            ImGui::Begin("Status Bar", nullptr, chromeBar);
            ImGui::PushFont(ui::fonts().caption);
            ui::statusItem(playing ? (paused ? "Paused" : "Playing") : "Edit",
                           ui::color::textSecondary,
                           playing ? (paused ? ui::color::warning : ui::color::success)
                                   : ui::color::textTertiary);
            ui::statusSeparator();
            ui::statusItem((projectLabel + "  /  " + sceneLabel).c_str(), ui::color::textSecondary);
            if (!playing && !selection.empty()) {
                ImGui::SameLine(0, 8);
                const auto selectionLabel =
                    selection.size() == 1 ? std::string("1 actor selected")
                                          : std::to_string(selection.size()) + " actors selected";
                ui::statusItem(selectionLabel.c_str(), ui::color::textSecondary);
            }
            if (sceneDirty) {
                ImGui::SameLine(0, 8);
                ui::statusItem("Unsaved", ui::color::warning);
            }
            if (blueprintDocument.open && blueprintDocument.dirty()) {
                ImGui::SameLine(0, 8);
                ui::statusItem("Blueprint Unsaved", ui::color::warning);
            }
            if (!playing && navigationStale) {
                // Stale navigation is a build problem: surface it here with a one-click fix
                // instead of a permanent toolbar button.
                ImGui::SameLine(0, 8);
                ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::warning));
                ImGui::PushStyleColor(ImGuiCol_Button, ui::color::vec(ui::color::background));
                if (ImGui::SmallButton("Navigation stale - Rebuild"))
                    bakeNavigation();
                ImGui::PopStyleColor(2);
                ImGui::SetItemTooltip("Scene changed since navigation was built (Build menu)");
            }
            ui::statusSeparator();
            {
                const float timingWidth = 120;
                // Snap controls: same 28 px toggle and 54 px step field as the former toolbar
                // group, vertically centered in the footer, left of the frame timing.
                constexpr float snapButton = 28;
                constexpr float snapFieldWidth = 54;
                // Surface Snap toggle (ADR 0041) sits right after the grid snap step field.
                const float snapGroupWidth = snapButton + 4 + snapFieldWidth + 4 + snapButton;
                const float snapX = layout.status.width - timingWidth - 20 - snapGroupWidth;
                const float messageWidth = std::max(0.f, snapX - ImGui::GetCursorPosX() - 16);
                const ImVec2 origin = ImGui::GetCursorScreenPos();
                ImGui::PushClipRect(origin, {origin.x + messageWidth, origin.y + 20}, true);
                ui::statusItem(status.c_str(), ui::color::textTertiary);
                ImGui::PopClipRect();
                {
                    const ImVec2 restore = ImGui::GetCursorPos();
                    ImGui::PopFont();
                    ImGui::SetCursorPos(
                        {snapX, (fps::editor::EditorLayout::statusHeight - snapButton) * .5f});
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 0});
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                                        {4, (snapButton - ImGui::GetFontSize()) * .5f});
                    ImGui::BeginDisabled(playing);
                    if (ui::toolButton({.id = "snap",
                                        .icon = ui::Icon::Snap,
                                        .tooltip = "Snap to grid (C)",
                                        .active = snapStep > 0,
                                        .size = {snapButton, snapButton}})) {
                        if (snapStep > 0)
                            lastSnapStep = snapStep;
                        snapStep = snapStep > 0 ? 0 : std::max(lastSnapStep, .05f);
                    }
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(snapFieldWidth);
                    ui::dragFloat("##snap", &snapStep, defaultSnapStep, .05f, 0.f, 45.f,
                                  snapStep > 0 ? "%.2f" : "off", 0, "Snap step (units / degrees)");
                    ImGui::SameLine();
                    if (ui::toolButton({.id = "surface-snap",
                                        .icon = ui::Icon::SurfaceSnap,
                                        .tooltip = "Surface Snap: drag the Move gizmo centre to "
                                                   "place the selection on the surface under "
                                                   "the cursor",
                                        .active = layoutSettings.surfaceSnap,
                                        .size = {snapButton, snapButton}}))
                        toggleSurfaceSnap();
                    ImGui::EndDisabled();
                    ImGui::PopStyleVar(2);
                    ImGui::PushFont(ui::fonts().caption);
                    ImGui::SetCursorPos(restore);
                }
                char timing[48];
                std::snprintf(timing, sizeof(timing), "%.1f ms   %.0f FPS", deltaSeconds * 1000,
                              deltaSeconds > 0 ? 1.f / deltaSeconds : 0.f);
                ImGui::SetCursorScreenPos({ImGui::GetWindowPos().x + layout.status.width -
                                               ImGui::CalcTextSize(timing).x - 10,
                                           origin.y});
                ui::statusItem(timing, ui::color::textTertiary);
            }
            ImGui::PopFont();
            ui::panelEdges(true, false, false, false);
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);

            if (!playing) {
                if (showCollision) {
                    drawViewportCollision(resolvedNavigationEntities(), camera, viewport);
                }
                if (showNavigation && navigationSystem)
                    drawViewportNavigation(*navigationSystem, navigationPreview, camera, viewport,
                                           navigationStale);
                if (showIcons)
                    drawViewportIcons(viewportIcons, iconEntities, selection, viewport);
                // Blueprint instances carry their mesh in the referenced Game Object; resolve it so
                // the selection outline and transform gizmo also appear for instances. Mesh-less
                // actors with an icon (lights, emitters) get the gizmo and their wire helpers.
                const auto *selectedEntity = scene.find(selected);
                std::optional<fps::scene::Entity> selectedResolved;
                if (selectedEntity) {
                    try {
                        selectedResolved = selectedEntity->gameObject
                                               ? fps::scene::resolveGameObjectInstance(
                                                     renderer.resourceManager(), *selectedEntity)
                                                     .entity
                                               : *selectedEntity;
                        selectedResolved->transform = scene.worldTransform(selectedEntity->id);
                    } catch (const std::exception &) {
                        selectedResolved.reset();
                    }
                }
                if (selectedResolved && !selectionMode)
                    drawViewportComponentHelpers(*selectedResolved, camera, viewport);
                const bool selectedHasMesh =
                    selectedResolved &&
                    (selectedResolved->mesh || fps::editor::iconKind(*selectedResolved));
                // Select mode (Q) only selects; its handles are not draggable, so hide them.
                if (const auto *entity = selectedEntity; selectedHasMesh && !selectionMode) {
                    auto worldEntity = *entity;
                    worldEntity.transform = scene.worldTransform(entity->id);
                    drawViewportSelection(worldEntity, camera, viewport, viewportDrag, activeTool,
                                          localSpace, layoutSettings.surfaceSnap);
                }
            }
            // A drag from an asset tile can be dropped into the unobstructed scene viewport.
            ImGui::SetNextWindowPos({viewport.x, viewport.y}, ImGuiCond_Always);
            ImGui::SetNextWindowSize({viewport.width, viewport.height}, ImGuiCond_Always);
            ImGui::Begin("Viewport model drop target", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoBringToFrontOnFocus);
            ImGui::InvisibleButton("ViewportDrop", {viewport.width, viewport.height});
            if (!playing && ImGui::BeginDragDropTarget()) {
                if (const auto *payload = ImGui::AcceptDragDropPayload("FPS_ASSET_REF")) {
                    const std::string identity(static_cast<const char *>(payload->Data),
                                               static_cast<std::size_t>(payload->DataSize) - 1);
                    const auto separator = identity.find(':');
                    try {
                        if (separator == std::string::npos)
                            throw std::runtime_error("invalid asset drag payload");
                        const auto source =
                            static_cast<std::size_t>(std::stoull(identity.substr(0, separator)));
                        const auto relative = identity.substr(separator + 1);
                        const auto &entries = assetBrowser.entries();
                        const auto entry = std::find_if(
                            entries.begin(), entries.end(), [&](const auto &candidate) {
                                return candidate.source == source &&
                                       candidate.relativePath.generic_string() == relative;
                            });
                        if (entry == entries.end())
                            throw std::runtime_error(
                                "dragged asset disappeared; Refresh and try again");
                        const auto sceneBeforeDrop = scene;
                        const auto ray = fps::editor::viewportRay(
                            camera, viewport,
                            {ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y});
                        const auto entryIndex = static_cast<std::size_t>(entry - entries.begin());
                        auto extension = entry->relativePath.extension().string();
                        std::transform(extension.begin(), extension.end(), extension.begin(),
                                       [](unsigned char value) {
                                           return static_cast<char>(std::tolower(value));
                                       });
                        if (extension == ".bmp" || extension == ".png" || extension == ".jpg" ||
                            extension == ".jpeg") {
                            const auto actorId = fps::editor::pick(
                                scene.worldEntities(), camera, viewport,
                                {ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y});
                            auto *actor = scene.find(actorId);
                            if (!actor || !actor->mesh)
                                throw std::runtime_error(
                                    "drop the bitmap onto a visible mesh actor");
                            const auto projectTexture =
                                assetBrowser.importTexture(entryIndex, assets);
                            actor->textureAsset = projectTexture;
                            selected = actorId;
                            history.recordScene(sceneBeforeDrop);
                            sceneDirty = true;
                            status = "Assigned texture " + relative + " to actor #" +
                                     std::to_string(actorId);
                            std::cout << "editor event=texture-dropped source=" << relative
                                      << " asset=" << projectTexture << " entity=" << actorId
                                      << '\n'
                                      << std::flush;
                            log.info("subsystem=editor event=texture-imported source=" + relative +
                                     " asset=" + projectTexture +
                                     " entity=" + std::to_string(actorId));
                            log.flush();
                            assetBrowser.refresh();
                        } else {
                            const auto imported =
                                assetBrowser.importModelWithMaterial(entryIndex, assets);
                            const auto &projectMesh = imported.meshAsset;
                            const auto meshData = fps::resources::loadMesh(assets, projectMesh);
                            float nearest = camera.farPlane;
                            auto position =
                                fps::editor::add(ray.origin, fps::editor::scale(ray.direction, 6));
                            fps::core::Vec3 surfaceNormal{0, 1, 0};
                            for (const auto &surface : scene.worldEntities()) {
                                if (!surface.mesh)
                                    continue;
                                if (const auto hit = fps::editor::intersectBox(
                                        ray, surface.transform, camera.nearPlane);
                                    hit && hit->distance < nearest) {
                                    nearest = hit->distance;
                                    position = fps::editor::add(
                                        ray.origin,
                                        fps::editor::scale(ray.direction, hit->distance));
                                    surfaceNormal = hit->normal;
                                }
                            }
                            const float normalExtent =
                                std::abs(surfaceNormal.x) * meshData.authoredSize.x +
                                std::abs(surfaceNormal.y) * meshData.authoredSize.y +
                                std::abs(surfaceNormal.z) * meshData.authoredSize.z;
                            position = fps::editor::add(
                                position,
                                fps::editor::scale(surfaceNormal, normalExtent * .5f + .005f));
                            auto stem = entry->relativePath.stem().string();
                            for (auto &character : stem) {
                                if (std::isspace(static_cast<unsigned char>(character)))
                                    character = '_';
                            }
                            if (stem.empty())
                                stem = std::to_string(scene.entities().size() + 1);
                            if (stem.size() > 56)
                                stem.resize(56);
                            const auto name = std::string("model_") + stem;
                            selected = scene.create(
                                name,
                                {position, meshData.skeleton.empty() ? meshData.authoredSize
                                                                     : fps::core::Vec3{1, 1, 1}},
                                true,
                                imported.hasBaseColorMaterial
                                    ? imported.baseColor
                                    : std::array<float, 4>{.85f, .85f, .9f, 1},
                                1, 0,
                                {fps::scene::ColliderShape::Box, fps::scene::ColliderMotion::Static,
                                 true, true, 0});
                            scene.find(selected)->meshAsset = projectMesh;
                            // ADR 0054: the glTF material becomes an imported .fpsmat; its base
                            // colour and texture live there, so the actor keeps a white tint.
                            const auto projectMaterial =
                                fps::scene::importModelMaterial(imported, assets);
                            if (projectMaterial.empty()) {
                                scene.find(selected)->textureAsset = imported.baseColorTexture;
                            } else {
                                scene.find(selected)->materialAsset = projectMaterial;
                                scene.find(selected)->tint = {1, 1, 1, 1};
                            }
                            history.recordScene(sceneBeforeDrop);
                            sceneDirty = true;
                            status = "Imported " + relative + " into assets/" + projectMesh;
                            std::cout << "editor event=model-dropped source=" << relative
                                      << " asset=" << projectMesh << " entity=" << selected << '\n'
                                      << std::flush;
                            log.info("subsystem=editor event=model-imported source=" + relative +
                                     " asset=" + projectMesh);
                            log.flush();
                            assetBrowser.refresh();
                        }
                    } catch (const std::exception &error) {
                        // Failed drops do not edit or add an undo entry to the authored scene.
                        status = std::string("Asset drop failed: ") + error.what();
                        log.info("subsystem=editor event=asset-drop-failed detail=" +
                                 std::string(error.what()));
                        log.flush();
                    }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::End();
            const bool rightSplitterActive =
                drawSplitter("##right-column-splitter", layout.rightSplitter,
                             ImGuiMouseCursor_ResizeEW, [&](ImVec2 mouse) {
                                 layoutSettings.rightWidth = io.DisplaySize.x - mouse.x;
                                 layoutSettings.rightWidth =
                                     fps::editor::EditorLayout::calculate(
                                         io.DisplaySize.x, io.DisplaySize.y, layoutSettings)
                                         .rightWidth;
                             });
            const bool stackSplitterActive =
                drawSplitter("##outliner-inspector-splitter", layout.rightStackSplitter,
                             ImGuiMouseCursor_ResizeNS, [&](ImVec2 mouse) {
                                 layoutSettings.outlinerHeight = mouse.y - layout.rightColumn.y;
                                 layoutSettings.outlinerHeight =
                                     fps::editor::EditorLayout::calculate(
                                         io.DisplaySize.x, io.DisplaySize.y, layoutSettings)
                                         .outlinerHeight;
                             });
            const bool dockSplitterActive =
                layoutSettings.dockExpanded &&
                drawSplitter("##bottom-dock-splitter", layout.dockSplitter,
                             ImGuiMouseCursor_ResizeNS, [&](ImVec2 mouse) {
                                 layoutSettings.expandedDockHeight =
                                     io.DisplaySize.y - fps::editor::EditorLayout::statusHeight -
                                     mouse.y;
                                 layoutSettings.expandedDockHeight =
                                     fps::editor::EditorLayout::calculate(
                                         io.DisplaySize.x, io.DisplaySize.y, layoutSettings)
                                         .dockHeight;
                             });
            if ((rightSplitterWasActive && !rightSplitterActive) ||
                (stackSplitterWasActive && !stackSplitterActive) ||
                (dockSplitterWasActive && !dockSplitterActive))
                saveEditorLayout(layoutPath, layoutSettings);
            rightSplitterWasActive = rightSplitterActive;
            stackSplitterWasActive = stackSplitterActive;
            dockSplitterWasActive = dockSplitterActive;
            // These prompts live in the main window; bring it forward when a separate asset
            // editor window raised them so the question is not hidden behind it.
            if (openDocumentPrompt || openBlueprintPrompt)
                window.focusWindow(fps::platform::mainWindowId);
            if (openDocumentPrompt) {
                ImGui::OpenPopup("Unsaved Scene Changes");
                openDocumentPrompt = false;
            }
            if (openBlueprintPrompt) {
                ImGui::OpenPopup("Unsaved Blueprint Changes");
                openBlueprintPrompt = false;
            }
            if (pendingDocumentAction != PendingDocumentAction::None) {
                ImGui::SetNextWindowPos({io.DisplaySize.x * .5f, io.DisplaySize.y * .5f},
                                        ImGuiCond_Appearing, {.5f, .5f});
                ImGui::SetNextWindowSize({430, 0}, ImGuiCond_Always);
                if (ImGui::BeginPopupModal("Unsaved Scene Changes", nullptr,
                                           ImGuiWindowFlags_NoResize |
                                               ImGuiWindowFlags_NoSavedSettings)) {
                    const char *requestedAction =
                        pendingDocumentAction == PendingDocumentAction::CreateProject
                            ? "creating a project"
                        : pendingDocumentAction == PendingDocumentAction::OpenProject
                            ? "opening another project"
                        : pendingDocumentAction == PendingDocumentAction::Exit
                            ? "exiting the editor"
                            : "loading another scene";
                    ImGui::TextWrapped("This scene has unsaved changes. Save them before %s?",
                                       requestedAction);
                    ImGui::TextDisabled("Cancel keeps the current scene open and unchanged.");
                    if (!documentPromptError.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, {1.f, .4f, .35f, 1});
                        ImGui::TextWrapped("%s", documentPromptError.c_str());
                        ImGui::PopStyleColor();
                    }
                    const auto finishAction = [&](bool saveChanges) {
                        const auto action = pendingDocumentAction;
                        bool deferAction = false;
                        try {
                            if (saveChanges) {
                                scene.save(scenePath);
                                savedScene = scene;
                                status = "Saved " + scenePath.filename().string();
                                log.info("subsystem=editor event=scene-saved actors=" +
                                         std::to_string(scene.entities().size()));
                            }
                            if (action == PendingDocumentAction::Load) {
                                openSceneAt(scenePath);
                                log.info("subsystem=editor event=unsaved-decision action=" +
                                         std::string(saveChanges ? "save-load" : "discard-load"));
                            } else if (action == PendingDocumentAction::OpenScene) {
                                openSceneAt(pendingDocumentPath);
                                log.info("subsystem=editor event=unsaved-decision action=" +
                                         std::string(saveChanges ? "save-open-scene"
                                                                 : "discard-open-scene"));
                            } else if (action == PendingDocumentAction::OpenProject) {
                                openProjectAt(pendingDocumentPath);
                                log.info("subsystem=editor event=unsaved-decision action=" +
                                         std::string(saveChanges ? "save-open-project"
                                                                 : "discard-open-project"));
                            } else if (action == PendingDocumentAction::CreateProject) {
                                createProjectAt(pendingDocumentPath);
                                log.info("subsystem=editor event=unsaved-decision action=" +
                                         std::string(saveChanges ? "save-create-project"
                                                                 : "discard-create-project"));
                            } else if (action == PendingDocumentAction::Exit) {
                                if (blueprintDocument.open && blueprintDocument.dirty()) {
                                    pendingBlueprintPath.clear();
                                    pendingBlueprintCreate = false;
                                    pendingBlueprintClose = true;
                                    openBlueprintPrompt = true;
                                    deferAction = true;
                                } else {
                                    log.info(
                                        "subsystem=editor event=unsaved-decision action=" +
                                        std::string(saveChanges ? "save-exit" : "discard-exit"));
                                    running = false;
                                }
                            }
                            sceneDirty = false;
                            if (!deferAction) {
                                pendingDocumentAction = PendingDocumentAction::None;
                                pendingDocumentPath.clear();
                            }
                            documentPromptError.clear();
                            ImGui::CloseCurrentPopup();
                            log.flush();
                        } catch (const std::exception &error) {
                            documentPromptError =
                                std::string("Could not complete action: ") + error.what();
                        }
                    };
                    if (ImGui::Button("Save", {110, 30}))
                        finishAction(true);
                    ImGui::SameLine();
                    if (ImGui::Button("Discard", {110, 30}))
                        finishAction(false);
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel", {110, 30})) {
                        pendingDocumentAction = PendingDocumentAction::None;
                        pendingDocumentPath.clear();
                        documentPromptError.clear();
                        ImGui::CloseCurrentPopup();
                        log.info("subsystem=editor event=unsaved-decision action=cancel");
                        log.flush();
                    }
                    ImGui::EndPopup();
                }
            }
            if (pendingBlueprintClose || !pendingBlueprintPath.empty() ||
                (blueprintDocument.open && blueprintDocument.dirty() && openBlueprintPrompt)) {
                ImGui::SetNextWindowPos({io.DisplaySize.x * .5f, io.DisplaySize.y * .5f},
                                        ImGuiCond_Appearing, {.5f, .5f});
                ImGui::SetNextWindowSize({430, 0}, ImGuiCond_Always);
                if (ImGui::BeginPopupModal("Unsaved Blueprint Changes", nullptr,
                                           ImGuiWindowFlags_NoResize |
                                               ImGuiWindowFlags_NoSavedSettings)) {
                    ImGui::TextWrapped("This Game Object Blueprint has unsaved changes.");
                    ImGui::TextDisabled("Save before replacing or closing this Blueprint?");
                    if (!blueprintPromptError.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, ui::color::vec(ui::color::error));
                        ImGui::TextWrapped("%s", blueprintPromptError.c_str());
                        ImGui::PopStyleColor();
                    }
                    const auto finishBlueprintAction = [&](bool saveChanges) {
                        try {
                            if (saveChanges) {
                                saveBlueprint();
                                if (blueprintDocument.dirty())
                                    throw std::runtime_error(status);
                            }
                            if (pendingBlueprintClose) {
                                blueprintDocument.open = false;
                                history.clear();
                            } else if (pendingBlueprintCreate) {
                                createBlueprintAt(pendingBlueprintPath);
                            } else if (!pendingBlueprintPath.empty()) {
                                openBlueprintAt(pendingBlueprintPath);
                            }
                            if (pendingBlueprintClose &&
                                pendingDocumentAction != PendingDocumentAction::None) {
                                if (pendingDocumentAction == PendingDocumentAction::Exit) {
                                    if (sceneDirty) {
                                        openDocumentPrompt = true;
                                    } else {
                                        running = false;
                                        pendingDocumentAction = PendingDocumentAction::None;
                                    }
                                } else if (pendingDocumentAction ==
                                               PendingDocumentAction::OpenProject ||
                                           pendingDocumentAction ==
                                               PendingDocumentAction::CreateProject) {
                                    if (sceneDirty) {
                                        openDocumentPrompt = true;
                                    } else {
                                        const auto action = pendingDocumentAction;
                                        const auto path = pendingDocumentPath;
                                        if (action == PendingDocumentAction::OpenProject)
                                            openProjectAt(path);
                                        else
                                            createProjectAt(path);
                                        pendingDocumentAction = PendingDocumentAction::None;
                                        pendingDocumentPath.clear();
                                    }
                                }
                            }
                            pendingBlueprintPath.clear();
                            pendingBlueprintCreate = false;
                            pendingBlueprintClose = false;
                            blueprintPromptError.clear();
                            ImGui::CloseCurrentPopup();
                        } catch (const std::exception &error) {
                            blueprintPromptError = error.what();
                        }
                    };
                    if (ImGui::Button("Save", {110, 30}))
                        finishBlueprintAction(true);
                    ImGui::SameLine();
                    if (ImGui::Button("Discard", {110, 30}))
                        finishBlueprintAction(false);
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel", {110, 30})) {
                        const bool cancelDocumentAction =
                            pendingDocumentAction == PendingDocumentAction::OpenProject ||
                            pendingDocumentAction == PendingDocumentAction::CreateProject ||
                            pendingDocumentAction == PendingDocumentAction::Exit;
                        pendingBlueprintPath.clear();
                        pendingBlueprintCreate = false;
                        pendingBlueprintClose = false;
                        blueprintPromptError.clear();
                        if (cancelDocumentAction) {
                            pendingDocumentAction = PendingDocumentAction::None;
                            pendingDocumentPath.clear();
                        }
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
            }
            {
                const auto warpPointerTo = [&](float x, float y) {
                    const ImVec2 desktop = viewportBackend.toDesktop({x, y});
                    return window.warpPointer(desktop.x, desktop.y);
                };
                // A numeric drag field is being mouse-dragged: DragScalar is the only active
                // editor widget that claims exactly the Left/Right nav directions without a text
                // edit. Gizmos, camera navigation and captured play input never qualify.
                const ImGuiContext &context = *ImGui::GetCurrentContext();
                const bool numericDrag =
                    context.ActiveId != 0 && context.ActiveId != context.TempInputId &&
                    context.ActiveIdSource == ImGuiInputSource_Mouse &&
                    context.ActiveIdUsingNavDirMask ==
                        ((1u << ImGuiDir_Left) | (1u << ImGuiDir_Right)) &&
                    !io.WantTextInput && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                    !window.mouseCaptured() && navigation == 0 && viewportDrag.axis < 0;
                if (numericDrag &&
                    (dragWrap.active || ImGui::IsMouseDragging(ImGuiMouseButton_Left))) {
                    if (!dragWrap.active) {
                        dragWrap.begin(io.MousePos.x, io.MousePos.y);
                        window.setCursorVisible(false);
                    }
                    // The drag wraps at the edges of the window it started in, which may be a
                    // secondary OS window (ADR 0060); the cursor is warped in desktop space.
                    const ImGuiViewport *dragViewport =
                        context.ActiveIdWindow && context.ActiveIdWindow->Viewport
                            ? context.ActiveIdWindow->Viewport
                            : ImGui::GetMainViewport();
                    const auto wrap = fps::editor::wrapDragPointer(
                        io.MousePos.x, io.MousePos.y, dragViewport->Pos.x, dragViewport->Pos.y,
                        dragViewport->Pos.x + dragViewport->Size.x,
                        dragViewport->Pos.y + dragViewport->Size.y);
                    if (wrap.warped && warpPointerTo(wrap.x, wrap.y)) {
                        dragWrap.add(wrap);
                        pendingPointerWarp.x += wrap.offsetX;
                        pendingPointerWarp.y += wrap.offsetY;
                    }
                } else if (dragWrap.active) {
                    // Like Blender, the cursor reappears where the drag started.
                    const float currentX = io.MousePos.x + pendingPointerWarp.x;
                    const float currentY = io.MousePos.y + pendingPointerWarp.y;
                    if (warpPointerTo(dragWrap.startX, dragWrap.startY)) {
                        pendingPointerWarp.x += dragWrap.startX - currentX;
                        pendingPointerWarp.y += dragWrap.startY - currentY;
                    }
                    window.setCursorVisible(true);
                    dragWrap.end();
                }
            }
            ImGui::Render();
            fps::editor::convertDrawData(*ImGui::GetDrawData(), uiVertices, uiIndices);
            renderer.drawUi(uiVertices, uiIndices);
            profileLap(1);

            if (playing && !paused) {
                // Always advance the running game so cadence/reload/auto-reload and pending press
                // commands are consumed exactly once; movement intent only counts when the
                // viewport owns input, but the weapon/combat tick must not be skipped.
                auto playInput = inputManager.buildInputState("gameplay");
                // FPS_ENGINE_TEST_PLAY_LOOK=<mouse counts> turns the player once, on the first Play
                // frame (automated visual checks).
                static bool testLookApplied = false;
                if (!testLookApplied && SDL_getenv("FPS_ENGINE_TEST_PLAY_LOOK")) {
                    testLookApplied = true;
                    playInput.setFocused(true);
                    playInput.addMouseMotion(
                        static_cast<float>(std::atof(SDL_getenv("FPS_ENGINE_TEST_PLAY_LOOK"))), 0);
                }
                // While a defeat is on screen the death flow owns F: the respawn action respawns
                // (or the delay does), and the legacy Reset restart must not skip it.
                const bool deathFlowOwnsRespawn =
                    playGameMode && (playGameMode->asset().respawnEnabled ||
                                     !playGameMode->asset().deathScreenWidget.empty());
                if (deathFlowOwnsRespawn && playDeathFlow.state().active)
                    playInput.setAction(fps::core::InputAction::Reset, {});
                fps::gameplay::PlayerFrame frame;
                frame = player->advance(playInput, deltaSeconds);
                playGameState.elapsedSeconds += deltaSeconds;
                bool waveDue = false;
                if (playMatchFlow) {
                    const auto advanced = playMatchFlow->advance(playGameState, deltaSeconds);
                    const auto team = fps::gameplay::spawnTeamOf(
                        playGameState, playController ? playController->controllerId() : 0);
                    waveDue = std::any_of(advanced.begin(), advanced.end(), [&](const auto &event) {
                        return event.kind == fps::gameplay::MatchEventKind::WaveRespawn &&
                               (event.team < 0 || event.team == team);
                    });
                    matchEventQueue.insert(matchEventQueue.end(), advanced.begin(), advanced.end());
                    const bool newRound =
                        playGameState.round > 1 &&
                        std::any_of(advanced.begin(), advanced.end(), [](const auto &event) {
                            return event.kind == fps::gameplay::MatchEventKind::PhaseChanged &&
                                   event.phase == fps::gameplay::MatchPhase::InProgress;
                        });
                    if (newRound && bot && playController) {
                        bot->reset();
                        player = std::make_unique<fps::gameplay::Player>(
                            runtimeScene.worldEntities(), playTuning, weapon,
                            runtimeScene.world().physics, playContent);
                        frame.alive = true;
                        playAliveLastFrame = true;
                        playKiller = 0;
                        playDeathKiller = 0;
                        playDeathFlow.reset();
                        playMatchFlow->playerSpawned(playGameState, playController->controllerId());
                    }
                }
                if (frame.alive)
                    playDefeatedSeconds = 0;
                else
                    playDefeatedSeconds += deltaSeconds;
                if (playAliveLastFrame && !frame.alive) {
                    playDeathKiller = playKiller;
                    playFallenCamera = frame.camera;
                }
                if (playAliveLastFrame && !frame.alive && playMatchFlow && playController) {
                    // Bot damage names the bot; a fall out of the arena has no killer.
                    const auto killer = playKiller;
                    playKiller = 0;
                    const auto killed =
                        playMatchFlow->kill(playGameState, killer, playController->controllerId());
                    matchEventQueue.insert(matchEventQueue.end(), killed.begin(), killed.end());
                }
                playAliveLastFrame = frame.alive;
                playDefeated = !frame.alive;
                // The death flow decides when the defeated player spawns again: after the delay
                // (auto) or when the respawn action is pressed after it (manual).
                fps::gameplay::DeathFlowState deathState;
                {
                    fps::gameplay::DeathFlowInput deathInput;
                    deathInput.seconds = static_cast<float>(deltaSeconds);
                    deathInput.alive = frame.alive;
                    deathInput.killer = playDeathKiller;
                    deathInput.canRespawn =
                        playGameMode && playGameMode->canRespawn(playRespawnsUsed);
                    deathInput.waveDue = waveDue;
                    deathInput.respawnPressed =
                        playInput.action(fps::core::InputAction::Respawn).pressed;
                    deathState = playDeathFlow.advance(deathInput);
                }
                if (deathState.respawn && playScriptContext && playScriptContext->respawn)
                    (void)playScriptContext->respawn();
                if (playGameMode && playPawnCamera.mode != fps::scene::CameraMode::FirstPerson) {
                    auto target = frame.state.feet;
                    if (playScriptContext && playScriptContext->viewTarget != 0)
                        if (const auto *view = runtimeScene.find(playScriptContext->viewTarget))
                            target = runtimeScene.worldTransform(view->id).position;
                    frame.camera = playCameraManager.update(target, frame.camera.yaw,
                                                            frame.camera.pitch, playPawnCamera,
                                                            &player->physicsWorld(), deltaSeconds);
                    if (playPawnId != 0)
                        if (const auto *pawn = runtimeScene.find(playPawnId)) {
                            auto transform = runtimeScene.worldTransform(pawn->id);
                            transform.position = frame.state.feet;
                            transform.rotation = {0, frame.camera.yaw, 0};
                            runtimeScene.setWorldTransform(pawn->id, transform);
                        }
                }
                // Runtime copy only: the authored document is never touched, so Stop restores it.
                fps::physics::applyBodyTransforms(runtimeScene, frame.bodies);
                // ADR 0047/0048: replaced destructibles leave the runtime copy; damaged copies,
                // cell runs and debris are drawn below with the other presentation entities.
                for (const auto hiddenId : frame.destruction.hidden)
                    if (runtimeScene.find(hiddenId))
                        (void)runtimeScene.destroy(hiddenId);
                for (const auto &event : frame.destruction.events)
                    log.info("subsystem=destruction event=" +
                             std::string(fps::gameplay::destructionEventName(event.kind)) +
                             " entity=" + std::to_string(event.entity) +
                             " fragments=" + std::to_string(event.fragments) +
                             " cells=" + std::to_string(event.cells));
                for (const auto &effect : frame.destruction.effects)
                    playFeedback.spawn(effect);
                for (const auto &explosion : frame.destruction.explosions)
                    playFeedback.addShake(explosion.position, explosion.shake, explosion.radius);
                graphRuntime.advance(deltaSeconds);
                for (const auto &hit : frame.combat.damageEvents)
                    graphRuntime.hit(hit.target, hit.damage);
                const auto &scriptLogs = graphRuntime.logs();
                for (; graphLogCursor < scriptLogs.size(); ++graphLogCursor)
                    log.info("subsystem=script event=log " + scriptLogs[graphLogCursor]);
                const auto &scriptDiagnostics = graphRuntime.diagnostics();
                for (; graphDiagnosticCursor < scriptDiagnostics.size(); ++graphDiagnosticCursor)
                    log.info("subsystem=script event=diagnostic " +
                             scriptDiagnostics[graphDiagnosticCursor]);
                if (!scriptDiagnostics.empty())
                    status = "Script: " + scriptDiagnostics.back();
                if (bot) {
                    if (playInput.action(fps::core::InputAction::Reset).pressed)
                        bot->reset();
                    // Match bots fight only where the Game Mode fills bot slots (ADR 0065); the
                    // legacy starter bot keeps its behaviour.
                    const bool botsFight = playGameMode && playGameMode->asset().botSlots > 0;
                    fps::gameplay::BotSquadPlayer squadPlayer;
                    squadPlayer.playerId = playController ? playController->controllerId() : 0;
                    squadPlayer.team =
                        fps::gameplay::spawnTeamOf(playGameState, squadPlayer.playerId);
                    squadPlayer.feet = frame.state.feet;
                    squadPlayer.radius = playTuning.capsuleRadius;
                    squadPlayer.height = playTuning.capsuleHeight;
                    // Bots fight only while the match is live: in warmup, between rounds and after
                    // the match they roam (ADR 0067).
                    const bool matchLive =
                        !playMatchFlow ||
                        playGameState.phase == fps::gameplay::MatchPhase::InProgress;
                    squadPlayer.alive = botsFight && frame.alive && matchLive;
                    squadPlayer.firedShot = frame.combat.shots > 0;
                    const auto squadFrame = bot->advance(
                        static_cast<float>(deltaSeconds), squadPlayer,
                        botsFight ? std::span<const fps::gameplay::TargetState>(frame.targets)
                                  : std::span<const fps::gameplay::TargetState>{},
                        playGameMode.get());
                    // Throttled bot diagnostics (~2 per second): why each bot does or does not
                    // fire.
                    static double botLogClock = 0;
                    static std::map<std::uint64_t, std::pair<int, int>> botShotTotals;
                    for (const auto &botStatus : squadFrame.status) {
                        botShotTotals[botStatus.playerId].first += botStatus.shots;
                        botShotTotals[botStatus.playerId].second += botStatus.playerHits;
                    }
                    botLogClock += deltaSeconds;
                    if (botLogClock >= .5) {
                        botLogClock = 0;
                        for (const auto &botStatus : squadFrame.status)
                            log.info(
                                "subsystem=bot event=state bot=" +
                                std::to_string(botStatus.playerId) +
                                " down=" + std::to_string(botStatus.down) +
                                " state=" + std::to_string(static_cast<int>(botStatus.state)) +
                                " target=" + std::to_string(botStatus.target) +
                                " player-active=" + std::to_string(squadPlayer.alive) +
                                " line-of-sight=" + std::to_string(botStatus.playerVisible) +
                                " distance=" + std::to_string(botStatus.playerDistance) +
                                " shots=" +
                                std::to_string(botShotTotals[botStatus.playerId].first) + " hits=" +
                                std::to_string(botShotTotals[botStatus.playerId].second) +
                                " player-health=" + std::to_string(frame.health) +
                                " tracers=" + std::to_string(playFeedback.activeTracers()) +
                                " flashes=" + std::to_string(playFeedback.activeFlashes()) +
                                " reason=" +
                                (botStatus.reason.empty() ? "firing" : botStatus.reason) +
                                " x=" + std::to_string(botStatus.position.x) +
                                " z=" + std::to_string(botStatus.position.z) + " branch=" +
                                (botStatus.activeBranch.empty() ? std::string("-")
                                                                : botStatus.activeBranch.back()));
                        log.flush();
                    }
                    // Bot damage, bot kills and bot respawns all go through the shared squad
                    // path (ADR 0065), so tests drive the exact code Play runs.
                    const auto outcome = fps::gameplay::applyBotSquadFrame(
                        *player, playMatchFlow.get(), playGameState, squadPlayer.playerId,
                        squadFrame);
                    if (squadFrame.playerDamage > 0) {
                        graphRuntime.damaged(
                            squadPlayer.playerId,
                            squadFrame.playerDamage *
                                player->incomingScale(fps::scene::DamageType::Bullet),
                            fps::scene::DamageType::Bullet);
                        log.info("subsystem=bot event=player-damage amount=" +
                                 std::to_string(squadFrame.playerDamage) +
                                 " shielded=" + std::to_string(outcome.shielded) +
                                 " health=" + std::to_string(outcome.healthAfter) +
                                 " defeated=" + std::to_string(outcome.playerDefeated));
                        if (outcome.playerDefeated) {
                            graphRuntime.defeated(squadPlayer.playerId);
                            playKiller = outcome.killer;
                        }
                    }
                    for (const auto &hit : squadFrame.hits)
                        graphRuntime.hit(hit.target, hit.damage);
                    matchEventQueue.insert(matchEventQueue.end(), outcome.events.begin(),
                                           outcome.events.end());
                    playBotOwners.clear();
                    for (const auto &pose : squadFrame.poses) {
                        playBotFeet[pose.playerId] = pose.feet;
                        playBotOwners.push_back(
                            {pose.entity,
                             {pose.feet, fps::gameplay::botMeshYaw(pose), pose.yaw, pose.aimPitch},
                             pose.visible});
                        // Visual: the character at the bot's feet, hidden while it is defeated.
                        if (const auto *visual = runtimeScene.find(pose.entity)) {
                            auto transform = runtimeScene.worldTransform(visual->id);
                            transform.position =
                                pose.visible ? pose.feet
                                             : fps::core::Vec3{pose.feet.x, -1000.f, pose.feet.z};
                            // Upright: set the whole rotation, never one angle of a read-back Euler
                            // triple (the pair is not unique and flipped the bot between frames).
                            transform.rotation = {0, fps::gameplay::botMeshYaw(pose), 0};
                            runtimeScene.setWorldTransform(visual->id, transform);
                            const auto actor = std::find_if(
                                animatedActors.begin(), animatedActors.end(),
                                [&](const auto &candidate) { return candidate.id == visual->id; });
                            const auto &wanted = fps::gameplay::botClipFor(playBotClips, pose);
                            if (actor != animatedActors.end() && !wanted.empty() &&
                                actor->settings.clip != wanted) {
                                actor->settings.clip = wanted;
                                animationSystem.play(actor->id, actor->resource, actor->settings);
                            }
                        }
                        // Hit volume: follows the bot so the player's shots hit it where it
                        // stands, and is removed while it is defeated or spawn-protected.
                        if (pose.body != 0 && botsFight)
                            if (const auto *volume = runtimeScene.find(pose.body))
                                fps::gameplay::moveSquadBody(player->physicsWorld(), *volume,
                                                             pose.bodyPosition, pose.hittable);
                    }
                    for (const auto &respawn : squadFrame.respawned)
                        log.info("subsystem=bot event=respawned bot=" +
                                 std::to_string(respawn.playerId));
                    std::vector<fps::gameplay::WeaponFeedback::RemoteShot> botShots;
                    for (const auto &shot : squadFrame.shots) {
                        // Shots leave the held weapon's muzzle (ADR 0067).
                        const auto muzzle = playBotWeapons.muzzle(shot.entity);
                        botShots.push_back(
                            {muzzle ? *muzzle : shot.origin, shot.end, shot.direction});
                    }
                    if (const auto started = playFeedback.playRemoteShots(playBotWeapon, botShots);
                        !botShots.empty())
                        log.info("subsystem=bot event=shot-effects shots=" +
                                 std::to_string(botShots.size()) +
                                 " effects-and-sounds=" + std::to_string(started));
                }
                if (frame.combat.shots > 0 && firingClip && playContent &&
                    !cuePlayer.loaded(playContent->cueHandle(weapon.fireSound))) {
                    for (int shot = 0; shot < frame.combat.shots; ++shot) {
                        const auto played =
                            audio.playOneShot(firingClip, frame.camera.position, .9f);
                        if (played)
                            oneShotPlayback.push_back(played.handle);
                    }
                }
                const float cosinePitch = std::cos(frame.camera.pitch);
                audio.setListener(
                    {frame.camera.position,
                     {std::sin(frame.camera.yaw) * cosinePitch, std::sin(frame.camera.pitch),
                      -std::cos(frame.camera.yaw) * cosinePitch},
                     {0, 1, 0}});
                if (playGameMode && playPawnId != 0 && !playCharacter &&
                    playPawnCamera.mode != fps::scene::CameraMode::FirstPerson) {
                    const float horizontalSpeed =
                        std::hypot(frame.state.velocity.x, frame.state.velocity.z);
                    const auto &characterAsset = playPawnCharacterAsset;
                    const std::string &clip = !frame.state.grounded   ? characterAsset.jumpClip
                                              : horizontalSpeed > .2f ? characterAsset.walkClip
                                                                      : characterAsset.idleClip;
                    const auto actor = std::find_if(
                        animatedActors.begin(), animatedActors.end(),
                        [&](const auto &candidate) { return candidate.id == playPawnId; });
                    if (actor != animatedActors.end() && actor->settings.clip != clip &&
                        actor->resource) {
                        actor->settings.clip = clip;
                        animationSystem.play(actor->id, actor->resource, actor->settings);
                    }
                }
                animationSystem.advance(deltaSeconds);
                for (const auto &actor : animatedActors) {
                    const auto vertices = animationSystem.deform(actor.id);
                    renderer.setAnimatedMesh(actor.id, actor.mesh, vertices);
                }
                // Defeated: the camera stays where the player fell or circles the killer (the
                // mode's death camera); looking around is disabled until the respawn.
                if (deathState.active) {
                    const auto killerFeet = playBotFeet.find(deathState.killer);
                    const fps::core::Vec3 *killerAt =
                        killerFeet != playBotFeet.end() ? &killerFeet->second : nullptr;
                    frame.camera = fps::gameplay::deathCamera(
                        playDeathFlow.rules(), playFallenCamera, killerAt, deathState.elapsed);
                }
                *playCamera = frame.camera;
                // Bodiless fallback muzzle: just below and right of the eye.
                fps::core::Vec3 muzzle{frame.camera.position.x + std::cos(frame.camera.yaw) * .12f -
                                           std::sin(frame.camera.yaw) * .5f,
                                       frame.camera.position.y - .12f,
                                       frame.camera.position.z - std::sin(frame.camera.yaw) * .12f -
                                           std::cos(frame.camera.yaw) * .5f};
                std::optional<fps::core::Vec3> ejection;
                characterEntities.clear();
                // Bot weapons follow this frame's animation pose (ADR 0067).
                if (playBotWeapons.active()) {
                    const auto held = playBotWeapons.place(playBotOwners, animationSystem);
                    characterEntities.insert(characterEntities.end(), held.begin(), held.end());
                }
                if (playCharacter) {
                    fps::gameplay::CharacterView view;
                    view.camera = frame.camera;
                    view.feet = frame.state.feet;
                    view.velocity = frame.state.velocity;
                    view.grounded = frame.state.grounded;
                    view.weapon = frame.weapon;
                    view.combat = frame.combat;
                    view.reloadSeconds = weapon.reloadSeconds;
                    const auto characterFrame = playCharacter->advance(view, deltaSeconds);
                    fps::gameplay::appendCharacterEntities(characterEntities, characterFrame);
                    renderer.setAnimatedMesh(fps::gameplay::characterBodyId,
                                             characterFrame.body.meshAsset,
                                             characterFrame.bodyVertices);
                    *playCamera = characterFrame.camera;
                    muzzle = characterFrame.muzzle;
                    ejection = characterFrame.ejection;
                }
                {
                    fps::gameplay::FeedbackView feedbackView;
                    feedbackView.camera = *playCamera;
                    feedbackView.muzzle = muzzle;
                    feedbackView.ejection = ejection;
                    feedbackView.weapon = frame.weapon;
                    feedbackView.combat = frame.combat;
                    feedbackView.reloadSeconds = weapon.reloadSeconds;
                    feedbackView.cues = frame.weaponCues;
                    for (const auto &hit : frame.targetDamage) {
                        graphRuntime.damaged(hit.entity, hit.damage, hit.type);
                        if (hit.killed)
                            graphRuntime.defeated(hit.entity);
                    }
                    playFeedback.advance(feedbackView, deltaSeconds);
                    const auto &effects = playFeedback.entities();
                    characterEntities.insert(characterEntities.end(), effects.begin(),
                                             effects.end());
                    const auto markers = fps::gameplay::worldMarkers(frame);
                    characterEntities.insert(characterEntities.end(), markers.begin(),
                                             markers.end());
                    cuePlayer.play(audio, playFeedback.sounds(), oneShotPlayback);
                    characterEntities.insert(characterEntities.end(),
                                             frame.destruction.debris.begin(),
                                             frame.destruction.debris.end());
                    cuePlayer.play(audio, frame.destruction.sounds, oneShotPlayback);
                    const auto shake = playFeedback.shake();
                    playCamera->pitch = std::clamp(playCamera->pitch + shake.pitch, -1.5f, 1.5f);
                    playCamera->yaw += shake.yaw;
                    playCamera->verticalFov =
                        fps::renderer::verticalFovFromHorizontal(
                            videoSettings.fieldOfView,
                            viewportHeight > 0 ? viewportWidth / viewportHeight : 16.f / 9.f) *
                        shake.fovScale;
                }
                if (frame.combat.hits > 0) {
                    hitMarker = .12f;
                }
                hitMarker = std::max(hitMarker, playFeedback.hitMarkerSeconds());
                hitMarker = std::max(0.f, hitMarker - deltaSeconds);
                for (std::size_t i = 0; i < targetTints.size() && i < frame.targets.size(); ++i) {
                    const auto &target = frame.targets[i];
                    const float ratio = target.maxHealth > 0 ? target.health / target.maxHealth : 0;
                    targetTints[i] =
                        target.alive
                            ? std::array<float, 4>{.1f + .75f * ratio, .2f * ratio, .2f * ratio, 1}
                            : std::array<float, 4>{.12f, .12f, .12f, 1};
                }
                renderer.setTargetTints(targetTints);
                int targetHealth = 0;
                for (const auto &target : frame.targets) {
                    targetHealth += static_cast<int>(target.health);
                }
                const float reloadProgress =
                    frame.weapon.reloading
                        ? std::clamp(1.f - frame.weapon.reloadRemaining / weapon.reloadSeconds, 0.f,
                                     1.f)
                        : -1.f;
                const bool combatEnabled =
                    !playGameMode || playPawnCamera.mode == fps::scene::CameraMode::FirstPerson;
                lastHud = {.crosshair = combatEnabled,
                           .hitMarkerSeconds = hitMarker,
                           .reloadProgress = reloadProgress,
                           .magazine = combatEnabled ? frame.weapon.magazine : -1,
                           .reserve = combatEnabled ? frame.weapon.reserve : -1,
                           .targetHealth = combatEnabled ? targetHealth : -1,
                           .playerHealth = frame.health,
                           .weaponName = combatEnabled ? frame.equippedWeaponName : std::string{},
                           .crosshairSpread = combatEnabled ? frame.weapon.spread : 0.f};
                if (frame.combat.startedReload) {
                    std::cout << "editor: reload started (mag=" << frame.weapon.magazine
                              << " reserve=" << frame.weapon.reserve << ")\n"
                              << std::flush;
                }
                if (frame.combat.hits > 0) {
                    std::cout << "editor: target hit (total hp=" << targetHealth << ")\n"
                              << std::flush;
                }
            } else if (!playing) {
                renderer.setHud({.crosshair = false});
            }
            if (playing) {
                // Game UI: HUD, pause menu and every widget the game-mode graph creates. It runs
                // while the simulation is paused too (the pause menu pauses it).
                if (!gameUi) {
                    fps::ui::GameUiConfig uiConfig;
                    uiConfig.renderer = &renderer;
                    uiConfig.assetRoot = assetBrowser.sourcePath(0);
                    uiConfig.gameModeAsset = playGameModeAssetPath;
                    uiConfig.video = &videoSettings;
                    uiConfig.applyVideo = applyVideoSettings;
                    uiConfig.saveVideo = [&] {
                        const auto failure =
                            fps::renderer::saveVideoSettings(videoSettingsPath, videoSettings);
                        if (!failure.empty())
                            log.warning("subsystem=video event=settings-save-failed detail=" +
                                        failure);
                    };
                    // Quit Game ends Play; the stop runs after the UI update, not inside it.
                    uiConfig.quitGame = [&] { uiRequestedStop = true; };
                    uiConfig.openLevel = [&](const std::string &level) {
                        log.warning("subsystem=ui event=open-level-unsupported level=" + level);
                        status = "Open Level is not available in editor Play: " + level;
                        return false;
                    };
                    uiConfig.setGamePaused = [&](bool value) {
                        if (value != paused)
                            togglePause();
                    };
                    uiConfig.gamePaused = [&] { return paused; };
                    uiConfig.log = [&](const std::string &message) {
                        log.info(message);
                        log.flush();
                    };
                    gameUi = std::make_unique<fps::ui::GameUi>(std::move(uiConfig));
                    gameUi->begin();
                    uiCursorWasVisible = false;
                }
                gameUi->setHud(lastHud, true);
                for (const auto &event : playPresenter.consume(
                         matchEventQueue, playController ? playController->controllerId() : 0))
                    gameUi->sendGameModeEvent(event.name, event.arguments);
                matchEventQueue.clear();
                if (playMatchFlow && playGameMode)
                    for (const auto &[name, value] :
                         playPresenter.hud(*playGameMode, playGameState,
                                           playController ? playController->controllerId() : 0))
                        gameUi->manager().setGlobal(name, value);
                // Death screen (ADR 0067): the widget the mode names, driven by the death flow.
                if (playGameMode) {
                    gameUi->setDeathScreen(playGameMode->asset().deathScreenWidget);
                    const auto &deathShown = playDeathFlow.state();
                    const auto killedBy =
                        deathShown.killer == 0
                            ? std::string("the environment")
                            : fps::gameplay::matchPlayerLabel(
                                  deathShown.killer,
                                  playController ? playController->controllerId() : 0);
                    for (const auto &[name, value] :
                         fps::gameplay::deathScreenValues(deathShown, killedBy))
                        gameUi->manager().setGlobal(name, value);
                }
                fps::ui::GameUiInput uiInput;
                const float scale =
                    io.DisplaySize.x > 0
                        ? static_cast<float>(window.pixelSize().first) / io.DisplaySize.x
                        : 1.f;
                if (!io.WantTextInput && !blueprintDocument.open) {
                    uiInput.pointerValid = true;
                    uiInput.pointerX = io.MousePos.x * scale;
                    uiInput.pointerY = io.MousePos.y * scale;
                    uiInput.pointerDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
                    uiInput.wheel = io.MouseWheel;
                    // Text entry for a focused Editable Text: queued characters as UTF-8 plus the
                    // editing keys ImGui reports this frame.
                    for (int i = 0; i < io.InputQueueCharacters.Size; ++i) {
                        const auto c = static_cast<unsigned int>(io.InputQueueCharacters[i]);
                        if (c < 0x80) {
                            uiInput.typed += static_cast<char>(c);
                        } else if (c < 0x800) {
                            uiInput.typed += static_cast<char>(0xC0 | (c >> 6));
                            uiInput.typed += static_cast<char>(0x80 | (c & 0x3F));
                        } else if (c < 0x10000) {
                            uiInput.typed += static_cast<char>(0xE0 | (c >> 12));
                            uiInput.typed += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
                            uiInput.typed += static_cast<char>(0x80 | (c & 0x3F));
                        } else {
                            uiInput.typed += static_cast<char>(0xF0 | (c >> 18));
                            uiInput.typed += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
                            uiInput.typed += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
                            uiInput.typed += static_cast<char>(0x80 | (c & 0x3F));
                        }
                    }
                    uiInput.textBackspace = ImGui::IsKeyPressed(ImGuiKey_Backspace);
                    uiInput.textDelete = ImGui::IsKeyPressed(ImGuiKey_Delete);
                    uiInput.textHome = ImGui::IsKeyPressed(ImGuiKey_Home);
                    uiInput.textEnd = ImGui::IsKeyPressed(ImGuiKey_End);
                    uiInput.textShift = io.KeyShift;
                    uiInput.textSelectAll = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false);
                    uiInput.textCopy = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false);
                    uiInput.textCut = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X, false);
                    uiInput.textPaste = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false);
                    const auto navPressed = [&](const char *name) {
                        return inputManager.action("ui", name).pressed;
                    };
                    uiInput.navUp = navPressed("ui-up");
                    uiInput.navDown = navPressed("ui-down");
                    uiInput.navLeft = navPressed("ui-left");
                    uiInput.navRight = navPressed("ui-right");
                    uiInput.navAccept = navPressed("ui-accept");
                    uiInput.navBack = navPressed("ui-back");
                    for (const auto &name : gameplayActionNames) {
                        const auto &state = inputManager.action("gameplay", name);
                        if (state.pressed)
                            uiInput.pressedActions.push_back(name);
                        if (state.released)
                            uiInput.releasedActions.push_back(name);
                    }
                }
                const auto [pixelWidth, pixelHeight] = window.pixelSize();
                gameUi->update(deltaSeconds,
                               {static_cast<int>(viewportLeft * scale),
                                static_cast<int>(viewportTop * scale),
                                static_cast<int>(viewportWidth * scale),
                                static_cast<int>(viewportHeight * scale)},
                               uiInput);
                gameUi->render(pixelWidth, pixelHeight);
                // Closing a menu hands the mouse back to the game.
                const bool cursorVisible = gameUi->manager().cursorVisible();
                if (uiCursorWasVisible && !cursorVisible)
                    window.setMouseCaptured(true);
                if (!uiCursorWasVisible && cursorVisible)
                    window.setMouseCaptured(false);
                uiCursorWasVisible = cursorVisible;
                renderer.setHud(gameUi->hudProvided() ? fps::renderer::HudState{.crosshair = false}
                                                      : lastHud);
                if (uiRequestedStop) {
                    uiRequestedStop = false;
                    stopPlaying();
                }
            }

            // Mouse capture is engaged on a viewport click and stays until Esc/release; ImGui gets
            // no text input while the game has focus so typed keys reach the controller.
            routing.wantTextInput = io.WantTextInput && !gameHasInput && navigation == 0;
            // Click the viewport to (re)engage mouse capture; once captured, gameplay keeps it
            // until the user presses Esc. This stops the cursor drifting into the panels.
            if (playing && !paused && !mouseCaptured && pointerOverViewport &&
                ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                window.setMouseCaptured(true);
            }

            // Submit after editing/simulation so the scene, outline and camera agree this frame.
            renderer.setCamera(playing ? *playCamera : camera);
            std::vector<fps::scene::Entity> frameRenderEntities;
            if (playing) {
                frameRenderEntities = cachedResolvedEntities(runtimeScene);
                frameRenderEntities.insert(frameRenderEntities.end(), characterEntities.begin(),
                                           characterEntities.end());
                renderer.setScenario(frameRenderEntities);
                reportLightingWarnings(frameRenderEntities);
            } else {
                // Resolving re-reads and validates the Blueprint; doing that for every instance
                // every frame cost ~15 ms on the starter level, so Blueprint-derived fields are
                // cached. Failed instances keep no mesh so they stay selectable in the Outliner.
                frameRenderEntities = cachedResolvedEntities(scene);
                renderer.setScenario(frameRenderEntities);
                reportLightingWarnings(frameRenderEntities);
                // Details-panel warnings for the light actors (next frame).
                lightActorWarnings.clear();
                const auto setup = fps::scene::gatherLightingSetup(frameRenderEntities);
                for (const auto &entity : frameRenderEntities)
                    if (entity.light)
                        if (auto warning = fps::scene::lightWarning(entity, setup);
                            !warning.empty())
                            lightActorWarnings.emplace(entity.id, std::move(warning));
            }
            syncSelection();
            if (playing)
                renderer.setSelectedEntity(0);
            else
                renderer.setSelectedEntities(selection.ids());
            try {
                renderer.setPostProcess(fps::renderer::resolvePostProcessVolumes(
                    frameRenderEntities, (playing ? *playCamera : camera).position));
                renderer.setWorldLighting(scene.world().lighting);
            } catch (const std::exception &error) {
                status = std::string("Post-process volume ignored: ") + error.what();
            }
            profileLap(2);
            const bool presented = running && renderer.render();
            // Secondary OS windows (asset editors) draw after the main scene; they present even
            // while the main window is minimized.
            if (running) {
                viewportBackend.renderPlatformWindows();
                if (auto error = viewportBackend.takeError(); !error.empty()) {
                    status = error;
                    log.warning("subsystem=editor event=viewport-backend detail=" + error);
                }
            }
            profileLap(3);
            if (profileFrames) {
                const auto stats = renderer.statistics();
                profileLightingMs += stats.lightingCpuMilliseconds;
                profileShadowMs += stats.localShadowPassMilliseconds;
                profileShadowDraws += stats.localShadowDrawCalls;
                profileGpuMs[0] += stats.gpuShadowMilliseconds;
                profileGpuMs[1] += stats.gpuSceneMilliseconds;
                profileGpuMs[2] += stats.gpuPresentMilliseconds;
            }
            if (profileFrames) {
                ++profileFramesCounted;
                const auto elapsed = static_cast<double>(profileMark - profileWindowStart) /
                                     static_cast<double>(SDL_GetPerformanceFrequency());
                if (elapsed >= 2.0) {
                    const auto frames = static_cast<double>(profileFramesCounted);
                    std::cerr << "profile fps=" << frames / elapsed
                              << " prologue=" << profileTotals[0] / frames
                              << " ui=" << profileTotals[1] / frames
                              << " tick=" << profileTotals[2] / frames
                              << " render=" << profileTotals[3] / frames
                              << " lighting-cpu=" << profileLightingMs / frames
                              << " local-shadow-cpu=" << profileShadowMs / frames
                              << " local-shadow-draws=" << profileShadowDraws / frames
                              << " gpu-shadow-ms=" << profileGpuMs[0] / frames
                              << " gpu-scene-ms=" << profileGpuMs[1] / frames
                              << " gpu-present-ms=" << profileGpuMs[2] / frames
                              << " sun-cascades=" << renderer.statistics().sunCascades
                              << " cascades-cached="
                              << renderer.statistics().sunShadowCachedCascades
                              << " sun-draws=" << renderer.statistics().shadowDrawCalls
                              << " sun-triangles=" << renderer.statistics().sunShadowTriangles
                              << " static-renders=" << renderer.statistics().sunShadowStaticRenders
                              << " scene-draws=" << renderer.statistics().drawCalls
                              << " view-culled=" << renderer.statistics().viewDistanceCulled
                              << " scene-target=" << renderer.statistics().renderWidth << 'x'
                              << renderer.statistics().renderHeight << " ms\n";
                    profileLightingMs = profileShadowMs = profileShadowDraws = 0;
                    profileGpuMs = {};
                    profileTotals = {};
                    profileFramesCounted = 0;
                    profileWindowStart = profileMark;
                }
            }
            if (running && !presented) {
                window.idle();
            }
        }
        renderer.finish();
        viewportBackend.shutdown();
        ImGui::DestroyContext();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "level=error subsystem=editor event=startup-failed detail=" << error.what()
                  << '\n';
        return 1;
    }
}
