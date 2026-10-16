#pragma once

// Widget Blueprint asset (`.fpsui`, ADR 0055), the engine's UMG equivalent: a versioned text
// document holding one tree of widgets (Canvas Panel, boxes, Overlay, Border, Size Box, Spacer,
// Text, Image, Button, Slider, Check Box, Combo Box, Progress Bar), the `.fpsgraph` that handles
// the widgets' events, and the design resolution used for DPI scaling. Each widget's properties
// are described once in `WidgetProps::visit`, which drives the text reader/writer, validation and
// the editor's Details panel (the same reflection as the ADR 0048 assets).

#include "engine/scene/asset-schema.hpp"
#include "engine/ui/ui-animation.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::ui {

using scene::Color;
using scene::FieldMeta;
using scene::Float2;

inline constexpr std::uint32_t uiFormatVersion = 6;
inline constexpr const char *uiSignature = "fps-ui";
inline constexpr const char *uiExtension = ".fpsui";
inline constexpr std::size_t maxWidgets = 1024;
inline constexpr std::size_t maxDepth = 32;

enum class WidgetType : int {
    CanvasPanel = 0,
    VerticalBox,
    HorizontalBox,
    Overlay,
    Border,
    SizeBox,
    Spacer,
    Text,
    Image,
    Button,
    Slider,
    CheckBox,
    ComboBox,
    ProgressBar,
    ScrollBox,
    UniformGrid,
    Grid,
    WrapBox,
    WidgetSwitcher,
    Throbber,
    NamedSlot,
    EditableText,
    EditableTextBox,
    RichText,
    UserWidget,
    ListView, // ADR 0063 part 14: rows from a script array, each shown by an entry widget
    TileView  // the same, wrapped `tileColumns` per row
};
inline constexpr int widgetTypeCount = 27;

std::string_view widgetTypeName(WidgetType type) noexcept; // "CanvasPanel", "Button", ...
std::optional<WidgetType> parseWidgetType(std::string_view name) noexcept;
// Panels hold any number of children; Border, Size Box and Button hold one; the rest are leaves.
bool isPanel(WidgetType type) noexcept;
std::size_t maxChildren(WidgetType type) noexcept;
// The widgets that take keyboard/gamepad focus and mouse input.
bool isInteractive(WidgetType type) noexcept;

enum class Visibility : int {
    Visible = 0,
    Collapsed,           // takes no space, not drawn, no input
    Hidden,              // takes space, not drawn, no input
    HitTestInvisible,    // drawn, neither it nor its children receive input
    SelfHitTestInvisible // drawn, only its children receive input
};
enum class HAlign : int { Fill = 0, Left, Center, Right };
enum class VAlign : int { Fill = 0, Top, Center, Bottom };
enum class Justify : int { Left = 0, Center, Right };

std::string_view visibilityName(Visibility value) noexcept;
std::optional<Visibility> parseVisibility(std::string_view name) noexcept;

inline constexpr scene::EnumName visibilityNames[] = {{"Visible", 0},
                                                      {"Collapsed", 1},
                                                      {"Hidden", 2},
                                                      {"HitTestInvisible", 3},
                                                      {"SelfHitTestInvisible", 4}};
inline constexpr scene::EnumName hAlignNames[] = {
    {"Fill", 0}, {"Left", 1}, {"Center", 2}, {"Right", 3}};
inline constexpr scene::EnumName vAlignNames[] = {
    {"Fill", 0}, {"Top", 1}, {"Center", 2}, {"Bottom", 3}};
inline constexpr scene::EnumName justifyNames[] = {{"Left", 0}, {"Center", 1}, {"Right", 2}};

// Properties a widget property binding may drive from a variable (`bind <property> "<variable>"`).
// text properties interpolate `{Variable}` instead and need no binding.
inline constexpr std::string_view bindableProperties[] = {"visibility", "percent",  "value",
                                                          "checked",    "selected", "enabled"};
bool bindableProperty(std::string_view name) noexcept;

