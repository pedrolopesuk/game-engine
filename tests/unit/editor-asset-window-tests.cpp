#include "projects/fps-editor/asset-window-prefs.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace fps::editor;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::abs(a - b) < 1e-3f;
}

const std::vector<DesktopMonitor> twoMonitors{{0, 0, 1920, 1040, true},
                                              {1920, 0, 2560, 1400, false}};

void defaultsAreSeparateWindows() {
    const AssetWindowPrefs prefs;
    require(prefs.mode == AssetEditorHostMode::SeparateWindow,
            "asset editors open in their own OS window by default");
    require(parseAssetWindowPrefs("") == AssetWindowPrefs{}, "missing file keeps the defaults");
    require(parseAssetWindowPrefs("garbage 1 mode docked") == AssetWindowPrefs{},
            "foreign signature keeps the defaults");
    require(parseAssetWindowPrefs("fps-asset-windows 2 mode docked") == AssetWindowPrefs{},
            "unknown version keeps the defaults");
    require(otherAssetHostMode(AssetEditorHostMode::SeparateWindow) ==
                AssetEditorHostMode::DockedInMain,
            "separate toggles to docked");
    require(otherAssetHostMode(AssetEditorHostMode::DockedInMain) ==
                AssetEditorHostMode::SeparateWindow,
            "docked toggles to separate");
}

void lastChoiceAndRectsRoundTrip() {
    AssetWindowPrefs prefs;
    prefs.mode = AssetEditorHostMode::DockedInMain;
    require(prefs.remember("ui/hud.fpsui", {2100, 120, 1280, 800}), "a new rect is stored");
    require(prefs.remember("blueprints/crate with space.fpsblueprint", {40, 50, 700, 500}),
            "keys with spaces are stored");
    require(!prefs.remember("ui/hud.fpsui", {2100, 120, 1280, 800}),
            "an unchanged rect reports no change");
    const auto parsed = parseAssetWindowPrefs(serializeAssetWindowPrefs(prefs));
    require(parsed == prefs, "preferences round-trip exactly");
    require(parsed.mode == AssetEditorHostMode::DockedInMain, "the last mode choice persists");
    const auto *hud = parsed.find("ui/hud.fpsui");
    require(hud && near(hud->x, 2100) && near(hud->width, 1280), "per-asset rect persists");
    require(parsed.find("blueprints/crate with space.fpsblueprint") != nullptr,
            "a key with spaces survives the round trip");
    require(parsed.find("other.fpsui") == nullptr, "unknown assets have no stored rect");
}

void invalidRectsAreSkippedAndBounded() {
    const auto parsed = parseAssetWindowPrefs("fps-asset-windows 1\nmode separate\n"
                                              "rect 10 20 300 200 good.fpsui\n"
                                              "rect nan 0 100 100 bad.fpsui\n"
                                              "rect 0 0 -5 100 negative.fpsui\n"
                                              "rect 1 2 3\n"
                                              "rect 5 5 400 300 \n");
    require(parsed.rects.size() == 1 && parsed.rects[0].key == "good.fpsui",
            "only well-formed rect lines survive");
    AssetWindowPrefs prefs;
    for (std::size_t i = 0; i < maxRememberedAssetWindows + 10; ++i)
        prefs.remember("asset" + std::to_string(i), {0, 0, 400, 300});
    require(prefs.rects.size() == maxRememberedAssetWindows, "remembered windows are bounded");
    require(prefs.find("asset0") == nullptr && prefs.find("asset73") != nullptr,
            "the least recently used rects are dropped first");
    require(!prefs.remember("zero", {0, 0, 0, 10}), "an empty rect is never stored");
    require(!prefs.remember("", {0, 0, 10, 10}), "an empty key is never stored");
}

void restoresRectOnTheMonitorItWasOn() {
    // The window was last on the second monitor; it comes back exactly there.
    const EditorRect stored{2100, 120, 1280, 800};
    const auto placed = placeAssetWindow(&stored, twoMonitors, 760, 620);
    require(near(placed.x, 2100) && near(placed.y, 120) && near(placed.width, 1280) &&
                near(placed.height, 800),
            "a reachable stored rect is restored unchanged");
}

void movesWindowsOffUnpluggedMonitors() {
    const EditorRect stored{2100, 120, 1280, 800};
    const std::vector<DesktopMonitor> oneMonitor{{0, 0, 1920, 1040, true}};
    const auto placed = placeAssetWindow(&stored, oneMonitor, 760, 620);
    require(near(placed.width, 760) && near(placed.height, 620),
            "a relocated window uses the default size");
    require(near(placed.x, (1920 - 760) * .5f) && near(placed.y, (1040 - 620) * .5f),
            "a window whose monitor is gone is centred on the primary monitor");
    const EditorRect above{100, -3000, 800, 600};
    const auto recovered = placeAssetWindow(&above, oneMonitor, 760, 620);
    require(recovered.y >= 0, "a window above every monitor is recovered");
}

