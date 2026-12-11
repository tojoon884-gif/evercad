// Records a session into a View (no window, no GL), replays the resulting command log into a fresh View and
// checks that the two models are identical.
#include "app/Replay.h"
#include "core/Picking.h"
#include "core/Units.h"
#include "core/Serialize.h"
#include "io/EvcFormat.h"

#include <filesystem>
#include <string>
#include <vector>

#include <cmath>
#include <cstdio>

static int g_fail = 0;
#define CHECK(c)                                                                  \
    do {                                                                          \
        if (!(c)) {                                                               \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #c);            \
            ++g_fail;                                                             \
        }                                                                         \
    } while (0)

static bool same(const Vec3& a, const Vec3& b) { return (a - b).length() < 1e-5f; }

static bool sameDoc(const Document& a, const Document& b) {
    if (a.edges().size() != b.edges().size() || a.faces().size() != b.faces().size()) return false;
    for (size_t i = 0; i < a.edges().size(); ++i)
        if (!same(a.edges()[i].a, b.edges()[i].a) || !same(a.edges()[i].b, b.edges()[i].b)) return false;
    for (size_t i = 0; i < a.faces().size(); ++i) {
        if (a.faces()[i].verts.size() != b.faces()[i].verts.size()) return false;
        for (size_t k = 0; k < a.faces()[i].verts.size(); ++k)
            if (!same(a.faces()[i].verts[k], b.faces()[i].verts[k])) return false;
    }
    return true;
}

static void click(View& v, int x, int y, unsigned mods = 0) {
    v.mouseMove(IPoint(x, y), Modifiers(mods));
    v.mouseDown(IPoint(x, y), Modifiers(mods));
    v.mouseUp(IPoint(x, y), Modifiers(mods));
}

static void type(View& v, const char* text) {
    for (const char* p = text; *p; ++p) v.valueChar((unsigned)*p);
}

// A library part (a 1 x 0.5 x 2 m box whose origin is its back-left floor corner) placed with the Place tool:
// one click inserts it as a group at the snapped point, Left arrow turns it, Select comes back afterwards; the
// command log replays it (the part is read again from its file).
static void testPlacePart() {
    Document part;
    const Vec3 p[8] = {{0, -0.5f, 0}, {1, -0.5f, 0}, {1, 0, 0}, {0, 0, 0}, {0, -0.5f, 2}, {1, -0.5f, 2}, {1, 0, 2}, {0, 0, 2}};
    const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    for (const auto& f : q) {
        Face face;
        for (int i : f) face.verts.push_back(p[i]);
        part.addFace(face);
    }
    const std::string file = (std::filesystem::temp_directory_path() / "evercad_test_part.evc").u8string();
    std::string err;
    CHECK(EvcFormat().exportFile(file, part, err));

    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    a.startPlacing(part, "test part", file);
    CHECK(a.toolId() == "place");
    a.keyPress(Key::Left);  // +90 degrees: the part now extends to -x and +y... from the click
    click(a, 450, 300);
    CHECK(a.toolId() == "select");
    CHECK(a.document().faces().size() == 6 && a.document().edges().size() == 12);
    Vec3 lo, hi;
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs((hi.x() - lo.x()) - 0.5f) < 1e-4f && std::fabs((hi.y() - lo.y()) - 1.f) < 1e-4f);  // turned
    CHECK(std::fabs(hi.z() - 2.f) < 1e-4f && std::fabs(lo.z()) < 1e-4f);  // stands on the floor
    int group = a.document().faces()[0].group;
    bool oneGroup = group >= 0;
    for (const Face& f : a.document().faces()) oneGroup = oneGroup && f.group == group;
    CHECK(oneGroup);
    a.undo();
    CHECK(a.document().faces().empty());
    a.redo();

    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    CHECK(r.ok);
    CHECK(sameDoc(a.document(), b.document()));
    std::filesystem::remove(file);
}

