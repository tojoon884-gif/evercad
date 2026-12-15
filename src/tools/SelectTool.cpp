#include "tools/SelectTool.h"

#include "core/FillArea.h"
#include "core/Units.h"
#include <algorithm>

Pick SelectTool::choose(const PointerEvent& ev, bool commit) {
    const Document& doc = m_ctx.doc;
    const std::vector<FaceHit> faces = pickFacesNear(doc, ev.ray);
    const EdgeHit e = pickEdge(doc, ev.ray, ev.pixelScale);
    std::vector<Pick> cands;
    std::vector<int> sig;
    // An edge hidden behind a face must not win; edges on the face boundary have t ~= the face's t.
    if (e.valid() && (faces.empty() || e.t <= faces[0].t * 1.001f + 0.01f)) {
        Pick p;
        p.kind = Pick::Kind::Edge;
        p.index = e.index;
        cands.push_back(p);
        sig.push_back(-1 - e.index);
    }
    for (const FaceHit& h : faces) {
        Pick p;
        p.kind = Pick::Kind::Face;
        p.index = h.index;
        cands.push_back(p);
        sig.push_back(h.index);
    }
    if (cands.empty()) {
        if (commit) m_haveLast = false;
        return {};
    }
    size_t idx = 0;
    if (m_haveLast && sig == m_lastSig && (ev.pos - m_lastPos).manhattanLength() <= 4)
        idx = size_t(m_lastIdx + 1) % cands.size();
    if (commit) {
        m_haveLast = true;
        m_lastPos = ev.pos;
        m_lastSig = sig;
        m_lastIdx = int(idx);
    }
    return cands[idx];
}

void SelectTool::mousePress(const PointerEvent& ev) {
    const bool additive = ev.modifiers.testFlag(Mod::Shift);
    const Pick p = choose(ev, true);

    // A guide point under the cursor wins (it is tiny and would otherwise be hard to hit).
    const int gp = pickGuidePoint(m_ctx.doc, ev.ray, ev.pixelScale);
    if (gp >= 0) {
        m_ctx.doc.selectGuidePoint(gp, additive);
        m_ctx.status("Guide point selected. Press Delete to remove it.");
        return;
    }

    // A dimension under the cursor is chosen over a face behind it (but not over an edge it does not cover with its
    // text: a dimension drawn along an edge would hide that edge otherwise).
    {
        const int dm = pickDimension(m_ctx.doc, ev.ray, ev.pixelScale);
        if (dm >= 0 && (p.kind != Pick::Kind::Edge || pickDimension(m_ctx.doc, ev.ray, ev.pixelScale, 3.f) >= 0)) {
            m_pending = false;
            m_ctx.doc.selectDimension(dm, additive);
            m_ctx.status(Str("Dimension selected (%1). Move, Rotate and Flip take it along; Delete removes it.")
                             .arg(Str(formatLength(m_ctx.doc.dimensions()[size_t(dm)].length()))));
            return;
        }
    }

        // A guide line under the cursor is chosen over a face behind it (but not over an edge).
    if (p.kind != Pick::Kind::Edge) {
        const int gl = pickGuide(m_ctx.doc, ev.ray, ev.pixelScale);
        if (gl >= 0) {
            m_pending = false;
            m_ctx.doc.selectGuide(gl, additive);
            m_ctx.status("Guide selected. Press Delete to remove it.");
            return;
        }
    }

    m_pending = false;
    if (!additive && p.kind == Pick::Kind::Face && m_ctx.doc.faces()[size_t(p.index)].selected &&
        m_ctx.doc.selectedFaceCount() > 1) {
        m_pending = true;  // keep the selection for a possible double-click (see mouseMove)
        m_pendingPick = p;
        m_clock.restart();
        return;
    }

    if (p.kind == Pick::Kind::None) {
        if (!additive) m_ctx.doc.clearSelection();
    } else if (p.kind == Pick::Kind::Edge) {
        m_ctx.doc.selectEdge(p.index, additive);
    } else {
        m_ctx.doc.selectFace(p.index, additive);
    }

    m_ctx.status(Str("Selected: %1 edges, %2 faces")
                     .arg(m_ctx.doc.selectedEdgeCount())
                     .arg(m_ctx.doc.selectedFaceCount()));
}

