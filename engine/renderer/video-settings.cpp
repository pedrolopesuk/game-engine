#include "engine/renderer/video-settings.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>

namespace fps::renderer {
namespace {

constexpr std::string_view documentSignature = "fps-video-settings";

std::string lower(std::string_view text) {
    std::string result(text);
    for (auto &character : result)
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return result;
}

std::string upper(std::string_view text) {
    std::string result(text);
    for (auto &character : result)
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    return result;
}

bool inRange(float value, float low, float high) {
    return std::isfinite(value) && value >= low && value <= high;
}

bool parseNumber(std::string_view text, float &value) {
    if (text.empty())
        return false;
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc{} && result.ptr == end && std::isfinite(value);
}

bool parseLevelToken(std::string_view text, QualityLevel &level) {
    const auto name = lower(text);
    for (unsigned index = 0; index < qualityLevelCount; ++index)
        if (name == lower(qualityLevelName(static_cast<QualityLevel>(index)))) {
            level = static_cast<QualityLevel>(index);
            return true;
        }
    if (name == "cine") {
        level = QualityLevel::Cinematic;
        return true;
    }
    float number = 0;
    if (parseNumber(text, number) && number >= 0 && number < qualityLevelCount &&
        number == std::floor(number)) {
        level = static_cast<QualityLevel>(static_cast<unsigned>(number));
        return true;
    }
    return false;
}

std::string formatNumber(float value) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << value;
    return text.str();
}

std::string windowModeKey(WindowMode mode) {
    return lower(windowModeName(mode));
}

std::string levelDescription(QualityLevel level) {
    return std::to_string(static_cast<unsigned>(level)) + " (" +
           std::string(qualityLevelName(level)) + ")";
}

} // namespace

std::string_view windowModeName(WindowMode mode) noexcept {
    switch (mode) {
    case WindowMode::Windowed:
        return "Windowed";
    case WindowMode::Borderless:
        return "Borderless";
    case WindowMode::Fullscreen:
        return "Fullscreen";
    }
    return "Unknown";
}

const char *videoSettingsError(const VideoSettings &settings) {
    for (const auto level : settings.scalability.levels)
        if (static_cast<unsigned>(level) >= qualityLevelCount)
            return "scalability";
    if (!inRange(settings.resolutionScale, minResolutionScale, maxResolutionScale))
        return "resolution-scale";
    if (settings.maxFps != 0 && !inRange(settings.maxFps, minFrameRateLimit, maxFrameRateLimit))
        return "max-fps";
    if (static_cast<unsigned>(settings.windowMode) > static_cast<unsigned>(WindowMode::Fullscreen))
        return "window-mode";
    if (!inRange(settings.fieldOfView, minFieldOfView, maxFieldOfView))
        return "field-of-view";
    return nullptr;
}

// ---- File ----------------------------------------------------------------------------------

std::string serializeVideoSettings(const VideoSettings &settings) {
    if (const char *field = videoSettingsError(settings))
        throw std::invalid_argument(std::string("video settings ") + field + " is out of range");
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << documentSignature << ' ' << videoSettingsFormatVersion << '\n';
    for (unsigned group = 0; group < scalabilityGroupCount; ++group)
        text << scalabilityGroupKey(static_cast<ScalabilityGroup>(group)) << ' '
             << static_cast<unsigned>(settings.scalability.levels[group]) << '\n';
    text << "resolution-scale " << settings.resolutionScale << '\n'
         << "max-fps " << settings.maxFps << '\n'
         << "vsync " << (settings.vsync ? 1 : 0) << '\n'
         << "window-mode " << windowModeKey(settings.windowMode) << '\n'
         << "field-of-view " << settings.fieldOfView << '\n';
    return text.str();
}