// A box that was offset (a rim), hollowed, grouped and turned, then a rectangle drawn from one inner corner of the
// rim to the opposite one. On the way the cursor passes over the inner back wall, which also touches the start
// corner; the rectangle used to stay on that wall (and stick out of the box). It must land on the rim's plane,
// exactly filling the opening, lined up with the turned box. (A recorded session, with its mouse moves. The session
// deleted the rim's four corner lines after the Offset; Offset no longer makes them, so those four deletes are gone.)
static void testRectangleAcrossOpening() {
    static const char* log = R"LOG(
unit ftin
tool select
size 854 758 1
move 828 88 0
size 1494 966 1
move 511 570 0
tool rectangle
down 511 570 0
up 511 570 0
move 994 597 0
down 994 597 0
up 994 597 0
move 901 604 0
tool offset
down 901 604 0
up 901 604 0
move 924 620 0
down 924 620 0
up 924 620 0
move 857 621 0
down 857 621 0
up 857 621 0
move 879 599 0
cancel
move 852 607 0
down 852 607 0
up 852 607 0
down 852 607 0
up 852 607 0
move 804 615 0
cmd delete
move 879 620 0
down 879 620 0
up 879 620 0
cmd delete
move 896 602 0
cancel
tool select
move 841 609 0
down 841 609 0
up 841 609 0
move 840 607 0
cmd delete
move 956 595 0
move 884 687 0
move 885 687 0
move 553 558 0
move 566 556 0
move 645 490 0
move 955 610 0
down 955 610 0
up 955 610 0
tool pushpull
move 954 609 0
down 954 609 0
up 954 609 0
move 963 440 0
down 963 440 0
up 963 440 0
move 962 441 0
tool select
move 943 541 0
down 943 541 0
up 943 541 0
dbl 943 541 0
up 943 541 0
move 943 543 0
cmd group
move 1137 572 0
down 1137 572 0
up 1137 572 0
move 0 416 0
tool paint
move 683 444 0
down 683 444 0
up 683 444 0
move 1152 675 0
tool select
move 741 479 0
tool rectangle
move 1021 581 0
tool select
move 899 562 0
tool rotate
move 519 560 0
down 519 560 0
up 519 560 0
move 1011 425 0
down 1011 425 0
up 1011 425 0
move 704 700 0
down 704 700 0
up 704 700 0
move 761 673 0
down 761 673 0
up 761 673 0
move 754 694 0
tool select
move 1017 768 0
orbit 1021 771 4 3
orbit 1035 775 14 4
orbit 1080 780 45 5
orbit 1098 780 18 0
move 878 511 0
tool rectangle
move 710 389 0
down 710 389 0
up 710 389 0
move 720 390 0
move 730 392 0
move 739 393 0
move 749 394 0
move 759 396 0
move 769 397 0
move 778 399 0
move 788 400 0
move 798 401 0
move 808 403 0
move 818 404 0
move 827 406 0
move 837 407 0
move 847 408 0
move 857 410 0
move 866 411 0
move 876 412 0
move 886 414 0
move 896 415 0
move 906 416 0
move 915 418 0
move 925 419 0
move 935 421 0
move 945 422 0
move 954 423 0
move 964 425 0
move 974 426 0
move 984 428 0
move 993 429 0
move 1003 430 0
move 1013 432 0
move 1023 433 0
move 1033 434 0
move 1042 436 0
move 1052 437 0
move 1062 438 0
move 1072 440 0
move 1081 441 0
move 1091 443 0
move 1101 444 0
down 1101 444 0
up 1101 444 0
)LOG";
    View v;
    const ReplayResult r = replayCommands(v, log);
    CHECK(r.ok);
    const Document& d = v.document();
    CHECK(!d.faces().empty());
    if (d.faces().empty()) return;
    const Face& rect = d.faces().back();
    CHECK(rect.verts.size() == 4);
    // every corner of the new rectangle is a corner of the rim's opening (a vertex of the faces drawn before)
    for (const Vec3& c : rect.verts) {
        bool found = false;
        for (size_t i = 0; i + 1 < d.faces().size() && !found; ++i)
            for (const Vec3& q : d.faces()[i].verts) found = found || same(c, q);
        CHECK(found);
    }

    // The View's own log of that session keeps the moves made while the rectangle was being drawn (39 of them
    // between its two clicks), so it replays to the same model.
    const std::vector<std::string>& lines = v.commandLog().lines();
    int movesDuringRect = 0;
    bool inRect = false;
    for (const std::string& l : lines) {
        if (l == "up 710 389 0") inRect = true;
        else if (l == "down 1101 444 0") inRect = false;
        else if (inRect && l.rfind("move ", 0) == 0) ++movesDuringRect;
    }
    CHECK(movesDuringRect >= 39);
    View w;
    CHECK(replayCommands(w, v.commandLog().text()).ok);
    CHECK(sameDoc(v.document(), w.document()));
}

