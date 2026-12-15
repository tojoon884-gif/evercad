#include "tools/LineTool.h"

#include "core/Operations.h"

#include <cmath>
#include <limits>

namespace {
// Where the line start + t dir meets an edge of the model (in 3D, inside the edge) near the cursor: the best such
// point (score = distance from the cursor in pick tolerances, below `best` to count). E.g. a plumb line from a
// rafter's top corner meets the rafter's lower edge, though another board's edge crosses there on screen.
bool lineMeetsEdgeNearCursor(const Document& doc, const PointerEvent& ev, const Vec3& start, const Vec3& dir, float tolPx,
                             Vec3& out, float& best) {
    bool found = false;
    for (const Edge& e : doc.edges()) {
        if (!doc.canSnap(e)) continue;
        const Vec3 ab = e.b - e.a;
        const float len2 = ab.lengthSquared();
        if (len2 < 1e-10f) continue;
        const Vec3 w = start - e.a;
        const float b = Vec3::dotProduct(dir, ab), d = Vec3::dotProduct(dir, w), ee = Vec3::dotProduct(ab, w);
        const float den = len2 - b * b;  // dir is unit
        if (den < 1e-9f * len2) continue;  // parallel
        const float t = (b * ee - len2 * d) / den;
        const float v = (ee - b * d) / den;
        if (v < -1e-4f || v > 1.f + 1e-4f) continue;
        const Vec3 p1 = start + dir * t, p2 = e.a + ab * v;
        if ((p1 - p2).length() > 1e-3f || (p2 - start).length() < 1e-3f) continue;  // they do not meet, or at the start
        float rt;
        const float dist = rayPointDistance(ev.ray, p2, rt);
        if (rt <= 0.f) continue;
        const float tol = pickTolerance(ev.ray, ev.pixelScale, rt, tolPx);
        if (dist > tol || dist / tol >= best) continue;
        best = dist / tol;
        out = p2;
        found = true;
    }
    return found;
}

bool pointFeature(SnapKind k) {
    return k == SnapKind::Endpoint || k == SnapKind::Midpoint || k == SnapKind::Center || k == SnapKind::Intersection ||
           k == SnapKind::GuidePoint;
}

// How close p is to the cursor, in pick tolerances.
float cursorScore(const PointerEvent& ev, const Vec3& p, float tolPx) {
    float rt;
    const float dist = rayPointDistance(ev.ray, p, rt);
    if (rt <= 0.f) return std::numeric_limits<float>::max();
    return dist / pickTolerance(ev.ray, ev.pixelScale, rt, tolPx);
}
}  // namespace

Str LineTool::hint() const {
    return "Line: click the start point, then each next point. Lines are free in 3D: they snap to points, edges and faces anywhere and to the red/green/blue axes, otherwise they follow the horizontal plane of the start point (or the plane facing you when you look from the side). X/Y/Z or arrow keys lock an axis; tap Shift to freeze the current direction and tap it again to release; with a direction locked, move onto another object's point (end point, midpoint, edge...) to end the line level with it; Esc ends the chain.";
}