// Everything one widget authors except its children. A single flat struct keeps the runtime
// copy, reflection and undo simple: a widget type simply ignores the fields it does not use,
// and `visit` only describes the fields of its own type.
struct WidgetProps {
    WidgetType type = WidgetType::CanvasPanel;
    std::string name;

    // ---- Common ----
    Visibility visibility = Visibility::Visible;
    bool enabled = true;
    float renderOpacity = 1;
    bool clipToBounds = false; // children (and this widget's own drawing) clip to its rectangle
    // Render transform (ADR 0063): applied after layout, around the pivot (0..1 of the widget's
    // rectangle). Does not change layout or the slot; hit testing follows the transformed shape.
    Float2 renderTranslation{0, 0}; // layout units
    Float2 renderScale{1, 1};
    Float2 renderShear{0, 0}; // x' = x + shear.x * y, y' = y + shear.y * x
    float renderAngle = 0;    // degrees, clockwise on screen
    Float2 renderPivot{.5f, .5f};

    // ---- Slot: how a widget sits in its parent ----
    // Canvas Panel slot: anchors (minX, minY, maxX, maxY, 0..1 of the parent), offsets (left,
    // top, right, bottom). With equal anchors the offsets are position and size (right/bottom
    // = width/height), otherwise they are margins from the anchored edges. `alignment` is the
    // pivot (0..1) of a point-anchored widget; `autoSize` takes the size from the content.
    Color anchors{0, 0, 0, 0};
    Color offsets{0, 0, 100, 30};
    Float2 alignment{0, 0};
    int zOrder = 0;
    bool autoSize = false;
    // Box / Overlay / Border / Size Box / Button slot.
    Color slotPadding{0, 0, 0, 0}; // left, top, right, bottom
    HAlign hAlign = HAlign::Fill;
    VAlign vAlign = VAlign::Fill;
    bool fill = false; // box slot: share the remaining main-axis space by weight
    float fillWeight = 1;
    // Uniform Grid / Grid slot: the cell (row, column) and how many cells it spans (Grid only).
    int gridRow = 0, gridColumn = 0;
    int gridRowSpan = 1, gridColumnSpan = 1;
    // Uniform Grid: number of columns; rows follow from the children.
    int gridColumns = 2;

    // ---- Content ----
    std::string text = "Text";
    std::string texture;      // Image: ".png" / ".jpg" / ".bmp" under the project assets
    Float2 desiredSize{0, 0}; // Image/Spacer/Slider/Progress Bar/Combo Box size, 0 = natural
    Float2 widthHeightOverride{0, 0}; // Size Box: fixed width/height, 0 = none
    Float2 minSize{0, 0};             // Size Box minimum, 0 = none
    Float2 maxSize{0, 0};             // Size Box maximum, 0 = none
    float fontSize = 20;
    Justify justification = Justify::Left;
    bool wrap = false;
    float wrapWidth = 0;
    Color color{.92f, .94f, .97f, 1};         // Text colour / Image tint
    Color brushColor{.07f, .08f, .11f, .94f}; // Border background
    Color outlineColor{1, 1, 1, .08f};
    float outlineThickness = 0;
    float cornerRadius = 0;
    Color padding{0, 0, 0, 0}; // Border / Button content padding

    // ---- Button ----
    Color normalColor{.16f, .18f, .24f, 1};
    Color hoveredColor{.22f, .26f, .35f, 1};
    Color pressedColor{.10f, .12f, .17f, 1};
    Color disabledColor{.12f, .13f, .16f, .7f};
    // Buttons: a .fpsuistyle reference (project-relative). Empty = the project default style, or
    // none. The style overrides the four state colours, corner radius and padding (ADR 0063, part
    // 8).
    std::string style;
    Color focusColor{.36f, .62f, 1.f, 1};

    // ---- Slider / Progress Bar / Check Box / Combo Box ----
    float value = 0;
    float minValue = 0;
    float maxValue = 1;
    float stepSize = 0; // 0 = continuous
    Color fillColor{.36f, .62f, 1.f, 1};
    Color trackColor{.2f, .22f, .29f, 1};
    bool checked = false;
    int selectedIndex = 0;
    std::vector<std::string> options;

