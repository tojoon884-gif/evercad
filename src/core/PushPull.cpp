#include "core/PushPull.h"

#include "core/ConvexSplit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

namespace {

constexpr float kPlaneTol = 2e-3f;  // a point this close to a plane lies on it (as elsewhere in Document)
constexpr double kWeld = 1e-4;      // plane coordinates closer than this are one point
constexpr float kLen = 1e-4f;       // shorter overlaps do not count

using P2 = std::array<double, 2>;
using Seg = std::pair<Vec3, Vec3>;

struct Plane {
    Vec3 o, n;  // n has unit length
};

bool onPlane(const Vec3& p, const Plane& P) { return std::fabs(Vec3::dotProduct(p - P.o, P.n)) <= kPlaneTol; }

bool faceOnPlane(const Face& f, const Plane& P) {
    if (f.verts.size() < 3) return false;
    for (const Vec3& v : f.verts)  // corners first: far cheaper than the normal, and most faces fail here
        if (!onPlane(v, P)) return false;
    return std::fabs(Vec3::dotProduct(f.normal(), P.n)) >= 0.9999f;
}

bool edgeOnPlane(const Edge& e, const Plane& P) { return onPlane(e.a, P) && onPlane(e.b, P); }

bool samePlane(const Plane& a, const Plane& b) {
    return std::fabs(Vec3::dotProduct(a.n, b.n)) > 0.9999f && onPlane(b.o, a);
}

// The part of [a, b] covered by [c, d], as parameters (distance from a) t0 < t1; false when they are not collinear
// or do not overlap.
bool overlapRange(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, float& t0, float& t1) {
    for (int k = 0; k < 3; ++k)  // quick reject: the boxes around the two segments do not meet
        if (std::min(c[k], d[k]) > std::max(a[k], b[k]) + kPlaneTol || std::max(c[k], d[k]) < std::min(a[k], b[k]) - kPlaneTol)
            return false;
    const Vec3 ab = b - a;
    const float L = ab.length();
    if (L < 1e-6f) return false;
    const Vec3 u = ab / L;
    auto off = [&](const Vec3& p) {
        const Vec3 w = p - a;
        return (w - u * Vec3::dotProduct(w, u)).length();
    };
    if (off(c) > kPlaneTol || off(d) > kPlaneTol) return false;
    t0 = Vec3::dotProduct(c - a, u);
    t1 = Vec3::dotProduct(d - a, u);
    if (t0 > t1) std::swap(t0, t1);
    t0 = std::max(t0, 0.f);
    t1 = std::min(t1, L);
    return t1 - t0 > kLen;
}

float overlapLength(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    float t0, t1;
    return overlapRange(a, b, c, d, t0, t1) ? t1 - t0 : 0.f;
}

// True if a side of `f` runs along part of [a, b].
bool faceRunsAlong(const Face& f, const Vec3& a, const Vec3& b) {
    const size_t c = f.verts.size();
    for (size_t k = 0; k < c; ++k)
        if (overlapLength(a, b, f.verts[k], f.verts[(k + 1) % c]) > kLen) return true;
    return false;
}

// The parts of [a, b] that none of `by` covers.
std::vector<Seg> uncoveredParts(const Vec3& a, const Vec3& b, const std::vector<Seg>& by) {
    const float L = (b - a).length();
    std::vector<std::pair<float, float>> iv;
    for (const Seg& s : by) {
        float t0, t1;
        if (overlapRange(a, b, s.first, s.second, t0, t1)) iv.push_back({t0, t1});
    }
    std::sort(iv.begin(), iv.end());
    std::vector<Seg> out;
    const Vec3 u = (b - a) / L;
    float at = 0.f;
    for (const auto& r : iv) {
        if (r.first - at > kLen) out.push_back({at == 0.f ? a : a + u * at, a + u * r.first});
        at = std::max(at, r.second);
    }
    if (L - at > kLen) out.push_back({at == 0.f ? a : a + u * at, b});
    return out;
}

// The outline of a soft surface: the sides of its faces that no other face of the surface shares. Each segment runs
// counter-clockwise about the surface normal (the surface lies on its left).
std::vector<Seg> outlineOf(const std::vector<Face>& faces, const std::vector<int>& S) {
    std::vector<Seg> out;
    for (int i : S) {
        const Face& f = faces[size_t(i)];
        std::vector<Seg> others;
        for (int j : S)
            if (j != i) {
                const Face& o = faces[size_t(j)];
                for (size_t k = 0; k < o.verts.size(); ++k) others.push_back({o.verts[k], o.verts[(k + 1) % o.verts.size()]});
            }
        for (size_t k = 0; k < f.verts.size(); ++k) {
            const std::vector<Seg> parts = uncoveredParts(f.verts[k], f.verts[(k + 1) % f.verts.size()], others);
            out.insert(out.end(), parts.begin(), parts.end());
        }
    }
    return out;
}

// ---- 2D helpers in a plane's own coordinates

struct Frame {
    Plane P;
    Vec3 u, v;  // u x v = n, so counter-clockwise in (u, v) is counter-clockwise about n
    explicit Frame(const Plane& p) : P(p) {
        const Vec3 axis = std::fabs(p.n.x()) < 0.6f ? Vec3(1, 0, 0) : (std::fabs(p.n.y()) < 0.6f ? Vec3(0, 1, 0) : Vec3(0, 0, 1));
        u = Vec3::crossProduct(p.n, axis).normalized();
        v = Vec3::crossProduct(p.n, u);
    }
    P2 to2(const Vec3& p) const {
        const Vec3 d = p - P.o;
        return {double(Vec3::dotProduct(d, u)), double(Vec3::dotProduct(d, v))};
    }
};

double area2(const std::vector<P2>& p) {
    double s = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const P2& a = p[i];
        const P2& b = p[(i + 1) % p.size()];
        s += a[0] * b[1] - b[0] * a[1];
    }
    return s / 2;
}

double cross2(const P2& o, const P2& a, const P2& b) { return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]); }

// Area shared by two convex polygons (any winding).
double convexOverlap(const std::vector<P2>& a0, const std::vector<P2>& b0) {
    if (a0.size() < 3 || b0.size() < 3) return 0;
    for (int k = 0; k < 2; ++k) {  // quick reject: the boxes around them do not overlap
        double alo = a0[0][k], ahi = alo, blo = b0[0][k], bhi = blo;
        for (const P2& p : a0) alo = std::min(alo, p[k]), ahi = std::max(ahi, p[k]);
        for (const P2& p : b0) blo = std::min(blo, p[k]), bhi = std::max(bhi, p[k]);
        if (alo >= bhi - 1e-9 || blo >= ahi - 1e-9) return 0;
    }
    std::vector<P2> a = a0, b = b0;
    if (area2(a) < 0) std::reverse(a.begin(), a.end());
    if (area2(b) < 0) std::reverse(b.begin(), b.end());
    std::vector<P2> out = std::move(a);
    for (size_t i = 0; i < b.size() && !out.empty(); ++i) {
        const P2 A = b[i], B = b[(i + 1) % b.size()];
        std::vector<P2> in;
        in.swap(out);
        for (size_t k = 0; k < in.size(); ++k) {
            const P2 p = in[k], q = in[(k + 1) % in.size()];
            const double sp = cross2(A, B, p), sq = cross2(A, B, q);
            if (sp >= 0) out.push_back(p);
            if ((sp >= 0) != (sq >= 0)) {
                const double t = sp / (sp - sq);
                out.push_back({p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t});
            }
        }
    }
    return out.size() >= 3 ? std::fabs(area2(out)) : 0.0;
}

