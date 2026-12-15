// Plain-assert tests for the Qt-free-ish core layer. No GUI or GL needed.
#include "core/Camera.h"
#include "core/Document.h"
#include "core/Units.h"
#include "core/Operations.h"
#include "core/PushPull.h"
#include "core/Serialize.h"
#include "core/History.h"
#include "core/Picking.h"
#include "core/Shapes.h"
#include "core/FillArea.h"
#include "core/Stairs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
            std::exit(1);                                                              \
        }                                                                              \
    } while (0)

static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) < eps; }

static void testDeleteSeamLine() {
    // a rectangle cut in two by a line: deleting the line keeps the surface
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    const Vec3 a(1, 0, 0), b(1, 2, 0);
    d.addEdge(a, b);
    autoFacesForEdge(d, a, b);
    CHECK(d.faces().size() == 2);
    int cut = -1;
    for (size_t i = 0; i < d.edges().size(); ++i)
        if ((d.edges()[i].a - a).length() < 1e-3f && (d.edges()[i].b - b).length() < 1e-3f) cut = int(i);
    CHECK(cut >= 0);
    d.selectEdge(cut, false);
    d.eraseSelected();
    CHECK(d.faces().size() == 2);  // the surface is still there
    bool lineLeft = false;
    for (const Edge& e : d.edges()) lineLeft = lineLeft || ((e.a - a).length() < 1e-3f && (e.b - b).length() < 1e-3f);
    CHECK(!lineLeft);

    // an outline edge of a lone rectangle still takes the surface with it
    Document r;
    r.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    r.selectEdge(0, false);
    r.eraseSelected();
    CHECK(r.faces().empty());

    // an edge of a box (two faces at a right angle) removes both faces
    Document bx;
    bx.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    bx.extrudeFace(0, 1.f);
    const size_t nf = bx.faces().size();
    bx.selectEdge(0, false);
    bx.eraseSelected();
    CHECK(bx.faces().size() < nf);
}

static void testCopyKeepsSoftSurface() {
    // a pulled soft surface (no line between its faces) must not get lines when copied
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    const Vec3 a(1, 0, 0), b(1, 2, 0);
    d.addEdge(a, b);
    autoFacesForEdge(d, a, b);
    int cut = -1;
    for (size_t i = 0; i < d.edges().size(); ++i)
        if ((d.edges()[i].a - a).length() < 1e-3f && (d.edges()[i].b - b).length() < 1e-3f) cut = int(i);
    d.selectEdge(cut, false);
    d.eraseSelected();
    d.extrudeFaces({0, 1}, 1.f);
    d.clearSelection();
    const size_t edgesBefore = d.edges().size(), facesBefore = d.faces().size();
    d.selectAll();
    d.duplicateSelected(Vec3(5, 0, 0));
    CHECK(d.edges().size() == 2 * edgesBefore);
    CHECK(d.faces().size() == 2 * facesBefore);
}

static void testPullAfterSeamDelete() {
    // cut a rectangle, delete the cut, pull the surface: the side walls must show no line where the cut was
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    const Vec3 a(1, 0, 0), b(1, 2, 0);
    d.addEdge(a, b);
    autoFacesForEdge(d, a, b);
    for (size_t i = 0; i < d.edges().size(); ++i)
        if ((d.edges()[i].a - a).length() < 1e-3f && (d.edges()[i].b - b).length() < 1e-3f) d.selectEdge(int(i), false);
    d.eraseSelected();
    const std::vector<int> soft = d.softSurfaceFaces(0);
    CHECK(soft.size() == 2);
    d.extrudeFaces(soft, 1.f);
    bool verticalAtCut = false;
    for (const Edge& e : d.edges()) {
        const bool vertical = std::fabs(e.a.x() - e.b.x()) < 1e-3f && std::fabs(e.a.y() - e.b.y()) < 1e-3f;
        if (vertical && std::fabs(e.a.x() - 1.f) < 1e-3f) verticalAtCut = true;
    }
    CHECK(!verticalAtCut);
    int vertical = 0;
    for (const Edge& e : d.edges())
        if (std::fabs(e.a.x() - e.b.x()) < 1e-3f && std::fabs(e.a.y() - e.b.y()) < 1e-3f) ++vertical;
    CHECK(vertical == 4);  // only the four real corners
}

static void testGuideSelect() {
    Document d;
    d.addGuide(Vec3(0, 0, 0), Vec3(1, 0, 0), true);
    d.addGuide(Vec3(0, 1, 0), Vec3(1, 1, 0), true);
    d.selectGuide(1, false);
    CHECK(d.selectedGuideCount() == 1 && d.hasSelection());
    d.selectGuide(0, true);
    CHECK(d.selectedGuideCount() == 2);
    d.selectGuide(0, true);  // additive toggles
    CHECK(d.selectedGuideCount() == 1);
    // picking: a ray from above hitting the second guide
    Ray ray;
    ray.o = Vec3(0.3f, 1.f, 5.f);
    ray.d = Vec3(0, 0, -1);
    CHECK(pickGuide(d, ray, 0.001f) == 1);
    CHECK(d.eraseSelected() == 1);
    CHECK(d.guides().size() == 1 && !d.hasSelection());
}

static void testSelectConnected() {
    Document d;
    // a loose chain of three lines, and one separate line far away
    d.addEdge(Vec3(0, 0, 0), Vec3(1, 0, 0));
    d.addEdge(Vec3(1, 0, 0), Vec3(1, 1, 0));
    d.addEdge(Vec3(1, 1, 0), Vec3(1, 1, 1));
    d.addEdge(Vec3(9, 9, 9), Vec3(9, 9, 10));
    d.selectEdge(0, false);
    CHECK(d.selectConnected() == 2);
    CHECK(d.selectedEdgeCount() == 3);
    CHECK(!d.edges()[3].selected);
    CHECK(d.selectConnected() == 0);
    // a box next to a separate box: only the clicked one is selected, however many steps it takes
    Document b;
    for (float x : {0.f, 10.f}) {
        b.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(x, 0, 0), 2, 2));
        b.extrudeFace(int(b.faces().size()) - 1, 1.f);
    }
    b.selectFace(0, false);
    b.selectConnected();
    int sel = 0;
    for (const Face& f : b.faces()) sel += f.selected;
    CHECK(sel == 6);
}

static void testRectangleWinding() {
    const DrawPlane g = DrawPlane::horizontal(0);
    // Same rectangle dragged in all four directions must always face +Z.
    for (float sx : {1.f, -1.f})
        for (float sy : {1.f, -1.f}) {
            const Face f = makeRectangle(g, Vec3(0, 0, 0), 2.f * sx, 3.f * sy);
            CHECK(f.verts.size() == 4);
            CHECK(near(f.normal().z(), 1.f));
        }
}

static void testCircle() {
    const DrawPlane g = DrawPlane::horizontal(1.5f);
    const Face c = makeCircle(g, Vec3(2, 3, 1.5f), 4.f, 48);
    CHECK(c.verts.size() == 48);
    for (const Vec3& v : c.verts) {
        CHECK(near((v - Vec3(2, 3, 1.5f)).length(), 4.f, 1e-3f));
        CHECK(near(v.z(), 1.5f));
    }
    CHECK(near(c.normal().z(), 1.f));
}

static void testEdgeDedupe() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    CHECK(d.edges().size() == 4);
    // Adjacent rectangle shares one edge: only 3 new edges.
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(1, 0, 0), 1, 1));
    CHECK(d.edges().size() == 7);
    // Reversed duplicate and degenerate edges are rejected.
    CHECK(!d.addEdge(Vec3(1, 1, 0), Vec3(1, 0, 0)));
    CHECK(!d.addEdge(Vec3(5, 5, 5), Vec3(5, 5, 5)));
}

static void checkOutward(const Document& d) {
    Vec3 c;
    int n = 0;
    for (const Face& f : d.faces())
        for (const Vec3& v : f.verts) { c += v; ++n; }
    c /= float(n);
    for (const Face& f : d.faces()) {
        Vec3 fc;
        for (const Vec3& v : f.verts) fc += v;
        fc /= float(f.verts.size());
        CHECK(Vec3::dotProduct(f.normal(), fc - c) > 0.f);
    }
}

static void testExtrude() {
    for (float dist : {2.f, -2.f}) {
        Document d;
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
        d.extrudeFace(0, dist);
        CHECK(d.faces().size() == 6);  // base + cap + 4 walls
        CHECK(d.edges().size() == 12);  // a box
        checkOutward(d);
        Vec3 lo, hi;
        CHECK(d.bounds(lo, hi));
        CHECK(near(hi.z() - lo.z(), 2.f));
    }
}

static void testErase() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    d.eraseFace(0);
    CHECK(d.faces().empty() && d.edges().size() == 4);  // outline stays

    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    e.eraseEdge(0);  // removing a boundary edge removes the face too
    CHECK(e.faces().empty() && e.edges().size() == 3);
    // Edge index must still dedupe correctly after the rebuild.
    CHECK(!e.addEdge(e.edges()[0].b, e.edges()[0].a));
}

static void testPicking() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    d.addFace(makeRectangle(DrawPlane::horizontal(1), Vec3(0, 0, 1), 2, 2));

    const Ray down{Vec3(1, 1, 10), Vec3(0, 0, -1)};
    const FaceHit h = pickFace(d, down);
    CHECK(h.valid() && h.index == 1 && near(h.t, 9.f));  // nearest face wins

    const Ray miss{Vec3(5, 5, 10), Vec3(0, 0, -1)};
    CHECK(!pickFace(d, miss).valid());

    // Edge under the cursor, and the vertex snap on its end point.
    const float px = 0.001f;
    const Ray onEdge{Vec3(1.f, 0.f, 10), Vec3(0, 0, -1)};
    CHECK(pickEdge(d, onEdge, px).valid());
    const Ray nearCorner{Vec3(0.02f, 0.02f, 10), Vec3(0, 0, -1)};
    auto v = pickVertex(d, nearCorner, px, 100.f);
    CHECK(v.has_value() && near(v->x(), 0.f) && near(v->y(), 0.f));
    // Filter: reject everything -> no vertex.
    CHECK(!pickVertex(d, nearCorner, px, 100.f, [](const Vec3&) { return false; }).has_value());

    // Ray/segment math: distance 0.3 in y from a segment on the x axis.
    float t;
    const Ray r{Vec3(0.5f, 0.3f, 5), Vec3(0, 0, -1)};
    CHECK(near(raySegmentDistance(r, Vec3(0, 0, 0), Vec3(1, 0, 0), t), 0.3f));
    CHECK(near(t, 5.f));
}

static void testHistory() {
    Document d;
    History h;
    h.record(d);
    d.addEdge(Vec3(0, 0, 0), Vec3(1, 0, 0));
    CHECK(h.canUndo() && !h.canRedo());
    CHECK(h.undo(d) && d.edges().empty());
    CHECK(h.canRedo());
    CHECK(h.redo(d) && d.edges().size() == 1);
    CHECK(!h.redo(d));
}

static void testPaint() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    CHECK(!d.faces()[0].color.set);          // new geometry starts unpainted
    CHECK(!d.edges()[0].color.set);

    const Color red = Color::rgb(255, 0, 0);
    d.paintFace(0, red);
    d.paintEdge(1, red);
    CHECK(d.faces()[0].color == red);
    CHECK(d.edges()[1].color == red);
    CHECK(!d.edges()[0].color.set);          // only the clicked edge changed

    d.paintFace(7, red);                     // out-of-range indices are ignored
    d.paintEdge(-1, red);

    d.paintFace(0, Color());                 // unset color removes the paint
    CHECK(!d.faces()[0].color.set);

    // Paint survives undo/redo because History snapshots the whole Document.
    History h;
    h.record(d);
    d.paintFace(0, red);
    CHECK(d.faces()[0].color.set);
    CHECK(h.undo(d));
    CHECK(!d.faces()[0].color.set);
    CHECK(h.redo(d));
    CHECK(d.faces()[0].color == red);

    // Push/Pull keeps the paint on the cap and walls.
    d.extrudeFace(0, 1.f);
    for (const Face& f : d.faces()) CHECK(f.color == red);

    // Erasing an edge removes the faces it bounds, painted or not.
    const size_t before = d.faces().size();
    d.eraseEdge(0);
    CHECK(d.faces().size() < before);
}

static void checkArc(const std::vector<Vec3>& arc, const Vec3& p0, const Vec3& p1) {
    CHECK(arc.size() >= 3);
    CHECK(nearlyEqual(arc.front(), p0));  // endpoints are exact
    CHECK(nearlyEqual(arc.back(), p1));
    for (const Vec3& p : arc) CHECK(near(p.z(), arc.front().z()));  // stays in its plane
}

static void testArc() {
    const DrawPlane g = DrawPlane::horizontal(0);

    // Semicircle: chord 2 along x, bulge 1 -> radius 1, centre at the chord midpoint.
    auto semi = makeArc(g, Vec3(-1, 0, 0), Vec3(1, 0, 0), 1.f);
    checkArc(semi, Vec3(-1, 0, 0), Vec3(1, 0, 0));
    for (const Vec3& p : semi) CHECK(near(p.length(), 1.f, 1e-3f));
    float maxY = 0;
    for (const Vec3& p : semi) maxY = std::max(maxY, p.y());
    CHECK(near(maxY, 1.f, 5e-3f));  // bulges to +y, toward the left of p0 -> p1 seen from +z

    // Negative bulge mirrors to the other side.
    auto flip = makeArc(g, Vec3(-1, 0, 0), Vec3(1, 0, 0), -1.f);
    float minY = 0;
    for (const Vec3& p : flip) minY = std::min(minY, p.y());
    CHECK(near(minY, -1.f, 5e-3f));

    // Shallow arc: chord 2, bulge 0.2 -> R = (1 + 0.04) / 0.4 = 2.6, centre (0, -2.4).
    auto shallow = makeArc(g, Vec3(-1, 0, 0), Vec3(1, 0, 0), 0.2f);
    for (const Vec3& p : shallow) CHECK(near((p - Vec3(0, -2.4f, 0)).length(), 2.6f, 1e-3f));

    // Major arc: bulge larger than half the chord goes past a half circle.
    // chord 2, bulge 2 -> R = 1.25, centre (0, 0.75); topmost point is the bulge point (0, 2).
    auto major = makeArc(g, Vec3(-1, 0, 0), Vec3(1, 0, 0), 2.f);
    float top = 0;
    for (const Vec3& p : major) {
        CHECK(near((p - Vec3(0, 0.75f, 0)).length(), 1.25f, 1e-3f));
        top = std::max(top, p.y());
    }
    CHECK(near(top, 2.f, 5e-3f));
    CHECK(major.size() > semi.size());

    // Works at height and for a diagonal chord; stays in the plane.
    const DrawPlane up = DrawPlane::horizontal(3.f);
    auto diag = makeArc(up, Vec3(0, 0, 3), Vec3(2, 2, 3), 0.5f);
    CHECK(diag.size() >= 3);
    for (const Vec3& p : diag) CHECK(near(p.z(), 3.f));

    // Degenerate input gives nothing.
    CHECK(makeArc(g, Vec3(1, 1, 0), Vec3(1, 1, 0), 1.f).empty());
    CHECK(makeArc(g, Vec3(0, 0, 0), Vec3(2, 0, 0), 0.f).empty());
}

static void testSnapFeatures() {
    Document d;
    Face f = makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2);
    f.center = {Vec3(1, 1, 0), true};
    d.addFace(f);

    const float px = 0.001f;  // radius at t = 10, 50 px: 0.5 units
    auto pick = [&](float x, float y, bool skipSel = false) {
        return pickSnapPoint(d, Ray{Vec3(x, y, 10), Vec3(0, 0, -1)}, px, 50.f, {}, skipSel);
    };

    auto corner = pick(0.05f, 0.05f);
    CHECK(corner && corner->kind == SnapKind::Endpoint && near(corner->p.x(), 0.f) && near(corner->p.y(), 0.f));

    auto mid = pick(1.f, 0.05f);  // halfway along the bottom edge
    CHECK(mid && mid->kind == SnapKind::Midpoint && near(mid->p.x(), 1.f) && near(mid->p.y(), 0.f));

    auto cen = pick(1.05f, 0.95f);
    CHECK(cen && cen->kind == SnapKind::Center && near(cen->p.x(), 1.f) && near(cen->p.y(), 1.f));

    CHECK(!pick(5.f, 5.f).has_value());  // nothing nearby

    // A midpoint has to be clearly closer than a corner to beat it.
    auto nearCorner = pick(0.3f, 0.f);  // 0.3 from the corner, 0.7 from the midpoint
    CHECK(nearCorner && nearCorner->kind == SnapKind::Endpoint);

    // Arc segments carry their center; moving the geometry moves the center too.
    Document a;
    std::vector<Vec3> arc = makeArc(DrawPlane::horizontal(0), Vec3(-1, 0, 0), Vec3(1, 0, 0), 1.f,
                                         48, nullptr);
    Vec3 c;
    makeArc(DrawPlane::horizontal(0), Vec3(-1, 0, 0), Vec3(1, 0, 0), 1.f, 48, &c);
    CHECK(near(c.x(), 0.f) && near(c.y(), 0.f));
    for (size_t i = 0; i + 1 < arc.size(); ++i) a.addEdge(arc[i], arc[i + 1], OptPoint{c, true});
    a.selectAll();
    a.translateSelected(Vec3(5, 0, 0));
    CHECK(near(a.edges()[0].center.p.x(), 5.f));

    // skipSelected: a selected face offers no snap features.
    d.selectFace(0, false);
    CHECK(!pick(0.05f, 0.05f, /*skipSel=*/true).has_value());
    CHECK(pick(0.05f, 0.05f, false).has_value());
}

static void testSelectMoveGroup() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));  // face 0 + 4 edges
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(5, 0, 0), 2, 2));  // face 1 + 4 edges
    d.addEdge(Vec3(10, 10, 0), Vec3(11, 10, 0));                         // loose edge
    CHECK(d.edges().size() == 9 && !d.hasSelection());

    // Selecting a face selects its outline, nothing else.
    d.selectFace(0, false);
    CHECK(d.selectedFaceCount() == 1 && d.selectedEdgeCount() == 4);

    // Shift-style add, then toggle it off again.
    d.selectFace(1, true);
    CHECK(d.selectedFaceCount() == 2 && d.selectedEdgeCount() == 8);
    d.selectFace(1, true);
    CHECK(d.selectedFaceCount() == 1 && d.selectedEdgeCount() == 4);

    // Non-additive select replaces the selection.
    d.selectEdge(8, false);
    CHECK(d.selectedFaceCount() == 0 && d.selectedEdgeCount() == 1);

    // Move: only the selection moves, edge lookup still works afterwards.
    d.selectFace(0, false);
    d.translateSelected(Vec3(0, 0, 3));
    CHECK(near(d.faces()[0].verts[0].z(), 3.f));
    CHECK(near(d.faces()[1].verts[0].z(), 0.f));
    CHECK(!d.addEdge(d.edges()[0].a, d.edges()[0].b));  // dedupe index was rebuilt
    CHECK(d.addEdge(Vec3(0, 0, 0), Vec3(2, 0, 0)));  // the old position is free again

    // Group the two rectangles: selecting one part selects the other.
    Document g;
    g.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    g.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(5, 0, 0), 2, 2));
    g.addEdge(Vec3(10, 10, 0), Vec3(11, 10, 0));
    CHECK(!g.groupSelected());  // nothing selected yet
    g.selectFace(0, false);
    g.selectFace(1, true);
    CHECK(g.groupSelected());
    g.clearSelection();
    g.selectFace(0, false);  // click one part ...
    CHECK(g.selectedFaceCount() == 2 && g.selectedEdgeCount() == 8);  // ... whole group, not the loose edge
    g.translateSelected(Vec3(1, 1, 0));
    CHECK(near(g.faces()[0].verts[0].x(), 1.f) && near(g.faces()[1].verts[0].x(), 6.f));
    CHECK(near(g.edges().back().a.x(), 10.f));  // loose edge stayed put

    // Undo of a move restores positions (History snapshots the Document).
    History h;
    h.record(g);
    g.translateSelected(Vec3(0, 0, 9));
    CHECK(near(g.faces()[0].verts[0].z(), 9.f));
    CHECK(h.undo(g) && near(g.faces()[0].verts[0].z(), 0.f));

    // Push/Pull keeps a face in its group.
    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    e.selectFace(0, false);
    e.groupSelected();
    e.extrudeFace(0, 1.f);
    for (const Face& f : e.faces()) CHECK(f.group == e.faces()[0].group);

    // Ungroup releases the members; erasing a group removes it all.
    CHECK(g.ungroupSelected() == 8 + 2);
    g.clearSelection();
    g.selectFace(0, false);
    CHECK(g.selectedFaceCount() == 1);  // no longer drags the other rectangle along

    e.eraseGroup(e.faces()[0].group);
    CHECK(e.faces().empty() && e.edges().size() == 0);
}

// Nested groups: Ungroup removes one level at a time.
static void testNestedGroups() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));   // face 0 (A)
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(5, 0, 0), 2, 2));   // face 1 (B)
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(10, 0, 0), 2, 2));  // face 2 (C)

    // Group A+B  ->  G1.   Then G1+C  ->  G2 (G1 nested inside G2).
    d.selectFace(0, false);
    d.selectFace(1, true);
    CHECK(d.groupSelected());
    d.clearSelection();
    d.selectFace(0, false);
    CHECK(d.selectedFaceCount() == 2);  // A and B travel together
    d.selectFace(2, true);
    CHECK(d.selectedFaceCount() == 3);
    CHECK(d.groupSelected());

    d.clearSelection();
    d.selectFace(1, false);
    CHECK(d.selectedFaceCount() == 3 && d.selectedEdgeCount() == 12);  // click anywhere -> whole outer group

    // First Ungroup: only the outer group goes. A+B are still one object, C is loose.
    CHECK(d.ungroupSelected() > 0);
    d.clearSelection();
    d.selectFace(2, false);
    CHECK(d.selectedFaceCount() == 1);  // C is free
    d.clearSelection();
    d.selectFace(0, false);
    CHECK(d.selectedFaceCount() == 2);  // A+B still grouped

    // Second Ungroup: now A and B separate too.
    CHECK(d.ungroupSelected() > 0);
    d.clearSelection();
    d.selectFace(0, false);
    CHECK(d.selectedFaceCount() == 1);
    CHECK(d.ungroupSelected() == 0);  // nothing grouped any more

    // Regroup a nested object and erase it: the whole outer object goes.
    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(5, 0, 0), 2, 2));
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(10, 0, 0), 2, 2));
    e.selectFace(0, false);
    e.selectFace(1, true);
    e.groupSelected();
    e.selectFace(2, true);
    e.groupSelected();
    e.eraseGroup(e.faces()[0].group);  // innermost id of face 0; must erase all three
    CHECK(e.faces().empty() && e.edges().empty());
}

