#pragma once

// Stairs (the Stair tool): solid stepped masses from the bottom floor to the top floor, laid out the way a stair is
// figured on site. The total rise is split into equal risers no taller than a maximum. A stair is one or more
// flights along a path of square turns; every corner of the path gets a landing (a square as wide as the stair, or a
// longer one where two corners sit less than one and a half stair widths apart: the half landing of a U stair). Every flight ends with a
// riser onto the next landing or the top floor, so a flight has one tread fewer than it has risers. The result is
// ordinary geometry: convex faces, no lines on a flight's stepped sides between the steps.

#include "core/Color.h"
#include "core/Document.h"

#include <string>
#include <vector>

struct StairLayout {
    int risers = 0;      // number of risers (steps up); treads = risers - 1
    float riser = 0.f;   // height of each riser
    float tread = 0.f;   // depth of each tread (going)
    int treads() const { return risers - 1; }
};

// The layout of a single straight flight for a total `run` and `rise` with risers no taller than `maxRiser`: the
// fewest risers that fit, at least 2. risers = 0 (invalid) when the run, rise or maximum is not positive.
StairLayout stairLayout(float run, float rise, float maxRiser);

// Where the clicked path sits on the stair, walking up: its left side, its middle or its right side.
enum class StairAlign { Left, Center, Right };

struct StairSpec {
    // The clicked path, from the bottom of the first riser to the top floor's edge; its height is the first point's.
    // Every leg turns square (left or right) from the one before, or goes straight on (a landing in a straight run).
    // With fewer than 2 points the path is the straight line from `base` along `dir` for `run`.
    std::vector<Vec3> path;
    Vec3 base;
    Vec3 dir{1, 0, 0};
    float run = 0.f;
    float rise = 0.f;      // floor to floor
    float width = 0.9f;
    float maxRiser = 0.19f;
    StairAlign align = StairAlign::Left;
    // An inner leg shorter than this many stair widths joins the landings at its two ends into one.
    float landingJoin = 0.5f;
};

struct StairFlight {
    Vec3 start;        // the middle of its first riser's bottom edge
    Vec3 dir;          // walking direction
    float run = 0.f;   // first riser to last riser
    int treads = 0;    // risers = treads + 1
    float tread = 0.f;
};

struct StairLanding {
    std::vector<Vec3> outline;  // 4 corners at floor height, counter-clockwise seen from above
    float top = 0.f;            // walking surface, above the floor
};

struct StairPlan {
    std::string error;  // empty when the stair can be built
    int risers = 0;
    float riser = 0.f;
    float floorZ = 0.f;
    std::vector<StairFlight> flights;
    std::vector<StairLanding> landings;
    bool ok() const { return error.empty(); }
    float tread() const;  // the shallowest tread
};

// Lays the stair out: flights, their treads (the treads are shared out over the flights by their runs, at least one
// each) and the landings with their heights. On failure `error` says why in words for the status bar.
StairPlan planStair(const StairSpec& spec);

// Adds the stair to `out` in color `c`. A single flight is loose geometry; a stair with landings is one group per
// flight and landing ("Flight 1", "Landing 1", ...). False (adding nothing) when planStair fails.
bool buildStair(Document& out, const StairSpec& spec, const Color& c);

// ---- Designing a stair from numbers (the Stair Design dialog).
enum class StairShape { Straight, L, U };

struct StairDesign {
    StairShape shape = StairShape::Straight;
    bool turnLeft = true;          // L and U: which way the stair turns, walking up
    float rise = 2.7432f;          // floor to floor (9 ft)
    float width = 0.9144f;         // 36 in
    float maxRiser = 0.1969f;      // 7 3/4 in
    float tread = 0.2667f;         // 10 1/2 in
    int firstFlightRisers = 0;     // L and U: risers in the first flight, up to the landing; 0 = half (rounded up)
    float gap = 0.f;               // U: the space between the two flights (the stairwell)
};

struct StairDesignInfo {
    std::string error;  // empty when the design can be built
    StairSpec spec;     // the path in the stair's own frame: the first riser's left corner (walking up) at the
                        // origin on the floor, the first flight going up along +x
    StairPlan plan;
    Vec3 lo, hi;        // footprint and height
    bool ok() const { return error.empty(); }
};

// Lays out a designed stair: the fewest risers no taller than the maximum (at least 2 per flight), every tread
// `tread` deep, the landing (L) or half landing (U, as long as both flights and the gap) as deep as the stair is wide.
StairDesignInfo designStair(const StairDesign& d);
