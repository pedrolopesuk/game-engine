#include "engine/renderer/cascades.hpp"
#include "engine/renderer/lighting.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace fps;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 1e-4f) {
    return std::abs(a - b) <= tolerance;
}

template <typename F> bool rejects(F &&callable) {
    try {
        callable();
    } catch (const std::invalid_argument &) {
        return true;
    }
    return false;
}

core::Vec3 normalized(core::Vec3 v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / length, v.y / length, v.z / length};
}

renderer::CascadeView viewFor(const core::Camera &camera, float aspect) {
    const float cosPitch = std::cos(camera.pitch);
    renderer::CascadeView view;
    view.position = camera.position;
    view.forward = {-std::sin(camera.yaw) * cosPitch, std::sin(camera.pitch),
                    -std::cos(camera.yaw) * cosPitch};
    view.right = {std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
    view.up = {-view.right.z * view.forward.y,
               view.right.z * view.forward.x - view.right.x * view.forward.z,
               view.right.x * view.forward.y};
    view.tanHalfY = std::tan(camera.verticalFov * 0.5f);
    view.aspect = aspect;
    return view;
}

core::Vec3 slicePoint(const renderer::CascadeView &view, float depth, float sx, float sy) {
    const float tanX = view.tanHalfY * view.aspect;
    return {view.position.x + view.forward.x * depth + view.right.x * sx * tanX * depth +
                view.up.x * sy * view.tanHalfY * depth,
            view.position.y + view.forward.y * depth + view.right.y * sx * tanX * depth +
                view.up.y * sy * view.tanHalfY * depth,
            view.position.z + view.forward.z * depth + view.right.z * sx * tanX * depth +
                view.up.z * sy * view.tanHalfY * depth};
}

float fractionalTexel(float clipCoordinate, unsigned resolution) {
    const float texels = clipCoordinate * 0.5f * static_cast<float>(resolution);
    return texels - std::floor(texels);
}

} // namespace