    // ---- Editable Text / Editable Text Box: `text` is the current content; the caret lives in the
    // runtime. max-length counts code points (0 = unlimited).
    int maxLength = 0;
    std::string hintText; // shown dimmed while the text is empty

    // ---- Wrap Box: children flow left to right and wrap at the box width.
    float horizontalSpacing = 0;
    float verticalSpacing = 0;

    // ---- Throbber: a ring of dots, one highlighted and chasing around (animated by the runtime).
    int throbberPieces = 8;
    float throbberSpeed = 1; // turns per second

    // ---- List View / Tile View (ADR 0063, part 14). The rows are not authored: at run time each
    // visible item of the script array named by `itemsVariable` is shown by an instance of the
    // `entryWidget` User Widget, which exposes `Item` (its text) and `Index` (its position).
    // Scrolling reuses `scrollVertical`, `scrollStep`, `horizontalSpacing` and `verticalSpacing`.
    std::string itemsVariable;
    std::string entryWidget;
    float entryExtent = 48; // row height (list) or tile height (tile view)
    int tileColumns = 3;

    // ---- Scroll Box: children stacked along one axis and scrolled (ADR 0063). The offset is
    // runtime state kept per instance, not authored. The box always clips its children.
    bool scrollVertical = true;
    float scrollStep = 48;        // layout units per wheel notch
    float scrollBarThickness = 6; // layout units
    Color scrollBarColor{1, 1, 1, .35f};
    Color scrollTrackColor{0, 0, 0, .25f};

    // ---- User Widget (ADR 0063, part 12): a placed .fpsui. `userAsset` is its project path.
    // `exposedValues` are instance overrides, "Label=value", for the nested asset's `expose`
    // entries; the instance keeps them, the nested asset is never changed by them.
    std::string userAsset;
    std::vector<std::string> exposedValues;

    // `bind <property> <variable>` entries, stored as "property=variable".
    std::vector<std::string> bindings;

    template <typename V> void visitCommon(V &v) {
        v.field("name", name,
                {.label = "Name",
                 .tooltip = "Unique widget name; graph events are "
                            "named <Name>.OnClicked and so on.",
                 .category = "Identity"});
        v.field("visibility", visibility,
                {.label = "Visibility", .enumNames = visibilityNames, .category = "Behavior"});
        v.field("enabled", enabled, {.label = "Is Enabled", .category = "Behavior"});
        v.field("opacity", renderOpacity,
                {.label = "Render Opacity", .minimum = 0, .maximum = 1, .category = "Behavior"});
        v.field("clip-to-bounds", clipToBounds,
                {.label = "Clip To Bounds",
                 .tooltip = "Clip children to this widget's rectangle (drawing and hit testing).",
                 .category = "Behavior"});
        v.field("render-translation", renderTranslation,
                {.label = "Translation",
                 .tooltip = "Offset in layout units; does not change layout.",
                 .minimum = -16384,
                 .maximum = 16384,
                 .category = "Render Transform"});
        v.field(
            "render-scale", renderScale,
            {.label = "Scale", .minimum = -100, .maximum = 100, .category = "Render Transform"});
        v.field("render-shear", renderShear,
                {.label = "Shear", .minimum = -16, .maximum = 16, .category = "Render Transform"});
        v.field("render-angle", renderAngle,
                {.label = "Angle",
                 .tooltip = "Degrees, clockwise on screen.",
                 .minimum = -36000,
                 .maximum = 36000,
                 .category = "Render Transform"});
        v.field("render-pivot", renderPivot,
                {.label = "Pivot",
                 .tooltip = "Fraction of the widget's rectangle; the transform centres on it.",
                 .minimum = 0,
                 .maximum = 1,
                 .category = "Render Transform"});
    }

