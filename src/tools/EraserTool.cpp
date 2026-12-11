#include "tools/EraserTool.h"

#include <algorithm>
#include <cmath>

// The point of the edge nearest to the cursor ray.
static Vec3 closestOnEdge(const Edge& e, const Ray& ray) {
    const Vec3 v = e.b - e.a, w0 = ray.o - e.a;
    const float A = Vec3::dotProduct(ray.d, ray.d), B = Vec3::dotProduct(ray.d, v), C = Vec3::dotProduct(v, v);
    const float D = Vec3::dotProduct(ray.d, w0), E = Vec3::dotProduct(v, w0);
    const float den = A * C - B * B;
    const float s = (C < 1e-12f || std::fabs(den) < 1e-9f) ? 0.f : (A * E - B * D) / den;
    return e.a + v * std::clamp(s, 0.f, 1.f);
}

// What the eraser would take under the cursor: a line (picked generously, as long as no face hides it), or a group
// the cursor is on. Never a face on its own: as in SketchUp, a surface goes away only with the lines around it, so a
// click a little beside a line cannot eat the surface next to it.
Pick EraserTool::target(const PointerEvent& ev) const {
    const Document& doc = m_ctx.doc;
    const EdgeHit e = pickEdge(doc, ev.ray, ev.pixelScale, 12.f);
    const FaceHit f = pickFace(doc, ev.ray);
    Pick p;
    if (e.valid() && !hiddenFromEye(doc, ev.ray.o, closestOnEdge(doc.edges()[size_t(e.index)], ev.ray))) {
        p.kind = Pick::Kind::Edge;
        p.index = e.index;
    } else if (f.valid() && doc.unitOf(doc.faces()[size_t(f.index)].group) >= 0) {
        p.kind = Pick::Kind::Face;  // a face of a closed group: the whole group
        p.index = f.index;
    }
    return p;
}

bool EraserTool::eraseAt(const PointerEvent& ev, bool facesToo) {
    Document& doc = m_ctx.doc;
    const Pick p = target(ev);
    if (p.kind == Pick::Kind::None) return false;
    if (p.kind == Pick::Kind::Face) {
        if (!facesToo) return false;  // a sweep only takes lines, so dragging across a group does not eat it
    }
    if (!m_recorded) {
        m_ctx.history.record(doc);
        m_recorded = true;
    }
    // Selecting the element first gives the same result as Select + Delete: a whole group when it is in one,
    // and faces bounded by a deleted line are rebuilt from the lines left.
    doc.clearSelection();
    if (p.kind == Pick::Kind::Edge) doc.selectEdge(p.index, false);
    else doc.selectFace(p.index, false);
    m_erased += doc.eraseSelected();
    doc.clearSelection();
    m_hover = {};
    return true;
}

void EraserTool::mousePress(const PointerEvent& ev) {
    m_down = true;
    m_recorded = false;
    m_erased = 0;
    eraseAt(ev, true);
}

void EraserTool::mouseMove(const PointerEvent& ev) {
    if (m_down) {
        eraseAt(ev, false);
        return;
    }
    m_hover = target(ev);
}

void EraserTool::mouseRelease(const PointerEvent&) {
    if (m_down && m_erased > 0) m_ctx.status(Str("Erased %1 objects").arg(m_erased));
    m_down = false;
    m_recorded = false;
    m_erased = 0;
}

void EraserTool::paintOverlay(Overlay& out) const {
    const Document& doc = m_ctx.doc;
    if (m_hover.kind == Pick::Kind::Edge && m_hover.index < int(doc.edges().size())) {
        const Edge& e = doc.edges()[size_t(m_hover.index)];
        out.addLine(e.a, e.b, colors::kDelete);
    } else if (m_hover.kind == Pick::Kind::Face && m_hover.index < int(doc.faces().size())) {
        out.highlightFace(m_hover.index, colors::kDelete);
    }
}
