#include "core/FillArea.h"

#include "core/Picking.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace {

struct P2 {
    double x = 0, y = 0;
};

struct Plane {
    Vec3 n;
    double d = 0;
};

double cross2(const P2& a, const P2& b, const P2& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

double signedArea(const std::vector<P2>& p) {
    double s = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const P2& a = p[i];
        const P2& b = p[(i + 1) % p.size()];
        s += a.x * b.y - b.x * a.y;
    }
    return 0.5 * s;
}

bool pointInPoly(const std::vector<P2>& poly, const P2& p) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const P2& a = poly[i];
        const P2& b = poly[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

double distToSeg(const P2& p, const P2& a, const P2& b, double* tOut = nullptr) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double L2 = dx * dx + dy * dy;
    double t = L2 < 1e-18 ? 0.0 : ((p.x - a.x) * dx + (p.y - a.y) * dy) / L2;
    if (tOut) *tOut = t;
    t = std::clamp(t, 0.0, 1.0);
    const double qx = a.x + dx * t - p.x, qy = a.y + dy * t - p.y;
    return std::sqrt(qx * qx + qy * qy);
}

// Smallest distance between two 3D segments (lines that touch or cross give about 0).
float segSegDist(const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1) {
    const Vec3 d1 = a1 - a0, d2 = b1 - b0, r = a0 - b0;
    const float a = Vec3::dotProduct(d1, d1), e = Vec3::dotProduct(d2, d2), f = Vec3::dotProduct(d2, r);
    float s = 0.f, t = 0.f;
    if (a < 1e-12f || e < 1e-12f) return r.length();
    const float c = Vec3::dotProduct(d1, r), b = Vec3::dotProduct(d1, d2), den = a * e - b * b;
    if (den > 1e-12f) s = std::clamp((b * f - c * e) / den, 0.f, 1.f);
    t = (b * s + f) / e;
    if (t < 0.f) { t = 0.f; s = std::clamp(-c / a, 0.f, 1.f); }
    else if (t > 1.f) { t = 1.f; s = std::clamp((b - c) / a, 0.f, 1.f); }
    return ((a0 + d1 * s) - (b0 + d2 * t)).length();
}

// Planes that hold two lines meeting or crossing (not parallel), without duplicates.
std::vector<Plane> candidatePlanes(const Document& doc) {
    std::vector<Plane> out;
    std::set<std::tuple<long, long, long, long>> seen;
    const auto& E = doc.edges();
    if (E.size() > 1500) return out;
    for (size_t i = 0; i < E.size(); ++i)
        for (size_t j = i + 1; j < E.size(); ++j) {
            if (E[i].group != doc.context() || E[j].group != doc.context()) continue;  // only this level's lines
            if (segSegDist(E[i].a, E[i].b, E[j].a, E[j].b) > 1e-3f) continue;
            const Vec3 d1 = E[i].b - E[i].a, d2 = E[j].b - E[j].a;
            Vec3 n = Vec3::crossProduct(d1, d2);
            if (n.length() < 1e-4f * d1.length() * d2.length()) continue;  // parallel
            n = n.normalized();
            float big = std::fabs(n.x());
            int ax = 0;
            if (std::fabs(n.y()) > big) { big = std::fabs(n.y()); ax = 1; }
            if (std::fabs(n.z()) > big) { ax = 2; }
            if (n[ax] < 0.f) n = n * -1.f;
            const double d = Vec3::dotProduct(n, E[i].a);
            const auto key = std::make_tuple(std::lround(n.x() * 1000.0), std::lround(n.y() * 1000.0),
                                             std::lround(n.z() * 1000.0), std::lround(d * 500.0));
            if (!seen.insert(key).second) continue;
            out.push_back({n, d});
        }
    return out;
}

// Ear clipping of a counter-clockwise polygon without collinear corners.
bool triangulate(const std::vector<P2>& pts, std::vector<int> idx, std::vector<std::vector<int>>& tris) {
    while (idx.size() > 3) {
        bool clipped = false;
        const size_t n = idx.size();
        for (size_t i = 0; i < n && !clipped; ++i) {
            const int ia = idx[(i + n - 1) % n], ib = idx[i], ic = idx[(i + 1) % n];
            if (cross2(pts[size_t(ia)], pts[size_t(ib)], pts[size_t(ic)]) <= 1e-12) continue;
            bool empty = true;
            for (size_t k = 0; k < n && empty; ++k) {
                const int ik = idx[k];
                if (ik == ia || ik == ib || ik == ic) continue;
                const P2& p = pts[size_t(ik)];
                if (cross2(pts[size_t(ia)], pts[size_t(ib)], p) >= -1e-12 && cross2(pts[size_t(ib)], pts[size_t(ic)], p) >= -1e-12 &&
                    cross2(pts[size_t(ic)], pts[size_t(ia)], p) >= -1e-12)
                    empty = false;  // (a corner on the triangle's edge blocks it too)
            }
            if (!empty) continue;
            tris.push_back({ia, ib, ic});
            idx.erase(idx.begin() + long(i));
            clipped = true;
        }
        if (!clipped) return false;
    }
    tris.push_back(idx);
    return true;
}

