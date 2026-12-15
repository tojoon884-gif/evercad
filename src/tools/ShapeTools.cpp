#include "tools/ShapeTools.h"

#include "core/Operations.h"

#include <cmath>

// ---------------------------------------------------------- TwoPointShapeTool

// The cursor moves over another surface that the start point belongs to (the other face at the edge the
// shape started on): the shape follows that surface.
void TwoPointShapeTool::retarget(const PointerEvent& ev) {
    if (m_lockAxis >= 0) return;  // the user fixed the plane
    int face = -1;
    // A corner (or point on an edge) under the cursor that lies on a surface of the start point wins: the shape
    // goes onto that surface even if the cursor passed over (or is over) another surface of the start point.
    if (retargetPlaneToSnapPoint(m_ctx.doc, ev, m_start, m_plane, &face) ||
        retargetPlaneToCursorFace(m_ctx.doc, ev, m_start, m_plane, &face)) {
        m_activeFace = face;
        m_end = m_mouseEnd = m_start;
        m_typed.clear();
        m_ctx.status("Drawing on another surface of the start point");
    } else if (face >= 0) {
        m_activeFace = face;
    }
}

void TwoPointShapeTool::updateEnd(const PointerEvent& ev) {
    retarget(ev);
    const SnapResult s = snapToPlane(m_ctx.doc, ev, m_plane, /*vertexMustBeOnPlane=*/true);
    if (!s.valid) return;
    m_mouseEnd = m_end = s.point;
    m_endKind = s.kind;
    Vec3 typed;
    if (!m_typed.isEmpty() && endFromText(m_typed, m_plane, m_start, m_mouseEnd, typed)) m_end = typed;
}

void TwoPointShapeTool::valueEdited(const Str& text) {
    if (!m_active) return;
    m_typed = text;
    Vec3 typed;
    if (endFromText(text, m_plane, m_start, m_mouseEnd, typed)) m_end = typed;
    else if (text.isEmpty()) m_end = m_mouseEnd;
}

bool TwoPointShapeTool::valueEntered(const Str& text) {
    Vec3 typed;
    if (!m_active || !endFromText(text, m_plane, m_start, m_mouseEnd, typed)) {
        m_ctx.status("Type a size, for example 2 or 3m, 1.5 (rectangle: width, height).");
        return false;
    }
    m_end = typed;
    finishShape();
    return true;
}

void TwoPointShapeTool::finishShape() {
    std::vector<Vec3> poly = outline(m_plane, m_start, m_end);
    m_active = false;
    m_typed.clear();
    setValueBox("");
    if (poly.size() < 3) return;

    m_ctx.history.record(m_ctx.doc);
    Face f;
    f.verts = std::move(poly);
    Vec3 center;
    if (centerOf(m_start, m_end, center)) f.center = {center, true};
    // Drawn inside an existing face (a door on a wall): the face is cut around it, so Push/Pull
    // can then dig into it.
    // Otherwise a face of its own, facing like the faces it touches; if it closes a solid, every face of that solid
    // points outward (Document::orientFace). (A face cut into another one already faces like that face.)
    if (!embedFace(m_ctx.doc, f)) {
        const int idx = m_ctx.doc.addFace(std::move(f));
        if (idx >= 0) m_ctx.doc.orientFace(idx);
    }
    m_lockAxis = -1;
    m_onSurface = 0;
}

void TwoPointShapeTool::mousePress(const PointerEvent& ev) {
    if (!m_active) {
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, m_lockAxis, surfaceMode(ev));
        if (!sp.valid) return;
        m_start = m_end = sp.point;
        m_plane = sp.plane;
        m_activeFace = sp.face;
        m_endKind = SnapKind::None;
        m_mouseEnd = sp.point;
        m_active = true;
        m_typed.clear();
        setValueBox(valueLabel());
        return;
    }

    updateEnd(ev);
    finishShape();
}

void TwoPointShapeTool::mouseMove(const PointerEvent& ev) {
    if (m_active) {
        updateEnd(ev);
        m_ctx.status(describe(m_plane, m_start, m_end));
    } else {
        // Which surface is the cursor on? Checked on every move; the next click draws on it.
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, m_lockAxis, surfaceMode(ev));
        m_hover = SnapResult();
        m_hover.point = sp.point;
        m_hover.valid = sp.valid;
        m_hover.kind = sp.kind;
        m_hoverFace = sp.face;
        m_hoverPlane = sp.plane;
        m_hoverCount = surfaceMode(ev) > 0 ? sp.faceCount : 0;
        m_hoverLen = sp.valid ? pickTolerance(ev.ray, ev.pixelScale, (sp.point - ev.ray.o).length(), 40.f) : 0.f;
        const Str hint = closedGroupHint(m_ctx.doc, ev.ray);
        if (!hint.isEmpty()) m_ctx.status(hint);
        else if (m_hoverFace >= 0) m_ctx.status("On a surface: the shape is drawn on it, along its axes");
        else m_ctx.status(Str());  // back to the tool's hint
    }
}

