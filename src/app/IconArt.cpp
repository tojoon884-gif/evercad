#include "app/IconArt.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr float kPi = 3.14159265358979f;  // (M_PI is not standard C++)

// Palette: dark ink outlines with a few flat colors, readable at 24-32 px.
const IconColor kInk{40, 44, 52};
const IconColor kRed{214, 58, 48};
const IconColor kGreen{46, 150, 70};
const IconColor kBlue{48, 96, 210};
const IconColor kYellow{240, 190, 40};
const IconColor kFace{236, 226, 200};  // default face color, like a model's front faces
const IconColor kSide{196, 184, 156};
const IconColor kTop{250, 244, 226};
const IconColor kPink{240, 150, 160};
const IconColor kWhite{255, 255, 255};
const IconColor kGrey{150, 150, 150};

using Poly = std::vector<IconPt>;

Poly arcPoly(IconPt c, float rx, float ry, float start, float span, bool open) {
    const int n = std::max(4, int(std::ceil(std::fabs(span) / 10.f)));
    Poly p;
    for (int i = 0; i < n + (open ? 1 : 0); ++i) {
        const float a = (start + span * float(i) / float(n)) * kPi / 180.f;
        p.push_back({c.x + rx * std::cos(a), c.y - ry * std::sin(a)});
    }
    return p;
}

Poly roundedRectPoly(float x, float y, float w, float h, float r) {
    r = std::min(r, std::min(w, h) / 2);
    Poly p;
    auto corner = [&](float cx, float cy, float a0) {
        for (int i = 0; i <= 4; ++i) {
            const float a = (a0 + 22.5f * float(i)) * kPi / 180.f;
            p.push_back({cx + r * std::cos(a), cy - r * std::sin(a)});
        }
    };
    corner(x + w - r, y + r, 0.f);        // top right
    corner(x + r, y + r, 90.f);           // top left
    corner(x + r, y + h - r, 180.f);      // bottom left
    corner(x + w - r, y + h - r, 270.f);  // bottom right
    return p;
}

void quadTo(Poly& p, IconPt c, IconPt e) {
    const IconPt s = p.back();
    for (int i = 1; i <= 10; ++i) {
        const float t = float(i) / 10.f, u = 1.f - t;
        p.push_back({u * u * s.x + 2 * u * t * c.x + t * t * e.x, u * u * s.y + 2 * u * t * c.y + t * t * e.y});
    }
}

void cubicTo(Poly& p, IconPt c1, IconPt c2, IconPt e) {
    const IconPt s = p.back();
    for (int i = 1; i <= 12; ++i) {
        const float t = float(i) / 12.f, u = 1.f - t;
        const float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        p.push_back({a * s.x + b * c1.x + c * c2.x + d * e.x, a * s.y + b * c1.y + c * c2.y + d * e.y});
    }
}

// A small painter in the manner of QPainter: a pen, a brush and a transform; each shape is filled with the brush,
// then outlined with the pen. Curves are flattened here, so a sink only sees polygons and lines.
class Painter {
public:
    explicit Painter(IconSink& out) : m_out(out) {}

    void pen(IconColor c, float w = 1.6f, bool dashed = false) {
        m_pen = true;
        m_penColor = c;
        m_penWidth = w;
        m_dashed = dashed;
    }
    void noPen() { m_pen = false; }
    void brush(IconColor c) {
        m_brush = true;
        m_brushColor = c;
    }
    void noBrush() { m_brush = false; }

    void save() { m_stack.push_back(m_m); }
    void restore() {
        if (m_stack.empty()) return;
        m_m = m_stack.back();
        m_stack.pop_back();
    }
    void translate(float x, float y) {
        m_m[4] += m_m[0] * x + m_m[2] * y;
        m_m[5] += m_m[1] * x + m_m[3] * y;
    }
    void rotate(float deg) {  // clockwise on screen, like QPainter::rotate
        const float r = deg * kPi / 180.f, c = std::cos(r), s = std::sin(r);
        const std::array<float, 6> o = m_m;
        m_m[0] = o[0] * c + o[2] * s;
        m_m[1] = o[1] * c + o[3] * s;
        m_m[2] = -o[0] * s + o[2] * c;
        m_m[3] = -o[1] * s + o[3] * c;
    }