// Select objects, then choose Paint: the selection is painted at once (one undo step), the selection is cleared,
// and the command log replays it.
static void testPaintSelection() {
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    a.setTool("rectangle");
    click(a, 300, 250);
    click(a, 500, 380);
    a.setTool("pushpull");
    click(a, 400, 315);
    type(a, "1");
    a.valueEnter();
    const size_t faces = a.document().faces().size();
    CHECK(faces == 6);
    a.setPaintColor(Color::rgb(26, 95, 180));
    a.selectAll();
    a.setTool("paint");
    int painted = 0;
    for (const Face& f : a.document().faces()) painted += f.color == Color::rgb(26, 95, 180);
    CHECK(painted == int(faces));
    CHECK(!a.document().hasSelection());
    for (const Edge& e : a.document().edges()) CHECK(!e.color.set);  // faces were selected: only faces are painted
    a.undo();
    for (const Face& f : a.document().faces()) CHECK(!f.color.set);
    a.redo();
    View b;
    CHECK(replayCommands(b, a.commandLog().text()).ok);
    int painted2 = 0;
    for (const Face& f : b.document().faces()) painted2 += f.color == Color::rgb(26, 95, 180);
    CHECK(painted2 == int(faces));
    // Paint with nothing selected changes nothing until a click.
    View c;
    c.setTool("paint");
    CHECK(c.document().faces().empty() && c.history().canUndo() == false);
}

static void testLayersReplay() {
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    a.setTool("rectangle");
    click(a, 300, 250);
    click(a, 500, 380);
    a.setTool("pushpull");
    click(a, 400, 315);
    type(a, "1");
    a.valueEnter();
    a.selectAll();
    a.groupSelection();
    a.setTool("select");
    const int walls = a.addLayer("Walls and doors");
    a.setSelectionLayer(walls);
    CHECK(a.setLayerVisible(walls, false));
    CHECK(!a.document().hasSelection());
    for (const Face& f : a.document().faces()) CHECK(f.offLayer);
    // Clicking where the box was hits nothing now.
    click(a, 400, 315);
    CHECK(!a.document().hasSelection());
    a.undo();  // visibility is an undo step
    for (const Face& f : a.document().faces()) CHECK(!f.offLayer);
    a.redo();
    CHECK(a.renameLayer(walls, "Walls"));
    CHECK(!a.renameLayer(0, "Nope"));
    const int extra = a.addLayer("");
    CHECK(a.deleteLayer(extra));
    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    CHECK(r.ok);
    CHECK(b.document().layers().size() == a.document().layers().size());
    CHECK(b.document().layer(walls) && b.document().layer(walls)->name == "Walls" && !b.document().layer(walls)->visible);
    for (const Face& f : b.document().faces()) CHECK(f.offLayer);
}

static void testTapeGuidePoints() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    a.setTool("rectangle");
    click(a, 300, 250);
    click(a, 500, 380);
    const Document& d = a.document();
    a.setTool("tape");
    // Starts are the rectangle's corner at (300, 250) (an end point snap).
    // 4. Second click on the same edge as the start: a lone guide point, no dashed line.
    click(a, 300, 250);
    click(a, 400, 250);
    CHECK(d.guidePoints().size() == 1 && d.guides().empty());
    // 1. From a vertex to a spot off the edge: guide point + finite dashed guide line from the start.
    click(a, 300, 250);
    click(a, 420, 330);
    CHECK(d.guidePoints().size() == 2 && d.guides().size() == 1 && !d.guides()[0].infinite);
    const Vec3 start = d.guides()[0].a;
    CHECK((d.guides()[0].b - d.guidePoints()[1].p).length() < 1e-4f);
    // 2. Typed distance, with a fraction, along the cursor direction.
    click(a, 300, 250);
    a.mouseMove(IPoint(300, 120), Modifiers());
    CHECK(a.valueActive());
    type(a, "1/2");
    CHECK(a.valueEnter());
    CHECK(d.guidePoints().size() == 3);
    CHECK(std::fabs((d.guidePoints()[2].p - start).length() - 0.5f) < 1e-3f);
    // Typed 0 marks the start itself (no line).
    const size_t guides = d.guides().size();
    click(a, 300, 250);
    a.mouseMove(IPoint(350, 200), Modifiers());
    type(a, "0");
    CHECK(a.valueEnter());
    CHECK(d.guides().size() == guides);
    bool atStart = false;
    for (const GuidePoint& g : d.guidePoints()) atStart = atStart || (g.p - start).length() < 1e-4f;
    CHECK(atStart);
    // 3. Ctrl switches guide mode off: two clicks only measure.
    const size_t points = d.guidePoints().size();
    a.keyPress(Key::Control);
    click(a, 300, 250);
    click(a, 450, 300);
    CHECK(d.guidePoints().size() == points && d.guides().size() == guides);
    a.keyPress(Key::Control);
    // Undo removes the last guide point again.
    a.undo();
    CHECK(d.guidePoints().size() == points - 1);
    a.redo();
    // 5. Find Center on a circle's edge.
    a.setTool("circle");
    click(a, 700, 300);
    click(a, 760, 300);
    Vec3 c;
    CHECK(a.centerAt(IPoint(760, 300), c));
    CHECK(!a.centerAt(IPoint(300, 315), c));  // a rectangle edge has no center
    CHECK(a.findCenter(IPoint(760, 300)));
    bool centerMarked = false;
    for (const Face& f : d.faces())
        if (f.verts.size() > 4 && f.center.set)
            for (const GuidePoint& g : d.guidePoints()) centerMarked = centerMarked || (g.p - f.center.p).length() < 1e-4f;
    CHECK(centerMarked);
    // The command log replays to the same guides; an old log's "tool ruler" still works.
    View b;
    CHECK(replayCommands(b, a.commandLog().text()).ok);
    CHECK(b.document().guidePoints().size() == d.guidePoints().size() && b.document().guides().size() == d.guides().size());
    View c2;
    CHECK(replayCommands(c2, "tool ruler\n").ok && c2.toolId() == "tape");
}

