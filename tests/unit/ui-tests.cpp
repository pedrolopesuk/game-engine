// Widget Blueprint (.fpsui) assets, layout, hit testing, focus navigation, event dispatch into
// graphs, bindings, script nodes and the shipped pause menu (ADR 0055).

#include "engine/script/script.hpp"
#include "engine/ui/ui-asset.hpp"
#include "engine/ui/ui-font.hpp"
#include "engine/ui/ui-layout.hpp"
#include "engine/ui/ui-list.hpp"
#include "engine/ui/ui-rich-text.hpp"
#include "engine/ui/ui-runtime-internal.hpp"
#include "engine/ui/ui-script.hpp"
#include "engine/ui/ui-style.hpp"
#include "engine/ui/ui-text-edit.hpp"
#include "tests/unit/no-crt-dialogs.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace {
using namespace fps::ui;
namespace script = fps::script;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = .01f) {
    return std::abs(a - b) <= tolerance;
}

bool throwsContaining(const std::function<void()> &action, const std::string &needle) {
    try {
        action();
    } catch (const std::exception &error) {
        return std::string(error.what()).find(needle) != std::string::npos;
    }
    return false;
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot open " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// Fixed-width fake font: every character is half the font size wide, a line is 1.2 em tall.
LayoutServices fakeServices() {
    LayoutServices services;
    services.measureText = [](std::string_view text, float size, float wrapWidth) {
        float width = static_cast<float>(text.size()) * size * .5f;
        float lines = 1;
        if (wrapWidth > 0 && width > wrapWidth) {
            lines = std::ceil(width / wrapWidth);
            width = wrapWidth;
        }
        return Vec2{width, lines * size * 1.2f};
    };
    services.imageSize = [](const std::string &) { return Vec2{40, 20}; };
    return services;
}

Widget canvasChild(WidgetType type, const std::string &name, Color anchors, Color offsets) {
    auto widget = makeWidget(type, name);
    widget.anchors = anchors;
    widget.offsets = offsets;
    return widget;
}

void assetTests() {
    // Round trip with defaults omitted.
    UiAsset asset;
    asset.graph = "ui/test.fpsgraph";
    auto panel = makeWidget(WidgetType::Border, "Panel");
    panel.anchors = {.5f, .5f, .5f, .5f};
    panel.offsets = {0, 0, 400, 300};
    panel.alignment = {.5f, .5f};
    panel.brushColor = {.1f, .2f, .3f, .9f};
    auto column = makeWidget(WidgetType::VerticalBox, "Column");
    auto title = makeWidget(WidgetType::Text, "Title");
    title.text = "Pause Menu";
    title.fontSize = 32;
    title.justification = Justify::Center;
    auto button = makeWidget(WidgetType::Button, "ResumeButton");
    button.slotPadding = {0, 8, 0, 8};
    button.bindings = {"enabled=Game.CanResume"};
    auto label = makeWidget(WidgetType::Text, "ResumeLabel");
    label.text = "Resume {Player.Health}";
    button.children.push_back(label);
    auto combo = makeWidget(WidgetType::ComboBox, "Quality");
    combo.options = {"Low", "Medium", "High"};
    combo.selectedIndex = 2;
    column.children = {title, button, combo};
    panel.children = {column};
    asset.root.children = {panel};

    const auto text = serializeUi(asset);
    require(text.rfind("fps-ui 6\n", 0) == 0, "serialized assets carry signature and version");
    require(text.find("fill-color") == std::string::npos &&
                text.find("font-size 32") != std::string::npos,
            "only fields that differ from the widget defaults are written");
    const auto parsed = parseUi(text);
    if (!(parsed == asset)) {
        std::string detail;
        forEachWidget(asset.root, [&](const Widget &widget) {
            const auto *other = findWidget(parsed.root, widget.name);
            if (!other || !(static_cast<const WidgetProps &>(*other) ==
                            static_cast<const WidgetProps &>(widget)))
                detail += " " + widget.name;
        });
        require(false, "a .fpsui document round-trips; differs:" + detail + "\n" + text);
    }
    require(serializeUi(parsed) == text, "serialization is stable");

    // Rejections.
    require(throwsContaining([&] { parseUi("fps-scene 1\n"); }, "fps-ui"), "wrong signature");
    require(
        throwsContaining([&] { parseUi("fps-ui 7\nwidget CanvasPanel\nname \"A\"\nendwidget\n"); },
                         "unsupported version"),
        "future version is rejected");
    require(throwsContaining([&] { parseUi("fps-ui 1\n"); }, "no root"), "no root widget");
    const std::string head = "fps-ui 1\n";
    require(
        throwsContaining(
            [&] { parseUi(head + "widget CanvasPanel\nname \"A\"\nfont-size 12\nendwidget\n"); },
            "unknown field 'font-size' for CanvasPanel"),
        "a key of another widget type is rejected");
    require(throwsContaining(
                [&] {
                    parseUi(head + "widget CanvasPanel\nname \"A\"\nwidget Text\nname \"A\"\n"
                                   "endwidget\nendwidget\n");
                },
                "duplicate widget name"),
            "duplicate widget names are rejected");
    require(throwsContaining(
                [&] {
                    parseUi(head + "widget CanvasPanel\nname \"A\"\nwidget Text\nname \"B\"\n"
                                   "widget Text\nname \"C\"\nendwidget\nendwidget\nendwidget\n");
                },
                "holds at most 0 children"),
            "leaf widgets cannot have children");
    require(throwsContaining(
                [&] { parseUi(head + "widget CanvasPanel\nname \"A\"\nname \"B\"\nendwidget\n"); },
                "duplicate field"),
            "duplicate fields are rejected");
    require(
        throwsContaining(
            [&] { parseUi(head + "widget Slider\nname \"S\"\nbind \"colour=X\"\nendwidget\n"); },
            "bindable property"),
        "unknown bound property is rejected");
    require(
        throwsContaining([&] { parseUi(head + "widget Banana\nendwidget\n"); }, "unknown widget"),
        "unknown widget type");
    require(
        throwsContaining([&] { parseUi(head + "widget CanvasPanel\nname \"A\"\n"); }, "endwidget"),
        "missing endwidget");
    require(throwsContaining(
                [&] {
                    parseUi(head +
                            "widget Image\nname \"I\"\ntexture \"../secret.png\"\nendwidget\n");
                },
                "project-relative"),
            "image paths cannot escape the project");
    auto broken = asset;
    broken.root.children[0].children[0].children[2].selectedIndex = 9;
    require(!validate(broken).empty(), "selected index outside the options is invalid");
    require(references(asset).size() == 1 && references(asset)[0].first == "ui/test.fpsgraph",
            "the graph is a reference");

    // Tree edits.
    auto edit = asset.root;
    require(addChild(edit, "Column", makeWidget(WidgetType::Text, "Title")),
            "adding a widget with a taken name succeeds by renaming");
    require(findWidget(edit, "Title_1") != nullptr, "the duplicate name is made unique");
    require(!addChild(edit, "Title", makeWidget(WidgetType::Text, "X")),
            "leaves cannot take children");
    require(addChild(edit, "Column", makeWidget(WidgetType::VerticalBox, "Extra")),
            "add a nested panel");
    require(moveWidget(edit, "Title_1", "Extra"), "reparent a widget");
    require(findParent(edit, "Title_1")->name == "Extra", "widget moved under Extra");
    require(!moveWidget(edit, "Quality", "Panel"),
            "a full single-child parent refuses a second child");
    require(!moveWidget(edit, "Panel", "Column"), "a widget cannot move into its own subtree");
    require(moveWidget(edit, "Quality", "Column", 0) &&
                findWidget(edit, "Column")->children.front().name == "Quality",
            "move to an index in the same parent");
    require(renameWidget(edit, "Quality", "Preset") && !renameWidget(edit, "Preset", "Title") &&
                !renameWidget(edit, "Preset", "bad name"),
            "rename validates the new name");
    require(wrapWidget(edit, "Preset", WidgetType::SizeBox) &&
                findParent(edit, "Preset")->type == WidgetType::SizeBox,
            "wrap with a Size Box");
    require(removeWidget(edit, "Title_1") && !removeWidget(edit, "Root") &&
                findWidget(edit, "Title_1") == nullptr,
            "remove a widget; the root stays");
    require(uniqueName(edit, "Title") == "Title_1", "unique name");
}

void layoutTests() {
    const auto services = fakeServices();
    // Anchors: point anchor with alignment, stretched anchor with margins.
    auto root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children.push_back(
        canvasChild(WidgetType::Spacer, "Center", {.5f, .5f, .5f, .5f}, {10, 20, 200, 100}));
    root.children.back().alignment = {.5f, .5f};
    root.children.push_back(
        canvasChild(WidgetType::Spacer, "Stretch", {0, 0, 1, 1}, {10, 20, 30, 40}));
    root.children.push_back(
        canvasChild(WidgetType::Spacer, "BottomRight", {1, 1, 1, 1}, {-5, -5, 50, 20}));
    root.children.back().alignment = {1, 1};
    root.children.push_back(
        canvasChild(WidgetType::Spacer, "Row", {0, .5f, 1, .5f}, {0, 0, 0, 60}));
    auto tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    const auto rect = [&](const char *name) {
        return tree.nodes[static_cast<std::size_t>(tree.find(name))].rect;
    };
    require(rect("Root") == Rect{0, 0, 1000, 800}, "the root fills the viewport");
    require(near(rect("Center").x, 500 + 10 - 100) && near(rect("Center").y, 400 + 20 - 50) &&
                near(rect("Center").w, 200) && near(rect("Center").h, 100),
            "point anchor + offsets + alignment pivot");
    require(rect("Stretch") == Rect{10, 20, 960, 740}, "stretched anchors use margins");
    require(near(rect("BottomRight").x, 1000 - 5 - 50) && near(rect("BottomRight").y, 800 - 5 - 20),
            "bottom-right anchor with alignment (1,1)");
    require(near(rect("Row").x, 0) && near(rect("Row").w, 1000) && near(rect("Row").h, 60) &&
                near(rect("Row").y, 400),
            "stretch horizontally, fixed height vertically");

    // Vertical box: auto, fill weights, slot padding, alignment.
    auto box = makeWidget(WidgetType::VerticalBox, "Box");
    box.anchors = {0, 0, 0, 0};
    box.offsets = {0, 0, 300, 400};
    auto a = makeWidget(WidgetType::Spacer, "A");
    a.desiredSize = {50, 40};
    a.hAlign = HAlign::Left;
    auto b = makeWidget(WidgetType::Spacer, "B");
    b.fill = true;
    b.fillWeight = 1;
    auto c = makeWidget(WidgetType::Spacer, "C");
    c.fill = true;
    c.fillWeight = 3;
    c.slotPadding = {5, 10, 5, 10};
    auto d = makeWidget(WidgetType::Spacer, "D");
    d.desiredSize = {80, 30};
    d.hAlign = HAlign::Center;
    d.vAlign = VAlign::Center;
    box.children = {a, b, c, d};
    root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children = {box};
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    // Auto total = 40 + 30 = 70 (C's padding is inside its fill share); remaining 330 split 1:3.
    require(rect("A") == Rect{0, 0, 50, 40}, "auto child keeps its size and left alignment");
    require(near(rect("B").y, 40) && near(rect("B").h, 82.5f) && near(rect("B").w, 300),
            "fill child takes its weighted share");
    require(near(rect("C").y, 40 + 82.5f + 10) && near(rect("C").h, 247.5f - 20) &&
                near(rect("C").x, 5) && near(rect("C").w, 290),
            "slot padding insets a fill child");
    require(near(rect("D").x, 110) && near(rect("D").y, 370) && near(rect("D").w, 80),
            "centred auto child");

    // Horizontal box with fills.
    auto row = makeWidget(WidgetType::HorizontalBox, "Row2");
    row.anchors = {0, 0, 1, 0};
    row.offsets = {0, 0, 0, 50};
    auto left = makeWidget(WidgetType::Spacer, "L");
    left.desiredSize = {100, 10};
    auto mid = makeWidget(WidgetType::Spacer, "M");
    mid.fill = true;
    auto right = makeWidget(WidgetType::Spacer, "R");
    right.desiredSize = {60, 10};
    row.children = {left, mid, right};
    root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children = {row};
    tree = buildTree(root);
    computeLayout(tree, {800, 600}, services);
    require(near(rect("M").x, 100) && near(rect("M").w, 640) && near(rect("R").x, 740),
            "horizontal fill takes the remaining width");
    require(near(rect("L").h, 50), "children fill the cross axis by default");

    // Size Box: override, min, max; Border padding; Overlay; wrapped text asks for more height.
    auto size = makeWidget(WidgetType::SizeBox, "Size");
    size.anchors = {0, 0, 0, 0};
    size.widthHeightOverride = {200, 0};
    size.minSize = {0, 80};
    size.maxSize = {0, 0};
    auto inner = makeWidget(WidgetType::Spacer, "Inner");
    inner.desiredSize = {10, 20};
    size.children = {inner};
    auto border = makeWidget(WidgetType::Border, "Frame");
    border.anchors = {0, 0, 0, 0};
    border.offsets = {0, 0, 0, 0};
    border.autoSize = true;
    border.padding = {10, 5, 10, 5};
    auto content = makeWidget(WidgetType::Spacer, "Content");
    content.desiredSize = {100, 40};
    border.children = {content};
    root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children = {size, border};
    tree = buildTree(root);
    computeLayout(tree, {800, 600}, services);
    require(near(tree.nodes[static_cast<std::size_t>(tree.find("Size"))].desired.x, 200) &&
                near(tree.nodes[static_cast<std::size_t>(tree.find("Size"))].desired.y, 80),
            "size box override width and minimum height");
    require(rect("Frame") == Rect{0, 0, 120, 50} && rect("Content") == Rect{10, 5, 100, 40},
            "border pads its child and sizes to content");

    // Text measure, collapsed children, visibility.
    auto stack = makeWidget(WidgetType::VerticalBox, "Stack");
    stack.anchors = {0, 0, 0, 0};
    auto t1 = makeWidget(WidgetType::Text, "T1");
    t1.text = "Hello";
    t1.fontSize = 20;
    auto t2 = makeWidget(WidgetType::Text, "T2");
    t2.text = "Hidden";
    t2.visibility = Visibility::Collapsed;
    auto t3 = makeWidget(WidgetType::Text, "T3");
    t3.text = "x";
    t3.fontSize = 20;
    stack.children = {t1, t2, t3};
    root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children = {stack};
    tree = buildTree(root);
    computeLayout(tree, {800, 600}, services);
    require(near(tree.nodes[static_cast<std::size_t>(tree.find("T1"))].desired.x, 50) &&
                near(rect("T1").h, 24) && near(rect("T3").y, 24),
            "text uses measured size and collapsed widgets take no space");
    require(near(rect("T2").w, 0), "a collapsed widget has no area");
    auto hiddenRoot = root;
    findWidget(hiddenRoot, "T2")->visibility = Visibility::Hidden;
    tree = buildTree(hiddenRoot);
    computeLayout(tree, {800, 600}, services);
    require(near(rect("T3").y, 48), "a hidden widget keeps its space");

    // DPI scale.
    require(near(dpiScaleFor(1920, 1080, {1920, 1080}), 1) &&
                near(dpiScaleFor(1280, 720, {1920, 1080}), 2.0f / 3) &&
                near(dpiScaleFor(3840, 1080, {1920, 1080}), 1) &&
                near(dpiScaleFor(10, 10, {1920, 1080}), .25f) &&
                near(dpiScaleFor(0, 0, {1920, 1080}), 1),
            "DPI scale follows the smaller axis and is clamped");
}

void hitAndFocusTests() {
    const auto services = fakeServices();
    auto root = makeWidget(WidgetType::CanvasPanel, "Root");
    auto back = canvasChild(WidgetType::Border, "Back", {0, 0, 1, 1}, {0, 0, 0, 0});
    auto bottomButton =
        canvasChild(WidgetType::Button, "Bottom", {0, 0, 0, 0}, {100, 100, 200, 60});
    bottomButton.zOrder = 0;
    auto topButton = canvasChild(WidgetType::Button, "Top", {0, 0, 0, 0}, {150, 120, 200, 60});
    topButton.zOrder = 5;
    auto disabled = canvasChild(WidgetType::Button, "Disabled", {0, 0, 0, 0}, {100, 300, 200, 60});
    disabled.enabled = false;
    auto ghost = canvasChild(WidgetType::Button, "Ghost", {0, 0, 0, 0}, {500, 100, 100, 60});
    ghost.visibility = Visibility::HitTestInvisible;
    auto hidden =
        canvasChild(WidgetType::Button, "HiddenButton", {0, 0, 0, 0}, {500, 200, 100, 60});
    hidden.visibility = Visibility::Hidden;
    auto right = canvasChild(WidgetType::Slider, "Right", {0, 0, 0, 0}, {500, 400, 200, 40});
    auto below = canvasChild(WidgetType::CheckBox, "Below", {0, 0, 0, 0}, {100, 500, 200, 40});
    root.children = {back, bottomButton, topButton, disabled, ghost, hidden, right, below};
    auto tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    const auto name = [&](int index) {
        return index < 0 ? std::string("<none>")
                         : tree.nodes[static_cast<std::size_t>(index)].props.name;
    };
    require(name(hitTest(tree, 160, 130)) == "Top", "the higher Z-Order button wins the overlap");
    require(name(hitTest(tree, 110, 110)) == "Bottom",
            "outside the overlap the lower button is hit");
    require(name(hitTest(tree, 700, 700)) == "Back", "a Border background is hit");
    require(hitTest(tree, 700, 700, true) == -1, "interactive-only skips the background");
    require(name(hitTest(tree, 550, 120)) == "Back", "HitTestInvisible lets the click through");
    require(name(hitTest(tree, 550, 220)) == "Back", "Hidden widgets receive no input");
    require(name(hitTest(tree, 150, 330)) == "Disabled",
            "disabled widgets are still hit (and ignored)");

    const auto focusable = focusableNodes(tree);
    require(focusable.size() == 4,
            "disabled, hidden and hit-test-invisible widgets are not focusable");
    require(name(navigate(tree, -1, 1)) == "Bottom", "navigation starts at the first focusable");
    require(name(navigate(tree, tree.find("Bottom"), 1)) == "Top" ||
                name(navigate(tree, tree.find("Bottom"), 1)) == "Below",
            "down moves to a widget below");
    require(name(navigate(tree, tree.find("Below"), 0)) == "Top",
            "up returns to the nearest above");
    require(name(navigate(tree, tree.find("Below"), 3)) == "Right",
            "right finds the widget to the right");
    require(name(navigate(tree, tree.find("Below"), 1)) == "Below", "no candidate keeps focus");
}

// Fake host for graph tests.
struct Counters {
    int clicks = 0;
    int hovers = 0;
    int unhovers = 0;
    double slider = -1;
    int checks = -1;
    int selected = -1;
    std::string selectedText;
};

script::Node eventNode(std::uint64_t id, std::string name) {
    return {id,
            script::Op::Event,
            std::move(name),
            {{"then", script::Type::Execution, true, false}},
            false,
            {},
            {}};
}

script::Node callNode(std::uint64_t id, std::string name, std::vector<script::Argument> args,
                      std::string result = {}) {
    return {id,
            script::Op::Call,
            std::move(name),
            {{"in", script::Type::Execution, false, false},
             {"then", script::Type::Execution, true, false}},
            false,
            std::move(args),
            std::move(result)};
}

script::Argument eventArg(std::size_t index) {
    script::Argument argument;
    argument.kind = script::Argument::Kind::EventArg;
    argument.index = index;
    return argument;
}
script::Argument literal(script::Value value) {
    script::Argument argument;
    argument.literal = std::move(value);
    return argument;
}

void runtimeTests() {
    Counters counters;
    script::Graph graph;
    graph.variables = {{"LastValue", script::Type::Float, 0.0}};
    const auto link = [&](std::uint64_t from, std::uint64_t to) {
        graph.links.push_back({from, "then", to, "in"});
    };
    graph.nodes = {eventNode(1, "Go.OnClicked"),
                   callNode(2, "Count", {literal(std::string("click"))}),
                   eventNode(3, "Go.OnHovered"),
                   callNode(4, "Count", {literal(std::string("hover"))}),
                   eventNode(5, "Go.OnUnhovered"),
                   callNode(6, "Count", {literal(std::string("unhover"))}),
                   eventNode(7, "Volume.OnValueChanged"),
                   callNode(8, "RecordFloat", {literal(std::string("slider")), eventArg(0)}),
                   eventNode(9, "Mute.OnCheckStateChanged"),
                   callNode(10, "RecordFloat", {literal(std::string("check")), eventArg(0)}),
                   eventNode(11, "Quality.OnSelectionChanged"),
                   callNode(12, "RecordSelect", {eventArg(0), eventArg(1)}),
                   eventNode(13, "Construct"),
                   callNode(14, "Count", {literal(std::string("construct"))}),
                   eventNode(15, "Destruct"),
                   callNode(16, "Count", {literal(std::string("destruct"))}),
                   {17,
                    script::Op::SetVariable,
                    "LastValue",
                    {{"in", script::Type::Execution, false, false},
                     {"then", script::Type::Execution, true, false}},
                    0.0,
                    {eventArg(0)},
                    {}}};
    for (const auto &[from, to] : std::vector<std::pair<std::uint64_t, std::uint64_t>>{
             {1, 2}, {3, 4}, {5, 6}, {7, 8}, {9, 10}, {11, 12}, {13, 14}, {15, 16}, {8, 17}})
        link(from, to);
    const auto graphText = script::serialize(graph);
    const auto install = [&](UiManager &manager) {
        manager.setGraphLoader([graphText](const std::string &path) -> std::optional<std::string> {
            return path == "ui/test.fpsgraph" ? std::optional<std::string>(graphText)
                                              : std::nullopt;
        });
        manager.setBindingsFactory([&counters]() {
            script::Bindings bindings;
            bindings.addFunction("Count", {"Count", {script::Type::String}, {}},
                                 [&counters](const std::vector<script::Value> &a) {
                                     const auto what = std::get<std::string>(a.at(0));
                                     if (what == "click")
                                         ++counters.clicks;
                                     else if (what == "hover")
                                         ++counters.hovers;
                                     else if (what == "unhover")
                                         ++counters.unhovers;
                                     else if (what == "construct")
                                         counters.clicks += 100;
                                     else if (what == "destruct")
                                         counters.clicks += 1000;
                                     return std::vector<script::Value>{};
                                 });
            bindings.addFunction("RecordFloat",
                                 {"RecordFloat", {script::Type::String, script::Type::Float}, {}},
                                 [&counters](const std::vector<script::Value> &a) {
                                     const auto what = std::get<std::string>(a.at(0));
                                     if (what == "slider")
                                         counters.slider = script::toDouble(a.at(1));
                                     else
                                         counters.checks = script::toBool(a.at(1)) ? 1 : 0;
                                     return std::vector<script::Value>{};
                                 });
            bindings.addFunction(
                "RecordSelect", {"RecordSelect", {script::Type::Integer, script::Type::String}, {}},
                [&counters](const std::vector<script::Value> &a) {
                    counters.selected = static_cast<int>(script::toInteger(a.at(0)));
                    counters.selectedText = script::toString(a.at(1));
                    return std::vector<script::Value>{};
                });
            return bindings;
        });
    };
    UiManager ui;
    install(ui);
    UiAsset asset;
    asset.graph = "ui/test.fpsgraph";
    asset.designSize = {1000, 500};
    auto go = canvasChild(WidgetType::Button, "Go", {0, 0, 0, 0}, {100, 100, 200, 50});
    auto volume = canvasChild(WidgetType::Slider, "Volume", {0, 0, 0, 0}, {100, 200, 300, 40});
    volume.desiredSize = {300, 40};
    volume.minValue = 0;
    volume.maxValue = 100;
    volume.value = 20;
    volume.stepSize = 5;
    auto mute = canvasChild(WidgetType::CheckBox, "Mute", {0, 0, 0, 0}, {100, 280, 200, 30});
    auto quality = canvasChild(WidgetType::ComboBox, "Quality", {0, 0, 0, 0}, {100, 340, 200, 40});
    quality.options = {"Low", "Medium", "High"};
    quality.selectedIndex = 0;
    auto label = canvasChild(WidgetType::Text, "Label", {0, 0, 0, 0}, {500, 100, 200, 30});
    label.text = "HP {Player.Health} / {Game.Name} {LastValue}";
    auto bar = canvasChild(WidgetType::ProgressBar, "Bar", {0, 0, 0, 0}, {500, 140, 200, 16});
    bar.bindings = {"percent=Player.Ratio"};
    auto secret = canvasChild(WidgetType::Border, "Secret", {0, 0, 0, 0}, {500, 200, 100, 100});
    secret.bindings = {"visibility=Player.Alive"};
    asset.root.children = {go, volume, mute, quality, label, bar, secret};

    const auto handle = ui.create(asset, "ui/test.fpsui");
    require(ui.diagnostics().empty(),
            "the test widget graph compiles: " +
                (ui.diagnostics().empty() ? std::string() : ui.diagnostics()[0]));
    require(counters.clicks == 100, "Construct fires when the widget is created");
    require(ui.addToViewport(handle, 3) && ui.inViewport(handle), "add to viewport");

    UiInputFrame idle;
    ui.setGlobal("Player.Health", std::int64_t{80});
    ui.setGlobal("Game.Name", std::string("Arena"));
    ui.setGlobal("Player.Ratio", 0.25);
    ui.setGlobal("Player.Alive", false);
    ui.update(.016, {1000, 500}, idle);
    require(ui.text(handle, "Label") == "HP 80 / Arena 0",
            "{Variable} interpolation uses globals and graph variables");
    require(near(*ui.value(handle, "Bar"), .25f), "percent binding drives the progress bar");
    require(ui.visibility(handle, "Secret") == Visibility::Collapsed,
            "visibility binding collapses");
    ui.setGlobal("Player.Alive", true);
    ui.update(.016, {1000, 500}, idle);
    require(ui.visibility(handle, "Secret") == Visibility::Visible,
            "visibility binding shows again");

    // Hover, press, click on the button; the layout is 1:1 at the design resolution.
    UiInputFrame pointer;
    pointer.pointerValid = true;
    pointer.pointerX = 150;
    pointer.pointerY = 120;
    ui.update(.016, {1000, 500}, pointer);
    require(counters.hovers == 1, "OnHovered fires on entering a button");
    pointer.pointerDown = true;
    ui.update(.016, {1000, 500}, pointer);
    require(counters.clicks == 100, "press alone does not click");
    pointer.pointerDown = false;
    ui.update(.016, {1000, 500}, pointer);
    require(counters.clicks == 101, "release over the button fires OnClicked");
    pointer.pointerX = 700;
    pointer.pointerY = 450;
    ui.update(.016, {1000, 500}, pointer);
    require(counters.unhovers == 1, "OnUnhovered fires on leaving");
    // Press on the button, drag away, release: no click.
    pointer.pointerX = 150;
    pointer.pointerY = 120;
    ui.update(.016, {1000, 500}, pointer);
    pointer.pointerDown = true;
    ui.update(.016, {1000, 500}, pointer);
    pointer.pointerX = 700;
    pointer.pointerY = 450;
    ui.update(.016, {1000, 500}, pointer);
    pointer.pointerDown = false;
    ui.update(.016, {1000, 500}, pointer);
    require(counters.clicks == 101, "releasing away from the button cancels the click");

    // DPI: the same widget at half resolution scales positions.
    const auto rect = ui.widgetRect(handle, "Go");
    ui.update(.016, {500, 250}, idle);
    const auto half = ui.widgetRect(handle, "Go");
    require(rect && half && near(half->x, rect->x * .5f) && near(half->w, rect->w * .5f),
            "widgets scale with the viewport");
    ui.update(.016, {1000, 500}, idle);

    // Slider drag with steps.
    pointer = {};
    pointer.pointerValid = true;
    pointer.pointerX = 100 + sliderHandleRadius + (300 - 2 * sliderHandleRadius) * .5f;
    pointer.pointerY = 220;
    pointer.pointerDown = true;
    ui.update(.016, {1000, 500}, pointer);
    require(near(*ui.value(handle, "Volume"), 50), "slider value follows the pointer in steps");
    pointer.pointerDown = false;
    ui.update(.016, {1000, 500}, pointer);

    // Check box toggles on click and routes the event.
    pointer.pointerX = 120;
    pointer.pointerY = 295;
    pointer.pointerDown = true;
    ui.update(.016, {1000, 500}, pointer);
    pointer.pointerDown = false;
    ui.update(.016, {1000, 500}, pointer);
    require(*ui.checked(handle, "Mute") && counters.checks == 1,
            "check box toggles and fires the event");

    // Combo box: click opens, click an option selects, event carries index and text.
    pointer.pointerX = 150;
    pointer.pointerY = 360;
    pointer.pointerDown = true;
    ui.update(.016, {1000, 500}, pointer);
    pointer.pointerDown = false;
    ui.update(.016, {1000, 500}, pointer);
    // The popup would leave the 500 px viewport below the combo, so it opens above it.
    const float itemHeight = comboItemHeight(makeWidget(WidgetType::ComboBox, "x"));
    const float popupHeight = 3 * itemHeight + 2 * comboPopupPadding;
    pointer.pointerY = 340 - 4 - popupHeight + comboPopupPadding + itemHeight * 2.5f;
    pointer.pointerDown = true;
    ui.update(.016, {1000, 500}, pointer);
    pointer.pointerDown = false;
    ui.update(.016, {1000, 500}, pointer);
    require(*ui.selectedIndex(handle, "Quality") == 2 && counters.selected == 2 &&
                counters.selectedText == "High",
            "choosing a popup row selects it and routes index and text");
    require(near(static_cast<float>(counters.slider), 50), "the slider event carried its value");
    require(ui.text(handle, "Label") == "HP 80 / Arena 50",
            "a graph variable set from an event shows in bound text");

    // Keyboard / gamepad navigation.
    UiManager nav;
    install(nav);
    counters.clicks = 0;
    const auto navHandle = nav.create(asset, "ui/test.fpsui");
    nav.addToViewport(navHandle);
    nav.setInputMode(InputMode::UiOnly);
    nav.update(.016, {1000, 500}, idle);
    require(nav.capturesNavigation() && nav.blocksGameInput(),
            "UI only mode captures navigation and input");
    UiInputFrame key;
    key.down = true;
    nav.update(.016, {1000, 500}, key);
    require(nav.focusedWidget() == "Go", "the first navigation press focuses the first widget");
    nav.update(.016, {1000, 500}, key);
    require(nav.focusedWidget() == "Volume", "down moves focus to the next widget");
    UiInputFrame right;
    right.right = true;
    nav.update(.016, {1000, 500}, right);
    require(*nav.value(navHandle, "Volume") == 25, "right nudges the focused slider by its step");
    nav.update(.016, {1000, 500}, key);
    UiInputFrame accept;
    accept.accept = true;
    nav.update(.016, {1000, 500}, accept);
    require(*nav.checked(navHandle, "Mute"), "accept toggles the focused check box");
    nav.update(.016, {1000, 500}, key);
    nav.update(.016, {1000, 500}, accept); // open popup
    nav.update(.016, {1000, 500}, key);
    nav.update(.016, {1000, 500}, accept); // choose Medium
    require(*nav.selectedIndex(navHandle, "Quality") == 1, "popup navigation selects with accept");
    UiInputFrame up;
    up.up = true;
    nav.update(.016, {1000, 500}, up);
    nav.update(.016, {1000, 500}, up);
    require(nav.focusedWidget() != "Quality", "up leaves the combo box");
    nav.setInputMode(InputMode::GameOnly);
    require(!nav.capturesNavigation() && !nav.blocksGameInput(),
            "game only mode leaves input to the game");
    nav.setInputMode(InputMode::GameAndUi);
    UiInputFrame over;
    over.pointerValid = true;
    over.pointerX = 150;
    over.pointerY = 120;
    nav.update(.016, {1000, 500}, over);
    require(nav.pointerOverUi() && nav.blocksGameInput(),
            "game-and-UI blocks the game over a button");
    over.pointerX = 900;
    over.pointerY = 450;
    nav.update(.016, {1000, 500}, over);
    require(!nav.pointerOverUi() && !nav.blocksGameInput(), "game-and-UI passes input elsewhere");

    // Removing from the viewport fires Destruct and stops drawing/ticking.
    counters.clicks = 0;
    require(ui.removeFromParent(handle) && !ui.inViewport(handle), "remove from parent");
    require(counters.clicks == 1000, "Destruct fires when removed");
    UiDrawList list;
    ui.draw(list);
    require(list.vertices.empty(), "a widget outside the viewport draws nothing");
    ui.addToViewport(handle);
    ui.draw(list);
    require(!list.vertices.empty() && list.indices.size() % 3 == 0,
            "a viewport widget produces triangles");
    ui.destroy(handle);
    ui.update(.016, {1000, 500}, idle);
    require(!ui.exists(handle), "destroyed widgets are released after the frame");

    // Z-order between widgets.
    UiManager stack;
    UiAsset plain;
    const auto first = stack.create(plain, "a");
    const auto second = stack.create(plain, "b");
    stack.addToViewport(first, 10);
    stack.addToViewport(second, 1);
    require(stack.viewportHandles() == std::vector<std::string>{second, first},
            "viewport widgets draw back to front by Z-Order");
}

// Render transforms (ADR 0063): translation, scale about a pivot, rotation, shear, nesting,
// degenerate scale, and the v1 -> v2 migration.
void renderTransformTests() {
    const auto services = fakeServices();
    // v1 documents migrate to v2 with identity transforms.
    const auto legacy = parseUi("fps-ui 1\nwidget CanvasPanel\nname \"Root\"\nendwidget\n");
    require(legacy.root.renderScale == Float2{1, 1} && legacy.root.renderAngle == 0 &&
                legacy.root.renderTranslation == Float2{0, 0},
            "v1 assets load with identity render transforms");
    const auto parsed = parseUi("fps-ui 2\nwidget CanvasPanel\nname \"Root\"\n"
                                "widget Button\nname \"B\"\nrender-angle 45\n"
                                "render-scale 2 3\nrender-pivot 0 1\nendwidget\nendwidget\n");
    require(near(parsed.root.children.front().renderAngle, 45) &&
                parsed.root.children.front().renderScale == Float2{2, 3} &&
                parsed.root.children.front().renderPivot == Float2{0, 1},
            "render transform fields parse");

    // Translation moves hit testing with the drawn shape and leaves the layout alone.
    auto root = makeWidget(WidgetType::CanvasPanel, "Root");
    auto moved = canvasChild(WidgetType::Button, "Moved", {0, 0, 0, 0}, {100, 100, 200, 60});
    moved.renderTranslation = {50, 0};
    root.children.push_back(moved);
    auto tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(tree.nodes[1].rect == Rect{100, 100, 200, 60}, "transform does not change layout");
    require(hitTest(tree, 160, 130) == 1 && hitTest(tree, 110, 130) == -1,
            "translated button hit at its drawn position only");

    // Scale 2 about the centre pivot: the 200x60 box grows to 400x120 around (200, 130).
    root.children.front().renderTranslation = {0, 0};
    root.children.front().renderScale = {2, 2};
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(hitTest(tree, 10, 130) == 1 && hitTest(tree, 410, 130) == -1 &&
                hitTest(tree, 200, 75) == 1 && hitTest(tree, 200, 195) == -1,
            "scale grows about the pivot");

    // Rotation 90 degrees clockwise about the top-left corner: the 100x20 box at the origin
    // ends up at x in [-20, 0], y in [0, 100].
    root.children.front() = makeWidget(WidgetType::Button, "Turned");
    root.children.front().offsets = {0, 0, 100, 20};
    root.children.front().anchors = {0, 0, 0, 0};
    root.children.front().renderPivot = {0, 0};
    root.children.front().renderAngle = 90;
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(hitTest(tree, -5, 50) == 1 && hitTest(tree, 50, 10) == -1,
            "rotation turns the hit shape about the pivot");

    // Shear: x' = x + 1 * y, so a point at y = 25 moves 25 to the right.
    root.children.front() = makeWidget(WidgetType::Button, "Sheared");
    root.children.front().offsets = {0, 0, 100, 30};
    root.children.front().anchors = {0, 0, 0, 0};
    root.children.front().renderPivot = {0, 0};
    root.children.front().renderShear = {1, 0};
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(hitTest(tree, 115, 25) == 1 && hitTest(tree, 5, 25) == -1,
            "shear slants the hit shape");

    // Nesting: a child inside a translated parent follows the parent's transform.
    auto outer = makeWidget(WidgetType::Border, "Outer");
    outer.anchors = {0, 0, 0, 0};
    outer.offsets = {0, 0, 300, 300};
    outer.renderTranslation = {100, 0};
    outer.children.push_back(
        canvasChild(WidgetType::Button, "Inner", {0, 0, 0, 0}, {0, 0, 50, 50}));
    auto nested = makeWidget(WidgetType::CanvasPanel, "Nested");
    nested.children.push_back(outer);
    tree = buildTree(nested);
    computeLayout(tree, {1000, 800}, services);
    require(hitTest(tree, 120, 10) == tree.find("Inner") && hitTest(tree, 10, 10) == -1,
            "children inherit the parent's render transform");

    // A zero scale collapses the widget: it has no inverse and nothing in it is hit.
    root.children.front() = makeWidget(WidgetType::Button, "Flat");
    root.children.front().offsets = {0, 0, 100, 30};
    root.children.front().anchors = {0, 0, 0, 0};
    root.children.front().renderScale = {0, 1};
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(!tree.nodes[1].worldInvertible && hitTest(tree, 1, 1) == -1,
            "a zero scale is not hittable");

    // Transform algebra: a transform composed with its inverse is the identity.
    const RenderTransform t{2, 1, 0.5f, 3, 7, -4};
    const auto back = (t * *t.inverse()).apply({3, 9});
    require(near(back.x, 3, 1e-4f) && near(back.y, 9, 1e-4f), "inverse undoes the transform");
}

// Clipping (ADR 0063): a clipping widget hides its children outside its rectangle for hit
// testing, and the polygon clipper keeps interpolated attributes and exact area.
void clippingTests() {
    const auto services = fakeServices();
    auto root = makeWidget(WidgetType::CanvasPanel, "Root");
    auto clipper = canvasChild(WidgetType::CanvasPanel, "Clipper", {0, 0, 0, 0}, {0, 0, 100, 100});
    clipper.clipToBounds = true;
    clipper.children.push_back(
        canvasChild(WidgetType::Button, "Outside", {0, 0, 0, 0}, {150, 10, 50, 20}));
    clipper.children.push_back(
        canvasChild(WidgetType::Button, "Inside", {0, 0, 0, 0}, {10, 10, 50, 20}));
    root.children.push_back(clipper);
    auto tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(hitTest(tree, 160, 15) == -1 && hitTest(tree, 20, 15) == tree.find("Inside"),
            "a clipping widget hides children outside its rectangle");
    root.children.front().clipToBounds = false;
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(hitTest(tree, 160, 15) == tree.find("Outside"),
            "without clipping the child is hit where it is drawn");

    // Polygon clipping: a triangle larger than the rectangle is cut to the square, UVs follow.
    UiVertex a{0, 0, 0, 0, 1, 1, 1, 1}, b{100, 0, 1, 0, 1, 1, 1, 1}, c{0, 100, 0, 1, 1, 1, 1, 1};
    const auto clipped = clipPolygonToRect({a, b, c}, Rect{0, 0, 50, 50});
    require(clipped.size() >= 3, "a triangle crossing the rectangle keeps geometry");
    double area = 0;
    bool inside = true, uvMatches = true;
    for (std::size_t i = 0; i < clipped.size(); ++i) {
        const auto &p = clipped[i];
        const auto &q = clipped[(i + 1) % clipped.size()];
        area += static_cast<double>(p.x) * q.y - static_cast<double>(q.x) * p.y;
        inside = inside && p.x >= -1e-4f && p.x <= 50 + 1e-4f && p.y >= -1e-4f && p.y <= 50 + 1e-4f;
        uvMatches =
            uvMatches && std::abs(p.u - p.x / 100) < 1e-4f && std::abs(p.v - p.y / 100) < 1e-4f;
    }
    require(inside, "clipped vertices stay inside the rectangle");
    require(std::abs(std::abs(area) / 2 - 2500) < 1e-2, "the clipped square keeps its area");
    require(uvMatches, "UVs interpolate along the clipped edges");
    require(clipPolygonToRect({a, b, c}, Rect{200, 200, 50, 50}).empty(),
            "a triangle outside the rectangle is removed");
}

// Scroll Box (ADR 0063): content stacks along the scroll axis at its offset, the offset clamps to
// the content, children outside the box cannot be hit, and the asset round-trips.
void scrollBoxTests() {
    const auto services = fakeServices();
    const auto makeList = [](bool vertical) {
        auto root = makeWidget(WidgetType::CanvasPanel, "Root");
        auto box = canvasChild(WidgetType::ScrollBox, "List", {0, 0, 0, 0}, {0, 0, 200, 100});
        box.scrollVertical = vertical;
        for (int i = 0; i < 5; ++i) {
            auto item = makeWidget(WidgetType::Image, "Item" + std::to_string(i));
            item.desiredSize = {50, 40};
            box.children.push_back(item);
        }
        root.children.push_back(box);
        return root;
    };

    auto root = makeList(true);
    auto tree = buildTree(root);
    const int list = tree.find("List");
    const int first = tree.find("Item0"), third = tree.find("Item2");
    computeLayout(tree, {1000, 800}, services);
    require(tree.nodes[list].scrollExtent == 200, "content length is the sum of the children");
    require(near(tree.nodes[first].rect.y, 0) && near(tree.nodes[third].rect.y, 80),
            "children stack along the axis at offset 0");
    require(near(tree.nodes[first].rect.w, 200), "children fill the box across");

    tree.nodes[list].scrollOffset = 30;
    computeLayout(tree, {1000, 800}, services);
    require(near(tree.nodes[first].rect.y, -30) && near(tree.nodes[list].scrollOffset, 30),
            "offset moves the content");
    require(hitTest(tree, 10, 5) == first, "the visible part of a scrolled child is hit");
    require(hitTest(tree, 10, -5) == -1, "scrolled-out content is not hit");

    tree.nodes[list].scrollOffset = 500;
    computeLayout(tree, {1000, 800}, services);
    require(near(tree.nodes[list].scrollOffset, 100) && near(tree.nodes[first].rect.y, -100),
            "offset clamps to the content end");
    tree.nodes[list].scrollOffset = -40;
    computeLayout(tree, {1000, 800}, services);
    require(near(tree.nodes[list].scrollOffset, 0), "offset clamps at the top");

    auto horizontal = makeList(false);
    auto htree = buildTree(horizontal);
    htree.nodes[htree.find("List")].scrollOffset = 30;
    computeLayout(htree, {1000, 800}, services);
    require(near(htree.nodes[htree.find("Item0")].rect.x, -30) &&
                near(htree.nodes[htree.find("Item0")].rect.h, 100),
            "a horizontal box scrolls along x");

    // A scroll box always clips its content, so children outside it are not hit.
    require(tree.nodes[list].props.clipToBounds, "a scroll box clips its children");

    // Asset round-trip with the authored fields.
    const auto parsed = parseUi("fps-ui 3\nwidget ScrollBox\nname \"List\"\nvertical 0\n"
                                "scroll-step 30\nendwidget\n");
    require(parsed.root.type == WidgetType::ScrollBox && !parsed.root.scrollVertical &&
                near(parsed.root.scrollStep, 30),
            "scroll box fields parse");
}

// Uniform Grid and Grid panels (ADR 0063): equal cells with row/column slots; auto-sized tracks
// with column and row spans.
void gridTests() {
    const auto services = fakeServices();
    const auto cell = [](const char *name, int row, int column, float w, float h) {
        auto item = makeWidget(WidgetType::Image, name);
        item.gridRow = row;
        item.gridColumn = column;
        item.desiredSize = {w, h};
        return item;
    };

    auto uniform = canvasChild(WidgetType::UniformGrid, "Uniform", {0, 0, 0, 0}, {0, 0, 200, 100});
    uniform.gridColumns = 2;
    uniform.children.push_back(cell("A", 0, 0, 10, 10));
    uniform.children.push_back(cell("B", 0, 1, 10, 10));
    uniform.children.push_back(cell("C", 1, 0, 10, 10));
    auto root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children.push_back(uniform);
    auto tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    const auto rectOf = [&](const char *name) {
        return tree.nodes[static_cast<std::size_t>(tree.find(name))].rect;
    };
    require(rectOf("A") == Rect{0, 0, 100, 50} && rectOf("B") == Rect{100, 0, 100, 50} &&
                rectOf("C") == Rect{0, 50, 100, 50},
            "uniform grid gives every cell the same size, placed by row and column");

    auto grid = canvasChild(WidgetType::Grid, "Table", {0, 0, 0, 0}, {0, 0, 400, 300});
    grid.children.push_back(cell("G1", 0, 0, 50, 20));
    grid.children.push_back(cell("G2", 0, 1, 80, 30));
    auto spanning = cell("G3", 1, 0, 200, 10);
    spanning.gridColumnSpan = 2;
    grid.children.push_back(spanning);
    root.children.front() = grid;
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(rectOf("G1") == Rect{0, 0, 50, 30} && rectOf("G2") == Rect{50, 0, 150, 30},
            "grid tracks take the largest cell; a spanning child grows the last track");
    require(rectOf("G3") == Rect{0, 30, 200, 10}, "a spanning child covers its columns");

    // Asset round-trip with grid slot fields.
    const auto parsed =
        parseUi("fps-ui 3\nwidget UniformGrid\nname \"Grid\"\ncolumns 3\nwidget Image\nname \"I\"\n"
                "row 1\ncolumn 2\nendwidget\nendwidget\n");
    require(parsed.root.gridColumns == 3 && parsed.root.children.front().gridRow == 1 &&
                parsed.root.children.front().gridColumn == 2,
            "grid fields parse");
}

// Wrap Box, Widget Switcher, Named Slot and Throbber (ADR 0063, item 1).
void wrapSwitcherTests() {
    const auto services = fakeServices();
    const auto image = [](const char *name, float w, float h) {
        auto item = makeWidget(WidgetType::Image, name);
        item.desiredSize = {w, h};
        return item;
    };

    // Wrap Box: 100-wide items with a 10 gap wrap onto a second row with a 5 row gap.
    auto wrap = canvasChild(WidgetType::WrapBox, "Wrap", {0, 0, 0, 0}, {0, 0, 250, 200});
    wrap.horizontalSpacing = 10;
    wrap.verticalSpacing = 5;
    wrap.children.push_back(image("W1", 100, 20));
    wrap.children.push_back(image("W2", 100, 20));
    wrap.children.push_back(image("W3", 100, 20));
    auto root = makeWidget(WidgetType::CanvasPanel, "Root");
    root.children.push_back(wrap);
    auto tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    const auto rectOf = [&](const char *name) {
        return tree.nodes[static_cast<std::size_t>(tree.find(name))].rect;
    };
    require(rectOf("W1") == Rect{0, 0, 100, 20} && rectOf("W2") == Rect{110, 0, 100, 20},
            "wrap box places children left to right with spacing");
    require(rectOf("W3") == Rect{0, 25, 100, 20}, "wrap box wraps to the next row");

    // Widget Switcher: only the active child is shown and laid out.
    auto switcher =
        canvasChild(WidgetType::WidgetSwitcher, "Switch", {0, 0, 0, 0}, {0, 0, 300, 100});
    switcher.selectedIndex = 1;
    switcher.children.push_back(image("Page0", 10, 10));
    switcher.children.push_back(image("Page1", 10, 10));
    root.children.front() = switcher;
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(!tree.nodes[static_cast<std::size_t>(tree.find("Page0"))].shown &&
                tree.nodes[static_cast<std::size_t>(tree.find("Page1"))].shown,
            "a switcher shows only its active child");
    require(rectOf("Page1") == Rect{0, 0, 300, 100}, "the active child fills the switcher");
    require(hitTest(tree, 10, 10) == tree.find("Page1"), "only the active child is hit");

    // Named Slot: one child inset by its padding.
    auto slot = canvasChild(WidgetType::NamedSlot, "Slot", {0, 0, 0, 0}, {0, 0, 200, 100});
    slot.padding = {10, 5, 10, 5};
    slot.children.push_back(image("Inner", 20, 20));
    root.children.front() = slot;
    tree = buildTree(root);
    computeLayout(tree, {1000, 800}, services);
    require(rectOf("Inner").x == 10 && rectOf("Inner").y == 5,
            "a named slot insets its child by padding");

    // Throbber: fixed desired size; the asset round-trips with its style fields.
    const auto parsed =
        parseUi("fps-ui 3\nwidget Throbber\nname \"Spin\"\npieces 12\nspeed 2\nendwidget\n");
    const auto hinted =
        parseUi("fps-ui 3\nwidget EditableText\nname \"F\"\nhint-text \"Name\"\nendwidget\n");
    require(hinted.root.hintText == "Name", "hint text parses");
    require(parsed.root.type == WidgetType::Throbber && parsed.root.throbberPieces == 12 &&
                near(parsed.root.throbberSpeed, 2),
            "throbber fields parse");
    const auto wrapText = parseUi("fps-ui 3\nwidget WrapBox\nname \"W\"\nhorizontal-spacing 4\n"
                                  "widget Image\nname \"I\"\nendwidget\nendwidget\n");
    require(near(wrapText.root.horizontalSpacing, 4), "wrap box spacing parses");
}

// Text editing model (ADR 0063): UTF-8 aware caret and selection, sanitised input, length limit.
void textEditTests() {
    TextEdit edit;
    edit.insert("ab");
    require(edit.text == "ab" && edit.caret == 2 && !edit.hasSelection(),
            "typing appends at the caret");
    edit.insert("\n\x01z");
    require(edit.text == "abz", "control characters are dropped from input");
    edit.backspace();
    require(edit.text == "ab", "backspace removes the previous character");

    // Multi-byte: a 2-byte, 3-byte and 4-byte character each move and delete as one unit.
    TextEdit wide;
    wide.insert("\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"); // e-acute, euro sign, grinning face
    require(codePointCount(wide.text) == 3 && wide.caret == wide.text.size(), "three code points");
    wide.moveLeft();
    require(wide.caret == 5, "left steps over a 4-byte character");
    wide.backspace();
    require(wide.text == "é😀", "backspace removes a whole 3-byte character");
    wide.home();
    wide.deleteForward();
    require(wide.text == "😀", "delete forward removes a whole 2-byte character");

    // Selection: extend, replace, cut, select all.
    TextEdit sel;
    sel.insert("hello world");
    sel.home();
    sel.moveRight(true);
    sel.moveRight(true);
    sel.moveRight(true);
    require(sel.hasSelection() && sel.selectedText() == "hel", "shift+right extends the selection");
    sel.insert("J");
    require(sel.text == "Jlo world" && sel.caret == 1 && !sel.hasSelection(),
            "typing replaces the selection");
    sel.selectAll();
    require(sel.cut() == "Jlo world" && sel.text.empty(), "cut removes and returns the selection");

    // Moving out of a selection collapses it at the correct end.
    TextEdit collapse;
    collapse.insert("abcdef");
    collapse.home();
    collapse.moveRight(true);
    collapse.moveRight(true);
    collapse.moveRight(); // collapses to the right end
    require(!collapse.hasSelection() && collapse.caret == 2,
            "right arrow collapses to the right end");

    // Length limit counts code points, not bytes, and cuts at a boundary.
    TextEdit limited;
    limited.insert("\xC3\xA9\xC3\xA9", 3);
    require(codePointCount(limited.text) == 2, "limit counts code points");
    limited.insert("ab", 3);
    require(limited.text == "\xC3\xA9\xC3\xA9" + std::string("a"), "input is cut at the limit");

    // Malformed input is dropped; validity check agrees.
    require(!validUtf8("\xC3") && !validUtf8("\xED\xA0\x80") && validUtf8("\xE2\x82\xAC"),
            "truncated sequences and surrogates are invalid, valid text is accepted");
    require(sanitizeTextInput("a\xFF"
                              "b") == "ab",
            "a stray byte is skipped");

    // normalize repairs a caret that landed inside a character after an external edit.
    TextEdit repair;
    repair.text = "\xC3\xA9";
    repair.caret = repair.anchor = 1;
    repair.normalize();
    require(repair.caret == 0, "normalize moves the caret to a code point boundary");
}

// Editable Text at runtime (ADR 0063): typing goes to the focused field, the caret keys edit
// rather than move focus, the length limit holds, clipboard round-trips, and the text is readable.
void editableTextRuntimeTests() {
    const auto asset = parseUi("fps-ui 3\nwidget CanvasPanel\nname \"Root\"\n"
                               "widget EditableTextBox\nname \"Field\"\ntext \"ab\"\n"
                               "max-length 4\nendwidget\nendwidget\n");
    UiManager ui;
    std::string clip;
    ui.setClipboard([&] { return clip; }, [&](const std::string &value) { clip = value; });
    const auto handle = ui.create(asset, "ui/edit.fpsui");
    ui.addToViewport(handle);
    ui.setInputMode(InputMode::UiOnly);
    UiInputFrame idle;
    ui.update(.016, {1000, 500}, idle);
    UiInputFrame focus;
    focus.down = true;
    ui.update(.016, {1000, 500}, focus);
    require(ui.focusedWidget() == "Field", "the text field takes focus");

    UiInputFrame typed;
    typed.typed = "c";
    ui.update(.016, {1000, 500}, typed);
    require(*ui.text(handle, "Field") == "abc", "typed text appends at the caret: got [" +
                                                    *ui.text(handle, "Field") + "] focus " +
                                                    ui.focusedWidget());

    UiInputFrame left;
    left.left = true;
    ui.update(.016, {1000, 500}, left);
    require(ui.focusedWidget() == "Field", "left moves the caret, not the focus");
    UiInputFrame back;
    back.backspace = true;
    ui.update(.016, {1000, 500}, back);
    require(*ui.text(handle, "Field") == "ac", "backspace removes the character before the caret");

    UiInputFrame more;
    more.typed = "xyz";
    ui.update(.016, {1000, 500}, more);
    require(*ui.text(handle, "Field") == "axyc", "the length limit cuts input");

    UiInputFrame all;
    all.selectAll = true;
    all.copy = true;
    ui.update(.016, {1000, 500}, all);
    require(clip == "axyc", "copy writes the selection to the clipboard");
    UiInputFrame cut;
    cut.cut = true;
    ui.update(.016, {1000, 500}, cut);
    require(*ui.text(handle, "Field") == "" && clip == "axyc", "cut removes the selection");
    UiInputFrame paste;
    paste.paste = true;
    ui.update(.016, {1000, 500}, paste);
    require(*ui.text(handle, "Field") == "axyc", "paste inserts the clipboard");

    ui.setText(handle, "Field", "res");
    ui.update(.016, {1000, 500}, idle);
    UiInputFrame more2;
    more2.typed = "!";
    ui.update(.016, {1000, 500}, more2);
    require(*ui.text(handle, "Field") == "res!", "text set from outside is edited at the end");
}

void richTextTests() {
    const auto plain = parseRichText("hello");
    require(plain.ok() && plain.runs.size() == 1 && plain.runs[0].text == "hello" &&
                !plain.runs[0].bold && !plain.runs[0].italic && !plain.runs[0].color,
            "plain text is one unstyled run");

    const auto bold = parseRichText("a<b>b</b>c");
    require(bold.ok() && bold.runs.size() == 3 && bold.runs[1].text == "b" && bold.runs[1].bold &&
                !bold.runs[0].bold && !bold.runs[2].bold,
            "bold applies only inside its tags");

    const auto nested = parseRichText("<b>x<i>y</i></b>");
    require(nested.ok() && nested.runs.size() == 2 && nested.runs[0].bold &&
                !nested.runs[0].italic && nested.runs[1].bold && nested.runs[1].italic,
            "italic nests inside bold");

    const auto red = parseRichText("<color=#ff0000>r</color>");
    require(red.ok() && red.runs.size() == 1 && red.runs[0].color &&
                near((*red.runs[0].color)[0], 1) && near((*red.runs[0].color)[1], 0) &&
                near((*red.runs[0].color)[3], 1),
            "six-digit colour parses");

    const auto shortColor = parseHexColor("#f80");
    require(shortColor && near((*shortColor)[0], 1) && near((*shortColor)[1], 136.0f / 255.0f) &&
                near((*shortColor)[2], 0),
            "three-digit colour expands each digit");
    const auto alpha = parseHexColor("#00000080");
    require(alpha && near((*alpha)[3], 128.0f / 255.0f), "eight-digit colour carries alpha");
    require(!parseHexColor("#12") && !parseHexColor("ff0000") && !parseHexColor("#gg0000"),
            "malformed colours are rejected");

    const auto inner = parseRichText("<color=#ff0000>a<color=#00ff00>b</color>c</color>");
    require(inner.ok() && inner.runs.size() == 3 && near((*inner.runs[1].color)[1], 1) &&
                near((*inner.runs[2].color)[0], 1),
            "the innermost colour wins and the outer one resumes");

    const auto utf8 = parseRichText("\xC3\xA9<b>\xE6\x97\xA5</b>");
    require(utf8.ok() && utf8.runs.size() == 2 && utf8.runs[1].bold &&
                utf8.runs[1].text == "\xE6\x97\xA5" &&
                richTextPlain(utf8.runs) == "\xC3\xA9\xE6\x97\xA5",
            "multi-byte characters stay whole across tags");

    const auto escaped = parseRichText("\\<b>x");
    require(escaped.ok() && escaped.runs.size() == 1 && escaped.runs[0].text == "<b>x" &&
                !escaped.runs[0].bold,
            "a backslash before '<' writes a literal tag");

    const auto open = parseRichText("<b>x");
    require(open.ok() && open.runs.size() == 1 && open.runs[0].bold,
            "a tag still open at the end closes implicitly");

    const auto unknown = parseRichText("a<u>b</u>");
    require(!unknown.ok() && unknown.errorOffset == 1 && unknown.runs.empty() &&
                unknown.error.find("<u>") != std::string::npos,
            "unknown tags are errors with the offset of the tag");
    require(!parseRichText("x</b>").ok(), "a close tag without an open tag is an error");
    require(!parseRichText("<color=#12>x</color>").ok(), "a bad colour is an error");
    require(!parseRichText("a<b").ok(), "an unterminated tag is an error");
    require(richTextVisible("a<u>b") == "a<u>b", "invalid markup shows the raw text");
    require(richTextVisible("<b>a</b>b") == "ab", "valid markup shows the plain text");

    const auto asset = parseUi(
        "fps-ui 3\nwidget RichText\nname \"R\"\ntext \"<b>x</b> <color=#ffcc33>y</color>\"\n"
        "endwidget\n");
    require(asset.root.type == WidgetType::RichText &&
                asset.root.text == "<b>x</b> <color=#ffcc33>y</color>",
            "rich text markup round-trips through .fpsui");
}

void styleTests() {
    const auto style = parseUiStyle("fps-ui-style 1\n"
                                    "name \"Primary\"  # comment after a value\n"
                                    "font-size 16\n"
                                    "padding 14 8 14 8\n"
                                    "corner-radius 6\n"
                                    "border-width 1\n"
                                    "state normal background #2a3140 foreground #ebf0f7\n"
                                    "state hovered background #ff0000\n"
                                    "state pressed image \"textures/press.png\"\n"
                                    "state disabled foreground #6b7280ff\n");
    require(style.name == "Primary" && style.fontSize && near(*style.fontSize, 16) &&
                style.padding && near((*style.padding)[0], 14) && near((*style.padding)[3], 8) &&
                style.cornerRadius && near(*style.cornerRadius, 6) && style.borderWidth,
            "style base fields parse");
    require(style.states[1].background && near((*style.states[1].background)[0], 1),
            "a hex colour with a leading # is not a comment");
    require(style.states[2].image == "textures/press.png" && style.stateWritten[2] &&
                style.stateWritten[1],
            "state image parses and written states are tracked");

    const auto again = parseUiStyle(writeUiStyle(style));
    require(writeUiStyle(again) == writeUiStyle(style) && again.name == "Primary" &&
                again.states[2].image == "textures/press.png",
            "a style round-trips through its canonical text");

    // Resolution: a state reads its own field, then the states before it, then the base field.
    ResolvedStyle fallback;
    fallback.foreground = {.5f, .5f, .5f, 1};
    fallback.borderWidth = 9;
    const auto normal = resolveUiStyle(style, StyleState::Normal, fallback);
    require(near(normal.background[0], 42.0f / 255.0f) && near(normal.padding[0], 14) &&
                near(normal.fontSize, 16) && near(normal.borderWidth, 1),
            "normal resolves its own fields and the base fields");
    const auto pressed = resolveUiStyle(style, StyleState::Pressed, fallback);
    require(near(pressed.background[0], 1) && pressed.image == "textures/press.png",
            "pressed falls back to hovered for background and to its own image");
    require(near(pressed.foreground[0], 235.0f / 255.0f),
            "pressed falls back to normal for a field only normal sets");
    const auto disabled = resolveUiStyle(style, StyleState::Disabled, fallback);
    require(near(disabled.foreground[0], 107.0f / 255.0f) &&
                near(disabled.background[0], 42.0f / 255.0f),
            "disabled reads its own foreground and falls back to normal for background");
    UiStyle empty;
    const auto unset = resolveUiStyle(empty, StyleState::Hovered, fallback);
    require(near(unset.foreground[0], .5f) && near(unset.borderWidth, 9) && unset.image.empty(),
            "unset fields keep the caller's fallback");

    const auto rejects = [](const std::string &text) {
        try {
            parseUiStyle(text);
            return false;
        } catch (const std::runtime_error &) {
            return true;
        }
    };
    require(rejects("fps-ui-style 2\n"), "unknown style version is rejected");
    require(rejects("font-size 16\n"), "a style without the header is rejected");
    require(rejects("fps-ui-style 1\nstate glowing background #fff\n"),
            "unknown states are rejected");
    require(rejects("fps-ui-style 1\nstate hovered background #12\n"), "bad colours are rejected");
    require(rejects("fps-ui-style 1\nfont-size 9999\n"), "out-of-range numbers are rejected");
    require(rejects("fps-ui-style 1\nstate normal image \"/abs/x.png\"\n"),
            "absolute image paths are rejected");
    require(rejects("fps-ui-style 1\nstate normal image \"../x.png\"\n"),
            "image paths leaving the project are rejected");
    require(rejects("fps-ui-style 1\ncolour #fff\n"), "unknown keys are rejected");
}

void animationTests() {
    // Sampling: linear blend, clamped ends, the earlier key's easing, held visibility, tint.
    AnimTrackData fade{
        "Title",
        AnimTrack::Opacity,
        {{0, {0, 0, 0, 0}, AnimEasing::Linear}, {1, {1, 0, 0, 0}, AnimEasing::Linear}}};
    require(near(sampleAnimTrack(fade, .5f)[0], .5f) && near(sampleAnimTrack(fade, 2.f)[0], 1) &&
                near(sampleAnimTrack(fade, -1.f)[0], 0),
            "linear sampling blends and clamps at both ends");
    AnimTrackData eased = fade;
    eased.keys[0].easing = AnimEasing::EaseIn;
    require(near(sampleAnimTrack(eased, .5f)[0], .25f),
            "a segment uses the easing of the key it starts from");
    require(near(applyAnimEasing(AnimEasing::EaseOut, .5f), .75f) &&
                near(applyAnimEasing(AnimEasing::EaseInOut, .25f), .125f),
            "ease-out and ease-in-out curves");
    AnimTrackData visibility{
        "Title",
        AnimTrack::Visibility,
        {{0, {0, 0, 0, 0}, AnimEasing::Linear}, {1, {2, 0, 0, 0}, AnimEasing::Linear}}};
    require(near(sampleAnimTrack(visibility, .5f)[0], 0),
            "visibility is held at the earlier key, never blended");
    AnimTrackData tint{
        "Title",
        AnimTrack::Tint,
        {{0, {0, 0, 0, 1}, AnimEasing::Linear}, {1, {1, 1, 1, 1}, AnimEasing::Linear}}};
    require(near(sampleAnimTrack(tint, .5f)[0], .5f) && near(sampleAnimTrack(tint, .5f)[3], 1),
            "tint blends every channel");

    // Format: parse, round trip, and the errors a bad block reports.
    const std::string header = "fps-ui 4\nwidget CanvasPanel\nname \"Root\"\nwidget Text\n"
                               "name \"Title\"\ntext \"Hi\"\nendwidget\nendwidget\n";
    const auto asset = parseUi(header + "animation \"Fade In\" 1\n"
                                        "key \"Title\" opacity 0 0 linear\n"
                                        "key \"Title\" opacity 1 1 ease-out\n"
                                        "key \"Title\" tint 0 1 1 1 1 linear\n"
                                        "endanimation\n");
    require(asset.animations.size() == 1 && asset.animations[0].name == "Fade In" &&
                near(asset.animations[0].duration, 1) && asset.animations[0].tracks.size() == 2 &&
                asset.animations[0].tracks[0].keys.size() == 2,
            "animations parse with their tracks and keys");
    require(parseUi(serializeUi(asset)).animations == asset.animations,
            "animations round-trip through the .fpsui text");
    require(throwsContaining([&] { parseUi(header + "key \"Title\" opacity 0 0 linear\n"); },
                             "key outside an animation"),
            "a key outside an animation is rejected");
    require(throwsContaining(
                [&] {
                    parseUi(header +
                            "animation \"A\" 1\nkey \"Title\" spin 0 0 linear\nendanimation\n");
                },
                "unknown animation track"),
            "an unknown track is rejected");
    require(throwsContaining(
                [&] {
                    parseUi(header +
                            "animation \"A\" 1\nkey \"Title\" tint 0 1 linear\nendanimation\n");
                },
                "key needs 4 value(s)"),
            "a tint key needs four values");
    require(throwsContaining(
                [&] {
                    parseUi(header + "animation \"A\" 1\nkey \"Ghost\" opacity 0 0 linear\n"
                                     "endanimation\n");
                },
                "not in the widget tree"),
            "a track on a missing widget is rejected");
    require(throwsContaining(
                [&] {
                    parseUi(header + "animation \"A\" 1\nkey \"Title\" opacity 0.5 0 linear\n"
                                     "key \"Title\" opacity 0.2 1 linear\nendanimation\n");
                },
                "increasing time order"),
            "keys must be in increasing time order");
    require(throwsContaining(
                [&] {
                    parseUi(header + "animation \"A\" 1\nkey \"Title\" opacity 2 0 linear\n"
                                     "endanimation\n");
                },
                "outside its duration"),
            "keys must fall inside the duration");
    require(throwsContaining(
                [&] {
                    parseUi(header + "animation \"A\" 1\nkey \"Title\" visibility 0 7 linear\n"
                                     "endanimation\n");
                },
                "visibility key"),
            "a visibility key must name a visibility");
    require(throwsContaining(
                [&] { parseUi(header + "animation \"A\" 1\nkey \"Title\" opacity 0 0 linear\n"); },
                "missing endanimation"),
            "an animation must be closed");

    // Keyframe editing: setting replaces a key at the same time, moving keeps order and refuses
    // collisions, removing drops one key.
    AnimTrackData editable{"Title", AnimTrack::Opacity, {}};
    setAnimKey(editable, {1, {1, 0, 0, 0}, AnimEasing::Linear});
    setAnimKey(editable, {0, {0, 0, 0, 0}, AnimEasing::EaseOut});
    setAnimKey(editable, {1, {.5f, 0, 0, 0}, AnimEasing::Linear});
    require(editable.keys.size() == 2 && near(editable.keys[1].value[0], .5f) &&
                editable.keys[0].time == 0,
            "setting a key keeps the keys sorted and replaces the one at the same time");
    const auto moved = moveAnimKey(editable, 0, 2);
    require(moved && *moved == 1 && near(editable.keys[1].time, 2),
            "moving a key re-sorts it and reports its new index");
    require(!moveAnimKey(editable, 0, 2) && !moveAnimKey(editable, 9, 1) &&
                near(editable.keys[1].time, 2),
            "moving onto another key or a missing index changes nothing");
    removeAnimKey(editable, 0);
    require(editable.keys.size() == 1 && near(editable.keys[0].time, 2),
            "removing a key drops only that key");

    // Runtime: play, finish with an event, reverse, stop, seek.
    UiManager ui;
    const auto handle = ui.create(asset, "ui/fade.fpsui");
    require(ui.addToViewport(handle), "the animated widget reaches the viewport");
    UiInputFrame idle;
    const auto opacity = [&] { return ui.widgetProps(handle, "Title")->renderOpacity; };
    require(!ui.playAnimation(handle, "Missing") && !ui.playAnimation("no-such-handle", "Fade In"),
            "an unknown animation or handle is refused");
    require(ui.playAnimation(handle, "Fade In") && ui.animationPlaying(handle, "Fade In"),
            "play starts the animation");
    ui.update(.5, {1000, 500}, idle);
    require(near(opacity(), .5f), "a playing animation writes its sampled value");
    ui.clearEvents();
    ui.update(.6, {1000, 500}, idle);
    require(!ui.animationPlaying(handle, "Fade In") && near(opacity(), 1),
            "an animation stops at its end with the final value");
    require(std::any_of(
                ui.events().begin(), ui.events().end(),
                [](const UiEventRecord &record) { return record.event == "AnimationFinished"; }),
            "finishing fires AnimationFinished");
    require(ui.playAnimation(handle, "Fade In", true) && near(opacity(), 1),
            "reverse starts from the end");
    ui.update(.25, {1000, 500}, idle);
    require(near(opacity(), .75f), "reverse runs backward");
    ui.update(1, {1000, 500}, idle);
    require(!ui.animationPlaying(handle, "Fade In") && near(opacity(), 0),
            "reverse finishes at the start");
    ui.playAnimation(handle, "Fade In");
    ui.update(.3, {1000, 500}, idle);
    ui.stopAnimation(handle, "Fade In");
    ui.update(.5, {1000, 500}, idle);
    require(!ui.animationPlaying(handle, "Fade In") && near(opacity(), .3f),
            "stop keeps the pose where it is");
    require(ui.seekAnimation(handle, "Fade In", .8f) && near(opacity(), .8f) &&
                !ui.animationPlaying(handle, "Fade In"),
            "seek sets the pose without playing");
}

void styleRuntimeTests() {
    UiManager ui;
    ui.setStyleLoader([](const std::string &path) -> std::optional<std::string> {
        if (path == "styles/red.fpsuistyle")
            return std::string("fps-ui-style 1\nstate normal background #ff0000\n"
                               "state hovered background #00ff00\ncorner-radius 3\n");
        if (path == "styles/broken.fpsuistyle")
            return std::string("not a style");
        if (path == "styles/label.fpsuistyle")
            return std::string("fps-ui-style 1\nfont-size 30\nstate normal foreground #00ff00\n");
        return std::nullopt;
    });
    const auto styled = parseUi(
        "fps-ui 3\nwidget Button\nname \"Styled\"\nstyle \"styles/red.fpsuistyle\"\nendwidget\n");
    const auto plain = parseUi("fps-ui 3\nwidget Button\nname \"Plain\"\nendwidget\n");
    const auto broken = parseUi("fps-ui 3\nwidget Button\nname \"Broken\"\nstyle "
                                "\"styles/broken.fpsuistyle\"\nendwidget\n");
    const auto missing = parseUi(
        "fps-ui 3\nwidget Button\nname \"Missing\"\nstyle \"styles/none.fpsuistyle\"\nendwidget\n");
    const auto h1 = ui.create(styled, "ui/styled.fpsui");
    const auto h2 = ui.create(plain, "ui/plain.fpsui");
    const auto h3 = ui.create(broken, "ui/broken.fpsui");
    const auto h4 = ui.create(missing, "ui/missing.fpsui");

    const auto s = ui.widgetProps(h1, "Styled");
    require(s && near(s->normalColor[0], 1) && near(s->normalColor[1], 0) &&
                near(s->hoveredColor[1], 1) && near(s->cornerRadius, 3) &&
                near(s->pressedColor[1], 1),
            "a Button's style sets normal and hovered colours and the corner radius; unset states "
            "keep the widget's colour");
    const auto p = ui.widgetProps(h2, "Plain");
    require(p && near(p->normalColor[0], .16f), "a Button with no style keeps its own colours");
    const auto b = ui.widgetProps(h3, "Broken");
    const auto m = ui.widgetProps(h4, "Missing");
    require(b && near(b->normalColor[0], .16f) && m && near(m->normalColor[0], .16f),
            "a broken or missing style leaves the widget unchanged");

    ui.setDefaultStyle("styles/red.fpsuistyle");
    const auto h5 = ui.create(plain, "ui/plain2.fpsui");
    const auto p2 = ui.widgetProps(h5, "Plain");
    require(p2 && near(p2->normalColor[0], 1),
            "the project default style applies to Buttons that name no style");

    // Text: a named style sets the colour and font size; text that names none keeps its own, and
    // the project default style (for buttons) never restyles text.
    const auto labelled = parseUi("fps-ui 3\nwidget Text\nname \"Labelled\"\ntext \"A\"\n"
                                  "style \"styles/label.fpsuistyle\"\nendwidget\n");
    const auto plainText = parseUi("fps-ui 3\nwidget Text\nname \"Bare\"\ntext \"B\"\nendwidget\n");
    const auto h6 = ui.create(labelled, "ui/label.fpsui");
    const auto h7 = ui.create(plainText, "ui/bare.fpsui");
    const auto t1 = ui.widgetProps(h6, "Labelled");
    require(t1 && near(t1->color[1], 1) && near(t1->color[0], 0) && near(t1->fontSize, 30),
            "a Text widget's style sets its colour and font size");
    const auto t2 = ui.widgetProps(h7, "Bare");
    require(t2 && near(t2->color[0], .92f) && near(t2->fontSize, 20),
            "a Text widget that names no style keeps its own colour and size, even with a "
            "project default style");
}

void fontFamilyTests(const std::filesystem::path &assets) {
    const auto family = parseFontFamily("# comment\nfps-font 1\nregular \"A.ttf\"\n"
                                        "bold \"B.ttf\"  # trailing\nbold-italic \"C.ttf\"\n");
    require(family.regular == "A.ttf" && family.bold == "B.ttf" && family.italic.empty() &&
                family.boldItalic == "C.ttf",
            "family file lists its faces");
    const auto rejects = [](const std::string &text) {
        try {
            parseFontFamily(text);
            return false;
        } catch (const std::runtime_error &) {
            return true;
        }
    };
    require(rejects("fps-font 2\nregular \"A.ttf\"\n"), "unknown family version is rejected");
    require(rejects("regular \"A.ttf\"\n"), "a family without the header is rejected");
    require(rejects("fps-font 1\nbold \"B.ttf\"\n"), "a family without a regular face is rejected");
    require(rejects("fps-font 1\nregular A.ttf\n"), "unquoted paths are rejected");
    require(rejects("fps-font 1\nregular \"A.ttf\"\nweight \"x\"\n"), "unknown keys are rejected");

    const auto shipped = loadUiFont(assets / "fonts" / "Inter.fpsfont");
    require(shipped->ok(), "the shipped Inter family loads its regular face");
    require(shipped->face(true, false).ok() && &shipped->face(true, false) != shipped.get(),
            "the bold face is attached");
    require(shipped->face(true, false).measure("Hello", 20) >
                shipped->face(false, false).measure("Hello", 20),
            "the bold face measures wider than regular");
    require(&shipped->face(false, false) == shipped.get(), "regular runs use the regular face");
    // Layout measures a bold run in the bold face, so the block is wider than the plain text.
    const float plainWidth = measureRichTextBlock(*shipped, "Hello world", 20, 0, 1).x;
    const float boldWidth = measureRichTextBlock(*shipped, "<b>Hello world</b>", 20, 0, 1).x;
    require(near(plainWidth, shipped->measure("Hello world", 20), .5f) && boldWidth > plainWidth,
            "rich text layout measures bold runs in the bold face");

    // A family whose bold file is missing draws bold runs with the regular face and says why.
    const auto dir = std::filesystem::temp_directory_path() / "fps-font-family-test";
    std::filesystem::create_directories(dir);
    std::filesystem::copy_file(assets / "fonts" / "Inter.ttf", dir / "Regular.ttf",
                               std::filesystem::copy_options::overwrite_existing);
    {
        std::ofstream out(dir / "Missing.fpsfont");
        out << "fps-font 1\nregular \"Regular.ttf\"\nbold \"absent.ttf\"\n";
    }
    std::string diagnostic;
    const auto partial = loadUiFont(dir / "Missing.fpsfont", &diagnostic);
    require(partial->ok() && &partial->face(true, false) == partial.get() && !diagnostic.empty(),
            "a missing bold file falls back to regular and reports it");
    std::filesystem::remove_all(dir);
}

void nativeTests(const std::filesystem::path &assets) {
    // Settings nodes against a live VideoSettings.
    fps::renderer::VideoSettings video;
    require(setVideoSetting(video, "ScreenPercentage", "75%").empty() &&
                video.resolutionScale == 75,
            "screen percentage accepts '75%'");
    require(setVideoSetting(video, "MaxFPS", "Unlimited").empty() && video.maxFps == 0 &&
                setVideoSetting(video, "MaxFPS", "144").empty() && video.maxFps == 144,
            "max fps accepts Unlimited and numbers");
    require(setVideoSetting(video, "VSync", "On").empty() && video.vsync &&
                setVideoSetting(video, "VSync", "Off").empty() && !video.vsync,
            "VSync accepts On/Off");
    require(setVideoSetting(video, "WindowMode", "Borderless").empty() &&
                video.windowMode == fps::renderer::WindowMode::Borderless,
            "window mode by name");
    require(setVideoSetting(video, "FieldOfView", "95").empty() && video.fieldOfView == 95,
            "field of view");
    require(setVideoSetting(video, "sg.ShadowQuality", "Low").empty() &&
                video.scalability[fps::renderer::ScalabilityGroup::Shadows] ==
                    fps::renderer::QualityLevel::Low,
            "a scalability group by level name");
    require(!fps::renderer::matchingPreset(video.scalability).has_value(),
            "one group makes the preset Custom");
    require(setVideoSetting(video, "Preset", "Epic").empty() &&
                fps::renderer::matchingPreset(video.scalability) ==
                    fps::renderer::QualityLevel::Epic,
            "the preset sets every group");
    const auto before = video;
    require(!setVideoSetting(video, "ScreenPercentage", "900%").empty() && video == before,
            "out-of-range values are rejected and change nothing");
    require(!setVideoSetting(video, "Nonsense", "1").empty(), "unknown setting names are reported");
    require(getVideoSetting(video, "FieldOfView") == 95 && getVideoSetting(video, "Preset") == 3 &&
                getVideoSetting(video, "sg.ShadowQuality") == 3 && !getVideoSetting(video, "x"),
            "settings read back as numbers");

    // The nodes through a real graph, with Create Widget loading assets from the project.
    UiManager ui;
    int applied = 0, saved = 0, quits = 0;
    std::string openedLevel;
    bool paused = false;
    UiHostCallbacks host;
    std::string hostLog;
    host.log = [&](const std::string &message) { hostLog += message + "; "; };
    host.video = &video;
    host.applyVideo = [&] { ++applied; };
    host.saveVideo = [&] { ++saved; };
    host.quitGame = [&] { ++quits; };
    host.openLevel = [&](const std::string &level) {
        openedLevel = level;
        return true;
    };
    host.setGamePaused = [&](bool value) { paused = value; };
    host.gamePaused = [&] { return paused; };
    host.loadWidget = [&](const std::string &path,
                          std::string &diagnostic) -> std::optional<UiAsset> {
        try {
            return parseUi(readFile(assets / path));
        } catch (const std::exception &error) {
            diagnostic = error.what();
            return std::nullopt;
        }
    };
    ui.setGraphLoader([&](const std::string &path) -> std::optional<std::string> {
        try {
            return readFile(assets / path);
        } catch (...) {
            return std::nullopt;
        }
    });
    ui.setBindingsFactory([&]() { return makeUiBindings(ui, host); });
    auto bindings = makeUiBindings(ui, host);
    for (const auto &name : uiNativeNames())
        require(bindings.function(name) != nullptr, "native registered: " + name);

    script::Graph graph;
    graph.variables = {{"Menu", script::Type::String, std::string()},
                       {"Open", script::Type::Boolean, false},
                       {"Level", script::Type::Integer, std::int64_t{0}}};
    graph.nodes = {
        eventNode(1, "Go"),
        callNode(2, "CreateWidget", {literal(std::string("ui/pause-menu.fpsui"))}, "Menu"),
        callNode(3, "AddToViewport",
                 {[] {
                      script::Argument argument;
                      argument.kind = script::Argument::Kind::Variable;
                      argument.variable = "Menu";
                      return argument;
                  }(),
                  literal(std::int64_t{5})}),
        callNode(4, "SetInputMode", {literal(std::string("UIOnly"))}),
        callNode(5, "ShowMouseCursor", {literal(true)}),
        callNode(6, "SetGamePaused", {literal(true)}),
        callNode(7, "SetScalabilityLevel", {literal(std::int64_t{0})}),
        callNode(8, "ApplyVideoSettings", {}),
        callNode(9, "SaveVideoSettings", {}),
        callNode(10, "GetScalabilityLevel", {}, "Level"),
        callNode(11, "OpenLevel", {literal(std::string("scenes/other.fps"))}),
        callNode(12, "QuitGame", {}),
        callNode(13, "SetVideoSetting",
                 {literal(std::string("MaxFPS")), literal(std::string("60"))}),
        callNode(14, "IsInViewport", {[] {
                     script::Argument argument;
                     argument.kind = script::Argument::Kind::Variable;
                     argument.variable = "Menu";
                     return argument;
                 }()},
                 "Open")};
    for (std::uint64_t id = 2; id <= 14; ++id)
        graph.links.push_back({id == 2 ? 1 : id - 1, "then", id, "in"});
    const auto program = script::compile(graph, bindings);
    require(program.valid(),
            "a graph using every UI node compiles: " +
                (program.diagnostics.empty() ? std::string() : program.diagnostics[0].message));
    script::Instance instance(program, {}, bindings);
    require(instance.emit("Go"), "the graph runs");
    require(instance.failure().empty(), "no runtime failure: " + instance.failure());
    require(ui.widgetCount() == 1 &&
                ui.inViewport(std::get<std::string>(instance.variables().at("Menu"))),
            "Create Widget + Add to Viewport put the pause menu on screen: " + hostLog +
                (ui.diagnostics().empty() ? std::string() : ui.diagnostics()[0]));
    require(ui.inputMode() == InputMode::UiOnly && ui.cursorVisible() && paused && ui.gamePaused(),
            "Set Input Mode, Show Mouse Cursor and Set Game Paused take effect");
    require(fps::renderer::matchingPreset(video.scalability) == fps::renderer::QualityLevel::Low &&
                std::get<std::int64_t>(instance.variables().at("Level")) == 0,
            "Set/Get Scalability Level change the settings");
    require(video.maxFps == 60 && applied == 1 && saved == 1,
            "Set Video Setting, Apply and Save reach the host");
    require(openedLevel == "scenes/other.fps" && quits == 1,
            "Open Level and Quit Game reach the host");
    require(std::get<bool>(instance.variables().at("Open")), "Is In Viewport reports the widget");

    // Compile diagnostics for bad nodes.
    script::Graph bad;
    bad.variables = {{"Count", script::Type::Integer, std::int64_t{0}}};
    bad.nodes = {eventNode(1, "Go"), callNode(2, "SetInputMode", {}),
                 callNode(3, "GetScalabilityLevel", {}, "Missing")};
    bad.links = {{1, "then", 2, "in"}, {2, "then", 3, "in"}};
    const auto badProgram = script::compile(bad, bindings);
    require(!badProgram.valid(), "wrong argument count / unknown result variable fail to compile");
}

void fontTests(const std::filesystem::path &assets) {
    UiFont fallback;
    require(!fallback.ok() && fallback.usingFallback(), "no file means the bitmap fallback");
    require(fallback.measure("AB", 16) > 0 && fallback.glyph('A', 16).width > 0,
            "the fallback font still draws text");
    UiFont missing(assets / "fonts/does-not-exist.ttf");
    require(!missing.ok() && !missing.diagnostic().empty(), "a missing font file is diagnosed");
    UiFont inter(assets / "fonts/Inter.ttf");
    require(inter.ok(), "the shipped Inter font loads: " + inter.diagnostic());
    const auto &glyph = inter.glyph('A', 24);
    require(glyph.width > 5 && glyph.height > 10 && glyph.advance > 8, "TrueType glyphs rasterise");
    require(inter.measure("Hello", 24) > inter.measure("Hi", 24), "text width grows with length");
    const auto lines = inter.wrap("one two three four five six", 20, 120);
    require(lines.size() > 1, "text wraps at the given width");
    require(UiFont::clampPixelSize(2) == 6 && UiFont::clampPixelSize(18.4f) == 18,
            "pixel size clamps");
    const auto revision = inter.atlas().revision();
    (void)inter.glyph('Q', 31);
    require(inter.atlas().revision() > revision,
            "new glyphs bump the atlas revision for re-upload");
    std::vector<std::uint8_t> pixels(4 * 4 * 4, 200);
    const auto &image = inter.image("ui/x.png", 4, 4, pixels);
    require(image.valid && inter.findImage("ui/x.png") == &image,
            "images pack into the same atlas");
}

void shippedAssetTests(const std::filesystem::path &assets) {
    // Every .fpsui under assets/ui parses; the pause menu's graph compiles against the UI nodes.
    UiManager ui;
    fps::renderer::VideoSettings video;
    UiHostCallbacks host;
    host.video = &video;
    auto bindings = makeUiBindings(ui, host);
    std::size_t count = 0;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(assets / "ui")) {
        if (entry.path().extension() != ".fpsui")
            continue;
        ++count;
        const auto asset = parseUi(readFile(entry.path()));
        require(serializeUi(asset) == serializeUi(parseUi(serializeUi(asset))),
                "shipped asset round-trips");
        if (!asset.graph.empty()) {
            const auto graph = script::deserialize(readFile(assets / asset.graph));
            const auto program = script::compile(graph, bindings);
            std::string reason;
            for (const auto &diagnostic : program.diagnostics)
                if (!diagnostic.warning)
                    reason = std::to_string(diagnostic.nodeId) + ": " + diagnostic.message;
            require(program.valid(),
                    entry.path().filename().string() + " graph compiles: " + reason);
            // Every widget event the graph handles names a widget of the asset.
            for (const auto &node : graph.nodes) {
                if (node.op != script::Op::Event)
                    continue;
                const auto dot = node.name.find('.');
                if (dot == std::string::npos)
                    continue;
                require(findWidget(asset.root, node.name.substr(0, dot)) != nullptr,
                        entry.path().filename().string() + ": event '" + node.name +
                            "' names an unknown widget");
            }
        }
    }
    require(count >= 2, "the project ships a pause menu and a HUD widget");
    // The match HUD (ADR 0065) keeps the starter HUD and adds bound scoreboard, round and kill
    // feed.
    const auto matchHud = parseUi(readFile(assets / "ui/match-hud.fpsui"));
    require(validate(matchHud).empty(), "the shipped match HUD should validate");
    for (const char *name :
         {"CrosshairNormal", "MatchRoundPanel", "MatchScoreboard", "MatchKillFeed", "Team0Row",
          "Team7Row", "PlayerScoreRow", "MatchWinnerRow", "KillFeedRow0", "KillFeedRow4"})
        require(findWidget(matchHud.root, name) != nullptr, std::string("match HUD has ") + name);
    const auto pause = parseUi(readFile(assets / "ui/pause-menu.fpsui"));
    for (const char *name : {"PresetCombo", "ResumeButton", "QuitButton", "ScreenPercentCombo",
                             "MaxFpsCombo", "VSyncCheck", "WindowModeCombo", "FovSlider"})
        require(findWidget(pause.root, name) != nullptr, std::string("pause menu has ") + name);
    for (unsigned group = 0; group < fps::renderer::scalabilityGroupCount; ++group) {
        const auto key = std::string(fps::renderer::scalabilityGroupKey(
            static_cast<fps::renderer::ScalabilityGroup>(group)));
        bool found = false;
        forEachWidget(pause.root, [&](const Widget &widget) {
            for (const auto &binding : widget.bindings)
                if (binding.find("Video." +
                                 std::string(fps::renderer::scalabilityGroupConsoleName(
                                     static_cast<fps::renderer::ScalabilityGroup>(group)))) !=
                    std::string::npos)
                    found = true;
        });
        require(found, "the pause menu edits the " + key + " group");
    }
}

} // namespace