bool LineTool::computeEnd(const PointerEvent& ev, Vec3& out, SnapKind& kind) const {
    kind = SnapKind::None;
    m_inferred = -1;
    m_inferKind = 0;
    m_hasRef = false;
    if (m_dirLocked || m_axis >= 0) {
        Vec3 dir(0, 0, 0);
        if (m_dirLocked) dir = m_lockDir;
        else dir[m_axis] = 1.f;
        float t = snapUnlessPicture(closestParamOnLine(ev.ray, m_start, dir), linearStep(), overPicture(m_ctx.doc, ev.ray));
        // Use another object to decide the length: a point under the cursor (end point, midpoint, center, guide
        // point, a point on another edge or guide) is projected onto the locked line, so the new line ends level
        // with it, e.g. as long as a neighbouring line is.
        std::optional<Vec3> ref;
        SnapKind refKind = SnapKind::None;
        if (auto sp = pickSnapPoint(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = sp->p;
            refKind = sp->kind;
        } else if (auto e = pickPointOnEdge(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = *e;
            refKind = SnapKind::OnEdge;
        } else if (auto g = pickPointOnGuide(m_ctx.doc, ev.ray, ev.pixelScale, 12.f)) {
            ref = *g;
            refKind = SnapKind::OnGuide;
        }
        // A point level with the start (an edge of the face the line stands on, seen behind it) would give no length
        // at all: then the cursor decides, not that point.
        if (ref && std::fabs(Vec3::dotProduct(*ref - m_start, dir)) < 1e-3f) ref.reset();
        // Where the locked line itself meets an edge near the cursor, the end goes exactly there (unless a real
        // point under the cursor is closer to it).
        {
            float best = ref && pointFeature(refKind) ? cursorScore(ev, *ref, 12.f) : std::numeric_limits<float>::max();
            Vec3 x;
            if (lineMeetsEdgeNearCursor(m_ctx.doc, ev, m_start, dir.normalized(), 12.f, x, best)) {
                out = x;
                kind = SnapKind::Intersection;
                return true;
            }
        }
        if (ref) {
            t = Vec3::dotProduct(*ref - m_start, dir);
            m_hasRef = true;
            m_refPoint = *ref;
            m_refKind = refKind;
        }
        out = m_start + dir * t;
        return true;
    }
    // Free direction. Snap to any vertex, edge, guide or face under the cursor, wherever it is (the line is not
    // confined to the surface it started on). With nothing under the cursor slide on the horizontal plane
    // through the start point, or, when looking along it, on the vertical plane facing the camera.
    DrawPlane plane = DrawPlane::horizontal(m_start.z());
    if (std::fabs(ev.ray.d.z()) < 0.2f) {
        const Vec3 facing(-ev.ray.d.x(), -ev.ray.d.y(), 0.f);
        if (facing.length() > 1e-4f) plane = DrawPlane::fromNormal(m_start, facing.normalized());
    }
    const SnapResult s = snapToPlane(m_ctx.doc, ev, plane, /*vertexMustBeOnPlane=*/false);
    if (!s.valid) return false;
    out = s.point;
    kind = s.kind;
    m_inferKind = 0;

    // The directions the line can snap to by itself: red, green, blue, and the edge inferences of the start point.
    struct Candidate {
        Vec3 dir;
        int axis;      // 0..2 world axis, -1 an edge inference
        int edgeKind;  // 1 perpendicular, 2 parallel
    };
    std::vector<Candidate> candidates = {{Vec3(1, 0, 0), 0, 0}, {Vec3(0, 1, 0), 1, 0}, {Vec3(0, 0, 1), 2, 0}};
    for (const EdgeInference& ei : m_edgeDirs) candidates.push_back({ei.dir, -1, ei.perpendicular ? 1 : 2});

    // On an edge: where one of those directions crosses it, or the foot of the perpendicular from the start onto
    // it, when that point is near the cursor (e.g. a line across a turned box's top, square to both long edges).
    {
        // a real point under the cursor wins unless one of these is nearer to the cursor
        float best = pointFeature(kind) ? cursorScore(ev, out, 10.f) : std::numeric_limits<float>::max();
        Vec3 bestPoint;
        int bestAxis = -1, bestKind = 0;
        auto consider = [&](const Vec3& x, int axis, int edgeKind) {
            if ((x - m_start).length() < 1e-3f) return;
            float rt;
            const float dist = rayPointDistance(ev.ray, x, rt);
            if (rt <= 0.f) return;
            const float tol = pickTolerance(ev.ray, ev.pixelScale, rt, 10.f);
            if (dist > tol || dist / tol >= best) return;
            best = dist / tol;
            bestPoint = x;
            bestAxis = axis;
            bestKind = edgeKind;
        };
        bool foot = false;
        if (kind == SnapKind::OnEdge)
            for (int ei : edgesThrough(m_ctx.doc, out)) {  // the foot of the perpendicular from the start
                const Edge& e = m_ctx.doc.edges()[size_t(ei)];
                const Vec3 ab = e.b - e.a;
                const float u = Vec3::dotProduct(m_start - e.a, ab) / ab.lengthSquared();
                const float before = best;
                if (u > -1e-4f && u < 1.f + 1e-4f) consider(e.a + ab * u, -1, 1);
                foot = foot || best < before;
            }
        // Where one of the directions meets any edge near the cursor (not only the edge the cursor picked: another
        // object's edge may cross the same pixel without touching the line).
        for (const Candidate& c : candidates) {
            Vec3 x;
            if (lineMeetsEdgeNearCursor(m_ctx.doc, ev, m_start, c.dir, 10.f, x, best)) {
                bestPoint = x;
                bestAxis = c.axis;
                bestKind = c.edgeKind;
                foot = false;
            }
        }
        if (bestKind != 0 || bestAxis >= 0) {
            out = bestPoint;
            m_inferred = bestAxis;
            m_inferKind = bestAxis >= 0 ? 0 : bestKind;
            kind = foot ? SnapKind::OnEdge : SnapKind::Intersection;  // the end lies on the edge
            return true;
        }
    }

    // Axis inference: unless the cursor is on a real feature, snap to the X / Y / Z direction through
    // the start point when the cursor is close to it on screen (this is how a line goes up in Z).
    // (An intersection is a real point too: where two edges cross, e.g. a rafter's lower edge and a wall's corner.)
    const bool strong = kind == SnapKind::Endpoint || kind == SnapKind::Midpoint || kind == SnapKind::Center ||
                        kind == SnapKind::Intersection || kind == SnapKind::GuidePoint || kind == SnapKind::OnGuide ||
                        kind == SnapKind::OnEdge;
    if (!strong) {
        const bool picture = overPicture(m_ctx.doc, ev.ray);
        float bestScore = std::numeric_limits<float>::max();
        for (const Candidate& c : candidates) {
            const Vec3 dir = c.dir;
            const float t = closestParamOnLine(ev.ray, m_start, dir);
            const Vec3 p = m_start + dir * t;
            float rt;
            const float dist = rayPointDistance(ev.ray, p, rt);
            if (rt <= 0.f || std::fabs(t) < 1e-3f) continue;
            const float tol = pickTolerance(ev.ray, ev.pixelScale, rt, 10.f);
            if (dist > tol || dist / tol >= bestScore) continue;
            bestScore = dist / tol;
            m_inferred = c.axis;
            m_inferKind = c.edgeKind;
            out = m_start + dir * snapUnlessPicture(t, linearStep(), picture);
            kind = SnapKind::None;
        }
    }
    return true;
}

// The end point kept on the locked axis or frozen direction (pointing the way the mouse is): an axis key pressed
// without moving the mouse afterwards must still decide where the line goes.
Vec3 LineTool::onLock(const Vec3& end) const {
    Vec3 dir;
    if (m_dirLocked) {
        dir = m_lockDir;
    } else if (m_axis >= 0) {
        dir = Vec3(0, 0, 0);
        dir[m_axis] = 1.f;
    } else {
        return end;
    }
    return m_start + dir * Vec3::dotProduct(end - m_start, dir);
}

// With a typed length the mouse only chooses the direction.
Vec3 LineTool::applyTyped(const Vec3& end) const {
    if (!m_hasTyped) return end;
    Vec3 d = onLock(end) - m_start;
    // Along a locked axis or direction the pointer itself decides which way: the end point may have come from
    // another object's point (a reference projected onto the line), which can lie on the other side of the start.
    if ((m_axis >= 0 || m_dirLocked) && m_hasLastMove) {
        Vec3 dir = m_lockDir;
        if (!m_dirLocked) {
            dir = Vec3(0, 0, 0);
            dir[m_axis] = 1.f;
        }
        const float t = closestParamOnLine(m_lastMove.ray, m_start, dir);
        if (std::fabs(t) > 1e-6f) d = dir * t;
    }
    if (d.length() < 1e-6f) {  // no direction from the mouse: the locked one, else red
        d = Vec3(1, 0, 0);
        if (m_dirLocked) d = m_lockDir;
        else if (m_axis >= 0) {
            d = Vec3(0, 0, 0);
            d[m_axis] = 1.f;
        }
    }
    return m_start + d.normalized() * m_typedLen;
}

void LineTool::addSegment(const Vec3& a, const Vec3& b) {
    m_ctx.doc.addEdge(a, b);
    if (autoFacesForEdge(m_ctx.doc, a, b) > 0) m_ctx.status("Closed loop: surface created");
}

void LineTool::startSegmentAt(const Vec3& p) {
    m_start = m_end = p;
    m_edgeDirs = edgeInferences(m_ctx.doc, p);
    m_inferKind = 0;
}

void LineTool::commitSegment(const Vec3& end) {
    if ((end - m_start).length() < 1e-3f) return;
    if (!segmentAllowed(m_start, end)) return;
    m_ctx.history.record(m_ctx.doc);
    addSegment(m_start, end);
    startSegmentAt(end);  // chain the next segment
    m_axis = -1;
    m_dirLocked = false;
    m_hasTyped = false;
    setValueBox("Length");  // re-arming the box also clears its text
}

void LineTool::valueEdited(const Str& text) {
    if (!m_drawing) return;
    float v = 0.f;
    m_hasTyped = parseTypedLength(text, v);
    if (m_hasTyped) {
        m_typedLen = v;
        m_end = applyTyped(m_end);
        m_ctx.status(Str("Length: %1 (typed). Press Enter or click to apply.").arg(lengthText(v)));
    }
}

bool LineTool::valueEntered(const Str& text) {
    float v = 0.f;
    if (!m_drawing || !parseTypedLength(text, v)) {
        m_ctx.status("Type a length, for example 2.5, 30cm or 5' 3\".");
        return false;
    }
    m_typedLen = v;
    m_hasTyped = true;
    commitSegment(applyTyped(m_end));
    return true;
}

void LineTool::mousePress(const PointerEvent& ev) {
    if (!m_drawing) {
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, -1, 0);
        if (!sp.valid) return;
        startSegmentAt(sp.point);
        m_axis = -1;
        m_drawing = true;
        m_hasTyped = false;
        setValueBox("Length");
        return;
    }

    Vec3 end;
    SnapKind kind;
    if (!computeEnd(ev, end, kind)) return;
    commitSegment(applyTyped(end));
}

void LineTool::mouseMove(const PointerEvent& ev) {
    m_lastMove = ev;
    m_hasLastMove = true;
    if (m_drawing) {
        if (computeEnd(ev, m_end, m_endKind)) {
            m_end = applyTyped(m_end);
            if (!m_hasTyped)
                m_ctx.status(Str("Length: %1%2").arg(lengthText((m_end - m_start).length()),
                                                         m_axis >= 0 || m_dirLocked ? Str()
                                                         : m_inferKind == 1         ? Str(" (perpendicular to edge; tap Shift to keep it)")
                                                         : m_inferKind == 2         ? Str(" (parallel to edge; tap Shift to keep it)")
                                                         : m_inferred >= 0          ? Str(" (along %1)").arg(axisName(m_inferred))
                                                                                    : Str()));
        }
    } else {
        const StartPlane sp = chooseStartPlane(m_ctx.doc, ev, -1, 0);
        m_hover = SnapResult();
        m_hover.point = sp.point;
        m_hover.valid = sp.valid;
        m_hover.kind = sp.kind;
        m_ctx.status(closedGroupHint(m_ctx.doc, ev.ray));  // empty: back to the tool's hint
    }
}

void LineTool::keyPress(int key) {
    if (!m_drawing) return;
    if (key == Key::Shift) {  // freeze / release the direction the line has right now
        if (m_dirLocked) {
            m_dirLocked = false;
            m_ctx.status("Direction released");
        } else if ((m_end - m_start).length() > 1e-3f) {
            m_lockDir = (m_end - m_start).normalized();
            m_dirLocked = true;
            m_axis = -1;
            m_ctx.status("Direction frozen (tap Shift to release)");
        }
        return;
    }
    const int axis = axisFromKey(key);
    if (axis < 0) return;
    m_dirLocked = false;
    m_axis = (m_axis == axis) ? -1 : axis;
    // The preview follows the lock at once: where the pointer is along the new axis (projecting the old end point
    // instead could go the wrong way, when that point was on a surface behind the pointer).
    Vec3 end = m_end;
    SnapKind kind;
    if (m_hasLastMove && computeEnd(m_lastMove, end, kind)) m_end = end;
    m_end = applyTyped(onLock(m_end));
    m_ctx.status(m_axis < 0 ? "Axis lock off" : Str("Locked to %1 axis").arg(axisName(m_axis)));
}

void LineTool::cancel() {
    if (m_drawing) setValueBox("");
    m_drawing = false;
    m_hasTyped = false;
    m_axis = -1;
    m_dirLocked = false;
    m_inferred = -1;
    m_inferKind = 0;
    m_hover = {};
}

void LineTool::paintOverlay(Overlay& out) const {
    if (m_drawing) {
        Vec4 c = colors::kPreview;
        const int ax = m_dirLocked ? -1 : (m_axis >= 0 ? m_axis : m_inferred);
        if (ax == 0) c = colors::kAxisX;
        else if (ax == 1) c = colors::kAxisY;
        else if (ax == 2) c = colors::kAxisZ;
        if (m_dirLocked || (m_axis < 0 && m_inferKind != 0)) c = Vec4(0.85f, 0.2f, 0.85f, 1.f);  // frozen, or square to / along an edge: magenta
        out.addLine(m_start, m_end, c);
        if (m_hasRef) {  // the object that sets the length: marker, and a thin line from it to the end
            out.addLine(m_refPoint, m_end, Vec4(0.45f, 0.45f, 0.5f, 1.f));
            out.addMarker(m_refPoint, snapColor(m_refKind));
        }
        if (isFeature(m_endKind)) out.addMarker(m_end, snapColor(m_endKind));
    } else if (m_hover.valid && isFeature(m_hover.kind)) {
        out.addMarker(m_hover.point, snapColor(m_hover.kind));
    }
}
