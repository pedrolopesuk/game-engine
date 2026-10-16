#include "engine/ui/ui-runtime-internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fps::ui {

std::string_view inputModeName(InputMode mode) noexcept {
    switch (mode) {
    case InputMode::GameOnly:
        return "GameOnly";
    case InputMode::UiOnly:
        return "UIOnly";
    case InputMode::GameAndUi:
        return "GameAndUI";
    }
    return "GameOnly";
}

std::optional<InputMode> parseInputMode(std::string_view name) noexcept {
    for (const auto mode : {InputMode::GameOnly, InputMode::UiOnly, InputMode::GameAndUi})
        if (inputModeName(mode) == name)
            return mode;
    return std::nullopt;
}

std::string displayString(const script::Value &value) {
    return script::toString(value);
}

float comboItemHeight(const WidgetProps &props) {
    return props.fontSize * 1.25f + comboItemPadding;
}

Rect comboPopupRect(const LayoutNode &node, Vec2 viewport) {
    const float height =
        comboItemHeight(node.props) * static_cast<float>(node.props.options.size()) +
        comboPopupPadding * 2;
    Rect rect{node.rect.x, node.rect.bottom() + 4, node.rect.w, height};
    if (rect.bottom() > viewport.y && node.rect.y - 4 - height >= 0)
        rect.y = node.rect.y - 4 - height;
    return rect;
}

UiManager::UiManager() : fontPtr(std::make_shared<UiFont>()) {}
UiManager::~UiManager() = default;

void UiManager::setFont(std::shared_ptr<UiFont> font) {
    fontPtr = font ? std::move(font) : std::make_shared<UiFont>();
}

UiManager::Instance *UiManager::find(const std::string &handle) const {
    const auto found = instances.find(handle);
    return found == instances.end() ? nullptr : found->second.get();
}

void UiManager::note(const std::string &message) {
    if (messages.size() < 256)
        messages.push_back(message);
}

// ---- UI styles (ADR 0063, part 8) -------------------------------------------------------------

const std::optional<UiStyle> &UiManager::styleFor(const std::string &path) {
    if (const auto found = styleCache.find(path); found != styleCache.end())
        return found->second;
    std::optional<UiStyle> parsed;
    if (!styleLoader) {
        note(path + ": no style loader; the UI style is ignored");
    } else if (const auto text = styleLoader(path)) {
        try {
            parsed = parseUiStyle(*text);
        } catch (const std::exception &error) {
            note(path + ": " + error.what());
        }
    } else {
        note(path + ": UI style not found; the widget keeps its own colours");
    }
    return styleCache.emplace(path, std::move(parsed)).first->second;
}

void UiManager::applyStyles(LayoutTree &tree) {
    for (auto &node : tree.nodes) {
        auto &p = node.props;
        if (p.type == WidgetType::Text) {
            // Labels take only the style they name: the project default is for buttons, so text
            // that names no style keeps its authored colour and size.
            if (p.style.empty())
                continue;
            const auto &style = styleFor(p.style);
            if (!style)
                continue;
            ResolvedStyle fallback;
            fallback.foreground = p.color;
            fallback.fontSize = p.fontSize;
            const auto normal = resolveUiStyle(*style, StyleState::Normal, fallback);
            p.color = normal.foreground;
            p.fontSize = normal.fontSize;
            continue;
        }
        if (p.type != WidgetType::Button)
            continue;
        const std::string &path = p.style.empty() ? defaultStyle : p.style;
        if (path.empty())
            continue;
        const auto &style = styleFor(path);
        if (!style)
            continue;
        // A state the style does not set keeps the widget's own colour for that state.
        const auto resolve = [&](StyleState state, const Color &own) {
            ResolvedStyle fallback;
            fallback.background = own;
            return resolveUiStyle(*style, state, fallback);
        };
        const auto normal = resolve(StyleState::Normal, p.normalColor);
        p.normalColor = normal.background;
        p.hoveredColor = resolve(StyleState::Hovered, p.hoveredColor).background;
        p.pressedColor = resolve(StyleState::Pressed, p.pressedColor).background;
        p.disabledColor = resolve(StyleState::Disabled, p.disabledColor).background;
        if (style->cornerRadius)
            p.cornerRadius = normal.cornerRadius;
        if (style->padding)
            p.padding = normal.padding;
    }
}

// ---- Widgets --------------------------------------------------------------------------------

Widget UiManager::expandedRoot(const UiAsset &asset, const std::string &assetPath) {
    // Without a loader every User Widget reports a missing asset and stays empty.
    const UserWidgetLoader load =
        userWidgetLoader
            ? userWidgetLoader
            : UserWidgetLoader([](const std::string &) { return std::optional<UiAsset>{}; });
    std::vector<std::string> errors;
    auto root = expandUserWidgets(asset.root, load, assetPath, errors);
    for (const auto &error : errors)
        note(error);
    return root;
}

namespace {
// The items of a list's script array as display text; empty when the variable is missing or is
// not an array (a list with no data shows no rows).
std::vector<std::string> listItems(const UiManager::Instance &instance,
                                   const std::string &variable) {
    std::vector<std::string> items;
    if (variable.empty() || !instance.graph)
        return items;
    const auto &variables = instance.graph->variables();
    const auto found = variables.find(variable);
    if (found == variables.end())
        return items;
    const auto *array = std::get_if<script::ArrayHandle>(&found->second);
    if (!array)
        return items;
    for (const auto &item : script::arrayItems(*array))
        items.push_back(script::toString(item));
    return items;
}

// Calls `visit` for every List View and Tile View in the tree, parents first.
template <typename Visit> void forEachList(Widget &widget, const Visit &visit) {
    if (isListWidget(widget.type))
        visit(widget);
    for (auto &child : widget.children)
        forEachList(child, visit);
}

bool containsList(const Widget &widget) {
    if (isListWidget(widget.type))
        return true;
    return std::any_of(widget.children.begin(), widget.children.end(),
                       [](const Widget &child) { return containsList(child); });
}
} // namespace

