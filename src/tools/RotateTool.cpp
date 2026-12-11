#include "tools/RotateTool.h"

#include "core/Picking.h"

#include <algorithm>
#include <cmath>

namespace {
// "45", "-30.5", "45\u00b0", "12,5" and "90 deg" are all fine.
bool parseAngle(Str text, float& out) {
    text.remove("\xC2\xB0");  // degree sign (UTF-8)
    text.removeNoCase("deg");
    text.replace(',', '.');
    text = text.trimmed();
    if (text.isEmpty()) return false;
    bool ok = false;
    const float v = text.toFloat(&ok);
    if (!ok || !std::isfinite(v)) return false;
    out = v;
    return true;
}

Str degrees(float v) { return Str::number(double(v), 'f', 1) + "\xC2\xB0"; }
}  // namespace

Vec4 RotateTool::axisColor() const {
    if (m_mode == 0) return colors::kAxisX;
    if (m_mode == 1) return colors::kAxisY;
    if (m_mode == 2) return colors::kAxisZ;
    return colors::kSnapCenter;  // an axis line picked with two points
}

// The cursor as a point on the plane through the pivot, perpendicular to the axis.
// Around an axis only the direction from the pivot matters, so a snap feature
// anywhere in space is accepted and projected onto that plane.
bool RotateTool::cursorOnRotationPlane(const PointerEvent& ev, Vec3& out, Vec3& marker,
                                       SnapKind& kind) const {
    auto project = [&](const Vec3& p) {
        return p - m_axis * Vec3::dotProduct(p - m_pivot, m_axis);
    };

    // Once the angle is being set the selection's own features are about to move: skip them.
    const bool skipSelected = (m_stage == Stage::Angle);
    if (auto s = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, 10.f, {}, skipSelected)) {
        out = project(s->p);
        marker = s->p;
        kind = s->kind;
        return true;
    }
    float t = 0.f;
    if (!rayPlane(ev.ray, m_pivot, m_axis, t) || t > 5000.f) return false;
    out = ev.ray.o + ev.ray.d * t;
    marker = out;
    kind = SnapKind::None;
    return true;
}

// Signed angle (degrees) from the reference direction to the cursor direction.
float RotateTool::angleTo(const Vec3& cursor, bool freeAngle) const {
    const Vec3 r0 = m_ref - m_pivot;
    const Vec3 c = cursor - m_pivot;
    if (c.length() < 1e-3f) return m_angle;  // cursor on the axis: direction undefined, keep the last angle
    float deg = std::atan2(Vec3::dotProduct(m_axis, Vec3::crossProduct(r0, c)),
                           Vec3::dotProduct(r0, c)) *
                57.29577951308232f;
    if (!freeAngle) deg = snapValue(deg, 5.f);
    return deg;
}

void RotateTool::setWorldAxis(int axis) {
    m_mode = axis;
    if (axis >= 0) {
        m_axis = Vec3(0, 0, 0);
        m_axis[axis] = 1.f;
    }
}

// The angle value box is only useful once the axis is known: Ref and Angle stages.
void RotateTool::setStage(Stage s) {
    const bool wantsBox = (s == Stage::Ref || s == Stage::Angle);
    const bool hadBox = (m_stage == Stage::Ref || m_stage == Stage::Angle);
    m_stage = s;
    if (wantsBox && !hadBox) {
        m_hasTyped = false;
        setValueBox("Angle");
    } else if (!wantsBox && hadBox) {
        m_hasTyped = false;
        setValueBox("");
    }
}

void RotateTool::finish() {
    if (m_autoSelected) m_ctx.doc.clearSelection();
    m_autoSelected = false;
    setStage(Stage::Idle);
    m_angle = 0.f;
    m_cursorKind = SnapKind::None;
}

void RotateTool::commit(float deg) {
    if (std::fabs(deg) < 0.01f) {  // no turn: leave everything as it was
        finish();
        return;
    }

    if (m_autoSelected) {
        // Undo should not bring back a selection the user never made.
        Document before = m_ctx.doc;
        before.clearSelection();
        m_ctx.history.record(before);
    } else {
        m_ctx.history.record(m_ctx.doc);
    }
    m_ctx.doc.rotateSelected(m_pivot, m_axis, deg);
    m_ctx.status(Str("Rotated %1").arg(degrees(deg)));
    finish();
}

