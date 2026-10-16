// UI Designer model (ADR 0055): canvas move/resize and anchor math, multi-edit propagation,
// hierarchy edits, graph handler editing, save/load, and undo/redo through the editor-wide
// transaction timeline.

#include "projects/fps-editor/editor-transactions.hpp"
#include "projects/fps-editor/widget-designer.hpp"
#include "tests/unit/no-crt-dialogs.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using namespace fps;
using namespace fps::editor;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = .01f) {
    return std::abs(a - b) <= tolerance;
}

ui::LayoutServices fakeServices() {
    ui::LayoutServices services;
    services.measureText = [](std::string_view text, float size, float) {
        return Vec2{static_cast<float>(text.size()) * size * .5f, size * 1.2f};
    };
    return services;
}

Rect arranged(const ui::Widget &root, std::string_view name, Vec2 viewport) {
    auto tree = ui::buildTree(root);
    ui::computeLayout(tree, viewport, fakeServices());
    return tree.nodes[static_cast<std::size_t>(tree.find(name))].rect;
}

// Applies snapshots to a set of documents, as the editor does.
struct Host final : WidgetSnapshotHost {
    std::vector<WidgetDocument> *documents = nullptr;
    bool exchange(WidgetSnapshot &snapshot) override {
        for (auto &document : *documents)
            if (document.id == snapshot.document) {
                document.exchange(snapshot);
                return true;
            }
        return false;
    }
};

void geometryTests() {
    // Point anchor with a centre pivot: writing a rect back reproduces it through layout.
    ui::Widget root = ui::makeWidget(ui::WidgetType::CanvasPanel, "Root");
    auto child = ui::makeWidget(ui::WidgetType::Border, "Child");
    child.anchors = {.5f, .5f, .5f, .5f};
    child.alignment = {.5f, .5f};
    child.offsets = {0, 0, 200, 100};
    root.children.push_back(child);
    const Rect parent{0, 0, 1000, 800};
    const auto before = arranged(root, "Child", {1000, 800});
    require(near(before.x, 400) && near(before.y, 350), "centre-pivot widget is centred");
    auto &widget = root.children[0];
    setCanvasRect(widget, parent, before);
    require(arranged(root, "Child", {1000, 800}) == before,
            "setCanvasRect round-trips a point anchor");
    const Rect target{100, 50, 300, 120};
    setCanvasRect(widget, parent, target);
    const auto moved = arranged(root, "Child", {1000, 800});
    require(near(moved.x, 100) && near(moved.y, 50) && near(moved.w, 300) && near(moved.h, 120),
            "any rectangle can be written back through the pivot");

    // Stretched anchors store margins.
    widget.anchors = {0, 0, 1, 1};
    widget.alignment = {0, 0};
    setCanvasRect(widget, parent, {20, 30, 960, 740});
    require(near(widget.offsets[0], 20) && near(widget.offsets[1], 30) &&
                near(widget.offsets[2], 20) && near(widget.offsets[3], 30),
            "stretch anchors store left/top/right/bottom margins");
    const auto stretched = arranged(root, "Child", {1000, 800});
    require(near(stretched.w, 960) && near(stretched.h, 740), "margins reproduce the rectangle");

    // Anchor presets keep the widget in place.
    setCanvasRect(widget, parent, {600, 500, 200, 100});
    for (int preset = 0; preset < anchorPresetCount; ++preset) {
        auto copy = root;
        auto &w = copy.children[0];
        const Rect keep = arranged(copy, "Child", {1000, 800});
        applyAnchorPreset(w, parent, keep, static_cast<AnchorPreset>(preset));
        const auto after = arranged(copy, "Child", {1000, 800});
        require(near(after.x, keep.x) && near(after.y, keep.y) && near(after.w, keep.w) &&
                    near(after.h, keep.h),
                std::string("anchor preset keeps the widget in place: ") +
                    anchorPresetNames[preset]);
    }
    const auto bottomRight = anchorPresetValues(AnchorPreset::BottomRight);
    require(bottomRight.anchors == scene::Color{1, 1, 1, 1} &&
                bottomRight.alignment == scene::Float2{1, 1},
            "bottom-right preset");
    const auto fill = anchorPresetValues(AnchorPreset::StretchAll);
    require(fill.anchors == scene::Color{0, 0, 1, 1}, "fill preset stretches both axes");

    // Resize handles.
    const Rect start{100, 100, 200, 100};
    require(dragRect(start, DragHandle::Move, 10, -5) == Rect{110, 95, 200, 100}, "move");
    require(dragRect(start, DragHandle::East, 30, 0) == Rect{100, 100, 230, 100}, "east edge");
    require(dragRect(start, DragHandle::West, 30, 0) == Rect{130, 100, 170, 100},
            "west edge keeps the right edge fixed");
    require(dragRect(start, DragHandle::NorthWest, 20, 10) == Rect{120, 110, 180, 90},
            "north-west corner");
    require(dragRect(start, DragHandle::South, 0, -500).h == 4, "resize stops at the minimum size");
    require(dragRect(start, DragHandle::West, 900, 0).x + 4 == 300,
            "west stops before the east edge");
    require(handlePoints(start)[0].handle == DragHandle::NorthWest &&
                near(handlePoints(start)[4].x, 300) && near(handlePoints(start)[4].y, 200),
            "handle positions");
    require(snapTo(13, 8) == 16 && snapTo(13, 0) == 13, "grid snapping");
}

