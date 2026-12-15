#include "core/Stairs.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kEps = 1e-3f;

Vec3 flat(const Vec3& v) { return Vec3(v.x(), v.y(), 0.f); }
Vec3 leftOf(const Vec3& d) { return Vec3(-d.y(), d.x(), 0.f); }

// Turns a face to point the way `outward` does and adds it.
void addFace(Document& out, std::vector<Vec3> verts, const Vec3& outward, bool edges, const Color& c) {
    Face f;
    f.verts = std::move(verts);
    if (Vec3::dotProduct(f.normal(), outward) < 0.f) std::reverse(f.verts.begin(), f.verts.end());
    f.color = c;
    out.addFace(std::move(f), edges);
}

// One flight as a closed solid: `treads` steps of depth T and height R, the first riser's bottom edge centered on
// `start` (its height is where the flight starts), going `dir`, `w` wide; the mass reaches down to floorZ. The flight
// ends at its last tread; the last riser is the face of whatever it climbs onto.
void buildFlight(Document& out, const Vec3& start, const Vec3& dir, float floorZ, int treads, float T, float R, float w,
                 const Color& c) {
    const Vec3 u = dir, up(0, 0, 1), left = leftOf(dir);
    const float y0 = -w / 2, y1 = w / 2, h = start.z(), below = floorZ - h;  // below <= 0
    auto P = [&](float x, float y, float z) { return Vec3(start.x(), start.y(), 0.f) + u * x + left * y + up * (h + z); };
    const int n = treads;

    std::vector<Vec3> bottom;  // a corner under every riser on both sides, where the side strips meet it
    for (int i = 0; i <= n; ++i) bottom.push_back(P(T * float(i), y0, below));
    for (int i = n; i >= 0; --i) bottom.push_back(P(T * float(i), y1, below));
    addFace(out, bottom, -up, true, c);
    const float top = R * float(n);
    addFace(out, {P(T * n, y0, below), P(T * n, y1, below), P(T * n, y1, top), P(T * n, y0, top)}, u, true, c);
    for (int i = 0; i < n; ++i) {
        const float x0 = T * float(i), x1 = T * float(i + 1), z0 = i == 0 ? below : R * float(i), z1 = R * float(i + 1);
        addFace(out, {P(x0, y0, z0), P(x0, y1, z0), P(x0, y1, z1), P(x0, y0, z1)}, -u, true, c);  // riser
        addFace(out, {P(x0, y0, z1), P(x1, y0, z1), P(x1, y1, z1), P(x0, y1, z1)}, up, true, c);  // tread
        for (const float y : {y0, y1}) {  // the sides: one strip per step, no lines between the strips
            std::vector<Vec3> strip = {P(x0, y, below), P(x1, y, below), P(x1, y, z1), P(x0, y, z1)};
            if (i > 0) strip.push_back(P(x0, y, z0));
            addFace(out, strip, y == y0 ? -left : left, false, c);
        }
    }
}

void buildBox(Document& out, const std::vector<Vec3>& outline, float z0, float z1, const Color& c) {
    std::vector<Vec3> lo, hi;
    for (const Vec3& p : outline) lo.push_back(Vec3(p.x(), p.y(), z0)), hi.push_back(Vec3(p.x(), p.y(), z1));
    addFace(out, lo, Vec3(0, 0, -1), true, c);
    addFace(out, hi, Vec3(0, 0, 1), true, c);
    const size_t n = outline.size();
    Vec3 mid(0, 0, 0);
    for (const Vec3& p : lo) mid += p;
    mid = mid / float(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t j = (i + 1) % n;
        addFace(out, {lo[i], lo[j], hi[j], hi[i]}, flat((lo[i] + lo[j]) * 0.5f - mid), true, c);
    }
}

}  // namespace

StairLayout stairLayout(float run, float rise, float maxRiser) {
    StairLayout l;
    if (!(run > 1e-4f) || !(rise > 1e-4f) || !(maxRiser > 1e-4f)) return l;
    l.risers = std::max(2, int(std::ceil(rise / maxRiser - 1e-4f)));
    l.riser = rise / float(l.risers);
    l.tread = run / float(l.treads());
    return l;
}

float StairPlan::tread() const {
    float t = 0.f;
    for (const StairFlight& f : flights) t = t == 0.f ? f.tread : std::min(t, f.tread);
    return t;
}