double convexOverlap3(const std::vector<Vec3>& a, const std::vector<Vec3>& b, const Frame& fr) {
    std::vector<P2> pa, pb;
    for (const Vec3& p : a) pa.push_back(fr.to2(p));
    for (const Vec3& p : b) pb.push_back(fr.to2(p));
    return convexOverlap(pa, pb);
}

// ---- the planar arrangement of a plane's lines

struct Arrangement {
    std::vector<P2> pts;
    std::vector<Vec3> pts3;  // the same points in 3D (exact for the ends of the lines)
    struct Piece {
        int a, b;               // point ids
        std::vector<int> srcs;  // indices (into the input lines) of every line this piece lies on
        int src = -1;           // the one it is given back to
        double t0 = 0;          // parameter of `a` along that line (for sorting)
    };
    std::vector<Piece> pieces;
    // Half-edge 2k runs a -> b, 2k + 1 runs b -> a; each has the cycle it belongs to.
    std::vector<int> next, cycleOf;
    std::vector<std::vector<int>> cycles;  // half-edges in order
    std::vector<double> cycleArea;

    int pointId(const P2& p, const Vec3& p3) {
        for (size_t i = 0; i < pts.size(); ++i)
            if (std::fabs(pts[i][0] - p[0]) < kWeld && std::fabs(pts[i][1] - p[1]) < kWeld) return int(i);
        pts.push_back(p);
        pts3.push_back(p3);
        return int(pts.size()) - 1;
    }
    int from(int h) const { return h % 2 == 0 ? pieces[size_t(h / 2)].a : pieces[size_t(h / 2)].b; }
    int to(int h) const { return h % 2 == 0 ? pieces[size_t(h / 2)].b : pieces[size_t(h / 2)].a; }

    void build(const std::vector<Seg>& lines, const Frame& fr) {
        const size_t n = lines.size();
        std::vector<P2> A(n), B(n);
        for (size_t i = 0; i < n; ++i) {
            A[i] = fr.to2(lines[i].first);
            B[i] = fr.to2(lines[i].second);
        }
        std::vector<std::vector<double>> cuts(n, std::vector<double>{0.0, 1.0});
        for (size_t i = 0; i < n; ++i) {
            const P2 r{B[i][0] - A[i][0], B[i][1] - A[i][1]};
            const double li = std::hypot(r[0], r[1]);
            if (li < kWeld) continue;
            for (size_t j = i + 1; j < n; ++j) {
                const P2 s{B[j][0] - A[j][0], B[j][1] - A[j][1]};
                const double lj = std::hypot(s[0], s[1]);
                if (lj < kWeld) continue;
                const P2 qp{A[j][0] - A[i][0], A[j][1] - A[i][1]};
                const double d = r[0] * s[1] - r[1] * s[0];
                if (std::fabs(d) > 1e-9 * li * lj) {
                    const double t = (qp[0] * s[1] - qp[1] * s[0]) / d;
                    const double u = (qp[0] * r[1] - qp[1] * r[0]) / d;
                    const double ei = kWeld / li, ej = kWeld / lj;
                    if (t > -ei && t < 1 + ei && u > -ej && u < 1 + ej) {
                        cuts[i].push_back(std::clamp(t, 0.0, 1.0));
                        cuts[j].push_back(std::clamp(u, 0.0, 1.0));
                    }
                } else if (std::fabs(qp[0] * r[1] - qp[1] * r[0]) / li < kWeld) {
                    // Collinear: each one is cut where the other one ends.
                    auto param = [](const P2& o, const P2& dir, double l2, const P2& p) {
                        return ((p[0] - o[0]) * dir[0] + (p[1] - o[1]) * dir[1]) / l2;
                    };
                    for (const P2& p : {A[j], B[j]}) {
                        const double t = param(A[i], r, li * li, p);
                        if (t > 0 && t < 1) cuts[i].push_back(t);
                    }
                    for (const P2& p : {A[i], B[i]}) {
                        const double t = param(A[j], s, lj * lj, p);
                        if (t > 0 && t < 1) cuts[j].push_back(t);
                    }
                }
            }
        }
        std::map<std::pair<int, int>, int> byEnds;
        for (size_t i = 0; i < n; ++i) {
            std::vector<double>& c = cuts[i];
            std::sort(c.begin(), c.end());
            std::vector<int> ids;
            std::vector<double> ts;
            for (double t : c) {
                const P2 p{A[i][0] + (B[i][0] - A[i][0]) * t, A[i][1] + (B[i][1] - A[i][1]) * t};
                const Vec3 p3 = t <= 0 ? lines[i].first : (t >= 1 ? lines[i].second : lines[i].first + (lines[i].second - lines[i].first) * float(t));
                const int id = pointId(p, p3);
                if (ids.empty() || ids.back() != id) {
                    ids.push_back(id);
                    ts.push_back(t);
                }
            }
            for (size_t k = 0; k + 1 < ids.size(); ++k) {
                const std::pair<int, int> key{std::min(ids[k], ids[k + 1]), std::max(ids[k], ids[k + 1])};
                const auto f = byEnds.find(key);
                if (f != byEnds.end()) {
                    pieces[size_t(f->second)].srcs.push_back(int(i));
                    continue;
                }
                Piece pc;
                pc.a = ids[k];
                pc.b = ids[k + 1];
                pc.srcs = {int(i)};
                pc.src = int(i);
                pc.t0 = ts[k];
                byEnds[key] = int(pieces.size());
                pieces.push_back(pc);
            }
        }
        // Faces of the arrangement: at each point the half-edges leaving it, counter-clockwise; following a
        // half-edge, the next one is the first clockwise from the way back, which keeps the face on the left.
        std::vector<std::vector<int>> out(pts.size());
        for (size_t k = 0; k < pieces.size(); ++k) {
            out[size_t(pieces[k].a)].push_back(int(2 * k));
            out[size_t(pieces[k].b)].push_back(int(2 * k + 1));
        }
        std::vector<double> ang(2 * pieces.size());
        for (size_t h = 0; h < ang.size(); ++h) {
            const P2& p = pts[size_t(from(int(h)))];
            const P2& q = pts[size_t(to(int(h)))];
            ang[h] = std::atan2(q[1] - p[1], q[0] - p[0]);
        }
        std::vector<int> posAt(2 * pieces.size());
        for (auto& o : out) {
            std::sort(o.begin(), o.end(), [&](int x, int y) { return ang[size_t(x)] < ang[size_t(y)]; });
            for (size_t i = 0; i < o.size(); ++i) posAt[size_t(o[i])] = int(i);
        }
        next.assign(2 * pieces.size(), -1);
        for (size_t h = 0; h < next.size(); ++h) {
            const int twin = int(h ^ 1);
            const std::vector<int>& o = out[size_t(to(int(h)))];
            next[h] = o[size_t((posAt[size_t(twin)] - 1 + int(o.size())) % int(o.size()))];
        }
        cycleOf.assign(next.size(), -1);
        for (size_t h = 0; h < next.size(); ++h) {
            if (cycleOf[h] >= 0) continue;
            std::vector<int> cyc;
            int x = int(h);
            while (cycleOf[size_t(x)] < 0) {
                cycleOf[size_t(x)] = int(cycles.size());
                cyc.push_back(x);
                x = next[size_t(x)];
            }
            std::vector<P2> poly;
            for (int e : cyc) poly.push_back(pts[size_t(from(e))]);
            cycleArea.push_back(area2(poly));
            cycles.push_back(std::move(cyc));
        }
    }

