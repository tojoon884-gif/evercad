// Shared by the demo log writers (house_demo, farmhouse_demo): a Script rehearses every command-log line in a View
// without a window as it is written, and the helpers draw boxes by typed sizes, push/pull them, cut openings through
// walls, run ducts, select, zoom and frame the camera. Lengths in feet; x = east, y = north.
#pragma once

#include "core/Input.h"
#include "core/Picking.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>


namespace demo {

constexpr float kFt = 0.3048f;
Vec3 ft(float x, float y, float z = 0.f) { return Vec3(x * kFt, y * kFt, z * kFt); }

std::string num(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.4f", double(v));
    return b;
}

// A length as typed in the value box: 13'6"
std::string feet(float f) {
    f = std::fabs(f);
    int whole = int(std::floor(f + 1e-4f));
    int inches = int(std::lround((f - float(whole)) * 12.f));
    if (inches == 12) {
        ++whole;
        inches = 0;
    }
    if (whole == 0) return "0'" + std::to_string(inches) + "\"";
    std::string s = std::to_string(whole) + "'";
    if (inches) s += std::to_string(inches) + "\"";
    return s;
}

struct Script {
    View v;
    std::vector<std::string> out;
    int failures = 0;
    Vec3 cur;
    bool haveCur = false;
    double ms = 0;  // estimated playing time
    int pace = 250, movePace = 15;

    Script(int w, int h) {
        v.setSize(w, h, 1.f);
        if (std::getenv("DEMO_STATUS")) v.onStatus = [](const Str& t) { std::printf("  status: %s\n", t.toStdString().c_str()); };
    }