static void testBoxSelect() {
    // Top-down "screen": x -> x, y -> y.
    const Document::ScreenProject top = [](const Vec3& p, float& x, float& y) {
        x = p.x();
        y = p.y();
        return true;
    };
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));   // A: x 0..2
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(5, 0, 0), 2, 2));   // B: x 5..7
    d.addEdge(Vec3(10, 0, 0), Vec3(14, 0, 0));                            // loose edge x 10..14

    // Window: only what is completely inside.
    d.selectInRect(top, {-1, -1, 6, 3}, false, false);
    CHECK(d.selectedFaceCount() == 1 && d.faces()[0].selected && !d.faces()[1].selected);
    CHECK(d.selectedEdgeCount() == 5);  // A's outline, plus B's left edge which is fully inside too

    // Crossing: touching is enough (box ends inside B).
    d.selectInRect(top, {-1, -1, 6, 3}, true, false);
    CHECK(d.selectedFaceCount() == 2);
    // Window on half of the loose edge selects nothing; crossing selects it.
    d.selectInRect(top, {9, -1, 12, 1}, false, false);
    CHECK(d.selectedEdgeCount() == 0);
    d.selectInRect(top, {9, -1, 12, 1}, true, false);
    CHECK(d.selectedEdgeCount() == 1 && d.selectedFaceCount() == 0);
    // Crossing box entirely inside a face still hits it.
    d.selectInRect(top, {0.5f, 0.5f, 1.f, 1.f}, true, false);
    CHECK(d.selectedFaceCount() == 1 && d.faces()[0].selected);
    // Corner order does not matter; additive keeps the old selection.
    d.selectInRect(top, {6, 3, 4, -1}, true, true);
    CHECK(d.selectedFaceCount() == 2);

    // Groups are one object: window needs all parts inside, crossing needs any part.
    d.clearSelection();
    d.selectFace(0, false);
    d.selectFace(1, true);
    d.groupSelected();
    d.selectInRect(top, {-1, -1, 3, 3}, false, false);  // only A is inside
    CHECK(d.selectedFaceCount() == 0);
    d.selectInRect(top, {-1, -1, 3, 3}, true, false);   // touches A -> whole group
    CHECK(d.selectedFaceCount() == 2);
    d.selectInRect(top, {-1, -1, 8, 3}, false, false);  // both inside
    CHECK(d.selectedFaceCount() == 2);

    // Points that cannot be projected (behind the eye) are never window-selected.
    const Document::ScreenProject none = [](const Vec3&, float&, float&) { return false; };
    d.selectInRect(none, {-100, -100, 100, 100}, true, false);
    CHECK(!d.hasSelection());
}

static void testUnits() {
    setCurrentUnit(Unit::Meters);
    CHECK(formatLength(2.5f) == "2.50 m");
    setCurrentUnit(Unit::Centimeters);
    CHECK(formatLength(2.5f) == "250.0 cm");
    setCurrentUnit(Unit::Millimeters);
    CHECK(formatLength(0.0125f) == "13 mm" || formatLength(0.0125f) == "12 mm");
    setCurrentUnit(Unit::Feet);
    CHECK(formatLength(0.3048f) == "1.00 ft");
    setCurrentUnit(Unit::Inches);
    CHECK(formatLength(0.0254f * 5) == "5.0 in");
    setCurrentUnit(Unit::FeetInches);
    CHECK(formatLength(0.3048f * 5 + 0.0254f * 3.5f) == "5' 3.5\"");
    CHECK(formatLength(0.0254f * 3.f) == "3.0\"");
    CHECK(formatLength(0.3048f * 2 - 0.0001f) == "2' 0.0\"" || formatLength(0.3048f * 2 - 0.0001f) == "1' 11.9\"");
    CHECK(formatLength(-0.3048f) == "-1' 0.0\"");
    CHECK(formatSize(0.0254f * 0.75f) == "3/4\"" && formatSize(0.0254f * 1.25f) == "1 1/4\"");
    CHECK(formatSize(0.0254f * 16) == "16\"" && formatSize(0.0254f * 3 / 16) == "3/16\"");
    {  // typed pipe/duct sizes: a bare number is inches in a feet/inch model, millimeters in a metric one
        double m = 0;
        CHECK(parseTradeSize("3/4", m) && near(float(m), 0.01905f));
        CHECK(parseTradeSize("16", m) && near(float(m), 0.4064f));
        CHECK(parseTradeSize("1 1/4", m) && near(float(m), 0.03175f));
        CHECK(parseTradeSize("50mm", m) && near(float(m), 0.05f));
        CHECK(parseTradeSize("1'", m) && near(float(m), 0.3048f));
        CHECK(!parseTradeSize("big", m));
    }
    setCurrentUnit(Unit::Centimeters);
    CHECK(formatSize(0.3f) == "300 mm" && formatSize(0.0254f) == "25 mm");
    {
        double m = 0;
        CHECK(parseTradeSize("300", m) && near(float(m), 0.3f));
        CHECK(parseTradeSize("12in", m) && near(float(m), 0.3048f));
    }
    setCurrentUnit(Unit::FeetInches);
    CHECK(unitById("ft") && unitById("ft")->unit == Unit::Feet && !unitById("nope"));
    setCurrentUnit(Unit::Meters);
    CHECK(linearStep() == 0.1f && gridStep() == 0.5f);
}

static void testParseLength() {
    double m = 0;
    setCurrentUnit(Unit::Meters);
    CHECK(parseLength("2.5", m) && near(float(m), 2.5f));
    CHECK(parseLength("2,5", m) && near(float(m), 2.5f));
    CHECK(parseLength("30cm", m) && near(float(m), 0.3f));
    CHECK(parseLength("1/2", m) && near(float(m), 0.5f));            // fractions
    CHECK(parseLength("1/2\"", m) && near(float(m), 0.0127f));
    CHECK(parseLength("3 1/2\"", m) && near(float(m), 3.5f * 0.0254f));
    CHECK(parseLength("5' 3 1/4\"", m) && near(float(m), 1.524f + 3.25f * 0.0254f));
    CHECK(!parseLength("1/0", m));
    CHECK(!parseLength("1/", m));
    CHECK(parseLength("120 mm", m) && near(float(m), 0.12f));
    CHECK(parseLength("10ft", m) && near(float(m), 3.048f));
    CHECK(parseLength("5'", m) && near(float(m), 1.524f));
    CHECK(parseLength("3\"", m) && near(float(m), 0.0762f));
    CHECK(parseLength("5' 3.5\"", m) && near(float(m), 1.524f + 0.0889f));
    CHECK(parseLength("5'3", m) && near(float(m), 1.524f + 0.0762f));
    CHECK(parseLength("-2m", m) && near(float(m), -2.f));
    CHECK(!parseLength("", m) && !parseLength("abc", m) && !parseLength("2 xyz", m) && !parseLength("-", m));
    setCurrentUnit(Unit::Centimeters);
    CHECK(parseLength("50", m) && near(float(m), 0.5f));  // bare number uses the current unit
    setCurrentUnit(Unit::Meters);
}

static void testOffset() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2));
    CHECK(offsetFace(d, 0, -0.5f));  // inward
    CHECK(d.faces().size() == 1 + 4);
    const Face& inner = d.faces()[0];
    CHECK(near(inner.normal().z(), 1.f));
    float lo = 1e9f, hi = -1e9f;
    for (const Vec3& v : inner.verts) { lo = std::min(lo, v.x()); hi = std::max(hi, v.x()); }
    CHECK(near(lo, 0.5f) && near(hi, 3.5f));
    for (size_t i = 1; i < d.faces().size(); ++i) CHECK(near(d.faces()[i].normal().z(), 1.f));
    CHECK(d.edges().size() == 4 + 4);  // outline and inner outline; no lines across the band at the corners
    CHECK(d.softSurfaceFaces(1).size() == 4);  // the band is one surface

    Document o;
    o.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    CHECK(offsetFace(o, 0, 0.5f));  // outward
    CHECK(o.faces().size() == 5);
    for (const Face& f : o.faces()) CHECK(near(f.normal().z(), 1.f));
    Vec3 lo3, hi3;
    CHECK(o.bounds(lo3, hi3) && near(lo3.x(), -0.5f) && near(hi3.x(), 2.5f));

    Document t;
    t.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    CHECK(!offsetFace(t, 0, -0.6f));  // collapses
    CHECK(t.faces().size() == 1 && t.edges().size() == 4);
}

static void testScale() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(1, 1, 0), 2, 2));
    d.selectAll();
    scaleSelected(d, Vec3(1, 1, 0), Vec3(2, 3, 1));
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi) && near(lo.x(), 1.f) && near(hi.x(), 5.f) && near(hi.y(), 7.f));
    CHECK(near(d.faces()[0].normal().z(), 1.f));
    scaleSelected(d, Vec3(1, 1, 0), Vec3(-1, 1, 1));  // mirror keeps the face pointing up
    CHECK(near(d.faces()[0].normal().z(), 1.f));
    CHECK(d.bounds(lo, hi) && near(hi.x(), 1.f) && near(lo.x(), -3.f));
}

static void testFollowMe() {
    // Profile: a 1x1 square in the plane x = 0, swept along a path that goes +x then turns up (+z).
    Document d;
    Face prof;
    prof.verts = {Vec3(0, 0, 0), Vec3(0, 1, 0), Vec3(0, 1, 1), Vec3(0, 0, 1)};  // normal +x
    d.addFace(prof);
    d.addEdge(Vec3(0, 0.5f, 0.5f), Vec3(5, 0.5f, 0.5f));
    d.addEdge(Vec3(5, 0.5f, 0.5f), Vec3(5, 0.5f, 4));
    // Select just the two path edges.
    d.clearSelection();
    for (size_t i = 0; i < d.edges().size(); ++i) {
        const Edge& e = d.edges()[i];
        if (e.a.y() == 0.5f && e.b.y() == 0.5f) d.selectEdge(int(i), true);
    }
    const std::vector<Vec3> path = selectedPath(d, Vec3(0, 0.5f, 0.5f), d.faces()[0].verts);
    CHECK(path.size() == 3 && nearlyEqual(path[0], Vec3(0, 0.5f, 0.5f)) &&
          nearlyEqual(path[2], Vec3(5, 0.5f, 4)));
    CHECK(followMe(d, 0, path));
    // start cap + 2 segments * 4 walls + end cap
    CHECK(d.faces().size() == 1 + 8 + 1);
    // The swept bar is closed: every edge is shared by exactly two of its faces.
    d.selectAll();
    CHECK(d.selectionIsClosedVolume());
    // All faces face outward: the start cap points -x, the end cap points +z.
    CHECK(near(d.faces()[0].normal().x(), -1.f));
    CHECK(near(d.faces().back().normal().z(), 1.f));
    // Bad path (branch): rejected.
    Document b;
    b.addEdge(Vec3(0, 0, 0), Vec3(1, 0, 0));
    b.addEdge(Vec3(1, 0, 0), Vec3(2, 0, 0));
    b.addEdge(Vec3(1, 0, 0), Vec3(1, 1, 0));
    b.selectAll();
    CHECK(selectedPath(b, Vec3(0, 0, 0)).empty());
    // Path lying in the profile plane: rejected.
    CHECK(!followMe(d, 0, {Vec3(0, 0, 0), Vec3(0, 5, 0)}));
}

static void testGuides() {
    Document d;
    d.addGuide(Vec3(0, 0, 0), Vec3(1, 0, 0));
    d.addGuide(Vec3(1, 1, 1), Vec3(1, 1, 1));  // degenerate: ignored
    CHECK(d.guides().size() == 1 && d.guides()[0].infinite);
    Document copy = d;  // undo snapshots carry the guides
    d.eraseGuide(0);
    CHECK(d.guides().empty() && copy.guides().size() == 1);
    d.addGuidePoint(Vec3(1, 1, 1));
    d.clearGuides();  // "Delete All Guides" removes guide points too
    CHECK(d.guidePoints().empty());
    copy.clear();
    CHECK(copy.guides().empty());
}

static void testSerialize() {
    Document d;
    d.addFace(makeCircle(DrawPlane::horizontal(0), Vec3(1, 2, 0), 1.5f, 12));
    d.faces();  // keep the circle's center for snapping
    Face r = makeRectangle(DrawPlane::horizontal(0), Vec3(5, 5, 0), 2, 3);
    r.center = {Vec3(6, 6.5f, 0), true};
    r.color = Color::rgb(10, 200, 30);
    d.addFace(r);
    d.extrudeFace(1, 1.25f);
    d.paintEdge(0, Color::rgb(255, 0, 1));
    d.addGuide(Vec3(0, 0, 0), Vec3(1, 1, 0), true);
    d.addGuide(Vec3(2, 0, 0), Vec3(2, 0, 3), false);
    d.addGuidePoint(Vec3(3, 4, 5));
    d.addGuidePoint(Vec3(3, 4, 5));  // duplicate: ignored
    CHECK(d.guidePoints().size() == 1);
    d.selectAll();
    d.groupSelected();
    d.clearSelection();
    d.addEdge(Vec3(9, 9, 9), Vec3(9.5f, 9, 9));
    d.selectAll();
    d.groupSelected();  // nested group
    d.clearSelection();

    const std::string text = serializeDocument(d);
    Document back;
    std::string err;
    CHECK(deserializeDocument(text, back, err));
    CHECK(back.edges().size() == d.edges().size());
    CHECK(back.faces().size() == d.faces().size());
    CHECK(back.guides().size() == 2 && !back.guides()[1].infinite);
    CHECK(back.guidePoints().size() == 1 && nearlyEqual(back.guidePoints()[0].p, Vec3(3, 4, 5)));
    CHECK(back.nextGroupId() == d.nextGroupId() && back.groupParents() == d.groupParents());
    for (size_t i = 0; i < d.edges().size(); ++i) {
        CHECK(nearlyEqual(back.edges()[i].a, d.edges()[i].a) && nearlyEqual(back.edges()[i].b, d.edges()[i].b));
        CHECK(back.edges()[i].group == d.edges()[i].group && back.edges()[i].color == d.edges()[i].color);
    }
    for (size_t i = 0; i < d.faces().size(); ++i) {
        CHECK(back.faces()[i].verts.size() == d.faces()[i].verts.size());
        CHECK(back.faces()[i].group == d.faces()[i].group && back.faces()[i].color == d.faces()[i].color);
        CHECK(back.faces()[i].center.set == d.faces()[i].center.set);
    }
    CHECK(serializeDocument(back) == text);  // stable

    Document bad;
    CHECK(!deserializeDocument("hello", bad, err) && !err.empty());
    CHECK(!deserializeDocument("EVERCAD 99\n", bad, err));
    CHECK(deserializeDocument("MINISKETCH 1\n", bad, err));  // files saved under the program's earlier name
    CHECK(!deserializeDocument("EVERCAD 1\nE 1 2 3\n", bad, err));
    CHECK(deserializeDocument("EVERCAD 1\nQ unknown record\n# comment\n", bad, err));  // forward compatible
}

static void testPullSolid() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    d.extrudeFace(0, 1.f);  // a box: 6 faces, 12 edges
    int top = -1;
    for (size_t i = 0; i < d.faces().size(); ++i)
        if (near(d.faces()[i].normal().z(), 1.f) && near(d.faces()[i].verts[0].z(), 1.f)) top = int(i);
    CHECK(top >= 0);
    d.extrudeFace(top, 0.5f);  // pull the top further: it moves, walls stretch
    CHECK(d.faces().size() == 6 && d.edges().size() == 12);
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi) && near(hi.z(), 1.5f) && near(lo.z(), 0.f));
    d.extrudeFace(top, -1.f);  // push in below the start
    CHECK(d.bounds(lo, hi) && near(hi.z(), 0.5f));
    // A side face pulled sideways makes the box longer.
    int side = -1;
    for (size_t i = 0; i < d.faces().size(); ++i)
        if (near(d.faces()[i].normal().x(), 1.f)) side = int(i);
    CHECK(side >= 0);
    d.extrudeFace(side, 3.f);
    CHECK(d.faces().size() == 6 && d.bounds(lo, hi) && near(hi.x(), 5.f));
    // A lone face still extrudes into a prism.
    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    e.extrudeFace(0, 1.f);
    CHECK(e.faces().size() == 6);
}

static void testAutoFaces() {
    auto line = [](Document& d, Vec3 a, Vec3 b) {
        d.addEdge(a, b);
        return autoFacesForEdge(d, a, b);
    };
    Document d;
    CHECK(line(d, Vec3(0, 0, 0), Vec3(2, 0, 0)) == 0);
    CHECK(line(d, Vec3(2, 0, 0), Vec3(2, 2, 0)) == 0);
    CHECK(line(d, Vec3(2, 2, 0), Vec3(0, 2, 0)) == 0);
    CHECK(line(d, Vec3(0, 2, 0), Vec3(0, 0, 0)) == 1);  // the loop closes
    CHECK(d.faces().size() == 1 && near(d.faces()[0].normal().z(), 1.f));
    // A diagonal splits it into two triangles.
    CHECK(line(d, Vec3(0, 0, 0), Vec3(2, 2, 0)) == 2);
    CHECK(d.faces().size() == 2 && d.faces()[0].verts.size() == 3);
    // Same loop again adds nothing.
    CHECK(autoFacesForEdge(d, Vec3(0, 0, 0), Vec3(2, 2, 0)) == 0);

    // A non-planar loop makes no face.
    Document n;
    line(n, Vec3(0, 0, 0), Vec3(1, 0, 0));
    line(n, Vec3(1, 0, 0), Vec3(1, 1, 1));
    line(n, Vec3(1, 1, 1), Vec3(0, 1, 0));
    CHECK(line(n, Vec3(0, 1, 0), Vec3(0, 0, 0)) == 0);
    // A concave loop (L shape) makes one surface, cut into convex pieces with no lines between them.
    Document l;
    const Vec3 P[6] = {{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {1, 1, 0}, {1, 2, 0}, {0, 2, 0}};
    int made = 0;
    for (int i = 0; i < 6; ++i) made += line(l, P[i], P[(i + 1) % 6]);
    CHECK(made == 1 && l.faces().size() >= 2);
    float lArea = 0.f;
    for (const Face& f : l.faces()) {
        Vec3 sum;
        for (size_t k = 0; k < f.verts.size(); ++k) sum += Vec3::crossProduct(f.verts[k], f.verts[(k + 1) % f.verts.size()]);
        lArea += 0.5f * sum.length();
    }
    CHECK(near(lArea, 3.f, 1e-3f));
    CHECK(l.edges().size() == 6);  // no lines between the pieces
    CHECK(l.softSurfaceFaces(0).size() == l.faces().size());
    // A triangle in a vertical plane works too (wall).
    Document w;
    line(w, Vec3(0, 0, 0), Vec3(2, 0, 0));
    line(w, Vec3(2, 0, 0), Vec3(1, 0, 2));
    CHECK(line(w, Vec3(1, 0, 2), Vec3(0, 0, 0)) == 1);
    // A loop closed by an arc-like chain of short edges.
    Document c;
    const int N = 20;
    for (int i = 0; i < N; ++i) {
        const float a0 = 3.14159f * float(i) / N, a1 = 3.14159f * float(i + 1) / N;
        line(c, Vec3(std::cos(a0), std::sin(a0), 0), Vec3(std::cos(a1), std::sin(a1), 0));
    }
    CHECK(c.faces().empty());
    CHECK(line(c, Vec3(-1, 0.f, 0), Vec3(1, 0, 0)) == 1);  // chord closes the half disc
}

static void testEraseSelected() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    d.extrudeFace(0, 1.f);
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(10, 0, 0), 1, 1));
    d.selectConnectedFace(0, false);  // the whole box
    CHECK(d.eraseSelected() == 18);   // 6 faces + 12 edges
    CHECK(d.faces().size() == 1 && d.edges().size() == 4);
    d.selectFace(0, false);  // the square: only the surface goes, its outline stays
    CHECK(d.eraseSelected() == 1);
    CHECK(d.faces().empty() && d.edges().size() == 4);
    CHECK(d.selectedEdgeCount() == 0);  // the outline is no longer highlighted
    CHECK(d.eraseSelected() == 0);
    d.selectAll();
    CHECK(d.eraseSelected() == 4);  // select the lines and delete to remove them
    CHECK(d.edges().empty());
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    d.selectEdge(0, false);  // an edge alone takes the face it bounds with it
    d.eraseSelected();
    CHECK(d.faces().empty() && d.edges().size() == 3);
}

static void testGuidePointSnap() {
    Document d;
    d.addGuidePoint(Vec3(1, 2, 0));
    Ray r;
    r.o = Vec3(1, 2, 10);
    r.d = Vec3(0, 0, -1);
    auto sp = pickSnapPoint(d, r, 0.01f);
    CHECK(sp && sp->kind == SnapKind::GuidePoint && nearlyEqual(sp->p, Vec3(1, 2, 0)));
    CHECK(isFeature(SnapKind::GuidePoint));
}

static void testDeleteGuidePoints() {
    Document d;
    d.addGuidePoint(Vec3(1, 1, 0));
    d.addGuidePoint(Vec3(5, 5, 0));
    d.addEdge(Vec3(0, 0, 0), Vec3(1, 0, 0));
    d.selectGuidePoint(1, false);
    CHECK(d.selectedGuidePointCount() == 1 && d.hasSelection());
    CHECK(d.eraseSelected() == 1);
    CHECK(d.guidePoints().size() == 1 && nearlyEqual(d.guidePoints()[0].p, Vec3(1, 1, 0)) && d.edges().size() == 1);
    d.selectGuidePoint(0, false);
    d.clearSelection();
    CHECK(d.selectedGuidePointCount() == 0);
    // Box select picks points too.
    d.selectInRect([](const Vec3& p, float& x, float& y) { x = p.x(); y = p.y(); return true; },
                   {0.5f, 0.5f, 2.f, 2.f}, false, false);
    CHECK(d.selectedGuidePointCount() == 1);
    Ray r;
    r.o = Vec3(1, 1, 10);
    r.d = Vec3(0, 0, -1);
    CHECK(pickGuidePoint(d, r, 0.01f) == 0);
}

