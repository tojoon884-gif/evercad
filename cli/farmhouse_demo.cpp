// evercad_farmhouse_demo: writes a command log that draws a story-and-a-half farmhouse in EverCad, for
// Help > Play Command Log (or evercad --play farmhouse.log), rehearsed and checked here first like house_demo.
//
//   evercad_farmhouse_demo OUT.log [VIEW_WIDTH VIEW_HEIGHT]
//
// The house (feet; x = east, y = north, the front faces south): 50' x 40', main floor walls 8 ft. A front-gable wing
// on the west with the office, two bathrooms and the main bedroom behind it; a vaulted living room with a porch in
// front; dining and kitchen at the back; a garage on the east with a mudroom behind it. Upstairs, under a 10/12 gable
// roof: bedroom 2, a sitting area, a bathroom, bedroom 3 and storage over the garage, with 4 ft knee walls under
// the slopes and 8 ft walls in the middle. A 12/12 front gable over the office and a dormer over the porch.
// Every floor: wall outlines drawn on the ground with typed sizes, pulled up, then door and window holes pushed
// through the walls.
#include "app/Replay.h"
#include "DemoScript.h"

using namespace demo;

namespace {

constexpr float T4 = 1.f / 3.f;  // 4" inside walls

// Draws a closed polygon on the ground with the Line tool (every point a whole-foot point, so each click lands
// exactly), which makes a face.
void polygon(Script& s, const std::vector<Vec3>& pts, int steps = 8) {
    s.tool("line");
    for (const Vec3& p : pts) s.click(ft(p.x(), p.y(), p.z()), steps);
    s.click(ft(pts[0].x(), pts[0].y(), pts[0].z()), steps);
    s.line("cancel");
}

// Push/Pull the face under p (feet) up by h.
void pullAt(Script& s, const Vec3& p, float h, int steps = 8) {
    s.tool("pushpull");
    s.click(ft(p.x(), p.y(), p.z()), steps);
    s.moveTo(ft(p.x(), p.y(), p.z() + std::min(2.f, h)), 4);
    s.type(feet(h));
}

// Selects the solid under p (triple click selects everything connected).
void selectSolid(Script& s, const Vec3& p) {
    s.tool("select");
    s.cmd("selectnone");
    s.moveTo(ft(p.x(), p.y(), p.z()), 8);
    s.point("ptpl", ft(p.x(), p.y(), p.z()));
}

// Rotates the selection about a world axis (key X / Y / Z) through the pivot by a typed angle.
void rotateSel(Script& s, int axisKey, const Vec3& pivot, float degrees) {
    s.tool("rotate");
    s.key(axisKey);
    s.click(ft(pivot.x(), pivot.y(), pivot.z()), 10);
    s.wait(300);
    char b[32];
    std::snprintf(b, sizeof b, "%g", double(degrees));
    s.type(b);
}

// Paint: the color, then a click on each face (feet).
void paintFaces(Script& s, int r, int g, int b, const std::vector<Vec3>& at) {
    s.line("color " + std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(b));
    s.tool("paint");
    for (const Vec3& p : at) s.click(ft(p.x(), p.y(), p.z()), 8);
}

// Paints the selection: choosing Paint with something selected paints all of it.
void paintSelection(Script& s, int r, int g, int b) {
    s.line("color " + std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(b));
    s.tool("paint");
}

int groupSelection(Script& s, const std::string& name) {
    if (std::getenv("DEMO_STATUS")) std::printf("GROUP %s: %d faces %d edges selected\n", name.c_str(), s.doc().selectedFaceCount(), s.doc().selectedEdgeCount());
    s.cmd("group");
    const int g = groupOfSelection(s.doc());
    check(s, g >= 0, name + " group");
    if (g >= 0) s.line("groupname " + std::to_string(g) + " " + name);
    s.cmd("selectnone");
    return g;
}

// Move: pick a corner of the piece, lock an axis with an arrow key, type the distance.
void moveBy(Script& s, const Vec3& from, int axisKey, const Vec3& delta) {
    if (std::getenv("DEMO_STATUS")) std::printf("move from %g %g %g by %g %g %g\n", from.x(), from.y(), from.z(), delta.x(), delta.y(), delta.z());
    s.tool("move");
    s.click(ft(from.x(), from.y(), from.z()), 10);
    const float len = delta.length(), lead = std::max(0.4f * len, 3.f) / std::max(len, 1e-3f);
    s.moveTo(ft(from.x() + delta.x() * lead, from.y() + delta.y() * lead, from.z() + delta.z() * lead), 20);
    s.key(axisKey);
    s.type(feet(delta.length()));
    if (std::getenv("DEMO_STATUS"))
        for (int g : s.doc().existingGroups())
            if (s.doc().groupParent(g) < 0) {
                Vec3 a, b;
                s.doc().groupBounds(g, a, b);
                std::printf("   %s: %.2f %.2f %.2f .. %.2f %.2f %.2f\n", s.doc().groupName(g).c_str(), a.x() / kFt, a.y() / kFt,
                            a.z() / kFt, b.x() / kFt, b.y() / kFt, b.z() / kFt);
            }
}

bool boundsNear(const Document& d, int g, const Vec3& lo, const Vec3& hi, const char* what) {
    Vec3 a, b;
    if (g < 0 || !d.groupBounds(g, a, b)) return false;
    bool ok = true;
    for (int k = 0; k < 3; ++k) ok = ok && std::fabs(a[k] / kFt - lo[k]) < 0.05f && std::fabs(b[k] / kFt - hi[k]) < 0.05f;
    if (!ok || std::getenv("DEMO_STATUS"))
        std::printf("%s %s: %.2f %.2f %.2f .. %.2f %.2f %.2f\n", ok ? "bounds" : "BOUNDS WRONG", what, a.x() / kFt, a.y() / kFt,
                    a.z() / kFt, b.x() / kFt, b.y() / kFt, b.z() / kFt);
    return ok;
}

// Does the segment p -> q (feet) pass through the box lo..hi?
bool segmentHitsBox(const Vec3& p, const Vec3& q, const Vec3& lo, const Vec3& hi) {
    float t0 = 0.f, t1 = 1.f;
    for (int k = 0; k < 3; ++k) {
        const float d = q[k] - p[k];
        if (std::fabs(d) < 1e-6f) {
            if (p[k] <= lo[k] || p[k] >= hi[k]) return false;
            continue;
        }
        float a = (lo[k] - p[k]) / d, b = (hi[k] - p[k]) / d;
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 >= t1) return false;
    }
    return true;
}

