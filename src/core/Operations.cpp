#include "core/Operations.h"
#include "core/PushPull.h"
#include "core/ConvexSplit.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

// ------------------------------------------------------------------- offset

bool offsetFace(Document& doc, int index, float dist) {
    if (index < 0 || index >= int(doc.faces().size()) || std::fabs(dist) < 1e-4f) return false;
    const Face base = doc.faces()[size_t(index)];
    const size_t c = base.verts.size();
    if (c < 3) return false;
    const Vec3 n = base.normal();
    const float inward = -dist;  // how far the new outline moves toward the inside

    // Unit inward normal of each edge (the left side of a counter-clockwise edge).
    std::vector<Vec3> in(c);
    for (size_t i = 0; i < c; ++i) {
        const Vec3 e = base.verts[(i + 1) % c] - base.verts[i];
        if (e.length() < 1e-6f) return false;
        in[i] = Vec3::crossProduct(n, e.normalized()).normalized();
    }

    std::vector<Vec3> ring(c);
    for (size_t i = 0; i < c; ++i) {
        const Vec3& before = in[(i + c - 1) % c];
        const Vec3& after = in[i];
        const float k = 1.f + Vec3::dotProduct(before, after);
        if (k < 0.05f) return false;  // a near 180 degree turn: the miter is unbounded
        ring[i] = base.verts[i] + (before + after) * (inward / k);
    }
    // Every edge must keep its direction, otherwise the outline has collapsed or flipped.
    for (size_t i = 0; i < c; ++i) {
        const Vec3 oldE = base.verts[(i + 1) % c] - base.verts[i];
        const Vec3 newE = ring[(i + 1) % c] - ring[i];
        if (Vec3::dotProduct(oldE, newE) <= 1e-6f) return false;
    }

    // Band of trapezoids between the two outlines (faces are convex here, so the band is made of one piece per side).
    std::vector<Face> band;
    for (size_t i = 0; i < c; ++i) {
        const size_t j = (i + 1) % c;
        Face q;
        q.color = base.color;
        q.group = base.group;
        q.verts = {base.verts[i], base.verts[j], ring[j], ring[i]};
        if (dist > 0.f) std::reverse(q.verts.begin(), q.verts.end());  // keep normals along n
        band.push_back(std::move(q));
    }

    // Edges: only the new outline. The band's pieces meet at the corners without a drawn line (like SketchUp), so the
    // band is one surface: it selects, paints and Push/Pulls as a whole.
    for (size_t i = 0; i < c; ++i) {
        const size_t j = (i + 1) % c;
        doc.addEdge(ring[i], ring[j], OptPoint(), base.group);
    }

    if (dist < 0.f) {
        Face inner = base;
        inner.verts = ring;
        inner.selected = false;
        doc.replaceFace(index, std::move(inner));  // the inner face keeps color, group and center
    }
    for (Face& q : band) doc.addFace(std::move(q), false);
    return true;
}

// -------------------------------------------------------------------- scale

void scaleSelected(Document& doc, const Vec3& pivot, const Vec3& f) {
    const bool mirror = (f.x() * f.y() * f.z()) < 0.f;
    doc.transformSelected(
        [&](const Vec3& p) {
            const Vec3 d = p - pivot;
            return pivot + Vec3(d.x() * f.x(), d.y() * f.y(), d.z() * f.z());
        },
        mirror);
}

// --------------------------------------------------------------- Follow Me

namespace {
using Key = std::array<long long, 3>;
Key keyOf(const Vec3& p) {
    return {std::llround(double(p.x()) * 1000.0), std::llround(double(p.y()) * 1000.0),
            std::llround(double(p.z()) * 1000.0)};
}
}  // namespace

std::vector<Vec3> selectedPath(const Document& doc, const Vec3& near,
                                    const std::vector<Vec3>& exclude) {
    auto onExcluded = [&](const Edge& e) {
        const size_t n = exclude.size();
        for (size_t k = 0; k < n; ++k) {
            const Vec3& p = exclude[k];
            const Vec3& q = exclude[(k + 1) % n];
            if ((nearlyEqual(e.a, p) && nearlyEqual(e.b, q)) || (nearlyEqual(e.a, q) && nearlyEqual(e.b, p)))
                return true;
        }
        return false;
    };

    std::map<Key, Vec3> pos;
    std::map<Key, std::vector<Key>> adj;
    int edges = 0;
    for (const Edge& e : doc.edges()) {
        if (!e.selected || onExcluded(e)) continue;
        const Key a = keyOf(e.a), b = keyOf(e.b);
        if (a == b) continue;
        pos[a] = e.a;
        pos[b] = e.b;
        adj[a].push_back(b);
        adj[b].push_back(a);
        ++edges;
    }
    if (edges == 0) return {};

    std::vector<Key> ends;
    for (const auto& kv : adj) {
        if (kv.second.size() > 2) return {};  // a branch is not a path
        if (kv.second.size() == 1) ends.push_back(kv.first);
    }
    const bool closed = ends.empty();
    if (!closed && ends.size() != 2) return {};  // several separate pieces

    auto dist2 = [&](const Key& k) { return (pos[k] - near).lengthSquared(); };
    Key start;
    if (closed) {
        start = adj.begin()->first;
        for (const auto& kv : adj)
            if (dist2(kv.first) < dist2(start)) start = kv.first;
    } else {
        start = dist2(ends[0]) <= dist2(ends[1]) ? ends[0] : ends[1];
    }

    std::vector<Vec3> out{pos[start]};
    Key prev = start, cur = start;
    int steps = 0;
    while (true) {
        const std::vector<Key>& nb = adj[cur];
        Key next = nb[0];
        if (steps > 0 && nb.size() == 2) next = (nb[0] == prev) ? nb[1] : nb[0];
        else if (steps > 0 && nb.size() == 1) break;  // reached the far end
        else if (steps == 0) next = nb[0];
        out.push_back(pos[next]);
        prev = cur;
        cur = next;
        if (++steps > edges + 1) return {};
        if (cur == start) break;  // closed loop
    }
    if (int(out.size()) != edges + 1) return {};  // did not use every selected edge
    return out;
}

