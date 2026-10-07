#include "engine/navigation/navigation-system.hpp"
#include "engine/resources/navigation-data.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::invalid_argument("usage: fps_package_nav <starter-project-directory>");
        const std::filesystem::path projectRoot = argv[1];
        const auto scenePath = projectRoot / "scenes/starter_arena.fps";
        if (!std::filesystem::is_regular_file(scenePath))
            throw std::runtime_error("required starter scene is missing: " + scenePath.string());
        auto scene = fps::scene::Scene::load(scenePath);
        fps::resources::ResourceManager resources(projectRoot / "assets");
        auto entities = scene.worldEntities();
        for (auto &entity : entities)
            if (entity.gameObject)
                entity = fps::scene::resolveGameObjectInstance(resources, entity).entity;
        auto navigation = fps::navigation::NavigationSystem::bake(entities);
        const auto output = projectRoot / "assets/navigation/scenes/starter_arena.fpsnav";
        fps::resources::saveNavigationData(output, navigation);
        std::cout << "subsystem=package event=navigation-baked file=" << output.string() << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "subsystem=package event=navigation-bake-failed detail=" << error.what()
                  << '\n';
        return 1;
    }
}