// Push/Pull a footprint up: the pointer goes most of the way up before the height is typed (a short move can snap to
// a point on another object at the same height, which gives no direction).
void pullBox(Script& s, const Box& b, float z, int steps = 6) {
    float cx, cy;
    visiblePoint(s, b, z, cx, cy);
    s.click(ft(cx, cy, z), steps);
    s.moveTo(ft(cx, cy, z + 0.8f * b.h), 5);
    s.type(feet(b.h));
    check(s, hasFace(s.doc(), Vec3(b.x0, b.y0, z + b.h), Vec3(b.x1, b.y1, z + b.h)),
          "pulled top " + std::to_string(b.x0) + "," + std::to_string(b.y0) + " h " + std::to_string(b.h));
}

// Points along a footprint's middle line (feet), 10% .. 90%, middle first.
std::vector<Vec3> samples(const Box& b, float z) {
    std::vector<Vec3> out;
    const bool alongX = (b.x1 - b.x0) >= (b.y1 - b.y0);
    for (int i = 0; i <= 8; ++i)
        for (float side : {1.f, -1.f}) {
            const float t = 0.5f + side * float(i) / 20.f;
            out.push_back(alongX ? Vec3(b.x0 + (b.x1 - b.x0) * t, (b.y0 + b.y1) / 2, z)
                                 : Vec3((b.x0 + b.x1) / 2, b.y0 + (b.y1 - b.y0) * t, z));
            if (i == 0) break;
        }
    return out;
}

// Push/Pull every footprint, in an order where a raised box never hides a footprint still to be pulled: each step
// pulls the farthest box whose raised solid would leave every other remaining footprint some visible point.
void raiseAll(Script& s, std::vector<Box> boxes, float z) {
    s.tool("pushpull");
    const Vec3 eyeM = s.v.camera().eye();
    const Vec3 eye(eyeM.x() / kFt, eyeM.y() / kFt, eyeM.z() / kFt);
    const Vec3 fwd = s.v.camera().target() - eyeM;
    auto depth = [&](const Box& b) {
        return ((b.x0 + b.x1) / 2 - eye.x()) * fwd.x() + ((b.y0 + b.y1) / 2 - eye.y()) * fwd.y();
    };
    while (!boxes.empty()) {
        // Visible sample points of each remaining footprint, now.
        std::vector<std::vector<Vec3>> vis(boxes.size());
        for (size_t i = 0; i < boxes.size(); ++i)
            for (const Vec3& p : samples(boxes[i], z))
                if (!hiddenFromEye(s.doc(), eyeM, ft(p.x(), p.y(), p.z()))) vis[i].push_back(p);
        int best = -1;
        for (int pass = 0; pass < 2 && best < 0; ++pass)
            for (size_t a = 0; a < boxes.size(); ++a) {
                if (vis[a].empty()) continue;
                const Box& A = boxes[a];
                const Vec3 lo(A.x0, A.y0, z), hi(A.x1, A.y1, z + A.h);
                bool kills = false;
                for (size_t b = 0; b < boxes.size() && !kills && pass == 0; ++b) {
                    if (b == a || vis[b].empty()) continue;
                    bool any = false;
                    for (const Vec3& p : vis[b]) any = any || !segmentHitsBox(p, eye, lo, hi);
                    kills = !any;
                }
                if (!kills && (best < 0 || depth(A) > depth(boxes[size_t(best)]))) best = int(a);
            }
        if (best < 0) {
            std::printf("raiseAll: %zu footprints hidden\n", boxes.size());
            best = 0;
        }
        pullBox(s, boxes[size_t(best)], z, 6);
        boxes.erase(boxes.begin() + best);
    }
}