// SketchUp-style groups: triple-click, Make Group, double-click to edit inside (rest faded, new lines go in),
// Esc / click outside to close, Lock, names, Cut + Paste in Place to nest one group in another, replay.
static void testGroupEditing() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    // Two boxes.
    a.setTool("rectangle");
    click(a, 200, 250);
    click(a, 320, 350);
    a.setTool("pushpull");
    click(a, 260, 300);
    type(a, "1");
    a.valueEnter();
    a.setTool("rectangle");
    click(a, 500, 250);
    click(a, 620, 350);
    a.setTool("pushpull");
    click(a, 560, 300);
    type(a, "1");
    a.valueEnter();
    const Document& d = a.document();
    const size_t boxFaces = d.faces().size() / 2;
    a.setTool("select");
    // 1. Triple-click selects everything attached (one box only).
    a.mouseTripleClick(IPoint(260, 300), Modifiers());
    CHECK(d.selectedFaceCount() == int(boxFaces));
    // 2. Make Group.
    a.groupSelection();
    const int left = d.faces()[0].group >= 0 ? d.rootGroup(d.faces()[0].group) : -1;
    int leftGroup = -1;
    for (const Face& f : d.faces())
        if (f.selected) leftGroup = f.group;
    CHECK(leftGroup >= 0);
    (void)left;
    a.selectNone();
    // 3. Double-click the group: editing inside it; the right box is faded and cannot be picked.
    a.mouseDoubleClick(IPoint(260, 300), Modifiers());
    CHECK(d.context() == leftGroup);
    bool rightFaded = false;
    for (const Face& f : d.faces()) rightFaded = rightFaded || (f.group < 0 && f.faded);
    CHECK(rightFaded);
    click(a, 560, 300);  // a click on the faded box: outside the group's box, so the group closes
    CHECK(d.context() == -1);
    a.mouseDoubleClick(IPoint(260, 300), Modifiers());
    CHECK(d.context() == leftGroup);
    // A click inside selects one face of the group, not the whole group.
    click(a, 260, 300);
    CHECK(d.selectedFaceCount() >= 1 && d.selectedFaceCount() < int(boxFaces));
    // A line drawn while editing goes into the group.
    a.setTool("line");
    const size_t edgesBefore = d.edges().size();
    click(a, 210, 260);
    click(a, 300, 340);
    a.cancelCurrent();  // ends the line chain (a gesture was going: does not close the group)
    CHECK(d.context() == leftGroup);
    CHECK(d.edges().size() > edgesBefore);
    for (size_t i = edgesBefore; i < d.edges().size(); ++i) CHECK(d.edges()[i].group == leftGroup);
    a.setTool("select");
    a.cancelCurrent();  // Esc with nothing going on closes the group
    CHECK(d.context() == -1);
    // Names.
    CHECK(a.setGroupName(leftGroup, "Cabinet A"));
    CHECK(d.groupName(leftGroup) == "Cabinet A");
    // 4. Lock: selected group shows locked, Move leaves it, Delete keeps it, Explode refuses it.
    click(a, 260, 300);
    a.lockSelection(true);
    CHECK(d.isLocked(leftGroup));
    const Vec3 before = d.faces()[0].verts[0];
    a.setTool("move");
    click(a, 260, 300);  // locked: Move cannot pick it
    click(a, 260, 450);
    CHECK((d.faces()[0].verts[0] - before).length() < 1e-5f);
    a.setTool("select");
    click(a, 260, 300);
    a.deleteSelection();
    CHECK(d.groupExists(leftGroup));
    a.ungroupSelection();
    CHECK(d.groupExists(leftGroup) && d.faces()[0].group >= 0);
    a.mouseDoubleClick(IPoint(260, 300), Modifiers());  // a locked group cannot be opened
    CHECK(d.context() == -1);
    click(a, 260, 300);
    a.lockSelection(false);
    CHECK(!d.isLocked(leftGroup));
    // 5. Nesting: group the right box, Cut it, open the left group, Paste in Place.
    a.selectNone();
    a.mouseTripleClick(IPoint(560, 300), Modifiers());
    a.groupSelection();
    const size_t facesAll = d.faces().size();
    size_t leftFaces = 0;  // the left box (the line drawn inside it split its top face)
    for (const Face& f : d.faces()) leftFaces += f.group >= 0 && d.rootGroup(f.group) == leftGroup;
    CHECK(leftFaces == boxFaces + 1);
    a.cutSelection();
    CHECK(d.faces().size() == leftFaces);
    a.mouseDoubleClick(IPoint(260, 300), Modifiers());
    CHECK(d.context() == leftGroup);
    a.pasteInPlace();
    CHECK(d.faces().size() == facesAll);
    a.cancelCurrent();
    CHECK(d.context() == -1);
    // The pasted box is now a group inside the left group: one click selects both together.
    click(a, 560, 300);
    CHECK(d.selectedFaceCount() == int(facesAll));
    const std::vector<int> top = d.selectedGroups();
    CHECK(top.size() == 1 && top[0] == leftGroup);
    // Undo while a group is open keeps it open.
    a.mouseDoubleClick(IPoint(260, 300), Modifiers());
    a.undo();
    CHECK(d.context() == leftGroup);
    a.redo();
    a.cancelCurrent();
    // Save / load keeps names and locks.
    a.selectNone();
    click(a, 260, 300);
    a.lockSelection(true);
    Document loaded;
    std::string err;
    CHECK(deserializeDocument(serializeDocument(d), loaded, err));
    CHECK(loaded.groupName(leftGroup) == "Cabinet A" && loaded.isLocked(leftGroup) && loaded.faces()[0].locked);
    // Replay of the whole session gives the same model.
    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    if (!r.ok) std::fprintf(stderr, "%s\n", r.error.c_str());
    CHECK(r.ok);
    CHECK(serializeDocument(b.document()) == serializeDocument(d));
}

