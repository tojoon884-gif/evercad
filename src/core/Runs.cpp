#include "core/Runs.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kMinBend = 1.f * kPi / 180.f;  // straighter than this is no bend
constexpr float kArcStep = 15.f * kPi / 180.f;  // one elbow segment per 15 degrees of bend

const Vec3 kUp(0, 0, 1);

Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3::crossProduct(a, b); }
float dot(const Vec3& a, const Vec3& b) { return Vec3::dotProduct(a, b); }

// Rotates v about unit axis k by angle a (Rodrigues).
Vec3 rotate(const Vec3& v, const Vec3& k, float a) {
    const float c = std::cos(a), s = std::sin(a);
    return v * c + cross(k, v) * s + k * (dot(k, v) * (1.f - c));
}

// The smallest rotation taking unit vector `from` to unit vector `to`, applied to v.
Vec3 transport(const Vec3& v, const Vec3& from, const Vec3& to) {
    const Vec3 axis = cross(from, to);
    const float s = axis.length();
    if (s < 1e-7f) return v;  // same direction (a U-turn is refused before we get here)
    return rotate(v, axis * (1.f / s), std::atan2(s, dot(from, to)));
}

std::vector<Vec3> withoutRepeats(const std::vector<Vec3>& path) {
    std::vector<Vec3> out;
    for (const Vec3& p : path)
        if (out.empty() || (p - out.back()).length() > 1e-4f) out.push_back(p);
    return out;
}

// The section's "up" axis (the rectangle's height) at the start: vertical on a level run. A run that starts
// vertically takes the up its first level segment will have, carried back over the bends; all-vertical: +y.
Vec3 startUp(const std::vector<Vec3>& path) {
    const Vec3 d0 = (path[1] - path[0]).normalized();
    if (std::fabs(d0.z()) < 0.99f) return (kUp - d0 * dot(kUp, d0)).normalized();
    for (size_t i = 1; i + 1 < path.size(); ++i) {
        const Vec3 d = (path[i + 1] - path[i]).normalized();
        if (std::fabs(d.z()) < 0.99f) {
            Vec3 up = (kUp - d * dot(kUp, d)).normalized();
            for (size_t j = i; j > 0; --j) {  // carry it back to the start, bend by bend
                const Vec3 a = (path[j] - path[j - 1]).normalized();
                const Vec3 b = (path[j + 1] - path[j]).normalized();
                up = transport(up, b, a);
            }
            return (up - d0 * dot(up, d0)).normalized();
        }
    }
    return Vec3(0, 1, 0);
}

// Section corners relative to the centreline, in the frame (u = across, v = up), counter-clockwise about u x v.
std::vector<Vec3> sectionOffsets(const Vec3& u, const Vec3& v, const RunProfile& p) {
    std::vector<Vec3> out;
    if (p.round) {
        const int n = std::max(6, p.sides);
        const float r = p.width * 0.5f;
        for (int i = 0; i < n; ++i) {
            const float a = 2.f * kPi * float(i) / float(n);
            out.push_back(u * (r * std::cos(a)) + v * (r * std::sin(a)));
        }
    } else if (p.oval && std::fabs(p.width - p.height) > 1e-5f) {
        // Flat oval: the long side is flat, each short end a half circle of the short size. Wide (the usual
        // "16 x 8 oval"): the half circles are at the sides, the flats at top and bottom; tall: the other way.
        const bool wide = p.width > p.height;
        const float r = 0.5f * std::min(p.width, p.height);
        const float c = 0.5f * std::max(p.width, p.height) - r;
        const Vec3 axis = wide ? u : v;
        const float a0 = wide ? -0.5f * kPi : 0.f;
        const int k = std::max(3, p.sides / 2);  // segments per half circle
        for (int cap = 0; cap < 2; ++cap) {
            const Vec3 centre = axis * (cap == 0 ? c : -c);
            for (int i = 0; i <= k; ++i) {
                const float a = a0 + kPi * float(cap) + kPi * float(i) / float(k);
                out.push_back(centre + u * (r * std::cos(a)) + v * (r * std::sin(a)));
            }
        }
    } else if (p.oval) {  // an oval as wide as it is tall is a circle
        RunProfile q = p;
        q.round = true;
        q.oval = false;
        q.sides = std::max(6, p.sides);
        return sectionOffsets(u, v, q);
    } else {
        const float w = p.width * 0.5f, h = p.height * 0.5f;
        out = {u * w - v * h, u * w + v * h, u * -w + v * h, u * -w - v * h};
    }
    return out;
}

// Half the section's extent along direction `inPlane` (perpendicular to the run): how far it reaches into a bend.
float halfExtent(const RunProfile& p, const Vec3& u, const Vec3& v, const Vec3& inPlane) {
    if (p.round) return p.width * 0.5f;
    return 0.5f * (std::fabs(dot(inPlane, u)) * p.width + std::fabs(dot(inPlane, v)) * p.height);
}

}  // namespace

