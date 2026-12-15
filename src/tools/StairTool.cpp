#include "tools/StairTool.h"

#include "tools/Inference.h"

#include <cmath>

namespace {
constexpr float kTolerancePx = 12.f;
const Color kStairColor = Color::rgb(200, 172, 132);  // light oak
const Vec4 kPreview(0.15f, 0.35f, 0.85f, 1.f);
const Vec4 kFootprint(0.45f, 0.6f, 0.9f, 1.f);
constexpr float kPreviewRise = 2.7f;  // the footprint preview before the height is known

const char* alignName(int a) { return a == 0 ? "on its left side" : a == 1 ? "through its middle" : "on its right side"; }

int layerNamed(Document& doc, const std::string& name) {
    for (const Layer& l : doc.layers())
        if (l.name == name) return l.id;
    return doc.addLayer(name);
}

bool hasMarker(SnapKind k) { return isFeature(k) || k == SnapKind::OnEdge || k == SnapKind::OnGuide; }

float snapLength(float v) {
    const float step = linearStep();
    return step > 0.f ? std::round(v / step) * step : v;
}

Vec3 leftOf(const Vec3& d) { return Vec3(-d.y(), d.x(), 0.f); }
}  // namespace

StairTool::StairTool(ToolContext& ctx) : Tool(ctx) { reset(); }

Str StairTool::hint() const {
    return Str("Stair (%1 wide, risers up to %2): click the bottom of the first riser, then a corner for every landing "
               "(square turns make L and U stairs), then a point on the upper floor; or end with Enter and set the "
               "height. Type the width first to change it (36, or 36,7 1/2 with the maximum riser). Ctrl puts the path "
               "on the stair's other side or its middle. Tools > Stair Design... sets a stair by numbers.")
        .arg(lengthText(m_ctx.stairs.design.width), lengthText(m_ctx.stairs.design.maxRiser));
}

void StairTool::reset() {
    m_stage = Stage::Base;
    m_pts.clear();
    m_hasNext = false;
    m_axis = m_inferred = -1;
    m_topSnapped = false;
    m_rise = 0.f;
    setValueBox("Width");
}