// command_log6 (2026-12-08): a box drawn on top of a group (rectangle on the group's top face, then Push/Pull) must
// stay loose: the group is not cut or extended, and clicking a face of the new box selects only that face.
static void testDrawOnGroupStaysOutside() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    a.setTool("rectangle");
    click(a, 250, 200);
    click(a, 650, 420);
    a.setTool("pushpull");
    click(a, 450, 310);
    type(a, "1");
    a.valueEnter();
    a.setTool("select");
    a.mouseTripleClick(IPoint(450, 310), Modifiers());
    a.groupSelection();
    a.selectNone();
    const Document& d = a.document();
    const size_t groupFaces = d.faces().size(), groupEdges = d.edges().size();
    // A smaller rectangle on the group's top face, pulled up.
    a.setTool("rectangle");
    click(a, 400, 280);
    click(a, 500, 340);
    a.setTool("pushpull");
    click(a, 450, 310);
    type(a, "0.5");
    a.valueEnter();
    int inGroup = 0, loose = 0;
    for (const Face& f : d.faces()) (f.group >= 0 ? inGroup : loose)++;
    CHECK(inGroup == int(groupFaces));  // the group is untouched
    CHECK(loose == 6);                  // the new box is a box of its own
    int groupEdgeCount = 0;
    for (const Edge& e : d.edges()) groupEdgeCount += e.group >= 0;
    CHECK(groupEdgeCount == int(groupEdges));
    // Clicking the new box's top selects only that face (and its outline), not the group.
    a.setTool("select");
    click(a, 450, 310);
    CHECK(d.selectedFaceCount() == 1 && d.selectedGroups().empty());
    for (const Face& f : d.faces()) CHECK(!(f.selected && f.group >= 0));
}