static void testMoveGuidePoints() {
    Document d;
    d.addGuidePoint(Vec3(1, 0, 0));
    d.selectGuidePoint(0, false);
    CHECK(d.hasSelection());
    d.translateSelected(Vec3(0, 2, 0));
    CHECK(nearlyEqual(d.guidePoints()[0].p, Vec3(1, 2, 0)));
    d.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 90.f);
    CHECK(nearlyEqual(d.guidePoints()[0].p, Vec3(-2, 1, 0)));
    scaleSelected(d, Vec3(0, 0, 0), Vec3(2, 2, 2));
    CHECK(nearlyEqual(d.guidePoints()[0].p, Vec3(-4, 2, 0)));
    d.duplicateSelected(Vec3(1, 0, 0));
    CHECK(d.guidePoints().size() == 2 && !d.guidePoints()[0].selected && d.guidePoints()[1].selected);
    CHECK(nearlyEqual(d.guidePoints()[1].p, Vec3(-3, 2, 0)));
}

static void testDuplicate() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    d.extrudeFace(0, 1.f);
    d.paintFace(2, Color::rgb(1, 2, 3));
    d.selectConnectedFace(0, false);
    d.groupSelected();
    d.selectConnectedFace(0, false);
    d.duplicateSelected(Vec3(5, 0, 0));
    CHECK(d.faces().size() == 12 && d.edges().size() == 24);
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi) && near(lo.x(), 0.f) && near(hi.x(), 6.f));  // original stayed
    int selFaces = 0, g1 = -1, g2 = -1;
    for (const Face& f : d.faces()) {
        if (f.selected) { ++selFaces; g2 = f.group; } else g1 = f.group;
    }
    CHECK(selFaces == 6 && g1 >= 0 && g2 >= 0 && g1 != g2);  // the copy is its own group
    CHECK(d.selectedEdgeCount() == 12);
    int painted = 0;
    for (const Face& f : d.faces()) painted += f.color.set;
    CHECK(painted == 2);
}

static void testSplitFromEdgePoints() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2));
    const Vec3 P(0, 1, 0), C(4, 0, 0), Q(4, 1.5f, 0);  // P on the left edge, Q on the right edge
    d.addEdge(P, C);
    CHECK(autoFacesForEdge(d, P, C) == 2);  // triangle + the rest
    CHECK(d.faces().size() == 2);
    d.addEdge(P, Q);
    CHECK(autoFacesForEdge(d, P, Q) == 2);  // the rest is split again
    CHECK(d.faces().size() == 3);
    double area = 0;
    for (const Face& f : d.faces()) {
        Vec3 sum;
        for (size_t i = 0; i < f.verts.size(); ++i) sum += Vec3::crossProduct(f.verts[i], f.verts[(i + 1) % f.verts.size()]);
        area += 0.5 * double(sum.length());
        CHECK(near(f.normal().z(), 1.f));
    }
    CHECK(std::fabs(area - 8.0) < 1e-3);  // the pieces tile the rectangle: nothing overlaps
    // Cutting an edge in the middle keeps the outline closed (no gap).
    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    CHECK(e.insertVertexOnEdges(Vec3(1, 0, 0)) == 1);
    CHECK(e.edges().size() == 5 && e.faces()[0].verts.size() == 5);
    CHECK(e.insertVertexOnEdges(Vec3(1, 0, 0)) == 0);  // already a corner
}

static void testSnapAnywhere() {
    Document d;
    d.addEdge(Vec3(0, 0, 0), Vec3(10, 0, 0));
    Ray r;
    r.o = Vec3(3.3f, 0.f, 5.f);
    r.d = Vec3(0, 0, -1);
    auto p = pickPointOnEdge(d, r, 0.01f, 8.f);  // a point that is neither end nor middle
    CHECK(p.has_value() && near(p->x(), 3.3f));
    CHECK(isFeature(SnapKind::OnEdge) && isFeature(SnapKind::OnFace));
    Document f;
    f.addFace(makeRectangle(DrawPlane::horizontal(2), Vec3(0, 0, 2), 4, 4));
    r.o = Vec3(9.f, 9.f, 5.f);
    CHECK(pickFace(f, r).index == -1);
    r.o = Vec3(1.7f, 1.2f, 5.f);
    CHECK(pickFace(f, r).index == 0);
}

static void testPlaneOfFace() {
    // A box turned about Z by 30 degrees and then tilted about X by 20: every rectangular face gets
    // u / v along its own edges, and a rectangle built on it has edges parallel to the face's.
    auto rot = [](Vec3 p) {
        const float a = 0.5235988f, b = 0.3490659f;
        Vec3 q(p.x() * std::cos(a) - p.y() * std::sin(a), p.x() * std::sin(a) + p.y() * std::cos(a), p.z());
        return Vec3(q.x(), q.y() * std::cos(b) - q.z() * std::sin(b), q.y() * std::sin(b) + q.z() * std::cos(b));
    };
    const Vec3 c[8] = {rot({0, 0, 0}), rot({4, 0, 0}), rot({4, 2, 0}), rot({0, 2, 0}),
                            rot({0, 0, 1}), rot({4, 0, 1}), rot({4, 2, 1}), rot({0, 2, 1})};
    Face top;
    top.verts = {c[4], c[5], c[6], c[7]};
    const DrawPlane p = planeOfFace(top, (c[4] + c[6]) * 0.5f);
    CHECK(std::fabs(Vec3::dotProduct(p.u, top.normal())) < 1e-4f);
    CHECK(std::fabs(Vec3::dotProduct(p.u, (c[5] - c[4]).normalized())) > 0.9999f);
    CHECK(std::fabs(Vec3::dotProduct(p.v, (c[7] - c[4]).normalized())) > 0.9999f);
    const Face r = makeRectangle(p, c[4] + p.u * 1.f + p.v * 0.5f, 1.f, 0.5f);
    CHECK(std::fabs(Vec3::dotProduct((r.verts[1] - r.verts[0]).normalized(), (c[5] - c[4]).normalized())) > 0.9999f);
    CHECK(std::fabs(Vec3::dotProduct(r.normal(), top.normal())) > 0.9999f);

    // A cut-up face: extra vertices a millimetre off the line, short edges between them. Still aligned.
    Face cut;
    const Vec3 e0 = (c[5] - c[4]).normalized();
    cut.verts = {c[4], c[4] + e0 * 0.02f + top.normal() * 0.0015f, c[4] + e0 * 0.04f, c[5], c[6], c[7]};
    const DrawPlane pcut = planeOfFace(cut, c[4]);
    CHECK(std::fabs(Vec3::dotProduct(pcut.u, e0)) > 0.9999f);

    // Axis-aligned faces keep the world frame; a circle face keeps it too (no local axes).
    Face flat;
    flat.verts = {{0, 0, 1}, {2, 0, 1}, {2, 1, 1}, {0, 1, 1}};
    const DrawPlane pf = planeOfFace(flat, Vec3(1, 0.5f, 1));
    CHECK(std::fabs(pf.u.x()) > 0.9999f);
    Face circ = makeCircle(DrawPlane::horizontal(0.f), Vec3(0, 0, 0), 1.f, 48);
    const DrawPlane pc = planeOfFace(circ, Vec3(0, 0, 0));
    CHECK(std::fabs(pc.u.x()) > 0.9999f);
}

static void testSlotAcrossTop() {
    // A wall turned 25 degrees about Z, 4 x 0.2 x 3. A rectangle on its top spans the whole thickness;
    // pushing it down cuts a slot (pocket) or, all the way, a notch with nothing left behind.
    const float a = 0.4363323f;
    auto rot = [a](Vec3 p) {
        return Vec3(p.x() * std::cos(a) - p.y() * std::sin(a), p.x() * std::sin(a) + p.y() * std::cos(a), p.z());
    };
    auto build = [&](Document& d) {
        d.extrudeFace(d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
        Document r;  // rotate every face and edge about Z
        for (const Face& f : d.faces()) {
            Face g = f;
            for (Vec3& v : g.verts) v = rot(v);
            r.addFace(g);
        }
        d = r;
    };
    auto ray = [&](float lx, float ly, float lz, Vec3 dir) {
        Ray r;
        const Vec3 p = rot(Vec3(lx, ly, lz));
        r.o = p - dir * 10.f;
        r.d = dir;
        return r;
    };
    Document w;
    build(w);
    Face slot;
    slot.verts = {rot({1, 0, 3}), rot({2, 0, 3}), rot({2, 0.2f, 3}), rot({1, 0.2f, 3})};
    CHECK(embedFace(w, slot));
    const int idx = pickFace(w, ray(1.5f, 0.1f, 3.f, Vec3(0, 0, -1))).index;
    CHECK(idx >= 0);
    const float down = w.faces()[size_t(idx)].normal().z() > 0.f ? -1.f : 1.f;

    Document pocket = w;
    CHECK(pushPullEmbedded(pocket, idx, 1.f * down));
    const FaceHit floor = pickFace(pocket, ray(1.5f, 0.1f, 3.f, Vec3(0, 0, -1)));
    CHECK(floor.index >= 0);  // a pocket has a floor

    Document hole = w;
    CHECK(pushPullEmbedded(hole, idx, 3.f * down));
    CHECK(pickFace(hole, ray(1.5f, 0.1f, 3.f, Vec3(0, 0, -1))).index < 0);          // open from above
    const Vec3 dirY = rot(Vec3(0, 1, 0));
    CHECK(pickFace(hole, ray(1.5f, 0.1f, 1.5f, dirY)).index < 0);                          // open through the wall
    CHECK(pickFace(hole, ray(0.5f, 0.1f, 1.5f, dirY)).index >= 0);                         // the rest is still there
}

// A rafter (a sloped board, its own group, opened for editing) with a small turned rectangle drawn on its side, one
// corner on the board's top edge; Push/Pull through the board's thickness must open a hole there and leave the rest
// of the board alone. It deleted most of the board's faces instead (log8).
static void testPushThroughSlopedBoard() {
    const std::string text = "EVERCAD 1\ngroups 237 189\n"
        "E 9.75360012 -4.59853554 4.20959044 9.75360012 -4.56668949 4.16055155 -1 236 0 0 0 0\n"
        "E 9.71550083 -4.55011749 4.13503313 9.71550083 -4.59853649 4.20959044 -1 236 0 0 0 0\n"
        "E 9.71550083 -4.59853649 4.20959044 9.75360012 -4.59853554 4.20959044 -1 236 0 0 0 0\n"
        "E 9.75360012 -4.59853554 4.20959044 9.75360012 -3.62729168 4.84032011 -1 236 0 0 0 0\n"
        "E 9.71550083 -4.59853649 4.20959044 9.71550083 -3.0480001 5.21652508 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.0480001 5.21650839 9.75360012 -3.0480001 5.11490822 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.0480001 5.21650839 9.75360012 -3.0480001 5.1105237 -1 236 0 0 0 0\n"
        "E 9.71550083 -3.04800057 5.21650839 9.71550083 -3.04800057 5.1105237 -1 236 0 0 0 0\n"
        "E 9.71550083 -3.0480001 5.21652508 9.75360012 -3.0480001 5.21652508 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.96036386 4.5180254 9.75360012 -4.01320124 4.5180254 -1 236 0 0 0 0\n"
        "E 9.75360012 -4.01320124 4.5180254 9.75360107 -4.01320124 4.48372602 -1 236 0 0 0 0\n"
        "E 9.71551991 -4.01320124 4.51802444 9.71552086 -4.01320124 4.48372507 -1 236 0 0 0 0\n"
        "E 9.75360012 -4.01320124 4.5180254 9.71551991 -4.01320124 4.51802444 -1 236 0 0 0 0\n"
        "E 9.71551991 -3.96036386 4.51802444 9.71551991 -4.01320124 4.51802444 -1 236 0 0 0 0\n"
        "E 9.75360012 -4.55011749 4.13503313 9.71550083 -4.55011749 4.13503313 -1 236 0 0 0 0\n"
        "E 9.75360012 -4.55011749 4.13503313 9.75360107 -4.01320124 4.48372602 -1 236 0 0 0 0\n"
        "E 9.71550083 -4.55011749 4.13503313 9.71550083 -4.01319551 4.48371601 -1 236 0 0 0 0\n"
        "E 9.71550083 -3.96036434 4.5180254 9.71550083 -3.04800081 5.11052418 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.0480001 5.1105237 9.71550083 -3.04800081 5.11052418 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.96036386 4.5180254 9.75360012 -3.0480001 5.1105237 -1 236 0 0 0 0\n"
        "E 9.75360107 -4.01320124 4.48372602 9.71550083 -4.01319551 4.48371601 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.96036386 4.5180254 9.71550083 -3.96036434 4.5180254 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.62729383 4.84031868 9.75359917 -3.78671312 4.72495937 -1 236 0 0 0 0\n"
        "E 9.75359917 -3.78671312 4.72495937 9.75360012 -3.76627541 4.69671726 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.76627541 4.69671726 9.75360012 -3.60685921 4.81208134 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.60685921 4.81208134 9.75360012 -3.62729383 4.84031868 -1 236 0 0 0 0\n"
        "E 9.75360012 -4.56668949 4.16055155 9.75360012 -4.55011749 4.13503313 -1 236 0 0 0 0\n"
        "E 9.75360012 -3.62729168 4.84032011 9.75360012 -3.0480001 5.21652508 -1 236 0 0 0 0\n"
        "F 5 236 -1 1 9.73455048 -4.57432652 4.17231178 9.71550083 -4.55011749 4.13503313 9.75360012 -4.55011749 4.13503313 9.75360012 -4.56668949 4.16055155 9.75360012 -4.59853554 4.20959044 9.71550083 -4.59853649 4.20959044\n"
        "F 8 236 -1 0 0 0 0 9.71550083 -4.59853649 4.20959044 9.75360012 -4.59853554 4.20959044 9.75360012 -4.32613182 4.38649178 9.75360012 -4.01320124 4.5897131 9.75360012 -3.62729168 4.84032011 9.75360012 -3.0480001 5.21652508 9.71550083 -3.0480001 5.21652508 9.71550083 -4.32613182 4.38649225\n"
        "F 4 236 -1 0 0 0 0 9.75360012 -3.0480001 5.21650839 9.75360012 -3.0480001 5.1105237 9.71550083 -3.04800057 5.1105237 9.71550083 -3.04800057 5.21650839\n"
        "F 4 236 -1 0 0 0 0 9.75360012 -4.01320124 4.5180254 9.75360107 -4.01320124 4.48372602 9.71552086 -4.01320124 4.48372507 9.71551991 -4.01320124 4.51802444\n"
        "F 4 236 -1 0 0 0 0 9.75360012 -3.96036386 4.5180254 9.75360012 -4.01320124 4.5180254 9.71551991 -4.01320124 4.51802444 9.71551991 -3.96036386 4.51802444\n"
        "F 3 236 -1 0 0 0 0 9.75360012 -4.55011749 4.13503313 9.75360107 -4.01320124 4.48372602 9.75360012 -4.01320124 4.5180254\n"
        "F 7 236 -1 0 0 0 0 9.75360012 -3.0480001 5.11490822 9.75360012 -3.0480001 5.21650839 9.75360012 -3.60685921 4.81208134 9.75360012 -3.76627541 4.69671726 9.75360012 -4.01320124 4.5180254 9.75360012 -3.96036386 4.5180254 9.75360012 -3.0480001 5.1105237\n"
        "F 4 236 -1 0 0 0 0 9.71550083 -4.01319551 4.48371601 9.75360107 -4.01320124 4.48372602 9.75360012 -4.55011749 4.13503313 9.71550083 -4.55011749 4.13503313\n"
        "F 4 236 -1 0 0 0 0 9.75360012 -3.0480001 5.1105237 9.75360012 -3.96036386 4.5180254 9.71550083 -3.96036434 4.5180254 9.71550083 -3.04800081 5.11052418\n"
        "F 4 236 -1 0 0 0 0 9.71551991 -4.01320124 4.51802444 9.71550083 -4.55011749 4.13503313 9.71550083 -4.59853649 4.20959044 9.71550083 -3.04800057 5.2165246\n"
        "F 3 236 -1 0 0 0 0 9.71551991 -4.01320124 4.51802444 9.71552086 -4.01320124 4.48372507 9.71550083 -4.55011749 4.13503313\n"
        "F 4 236 -1 0 0 0 0 9.71551991 -3.96036386 4.51802444 9.71551991 -4.01320124 4.51802444 9.71550083 -3.04800057 5.2165246 9.71550083 -3.04800057 5.11052418\n"
        "F 5 236 -1 0 0 0 0 9.75360012 -4.01320124 4.5897131 9.75360012 -4.59853554 4.20959044 9.75360012 -4.56668949 4.16055155 9.75360012 -3.78671312 4.72495937 9.75360012 -3.62729168 4.84032011\n"
        "F 5 236 -1 0 0 0 0 9.75360012 -4.56668949 4.16055155 9.75360012 -4.55011749 4.13503313 9.75360012 -4.01320124 4.5180254 9.75360012 -3.76627541 4.69671726 9.75360012 -3.78671312 4.72495937\n"
        "F 3 236 -1 0 0 0 0 9.75360012 -3.60685921 4.81208134 9.75360012 -3.0480001 5.21650839 9.75360012 -3.62729383 4.84031868\n"
        "F 4 236 -1 1 9.75360107 -3.69678617 4.76852036 9.75360012 -3.62729383 4.84031868 9.75359917 -3.78671312 4.72495937 9.75360012 -3.76627541 4.69671726 9.75360012 -3.60685921 4.81208134\n";
    Document d;
    std::string err;
    CHECK(deserializeDocument(text, d, err));
    d.setContext(236);
    const size_t before = d.faces().size();
    int rect = -1;
    for (size_t i = 0; i < d.faces().size(); ++i) {
        const Face& f = d.faces()[i];
        if (f.verts.size() != 4) continue;
        Vec3 c;
        for (const Vec3& v : f.verts) c += v * 0.25f;
        if ((c - Vec3(9.7536f, -3.6968f, 4.7685f)).length() < 2e-3f) rect = int(i);
    }
    CHECK(rect >= 0);
    if (rect < 0) return;
    const float thick = 9.7536f - 9.7155f;
    const float sign = d.faces()[size_t(rect)].normal().x() > 0.f ? -1.f : 1.f;
    CHECK(pushPull(d, {rect}, thick * sign));
    auto hit = [&d](float y, float z) {
        Ray r;
        r.o = Vec3(10.f, y, z);
        r.d = Vec3(-1, 0, 0);
        for (const Face& f : d.faces()) {
            float t = 0.f;
            if (rayFace(f, r, t)) return true;
        }
        return false;
    };
    CHECK(!hit(-3.6968f, 4.7685f));  // the hole is open
    CHECK(hit(-4.2f, 4.41f));        // the board is still there beside it
    CHECK(hit(-3.3f, 4.95f));
    CHECK(d.faces().size() + 2 >= before);  // a hole adds walls; it does not take the board apart
}

static void testPushThroughExistingHole() {
    // A wall with a door-sized hole through it; then a slot is pushed down across the top, through
    // the height of the hole. The slot's side walls overlap the hole (open already) and the wall below it:
    // nothing may be left across the opening.
    Document w;
    w.extrudeFace(w.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
    Face door;
    door.verts = {Vec3(1, 0, 1.5f), Vec3(2, 0, 1.5f), Vec3(2, 0, 2.5f), Vec3(1, 0, 2.5f)};
    CHECK(embedFace(w, door));
    Ray rd;
    rd.o = Vec3(1.5f, -5.f, 2.f);
    rd.d = Vec3(0, 1, 0);
    const int di = pickFace(w, rd).index;
    CHECK(di >= 0);
    const float into = w.faces()[size_t(di)].normal().y() < 0.f ? -1.f : 1.f;
    CHECK(pushPullEmbedded(w, di, 0.2f * into));
    CHECK(pickFace(w, rd).index < 0);  // the hole is open

    Face slot;
    slot.verts = {Vec3(1.2f, 0, 3), Vec3(1.8f, 0, 3), Vec3(1.8f, 0.2f, 3), Vec3(1.2f, 0.2f, 3)};
    CHECK(embedFace(w, slot));
    Ray rs;
    rs.o = Vec3(1.5f, 0.1f, 8.f);
    rs.d = Vec3(0, 0, -1);
    const int si = pickFace(w, rs).index;
    CHECK(si >= 0);
    const float down = w.faces()[size_t(si)].normal().z() > 0.f ? -1.f : 1.f;
    CHECK(pushPullEmbedded(w, si, 3.f * down));
    for (float z : {0.5f, 2.f, 2.9f}) {
        Ray side;
        side.o = Vec3(1.5f, -5.f, z);
        side.d = Vec3(0, 1, 0);
        CHECK(pickFace(w, side).index < 0);  // open from front to back at every height
    }
    CHECK(pickFace(w, rs).index < 0);  // and from above
}

// Every edge of a closed solid lies between exactly two faces (judged at the edge's midpoint, since faces may
// have extra vertices along an edge). Returns how many edges do not.
static int edgesNotBetweenTwoFaces(const Document& d) {
    auto distToSeg = [](const Vec3& p, const Vec3& a, const Vec3& b) {
        const Vec3 ab = b - a;
        const float L2 = Vec3::dotProduct(ab, ab);
        const float t = L2 < 1e-12f ? 0.f : std::clamp(Vec3::dotProduct(p - a, ab) / L2, 0.f, 1.f);
        return (a + ab * t - p).length();
    };
    int bad = 0;
    for (const Edge& e : d.edges()) {
        const Vec3 m = (e.a + e.b) * 0.5f;
        int n = 0;
        for (const Face& F : d.faces())
            for (size_t k = 0; k < F.verts.size(); ++k)
                if (distToSeg(m, F.verts[k], F.verts[(k + 1) % F.verts.size()]) < 1e-3f) {
                    ++n;
                    break;
                }
        if (n != 2) ++bad;
    }
    return bad;
}

static void testHoleNextToSlot() {
    // A slot across the top of a box, 1 deep. Then a rectangle on the top whose side lies on the slot's edge is
    // pushed down through the whole box: the hole opens into the slot above the slot's floor. No line may be
    // left across the top of that opening (it used to stay, as a face with no area), and below the slot's floor
    // the wall between the hole and the solid must stay.
    Document d;
    d.extrudeFace(d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2)), 3.f);
    auto pushTop = [&](const std::vector<Vec3>& rect, float depth) {
        Face f;
        f.verts = rect;
        CHECK(embedFace(d, f));
        Ray r;
        r.o = (rect[0] + rect[2]) * 0.5f + Vec3(0, 0, 5);
        r.d = Vec3(0, 0, -1);
        const int i = pickFace(d, r).index;
        CHECK(i >= 0);
        if (i < 0) return;
        const float down = d.faces()[size_t(i)].normal().z() > 0.f ? -1.f : 1.f;
        CHECK(pushPullEmbedded(d, i, depth * down));
    };
    pushTop({Vec3(1.8f, 0, 3), Vec3(2.2f, 0, 3), Vec3(2.2f, 2, 3), Vec3(1.8f, 2, 3)}, 1.f);  // the slot
    CHECK(edgesNotBetweenTwoFaces(d) == 0);
    pushTop({Vec3(1, 0.5f, 3), Vec3(1.8f, 0.5f, 3), Vec3(1.8f, 1.5f, 3), Vec3(1, 1.5f, 3)}, 3.f);  // the hole

    for (const Face& F : d.faces()) {  // no face without area
        Vec3 sum;
        for (size_t k = 0; k < F.verts.size(); ++k) sum += Vec3::crossProduct(F.verts[k], F.verts[(k + 1) % F.verts.size()]);
        CHECK(0.5f * sum.length() > 1e-3f);
    }
    CHECK(edgesNotBetweenTwoFaces(d) == 0);  // no loose line, no opening into the solid
    Ray across;  // from inside the hole toward the slot
    across.d = Vec3(1, 0, 0);
    across.o = Vec3(1.4f, 1.f, 2.5f);  // above the slot's floor: open
    const FaceHit high = pickFace(d, across);
    CHECK(high.index >= 0 && std::fabs(high.t - 0.8f) < 1e-3f);  // through the opening to the slot's far wall at x = 2.2
    across.o = Vec3(1.4f, 1.f, 1.f);  // below it: the wall at x = 1.8
    const FaceHit low = pickFace(d, across);
    CHECK(low.index >= 0 && std::fabs(low.t - 0.4f) < 1e-3f);
}

