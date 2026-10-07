#include "engine/resources/data-table.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace fps::resources {
namespace {
std::vector<std::string> split(std::string_view line) {
    std::vector<std::string> result;
    std::size_t start = 0;
    while (true) {
        const auto tab = line.find('\t', start);
        const auto end = tab == std::string_view::npos ? line.size() : tab;
        result.emplace_back(line.substr(start, end - start));
        if (tab == std::string_view::npos)
            break;
        start = tab + 1;
    }
    return result;
}

float number(const std::string &text, std::string_view field) {
    float value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        !std::isfinite(value))
        throw std::runtime_error("data table: invalid float in column '" + std::string(field) +
                                 "'");
    return value;
}

void validate(const BotTuningRow &row) {
    if (row.name.empty() || row.name.size() > 64 ||
        row.name.find_first_of("\t\r\n") != std::string::npos)
        throw std::runtime_error("data table: row name must be 1-64 characters without tabs");
    if (row.speed < .1f || row.speed > 10 || row.perceptionRange < 1 || row.perceptionRange > 100 ||
        row.reactionSeconds < 0 || row.reactionSeconds > 10 || row.aimErrorDegrees < 0 ||
        row.aimErrorDegrees > 45 || row.engageDistance < 1 ||
        row.engageDistance > row.perceptionRange)
        throw std::runtime_error("data table: bot tuning row '" + row.name +
                                 "' contains values outside supported ranges");
}
} // namespace

const BotTuningRow *DataTable::findBotTuning(std::string_view name) const noexcept {
    for (const auto &row : botTuningRows)
        if (row.name == name)
            return &row;
    return nullptr;
}

DataTable loadDataTable(const std::filesystem::path &path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error)
        throw std::runtime_error("data table: source file cannot be read");
    if (size > 256 * 1024)
        throw std::runtime_error("data table exceeds 256 KiB");
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("data table: source file cannot be read");
    std::string header, schema;
    const auto readLine = [&](std::string &line) {
        if (!std::getline(file, line))
            return false;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        return true;
    };
    if (!readLine(header) || header != "fps-data-table 1" || !readLine(schema) ||
        schema != "schema=BotTuning")
        throw std::runtime_error("data table: unsupported version; expected version-1 "
                                 "fps-data-table and schema=BotTuning");
    std::string columns;
    if (!readLine(columns) ||
        columns !=
            "name\tspeed\tperception-range\treaction-seconds\taim-error-degrees\tengage-distance")
        throw std::runtime_error("data table: BotTuning columns do not match version 1 schema");
    DataTable result;
    std::unordered_set<std::string> names;
    std::string line;
    while (readLine(line)) {
        if (line.empty() || line.front() == '#')
            continue;
        const auto fields = split(line);
        constexpr std::array<std::string_view, 6> labels{
            "name",           "speed", "perception-range", "reaction-seconds", "aim-error-degrees",
            "engage-distance"};
        if (fields.size() != labels.size())
            throw std::runtime_error(
                "data table: each row must contain exactly six tab-separated cells");
        BotTuningRow row{fields[0],
                         number(fields[1], labels[1]),
                         number(fields[2], labels[2]),
                         number(fields[3], labels[3]),
                         number(fields[4], labels[4]),
                         number(fields[5], labels[5])};
        validate(row);
        if (!names.insert(row.name).second)
            throw std::runtime_error("data table: duplicate row '" + row.name + "'");
        result.botTuningRows.push_back(std::move(row));
        if (result.botTuningRows.size() > 1024)
            throw std::runtime_error("data table exceeds 1024 rows");
    }
    if (result.botTuningRows.empty())
        throw std::runtime_error("data table: at least one typed row is required");
    return result;
}

// Writes `text` next to `path`, re-validates it with `check`, then atomically replaces `path`.
namespace {
template <typename Check>
void replaceFileAtomically(const std::filesystem::path &path, const std::string &text, Check check,
                           const char *what) {
    auto temporary = path;
    temporary += ".tmp-edit";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file || !(file << text))
            throw std::runtime_error(std::string(what) + ": could not write temporary file");
    }
    try {
        check(temporary);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error(std::string(what) + ": could not replace " + path.string());
    }
}
} // namespace

void validateDataTable(const DataTable &table) {
    if (table.botTuningRows.empty())
        throw std::runtime_error("data table: at least one typed row is required");
    if (table.botTuningRows.size() > 1024)
        throw std::runtime_error("data table exceeds 1024 rows");
    std::unordered_set<std::string> names;
    for (const auto &row : table.botTuningRows) {
        validate(row);
        if (!names.insert(row.name).second)
            throw std::runtime_error("data table: duplicate row '" + row.name + "'");
    }
}

std::string serializeDataTable(const DataTable &table) {
    validateDataTable(table);
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(std::numeric_limits<float>::max_digits10);
    text << "fps-data-table 1\nschema=BotTuning\n"
            "name\tspeed\tperception-range\treaction-seconds\taim-error-degrees\t"
            "engage-distance\n";
    for (const auto &row : table.botTuningRows)
        text << row.name << '\t' << row.speed << '\t' << row.perceptionRange << '\t'
             << row.reactionSeconds << '\t' << row.aimErrorDegrees << '\t' << row.engageDistance
             << '\n';
    return text.str();
}

void saveDataTable(const std::filesystem::path &path, const DataTable &table) {
    replaceFileAtomically(
        path, serializeDataTable(table),
        [](const std::filesystem::path &written) { (void)loadDataTable(written); }, "data table");
}
} // namespace fps::resources