    // The points of a cycle with back-and-forth spurs (a line ending inside the region) taken out.
    std::vector<int> loopPoints(int c) const {
        std::vector<int> v;
        for (int h : cycles[size_t(c)]) v.push_back(from(h));
        bool changed = true;
        while (changed && v.size() >= 3) {
            changed = false;
            for (size_t i = 0; i < v.size() && v.size() >= 3; ++i) {
                const size_t p = (i + v.size() - 1) % v.size(), q = (i + 1) % v.size();
                if (v[p] == v[q]) {  // ... a -> b -> a ...: drop b and one a
                    const size_t hi = std::max(i, q), lo = std::min(i, q);
                    v.erase(v.begin() + long(hi));
                    v.erase(v.begin() + long(lo));
                    changed = true;
                    break;
                }
                if (v[i] == v[q]) {
                    v.erase(v.begin() + long(q));
                    changed = true;
                    break;
                }
            }
        }
        if (v.size() < 3) v.clear();
        return v;
    }
};

bool insidePolygon(const std::vector<P2>& poly, const P2& p) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const P2& a = poly[i];
        const P2& b = poly[j];
        if ((a[1] > p[1]) != (b[1] > p[1]) && p[0] < (b[0] - a[0]) * (p[1] - a[1]) / (b[1] - a[1]) + a[0]) in = !in;
    }
    return in;
}

struct OpInfo {
    int group = -1;
    std::vector<Face> preFaces;  // the group's faces before the push
    std::vector<Edge> preEdges;  // the group's lines before the push
    Plane capPlane;
    std::vector<Seg> capRim;
    bool removing = false;  // a bordered surface pushed into the solid: the sweep empties space
    bool solid = false;     // ... and the surface meets faces at an angle (it is not a flat sheet)
};

int facingOn(const Face& f, const Plane& P) { return Vec3::dotProduct(f.normal(), P.n) > 0 ? 1 : -1; }

bool insideConvexFace(const Face& f, const Vec3& p, const Vec3& n) {
    const size_t c = f.verts.size();
    for (size_t i = 0; i < c; ++i) {
        const Vec3& a = f.verts[i];
        const Vec3& b = f.verts[(i + 1) % c];
        if (Vec3::dotProduct(Vec3::crossProduct(b - a, p - a), n) < -1e-7f * std::max(1.f, (b - a).length())) return false;
    }
    return true;
}

// Ray parity: is `p` inside the solid the faces bound? A few rays in different directions vote (none straight down,
// so a box standing open in a hole of the ground still counts as closed around its inside).
bool insideSolid(const Vec3& p, const std::vector<Face>& faces) {
    static const Vec3 dirs[5] = {Vec3(1.f, 0.1234f, 0.0567f).normalized(), Vec3(-1.f, 0.0731f, -0.0419f).normalized(),
                                 Vec3(0.0613f, 1.f, 0.1129f).normalized(), Vec3(-0.0877f, -1.f, 0.0391f).normalized(),
                                 Vec3(0.0451f, 0.0923f, 1.f).normalized()};
    int votes = 0;
    for (const Vec3& d : dirs) {
        int crossings = 0;
        for (const Face& f : faces) {
            if (f.verts.size() < 3) continue;
            const Vec3 n = f.normal();
            const float den = Vec3::dotProduct(n, d);
            if (std::fabs(den) < 1e-9f) continue;
            const float t = Vec3::dotProduct(f.verts[0] - p, n) / den;
            if (t <= 1e-6f) continue;
            if (insideConvexFace(f, p + d * t, n)) ++crossings;
        }
        if (crossings % 2) ++votes;
    }
    return votes >= 3;
}

// The regions between a plane's lines and how the plane's faces cover them.
struct PlaneAnalysis {
    Arrangement arr;
    std::vector<int> regionOfCycle;  // cycle -> region (-1: outside everything)
    struct Region {
        std::vector<std::vector<Vec3>> pieces;  // convex, counter-clockwise about the plane normal
        double area = 0;
        int sign = 0;                 // +1 / -1: a face facing along / against the normal; 0: no face
        int donor = -1;               // face whose look the region takes
        std::vector<int> covers;      // positions in faceIdx of the faces lying on it
        std::vector<double> shared;   // ... and how much of each lies on it
        double signedCover = 0;       // covered area, counted + / - by facing
        bool clean = false;           // the faces there are exactly this region, all facing its way
    };
    std::vector<Region> regions;
    std::vector<double> faceArea, faceCovered;  // per faceIdx entry

    void run(const std::vector<Seg>& lines, const std::vector<Face>& F, const std::vector<int>& faceIdx, const Frame& fr) {
        const Plane& P = fr.P;
        arr.build(lines, fr);
        const size_t nc = arr.cycles.size();
        regionOfCycle.assign(nc, -1);
        std::vector<int> regionCycles;
        const double minArea = 1e-8;
        for (size_t c = 0; c < nc; ++c)
            if (arr.cycleArea[c] > minArea) {
                regionOfCycle[c] = int(regionCycles.size());
                regionCycles.push_back(int(c));
            }
        // Clockwise cycles are the outsides of connected groups of lines: holes in the region around them.
        std::vector<std::vector<P2>> regionPoly(regionCycles.size());
        for (size_t r = 0; r < regionCycles.size(); ++r)
            for (int h : arr.cycles[size_t(regionCycles[r])]) regionPoly[r].push_back(arr.pts[size_t(arr.from(h))]);
        std::vector<std::vector<int>> holesOf(regionCycles.size());
        for (size_t c = 0; c < nc; ++c) {
            if (arr.cycleArea[c] > minArea) continue;
            const int h = arr.cycles[c][0];
            const P2& a = arr.pts[size_t(arr.from(h))];
            const P2& b = arr.pts[size_t(arr.to(h))];
            const double l = std::hypot(b[0] - a[0], b[1] - a[1]);
            const P2 probe{(a[0] + b[0]) / 2 - (b[1] - a[1]) / l * 1e-3, (a[1] + b[1]) / 2 + (b[0] - a[0]) / l * 1e-3};
            int best = -1;
            for (size_t r = 0; r < regionCycles.size(); ++r)
                if (insidePolygon(regionPoly[r], probe) &&
                    (best < 0 || arr.cycleArea[size_t(regionCycles[r])] < arr.cycleArea[size_t(regionCycles[size_t(best)])]))
                    best = int(r);
            regionOfCycle[c] = best;
            if (best >= 0 && arr.cycleArea[c] < -minArea) holesOf[size_t(best)].push_back(int(c));
        }

        faceArea.assign(faceIdx.size(), 0);
        faceCovered.assign(faceIdx.size(), 0);
        std::vector<std::vector<P2>> face2(faceIdx.size());
        using Box = std::array<double, 4>;  // x lo, x hi, y lo, y hi
        auto boxOf = [](const std::vector<P2>& q) {
            Box b{q[0][0], q[0][0], q[0][1], q[0][1]};
            for (const P2& p : q) b = {std::min(b[0], p[0]), std::max(b[1], p[0]), std::min(b[2], p[1]), std::max(b[3], p[1])};
            return b;
        };
        auto meet = [](const Box& a, const Box& b) { return a[0] < b[1] - 1e-9 && b[0] < a[1] - 1e-9 && a[2] < b[3] - 1e-9 && b[2] < a[3] - 1e-9; };
        std::vector<Box> faceBox(faceIdx.size());
        for (size_t k = 0; k < faceIdx.size(); ++k) {
            for (const Vec3& p : F[size_t(faceIdx[k])].verts) face2[k].push_back(fr.to2(p));
            faceArea[k] = std::fabs(area2(face2[k]));
            if (!face2[k].empty()) faceBox[k] = boxOf(face2[k]);
        }
        regions.assign(regionCycles.size(), Region{});
        for (size_t r = 0; r < regions.size(); ++r) {
            Region& R = regions[r];
            std::vector<std::vector<Point3d>> loops;
            auto addLoop = [&](int c) {
                std::vector<Point3d> l;
                for (int id : arr.loopPoints(c)) {
                    const Vec3& p = arr.pts3[size_t(id)];
                    l.push_back({double(p.x()), double(p.y()), double(p.z())});
                }
                if (l.size() >= 3) loops.push_back(std::move(l));
            };
            addLoop(regionCycles[r]);
            if (loops.empty()) continue;
            for (int c : holesOf[r]) addLoop(c);
            const auto pieces = splitIntoConvex(loops, {double(P.n.x()), double(P.n.y()), double(P.n.z())});
            std::vector<double> shared(faceIdx.size(), 0);
            for (const auto& pc : pieces) {
                std::vector<Vec3> v;
                std::vector<P2> v2;
                for (const Point3d& p : pc) {
                    v.push_back(Vec3(float(p[0]), float(p[1]), float(p[2])));
                    v2.push_back(fr.to2(v.back()));
                }
                R.area += std::fabs(area2(v2));
                if (v2.size() < 3) continue;
                const Box pb = boxOf(v2);
                for (size_t k = 0; k < faceIdx.size(); ++k)
                    if (face2[k].size() >= 3 && meet(pb, faceBox[k])) shared[k] += convexOverlap(v2, face2[k]);
                R.pieces.push_back(std::move(v));
            }
            if (R.area < 1e-8) continue;
            // Count the faces with their facing: back to back they cancel.
            double signedCover = 0, best = 0;
            for (size_t k = 0; k < faceIdx.size(); ++k) {
                if (shared[k] < 1e-8) continue;
                signedCover += facingOn(F[size_t(faceIdx[k])], P) * shared[k];
                faceCovered[k] += shared[k];
                R.covers.push_back(int(k));
                R.shared.push_back(shared[k]);
            }
            R.signedCover = signedCover;
            const long s = std::lround(signedCover / R.area);
            R.sign = s > 0 ? 1 : (s < 0 ? -1 : 0);
            double sum = 0;
            bool clean = R.sign != 0;
            for (int k : R.covers) {
                const Face& f = F[size_t(faceIdx[size_t(k)])];
                const bool along = facingOn(f, P) == R.sign;
                if (along && shared[size_t(k)] > best) {
                    best = shared[size_t(k)];
                    R.donor = faceIdx[size_t(k)];
                }
                clean = clean && along && shared[size_t(k)] > faceArea[size_t(k)] - 1e-6 * std::max(1.0, faceArea[size_t(k)]);
                sum += faceArea[size_t(k)];
            }
            R.clean = clean && std::fabs(sum - R.area) < 1e-6 * std::max(1.0, R.area);
        }
    }
    int sideSign(int h) const {
        const int r = regionOfCycle[size_t(arr.cycleOf[size_t(h)])];
        return r >= 0 ? regions[size_t(r)].sign : 0;
    }
};

