#include "core/Picking.h"

#include <cstdint>
#include <unordered_map>

#include <algorithm>
#include <cmath>
#include <limits>

bool rayFace(const Face& f, const Ray& r, float& tOut) {
    if (f.verts.size() < 3) return false;
    const Vec3 n = f.normal();
    const float denom = Vec3::dotProduct(n, r.d);
    if (std::fabs(denom) < 1e-6f) return false;
    const float t = Vec3::dotProduct(f.verts[0] - r.o, n) / denom;
    if (t < 0.f) return false;

    const Vec3 p = r.o + r.d * t;
    const size_t c = f.verts.size();
    for (size_t i = 0; i < c; ++i) {  // convex point-in-polygon
        const Vec3& a = f.verts[i];
        const Vec3& b = f.verts[(i + 1) % c];
        if (Vec3::dotProduct(Vec3::crossProduct(b - a, p - a), n) < -1e-5f) return false;
    }
    tOut = t;
    return true;
}

FaceHit pickFace(const Document& doc, const Ray& ray) {
    // Nearest face; among faces at the same depth (one drawn on top of another) the smallest.
    const std::vector<FaceHit> near = pickFacesNear(doc, ray);
    return near.empty() ? FaceHit{} : near.front();
}

float faceArea(const Face& f) {
    Vec3 sum(0, 0, 0);
    for (size_t i = 0; i < f.verts.size(); ++i) sum += Vec3::crossProduct(f.verts[i], f.verts[(i + 1) % f.verts.size()]);
    return 0.5f * sum.length();
}

std::vector<FaceHit> pickFacesNear(const Document& doc, const Ray& ray) {
    std::vector<FaceHit> all;
    float tmin = std::numeric_limits<float>::max();
    const auto& faces = doc.faces();
    for (size_t i = 0; i < faces.size(); ++i) {
        float t;
        if (!doc.canPick(faces[i]) || !rayFace(faces[i], ray, t)) continue;
        FaceHit h;
        h.index = int(i);
        h.t = t;
        all.push_back(h);
        tmin = std::min(tmin, t);
    }
    const float tol = std::max(2e-3f, 2e-4f * tmin);
    std::vector<FaceHit> out;
    for (const FaceHit& h : all)
        if (h.t <= tmin + tol) out.push_back(h);
    std::sort(out.begin(), out.end(), [&](const FaceHit& a, const FaceHit& b) {
        const float aa = faceArea(faces[size_t(a.index)]), ab = faceArea(faces[size_t(b.index)]);
        if (std::fabs(aa - ab) > 1e-6f) return aa < ab;
        return a.index < b.index;
    });
    return out;
}

std::vector<int> faceStackLevels(const Document& doc) {
    const auto& F = doc.faces();
    std::vector<int> level(F.size(), 0);
    std::vector<float> area(F.size());
    std::vector<Vec3> nrm(F.size()), cen(F.size());
    // Only faces in the same plane can stack: group them by their plane (normal turned to point "up" in a fixed
    // sense, and its distance from the origin), rounded, and compare within a group only. Rounding can put two
    // coplanar faces whose plane sits right on a rounding boundary into different groups; they then just draw
    // without the extra depth offset, as every face did on models above the old 2500-face limit.
    std::unordered_map<std::uint64_t, std::vector<int>> groups;
    for (size_t i = 0; i < F.size(); ++i) {
        if (F[i].verts.size() < 3) continue;
        area[i] = faceArea(F[i]);
        Vec3 n = F[i].normal();
        nrm[i] = n;
        Vec3 c(0, 0, 0);
        for (const Vec3& v : F[i].verts) c += v;
        cen[i] = c * (1.f / float(F[i].verts.size()));
        const float sgn = (n.x() > 1e-6f || (std::fabs(n.x()) <= 1e-6f && (n.y() > 1e-6f || (std::fabs(n.y()) <= 1e-6f && n.z() > 0.f)))) ? 1.f : -1.f;
        n = n * sgn;
        const float d = Vec3::dotProduct(n, F[i].verts[0]);
        auto q = [](float v, float step) { return std::uint64_t(std::int64_t(std::llround(v / step)) & 0xFFFF); };
        const std::uint64_t key = q(n.x(), 0.01f) | (q(n.y(), 0.01f) << 16) | (q(n.z(), 0.01f) << 32) | (q(d, 0.01f) << 48);
        groups[key].push_back(int(i));
    }
    for (const auto& kv : groups) {
        const std::vector<int>& g = kv.second;
        if (g.size() < 2 || g.size() > 4000) continue;  // a huge flat surface: not worth the quadratic check
        for (int i : g)
            for (int j : g) {
                if (i == j || area[size_t(j)] <= area[size_t(i)] * 1.0001f + 1e-6f) continue;
                if (std::fabs(Vec3::dotProduct(nrm[size_t(i)], nrm[size_t(j)])) < 0.9999f) continue;
                const Face& fj = F[size_t(j)];
                if (std::fabs(Vec3::dotProduct(cen[size_t(i)] - fj.verts[0], nrm[size_t(j)])) > 2e-3f) continue;
                bool inside = true;
                const size_t c = fj.verts.size();
                for (size_t k = 0; k < c && inside; ++k) {
                    const Vec3 e = fj.verts[(k + 1) % c] - fj.verts[k];
                    if (Vec3::dotProduct(Vec3::crossProduct(e, cen[size_t(i)] - fj.verts[k]), nrm[size_t(j)]) < -1e-3f * e.length())
                        inside = false;
                }
                if (inside) ++level[size_t(i)];
            }
    }
    return level;
}