void UiManager::refreshLists(Instance &instance) {
    if (!containsList(instance.base))
        return;
    Widget materialized = instance.base;
    std::string signature;
    std::map<std::string, std::pair<std::size_t, std::size_t>> windows; // name -> (first, count)
    forEachList(materialized, [&](Widget &list) {
        const auto items = listItems(instance, list.itemsVariable);
        // The entry gets `Index` only when it exposes one, so an entry without it stays quiet.
        const auto entry = userWidgetLoader ? userWidgetLoader(list.entryWidget) : std::nullopt;
        const bool exposesIndex = entry && std::any_of(entry->exposed.begin(), entry->exposed.end(),
                                                       [](const std::string &exposure) {
                                                           return exposure.rfind("Index=", 0) == 0;
                                                       });
        // The viewport is last frame's size of the list (its authored size before the first one).
        Vec2 size{list.desiredSize[0], list.desiredSize[1]};
        if (const int index = instance.tree.find(list.name); index >= 0) {
            const auto &rect = instance.tree.nodes[static_cast<std::size_t>(index)].rect;
            size = {rect.w, rect.h};
        }
        const auto metrics = listMetricsOf(list);
        const float viewport = metrics.vertical ? size.y : size.x;
        const auto offset = instance.scrollOffsets.find(list.name);
        const auto window =
            listWindow(items.size(), metrics,
                       offset == instance.scrollOffsets.end() ? 0 : offset->second, viewport);
        windows[list.name] = {window.first, items.size()};
        const auto selected = instance.listSelection.find(list.name);
        signature +=
            list.name + '|' + std::to_string(window.first) + '|' + std::to_string(window.last) +
            '|' + std::to_string(items.size()) + '|' +
            std::to_string(selected == instance.listSelection.end() ? SIZE_MAX : selected->second) +
            '|' + std::to_string(static_cast<int>(size.x)) + 'x' +
            std::to_string(static_cast<int>(size.y)) + ';';
        list.children.clear();
        for (std::size_t i = window.first; i < window.last; ++i) {
            Widget row;
            row.type = WidgetType::UserWidget;
            row.name = list.name + "_row" + std::to_string(i);
            row.userAsset = list.entryWidget;
            row.exposedValues = {"Item=" + items[i]};
            if (exposesIndex)
                row.exposedValues.push_back("Index=" + std::to_string(i));
            signature += items[i] + '\n';
            list.children.push_back(std::move(row));
        }
    });
    if (signature == instance.rowSignature)
        return;
    const UserWidgetLoader load =
        userWidgetLoader
            ? userWidgetLoader
            : UserWidgetLoader([](const std::string &) { return std::optional<UiAsset>{}; });
    std::vector<std::string> errors;
    const Widget expanded = expandUserWidgets(materialized, load, instance.assetPath, errors);
    for (const auto &error : errors)
        note(error);
    instance.rowSignature = signature;
    instance.tree = buildTree(expanded);
    applyStyles(instance.tree);
    for (auto &node : instance.tree.nodes)
        if (isListWidget(node.props.type)) {
            const auto window = windows.find(node.props.name);
            if (window != windows.end()) {
                node.listFirst = window->second.first;
                node.listCount = window->second.second;
            }
        }
}

void UiManager::selectListItem(Instance &instance, int hitNode, float x, float y) {
    // Walk up from the pressed widget to the list that holds it.
    int list = hitNode;
    while (list >= 0 &&
           !isListWidget(instance.tree.nodes[static_cast<std::size_t>(list)].props.type))
        list = instance.tree.nodes[static_cast<std::size_t>(list)].parent;
    if (list < 0)
        return;
    const auto &node = instance.tree.nodes[static_cast<std::size_t>(list)];
    const auto metrics = listMetricsOf(node.props);
    const bool vertical = metrics.vertical;
    const float crossExtent = vertical ? node.rect.w : node.rect.h;
    const float main = (vertical ? y - node.rect.y : x - node.rect.x) + node.scrollOffset;
    const float cross = vertical ? x - node.rect.x : y - node.rect.y;
    const std::size_t index = listItemAt(main, cross, node.listCount, metrics, crossExtent);
    if (index >= node.listCount)
        return;
    instance.listSelection[node.props.name] = index;
    instance.rowSignature.clear(); // the selection is part of the rows' signature
    dispatch(instance, list, "OnSelectionChanged", {static_cast<std::int64_t>(index)});
}

std::string UiManager::create(const UiAsset &asset, const std::string &assetPath) {
    auto instance = std::make_unique<Instance>();
    instance->handle = "W" + std::to_string(nextHandle++);
    instance->assetPath = assetPath;
    instance->asset = asset;
    instance->base = expandedRoot(asset, assetPath);
    instance->tree = buildTree(instance->base);
    applyStyles(instance->tree);
    if (!asset.graph.empty()) {
        if (!graphLoader) {
            note(assetPath + ": no graph loader; graph '" + asset.graph + "' is not running");
        } else if (const auto text = graphLoader(asset.graph)) {
            try {
                const auto graph = script::deserialize(*text);
                auto bindings = bindingsFactory ? bindingsFactory() : script::Bindings{};
                auto program = script::compile(graph, bindings);
                if (!program.valid()) {
                    for (const auto &diagnostic : program.diagnostics)
                        if (!diagnostic.warning) {
                            note(assetPath + ": graph " + asset.graph + " node " +
                                 std::to_string(diagnostic.nodeId) + ": " + diagnostic.message);
                            break;
                        }
                } else {
                    instance->graph = std::make_unique<script::Instance>(
                        std::move(program), script::Limits{}, std::move(bindings));
                }
            } catch (const std::exception &error) {
                note(assetPath + ": graph " + asset.graph + ": " + error.what());
            }
        } else {
            note(assetPath + ": graph '" + asset.graph + "' could not be loaded");
        }
    }
    const auto handle = instance->handle;
    auto &stored = *instances.emplace(handle, std::move(instance)).first->second;
    dispatchRaw(stored, "Construct", {});
    return handle;
}

bool UiManager::replaceAsset(const std::string &handle, const UiAsset &asset) {
    auto *instance = find(handle);
    if (!instance)
        return false;
    instance->asset = asset;
    instance->base = expandedRoot(asset, instance->assetPath);
    instance->rowSignature.clear();
    instance->tree = buildTree(instance->base);
    applyStyles(instance->tree);
    return true;
}

int UiManager::reloadAsset(const std::string &path, const UiAsset &asset) {
    int rebuilt = 0;
    for (const auto &[handle, instance] : instances) {
        if (instance->assetPath == path) {
            replaceAsset(handle, asset);
            ++rebuilt;
            continue;
        }
        const auto uses = references(instance->asset);
        const bool nests = std::any_of(uses.begin(), uses.end(),
                                       [&](const auto &use) { return use.first == path; });
        if (nests) {
            const UiAsset current = instance->asset; // a copy: replaceAsset assigns the asset
            replaceAsset(handle, current);
            ++rebuilt;
        }
    }
    return rebuilt;
}

