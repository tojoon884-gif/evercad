#include "tools/PushPullTool.h"

#include "core/Operations.h"
#include "core/PushPull.h"
#include <cmath>
#include "core/Picking.h"
#include "tools/Inference.h"

void PushPullTool::apply(float dist) {
    m_dist = dist;
    m_ctx.doc = m_before;
    // The whole surface (the faces joined without drawn lines) is swept, and every plane it touches is rebuilt from
    // its lines (core/PushPull.h): a face drawn on a wall digs a pocket or a hole, a wall pushed into another one or
    // back onto its own far side cancels out, a lone face becomes a box. A push into a solid stops at its far side.
    float applied = dist;
    pushPull(m_ctx.doc, m_faces.empty() ? std::vector<int>{m_face} : m_faces, m_dist, &applied);
    m_ctx.doc.clearSelection();  // the geometry changed: a selection left over would keep old lines highlighted
    const bool limited = std::fabs(applied) > 1e-6f && std::fabs(applied - dist) > 1e-5f;
    Str msg = Str("Push/Pull distance: %1").arg(lengthText(limited ? applied : m_dist));
    if (limited) msg += Str(",   limited to the far side of the solid");
    if (m_hasRef) msg += Str(",   reference: %1").arg(m_refText);
    m_ctx.status(msg);
}

void PushPullTool::commit() {
    m_pulling = false;
    m_hasRef = false;
    m_hasTyped = false;
    m_hover = -1;
    m_hoverFaces.clear();
    setValueBox("");
    if (std::fabs(m_dist) < 1e-4f) {
        m_ctx.doc = m_before;
    } else {
        m_ctx.history.record(m_before);  // the live model already holds the result
    }
}

void PushPullTool::valueEdited(const Str& text) {
    if (!m_pulling) return;
    float v = 0.f;
    m_hasTyped = parseTypedLength(text, v);
    if (m_hasTyped) {
        m_hasRef = false;
        apply(typedToDist(v));
    }
}

bool PushPullTool::valueEntered(const Str& text) {
    float v = 0.f;
    if (!m_pulling || !parseTypedLength(text, v)) {
        m_ctx.status("Type a distance, for example 2, 50cm or 3'. It goes the way you pulled; negative goes the other way.");
        return false;
    }
    apply(typedToDist(v));
    commit();
    return true;
}

void PushPullTool::mousePress(const PointerEvent& ev) {
    if (!m_pulling) {
        const FaceHit hit = pickFace(m_ctx.doc, ev.ray);
        if (!hit.valid()) return;
        m_before = m_ctx.doc;
        m_face = hit.index;
        m_faces = m_ctx.doc.softSurfaceFaces(hit.index);
        m_normal = m_ctx.doc.faces()[size_t(hit.index)].normal();
        m_origin = ev.ray.o + ev.ray.d * hit.t;
        m_t0 = closestParamOnLine(ev.ray, m_origin, m_normal);
        m_dist = 0.f;
        m_mouseDist = 0.f;
        m_pulling = true;
        m_hasTyped = false;
        m_hasRef = false;
        setValueBox("Distance");
        return;
    }
    commit();
}