int main() {
    try {
        // ---- Split scheme --------------------------------------------------------------------
        const auto linear = renderer::cascadeSplits(0.1f, 100.0f, 4, 1.0f);
        require(near(linear[0], 0.1f) && near(linear[4], 100.0f, 1e-3f), "splits span near..far");
        for (unsigned i = 0; i < 4; ++i)
            require(near(linear[i], 0.1f + (100.0f - 0.1f) * static_cast<float>(i) / 4.0f, 1e-3f),
                    "exponent 1 must be a linear distribution");
        const auto logarithmic = renderer::cascadeSplits(0.1f, 100.0f, 4, 4.0f);
        for (unsigned i = 1; i < 4; ++i)
            require(
                near(logarithmic[i], 0.1f * std::pow(1000.0f, static_cast<float>(i) / 4.0f), 1e-3f),
                "exponent 4 must be a logarithmic distribution");
        const auto unrealDefault = renderer::cascadeSplits(0.1f, 100.0f, 4, 3.0f);
        for (unsigned i = 0; i < 4; ++i)
            require(unrealDefault[i + 1] > unrealDefault[i], "splits must increase");
        require(unrealDefault[1] < linear[1] && unrealDefault[1] > logarithmic[1],
                "a higher exponent packs cascades towards the camera");
        const auto single = renderer::cascadeSplits(0.1f, 50.0f, 1, 3.0f);
        require(near(single[0], 0.1f) && near(single[1], 50.0f) && near(single[2], 50.0f),
                "a single cascade covers the whole distance; unused entries repeat the far split");
        require(rejects([] { (void)renderer::cascadeSplits(0, 10, 2, 3); }) &&
                    rejects([] { (void)renderer::cascadeSplits(1, 1, 2, 3); }) &&
                    rejects([] { (void)renderer::cascadeSplits(0.1f, 10, 0, 3); }) &&
                    rejects([] { (void)renderer::cascadeSplits(0.1f, 10, 5, 3); }) &&
                    rejects([] { (void)renderer::cascadeSplits(0.1f, 10, 2, 0.5f); }) &&
                    rejects([] { (void)renderer::cascadeSplits(0.1f, 10, 2, std::nanf("")); }),
                "invalid split inputs are rejected");

        renderer::CascadeSettings settings;
        require(renderer::cascadeSettingsError(settings) == nullptr, "defaults are valid");
        const auto errorFor = [&](auto mutate) {
            auto copy = settings;
            mutate(copy);
            const char *field = renderer::cascadeSettingsError(copy);
            return std::string(field ? field : "");
        };
        require(errorFor([](auto &s) { s.count = 0; }) == "count" &&
                    errorFor([](auto &s) { s.count = 5; }) == "count" &&
                    errorFor([](auto &s) { s.distance = 0.5f; }) == "distance" &&
                    errorFor([](auto &s) { s.exponent = 4.5f; }) == "exponent" &&
                    errorFor([](auto &s) { s.transitionFraction = 0.9f; }) ==
                        "transition-fraction" &&
                    errorFor([](auto &s) { s.distance = std::nanf(""); }) == "distance",
                "settings validation names the offending field");

        // ---- Cascade fit ---------------------------------------------------------------------
        const core::Vec3 towardLight = normalized({0.4f, 0.8f, 0.3f});
        constexpr unsigned resolution = 2048;
        core::Camera camera;
        camera.position = {3, 1.7f, -4};
        camera.yaw = 0.7f;
        camera.pitch = -0.15f;
        const float aspect = 16.0f / 9.0f;
        const auto view = viewFor(camera, aspect);
        const auto build = [&](const core::Camera &from, const renderer::CascadeSettings &with) {
            return renderer::buildCascades(viewFor(from, aspect), 0.05f, 100.0f, with, towardLight,
                                           resolution, 30.0f);
        };
        const auto set = build(camera, settings);
        require(set.count == 3, "three cascades built");
        for (unsigned c = 0; c < set.count; ++c) {
            const auto &cascade = set.cascades[c];
            for (const float depth : {cascade.splitNear, cascade.splitFar})
                for (const float sx : {-1.0f, 1.0f})
                    for (const float sy : {-1.0f, 1.0f}) {
                        const auto clip = renderer::transformPoint(cascade.viewProjection,
                                                                   slicePoint(view, depth, sx, sy));
                        require(std::abs(clip.x) <= 1.001f && std::abs(clip.y) <= 1.001f &&
                                    clip.z >= -0.001f && clip.z <= 1.001f,
                                "every cascade encloses its frustum slice in clip space");
                    }
            require(near(cascade.texelWorldSize, 2 * cascade.radius / resolution, 1e-5f),
                    "texel size follows the radius");
            if (c > 0)
                require(cascade.radius > set.cascades[c - 1].radius,
                        "farther cascades are larger and so coarser");
        }

        // The cascade radius depends on neither camera position nor orientation.
        core::Camera moved = camera;
        moved.position = {-40, 9, 17};
        moved.yaw = -2.1f;
        moved.pitch = 0.4f;
        const auto movedSet = build(moved, settings);
        for (unsigned c = 0; c < set.count; ++c)
            require(near(movedSet.cascades[c].radius, set.cascades[c].radius, 1e-5f),
                    "cascade size is independent of the camera pose");

        // Texel-snapped stability: however the camera creeps (translation or rotation), a fixed
        // world point always lands at the same sub-texel position of every cascade.
        const core::Vec3 probe{5.3f, 0.2f, -7.9f};
        for (unsigned c = 0; c < set.count; ++c) {
            const auto refClip = renderer::transformPoint(set.cascades[c].viewProjection, probe);
            const float fracX = fractionalTexel(refClip.x, resolution);
            const float fracY = fractionalTexel(refClip.y, resolution);
            for (int step = 1; step <= 60; ++step) {
                core::Camera creep = camera;
                const float texelStep =
                    set.cascades[c].texelWorldSize * 0.037f * static_cast<float>(step);
                creep.position.x += texelStep * 0.8f;
                creep.position.y += texelStep * 0.2f;
                creep.position.z -= texelStep * 0.6f;
                creep.yaw += 0.00002f * static_cast<float>(step);
                const auto next = build(creep, settings);
                const auto clip = renderer::transformPoint(next.cascades[c].viewProjection, probe);
                const float dx = std::abs(fractionalTexel(clip.x, resolution) - fracX);
                const float dy = std::abs(fractionalTexel(clip.y, resolution) - fracY);
                require((dx < 2e-2f || dx > 1 - 2e-2f) && (dy < 2e-2f || dy > 1 - 2e-2f),
                        "a fixed point keeps its sub-texel position (no shadow crawl)");
            }
        }
        // Moving the camera by one texel in 50 tiny steps moves a fixed point's cascade
        // coordinates at most once per light-space axis (an unsnapped fit would move them at
        // every step).
        {
            std::vector<core::Vec3> positions;
            for (int step = 0; step <= 50; ++step) {
                core::Camera nudge = camera;
                nudge.position.x +=
                    set.cascades[1].texelWorldSize * 0.02f * static_cast<float>(step);
                const auto clip = renderer::transformPoint(
                    build(nudge, settings).cascades[1].viewProjection, probe);
                const bool known = std::any_of(positions.begin(), positions.end(), [&](auto p) {
                    return near(p.x, clip.x, 1e-5f) && near(p.y, clip.y, 1e-5f) &&
                           near(p.z, clip.z, 1e-5f);
                });
                if (!known)
                    positions.push_back(clip);
            }
            require(positions.size() <= 4, "sub-texel moves keep the snapped cascade placement");
        }

        // Casters: a sphere inside the slice is kept; one far outside is dropped.
        {
            const auto &cascade = set.cascades[0];
            require(renderer::sphereInViewProjection(cascade.viewProjection,
                                                     slicePoint(view, 2.0f, 0, 0), 0.5f),
                    "casters inside a cascade are drawn into it");
            require(!renderer::sphereInViewProjection(cascade.viewProjection,
                                                      {cascade.center.x + 5 * cascade.radius,
                                                       cascade.center.y,
                                                       cascade.center.z + 5 * cascade.radius},
                                                      0.5f),
                    "casters far outside a cascade are culled");
        }

        // Distance is clamped to the camera far plane.
        const auto clamped =
            renderer::buildCascades(view, 0.05f, 40.0f, settings, towardLight, resolution, 10.0f);
        require(near(clamped.splits[3], 40.0f, 1e-3f), "shadow distance is capped by far plane");
        require(rejects([&] {
                    auto bad = settings;
                    bad.count = 9;
                    (void)renderer::buildCascades(view, 0.05f, 100.0f, bad, towardLight, resolution,
                                                  1);
                }) &&
                    rejects([&] { (void)renderer::fitCascade(view, 1, 2, {0, 1, 0}, 0, 1); }) &&
                    rejects([&] { (void)renderer::fitCascade(view, 2, 1, {0, 1, 0}, 512, 1); }) &&
                    rejects([&] { (void)renderer::fitCascade(view, 1, 2, {0, 2, 0}, 512, 1); }),
                "invalid cascade inputs are rejected");

        // ---- Reuse while the camera stays inside the slack
        // ----------------------------------------
        {
            constexpr float slack = renderer::cascadeFitSlack;
            const auto buildWith = [&](const core::Camera &from,
                                       const renderer::CascadeSet *previous) {
                return renderer::buildCascades(viewFor(from, aspect), 0.05f, 100.0f, settings,
                                               towardLight, resolution, 32.0f, previous, slack);
            };
            const auto first = buildWith(camera, nullptr);
            for (unsigned c = 0; c < first.count; ++c)
                require(first.cascades[c].radius > set.cascades[c].radius * 1.05f &&
                            first.cascades[c].radius < set.cascades[c].radius * 1.15f,
                        "slack makes a cascade about 10 percent larger than its slice");
            // A small move keeps every matrix bit for bit; a large one re-fits the near cascade.
            core::Camera small = camera;
            small.position.x += 0.2f;
            small.yaw += 0.003f;
            const auto kept = buildWith(small, &first);
            for (unsigned c = 1; c < first.count; ++c)
                require(kept.cascades[c].viewProjection.values ==
                                first.cascades[c].viewProjection.values &&
                            kept.cascades[c].center.x == first.cascades[c].center.x,
                        "the far cascades are reused unchanged after a small camera move");
            core::Camera far = camera;
            far.position.x += 30.0f;
            const auto farSet = buildWith(far, &first);
            require(farSet.cascades[0].viewProjection.values !=
                        first.cascades[0].viewProjection.values,
                    "a large move re-fits the near cascade");
            // Whatever the path, every cascade keeps covering its slice, and the far cascades
            // are re-fitted far less often than once per frame.
            core::Camera walk = camera;
            renderer::CascadeSet current = first;
            std::array<int, 4> refits{};
            for (int step = 0; step < 600; ++step) {
                walk.position.x += 0.04f;
                walk.position.z -= 0.025f;
                walk.yaw += 0.0015f;
                walk.pitch = -0.15f + 0.1f * std::sin(static_cast<float>(step) * 0.05f);
                const auto next = buildWith(walk, &current);
                const auto walkView = viewFor(walk, aspect);
                for (unsigned c = 0; c < next.count; ++c) {
                    refits[c] += next.cascades[c].viewProjection.values !=
                                 current.cascades[c].viewProjection.values;
                    for (const float depth :
                         {next.cascades[c].splitNear, next.cascades[c].splitFar})
                        for (const float sx : {-1.0f, 1.0f})
                            for (const float sy : {-1.0f, 1.0f}) {
                                const auto clip =
                                    renderer::transformPoint(next.cascades[c].viewProjection,
                                                             slicePoint(walkView, depth, sx, sy));
                                require(std::abs(clip.x) <= 1.0005f &&
                                            std::abs(clip.y) <= 1.0005f && clip.z >= -0.0005f &&
                                            clip.z <= 1.0005f,
                                        "a reused cascade still covers its frustum slice");
                            }
                }
                current = next;
            }
            require(refits[2] <= 30 && refits[1] < 250 && refits[0] > refits[2],
                    "far cascades re-fit rarely; the near one most often");
            // A changed setup invalidates the reuse.
            auto turned = towardLight;
            turned = normalized({turned.x + 0.01f, turned.y, turned.z});
            const auto relit =
                renderer::buildCascades(viewFor(camera, aspect), 0.05f, 100.0f, settings, turned,
                                        resolution, 32.0f, &first, slack);
            require(relit.cascades[2].viewProjection.values !=
                        first.cascades[2].viewProjection.values,
                    "a moved sun re-fits the cascades");
            const auto resized =
                renderer::buildCascades(viewFor(camera, aspect), 0.05f, 100.0f, settings,
                                        towardLight, 1024, 32.0f, &first, slack);
            require(resized.cascades[2].resolution == 1024 &&
                        resized.cascades[2].texelWorldSize > first.cascades[2].texelWorldSize,
                    "a new map resolution re-fits the cascades");
            require(rejects([&] {
                        (void)renderer::buildCascades(viewFor(camera, aspect), 0.05f, 100.0f,
                                                      settings, towardLight, resolution, 32.0f,
                                                      nullptr, -0.5f);
                    }),
                    "a negative slack is rejected");
        }

        // ---- Selection and blending ----------------------------------------------------------
        renderer::CascadeSet blend;
        blend.count = 3;
        blend.splits = {0.1f, 10.0f, 30.0f, 90.0f, 90.0f};
        blend.transitionFraction = 0.1f;
        auto selection = renderer::selectCascade(blend, 5.0f);
        require(selection.index == 0 && selection.blend == 0, "near depth uses cascade 0");
        selection = renderer::selectCascade(blend, 9.5f); // band = 0.99, starts at 9.01
        require(selection.index == 0 && selection.blend > 0.45f && selection.blend < 0.55f,
                "the end of a cascade blends into the next");
        selection = renderer::selectCascade(blend, 10.0f);
        require(selection.index == 1 && selection.blend == 0, "the next cascade starts crisp");
        selection = renderer::selectCascade(blend, 89.0f); // last band = 6.0, starts at 84
        require(selection.index == 2 && selection.blend > 0.8f && selection.blend < 0.9f,
                "the last cascade fades out towards the shadow distance");
        selection = renderer::selectCascade(blend, 90.0f);
        require(selection.index == 3 && selection.blend == 1, "beyond the distance is unshadowed");
        blend.transitionFraction = 0;
        selection = renderer::selectCascade(blend, 9.99f);
        require(selection.index == 0 && selection.blend == 0, "zero transition never blends");

        // ---- Orthographic views (ADR 0062) ----------------------------------------------------
        {
            renderer::CascadeView ortho;
            ortho.position = {0, 30, 0};
            ortho.forward = {0, -1, 0};
            ortho.right = {1, 0, 0};
            ortho.up = {0, 0, -1};
            ortho.orthographic = true;
            ortho.orthoHalfWidth = 8;
            ortho.orthoHalfHeight = 4.5f;
            const core::Vec3 orthoLight = normalized({0.4f, 1, 0.2f});
            const auto fitted = renderer::fitCascade(ortho, 0.05f, 60.0f, orthoLight, 2048, 20.0f);
            // The box's eight corners all land inside the fitted light-space square.
            for (const float sx : {-1.0f, 1.0f})
                for (const float sy : {-1.0f, 1.0f})
                    for (const float depth : {0.05f, 60.0f}) {
                        const core::Vec3 corner{ortho.position.x + sx * ortho.orthoHalfWidth,
                                                ortho.position.y - depth,
                                                ortho.position.z - sy * ortho.orthoHalfHeight};
                        const auto &m = fitted.viewProjection;
                        const float x = m.at(0, 0) * corner.x + m.at(0, 1) * corner.y +
                                        m.at(0, 2) * corner.z + m.at(0, 3);
                        const float y = m.at(1, 0) * corner.x + m.at(1, 1) * corner.y +
                                        m.at(1, 2) * corner.z + m.at(1, 3);
                        require(std::abs(x) <= 1.0f + 1e-3f && std::abs(y) <= 1.0f + 1e-3f,
                                "an orthographic slice corner must fall inside its cascade");
                    }
            // The radius depends only on the box and split depths, so a camera move reuses the fit
            // size and
            auto orthoMoved = ortho;
            orthoMoved.position.x += 0.0371f;
            const auto refit =
                renderer::fitCascade(orthoMoved, 0.05f, 60.0f, orthoLight, 2048, 20.0f);
            require(near(refit.radius, fitted.radius, 1e-6f),
                    "orthographic cascade size is independent of the camera position");
            auto bad = ortho;
            bad.orthoHalfWidth = 0;
            require(rejects([&] {
                        (void)renderer::fitCascade(bad, 0.05f, 60.0f, orthoLight, 2048, 20.0f);
                    }),
                    "an orthographic cascade view needs a positive size");
        }

        std::cout << "Cascade splits, fitting, texel snapping and blending passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
