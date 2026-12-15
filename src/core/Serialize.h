#pragma once

#include "core/Document.h"

#include <string>

// EverCad native file format (.evc): plain text, one record per line, so it is easy to
// read, diff and extend. Numbers are written with "." as the decimal point whatever the locale.
//
//   EVERCAD 1                       header: format name and version
//   groups <nextId> <count>            group bookkeeping, then <count> lines "gp <child> <parent>"
//   E ax ay az bx by bz color group cflag cx cy cz     an edge   (color: -1 = unpainted, else 0xRRGGBB)
//   F n group color cflag cx cy cz x y z ...           a face with n corners
//   IMG i width height name            an imported picture (File > Import Image): its pixel size and file name
//   IMD i base64                       the picture's file bytes (PNG, JPEG...), as they were imported
//   FT i ox oy oz ux uy uz vx vy vz    the next F record shows picture i: its bottom-left, bottom-right and
//                                      top-left corners (older programs skip these three and draw the face plain)
//   G ax ay az bx by bz infinite       a guide line
//   P x y z                            a guide point
//   D ax ay az bx by bz ox oy oz [k]   a dimension from a to b, its line moved out by o (older programs skip it);
//                                      k = 0/1/2: it measures only the x/y/z part of a-b (absent: the straight distance)
//   layers <nextId>                    layer bookkeeping (absent in files without layers)
//   L id visible name...               a layer other than Layer 0 (name = rest of the line)
//   gl group layer                     a group's layer (groups not listed are on Layer 0)
//   gn group name...                   a group's name (Entity Info / Outliner)
//   lk group                           a locked group
//
// Selection and undo history are not saved. The layer records were added without a version bump: older
// programs skip them and open the file with everything on Layer 0.
// To add data later: add a new record letter and bump
// the version; readers skip record letters they do not know, so old files keep opening.
// Lines starting with '#' are comments.
std::string serializeDocument(const Document& doc);

// Returns false and sets `error` (with the line number) if the text is not a valid file.
bool deserializeDocument(const std::string& text, Document& out, std::string& error);