// ---- User Widgets (ADR 0063, part 12) ---------------------------------------------------------

namespace {

// inner.fpsui: a Root canvas holding a Text named Title, exposed as "Title=Title.text", and a
// CheckBox exposed as "Enabled=Toggle.checked".
UiAsset userInnerAsset() {
    UiAsset inner;
    Widget title = makeWidget(WidgetType::Text, "Title");
    title.text = "Menu";
    Widget toggle = makeWidget(WidgetType::CheckBox, "Toggle");
    require(addChild(inner.root, "Root", title) && addChild(inner.root, "Root", toggle),
            "inner asset builds");
    inner.exposed = {"Title=Title.text", "Enabled=Toggle.checked"};
    return inner;
}

// outer.fpsui: a Root canvas placing inner.fpsui as "Pane" with two overrides.
UiAsset userOuterAsset(const std::string &innerPath) {
    UiAsset outer;
    Widget pane = makeWidget(WidgetType::UserWidget, "Pane");
    pane.userAsset = innerPath;
    pane.exposedValues = {"Title=Hello", "Enabled=true"};
    require(addChild(outer.root, "Root", pane), "outer asset builds");
    return outer;
}

UserWidgetLoader userLoader(std::map<std::string, UiAsset> assets) {
    return [assets = std::move(assets)](const std::string &path) -> std::optional<UiAsset> {
        const auto found = assets.find(path);
        if (found == assets.end())
            return std::nullopt;
        return found->second;
    };
}

} // namespace