// A push into a solid only makes surface where material is left behind it. A region only this push's new faces
// cover (nothing was there before) keeps its face when:
//  * the plane already carries faces facing the same way (the ground filling in where a wall moved off it);
//  * otherwise only if the solid is behind it (ray parity on the faces before the push), so a pocket's floor and
//    walls stay, but nothing is left standing in the air of an opening the sweep passes (a door hole below a slot).
void materialRule(PlaneAnalysis& A, const Plane& P, const Frame& fr, const OpInfo& op) {
    if (!op.removing || !op.solid) return;
    std::vector<const Face*> before;
    for (const Face& f : op.preFaces)
        if (faceOnPlane(f, P)) before.push_back(&f);
    for (auto& R : A.regions) {
        if (R.sign == 0 || R.pieces.empty()) continue;
        double old = 0;
        size_t biggest = 0;
        double biggestArea = -1;
        for (size_t i = 0; i < R.pieces.size(); ++i) {
            for (const Face* f : before) old += convexOverlap3(R.pieces[i], f->verts, fr);
            std::vector<P2> q;
            for (const Vec3& p : R.pieces[i]) q.push_back(fr.to2(p));
            const double a = std::fabs(area2(q));
            if (a > biggestArea) {
                biggestArea = a;
                biggest = i;
            }
        }
        if (old > 1e-8) continue;  // there was surface here before: counting decides
        bool same = false;
        for (const Face* f : before) same = same || facingOn(*f, P) == R.sign;
        if (same) continue;
        Vec3 c;
        for (const Vec3& p : R.pieces[biggest]) c += p;
        c /= float(R.pieces[biggest].size());
        if (!insideSolid(c - P.n * (float(R.sign) * 5e-3f), op.preFaces)) R.sign = 0;
    }
}

