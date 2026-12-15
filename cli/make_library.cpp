// Builds EverCad's part library as .evc files: kitchen cabinets, countertops and appliances; bathroom fixtures;
// furnaces, water heaters, mini-split heat pumps and laundry; bedroom, living, dining and office furniture; and
// interior and exterior doors (with their jambs, casings and hardware), patio doors and garage doors.
//
//   evercad_make_library OUTPUT_DIR
//
// writes OUTPUT_DIR/<Category>/<Name>.evc. The build runs it into <build>/library, next to the program, where the
// Library panel finds it. Every part is drawn from boxes, at standard US kitchen sizes (inches below, stored in
// meters), standing where it belongs: base cabinets on the floor, wall cabinets with their bottom 54" up.
//
// Placement convention (the Library panel relies on it): the part's origin is the floor point below its BACK-LEFT
// corner; the part extends to +x (width), to -y (its front faces -y, toward the viewer in the Front view) and up.
// So the back goes against a wall drawn along the x axis.

#include "core/Document.h"
#include "io/EvcFormat.h"
#include "io/TextUtil.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr float kIn = 0.0254f;

const Color kCabinet = Color::rgb(242, 239, 232);  // painted white shaker
const Color kToeKick = Color::rgb(64, 62, 60);
const Color kPull = Color::rgb(70, 72, 76);         // dark bronze / black hardware
const Color kCounter = Color::rgb(176, 170, 160);   // light quartz
const Color kSteel = Color::rgb(198, 201, 204);     // stainless steel
const Color kDark = Color::rgb(38, 38, 40);         // glass, grates, controls
const Color kSink = Color::rgb(168, 172, 176);
Color g_front = kCabinet;  // color of doors / drawer fronts being drawn (vanities switch it)

// An axis-aligned box from (x0, y0, z0) to (x1, y1, z1), in inches. Faces point outward.
void box(Document& d, float x0, float y0, float z0, float x1, float y1, float z1, const Color& c) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    if (z0 > z1) std::swap(z0, z1);
    const Vec3 p[8] = {
        Vec3(x0, y0, z0) * kIn, Vec3(x1, y0, z0) * kIn, Vec3(x1, y1, z0) * kIn, Vec3(x0, y1, z0) * kIn,
        Vec3(x0, y0, z1) * kIn, Vec3(x1, y0, z1) * kIn, Vec3(x1, y1, z1) * kIn, Vec3(x0, y1, z1) * kIn,
    };
    const int quads[6][4] = {
        {0, 3, 2, 1},  // bottom (-z)
        {4, 5, 6, 7},  // top (+z)
        {0, 1, 5, 4},  // front (-y)
        {2, 3, 7, 6},  // back (+y)
        {0, 4, 7, 3},  // left (-x)
        {1, 2, 6, 5},  // right (+x)
    };
    for (const auto& q : quads) {
        Face f;
        for (int i : q) f.verts.push_back(p[i]);
        f.color = c;
        d.addFace(std::move(f));
    }
}

// ---------------------------------------------------------------- fronts and hardware
// A front is drawn on the plane y = yFront (its face) and is 0.75" thick, toward +y.

constexpr float kGap = 0.125f;     // reveal between fronts
constexpr float kFront = 0.75f;    // door / drawer front thickness
constexpr float kFrame = 2.25f;    // shaker stile / rail width

void barPull(Document& d, float cx, float cz, float yFront, bool vertical, float len) {
    const float t = 0.375f, stand = 1.0f;  // bar section, distance from the front
    const float h = len / 2;
    if (vertical) {
        box(d, cx - t / 2, yFront - stand - t, cz - h, cx + t / 2, yFront - stand, cz + h, kPull);
        for (float z : {cz - h + t / 2, cz + h - t / 2}) box(d, cx - t / 2, yFront - stand, z - t / 2, cx + t / 2, yFront, z + t / 2, kPull);
    } else {
        box(d, cx - h, yFront - stand - t, cz - t / 2, cx + h, yFront - stand, cz + t / 2, kPull);
        for (float x : {cx - h + t / 2, cx + h - t / 2}) box(d, x - t / 2, yFront - stand, cz - t / 2, x + t / 2, yFront, cz + t / 2, kPull);
    }
}

void slabFront(Document& d, float x0, float z0, float x1, float z1, float yFront, const Color& c = g_front) {
    box(d, x0, yFront, z0, x1, yFront + kFront, z1, c);
}

// Shaker door: frame of stiles and rails around a recessed flat panel.
void shakerFront(Document& d, float x0, float z0, float x1, float z1, float yFront) {
    const float fr = std::min(kFrame, std::min(x1 - x0, z1 - z0) / 4);
    const float yb = yFront + kFront;
    box(d, x0, yFront, z0, x0 + fr, yb, z1, g_front);                  // left stile
    box(d, x1 - fr, yFront, z0, x1, yb, z1, g_front);                  // right stile
    box(d, x0 + fr, yFront, z0, x1 - fr, yb, z0 + fr, g_front);        // bottom rail
    box(d, x0 + fr, yFront, z1 - fr, x1 - fr, yb, z1, g_front);        // top rail
    box(d, x0 + fr, yFront + 0.5f, z0 + fr, x1 - fr, yb, z1 - fr, g_front);  // panel, 1/2" back
}

void drawerFront(Document& d, float x0, float z0, float x1, float z1, float yFront, bool pull = true) {
    if (z1 - z0 > 9) shakerFront(d, x0, z0, x1, z1, yFront);
    else slabFront(d, x0, z0, x1, z1, yFront);
    if (pull) barPull(d, (x0 + x1) / 2, (z0 + z1) / 2, yFront, false, std::min(6.f, (x1 - x0) * 0.5f));
}

// A row of `n` doors between x0 and x1. Pulls sit on the meeting edges (or the free edge of a single door).
void doors(Document& d, float x0, float z0, float x1, float z1, float yFront, int n, bool pullsLow) {
    const float w = (x1 - x0 - kGap * float(n - 1)) / float(n);
    for (int i = 0; i < n; ++i) {
        const float a = x0 + float(i) * (w + kGap), b = a + w;
        shakerFront(d, a, z0, b, z1, yFront);
        const bool pullRight = n == 1 ? true : i == 0;
        const float px = pullRight ? b - 1.5f : a + 1.5f;
        const float pz = pullsLow ? z0 + 4.f : z1 - 4.f;
        barPull(d, px, pz, yFront, true, 5.f);
    }
}

// ---------------------------------------------------------------- cabinets

constexpr float kBaseH = 34.5f, kBaseD = 24.f, kToeH = 4.5f, kToeD = 3.f;
constexpr float kWallBottom = 54.f, kWallD = 12.f;

// Carcass (cabinet box without fronts) from z0 to z1, depth D including fronts; with a recessed toe kick when on
// the floor.
void carcass(Document& d, float W, float D, float z0, float z1, bool toeKick) {
    const float yFrontOfBox = -(D - kFront);
    if (toeKick) {
        box(d, 0, -(D - kToeD), 0, W, 0, kToeH, kToeKick);
        box(d, 0, yFrontOfBox, kToeH, W, 0, z1, kCabinet);
    } else {
        box(d, 0, yFrontOfBox, z0, W, 0, z1, kCabinet);
    }
}

Document baseCabinet(float W) {
    Document d;
    carcass(d, W, kBaseD, 0, kBaseH, true);
    const float y = -kBaseD, top = kBaseH - kGap, bottom = kToeH + kGap;
    const float drawerBottom = top - 6.f;
    const int nd = W >= 30 ? 2 : 1;  // drawers across
    const float dw = (W - 2 * kGap - kGap * float(nd - 1)) / float(nd);
    for (int i = 0; i < nd; ++i) {
        const float a = kGap + float(i) * (dw + kGap);
        drawerFront(d, a, drawerBottom, a + dw, top, y);
    }
    doors(d, kGap, bottom, W - kGap, drawerBottom - kGap, y, W >= 24 ? 2 : 1, false);
    return d;
}

Document drawerBase(float W) {
    Document d;
    carcass(d, W, kBaseD, 0, kBaseH, true);
    const float y = -kBaseD, top = kBaseH - kGap, bottom = kToeH + kGap;
    const float h1 = 6.f, rest = top - bottom - h1 - 2 * kGap, h2 = rest / 2;
    drawerFront(d, kGap, top - h1, W - kGap, top, y);
    drawerFront(d, kGap, top - h1 - kGap - h2, W - kGap, top - h1 - kGap, y);
    drawerFront(d, kGap, bottom, W - kGap, bottom + h2, y);
    return d;
}

Document sinkBase(float W) {
    Document d;
    carcass(d, W, kBaseD, 0, kBaseH, true);
    const float y = -kBaseD, top = kBaseH - kGap, bottom = kToeH + kGap;
    drawerFront(d, kGap, top - 6.f, W - kGap, top, y, /*pull=*/false);  // false front, tilt-out
    doors(d, kGap, bottom, W - kGap, top - 6.f - kGap, y, 2, false);
    return d;
}

Document wallCabinet(float W, float H, float D = kWallD, float zBottom = kWallBottom) {
    Document d;
    carcass(d, W, D, zBottom, zBottom + H, false);
    doors(d, kGap, zBottom + kGap, W - kGap, zBottom + H - kGap, -D, W >= 24 ? 2 : 1, true);
    return d;
}

Document tallPantry(float W, float H = 84.f) {
    Document d;
    carcass(d, W, kBaseD, 0, H, true);
    const float y = -kBaseD, split = 50.f;
    const int n = W >= 24 ? 2 : 1;
    doors(d, kGap, kToeH + kGap, W - kGap, split - kGap / 2, y, n, false);
    doors(d, kGap, split + kGap / 2, W - kGap, H - kGap, y, n, true);
    return d;
}

Document filler(float W, bool wall) {
    Document d;
    if (wall) {
        box(d, 0, -kWallD, kWallBottom, W, 0, kWallBottom + 30, kCabinet);
    } else {
        box(d, 0, -(kBaseD - kToeD), 0, W, 0, kToeH, kToeKick);
        box(d, 0, -kBaseD, kToeH, W, 0, kBaseH, kCabinet);
    }
    return d;
}

// ---------------------------------------------------------------- countertops and appliances

constexpr float kTopD = 25.5f, kTopT = 1.5f;

Document countertop(float L) {
    Document d;
    box(d, 0, -kTopD, kBaseH, L, 0, kBaseH + kTopT, kCounter);
    return d;
}

// Countertop with an undermount sink bowl and a faucet, centered.
Document sinkCountertop(float L) {
    Document d;
    const float z0 = kBaseH, z1 = kBaseH + kTopT;
    const float bw = std::min(30.f, L - 6.f), bd = 16.f;           // bowl opening
    const float bx0 = (L - bw) / 2, bx1 = bx0 + bw, by0 = -kTopD + 3.5f, by1 = by0 + bd;
    box(d, 0, -kTopD, z0, bx0, 0, z1, kCounter);                    // left of the opening
    box(d, bx1, -kTopD, z0, L, 0, z1, kCounter);                    // right
    box(d, bx0, -kTopD, z0, bx1, by0, z1, kCounter);                // front strip
    box(d, bx0, by1, z0, bx1, 0, z1, kCounter);                     // back strip
    const float t = 0.25f, depth = 9.f, zb = z0 - depth;
    box(d, bx0, by0, zb, bx1, by1, zb + t, kSink);                  // bowl bottom
    box(d, bx0, by0, zb, bx1, by0 + t, z0, kSink);                  // bowl walls
    box(d, bx0, by1 - t, zb, bx1, by1, z0, kSink);
    box(d, bx0, by0, zb, bx0 + t, by1, z0, kSink);
    box(d, bx1 - t, by0, zb, bx1, by1, z0, kSink);
    const float fx = L / 2, fy = by1 + 1.5f;                        // faucet
    box(d, fx - 1.25f, fy - 1.25f, z1, fx + 1.25f, fy + 1.25f, z1 + 1.f, kSteel);
    box(d, fx - 0.6f, fy - 0.6f, z1 + 1.f, fx + 0.6f, fy + 0.6f, z1 + 14.f, kSteel);
    box(d, fx - 0.6f, fy - 9.f, z1 + 12.8f, fx + 0.6f, fy + 0.6f, z1 + 14.f, kSteel);
    box(d, fx - 0.6f, fy - 9.f, z1 + 10.f, fx + 0.6f, fy - 7.8f, z1 + 12.8f, kSteel);
    box(d, fx + 1.8f, fy - 0.4f, z1, fx + 2.6f, fy + 0.4f, z1 + 5.f, kSteel);  // lever
    return d;
}

Document refrigerator(float W = 36.f, float H = 70.f, float D = 30.f) {
    Document d;
    const float y = -D;
    box(d, 0, y + 1.f, 0, W, 0, H, kSteel);                          // body
    const float split = 30.f;
    box(d, 0.25f, y, split + 0.25f, W / 2 - 0.125f, y + 1.f, H - 0.25f, kSteel);  // French doors
    box(d, W / 2 + 0.125f, y, split + 0.25f, W - 0.25f, y + 1.f, H - 0.25f, kSteel);
    box(d, 0.25f, y, 3.5f, W - 0.25f, y + 1.f, split - 0.25f, kSteel);              // freezer drawer
    box(d, 0, y + 1.f, 0, W, y + 3.f, 3.5f, kDark);                                 // grille
    for (float x : {W / 2 - 2.f, W / 2 + 1.25f}) {                                  // door handles
        box(d, x, y - 2.f, split + 8.f, x + 0.75f, y - 1.25f, H - 8.f, kSteel);
        for (float z : {split + 8.f, H - 8.75f}) box(d, x, y - 1.25f, z, x + 0.75f, y, z + 0.75f, kSteel);
    }
    box(d, 6.f, y - 2.f, split - 5.f, W - 6.f, y - 1.25f, split - 4.25f, kSteel);  // drawer handle
    for (float x : {6.f, W - 6.75f}) box(d, x, y - 1.25f, split - 5.f, x + 0.75f, y, split - 4.25f, kSteel);
    return d;
}

