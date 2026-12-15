#include "tools/Inference.h"

#include "core/Picking.h"

#include <algorithm>
#include <cmath>

namespace {
// p (on the face's plane) lies inside the convex face.
bool pointInFace(const Face& f, const Vec3& p) {
    const Vec3 n = f.normal();
    for (size_t k = 0; k < f.verts.size(); ++k) {
        const Vec3 e = f.verts[(k + 1) % f.verts.size()] - f.verts[k];
        if (Vec3::dotProduct(Vec3::crossProduct(e, p - f.verts[k]), n) < -1e-3f * e.length()) return false;
    }
    return true;
}

// The click is on an edge that lies in `plane` (an end point, a midpoint or a point on it): line the plane's
// axes up with that edge (u along it, v perpendicular to it, both in the surface). Prefers the edge under
// the cursor; at a corner, the longest edge in the plane that runs through the point.
void alignPlaneToEdge(const Document& doc, const PointerEvent& ev, DrawPlane& plane, const Vec3& p) {
    const auto inPlane = [&](const Vec3& q) {
        return std::fabs(Vec3::dotProduct(q - plane.origin, plane.n)) < 2e-3f;
    };
    const auto usable = [&](const Edge& e) { return doc.canPick(e) && inPlane(e.a) && inPlane(e.b) && (e.b - e.a).length() > 1e-4f; };
    const auto passesThrough = [&](const Edge& e) {
        const Vec3 ab = e.b - e.a;
        const float t = std::clamp(Vec3::dotProduct(p - e.a, ab) / Vec3::dotProduct(ab, ab), 0.f, 1.f);
        return (e.a + ab * t - p).length() < 1e-3f;
    };
    int best = -1;
    const EdgeHit eh = pickEdge(doc, ev.ray, ev.pixelScale, 10.f);
    if (eh.valid() && usable(doc.edges()[size_t(eh.index)]) && passesThrough(doc.edges()[size_t(eh.index)])) {
        best = eh.index;
    } else {
        float longest = 0.f;
        for (size_t i = 0; i < doc.edges().size(); ++i) {
            const Edge& e = doc.edges()[i];
            if (!usable(e) || !passesThrough(e)) continue;
            if ((e.b - e.a).length() > longest) {
                longest = (e.b - e.a).length();
                best = int(i);
            }
        }
    }
    if (best < 0) return;
    const Edge& e = doc.edges()[size_t(best)];
    Vec3 u = e.b - e.a;
    u = u - plane.n * Vec3::dotProduct(u, plane.n);
    if (u.length() < 1e-5f) return;
    u = u.normalized();
    // Already along the plane's axes: keep them (and the world grid on world-aligned surfaces).
    if (std::fabs(Vec3::dotProduct(u, plane.u)) > 0.99999f || std::fabs(Vec3::dotProduct(u, plane.v)) > 0.99999f)
        return;
    plane.u = u;
    plane.v = Vec3::crossProduct(plane.n, u);
    plane.origin = p;  // the grid starts at the click
}
}  // namespace

std::vector<int> edgesThrough(const Document& doc, const Vec3& p) {
    std::vector<int> out;
    const auto& edges = doc.edges();
    for (size_t i = 0; i < edges.size(); ++i) {
        const Edge& e = edges[i];
        if (!doc.canSnap(e)) continue;
        const Vec3 ab = e.b - e.a;
        const float len2 = ab.lengthSquared();
        if (len2 < 1e-12f) continue;
        const float t = Vec3::dotProduct(p - e.a, ab) / len2;
        if (t < -1e-4f || t > 1.f + 1e-4f) continue;
        if ((e.a + ab * t - p).length() < 1e-3f) out.push_back(int(i));
    }
    return out;
}

