#pragma once

// Editor-viewport cache of Blueprint-resolved instances (ADR 0049). Resolving re-reads and
// validates the Blueprint, which is too slow to repeat for every instance every frame, so the
// resolved render/collider fields are kept per entity until one of their inputs changes: the
// instance reference and overrides, the target id, the legacy physical-material record, the
// Blueprint file stamp, or an explicit invalidate() after the editor saves or reloads a Blueprint
// (file stamps can be too coarse to notice a save made within the same tick).

#include "engine/scene/scene.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

namespace fps::editor {

class ResolvedInstanceCache {
  public:
    struct Entry {
        scene::GameObjectInstance instance;
        std::uint32_t target = 0;
        std::string legacyMaterial;
        // Instance light/audio records override the Blueprint's (ADR 0050), so they are inputs.
        std::optional<scene::LightComponent> light;
        std::optional<scene::AudioEmitterComponent> audio;
        std::optional<scene::PostProcessVolumeComponent> postProcessVolume;
        std::optional<std::filesystem::file_time_type> stamp;
        std::uint64_t generation = 0;
        scene::Entity resolved;
        bool failed = false;
        bool valid = false;
    };

    // `entity` must be a Blueprint instance. `stamp` is the Blueprint file's write time, or
    // nullopt when it could not be read (the entry is then re-resolved next call). `resolve`
    // returns the resolved entity and throws on failure.
    template <typename Resolve>
    const Entry &get(const scene::Entity &entity,
                     std::optional<std::filesystem::file_time_type> stamp, Resolve &&resolve) {
        auto &cached = entries[entity.id];
        const bool fresh =
            cached.valid && cached.generation == generation &&
            cached.instance == *entity.gameObject && cached.target == entity.collider.target &&
            cached.legacyMaterial == entity.collider.physicalMaterial &&
            cached.light == entity.light && cached.audio == entity.audio &&
            cached.postProcessVolume == entity.postProcessVolume && stamp && cached.stamp == stamp;
        if (fresh)
            return cached;
        cached = {};
        cached.instance = *entity.gameObject;
        cached.target = entity.collider.target;
        cached.legacyMaterial = entity.collider.physicalMaterial;
        cached.light = entity.light;
        cached.audio = entity.audio;
        cached.postProcessVolume = entity.postProcessVolume;
        cached.stamp = stamp;
        cached.generation = generation;
        ++resolves;
        try {
            cached.resolved = resolve(entity);
        } catch (const std::exception &) {
            cached.failed = true;
        }
        cached.valid = stamp.has_value();
        return cached;
    }

    // Drops every cached resolution: called after a Blueprint is saved, reloaded or created.
    void invalidate() {
        ++generation;
    }
    void clear() {
        entries.clear();
        ++generation;
    }
    // Number of resolutions performed (diagnostics and tests).
    std::uint64_t resolveCount() const {
        return resolves;
    }

  private:
    std::unordered_map<std::uint64_t, Entry> entries;
    std::uint64_t generation = 0;
    std::uint64_t resolves = 0;
};

} // namespace fps::editor