void userWidgetTests() {
    // Format: the new type and fields round-trip; a v4 document still parses.
    const auto outer = userOuterAsset("ui/inner.fpsui");
    const auto text = serializeUi(outer);
    require(text.find("fps-ui 6") == 0, "the format is version 6");
    require(text.find("asset \"ui/inner.fpsui\"") != std::string::npos,
            "the asset path is written");
    require(text.find("exposed-value \"Title=Hello\"") != std::string::npos,
            "instance overrides are written");
    require(parseUi(text) == outer, "a User Widget document round-trips");
    const auto legacy = parseUi("fps-ui 4\nwidget CanvasPanel\nname \"Root\"\nendwidget\n");
    require(legacy.root.type == WidgetType::CanvasPanel, "a v4 document migrates");
    require(references(outer).size() == 1 && references(outer)[0].first == "ui/inner.fpsui" &&
                references(outer)[0].second == ".fpsui",
            "references name the nested asset");

    // Validation: a User Widget needs an asset, takes no children, and overrides are Label=value.
    UiAsset bad;
    Widget empty = makeWidget(WidgetType::UserWidget, "Empty");
    empty.exposedValues = {"no equals sign"};
    require(addChild(bad.root, "Root", empty), "bad asset builds");
    const auto errors = validate(bad);
    require(errors.size() >= 2, "missing asset and bad override are validation errors");
    bool sawAsset = false, sawOverride = false;
    for (const auto &error : errors) {
        sawAsset = sawAsset || error.find("needs a Widget asset") != std::string::npos;
        sawOverride = sawOverride || error.find("Label=value") != std::string::npos;
    }
    require(sawAsset && sawOverride, "validation names both problems");

    // Expansion: the nested root is inlined under an Overlay named after the instance, its names
    // are prefixed, and the overrides reach the nested widgets.
    const auto loader =
        userLoader({{"ui/inner.fpsui", userInnerAsset()}, {"ui/outer.fpsui", outer}});
    std::vector<std::string> errors1;
    const auto expanded = expandUserWidgets(outer.root, loader, "ui/outer.fpsui", errors1);
    require(errors1.empty(), "a valid nest expands without errors");
    const auto *pane = findWidget(expanded, "Pane");
    require(pane && pane->type == WidgetType::Overlay && pane->children.size() == 1 &&
                pane->children[0].name == "Pane.Root",
            "a User Widget expands to an Overlay holding the nested root");
    const auto *title = findWidget(expanded, "Pane.Title");
    require(title && title->text == "Hello", "a text override reaches the nested widget");
    const auto *toggle = findWidget(expanded, "Pane.Toggle");
    require(toggle && toggle->checked, "a checkbox override reaches the nested widget");
    require(findWidget(expanded, "Title") == nullptr, "nested names are prefixed");

    // Cycle: an asset that places itself, directly or through another asset, is reported and
    // the instance is left empty.
    UiAsset selfPlacing = userOuterAsset("ui/self.fpsui");
    findWidget(selfPlacing.root, "Pane")->exposedValues.clear();
    const auto selfLoader = userLoader({{"ui/self.fpsui", selfPlacing}});
    std::vector<std::string> cycle;
    const auto selfExpanded =
        expandUserWidgets(selfPlacing.root, selfLoader, "ui/self.fpsui", cycle);
    require(cycle.size() == 1 && cycle[0].find("cycle") != std::string::npos,
            "placing an asset inside itself is a cycle");
    require(findWidget(selfExpanded, "Pane") && findWidget(selfExpanded, "Pane")->children.empty(),
            "a cyclic instance is left empty");

    UiAsset first = userOuterAsset("ui/second.fpsui");
    UiAsset second = userOuterAsset("ui/first.fpsui");
    findWidget(first.root, "Pane")->exposedValues.clear();
    findWidget(second.root, "Pane")->exposedValues.clear();
    const auto indirectLoader =
        userLoader({{"ui/second.fpsui", second}, {"ui/first.fpsui", first}});
    std::vector<std::string> indirect;
    expandUserWidgets(first.root, indirectLoader, "ui/first.fpsui", indirect);
    require(indirect.size() == 1 && indirect[0].find("cycle") != std::string::npos,
            "an indirect cycle is reported");

    // A missing nested asset and a bad override are reported, the rest of the tree still builds.
    std::vector<std::string> missing;
    expandUserWidgets(outer.root, userLoader({}), "ui/outer.fpsui", missing);
    require(missing.size() == 1 && missing[0].find("cannot be loaded") != std::string::npos,
            "a missing asset is reported");
    UiAsset wrongOverride = userOuterAsset("ui/inner.fpsui");
    findWidget(wrongOverride.root, "Pane")->exposedValues = {"Enabled=maybe", "Missing=1"};
    std::vector<std::string> overrides;
    expandUserWidgets(wrongOverride.root, loader, "ui/x.fpsui", overrides);
    require(overrides.size() == 2, "a bad checkbox value and an unknown label are reported");

    // Runtime: an instance shows the nested content; a cyclic asset is a diagnostic.
    UiManager ui;
    ui.setUserWidgetLoader(loader);
    const auto handle = ui.create(outer, "ui/outer.fpsui");
    require(ui.text(handle, "Pane.Title") == std::optional<std::string>("Hello"),
            "the runtime builds the nested widget with its override");
    require(ui.diagnostics().empty(), "a valid nest reports nothing at runtime");
    UiManager cyclic;
    cyclic.setUserWidgetLoader(selfLoader);
    cyclic.create(selfPlacing, "ui/self.fpsui");
    require(!cyclic.diagnostics().empty(), "a cyclic asset reports a diagnostic at runtime");
    UiManager noLoader;
    noLoader.create(outer, "ui/outer.fpsui");
    require(!noLoader.diagnostics().empty(), "without a loader the nest reports a missing asset");
}

