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

const Vec4 kFaceAxis{0.60f, 0.25f, 0.80f, 1.f};  // purple: the axis is a surface's normal

// Any unit direction square to `axis` (horizontal when it can be).
Vec3 perpendicularTo(const Vec3& axis) { return DrawPlane::fromNormal(Vec3(0, 0, 0), axis).u; }

// A surface's zero line: its longest edge, made exactly square to the normal.
Vec3 faceZero(const Face& f, const Vec3& n) {
    Vec3 best;
    float bestLen = 0.f;
    for (size_t i = 0; i < f.verts.size(); ++i) {
        const Vec3 e = f.verts[(i + 1) % f.verts.size()] - f.verts[i];
        if (e.length() > bestLen) {
            bestLen = e.length();
            best = e;
        }
    }
    const Vec3 u = best - n * Vec3::dotProduct(best, n);
    return u.length() > 1e-6f ? u.normalized() : perpendicularTo(n);
}

// The surface a first click turns about: the surface under the cursor when the click lands on it, or on a point
// along one of its edges (a 2x4's face is only a few pixels wide, so the edge snap usually wins). End points,
// midpoints and centers keep the two-point axis: they are how an edge is picked as the axis line. -1 = none.
int pivotFace(const Document& doc, const PointerEvent& ev, const SnapResult& s) {
    if (s.kind == SnapKind::OnFace) return s.faceIndex;
    if (s.kind != SnapKind::OnEdge) return -1;
    const FaceHit fh = pickFace(doc, ev.ray);
    if (!fh.valid()) return -1;
    const Face& f = doc.faces()[size_t(fh.index)];
    if (!f.pickable() || f.verts.empty()) return -1;
    return std::fabs(Vec3::dotProduct(s.point - f.verts[0], f.normal())) < 1e-3f ? fh.index : -1;
}

// A protractor: a circle square to `n` around `c`, ticks every 15 degrees (longer every 90), the zero line `u`
// across it, and a short stub along the axis so it is clear which way it faces.
void addProtractor(Overlay& out, const Vec3& c, const Vec3& n, const Vec3& u, float r, const Vec4& color) {
    const Vec3 v = Vec3::crossProduct(n, u);
    const Vec4 faint(color.x(), color.y(), color.z(), 0.45f);
    constexpr int kSeg = 72;
    Vec3 prev = c + u * r;
    for (int i = 1; i <= kSeg; ++i) {
        const float a = 6.28318530718f * float(i) / float(kSeg);
        const Vec3 p = c + (u * std::cos(a) + v * std::sin(a)) * r;
        out.addLine(prev, p, color);
        prev = p;
    }
    for (int d = 0; d < 360; d += 15) {
        const float a = float(d) * 0.01745329251994329577f;
        const Vec3 dir = u * std::cos(a) + v * std::sin(a);
        out.addLine(c + dir * (r * (d % 90 == 0 ? 0.75f : 0.88f)), c + dir * r, color);
    }
    out.addLine(c - u * (r * 1.15f), c + u * (r * 1.15f), color);  // zero line (the surface's own direction)
    out.addLine(c - v * r, c + v * r, faint);
    out.addLine(c, c + n * (r * 0.5f), color);                     // the axis
}
}  // namespace

Vec4 RotateTool::axisColor() const {
    if (m_face >= 0) return kFaceAxis;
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
    m_usingLocal = false;
    if (axis >= 0) {
        m_face = -1;
        m_axis = Vec3(0, 0, 0);
        m_axis[axis] = 1.f;
        m_zero = Vec3(0, 0, 0);
        m_zero[(axis + 1) % 3] = 1.f;
    }
}

float RotateTool::screenRadius(const PointerEvent& ev, const Vec3& at) {
    constexpr float kPx = 50.f;
    if (ev.ray.orthoPixel > 0.f) return kPx * ev.ray.orthoPixel;
    return kPx * ev.pixelScale * std::max(1e-3f, (at - ev.ray.o).length());
}