static void testHandDrawnNearBorder() {
    // Corners drawn a hair off the border of the surface (as snapped points are) must still count as on
    // it: on a box that is turned and tilted, a slot from the top and a doorway from the top of the front
    // are dug cleanly, nothing is left across the opening.
    const float a = 0.7f, b = 0.35f;
    auto rot = [a, b](Vec3 p) {
        Vec3 q(p.x() * std::cos(a) - p.y() * std::sin(a), p.x() * std::sin(a) + p.y() * std::cos(a), p.z());
        return Vec3(q.x(), q.y() * std::cos(b) - q.z() * std::sin(b), q.y() * std::sin(b) + q.z() * std::cos(b));
    };
    for (int mode = 0; mode < 2; ++mode) {
        for (float j : {-0.0008f, 0.0008f}) {
            Document d;
            d.extrudeFace(d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 6, 2)), 3.f);
            Document w;
            for (const Face& f : d.faces()) {
                Face g = f;
                for (Vec3& v : g.verts) v = rot(v);
                w.addFace(g);
            }
            Face s;
            if (mode == 0)
                s.verts = {rot({2, j, 3}), rot({3, -j, 3}), rot({3, 0.6f, 3}), rot({2, 0.6f, 3})};
            else
                s.verts = {rot({2, 0, 2}), rot({3, 0, 2}), rot({3, 0, 3 + j}), rot({2, 0, 3 - j})};
            CHECK(embedFace(w, s));
            Ray r;
            const Vec3 c = mode == 0 ? rot({2.5f, 0.3f, 3}) : rot({2.5f, 0, 2.5f});
            const Vec3 dirIn = mode == 0 ? Vec3(0, 0, -1) : rot({0, 1, 0}) - rot({0, 0, 0});
            r.o = c - dirIn * 5.f;
            r.d = dirIn;
            const FaceHit hit = pickFace(w, r);
            CHECK(hit.index >= 0);
            const float dist = (Vec3::dotProduct(w.faces()[size_t(hit.index)].normal(), dirIn) < 0.f ? -1.f : 1.f) *
                               (mode == 0 ? 1.2f : 0.7f);
            CHECK(pushPullEmbedded(w, hit.index, dist));
            // From the front, straight in at the middle of the dug part: the first thing hit must be
            // inside the box (the back of the pocket), not a face left in the front plane.
            const Vec3 fn = rot({0, -1, 0}) - rot({0, 0, 0});
            Ray pr;
            pr.o = rot({2.5f, 0, 2.4f}) + fn * 4.f;
            pr.d = fn * -1.f;
            const FaceHit h2 = pickFace(w, pr);
            CHECK(h2.index >= 0);
            CHECK(h2.t - 4.f > 0.05f);
        }
    }
}

static void testFillEnclosedArea() {
    auto down = [](float x, float y) {
        Ray r;
        r.o = Vec3(x, y, 5.f);
        r.d = Vec3(0, 0, -1);
        return r;
    };
    auto loop = [](Document& d, std::vector<Vec3> pts) {
        for (size_t i = 0; i < pts.size(); ++i) d.addEdge(pts[i], pts[(i + 1) % pts.size()]);
    };
    auto totalArea = [](const Document& d) {
        double s = 0;
        for (const Face& f : d.faces()) s += faceArea(f);
        return s;
    };
    // An L shape (concave): 2 x 2 minus a 1 x 1 corner = area 3, made of convex faces.
    Document d;
    loop(d, {Vec3(0, 0, 0), Vec3(2, 0, 0), Vec3(2, 1, 0), Vec3(1, 1, 0), Vec3(1, 2, 0), Vec3(0, 2, 0)});
    CHECK(d.faces().empty());
    CHECK(fillEnclosedArea(d, down(3.f, 3.f)) == 0);  // outside: nothing
    std::vector<int> added;
    CHECK(fillEnclosedArea(d, down(0.5f, 0.5f), &added) >= 2);
    CHECK(std::fabs(totalArea(d) - 3.0) < 1e-3);
    for (const Face& f : d.faces()) CHECK(f.normal().z() > 0.99f);  // face up
    const size_t n = d.faces().size();
    CHECK(fillEnclosedArea(d, down(0.5f, 0.5f)) == 0);  // already a face there
    CHECK(d.faces().size() == n);

    // Lines that cross without a shared end point (a # shape): the middle square is enclosed.
    Document h;
    h.addEdge(Vec3(-1, 1, 0), Vec3(4, 1, 0));
    h.addEdge(Vec3(-1, 3, 0), Vec3(4, 3, 0));
    h.addEdge(Vec3(1, -1, 0), Vec3(1, 4, 0));
    h.addEdge(Vec3(3, -1, 0), Vec3(3, 4, 0));
    CHECK(fillEnclosedArea(h, down(2.f, 2.f)) == 1);
    CHECK(std::fabs(totalArea(h) - 4.0) < 1e-3);
    CHECK(fillEnclosedArea(h, down(0.f, 0.f)) == 0);  // an open corner of the #: not enclosed

    // An open shape (one side missing): not enclosed.
    Document o;
    o.addEdge(Vec3(0, 0, 0), Vec3(2, 0, 0));
    o.addEdge(Vec3(2, 0, 0), Vec3(2, 2, 0));
    o.addEdge(Vec3(2, 2, 0), Vec3(0, 2, 0));
    CHECK(fillEnclosedArea(o, down(1.f, 1.f)) == 0);

    // In a vertical plane (a door outline drawn on a wall plane y = 0), clicked from the front.
    Document w;
    loop(w, {Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 2), Vec3(0, 0, 2)});
    Ray fr;
    fr.o = Vec3(0.5f, -5.f, 1.f);
    fr.d = Vec3(0, 1, 0);
    CHECK(fillEnclosedArea(w, fr) == 1);
    CHECK(std::fabs(totalArea(w) - 2.0) < 1e-3);
    CHECK(w.faces()[0].normal().y() < -0.99f);  // facing the viewer

    // A dangling line inside the loop and a loose line outside do not matter.
    Document x;
    loop(x, {Vec3(0, 0, 0), Vec3(2, 0, 0), Vec3(2, 2, 0), Vec3(0, 2, 0)});
    x.addEdge(Vec3(1, 1, 0), Vec3(1.5f, 1.5f, 0));  // loose end
    x.addEdge(Vec3(3, 0, 0), Vec3(5, 0, 0));
    CHECK(fillEnclosedArea(x, down(0.3f, 1.8f)) >= 1);
    CHECK(std::fabs(totalArea(x) - 4.0) < 1e-3);
    // A frame: two nested rectangles. Double-click between them: the area between, not the whole outer one.
    Document fr2;
    loop(fr2, {Vec3(0, 0, 0), Vec3(6, 0, 0), Vec3(6, 6, 0), Vec3(0, 6, 0)});
    loop(fr2, {Vec3(1, 1, 0), Vec3(5, 1, 0), Vec3(5, 5, 0), Vec3(1, 5, 0)});
    CHECK(fillEnclosedArea(fr2, down(0.5f, 3.f)) >= 4);
    CHECK(std::fabs(totalArea(fr2) - (36.0 - 16.0)) < 1e-3);  // 6x6 minus 4x4
    {
        Ray mid = down(3.f, 3.f);  // the middle is not part of it
        bool covered = false;
        for (const Face& f : fr2.faces()) {
            float t;
            if (rayFace(f, mid, t)) covered = true;
        }
        CHECK(!covered);
    }
    CHECK(fillEnclosedArea(fr2, down(3.f, 3.f)) >= 1);  // the inner rectangle gets its own face
    CHECK(std::fabs(totalArea(fr2) - 36.0) < 1e-3);

    // A frame whose hole is turned (not axis aligned) and off centre, and a second hole.
    Document fr3;
    loop(fr3, {Vec3(0, 0, 0), Vec3(10, 0, 0), Vec3(10, 6, 0), Vec3(0, 6, 0)});
    loop(fr3, {Vec3(2, 3, 0), Vec3(3, 2, 0), Vec3(4, 3, 0), Vec3(3, 4, 0)});
    loop(fr3, {Vec3(6, 1, 0), Vec3(8, 1, 0), Vec3(8, 2, 0), Vec3(6, 2, 0)});
    CHECK(fillEnclosedArea(fr3, down(0.5f, 0.5f)) >= 1);
    CHECK(std::fabs(totalArea(fr3) - (60.0 - 2.0 - 2.0)) < 1e-3);
}

static void testCoplanarConnected() {
    // A wall front cut into pieces by a door and a slot, plus a separate box far away with the same plane.
    Document w;
    w.extrudeFace(w.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
    Face door;
    door.verts = {Vec3(1, 0, 0.5f), Vec3(2, 0, 0.5f), Vec3(2, 0, 2.f), Vec3(1, 0, 2.f)};
    CHECK(embedFace(w, door));
    Ray r;
    r.o = Vec3(0.2f, -5.f, 2.8f);
    r.d = Vec3(0, 1, 0);
    const int fi = pickFace(w, r).index;
    CHECK(fi >= 0);
    const std::vector<int> all = w.coplanarConnectedFaces(fi);
    CHECK(all.size() == 5);  // 4 frame pieces + the door: the whole front
    CHECK(all[0] == fi);
    for (int i : all) CHECK(std::fabs(w.faces()[size_t(i)].normal().y() + 1.f) < 1e-4f);
    // A pocket face is not in the plane; the back of the wall is another surface.
    Document b = w;
    Ray back;
    back.o = Vec3(0.2f, 5.f, 2.8f);
    back.d = Vec3(0, -1, 0);
    CHECK(b.coplanarConnectedFaces(pickFace(b, back).index).size() == 1);
    // A face in the same plane that only touches at a corner is not connected.
    Document c;
    c.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    c.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(1, 1, 0), 1, 1));
    c.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(1, 0, 0), 1, 1));
    CHECK(c.coplanarConnectedFaces(0).size() == 3);  // 0-2 share an edge, 2-1 share an edge
    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(1, 1, 0), 1, 1));
    CHECK(e.coplanarConnectedFaces(0).size() == 1);
}

static void testOffsetChain() {
    auto V = [](float x, float y, float z = 0.f) { return Vec3(x, y, z); };
    // An open polyline (an L with a third leg) clicked on its middle segment: all three segments, in order.
    Document d;
    d.addEdge(V(0, 0), V(4, 0));
    d.addEdge(V(4, 0), V(4, 3));
    d.addEdge(V(4, 3), V(1, 3));
    d.addEdge(V(9, 9), V(10, 9));  // unrelated
    EdgeChain ch;
    CHECK(findEdgeChain(d, 1, V(0, 0, -1), ch));
    CHECK(ch.pts.size() == 4 && !ch.closed && ch.edges.size() == 3);
    CHECK(std::fabs(std::fabs(ch.normal.z()) - 1.f) < 1e-4f);
    std::vector<Vec3> off;
    CHECK(offsetChainPoints(ch, 0.5f, off) && off.size() == 4);
    // The offset runs parallel at 0.5: every offset point is 0.5 from the polyline's corner it belongs to,
    // and the middle corners are mitered (a right angle gives a corner at (+-0.5, +-0.5)).
    for (size_t i = 0; i < off.size(); ++i) CHECK((off[i] - ch.pts[i]).length() < 0.5f * 1.4143f + 1e-3f);
    CHECK(addOffsetChain(d, ch, 0.5f) == 3);
    CHECK(d.edges().size() == 4 + 3);

    // A closed loop (4 x 3 rectangle drawn as lines): offset the way that shrinks it by 0.5.
    Document r;
    r.addEdge(V(0, 0), V(4, 0));
    r.addEdge(V(4, 0), V(4, 3));
    r.addEdge(V(4, 3), V(0, 3));
    r.addEdge(V(0, 3), V(0, 0));
    EdgeChain rc;
    CHECK(findEdgeChain(r, 2, V(0, 0, -1), rc));
    CHECK(rc.closed && rc.pts.size() == 4 && rc.edges.size() == 4);
    std::vector<Vec3> in;
    const bool a = offsetChainPoints(rc, 0.5f, in), b = offsetChainPoints(rc, -0.5f, in);
    CHECK(a != b || a);  // one of them shrinks, the other grows
    std::vector<Vec3> shrink, grow;
    CHECK(offsetChainPoints(rc, 0.5f, shrink));
    CHECK(offsetChainPoints(rc, -0.5f, grow));
    auto areaOf = [](const std::vector<Vec3>& p) {
        double s = 0;
        for (size_t i = 0; i < p.size(); ++i) {
            const Vec3& u = p[i];
            const Vec3& w = p[(i + 1) % p.size()];
            s += double(u.x()) * w.y() - double(w.x()) * u.y();
        }
        return std::fabs(s) * 0.5;
    };
    const double a1 = areaOf(shrink), a2 = areaOf(grow);
    CHECK(std::fabs(std::min(a1, a2) - 3.0 * 2.0) < 1e-3);   // 3 x 2
    CHECK(std::fabs(std::max(a1, a2) - 5.0 * 4.0) < 1e-3);   // 5 x 4
    CHECK(!offsetChainPoints(rc, std::max(0.5f, 1.6f), shrink) || !offsetChainPoints(rc, -1.6f, grow));  // too far collapses one way
    CHECK(addOffsetChain(r, rc, 0.5f) + addOffsetChain(r, rc, -0.5f) >= 4);

    // A junction ends the chain: a T (three edges meeting at one point).
    Document t;
    t.addEdge(V(0, 0), V(2, 0));
    t.addEdge(V(2, 0), V(4, 0));
    t.addEdge(V(2, 0), V(2, 2));
    EdgeChain tc;
    CHECK(findEdgeChain(t, 0, V(0, 0, -1), tc));
    CHECK(tc.pts.size() == 2);  // stops at the junction

    // A single vertical line: the plane faces the viewer (viewed along +y here).
    Document v;
    v.addEdge(V(0, 0, 0), V(0, 0, 2));
    EdgeChain vc;
    CHECK(findEdgeChain(v, 0, V(0, 1, 0), vc));
    CHECK(std::fabs(std::fabs(vc.normal.y()) - 1.f) < 1e-3f);
    CHECK(addOffsetChain(v, vc, 0.3f) == 1);
}

// Three slots pushed through a wall: no seam lines may be left on the slot walls (coplanar pieces only).
static void testNoSeamLinesAfterPushes() {
    Document w;
    w.extrudeFace(w.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 10, 0.3f)), 3.f);
    const float xs[3] = {1, 4, 7}, z0[3] = {0.5f, 1.2f, 0.8f};
    for (int k = 0; k < 3; ++k) {
        Face s;
        const float x = xs[k];
        s.verts = {Vec3(x, 0, z0[k]), Vec3(x + 1, 0, z0[k]), Vec3(x + 1, 0, 3), Vec3(x, 0, 3)};
        embedFace(w, s);
        Ray r; r.o = Vec3(x + 0.5f, -5, (z0[k] + 3) / 2); r.d = Vec3(0, 1, 0);
        const int i = pickFace(w, r).index;
        CHECK(i >= 0);
        CHECK(pushPullEmbedded(w, i, 0.3f * (w.faces()[size_t(i)].normal().y() < 0 ? -1.f : 1.f)));
    }
    auto onSeg = [](Vec3 p, Vec3 a, Vec3 b) {
        Vec3 ab = b - a;
        float t = std::clamp(Vec3::dotProduct(p - a, ab) / Vec3::dotProduct(ab, ab), 0.f, 1.f);
        return (a + ab * t - p).length() < 1e-3f;
    };
    for (const Edge& e : w.edges()) {
        const Vec3 m = (e.a + e.b) * 0.5f;
        std::vector<const Face*> fs;
        for (const Face& f : w.faces())
            for (size_t k = 0; k < f.verts.size(); ++k)
                if (onSeg(m, f.verts[k], f.verts[(k + 1) % f.verts.size()])) { fs.push_back(&f); break; }
        CHECK(!fs.empty());
        bool seam = fs.size() >= 2;
        for (size_t k = 1; k < fs.size(); ++k)
            if (Vec3::dotProduct(fs[0]->normal(), fs[k]->normal()) < 0.9999f) seam = false;
        CHECK(!seam);
    }
}

static void testHide() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(10, 0, 0), 1, 1));
    Ray r; r.o = Vec3(1, 1, 5); r.d = Vec3(0, 0, -1);
    CHECK(pickFace(d, r).valid());
    d.selectFace(0, false);
    const int n = d.hideSelected();
    CHECK(n >= 5);  // the face and its outline
    CHECK(d.selectedEdgeCount() == 0 && d.selectedFaceCount() == 0);
    CHECK(!pickFace(d, r).valid());                       // not picked
    CHECK(!pickEdge(d, Ray{Vec3(1, 0, 5), Vec3(0, 0, -1)}, 0.001f, 8.f).valid());
    d.selectAll();
    CHECK(d.selectedFaceCount() == 1);                    // only the visible square
    CHECK(d.hiddenCount() == n);
    CHECK(d.showAll() == n);
    CHECK(d.hiddenCount() == 0 && pickFace(d, r).valid());
}

static void testMathAndCamera() {
    // Mat4 inverse, lookAt, perspective: M * M^-1 = I, and the eye maps to the origin.
    Camera cam;
    const Mat4 vp = cam.projection(1.5f) * cam.view();
    const Mat4 id = vp * vp.inverted();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) CHECK(near(id.at(r, c), r == c ? 1.f : 0.f, 1e-3f));
    CHECK(near(cam.view().map(cam.eye()).length(), 0.f, 1e-3f));
    // Quat: rotating z by 90 degrees about x gives -y; fromAxes round trip.
    const Quat q = Quat::fromAxisAndAngle(1, 0, 0, 90.f);
    CHECK(nearlyEqual(q.rotatedVector(Vec3(0, 0, 1)), Vec3(0, -1, 0), 1e-5f));
    CHECK(nearlyEqual(q.rotatedVector(Vec3(0, 1, 0)), Vec3(0, 0, 1), 1e-5f));
    const Quat a = Quat::fromAxes(Vec3(0, 1, 0), Vec3(0, 0, 1), Vec3(1, 0, 0));
    CHECK(nearlyEqual(a.rotatedVector(Vec3(1, 0, 0)), Vec3(0, 1, 0), 1e-5f));
    CHECK(nearlyEqual(a.rotatedVector(Vec3(0, 1, 0)), Vec3(0, 0, 1), 1e-5f));
    CHECK(nearlyEqual(a.rotatedVector(Vec3(0, 0, 1)), Vec3(1, 0, 0), 1e-5f));
    // Camera: the target projects to the screen center, and the center ray passes through it.
    cam.frame(Vec3(0, 0, 0), Vec3(4, 2, 2));
    float x, y;
    CHECK(cam.project(cam.target(), 800, 600, x, y) && near(x, 400.f, 0.01f) && near(y, 300.f, 0.01f));
    Ray r = cam.ray(400.f, 300.f, 800, 600);
    CHECK(near(Vec3::crossProduct(r.d, cam.target() - r.o).length(), 0.f, 1e-3f));
    // ray() inverts project() for an arbitrary point, in perspective and orthographic mode.
    for (int ortho = 0; ortho < 2; ++ortho) {
        cam.setOrtho(ortho == 1);
        const Vec3 p(3.f, 1.f, 0.5f);
        CHECK(cam.project(p, 800, 600, x, y));
        r = cam.ray(x, y, 800, 600);
        CHECK(near(Vec3::crossProduct(r.d, p - r.o).length(), 0.f, 1e-3f));
        CHECK(ortho == (r.orthoPixel > 0.f));
    }
    cam.setOrtho(false);
    // Standard views look along the right axis: top = from +z.
    cam.setStandardView(Camera::StdView::Top);
    CHECK(near(cam.back().z(), 1.f, 1e-5f) && near(cam.up().y(), 1.f, 1e-5f));
    cam.setStandardView(Camera::StdView::Front);
    CHECK(near(cam.back().y(), -1.f, 1e-5f) && near(cam.up().z(), 1.f, 1e-5f));
    // Zoom about the cursor keeps the model point under the cursor in place (pivot given).
    cam.setStandardView(Camera::StdView::Iso);
    const Vec3 p(1.f, 1.f, 0.f);
    CHECK(cam.project(p, 800, 600, x, y));
    r = cam.ray(x, y, 800, 600);
    const float t = Vec3::dotProduct(p - r.o, r.d);
    cam.zoomAt(x, y, 800, 600, 300.f, t);
    float x2, y2;
    CHECK(cam.project(p, 800, 600, x2, y2) && near(x2, x, 0.05f) && near(y2, y, 0.05f));
    // Orbit keeps the camera upright (up.z stays positive) however far you drag.
    cam.orbit(0.f, -5000.f);
    CHECK(cam.up().z() > 0.f);
    cam.orbit(0.f, 5000.f);
    CHECK(cam.up().z() > 0.f);
}