// ---- List View / Tile View (ADR 0063, part 14) ----------------------------------------------
void listMathTests() {
    ListMetrics list;
    list.entryExtent = 40;
    list.spacing = 4;
    require(listRowCount(10, list) == 10 && listContentExtent(10, list) == 436,
            "a list stacks one row per item, with gaps between rows");
    require(listContentExtent(0, list) == 0, "an empty list has no content");
    require(clampListOffset(900, 436, 200) == 236 && clampListOffset(-5, 436, 200) == 0 &&
                clampListOffset(50, 100, 200) == 0,
            "offsets clamp to the content range, and short content never scrolls");

    ListMetrics big = list;
    big.spacing = 0;
    // Offset 400 with a 200-unit view shows items 10..14; one row of overscan each side.
    const auto window = listWindow(100, big, 400, 200);
    require(window.first == 9 && window.last == 16,
            "the window covers the visible rows plus overscan");
    require(listWindow(0, big, 0, 200).first == 0 && listWindow(3, big, 0, 1000).last == 3,
            "the window never leaves the items");

    ListMetrics tile = big;
    tile.columns = 3;
    tile.crossSpacing = 10;
    require(listRowCount(10, tile) == 4 && listContentExtent(10, tile) == 160,
            "a tile view wraps items into rows of its column count");
    const auto cell = listCell(4, tile, 300);
    const float columnWidth = (300.0f - 20.0f) / 3.0f;
    require(std::abs(cell.main - 40) < 1e-3f && std::abs(cell.cross - (columnWidth + 10)) < 1e-3f &&
                std::abs(cell.width - columnWidth) < 1e-3f,
            "tile cells split the cross axis around the column gaps");
    require(listItemAt(45, 110, 10, tile, 300) == 4, "a point inside a tile picks that item");
    require(listItemAt(42, 10, 10, list, 300) == 10 && listItemAt(20, 10, 10, list, 300) == 0 &&
                listItemAt(45, 10, 10, list, 300) == 1,
            "the gap between rows picks nothing, the row above it picks its item");
    require(listItemAt(9999, 0, 10, big, 300) == 10, "past the last item picks nothing");
}