bool UiManager::addToViewport(const std::string &handle, int zOrder) {
    auto *instance = find(handle);
    if (!instance)
        return false;
    instance->zOrder = zOrder;
    if (!instance->inViewport) {
        instance->inViewport = true;
        instance->stamp = nextOrder++;
        order.push_back(handle);
    }
    std::stable_sort(order.begin(), order.end(), [&](const std::string &a, const std::string &b) {
        const auto *left = find(a);
        const auto *right = find(b);
        if (left->zOrder != right->zOrder)
            return left->zOrder < right->zOrder;
        return left->stamp < right->stamp;
    });
    return true;
}

bool UiManager::removeFromParent(const std::string &handle) {
    auto *instance = find(handle);
    if (!instance || !instance->inViewport)
        return false;
    instance->inViewport = false;
    std::erase(order, handle);
    if (hoverHandle == handle) {
        hoverHandle.clear();
        hoverNode = -1;
    }
    if (pressedHandle == handle) {
        pressedHandle.clear();
        pressedNode = -1;
    }
    if (focusHandle == handle) {
        focusHandle.clear();
        focusNode = -1;
    }
    if (popupHandle == handle)
        closePopup();
    dispatchRaw(*instance, "Destruct", {});
    return true;
}

void UiManager::destroy(const std::string &handle) {
    if (!find(handle))
        return;
    (void)removeFromParent(handle);
    pendingDestroy.push_back(handle);
}

void UiManager::flushDestroy() {
    for (const auto &handle : pendingDestroy)
        instances.erase(handle);
    pendingDestroy.clear();
}

bool UiManager::exists(const std::string &handle) const {
    return find(handle) != nullptr;
}

bool UiManager::inViewport(const std::string &handle) const {
    const auto *instance = find(handle);
    return instance && instance->inViewport;
}

std::vector<std::string> UiManager::viewportHandles() const {
    return order;
}

const std::string &UiManager::assetPathOf(const std::string &handle) const {
    static const std::string empty;
    const auto *instance = find(handle);
    return instance ? instance->assetPath : empty;
}

// ---- Properties -----------------------------------------------------------------------------

namespace {
LayoutNode *nodeNamed(UiManager::Instance *instance, const std::string &widget) {
    if (!instance)
        return nullptr;
    const int index = instance->tree.find(widget);
    return index < 0 ? nullptr : &instance->tree.nodes[static_cast<std::size_t>(index)];
}

// Scroll Box offsets live in the instance (by name) so they survive relayout; the layout clamps
// them and the clamped value is stored back every frame. List views keep theirs the same way.
void applyScrollOffsets(UiManager::Instance &instance) {
    for (auto &node : instance.tree.nodes)
        if (node.props.type == WidgetType::ScrollBox || isListWidget(node.props.type)) {
            const auto it = instance.scrollOffsets.find(node.props.name);
            node.scrollOffset = it == instance.scrollOffsets.end() ? 0 : it->second;
        }
}

void storeScrollOffsets(UiManager::Instance &instance) {
    for (const auto &node : instance.tree.nodes)
        if (node.props.type == WidgetType::ScrollBox || isListWidget(node.props.type))
            instance.scrollOffsets[node.props.name] = node.scrollOffset;
}

// Thumb geometry of a Scroll Box in layout units; `travel` is how far the thumb moves and
// `maxOffset` the offset range. False when the content does not overflow.
bool scrollThumb(const LayoutNode &node, Rect &thumb, float &travel, float &maxOffset) {
    const auto &p = node.props;
    const float viewport = p.scrollVertical ? node.rect.h : node.rect.w;
    maxOffset = node.scrollExtent - viewport;
    if (maxOffset <= 0 || node.scrollExtent <= 0 || p.scrollBarThickness <= 0)
        return false;
    const float length = p.scrollVertical ? node.rect.h : node.rect.w;
    const float thumbLength =
        std::clamp(length * viewport / node.scrollExtent, std::min(length, 24.0f), length);
    travel = length - thumbLength;
    const float position = travel * std::clamp(node.scrollOffset / maxOffset, 0.0f, 1.0f);
    const float slack = std::max(p.scrollBarThickness, 12.0f); // easier to grab than to see
    thumb = p.scrollVertical
                ? Rect{node.rect.right() - slack, node.rect.y + position, slack, thumbLength}
                : Rect{node.rect.x + position, node.rect.bottom() - slack, thumbLength, slack};
    return true;
}

// Moves the nearest Scroll Box ancestor of `node` just far enough to show it (focus navigation).
void scrollIntoView(UiManager::Instance &instance, int node) {
    const auto &nodes = instance.tree.nodes;
    int child = node;
    for (int parent = nodes[static_cast<std::size_t>(child)].parent; parent >= 0;
         child = parent, parent = nodes[static_cast<std::size_t>(child)].parent) {
        const auto &box = nodes[static_cast<std::size_t>(parent)];
        if (box.props.type != WidgetType::ScrollBox)
            continue;
        const Rect &item = nodes[static_cast<std::size_t>(child)].rect;
        float delta = 0;
        if (box.props.scrollVertical) {
            if (item.y < box.rect.y)
                delta = item.y - box.rect.y;
            else if (item.bottom() > box.rect.bottom())
                delta = item.bottom() - box.rect.bottom();
        } else {
            if (item.x < box.rect.x)
                delta = item.x - box.rect.x;
            else if (item.right() > box.rect.right())
                delta = item.right() - box.rect.right();
        }
        if (delta != 0)
            instance.scrollOffsets[box.props.name] = box.scrollOffset + delta;
        return;
    }
}
} // namespace

bool UiManager::setText(const std::string &handle, const std::string &widget,
                        const std::string &text) {
    auto *node = nodeNamed(find(handle), widget);
    if (!node)
        return false;
    node->props.text = text;
    node->displayText = text;
    return true;
}

bool UiManager::setVisibility(const std::string &handle, const std::string &widget,
                              Visibility value) {
    auto *node = nodeNamed(find(handle), widget);
    if (!node)
        return false;
    node->props.visibility = value;
    return true;
}

bool UiManager::setEnabled(const std::string &handle, const std::string &widget, bool enabled) {
    auto *node = nodeNamed(find(handle), widget);
    if (!node)
        return false;
    node->props.enabled = enabled;
    return true;
}

bool UiManager::setValue(const std::string &handle, const std::string &widget, float value) {
    auto *node = nodeNamed(find(handle), widget);
    if (!node ||
        (node->props.type != WidgetType::Slider && node->props.type != WidgetType::ProgressBar))
        return false;
    node->props.value = node->props.type == WidgetType::Slider
                            ? std::clamp(value, node->props.minValue, node->props.maxValue)
                            : std::clamp(value, 0.0f, 1.0f);
    return true;
}

