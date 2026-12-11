// Builds EverCad's part library: kitchen cabinets, countertops and appliances as .evc files.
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

    std::printf("wrote %d library parts to %s\n", count, root.u8string().c_str());
    return failed ? 1 : 0;
}