    // The slot fields that apply to a child of `parent`; nullopt visits every slot field (file IO).
    template <typename V> void visitSlot(V &v, std::optional<WidgetType> parent) {
        const bool all = !parent;
        const bool canvas = all || *parent == WidgetType::CanvasPanel;
        const bool box =
            all || *parent == WidgetType::VerticalBox || *parent == WidgetType::HorizontalBox;
        const bool padded = all || box || *parent == WidgetType::Overlay ||
                            *parent == WidgetType::Border || *parent == WidgetType::SizeBox ||
                            *parent == WidgetType::Button;
        if (canvas) {
            v.field("anchors", anchors,
                    {.label = "Anchors",
                     .tooltip = "Min X, Min Y, Max X, Max Y as a fraction of the parent.",
                     .minimum = 0,
                     .maximum = 1,
                     .category = "Slot",
                     .vector4 = true});
            v.field(
                "offsets", offsets,
                {.label = "Offsets",
                 .tooltip = "Left, Top, Right, Bottom. With equal anchors: X, Y, width, height.",
                 .minimum = -16384,
                 .maximum = 16384,
                 .category = "Slot",
                 .vector4 = true});
            v.field("alignment", alignment,
                    {.label = "Alignment", .minimum = 0, .maximum = 1, .category = "Slot"});
            v.field("z-order", zOrder,
                    {.label = "Z-Order", .minimum = -1000, .maximum = 1000, .category = "Slot"});
            v.field("auto-size", autoSize, {.label = "Size To Content", .category = "Slot"});
        }
        if (padded) {
            v.field("slot-padding", slotPadding,
                    {.label = "Padding",
                     .tooltip = "Left, Top, Right, Bottom.",
                     .minimum = 0,
                     .maximum = 1024,
                     .category = "Slot",
                     .vector4 = true});
            v.field(
                "h-align", hAlign,
                {.label = "Horizontal Alignment", .enumNames = hAlignNames, .category = "Slot"});
            v.field("v-align", vAlign,
                    {.label = "Vertical Alignment", .enumNames = vAlignNames, .category = "Slot"});
        }
        const bool grid = all || *parent == WidgetType::UniformGrid || *parent == WidgetType::Grid;
        if (grid) {
            v.field("row", gridRow,
                    {.label = "Row", .minimum = 0, .maximum = 1024, .category = "Slot"});
            v.field("column", gridColumn,
                    {.label = "Column", .minimum = 0, .maximum = 1024, .category = "Slot"});
            v.field("row-span", gridRowSpan,
                    {.label = "Row Span", .minimum = 1, .maximum = 1024, .category = "Slot"});
            v.field("column-span", gridColumnSpan,
                    {.label = "Column Span", .minimum = 1, .maximum = 1024, .category = "Slot"});
        }
        if (box) {
            v.field("fill", fill,
                    {.label = "Size: Fill",
                     .tooltip = "Take a share of the remaining space instead of the content size.",
                     .category = "Slot"});
            v.field("fill-weight", fillWeight,
                    {.label = "Fill Weight", .minimum = 0, .maximum = 100, .category = "Slot"});
        }
    }