bool UiManager::setChecked(const std::string &handle, const std::string &widget, bool checked) {
    auto *node = nodeNamed(find(handle), widget);
    if (!node || node->props.type != WidgetType::CheckBox)
        return false;
    node->props.checked = checked;
    return true;
}

bool UiManager::setSelectedIndex(const std::string &handle, const std::string &widget, int index) {
    auto *node = nodeNamed(find(handle), widget);
    if (node && node->props.type == WidgetType::WidgetSwitcher) {
        // The active child index of a Widget Switcher (clamped to its children).
        const int last = static_cast<int>(node->children.size()) - 1;
        node->props.selectedIndex = std::clamp(index, 0, std::max(0, last));
        return true;
    }
    if (!node || node->props.type != WidgetType::ComboBox || node->props.options.empty())
        return false;
    node->props.selectedIndex =
        std::clamp(index, 0, static_cast<int>(node->props.options.size()) - 1);
    return true;
}

std::optional<std::string> UiManager::text(const std::string &handle,
                                           const std::string &widget) const {
    const auto *node = nodeNamed(find(handle), widget);
    return node ? std::optional<std::string>(node->displayText) : std::nullopt;
}

std::optional<WidgetProps> UiManager::widgetProps(const std::string &handle,
                                                  const std::string &widget) const {
    const auto *node = nodeNamed(find(handle), widget);
    return node ? std::optional<WidgetProps>(node->props) : std::nullopt;
}

std::optional<float> UiManager::value(const std::string &handle, const std::string &widget) const {
    const auto *node = nodeNamed(find(handle), widget);
    return node ? std::optional<float>(node->props.value) : std::nullopt;
}

std::optional<bool> UiManager::checked(const std::string &handle, const std::string &widget) const {
    const auto *node = nodeNamed(find(handle), widget);
    return node ? std::optional<bool>(node->props.checked) : std::nullopt;
}

std::optional<int> UiManager::selectedIndex(const std::string &handle,
                                            const std::string &widget) const {
    const auto *node = nodeNamed(find(handle), widget);
    return node ? std::optional<int>(node->props.selectedIndex) : std::nullopt;
}

std::optional<Visibility> UiManager::visibility(const std::string &handle,
                                                const std::string &widget) const {
    const auto *node = nodeNamed(find(handle), widget);
    return node ? std::optional<Visibility>(node->props.visibility) : std::nullopt;
}

std::optional<Rect> UiManager::widgetRect(const std::string &handle,
                                          const std::string &widget) const {
    const auto *instance = find(handle);
    const auto *node = nodeNamed(const_cast<Instance *>(instance), widget);
    if (!node)
        return std::nullopt;
    const float s = instance->scale;
    return Rect{node->rect.x * s, node->rect.y * s, node->rect.w * s, node->rect.h * s};
}

std::string UiManager::pick(const std::string &handle, float x, float y) const {
    const auto *instance = find(handle);
    if (!instance || instance->tree.nodes.empty())
        return {};
    const int hit = pickWidget(instance->tree, x / instance->scale, y / instance->scale);
    return hit < 0 ? std::string() : instance->tree.nodes[static_cast<std::size_t>(hit)].props.name;
}

float UiManager::scaleOf(const std::string &handle) const {
    const auto *instance = find(handle);
    return instance ? instance->scale : 1.0f;
}

std::string UiManager::focusedWidget() const {
    const auto *instance = find(focusHandle);
    if (!instance || focusNode < 0 ||
        static_cast<std::size_t>(focusNode) >= instance->tree.nodes.size())
        return {};
    return instance->tree.nodes[static_cast<std::size_t>(focusNode)].props.name;
}

// ---- Variables and bindings -----------------------------------------------------------------

void UiManager::setGlobal(const std::string &name, script::Value value) {
    globals[name] = std::move(value);
}

const script::Value *UiManager::global(const std::string &name) const {
    const auto found = globals.find(name);
    return found == globals.end() ? nullptr : &found->second;
}

std::string UiManager::interpolate(const std::string &handle, const std::string &format) const {
    if (format.find('{') == std::string::npos)
        return format;
    const auto *instance = find(handle);
    std::string result;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '{') {
            result += format[i];
            continue;
        }
        const auto close = format.find('}', i);
        if (close == std::string::npos) {
            result += format.substr(i);
            break;
        }
        const auto name = format.substr(i + 1, close - i - 1);
        const script::Value *found = nullptr;
        if (instance && instance->graph) {
            const auto &variables = instance->graph->variables();
            if (const auto variable = variables.find(name); variable != variables.end())
                found = &variable->second;
        }
        if (!found)
            found = global(name);
        if (found)
            result += displayString(*found);
        i = close;
    }
    return result;
}

void UiManager::applyBindings(Instance &instance) {
    const auto resolve = [&](const std::string &name) -> const script::Value * {
        if (instance.graph) {
            const auto &variables = instance.graph->variables();
            if (const auto variable = variables.find(name); variable != variables.end())
                return &variable->second;
        }
        return global(name);
    };
    for (std::size_t index = 0; index < instance.tree.nodes.size(); ++index) {
        auto &node = instance.tree.nodes[index];
        auto &p = node.props;
        if (p.type == WidgetType::Text || p.type == WidgetType::CheckBox)
            node.displayText = interpolate(instance.handle, p.text);
        const bool interacting =
            static_cast<int>(index) == pressedNode && instance.handle == pressedHandle;
        for (const auto &binding : p.bindings) {
            const auto equals = binding.find('=');
            if (equals == std::string::npos)
                continue;
            const auto property = binding.substr(0, equals);
            const auto *value = resolve(binding.substr(equals + 1));
            if (!value)
                continue;
            if (property == "visibility") {
                if (const auto *name = std::get_if<std::string>(value);
                    name && parseVisibility(*name))
                    p.visibility = *parseVisibility(*name);
                else
                    p.visibility =
                        script::toBool(*value) ? Visibility::Visible : Visibility::Collapsed;
            } else if (property == "enabled") {
                p.enabled = script::toBool(*value);
            } else if (property == "opacity") {
                // Render opacity 0..1 (ADR 0067: the death screen's fade to black).
                p.renderOpacity =
                    std::clamp(static_cast<float>(script::toDouble(*value)), 0.f, 1.f);
            } else if (property == "checked" && p.type == WidgetType::CheckBox) {
                if (!interacting)
                    p.checked = script::toBool(*value);
            } else if ((property == "percent" && p.type == WidgetType::ProgressBar) ||
                       (property == "value" && p.type == WidgetType::Slider)) {
                if (!interacting) {
                    const float number = static_cast<float>(script::toDouble(*value));
                    p.value = p.type == WidgetType::ProgressBar
                                  ? std::clamp(number, 0.0f, 1.0f)
                                  : std::clamp(number, p.minValue, p.maxValue);
                }
            } else if (property == "selected" && p.type == WidgetType::ComboBox &&
                       !p.options.empty() &&
                       !(&instance == find(popupHandle) && static_cast<int>(index) == popupNode)) {
                if (const auto *label = std::get_if<std::string>(value)) {
                    const auto option = std::find(p.options.begin(), p.options.end(), *label);
                    if (option != p.options.end())
                        p.selectedIndex = static_cast<int>(option - p.options.begin());
                } else {
                    p.selectedIndex = std::clamp(static_cast<int>(script::toInteger(*value)), 0,
                                                 static_cast<int>(p.options.size()) - 1);
                }
            }
        }
    }
}