void SelectTool::mouseDoubleClick(const PointerEvent& ev) {
    const Pick p = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
    m_pending = false;
    if (p.kind == Pick::Kind::None) {
        // Double-click in an area that lines enclose (and no face covers): make a surface of it.
        const Document before = m_ctx.doc;
        std::vector<int> added;
        const int n = fillEnclosedArea(m_ctx.doc, ev.ray, &added);
        if (n > 0) {
            m_ctx.history.record(before);
            m_ctx.doc.clearSelection();
            for (int idx : added) m_ctx.doc.selectFace(idx, true);
            m_ctx.status("Surface created from the enclosed area (Ctrl+Z undoes it).");
        }
        return;  // otherwise keep what the first click selected
    }

    if (p.kind == Pick::Kind::Edge && m_ctx.doc.selectedFaceCount() == 0) {
        const int f = m_ctx.doc.faceContainingEdge(p.index);
        if (f >= 0) m_ctx.doc.selectFace(f, false);
        else m_ctx.doc.selectEdge(p.index, false);  // a loose line: follow the lines joined to it
    }
    const int added = m_ctx.doc.selectConnected();
    if (added == 0) {
        m_ctx.status("Nothing else is connected.");
        return;
    }
    m_ctx.status(Str("Selected all connected: %1 faces, %2 edges. Ctrl+G groups them.")
                     .arg(m_ctx.doc.selectedFaceCount())
                     .arg(m_ctx.doc.selectedEdgeCount()));
}

void SelectTool::mouseTripleClick(const PointerEvent& ev) {
    const Pick p = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
    m_pending = false;
    if (p.kind == Pick::Kind::None) return;
    if (p.kind == Pick::Kind::Edge) m_ctx.doc.selectEdge(p.index, false);
    else m_ctx.doc.selectFace(p.index, false);
    m_ctx.doc.selectConnected();
    // Loose solids that touch (a sheet laid on joists) are all "connected": the first triple-click takes only the
    // solid under the cursor, a second one on the same solid takes everything connected.
    const int face = p.kind == Pick::Kind::Face ? p.index : m_ctx.doc.faceContainingEdge(p.index);
    const std::vector<int> solid = m_ctx.doc.solidAt(face);
    const bool again = m_solidFace >= 0 && std::find(solid.begin(), solid.end(), m_solidFace) != solid.end();
    m_solidFace = -1;
    if (!again && m_ctx.doc.selectSolidOnly(face)) {
        m_solidFace = face;
        m_ctx.status(Str("Selected the solid: %1 faces, %2 edges (it touches other geometry; triple-click again for "
                         "everything connected). G makes it a group.")
                         .arg(m_ctx.doc.selectedFaceCount())
                         .arg(m_ctx.doc.selectedEdgeCount()));
        return;
    }
    m_ctx.status(Str("Selected everything connected: %1 faces, %2 edges. Right-click > Make Group (or G) groups them.")
                     .arg(m_ctx.doc.selectedFaceCount())
                     .arg(m_ctx.doc.selectedEdgeCount()));
}

void SelectTool::mouseMove(const PointerEvent& ev) {
    if (m_pending && m_clock.elapsed() > 450) {  // it was a plain click: select just that face
        m_pending = false;
        if (m_pendingPick.index < int(m_ctx.doc.faces().size())) m_ctx.doc.selectFace(m_pendingPick.index, false);
    }
    m_hover = choose(ev, false);
    m_hoverFaces.clear();
    if (m_hover.kind == Pick::Kind::Face) m_hoverFaces = m_ctx.doc.softSurfaceFaces(m_hover.index);  // what a click selects
}

void SelectTool::paintOverlay(Overlay& out) const {
    // Indices can be stale for one frame after undo; re-check before using them.
    if (m_hover.kind == Pick::Kind::Face && m_hover.index < int(m_ctx.doc.faces().size())) {
        // All pieces of the surface together (a segmented face is one surface), not just the piece under the cursor.
        if (m_hoverFaces.empty()) out.highlightFace(m_hover.index, colors::kHover);
        for (int f : m_hoverFaces)
            if (f < int(m_ctx.doc.faces().size())) out.highlightFace(f, colors::kHover);
    } else if (m_hover.kind == Pick::Kind::Edge && m_hover.index < int(m_ctx.doc.edges().size())) {
        const Edge& e = m_ctx.doc.edges()[size_t(m_hover.index)];
        out.addLine(e.a, e.b, colors::kHover);
    }
}
