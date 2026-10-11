#include "projects/fps-editor/details-categories.hpp"
#include "projects/fps-editor/studio-theme.hpp"
#include "projects/fps-editor/workspace-layout.hpp"

#include <cstdlib>
#include <iostream>

// assert() is compiled out in Release; this suite must run in both configurations.
#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "CHECK failed: " #cond " line " << __LINE__ << '\n';                      \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

using namespace fps::editor;

int main() {
    constexpr auto d = studio::dark();
    static_assert(studio::pack({1, 2, 3, 4}) == 0x04030201u);
    CHECK(d.area.r == 0x30 && d.fieldNumber.r == 0x54 && d.accent.b == 0xb3);
    CHECK(d.activeObject.r == 0xff && d.activeObject.g == 0xaf);
    for (const auto &p : {studio::dark(), studio::light()}) {
        for (auto bg : {p.area, p.header, p.fieldNumber, p.fieldText})
            CHECK(studio::contrastRatio(p.text, bg) >= 4.5f);
        CHECK(studio::contrastRatio(p.textDisabled, p.area) >= 2.0f);
    }
    CHECK(studio::contrastRatio(d.text, d.text) < 1.01f);
    CHECK(studio::metrics::fieldRounding < studio::metrics::panelRounding);

    auto set = WorkspaceSet::defaults();
    CHECK(set.layouts[1].dockExpanded && !set.layouts[0].dockExpanded);
    EditorLayoutSettings live = set.layouts[0];
    live.rightWidth = 400;
    auto applied = set.switchTo(1, live);
    CHECK(set.active == 1 && applied.rightWidth == 360);
    auto back = set.switchTo(0, applied);
    CHECK(back.rightWidth == 400);
    CHECK(set.switchTo(99, back).rightWidth == 400 && set.active == 0);

    set.layouts[3].outlinerHeight = 222;
    set.layouts[3].surfaceSnap = true;
    set.active = 3;
    const auto parsed = parseWorkspaces(serializeWorkspaces(set));
    CHECK(parsed.active == 3 && parsed.layouts[3].outlinerHeight == 222);
    CHECK(parsed.layouts[3].surfaceSnap && parsed.layouts[1].rightWidth == 360);

    const auto def = WorkspaceSet::defaults();
    CHECK(parseWorkspaces("").layouts[1].rightWidth == def.layouts[1].rightWidth);
    CHECK(parseWorkspaces("fps-editor-workspaces 2 0\n").active == 0);
    CHECK(parseWorkspaces("fps-editor-workspaces 1 9\n").active == 0);
    auto text = serializeWorkspaces(set);
    text.resize(text.size() / 2);
    CHECK(parseWorkspaces(text).active == 0);
    auto bad = serializeWorkspaces(set);
    bad.replace(bad.find('\n') + 1, 3, "-5 ");
    CHECK(parseWorkspaces(bad).active == 0);

    using namespace fps::editor::ui;
    CHECK(sectionCategory("World Settings  /  Lighting") == DetailWorld);
    CHECK(sectionCategory("Transform") == DetailObject);
    CHECK(sectionCategory("Collision") == DetailPhysics);
    CHECK(sectionCategory("Rendering") == DetailRender);
    CHECK(sectionCategory("Gameplay") == DetailGameplay);
    CHECK(sectionVisible(DetailAll, DetailPhysics));
    CHECK(sectionVisible(DetailPhysics, DetailPhysics) &&
          !sectionVisible(DetailPhysics, DetailObject));
}