bool convexPoly(const std::vector<P2>& pts, const std::vector<int>& p) {
    for (size_t i = 0; i < p.size(); ++i)
        if (cross2(pts[size_t(p[i])], pts[size_t(p[(i + 1) % p.size()])], pts[size_t(p[(i + 2) % p.size()])]) < -1e-12) return false;
    return true;
}

// Join neighbouring pieces while the result stays convex (Hertel-Mehlhorn).
void mergeConvex(const std::vector<P2>& pts, std::vector<std::vector<int>>& polys) {
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t a = 0; a < polys.size() && !changed; ++a)
            for (size_t b = a + 1; b < polys.size() && !changed; ++b) {
                const auto& A = polys[a];
                const auto& B = polys[b];
                for (size_t i = 0; i < A.size() && !changed; ++i) {
                    const int u = A[i], v = A[(i + 1) % A.size()];
                    for (size_t j = 0; j < B.size(); ++j) {
                        if (B[j] != v || B[(j + 1) % B.size()] != u) continue;
                        std::vector<int> m;
                        for (size_t k = 0; k < A.size(); ++k) m.push_back(A[(i + 1 + k) % A.size()]);
                        for (size_t k = 2; k < B.size(); ++k) m.push_back(B[(j + k) % B.size()]);
                        if (convexPoly(pts, m)) {
                            polys[a] = m;
                            polys.erase(polys.begin() + long(b));
                            changed = true;
                        }
                        break;
                    }
                }
            }
    }
}

