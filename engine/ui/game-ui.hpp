#pragma once

// Game UI host (ADR 0055): everything the sandbox and editor Play share to run `.fpsui` widgets.
// It loads the project font and the game-mode graph named by project.fpssettings, owns the
// widget manager, feeds it pointer / navigation input, routes input actions into the game-mode
// graph (`Input.<action>.Pressed`, so Pause is data), publishes gameplay and video values for
// bindings, and uploads the geometry to the renderer's game UI layer.

#include "engine/renderer/renderer.hpp"
#include "engine/renderer/video-settings.hpp"
#include "engine/script/script.hpp"
#include "engine/ui/ui-runtime.hpp"
#include "engine/ui/ui-script.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fps::ui {

struct GameUiConfig {
    renderer::Renderer *renderer = nullptr;
    std::filesystem::path assetRoot;
    std::string gameModeAsset; // optional level override; empty uses project.fpssettings
    // The live settings the settings nodes edit. The host applies them (renderer, window).
    renderer::VideoSettings *video = nullptr;
    std::function<void()> applyVideo;
    std::function<void()> saveVideo;
    std::function<void()> quitGame;
    std::function<bool(const std::string &level)> openLevel;
    std::function<void(bool)> setGamePaused;
    std::function<bool()> gamePaused;
    std::function<void(const std::string &)> log;
};

// One frame of host input for the UI. Pointer coordinates are window pixels.
struct GameUiInput {
    bool pointerValid = false;
    float pointerX = 0;
    float pointerY = 0;
    bool pointerDown = false;
    bool navUp = false;
    bool navDown = false;
    bool navLeft = false;
    bool navRight = false;
    bool navAccept = false;
    bool navBack = false;
    float wheel = 0; // mouse-wheel notches this frame (positive = away from the user)
    // Text entry for a focused Editable Text (see UiInputFrame).
    std::string typed;
    bool textBackspace = false, textDelete = false, textHome = false, textEnd = false;
    bool textShift = false, textSelectAll = false, textCopy = false, textCut = false,
         textPaste = false;
    // Gameplay input actions that changed this frame (names from the .fpsinput action map).
    std::vector<std::string> pressedActions;
    std::vector<std::string> releasedActions;
};

struct GameUiViewport {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

class GameUi {
  public:
    explicit GameUi(GameUiConfig config);
    ~GameUi();
    GameUi(const GameUi &) = delete;
    GameUi &operator=(const GameUi &) = delete;

    // Loads the font and the game-mode graph and fires `BeginPlay`. Problems never throw: they
    // are logged and the UI keeps working without the missing part.
    void begin();
    // Removes every widget and stops the game-mode graph.
    void end();
    bool running() const noexcept {
        return started;
    }

    // Publishes the gameplay readouts widgets bind to (Player.Health, Weapon.Magazine, ...).
    void setHud(const renderer::HudState &hud, bool gameplayRunning);
    // True when the game-mode graph put a widget on screen during BeginPlay (the HUD): the host
    // then keeps the renderer's pixel HUD off.
    bool hudProvided() const noexcept {
        return hud;
    }

    void update(double deltaSeconds, GameUiViewport viewport, const GameUiInput &input);
    // Hot reload (ADR 0063, part 15): re-reads the .fpsui at `path` and rebuilds the live widgets
    // that show it. Graph edits take effect at the next Play.
    void reloadWidget(const std::string &path);
    // Builds and uploads this frame's geometry; `windowWidth/Height` are the swapchain pixels.
    void render(int windowWidth, int windowHeight);
    // Removes the UI geometry from the renderer (editor Stop).
    void clearRender();

    UiManager &manager() {
        return *ui;
    }
    const UiManager &manager() const {
        return *ui;
    }
    // Death screen (ADR 0067): puts the game mode's death-screen widget on top of the HUD (empty
    // path removes it). The widget reads the Death.* globals; the host publishes them each frame
    // (`manager().setGlobal`). Returns false when the widget cannot be loaded (logged).
    bool setDeathScreen(const std::string &path);
    const std::string &deathScreen() const noexcept {
        return deathPath;
    }
    // Game-mode graph events (ADR 0065); ignored when the project has no game-mode graph.
    void sendGameModeEvent(const std::string &event, const std::vector<script::Value> &arguments) {
        emitGameMode(event, arguments);
    }
    bool blocksGameInput() const {
        return ui->blocksGameInput();
    }
    bool wantsNavigation() const {
        return ui->capturesNavigation();
    }
    const std::string &fontDiagnostic() const;

  private:
    GameUiConfig config;
    UiHostCallbacks host;
    std::unique_ptr<UiManager> ui;
    std::unique_ptr<script::Instance> gameMode;
    std::size_t gameModeLogCursor = 0;
    bool gameModeFailureReported = false;
    bool started = false;
    bool hud = false;
    std::uint64_t uploadedRevision = 0;
    UiDrawList list;
    std::vector<renderer::UiVertex> vertices;
    GameUiViewport lastViewport;
    std::string deathPath;   // death-screen widget asset, empty when none
    std::string deathHandle; // its live instance

    void forward(const std::string &message);
    void emitGameMode(const std::string &event, const std::vector<script::Value> &arguments);
    void collectMessages();
};

} // namespace fps::ui
