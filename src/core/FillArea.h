#pragma once

#include "core/Document.h"
#include "core/Geometry.h"

#include <vector>

// Double-click inside an area that lines enclose: make a surface of it.
//
// The ray (the cursor) is cut with every plane that holds at least two lines meeting at a point; the nearest
// plane in which the hit point lies inside a closed loop of the lines of that plane gets the surface. Lines that
// cross each other count as joined there, loose ends are ignored, and the smallest loop around the point is
// used (a loop inside a loop is a separate area). The area may be concave: it is split into convex faces
// (faces here are convex), the cuts between them are not drawn as edges. Nothing happens if the point is
// already on a face, hidden behind one, or not enclosed.
//
// Returns the number of faces added; their indices go to `added` if given.
int fillEnclosedArea(Document& doc, const Ray& ray, std::vector<int>* added = nullptr);