static void drag(View& v, int x0, int y0, int x1, int y1, unsigned mods = 0) {
    v.mouseMove(IPoint(x0, y0), Modifiers(mods));
    v.mouseDown(IPoint(x0, y0), Modifiers(mods));
    for (int i = 1; i <= 8; ++i) v.mouseMove(IPoint(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8), Modifiers(mods));
    v.mouseUp(IPoint(x1, y1), Modifiers(mods));
}

// SketchUp-style tools: Eraser (E), the camera tools Orbit (O), Pan (H), Zoom (Z), and Z as an axis lock while a
// line is being drawn. Everything replays from the command log.
static void testSketchUpTools() {
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    const std::vector<ToolInfo>& tools = a.tools().tools();
    auto keyOf = [&](const char* id) {
        for (const ToolInfo& t : tools)
            if (t.id == id) return t.shortcut;
        return 0;
    };
    CHECK(keyOf("eraser") == Key::E && keyOf("orbit") == Key::O && keyOf("pan") == Key::H && keyOf("zoom") == Key::Z);
    CHECK(keyOf("select") == Key::Space && keyOf("line") == Key::L && keyOf("pushpull") == Key::P && keyOf("tape") == Key::T);

    // Two separate lines, then the Eraser: a click deletes the first, a sweep across the second deletes it too.
    a.setTool("line");
    click(a, 200, 200);
    click(a, 400, 200);
    a.cancelCurrent();
    click(a, 200, 400);
    click(a, 400, 400);
    a.cancelCurrent();
    CHECK(a.document().edges().size() == 2);
    a.setTool("eraser");
    click(a, 300, 200);
    CHECK(a.document().edges().size() == 1);
    drag(a, 300, 350, 300, 450);  // crosses the line at y = 400
    CHECK(a.document().edges().empty());
    a.undo();  // one sweep = one undo step
    CHECK(a.document().edges().size() == 1);

    // Z during a line locks the blue axis (the tool stays Line); Z with nothing going on is the Zoom tool.
    a.setTool("line");
    click(a, 450, 300);
    CHECK(a.toolBusy());
    a.cancelCurrent();
    CHECK(!a.toolBusy());

    // Camera tools: a left drag moves the camera and leaves the model alone.
    const size_t edges = a.document().edges().size();
    a.setTool("orbit");
    const Vec3 eye0 = a.camera().eye();
    drag(a, 450, 300, 520, 260);
    CHECK((a.camera().eye() - eye0).length() > 1e-3f);
    a.setTool("pan");
    const Vec3 target0 = a.camera().target();
    drag(a, 450, 300, 500, 300);
    CHECK((a.camera().target() - target0).length() > 1e-4f);
    a.setTool("zoom");
    const float dist0 = a.camera().distance();
    drag(a, 450, 300, 450, 200);  // up = closer
    CHECK(a.camera().distance() < dist0);
    CHECK(a.document().edges().size() == edges);

    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    if (!r.ok) std::printf("replay stopped at line %d: %s\n", r.line, r.error.c_str());
    CHECK(r.ok && sameDoc(a.document(), b.document()));
    CHECK((a.camera().eye() - b.camera().eye()).length() < 1e-3f);
}

// Screen pixel of a model point in view v.
static IPoint px(const View& v, const Vec3& q) {
    float x = 0.f, y = 0.f;
    v.camera().project(q, v.width(), v.height(), x, y);
    return IPoint(int(std::lround(x)), int(std::lround(y)));
}
static void clickAt(View& v, const Vec3& q) {
    const IPoint p = px(v, q);
    click(v, p.x(), p.y());
}
static void moveTo(View& v, const Vec3& q) {
    const IPoint p = px(v, q);
    v.mouseMove(p, Modifiers(0));
}
static void enter(View& v, const char* text) {
    type(v, text);
    v.valueEnter();
}