bool followMe(Document& doc, int index, const std::vector<Vec3>& path) {
    if (index < 0 || index >= int(doc.faces().size()) || path.size() < 2) return false;
    const Face base = doc.faces()[size_t(index)];
    const size_t c = base.verts.size();
    const Vec3 n = base.normal();

    const size_t m = path.size();
    std::vector<Vec3> dir(m - 1);
    for (size_t k = 0; k + 1 < m; ++k) {
        const Vec3 d = path[k + 1] - path[k];
        if (d.length() < 1e-6f) return false;
        dir[k] = d.normalized();
    }
    if (std::fabs(Vec3::dotProduct(dir[0], n)) < 0.05f) return false;  // path lies in the profile plane

    // Plane (point, normal) that cuts the sweep at path vertex k.
    auto cutNormal = [&](size_t k) {
        if (k == 0) return n;
        if (k + 1 == m) return m == 2 ? n : dir[m - 2];
        Vec3 v = dir[k - 1] + dir[k];
        if (v.length() < 0.05f) return Vec3();  // the path doubles back on itself
        return v.normalized();
    };

    // rings[k] = the profile as it is cut at path vertex k.
    std::vector<std::vector<Vec3>> rings(m);
    rings[0] = base.verts;
    for (size_t k = 1; k < m; ++k) {
        const Vec3 cn = cutNormal(k);
        if (cn.lengthSquared() < 0.5f) return false;
        const Vec3& d = dir[k - 1];
        const float denom = Vec3::dotProduct(d, cn);
        if (std::fabs(denom) < 0.05f) return false;
        for (const Vec3& p : rings[k - 1]) {
            const float t = Vec3::dotProduct(path[k] - p, cn) / denom;
            rings[k].push_back(p + d * t);
        }
    }

    const bool forward = Vec3::dotProduct(n, dir[0]) > 0.f;

    // Edges first.
    for (size_t k = 0; k < m; ++k)
        for (size_t i = 0; i < c; ++i) {
            doc.addEdge(rings[k][i], rings[k][(i + 1) % c], OptPoint(), base.group);
            if (k + 1 < m) doc.addEdge(rings[k][i], rings[k + 1][i], OptPoint(), base.group);
        }

    std::vector<Face> add;
    for (size_t k = 0; k + 1 < m; ++k)
        for (size_t i = 0; i < c; ++i) {
            const size_t j = (i + 1) % c;
            Face w;
            w.color = base.color;
            w.group = base.group;
            w.verts = {rings[k][i], rings[k][j], rings[k + 1][j], rings[k + 1][i]};
            if (!forward) std::reverse(w.verts.begin(), w.verts.end());
            add.push_back(std::move(w));
        }

    Face end;
    end.color = base.color;
    end.group = base.group;
    end.verts = rings[m - 1];
    Face start = base;
    if (forward) {
        std::reverse(start.verts.begin(), start.verts.end());  // start cap faces backwards
    } else {
        std::reverse(end.verts.begin(), end.verts.end());
    }
    start.selected = false;
    doc.replaceFace(index, std::move(start));
    add.push_back(std::move(end));
    for (Face& f : add) doc.addFace(std::move(f), false);
    return true;
}

// ------------------------------------------------------------ automatic faces

namespace {
double polygonArea(const std::vector<Vec3>& p) {
    Vec3 sum;
    for (size_t i = 0; i < p.size(); ++i) sum += Vec3::crossProduct(p[i], p[(i + 1) % p.size()]);
    return 0.5 * double(sum.length());
}

// Planar (within 2 mm) and convex, with a real area.
bool planarConvex(const std::vector<Vec3>& p) {
    if (p.size() < 3 || polygonArea(p) < 1e-6) return false;
    Face f;
    f.verts = p;
    const Vec3 n = f.normal();
    if (n.lengthSquared() < 0.5f) return false;
    for (const Vec3& v : p)
        if (std::fabs(Vec3::dotProduct(v - p[0], n)) > 2e-3f) return false;
    for (size_t i = 0; i < p.size(); ++i) {
        const Vec3 e1 = p[(i + 1) % p.size()] - p[i];
        const Vec3 e2 = p[(i + 2) % p.size()] - p[(i + 1) % p.size()];
        if (Vec3::dotProduct(Vec3::crossProduct(e1, e2), n) < -1e-5f * e1.length() * e2.length())
            return false;
    }
    return true;
}

bool sameVertexSet(const std::vector<Vec3>& a, const std::vector<Vec3>& b) {
    if (a.size() != b.size()) return false;
    std::vector<Key> ka, kb;
    for (const Vec3& v : a) ka.push_back(keyOf(v));
    for (const Vec3& v : b) kb.push_back(keyOf(v));
    std::sort(ka.begin(), ka.end());
    std::sort(kb.begin(), kb.end());
    return ka == kb;
}

// Is polygon `inner` lying in the plane of the convex face `outer` and inside it (or on its border)?
bool insideFace(const Face& outer, const std::vector<Vec3>& inner) {
    const Vec3 n = outer.normal();
    const size_t c = outer.verts.size();
    for (const Vec3& p : inner) {
        if (std::fabs(Vec3::dotProduct(p - outer.verts[0], n)) > 2e-3f) return false;
        for (size_t i = 0; i < c; ++i) {
            const Vec3 e = outer.verts[(i + 1) % c] - outer.verts[i];
            if (Vec3::dotProduct(Vec3::crossProduct(e, p - outer.verts[i]), n) < -1e-3f * e.length())
                return false;
        }
    }
    return true;
}
}  // namespace

