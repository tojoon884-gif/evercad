#include "tools/PaintTool.h"

namespace {
Vec4 toVec4(const Color& c) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f}; }
}  // namespace

void PaintTool::mousePress(const PointerEvent& ev) {
    const Pick p = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
    if (p.kind == Pick::Kind::None) return;

    const bool remove = ev.modifiers.testFlag(Mod::Alt);
    const Color c = remove ? Color() : m_ctx.paintColor;

    const bool wholeSurface = p.kind == Pick::Kind::Face && !ev.modifiers.testFlag(Mod::Control);
    std::vector<int> targets;
    if (p.kind == Pick::Kind::Face) {
        if (wholeSurface) targets = m_ctx.doc.coplanarConnectedFaces(p.index);
        else targets.push_back(p.index);
    }

    // Skip no-op clicks so they don't fill the undo stack.
    bool same = true;
    if (p.kind == Pick::Kind::Edge) same = m_ctx.doc.edges()[size_t(p.index)].color == c;
    else
        for (int f : targets) same = same && m_ctx.doc.faces()[size_t(f)].color == c;
    if (same) return;

    m_ctx.history.record(m_ctx.doc);
    if (p.kind == Pick::Kind::Edge) {
        m_ctx.doc.paintEdge(p.index, c);
    } else {
        // The whole surface: every connected face in the same plane (a wall front with its doors and pockets);
        // with Ctrl just the clicked face.
        for (int f : targets) m_ctx.doc.paintFace(f, c);
    }
}

void PaintTool::mouseMove(const PointerEvent& ev) {
    m_hover = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
    m_hoverFaces.clear();
    if (m_hover.kind == Pick::Kind::Face)
        m_hoverFaces = ev.modifiers.testFlag(Mod::Control) ? std::vector<int>{m_hover.index}
                                                                  : m_ctx.doc.coplanarConnectedFaces(m_hover.index);
}

void PaintTool::paintOverlay(Overlay& out) const {
    // Indices can be stale for one frame after undo; re-check before using them.
    if (m_hover.kind == Pick::Kind::Face && m_hover.index < int(m_ctx.doc.faces().size())) {
        for (int f : m_hoverFaces)
            if (f < int(m_ctx.doc.faces().size())) out.highlightFace(f, toVec4(m_ctx.paintColor));
    } else if (m_hover.kind == Pick::Kind::Edge && m_hover.index < int(m_ctx.doc.edges().size())) {
        const Edge& e = m_ctx.doc.edges()[size_t(m_hover.index)];
        out.addLine(e.a, e.b, toVec4(m_ctx.paintColor));
    }
}
