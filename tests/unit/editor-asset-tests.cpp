#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/material-import.hpp"
#include "projects/fps-editor/asset-browser.hpp"
#include "projects/fps-editor/gameplay-asset-editors.hpp"
#include "projects/fps-editor/project.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
template <typename Function> void rejects(Function function, const char *text) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(text) == std::string::npos)
            throw std::runtime_error("wrong importer failure; expected " + std::string(text) +
                                     ", got: " + error.what());
        return;
    }
    throw std::runtime_error("invalid model import was accepted; expected diagnostic: " +
                             std::string(text));
}
struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-editor-assets-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "fixture directory required");
    }
    ~TemporaryRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
std::size_t indexOf(const fps::editor::AssetBrowser &browser, const std::string &path) {
    const auto &entries = browser.entries();
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto &entry) {
        return entry.relativePath.generic_string() == path;
    });
    require(found != entries.end(), ("missing browser entry " + path).c_str());
    return static_cast<std::size_t>(found - entries.begin());
}
void write(const std::filesystem::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
    require(static_cast<bool>(file), "fixture write failed");
}
void writeBytes(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    require(static_cast<bool>(file), "binary image fixture write failed");
}
void writeTestWave(const std::filesystem::path &path, bool valid = true) {
    std::filesystem::create_directories(path.parent_path());
    std::array<std::uint8_t, 46> bytes{};
    const auto text = [&](std::size_t offset, const char *value) {
        for (std::size_t index = 0; index < 4; ++index)
            bytes[offset + index] = static_cast<std::uint8_t>(value[index]);
    };
    const auto put16 = [&](std::size_t offset, std::uint16_t value) {
        bytes[offset] = static_cast<std::uint8_t>(value);
        bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    };
    const auto put32 = [&](std::size_t offset, std::uint32_t value) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
    };
    text(0, "RIFF");
    put32(4, static_cast<std::uint32_t>(bytes.size() - 8));
    text(8, "WAVE");
    text(12, "fmt ");
    put32(16, 16);
    put16(20, valid ? 1 : 3);
    put16(22, 1);
    put32(24, 8000);
    put32(28, 16000);
    put16(32, 2);
    put16(34, 16);
    text(36, "data");
    put32(40, 2);
    put16(44, 4096);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char *>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    require(static_cast<bool>(file), "WAV fixture write failed");
}
void appendU32(std::vector<std::uint8_t> &bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}
void appendFloat(std::vector<std::uint8_t> &bytes, float value) {
    appendU32(bytes, std::bit_cast<std::uint32_t>(value));
}
void makeTriangleModel(const std::filesystem::path &root) {
    std::vector<std::uint8_t> binary;
    for (const float value : {-1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f})
        appendU32(binary, std::bit_cast<std::uint32_t>(value));
    binary.insert(binary.end(), {0, 0, 1, 0, 2, 0});
    {
        std::ofstream file(root / "triangle.bin", std::ios::binary);
        file.write(reinterpret_cast<const char *>(binary.data()),
                   static_cast<std::streamsize>(binary.size()));
    }
    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
        "\"indices\":1}]}],"
        "\"buffers\":[{\"uri\":\"triangle.bin\",\"byteLength\":42}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},"
        "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
        "\"min\":[-1,0,0],\"max\":[1,1,0]},"
        "{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]} ";
    write(root / "triangle.gltf", json);
    auto glbJson = json;
    const auto uri = glbJson.find("\"uri\":\"triangle.bin\",");
    glbJson.erase(uri, std::string("\"uri\":\"triangle.bin\",").size());
    while (glbJson.size() % 4)
        glbJson.push_back(' ');
    std::vector<std::uint8_t> glb;
    appendU32(glb, 0x46546c67);
    appendU32(glb, 2);
    const auto binaryPadded = (binary.size() + 3) & ~std::size_t(3);
    appendU32(glb, static_cast<std::uint32_t>(12 + 8 + glbJson.size() + 8 + binaryPadded));
    appendU32(glb, static_cast<std::uint32_t>(glbJson.size()));
    appendU32(glb, 0x4e4f534a);
    glb.insert(glb.end(), glbJson.begin(), glbJson.end());
    appendU32(glb, static_cast<std::uint32_t>(binaryPadded));
    appendU32(glb, 0x004e4942);
    glb.insert(glb.end(), binary.begin(), binary.end());
    while (glb.size() % 4)
        glb.push_back(0);
    write(root / "triangle.glb",
          std::string(reinterpret_cast<const char *>(glb.data()), glb.size()));
}
void makeAnimatedTriangle(const std::filesystem::path &root) {
    std::vector<std::uint8_t> binary;
    for (const float value : {-.5f, 0.f, 0.f, .5f, 0.f, 0.f, 0.f, 1.f, 0.f})
        appendFloat(binary, value);
    binary.insert(binary.end(), 12, 0); // Three JOINTS_0 VEC4 values, all skin joint 0.
    for (const float value : {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f})
        appendFloat(binary, value);
    binary.insert(binary.end(), {0, 0, 1, 0, 2, 0});
    while (binary.size() % 4)
        binary.push_back(0);
    for (const float value :
         {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, -.5f, 0.f, 1.f})
        appendFloat(binary, value);
    for (const float value : {0.f, 1.f})
        appendFloat(binary, value);
    for (const float value : {0.f, 0.f, 0.f, 0.f, 1.f, 0.f})
        appendFloat(binary, value);
    writeBytes(root / "animated.bin", binary);
    write(root / "animated.gltf",
          "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
          "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"skin\":0,"
          "\"children\":[1]},{\"name\":\"flag-tip\"}],"
          "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,"
          "\"JOINTS_0\":1,\"WEIGHTS_0\":2},\"indices\":3}]}],"
          "\"skins\":[{\"joints\":[1],\"inverseBindMatrices\":4}],"
          "\"animations\":[{\"name\":\"wave\",\"samplers\":[{\"input\":5,"
          "\"output\":6,\"interpolation\":\"LINEAR\"}],\"channels\":[{"
          "\"sampler\":0,\"target\":{\"node\":1,\"path\":\"translation\"}}]}],"
          "\"buffers\":[{\"uri\":\"animated.bin\",\"byteLength\":200}],"
          "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},"
          "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":12},"
          "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},"
          "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":6},"
          "{\"buffer\":0,\"byteOffset\":104,\"byteLength\":64},"
          "{\"buffer\":0,\"byteOffset\":168,\"byteLength\":8},"
          "{\"buffer\":0,\"byteOffset\":176,\"byteLength\":24}],"
          "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,"
          "\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5121,\"count\":3,"
          "\"type\":\"VEC4\"},{\"bufferView\":2,\"componentType\":5126,\"count\":3,"
          "\"type\":\"VEC4\"},{\"bufferView\":3,\"componentType\":5123,\"count\":3,"
          "\"type\":\"SCALAR\"},{\"bufferView\":4,\"componentType\":5126,\"count\":1,"
          "\"type\":\"MAT4\"},{\"bufferView\":5,\"componentType\":5126,\"count\":2,"
          "\"type\":\"SCALAR\"},{\"bufferView\":6,\"componentType\":5126,\"count\":2,"
          "\"type\":\"VEC3\"}]} ");
}
} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_editor_asset_tests <built-assets-root>");
        {
            // Thumbnail blocks: a uniform image is one block, transparent pixels emit nothing,
            // and the blocks cover exactly the opaque pixels with their colours.
            constexpr auto side = fps::editor::AssetThumbnail::extent;
            std::vector<std::uint8_t> uniform(side * side * 4, 200);
            const auto one = fps::editor::thumbnailBlocks(uniform);
            require(one.size() == 1 && one[0].x0 == 0 && one[0].y0 == 0 && one[0].x1 == side &&
                        one[0].y1 == side,
                    "uniform thumbnail must merge into one block");
            require(
                fps::editor::thumbnailBlocks(std::vector<std::uint8_t>(side * side * 4, 0)).empty(),
                "fully transparent thumbnail must produce no blocks");
            std::vector<std::uint8_t> pattern(side * side * 4);
            for (std::uint32_t y = 0; y < side; ++y)
                for (std::uint32_t x = 0; x < side; ++x) {
                    const auto offset = (static_cast<std::size_t>(y) * side + x) * 4;
                    const std::uint8_t value = static_cast<std::uint8_t>((x / 3 + y / 5) % 4 * 60);
                    pattern[offset] = value;
                    pattern[offset + 1] = static_cast<std::uint8_t>(255 - value);
                    pattern[offset + 2] = 7;
                    pattern[offset + 3] = x == y ? 0 : 255;
                }
            std::vector<int> covered(side * side, 0);
            for (const auto &block : fps::editor::thumbnailBlocks(pattern))
                for (std::uint32_t y = block.y0; y < block.y1; ++y)
                    for (std::uint32_t x = block.x0; x < block.x1; ++x) {
                        const auto offset = (static_cast<std::size_t>(y) * side + x) * 4;
                        require(block.color[0] == pattern[offset] &&
                                    block.color[1] == pattern[offset + 1] &&
                                    block.color[3] == pattern[offset + 3],
                                "thumbnail block colour must match its pixels");
                        ++covered[y * side + x];
                    }
            for (std::uint32_t i = 0; i < side * side; ++i)
                require(covered[i] == (pattern[i * 4 + 3] != 0 ? 1 : 0),
                        "thumbnail blocks must cover each opaque pixel exactly once");
        }
        using namespace fps;
        resources::ResourceManager builtResources(argv[1]);
        editor::AssetBrowser built(argv[1], &builtResources);
        built.refresh();
        require(built.scanError().empty(), "built asset scan must succeed");
        for (const auto *path : {"checker.bmp", "player.cfg", "weapon.cfg", "test-rifle.fpsobj"}) {
            const auto index = indexOf(built, path);
            require(built.entries()[index].status == editor::AssetStatus::Unchecked,
                    "listing must not silently import or claim readiness");
            built.validate(index);
            require(built.entries()[index].status == editor::AssetStatus::Ready,
                    "required runtime assets must pass their real importers");
        }
        const auto checkerIndex = indexOf(built, "checker.bmp");
        require(built.entries()[checkerIndex].resourceId == "image://checker.bmp",
                "project image entries must expose a stable resource identity");
        const auto thumbnailDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        const fps::editor::AssetThumbnail *checkerThumbnail = nullptr;
        while (!checkerThumbnail && std::chrono::steady_clock::now() < thumbnailDeadline) {
            checkerThumbnail = built.thumbnail(checkerIndex);
            if (!checkerThumbnail)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        require(checkerThumbnail && checkerThumbnail->rgba.size() == 24 * 24 * 4,
                "asset previews must be generated asynchronously and cached");
        require(built.thumbnail(checkerIndex) == checkerThumbnail,
                "repeated thumbnail requests must reuse the cached preview");
        TemporaryRoot fixture;
        TemporaryRoot modelSource;
        TemporaryRoot project;
        std::filesystem::create_directories(project.path / "assets");
        const std::vector<std::uint8_t> onePixelPng{
            0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
            0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
            0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
            0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99,
            0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
        writeBytes(modelSource.path / "pixel.png", onePixelPng);
        const auto decodedPng = resources::loadImage(modelSource.path, "pixel.png");
        require(decodedPng.width == 1 && decodedPng.height == 1 &&
                    decodedPng.pixels == std::vector<std::uint8_t>{255, 0, 0, 255},
                "PNG decoding must produce the expected owned RGBA8 pixel");
        const auto pngReference =
            resources::importImage(modelSource.path, "pixel.png", project.path / "assets");
        require(pngReference.ends_with(".png") &&
                    resources::loadImage(project.path / "assets", pngReference).pixels ==
                        decodedPng.pixels &&
                    resources::importImage(modelSource.path, "pixel.png",
                                           project.path / "assets") == pngReference,
                "PNG material import must preserve pixels and deduplicate by source bytes");
        write(modelSource.path / "broken.jpg", "invalid jpeg");
        rejects([&] { resources::loadImage(modelSource.path, "broken.jpg"); },
                "invalid or oversized image");
        auto newProject = editor::ProjectDocument::create(project.path / "Demo.fpsproj");
        const auto loadedProject = editor::ProjectDocument::load(newProject.file);
        require(loadedProject.assetRoot() == project.path / "assets" &&
                    loadedProject.startupScene == std::filesystem::path("scenes/main.fps") &&
                    scene::Scene::load(loadedProject.sceneFile()).entities().size() ==
                        scene::Scene::defaultArena().entities().size(),
                "new/open project must persist asset and startup-scene paths");
        auto saveAsScene = scene::Scene::defaultArena();
        saveAsScene.create("saved_as_actor", {}, true, {1, 1, 1, 1}, 1, 0);
        saveAsScene.save(project.path / "scenes" / "saved-as.fps");
        newProject.startupScene = "scenes/saved-as.fps";
        newProject.save();
        const auto reopenedProject = editor::ProjectDocument::load(newProject.file);
        require(reopenedProject.startupScene == std::filesystem::path("scenes/saved-as.fps") &&
                    scene::Scene::load(reopenedProject.sceneFile()).entities().size() ==
                        scene::Scene::defaultArena().entities().size() + 1,
                "Save As project metadata must reopen the newly saved startup scene");
        const auto textureReference =
            resources::importBitmap(argv[1], "checker.bmp", project.path / "assets");
        require(textureReference.starts_with("imports/texture-") &&
                    textureReference.ends_with(".bmp") &&
                    resources::loadBitmap(project.path / "assets", textureReference).pixels ==
                        resources::loadBitmap(argv[1], "checker.bmp").pixels,
                "BMP texture import must copy validated pixels into a portable project asset");
        require(resources::importBitmap(argv[1], "checker.bmp", project.path / "assets") ==
                    textureReference,
                "reimporting identical pixels must reuse the content-addressed texture");
        makeTriangleModel(modelSource.path);
        makeAnimatedTriangle(modelSource.path);
        {
            std::ifstream jsonFile(modelSource.path / "animated.gltf", std::ios::binary);
            const std::string json((std::istreambuf_iterator<char>(jsonFile)),
                                   std::istreambuf_iterator<char>());
            auto badWeightsJson = json;
            const auto bufferUri = badWeightsJson.find("animated.bin");
            badWeightsJson.replace(bufferUri, std::string("animated.bin").size(),
                                   "bad-weights.bin");
            write(modelSource.path / "bad-weights.gltf", badWeightsJson);
            std::ifstream binaryFile(modelSource.path / "animated.bin", std::ios::binary);
            std::vector<std::uint8_t> badWeights((std::istreambuf_iterator<char>(binaryFile)),
                                                 std::istreambuf_iterator<char>());
            std::fill(badWeights.begin() + 48, badWeights.begin() + 96, std::uint8_t{0});
            writeBytes(modelSource.path / "bad-weights.bin", badWeights);
            rejects(
                [&] {
                    resources::importMesh(modelSource.path, "bad-weights.gltf",
                                          project.path / "assets");
                },
                "positive sum");
        }
        const auto importedReference =
            resources::importMesh(modelSource.path, "triangle.gltf", project.path / "assets");
        require(importedReference.starts_with("imports/model-") &&
                    importedReference.ends_with(".fpsmesh") &&
                    !std::filesystem::path(importedReference).is_absolute(),
                "model import must return a portable project-relative cooked path");
        const auto cooked = resources::loadMesh(project.path / "assets", importedReference);
        require(cooked.vertices.size() == 3 &&
                    cooked.indices == std::vector<std::uint32_t>{0, 1, 2} &&
                    std::abs(cooked.authoredSize.x - 2) < .001f &&
                    std::abs(cooked.authoredSize.y - 1) < .001f,
                "GLTF geometry and source dimensions must survive cook/reload");
        const auto animatedReference =
            resources::importMesh(modelSource.path, "animated.gltf", project.path / "assets");
        const auto animated = resources::loadMesh(project.path / "assets", animatedReference);
        require(animated.skeleton.size() == 2 && animated.skeleton[1].name == "flag-tip" &&
                    animated.skeleton[1].parent == 0 && animated.skin.size() == 3 &&
                    animated.skin[0].joints[0] == 1 && animated.skin[0].weights[0] == 1 &&
                    std::abs(animated.skeleton[1].inverseBind[13] + .5f) < .001f &&
                    animated.animations.size() == 1 && animated.animations[0].name == "wave" &&
                    animated.animations[0].channels[0].keys.size() == 2,
                "glTF import must retain skeleton hierarchy, skin joint mapping and clip tracks");
        {
            const auto source = project.path / "assets" / animatedReference;
            std::ifstream binaryFile(source, std::ios::binary);
            std::vector<std::uint8_t> malformed((std::istreambuf_iterator<char>(binaryFile)),
                                                std::istreambuf_iterator<char>());
            require(malformed.size() > 32, "cooked v2 skeletal mesh fixture must be non-empty");
            const std::array<std::uint8_t, 4> nonFiniteValue{0, 0, 192, 127};
            std::copy(nonFiniteValue.begin(), nonFiniteValue.end(), malformed.end() - 4);
            writeBytes(project.path / "assets" / "malformed-v2.fpsmesh", malformed);
            rejects([&] { resources::loadMesh(project.path / "assets", "malformed-v2.fpsmesh"); },
                    "invalid animation key value");
        }
        resources::ResourceManager animationResources(project.path / "assets");
        scene::GameObjectBlueprint animatedBlueprint{
            "Animated Triangle",
            {scene::MeshComponent{animatedReference}, scene::AnimationComponent{"wave", 1, true}}};
        scene::saveGameObjectBlueprint(project.path / "assets" / "animated.fpsobj",
                                       animatedBlueprint);
        const auto resolvedAnimation =
            scene::resolveGameObjectInstance(animationResources, "animated.fpsobj");
        require(resolvedAnimation.components.size() == 2 &&
                    animationResources
                            .inspect(animationResources.identify(
                                resources::ResourceKind::GameObject, "animated.fpsobj"))
                            .state == resources::ResourceState::Ready,
                "Blueprint animation settings must resolve against a skeletal mesh clip");
        auto missingClip = animatedBlueprint;
        std::get<scene::AnimationComponent>(missingClip.components.back()).clip = "missing";
        scene::saveGameObjectBlueprint(project.path / "assets" / "missing-clip.fpsobj",
                                       missingClip);
        rejects(
            [&] { scene::resolveGameObjectInstance(animationResources, "missing-clip.fpsobj"); },
            "not present in its mesh resource");
        {
            std::vector<std::uint8_t> legacy{'F', 'P', 'S', 'M', 'E', 'S', 'H', '1'};
            appendU32(legacy, 3);
            appendU32(legacy, 3);
            for (const auto value : {2.f, 1.f, .01f})
                appendFloat(legacy, value);
            for (const auto &vertex : {std::array<float, 8>{-.5f, -.5f, 0, 0, 0, 1, 0, 0},
                                       std::array<float, 8>{.5f, -.5f, 0, 0, 0, 1, 1, 0},
                                       std::array<float, 8>{0, .5f, 0, 0, 0, 1, .5f, 1}})
                for (const auto value : vertex)
                    appendFloat(legacy, value);
            for (const auto index : {0u, 1u, 2u})
                appendU32(legacy, index);
            writeBytes(project.path / "assets" / "legacy-v1.fpsmesh", legacy);
            const auto legacyMesh =
                resources::loadMesh(project.path / "assets", "legacy-v1.fpsmesh");
            require(legacyMesh.vertices.size() == 3 && legacyMesh.indices.size() == 3 &&
                        legacyMesh.skeleton.empty() && legacyMesh.animations.empty(),
                    ".fpsmesh v1 static assets must remain readable");
            require(std::string(legacy.begin(), legacy.begin() + 8) == "FPSMESH1",
                    "legacy compatibility fixture must retain its original version header");
        }
        write(modelSource.path / "triangle-material.gltf",
              "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
              "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
              "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
              "\"indices\":1,\"material\":0}]}],"
              "\"buffers\":[{\"uri\":\"triangle.bin\",\"byteLength\":42}],"
              "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,"
              "\"byteOffset\":36,\"byteLength\":6}],"
              "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,"
              "\"count\":3,\"type\":\"SCALAR\"}],\"images\":[{\"uri\":\"pixel.png\"}],"
              "\"textures\":[{\"source\":0}],\"materials\":[{\"pbrMetallicRoughness\":{"
              "\"baseColorFactor\":[0.5,1,1,1],\"baseColorTexture\":{\"index\":0}}}]} ");
        const auto modelWithMaterial = resources::importModel(
            modelSource.path, "triangle-material.gltf", project.path / "assets");
        require(modelWithMaterial.meshAsset.ends_with(".fpsmesh") &&
                    modelWithMaterial.baseColorTexture == pngReference &&
                    modelWithMaterial.hasBaseColorMaterial &&
                    modelWithMaterial.baseColor[0] == .5f && modelWithMaterial.baseColor[3] == 1,
                "glTF external base-color texture and factor must become the scene material");
        // ADR 0054 Material editor: Create writes a valid base material; an instance opens with
        // its resolved values and saves only what differs from its parent.
        {
            const auto assets = project.path / "assets";
            const auto created =
                editor::createGameplayAsset(assets, {}, editor::GameplayAssetKind::Material);
            require(created.generic_string() == "materials/new-material.fpsmat" &&
                        scene::parseMaterialDocument(scene::readTextAsset(assets / created))
                                .asset.name == "New Material",
                    "Create > Material writes a valid .fpsmat");
            scene::MaterialAsset parent;
            parent.name = "Parent";
            parent.roughness = .9f;
            parent.normalStrength = 2;
            scene::saveTextAsset(assets / "materials/parent.fpsmat",
                                 scene::serializeMaterial(parent));
            scene::saveTextAsset(assets / "materials/child.fpsmat",
                                 "fps-material 1\nname \"Child\"\nparent "
                                 "\"materials/parent.fpsmat\"\nmetallic 1\n");
            editor::GameplayAssetEditor materialEditor;
            materialEditor.openFile(assets / "materials/child.fpsmat", "materials/child.fpsmat");
            auto &child = std::get<scene::MaterialAsset>(materialEditor.value);
            require(materialEditor.kind == editor::GameplayAssetKind::Material &&
                        child.metallic == 1 && child.roughness == .9f && child.normalStrength == 2,
                    "an instance opens with its parent's values resolved");
            child.roughness = .3f;
            const auto saved = materialEditor.serialized();
            const auto document = scene::parseMaterialDocument(saved);
            require(document.overrides.size() == 4 && document.asset.roughness == .3f &&
                        document.asset.metallic == 1 &&
                        saved.find("normal-strength") == std::string::npos,
                    "an instance saves name, parent and its overrides only");
        }
        // ADR 0054: the whole metallic-roughness material imports and becomes a .fpsmat.
        write(modelSource.path / "triangle-pbr.gltf",
              "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
              "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
              "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
              "\"indices\":1,\"material\":0}]}],"
              "\"buffers\":[{\"uri\":\"triangle.bin\",\"byteLength\":42}],"
              "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,"
              "\"byteOffset\":36,\"byteLength\":6}],"
              "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,"
              "\"count\":3,\"type\":\"SCALAR\"}],\"images\":[{\"uri\":\"pixel.png\"}],"
              "\"textures\":[{\"source\":0}],\"materials\":[{\"doubleSided\":true,"
              "\"alphaMode\":\"MASK\",\"alphaCutoff\":0.25,\"emissiveFactor\":[1,0.5,0],"
              "\"normalTexture\":{\"index\":0,\"scale\":0.5},"
              "\"occlusionTexture\":{\"index\":0,\"strength\":0.75},"
              "\"pbrMetallicRoughness\":{\"metallicFactor\":0,\"roughnessFactor\":0.4,"
              "\"metallicRoughnessTexture\":{\"index\":0}}}]} ");
        const auto pbrModel =
            resources::importModel(modelSource.path, "triangle-pbr.gltf", project.path / "assets");
        const auto &pbr = pbrModel.material;
        require(pbrModel.hasBaseColorMaterial && pbr.normalTexture == pngReference &&
                    pbr.ormTexture == pngReference && pbr.normalScale == .5f && pbr.metallic == 0 &&
                    pbr.roughness == .4f && pbr.occlusionStrength == .75f &&
                    pbr.emissive[1] == .5f && pbr.alphaMode == 1 && pbr.alphaCutoff == .25f &&
                    pbr.doubleSided,
                "glTF normal, packed ORM, factors, alpha mode and double-sided must import");
        const auto materialReference =
            scene::importModelMaterial(pbrModel, project.path / "assets");
        require(materialReference.rfind("imports/material-", 0) == 0 &&
                    scene::importModelMaterial(pbrModel, project.path / "assets") ==
                        materialReference,
                "imported materials are content-addressed and reused");
        const auto pbrMaterial =
            scene::parseMaterialDocument(
                scene::readTextAsset(project.path / "assets" / materialReference))
                .asset;
        require(pbrMaterial.normalTexture == pngReference && pbrMaterial.roughness == .4f &&
                    pbrMaterial.blendMode == scene::MaterialBlendMode::Masked &&
                    pbrMaterial.twoSided && pbrMaterial.uvMode == scene::MaterialUvMode::Mesh,
                "the imported .fpsmat keeps the glTF material");
        require(
            scene::importModelMaterial(resources::ImportedModel{}, project.path / "assets").empty(),
            "models without a glTF material keep the engine default");
        write(modelSource.path / "triangle-unlit.gltf",
              "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
              "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
              "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
              "\"indices\":1,\"material\":0}]}],"
              "\"buffers\":[{\"uri\":\"triangle.bin\",\"byteLength\":42}],"
              "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,"
              "\"byteOffset\":36,\"byteLength\":6}],"
              "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,"
              "\"count\":3,\"type\":\"SCALAR\"}],\"extensionsUsed\":[\"KHR_materials_unlit\"],"
              "\"materials\":[{\"extensions\":{\"KHR_materials_unlit\":{}}}]} ");
        rejects(
            [&] {
                resources::importModel(modelSource.path, "triangle-unlit.gltf",
                                       project.path / "assets");
            },
            "unsupported glTF material extension");
        require(resources::importMesh(modelSource.path, "triangle.gltf", project.path / "assets") ==
                    importedReference,
                "reimport must reuse content-addressed cooked output");
        const auto binaryModel = resources::loadMesh(modelSource.path, "triangle.glb");
        require(binaryModel.vertices.size() == 3 && binaryModel.indices.size() == 3,
                "binary GLB buffers must use the real static geometry importer");
        auto modelScene = scene::Scene{};
        const auto modelActor = modelScene.create("triangle", {}, true, {1, 1, 1, 1}, 1, 0);
        modelScene.find(modelActor)->meshAsset = importedReference;
        modelScene.find(modelActor)->textureAsset = textureReference;
        modelScene.save(project.path / "assets" / "model-scene.fps");
        const auto loadedScene = scene::Scene::load(project.path / "assets" / "model-scene.fps");
        require(loadedScene.find(modelActor)->meshAsset == importedReference,
                "scene format must store only the project-relative cooked mesh path");
        require(loadedScene.find(modelActor)->textureAsset == textureReference,
                "scene v6 must round-trip a project-relative texture assignment");
        rejects([&] { resources::loadMesh(modelSource.path, "../outside.glb"); },
                "outside source/project root");
        write(modelSource.path / "bad.gltf", "{not gltf");
        rejects([&] { resources::loadMesh(modelSource.path, "bad.gltf"); }, "invalid glTF/GLB");
        std::filesystem::copy_file(std::filesystem::path(argv[1]) / "checker.bmp",
                                   modelSource.path / "source.bmp");
        resources::ResourceManager linkedResources(project.path / "assets");
        auto linked = editor::AssetBrowser(project.path / "assets", &linkedResources);
        linked.addLinkedFolder(modelSource.path);
        linked.refresh();
        linked.refresh(); // cancel/supersede an in-flight preview generation safely
        require(linked.sourceCount() == 2 &&
                    linked.entries()[indexOf(linked, "triangle.gltf")].source == 1,
                "linked source folders must appear as separately addressable roots");
        const auto linkedModel = indexOf(linked, "triangle.gltf");
        linked.validate(linkedModel);
        require(linked.entries()[linkedModel].status == editor::AssetStatus::Ready,
                "linked model source must use the actual static glTF importer");
        require(linked.importModel(linkedModel, project.path / "assets") == importedReference,
                "drag import from linked folder must produce a project-owned portable reference");
        const auto importedModelId =
            linkedResources.identify(resources::ResourceKind::Mesh, importedReference);
        const auto importedProvenance = linkedResources.inspect(importedModelId).sourceReferences;
        require(std::find(importedProvenance.begin(), importedProvenance.end(),
                          "source://" + linked.sourceName(1) + "/triangle.gltf") !=
                        importedProvenance.end() &&
                    linked.entries()[linkedModel].resourceId ==
                        "source://" + linked.sourceName(1) + "/triangle.gltf",
                "linked source identity and project import provenance must be visible without an "
                "absolute path");
        require(linkedResources.loadMesh(importedReference).info.state ==
                    resources::ResourceState::Ready,
                "cooked linked mesh must enter the project resource system");
        const auto modelThumbnailDeadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(5);
        const fps::editor::AssetThumbnail *modelThumbnail = nullptr;
        while (!modelThumbnail && std::chrono::steady_clock::now() < modelThumbnailDeadline) {
            modelThumbnail = linked.thumbnail(linkedModel);
            if (!modelThumbnail)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        bool hasMeshPreview = false;
        if (modelThumbnail) {
            for (std::size_t alpha = 3; alpha < modelThumbnail->rgba.size(); alpha += 4)
                hasMeshPreview = hasMeshPreview || modelThumbnail->rgba[alpha] != 0;
        }
        require(hasMeshPreview,
                "static mesh thumbnails must rasterize source geometry asynchronously");
        const auto sourceBitmap = indexOf(linked, "source.bmp");
        linked.validate(sourceBitmap);
        require(linked.entries()[sourceBitmap].status == editor::AssetStatus::Ready &&
                    linked.importTexture(sourceBitmap, project.path / "assets") == textureReference,
                "linked BMP texture must validate and cook into project-owned content-addressed "
                "assets");
        linked.refresh();
        require(std::none_of(linked.entries().begin(), linked.entries().end(),
                             [](const editor::AssetEntry &entry) {
                                 return entry.relativePath == ".fps-resource-index";
                             }),
                "the internal provenance/dependency index must not appear as a user asset");
        resources::ResourceManager fixtureResources(fixture.path);
        editor::AssetBrowser browser(fixture.path, &fixtureResources);
        browser.refresh();
        require(browser.entries().size() == 4 && browser.scanError().empty(),
                "empty asset root must show all required missing assets");
        require(browser.entries()[indexOf(browser, "weapon.cfg")].status ==
                    editor::AssetStatus::Missing,
                "required missing weapon must be identifiable");
        const auto source = std::filesystem::path(argv[1]);
        std::filesystem::copy_file(source / "checker.bmp", fixture.path / "checker.bmp");
        std::filesystem::copy_file(source / "player.cfg", fixture.path / "player.cfg");
        std::filesystem::copy_file(source / "weapon.cfg", fixture.path / "weapon.cfg");
        std::filesystem::create_directory(fixture.path / "nested");
        std::filesystem::copy_file(source / "checker.bmp", fixture.path / "nested" / "image.BMP");
        writeTestWave(fixture.path / "tone.wav");
        writeTestWave(fixture.path / "bad.wav", false);
        write(fixture.path / "bot-tuning.fpstable",
              "fps-data-table 1\nschema=BotTuning\n"
              "name\tspeed\tperception-range\treaction-seconds\t"
              "aim-error-degrees\tengage-distance\nStarterBot\t2.5\t30\t0.35\t3\t7\n");
        write(fixture.path / "gameplay-tags.fptags",
              "fps-gameplay-tags 1\nGameplay\nGameplay.Bot\nGameplay.Bot.Starter\n");
        std::filesystem::create_directory(fixture.path / "graphs");
        write(fixture.path / "graphs/valid.fpsgraph",
              "fps-graph 1\nnode 1 event \"OnBegin\" bool \"false\" 1 \"then\" exec 0 0\n");
        write(fixture.path / "graphs/invalid.fpsgraph",
              "fps-graph 1\nnode 9 call \"missing-native\" bool \"false\" 0\n");
        animation::AnimationGraph browserGraph;
        browserGraph.entryState = "idle";
        browserGraph.nodes = {{"idle-clip", animation::GraphNodeKind::Clip, "wave"}};
        browserGraph.states = {{"idle", "idle-clip"}};
        animation::saveGraph(fixture.path / "graphs/valid.fpanim", browserGraph);
        scene::Scene::defaultArena().save(fixture.path / "arena.fps");
        const auto navScene = scene::Scene::defaultArena();
        const auto navEntities = navScene.worldEntities();
        const auto navData = navigation::NavigationSystem::bake(navEntities);
        resources::saveNavigationData(fixture.path / "navigation/arena.fpsnav", navData);
        write(fixture.path / "broken.bmp", "bad BMP");
        write(fixture.path / "broken.fps", "fps-scene 99\n");
        write(fixture.path / "mesh.fbx", "unsupported mesh");
        browser.refresh();
        require(browser.scanError().empty(), "nested asset scan must succeed");
        for (const auto *path : {"nested/image.BMP", "arena.fps"}) {
            const auto index = indexOf(browser, path);
            browser.validate(index);
            require(browser.entries()[index].status == editor::AssetStatus::Ready,
                    "nested/case-normalized BMP and versioned scene must validate");
        }
        const auto navigationIndex = indexOf(browser, "navigation/arena.fpsnav");
        browser.validate(navigationIndex);
        require(browser.entries()[navigationIndex].status == editor::AssetStatus::Ready &&
                    browser.entries()[navigationIndex].resourceId ==
                        "nav://navigation/arena.fpsnav",
                "Content Drawer must validate baked navigation as a stable project resource");
        browser.updateNavigationStaleness(navData.sourceSignature + 1);
        require(browser.entries()[navigationIndex].status == editor::AssetStatus::Stale &&
                    browser.entries()[navigationIndex].detail.find("Stale:") != std::string::npos,
                "Content Drawer must diagnose navigation data baked from stale scene geometry");
        browser.updateNavigationStaleness(navData.sourceSignature);
        require(browser.entries()[navigationIndex].status == editor::AssetStatus::Ready,
                "Content Drawer must clear stale status when the active source matches");
        const auto graphIndex = indexOf(browser, "graphs/valid.fpsgraph");
        browser.validate(graphIndex);
        require(browser.entries()[graphIndex].type == "Visual Script Graph" &&
                    browser.entries()[graphIndex].status == editor::AssetStatus::Ready &&
                    browser.entries()[graphIndex].resourceId == "script://graphs/valid.fpsgraph",
                "Content Drawer must discover, identify and compile visual script graph assets");
        const auto invalidGraph = indexOf(browser, "graphs/invalid.fpsgraph");
        browser.validate(invalidGraph);
        require(browser.entries()[invalidGraph].status == editor::AssetStatus::Failed &&
                    browser.entries()[invalidGraph].detail.find("missing-native") !=
                        std::string::npos,
                "Content Drawer must surface graph compilation failures inline");
        const auto animationGraph = indexOf(browser, "graphs/valid.fpanim");
        browser.validate(animationGraph);
        require(browser.entries()[animationGraph].type == "Animation Graph" &&
                    browser.entries()[animationGraph].status == editor::AssetStatus::Ready &&
                    browser.entries()[animationGraph].resourceId ==
                        "animgraph://graphs/valid.fpanim",
                "Content Drawer must discover and parse animation graph resources");
        for (const auto *path : {"broken.bmp", "broken.fps"}) {
            const auto index = indexOf(browser, path);
            browser.validate(index);
            require(browser.entries()[index].status == editor::AssetStatus::Failed &&
                        browser.entries()[index].detail.find("failed") != std::string::npos,
                    "corrupt assets must show actionable importer errors");
        }
        const auto tone = indexOf(browser, "tone.wav");
        browser.validate(tone);
        require(
            browser.entries()[tone].type == "Audio" &&
                browser.entries()[tone].status == editor::AssetStatus::Ready &&
                browser.entries()[tone].resourceId == "audio://tone.wav" &&
                browser.entries()[tone].detail.find("8000 Hz") != std::string::npos,
            "Content Drawer audio validation must expose stable identity and useful WAV metadata");
        const auto tuningTable = indexOf(browser, "bot-tuning.fpstable");
        browser.validate(tuningTable);
        require(browser.entries()[tuningTable].status == editor::AssetStatus::Ready &&
                    browser.entries()[tuningTable].resourceId == "table://bot-tuning.fpstable" &&
                    browser.entries()[tuningTable].detail.find("StarterBot | speed") !=
                        std::string::npos,
                "Content Drawer must display validated typed table rows read-only");
        const auto tagRegistry = indexOf(browser, "gameplay-tags.fptags");
        browser.validate(tagRegistry);
        require(browser.entries()[tagRegistry].type == "Gameplay Tags" &&
                    browser.entries()[tagRegistry].status == editor::AssetStatus::Ready &&
                    browser.entries()[tagRegistry].detail.find("3 canonical gameplay tags") !=
                        std::string::npos,
                "Content Drawer must validate and summarize the hierarchical tag registry");
        const auto badTone = indexOf(browser, "bad.wav");
        browser.validate(badTone);
        require(browser.entries()[badTone].status == editor::AssetStatus::Failed &&
                    browser.entries()[badTone].detail.find("audio load failed") !=
                        std::string::npos,
                "Content Drawer must show actionable audio resource diagnostics");
        std::filesystem::copy_file(source / "checker.bmp", fixture.path / "loose.bmp");
        browser.refresh();
        const auto loose = indexOf(browser, "loose.bmp");
        browser.validate(loose);
        require(browser.entries()[loose].status == editor::AssetStatus::Ready &&
                    browser.entries()[loose].resourceId == "image://loose.bmp",
                "Content Drawer validation must expose the manager identity and Ready state");
        std::filesystem::remove(fixture.path / "loose.bmp");
        browser.refresh();
        const auto missingLoose = indexOf(browser, "loose.bmp");
        require(
            browser.entries()[missingLoose].status == editor::AssetStatus::Missing &&
                browser.entries()[missingLoose].resourceId == "image://loose.bmp",
            "deleted project resources must remain visible as Missing under the same stable ID");
        browser.refresh();
        require(browser.entries()[indexOf(browser, "arena.fps")].status ==
                        editor::AssetStatus::Ready &&
                    browser.entries()[indexOf(browser, "broken.bmp")].status ==
                        editor::AssetStatus::Failed,
                "a rescan must keep validation results for unchanged files");
        write(fixture.path / "arena.fps", "fps-scene 99\n");
        std::filesystem::last_write_time(
            fixture.path / "arena.fps",
            std::filesystem::last_write_time(fixture.path / "arena.fps") + std::chrono::seconds(2));
        browser.refresh();
        require(browser.entries()[indexOf(browser, "arena.fps")].status ==
                    editor::AssetStatus::Unchecked,
                "a rescan must reset the result of a file that changed");
        scene::Scene::defaultArena().save(fixture.path / "arena.fps");
        const auto unsupported = indexOf(browser, "mesh.fbx");
        browser.validate(unsupported);
        require(browser.entries()[unsupported].status == editor::AssetStatus::Unsupported,
                "no fake success for an unimplemented mesh importer");
        const auto config = indexOf(browser, "player.cfg");
        write(fixture.path / "player.cfg", "version=99\n");
        browser.validate(config);
        require(browser.entries()[config].status == editor::AssetStatus::Failed &&
                    browser.entries()[config].detail.find("correct assets/player.cfg") !=
                        std::string::npos,
                "player failure must retain asset correction guidance");
        std::filesystem::copy_file(source / "player.cfg", fixture.path / "player.cfg",
                                   std::filesystem::copy_options::overwrite_existing);
        browser.validate(config);
        require(browser.entries()[config].status == editor::AssetStatus::Ready,
                "repair and revalidate must recover without restarting");
        std::filesystem::remove(fixture.path / "player.cfg");
        browser.validate(config);
        require(browser.entries()[config].status == editor::AssetStatus::Missing,
                "deletion between scan and validation must be safe");
        // A symlink must never permit the importer to read outside the selected root.
        TemporaryRoot outside;
        write(outside.path / "weapon.cfg", "version=1\n");
        std::error_code linkError;
        std::filesystem::create_symlink(outside.path / "weapon.cfg", fixture.path / "escape.cfg",
                                        linkError);
        if (!linkError) {
            browser.refresh();
            const auto escape = indexOf(browser, "escape.cfg");
            browser.validate(escape);
            require(browser.entries()[escape].status == editor::AssetStatus::Failed &&
                        browser.entries()[escape].detail.find("outside project root") !=
                            std::string::npos,
                    "external symlink must be rejected before loading");
            std::filesystem::copy_file(source / "player.cfg", fixture.path / "player.cfg");
            std::filesystem::create_symlink(fixture.path / "weapon.cfg",
                                            fixture.path / "nested" / "player.cfg");
            browser.refresh();
            const auto alias = indexOf(browser, "nested/player.cfg");
            browser.validate(alias);
            require(browser.entries()[alias].status == editor::AssetStatus::Failed &&
                        browser.entries()[alias].detail.find("renamed alias") != std::string::npos,
                    "renamed tuning symlink must not validate another unrelated config");
        } else {
            std::cout << "Symlink fixture unavailable: " << linkError.message() << '\n';
        }
        browser.refresh();
        const auto readyAgain = indexOf(browser, "checker.bmp");
        require(browser.entries()[readyAgain].status == editor::AssetStatus::Unchecked,
                "Refresh must discard stale validation results");
        editor::AssetBrowser missing(fixture.path / "missing");
        missing.refresh();
        require(!missing.scanError().empty(), "missing root must surface a scan error");
        TemporaryRoot crowded;
        for (int file = 0; file < 520; ++file) {
            write(crowded.path / (std::to_string(file) + ".txt"), "data");
        }
        editor::AssetBrowser bounded(crowded.path);
        bounded.refresh();
        require(bounded.entries().size() <= 516 &&
                    bounded.scanError().find("limit") != std::string::npos,
                "large listings must stop at a bounded size and identify truncation");
        std::cout
            << "Editor asset listing, real importer validation, failure/recovery, nested paths, "
               "missing assets, unsupported formats and scan bounds passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