// Rebuilds the faces and lines of `op.group` lying on plane P (see PushPull.h). Returns true if anything changed.
bool rebuildPlane(std::vector<Edge>& E, std::vector<Face>& F, const Plane& P, const OpInfo& op) {
    const Frame fr(P);
    std::vector<int> lineIdx;
    std::vector<Seg> lines;
    for (size_t i = 0; i < E.size(); ++i)
        if (E[i].group == op.group && edgeOnPlane(E[i], P)) {
            lineIdx.push_back(int(i));
            lines.push_back({E[i].a, E[i].b});
        }
    std::vector<int> faceIdx;
    for (size_t i = 0; i < F.size(); ++i)
        if (F[i].group == op.group && faceOnPlane(F[i], P)) faceIdx.push_back(int(i));
    if (lines.size() < 3) return false;

    PlaneAnalysis A;
    A.run(lines, F, faceIdx, fr);
    materialRule(A, P, fr, op);
    const Arrangement& arr = A.arr;

    // Lines: decide every piece of every line.
    const bool onCapPlane = samePlane(P, op.capPlane);
    std::vector<char> keep(arr.pieces.size(), 1);
    bool linesChanged = false;
    for (size_t k = 0; k < arr.pieces.size(); ++k) {
        const int sl = A.sideSign(int(2 * k)), sr = A.sideSign(int(2 * k + 1));
        if (sl != sr) continue;  // the edge of a face
        const Vec3& a = arr.pts3[size_t(arr.pieces[k].a)];
        const Vec3& b = arr.pts3[size_t(arr.pieces[k].b)];
        const float len = (b - a).length();
        bool creaseNow = false;
        for (const Face& f : F)
            if (f.group == op.group && faceRunsAlong(f, a, b) && !faceOnPlane(f, P)) {
                creaseNow = true;
                break;
            }
        if (creaseNow) continue;  // a face standing on this plane ends here
        bool fresh = true;
        for (const Edge& e : op.preEdges)
            if (overlapLength(a, b, e.a, e.b) > len - 1e-4f) {
                fresh = false;
                break;
            }
        bool wasCrease = false, wasBound = false;
        for (const Face& f : op.preFaces)
            if (faceRunsAlong(f, a, b)) {
                wasBound = true;
                if (!faceOnPlane(f, P)) wasCrease = true;
            }
        bool drop;
        if (sl == 0) {
            drop = fresh || wasBound;  // nothing on either side any more (a line the user drew there stays)
        } else {
            bool capRim = false;
            if (onCapPlane)
                for (const Seg& s : op.capRim)
                    if (overlapLength(a, b, s.first, s.second) > len - 1e-4f) capRim = true;
            drop = !capRim && (fresh || wasCrease);  // a seam the push made; a dividing line the user drew stays
        }
        if (drop) {
            keep[k] = 0;
            linesChanged = true;
        }
    }

    bool facesChanged = false;
    for (const auto& R : A.regions)
        if (R.sign != 0 ? !R.clean : !R.covers.empty()) facesChanged = true;
    if (!linesChanged && !facesChanged) return false;

    PlaneAnalysis B;  // the plane again without the lines that go
    const PlaneAnalysis* use = &A;
    std::vector<Edge> rebuilt;
    if (linesChanged) {
        // Give each line back what is kept of it, joined into as few lines as possible.
        std::vector<std::vector<int>> piecesOf(lines.size());
        for (size_t k = 0; k < arr.pieces.size(); ++k) piecesOf[size_t(arr.pieces[k].src)].push_back(int(k));
        for (size_t s = 0; s < lines.size(); ++s) {
            std::vector<int>& ps = piecesOf[s];
            std::sort(ps.begin(), ps.end(), [&](int x, int y) { return arr.pieces[size_t(x)].t0 < arr.pieces[size_t(y)].t0; });
            const Edge& src = E[size_t(lineIdx[s])];
            const Vec3 dir = src.b - src.a;
            int runStart = -1, runEnd = -1;
            auto flush = [&]() {
                if (runStart >= 0 && runStart != runEnd) {
                    Edge e = src;
                    e.a = arr.pts3[size_t(runStart)];
                    e.b = arr.pts3[size_t(runEnd)];
                    e.selected = false;
                    rebuilt.push_back(e);
                }
                runStart = runEnd = -1;
            };
            for (int k : ps) {
                const auto& pc = arr.pieces[size_t(k)];
                int pa = pc.a, pb = pc.b;
                if (Vec3::dotProduct(arr.pts3[size_t(pb)] - arr.pts3[size_t(pa)], dir) < 0) std::swap(pa, pb);
                if (!keep[size_t(k)]) {
                    flush();
                    continue;
                }
                if (runStart >= 0 && runEnd == pa) {
                    runEnd = pb;
                } else {
                    flush();
                    runStart = pa;
                    runEnd = pb;
                }
            }
            flush();
        }
        std::vector<Seg> kept;
        for (const Edge& e : rebuilt) kept.push_back({e.a, e.b});
        B.run(kept, F, faceIdx, fr);
        materialRule(B, P, fr, op);
        use = &B;
    }

    // Faces: every region that keeps a face gets it; faces on the plane that no region accounts for (their outline
    // is not drawn) are left alone.
    std::vector<char> removeFace(F.size(), 0);
    for (size_t k = 0; k < faceIdx.size(); ++k)
        if (A.faceCovered[k] > A.faceArea[k] * 0.99) removeFace[size_t(faceIdx[k])] = 1;
    std::vector<Face> newFaces;
    for (const auto& R : use->regions) {
        if (R.sign == 0) continue;
        if (R.clean && !linesChanged) {  // unchanged
            for (int k : R.covers) newFaces.push_back(F[size_t(faceIdx[size_t(k)])]);
            continue;
        }
        if (R.donor >= 0 && R.pieces.size() == 1 && R.covers.size() == 1 && R.clean) {
            newFaces.push_back(F[size_t(R.donor)]);  // exactly one face (a cap, a moved wall): kept with its snap center
            continue;
        }
        Face proto;
        if (R.donor >= 0) proto = F[size_t(R.donor)];
        proto.selected = false;
        proto.center = OptPoint{};
        proto.image.reset();  // new walls never get the picture
        proto.group = op.group;
        for (const std::vector<Vec3>& pc : R.pieces) {
            Face f = proto;
            f.verts = pc;
            if (R.sign < 0) std::reverse(f.verts.begin(), f.verts.end());
            newFaces.push_back(std::move(f));
        }
    }
    std::vector<Face> outF;
    outF.reserve(F.size() + newFaces.size());
    for (size_t i = 0; i < F.size(); ++i)
        if (!removeFace[i]) outF.push_back(std::move(F[i]));
    for (Face& f : newFaces) outF.push_back(std::move(f));
    F.swap(outF);

    if (linesChanged) {
        std::vector<Edge> outE;
        std::vector<char> onP(E.size(), 0);
        for (int i : lineIdx) onP[size_t(i)] = 1;
        for (size_t i = 0; i < E.size(); ++i)
            if (!onP[i]) outE.push_back(std::move(E[i]));
        for (Edge& e : rebuilt) outE.push_back(std::move(e));
        E.swap(outE);
    }
    return true;
}

// ---- tidying up the planes a push rebuilt

bool sameLook(const Edge& a, const Edge& b) { return a.color == b.color && a.hidden == b.hidden && !a.center.set && !b.center.set; }

bool onAnyPlane(const Vec3& p, const std::vector<Plane>& planes) {
    for (const Plane& P : planes)
        if (onPlane(p, P)) return true;
    return false;
}

// Joins two lines of the group that continue each other where nothing else meets them.
void joinLines(std::vector<Edge>& E, int group, const std::vector<Plane>& planes) {
    auto key = [](const Vec3& p) {
        auto q = [](float x) { return (long long)std::llround(double(x) * 1e4); };
        return std::array<long long, 3>{q(p.x()), q(p.y()), q(p.z())};
    };
    for (bool again = true; again;) {
        again = false;
        std::map<std::array<long long, 3>, std::vector<int>> at;  // end point -> lines of the group ending there
        for (size_t i = 0; i < E.size(); ++i)
            if (E[i].group == group) {
                at[key(E[i].a)].push_back(int(i));
                at[key(E[i].b)].push_back(int(i));
            }
        std::vector<char> dead(E.size(), 0), changed(E.size(), 0);
        for (const auto& kv : at) {
            if (kv.second.size() != 2) continue;
            const int i = kv.second[0], j = kv.second[1];
            if (i == j || dead[size_t(i)] || dead[size_t(j)] || changed[size_t(i)] || changed[size_t(j)]) continue;
            Edge& a = E[size_t(i)];
            const Edge& b = E[size_t(j)];
            if (!sameLook(a, b)) continue;
            const Vec3 p = key(a.a) == kv.first ? a.a : a.b;
            if (!onAnyPlane(p, planes)) continue;
            const Vec3 far1 = key(a.a) == kv.first ? a.b : a.a;
            const Vec3 far2 = key(b.a) == kv.first ? b.b : b.a;
            if (Vec3::dotProduct((p - far1).normalized(), (far2 - p).normalized()) < 0.99999f) continue;
            a.a = far1;
            a.b = far2;
            changed[size_t(i)] = 1;
            dead[size_t(j)] = 1;
            again = true;
        }
        if (again) {
            std::vector<Edge> out;
            for (size_t i = 0; i < E.size(); ++i)
                if (!dead[i]) out.push_back(std::move(E[i]));
            E.swap(out);
        }
    }
}

// Drops face corners that are not corners (three points in a row) where no line of the group ends.
void dropStraightCorners(std::vector<Face>& F, const std::vector<Edge>& E, int group, const std::vector<Plane>& planes) {
    for (Face& f : F) {
        if (f.group != group || f.verts.size() <= 3) continue;
        bool touched = false;
        for (const Plane& P : planes) touched = touched || faceOnPlane(f, P);
        if (!touched) continue;
        for (bool again = true; again && f.verts.size() > 3;) {
            again = false;
            const size_t c = f.verts.size();
            for (size_t i = 0; i < c; ++i) {
                const Vec3& a = f.verts[(i + c - 1) % c];
                const Vec3& p = f.verts[i];
                const Vec3& b = f.verts[(i + 1) % c];
                const Vec3 d1 = p - a, d2 = b - p;
                if (Vec3::crossProduct(d1, d2).length() > 1e-6f * std::max(1.f, d1.length() * d2.length()) || Vec3::dotProduct(d1, d2) <= 0)
                    continue;
                bool lineEnds = false;
                for (const Edge& e : E)
                    if (e.group == group && (nearlyEqual(e.a, p) || nearlyEqual(e.b, p))) {
                        lineEnds = true;
                        break;
                    }
                if (lineEnds) continue;
                f.verts.erase(f.verts.begin() + long(i));
                again = true;
                break;
            }
        }
    }
}

