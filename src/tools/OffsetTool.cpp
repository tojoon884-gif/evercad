#include "tools/OffsetTool.h"

#include "core/Operations.h"
#include "core/Picking.h"

#include <algorithm>
#include <cmath>

void OffsetTool::apply(float dist) {
    m_dist = dist;
    if (m_chainMode) {  // lines: only a preview, the document changes when the offset is committed
        m_valid = std::fabs(dist) >= 1e-4f && offsetChainPoints(m_chain, dist, m_preview);
        if (!m_valid) m_preview.clear();
        Str msg = Str("Offset: %1").arg(lengthText(std::fabs(dist)));
        if (!m_valid && std::fabs(dist) >= 1e-4f) msg += " (not possible: the lines would collapse)";
        m_ctx.status(msg);
        return;
    }
    m_ctx.doc = m_before;
    m_valid = std::fabs(dist) >= 1e-4f && offsetFace(m_ctx.doc, m_face, dist);
    if (!m_valid) m_ctx.doc = m_before;
    Str msg = Str("Offset: %1").arg(lengthText(std::fabs(dist)));
    if (!m_valid && std::fabs(dist) >= 1e-4f) msg += " (not possible: the outline would collapse)";
    m_ctx.status(msg);
}

void OffsetTool::commit() {
    if (m_chainMode) {
        if (m_valid) {
            m_ctx.history.record(m_ctx.doc);
            addOffsetChain(m_ctx.doc, m_chain, m_dist);
        }
        m_chainMode = false;
        m_preview.clear();
    } else if (m_valid) {
        m_ctx.history.record(m_before);  // the live model already holds the result
    } else {
        m_ctx.doc = m_before;
    }
    m_active = false;
    m_hasTyped = false;
    m_hover = -1;
    setValueBox("");
}

// Where the outline would go if it passed through the cursor (outward positive).
float OffsetTool::mouseDistance(const PointerEvent& ev) const {
    float t = 0.f;
    if (!rayPlane(ev.ray, m_planePoint, m_planeNormal, t)) return m_mouseDist;
    const Vec3 hit = ev.ray.o + ev.ray.d * t;
    return -Vec3::dotProduct(hit - m_edgePoint, m_inward);
}

int OffsetTool::lineUnderCursor(const PointerEvent& ev) const {
    const EdgeHit eh = pickEdge(m_ctx.doc, ev.ray, ev.pixelScale);
    if (!eh.valid()) return -1;
    const FaceHit fh = pickFace(m_ctx.doc, ev.ray);
    if (fh.valid() && eh.t > fh.t * 1.001f + 0.01f) return -1;  // hidden behind a face
    if (ev.modifiers.testFlag(Mod::Control) || m_ctx.doc.faceContainingEdge(eh.index) < 0) return eh.index;
    return -1;  // an edge of a face: the face is offset
}

bool OffsetTool::startChain(const PointerEvent& ev, int edgeIndex) {
    if (!findEdgeChain(m_ctx.doc, edgeIndex, ev.ray.d, m_chain) || m_chain.pts.size() < 2) return false;
    const size_t N = m_chain.pts.size();
    const size_t s = size_t(m_chain.clicked);
    const Vec3 dir = (m_chain.pts[(s + 1) % N] - m_chain.pts[s]).normalized();
    m_planePoint = m_chain.pts[s];
    m_planeNormal = m_chain.normal;
    m_edgePoint = m_chain.pts[s];
    m_inward = Vec3::crossProduct(m_chain.normal, dir).normalized() * -1.f;  // "outward" = to the left of the chain
    m_chainMode = true;
    m_preview.clear();
    m_face = -1;
    m_dist = m_mouseDist = 0.f;
    m_valid = false;
    m_hasTyped = false;
    m_active = true;
    setValueBox("Offset");
    return true;
}