StairPlan planStair(const StairSpec& spec) {
    StairPlan plan;
    std::vector<Vec3> pts = spec.path;
    if (pts.size() < 2) pts = {spec.base, spec.base + flat(spec.dir).normalized() * spec.run};
    plan.floorZ = pts[0].z();
    for (Vec3& p : pts) p = Vec3(p.x(), p.y(), plan.floorZ);
    if (!(spec.rise > 1e-4f) || !(spec.width > 1e-4f) || !(spec.maxRiser > 1e-4f)) {
        plan.error = "The stair needs a rise, a width and a maximum riser.";
        return plan;
    }
    const size_t m = pts.size() - 1;  // legs
    std::vector<Vec3> d(m);
    for (size_t k = 0; k < m; ++k) {
        const Vec3 v = pts[k + 1] - pts[k];
        if (v.length() < kEps) {
            plan.error = "Two points of the path are the same.";
            return plan;
        }
        d[k] = v.normalized();
        if (k > 0) {
            const float c = Vec3::dotProduct(d[k - 1], d[k]);
            if (c < 0.999f && std::fabs(c) > 0.01f) {
                plan.error = "Every turn must be square (90 degrees left or right).";
                return plan;
            }
            if (c < -0.5f) {
                plan.error = "The path cannot turn straight back: turn twice (a U).";
                return plan;
            }
        }
    }
    // The path of the stair's middle: the clicked one moved sideways (mitered at the corners).
    const float w = spec.width;
    const float o = spec.align == StairAlign::Left ? -w / 2 : spec.align == StairAlign::Right ? w / 2 : 0.f;
    std::vector<Vec3> mid(pts.size());
    mid[0] = pts[0] + leftOf(d[0]) * o;
    mid[m] = pts[m] + leftOf(d[m - 1]) * o;
    for (size_t k = 1; k < m; ++k) {
        const Vec3 a = leftOf(d[k - 1]), b = leftOf(d[k]);
        mid[k] = pts[k] + (a + b) * (o / (1.f + Vec3::dotProduct(a, b)));
    }

    // Legs: a flight, or nothing between two corners closer than one and a half widths (their landings join).
    struct Leg {
        bool flight;
        float run;
    };
    std::vector<Leg> legs(m);
    int flights = 0;
    float totalRun = 0.f;
    for (size_t k = 0; k < m; ++k) {
        const float trim = (k > 0 ? w / 2 : 0.f) + (k + 1 < m ? w / 2 : 0.f);
        const float run = (mid[k + 1] - mid[k]).length() - trim;
        const bool inner = k > 0 && k + 1 < m;
        if (inner && run < spec.landingJoin * w) {  // a short leg between two corners: one long landing (a U's half landing)
            legs[k] = {false, 0.f};
            continue;
        }
        if (run < 0.05f) {
            plan.error = k == 0 ? "The first flight is too short: the first corner's landing would cover it."
                                : k + 1 == m ? "The last flight is too short: the last corner's landing would cover it."
                                             : "Two corners are too close: their landings would overlap.";
            return plan;
        }
        legs[k] = {true, run};
        ++flights;
        totalRun += run;
    }

    // Risers: the fewest that fit, with at least one tread per flight. Treads shared out by run.
    plan.risers = std::max(2 * flights, int(std::ceil(spec.rise / spec.maxRiser - 1e-4f)));
    plan.riser = spec.rise / float(plan.risers);
    const int treads = plan.risers - flights;
    std::vector<int> t;
    std::vector<float> ideal;
    for (const Leg& l : legs)
        if (l.flight) {
            ideal.push_back(float(treads) * l.run / totalRun);
            t.push_back(std::max(1, int(std::floor(ideal.back()))));
        }
    auto sum = [&] {
        int s = 0;
        for (int v : t) s += v;
        return s;
    };
    while (sum() < treads) {
        size_t best = 0;
        for (size_t i = 1; i < t.size(); ++i)
            if (ideal[i] - float(t[i]) > ideal[best] - float(t[best])) best = i;
        ++t[best];
    }
    while (sum() > treads) {
        int best = -1;
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i] > 1 && (best < 0 || ideal[i] - float(t[i]) < ideal[size_t(best)] - float(t[size_t(best)]))) best = int(i);
        if (best < 0) break;
        --t[size_t(best)];
    }

    // Walk the legs: flights climb, the landing after each one is where it ends.
    float h = plan.floorZ;
    size_t f = 0;
    for (size_t k = 0; k < m; ++k) {
        if (legs[k].flight) {
            StairFlight fl;
            fl.dir = d[k];
            fl.start = mid[k] + d[k] * (k > 0 ? w / 2 : 0.f);
            fl.start = Vec3(fl.start.x(), fl.start.y(), h);
            fl.run = legs[k].run;
            fl.treads = t[f++];
            fl.tread = fl.run / float(fl.treads);
            plan.flights.push_back(fl);
            h += plan.riser * float(fl.treads + 1);
        }
        if (k + 1 == m) break;
        // The landing at corner k+1: a square as wide as the stair, joined with the next corner's when no flight
        // runs between them.
        auto squareCorners = [&](size_t corner, std::vector<Vec3>& into) {
            const Vec3 a = d[corner - 1] * (w / 2), b = leftOf(d[corner - 1]) * (w / 2);
            for (const Vec3& p : {mid[corner] - a - b, mid[corner] + a - b, mid[corner] + a + b, mid[corner] - a + b})
                into.push_back(p);
        };
        if (k > 0 && !legs[k].flight) continue;  // this corner's square joined the landing before
        std::vector<Vec3> corners;
        size_t c = k + 1;
        squareCorners(c, corners);
        while (c + 1 < m && !legs[c].flight) squareCorners(++c, corners);
        // The bounding rectangle in the frame of the leg into the landing (every leg is square to it).
        const Vec3 ax = d[k], ay = leftOf(d[k]);
        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
        for (const Vec3& p : corners) {
            const float x = Vec3::dotProduct(p, ax), y = Vec3::dotProduct(p, ay);
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        StairLanding l;
        const Vec3 z(0, 0, plan.floorZ);
        l.outline = {ax * x0 + ay * y0 + z, ax * x1 + ay * y0 + z, ax * x1 + ay * y1 + z, ax * x0 + ay * y1 + z};
        l.top = h;
        plan.landings.push_back(l);
    }
    return plan;
}

