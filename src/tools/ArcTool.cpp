#include "tools/ArcTool.h"

#include "core/Operations.h"

#include <cmath>

SnapResult ArcTool::snap(const PointerEvent& ev) const {
    // First click: ground or a vertex at any height. Later clicks stay on that plane.
    if (m_stage == Stage::Idle) {
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, m_lockAxis, surfaceMode(ev));
        SnapResult r;
        r.point = sp.point;
        r.valid = sp.valid;
        r.kind = sp.kind;
        return r;
    }
    return snapToPlane(m_ctx.doc, ev, m_plane, /*vertexMustBeOnPlane=*/true);
}

void ArcTool::updateBulge(const Vec3& cursor) {
    // Signed distance of the cursor from the chord, measured sideways.
    const Vec3 chord = (m_p1 - m_p0).normalized();
    const Vec3 side = Vec3::crossProduct(m_plane.n, chord);
    m_bulge = Vec3::dotProduct(cursor - (m_p0 + m_p1) * 0.5f, side);
}

std::vector<Vec3> ArcTool::currentArc(Vec3* center) const {
    return makeArc(m_plane, m_p0, m_p1, m_bulge, 48, center);
}

void ArcTool::beginChord() {
    m_bulge = 0.f;
    m_hasTyped = false;
    m_stage = Stage::Chord;
    setValueBox("Bulge");
    m_ctx.status("Arc: move sideways to set the bulge, then click (or type it).");
}

void ArcTool::commitArc() {
    Vec3 center;
    const std::vector<Vec3> arc = currentArc(&center);
    if (arc.size() < 3) return;  // zero bulge: wait for a real click

    m_ctx.history.record(m_ctx.doc);
    const OptPoint c{center, true};  // every segment remembers the arc center for snapping
    for (size_t i = 0; i + 1 < arc.size(); ++i) m_ctx.doc.addEdge(arc[i], arc[i + 1], c);
    // An arc that closes a loop with existing lines (e.g. its chord) makes a surface.
    if (autoFacesForEdge(m_ctx.doc, arc[0], arc[1]) > 0) m_ctx.status("Closed loop: surface created");
    m_stage = Stage::Idle;
    m_hasTyped = false;
    m_lockAxis = -1;
    m_onSurface = 0;
    setValueBox("");
}

void ArcTool::valueEdited(const Str& text) {
    float v = 0.f;
    if (m_stage == Stage::Start) {
        m_hasTyped = parseTypedLength(text, v);
        if (m_hasTyped && std::fabs(v) > 1e-6f) {
            m_typedVal = std::fabs(v);
            Vec3 d = m_mouseP1 - m_p0;
            if (d.length() < 1e-6f) d = m_plane.u;
            m_p1 = m_p0 + d.normalized() * m_typedVal;
        } else {
            m_hasTyped = false;
        }
    } else if (m_stage == Stage::Chord) {
        m_hasTyped = parseTypedLength(text, v);
        if (m_hasTyped) m_bulge = m_typedVal = v;
    }
}

bool ArcTool::valueEntered(const Str& text) {
    float v = 0.f;
    if (m_stage == Stage::Start) {
        if (!parseTypedLength(text, v) || std::fabs(v) < 1e-3f) {
            m_ctx.status("Type the chord length, for example 3 or 2.5m.");
            return false;
        }
        valueEdited(text);
        beginChord();
        return true;
    }
    if (m_stage == Stage::Chord) {
        if (!parseTypedLength(text, v) || std::fabs(v) < 1e-3f) {
            m_ctx.status("Type the bulge (arc height), for example 0.5. A negative value bulges the other way.");
            return false;
        }
        m_bulge = v;
        commitArc();
        return true;
    }
    return false;
}

// While the chord is placed the arc follows the surface under the cursor, if the start point belongs to it.
void ArcTool::retarget(const PointerEvent& ev) {
    if (m_stage != Stage::Start || m_lockAxis >= 0) return;
    if (retargetPlaneToCursorFace(m_ctx.doc, ev, m_p0, m_plane)) {
        m_p1 = m_mouseP1 = m_p0;
        m_ctx.status("Drawing on another surface of the start point");
    }
}

void ArcTool::mousePress(const PointerEvent& ev) {
    retarget(ev);
    const SnapResult s = snap(ev);
    if (!s.valid) return;

    switch (m_stage) {
    case Stage::Idle:
        m_plane = chooseStartPlane(m_ctx.doc, ev, m_lockAxis, surfaceMode(ev)).plane;
        m_p0 = m_p1 = m_mouseP1 = s.point;
        m_stage = Stage::Start;
        m_hasTyped = false;
        setValueBox("Chord length");
        break;

    case Stage::Start:
        if ((s.point - m_p0).length() < 1e-3f) return;  // need a real chord
        if (!m_hasTyped) m_p1 = s.point;
        beginChord();
        break;

    case Stage::Chord:
        if (!m_hasTyped) updateBulge(s.point);
        commitArc();
        break;
    }
}