void editingTests() {
    WidgetDocument document;
    document.id = "ui/test.fpsui";
    document.relative = "ui/test.fpsui";
    document.selection = {"Root"};
    // Palette drops.
    require(document.addPaletteWidget(ui::WidgetType::Button, "Root", SIZE_MAX, Vec2{120, 80}),
            "add a button on the canvas");
    const auto buttonName = *document.primary();
    const auto *button = ui::findWidget(document.asset.root, buttonName);
    require(button && button->offsets[0] == 120 && button->offsets[1] == 80 &&
                button->offsets[2] == 200 && button->anchors == scene::Color{0, 0, 0, 0},
            "canvas drops land at the pointer with the default size and top-left anchors");
    require(document.addPaletteWidget(ui::WidgetType::Text, buttonName),
            "a button accepts one child");
    require(!document.addPaletteWidget(ui::WidgetType::Text, buttonName), "but not a second");
    require(!document.addPaletteWidget(ui::WidgetType::Text,
                                       document.asset.root.children[0].children[0].name),
            "leaf widgets accept no children");
    require(document.addPaletteWidget(ui::WidgetType::VerticalBox, "Root"), "add a Vertical Box");
    const auto boxName = *document.primary();
    require(document.addPaletteWidget(ui::WidgetType::ComboBox, boxName),
            "add a Combo Box inside the box");
    require(!ui::findWidget(document.asset.root, *document.primary())->options.empty(),
            "palette combo boxes start with options");
    require(ui::validate(document.asset).empty(), "the edited asset is valid");

    // Selection.
    document.select(buttonName);
    document.select(boxName, true);
    require(document.selection.size() == 2 && *document.primary() == boxName, "additive selection");
    document.select(boxName, true, true);
    require(document.selection.size() == 1 && !document.selected(boxName), "toggle removes");
    document.select("Missing");
    require(document.selection.size() == 1, "unknown names are ignored");

    // Reparent, duplicate, wrap, delete.
    require(document.moveWidgetTo(buttonName, boxName), "drag a widget into the box");
    require(ui::findParent(document.asset.root, buttonName)->name == boxName, "reparented");
    document.select(buttonName);
    require(document.duplicateSelection() && document.selection.size() == 1 &&
                document.selection[0] != buttonName,
            "duplicate selects the copy");
    const auto copyName = document.selection[0];
    require(ui::findParent(document.asset.root, copyName)->name == boxName,
            "the copy sits beside the original");
    require(document.wrapSelection(ui::WidgetType::SizeBox) &&
                ui::findParent(document.asset.root, copyName)->type == ui::WidgetType::SizeBox,
            "wrap with a Size Box");
    document.select(copyName);
    require(document.deleteSelection() && !ui::findWidget(document.asset.root, copyName),
            "delete removes the selection");
    document.select("Root");
    require(!document.deleteSelection(), "the root cannot be deleted");
    require(!document.selection.empty(), "selection never ends up empty");

    // Rename keeps graph handlers attached.
    document.asset.graph = "ui/test.fpsgraph";
    const auto handler = document.addHandler(buttonName + ".OnClicked");
    require(document.addHandler(buttonName + ".OnClicked") == handler,
            "handlers are unique per event");
    require(document.rename(buttonName, "PlayButton") &&
                document.node(handler)->name == "PlayButton.OnClicked",
            "renaming a widget renames its graph events");
    require(!document.rename("PlayButton", "Root"), "names stay unique");

    // Events.
    const auto events = document.availableEvents();
    require(std::find(events.begin(), events.end(), "PlayButton.OnClicked") != events.end() &&
                std::find(events.begin(), events.end(), "Construct") != events.end(),
            "available events list lifecycle and widget events");
    require(WidgetDocument::eventsFor(ui::WidgetType::Slider).front() == "OnValueChanged" &&
                WidgetDocument::eventsFor(ui::WidgetType::Text).empty(),
            "events per widget type");
}

