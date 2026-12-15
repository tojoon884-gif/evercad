#pragma once

#include <array>
#include <string>

// Length units. The model is always stored in METERS (1.0 = one meter); the unit chosen here
// only changes how lengths are shown (status bar, tape measure, scale bar) and how coarse the snap
// steps and the grid are. Changing it never moves or rescales any geometry.
//
// The current unit is application-wide (one setting for the whole program), so it is a
// small global rather than part of Document. To add a unit: add an enum value and a row in
// Units.cpp. Nothing else needs to change.
enum class Unit { Meters, Centimeters, Millimeters, Feet, FeetInches, Inches };

struct UnitInfo {
    Unit unit;
    const char* id;    // stable key for saving the setting
    const char* name;  // shown in the settings dialog
    const char* abbr;  // shown after numbers
    double metersPerUnit;
    int decimals;
    float linearStep;  // meters: distances along an axis snap to this
    float gridStep;    // meters: points on a drawing plane snap to this
    float gridLine;    // meters: spacing of the grid lines that are drawn
};

const std::array<UnitInfo, 6>& allUnits();
const UnitInfo& unitInfo(Unit u);
const UnitInfo* unitById(const std::string& id);  // nullptr if unknown

Unit currentUnit();
void setCurrentUnit(Unit u);
inline const UnitInfo& currentUnitInfo() { return unitInfo(currentUnit()); }

// Length given in meters -> text in the current unit, e.g. "3.28 ft", "5' 3.5\"".
std::string formatLength(float meters);
// Same, in an explicit unit.
std::string formatLength(float meters, Unit u);

// A pipe or duct size, written the way the trade writes it: in the imperial units inches with a fraction to the
// nearest 1/16 (3/4", 1 1/4", 16"); in the metric units whole millimeters (25 mm, 300 mm).
std::string formatSize(float meters);

// Typed length -> meters. Accepts a number with an optional unit: "2.5" (current unit), "2.5m",
// "30cm", "120mm", "10ft", "12in", "5'", "3\"", "5' 3.5\"", "5'3". A comma works as the
// decimal point. A leading '-' gives a negative length. Returns false if the text is not a length.
bool parseLength(const std::string& text, double& meters);

// A typed pipe or duct size -> meters. Like parseLength, but a bare number is in the trade's size unit, not the
// model's: inches while the model is in feet/inches or inches ("3/4", "16", "1 1/4"), millimeters in the metric
// units ("300"). A number with a unit ("50mm", "3in", "1'") means what it says.
bool parseTradeSize(const std::string& text, double& meters);

inline float linearStep() { return currentUnitInfo().linearStep; }
inline float gridStep() { return currentUnitInfo().gridStep; }
inline float gridLineSpacing() { return currentUnitInfo().gridLine; }
