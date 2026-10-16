#pragma once

// Runtime UI (ADR 0055): widget instances created from `.fpsui` assets, the viewport stack,
// layout, pointer + keyboard + gamepad interaction (hover, press, focus, navigation), property
// bindings and the events routed into each widget's `.fpsgraph`. The manager neither draws nor
// reads devices: the host feeds it one `UiInputFrame` per frame and uploads the `UiDrawList` it
// builds, so the same code runs in the sandbox, in editor Play and in the designer preview.

#include "engine/script/script.hpp"
#include "engine/ui/ui-asset.hpp"
#include "engine/ui/ui-font.hpp"
#include "engine/ui/ui-layout.hpp"
#include "engine/ui/ui-style.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

enum class InputMode : int { GameOnly = 0, UiOnly, GameAndUi };
std::string_view inputModeName(InputMode mode) noexcept;
std::optional<InputMode> parseInputMode(std::string_view name) noexcept;

// One frame of UI input. Positions are pixels relative to the UI viewport's top-left corner.
struct UiInputFrame {
    bool pointerValid = false;
    float pointerX = 0;
    float pointerY = 0;
    bool pointerDown = false; // primary button state
    // Pressed this frame (navigation actions: arrows / d-pad / stick, accept, back).
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool accept = false;
    bool back = false;
    // Mouse wheel notches this frame, positive = away from the user (scrolls content up).
    float wheel = 0;
    // Text entry for Editable Text (the host fills these; all default to nothing).
    std::string typed; // UTF-8 characters typed this frame
    bool backspace = false, deleteKey = false, home = false, end = false;
    bool shift = false, selectAll = false, copy = false, cut = false, paste = false;
};

struct UiVertex {
    float x = 0;
    float y = 0;
    float u = 0;
    float v = 0;
    float r = 1;
    float g = 1;
    float b = 1;
    float a = 1;
};

struct UiDrawList {
    std::vector<UiVertex> vertices;
    std::vector<std::uint32_t> indices;
    void clear() {
        vertices.clear();
        indices.clear();
    }
};

// Drawing backend for widgets. Coordinates are pixels, colours are authored sRGB with straight
// alpha. The runtime draws into a vertex list for the renderer; the designer draws into ImGui.
class UiCanvas {
  public:
    virtual ~UiCanvas() = default;
    virtual void fillRounded(const Rect &rect, float radius, const Color &color) = 0;
    virtual void ringRounded(const Rect &rect, float radius, float thickness,
                             const Color &color) = 0;
    virtual void circle(float centerX, float centerY, float radius, const Color &color) = 0;
    virtual void line(float x0, float y0, float x1, float y1, float thickness,
                      const Color &color) = 0;
    // Draws one line of text; (x, y) is the top-left of its line box.
    virtual void text(const std::string &text, int pixelSize, float x, float y,
                      const Color &color) = 0;
    // The same line drawn with a style face of the family (bold/italic). Canvases without faces
    // draw with the regular face.
    virtual void textFace(const std::string &text, int pixelSize, float x, float y,
                          const Color &color, UiFont &face) {
        (void)face;
        this->text(text, pixelSize, x, y, color);
    }
    virtual void image(const std::string &texture, const Rect &rect, const Color &tint) = 0;
    // Transform (pixels) applied to everything drawn until the next call. The default ignores
    // it; the runtime geometry canvas applies it, the designer preview does not yet.
    virtual void setTransform(const RenderTransform &pixels) {
        (void)pixels;
    }
    // Clip rectangle (pixels) for everything drawn until the next call; nullopt = no clip.
    virtual void setClip(const std::optional<Rect> &pixels) {
        (void)pixels;
    }
};

// A widget event as it reached the graph (kept for diagnostics and tests).
struct UiEventRecord {
    std::string handle;
    std::string event; // "<Widget>.OnClicked", "Construct", ...
    std::vector<script::Value> arguments;
    bool handled = false; // the graph had a matching event node
};