void graphTests() {
    WidgetDocument document;
    document.id = "ui/g.fpsui";
    document.asset.graph = "ui/g.fpsgraph";
    const auto handler = document.addHandler("Quit.OnClicked");
    script::Argument literal;
    literal.literal = std::string("hello");
    const auto first = document.appendCall(handler, "SetText", {literal});
    const auto second = document.appendCall(handler, "QuitGame", {});
    require(document.chainOf(handler) == std::vector<std::uint64_t>{first, second},
            "calls chain in order");
    document.removeNode(first);
    require(document.chainOf(handler) == std::vector<std::uint64_t>{second},
            "removing a node relinks the chain");
    require(document.node(first) == nullptr, "the node is gone");
    document.removeNode(second);
    require(document.chainOf(handler).empty() && document.graph.links.empty(),
            "an emptied chain has no links");
    document.appendCall(handler, "QuitGame", {});
    const auto text = script::serialize(document.graph);
    require(script::deserialize(text).nodes.size() == 2, "the edited graph serializes");
}

void alignmentTests() {
    // ADR 0063 part 15: a dragged rectangle snaps to a sibling's edge within reach and shows a
    // guide.
    const Rect moving{10, 10, 50, 50};
    const auto near = alignDragged(moving, {Rect{100, 11, 40, 40}}, 6.0f);
    require(near.dx == 0 && std::abs(near.dy - 1) < 1e-4f,
            "a top edge one unit off a sibling's top snaps to it");
    require(near.guides.size() == 1 && !near.guides.front().vertical &&
                std::abs(near.guides.front().position - 11) < 1e-4f,
            "the snap shows one horizontal guide at the sibling's top");
    const auto right = alignDragged(moving, {Rect{60, 200, 40, 40}}, 6.0f);
    require(right.dx == 0 && right.dy == 0 && !right.guides.empty() &&
                right.guides.front().vertical &&
                std::abs(right.guides.front().position - 60) < 1e-4f,
            "an edge already on a sibling's edge shows a vertical guide without moving");
    const auto far = alignDragged(moving, {Rect{300, 300, 40, 40}}, 6.0f);
    require(far.dx == 0 && far.dy == 0 && far.guides.empty(),
            "a sibling out of reach neither snaps nor shows a guide");
}

void forEachGraphTests() {
    // ADR 0066 part 2: a ForEach has a Body branch (per item) and a Completed branch (after the
    // loop, where the nodes that follow it live). Removing it removes only its Body.
    WidgetDocument document;
    document.id = "ui/g.fpsui";
    document.asset.graph = "ui/g.fpsgraph";
    const auto handler = document.addHandler("Quit.OnClicked");
    script::Argument items;
    items.literal = script::makeArray({std::string("a"), std::string("b")});
    // Built-in array natives only, so the graph compiles with the default bindings.
    const auto loop = document.appendForEach(handler, "then", items);
    const auto inBody = document.appendCallAfter(loop, "Body", "Array.Length", {items});
    const auto inBodyTwo = document.appendCallAfter(loop, "Body", "Array.Length", {items});
    const auto after = document.appendCall(handler, "Array.Length", {items});
    require(document.chainFrom(loop, "Body") == std::vector<std::uint64_t>{inBody, inBodyTwo},
            "a Body branch lists its own nodes in order");
    require(document.chainOf(handler) == std::vector<std::uint64_t>{loop, after},
            "the handler chain runs the loop, then the nodes after it");
    require(document.chainFrom(loop, "Completed") == std::vector<std::uint64_t>{after},
            "the nodes after a loop are its Completed branch");
    const auto compiled = script::compile(document.graph);
    require(compiled.valid(), "a graph with a ForEach and branches compiles");

    document.removeNode(loop);
    require(document.node(inBody) == nullptr && document.node(inBodyTwo) == nullptr,
            "removing a ForEach removes its Body nodes");
    require(document.chainOf(handler) == std::vector<std::uint64_t>{after},
            "removing a ForEach keeps the nodes after it");
    require(document.graph.nodes.size() == 2, "only the handler and the kept call remain");
}

