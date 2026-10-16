#include "engine/ui/game-ui.hpp"

#include "engine/resources/resource-manager.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <cmath>
#include <cstdlib>

namespace fps::ui {
namespace {

bool environmentFlag(const char *name) {
#ifdef _MSC_VER
    char *value = nullptr;
    std::size_t size = 0;
    const bool present = _dupenv_s(&value, &size, name) == 0 && value != nullptr;
    std::free(value);
    return present;
#else
    return std::getenv(name) != nullptr;
#endif
}

float srgbToLinear(float value) {
    return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
}

} // namespace

GameUi::GameUi(GameUiConfig configuration)
    : config(std::move(configuration)), ui(std::make_unique<UiManager>()) {}

GameUi::~GameUi() = default;

const std::string &GameUi::fontDiagnostic() const {
    return ui->font().diagnostic();
}

void GameUi::forward(const std::string &message) {
    if (config.log)
        config.log(message);
}

void GameUi::begin() {
    end();
    ui = std::make_unique<UiManager>();
    auto &resources = config.renderer->resourceManager();

    scene::ProjectSettingsAsset settings;
    {
        const auto text = resources.loadText(resources::ResourceKind::ProjectSettings,
                                             scene::projectSettingsFile);
        if (text) {
            try {
                settings = scene::parseProjectSettings(text.data->contents);
            } catch (const std::exception &error) {
                forward(std::string("project settings: ") + error.what());
            }
        }
    }

    // defaultFont is a TTF/OTF or a .fpsfont family (regular plus bold/italic faces).
    std::string fontDiagnostic;
    auto font = loadUiFont(settings.defaultFont.empty() ? std::filesystem::path{}
                                                        : config.assetRoot / settings.defaultFont,
                           &fontDiagnostic);
    if (!font->ok())
        forward("subsystem=ui event=font-fallback detail=" +
                (fontDiagnostic.empty() ? font->diagnostic() : fontDiagnostic));
    else if (!fontDiagnostic.empty())
        forward("subsystem=ui event=font-face-fallback detail=" + fontDiagnostic);
    ui->setFont(font);

    ui->setImageLoader([&resources](const std::string &path, std::uint32_t &width,
                                    std::uint32_t &height, std::vector<std::uint8_t> &rgba) {
        const auto image = resources.loadImage(path);
        if (!image)
            return false;
        width = image.data->width;
        height = image.data->height;
        rgba = image.data->pixels;
        // The UI atlas is sampled as UNORM and the swapchain encodes sRGB on output, so image
        // colour is stored linear (alpha stays linear).
        static const auto table = [] {
            std::array<std::uint8_t, 256> values{};
            for (int i = 0; i < 256; ++i)
                values[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(
                    std::lround(srgbToLinear(static_cast<float>(i) / 255.0f) * 255.0f));
            return values;
        }();
        for (std::size_t i = 0; i + 3 < rgba.size(); i += 4)
            for (std::size_t c = 0; c < 3; ++c)
                rgba[i + c] = table[rgba[i + c]];
        return true;
    });
    ui->setGraphLoader([&resources](const std::string &path) -> std::optional<std::string> {
        const auto graph = resources.loadGraph(resources::ResourceKind::VisualScript, path);
        if (!graph)
            return std::nullopt;
        return graph.data->contents;
    });
    ui->setStyleLoader([&resources](const std::string &path) -> std::optional<std::string> {
        const auto style = resources.loadText(resources::ResourceKind::UiStyle, path);
        if (!style)
            return std::nullopt;
        return style.data->contents;
    });
    ui->setDefaultStyle(settings.defaultUiStyle);
    ui->setUserWidgetLoader([&resources](const std::string &path) -> std::optional<UiAsset> {
        const auto text = resources.loadText(resources::ResourceKind::Widget, path);
        if (!text)
            return std::nullopt;
        try {
            return parseUi(text.data->contents);
        } catch (const std::exception &) {
            return std::nullopt;
        }
    });

    host = {};
    host.video = config.video;
    host.applyVideo = config.applyVideo;
    host.saveVideo = config.saveVideo;
    host.quitGame = config.quitGame;
    host.openLevel = config.openLevel;
    host.setGamePaused = config.setGamePaused;
    host.gamePaused = config.gamePaused;
    host.log = [this](const std::string &message) {
        forward("subsystem=ui event=script " + message);
    };
    const auto modePath =
        config.gameModeAsset.empty() ? settings.defaultGameMode : config.gameModeAsset;
    if (!modePath.empty()) {
        const auto source = resources.loadText(resources::ResourceKind::GameMode, modePath);
        if (source) {
            try {
                host.defaultHudWidget = scene::parseGameMode(source.data->contents).hudWidget;
            } catch (const std::exception &error) {
                forward("subsystem=ui event=game-mode-asset-invalid detail=" +
                        std::string(error.what()));
            }
        } else {
            forward("subsystem=ui event=game-mode-asset-unavailable detail=" +
                    source.info.diagnostic.describe());
        }
    }
    host.loadWidget = [&resources](const std::string &path,
                                   std::string &diagnostic) -> std::optional<UiAsset> {
        const auto text = resources.loadText(resources::ResourceKind::Widget, path);
        if (!text) {
            diagnostic = text.info.diagnostic.describe();
            return std::nullopt;
        }
        try {
            return parseUi(text.data->contents);
        } catch (const std::exception &error) {
            diagnostic = error.what();
            return std::nullopt;
        }
    };
    UiManager *manager = ui.get();
    ui->setBindingsFactory([manager, this]() { return makeUiBindings(*manager, host); });

    started = true;
    if (!settings.gameModeGraph.empty()) {
        try {
            const auto source =
                resources.loadGraph(resources::ResourceKind::VisualScript, settings.gameModeGraph);
            if (!source) {
                forward("subsystem=ui event=game-mode-missing detail=" +
                        source.info.diagnostic.describe());
            } else {
                const auto graph = script::deserialize(source.data->contents);
                auto bindings = makeUiBindings(*ui, host);
                auto program = script::compile(graph, bindings);
                if (!program.valid()) {
                    for (const auto &diagnostic : program.diagnostics)
                        if (!diagnostic.warning) {
                            forward("subsystem=ui event=game-mode-invalid graph=" +
                                    settings.gameModeGraph +
                                    " node=" + std::to_string(diagnostic.nodeId) +
                                    " detail=" + diagnostic.message);
                            break;
                        }
                } else {
                    gameMode = std::make_unique<script::Instance>(
                        std::move(program), script::Limits{}, std::move(bindings));
                }
            }
        } catch (const std::exception &error) {
            forward(std::string("subsystem=ui event=game-mode-failed detail=") + error.what());
        }
    }
    if (config.video)
        publishVideoGlobals(*ui, *config.video);
    emitGameMode("BeginPlay", {});
    hud = !ui->viewportHandles().empty();
    collectMessages();
}

void GameUi::end() {
    if (!started)
        return;
    gameMode.reset();
    deathPath.clear();
    deathHandle.clear();
    gameModeLogCursor = 0;
    gameModeFailureReported = false;
    ui = std::make_unique<UiManager>();
    started = false;
    hud = false;
    uploadedRevision = 0;
    clearRender();
}

void GameUi::reloadWidget(const std::string &path) {
    if (!started || !ui)
        return;
    auto &resources = config.renderer->resourceManager();
    const auto text = resources.reloadGraph(resources::ResourceKind::Widget, path);
    if (!text) {
        forward("hot reload " + path + ": " + text.info.diagnostic.describe());
        return;
    }
    try {
        const auto asset = parseUi(text.data->contents);
        const int rebuilt = ui->reloadAsset(path, asset);
        if (rebuilt > 0)
            forward("hot reload " + path + ": " + std::to_string(rebuilt) + " widget(s) rebuilt");
    } catch (const std::exception &error) {
        forward("hot reload " + path + ": " + error.what());
    }
}

void GameUi::emitGameMode(const std::string &event, const std::vector<script::Value> &arguments) {
    if (!gameMode)
        return;
    (void)gameMode->emit(event, arguments);
    const auto &lines = gameMode->logs();
    for (; gameModeLogCursor < lines.size(); ++gameModeLogCursor)
        forward("subsystem=ui event=game-mode-log " + lines[gameModeLogCursor]);
    if (!gameMode->failure().empty() && !gameModeFailureReported) {
        gameModeFailureReported = true;
        forward("subsystem=ui event=game-mode-failure detail=" + gameMode->failure());
    }
}

void GameUi::collectMessages() {
    // FPS_ENGINE_UI_TRACE=1 logs every widget event as it reaches a graph (debugging menus).
    static const bool trace = environmentFlag("FPS_ENGINE_UI_TRACE");
    if (trace)
        for (const auto &event : ui->events()) {
            std::string arguments;
            for (const auto &argument : event.arguments)
                arguments += " " + script::toString(argument);
            forward("subsystem=ui event=widget-event widget=" + ui->assetPathOf(event.handle) +
                    " name=" + event.event + " handled=" + (event.handled ? "1" : "0") +
                    " args=" + arguments);
        }
    ui->clearEvents();
    for (const auto &message : ui->diagnostics())
        forward("subsystem=ui event=diagnostic detail=" + message);
    for (const auto &line : ui->logs())
        forward("subsystem=ui event=log " + line);
    ui->clearMessages();
}

void GameUi::setHud(const renderer::HudState &state, bool gameplayRunning) {
    const bool hit = state.hitMarkerSeconds > 0;
    ui->setGlobal("Game.Hud", gameplayRunning);
    ui->setGlobal("Player.Health", static_cast<std::int64_t>(std::max(state.playerHealth, 0)));
    ui->setGlobal("Player.Visible", gameplayRunning && state.playerHealth >= 0);
    ui->setGlobal("Weapon.Magazine", static_cast<std::int64_t>(std::max(state.magazine, 0)));
    ui->setGlobal("Weapon.Reserve", static_cast<std::int64_t>(std::max(state.reserve, 0)));
    ui->setGlobal("Weapon.Visible", gameplayRunning && state.magazine >= 0);
    ui->setGlobal("Weapon.OutOfAmmo", state.outOfAmmo);
    ui->setGlobal("Weapon.Name", state.weaponName);
    ui->setGlobal("Crosshair.Spread", static_cast<double>(std::max(state.crosshairSpread, 0.0f)));
    ui->setGlobal("Weapon.Reloading", state.reloadProgress >= 0);
    ui->setGlobal("Weapon.ReloadProgress",
                  static_cast<double>(std::max(state.reloadProgress, 0.0f)));
    ui->setGlobal("Target.Health", static_cast<std::int64_t>(std::max(state.targetHealth, 0)));
    ui->setGlobal("Target.Visible", gameplayRunning && state.targetHealth >= 0);
    ui->setGlobal("Combat.HitMarker", hit);
    ui->setGlobal("Crosshair.Normal", state.crosshair && !hit && !state.outOfAmmo);
    ui->setGlobal("Crosshair.Hit", state.crosshair && hit);
    ui->setGlobal("Crosshair.Empty", state.crosshair && !hit && state.outOfAmmo);
}

void GameUi::update(double deltaSeconds, GameUiViewport viewport, const GameUiInput &input) {
    if (!started)
        return;
    lastViewport = viewport;
    if (config.video)
        publishVideoGlobals(*ui, *config.video);
    UiInputFrame frame;
    const float px = input.pointerX - static_cast<float>(viewport.x);
    const float py = input.pointerY - static_cast<float>(viewport.y);
    frame.pointerValid = input.pointerValid && px >= 0 && py >= 0 &&
                         px < static_cast<float>(viewport.width) &&
                         py < static_cast<float>(viewport.height) &&
                         ui->inputMode() != InputMode::GameOnly && ui->cursorVisible();
    frame.pointerX = px;
    frame.pointerY = py;
    frame.pointerDown = input.pointerDown && frame.pointerValid;
    if (ui->inputMode() != InputMode::GameOnly) {
        frame.up = input.navUp;
        frame.down = input.navDown;
        frame.left = input.navLeft;
        frame.right = input.navRight;
        frame.accept = input.navAccept;
        frame.back = input.navBack;
    }
    frame.wheel = frame.pointerValid ? input.wheel : 0;
    if (ui->inputMode() != InputMode::GameOnly) {
        frame.typed = input.typed;
        frame.backspace = input.textBackspace;
        frame.deleteKey = input.textDelete;
        frame.home = input.textHome;
        frame.end = input.textEnd;
        frame.shift = input.textShift;
        frame.selectAll = input.textSelectAll;
        frame.copy = input.textCopy;
        frame.cut = input.textCut;
        frame.paste = input.textPaste;
    }
    {
        static const bool trace = environmentFlag("FPS_ENGINE_UI_TRACE");
        if (trace && (frame.up || frame.down || frame.left || frame.right || frame.accept ||
                      frame.back || !input.pressedActions.empty()))
            forward(std::string("subsystem=ui event=nav up=") + (frame.up ? "1" : "0") +
                    " down=" + (frame.down ? "1" : "0") + " accept=" + (frame.accept ? "1" : "0") +
                    " back=" + (frame.back ? "1" : "0") +
                    " popup=" + (ui->popupOpen() ? "1" : "0") + " focus=" + ui->focusedWidget() +
                    " actions=" + std::to_string(input.pressedActions.size()));
    }
    // Input actions reach the game-mode graph first so a Pause press can create the menu this
    // frame; widget interaction then sees the new widget.
    for (const auto &action : input.pressedActions)
        emitGameMode("Input." + action + ".Pressed", {});
    for (const auto &action : input.releasedActions)
        emitGameMode("Input." + action + ".Released", {});
    ui->update(deltaSeconds,
               {static_cast<float>(viewport.width), static_cast<float>(viewport.height)}, frame);
    if (gameMode) {
        (void)gameMode->advance(deltaSeconds);
        emitGameMode("Tick", {deltaSeconds});
    }
    collectMessages();
}

void GameUi::render(int windowWidth, int windowHeight) {
    if (!started || !config.renderer || windowWidth <= 0 || windowHeight <= 0)
        return;
    list.clear();
    ui->draw(list);
    auto &atlas = ui->font().atlas();
    if (atlas.revision() != uploadedRevision) {
        config.renderer->setGameUiTexture(atlas.width(), atlas.height(), atlas.pixels());
        uploadedRevision = atlas.revision();
    }
    vertices.clear();
    vertices.reserve(list.vertices.size());
    const float width = static_cast<float>(windowWidth), height = static_cast<float>(windowHeight);
    for (const auto &v : list.vertices)
        vertices.push_back({(static_cast<float>(lastViewport.x) + v.x) / width * 2 - 1,
                            (static_cast<float>(lastViewport.y) + v.y) / height * 2 - 1, v.u, v.v,
                            v.r, v.g, v.b, v.a});
    config.renderer->drawGameUi(vertices, list.indices);
}

bool GameUi::setDeathScreen(const std::string &path) {
    if (!started || !ui)
        return false;
    if (path == deathPath && (path.empty() || ui->exists(deathHandle)))
        return true;
    if (!deathHandle.empty()) {
        ui->removeFromParent(deathHandle);
        ui->destroy(deathHandle);
        deathHandle.clear();
    }
    deathPath = path;
    if (path.empty())
        return true;
    std::string diagnostic;
    const auto asset = host.loadWidget ? host.loadWidget(path, diagnostic) : std::nullopt;
    if (!asset) {
        forward("subsystem=ui event=death-screen-unavailable path=" + path +
                " detail=" + diagnostic);
        deathPath.clear();
        return false;
    }
    deathHandle = ui->create(*asset, path);
    // Above the HUD and the pause menu's backdrop so the fade covers the whole view.
    ui->addToViewport(deathHandle, 50);
    collectMessages();
    return true;
}

void GameUi::clearRender() {
    if (config.renderer)
        config.renderer->drawGameUi({}, {});
}

} // namespace fps::ui
