#include "tools/MoveTool.h"

#include "core/Picking.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kDegToRad = 0.01745329251994329577f;
const Vec4 kGripBlue{0.10f, 0.35f, 0.95f, 1.f};
const Vec4 kGripRing{0.45f, 0.62f, 0.98f, 1.f};

// "45", "-30.5", "45°", "12,5" and "90 deg" are all fine.
bool parseAngleText(Str text, float& out) {
    text.remove("\xC2\xB0");  // degree sign (UTF-8)
    text.removeNoCase("deg");
    text.replace(',', '.');
    text = text.trimmed();
    if (text.isEmpty()) return false;
    bool ok = false;
    const float v = text.toFloat(&ok);
    if (!ok || !std::isfinite(v)) return false;
    out = v;
    return true;
}

Str degreesText(float v) { return Str::number(double(v), 'f', 1) + "\xC2\xB0"; }

// The selection's box (Document::selectionBox) is in its own axes: a point (x, y, z) in those axes is
// ax[0]*x + ax[1]*y + ax[2]*z in the world.
Vec3 boxToWorld(const Vec3 ax[3], const Vec3& q) { return ax[0] * q.x() + ax[1] * q.y() + ax[2] * q.z(); }
Vec3 worldToBox(const Vec3 ax[3], const Vec3& p) {
    return Vec3(Vec3::dotProduct(p, ax[0]), Vec3::dotProduct(p, ax[1]), Vec3::dotProduct(p, ax[2]));
}
}  // namespace

// ---------------------------------------------------------------- rotation grips

// Center, outward normal, the four grips and the face's two in-plane directions (unit) of one face of the
// selection's box. The box follows the selection's own axes (a 2x4 lying at an angle gets a box that lies with it,
// the same box the blue group outline shows), so the grips turn it about its own axes. False if nothing is
// selected or the face has no area.
bool MoveTool::gripFaceGeometry(const GripFace& gf, Vec3& center, Vec3& normal, Vec3 grips[4], Vec3& u, Vec3& v) const {
    Vec3 ax[3], lo, hi;
    if (!m_ctx.doc.selectionBox(ax, lo, hi)) return false;
    const int a = gf.axis, b = (a + 1) % 3, c = (a + 2) % 3;
    const Vec3 ext = hi - lo;
    const float eps = 1e-4f;
    if (ext[b] < eps || ext[c] < eps) return false;
    Vec3 q = (lo + hi) * 0.5f;
    q[a] = gf.high ? hi[a] : lo[a];
    center = boxToWorld(ax, q);
    normal = gf.high ? ax[a] : -ax[a];
    u = ax[b];
    v = ax[c];
    // SketchUp puts the grips near the middle of each side of the face, a little inside it.
    const float hb = ext[b] * 0.5f * 0.8f, hc = ext[c] * 0.5f * 0.8f;
    grips[0] = center + u * hb;
    grips[1] = center + v * hc;
    grips[2] = center - u * hb;
    grips[3] = center - v * hc;
    return true;
}

// The face of the selection's bounding box that the ray enters first (seen from outside).
bool MoveTool::faceUnderCursor(const Ray& worldRay, GripFace& out) const {
    Vec3 ax[3], lo, hi;
    if (!m_ctx.doc.selectionBox(ax, lo, hi)) return false;
    Ray ray = worldRay;  // the same ray in the box's axes (they are orthonormal: a rotation)
    ray.o = worldToBox(ax, worldRay.o);
    ray.d = worldToBox(ax, worldRay.d);
    const Vec3 ext = hi - lo;
    const float tol = 1e-4f + 0.002f * std::max({ext.x(), ext.y(), ext.z()});
    float best = 1e30f;
    bool found = false;
    for (int a = 0; a < 3; ++a) {
        const int b = (a + 1) % 3, c = (a + 2) % 3;
        if (ext[b] < 1e-4f || ext[c] < 1e-4f) continue;
        for (int side = 0; side < 2; ++side) {
            const bool high = side == 1;
            const float sign = high ? 1.f : -1.f;
            if (ray.d[a] * sign >= 0.f) continue;  // the face looks away from the ray
            const float plane = high ? hi[a] : lo[a];
            const float t = (plane - ray.o[a]) / ray.d[a];
            if (t <= 0.f || t >= best) continue;
            const Vec3 p = ray.o + ray.d * t;
            if (p[b] < lo[b] - tol || p[b] > hi[b] + tol || p[c] < lo[c] - tol || p[c] > hi[c] + tol) continue;
            best = t;
            out = GripFace{a, high};
            found = true;
        }
    }
    return found;
}