std::vector<EdgeInference> edgeInferences(const Document& doc, const Vec3& start) {
    std::vector<EdgeInference> out;
    auto add = [&](Vec3 d, bool perpendicular) {
        if (d.length() < 1e-6f) return;
        d = d.normalized();
        for (int k = 0; k < 3; ++k)
            if (std::fabs(d[k]) > 0.9999f) return;  // a world axis: the red / green / blue inference covers it
        for (const EdgeInference& o : out)
            if (std::fabs(Vec3::dotProduct(o.dir, d)) > 0.9999f) return;
        out.push_back({d, perpendicular});
    };
    for (int i : edgesThrough(doc, start)) {
        const Edge& e = doc.edges()[size_t(i)];
        const Vec3 ed = (e.b - e.a).normalized();
        bool onSurface = false;
        for (const Face& f : doc.faces()) {
            if (!doc.canSnap(f) || f.verts.size() < 3) continue;
            const Vec3 n = f.normal();
            const auto inPlane = [&](const Vec3& q) { return std::fabs(Vec3::dotProduct(q - f.verts[0], n)) < 1e-3f; };
            if (!inPlane(e.a) || !inPlane(e.b)) continue;
            // the face borders the edge: some side of its outline runs along the edge
            bool borders = false;
            for (size_t k = 0; k < f.verts.size() && !borders; ++k) {
                const Vec3 p = f.verts[k], q = f.verts[(k + 1) % f.verts.size()];
                const Vec3 pq = q - p;
                if (pq.length() < 1e-6f || std::fabs(Vec3::dotProduct(pq.normalized(), ed)) < 0.9999f) continue;
                const Vec3 off = p - e.a;
                borders = (off - ed * Vec3::dotProduct(off, ed)).length() < 1e-3f;  // on the edge's line
            }
            if (!borders) continue;
            onSurface = true;
            add(Vec3::crossProduct(n, ed), true);
        }
        if (!onSurface) add(Vec3::crossProduct(Vec3(0, 0, 1), ed), true);
        add(ed, false);
    }
    return out;
}

bool overPicture(const Document& doc, const Ray& ray) {
    // Any shown picture counts, locked ones too: a traced plan is usually locked so it cannot be moved by accident,
    // and the drawing tools (which cannot pick a locked group) must still give the exact point on it.
    float t = 0.f;
    for (const Face& f : doc.faces())
        if (f.image && !f.invisible() && rayFace(f, ray, t)) return true;
    return false;
}

Str closedGroupHint(const Document& doc, const Ray& ray) {
    const FaceHit h = pickFace(doc, ray);
    if (!h.valid()) return Str();
    const int g = doc.faces()[size_t(h.index)].group;
    if (g < 0 || doc.unitOf(g) < 0) return Str();  // loose, or the group being edited
    return Str("On a closed group: what you draw here stays separate from it. "
               "Double-click the group first to draw on it (then Push/Pull can cut into it).");
}

SnapResult snapToPlane(const Document& doc, const PointerEvent& ev, const DrawPlane& plane,
                       bool vertexMustBeOnPlane, bool skipSelected) {
    SnapResult r;

    std::function<bool(const Vec3&)> accept;
    if (vertexMustBeOnPlane)
        accept = [&plane](const Vec3& p) {
            return std::fabs(Vec3::dotProduct(p - plane.origin, plane.n)) < 1e-3f;
        };

    if (auto s = pickSnapPoint(doc, ev.ray, ev.pixelScale, 10.f, accept, skipSelected)) {
        r.point = s->p;
        r.valid = true;
        r.kind = s->kind;
        return r;
    }

    // A guide line under the cursor: slide along it (once the point is on the drawing plane
    // when the tool needs that).
    if (auto g = pickPointOnGuide(doc, ev.ray, ev.pixelScale)) {
        const bool onPlane = std::fabs(Vec3::dotProduct(*g - plane.origin, plane.n)) < 1e-3f;
        if (!vertexMustBeOnPlane || onPlane) {
            r.point = *g;
            r.valid = true;
            r.kind = SnapKind::OnGuide;
            return r;
        }
    }

    const auto onPlane = [&](const Vec3& p) {
        return std::fabs(Vec3::dotProduct(p - plane.origin, plane.n)) < 1e-3f;
    };

    // Any point along an existing edge.
    if (auto e = pickPointOnEdge(doc, ev.ray, ev.pixelScale, 8.f)) {
        if (!vertexMustBeOnPlane || onPlane(*e)) {
            r.point = *e;
            r.valid = true;
            r.kind = SnapKind::OnEdge;
            return r;
        }
    }

    // Any point on an existing face. On the drawing plane the point is snapped to that plane's grid
    // (a rotated box has a rotated grid), as long as it stays on the face.
    const FaceHit fh = pickFace(doc, ev.ray);
    if (fh.index >= 0) {
        const Face& f = doc.faces()[size_t(fh.index)];
        Vec3 p = ev.ray.o + ev.ray.d * fh.t;
        const Vec3 n = f.normal();
        const DrawPlane fp = onPlane(p) ? plane
                                        : (std::fabs(n.z()) > 0.9999f ? DrawPlane::horizontal(f.verts[0].z()) : DrawPlane());
        if (!f.image && (onPlane(p) || std::fabs(n.z()) > 0.9999f)) {  // a picture is traced at the exact point
            const Vec3 q = fp.at(snapValue(fp.uCoord(p), gridStep()), snapValue(fp.vCoord(p), gridStep()));
            if (pointInFace(f, q)) p = q;
        }
        if (!vertexMustBeOnPlane || onPlane(p)) {
            r.point = p;
            r.valid = true;
            r.kind = SnapKind::OnFace;
            r.faceNormal = n;
            r.faceIndex = fh.index;
            return r;
        }
    }

    float t = 0.f;
    if (!rayPlane(ev.ray, plane.origin, plane.n, t) || t > 5000.f) return r;
    const Vec3 hit = ev.ray.o + ev.ray.d * t;
    if (overPicture(doc, ev.ray)) {  // over a (locked) picture: the exact point, so plans can be traced
        r.point = hit;
        r.valid = true;
        r.kind = SnapKind::None;
        return r;
    }
    r.point = plane.at(snapValue(plane.uCoord(hit), gridStep()), snapValue(plane.vCoord(hit), gridStep()));
    r.valid = true;
    r.kind = SnapKind::Grid;
    return r;
}