namespace {
// Is the area of `poly` already covered by a face lying in its plane (other than those in `ignore`)? Tested at a point well inside the polygon (the
// middle of its first convex piece).
bool coveredByFaces(const Document& doc, const std::vector<Vec3>& poly, const std::vector<int>& ignore) {
    Face pf;
    pf.verts = poly;
    const Vec3 n = pf.normal();
    std::vector<Point3d> outer;
    for (const Vec3& v : poly) outer.push_back({double(v.x()), double(v.y()), double(v.z())});
    const auto pieces = splitIntoConvex({outer}, {double(n.x()), double(n.y()), double(n.z())});
    if (pieces.empty() || pieces[0].size() < 3) return false;
    Vec3 c(0, 0, 0);
    for (const Point3d& pt : pieces[0]) c += Vec3(float(pt[0]), float(pt[1]), float(pt[2]));
    c = c * (1.f / float(pieces[0].size()));
    for (size_t fi = 0; fi < doc.faces().size(); ++fi) {
        const Face& F = doc.faces()[fi];
        if (F.verts.size() < 3 || F.group != doc.context() || std::find(ignore.begin(), ignore.end(), int(fi)) != ignore.end()) continue;
        const Vec3 fn = F.normal();
        if (std::fabs(Vec3::dotProduct(fn, n)) < 0.9999f || std::fabs(Vec3::dotProduct(c - F.verts[0], fn)) > 2e-3f) continue;
        bool inside = true;
        for (size_t i = 0; i < F.verts.size() && inside; ++i) {
            const Vec3 e = F.verts[(i + 1) % F.verts.size()] - F.verts[i];
            inside = Vec3::dotProduct(Vec3::crossProduct(e, c - F.verts[i]), fn) > 1e-4f * e.length();
        }
        if (inside) return true;
    }
    return false;
}

// Two coplanar faces of the group are one surface where a side of one runs along a side of the other and no line of
// the group lies there (a soft seam between two convex pieces).
bool softSeam(const Document& doc, const Face& f, const Face& g) {
    const size_t nf = f.verts.size(), ng = g.verts.size();
    for (size_t i = 0; i < nf; ++i) {
        const Vec3 p = f.verts[i], q = f.verts[(i + 1) % nf];
        const Vec3 pq = q - p;
        const float len = pq.length();
        if (len < 1e-5f) continue;
        const Vec3 d = pq * (1.f / len);
        for (size_t j = 0; j < ng; ++j) {
            const Vec3 r = g.verts[j], s = g.verts[(j + 1) % ng];
            auto offLine = [&](const Vec3& x) {
                const Vec3 w = x - p;
                return (w - d * Vec3::dotProduct(w, d)).length() > 1e-3f;
            };
            if (offLine(r) || offLine(s)) continue;
            const float t0 = std::max(0.f, std::min(Vec3::dotProduct(r - p, d), Vec3::dotProduct(s - p, d)));
            const float t1 = std::min(len, std::max(Vec3::dotProduct(r - p, d), Vec3::dotProduct(s - p, d)));
            if (t1 - t0 < 1e-4f) continue;
            // a line of the group along the shared part: a hard border, not a seam
            const Vec3 m = p + d * (0.5f * (t0 + t1));
            bool line = false;
            for (const Edge& e : doc.edges()) {
                if (e.group != f.group) continue;
                const Vec3 ab = e.b - e.a;
                const float l2 = ab.lengthSquared();
                if (l2 < 1e-12f || std::fabs(Vec3::dotProduct(ab, d)) < 0.9999f * std::sqrt(l2)) continue;
                const float t = Vec3::dotProduct(m - e.a, ab) / l2;
                if (t > 0.f && t < 1.f && (e.a + ab * t - m).length() < 1e-3f) {
                    line = true;
                    break;
                }
            }
            if (!line) return true;
        }
    }
    return false;
}

// p (in the plane of the polygon, normal n) lies inside it or on its outline.
bool insideOrOnPolygon(const std::vector<Vec3>& poly, const Vec3& n, const Vec3& p) {
    const size_t c = poly.size();
    for (size_t i = 0; i < c; ++i) {
        const Vec3 a = poly[i], ab = poly[(i + 1) % c] - a;
        const float l2 = ab.lengthSquared();
        const float t = l2 > 1e-12f ? std::clamp(Vec3::dotProduct(p - a, ab) / l2, 0.f, 1.f) : 0.f;
        if ((a + ab * t - p).length() < 1e-3f) return true;
    }
    Vec3 u = Vec3::crossProduct(n, std::fabs(n.x()) < 0.9f ? Vec3(1, 0, 0) : Vec3(0, 1, 0)).normalized();
    const Vec3 v = Vec3::crossProduct(n, u);
    bool in = false;
    const float px = Vec3::dotProduct(p, u), py = Vec3::dotProduct(p, v);
    for (size_t i = 0, j = c - 1; i < c; j = i++) {
        const float xi = Vec3::dotProduct(poly[i], u), yi = Vec3::dotProduct(poly[i], v);
        const float xj = Vec3::dotProduct(poly[j], u), yj = Vec3::dotProduct(poly[j], v);
        if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

// The faces a new line a-b cuts across (both ends are corners of the face and the line runs through its inside),
// together with every piece of the same surface joined to them by soft seams. A loop the line closes may take in
// such pieces whole (no line separates them), so they must be replaced too, or they would stay under the new face.
std::vector<int> surfaceCutBy(const Document& doc, const Vec3& a, const Vec3& b) {
    std::vector<int> S;
    const auto& faces = doc.faces();
    const Vec3 mid = (a + b) * 0.5f;
    for (size_t i = 0; i < faces.size(); ++i) {
        const Face& F = faces[i];
        if (F.group != doc.context() || F.verts.size() < 3) continue;
        bool aOn = false, bOn = false;
        for (const Vec3& v : F.verts) {
            aOn = aOn || nearlyEqual(v, a);
            bOn = bOn || nearlyEqual(v, b);
        }
        if (!aOn || !bOn) continue;
        const Vec3 n = F.normal();
        bool inside = std::fabs(Vec3::dotProduct(mid - F.verts[0], n)) < 2e-3f;
        for (size_t k = 0; k < F.verts.size() && inside; ++k) {
            const Vec3 e = F.verts[(k + 1) % F.verts.size()] - F.verts[k];
            inside = Vec3::dotProduct(Vec3::crossProduct(e, mid - F.verts[k]), n) > 1e-3f * e.length();
        }
        if (inside) S.push_back(int(i));
    }
    for (size_t k = 0; k < S.size(); ++k) {  // grow through soft seams, in the same plane and facing
        const Face& F = faces[size_t(S[k])];
        const Vec3 n = F.normal();
        for (size_t i = 0; i < faces.size(); ++i) {
            const Face& G = faces[i];
            if (G.group != F.group || G.verts.size() < 3 || std::find(S.begin(), S.end(), int(i)) != S.end()) continue;
            if (Vec3::dotProduct(G.normal(), n) < 0.9999f || std::fabs(Vec3::dotProduct(G.verts[0] - F.verts[0], n)) > 2e-3f) continue;
            if (softSeam(doc, F, G)) S.push_back(int(i));
        }
    }
    return S;
}

int autoFacesCore(Document& doc, const Vec3& a, const Vec3& b) {
    std::map<Key, Vec3> pos;
    std::map<Key, std::vector<Key>> adj;
    for (const Edge& e : doc.edges()) {
        if (e.group != doc.context()) continue;  // lines of other groups never close a loop with these
        const Key ka = keyOf(e.a), kb = keyOf(e.b);
        if (ka == kb) continue;
        pos[ka] = e.a;
        pos[kb] = e.b;
        adj[ka].push_back(kb);
        adj[kb].push_back(ka);
    }
    const Key ka = keyOf(a), kb = keyOf(b);
    if (!adj.count(ka) || !adj.count(kb)) return 0;

    for (auto& kv : adj) {  // a line stored twice must not count twice
        std::sort(kv.second.begin(), kv.second.end());
        kv.second.erase(std::unique(kv.second.begin(), kv.second.end()), kv.second.end());
    }

    // The loops the new line closes: in every plane through the line (one per other line meeting it at either end),
    // walk the lines of that plane keeping to the sharpest left turn. Starting along a->b that traces the smallest
    // area on the left of the line, starting along b->a the one on its right (the standard way to find the faces of
    // a flat drawing). An outline that goes around everything comes out clockwise and is dropped. This finds every
    // closure at once, never a big loop around existing faces, and takes time linear in the drawing.
    std::vector<std::vector<Key>> loops;
    const Vec3 A = pos[ka], B = pos[kb];
    const Vec3 ab = B - A;
    std::vector<Vec3> normals;
    auto addPlane = [&](const Vec3& w) {
        const Vec3 aw = w - A;
        Vec3 n = Vec3::crossProduct(ab, aw);
        if (n.length() < 1e-4f * ab.length() * aw.length()) return;  // on the line itself
        n = n.normalized();
        for (const Vec3& m : normals)
            if (std::fabs(Vec3::dotProduct(m, n)) > 0.9999f) return;
        normals.push_back(n);
    };
    for (const Key& k : adj[ka])
        if (k != kb) addPlane(pos[k]);
    for (const Key& k : adj[kb])
        if (k != ka) addPlane(pos[k]);
    constexpr double kTwoPi = 6.283185307179586;
    for (const Vec3& n : normals) {
        const Vec3 u = ab.normalized();
        const Vec3 v = Vec3::crossProduct(n, u);
        auto inPlane = [&](const Key& k) { return std::fabs(Vec3::dotProduct(pos[k] - A, n)) < 2e-3f; };
        auto angle = [&](const Key& from, const Key& to) {
            const Vec3 d = pos[to] - pos[from];
            return std::atan2(double(Vec3::dotProduct(d, v)), double(Vec3::dotProduct(d, u)));
        };
        auto trace = [&](const Key& s, const Key& t) {
            std::vector<Key> loop{s};
            std::map<Key, bool> seen{{s, true}};
            Key prev = s, cur = t;
            for (int steps = 0; steps < 2000; ++steps) {
                if (cur == s) return loop;
                if (seen[cur]) return std::vector<Key>();  // not a simple loop (a line sticking into the area)
                seen[cur] = true;
                loop.push_back(cur);
                const double in = angle(cur, prev);
                bool found = false;
                Key best{};
                double bestTurn = 1e9;
                for (const Key& w : adj[cur]) {
                    if (w == prev || !inPlane(w)) continue;
                    double turn = in - angle(cur, w);  // clockwise from the way back: smallest = sharpest left
                    while (turn <= 1e-9) turn += kTwoPi;
                    while (turn > kTwoPi) turn -= kTwoPi;
                    if (turn < bestTurn) {
                        bestTurn = turn;
                        best = w;
                        found = true;
                    }
                }
                if (!found) return std::vector<Key>();  // a dead end: no closed area on this side
                prev = cur;
                cur = best;
            }
            return std::vector<Key>();
        };
        for (int side = 0; side < 2; ++side) {
            std::vector<Key> loop = side == 0 ? trace(ka, kb) : trace(kb, ka);
            if (loop.size() < 3) continue;
            Vec3 sum;  // counter-clockwise about n = an inner area
            for (size_t i = 0; i < loop.size(); ++i) sum += Vec3::crossProduct(pos[loop[i]], pos[loop[(i + 1) % loop.size()]]);
            if (Vec3::dotProduct(sum, n) * 0.5f < 1e-6f) continue;
            loops.push_back(std::move(loop));
        }
    }

    int added = 0;
    std::vector<Face> embeds;  // loops lying inside a face
    std::vector<int> replaced;  // existing faces that the new faces split
    const std::vector<int> cutSurface = surfaceCutBy(doc, a, b);
    std::vector<Face> fresh;
    for (const auto& loop : loops) {
        if (loop.size() < 3) continue;
        std::vector<Vec3> poly;
        for (const Key& k : loop) poly.push_back(pos[k]);
        if (polygonArea(poly) < 1e-6) continue;

        bool skip = false, alreadyThere = false;
        for (size_t i = 0; i < doc.faces().size() && !skip; ++i) {
            const Face& F = doc.faces()[i];
            if (F.group != doc.context()) continue;  // a group's faces are not cut or covered from outside it
            if (sameVertexSet(F.verts, poly)) {
                alreadyThere = true;
                break;
            }
            if (!insideFace(F, poly)) continue;
            bool aOn = false, bOn = false;
            for (const Vec3& v : F.verts) {
                aOn = aOn || nearlyEqual(v, a);
                bOn = bOn || nearlyEqual(v, b);
            }
            if (aOn && bOn) replaced.push_back(int(i));  // the new edge cuts this face
            else skip = true;                            // a loop drawn on top of a face: leave it
        }
        if (alreadyThere || skip) {
            if (skip && !alreadyThere) {  // a loop drawn on a face: it becomes a face of its own on it
                Face e;
                e.verts = poly;
                embeds.push_back(std::move(e));
            }
            continue;
        }

        // Already covered by faces in this plane (a loop closed again, or a surface made of several pieces)?
        // (the faces this line splits do not count, nor the rest of their surface: the new faces replace it)
        std::vector<int> ignore = replaced;
        ignore.insert(ignore.end(), cutSurface.begin(), cutSurface.end());
        if (coveredByFaces(doc, poly, ignore)) continue;

        Face f;
        f.verts = poly;
        if (f.normal().z() < -1e-3f) std::reverse(f.verts.begin(), f.verts.end());  // face up when it can be
        fresh.push_back(std::move(f));
    }
    auto embedAll = [&]() {
        int n = 0;
        for (Face& e : embeds)
            if (embedFace(doc, e)) ++n;
        return n;
    };
    if (fresh.empty()) return embedAll();

    // Pieces of the cut surface that a new face covers whole go too (they would lie under it).
    if (!replaced.empty())
        for (int i : cutSurface) {
            const Face& G = doc.faces()[size_t(i)];
            Vec3 c(0, 0, 0);
            for (const Vec3& v : G.verts) c += v;
            c = c * (1.f / float(G.verts.size()));
            for (const Face& f : fresh) {
                const Vec3 n = f.normal();
                if (std::fabs(Vec3::dotProduct(c - f.verts[0], n)) > 2e-3f) continue;
                bool all = insideOrOnPolygon(f.verts, n, c);
                for (size_t k = 0; k < G.verts.size() && all; ++k) all = insideOrOnPolygon(f.verts, n, G.verts[k]);
                if (all) {
                    replaced.push_back(i);
                    break;
                }
            }
        }

    std::sort(replaced.begin(), replaced.end());
    replaced.erase(std::unique(replaced.begin(), replaced.end()), replaced.end());
    // A split face passes its paint, group and facing on to the pieces.
    for (Face& f : fresh)
        if (!replaced.empty()) {
            const Face& old = doc.faces()[size_t(replaced[0])];
            f.color = old.color;
            f.group = old.group;
            f.image = old.image;  // an imported picture keeps showing on the pieces
            f.texO = old.texO;
            f.texU = old.texU;
            f.texV = old.texV;
            if (Vec3::dotProduct(f.normal(), old.normal()) < 0.f) std::reverse(f.verts.begin(), f.verts.end());
        }
    for (auto it = replaced.rbegin(); it != replaced.rend(); ++it) doc.eraseFace(*it);
    for (Face& f : fresh) {
        // Faces are convex here: a concave area (an L, a notch) is cut into convex pieces with no lines between them.
        std::vector<Face> pieces;
        if (planarConvex(f.verts)) {
            pieces.push_back(std::move(f));
        } else {
            const Vec3 n = f.normal();
            std::vector<Point3d> outer;
            for (const Vec3& v : f.verts) outer.push_back({double(v.x()), double(v.y()), double(v.z())});
            for (const auto& piece : splitIntoConvex({outer}, {double(n.x()), double(n.y()), double(n.z())})) {
                Face q = f;
                q.verts.clear();
                for (const Point3d& pt : piece) q.verts.emplace_back(float(pt[0]), float(pt[1]), float(pt[2]));
                if (q.verts.size() >= 3) pieces.push_back(std::move(q));
            }
        }
        for (Face& q : pieces) {
            const int idx = doc.addFace(std::move(q), /*withBoundaryEdges=*/false);  // the loop's edges already exist
            // A new surface (not a piece of a split one) faces like its neighbors, and a solid it closes faces outward.
            if (idx >= 0 && replaced.empty()) doc.orientFace(idx);
        }
        ++added;
    }
    return added + embedAll();
}
}  // namespace

int autoFacesForEdge(Document& doc, const Vec3& a, const Vec3& b) {
    // A line that starts or ends in the middle of another edge (or of a face's outline) must
    // connect to it: cut that edge there first.
    doc.insertVertexOnEdges(a);
    doc.insertVertexOnEdges(b);

    // Where the new line crosses other edges (in the middle of both), cut both lines there. The
    // new line then becomes several pieces; each piece may close loops of its own.
    const Vec3 d1 = b - a;
    const float A = Vec3::dotProduct(d1, d1);
    std::vector<Vec3> cuts;
    if (A > 1e-12f) {
        const float len = std::sqrt(A);
        for (const Edge& e : doc.edges()) {
            if (e.group != doc.context()) continue;  // crossing a group's line does not cut it
            if ((nearlyEqual(e.a, a) && nearlyEqual(e.b, b)) || (nearlyEqual(e.a, b) && nearlyEqual(e.b, a))) continue;
            const Vec3 d2 = e.b - e.a;
            const float E = Vec3::dotProduct(d2, d2);
            if (E < 1e-12f) continue;
            const Vec3 r = a - e.a;
            const float B = Vec3::dotProduct(d1, d2), C = Vec3::dotProduct(d1, r),
                        F = Vec3::dotProduct(d2, r);
            const float den = A * E - B * B;
            if (std::fabs(den) < 1e-9f * A * E) continue;  // parallel
            const float s = (B * F - C * E) / den, t = (A * F - B * C) / den;
            const float es = 1e-3f / len, et = 1e-3f / std::sqrt(E);
            if (s <= es || s >= 1.f - es || t <= et || t >= 1.f - et) continue;  // ends are handled above
            const Vec3 p1 = a + d1 * s, p2 = e.a + d2 * t;
            if ((p1 - p2).length() > 1e-3f) continue;  // the lines pass each other without touching
            const Vec3 p = (p1 + p2) * 0.5f;
            bool known = false;
            for (const Vec3& q : cuts) known = known || nearlyEqual(p, q);
            if (!known) cuts.push_back(p);
        }
    }
    if (cuts.empty()) return autoFacesCore(doc, a, b);

    for (const Vec3& p : cuts) doc.insertVertexOnEdges(p);
    std::vector<Vec3> pts{a};
    std::sort(cuts.begin(), cuts.end(), [&](const Vec3& x, const Vec3& y) {
        return Vec3::dotProduct(x - a, d1) < Vec3::dotProduct(y - a, d1);
    });
    for (const Vec3& p : cuts) pts.push_back(p);
    pts.push_back(b);
    int added = 0;
    for (size_t i = 0; i + 1 < pts.size(); ++i) added += autoFacesCore(doc, pts[i], pts[i + 1]);
    return added;
}

// ------------------------------------------------------------------ embedded faces

namespace {

// Keep the part of `poly` with sign * dot(cross(e, p - a), n) >= 0.
std::vector<Vec3> clipSide(const std::vector<Vec3>& poly, const Vec3& a, const Vec3& e,
                                const Vec3& n, float sign) {
    const float eps = 1e-5f * e.length();
    auto dist = [&](const Vec3& p) { return sign * Vec3::dotProduct(Vec3::crossProduct(e, p - a), n); };
    std::vector<Vec3> out;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec3& cur = poly[i];
        const Vec3& nxt = poly[(i + 1) % poly.size()];
        const float dc = dist(cur), dn = dist(nxt);
        if (dc >= -eps) out.push_back(cur);
        if ((dc > eps && dn < -eps) || (dc < -eps && dn > eps)) out.push_back(cur + (nxt - cur) * (dc / (dc - dn)));
    }
    return out;
}

void cleanPolygon(std::vector<Vec3>& p) {
    std::vector<Vec3> out;
    for (const Vec3& v : p)
        if (out.empty() || !nearlyEqual(out.back(), v)) out.push_back(v);
    while (out.size() > 1 && nearlyEqual(out.front(), out.back())) out.pop_back();
    // Spikes: a vertex where the outline runs out along a line and straight back (P, D, A, D: the cut of a face
    // along an edge that has extra vertices on it). Such a piece has no area, but float rounding gives it some,
    // and it would become a face drawn as a stray line.
    for (bool again = true; again && out.size() >= 3;) {
        again = false;
        for (size_t i = 0; i < out.size() && out.size() >= 3; ++i) {
            const Vec3& a = out[(i + out.size() - 1) % out.size()];
            const Vec3& v = out[i];
            const Vec3& b = out[(i + 1) % out.size()];
            const Vec3 in = v - a, outDir = b - v;
            if (Vec3::dotProduct(in, outDir) >= 0.f) continue;  // not turning back
            const Vec3 ab = b - a;
            const float L = ab.length();
            const float off = L < 1e-6f ? 0.f : Vec3::crossProduct(ab, v - a).length() / L;
            if (off > 1e-3f) continue;
            out.erase(out.begin() + std::ptrdiff_t(i));
            again = true;
            break;
        }
        std::vector<Vec3> dedup;
        for (const Vec3& v : out)
            if (dedup.empty() || !nearlyEqual(dedup.back(), v)) dedup.push_back(v);
        while (dedup.size() > 1 && nearlyEqual(dedup.front(), dedup.back())) dedup.pop_back();
        out = std::move(dedup);
    }
    p = std::move(out);
}

// A piece worth keeping as a face: some area, and wider than the 1 mm tolerance used everywhere (a sliver
// along a line is a rounding leftover, not a face).
bool solidPiece(const std::vector<Vec3>& p) {
    if (p.size() < 3) return false;
    const double area = polygonArea(p);
    if (area <= 1e-6) return false;
    double longest = 0;
    for (size_t i = 0; i < p.size(); ++i) longest = std::max(longest, double((p[(i + 1) % p.size()] - p[i]).length()));
    return longest > 0 && 2.0 * area / longest > 1e-3;
}

// Convex pieces tiling `outer` minus `inner` (both convex, counter-clockwise about n). Piece i is the
// part of `outer` beyond the line through inner edge i and inside the lines of the edges before it.
std::vector<std::vector<Vec3>> framePieces(const std::vector<Vec3>& outer,
                                                const std::vector<Vec3>& inner, const Vec3& n) {
    std::vector<std::vector<Vec3>> pieces;
    const size_t c = inner.size();
    for (size_t i = 0; i < c; ++i) {
        std::vector<Vec3> piece = clipSide(outer, inner[i], inner[(i + 1) % c] - inner[i], n, -1.f);
        for (size_t j = 0; j < i && piece.size() >= 3; ++j)
            piece = clipSide(piece, inner[j], inner[(j + 1) % c] - inner[j], n, +1.f);
        cleanPolygon(piece);
        if (solidPiece(piece)) pieces.push_back(std::move(piece));
    }
    return pieces;
}

bool isCorner(const std::vector<Vec3>& poly, const Vec3& p) {
    for (const Vec3& v : poly)
        if (nearlyEqual(v, p)) return true;
    return false;
}

// Vertices of the pieces that are corners of neither polygon: they lie in the middle of an edge of
// the outer face, so the neighbors of that edge need the vertex too.
std::vector<Vec3> cutPointsOf(const std::vector<std::vector<Vec3>>& pieces,
                                   const std::vector<Vec3>& outer, const std::vector<Vec3>& /*inner*/) {
    std::vector<Vec3> pts;
    for (const auto& piece : pieces)
        for (const Vec3& v : piece)
            if (!isCorner(outer, v)) pts.push_back(v);  // (inner corners may sit on the outer border)
    return pts;
}
}  // namespace

namespace {
int findFace(const Document& doc, const std::vector<Vec3>& verts) {
    for (size_t i = 0; i < doc.faces().size(); ++i)
        if (sameVertexSet(doc.faces()[i].verts, verts)) return int(i);
    return -1;
}

// The convex part of `poly` that lies inside the convex `clip` (both counter-clockwise about n).
std::vector<Vec3> intersectConvex(std::vector<Vec3> poly, const std::vector<Vec3>& clip,
                                       const Vec3& n) {
    for (size_t i = 0; i < clip.size() && poly.size() >= 3; ++i)
        poly = clipSide(poly, clip[i], clip[(i + 1) % clip.size()] - clip[i], n, +1.f);
    cleanPolygon(poly);
    return poly;
}

// Cut `region` (a convex polygon) out of the surface it lies on. The surface may be made of several
// coplanar faces (a wall that already has holes is), so every face in the plane through p0 with
// normal n that overlaps the region is cut around it. sign < 0 only takes faces facing away from n
// (the far side of a wall). Together the faces must cover the region, else nothing is changed and
// false is returned. With addInner the region itself is then added as a face.
bool carveRegion(Document& doc, const std::vector<Vec3>& region, const Vec3& n, const Vec3& p0,
                 int sign, bool addInner, Face inner, bool requireCover = true) {
    if (region.size() < 3) return false;
    Face rf;
    rf.verts = region;
    const double A = polygonArea(region);
    struct Hit {
        Face face;
        std::vector<Vec3> reg;  // the region, oriented like this face
        double area;
    };
    std::vector<Hit> hits;
    double total = 0;
    const int owner = inner.group < 0 ? doc.context() : inner.group;  // only faces of the same group are cut
    for (const Face& F : doc.faces()) {
        if (F.group != owner) continue;
        const Vec3 nf = F.normal();
        const float d = Vec3::dotProduct(nf, n);
        if (std::fabs(d) < 0.9999f || (sign < 0 && d > 0.f)) continue;
        if (std::fabs(Vec3::dotProduct(F.verts[0] - p0, n)) > 2e-3f) continue;
        std::vector<Vec3> reg = region;
        if (Vec3::dotProduct(rf.normal(), nf) < 0.f) std::reverse(reg.begin(), reg.end());
        const std::vector<Vec3> inter = intersectConvex(F.verts, reg, nf);
        const double ia = inter.size() >= 3 ? polygonArea(inter) : 0.0;
        if (ia < 1e-6) continue;
        hits.push_back({F, reg, ia});
        total += ia;
    }
    // requireCover == false (a wall or floor that is dug into the solid): parts of the region that are
    // open already (a hole made earlier) need no cutting, so whatever overlaps is cut and the rest ignored.
    if (hits.empty() || (requireCover && total < A * (1.0 - 2e-3))) return false;
    if (requireCover && total > A * (1.0 + 2e-3)) {
        // Faces drawn on top of each other: use the smallest one that holds the whole region.
        int best = -1;
        for (size_t i = 0; i < hits.size(); ++i)
            if (hits[i].area > A * (1.0 - 2e-3) &&
                (best < 0 || polygonArea(hits[i].face.verts) < polygonArea(hits[size_t(best)].face.verts)))
                best = int(i);
        if (best < 0) return false;
        hits = {hits[size_t(best)]};
    }

    std::vector<Vec3> cuts;
    for (const Hit& h : hits) {
        const Vec3 nf = h.face.normal();
        const auto pieces = framePieces(h.face.verts, h.reg, nf);
        const auto cp = cutPointsOf(pieces, h.face.verts, h.reg);
        cuts.insert(cuts.end(), cp.begin(), cp.end());
        const int idx = findFace(doc, h.face.verts);
        if (idx < 0) continue;
        doc.eraseFace(idx);
        for (const auto& piece : pieces) {
            Face pf;
            pf.verts = piece;
            pf.color = h.face.color;
            pf.group = h.face.group;
            doc.addFace(std::move(pf), /*withBoundaryEdges=*/false);
        }
    }
    if (addInner) {
        if (Vec3::dotProduct(inner.normal(), hits[0].face.normal()) < 0.f)
            std::reverse(inner.verts.begin(), inner.verts.end());
        if (inner.group < 0) inner.group = hits[0].face.group;
        doc.addFace(std::move(inner), /*withBoundaryEdges=*/true);
    }
    for (const Vec3& p : cuts) doc.insertVertexOnEdges(p);
    for (const Vec3& p : region) doc.insertVertexOnEdges(p);  // corners resting on a neighbor's edge
    return true;
}

}  // namespace

bool embedFace(Document& doc, Face inner) {
    if (inner.verts.size() < 3) return false;
    const int owner = inner.group < 0 ? doc.context() : inner.group;  // a group's faces are left alone from outside
    for (const Face& F : doc.faces())
        if (F.group == owner && sameVertexSet(F.verts, inner.verts)) return false;  // already a face
    const Vec3 n = inner.normal();
    const Vec3 p0 = inner.verts[0];
    const auto coplanarWith = [&](const Face& F) {
        return F.group == owner && std::fabs(Vec3::dotProduct(F.normal(), n)) >= 0.9999f &&
               std::fabs(Vec3::dotProduct(F.verts[0] - p0, n)) <= 2e-3f;
    };

    // A corner drawn at (nearly) the border of the surface counts as on it: points a millimetre or so off a
    // corner or an edge of a face in the plane are moved onto it. Without this, a rectangle meant to reach the
    // border leaves a sliver or sticks out, and cannot be dug into the solid.
    constexpr float kSnap = 1.5e-3f;
    for (int pass = 0; pass < 2; ++pass)
        for (Vec3& v : inner.verts) {
            float best = kSnap;
            Vec3 target = v;
            for (const Face& F : doc.faces()) {
                if (!coplanarWith(F)) continue;
                for (size_t k = 0; k < F.verts.size(); ++k) {
                    const Vec3& a = F.verts[k];
                    const Vec3& b = F.verts[(k + 1) % F.verts.size()];
                    const Vec3 ab = b - a;
                    const float L2 = Vec3::dotProduct(ab, ab);
                    if (L2 < 1e-12f) continue;
                    const float t = std::clamp(Vec3::dotProduct(v - a, ab) / L2, 0.f, 1.f);
                    const bool atCorner = t <= 0.f || t >= 1.f;
                    const Vec3 cp = t <= 0.f ? a : (t >= 1.f ? b : a + ab * t);
                    const float d = (cp - v).length();
                    if (d < best || (atCorner && d < kSnap && d <= best + 1e-5f)) {
                        best = d;
                        target = cp;
                    }
                }
            }
            v = target;
        }

    if (carveRegion(doc, inner.verts, n, p0, 0, /*addInner=*/true, inner)) return true;

    // Sticking out a little past the border of the surface: use the part that lies on it.
    const double A = polygonArea(inner.verts);
    for (const Face& F : doc.faces()) {
        if (!coplanarWith(F)) continue;
        std::vector<Vec3> reg = inner.verts, outer = F.verts;
        if (Vec3::dotProduct(F.normal(), n) < 0.f) std::reverse(reg.begin(), reg.end());
        const std::vector<Vec3> trimmed = intersectConvex(reg, outer, F.normal());
        if (trimmed.size() < 3) continue;
        const double ta = polygonArea(trimmed);
        if (ta < A * 0.92 || ta > A * (1.0 - 2e-3)) continue;
        Face t = inner;
        t.verts = trimmed;
        if (Vec3::dotProduct(t.normal(), n) < 0.f) std::reverse(t.verts.begin(), t.verts.end());
        t.center = OptPoint{};  // the center of the full rectangle is no longer the center
        if (carveRegion(doc, t.verts, n, p0, 0, /*addInner=*/true, t)) return true;
    }
    return false;
}

namespace {
}  // namespace

bool pushPullEmbedded(Document& doc, int index, float dist) {
    if (index < 0 || index >= int(doc.faces().size()) || std::fabs(dist) < 1e-4f) return false;
    if (!pushPullBordered(doc, {index})) return false;
    return pushPull(doc, {index}, dist);
}

// ------------------------------------------------------------ offset of lines

namespace {
bool samePoint(const Vec3& a, const Vec3& b) { return (a - b).length() < 1e-3f; }
}  // namespace

bool findEdgeChain(const Document& doc, int edgeIndex, const Vec3& viewDir, EdgeChain& out) {
    const auto& E = doc.edges();
    if (edgeIndex < 0 || edgeIndex >= int(E.size())) return false;
    const Edge& e0 = E[size_t(edgeIndex)];
    const Vec3 d0 = e0.b - e0.a;
    if (d0.length() < 1e-4f) return false;

    // The plane: from the clicked edge and a neighbour that is not in line with it.
    Vec3 n(0, 0, 0);
    for (size_t i = 0; i < E.size() && n.length() < 0.5f; ++i) {
        if (int(i) == edgeIndex) continue;
        const Edge& f = E[i];
        const bool touches = samePoint(f.a, e0.a) || samePoint(f.a, e0.b) || samePoint(f.b, e0.a) || samePoint(f.b, e0.b);
        if (!touches) continue;
        const Vec3 c = Vec3::crossProduct(d0, f.b - f.a);
        if (c.length() > 1e-4f * d0.length() * (f.b - f.a).length()) n = c.normalized();
    }
    if (n.length() < 0.5f) {  // a single straight line: the ground, or the plane that faces the viewer
        const Vec3 dir = d0.normalized();
        if (std::fabs(dir.z()) < 0.99f && std::fabs(viewDir.z()) > 0.2f) {
            n = Vec3(0, 0, 1);
        } else {
            n = viewDir - dir * Vec3::dotProduct(viewDir, dir);
            if (n.length() < 1e-4f) n = Vec3(0, 0, 1);
            n = n.normalized();
        }
    }
    const float dPlane = Vec3::dotProduct(n, e0.a);
    std::vector<char> inPlane(E.size(), 0);
    for (size_t i = 0; i < E.size(); ++i)
        inPlane[i] = (E[i].b - E[i].a).length() > 1e-4f && std::fabs(Vec3::dotProduct(n, E[i].a) - dPlane) < 1.5e-3f &&
                     std::fabs(Vec3::dotProduct(n, E[i].b) - dPlane) < 1.5e-3f;

    // Follow the chain from point q (arrived over edge `from`): the single other in-plane edge there.
    std::vector<char> used(E.size(), 0);
    used[size_t(edgeIndex)] = 1;
    auto follow = [&](Vec3 q, int from, std::vector<Vec3>& pts, std::vector<int>& edges, bool& closedLoop) {
        closedLoop = false;
        for (;;) {
            int next = -1, count = 0;
            for (size_t i = 0; i < E.size(); ++i) {
                if (!inPlane[i] || int(i) == from) continue;
                if (samePoint(E[i].a, q) || samePoint(E[i].b, q)) {
                    ++count;
                    next = int(i);
                }
            }
            if (count != 1) return;                 // end of the line, or a junction
            if (next == edgeIndex) { closedLoop = true; return; }
            if (used[size_t(next)]) return;
            used[size_t(next)] = 1;
            const Vec3 other = samePoint(E[size_t(next)].a, q) ? E[size_t(next)].b : E[size_t(next)].a;
            pts.push_back(other);
            edges.push_back(next);
            from = next;
            q = other;
        }
    };
    std::vector<Vec3> fwd;
    std::vector<int> fwdEdges;
    bool closedLoop = false;
    follow(e0.b, edgeIndex, fwd, fwdEdges, closedLoop);
    std::vector<Vec3> back;
    std::vector<int> backEdges;
    bool dummy = false;
    if (!closedLoop) follow(e0.a, edgeIndex, back, backEdges, dummy);

    EdgeChain ch;
    ch.normal = n;
    ch.closed = closedLoop;
    for (size_t i = back.size(); i-- > 0;) ch.pts.push_back(back[i]);
    ch.pts.push_back(e0.a);
    ch.pts.push_back(e0.b);
    for (const Vec3& p : fwd) ch.pts.push_back(p);
    for (size_t i = backEdges.size(); i-- > 0;) ch.edges.push_back(backEdges[i]);
    ch.clicked = int(ch.edges.size());
    ch.edges.push_back(edgeIndex);
    for (int ei : fwdEdges) ch.edges.push_back(ei);
    if (ch.closed) {
        // the last point came back to the start: drop the repeat, the closing segment is edge fwdEdges.back()
        if (samePoint(ch.pts.front(), ch.pts.back()) && ch.pts.size() > 3) ch.pts.pop_back();
    }
    out = std::move(ch);
    return out.pts.size() >= 2;
}

bool offsetChainPoints(const EdgeChain& ch, float dist, std::vector<Vec3>& out) {
    out.clear();
    const size_t N = ch.pts.size();
    if (N < 2) return false;
    const size_t segs = ch.closed ? N : N - 1;
    std::vector<Vec3> m(segs), dir(segs);
    for (size_t i = 0; i < segs; ++i) {
        const Vec3 d = ch.pts[(i + 1) % N] - ch.pts[i];
        if (d.length() < 1e-6f) return false;
        dir[i] = d.normalized();
        m[i] = Vec3::crossProduct(ch.normal, dir[i]).normalized();
    }
    for (size_t i = 0; i < N; ++i) {
        const bool hasPrev = ch.closed || i > 0, hasNext = ch.closed || i + 1 < N;
        if (hasPrev && hasNext) {
            const Vec3& mp = m[(i + segs - 1) % segs];
            const Vec3& mn = m[i % segs];
            const float k = 1.f + Vec3::dotProduct(mp, mn);
            if (k < 0.05f) return false;  // a near 180 degree turn: the miter is unbounded
            out.push_back(ch.pts[i] + (mp + mn) * (dist / k));
        } else if (hasNext) {
            out.push_back(ch.pts[i] + m[0] * dist);
        } else {
            out.push_back(ch.pts[i] + m[segs - 1] * dist);
        }
    }
    // Every segment must keep its direction, else the offset folded over itself.
    for (size_t i = 0; i < segs; ++i)
        if (Vec3::dotProduct(out[(i + 1) % N] - out[i], dir[i]) <= 1e-6f) return false;
    return true;
}

int addOffsetChain(Document& doc, const EdgeChain& ch, float dist) {
    std::vector<Vec3> pts;
    if (std::fabs(dist) < 1e-4f || !offsetChainPoints(ch, dist, pts)) return 0;
    const size_t N = pts.size();
    const size_t segs = ch.closed ? N : N - 1;
    int added = 0;
    for (size_t i = 0; i < segs; ++i) {
        const Edge src = doc.edges()[size_t(ch.edges[i])];  // copy: addEdge may reallocate
        if (doc.addEdge(pts[i], pts[(i + 1) % N], src.center, src.group)) {
            ++added;
            if (src.color != Color()) doc.paintEdge(int(doc.edges().size()) - 1, src.color);
        }
    }
    return added;
}