static void testSoftSurface() {
    auto down = [](float x, float y) {
        Ray r;
        r.o = Vec3(x, y, 20.f);
        r.d = Vec3(0, 0, -1);
        return r;
    };
    // An outline with a hole (a house plan: outer and inner lines), filled between: several faces, no cut lines.
    Document d;
    auto loop = [&](std::vector<Vec3> p) {
        for (size_t i = 0; i < p.size(); ++i) d.addEdge(p[i], p[(i + 1) % p.size()]);
    };
    loop({Vec3(0, 0, 0), Vec3(8, 0, 0), Vec3(8, 6, 0), Vec3(0, 6, 0)});
    loop({Vec3(0.3f, 0.3f, 0), Vec3(7.7f, 0.3f, 0), Vec3(7.7f, 5.7f, 0), Vec3(0.3f, 5.7f, 0)});
    CHECK(fillEnclosedArea(d, down(0.1f, 3.f)) >= 4);
    const size_t pieces = d.faces().size();
    const int first = pickFace(d, down(4.f, 0.1f)).index;
    CHECK(first >= 0);
    CHECK(d.softSurfaceFaces(first).size() == pieces);  // the whole frame is one surface
    d.selectFace(first, false);
    int sel = 0;
    for (const Face& f : d.faces()) sel += f.selected ? 1 : 0;
    CHECK(size_t(sel) == pieces);  // picking one piece selects them all

    // Pull all of it in one go: 8 outer + inner walls, one cap per piece; looking in from the side hits the
    // outer wall, and the middle (the hole) stays open.
    const float up = d.faces()[size_t(first)].normal().z() > 0.f ? 1.f : -1.f;
    const size_t before = d.faces().size();
    d.extrudeFaces(d.softSurfaceFaces(first), 3.f * up);
    CHECK(d.faces().size() >= before * 2 + 8);  // caps + walls (the outline is cut at the corners of the pieces)
    Ray side;
    side.o = Vec3(4.f, -10.f, 1.5f * up);
    side.d = Vec3(0, 1, 0);
    const FaceHit hs = pickFace(d, side);
    CHECK(hs.index >= 0);
    CHECK(std::fabs(d.faces()[size_t(hs.index)].normal().y() + 1.f) < 1e-3f);  // an outer wall faces out
    Ray mid = down(4.f, 3.f);
    CHECK(pickFace(d, mid).index < 0);  // the hole is open
    // Walls all around: from inside the hole looking at the inner wall.
    Ray inner;
    inner.o = Vec3(4.f, 3.f, 1.5f * up);
    inner.d = Vec3(0, 1, 0);
    const FaceHit hi = pickFace(d, inner);
    CHECK(hi.index >= 0);
    CHECK(d.faces()[size_t(hi.index)].normal().y() < -0.99f);  // inner wall faces into the hole

    // A face with a drawn outline (a door on a wall) is a separate surface from the wall around it.
    Document w;
    w.extrudeFace(w.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
    Face door;
    door.verts = {Vec3(1, 0, 0.5f), Vec3(2, 0, 0.5f), Vec3(2, 0, 2.f), Vec3(1, 0, 2.f)};
    CHECK(embedFace(w, door));
    Ray fr;
    fr.o = Vec3(0.2f, -5.f, 2.8f);
    fr.d = Vec3(0, 1, 0);
    CHECK(w.softSurfaceFaces(pickFace(w, fr).index).size() == 4);  // the 4 frame pieces, not the door
    Ray dr;
    dr.o = Vec3(1.5f, -5.f, 1.f);
    dr.d = Vec3(0, 1, 0);
    CHECK(w.softSurfaceFaces(pickFace(w, dr).index).size() == 1);
}

static void testPlaneFromNormal() {
    const DrawPlane w = DrawPlane::fromNormal(Vec3(1, 2, 3), Vec3(1, 0, 0));  // plane x = 1
    CHECK(near(w.n.x(), 1.f) && near(w.origin.x(), 1.f) && near(w.origin.y(), 0.f));
    CHECK(near(Vec3::crossProduct(w.u, w.v).x(), 1.f));  // u x v == n
    CHECK(near(w.at(2, 3).x(), 1.f));                         // points stay on the plane
    const Face f = makeRectangle(w, Vec3(1, 0, 0), 2, 3);  // a rectangle standing in the YZ plane
    CHECK(f.verts.size() == 4 && near(f.normal().x(), 1.f));
    for (const Vec3& v : f.verts) CHECK(near(v.x(), 1.f));
    const DrawPlane g = DrawPlane::fromNormal(Vec3(0, 5, 2), Vec3(0, 1, 0));  // plane y = 5
    CHECK(near(Vec3::crossProduct(g.u, g.v).y(), 1.f) && near(g.v.z(), 1.f));
    const DrawPlane h = DrawPlane::fromNormal(Vec3(1, 1, 4), Vec3(0, 0, 1));
    CHECK(h.isHorizontal() && near(h.origin.z(), 4.f));
}

static void testExpandSelection() {
    // Three 1x1 boxes side by side (top faces only, for brevity: squares) plus a long strip on top touching all.
    Document d;
    for (int k = 0; k < 3; ++k) d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(float(k) * 3.f, 0, 0), 1, 1));
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 1, 0), 7, 1));  // edge y=1 touches all three squares
    d.selectFace(3, false);
    CHECK(d.selectedFaceCount() == 1);
    CHECK(d.expandSelection() == 3);  // the three squares, including the middle one (partial edge overlap)
    CHECK(d.selectedFaceCount() == 4);
    CHECK(d.expandSelection() == 0);
    // Step by step: a chain A-B-C grows one face per step.
    Document c;
    for (int k = 0; k < 3; ++k) c.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(float(k), 0, 0), 1, 1));
    c.selectFace(0, false);
    CHECK(c.expandSelection() == 1 && c.selectedFaceCount() == 2);
    CHECK(c.expandSelection() == 1 && c.selectedFaceCount() == 3);
    CHECK(c.faceContainingEdge(0) >= 0);
}

static void testEraseBoxSelected() {
    const Document::ScreenProject top = [](const Vec3& p, float& x, float& y) {
        x = p.x();
        y = p.y();
        return true;
    };
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    d.selectInRect(top, {-1, -1, 3, 3}, false, false);
    d.eraseSelected();
    CHECK(d.faces().empty() && d.edges().empty());  // no outline left behind after a box selection
    Document e;  // a plain face click still keeps the outline
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    e.selectFace(0, false);
    e.eraseSelected();
    CHECK(e.faces().empty() && e.edges().size() == 4);
}

static void testStackedFaces() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(1), Vec3(0, 0, 1), 6, 6));  // big top
    d.addFace(makeRectangle(DrawPlane::horizontal(1), Vec3(2, 2, 1), 2, 1));  // rectangle drawn on it
    Ray r;
    r.o = Vec3(3, 2.5f, 10);
    r.d = Vec3(0, 0, -1);
    const auto hits = pickFacesNear(d, r);
    CHECK(hits.size() == 2 && hits[0].index == 1 && hits[1].index == 0);  // smallest first
    CHECK(pickFace(d, r).index == 1);
    r.o = Vec3(0.5f, 0.5f, 10);  // outside the small one: only the big face
    CHECK(pickFacesNear(d, r).size() == 1 && pickFace(d, r).index == 0);
    const auto lv = faceStackLevels(d);
    CHECK(lv[0] == 0 && lv[1] == 1);
}

static void testDoorInWall() {
    // A wall 4 wide (x), 0.2 thick (y), 3 high (z), made by pulling up a 4 x 0.2 rectangle.
    Document w;
    w.extrudeFace(w.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
    const size_t before = w.faces().size();
    auto onPlaneY = [](const Face& f, float y) {
        for (const Vec3& v : f.verts)
            if (!near(v.y(), y)) return false;
        return true;
    };
    // A door rectangle on the front (y = 0): x 1..2, z 0.5..2, clear of the wall's border.
    Face door;
    door.verts = {Vec3(1, 0, 0.5f), Vec3(2, 0, 0.5f), Vec3(2, 0, 2.f), Vec3(1, 0, 2.f)};
    CHECK(embedFace(w, door));
    CHECK(w.faces().size() == before + 4);  // the front is replaced by 4 frame pieces and the door: +4
    double front = 0;
    int doorIdx = -1;
    for (size_t i = 0; i < w.faces().size(); ++i) {
        const Face& f = w.faces()[i];
        if (!onPlaneY(f, 0.f)) continue;
        front += faceArea(f);
        if (std::fabs(faceArea(f) - 1.5f) < 1e-3f) doorIdx = int(i);
    }
    CHECK(std::fabs(front - 12.0) < 1e-3);  // frame + door still tile the 4 x 3 front
    CHECK(doorIdx >= 0);
    // The door is the smallest face under a ray through it, so the Push/Pull tool picks it.
    Ray r;
    r.o = Vec3(1.5f, -5.f, 1.f);
    r.d = Vec3(0, 1, 0);
    CHECK(pickFace(w, r).index == doorIdx);

    const float intoWall = w.faces()[size_t(doorIdx)].normal().y() < 0.f ? -1.f : 1.f;  // dist sign that moves +y
    Document pocket = w;
    CHECK(pushPullEmbedded(pocket, doorIdx, 0.1f * intoWall));
    CHECK(pocket.faces().size() == w.faces().size() - 1 + 4 + 1);  // door gone; 4 side walls and a floor

    Document hole = w;
    CHECK(pushPullEmbedded(hole, doorIdx, 0.2f * intoWall));  // all the way to the back
    bool floorLeft = false;
    int backPieces = 0;
    for (const Face& f : hole.faces()) {
        if (onPlaneY(f, 0.2f)) {
            ++backPieces;
            Ray down;
            down.o = Vec3(1.5f, 0.2f, 5.f);
            down.d = Vec3(0, 0, -1);
            (void)down;
            float t;
            Ray through;
            through.o = Vec3(1.5f, 0.2f, 1.25f) + Vec3(0, 5.f, 0);
            through.d = Vec3(0, -1, 0);
            if (rayFace(f, through, t)) floorLeft = true;  // something still covers the opening
        }
    }
    CHECK(!floorLeft);            // no floor: it is a hole through the wall
    CHECK(backPieces == 4);       // the back face was cut into 4 pieces around the opening
    // A doorway drawn from the bottom of the wall: x 1..2, z 0..2 touches the bottom border.
    Document dw;
    dw.extrudeFace(dw.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
    Face doorway;
    doorway.verts = {Vec3(1, 0, 0), Vec3(2, 0, 0), Vec3(2, 0, 2.f), Vec3(1, 0, 2.f)};
    CHECK(embedFace(dw, doorway));
    int di = -1;
    for (size_t i = 0; i < dw.faces().size(); ++i)
        if (onPlaneY(dw.faces()[i], 0.f) && std::fabs(faceArea(dw.faces()[i]) - 2.f) < 1e-3f &&
            Vec3::dotProduct(dw.faces()[i].normal(), Vec3(0, 1, 0)) != 0.f) {
            // the doorway face is the 1 x 2 one (the left frame piece 1 x 2 has the same area: pick by centroid)
            Vec3 cen(0, 0, 0);
            for (const Vec3& v : dw.faces()[i].verts) cen += v;
            cen = cen * 0.25f;
            if (near(cen.x(), 1.5f)) di = int(i);
        }
    CHECK(di >= 0);
    const float sgn2 = dw.faces()[size_t(di)].normal().y() < 0.f ? -1.f : 1.f;
    CHECK(pushPullEmbedded(dw, di, 0.2f * sgn2));  // all the way through
    int atGroundInDoorway = 0;
    Ray up;
    up.o = Vec3(1.5f, 0.1f, -5.f);
    up.d = Vec3(0, 0, 1);
    for (const Face& f : dw.faces()) {
        bool z0 = true;
        for (const Vec3& v : f.verts) z0 = z0 && near(v.z(), 0.f);
        float t;
        if (z0 && rayFace(f, up, t)) ++atGroundInDoorway;
    }
    CHECK(atGroundInDoorway == 0);  // the underside of the wall is open in the doorway

    // A plain face is not "embedded": the ordinary extrude handles it.
    Document box;
    const int top = box.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    CHECK(!pushPullEmbedded(box, top, 1.f));
}

static bool edgeUsedByFace(const Document& d, const Edge& e) {
    const Vec3 m = (e.a + e.b) * 0.5f;
    for (const Face& f : d.faces())
        for (size_t k = 0; k < f.verts.size(); ++k) {
            const Vec3 a = f.verts[k], b = f.verts[(k + 1) % f.verts.size()];
            const Vec3 ab = b - a;
            const float L2 = Vec3::dotProduct(ab, ab);
            if (L2 < 1e-12f) continue;
            const float t = std::clamp(Vec3::dotProduct(m - a, ab) / L2, 0.f, 1.f);
            if ((a + ab * t - m).length() < 1e-3f) return true;
        }
    return false;
}

static void testSecondHoleStraddlesPieces() {
    Document w;
    w.extrudeFace(w.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 0.2f)), 3.f);
    auto findDoor = [&](float cx, float cz) {
        Ray ray;
        ray.o = Vec3(cx, -5.f, cz);
        ray.d = Vec3(0, 1, 0);
        return pickFace(w, ray).index;  // the smallest face there: the rectangle that was drawn
    };
    auto push = [&](float cx, float cz) {
        const int di = findDoor(cx, cz);
        CHECK(di >= 0);
        const float sgn = w.faces()[size_t(di)].normal().y() < 0.f ? -1.f : 1.f;
        CHECK(pushPullEmbedded(w, di, 0.2f * sgn));
    };
    Face d1;  // a doorway from the bottom
    d1.verts = {Vec3(1, 0, 0), Vec3(2, 0, 0), Vec3(2, 0, 2.f), Vec3(1, 0, 2.f)};
    CHECK(embedFace(w, d1));
    push(1.5f, 1.f);
    Face d2;  // a notch from the top whose rectangle straddles the pieces the first hole left on the back face
    d2.verts = {Vec3(1.5f, 0, 2.2f), Vec3(2.5f, 0, 2.2f), Vec3(2.5f, 0, 3.f), Vec3(1.5f, 0, 3.f)};
    CHECK(embedFace(w, d2));
    push(2.f, 2.6f);
    Ray r;  // through the notch, along y
    r.o = Vec3(2.f, -5.f, 2.6f);
    r.d = Vec3(0, 1, 0);
    int covering = 0;
    for (const Face& f : w.faces()) {
        float t;
        if (rayFace(f, r, t)) ++covering;
    }
    CHECK(covering == 0);  // nothing is left in the notch (no floor on the back face)
    r.o = Vec3(1.5f, -5.f, 1.f);  // and through the doorway
    covering = 0;
    for (const Face& f : w.faces()) {
        float t;
        if (rayFace(f, r, t)) ++covering;
    }
    CHECK(covering == 0);
    int orphans = 0;
    for (const Edge& e : w.edges())
        if (!edgeUsedByFace(w, e)) ++orphans;
    CHECK(orphans == 0);  // no loose lines across the openings
}

static void testCrossingLines() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2));
    const Vec3 L(0, 1, 0), R(4, 1, 0);
    d.addEdge(L, R);
    CHECK(autoFacesForEdge(d, L, R) == 2);  // the horizontal line divides the rectangle
    CHECK(d.faces().size() == 2);
    const Vec3 TL(0, 2, 0), B(2, 0, 0);  // corner to a point on the bottom edge, crossing the first line
    d.addEdge(TL, B);
    CHECK(autoFacesForEdge(d, TL, B) == 4);
    CHECK(d.faces().size() == 4);
    double area = 0;
    for (const Face& f : d.faces()) {
        Vec3 sum;
        for (size_t i = 0; i < f.verts.size(); ++i) sum += Vec3::crossProduct(f.verts[i], f.verts[(i + 1) % f.verts.size()]);
        area += 0.5 * double(sum.length());
        CHECK(near(f.normal().z(), 1.f));
    }
    CHECK(std::fabs(area - 8.0) < 1e-3);  // no overlaps, no gaps
    // The crossing became a shared corner: 4 faces around the point (1, 1).
    int atCrossing = 0;
    for (const Face& f : d.faces())
        for (const Vec3& v : f.verts) atCrossing += nearlyEqual(v, Vec3(1, 1, 0));
    CHECK(atCrossing == 4);

    // Two lines crossing in an empty area, then closed into a loop by two more: still works.
    Document x;
    auto line = [&](Vec3 a, Vec3 b) { x.addEdge(a, b); return autoFacesForEdge(x, a, b); };
    line(Vec3(0, 0, 0), Vec3(2, 2, 0));
    line(Vec3(0, 2, 0), Vec3(2, 0, 0));  // crosses at (1, 1)
    CHECK(x.edges().size() == 4);
    line(Vec3(0, 0, 0), Vec3(0, 2, 0));
    CHECK(x.faces().size() == 1);  // the left triangle closed
}

static void testVolumeSelect() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    d.extrudeFace(0, 1.f);  // a box: 6 faces, 12 edges
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(10, 0, 0), 2, 2));  // separate flat face
    d.addEdge(Vec3(20, 0, 0), Vec3(21, 0, 0));                           // loose edge
    CHECK(d.faces().size() == 7 && d.edges().size() == 12 + 4 + 1);

    // Double-click on one wall: the whole box, but not the other rectangle.
    d.selectConnectedFace(3, false);
    CHECK(d.selectedFaceCount() == 6 && d.selectedEdgeCount() == 12);
    CHECK(!d.faces()[6].selected);
    CHECK(d.selectionIsClosedVolume());

    // Starting from an edge of the box gives the same result.
    d.clearSelection();
    d.selectConnectedEdge(0, false);
    CHECK(d.selectedFaceCount() == 6 && d.selectedEdgeCount() == 12);

    // Never toggles: repeating (or shift-adding) keeps it selected.
    d.selectConnectedFace(3, true);
    CHECK(d.selectedFaceCount() == 6);

    // A single flat rectangle is a connected surface, not a closed volume.
    d.selectConnectedFace(6, false);
    CHECK(d.selectedFaceCount() == 1 && d.selectedEdgeCount() == 4);
    CHECK(!d.selectionIsClosedVolume());

    // Additive adds a second object to the selection.
    d.selectConnectedFace(0, true);
    CHECK(d.selectedFaceCount() == 7);

    // A loose edge has nothing connected to it: just that edge.
    d.selectConnectedEdge(16, false);
    CHECK(d.selectedFaceCount() == 0 && d.selectedEdgeCount() == 1);

    // Volume -> group -> single click anywhere on it selects all of it, and it moves as one.
    d.selectConnectedFace(0, false);
    CHECK(d.groupSelected());
    d.clearSelection();
    d.selectFace(2, false);
    CHECK(d.selectedFaceCount() == 6);
    d.translateSelected(Vec3(0, 0, 5));
    CHECK(near(d.faces()[0].verts[0].z(), 5.f) || near(d.faces()[0].verts[0].z(), 6.f));
    CHECK(near(d.faces()[6].verts[0].z(), 0.f));  // the other rectangle did not move
}

static void testRotate() {
    // A 2x2 square at (0,0)-(2,2); rotate 90 degrees about Z through its center (1,1).
    Document d;
    Face f = makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2);
    f.center = {Vec3(1, 1, 0), true};
    d.addFace(f);
    d.addEdge(Vec3(5, 5, 0), Vec3(6, 5, 0));  // unselected loose edge
    d.selectFace(0, false);

    d.rotateSelected(Vec3(1, 1, 0), Vec3(0, 0, 1), 90.f);
    // The corner (0,0) turns counter-clockwise about (1,1) to (2,0).
    CHECK(near(d.faces()[0].verts[0].x(), 2.f) && near(d.faces()[0].verts[0].y(), 0.f));
    CHECK(near(d.faces()[0].center.p.x(), 1.f) && near(d.faces()[0].center.p.y(), 1.f));  // pivot stays
    CHECK(near(d.faces()[0].normal().z(), 1.f));   // still faces up: rotation keeps the winding
    CHECK(near(d.edges().back().a.x(), 5.f));       // unselected geometry did not move
    CHECK(!d.addEdge(d.edges()[0].a, d.edges()[0].b));  // dedupe index was rebuilt

    // Rotating about the pivot by 360 degrees in 4 steps returns to the start.
    for (int i = 0; i < 3; ++i) d.rotateSelected(Vec3(1, 1, 0), Vec3(0, 0, 1), 90.f);
    CHECK(near(d.faces()[0].verts[0].x(), 0.f) && near(d.faces()[0].verts[0].y(), 0.f));

    // Rotation about X lifts a flat rectangle into a vertical one: (0,2,0) about the x axis by 90 -> (0,0,2).
    Document v;
    v.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    v.selectFace(0, false);
    v.rotateSelected(Vec3(0, 0, 0), Vec3(1, 0, 0), 90.f);
    bool found = false;
    for (const Vec3& p : v.faces()[0].verts)
        if (near(p.x(), 0.f) && near(p.y(), 0.f) && near(p.z(), 2.f)) found = true;
    CHECK(found);
    CHECK(near(std::fabs(v.faces()[0].normal().y()), 1.f));  // normal now points along +-Y

    // A negative angle undoes a positive one; a zero axis does nothing; undo restores the snapshot.
    v.rotateSelected(Vec3(0, 0, 0), Vec3(1, 0, 0), -90.f);
    CHECK(near(v.faces()[0].normal().z(), 1.f));
    const Vec3 before = v.faces()[0].verts[2];
    v.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 0), 45.f);
    CHECK(nearlyEqual(v.faces()[0].verts[2], before));
    History h;
    h.record(v);
    v.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 30.f);
    CHECK(h.undo(v) && nearlyEqual(v.faces()[0].verts[2], before));

    // Rotation about a slanted line through two points: the line through (0,0,0) and (1,1,0)
    // swaps x and y, so a half turn takes (1,0,0) to (0,1,0) and (2,0,0) to (0,2,0).
    Document s;
    s.addEdge(Vec3(1, 0, 0), Vec3(2, 0, 0));
    s.selectEdge(0, false);
    s.rotateSelected(Vec3(0, 0, 0), Vec3(1, 1, 0), 180.f);  // axis need not be a unit vector
    CHECK(nearlyEqual(s.edges()[0].a, Vec3(0, 1, 0)) && nearlyEqual(s.edges()[0].b, Vec3(0, 2, 0)));
    // Points on the axis do not move, whatever the pivot along the line is.
    Document t;
    t.addEdge(Vec3(1, 1, 1), Vec3(2, 2, 2));  // lies on the line through (0,0,0) and (1,1,1)
    t.selectEdge(0, false);
    t.rotateSelected(Vec3(3, 3, 3), Vec3(1, 1, 1), 77.f);
    CHECK(nearlyEqual(t.edges()[0].a, Vec3(1, 1, 1)) && nearlyEqual(t.edges()[0].b, Vec3(2, 2, 2)));
    // Plain Z axis still works through the same call: an edge along x turned 90 degrees ends up along y.
    Document u;
    u.addEdge(Vec3(0, 0, 0), Vec3(2, 0, 0));
    u.selectEdge(0, false);
    u.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 90.f);
    CHECK(nearlyEqual(u.edges()[0].b, Vec3(0, 2, 0)));

    // A grouped box rotates as one piece (group + selection already select all of it).
    Document g;
    g.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 2));
    g.extrudeFace(0, 1.f);
    g.selectConnectedFace(0, false);
    g.groupSelected();
    g.clearSelection();
    g.selectFace(1, false);
    CHECK(g.selectedFaceCount() == 6);
    g.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 90.f);
    Vec3 lo, hi;
    CHECK(g.bounds(lo, hi));
    CHECK(near(lo.x(), -2.f) && near(hi.x(), 0.f) && near(lo.y(), 0.f) && near(hi.y(), 2.f));  // swung to x in [-2,0]
}