class UiManager {
  public:
    using ImageLoader = std::function<bool(const std::string &path, std::uint32_t &width,
                                           std::uint32_t &height, std::vector<std::uint8_t> &rgba)>;
    using GraphLoader = std::function<std::optional<std::string>(const std::string &path)>;
    // Text of a .fpsuistyle document (ADR 0063, part 8); nullopt when it cannot be read.
    using StyleLoader = std::function<std::optional<std::string>(const std::string &path)>;
    using BindingsFactory = std::function<script::Bindings()>;

    UiManager();
    ~UiManager();
    UiManager(const UiManager &) = delete;
    UiManager &operator=(const UiManager &) = delete;

    // ---- Setup ----
    void setFont(std::shared_ptr<UiFont> font);
    UiFont &font() {
        return *fontPtr;
    }
    void setImageLoader(ImageLoader loader) {
        imageLoader = std::move(loader);
    }
    void setGraphLoader(GraphLoader loader) {
        graphLoader = std::move(loader);
    }
    // Loads a placed User Widget's .fpsui (ADR 0063, part 12); nullopt when it cannot be read.
    void setUserWidgetLoader(UserWidgetLoader loader) {
        userWidgetLoader = std::move(loader);
    }
    void setStyleLoader(StyleLoader loader) {
        styleLoader = std::move(loader);
        styleCache.clear();
    }
    // The project default style (project.fpssettings default-ui-style); empty = none.
    void setDefaultStyle(std::string path) {
        defaultStyle = std::move(path);
    }
    // Native functions every widget graph can call (the host registers its UI/settings nodes).
    void setBindingsFactory(BindingsFactory factory) {
        bindingsFactory = std::move(factory);
    }
    // Multiplies the DPI scale (a user "UI scale" setting).
    void setClipboard(std::function<std::string()> read,
                      std::function<void(const std::string &)> write) {
        clipboardRead = std::move(read);
        clipboardWrite = std::move(write);
    }
    void setUserScale(float scale) {
        userScale = scale > 0 ? scale : 1;
    }

    // ---- Widgets (Create Widget / Add to Viewport / Remove from Parent) ----
    // Creates an instance of `asset` and compiles its graph; returns the handle. Fires the
    // graph's `Construct` event. A graph that fails to load or compile leaves the widget
    // working without events and reports the problem in `diagnostics()`.
    std::string create(const UiAsset &asset, const std::string &assetPath);
    bool addToViewport(const std::string &handle, int zOrder = 0);
    // Rebuilds a widget's tree from an edited asset (the designer's live preview).
    bool replaceAsset(const std::string &handle, const UiAsset &asset);
    // Hot reload (ADR 0063, part 15): rebuilds every instance of `path` from `asset` and every
    // instance that nests `path`, keeping each instance's graph and state. Returns the count.
    int reloadAsset(const std::string &path, const UiAsset &asset);
    bool removeFromParent(const std::string &handle); // fires `Destruct`; the widget stays alive
    void destroy(const std::string &handle);
    bool exists(const std::string &handle) const;
    // Widget animations (ADR 0063, part 11). Play runs forward from the start, or resumes; Reverse
    // runs backward from the end. Playing to the end (or back to the start) fires AnimationFinished
    // with the animation name. Stop keeps the pose where it is. Seek sets the pose at `seconds`
    // without playing or firing events. All return false for an unknown handle or animation.
    bool playAnimation(const std::string &handle, const std::string &name, bool reverse = false);
    bool stopAnimation(const std::string &handle, const std::string &name);
    bool seekAnimation(const std::string &handle, const std::string &name, float seconds);
    bool animationPlaying(const std::string &handle, const std::string &name);
    // Seconds into the animation (0 when it was never played or seeked).
    float animationTime(const std::string &handle, const std::string &name);
    // "Self" names the widget whose graph is running (Unreal's Get Self); other handles pass.
    std::string resolveHandle(const std::string &handle) const;
    bool inViewport(const std::string &handle) const;
    std::vector<std::string> viewportHandles() const; // back to front
    std::size_t widgetCount() const noexcept {
        return instances.size();
    }
    const std::string &assetPathOf(const std::string &handle) const;