// ---- Events ---------------------------------------------------------------------------------

std::string UiManager::resolveHandle(const std::string &handle) const {
    return handle == "Self" && !currentHandle.empty() ? currentHandle : handle;
}

void UiManager::dispatchRaw(Instance &instance, const std::string &event,
                            std::vector<script::Value> arguments) {
    UiEventRecord record{instance.handle, event, arguments, false};
    const auto outerHandle = currentHandle;
    currentHandle = instance.handle;
    if (instance.graph) {
        record.handled = instance.graph->emit(event, arguments);
        const auto &lines = instance.graph->logs();
        for (; instance.logCursor < lines.size(); ++instance.logCursor)
            if (logLines.size() < 256)
                logLines.push_back(lines[instance.logCursor]);
        if (!instance.graph->failure().empty() && !instance.failureReported) {
            instance.failureReported = true;
            note(instance.assetPath + ": event " + event + ": " + instance.graph->failure());
        }
    }
    currentHandle = outerHandle;
    if (event != "Tick") {
        if (eventLog.size() >= 256)
            eventLog.erase(eventLog.begin(), eventLog.begin() + 128);
        eventLog.push_back(std::move(record));
    }
}

void UiManager::dispatch(Instance &instance, int node, std::string_view event,
                         std::vector<script::Value> arguments) {
    const auto &name = instance.tree.nodes[static_cast<std::size_t>(node)].props.name;
    dispatchRaw(instance, name + "." + std::string(event), std::move(arguments));
}

bool UiManager::fire(const std::string &handle, const std::string &event,
                     const std::vector<script::Value> &arguments) {
    auto *instance = find(handle);
    if (!instance)
        return false;
    dispatchRaw(*instance, event, arguments);
    return true;
}

void UiManager::broadcast(const std::string &event, const std::vector<script::Value> &arguments) {
    const auto handles = order;
    for (const auto &handle : handles)
        if (auto *instance = find(handle); instance && instance->inViewport)
            dispatchRaw(*instance, event, arguments);
}

// ---- Interaction ----------------------------------------------------------------------------

bool UiManager::capturesNavigation() const {
    if (mode_ == InputMode::GameOnly)
        return false;
    for (const auto &handle : order)
        if (const auto *instance = find(handle);
            instance && !focusableNodes(instance->tree).empty())
            return true;
    return false;
}

void UiManager::closePopup() {
    popupHandle.clear();
    popupNode = -1;
}

void UiManager::changeSlider(Instance &instance, int node, float value) {
    auto &p = instance.tree.nodes[static_cast<std::size_t>(node)].props;
    value = std::clamp(value, p.minValue, p.maxValue);
    if (p.stepSize > 0)
        value = std::clamp(p.minValue + std::round((value - p.minValue) / p.stepSize) * p.stepSize,
                           p.minValue, p.maxValue);
    if (value == p.value)
        return;
    p.value = value;
    dispatch(instance, node, "OnValueChanged", {static_cast<double>(value)});
}

void UiManager::selectOption(Instance &instance, int node, int index) {
    auto &p = instance.tree.nodes[static_cast<std::size_t>(node)].props;
    if (p.options.empty())
        return;
    index = std::clamp(index, 0, static_cast<int>(p.options.size()) - 1);
    if (index == p.selectedIndex)
        return;
    p.selectedIndex = index;
    dispatch(instance, node, "OnSelectionChanged",
             {static_cast<std::int64_t>(index), p.options[static_cast<std::size_t>(index)]});
}

void UiManager::editText(Instance &instance, int node, const UiInputFrame &input) {
    auto &n = instance.tree.nodes[static_cast<std::size_t>(node)];
    auto &p = n.props;
    TextEdit &edit = instance.textEdits[p.name];
    if (edit.text != p.text) { // changed from outside (setText): caret to the end
        edit.text = p.text;
        edit.caret = edit.anchor = p.text.size();
    }
    const auto write = [this](const std::string &value) {
        if (clipboardWrite)
            clipboardWrite(value);
        else
            clipboard = value;
    };
    const auto read = [this]() { return clipboardRead ? clipboardRead() : clipboard; };
    const std::string before = edit.text;
    if (input.selectAll)
        edit.selectAll();
    if (input.copy && edit.hasSelection())
        write(edit.selectedText());
    if (input.cut && edit.hasSelection())
        write(edit.cut());
    if (input.paste)
        edit.insert(read(), static_cast<std::size_t>(std::max(0, p.maxLength)));
    if (!input.typed.empty())
        edit.insert(input.typed, static_cast<std::size_t>(std::max(0, p.maxLength)));
    if (input.backspace)
        edit.backspace();
    if (input.deleteKey)
        edit.deleteForward();
    if (input.left)
        edit.moveLeft(input.shift);
    if (input.right)
        edit.moveRight(input.shift);
    if (input.home)
        edit.home(input.shift);
    if (input.end)
        edit.end(input.shift);
    // Graph events run last and may change the widget, so they use copies.
    const bool changed = edit.text != before;
    const std::string value = edit.text;
    if (changed) {
        p.text = value;
        n.displayText = value;
        dispatch(instance, node, "OnTextChanged", {value});
    }
    if (input.accept)
        dispatch(instance, node, "OnTextCommitted", {value});
}

void UiManager::activate(Instance &instance, int node) {
    auto &p = instance.tree.nodes[static_cast<std::size_t>(node)].props;
    if (!p.enabled)
        return;
    switch (p.type) {
    case WidgetType::Button:
        dispatch(instance, node, "OnClicked", {});
        break;
    case WidgetType::CheckBox:
        p.checked = !p.checked;
        dispatch(instance, node, "OnCheckStateChanged", {p.checked});
        break;
    case WidgetType::ComboBox:
        popupHandle = instance.handle;
        popupNode = node;
        popupHighlight = p.selectedIndex;
        break;
    default:
        break;
    }
}