static void testSelectionAxes() {
    // A "2x4": 3 long along X, 0.4 along Y, 0.1 thick. Square to the world: no local axes of its own.
    Document b;
    b.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 3, 0.4f));
    b.extrudeFace(0, 0.1f);
    b.selectConnectedFace(0, false);
    Vec3 axes[3];
    CHECK(!b.selectionAxes(axes));

    // Turn it 30 degrees about Z, then 40 about the board's own length: its local axes follow it.
    const Vec3 len = Vec3(std::cos(0.5235988f), std::sin(0.5235988f), 0.f);
    b.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 30.f);
    b.rotateSelected(Vec3(0, 0, 0), len, 40.f);
    CHECK(b.selectionAxes(axes));
    CHECK(nearlyEqual(axes[0], len));                                    // local X: along the board
    CHECK(near(std::fabs(Vec3::dotProduct(axes[0], axes[1])), 0.f));     // square to each other
    CHECK(near(std::fabs(Vec3::dotProduct(axes[0], axes[2])), 0.f));
    CHECK(near(std::fabs(Vec3::dotProduct(axes[1], axes[2])), 0.f));
    CHECK(axes[2].z() > 0.7f);                                           // local Z: still mostly up
    // Rotating about a local axis keeps the board's other axes square to it: about local Z by 90
    // turns the length onto the old local Y.
    const Vec3 oldY = axes[1];
    b.rotateSelected(Vec3(0, 0, 0), axes[2], 90.f);
    Vec3 after[3];
    CHECK(b.selectionAxes(after));
    CHECK(near(std::fabs(Vec3::dotProduct(after[0], oldY)), 1.f) || near(std::fabs(Vec3::dotProduct(after[1], oldY)), 1.f));

    // Nothing selected: no axes.
    b.clearSelection();
    CHECK(!b.selectionAxes(axes));

    // Group boxes: a grouped 2x4 square to the world keeps the world box; turned off every plane, its box turns
    // with it and stays 3 x 0.4 x 0.1.
    Document g;
    g.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 3, 0.4f));
    g.extrudeFace(0, 0.1f);
    g.selectConnectedFace(0, false);
    CHECK(g.groupSelected());
    const int id = g.faces()[0].group;
    Vec3 ax[3], lo, hi;
    g.groupBox(id, ax, lo, hi);
    CHECK(nearlyEqual(ax[0], Vec3(1, 0, 0)) && nearlyEqual(ax[2], Vec3(0, 0, 1)));
    CHECK(nearlyEqual(hi - lo, Vec3(3, 0.4f, 0.1f)));
    g.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 30.f);
    g.rotateSelected(Vec3(0, 0, 0), len, 40.f);
    g.groupBox(id, ax, lo, hi);
    CHECK(nearlyEqual(ax[0], len));
    CHECK(nearlyEqual(hi - lo, Vec3(3, 0.4f, 0.1f)));
    // The selection gets the same box (the Move tool's rotation grips sit on it).
    Vec3 sax[3], slo, shi;
    CHECK(g.selectionBox(sax, slo, shi));
    CHECK(nearlyEqual(sax[0], len) && nearlyEqual(shi - slo, Vec3(3, 0.4f, 0.1f)));
    g.clearSelection();
    CHECK(!g.selectionBox(sax, slo, shi));
}

static void testPointOnEdge() {
    Document d;
    d.addEdge(Vec3(0, 0, 0), Vec3(4, 0, 0));
    const float px = 0.001f;  // radius at t = 10, 50 px: 0.5 units
    auto pick = [&](float x, float y) {
        return pickPointOnEdge(d, Ray{Vec3(x, y, 10), Vec3(0, 0, -1)}, px, 50.f);
    };

    auto mid = pick(1.3f, 0.2f);  // beside the edge: the point slides along it
    CHECK(mid && near(mid->x(), 1.3f) && near(mid->y(), 0.f) && near(mid->z(), 0.f));
    CHECK(!pick(1.3f, 3.f).has_value());            // too far from the edge
    auto end = pick(4.2f, 0.1f);                     // past the end: clamped to the end point
    CHECK(end && near(end->x(), 4.f) && near(end->y(), 0.f));
    CHECK(!pick(6.f, 0.f).has_value());

    // A slanted ray still lands on the edge itself.
    auto slant = pickPointOnEdge(d, Ray{Vec3(2, -5, 5), Vec3(0, 1, -1).normalized()}, px, 50.f);
    CHECK(slant && near(slant->y(), 0.f) && near(slant->z(), 0.f) && near(slant->x(), 2.f));
}

static void testInsertDocument() {
    // A part inserted twice side by side, the second turned: each copy is one group of its own, its own outline
    // stays even where it touches the other copy, and the turn is about the part's origin.
    Document part;
    part.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, -1, 0), 2, 1));  // x 0..2, y -1..0
    part.extrudeFace(0, 1.f);
    Document d;
    const int g1 = d.insertDocument(part, Vec3(0, 0, 0), 0);
    const int g2 = d.insertDocument(part, Vec3(2, 0, 0), 1);  // turned +90: x -> y
    CHECK(g1 >= 0 && g2 >= 0 && g1 != g2);
    CHECK(d.faces().size() == 2 * part.faces().size() && d.edges().size() == 2 * part.edges().size());
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi));
    CHECK(std::fabs(lo.y() + 1.f) < 1e-5f && std::fabs(hi.y() - 2.f) < 1e-5f);  // the turned copy reaches y = 2
    CHECK(std::fabs(lo.x()) < 1e-5f && std::fabs(hi.x() - 3.f) < 1e-5f);  // turned: its 1 m depth now along x, at x 2..3
    for (const Face& f : d.faces()) CHECK(d.rootGroup(f.group) == g1 || d.rootGroup(f.group) == g2);
    // copySelection: select the second copy and copy it back to the origin
    d.clearSelection();
    d.selectAll();
    Vec3 slo, shi;
    CHECK(d.selectionBounds(slo, shi));
    const Document c = d.copySelection(Vec3(0, 0, 0) - slo);
    CHECK(c.faces().size() == d.faces().size());
}


static void testLayers() {
    // Two boxes, each made a group; a loose rectangle beside them.
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    d.extrudeFace(0, 1.f);
    d.selectFace(0, false);
    d.selectConnected();
    CHECK(d.groupSelected());
    const int wallGroup = d.faces()[0].group;
    d.clearSelection();
    const size_t firstB = d.faces().size();
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(3, 0, 0), 1, 1));
    d.extrudeFace(int(firstB), 1.f);
    d.selectFace(int(firstB), false);
    d.selectConnected();
    CHECK(d.groupSelected());
    d.clearSelection();
    const size_t firstLoose = d.faces().size();
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(6, 0, 0), 1, 1));

    // Layer 0 exists and is protected.
    CHECK(d.layers().size() == 1 && d.layers()[0].id == 0);
    CHECK(!d.renameLayer(0, "X") && !d.deleteLayer(0) && !d.setLayerVisible(0, false));

    // Add / name rules.
    const int walls = d.addLayer("Walls");
    CHECK(walls > 0 && d.layer(walls)->name == "Walls");
    const int dup = d.addLayer("Walls");
    CHECK(d.layer(dup)->name == "Walls (2)");
    const int unnamed = d.addLayer("");
    CHECK(d.layer(unnamed)->name.rfind("Layer ", 0) == 0);
    CHECK(!d.renameLayer(dup, "Walls"));        // taken
    CHECK(!d.renameLayer(dup, "   "));          // empty
    CHECK(d.renameLayer(dup, " Floors "));      // trimmed
    CHECK(d.layer(dup)->name == "Floors");
    CHECK(d.deleteLayer(unnamed) && !d.layer(unnamed));

    // Assign: select group A (one click selects the whole group) plus the loose face; only the group moves.
    d.selectFace(0, false);
    d.selectFace(int(firstLoose), true);
    Document::SelectionInfo info = d.selectionInfo();
    CHECK(info.groups == 1 && info.looseFaces == 1 && info.layer == 0);
    CHECK(d.setSelectionLayer(walls) == 1);
    CHECK(d.groupLayer(wallGroup) == walls);
    CHECK(d.selectionInfo().layer == walls);
    CHECK(d.layerUseCount(walls) == 1 && d.layerUseCount(0) == 1);
    d.clearSelection();

    // Hide the layer: group A disappears from drawing, picking and select-all; B and the loose face stay.
    CHECK(d.setLayerVisible(walls, false));
    int off = 0;
    for (const Face& f : d.faces()) {
        CHECK(f.offLayer == (f.group >= 0 && d.groupLayer(f.group) == walls));
        off += f.invisible();
    }
    CHECK(off > 0);
    const Ray downA{Vec3(0.5f, 0.5f, 10), Vec3(0, 0, -1)};
    CHECK(!pickFace(d, downA).valid());
    const Ray downB{Vec3(3.5f, 0.5f, 10), Vec3(0, 0, -1)};
    CHECK(pickFace(d, downB).valid());
    d.selectAll();
    for (const Face& f : d.faces()) CHECK(f.selected == !f.offLayer);
    d.clearSelection();

    // Hiding the layer of the selected group drops the selection.
    CHECK(d.setLayerVisible(walls, true));
    d.selectFace(0, false);
    CHECK(d.setLayerVisible(walls, false));
    CHECK(!d.hasSelection());

    // Save / load keeps layers, names with spaces, visibility and the group's layer.
    d.renameLayer(walls, "Outer walls");
    Document loaded;
    std::string err;
    CHECK(deserializeDocument(serializeDocument(d), loaded, err));
    CHECK(loaded.layers().size() == d.layers().size());
    CHECK(loaded.layer(walls) && loaded.layer(walls)->name == "Outer walls" && !loaded.layer(walls)->visible);
    CHECK(loaded.groupLayer(loaded.faces()[0].group) == walls);
    CHECK(loaded.faces()[0].offLayer);
    // A new layer after loading gets a fresh id.
    CHECK(loaded.addLayer("New") > dup);

    // Undo (History is document snapshots) restores visibility.
    History h;
    h.record(d);
    d.setLayerVisible(walls, true);
    CHECK(!d.faces()[0].offLayer);
    h.undo(d);
    CHECK(d.faces()[0].offLayer);
    d.setLayerVisible(walls, true);

    // Copies keep their original's layer; ungrouping returns the loose parts to Layer 0.
    d.selectFace(0, false);
    d.duplicateSelected(Vec3(0, 5, 0));
    int copyGroup = -1;
    for (const Face& f : d.faces())
        if (f.selected) copyGroup = f.group;
    CHECK(copyGroup >= 0 && copyGroup != wallGroup && d.groupLayer(d.rootGroup(copyGroup)) == walls);
    CHECK(d.ungroupSelected() > 0);
    for (const Face& f : d.faces())
        if (f.selected) CHECK(f.group < 0);
    d.clearSelection();

    // Nested: a group on a hidden layer inside a visible group is hidden; hiding the outer one hides everything in it.
    Document n;
    n.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    n.selectFace(0, false);
    n.groupSelected();
    const int inner = n.faces()[0].group;
    const int innerLayer = n.addLayer("Inner");
    n.setSelectionLayer(innerLayer);
    n.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(2, 0, 0), 1, 1));
    n.selectFace(0, false);
    n.selectFace(1, true);
    n.groupSelected();
    const int outer = n.rootGroup(inner);
    CHECK(outer != inner);
    n.clearSelection();
    n.setLayerVisible(innerLayer, false);
    CHECK(n.faces()[0].offLayer && !n.faces()[1].offLayer);
    // Window-selecting the outer group still works with its hidden part (hidden parts do not count).
    auto project = [](const Vec3& p, float& x, float& y) { x = p.x(); y = p.y(); return true; };
    n.selectInRect(project, {-1, -1, 4, 2}, false, false);
    CHECK(n.faces()[1].selected);
    n.clearSelection();
    // Deleting the layer puts its groups back on Layer 0 and shows them.
    CHECK(n.deleteLayer(innerLayer));
    CHECK(n.groupLayer(inner) == 0 && !n.faces()[0].offLayer);

    // Library parts bring their layers along by name.
    Document part;
    part.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    part.selectFace(0, false);
    part.groupSelected();
    const int cab = part.addLayer("Cabinets");
    part.setSelectionLayer(cab);
    Document host;
    const int hostCab = host.addLayer("Misc");
    (void)hostCab;
    host.insertDocument(part, Vec3(0, 0, 0), 0);
    bool found = false;
    for (const Layer& l : host.layers()) found = found || l.name == "Cabinets";
    CHECK(found);
    CHECK(host.layer(host.groupLayer(host.faces()[0].group))->name == "Cabinets");
    // Zoom Extents frames only what is shown.
    Document z;
    z.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 1, 1));
    z.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(100, 0, 0), 1, 1));
    z.selectFace(1, false);
    z.groupSelected();
    z.setSelectionLayer(z.addLayer("Far"));
    z.setLayerVisible(z.layers()[1].id, false);
    Vec3 lo, hi;
    CHECK(z.bounds(lo, hi) && near(hi.x(), 101.f));
    CHECK(z.bounds(lo, hi, true) && near(hi.x(), 1.f));
    std::printf("testLayers ok\n");
}

// command_log3 (2026-12-08): a wedge drawn as two halves has an inside wall. The line between the two halves of an end
// triangle is shared by both halves (one plane) AND by that inside wall (another plane). Deleting the line must keep
// the end triangle (the two halves become one surface) and only take the inside wall, which lost a boundary line.
static void testDeleteSeamWithInsideWall() {
    Document d;
    const Vec3 apex(0, 0, 1), base(0, 0, 0), left(0, -1, 0), right(0, 1, 0), back(3, 0, 0), backTop(3, 0, 1);
    Face t1;  // end triangle, half 1 (plane x = 0)
    t1.verts = {apex, left, base};
    Face t2;  // end triangle, half 2 (same plane, same facing)
    t2.verts = {apex, base, right};
    Face wall;  // inside wall (plane y = 0) through the same vertical line
    wall.verts = {base, back, backTop, apex};
    d.addFace(t1);
    d.addFace(t2);
    d.addFace(wall);
    CHECK(Vec3::dotProduct(d.faces()[0].normal(), d.faces()[1].normal()) > 0.9999f);
    int line = -1;
    for (size_t i = 0; i < d.edges().size(); ++i) {
        const Edge& e = d.edges()[i];
        if (((e.a - apex).length() < 1e-4f && (e.b - base).length() < 1e-4f) || ((e.b - apex).length() < 1e-4f && (e.a - base).length() < 1e-4f))
            line = int(i);
    }
    CHECK(line >= 0);
    d.selectEdge(line, false);
    d.eraseSelected();
    CHECK(d.faces().size() == 2);  // both triangle halves kept, the wall gone
    for (const Face& f : d.faces()) CHECK(f.verts.size() == 3);
    for (const Edge& e : d.edges())
        CHECK(!(((e.a - apex).length() < 1e-4f && (e.b - base).length() < 1e-4f) || ((e.b - apex).length() < 1e-4f && (e.a - base).length() < 1e-4f)));
}

// command_log4 (2026-12-08): the two halves of a wedge's end triangle lie in one plane but were wound opposite ways
// (faces made from lines get any orientation when they stand upright). Deleting the line between them must keep
// the whole triangle as surface, facing one way.
static void testDeleteSeamOppositeWinding() {
    Document d;
    const Vec3 apex(0, 0, 1), base(0, 0, 0), left(0, -1, 0), right(0, 1, 0);
    Face t1;
    t1.verts = {apex, left, base};
    Face t2;
    t2.verts = {apex, right, base};  // same plane, opposite facing
    d.addFace(t1);
    d.addFace(t2);
    CHECK(Vec3::dotProduct(d.faces()[0].normal(), d.faces()[1].normal()) < -0.9999f);
    int line = -1;
    for (size_t i = 0; i < d.edges().size(); ++i) {
        const Edge& e = d.edges()[i];
        if (((e.a - apex).length() < 1e-4f && (e.b - base).length() < 1e-4f) || ((e.b - apex).length() < 1e-4f && (e.a - base).length() < 1e-4f))
            line = int(i);
    }
    CHECK(line >= 0);
    d.selectEdge(line, false);
    d.eraseSelected();
    // The plane is made again from the lines left: one triangle, all of it surface.
    float area = 0.f;
    for (const Face& f : d.faces()) {
        Vec3 sum;
        for (size_t k = 0; k < f.verts.size(); ++k) sum += Vec3::crossProduct(f.verts[k], f.verts[(k + 1) % f.verts.size()]);
        area += 0.5f * sum.length();
    }
    CHECK(std::fabs(area - 1.f) < 1e-4f);
    for (const Face& f : d.faces()) CHECK(Vec3::dotProduct(f.normal(), d.faces()[0].normal()) > 0.9999f);  // one surface
    CHECK(d.softSurfaceFaces(0).size() == d.faces().size());
}

// Faces made from lines point out of the solid they close (command_log3/4 follow-up): a wedge drawn as a ground
// rectangle (made facing up, i.e. into the solid) plus lines for the two end triangles and the ridge. Every face,
// the ground one included, must end up pointing away from the wedge's middle; an open surface keeps its facing.
static void testFacesFromLinesPointOutward() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2));  // facing up
    CHECK(d.faces()[0].normal().z() > 0.99f);
    const Vec3 a(0, 0, 0), b(4, 0, 0), c(4, 2, 0), e(0, 2, 0), top0(0, 1, 1), top1(4, 1, 1);
    auto line = [&](const Vec3& p, const Vec3& q) {
        d.addEdge(p, q);
        autoFacesForEdge(d, p, q);
    };
    line(a, top0);
    line(top0, e);   // closes the left end triangle
    line(b, top1);
    line(top1, c);   // closes the right end triangle
    line(top0, top1);  // ridge: closes both slopes and the solid
    CHECK(d.faces().size() == 5);
    const Vec3 mid(2, 1, 0.4f);
    for (const Face& f : d.faces()) {
        Vec3 fc(0, 0, 0);
        for (const Vec3& v : f.verts) fc += v;
        fc = fc * (1.f / float(f.verts.size()));
        CHECK(Vec3::dotProduct(f.normal(), fc - mid) > 0.f);  // outward
    }
    // An open L of two upright faces drawn from lines: they agree with each other along their common edge.
    Document o;
    const Vec3 p0(0, 0, 0), p1(2, 0, 0), p2(2, 2, 0), q0(0, 0, 1), q1(2, 0, 1), q2(2, 2, 1);
    auto oline = [&](const Vec3& p, const Vec3& q) {
        o.addEdge(p, q);
        autoFacesForEdge(o, p, q);
    };
    oline(p0, p1);
    oline(p1, q1);
    oline(q1, q0);
    oline(q0, p0);  // first wall
    oline(p1, p2);
    oline(p2, q2);
    oline(q2, q1);  // second wall, sharing the edge p1-q1
    CHECK(o.faces().size() == 2);
    auto runs = [&](const Face& f, const Vec3& from, const Vec3& to) {
        for (size_t k = 0; k < f.verts.size(); ++k)
            if ((f.verts[k] - from).length() < 1e-4f && (f.verts[(k + 1) % f.verts.size()] - to).length() < 1e-4f) return true;
        return false;
    };
    const bool firstUp = runs(o.faces()[0], p1, q1);
    CHECK(firstUp != runs(o.faces()[1], p1, q1));  // opposite directions along the shared edge = one consistent surface
}