VideoSettings parseVideoSettings(std::string_view text) {
    // No earlier versions exist yet; the table is where a v1 -> v2 step goes.
    static const std::vector<scene::DocumentMigration> migrations{};
    const std::string body = scene::migrateVersionedDocument(
        text, documentSignature, videoSettingsFormatVersion, migrations);
    std::istringstream input(body);
    input.imbue(std::locale::classic());
    std::string line;
    std::getline(input, line); // header, already validated by the migration step
    VideoSettings settings;
    std::set<std::string> seen;
    const auto fail = [](const std::string &message) {
        throw std::runtime_error("video settings: " + message);
    };
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        const auto space = line.find(' ');
        if (space == std::string::npos || space == 0 || space + 1 >= line.size())
            fail("malformed line '" + line + "'");
        const std::string key = line.substr(0, space);
        const std::string value = line.substr(space + 1);
        if (!seen.insert(key).second)
            fail("duplicate key '" + key + "'");
        bool matchedGroup = false;
        for (unsigned group = 0; group < scalabilityGroupCount; ++group) {
            if (key != scalabilityGroupKey(static_cast<ScalabilityGroup>(group)))
                continue;
            matchedGroup = true;
            float number = 0;
            if (!parseNumber(value, number) || number < 0 || number >= qualityLevelCount ||
                number != std::floor(number))
                fail(key + " must be a quality level 0..4");
            settings.scalability.levels[group] =
                static_cast<QualityLevel>(static_cast<unsigned>(number));
        }
        if (matchedGroup)
            continue;
        float number = 0;
        if (key == "resolution-scale") {
            if (!parseNumber(value, number) ||
                !inRange(number, minResolutionScale, maxResolutionScale))
                fail("resolution-scale must be 25..200");
            settings.resolutionScale = number;
        } else if (key == "max-fps") {
            if (!parseNumber(value, number) ||
                (number != 0 && !inRange(number, minFrameRateLimit, maxFrameRateLimit)))
                fail("max-fps must be 0 (unlimited) or 10..1000");
            settings.maxFps = number;
        } else if (key == "vsync") {
            if (value != "0" && value != "1")
                fail("vsync must be 0 or 1");
            settings.vsync = value == "1";
        } else if (key == "window-mode") {
            bool found = false;
            for (unsigned mode = 0; mode <= static_cast<unsigned>(WindowMode::Fullscreen); ++mode)
                if (value == windowModeKey(static_cast<WindowMode>(mode))) {
                    settings.windowMode = static_cast<WindowMode>(mode);
                    found = true;
                }
            if (!found)
                fail("window-mode must be windowed, borderless or fullscreen");
        } else if (key == "field-of-view") {
            if (!parseNumber(value, number) || !inRange(number, minFieldOfView, maxFieldOfView))
                fail("field-of-view must be 60..120");
            settings.fieldOfView = number;
        } else {
            fail("unknown key '" + key + "'");
        }
    }
    constexpr std::size_t expectedKeys = scalabilityGroupCount + 5;
    if (seen.size() != expectedKeys)
        fail("missing keys: the file must list all " + std::to_string(expectedKeys) + " settings");
    return settings;
}

VideoSettings loadVideoSettings(const std::filesystem::path &path, std::string &diagnostic) {
    diagnostic.clear();
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error))
        return {};
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        diagnostic = path.string() + ": cannot read the video settings file; using defaults";
        return {};
    }
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    try {
        return parseVideoSettings(text);
    } catch (const std::exception &failure) {
        diagnostic = path.string() + ": " + failure.what() + "; using defaults";
        return {};
    }
}

std::string saveVideoSettings(const std::filesystem::path &path, const VideoSettings &settings) {
    try {
        const std::string text = serializeVideoSettings(settings);
        std::error_code error;
        if (path.has_parent_path())
            std::filesystem::create_directories(path.parent_path(), error);
        const auto temporary = std::filesystem::path(path.string() + ".tmp");
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            if (!file)
                return "cannot write " + temporary.string();
            file << text;
            file.flush();
            if (!file)
                return "cannot write " + temporary.string();
        }
        std::filesystem::rename(temporary, path, error);
        if (error) {
            std::filesystem::remove(path, error);
            std::filesystem::rename(temporary, path, error);
        }
        if (error)
            return "cannot replace " + path.string() + ": " + error.message();
        return {};
    } catch (const std::exception &failure) {
        return failure.what();
    }
}

// ---- Console -------------------------------------------------------------------------------

