#pragma once

// Script nodes for widgets and game settings (ADR 0055). `makeUiBindings` registers the native
// functions every widget graph and the game-mode graph can call: Create Widget, Add to Viewport,
// Remove from Parent, Set Visibility, Set Text, Set Input Mode, Show Mouse Cursor, Set Game
// Paused, Get/Set Scalability Level, Get/Set Video Setting, Apply/Save Video Settings, Quit
// Game and Open Level. The host supplies what only it can do through `UiHostCallbacks`.

#include "engine/renderer/video-settings.hpp"
#include "engine/script/script.hpp"
#include "engine/ui/ui-runtime.hpp"

#include <functional>
#include <optional>
#include <string>

namespace fps::ui {

struct UiHostCallbacks {
    // The live settings the video nodes edit; the host applies them to the renderer and window.
    renderer::VideoSettings *video = nullptr;
    std::function<void()> applyVideo;
    std::function<void()> saveVideo;
    std::function<void()> quitGame;
    std::function<bool(const std::string &level)> openLevel;
    // Pausing is simulation state the host owns (animation, audio, physics).
    std::function<void(bool)> setGamePaused;
    std::function<bool()> gamePaused;
    // Project-relative `.fpsui` loader for Create Widget.
    std::function<std::optional<UiAsset>(const std::string &path, std::string &diagnostic)>
        loadWidget;
    // Optional `.fpsgamemode` HUD class. The standard starter graph's HUD factory uses this
    // override, while pause/menu widgets remain graph-authored.
    std::string defaultHudWidget;
    std::function<void(const std::string &)> log;
};

// Native function table; `ui` and `host` must outlive every graph instance created with it.
script::Bindings makeUiBindings(UiManager &ui, UiHostCallbacks &host);

// Names of the registered natives, for the editor's node list and documentation.
std::vector<std::string> uiNativeNames();
// Signature of a registered native for the editor's Graph tab; null for unknown names.
struct UiNativeInfo {
    std::string name;
    std::vector<script::Type> inputs;
    std::vector<script::Type> outputs;
    std::string description;
};
const std::vector<UiNativeInfo> &uiNativeInfos();

// Publishes `Video.*` globals (Video.Preset, Video.ScreenPercentage, Video.MaxFPS, Video.VSync,
// Video.WindowMode, Video.FieldOfView and Video.sg.<Group>Quality) so widget bindings can show
// the current settings.
void publishVideoGlobals(UiManager &ui, const renderer::VideoSettings &settings);

// Applies a Set Video Setting request to `settings`: `name` is `ScreenPercentage`, `MaxFPS`,
// `VSync`, `WindowMode`, `FieldOfView`, `Preset` or `sg.<Group>Quality`; `value` is text such as
// "75%", "Unlimited", "On", "Borderless", "High" or a number. Returns an empty string on success,
// otherwise the reason.
std::string setVideoSetting(renderer::VideoSettings &settings, std::string_view name,
                            std::string_view value);
// The current value of a setting as a number (levels 0..4, window mode 0..2, vsync 0/1).
std::optional<double> getVideoSetting(const renderer::VideoSettings &settings,
                                      std::string_view name);

} // namespace fps::ui