// command_log5 (2026-12-08): one line closing two areas makes both faces (a ridge line closes both roof slopes; the
// old search over all paths ran out of steps and made only one), no face is made twice, and no big face is made over
// existing faces (an end wall and its gable).
static void testRidgeClosesBothSlopes() {
    Document d;
    auto line = [&](const Vec3& p, const Vec3& q) {
        d.addEdge(p, q);
        return autoFacesForEdge(d, p, q);
    };
    // A box 4 x 6 x 2 (pulled from a rectangle, so its faces point outward).
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 6));
    d.extrudeFace(0, 2.f);
    const size_t boxFaces = d.faces().size();
    // Gables: a post and two rafters at each end, then the ridge.
    const Vec3 f0(0, 0, 2), f1(4, 0, 2), fm(2, 0, 2), fa(2, 0, 3.5f), b0(0, 6, 2), b1(4, 6, 2), bm(2, 6, 2), ba(2, 6, 3.5f);
    line(fm, fa);
    line(f0, fa);
    line(fa, f1);
    line(bm, ba);
    line(b0, ba);
    line(ba, b1);
    const size_t before = d.faces().size();
    CHECK(before == boxFaces + 4);  // the four gable halves, no big face over the end walls
    CHECK(line(fa, ba) == 2);       // the ridge closes both slopes at once
    CHECK(d.faces().size() == before + 2);
    // No duplicates, and every face of the roof points outward (away from the house's middle).
    for (size_t i = 0; i < d.faces().size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            std::vector<Vec3> a = d.faces()[i].verts, b = d.faces()[j].verts;
            if (a.size() != b.size()) continue;
            bool same = true;
            for (const Vec3& p : a) {
                bool found = false;
                for (const Vec3& q : b) found = found || (p - q).length() < 1e-4f;
                same = same && found;
            }
            CHECK(!same);
        }
    const Vec3 mid(2, 3, 1.5f);
    for (size_t i = boxFaces; i < d.faces().size(); ++i) {
        const Face& f = d.faces()[i];
        Vec3 c(0, 0, 0);
        for (const Vec3& v : f.verts) c += v;
        c = c * (1.f / float(f.verts.size()));
        CHECK(Vec3::dotProduct(f.normal(), c - mid) > 0.f);
    }
}

// command_log7 (2026-12-08): a box pulled up from a rectangle drawn inside a ground rectangle stands in a hole of the
// ground. Pushing one of its walls out past the ground's edge must stretch only the box: the ground pieces around it
// (which share the box's bottom corners) are not dragged along (no folded or overhanging face), and the strip of
// ground the box now covers is cut away. Pulling the wall back
// in still lets the ground follow (the hole shrinks with the box).
static void testPushWallPastGround() {
    auto build = [](Document& d) {
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 10, 6));  // ground
        Face inner = makeRectangle(DrawPlane::horizontal(0), Vec3(4, 2, 0), 4, 2);  // x 4..8, y 2..4
        CHECK(embedFace(d, inner));
        int idx = -1;
        for (size_t i = 0; i < d.faces().size(); ++i) {
            Vec3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
            for (const Vec3& v : d.faces()[i].verts) {
                lo = Vec3(std::min(lo.x(), v.x()), std::min(lo.y(), v.y()), 0);
                hi = Vec3(std::max(hi.x(), v.x()), std::max(hi.y(), v.y()), 0);
            }
            if (near(lo.x(), 4) && near(hi.x(), 8) && near(lo.y(), 2) && near(hi.y(), 4)) idx = int(i);
        }
        CHECK(idx >= 0);
        d.extrudeFaces(d.softSurfaceFaces(idx), 2.f);  // the box
    };
    auto wallAt = [](const Document& d, float x) {
        for (size_t i = 0; i < d.faces().size(); ++i) {
            const Face& f = d.faces()[i];
            bool all = true;
            for (const Vec3& v : f.verts) all = all && near(v.x(), x);
            if (all && f.normal().x() > 0.99f) return int(i);
        }
        return -1;
    };
    auto groundFaces = [](const Document& d) {
        std::vector<std::vector<Vec3>> out;
        for (const Face& f : d.faces()) {
            bool flat = true;  // the ground faces up (the box's own bottom, if it has one, faces down)
            for (const Vec3& v : f.verts) flat = flat && std::fabs(v.z()) < 1e-4f;
            if (flat && f.normal().z() > 0.99f) out.push_back(f.verts);
        }
        return out;
    };
    Document d;
    build(d);
    const auto ground = groundFaces(d);
    const int wall = wallAt(d, 8.f);
    CHECK(wall >= 0);
    d.extrudeFace(wall, 4.f);  // out to x = 12, past the ground's edge at x = 10
    CHECK(wallAt(d, 12.f) >= 0);
    const auto after = groundFaces(d);
    for (const auto& g : after)
        for (const Vec3& v : g) CHECK(v.x() <= 10.f + 1e-4f);  // nothing on the ground reaches past its edge
    // The strip of ground the box now covers (x 8..10, y 2..4) is cut away: nothing stays hidden under the box.
    auto area = [](const std::vector<std::vector<Vec3>>& faces) {
        double sum = 0.0;
        for (const auto& f : faces) {
            Vec3 c;
            for (size_t k = 0; k < f.size(); ++k) c += Vec3::crossProduct(f[k], f[(k + 1) % f.size()]);
            sum += 0.5 * double(c.length());
        }
        return sum;
    };
    CHECK(std::fabs(area(ground) - 52.0) < 1e-3);  // 10 x 6 minus the box's footprint
    CHECK(std::fabs(area(after) - 48.0) < 1e-3);
    for (const Edge& e : d.edges())  // no line left where the wall stood (x = 8), between y 2 and 4 at the ground
        CHECK(!(near(e.a.x(), 8.f) && near(e.b.x(), 8.f) && near(e.a.z(), 0.f) && near(e.b.z(), 0.f)));
    // The box itself is a closed box again (top and side walls follow).
    int tall = 0;
    for (const Face& f : d.faces()) {
        float zmax = 0.f;
        for (const Vec3& v : f.verts) zmax = std::max(zmax, v.z());
        tall += zmax > 1.f;
    }
    CHECK(tall == 5);

    // Pulling the wall back in (x 8 -> 7): the ground around the box follows, so the hole stays the box's footprint.
    Document e;
    build(e);
    const int w2 = wallAt(e, 8.f);
    e.extrudeFace(w2, -1.f);
    CHECK(wallAt(e, 7.f) >= 0);
    bool groundAt7 = false;
    for (const auto& g : groundFaces(e))
        for (const Vec3& v : g) groundAt7 = groundAt7 || (near(v.x(), 7.f) && near(v.y(), 3.f, 1.01f));
    CHECK(groundAt7);
}

// command_log8 (2026-12-08): pushing a face of a box in until it reaches the opposite side (or past it) uses the box
// up: it disappears, lines and all. A box standing in a hole of the ground leaves the ground whole again. A shorter
// push still just makes the box thinner.
// ---- Push/Pull as IngeTrazo builds it (core/PushPull.h): naive sweep, then every touched plane rebuilt from its lines.

namespace {
int faceOn(const Document& d, const Vec3& normal, float coord, const Vec3& inside) {
    for (size_t i = 0; i < d.faces().size(); ++i) {
        const Face& f = d.faces()[i];
        if (Vec3::dotProduct(f.normal(), normal) < 0.99f) continue;
        bool all = true;
        for (const Vec3& v : f.verts) all = all && std::fabs(Vec3::dotProduct(v, normal) - coord) < 1e-4f;
        if (!all) continue;
        bool in = true;
        for (size_t k = 0; k < f.verts.size() && in; ++k)
            in = Vec3::dotProduct(Vec3::crossProduct(f.verts[(k + 1) % f.verts.size()] - f.verts[k], inside - f.verts[k]), f.normal()) > -1e-5f;
        if (in) return int(i);
    }
    return -1;
}
double areaOfFace(const Face& f) {
    Vec3 c;
    for (size_t k = 0; k < f.verts.size(); ++k) c += Vec3::crossProduct(f.verts[k], f.verts[(k + 1) % f.verts.size()]);
    return 0.5 * double(c.length());
}
// Faces of one group in one plane facing one way must never overlap.
int overlappingPairs(const Document& d) {
    int bad = 0;
    for (size_t i = 0; i < d.faces().size(); ++i)
        for (size_t j = i + 1; j < d.faces().size(); ++j) {
            const Face& a = d.faces()[i];
            const Face& b = d.faces()[j];
            if (a.group != b.group || std::fabs(std::fabs(Vec3::dotProduct(a.normal(), b.normal())) - 1.f) > 1e-4f) continue;
            if (std::fabs(Vec3::dotProduct(b.verts[0] - a.verts[0], a.normal())) > 1e-3f) continue;
            // the centre of b inside a?
            Vec3 c;
            for (const Vec3& v : b.verts) c += v;
            c /= float(b.verts.size());
            bool in = true;
            for (size_t k = 0; k < a.verts.size() && in; ++k)
                in = Vec3::dotProduct(Vec3::crossProduct(a.verts[(k + 1) % a.verts.size()] - a.verts[k], c - a.verts[k]), a.normal()) > 1e-5f;
            if (in) ++bad;
        }
    return bad;
}
Document groundWithBox() {  // a 10 x 10 ground with a 4 x 4 box pulled 2 up out of it (no bottom of its own)
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 10, 10));
    CHECK(embedFace(d, makeRectangle(DrawPlane::horizontal(0), Vec3(3, 3, 0), 4, 4)));
    const int r = faceOn(d, Vec3(0, 0, 1), 0.f, Vec3(5, 5, 0));
    CHECK(r >= 0);
    CHECK(pushPull(d, d.softSurfaceFaces(r), 2.f));
    return d;
}
double groundUp(const Document& d) {
    double sum = 0;
    for (const Face& f : d.faces()) {
        bool flat = true;
        for (const Vec3& v : f.verts) flat = flat && std::fabs(v.z()) < 1e-4f;
        if (flat && f.normal().z() > 0.99f) sum += areaOfFace(f);
    }
    return sum;
}
}  // namespace

static void testPushPullPlaneRebuild() {
    // A side of the box pulled out and pushed back: the same box, the ground cut and filled in again, nothing doubled.
    {
        Document d = groundWithBox();
        CHECK(std::fabs(groundUp(d) - 84.0) < 1e-3);
        CHECK(pushPull(d, {faceOn(d, Vec3(1, 0, 0), 7.f, Vec3(7, 5, 1))}, 2.f));
        CHECK(std::fabs(groundUp(d) - 76.0) < 1e-3);  // the strip under the wider box is cut away
        CHECK(overlappingPairs(d) == 0);
        CHECK(pushPull(d, {faceOn(d, Vec3(1, 0, 0), 9.f, Vec3(9, 5, 1))}, -2.f));
        CHECK(std::fabs(groundUp(d) - 84.0) < 1e-3);  // ... and comes back
        CHECK(overlappingPairs(d) == 0);
        CHECK(faceOn(d, Vec3(1, 0, 0), 7.f, Vec3(7, 5, 1)) >= 0);
    }
    // Pulled out, then a second side pulled out too: no face doubled anywhere (both used to leave overlaps).
    {
        Document d = groundWithBox();
        CHECK(pushPull(d, {faceOn(d, Vec3(1, 0, 0), 7.f, Vec3(7, 5, 1))}, 2.f));
        CHECK(pushPull(d, {faceOn(d, Vec3(0, -1, 0), -3.f, Vec3(5, 3, 1))}, 1.f));
        CHECK(overlappingPairs(d) == 0);
        CHECK(std::fabs(groundUp(d) - (100.0 - 6.0 * 5.0)) < 1e-3);
    }
    // A side pushed in all the way to the opposite side: the box is gone and the ground whole, one face.
    {
        Document d = groundWithBox();
        float applied = 0.f;
        CHECK(pushPull(d, {faceOn(d, Vec3(1, 0, 0), 7.f, Vec3(7, 5, 1))}, -9.f, &applied));
        CHECK(std::fabs(applied + 4.f) < 1e-4f);  // limited to the far side
        CHECK(d.faces().size() == 1 && std::fabs(groundUp(d) - 100.0) < 1e-3);
        CHECK(d.edges().size() == 4);
    }
    // A pit's floor pulled back up level: the ground is whole again; the pit's outline stays drawn on it (a cap that
    // lands flush keeps its outline, as IngeTrazo and SketchUp do).
    {
        Document d;
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 10, 10));
        CHECK(embedFace(d, makeRectangle(DrawPlane::horizontal(0), Vec3(3, 3, 0), 4, 4)));
        CHECK(pushPull(d, d.softSurfaceFaces(faceOn(d, Vec3(0, 0, 1), 0.f, Vec3(5, 5, 0))), -1.f));
        CHECK(pushPull(d, {faceOn(d, Vec3(0, 0, 1), -1.f, Vec3(5, 5, -1))}, 1.f));
        CHECK(std::fabs(groundUp(d) - 100.0) < 1e-3);
        for (const Face& f : d.faces()) CHECK(f.normal().z() > 0.99f);
    }
    // Two boxes side by side: the lower one pulled up level with the other joins it into one block, the common wall
    // cancelled (it used to stay inside).
    {
        Document d;
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 8, 4));
        CHECK(embedFace(d, makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 4)));
        CHECK(pushPull(d, {faceOn(d, Vec3(0, 0, 1), 0.f, Vec3(2, 2, 0))}, 2.f));
        CHECK(pushPull(d, {faceOn(d, Vec3(0, 0, 1), 0.f, Vec3(6, 2, 0))}, 2.f));
        for (const Face& f : d.faces()) {
            bool middle = true;
            for (const Vec3& v : f.verts) middle = middle && std::fabs(v.x() - 4.f) < 1e-4f;
            CHECK(!middle);  // no wall left at x = 4
        }
        CHECK(overlappingPairs(d) == 0);
    }
}

// IngeTrazo keeps every group in its own mesh, so nothing outside a group ever takes part in an operation on it.
static void testGroupsStaySeparate() {
    // A box made a group; a loose rectangle drawn on its top and pulled up makes a box of its own (with a bottom),
    // the group is untouched.
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 4));
    d.extrudeFace(0, 2.f);
    d.selectAll();
    CHECK(d.groupSelected());
    d.clearSelection();
    const std::vector<Face> groupFaces = d.faces();
    const int loose = d.addFace(makeRectangle(DrawPlane::horizontal(2.f), Vec3(1, 1, 2.f), 2, 2));
    CHECK(d.faces()[size_t(loose)].group == -1);
    CHECK(pushPull(d, {loose}, 1.f));
    int grouped = 0, mine = 0;
    for (const Face& f : d.faces()) (f.group >= 0 ? grouped : mine)++;
    CHECK(grouped == int(groupFaces.size()));
    CHECK(mine == 6);  // a closed box: the rectangle stays as its bottom
    // Deleting a loose line that lies exactly on a line of the group leaves the group's faces alone.
    Document e;
    e.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 4));
    e.extrudeFace(0, 2.f);
    e.selectAll();
    CHECK(e.groupSelected());
    e.clearSelection();
    const size_t faces = e.faces().size();
    CHECK(e.addEdge(Vec3(0, 0, 2), Vec3(4, 0, 2), OptPoint{}, -1));
    int line = -1;
    for (size_t i = 0; i < e.edges().size(); ++i)
        if (e.edges()[i].group == -1) line = int(i);
    CHECK(line >= 0);
    e.selectEdge(line, false);
    e.eraseSelected();
    CHECK(e.faces().size() == faces);
}

// Deleting one side of a hole's outline fills the hole in (IngeTrazo's eraser): the surface around it does not go.
static void testDeleteHoleSideFillsHole() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 10, 10));
    CHECK(embedFace(d, makeRectangle(DrawPlane::horizontal(0), Vec3(3, 3, 0), 4, 4)));
    const int inner = faceOn(d, Vec3(0, 0, 1), 0.f, Vec3(5, 5, 0));
    CHECK(inner >= 0);
    d.selectFace(inner, false);  // delete the inner face: a hole
    d.eraseSelected();
    CHECK(std::fabs(groundUp(d) - 84.0) < 1e-3);
    int side = -1;
    for (size_t i = 0; i < d.edges().size(); ++i) {
        const Edge& e = d.edges()[i];
        if (std::fabs(e.a.x() - 3.f) < 1e-4f && std::fabs(e.b.x() - 3.f) < 1e-4f) side = int(i);
    }
    CHECK(side >= 0);
    d.selectEdge(side, false);
    d.eraseSelected();
    CHECK(std::fabs(groundUp(d) - 100.0) < 1e-3);  // filled in, nothing of the ground lost
}

static void testPushThroughRemovesBox() {
    auto faceAt = [](const Document& d, const Vec3& normal, float coord) {
        for (size_t i = 0; i < d.faces().size(); ++i) {
            const Face& f = d.faces()[i];
            if (Vec3::dotProduct(f.normal(), normal) < 0.99f) continue;
            bool all = true;
            for (const Vec3& v : f.verts) all = all && near(Vec3::dotProduct(v, normal), coord);
            if (all) return int(i);
        }
        return -1;
    };
    // A free-standing box 4 x 2 x 2 (bottom face of its own).
    for (float push : {-4.f, -6.f}) {  // exactly through, and further
        Document d;
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2));
        d.extrudeFace(0, 2.f);
        CHECK(d.faces().size() == 6);
        const int wall = faceAt(d, Vec3(1, 0, 0), 4.f);
        CHECK(wall >= 0);
        d.extrudeFace(wall, push);
        CHECK(d.faces().empty() && d.edges().empty());
    }
    // A shorter push only makes it thinner.
    {
        Document d;
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 4, 2));
        d.extrudeFace(0, 2.f);
        d.extrudeFace(faceAt(d, Vec3(1, 0, 0), 4.f), -3.f);
        CHECK(d.faces().size() == 6 && faceAt(d, Vec3(1, 0, 0), 1.f) >= 0);
    }
    // A box standing in a hole of the ground (rectangle drawn inside the ground, pulled up).
    auto groundArea = [](const Document& d) {
        double sum = 0.0;
        for (const Face& f : d.faces()) {
            bool flat = true;
            for (const Vec3& v : f.verts) flat = flat && std::fabs(v.z()) < 1e-4f;
            if (!flat || f.normal().z() < 0.99f) continue;
            Vec3 c;
            for (size_t k = 0; k < f.verts.size(); ++k) c += Vec3::crossProduct(f.verts[k], f.verts[(k + 1) % f.verts.size()]);
            sum += 0.5 * double(c.length());
        }
        return sum;
    };
    for (int how = 0; how < 2; ++how) {
        Document d;
        d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 10, 6));
        CHECK(embedFace(d, makeRectangle(DrawPlane::horizontal(0), Vec3(4, 2, 0), 4, 2)));
        const int inner = faceAt(d, Vec3(0, 0, 1), 0.f);
        int box = -1;
        for (size_t i = 0; i < d.faces().size(); ++i) {
            bool in = true;
            for (const Vec3& v : d.faces()[i].verts) in = in && v.x() > 3.9f && v.x() < 8.1f && v.y() > 1.9f && v.y() < 4.1f;
            if (in) box = int(i);
        }
        (void)inner;
        CHECK(box >= 0);
        d.extrudeFace(box, 2.f);  // pulled up out of the ground: the box has no bottom of its own
        CHECK(std::fabs(groundArea(d) - 52.0) < 1e-3);
        if (how == 0) d.extrudeFace(faceAt(d, Vec3(0, 0, 1), 2.f), -2.f);  // top pushed down to the ground
        else d.extrudeFace(faceAt(d, Vec3(1, 0, 0), 8.f), -4.f);           // side pushed through to the other side
        for (const Face& f : d.faces()) {
            float zmax = 0.f;
            for (const Vec3& v : f.verts) zmax = std::max(zmax, v.z());
            CHECK(zmax < 1e-4f);  // nothing of the box is left standing
        }
        CHECK(std::fabs(groundArea(d) - 60.0) < 1e-3);  // and the ground is whole again
        for (const Edge& e : d.edges()) CHECK(std::fabs(e.a.z()) < 1e-4f && std::fabs(e.b.z()) < 1e-4f);
    }
}

// Triple-click on an edge (selectEdge + selectConnected) takes the whole box: its surfaces as well as its lines.
static void testSelectConnectedFromEdge() {
    Document d;
    const Vec3 p[8] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 2}, {1, 0, 2}, {1, 1, 2}, {0, 1, 2}};
    const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    for (const auto& f : q) {
        Face face;
        for (int i : f) face.verts.push_back(p[i]);
        d.addFace(face);
    }
    d.addEdge(Vec3(5, 5, 0), Vec3(6, 5, 0));  // a separate line: not connected
    int vertical = -1;
    for (size_t i = 0; i < d.edges().size(); ++i)
        if (nearlyEqual(d.edges()[i].a, p[0]) && nearlyEqual(d.edges()[i].b, p[4])) vertical = int(i);
        else if (nearlyEqual(d.edges()[i].a, p[4]) && nearlyEqual(d.edges()[i].b, p[0])) vertical = int(i);
    CHECK(vertical >= 0);
    d.selectEdge(vertical, false);
    d.selectConnected();
    CHECK(d.selectedFaceCount() == 6 && d.selectedEdgeCount() == 12);
}

