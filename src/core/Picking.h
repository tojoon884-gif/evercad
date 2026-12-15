#pragma once

#include "core/Document.h"

#include <functional>
#include <optional>

// Ray queries against a Document. `pixelScale` is world units per pixel at
// distance 1 from the camera (see Camera::pixelScale); tolerances are given in
// pixels so picking feels the same at any zoom level.

struct FaceHit {
    int index = -1;
    float t = 0.f;
    bool valid() const { return index >= 0; }
};

struct EdgeHit {
    int index = -1;
    float t = 0.f;
    bool valid() const { return index >= 0; }
};

struct Pick {
    enum class Kind { None, Edge, Face } kind = Kind::None;
    int index = -1;
};

bool rayFace(const Face& f, const Ray& r, float& tOut);

FaceHit pickFace(const Document& doc, const Ray& ray);
// True if a face stands between the eye and p (faces p lies on do not count; with skipSelected, selected faces don't).
bool hiddenFromEye(const Document& doc, const Vec3& eye, const Vec3& p, bool skipSelected = false);

// Every face under the ray at (almost) the nearest depth, smallest area first. Faces drawn on top of
// a bigger coplanar face (a rectangle on a box top) are all hit at the same depth, so this is the list
// of things a click could mean.
std::vector<FaceHit> pickFacesNear(const Document& doc, const Ray& ray);
float faceArea(const Face& f);
// For each face: how many bigger coplanar faces it lies inside. The renderer pushes the bigger faces back
// a little, so a face drawn on another one is not z-fighting with it.
std::vector<int> faceStackLevels(const Document& doc);
EdgeHit pickEdge(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx = 8.f);

// Nearest existing vertex (edge endpoint or face corner) near the ray.
// `accept` optionally filters candidates (e.g. "must lie on this plane").
std::optional<Vec3> pickVertex(const Document& doc, const Ray& ray, float pixelScale,
                                    float tolerancePx = 10.f,
                                    const std::function<bool(const Vec3&)>& accept = {});

// What a snap landed on. Grid is the fallback; the others are real features.
// OnEdge is any point along an edge, OnFace any point on a face (both lower priority than the
// end point / midpoint / center features).
enum class SnapKind { None, Grid, Endpoint, Midpoint, Center, Intersection, OnEdge, OnFace, OnGuide, GuidePoint };
inline bool isFeature(SnapKind k) {
    return k == SnapKind::Endpoint || k == SnapKind::Midpoint || k == SnapKind::Center || k == SnapKind::Intersection ||
           k == SnapKind::OnGuide || k == SnapKind::GuidePoint || k == SnapKind::OnEdge || k == SnapKind::OnFace;
}

struct SnapPoint {
    Vec3 p;
    SnapKind kind = SnapKind::None;
};

// Nearest snap feature near the ray: edge / face-corner end points, edge midpoints,
// and the centers of circles, rectangles and arcs. Midpoints must be about 1.5x
// closer than an end point or center to win, so corners stay easy to hit.
// `accept` filters candidates; `skipSelected` ignores features of selected
// edges and faces (the Move tool uses it so a selection cannot snap to itself).
std::optional<SnapPoint> pickSnapPoint(const Document& doc, const Ray& ray, float pixelScale,
                                       float tolerancePx = 10.f,
                                       const std::function<bool(const Vec3&)>& accept = {},
                                       bool skipSelected = false);

// The point on the nearest edge that lies under the cursor (within tolerancePx), so a tool
// can show the cursor sliding along a line. Near an edge's end it returns the end point.
// `skipSelected` ignores selected edges (a moving selection cannot snap to itself).
std::optional<Vec3> pickPointOnEdge(const Document& doc, const Ray& ray, float pixelScale,
                                         float tolerancePx = 10.f, bool skipSelected = false);

// The point on the nearest guide line under the cursor (infinite guides extend past their points).
std::optional<Vec3> pickPointOnGuide(const Document& doc, const Ray& ray, float pixelScale,
                                          float tolerancePx = 8.f);

// Index of the guide line under the cursor, or -1.
int pickGuide(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx = 8.f);

// Index of the guide point under the cursor, or -1.
int pickGuidePoint(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx = 10.f);

// Index of the dimension under the cursor (near its dimension line or its text), or -1.
int pickDimension(const Document& doc, const Ray& ray, float pixelScale, float tolerancePx = 8.f);

// Edge if one is under the cursor and not hidden behind a face, otherwise face.
Pick pickEdgeOrFace(const Document& doc, const Ray& ray, float pixelScale);
