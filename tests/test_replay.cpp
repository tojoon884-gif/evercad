// Records a session into a View (no window, no GL), replays the resulting command log into a fresh View and
// checks that the two models are identical.
#include "app/Replay.h"
#include "core/Operations.h"
#include "core/Picking.h"
#include "core/Runs.h"
#include "core/Units.h"
#include "core/Serialize.h"
#include "io/EvcFormat.h"
#include "io/TextUtil.h"

#include <filesystem>
#include <fstream>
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

// File > Import Image, then SketchUp's way to scale it: Tape Measure across a known length on the picture, type the
// real length, Enter, answer yes. The picture (selected after the import) is scaled about the first point; the guide
// the measurement left is removed; the picture survives save / load; the command log (with "answer") replays it.
// A "no" changes nothing; with nothing selected the whole model is resized.
static bool fakeDecode(const std::vector<std::uint8_t>& bytes, int& w, int& h, std::vector<std::uint8_t>& rgba) {
    if (bytes.size() < 4 || bytes[0] != 'P') return false;
    w = 600;  // 1 px = 1 cm on import: 6 m x 3 m
    h = 300;
    rgba.assign(size_t(w) * size_t(h) * 4, 200);
    return true;
}

static const Face* imageFace(const Document& d) {
    for (const Face& f : d.faces())
        if (f.image) return &f;
    return nullptr;
}

static void testImportImageAndResize() {
    refimage::setDecoder(fakeDecode);
    const std::string file = (std::filesystem::temp_directory_path() / "evercad_test_plan.png").u8string();
    {
        std::ofstream out(textutil::pathFromUtf8(file), std::ios::binary);
        out << "PLAN-PICTURE";
    }
    std::vector<std::uint8_t> bytes;
    CHECK(textutil::readBytes(file, bytes));
    auto img = refimage::fromBytes(bytes, "plan.png");
    CHECK(img && img->width == 600 && img->height == 300);
    CHECK(!refimage::fromBytes({'X', 'Y', 'Z', 'W'}, "bad"));  // the decoder cannot read it

    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    CHECK(a.importImage(img, file));
    CHECK(a.toolId() == "tape");
    CHECK(a.document().faces().size() == 1 && a.document().edges().size() == 4);
    const Face* f = imageFace(a.document());
    CHECK(f && f->selected && f->group >= 0);
    CHECK(a.document().groupName(f->group) == "Image plan.png");
    Vec3 lo, hi;
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs(hi.x() - 6.f) < 1e-4f && std::fabs(hi.y() - 3.f) < 1e-4f);

    // Measure the bottom edge (6 m on the picture), then say it is really 12 m.
    click(a, projectToView(a, Vec3(0, 0, 0)).x(), projectToView(a, Vec3(0, 0, 0)).y());
    click(a, projectToView(a, Vec3(6, 0, 0)).x(), projectToView(a, Vec3(6, 0, 0)).y());
    CHECK(a.document().guidePoints().size() == 1);  // guide mode left a point
    CHECK(a.valueActive() && a.valueLabel() == "Length");
    type(a, "12m");
    CHECK(a.valueEnter());
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs(lo.x()) < 1e-4f && std::fabs(hi.x() - 12.f) < 1e-3f && std::fabs(hi.y() - 6.f) < 1e-3f);
    CHECK(a.document().guidePoints().empty() && a.document().guides().empty());  // the measuring guide is gone
    f = imageFace(a.document());
    CHECK(f && same(f->texO, Vec3(0, 0, 0)) && same(f->texU, Vec3(12, 0, 0)) && same(f->texV, Vec3(0, 6, 0)));

    // Saved and read back: the picture's bytes, size and frame come back.
    Document back;
    std::string err;
    CHECK(deserializeDocument(serializeDocument(a.document()), back, err));
    const Face* g = imageFace(back);
    CHECK(g && g->image->encoded == bytes && g->image->width == 600 && g->image->rgba.size() == 600u * 300u * 4u);
    CHECK(g && same(g->texU, Vec3(12, 0, 0)) && back.groupName(g->group) == "Image plan.png");

    // The log replays the import, the measurement and the yes.
    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    CHECK(r.ok);
    CHECK(sameDoc(a.document(), b.document()));
    CHECK(imageFace(b.document()) != nullptr);

    // Undo goes back to the picture as imported.
    a.undo();
    CHECK(a.document().bounds(lo, hi) && std::fabs(hi.x() - 6.f) < 1e-4f);

    // A "no": nothing changes, and the replay says no too.
    View c;
    c.setSize(900, 600, 1.f);
    c.setStandardView(Camera::StdView::Top);
    bool asked = false;
    c.onConfirm = [&](const std::string& q) {
        asked = q.find("Resize the selected objects?") != std::string::npos;
        return false;
    };
    CHECK(c.importImage(img, file));
    click(c, projectToView(c, Vec3(0, 0, 0)).x(), projectToView(c, Vec3(0, 0, 0)).y());
    click(c, projectToView(c, Vec3(6, 0, 0)).x(), projectToView(c, Vec3(6, 0, 0)).y());
    type(c, "12m");
    c.valueEnter();
    CHECK(asked);
    CHECK(c.document().bounds(lo, hi) && std::fabs(hi.x() - 6.f) < 1e-4f);
    View d;
    CHECK(replayCommands(d, c.commandLog().text()).ok);
    CHECK(d.document().bounds(lo, hi) && std::fabs(hi.x() - 6.f) < 1e-4f);

    // Nothing selected: the whole model, guides and all, is resized ("Resize the model?").
    c.onConfirm = [&](const std::string& q) { return q.find("Resize the model?") != std::string::npos; };
    c.selectNone();
    c.setTool("tape");
    click(c, projectToView(c, Vec3(0, 0, 0)).x(), projectToView(c, Vec3(0, 0, 0)).y());
    click(c, projectToView(c, Vec3(0, 3, 0)).x(), projectToView(c, Vec3(0, 3, 0)).y());
    type(c, "1.5m");
    CHECK(c.valueEnter());
    CHECK(c.document().bounds(lo, hi) && std::fabs(hi.x() - 3.f) < 1e-3f && std::fabs(hi.y() - 1.5f) < 1e-3f);
    CHECK(c.document().guidePoints().size() == 1);  // the guide point from the "no" measurement, scaled along
    CHECK(c.document().guidePoints().empty() || same(c.document().guidePoints()[0].p, Vec3(3, 0, 0)));

    refimage::setDecoder(nullptr);
    std::filesystem::remove(file);
}

// Tracing an imported plan: a point clicked on the picture is the exact point under the cursor, not rounded to the
// grid (0.5 m here; a whole foot in ft+in), and a line along an axis keeps its exact length, so walls can start and
// end on the plan's lines wherever the scaled picture puts them.
static void testTracePicture() {
    refimage::setDecoder(fakeDecode);
    auto img = refimage::fromBytes({'P', 'L', 'A', 'N'}, "plan.png");
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    CHECK(a.importImage(img, "plan.png"));
    a.selectNone();
    a.setTool("line");
    const Vec3 start(1.37f, 2.11f, 0.f), end(1.37f + 3.44f, 2.11f, 0.f);  // neither on the grid nor a round length
    click(a, projectToView(a, start).x(), projectToView(a, start).y());
    click(a, projectToView(a, end).x(), projectToView(a, end).y());
    a.cancelCurrent();
    bool found = false;
    for (const Edge& e : a.document().edges()) {
        if (e.group >= 0) continue;  // the picture's own outline
        const bool fwd = (e.a - start).length() < 0.02f && (e.b - end).length() < 0.02f;
        const bool back = (e.b - start).length() < 0.02f && (e.a - end).length() < 0.02f;
        found = found || fwd || back;
    }
    CHECK(found);

    // The same on a locked plan (the usual way to keep it from moving): the Line tool cannot pick a locked group, but
    // the points must still not jump to the grid.
    a.setTool("select");
    click(a, projectToView(a, Vec3(5.5f, 0.5f, 0)).x(), projectToView(a, Vec3(5.5f, 0.5f, 0)).y());
    a.lockSelection(true);
    a.selectNone();
    a.setTool("line");
    const Vec3 s2(0.73f, 1.29f, 0.f), e2(0.73f, 1.29f + 1.13f, 0.f);
    click(a, projectToView(a, s2).x(), projectToView(a, s2).y());
    click(a, projectToView(a, e2).x(), projectToView(a, e2).y());
    a.cancelCurrent();
    found = false;
    for (const Edge& e : a.document().edges()) {
        if (e.group >= 0) continue;
        found = found || ((e.a - s2).length() < 0.02f && (e.b - e2).length() < 0.02f) ||
                ((e.b - s2).length() < 0.02f && (e.a - e2).length() < 0.02f);
    }
    CHECK(found);
    refimage::setDecoder(nullptr);
}

