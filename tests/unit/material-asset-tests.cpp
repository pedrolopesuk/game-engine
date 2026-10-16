#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/material-asset.hpp"
#include "engine/scene/scene.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

// ADR 0054 render materials: `.fpsmat` documents parse, round-trip, validate and reject bad data;
// instances store only overrides and resolve through their parent chain with cycle and depth
// limits; the shipped default material keeps the ADR 0043 look.

namespace {

using namespace fps;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *fragment) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(fragment) != std::string::npos)
            return;
        throw std::runtime_error(std::string("wrong rejection diagnostic for '") + fragment +
                                 "': " + error.what());
    }
    throw std::runtime_error(std::string("invalid data was accepted: ") + fragment);
}

scene::MaterialAsset brick() {
    scene::MaterialAsset asset;
    asset.name = "Brick";
    asset.baseColor = {.8f, .4f, .3f, 1};
    asset.baseColorTexture = "textures/brick_diff.png";
    asset.normalTexture = "textures/brick_nor.png";
    asset.ormTexture = "textures/brick_arm.jpg";
    asset.roughness = .9f;
    asset.metallic = .25f;
    asset.emissive = {0, .5f, 2};
    asset.blendMode = scene::MaterialBlendMode::Masked;
    asset.alphaCutoff = .3f;
    asset.twoSided = true;
    asset.uvMode = scene::MaterialUvMode::WorldTriplanar;
    asset.uvTiling = 4;
    return asset;
}

void roundTrip() {
    const auto asset = brick();
    const auto text = scene::serializeMaterial(asset);
    require(text.rfind("fps-material 1\n", 0) == 0, "material header missing");
    const auto document = scene::parseMaterialDocument(text);
    require(document.asset == asset, "material did not round-trip");
    require(document.overrides.size() == 19, "a full material sets every field");
    const auto refs = scene::references(asset);
    require(refs.size() == 3, "material should report its three textures");
}

void rejectsBadData() {
    rejects([] { scene::parseMaterialDocument("fps-material 2\nname \"A\"\n"); },
            "unsupported version 2");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nshininess 3\n"); },
            "unknown field 'shininess'");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nroughness 1.5\n"); }, "roughness");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nmetallic -1\n"); }, "metallic");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nblend-mode additive\n"); },
            "blend-mode");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nnormal-texture \"a.wav\"\n"); },
            "normal-texture");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nparent \"../up.fpsmat\"\n"); },
            "parent");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nroughness 0.5\nroughness 0.6\n"); },
            "duplicate field 'roughness'");
    rejects([] { scene::parseMaterialDocument("fps-material 1\nname \"\"\n"); }, "name");
    auto invalid = brick();
    invalid.uvTiling = 0;
    rejects([&] { scene::serializeMaterial(invalid); }, "uv-tiling");
}

void instances() {
    const auto parent = brick();
    auto instance = parent;
    instance.name = "Brick Wet";
    instance.parent = "materials/brick.fpsmat";
    instance.roughness = .2f;
    const auto text = scene::serializeMaterialInstance(instance, parent);
    const auto document = scene::parseMaterialDocument(text);
    require(document.overrides.size() == 3,
            "instance should store name, parent and roughness only");

    std::map<std::string, std::string> files{
        {"materials/brick.fpsmat", scene::serializeMaterial(parent)},
        {"materials/brick-wet.fpsmat", text},
        {"materials/brick-wet-red.fpsmat",
         "fps-material 1\nname \"Red\"\nparent \"materials/brick-wet.fpsmat\"\n"
         "base-color 1 0 0 1\n"}};
    const auto read = [&](const std::string &path) {
        const auto found = files.find(path);
        if (found == files.end())
            throw std::runtime_error("missing " + path);
        return found->second;
    };
    require(scene::resolveMaterial("materials/brick-wet.fpsmat", read) == instance,
            "instance did not resolve over its parent");
    const auto red = scene::resolveMaterial("materials/brick-wet-red.fpsmat", read);
    require(red.name == "Red" && red.roughness == .2f && red.baseColor[1] == 0 &&
                red.normalTexture == parent.normalTexture &&
                red.parent == "materials/brick-wet.fpsmat",
            "grandchild instance did not inherit through the chain");
    // A parent's name and link are never inherited.
    files["materials/unnamed.fpsmat"] =
        "fps-material 1\nparent \"materials/brick.fpsmat\"\nmetallic 1\n";
    const auto unnamed = scene::resolveMaterial("materials/unnamed.fpsmat", read);
    require(unnamed.name == "Material" && unnamed.metallic == 1 && unnamed.roughness == .9f,
            "unnamed instance inherited the parent's name");

    files["materials/a.fpsmat"] = "fps-material 1\nparent \"materials/b.fpsmat\"\n";
    files["materials/b.fpsmat"] = "fps-material 1\nparent \"materials/a.fpsmat\"\n";
    rejects([&] { scene::resolveMaterial("materials/a.fpsmat", read); }, "cycle");
    for (int level = 0; level < 9; ++level)
        files["materials/d" + std::to_string(level) + ".fpsmat"] =
            "fps-material 1\nparent \"" +
            (level == 8 ? std::string() : "materials/d" + std::to_string(level + 1) + ".fpsmat") +
            "\"\n";
    rejects([&] { scene::resolveMaterial("materials/d0.fpsmat", read); }, "parent levels");
    require(scene::resolveMaterial("materials/d1.fpsmat", read).parent == "materials/d2.fpsmat",
            "an eight-level chain should resolve");
    files["materials/broken.fpsmat"] =
        "fps-material 1\nparent \"materials/brick.fpsmat\"\nroughness 4\n";
    rejects([&] { scene::resolveMaterial("materials/broken.fpsmat", read); },
            "materials/broken.fpsmat");
    auto orphan = parent;
    orphan.parent.clear();
    rejects([&] { scene::serializeMaterialInstance(orphan, parent); }, "parent is empty");
}

