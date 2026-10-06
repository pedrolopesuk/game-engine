#include "engine/resources/resource-manager.hpp"
#include "engine/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

class TemporaryRoot {
  public:
    TemporaryRoot() {
        static std::uint64_t next = 0;
        path = std::filesystem::temp_directory_path() /
               ("fps-resource-manager-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
                std::to_string(next++));
        std::filesystem::create_directories(path);
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TemporaryRoot(const TemporaryRoot &) = delete;
    TemporaryRoot &operator=(const TemporaryRoot &) = delete;
    std::filesystem::path path;
};

void writeBytes(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output.write(reinterpret_cast<const char *>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("could not write resource fixture");
}

std::vector<std::uint8_t> bmp(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
    std::vector<std::uint8_t> bytes(58, 0);
    const auto word16 = [&](std::size_t offset, std::uint16_t value) {
        bytes[offset] = static_cast<std::uint8_t>(value);
        bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    };
    const auto word32 = [&](std::size_t offset, std::uint32_t value) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
    };
    bytes[0] = 'B';
    bytes[1] = 'M';
    word32(2, static_cast<std::uint32_t>(bytes.size()));
    word32(10, 54);
    word32(14, 40);
    word32(18, 1);
    word32(22, 1);
    word16(26, 1);
    word16(28, 24);
    word32(34, 4);
    bytes[54] = blue;
    bytes[55] = green;
    bytes[56] = red;
    return bytes;
}

void writeTriangle(const std::filesystem::path &root) {
    std::vector<std::uint8_t> data;
    const auto floatValue = [&](float value) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (unsigned shift = 0; shift < 32; shift += 8)
            data.push_back(static_cast<std::uint8_t>(bits >> shift));
    };
    for (const float value : {-1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f})
        floatValue(value);
    for (const auto value : std::array<std::uint16_t, 3>{0, 1, 2}) {
        data.push_back(static_cast<std::uint8_t>(value));
        data.push_back(static_cast<std::uint8_t>(value >> 8));
    }
    writeBytes(root / "triangle.bin", data);
    std::ofstream gltf(root / "triangle.gltf", std::ios::binary | std::ios::trunc);
    gltf
        << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"buffers":[{"uri":"triangle.bin","byteLength":42}],"bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-1,0,0],"max":[1,1,0]},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}]})";
    if (!gltf)
        throw std::runtime_error("could not write glTF resource fixture");
}

void touchLater(const std::filesystem::path &path) {
    std::error_code error;
    const auto current = std::filesystem::last_write_time(path, error);
    if (error)
        throw std::runtime_error("could not read source modification time");
    std::filesystem::last_write_time(path, current + std::chrono::seconds(3), error);
    if (error)
        throw std::runtime_error("could not advance source modification time");
}
} // namespace

