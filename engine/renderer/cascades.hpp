#pragma once

// Cascaded shadow maps for the primary directional light (ADR 0053). Renderer-agnostic CPU math:
// the split scheme, the stable texel-snapped orthographic fit of each cascade and the cascade
// selection/blend that scene.frag mirrors. The Vulkan side only uploads the results.

#include "engine/core/camera.hpp"

#include <array>
#include <cstdint>

namespace fps::renderer {

// Upper bound of cascades (layers of the sun shadow depth array).
inline constexpr unsigned maxShadowCascades = 4;

// Unreal's Directional Light cascade controls: Dynamic Shadow Distance (metres), Num Dynamic
// Shadow Cascades, Cascade Distribution Exponent and Cascade Transition Fraction.
struct CascadeSettings {
    unsigned count = 3;
    float distance = 80.0f;
    float exponent = 3.0f;
    float transitionFraction = 0.1f;
    bool operator==(const CascadeSettings &) const = default;
};

inline constexpr float minCascadeDistance = 1.0f;
inline constexpr float maxCascadeDistance = 2000.0f;
inline constexpr float minCascadeExponent = 1.0f;
inline constexpr float maxCascadeExponent = 4.0f;
inline constexpr float maxCascadeTransition = 0.5f;

// Null when valid, otherwise the name of the first offending field (count, distance, exponent,
// transition-fraction).
const char *cascadeSettingsError(const CascadeSettings &settings);

// Cascade boundaries along the view axis: entries 0..count, [0] = near, [count] = far (the
// shadow distance). Practical split scheme: each boundary blends the linear and the logarithmic
// distribution by `lambda = (exponent - 1) / 3`, so exponent 1 is linear and 4 is fully
// logarithmic (cascades packed towards the camera); Unreal's default of 3 gives lambda 2/3.
// Unused entries repeat the far distance. Throws std::invalid_argument for non-finite input,
// near <= 0, far <= near, a count outside 1..4 or an exponent outside 1..4.
std::array<float, maxShadowCascades + 1> cascadeSplits(float nearPlane, float shadowDistance,
                                                       unsigned count, float exponent);

// Camera basis the cascades are fitted around: unit `forward`/`right`/`up`, depth along `forward`.
struct CascadeView {
    core::Vec3 position{};
    core::Vec3 forward{0, 0, -1};
    core::Vec3 right{1, 0, 0};
    core::Vec3 up{0, 1, 0};
    float tanHalfY = 0.5773f; // tan(vertical fov / 2)
    float aspect = 1;         // viewport width / height
    // Orthographic view (ADR 0062): the frustum is a box of 2 * orthoHalfWidth by
    // 2 * orthoHalfHeight metres; tanHalfY/aspect are ignored.
    bool orthographic = false;
    float orthoHalfWidth = 10;
    float orthoHalfHeight = 5;
};

// One fitted cascade: the light's orthographic view-projection (Vulkan depth 0..1) and the
// footprint the shader needs for its bias.
struct Cascade {
    core::Mat4 viewProjection;
    float splitNear = 0;
    float splitFar = 0;
    float radius = 0;         // half-size of the map in metres (slice sphere radius + slack)
    float texelWorldSize = 0; // metres covered by one shadow texel
    float depthRange = 0;     // metres between the near and far plane of the projection
    core::Vec3 center{};      // texel-snapped centre of the cascade in world space
    // What this fit was made for; a later frame may reuse it only while all of it still holds.
    core::Vec3 towardLight{};
    unsigned resolution = 0;
    float casterPadding = 0;
};

// How much larger than the slice's bounding sphere a cascade map is fitted (0.1 = 10 %). The
// slack is what lets a cascade be reused while the camera moves a little: a fit is kept until
// the slice sphere is no longer inside it. It costs 10 % texel density and saves re-rendering
// the cascade (a far cascade can stay valid for seconds of walking).
inline constexpr float cascadeFitSlack = 0.1f;

// Fits the bounding sphere of the camera frustum slice [splitNear, splitFar] and returns a
// rotation-independent orthographic cascade looking along -towardLight. The sphere radius does
// not depend on camera position or orientation, and the sphere centre is snapped to whole shadow
// texels in light space, so camera movement or rotation never makes shadow edges crawl or
// shimmer. `casterPadding` extends the projection towards the light so casters outside the slice
// (tall walls behind it) still shadow it. `towardLight` is a unit vector pointing at the light.
Cascade fitCascade(const CascadeView &view, float splitNear, float splitFar, core::Vec3 towardLight,
                   unsigned resolution, float casterPadding, float slack = 0.0f);

// Like fitCascade, but returns `previous` unchanged (the same matrix, bit for bit) while the
// new slice's bounding sphere still lies inside the previous fit (x, y and depth, in light
// space) and the split depths, light direction, resolution and caster padding are the same;
// otherwise it re-fits with `slack`. A reused cascade is cacheable by the renderer; a re-fit
// is texel-snapped, so the shadow texel grid never moves relative to the world and edges do
// not shimmer when it happens.
Cascade refitCascade(const Cascade &previous, const CascadeView &view, float splitNear,
                     float splitFar, core::Vec3 towardLight, unsigned resolution,
                     float casterPadding, float slack);

// All cascades of a frame. `farLimit` clamps the shadow distance to the camera far plane.
struct CascadeSet {
    unsigned count = 0;
    std::array<Cascade, maxShadowCascades> cascades{};
    std::array<float, maxShadowCascades + 1> splits{};
    float transitionFraction = 0;
};
// With `previous` (last frame's set) cascades are reused where `refitCascade` allows; `slack` 0
// and no `previous` fits every cascade exactly around its slice.
CascadeSet buildCascades(const CascadeView &view, float nearPlane, float farLimit,
                         const CascadeSettings &settings, core::Vec3 towardLight,
                         unsigned resolution, float casterPadding,
                         const CascadeSet *previous = nullptr, float slack = 0.0f);

// Which cascade shades a surface at `viewDepth` and how the shader blends it: `index` is the
// first cascade whose far split lies beyond the depth; `blend` 0..1 is how far the surface is
// into the transition band at the end of that cascade (band = transitionFraction * cascade
// length). For a non-last cascade the result is the mix of `index` and `index + 1`; for the last
// cascade it is the fade from shadowed (blend 0) to unshadowed (blend 1) at the shadow distance.
// `index == count` means beyond the shadow distance (fully unshadowed).
struct CascadeSelection {
    unsigned index = 0;
    float blend = 0;
};
CascadeSelection selectCascade(const CascadeSet &set, float viewDepth);

} // namespace fps::renderer
