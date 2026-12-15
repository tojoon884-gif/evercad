#include "tools/LineTool.h"

#include "core/Operations.h"

#include <cmath>
#include <limits>

Str LineTool::hint() const {
    return "Line: click the start point, then each next point. Lines are free in 3D: they snap to points, edges and faces anywhere and to the red/green/blue axes, otherwise they follow the horizontal plane of the start point (or the plane facing you when you look from the side). X/Y/Z or arrow keys lock an axis; tap Shift to freeze the current direction and tap it again to release; with a direction locked, move onto another object's point (end point, midpoint, edge...) to end the line level with it; Esc ends the chain.";
}

bool LineTool::computeEnd(const PointerEvent& ev, Vec3& out, SnapKind& kind) const {
    kind = SnapKind::None;
    m_inferred = -1;
    m_hasRef = false;
    if (m_dirLocked || m_axis >= 0) {
        Vec3 dir(0, 0, 0);
        if (m_dirLocked) dir = m_lockDir;
        else dir[m_axis] = 1.f;
        float t = snapValue(closestParamOnLine(ev.ray, m_start, dir), linearStep());
        // Use another object to decide the length: a point under the cursor (end point, midpoint, center, guide
        // point, a point on another edge or guide) is projected onto the locked line, so the new line ends level
        // with it, e.g. as long as a neighbouring line is.
        std::optional<Vec3> ref;
        SnapKind refKind = SnapKind::None;
        if (auto sp = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = sp->p;
            refKind = sp->kind;
        } else if (auto e = pickPointOnEdge(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = *e;
            refKind = SnapKind::OnEdge;
        } else if (auto g = pickPointOnGuide(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = *g;
            refKind = SnapKind::OnGuide;
        }
        // A point level with the start (an edge of the face the line stands on, seen behind it) would give no length
        // at all: then the cursor decides, not that point.
        if (ref && std::fabs(Vec3::dotProduct(*ref - m_start, dir)) < 1e-3f) ref.reset();
        if (ref) {
            t = Vec3::dotProduct(*ref - m_start, dir);
            m_hasRef = true;
            m_refPoint = *ref;
            m_refKind = refKind;
        }
        out = m_start + dir * t;
        return true;
    }
    // Free direction. Snap to any vertex, edge, guide or face under the cursor, wherever it is (the line is not
    // confined to the surface it started on). With nothing under the cursor slide on the horizontal plane
    // through the start point, or, when looking along it, on the vertical plane facing the camera.
    DrawPlane plane = DrawPlane::horizontal(m_start.z());
    if (std::fabs(ev.ray.d.z()) < 0.2f) {
        const Vec3 facing(-ev.ray.d.x(), -ev.ray.d.y(), 0.f);
        if (facing.length() > 1e-4f) plane = DrawPlane::fromNormal(m_start, facing.normalized());
    }
    const SnapResult s = snapToPlane(m_ctx.doc, ev, plane, /*vertexMustBeOnPlane=*/false);
    if (!s.valid) return false;
    out = s.point;
    kind = s.kind;

    // Axis inference: unless the cursor is on a real feature, snap to the X / Y / Z direction through
    // the start point when the cursor is close to it on screen (this is how a line goes up in Z).
    const bool strong = kind == SnapKind::Endpoint || kind == SnapKind::Midpoint || kind == SnapKind::Center ||
                        kind == SnapKind::GuidePoint || kind == SnapKind::OnGuide || kind == SnapKind::OnEdge;
    if (!strong) {
        float bestScore = std::numeric_limits<float>::max();
        const Vec3 dirs[3] = {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)};
        const int count = 3;
        for (int a = 0; a < count; ++a) {
            const Vec3 dir = dirs[a];
            const float t = closestParamOnLine(ev.ray, m_start, dir);
            const Vec3 p = m_start + dir * t;
            float rt;
            const float dist = rayPointDistance(ev.ray, p, rt);
            if (rt <= 0.f || std::fabs(t) < 1e-3f) continue;
            const float tol = pickTolerance(ev.ray, ev.pixelScale, rt, 10.f);
            if (dist > tol || dist / tol >= bestScore) continue;
            bestScore = dist / tol;
            m_inferred = a;
            out = m_start + dir * snapValue(t, linearStep());
            kind = SnapKind::None;
        }
    }
    return true;
}

// The end point kept on the locked axis or frozen direction (pointing the way the mouse is): an axis key pressed
// without moving the mouse afterwards must still decide where the line goes.
Vec3 LineTool::onLock(const Vec3& end) const {
    Vec3 dir;
    if (m_dirLocked) {
        dir = m_lockDir;
    } else if (m_axis >= 0) {
        dir = Vec3(0, 0, 0);
        dir[m_axis] = 1.f;
    } else {
        return end;
    }
    return m_start + dir * Vec3::dotProduct(end - m_start, dir);
}

// With a typed length the mouse only chooses the direction.
Vec3 LineTool::applyTyped(const Vec3& end) const {
    if (!m_hasTyped) return end;
    Vec3 d = onLock(end) - m_start;
    // Along a locked axis or direction the pointer itself decides which way: the end point may have come from
    // another object's point (a reference projected onto the line), which can lie on the other side of the start.
    if ((m_axis >= 0 || m_dirLocked) && m_hasLastMove) {
        Vec3 dir = m_lockDir;
        if (!m_dirLocked) {
            dir = Vec3(0, 0, 0);
            dir[m_axis] = 1.f;
        }
        const float t = closestParamOnLine(m_lastMove.ray, m_start, dir);
        if (std::fabs(t) > 1e-6f) d = dir * t;
    }
    if (d.length() < 1e-6f) {  // no direction from the mouse: the locked one, else red
        d = Vec3(1, 0, 0);
        if (m_dirLocked) d = m_lockDir;
        else if (m_axis >= 0) {
            d = Vec3(0, 0, 0);
            d[m_axis] = 1.f;
        }
    }
    return m_start + d.normalized() * m_typedLen;
}

void LineTool::addSegment(const Vec3& a, const Vec3& b) {
    m_ctx.doc.addEdge(a, b);
    if (autoFacesForEdge(m_ctx.doc, a, b) > 0) m_ctx.status("Closed loop: surface created");
}

void LineTool::commitSegment(const Vec3& end) {
    if ((end - m_start).length() < 1e-3f) return;
    if (!segmentAllowed(m_start, end)) return;
    m_ctx.history.record(m_ctx.doc);
    addSegment(m_start, end);
    m_start = m_end = end;  // chain the next segment
    m_axis = -1;
    m_dirLocked = false;
    m_hasTyped = false;
    setValueBox("Length");  // re-arming the box also clears its text
}

void LineTool::valueEdited(const Str& text) {
    if (!m_drawing) return;
    float v = 0.f;
    m_hasTyped = parseTypedLength(text, v);
    if (m_hasTyped) {
        m_typedLen = v;
        m_end = applyTyped(m_end);
        m_ctx.status(Str("Length: %1 (typed). Press Enter or click to apply.").arg(lengthText(v)));
    }
}

bool LineTool::valueEntered(const Str& text) {
    float v = 0.f;
    if (!m_drawing || !parseTypedLength(text, v)) {
        m_ctx.status("Type a length, for example 2.5, 30cm or 5' 3\".");
        return false;
    }
    m_typedLen = v;
    m_hasTyped = true;
    commitSegment(applyTyped(m_end));
    return true;
}

void LineTool::mousePress(const PointerEvent& ev) {
    if (!m_drawing) {
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, -1, 0);
        if (!sp.valid) return;
        m_start = m_end = sp.point;
        m_axis = -1;
        m_drawing = true;
        m_hasTyped = false;
        setValueBox("Length");
        return;
    }

    Vec3 end;
    SnapKind kind;
    if (!computeEnd(ev, end, kind)) return;
    commitSegment(applyTyped(end));
}