Document range(float W = 30.f) {
    Document d;
    const float D = 26.f, H = 36.f, y = -D;
    box(d, 0, y + 1.f, 0, W, 0, H - 0.5f, kSteel);                  // body
    box(d, 0, y + 1.f, H - 0.5f, W, -1.f, H, kDark);                // cooktop
    box(d, 0, -1.f, H - 0.5f, W, 0, H + 8.f, kSteel);               // backguard
    for (float gx : {0.5f, W / 2 + 0.25f})                           // two grates
        box(d, gx, y + 1.5f, H, gx + W / 2 - 0.75f, -2.f, H + 0.75f, kDark);
    for (int i = 0; i < 4; ++i) {                                    // burner caps
        const float cx = i % 2 ? W * 0.75f : W * 0.25f, cy = i < 2 ? y + 7.f : -8.f;
        box(d, cx - 1.5f, cy - 1.5f, H + 0.75f, cx + 1.5f, cy + 1.5f, H + 1.25f, kSteel);
    }
    box(d, 0.5f, y, 6.f, W - 0.5f, y + 1.f, H - 6.f, kSteel);       // oven door
    box(d, 4.f, y - 0.05f, 12.f, W - 4.f, y, H - 12.f, kDark);      // window
    box(d, 3.f, y - 2.f, H - 8.5f, W - 3.f, y - 1.25f, H - 7.75f, kSteel);  // handle
    for (float x : {3.f, W - 3.75f}) box(d, x, y - 1.25f, H - 8.5f, x + 0.75f, y, H - 7.75f, kSteel);
    box(d, 0.5f, y, 0.5f, W - 0.5f, y + 1.f, 5.5f, kSteel);         // storage drawer
    for (int i = 0; i < 5; ++i) {                                    // knobs on the front panel
        const float cx = 3.f + float(i) * (W - 6.f) / 4.f;
        box(d, cx - 0.75f, y - 1.f, H - 4.f, cx + 0.75f, y + 1.f, H - 2.5f, kDark);
    }
    return d;
}

Document dishwasher(float W = 24.f) {
    Document d;
    const float y = -kBaseD;
    box(d, 0, -(kBaseD - kToeD), 0, W, 0, kToeH, kToeKick);
    box(d, 0, y + kFront, kToeH, W, 0, kBaseH, kDark);              // tub
    box(d, kGap, y, kToeH + kGap, W - kGap, y + kFront, kBaseH - 4.f, kSteel);  // door
    box(d, kGap, y, kBaseH - 4.f + kGap, W - kGap, y + kFront, kBaseH - kGap, kSteel);  // control strip
    barPull(d, W / 2, kBaseH - 6.f, y, false, W - 6.f);
    return d;
}

Document rangeHood(float W = 30.f) {
    Document d;
    const float D = 20.f, z0 = 66.f;
    box(d, 0, -D, z0, W, 0, z0 + 6.f, kSteel);                       // canopy
    box(d, W / 2 - 6.f, -12.f, z0 + 6.f, W / 2 + 6.f, 0, 96.f, kSteel);  // chimney
    box(d, 2.f, -D + 1.f, z0 - 0.1f, W - 2.f, -2.f, z0, kDark);      // filters
    return d;
}


// ---------------------------------------------------------------- round shapes
// A prism: the convex outline `base` (inches) pushed along `e` (inches). Faces point outward.
// Lines: kAll draws every edge (a box-like part); kCaps only the outlines of the two ends (a round part: no seams
// between the flat strips of its side); kNoLines none (the caller draws the outlines it wants).
enum Lines { kAll, kCaps, kNoLines };
void line(Document& d, const Vec3& a, const Vec3& b) { d.addEdge(a * kIn, b * kIn); }
void prism(Document& d, std::vector<Vec3> base, const Vec3& e, const Color& c, Lines lines = kAll) {
    if (base.size() < 3) return;
    Vec3 n(0, 0, 0);  // Newell normal of the outline
    for (size_t i = 0; i < base.size(); ++i) {
        const Vec3& a = base[i];
        const Vec3& b = base[(i + 1) % base.size()];
        n += Vec3((a.y() - b.y()) * (a.z() + b.z()), (a.z() - b.z()) * (a.x() + b.x()), (a.x() - b.x()) * (a.y() + b.y()));
    }
    if (Vec3::dotProduct(n, e) < 0) std::reverse(base.begin(), base.end());  // counter-clockwise about e
    auto face = [&](std::vector<Vec3> pts) {
        Face f;
        for (Vec3& p : pts) f.verts.push_back(p * kIn);
        f.color = c;
        d.addFace(std::move(f), /*withBoundaryEdges=*/lines == kAll);
    };
    std::vector<Vec3> top, bottom(base.rbegin(), base.rend());
    for (const Vec3& p : base) top.push_back(p + e);
    face(bottom);
    face(top);
    for (size_t i = 0; i < base.size(); ++i) {
        const Vec3& a = base[i];
        const Vec3& b = base[(i + 1) % base.size()];
        face({a, b, b + e, a + e});
        if (lines == kCaps) {
            line(d, a, b);
            line(d, a + e, b + e);
        }
    }
}

constexpr int kSeg = 24;  // segments of a full circle
constexpr float kPi = 3.14159265f;

Vec3 onEllipse(float cx, float cy, float rx, float ry, float t, float z) { return Vec3(cx + rx * std::cos(t), cy + ry * std::sin(t), z); }

// Solid upright elliptic cylinder (rx = ry: a round one).
void ellipseSolid(Document& d, float cx, float cy, float rx, float ry, float z0, float z1, const Color& c, int seg = kSeg) {
    std::vector<Vec3> base;
    for (int i = 0; i < seg; ++i) base.push_back(onEllipse(cx, cy, rx, ry, 2 * kPi * float(i) / float(seg), z0));
    prism(d, base, Vec3(0, 0, z1 - z0), c, kCaps);
}

// Upright elliptic wall of thickness `t` (a bowl's or a tub's side), as one prism per segment.
void ellipseWall(Document& d, float cx, float cy, float rx, float ry, float t, float z0, float z1, const Color& c, int seg = kSeg) {
    for (int i = 0; i < seg; ++i) {
        const float a0 = 2 * kPi * float(i) / float(seg), a1 = 2 * kPi * float(i + 1) / float(seg);
        prism(d, {onEllipse(cx, cy, rx, ry, a0, z0), onEllipse(cx, cy, rx, ry, a1, z0), onEllipse(cx, cy, rx - t, ry - t, a1, z0),
                  onEllipse(cx, cy, rx - t, ry - t, a0, z0)},
              Vec3(0, 0, z1 - z0), c, kNoLines);
        for (float z : {z0, z1}) {  // only the rims: outer and inner circle, top and bottom
            line(d, onEllipse(cx, cy, rx, ry, a0, z), onEllipse(cx, cy, rx, ry, a1, z));
            line(d, onEllipse(cx, cy, rx - t, ry - t, a0, z), onEllipse(cx, cy, rx - t, ry - t, a1, z));
        }
    }
}

// A hollow bowl: bottom plus wall.
void bowl(Document& d, float cx, float cy, float rx, float ry, float z0, float z1, const Color& c, float t = 0.4f) {
    ellipseSolid(d, cx, cy, rx, ry, z0, z0 + t, c);
    ellipseWall(d, cx, cy, rx, ry, t, z0 + t, z1, c);
}

// A round bar between two points along x, y or z (towel bars, pipes, posts). axis: 0 = x, 1 = y, 2 = z.
void rod(Document& d, Vec3 from, float length, int axis, float r, const Color& c, int seg = 12) {
    std::vector<Vec3> base;
    for (int i = 0; i < seg; ++i) {
        const float t = 2 * kPi * float(i) / float(seg), u = r * std::cos(t), v = r * std::sin(t);
        base.push_back(axis == 0 ? from + Vec3(0, u, v) : axis == 1 ? from + Vec3(u, 0, v) : from + Vec3(u, v, 0));
    }
    Vec3 e(0, 0, 0);
    e[axis] = length;
    prism(d, base, e, c, kCaps);
}

// ---------------------------------------------------------------- bathroom
const Color kPorcelain = Color::rgb(248, 248, 245);
const Color kChrome = Color::rgb(206, 210, 214);
const Color kVanity = Color::rgb(74, 92, 112);      // slate blue shaker
const Color kVanityTop = Color::rgb(236, 234, 229); // white quartz
const Color kWater = Color::rgb(178, 208, 226);
const Color kGlass = Color::rgb(230, 241, 244);     // shower glass (drawn opaque, very pale)
const Color kMirror = Color::rgb(196, 214, 224);
const Color kMirrorFrame = Color::rgb(60, 58, 56);

constexpr float kVanityH = 34.f, kVanityD = 21.f, kVanityTopT = 1.f;

void faucet(Document& d, float x, float yBack, float z) {
    ellipseSolid(d, x, yBack, 1.1f, 1.1f, z, z + 0.6f, kChrome, 16);  // base
    rod(d, Vec3(x, yBack, z + 0.6f), 7.f, 2, 0.5f, kChrome);           // column
    rod(d, Vec3(x, yBack, z + 7.f), -5.f, 1, 0.45f, kChrome);           // spout
    box(d, x - 0.3f, yBack - 0.4f, z + 3.f, x + 3.2f, yBack + 0.4f, z + 3.6f, kChrome);  // lever
}

// Vessel sink: a round bowl on the counter, with a faucet behind it.
void vesselSink(Document& d, float cx, float cy, float z) {
    bowl(d, cx, cy, 8.f, 6.5f, z, z + 5.5f, kPorcelain);
    ellipseSolid(d, cx, cy, 0.9f, 0.9f, z + 0.41f, z + 0.45f, kChrome, 12);  // drain
    faucet(d, cx, cy + 9.f, z);
}

Document vanity(float W) {
    Document d;
    g_front = kVanity;
    const float D = kVanityD, y = -D, top = kVanityH - kGap, bottom = kToeH + kGap;
    box(d, 0, -(D - kToeD), 0, W, 0, kToeH, kToeKick);
    box(d, 0, y + kFront, kToeH, W, 0, kVanityH, kVanity);
    box(d, -0.5f, -(D + 1.f), kVanityH, W + 0.5f, 0, kVanityH + kVanityTopT, kVanityTop);  // top, 1" overhang
    const bool dbl = W >= 60;
    const float drawerW = 12.f;
    auto doorBay = [&](float x0, float x1) {
        drawerFront(d, x0, top - 5.f, x1, top, y, false);  // false front
        doors(d, x0, bottom, x1, top - 5.f - kGap, y, x1 - x0 >= 20 ? 2 : 1, false);
    };
    auto drawerBank = [&](float x0, float x1) {
        const float h = (top - bottom - 2 * kGap) / 3;
        for (int i = 0; i < 3; ++i) drawerFront(d, x0, bottom + float(i) * (h + kGap), x1, bottom + float(i) * (h + kGap) + h, y);
    };
    if (dbl) {  // doors - drawers - doors, a sink over each door bay
        const float m0 = W / 2 - drawerW / 2, m1 = W / 2 + drawerW / 2;
        doorBay(kGap, m0 - kGap / 2);
        drawerBank(m0 + kGap / 2, m1 - kGap / 2);
        doorBay(m1 + kGap / 2, W - kGap);
        for (float cx : {m0 / 2, (m1 + W) / 2}) vesselSink(d, cx, -D / 2 - 1.5f, kVanityH + kVanityTopT);
    } else if (W >= 48) {  // drawers on the left, doors on the right, sink over the doors
        drawerBank(kGap, drawerW);
        doorBay(drawerW + kGap, W - kGap);
        vesselSink(d, (drawerW + W) / 2, -D / 2 - 1.5f, kVanityH + kVanityTopT);
    } else {
        doorBay(kGap, W - kGap);
        vesselSink(d, W / 2, -D / 2 - 1.5f, kVanityH + kVanityTopT);
    }
    g_front = kCabinet;
    return d;
}

// Elongated two-piece toilet, 28.5" deep, tank against the wall.
Document toilet() {
    Document d;
    const float cx = 9.5f;  // 19" wide tank, centered
    box(d, 1.f, -8.f, 15.f, 18.f, 0, 29.f, kPorcelain);                   // tank
    box(d, 0.5f, -8.5f, 29.f, 18.5f, 0.25f, 30.f, kPorcelain);            // tank lid
    box(d, 2.f, -9.f, 26.f, 4.5f, -8.f, 26.75f, kChrome);                 // flush lever
    box(d, 3.f, -12.f, 13.f, 16.f, -8.f, 16.f, kPorcelain);               // neck from tank to bowl
    ellipseSolid(d, cx, -17.f, 4.5f, 7.f, 0, 2.f, kPorcelain);            // foot
    ellipseSolid(d, cx, -17.5f, 4.f, 6.5f, 2.f, 10.f, kPorcelain);        // pedestal
    bowl(d, cx, -19.f, 7.f, 9.5f, 9.f, 15.f, kPorcelain, 0.8f);           // bowl
    ellipseSolid(d, cx, -19.f, 5.f, 7.2f, 11.f, 11.2f, kWater);           // water
    ellipseWall(d, cx, -19.f, 7.2f, 9.8f, 2.6f, 15.f, 15.75f, kPorcelain);  // open seat ring
    return d;
}