StartPlane chooseStartPlane(const Document& doc, const PointerEvent& ev, int lockAxis, int onSurface) {
    StartPlane out;
    const SnapResult s0 = snapToPlane(doc, ev, DrawPlane::horizontal(0.f), false);
    if (!s0.valid) return out;
    out.point = s0.point;
    out.kind = s0.kind;
    out.valid = true;

    // 1. The user fixed the plane: perpendicular to the X / Y / Z axis through the start point.
    if (lockAxis >= 0) {
        Vec3 n(0, 0, 0);
        n[lockAxis] = 1.f;
        out.plane = lockAxis == 2 ? DrawPlane::horizontal(s0.point.z()) : DrawPlane::fromNormal(s0.point, n);
        return out;
    }

    // 2. Which surface? The one under the cursor, or in surface mode (Shift) one of the surfaces that
    //    the snapped point (an end point or a point on an edge) belongs to.
    int face = -1;
    if (onSurface > 0) {
        // Candidates, one per plane: vertical ones first (a door stands up), then the one facing the
        // camera most. Each Shift tap moves on to the next candidate.
        struct Cand {
            int face;
            Vec3 n;
            float rank;
        };
        std::vector<Cand> cands;
        for (size_t fi = 0; fi < doc.faces().size(); ++fi) {
            const Face& f = doc.faces()[fi];
            if (!doc.canPick(f)) continue;
            const Vec3 fn = f.normal();
            if (std::fabs(Vec3::dotProduct(s0.point - f.verts[0], fn)) > 2e-3f) continue;
            bool inside = true;
            for (size_t k = 0; k < f.verts.size() && inside; ++k) {
                const Vec3 e = f.verts[(k + 1) % f.verts.size()] - f.verts[k];
                if (Vec3::dotProduct(Vec3::crossProduct(e, s0.point - f.verts[k]), fn) < -1e-3f * e.length())
                    inside = false;
            }
            if (!inside) continue;
            bool samePlane = false;
            for (const Cand& cd : cands)
                samePlane = samePlane || std::fabs(Vec3::dotProduct(cd.n, fn)) > 0.9999f;
            if (samePlane) continue;
            const bool vertical = std::fabs(fn.z()) < 0.7f;
            cands.push_back({int(fi), fn, (vertical ? 0.f : 10.f) - std::fabs(Vec3::dotProduct(fn, ev.ray.d))});
        }
        std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.rank < b.rank; });
        if (!cands.empty()) {
            const Cand& pick = cands[size_t(onSurface - 1) % cands.size()];
            face = pick.face;
            out.faceCount = int(cands.size());
        } else {
            const std::vector<FaceHit> under = pickFacesNear(doc, ev.ray);
            if (!under.empty()) {
                face = under[0].index;
                out.faceCount = 1;
            }
        }
        out.face = face;
    } else {
        // The face under the cursor, unless the cursor sits on a point (end point, edge, guide) that is
        // not on that face's plane: then the user means that point, at its own height.
        const FaceHit under = pickFace(doc, ev.ray);
        if (under.index >= 0) {
            const Face& uf = doc.faces()[size_t(under.index)];
            const bool featureOffFace = isFeature(s0.kind) && s0.kind != SnapKind::OnFace &&
                                        std::fabs(Vec3::dotProduct(s0.point - uf.verts[0], uf.normal())) > 2e-3f;
            if (!featureOffFace) face = under.index;
        }
    }

    // 3. On a surface: the plane of that surface, with its local axes; the start snaps on that plane.
    if (face >= 0 && face < int(doc.faces().size())) {
        out.face = face;  // the surface under the cursor (tools highlight it)
        out.plane = planeOfFace(doc.faces()[size_t(face)], s0.point);
        if (onSurface == 0) {
            const SnapResult s1 = snapToPlane(doc, ev, out.plane, true);
            if (s1.valid) {
                out.point = s1.point;
                out.kind = s1.kind;
            }
        }
        // Started on an edge of the surface: that edge and its perpendicular in the surface are the axes.
        if (out.kind == SnapKind::OnEdge || out.kind == SnapKind::Endpoint || out.kind == SnapKind::Midpoint)
            alignPlaneToEdge(doc, ev, out.plane, out.point);
        return out;
    }

    // 4. Otherwise the ground, or the height of the snapped point. On a horizontal edge the rectangle
    //    lines up with that edge.
    out.plane = DrawPlane::horizontal(s0.point.z());
    if (s0.kind == SnapKind::OnEdge || s0.kind == SnapKind::Endpoint || s0.kind == SnapKind::Midpoint) {
        const EdgeHit eh = pickEdge(doc, ev.ray, ev.pixelScale, 10.f);
        if (eh.valid()) {
            const Edge& ed = doc.edges()[size_t(eh.index)];
            Vec3 u = ed.b - ed.a;
            if (std::fabs(u.z()) < 1e-4f && u.length() > 1e-4f) {
                u = u.normalized();
                if (std::fabs(u.x() * u.y()) > 1e-4f) {  // not along the world axes
                    out.plane.u = u;
                    out.plane.v = Vec3::crossProduct(Vec3(0, 0, 1), u);
                    out.plane.origin = s0.point;
                }
            }
        }
    }
    return out;
}

