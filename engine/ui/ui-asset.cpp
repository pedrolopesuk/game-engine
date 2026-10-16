#include "engine/ui/ui-asset.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>

namespace fps::ui {
namespace {

constexpr std::string_view typeNames[widgetTypeCount] = {
    "CanvasPanel", "VerticalBox",  "HorizontalBox",   "Overlay",
    "Border",      "SizeBox",      "Spacer",          "Text",
    "Image",       "Button",       "Slider",          "CheckBox",
    "ComboBox",    "ProgressBar",  "ScrollBox",       "UniformGrid",
    "Grid",        "WrapBox",      "WidgetSwitcher",  "Throbber",
    "NamedSlot",   "EditableText", "EditableTextBox", "RichText",
    "UserWidget",  "ListView",     "TileView"};

bool validName(std::string_view name) {
    if (name.empty() || name.size() > 48)
        return false;
    for (const char c : name)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_'))
            return false;
    return true;
}

std::vector<std::string> lines(const std::string &text) {
    std::vector<std::string> result;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        result.push_back(line);
    return result;
}

// The `key value` lines of one widget that differ from a default widget of the same type.
std::string widgetFields(Widget &widget, const std::string &indent) {
    WidgetProps defaults;
    defaults.type = widget.type;
    defaults.name = widget.name;
    {
        const auto made = makeWidget(widget.type, widget.name);
        static_cast<WidgetProps &>(defaults) = made;
    }
    std::ostringstream actual, baseline;
    {
        scene::schema::Writer writer{actual, indent};
        widget.visit(writer);
    }
    {
        scene::schema::Writer writer{baseline, indent};
        defaults.visit(writer);
    }
    std::set<std::string> same;
    for (const auto &line : lines(baseline.str()))
        same.insert(line);
    std::string result;
    for (const auto &line : lines(actual.str())) {
        // The name line is always written, so a widget keeps its identity in a diff.
        if (!same.contains(line) || line.find(indent + "name ") == 0)
            result += line + '\n';
    }
    return result;
}

void writeWidget(std::ostream &out, Widget &widget, std::size_t depth) {
    const std::string indent(depth * 2, ' ');
    out << indent << "widget " << widgetTypeName(widget.type) << '\n';
    out << widgetFields(widget, indent + "  ");
    for (auto &child : widget.children)
        writeWidget(out, child, depth + 1);
    out << indent << "endwidget\n";
}

[[noreturn]] void fail(std::size_t lineNumber, const std::string &message) {
    throw std::runtime_error("line " + std::to_string(lineNumber) + ": " + message);
}

void validateWidget(const Widget &widget, const std::string &path, std::size_t depth,
                    std::set<std::string> &names, std::vector<std::string> &errors,
                    std::size_t &count) {
    ++count;
    if (depth > maxDepth)
        errors.push_back(path + ": nesting is deeper than " + std::to_string(maxDepth));
    if (!validName(widget.name))
        errors.push_back(path + ": name must be 1-48 letters, digits or underscores");
    else if (!names.insert(widget.name).second)
        errors.push_back(path + ": duplicate widget name '" + widget.name + "'");
    if (widget.children.size() > maxChildren(widget.type))
        errors.push_back(path + ": " + std::string(widgetTypeName(widget.type)) +
                         " holds at most " + std::to_string(maxChildren(widget.type)) +
                         " children");
    auto copy = static_cast<WidgetProps>(widget);
    for (const auto &error : scene::schema::validate(copy, path + ": "))
        errors.push_back(error);
    // Anchors must be ordered and options must fit the selected index.
    if (widget.anchors[0] > widget.anchors[2] || widget.anchors[1] > widget.anchors[3])
        errors.push_back(path + ": anchors minimum is larger than the maximum");
    if (widget.type == WidgetType::Slider && widget.minValue > widget.maxValue)
        errors.push_back(path + ": min value is larger than max value");
    if (widget.type == WidgetType::ComboBox &&
        (widget.selectedIndex < 0 ||
         (!widget.options.empty() &&
          static_cast<std::size_t>(widget.selectedIndex) >= widget.options.size())))
        errors.push_back(path + ": selected index is outside the options");
    for (const auto &binding : widget.bindings) {
        const auto equals = binding.find('=');
        if (equals == std::string::npos || equals == 0 || equals + 1 >= binding.size() ||
            !bindableProperty(std::string_view(binding).substr(0, equals)))
            errors.push_back(path + ": binding '" + binding +
                             "' must be property=Variable with a bindable property");
    }
    if (widget.type == WidgetType::UserWidget) {
        if (widget.userAsset.empty())
            errors.push_back(path + ": User Widget needs a Widget asset");
        if (!widget.children.empty())
            errors.push_back(path + ": User Widget takes its content from its asset");
        for (const auto &value : widget.exposedValues) {
            const auto equals = value.find('=');
            if (equals == std::string::npos || equals == 0 || !validName(value.substr(0, equals)))
                errors.push_back(path + ": exposed value '" + value +
                                 "' must be Label=value with a label of letters, digits or "
                                 "underscores");
        }
    }
    for (std::size_t i = 0; i < widget.children.size(); ++i)
        validateWidget(widget.children[i], path + "/" + widget.children[i].name, depth + 1, names,
                       errors, count);
}

} // namespace

std::string_view widgetTypeName(WidgetType type) noexcept {
    const auto index = static_cast<std::size_t>(type);
    return index < widgetTypeCount ? typeNames[index] : "Unknown";
}

std::optional<WidgetType> parseWidgetType(std::string_view name) noexcept {
    for (int i = 0; i < widgetTypeCount; ++i)
        if (typeNames[i] == name)
            return static_cast<WidgetType>(i);
    return std::nullopt;
}

bool isPanel(WidgetType type) noexcept {
    // List and tile views hold no authored children: their rows are generated at run time.
    return type == WidgetType::CanvasPanel || type == WidgetType::VerticalBox ||
           type == WidgetType::HorizontalBox || type == WidgetType::Overlay ||
           type == WidgetType::ScrollBox || type == WidgetType::UniformGrid ||
           type == WidgetType::Grid || type == WidgetType::WrapBox ||
           type == WidgetType::WidgetSwitcher;
}

std::size_t maxChildren(WidgetType type) noexcept {
    if (isPanel(type))
        return 256;
    if (type == WidgetType::Border || type == WidgetType::SizeBox || type == WidgetType::Button ||
        type == WidgetType::NamedSlot)
        return 1;
    return 0; // List View and Tile View included
}

bool isInteractive(WidgetType type) noexcept {
    return type == WidgetType::Button || type == WidgetType::Slider ||
           type == WidgetType::CheckBox || type == WidgetType::ComboBox ||
           type == WidgetType::EditableText || type == WidgetType::EditableTextBox ||
           type == WidgetType::ListView || type == WidgetType::TileView;
}

std::string_view visibilityName(Visibility value) noexcept {
    for (const auto &entry : visibilityNames)
        if (entry.value == static_cast<int>(value))
            return entry.name;
    return "Visible";
}

std::optional<Visibility> parseVisibility(std::string_view name) noexcept {
    for (const auto &entry : visibilityNames)
        if (name == entry.name)
            return static_cast<Visibility>(entry.value);
    return std::nullopt;
}

bool bindableProperty(std::string_view name) noexcept {
    return std::find(std::begin(bindableProperties), std::end(bindableProperties), name) !=
           std::end(bindableProperties);
}

Widget makeWidget(WidgetType type, std::string name) {
    Widget widget;
    widget.type = type;
    widget.name = std::move(name);
    switch (type) {
    case WidgetType::CanvasPanel:
        widget.anchors = {0, 0, 1, 1};
        widget.offsets = {0, 0, 0, 0};
        break;
    case WidgetType::VerticalBox:
    case WidgetType::HorizontalBox:
    case WidgetType::Overlay:
        break;
    case WidgetType::Border:
        widget.cornerRadius = 8;
        break;
    case WidgetType::SizeBox:
        break;
    case WidgetType::Spacer:
        widget.desiredSize = {16, 16};
        break;
    case WidgetType::Text:
        widget.text = "Text";
        break;
    case WidgetType::Image:
        widget.color = {1, 1, 1, 1};
        widget.desiredSize = {64, 64};
        break;
    case WidgetType::Button:
        widget.cornerRadius = 6;
        widget.padding = {14, 8, 14, 8};
        break;
    case WidgetType::Slider:
        widget.desiredSize = {220, 28};
        widget.value = 0.5f;
        break;
    case WidgetType::CheckBox:
        widget.text = "Check Box";
        break;
    case WidgetType::ComboBox:
        widget.desiredSize = {200, 38};
        widget.cornerRadius = 6;
        break;
    case WidgetType::ScrollBox:
    case WidgetType::ListView:
    case WidgetType::TileView:
        widget.desiredSize = {300, 200};
        break;
    case WidgetType::UniformGrid:
    case WidgetType::Grid:
    case WidgetType::WrapBox:
    case WidgetType::WidgetSwitcher:
    case WidgetType::NamedSlot:
        widget.desiredSize = {300, 200};
        break;
    case WidgetType::Throbber:
        widget.desiredSize = {48, 48};
        break;
    case WidgetType::EditableText:
    case WidgetType::EditableTextBox:
        widget.text = "";
        widget.desiredSize = {220, 36};
        widget.cornerRadius = 4;
        break;
    case WidgetType::RichText:
        widget.text = "<b>Rich</b> <color=#ffcc33>Text</color>";
        widget.desiredSize = {220, 36};
        break;
    case WidgetType::UserWidget:
        widget.desiredSize = {300, 200};
        break;
    case WidgetType::ProgressBar:
        widget.desiredSize = {220, 16};
        widget.value = 0.5f;
        widget.cornerRadius = 4;
        break;
    }
    // Anchored widgets created in a Canvas Panel need a sensible footprint.
    if (type != WidgetType::CanvasPanel)
        widget.offsets = {0, 0, 200, 40};
    return widget;
}

Widget makePaletteWidget(WidgetType type, std::string name) {
    auto widget = makeWidget(type, std::move(name));
    // Starter content so a freshly dragged widget shows something (not part of the defaults).
    if (type == WidgetType::ComboBox)
        widget.options = {"Option 1", "Option 2", "Option 3"};
    if (type == WidgetType::Text)
        widget.text = "New Text";
    return widget;
}

bool hasWidgetNamed(const Widget &widget, std::string_view name) {
    if (widget.name == name)
        return true;
    return std::any_of(widget.children.begin(), widget.children.end(),
                       [&](const Widget &child) { return hasWidgetNamed(child, name); });
}

// Animation checks: a name, a duration in (0, 3600] seconds, tracks that name a widget of the
// tree, keys with increasing times inside the duration and visibility values that exist.
void validateAnimations(const UiAsset &asset, std::vector<std::string> &errors) {
    std::set<std::string> names;
    for (const auto &animation : asset.animations) {
        const std::string label = "animation '" + animation.name + "'";
        if (animation.name.empty())
            errors.push_back("an animation has no name");
        else if (!names.insert(animation.name).second)
            errors.push_back(label + " is defined twice");
        if (!(animation.duration > 0 && animation.duration <= 3600))
            errors.push_back(label + " needs a duration above 0 and at most 3600 seconds");
        for (const auto &track : animation.tracks) {
            if (!hasWidgetNamed(asset.root, track.widget))
                errors.push_back(label + " animates '" + track.widget +
                                 "', which is not in the widget tree");
            if (track.keys.empty())
                errors.push_back(label + " has a track with no keys");
            for (std::size_t i = 0; i < track.keys.size(); ++i) {
                const auto &key = track.keys[i];
                if (!(key.time >= 0 && key.time <= animation.duration))
                    errors.push_back(label + " has a key outside its duration");
                if (i > 0 && !(key.time > track.keys[i - 1].time))
                    errors.push_back(label + " has keys that are not in increasing time order");
                if (track.track == AnimTrack::Visibility &&
                    !(key.value[0] >= 0 && key.value[0] <= 4 &&
                      key.value[0] == std::floor(key.value[0])))
                    errors.push_back(label + " has a visibility key that is not 0 to 4");
            }
        }
    }
}

std::vector<std::string> validate(const UiAsset &asset) {
    auto copy = asset;
    std::vector<std::string> errors = scene::schema::validate(copy);
    std::set<std::string> names;
    std::size_t count = 0;
    validateWidget(asset.root, asset.root.name, 1, names, errors, count);
    validateAnimations(asset, errors);
    if (count > maxWidgets)
        errors.push_back("the asset has " + std::to_string(count) + " widgets; at most " +
                         std::to_string(maxWidgets) + " are supported");
    return errors;
}

std::vector<std::pair<std::string, std::string>> references(const UiAsset &asset) {
    std::vector<std::pair<std::string, std::string>> result;
    if (!asset.graph.empty())
        result.emplace_back(asset.graph, ".fpsgraph");
    forEachWidget(asset.root, [&](const Widget &widget) {
        if (widget.type == WidgetType::Image && !widget.texture.empty())
            result.emplace_back(widget.texture, "image");
        if (widget.type == WidgetType::UserWidget && !widget.userAsset.empty())
            result.emplace_back(widget.userAsset, ".fpsui");
    });
    return result;
}

// ---- User Widgets (ADR 0063, part 12) ---------------------------------------------------------

bool exposable(WidgetType type, std::string_view property) noexcept {
    if (property == "text")
        return type == WidgetType::Text || type == WidgetType::RichText ||
               type == WidgetType::EditableText || type == WidgetType::EditableTextBox;
    if (property == "value")
        return type == WidgetType::Slider || type == WidgetType::ProgressBar;
    if (property == "checked")
        return type == WidgetType::CheckBox;
    return false;
}

bool applyExposedValue(Widget &widget, std::string_view property, std::string_view value) {
    if (!exposable(widget.type, property))
        return false;
    if (property == "text") {
        widget.text = std::string(value);
        return true;
    }
    if (property == "checked") {
        if (value != "true" && value != "false")
            return false;
        widget.checked = value == "true";
        return true;
    }
    try {
        std::size_t used = 0;
        const float number = std::stof(std::string(value), &used);
        if (used != value.size())
            return false;
        widget.value = number;
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

namespace {

// An "expose" entry, "Label=Widget.property", split into its parts.
struct Exposure {
    std::string label, widget, property;
};

std::optional<Exposure> parseExposure(std::string_view entry) {
    const auto equals = entry.find('=');
    if (equals == std::string_view::npos || equals == 0)
        return std::nullopt;
    const auto dot = entry.find('.', equals);
    if (dot == std::string_view::npos || dot <= equals + 1 || dot + 1 >= entry.size())
        return std::nullopt;
    return Exposure{std::string(entry.substr(0, equals)),
                    std::string(entry.substr(equals + 1, dot - equals - 1)),
                    std::string(entry.substr(dot + 1))};
}

void prefixNames(Widget &widget, const std::string &prefix) {
    widget.name = prefix + widget.name;
    for (auto &child : widget.children)
        prefixNames(child, prefix);
}

void expandInto(Widget &widget, const UserWidgetLoader &load, std::vector<std::string> &chain,
                std::vector<std::string> &errors, std::size_t depth) {
    if (widget.type != WidgetType::UserWidget) {
        for (auto &child : widget.children)
            expandInto(child, load, chain, errors, depth);
        return;
    }
    const std::string instance = widget.name;
    const std::string path = widget.userAsset;
    // Every User Widget becomes an Overlay, so layout, input and drawing need no new code.
    widget.type = WidgetType::Overlay;
    widget.children.clear();
    const auto fail = [&](const std::string &reason) {
        errors.push_back(instance + " (" + path + "): " + reason);
    };
    if (path.empty())
        return;
    if (depth >= maxDepth) {
        fail("nesting is deeper than " + std::to_string(maxDepth));
        return;
    }
    if (std::find(chain.begin(), chain.end(), path) != chain.end()) {
        std::string cycle;
        for (const auto &step : chain)
            cycle += step + " -> ";
        fail("cycle: " + cycle + path);
        return;
    }
    auto nested = load(path);
    if (!nested) {
        fail("the widget asset cannot be loaded");
        return;
    }
    Widget content = nested->root;
    // Overrides apply before the names gain the instance prefix.
    for (const auto &entry : widget.exposedValues) {
        const auto equals = entry.find('=');
        if (equals == std::string::npos)
            continue;
        const std::string label = entry.substr(0, equals);
        const std::string text = entry.substr(equals + 1);
        bool matched = false;
        for (const auto &declared : nested->exposed) {
            const auto exposure = parseExposure(declared);
            if (!exposure || exposure->label != label)
                continue;
            matched = true;
            auto *target = findWidget(content, exposure->widget);
            if (!target || !applyExposedValue(*target, exposure->property, text))
                fail("exposed value " + label + " does not fit " + exposure->widget + "." +
                     exposure->property);
            break;
        }
        if (!matched)
            fail("'" + label + "' is not an exposed property of " + path);
    }
    prefixNames(content, instance + ".");
    chain.push_back(path);
    expandInto(content, load, chain, errors, depth + 1);
    chain.pop_back();
    widget.children.push_back(std::move(content));
}

} // namespace

Widget expandUserWidgets(const Widget &root, const UserWidgetLoader &load,
                         const std::string &ownerPath, std::vector<std::string> &errors) {
    Widget copy = root;
    std::vector<std::string> chain{ownerPath};
    expandInto(copy, load, chain, errors, 0);
    return copy;
}

std::string serializeUi(const UiAsset &asset) {
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::invalid_argument("invalid UI asset: " + errors.front());
    auto copy = asset;
    std::ostringstream out;
    out << uiSignature << ' ' << uiFormatVersion << '\n';
    scene::schema::write(out, copy);
    writeWidget(out, copy.root, 0);
    for (const auto &animation : copy.animations) {
        out << "animation " << std::quoted(animation.name) << ' ' << animation.duration << '\n';
        for (const auto &track : animation.tracks)
            for (const auto &key : track.keys) {
                out << "key " << std::quoted(track.widget) << ' ' << animTrackName(track.track)
                    << ' ' << key.time;
                for (int j = 0; j < animTrackValueCount(track.track); ++j)
                    out << ' ' << key.value[static_cast<std::size_t>(j)];
                out << ' ' << animEasingName(key.easing) << '\n';
            }
        out << "endanimation\n";
    }
    return out.str();
}

UiAsset parseUi(std::string_view text) {
    if (text.size() > 4 * 1024 * 1024)
        throw std::runtime_error("UI asset exceeds the 4 MiB limit");
    // v1 -> v2 added the render transform fields and v2 -> v3 added Clip To Bounds; every new
    // field defaults to the identity or off, so the bodies are unchanged.
    static const std::vector<scene::DocumentMigration> migrations = {
        {1, [](std::string_view body) { return std::string(body); }},
        {2, [](std::string_view body) { return std::string(body); }},
        // v3 -> v4 added widget animations; a document without them is unchanged.
        {3, [](std::string_view body) { return std::string(body); }},
        // v4 -> v5 added User Widgets and the exposed properties; old documents are unchanged.
        {4, [](std::string_view body) { return std::string(body); }},
        // v5 -> v6 added List View and Tile View; older documents have none of their fields.
        {5, [](std::string_view body) { return std::string(body); }}};
    const auto migrated =
        scene::migrateVersionedDocument(text, uiSignature, uiFormatVersion, migrations);
    std::istringstream in(migrated);
    std::string line;
    std::getline(in, line); // header, already negotiated
    std::size_t lineNumber = 1;
    UiAsset asset;
    std::vector<std::string> assetSeen;
    // Stack of widgets being filled; pointers stay valid because a child is only appended after
    // its parent finished growing (the parent's vector is not touched while a child is open).
    std::vector<Widget *> stack;
    std::vector<std::vector<std::string>> seenStack;
    bool haveRoot = false;
    WidgetAnimation *openAnimation = nullptr;
    while (std::getline(in, line)) {
        ++lineNumber;
        std::istringstream row(line);
        std::string key;
        if (!(row >> key) || key[0] == '#')
            continue;
        if (key == "widget") {
            std::string typeText;
            if (!(row >> typeText))
                fail(lineNumber, "widget needs a type");
            const auto type = parseWidgetType(typeText);
            if (!type)
                fail(lineNumber, "unknown widget type '" + typeText + "'");
            Widget *target = nullptr;
            if (stack.empty()) {
                if (haveRoot)
                    fail(lineNumber, "only one root widget is allowed");
                haveRoot = true;
                asset.root = makeWidget(*type, "");
                target = &asset.root;
            } else {
                stack.back()->children.push_back(makeWidget(*type, ""));
                target = &stack.back()->children.back();
            }
            stack.push_back(target);
            seenStack.emplace_back();
            continue;
        }
        if (key == "endwidget") {
            if (stack.empty())
                fail(lineNumber, "endwidget without widget");
            stack.pop_back();
            seenStack.pop_back();
            continue;
        }
        if (stack.empty() && (key == "animation" || key == "key" || key == "endanimation")) {
            try {
                if (key == "animation") {
                    if (openAnimation)
                        fail(lineNumber, "animation inside another animation");
                    WidgetAnimation animation;
                    if (!(row >> std::quoted(animation.name) >> animation.duration))
                        fail(lineNumber, "animation needs a quoted name and a duration");
                    asset.animations.push_back(std::move(animation));
                    openAnimation = &asset.animations.back();
                } else if (key == "endanimation") {
                    if (!openAnimation)
                        fail(lineNumber, "endanimation without animation");
                    openAnimation = nullptr;
                } else {
                    if (!openAnimation)
                        fail(lineNumber, "key outside an animation");
                    std::string widget;
                    std::string trackText;
                    AnimKey keyValue;
                    if (!(row >> std::quoted(widget) >> trackText >> keyValue.time))
                        fail(lineNumber, "key needs a quoted widget, a track and a time");
                    const auto track = parseAnimTrack(trackText);
                    if (!track)
                        fail(lineNumber, "unknown animation track '" + trackText + "'");
                    for (int j = 0; j < animTrackValueCount(*track); ++j)
                        if (!(row >> keyValue.value[static_cast<std::size_t>(j)]))
                            fail(lineNumber, "key needs " +
                                                 std::to_string(animTrackValueCount(*track)) +
                                                 " value(s)");
                    std::string easingText;
                    if (!(row >> easingText))
                        fail(lineNumber, "key needs an easing");
                    const auto easing = parseAnimEasing(easingText);
                    if (!easing)
                        fail(lineNumber, "unknown easing '" + easingText + "'");
                    keyValue.easing = *easing;
                    auto existing =
                        std::find_if(openAnimation->tracks.begin(), openAnimation->tracks.end(),
                                     [&](const AnimTrackData &data) {
                                         return data.widget == widget && data.track == *track;
                                     });
                    if (existing == openAnimation->tracks.end()) {
                        openAnimation->tracks.push_back({widget, *track, {}});
                        existing = openAnimation->tracks.end() - 1;
                    }
                    existing->keys.push_back(keyValue);
                }
            } catch (const std::runtime_error &error) {
                const std::string message = error.what();
                if (message.rfind("line ", 0) == 0)
                    throw;
                fail(lineNumber, message);
            }
            continue;
        }
        try {
            if (stack.empty()) {
                if (!scene::schema::readRecord(asset, key, row, assetSeen))
                    fail(lineNumber, "unknown field '" + key + "'");
            } else {
                // Per-type reflection rejects keys the widget type does not have.
                Widget &widget = *stack.back();
                if (!scene::schema::readRecord(widget, key, row, seenStack.back()))
                    fail(lineNumber, "unknown field '" + key + "' for " +
                                         std::string(widgetTypeName(widget.type)));
            }
        } catch (const std::runtime_error &error) {
            const std::string message = error.what();
            if (message.rfind("line ", 0) == 0)
                throw;
            fail(lineNumber, message);
        }
    }
    if (!stack.empty())
        throw std::runtime_error("missing endwidget at end of file");
    if (openAnimation)
        throw std::runtime_error("missing endanimation at end of file");
    if (!haveRoot)
        throw std::runtime_error("UI asset has no root widget");
    const auto errors = validate(asset);
    if (!errors.empty())
        throw std::runtime_error("invalid UI asset: " + errors.front());
    return asset;
}

// ---- Tree helpers -----------------------------------------------------------------------

Widget *findWidget(Widget &root, std::string_view name) {
    if (root.name == name)
        return &root;
    for (auto &child : root.children)
        if (auto *found = findWidget(child, name))
            return found;
    return nullptr;
}

const Widget *findWidget(const Widget &root, std::string_view name) {
    return findWidget(const_cast<Widget &>(root), name);
}

Widget *findParent(Widget &root, std::string_view name) {
    for (auto &child : root.children) {
        if (child.name == name)
            return &root;
        if (auto *found = findParent(child, name))
            return found;
    }
    return nullptr;
}

const Widget *findParent(const Widget &root, std::string_view name) {
    return findParent(const_cast<Widget &>(root), name);
}

std::string uniqueName(const Widget &root, std::string_view base) {
    std::string stem(base);
    if (stem.empty())
        stem = "Widget";
    if (!findWidget(root, stem))
        return stem;
    for (int i = 1;; ++i) {
        auto candidate = stem + "_" + std::to_string(i);
        if (!findWidget(root, candidate))
            return candidate;
    }
}

std::size_t countWidgets(const Widget &root) {
    std::size_t count = 0;
    forEachWidget(root, [&](const Widget &) { ++count; });
    return count;
}

bool addChild(Widget &root, std::string_view parentName, Widget child, std::size_t index) {
    auto *parent = findWidget(root, parentName);
    if (!parent || parent->children.size() >= maxChildren(parent->type))
        return false;
    if (countWidgets(root) + countWidgets(child) > maxWidgets)
        return false;
    // Names stay unique: rename colliding widgets inside the incoming subtree.
    forEachWidget(child, [&](Widget &widget) {
        if (findWidget(root, widget.name) || widget.name.empty()) {
            const auto fresh = uniqueName(
                root, widget.name.empty() ? std::string(widgetTypeName(widget.type)) : widget.name);
            widget.name = fresh;
        }
    });
    // A subtree can still collide with itself after renaming; resolve against the root + itself.
    std::set<std::string> used;
    forEachWidget(root, [&](const Widget &widget) { used.insert(widget.name); });
    forEachWidget(child, [&](Widget &widget) {
        auto name = widget.name;
        for (int i = 1; used.contains(name); ++i)
            name = widget.name + "_" + std::to_string(i);
        widget.name = name;
        used.insert(name);
    });
    index = std::min(index, parent->children.size());
    parent->children.insert(parent->children.begin() + static_cast<std::ptrdiff_t>(index),
                            std::move(child));
    return true;
}

bool removeWidget(Widget &root, std::string_view name) {
    if (root.name == name)
        return false;
    auto *parent = findParent(root, name);
    if (!parent)
        return false;
    const auto it = std::find_if(parent->children.begin(), parent->children.end(),
                                 [&](const Widget &w) { return w.name == name; });
    parent->children.erase(it);
    return true;
}

bool moveWidget(Widget &root, std::string_view name, std::string_view newParent,
                std::size_t index) {
    if (root.name == name)
        return false;
    auto *moving = findWidget(root, name);
    auto *target = findWidget(root, newParent);
    auto *oldParent = findParent(root, name);
    if (!moving || !target || !oldParent)
        return false;
    // Not into itself or its own subtree.
    if (findWidget(*moving, newParent))
        return false;
    const bool sameParent = oldParent == target;
    if (!sameParent && target->children.size() >= maxChildren(target->type))
        return false;
    if (maxChildren(target->type) == 0)
        return false;
    const auto from = static_cast<std::size_t>(
        std::find_if(oldParent->children.begin(), oldParent->children.end(),
                     [&](const Widget &w) { return w.name == name; }) -
        oldParent->children.begin());
    Widget copy = std::move(*moving);
    oldParent->children.erase(oldParent->children.begin() + static_cast<std::ptrdiff_t>(from));
    if (sameParent && index != SIZE_MAX && from < index)
        --index; // removing the item shifted the destination
    // The erase above can shift or reallocate the vector `target` lives in (a sibling or a
    // descendant of the old parent), so find the destination again by name.
    target = findWidget(root, newParent);
    if (!target)
        return false;
    index = std::min(index, target->children.size());
    target->children.insert(target->children.begin() + static_cast<std::ptrdiff_t>(index),
                            std::move(copy));
    return true;
}

bool renameWidget(Widget &root, std::string_view from, std::string_view to) {
    if (!validName(to) || findWidget(root, to))
        return false;
    auto *widget = findWidget(root, from);
    if (!widget)
        return false;
    widget->name = std::string(to);
    return true;
}

bool wrapWidget(Widget &root, std::string_view name, WidgetType type) {
    if (maxChildren(type) == 0 || root.name == name)
        return false;
    auto *parent = findParent(root, name);
    if (!parent)
        return false;
    const auto it = std::find_if(parent->children.begin(), parent->children.end(),
                                 [&](const Widget &w) { return w.name == name; });
    Widget wrapper = makeWidget(type, uniqueName(root, widgetTypeName(type)));
    // The wrapper takes the child's place in the parent (slot), the child fills the wrapper.
    wrapper.anchors = it->anchors;
    wrapper.offsets = it->offsets;
    wrapper.alignment = it->alignment;
    wrapper.zOrder = it->zOrder;
    wrapper.autoSize = it->autoSize;
    wrapper.slotPadding = it->slotPadding;
    wrapper.hAlign = it->hAlign;
    wrapper.vAlign = it->vAlign;
    wrapper.fill = it->fill;
    wrapper.fillWeight = it->fillWeight;
    wrapper.autoSize = true;
    Widget child = std::move(*it);
    if (type == WidgetType::CanvasPanel) {
        child.anchors = {0, 0, 1, 1};
        child.offsets = {0, 0, 0, 0};
    }
    child.slotPadding = {0, 0, 0, 0};
    child.fill = false;
    child.hAlign = HAlign::Fill;
    child.vAlign = VAlign::Fill;
    wrapper.children.push_back(std::move(child));
    *it = std::move(wrapper);
    return true;
}

} // namespace fps::ui