// A line across one leg of an L-shaped surface (stored as two convex pieces with no line between them): the loop on
// the far side of the line takes in the other piece whole, and that piece must be replaced, not left under the new
// face (it stayed as a stray surface after Push/Pull). The faces cover the L exactly once afterwards.
static void testSplitSoftSurface() {
    for (int variant = 0; variant < 2; ++variant) {
        Document d;
        const Vec3 L[6] = {{0, 0, 0}, {3, 0, 0}, {3, 1, 0}, {1, 1, 0}, {1, 3, 0}, {0, 3, 0}};
        for (int i = 0; i < 6; ++i) {
            d.addEdge(L[i], L[(i + 1) % 6]);
            autoFacesForEdge(d, L[i], L[(i + 1) % 6]);
        }
        CHECK(d.faces().size() >= 2);  // the L is stored as convex pieces
        // across the long leg near its end (variant 0), or across the other leg (variant 1)
        const Vec3 a = variant == 0 ? Vec3(2.2f, 0, 0) : Vec3(0, 2.4f, 0);
        const Vec3 b = variant == 0 ? Vec3(2.2f, 1, 0) : Vec3(1, 2.4f, 0);
        d.addEdge(a, b);
        autoFacesForEdge(d, a, b);
        float area = 0.f;
        for (const Face& f : d.faces()) {
            Vec3 s(0, 0, 0);
            for (size_t i = 0; i < f.verts.size(); ++i) s += Vec3::crossProduct(f.verts[i], f.verts[(i + 1) % f.verts.size()]);
            area += 0.5f * std::fabs(s.z());
        }
        CHECK(std::fabs(area - 5.f) < 1e-3f);
        // and no point of the L lies under two faces
        int doubled = 0;
        for (float x = 0.05f; x < 3.f; x += 0.1f)
            for (float y = 0.05f; y < 3.f; y += 0.1f) {
                int n = 0;
                for (const Face& f : d.faces()) {
                    bool in = true;
                    for (size_t i = 0; i < f.verts.size() && in; ++i) {
                        const Vec3 e = f.verts[(i + 1) % f.verts.size()] - f.verts[i];
                        in = Vec3::dotProduct(Vec3::crossProduct(e, Vec3(x, y, 0) - f.verts[i]), f.normal()) > 0.f;
                    }
                    n += in;
                }
                doubled += n > 1;
            }
        CHECK(doubled == 0);
    }
}

// SketchUp's edge inferences on a box turned 30 degrees about blue (no world axis runs along or across it): a line
// started on a top edge snaps square to that edge across the top, both when the cursor ends near the far edge (the
// end lands exactly on the foot of the perpendicular) and in the middle of the face (the direction is square).
static void testPerpendicularToEdge() {
    const float c = std::cos(0.5235988f), s = std::sin(0.5235988f);
    auto W = [&](float x, float y, float z) { return Vec3(x * c - y * s, x * s + y * c, z); };  // box -> world
    View a;
    a.setSize(900, 600, 1.f);
    const Vec3 p[8] = {W(0, 0, 0), W(2, 0, 0), W(2, 1, 0), W(0, 1, 0), W(0, 0, .5f), W(2, 0, .5f), W(2, 1, .5f), W(0, 1, .5f)};
    const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    for (const auto& f : q) {
        Face face;
        for (int i : f) face.verts.push_back(p[i]);
        a.document().addFace(face);
    }
    a.setStandardView(Camera::StdView::Top);
    a.zoomExtents();
    const Vec3 along = (W(1, 0, 0) - W(0, 0, 0)).normalized();
    auto across = [&](float x0, float x1) {  // the drawn edge across the top between box x0 and x1, or null
        for (const Edge& e : a.document().edges()) {
            const float ax = Vec3::dotProduct(e.a, along), bx = Vec3::dotProduct(e.b, along);
            if (std::fabs(e.a.z() - .5f) < 1e-4f && std::fabs(e.b.z() - .5f) < 1e-4f && ax > x0 && ax < x1 && bx > x0 && bx < x1 &&
                (e.b - e.a).length() > 0.5f)
                return &e;
        }
        return static_cast<const Edge*>(nullptr);
    };
    auto px = [&](const Vec3& w) { return projectToView(a, w); };

    // 1. End on the far edge, a few pixels off the square point.
    a.setTool("line");
    click(a, px(W(0.6f, 0, .5f)).x(), px(W(0.6f, 0, .5f)).y());
    click(a, px(W(0.615f, 1, .5f)).x(), px(W(0.615f, 1, .5f)).y());
    a.cancelCurrent();
    const Edge* e = across(0.3f, 0.9f);
    CHECK(e != nullptr);
    if (e) {
        CHECK(std::fabs(Vec3::dotProduct((e->b - e->a).normalized(), along)) < 1e-3f);  // square to the long edges
        CHECK(std::fabs((e->b - e->a).length() - 1.f) < 1e-3f);                         // all the way across
    }

    // 2. End in the middle of the top, near the square direction: the direction is square (magenta inference).
    click(a, px(W(1.4f, 0, .5f)).x(), px(W(1.4f, 0, .5f)).y());
    click(a, px(W(1.415f, 0.6f, .5f)).x(), px(W(1.415f, 0.6f, .5f)).y());
    a.cancelCurrent();
    bool square = false;
    for (const Edge& g : a.document().edges()) {
        const Vec3 d = g.b - g.a;
        const float ax = Vec3::dotProduct(g.a, along);
        if (std::fabs(g.a.z() - .5f) < 1e-4f && std::fabs(g.b.z() - .5f) < 1e-4f && ax > 1.2f && ax < 1.6f && d.length() > 0.3f &&
            d.length() < 0.9f)
            square = square || std::fabs(Vec3::dotProduct(d.normalized(), along)) < 1e-3f;
    }
    CHECK(square);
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

// Move tool rotation grips: with a box selected, the Move tool shows grips on the top of its bounds; a click on one
// and a click a quarter turn further turns the box 90 degrees about the vertical line through its center. A typed
// angle turns it back. The command log replays it.
static void testMoveRotationGrips() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Iso);
    a.setTool("rectangle");
    clickAt(a, Vec3(0, 0, 0));
    clickAt(a, Vec3(2, 1, 0));
    CHECK(a.document().faces().size() == 1);
    a.setTool("pushpull");
    clickAt(a, Vec3(1, 0.5f, 0));
    enter(a, "1");
    Vec3 lo, hi;
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs(hi.x() - 2.f) < 1e-4f && std::fabs(hi.y() - 1.f) < 1e-4f && std::fabs(hi.z() - 1.f) < 1e-4f);
    const float zTop = hi.z();

    a.selectAll();
    a.setTool("move");
    const Vec3 c(1.f, 0.5f, zTop);
    const Vec3 grip = c + Vec3(0.8f, 0, 0);  // 80% of the half width (1 m) along +x on the top face
    moveTo(a, grip);
    clickAt(a, grip);  // starts the turn
    moveTo(a, c + Vec3(0, 0.6f, 0));
    clickAt(a, c + Vec3(0, 0.6f, 0));  // a quarter turn counter-clockwise
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs((hi.x() - lo.x()) - 1.f) < 1e-3f && std::fabs((hi.y() - lo.y()) - 2.f) < 1e-3f);  // turned
    CHECK(std::fabs((lo.x() + hi.x()) / 2 - 1.f) < 1e-3f && std::fabs((lo.y() + hi.y()) / 2 - 0.5f) < 1e-3f);  // same center
    CHECK(a.document().hasSelection());  // stays selected for the next turn

    // Typed: click a grip (the top face's grips now sit along the long side, y), type -90, Enter.
    const Vec3 grip2 = c + Vec3(0, 0.8f, 0);
    moveTo(a, grip2);
    clickAt(a, grip2);
    enter(a, "-90");
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs((hi.x() - lo.x()) - 2.f) < 1e-3f && std::fabs((hi.y() - lo.y()) - 1.f) < 1e-3f);  // back

    a.undo();
    CHECK(a.document().bounds(lo, hi));
    CHECK(std::fabs((hi.x() - lo.x()) - 1.f) < 1e-3f);
    a.redo();

    View b;
    const ReplayResult r = replayCommands(b, a.commandLog().text());
    CHECK(r.ok);
    CHECK(sameDoc(a.document(), b.document()));
}

// A grouped 6x6 post (5.5 x 5.5 in, 12 ft) tipped over by a grip on its side, as in a user's log.
static void testGripTurnsGroupedPost() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1400, 900, 1.f);
    a.setStandardView(Camera::StdView::Iso);
    const float w = 0.1397f, h = 3.6576f;
    a.setTool("rectangle");
    clickAt(a, Vec3(0, 0, 0));
    enter(a, "0.1397,0.1397");
    a.setTool("pushpull");
    clickAt(a, Vec3(w / 2, w / 2, 0));
    enter(a, "3.6576");
    a.zoomExtents();
    // Selected the way the user did: a triple-click on a vertical edge (the front-left corner), then Make Group.
    a.setTool("select");
    {
        const IPoint e = px(a, Vec3(0, 0, h * 0.6f));
        a.mouseMove(e, Modifiers(0));
        a.mouseDown(e, Modifiers(0));
        a.mouseUp(e, Modifiers(0));
        a.mouseDoubleClick(e, Modifiers(0));
        a.mouseUp(e, Modifiers(0));
        a.mouseTripleClick(e, Modifiers(0));
        a.mouseUp(e, Modifiers(0));
    }
    CHECK(a.document().selectedFaceCount() == 6);  // the surfaces too, not only the lines
    a.groupSelection();
    Vec3 lo, hi;
    CHECK(a.document().bounds(lo, hi) && std::fabs(hi.z() - h) < 1e-3f);
    a.setTool("move");
    // The front face (y = 0, facing -y) of the post; its grip above the middle, 80% of the way to the top.
    const Vec3 c(w / 2, 0, h / 2), grip = c + Vec3(0, 0, h / 2 * 0.8f);
    moveTo(a, grip);
    clickAt(a, grip);
    const Vec3 target = c + Vec3(h / 2 * 0.8f, 0, 0);  // a quarter turn about -y: the top goes toward +x
    moveTo(a, target);
    clickAt(a, target);
    CHECK(a.document().bounds(lo, hi));
    CHECK(hi.z() - lo.z() < 0.2f && hi.x() - lo.x() > 3.f);  // lying along x
    for (const Face& f : a.document().faces())  // every surface went along
        for (const Vec3& v : f.verts) CHECK(std::fabs(v.z() - h / 2) < 0.08f);
}

