#include "tools/MoveTool.h"

#include "core/Picking.h"

bool MoveTool::computeEnd(const PointerEvent& ev, Vec3& out, SnapKind& kind) const {
    kind = SnapKind::None;
    if (m_axis >= 0) {
        Vec3 dir(0, 0, 0);
        dir[m_axis] = 1.f;
        const float t = snapValue(closestParamOnLine(ev.ray, m_base, dir), linearStep());
        out = m_base + dir * t;
        return true;
    }
    // Free direction: slide on the horizontal plane through the start point, or
    // jump to a feature of other geometry at any height (never the selection).
    const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_base.z()), false, /*skipSelected=*/true);
    if (!s.valid) return false;
    out = s.point;
    kind = s.kind;
    return true;
}

// A typed distance keeps the mouse's direction (or the locked axis).
Vec3 MoveTool::applyTyped(const Vec3& end) const {
    if (!m_hasTyped) return end;
    Vec3 d = end - m_base;
    if (m_axis >= 0) {
        d = Vec3(0, 0, 0);
        d[m_axis] = (end - m_base)[m_axis] >= 0.f ? 1.f : -1.f;
    } else if (d.length() < 1e-6f) {
        d = Vec3(1, 0, 0);
    }
    return m_base + d.normalized() * m_typedLen;
}

bool MoveTool::parseCount(const Str& text, int& n) const {
    std::string t;
    for (char c : std::string(text))
        if (c != ' ') t.push_back(c);
    if (t.size() < 2 || (t.back() != 'x' && t.back() != 'X')) return false;
    t.pop_back();
    for (char c : t)
        if (c < '0' || c > '9') return false;
    if (t.size() > 4) return false;
    n = std::atoi(t.c_str());
    return n >= 1;
}

void MoveTool::valueEdited(const Str& text) {
    int cnt = 0;
    if (!m_moving) {
        if (m_canRepeat && parseCount(text, cnt)) m_ctx.status(Str("%1 copies in total - press Enter").arg(Str::number(cnt)));
        return;
    }
    float v = 0.f;
    m_hasTyped = parseTypedLength(text, v);
    if (m_hasTyped) {
        m_typedLen = v;
        m_end = applyTyped(m_end);
        m_ctx.status(Str("%1Move distance: %2 (typed). Press Enter or click to apply.")
                         .arg(m_copy ? Str("Copy mode ON - ") : Str(), lengthText(v)));
    }
}

bool MoveTool::valueEntered(const Str& text) {
    int cnt = 0;
    if (!m_moving && m_canRepeat) {
        if (!parseCount(text, cnt)) {
            m_ctx.status("Type the number of copies followed by x, for example 5x.");
            return false;
        }
        if (m_ctx.history.stateId() != m_repState) {  // the model changed (undo, ...) since the copy
            m_ctx.status("The copy is no longer available to repeat.");
            m_canRepeat = false;
            setValueBox("");
            return true;
        }
        if (cnt > 1) {
            Document before = m_ctx.doc;
            before.clearSelection();
            m_ctx.history.record(before);
            m_ctx.doc.clearSelection();
            for (int i : m_repEdges) m_ctx.doc.selectEdge(i, true);
            for (int i : m_repFaces) m_ctx.doc.selectFace(i, true);
            for (int i : m_repPoints) m_ctx.doc.selectGuidePoint(i, true);
            for (int i = 1; i < cnt; ++i) m_ctx.doc.duplicateSelected(m_repeatDelta);  // each copy selects the next
            m_ctx.doc.clearSelection();
        }
        m_ctx.status(Str("%1 copies in total").arg(Str::number(cnt)));
        m_canRepeat = false;
        setValueBox("");
        return true;
    }
    float v = 0.f;
    if (!m_moving || !parseTypedLength(text, v)) {
        m_ctx.status("Type a distance, for example 2, 50cm or 3'.");
        return false;
    }
    m_typedLen = v;
    m_hasTyped = true;
    commit(applyTyped(m_end) - m_base);
    return true;
}