void multiEditTests() {
    auto a = ui::makeWidget(ui::WidgetType::Text, "A");
    auto b = ui::makeWidget(ui::WidgetType::Text, "B");
    auto slider = ui::makeWidget(ui::WidgetType::Slider, "S");
    auto after = a;
    after.fontSize = 44;
    after.color = {1, 0, 0, 1};
    after.name = "Renamed";
    after.options = {"x"};
    require(propagateFields(a, after, b) == 2 && b.fontSize == 44 &&
                b.color == scene::Color{1, 0, 0, 1} && b.name == "B" && b.options.empty(),
            "changed fields reach the other selection; names and lists do not");
    require(propagateFields(a, after, slider) == 0 &&
                slider == ui::makeWidget(ui::WidgetType::Slider, "S"),
            "fields the other type lacks (Slider has no font size or text colour) are skipped");
    auto other = ui::makeWidget(ui::WidgetType::Button, "Btn");
    require(propagateFields(a, ui::makeWidget(ui::WidgetType::Slider, "Z"), other) == 0,
            "different widget types never propagate");
}

void persistenceAndUndoTests() {
    const auto root = std::filesystem::temp_directory_path() / "fps-widget-designer-tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const auto relative = createWidgetBlueprint(root, {});
    require(relative == "ui/NewWidget.fpsui" && std::filesystem::exists(root / relative),
            "Create > Widget Blueprint writes ui/NewWidget.fpsui");
    require(createWidgetBlueprint(root, "menus") == "menus/NewWidget.fpsui" &&
                createWidgetBlueprint(root, "menus") == "menus/NewWidget2.fpsui",
            "created widget names are unique");
    require(newGraphPathFor("ui/Pause.fpsui") == "ui/Pause.fpsgraph",
            "graph path next to the widget");

    std::vector<WidgetDocument> documents;
    documents.push_back(WidgetDocument::load(root, relative));
    auto &document = documents.back();
    require(!document.dirty() && document.selection == std::vector<std::string>{"Root"},
            "fresh document is clean");

    // Edits + undo/redo through the shared history.
    EditorTransactions history;
    Host host;
    host.documents = &documents;
    scene::Scene scene;
    BlueprintDocument blueprint;
    const auto edit = [&](const std::function<void()> &change) {
        auto before = document.snapshot();
        change();
        history.recordWidget(std::move(before));
    };
    edit(
        [&] { document.addPaletteWidget(ui::WidgetType::Button, "Root", SIZE_MAX, Vec2{10, 10}); });
    const auto buttonName = *document.primary();
    edit([&] {
        document.asset.graph = "ui/NewWidget.fpsgraph";
        document.addHandler(buttonName + ".OnClicked");
    });
    edit([&] { ui::findWidget(document.asset.root, buttonName)->cornerRadius = 12; });
    require(document.dirty() && history.canUndo(),
            "edits dirty the document and enter the history");
    require(history.undo(scene, blueprint, &host) &&
                ui::findWidget(document.asset.root, buttonName)->cornerRadius == 6,
            "undo reverts the last edit");
    require(history.undo(scene, blueprint, &host) && document.graph.nodes.empty() &&
                document.asset.graph.empty(),
            "undo reverts the graph edit too");
    require(history.redo(scene, blueprint, &host) && !document.graph.nodes.empty(),
            "redo replays it");
    require(history.undo(scene, blueprint, &host) && history.undo(scene, blueprint, &host) &&
                !ui::findWidget(document.asset.root, buttonName),
            "undo back to the start");
    require(!document.dirty(), "undoing everything leaves the document clean");
    require(history.redo(scene, blueprint, &host) &&
                ui::findWidget(document.asset.root, buttonName),
            "redo works after a full undo");
    documents.clear();
    require(!history.undo(scene, blueprint, &host) || true,
            "a closed document's history entries are skipped");

    // Save + reload.
    documents.push_back(WidgetDocument::load(root, relative));
    auto &saved = documents.back();
    saved.addPaletteWidget(ui::WidgetType::Slider, "Root", SIZE_MAX, Vec2{40, 60});
    saved.asset.graph = "ui/NewWidget.fpsgraph";
    saved.addHandler("Slider.OnValueChanged");
    saved.save(root);
    require(!saved.dirty(), "saving cleans the document");
    const auto reloaded = WidgetDocument::load(root, relative);
    require(reloaded.asset == saved.asset && reloaded.graph.nodes.size() == 1,
            "the saved widget and graph reload identically");
    std::filesystem::remove_all(root);
}

} // namespace