void shippedDefault(const std::filesystem::path &assets) {
    const auto text = scene::readTextAsset(assets / "materials/default.fpsmat");
    const auto material = scene::parseMaterialDocument(text).asset;
    require(material.roughness == .72f && material.metallic == 0 && material.parent.empty() &&
                material.uvMode == scene::MaterialUvMode::WorldTriplanar,
            "default material must keep the ADR 0043 surface");
    require(scene::serializeMaterial(material) ==
                scene::serializeMaterial(
                    scene::parseMaterialDocument(scene::serializeMaterial(material)).asset),
            "default material is not stable when re-saved");
}

// Scene v21 stores the actor's render material after its texture and volume marker at the
// end of actors; older scene versions migrate to the engine default and bad references are
// rejected.
void sceneMaterialSlot() {
    const auto root = std::filesystem::temp_directory_path() /
                      ("fps-material-scene-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    const auto write = [&](const char *name, const std::string &text) {
        std::ofstream(root / name, std::ios::binary) << text;
    };
    try {
        scene::Scene level;
        const auto id = level.create("MetalBox", {}, true, {1, 1, 1, 1}, 1, 0, {});
        level.find(id)->materialAsset = "materials/polished-metal.fpsmat";
        level.save(root / "v20.fps");
        auto text = scene::readTextAsset(root / "v20.fps");
        const auto eraseLine = [](std::string &document, const std::string &prefix) {
            for (auto at = document.find(prefix); at != std::string::npos;
                 at = document.find(prefix)) {
                const auto end = document.find('\n', at);
                document.erase(at, end - at + 1);
            }
        };
        eraseLine(text, "post-process-volume ");
        // Version 20 has no PlayerStart team tag; strip the v22 " -1" suffix from each record.
        for (auto at = text.find("player-start "); at != std::string::npos;
             at = text.find("player-start ", at + 1)) {
            const auto end = text.find('\n', at);
            if (text.compare(end - 3, 3, " -1") == 0)
                text.erase(end - 3, 3);
        }
        text.replace(0, std::string("fps-scene 22").size(), "fps-scene 20");
        write("v20.fps", text);
        require(text.rfind("fps-scene 20\n", 0) == 0 &&
                    text.find("texture \"\"\nmaterial \"materials/polished-metal.fpsmat\"\n") !=
                        std::string::npos,
                "scene v20 writes the material record after the texture record");
        const auto loaded = scene::Scene::load(root / "v20.fps");
        require(loaded.find(id)->materialAsset == "materials/polished-metal.fpsmat" &&
                    std::count_if(loaded.entities().begin(), loaded.entities().end(),
                                  [](const auto &entity) {
                                      return entity.postProcessVolume &&
                                             entity.postProcessVolume->mode ==
                                                 scene::PostProcessVolumeMode::Unbound;
                                  }) == 1,
                "the material slot round-trips and v20 receives its migrated Unbound volume");

        auto v19 = text;
        v19.replace(0, std::string("fps-scene 20").size(), "fps-scene 19");
        eraseLine(v19, "world-game-mode ");
        eraseLine(v19, "player-start ");
        write("v19.fps", v19);
        require(scene::Scene::load(root / "v19.fps").find(id)->materialAsset ==
                    "materials/polished-metal.fpsmat",
                "v19 scenes migrate to the current scene while retaining render materials");
        auto v18 = v19;
        v18.replace(0, std::string("fps-scene 19").size(), "fps-scene 18");
        v18.erase(v18.find("material \""),
                  v18.find('\n', v18.find("material \"")) - v18.find("material \"") + 1);
        write("v18.fps", v18);
        require(scene::Scene::load(root / "v18.fps").find(id)->materialAsset.empty(),
                "v18 scenes migrate to the engine default material");

        auto bad = text;
        bad.replace(bad.find("polished-metal.fpsmat"), std::string("polished-metal.fpsmat").size(),
                    "polished-metal.png");
        write("bad.fps", bad);
        rejects([&] { (void)scene::Scene::load(root / "bad.fps"); }, ".fpsmat");
        level.find(id)->materialAsset = "../outside.fpsmat";
        rejects([&] { level.save(root / "outside.fps"); }, "outside project root");
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        throw;
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
}

void shippedSamples(const std::filesystem::path &assets) {
    for (const char *name : {"materials/polished-metal.fpsmat", "materials/glossy-plastic.fpsmat",
                             "materials/glow-panel.fpsmat"}) {
        const auto material = scene::parseMaterialDocument(scene::readTextAsset(assets / name));
        require(!material.asset.name.empty(), std::string("sample material loads: ") + name);
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("usage: fps_material_asset_tests <assets-root>");
        roundTrip();
        rejectsBadData();
        instances();
        shippedDefault(argv[1]);
        sceneMaterialSlot();
        shippedSamples(argv[1]);
    } catch (const std::exception &error) {
        std::cerr << "material asset tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "material asset tests passed\n";
    return 0;
}
