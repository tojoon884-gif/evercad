#include "core/Shapes.h"

#include <algorithm>
#include <cmath>

DrawPlane planeOfFace(const Face& f, const Vec3& point) {
    const Vec3 n = f.normal();
    const DrawPlane base = DrawPlane::fromNormal(point, n);
    const size_t cnt = f.verts.size();
    if (cnt < 3) return base;

    // u: the longest horizontal edge, else the longest edge.
    int bestK = -1;
    bool bestHoriz = false;
    float bestLen = 0.f;
    for (size_t k = 0; k < cnt; ++k) {
        const Vec3 e = f.verts[(k + 1) % cnt] - f.verts[k];
        const float len = e.length();
        if (len < 1e-4f) continue;
        const bool horiz = std::fabs(e.z()) <= 1e-3f * len;
        if (bestK < 0 || (horiz && !bestHoriz) || (horiz == bestHoriz && len > bestLen + 1e-5f)) {
            bestK = int(k);
            bestHoriz = horiz;
            bestLen = len;
        }
    }
    if (bestK < 0) return base;
    Vec3 u = f.verts[(size_t(bestK) + 1) % cnt] - f.verts[size_t(bestK)];
    u = u - n * Vec3::dotProduct(u, n);
    if (u.length() < 1e-6f) return base;
    u = u.normalized();
    const Vec3 v = Vec3::crossProduct(n, u);

    // Only a rectangle-like face has "local axes": nearly all of its outline must run along u or v.
    // (Not every edge: a face that was cut up has extra vertices that sit a hair off the line.)
    float perimeter = 0.f, aligned = 0.f;
    for (size_t k = 0; k < cnt; ++k) {
        Vec3 e = f.verts[(k + 1) % cnt] - f.verts[k];
        const float len = e.length();
        if (len < 1e-6f) continue;
        perimeter += len;
        e = e * (1.f / len);
        if (std::fabs(Vec3::dotProduct(e, u)) > 0.99f || std::fabs(Vec3::dotProduct(e, v)) > 0.99f)
            aligned += len;
    }
    if (perimeter < 1e-6f || aligned < 0.9f * perimeter) return base;
    // Already lined up with the world axes: keep the world grid.
    if (std::fabs(Vec3::dotProduct(u, base.u)) > 0.99999f || std::fabs(Vec3::dotProduct(u, base.v)) > 0.99999f)
        return base;

    DrawPlane p;
    p.n = n;
    p.u = u;
    p.v = v;
    p.origin = f.verts[size_t(bestK)];
    return p;
}

Face makeRectangle(const DrawPlane& plane, const Vec3& corner, float du, float dv) {
    const Vec3 a = plane.u * du;
    const Vec3 b = plane.v * dv;
    Face f;
    f.verts = {corner, corner + a, corner + a + b, corner + b};
    if (du * dv < 0.f) std::reverse(f.verts.begin(), f.verts.end());  // mirrored: restore CCW winding
    return f;
}

Face makeCircle(const DrawPlane& plane, const Vec3& center, float radius, int segments) {
    constexpr float kTwoPi = 6.28318530717958647692f;
    Face f;
    f.verts.reserve(size_t(segments));
    for (int k = 0; k < segments; ++k) {
        const float t = kTwoPi * float(k) / float(segments);
        f.verts.push_back(center + (plane.u * std::cos(t) + plane.v * std::sin(t)) * radius);
    }
    return f;
}

std::vector<Vec3> makeArc(const DrawPlane& plane, const Vec3& p0, const Vec3& p1,
                               float bulge, int segmentsPerCircle, Vec3* centerOut) {
    constexpr float kTwoPi = 6.28318530717958647692f;
    const float chord = (p1 - p0).length();
    if (chord < 1e-3f || std::fabs(bulge) < 1e-3f) return {};

    // Work in a 2D frame centered on the chord midpoint: eu along the chord,
    // ev perpendicular to it inside the plane.
    const Vec3 mid = (p0 + p1) * 0.5f;
    const Vec3 eu = (p1 - p0) * (1.f / chord);
    const Vec3 ev = Vec3::crossProduct(plane.n, eu);

    // Circle through (-c/2, 0), (c/2, 0) and (0, h): center (0, t), radius R.
    const float half = chord * 0.5f;
    const float h = bulge;
    const float radius = (half * half + h * h) / (2.f * std::fabs(h));
    const float t = h - (h > 0.f ? radius : -radius);
    if (centerOut) *centerOut = mid + ev * t;

    auto norm = [&](float a) {  // wrap into [0, 2pi)
        a = std::fmod(a, kTwoPi);
        return a < 0.f ? a + kTwoPi : a;
    };
    const float a0 = std::atan2(-t, -half);
    const float a1 = std::atan2(-t, half);
    const float aB = std::atan2(h - t, 0.f);

    // Sweep from a0 to a1 in the direction that passes through the bulge point.
    const float ccw = norm(a1 - a0);
    const float sweep = (norm(aB - a0) < ccw) ? ccw : ccw - kTwoPi;

    const int n = std::max(2, int(std::ceil(std::fabs(sweep) / kTwoPi * float(segmentsPerCircle))));
    std::vector<Vec3> pts;
    pts.reserve(size_t(n) + 1);
    pts.push_back(p0);
    for (int k = 1; k < n; ++k) {
        const float a = a0 + sweep * float(k) / float(n);
        pts.push_back(mid + eu * (radius * std::cos(a)) + ev * (t + radius * std::sin(a)));
    }
    pts.push_back(p1);
    return pts;
}
