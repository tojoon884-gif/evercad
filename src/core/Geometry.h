#pragma once

#include "core/Vec3.h"
#include <algorithm>
#include <cmath>

// Small, dependency-free geometry helpers shared by every layer.
// Z is "up"; the ground plane is z = 0 (same convention as SketchUp).

struct Ray {
    Vec3 o;  // origin
    Vec3 d;  // unit direction
    // Parallel (orthographic) projection: world units covered by one pixel, the same at every
    // depth. 0 = perspective, where the size of a pixel grows with the distance along the ray.
    float orthoPixel = 0.f;
};

// World-space size of a pick tolerance of `tolPx` pixels at ray parameter `t`.
// `pixelScale` is world units per pixel at distance 1 (perspective only).
inline float pickTolerance(const Ray& r, float pixelScale, float t, float tolPx) {
    return (r.orthoPixel > 0.f ? r.orthoPixel : pixelScale * t) * tolPx;
}

// Rotates `p` about the line through `pivot` along the unit vector `axis` by
// `radians`, counter-clockwise seen from the tip of the axis (Rodrigues' formula).
inline Vec3 rotatePoint(const Vec3& p, const Vec3& pivot, const Vec3& axis, float radians) {
    const Vec3 v = p - pivot;
    const float c = std::cos(radians), s = std::sin(radians);
    return pivot + v * c + Vec3::crossProduct(axis, v) * s + axis * (Vec3::dotProduct(axis, v) * (1.f - c));
}

inline float snapValue(float v, float step) { return std::round(v / step) * step; }

inline bool nearlyEqual(const Vec3& a, const Vec3& b, float eps = 1e-4f) {
    return (a - b).lengthSquared() < eps * eps;
}

// Ray vs. infinite plane. Only hits in front of the ray origin count.
inline bool rayPlane(const Ray& r, const Vec3& planePoint, const Vec3& planeNormal, float& tOut) {
    const float denom = Vec3::dotProduct(planeNormal, r.d);
    if (std::fabs(denom) < 1e-6f) return false;
    const float t = Vec3::dotProduct(planePoint - r.o, planeNormal) / denom;
    if (t < 0.f) return false;
    tOut = t;
    return true;
}

// Parameter t of the point on the line (p + t*dir) closest to the ray.
// Lets drags (push/pull, axis-locked lines) follow the mouse along an axis.
inline float closestParamOnLine(const Ray& r, const Vec3& p, const Vec3& dir) {
    const Vec3 w0 = r.o - p;
    const float a = Vec3::dotProduct(r.d, r.d);
    const float b = Vec3::dotProduct(r.d, dir);
    const float c = Vec3::dotProduct(dir, dir);
    const float d = Vec3::dotProduct(r.d, w0);
    const float e = Vec3::dotProduct(dir, w0);
    const float denom = a * c - b * b;
    if (std::fabs(denom) < 1e-6f) return 0.f;
    return (a * e - b * d) / denom;
}

// Distance from a ray to a point; tOut is the ray parameter of the closest point.
inline float rayPointDistance(const Ray& r, const Vec3& p, float& tOut) {
    const float t = std::max(0.f, Vec3::dotProduct(p - r.o, r.d));
    tOut = t;
    return (r.o + r.d * t - p).length();
}

// Distance from a ray to a segment; tOut is the ray parameter of the closest point.
// (Closest points between a ray and a segment, after Ericson, Real-Time Collision Detection.)
inline float raySegmentDistance(const Ray& r, const Vec3& a, const Vec3& b, float& tOut) {
    const Vec3 d2 = b - a;
    const Vec3 rr = r.o - a;
    const float e = Vec3::dotProduct(d2, d2);
    const float c = Vec3::dotProduct(r.d, rr);
    if (e < 1e-12f) return rayPointDistance(r, a, tOut);

    const float f = Vec3::dotProduct(d2, rr);
    const float bb = Vec3::dotProduct(r.d, d2);
    const float denom = e - bb * bb;  // r.d is unit length

    float s = (denom > 1e-8f) ? (bb * f - c * e) / denom : 0.f;
    float u = (bb * s + f) / e;
    if (u < 0.f) {
        u = 0.f;
        s = -c;
    } else if (u > 1.f) {
        u = 1.f;
        s = bb - c;
    }
    s = std::max(s, 0.f);
    tOut = s;
    return ((r.o + r.d * s) - (a + d2 * u)).length();
}
