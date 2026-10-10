#pragma once

// Video / user settings (ADR 0053), Unreal's GameUserSettings equivalent: the scalability
// preset and per-group levels, resolution scale, frame-rate limit, VSync, window mode and field
// of view; the versioned `user.fpsvideo` file; the Unreal-named console variables; and the menu
// model behind the sandbox's in-game settings screen. No Vulkan and no window: the editor and
// the sandbox apply a VideoSettings to the Renderer and Window themselves.

#include "engine/renderer/scalability.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fps::renderer {

enum class WindowMode : std::uint8_t {
    Windowed = 0,
    // Borderless window covering the display (Unreal "Windowed Fullscreen").
    Borderless = 1,
    // Desktop fullscreen at the display's current mode (no video-mode switch).
    Fullscreen = 2
};
std::string_view windowModeName(WindowMode mode) noexcept; // "Windowed", "Borderless", "Fullscreen"

inline constexpr float minResolutionScale = 25.0f; // percent
inline constexpr float maxResolutionScale = 200.0f;
inline constexpr float minFrameRateLimit = 10.0f; // fps; 0 means unlimited
inline constexpr float maxFrameRateLimit = 1000.0f;
inline constexpr float minFieldOfView = 60.0f; // horizontal degrees
inline constexpr float maxFieldOfView = 120.0f;

struct VideoSettings {
    ScalabilitySettings scalability = scalabilityPreset(defaultQualityLevel);
    float resolutionScale = 100.0f; // r.ScreenPercentage
    float maxFps = 0.0f;            // t.MaxFPS, 0 = unlimited
    bool vsync = false;             // r.VSync (off by default, as in Unreal)
    WindowMode windowMode = WindowMode::Windowed;
    float fieldOfView = 90.0f; // horizontal degrees (Unreal's `fov`)
    bool operator==(const VideoSettings &) const = default;
};

// Null when every field is in range, otherwise the name of the first offending field.
const char *videoSettingsError(const VideoSettings &settings);

// ---- user.fpsvideo --------------------------------------------------------------------------

inline constexpr std::uint32_t videoSettingsFormatVersion = 1;
inline constexpr const char *videoSettingsFileName = "user.fpsvideo";

// Text document: `fps-video-settings 1`, then one `key value` line per field. Throws
// std::invalid_argument when `settings` is out of range.
std::string serializeVideoSettings(const VideoSettings &settings);
// Throws std::runtime_error naming the problem for an unknown version, signature, key,
// duplicate or missing key, malformed or out-of-range value. Older versions migrate in memory.
VideoSettings parseVideoSettings(std::string_view text);

// Reads `path`; defaults when the file does not exist. An unreadable or invalid file also yields
// the defaults and a line in `diagnostic` (never silent, and the bad file is left untouched).
VideoSettings loadVideoSettings(const std::filesystem::path &path, std::string &diagnostic);
// Writes through a temporary file and an atomic replace; creates the parent directory. Returns
// an empty string on success, otherwise the failure reason.
std::string saveVideoSettings(const std::filesystem::path &path, const VideoSettings &settings);

// ---- Console variables ----------------------------------------------------------------------

struct ConsoleResult {
    bool handled = false; // the line named a video console variable or command
    bool changed = false; // `settings` was modified
    std::string message;  // one line for the console output
};
// Handles `r.VSync`, `r.ScreenPercentage`, `t.MaxFPS`, `r.FullScreenMode` (Unreal numbering: 0
// fullscreen, 1 windowed fullscreen, 2 windowed), `fov`, `sg.<Group>Quality` and `scalability`
// (0..4 or a preset name). Names are case-insensitive; a name alone prints the current value.
// Invalid values leave `settings` untouched and explain why in `message`.
ConsoleResult applyVideoConsoleCommand(VideoSettings &settings, std::string_view line);
// The console variables, for the `help` listing.
std::vector<std::string> videoConsoleHelp();

// ---- Menu model (sandbox in-game settings, tests) -------------------------------------------

enum class MenuKey : std::uint8_t { Up, Down, Left, Right, Confirm, Back };

struct MenuLine {
    std::string text; // UPPERCASE ASCII from the HUD font's character set
    bool selected = false;
};

// A vertical list of settings rows. Up/Down move the selection, Left/Right change the value of
// the selected row (presets and group levels cycle through Low..Cinematic, numeric rows step
// through fixed values). `Back` asks to close; `Confirm` on the last row also closes.
class VideoMenu {
  public:
    explicit VideoMenu(const VideoSettings &settings = {});
    // Returns true when the settings changed. `closeRequested()` reports Back/Close.
    bool handleKey(MenuKey key);
    const VideoSettings &settings() const {
        return current;
    }
    void setSettings(const VideoSettings &settings) {
        current = settings;
    }
    bool closeRequested() const {
        return closeFlag;
    }
    void clearCloseRequest() {
        closeFlag = false;
    }
    std::vector<MenuLine> lines() const;
    std::size_t rowCount() const;
    std::size_t selectedRow() const {
        return selected;
    }

  private:
    VideoSettings current;
    std::size_t selected = 0;
    bool closeFlag = false;
};

// Discrete values the menu steps through.
const std::vector<float> &menuResolutionScales();
const std::vector<float> &menuFrameRateLimits();

} // namespace fps::renderer