void RotateTool::valueEdited(const Str& text) {
    if (m_stage != Stage::Ref && m_stage != Stage::Angle) return;
    float v = 0.f;
    m_hasTyped = parseAngle(text, v);  // empty or unreadable text hands control back to the mouse
    if (m_hasTyped) {
        m_typedAngle = m_angle = v;
        m_ctx.status(Str("Rotate angle: %1 (typed). Press Enter or click to apply.").arg(degrees(v)));
    }
}

bool RotateTool::valueEntered(const Str& text) {
    if (m_stage != Stage::Ref && m_stage != Stage::Angle) return false;
    float v = 0.f;
    if (!parseAngle(text, v)) {
        m_ctx.status("Type the angle in degrees, for example 45 or -30.");
        return false;
    }
    commit(v);
    return true;
}

void RotateTool::mousePress(const PointerEvent& ev) {
    // --- 1. the pivot (first axis point), selecting the clicked object if nothing is selected
    if (m_stage == Stage::Idle) {
        m_autoSelected = false;
        if (!m_ctx.doc.hasSelection()) {
            const Pick p = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
            if (p.kind == Pick::Kind::None) {
                m_ctx.status("Rotate: select something first, or click an object.");
                return;
            }
            if (p.kind == Pick::Kind::Edge) m_ctx.doc.selectEdge(p.index, false);
            else m_ctx.doc.selectFace(p.index, false);
            m_autoSelected = true;
        }

        const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(0.f), false);
        if (!s.valid) {
            finish();
            return;
        }
        m_pivot = m_cursor = m_axisEnd = s.point;
        m_cursorKind = SnapKind::None;

        if (m_mode < 0) {
            setStage(Stage::AxisEnd);
            m_ctx.status("Rotate: click a second point to define the axis line (or press X / Y / Z).");
        } else {
            setWorldAxis(m_mode);
            setStage(Stage::Ref);
            m_ctx.status("Rotate: click a reference direction, or type an exact angle.");
        }
        return;
    }

    // --- 2. the second axis point (two-point mode)
    if (m_stage == Stage::AxisEnd) {
        const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_pivot.z()), false);
        if (!s.valid || (s.point - m_pivot).length() < 1e-3f) return;  // the axis needs a direction
        m_axisEnd = s.point;
        m_axis = (m_axisEnd - m_pivot).normalized();
        m_cursor = m_pivot;
        m_cursorKind = SnapKind::None;
        setStage(Stage::Ref);
        m_ctx.status("Rotate: click a reference direction, or type an exact angle.");
        return;
    }

    // A typed angle wins over any click: apply it exactly.
    if (m_hasTyped && (m_stage == Stage::Ref || m_stage == Stage::Angle)) {
        commit(m_typedAngle);
        return;
    }

    Vec3 pt, marker;
    SnapKind kind;
    if (!cursorOnRotationPlane(ev, pt, marker, kind)) return;

    // --- 3. the reference direction (zero angle)
    if (m_stage == Stage::Ref) {
        if ((pt - m_pivot).length() < 1e-3f) return;  // the reference needs a direction
        m_ref = m_cursor = pt;
        m_angle = 0.f;
        setStage(Stage::Angle);
        return;
    }

    // --- 4. the new angle: commit
    commit(angleTo(pt, ev.modifiers.testFlag(Mod::Shift)));
}

void RotateTool::mouseMove(const PointerEvent& ev) {
    if (m_stage == Stage::Idle) {
        m_hover = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(0.f), false);
        if (isFeature(m_hover.kind)) m_ctx.status(snapName(m_hover.kind));
        return;
    }

    if (m_stage == Stage::AxisEnd) {
        const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_pivot.z()), false);
        if (!s.valid) return;
        m_cursor = m_marker = s.point;
        m_cursorKind = s.kind;
        return;
    }

    Vec3 pt, marker;
    SnapKind kind;
    if (!cursorOnRotationPlane(ev, pt, marker, kind)) return;
    m_cursor = pt;
    m_marker = marker;
    m_cursorKind = kind;

    if (m_stage == Stage::Angle && !m_hasTyped) {
        m_angle = angleTo(pt, ev.modifiers.testFlag(Mod::Shift));
        m_ctx.status(Str("Rotate angle: %1").arg(degrees(m_angle)));
    }
}

