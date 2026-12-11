#include "core/ConvexSplit.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

namespace {

struct P2 {
    double x, y;
};

double cross(const P2& a, const P2& b, const P2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

double signedArea(const std::vector<P2>& pts, const std::vector<int>& idx) {
    double s = 0;
    for (size_t i = 0; i < idx.size(); ++i) {
        const P2& a = pts[size_t(idx[i])];
        const P2& b = pts[size_t(idx[(i + 1) % idx.size()])];
        s += a.x * b.y - b.x * a.y;
    }
    return 0.5 * s;
}

bool convex(const std::vector<P2>& pts, const std::vector<int>& idx, double eps) {
    const size_t n = idx.size();
    for (size_t i = 0; i < n; ++i)
        if (cross(pts[size_t(idx[(i + n - 1) % n])], pts[size_t(idx[i])], pts[size_t(idx[(i + 1) % n])]) < -eps) return false;
    return true;
}

bool inTriangle(const P2& p, const P2& a, const P2& b, const P2& c, double eps) {
    return cross(a, b, p) >= -eps && cross(b, c, p) >= -eps && cross(c, a, p) >= -eps;
}

// Joins a clockwise hole to the counter-clockwise outline with a two-way cut (Eberly's method: cast a ray from the
// hole's rightmost vertex to the right, connect to the visible outline vertex). The vertices at both ends of the cut
// are duplicated so the cut is never mistaken for an inner edge later. False if no bridge was found.
bool bridgeHole(std::vector<P2>& pts, std::vector<int>& src, std::vector<int>& poly, const std::vector<int>& hole, double eps) {
    size_t mi = 0;
    for (size_t i = 1; i < hole.size(); ++i)
        if (pts[size_t(hole[i])].x > pts[size_t(hole[mi])].x) mi = i;
    const P2 M = pts[size_t(hole[mi])];

    // Nearest crossing of the ray to the right with the outline. P = the outline vertex it reaches: the vertex
    // itself when the ray hits one (or runs along a horizontal edge), else the edge's end further right.
    double bestX = INFINITY;
    long long best = -1;
    bool hitVertex = false;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const P2& a = pts[size_t(poly[i])];
        const P2& b = pts[size_t(poly[(i + 1) % n])];
        if ((a.y > M.y && b.y > M.y) || (a.y < M.y && b.y < M.y)) continue;
        double x;
        size_t pv;
        bool atVertex;
        if (a.y == b.y) {  // horizontal edge on the ray's line: reached at its nearer end
            if (std::max(a.x, b.x) < M.x - eps) continue;
            const bool aFirst = a.x <= b.x;
            x = std::max(M.x, aFirst ? a.x : b.x);
            pv = aFirst ? i : (i + 1) % n;
            atVertex = true;
        } else if (a.y == M.y || b.y == M.y) {
            x = a.y == M.y ? a.x : b.x;
            pv = a.y == M.y ? i : (i + 1) % n;
            atVertex = true;
        } else {
            const double t = (M.y - a.y) / (b.y - a.y);
            x = a.x + t * (b.x - a.x);
            pv = a.x > b.x ? i : (i + 1) % n;
            atVertex = false;
        }
        if (x < M.x - eps || x >= bestX) continue;
        bestX = x;
        best = (long long)pv;
        hitVertex = atVertex;
    }
    if (best < 0) return false;
    size_t pi = size_t(best);
    const P2 I{bestX, M.y};
    const P2 P = pts[size_t(poly[pi])];
    // Whether the cut from outline vertex i towards M starts into the inside of the face at i. (After earlier
    // cuts a point can appear twice on the outline: only one copy has M on its inner side.)
    auto locallyInside = [&](size_t i) {
        const P2& v = pts[size_t(poly[i])];
        const P2& pv = pts[size_t(poly[(i + n - 1) % n])];
        const P2& nv = pts[size_t(poly[(i + 1) % n])];
        if (cross(pv, v, nv) > 0) return cross(v, nv, M) >= 0 && cross(v, M, pv) >= 0;  // convex corner
        return cross(v, pv, M) <= 0 || cross(v, M, nv) <= 0;                             // reflex corner
    };
    auto same = [&](const P2& u, const P2& w) { return std::fabs(u.x - w.x) <= 1e-12 && std::fabs(u.y - w.y) <= 1e-12; };
    // Candidates: P itself and any outline vertex in triangle M-I-P (which would block the view to P); the one
    // closest in angle to the ray is visible from M.
    const bool flat = hitVertex || std::fabs(cross(M, I, P)) <= eps;
    double bestCos = -2, bestDist = INFINITY;
    long long chosen = -1;
    for (size_t i = 0; i < n; ++i) {
        const P2& v = pts[size_t(poly[i])];
        bool candidate = same(v, P);
        if (!candidate && !flat) {
            if (v.x < M.x - eps) continue;
            candidate = cross(M, I, P) > 0 ? inTriangle(v, M, I, P, eps) : inTriangle(v, M, P, I, eps);
        }
        if (!candidate || same(v, M) || !locallyInside(i)) continue;
        const double dx = v.x - M.x, dy = v.y - M.y, d = std::hypot(dx, dy);
        if (d < 1e-300) continue;
        const double c = dx / d;
        if (c > bestCos + 1e-12 || (std::fabs(c - bestCos) <= 1e-12 && d < bestDist)) {
            bestCos = c;
            bestDist = d;
            chosen = (long long)i;
        }
    }
    if (chosen >= 0) pi = size_t(chosen);
    // poly[..pi] + hole from M round to M + copy of M + copy of P + poly[pi+1..]
    std::vector<int> out;
    out.reserve(poly.size() + hole.size() + 2);
    out.insert(out.end(), poly.begin(), poly.begin() + std::ptrdiff_t(pi) + 1);
    for (size_t k = 0; k < hole.size(); ++k) out.push_back(hole[(mi + k) % hole.size()]);
    auto dup = [&](int i) {
        pts.push_back(pts[size_t(i)]);
        src.push_back(src[size_t(i)]);
        return int(pts.size()) - 1;
    };
    out.push_back(dup(hole[mi]));
    out.push_back(dup(poly[pi]));
    out.insert(out.end(), poly.begin() + std::ptrdiff_t(pi) + 1, poly.end());
    poly = std::move(out);
    return true;
}

// Ear clipping of a simple counter-clockwise polygon (bridged holes allowed). Triangles counter-clockwise.
std::vector<std::array<int, 3>> earClip(const std::vector<P2>& pts, const std::vector<int>& poly, double eps) {
    std::vector<std::array<int, 3>> tris;
    const size_t n = poly.size();
    if (n < 3) return tris;
    std::vector<size_t> prev(n), next(n);
    for (size_t i = 0; i < n; ++i) {
        prev[i] = (i + n - 1) % n;
        next[i] = (i + 1) % n;
    }
    auto P = [&](size_t i) -> const P2& { return pts[size_t(poly[i])]; };
    auto same = [&](const P2& a, const P2& b) { return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps; };
    // touching = false: a vertex on the ear's boundary blocks it too (needed where the outline touches itself);
    // true: only vertices strictly inside block (needed along the two-way cuts to holes, whose ends repeat).
    auto isEar = [&](size_t i, bool touching) {
        const size_t a = prev[i], c = next[i];
        if (cross(P(a), P(i), P(c)) <= eps) return false;
        for (size_t j = next[c]; j != a; j = next[j]) {
            const P2& q = P(j);
            if (same(q, P(a)) || same(q, P(i)) || same(q, P(c))) continue;
            if (cross(P(prev[j]), q, P(next[j])) > eps) continue;  // only reflex vertices can lie inside an ear
            if (inTriangle(q, P(a), P(i), P(c), touching ? -eps : eps)) return false;
        }
        return true;
    };
    size_t remaining = n, i = 0, sinceLast = 0;
    bool touching = false;
    while (remaining > 3) {
        if (isEar(i, touching)) {
            tris.push_back({poly[prev[i]], poly[i], poly[next[i]]});
        } else if (sinceLast < remaining) {
            i = next[i];
            ++sinceLast;
            continue;
        } else if (!touching) {
            touching = true;  // a whole round without an ear: allow ears that touch the outline
            sinceLast = 0;
            continue;
        } else if (std::fabs(cross(P(prev[i]), P(i), P(next[i]))) > eps) {
            // still none (rounding trouble): cut a convex corner anyway
            size_t j = i;
            do {
                if (cross(P(prev[j]), P(j), P(next[j])) > eps) break;
                j = next[j];
            } while (j != i);
            i = j;
            if (cross(P(prev[i]), P(i), P(next[i])) > eps) tris.push_back({poly[prev[i]], poly[i], poly[next[i]]});
        }
        // remove i (an ear, or a collinear / degenerate corner that adds no area)
        next[prev[i]] = next[i];
        prev[next[i]] = prev[i];
        i = prev[i];
        --remaining;
        sinceLast = 0;
        touching = false;
    }
    if (cross(P(prev[i]), P(i), P(next[i])) > eps) tris.push_back({poly[prev[i]], poly[i], poly[next[i]]});
    return tris;
}

// Hertel-Mehlhorn: drop each inner diagonal whose removal keeps both ends convex.
std::vector<std::vector<int>> mergeConvex(const std::vector<P2>& pts, const std::vector<std::array<int, 3>>& tris, double eps) {
    std::vector<std::vector<int>> polys;
    std::vector<int> owner;  // polygon id -> current id (merged polygons point at the survivor)
    std::map<std::pair<int, int>, int> edgeOf;  // directed edge -> polygon id
    for (const auto& t : tris) {
        const int id = int(polys.size());
        polys.push_back({t[0], t[1], t[2]});
        owner.push_back(id);
        for (int k = 0; k < 3; ++k) edgeOf[{t[size_t(k)], t[size_t((k + 1) % 3)]}] = id;
    }
    auto find = [&](int id) {
        while (owner[size_t(id)] != id) id = owner[size_t(id)] = owner[size_t(owner[size_t(id)])];
        return id;
    };
    std::vector<std::pair<int, int>> diagonals;
    for (const auto& [e, id] : edgeOf)
        if (e.first < e.second && edgeOf.count({e.second, e.first})) diagonals.push_back(e);
    for (const auto& [a, b] : diagonals) {
        const int p = find(edgeOf[{a, b}]), q = find(edgeOf[{b, a}]);
        if (p == q) continue;
        // p = [b ... a], q = [a ... b]  ->  merged = p + q without its ends
        auto rotateTo = [](std::vector<int> v, int first) {
            const auto it = std::find(v.begin(), v.end(), first);
            std::rotate(v.begin(), it, v.end());
            return v;
        };
        const std::vector<int> pr = rotateTo(polys[size_t(p)], b), qr = rotateTo(polys[size_t(q)], a);
        if (pr.back() != a || qr.back() != b) continue;  // not adjacent along this edge any more
        std::vector<int> merged = pr;
        merged.insert(merged.end(), qr.begin() + 1, qr.end() - 1);
        if (!convex(pts, merged, eps)) continue;
        polys[size_t(p)] = std::move(merged);
        polys[size_t(q)].clear();
        owner[size_t(q)] = p;
    }
    std::vector<std::vector<int>> out;
    for (auto& poly : polys)
        if (poly.size() >= 3) out.push_back(std::move(poly));
    return out;
}

}  // namespace