bool buildStair(Document& out, const StairSpec& spec, const Color& c) {
    const StairPlan plan = planStair(spec);
    if (!plan.ok()) return false;
    const float w = spec.width;
    if (plan.landings.empty()) {
        const StairFlight& f = plan.flights[0];
        buildFlight(out, f.start, f.dir, plan.floorZ, f.treads, f.tread, plan.riser, w, c);
        return true;
    }
    for (size_t i = 0; i < plan.flights.size(); ++i) {
        Document piece;
        const StairFlight& f = plan.flights[i];
        buildFlight(piece, f.start, f.dir, plan.floorZ, f.treads, f.tread, plan.riser, w, c);
        out.setGroupName(out.insertDocument(piece, Vec3(0, 0, 0), 0), "Flight " + std::to_string(i + 1));
    }
    for (size_t i = 0; i < plan.landings.size(); ++i) {
        Document piece;
        buildBox(piece, plan.landings[i].outline, plan.floorZ, plan.landings[i].top, c);
        out.setGroupName(out.insertDocument(piece, Vec3(0, 0, 0), 0), "Landing " + std::to_string(i + 1));
    }
    return true;
}

StairDesignInfo designStair(const StairDesign& d) {
    StairDesignInfo info;
    if (!(d.rise > 0.05f) || !(d.width > 0.1f) || !(d.maxRiser > 0.02f) || !(d.tread > 0.02f) || d.gap < 0.f) {
        info.error = "Give the rise, width, maximum riser and tread positive sizes.";
        return info;
    }
    const int flights = d.shape == StairShape::Straight ? 1 : 2;
    const int risers = std::max(2 * flights, int(std::ceil(d.rise / d.maxRiser - 1e-4f)));
    int first = risers;
    if (flights == 2) {
        first = d.firstFlightRisers > 0 ? d.firstFlightRisers : (risers + 1) / 2;
        if (first < 2 || first > risers - 2) {
            info.error = "Each flight needs at least 2 risers: the first flight can have 2 to " +
                         std::to_string(risers - 2) + " of the " + std::to_string(risers) + ".";
            return info;
        }
    }
    const float w = d.width, T = d.tread, yc = -w / 2, side = d.turnLeft ? 1.f : -1.f;
    const int t1 = first - 1, t2 = risers - first - 1;
    StairSpec& s = info.spec;
    s.rise = d.rise;
    s.width = w;
    s.maxRiser = d.maxRiser;
    s.align = StairAlign::Center;
    if (d.shape == StairShape::Straight) {
        s.path = {Vec3(0, yc, 0), Vec3(T * float(t1), yc, 0)};
    } else {
        const Vec3 c1(T * float(t1) + w / 2, yc, 0);
        if (d.shape == StairShape::L) {
            s.path = {Vec3(0, yc, 0), c1, c1 + Vec3(0, side * (w / 2 + T * float(t2)), 0)};
        } else {
            const Vec3 c2 = c1 + Vec3(0, side * (w + d.gap), 0);
            s.path = {Vec3(0, yc, 0), c1, c2, c2 - Vec3(w / 2 + T * float(t2), 0, 0)};
            s.landingJoin = 1e6f;  // the half landing spans both flights and the gap
        }
    }
    info.plan = planStair(s);
    if (!info.plan.ok()) {
        info.error = info.plan.error;
        return info;
    }
    Document doc;
    buildStair(doc, s, Color());
    doc.bounds(info.lo, info.hi);
    return info;
}