int MoveTool::gripUnderCursor(const PointerEvent& ev, const GripFace& gf) const {
    Vec3 center, normal, u, v, grips[4];
    if (!gripFaceGeometry(gf, center, normal, grips, u, v)) return -1;
    int best = -1;
    float bestD = 1e30f;
    for (int i = 0; i < 4; ++i) {
        float t = 0.f;
        const float d = rayPointDistance(ev.ray, grips[i], t);
        if (d <= pickTolerance(ev.ray, ev.pixelScale, t, 10.f) && d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

// Keeps the grips of the face shown while the cursor is on one of them; otherwise shows the face under the cursor
// (the top of the box when the cursor is not over it).
void MoveTool::updateGripHover(const PointerEvent& ev) {
    m_hoverGrip = -1;
    if (!m_ctx.doc.hasSelection()) return;
    Vec3 ax[3], lo, hi;
    if (m_ctx.doc.selectionBox(ax, lo, hi)) {
        float t = 0.f;
        rayPointDistance(ev.ray, boxToWorld(ax, (lo + hi) * 0.5f), t);
        m_gripPx = ev.ray.orthoPixel > 0.f ? ev.ray.orthoPixel : ev.pixelScale * std::max(t, 1e-3f);
    }
    const int keep = gripUnderCursor(ev, m_gripFace);
    if (keep >= 0) {
        m_hoverGrip = keep;
        return;
    }
    GripFace f;
    if (faceUnderCursor(ev.ray, f)) m_gripFace = f;
    else m_gripFace = GripFace{2, true};
    Vec3 c, n, u, v, g[4];
    if (!gripFaceGeometry(m_gripFace, c, n, g, u, v)) {  // flat in z: a side face instead
        for (int a : {0, 1}) {
            m_gripFace = GripFace{a, true};
            if (gripFaceGeometry(m_gripFace, c, n, g, u, v)) break;
        }
    }
    m_hoverGrip = gripUnderCursor(ev, m_gripFace);
}

// Signed angle (degrees, right-handed about the axis) from the grip clicked to the cursor, on the rotation plane.
float MoveTool::rotationAngleTo(const Ray& ray, bool freeAngle, bool& ok) const {
    ok = false;
    float t = 0.f;
    Vec3 p;
    if (rayPlane(ray, m_rotPivot, m_rotAxis, t)) {
        p = ray.o + ray.d * t;
    } else {  // looking along the plane: use the point of the ray closest to the pivot, projected
        rayPointDistance(ray, m_rotPivot, t);
        p = ray.o + ray.d * t;
        p = p - m_rotAxis * Vec3::dotProduct(p - m_rotPivot, m_rotAxis);
    }
    const Vec3 r0 = m_rotRef - m_rotPivot;
    const Vec3 c = p - m_rotPivot;
    if (c.length() < 1e-5f) return m_rotAngle;
    float deg = std::atan2(Vec3::dotProduct(m_rotAxis, Vec3::crossProduct(r0, c)), Vec3::dotProduct(r0, c)) * 57.29577951308232f;
    if (!freeAngle) deg = snapValue(deg, 15.f);
    ok = true;
    return deg;
}

void MoveTool::finishRotation() {
    if (m_rotating) setValueBox("");
    m_rotating = false;
    m_rotTyped = false;
    m_rotAngle = 0.f;
}

void MoveTool::commitRotation(float deg) {
    if (std::fabs(deg) >= 0.01f) {
        m_ctx.history.record(m_ctx.doc);
        m_ctx.doc.rotateSelected(m_rotPivot, m_rotAxis, deg);
        m_ctx.status(Str("Rotated %1 - click another grip to turn it again").arg(degreesText(deg)));
    }
    finishRotation();  // the selection stays, so the grips are there for the next turn
}

bool MoveTool::computeEnd(const PointerEvent& ev, Vec3& out, SnapKind& kind) const {
    kind = SnapKind::None;
    m_hasRef = false;
    if (m_axis >= 0) {
        Vec3 dir(0, 0, 0);
        dir[m_axis] = 1.f;
        float t = snapUnlessPicture(closestParamOnLine(ev.ray, m_base, dir), linearStep(), overPicture(m_ctx.doc, ev.ray));
        // As in SketchUp: a point under the cursor (end point, midpoint, center, a point on an edge or a guide)
        // decides how far along the axis the selection goes, so the grabbed point ends level with it. A move skips
        // the selection's own points (they move with it); a copy may use the original's.
        const bool skip = !m_copy;
        std::optional<Vec3> ref;
        SnapKind refKind = SnapKind::None;
        if (auto sp = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, 12.f, {}, skip)) {
            ref = sp->p;
            refKind = sp->kind;
        } else if (auto e = pickPointOnEdge(m_ctx.doc, ev.ray, ev.pixelScale, 12.f, skip)) {
            ref = *e;
            refKind = SnapKind::OnEdge;
        } else if (auto g = pickPointOnGuide(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = *g;
            refKind = SnapKind::OnGuide;
        }
        if (ref) {
            t = Vec3::dotProduct(*ref - m_base, dir);
            m_hasRef = true;
            m_refPoint = *ref;
            m_refKind = refKind;
        }
        out = m_base + dir * t;
        return true;
    }
    // Free direction: slide on the horizontal plane through the start point, or jump to a feature of
    // geometry at any height. A move leaves the selection's place, so it is skipped; a copy leaves the
    // original where it is, so its corners are fair targets (align the copy beside it, corner to corner).
    const SnapResult s = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(m_base.z()), false, /*skipSelected=*/!m_copy);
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
    // 5x, x5, *5 or 5* (as in SketchUp)
    auto mark = [](char c) { return c == 'x' || c == 'X' || c == '*'; };
    if (t.size() < 2) return false;
    if (mark(t.back())) t.pop_back();
    else if (mark(t.front())) t.erase(t.begin());
    else return false;
    for (char c : t)
        if (c < '0' || c > '9') return false;
    if (t.size() > 4) return false;
    n = std::atoi(t.c_str());
    return n >= 1;
}

void MoveTool::valueEdited(const Str& text) {
    if (m_rotating) {
        float v = 0.f;
        m_rotTyped = parseAngleText(text, v);  // empty or unreadable text hands control back to the mouse
        if (m_rotTyped) {
            m_rotTypedAngle = m_rotAngle = v;
            m_ctx.status(Str("Rotate angle: %1 (typed). Press Enter or click to apply.").arg(degreesText(v)));
        }
        return;
    }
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
    if (m_rotating) {
        float v = 0.f;
        if (!parseAngleText(text, v)) {
            m_ctx.status("Type the angle in degrees, for example 90 or -45.");
            return false;
        }
        commitRotation(v);
        return true;
    }
    int cnt = 0;
    if (!m_moving && m_canRepeat) {
        if (!parseCount(text, cnt)) {
            m_ctx.status("Type the number of copies with x or *, for example 5x or *5.");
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
            // Additive select toggles, and toggles a whole group at a time: pick only what is not selected yet, or a
            // copied group (all of whose parts are listed) would be turned on and off again and end up unselected.
            const Document& d = m_ctx.doc;
            for (int i : m_repEdges)
                if (i < int(d.edges().size()) && !d.edges()[size_t(i)].selected) m_ctx.doc.selectEdge(i, true);
            for (int i : m_repFaces)
                if (i < int(d.faces().size()) && !d.faces()[size_t(i)].selected) m_ctx.doc.selectFace(i, true);
            for (int i : m_repPoints)
                if (i < int(d.guidePoints().size()) && !d.guidePoints()[size_t(i)].selected) m_ctx.doc.selectGuidePoint(i, true);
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
    if (delta.x() == 0.f && delta.y() == 0.f && delta.z() == 0.f) {  // nothing to do; any other distance moves, however small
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
    if (m_rotating) {  // second click: apply the angle (a typed one wins)
        if (m_rotTyped) {
            commitRotation(m_rotTypedAngle);
            return;
        }
        bool ok = false;
        const float deg = rotationAngleTo(ev.ray, ev.modifiers.testFlag(Mod::Shift), ok);
        commitRotation(ok ? deg : m_rotAngle);
        return;
    }
    if (!m_moving && m_ctx.doc.hasSelection()) {  // a click on a rotation grip starts a turn
        updateGripHover(ev);
        Vec3 center, normal, u, v, grips[4];
        if (m_hoverGrip >= 0 && gripFaceGeometry(m_gripFace, center, normal, grips, u, v)) {
            if (m_canRepeat) m_canRepeat = false;
            m_rotating = true;
            m_rotPivot = center;
            m_rotAxis = normal;
            m_rotRef = grips[m_hoverGrip];
            m_rotAngle = 0.f;
            m_rotTyped = false;
            setValueBox("Angle");
            m_ctx.status("Rotate: move the mouse to turn (15\xC2\xB0 steps, Shift = free) and click, or type an angle + Enter. Esc cancels.");
            return;
        }
    }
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
    if (m_rotating) {
        if (!m_rotTyped) {
            bool ok = false;
            const float deg = rotationAngleTo(ev.ray, ev.modifiers.testFlag(Mod::Shift), ok);
            if (ok) m_rotAngle = deg;
            m_ctx.status(Str("Rotate angle: %1").arg(degreesText(m_rotAngle)));
        }
        return;
    }
    if (m_moving) {
        if (computeEnd(ev, m_end, m_endKind)) {
            m_end = applyTyped(m_end);
            if (!m_hasTyped)
                m_ctx.status(Str(m_copy ? "Copy mode ON - Move distance: %1%2" : "Move distance: %1%2")
                                 .arg(lengthText((m_end - m_base).length()),
                                      m_hasRef ? Str(" - level with: %1").arg(snapName(m_refKind)) : Str()));
        }
    } else {
        updateGripHover(ev);
        if (m_hoverGrip >= 0) {
            m_hover = {};
            m_ctx.status("Rotation grip: click to rotate the selection about this face's center");
            return;
        }
        m_hover = snapToPlane(m_ctx.doc, ev, DrawPlane::horizontal(0.f), false);
        if (isFeature(m_hover.kind)) m_ctx.status(snapName(m_hover.kind));
    }
}

void MoveTool::keyPress(int key) {
    // Shift may come before the first click too: the move that follows is a copy.
    if (!m_moving && !(key == Key::Shift && !m_rotating && m_ctx.doc.hasSelection())) return;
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
    finishRotation();
    m_hoverGrip = -1;
    finish();
    m_hover = {};
}

void MoveTool::paintOverlay(Overlay& out) const {
    if (m_rotating) {
        // The protractor: a circle through the grip about the axis, the zero direction, the current one and the arc.
        const Vec3 r0 = m_rotRef - m_rotPivot;
        const int n = 48;
        Vec3 prev = m_rotRef;
        for (int i = 1; i <= n; ++i) {
            const Vec3 p = rotatePoint(m_rotPivot + r0, m_rotPivot, m_rotAxis, 6.2831853f * float(i) / float(n));
            out.addLine(prev, p, kGripRing);
            prev = p;
        }
        const float rad = m_rotAngle * kDegToRad;
        const Vec3 cur = rotatePoint(m_rotRef, m_rotPivot, m_rotAxis, rad);
        out.addLine(m_rotPivot, m_rotRef, Vec4(0.6f, 0.6f, 0.6f, 1.f));
        out.addLine(m_rotPivot, cur, kGripBlue);
        const int steps = std::max(1, int(std::ceil(std::fabs(m_rotAngle) / 5.f)));
        prev = m_rotRef;
        for (int i = 1; i <= steps; ++i) {
            const Vec3 p = rotatePoint(m_rotRef, m_rotPivot, m_rotAxis, rad * float(i) / float(steps));
            out.addLine(prev, p, kGripBlue);
            prev = p;
        }
        out.addMarker(m_rotPivot, kGripBlue);
        out.addMarker(cur, colors::kHover);

        // Preview: the selection at its new angle. The model only changes on the click.
        for (const Edge& e : m_ctx.doc.edges())
            if (e.selected)
                out.addLine(rotatePoint(e.a, m_rotPivot, m_rotAxis, rad), rotatePoint(e.b, m_rotPivot, m_rotAxis, rad), colors::kPreview);
        for (const Face& f : m_ctx.doc.faces()) {
            if (!f.selected) continue;
            std::vector<Vec3> turned;
            turned.reserve(f.verts.size());
            for (const Vec3& v : f.verts) turned.push_back(rotatePoint(v, m_rotPivot, m_rotAxis, rad));
            out.addLoop(turned, colors::kPreview);
        }
        out.addLabel(cur, m_rotTyped ? degreesText(m_rotAngle) + Str(" (typed)") : degreesText(m_rotAngle));
        return;
    }

    if (!m_moving) {
        if (m_ctx.doc.hasSelection()) {  // the rotation grips
            Vec3 center, normal, u, v, grips[4];
            if (gripFaceGeometry(m_gripFace, center, normal, grips, u, v)) {
                const float arm = m_gripPx > 0.f ? m_gripPx * 7.f : 0.f;
                for (int i = 0; i < 4; ++i) {
                    const Vec4& c = (i == m_hoverGrip) ? colors::kHover : kGripBlue;
                    out.addMarker(grips[i], c);
                    if (arm > 0.f) {  // a "+" in the face
                        out.addLine(grips[i] - u * arm, grips[i] + u * arm, c);
                        out.addLine(grips[i] - v * arm, grips[i] + v * arm, c);
                    }
                }
                if (m_hoverGrip >= 0) {  // show the circle the grip would turn along
                    const Vec3 r0 = grips[m_hoverGrip] - center;
                    const int n = 48;
                    Vec3 prev = grips[m_hoverGrip];
                    for (int i = 1; i <= n; ++i) {
                        const Vec3 p = rotatePoint(center + r0, center, normal, 6.2831853f * float(i) / float(n));
                        out.addLine(prev, p, kGripRing);
                        prev = p;
                    }
                    out.addMarker(center, kGripBlue);
                }
            }
        }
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
    if (m_hasRef) {  // the point that sets the distance along the locked axis: marker, and a thin line to the end
        out.addLine(m_refPoint, m_end, Vec4(0.45f, 0.45f, 0.5f, 1.f));
        out.addMarker(m_refPoint, snapColor(m_refKind));
        out.addMarker(m_end, snapColor(m_refKind));
    }
}
