#include "engine/renderer/hud-font.hpp"
#include "engine/renderer/scalability.hpp"
#include "engine/renderer/video-settings.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace fps::renderer;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename F> std::string errorOf(F &&callable) {
    try {
        callable();
    } catch (const std::exception &error) {
        return error.what();
    }
    return {};
}

bool contains(const std::string &text, const char *needle) {
    return text.find(needle) != std::string::npos;
}

std::string goodDocument() {
    return serializeVideoSettings(VideoSettings{});
}

std::string replaceLine(std::string text, const std::string &from, const std::string &to) {
    const auto at = text.find(from);
    if (at == std::string::npos)
        throw std::runtime_error("test document lacks " + from);
    return text.replace(at, from.size(), to);
}

} // namespace

int main() {
    try {
        // ---- Presets and group mapping -------------------------------------------------------
        for (unsigned level = 0; level < qualityLevelCount; ++level) {
            const auto preset = scalabilityPreset(static_cast<QualityLevel>(level));
            for (const auto group : preset.levels)
                require(group == static_cast<QualityLevel>(level), "preset sets every group");
            require(matchingPreset(preset) == static_cast<QualityLevel>(level),
                    "a uniform setting matches its preset");
        }
        auto custom = scalabilityPreset(QualityLevel::High);
        custom[ScalabilityGroup::Shadows] = QualityLevel::Epic;
        require(!matchingPreset(custom).has_value(), "mixed levels are Custom");
        require(qualityLevelName(QualityLevel::Cinematic) == "Cinematic" &&
                    scalabilityGroupConsoleName(ScalabilityGroup::Shadows) == "sg.ShadowQuality" &&
                    scalabilityGroupConsoleName(ScalabilityGroup::AntiAliasing) ==
                        "sg.AntiAliasingQuality",
                "names follow Unreal");

        const auto low = resolveQuality(scalabilityPreset(QualityLevel::Low));
        const auto medium = resolveQuality(scalabilityPreset(QualityLevel::Medium));
        const auto high = resolveQuality(scalabilityPreset(QualityLevel::High));
        const auto epic = resolveQuality(scalabilityPreset(QualityLevel::Epic));
        const auto cine = resolveQuality(scalabilityPreset(QualityLevel::Cinematic));
        require(low.maxCascades == 1 && medium.maxCascades == 2 && high.maxCascades == 3 &&
                    epic.maxCascades == 4 && cine.maxCascades == 4,
                "cascade counts per level");
        require(low.sunShadowResolution == 1024 && high.sunShadowResolution == 2048 &&
                    cine.sunShadowResolution == 4096,
                "sun shadow resolution per level");
        require(low.antiAliasing == AntiAliasingMethod::Off &&
                    high.antiAliasing == AntiAliasingMethod::Fxaa &&
                    cine.antiAliasing != AntiAliasingMethod::TemporalReserved,
                "AA: Off at Low, FXAA above; the TAA slot is reserved, never selected");
        require(low.reflections == ReflectionMode::Off &&
                    high.reflections == ReflectionMode::SkyOnly &&
                    cine.reflections != ReflectionMode::ScreenSpaceReserved,
                "reflections: Off at Low/Medium, sky only above; SSR slot reserved");
        require(low.globalIllumination == GlobalIlluminationMode::Off &&
                    medium.globalIllumination == GlobalIlluminationMode::Ambient,
                "GI: Off at Low, ambient above");
        require(low.postProcess == PostProcessTier::Basic &&
                    medium.postProcess == PostProcessTier::Standard &&
                    high.postProcess == PostProcessTier::Full,
                "post-process tiers");
        require(high.shadowDistanceScale == 1 && high.localShadowLightScale == 1 &&
                    high.localShadowResolutionScale == 1 && high.effectPoolScale == 1 &&
                    high.viewDistanceScale == 1,
                "High is the baseline that reproduces project values");
        // Every cost-bearing parameter is monotonic Low -> Cinematic.
        const ResolvedQuality ladder[]{low, medium, high, epic, cine};
        for (int i = 1; i < 5; ++i) {
            require(ladder[i].viewDistanceScale >= ladder[i - 1].viewDistanceScale &&
                        ladder[i].maxCascades >= ladder[i - 1].maxCascades &&
                        ladder[i].sunShadowResolution >= ladder[i - 1].sunShadowResolution &&
                        ladder[i].shadowDistanceScale >= ladder[i - 1].shadowDistanceScale &&
                        ladder[i].localShadowLightScale >= ladder[i - 1].localShadowLightScale &&
                        ladder[i].effectPoolScale >= ladder[i - 1].effectPoolScale &&
                        ladder[i].maxTextureSize >= ladder[i - 1].maxTextureSize &&
                        ladder[i].maxAnisotropy >= ladder[i - 1].maxAnisotropy &&
                        ladder[i].pcfRadius >= ladder[i - 1].pcfRadius,
                    "quality never decreases from Low to Cinematic");
        }
        // Groups are independent: shadows Epic does not touch textures.
        const auto mixed = resolveQuality(custom);
        require(mixed.maxCascades == 4 && mixed.maxTextureSize == high.maxTextureSize,
                "per-group levels resolve independently");

        require(qualityError(low) == nullptr && qualityError(cine) == nullptr &&
                    qualityError(ResolvedQuality{}) == nullptr,
                "every preset resolves to usable quality values");
        {
            const auto broken = [&](auto edit) {
                auto copy = high;
                edit(copy);
                const char *field = qualityError(copy);
                return std::string(field ? field : "");
            };
            require(broken([](auto &q) { q.maxCascades = 0; }) == "max-cascades" &&
                        broken([](auto &q) { q.maxCascades = 5; }) == "max-cascades" &&
                        broken([](auto &q) { q.sunShadowResolution = 0; }) ==
                            "sun-shadow-resolution" &&
                        broken([](auto &q) { q.pcfRadius = 9; }) == "pcf-radius" &&
                        broken([](auto &q) { q.viewDistanceScale = 0; }) == "view-distance-scale" &&
                        broken([](auto &q) { q.effectPoolScale = std::nanf(""); }) ==
                            "effect-pool-scale" &&
                        broken([](auto &q) { q.maxTextureSize = 0; }) == "max-texture-size" &&
                        broken([](auto &q) { q.maxAnisotropy = 0; }) == "max-anisotropy" &&
                        broken([](auto &q) { q.maxAnisotropy = 6; }) == "max-anisotropy" &&
                        broken([](auto &q) { q.maxAnisotropy = 32; }) == "max-anisotropy" &&
                        broken([](auto &q) { q.reflections = static_cast<ReflectionMode>(9); }) ==
                            "reflections",
                    "unusable quality values are named");
        }
        PostProcessSettings post;
        post.contrast = 1.2f;
        post.saturation = 1.3f;
        post.vignette = 0.4f;
        post.fxaa = true;
        auto limited = applyQuality(post, low);
        require(!limited.fxaa && limited.contrast == 1 && limited.saturation == 1 &&
                    limited.vignette == 0,
                "Low drops FXAA and grading");
        limited = applyQuality(post, medium);
        require(limited.fxaa && limited.contrast == 1.2f && limited.vignette == 0,
                "Medium keeps grading, drops the vignette");
        require(applyQuality(post, high) == post, "High leaves the scene's post process alone");
        post.fxaa = false;
        require(!applyQuality(post, epic).fxaa, "quality never turns FXAA on over the scene");

        // ---- Budgets, pools, textures --------------------------------------------------------
        const LocalShadowBudget project{8, 512, 24};
        require(scaleLocalShadowBudget(project, high) == project, "High keeps the project budget");
        const auto lowBudget = scaleLocalShadowBudget(project, low);
        require(lowBudget.maxLights == 2 && lowBudget.resolution == 256 && lowBudget.layers == 6,
                "Low shrinks the local shadow budget but keeps one Point light's layers");
        const auto cineBudget = scaleLocalShadowBudget(project, cine);
        require(cineBudget.maxLights == 16 && cineBudget.resolution == 1024 &&
                    cineBudget.layers == 48,
                "Cinematic grows the budget");
        require(scaleLocalShadowBudget({0, 512, 0}, cine).maxLights == 0 &&
                    scaleLocalShadowBudget({0, 512, 0}, cine).layers == 0,
                "a project with no local shadows stays at none");
        require(scaleLocalShadowBudget({32, 4096, 96}, cine).maxLights == 32 &&
                    scaleLocalShadowBudget({32, 4096, 96}, cine).resolution == 4096 &&
                    scaleLocalShadowBudget({32, 4096, 96}, cine).layers == 96,
                "scaled budgets stay inside the renderer limits");
        require(scaleEffectPool(288, 0.25f, 4096) == 72 && scaleEffectPool(1, 0.25f, 64) == 1 &&
                    scaleEffectPool(0, 2.0f, 64) == 0 && scaleEffectPool(64, 2.0f, 64) == 64 &&
                    scaleEffectPool(12, 1.0f, 256) == 12,
                "effect pools scale, keep zero at zero and respect the maximum");

        require(cappedTextureSize(2048, 1024, 2048) == TextureSize{2048, 1024} &&
                    cappedTextureSize(2048, 1024, 512) == TextureSize{512, 256} &&
                    cappedTextureSize(1000, 700, 256) == TextureSize{250, 175} &&
                    cappedTextureSize(3, 3, 1) == TextureSize{1, 1},
                "texture cap halves until it fits, preserving aspect");
        require(textureMipLevels(1, 1) == 1 && textureMipLevels(2, 1) == 2 &&
                    textureMipLevels(1024, 1024) == 11 && textureMipLevels(1000, 700) == 10 &&
                    textureMipLevels(1, 4096) == 13,
                "mip chains run down to 1x1 from the longer side");
        require(low.maxAnisotropy == 1 && high.maxAnisotropy == 8 && cine.maxAnisotropy == 16,
                "Textures level selects anisotropic filtering");
        {
            std::vector<std::uint8_t> pixels(4 * 4 * 4);
            for (std::size_t texel = 0; texel < 16; ++texel) {
                const std::uint8_t value = static_cast<std::uint8_t>(texel < 8 ? 10 : 250);
                pixels[texel * 4] = value;
                pixels[texel * 4 + 1] = static_cast<std::uint8_t>(texel);
                pixels[texel * 4 + 2] = 7;
                pixels[texel * 4 + 3] = 255;
            }
            const auto same = downscaleRgba8(pixels, 4, 4, {4, 4});
            require(same == pixels, "no reduction returns the source");
            const auto half = downscaleRgba8(pixels, 4, 4, {2, 2});
            require(half.size() == 16 && half[0] == 10 && half[2 * 4 + 0] == 250 &&
                        half[3] == 255 && half[2] == 7,
                    "a 2x box filter averages 2x2 blocks");
            require(half[1] == 3, "block average of green rows 0,1,4,5 is (0+1+4+5)/4 = 2.5 -> 3");
            const auto odd =
                downscaleRgba8(std::vector<std::uint8_t>(3 * 3 * 4, 100), 3, 3, {2, 2});
            require(odd.size() == 16 && odd[0] == 100 && odd[12] == 100,
                    "odd sizes average the texels that exist");
            require(!errorOf([&] { (void)downscaleRgba8(pixels, 4, 4, {8, 8}); }).empty() &&
                        !errorOf([&] { (void)downscaleRgba8(pixels, 5, 4, {2, 2}); }).empty(),
                    "bad downscale input is rejected");
        }
        require(std::abs(verticalFovFromHorizontal(90, 16.0f / 9.0f) - 1.0243f) < 1e-3f &&
                    std::abs(verticalFovFromHorizontal(90, 1.0f) - 1.5708f) < 1e-3f,
                "horizontal FOV converts to vertical for the aspect");

        // ---- Settings file -------------------------------------------------------------------
        VideoSettings defaults;
        require(defaults.scalability == scalabilityPreset(QualityLevel::High) &&
                    defaults.resolutionScale == 100 && defaults.maxFps == 0 && !defaults.vsync &&
                    defaults.windowMode == WindowMode::Windowed && defaults.fieldOfView == 90,
                "defaults: High, 100%, unlimited, VSync off, windowed, FOV 90");
        require(videoSettingsError(defaults) == nullptr, "defaults are valid");
        const auto text = serializeVideoSettings(defaults);
        require(text.rfind("fps-video-settings 1\n", 0) == 0, "header carries the version");
        require(parseVideoSettings(text) == defaults, "defaults round-trip");

        VideoSettings changed;
        changed.scalability = scalabilityPreset(QualityLevel::Epic);
        changed.scalability[ScalabilityGroup::Shadows] = QualityLevel::Low;
        changed.scalability[ScalabilityGroup::Textures] = QualityLevel::Cinematic;
        changed.resolutionScale = 66.5f;
        changed.maxFps = 144;
        changed.vsync = true;
        changed.windowMode = WindowMode::Borderless;
        changed.fieldOfView = 103.5f;
        require(parseVideoSettings(serializeVideoSettings(changed)) == changed,
                "changed settings round-trip");
        require(serializeVideoSettings(parseVideoSettings(serializeVideoSettings(changed))) ==
                    serializeVideoSettings(changed),
                "serialization is stable");
        {
            std::string crlf;
            for (const char character : text) {
                if (character == '\n')
                    crlf += '\r';
                crlf += character;
            }
            require(parseVideoSettings(crlf) == defaults, "CRLF line endings load");
        }

        const auto bad = [&](const std::string &document, const char *expected) {
            const auto message = errorOf([&] { (void)parseVideoSettings(document); });
            require(!message.empty() && contains(message, expected), expected);
        };
        bad("", "fps-video-settings");
        bad("fps-scene 1\n", "fps-video-settings");
        bad(replaceLine(text, "fps-video-settings 1", "fps-video-settings 2"),
            "unsupported version 2 for fps-video-settings; expected 1..1");
        bad(replaceLine(text, "fps-video-settings 1", "fps-video-settings 0"),
            "unsupported version");
        bad(text + "bogus 1\n", "unknown key 'bogus'");
        bad(text + "vsync 1\n", "duplicate key 'vsync'");
        bad(replaceLine(text, "vsync 0\n", ""), "missing keys");
        bad(replaceLine(text, "vsync 0", "vsync 2"), "vsync must be 0 or 1");
        bad(replaceLine(text, "shadows 2", "shadows 5"), "shadows must be a quality level 0..4");
        bad(replaceLine(text, "shadows 2", "shadows 1.5"), "shadows must be a quality level");
        bad(replaceLine(text, "shadows 2", "shadows x"), "shadows must be a quality level");
        bad(replaceLine(text, "resolution-scale 100", "resolution-scale 10"),
            "resolution-scale must be 25..200");
        bad(replaceLine(text, "resolution-scale 100", "resolution-scale nan"),
            "resolution-scale must be 25..200");
        bad(replaceLine(text, "max-fps 0", "max-fps 5"), "max-fps must be");
        bad(replaceLine(text, "max-fps 0", "max-fps 2000"), "max-fps must be");
        bad(replaceLine(text, "window-mode windowed", "window-mode maximised"),
            "window-mode must be");
        bad(replaceLine(text, "field-of-view 90", "field-of-view 200"),
            "field-of-view must be 60..120");
        bad(replaceLine(text, "field-of-view 90", "field-of-view"), "malformed line");
        require(!errorOf([&] {
                     VideoSettings invalid;
                     invalid.fieldOfView = 5;
                     (void)serializeVideoSettings(invalid);
                 }).empty(),
                "serializing an out-of-range value throws");
        VideoSettings invalid;
        invalid.maxFps = 5;
        require(std::string(videoSettingsError(invalid)) == "max-fps",
                "validation names the field");

        const auto directory = std::filesystem::temp_directory_path() / "fps-video-settings-tests";
        std::filesystem::remove_all(directory);
        const auto file = directory / "nested" / videoSettingsFileName;
        std::string diagnostic = "stale";
        require(loadVideoSettings(file, diagnostic) == defaults && diagnostic.empty(),
                "a missing file yields defaults without a diagnostic");
        require(saveVideoSettings(file, changed).empty(), "save creates directories and writes");
        require(loadVideoSettings(file, diagnostic) == changed && diagnostic.empty(),
                "saved settings load back");
        require(!std::filesystem::exists(file.string() + ".tmp"), "no temporary file is left");
        require(saveVideoSettings(file, defaults).empty() &&
                    loadVideoSettings(file, diagnostic) == defaults,
                "saving replaces the previous file");
        {
            std::ofstream broken(file, std::ios::binary | std::ios::trunc);
            broken << "fps-video-settings 1\nvsync maybe\n";
        }
        require(loadVideoSettings(file, diagnostic) == defaults &&
                    contains(diagnostic, "using defaults") && contains(diagnostic, "vsync"),
                "an invalid file falls back to defaults with a diagnostic");
        require(contains(saveVideoSettings(file, invalid), "max-fps"),
                "saving invalid settings reports the field and writes nothing");
        std::filesystem::remove_all(directory);

        // ---- Console variables ---------------------------------------------------------------
        VideoSettings cvars;
        auto run = [&](const char *line) { return applyVideoConsoleCommand(cvars, line); };
        auto result = run("r.VSync 1");
        require(result.handled && result.changed && cvars.vsync && result.message == "r.VSync = 1",
                "r.VSync 1");
        result = run("R.VSYNC");
        require(result.handled && !result.changed && result.message == "r.VSync = 1",
                "names are case-insensitive; a bare name prints the value");
        result = run("r.VSync 1");
        require(result.handled && !result.changed, "setting the same value reports no change");
        result = run("r.VSync 7");
        require(result.handled && !result.changed && cvars.vsync &&
                    contains(result.message.c_str(), "expected 0 or 1"),
                "an invalid value is rejected and keeps the old one");
        result = run("r.VSync 1 2");
        require(result.handled && !result.changed &&
                    contains(result.message.c_str(), "at most one"),
                "extra tokens are rejected");
        result = run("r.ScreenPercentage 75");
        require(result.changed && cvars.resolutionScale == 75, "r.ScreenPercentage");
        result = run("r.ScreenPercentage 10");
        require(!result.changed && cvars.resolutionScale == 75 &&
                    contains(result.message.c_str(), "25..200"),
                "r.ScreenPercentage range");
        result = run("r.ScreenPercentage abc");
        require(!result.changed && cvars.resolutionScale == 75, "r.ScreenPercentage garbage");
        result = run("t.MaxFPS 120");
        require(result.changed && cvars.maxFps == 120, "t.MaxFPS");
        result = run("t.MaxFPS 0");
        require(result.changed && cvars.maxFps == 0, "t.MaxFPS 0 is unlimited");
        result = run("t.MaxFPS 3");
        require(!result.changed && cvars.maxFps == 0, "t.MaxFPS range");
        result = run("fov 100");
        require(result.changed && cvars.fieldOfView == 100, "fov");
        result = run("fov 10");
        require(!result.changed && cvars.fieldOfView == 100, "fov range");
        result = run("r.FullScreenMode 0");
        require(result.changed && cvars.windowMode == WindowMode::Fullscreen,
                "mode 0 is fullscreen");
        result = run("r.FullScreenMode 1");
        require(cvars.windowMode == WindowMode::Borderless, "mode 1 is windowed fullscreen");
        result = run("r.FullScreenMode 2");
        require(cvars.windowMode == WindowMode::Windowed, "mode 2 is windowed");
        result = run("r.FullScreenMode 3");
        require(!result.changed && cvars.windowMode == WindowMode::Windowed, "mode 3 is rejected");
        result = run("sg.ShadowQuality 4");
        require(result.changed &&
                    cvars.scalability[ScalabilityGroup::Shadows] == QualityLevel::Cinematic &&
                    cvars.scalability[ScalabilityGroup::Textures] == QualityLevel::High &&
                    result.message == "sg.ShadowQuality = 4 (Cinematic)",
                "sg.ShadowQuality sets one group only");
        result = run("sg.shadowquality epic");
        require(cvars.scalability[ScalabilityGroup::Shadows] == QualityLevel::Epic,
                "level names work");
        result = run("sg.ShadowQuality 5");
        require(!result.changed &&
                    cvars.scalability[ScalabilityGroup::Shadows] == QualityLevel::Epic,
                "sg.* range");
        for (unsigned group = 0; group < scalabilityGroupCount; ++group) {
            const std::string name(
                scalabilityGroupConsoleName(static_cast<ScalabilityGroup>(group)));
            result = run((name + " 0").c_str());
            require(result.handled && cvars.scalability.levels[group] == QualityLevel::Low,
                    "every sg.* group is a console variable");
        }
        result = run("scalability 3");
        require(result.changed && cvars.scalability == scalabilityPreset(QualityLevel::Epic),
                "scalability 3 sets the Epic preset");
        result = run("scalability low");
        require(cvars.scalability == scalabilityPreset(QualityLevel::Low), "scalability low");
        result = run("scalability cine");
        require(cvars.scalability == scalabilityPreset(QualityLevel::Cinematic),
                "scalability cine");
        result = run("scalability 9");
        require(!result.changed && cvars.scalability == scalabilityPreset(QualityLevel::Cinematic),
                "scalability range");
        result = run("scalability");
        require(result.handled && contains(result.message.c_str(), "Shadows=Cinematic"),
                "scalability prints groups");
        result = run("some.other.cvar 1");
        require(!result.handled && !result.changed, "other commands are not handled");
        result = run("");
        require(!result.handled, "empty lines are not handled");
        require(videoConsoleHelp().size() == 6 + scalabilityGroupCount,
                "help lists every variable");

        // ---- Menu model ----------------------------------------------------------------------
        VideoMenu menu;
        const auto rows = menu.lines();
        require(rows.size() == menu.rowCount() && rows.front().selected &&
                    rows.front().text == "> QUALITY PRESET: HIGH",
                "the menu starts on the preset row");
        for (const auto &row : rows)
            for (const char character : row.text)
                require((character >= 'A' && character <= 'Z') ||
                            (character >= '0' && character <= '9') || character == ' ' ||
                            character == ':' || character == '>' || character == '%' ||
                            character == '-' || character == '.',
                        "menu text stays inside the HUD font's characters");
        for (const auto &row : rows)
            for (const char character : row.text)
                require(character == ' ' || hudGlyph(character) != 0,
                        "every menu character has a HUD font glyph");
        for (const char character :
             std::string("VIDEO SETTINGS UP DOWN SELECT LEFT RIGHT CHANGE ESC CLOSE"))
            require(character == ' ' || hudGlyph(character) != 0,
                    "the menu title and footer have HUD font glyphs");
        require(hudGlyph('a') == hudGlyph('A') && hudGlyph('0') == 31599 && hudGlyph('/') == 4772 &&
                    hudGlyph('A') != hudGlyph('0') && hudGlyph('@') == 0,
                "the HUD font keeps its digits and maps lower case to capitals");
        require(menu.handleKey(MenuKey::Right) &&
                    menu.settings().scalability == scalabilityPreset(QualityLevel::Epic),
                "Right on the preset row raises every group");
        require(!menu.handleKey(MenuKey::Down) && menu.selectedRow() == 1,
                "Down moves the selection");
        require(menu.handleKey(MenuKey::Left) &&
                    !matchingPreset(menu.settings().scalability).has_value(),
                "changing one group makes the preset Custom");
        require(menu.lines().front().text == "  QUALITY PRESET: CUSTOM", "Custom is shown");
        require(!menu.handleKey(MenuKey::Up) && !menu.handleKey(MenuKey::Up) &&
                    menu.selectedRow() == menu.rowCount() - 1,
                "Up wraps to the last row");
        require(!menu.handleKey(MenuKey::Down) && menu.selectedRow() == 0,
                "Down wraps to the first row");
        VideoMenu steps;
        for (int i = 0; i < 9; ++i)
            steps.handleKey(MenuKey::Down);
        require(steps.lines()[9].text == "> RESOLUTION SCALE: 100%", "resolution row");
        steps.handleKey(MenuKey::Left);
        require(steps.settings().resolutionScale == 90, "resolution steps down");
        for (int i = 0; i < 20; ++i)
            steps.handleKey(MenuKey::Left);
        require(steps.settings().resolutionScale == 50, "resolution clamps at the minimum");
        steps.handleKey(MenuKey::Down);
        steps.handleKey(MenuKey::Right);
        require(steps.settings().maxFps == 30 &&
                    steps.lines()[10].text == "> FRAME RATE LIMIT: 30 FPS",
                "frame-rate limit steps from unlimited");
        steps.handleKey(MenuKey::Down);
        steps.handleKey(MenuKey::Confirm);
        require(steps.settings().vsync && steps.lines()[11].text == "> VSYNC: ON", "VSync toggles");
        steps.handleKey(MenuKey::Down);
        steps.handleKey(MenuKey::Right);
        require(steps.settings().windowMode == WindowMode::Borderless, "window mode cycles");
        steps.handleKey(MenuKey::Left);
        steps.handleKey(MenuKey::Left);
        require(steps.settings().windowMode == WindowMode::Fullscreen, "window mode wraps");
        steps.handleKey(MenuKey::Down);
        steps.handleKey(MenuKey::Right);
        require(steps.settings().fieldOfView == 95, "FOV steps by five");
        for (int i = 0; i < 20; ++i)
            steps.handleKey(MenuKey::Right);
        require(steps.settings().fieldOfView == 120, "FOV clamps at the maximum");
        require(videoSettingsError(steps.settings()) == nullptr,
                "the menu only produces valid settings");
        steps.handleKey(MenuKey::Down);
        require(!steps.closeRequested(), "not closing yet");
        steps.handleKey(MenuKey::Confirm);
        require(steps.closeRequested(), "Confirm on Close closes");
        steps.clearCloseRequest();
        steps.handleKey(MenuKey::Back);
        require(steps.closeRequested(), "Back closes");
        steps.setSettings(VideoSettings{});
        require(steps.settings() == VideoSettings{}, "settings can be replaced");

        std::cout << "Scalability presets, user.fpsvideo, console variables and menu passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