// File > New writes unit, size and camera after its "new" line (as MainWindow::newDocument does), so the part of a log
// from "new" on replays by itself, in a view of another size and with another camera, to the same model and camera.
static void testLogFromNewReplaysAlone() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1300, 820, 1.f);
    a.orbit(IPoint(600, 400), 140, -60);  // the camera has moved before New, and New keeps it
    a.wheel(IPoint(700, 300), 360.f);
    a.replaceDocument(Document());
    a.commandLog().add("new");
    a.commandLog().add(std::string("unit ") + currentUnitInfo().id);
    a.logViewState();
    a.setTool("rectangle");  // drawn with pixel clicks only, so the replay depends on size and camera
    click(a, 600, 420);
    click(a, 760, 500);
    a.setTool("pushpull");
    click(a, 680, 460);
    type(a, "1.5");
    a.valueEnter();
    CHECK(a.document().faces().size() >= 6);

    std::string text = a.commandLog().text();
    text = text.substr(text.find("\nnew\n") + 1);  // what a user copies from the "new" line on
    CHECK(text.rfind("new\nunit m\nsize 1300 820 1\ncamera ", 0) == 0);
    View b;
    b.setSize(900, 600, 1.f);
    b.setStandardView(Camera::StdView::Top);
    setCurrentUnit(Unit::FeetInches);
    const ReplayResult r = replayCommands(b, text);
    CHECK(r.ok);
    CHECK(sameDoc(a.document(), b.document()));
    CHECK((a.camera().eye() - b.camera().eye()).length() < 1e-3f);
    setCurrentUnit(Unit::Meters);
}

// Copy with the Move tool (a Shift tap), a typed distance with an inch mark (24" - the Shift typing " no longer turns
// copy mode off, see GLView), then more copies typed as 5x, and (copied again) as *3.
static void testMoveCopyAndRepeat() {
    setCurrentUnit(Unit::FeetInches);
    View a;
    a.setSize(1400, 900, 1.f);
    a.setStandardView(Camera::StdView::Iso);
    const float w = 0.1397f, h = 1.f;
    a.setTool("rectangle");
    clickAt(a, Vec3(0, 0, 0));
    enter(a, "5.5\",5.5\"");
    a.setTool("pushpull");
    clickAt(a, Vec3(w / 2, w / 2, 0));
    enter(a, "39.37\"");
    a.zoomExtents();
    CHECK(a.document().faces().size() == 6);
    a.selectAll();
    a.setTool("move");
    const Vec3 from(0, 0, h);  // a top corner, then along x
    moveTo(a, from);
    a.keyPress(Key::Shift);  // copy mode on
    clickAt(a, from);
    moveTo(a, from + Vec3(0.3f, 0, 0));
    enter(a, "24\"");
    CHECK(a.document().faces().size() == 12);  // the original stayed, a copy moved
    float maxX = 0;
    for (const Face& f : a.document().faces())
        for (const Vec3& v : f.verts) maxX = std::max(maxX, v.x());
    CHECK(std::fabs(maxX - (0.6096f + w)) < 1e-3f);
    enter(a, "5x");
    CHECK(a.document().faces().size() == 36);  // the original and 5 copies, 24" apart
    a.undo();
    CHECK(a.document().faces().size() == 12);
    a.undo();
    CHECK(a.document().faces().size() == 6);
    a.selectAll();  // copy again, then *3
    a.setTool("move");
    moveTo(a, from);
    a.keyPress(Key::Shift);
    clickAt(a, from);
    moveTo(a, from + Vec3(0.3f, 0, 0));
    enter(a, "24\"");
    enter(a, "*3");
    CHECK(a.document().faces().size() == 24);  // the original and 3 copies
    // The same with a group (as a piece of lumber usually is): every part of the copied group toggled it before.
    a.undo();
    a.undo();
    CHECK(a.document().faces().size() == 6);
    a.selectAll();
    a.groupSelection();
    a.setTool("move");
    moveTo(a, from);
    a.keyPress(Key::Shift);
    clickAt(a, from);
    moveTo(a, from + Vec3(0.3f, 0, 0));
    enter(a, "24\"");
    CHECK(a.document().faces().size() == 12);
    enter(a, "4x");
    CHECK(a.document().faces().size() == 30);  // the original and 4 copies
    setCurrentUnit(Unit::Meters);
}

// A closed box as six faces, every face selected (so it can be grouped at once).
static void addBoxSelected(Document& d, const Vec3& lo, const Vec3& hi) {
    const Vec3 p[8] = {{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()}, {hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
                       {lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()}, {hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
    const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    d.clearSelection();
    for (const auto& f : q) {
        Face face;
        for (int i : f) face.verts.push_back(p[i]);
        d.addFace(face);
    }
    d.selectAll();
}

// Drawing tools hovering a closed group's face say that what is drawn there stays outside the group, and that a
// double-click opens it; inside the open group (or over loose geometry) they don't (log8: a rectangle drawn on a
// closed rafter could not be pushed into an opening).
static void testClosedGroupHint() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1200, 800, 1.f);
    Str status;
    a.onStatus = [&status](const Str& s) { status = s; };
    Document d;
    addBoxSelected(d, Vec3(0, 0, 0), Vec3(2, 2, 1));
    d.groupSelected();
    d.clearSelection();
    Face loose;
    loose.verts = {Vec3(4, 0, 3), Vec3(6, 0, 3), Vec3(6, 2, 3), Vec3(4, 2, 3)};  // above the box: never behind it
    d.addFace(loose);
    a.replaceDocument(d);
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    const Vec3 onTop(1.3f, 0.7f, 1.f), onLoose(5.3f, 0.7f, 3.f);
    const auto hinted = [&status] { return status.find("closed group") != std::string::npos; };
    for (const char* tool : {"line", "rectangle", "arc"}) {
        a.setTool(tool);
        moveTo(a, onTop);
        CHECK(hinted());
        moveTo(a, onLoose);
        CHECK(!hinted());
    }
    a.setTool("select");  // open the group: drawing on it is now drawing in it
    const IPoint in = px(a, onTop);
    a.mouseDown(in, Modifiers(0));
    a.mouseUp(in, Modifiers(0));
    a.mouseDoubleClick(in, Modifiers(0));
    a.mouseUp(in, Modifiers(0));
    CHECK(a.document().context() >= 0);
    a.setTool("line");
    moveTo(a, onTop);
    CHECK(!hinted());
}

// The axis inference must not override an intersection under the cursor. Inside a rafter's group, a line from just
// above a corner, ended where the rafter's lower edge passes through a wall's face (an intersection snap), ends
// exactly there; it was put on the blue axis and rounded to the length step instead, a few millimeters off. The start
// is 3 mm out of the rafter's plane, so only the intersection snap (not the line-meets-edge one) finds the point.
static void testLineEndsOnIntersection() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1200, 800, 1.f);
    Document d;
    {
        Face side;  // the rafter's side, in the plane y = 0: lower edge z = x / 2
        side.verts = {Vec3(0, 0, 0), Vec3(4, 0, 2), Vec3(4, 0, 2.37f), Vec3(0, 0, 0.37f)};
        side.selected = true;
        d.addFace(side);
        d.selectAll();
        d.groupSelected();
        d.clearSelection();
        Face wall;  // the wall's face, in the plane x = 1.4: the lower edge passes through it at (1.4, 0, 0.7)
        wall.verts = {Vec3(1.4f, -0.5f, -0.6f), Vec3(1.4f, 0.5f, -0.6f), Vec3(1.4f, 0.5f, 0.9f), Vec3(1.4f, -0.5f, 0.9f)};
        wall.selected = true;
        d.addFace(wall);
        d.groupSelected();
        d.clearSelection();
    }
    a.replaceDocument(d);
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    a.setTool("select");  // open the rafter's group, as a double click does
    const IPoint in = px(a, Vec3(3.f, 0, 1.7f));
    a.mouseDown(in, Modifiers(0));
    a.mouseUp(in, Modifiers(0));
    a.mouseDoubleClick(in, Modifiers(0));
    a.mouseUp(in, Modifiers(0));
    CHECK(a.document().context() >= 0);
    const Vec3 top(1.4f, -0.003f, 1.07f), target(1.4f, 0, 0.7f);
    a.document().addEdge(top, top + Vec3(-0.5f, 0, 0));  // the start: the end of a loose line in the rafter's group
    a.setTool("line");
    clickAt(a, top);
    clickAt(a, target);
    a.cancelCurrent();
    bool found = false;
    for (const Edge& e : a.document().edges())
        found = found || (((e.a - top).length() < 1e-4f && (e.b - target).length() < 1e-4f) ||
                          ((e.b - top).length() < 1e-4f && (e.a - target).length() < 1e-4f));
    CHECK(found);
}