std::vector<std::vector<Point3d>> splitIntoConvex(const std::vector<std::vector<Point3d>>& loops, Point3d normal) {
    std::vector<std::vector<Point3d>> out;
    if (loops.empty() || loops[0].size() < 3) return out;
    auto crs = [](const Point3d& a, const Point3d& b) { return Point3d{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    auto dot = [](const Point3d& a, const Point3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    auto len = [&](const Point3d& a) { return std::sqrt(dot(a, a)); };

    if (len(normal) < 1e-12) {  // Newell's normal of the outer loop
        normal = {0, 0, 0};
        const auto& o = loops[0];
        for (size_t i = 0; i < o.size(); ++i) {
            const Point3d& a = o[i];
            const Point3d& b = o[(i + 1) % o.size()];
            normal[0] += (a[1] - b[1]) * (a[2] + b[2]);
            normal[1] += (a[2] - b[2]) * (a[0] + b[0]);
            normal[2] += (a[0] - b[0]) * (a[1] + b[1]);
        }
    }
    const double nl = len(normal);
    if (nl < 1e-18) return out;
    const Point3d n{normal[0] / nl, normal[1] / nl, normal[2] / nl};
    const Point3d axis = std::fabs(n[0]) < 0.6 ? Point3d{1, 0, 0} : (std::fabs(n[1]) < 0.6 ? Point3d{0, 1, 0} : Point3d{0, 0, 1});
    Point3d u = crs(n, axis);
    const double ul = len(u);
    u = {u[0] / ul, u[1] / ul, u[2] / ul};
    const Point3d v = crs(n, u);  // u x v = n: counter-clockwise in (u, v) is counter-clockwise about n

    std::vector<P2> pts;
    std::vector<int> src;               // 2D point -> index into flat
    std::vector<Point3d> flat;
    double extent = 0;
    std::vector<std::vector<int>> rings;
    for (const auto& loop : loops) {
        std::vector<int> ring;
        for (const Point3d& p : loop) {
            const P2 q{dot(p, u), dot(p, v)};
            if (!ring.empty()) {
                const P2& last = pts[size_t(ring.back())];
                if (std::fabs(last.x - q.x) < 1e-12 && std::fabs(last.y - q.y) < 1e-12) continue;
            }
            extent = std::max({extent, std::fabs(q.x), std::fabs(q.y)});
            pts.push_back(q);
            flat.push_back(p);
            src.push_back(int(flat.size()) - 1);
            ring.push_back(int(pts.size()) - 1);
        }
        while (ring.size() > 1 && std::fabs(pts[size_t(ring.front())].x - pts[size_t(ring.back())].x) < 1e-12 &&
               std::fabs(pts[size_t(ring.front())].y - pts[size_t(ring.back())].y) < 1e-12)
            ring.pop_back();
        if (ring.size() >= 3) rings.push_back(std::move(ring));
        else if (rings.empty()) return out;  // no usable outer loop
    }
    const double eps = std::max(1e-12, extent * extent * 1e-14);
    std::vector<int>& outer = rings[0];
    if (signedArea(pts, outer) < 0) std::reverse(outer.begin(), outer.end());
    if (std::fabs(signedArea(pts, outer)) <= eps) return out;

    auto emit = [&](const std::vector<int>& poly) {
        std::vector<Point3d> piece;
        for (int i : poly) piece.push_back(flat[size_t(src[size_t(i)])]);
        out.push_back(std::move(piece));
    };
    if (rings.size() == 1 && convex(pts, outer, eps)) {  // the common case: nothing to do
        emit(outer);
        return out;
    }

    std::vector<std::vector<int>> holes(rings.begin() + 1, rings.end());
    for (auto& h : holes)
        if (signedArea(pts, h) > 0) std::reverse(h.begin(), h.end());
    std::sort(holes.begin(), holes.end(), [&](const std::vector<int>& a, const std::vector<int>& b) {
        auto mx = [&](const std::vector<int>& r) {
            double m = -INFINITY;
            for (int i : r) m = std::max(m, pts[size_t(i)].x);
            return m;
        };
        return mx(a) > mx(b);
    });
    std::vector<int> poly = outer;
    for (const auto& h : holes) bridgeHole(pts, src, poly, h, eps);  // a hole that cannot be joined is left filled

    for (const auto& piece : mergeConvex(pts, earClip(pts, poly, eps), eps)) emit(piece);
    return out;
}