bool convexAbout(const std::vector<Vec3>& v, const Vec3& n) {
    const size_t c = v.size();
    for (size_t i = 0; i < c; ++i) {
        const Vec3 d1 = v[(i + 1) % c] - v[i], d2 = v[(i + 2) % c] - v[(i + 1) % c];
        if (Vec3::dotProduct(Vec3::crossProduct(d1, d2), n) < -1e-7f) return false;
    }
    return true;
}

// Joins neighbouring pieces of one surface (no line between them) when the union is still convex.
void joinPieces(std::vector<Face>& F, const std::vector<Edge>& E, int group, const std::vector<Plane>& planes) {
    auto key = [](const Vec3& a, const Vec3& b) {
        auto q = [](float x) { return (long long)std::llround(double(x) * 1e4); };
        return std::array<long long, 6>{q(a.x()), q(a.y()), q(a.z()), q(b.x()), q(b.y()), q(b.z())};
    };
    for (bool again = true; again;) {
        again = false;
        // Every side of the candidate faces, by its two ends in order: the neighbour across a side runs it backwards.
        std::map<std::array<long long, 6>, std::pair<int, int>> sides;  // -> (face, corner)
        std::vector<char> candidate(F.size(), 0);
        for (size_t i = 0; i < F.size(); ++i) {
            const Face& f = F[i];
            if (f.group != group || f.verts.size() < 3) continue;
            for (const Plane& P : planes)
                if (faceOnPlane(f, P)) {
                    candidate[i] = 1;
                    break;
                }
            if (!candidate[i]) continue;
            for (size_t k = 0; k < f.verts.size(); ++k) sides[key(f.verts[k], f.verts[(k + 1) % f.verts.size()])] = {int(i), int(k)};
        }
        std::vector<char> dead(F.size(), 0), changed(F.size(), 0);
        for (size_t i = 0; i < F.size(); ++i) {
            if (!candidate[i] || dead[i] || changed[i]) continue;
            const Face& A = F[i];
            const Vec3 n = A.normal();
            const size_t ca = A.verts.size();
            for (size_t k = 0; k < ca; ++k) {
                const Vec3& p = A.verts[k];
                const Vec3& q = A.verts[(k + 1) % ca];
                const auto it = sides.find(key(q, p));
                if (it == sides.end()) continue;
                const size_t j = size_t(it->second.first);
                if (j == i || dead[j] || changed[j]) continue;
                const Face& B = F[j];
                if (Vec3::dotProduct(B.normal(), n) < 0.9999f || B.color != A.color || B.hidden != A.hidden) continue;
                bool drawn = false;
                for (const Edge& e : E)
                    if (e.group == group && overlapLength(p, q, e.a, e.b) > kLen) {
                        drawn = true;
                        break;
                    }
                if (drawn) continue;
                const size_t cb = B.verts.size(), m = size_t(it->second.second);  // B.verts[m] = q, B.verts[m + 1] = p
                std::vector<Vec3> u;
                for (size_t t = 0; t < ca; ++t) u.push_back(A.verts[(k + 1 + t) % ca]);  // q ... p
                for (size_t t = 2; t < cb; ++t) u.push_back(B.verts[(m + t) % cb]);    // after p ... before q
                if (!convexAbout(u, n)) continue;
                F[i].verts = u;
                F[i].center = OptPoint{};
                changed[i] = 1;
                dead[j] = 1;
                again = true;
                break;
            }
        }
        if (again) {
            std::vector<Face> out;
            for (size_t i = 0; i < F.size(); ++i)
                if (!dead[i]) out.push_back(std::move(F[i]));
            F.swap(out);
        }
    }
}

void addLine(std::vector<Edge>& E, const Vec3& a, const Vec3& b, int group) {
    if (nearlyEqual(a, b)) return;
    for (const Edge& e : E)
        if (e.group == group && ((nearlyEqual(e.a, a) && nearlyEqual(e.b, b)) || (nearlyEqual(e.a, b) && nearlyEqual(e.b, a)))) return;
    Edge e;
    e.a = a;
    e.b = b;
    e.group = group;
    E.push_back(e);
}

// The faces of `idx` that are valid, in the group of the first one and in its plane, facing its way.
std::vector<int> surfaceOf(const std::vector<Face>& F, const std::vector<int>& idx) {
    std::vector<int> S;
    if (idx.empty() || idx[0] < 0 || idx[0] >= int(F.size())) return S;
    const Face& f0 = F[size_t(idx[0])];
    if (f0.verts.size() < 3) return S;
    const Plane P{f0.verts[0], f0.normal()};
    for (int i : idx)
        if (i >= 0 && i < int(F.size()) && F[size_t(i)].group == f0.group && faceOnPlane(F[size_t(i)], P) &&
            Vec3::dotProduct(F[size_t(i)].normal(), P.n) > 0 && std::find(S.begin(), S.end(), i) == S.end())
            S.push_back(i);
    return S;
}

bool borderedAllRound(const std::vector<Face>& F, const std::vector<int>& S, const std::vector<Seg>& rim) {
    if (S.empty() || rim.empty()) return false;
    const int group = F[size_t(S[0])].group;
    for (const Seg& s : rim) {
        bool shared = false;
        for (size_t j = 0; j < F.size() && !shared; ++j)
            shared = F[j].group == group && std::find(S.begin(), S.end(), int(j)) == S.end() && faceRunsAlong(F[j], s.first, s.second);
        if (!shared) return false;
    }
    return true;
}