    template <typename V> void visitProps(V &v) {
        switch (type) {
        case WidgetType::CanvasPanel:
        case WidgetType::VerticalBox:
        case WidgetType::HorizontalBox:
        case WidgetType::Overlay:
            break;
        case WidgetType::Border:
            v.field("brush-color", brushColor,
                    {.label = "Brush Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
            v.field(
                "outline-color", outlineColor,
                {.label = "Outline Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
            v.field("outline-thickness", outlineThickness,
                    {.label = "Outline Thickness",
                     .minimum = 0,
                     .maximum = 64,
                     .category = "Appearance"});
            v.field(
                "corner-radius", cornerRadius,
                {.label = "Corner Radius", .minimum = 0, .maximum = 256, .category = "Appearance"});
            v.field("padding", padding,
                    {.label = "Content Padding",
                     .minimum = 0,
                     .maximum = 1024,
                     .category = "Content",
                     .vector4 = true});
            break;
        case WidgetType::SizeBox:
            v.field("size-override", widthHeightOverride,
                    {.label = "Width / Height Override",
                     .minimum = 0,
                     .maximum = 16384,
                     .category = "Size"});
            v.field("min-size", minSize,
                    {.label = "Min Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            v.field("max-size", maxSize,
                    {.label = "Max Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            break;
        case WidgetType::Spacer:
            v.field("size", desiredSize,
                    {.label = "Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            break;
        case WidgetType::Text:
        case WidgetType::RichText:
            v.field("text", text,
                    {.label = "Text",
                     .tooltip =
                         type == WidgetType::RichText
                             ? "Inline markup: <b>, <i>, <color=#RRGGBB>; \\< is a literal '<'."
                             : "Use {Variable} to show a variable, for example {Weapon.Magazine}.",
                     .category = "Content",
                     .maxLength = 256});
            if (type == WidgetType::Text)
                v.field("style", style,
                        {.label = "Style",
                         .tooltip = "UI style (.fpsuistyle) for the text colour and font size; "
                                    "empty keeps the values below.",
                         .extension = ".fpsuistyle",
                         .category = "Style"});
            v.field("font-size", fontSize,
                    {.label = "Font Size", .minimum = 6, .maximum = 256, .category = "Appearance"});
            v.field("color", color,
                    {.label = "Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
            v.field(
                "justification", justification,
                {.label = "Justification", .enumNames = justifyNames, .category = "Appearance"});
            v.field("wrap", wrap, {.label = "Auto Wrap Text", .category = "Appearance"});
            v.field("wrap-width", wrapWidth,
                    {.label = "Wrap Width",
                     .tooltip = "0 wraps at the "
                                "width the layout gives the text.",
                     .minimum = 0,
                     .maximum = 16384,
                     .category = "Appearance"});
            break;
        case WidgetType::Image:
            v.field("texture", texture,
                    {.label = "Image", .extension = "image", .category = "Content"});
            v.field("color", color,
                    {.label = "Tint", .minimum = 0, .maximum = 1, .category = "Appearance"});
            v.field("size", desiredSize,
                    {.label = "Desired Size",
                     .tooltip = "0 uses the image's own size.",
                     .minimum = 0,
                     .maximum = 16384,
                     .category = "Size"});
            break;
        case WidgetType::Button:
            v.field("style", style,
                    {.label = "Style",
                     .tooltip = "UI style (.fpsuistyle); empty uses the project default.",
                     .extension = ".fpsuistyle",
                     .category = "Style"});
            v.field("normal-color", normalColor,
                    {.label = "Normal", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("hovered-color", hoveredColor,
                    {.label = "Hovered", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("pressed-color", pressedColor,
                    {.label = "Pressed", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("disabled-color", disabledColor,
                    {.label = "Disabled", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("focus-color", focusColor,
                    {.label = "Focus Ring", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("corner-radius", cornerRadius,
                    {.label = "Corner Radius", .minimum = 0, .maximum = 256, .category = "Style"});
            v.field("padding", padding,
                    {.label = "Content Padding",
                     .minimum = 0,
                     .maximum = 1024,
                     .category = "Content",
                     .vector4 = true});
            break;
        case WidgetType::Slider:
            v.field("value", value,
                    {.label = "Value", .minimum = -1e6f, .maximum = 1e6f, .category = "Value"});
            v.field("min-value", minValue,
                    {.label = "Min Value", .minimum = -1e6f, .maximum = 1e6f, .category = "Value"});
            v.field("max-value", maxValue,
                    {.label = "Max Value", .minimum = -1e6f, .maximum = 1e6f, .category = "Value"});
            v.field("step-size", stepSize,
                    {.label = "Step Size",
                     .tooltip = "0 is continuous.",
                     .minimum = 0,
                     .maximum = 1e6f,
                     .category = "Value"});
            v.field("size", desiredSize,
                    {.label = "Desired Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            v.field("fill-color", fillColor,
                    {.label = "Bar Color", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("track-color", trackColor,
                    {.label = "Track Color", .minimum = 0, .maximum = 1, .category = "Style"});
            break;
        case WidgetType::CheckBox:
            v.field("checked", checked, {.label = "Is Checked", .category = "Value"});
            v.field("text", text, {.label = "Label", .category = "Content", .maxLength = 128});
            v.field("font-size", fontSize,
                    {.label = "Font Size", .minimum = 6, .maximum = 256, .category = "Appearance"});
            v.field("color", color,
                    {.label = "Label Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
            v.field("fill-color", fillColor,
                    {.label = "Check Color", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("track-color", trackColor,
                    {.label = "Box Color", .minimum = 0, .maximum = 1, .category = "Style"});
            break;
        case WidgetType::ComboBox:
            v.field("option", options, {.label = "Options", .category = "Content"});
            v.field("selected-index", selectedIndex,
                    {.label = "Selected Index", .minimum = 0, .maximum = 15, .category = "Value"});
            v.field("size", desiredSize,
                    {.label = "Desired Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            v.field("font-size", fontSize,
                    {.label = "Font Size", .minimum = 6, .maximum = 256, .category = "Appearance"});
            v.field("color", color,
                    {.label = "Text Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
            v.field("normal-color", normalColor,
                    {.label = "Normal", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("hovered-color", hoveredColor,
                    {.label = "Hovered", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("focus-color", focusColor,
                    {.label = "Focus Ring", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("corner-radius", cornerRadius,
                    {.label = "Corner Radius", .minimum = 0, .maximum = 256, .category = "Style"});
            break;
        case WidgetType::WrapBox:
            v.field("horizontal-spacing", horizontalSpacing,
                    {.label = "Horizontal Spacing",
                     .minimum = 0,
                     .maximum = 1024,
                     .category = "Layout"});
            v.field(
                "vertical-spacing", verticalSpacing,
                {.label = "Vertical Spacing", .minimum = 0, .maximum = 1024, .category = "Layout"});
            break;
        case WidgetType::WidgetSwitcher:
            v.field("active-index", selectedIndex,
                    {.label = "Active Index",
                     .tooltip = "Index of the one child shown; the others are hidden.",
                     .minimum = 0,
                     .maximum = 1024,
                     .category = "Layout"});
            break;
        case WidgetType::Throbber:
            v.field("pieces", throbberPieces,
                    {.label = "Pieces", .minimum = 3, .maximum = 32, .category = "Style"});
            v.field(
                "speed", throbberSpeed,
                {.label = "Turns Per Second", .minimum = 0, .maximum = 10, .category = "Style"});
            v.field("size", desiredSize,
                    {.label = "Desired Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            v.field("color", color,
                    {.label = "Color", .minimum = 0, .maximum = 1, .category = "Style"});
            break;
        case WidgetType::NamedSlot:
            break;
        case WidgetType::ListView:
        case WidgetType::TileView:
            v.field("items-variable", itemsVariable,
                    {.label = "Items Variable",
                     .tooltip = "The graph variable (an array) whose items the list shows, as "
                                "text.",
                     .category = "Data"});
            v.field("entry-widget", entryWidget,
                    {.label = "Entry Widget",
                     .tooltip = "The Widget Blueprint shown for each visible item. It exposes "
                                "Item (text) and Index.",
                     .extension = ".fpsui",
                     .category = "Data"});
            v.field(
                "entry-extent", entryExtent,
                {.label = "Entry Height", .minimum = 1, .maximum = 16384, .category = "Layout"});
            if (type == WidgetType::TileView)
                v.field("tile-columns", tileColumns,
                        {.label = "Columns", .minimum = 1, .maximum = 64, .category = "Layout"});
            break;
        case WidgetType::UserWidget:
            v.field("asset", userAsset,
                    {.label = "Widget",
                     .tooltip = "The Widget Blueprint placed here (its root is shown inside "
                                "this widget).",
                     .extension = ".fpsui",
                     .category = "Widget"});
            v.field("exposed-value", exposedValues,
                    {.label = "Exposed Values",
                     .tooltip = "Label=value for each property the widget exposes, for example "
                                "Title=Pause.",
                     .category = "Widget"});
            break;
        case WidgetType::EditableText:
        case WidgetType::EditableTextBox:
            v.field("text", text, {.label = "Text", .category = "Content", .maxLength = 1024});
            v.field("hint-text", hintText,
                    {.label = "Hint Text",
                     .tooltip = "Shown while the text is empty.",
                     .category = "Content",
                     .maxLength = 256});
            v.field("max-length", maxLength,
                    {.label = "Max Length",
                     .tooltip = "Code points; 0 = unlimited.",
                     .minimum = 0,
                     .maximum = 4096,
                     .category = "Content"});
            v.field("font-size", fontSize,
                    {.label = "Font Size", .minimum = 6, .maximum = 256, .category = "Appearance"});
            v.field("color", color,
                    {.label = "Text Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
            if (type == WidgetType::EditableTextBox) {
                v.field(
                    "brush-color", brushColor,
                    {.label = "Brush Color", .minimum = 0, .maximum = 1, .category = "Appearance"});
                v.field("corner-radius", cornerRadius,
                        {.label = "Corner Radius",
                         .minimum = 0,
                         .maximum = 256,
                         .category = "Appearance"});
                v.field("padding", padding,
                        {.label = "Content Padding",
                         .minimum = 0,
                         .maximum = 1024,
                         .category = "Content",
                         .vector4 = true});
            }
            v.field("size", desiredSize,
                    {.label = "Desired Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            break;
        case WidgetType::UniformGrid:
            v.field("columns", gridColumns,
                    {.label = "Columns", .minimum = 1, .maximum = 64, .category = "Layout"});
            break;
        case WidgetType::Grid:
            break;
        case WidgetType::ScrollBox:
            v.field("vertical", scrollVertical,
                    {.label = "Vertical",
                     .tooltip = "Off scrolls horizontally.",
                     .category = "Scroll"});
            v.field("scroll-step", scrollStep,
                    {.label = "Wheel Step", .minimum = 1, .maximum = 4096, .category = "Scroll"});
            v.field("scrollbar-thickness", scrollBarThickness,
                    {.label = "Scrollbar Thickness",
                     .minimum = 0,
                     .maximum = 64,
                     .category = "Scroll"});
            v.field("scrollbar-color", scrollBarColor,
                    {.label = "Scrollbar Color", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("scrollbar-track-color", scrollTrackColor,
                    {.label = "Track Color", .minimum = 0, .maximum = 1, .category = "Style"});
            break;
        case WidgetType::ProgressBar:
            v.field("value", value,
                    {.label = "Percent", .minimum = 0, .maximum = 1, .category = "Value"});
            v.field("size", desiredSize,
                    {.label = "Desired Size", .minimum = 0, .maximum = 16384, .category = "Size"});
            v.field("fill-color", fillColor,
                    {.label = "Fill Color", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("track-color", trackColor,
                    {.label = "Background Color", .minimum = 0, .maximum = 1, .category = "Style"});
            v.field("corner-radius", cornerRadius,
                    {.label = "Corner Radius", .minimum = 0, .maximum = 256, .category = "Style"});
            break;
        }
        v.field("bind", bindings,
                {.label = "Bindings",
                 .tooltip = "property=Variable, for example "
                            "visibility=Combat.HitMarker",
                 .category = "Bindings"});
    }

    // Every field of this widget type, as written to the file.
    template <typename V> void visit(V &v) {
        visitCommon(v);
        visitSlot(v, std::nullopt);
        visitProps(v);
    }
    bool operator==(const WidgetProps &) const = default;
};

struct Widget : WidgetProps {
    std::vector<Widget> children;
    bool operator==(const Widget &) const = default;
};

// A fresh widget of `type` with that type's default look and a name from `name`. These are the
// defaults the file format omits.
Widget makeWidget(WidgetType type, std::string name);
// makeWidget plus starter content (combo options, text) for widgets dragged from the palette.
Widget makePaletteWidget(WidgetType type, std::string name);

struct UiAsset {
    // Project-relative `.fpsgraph` handling this widget's events (Widget Blueprint graph); empty
    // for a purely static widget.
    std::string graph;
    // Reference resolution the DPI scale is measured against (layout units).
    Float2 designSize{1920, 1080};
    Widget root = makeWidget(WidgetType::CanvasPanel, "Root");
    // Widget animations (ADR 0063, part 11), written after the widget tree.
    std::vector<WidgetAnimation> animations;
    // Properties this widget exposes to the widgets that place it (ADR 0063, part 12): "Label=
    // Widget.property" with property text, value or checked. Instances override them by label.
    std::vector<std::string> exposed;

    template <typename V> void visit(V &v) {
        v.field("graph", graph, {.label = "Graph", .extension = ".fpsgraph", .category = "Widget"});
        v.field(
            "design-size", designSize,
            {.label = "Design Resolution", .minimum = 320, .maximum = 16384, .category = "Widget"});
        v.field("expose", exposed,
                {.label = "Exposed Properties",
                 .tooltip = "Label=Widget.property (text, value or checked). Placed User Widgets "
                            "can override them.",
                 .category = "Widget"});
    }
    bool operator==(const UiAsset &) const = default;
};

// Parses a `.fpsui` document (migrating older versions) and validates it. Throws
// std::runtime_error naming the line or field for a bad signature, unknown version, unknown or
// duplicate key, malformed value, or any validation error.
UiAsset parseUi(std::string_view text);
// Validates, then writes the document (only fields that differ from the widget defaults).
// Throws std::invalid_argument listing the first validation error.
std::string serializeUi(const UiAsset &asset);
// Structural and per-field problems, empty when the asset is valid.
std::vector<std::string> validate(const UiAsset &asset);
// Every project resource the asset names: (path, extension) as in scene::references().
std::vector<std::pair<std::string, std::string>> references(const UiAsset &asset);

// ---- Tree helpers (names are the stable widget identity, indexes are not) -------------------

Widget *findWidget(Widget &root, std::string_view name);
const Widget *findWidget(const Widget &root, std::string_view name);
Widget *findParent(Widget &root, std::string_view name);
const Widget *findParent(const Widget &root, std::string_view name);
// `base`, `base_1`, `base_2`, ... not used by any widget in `root`.
std::string uniqueName(const Widget &root, std::string_view base);
std::size_t countWidgets(const Widget &root);
// Visits every widget depth first, parents before children.
template <typename F> void forEachWidget(Widget &widget, F &&function) {
    function(widget);
    for (auto &child : widget.children)
        forEachWidget(child, function);
}
template <typename F> void forEachWidget(const Widget &widget, F &&function) {
    function(widget);
    for (const auto &child : widget.children)
        forEachWidget(child, function);
}
// Editing operations used by the designer. All return false (and change nothing) when the
// request is invalid: unknown names, a full parent, moving a widget into its own subtree, ...
bool addChild(Widget &root, std::string_view parent, Widget child, std::size_t index = SIZE_MAX);
bool removeWidget(Widget &root, std::string_view name); // the root cannot be removed
bool moveWidget(Widget &root, std::string_view name, std::string_view newParent,
                std::size_t index = SIZE_MAX);
bool renameWidget(Widget &root, std::string_view from, std::string_view to);
// Wraps `name` in a new panel/border of `type` (right-click "Wrap With").
bool wrapWidget(Widget &root, std::string_view name, WidgetType type);

// ---- User Widgets (ADR 0063, part 12) -------------------------------------------------------

// Loads a placed .fpsui by its project path; nullopt when it cannot be read or parsed.
using UserWidgetLoader = std::function<std::optional<UiAsset>(const std::string &path)>;
// A copy of `root` where every User Widget is replaced by an Overlay holding the nested asset's
// root. Nested names are prefixed with "<instance>." so they stay unique, and the instance's
// exposed overrides are applied to the nested widgets. A missing asset, a cycle (an asset that
// places itself, directly or not; `ownerPath` is the asset being expanded) or nesting deeper
// than maxDepth adds a message to `errors` and the instance expands to an empty Overlay.
Widget expandUserWidgets(const Widget &root, const UserWidgetLoader &load,
                         const std::string &ownerPath, std::vector<std::string> &errors);
// Applies one "Label=value" override to a widget of an expanded tree; false when the label or
// value is not valid for the exposed property.
bool applyExposedValue(Widget &widget, std::string_view property, std::string_view value);
// Exposure targets accepted by `expose`: text, value or checked of a matching widget type.
bool exposable(WidgetType type, std::string_view property) noexcept;

} // namespace fps::ui