void UiManager::processInput(Vec2 viewport, const UiInputFrame &input) {
    (void)viewport;
    const bool down = input.pointerDown;
    const bool pressEdge = down && !wasDown;
    const bool releaseEdge = !down && wasDown;
    wasDown = down;

    const bool moved = input.pointerValid && (std::abs(input.pointerX - lastPointerX) > .5f ||
                                              std::abs(input.pointerY - lastPointerY) > .5f);
    if (input.pointerValid) {
        lastPointerX = input.pointerX;
        lastPointerY = input.pointerY;
    }

    // ---- Scroll Box thumb drag: while held, the pointer position sets the offset ----
    if (!scrollDragHandle.empty()) {
        auto *instance = find(scrollDragHandle);
        const LayoutNode *box = instance ? nodeNamed(instance, scrollDragWidget) : nullptr;
        if (!box || !down || !input.pointerValid) {
            scrollDragHandle.clear();
            scrollDragWidget.clear();
        } else {
            Rect thumb;
            float travel = 0, maxOffset = 0;
            if (scrollThumb(*box, thumb, travel, maxOffset) && travel > 0) {
                const float pointer = box->props.scrollVertical ? input.pointerY / instance->scale
                                                                : input.pointerX / instance->scale;
                instance->scrollOffsets[scrollDragWidget] =
                    scrollDragStartOffset + (pointer - scrollDragPointer) * maxOffset / travel;
            }
            return; // the drag owns the pointer; nothing else reacts until release
        }
    }
    if (pressEdge && input.pointerValid && scrollDragHandle.empty()) {
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            auto *instance = find(*it);
            if (!instance || !instance->inViewport)
                continue;
            const float px = input.pointerX / instance->scale,
                        py = input.pointerY / instance->scale;
            bool grabbed = false;
            for (const auto &node : instance->tree.nodes) {
                if (node.props.type != WidgetType::ScrollBox || !node.shown)
                    continue;
                Rect thumb;
                float travel = 0, maxOffset = 0;
                if (scrollThumb(node, thumb, travel, maxOffset) && thumb.contains(px, py)) {
                    scrollDragHandle = instance->handle;
                    scrollDragWidget = node.props.name;
                    scrollDragPointer = node.props.scrollVertical ? py : px;
                    scrollDragStartOffset = node.scrollOffset;
                    grabbed = true;
                    break;
                }
            }
            if (grabbed)
                return;
            if (pickWidget(instance->tree, px, py) >= 0)
                break;
        }
    }

    // ---- Mouse wheel scrolls the Scroll Box under the pointer (the topmost widget decides) ----
    if (input.wheel != 0 && input.pointerValid) {
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            auto *instance = find(*it);
            if (!instance || !instance->inViewport)
                continue;
            const int hit = pickWidget(instance->tree, input.pointerX / instance->scale,
                                       input.pointerY / instance->scale);
            if (hit < 0)
                continue;
            for (int n = hit; n >= 0;
                 n = instance->tree.nodes[static_cast<std::size_t>(n)].parent) {
                const auto &box = instance->tree.nodes[static_cast<std::size_t>(n)];
                if (box.props.type == WidgetType::ScrollBox || isListWidget(box.props.type)) {
                    instance->scrollOffsets[box.props.name] =
                        box.scrollOffset - input.wheel * box.props.scrollStep;
                    break;
                }
            }
            break;
        }
    }

    // ---- Pointer target ----
    std::string targetHandle;
    int targetNode = -1;
    bool overPopup = false;
    int popupItem = -1;
    if (input.pointerValid) {
        if (auto *popup = find(popupHandle); popup && popupNode >= 0) {
            const float px = input.pointerX / popup->scale, py = input.pointerY / popup->scale;
            const auto &combo = popup->tree.nodes[static_cast<std::size_t>(popupNode)];
            const auto rect = comboPopupRect(combo, popup->layoutViewport);
            if (rect.contains(px, py)) {
                overPopup = true;
                popupItem = std::clamp(static_cast<int>((py - rect.y - comboPopupPadding) /
                                                        comboItemHeight(combo.props)),
                                       0, static_cast<int>(combo.props.options.size()) - 1);
            }
        }
        if (!overPopup)
            for (auto it = order.rbegin(); it != order.rend(); ++it) {
                auto *instance = find(*it);
                if (!instance || !instance->inViewport)
                    continue;
                const int hit = hitTest(instance->tree, input.pointerX / instance->scale,
                                        input.pointerY / instance->scale, true);
                if (hit >= 0) {
                    targetHandle = instance->handle;
                    targetNode = hit;
                    break;
                }
            }
    }
    overUi = overPopup || targetNode >= 0;
    if (overPopup)
        popupHighlight = popupItem;

    // Hover enter/leave.
    if (targetHandle != hoverHandle || targetNode != hoverNode) {
        if (auto *old = find(hoverHandle);
            old && hoverNode >= 0 && static_cast<std::size_t>(hoverNode) < old->tree.nodes.size())
            dispatch(*old, hoverNode, "OnUnhovered", {});
        hoverHandle = targetHandle;
        hoverNode = targetNode;
        if (auto *now = find(hoverHandle); now && hoverNode >= 0)
            dispatch(*now, hoverNode, "OnHovered", {});
    }
    if (moved && targetNode >= 0 && pressedHandle.empty()) {
        focusHandle = targetHandle;
        focusNode = targetNode;
        focusVisible = false;
    }

    // ---- Pointer buttons ----
    if (pressEdge && input.pointerValid) {
        if (popupNode >= 0) {
            if (overPopup) {
                if (auto *popup = find(popupHandle))
                    selectOption(*popup, popupNode, popupItem);
            }
            closePopup();
        } else if (targetNode >= 0) {
            auto *instance = find(targetHandle);
            auto &p = instance->tree.nodes[static_cast<std::size_t>(targetNode)].props;
            if (p.enabled) {
                pressedHandle = targetHandle;
                pressedNode = targetNode;
                focusHandle = targetHandle;
                focusNode = targetNode;
                focusVisible = false;
                if (p.type == WidgetType::ComboBox)
                    activate(*instance, targetNode);
                selectListItem(*instance, targetNode, input.pointerX / instance->scale,
                               input.pointerY / instance->scale);
                if (p.type == WidgetType::EditableText || p.type == WidgetType::EditableTextBox) {
                    // Click-to-place: the caret goes to the code point boundary nearest the press.
                    const auto &box = instance->tree.nodes[static_cast<std::size_t>(targetNode)];
                    const float scale = instance->scale;
                    const float left =
                        box.rect.x * scale +
                        (p.type == WidgetType::EditableTextBox ? p.padding[0] * scale : 0);
                    const int px = UiFont::clampPixelSize(p.fontSize * scale);
                    const float local = input.pointerX - left;
                    std::size_t best = p.text.size();
                    float bestDistance = std::numeric_limits<float>::max();
                    for (std::size_t i = 0; i <= p.text.size(); ++i) {
                        if (i < p.text.size() &&
                            (static_cast<unsigned char>(p.text[i]) & 0xC0) == 0x80)
                            continue;
                        const float distance =
                            std::abs(fontPtr->measure(p.text.substr(0, i), px) - local);
                        if (distance < bestDistance) {
                            bestDistance = distance;
                            best = i;
                        }
                    }
                    auto &edit = instance->textEdits[p.name];
                    edit.text = p.text;
                    edit.caret = edit.anchor = best;
                }
            }
        }
    }
    if (auto *instance = find(pressedHandle);
        instance && pressedNode >= 0 &&
        static_cast<std::size_t>(pressedNode) < instance->tree.nodes.size()) {
        const auto &node = instance->tree.nodes[static_cast<std::size_t>(pressedNode)];
        if (node.props.type == WidgetType::Slider && down && input.pointerValid) {
            const float r = sliderHandleRadius;
            const float span = std::max(1.0f, node.rect.w - 2 * r);
            const float t =
                std::clamp((input.pointerX / instance->scale - node.rect.x - r) / span, 0.0f, 1.0f);
            changeSlider(*instance, pressedNode,
                         node.props.minValue + t * (node.props.maxValue - node.props.minValue));
        }
    }
    if (releaseEdge || (!down && !pressedHandle.empty())) {
        if (auto *instance = find(pressedHandle);
            instance && pressedNode >= 0 &&
            static_cast<std::size_t>(pressedNode) < instance->tree.nodes.size()) {
            const auto type =
                instance->tree.nodes[static_cast<std::size_t>(pressedNode)].props.type;
            if (pressedHandle == hoverHandle && pressedNode == hoverNode &&
                (type == WidgetType::Button || type == WidgetType::CheckBox))
                activate(*instance, pressedNode);
        }
        pressedHandle.clear();
        pressedNode = -1;
    }

    // ---- Keyboard / gamepad navigation ----
    const bool textKeys = !input.typed.empty() || input.backspace || input.deleteKey ||
                          input.home || input.end || input.selectAll || input.copy || input.cut ||
                          input.paste;
    const bool anyNav = input.up || input.down || input.left || input.right || input.accept ||
                        input.back || textKeys;
    if (!anyNav)
        return;
    focusVisible = true;
    if (popupNode >= 0) {
        auto *popup = find(popupHandle);
        if (!popup) {
            closePopup();
            return;
        }
        const int count = static_cast<int>(
            popup->tree.nodes[static_cast<std::size_t>(popupNode)].props.options.size());
        if (input.up)
            popupHighlight = std::max(0, popupHighlight - 1);
        if (input.down)
            popupHighlight = std::min(count - 1, popupHighlight + 1);
        if (input.accept) {
            selectOption(*popup, popupNode, popupHighlight);
            closePopup();
        }
        if (input.back)
            closePopup();
        return;
    }
    auto *focused = find(focusHandle);
    if (!focused || !focused->inViewport || focusNode < 0 ||
        static_cast<std::size_t>(focusNode) >= focused->tree.nodes.size()) {
        focused = nullptr;
        for (auto it = order.rbegin(); it != order.rend() && !focused; ++it) {
            auto *instance = find(*it);
            if (!instance)
                continue;
            if (const auto candidates = focusableNodes(instance->tree); !candidates.empty()) {
                focused = instance;
                focusHandle = instance->handle;
                focusNode = candidates.front();
            }
        }
        if (focused && (input.up || input.down || input.left || input.right))
            return; // the first press only shows where focus starts
    }
    if (!focused) {
        if (input.back)
            for (auto it = order.rbegin(); it != order.rend(); ++it)
                if (auto *instance = find(*it); instance && instance->graph) {
                    dispatchRaw(*instance, "Back", {});
                    break;
                }
        return;
    }
    // While an Editable Text is focused, typing and caret keys go to it; left and right move the
    // caret instead of the focus. Up, down and the other keys still move focus.
    const auto &focusedProps = focused->tree.nodes[static_cast<std::size_t>(focusNode)].props;
    const bool editing = focusedProps.enabled && (focusedProps.type == WidgetType::EditableText ||
                                                  focusedProps.type == WidgetType::EditableTextBox);
    if (editing)
        editText(*focused, focusNode, input);
    const int direction = input.up                    ? 0
                          : input.down                ? 1
                          : (!editing && input.left)  ? 2
                          : (!editing && input.right) ? 3
                                                      : -1;
    if (direction >= 0) {
        const auto type = focused->tree.nodes[static_cast<std::size_t>(focusNode)].props.type;
        const auto &p = focused->tree.nodes[static_cast<std::size_t>(focusNode)].props;
        if (type == WidgetType::Slider && (direction == 2 || direction == 3)) {
            const float step = p.stepSize > 0 ? p.stepSize : (p.maxValue - p.minValue) / 20;
            changeSlider(*focused, focusNode, p.value + (direction == 3 ? step : -step));
        } else if (type == WidgetType::ComboBox && (direction == 2 || direction == 3)) {
            selectOption(*focused, focusNode, p.selectedIndex + (direction == 3 ? 1 : -1));
        } else {
            focusNode = navigate(focused->tree, focusNode, direction);
            if (focusNode >= 0)
                scrollIntoView(*focused, focusNode);
        }
    }
    if (input.accept)
        activate(*focused, focusNode);
    if (input.back) {
        for (auto it = order.rbegin(); it != order.rend(); ++it)
            if (auto *instance = find(*it); instance && instance->graph) {
                dispatchRaw(*instance, "Back", {});
                break;
            }
    }
}