// Try to find the enclosed area around `hit` in the lines lying in `pl`. On success the faces (counter-clockwise
// about pl.n) are in `pieces` and every arrangement vertex of the area in `cornerPts`.
bool areaInPlane(const Document& doc, const Plane& pl, const Vec3& hit, std::vector<std::vector<Vec3>>& pieces,
                 std::vector<Vec3>& cornerPts) {
    // Basis in the plane.
    const Vec3 n = pl.n;
    Vec3 axis(1, 0, 0);
    if (std::fabs(n.x()) > 0.6f) axis = Vec3(0, 1, 0);
    const Vec3 u = Vec3::crossProduct(n, axis).normalized();
    const Vec3 v = Vec3::crossProduct(n, u);
    const Vec3 origin = n * float(pl.d);
    auto to2 = [&](const Vec3& p) { return P2{double(Vec3::dotProduct(p - origin, u)), double(Vec3::dotProduct(p - origin, v))}; };
    auto to3 = [&](const P2& p) { return origin + u * float(p.x) + v * float(p.y); };

    struct Seg {
        P2 a, b;
        Vec3 a3, b3;
    };
    std::vector<Seg> segs;
    for (const Edge& e : doc.edges()) {
        if (e.group != doc.context()) continue;  // a group's lines do not enclose loose areas
        if (std::fabs(Vec3::dotProduct(e.a, n) - pl.d) > 1.5e-3 || std::fabs(Vec3::dotProduct(e.b, n) - pl.d) > 1.5e-3) continue;
        const P2 a = to2(e.a), b = to2(e.b);
        if (std::hypot(a.x - b.x, a.y - b.y) < 1e-3) continue;
        segs.push_back({a, b, e.a, e.b});
    }
    if (segs.size() < 3 || segs.size() > 800) return false;

    // Vertices (merged within 0.5 mm) and sub-segments split where lines meet.
    std::vector<P2> vp;
    std::vector<Vec3> v3;
    auto vertexId = [&](const P2& p, const Vec3& p3) {
        for (size_t i = 0; i < vp.size(); ++i)
            if (std::hypot(vp[i].x - p.x, vp[i].y - p.y) < 5e-4) return int(i);
        vp.push_back(p);
        v3.push_back(p3);
        return int(vp.size()) - 1;
    };
    std::set<std::pair<int, int>> edgeSet;
    for (size_t i = 0; i < segs.size(); ++i) {
        std::vector<double> ts{0.0, 1.0};
        const Seg& s = segs[i];
        const double dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
        for (size_t j = 0; j < segs.size(); ++j) {
            if (i == j) continue;
            const Seg& o = segs[j];
            for (const P2* q : {&o.a, &o.b}) {  // an end of another line resting on this one
                double t;
                if (distToSeg(*q, s.a, s.b, &t) < 5e-4 && t > 1e-6 && t < 1.0 - 1e-6) ts.push_back(t);
            }
            const double ex = o.b.x - o.a.x, ey = o.b.y - o.a.y;  // crossing in the middle of both
            const double den = dx * ey - dy * ex;
            if (std::fabs(den) < 1e-12) continue;
            const double t = ((o.a.x - s.a.x) * ey - (o.a.y - s.a.y) * ex) / den;
            const double w = ((o.a.x - s.a.x) * dy - (o.a.y - s.a.y) * dx) / den;
            if (t > 1e-6 && t < 1.0 - 1e-6 && w > 1e-6 && w < 1.0 - 1e-6) ts.push_back(t);
        }
        std::sort(ts.begin(), ts.end());
        int prev = -1;
        for (double t : ts) {
            const P2 p{s.a.x + dx * t, s.a.y + dy * t};
            const Vec3 p3 = t <= 0.0 ? s.a3 : (t >= 1.0 ? s.b3 : to3(p));
            const int id = vertexId(p, p3);
            if (prev >= 0 && id != prev) edgeSet.insert({std::min(prev, id), std::max(prev, id)});
            prev = id;
        }
    }

    // Graph; drop loose ends.
    const size_t V = vp.size();
    std::vector<std::set<int>> adj(V);
    for (const auto& e : edgeSet) {
        adj[size_t(e.first)].insert(e.second);
        adj[size_t(e.second)].insert(e.first);
    }
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < V; ++i)
            if (adj[i].size() == 1) {
                adj[size_t(*adj[i].begin())].erase(int(i));
                adj[i].clear();
                again = true;
            }
    }

    // Neighbours of each vertex in counter-clockwise order; trace the faces (interior on the left).
    std::vector<std::vector<int>> nb(V);
    for (size_t i = 0; i < V; ++i) {
        nb[i].assign(adj[i].begin(), adj[i].end());
        std::sort(nb[i].begin(), nb[i].end(), [&](int a, int b) {
            return std::atan2(vp[size_t(a)].y - vp[i].y, vp[size_t(a)].x - vp[i].x) <
                   std::atan2(vp[size_t(b)].y - vp[i].y, vp[size_t(b)].x - vp[i].x);
        });
    }
    const P2 h = to2(hit);
    std::set<std::pair<int, int>> visited;
    std::vector<std::vector<int>> loops;
    std::vector<double> loopArea;
    for (size_t s = 0; s < V; ++s)
        for (int t : nb[s]) {
            if (visited.count({int(s), t})) continue;
            std::vector<int> loop;
            int a = int(s), b = t;
            bool ok = true;
            while (!visited.count({a, b})) {
                visited.insert({a, b});
                loop.push_back(a);
                const auto& list = nb[size_t(b)];
                const auto it = std::find(list.begin(), list.end(), a);
                if (it == list.end()) { ok = false; break; }
                const size_t idx = size_t(it - list.begin());
                const int next = list[(idx + list.size() - 1) % list.size()];
                a = b;
                b = next;
                if (loop.size() > V * 4 + 8) { ok = false; break; }
            }
            if (!ok || loop.size() < 3) continue;
            std::vector<P2> poly;
            for (int id : loop) poly.push_back(vp[size_t(id)]);
            loopArea.push_back(signedArea(poly));
            loops.push_back(std::move(loop));
        }
    auto polyOf = [&](const std::vector<int>& loop) {
        std::vector<P2> poly;
        for (int id : loop) poly.push_back(vp[size_t(id)]);
        return poly;
    };

    // The smallest counter-clockwise loop around the point (clockwise loops are outsides).
    int bestLoop = -1;
    for (size_t i = 0; i < loops.size(); ++i) {
        if (loopArea[i] <= 1e-8 || (bestLoop >= 0 && loopArea[i] >= loopArea[size_t(bestLoop)])) continue;
        const std::vector<P2> poly = polyOf(loops[i]);
        if (!pointInPoly(poly, h)) continue;
        bool onLine = false;  // a point on a line is not inside an area
        for (size_t k = 0; k < poly.size(); ++k)
            if (distToSeg(h, poly[k], poly[(k + 1) % poly.size()]) < 1e-3) onLine = true;
        if (!onLine) bestLoop = int(i);
    }
    if (bestLoop < 0) return false;
    const std::vector<int>& best = loops[size_t(bestLoop)];
    const std::vector<P2> bestPoly = polyOf(best);

    // Islands inside it (loops that are not connected to it, e.g. the inner rectangle of a frame) are holes:
    // the area is the outline minus them. Only the outermost islands count (clockwise loop = its outside).
    std::set<int> bestIds(best.begin(), best.end());
    std::vector<size_t> holes;
    for (size_t i = 0; i < loops.size(); ++i) {
        if (loopArea[i] >= -1e-8) continue;
        bool shares = false;
        for (int id : loops[i]) shares = shares || bestIds.count(id) > 0;
        if (shares || !pointInPoly(bestPoly, vp[size_t(loops[i][0])])) continue;
        holes.push_back(i);
    }
    std::vector<size_t> top;
    for (size_t i : holes) {
        bool nested = false;
        for (size_t j : holes) {
            if (i == j) continue;
            std::vector<P2> pj = polyOf(loops[j]);
            std::reverse(pj.begin(), pj.end());  // counter-clockwise
            if (pointInPoly(pj, vp[size_t(loops[i][0])]) && std::fabs(loopArea[j]) > std::fabs(loopArea[i])) nested = true;
        }
        if (!nested) top.push_back(i);
    }

    // Corners that are not straight; the straight ones are put back afterwards (insertVertexOnEdges).
    auto cornersOf = [&](const std::vector<int>& loop) {
        std::vector<int> c;
        for (size_t i = 0; i < loop.size(); ++i) {
            const P2& p0 = vp[size_t(loop[(i + loop.size() - 1) % loop.size()])];
            const P2& p1 = vp[size_t(loop[i])];
            const P2& p2 = vp[size_t(loop[(i + 1) % loop.size()])];
            const double cr = cross2(p0, p1, p2);
            const double l = std::hypot(p1.x - p0.x, p1.y - p0.y) * std::hypot(p2.x - p1.x, p2.y - p1.y);
            if (std::fabs(cr) > 1e-6 * std::max(l, 1e-9)) c.push_back(loop[i]);
        }
        return c;
    };
    std::vector<int> poly = cornersOf(best);
    if (poly.size() < 3) return false;
    double wantArea = signedArea(bestPoly);
    std::vector<std::vector<int>> holeLoops;
    for (size_t i : top) {
        std::vector<int> hc = cornersOf(loops[i]);
        if (hc.size() < 3) return false;
        holeLoops.push_back(std::move(hc));
        wantArea += loopArea[i];  // negative
    }

    // Join each hole to the outline with a bridge (a segment that crosses no line), giving one polygon.
    auto crosses = [&](const P2& a, const P2& b, const P2& c, const P2& d) {  // proper crossing of ab and cd
        const double d1 = cross2(a, b, c), d2 = cross2(a, b, d), d3 = cross2(c, d, a), d4 = cross2(c, d, b);
        return ((d1 > 1e-12 && d2 < -1e-12) || (d1 < -1e-12 && d2 > 1e-12)) && ((d3 > 1e-12 && d4 < -1e-12) || (d3 < -1e-12 && d4 > 1e-12));
    };
    while (!holeLoops.empty()) {
        double bestD = std::numeric_limits<double>::max();
        size_t bi = 0, bh = 0, bk = 0;
        bool found = false;
        for (size_t hi = 0; hi < holeLoops.size(); ++hi)
            for (size_t k = 0; k < holeLoops[hi].size(); ++k)
                for (size_t i = 0; i < poly.size(); ++i) {
                    const P2& A = vp[size_t(poly[i])];
                    const P2& B = vp[size_t(holeLoops[hi][k])];
                    const double d = std::hypot(A.x - B.x, A.y - B.y);
                    if (d >= bestD) continue;
                    bool clear = true;
                    for (size_t e = 0; e < poly.size() && clear; ++e)
                        clear = !crosses(A, B, vp[size_t(poly[e])], vp[size_t(poly[(e + 1) % poly.size()])]);
                    for (size_t oh = 0; oh < holeLoops.size() && clear; ++oh)
                        for (size_t e = 0; e < holeLoops[oh].size() && clear; ++e)
                            clear = !crosses(A, B, vp[size_t(holeLoops[oh][e])], vp[size_t(holeLoops[oh][(e + 1) % holeLoops[oh].size()])]);
                    // the middle of the bridge must be inside the area, not in another hole
                    if (clear) {
                        const P2 mid{(A.x + B.x) * 0.5, (A.y + B.y) * 0.5};
                        if (!pointInPoly(bestPoly, mid)) clear = false;
                        for (size_t oh = 0; oh < holeLoops.size() && clear; ++oh) {
                            if (pointInPoly(polyOf(holeLoops[oh]), mid)) clear = false;
                        }
                    }
                    if (!clear) continue;
                    bestD = d;
                    bi = i;
                    bh = hi;
                    bk = k;
                    found = true;
                }
        if (!found) return false;
        std::vector<int> merged;
        for (size_t i = 0; i <= bi; ++i) merged.push_back(poly[i]);
        const std::vector<int>& H = holeLoops[bh];
        for (size_t k = 0; k <= H.size(); ++k) merged.push_back(H[(bk + k) % H.size()]);  // ends back at the bridge corner
        for (size_t i = bi; i < poly.size(); ++i) merged.push_back(poly[i]);
        poly = std::move(merged);
        holeLoops.erase(holeLoops.begin() + long(bh));
    }

    std::vector<std::vector<int>> tris;
    if (!triangulate(vp, poly, tris)) return false;
    double got = 0;
    for (const auto& t : tris) {
        std::vector<P2> tp;
        for (int id : t) tp.push_back(vp[size_t(id)]);
        got += signedArea(tp);
    }
    if (std::fabs(got - wantArea) > 1e-6 * std::max(1.0, std::fabs(wantArea))) return false;  // degenerate: do nothing
    mergeConvex(vp, tris);
    for (const auto& pl : tris) {
        std::vector<Vec3> f;
        for (int id : pl) f.push_back(v3[size_t(id)]);
        pieces.push_back(std::move(f));
    }
    for (int id : best) cornerPts.push_back(v3[size_t(id)]);
    for (size_t i : top)
        for (int id : loops[i]) cornerPts.push_back(v3[size_t(id)]);
    return true;
}

}  // namespace