// X / Y / Z (or Right / Left / Up): draw on the plane perpendicular to that axis. Before the first
// click it applies to the next click; while drawing it turns the plane around the start point.
// The same key again goes back to automatic.
void TwoPointShapeTool::keyPress(int key) {
    if (key == Key::Shift) {
        // Taps: surface mode on (a vertical surface first), then the next surface at the point, ..., then off.
        if (m_active) return;
        ++m_onSurface;
        if (m_hoverCount > 0 && m_onSurface > m_hoverCount) m_onSurface = 0;
        m_ctx.status(m_onSurface == 0 ? Str("Surface mode off")
                                      : Str("Drawing on a surface at the point you click: surface %1%2 (Shift again for the next)")
                                            .arg(m_onSurface)
                                            .arg(m_hoverCount > 0 ? Str(" of %1").arg(m_hoverCount) : Str()));
        return;
    }
    const int axis = axisFromKey(key);
    if (axis < 0) return;
    m_lockAxis = (m_lockAxis == axis) ? -1 : axis;
    if (m_active) {
        Vec3 n(0, 0, 1);
        if (m_lockAxis >= 0) {
            n = Vec3(0, 0, 0);
            n[m_lockAxis] = 1.f;
        }
        m_plane = n.z() > 0.9999f ? DrawPlane::horizontal(m_start.z()) : DrawPlane::fromNormal(m_start, n);
        m_end = m_mouseEnd = m_start;
    }
    m_ctx.status(m_lockAxis < 0 ? Str("Plane: automatic")
                                : Str("Plane perpendicular to the %1 axis").arg(axisName(m_lockAxis)));
}

void TwoPointShapeTool::cancel() {
    if (m_active) setValueBox("");
    m_active = false;
    m_onSurface = 0;
    m_lockAxis = -1;
    m_typed.clear();
    m_hover = {};
}

void TwoPointShapeTool::paintOverlay(Overlay& out) const {
    if (m_active) {
        out.addLoop(outline(m_plane, m_start, m_end), colors::kPreview);
        if (isFeature(m_endKind)) out.addMarker(m_end, snapColor(m_endKind));
    } else if (m_hover.valid) {
        // Highlight only in surface mode (Shift), where the user picks between surfaces; otherwise the
        // surface under the cursor is just used, without painting it.
        if (m_hoverCount > 0 && m_hoverFace >= 0 && m_hoverFace < int(m_ctx.doc.faces().size()))
            out.highlightFace(m_hoverFace, colors::kHover);
        if (isFeature(m_hover.kind)) out.addMarker(m_hover.point, snapColor(m_hover.kind));
        // The axes the shape will follow: u (orange) and v (violet).
        if (m_hoverLen > 0.f && m_hoverFace >= 0) {
            out.addLine(m_hover.point, m_hover.point + m_hoverPlane.u * m_hoverLen, Vec4(0.95f, 0.55f, 0.1f, 1.f));
            out.addLine(m_hover.point, m_hover.point + m_hoverPlane.v * m_hoverLen, Vec4(0.6f, 0.35f, 0.9f, 1.f));
        }
    }
}

// ------------------------------------------------------------------ Rectangle

std::vector<Vec3> RectangleTool::outline(const DrawPlane& plane, const Vec3& start,
                                              const Vec3& end) const {
    const float du = plane.uCoord(end) - plane.uCoord(start);
    const float dv = plane.vCoord(end) - plane.vCoord(start);
    if (std::fabs(du) < 1e-3f || std::fabs(dv) < 1e-3f) return {};
    return makeRectangle(plane, start, du, dv).verts;
}

Str RectangleTool::describe(const DrawPlane& plane, const Vec3& start, const Vec3& end) const {
    return Str("Rectangle: %1 x %2")
        .arg(lengthText(std::fabs(plane.uCoord(end) - plane.uCoord(start))),
             lengthText(std::fabs(plane.vCoord(end) - plane.vCoord(start))));
}

// --------------------------------------------------------------------- Circle

std::vector<Vec3> CircleTool::outline(const DrawPlane& plane, const Vec3& start,
                                           const Vec3& end) const {
    const float r = (end - start).length();
    if (r < 1e-3f) return {};
    return makeCircle(plane, start, r).verts;
}

Str CircleTool::describe(const DrawPlane&, const Vec3& start, const Vec3& end) const {
    return Str("Circle radius: %1").arg(lengthText((end - start).length()));
}

bool RectangleTool::centerOf(const Vec3& start, const Vec3& end, Vec3& out) const {
    out = (start + end) * 0.5f;
    return true;
}

bool CircleTool::centerOf(const Vec3& start, const Vec3&, Vec3& out) const {
    out = start;
    return true;
}

// Typed sizes. "w,h" or "w;h" (a comma separates the two numbers, so a decimal comma is not
// available here); one number alone makes a square. Signs follow the direction of the mouse.
bool RectangleTool::endFromText(const Str& text, const DrawPlane& plane, const Vec3& start,
                                const Vec3& mouseEnd, Vec3& out) const {
    const StrList parts = text.split(";,");
    if (parts.isEmpty() || parts.size() > 2) return false;
    float w = 0.f, h = 0.f;
    if (!parseTypedLength(parts[0], w)) return false;
    h = w;
    if (parts.size() == 2 && !parseTypedLength(parts[1], h)) return false;
    const float su = plane.uCoord(mouseEnd) >= plane.uCoord(start) ? 1.f : -1.f;
    const float sv = plane.vCoord(mouseEnd) >= plane.vCoord(start) ? 1.f : -1.f;
    out = start + plane.u * (su * std::fabs(w)) + plane.v * (sv * std::fabs(h));
    return true;
}

bool CircleTool::endFromText(const Str& text, const DrawPlane& plane, const Vec3& start,
                             const Vec3& mouseEnd, Vec3& out) const {
    float r = 0.f;
    if (!parseTypedLength(text, r) || std::fabs(r) < 1e-6f) return false;
    Vec3 d = mouseEnd - start;
    if (d.length() < 1e-6f) d = plane.u;
    out = start + d.normalized() * std::fabs(r);
    return true;
}