EdgeHit pickEdge(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx) {
    EdgeHit best;
    float bestT = std::numeric_limits<float>::max();
    const auto& edges = doc.edges();
    for (size_t i = 0; i < edges.size(); ++i) {
        if (!doc.canPick(edges[i])) continue;
        float t;
        const float dist = raySegmentDistance(ray, edges[i].a, edges[i].b, t);
        if (dist <= pickTolerance(ray, pixelScale, t, tolerancePx) && t < bestT) {
            bestT = t;
            best.index = int(i);
            best.t = t;
        }
    }
    return best;
}

std::optional<Vec3> pickVertex(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx,
                                    const std::function<bool(const Vec3&)>& accept) {
    std::optional<Vec3> best;
    float bestScore = std::numeric_limits<float>::max();  // distance in "pixel units"

    auto consider = [&](const Vec3& p) {
        if (accept && !accept(p)) return;
        float t;
        const float dist = rayPointDistance(ray, p, t);
        if (t <= 0.f || dist > pickTolerance(ray, pixelScale, t, tolerancePx)) return;
        const float score = dist / t;
        if (score < bestScore) {
            bestScore = score;
            best = p;
        }
    };

    for (const Edge& e : doc.edges()) {
        if (!doc.canSnap(e)) continue;
        consider(e.a);
        consider(e.b);
    }
    for (const Face& f : doc.faces()) {
        if (!doc.canSnap(f)) continue;
        for (const Vec3& v : f.verts) consider(v);
    }
    return best;
}

// True if a face stands between the eye (the ray's origin) and p, so the camera cannot see p. Like SketchUp, the
// cursor does not snap to hidden points and edges. Faces p lies on (or within 1 mm of) do not hide it; faces being
// moved (skipSelected) do not count.
bool hiddenFromEye(const Document& doc, const Vec3& eye, const Vec3& p, bool skipSelected) {
    const Vec3 d = p - eye;
    const float dist = d.length();
    if (dist < 1e-6f) return false;
    Ray sight;
    sight.o = eye;
    sight.d = d * (1.f / dist);
    for (const Face& f : doc.faces()) {
        if (!doc.canSnap(f) || (skipSelected && f.selected)) continue;
        float t;
        // A face within a millimeter of p does not hide it: boards butted together (often a hair apart) must not
        // hide each other's corners.
        if (rayFace(f, sight, t) && t < dist * (1.f - 1e-4f) - 1e-3f) return true;
    }
    return false;
}

static bool segmentFaceIntersection(const Vec3& a, const Vec3& b, const Face& face, Vec3& point) {
    if (face.verts.size() < 3) return false;
    const Vec3 normal = face.normal();
    if (normal.lengthSquared() < 1e-12f) return false;
    const Vec3 delta = b - a;
    const float denom = Vec3::dotProduct(normal, delta);
    if (std::fabs(denom) < 1e-8f) return false;  // parallel or coplanar
    const float t = Vec3::dotProduct(face.verts[0] - a, normal) / denom;
    if (t < -1e-5f || t > 1.f + 1e-5f) return false;
    point = a + delta * std::clamp(t, 0.f, 1.f);
    for (size_t i = 0; i < face.verts.size(); ++i) {
        const Vec3& v = face.verts[i];
        const Vec3 edge = face.verts[(i + 1) % face.verts.size()] - v;
        if (Vec3::dotProduct(Vec3::crossProduct(edge, point - v), normal) <
            -1e-4f * edge.length() * normal.length()) return false;
    }
    return true;
}