// A plumb line from a point on a sloped board's top edge snaps exactly where it meets the board's lower edge, even
// where another board's edge (nearer the eye, not touching the line) crosses the same pixel; with blue inferred and
// with Z locked. (A user could not end a plumb cut on a rafter where it meets the lower edge.)
static void testLineMeetsEdgeBehindOther() {
    setCurrentUnit(Unit::Meters);
    for (int variant = 0; variant < 2; ++variant) {
        View a;
        a.setSize(1200, 800, 1.f);
        Face side;  // the rafter's side, in the plane y = 0: lower edge z = x / 2, top edge 0.37 above it
        side.verts = {Vec3(0, 0, 0), Vec3(4, 0, 2), Vec3(4, 0, 2.37f), Vec3(0, 0, 0.37f)};
        a.document().addFace(side);
        a.setStandardView(Camera::StdView::Iso);
        a.zoomExtents();
        const Vec3 start(1.4f, 0, 1.07f), target(1.4f, 0, 0.7f);  // (not the lower edge's midpoint)
        // the other board's edge: through the target's pixel, 0.4 nearer the eye, across the view
        const IPoint tp = px(a, target);
        const Ray r = a.camera().ray(float(tp.x()), float(tp.y()), a.width(), a.height());
        const Vec3 q = target - r.d.normalized() * 0.4f;
        const Vec3 u = Vec3::crossProduct(r.d, Vec3(2, 0, 1)).normalized();  // square to the lower edge on screen
        a.setTool("line");
        clickAt(a, start);  // (before the other edge is there: it runs past the start on screen too)
        a.document().addEdge(q - u * 0.3f, q + u * 0.9f);  // (its midpoint elsewhere: a real point would win)
        if (variant == 1) a.keyPress(Key::Z);
        // a little off the point, on the other board's edge (so that edge is the one under the cursor), as a hand is
        const IPoint ep = px(a, q + u * 0.4f);
        const float ex = float(ep.x() - tp.x()), ey = float(ep.y() - tp.y()), el = std::sqrt(ex * ex + ey * ey);
        click(a, tp.x() + int(std::lround(4.f * ex / el)), tp.y() + int(std::lround(4.f * ey / el)));
        a.cancelCurrent();
        // a plumb line from the top edge (where the click landed, to the pixel) ending exactly on the lower edge
        bool found = false;
        for (const Edge& e : a.document().edges()) {
            const Vec3 lo = e.a.z() < e.b.z() ? e.a : e.b, hi = e.a.z() < e.b.z() ? e.b : e.a;
            found = found || (std::fabs(lo.x() - hi.x()) < 1e-4f && std::fabs(lo.y()) < 1e-4f && std::fabs(hi.y()) < 1e-4f &&
                              std::fabs(lo.x() - start.x()) < 0.02f && std::fabs(hi.z() - (hi.x() / 2 + 0.37f)) < 1e-4f &&
                              std::fabs(lo.z() - lo.x() / 2) < 1e-4f);
        }
        CHECK(found);
    }
}

// With an axis locked, the Move tool lines the grabbed point up with a point under the cursor (as in SketchUp): a
// copy of a board above another, locked to red, ends with its corner level with the lower board's midpoint, or with
// a point anywhere on its edge. (A user could not place a copied board at the middle of the one below.)
static void testMoveAxisLockReference() {
    setCurrentUnit(Unit::Meters);
    for (int variant = 0; variant < 2; ++variant) {
        View a;
        a.setSize(1400, 900, 1.f);
        Document d;
        addBoxSelected(d, Vec3(0, 0, 0), Vec3(3.66f, 0.1f, 0.1f));  // the lower board, 3.66 long: midpoint at 1.83
        d.clearSelection();
        {
            Document up;  // the upper board, above the lower one's left end
            addBoxSelected(up, Vec3(0, 0, 0.5f), Vec3(0.5f, 0.5f, 0.8f));  // big enough that its corner is clear of the grips
            for (Face f : up.faces()) {
                f.selected = true;
                d.addFace(f);
            }
        }
        a.replaceDocument(d);
        a.setStandardView(Camera::StdView::Iso);
        a.zoomExtents();
        a.setTool("move");
        const Vec3 grab(0, 0, 0.8f);  // a top corner
        moveTo(a, grab);
        if (variant == 0) a.keyPress(Key::Shift);  // copy (variant 0), plain move (variant 1)
        clickAt(a, grab);
        a.keyPress(Key::X);
        const float target = variant == 0 ? 1.83f : 1.37f;  // the midpoint of the top front edge, or a point on it
        clickAt(a, Vec3(target, 0, 0.1f));
        // faces of the upper board (z above 0.4) starting at the target: all but its far side (the midpoint exactly;
        // a point on the edge as near as the pixel the click lands on)
        const float tol = variant == 0 ? 1e-3f : 3e-3f;
        int moved = 0;
        for (const Face& f : a.document().faces()) {
            float lo = 1e9f, zlo = 1e9f;
            for (const Vec3& v : f.verts) {
                lo = std::min(lo, v.x());
                zlo = std::min(zlo, v.z());
            }
            if (zlo > 0.4f && std::fabs(lo - target) < tol) ++moved;
        }
        CHECK(moved == 5);
        CHECK(a.document().faces().size() == (variant == 0 ? 18u : 12u));
    }
}

// Move closes a gap well under a millimeter (a user snapped a board's corner to the one 0.6 mm below it and
// nothing moved: moves under 1 mm used to be dropped as "nothing to do").
static void testMoveClosesTinyGap() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1400, 900, 1.f);
    Document d;
    addBoxSelected(d, Vec3(0, 0, 0), Vec3(0.03f, 0.01f, 0.005f));  // the lower board (small, so 0.6 mm is ~20 px)
    d.clearSelection();
    {
        Document up;  // the upper board, 0.6 mm above the lower one, sharing its near left corner in plan
        addBoxSelected(up, Vec3(0, 0, 0.0056f), Vec3(0.01f, 0.01f, 0.0106f));
        for (Face f : up.faces()) {
            f.selected = true;
            d.addFace(f);
        }
    }
    a.replaceDocument(d);
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    CHECK(a.document().selectedFaceCount() == 6);
    a.setTool("move");
    clickAt(a, Vec3(0, 0, 0.0056f));  // the upper board's bottom corner
    clickAt(a, Vec3(0, 0, 0.005f));     // the lower board's top corner below it
    float maxZ = 0.f;  // the upper board's top: 10.6 mm before, 10 mm once it sits on the lower board
    for (const Face& f : a.document().faces())
        for (const Vec3& v : f.verts) maxZ = std::max(maxZ, v.z());
    CHECK(std::fabs(maxZ - 0.01f) < 2e-5f);
}

// A copy snaps to the corners of its own original (a user copied a stud and dragged the copy's corner to the
// original's opposite corner, to set it alongside; the original was skipped as "the selection", so no snap).
static void testCopySnapsToOriginal() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1400, 900, 1.f);
    Document d;
    const float w = 0.0889f, t = 0.0381f, h = 0.3f;
    addBoxSelected(d, Vec3(0, 0, 0), Vec3(w, t, h));
    a.replaceDocument(d);
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    a.setTool("move");
    moveTo(a, Vec3(0, 0, 0));
    a.keyPress(Key::Shift);  // copy
    clickAt(a, Vec3(0, 0, 0));
    const Vec3 target(w, t, 0);  // the original's diagonal corner (off every axis, so only a corner snap hits it)
    // The cursor 4 px from the corner along the original's bottom edge: only the corner snap gives the corner
    // itself (a point on the edge would leave the copy short).
    const IPoint p = px(a, target), q = px(a, Vec3(w, 0, 0));
    const float dx = float(q.x() - p.x()), dy = float(q.y() - p.y()), len = std::sqrt(dx * dx + dy * dy);
    const IPoint c(p.x() + int(std::lround(4.f * dx / len)), p.y() + int(std::lround(4.f * dy / len)));
    a.mouseMove(c, Modifiers(0));
    a.mouseDown(c, Modifiers(0));
    a.mouseUp(c, Modifiers(0));
    CHECK(a.document().faces().size() == 12);
    float maxX = 0.f;
    for (const Face& f : a.document().faces())
        for (const Vec3& v : f.verts) maxX = std::max(maxX, v.x());
    float maxY = 0.f;
    for (const Face& f : a.document().faces())
        for (const Vec3& v : f.verts) maxY = std::max(maxY, v.y());
    CHECK(std::fabs(maxX - 2 * w) < 1e-5f);
    CHECK(std::fabs(maxY - 2 * t) < 1e-5f);
}