// Alcove tub, 60 x 30 x 20", apron in front, drain end on the left.
Document alcoveTub(float L = 60.f, float D = 30.f) {
    Document d;
    const float H = 20.f, t = 3.5f, y = -D;
    box(d, 0, y, 0, L, 0, 2.f, kPorcelain);                       // base
    box(d, 0, y, 2.f, L, y + t, H, kPorcelain);                   // apron (front)
    box(d, 0, -t, 2.f, L, 0, H, kPorcelain);                      // back
    box(d, 0, y + t, 2.f, t, -t, H, kPorcelain);                  // drain end
    box(d, L - t, y + t, 2.f, L, -t, H, kPorcelain);              // far end
    ellipseSolid(d, t + 4.f, y + D / 2, 1.f, 1.f, 2.f, 2.05f, kChrome, 12);  // drain
    // spout and valve on the wall above the drain end (drawn against the wall plane y = 0 ... the tub's back)
    rod(d, Vec3(2.f, -D / 2, H + 4.f), 4.f, 0, 0.6f, kChrome);  // spout from the end wall
    ellipseSolid(d, 0.5f, -D / 2, 0.5f, 2.f, H + 12.f, H + 16.f, kChrome, 12);  // valve plate
    return d;
}

Document freestandingTub(float L = 66.f, float W = 32.f) {
    Document d;
    const float cx = L / 2, cy = -W / 2 - 3.f;
    ellipseSolid(d, cx, cy, L / 2 - 4.f, W / 2 - 4.f, 0, 2.f, kPorcelain, 32);          // plinth
    ellipseSolid(d, cx, cy, L / 2 - 2.f, W / 2 - 2.f, 2.f, 4.f, kPorcelain, 32);        // bottom
    ellipseWall(d, cx, cy, L / 2, W / 2, 1.5f, 4.f, 23.f, kPorcelain, 40);              // shell
    ellipseSolid(d, cx, cy, L / 2 - 1.5f, W / 2 - 1.5f, 4.f, 4.3f, kPorcelain, 32);     // floor of the tub
    // floor-mounted tub filler at the end
    rod(d, Vec3(L + 4.f, cy, 0), 36.f, 2, 0.7f, kChrome);
    rod(d, Vec3(L + 4.f, cy, 36.f), -7.f, 0, 0.6f, kChrome);
    return d;
}

// Shower stall W x D with a low base, glass on the open sides, head and valve on the back wall.
Document shower(float W, float D, bool cornerGlass) {
    Document d;
    const float curb = 3.f, y = -D;
    box(d, 0, y, 0, W, 0, curb, kPorcelain);                                  // base
    ellipseSolid(d, W / 2, y / 2, 1.5f, 1.5f, curb, curb + 0.05f, kChrome, 12);  // drain
    const float g = 0.4f, top = 75.f;
    box(d, 0, y, curb, W - 22.f, y + g, top, kGlass);                          // fixed front panel
    box(d, W - 22.f, y - 1.f, curb, W, y - 1.f + g, top, kGlass);              // door, in front of the panel
    box(d, W - 21.f, y - 2.5f, 38.f, W - 20.f, y - 1.f, 50.f, kChrome);       // door handle
    if (cornerGlass) box(d, W - g, y + g, curb, W, 0, top, kGlass);            // glass on the right side too
    rod(d, Vec3(W / 2, 0, 78.f), -8.f, 1, 0.45f, kChrome);                    // arm
    ellipseSolid(d, W / 2, -8.f, 4.f, 4.f, 75.5f, 77.f, kChrome, 20);        // rain head
    ellipseSolid(d, W / 2, -0.5f, 3.5f, 0.5f, 42.f, 49.f, kChrome, 16);      // valve trim
    rod(d, Vec3(W / 2, 0, 45.5f), -3.f, 1, 0.35f, kChrome);                   // valve handle
    return d;
}

Document pedestalSink() {
    Document d;
    const float cx = 11.f, cy = -9.f;
    ellipseSolid(d, cx, cy + 2.f, 3.5f, 3.f, 0, 30.f, kPorcelain);           // pedestal
    ellipseSolid(d, cx, cy, 11.f, 9.f, 30.f, 31.f, kPorcelain, 32);           // basin underside
    ellipseWall(d, cx, cy, 11.f, 9.f, 2.f, 31.f, 35.f, kPorcelain, 32);       // rim
    ellipseSolid(d, cx, cy - 1.f, 7.f, 5.5f, 31.f, 31.1f, kPorcelain, 24);    // bowl floor (seen inside)
    faucet(d, cx, -1.5f, 35.f);
    return d;
}

Document mirror(float W, float H, float zBottom = 40.f) {
    Document d;
    const float f = 1.25f;
    box(d, 0, -1.f, zBottom, W, 0, zBottom + H, kMirrorFrame);       // frame
    box(d, f, -1.1f, zBottom + f, W - f, -1.f, zBottom + H - f, kMirror);  // glass
    return d;
}

Document medicineCabinet(float W = 16.f, float H = 26.f) {
    Document d;
    const float z0 = 46.f;
    box(d, 0, -4.5f, z0, W, 0, z0 + H, kPorcelain);                       // body (surface mounted)
    box(d, 0.25f, -5.25f, z0 + 0.25f, W - 0.25f, -4.5f, z0 + H - 0.25f, kMirror);  // mirror door
    return d;
}

Document linenTower(float W = 18.f, float H = 84.f) {
    Document d;
    g_front = kVanity;
    const float D = kVanityD, y = -D;
    box(d, 0, -(D - kToeD), 0, W, 0, kToeH, kToeKick);
    box(d, 0, y + kFront, kToeH, W, 0, H, kVanity);
    const float split = 34.f;
    doors(d, kGap, kToeH + kGap, W - kGap, split - kGap / 2, y, 1, false);
    doors(d, kGap, split + kGap / 2, W - kGap, H - kGap, y, 1, true);
    g_front = kCabinet;
    return d;
}

Document overToiletCabinet(float W = 24.f, float H = 30.f) {
    Document d;
    g_front = kVanity;
    const float z0 = 56.f, D = 8.f;
    box(d, 0, -(D - kFront), z0, W, 0, z0 + H, kVanity);
    doors(d, kGap, z0 + kGap, W - kGap, z0 + H - kGap, -D, 2, true);
    g_front = kCabinet;
    return d;
}

Document towelBar(float L, float z = 48.f) {
    Document d;
    for (float x : {0.f, L - 1.5f}) box(d, x, -3.f, z - 1.f, x + 1.5f, 0, z + 1.f, kChrome);  // posts
    rod(d, Vec3(0.75f, -2.25f, z), L - 1.5f, 0, 0.4f, kChrome);
    return d;
}

Document towelRing(float z = 50.f) {
    Document d;
    box(d, 0, -2.f, z - 1.f, 2.5f, 0, z + 1.f, kChrome);
    // a ring hanging in front of the post: segments of a vertical circle in the x-z plane
    const float cx = 1.25f, cz = z - 4.5f, r = 3.5f, t = 0.35f;
    for (int i = 0; i < kSeg; ++i) {
        const float a0 = 2 * kPi * float(i) / kSeg, a1 = 2 * kPi * float(i + 1) / kSeg;
        auto pt = [&](float a, float rr) { return Vec3(cx + rr * std::cos(a), -1.5f, cz + rr * std::sin(a)); };
        prism(d, {pt(a0, r), pt(a1, r), pt(a1, r - t), pt(a0, r - t)}, Vec3(0, -t, 0), kChrome, kNoLines);
        for (float rr : {r, r - t}) line(d, pt(a0, rr), pt(a1, rr));
    }
    return d;
}

Document toiletPaperHolder(float z = 26.f) {
    Document d;
    box(d, 0, -3.f, z - 1.f, 1.5f, 0, z + 1.f, kChrome);
    rod(d, Vec3(1.5f, -2.25f, z), 5.f, 0, 0.35f, kChrome);
    rod(d, Vec3(2.f, -2.25f, z), 4.5f, 0, 2.3f, kPorcelain, 16);  // the roll
    return d;
}

Document grabBar(float L, float z = 34.f) {
    Document d;
    for (float x : {0.f, L - 3.f}) ellipseSolid(d, x + 1.5f, -0.25f, 1.5f, 0.25f, z - 1.5f, z + 1.5f, kChrome, 12);
    for (float x : {1.5f, L - 1.5f}) rod(d, Vec3(x, -0.5f, z), -2.f, 1, 0.6f, kChrome);
    rod(d, Vec3(1.5f, -3.f, z), L - 3.f, 0, 0.75f, kChrome);
    return d;
}

Document robeHook(float z = 66.f) {
    Document d;
    ellipseSolid(d, 1.f, -0.25f, 1.f, 0.25f, z - 1.f, z + 1.f, kChrome, 12);
    rod(d, Vec3(1.f, -0.5f, z), -2.5f, 1, 0.3f, kChrome);
    rod(d, Vec3(1.f, -3.f, z - 0.3f), 1.5f, 2, 0.3f, kChrome);
    return d;
}


// ---------------------------------------------------------------- HVAC, water heating and laundry
const Color kWhiteGoods = Color::rgb(240, 240, 237);  // enameled appliance white
const Color kSheetMetal = Color::rgb(176, 180, 184);  // galvanized ducts and plenums
const Color kUnitGrey = Color::rgb(132, 136, 140);    // outdoor units
const Color kCopper = Color::rgb(184, 115, 51);
const Color kBrass = Color::rgb(181, 150, 66);
const Color kConcrete = Color::rgb(170, 168, 162);
const Color kTankBlue = Color::rgb(60, 92, 140);      // water heater jacket trim

// A flat round plate facing the viewer (-y): circle in the x-z plane at y = yFace, sticking out by t toward -y.
void discFront(Document& d, float cx, float yFace, float cz, float r, float t, const Color& c, int seg = kSeg) {
    std::vector<Vec3> base;
    for (int i = 0; i < seg; ++i) {
        const float a = 2 * kPi * float(i) / float(seg);
        base.push_back(Vec3(cx + r * std::cos(a), yFace, cz + r * std::sin(a)));
    }
    prism(d, base, Vec3(0, -t, 0), c, kCaps);
}

// Upflow gas furnace, W wide, with the supply plenum on top and the flue going up.
// Cased evaporator A-coil (the indoor coil of a central AC or heat pump), W wide x 21" deep x H high, standing at
// z0 (on the floor, or on top of a furnace). Refrigerant lines leave the left side, the condensate drain the front.
void acCoilAt(Document& d, float W, float H, float z0, float D = 21.f) {
    const float y = -D;
    box(d, 0, y + 0.5f, z0, W, 0, z0 + H, kWhiteGoods);                              // cabinet
    box(d, 0.25f, y, z0 + 0.25f, W - 0.25f, y + 0.5f, z0 + H - 0.25f, kWhiteGoods);  // access panel
    for (float x : {1.5f, W - 2.f}) box(d, x, y - 0.2f, z0 + H / 2 - 0.5f, x + 0.5f, y, z0 + H / 2 + 0.5f, kSheetMetal);  // screws
    box(d, W / 2 - 3.f, y - 0.05f, z0 + H - 6.f, W / 2 + 3.f, y, z0 + H - 3.f, kSheetMetal);  // nameplate
    rod(d, Vec3(0, -8.f, z0 + H * 0.45f), -4.f, 0, 0.75f, kDark, 12);                // suction line stub (insulated)
    rod(d, Vec3(0, -12.f, z0 + H * 0.45f), -4.f, 0, 0.25f, kCopper, 8);               // liquid line stub
    rod(d, Vec3(W * 0.25f, y, z0 + 2.f), -6.f, 1, 0.45f, kPorcelain, 12);             // condensate drain (PVC)
    rod(d, Vec3(W * 0.25f, y - 6.f, z0 + 2.f), -(z0 + 2.f), 2, 0.45f, kPorcelain, 12);  // ... down to the floor drain
}

Document acCoil(float W, float H) {
    Document d;
    acCoilAt(d, W, H, 0);
    box(d, 0, -20.5f, H, W, 0, H + 1.f, kSheetMetal);  // transition collar on top
    return d;
}

// Upflow gas furnace, W wide, with the supply plenum on top and the flue going up. coilH > 0 puts a cased AC coil of
// that height between the furnace and the plenum (the flue then leaves through the right side).
Document furnace(float W, float coilH = 0.f) {
    Document d;
    const float D = 28.5f, H = 40.f, y = -D;
    box(d, 0, y + 0.5f, 0, W, 0, H, kWhiteGoods);                            // cabinet
    box(d, 0.25f, y, 18.f, W - 0.25f, y + 0.5f, H - 0.25f, kWhiteGoods);     // upper (burner) door
    box(d, 0.25f, y, 0.25f, W - 0.25f, y + 0.5f, 17.5f, kWhiteGoods);        // lower (blower) door
    for (int i = 0; i < 6; ++i) {                                             // louvers in the upper door
        const float z = 30.f + float(i) * 1.5f;
        box(d, 2.5f, y - 0.1f, z, W - 2.5f, y, z + 0.6f, kDark);
    }
    box(d, W / 2 - 1.5f, y - 0.1f, 13.f, W / 2 + 1.5f, y, 14.f, kDark);      // sight glass
    float top = H;
    if (coilH > 0.f) {
        box(d, 0, -21.f, H, W, 0, H + 0.5f, kSheetMetal);                    // adapter between furnace and coil
        acCoilAt(d, W, coilH, H + 0.5f);
        top = H + 0.5f + coilH;
        rod(d, Vec3(W, -6.f, H - 5.f), 4.f, 0, 2.f, kSheetMetal, 16);         // flue out of the right side...
        rod(d, Vec3(W + 4.f, -6.f, H - 7.f), top + 30.f - (H - 7.f), 2, 2.f, kSheetMetal, 16);  // ... and up
    } else {
        rod(d, Vec3(W - 5.f, -6.f, H), 30.f, 2, 2.f, kSheetMetal, 16);        // flue (B-vent)
    }
    box(d, 0, y + 0.5f, top, W, 0, top + 14.f, kSheetMetal);                 // supply plenum
    box(d, 2.f, y - 4.f, top + 4.f, W - 2.f, y + 0.5f, top + 12.f, kSheetMetal);  // supply trunk start, to the front
    rod(d, Vec3(-6.f, -10.f, 26.f), 6.f, 0, 0.4f, kBrass);                    // gas line into the side
    box(d, -1.f, -11.f, 25.f, 0, -9.f, 27.f, kDark);                          // shutoff valve
    return d;
}

