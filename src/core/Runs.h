#pragma once

// Pipe and duct runs (the Pipe and Duct tools): a round or rectangular cross-section swept along a path of points,
// with a rounded elbow at every bend, closed at both ends. The result is ordinary geometry (convex faces and edges),
// so it can be moved, painted, measured and saved like anything else.

#include "core/Color.h"
#include "core/Document.h"

#include <vector>

struct RunProfile {
    bool round = true;
    bool oval = false;      // with round = false: a flat oval (two flat sides joined by half circles), not a rectangle
    float width = 0.025f;   // round: the outside diameter; rectangular/oval: the side across (horizontal on a level run)
    float height = 0.025f;  // rectangular/oval only: the side that stays vertical on a level run
    int sides = 16;         // round: segments of the circle; oval: segments of its two half circles together
    // Centreline radius of the elbows as a multiple of the size in the bend's plane (round: the diameter).
    float bendRadius = 1.0f;
};

// The path with every bend replaced by an arc (the elbow's centreline), as the run is built. Bends sharper than
// about 1 degree get an arc; its radius shrinks when the segments around it are too short to hold it, and where it
// would get tighter than the section itself the corner is a sharp mitered joint instead.
std::vector<Vec3> roundedRunPath(const std::vector<Vec3>& path, const RunProfile& profile);

// Adds the run along `path` (at least 2 distinct points) to `out` as loose geometry in color `c`. The two end
// faces carry the path's end points as their centres, so the next run snaps onto the end of this one. Round runs
// get lines only around their ends (the side has no seams, like SketchUp's soft edges); rectangular runs also get
// their four corner lines. Returns false (adding nothing) for a path that is too short, has a U-turn, or has a
// segment too short for the joints at its two ends (its side would turn inside out).
bool buildRun(Document& out, const std::vector<Vec3>& path, const RunProfile& profile, const Color& c);

// The outline of the cross-section at `at`, square to direction `dir`, oriented as buildRun orients the start of a
// run going that way (tools draw it as a preview of the size).
std::vector<Vec3> runSection(const Vec3& at, const Vec3& dir, const RunProfile& profile);