// Wheel zoom with the cursor near a corner closes in on that corner: it stays where it is on screen and in front
// of the camera however far one zooms. A user zooming toward the corner of a stud butted (0.1 mm apart) against
// another flew past it: the other stud's face "hid" the corner, so the zoom went to a face point beside it.
static void testZoomStopsAtCorner() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1400, 900, 1.f);
    Document d;
    const float w = 0.0889f, t = 0.0381f, h = 0.5f;
    addBoxSelected(d, Vec3(0, 0, 0), Vec3(w, t, h));
    addBoxSelected(d, Vec3(0, t + 0.0001f, 0), Vec3(w, 2 * t + 0.0001f, h));  // the stud beside it, a hair apart
    d.clearSelection();
    a.replaceDocument(d);
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    const Vec3 corner(w, t, h);  // a top corner, where the two studs meet
    const IPoint c0 = px(a, corner);
    const IPoint cur(c0.x() + 4, c0.y() - 2);  // a few pixels off the corner, as a hand leaves it
    for (int i = 0; i < 40; ++i) a.wheel(cur, 120.f);
    float x = 0.f, y = 0.f;
    CHECK(a.camera().project(corner, a.width(), a.height(), x, y));  // still in front of the camera
    float x2 = 0.f, y2 = 0.f;  // the other stud's matching corner, a hair away, may be the one zoomed to
    CHECK(a.camera().project(Vec3(w, t + 0.0001f, h), a.width(), a.height(), x2, y2));
    const auto still = [&](float px_, float py_) { return std::fabs(px_ - float(c0.x())) < 1.5f && std::fabs(py_ - float(c0.y())) < 1.5f; };
    CHECK(still(x, y) || still(x2, y2));  // and where it was on screen
    CHECK(a.camera().distance() < 0.01f);  // the zoom did go in
}

// Inside an open group, Push/Pull still snaps to the lines of the model around it (a user pulled the end of a
// joist, opened for editing, to the far edge of the beam below it): outside geometry is faded but snappable.
static void testPushPullSnapsOutsideOpenGroup() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(1400, 900, 1.f);
    Document two;
    addBoxSelected(two, Vec3(0, 0, 0), Vec3(2, 0.2f, 0.1f));  // the lower lumber, along x, a group
    two.groupSelected();
    two.clearSelection();
    // the upper lumber resting across it, its end overhanging the lower one's near side (y = 0) by 0.15
    {
        Document up;
        addBoxSelected(up, Vec3(0.5f, -0.15f, 0.1f), Vec3(0.6f, 1.f, 0.2f));
        for (Face f : up.faces()) {
            f.selected = true;
            two.addFace(f);
        }
    }
    two.clearSelection();
    a.replaceDocument(two);
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    a.setTool("select");  // the upper one becomes a group too: triple-click its top, Make Group
    {
        const IPoint t = px(a, Vec3(0.55f, 0.6f, 0.2f));
        a.mouseMove(t, Modifiers(0));
        a.mouseDown(t, Modifiers(0));
        a.mouseUp(t, Modifiers(0));
        a.mouseDoubleClick(t, Modifiers(0));
        a.mouseUp(t, Modifiers(0));
        a.mouseTripleClick(t, Modifiers(0));
        a.mouseUp(t, Modifiers(0));
    }
    CHECK(a.document().selectedFaceCount() == 6);
    a.groupSelection();
    CHECK(a.editGroupAt(px(a, Vec3(0.55f, 0.6f, 0.2f))));  // open it, as a double-click does
    CHECK(a.document().context() >= 0);
    a.setTool("pushpull");
    clickAt(a, Vec3(0.55f, -0.15f, 0.15f));  // the overhanging end face (it faces -y, toward the camera)
    CHECK(a.toolBusy());
    const Vec3 edgePt(1.4f, 0.f, 0.1f);       // on the lower lumber's top near edge, outside the open group
    moveTo(a, edgePt);
    clickAt(a, edgePt);
    float minY = 10.f;
    for (const Face& f : a.document().faces())
        if (f.verts[0].z() > 0.1f + 1e-4f || f.verts[1].z() > 0.1f + 1e-4f)
            for (const Vec3& v : f.verts) minY = std::min(minY, v.y());
    CHECK(std::fabs(minY) < 1e-3f);  // flush with the lower lumber
}

// A tiny house drawn the SketchUp way, only with clicks, keys and typed values (the clicks land where the model
// points appear on screen): a 6 x 4 m rectangle pulled up 3 m; a gable drawn on the front wall (a helper line straight
// up, Z locking the blue axis, the two slopes to its top, the helper erased) and pulled back over the depth of the
// house; a door and two windows drawn on the front wall and pushed in, the typed depth following the drag direction.
// An axis key pressed without moving the mouse: the end goes where the pointer is along that axis, even when the
// point the pointer was snapped to is on a surface behind it (here the floor, below the start).
static void testAxisKeyFollowsPointer() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Iso);
    const Document& d = a.document();
    a.setTool("rectangle");
    clickAt(a, {-5, -5, 0});
    moveTo(a, {4, 4, 0});
    enter(a, "10,10");
    clickAt(a, {-1, -1, 0});
    moveTo(a, {0.5f, 0.5f, 0});
    enter(a, "2,2");
    a.setTool("pushpull");
    clickAt(a, {0, 0, 0});
    moveTo(a, {0, 0, 0.5f});
    enter(a, "1");
    a.setTool("line");
    clickAt(a, {0.3f, 0.3f, 1});
    moveTo(a, {0.3f, 0.3f, 3});  // straight above the start; behind the pointer is the floor
    a.keyPress(Key::Up);
    enter(a, "2");
    a.cancelCurrent();
    auto at = [](float v, float want) { return std::fabs(v - want) < 1e-3f; };
    bool up = false;
    for (const Edge& e : d.edges())
        up = up || (at(e.a.z(), 1) && at(e.b.z(), 3)) || (at(e.b.z(), 1) && at(e.a.z(), 3));
    if (!up)
        for (const Edge& e : d.edges())
            std::printf("edge (%g %g %g)-(%g %g %g)\n", e.a.x(), e.a.y(), e.a.z(), e.b.x(), e.b.y(), e.b.z());
    CHECK(up);
}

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


// ---- Pipe and duct runs (core/Runs.h, tools/RunTools.h)

// Every face flat and convex, and the solid closed and turned outwards: the volume from the faces (divergence
// theorem) is then positive and matches the cross-section times the centreline.
static bool solidFaces(const Document& d, int group = -2) {
    for (const Face& f : d.faces()) {
        if (group != -2 && d.rootGroup(f.group) != group) continue;
        const Vec3 n = f.normal();
        const size_t c = f.verts.size();
        if (c < 3) return false;
        for (const Vec3& v : f.verts)
            if (std::fabs(Vec3::dotProduct(v - f.verts[0], n)) > 2e-4f) return false;  // flat
        for (size_t i = 0; i < c; ++i) {  // convex, counter-clockwise about the normal
            const Vec3 e1 = f.verts[(i + 1) % c] - f.verts[i], e2 = f.verts[(i + 2) % c] - f.verts[(i + 1) % c];
            if (Vec3::dotProduct(Vec3::crossProduct(e1, e2), n) < -1e-7f) return false;
        }
    }
    return true;
}
static float volume(const Document& d, int group = -2) {
    double v = 0;
    for (const Face& f : d.faces()) {
        if (group != -2 && d.rootGroup(f.group) != group) continue;
        for (size_t i = 1; i + 1 < f.verts.size(); ++i)
            v += Vec3::dotProduct(f.verts[0], Vec3::crossProduct(f.verts[i], f.verts[i + 1])) / 6.0;
    }
    return float(v);
}
static bool near(float a, float b, float rel) { return std::fabs(a - b) <= rel * std::fabs(b); }