// An opening: a rectangle on the wall's outside face, dragged toward a point inside it (a point on the wall's
// bottom edge could land on the ground instead and tilt the rectangle), the size typed, then pushed through.
void cutHole(Script& s, const Opening& o, float thickness) {
    if (std::getenv("DEMO_STATUS")) std::printf("CUT side %d at %g: %g..%g, %g..%g\n", o.side, o.at, o.a0, o.a1, o.z0, o.z1);
    s.tool("rectangle");
    // Lock the plane to the wall's (X: an east or west wall, Y: a south or north wall): the rectangle then runs level
    // and plumb even where earlier holes have cut the wall's face into slanted pieces.
    s.key(o.side == 1 || o.side == 3 ? Key::X : Key::Y);
    s.click(onWall(o, o.a1, o.z1), 8);
    s.moveTo(onWall(o, o.a0 + 0.4f * (o.a1 - o.a0) * 0.5f, o.z0 + 0.4f * (o.z1 - o.z0) * 0.5f), 8);
    s.type(feet(o.a1 - o.a0) + "," + feet(o.z1 - o.z0));
    s.tool("pushpull");
    s.click(onWall(o, (o.a0 + o.a1) / 2, (o.z0 + o.z1) / 2), 6);
    s.type("-" + feet(thickness));
}

void cutSide(Script& s, const std::vector<Opening>& list, int side, int viewNo, float thickness) {
    s.view(viewNo);
    s.cmd("zoomextents");
    for (const Opening& o : list)
        if (o.side == side) cutHole(s, o, thickness);
}

void looseCount(Script& s, const char* at) {
    if (!std::getenv("DEMO_STATUS")) return;
    int n = 0;
    for (const Face& f : s.doc().faces()) n += f.group < 0;
    std::printf("LOOSE %s: %d\n", at, n);
}

std::vector<Box> shifted(std::vector<Box> v, float dx, float dy) {
    for (Box& b : v) {
        b.x0 += dx, b.x1 += dx, b.sx += dx;
        b.y0 += dy, b.y1 += dy, b.sy += dy;
    }
    return v;
}