// Tank water heater: a jacketed cylinder of the given diameter and height, standing in the back-left corner.
Document waterHeaterTank(float dia, float H, bool gas) {
    Document d;
    const float r = dia / 2, cx = r + 1.f, cy = -(r + 1.f);
    ellipseSolid(d, cx, cy, r, r, 0, H, kWhiteGoods, 32);                     // jacket
    ellipseSolid(d, cx, cy, r + 0.1f, r + 0.1f, 0, 2.f, kTankBlue, 32);       // base ring
    ellipseSolid(d, cx, cy, r + 0.1f, r + 0.1f, H - 1.5f, H, kTankBlue, 32);  // top ring
    for (float dx : {-r * 0.45f, r * 0.45f}) {                                // cold in / hot out, copper
        rod(d, Vec3(cx + dx, cy + 2.f, H), 12.f, 2, 0.45f, kCopper);
        ellipseSolid(d, cx + dx, cy + 2.f, 0.9f, 0.9f, H, H + 1.f, kBrass, 12);  // nipple
    }
    box(d, cx + r * 0.45f - 1.f, cy + 1.f, H + 6.f, cx + r * 0.45f + 1.f, cy + 3.f, H + 7.5f, kBrass);  // shutoff on cold
    // T&P relief valve on the side near the top, discharge pipe down to 6" above the floor.
    box(d, cx + r - 0.2f, cy - 1.f, H - 8.f, cx + r + 2.f, cy + 1.f, H - 6.f, kBrass);
    rod(d, Vec3(cx + r + 1.5f, cy, H - 8.f), -(H - 14.f), 2, 0.45f, kCopper);
    box(d, cx - 0.6f, cy - r - 1.5f, 6.f, cx + 0.6f, cy - r + 0.2f, 7.2f, kBrass);  // drain valve, front
    if (gas) {
        rod(d, Vec3(cx, cy, H), 18.f, 2, 1.6f, kSheetMetal, 16);              // flue
        ellipseSolid(d, cx, cy, 3.f, 3.f, H, H + 3.f, kSheetMetal, 16);       // draft hood
        box(d, cx - 3.f, cy - r - 2.5f, 10.f, cx + 3.f, cy - r + 1.f, 16.f, kDark);  // gas control valve
        rod(d, Vec3(cx + 3.f, cy - r - 1.f, 13.f), 6.f, 0, 0.4f, kBrass);     // gas line
    } else {
        box(d, cx - 2.5f, cy - r - 0.15f, H - 18.f, cx + 2.5f, cy - r + 0.5f, H - 12.f, kWhiteGoods);  // element covers
        box(d, cx - 2.5f, cy - r - 0.15f, 10.f, cx + 2.5f, cy - r + 0.5f, 16.f, kWhiteGoods);
    }
    return d;
}

// Tankless (on-demand) water heater, hung on the wall with its bottom 48" up.
Document tanklessWaterHeater() {
    Document d;
    const float W = 14.f, D = 9.f, H = 24.f, z0 = 48.f;
    box(d, 0, -D, z0, W, 0, z0 + H, kWhiteGoods);
    box(d, W / 2 - 2.5f, -D - 0.1f, z0 + H - 9.f, W / 2 + 2.5f, -D, z0 + H - 6.f, kDark);  // display
    box(d, 1.f, -D - 0.1f, z0 + 2.f, W - 1.f, -D, z0 + 2.5f, kUnitGrey);                   // badge line
    rod(d, Vec3(W / 2, -D / 2, z0 + H), 14.f, 2, 1.5f, kSheetMetal, 16);   // concentric vent, up
    const float xs[3] = {3.f, W / 2, W - 3.f};
    const Color cs[3] = {kBrass, kCopper, kCopper};                         // gas, cold, hot
    for (int i = 0; i < 3; ++i) {
        rod(d, Vec3(xs[i], -D / 2, z0), -10.f, 2, 0.45f, cs[i]);
        box(d, xs[i] - 0.9f, -D / 2 - 0.9f, z0 - 6.f, xs[i] + 0.9f, -D / 2 + 0.9f, z0 - 4.5f, kBrass);  // valves
    }
    return d;
}

// Ductless mini-split heat pump, indoor wall head. Its top is 6" below an 8 ft ceiling.
Document miniSplitHead(float W, float H = 11.f, float D = 8.5f) {
    Document d;
    const float zTop = 90.f, z0 = zTop - H;
    box(d, 0, -D + 1.f, z0 + 2.5f, W, 0, zTop, kWhiteGoods);                 // body
    box(d, 0.5f, -D, z0 + 3.f, W - 0.5f, -D + 1.f, zTop - 0.5f, kWhiteGoods);  // front panel
    box(d, 0, -D + 1.f, z0, W, -2.f, z0 + 2.5f, kWhiteGoods);                // underside
    box(d, 2.f, -D + 0.5f, z0 + 0.6f, W - 2.f, -D + 1.5f, z0 + 2.4f, kSheetMetal);  // air vane
    box(d, 1.5f, -D + 1.5f, z0 - 0.05f, W - 1.5f, -2.5f, z0, kDark);         // outlet
    box(d, W - 6.f, -D - 0.05f, z0 + 3.5f, W - 3.f, -D, z0 + 4.2f, kDark);   // display
    rod(d, Vec3(W - 3.f, -1.f, z0 + 3.f), -(z0 - 3.f), 2, 1.25f, kWhiteGoods, 12);  // line-set cover down the wall
    return d;
}

// Mini-split outdoor unit (condenser / heat pump) on a pad, fan on the left of the front.
Document miniSplitOutdoor(float W = 32.f, float H = 22.f, float D = 12.f) {
    Document d;
    const float pad = 3.f, feet = 1.5f, z0 = pad + feet;
    box(d, -2.f, -(D + 6.f), 0, W + 2.f, 2.f, pad, kConcrete);               // pad
    for (float x : {2.f, W - 4.f}) box(d, x, -D, pad, x + 2.f, 0, z0, kDark);  // feet
    box(d, 0, -D, z0, W, 0, z0 + H, kUnitGrey);                              // cabinet
    const float fr = std::min(H * 0.42f, W * 0.3f), fx = fr + 2.f, fz = z0 + H / 2;
    discFront(d, fx, -D, fz, fr, 0.3f, kDark, 32);                           // fan grille
    discFront(d, fx, -D - 0.3f, fz, fr * 0.25f, 0.4f, kUnitGrey, 16);        // hub
    box(d, W - 7.f, -D - 0.2f, z0 + 2.f, W - 1.f, -D, z0 + H - 2.f, kWhiteGoods);  // service panel
    box(d, 2.f, -D, z0 + H, W - 2.f, 0, z0 + H + 0.5f, kUnitGrey);           // top
    rod(d, Vec3(W + 0.5f, -3.f, z0 + 4.f), 8.f, 0, 0.5f, kWhiteGoods, 12);   // line set
    return d;
}

// Central air conditioner / heat pump condenser: square, fan on top, coil grille on the sides.
Document condenser(float S = 29.f, float H = 32.f) {
    Document d;
    box(d, -2.f, -(S + 2.f), 0, S + 2.f, 2.f, 3.f, kConcrete);               // pad
    box(d, 0, -S, 3.f, S, 0, 6.f, kUnitGrey);                                // base pan
    box(d, 0.5f, -S + 0.5f, 6.f, S - 0.5f, -0.5f, H - 3.f, kDark);           // coil grille
    for (float x : {0.f, S - 1.5f})                                          // corner posts
        for (float y : {-S, -1.5f}) box(d, x, y, 6.f, x + 1.5f, y + 1.5f, H - 3.f, kUnitGrey);
    box(d, 0, -S, H - 3.f, S, 0, H, kUnitGrey);                              // top
    ellipseSolid(d, S / 2, -S / 2, S * 0.38f, S * 0.38f, H, H + 0.4f, kDark, 32);  // fan guard
    ellipseSolid(d, S / 2, -S / 2, 3.f, 3.f, H + 0.4f, H + 1.5f, kUnitGrey, 16);   // motor cap
    return d;
}

// Front-load washer or dryer, 27 x 31 x 38.75".
Document frontLoader(bool dryer) {
    Document d;
    const float W = 27.f, D = 31.f, H = 38.75f, y = -D;
    box(d, 0, y + 0.5f, 0, W, 0, H, kWhiteGoods);
    box(d, 0, y, H - 6.f, W, y + 0.5f, H, kWhiteGoods);                      // control panel
    box(d, 12.f, y - 0.1f, H - 4.5f, 22.f, y, H - 1.5f, kDark);              // display
    discFront(d, 24.f, y, H - 3.f, 1.4f, 0.8f, kSheetMetal, 16);             // dial
    if (!dryer) box(d, 1.5f, y - 0.3f, H - 5.f, 9.f, y, H - 1.f, kWhiteGoods);  // detergent drawer
    box(d, 0.25f, y, 0.25f, W - 0.25f, y + 0.5f, H - 6.25f, kWhiteGoods);    // front
    const float cz = 18.f;
    discFront(d, W / 2, y, cz, 9.5f, 1.2f, kSheetMetal, 32);                 // door ring
    discFront(d, W / 2, y - 1.2f, cz, 7.f, 0.3f, dryer ? kSheetMetal : kDark, 32);  // glass
    box(d, W / 2 + 8.f, y - 2.f, cz - 2.5f, W / 2 + 9.f, y - 1.2f, cz + 2.5f, kSheetMetal);  // handle
    if (dryer) rod(d, Vec3(W / 2, -2.f, 8.f), 6.f, 1, 2.f, kSheetMetal, 16);  // vent out the back
    return d;
}

// ---------------------------------------------------------------- furniture
const Color kOak = Color::rgb(186, 146, 98);
const Color kWalnut = Color::rgb(112, 78, 54);
const Color kBlackMetal = Color::rgb(46, 46, 48);
const Color kSheet = Color::rgb(244, 242, 236);     // mattress / sheets
const Color kDuvet = Color::rgb(86, 108, 138);      // dusty blue
const Color kPillow = Color::rgb(250, 250, 248);
const Color kUpholstery = Color::rgb(128, 132, 136);  // warm grey sofa fabric
const Color kCushion = Color::rgb(142, 146, 150);
const Color kLeather = Color::rgb(104, 68, 44);
const Color kRug = Color::rgb(168, 150, 128);
const Color kScreen = Color::rgb(24, 24, 28);

// Four square legs of side s under a rectangle, inset by `in`.
void legs(Document& d, float x0, float y0, float x1, float y1, float h, float s, const Color& c, float in = 1.f) {
    for (float x : {x0 + in, x1 - in - s})
        for (float y : {y0 + in, y1 - in - s}) box(d, x, y, 0, x + s, y + s, h, c);
}

// A small knob pull on a drawer front at y = yFront.
void knob(Document& d, float cx, float cz, float yFront) { box(d, cx - 0.5f, yFront - 1.f, cz - 0.5f, cx + 0.5f, yFront, cz + 0.5f, kBlackMetal); }

// Bed with headboard against the wall (y = 0). W x L is the mattress size.
Document bed(float W, float L) {
    Document d;
    const float hb = 2.f, fr = 1.5f;                 // headboard thickness, frame rail width
    const float x0 = 0, x1 = W + 2 * fr, yH = -hb, yF = yH - L - fr;
    box(d, x0, yH, 0, x1, 0, 50.f, kWalnut);          // headboard
    box(d, x0, yF, 0, x1, yF + fr, 16.f, kWalnut);    // footboard
    box(d, x0, yF + fr, 4.f, x0 + fr, yH, 14.f, kWalnut);  // side rails
    box(d, x1 - fr, yF + fr, 4.f, x1, yH, 14.f, kWalnut);
    legs(d, x0, yF + fr, x1, yH, 4.f, 2.5f, kWalnut, 0.f);
    box(d, fr, yF + fr, 10.f, x1 - fr, yH, 12.f, kOak);  // slats / platform
    box(d, fr, yF + fr, 12.f, x1 - fr, yH, 22.f, kSheet);  // mattress
    // Duvet over the lower two thirds, hanging over the sides and the foot.
    const float yFold = yH - L * 0.33f;
    box(d, fr - 1.f, yF + fr - 1.f, 22.f, x1 - fr + 1.f, yFold, 23.5f, kDuvet);
    box(d, fr - 1.f, yF + fr - 1.f, 14.f, fr, yFold, 22.f, kDuvet);
    box(d, x1 - fr, yF + fr - 1.f, 14.f, x1 - fr + 1.f, yFold, 22.f, kDuvet);
    box(d, fr - 1.f, yFold, 22.f, x1 - fr + 1.f, yFold - 8.f, 24.f, kSheet);  // folded-back sheet
    const int n = W >= 50 ? 2 : 1;                    // pillows
    const float pw = (W - 4.f - 2.f * float(n - 1)) / float(n);
    for (int i = 0; i < n; ++i) {
        const float a = fr + 2.f + float(i) * (pw + 2.f);
        box(d, a, yH - 3.f, 22.f, a + pw, yH - 3.f - 18.f, 27.f, kPillow);
    }
    return d;
}

Document nightstand(float W = 22.f, float D = 16.f, float H = 24.f) {
    Document d;
    const float y = -D;
    legs(d, 0, y, W, 0, 6.f, 1.5f, kWalnut, 0.5f);
    box(d, 0, y + 0.75f, 6.f, W, 0, H - 1.f, kWalnut);                 // case
    box(d, -0.5f, y - 0.5f, H - 1.f, W + 0.5f, 0, H, kWalnut);         // top
    box(d, 0.5f, y, H - 7.f, W - 0.5f, y + 0.75f, H - 1.5f, kOak);     // drawer
    knob(d, W / 2, H - 4.25f, y);
    box(d, 0.5f, y + 0.5f, 7.f, W - 0.5f, y + 0.75f, H - 8.f, kWalnut);  // open shelf (back of the niche)
    return d;
}