static void testRunGeometry() {
    const float kPi = 3.14159265f;
    RunProfile pipe;
    pipe.width = pipe.height = 0.1f;
    pipe.sides = 16;
    const float ring = 0.5f * 16 * 0.05f * 0.05f * std::sin(2 * kPi / 16);  // area of the 16-gon

    {  // straight pipe: 2 ends + 16 sides, only the end outlines as lines
        Document d;
        CHECK(buildRun(d, {{0, 0, 0}, {3, 0, 0}}, pipe, Color::rgb(184, 115, 51)));
        CHECK(d.faces().size() == 18 && d.edges().size() == 32);
        CHECK(solidFaces(d) && near(volume(d), ring * 3, 1e-3f));
        int centred = 0;
        for (const Face& f : d.faces()) centred += f.center.set && (same(f.center.p, {0, 0, 0}) || same(f.center.p, {3, 0, 0}));
        CHECK(centred == 2);  // the ends snap to the path's end points
    }
    {  // L-shaped pipe: an elbow of radius 1 x D; Pappus: volume = section x centreline
        Document d;
        CHECK(buildRun(d, {{0, 0, 0}, {2, 0, 0}, {2, 2, 0}}, pipe, Color()));
        CHECK(solidFaces(d));
        const float r = 0.1f, centre = 2 * (2 - r) + 0.5f * kPi * r;
        CHECK(near(volume(d), ring * centre, 0.01f));
        const std::vector<Vec3> path = roundedRunPath({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}}, pipe);
        CHECK(path.size() == 2 + 6 + 1 && same(path[1], {1.9f, 0, 0}) && same(path[path.size() - 2], {2, 0.1f, 0}));
    }
    {  // rectangular duct, level then up: the height (0.2) stays vertical on the level part, the width across
        RunProfile duct;
        duct.round = false;
        duct.width = 0.3f;
        duct.height = 0.2f;
        Document d;
        CHECK(buildRun(d, {{0, 0, 0}, {2, 0, 0}, {2, 0, 1.5f}}, duct, Color()));
        CHECK(solidFaces(d));
        Vec3 lo, hi;
        CHECK(d.bounds(lo, hi) && near(lo.y(), -0.15f, 1e-3f) && near(hi.y(), 0.15f, 1e-3f) && near(lo.z(), -0.1f, 1e-3f));
        // bend radius = 1 x the size in the bend's plane (the height, 0.2): centreline 1.8 + 1.3 + quarter circle
        CHECK(near(volume(d), 0.06f * (1.8f + 1.3f + 0.5f * kPi * 0.2f), 0.01f));
    }
    {  // flat oval duct 0.4 x 0.2, level then up: half circles of radius 0.1 at the sides, flats on top and bottom
        RunProfile oval;
        oval.round = false;
        oval.oval = true;
        oval.width = 0.4f;
        oval.height = 0.2f;
        oval.sides = 24;
        const std::vector<Vec3> ring = runSection({0, 0, 0}, {1, 0, 0}, oval);
        CHECK(ring.size() == 26);
        float area = 0;  // the section's area (it lies in the y-z plane)
        for (size_t i = 0; i < ring.size(); ++i) {
            const Vec3& p = ring[i];
            const Vec3& q = ring[(i + 1) % ring.size()];
            area += 0.5f * (p.y() * q.z() - q.y() * p.z());
        }
        const float circle = 12 * 0.01f * std::sin(kPi / 12);  // the two half circles: a 24-gon of radius 0.1
        CHECK(near(std::fabs(area), circle + 0.2f * 0.2f, 1e-4f));
        Document d;
        CHECK(buildRun(d, {{0, 0, 0}, {2, 0, 0}}, oval, Color()));
        CHECK(solidFaces(d) && near(volume(d), std::fabs(area) * 2, 1e-3f));
        Vec3 lo, hi;
        CHECK(d.bounds(lo, hi) && near(lo.y(), -0.2f, 1e-3f) && near(hi.y(), 0.2f, 1e-3f) && near(lo.z(), -0.1f, 1e-3f) &&
              near(hi.z(), 0.1f, 1e-3f));
        Document bent;
        CHECK(buildRun(bent, {{0, 0, 0}, {2, 0, 0}, {2, 0, 1.5f}, {2, 1.5f, 1.5f}}, oval, Color()) && solidFaces(bent));
        RunProfile tall = oval;  // taller than wide: the half circles at top and bottom
        tall.width = 0.2f;
        tall.height = 0.4f;
        Document t;
        CHECK(buildRun(t, {{0, 0, 0}, {2, 0, 0}}, tall, Color()) && solidFaces(t));
        CHECK(t.bounds(lo, hi) && near(hi.y(), 0.1f, 1e-3f) && near(hi.z(), 0.2f, 1e-3f));
    }
    {  // a duct that starts going up keeps the height vertical on the level part that follows
        RunProfile duct;
        duct.round = false;
        duct.width = 0.3f;
        duct.height = 0.2f;
        Document d;
        CHECK(buildRun(d, {{0, 0, 0}, {0, 0, 2}, {1, 0, 2}}, duct, Color()));
        CHECK(solidFaces(d));
        for (const Face& f : d.faces())
            if (f.center.set && same(f.center.p, {1, 0, 2})) {
                float z0 = 9, z1 = -9, y0 = 9, y1 = -9;
                for (const Vec3& v : f.verts) {
                    z0 = std::min(z0, v.z()), z1 = std::max(z1, v.z());
                    y0 = std::min(y0, v.y()), y1 = std::max(y1, v.y());
                }
                CHECK(near(z1 - z0, 0.2f, 1e-3f) && near(y1 - y0, 0.3f, 1e-3f));
            }
    }
    {  // a three-dimensional run (level, up, sideways, level again); the short 0.15 m piece gets smaller elbows
        Document d;
        CHECK(buildRun(d, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {1, 1, 1}, {1, 1.15f, 1}, {1.5f, 1.15f, 1}}, pipe, Color()));
        CHECK(solidFaces(d) && volume(d) > 0);
    }
    {  // a 5 cm S-jog in a 10 cm pipe: no room for elbows, so two sharp mitered corners; still a clean solid
        Document d;
        const std::vector<Vec3> jog{{0, 0, 0}, {1, 0, 0}, {1, 0.05f, 0}, {2, 0.05f, 0}};
        CHECK(roundedRunPath(jog, pipe).size() == 4);
        CHECK(buildRun(d, jog, pipe, Color()) && solidFaces(d) && near(volume(d), ring * 2.05f, 0.01f));
    }
    {  // a 5 cm U-bend in a 10 cm pipe would fold its inner side over itself: refused, nothing added
        Document d;
        CHECK(!buildRun(d, {{0, 0, 0}, {1, 0, 0}, {1, 0.05f, 0}, {0, 0.05f, 0}}, pipe, Color()));
        CHECK(d.faces().empty());
    }
    {  // refused: a U-turn, a single point, no size
        Document d;
        CHECK(!buildRun(d, {{0, 0, 0}, {1, 0, 0}, {0.5f, 0, 0}}, pipe, Color()));
        CHECK(!buildRun(d, {{1, 1, 1}, {1, 1, 1}}, pipe, Color()));
        RunProfile none = pipe;
        none.width = 0;
        CHECK(!buildRun(d, {{0, 0, 0}, {1, 0, 0}}, none, Color()));
        CHECK(d.faces().empty() && d.edges().empty());
    }
}

