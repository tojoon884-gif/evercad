#pragma once

#include "core/Document.h"

#include <vector>

// Higher-level modelling operations. They only use Document's public interface, so adding one
// (chamfer, mirror, array...) means a function here plus a tool in tools/; Document stays small.
// Like every mutation, callers record() history first.

// Offset. Creates a copy of face `index`'s outline `dist` away from it, measured in the face's
// plane: positive = outward (the face grows), negative = inward (it shrinks). Corners are
// mitered (the offset lines are intersected).
//  * inward:  the original face becomes the smaller inner face; the band between the two
//             outlines is filled with one trapezoid face per edge.
//  * outward: the original face stays; a band of trapezoids surrounds it.
// Faces have no holes in this program, which is why the band is made of several faces. No line is drawn where they
// meet at the corners, so the band is one surface (softSurfaceFaces) that selects and Push/Pulls as a whole.
// Returns false (and changes nothing) if the offset collapses the face or `index` is invalid.
bool offsetFace(Document& doc, int index, float dist);

// Offset of connected lines. An edge chain is the line the clicked edge belongs to: edges in one plane that meet end to
// end, followed in both directions until the end of the line, a junction (three or more edges meeting) or the
// start again (a closed loop). The plane comes from the clicked edge and a neighbour that is not in line with it;
// for one straight line (no plane given by the lines) it is the ground plane, or, for a vertical line or a
// view from the side, the plane facing `viewDir`.
struct EdgeChain {
    std::vector<Vec3> pts;  // in order along the chain (a closed chain does not repeat the first point)
    std::vector<int> edges;      // edges[i] is the document edge of the segment pts[i] -> pts[i + 1]
    bool closed = false;
    Vec3 normal;            // normal of the plane the chain lies in
    int clicked = 0;             // segment that the chain was started from
};
bool findEdgeChain(const Document& doc, int edgeIndex, const Vec3& viewDir, EdgeChain& out);

// The chain moved `dist` sideways in its plane (positive = to the left of the travel direction, normal x direction),
// corners mitered. False if the result would collapse or fold over (a sharp turn, or an inward offset that is too big).
bool offsetChainPoints(const EdgeChain& chain, float dist, std::vector<Vec3>& out);

// Adds the offset copy of the chain as edges (arc segments keep their center, edges their color and group).
// Returns the number of edges added; 0 (and nothing changed) if the offset is not possible.
int addOffsetChain(Document& doc, const EdgeChain& chain, float dist);

// Scale about `pivot`. factor (x, y, z) are the factors along the world axes; a negative factor
// mirrors. Scales the selected edges, faces and their snap centers.
void scaleSelected(Document& doc, const Vec3& pivot, const Vec3& factor);

// The selected edges, ordered into one polyline (every selected edge must be part of a single
// chain with no branches). `exclude` lists the corners of a face whose own boundary edges must
// be ignored. The chain starts at the end closest to `near` (for a closed loop: at the vertex
// closest to `near`, and the first point is repeated at the end). Empty if there is no valid path.
std::vector<Vec3> selectedPath(const Document& doc, const Vec3& near,
                                    const std::vector<Vec3>& exclude = {});

// Follow Me. Sweeps face `index` (the profile) along `path`: every corner of the profile travels
// along the path, with mitered joints, like pulling a molding along a wall. The profile's plane
// must cross the first path segment (not contain it). The original face becomes the start cap.
// Returns false (and changes nothing) if the path or profile is unusable.
bool followMe(Document& doc, int index, const std::vector<Vec3>& path);

// Automatic faces. Call right after adding the edge (a, b). First, if a or b lies in the middle of
// another edge, that edge is cut there (so the new line connects to it); the same happens where the
// new line crosses another line in the middle of both. Then, if the new edge closes a loop of edges
// that lies in one plane and is convex, a face is made from the loop. If the new edge cuts an
// existing face in two (both its end points are corners of that face), the old face is replaced
// by the two halves. Loops lying inside a face without splitting it, and non-convex or
// non-planar loops, are ignored (faces here are convex and have no holes). Returns how many
// faces were added.
int autoFacesForEdge(Document& doc, const Vec3& a, const Vec3& b);

// A convex face `inner` drawn inside a bigger coplanar convex face (a rectangle on a wall): the
// bigger face is replaced by convex pieces that surround `inner` exactly (faces here have no holes),
// and `inner` is added as a face of its own. The cut lines are not drawn as edges, so the surface
// still looks like one. Returns false (and changes nothing) if `inner` is not inside a face.
bool embedFace(Document& doc, Face inner);

// Push/Pull for a face bordered all round (drawn inside other faces, or part of a solid): the face is used up, so
// pushing into a wall digs a pocket, pushing to the far side opens a hole, and pulling out grows a block (see
// core/PushPull.h, which does the work). Returns false (and changes nothing) for any other face.
bool pushPullEmbedded(Document& doc, int index, float dist);