void listAssetTests() {
    UiAsset asset;
    Widget view = makeWidget(WidgetType::TileView, "Tiles");
    view.itemsVariable = "Items";
    view.entryWidget = "ui/entry.fpsui";
    view.entryExtent = 72;
    view.tileColumns = 4;
    require(addChild(asset.root, "Root", view), "a tile view builds in an asset");
    const auto text = serializeUi(asset);
    require(text.find("fps-ui 6") == 0, "the list format is version 6");
    require(parseUi(text) == asset, "a tile view document round-trips");
    const auto legacy = parseUi("fps-ui 5\nwidget CanvasPanel\nname \"Root\"\nendwidget\n");
    require(legacy.root.type == WidgetType::CanvasPanel, "a v5 document migrates unchanged");
}

void listLayoutTests() {
    // A list 200 units tall with 40-unit rows. The runtime generated items 3..5; the offset is 120,
    // so item 3 sits at the top of the list.
    Widget list = makeWidget(WidgetType::ListView, "List");
    list.desiredSize = {200, 200};
    list.entryExtent = 40;
    for (int i = 0; i < 3; ++i) {
        Widget row = makeWidget(WidgetType::Spacer, "Row" + std::to_string(i));
        row.desiredSize = {200, 40};
        list.children.push_back(row);
    }
    LayoutTree tree = buildTree(list);
    tree.nodes[0].listFirst = 3;
    tree.nodes[0].listCount = 10;
    tree.nodes[0].scrollOffset = 120;
    computeLayout(tree, {200, 200}, LayoutServices{});
    const auto &first = tree.nodes[1].rect;
    const auto &third = tree.nodes[3].rect;
    require(std::abs(first.y - 0) < 1e-3f && std::abs(third.y - 80) < 1e-3f && first.h == 40,
            "generated rows are placed at their item positions, shifted by the offset");
    require(std::abs(tree.nodes[0].scrollExtent - 400) < 1e-3f,
            "the list reports its full content length");

    tree.nodes[0].scrollOffset = 9999;
    computeLayout(tree, {200, 200}, LayoutServices{});
    require(std::abs(tree.nodes[0].scrollOffset - 200) < 1e-3f,
            "the list offset clamps to its content");
}