void RotateTool::keyPress(int key) {
    int axis = -1;
    if (key == Key::X || key == Key::Right) axis = 0;  // arrows: SketchUp's axis-lock keys
    else if (key == Key::Y || key == Key::Left) axis = 1;
    else if (key == Key::Z || key == Key::Up) axis = 2;
    else return;

    if (m_stage == Stage::Angle) {
        m_ctx.status("The axis can only change before the reference direction is clicked. Esc to start over.");
        return;
    }

    // Pressing the active key again goes back to the two-point axis.
    const int next = (m_mode == axis) ? -1 : axis;
    setWorldAxis(next);

    if (next < 0) {
        if (m_stage == Stage::Ref) setStage(Stage::AxisEnd);  // need the second point again
        m_ctx.status("Rotation axis: two points (click the second point).");
    } else {
        if (m_stage == Stage::AxisEnd) setStage(Stage::Ref);
        static const char* names[] = {"X (red)", "Y (green)", "Z (blue)"};
        m_ctx.status(Str("Rotation axis: %1 axis through the pivot").arg(names[next]));
    }
}

void RotateTool::cancel() {
    finish();
    m_hover = {};
}

void RotateTool::paintOverlay(Overlay& out) const {
    if (m_stage == Stage::Idle) {
        if (m_hover.valid && isFeature(m_hover.kind)) out.addMarker(m_hover.point, snapColor(m_hover.kind));
        return;
    }

    out.addMarker(m_pivot, colors::kSnap);

    if (m_stage == Stage::AxisEnd) {  // rubber-band for the axis line
        out.addLine(m_pivot, m_cursor, axisColor());
        if (isFeature(m_cursorKind)) out.addMarker(m_cursor, snapColor(m_cursorKind));
        return;
    }

    // The axis line, extended past both ends so it is clear what is being turned about.
    if (m_mode < 0) {
        const float len = (m_axisEnd - m_pivot).length();
        out.addLine(m_pivot - m_axis * (len * 0.5f), m_axisEnd + m_axis * (len * 0.5f), axisColor());
        out.addMarker(m_axisEnd, colors::kSnap);
    } else {
        out.addLine(m_pivot - m_axis * 2.f, m_pivot + m_axis * 2.f, axisColor());
    }
    if (isFeature(m_cursorKind)) out.addMarker(m_marker, snapColor(m_cursorKind));

    if (m_stage == Stage::Ref && !m_hasTyped) {
        out.addLine(m_pivot, m_cursor, Vec4(0.6f, 0.6f, 0.6f, 1.f));
        return;
    }

    if (m_stage == Stage::Angle) {
        out.addLine(m_pivot, m_ref, Vec4(0.6f, 0.6f, 0.6f, 1.f));  // zero angle, in grey
        out.addLine(m_pivot, m_cursor, colors::kPreview);               // current direction

        // A small arc from the reference direction to the current angle.
        const Vec3 r0 = m_ref - m_pivot;
        const int steps = std::max(1, int(std::ceil(std::fabs(m_angle) / 5.f)));
        Vec3 prev = m_ref;
        for (int i = 1; i <= steps; ++i) {
            const float a = m_angle * 0.01745329251994329577f * float(i) / float(steps);
            const Vec3 p = rotatePoint(m_pivot + r0, m_pivot, m_axis, a);
            out.addLine(prev, p, colors::kPreview);
            prev = p;
        }
    }

    if (showsPreview()) {
        // Preview: the selection drawn at its new angle. The model only changes on commit.
        const float rad = m_angle * 0.01745329251994329577f;
        for (const Edge& e : m_ctx.doc.edges())
            if (e.selected)
                out.addLine(rotatePoint(e.a, m_pivot, m_axis, rad), rotatePoint(e.b, m_pivot, m_axis, rad),
                            colors::kPreview);
        for (const GuidePoint& g : m_ctx.doc.guidePoints())
            if (g.selected) out.addMarker(rotatePoint(g.p, m_pivot, m_axis, rad), colors::kPreview);
        for (const Face& f : m_ctx.doc.faces()) {
            if (!f.selected) continue;
            std::vector<Vec3> turned;
            turned.reserve(f.verts.size());
            for (const Vec3& v : f.verts) turned.push_back(rotatePoint(v, m_pivot, m_axis, rad));
            out.addLoop(turned, colors::kPreview);
        }

        // The angle as text next to the cursor (next to the pivot while only a typed value exists).
        out.addLabel(m_stage == Stage::Angle ? m_cursor : m_pivot,
                     m_hasTyped ? degrees(m_angle) + Str(" (typed)") : degrees(m_angle));
    }
}