void PushPullTool::mouseMove(const PointerEvent& ev) {
    if (m_pulling) {
        if (m_hasTyped) return;  // the typed distance wins until it is cleared
        const float t = closestParamOnLine(ev.ray, m_origin, m_normal);
        float dist = snapValue(t - m_t0, linearStep());

        // Reference: use another object (or a guide) under the cursor to set the length. Looked up
        // in the model as it was before the pull, so the preview cannot snap to itself.
        m_hasRef = false;
        if (auto sp = pickSnapPoint(m_before, ev.ray, ev.pixelScale, 12.f)) {
            m_refPoint = sp->p;
            m_refKind = sp->kind;
            m_refText = snapName(sp->kind);
            m_hasRef = true;
        } else if (auto e = pickPointOnEdge(m_before, ev.ray, ev.pixelScale, 12.f)) {
            // Any point along an edge of another object, e.g. the top edge of the far side of a wall.
            m_refPoint = *e;
            m_refKind = SnapKind::OnEdge;
            m_refText = "edge of another object";
            m_hasRef = true;
        } else if (auto g = pickPointOnGuide(m_before, ev.ray, ev.pixelScale, 12.f)) {
            m_refPoint = *g;
            m_refKind = SnapKind::OnGuide;
            m_refText = snapName(SnapKind::OnGuide);
            m_hasRef = true;
        } else {
            // A face facing the same way as the pulled one (the top of a neighboring box):
            // pull to the height of its plane.
            const FaceHit h = pickFace(m_before, ev.ray);
            if (h.valid() && h.index != m_face) {
                const Face& f = m_before.faces()[size_t(h.index)];
                if (std::fabs(Vec3::dotProduct(f.normal(), m_normal)) > 0.999f) {
                    m_refPoint = m_origin + m_normal * Vec3::dotProduct(f.verts[0] - m_origin, m_normal);
                    m_refKind = SnapKind::Endpoint;
                    m_refText = "face of another object";
                    m_hasRef = true;
                }
            }
        }
        // The far side of what is being pushed into (the back of a wall): when the face would end up
        // close to the plane of a parallel face behind or in front of it, jump exactly onto that plane.
        if (!m_hasRef) {
            const Face& pf = m_before.faces()[size_t(m_face)];
            Vec3 cen(0, 0, 0);
            for (const Vec3& v : pf.verts) cen += v;
            cen = cen * (1.f / float(pf.verts.size()));
            const float tol = pickTolerance(ev.ray, ev.pixelScale, (m_origin - ev.ray.o).length(), 14.f);
            float bestDiff = tol;
            for (size_t j = 0; j < m_before.faces().size(); ++j) {
                if (int(j) == m_face) continue;
                const Face& G = m_before.faces()[j];
                const Vec3 gn = G.normal();
                if (std::fabs(Vec3::dotProduct(gn, m_normal)) < 0.999f) continue;
                const float planeDist = Vec3::dotProduct(G.verts[0] - m_origin, m_normal);
                if (std::fabs(planeDist) < 1e-3f) continue;  // coplanar: the surrounding surface itself
                const Vec3 p = cen + m_normal * (planeDist - Vec3::dotProduct(cen - m_origin, m_normal));
                bool inside = true;
                for (size_t k = 0; k < G.verts.size() && inside; ++k) {
                    const Vec3 e = G.verts[(k + 1) % G.verts.size()] - G.verts[k];
                    if (Vec3::dotProduct(Vec3::crossProduct(e, p - G.verts[k]), gn) < -1e-3f * e.length())
                        inside = false;
                }
                if (!inside || std::fabs(planeDist - dist) >= bestDiff) continue;
                bestDiff = std::fabs(planeDist - dist);
                m_refPoint = m_origin + m_normal * planeDist;
                m_refKind = SnapKind::Endpoint;
                m_refText = "opposite face";
                m_hasRef = true;
            }
        }
        if (m_hasRef) dist = Vec3::dotProduct(m_refPoint - m_origin, m_normal);
        // The direction a typed distance goes: the preview's, or the raw mouse's while a reference holds it at 0.
        m_mouseDist = std::fabs(dist) > 1e-6f ? dist : t - m_t0;
        apply(dist);
    } else {
        m_hover = pickFace(m_ctx.doc, ev.ray).index;
        m_hoverFaces.clear();
        if (m_hover >= 0) m_hoverFaces = m_ctx.doc.softSurfaceFaces(m_hover);
    }
}

void PushPullTool::cancel() {
    if (m_pulling) {
        m_ctx.doc = m_before;
        setValueBox("");
    }
    m_pulling = false;
    m_hasTyped = false;
    m_hover = -1;
    m_hoverFaces.clear();
    m_faces.clear();
}

void PushPullTool::paintOverlay(Overlay& out) const {
    if (!m_pulling && m_hover >= 0) {
        if (m_hoverFaces.empty()) out.highlightFace(m_hover, colors::kHover);
        for (int f : m_hoverFaces)
            if (f < int(m_ctx.doc.faces().size())) out.highlightFace(f, colors::kHover);
    }
    if (m_pulling) {
        out.addLine(m_origin, m_origin + m_normal * m_dist, Vec4(0.6f, 0.6f, 0.6f, 1.f));  // the pull
        if (m_hasRef && !m_hasTyped) {
            out.addMarker(m_refPoint, snapColor(m_refKind));
            // From the reference point to where the face ends up, so the match is visible.
            out.addLine(m_refPoint, m_origin + m_normal * m_dist, colors::kGuide);
        }
    }
}
