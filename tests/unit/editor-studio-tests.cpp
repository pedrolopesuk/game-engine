#include "projects/fps-editor/details-categories.hpp"
#include "projects/fps-editor/outliner-visibility.hpp"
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
namespace scene = fps::scene;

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

    // Outliner toggles: hidden/locked inherit from ancestors and gate render and picking.
    std::vector<scene::Entity> entities(3);
    entities[0].id = 1;
    entities[1].id = 2;
    entities[1].parent = 1;
    entities[2].id = 3;
    OutlinerVisibility vis;
    CHECK(OutlinerVisibility::toggle(vis.hidden, 1));
    CHECK(vis.isHidden(entities, 2) && !vis.isHidden(entities, 3));
    auto render = entities;
    vis.applyToRender(render);
    CHECK(!render[0].mesh && !render[1].mesh && render[2].mesh);
    CHECK(vis.pickable(entities).size() == 1);
    CHECK(!OutlinerVisibility::toggle(vis.hidden, 1));
    OutlinerVisibility::toggle(vis.locked, 3);
    CHECK(vis.pickable(entities).size() == 2 && vis.isLocked(entities, 3));

    // Area types: swapping through the header switcher, persisted per workspace (format v2).
    EditorLayoutSettings areas;
    CHECK(rightAreaType(areas, RightAreaSlot::Top) == RightAreaType::Outliner);
    setRightAreaType(areas, RightAreaSlot::Top, RightAreaType::Details);
    CHECK(areas.detailsOnTop &&
          rightAreaType(areas, RightAreaSlot::Bottom) == RightAreaType::Outliner);
    setRightAreaType(areas, RightAreaSlot::Bottom, RightAreaType::Details);
    CHECK(!areas.detailsOnTop);
    auto withAreas = WorkspaceSet::defaults();
    CHECK(withAreas.layouts[4].detailsOnTop && !withAreas.layouts[0].detailsOnTop);
    CHECK(parseWorkspaces(serializeWorkspaces(withAreas)).layouts[4].detailsOnTop);
    // Version 1 files (no area field) still load.
    CHECK(parseWorkspaces("fps-editor-workspaces 1 2\n"
                          "0 0 0 0 0 0\n0 0 0 0 0 0\n0 0 0 0 0 0\n0 0 0 0 0 0\n0 0 0 0 0 0\n"
                          "0 0 0 0 0 0\n")
              .active == 2);
}
