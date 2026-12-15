#include "tools/DimensionTool.h"

#include "tools/Inference.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kTolerancePx = 12.f;
const Vec4 kDimPreview(0.12f, 0.12f, 0.14f, 1.f);
const char* kAxisNames[3] = {"red (X)", "green (Y)", "blue (Z)"};

Vec4 axisColor(int axis) {
    if (axis == 0) return colors::kAxisX;
    if (axis == 1) return colors::kAxisY;
    if (axis == 2) return colors::kAxisZ;
    return kDimPreview;
}

bool hasMarker(SnapKind k) { return isFeature(k) || k == SnapKind::OnEdge || k == SnapKind::OnGuide; }
}  // namespace

Str DimensionTool::hint() const {
    return "Dimension: click two points (or click an edge to dimension all of it), then move out and click where the "
           "dimension line goes, or type the offset + Enter. X/Y/Z (arrows) measure only the red/green/blue part. "
           "The line snaps into line with neighboring dimensions (Shift: no snap). Esc steps back.";
}

Dimension DimensionTool::proto(const Vec3& b) const {
    Dimension d;
    d.a = m_a;
    d.b = b;
    d.axis = m_axis;
    return d;
}

Vec3 DimensionTool::measuredEnd() const {
    const Dimension d = proto(m_b);
    return d.a + d.measureDir() * d.along();
}