void UiManager::update(double deltaSeconds, Vec2 viewportPixels, const UiInputFrame &input) {
    const auto handles = order;
    auto &font = *fontPtr;
    for (const auto &handle : handles) {
        auto *instance = find(handle);
        if (!instance || !instance->inViewport)
            continue;
        instance->animationSeconds += static_cast<float>(deltaSeconds);
        instance->scale =
            dpiScaleFor(viewportPixels.x, viewportPixels.y, instance->asset.designSize) * userScale;
        const float scale = instance->scale;
        refreshLists(*instance);
        if (!design)
            applyBindings(*instance);
        advanceAnimations(*instance, deltaSeconds);
        LayoutServices services;
        services.measureText = [&font, scale](std::string_view text, float fontSize,
                                              float wrapWidth) {
            const int px = UiFont::clampPixelSize(fontSize * scale);
            const auto lines = font.wrap(text, px, wrapWidth * scale);
            float width = 0;
            for (const auto &line : lines)
                width = std::max(width, font.measure(line, px));
            return Vec2{width / scale,
                        font.lineHeight(px) * static_cast<float>(lines.size()) / scale};
        };
        services.measureRichText = [&font, scale](const std::string &markup, float fontSize,
                                                  float wrapWidth) {
            return measureRichTextBlock(font, markup, fontSize, wrapWidth, scale);
        };
        services.imageSize = [this](const std::string &path) -> Vec2 {
            if (path.empty() || !imageLoader)
                return {};
            auto &font = *fontPtr;
            if (const auto *entry = font.findImage(path))
                return {static_cast<float>(entry->width), static_cast<float>(entry->height)};
            std::uint32_t width = 0, height = 0;
            std::vector<std::uint8_t> rgba;
            if (!imageLoader(path, width, height, rgba) || width == 0 || height == 0 ||
                rgba.size() != static_cast<std::size_t>(width) * height * 4) {
                font.image(path, 0, 0, {}); // negative cache: do not reload every frame
                return {};
            }
            const auto &entry = font.image(path, width, height, rgba);
            return {static_cast<float>(entry.width), static_cast<float>(entry.height)};
        };
        instance->layoutViewport = {viewportPixels.x / scale, viewportPixels.y / scale};
        applyScrollOffsets(*instance);
        computeLayout(instance->tree, instance->layoutViewport, services);
        storeScrollOffsets(*instance);
    }
    if (!design)
        processInput(viewportPixels, input);
    for (const auto &handle : handles) {
        auto *instance = find(handle);
        if (!instance || !instance->inViewport || !instance->graph)
            continue;
        (void)instance->graph->advance(deltaSeconds);
        dispatchRaw(*instance, "Tick", {deltaSeconds});
    }
    flushDestroy();
}