std::vector<Opening> shifted(std::vector<Opening> v, float dx, float dy) {
    for (Opening& o : v) {
        const bool alongX = o.side == 0 || o.side == 2;
        o.at += alongX ? dy : dx;
        o.a0 += alongX ? dx : dy;
        o.a1 += alongX ? dx : dy;
    }
    return v;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: evercad_farmhouse_demo OUT.log [VIEW_WIDTH VIEW_HEIGHT]\n");
        return 2;
    }
    Script s(argc > 3 ? std::atoi(argv[2]) : 1500, argc > 3 ? std::atoi(argv[3]) : 960);
    const int Up = Key::Up, Red = Key::Right, Green = Key::Left;
    const float H = 8, E = 0.5f;  // wall height, outside wall thickness

    g_strictCorners = true;
    s.wait(4000);  // time for a screen recorder to start
    s.line("unit ftin");
    s.cmd("selectall");
    s.cmd("delete");
    s.setPace(220, 12);
    s.caption("EverCad: a farmhouse, from the floor plans to the roof");
    s.line("view 6");
    s.wait(3000);

    // ================================================================ main floor
    s.caption("Main floor: the outside walls, 6\" thick, drawn on the ground with typed sizes");
    s.setPace(170, 9);
    s.line("view 0");
    s.line("ortho 1");
    frame(s, -2, -2, 52, 42);
    s.tool("rectangle");
    // Every wall starts at an exact point: a corner already drawn, or a whole-foot point clear of other lines.
    std::vector<Box> outside = {
        box(0, 0, E, 40, H),                // west
        box(E, 39.5f, 15.5f, 40, H),        // north, in three pieces (corners for the walls that meet it)
        box(15.5f, 39.5f, 41, 40, H),
        box(41, 39.5f, 50, 40, H),
        box(49.5f, 7, 50, 39.5f, H),        // east
        box(36.5f, 7, 49.5f, 7.5f, H),      // garage front
        box(15, 10, 36, 10.5f, H),          // living room front
        box(36, 7, 36.5f, 30.5f, H),        // garage, living room side
        box(14.5f, 0, 15, 11.5f, H),        // office wing, east
        box(E, 0, 14.5f, E, H),             // office front
    };
    for (const Box& b : outside) footprint(s, b, 0, 6);
    s.wait(500);

    s.caption("Inside walls, 4\" thick, with gaps for the inside doors");
    s.setPace(120, 6);
    std::vector<Box> inside = {
        // office, two bathrooms and the main bedroom on the west, along a 3 ft hall
        box(E, 11, 9, 11 + T4, H),                                    // office (door 9' - 12')
        box(12, 11, 14.5f, 11 + T4, H),                               // office, behind the stairs
        box(12, 11 + T4, 12 + T4, 39.5f, H),                          // hall, east side
        box(9 - T4, 11 + T4, 9, 13, H),                               // hall, west side (bathroom doors)
        box(9 - T4, 15.5f, 9, 16, H), box(9 - T4, 16, 9, 22, H),
        box(E, 16, 9 - T4, 16 + T4, H),                               // between the bathrooms
        box(E, 25, 9, 25 + T4, H),                                    // main bedroom (door from the hall)
        box(15.5f, 23.5f, 15.5f + T4, 39.5f, H),                      // closet and storage behind the stairs
        // garage and mudroom
        box(36.5f, 30.5f, 46.5f, 30.5f + T4, H),                      // garage, back (door 46'6" - 49'6")
        box(41, 30.5f + T4, 41 + T4, 34, H), box(41, 36.5f, 41 + T4, 39.5f, H),  // mudroom
    };
    for (const Box& b : inside) footprint(s, b, 0, 5);

    s.caption("Kitchen island and counters, fireplace, porch deck");
    std::vector<Box> fittings = {
        box(27, 26, 30.5f, 34, 3),          // island, 3'6" x 8'
        box(26, 37.5f, 41, 39.5f, 3, 0),     // counter along the back wall
        box(34, 25, 36, 30.5f, 3, 0),        // counter by the garage wall
        box(34, 15, 36, 19.5f, 4, 0),        // fireplace
        box(15, 4.5f, 36, 10, 0.5f, 3),      // porch deck
    };
    for (const Box& b : fittings) footprint(s, b, 0, 5);
    s.wait(400);

    s.caption("Stairs from Tools > Stair Design: straight, 3'2\" wide, 14 risers up to the second floor");
    s.setPace(220, 12);
    // stairplace SHAPE LEFT RISE WIDTH MAXRISER TREAD FIRSTRISERS GAP (meters): 9 ft floor to floor, 10 1/2" treads.
    s.line("stairplace 0 1 2.7432 0.9652 0.1969 0.2667 0 0");
    s.moveTo(ft(20, 20, 0), 12);
    s.key(Green);  // turn it to go up toward the north
    s.wait(400);
    s.click(ft(12 + T4, 11 + T4, 0), 16);  // the first riser's left corner, at the hall wall
    s.wait(1800);
    {
        int stair = -1;
        for (int g : s.doc().existingGroups())
            if (s.doc().groupParent(g) < 0 && s.doc().groupName(g).rfind("Stair", 0) == 0) stair = g;
        check(s, boundsNear(s.doc(), stair, Vec3(12 + T4, 11 + T4, 0), Vec3(15.5f, 11 + T4 + 13 * 0.875f, 9 - 9.f / 14),
                            "stair"),
              "stair in place");
    }

    s.caption("Push/Pull: walls up 8 ft, counters 3 ft, fireplace 4 ft, deck 6\"");
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.setPace(120, 6);
    std::vector<Box> all = outside;
    all.insert(all.end(), inside.begin(), inside.end());
    all.insert(all.end(), fittings.begin(), fittings.end());
    raiseAll(s, all, 0);
    s.wait(600);

    s.caption("Porch posts on the deck");
    s.setPace(160, 8);
    s.tool("rectangle");
    const std::vector<Box> posts = {box(21, 5.5f, 21.5f, 6, 7.5f), box(35, 5.5f, 35.5f, 6, 7.5f)};
    for (const Box& b : posts) footprint(s, b, 0.5f, 8);
    s.tool("pushpull");
    for (const Box& b : posts) pullBox(s, b, 0.5f, 8);

    s.caption("Push/Pull: door and window holes through the outside walls");
    s.setPace(105, 6);
    const std::vector<Opening> mainOpenings = {
        {0, 0, 4.5f, 10, 2, 7},     // office, front
        {0, 10, 16.5f, 19.5f, 0.5f, 7},  // front door (above the deck)
        {0, 10, 23, 30, 2.5f, 7},   // living room
        {0, 7, 38.5f, 47.5f, 0, 7},  // garage door
        {1, 50, 14, 18, 4, 7},      // garage, east window
        {1, 50, 23, 26, 0, 7},      // garage side door
        {1, 50, 34, 37, 4, 7},      // mudroom
        {2, 40, 3, 8, 3, 7},        // main bedroom, back
        {2, 40, 18, 24, 0, 7},      // sliding door from the dining room to the back terrace
        {2, 40, 29, 33, 4, 7},      // kitchen, over the sink
        {2, 40, 44, 46, 4, 7},      // mudroom
        {3, 0, 3, 8, 3, 7},         // office, west
        {3, 0, 13, 15, 5, 7},       // bathroom
        {3, 0, 19, 22, 5, 7},       // main bathroom
        {3, 0, 30, 35, 3, 7},       // main bedroom, west
    };
    cutSide(s, mainOpenings, 0, 2, E);
    cutSide(s, mainOpenings, 1, 5, E);
    cutSide(s, mainOpenings, 2, 3, E);
    cutSide(s, mainOpenings, 3, 4, E);
    s.view(6);
    s.cmd("zoomextents");
    s.wait(1000);
    phase(s, "main floor");
    if (std::getenv("DEMO_STATUS"))
        for (const Face& f : s.doc().faces()) {
            float lo = 1e9f;
            for (const Vec3& p : f.verts) lo = std::min(lo, p.z() / kFt);
            if (lo < -0.01f) {
                std::printf("below ground:");
                for (const Vec3& p : f.verts) std::printf(" (%.2f %.2f %.2f)", p.x() / kFt, p.y() / kFt, p.z() / kFt);
                std::printf("\n");
            }
        }

    s.caption("The main floor becomes one group");
    s.cmd("selectall");
    const int mainGroup = groupSelection(s, "Main floor");
    s.caption("Paint: white siding, like the photo");
    s.line("outline " + std::to_string(mainGroup));
    paintSelection(s, 245, 245, 240);
    s.tool("select");
    s.cmd("selectnone");
    s.wait(1200);

    // ================================================================ second floor, built beside the house
    const float DX = 62;
    s.caption("Second floor, beside the house: 4 ft knee walls under the roof slopes, 8 ft walls in the middle");
    s.setPace(100, 5);
    s.line("view 0");
    s.line("ortho 1");
    s.cmd("zoomextents");
    frame(s, DX - 3, 6, DX + 52, 36);
    s.tool("rectangle");
    const float K = 4, F = 8, L = 2;  // knee wall, full wall, low wall (storage, unfinished)
    const std::vector<Box> upperLocal = {
        // bedroom 2 (west), under the west gable
        box(E, 11, 12, 11.5f, K), box(12, 11, 15.5f + T4, 11.5f, K),      // knee wall, front
        box(0, 11, E, 15.5f, K), box(0, 15.5f, E, 23.5f + T4, F),          // west gable wall
        box(12, 11.5f, 12 + T4, 15.5f, K), box(12, 15.5f, 12 + T4, 23.5f + T4, F),  // by the stair opening
        box(E, 23.5f, 9, 23.5f + T4, F), box(11.5f, 23.5f, 12, 23.5f + T4, F),  // bedroom 2, north (door 9' - 11'6")
        // stair opening, east side; the wall over the vaulted living room; the bathroom
        box(15.5f, 11.5f, 15.5f + T4, 15.5f, K), box(15.5f, 15.5f, 15.5f + T4, 24 + T4, F),
        box(15.5f + T4, 18, 36, 18 + T4, F),
        box(15.5f + T4, 24, 18, 24 + T4, F), box(20.5f, 24, 25, 24 + T4, F),  // bathroom (door 18' - 20'6")
        box(25 - T4, 18 + T4, 25, 24, F),                               // bathroom / bedroom 3
        // sitting area, bedroom 3 and the north knee wall
        box(9, 23.5f + T4, 9 + T4, 29.5f, F), box(9, 29.5f, 9 + T4, 33.5f, K),
        box(9, 33.5f, 36 + T4, 34, K),
        box(25 - T4, 27, 25, 29.5f, F), box(25 - T4, 29.5f, 25, 33.5f, K),  // bedroom 3 (door 24'4" - 27')
        // bedroom 3 / storage over the garage (door 19'6" - 22')
        box(36, 18, 36 + T4, 19.5f, F), box(36, 22, 36 + T4, 29.5f, F), box(36, 29.5f, 36 + T4, 33.5f, K),
        box(49.5f, 15.5f, 50, 26, F), box(49.5f, 8.5f, 50, 15.5f, L),     // east gable wall
        box(36 + T4, 26, 50, 26 + T4, F),                                  // storage, north
        box(36 + T4, 8.5f, 49.5f, 9, L),                                   // storage, front
        box(36, 8.5f, 36 + T4, 18, L),                                  // storage, by the vault
    };
    const std::vector<Box> upper = shifted(upperLocal, DX, 0);
    for (const Box& b : upper) footprint(s, b, 0, 5);
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.setPace(90, 5);
    raiseAll(s, upper, 0);
    s.wait(500);
    selectBox(s, DX - 2, 6, DX + 52, 36);
    const int upperGroup = groupSelection(s, "Second floor walls");
    s.line("ortho 0");
    s.view(6);
    s.cmd("zoomextents");
    s.wait(500);

    s.caption("The second floor, 1 ft thick: open over the stairs and the vaulted living room");
    const float DY = -50;
    s.setPace(130, 7);
    s.line("view 0");
    s.line("ortho 1");
    s.cmd("zoomextents");
    frame(s, -2, DY + 5, 52, DY + 42);
    s.tool("rectangle");
    const std::vector<Box> slab = shifted(
        {
            box(0, 10, 12 + T4, 40, 1, 0),        // over the west wing
            box(12 + T4, 23.5f, 15.5f, 40, 1, 3),  // behind the stairs
            box(12 + T4, 10, 15.5f, 11.5f + T4, 1, 0),
            box(15.5f, 18.5f, 36, 40, 1, 3),       // over the dining room and kitchen
            box(36, 7, 50, 40, 1, 3),              // over the garage and mudroom
        },
        0, DY);
    for (const Box& b : slab) footprint(s, b, 0, 6);
    s.line("ortho 0");
    s.line("view 6");
    s.cmd("zoomextents");
    s.tool("pushpull");
    for (const Box& b : slab) pullBox(s, b, 0, 6);
    selectBox(s, -2, DY + 5, 52, DY + 42);
    const int slabGroup = groupSelection(s, "Second floor");
    s.line("ortho 0");
    s.view(6);
    s.cmd("zoomextents");
    s.wait(500);

    s.caption("Move: the floor onto the main floor walls, the walls onto the floor");
    s.setPace(200, 12);
    moveBy(s, Vec3(50, DY + 7, 0), Up, Vec3(0, 0, 8));
    moveBy(s, Vec3(50, DY + 7, 8), Green, Vec3(0, -DY, 0));
    moveBy(s, Vec3(DX + 50, 15.5f, 0), Up, Vec3(0, 0, 9));
    moveBy(s, Vec3(DX + 50, 15.5f, 9), Red, Vec3(-DX, 0, 0));
    s.tool("select");
    s.cmd("selectnone");
    s.cmd("zoomextents");
    check(s, boundsNear(s.doc(), slabGroup, Vec3(0, 7, 8), Vec3(50, 40, 9), "second floor"), "second floor in place");
    check(s, boundsNear(s.doc(), upperGroup, Vec3(0, 8.5f, 9), Vec3(50, 34, 17), "second floor walls"),
          "second floor walls in place");
    s.wait(1200);

    // ================================================================ roof, built beside the house
    // The gable: a triangle 36 ft wide and 15 ft high (10/12), drawn flat, pulled 52 ft, stood up with Rotate.
    const float RX = 70, RY = -50;
    s.caption("Roof: the gable, 36 ft wide and 15 ft high (a 10/12 pitch), drawn with the Line tool");
    s.setPace(200, 10);
    s.line("view 0");
    s.line("ortho 1");
    s.cmd("zoomextents");
    frame(s, RX - 56, RY - 4, RX + 20, RY + 40);
    polygon(s, {Vec3(RX, RY, 0), Vec3(RX, RY + 36, 0), Vec3(RX + 15, RY + 18, 0)});
    check(s, hasFace(s.doc(), Vec3(RX, RY, 0), Vec3(RX + 15, RY + 36, 0)), "roof triangle");
    s.line("ortho 0");
    s.line("view 6");
    s.caption("Push/Pull it 52 ft: the whole length of the house plus overhangs");
    pullAt(s, Vec3(RX + 5, RY + 18, 0), 52);
    s.cmd("zoomextents");
    s.caption("Rotate: stand it up, -90 degrees about the green axis");
    selectSolid(s, Vec3(RX + 5, RY + 18, 52));
    rotateSel(s, Key::Y, Vec3(RX, RY, 0), -90);
    s.tool("select");
    s.cmd("selectnone");
    s.cmd("zoomextents");
    phase(s, "roof rotated");
    s.caption("Paint: dark shingles, white gable ends");
    selectSolid(s, Vec3(RX - 26, RY + 9, 7.5f));
    paintSelection(s, 72, 62, 56);
    s.cmd("selectnone");
    s.view(4);
    s.cmd("zoomextents");
    s.caption("A window for bedroom 2 in the west gable: Rectangle, then Push/Pull 1 ft");
    cutHole(s, {3, RX - 52, RY + 12.5f, RY + 15.5f, 3.5f, 7}, 1);
    paintFaces(s, 245, 245, 240, {Vec3(RX - 52, RY + 22, 3)});
    s.view(5);
    s.cmd("zoomextents");
    paintFaces(s, 245, 245, 240, {Vec3(RX, RY + 18, 4)});
    s.view(6);
    s.cmd("zoomextents");
    selectSolid(s, Vec3(RX - 26, RY + 9, 7.5f));
    const int roofGroup = groupSelection(s, "Roof");
    check(s, boundsNear(s.doc(), roofGroup, Vec3(RX - 52, RY, 0), Vec3(RX, RY + 36, 15), "roof"), "roof stood up");

    // Front gable over the office wing: 16 ft wide (6" overhangs), 8 ft high (12/12), 16 ft long.
    const float FX = -30, FY = -30;
    s.caption("Front gable over the office: 16 ft wide, 8 ft high (12/12), pulled 16 ft and stood up");
    s.line("view 0");
    s.line("ortho 1");
    s.cmd("zoomextents");
    frame(s, FX - 30, FY - 20, FX + 30, FY + 12);
    polygon(s, {Vec3(FX, FY, 0), Vec3(FX + 16, FY, 0), Vec3(FX + 8, FY + 8, 0)});
    s.line("ortho 0");
    s.line("view 6");
    pullAt(s, Vec3(FX + 8, FY + 3, 0), 16);
    selectSolid(s, Vec3(FX + 8, FY + 3, 16));
    rotateSel(s, Key::X, Vec3(FX, FY, 0), 90);
    paintSelection(s, 72, 62, 56);
    s.cmd("selectnone");
    s.view(2);
    s.cmd("zoomextents");
    paintFaces(s, 245, 245, 240, {Vec3(FX + 8, FY - 16, 2)});
    s.view(6);
    s.cmd("zoomextents");
    selectSolid(s, Vec3(FX + 8, FY - 16, 2));
    const int gableGroup = groupSelection(s, "Front gable");
    check(s, boundsNear(s.doc(), gableGroup, Vec3(FX, FY - 16, 0), Vec3(FX + 16, FY, 8), "front gable"), "front gable stood up");

    // Dormer: a house-shaped profile 4 ft wide and 7 ft high, pulled 8 ft, stood up, with a window pushed in.
    const float MX = -20, MY = -10;
    s.caption("Dormer over the porch: a 4 ft x 7 ft profile, pulled 8 ft, stood up, a window pushed in");
    s.line("view 0");
    s.line("ortho 1");
    s.cmd("zoomextents");
    frame(s, MX - 14, MY - 16, MX + 18, MY + 10);
    polygon(s, {Vec3(MX, MY, 0), Vec3(MX + 4, MY, 0), Vec3(MX + 4, MY + 5, 0), Vec3(MX + 2, MY + 7, 0), Vec3(MX, MY + 5, 0)});
    s.line("ortho 0");
    s.line("view 6");
    pullAt(s, Vec3(MX + 2, MY + 3, 0), 8);
    selectSolid(s, Vec3(MX + 2, MY + 3, 8));
    rotateSel(s, Key::X, Vec3(MX, MY, 0), 90);
    paintSelection(s, 245, 245, 240);
    s.cmd("selectnone");
    s.view(2);
    s.cmd("zoomextents");
    cutHole(s, {0, MY - 8, MX + 1, MX + 3, 2, 4.5f}, 0.5f);
    s.view(4);
    s.cmd("zoomextents");
    paintFaces(s, 72, 62, 56, {Vec3(MX + 1, MY - 4, 6)});
    s.view(5);
    s.cmd("zoomextents");
    paintFaces(s, 72, 62, 56, {Vec3(MX + 3, MY - 4, 6)});
    s.view(6);
    s.cmd("zoomextents");
    selectBox(s, MX - 1.5f, MY - 9.5f, MX + 5.5f, MY + 1.5f);
    const int dormerGroup = groupSelection(s, "Dormer");
    s.line("ortho 0");
    s.view(6);
    s.cmd("zoomextents");
    check(s, boundsNear(s.doc(), dormerGroup, Vec3(MX, MY - 8, 0), Vec3(MX + 4, MY, 7), "dormer"), "dormer stood up");

    // ================================================================ moving the roof into place
    s.caption("Move: the roof onto the walls, 6\" overhang in front of the porch posts");
    s.setPace(200, 12);
    s.view(6);
    s.cmd("zoomextents");
    moveBy(s, Vec3(RX, RY, 0), Up, Vec3(0, 0, 8));
    moveBy(s, Vec3(RX, RY, 8), Red, Vec3(51 - RX, 0, 0));
    moveBy(s, Vec3(51, RY, 8), Green, Vec3(0, 4.5f - RY, 0));
    check(s, boundsNear(s.doc(), roofGroup, Vec3(-1, 4.5f, 8), Vec3(51, 40.5f, 23), "roof"), "roof in place");
    s.caption("Move: the front gable over the office wing");
    moveBy(s, Vec3(FX, FY, 0), Up, Vec3(0, 0, 8));
    moveBy(s, Vec3(FX, FY, 8), Red, Vec3(-0.5f - FX, 0, 0));
    moveBy(s, Vec3(-0.5f, FY, 8), Green, Vec3(0, 15 - FY, 0));
    check(s, boundsNear(s.doc(), gableGroup, Vec3(-0.5f, -1, 8), Vec3(15.5f, 15, 16), "front gable"), "front gable in place");
    s.caption("Move: the dormer onto the roof, over the porch");
    moveBy(s, Vec3(MX, MY, 0), Up, Vec3(0, 0, 11));
    moveBy(s, Vec3(MX, MY, 11), Red, Vec3(23.5f - MX, 0, 0));
    moveBy(s, Vec3(23.5f, MY, 11), Green, Vec3(0, 17.5f - MY, 0));
    check(s, boundsNear(s.doc(), dormerGroup, Vec3(23.5f, 9.5f, 11), Vec3(27.5f, 17.5f, 18), "dormer"), "dormer in place");
    s.tool("select");
    s.cmd("selectnone");
    s.view(2);
    s.cmd("zoomextents");
    s.caption("The front, like the photo: office gable, porch, dormer, garage");
    s.wait(3500);
    s.view(6);
    s.cmd("zoomextents");
    s.wait(1500);

    s.caption("See Through: the second floor under the roof, and the stairs");
    for (int g : {roofGroup, gableGroup, dormerGroup}) {
        s.line("outline " + std::to_string(g));
        s.cmd("seethrough");
        s.wait(700);
    }
    s.cmd("selectnone");
    s.wait(2500);
    const std::string mid = std::to_string(s.v.width() / 2) + " " + std::to_string(s.v.height() / 2);
    s.caption("Orbit around the house");
    for (int i = 0; i < 45; ++i) s.line("orbit " + mid + " 8 0");
    s.caption("Roof solid again");
    for (int g : {roofGroup, gableGroup, dormerGroup}) {
        s.line("outline " + std::to_string(g));
        s.cmd("solid");
    }
    s.cmd("selectnone");
    for (int i = 0; i < 45; ++i) s.line("orbit " + mid + " 8 0");
    s.caption("Done: main floor, second floor, roof, front gable and dormer");
    s.wait(4000);
    s.caption("");
    s.wait(1500);
    (void)mainGroup;

    if (std::getenv("DEMO_STATUS")) {
        Vec3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        int n = 0;
        for (const Face& f : s.doc().faces())
            if (f.group < 0) {
                ++n;
                for (const Vec3& p : f.verts)
                    for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k] / kFt), hi[k] = std::max(hi[k], p[k] / kFt);
            }
        std::printf("loose faces: %d, %.1f %.1f %.1f .. %.1f %.1f %.1f\n", n, lo.x(), lo.y(), lo.z(), hi.x(), hi.y(), hi.z());
    }
    {
        std::map<std::string, int> names;
        for (const auto& [g, n] : s.doc().groupNames()) ++names[n];
        for (const auto& [n, c] : names) std::printf("group %dx %s\n", c, n.c_str());
    }
    std::ofstream o(argv[1], std::ios::binary);
    o << "size " << s.v.width() << " " << s.v.height() << " 1\n";
    for (const std::string& l : s.out) o << l << "\n";
    std::printf("%zu lines, %d failures, %d pointer positions off screen, about %.0f s\n", s.out.size(), s.failures,
                s.offscreen, s.ms / 1000.0);
    return s.failures ? 1 : 0;
}