// A snap feature, else a point on a guide or edge, else the point on the surface under the cursor, else the ground.
bool DimensionTool::pointAt(const PointerEvent& ev, Vec3& out, SnapKind& kind) const {
    if (auto s = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = s->p;
        kind = s->kind;
        return true;
    }
    if (auto g = pickPointOnGuide(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = *g;
        kind = SnapKind::OnGuide;
        return true;
    }
    if (auto e = pickPointOnEdge(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx)) {
        out = *e;
        kind = SnapKind::OnEdge;
        return true;
    }
    const FaceHit f = pickFace(m_ctx.doc, ev.ray);
    if (f.valid()) {
        out = ev.ray.o + ev.ray.d * f.t;
        kind = SnapKind::OnFace;
        return true;
    }
    float t = 0.f;
    if (!rayPlane(ev.ray, Vec3(0, 0, 0), Vec3(0, 0, 1), t) || t > 5000.f) return false;
    out = ev.ray.o + ev.ray.d * t;
    kind = SnapKind::None;
    return true;
}

bool DimensionTool::offsetBasis(const Vec3& a, const Vec3& b, const Ray& ray, Vec3& uOut, float& sOut) {
    const Vec3 v = b - a;
    if (v.length() < 1e-6f) return false;
    const Vec3 dir = v.normalized();
    // Two directions square to the measured line: "up" (blue, made square to it) and the one across both. For a
    // vertical line: red and green.
    Vec3 u1 = Vec3(0, 0, 1) - dir * dir.z();
    if (u1.length() < 0.1f) u1 = Vec3(1, 0, 0) - dir * dir.x();
    u1 = u1.normalized();
    const Vec3 u2 = Vec3::crossProduct(dir, u1).normalized();
    // The offset runs along u in the plane spanned by the line and u; that plane's normal is the other direction.
    // Use the plane that faces the eye best (a floor edge seen from above: offset across the floor; seen from the
    // side: offset up).
    const Vec3 u = std::fabs(Vec3::dotProduct(u2, ray.d)) > std::fabs(Vec3::dotProduct(u1, ray.d)) ? u1 : u2;
    const Vec3 n = Vec3::crossProduct(dir, u).normalized();
    float t = 0.f;
    if (!rayPlane(ray, a, n, t) || t <= 0.f) return false;
    const Vec3 hit = ray.o + ray.d * t;
    uOut = u;
    sOut = Vec3::dotProduct(hit - a, u);
    return true;
}

Vec3 DimensionTool::offsetFor(const Vec3& a, const Vec3& b, const Ray& ray) {
    Vec3 u;
    float s = 0.f;
    return offsetBasis(a, b, ray, u, s) ? u * s : Vec3(0, 0, 0);
}

// The offset under the cursor, then snapped: into line with a neighboring dimension that measures the same direction
// (its dimension line on the same line as ours would be), or to the same distance out as one whose offset points the
// same way. Within 10 pixels; Shift turns it off.
void DimensionTool::updateOffset(const PointerEvent& ev) {
    m_snapDim = -1;
    const Vec3 a = m_a, b = measuredEnd();
    Vec3 u;
    float s = 0.f;
    if (!offsetBasis(a, b, ev.ray, u, s)) {
        m_offset = Vec3(0, 0, 0);
        return;
    }
    m_offset = u * s;
    if (ev.modifiers.testFlag(Mod::Shift)) return;
    const Vec3 dir = (b - a).normalized();
    const Vec3 n = Vec3::crossProduct(dir, u).normalized();
    float tRay = 0.f;
    rayPointDistance(ev.ray, a + m_offset, tRay);
    const float tol = pickTolerance(ev.ray, ev.pixelScale, std::max(tRay, 1e-3f), 10.f);
    const float lenScale = std::max(1e-3f, (b - a).length());
    float best = tol;
    const auto& dims = m_ctx.doc.dimensions();
    for (size_t i = 0; i < dims.size(); ++i) {
        const Dimension& dm = dims[i];
        if (dm.length() < 1e-5f) continue;
        if (std::fabs(Vec3::dotProduct(dm.measureDir(), dir)) < 0.999f) continue;  // measures another direction
        // In line: the neighbor's line lies in our offset plane; take the distance that puts ours on it.
        const Vec3 p = dm.lineA();
        if (std::fabs(Vec3::dotProduct(p - a, n)) < 0.002f + 0.002f * lenScale) {
            const float cand = Vec3::dotProduct(p - a, u);
            if (std::fabs(cand - s) < best && std::fabs(cand) > 1e-4f) {
                best = std::fabs(cand - s);
                m_offset = u * cand;
                m_snapDim = int(i);
                m_snapSameOffset = false;
            }
        }
        // Same distance out, on the side the cursor is.
        const float off = dm.offset.length();
        if (off > 1e-4f && std::fabs(Vec3::dotProduct(dm.offset / off, u)) > 0.999f) {
            const float cand = s >= 0.f ? off : -off;
            if (std::fabs(cand - s) < best) {
                best = std::fabs(cand - s);
                m_offset = u * cand;
                m_snapDim = int(i);
                m_snapSameOffset = true;
            }
        }
    }
}

void DimensionTool::mouseMove(const PointerEvent& ev) {
    if (m_stage == Stage::Offset) {
        updateOffset(ev);
        Str msg = Str("Dimension %1: click where the dimension line goes, or type the offset + Enter.")
                      .arg(lengthText(proto(m_b).length()));
        if (m_snapDim >= 0)
            msg = Str(m_snapSameOffset ? "Same offset as the %1 dimension - click to place (Shift: no snap)."
                                       : "In line with the %1 dimension - click to place (Shift: no snap).")
                      .arg(lengthText(m_ctx.doc.dimensions()[size_t(m_snapDim)].length()));
        m_ctx.status(msg);
        return;
    }
    m_hoverValid = pointAt(ev, m_hover, m_hoverKind);
    if (m_stage == Stage::Second && m_hoverValid)
        m_ctx.status(Str(m_axis < 0 ? "Length %1. Click the second point." : "Length %1 along %2. Click the second point.")
                         .arg(lengthText(proto(m_hover).length()), m_axis < 0 ? Str() : Str(kAxisNames[m_axis])));
}

void DimensionTool::keyPress(int key) {
    int axis = -1;
    if (key == Key::X || key == Key::Right) axis = 0;  // SketchUp's axis-lock keys
    else if (key == Key::Y || key == Key::Left) axis = 1;
    else if (key == Key::Z || key == Key::Up) axis = 2;
    else return;
    const int next = (m_axis == axis) ? -1 : axis;
    if (m_stage == Stage::Offset) {
        Dimension d = proto(m_b);
        d.axis = next;
        if (d.length() < 1e-5f) {
            m_ctx.status(Str("The two points are at the same %1 position: nothing to measure along it.").arg(Str(kAxisNames[axis])));
            return;
        }
    }
    m_axis = next;
    m_snapDim = -1;
    if (m_stage == Stage::Offset) {  // keep the line on the same side, square to the new direction
        const Vec3 dir = proto(m_b).measureDir();
        m_offset = m_offset - dir * Vec3::dotProduct(m_offset, dir);
    }
    m_ctx.status(m_axis < 0 ? Str("Dimension: the straight distance between the points.")
                            : Str("Dimension: only the %1 part of the distance (%2 again for the straight distance).")
                                  .arg(Str(kAxisNames[m_axis]), Str(m_axis == 0 ? "X" : m_axis == 1 ? "Y" : "Z")));
}

void DimensionTool::mousePress(const PointerEvent& ev) {
    if (m_stage == Stage::Offset) {
        updateOffset(ev);
        place(m_offset);
        return;
    }
    Vec3 p;
    SnapKind kind;
    if (!pointAt(ev, p, kind)) return;
    if (m_stage == Stage::First) {
        // A click on an edge away from its ends takes the whole edge.
        if (kind == SnapKind::OnEdge) {
            const EdgeHit e = pickEdge(m_ctx.doc, ev.ray, ev.pixelScale, kTolerancePx);
            if (e.valid()) {
                const Edge& edge = m_ctx.doc.edges()[size_t(e.index)];
                m_a = edge.a;
                m_b = edge.b;
                if (proto(m_b).length() < 1e-5f) m_axis = -1;  // the edge has no length along the chosen axis
                m_stage = Stage::Offset;
                updateOffset(ev);
                setValueBox("Offset");
                m_ctx.status(Str("Edge %1: move out and click where the dimension line goes, or type the offset.")
                                 .arg(lengthText(proto(m_b).length())));
                return;
            }
        }
        m_a = p;
        m_stage = Stage::Second;
        m_ctx.status("Click the second point. X/Y/Z measure only the red/green/blue part.");
        return;
    }
    // Second point.
    if ((p - m_a).length() < 1e-4f) {
        m_ctx.status("The second point is the first one: click another point.");
        return;
    }
    if (proto(p).length() < 1e-5f) {
        m_ctx.status(Str("The points are at the same %1 position: click another point, or press %2 again.")
                         .arg(Str(kAxisNames[m_axis]), Str(m_axis == 0 ? "X" : m_axis == 1 ? "Y" : "Z")));
        return;
    }
    m_b = p;
    m_stage = Stage::Offset;
    updateOffset(ev);
    setValueBox("Offset");
    m_ctx.status(Str("Dimension %1: move out and click where the dimension line goes, or type the offset + Enter.")
                     .arg(lengthText(proto(m_b).length())));
}

void DimensionTool::valueEdited(const Str& text) {
    float len = 0.f;
    if (m_stage == Stage::Offset && parseTypedLength(text, len))
        m_ctx.status(Str("Offset %1: press Enter.").arg(lengthText(std::fabs(len))));
}

bool DimensionTool::valueEntered(const Str& text) {
    if (m_stage != Stage::Offset) return false;
    float len = 0.f;
    if (!parseTypedLength(text, len)) {
        m_ctx.status("Type a distance for the offset (12, 30cm, 1'), then Enter.");
        return false;
    }
    // Along the way the mouse points; straight up (or across) if it points nowhere yet.
    Vec3 dir = m_offset;
    if (dir.length() < 1e-6f) {
        const Vec3 d = proto(m_b).measureDir();
        dir = Vec3(0, 0, 1) - d * d.z();
        if (dir.length() < 0.1f) dir = Vec3(1, 0, 0) - d * d.x();
    }
    place(dir.normalized() * len);
    return true;
}

void DimensionTool::place(const Vec3& offset) {
    Document before = m_ctx.doc;
    if (m_ctx.doc.addDimension(m_a, m_b, offset, m_axis) < 0) {
        m_ctx.status("Nothing to measure between these points.");
    } else {
        m_ctx.history.record(before);
        m_ctx.status(Str("Dimension %1 placed. Click the next first point; the Select tool picks it to move or delete it.")
                         .arg(lengthText(m_ctx.doc.dimensions().back().length())));
    }
    m_stage = Stage::First;
    m_axis = -1;  // like the Move tool's axis lock, it lasts for one dimension
    m_snapDim = -1;
    setValueBox("");
}

void DimensionTool::cancel() {
    if (m_stage == Stage::Offset) setValueBox("");
    m_stage = Stage::First;
    m_hoverValid = false;
    m_axis = -1;
    m_snapDim = -1;
}

void DimensionTool::paintOverlay(Overlay& out) const {
    if (m_stage != Stage::Offset && m_hoverValid && hasMarker(m_hoverKind)) {
        out.addMarker(m_hover, snapColor(m_hoverKind));
        if (m_stage == Stage::First) out.addLabel(m_hover, m_axis < 0 ? snapName(m_hoverKind) : Str(snapName(m_hoverKind)) + Str("  [") + Str(kAxisNames[m_axis]) + Str("]"));
    }
    if (m_stage == Stage::Second && m_hoverValid) {
        out.addMarker(m_a, colors::kSnap);
        const Dimension d = proto(m_hover);
        const Vec3 end = d.a + d.measureDir() * d.along();
        out.addLine(m_a, end, axisColor(m_axis));
        if (m_axis >= 0) out.addLine(end, m_hover, Vec4(0.6f, 0.6f, 0.6f, 1.f));  // the part that is not measured
        out.addLabel((m_a + end) * 0.5f, lengthText(d.length()));
    }
    if (m_stage == Stage::Offset) {  // the dimension as it will be placed
        Dimension d = proto(m_b);
        d.offset = m_offset;
        const Vec3 a = d.lineA(), b = d.lineB();
        const Vec4 c = axisColor(m_axis);
        out.addLine(d.a, a, kDimPreview);
        out.addLine(d.b, b, kDimPreview);
        out.addLine(a, b, c);
        out.addMarker(m_a, colors::kSnap);
        out.addMarker(m_b, colors::kSnap);
        out.addLabel((a + b) * 0.5f, lengthText(d.length()));
        if (m_snapDim >= 0 && m_snapDim < int(m_ctx.doc.dimensions().size())) {  // show the neighbor it lines up with
            const Dimension& nb = m_ctx.doc.dimensions()[size_t(m_snapDim)];
            const Vec3 na = nb.lineA(), nbb = nb.lineB();
            out.addLine(na, nbb, colors::kGuide);
            // a guide from our line to the nearer end of the neighbor's line
            const Vec3 mid = (a + b) * 0.5f;
            const Vec3 near = (na - mid).length() < (nbb - mid).length() ? na : nbb;
            const Vec3 ours = (near - a).length() < (near - b).length() ? a : b;
            out.addLine(ours, near, colors::kGuide);
            out.addMarker(near, colors::kGuide);
        }
    }
}