std::optional<SnapPoint> pickSnapPoint(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx,
                                       const std::function<bool(const Vec3&)>& accept, bool skipSelected) {
    std::optional<SnapPoint> best;
    float bestScore = std::numeric_limits<float>::max();
    auto consider = [&](const Vec3& p, SnapKind kind) {
        if (accept && !accept(p)) return;
        float t;
        const float dist = rayPointDistance(ray, p, t);
        if (t <= 0.f || dist > pickTolerance(ray, pixelScale, t, tolerancePx)) return;
        if (hiddenFromEye(doc, ray.o, p, skipSelected)) return;
        const float weight = (kind == SnapKind::Midpoint) ? 1.5f : (kind == SnapKind::Intersection ? 0.8f : 1.f);
        const float score = dist / t * weight;
        if (score < bestScore) {
            bestScore = score;
            best = SnapPoint{p, kind};
        }
    };

    for (const Edge& e : doc.edges()) {
        if (!doc.canSnap(e) || (skipSelected && e.selected)) continue;
        consider(e.a, SnapKind::Endpoint);
        consider(e.b, SnapKind::Endpoint);
        consider((e.a + e.b) * 0.5f, SnapKind::Midpoint);
        if (e.center.set) consider(e.center.p, SnapKind::Center);
    }
    for (const Face& f : doc.faces()) {
        if (!doc.canSnap(f) || (skipSelected && f.selected)) continue;
        for (const Vec3& v : f.verts) consider(v, SnapKind::Endpoint);
        if (f.center.set) consider(f.center.p, SnapKind::Center);
    }
    // While editing a group, add crossing points where an edge in the edit context meets a face outside it,
    // or vice versa. Those points are useful as true 3D intersections when drawing inside a group or Push/Pulling.
    if (doc.context() >= 0) {
        const auto inEditContext = [&doc](int group) { return doc.unitOf(group) != -2; };
        const auto& faces = doc.faces();
        for (const Edge& edge : doc.edges()) {
            if (!doc.canSnap(edge) || (skipSelected && edge.selected)) continue;
            float edgeT = 0.f;
            const float edgeDist = raySegmentDistance(ray, edge.a, edge.b, edgeT);
            if (edgeT <= 0.f || edgeDist > pickTolerance(ray, pixelScale, edgeT, tolerancePx)) continue;
            const bool edgeInContext = inEditContext(edge.group);
            for (const Face& face : faces) {
                if (!doc.canSnap(face) || (skipSelected && face.selected) ||
                    edgeInContext == inEditContext(face.group)) continue;
                Vec3 p;
                if (segmentFaceIntersection(edge.a, edge.b, face, p)) consider(p, SnapKind::Intersection);
            }
        }
    }

    // Guide points (the two points a guide was made from) are end point snaps too.
    for (const Guide& g : doc.guides()) {
        consider(g.a, SnapKind::Endpoint);
        consider(g.b, SnapKind::Endpoint);
    }
    for (const GuidePoint& g : doc.guidePoints())
        if (!g.hidden) consider(g.p, SnapKind::GuidePoint);
    return best;
}

std::optional<Vec3> pickPointOnGuide(const Document& doc, const Ray& ray, float pixelScale,
                                          float tolerancePx) {
    std::optional<Vec3> best;
    float bestScore = std::numeric_limits<float>::max();
    for (const Guide& g : doc.guides()) {
        const Vec3 v = g.b - g.a;
        const Vec3 w0 = ray.o - g.a;
        const float A = Vec3::dotProduct(ray.d, ray.d);
        const float B = Vec3::dotProduct(ray.d, v);
        const float C = Vec3::dotProduct(v, v);
        const float D = Vec3::dotProduct(ray.d, w0);
        const float E = Vec3::dotProduct(v, w0);
        if (C < 1e-12f) continue;
        const float denom = A * C - B * B;
        float s = std::fabs(denom) < 1e-9f ? 0.f : (A * E - B * D) / denom;
        if (!g.infinite) s = std::clamp(s, 0.f, 1.f);
        const Vec3 p = g.a + v * s;
        float t;
        const float dist = rayPointDistance(ray, p, t);
        if (t <= 0.f || dist > pickTolerance(ray, pixelScale, t, tolerancePx)) continue;
        const float score = dist / t;
        if (score < bestScore) {
            bestScore = score;
            best = p;
        }
    }
    return best;
}

int pickGuide(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx) {
    int best = -1;
    float bestScore = std::numeric_limits<float>::max();
    for (size_t i = 0; i < doc.guides().size(); ++i) {
        const Guide& g = doc.guides()[i];
        const Vec3 v = g.b - g.a;
        const Vec3 w0 = ray.o - g.a;
        const float A = Vec3::dotProduct(ray.d, ray.d), B = Vec3::dotProduct(ray.d, v), C = Vec3::dotProduct(v, v);
        const float D = Vec3::dotProduct(ray.d, w0), E = Vec3::dotProduct(v, w0);
        if (C < 1e-12f) continue;
        const float denom = A * C - B * B;
        float s = std::fabs(denom) < 1e-9f ? 0.f : (A * E - B * D) / denom;
        if (!g.infinite) s = std::clamp(s, 0.f, 1.f);
        float t;
        const float dist = rayPointDistance(ray, g.a + v * s, t);
        if (t <= 0.f || dist > pickTolerance(ray, pixelScale, t, tolerancePx)) continue;
        if (dist / t < bestScore) {
            bestScore = dist / t;
            best = int(i);
        }
    }
    return best;
}