// ---- Widget animations (ADR 0063, part 11) ----------------------------------------------------

namespace {
const WidgetAnimation *findAnimation(const UiManager::Instance &instance, const std::string &name) {
    for (const auto &animation : instance.asset.animations)
        if (animation.name == name)
            return &animation;
    return nullptr;
}

AnimationPlayback &playbackFor(UiManager::Instance &instance, const std::string &name) {
    for (auto &playback : instance.playbacks)
        if (playback.name == name)
            return playback;
    instance.playbacks.push_back(AnimationPlayback{name});
    return instance.playbacks.back();
}
} // namespace

bool UiManager::playAnimation(const std::string &handle, const std::string &name, bool reverse) {
    auto *instance = find(handle);
    const WidgetAnimation *animation = instance ? findAnimation(*instance, name) : nullptr;
    if (!animation)
        return false;
    auto &playback = playbackFor(*instance, name);
    playback.direction = reverse ? -1.f : 1.f;
    if (reverse && playback.time <= 0)
        playback.time = animation->duration;
    if (!reverse && playback.time >= animation->duration)
        playback.time = 0;
    playback.playing = true;
    applyAnimation(*instance, *animation, playback.time);
    return true;
}

bool UiManager::stopAnimation(const std::string &handle, const std::string &name) {
    auto *instance = find(handle);
    if (!instance || !findAnimation(*instance, name))
        return false;
    playbackFor(*instance, name).playing = false;
    return true;
}

bool UiManager::seekAnimation(const std::string &handle, const std::string &name, float seconds) {
    auto *instance = find(handle);
    const WidgetAnimation *animation = instance ? findAnimation(*instance, name) : nullptr;
    if (!animation)
        return false;
    auto &playback = playbackFor(*instance, name);
    playback.time = std::clamp(seconds, 0.f, animation->duration);
    playback.playing = false;
    applyAnimation(*instance, *animation, playback.time);
    return true;
}

bool UiManager::animationPlaying(const std::string &handle, const std::string &name) {
    auto *instance = find(handle);
    if (!instance)
        return false;
    for (const auto &playback : instance->playbacks)
        if (playback.name == name)
            return playback.playing;
    return false;
}

float UiManager::animationTime(const std::string &handle, const std::string &name) {
    auto *instance = find(handle);
    if (!instance)
        return 0;
    for (const auto &playback : instance->playbacks)
        if (playback.name == name)
            return playback.time;
    return 0;
}

void UiManager::advanceAnimations(Instance &instance, double deltaSeconds) {
    // Events are fired after the loop: a graph may start another animation and grow the list.
    std::vector<std::string> finished;
    for (auto &playback : instance.playbacks) {
        if (!playback.playing)
            continue;
        const WidgetAnimation *animation = findAnimation(instance, playback.name);
        if (!animation) {
            playback.playing = false;
            continue;
        }
        playback.time += static_cast<float>(deltaSeconds) * playback.direction;
        bool done = false;
        if (playback.direction > 0 && playback.time >= animation->duration) {
            playback.time = animation->duration;
            done = true;
        } else if (playback.direction < 0 && playback.time <= 0) {
            playback.time = 0;
            done = true;
        }
        applyAnimation(instance, *animation, playback.time);
        if (done) {
            playback.playing = false;
            finished.push_back(playback.name);
        }
    }
    for (const auto &name : finished)
        dispatchRaw(instance, "AnimationFinished", std::vector<script::Value>{name});
}

void UiManager::applyAnimation(Instance &instance, const WidgetAnimation &animation,
                               float seconds) {
    for (const auto &track : animation.tracks) {
        auto *node = nodeNamed(&instance, track.widget);
        if (!node)
            continue;
        const auto value = sampleAnimTrack(track, seconds);
        WidgetProps &props = node->props;
        switch (track.track) {
        case AnimTrack::Opacity:
            props.renderOpacity = value[0];
            break;
        case AnimTrack::TranslationX:
            props.renderTranslation[0] = value[0];
            break;
        case AnimTrack::TranslationY:
            props.renderTranslation[1] = value[0];
            break;
        case AnimTrack::ScaleX:
            props.renderScale[0] = value[0];
            break;
        case AnimTrack::ScaleY:
            props.renderScale[1] = value[0];
            break;
        case AnimTrack::Angle:
            props.renderAngle = value[0];
            break;
        case AnimTrack::Tint:
            props.color = value;
            break;
        case AnimTrack::Visibility:
            props.visibility =
                static_cast<Visibility>(std::clamp(static_cast<int>(std::lround(value[0])), 0, 4));
            break;
        }
    }
}

} // namespace fps::ui
