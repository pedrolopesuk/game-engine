#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

namespace spdlog {
class logger;
}

namespace fps::core {

// Owns a synchronous logger with no default/global registration. File output is append-only.
// Messages are engine-authored key=value fields; untrusted data must not be interpolated as fields.
class Log {
  public:
    explicit Log(const std::optional<std::filesystem::path> &file);
    ~Log();
    Log(const Log &) = delete;
    Log &operator=(const Log &) = delete;

    void info(std::string_view fields);
    void warning(std::string_view fields);
    void error(std::string_view fields);
    void flush();

  private:
    std::shared_ptr<spdlog::logger> logger;
};

} // namespace fps::core
