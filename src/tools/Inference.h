#pragma once

#include "core/Document.h"
#include "core/Picking.h"
#include "core/Shapes.h"
#include "core/Units.h"
#include "tools/Tool.h"

// Snap steps come from the current unit (core/Units.h): gridStep() for points on a drawing
// plane, linearStep() for distances along an axis.

// A length in meters as text in the current unit ("3.28 ft"). Use this for every length shown
// to the user so the File > Settings unit applies everywhere.
inline Str lengthText(float meters) { return Str(formatLength(meters)); }

// Typed text -> meters ("2.5", "30cm", "5' 3\""). False if it is not a length.
inline bool parseTypedLength(const Str& text, float& meters) {
    double m = 0;
    if (!parseLength(text.toStdString(), m)) return false;
    meters = float(m);
    return true;
}

// True when the surface under the cursor is an imported picture (File > Import Image). Tracing a plan needs the
// exact point under the cursor: the plan's lines are wherever the scaled picture puts them, not on the grid, so the
// tools skip the grid and length rounding there. Locked pictures count (a traced plan is usually locked).
bool overPicture(const Document& doc, const Ray& ray);
// The drawing tools' hover hint when the face under the cursor belongs to a closed group (one not opened for
// editing): lines drawn there stay loose, outside the group, so Push/Pull cannot cut into it. Empty otherwise,
// which sends the status bar back to the tool's own hint (the snap under the mouse is shown there by itself).
Str closedGroupHint(const Document& doc, const Ray& ray);
// snapValue(v, step), or v itself over a picture.
inline float snapUnlessPicture(float v, float step, bool picture) { return picture ? v : snapValue(v, step); }

// SketchUp's edge inferences for a line starting at `start`: for every edge through the start point, the direction
// square to it across each surface it borders (perpendicular = true), and the edge's own direction. A loose edge
// with no surface gets the horizontal direction square to it. Directions along a world axis are left out (the axis
// inference has them already); opposite and repeated directions are kept once.
struct EdgeInference {
    Vec3 dir;            // unit
    bool perpendicular;  // false: parallel to the edge
};
std::vector<EdgeInference> edgeInferences(const Document& doc, const Vec3& start);
// Edges (that can be snapped to) passing through p, ends included.
std::vector<int> edgesThrough(const Document& doc, const Vec3& p);

struct SnapResult {
    Vec3 point;
    bool valid = false;
    SnapKind kind = SnapKind::None;  // Grid, or a real feature (tools show a colored marker)
    Vec3 faceNormal;            // OnFace: the normal of the face under the cursor
    int faceIndex = -1;              // OnFace: which face
};

// Marker color for a snap feature: green end point, cyan midpoint, orange center.
inline Vec4 snapColor(SnapKind k) {
    switch (k) {
    case SnapKind::Midpoint: return colors::kSnapMid;
    case SnapKind::Center: return colors::kSnapCenter;
    case SnapKind::Intersection: return Vec4(1.f, 0.75f, 0.05f, 1.f);  // yellow
    case SnapKind::OnEdge: return Vec4(0.85f, 0.25f, 0.85f, 1.f);  // magenta
    case SnapKind::OnFace: return Vec4(0.55f, 0.55f, 0.6f, 1.f);  // grey
    case SnapKind::OnGuide:
    case SnapKind::GuidePoint: return Vec4(0.2f, 0.65f, 0.95f, 1.f);  // guide blue
    default: return colors::kSnap;
    }
}

inline const char* snapName(SnapKind k) {
    switch (k) {
    case SnapKind::Endpoint: return "Endpoint";
    case SnapKind::Midpoint: return "Midpoint";
    case SnapKind::Center: return "Center";
    case SnapKind::Intersection: return "Intersection";
    case SnapKind::OnEdge: return "On edge";
    case SnapKind::OnFace: return "On face";
    case SnapKind::OnGuide: return "On guide";
    case SnapKind::GuidePoint: return "Guide point";
    default: return "";
    }
}

// Where the cursor "means" on `plane`: a snap feature (end point, midpoint or
// center) if one is close on screen, otherwise the point under the cursor
// snapped to the grid. With skipSelected, features of selected geometry are ignored.
// With vertexMustBeOnPlane, only vertices lying on the plane are candidates
// (so a rectangle's second corner can't leave the plane).
//
// This is the single home of snapping. Midpoints, edge snaps and axis
// inference belong here too, so every drawing tool gets them for free.
SnapResult snapToPlane(const Document& doc, const PointerEvent& ev, const DrawPlane& plane,
                       bool vertexMustBeOnPlane, bool skipSelected = false);

// The drawing plane for the first click of a Rectangle / Circle / Arc.
//  lockAxis 0/1/2: the plane is perpendicular to the X / Y / Z axis (the user pressed X/Y/Z or an arrow key).
//  lockAxis -1:    automatic. Clicking on a face draws on that face's plane, otherwise on the ground
//                  (or at the height of the snapped point).
// `point` is where the drawing starts (already snapped); `plane` goes through it.
struct StartPlane {
    DrawPlane plane;
    Vec3 point;
    SnapKind kind = SnapKind::None;
    bool valid = false;
    int face = -1;      // surface mode: the face whose plane was chosen (to highlight it)
    int faceCount = 0;  // surface mode: how many surfaces the point belongs to (Shift cycles through them)
};
//  onSurface:      Shift taps so far. 0 = off. 1, 2, ...: draw on a surface that the snapped point (an end
//                  point, or a point on an edge) belongs to, e.g. to start a door at the bottom edge of a
//                  wall. Vertical surfaces come first; each further tap picks the next surface there.
StartPlane chooseStartPlane(const Document& doc, const PointerEvent& ev, int lockAxis, int onSurface = 0);

// While a shape is being drawn: if the cursor is over a surface that the start point lies on (inside it or on
// its border, e.g. the other face at the edge the shape started on) and that surface is not the current
// drawing plane, switch `plane` to that surface (with its axes). Returns true if it changed; *face then
// holds the surface. Surfaces that do not contain the start point are ignored, so the plane never jumps
// somewhere the start point is not.
bool retargetPlaneToCursorFace(const Document& doc, const PointerEvent& ev, const Vec3& start, DrawPlane& plane,
                               int* face = nullptr);

// X / Y / Z keys and the arrow keys (Right = red X, Left = green Y, Up = blue Z) -> axis 0/1/2, else -1.
// While a shape is being drawn: the cursor snaps to a point (a corner, a midpoint, a point on an edge) that is NOT
// on the current drawing plane, but a surface that the start point lies on has that point in its plane too (the
// opposite corner of an opening, seen across an inner wall the cursor passed over): switch `plane` to that
// surface. Returns true if it changed; *face then holds the surface.
bool retargetPlaneToSnapPoint(const Document& doc, const PointerEvent& ev, const Vec3& start, DrawPlane& plane,
                              int* face = nullptr);

int axisFromKey(int qtKey);
const char* axisName(int axis);  // "X (red)", ...
