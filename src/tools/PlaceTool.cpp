#include "tools/PlaceTool.h"

#include <cmath>

PlaceTool::PlaceTool(ToolContext& ctx, Document part, std::string name, std::function<void()> onPlaced)
    : Tool(ctx), m_part(std::move(part)), m_name(std::move(name)), m_onPlaced(std::move(onPlaced)) {
    Vec3 lo, hi;
    if (m_part.bounds(lo, hi)) m_minZ = lo.z();
}

Str PlaceTool::hint() const {
    if (m_paste) return "Paste: click where the copy goes (its front-left corner; it snaps to corners and edges). Esc cancels.";
    return Str("Place \"%1\": click where its back-left corner goes (it snaps to corners and edges). Left/Right arrow turn it "
               "90 degrees, Esc cancels.").arg(m_name);
}

bool PlaceTool::target(const PointerEvent& ev, Vec3& offset, SnapKind& kind) const {
    const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(0.f), false);
    if (!s.valid) return false;
    kind = s.kind;
    const bool point = kind == SnapKind::Endpoint || kind == SnapKind::Midpoint || kind == SnapKind::Center || kind == SnapKind::GuidePoint;
    const float z = point && std::fabs(s.point.z()) > 1e-3f ? s.point.z() - m_minZ : 0.f;
    offset = Vec3(s.point.x(), s.point.y(), z);
    return true;
}

void PlaceTool::mouseMove(const PointerEvent& ev) {
    m_valid = target(ev, m_offset, m_kind);
    if (m_valid && isFeature(m_kind)) m_ctx.status(snapName(m_kind));
}

void PlaceTool::mousePress(const PointerEvent& ev) {
    Vec3 offset;
    SnapKind kind;
    if (!target(ev, offset, kind)) return;
    m_ctx.history.record(m_ctx.doc);
    m_ctx.doc.clearSelection();
    if (m_paste) {
        m_ctx.doc.pasteDocument(m_part, offset);
        m_ctx.status("Pasted");
    } else {
        const int id = m_ctx.doc.insertDocument(m_part, offset, m_turns);
        if (id >= 0) m_ctx.doc.setGroupName(id, m_name);  // the Outliner lists it by the part's name
        if (id >= 0 && !m_layer.empty()) {
            int layer = -1;
            for (const Layer& l : m_ctx.doc.layers())
                if (l.name == m_layer) layer = l.id;
            m_ctx.doc.setGroupLayer(id, layer >= 0 ? layer : m_ctx.doc.addLayer(m_layer));
        }
        m_ctx.status(Str("Placed %1 (one group: Move, Rotate or Delete it like any object)").arg(m_name));
    }
    m_valid = false;
    if (m_onPlaced) m_onPlaced();
}

void PlaceTool::keyPress(int key) {
    if (m_paste) return;
    if (key == Key::Left) m_turns = (m_turns + 1) % 4;
    else if (key == Key::Right) m_turns = (m_turns + 3) % 4;
    else return;
    m_ctx.status(Str("Turned to %1 degrees").arg(m_turns * 90));
}

void PlaceTool::paintOverlay(Overlay& out) const {
    if (!m_valid) return;
    auto place = [&](const Vec3& p) {
        float x = p.x(), y = p.y();
        for (int i = 0; i < m_turns; ++i) {
            const float t = x;
            x = -y;
            y = t;
        }
        return Vec3(x, y, p.z()) + m_offset;
    };
    size_t n = 0;
    for (const Edge& e : m_part.edges()) {
        if (++n > 20000) break;  // a huge part: show part of it
        out.addLine(place(e.a), place(e.b), colors::kPreview);
    }
    out.addMarker(m_offset + Vec3(0, 0, m_offset.z() != 0.f ? m_minZ : 0.f), snapColor(m_kind));
}
