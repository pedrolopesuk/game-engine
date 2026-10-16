#include "engine/ui/ui-script.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace fps::ui {
namespace {

using script::Type;
using script::Value;

std::string lower(std::string_view text) {
    std::string result(text);
    for (auto &character : result)
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return result;
}

std::string str(const std::vector<Value> &arguments, std::size_t index) {
    return index < arguments.size() ? script::toString(arguments[index]) : std::string();
}

std::string trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    return std::string(text);
}

// "75%", "60 FPS", "95" -> the leading number.
std::string leadingNumber(std::string_view text) {
    std::string number;
    for (const char c : text) {
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' || (c == '-' && number.empty()))
            number += c;
        else if (!number.empty())
            break;
    }
    return number;
}

std::string levelText(std::string_view text) {
    const auto name = lower(trimmed(text));
    return name;
}

std::string toggleText(std::string_view text) {
    const auto name = lower(trimmed(text));
    return name == "on" || name == "true" || name == "1" ? "1" : "0";
}

} // namespace

std::string setVideoSetting(renderer::VideoSettings &settings, std::string_view name,
                            std::string_view value) {
    const auto key = lower(trimmed(name));
    std::string command;
    if (key == "screenpercentage" || key == "r.screenpercentage")
        command = "r.ScreenPercentage " + leadingNumber(value);
    else if (key == "maxfps" || key == "t.maxfps")
        command = "t.MaxFPS " +
                  (lower(trimmed(value)) == "unlimited" ? std::string("0") : leadingNumber(value));
    else if (key == "vsync" || key == "r.vsync")
        command = "r.VSync " + toggleText(value);
    else if (key == "windowmode") {
        const auto mode = lower(trimmed(value));
        command = "r.FullScreenMode " + std::string(mode == "fullscreen"   ? "0"
                                                    : mode == "borderless" ? "1"
                                                                           : "2");
    } else if (key == "fieldofview" || key == "fov")
        command = "fov " + leadingNumber(value);
    else if (key == "preset" || key == "scalability") {
        if (lower(trimmed(value)) == "custom")
            return {};
        command = "scalability " + levelText(value);
    } else if (key.rfind("sg.", 0) == 0)
        command = std::string(name) + " " + levelText(value);
    else
        return "unknown video setting '" + std::string(name) + "'";
    auto candidate = settings;
    const auto result = renderer::applyVideoConsoleCommand(candidate, command);
    if (!result.handled)
        return "unknown video setting '" + std::string(name) + "'";
    if (!result.changed && result.message.find("expected") != std::string::npos)
        return result.message;
    settings = candidate;
    return {};
}

std::optional<double> getVideoSetting(const renderer::VideoSettings &settings,
                                      std::string_view name) {
    const auto key = lower(trimmed(name));
    if (key == "screenpercentage" || key == "r.screenpercentage")
        return settings.resolutionScale;
    if (key == "maxfps" || key == "t.maxfps")
        return settings.maxFps;
    if (key == "vsync" || key == "r.vsync")
        return settings.vsync ? 1.0 : 0.0;
    if (key == "windowmode")
        return static_cast<double>(static_cast<int>(settings.windowMode));
    if (key == "fieldofview" || key == "fov")
        return settings.fieldOfView;
    if (key == "preset" || key == "scalability") {
        const auto preset = renderer::matchingPreset(settings.scalability);
        return preset ? static_cast<double>(static_cast<int>(*preset)) : -1.0;
    }
    for (unsigned group = 0; group < renderer::scalabilityGroupCount; ++group) {
        const auto id = static_cast<renderer::ScalabilityGroup>(group);
        if (key == lower(renderer::scalabilityGroupConsoleName(id)))
            return static_cast<double>(static_cast<int>(settings.scalability[id]));
    }
    return std::nullopt;
}

