#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fps::resources {

struct BotTuningRow {
    std::string name;
    float speed = 0;
    float perceptionRange = 0;
    float reactionSeconds = 0;
    float aimErrorDegrees = 0;
    float engageDistance = 0;
};

// Version-1, closed typed table schema used by the bot-tuning runtime consumer.
struct DataTable {
    std::vector<BotTuningRow> botTuningRows;
    const BotTuningRow *findBotTuning(std::string_view name) const noexcept;
};

DataTable loadDataTable(const std::filesystem::path &path);
// Throws std::runtime_error with the loader's messages: per-row ranges, unique names, 1..1024 rows.
void validateDataTable(const DataTable &table);
// Canonical version-1 text (deterministic, tab-separated, shortest round-trip floats).
std::string serializeDataTable(const DataTable &table);
// Validates, writes a temporary file, reloads it through loadDataTable and atomically replaces
// `path`. On failure the existing file is untouched.
void saveDataTable(const std::filesystem::path &path, const DataTable &table);

} // namespace fps::resources
