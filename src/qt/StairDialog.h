#pragma once

#include "tools/Tool.h"

class QWidget;

// Tools > Stair Design...: a stair by numbers. Shape (straight, L, U), turn, floor-to-floor rise, width, maximum
// riser, tread depth, risers in the first flight, the gap between the flights of a U, the tread size that gets a
// warning, and the side of the path for the drawing tool. A plan of the stair and its layout (risers, treads,
// landing, footprint, warnings) update as you type. Lengths are typed like in the value box (36, 3', 2.7m).
enum class StairDialogResult { Cancel, Place, Draw };

// Edits `s` (only when the result is not Cancel).
StairDialogResult runStairDialog(QWidget* parent, StairSettings& s);