    void line(IconPt a, IconPt b) { shape({a, b}, false); }
    void polygon(const Poly& p) { shape(p, true); }
    void path(const Poly& p) { shape(p, false); }  // an open path: outlined only
    void rect(float x, float y, float w, float h) { shape({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}, true); }
    void roundedRect(float x, float y, float w, float h, float r) { shape(roundedRectPoly(x, y, w, h, r), true); }
    void ellipse(IconPt c, float rx, float ry) { shape(arcPoly(c, rx, ry, 0.f, 360.f, false), true); }
    // An arc of the ellipse in the box (x, y, w, h), from `start` degrees (0 = 3 o'clock, counter-clockwise on
    // screen, as QPainter::drawArc) through `span` degrees; outlined only.
    void arc(float x, float y, float w, float h, float start, float span) {
        shape(arcPoly({x + w / 2, y + h / 2}, w / 2, h / 2, start, span, true), false);
    }

    // Fill then outline, like QPainter. Open shapes are never filled.
    void shape(Poly p, bool closed) {
        if (p.size() < 2) return;
        for (IconPt& q : p) q = map(q);
        if (closed && m_brush && p.size() >= 3) m_out.fill(p, m_brushColor);
        if (!m_pen) return;
        const float w = m_penWidth * scale();
        if (!m_dashed) {
            m_out.stroke(p, closed, m_penColor, w);
            return;
        }
        // Dashes as QPainter's Qt::DashLine: 4 pen widths on, 2 off.
        if (closed) p.push_back(p.front());
        const float on = 4.f * w, period = 6.f * w;
        float pos = 0.f;  // distance into the current on+off period
        Poly dash{p[0]};
        for (size_t i = 1; i < p.size(); ++i) {
            IconPt a = p[i - 1];
            const IconPt b = p[i];
            float len = std::hypot(b.x - a.x, b.y - a.y);
            while (len > 1e-5f) {
                const bool drawing = pos < on;
                const float step = std::min(len, (drawing ? on : period) - pos);
                const float t = step / len;
                const IconPt m{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
                pos += step;
                len -= step;
                a = m;
                if (drawing) {
                    dash.push_back(m);
                    if (pos >= on - 1e-6f) {
                        if (dash.size() >= 2) m_out.stroke(dash, false, m_penColor, w);
                        dash.clear();
                    }
                }
                if (pos >= period - 1e-6f) {
                    pos = 0.f;
                    dash = {a};
                }
            }
        }
        if (dash.size() >= 2) m_out.stroke(dash, false, m_penColor, w);
    }

private:
    IconPt map(IconPt p) const { return {m_m[0] * p.x + m_m[2] * p.y + m_m[4], m_m[1] * p.x + m_m[3] * p.y + m_m[5]}; }
    float scale() const { return std::sqrt(std::fabs(m_m[0] * m_m[3] - m_m[1] * m_m[2])); }

    IconSink& m_out;
    bool m_pen = true, m_brush = false, m_dashed = false;
    IconColor m_penColor = kInk, m_brushColor = kWhite;
    float m_penWidth = 1.f;
    std::array<float, 6> m_m = {1, 0, 0, 1, 0, 0};  // x' = m0 x + m2 y + m4, y' = m1 x + m3 y + m5
    std::vector<std::array<float, 6>> m_stack;
};

// An arrow head at `tip` pointing along (dx, dy).
void arrowHead(Painter& p, IconPt tip, float dx, float dy, float size, IconColor c) {
    const float len = std::hypot(dx, dy);
    if (len <= 0) return;
    dx /= len;
    dy /= len;
    const IconPt back{tip.x - dx * size, tip.y - dy * size};
    const IconPt side{-dy * size * 0.55f, dx * size * 0.55f};
    p.noPen();
    p.brush(c);
    p.polygon({tip, {back.x + side.x, back.y + side.y}, {back.x - side.x, back.y - side.y}});
}

// An isometric box: front-left, front-right and top faces. `base` = front-bottom corner, w = half width, h = height.
void isoBox(Painter& p, IconPt b, float w, float h, IconColor top = kTop) {
    const IconPt bl{b.x - w, b.y - w * 0.5f}, br{b.x + w, b.y - w * 0.5f};
    auto up = [h](IconPt q) { return IconPt{q.x, q.y - h}; };
    p.pen(kInk, 1.3f);
    p.brush(kFace);
    p.polygon({b, bl, up(bl), up(b)});
    p.brush(kSide);
    p.polygon({b, br, up(br), up(b)});
    p.brush(top);
    p.polygon({up(b), up(bl), {up(bl).x + w, up(bl).y - w * 0.5f}, up(br)});
}

void pencil(Painter& p, IconPt tip, float len) {
    // Pointing down-left, body up-right.
    const IconPt dir{0.70710678f, -0.70710678f}, n{0.70710678f, 0.70710678f};
    const float r = 2.6f;
    auto at = [&](float along, float across) {
        return IconPt{tip.x + dir.x * along + n.x * across, tip.y + dir.y * along + n.y * across};
    };
    p.pen(kInk, 1.1f);
    p.brush({232, 200, 150});  // wood
    p.polygon({tip, at(5.5f, r), at(5.5f, -r)});
    p.brush(kYellow);
    p.polygon({at(5.5f, r), at(len, r), at(len, -r), at(5.5f, -r)});
    p.brush(kPink);
    p.polygon({at(len, r), at(len + 3, r), at(len + 3, -r), at(len, -r)});
    p.noPen();
    p.brush(kInk);
    p.ellipse(tip, 1.f, 1.f);
}

void magnifier(Painter& p, IconPt c, float r) {
    p.pen(kInk, 3.2f);
    p.line({c.x + r * 0.7f, c.y + r * 0.7f}, {c.x + r * 1.75f, c.y + r * 1.75f});
    p.pen(kInk, 1.8f);
    p.brush({200, 225, 250});
    p.ellipse(c, r, r);
}

void eye(Painter& p, bool crossed) {
    Poly lid{{4, 16}};
    quadTo(lid, {16, 4}, {28, 16});
    quadTo(lid, {16, 28}, {4, 16});
    lid.pop_back();  // back at the start
    p.pen(kInk, 1.6f);
    p.brush(kWhite);
    p.polygon(lid);
    p.brush(kBlue);
    p.ellipse({16, 16}, 4.5f, 4.5f);
    p.noPen();
    p.brush(kInk);
    p.ellipse({16, 16}, 1.8f, 1.8f);
    if (crossed) {
        p.pen(kRed, 2.6f);
        p.line({6, 26}, {26, 6});
    }
}

void paint(Painter& p, const std::string& id) {
    if (id == "select") {
        p.pen(kInk, 1.5f);
        p.brush(kWhite);
        p.polygon({{9, 4}, {9, 25}, {14, 20.5f}, {17.5f, 28}, {21, 26.5f}, {17.5f, 19}, {24, 18.5f}});
    } else if (id == "eraser") {
        p.save();
        p.translate(16, 17);
        p.rotate(-35);
        p.pen(kInk, 1.3f);
        p.brush(kPink);
        p.roundedRect(-11, -5.5f, 10, 11, 1.5f);
        p.brush({120, 150, 220});
        p.roundedRect(-1, -5.5f, 12, 11, 1.5f);
        p.restore();
        p.pen(kGrey, 1.2f);
        p.line({4, 28}, {14, 28});
    } else if (id == "line") {
        p.pen(kInk, 1.4f);
        p.line({4, 28}, {14, 18});
        pencil(p, {14, 18}, 15);
    } else if (id == "rectangle") {
        p.pen(kInk, 1.4f);
        p.brush(kFace);
        p.rect(4, 8, 22, 16);
        p.noPen();
        p.brush(kInk);
        p.ellipse({4, 24}, 1.8f, 1.8f);
        p.ellipse({26, 8}, 1.8f, 1.8f);
    } else if (id == "circle") {
        p.pen(kInk, 1.4f);
        p.brush(kFace);
        p.ellipse({16, 16}, 11, 11);
        p.pen(kRed, 1.2f);
        p.line({16, 16}, {27, 16});
        p.noPen();
        p.brush(kInk);
        p.ellipse({16, 16}, 1.8f, 1.8f);
    } else if (id == "arc") {
        Poly a{{4, 24}};
        quadTo(a, {16, 0}, {28, 24});
        p.pen(kInk, 1.8f);
        p.path(a);
        p.pen(kGrey, 1.f, true);
        p.line({4, 24}, {28, 24});
        p.noPen();
        p.brush(kInk);
        p.ellipse({4, 24}, 2, 2);
        p.ellipse({28, 24}, 2, 2);
    } else if (id == "move") {
        p.pen(kRed, 2.2f);
        p.line({16, 6}, {16, 26});
        p.line({6, 16}, {26, 16});
        arrowHead(p, {16, 2}, 0, -1, 6, kRed);
        arrowHead(p, {16, 30}, 0, 1, 6, kRed);
        arrowHead(p, {2, 16}, -1, 0, 6, kRed);
        arrowHead(p, {30, 16}, 1, 0, 6, kRed);
    } else if (id == "rotate") {
        // Protractor with a turning arrow.
        p.pen(kInk, 1.3f);
        p.brush({150, 190, 240});
        p.polygon(arcPoly({16, 24}, 13, 13, 180, -180, true));
        p.pen(kInk, 1.f);
        for (int a = 30; a < 180; a += 30) {
            const float r = float(a) * kPi / 180.f;
            p.line({16 + 13 * std::cos(r), 24 - 13 * std::sin(r)}, {16 + 10 * std::cos(r), 24 - 10 * std::sin(r)});
        }
        p.pen(kRed, 2);
        p.arc(6, 3, 20, 20, 160, -120);
        arrowHead(p, {25.5f, 9}, 0.6f, 1, 5.5f, kRed);
    } else if (id == "scale") {
        p.pen(kInk, 1.3f);
        p.brush(kFace);
        p.rect(4, 12, 16, 16);
        p.pen(kInk, 1.f, true);
        p.noBrush();
        p.rect(4, 4, 24, 24);
        p.pen(kRed, 1.8f);
        p.line({14, 18}, {24, 8});
        arrowHead(p, {27, 5}, 1, -1, 6, kRed);
        p.noPen();
        p.brush(kGreen);
        for (IconPt g : {IconPt{4, 4}, IconPt{28, 4}, IconPt{4, 28}, IconPt{28, 28}}) p.rect(g.x - 2, g.y - 2, 4, 4);
    } else if (id == "pushpull") {
        isoBox(p, {14, 30}, 11, 9);
        p.pen(kRed, 2.4f);
        p.line({14, 16}, {14, 6});
        arrowHead(p, {14, 1.5f}, 0, -1, 6.5f, kRed);
    } else if (id == "offset") {
        p.pen(kInk, 1.4f);
        p.brush(kFace);
        p.roundedRect(3, 5, 26, 22, 2);
        p.pen(kRed, 1.6f);
        p.brush(kWhite);
        p.roundedRect(9, 11, 14, 10, 1);
    } else if (id == "followme") {
        p.pen(kRed, 1.6f, true);
        p.line({6, 26}, {26, 26});
        p.line({26, 26}, {26, 8});
        p.pen(kInk, 1.3f);
        p.brush(kSide);
        p.polygon({{3, 28}, {3, 18}, {9, 14}, {9, 24}});
        arrowHead(p, {26, 4}, 0, -1, 6, kRed);
    } else if (id == "paint") {
        // Tipped bucket pouring.
        p.save();
        p.translate(13, 15);
        p.rotate(-25);
        p.pen(kInk, 1.4f);
        p.brush({170, 180, 195});
        p.polygon({{-8, -8}, {8, -8}, {6, 9}, {-6, 9}});
        p.brush(kRed);
        p.ellipse({0, -8}, 8, 2.5f);
        p.arc(-9, -16, 18, 14, 0, 180);  // handle
        p.restore();
        Poly drop{{25, 16}};
        cubicTo(drop, {30, 23}, {28, 28}, {25, 28});
        cubicTo(drop, {22, 28}, {20, 23}, {25, 16});
        drop.pop_back();
        p.noPen();
        p.brush(kRed);
        p.polygon(drop);
    } else if (id == "tape") {
        p.pen(kInk, 1.3f);
        p.brush(kYellow);
        p.roundedRect(3, 8, 16, 16, 4);
        p.brush(kInk);
        p.ellipse({11, 16}, 2.4f, 2.4f);
        p.brush({250, 230, 120});
        p.rect(19, 20, 10, 4);
        p.pen(kInk, 0.9f);
        for (int x = 21; x < 29; x += 2) p.line({float(x), 20}, {float(x), 22});
    } else if (id == "dimension") {
        // A block with a dimension above its top edge: extension lines, the dimension line and two ticks.
        p.pen(kInk, 1.3f);
        p.brush({215, 222, 232});
        p.rect(5, 17, 22, 11);
        p.pen(kInk, 1.f);
        p.line({5, 15}, {5, 6});    // extension lines
        p.line({27, 15}, {27, 6});
        p.pen(kBlue, 1.4f);
        p.line({4, 9}, {28, 9});    // dimension line
        p.pen(kBlue, 1.8f);
        p.line({3, 11}, {7, 7});    // ticks
        p.line({25, 11}, {29, 7});
    } else if (id == "stair") {
        // A flight of four steps seen from the side, with a little depth.
        Poly side{{3, 28}, {3, 22}, {9, 22}, {9, 16}, {15, 16}, {15, 10}, {21, 10}, {21, 4}, {27, 4}, {27, 28}};
        p.pen(kInk, 1.2f);
        p.brush({226, 200, 160});
        for (int i = 0; i < 4; ++i) {  // tread tops
            const float x = 3.f + 6.f * float(i), y = 22.f - 6.f * float(i);
            p.polygon({{x, y}, {x + 3, y - 2}, {x + 9, y - 2}, {x + 6, y}});
        }
        p.brush({200, 172, 132});
        p.polygon(side);
    } else if (id == "orbit") {
        p.pen(kInk, 1.3f);
        p.brush({200, 220, 245});
        p.ellipse({16, 16}, 6.5f, 6.5f);
        p.pen(kRed, 2);
        p.arc(3, 6, 26, 20, 200, 150);
        p.arc(3, 6, 26, 20, 20, 150);
        arrowHead(p, {29, 13.5f}, 0.2f, 1, 5.5f, kRed);
        arrowHead(p, {3, 18.5f}, -0.2f, -1, 5.5f, kRed);
    } else if (id == "pan") {
        // An open hand: its parts outlined twice as thick first, then filled over, so only the outer outline shows.
        std::vector<Poly> parts{roundedRectPoly(9, 14, 15, 14, 5), roundedRectPoly(3.5f, 15, 9, 3.6f, 1.8f)};
        for (float x : {9.5f, 13.5f, 17.5f, 21.5f}) parts.push_back(roundedRectPoly(x - 0.5f, x == 9.5f || x == 21.5f ? 7.f : 4.f, 3.6f, 13, 1.8f));
        p.pen(kInk, 2.6f);
        p.noBrush();
        for (const Poly& q : parts) p.polygon(q);
        p.noPen();
        p.brush({250, 222, 190});
        for (const Poly& q : parts) p.polygon(q);
    } else if (id == "zoom") {
        magnifier(p, {13, 13}, 8);
        p.pen(kInk, 1.6f);
        p.line({9.5f, 13}, {16.5f, 13});
        p.line({13, 9.5f}, {13, 16.5f});
    } else if (id == "extents") {
        magnifier(p, {14, 14}, 7);
        p.pen(kRed, 1.8f);
        for (IconPt c : {IconPt{2, 2}, IconPt{30, 2}, IconPt{2, 30}, IconPt{30, 30}}) {
            const float sx = c.x < 16 ? 1.f : -1.f, sy = c.y < 16 ? 1.f : -1.f;
            p.line(c, {c.x + 6 * sx, c.y});
            p.line(c, {c.x, c.y + 6 * sy});
        }
    } else if (id == "group" || id == "ungroup") {
        isoBox(p, {12, 27}, 6, 7);
        p.brush(kFace);
        p.pen(kInk, 1.2f);
        p.ellipse({22, 13}, 5, 5);
        p.pen(id == "group" ? kBlue : kRed, 1.4f, true);
        p.noBrush();
        if (id == "group") {
            p.rect(2.5f, 3.5f, 27, 26);
        } else {
            p.line({2.5f, 3.5f}, {13, 3.5f});
            p.line({19, 29.5f}, {29.5f, 29.5f});
            p.line({2.5f, 3.5f}, {2.5f, 12});
            p.line({29.5f, 29.5f}, {29.5f, 21});
        }
    } else if (id == "pipe") {
        // A copper pipe coming in level and turning down through a rounded elbow, open end facing us.
        Poly run{{3, 9}, {16, 9}};
        for (int i = 1; i <= 8; ++i) {  // elbow: quarter circle about (16, 17), radius 8
            const float a = (90.f - 90.f * float(i) / 8.f) * kPi / 180.f;
            run.push_back({16 + 8 * std::cos(a), 17 - 8 * std::sin(a)});
        }
        run.push_back({24, 26});
        p.noBrush();
        p.pen(kInk, 9.f);
        p.path(run);
        p.pen({196, 118, 56}, 6.6f);
        p.path(run);
        p.pen({236, 176, 120}, 1.6f);  // shine along the top
        Poly shine;
        for (const IconPt& q : run) shine.push_back({q.x - (q.y > 9.5f ? 1.6f : 0.f), q.y - (q.x < 16.5f ? 1.6f : 0.f)});
        p.path(shine);
        p.pen(kInk, 1.3f);
        p.brush({120, 70, 30});
        p.ellipse({24, 27}, 4.3f, 1.8f);  // the open end
    } else if (id == "duct") {
        // A galvanized rectangular duct in perspective with an elbow going up at the far end.
        p.pen(kInk, 1.3f);
        p.brush({200, 205, 210});
        p.polygon({{3, 17}, {17, 17}, {17, 27}, {3, 27}});           // front side
        p.brush({226, 230, 234});
        p.polygon({{3, 17}, {8, 13}, {22, 13}, {17, 17}});           // top
        p.brush({170, 176, 182});
        p.polygon({{17, 17}, {22, 13}, {22, 23}, {17, 27}});         // end side
        p.brush({200, 205, 210});
        p.polygon({{19, 15}, {19, 4}, {29, 4}, {29, 15}, {22, 13}});  // riser going up
        p.brush({120, 126, 132});
        p.polygon({{19, 4}, {24, 2}, {31, 2}, {29, 4}});              // its open top
        p.pen({150, 156, 162}, 1.f);
        p.line({7, 17}, {7, 27});  // seams
        p.line({12, 17}, {12, 27});
    } else if (id == "hide") {
        eye(p, true);
    } else if (id == "unhide") {
        eye(p, false);
    }
}

}  // namespace

const std::vector<std::string>& toolIconIds() {
    static const std::vector<std::string> ids = {"select", "eraser", "line",   "rectangle", "circle",  "arc", "pipe", "duct",
                                                 "move",   "rotate", "scale",  "pushpull",  "offset",  "followme",
                                                 "paint",  "tape",   "dimension", "stair", "orbit",  "pan",       "zoom",    "extents",
                                                 "group",  "ungroup", "hide",  "unhide"};
    return ids;
}

bool hasToolIcon(const std::string& id) {
    const auto& ids = toolIconIds();
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

void drawToolIcon(const std::string& id, IconSink& out) {
    Painter p(out);
    paint(p, id);
}