// The Pipe and Duct tools, driven by clicks and typed values: each run grows click by click as one group named after
// its size, on the Plumbing / HVAC layer; every click is one undo step; Esc ends the run and keeps it.
static void testPipeAndDuctTools() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Top);
    const Document& d = a.document();

    a.setTool("pipe");
    enter(a, "2in pvc");  // the size and material, before the first click
    clickAt(a, {0, 0, 0});
    moveTo(a, {2, 0.01f, 0});
    enter(a, "3");
    CHECK(d.faces().size() == 18);
    moveTo(a, {3, 1.5f, 0});
    enter(a, "2");  // the second segment: the run is rebuilt with an elbow
    moveTo(a, {4, 3, 0});  // the mouse off to the side: the axis key alone decides the direction
    a.keyPress(Key::Up);  // then straight up 1.5 m (blue lock)
    enter(a, "1.5");
    a.cancelCurrent();
    std::vector<int> groups = d.existingGroups();
    CHECK(groups.size() == 1);
    const int pipe = groups.empty() ? -1 : groups[0];
    CHECK(d.groupName(pipe).rfind("Pipe ", 0) == 0 && d.groupName(pipe).find("pvc") != std::string::npos);
    CHECK(d.groupNames().size() == 1);  // the run's earlier versions leave no names behind
    const Layer* plumbing = d.layer(d.groupLayer(pipe));
    CHECK(plumbing && plumbing->name == "Plumbing");
    CHECK(solidFaces(d, pipe));
    Vec3 lo, hi;
    // flat ends at (0,0,0) and (3,2,1.5); elsewhere the pipe reaches its radius (1 in) past the path
    CHECK(d.groupBounds(pipe, lo, hi) && same(lo, {0, -0.0254f, -0.0254f}) && same(hi, {3.0254f, 2.0254f, 1.5f}));
    for (const Face& f : d.faces()) CHECK(f.color.r == 236 && f.color.g == 236);  // PVC white

    a.undo();  // the vertical segment goes; the level L stays
    groups = d.existingGroups();
    CHECK(groups.size() == 1 && d.groupBounds(groups[0], lo, hi) && hi.z() < 0.1f);
    a.redo();

    // A rectangular duct starting at the pipe's top end is a separate run (and group) on the HVAC layer.
    a.setTool("duct");
    enter(a, "300mm,200mm");
    a.setStandardView(Camera::StdView::Top);
    clickAt(a, {5, 0, 0});
    moveTo(a, {5, 3, 0});
    enter(a, "3");
    moveTo(a, {7, 3, 0});
    enter(a, "2");
    a.valueEnter();  // Enter with nothing typed ends the run
    groups = d.existingGroups();
    CHECK(groups.size() == 2);
    const int duct = groups.size() == 2 ? groups[1] : -1;
    CHECK(d.groupName(duct).rfind("Duct ", 0) == 0);
    const Layer* hvac = d.layer(d.groupLayer(duct));
    CHECK(hvac && hvac->name == "HVAC");
    CHECK(solidFaces(d, duct));
    CHECK(d.groupBounds(duct, lo, hi) && near(lo.z(), -0.1f, 1e-3f) && near(hi.z(), 0.1f, 1e-3f) && near(hi.x(), 7, 1e-3f));

    // A round duct: one number, typed straight after Esc ended the last run (the size box is ready again)
    a.cancelCurrent();
    enter(a, "250mm");
    clickAt(a, {0, -3, 0});
    moveTo(a, {2, -3, 0});
    enter(a, "2");
    a.cancelCurrent();
    CHECK(d.existingGroups().size() == 3);
    CHECK(d.groupName(d.existingGroups().back()).rfind("Round duct ", 0) == 0);

    // A flat oval duct: "400x200mm oval" (the unit once, after the second number, counts for both)
    enter(a, "400x200mm oval");
    clickAt(a, {0, -6, 0});
    moveTo(a, {2, -6, 0});
    enter(a, "2");
    a.cancelCurrent();
    CHECK(d.existingGroups().size() == 4);
    const int ovalDuct = d.existingGroups().back();
    CHECK(d.groupName(ovalDuct) == "Oval duct 400 mm x 200 mm");
    CHECK(solidFaces(d, ovalDuct) && d.groupBounds(ovalDuct, lo, hi) && near(lo.y(), -6.2f, 1e-3f) &&
          near(hi.z(), 0.1f, 1e-3f) && near(hi.x(), 2, 1e-3f));

    // Typed duct sizes in a feet/inch model: bare numbers are inches, "x" between them, a shape word after.
    {
        setCurrentUnit(Unit::FeetInches);
        View s;
        s.setSize(1000, 700, 1.f);
        s.setTool("duct");
        struct Case {
            const char* text;
            const char* name;  // the run's name ("" = refused)
        };
        const Case cases[] = {
            {"10x8", "Duct 10\" x 8\""},          {"20 x 10", "Duct 20\" x 10\""},
            {"20X10", "Duct 20\" x 10\""},        {"12,8", "Duct 12\" x 8\""},
            {"8", "Round duct 8\""},              {"8 round", "Round duct 8\""},
            {"\xC3\xB8" "6", "Round duct 6\""},   {"16x8 oval", "Oval duct 16\" x 8\""},
            {"16x8 flat oval", "Oval duct 16\" x 8\""}, {"300x200mm", "Duct 11 13/16\" x 7 7/8\""},
            {"12 square", "Duct 12\" x 12\""},     {"10x8 round", ""},
            {"12 oval", ""},                       {"10x8x6", ""},
            {"pink", ""},                          {"10x8 oval round", ""},
        };
        s.setStandardView(Camera::StdView::Top);
        float y = 0;
        for (const Case& c : cases) {
            enter(s, "1x1");  // a known size first: a refused size leaves it in place
            enter(s, c.text);
            clickAt(s, {0, y, 0});
            moveTo(s, {1, y + 0.01f, 0});
            enter(s, "3");
            s.cancelCurrent();
            y += 0.5f;
            const std::vector<int> g = s.document().existingGroups();
            const std::string got = g.empty() ? "" : s.document().groupName(g.back());
            const std::string want = *c.name ? c.name : "Duct 1\" x 1\"";
            CHECK(got == want);
            if (got != want) std::printf("  duct size \"%s\" -> %s, want %s\n", c.text, got.c_str(), want.c_str());
        }
        setCurrentUnit(Unit::Meters);
    }

    // Switching tools closes the size box: digits typed into the Line tool afterwards are not a pipe size.
    a.setTool("pipe");
    a.setTool("select");
    CHECK(!a.valueActive());

    // The session replays to the same model.
    View b;
    CHECK(replayCommands(b, a.commandLog().text()).ok);
    CHECK(sameDoc(a.document(), b.document()));
}


// See Through (right-click on a group): its faces are flagged and drawn half transparent; the flag is undone, saved,
// copied with the group, inherited by what the group sits in, and replays.
static void testSeeThrough() {
    setCurrentUnit(Unit::Meters);
    View a;
    a.setSize(900, 600, 1.f);
    a.setStandardView(Camera::StdView::Top);
    for (int x : {200, 500}) {  // two boxes
        a.setTool("rectangle");
        click(a, x, 250);
        click(a, x + 120, 350);
        a.setTool("pushpull");
        click(a, x + 60, 300);
        type(a, "1");
        a.valueEnter();
    }
    const Document& d = a.document();
    a.setTool("select");
    a.mouseTripleClick(IPoint(560, 300), Modifiers());
    a.groupSelection();
    const std::vector<int> sel = d.selectedGroups();
    CHECK(sel.size() == 1);
    const int box = sel.empty() ? -1 : sel[0];
    auto count = [&](bool see) {
        int n = 0;
        for (const Face& f : d.faces()) n += f.seeThrough == see && d.rootGroup(f.group) == box;
        return n;
    };
    const int boxFaces = count(false);
    CHECK(boxFaces >= 6);

    a.seeThroughSelection(true);
    CHECK(d.isSeeThrough(box) && d.selectionAllSeeThrough() && count(true) == boxFaces);
    for (const Face& f : d.faces()) CHECK(f.seeThrough == (f.group >= 0));  // the loose box stays solid
    a.undo();
    CHECK(!d.isSeeThrough(box) && count(true) == 0);
    a.redo();
    CHECK(count(true) == boxFaces);

    Document loaded;  // saved and loaded
    std::string err;
    CHECK(deserializeDocument(serializeDocument(d), loaded, err) && loaded.isSeeThrough(box));
    int loadedSee = 0;
    for (const Face& f : loaded.faces()) loadedSee += f.seeThrough;
    CHECK(loadedSee == boxFaces);

    a.copySelection();  // a pasted copy is see-through too
    a.pasteInPlace();
    int see = 0;
    for (const Face& f : d.faces()) see += f.seeThrough;
    CHECK(see == 2 * boxFaces);
    a.undo();

    // Grouped together with the other box: the inner group keeps its look, the other box stays solid.
    a.selectAll();
    a.groupSelection();
    see = 0;
    int solid = 0;
    for (const Face& f : d.faces()) (f.seeThrough ? see : solid) += 1;
    CHECK(see == boxFaces && solid == boxFaces);
    a.undo();

    a.selectNone();
    click(a, 560, 300);
    a.seeThroughSelection(false);  // Solid again
    CHECK(!d.isSeeThrough(box) && count(true) == 0);

    View b;
    CHECK(replayCommands(b, a.commandLog().text()).ok);
    CHECK(serializeDocument(b.document()) == serializeDocument(d));
}