void hotReloadTests() {
    // A saved widget replaces the live instances of its path, and instances nesting it.
    UiAsset before;
    before.designSize = {1000, 500};
    require(addChild(before.root, "Root",
                     canvasChild(WidgetType::Text, "Old", {0, 0, 0, 0}, {10, 10, 100, 40})),
            "the widget before the edit builds");
    UiAsset after = before;
    after.root.children.clear();
    require(addChild(after.root, "Root",
                     canvasChild(WidgetType::Text, "New", {0, 0, 0, 0}, {10, 60, 100, 40})),
            "the widget after the edit builds");
    UiManager ui;
    const auto handle = ui.create(before, "ui/hud.fpsui");
    ui.addToViewport(handle);
    ui.update(0, {1000, 500}, {});
    require(ui.widgetRect(handle, "Old").has_value(), "the widget shows before the reload");
    require(ui.reloadAsset("ui/hud.fpsui", after) == 1,
            "one instance of the saved widget rebuilds");
    ui.update(0, {1000, 500}, {});
    require(!ui.widgetRect(handle, "Old").has_value() && ui.widgetRect(handle, "New").has_value(),
            "the reloaded widget shows the saved layout");
    require(ui.reloadAsset("ui/other.fpsui", after) == 0, "unrelated widgets are left alone");
}

