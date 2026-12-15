#include "tools/TapeMeasureTool.h"

#include "tools/Inference.h"

#include <cmath>

namespace {
// A marker is drawn for real features and for the on-edge point, but not for a plain ground hit.
bool hasMarker(SnapKind k) { return isFeature(k) || k == SnapKind::OnEdge || k == SnapKind::OnGuide; }
}  // namespace

Str TapeMeasureTool::hint() const {
    return m_guideMode ? "Tape Measure (+ guide): click a start point, then where the guide point goes, or type a distance + Enter. Then type the real length + Enter to resize. "
                         "Tap Shift to freeze/release the direction. Ctrl: measure only. Esc clears."
                       : "Tape Measure (measure only): click two points to measure, then type the real length + Enter to resize. Tap Shift to freeze/release the direction. Ctrl: make guide points again. Esc clears.";
}

// Snap feature if one is near the cursor (any height), else the point sliding along the nearest guide or edge,
// else the point on the surface under the cursor, else the exact ray hit on the horizontal plane at `planeZ`.
bool TapeMeasureTool::pointAt(const PointerEvent& ev, float planeZ, Vec3& out, SnapKind& kind) const {
    constexpr float kTolerancePx = 12.f;
    if (auto s = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = s->p;
        kind = s->kind;
        return true;
    }
    if (auto g = pickPointOnGuide(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = *g;
        kind = SnapKind::OnGuide;
        return true;
    }
    if (auto e = pickPointOnEdge(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = *e;
        kind = SnapKind::OnEdge;
        return true;
    }
    // A surface under the cursor: the point on it (a guide point clicked on a box top lands on the top).
    const FaceHit f = pickFace(m_ctx.doc, ev.ray);
    if (f.valid()) {
        out = ev.ray.o + ev.ray.d * f.t;
        kind = SnapKind::OnFace;
        return true;
    }
    float t = 0.f;
    if (!rayPlane(ev.ray, Vec3(0, 0, planeZ), Vec3(0, 0, 1), t) || t > 5000.f) return false;
    out = ev.ray.o + ev.ray.d * t;
    kind = SnapKind::None;
    return true;
}

Vec3 TapeMeasureTool::endFor(const Vec3& cursor) const {
    Vec3 d = cursor - m_a;
    if (m_dirLocked) {
        d = m_lockDir * Vec3::dotProduct(d, m_lockDir);
    } else if (m_axis >= 0) {
        Vec3 ax(0, 0, 0);
        ax[m_axis] = 1.f;
        d = ax * Vec3::dotProduct(d, ax);
    }
    if (!m_hasTyped) return m_a + d;
    if (m_typedLen < 1e-6f) return m_a;
    if (d.length() < 1e-6f) {
        if (m_dirLocked) d = m_lockDir;
        else d = m_axis >= 0 ? Vec3(m_axis == 0, m_axis == 1, m_axis == 2) : Vec3(1, 0, 0);
    }
    return m_a + d.normalized() * m_typedLen;
}

int TapeMeasureTool::edgeThrough(const Vec3& p) const {
    const auto& edges = m_ctx.doc.edges();
    for (size_t i = 0; i < edges.size(); ++i) {
        const Edge& e = edges[i];
        if (!m_ctx.doc.canPick(e)) continue;
        const Vec3 v = e.b - e.a;
        const float len2 = v.lengthSquared();
        if (len2 < 1e-12f) continue;
        const float s = Vec3::dotProduct(p - e.a, v) / len2;
        if (s < -1e-4f || s > 1.f + 1e-4f) continue;
        if ((e.a + v * s - p).length() < 1e-3f) return int(i);
    }
    return -1;
}

Str TapeMeasureTool::describe() const {
    const Vec3 d = m_b - m_a;
    return Str("Distance: %1   (dx %2, dy %3, dz %4)")
        .arg(lengthText(d.length()), lengthText(d.x()), lengthText(d.y()), lengthText(d.z()));
}

void TapeMeasureTool::finish(const Vec3& end, SnapKind kind) {
    m_b = end;
    m_kindB = kind;
    m_stage = Stage::Done;
    m_placed = m_guideMode;
    m_guidesBefore = m_ctx.doc.guides().size();
    m_pointsBefore = m_ctx.doc.guidePoints().size();
    const bool canResize = (end - m_a).length() > 1e-6f;
    setValueBox(canResize ? "Length" : "");  // typing the real length now resizes
    const Str resizeHint = canResize ? Str("   Type the real length + Enter to resize.") : Str();
    if (!m_guideMode) {
        m_ctx.status(describe() + resizeHint);
        return;
    }
    const float len = (end - m_a).length();
    // No dashed line when the point is the start itself, or when both points lie on one edge (SketchUp's way of
    // dropping a lone guide point on an edge).
    const int ea = edgeThrough(m_a);
    const bool sameEdge = ea >= 0 && ea == edgeThrough(end);
    const bool lone = len < 1e-3f || sameEdge;
    m_ctx.history.record(m_ctx.doc);
    m_ctx.doc.addGuidePoint(lone && len < 1e-3f ? m_a : end);
    if (!lone) m_ctx.doc.addGuide(m_a, end, /*infinite=*/false);
    m_ctx.status(len < 1e-3f ? Str("Guide point placed")
                             : Str("Guide point placed %1 from the start%2.   %3")
                                   .arg(lengthText(len))
                                   .arg(lone ? " (no guide line: both points are on one edge)" : "")
                                   .arg(describe()) +
                             resizeHint);
}

bool TapeMeasureTool::resize(float wanted) {
    Document& doc = m_ctx.doc;
    const Vec3 d = m_b - m_a;
    const float measured = d.length();
    if (measured < 1e-6f) {
        m_ctx.status("Nothing was measured: click two different points first.");
        return false;
    }
    if (!(wanted > 1e-6f)) {
        m_ctx.status("The new length must be more than 0.");
        return false;
    }
    const float k = wanted / measured;
    enum class Scope { Group, Selection, Model };
    const Scope scope = doc.context() >= 0 ? Scope::Group : doc.hasSelection() ? Scope::Selection : Scope::Model;
    const Str what = scope == Scope::Group       ? Str("Resize the group being edited?")
                     : scope == Scope::Selection ? Str("Resize the selected objects?")
                                                 : Str("Resize the model?");
    const Str question = Str("%1\n\nThe measured length %2 becomes %3 (scale %4).")
                             .arg(what)
                             .arg(lengthText(measured))
                             .arg(lengthText(wanted))
                             .arg(Str::number(double(k), 'g', 5));
    if (!ask(question)) {
        m_ctx.status("Not resized.");
        return true;
    }
    m_ctx.history.record(doc);
    if (m_placed) {  // the guide this measurement left is not wanted once the model is resized
        if (doc.guides().size() == m_guidesBefore + 1) doc.eraseGuide(int(m_guidesBefore));
        if (doc.guidePoints().size() == m_pointsBefore + 1) doc.eraseGuidePoint(int(m_pointsBefore));
        m_placed = false;
    }
    const Vec3 pivot = m_a;
    auto map = [&](const Vec3& p) { return pivot + (p - pivot) * k; };
    switch (scope) {
    case Scope::Group:
        doc.selectAll();  // everything in the open group
        doc.transformSelected(map, false);
        doc.clearSelection();
        break;
    case Scope::Selection:
        doc.transformSelected(map, false);
        break;
    case Scope::Model:
        doc.scaleModel(pivot, k);
        break;
    }
    m_b = m_a + d * k;
    m_kindB = SnapKind::None;
    setValueBox("Length");  // another try (a second length to check) works the same way
    m_ctx.status(Str("Resized %1 by %2: the measured length is now %3.")
                     .arg(scope == Scope::Group ? "the group" : scope == Scope::Selection ? "the selection" : "the model")
                     .arg(Str::number(double(k), 'g', 5))
                     .arg(lengthText(wanted)));
    return true;
}

void TapeMeasureTool::mousePress(const PointerEvent& ev) {
    Vec3 p;
    SnapKind k;
    if (m_stage == Stage::Measuring) {
        if (!pointAt(ev, m_a.z(), p, k)) return;
        finish(endFor(p), k);
        return;
    }
    // Idle, or a finished measurement: start a new one.
    if (!pointAt(ev, 0.f, p, k)) return;
    m_a = m_b = p;
    m_kindA = k;
    m_kindB = SnapKind::None;
    m_axis = -1;
    m_dirLocked = false;
    m_hasTyped = false;
    m_stage = Stage::Measuring;
    if (m_guideMode) {
        setValueBox("Distance");
        m_ctx.status("Tape Measure: click where the guide point goes, or type a distance and press Enter (0 marks the start).");
    } else {
        setValueBox("");  // the Length box of the measurement before
        m_ctx.status("Tape Measure: click the second point.");
    }
}

void TapeMeasureTool::mouseMove(const PointerEvent& ev) {
    // While measuring, the second point lives on the plane through the first one.
    const float z = (m_stage == Stage::Measuring) ? m_a.z() : 0.f;
    m_hoverValid = pointAt(ev, z, m_hover, m_hoverKind);
    if (!m_hoverValid) return;
    if (m_stage == Stage::Measuring) {
        m_b = endFor(m_hover);
        m_kindB = m_hasTyped ? SnapKind::None : m_hoverKind;
        if (!m_hasTyped) m_ctx.status(describe());
    } else if (hasMarker(m_hoverKind)) {
        m_ctx.status(snapName(m_hoverKind));
    }
}

void TapeMeasureTool::keyPress(int key) {
    if (key == Key::Control) {
        m_guideMode = !m_guideMode;
        if (m_stage == Stage::Measuring) setValueBox(m_guideMode ? "Distance" : "");
        m_ctx.status(m_guideMode ? "Guide mode on (+): the second click leaves a guide point" : "Guide mode off: the tape only measures");
        return;
    }
    if (m_stage != Stage::Measuring) return;
    if (key == Key::Shift) {
        if (m_dirLocked) {
            m_dirLocked = false;
            m_ctx.status("Direction released");
        } else if ((m_b - m_a).length() > 1e-3f) {
            m_lockDir = (m_b - m_a).normalized();
            m_dirLocked = true;
            m_axis = -1;
            m_ctx.status("Direction frozen (tap Shift to release)");
        }
        if (m_hoverValid) m_b = endFor(m_hover);
        return;
    }
    int axis = -1;
    if (key == Key::X || key == Key::Right) axis = 0;
    else if (key == Key::Y || key == Key::Left) axis = 1;
    else if (key == Key::Z || key == Key::Up) axis = 2;
    else return;
    m_dirLocked = false;
    m_axis = (m_axis == axis) ? -1 : axis;
    if (m_hoverValid) m_b = endFor(m_hover);
    m_ctx.status(m_axis < 0 ? "Axis lock off" : Str("Locked to the %1 axis").arg(m_axis == 0 ? "red" : m_axis == 1 ? "green" : "blue"));
}

void TapeMeasureTool::valueEdited(const Str& text) {
    if (m_stage != Stage::Measuring || !m_guideMode) return;
    float v = 0.f;
    m_hasTyped = parseTypedLength(text, v);
    if (!m_hasTyped) return;
    m_typedLen = std::fabs(v);
    m_b = endFor(m_hoverValid ? m_hover : m_b);
    m_kindB = SnapKind::None;
    m_ctx.status(Str("Distance: %1 (typed). Press Enter to place the guide point.").arg(lengthText(m_typedLen)));
}

bool TapeMeasureTool::valueEntered(const Str& text) {
    float v = 0.f;
    if (m_stage == Stage::Done) {
        if (!parseTypedLength(text, v)) {
            m_ctx.status("Type the real length of what you measured, for example 5m, 12' 6\" or 380cm.");
            return false;
        }
        return resize(std::fabs(v));
    }
    if (m_stage != Stage::Measuring || !m_guideMode || !parseTypedLength(text, v)) {
        m_ctx.status("Type a distance, for example 2, 50cm, 1/2\" or 3'.");
        return false;
    }
    m_typedLen = std::fabs(v);
    m_hasTyped = true;
    finish(endFor(m_hoverValid ? m_hover : m_b), SnapKind::None);
    return true;
}

void TapeMeasureTool::cancel() {
    if (m_stage != Stage::Idle) setValueBox("");
    m_stage = Stage::Idle;
    m_hoverValid = false;
    m_axis = -1;
    m_dirLocked = false;
    m_hasTyped = false;
}

void TapeMeasureTool::paintOverlay(Overlay& out) const {
    // The point under the cursor with its name (and a "+" in guide mode), before the first click and after a finish.
    if (m_hoverValid && m_stage != Stage::Measuring) {
        if (hasMarker(m_hoverKind)) {
            out.addMarker(m_hover, snapColor(m_hoverKind));
            out.addLabel(m_hover, m_guideMode ? Str("+ ") + snapName(m_hoverKind) : snapName(m_hoverKind));
        } else if (m_guideMode) {
            out.addLabel(m_hover, "+");
        }
    }
    if (m_stage == Stage::Idle) return;
    if (m_stage == Stage::Done && m_placed) {  // the new guide point and dashed line show the result themselves
        if ((m_b - m_a).length() > 1e-3f) out.addLabel((m_a + m_b) * 0.5f, lengthText((m_b - m_a).length()));
        return;
    }

    Vec4 lineColor = colors::kSnapCenter;
    if (m_stage == Stage::Measuring && m_dirLocked)
        lineColor = Vec4(0.85f, 0.2f, 0.85f, 1.f);
    else if (m_stage == Stage::Measuring && m_axis >= 0)
        lineColor = m_axis == 0 ? Vec4(0.85f, 0.1f, 0.1f, 1.f) : m_axis == 1 ? Vec4(0.1f, 0.6f, 0.1f, 1.f) : Vec4(0.1f, 0.2f, 0.9f, 1.f);
    out.addLine(m_a, m_b, lineColor);
    out.addMarker(m_a, hasMarker(m_kindA) ? snapColor(m_kindA) : colors::kSnapCenter);
    out.addMarker(m_b, hasMarker(m_kindB) ? snapColor(m_kindB) : colors::kSnapCenter);
    out.addLabel((m_a + m_b) * 0.5f, lengthText((m_b - m_a).length()));
    if (m_stage == Stage::Measuring && hasMarker(m_kindB))
        out.addLabel(m_b, m_guideMode ? Str("+ ") + snapName(m_kindB) : snapName(m_kindB));
}