// Dresser: `rows` rows of drawers, two across when wide.
Document dresser(float W, float H, int rows, float D = 18.f) {
    Document d;
    const float y = -D, base = 4.f;
    legs(d, 0, y, W, 0, base, 2.f, kWalnut, 0.5f);
    box(d, 0, y + 0.75f, base, W, 0, H - 1.f, kWalnut);
    box(d, -0.5f, y - 0.5f, H - 1.f, W + 0.5f, 0, H, kWalnut);
    const int across = W >= 48 ? 2 : 1;
    const float g = 0.25f, rh = (H - 1.f - base - g * float(rows + 1)) / float(rows);
    const float dw = (W - g * float(across + 1)) / float(across);
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < across; ++c) {
            const float x0 = g + float(c) * (dw + g), z0 = base + g + float(r) * (rh + g);
            box(d, x0, y, z0, x0 + dw, y + 0.75f, z0 + rh, kOak);
            for (float px : {x0 + dw * 0.25f, x0 + dw * 0.75f}) knob(d, px, z0 + rh / 2, y);
        }
    return d;
}

// Sofa / loveseat / armchair: W wide, `seats` cushions.
Document sofa(float W, int seats, const Color& fabric = kUpholstery, const Color& cushion = kCushion) {
    Document d;
    const float D = 36.f, armW = 6.f, armH = 25.f, seatH = 18.f, backH = 34.f, legH = 3.f, y = -D;
    legs(d, 0, y, W, 0, legH, 2.f, kWalnut, 1.5f);
    box(d, 0, y, legH, W, 0, seatH - 4.f, fabric);                      // base
    box(d, 0, y, legH, armW, 0, armH, fabric);                          // arms
    box(d, W - armW, y, legH, W, 0, armH, fabric);
    box(d, armW, -9.f, seatH - 4.f, W - armW, 0, backH - 6.f, fabric);  // back frame
    const float cw = (W - 2 * armW) / float(seats);
    for (int i = 0; i < seats; ++i) {
        const float a = armW + float(i) * cw + 0.15f, b = a + cw - 0.3f;
        box(d, a, y + 0.5f, seatH - 4.f, b, -9.f, seatH, cushion);              // seat cushion
        box(d, a, -15.f, seatH, b, -9.f + 0.f, backH, cushion);                 // back cushion
    }
    box(d, armW, -9.f, backH - 6.f, W - armW, -3.f, backH - 1.f, fabric);       // top of the back
    return d;
}

Document coffeeTable(float W = 48.f, float D = 24.f, float H = 18.f) {
    Document d;
    const float y = -D;
    box(d, 0, y, H - 1.5f, W, 0, H, kOak);                               // top
    legs(d, 0, y, W, 0, H - 1.5f, 2.f, kWalnut, 1.f);
    box(d, 1.f, y + 1.f, 5.f, W - 1.f, -1.f, 5.75f, kWalnut);            // lower shelf
    return d;
}

Document sideTable(float S = 22.f, float H = 24.f) {
    Document d;
    box(d, 0, -S, H - 1.f, S, 0, H, kOak);
    legs(d, 0, -S, S, 0, H - 1.f, 1.5f, kBlackMetal, 0.75f);
    box(d, 0.75f, -S + 0.75f, 8.f, S - 0.75f, -0.75f, 8.5f, kOak);
    return d;
}

Document mediaConsole(float W = 60.f, float D = 18.f, float H = 22.f) {
    Document d;
    const float y = -D;
    legs(d, 0, y, W, 0, 5.f, 1.5f, kBlackMetal, 1.f);
    box(d, 0, y + 0.75f, 5.f, W, 0, H - 1.f, kWalnut);
    box(d, -0.5f, y, H - 1.f, W + 0.5f, 0, H, kWalnut);
    const int n = 3;
    const float g = 0.25f, dw = (W - g * float(n + 1)) / float(n);
    for (int i = 0; i < n; ++i) {
        const float x0 = g + float(i) * (dw + g);
        if (i == 1) box(d, x0, y + 0.5f, 5.25f, x0 + dw, y + 0.75f, H - 1.25f, kDark);  // open middle bay
        else {
            box(d, x0, y, 5.25f, x0 + dw, y + 0.75f, H - 1.25f, kOak);
            knob(d, i == 0 ? x0 + dw - 2.f : x0 + 2.f, (5.f + H) / 2, y);
        }
    }
    return d;
}

// Flat TV on a small stand, `inches` diagonal (16:9).
Document television(float diag, float zBase = 0.f) {
    Document d;
    const float W = diag * 0.8716f, H = diag * 0.4903f, t = 1.2f;
    const float y0 = -6.f, z0 = zBase + 3.f;
    box(d, W / 2 - 8.f, y0 - 4.f, zBase, W / 2 + 8.f, y0 + 4.f, zBase + 0.5f, kBlackMetal);  // stand foot
    box(d, W / 2 - 1.5f, y0 - 0.5f, zBase + 0.5f, W / 2 + 1.5f, y0 + 0.5f, z0 + 4.f, kBlackMetal);  // neck
    box(d, 0, y0 + 0.5f, z0, W, y0 + 0.5f + t, z0 + H, kBlackMetal);     // body
    box(d, 0.3f, y0 + 0.4f, z0 + 0.3f, W - 0.3f, y0 + 0.5f, z0 + H - 0.3f, kScreen);  // screen
    return d;
}

// Bookcase W x H x D with `shelves` open spaces above a 3" kick. doorH > 0 closes the lower part with shaker doors
// (a cabinet base 3" deeper than the shelves above it).
Document bookshelf(float W = 36.f, float H = 72.f, float D = 12.f, int shelves = 5, float doorH = 0.f, const Color& wood = kOak) {
    Document d;
    const float t = 0.75f, kick = 3.f;
    const float Dl = doorH > 0.f ? D + 3.f : D;                       // depth of the lower cabinet
    if (doorH > 0.f) {                                                 // lower sides (cabinet)
        box(d, 0, -Dl, 0, t, 0, doorH, wood);
        box(d, W - t, -Dl, 0, W, 0, doorH, wood);
    }
    box(d, 0, -D, doorH, t, 0, H, wood);                               // sides
    box(d, W - t, -D, doorH, W, 0, H, wood);
    box(d, t, -0.25f, 0, W - t, 0, H, wood);                           // back
    box(d, t, -Dl, H - t, W - t, -0.25f, H, wood);                     // top
    box(d, -0.5f, -D - 0.75f, H, W + 0.5f, 0, H + 0.75f, wood);        // crown
    if (doorH > 0.f) {
        box(d, t, -Dl + 1.f, 0, W - t, -0.25f, kick, wood);            // kick
        box(d, -0.5f, -Dl - 0.5f, doorH, W + 0.5f, 0, doorH + 1.f, wood);  // counter on the cabinet
        const Color keep = g_front;
        g_front = wood;
        doors(d, kGap, kick + kGap, W - kGap, doorH - kGap, -Dl, W >= 30 ? 2 : 1, false);
        g_front = keep;
    } else {
        box(d, t, -D, 0, W - t, -0.25f, kick, wood);                   // kick
    }
    const float bottom = doorH > 0.f ? doorH + 1.f : kick;
    const float step = (H - t - bottom) / float(shelves);
    for (int i = doorH > 0.f ? 1 : 0; i < shelves; ++i) {              // shelves (the top closes the last space)
        const float z = bottom + float(i) * step;
        box(d, t, -D, z, W - t, -0.25f, z + t, wood);
    }
    // A few books on every shelf: blocks of varied height leaning on the left side.
    const Color bookColors[5] = {Color::rgb(140, 40, 40), Color::rgb(40, 70, 120), Color::rgb(200, 180, 120),
                                 Color::rgb(50, 100, 70), Color::rgb(90, 60, 100)};
    for (int i = 0; i < shelves; ++i) {
        const float z = bottom + (doorH > 0.f ? 0.f : t) + float(i) * step;
        const float space = step - t - 0.5f;
        float x = t + 0.25f;
        const int nBooks = int((W - 2 * t) * 0.35f);
        for (int b = 0; b < nBooks; ++b) {
            const float bw = 1.0f + 0.35f * float((b * 7 + i * 3) % 4);
            const float bh = std::min(space, 8.f + 1.25f * float((b * 5 + i) % 4));
            if (x + bw > W * 0.55f + float(i % 2) * W * 0.3f) break;  // leave part of each shelf empty
            box(d, x, -D + 1.5f + 0.5f * float(b % 2), z, x + bw, -0.5f, z + bh, bookColors[(b + i) % 5]);
            x += bw + 0.05f;
        }
    }
    return d;
}

Document areaRug(float W, float L) {
    Document d;
    box(d, 0, -L, 0, W, 0, 0.375f, kRug);
    box(d, 3.f, -L + 3.f, 0.375f, W - 3.f, -3.f, 0.4f, Color::rgb(140, 92, 72));  // inner border
    return d;
}

Document desk(float W, float D = 24.f, float H = 30.f) {
    Document d;
    const float y = -D, pw = 15.f;
    box(d, 0, y, H - 1.25f, W, 0, H, kOak);                              // top
    box(d, 0, y + 1.f, 0, 1.5f, 0, H - 1.25f, kWalnut);                  // left panel leg
    box(d, W - pw, y + 1.f, 0, W, 0, H - 1.25f, kWalnut);                // drawer pedestal
    for (int i = 0; i < 3; ++i) {
        const float z0 = 1.f + float(i) * 9.25f;
        box(d, W - pw + 0.25f, y + 0.25f, z0, W - 0.25f, y + 1.f, z0 + 9.f, kOak);
        knob(d, W - pw / 2, z0 + 4.5f, y + 0.25f);
    }
    box(d, 1.5f, -2.f, 12.f, W - pw, -1.f, H - 1.25f, kWalnut);          // modesty panel
    box(d, 1.5f, y + 1.f, H - 4.f, W - pw, y + 2.f, H - 1.25f, kWalnut);  // apron
    return d;
}

Document officeChair() {
    Document d;
    const float c = 13.f, cy = -13.f;                                    // 26" footprint
    for (int i = 0; i < 5; ++i) {                                        // five-star base
        const float a = 2 * kPi * float(i) / 5.f + kPi / 2;
        const float ex = c + 12.f * std::cos(a), ey = cy + 12.f * std::sin(a);
        const int steps = 6;
        for (int k = 0; k < steps; ++k) {                                // the arm as a row of small blocks
            const float t0 = float(k) / steps, t1 = float(k + 1) / steps;
            const float x0 = c + (ex - c) * t0, y0 = cy + (ey - cy) * t0, x1 = c + (ex - c) * t1, y1 = cy + (ey - cy) * t1;
            box(d, std::min(x0, x1) - 0.8f, std::min(y0, y1) - 0.8f, 2.f, std::max(x0, x1) + 0.8f, std::max(y0, y1) + 0.8f, 3.5f, kBlackMetal);
        }
        ellipseSolid(d, ex, ey, 1.f, 1.f, 0, 2.f, kDark, 12);              // caster
    }
    rod(d, Vec3(c, cy, 3.5f), 12.f, 2, 1.f, kSheetMetal, 12);            // gas lift
    box(d, c - 9.5f, cy - 9.5f, 15.5f, c + 9.5f, cy + 9.f, 18.5f, kDark);  // seat
    box(d, c - 1.5f, cy + 8.f, 16.f, c + 1.5f, cy + 10.f, 24.f, kBlackMetal);  // back spine
    box(d, c - 9.f, cy + 9.f, 22.f, c + 9.f, cy + 11.5f, 40.f, kDark);   // back
    for (float x : {c - 11.f, c + 9.5f}) {                               // arms
        box(d, x, cy - 2.f, 18.5f, x + 1.5f, cy, 26.f, kBlackMetal);
        box(d, x - 0.5f, cy - 7.f, 26.f, x + 2.f, cy + 3.f, 27.f, kDark);
    }
    return d;
}

Document diningTable(float W, float D, float H = 30.f) {
    Document d;
    box(d, 0, -D, H - 1.5f, W, 0, H, kOak);
    legs(d, 0, -D, W, 0, H - 1.5f, 3.f, kWalnut, 2.f);
    box(d, 2.f, -D + 2.f, H - 5.f, W - 2.f, -D + 3.f, H - 1.5f, kWalnut);  // aprons
    box(d, 2.f, -3.f, H - 5.f, W - 2.f, -2.f, H - 1.5f, kWalnut);
    box(d, 2.f, -D + 3.f, H - 5.f, 3.f, -3.f, H - 1.5f, kWalnut);
    box(d, W - 3.f, -D + 3.f, H - 5.f, W - 2.f, -3.f, H - 1.5f, kWalnut);
    return d;
}

Document roundTable(float dia, float H = 30.f) {
    Document d;
    const float r = dia / 2;
    ellipseSolid(d, r, -r, r, r, H - 1.5f, H, kOak, 40);                 // top
    ellipseSolid(d, r, -r, 3.f, 3.f, 3.f, H - 1.5f, kWalnut, 16);         // pedestal
    ellipseSolid(d, r, -r, r * 0.45f, r * 0.45f, 0, 3.f, kWalnut, 24);    // foot
    return d;
}