    // ---- Widget properties by name (Set Text, Set Visibility, ...) ----
    bool setText(const std::string &handle, const std::string &widget, const std::string &text);
    bool setVisibility(const std::string &handle, const std::string &widget, Visibility value);
    bool setEnabled(const std::string &handle, const std::string &widget, bool enabled);
    bool setValue(const std::string &handle, const std::string &widget, float value);
    bool setChecked(const std::string &handle, const std::string &widget, bool checked);
    bool setSelectedIndex(const std::string &handle, const std::string &widget, int index);
    // Current state, for tests and natives.
    std::optional<std::string> text(const std::string &handle, const std::string &widget) const;
    std::optional<float> value(const std::string &handle, const std::string &widget) const;
    // The widget's properties as built (after styles are applied); for tests and the designer.
    std::optional<WidgetProps> widgetProps(const std::string &handle,
                                           const std::string &widget) const;
    std::optional<bool> checked(const std::string &handle, const std::string &widget) const;
    std::optional<int> selectedIndex(const std::string &handle, const std::string &widget) const;
    std::optional<Visibility> visibility(const std::string &handle,
                                         const std::string &widget) const;
    // The widget under (x, y) in viewport pixels, whatever its type (designer picking); empty
    // when none. Valid after update().
    std::string pick(const std::string &handle, float x, float y) const;
    // Layout units to pixels for a widget (the DPI scale in effect after update()).
    float scaleOf(const std::string &handle) const;
    // Arranged rectangle of a widget in physical pixels (valid after update()).
    std::optional<Rect> widgetRect(const std::string &handle, const std::string &widget) const;
    // Focused widget name of the topmost interactive widget ("" when none).
    std::string focusedWidget() const;
    bool popupOpen() const noexcept {
        return popupNode >= 0;
    }
    // Fires a graph event on a widget instance as if the user caused it.
    bool fire(const std::string &handle, const std::string &event,
              const std::vector<script::Value> &arguments = {});
    // Calls a native-free graph event on every widget in the viewport (e.g. game events).
    void broadcast(const std::string &event, const std::vector<script::Value> &arguments = {});

    // ---- Variables shared by every widget graph and binding (Player.Health, Video.VSync) ----
    void setGlobal(const std::string &name, script::Value value);
    const script::Value *global(const std::string &name) const;
    // Text of `format` with every {Variable} replaced (graph variable, then global).
    std::string interpolate(const std::string &handle, const std::string &format) const;

    // ---- Input mode ----
    void setInputMode(InputMode mode) {
        mode_ = mode;
    }
    InputMode inputMode() const noexcept {
        return mode_;
    }
    void setCursorVisible(bool visible) {
        cursor = visible;
    }
    bool cursorVisible() const noexcept {
        return cursor;
    }
    void setGamePaused(bool paused) {
        gamePaused_ = paused;
    }
    bool gamePaused() const noexcept {
        return gamePaused_;
    }
    // True while the pointer is over a widget that wants it (so the game must not fire/look).
    bool pointerOverUi() const noexcept {
        return overUi;
    }
    // True when UI owns keyboard/gamepad navigation: the mode is not GameOnly and a focusable
    // widget is in the viewport.
    bool capturesNavigation() const;
    // True when the game should ignore its own gameplay input this frame.
    bool blocksGameInput() const {
        return mode_ == InputMode::UiOnly || (mode_ == InputMode::GameAndUi && overUi);
    }

    // ---- Frame ----
    // Runs bindings, layout, interaction and graph ticks for a viewport of `viewportPixels`.
    void update(double deltaSeconds, Vec2 viewportPixels, const UiInputFrame &input);
    // Appends the geometry of every viewport widget, back to front. Coordinates are pixels
    // relative to the viewport origin, colours are linear.
    void draw(UiDrawList &list);
    void draw(UiCanvas &canvas);
    // Design mode (the UI Designer's preview): bindings and {Variable} text are left as authored
    // and nothing is interactive.
    void setDesignMode(bool enabled) {
        design = enabled;
    }

    // Logs and errors since the last call to clearMessages().
    const std::vector<std::string> &diagnostics() const noexcept {
        return messages;
    }
    const std::vector<std::string> &logs() const noexcept {
        return logLines;
    }
    void clearMessages() {
        messages.clear();
        logLines.clear();
    }
    const std::vector<UiEventRecord> &events() const noexcept {
        return eventLog;
    }
    void clearEvents() {
        eventLog.clear();
    }