void publishVideoGlobals(UiManager &ui, const renderer::VideoSettings &settings) {
    const auto preset = renderer::matchingPreset(settings.scalability);
    ui.setGlobal("Video.Preset",
                 preset ? std::string(renderer::qualityLevelName(*preset)) : std::string("Custom"));
    ui.setGlobal("Video.ScreenPercentage",
                 script::toString(static_cast<double>(settings.resolutionScale)) + "%");
    ui.setGlobal("Video.MaxFPS", settings.maxFps == 0
                                     ? std::string("Unlimited")
                                     : script::toString(static_cast<double>(settings.maxFps)));
    ui.setGlobal("Video.VSync", settings.vsync);
    ui.setGlobal("Video.WindowMode", std::string(renderer::windowModeName(settings.windowMode)));
    ui.setGlobal("Video.FieldOfView", static_cast<double>(settings.fieldOfView));
    for (unsigned group = 0; group < renderer::scalabilityGroupCount; ++group) {
        const auto id = static_cast<renderer::ScalabilityGroup>(group);
        ui.setGlobal("Video." + std::string(renderer::scalabilityGroupConsoleName(id)),
                     std::string(renderer::qualityLevelName(settings.scalability[id])));
    }
}

namespace {
using Native = UiNativeInfo;

const std::vector<Native> &natives() {
    static const std::vector<Native> list{
        {"CreateWidget",
         {Type::String},
         {Type::String},
         "Create Widget: makes a widget from a .fpsui path and returns its handle."},
        {"AddToViewport",
         {Type::String, Type::Integer},
         {},
         "Add to Viewport: shows the widget (handle, Z-Order); \"Self\" is this widget."},
        {"RemoveFromParent",
         {Type::String},
         {},
         "Remove from Parent: hides the widget (Destruct fires)."},
        {"DestroyWidget",
         {Type::String},
         {},
         "Removes the widget from the viewport and releases it."},
        {"IsInViewport", {Type::String}, {Type::Boolean}, "True while the widget is on screen."},
        {"SetVisibility",
         {Type::String, Type::String, Type::String},
         {},
         "Set Visibility (handle, widget, "
         "Visible|Collapsed|Hidden|HitTestInvisible|SelfHitTestInvisible)."},
        {"PlayAnimation",
         {Type::String, Type::String},
         {},
         "Play Animation (handle, name): plays a widget animation from its start, or resumes it. "
         "Fires AnimationFinished when it ends."},
        {"ReverseAnimation",
         {Type::String, Type::String},
         {},
         "Reverse Animation (handle, name): plays a widget animation backward from its end."},
        {"StopAnimation",
         {Type::String, Type::String},
         {},
         "Stop Animation (handle, name): stops a widget animation where it is."},
        {"SetText",
         {Type::String, Type::String, Type::String},
         {},
         "Set Text (handle, widget, text) on a Text or Check Box."},
        {"SetValue",
         {Type::String, Type::String, Type::Float},
         {},
         "Sets a Slider value or Progress Bar fraction."},
        {"SetChecked", {Type::String, Type::String, Type::Boolean}, {}, "Sets a Check Box state."},
        {"SetSelectedIndex",
         {Type::String, Type::String, Type::Integer},
         {},
         "Selects a Combo Box option by index."},
        {"SetEnabled",
         {Type::String, Type::String, Type::Boolean},
         {},
         "Enables or disables a widget."},
        {"SetInputMode", {Type::String}, {}, "Set Input Mode: GameOnly, UIOnly or GameAndUI."},
        {"ShowMouseCursor", {Type::Boolean}, {}, "Show Mouse Cursor."},
        {"SetGamePaused", {Type::Boolean}, {}, "Set Game Paused: stops or resumes the simulation."},
        {"IsGamePaused", {}, {Type::Boolean}, "True while the game is paused."},
        {"GetScalabilityLevel",
         {},
         {Type::Integer},
         "Get Scalability Level: 0 Low .. 4 Cinematic, -1 Custom."},
        {"SetScalabilityLevel", {Type::Integer}, {}, "Set Scalability Level: every group to 0..4."},
        {"GetVideoSetting",
         {Type::String},
         {Type::Float},
         "Get Video Setting (ScreenPercentage, MaxFPS, VSync, WindowMode, FieldOfView, Preset, "
         "sg.*)."},
        {"SetVideoSetting",
         {Type::String, Type::String},
         {},
         "Set Video Setting (name, value text such as 75%, Unlimited, On, Borderless, High)."},
        {"ApplyVideoSettings", {}, {}, "Apply Video Settings to the renderer and window."},
        {"SaveVideoSettings", {}, {}, "Save Video Settings to user.fpsvideo."},
        {"QuitGame", {}, {}, "Quit Game (ends Play in the editor)."},
        {"OpenLevel",
         {Type::String},
         {},
         "Open Level (scene path); the sandbox only restarts its level."},
    };
    return list;
}
} // namespace