// After lines are deleted: the plane's faces are made again from the lines left, the old faces telling where there
// was surface (IngeTrazo's plane rebuild for the eraser). A region still closed by lines keeps its surface, even
// where only part of it was covered (deleting one side of a hole's outline fills the hole in); faces whose region is
// no longer closed go.
void eraseRebuildPlane(std::vector<Edge>& E, std::vector<Face>& F, int group, const Plane& P) {
    const Frame fr(P);
    std::vector<Seg> lines;
    for (const Edge& e : E)
        if (e.group == group && edgeOnPlane(e, P)) lines.push_back({e.a, e.b});
    std::vector<int> faceIdx;
    for (size_t i = 0; i < F.size(); ++i)
        if (F[i].group == group && faceOnPlane(F[i], P)) faceIdx.push_back(int(i));
    if (faceIdx.empty()) return;
    PlaneAnalysis A;
    if (lines.size() >= 3) A.run(lines, F, faceIdx, fr);
    std::vector<Face> newFaces;
    for (const auto& R : A.regions) {
        double covered = 0, biggest = 0;
        int sign = 0;
        for (size_t c = 0; c < R.covers.size(); ++c) {
            covered += R.shared[c];
            if (R.shared[c] > biggest) {  // faces wound both ways (made from lines): the biggest one decides
                biggest = R.shared[c];
                sign = facingOn(F[size_t(faceIdx[size_t(R.covers[c])])], P);
            }
        }
        if (covered < 1e-8 || R.pieces.empty()) continue;
        if (std::fabs(R.signedCover) > 0.5 * covered) sign = R.signedCover > 0 ? 1 : -1;
        if (R.clean && R.sign == sign) {
            for (int k : R.covers) newFaces.push_back(F[size_t(faceIdx[size_t(k)])]);
            continue;
        }
        int donor = -1;
        double best = 0;
        for (size_t c = 0; c < R.covers.size(); ++c) {
            const Face& f = F[size_t(faceIdx[size_t(R.covers[c])])];
            if (facingOn(f, P) == sign && R.shared[c] > best) {
                best = R.shared[c];
                donor = faceIdx[size_t(R.covers[c])];
            }
        }
        Face proto;
        if (donor >= 0) proto = F[size_t(donor)];
        proto.selected = false;
        proto.center = OptPoint{};
        proto.image.reset();  // new walls never get the picture
        proto.group = group;
        for (const std::vector<Vec3>& pc : R.pieces) {
            Face f = proto;
            f.verts = pc;
            if (sign < 0) std::reverse(f.verts.begin(), f.verts.end());
            newFaces.push_back(std::move(f));
        }
    }
    std::vector<char> gone(F.size(), 0);
    for (int i : faceIdx) gone[size_t(i)] = 1;
    std::vector<Face> out;
    for (size_t i = 0; i < F.size(); ++i)
        if (!gone[i]) out.push_back(std::move(F[i]));
    for (Face& f : newFaces) out.push_back(std::move(f));
    F.swap(out);
}

}  // namespace

void eraseLinesRebuild(std::vector<Edge>& edges, std::vector<Face>& faces, const std::vector<char>& eraseEdge) {
    // The planes to make again: those of the faces of each erased line's group that run along it.
    std::vector<std::pair<int, Plane>> planes;
    for (size_t i = 0; i < edges.size(); ++i) {
        if (i >= eraseEdge.size() || !eraseEdge[i]) continue;
        const Edge& e = edges[i];
        for (const Face& f : faces) {
            if (f.group != e.group || f.verts.size() < 3 || !faceRunsAlong(f, e.a, e.b)) continue;
            const Plane P{f.verts[0], f.normal()};
            bool seen = false;
            for (const auto& q : planes) seen = seen || (q.first == f.group && samePlane(q.second, P));
            if (!seen) planes.push_back({f.group, P});
        }
    }
    std::vector<Edge> kept;
    for (size_t i = 0; i < edges.size(); ++i)
        if (i >= eraseEdge.size() || !eraseEdge[i]) kept.push_back(std::move(edges[i]));
    edges.swap(kept);
    for (const auto& q : planes) eraseRebuildPlane(edges, faces, q.first, q.second);
}

bool pushPullBordered(const Document& doc, const std::vector<int>& faces) {
    const std::vector<int> S = surfaceOf(doc.faces(), faces);
    return borderedAllRound(doc.faces(), S, outlineOf(doc.faces(), S));
}

float pushPullInwardLimit(const Document& doc, const std::vector<int>& faces) {
    const std::vector<Face>& F = doc.faces();
    const std::vector<int> S = surfaceOf(F, faces);
    if (S.empty()) return -1.f;
    const Face& f0 = F[size_t(S[0])];
    const Vec3 n = f0.normal();
    const Vec3 p0 = f0.verts[0];
    const Frame fr(Plane{p0, n});
    const std::vector<Seg> rim = outlineOf(F, S);
    float limit = -1.f;
    auto take = [&](float d) {
        if (d > kLen && (limit < 0 || d < limit)) limit = d;
    };
    std::vector<float> wallEnds;
    for (size_t j = 0; j < F.size(); ++j) {
        const Face& g = F[j];
        if (g.group != f0.group || std::find(S.begin(), S.end(), int(j)) != S.end() || g.verts.size() < 3) continue;
        if (std::fabs(Vec3::dotProduct(g.normal(), n)) > 0.9999f) {
            // A parallel face behind the surface, partly under it: a step inside the solid - the push stops there.
            // A face the whole surface fits on is a far side the push can open (it goes on to the walls' end).
            const float depth = Vec3::dotProduct(p0 - g.verts[0], n);
            if (depth <= kPlaneTol) continue;
            bool under = false, fits = true;
            for (int i : S) {
                under = under || convexOverlap3(F[size_t(i)].verts, g.verts, fr) > 1e-6;
                for (const Vec3& v : F[size_t(i)].verts) fits = fits && insideConvexFace(g, v - n * depth, g.normal());
            }
            if (under && !fits) take(depth);
            continue;
        }
        // A wall around the surface: deeper than its far end the push would leave the solid.
        bool around = false;
        for (const Seg& s : rim)
            if (faceRunsAlong(g, s.first, s.second)) {
                around = true;
                break;
            }
        if (!around) continue;
        // The whole wall counts (every face of the group in its plane, facing its way): a door below a slot cuts
        // the wall into pieces, but the wall goes on down beside the door.
        const Plane wp{g.verts[0], g.normal()};
        float back = 0.f;
        for (const Face& h : F)
            if (h.group == g.group && faceOnPlane(h, wp) && Vec3::dotProduct(h.normal(), wp.n) > 0)
                for (const Vec3& v : h.verts) back = std::max(back, Vec3::dotProduct(p0 - v, n));
        if (back > kLen) wallEnds.push_back(back);
    }
    // A wall's end only stops the push where the solid ends there too (a box standing open in a hole of the
    // ground: below its walls there is nothing). A slot's wall beside the surface ends at the slot's floor, but the
    // solid goes on below it.
    std::sort(wallEnds.begin(), wallEnds.end());
    if (!wallEnds.empty()) {
        std::vector<Face> group;
        for (const Face& g : F)
            if (g.group == f0.group) group.push_back(g);
        size_t big = size_t(S[0]);
        double bigArea = 0;
        for (int i : S) {
            std::vector<P2> q;
            for (const Vec3& v : F[size_t(i)].verts) q.push_back(fr.to2(v));
            if (std::fabs(area2(q)) > bigArea) {
                bigArea = std::fabs(area2(q));
                big = size_t(i);
            }
        }
        Vec3 c;
        for (const Vec3& v : F[big].verts) c += v;
        c /= float(F[big].verts.size());
        for (float d : wallEnds)
            if (limit < 0 || d < limit)
                if (!insideSolid(c - n * (d + 5e-3f), group)) {
                    take(d);
                    break;
                }
    }
    return limit;
}