ConsoleResult applyVideoConsoleCommand(VideoSettings &settings, std::string_view line) {
    ConsoleResult result;
    std::istringstream words{std::string(line)};
    std::string name, value, extra;
    words >> name >> value >> extra;
    if (name.empty())
        return result;
    const auto key = lower(name);
    const bool hasValue = !value.empty();
    const auto reject = [&](const std::string &reason) {
        result.handled = true;
        result.message = name + ": " + reason;
        return result;
    };
    if (!extra.empty() && (key == "r.vsync" || key == "r.screenpercentage" || key == "t.maxfps" ||
                           key == "r.fullscreenmode" || key == "fov" || key == "scalability" ||
                           key.rfind("sg.", 0) == 0))
        return reject("expected at most one value");
    const auto done = [&](const std::string &text, bool changed) {
        result.handled = true;
        result.changed = changed;
        result.message = text;
        return result;
    };
    float number = 0;
    if (key == "r.vsync") {
        if (!hasValue)
            return done(std::string("r.VSync = ") + (settings.vsync ? "1" : "0"), false);
        if (value != "0" && value != "1")
            return reject("expected 0 or 1");
        const bool changed = settings.vsync != (value == "1");
        settings.vsync = value == "1";
        return done(std::string("r.VSync = ") + value, changed);
    }
    if (key == "r.screenpercentage") {
        if (!hasValue)
            return done("r.ScreenPercentage = " + formatNumber(settings.resolutionScale), false);
        if (!parseNumber(value, number) || !inRange(number, minResolutionScale, maxResolutionScale))
            return reject("expected a percentage within 25..200");
        const bool changed = settings.resolutionScale != number;
        settings.resolutionScale = number;
        return done("r.ScreenPercentage = " + formatNumber(number), changed);
    }
    if (key == "t.maxfps") {
        if (!hasValue)
            return done("t.MaxFPS = " + formatNumber(settings.maxFps), false);
        if (!parseNumber(value, number) ||
            (number != 0 && !inRange(number, minFrameRateLimit, maxFrameRateLimit)))
            return reject("expected 0 (unlimited) or a frame rate within 10..1000");
        const bool changed = settings.maxFps != number;
        settings.maxFps = number;
        return done("t.MaxFPS = " + formatNumber(number), changed);
    }
    if (key == "fov") {
        if (!hasValue)
            return done("fov = " + formatNumber(settings.fieldOfView), false);
        if (!parseNumber(value, number) || !inRange(number, minFieldOfView, maxFieldOfView))
            return reject("expected a horizontal field of view within 60..120 degrees");
        const bool changed = settings.fieldOfView != number;
        settings.fieldOfView = number;
        return done("fov = " + formatNumber(number), changed);
    }
    if (key == "r.fullscreenmode") {
        // Unreal numbering: 0 fullscreen, 1 windowed fullscreen, 2 windowed.
        const auto describe = [](WindowMode mode) {
            const int index = mode == WindowMode::Fullscreen   ? 0
                              : mode == WindowMode::Borderless ? 1
                                                               : 2;
            return "r.FullScreenMode = " + std::to_string(index) + " (" +
                   std::string(windowModeName(mode)) + ")";
        };
        if (!hasValue)
            return done(describe(settings.windowMode), false);
        if (value != "0" && value != "1" && value != "2")
            return reject("expected 0 (fullscreen), 1 (windowed fullscreen) or 2 (windowed)");
        const WindowMode mode = value == "0"   ? WindowMode::Fullscreen
                                : value == "1" ? WindowMode::Borderless
                                               : WindowMode::Windowed;
        const bool changed = settings.windowMode != mode;
        settings.windowMode = mode;
        return done(describe(mode), changed);
    }
    if (key == "scalability") {
        if (!hasValue) {
            std::string text = "scalability:";
            for (unsigned group = 0; group < scalabilityGroupCount; ++group)
                text += " " +
                        std::string(scalabilityGroupLabel(static_cast<ScalabilityGroup>(group))) +
                        "=" + std::string(qualityLevelName(settings.scalability.levels[group]));
            return done(text, false);
        }
        QualityLevel level{};
        if (!parseLevelToken(value, level))
            return reject("expected 0..4 or low, medium, high, epic, cinematic");
        const auto preset = scalabilityPreset(level);
        const bool changed = !(settings.scalability == preset);
        settings.scalability = preset;
        return done("scalability = " + levelDescription(level), changed);
    }
    for (unsigned group = 0; group < scalabilityGroupCount; ++group) {
        const auto id = static_cast<ScalabilityGroup>(group);
        if (key != lower(scalabilityGroupConsoleName(id)))
            continue;
        const std::string label(scalabilityGroupConsoleName(id));
        if (!hasValue)
            return done(label + " = " + levelDescription(settings.scalability.levels[group]),
                        false);
        QualityLevel level{};
        if (!parseLevelToken(value, level))
            return reject("expected 0..4 or low, medium, high, epic, cinematic");
        const bool changed = settings.scalability.levels[group] != level;
        settings.scalability.levels[group] = level;
        return done(label + " = " + levelDescription(level), changed);
    }
    return result;
}

std::vector<std::string> videoConsoleHelp() {
    std::vector<std::string> help{
        "r.VSync [0|1]",         "r.ScreenPercentage [25..200]",
        "t.MaxFPS [0|10..1000]", "r.FullScreenMode [0 fullscreen|1 windowed fullscreen|2 windowed]",
        "fov [60..120]",         "scalability [0..4|low|medium|high|epic|cinematic]"};
    for (unsigned group = 0; group < scalabilityGroupCount; ++group)
        help.push_back(
            std::string(scalabilityGroupConsoleName(static_cast<ScalabilityGroup>(group))) +
            " [0..4]");
    return help;
}

// ---- Menu model ----------------------------------------------------------------------------

const std::vector<float> &menuResolutionScales() {
    static const std::vector<float> values{50, 60, 70, 75, 80, 90, 100, 110, 125, 150, 200};
    return values;
}

const std::vector<float> &menuFrameRateLimits() {
    static const std::vector<float> values{0, 30, 60, 72, 90, 120, 144, 165, 240};
    return values;
}