void MoveTool::commit(const Vec3& delta) {
    if (delta.length() < 1e-3f) {  // nothing to do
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
    const bool copied = m_copy;
    if (copied) m_ctx.doc.duplicateSelected(delta);
    else m_ctx.doc.translateSelected(delta);
    m_ctx.status(Str(copied ? "Copied and moved by %1 - type 5x + Enter for more copies" : "Moved by %1").arg(lengthText(delta.length())));
    if (copied) {  // remember the copy (it is selected now) so "5x" can repeat it, then leave nothing selected
        m_repEdges.clear();
        m_repFaces.clear();
        m_repPoints.clear();
        for (size_t i = 0; i < m_ctx.doc.edges().size(); ++i)
            if (m_ctx.doc.edges()[i].selected) m_repEdges.push_back(int(i));
        for (size_t i = 0; i < m_ctx.doc.faces().size(); ++i)
            if (m_ctx.doc.faces()[i].selected) m_repFaces.push_back(int(i));
        for (size_t i = 0; i < m_ctx.doc.guidePoints().size(); ++i)
            if (m_ctx.doc.guidePoints()[i].selected) m_repPoints.push_back(int(i));
        m_repState = m_ctx.history.stateId();
    }
    m_ctx.doc.clearSelection();
    finish();
    if (copied) {
        m_canRepeat = true;
        m_repeatDelta = delta;
        setValueBox("Copies (e.g. 5x)");
    }
}

void MoveTool::finish() {
    if (m_moving || m_canRepeat) setValueBox("");
    m_canRepeat = false;
    m_hasTyped = false;
    m_copy = false;
    if (m_autoSelected) m_ctx.doc.clearSelection();
    m_autoSelected = false;
    m_moving = false;
    m_axis = -1;
    m_endKind = SnapKind::None;
}

void MoveTool::mousePress(const PointerEvent& ev) {
    if (!m_moving) {
        if (m_canRepeat) {  // a new click ends the "5x" chance
            m_canRepeat = false;
            setValueBox("");
        }
        m_autoSelected = false;
        if (!m_ctx.doc.hasSelection()) {
            const Pick p = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
            if (p.kind == Pick::Kind::None) {
                m_ctx.status("Move: select something first, or click an object.");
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
        m_base = m_end = s.point;
        m_axis = -1;
        m_endKind = SnapKind::None;
        m_moving = true;
        m_hasTyped = false;
        setValueBox("Distance");
        return;
    }

    Vec3 end;
    SnapKind kind;
    if (!computeEnd(ev, end, kind)) return;
    commit(applyTyped(end) - m_base);
}

void MoveTool::mouseMove(const PointerEvent& ev) {
    if (m_moving) {
        if (computeEnd(ev, m_end, m_endKind)) {
            m_end = applyTyped(m_end);
            if (!m_hasTyped)
                m_ctx.status(Str(m_copy ? "Copy mode ON - Move distance: %1" : "Move distance: %1")
                                 .arg(lengthText((m_end - m_base).length())));
        }
    } else {
        m_hover = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(0.f), false);
        if (isFeature(m_hover.kind)) m_ctx.status(snapName(m_hover.kind));
    }
}

void MoveTool::keyPress(int key) {
    if (!m_moving) return;
    if (key == Key::Shift) {
        m_copy = !m_copy;
        m_ctx.status(m_copy ? "Copy mode ON - the original stays, a copy moves (Shift again to turn off)"
                            : "Copy mode off: the original moves");
        return;
    }
    int axis = -1;
    if (key == Key::X || key == Key::Right) axis = 0;  // arrows: SketchUp's axis-lock keys
    else if (key == Key::Y || key == Key::Left) axis = 1;
    else if (key == Key::Z || key == Key::Up) axis = 2;
    else return;
    m_axis = (m_axis == axis) ? -1 : axis;
    static const char* names[] = {"X (red)", "Y (green)", "Z (blue)"};
    m_ctx.status(m_axis < 0 ? "Axis lock off" : Str("Locked to %1 axis").arg(names[m_axis]));
}

void MoveTool::cancel() {
    finish();
    m_hover = {};
}

void MoveTool::paintOverlay(Overlay& out) const {
    if (!m_moving) {
        if (m_hover.valid && isFeature(m_hover.kind)) out.addMarker(m_hover.point, snapColor(m_hover.kind));
        return;
    }

    Vec4 c = m_copy ? colors::kSnap : colors::kPreview;  // green preview = copy
    if (m_axis == 0) c = colors::kAxisX;
    else if (m_axis == 1) c = colors::kAxisY;
    else if (m_axis == 2) c = colors::kAxisZ;

    // Preview: the selection drawn at its new position. The model itself only
    // changes on the second click, so Esc needs no undo.
    const Vec3 d = m_end - m_base;
    for (const Edge& e : m_ctx.doc.edges())
        if (e.selected) out.addLine(e.a + d, e.b + d, c);
    for (const Face& f : m_ctx.doc.faces()) {
        if (!f.selected) continue;
        std::vector<Vec3> moved;
        moved.reserve(f.verts.size());
        for (const Vec3& v : f.verts) moved.push_back(v + d);
        out.addLoop(moved, c);
    }

    for (const GuidePoint& g : m_ctx.doc.guidePoints())
        if (g.selected) out.addMarker(g.p + d, c);
    out.addLine(m_base, m_end, Vec4(0.6f, 0.6f, 0.6f, 1.f));  // the move vector, in grey
    if (isFeature(m_endKind)) out.addMarker(m_end, snapColor(m_endKind));
}