bool pushPull(Document& doc, const std::vector<int>& faces, float dist, float* applied) {
    if (applied) *applied = 0.f;
    if (std::fabs(dist) < 1e-4f) return false;
    const std::vector<Face>& DF = doc.faces();
    const std::vector<int> S = surfaceOf(DF, faces);
    if (S.empty()) return false;
    const Face f0 = DF[size_t(S[0])];
    const int group = f0.group;
    const Vec3 n = f0.normal();
    const std::vector<Seg> rim = outlineOf(DF, S);
    if (rim.size() < 3) return false;

    // Bordered all round (part of a solid, or drawn inside a larger face): the surface is consumed by the push.
    const bool bordered = borderedAllRound(DF, S, rim);
    if (bordered && dist < 0.f) {
        const float limit = pushPullInwardLimit(doc, S);
        if (limit >= 0.f && -dist > limit) dist = -limit;
        if (std::fabs(dist) < 1e-4f) return false;
    }
    if (applied) *applied = dist;
    const Vec3 shift = n * dist;
    bool solid = false;  // the surface meets a face at an angle somewhere along its outline
    for (const Seg& s : rim)
        for (size_t j = 0; j < DF.size() && !solid; ++j)
            solid = DF[j].group == group && std::fabs(Vec3::dotProduct(DF[j].normal(), n)) < 0.9999f &&
                    faceRunsAlong(DF[j], s.first, s.second);

    OpInfo op;
    op.group = group;
    for (const Face& f : DF)
        if (f.group == group) op.preFaces.push_back(f);
    for (const Edge& e : doc.edges())
        if (e.group == group) op.preEdges.push_back(e);
    op.removing = bordered && dist < 0.f;
    op.solid = solid;
    op.capPlane = Plane{f0.verts[0] + shift, n};
    for (const Seg& s : rim) op.capRim.push_back({s.first + shift, s.second + shift});

    std::vector<Edge> E = doc.edges();
    std::vector<Face> F = DF;
    Face proto = f0;
    proto.selected = false;
    proto.center = OptPoint{};
    proto.image.reset();  // new walls never get the picture

    std::vector<Face> fresh;
    for (int i : S) {
        Face c = DF[size_t(i)];
        c.selected = false;
        for (Vec3& v : c.verts) v += shift;
        c.mapExtras([&](const Vec3& p) { return p + shift; });
        if (!bordered && dist < 0.f) std::reverse(c.verts.begin(), c.verts.end());  // the new bottom
        fresh.push_back(std::move(c));
    }
    if (bordered) {
        std::vector<int> gone = S;
        std::sort(gone.rbegin(), gone.rend());
        for (int i : gone) F.erase(F.begin() + i);
    } else if (dist > 0.f) {
        for (int i : S) std::reverse(F[size_t(i)].verts.begin(), F[size_t(i)].verts.end());  // the old face is the bottom now
    }
    for (const Seg& s : rim) {
        Face w = proto;
        w.verts = {s.first, s.second, s.second + shift, s.first + shift};
        if (!bordered && dist < 0.f) std::reverse(w.verts.begin(), w.verts.end());
        fresh.push_back(std::move(w));
    }
    for (Face& f : fresh) F.push_back(std::move(f));
    for (const Seg& s : rim) {
        addLine(E, s.first, s.second, group);
        addLine(E, s.first + shift, s.second + shift, group);
        addLine(E, s.first, s.first + shift, group);
        addLine(E, s.second, s.second + shift, group);
    }

    // Every plane the sweep touched.
    std::vector<Plane> planes{Plane{f0.verts[0], n}, op.capPlane};

    // Digging: faces parallel to the surface that the sweep passes through (the ceiling and floor of an opening it
    // crosses) are cut open where it passes.
    if (op.removing) {
        const Frame base(Plane{f0.verts[0], n});
        std::vector<std::vector<P2>> foot;
        for (int i : S) {
            std::vector<P2> q;
            for (const Vec3& p : DF[size_t(i)].verts) q.push_back(base.to2(p));
            if (area2(q) < 0) std::reverse(q.begin(), q.end());
            foot.push_back(q);
        }
        std::vector<Face> cutF;
        std::vector<float> depths;
        for (Face& g : F) {
            if (g.group != group || g.verts.size() < 3 || std::fabs(Vec3::dotProduct(g.normal(), n)) < 0.9999f) {
                cutF.push_back(std::move(g));
                continue;
            }
            const float depth = Vec3::dotProduct(f0.verts[0] - g.verts[0], n);
            if (depth <= kPlaneTol || depth >= -dist - kPlaneTol) {
                cutF.push_back(std::move(g));
                continue;
            }
            // g minus every footprint piece, clipped in the base frame (only the in-plane coordinates matter).
            std::vector<std::vector<P2>> rest;
            {
                std::vector<P2> q;
                for (const Vec3& p : g.verts) q.push_back(base.to2(p));
                rest.push_back(q);
            }
            const bool flipped = area2(rest[0]) < 0;
            if (flipped) std::reverse(rest[0].begin(), rest[0].end());
            for (const auto& c : foot) {
                std::vector<std::vector<P2>> next;
                for (const auto& piece : rest) {
                    std::vector<P2> inside = piece;
                    for (size_t k = 0; k < c.size() && inside.size() >= 3; ++k) {
                        const P2 A = c[k], B = c[(k + 1) % c.size()];
                        auto clip = [&](const std::vector<P2>& poly, bool keepLeft) {
                            std::vector<P2> out;
                            for (size_t m = 0; m < poly.size(); ++m) {
                                const P2 p = poly[m], q = poly[(m + 1) % poly.size()];
                                const double sp = cross2(A, B, p) * (keepLeft ? 1 : -1), sq = cross2(A, B, q) * (keepLeft ? 1 : -1);
                                if (sp >= 0) out.push_back(p);
                                if ((sp >= 0) != (sq >= 0)) {
                                    const double t = sp / (sp - sq);
                                    out.push_back({p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t});
                                }
                            }
                            return out;
                        };
                        const std::vector<P2> outside = clip(inside, false);
                        if (outside.size() >= 3 && std::fabs(area2(outside)) > 1e-8) next.push_back(outside);
                        inside = clip(inside, true);
                    }
                }
                rest.swap(next);
            }
            const Vec3 at = f0.verts[0] - n * depth;
            for (auto& q : rest) {
                if (flipped) std::reverse(q.begin(), q.end());
                Face piece = g;
                piece.center = OptPoint{};
                piece.verts.clear();
                for (const P2& p : q) piece.verts.push_back(at + base.u * float(p[0]) + base.v * float(p[1]));
                cutF.push_back(std::move(piece));
            }
            depths.push_back(depth);
        }
        F.swap(cutF);
        for (float depth : depths) {
            const Vec3 down = n * -depth;
            for (const Seg& s : rim) addLine(E, s.first + down, s.second + down, group);
            planes.push_back(Plane{f0.verts[0] + down, n});
        }
    }
    for (const Seg& s : rim) {
        const Vec3 wn = Vec3::crossProduct(s.second - s.first, shift).normalized();
        if (wn.isNull()) continue;
        planes.push_back(Plane{s.first, wn});
    }
    std::vector<Plane> unique;
    for (const Plane& p : planes) {
        bool seen = false;
        for (const Plane& q : unique) seen = seen || samePlane(p, q);
        if (!seen) unique.push_back(p);
    }
    // A plane that holds nothing but one new wall (nothing was there before) cannot change: skip it. Around a big
    // surface (a ground with round holes) these are almost all of the planes.
    // The same goes for the cap's plane when it holds only the cap (a copy of a valid surface), and for the start
    // plane when it held only the pushed surface.
    const Plane basePlane{f0.verts[0], n};
    const int pieces = int(S.size());
    std::vector<Plane> busy;
    for (const Plane& p : unique) {
        int had = 0, now = 0;
        for (const Face& f : op.preFaces)
            if (faceOnPlane(f, p)) ++had;
        for (const Face& f : F)
            if (f.group == group && faceOnPlane(f, p)) ++now;
        if (had == 0 && now <= 1) continue;
        if (had == 0 && now == pieces && samePlane(p, op.capPlane)) continue;
        if (had == pieces && (now == 0 || (!bordered && now == pieces)) && samePlane(p, basePlane)) continue;
        busy.push_back(p);
    }
    for (int round = 0; round < 4; ++round) {
        bool changed = false;
        for (const Plane& p : busy) changed = rebuildPlane(E, F, p, op) || changed;
        if (!changed) break;
    }
    joinLines(E, group, busy);
    joinPieces(F, E, group, busy);
    dropStraightCorners(F, E, group, busy);
    doc.setGeometry(std::move(E), std::move(F));
    return true;
}