int pickGuidePoint(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx) {
    int best = -1;
    float bestScore = std::numeric_limits<float>::max();
    for (size_t i = 0; i < doc.guidePoints().size(); ++i) {
        if (doc.guidePoints()[i].hidden) continue;
        float t;
        const float dist = rayPointDistance(ray, doc.guidePoints()[i].p, t);
        if (t <= 0.f || dist > pickTolerance(ray, pixelScale, t, tolerancePx)) continue;
        if (dist / t < bestScore) {
            bestScore = dist / t;
            best = int(i);
        }
    }
    return best;
}

std::optional<Vec3> pickPointOnEdge(const Document& doc, const Ray& ray, float pixelScale,
                                         float tolerancePx, bool skipSelected) {
    std::optional<Vec3> best;
    float bestScore = std::numeric_limits<float>::max();
    for (const Edge& e : doc.edges()) {
        if (!doc.canSnap(e) || (skipSelected && e.selected)) continue;
        // Closest point on the segment to the (infinite) ray line: solve for the segment
        // parameter, then clamp it to the segment.
        const Vec3 v = e.b - e.a;
        const Vec3 w0 = ray.o - e.a;
        const float A = Vec3::dotProduct(ray.d, ray.d);
        const float B = Vec3::dotProduct(ray.d, v);
        const float C = Vec3::dotProduct(v, v);
        const float D = Vec3::dotProduct(ray.d, w0);
        const float E = Vec3::dotProduct(v, w0);
        if (C < 1e-12f) continue;  // zero-length edge
        const float denom = A * C - B * B;
        const float s = std::fabs(denom) < 1e-9f ? 0.f : (A * E - B * D) / denom;
        const Vec3 p = e.a + v * std::clamp(s, 0.f, 1.f);

        float t;
        const float dist = rayPointDistance(ray, p, t);
        if (t <= 0.f || dist > pickTolerance(ray, pixelScale, t, tolerancePx)) continue;
        const float score = dist / t;
        if (score < bestScore && hiddenFromEye(doc, ray.o, p, false)) continue;
        if (score < bestScore) {
            bestScore = score;
            best = p;
        }
    }
    return best;
}

Pick pickEdgeOrFace(const Document& doc, const Ray& ray, float pixelScale) {
    const EdgeHit e = pickEdge(doc, ray, pixelScale);
    const FaceHit f = pickFace(doc, ray);

    Pick p;
    // An edge hidden behind a face must not win; edges on the face boundary have t ~= f.t.
    if (e.valid() && (!f.valid() || e.t <= f.t * 1.001f + 0.01f)) {
        p.kind = Pick::Kind::Edge;
        p.index = e.index;
    } else if (f.valid()) {
        p.kind = Pick::Kind::Face;
        p.index = f.index;
    }
    return p;
}

int pickDimension(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx) {
    int best = -1;
    float bestScore = std::numeric_limits<float>::max();
    for (size_t i = 0; i < doc.dimensions().size(); ++i) {
        const Dimension& dm = doc.dimensions()[i];
        const Vec3 a = dm.lineA(), v = dm.lineB() - a;
        const float C = Vec3::dotProduct(v, v);
        if (C < 1e-12f) continue;
        // The closest point of the dimension line to the ray.
        const Vec3 w0 = ray.o - a;
        const float A = Vec3::dotProduct(ray.d, ray.d), B = Vec3::dotProduct(ray.d, v);
        const float D = Vec3::dotProduct(ray.d, w0), E = Vec3::dotProduct(v, w0);
        const float denom = A * C - B * B;
        const float s = std::clamp(std::fabs(denom) < 1e-9f ? 0.f : (A * E - B * D) / denom, 0.f, 1.f);
        float t = 0.f;
        const float dist = rayPointDistance(ray, a + v * s, t);
        if (t > 0.f && dist <= pickTolerance(ray, pixelScale, t, tolerancePx) && dist / t < bestScore) {
            bestScore = dist / t;
            best = int(i);
        }
        // The text, drawn centered on the line's middle, is a bigger target.
        const float textDist = rayPointDistance(ray, dm.textPoint(), t);
        if (t > 0.f && textDist <= pickTolerance(ray, pixelScale, t, tolerancePx * 2.5f) && textDist / t < bestScore) {
            bestScore = textDist / t;
            best = int(i);
        }
    }
    return best;
}