void listRuntimeTests() {
    // A list bound to the graph array `Items`: visible items become rows named <list>_row<i>.
    script::Graph graph;
    std::vector<script::Value> names;
    for (int i = 0; i < 12; ++i)
        names.emplace_back(std::string("Item " + std::to_string(i)));
    graph.variables = {{"Items", script::Type::Array, script::makeArray(names)}};
    const auto graphText = script::serialize(graph);

    UiAsset entry;
    Widget label = makeWidget(WidgetType::Text, "Label");
    label.text = "";
    label.desiredSize = {200, 40};
    entry.root = makeWidget(WidgetType::CanvasPanel, "Entry");
    require(addChild(entry.root, "Entry", label), "the entry asset builds");
    entry.exposed = {"Item=Label.text"};

    UiAsset asset;
    asset.graph = "ui/list.fpsgraph";
    asset.designSize = {1000, 500};
    auto inventory =
        canvasChild(WidgetType::ListView, "Inventory", {0, 0, 0, 0}, {10, 10, 200, 120});
    inventory.itemsVariable = "Items";
    inventory.entryWidget = "ui/entry.fpsui";
    inventory.entryExtent = 40;
    require(addChild(asset.root, "Root", inventory), "the list asset builds");

    UiManager ui;
    ui.setGraphLoader([graphText](const std::string &path) -> std::optional<std::string> {
        return path == "ui/list.fpsgraph" ? std::optional<std::string>(graphText) : std::nullopt;
    });
    ui.setUserWidgetLoader([entry](const std::string &path) -> std::optional<UiAsset> {
        return path == "ui/entry.fpsui" ? std::optional<UiAsset>(entry) : std::nullopt;
    });
    const auto handle = ui.create(asset, "ui/list.fpsui");
    require(ui.addToViewport(handle), "the list widget is added to the viewport");
    // The first frame has no arranged size for the list yet, so rows settle on the second.
    ui.update(0, {1000, 500}, {});
    ui.update(0, {1000, 500}, {});
    // The view is 120 units tall with 40-unit rows: items 0..3 are generated (one row of overscan).
    require(ui.widgetRect(handle, "Inventory_row0").has_value() &&
                ui.widgetRect(handle, "Inventory_row3").has_value(),
            "visible items get row instances");
    require(!ui.widgetRect(handle, "Inventory_row5").has_value(),
            "items outside the window are not generated");
    const auto rowRect = ui.widgetRect(handle, "Inventory_row1");
    require(rowRect && std::abs(rowRect->y - (10 + 40)) < 1e-2f,
            "rows are laid out at their item positions inside the list");
    require(ui.diagnostics().empty(), "the list reports no problems");
}

int main(int argc, char **argv) {
    try {
        const std::filesystem::path assets = argc > 1 ? argv[1] : "";
        assetTests();
        std::cerr << "assets ok\n";
        layoutTests();
        std::cerr << "layout ok\n";
        hitAndFocusTests();
        std::cerr << "hit ok\n";
        renderTransformTests();
        clippingTests();
        scrollBoxTests();
        gridTests();
        wrapSwitcherTests();
        textEditTests();
        editableTextRuntimeTests();
        richTextTests();
        styleTests();
        styleRuntimeTests();
        animationTests();
        userWidgetTests();
        listMathTests();
        listAssetTests();
        listLayoutTests();
        listRuntimeTests();
        hotReloadTests();
        std::cerr << "rich text ok\n";
        std::cerr << "clipping ok\n";
        std::cerr << "render transform ok\n";
        runtimeTests();
        std::cerr << "runtime ok\n";
        if (!assets.empty()) {
            fontTests(assets);
            fontFamilyTests(assets);
            std::cerr << "font ok\n";
            nativeTests(assets);
            std::cerr << "native ok\n";
            shippedAssetTests(assets);
        }
        std::cout << "UI framework tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "UI test failed: " << error.what() << '\n';
        return 1;
    }
}