Vec3 RotateTool::snapReference(const Vec3& p) const {
    const Vec3 d = p - m_pivot;
    const float len = d.length();
    if (len < 1e-6f) return p;
    const Vec3 v = Vec3::crossProduct(m_axis, m_zero);
    float a = std::atan2(Vec3::dotProduct(d, v), Vec3::dotProduct(d, m_zero)) * 57.29577951308232f;
    a = snapValue(a, 15.f) * 0.01745329251994329577f;
    return m_pivot + (m_zero * std::cos(a) + v * std::sin(a)) * len;
}

bool RotateTool::applyAxisMode() {
    setWorldAxis(m_mode);
    Vec3 axes[3];
    if (m_mode >= 0 && m_local && m_ctx.doc.selectionAxes(axes)) {
        m_axis = axes[m_mode];
        m_zero = axes[(m_mode + 1) % 3];
        m_usingLocal = true;
    }
    return m_usingLocal;
}

Str RotateTool::axisLabel() const {
    return Str(m_usingLocal ? "local %1" : "%1").arg(axisName(m_mode));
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
    m_face = -1;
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
        m_radius = screenRadius(ev, m_pivot);

        const int face = (m_mode < 0) ? pivotFace(m_ctx.doc, ev, s) : -1;
        if (face >= 0) {
            // Clicked on a surface: turn about its normal through the clicked point.
            m_face = face;
            m_axis = m_ctx.doc.faces()[size_t(face)].normal();
            m_zero = faceZero(m_ctx.doc.faces()[size_t(m_face)], m_axis);
            setStage(Stage::Ref);
            m_ctx.status("Rotate about the surface's own axis: click a reference direction, or type an exact angle "
                         "(X / Y / Z for another axis).");
        } else if (m_mode < 0) {
            setStage(Stage::AxisEnd);
            m_ctx.status("Rotate: click a second point to define the axis line (or press X / Y / Z).");
        } else {
            applyAxisMode();  // the selection is known now (it may have just been picked)
            setStage(Stage::Ref);
            m_ctx.status(Str("Rotate about the %1 axis: click a reference direction, or type an exact angle.")
                             .arg(axisLabel()));
        }
        return;
    }

    // --- 2. the second axis point (two-point mode)
    if (m_stage == Stage::AxisEnd) {
        const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_pivot.z()), false);
        if (!s.valid || (s.point - m_pivot).length() < 1e-3f) return;  // the axis needs a direction
        m_axisEnd = s.point;
        m_axis = (m_axisEnd - m_pivot).normalized();
        m_zero = perpendicularTo(m_axis);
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
        if (kind == SnapKind::None && !ev.modifiers.testFlag(Mod::Shift)) pt = snapReference(pt);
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

        // Show the protractor the click would give: on the surface under the cursor, or for the X/Y/Z axis.
        m_hoverProtractor = false;
        if (!m_hover.valid) return;
        m_hoverRadius = screenRadius(ev, m_hover.point);
        const int face = (m_mode < 0) ? pivotFace(m_ctx.doc, ev, m_hover) : -1;
        m_hoverFace = face;
        if (face >= 0) {
            m_hoverAxis = m_ctx.doc.faces()[size_t(face)].normal();
            m_hoverZero = faceZero(m_ctx.doc.faces()[size_t(face)], m_hoverAxis);
            m_hoverProtractor = true;
            m_ctx.status("Click to turn about this surface's own axis");
        } else if (m_mode >= 0) {
            Vec3 axes[3];
            if (m_local && m_ctx.doc.selectionAxes(axes)) {
                m_hoverAxis = axes[m_mode];
                m_hoverZero = axes[(m_mode + 1) % 3];
            } else {
                m_hoverAxis = m_hoverZero = Vec3(0, 0, 0);
                m_hoverAxis[m_mode] = 1.f;
                m_hoverZero[(m_mode + 1) % 3] = 1.f;
            }
            m_hoverProtractor = true;
        }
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
    m_radius = screenRadius(ev, m_pivot);
    if (m_stage == Stage::Ref && kind == SnapKind::None && !ev.modifiers.testFlag(Mod::Shift))
        pt = snapReference(pt);
    m_cursor = pt;
    m_marker = marker;
    m_cursorKind = kind;

    if (m_stage == Stage::Angle && !m_hasTyped) {
        m_angle = angleTo(pt, ev.modifiers.testFlag(Mod::Shift));
        m_ctx.status(Str("Rotate angle: %1").arg(degrees(m_angle)));
    }
}