void OffsetTool::mousePress(const PointerEvent& ev) {
    if (m_active) {
        commit();
        return;
    }
    const int line = lineUnderCursor(ev);
    if (line >= 0 && startChain(ev, line)) return;
    const FaceHit hit = pickFace(m_ctx.doc, ev.ray);
    if (!hit.valid()) return;
    const Face& f = m_ctx.doc.faces()[size_t(hit.index)];
    const Vec3 click = ev.ray.o + ev.ray.d * hit.t;
    const Vec3 n = f.normal();

    // Nearest edge of the face to the click: the cursor's distance is measured from it.
    float best = 1e30f;
    const size_t c = f.verts.size();
    for (size_t i = 0; i < c; ++i) {
        const Vec3 a = f.verts[i], b = f.verts[(i + 1) % c];
        const Vec3 e = b - a;
        const float len2 = e.lengthSquared();
        if (len2 < 1e-12f) continue;
        const float s = std::clamp(Vec3::dotProduct(click - a, e) / len2, 0.f, 1.f);
        const float d = (a + e * s - click).length();
        if (d < best) {
            best = d;
            m_edgePoint = a;
            m_inward = Vec3::crossProduct(n, e.normalized()).normalized();
        }
    }
    m_before = m_ctx.doc;
    m_face = hit.index;
    m_planePoint = f.verts[0];
    m_planeNormal = n;
    m_dist = m_mouseDist = 0.f;
    m_valid = false;
    m_hasTyped = false;
    m_active = true;
    setValueBox("Offset");
}

void OffsetTool::mouseMove(const PointerEvent& ev) {
    if (!m_active) {
        m_hoverEdge = lineUnderCursor(ev);
        m_hover = m_hoverEdge >= 0 ? -1 : pickFace(m_ctx.doc, ev.ray).index;
        return;
    }
    m_mouseDist = snapValue(mouseDistance(ev), linearStep());
    if (m_hasTyped) {
        const float side = m_mouseDist < 0.f ? -1.f : (m_mouseDist > 0.f ? 1.f : -1.f);  // default: inward
        apply(side * m_typedLen);
    } else {
        apply(m_mouseDist);
    }
}

void OffsetTool::valueEdited(const Str& text) {
    if (!m_active) return;
    float v = 0.f;
    m_hasTyped = parseTypedLength(text, v);
    if (m_hasTyped) {
        m_typedLen = v;
        const float side = m_mouseDist > 0.f ? 1.f : -1.f;
        apply(side * v);
    }
}

bool OffsetTool::valueEntered(const Str& text) {
    float v = 0.f;
    if (!m_active || !parseTypedLength(text, v) || std::fabs(v) < 1e-4f) {
        m_ctx.status("Type an offset distance, for example 0.2 or 10cm.");
        return false;
    }
    const float side = m_mouseDist > 0.f ? 1.f : -1.f;
    apply(side * v);
    commit();
    return true;
}

void OffsetTool::cancel() {
    if (m_active) {
        if (!m_chainMode) m_ctx.doc = m_before;
        setValueBox("");
    }
    m_active = false;
    m_chainMode = false;
    m_preview.clear();
    m_hasTyped = false;
    m_hover = -1;
    m_hoverEdge = -1;
}

void OffsetTool::paintOverlay(Overlay& out) const {
    if (m_active && m_chainMode) {
        const size_t N = m_chain.pts.size();
        const size_t segs = m_chain.closed ? N : N - 1;
        for (size_t i = 0; i < segs; ++i) out.addLine(m_chain.pts[i], m_chain.pts[(i + 1) % N], colors::kHover);
        if (m_valid && m_preview.size() == N)
            for (size_t i = 0; i < segs; ++i) out.addLine(m_preview[i], m_preview[(i + 1) % N], colors::kPreview);
        return;
    }
    if (m_active) return;
    if (m_hoverEdge >= 0 && m_hoverEdge < int(m_ctx.doc.edges().size())) {
        EdgeChain ch;
        if (findEdgeChain(m_ctx.doc, m_hoverEdge, Vec3(0, 0, -1), ch)) {
            const size_t N = ch.pts.size();
            const size_t segs = ch.closed ? N : N - 1;
            for (size_t i = 0; i < segs; ++i) out.addLine(ch.pts[i], ch.pts[(i + 1) % N], colors::kHover);
        }
    } else if (m_hover >= 0) {
        out.highlightFace(m_hover, colors::kHover);
    }
}