    void line(const std::string& l) {
        out.push_back(l);
        ms += l.rfind("pmove", 0) == 0 ? movePace : pace;
        const ReplayResult r = replayCommands(v, l);
        if (!r.ok) {
            std::printf("FAILED: %s\n", r.error.c_str());
            ++failures;
        }
    }
    void caption(const std::string& t) { out.push_back("# caption " + t); }
    void wait(int t) {
        out.push_back("# wait " + std::to_string(t));
        ms += t;
    }
    void setPace(int p, int mp) {
        pace = p;
        movePace = mp;
        out.push_back("# pace " + std::to_string(p));
        out.push_back("# movepace " + std::to_string(mp));
    }
    void tool(const std::string& id) { line("tool " + id); }
    void cmd(const std::string& c) { line("cmd " + c); }
    void key(int k) { line("key " + std::to_string(k)); }
    void view(int n) {
        line("view " + std::to_string(n));
        haveCur = false;
    }
    void type(const std::string& text, bool enter = true) {
        for (char c : text) line("char " + std::to_string(int(static_cast<unsigned char>(c))));
        if (enter) line("enter");
    }
    int offscreen = 0;
    void point(const char* what, const Vec3& p) {
        const IPoint q = projectToView(v, p);
        if (q.x() < 0 || q.y() < 0 || q.x() >= v.width() || q.y() >= v.height()) {
            ++offscreen;
            if (std::getenv("DEMO_STATUS") && !out.empty())
                std::printf("offscreen %s at line %zu (%.1f %.1f %.1f ft)\n", what, out.size(), p.x() / kFt, p.y() / kFt, p.z() / kFt);
        }
        line(std::string(what) + " " + num(p.x()) + " " + num(p.y()) + " " + num(p.z()) + " 0");
    }
    void moveTo(const Vec3& p, int steps = 10) {
        if (!haveCur) steps = 1;
        for (int i = 1; i <= steps; ++i) point("pmove", haveCur ? cur + (p - cur) * (float(i) / float(steps)) : p);
        cur = p;
        haveCur = true;
    }
    void click(const Vec3& p, int steps = 10) {
        moveTo(p, steps);
        point("pdown", p);
        point("pup", p);
    }
    const Document& doc() const { return v.document(); }
};

// ---- checks

bool near(float a, float b) { return std::fabs(a - b) < 0.02f; }  // feet

// A loose face whose bounding box is exactly lo..hi (feet).
bool hasFace(const Document& d, const Vec3& lo, const Vec3& hi) {
    for (const Face& f : d.faces()) {
        Vec3 a(1e9f, 1e9f, 1e9f), b(-1e9f, -1e9f, -1e9f);
        for (const Vec3& p : f.verts)
            for (int k = 0; k < 3; ++k) {
                a[k] = std::min(a[k], p[k] / kFt);
                b[k] = std::max(b[k], p[k] / kFt);
            }
        bool ok = true;
        for (int k = 0; k < 3; ++k) ok = ok && near(a[k], lo[k]) && near(b[k], hi[k]);
        if (ok) return true;
    }
    return false;
}

void check(Script& s, bool ok, const std::string& what) {
    if (!ok) {
        std::printf("CHECK FAILED: %s\n", what.c_str());
        static bool dumped = false;
        if (!dumped) {
            dumped = true;
            for (const Face& f : s.doc().faces()) {
                std::printf("  face:");
                for (const Vec3& p : f.verts) std::printf(" (%g %g %g)", p.x() / kFt, p.y() / kFt, p.z() / kFt);
                std::printf("\n");
            }
        }
        ++s.failures;
    }
}

// ---- building blocks

// A box footprint: the rectangle (x0,y0)-(x1,y1) at height z, started at corner (sx,sy) (a whole-foot point, where the
// click lands without snapping elsewhere) and sized by typing.
struct Box {
    float x0, y0, x1, y1;  // feet
    float h;               // height to pull
    float sx, sy;          // start corner
};

Box box(float x0, float y0, float x1, float y1, float h, int corner = 0) {
    // corner: 0 = (x0,y0), 1 = (x1,y0), 2 = (x1,y1), 3 = (x0,y1)
    const float sx = (corner == 1 || corner == 2) ? x1 : x0;
    const float sy = (corner >= 2) ? y1 : y0;
    return {x0, y0, x1, y1, h, sx, sy};
}

// Footprints drawn so far (feet), to pick a start corner the click lands on exactly.
std::vector<Box> g_drawn;

bool onSegment(float px, float py, float ax, float ay, float bx, float by) {
    const float e = 1e-3f;
    if (std::fabs(ax - bx) < e) return std::fabs(px - ax) < e && py > std::min(ay, by) - e && py < std::max(ay, by) + e;
    return std::fabs(py - ay) < e && px > std::min(ax, bx) - e && px < std::max(ax, bx) + e;
}

// A start corner of b that is either an existing corner (the click snaps to it) or touches no existing outline (the
// click lands on the ground, which snaps to whole feet, so it has to be a whole-foot point); a corner in the middle of an existing edge would only be
// as exact as a pixel.
// Stricter choice (farmhouse_demo): an existing corner first; otherwise a whole-foot point at least 0.75 ft from every
// outline drawn so far (a click closer than that is pulled onto the nearby corner or edge).
bool g_strictCorners = false;

float segmentDistance(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    const float t = l2 > 0 ? std::clamp(((px - ax) * dx + (py - ay) * dy) / l2, 0.f, 1.f) : 0.f;
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}

Box withStrictCorner(Box b) {
    const float cx[4] = {b.x0, b.x1, b.x1, b.x0}, cy[4] = {b.y0, b.y0, b.y1, b.y1};
    for (int k = 0; k < 4; ++k)
        for (const Box& d : g_drawn) {
            const float dx[4] = {d.x0, d.x1, d.x1, d.x0}, dy[4] = {d.y0, d.y0, d.y1, d.y1};
            for (int m = 0; m < 4; ++m)
                if (std::fabs(dx[m] - cx[k]) < 1e-3f && std::fabs(dy[m] - cy[k]) < 1e-3f) {
                    b.sx = cx[k];
                    b.sy = cy[k];
                    return b;
                }
        }
    for (int k = 0; k < 4; ++k) {
        if (std::fabs(cx[k] - std::round(cx[k])) > 1e-3f || std::fabs(cy[k] - std::round(cy[k])) > 1e-3f) continue;
        float clear = 1e9f;
        for (const Box& d : g_drawn) {
            const float dx[4] = {d.x0, d.x1, d.x1, d.x0}, dy[4] = {d.y0, d.y0, d.y1, d.y1};
            for (int m = 0; m < 4; ++m)
                clear = std::min(clear, segmentDistance(cx[k], cy[k], dx[m], dy[m], dx[(m + 1) % 4], dy[(m + 1) % 4]));
        }
        if (clear >= 0.75f) {
            b.sx = cx[k];
            b.sy = cy[k];
            return b;
        }
    }
    std::printf("no good start corner for %g,%g - %g,%g\n", b.x0, b.y0, b.x1, b.y1);
    return b;
}

Box withGoodCorner(Box b) {
    if (g_strictCorners) return withStrictCorner(b);
    const float cx[4] = {b.x0, b.x1, b.x1, b.x0}, cy[4] = {b.y0, b.y0, b.y1, b.y1};
    for (int k = 0; k < 4; ++k) {
        bool corner = false, edge = false;
        for (const Box& d : g_drawn) {
            const float dx[4] = {d.x0, d.x1, d.x1, d.x0}, dy[4] = {d.y0, d.y0, d.y1, d.y1};
            for (int m = 0; m < 4; ++m) {
                if (std::fabs(dx[m] - cx[k]) < 1e-3f && std::fabs(dy[m] - cy[k]) < 1e-3f) corner = true;
                if (onSegment(cx[k], cy[k], dx[m], dy[m], dx[(m + 1) % 4], dy[(m + 1) % 4])) edge = true;
            }
        }
        const bool whole = std::fabs(cx[k] - std::round(cx[k])) < 1e-3f && std::fabs(cy[k] - std::round(cy[k])) < 1e-3f;
        if (corner || (!edge && whole)) {
            b.sx = cx[k];
            b.sy = cy[k];
            return b;
        }
    }
    std::printf("no good start corner for %g,%g - %g,%g\n", b.x0, b.y0, b.x1, b.y1);
    return b;
}

void footprint(Script& s, Box b, float z, int steps = 8) {
    b = withGoodCorner(b);
    g_drawn.push_back(b);
    const float ox = b.sx == b.x0 ? b.x1 : b.x0, oy = b.sy == b.y0 ? b.y1 : b.y0;
    s.click(ft(b.sx, b.sy, z), steps);
    // Past the far corner, so the drag's direction is clear even for a thin wall (the typed size follows it; close to
    // the start the pointer would snap onto the axis line through the start point).
    const float mx = ox + (ox > b.sx ? 2.f : -2.f), my = oy + (oy > b.sy ? 2.f : -2.f);
    s.moveTo(ft(mx, my, z), steps);
    s.type(feet(b.x1 - b.x0) + "," + feet(b.y1 - b.y0));
    check(s, hasFace(s.doc(), Vec3(b.x0, b.y0, z), Vec3(b.x1, b.y1, z)),
          "footprint " + std::to_string(b.x0) + "," + std::to_string(b.y0) + " - " + std::to_string(b.x1) + "," +
              std::to_string(b.y1));
}

// A point of the footprint that the camera sees (nothing in front of it), away from its edges.
void visiblePoint(Script& s, const Box& b, float z, float& cx, float& cy) {
    cx = (b.x0 + b.x1) / 2;
    cy = (b.y0 + b.y1) / 2;
    const Vec3 eye = s.v.camera().eye();
    for (int i = 0; i <= 8; ++i)
        for (float side : {1.f, -1.f}) {
            const float t = 0.5f + side * float(i) / 20.f;  // from the middle toward both ends, 10% .. 90%
            const bool alongX = (b.x1 - b.x0) >= (b.y1 - b.y0);
            const float x = alongX ? b.x0 + (b.x1 - b.x0) * t : (b.x0 + b.x1) / 2;
            const float y = alongX ? (b.y0 + b.y1) / 2 : b.y0 + (b.y1 - b.y0) * t;
            if (!hiddenFromEye(s.doc(), eye, ft(x, y, z))) {
                cx = x;
                cy = y;
                return;
            }
        }
    std::printf("no visible point on %g,%g - %g,%g\n", b.x0, b.y0, b.x1, b.y1);
}

void pull(Script& s, const Box& b, float z, int steps = 8) {
    float cx, cy;
    visiblePoint(s, b, z, cx, cy);
    if (std::getenv("DEMO_STATUS")) std::printf("PULL %g,%g - %g,%g h %g at %g,%g\n", b.x0, b.y0, b.x1, b.y1, b.h, cx, cy);
    s.click(ft(cx, cy, z), steps);
    s.moveTo(ft(cx, cy, z + std::min(2.f, b.h)), 4);  // up: the typed height goes this way
    s.type(feet(b.h));
    check(s, hasFace(s.doc(), Vec3(b.x0, b.y0, z + b.h), Vec3(b.x1, b.y1, z + b.h)),
          "pulled top " + std::to_string(b.x0) + "," + std::to_string(b.y0) + " h " + std::to_string(b.h));
}

// Footprints in the top view, then pulled in the iso view from the back of the house to the front, so a raised wall
// never hides a footprint still to be pulled.
void raise(Script& s, std::vector<Box> boxes, float z) {
    // Farthest from the camera first: by depth along the view direction.
    const Vec3 eye = s.v.camera().eye();
    const Vec3 fwd = s.v.camera().target() - eye;
    auto dist = [&](const Box& b) {
        float best = 1e30f;  // its nearest corner: a long wall close to the camera is pulled late
        for (float x : {b.x0, b.x1})
            for (float y : {b.y0, b.y1}) best = std::min(best, (x - eye.x() / kFt) * fwd.x() + (y - eye.y() / kFt) * fwd.y());
        return best;
    };
    std::stable_sort(boxes.begin(), boxes.end(), [&](const Box& a, const Box& b) { return dist(a) > dist(b); });
    s.tool("pushpull");
    for (const Box& b : boxes) pull(s, b, z, 6);
}

// An opening cut through a wall: a rectangle drawn on the wall's outside face and pushed in by the wall's thickness.
// side: 0 = south face (y = const, seen from the front), 1 = east face (x = const, seen from the right),
// 2 = north face (back view), 3 = west face (left view). a0..a1 runs along the wall, z0..z1 up it.
struct Opening {
    int side;
    float at;  // the face's x (east/west) or y (south/north)
    float a0, a1, z0, z1;
};

Vec3 onWall(const Opening& o, float a, float z) {
    return (o.side == 0 || o.side == 2) ? ft(a, o.at, z) : ft(o.at, a, z);
}

void cut(Script& s, const Opening& o, float thickness) {
    s.tool("rectangle");
    s.click(onWall(o, o.a1, o.z1), 8);
    s.moveTo(onWall(o, o.a0, o.z0), 8);
    s.type(feet(o.a1 - o.a0) + "," + feet(o.z1 - o.z0));
    s.tool("pushpull");
    s.click(onWall(o, (o.a0 + o.a1) / 2, (o.z0 + o.z1) / 2), 6);
    s.type("-" + feet(thickness));
}

void phase(Script& s, const char* what) {
    if (!std::getenv("DEMO_STATUS")) return;
    Vec3 lo, hi;
    s.doc().bounds(lo, hi);
    std::printf("PHASE %s: %.2f %.2f %.2f .. %.2f %.2f %.2f, %zu faces\n", what, lo.x() / kFt, lo.y() / kFt, lo.z() / kFt,
                hi.x() / kFt, hi.y() / kFt, hi.z() / kFt, s.doc().faces().size());
}

void cutAll(Script& s, const std::vector<Opening>& list, int side, int viewNo, float thickness) {
    bool any = false;
    for (const Opening& o : list) any = any || o.side == side;
    if (!any) return;
    s.view(viewNo);
    s.cmd("zoomextents");
    for (const Opening& o : list)
        if (o.side == side) cut(s, o, thickness);
}

// A duct run: start on a face at p (feet), then segments given as (key, target point); the key locks the axis and
// the length is typed.
struct Seg {
    int key;
    Vec3 to;  // feet
};

void run(Script& s, const Vec3& start, const std::vector<Seg>& segs) {
    if (hiddenFromEye(s.doc(), s.v.camera().eye(), ft(start.x(), start.y(), start.z())))
        std::printf("run start hidden: %g %g %g\n", start.x(), start.y(), start.z());
    const std::vector<int> before = s.doc().existingGroups();
    if (std::getenv("DEMO_STATUS")) {
        const IPoint q = projectToView(s.v, ft(start.x(), start.y(), start.z()));
        const Ray r = s.v.camera().ray(float(q.x()), float(q.y()), s.v.width(), s.v.height());
        const EdgeHit eh = pickEdge(s.doc(), r, s.v.camera().pixelScale(s.v.height()), 8.f);
        if (eh.index >= 0) {
            const Edge& e = s.doc().edges()[size_t(eh.index)];
            std::printf("start %g %g %g near edge (%.2f %.2f %.2f)-(%.2f %.2f %.2f)", start.x(), start.y(), start.z(),
                        e.a.x() / kFt, e.a.y() / kFt, e.a.z() / kFt, e.b.x() / kFt, e.b.y() / kFt, e.b.z() / kFt);
            if (auto pe = pickPointOnEdge(s.doc(), r, s.v.camera().pixelScale(s.v.height()), 8.f)) {
                const IPoint pq = projectToView(s.v, *pe);
                std::printf(" snap (%.2f %.2f %.2f) at %d px", pe->x() / kFt, pe->y() / kFt, pe->z() / kFt,
                            int(std::hypot(float(pq.x() - q.x()), float(pq.y() - q.y()))));
            }
            std::printf("\n");
        }
    }
    s.click(ft(start.x(), start.y(), start.z()), 10);
    Vec3 at = start;
    for (const Seg& g : segs) {
        const Vec3 d = g.to - at;
        s.moveTo(ft(g.to.x(), g.to.y(), g.to.z()), 8);
        s.key(g.key);
        s.type(feet(d.length()));
        at = g.to;
    }
    s.line("cancel");
    // The run is the one new group; it has to reach every point of its path and not go much past them.
    int g = -1;
    for (int id : s.doc().existingGroups())
        if (std::find(before.begin(), before.end(), id) == before.end()) g = id;
    Vec3 lo, hi;
    bool ok = g >= 0 && s.doc().groupBounds(g, lo, hi);
    Vec3 plo = start, phi = start;
    for (const Seg& sg : segs)
        for (int k = 0; k < 3; ++k) {
            plo[k] = std::min(plo[k], sg.to[k]);
            phi[k] = std::max(phi[k], sg.to[k]);
        }
    for (int k = 0; ok && k < 3; ++k)
        ok = lo[k] / kFt <= plo[k] + 0.15f && lo[k] / kFt >= plo[k] - 1.5f && hi[k] / kFt >= phi[k] - 0.15f &&
             hi[k] / kFt <= phi[k] + 1.5f;
    char got[160];
    std::snprintf(got, sizeof got, " (got %.2f %.2f %.2f .. %.2f %.2f %.2f)", lo.x() / kFt, lo.y() / kFt, lo.z() / kFt,
                  hi.x() / kFt, hi.y() / kFt, hi.z() / kFt);
    check(s, ok, "duct run from " + std::to_string(start.x()) + "," + std::to_string(start.y()) + "," + std::to_string(start.z()) + got);
}

// A selection box drawn left to right in the top view: selects everything completely inside lo..hi (feet).
void selectBox(Script& s, float x0, float y0, float x1, float y1) {
    s.view(0);
    s.line("ortho 1");
    s.cmd("zoomextents");
    s.tool("select");
    s.cmd("selectnone");
    s.moveTo(ft(x0, y1), 1);
    s.point("pdown", ft(x0, y1));
    s.moveTo(ft(x1, y0), 16);
    s.point("pup", ft(x1, y0));
}

// Wheel zoom toward a model point (feet), one notch per step.
void zoomAt(Script& s, const Vec3& p, int notches) {
    for (int i = 0; i < notches; ++i) {
        const IPoint q = projectToView(s.v, ft(p.x(), p.y(), p.z()));
        s.line("wheel " + std::to_string(q.x()) + " " + std::to_string(q.y()) + " " + (notches > 0 ? "120" : "-120"));
    }
    if (std::getenv("DEMO_STATUS")) {
        const IPoint a0 = projectToView(s.v, ft(p.x(), p.y(), p.z())), a1 = projectToView(s.v, ft(p.x() + 1, p.y(), p.z()));
        std::printf("zoom: 1 ft = %.1f px\n", std::hypot(float(a1.x() - a0.x()), float(a1.y() - a0.y())));
    }
}

// Pans and zooms (as a user would, with the wheel and the Pan tool) until the ground area x0..x1, y0..y1 (feet)
// fills most of the view: for drawing where nothing stands yet, which Zoom Extents would not show.
void frame(Script& s, float x0, float y0, float x1, float y1) {
    const int W = s.v.width(), Hh = s.v.height();
    const std::string mid = std::to_string(W / 2) + " " + std::to_string(Hh / 2);
    for (int it = 0; it < 60; ++it) {
        float a = 1e9f, b = 1e9f, c = -1e9f, d = -1e9f;
        for (float x : {x0, x1})
            for (float y : {y0, y1}) {
                const IPoint q = projectToView(s.v, ft(x, y, 0));
                a = std::min(a, float(q.x()));
                b = std::min(b, float(q.y()));
                c = std::max(c, float(q.x()));
                d = std::max(d, float(q.y()));
            }
        const float dx = W / 2.f - (a + c) / 2, dy = Hh / 2.f - (b + d) / 2;
        const float fill = std::max((c - a) / W, (d - b) / Hh);
        if (std::fabs(dx) > 20 || std::fabs(dy) > 20) {
            s.line("pan " + mid + " " + std::to_string(int(std::clamp(dx, -200.f, 200.f))) + " " +
                   std::to_string(int(std::clamp(dy, -200.f, 200.f))));
        } else if (fill > 0.85f) {
            s.line("wheel " + mid + " -120");
        } else if (fill < 0.6f) {
            s.line("wheel " + mid + " 120");
        } else {
            return;
        }
    }
    std::printf("frame: did not settle\n");
}

int groupOfSelection(const Document& d) {
    const std::vector<int> g = d.selectedGroups();
    return g.size() == 1 ? g[0] : -1;
}

}  // namespace demo