bool StairTool::pointAt(const PointerEvent& ev, Vec3& out, SnapKind& kind) const {
    if (auto s = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = s->p;
        kind = s->kind;
        return true;
    }
    if (auto e = pickPointOnEdge(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = *e;
        kind = SnapKind::OnEdge;
        return true;
    }
    const FaceHit f = pickFace(m_ctx.doc, ev.ray);
    if (f.valid()) {
        out = ev.ray.o + ev.ray.d * f.t;
        kind = SnapKind::OnFace;
        return true;
    }
    float t = 0.f;
    if (!rayPlane(ev.ray, Vec3(0, 0, 0), Vec3(0, 0, 1), t) || t > 5000.f) return false;
    out = ev.ray.o + ev.ray.d * t;
    out = Vec3(snapLength(out.x()), snapLength(out.y()), 0.f);
    kind = SnapKind::Grid;
    return true;
}

StairSpec StairTool::spec(bool withNext) const {
    StairSpec s;
    s.path = m_pts;
    if (withNext && m_hasNext) s.path.push_back(m_next);
    s.rise = m_rise;
    s.width = m_ctx.stairs.design.width;
    s.maxRiser = m_ctx.stairs.design.maxRiser;
    s.align = StairAlign(m_ctx.stairs.align);
    return s;
}

Vec3 StairTool::nextDir(const Vec3& towards) const {
    const Vec3 t = Vec3(towards.x(), towards.y(), 0.f).normalized();
    if (m_pts.size() < 2) return t;
    // After the first leg: straight on, or a square turn left or right.
    const Vec3 prev = Vec3(m_pts.back().x() - m_pts[m_pts.size() - 2].x(), m_pts.back().y() - m_pts[m_pts.size() - 2].y(), 0.f).normalized();
    Vec3 best = prev;
    for (const Vec3& c : {leftOf(prev), leftOf(prev) * -1.f})
        if (Vec3::dotProduct(c, t) > Vec3::dotProduct(best, t)) best = c;
    return best;
}

Str StairTool::layoutText() const {
    const StairPlan p = planStair(spec(false));
    if (!p.ok()) return Str(p.error);
    Str t = Str("%1 risers of %2").arg(p.risers).arg(lengthText(p.riser));
    for (size_t i = 0; i < p.flights.size(); ++i)
        t = t + (i == 0 ? Str(", ") : Str(" + ")) + Str("%1 treads of %2").arg(p.flights[i].treads).arg(lengthText(p.flights[i].tread));
    if (!p.landings.empty()) t = t + Str(", %1 landing%2").arg(int(p.landings.size())).arg(p.landings.size() > 1 ? "s" : "");
    t = t + Str(" (rise %1)").arg(lengthText(m_rise));
    if (p.tread() < m_ctx.stairs.minTread - 1e-4f)
        t = t + Str(". Treads under %1 are steep: make the flights longer.").arg(lengthText(m_ctx.stairs.minTread));
    return t;
}

void StairTool::track(const PointerEvent& ev) {
    if (m_stage == Stage::Path) {
        const Vec3 last = m_pts.back();
        m_topSnapped = false;
        m_inferred = -1;
        m_hasNext = false;
        m_hoverValid = false;
        // A point on something above the base (the upper floor's edge): the end of the path, and the rise.
        if (auto s = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
            const Vec3 d(s->p.x() - last.x(), s->p.y() - last.y(), 0.f);
            if (s->p.z() - m_pts[0].z() > 0.05f && d.length() > 0.05f) {
                m_dir = nextDir(d);
                const float len = Vec3::dotProduct(d, m_dir);
                if (len > 0.05f) {
                    m_next = last + m_dir * len;
                    m_hasNext = true;
                    m_rise = s->p.z() - m_pts[0].z();
                    m_topSnapped = true;
                    m_hover = s->p;
                    m_hoverKind = s->kind;
                    m_hoverValid = true;
                    m_ctx.status(layoutText() + Str(". Click to make the stair."));
                    return;
                }
            }
        }
        float t = 0.f;
        if (!rayPlane(ev.ray, last, Vec3(0, 0, 1), t) || t <= 0.f) return;
        Vec3 d = ev.ray.o + ev.ray.d * t - last;
        d = Vec3(d.x(), d.y(), 0.f);
        if (d.length() < 1e-4f) return;
        if (m_pts.size() == 1) {
            if (m_axis >= 0) {
                const Vec3 ax = m_axis == 0 ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
                d = ax * Vec3::dotProduct(d, ax);
            } else {  // close to red or green: snap to it
                const Vec3 n = d.normalized();
                if (std::fabs(n.x()) > 0.996f) m_inferred = 0, d = Vec3(d.x(), 0, 0);
                else if (std::fabs(n.y()) > 0.996f) m_inferred = 1, d = Vec3(0, d.y(), 0);
            }
            if (d.length() < 1e-4f) return;
        }
        m_dir = nextDir(d);
        const float len = snapLength(std::max(0.f, Vec3::dotProduct(d, m_dir)));
        if (len < 1e-4f) {
            m_ctx.status(m_pts.size() >= 2 ? Str("Click here to end the path, then set the height.")
                                           : Str("Move the way the stair goes up."));
            return;
        }
        m_next = last + m_dir * len;
        m_hasNext = true;
        m_ctx.status(Str("Leg %1. Click a corner (a landing goes there), a point on the upper floor, or the last point "
                         "again to end the path; or type the length.")
                         .arg(lengthText(len)));
        return;
    }
    if (m_stage == Stage::Rise) {
        const Vec3 top = m_pts.back();
        float rise = closestParamOnLine(ev.ray, top, Vec3(0, 0, 1));
        m_hoverValid = false;
        if (auto s = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {  // the height of a point
            if (s->p.z() - m_pts[0].z() > 0.05f) {
                rise = s->p.z() - m_pts[0].z();
                m_hover = s->p;
                m_hoverKind = s->kind;
                m_hoverValid = true;
            }
        } else {
            rise = snapLength(rise);
        }
        m_rise = std::max(0.f, rise);
        m_ctx.status(m_rise > 0.05f ? layoutText() + Str(". Click, or type the rise.")
                                    : Str("Move up to the height of the upper floor, or type the rise."));
        return;
    }
    m_hoverValid = pointAt(ev, m_hover, m_hoverKind);
}

void StairTool::mouseMove(const PointerEvent& ev) { track(ev); }

void StairTool::addPoint(const Vec3& p) {
    m_pts.push_back(Vec3(p.x(), p.y(), m_pts.empty() ? p.z() : m_pts[0].z()));
    m_hasNext = false;
    m_axis = -1;
    setValueBox("Length");  // also clears what was typed
}

void StairTool::finishPath() {
    if (m_pts.size() < 2) {
        m_ctx.status("Click where the stair goes first.");
        return;
    }
    StairSpec trial = spec(false);
    trial.rise = kPreviewRise;
    const StairPlan p = planStair(trial);
    if (!p.ok()) {
        m_ctx.status(Str(p.error));
        return;
    }
    m_stage = Stage::Rise;
    m_hasNext = false;
    m_rise = 0.f;
    setValueBox("Rise");
    m_ctx.status("Move up to the height of the upper floor and click, or type the rise (floor to floor).");
}

void StairTool::mousePress(const PointerEvent& ev) {
    if (m_stage == Stage::Base) {
        Vec3 p;
        SnapKind kind;
        if (!pointAt(ev, p, kind)) return;
        m_stage = Stage::Path;
        addPoint(p);
        m_ctx.status(Str("Stair %1 wide, the path %2. Click a corner for a landing, a point on the upper floor, or "
                         "where the last riser goes.")
                         .arg(lengthText(m_ctx.stairs.design.width), alignName(m_ctx.stairs.align)));
        return;
    }
    track(ev);
    if (m_stage == Stage::Path) {
        if (m_topSnapped) {
            addPoint(m_next);
            if (!build()) m_pts.pop_back();
            return;
        }
        if (!m_hasNext) {  // on the last point again: the path is done
            finishPath();
            return;
        }
        addPoint(m_next);
        StairSpec trial = spec(false);  // a corner that leaves no room for its landing is refused at once
        trial.rise = kPreviewRise;
        const StairPlan p = planStair(trial);
        if (!p.ok() && p.error.find("last flight") == std::string::npos) {
            m_pts.pop_back();
            m_ctx.status(Str(p.error));
        }
        return;
    }
    if (m_rise > 0.05f) build();
}

void StairTool::keyPress(int key) {
    if (key == Key::Control) {
        m_ctx.stairs.align = (m_ctx.stairs.align + 1) % 3;
        m_ctx.status(Str("The path runs %1 of the stair (walking up).").arg(alignName(m_ctx.stairs.align)));
        return;
    }
    if (m_stage != Stage::Path || m_pts.size() != 1) return;
    int axis = -1;
    if (key == Key::X || key == Key::Right) axis = 0;
    else if (key == Key::Y || key == Key::Left) axis = 1;
    else return;
    m_axis = m_axis == axis ? -1 : axis;
    m_ctx.status(m_axis < 0 ? "Direction free" : m_axis == 0 ? "Locked to red" : "Locked to green");
}

bool StairTool::parseSettings(const Str& text, bool apply) {
    StrList parts;
    for (const Str& p : text.split(",;"))
        if (!p.trimmed().empty()) parts.push_back(p.trimmed());
    if (parts.empty() || parts.size() > 2) return false;
    float w = 0.f, r = m_ctx.stairs.design.maxRiser;
    if (!parseTypedLength(parts[0], w) || w < 0.2f || w > 20.f) return false;
    if (parts.size() == 2 && (!parseTypedLength(parts[1], r) || r < 0.05f || r > 0.5f)) return false;
    if (apply) {
        m_ctx.stairs.design.width = w;
        m_ctx.stairs.design.maxRiser = r;
    }
    return true;
}

void StairTool::valueEdited(const Str& text) {
    float v = 0.f;
    if (m_stage == Stage::Base) {
        if (parseSettings(text, false)) m_ctx.status("Press Enter to use this width (and maximum riser).");
    } else if (parseTypedLength(text, v)) {
        m_ctx.status(Str("%1 %2: press Enter.").arg(m_stage == Stage::Path ? "Leg" : "Rise", lengthText(std::fabs(v))));
    }
}

bool StairTool::valueEntered(const Str& text) {
    if (m_stage == Stage::Base) {
        if (!parseSettings(text, true)) {
            m_ctx.status("Type the width (36, 1m), or the width and the maximum riser (36,7 1/2), then Enter.");
            return false;
        }
        setValueBox("Width");
        m_ctx.status(Str("Stairs %1 wide, risers up to %2. Click the bottom of the first riser.")
                         .arg(lengthText(m_ctx.stairs.design.width), lengthText(m_ctx.stairs.design.maxRiser)));
        return true;
    }
    if (m_stage == Stage::Path && text.trimmed().empty()) {  // Enter on an empty box ends the path
        finishPath();
        return true;
    }
    float v = 0.f;
    if (!parseTypedLength(text, v) || std::fabs(v) < 1e-3f) {
        m_ctx.status(m_stage == Stage::Path ? "Type the length of the next leg, or press Enter to end the path."
                                            : "Type the rise (floor to floor), then Enter.");
        return false;
    }
    if (m_stage == Stage::Path) {
        const Vec3 dir = m_hasNext || m_pts.size() >= 2 ? m_dir : (m_axis == 1 ? Vec3(0, 1, 0) : Vec3(1, 0, 0));
        addPoint(m_pts.back() + dir * std::fabs(v));
        m_ctx.status("Next corner, a point on the upper floor, or Enter to end the path.");
        return true;
    }
    m_rise = std::fabs(v);
    return build();
}

Color stairColor() { return kStairColor; }

std::string stairName(const StairPlan& p) {
    std::string name = "Stair " + std::to_string(p.risers) + "R " + formatSize(p.riser) + " x " + formatSize(p.tread());
    if (!p.landings.empty()) {
        const float c = p.flights.size() >= 2 ? Vec3::dotProduct(p.flights.front().dir, p.flights.back().dir) : 1.f;
        name += c < -0.5f ? " U" : std::fabs(c) < 0.5f ? " L" : " with landing";
    }
    return name;
}

std::vector<std::string> stairDesignSummary(const StairDesign& d, const StairDesignInfo& info, float minTread,
                                            std::vector<std::string>* warnings) {
    std::vector<std::string> lines, warn;
    if (!info.ok()) {
        lines.push_back(info.error);
        if (warnings) *warnings = warn;
        return lines;
    }
    const StairPlan& p = info.plan;
    lines.push_back(Str("%1 risers of %2 (floor to floor %3)").arg(p.risers).arg(Str(formatSize(p.riser)), lengthText(d.rise)));
    if (p.flights.size() == 1) {
        lines.push_back(Str("%1 treads of %2, run %3").arg(p.flights[0].treads).arg(Str(formatSize(p.flights[0].tread)),
                                                                                     lengthText(p.flights[0].run)));
    } else {
        lines.push_back(Str("Flight 1: %1 risers, %2 treads; flight 2: %3 risers, %4 treads; treads %5")
                            .arg(p.flights[0].treads + 1)
                            .arg(p.flights[0].treads)
                            .arg(p.flights[1].treads + 1)
                            .arg(p.flights[1].treads)
                            .arg(Str(formatSize(d.tread))));
        for (const StairLanding& l : p.landings) {
            const float a = (l.outline[1] - l.outline[0]).length(), b = (l.outline[3] - l.outline[0]).length();
            lines.push_back(Str("%1 landing %2 x %3, %4 up").arg(d.shape == StairShape::U ? "Half" : "Corner")
                                .arg(lengthText(a), lengthText(b), lengthText(l.top - p.floorZ)));
        }
    }
    lines.push_back(Str("Footprint %1 x %2").arg(lengthText(info.hi.x() - info.lo.x()), lengthText(info.hi.y() - info.lo.y())));
    if (p.tread() < minTread - 1e-4f)
        warn.push_back(Str("Treads under %1 are steep (residential codes ask for at least 10\").").arg(lengthText(minTread)));
    const float step = 2.f * p.riser + p.tread();  // the walking rule: 2 risers + 1 tread = 24 to 26 in
    if (step < 0.6096f - 1e-4f || step > 0.6604f + 1e-4f)
        warn.push_back(Str("2 risers + 1 tread = %1: comfortable stairs are between %2 and %3.")
                           .arg(lengthText(step), lengthText(0.6096f), lengthText(0.6604f)));
    if (d.width < 0.9144f - 1e-4f) warn.push_back(Str("Narrower than %1, the usual minimum width.").arg(lengthText(0.9144f)));
    if (warnings) *warnings = warn;
    return lines;
}

bool StairTool::build() {
    const StairSpec s = spec(false);
    const StairPlan p = planStair(s);
    Document part;
    if (!p.ok() || !buildStair(part, s, kStairColor)) {
        m_ctx.status(p.ok() ? Str("That stair cannot be built.") : Str(p.error));
        return false;
    }
    const Str layout = layoutText();
    Document& doc = m_ctx.doc;
    m_ctx.history.record(doc);
    const int g = doc.insertDocument(part, Vec3(0, 0, 0), 0);
    doc.setGroupName(g, stairName(p));
    doc.setGroupLayer(g, layerNamed(doc, "Stairs"));
    reset();
    m_ctx.status(Str("Stair made: %1").arg(layout));
    return true;
}

void StairTool::cancel() {
    const bool busy = m_stage != Stage::Base;
    reset();
    m_hoverValid = false;
    if (busy) m_ctx.status("Stair cancelled.");
}

void StairTool::paintOverlay(Overlay& out) const {
    if (m_hoverValid && hasMarker(m_hoverKind)) {
        out.addMarker(m_hover, snapColor(m_hoverKind));
        if (m_stage == Stage::Base) out.addLabel(m_hover, snapName(m_hoverKind));
    }
    if (m_stage == Stage::Base) return;
    for (const Vec3& p : m_pts) out.addMarker(p, colors::kSnap);
    for (size_t i = 1; i < m_pts.size(); ++i) out.addLine(m_pts[i - 1], m_pts[i], kPreview);
    if (m_stage == Stage::Path && m_hasNext) {
        const int axis = m_pts.size() == 1 ? (m_axis >= 0 ? m_axis : m_inferred) : -1;
        out.addLine(m_pts.back(), m_next, axis == 0 ? colors::kAxisX : axis == 1 ? colors::kAxisY : kPreview);
        if (!m_topSnapped) out.addLabel((m_pts.back() + m_next) * 0.5f, lengthText((m_next - m_pts.back()).length()));
    }
    const bool full = m_stage == Stage::Rise || m_topSnapped;
    StairSpec s = spec(m_stage == Stage::Path);
    if (s.path.size() < 2) return;
    if (!full || m_rise < 1e-3f) {  // the footprint: flights and landings on the floor
        s.rise = kPreviewRise;
        const StairPlan p = planStair(s);
        if (!p.ok()) return;
        const float w = s.width;
        for (const StairFlight& f : p.flights) {
            const Vec3 a = Vec3(f.start.x(), f.start.y(), p.floorZ), l = leftOf(f.dir) * (w / 2), e = f.dir * f.run;
            out.addLoop({a - l, a - l + e, a + l + e, a + l}, kFootprint);
        }
        for (const StairLanding& l : p.landings) out.addLoop(l.outline, kFootprint);
        return;
    }
    // The stair as it will be made, and the floor-to-floor height.
    Document ghost;
    if (!buildStair(ghost, s, kStairColor)) return;
    for (const Edge& e : ghost.edges()) out.addLine(e.a, e.b, kPreview);
    const Vec3 end = s.path.back();
    const Vec3 top = end + Vec3(0, 0, m_rise);
    out.addLine(end, top, colors::kAxisZ);
    out.addMarker(top, colors::kSnap);
    const StairPlan p = planStair(s);
    if (p.ok()) out.addLabel(top, Str("%1 risers x %2").arg(p.risers).arg(lengthText(p.riser)));
}
