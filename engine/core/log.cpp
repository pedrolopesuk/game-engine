#include "engine/core/log.hpp"

#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace fps::core {

Log::Log(const std::optional<std::filesystem::path> &file) {
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(std::make_shared<spdlog::sinks::stdout_sink_mt>());
    if (file) {
        const auto parent = file->parent_path();
        if (!parent.empty() && !std::filesystem::is_directory(parent)) {
            throw std::runtime_error(
                "logging initialization failed: log parent is not a directory; "
                "create it or choose an existing directory");
        }
        try {
            sinks.push_back(
                std::make_shared<spdlog::sinks::basic_file_sink_mt>(file->string(), false));
        } catch (const spdlog::spdlog_ex &error) {
            throw std::runtime_error(std::string("logging initialization failed: choose a writable "
                                                 "log file; ") +
                                     error.what());
        }
    }
    logger = std::make_shared<spdlog::logger>("core", sinks.begin(), sinks.end());
    logger->set_pattern("time=%Y-%m-%dT%H:%M:%S.%e level=%l %v");
    // Surface sink failures to the application instead of spdlog's default error-only reporting.
    logger->set_error_handler([](const std::string &message) {
        throw std::runtime_error("logging write failed: " + message);
    });
}

Log::~Log() = default;

void Log::info(std::string_view fields) {
    logger->info("{}", fields);
}

void Log::flush() {
    logger->flush();
}

void Log::warning(std::string_view fields) {
    logger->warn("{}", fields);
}

void Log::error(std::string_view fields) {
    logger->error("{}", fields);
}

} // namespace fps::core