Document diningChair() {
    Document d;
    const float W = 18.f, D = 20.f, seat = 18.f;
    legs(d, 0, -D, W, 0, seat - 1.5f, 1.5f, kWalnut, 0.5f);
    box(d, 0, -D, seat - 1.5f, W, 0, seat, kOak);                         // seat
    for (float x : {0.5f, W - 2.f}) box(d, x, -2.f, seat, x + 1.5f, -0.5f, 34.f, kWalnut);  // back posts
    for (float z : {24.f, 29.f, 32.f}) box(d, 2.f, -1.75f, z, W - 2.f, -0.75f, z + 2.f, kWalnut);  // back slats
    return d;
}


// ---------------------------------------------------------------- fireplaces and stoves
const Color kBrick = Color::rgb(152, 74, 58);
const Color kStone = Color::rgb(124, 121, 116);
const Color kSoot = Color::rgb(36, 33, 31);
const Color kFlame = Color::rgb(236, 128, 40);
const Color kEmber = Color::rgb(250, 196, 80);

// Logs burning on a grate inside a firebox opening from x0 to x1, floor at z, front at yFront (toward -y).
void logFire(Document& d, float x0, float x1, float yFront, float z) {
    const float len = x1 - x0 - 8.f;
    for (float yy : {yFront + 5.f, yFront + 10.f}) rod(d, Vec3(x0 + 4.f, yy, z + 3.f), len, 0, 0.35f, kSoot, 8);  // grate bars
    for (float x : {x0 + 5.f, x1 - 6.f}) box(d, x, yFront + 4.f, z, x + 1.f, yFront + 11.f, z + 3.f, kSoot);     // grate legs
    rod(d, Vec3(x0 + 5.f, yFront + 7.f, z + 5.5f), len - 2.f, 0, 2.5f, kWalnut, 10);                            // logs
    rod(d, Vec3(x0 + 7.f, yFront + 11.f, z + 9.f), len - 6.f, 0, 2.2f, kWalnut, 10);
    box(d, x0 + 9.f, yFront + 6.f, z + 7.5f, x1 - 9.f, yFront + 9.f, z + 13.f, kFlame);                         // flames
    box(d, x0 + 13.f, yFront + 7.f, z + 13.f, x1 - 13.f, yFront + 8.5f, z + 17.f, kEmber);
}

// Masonry fireplace on a chimney breast W wide and 22" deep, up to a 96" ceiling: firebox opening ow x oh with logs,
// stone hearth in front, wood mantel shelf at 54". stone = stone face instead of brick.
Document masonryFireplace(float W, float ow, float oh, bool stone) {
    Document d;
    const Color face = stone ? kStone : kBrick;
    const float Db = 22.f, fd = 18.f, top = 96.f, hz = 2.f;  // breast depth, firebox depth, ceiling, firebox floor
    const float ox0 = (W - ow) / 2, ox1 = ox0 + ow, y = -Db;
    box(d, 0, y, 0, ox0, 0, top, face);                         // left of the opening
    box(d, ox1, y, 0, W, 0, top, face);                         // right
    box(d, ox0, y, hz + oh, ox1, 0, top, face);                 // above
    box(d, ox0, y, 0, ox1, 0, hz, face);                        // under the firebox floor
    box(d, ox0, y + fd, hz, ox1, 0, hz + oh, face);             // behind the firebox
    box(d, ox0, y, hz, ox1, y + fd, hz + 0.1f, kSoot);          // firebox: floor, back, sides, top (soot lining)
    box(d, ox0, y + fd - 0.3f, hz, ox1, y + fd, hz + oh, kSoot);
    box(d, ox0, y, hz, ox0 + 0.3f, y + fd, hz + oh, kSoot);
    box(d, ox1 - 0.3f, y, hz, ox1, y + fd, hz + oh, kSoot);
    box(d, ox0, y, hz + oh - 0.3f, ox1, y + fd, hz + oh, kSoot);
    logFire(d, ox0, ox1, y, hz + 0.1f);
    const float hw = std::min(W, ow + 24.f);                    // hearth: 20" in front, 12" past each side
    box(d, (W - hw) / 2, y - 20.f, 0, (W + hw) / 2, y, hz, kStone);
    box(d, ox0 - 8.f, y - 9.f, 54.f, ox1 + 8.f, y, 56.5f, kWalnut);  // mantel shelf
    for (float x : {ox0 - 7.f, ox1 + 4.f})                      // corbels under it
        box(d, x, y - 4.f, 48.f, x + 3.f, y, 54.f, kWalnut);
    return d;
}

// Linear electric fireplace, hung on the wall with its bottom at z0.
Document electricFireplace(float W, float H = 20.f, float z0 = 36.f) {
    Document d;
    const float D = 6.f;
    box(d, 0, -D + 0.5f, z0, W, 0, z0 + H, kSoot);                               // body
    box(d, 0, -D, z0, W, -D + 0.5f, z0 + H, kBlackMetal);                        // frame
    box(d, 1.5f, -D - 0.05f, z0 + 1.5f, W - 1.5f, -D, z0 + H - 3.f, kScreen);    // glass
    box(d, 4.f, -D - 0.1f, z0 + 3.f, W - 4.f, -D - 0.05f, z0 + 5.f, kEmber);    // ember bed
    for (int i = 0; i < 6; ++i) {                                                 // flame tongues
        const float x = 6.f + float(i) * (W - 12.f) / 5.f;
        box(d, x - 1.f, -D - 0.1f, z0 + 5.f, x + 1.f, -D - 0.05f, z0 + 8.f + float((i * 3) % 4), kFlame);
    }
    box(d, 2.f, -D - 0.1f, z0 + H - 2.5f, W - 2.f, -D - 0.05f, z0 + H - 1.f, kDark);  // heater grille
    return d;
}

// Freestanding wood stove on a hearth pad, with its stove pipe going up to the ceiling.
Document woodStove() {
    Document d;
    const float W = 24.f, D = 20.f, x0 = 12.f, y0 = -(D + 12.f), legH = 8.f, H = 22.f;
    box(d, 0, -(D + 30.f), 0, W + 24.f, 0, 1.f, kStone);                       // hearth pad
    for (float x : {x0 + 1.f, x0 + W - 3.f})
        for (float yy : {y0 + 1.f, y0 + D - 3.f}) box(d, x, yy, 1.f, x + 2.f, yy + 2.f, legH, kBlackMetal);  // legs
    box(d, x0, y0, legH, x0 + W, y0 + D, legH + H, kBlackMetal);               // body
    box(d, x0 - 0.5f, y0 - 0.5f, legH + H, x0 + W + 0.5f, y0 + D + 0.5f, legH + H + 1.f, kBlackMetal);  // top plate
    box(d, x0 + 3.f, y0 - 0.5f, legH + 3.f, x0 + W - 3.f, y0, legH + H - 3.f, kSoot);  // door
    box(d, x0 + 5.f, y0 - 0.6f, legH + 5.f, x0 + W - 5.f, y0 - 0.5f, legH + H - 5.f, kFlame);  // fire behind the glass
    box(d, x0 + W - 5.f, y0 - 2.5f, legH + 10.f, x0 + W - 4.f, y0 - 0.5f, legH + 12.f, kChrome);  // handle
    rod(d, Vec3(x0 + W / 2, y0 + D / 2, legH + H + 1.f), 96.f - (legH + H + 1.f), 2, 3.f, kBlackMetal, 16);  // stove pipe
    return d;
}

// ---------------------------------------------------------------- doors
// A door unit stands in its wall opening. The jamb spans the wall from y = 0 (the back face of the wall, under the
// origin, like a cabinet's back) to y = -T (the front face); the casings lap onto both wall faces, and x = 0 is the
// outer edge of the left casing. Interior units are for a 2x4 wall with drywall (4-1/2"), exterior units for a 2x6
// wall with sheathing and drywall (6-1/2"); an exterior door's outside is the front (-y) and it swings in, to the
// back. Leaves are drawn closed.

const Color kTrim = Color::rgb(246, 245, 240);       // painted jambs and casings
const Color kDoorWhite = Color::rgb(240, 238, 232);
const Color kDoorNavy = Color::rgb(44, 62, 84);
const Color kDoorRed = Color::rgb(128, 36, 34);
const Color kDoorGlass = Color::rgb(176, 202, 214);
const Color kThreshold = Color::rgb(196, 190, 176);  // aluminum and oak sill
const Color kNickel = Color::rgb(170, 172, 170);     // satin nickel hardware
const Color kBarnWood = Color::rgb(150, 112, 76);

constexpr float kCasingW = 2.5f, kCasingT = 0.625f, kReveal = 0.25f, kDoorGap = 0.125f;
constexpr float kIntWall = 4.5f, kExtWall = 6.5f;
constexpr float kXj0 = kCasingW + kReveal;  // x of the left jamb's inner face

enum class Fill { Panel, Glass };
// A row of openings in a leaf, from z0 to z1 above the leaf's bottom: `cols` side by side, each glass opening
// divided by grilles into gx x gy panes.
struct Band {
    float z0, z1;
    int cols;
    Fill fill;
    int gx = 1, gy = 1;
};

// A door leaf from (x0, z0) to (x1, z1), between y = yA (front face) and yB (back face): stiles and rails around
// the openings of `bands` (bottom to top); raised from flat stock when there are none (a flush door).
void leaf(Document& d, float x0, float z0, float x1, float z1, float yA, float yB, float stile,
          const std::vector<Band>& bands, const Color& c) {
    if (bands.empty()) {
        box(d, x0, yA, z0, x1, yB, z1, c);
        return;
    }
    box(d, x0, yA, z0, x0 + stile, yB, z1, c);  // stiles
    box(d, x1 - stile, yA, z0, x1, yB, z1, c);
    const float xi0 = x0 + stile, xi1 = x1 - stile, ym = (yA + yB) / 2;
    float z = z0;
    for (const Band& b : bands) {
        const float bz0 = z0 + b.z0, bz1 = z0 + b.z1;
        if (bz0 > z) box(d, xi0, yA, z, xi1, yB, bz0, c);  // the rail below
        const float cw = (xi1 - xi0 - stile * float(b.cols - 1)) / float(b.cols);
        for (int i = 0; i < b.cols; ++i) {
            const float a = xi0 + float(i) * (cw + stile), e = a + cw;
            if (i + 1 < b.cols) box(d, e, yA, bz0, e + stile, yB, bz1, c);  // mullion
            if (b.fill == Fill::Panel) {
                box(d, a, yA + 0.375f, bz0, e, yB - 0.375f, bz1, c);  // panel, recessed on both faces
                continue;
            }
            box(d, a, ym - 0.125f, bz0, e, ym + 0.125f, bz1, kDoorGlass);
            // grilles on both faces of the glass: vertical bars, then horizontal ones between them
            const float mw = 0.75f;
            std::vector<float> xs{a};
            for (int k = 1; k < b.gx; ++k) {
                const float x = a + (e - a) * float(k) / float(b.gx);
                box(d, x - mw / 2, yA + 0.25f, bz0, x + mw / 2, ym - 0.125f, bz1, c);
                box(d, x - mw / 2, ym + 0.125f, bz0, x + mw / 2, yB - 0.25f, bz1, c);
                xs.push_back(x - mw / 2);
                xs.push_back(x + mw / 2);
            }
            xs.push_back(e);
            for (int k = 1; k < b.gy; ++k) {
                const float zz = bz0 + (bz1 - bz0) * float(k) / float(b.gy);
                for (size_t s = 0; s + 1 < xs.size(); s += 2) {
                    box(d, xs[s], yA + 0.25f, zz - mw / 2, xs[s + 1], ym - 0.125f, zz + mw / 2, c);
                    box(d, xs[s], ym + 0.125f, zz - mw / 2, xs[s + 1], yB - 0.25f, zz + mw / 2, c);
                }
            }
        }
        z = bz1;
    }
    if (z < z1) box(d, xi0, yA, z, xi1, yB, z1, c);  // top rail
}

// Jambs, head jamb, casings on both faces (brick mould outside on an exterior unit) and a sill sillH high, for an
// opening OW wide from x = kXj0 whose head jamb's underside is at zh.
void doorFrame(Document& d, float OW, float zh, float T, bool exterior, float sillH, float jt = 0.75f) {
    const float x0 = kXj0, x1 = kXj0 + OW;
    box(d, x0 - jt, -T, 0, x0, 0, zh, kTrim);  // jamb legs
    box(d, x1, -T, 0, x1 + jt, 0, zh, kTrim);
    box(d, x0 - jt, -T, zh, x1 + jt, 0, zh + jt, kTrim);  // head jamb
    if (sillH > 0) box(d, x0, -T - 1.f, 0, x1, 0, sillH, kThreshold);
    auto casing = [&](float y0, float y1, float w) {
        box(d, x0 - kReveal - w, y0, 0, x0 - kReveal, y1, zh + kReveal, kTrim);
        box(d, x1 + kReveal, y0, 0, x1 + kReveal + w, y1, zh + kReveal, kTrim);
        box(d, x0 - kReveal - w, y0, zh + kReveal, x1 + kReveal + w, y1, zh + kReveal + w, kTrim);
    };
    casing(0, kCasingT, kCasingW);  // inside (back)
    if (exterior) casing(-T - 1.25f, -T, 2.f);
    else casing(-T - kCasingT, -T, kCasingW);
}

// Stops (7/16" x 1-1/4") around the part of an opening from xa to xb, in front of leaves whose front face is at
// y = yLeaf: on the left and right jambs (or posts) when asked, and under the head.
void doorStops(Document& d, float xa, float xb, float zb, float zh, float yLeaf, bool left, bool right) {
    const float s = 0.4375f, w = 1.25f;
    if (left) box(d, xa, yLeaf - w, zb, xa + s, yLeaf, zh - s, kTrim);
    if (right) box(d, xb - s, yLeaf - w, zb, xb, yLeaf, zh - s, kTrim);
    box(d, xa, yLeaf - w, zh - s, xb, yLeaf, zh, kTrim);
}