const std::vector<UiNativeInfo> &uiNativeInfos() {
    return natives();
}

std::vector<std::string> uiNativeNames() {
    std::vector<std::string> names;
    for (const auto &native : natives())
        names.push_back(native.name);
    return names;
}

script::Bindings makeUiBindings(UiManager &ui, UiHostCallbacks &host) {
    script::Bindings bindings;
    const auto add = [&](const char *name, script::NativeFunction function) {
        const auto entry = std::find_if(natives().begin(), natives().end(), [&](const Native &n) {
            return std::string(n.name) == name;
        });
        bindings.addFunction(name, {name, entry->inputs, entry->outputs}, std::move(function));
    };
    const auto note = [&host](const std::string &message) {
        if (host.log)
            host.log(message);
    };

    add("CreateWidget", [&ui, &host, note](const std::vector<Value> &a) {
        auto path = str(a, 0);
        if (path == "ui/hud.fpsui" && !host.defaultHudWidget.empty())
            path = host.defaultHudWidget;
        std::string diagnostic;
        if (!host.loadWidget) {
            note("CreateWidget: the host cannot load widgets");
            return std::vector<Value>{std::string()};
        }
        const auto asset = host.loadWidget(path, diagnostic);
        if (!asset) {
            note("CreateWidget " + path + ": " + diagnostic);
            return std::vector<Value>{std::string()};
        }
        return std::vector<Value>{ui.create(*asset, path)};
    });
    add("AddToViewport", [&ui, note](const std::vector<Value> &a) {
        if (!ui.addToViewport(ui.resolveHandle(str(a, 0)),
                              static_cast<int>(script::toInteger(a.at(1)))))
            note("AddToViewport: unknown widget '" + str(a, 0) + "'");
        return std::vector<Value>{};
    });
    add("RemoveFromParent", [&ui](const std::vector<Value> &a) {
        ui.removeFromParent(ui.resolveHandle(str(a, 0)));
        return std::vector<Value>{};
    });
    add("DestroyWidget", [&ui](const std::vector<Value> &a) {
        ui.destroy(ui.resolveHandle(str(a, 0)));
        return std::vector<Value>{};
    });
    add("IsInViewport", [&ui](const std::vector<Value> &a) {
        return std::vector<Value>{ui.inViewport(ui.resolveHandle(str(a, 0)))};
    });
    add("SetVisibility", [&ui, note](const std::vector<Value> &a) {
        const auto visibility = parseVisibility(str(a, 2));
        if (!visibility)
            note("SetVisibility: unknown visibility '" + str(a, 2) + "'");
        else if (!ui.setVisibility(ui.resolveHandle(str(a, 0)), str(a, 1), *visibility))
            note("SetVisibility: no widget '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("PlayAnimation", [&ui, note](const std::vector<Value> &a) {
        if (!ui.playAnimation(ui.resolveHandle(str(a, 0)), str(a, 1)))
            note("PlayAnimation: no animation '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("ReverseAnimation", [&ui, note](const std::vector<Value> &a) {
        if (!ui.playAnimation(ui.resolveHandle(str(a, 0)), str(a, 1), true))
            note("ReverseAnimation: no animation '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("StopAnimation", [&ui, note](const std::vector<Value> &a) {
        if (!ui.stopAnimation(ui.resolveHandle(str(a, 0)), str(a, 1)))
            note("StopAnimation: no animation '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("SetText", [&ui, note](const std::vector<Value> &a) {
        if (!ui.setText(ui.resolveHandle(str(a, 0)), str(a, 1), str(a, 2)))
            note("SetText: no widget '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("SetValue", [&ui, note](const std::vector<Value> &a) {
        if (!ui.setValue(ui.resolveHandle(str(a, 0)), str(a, 1),
                         static_cast<float>(script::toDouble(a.at(2)))))
            note("SetValue: no slider or progress bar '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("SetChecked", [&ui, note](const std::vector<Value> &a) {
        if (!ui.setChecked(ui.resolveHandle(str(a, 0)), str(a, 1), script::toBool(a.at(2))))
            note("SetChecked: no check box '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("SetSelectedIndex", [&ui, note](const std::vector<Value> &a) {
        if (!ui.setSelectedIndex(ui.resolveHandle(str(a, 0)), str(a, 1),
                                 static_cast<int>(script::toInteger(a.at(2)))))
            note("SetSelectedIndex: no combo box '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("SetEnabled", [&ui, note](const std::vector<Value> &a) {
        if (!ui.setEnabled(ui.resolveHandle(str(a, 0)), str(a, 1), script::toBool(a.at(2))))
            note("SetEnabled: no widget '" + str(a, 1) + "'");
        return std::vector<Value>{};
    });
    add("SetInputMode", [&ui, note](const std::vector<Value> &a) {
        if (const auto mode = parseInputMode(str(a, 0)))
            ui.setInputMode(*mode);
        else
            note("SetInputMode: unknown mode '" + str(a, 0) + "' (GameOnly, UIOnly, GameAndUI)");
        return std::vector<Value>{};
    });
    add("ShowMouseCursor", [&ui](const std::vector<Value> &a) {
        ui.setCursorVisible(script::toBool(a.at(0)));
        return std::vector<Value>{};
    });
    add("SetGamePaused", [&ui, &host](const std::vector<Value> &a) {
        const bool paused = script::toBool(a.at(0));
        ui.setGamePaused(paused);
        if (host.setGamePaused)
            host.setGamePaused(paused);
        return std::vector<Value>{};
    });
    add("IsGamePaused", [&ui, &host](const std::vector<Value> &) {
        return std::vector<Value>{host.gamePaused ? host.gamePaused() : ui.gamePaused()};
    });
    add("GetScalabilityLevel", [&host](const std::vector<Value> &) {
        const auto level = host.video ? getVideoSetting(*host.video, "preset") : std::nullopt;
        return std::vector<Value>{static_cast<std::int64_t>(level.value_or(-1))};
    });
    add("SetScalabilityLevel", [&host, note](const std::vector<Value> &a) {
        if (!host.video)
            return std::vector<Value>{};
        const auto error = setVideoSetting(*host.video, "preset", script::toString(a.at(0)));
        if (!error.empty())
            note("SetScalabilityLevel: " + error);
        return std::vector<Value>{};
    });
    add("GetVideoSetting", [&host, note](const std::vector<Value> &a) {
        const auto value = host.video ? getVideoSetting(*host.video, str(a, 0)) : std::nullopt;
        if (!value)
            note("GetVideoSetting: unknown setting '" + str(a, 0) + "'");
        return std::vector<Value>{value.value_or(0.0)};
    });
    add("SetVideoSetting", [&host, note](const std::vector<Value> &a) {
        if (!host.video)
            return std::vector<Value>{};
        const auto error = setVideoSetting(*host.video, str(a, 0), str(a, 1));
        if (!error.empty())
            note("SetVideoSetting: " + error);
        return std::vector<Value>{};
    });
    add("ApplyVideoSettings", [&host](const std::vector<Value> &) {
        if (host.applyVideo)
            host.applyVideo();
        return std::vector<Value>{};
    });
    add("SaveVideoSettings", [&host](const std::vector<Value> &) {
        if (host.saveVideo)
            host.saveVideo();
        return std::vector<Value>{};
    });
    add("QuitGame", [&host](const std::vector<Value> &) {
        if (host.quitGame)
            host.quitGame();
        return std::vector<Value>{};
    });
    add("OpenLevel", [&host, note](const std::vector<Value> &a) {
        if (!host.openLevel || !host.openLevel(str(a, 0)))
            note("OpenLevel: cannot open '" + str(a, 0) + "'");
        return std::vector<Value>{};
    });
    return bindings;
}

} // namespace fps::ui
