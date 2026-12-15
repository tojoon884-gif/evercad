#include "core/Units.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace {
// id, name, abbr, meters per unit, decimals, linear step, grid step, grid line spacing.
// Meters row keeps the original behaviour (0.5 m grid snap, 0.1 m distance snap, 1 m lines).
const std::array<UnitInfo, 6> kUnits = {{
    {Unit::Meters, "m", "Meters", "m", 1.0, 2, 0.1f, 0.5f, 1.0f},
    {Unit::Centimeters, "cm", "Centimeters", "cm", 0.01, 1, 0.01f, 0.1f, 0.1f},
    {Unit::Millimeters, "mm", "Millimeters", "mm", 0.001, 0, 0.01f, 0.1f, 0.1f},
    {Unit::Feet, "ft", "Feet (decimal)", "ft", 0.3048, 2, 0.0254f, 0.3048f, 0.3048f},
    {Unit::FeetInches, "ftin", "Feet and inches", "", 0.3048, 1, 0.0254f, 0.3048f, 0.3048f},
    {Unit::Inches, "in", "Inches", "in", 0.0254, 1, 0.0254f, 0.1524f, 0.3048f},
}};

Unit g_current = Unit::Meters;
}  // namespace

const std::array<UnitInfo, 6>& allUnits() { return kUnits; }

const UnitInfo& unitInfo(Unit u) {
    for (const UnitInfo& i : kUnits)
        if (i.unit == u) return i;
    return kUnits[0];
}

const UnitInfo* unitById(const std::string& id) {
    for (const UnitInfo& i : kUnits)
        if (id == i.id) return &i;
    return nullptr;
}

Unit currentUnit() { return g_current; }
void setCurrentUnit(Unit u) { g_current = u; }

std::string formatLength(float meters) { return formatLength(meters, g_current); }

std::string formatSize(float meters) {
    const Unit u = currentUnit();
    char buf[64];
    if (u == Unit::Feet || u == Unit::FeetInches || u == Unit::Inches) {
        long sixteenths = std::lround(std::fabs(meters) / 0.0254 * 16.0);
        const long whole = sixteenths / 16;
        long num = sixteenths % 16, den = 16;
        while (num > 0 && num % 2 == 0) {
            num /= 2;
            den /= 2;
        }
        if (num == 0) std::snprintf(buf, sizeof buf, "%ld\"", whole);
        else if (whole == 0) std::snprintf(buf, sizeof buf, "%ld/%ld\"", num, den);
        else std::snprintf(buf, sizeof buf, "%ld %ld/%ld\"", whole, num, den);
    } else {
        std::snprintf(buf, sizeof buf, "%ld mm", std::lround(std::fabs(meters) * 1000.0));
    }
    return buf;
}

bool parseTradeSize(const std::string& text, double& meters) {
    bool hasUnit = false;
    for (const unsigned char ch : text)
        if (std::isalpha(ch) || ch == '\'' || ch == '"') hasUnit = true;
    if (hasUnit) return parseLength(text, meters);
    const Unit u = currentUnit();
    const bool imperial = u == Unit::Feet || u == Unit::FeetInches || u == Unit::Inches;
    return parseLength(text + (imperial ? "\"" : "mm"), meters);
}

std::string formatLength(float meters, Unit u) {
    char buf[64];
    const UnitInfo& info = unitInfo(u);
    if (u == Unit::FeetInches) {
        double totalIn = std::fabs(double(meters)) / 0.0254;
        totalIn = std::round(totalIn * 10.0) / 10.0;  // tenth of an inch
        int feet = int(std::floor(totalIn / 12.0 + 1e-9));
        double inches = totalIn - 12.0 * feet;
        const char* sign = (meters < 0.f && totalIn > 0.0) ? "-" : "";
        if (feet > 0) std::snprintf(buf, sizeof buf, "%s%d' %.1f\"", sign, feet, inches);
        else std::snprintf(buf, sizeof buf, "%s%.1f\"", sign, inches);
        return buf;
    }
    std::snprintf(buf, sizeof buf, "%.*f %s", info.decimals, double(meters) / info.metersPerUnit, info.abbr);
    return buf;
}

namespace {
bool readNumber(const std::string& t, size_t& i, double& out) {
    size_t j = i;
    std::string num;
    while (j < t.size() && (std::isdigit((unsigned char)t[j]) || t[j] == '.' || t[j] == ',')) {
        num += (t[j] == ',') ? '.' : t[j];
        ++j;
    }
    if (num.empty() || num == ".") return false;
    char* end = nullptr;
    out = std::strtod(num.c_str(), &end);
    if (!end || *end != 0) return false;
    i = j;
    return true;
}
void skipSpaces(const std::string& t, size_t& i) {
    while (i < t.size() && std::isspace((unsigned char)t[i])) ++i;
}
}  // namespace

bool parseLength(const std::string& text, double& meters) {
    size_t i = 0;
    skipSpaces(text, i);
    bool neg = false;
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) {
        neg = text[i] == '-';
        ++i;
    }
    double total = 0.0;
    bool any = false;
    while (true) {
        skipSpaces(text, i);
        if (i >= text.size()) break;
        double v;
        if (!readNumber(text, i, v)) return false;
        // Fractions: "1/2", and whole + fraction "3 1/2" (as in 3 1/2").
        auto fraction = [&](size_t& k, double& num) {
            size_t j = k;
            double a, b;
            if (!readNumber(text, j, a)) return false;
            skipSpaces(text, j);
            if (j >= text.size() || text[j] != '/') return false;
            ++j;
            skipSpaces(text, j);
            if (!readNumber(text, j, b) || b == 0.0) return false;
            num = a / b;
            k = j;
            return true;
        };
        {
            size_t j = i;
            skipSpaces(text, j);
            double den;
            if (j < text.size() && text[j] == '/') {
                ++j;
                skipSpaces(text, j);
                if (!readNumber(text, j, den) || den == 0.0) return false;
                v /= den;
                i = j;
            } else {
                double part;
                size_t k = j;
                if (j > i && fraction(k, part)) {  // "3 1/2": a space, then a fraction
                    v += part;
                    i = k;
                }
            }
        }
        skipSpaces(text, i);
        std::string unit;
        while (i < text.size() && (std::isalpha((unsigned char)text[i]) || text[i] == '\'' || text[i] == '"')) {
            unit += (char)std::tolower((unsigned char)text[i]);
            ++i;
            if (unit == "'" || unit == "\"") break;  // feet / inch marks stand alone
        }
        double factor;
        if (unit.empty()) {
            // A bare number after feet means inches: 5' 3 = 5 ft 3 in.
            factor = any ? 0.0254 : currentUnitInfo().metersPerUnit;
        } else if (unit == "m") factor = 1.0;
        else if (unit == "cm") factor = 0.01;
        else if (unit == "mm") factor = 0.001;
        else if (unit == "ft" || unit == "'") factor = 0.3048;
        else if (unit == "in" || unit == "\"") factor = 0.0254;
        else return false;
        total += v * factor;
        any = true;
        if (unit.empty() && !(i >= text.size())) return false;  // bare number must be last
    }
    if (!any) return false;
    meters = neg ? -total : total;
    return true;
}
