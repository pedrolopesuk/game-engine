#include "projects/fps-editor/content-browser.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
} // namespace

int main() {
    try {
        const auto root =
            std::filesystem::temp_directory_path() /
            ("fps-content-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(root / "assets");
        fps::editor::ContentCollections collections(root);
        collections.create("Combat");
        collections.add("Combat", "gameobjects/rifle.fpsobj");
        collections.setTags("gameobjects/rifle.fpsobj", {"Weapons/Rifles", "Starter"});
        collections.save();
        fps::editor::ContentCollections loaded(root);
        loaded.load();
        require(loaded.members("Combat").size() == 1 &&
                    loaded.members("Combat").front() == "gameobjects/rifle.fpsobj",
                "collections should save and load project-relative members");
        require(loaded.tags("gameobjects/rifle.fpsobj").size() == 2,
                "asset tags should survive metadata round-trip");
        bool rejectedFuture = false;
        {
            std::ofstream file(root / ".fps-editor-content", std::ios::trunc);
            file << "fps-editor-content 999\n";
        }
        try {
            loaded.load();
        } catch (const std::exception &) {
            rejectedFuture = true;
        }
        require(rejectedFuture, "unknown metadata versions must fail safely");
        require(loaded.members("Combat").size() == 1,
                "failed version load must preserve the in-memory collection");
        std::filesystem::remove_all(root);
        std::cout << "Editor collections, tags, and metadata version checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Editor content test failure: " << error.what() << '\n';
        return 1;
    }
}
