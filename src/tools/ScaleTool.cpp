#include "tools/ScaleTool.h"

#include "core/Operations.h"

#include <cmath>

bool ScaleTool::parseFactor(const Str& text, Vec3& out) {
    const StrList parts = text.trimmed().split(";,");
    if (parts.size() != 1 && parts.size() != 3) return false;
    float v[3];
    for (size_t i = 0; i < parts.size(); ++i) {
        Str t = parts[i].trimmed();
        bool percent = false;
        if (t.endsWith('%')) {
            percent = true;
            t.chop(1);
        } else if (t.endsWith('x') || t.endsWith('X')) {
            t.chop(1);
        }
        bool ok = false;
        v[i] = t.toFloat(&ok);
        if (!ok) return false;
        if (percent) v[i] /= 100.f;
        if (std::fabs(v[i]) < 1e-4f) return false;  // zero would flatten the object
    }
    out = parts.size() == 1 ? Vec3(v[0], v[0], v[0]) : Vec3(v[0], v[1], v[2]);
    return true;
}

Vec3 ScaleTool::factorNow() const {
    if (m_hasTyped) return m_typed;
    const float refLen = (m_ref - m_base).length();
    if (m_stage != Stage::Ref || refLen < 1e-4f) return Vec3(1, 1, 1);
    float f = (m_cursor - m_base).length() / refLen;
    f = std::round(f * 100.f) / 100.f;  // snap to 1%
    if (f < 0.01f) f = 0.01f;
    Vec3 out(f, f, f);
    if (m_axis >= 0) {
        out = Vec3(1, 1, 1);
        out[m_axis] = f;
    }
    return out;
}

void ScaleTool::finish() {
    if (m_autoSelected) m_ctx.doc.clearSelection();
    if (m_stage != Stage::Idle) setValueBox("");
    m_autoSelected = false;
    m_stage = Stage::Idle;
    m_axis = -1;
    m_hasTyped = false;
}

void ScaleTool::commit(const Vec3& factor) {
    if ((factor - Vec3(1, 1, 1)).length() < 1e-4f) {
        finish();
        return;
    }
    if (m_autoSelected) {
        Document before = m_ctx.doc;
        before.clearSelection();
        m_ctx.history.record(before);
    } else {
        m_ctx.history.record(m_ctx.doc);
    }
    scaleSelected(m_ctx.doc, m_base, factor);
    m_ctx.status(Str("Scaled by %1, %2, %3").arg(factor.x()).arg(factor.y()).arg(factor.z()));
    finish();
}

void ScaleTool::mousePress(const PointerEvent& ev) {
    if (m_stage == Stage::Idle) {
        m_autoSelected = false;
        if (!m_ctx.doc.hasSelection()) {
            const Pick p = pickEdgeOrFace(m_ctx.doc, ev.ray, ev.pixelScale);
            if (p.kind == Pick::Kind::None) {
                m_ctx.status("Scale: select something first, or click an object.");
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
        m_base = m_ref = m_cursor = s.point;
        m_stage = Stage::Base;
        m_hasTyped = false;
        setValueBox("Scale");
        m_ctx.status("Scale: click a reference point, or type a factor (2, 50%, 2,1,1).");
        return;
    }

    const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_base.z()), false, true);
    if (!s.valid) return;
    if (m_stage == Stage::Base) {
        if ((s.point - m_base).length() < 1e-3f) return;  // need a real reference length
        m_ref = m_cursor = s.point;
        m_stage = Stage::Ref;
        m_ctx.status("Scale: move the mouse and click to apply (1.00 = the reference length).");
        return;
    }
    m_cursor = s.point;
    commit(factorNow());
}

void ScaleTool::mouseMove(const PointerEvent& ev) {
    if (m_stage == Stage::Idle) {
        m_hover = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(0.f), false);
        if (isFeature(m_hover.kind)) m_ctx.status(snapName(m_hover.kind));
        return;
    }
    const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_base.z()), false, true);
    if (!s.valid) return;
    if (m_stage == Stage::Base) m_ref = s.point;
    else m_cursor = s.point;
    if (m_stage == Stage::Ref && !m_hasTyped) {
        const Vec3 f = factorNow();
        m_ctx.status(Str("Scale factor: %1").arg(f.x() != 1.f ? f.x() : (f.y() != 1.f ? f.y() : f.z())));
    }
}

void ScaleTool::keyPress(int key) {
    if (m_stage == Stage::Idle) return;
    int axis = -1;
    if (key == Key::X || key == Key::Right) axis = 0;  // arrows: SketchUp's axis-lock keys
    else if (key == Key::Y || key == Key::Left) axis = 1;
    else if (key == Key::Z || key == Key::Up) axis = 2;
    else return;
    m_axis = (m_axis == axis) ? -1 : axis;
    m_ctx.status(m_axis < 0 ? "Uniform scale" : "Stretching along one axis");
}

void ScaleTool::valueEdited(const Str& text) {
    if (m_stage == Stage::Idle) return;
    Vec3 f;
    m_hasTyped = parseFactor(text, f);
    if (m_hasTyped) {
        m_typed = f;
        m_ctx.status("Scale (typed). Press Enter to apply.");
    }
}

bool ScaleTool::valueEntered(const Str& text) {
    Vec3 f;
    if (m_stage == Stage::Idle || !parseFactor(text, f)) {
        m_ctx.status("Type a factor: 2, 50%, or 2,1,1 for x, y, z.");
        return false;
    }
    commit(f);
    return true;
}

void ScaleTool::cancel() {
    finish();
    m_hover = {};
}

void ScaleTool::paintOverlay(Overlay& out) const {
    if (m_stage == Stage::Idle) {
        if (m_hover.valid && isFeature(m_hover.kind)) out.addMarker(m_hover.point, snapColor(m_hover.kind));
        return;
    }
    out.addMarker(m_base, colors::kSnapCenter);
    out.addLine(m_base, m_stage == Stage::Base ? m_ref : m_cursor, Vec4(0.6f, 0.6f, 0.6f, 1.f));
    if (m_stage == Stage::Ref) out.addMarker(m_ref, colors::kSnap);

    const Vec3 f = factorNow();
    auto map = [&](const Vec3& p) {
        const Vec3 d = p - m_base;
        return m_base + Vec3(d.x() * f.x(), d.y() * f.y(), d.z() * f.z());
    };
    for (const Edge& e : m_ctx.doc.edges())
        if (e.selected) out.addLine(map(e.a), map(e.b), colors::kPreview);
    for (const GuidePoint& g : m_ctx.doc.guidePoints())
        if (g.selected) out.addMarker(map(g.p), colors::kPreview);
    for (const Face& fc : m_ctx.doc.faces()) {
        if (!fc.selected) continue;
        std::vector<Vec3> pts;
        for (const Vec3& v : fc.verts) pts.push_back(map(v));
        out.addLoop(pts, colors::kPreview);
    }
}
