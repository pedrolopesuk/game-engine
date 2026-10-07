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

} // namespace fps::resources