int fillEnclosedArea(Document& doc, const Ray& ray, std::vector<int>* added) {
    const FaceHit fh = pickFace(doc, ray);
    const double tFace = fh.index >= 0 ? double(fh.t) : std::numeric_limits<double>::max();

    struct Cand {
        double t;
        Plane pl;
    };
    std::vector<Cand> cands;
    for (const Plane& pl : candidatePlanes(doc)) {
        const double den = Vec3::dotProduct(pl.n, ray.d);
        if (std::fabs(den) < 1e-5) continue;
        const double t = (pl.d - Vec3::dotProduct(pl.n, ray.o)) / den;
        if (t <= 1e-4 || t >= tFace - 1e-3) continue;  // behind the eye, or hidden behind a face
        cands.push_back({t, pl});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.t < b.t; });

    for (const Cand& c : cands) {
        const Vec3 hit = ray.o + ray.d * float(c.t);
        std::vector<std::vector<Vec3>> pieces;
        std::vector<Vec3> corners;
        if (!areaInPlane(doc, c.pl, hit, pieces, corners)) continue;

        // Already a face there (a face in this plane that holds the point)?
        bool exists = false;
        for (const Face& F : doc.faces()) {
            if (F.group != doc.context()) continue;
            if (std::fabs(Vec3::dotProduct(F.normal(), c.pl.n)) < 0.9999f ||
                std::fabs(Vec3::dotProduct(F.verts[0], c.pl.n) - c.pl.d) > 2e-3)
                continue;
            for (size_t k = 0, inside = 0; k < F.verts.size(); ++k) {
                const Vec3 e = F.verts[(k + 1) % F.verts.size()] - F.verts[k];
                if (Vec3::dotProduct(Vec3::crossProduct(e, hit - F.verts[k]), F.normal()) >= 0.f) ++inside;
                if (inside == F.verts.size()) exists = true;
            }
        }
        if (exists) continue;

        int count = 0;
        for (auto& poly : pieces) {
            Face f;
            f.verts = poly;
            const Vec3 fn = f.normal();
            const bool flip = std::fabs(fn.z()) > 1e-3f ? fn.z() < 0.f : Vec3::dotProduct(fn, ray.d) > 0.f;
            if (flip) std::reverse(f.verts.begin(), f.verts.end());
            const int idx = doc.addFace(std::move(f), /*withBoundaryEdges=*/false);
            if (idx >= 0) {
                doc.orientFace(idx);  // like its neighbors; a solid it closes faces outward
                ++count;
                if (added) added->push_back(idx);
            }
        }
        for (const Vec3& p : corners) doc.insertVertexOnEdges(p);  // straight corners join the faces too
        return count;
    }
    return 0;
}