void LineTool::mouseMove(const PointerEvent& ev) {
    m_lastMove = ev;
    m_hasLastMove = true;
    if (m_drawing) {
        if (computeEnd(ev, m_end, m_endKind)) {
            m_end = applyTyped(m_end);
            if (!m_hasTyped)
                m_ctx.status(Str("Length: %1%2").arg(lengthText((m_end - m_start).length()),
                                                         m_inferred >= 0 && m_axis < 0 ? Str(" (along %1)").arg(axisName(m_inferred)) : Str()));
        }
    } else {
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, -1, 0);
        m_hover = SnapResult();
        m_hover.point = sp.point;
        m_hover.valid = sp.valid;
        m_hover.kind = sp.kind;
        if (isFeature(m_hover.kind)) m_ctx.status(snapName(m_hover.kind));
    }
}

void LineTool::keyPress(int key) {
    if (!m_drawing) return;
    if (key == Key::Shift) {  // freeze / release the direction the line has right now
        if (m_dirLocked) {
            m_dirLocked = false;
            m_ctx.status("Direction released");
        } else if ((m_end - m_start).length() > 1e-3f) {
            m_lockDir = (m_end - m_start).normalized();
            m_dirLocked = true;
            m_axis = -1;
            m_ctx.status("Direction frozen (tap Shift to release)");
        }
        return;
    }
    const int axis = axisFromKey(key);
    if (axis < 0) return;
    m_dirLocked = false;
    m_axis = (m_axis == axis) ? -1 : axis;
    // The preview follows the lock at once: where the pointer is along the new axis (projecting the old end point
    // instead could go the wrong way, when that point was on a surface behind the pointer).
    Vec3 end = m_end;
    SnapKind kind;
    if (m_hasLastMove && computeEnd(m_lastMove, end, kind)) m_end = end;
    m_end = applyTyped(onLock(m_end));
    m_ctx.status(m_axis < 0 ? "Axis lock off" : Str("Locked to %1 axis").arg(axisName(m_axis)));
}

void LineTool::cancel() {
    if (m_drawing) setValueBox("");
    m_drawing = false;
    m_hasTyped = false;
    m_axis = -1;
    m_dirLocked = false;
    m_inferred = -1;
    m_hover = {};
}

void LineTool::paintOverlay(Overlay& out) const {
    if (m_drawing) {
        Vec4 c = colors::kPreview;
        const int ax = m_dirLocked ? -1 : (m_axis >= 0 ? m_axis : m_inferred);
        if (ax == 0) c = colors::kAxisX;
        else if (ax == 1) c = colors::kAxisY;
        else if (ax == 2) c = colors::kAxisZ;
        if (m_dirLocked) c = Vec4(0.85f, 0.2f, 0.85f, 1.f);  // frozen direction: magenta
        out.addLine(m_start, m_end, c);
        if (m_hasRef) {  // the object that sets the length: marker, and a thin line from it to the end
            out.addLine(m_refPoint, m_end, Vec4(0.45f, 0.45f, 0.5f, 1.f));
            out.addMarker(m_refPoint, snapColor(m_refKind));
        }
        if (isFeature(m_endKind)) out.addMarker(m_end, snapColor(m_endKind));
    } else if (m_hover.valid && isFeature(m_hover.kind)) {
        out.addMarker(m_hover.point, snapColor(m_hover.kind));
    }
}