void RotateTool::keyPress(int key) {
    const int axis = axisFromKey(key);
    if (axis < 0) return;

    if (m_stage == Stage::Angle) {
        m_ctx.status("The axis can only change before the reference direction is clicked. Esc to start over.");
        return;
    }

    m_face = -1;  // a key replaces an axis taken from a clicked surface

    // Each press of the same key steps on: local axis -> world axis -> two points -> local axis ...
    // The local step is skipped when the selection has no axes of its own (or they are the world's). Before the
    // first click with nothing selected that is not known yet, so the local step is kept and settled on the click.
    Vec3 axes[3];
    const bool selectionKnown = m_ctx.doc.hasSelection();
    const bool hasLocal = !selectionKnown || m_ctx.doc.selectionAxes(axes);
    if (m_mode != axis) {
        m_mode = axis;
        m_local = hasLocal;
    } else if (m_local) {
        m_local = false;  // local -> world
    } else {
        m_mode = -1;      // world -> two points
        m_local = true;
    }
    applyAxisMode();

    if (m_mode < 0) {
        if (m_stage == Stage::Ref) setStage(Stage::AxisEnd);  // need the second point again
        m_ctx.status("Rotation axis: two points (click the second point).");
    } else {
        if (m_stage == Stage::AxisEnd) setStage(Stage::Ref);
        if (!selectionKnown && m_local)
            m_ctx.status(Str("Rotation axis: %1, the object's own axis if it is turned (press again for world)")
                             .arg(axisName(m_mode)));
        else
            m_ctx.status(Str("Rotation axis: %1 axis through the pivot%2")
                             .arg(axisLabel())
                             .arg(m_usingLocal ? " (press again for world)" : ""));
    }
}

void RotateTool::cancel() {
    finish();
    m_hover = {};
}

void RotateTool::paintOverlay(Overlay& out) const {
    if (m_stage == Stage::Idle) {
        if (m_hoverProtractor) {
            const bool onFace = (m_mode < 0);
            if (onFace) out.highlightFace(m_hoverFace, Vec4(kFaceAxis.x(), kFaceAxis.y(), kFaceAxis.z(), 0.25f));
            const Vec4 c = onFace ? kFaceAxis : axisColor();
            addProtractor(out, m_hover.point, m_hoverAxis, m_hoverZero, m_hoverRadius, c);
            out.addMarker(m_hover.point, c);  // the rotation point
        }
        if (m_hover.valid && isFeature(m_hover.kind) && m_hover.kind != SnapKind::OnFace)
            out.addMarker(m_hover.point, snapColor(m_hover.kind));
        return;
    }

    out.addMarker(m_pivot, colors::kSnap);
    if (m_stage != Stage::AxisEnd) {
        if (m_face >= 0) out.highlightFace(m_face, Vec4(kFaceAxis.x(), kFaceAxis.y(), kFaceAxis.z(), 0.25f));
        addProtractor(out, m_pivot, m_axis, m_zero, m_radius, axisColor());
    }

    if (m_stage == Stage::AxisEnd) {  // rubber-band for the axis line
        out.addLine(m_pivot, m_cursor, axisColor());
        if (isFeature(m_cursorKind)) out.addMarker(m_cursor, snapColor(m_cursorKind));
        return;
    }

    // The axis line, extended past both ends so it is clear what is being turned about.
    if (m_face >= 0) {
        // The surface's axis: the protractor's stub shows it; nothing more to draw.
    } else if (m_mode < 0) {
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