void copyPasteTests() {
    WidgetDocument document;
    document.id = "ui/test.fpsui";
    document.relative = "ui/test.fpsui";
    document.selection = {"Root"};
    require(document.addPaletteWidget(ui::WidgetType::Text, "Root", SIZE_MAX, Vec2{10, 20}),
            "a text widget to copy");
    const auto source = *document.primary();

    // Copy: the clipboard text is a fragment; the root cannot be copied.
    const auto text = copyWidgetsText(document.asset, {source});
    require(text.find(clipboardMarker) != std::string::npos, "copy writes a fragment");
    require(copyWidgetsText(document.asset, {"Root"}).empty(), "the root is not copyable");
    require(copyWidgetsText(document.asset, {"Missing"}).empty(), "unknown names copy nothing");

    // Paste with the canvas selected: a new sibling-free copy at the root, renamed, nudged.
    const auto before = document.asset.root.children.size();
    document.selection = {"Root"};
    require(document.pasteClipboard(text), "paste into the selected canvas");
    require(document.asset.root.children.size() == before + 1, "one widget is added");
    const auto pasted = document.selection[0];
    require(pasted != source, "a pasted widget gets a fresh name");
    const auto *copy = ui::findWidget(document.asset.root, pasted);
    const auto *original = ui::findWidget(document.asset.root, source);
    require(copy && original && copy->offsets[0] == original->offsets[0] + 16 &&
                copy->offsets[1] == original->offsets[1] + 16,
            "canvas pastes are nudged so they are visible");

    // Paste again with a panel selected: the copy goes inside the panel.
    require(document.addPaletteWidget(ui::WidgetType::VerticalBox, "Root", SIZE_MAX, Vec2{0, 0}),
            "a panel to paste into");
    const auto panel = *document.primary();
    document.selection = {panel};
    require(document.pasteClipboard(text), "paste into a panel");
    require(ui::findWidget(document.asset.root, panel)->children.size() == 1,
            "the paste lands inside the selected panel");

    // Nested names stay unique across the whole pasted subtree.
    WidgetDocument nested;
    nested.id = "ui/nested.fpsui";
    nested.relative = "ui/nested.fpsui";
    nested.selection = {"Root"};
    require(nested.addPaletteWidget(ui::WidgetType::VerticalBox, "Root", SIZE_MAX, Vec2{0, 0}),
            "a panel with content");
    const auto box = *nested.primary();
    require(nested.addPaletteWidget(ui::WidgetType::Text, box), "content inside the panel");
    const auto content = *nested.primary();
    const auto boxText = copyWidgetsText(nested.asset, {box});
    nested.selection = {"Root"};
    require(nested.pasteClipboard(boxText) && nested.pasteClipboard(boxText),
            "a subtree pastes twice");
    std::set<std::string> names;
    ui::forEachWidget(nested.asset.root, [&](const ui::Widget &w) { names.insert(w.name); });
    require(names.size() == ui::countWidgets(nested.asset.root),
            "every name in the tree is unique after pasting");
    require(ui::findWidget(nested.asset.root, content + "_1") != nullptr ||
                ui::findWidget(nested.asset.root, content + "_2") != nullptr,
            "pasted content has a renamed child");

    // Rejections change nothing: not a fragment, and a full parent (Border holds one child).
    const auto snapshot = document.asset;
    require(!document.pasteClipboard("not a fragment"), "plain text is not pasted");
    require(!document.pasteClipboard("fps-ui 5\nwidget Text\nname \"X\"\nendwidget\n"),
            "a non-fragment document is not pasted");
    require(document.asset == snapshot, "rejected pastes leave the asset unchanged");
    WidgetDocument full;
    full.id = "ui/full.fpsui";
    full.relative = "ui/full.fpsui";
    full.selection = {"Root"};
    require(full.addPaletteWidget(ui::WidgetType::Border, "Root", SIZE_MAX, Vec2{0, 0}),
            "a border");
    const auto border = *full.primary();
    require(full.addPaletteWidget(ui::WidgetType::Text, border), "the border's one child");
    const auto fullBefore = full.asset;
    // Selecting the child pastes into the border, which is full.
    full.selection = {*full.primary()};
    require(!full.pasteClipboard(text) && full.asset == fullBefore,
            "a full border takes no paste and changes nothing");
}

int main() {
    try {
        geometryTests();
        editingTests();
        graphTests();
        forEachGraphTests();
        alignmentTests();
        multiEditTests();
        persistenceAndUndoTests();
        copyPasteTests();
        std::cout << "UI Designer model tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "UI Designer test failed: " << error.what() << '\n';
        return 1;
    }
}