bool retargetPlaneToCursorFace(const Document& doc, const PointerEvent& ev, const Vec3& start, DrawPlane& plane,
                               int* face) {
    const FaceHit under = pickFace(doc, ev.ray);
    if (under.index < 0) return false;
    const Face& f = doc.faces()[size_t(under.index)];
    const Vec3 n = f.normal();
    if (std::fabs(Vec3::dotProduct(start - f.verts[0], n)) > 2e-3f) return false;  // start not in its plane
    if (!pointInFace(f, start)) return false;                                         // ... or not on this face
    if (std::fabs(Vec3::dotProduct(n, plane.n)) > 0.9999f) {
        if (face) *face = under.index;  // same plane as now (maybe another piece of it)
        return false;
    }
    plane = planeOfFace(f, start);
    if (face) *face = under.index;
    return true;
}

bool retargetPlaneToSnapPoint(const Document& doc, const PointerEvent& ev, const Vec3& start, DrawPlane& plane, int* face) {
    std::optional<Vec3> target;
    if (const auto sp = pickSnapPoint(doc, ev.ray, ev.pixelScale, 10.f)) target = sp->p;
    else target = pickPointOnEdge(doc, ev.ray, ev.pixelScale, 8.f);
    if (!target || (*target - start).length() < 1e-4f) return false;
    if (std::fabs(Vec3::dotProduct(*target - start, plane.n)) <= 2e-3f) return false;  // already on the plane
    const Vec3 dir = (*target - start).normalized();
    for (size_t i = 0; i < doc.faces().size(); ++i) {
        const Face& f = doc.faces()[i];
        if (!doc.canPick(f) || f.verts.size() < 3) continue;
        const Vec3 n = f.normal();
        if (std::fabs(Vec3::dotProduct(start - f.verts[0], n)) > 2e-3f) continue;          // start not in its plane
        if (std::fabs(Vec3::dotProduct(*target - f.verts[0], n)) > 2e-3f) continue;        // target not in its plane
        if (std::fabs(Vec3::dotProduct(dir, n)) > 1e-3f || !pointInFace(f, start)) continue;  // start must be on it
        plane = planeOfFace(f, start);
        // Line the shape up with the longest drawn line that leaves the start point in this plane (the surface may
        // be cut into pieces that are not rectangles, whose own axes would then be the world grid, at an angle to
        // a turned object).
        float best = 0.f;
        for (const Edge& e : doc.edges()) {
            if (!doc.canPick(e)) continue;
            Vec3 d;
            if (nearlyEqual(e.a, start)) d = e.b - e.a;
            else if (nearlyEqual(e.b, start)) d = e.a - e.b;
            else continue;
            const float len = d.length();
            if (len < 1e-4f || std::fabs(Vec3::dotProduct(d * (1.f / len), plane.n)) > 1e-3f || len <= best) continue;
            best = len;
            plane.u = (d - plane.n * Vec3::dotProduct(d, plane.n)).normalized();
            plane.v = Vec3::crossProduct(plane.n, plane.u);
            plane.origin = start;
        }
        if (face) *face = int(i);
        return true;
    }
    return false;
}

int axisFromKey(int key) {
    switch (key) {
    case Key::X:
    case Key::Right: return 0;
    case Key::Y:
    case Key::Left: return 1;
    case Key::Z:
    case Key::Up: return 2;
    default: return -1;
    }
}

const char* axisName(int axis) {
    static const char* names[] = {"X (red)", "Y (green)", "Z (blue)"};
    return (axis >= 0 && axis < 3) ? names[axis] : "";
}