    struct Instance;

  private:
    friend struct UiManagerAccess;
    std::map<std::string, std::unique_ptr<Instance>> instances;
    std::vector<std::string> order; // viewport order, back to front
    std::shared_ptr<UiFont> fontPtr;
    ImageLoader imageLoader;
    GraphLoader graphLoader;
    StyleLoader styleLoader;
    UserWidgetLoader userWidgetLoader;
    std::string defaultStyle;
    std::map<std::string, std::optional<UiStyle>> styleCache;
    BindingsFactory bindingsFactory;
    std::map<std::string, script::Value, std::less<>> globals;
    std::vector<std::string> messages;
    std::vector<std::string> logLines;
    std::vector<UiEventRecord> eventLog;
    std::vector<std::string> pendingDestroy;
    InputMode mode_ = InputMode::GameOnly;
    bool cursor = false;
    bool gamePaused_ = false;
    bool overUi = false;
    bool design = false;
    bool wasDown = false;
    // Clipboard for Editable Text: the host may connect the system clipboard; otherwise an
    // in-process buffer is used.
    std::function<std::string()> clipboardRead;
    std::function<void(const std::string &)> clipboardWrite;
    std::string clipboard;
    bool focusVisible = false;
    float userScale = 1;
    float lastPointerX = -1, lastPointerY = -1;
    // Scroll Box thumb drag in progress: the box's handle and name, the pointer position along
    // its axis at press time (layout units) and the offset then.
    std::string scrollDragHandle, scrollDragWidget;
    float scrollDragPointer = 0, scrollDragStartOffset = 0;
    std::string currentHandle; // widget whose event is being dispatched
    std::uint64_t nextHandle = 1;
    std::uint64_t nextOrder = 1;
    // Interaction target shared across the viewport stack: the widget under the pointer, the
    // pressed widget (captured until release) and the keyboard/gamepad focus.
    std::string hoverHandle, pressedHandle, focusHandle;
    int hoverNode = -1, pressedNode = -1, focusNode = -1;
    // Open Combo Box popup.
    std::string popupHandle;
    int popupNode = -1, popupHighlight = 0;

    Instance *find(const std::string &handle) const;
    void note(const std::string &message);
    // Parsed style for `path`, cached (a failed path is cached too, so it is reported once).
    // The tree to build: User Widgets expanded from their assets (errors are diagnostics).
    Widget expandedRoot(const UiAsset &asset, const std::string &assetPath);
    // Generates the visible rows of every List View and Tile View from its script array and
    // rebuilds the tree when they changed (ADR 0063, part 14).
    void refreshLists(Instance &instance);
    // A press inside a List View or Tile View selects the item under the pointer.
    void selectListItem(Instance &instance, int hitNode, float x, float y);
    const std::optional<UiStyle> &styleFor(const std::string &path);
    // Applies the Button styles of a freshly built tree: state colours, corner radius, padding.
    void applyStyles(LayoutTree &tree);
    // Advances the playing animations of one instance and fires AnimationFinished for those that
    // end.
    void advanceAnimations(Instance &instance, double deltaSeconds);
    // Writes the sampled track values of `animation` at `seconds` into the widgets.
    void applyAnimation(Instance &instance, const WidgetAnimation &animation, float seconds);
    void dispatch(Instance &instance, int node, std::string_view event,
                  std::vector<script::Value> arguments);
    void dispatchRaw(Instance &instance, const std::string &event,
                     std::vector<script::Value> arguments);
    void applyBindings(Instance &instance);
    void closePopup();
    void activate(Instance &instance, int node);
    // Applies this frame's text entry to the focused Editable Text (ADR 0063).
    void editText(Instance &instance, int node, const UiInputFrame &input);
    void changeSlider(Instance &instance, int node, float value);
    void selectOption(Instance &instance, int node, int index);
    void processInput(Vec2 viewport, const UiInputFrame &input);
    void flushDestroy();
};

// Display string of a script value in UI text (shared by {Variable} interpolation and Log).
std::string displayString(const script::Value &value);

} // namespace fps::ui
