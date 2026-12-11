#include "tools/FollowMeTool.h"

#include "core/Operations.h"
#include "core/Picking.h"

#include <cmath>

void FollowMeTool::mouseMove(const PointerEvent& ev) { m_hover = pickFace(m_ctx.doc, ev.ray).index; }

void FollowMeTool::mousePress(const PointerEvent& ev) {
    const FaceHit hit = pickFace(m_ctx.doc, ev.ray);
    if (!hit.valid()) return;
    const Face& f = m_ctx.doc.faces()[size_t(hit.index)];

    if (m_ctx.doc.selectedEdgeCount() == 0) {
        m_ctx.status("Follow Me: select the path edges first (Select tool), then click the profile face.");
        return;
    }

    Vec3 center;
    for (const Vec3& v : f.verts) center += v;
    center /= float(f.verts.size());

    const std::vector<Vec3> path = selectedPath(m_ctx.doc, center, f.verts);
    if (path.size() < 2) {
        m_ctx.status("Follow Me: the selected edges must form ONE connected chain without branches.");
        return;
    }
    const Vec3 n = f.normal();
    if (std::fabs(Vec3::dotProduct(path[0] - f.verts[0], n)) > 1e-2f) {
        m_ctx.status("Follow Me: the path must start on the profile face's plane.");
        return;
    }

    const Document before = m_ctx.doc;
    if (!followMe(m_ctx.doc, hit.index, path)) {
        m_ctx.doc = before;
        m_ctx.status("Follow Me: this profile cannot follow that path (the path may lie in the profile's plane).");
        return;
    }
    m_ctx.history.record(before);
    m_ctx.doc.clearSelection();
    m_ctx.status("Follow Me done.");
    m_hover = -1;
}

void FollowMeTool::paintOverlay(Overlay& out) const {
    if (m_hover >= 0) out.highlightFace(m_hover, colors::kHover);
}
