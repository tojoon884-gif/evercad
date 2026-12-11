#pragma once

#include <array>
#include <vector>

// Cuts a planar polygon, possibly concave and with holes, into convex pieces (faces here are convex and have no
// holes). Used when importing faces from other programs.
//
// `loops[0]` is the outer boundary, the rest are holes, all in the same plane, in any orientation. Points are in
// double precision. Each piece is returned counter-clockwise about `normal` (pass the face's front normal; a zero
// vector means: take it from the outer loop). Holes are joined to the outline by bridge cuts, the result is ear-cut
// into triangles, and neighbouring triangles are merged back while the union stays convex (Hertel-Mehlhorn), so a
// convex face without holes comes back unchanged.
using Point3d = std::array<double, 3>;
std::vector<std::vector<Point3d>> splitIntoConvex(const std::vector<std::vector<Point3d>>& loops, Point3d normal = {0, 0, 0});
