#pragma once

#include "engine/resources/resource-manager.hpp"
#include "engine/scene/scene.hpp"
#include "engine/script/script.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fps::gameplay {

// One runtime-world owner shared by sandbox and editor Play. Script VM state is transient.
class GameplayGraphRuntime {
  public:
    void start(resources::ResourceManager &resources, const std::vector<scene::Entity> &entities,
               script::Bindings bindings = {});
    void advance(double deltaSeconds);
    void hit(std::uint64_t entity, float damage);
    // Health events for an entity's graph (ADR 0064): OnDamaged(amount, damage type name) for each
    // hit and OnDefeated when that damage killed it. Graphs with no matching event ignore them.
    void damaged(std::uint64_t entity, float amount, scene::DamageType type);
    void defeated(std::uint64_t entity);
    void stop();
    const std::vector<std::string> &diagnostics() const noexcept;
    const std::vector<std::string> &logs() const noexcept;

  private:
    struct ActiveScript {
        std::unique_ptr<script::Instance> instance;
        std::size_t logCursor = 0;
    };
    std::unordered_map<std::uint64_t, ActiveScript> scripts;
    std::vector<std::string> messages;
    std::vector<std::string> output;
    double tickRemainder = 0;
    void emit(std::uint64_t entity, std::string_view event,
              const std::vector<script::Value> &arguments = {});
    void collect(std::uint64_t entity, ActiveScript &active);
};

} // namespace fps::gameplay