namespace {

// Rows: preset, eight groups, resolution scale, frame-rate limit, VSync, window mode, FOV, close.
constexpr std::size_t presetRow = 0;
constexpr std::size_t firstGroupRow = 1;
constexpr std::size_t resolutionRow = firstGroupRow + scalabilityGroupCount;
constexpr std::size_t frameRateRow = resolutionRow + 1;
constexpr std::size_t vsyncRow = frameRateRow + 1;
constexpr std::size_t windowModeRow = vsyncRow + 1;
constexpr std::size_t fovRow = windowModeRow + 1;
constexpr std::size_t closeRow = fovRow + 1;

std::size_t nearestStep(const std::vector<float> &steps, float value) {
    std::size_t best = 0;
    for (std::size_t index = 1; index < steps.size(); ++index)
        if (std::abs(steps[index] - value) < std::abs(steps[best] - value))
            best = index;
    return best;
}

QualityLevel shifted(QualityLevel level, int direction) {
    const int next =
        std::clamp(static_cast<int>(level) + direction, 0, static_cast<int>(qualityLevelCount) - 1);
    return static_cast<QualityLevel>(next);
}

} // namespace

VideoMenu::VideoMenu(const VideoSettings &settings) : current(settings) {}

std::size_t VideoMenu::rowCount() const {
    return closeRow + 1;
}

bool VideoMenu::handleKey(MenuKey key) {
    const auto before = current;
    const int direction = key == MenuKey::Left ? -1 : (key == MenuKey::Right ? 1 : 0);
    switch (key) {
    case MenuKey::Up:
        selected = selected == 0 ? rowCount() - 1 : selected - 1;
        return false;
    case MenuKey::Down:
        selected = (selected + 1) % rowCount();
        return false;
    case MenuKey::Back:
        closeFlag = true;
        return false;
    case MenuKey::Confirm:
        if (selected == closeRow) {
            closeFlag = true;
            return false;
        }
        break;
    default:
        break;
    }
    const int step = direction != 0 ? direction : 1; // Confirm acts as "next" on cycling rows
    if (selected == presetRow) {
        const auto level = matchingPreset(current.scalability)
                               .value_or(current.scalability[ScalabilityGroup::Shadows]);
        current.scalability = scalabilityPreset(shifted(level, step));
    } else if (selected >= firstGroupRow && selected < resolutionRow) {
        auto &level = current.scalability.levels[selected - firstGroupRow];
        level = shifted(level, step);
    } else if (selected == resolutionRow) {
        const auto &steps = menuResolutionScales();
        const auto index =
            std::clamp<long>(static_cast<long>(nearestStep(steps, current.resolutionScale)) + step,
                             0, static_cast<long>(steps.size()) - 1);
        current.resolutionScale = steps[static_cast<std::size_t>(index)];
    } else if (selected == frameRateRow) {
        const auto &steps = menuFrameRateLimits();
        const auto index =
            std::clamp<long>(static_cast<long>(nearestStep(steps, current.maxFps)) + step, 0,
                             static_cast<long>(steps.size()) - 1);
        current.maxFps = steps[static_cast<std::size_t>(index)];
    } else if (selected == vsyncRow) {
        current.vsync = !current.vsync;
    } else if (selected == windowModeRow) {
        const int mode = (static_cast<int>(current.windowMode) + step + 3) % 3;
        current.windowMode = static_cast<WindowMode>(mode);
    } else if (selected == fovRow) {
        current.fieldOfView = std::clamp(current.fieldOfView + 5.0f * static_cast<float>(step),
                                         minFieldOfView, maxFieldOfView);
    }
    return !(current == before);
}

std::vector<MenuLine> VideoMenu::lines() const {
    std::vector<MenuLine> result;
    const auto add = [&](std::string label, std::string value) {
        const bool isSelected = result.size() == selected;
        result.push_back({std::string(isSelected ? "> " : "  ") + upper(label) +
                              (value.empty() ? "" : ": " + upper(value)),
                          isSelected});
    };
    const auto preset = matchingPreset(current.scalability);
    add("Quality Preset", preset ? std::string(qualityLevelName(*preset)) : "Custom");
    for (unsigned group = 0; group < scalabilityGroupCount; ++group)
        add(std::string(scalabilityGroupLabel(static_cast<ScalabilityGroup>(group))),
            std::string(qualityLevelName(current.scalability.levels[group])));
    add("Resolution Scale", formatNumber(current.resolutionScale) + "%");
    add("Frame Rate Limit",
        current.maxFps == 0 ? "Unlimited" : formatNumber(current.maxFps) + " FPS");
    add("VSync", current.vsync ? "On" : "Off");
    add("Window Mode", std::string(windowModeName(current.windowMode)));
    add("Field Of View", formatNumber(current.fieldOfView));
    add("Close", "");
    return result;
}

} // namespace fps::renderer
