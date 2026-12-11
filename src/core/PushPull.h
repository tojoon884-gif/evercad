#pragma once

#include "core/Document.h"

#include <vector>

// Push/Pull, built the way IngeTrazo builds it ("naive extrusion, then rebuild every touched plane"), instead of a tree
// of special cases:
//
//  1. The pushed surface (one face, or the convex pieces of one soft surface) is swept by `dist` along its normal:
//     a cap where it lands and one wall quad per outline segment. A surface that is bordered all round (part of a
//     solid, or a shape drawn on a larger face) is consumed: it is removed and the cap replaces it. A loose surface
//     stays where it is as the bottom of a new box.
//     The new walls face away from the material: out of the new block when the push adds material, into the emptied
//     space when it digs.
//  2. Each plane the sweep touched (the start plane, the cap's plane, each wall's plane) is rebuilt from the lines on
//     it: the lines are split where they cross, every closed region between them is found, and the faces covering
//     the region are counted with their facing (+1 / -1). Two faces back to back cancel (a wall pushed against
//     another wall, a box pushed down onto its own bottom, a wall pulled out over the ground it stands on), so the
//     region gets no face; faces facing the same way join into one surface.
//  3. Lines the push left behind go: a line with no face on either side that used to bound a face, and a seam
//     between two parts of one surface that the push created (where the old and the new part of a wall meet).
//     Lines the user drew to divide a surface stay, and so does the outline of a cap that lands flush with a face.
//
// A push into a solid stops at the far side ("Push limited to" in IngeTrazo): at the nearest parallel face behind
// the surface, or where the walls around it end. Pushing exactly that far opens a hole, or removes the solid when
// the far side is its whole back. Only the group of the pushed face takes part: nothing outside it is changed.
//
// `faces` are face indices of one soft surface (coplanar, same facing; the first one decides). Returns false when
// nothing was done. `applied` receives the distance actually used (after the limit).
bool pushPull(Document& doc, const std::vector<int>& faces, float dist, float* applied = nullptr);

// True if every outline segment of the surface is shared with another face of its group (the surface is part of a
// solid, or drawn inside a larger face): Push/Pull consumes it instead of leaving it as the bottom of a new box.
bool pushPullBordered(const Document& doc, const std::vector<int>& faces);

// How far the surface can be pushed into the solid it belongs to (see above), or a negative value when there is no
// limit. Only meaningful for a surface that is bordered all round.
float pushPullInwardLimit(const Document& doc, const std::vector<int>& faces);

// Deleting lines (the eraser's rule, from IngeTrazo): the lines marked in `eraseEdge` go, then every plane in which a
// face of a line's group ran along it is made again from the lines left, with the old faces telling where there was
// surface. So a line inside a flat surface only joins its two sides; a line where faces meet at an angle takes those
// faces with it (they are no longer closed); deleting one side of a hole's outline fills the hole in. Only the line's
// own group is looked at: a loose line lying on a group's edge never takes the group's face.
void eraseLinesRebuild(std::vector<Edge>& edges, std::vector<Face>& faces, const std::vector<char>& eraseEdge);