void ArcTool::mouseMove(const PointerEvent& ev) {
    retarget(ev);
    const SnapResult s = snap(ev);
    if (m_stage == Stage::Idle) {
        m_hover = s;
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, m_lockAxis, surfaceMode(ev));  // surface under the cursor
        m_hoverFace = sp.face;
        m_hoverPlane = sp.plane;
        m_hoverCount = surfaceMode(ev) > 0 ? sp.faceCount : 0;
        m_hoverLen = sp.valid ? pickTolerance(ev.ray, ev.pixelScale, (sp.point - ev.ray.o).length(), 40.f) : 0.f;
        m_ctx.status(closedGroupHint(m_ctx.doc, ev.ray));  // empty: back to the tool's hint
        return;
    }
    if (!s.valid) return;

    if (m_stage == Stage::Start) {
        m_mouseP1 = s.point;
        m_endKind = s.kind;
        if (m_hasTyped) {
            Vec3 d = m_mouseP1 - m_p0;
            if (d.length() < 1e-6f) d = m_plane.u;
            m_p1 = m_p0 + d.normalized() * m_typedVal;
        } else {
            m_p1 = s.point;
        }
        m_ctx.status(Str("Chord length: %1").arg(lengthText((m_p1 - m_p0).length())));
    } else {
        if (!m_hasTyped) updateBulge(s.point);
        const float c = (m_p1 - m_p0).length();
        const float h = std::fabs(m_bulge);
        if (h > 1e-3f) {
            const float radius = (c * c * 0.25f + h * h) / (2.f * h);
            m_ctx.status(Str("Arc radius: %1, bulge: %2").arg(lengthText(radius), lengthText(h)));
        }
    }
}

// X / Y / Z (or Right / Left / Up): draw on the plane perpendicular to that axis; again = automatic.
// While the start point is placed the plane turns around it; once the chord is set it is fixed.
void ArcTool::keyPress(int key) {
    if (key == Key::Shift) {
        if (m_stage != Stage::Idle) return;
        ++m_onSurface;
        if (m_hoverCount > 0 && m_onSurface > m_hoverCount) m_onSurface = 0;
        m_ctx.status(m_onSurface == 0 ? Str("Surface mode off")
                                      : Str("Drawing on a surface at the point you click: surface %1%2 (Shift again for the next)")
                                            .arg(m_onSurface)
                                            .arg(m_hoverCount > 0 ? Str(" of %1").arg(m_hoverCount) : Str()));
        return;
    }
    const int axis = axisFromKey(key);
    if (axis < 0 || m_stage == Stage::Chord) return;
    m_lockAxis = (m_lockAxis == axis) ? -1 : axis;
    if (m_stage == Stage::Start) {
        Vec3 n(0, 0, 1);
        if (m_lockAxis >= 0) {
            n = Vec3(0, 0, 0);
            n[m_lockAxis] = 1.f;
        }
        m_plane = n.z() > 0.9999f ? DrawPlane::horizontal(m_p0.z()) : DrawPlane::fromNormal(m_p0, n);
        m_p1 = m_mouseP1 = m_p0;
    }
    m_ctx.status(m_lockAxis < 0 ? Str("Plane: automatic")
                                : Str("Plane perpendicular to the %1 axis").arg(axisName(m_lockAxis)));
}

void ArcTool::cancel() {
    m_lockAxis = -1;
    m_onSurface = 0;
    if (m_stage != Stage::Idle) setValueBox("");
    m_hasTyped = false;
    m_stage = Stage::Idle;
    m_bulge = 0.f;
    m_hover = {};
}

void ArcTool::paintOverlay(Overlay& out) const {
    switch (m_stage) {
    case Stage::Idle:
        if (m_hoverCount > 0 && m_hoverFace >= 0 && m_hoverFace < int(m_ctx.doc.faces().size()))
            out.highlightFace(m_hoverFace, colors::kHover);  // surface mode (Shift) only
        if (m_hover.valid && isFeature(m_hover.kind)) out.addMarker(m_hover.point, snapColor(m_hover.kind));
        if (m_hover.valid && m_hoverLen > 0.f && m_hoverFace >= 0) {
            out.addLine(m_hover.point, m_hover.point + m_hoverPlane.u * m_hoverLen, Vec4(0.95f, 0.55f, 0.1f, 1.f));
            out.addLine(m_hover.point, m_hover.point + m_hoverPlane.v * m_hoverLen, Vec4(0.6f, 0.35f, 0.9f, 1.f));
        }
        break;
    case Stage::Start:
        out.addLine(m_p0, m_p1, colors::kPreview);
        if (isFeature(m_endKind)) out.addMarker(m_p1, snapColor(m_endKind));
        break;
    case Stage::Chord: {
        out.addLine(m_p0, m_p1, Vec4(0.6f, 0.6f, 0.6f, 1.f));  // the chord, in grey
        const std::vector<Vec3> arc = currentArc();
        for (size_t i = 0; i + 1 < arc.size(); ++i) out.addLine(arc[i], arc[i + 1], colors::kPreview);
        break;
    }
    }
}