std::vector<Vec3> roundedRunPath(const std::vector<Vec3>& rawPath, const RunProfile& profile) {
    const std::vector<Vec3> path = withoutRepeats(rawPath);
    if (path.size() < 3) return path;
    std::vector<Vec3> out{path[0]};
    Vec3 up = startUp(path);
    for (size_t i = 1; i + 1 < path.size(); ++i) {
        const Vec3 a = (path[i] - path[i - 1]).normalized();
        const Vec3 b = (path[i + 1] - path[i]).normalized();
        const Vec3 across = cross(up, a);
        const float bend = std::acos(std::clamp(dot(a, b), -1.f, 1.f));
        if (bend < kMinBend || bend > kPi - kMinBend) {  // straight on (or a U-turn, refused by buildRun)
            out.push_back(path[i]);
            up = transport(up, a, b);
            continue;
        }
        // The size in the bend's plane decides the radius; the tangent length must fit on both segments (a segment
        // between two bends gives each half of itself).
        const Vec3 inPlane = (b - a * dot(a, b)).normalized();
        float radius = profile.bendRadius * 2.f * halfExtent(profile, across, up, inPlane);
        float tangent = radius * std::tan(bend * 0.5f);
        const float lenIn = (path[i] - path[i - 1]).length() * (i == 1 ? 0.999f : 0.5f);
        const float lenOut = (path[i + 1] - path[i]).length() * (i + 2 == path.size() ? 0.999f : 0.5f);
        const float room = std::min(lenIn, lenOut);
        if (tangent > room) {
            tangent = room;
            radius = tangent / std::tan(bend * 0.5f);
        }
        if (radius < halfExtent(profile, across, up, inPlane) * 1.02f) {  // tighter than the pipe: a sharp miter
            out.push_back(path[i]);
            up = transport(up, a, b);
            continue;
        }
        const Vec3 start = path[i] - a * tangent;
        const Vec3 axis = cross(a, b).normalized();
        const Vec3 centre = start + cross(axis, a) * radius;
        const int steps = std::max(2, int(std::ceil(bend / kArcStep)));
        if ((start - out.back()).length() > 1e-4f) out.push_back(start);
        for (int s = 1; s <= steps; ++s) out.push_back(centre + rotate(start - centre, axis, bend * float(s) / float(steps)));
        up = transport(up, a, b);
    }
    if ((path.back() - out.back()).length() > 1e-4f) out.push_back(path.back());
    return out;
}

std::vector<Vec3> runSection(const Vec3& at, const Vec3& dir, const RunProfile& profile) {
    const Vec3 d = dir.normalized();
    const Vec3 up = startUp({at, at + d});
    std::vector<Vec3> out;
    for (const Vec3& o : sectionOffsets(cross(up, d), up, profile)) out.push_back(at + o);
    return out;
}

bool buildRun(Document& out, const std::vector<Vec3>& rawPath, const RunProfile& profile, const Color& c) {
    const std::vector<Vec3> raw = withoutRepeats(rawPath);
    if (raw.size() < 2 || profile.width <= 1e-5f || (!profile.round && profile.height <= 1e-5f)) return false;
    for (size_t i = 1; i + 1 < raw.size(); ++i)  // a U-turn has no elbow and no miter
        if (dot((raw[i] - raw[i - 1]).normalized(), (raw[i + 1] - raw[i]).normalized()) < -0.999f) return false;
    const std::vector<Vec3> path = roundedRunPath(raw, profile);
    const size_t n = path.size();

    // One ring of section corners per path point. Inside the run the ring lies in the plane halfway between the two
    // segments (the miter plane), so the side faces of neighbouring segments meet exactly.
    Vec3 up = startUp(path);
    std::vector<std::vector<Vec3>> rings(n);
    for (size_t k = 0; k < n; ++k) {
        const Vec3 din = (path[std::max<size_t>(k, 1)] - path[std::max<size_t>(k, 1) - 1]).normalized();
        const std::vector<Vec3> offs = sectionOffsets(cross(up, din), up, profile);
        if (k == 0 || k + 1 == n) {
            for (const Vec3& o : offs) rings[k].push_back(path[k] + o);
            continue;
        }
        const Vec3 dout = (path[k + 1] - path[k]).normalized();
        const Vec3 miter = (din + dout).normalized();
        const float dm = dot(din, miter);
        for (const Vec3& o : offs) rings[k].push_back(path[k] + o + din * (-dot(o, miter) / dm));
        up = transport(up, din, dout);
    }

    // A segment shorter than its two joints need would turn its side inside out: refuse the run instead.
    const size_t m = rings[0].size();
    for (size_t k = 0; k + 1 < n; ++k) {
        const Vec3 d = (path[k + 1] - path[k]).normalized();
        for (size_t j = 0; j < m; ++j)
            if (dot(rings[k + 1][j] - rings[k][j], d) < 1e-5f) return false;
    }
    auto face = [&](std::vector<Vec3> verts, const OptPoint& centre = OptPoint()) {
        Face f;
        f.verts = std::move(verts);
        f.color = c;
        f.center = centre;
        out.addFace(std::move(f), /*withBoundaryEdges=*/false);
    };
    OptPoint startCentre{path.front(), true}, endCentre{path.back(), true};
    face(std::vector<Vec3>(rings[0].rbegin(), rings[0].rend()), startCentre);  // faces back along the run
    face(rings[n - 1], endCentre);
    for (size_t k = 0; k + 1 < n; ++k)
        for (size_t j = 0; j < m; ++j) {
            const size_t j2 = (j + 1) % m;
            face({rings[k][j], rings[k][j2], rings[k + 1][j2], rings[k + 1][j]});
        }
    for (const size_t k : {size_t(0), n - 1})  // outlines of the two ends
        for (size_t j = 0; j < m; ++j) out.addEdge(rings[k][j], rings[k][(j + 1) % m]);
    if (!profile.round && !profile.oval)  // a duct's four corner lines
        for (size_t k = 0; k + 1 < n; ++k)
            for (size_t j = 0; j < m; ++j) out.addEdge(rings[k][j], rings[k + 1][j]);
    if (profile.oval && m % 2 == 0 && m >= 8)  // an oval's four lines where the flat sides meet the half circles
        for (size_t k = 0; k + 1 < n; ++k)
            for (const size_t j : {size_t(0), m / 2 - 1, m / 2, m - 1}) out.addEdge(rings[k][j], rings[k + 1][j]);
    return true;
}