// A tiny house drawn the SketchUp way, only with clicks, keys and typed values (the clicks land where the model
// points appear on screen): a 6 x 4 m rectangle pulled up 3 m; a gable drawn on the front wall (a helper line straight
// up, Z locking the blue axis, the two slopes to its top, the helper erased) and pulled back over the depth of the
// house; a door and two windows drawn on the front wall and pushed in, the typed depth following the drag direction.
static void testTinyHouse() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Iso);  // looks from +x, -y: the front wall (y = 0) faces the camera
    const Document& d = a.document();

    a.setTool("rectangle");
    clickAt(a, {0, 0, 0});
    moveTo(a, {5, 3, 0});
    enter(a, "6,4");
    a.zoomExtents();
    a.setTool("pushpull");
    clickAt(a, {3, 2, 0});
    moveTo(a, {3, 2, 1});
    enter(a, "3");
    CHECK(d.faces().size() == 6 && d.edges().size() == 12);
    a.zoomExtents();

    a.setTool("line");
    clickAt(a, {3, 0, 3});
    moveTo(a, {3, 0, 4});
    a.keyPress(Key::Z);
    enter(a, "1.5");
    a.cancelCurrent();
    clickAt(a, {0, 0, 3});
    clickAt(a, {3, 0, 4.5f});
    clickAt(a, {6, 0, 3});
    a.cancelCurrent();
    const size_t edgesWithHelper = d.edges().size();
    a.setTool("eraser");
    clickAt(a, {3, 0, 3.75f});  // the helper line
    CHECK(d.edges().size() == edgesWithHelper - 1);
    a.setTool("pushpull");
    clickAt(a, {3, 0, 3.6f});
    moveTo(a, {3, 1, 3.6f});
    enter(a, "4");
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi) && same(lo, {0, 0, 0}) && same(hi, {6, 4, 4.5f}));
    bool ridge = false;
    for (const Edge& e : d.edges())
        ridge = ridge || ((same(e.a, {3, 0, 4.5f}) && same(e.b, {3, 4, 4.5f})) || (same(e.b, {3, 0, 4.5f}) && same(e.a, {3, 4, 4.5f})));
    CHECK(ridge);
    CHECK(d.faces().size() == 7);  // floor, two side walls, front and back with their gables, two roof slopes

    // Door (1 x 2 m, from the floor) and two 1 x 1 m windows, each drawn on the front wall and pushed in.
    auto opening = [&](const Vec3& topLeft, const Vec3& toward, const char* size, const char* depth) {
        a.setTool("rectangle");
        clickAt(a, topLeft);
        moveTo(a, toward);
        enter(a, size);
        a.setTool("pushpull");
        const Vec3 mid = (topLeft + toward) * 0.5f;
        clickAt(a, mid);
        moveTo(a, mid + Vec3(0, 0.5f, 0));  // into the house
        enter(a, depth);
    };
    opening({2.5f, 0, 2.f}, {3.4f, 0, 0.2f}, "1,2", "0.15");
    opening({1.f, 0, 2.f}, {1.9f, 0, 1.1f}, "1,1", "0.1");
    opening({4.f, 0, 2.f}, {4.9f, 0, 1.1f}, "1,1", "0.1");
    // The back of each opening: a face looking out of the front, set into the wall.
    auto recess = [&](const Vec3& c0, const Vec3& c1) {
        for (const Face& f : d.faces()) {
            if (f.normal().y() > -0.99f || f.verts.size() != 4) continue;
            bool h0 = false, h1 = false;
            for (const Vec3& q : f.verts) {
                h0 = h0 || same(q, c0);
                h1 = h1 || same(q, c1);
            }
            if (h0 && h1) return true;
        }
        return false;
    };
    CHECK(recess({2.5f, 0.15f, 0}, {3.5f, 0.15f, 2}));   // door
    CHECK(recess({1, 0.1f, 1}, {2, 0.1f, 2}));           // left window
    CHECK(recess({4, 0.1f, 1}, {5, 0.1f, 2}));           // right window
    CHECK(d.bounds(lo, hi) && same(lo, {0, 0, 0}) && same(hi, {6, 4, 4.5f}));  // nothing sticks out

    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    if (!r.ok) std::printf("replay stopped at line %d: %s\n", r.line, r.error.c_str());
    CHECK(r.ok && sameDoc(a.document(), b.document()));
}


