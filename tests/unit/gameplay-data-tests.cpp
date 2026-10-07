#include "engine/gameplay/gameplay-tags.hpp"
#include "engine/resources/resource-manager.hpp"
#include "gameplay/fps/bot.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

class TemporaryRoot {
  public:
    TemporaryRoot() {
        path = std::filesystem::temp_directory_path() /
               ("fps-gameplay-data-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(path / "assets");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    std::filesystem::path path;
};

void write(const std::filesystem::path &path, const std::string &contents) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << contents;
    if (!output)
        throw std::runtime_error("could not write gameplay data fixture");
}

constexpr auto tableText = "fps-data-table 1\n"
                           "schema=BotTuning\n"
                           "name\tspeed\tperception-range\treaction-seconds\t"
                           "aim-error-degrees\tengage-distance\n"
                           "StarterBot\t2.5\t30\t0.35\t3\t7\n";
} // namespace

int main() {
    try {
        using namespace fps;
        gameplay::GameplayTagRegistry tags;
        tags.loadText("fps-gameplay-tags 1\nGameplay\nGameplay.Bot\nGameplay.Bot.Starter\n");
        const auto bot = tags.find("Gameplay.Bot.Starter");
        const auto botParent = tags.find("Gameplay.Bot");
        require(bot && botParent && tags.matches(bot, botParent),
                "hierarchical tag query must match declared parents");
        require(!tags.matches(botParent, bot), "tag hierarchy must not match child in reverse");
        const auto stable = gameplay::GameplayTagRegistry::stableId("Gameplay.Bot.Starter");
        gameplay::GameplayTagRegistry reordered;
        reordered.loadText("fps-gameplay-tags 1\nGameplay\nGameplay.Bot\nGameplay.Bot.Starter\n");
        require(reordered.find("Gameplay.Bot.Starter") == stable,
                "tag IDs must not depend on registry instance or load order");
        bool badParent = false;
        try {
            tags.loadText("fps-gameplay-tags 1\nGameplay.Bot.Child\n");
        } catch (const std::exception &) {
            badParent = true;
        }
        require(badParent && tags.find("Gameplay.Bot.Starter") == bot,
                "invalid tag reload must diagnose missing ancestry without replacing registry");
        bool badVersion = false;
        try {
            tags.loadText("fps-gameplay-tags 2\nGameplay\n");
        } catch (const std::exception &) {
            badVersion = true;
        }
        require(badVersion, "unsupported tag registry version must fail");

        TemporaryRoot fixture;
        const auto tablePath = fixture.path / "assets" / "bot-tuning.fpstable";
        write(tablePath, tableText);
        resources::ResourceManager manager(fixture.path / "assets");
        const auto tableId =
            manager.identify(resources::ResourceKind::DataTable, "bot-tuning.fpstable");
        require(tableId.value == "table://bot-tuning.fpstable",
                "data table uses stable project-relative ResourceManager identity");
        auto table = manager.loadDataTable("bot-tuning.fpstable");
        require(table && table.data->botTuningRows.size() == 1,
                "typed table rows load through ResourceManager");
        const auto *row = table.data->findBotTuning("StarterBot");
        require(row && gameplay::botConfigFromTableRow(*row).reactionSeconds == .35f,
                "the bot runtime config adapts the typed table row");
        require(manager.inspect(tableId).state == resources::ResourceState::Ready,
                "loaded data table is visible as a ready ResourceManager resource");

        write(tablePath, "fps-data-table 2\n");
        auto invalid = manager.reloadDataTable("bot-tuning.fpstable");
        require(!invalid && invalid.info.state == resources::ResourceState::Failed &&
                    invalid.info.diagnostic.describe().find("version-1") != std::string::npos,
                "unsupported table version must fail with actionable import diagnostics");
        write(tablePath, std::string(tableText) + "StarterBot\t2.5\t30\t0.35\t3\t7\n");
        invalid = manager.reloadDataTable("bot-tuning.fpstable");
        require(!invalid &&
                    invalid.info.diagnostic.message.find("duplicate row") != std::string::npos,
                "duplicate typed row keys must fail validation");
        auto invalidRange = std::string(tableText);
        invalidRange.replace(invalidRange.find("2.5"), 3, "20");
        write(tablePath, invalidRange);
        invalid = manager.reloadDataTable("bot-tuning.fpstable");
        require(!invalid && invalid.info.diagnostic.message.find("outside supported ranges") !=
                                std::string::npos,
                "typed table numeric bounds must reject invalid bot tuning");
        auto unsupported = manager.loadDataTable("wrong.txt");
        require(!unsupported &&
                    unsupported.info.diagnostic.code == resources::ResourceError::UnsupportedFormat,
                "data table resource rejects unsupported extensions");

        // Editor writers: canonical serialization, validation and atomic replacement.
        const auto editedPath = fixture.path / "assets" / "edited.fpstable";
        resources::DataTable edited;
        edited.botTuningRows.push_back({"Scout", 4.5f, 40, .2f, 6.5f, 12});
        edited.botTuningRows.push_back({"Heavy", 1.5f, 25, .6f, 2, 9});
        resources::saveDataTable(editedPath, edited);
        const auto reloadedTable = resources::loadDataTable(editedPath);
        require(reloadedTable.botTuningRows.size() == 2 &&
                    reloadedTable.findBotTuning("Scout")->aimErrorDegrees == 6.5f &&
                    reloadedTable.findBotTuning("Heavy")->speed == 1.5f,
                "saved data tables must reload with identical typed values");
        require(resources::serializeDataTable(reloadedTable) ==
                    resources::serializeDataTable(edited),
                "data table serialization must be deterministic");
        auto badTable = edited;
        badTable.botTuningRows[1].name = "Scout";
        bool tableRejected = false;
        try {
            resources::saveDataTable(editedPath, badTable);
        } catch (const std::runtime_error &) {
            tableRejected = true;
        }
        require(tableRejected &&
                    resources::loadDataTable(editedPath).botTuningRows[1].name == "Heavy",
                "invalid table edits must be rejected without touching the saved file");

        const auto tagsPath = fixture.path / "assets" / "edited.fptags";
        gameplay::GameplayTagRegistry::save(tagsPath,
                                            {"Gameplay", "Gameplay.Bot", "Gameplay.Bot.Scout"});
        gameplay::GameplayTagRegistry savedTags;
        savedTags.load(tagsPath);
        require(
            savedTags.find("Gameplay.Bot.Scout") &&
                savedTags.matches(savedTags.find("Gameplay.Bot.Scout"), savedTags.find("Gameplay")),
            "saved gameplay tags must reload with their hierarchy");
        bool tagsRejected = false;
        try {
            gameplay::GameplayTagRegistry::save(tagsPath, {"Orphan.Child"});
        } catch (const std::exception &) {
            tagsRejected = true;
        }
        gameplay::GameplayTagRegistry unchangedTags;
        unchangedTags.load(tagsPath);
        require(tagsRejected && unchangedTags.find("Gameplay.Bot.Scout"),
                "invalid tag edits must be rejected without touching the saved file");

        std::cout << "Gameplay tags and data tables passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