// Three hinge knuckles on the back (swing) side, at the hinge edge x of a leaf from zb, H high.
void hinges(Document& d, float x, float zb, float H) {
    for (float z : {zb + 7.f, zb + H / 2 - 2.f, zb + H - 11.f}) rod(d, Vec3(x, 0.3f, z), 4.f, 2, 0.25f, kNickel, 8);
}

// Lever handles on both faces of a leaf (front face yA, back face yB) at x, z; the levers point to dir (+1 = +x).
void lever(Document& d, float x, float z, float yA, float yB, float dir) {
    box(d, x - 1.f, yA - 0.375f, z - 1.f, x + 1.f, yA, z + 1.f, kNickel);  // roses
    box(d, x - 1.f, yB, z - 1.f, x + 1.f, yB + 0.375f, z + 1.f, kNickel);
    rod(d, Vec3(x, yA - 2.f, z), 1.625f, 1, 0.3f, kNickel, 8);  // necks
    rod(d, Vec3(x, yB + 0.375f, z), 1.625f, 1, 0.3f, kNickel, 8);
    box(d, x - dir * 0.5f, yA - 2.6f, z - 0.3f, x + dir * 4.5f, yA - 2.f, z + 0.3f, kNickel);  // levers
    box(d, x - dir * 0.5f, yB + 2.f, z - 0.3f, x + dir * 4.5f, yB + 2.6f, z + 0.3f, kNickel);
}

// A deadbolt above a lever: key cylinder outside (front), thumb turn inside.
void deadbolt(Document& d, float x, float z, float yA, float yB) {
    box(d, x - 1.1f, yA - 0.375f, z - 1.1f, x + 1.1f, yA, z + 1.1f, kNickel);
    rod(d, Vec3(x, yA - 0.75f, z), 0.375f, 1, 0.55f, kNickel, 12);
    box(d, x - 1.1f, yB, z - 1.1f, x + 1.1f, yB + 0.375f, z + 1.1f, kNickel);
    box(d, x - 0.2f, yB + 0.375f, z - 0.6f, x + 0.2f, yB + 1.f, z + 0.6f, kNickel);
}

// A round knob on the front face of a leaf (bifold doors).
void doorKnob(Document& d, float x, float z, float yA) {
    rod(d, Vec3(x, yA - 1.f, z), 1.f, 1, 0.6f, kNickel, 12);
}

enum class Hardware { Lever, LeverDeadbolt, Knob };

// Leaf styles for an 80" leaf (bands are measured up from the leaf's bottom).
const std::vector<Band> kFlush{};
const std::vector<Band> kShaker2{{9, 32, 1, Fill::Panel}, {40, 75.5f, 1, Fill::Panel}};
const std::vector<Band> kSixPanel{{9, 32, 2, Fill::Panel}, {40, 61, 2, Fill::Panel}, {65.5f, 75.5f, 2, Fill::Panel}};
const std::vector<Band> kFrench15{{9, 75, 1, Fill::Glass, 3, 5}};
const std::vector<Band> kFullLite{{9, 75, 1, Fill::Glass}};
const std::vector<Band> kHalfLite{{9, 32, 2, Fill::Panel}, {40, 75, 1, Fill::Glass}};
const std::vector<Band> kCraftsman{{9, 46, 2, Fill::Panel}, {52, 75, 1, Fill::Glass, 3, 1}};

// A hinged door unit: `leaves` leaves LW wide (2 = a pair meeting in the middle; with knobs, 2 or 4 bifold
// panels), fixed glass sidelites SW wide on both sides when SW > 0, in its frame.
Document doorUnit(float LW, int leaves, const std::vector<Band>& bands, float stile, const Color& c, bool exterior,
                  Hardware hw = Hardware::Lever, float SW = 0.f, float LH = 80.f) {
    Document d;
    const bool bifold = hw == Hardware::Knob;
    const float T = exterior ? kExtWall : kIntWall;
    const float LT = exterior ? 1.75f : bifold ? 1.125f : 1.375f;  // leaf thickness
    const float sill = exterior ? 1.f : 0.f, zb = exterior ? sill + 0.25f : 0.5f, zh = zb + LH + kDoorGap;
    const float post = 1.5f;
    float x = kXj0;
    auto sidelite = [&] {
        leaf(d, x + kDoorGap, zb, x + kDoorGap + SW, zb + LH, -LT, 0, 3.f, {{9, LH - 4.f, 1, Fill::Glass}}, c);
        doorStops(d, x, x + 2 * kDoorGap + SW, sill, zh, -LT, true, true);
        x += 2 * kDoorGap + SW;
    };
    if (SW > 0) {
        sidelite();
        box(d, x, -T, sill, x + post, 0, zh, kTrim);  // mullion post
        x += post;
    }
    const float lx0 = x;
    x += kDoorGap;
    for (int i = 0; i < leaves; ++i) {
        const float a = x, b = x + LW;
        leaf(d, a, zb, b, zb + LH, -LT, 0, stile, bands, c);
        if (bifold) {
            // knobs on the leading panels, near the edge that opens
            const bool lead = leaves == 2 ? i == 1 : (i == 1 || i == 2);
            if (lead) doorKnob(d, (leaves == 2 || i == 1) ? b - 1.5f : a + 1.5f, 36.f, -LT);
        } else {
            const bool hingeLeft = leaves == 1 || i == 0;
            hinges(d, hingeLeft ? a - kDoorGap / 2 : b + kDoorGap / 2, zb, LH);
            const float lx = hingeLeft ? b - 2.375f : a + 2.375f, dir = hingeLeft ? -1.f : 1.f;
            lever(d, lx, 36.f, -LT, 0, dir);
            if (hw == Hardware::LeverDeadbolt && i == 0) deadbolt(d, lx, 42.f, -LT, 0);
        }
        x = b + kDoorGap;
    }
    const float lx1 = x;
    if (!bifold) doorStops(d, lx0, lx1, sill, zh, -LT, true, true);
    if (SW > 0) {
        box(d, x, -T, sill, x + post, 0, zh, kTrim);
        x += post;
        sidelite();
    }
    doorFrame(d, x - kXj0, zh, T, exterior, sill);
    return d;
}

// Sliding glass patio door, W wide overall: the left panel slides (inside track), the right one is fixed (outside).
Document patioSlider(float W, float H = 80.f) {
    Document d;
    const float T = kExtWall, jt = 1.f, sill = 1.5f;
    const float OW = W - 2 * jt, zh = H - jt, x0 = kXj0, x1 = kXj0 + OW;
    const float pw = (OW + 2.f) / 2;  // the panels overlap 2" in the middle
    const float zb = sill + 0.25f, zt = zh - 0.25f;
    const std::vector<Band> glass{{4, zt - zb - 3.f, 1, Fill::Glass}};
    leaf(d, x0, zb, x0 + pw, zt, -1.75f, -0.25f, 3.f, glass, kTrim);  // sliding panel (inside)
    leaf(d, x1 - pw, zb, x1, zt, -3.75f, -2.25f, 3.f, glass, kTrim);  // fixed panel (outside)
    // pull handles on the sliding panel, both faces, near the jamb
    for (float s : {-1.f, 1.f}) {
        const float yf = s < 0 ? -1.75f : -0.25f;
        const float ya = yf + s * 0.5f, yb2 = yf + s * 1.f;
        box(d, x0 + 1.5f, std::min(yf, ya), 34.f, x0 + 2.25f, std::max(yf, ya), 35.f, kNickel);
        box(d, x0 + 1.5f, std::min(yf, ya), 45.f, x0 + 2.25f, std::max(yf, ya), 46.f, kNickel);
        box(d, x0 + 1.5f, std::min(ya, yb2), 34.f, x0 + 2.25f, std::max(ya, yb2), 46.f, kNickel);
    }
    doorFrame(d, OW, zh, T, true, sill, jt);
    return d;
}

// Sliding barn door over a cased opening OW wide x 82" in an interior wall: a plank door hung 1-3/8" off the front
// wall face from rollers on a flat track that runs to the right, twice the door's width.
Document barnDoor(float OW) {
    Document d;
    const float T = kIntWall, zh = 82.f;
    doorFrame(d, OW, zh, T, false, 0);
    const float DW = OW + 2 * (kCasingW + kReveal) + 1.f, dx0 = -0.5f;
    const float top = zh + kReveal + kCasingW + 1.f, bottom = 0.5f;
    const float yb = -T - kCasingT - 0.75f;  // the door's back face
    // planks, with a 1/8" gap between them
    const int n = std::max(3, int(std::lround(DW / 7.f)));
    const float pw = DW / float(n);
    for (int i = 0; i < n; ++i)
        box(d, dx0 + float(i) * pw, yb - 1.f, bottom, dx0 + float(i + 1) * pw - (i + 1 < n ? 0.125f : 0.f), yb, top, kBarnWood);
    for (float z : {bottom + 6.f, (bottom + top) / 2, top - 6.f})  // rails across the front
        box(d, dx0, yb - 1.75f, z - 2.75f, dx0 + DW, yb - 1.f, z + 2.75f, kBarnWood);
    barPull(d, dx0 + DW - 7.f, (bottom + top) / 2, yb - 1.75f, false, 8.f);  // pull on the middle rail
    box(d, dx0 + DW - 4.5f, yb, 37.f, dx0 + DW - 3.5f, yb + 0.25f, 43.f, kBlackMetal);  // flush pull, back face
    // the track, on spacers from a mounting board on the wall
    const float t0 = top + 1.f, t1 = t0 + 1.5f, ty0 = yb - 1.25f, ty1 = yb - 0.75f;
    const float L0 = dx0 - 1.f, L1 = dx0 + 2 * DW + 1.f;
    box(d, L0, -T - 0.75f, top - 1.f, L1, -T, t1 + 4.5f, kBarnWood);  // mounting board
    box(d, L0, ty0, t0, L1, ty1, t1, kBlackMetal);                     // track
    for (float x = L0 + 2.f; x < L1 - 1.f; x += 16.f) box(d, x, ty1, t0 + 0.25f, x + 1.f, -T - 0.75f, t1 - 0.25f, kBlackMetal);
    // two hangers: a strap down the door's front and a wheel riding on the track
    for (float cx : {dx0 + 8.f, dx0 + DW - 8.f}) {
        box(d, cx - 0.75f, yb - 2.f, top - 10.f, cx + 0.75f, yb - 1.75f, t1 + 2.f, kBlackMetal);
        rod(d, Vec3(cx, ty0, t1 + 1.5f), ty1 - ty0, 1, 1.5f, kBlackMetal, 16);   // wheel
        rod(d, Vec3(cx, yb - 1.75f, t1 + 1.5f), ty0 - (yb - 1.75f), 1, 0.3f, kBlackMetal, 8);  // axle
    }
    return d;
}

// Sectional overhead garage door W wide x H high, in a 2x6 wall: trimmed opening with brick mould outside, the
// door behind the opening (inside), its tracks and the torsion spring tube.
Document garageDoor(float W, float H = 84.f) {
    Document d;
    const float T = kExtWall, x0 = kXj0, x1 = kXj0 + W, jt = 0.75f;
    box(d, x0 - jt, -T, 0, x0, 0, H, kTrim);  // trim jambs and head
    box(d, x1, -T, 0, x1 + jt, 0, H, kTrim);
    box(d, x0 - jt, -T, H, x1 + jt, 0, H + jt, kTrim);
    box(d, x0 - kReveal - 2.f, -T - 1.25f, 0, x0 - kReveal, -T, H + kReveal, kTrim);  // brick mould
    box(d, x1 + kReveal, -T - 1.25f, 0, x1 + kReveal + 2.f, -T, H + kReveal, kTrim);
    box(d, x0 - kReveal - 2.f, -T - 1.25f, H + kReveal, x1 + kReveal + 2.f, -T, H + kReveal + 2.f, kTrim);
    // four sections, each with a row of raised panels facing out
    const float dx0 = x0 - 1.5f, dx1 = x1 + 1.5f, sh = (H + 1.5f) / 4;
    const int cols = W >= 144 ? 8 : 4;
    const float m = 3.f, gap = 3.f, pw = (dx1 - dx0 - 2 * m - gap * float(cols - 1)) / float(cols);
    for (int s = 0; s < 4; ++s) {
        const float z0 = float(s) * sh, z1 = z0 + sh;
        box(d, dx0, 0.5f, z0, dx1, 2.5f, z1, kDoorWhite);
        for (int i = 0; i < cols; ++i) {
            const float a = dx0 + m + float(i) * (pw + gap);
            box(d, a, 0.25f, z0 + 3.f, a + pw, 0.5f, z1 - 3.f, kDoorWhite);
        }
    }
    // tracks: up each side, then back under the ceiling; the spring tube across the top
    const float back = H + 18.f;
    for (float tx : {dx0 - 2.f, dx1}) {
        box(d, tx, 0.5f, 0, tx + 2.f, 3.5f, H + 2.f, kSheetMetal);
        box(d, tx, 0.5f, H + 2.f, tx + 2.f, back, H + 3.5f, kSheetMetal);
    }
    rod(d, Vec3(dx0 - 2.f, 3.f, H + 12.f), dx1 - dx0 + 4.f, 0, 1.f, kSheetMetal, 12);
    box(d, (dx0 + dx1) / 2 - 3.f, -0.25f, 6.f, (dx0 + dx1) / 2 + 3.f, 0.25f, 7.f, kNickel);  // lift handle, outside
    return d;
}