// Two loose solids touching (a sheet laid on a block, flush along one edge so they share that line): select
// connected takes both, solidAt / selectSolidOnly pick out just the one under the cursor.
static void testSolidAtTouchingSolids() {
    Document d;
    auto box = [&](const Vec3& lo, const Vec3& hi) {
        const Vec3 p[8] = {{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()}, {hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
                           {lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()}, {hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
        const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
        for (const auto& f : q) {
            Face face;
            for (int i : f) face.verts.push_back(p[i]);
            d.addFace(face);
        }
    };
    box(Vec3(0, 0, 0), Vec3(1, 1, 1));        // the block: faces 0..5
    box(Vec3(0, 0, 1), Vec3(1, 2, 1.1f));     // the sheet on it, sharing the block's top front edge: faces 6..11
    const std::vector<int> sheet = d.solidAt(7), block = d.solidAt(2);
    CHECK(sheet == std::vector<int>({6, 7, 8, 9, 10, 11}));
    CHECK(block == std::vector<int>({0, 1, 2, 3, 4, 5}));
    d.selectFace(7, false);
    d.selectConnected();
    CHECK(d.selectedFaceCount() == 12);
    CHECK(d.selectSolidOnly(7));
    CHECK(d.selectedFaceCount() == 6 && d.selectedEdgeCount() == 12);
    for (const Face& f : d.faces())
        if (f.selected)
            for (const Vec3& v : f.verts) CHECK(v.z() >= 1.f - 1e-5f);
    // An open surface is no solid.
    Document open;
    Face lone;
    lone.verts = {Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(1, 1, 0)};
    open.addFace(lone);
    CHECK(open.solidAt(0).empty());
}

// A loose stud against a grouped wall, sharing a line with it: triple-click (select connected, then just the solid)
// takes the stud alone, without the wall's lines, so Make Group does not swallow the wall.
static void testSolidNextToGroup() {
    Document d;
    auto box = [&](const Vec3& lo, const Vec3& hi) {
        const Vec3 p[8] = {{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()}, {hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
                           {lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()}, {hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
        const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
        for (const auto& f : q) {
            Face face;
            for (int i : f) face.verts.push_back(p[i]);
            d.addFace(face);
        }
    };
    box(Vec3(0, 0, 0), Vec3(4, 0.1f, 2));  // the wall
    for (int i = 0; i < 6; ++i) d.selectFace(i, true);
    CHECK(d.groupSelected());
    d.clearSelection();
    CHECK(d.existingGroups().size() == 1);
    const int wall = d.existingGroups()[0];
    box(Vec3(0, 0.1f, 0), Vec3(0.1f, 0.3f, 2));  // the stud behind it, flush with its left end: they share lines
    int face = -1;
    for (size_t i = 0; i < d.faces().size(); ++i)
        if (d.faces()[i].group < 0 && d.faces()[i].normal().x() < -0.5f) face = int(i);  // the stud's left side
    CHECK(face >= 0);
    d.selectFace(face, false);
    d.selectConnected();
    d.selectSolidOnly(face);
    CHECK(d.selectedFaceCount() == 6 && d.selectedEdgeCount() == 12);
    CHECK(d.selectedGroups().empty());
    CHECK(d.groupSelected());
    CHECK(d.groupParent(wall) < 0);
    Vec3 lo, hi;
    CHECK(d.groupBounds(wall, lo, hi) && near(hi.x(), 4.f) && near(hi.y(), 0.1f));
    int stud = -1;
    for (int g : d.existingGroups())
        if (g != wall) stud = g;
    CHECK(stud >= 0 && d.groupBounds(stud, lo, hi) && near(lo.y(), 0.1f) && near(hi.x(), 0.1f));
}

static void testDimensions() {
    Document d;
    CHECK(d.addDimension(Vec3(1, 1, 0), Vec3(1, 1, 0), Vec3(0, 1, 0)) == -1);  // measures nothing
    // The part of the offset along the measured line is dropped.
    CHECK(d.addDimension(Vec3(0, 0, 0), Vec3(2, 0, 0), Vec3(0.3f, -0.5f, 0)) == 0);
    const Dimension& dm = d.dimensions()[0];
    CHECK(near(dm.length(), 2.f) && nearlyEqual(dm.offset, Vec3(0, -0.5f, 0)));
    CHECK(nearlyEqual(dm.textPoint(), Vec3(1, -0.5f, 0)));

    // Saved and read back.
    std::string err;
    Document back;
    CHECK(deserializeDocument(serializeDocument(d), back, err));
    CHECK(back.dimensions().size() == 1 && nearlyEqual(back.dimensions()[0].b, Vec3(2, 0, 0)) &&
          nearlyEqual(back.dimensions()[0].offset, Vec3(0, -0.5f, 0)));

    // Along one axis: only the x part of a slanted distance; the line runs along x from a's extension line.
    {
        Document ax;
        CHECK(ax.addDimension(Vec3(0, 0, 0), Vec3(0, 3, 1), Vec3(0, -1, 0), 0) == -1);  // no x part
        CHECK(ax.addDimension(Vec3(0, 0, 0), Vec3(3, 2, 1), Vec3(0.4f, -1, 0), 0) == 0);
        const Dimension& x = ax.dimensions()[0];
        CHECK(x.axis == 0 && near(x.length(), 3.f) && nearlyEqual(x.offset, Vec3(0, -1, 0)));
        CHECK(nearlyEqual(x.lineA(), Vec3(0, -1, 0)) && nearlyEqual(x.lineB(), Vec3(3, -1, 0)));
        CHECK(ax.addDimension(Vec3(3, 0, 0), Vec3(1, 0, 2), Vec3(1, 0, 0), 2) == 1);  // a height, measured downward
        CHECK(near(ax.dimensions()[1].length(), 2.f) && nearlyEqual(ax.dimensions()[1].lineB(), Vec3(4, 0, 2)));
        Document axBack;
        CHECK(deserializeDocument(serializeDocument(ax), axBack, err));
        CHECK(axBack.dimensions().size() == 2 && axBack.dimensions()[0].axis == 0 && axBack.dimensions()[1].axis == 2 &&
              nearlyEqual(axBack.dimensions()[0].lineB(), Vec3(3, -1, 0)));
        // Moved with the selection it stays an x dimension; turned a quarter about z it becomes a y dimension.
        ax.selectDimension(0, false);
        ax.translateSelected(Vec3(1, 1, 0));
        CHECK(ax.dimensions()[0].axis == 0 && near(ax.dimensions()[0].length(), 3.f));
        ax.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 90.f);
        CHECK(ax.dimensions()[0].axis == 1 && near(ax.dimensions()[0].length(), 3.f));
    }

    // An end point follows the geometry under it: moving one line drags the end it shares with the dimension.
    d.addEdge(Vec3(0, 0, 0), Vec3(2, 0, 0));
    d.addEdge(Vec3(2, 0, 0), Vec3(2, 1, 0));
    d.selectEdge(1, false);
    CHECK(!d.dimensions()[0].selected);
    d.translateSelected(Vec3(1, 0, 0));
    CHECK(nearlyEqual(d.dimensions()[0].a, Vec3(0, 0, 0)) && nearlyEqual(d.dimensions()[0].b, Vec3(3, 0, 0)));
    CHECK(near(d.dimensions()[0].offset.length(), 0.5f));
    d.clearSelection();

    // A selected dimension moves and turns whole, its offset with it.
    d.selectDimension(0, false);
    CHECK(d.hasSelection() && d.selectedDimensionCount() == 1);
    d.rotateSelected(Vec3(0, 0, 0), Vec3(0, 0, 1), 90.f);
    CHECK(nearlyEqual(d.dimensions()[0].b, Vec3(0, 3, 0)) && nearlyEqual(d.dimensions()[0].offset, Vec3(0.5f, 0, 0)));

    // Copy, then delete.
    d.duplicateSelected(Vec3(0, 0, 1));
    CHECK(d.dimensions().size() == 2 && !d.dimensions()[0].selected && d.dimensions()[1].selected);
    CHECK(nearlyEqual(d.dimensions()[1].a, Vec3(0, 0, 1)));
    CHECK(d.eraseSelected() == 1 && d.dimensions().size() == 1);

    // Picked by its line or its text.
    Ray r;
    r.o = Vec3(0.5f, 1.5f, 10);
    r.d = Vec3(0, 0, -1);
    CHECK(pickDimension(d, r, 0.001f) == 0);
    r.o = Vec3(3, 1.5f, 10);
    CHECK(pickDimension(d, r, 0.001f) == -1);

    // A selection box that touches the dimension line chooses it.
    d.clearSelection();
    auto top = [](const Vec3& p, float& x, float& y) {
        x = p.x();
        y = p.y();
        return true;
    };
    d.selectInRect(top, {0.4f, 1.4f, 0.6f, 1.6f}, /*crossing=*/true, false);
    CHECK(d.dimensions()[0].selected);
    d.clear();
    CHECK(d.dimensions().empty());
}

static void testFlip() {
    // A triangular prism off the origin: Flip Along red mirrors it inside the same box, and stays a closed solid
    // with its faces pointing out.
    Document d;
    Face tri;
    tri.verts = {Vec3(1, 0, 0), Vec3(3, 0, 0), Vec3(1, 1, 0)};
    if (tri.normal().z() > 0.f) std::reverse(tri.verts.begin(), tri.verts.end());  // bottom face points down
    d.addFace(tri);
    d.extrudeFace(0, 1.f);
    CHECK(d.faces().size() == 5);
    d.addDimension(Vec3(1, 0, 0), Vec3(3, 0, 0), Vec3(0, -0.5f, 0));
    d.selectAll();
    d.selectDimension(0, true);
    Vec3 lo0, hi0;
    CHECK(d.bounds(lo0, hi0));
    CHECK(!d.flipSelected(3));
    CHECK(d.flipSelected(0));
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi) && nearlyEqual(lo, lo0) && nearlyEqual(hi, hi0));
    bool corner = false, oldCorner = false;  // the right angle went from x = 1 to x = 3
    for (const Edge& e : d.edges()) {
        corner = corner || nearlyEqual(e.a, Vec3(3, 1, 0)) || nearlyEqual(e.b, Vec3(3, 1, 0));
        oldCorner = oldCorner || nearlyEqual(e.a, Vec3(1, 1, 0)) || nearlyEqual(e.b, Vec3(1, 1, 0));
    }
    CHECK(corner && !oldCorner);
    Vec3 mid(0, 0, 0);
    int n = 0;
    for (const Face& f : d.faces())
        for (const Vec3& v : f.verts) mid += v, ++n;
    mid = mid / float(n);
    for (const Face& f : d.faces()) {
        Vec3 c(0, 0, 0);
        for (const Vec3& v : f.verts) c += v;
        c = c / float(f.verts.size());
        CHECK(Vec3::dotProduct(f.normal(), c - mid) > 0.f);
    }
    // The dimension came along: it still measures the 2 m side, now from x = 3 to x = 1.
    CHECK(nearlyEqual(d.dimensions()[0].a, Vec3(3, 0, 0)) && nearlyEqual(d.dimensions()[0].b, Vec3(1, 0, 0)));
    CHECK(nearlyEqual(d.dimensions()[0].offset, Vec3(0, -0.5f, 0)));
    // Flip along blue: top and bottom swap, still in the same box.
    CHECK(d.flipSelected(2) && d.bounds(lo, hi) && nearlyEqual(lo, lo0) && nearlyEqual(hi, hi0));
    d.clearSelection();
    CHECK(!d.flipSelected(1));  // nothing selected
}

// Volume enclosed by the faces (divergence theorem over each face's triangle fan): positive when they point out.
static float signedVolume(const Document& d) {
    double v = 0;
    for (const Face& f : d.faces())
        for (size_t k = 1; k + 1 < f.verts.size(); ++k)
            v += double(Vec3::dotProduct(f.verts[0], Vec3::crossProduct(f.verts[k], f.verts[k + 1]))) / 6.0;
    return float(v);
}

static void testStairs() {
    // 2.7 m floor to floor with risers up to 7 3/4": 14 risers, 13 treads over a 3.25 m run.
    StairLayout l = stairLayout(3.25f, 2.7f, 0.1969f);
    CHECK(l.risers == 14 && l.treads() == 13 && near(l.riser, 2.7f / 14) && near(l.tread, 0.25f));
    CHECK(stairLayout(3.f, 0.19f, 0.2f).risers == 2);   // never fewer than 2 risers
    CHECK(stairLayout(3.f, 0.4f, 0.2f).risers == 2);    // exactly the maximum: no extra riser
    CHECK(stairLayout(0.f, 1.f, 0.2f).risers == 0 && stairLayout(1.f, 0.f, 0.2f).risers == 0);

    for (StairAlign align : {StairAlign::Left, StairAlign::Center, StairAlign::Right}) {
        Document d;
        StairSpec s;
        s.base = Vec3(1, 2, 0.5f);
        s.dir = Vec3(0, 1, 0);  // walking up along green
        s.run = 3.25f;
        s.rise = 2.7f;
        s.width = 1.f;
        s.maxRiser = 0.1969f;
        s.align = align;
        CHECK(buildStair(d, s, Color::rgb(1, 2, 3)));
        CHECK(d.faces().size() == size_t(2 + 13 * 4));
        // Closed and pointing out: its volume is that of the steps, sum of T * w * (i+1) R.
        const float T = 0.25f, R = 2.7f / 14;
        CHECK(std::fabs(signedVolume(d) - T * 1.f * R * 13 * 14 / 2) < 1e-3f);
        Vec3 lo, hi;
        CHECK(d.bounds(lo, hi));
        CHECK(near(lo.y(), 2.f) && near(hi.y(), 5.25f) && near(lo.z(), 0.5f) && near(hi.z(), 0.5f + 13 * R, 1e-3f));
        // Walking along +y, left is -x.
        const float x0 = align == StairAlign::Left ? 1.f : align == StairAlign::Center ? 0.5f : 0.f;
        CHECK(near(lo.x(), x0) && near(hi.x(), x0 + 1.f));
        // No line on the stepped sides between the steps: nothing vertical from the floor at a riser.
        for (const Edge& e : d.edges())
            CHECK(!(near(e.a.y(), e.b.y()) && near(e.a.y(), 2.25f) && std::fabs(e.a.z() - e.b.z()) > 1e-3f &&
                    std::min(e.a.z(), e.b.z()) < 0.5f + 1e-4f));
    }
    Document none;
    StairSpec bad;
    CHECK(!buildStair(none, bad, Color()) && none.faces().empty());  // no run, no rise
}

static void testStairLandings() {
    auto specFor = [](std::vector<Vec3> path) {
        StairSpec s;
        s.path = std::move(path);
        s.rise = 3.f;
        s.width = 1.f;
        s.maxRiser = 0.19f;
        s.align = StairAlign::Center;
        return s;
    };
    // L: 4 m along red, a corner, 3 m along green. 16 risers; 14 treads shared 8 + 6 by the runs 3.5 and 2.5.
    {
        const StairSpec s = specFor({Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(4, 3, 0)});
        const StairPlan p = planStair(s);
        CHECK(p.ok() && p.risers == 16 && p.flights.size() == 2 && p.landings.size() == 1);
        const float R = 3.f / 16;
        CHECK(near(p.riser, R) && p.flights[0].treads == 8 && p.flights[1].treads == 6);
        CHECK(near(p.flights[0].run, 3.5f) && near(p.flights[1].run, 2.5f));
        CHECK(nearlyEqual(p.flights[1].start, Vec3(4, 0.5f, 9 * R)) && nearlyEqual(p.flights[1].dir, Vec3(0, 1, 0)));
        CHECK(near(p.landings[0].top, 9 * R));
        Vec3 lo(1e9f, 1e9f, 0), hi(-1e9f, -1e9f, 0);
        for (const Vec3& c : p.landings[0].outline)
            lo = Vec3(std::min(lo.x(), c.x()), std::min(lo.y(), c.y()), 0), hi = Vec3(std::max(hi.x(), c.x()), std::max(hi.y(), c.y()), 0);
        CHECK(nearlyEqual(lo, Vec3(3.5f, -0.5f, 0)) && nearlyEqual(hi, Vec3(4.5f, 0.5f, 0)));
        // One group per flight and landing, each a closed solid pointing out.
        Document d;
        CHECK(buildStair(d, s, Color::rgb(1, 2, 3)));
        CHECK(d.existingGroups().size() == 3 && d.groupNames().size() == 3);
        const float T1 = 3.5f / 8, T2 = 2.5f / 6, H = 9 * R;
        const float v = T1 * R * 8 * 9 / 2 + T2 * (6 * H + R * 21) + 1.f * 1.f * H;
        CHECK(std::fabs(signedVolume(d) - v) < 1e-3f);
        Vec3 blo, bhi;
        CHECK(d.bounds(blo, bhi) && nearlyEqual(blo, Vec3(0, -0.5f, 0)) && near(bhi.x(), 4.5f) && near(bhi.y(), 3.f));
    }
    // U: out 4 m, a short leg across, back 4 m: the corners join into one half landing the width of both flights.
    {
        const StairSpec s = specFor({Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(4, 1.2f, 0), Vec3(0, 1.2f, 0)});
        const StairPlan p = planStair(s);
        CHECK(p.ok() && p.flights.size() == 2 && p.landings.size() == 1);
        CHECK(nearlyEqual(p.flights[1].dir, Vec3(-1, 0, 0)) && near(p.flights[1].run, 3.5f));
        CHECK(p.flights[0].treads == 7 && p.flights[1].treads == 7);  // equal runs, equal shares
        Vec3 lo(1e9f, 1e9f, 0), hi(-1e9f, -1e9f, 0);
        for (const Vec3& c : p.landings[0].outline)
            lo = Vec3(std::min(lo.x(), c.x()), std::min(lo.y(), c.y()), 0), hi = Vec3(std::max(hi.x(), c.x()), std::max(hi.y(), c.y()), 0);
        CHECK(nearlyEqual(lo, Vec3(3.5f, -0.5f, 0)) && nearlyEqual(hi, Vec3(4.5f, 1.7f, 0)));
        Document d;
        CHECK(buildStair(d, s, Color()) && d.existingGroups().size() == 3 && signedVolume(d) > 0.f);
    }
    // Straight on through a corner: a landing in the middle of a straight run.
    {
        const StairPlan p = planStair(specFor({Vec3(0, 0, 0), Vec3(3, 0, 0), Vec3(6, 0, 0)}));
        CHECK(p.ok() && p.flights.size() == 2 && p.landings.size() == 1 && near(p.flights[1].start.x(), 3.5f));
    }
    // The path on the stair's left side: the middle runs half a width to the right, corners mitered.
    {
        StairSpec s = specFor({Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(4, 3, 0)});
        s.align = StairAlign::Left;  // turning left, the path is on the inside of the turn
        const StairPlan p = planStair(s);
        CHECK(p.ok() && nearlyEqual(p.flights[0].start, Vec3(0, -0.5f, 0)) && near(p.flights[0].run, 4.f));
        CHECK(near(p.flights[1].start.x(), 4.5f) && near(p.flights[1].run, 3.f));
    }
    // Refused: a slanted turn, a turn straight back, a first leg the landing would cover.
    CHECK(!planStair(specFor({Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(6, 2, 0)})).ok());
    CHECK(!planStair(specFor({Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(1, 0, 0)})).ok());
    CHECK(!planStair(specFor({Vec3(0, 0, 0), Vec3(0.3f, 0, 0), Vec3(0.3f, 3, 0)})).ok());
    Document none;
    CHECK(!buildStair(none, specFor({Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(6, 2, 0)}), Color()) && none.faces().empty());
}

static void testStairDesign() {
    StairDesign d;  // 9' floor to floor, 36" wide, risers up to 7 3/4", 10 1/2" treads
    const float R = 2.7432f / 14, T = 0.2667f, w = 0.9144f;
    StairDesignInfo i = designStair(d);
    CHECK(i.ok() && i.plan.risers == 14 && near(i.plan.riser, R) && i.plan.flights.size() == 1);
    CHECK(i.plan.flights[0].treads == 13 && near(i.plan.flights[0].tread, T));
    // Placed by the first riser's left corner (walking up along +x): the stair is to the right of it (-y).
    CHECK(nearlyEqual(i.lo, Vec3(0, -w, 0)) && nearlyEqual(i.hi, Vec3(13 * T, 0, 13 * R)));

    d.shape = StairShape::L;  // half the risers (7) to the corner landing, then turning left
    i = designStair(d);
    CHECK(i.ok() && i.plan.flights.size() == 2 && i.plan.landings.size() == 1);
    CHECK(i.plan.flights[0].treads == 6 && i.plan.flights[1].treads == 6 && near(i.plan.landings[0].top, 7 * R));
    CHECK(near(i.plan.flights[1].tread, T) && nearlyEqual(i.plan.flights[1].dir, Vec3(0, 1, 0)));
    CHECK(nearlyEqual(i.lo, Vec3(0, -w, 0)) && near(i.hi.x(), 6 * T + w) && near(i.hi.y(), 6 * T));

    d.firstFlightRisers = 10;  // a landing near the top
    i = designStair(d);
    CHECK(i.ok() && i.plan.flights[0].treads == 9 && i.plan.flights[1].treads == 3 && near(i.plan.landings[0].top, 10 * R));
    d.firstFlightRisers = 13;  // leaves the second flight one riser: refused
    CHECK(!designStair(d).ok());
    d.firstFlightRisers = 0;

    d.shape = StairShape::U;  // turning right, a 0.6 m stairwell: one half landing across both flights and the gap
    d.turnLeft = false;
    d.gap = 0.6f;
    i = designStair(d);
    CHECK(i.ok() && i.plan.flights.size() == 2 && i.plan.landings.size() == 1);
    CHECK(nearlyEqual(i.plan.flights[1].dir, Vec3(-1, 0, 0)) && near(i.plan.flights[1].tread, T));
    const StairLanding& l = i.plan.landings[0];
    CHECK(near((l.outline[1] - l.outline[0]).length() * (l.outline[3] - l.outline[0]).length(), w * (2 * w + 0.6f)));
    CHECK(near(i.lo.y(), -2 * w - 0.6f) && near(i.hi.y(), 0.f) && near(i.lo.x(), 0.f));
    Document doc;
    CHECK(buildStair(doc, i.spec, Color()) && doc.existingGroups().size() == 3 && signedVolume(doc) > 0.f);

    d.tread = 0.f;
    CHECK(!designStair(d).ok());
}

int main() {
    testPushThroughSlopedBoard();
    testSolidNextToGroup();
    testSelectConnectedFromEdge();
    testSolidAtTouchingSolids();
    testStairs();
    testStairLandings();
    testStairDesign();
    testDimensions();
    testFlip();
    testPushThroughRemovesBox();
    testPushPullPlaneRebuild();
    testGroupsStaySeparate();
    testDeleteHoleSideFillsHole();
    testPushWallPastGround();
    testRidgeClosesBothSlopes();
    testFacesFromLinesPointOutward();
    testDeleteSeamOppositeWinding();
    testDeleteSeamWithInsideWall();
    testLayers();
    testInsertDocument();
    testDeleteSeamLine();
    testCopyKeepsSoftSurface();
    testPullAfterSeamDelete();
    testGuideSelect();
    testSelectConnected();
    testRectangleWinding();
    testCircle();
    testEdgeDedupe();
    testExtrude();
    testErase();
    testPicking();
    testHistory();
    testPaint();
    testArc();
    testSnapFeatures();
    testSelectMoveGroup();
    testNestedGroups();
    testUnits();
    testParseLength();
    testOffset();
    testScale();
    testFollowMe();
    testGuides();
    testSerialize();
    testPullSolid();
    testAutoFaces();
    testEraseSelected();
    testSplitFromEdgePoints();
    testCrossingLines();
    testSnapAnywhere();
    testSecondHoleStraddlesPieces();
    testDoorInWall();
    testStackedFaces();
    testEraseBoxSelected();
    testExpandSelection();
    testPlaneFromNormal();
    testPlaneOfFace();
    testSlotAcrossTop();
    testPushThroughExistingHole();
    testHoleNextToSlot();
    testHandDrawnNearBorder();
    testFillEnclosedArea();
    testCoplanarConnected();
    testOffsetChain();
    testSoftSurface();
    testMathAndCamera();
    testHide();
    testNoSeamLinesAfterPushes();
    testDuplicate();
    testMoveGuidePoints();
    testDeleteGuidePoints();
    testGuidePointSnap();
    testBoxSelect();
    testVolumeSelect();
    testRotate();
    testSelectionAxes();
    testPointOnEdge();
    std::puts("core tests passed");
    return 0;
}
