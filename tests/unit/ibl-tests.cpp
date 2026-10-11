#include "engine/renderer/ibl.hpp"
#include "engine/scene/scene-lights.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

// ADR 0054 image-based lighting: the CPU sky capture mirrors sky.frag, cube texel directions
// follow Vulkan's face layout, GGX prefiltering converges from the sharp sky to its average,
// the split-sum BRDF table matches known limits and half floats round correctly.

namespace {

using namespace fps::renderer;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance) {
    return std::abs(a - b) <= tolerance;
}

const SkyGradient sky{{.8f, .85f, .9f}, {.2f, .4f, .9f}, {.8f * .82f, .85f * .82f, .9f * .82f}};

void radiance() {
    const auto up = skyRadiance(sky, {0, 1, 0});
    const auto horizon = skyRadiance(sky, {1, 0, 0});
    const auto down = skyRadiance(sky, {0, -1, 0});
    require(near(up[2], sky.zenith[2], 1e-5f) && near(up[0], sky.zenith[0], 1e-5f) &&
                near(horizon[0], sky.horizon[0], 1e-5f),
            "the zenith and horizon match the authored gradient");
    require(near(down[0], .8f * .82f, 1e-5f), "below the horizon is the ground haze");
}

void directions() {
    const auto centre = [](std::uint32_t face) { return cubeTexelDirection(face, 1, 1, 3); };
    require(centre(0)[0] > .99f && centre(1)[0] < -.99f && centre(2)[1] > .99f &&
                centre(3)[1] < -.99f && centre(4)[2] > .99f && centre(5)[2] < -.99f,
            "face centres point along +X -X +Y -Y +Z -Z");
    // +X face: u grows towards -Z, v grows towards -Y (top row looks up).
    const auto topLeft = cubeTexelDirection(0, 0, 0, 2);
    require(topLeft[1] > 0 && topLeft[2] > 0, "+X face top-left texel looks up and towards +Z");
}

void prefilter() {
    require(prefilteredLevels(128) == 6 && prefilteredLevels(4) == 1 && prefilteredLevels(32) == 4,
            "mips stop at 4 texels");
    const auto cube = prefilterSky(sky, 32, 128);
    require(cube.levels == 4 && cube.mips[0].size() == 6u * 32 * 32 * 4 &&
                cube.mips[3].size() == 6u * 4 * 4 * 4,
            "every level stores six faces of RGBA");
    // +Y face centre: sharp zenith at mip 0, blurred towards the horizon at full roughness.
    const auto texel = [&](std::uint32_t level, std::uint32_t face) {
        const auto side = 32u >> level;
        const auto *p =
            &cube.mips[level]
                      [((static_cast<std::size_t>(face) * side + side / 2) * side + side / 2) * 4];
        return std::array<float, 3>{p[0], p[1], p[2]};
    };
    const auto sharp = texel(0, 2);
    const auto rough = texel(3, 2);
    require(near(sharp[0], sky.zenith[0], .02f), "mip 0 holds the sky radiance");
    require(rough[0] > sharp[0] + .05f && rough[0] < sky.horizon[0],
            "rough mips average in the brighter horizon");
    for (const auto &level : cube.mips)
        for (const auto value : level)
            require(std::isfinite(value) && value >= 0, "prefiltered texels are finite");
    bool rejected = false;
    try {
        (void)prefilterSky(sky, 48);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected, "non power-of-two capture sizes are rejected");
}

void brdfTable() {
    const auto lut = environmentBrdfLut(32, 256);
    require(lut.size() == 32u * 32 * 2, "two channels per texel");
    // Smooth surface seen head-on: almost all energy scales F0 (scale ~1, bias ~0).
    const float scale = lut[(0 * 32 + 31) * 2], bias = lut[(0 * 32 + 31) * 2 + 1];
    require(near(scale, 1.f, .08f) && bias < .05f, "smooth head-on reflection keeps F0");
    // Grazing angles raise the fresnel bias.
    require(lut[(0 * 32 + 0) * 2 + 1] > bias, "grazing angles add fresnel bias");
    for (const auto value : lut)
        require(std::isfinite(value) && value >= 0 && value <= 1.05f,
                "table values stay within energy limits");
}

// Reflections follow the Sky Light's source, like its ambient.
void reflectionSource() {
    fps::scene::WorldLighting world;
    world.horizonColor = {.8f, .8f, .8f};
    world.zenithColor = {.2f, .4f, .9f};
    fps::scene::LightingSetup none;
    const auto plain = fps::scene::reflectionSky(world, none);
    require(near(plain.ground.x, .8f * .82f, 1e-5f) && plain.zenith.z == .9f,
            "without a Sky Light reflections see the World Settings sky");
    fps::scene::Entity holder;
    fps::scene::LightComponent skyLight;
    skyLight.type = fps::scene::LightType::Sky;
    skyLight.skySource = fps::scene::SkyLightSource::SpecifiedColor;
    skyLight.color = {1, 0, 0, 1};
    skyLight.lowerColor = {0, 0, .5f, 1};
    skyLight.intensity = 2;
    holder.light = skyLight;
    fps::scene::LightingSetup specified;
    specified.sky = &holder;
    const auto red = fps::scene::reflectionSky(world, specified);
    require(red.zenith.x == 2 && red.zenith.y == 0 && red.horizon.x == 2 && red.ground.z == 1,
            "a specified-colour Sky Light replaces the reflected sky");
    skyLight.skySource = fps::scene::SkyLightSource::CapturedScene;
    skyLight.color = {1, .5f, 1, 1};
    skyLight.intensity = 1;
    holder.light = skyLight;
    const auto tinted = fps::scene::reflectionSky(world, specified);
    require(near(tinted.horizon.y, .4f, 1e-5f) && near(tinted.zenith.z, .9f, 1e-5f),
            "a captured-scene Sky Light tints the reflected sky");
}

void halves() {
    require(toHalf(0.f) == 0 && toHalf(1.f) == 0x3c00 && toHalf(-2.f) == 0xc000 &&
                toHalf(.5f) == 0x3800 && toHalf(65504.f) == 0x7bff && toHalf(1e9f) == 0x7bff,
            "half-float encoding");
}

} // namespace

int main() {
    try {
        radiance();
        directions();
        prefilter();
        brdfTable();
        halves();
        reflectionSource();
    } catch (const std::exception &error) {
        std::cerr << "ibl tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "ibl tests passed\n";
    return 0;
}