// A gable drawn on a side wall (lines closing a triangle on top of the wall, in its plane) faces out like that wall,
// even though the box's top face meets it at the same edge. Erasing the helper line joins the two halves into one
// surface, and Push/Pull of that surface makes the whole roof.
static void testGableOnSideWall() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Iso);
    const Document& d = a.document();
    a.setTool("rectangle");
    clickAt(a, {0, 0, 0});
    moveTo(a, {5, 3, 0});
    enter(a, "6,4");
    a.zoomExtents();
    a.setTool("pushpull");
    clickAt(a, {3, 2, 0});
    moveTo(a, {3, 2, 1});
    enter(a, "3");
    a.zoomExtents();
    a.setTool("line");
    clickAt(a, {6, 2, 3});
    moveTo(a, {6, 2, 4});
    a.keyPress(Key::Z);
    enter(a, "1.5");
    a.cancelCurrent();
    clickAt(a, {6, 0, 3});
    clickAt(a, {6, 2, 4.5f});
    clickAt(a, {6, 4, 3});
    a.cancelCurrent();
    int gable = 0;
    for (const Face& f : d.faces()) {
        float top = 0;
        for (const Vec3& q : f.verts) top = std::max(top, q.z());
        if (std::fabs(f.normal().x()) > 0.99f && top > 4.f) {
            ++gable;
            CHECK(f.normal().x() > 0.99f);  // out, like the wall under it
        }
    }
    CHECK(gable == 2);
    // A second helper, drawn the way it went wrong in the GLFW window: with Z locked the cursor rests over the far edge
    // of the roof top (level with the start). The line still goes up, and the typed length goes up, not sideways.
    {
        View h;
        h.setSize(1000, 700, 1.f);
        h.setStandardView(Camera::StdView::Iso);
        h.setTool("rectangle");
        clickAt(h, {0, 0, 0});
        moveTo(h, {5, 3, 0});
        enter(h, "6,4");
        h.zoomExtents();
        h.setTool("pushpull");
        clickAt(h, {3, 2, 0});
        moveTo(h, {3, 2, 1});
        enter(h, "3");
        h.zoomExtents();
        h.setTool("line");
        clickAt(h, {6, 2, 3});
        moveTo(h, {5, 2, 3});
        h.keyPress(Key::Z);
        moveTo(h, {3, 4, 3});  // on the far top edge, level with the start
        enter(h, "1.5");
        h.cancelCurrent();
        bool up = false;
        for (const Edge& e : h.document().edges()) up = up || (same(e.a, {6, 2, 3}) && same(e.b, {6, 2, 4.5f}));
        CHECK(up);
    }
    const size_t edges = d.edges().size(), faces = d.faces().size();
    a.setTool("eraser");
    const IPoint h = px(a, {6, 2, 3.75f});
    click(a, h.x() - 5, h.y());  // a little beside the helper line, over a gable half: the line goes, the face stays
    CHECK(d.edges().size() == edges - 1);
    CHECK(d.faces().size() == faces);
    a.setTool("pushpull");
    clickAt(a, {6, 2.6f, 3.4f});
    moveTo(a, {5, 2.6f, 3.4f});
    enter(a, "6");
    CHECK(d.faces().size() == 7);
    int ends = 0;
    for (const Face& f : d.faces())
        if (std::fabs(f.normal().x()) > 0.99f) {
            ++ends;
            CHECK(f.verts.size() == 5);  // wall and gable are one pentagon at each end
            CHECK((f.normal().x() > 0) == (f.verts[0].x() > 3.f));
        }
    CHECK(ends == 2);
}

int main() {
    testGableOnSideWall();
    testTinyHouse();
    testSketchUpTools();
    testDrawOnGroupStaysOutside();
    testGroupEditing();
    testTapeGuidePoints();
    testLayersReplay();
    testPaintSelection();
    testRectangleAcrossOpening();
    testPlacePart();
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    a.setTool("rectangle");
    click(a, 300, 250);
    click(a, 500, 380);
    CHECK(a.document().faces().size() == 1);
    a.setTool("pushpull");
    click(a, 400, 315);
    type(a, "1");
    a.valueEnter();
    const size_t boxFaces = a.document().faces().size();
    CHECK(boxFaces >= 6);
    a.selectAll();
    a.setTool("move");
    click(a, 400, 315);
    a.keyPress(Key::Shift);  // copy mode
    click(a, 460, 315);
    type(a, "3x");
    a.valueEnter();
    CHECK(a.document().faces().size() == 4 * boxFaces);
    CHECK(!a.document().hasSelection());  // nothing stays selected after a copy
    a.setTool("line");
    click(a, 100, 100);
    click(a, 160, 100);
    a.undo();

    const std::string log = a.commandLog().text();
    CHECK(log.find("tool pushpull") != std::string::npos);
    CHECK(log.find("char 51") != std::string::npos);  // the "3"

    View b;
    const ReplayResult r = replayCommands(b, log);
    if (!r.ok) std::printf("replay stopped at line %d: %s\n", r.line, r.error.c_str());
    CHECK(r.ok);
    CHECK(sameDoc(a.document(), b.document()));

    // bad input is reported with its line number
    View c;
    const ReplayResult bad = replayCommands(c, "# x\nsize 800 600 1\nfrobnicate 1 2\n");
    CHECK(!bad.ok && bad.line == 3);

    std::puts(g_fail ? "replay tests FAILED" : "replay tests passed");
    return g_fail ? 1 : 0;
}