std::string inches(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%g in", double(v));
    return b;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: evercad_make_library OUTPUT_DIR\n");
        return 2;
    }
    namespace fs = std::filesystem;
    const fs::path root = textutil::pathFromUtf8(argv[1]);
    EvcFormat msk;
    int count = 0, failed = 0;
    auto save = [&](const std::string& category, const std::string& name, const Document& d) {
        const fs::path dir = root / textutil::pathFromUtf8(category);
        std::error_code ec;
        fs::create_directories(dir, ec);
        std::string err;
        if (msk.exportFile((dir / textutil::pathFromUtf8(name + ".evc")).u8string(), d, err)) ++count;
        else std::fprintf(stderr, "%s: %s\n", name.c_str(), err.c_str()), ++failed;
    };

    const std::string base = "Kitchen - base cabinets", wall = "Kitchen - wall cabinets", tall = "Kitchen - tall cabinets",
                      tops = "Kitchen - countertops", appl = "Kitchen - appliances";
    for (float w : {9.f, 12.f, 15.f, 18.f, 21.f, 24.f, 27.f, 30.f, 33.f, 36.f, 42.f})
        save(base, "Base cabinet " + inches(w), baseCabinet(w));
    for (float w : {12.f, 15.f, 18.f, 24.f, 30.f, 36.f}) save(base, "Drawer base " + inches(w), drawerBase(w));
    for (float w : {30.f, 33.f, 36.f}) save(base, "Sink base " + inches(w), sinkBase(w));
    save(base, "Base filler 3 in", filler(3, false));

    for (float h : {30.f, 36.f, 42.f})
        for (float w : {9.f, 12.f, 15.f, 18.f, 21.f, 24.f, 27.f, 30.f, 33.f, 36.f})
            save(wall, "Wall cabinet " + inches(w) + " x " + inches(h), wallCabinet(w, h));
    save(wall, "Wall cabinet 30 in x 15 in (over range)", wallCabinet(30, 15, kWallD, 84 - 15));
    save(wall, "Wall cabinet 36 in x 12 in x 24 in deep (over fridge)", wallCabinet(36, 12, 24, 84 - 12));
    save(wall, "Wall filler 3 in", filler(3, true));

    for (float w : {18.f, 24.f, 30.f}) {
        save(tall, "Pantry " + inches(w) + " x 84 in", tallPantry(w, 84));
        save(tall, "Pantry " + inches(w) + " x 90 in", tallPantry(w, 90));
    }

    for (float l : {12.f, 18.f, 24.f, 30.f, 36.f, 48.f, 60.f, 72.f, 96.f, 120.f}) save(tops, "Countertop " + inches(l), countertop(l));
    for (float l : {33.f, 36.f}) save(tops, "Countertop " + inches(l) + " with sink", sinkCountertop(l));

    save(appl, "Refrigerator 36 in", refrigerator(36));
    save(appl, "Refrigerator 30 in", refrigerator(30, 67, 29));
    save(appl, "Range 30 in", range(30));
    save(appl, "Range 36 in", range(36));
    save(appl, "Dishwasher 24 in", dishwasher(24));
    save(appl, "Range hood 30 in", rangeHood(30));
    save(appl, "Range hood 36 in", rangeHood(36));

    const std::string bv = "Bathroom - vanities", bf = "Bathroom - fixtures", ba = "Bathroom - storage and accessories";
    for (float w : {24.f, 30.f, 36.f, 42.f, 48.f}) save(bv, "Vanity " + inches(w) + " with sink", vanity(w));
    for (float w : {60.f, 72.f}) save(bv, "Vanity " + inches(w) + " with two sinks", vanity(w));
    save(bf, "Toilet (elongated)", toilet());
    save(bf, "Bathtub alcove 60 x 30 in", alcoveTub(60, 30));
    save(bf, "Bathtub alcove 60 x 32 in", alcoveTub(60, 32));
    save(bf, "Bathtub freestanding 66 in", freestandingTub(66, 32));
    save(bf, "Shower 36 x 36 in", shower(36, 36, false));
    save(bf, "Shower 48 x 36 in", shower(48, 36, false));
    save(bf, "Shower 60 x 32 in", shower(60, 32, false));
    save(bf, "Shower corner 36 x 36 in", shower(36, 36, true));
    save(bf, "Pedestal sink", pedestalSink());
    save(ba, "Mirror 24 x 30 in", mirror(24, 30));
    save(ba, "Mirror 30 x 36 in", mirror(30, 36));
    save(ba, "Mirror 48 x 36 in", mirror(48, 36));
    save(ba, "Mirror 60 x 36 in", mirror(60, 36));
    save(ba, "Medicine cabinet 16 x 26 in", medicineCabinet());
    save(ba, "Linen tower 18 x 84 in", linenTower(18, 84));
    save(ba, "Cabinet over toilet 24 x 30 in", overToiletCabinet());
    save(ba, "Towel bar 18 in", towelBar(18));
    save(ba, "Towel bar 24 in", towelBar(24));
    save(ba, "Towel bar 30 in", towelBar(30));
    save(ba, "Towel ring", towelRing());
    save(ba, "Toilet paper holder", toiletPaperHolder());
    save(ba, "Grab bar 24 in", grabBar(24));
    save(ba, "Grab bar 36 in", grabBar(36));
    save(ba, "Robe hook", robeHook());

    const std::string hvac = "HVAC and water heating", laundry = "Laundry", bed_ = "Furniture - bedroom",
                      living = "Furniture - living room", dining = "Furniture - dining and office";
    for (float w : {17.5f, 21.f, 24.5f}) save(hvac, "Furnace gas upflow " + inches(w), furnace(w));
    save(hvac, "Furnace 17.5 in with AC coil 2 ton", furnace(17.5f, 20));
    save(hvac, "Furnace 21 in with AC coil 3 ton", furnace(21, 24));
    save(hvac, "Furnace 24.5 in with AC coil 4-5 ton", furnace(24.5f, 30));
    save(hvac, "AC coil cased 17.5 in (1.5-2 ton)", acCoil(17.5f, 20));
    save(hvac, "AC coil cased 21 in (2.5-3 ton)", acCoil(21, 24));
    save(hvac, "AC coil cased 24.5 in (3.5-5 ton)", acCoil(24.5f, 30));
    save(hvac, "Water heater tank 40 gal gas", waterHeaterTank(20, 58, true));
    save(hvac, "Water heater tank 50 gal gas", waterHeaterTank(22, 60, true));
    save(hvac, "Water heater tank 50 gal electric", waterHeaterTank(22, 58, false));
    save(hvac, "Water heater tank 80 gal electric", waterHeaterTank(26, 62, false));
    save(hvac, "Water heater tankless", tanklessWaterHeater());
    save(hvac, "Mini split head 9000 BTU", miniSplitHead(31));
    save(hvac, "Mini split head 12000 BTU", miniSplitHead(33));
    save(hvac, "Mini split head 18000 BTU", miniSplitHead(39, 12, 9));
    save(hvac, "Mini split head 24000 BTU", miniSplitHead(43, 13, 9.5f));
    save(hvac, "Mini split outdoor unit 9-12k", miniSplitOutdoor(32, 22, 12));
    save(hvac, "Mini split outdoor unit 18-24k", miniSplitOutdoor(36, 28, 14));
    save(hvac, "AC condenser 2-3 ton", condenser(29, 32));
    save(hvac, "AC condenser 4-5 ton", condenser(35, 40));
    save(laundry, "Washer front load 27 in", frontLoader(false));
    save(laundry, "Dryer front load 27 in", frontLoader(true));

    save(bed_, "Bed twin", bed(38, 75));
    save(bed_, "Bed full", bed(54, 75));
    save(bed_, "Bed queen", bed(60, 80));
    save(bed_, "Bed king", bed(76, 80));
    save(bed_, "Nightstand", nightstand());
    save(bed_, "Dresser 60 in", dresser(60, 32, 3));
    save(bed_, "Chest of drawers 36 in", dresser(36, 48, 5));

    save(living, "Sofa 84 in", sofa(84, 3));
    save(living, "Loveseat 60 in", sofa(60, 2));
    save(living, "Armchair", sofa(34, 1));
    save(living, "Sofa leather 84 in", sofa(84, 3, kLeather, Color::rgb(118, 78, 52)));
    save(living, "Coffee table 48 in", coffeeTable());
    save(living, "Side table", sideTable());
    save(living, "Media console 60 in", mediaConsole());
    save(living, "TV 55 in", television(55));
    save(living, "TV 65 in", television(65));
    save(living, "TV 55 in on 22 in console height", television(55, 22));
    save(living, "Bookshelf 24 x 72 in", bookshelf(24, 72));
    save(living, "Bookshelf 36 x 72 in", bookshelf());
    save(living, "Bookshelf 36 x 84 in", bookshelf(36, 84, 12, 6));
    save(living, "Bookshelf 48 x 84 in", bookshelf(48, 84, 14, 6));
    save(living, "Bookshelf low 36 x 36 in", bookshelf(36, 36, 12, 2));
    save(living, "Bookshelf walnut 36 x 72 in", bookshelf(36, 72, 12, 5, 0, kWalnut));
    save(living, "Bookcase with doors 36 x 84 in", bookshelf(36, 84, 12, 4, 30));
    save(living, "Bookcase with doors 48 x 84 in", bookshelf(48, 84, 12, 4, 30));
    save(living, "Bookcase with doors 72 x 96 in", bookshelf(72, 96, 14, 5, 32, kWalnut));

    const std::string fire = "Fireplaces and stoves";
    save(fire, "Fireplace brick 60 in (36 in opening)", masonryFireplace(60, 36, 30, false));
    save(fire, "Fireplace brick 72 in (42 in opening)", masonryFireplace(72, 42, 32, false));
    save(fire, "Fireplace stone 60 in (36 in opening)", masonryFireplace(60, 36, 30, true));
    save(fire, "Fireplace stone 84 in (48 in opening)", masonryFireplace(84, 48, 32, true));
    save(fire, "Fireplace electric wall 50 in", electricFireplace(50));
    save(fire, "Fireplace electric wall 60 in", electricFireplace(60));
    save(fire, "Wood stove", woodStove());
    save(living, "Area rug 5 x 8 ft", areaRug(60, 96));
    save(living, "Area rug 8 x 10 ft", areaRug(96, 120));

    save(dining, "Desk 48 in", desk(48));
    save(dining, "Desk 60 in", desk(60, 30));
    save(dining, "Office chair", officeChair());
    save(dining, "Dining table 60 x 36 in", diningTable(60, 36));
    save(dining, "Dining table 72 x 36 in", diningTable(72, 36));
    save(dining, "Dining table round 48 in", roundTable(48));
    save(dining, "Dining chair", diningChair());

    const std::string din = "Doors - interior", dex = "Doors - exterior";
    for (float w : {24.f, 28.f, 30.f, 32.f, 36.f}) save(din, "Door flush " + inches(w) + " x 80 in", doorUnit(w, 1, kFlush, 0, kDoorWhite, false));
    for (float w : {24.f, 28.f, 30.f, 32.f, 36.f})
        save(din, "Door shaker 2-panel " + inches(w) + " x 80 in", doorUnit(w, 1, kShaker2, 4.5f, kDoorWhite, false));
    for (float w : {28.f, 30.f, 32.f, 36.f})
        save(din, "Door six-panel " + inches(w) + " x 80 in", doorUnit(w, 1, kSixPanel, 4.5f, kDoorWhite, false));
    for (float w : {48.f, 60.f, 72.f})
        save(din, "French doors double " + inches(w) + " x 80 in", doorUnit(w / 2, 2, kFrench15, 5.f, kDoorWhite, false));
    for (float w : {48.f, 60.f})
        save(din, "Closet doors double shaker " + inches(w) + " x 80 in", doorUnit(w / 2, 2, kShaker2, 4.5f, kDoorWhite, false));
    for (float w : {24.f, 30.f, 36.f, 48.f, 60.f, 72.f}) {
        const int n = w >= 48 ? 4 : 2;
        save(din, "Bifold closet door " + inches(w) + " x 80 in",
             doorUnit((w - kDoorGap * float(n + 1)) / float(n), n, kShaker2, 3.f, kDoorWhite, false, Hardware::Knob));
    }
    for (float w : {32.f, 36.f, 42.f}) save(din, "Barn door for " + inches(w) + " opening", barnDoor(w));

    const Hardware lock = Hardware::LeverDeadbolt;
    save(dex, "Entry door six-panel 36 in (red)", doorUnit(36, 1, kSixPanel, 5.f, kDoorRed, true, lock));
    save(dex, "Entry door six-panel 32 in (white)", doorUnit(32, 1, kSixPanel, 5.f, kDoorWhite, true, lock));
    save(dex, "Entry door craftsman 36 in (navy)", doorUnit(36, 1, kCraftsman, 5.f, kDoorNavy, true, lock));
    save(dex, "Entry door half lite 36 in", doorUnit(36, 1, kHalfLite, 5.f, kDoorWhite, true, lock));
    save(dex, "Entry door full lite 36 in", doorUnit(36, 1, kFullLite, 5.f, kDoorWhite, true, lock));
    save(dex, "Entry door craftsman 36 in with 12 in sidelites (walnut)", doorUnit(36, 1, kCraftsman, 5.f, kWalnut, true, lock, 12));
    save(dex, "Entry door half lite 36 in with 12 in sidelites", doorUnit(36, 1, kHalfLite, 5.f, kDoorWhite, true, lock, 12));
    save(dex, "Entry double doors six-panel 72 in (walnut)", doorUnit(36, 2, kSixPanel, 5.f, kWalnut, true, lock));
    for (float w : {60.f, 72.f})
        save(dex, "French patio doors " + inches(w) + " x 80 in", doorUnit(w / 2, 2, kFrench15, 5.f, kDoorWhite, true, lock));
    for (float w : {72.f, 96.f}) save(dex, "Sliding patio door " + inches(w) + " x 80 in", patioSlider(w));
    save(dex, "Garage door 8 x 7 ft", garageDoor(96));
    save(dex, "Garage door 9 x 7 ft", garageDoor(108));
    save(dex, "Garage door 16 x 7 ft", garageDoor(192));
    save(dex, "Garage door 18 x 7 ft", garageDoor(216));

    std::printf("wrote %d library parts to %s\n", count, root.u8string().c_str());
    return failed ? 1 : 0;
}
