#pragma once

// The tool icons, drawn once for every front end. Each picture is made of filled polygons and stroked lines on a
// 32 x 32 grid (y down); a front end passes an IconSink that paints them with its own API (QPainter in the Qt
// version, ImGui's draw list in the GLFW version), so both toolbars show the same pictures.
// The drawings are original, in the spirit of SketchUp's toolbar (simple flat shapes, red/green/blue for axes and
// motion), not copies of its artwork.

#include <string>
#include <vector>

struct IconColor {
    unsigned char r = 0, g = 0, b = 0, a = 255;
};

struct IconPt {
    float x = 0.f, y = 0.f;
};

class IconSink {
public:
    virtual ~IconSink() = default;
    // A closed, simple polygon (it may be concave), filled.
    virtual void fill(const std::vector<IconPt>& poly, IconColor c) = 0;
    // A line through the points (back to the first one when closed), `width` grid units wide, round ends.
    virtual void stroke(const std::vector<IconPt>& pts, bool closed, IconColor c, float width) = 0;
};

// The ids that have a picture: tool ids ("select", "line", ...) and the commands "extents", "group", "ungroup",
// "hide", "unhide".
const std::vector<std::string>& toolIconIds();
bool hasToolIcon(const std::string& id);
// Draws the picture for `id` into `out` (nothing for an unknown id).
void drawToolIcon(const std::string& id, IconSink& out);