void firstOpenIsCentredOnThePrimaryMonitor() {
    const auto first = placeAssetWindow(nullptr, twoMonitors, 760, 620);
    require(near(first.x, (1920 - 760) * .5f) && near(first.y, (1040 - 620) * .5f),
            "a first open is centred on the primary monitor");
    const std::vector<DesktopMonitor> secondPrimary{{0, 0, 1280, 720, false},
                                                    {1280, 0, 1920, 1080, true}};
    const auto onPrimary = placeAssetWindow(nullptr, secondPrimary, 800, 600);
    require(near(onPrimary.x, 1280 + (1920 - 800) * .5f), "the primary flag wins over list order");
    const auto noMonitors = placeAssetWindow(nullptr, {}, 800, 600);
    require(noMonitors.width == 800 && noMonitors.height == 600,
            "missing monitor info falls back to a sane default");
    const EditorRect nan{std::numeric_limits<float>::quiet_NaN(), 0, 500, 400};
    const auto fromNan = placeAssetWindow(&nan, twoMonitors, 760, 620);
    require(near(fromNan.width, 760), "non-finite stored rects are ignored");
}

void oversizedWindowsShrinkToTheirMonitor() {
    const EditorRect stored{0, 0, 9000, 9000};
    const auto placed = placeAssetWindow(&stored, twoMonitors, 760, 620);
    require(placed.width <= 1920 && placed.height <= 1040,
            "an oversized window is clamped to its monitor");
}

void titlesNameTheAssetAndType() {
    require(assetWindowTitle("hud.fpsui", "UI Designer") == "hud.fpsui - UI Designer",
            "title is '<asset name> - <type>'");
    require(assetWindowTitle("crate.fpsblueprint", "Blueprint Editor") ==
                "crate.fpsblueprint - Blueprint Editor",
            "blueprint title");
}

void everyAssetTypeHasAHost() {
    struct Row {
        const char *extension;
        AssetEditorHostKind host;
    };
    const Row rows[]{{".fpsobj", AssetEditorHostKind::Blueprint},
                     {".fpsui", AssetEditorHostKind::UiDesigner},
                     {".fpstable", AssetEditorHostKind::DataTable},
                     {".fptags", AssetEditorHostKind::GameplayTags},
                     {".fpsbt", AssetEditorHostKind::BehaviorTree},
                     {".fpsbb", AssetEditorHostKind::Blackboard},
                     {".fpsmat", AssetEditorHostKind::GameplayAsset},
                     {".fpsphysmat", AssetEditorHostKind::GameplayAsset},
                     {".fpsfx", AssetEditorHostKind::GameplayAsset},
                     {".fpscue", AssetEditorHostKind::GameplayAsset},
                     {".fpsdestruct", AssetEditorHostKind::GameplayAsset},
                     {".fpssettings", AssetEditorHostKind::GameplayAsset},
                     {".fpschar", AssetEditorHostKind::GameplayAsset},
                     {".fpsweapon", AssetEditorHostKind::GameplayAsset},
                     {".fpsgamemode", AssetEditorHostKind::GameplayAsset},
                     {".fpsmove", AssetEditorHostKind::GameplayAsset},
                     // No editor exists for these formats: they are not in-window panels either.
                     {".fpsinput", AssetEditorHostKind::None},
                     {".fpsgraph", AssetEditorHostKind::None}, // edited inside the UI Designer
                     {".fpanim", AssetEditorHostKind::None},
                     {".fpsnav", AssetEditorHostKind::None},
                     {".fpsmesh", AssetEditorHostKind::None},
                     {".fps", AssetEditorHostKind::None},
                     {".wav", AssetEditorHostKind::None}};
    for (const auto &row : rows)
        require(assetEditorForExtension(row.extension) == row.host,
                (std::string("asset type routes to its editor host: ") + row.extension).c_str());
}

} // namespace

int main() {
    try {
        defaultsAreSeparateWindows();
        lastChoiceAndRectsRoundTrip();
        invalidRectsAreSkippedAndBounded();
        restoresRectOnTheMonitorItWasOn();
        movesWindowsOffUnpluggedMonitors();
        firstOpenIsCentredOnThePrimaryMonitor();
        oversizedWindowsShrinkToTheirMonitor();
        titlesNameTheAssetAndType();
        everyAssetTypeHasAHost();
    } catch (const std::exception &error) {
        std::cerr << "editor asset window test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "editor asset window tests passed\n";
    return 0;
}
