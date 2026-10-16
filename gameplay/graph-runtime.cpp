#include "gameplay/graph-runtime.hpp"

#include "engine/scene/game-object-blueprint.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace fps::gameplay {

void GameplayGraphRuntime::start(resources::ResourceManager &resources,
                                 const std::vector<scene::Entity> &entities,
                                 script::Bindings bindings) {
    stop();
    for (const auto &instance : entities) {
        if (!instance.gameObject)
            continue;
        try {
            const auto resolved = scene::resolveGameObjectInstance(resources, instance);
            const auto component =
                std::find_if(resolved.composition.components.begin(),
                             resolved.composition.components.end(), [](const auto &item) {
                                 return std::holds_alternative<scene::ScriptComponent>(item);
                             });
            if (component == resolved.composition.components.end())
                continue;
            const auto &settings = std::get<scene::ScriptComponent>(*component);
            const auto source =
                resources.loadGraph(resources::ResourceKind::VisualScript, settings.graphResource);
            if (!source) {
                messages.push_back("entity=" + std::to_string(instance.id) +
                                   " graph=" + settings.graphResource + " " +
                                   source.info.diagnostic.describe());
                continue;
            }
            auto graph = script::deserialize(source.data->contents);
            auto program = script::compile(graph, bindings);
            if (!program.valid()) {
                const auto &failure = program.diagnostics.front();
                const auto id = resources.identify(resources::ResourceKind::VisualScript,
                                                   settings.graphResource);
                (void)resources.reportFailure(id, "compile visual script", failure.message,
                                              "Fix the reported graph node, then retry Play.");
                messages.push_back(
                    "entity=" + std::to_string(instance.id) + " graph=" + settings.graphResource +
                    " node=" + std::to_string(failure.nodeId) + " detail=" + failure.message);
                continue;
            }
            ActiveScript active;
            active.instance =
                std::make_unique<script::Instance>(std::move(program), script::Limits{}, bindings);
            auto [found, inserted] = scripts.emplace(instance.id, std::move(active));
            if (inserted)
                emit(instance.id, "OnBegin");
            (void)found;
        } catch (const std::exception &error) {
            messages.push_back("entity=" + std::to_string(instance.id) +
                               " script-load-failed=" + error.what());
        }
    }
}

void GameplayGraphRuntime::advance(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0)
        return;
    tickRemainder += std::min(deltaSeconds, .25);
    constexpr double fixedStep = 1.0 / 60.0;
    std::size_t steps = 0;
    while (tickRemainder >= fixedStep && steps++ < 8) {
        for (auto &[entity, active] : scripts) {
            (void)entity;
            active.instance->advance(fixedStep);
            (void)active.instance->emit("OnTick", {fixedStep});
            collect(entity, active);
        }
        tickRemainder -= fixedStep;
    }
    if (steps > 8)
        tickRemainder = 0;
}

void GameplayGraphRuntime::hit(std::uint64_t entity, float damage) {
    emit(entity, "OnHit", {static_cast<double>(damage)});
}

void GameplayGraphRuntime::damaged(std::uint64_t entity, float amount, scene::DamageType type) {
    emit(entity, "OnDamaged",
         {static_cast<double>(amount), std::string(scene::damageTypeName(type))});
}

void GameplayGraphRuntime::defeated(std::uint64_t entity) {
    emit(entity, "OnDefeated");
}

void GameplayGraphRuntime::stop() {
    scripts.clear();
    tickRemainder = 0;
    messages.clear();
    output.clear();
}

const std::vector<std::string> &GameplayGraphRuntime::diagnostics() const noexcept {
    return messages;
}

const std::vector<std::string> &GameplayGraphRuntime::logs() const noexcept {
    return output;
}

void GameplayGraphRuntime::emit(std::uint64_t entity, std::string_view event,
                                const std::vector<script::Value> &arguments) {
    const auto found = scripts.find(entity);
    if (found == scripts.end())
        return;
    if (!found->second.instance->emit(event, arguments)) {
        if (!found->second.instance->failure().empty())
            messages.push_back("entity=" + std::to_string(entity) + " event=" + std::string(event) +
                               " detail=" + found->second.instance->failure());
    }
    collect(entity, found->second);
}

void GameplayGraphRuntime::collect(std::uint64_t entity, ActiveScript &active) {
    const auto &instanceLogs = active.instance->logs();
    for (; active.logCursor < instanceLogs.size(); ++active.logCursor)
        output.push_back("entity=" + std::to_string(entity) +
                         " message=" + instanceLogs[active.logCursor]);
    if (!active.instance->failure().empty())
        messages.push_back("entity=" + std::to_string(entity) +
                           " detail=" + active.instance->failure());
}

} // namespace fps::gameplay