static void testDimensionToolAndFlip() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Top);
    const Document& d = a.document();

    a.setTool("rectangle");  // a 4 x 2 m rectangle at the origin
    clickAt(a, {0, 0, 0});
    enter(a, "4,2");
    CHECK(d.faces().size() == 1);

    // Two points, then the offset with the mouse: seen from above the dimension line lies on the ground.
    a.setTool("dimension");
    clickAt(a, {0, 0, 0});
    clickAt(a, {4, 0, 0});
    moveTo(a, {2, -1, 0});
    CHECK(a.toolBusy());
    clickAt(a, {2, -1, 0});
    CHECK(d.dimensions().size() == 1);
    CHECK(same(d.dimensions()[0].a, {0, 0, 0}) && same(d.dimensions()[0].b, {4, 0, 0}));
    CHECK((d.dimensions()[0].offset - Vec3(0, -1, 0)).length() < 0.02f);

    // A click on an edge away from its ends dimensions the whole edge; a typed offset places it.
    clickAt(a, {4, 0.6f, 0});
    moveTo(a, {5, 0.6f, 0});
    enter(a, "0.5");
    CHECK(d.dimensions().size() == 2);
    CHECK(std::fabs(d.dimensions()[1].length() - 2.f) < 1e-4f);
    CHECK(same(d.dimensions()[1].offset, {0.5f, 0, 0}));
    CHECK(d.dimensions()[1].a.x() > 3.999f && d.dimensions()[1].b.x() > 3.999f);
    CHECK(a.dimensionLabels().size() == 2);

    // X after the first click: only the red part of a slanted distance (0,0) -> (4,2) is measured.
    {
        const size_t n0 = d.dimensions().size();
        clickAt(a, {0, 0, 0});
        a.keyPress(Key::X);
        clickAt(a, {4, 2, 0});
        moveTo(a, {2, -1.5f, 0});
        clickAt(a, {2, -1.5f, 0});
        CHECK(d.dimensions().size() == n0 + 1);
        const Dimension& x = d.dimensions().back();
        CHECK(x.axis == 0 && std::fabs(x.length() - 4.f) < 1e-4f);
        CHECK(std::fabs(x.lineB().y() - x.lineA().y()) < 1e-5f);  // the line runs along red
        // A neighbor: the far side (0,2) -> (4,2), its line placed near the first dimension's line (y = -1), snaps
        // exactly into line with it.
        clickAt(a, {0, 2, 0});
        clickAt(a, {4, 2, 0});
        moveTo(a, {2, -1.03f, 0});
        clickAt(a, {2, -1.03f, 0});
        CHECK(d.dimensions().size() == n0 + 2);
        CHECK(std::fabs(d.dimensions().back().lineA().y() - d.dimensions()[0].lineA().y()) < 1e-5f);  // same line
        // ... and with Shift it goes exactly where the cursor is.
        clickAt(a, {0, 2, 0});
        clickAt(a, {4, 2, 0});
        const IPoint q = px(a, {2, -1.04f, 0});
        a.mouseMove(q, Modifiers(unsigned(Mod::Shift)));
        a.mouseDown(q, Modifiers(unsigned(Mod::Shift)));
        a.mouseUp(q, Modifiers(unsigned(Mod::Shift)));
        CHECK(d.dimensions().size() == n0 + 3);
        CHECK(std::fabs(d.dimensions().back().offset.y() + 3.04f) < 0.02f);
        a.undo();
        a.undo();
        a.undo();
        CHECK(d.dimensions().size() == n0);
    }

    // Esc steps out of a half-made one without adding anything; undo takes the last one away.
    clickAt(a, {0, 0, 0});
    a.cancelCurrent();
    CHECK(d.dimensions().size() == 2 && !a.toolBusy());
    a.undo();
    CHECK(d.dimensions().size() == 1);
    a.redo();

    // The Select tool picks a dimension by its text; Delete removes it.
    a.setTool("select");
    clickAt(a, {2, -1, 0});
    CHECK(d.dimensions()[0].selected && d.selectedFaceCount() == 0);
    a.deleteSelection();
    CHECK(d.dimensions().size() == 1);

    // Flip Along green: the rectangle and the dimension on its right side stay put in x and swap in y; the dimension
    // follows the right edge because its ends sit on the rectangle's corners.
    a.selectAll();
    a.flipSelection(1);
    CHECK(d.faces().size() == 1 && std::fabs(d.faces()[0].normal().z()) > 0.999f);
    Vec3 lo, hi;
    CHECK(d.bounds(lo, hi) && same(lo, {0, 0, 0}) && same(hi, {4, 2, 0}));
    CHECK(std::fabs(d.dimensions()[0].length() - 2.f) < 1e-4f);

    // Saved with the model, and the whole session plays back from its command log.
    std::string err;
    Document back;
    CHECK(deserializeDocument(serializeDocument(d), back, err) && back.dimensions().size() == 1);
    View b;
    b.setSize(1000, 700, 1.f);
    CHECK(replayCommands(b, a.commandLog().text()).ok);
    CHECK(b.document().dimensions().size() == 1 && sameDoc(b.document(), d));
}

static void testStairTool() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Top);
    const Document& d = a.document();

    // Width and maximum riser first, then the bottom, a typed run along red and a typed rise.
    a.setTool("stair");
    enter(a, "1,0.19");
    clickAt(a, {0, 0, 0});
    CHECK(a.toolBusy());
    moveTo(a, {2, 0.02f, 0});  // close enough to red to snap to it
    enter(a, "3");
    CHECK(a.toolBusy());
    a.valueEnter();  // Enter on an empty box ends the path
    enter(a, "2.66");
    CHECK(!a.toolBusy());
    std::vector<int> groups = d.existingGroups();
    CHECK(groups.size() == 1);
    const int stair = groups.empty() ? -1 : groups[0];
    CHECK(d.groupName(stair).rfind("Stair 14R ", 0) == 0);  // 2.66 / 0.19 = 14 risers
    const Layer* layer = d.layer(d.groupLayer(stair));
    CHECK(layer && layer->name == "Stairs");
    CHECK(solidFaces(d, stair));
    Vec3 lo, hi;
    // Walking along +x the line is the stair's left side, so it reaches 1 m to the right (-y).
    CHECK(d.groupBounds(stair, lo, hi) && same(lo, {0, -1, 0}) && (hi - Vec3(3, 0, 13 * 0.19f)).length() < 1e-4f);
    a.undo();
    CHECK(d.faces().empty());
    a.redo();

    // A box 2.4 m high as the upper floor: clicking its top edge sets the run and the rise in one go.
    a.setTool("rectangle");
    clickAt(a, {6, 0, 0});
    enter(a, "2,1");
    a.setTool("pushpull");
    clickAt(a, {7, 0.5f, 0});
    enter(a, "2.4");
    a.setStandardView(Camera::StdView::Iso);
    a.zoomExtents();
    a.setTool("stair");
    a.keyPress(Key::Control);  // the line through the stair's middle
    clickAt(a, {4, 0.5f, 0});
    clickAt(a, {6, 0.5f, 2.4f});  // the midpoint of the box's top front edge
    groups = d.existingGroups();
    CHECK(groups.size() == 2);  // the first stair and the new one (the box is loose geometry)
    int second = -1;
    for (int g : groups)
        if (d.groupName(g).rfind("Stair 13R ", 0) == 0) second = g;  // 2.4 m / 0.19 = 12.6: 13 risers
    CHECK(second >= 0);
    CHECK(d.groupBounds(second, lo, hi) && same(lo, {4, 0, 0}) && same(hi, {6, 1, 2.4f * 12 / 13}));

    // An L by clicks: the bottom, a corner, the end (a second click on it ends the path), then the typed rise. The
    // path runs through the stair's middle (Ctrl above).
    a.setStandardView(Camera::StdView::Top);
    a.zoomExtents();
    clickAt(a, {10, -4, 0});
    clickAt(a, {14, -4, 0});
    clickAt(a, {14, -1, 0});
    CHECK(a.toolBusy());
    clickAt(a, {14, -1, 0});
    enter(a, "3");
    CHECK(!a.toolBusy());
    int lstair = -1;
    for (int g : d.existingGroups())
        if (d.groupParent(g) < 0 && d.groupName(g).rfind("Stair 16R ", 0) == 0) lstair = g;
    CHECK(lstair >= 0 && d.groupName(lstair).find(" L") != std::string::npos);
    int parts = 0;
    for (int g : d.existingGroups()) parts += d.groupParent(g) == lstair;
    CHECK(parts == 3);  // two flights and the landing
    CHECK(d.groupBounds(lstair, lo, hi) && same(lo, {10, -4.5f, 0}) && same({hi.x(), hi.y(), 0}, {14.5f, -1, 0}));

    // The session plays back from its log.
    View b;
    b.setSize(1000, 700, 1.f);
    CHECK(replayCommands(b, a.commandLog().text()).ok && sameDoc(b.document(), d));
}

static void testPlaceDesignedStair() {
    View a;
    a.setSize(1000, 700, 1.f);
    a.setStandardView(Camera::StdView::Top);
    const Document& d = a.document();
    StairDesign design;
    design.shape = StairShape::L;
    design.rise = 2.7432f;
    a.stairSettings().design = design;
    CHECK(a.placeStair(a.stairSettings().design));
    CHECK(a.toolId() == "place");
    clickAt(a, {2, 1, 0});
    CHECK(a.toolId() == "select");  // back to Select after the click
    const std::vector<int> groups = d.existingGroups();
    int stair = -1, parts = 0;
    for (int g : groups) {
        if (d.groupParent(g) < 0) stair = g;
        else ++parts;
    }
    const std::string name = stair >= 0 ? d.groupName(stair) : std::string();
    CHECK(parts == 3 && name.rfind("Stair 14R ", 0) == 0 && name.size() > 2 && name.substr(name.size() - 2) == " L");
    const Layer* layer = d.layer(d.groupLayer(stair));
    CHECK(layer && layer->name == "Stairs");
    Vec3 lo, hi;
    CHECK(d.groupBounds(stair, lo, hi) && same(lo, {2, 1 - 0.9144f, 0}));

    StairDesign bad = design;
    bad.firstFlightRisers = 1;
    CHECK(!a.placeStair(bad) && a.toolId() == "select");

    View b;  // the placing plays back from the log
    b.setSize(1000, 700, 1.f);
    b.setStandardView(Camera::StdView::Top);
    CHECK(replayCommands(b, a.commandLog().text()).ok && sameDoc(b.document(), d));
}

int main() {
    testImportImageAndResize();
    testTracePicture();
    testPerpendicularToEdge();
    testSplitSoftSurface();
    testMoveAxisLockReference();
    testLineMeetsEdgeBehindOther();
    testLineEndsOnIntersection();
    testClosedGroupHint();
    testPlaceDesignedStair();
    testStairTool();
    testDimensionToolAndFlip();
    testSeeThrough();
    testRunGeometry();
    testPipeAndDuctTools();
    testGableOnSideWall();
    testAxisKeyFollowsPointer();
    testTinyHouse();
    testSketchUpTools();
    testDrawOnGroupStaysOutside();
    testGroupEditing();
    testTapeGuidePoints();
    testLayersReplay();
    testPaintSelection();
    testRectangleAcrossOpening();
    testPlacePart();
    testMoveRotationGrips();
    testGripTurnsGroupedPost();
    testLogFromNewReplaysAlone();
    testMoveCopyAndRepeat();
    testMoveClosesTinyGap();
    testCopySnapsToOriginal();
    testZoomStopsAtCorner();
    testPushPullSnapsOutsideOpenGroup();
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