int main() {
    try {
        using namespace fps::resources;
        TemporaryRoot project;
        TemporaryRoot source;
        std::filesystem::create_directories(project.path / "assets");
        std::filesystem::create_directories(project.path / "assets" / "imports");
        std::filesystem::create_directories(source.path);
        writeBytes(project.path / "assets" / "checker.bmp", bmp(220, 35, 45));
        writeBytes(source.path / "pixel.bmp", bmp(25, 160, 75));
        writeBytes(project.path / "assets" / "broken.bmp", {0x42, 0x4d});
        writeTriangle(source.path);
        std::filesystem::create_directories(project.path / "assets" / "models");
        std::filesystem::copy_file(source.path / "triangle.bin",
                                   project.path / "assets" / "models" / "triangle.bin");
        std::filesystem::copy_file(source.path / "triangle.gltf",
                                   project.path / "assets" / "models" / "triangle.gltf");

        ResourceManager manager(project.path / "assets");
        const auto stableId = manager.identify(ResourceKind::Image, "./checker.bmp");
        require(stableId == manager.identify(ResourceKind::Image, "checker.bmp") &&
                    stableId.value == "image://checker.bmp",
                "resource identity must normalize and remain project-relative");
        require(stableId != manager.identify(ResourceKind::Mesh, "checker.bmp"),
                "resource kind must be part of stable identity");

        auto missing = manager.loadImage("missing.bmp");
        require(missing.info.state == ResourceState::Missing &&
                    missing.info.diagnostic.code == ResourceError::MissingFile &&
                    missing.info.transitions == std::vector<ResourceState>{ResourceState::Missing,
                                                                           ResourceState::Loading,
                                                                           ResourceState::Missing},
                "missing requests must expose the explicit Missing -> Loading -> Missing path");
        const auto escaped = manager.loadImage("../outside.bmp");
        require(escaped.info.state == ResourceState::Failed &&
                    escaped.info.diagnostic.code == ResourceError::PathOutsideProject,
                "absolute or escaping paths must fail at the resource boundary");
        TemporaryRoot outside;
        writeBytes(outside.path / "escape.bmp", bmp(1, 2, 3));
        std::error_code symlinkError;
        std::filesystem::create_symlink(outside.path / "escape.bmp",
                                        project.path / "assets" / "escape.bmp", symlinkError);
        if (!symlinkError) {
            const auto symlink = manager.loadImage("escape.bmp");
            require(symlink.info.state == ResourceState::Failed &&
                        symlink.info.diagnostic.code == ResourceError::PathOutsideProject,
                    "canonical resource resolution must reject an external-file symlink");
        }
        const auto unsupported = manager.loadImage("unsupported.gif");
        require(unsupported.info.state == ResourceState::Failed &&
                    unsupported.info.diagnostic.code == ResourceError::UnsupportedFormat,
                "unsupported formats must be a first-class failed resource");

        auto first = manager.loadImage("checker.bmp");
        require(first.info.state == ResourceState::Ready && first.data &&
                    first.data->pixels[0] == 220 && first.info.revision == 1 &&
                    first.info.transitions == std::vector<ResourceState>{ResourceState::Missing,
                                                                         ResourceState::Loading,
                                                                         ResourceState::Ready},
                "real image import must publish a Ready resource after Loading");
        const auto reused = manager.loadImage("checker.bmp");
        require(reused.data == first.data && reused.info.revision == first.info.revision &&
                    manager.cachedBytes() == first.data->pixels.size(),
                "repeated requests must reuse a single cached immutable image snapshot");
        writeBytes(project.path / "assets" / "checker.bmp", bmp(15, 80, 230));
        touchLater(project.path / "assets" / "checker.bmp");
        const auto changed = manager.loadImage("checker.bmp");
        require(changed.info.id == stableId && changed.info.state == ResourceState::Ready &&
                    changed.info.revision > first.info.revision && changed.data != first.data &&
                    changed.data->pixels[0] == 15 && first.data->pixels[0] == 220,
                "same-path source changes must reload the stable id without invalidating old "
                "snapshots");
        const auto forced = manager.reloadImage("checker.bmp");
        require(forced.info.revision > changed.info.revision &&
                    forced.info.transitions[forced.info.transitions.size() - 2] ==
                        ResourceState::Loading,
                "explicit reload must traverse Loading and publish a new revision");

        auto sourceMesh = manager.loadMesh("models/triangle.gltf");
        require(sourceMesh.info.state == ResourceState::Ready &&
                    sourceMesh.info.sourceDependencies ==
                        std::vector<std::filesystem::path>{"models/triangle.bin"},
                "glTF runtime resources must report root-relative external buffer dependencies");
        auto changedBuffer = std::vector<std::uint8_t>(
            static_cast<std::size_t>(std::filesystem::file_size(source.path / "triangle.bin")));
        {
            std::ifstream input(project.path / "assets" / "models" / "triangle.bin",
                                std::ios::binary);
            require(
                static_cast<bool>(input.read(reinterpret_cast<char *>(changedBuffer.data()),
                                             static_cast<std::streamsize>(changedBuffer.size()))),
                "could not read glTF dependency fixture");
        }
        changedBuffer[0] ^= 0x20; // edit one POSITION float while keeping its size unchanged
        writeBytes(project.path / "assets" / "models" / "triangle.bin", changedBuffer);
        touchLater(project.path / "assets" / "models" / "triangle.bin");
        const auto sourceMeshReloaded = manager.loadMesh("models/triangle.gltf");
        require(sourceMeshReloaded.info.revision > sourceMesh.info.revision &&
                    sourceMeshReloaded.data != sourceMesh.data,
                "external buffer changes must invalidate/reload the dependent glTF resource");

        const auto broken = manager.loadImage("broken.bmp");
        require(broken.info.state == ResourceState::Failed &&
                    broken.info.diagnostic.code == ResourceError::ImportFailed &&
                    !broken.info.diagnostic.describe().empty(),
                (std::string(
                     "malformed assets must produce useful first-class import failures; state=") +
                 resourceStateName(broken.info.state) +
                 " code=" + std::to_string(static_cast<int>(broken.info.diagnostic.code)) +
                 " detail=" + broken.info.diagnostic.describe())
                    .c_str());
        writeBytes(project.path / "assets" / "broken.bmp", bmp(5, 6, 7));
        touchLater(project.path / "assets" / "broken.bmp");
        require(manager.reloadImage("broken.bmp").info.state == ResourceState::Ready,
                "repairing and retrying a failed import must recover without restart");

        const auto meshOutput = importMesh(source.path, "triangle.gltf", project.path / "assets");
        const auto imageOutput = importImage(source.path, "pixel.bmp", project.path / "assets");
        require(importMesh(source.path, "triangle.gltf", project.path / "assets") == meshOutput &&
                    importImage(source.path, "pixel.bmp", project.path / "assets") == imageOutput,
                "content-addressed reimports of identical source assets must preserve references");
        auto mesh = manager.loadMesh(meshOutput);
        auto image = manager.loadImage(imageOutput);
        require(mesh.info.state == ResourceState::Ready && mesh.data->indices.size() == 3 &&
                    image.info.state == ResourceState::Ready,
                "imported runtime mesh and image must load through the resource manager");
        const auto meshId = mesh.info.id;
        const auto imageId = image.info.id;
        require(mesh.info.origin == ResourceOrigin::ImportedRuntime &&
                    sourceMesh.info.origin == ResourceOrigin::ProjectSource &&
                    meshId.value.find(project.path.string()) == std::string::npos,
                "source and imported identities must be project-relative, never absolute paths");
        writeBytes(source.path / "pixel.bmp", bmp(120, 40, 210));
        touchLater(source.path / "pixel.bmp");
        const auto revisedImageOutput =
            importImage(source.path, "pixel.bmp", project.path / "assets");
        require(
            revisedImageOutput != imageOutput &&
                manager.loadImage(imageOutput).info.state == ResourceState::Ready &&
                manager.loadImage(revisedImageOutput).info.id != imageId,
            "changed source content must get a new imported id while old references stay valid");
        const std::array<std::pair<ResourceId, ResourceId>, 1> materialDependencies{{
            {meshId, imageId},
        }};
        manager.replaceDependencies(materialDependencies);
        manager.registerImportSource(meshId, "source://model-source/triangle.gltf");
        manager.registerImportSource(meshId, "source://duplicate-source/triangle.gltf");
        manager.registerImportSource(imageId, "source://model-source/pixel.bmp");
        manager.registerImportDependency(meshId, imageId);
        std::ifstream resourceIndex(project.path / "assets" / ".fps-resource-index",
                                    std::ios::binary);
        const std::string resourceIndexText((std::istreambuf_iterator<char>(resourceIndex)),
                                            std::istreambuf_iterator<char>());
        require(
            resourceIndexText.find(source.path.string()) == std::string::npos &&
                resourceIndexText.find(project.path.string()) == std::string::npos,
            "persistent resource provenance must not serialize machine-specific absolute paths");
        const auto dependencyInfo = manager.inspect(meshId);
        require(dependencyInfo.dependencies == std::vector<ResourceId>{imageId} &&
                    manager.inspect(imageId).dependents == std::vector<ResourceId>{meshId},
                "the scene material's mesh-to-texture dependency must be observable both ways");
        bool rejectedCycle = false;
        try {
            const std::array<std::pair<ResourceId, ResourceId>, 2> cycle{{
                {meshId, imageId},
                {imageId, meshId},
            }};
            manager.replaceDependencies(cycle);
        } catch (const std::invalid_argument &) {
            rejectedCycle = true;
        }
        require(rejectedCycle &&
                    manager.inspect(meshId).dependencies == std::vector<ResourceId>{imageId},
                "invalid dependency cycles must be rejected without replacing the active graph");
        const auto oldMeshRevision = mesh.info.revision;
        writeBytes(project.path / "assets" / imageOutput, bmp(200, 10, 40));
        touchLater(project.path / "assets" / imageOutput);
        const auto changedTexture = manager.loadImage(imageOutput);
        require(changedTexture.info.revision > image.info.revision &&
                    manager.inspect(meshId).revision > oldMeshRevision &&
                    manager.inspect(meshId).state == ResourceState::Ready,
                "changed texture must invalidate/reload its dependent mesh/material resource");
        const auto cookedImage = project.path / "assets" / imageOutput;
        std::filesystem::remove(cookedImage);
        require(manager.reloadImage(imageOutput).info.state == ResourceState::Missing &&
                    manager.inspect(meshId).state == ResourceState::Failed &&
                    manager.inspect(meshId).diagnostic.code == ResourceError::DependencyMissing,
                "deleted dependencies must invalidate consumers with an explicit failure");
        writeBytes(cookedImage, bmp(200, 10, 40));
        touchLater(cookedImage);
        require(manager.reloadImage(imageOutput).info.state == ResourceState::Ready &&
                    manager.inspect(meshId).state == ResourceState::Ready,
                "restoring a dependency must recover its consumer through reload");

        auto scene = fps::scene::Scene{};
        const auto actor = scene.create("resource_actor", {}, true, {1, 1, 1, 1}, 1, 0);
        scene.find(actor)->meshAsset = meshOutput;
        scene.find(actor)->textureAsset = imageOutput;
        scene.save(project.path / "resource-scene.fps");
        const auto reloadedScene = fps::scene::Scene::load(project.path / "resource-scene.fps");
        ResourceManager restarted(project.path / "assets");
        const auto afterRestartMesh =
            restarted.identify(ResourceKind::Mesh, reloadedScene.find(actor)->meshAsset);
        const auto afterRestartImage =
            restarted.identify(ResourceKind::Image, reloadedScene.find(actor)->textureAsset);
        const auto restartedMeshInfo = restarted.inspect(afterRestartMesh);
        const auto restartedImageInfo = restarted.inspect(afterRestartImage);
        require(
            afterRestartMesh == meshId && afterRestartImage == imageId &&
                restartedMeshInfo.dependencies == std::vector<ResourceId>{afterRestartImage} &&
                std::find(restartedMeshInfo.sourceReferences.begin(),
                          restartedMeshInfo.sourceReferences.end(),
                          "source://model-source/triangle.gltf") !=
                    restartedMeshInfo.sourceReferences.end() &&
                restartedMeshInfo.sourceReferences.size() == 2 &&
                std::find(restartedImageInfo.sourceReferences.begin(),
                          restartedImageInfo.sourceReferences.end(),
                          "source://model-source/pixel.bmp") !=
                    restartedImageInfo.sourceReferences.end(),
            "resource identities, provenance and dependencies must survive manager/scene reload");

        require(manager.unload(stableId).state == ResourceState::Missing &&
                    first.data->pixels[0] == 220 &&
                    manager.loadImage("checker.bmp").info.state == ResourceState::Ready,
                "unload must release the manager cache without dangling snapshots or changing ids");
        ResourceManager reopened(project.path / "assets");
        require(reopened.inspect(stableId).state == ResourceState::Missing &&
                    reopened.loadImage("checker.bmp").info.id == stableId,
                "application restart must rebuild cache state while preserving project-scoped ids");

        std::cout
            << "Resource IDs, state transitions, cache reuse, failure/retry, reload, dependency "
               "invalidation, project confinement and scene restart passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
