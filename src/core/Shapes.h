#pragma once

#include "core/Document.h"

// A 2D drawing plane embedded in 3D. Tools draw in plane coordinates (u, v);
// today only horizontal planes are created, but nothing here assumes that, so
// drawing on an existing face later just means building a plane from its normal.
struct DrawPlane {
    Vec3 origin{0, 0, 0};
    Vec3 u{1, 0, 0};
    Vec3 v{0, 1, 0};
    Vec3 n{0, 0, 1};

    static DrawPlane horizontal(float z) {
        DrawPlane p;
        p.origin = Vec3(0, 0, z);
        return p;
    }

    // Plane through `point` facing `normal`. The origin is the foot of the perpendicular from the
    // world origin, so grid snapping stays aligned with the world grid on axis-aligned planes.
    // A (nearly) vertical normal gives the usual X/Y plane; otherwise u runs horizontally along
    // the plane (a wall's u is horizontal, its v points up).
    static DrawPlane fromNormal(const Vec3& point, Vec3 normal) {
        normal = normal.normalized();
        DrawPlane p;
        p.n = normal;
        p.origin = normal * Vec3::dotProduct(normal, point);
        if (std::fabs(normal.z()) > 0.9999f) {
            p.u = Vec3(1, 0, 0);
            p.v = Vec3(0, 1, 0);
            p.n = Vec3(0, 0, normal.z() > 0.f ? 1.f : -1.f);
            if (normal.z() < 0.f) p.v = Vec3(0, -1, 0);  // keep u x v == n
        } else {
            p.u = Vec3::crossProduct(Vec3(0, 0, 1), normal).normalized();
            p.v = Vec3::crossProduct(normal, p.u);
        }
        return p;
    }
    bool isHorizontal() const { return std::fabs(n.z()) > 0.9999f; }

    float uCoord(const Vec3& p) const { return Vec3::dotProduct(p - origin, u); }
    float vCoord(const Vec3& p) const { return Vec3::dotProduct(p - origin, v); }
    Vec3 at(float a, float b) const { return origin + u * a + v * b; }
};

// The drawing plane that belongs to a surface: its normal, and u / v along the surface's own edges.
// A rectangular face (the side or top of a box, however it is turned in space) gets u along its longest
// horizontal edge (else its longest edge), v = n x u, and the grid starts at that edge's first corner, so
// a rectangle drawn on it lines up with the box. Any other face, and faces already lined up with the world
// axes, get DrawPlane::fromNormal(point, n) (world-aligned grid). `point` is on the face.
DrawPlane planeOfFace(const Face& face, const Vec3& point);

// Rectangle from `corner` extending du along plane.u and dv along plane.v
// (either may be negative). The face normal always ends up along plane.n.
Face makeRectangle(const DrawPlane& plane, const Vec3& corner, float du, float dv);

// Regular polygon approximating a circle, counter-clockwise about plane.n.
Face makeCircle(const DrawPlane& plane, const Vec3& center, float radius, int segments = 48);

// Circular arc from p0 to p1 on `plane`, bulging `bulge` units away from the
// chord (sign picks the side: positive = to the left of p0 -> p1 when seen from
// plane.n). The arc passes through the chord midpoint + bulge * perpendicular,
// so |bulge| > half the chord gives more than a half circle.
// Returns the polyline p0 ... p1 (endpoints exact), or empty if the chord or
// bulge is degenerate. `segmentsPerCircle` sets smoothness like makeCircle.
// If `centerOut` is given it receives the arc's center point.
std::vector<Vec3> makeArc(const DrawPlane& plane, const Vec3& p0, const Vec3& p1,
                               float bulge, int segmentsPerCircle = 48, Vec3* centerOut = nullptr);
