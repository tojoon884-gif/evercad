#include "core/Document.h"
#include "core/Picking.h"
#include "core/PushPull.h"

#include <algorithm>
#include <limits>
#include <cmath>
#include <unordered_map>

namespace {

std::array<long long, 3> quantize(const Vec3& p) {
    return {std::llround(double(p.x()) * 1000.0), std::llround(double(p.y()) * 1000.0),
            std::llround(double(p.z()) * 1000.0)};
}

// Order-independent key: (a,b) and (b,a) are the same edge.
detail::EdgeKey edgeKey(const Vec3& a, const Vec3& b) {
    auto qa = quantize(a);
    auto qb = quantize(b);
    if (qb < qa) std::swap(qa, qb);
    return {{qa[0], qa[1], qa[2], qb[0], qb[1], qb[2]}};
}

bool sameSegment(const Vec3& a, const Vec3& b, const Edge& e) {
    return (nearlyEqual(a, e.a) && nearlyEqual(b, e.b)) || (nearlyEqual(a, e.b) && nearlyEqual(b, e.a));
}

struct Box {
    float x0, y0, x1, y1;
};

bool inBox(const Box& b, float x, float y) { return x >= b.x0 && x <= b.x1 && y >= b.y0 && y <= b.y1; }

// Liang-Barsky: does the segment (ax,ay)-(bx,by) touch the box?
bool segmentTouchesBox(const Box& b, float ax, float ay, float bx, float by) {
    float t0 = 0.f, t1 = 1.f;
    const float dx = bx - ax, dy = by - ay;
    const float p[4] = {-dx, dx, -dy, dy};
    const float q[4] = {ax - b.x0, b.x1 - ax, ay - b.y0, b.y1 - ay};
    for (int i = 0; i < 4; ++i) {
        if (std::fabs(p[i]) < 1e-9f) {
            if (q[i] < 0.f) return false;  // parallel to this side and outside it
        } else {
            const float t = q[i] / p[i];
            if (p[i] < 0.f) t0 = std::max(t0, t);
            else t1 = std::min(t1, t);
            if (t0 > t1) return false;
        }
    }
    return true;
}

// Even-odd point-in-polygon test (screen space).
bool pointInPolygon(const std::vector<std::array<float, 2>>& poly, float x, float y) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const float xi = poly[i][0], yi = poly[i][1], xj = poly[j][0], yj = poly[j][1];
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi) + xi)) in = !in;
    }
    return in;
}

}  // namespace

void Document::selectInRect(const ScreenProject& project, ScreenRect r, bool crossing, bool additive) {
    const Box box{std::min(r.x0, r.x1), std::min(r.y0, r.y1), std::max(r.x0, r.x1), std::max(r.y0, r.y1)};

    // 1. Which edges and faces does the box hit?
    std::vector<char> edgeHit(m_edges.size(), 0), faceHit(m_faces.size(), 0);
    for (size_t i = 0; i < m_edges.size(); ++i) {
        if (!canPick(m_edges[i])) continue;
        float ax, ay, bx, by;
        if (!project(m_edges[i].a, ax, ay) || !project(m_edges[i].b, bx, by)) continue;
        if (crossing) edgeHit[i] = segmentTouchesBox(box, ax, ay, bx, by);
        else edgeHit[i] = inBox(box, ax, ay) && inBox(box, bx, by);
    }
    for (size_t i = 0; i < m_faces.size(); ++i) {
        if (!canPick(m_faces[i])) continue;
        std::vector<std::array<float, 2>> pts;
        bool allShown = true;
        for (const Vec3& v : m_faces[i].verts) {
            float x, y;
            if (!project(v, x, y)) { allShown = false; break; }
            pts.push_back({x, y});
        }
        if (!allShown || pts.size() < 3) continue;

        if (!crossing) {
            bool all = true;
            for (const auto& p : pts) all = all && inBox(box, p[0], p[1]);
            faceHit[i] = all;
            continue;
        }
        bool hit = false;
        for (size_t k = 0; k < pts.size() && !hit; ++k) {
            const auto& a = pts[k];
            const auto& b = pts[(k + 1) % pts.size()];
            hit = inBox(box, a[0], a[1]) || segmentTouchesBox(box, a[0], a[1], b[0], b[1]);
        }
        // The box may also sit entirely inside a big face.
        if (!hit) hit = pointInPolygon(pts, box.x0, box.y0);
        faceHit[i] = hit;
    }

    // 2. A group is one object: window = all parts hit, crossing = any part hit.
    struct Tally {
        bool any = false, all = true;
    };
    // Parts that are not shown (hidden, or a nested group on a hidden layer) do not count either way.
    std::unordered_map<int, Tally> groups;
    for (size_t i = 0; i < m_edges.size(); ++i)
        if (unitOf(m_edges[i].group) >= 0 && canPick(m_edges[i])) {
            Tally& t = groups[unitOf(m_edges[i].group)];
            t.any = t.any || edgeHit[i];
            t.all = t.all && edgeHit[i];
        }
    for (size_t i = 0; i < m_faces.size(); ++i)
        if (unitOf(m_faces[i].group) >= 0 && canPick(m_faces[i])) {
            Tally& t = groups[unitOf(m_faces[i].group)];
            t.any = t.any || faceHit[i];
            t.all = t.all && faceHit[i];
        }

    // 3. Apply.
    if (!additive) clearSelection();
    m_edgesChosen = true;
    for (Guide& g : m_guides) {  // a guide line is chosen when the box touches it (a window box needs a whole finite guide inside)
        float x0, y0, x1, y1;
        if (!project(g.a, x0, y0) || !project(g.b, x1, y1)) continue;
        if (g.infinite) {
            if (crossing && segmentTouchesBox(box, x0 - (x1 - x0) * 1000.f, y0 - (y1 - y0) * 1000.f, x0 + (x1 - x0) * 1000.f, y0 + (y1 - y0) * 1000.f)) g.selected = true;
        } else if (crossing ? (inBox(box, x0, y0) || inBox(box, x1, y1) || segmentTouchesBox(box, x0, y0, x1, y1)) : (inBox(box, x0, y0) && inBox(box, x1, y1))) {
            g.selected = true;
        }
    }
    for (GuidePoint& g : m_guidePoints) {  // a point is inside or touched by the box in both modes
        float x, y;
        if (!g.hidden && project(g.p, x, y) && inBox(box, x, y)) g.selected = true;
    }
    for (Dimension& dm : m_dimensions) {  // by its dimension line, like a finite guide
        float x0, y0, x1, y1;
        if (!project(dm.lineA(), x0, y0) || !project(dm.lineB(), x1, y1)) continue;
        if (crossing ? (inBox(box, x0, y0) || inBox(box, x1, y1) || segmentTouchesBox(box, x0, y0, x1, y1))
                     : (inBox(box, x0, y0) && inBox(box, x1, y1)))
            dm.selected = true;
    }
    for (size_t i = 0; i < m_edges.size(); ++i)
        if (edgeHit[i] && unitOf(m_edges[i].group) == -1) m_edges[i].selected = true;
    for (size_t i = 0; i < m_faces.size(); ++i)
        if (faceHit[i] && unitOf(m_faces[i].group) == -1) {
            m_faces[i].selected = true;
            setFaceBoundarySelected(m_faces[i], true);
        }
    for (const auto& g : groups)
        if (crossing ? g.second.any : g.second.all) setGroupSelected(g.first, true);
}

void Document::rebuildEdgeIndex() {
    m_edgeKeys.clear();
    for (const Edge& e : m_edges) m_edgeKeys.insert(edgeKey(e.a, e.b));
}

bool Document::addEdge(const Vec3& a, const Vec3& b, const OptPoint& center, int group) {
    if (nearlyEqual(a, b)) return false;
    const int owner = group < 0 ? m_context : group;
    if (!m_edgeKeys.insert(edgeKey(a, b)).second) {
        // The same line exists. Within one group (or among loose geometry) that is a duplicate; a line of another
        // group lying there does not count: geometry drawn against a group stays separate from it.
        for (const Edge& o : m_edges)
            if (o.group == owner && sameSegment(a, b, o)) return false;
    }
    Edge e;
    e.a = a;
    e.b = b;
    e.center = center;
    e.group = group < 0 ? m_context : group;  // new loose geometry goes into the group being edited
    m_edges.push_back(e);
    return true;
}

int Document::addFace(Face f, bool withBoundaryEdges) {
    const size_t n = f.verts.size();
    if (n < 3) return -1;
    if (f.group < 0) f.group = m_context;
    if (withBoundaryEdges)
        for (size_t i = 0; i < n; ++i) addEdge(f.verts[i], f.verts[(i + 1) % n]);
    m_faces.push_back(std::move(f));
    return int(m_faces.size()) - 1;
}

int Document::insertVertexOnEdges(const Vec3& p) {
    auto interior = [&](const Vec3& a, const Vec3& b) {
        const Vec3 v = b - a;
        const float len2 = v.lengthSquared();
        if (len2 < 1e-12f) return false;
        const float s = Vec3::dotProduct(p - a, v) / len2;
        if (s <= 0.f || s >= 1.f) return false;
        if (nearlyEqual(p, a) || nearlyEqual(p, b)) return false;
        return (a + v * s - p).length() < 1e-3f;
    };

    int cut = 0;
    const size_t n = m_edges.size();
    for (size_t i = 0; i < n; ++i) {
        if (m_edges[i].group != m_context || !interior(m_edges[i].a, m_edges[i].b)) continue;
        Edge second = m_edges[i];
        second.a = p;
        m_edges[i].b = p;
        m_edges.push_back(second);
        ++cut;
    }
    for (Face& f : m_faces) {
        if (f.group != m_context) continue;
        for (size_t k = 0; k < f.verts.size(); ++k)
            if (interior(f.verts[k], f.verts[(k + 1) % f.verts.size()])) {
                f.verts.insert(f.verts.begin() + long(k) + 1, p);
                break;
            }
    }
    if (cut > 0) rebuildEdgeIndex();
    return cut;
}

void Document::setGeometry(std::vector<Edge> edges, std::vector<Face> faces) {
    m_edges = std::move(edges);
    m_faces = std::move(faces);
    rebuildEdgeIndex();
    refreshFlags();
}

void Document::replaceFace(int index, Face f) {
    if (index < 0 || index >= int(m_faces.size()) || f.verts.size() < 3) return;
    const bool sel = m_faces[size_t(index)].selected;
    m_faces[size_t(index)] = std::move(f);
    m_faces[size_t(index)].selected = sel;
}

void Document::addGuide(const Vec3& a, const Vec3& b, bool infinite) {
    if (nearlyEqual(a, b)) return;
    m_guides.push_back({a, b, infinite, false});
}

int Document::addDimension(const Vec3& a, const Vec3& b, const Vec3& offset, int axis) {
    Dimension dm;
    dm.a = a;
    dm.b = b;
    dm.axis = (axis >= 0 && axis <= 2) ? axis : -1;
    if (dm.length() < 1e-5f) return -1;
    const Vec3 dir = dm.measureDir();
    dm.offset = offset - dir * Vec3::dotProduct(offset, dir);
    m_dimensions.push_back(dm);
    return int(m_dimensions.size()) - 1;
}

void Document::selectDimension(int index, bool additive) {
    if (index < 0 || index >= int(m_dimensions.size())) return;
    const bool was = m_dimensions[size_t(index)].selected;
    if (!additive) clearSelection();
    m_dimensions[size_t(index)].selected = additive ? !was : true;
}

int Document::selectedDimensionCount() const {
    return int(std::count_if(m_dimensions.begin(), m_dimensions.end(), [](const Dimension& d) { return d.selected; }));
}

void Document::moveDimensions(const std::function<Vec3(const Vec3&)>& map) {
    if (m_dimensions.empty()) return;
    std::vector<Vec3> moving;  // the points of the selection that move
    for (const Edge& e : m_edges)
        if (e.selected && !e.locked) moving.push_back(e.a), moving.push_back(e.b);
    for (const Face& f : m_faces)
        if (f.selected && !f.locked) moving.insert(moving.end(), f.verts.begin(), f.verts.end());
    for (const GuidePoint& g : m_guidePoints)
        if (g.selected) moving.push_back(g.p);
    auto moves = [&](const Vec3& p) {
        for (const Vec3& q : moving)
            if (nearlyEqual(p, q)) return true;
        return false;
    };
    for (Dimension& dm : m_dimensions) {
        if (dm.selected) {  // the whole dimension, its offset turned with it
            const Vec3 a = map(dm.a), b = map(dm.b), off = map(dm.lineA()) - a;
            if (dm.axis >= 0) {  // still along a world axis after the change (a move, a quarter turn)? keep it locked
                const Vec3 d = map(dm.a + dm.measureDir()) - a;
                int axis = -1;
                for (int k = 0; k < 3; ++k)
                    if (d.length() > 1e-6f && std::fabs(d[k]) > 0.999f * d.length()) axis = k;
                dm.axis = axis;
            }
            Dimension next = dm;
            next.a = a;
            next.b = b;
            if (next.length() < 1e-5f) continue;
            const Vec3 dir = next.measureDir();
            dm.a = a;
            dm.b = b;
            dm.offset = off - dir * Vec3::dotProduct(off, dir);
            continue;
        }
        const bool ma = moves(dm.a), mb = moves(dm.b);
        if (!ma && !mb) continue;
        const Vec3 a = ma ? map(dm.a) : dm.a, b = mb ? map(dm.b) : dm.b;
        Dimension next = dm;
        next.a = a;
        next.b = b;
        if (next.length() < 1e-5f) continue;  // would measure nothing: keep it where it was
        const Vec3 dir = next.measureDir();
        Vec3 off = (ma && mb) ? map(dm.lineA()) - a : dm.offset;
        off = off - dir * Vec3::dotProduct(off, dir);  // stays square to the measured direction, same distance out
        if (off.length() > 1e-6f) off = off.normalized() * dm.offset.length();
        dm.a = a;
        dm.b = b;
        dm.offset = off;
    }
}

void Document::addGuidePoint(const Vec3& p) {
    for (const GuidePoint& q : m_guidePoints)
        if (nearlyEqual(p, q.p)) return;  // already marked
    m_guidePoints.push_back({p, false});
}

void Document::selectGuidePoint(int index, bool additive) {
    if (index < 0 || index >= int(m_guidePoints.size())) return;
    const bool was = m_guidePoints[size_t(index)].selected;
    if (!additive) clearSelection();
    m_guidePoints[size_t(index)].selected = additive ? !was : true;
}

int Document::selectedGuidePointCount() const {
    return int(std::count_if(m_guidePoints.begin(), m_guidePoints.end(), [](const GuidePoint& g) { return g.selected; }));
}

void Document::selectGuide(int index, bool additive) {
    if (index < 0 || index >= int(m_guides.size())) return;
    const bool was = m_guides[size_t(index)].selected;
    if (!additive) clearSelection();
    m_guides[size_t(index)].selected = additive ? !was : true;
}

int Document::selectedGuideCount() const {
    return int(std::count_if(m_guides.begin(), m_guides.end(), [](const Guide& g) { return g.selected; }));
}

void Document::eraseGuide(int index) {
    if (index < 0 || index >= int(m_guides.size())) return;
    m_guides.erase(m_guides.begin() + index);
}

void Document::eraseGuidePoint(int index) {
    if (index < 0 || index >= int(m_guidePoints.size())) return;
    m_guidePoints.erase(m_guidePoints.begin() + index);
}

void Document::transformSelected(const std::function<Vec3(const Vec3&)>& map, bool flipWinding) {
    moveDimensions(map);
    for (Edge& e : m_edges)
        if (e.selected && !e.locked) {
            e.a = map(e.a);
            e.b = map(e.b);
            if (e.center.set) e.center.p = map(e.center.p);
        }
    for (Face& f : m_faces)
        if (f.selected && !f.locked) {
            for (Vec3& v : f.verts) v = map(v);
            if (flipWinding) std::reverse(f.verts.begin(), f.verts.end());
            f.mapExtras(map);
        }
    for (GuidePoint& g : m_guidePoints)
        if (g.selected) g.p = map(g.p);
    rebuildEdgeIndex();
}

bool Document::flipSelected(int axis) {
    if (axis < 0 || axis > 2) return false;
    float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
    auto grow = [&](const Vec3& p) {
        lo = std::min(lo, p[axis]);
        hi = std::max(hi, p[axis]);
    };
    for (const Edge& e : m_edges)
        if (e.selected && !e.locked) grow(e.a), grow(e.b);
    for (const Face& f : m_faces)
        if (f.selected && !f.locked)
            for (const Vec3& v : f.verts) grow(v);
    for (const GuidePoint& g : m_guidePoints)
        if (g.selected) grow(g.p);
    for (const Dimension& d : m_dimensions)
        if (d.selected) grow(d.a), grow(d.b), grow(d.lineA()), grow(d.lineB());
    if (lo > hi) return false;
    const float mirror = lo + hi;  // p' = (lo + hi) - p keeps the selection in the same box
    transformSelected(
        [&](const Vec3& p) {
            Vec3 q = p;
            q[axis] = mirror - p[axis];
            return q;
        },
        /*flipWinding=*/true);
    return true;
}

void Document::paintFace(int index, const Color& c) {
    if (index < 0 || index >= int(m_faces.size())) return;
    m_faces[size_t(index)].color = c;
}

void Document::paintEdge(int index, const Color& c) {
    if (index < 0 || index >= int(m_edges.size())) return;
    m_edges[size_t(index)].color = c;
}

int Document::paintSelected(const Color& c) {
    int changed = 0;
    bool anyFace = false;
    for (Face& f : m_faces)
        if (f.selected) {
            anyFace = true;
            if (!f.locked && f.color != c) f.color = c, ++changed;
        }
    if (anyFace) return changed;
    for (Edge& e : m_edges)
        if (e.selected && !e.locked && e.color != c) e.color = c, ++changed;
    return changed;
}

void Document::eraseFace(int index) {
    if (index < 0 || index >= int(m_faces.size())) return;
    m_faces.erase(m_faces.begin() + index);
}

void Document::eraseEdgeKeepFaces(int index) {
    if (index < 0 || index >= int(m_edges.size())) return;
    m_edges.erase(m_edges.begin() + index);
    rebuildEdgeIndex();
}

void Document::eraseEdge(int index) {
    if (index < 0 || index >= int(m_edges.size())) return;
    const Edge e = m_edges[size_t(index)];

    m_faces.erase(std::remove_if(m_faces.begin(), m_faces.end(),
                                 [&](const Face& f) {
                                     const size_t n = f.verts.size();
                                     for (size_t k = 0; k < n; ++k)
                                         if (sameSegment(f.verts[k], f.verts[(k + 1) % n], e)) return true;
                                     return false;
                                 }),
                  m_faces.end());

    m_edges.erase(m_edges.begin() + index);
    rebuildEdgeIndex();
}

// Push/Pull on a face that is already part of a solid MOVES the face and stretches the walls
// around it (so the old and the new surface are one surface, with no face left inside).
// Only possible when every edge of the face is shared with another face and every face touching
// its corners is a "wall" (parallel to the pull direction), so stretching keeps them flat.
int Document::eraseSelected(bool everyEdge) {
    for (Edge& e : m_edges)  // locked groups are never deleted
        if (e.locked) e.selected = false;
    for (Face& f : m_faces)
        if (f.locked) f.selected = false;
    // The outline of a selected face stays when only that face is being deleted: an edge is kept
    // if exactly one selected face uses it. (Inside a selected solid every edge is used twice,
    // so a whole box still disappears completely.) Delete again to remove the lines.
    std::unordered_map<detail::EdgeKey, int, detail::EdgeKeyHash> uses;
    for (const Face& f : m_faces)
        if (f.selected)
            for (size_t k = 0; k < f.verts.size(); ++k) ++uses[edgeKey(f.verts[k], f.verts[(k + 1) % f.verts.size()])];

    std::vector<char> eraseEdge(m_edges.size(), 0);
    int erasedLines = 0;
    for (size_t i = 0; i < m_edges.size(); ++i) {
        const Edge& e = m_edges[i];
        if (!e.selected) continue;
        const auto it = uses.find(edgeKey(e.a, e.b));
        if (everyEdge || m_edgesChosen || it == uses.end() || it->second >= 2) {
            eraseEdge[i] = 1;
            ++erasedLines;
        }
    }

    // Selected faces go first (they tell nothing about where surface stays). Then the lines go, and every plane in
    // which a face ran along one of them is made again from the lines left (core/PushPull.h, eraseLinesRebuild):
    // a line inside a flat surface (the cut across a rectangle) only joins the two sides into one surface; a line
    // where faces meet at an angle takes those faces with it; deleting one side of a hole's outline fills the hole
    // in. This is decided per plane, so a line can be a seam for two coplanar faces and at the same time bound a face
    // in another plane (an inside wall left where two solids were drawn against each other): that face goes, the
    // coplanar pair stays. Only the line's own group is looked at.
    std::vector<Face> faces;
    faces.reserve(m_faces.size());
    int erasedFaces = 0;
    for (Face& f : m_faces) {
        if (f.selected) ++erasedFaces;
        else faces.push_back(std::move(f));
    }
    const size_t facesLeft = faces.size();
    eraseLinesRebuild(m_edges, faces, eraseEdge);
    erasedFaces += std::max(0, int(facesLeft) - int(faces.size()));
    m_faces = std::move(faces);
    rebuildEdgeIndex();
    int removed = erasedLines + erasedFaces;
    const size_t pointsBefore = m_guidePoints.size();
    m_guidePoints.erase(std::remove_if(m_guidePoints.begin(), m_guidePoints.end(),
                                       [](const GuidePoint& g) { return g.selected; }),
                        m_guidePoints.end());
    removed += int(pointsBefore - m_guidePoints.size());
    const size_t guidesBefore = m_guides.size();
    m_guides.erase(std::remove_if(m_guides.begin(), m_guides.end(), [](const Guide& g) { return g.selected; }), m_guides.end());
    removed += int(guidesBefore - m_guides.size());
    const size_t dimsBefore = m_dimensions.size();
    m_dimensions.erase(std::remove_if(m_dimensions.begin(), m_dimensions.end(), [](const Dimension& d) { return d.selected; }),
                       m_dimensions.end());
    removed += int(dimsBefore - m_dimensions.size());
    clearSelection();  // the outline left behind must not stay highlighted
    return removed;
}

void Document::extrudeFace(int index, float dist) {
    if (index < 0 || index >= int(m_faces.size()) || std::fabs(dist) < 1e-4f) return;
    pushPull(*this, {index}, dist);
}

// ------------------------------------------------------------- selection

void Document::clearSelection() {
    for (Guide& g : m_guides) g.selected = false;
    for (GuidePoint& g : m_guidePoints) g.selected = false;
    for (Dimension& d : m_dimensions) d.selected = false;
    for (Edge& e : m_edges) e.selected = false;
    for (Face& f : m_faces) f.selected = false;
    m_edgesChosen = false;
}

void Document::selectAll() {
    for (Edge& e : m_edges) e.selected = canPick(e);
    for (Face& f : m_faces) f.selected = canPick(f);
    m_edgesChosen = true;
}

int Document::hideSelected() {
    int n = 0;
    for (Edge& e : m_edges)
        if (e.selected && !e.hidden) { e.hidden = true; ++n; }
    for (Face& f : m_faces)
        if (f.selected && !f.hidden) { f.hidden = true; ++n; }
    for (GuidePoint& g : m_guidePoints)
        if (g.selected && !g.hidden) { g.hidden = true; ++n; }
    clearSelection();
    return n;
}

int Document::showAll() {
    int n = 0;
    for (Edge& e : m_edges)
        if (e.hidden) { e.hidden = false; ++n; }
    for (Face& f : m_faces)
        if (f.hidden) { f.hidden = false; ++n; }
    for (GuidePoint& g : m_guidePoints)
        if (g.hidden) { g.hidden = false; ++n; }
    return n;
}

int Document::hiddenCount() const {
    int n = 0;
    for (const Edge& e : m_edges) n += e.hidden;
    for (const Face& f : m_faces) n += f.hidden;
    for (const GuidePoint& g : m_guidePoints) n += g.hidden;
    return n;
}

void Document::setGroupSelected(int id, bool selected) {
    const int root = unitOf(id);  // always the whole group directly inside the context, nested parts included
    if (root < 0) return;
    for (Edge& e : m_edges)
        if (e.group >= 0 && unitOf(e.group) == root) e.selected = selected;
    for (Face& f : m_faces)
        if (f.group >= 0 && unitOf(f.group) == root) f.selected = selected;
}

void Document::setFaceBoundarySelected(const Face& f, bool selected) {
    const size_t n = f.verts.size();
    for (Edge& e : m_edges) {
        // A line of another group (or loose) that lies along this outline is not part of it: a stud standing
        // against a grouped wall shares lines with it, and taking those would group the wall in with the stud.
        if (e.group != f.group) continue;
        for (size_t k = 0; k < n; ++k)
            if (sameSegment(f.verts[k], f.verts[(k + 1) % n], e)) {
                e.selected = selected;
                break;
            }
    }
}

void Document::selectEdge(int index, bool additive) {
    if (index < 0 || index >= int(m_edges.size())) return;
    const bool target = additive ? !m_edges[size_t(index)].selected : true;
    if (!additive) clearSelection();
    const int group = m_edges[size_t(index)].group;
    if (unitOf(group) >= 0) setGroupSelected(group, target);
    else m_edges[size_t(index)].selected = target;
}

void Document::selectFace(int index, bool additive) {
    if (index < 0 || index >= int(m_faces.size())) return;
    const bool target = additive ? !m_faces[size_t(index)].selected : true;
    if (!additive) clearSelection();
    const int group = m_faces[size_t(index)].group;
    if (unitOf(group) >= 0) {
        setGroupSelected(group, target);
    } else {
        // The whole soft surface: pieces joined without a drawn line are one surface.
        for (int f : softSurfaceFaces(index)) {
            m_faces[size_t(f)].selected = target;
            setFaceBoundarySelected(m_faces[size_t(f)], target);
        }
    }
}

// Faces reachable from `start` by hopping across shared edges (breadth-first).
std::vector<int> Document::connectedFaces(int start) const {
    std::unordered_map<detail::EdgeKey, std::vector<int>, detail::EdgeKeyHash> bySegment;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const auto& v = m_faces[i].verts;
        for (size_t k = 0; k < v.size(); ++k) bySegment[edgeKey(v[k], v[(k + 1) % v.size()])].push_back(int(i));
    }

    std::vector<char> seen(m_faces.size(), 0);
    std::vector<int> order{start};
    seen[size_t(start)] = 1;
    for (size_t head = 0; head < order.size(); ++head) {
        const auto& v = m_faces[size_t(order[head])].verts;
        for (size_t k = 0; k < v.size(); ++k)
            for (int other : bySegment[edgeKey(v[k], v[(k + 1) % v.size()])])
                if (!seen[size_t(other)]) {
                    seen[size_t(other)] = 1;
                    order.push_back(other);
                }
    }
    return order;
}

void Document::selectConnectedFace(int index, bool additive) {
    if (index < 0 || index >= int(m_faces.size())) return;
    // Unlike selectFace this never toggles: the first click of a double-click has
    // already toggled the face, so toggling again would undo it.
    const bool target = true;
    const std::vector<int> part = connectedFaces(index);
    if (!additive) clearSelection();

    for (int i : part) {
        Face& f = m_faces[size_t(i)];
        f.selected = target;
        setFaceBoundarySelected(f, target);
    }
    // A volume that contains grouped parts takes the rest of those groups along.
    for (int i : part)
        if (unitOf(m_faces[size_t(i)].group) >= 0) setGroupSelected(m_faces[size_t(i)].group, target);
}

void Document::selectConnectedEdge(int index, bool additive) {
    if (index < 0 || index >= int(m_edges.size())) return;
    const Edge& e = m_edges[size_t(index)];
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const auto& v = m_faces[i].verts;
        for (size_t k = 0; k < v.size(); ++k)
            if (sameSegment(v[k], v[(k + 1) % v.size()], e)) {
                selectConnectedFace(int(i), additive);
                return;
            }
    }
    selectEdge(index, additive);  // bounds no face: nothing is connected to it
}

namespace {
// True if the two segments lie on one line and overlap along a positive length.
bool segmentsOverlap(const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1) {
    const Vec3 d = a1 - a0;
    const float len = d.length();
    if (len < 1e-6f) return false;
    const Vec3 u = d * (1.f / len);
    auto off = [&](const Vec3& p) {
        const Vec3 w = p - a0;
        return (w - u * Vec3::dotProduct(w, u)).length();
    };
    if (off(b0) > 1e-3f || off(b1) > 1e-3f) return false;
    float s0 = Vec3::dotProduct(b0 - a0, u), s1 = Vec3::dotProduct(b1 - a0, u);
    if (s0 > s1) std::swap(s0, s1);
    return std::min(s1, len) - std::max(s0, 0.f) > 1e-3f;
}

bool facesTouch(const Face& a, const Face& b) {
    for (size_t i = 0; i < a.verts.size(); ++i) {
        const Vec3& a0 = a.verts[i];
        const Vec3& a1 = a.verts[(i + 1) % a.verts.size()];
        for (size_t k = 0; k < b.verts.size(); ++k)
            if (segmentsOverlap(a0, a1, b.verts[k], b.verts[(k + 1) % b.verts.size()])) return true;
    }
    return false;
}
}  // namespace

int Document::expandSelection() {
    std::vector<int> sel, add;
    for (size_t i = 0; i < m_faces.size(); ++i)
        if (m_faces[i].selected) sel.push_back(int(i));
    if (sel.empty()) return 0;
    for (size_t j = 0; j < m_faces.size(); ++j) {
        if (m_faces[j].selected || !canPick(m_faces[j])) continue;
        for (int i : sel)
            if (facesTouch(m_faces[size_t(i)], m_faces[j])) {
                add.push_back(int(j));
                break;
            }
    }
    for (int j : add) {
        Face& f = m_faces[size_t(j)];
        f.selected = true;
        setFaceBoundarySelected(f, true);
    }
    for (int j : add)
        if (unitOf(m_faces[size_t(j)].group) >= 0) setGroupSelected(m_faces[size_t(j)].group, true);
    return int(add.size());
}

int Document::selectConnected() {
    int total = 0;
    for (int guard = 0; guard < 100000; ++guard) {
        // Faces bounded by a selected line belong to it too: a triple-click on an edge of a box must take the box's
        // surfaces, not only its lines (otherwise grouping, moving or turning it would leave the surfaces behind).
        int added = 0;
        {
            std::vector<int> faces;
            for (size_t j = 0; j < m_faces.size(); ++j) {
                const Face& f = m_faces[j];
                if (f.selected || !canPick(f)) continue;
                bool bounded = false;
                for (size_t k = 0; k < f.verts.size() && !bounded; ++k) {
                    const Vec3& a = f.verts[k];
                    const Vec3& b = f.verts[(k + 1) % f.verts.size()];
                    for (const Edge& e : m_edges)
                        if (e.selected && segmentsOverlap(a, b, e.a, e.b)) {
                            bounded = true;
                            break;
                        }
                }
                if (bounded) faces.push_back(int(j));
            }
            for (int j : faces) {
                Face& f = m_faces[size_t(j)];
                f.selected = true;
                setFaceBoundarySelected(f, true);
            }
            for (int j : faces)
                if (unitOf(m_faces[size_t(j)].group) >= 0) setGroupSelected(m_faces[size_t(j)].group, true);
            added += int(faces.size());
        }
        added += expandSelection();
        // loose lines (and any line) that touch a selected line at an end point
        std::vector<Vec3> ends;
        for (const Edge& e : m_edges)
            if (e.selected) {
                ends.push_back(e.a);
                ends.push_back(e.b);
            }
        auto touches = [&](const Vec3& p) {
            for (const Vec3& q : ends)
                if ((p - q).length() < 1e-3f) return true;
            return false;
        };
        std::vector<int> more;
        for (size_t i = 0; i < m_edges.size(); ++i)
            if (!m_edges[i].selected && canPick(m_edges[i]) && (touches(m_edges[i].a) || touches(m_edges[i].b))) more.push_back(int(i));
        for (int i : more) m_edges[size_t(i)].selected = true;
        added += int(more.size());
        total += added;
        if (added == 0) break;
    }
    return total;
}

std::vector<int> Document::solidAt(int start) const {
    if (start < 0 || start >= int(m_faces.size())) return {};
    const int group = m_faces[size_t(start)].group;
    if (unitOf(group) >= 0) return {};
    std::unordered_map<detail::EdgeKey, std::vector<int>, detail::EdgeKeyHash> byEdge;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const Face& f = m_faces[i];
        if (!canPick(f) || f.group != group) continue;
        for (size_t k = 0; k < f.verts.size(); ++k) byEdge[edgeKey(f.verts[k], f.verts[(k + 1) % f.verts.size()])].push_back(int(i));
    }
    auto centroid = [&](const Face& f) {
        Vec3 c(0, 0, 0);
        for (const Vec3& v : f.verts) c += v;
        return c * (1.f / float(f.verts.size()));
    };
    std::vector<char> in(m_faces.size(), 0);
    std::vector<int> out, todo{start};
    in[size_t(start)] = 1;
    while (!todo.empty()) {
        const int A = todo.back();
        todo.pop_back();
        out.push_back(A);
        const Face& fa = m_faces[size_t(A)];
        const Vec3 nA = fa.normal(), cA = centroid(fa);
        for (size_t k = 0; k < fa.verts.size(); ++k) {
            const Vec3& a = fa.verts[k];
            const Vec3& b = fa.verts[(k + 1) % fa.verts.size()];
            const Vec3 t = (b - a).normalized();
            // In-plane direction from the edge into a face, at right angles to the edge.
            auto into = [&](const Vec3& c) {
                Vec3 w = c - a;
                w = w - t * Vec3::dotProduct(w, t);
                return w.normalized();
            };
            const Vec3 x = into(cA), y = -nA;  // y: into the solid
            int best = -1;
            float bestAng = 1e9f, bestDot = 1e9f;
            for (int B : byEdge[edgeKey(a, b)]) {
                if (B == A) continue;
                const Face& fb = m_faces[size_t(B)];
                const Vec3 d = into(centroid(fb));
                float ang = std::atan2(Vec3::dotProduct(d, y), Vec3::dotProduct(d, x));
                if (ang < 1e-3f) ang += 6.2831853f;  // folded back onto A's own side: the widest turn
                // Two faces in one plane back to back (the bottom of a sheet on the top of a joist) tie: take the one
                // whose outside faces away from A, which is this solid's own.
                const float dn = Vec3::dotProduct(fb.normal(), x);
                if (ang < bestAng - 1e-3f || (std::fabs(ang - bestAng) <= 1e-3f && dn < bestDot)) {
                    best = B;
                    bestAng = ang;
                    bestDot = dn;
                }
            }
            if (best < 0) return {};  // an open edge: not a closed solid
            if (!in[size_t(best)]) {
                in[size_t(best)] = 1;
                todo.push_back(best);
            }
        }
    }
    // Closed: each edge of the shell is used by exactly two of its faces.
    std::unordered_map<detail::EdgeKey, int, detail::EdgeKeyHash> uses;
    for (int i : out) {
        const auto& v = m_faces[size_t(i)].verts;
        for (size_t k = 0; k < v.size(); ++k) ++uses[edgeKey(v[k], v[(k + 1) % v.size()])];
    }
    for (const auto& u : uses)
        if (u.second != 2) return {};
    std::sort(out.begin(), out.end());
    return out;
}

bool Document::selectSolidOnly(int face) {
    const std::vector<int> solid = solidAt(face);
    if (solid.empty()) return false;
    if (selectedFaceCount() <= int(solid.size())) return false;  // the solid is all that is connected anyway
    clearSelection();
    for (int i : solid) {
        Face& f = m_faces[size_t(i)];
        f.selected = true;
        setFaceBoundarySelected(f, true);
    }
    return true;
}

int Document::faceContainingEdge(int index) const {
    if (index < 0 || index >= int(m_edges.size())) return -1;
    const Edge& e = m_edges[size_t(index)];
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const auto& v = m_faces[i].verts;
        for (size_t k = 0; k < v.size(); ++k)
            if (sameSegment(v[k], v[(k + 1) % v.size()], e)) return int(i);
    }
    return -1;
}

bool Document::selectionIsClosedVolume() const {
    std::unordered_map<detail::EdgeKey, int, detail::EdgeKeyHash> uses;
    int faces = 0;
    for (const Face& f : m_faces) {
        if (!f.selected) continue;
        ++faces;
        for (size_t k = 0; k < f.verts.size(); ++k) ++uses[edgeKey(f.verts[k], f.verts[(k + 1) % f.verts.size()])];
    }
    if (faces < 4) return false;
    for (const auto& kv : uses)
        if (kv.second != 2) return false;
    return true;
}

bool Document::hasSelection() const {
    return selectedEdgeCount() + selectedFaceCount() + selectedGuidePointCount() + selectedGuideCount() +
               selectedDimensionCount() > 0;
}

namespace {
// The axes of a set of edges and faces (see Document::selectionAxes). `useEdge` / `useFace` pick the set.
template <class EdgePred, class FacePred>
bool axesOf(const std::vector<Edge>& edges, const std::vector<Face>& faces, EdgePred useEdge, FacePred useFace,
            Vec3 axes[3]) {
    // Group the segment directions (sign ignored) and add up the length along each.
    struct Dir {
        Vec3 d;
        float len;
    };
    std::vector<Dir> dirs;
    auto add = [&](const Vec3& a, const Vec3& b) {
        const Vec3 v = b - a;
        const float len = v.length();
        if (len < 1e-5f) return;
        const Vec3 d = v / len;
        for (Dir& g : dirs)
            if (std::fabs(Vec3::dotProduct(g.d, d)) > 0.9999f) {
                g.len += len;
                return;
            }
        dirs.push_back({d, len});
    };
    for (const Edge& e : edges)
        if (useEdge(e)) add(e.a, e.b);
    for (const Face& f : faces)
        if (useFace(f))
            for (size_t i = 0; i < f.verts.size(); ++i) add(f.verts[i], f.verts[(i + 1) % f.verts.size()]);
    if (dirs.empty()) return false;

    std::sort(dirs.begin(), dirs.end(), [](const Dir& x, const Dir& y) { return x.len > y.len; });
    const Vec3 a = dirs[0].d;
    Vec3 b;
    bool found = false;
    for (size_t i = 1; i < dirs.size() && !found; ++i)
        if (std::fabs(Vec3::dotProduct(a, dirs[i].d)) < 0.01f) {
            // Make it exactly square to `a` so the frame is orthonormal.
            b = (dirs[i].d - a * Vec3::dotProduct(a, dirs[i].d)).normalized();
            found = true;
        }
    if (!found) {
        // A single straight line, or no square corner among the edges: try a face normal square to `a`.
        for (const Face& f : faces)
            if (useFace(f)) {
                const Vec3 n = f.normal();
                if (std::fabs(Vec3::dotProduct(a, n)) < 0.01f) {
                    b = (n - a * Vec3::dotProduct(a, n)).normalized();
                    found = true;
                    break;
                }
            }
    }
    if (!found) return false;
    const Vec3 frame[3] = {a, b, Vec3::crossProduct(a, b).normalized()};

    // Name them after the world axes they lie closest to: the assignment with the best total match.
    static const int perms[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    int best = 0;
    float bestScore = -1.f;
    for (int p = 0; p < 6; ++p) {
        float score = 0.f;
        for (int i = 0; i < 3; ++i) score += std::fabs(frame[i][perms[p][i]]);
        if (score > bestScore) {
            bestScore = score;
            best = p;
        }
    }
    bool isWorld = true;
    for (int i = 0; i < 3; ++i) {
        const int w = perms[best][i];
        axes[w] = frame[i][w] < 0.f ? -frame[i] : frame[i];
        if (std::fabs(axes[w][w]) < 0.9999f) isWorld = false;
    }
    return !isWorld;
}
}  // namespace

bool Document::selectionAxes(Vec3 axes[3]) const {
    return axesOf(m_edges, m_faces, [](const Edge& e) { return e.selected; }, [](const Face& f) { return f.selected; },
                  axes);
}

namespace {
// The box of a set of edges and faces along the set's own axes (axesOf), or the world axes unless the turned box is
// clearly tighter. lo / hi are in the axes' coordinates. False if the set is empty.
template <class EdgePred, class FacePred>
bool orientedBox(const std::vector<Edge>& edges, const std::vector<Face>& faces, EdgePred useEdge, FacePred useFace,
                 Vec3 axes[3], Vec3& lo, Vec3& hi) {
    // Extent along three axes; returns the volume (thin sides count as 1 mm so flat sets compare), or -1 if empty.
    auto extent = [&](const Vec3 ax[3], Vec3& l, Vec3& h) {
        bool any = false;
        auto grow = [&](const Vec3& p) {
            const Vec3 q(Vec3::dotProduct(p, ax[0]), Vec3::dotProduct(p, ax[1]), Vec3::dotProduct(p, ax[2]));
            if (!any) {
                l = h = q;
                any = true;
                return;
            }
            l = Vec3(std::min(l.x(), q.x()), std::min(l.y(), q.y()), std::min(l.z(), q.z()));
            h = Vec3(std::max(h.x(), q.x()), std::max(h.y(), q.y()), std::max(h.z(), q.z()));
        };
        for (const Edge& e : edges)
            if (useEdge(e)) grow(e.a), grow(e.b);
        for (const Face& f : faces)
            if (useFace(f))
                for (const Vec3& v : f.verts) grow(v);
        if (!any) return -1.f;
        const Vec3 d = h - l;
        return (d.x() + 1e-3f) * (d.y() + 1e-3f) * (d.z() + 1e-3f);
    };

    axes[0] = Vec3(1, 0, 0);
    axes[1] = Vec3(0, 1, 0);
    axes[2] = Vec3(0, 0, 1);
    const float worldVolume = extent(axes, lo, hi);
    if (worldVolume < 0.f) return false;
    Vec3 local[3], llo, lhi;
    if (!axesOf(edges, faces, useEdge, useFace, local)) return true;
    // Only when it fits clearly tighter: a group square to the world (a house with a sloped roof in it) keeps
    // its usual box.
    if (extent(local, llo, lhi) < worldVolume * 0.9f) {
        for (int i = 0; i < 3; ++i) axes[i] = local[i];
        lo = llo;
        hi = lhi;
    }
    return true;
}
}  // namespace

void Document::groupBox(int group, Vec3 axes[3], Vec3& lo, Vec3& hi) const {
    auto inside = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
            if (g == group) return true;
            g = groupParent(g);
        }
        return false;
    };
    orientedBox(m_edges, m_faces, [&](const Edge& e) { return inside(e.group); },
                [&](const Face& f) { return inside(f.group); }, axes, lo, hi);
}

bool Document::selectionBox(Vec3 axes[3], Vec3& lo, Vec3& hi) const {
    return orientedBox(m_edges, m_faces, [](const Edge& e) { return e.selected; },
                       [](const Face& f) { return f.selected; }, axes, lo, hi);
}

int Document::selectedEdgeCount() const {
    return int(std::count_if(m_edges.begin(), m_edges.end(), [](const Edge& e) { return e.selected; }));
}

int Document::selectedFaceCount() const {
    return int(std::count_if(m_faces.begin(), m_faces.end(), [](const Face& f) { return f.selected; }));
}

void Document::translateSelected(const Vec3& d) {
    moveDimensions([&](const Vec3& p) { return p + d; });
    for (Edge& e : m_edges)
        if (e.selected && !e.locked) {
            e.a += d;
            e.b += d;
            if (e.center.set) e.center.p += d;
        }
    for (Face& f : m_faces)
        if (f.selected && !f.locked) {
            for (Vec3& v : f.verts) v += d;
            f.mapExtras([&](const Vec3& p) { return p + d; });
        }
    for (GuidePoint& g : m_guidePoints)
        if (g.selected) g.p += d;
    rebuildEdgeIndex();  // edge positions changed
}

void Document::duplicateSelected(const Vec3& d) {
    // Copied groups need their own ids: every group id used by the selection, and its parents.
    std::unordered_map<int, int> newId;
    auto touch = [&](int g) {  // groups inside the context only: the context and its parents stay as they are
        for (; g >= 0 && !inContextChain(g); ) {
            if (!newId.count(g)) newId[g] = -1;
            const auto it = m_groupParent.find(g);
            if (it == m_groupParent.end()) break;
            g = it->second;
        }
    };
    for (Edge& e : m_edges)  // a locked group is not copied
        if (e.locked) e.selected = false;
    for (Face& f : m_faces)
        if (f.locked) f.selected = false;
    for (const Edge& e : m_edges)
        if (e.selected) touch(e.group);
    for (const Face& f : m_faces)
        if (f.selected) touch(f.group);
    for (auto& kv : newId) kv.second = m_nextGroup++;
    for (const auto& kv : newId) {
        const auto it = m_groupParent.find(kv.first);
        if (it != m_groupParent.end()) m_groupParent[kv.second] = newId.count(it->second) ? newId[it->second] : it->second;
        const auto nm = m_groupName.find(kv.first);
        if (nm != m_groupName.end()) m_groupName[kv.second] = nm->second;
    }
    for (const auto& kv : newId) {  // copies stay on their originals' layers
        const auto it = m_groupLayer.find(kv.first);
        if (it != m_groupLayer.end()) m_groupLayer[kv.second] = it->second;
    }
    auto mapGroup = [&](int g) { return newId.count(g) ? newId[g] : g; };  // the context (or -1) stays

    const std::vector<Edge> oldEdges = m_edges;
    const std::vector<Face> oldFaces = m_faces;
    for (Edge& e : m_edges) e.selected = false;
    for (Face& f : m_faces) f.selected = false;
    const size_t firstNewEdge = m_edges.size();

    const std::vector<GuidePoint> oldPoints = m_guidePoints;  // guide points are copied too
    for (GuidePoint& g : m_guidePoints) g.selected = false;
    for (const GuidePoint& g : oldPoints)
        if (g.selected) {
            addGuidePoint(g.p + d);
            for (GuidePoint& q : m_guidePoints)
                if (nearlyEqual(q.p, g.p + d)) q.selected = true;
        }

    const size_t dimCount = m_dimensions.size();  // selected dimensions are copied too; the copies end up selected
    for (size_t i = 0; i < dimCount; ++i) {
        if (!m_dimensions[i].selected) continue;
        Dimension c = m_dimensions[i];
        c.a += d;
        c.b += d;
        m_dimensions[i].selected = false;
        m_dimensions.push_back(c);
    }

    for (const Edge& e : oldEdges) {  // edges first, so painted lines keep their color
        if (!e.selected) continue;
        OptPoint c = e.center;
        if (c.set) c.p += d;
        if (addEdge(e.a + d, e.b + d, c, mapGroup(e.group))) m_edges.back().color = e.color;
    }
    for (const Face& f : oldFaces) {
        if (!f.selected) continue;
        Face n = f;
        for (Vec3& v : n.verts) v += d;
        n.mapExtras([&](const Vec3& p) { return p + d; });
        n.group = mapGroup(f.group);
        n.selected = true;
        // Outline edges only where the original has a line: adjacent coplanar faces without a line between them are
        // one soft surface, and the copy must not grow lines there.
        for (size_t k = 0; k < n.verts.size(); ++k) {
            const Vec3 p = n.verts[k], q = n.verts[(k + 1) % n.verts.size()];
            bool had = false;
            for (const Edge& o : oldEdges) {
                if ((nearlyEqual(o.a + d, p) && nearlyEqual(o.b + d, q)) || (nearlyEqual(o.a + d, q) && nearlyEqual(o.b + d, p))) {
                    had = true;
                    break;
                }
            }
            if (had) addEdge(p, q, OptPoint(), n.group);
        }
        m_faces.push_back(std::move(n));
    }
    for (size_t i = firstNewEdge; i < m_edges.size(); ++i) m_edges[i].selected = true;
    refreshFlags();
}

void Document::rotateSelected(const Vec3& pivot, const Vec3& axis, float degrees) {
    if (axis.lengthSquared() < 1e-12f) return;
    const Vec3 n = axis.normalized();
    const float rad = degrees * 0.01745329251994329577f;
    moveDimensions([&](const Vec3& p) { return rotatePoint(p, pivot, n, rad); });

    for (Edge& e : m_edges)
        if (e.selected && !e.locked) {
            e.a = rotatePoint(e.a, pivot, n, rad);
            e.b = rotatePoint(e.b, pivot, n, rad);
            if (e.center.set) e.center.p = rotatePoint(e.center.p, pivot, n, rad);
        }
    for (Face& f : m_faces)
        if (f.selected && !f.locked) {
            for (Vec3& v : f.verts) v = rotatePoint(v, pivot, n, rad);
            f.mapExtras([&](const Vec3& p) { return rotatePoint(p, pivot, n, rad); });
        }
    for (GuidePoint& g : m_guidePoints)
        if (g.selected) g.p = rotatePoint(g.p, pivot, n, rad);
    rebuildEdgeIndex();  // edge positions changed
}

// ---------------------------------------------------------------- groups

int Document::rootGroup(int id) const {
    int guard = 0;  // cycles cannot happen, but never loop forever on corrupt data
    while (id >= 0 && guard++ < 10000) {
        auto it = m_groupParent.find(id);
        if (it == m_groupParent.end()) break;
        id = it->second;
    }
    return id;
}

bool Document::groupSelected() {
    if (!hasSelection()) return false;
    const int id = m_nextGroup++;
    if (m_context >= 0) m_groupParent[id] = m_context;  // made inside the group being edited
    // Loose parts join the new group directly. Parts that already belong to a group keep that
    // group, which becomes a child of the new one (this is what makes nesting work).
    auto take = [&](int& group) {
        const int u = unitOf(group);
        if (u == -1) group = id;
        else if (u >= 0 && u != id) m_groupParent[u] = id;
    };
    for (Edge& e : m_edges)
        if (e.selected) take(e.group);
    for (Face& f : m_faces)
        if (f.selected) take(f.group);
    refreshFlags();
    return true;
}

int Document::ungroupSelected() {
    // Top-level groups touched by the selection.
    std::vector<int> roots;
    auto note = [&](int g) {
        const int r = unitOf(g);
        if (r < 0 || isLocked(r)) return;  // loose, outside, or locked (a locked group is not exploded)
        if (std::find(roots.begin(), roots.end(), r) == roots.end()) roots.push_back(r);
    };
    for (const Edge& e : m_edges)
        if (e.selected) note(e.group);
    for (const Face& f : m_faces)
        if (f.selected) note(f.group);

    int released = 0;
    for (int r : roots) {
        // Direct members become loose ...
        // Direct members become loose in the context (inside the group being edited, or the model) ...
        for (Edge& e : m_edges)
            if (e.group == r) { e.group = m_context; ++released; }
        for (Face& f : m_faces)
            if (f.group == r) { f.group = m_context; ++released; }
        // ... and child groups move up one level (their own contents stay grouped).
        for (auto it = m_groupParent.begin(); it != m_groupParent.end();) {
            if (it->second == r) {
                ++released;
                if (m_context >= 0) {
                    it->second = m_context;
                    ++it;
                } else {
                    it = m_groupParent.erase(it);
                }
            } else {
                ++it;
            }
        }
        m_groupParent.erase(r);
        m_groupLayer.erase(r);   // the group is gone; its loose parts are on Layer 0 now
        m_groupName.erase(r);
    }
    refreshFlags();
    return released;
}

void Document::eraseGroup(int id) {
    if (id < 0) return;
    const int root = rootGroup(id);  // a nested group is erased together with the object it is part of
    auto inTree = [&](int g) { return g >= 0 && rootGroup(g) == root; };
    m_edges.erase(std::remove_if(m_edges.begin(), m_edges.end(), [&](const Edge& e) { return inTree(e.group); }),
                  m_edges.end());
    m_faces.erase(std::remove_if(m_faces.begin(), m_faces.end(), [&](const Face& f) { return inTree(f.group); }),
                  m_faces.end());
    forgetGroups(inTree);
    rebuildEdgeIndex();
}

void Document::eraseGroupTree(int id) {
    if (id < 0) return;
    auto inTree = [&](int g) {
        for (int depth = 0; g >= 0 && depth < 1000; ++depth) {
            if (g == id) return true;
            g = groupParent(g);
        }
        return false;
    };
    m_edges.erase(std::remove_if(m_edges.begin(), m_edges.end(), [&](const Edge& e) { return inTree(e.group); }),
                  m_edges.end());
    m_faces.erase(std::remove_if(m_faces.begin(), m_faces.end(), [&](const Face& f) { return inTree(f.group); }),
                  m_faces.end());
    forgetGroups(inTree);
    rebuildEdgeIndex();
}

// The erased groups' own records (name, layer, parent, lock, see-through), or the Outliner and the saved file would
// keep them. `gone` may walk the parents, so those go last.
void Document::forgetGroups(const std::function<bool(int)>& gone) {
    std::vector<int> ids;
    for (const auto& [g, name] : m_groupName)
        if (gone(g)) ids.push_back(g);
    for (const auto& [g, parent] : m_groupParent)
        if (gone(g)) ids.push_back(g);
    for (const auto& [g, layer] : m_groupLayer)
        if (gone(g)) ids.push_back(g);
    for (int g : m_locked)
        if (gone(g)) ids.push_back(g);
    for (int g : m_seeThrough)
        if (gone(g)) ids.push_back(g);
    if (gone(m_context)) m_context = -1;
    for (int g : ids) {
        m_groupName.erase(g);
        m_groupLayer.erase(g);
        m_locked.erase(g);
        m_seeThrough.erase(g);
    }
    for (int g : ids) m_groupParent.erase(g);
}

bool Document::setGroupLayer(int group, int id) {
    if (group < 0 || !layer(id)) return false;
    if (id == 0) m_groupLayer.erase(group);
    else m_groupLayer[group] = id;
    refreshFlags();
    return true;
}

void Document::clear() {
    m_edges.clear();
    m_faces.clear();
    m_edgeKeys.clear();
    m_guides.clear();
    m_guidePoints.clear();
    m_dimensions.clear();
    m_nextGroup = 0;
    m_groupParent.clear();
    m_layers.assign(1, Layer{0, "Layer 0", true});
    m_nextLayer = 1;
    m_groupLayer.clear();
    m_context = -1;
    m_locked.clear();
    m_seeThrough.clear();
    m_groupName.clear();
}

bool Document::bounds(Vec3& lo, Vec3& hi, bool shownOnly) const {
    bool any = false;
    auto add = [&](const Vec3& p) {
        if (!any) {
            lo = hi = p;
            any = true;
            return;
        }
        lo = Vec3(std::min(lo.x(), p.x()), std::min(lo.y(), p.y()), std::min(lo.z(), p.z()));
        hi = Vec3(std::max(hi.x(), p.x()), std::max(hi.y(), p.y()), std::max(hi.z(), p.z()));
    };
    for (const Edge& e : m_edges) {
        if (shownOnly && e.invisible()) continue;
        add(e.a);
        add(e.b);
    }
    for (const Face& f : m_faces)
        if (!shownOnly || !f.invisible())
            for (const Vec3& v : f.verts) add(v);
    return any;
}

std::vector<int> Document::coplanarConnectedFaces(int index) const {
    std::vector<int> out;
    if (index < 0 || index >= int(m_faces.size())) return out;
    const Face& base = m_faces[size_t(index)];
    const Vec3 n = base.normal();
    // Faces in the same plane, facing the same way.
    std::vector<int> cand;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const Face& f = m_faces[i];
        if (f.verts.size() < 3) continue;
        if (Vec3::dotProduct(f.normal(), n) < 0.9999f) continue;
        if (std::fabs(Vec3::dotProduct(f.verts[0] - base.verts[0], n)) > 2e-3f) continue;
        cand.push_back(int(i));
    }
    // Do two edges run along each other for some length?
    auto overlap = [](const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1) {
        const Vec3 d = a1 - a0;
        const float len = d.length();
        if (len < 1e-6f) return false;
        const Vec3 u = d * (1.f / len);
        auto off = [&](const Vec3& p) {
            const Vec3 w = p - a0;
            return (w - u * Vec3::dotProduct(w, u)).length();
        };
        bool collinear = off(b0) <= 1e-3f && off(b1) <= 1e-3f;
        if (!collinear) {  // a short edge a hair off the line of a long one: judge by the long one
            const Vec3 e = b1 - b0;
            const float el = e.length();
            if (el < 1e-6f) return false;
            const Vec3 eu = e * (1.f / el);
            auto off2 = [&](const Vec3& p) {
                const Vec3 w = p - b0;
                return (w - eu * Vec3::dotProduct(w, eu)).length();
            };
            collinear = off2(a0) <= 1e-3f && off2(a1) <= 1e-3f;
        }
        if (!collinear) return false;
        float s0 = Vec3::dotProduct(b0 - a0, u), s1 = Vec3::dotProduct(b1 - a0, u);
        if (s0 > s1) std::swap(s0, s1);
        return std::min(s1, len) - std::max(s0, 0.f) > 1e-3f;
    };
    auto touch = [&](const Face& A, const Face& B) {
        for (size_t i = 0; i < A.verts.size(); ++i)
            for (size_t j = 0; j < B.verts.size(); ++j)
                if (overlap(A.verts[i], A.verts[(i + 1) % A.verts.size()], B.verts[j], B.verts[(j + 1) % B.verts.size()])) return true;
        return false;
    };
    std::vector<char> seen(m_faces.size(), 0);
    out.push_back(index);
    seen[size_t(index)] = 1;
    for (size_t q = 0; q < out.size(); ++q)
        for (int c : cand)
            if (!seen[size_t(c)] && touch(m_faces[size_t(out[q])], m_faces[size_t(c)])) {
                seen[size_t(c)] = 1;
                out.push_back(c);
            }
    return out;
}

namespace {
// Do two segments run along each other for some length? If so `mid` is the middle of the shared part.
bool sharedMid(const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1, Vec3& mid) {
    const Vec3 d = a1 - a0;
    const float len = d.length();
    if (len < 1e-6f) return false;
    const Vec3 u = d * (1.f / len);
    auto off = [&](const Vec3& p, const Vec3& o, const Vec3& dir) {
        const Vec3 w = p - o;
        return (w - dir * Vec3::dotProduct(w, dir)).length();
    };
    bool collinear = off(b0, a0, u) <= 1e-3f && off(b1, a0, u) <= 1e-3f;
    if (!collinear) {
        const Vec3 e = b1 - b0;
        const float el = e.length();
        if (el < 1e-6f) return false;
        const Vec3 eu = e * (1.f / el);
        collinear = off(a0, b0, eu) <= 1e-3f && off(a1, b0, eu) <= 1e-3f;
    }
    if (!collinear) return false;
    float s0 = Vec3::dotProduct(b0 - a0, u), s1 = Vec3::dotProduct(b1 - a0, u);
    if (s0 > s1) std::swap(s0, s1);
    const float lo = std::max(s0, 0.f), hi = std::min(s1, len);
    if (hi - lo <= 1e-3f) return false;
    mid = a0 + u * ((lo + hi) * 0.5f);
    return true;
}
float distToSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = b - a;
    const float L2 = Vec3::dotProduct(ab, ab);
    if (L2 < 1e-12f) return (p - a).length();
    const float t = std::clamp(Vec3::dotProduct(p - a, ab) / L2, 0.f, 1.f);
    return (a + ab * t - p).length();
}
}  // namespace

std::vector<int> Document::softSurfaceFaces(int index) const {
    std::vector<int> out;
    if (index < 0 || index >= int(m_faces.size())) return out;
    const Face& base = m_faces[size_t(index)];
    const Vec3 n = base.normal();
    std::vector<int> cand;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const Face& f = m_faces[i];
        if (f.verts.size() < 3) continue;
        if (Vec3::dotProduct(f.normal(), n) < 0.9999f) continue;
        if (std::fabs(Vec3::dotProduct(f.verts[0] - base.verts[0], n)) > 2e-3f) continue;
        cand.push_back(int(i));
    }
    auto hasEdgeAt = [&](const Vec3& p) {
        for (const Edge& e : m_edges)
            if (distToSegment(p, e.a, e.b) < 1e-3f) return true;
        return false;
    };
    // Joined: some boundary segment shared by the two faces carries no drawn edge.
    auto joined = [&](const Face& A, const Face& B) {
        for (size_t i = 0; i < A.verts.size(); ++i)
            for (size_t j = 0; j < B.verts.size(); ++j) {
                Vec3 mid;
                if (sharedMid(A.verts[i], A.verts[(i + 1) % A.verts.size()], B.verts[j], B.verts[(j + 1) % B.verts.size()], mid) &&
                    !hasEdgeAt(mid))
                    return true;
            }
        return false;
    };
    std::vector<char> seen(m_faces.size(), 0);
    out.push_back(index);
    seen[size_t(index)] = 1;
    for (size_t q = 0; q < out.size(); ++q)
        for (int c : cand)
            if (!seen[size_t(c)] && joined(m_faces[size_t(out[q])], m_faces[size_t(c)])) {
                seen[size_t(c)] = 1;
                out.push_back(c);
            }
    return out;
}

void Document::extrudeFaces(const std::vector<int>& indices, float dist) {
    if (indices.empty() || std::fabs(dist) < 1e-4f) return;
    pushPull(*this, indices, dist);
}

int Document::insertDocument(const Document& part, const Vec3& offset, int quarterTurns) {
    if (part.m_edges.empty() && part.m_faces.empty()) return -1;
    const int turns = ((quarterTurns % 4) + 4) % 4;
    auto place = [&](const Vec3& p) {
        float x = p.x(), y = p.y();
        for (int i = 0; i < turns; ++i) {  // +90 degrees about z: (x, y) -> (-y, x)
            const float t = x;
            x = -y;
            y = t;
        }
        return Vec3(x, y, p.z()) + offset;
    };
    const int top = m_nextGroup++;
    std::unordered_map<int, int> ids;  // the part's group ids -> new ids here
    auto groupFor = [&](int g) -> int {
        if (g < 0) return top;
        auto it = ids.find(g);
        if (it != ids.end()) return it->second;
        const int id = m_nextGroup++;
        ids[g] = id;
        return id;
    };
    for (const Edge& e : part.m_edges) groupFor(e.group);
    for (const Face& f : part.m_faces) groupFor(f.group);
    if (m_context >= 0) m_groupParent[top] = m_context;  // placed inside the group being edited
    for (const auto& [g, id] : ids) {  // nesting: the part's top-level groups hang under the new group
        const auto it = part.m_groupParent.find(g);
        m_groupParent[id] = it != part.m_groupParent.end() && ids.count(it->second) ? ids[it->second] : top;
    }
    copyLayersFrom(part, ids);
    for (const auto& [g, id] : ids) {
        const std::string n = part.groupName(g);
        if (!n.empty()) m_groupName[id] = n;
        if (part.m_locked.count(g)) m_locked.insert(id);
        if (part.m_seeThrough.count(g)) m_seeThrough.insert(id);
    }
    for (const Edge& e : part.m_edges) {
        Edge n = e;
        n.a = place(e.a);
        n.b = place(e.b);
        if (n.center.set) n.center.p = place(n.center.p);
        n.selected = false;
        n.group = groupFor(e.group);
        m_edgeKeys.insert(edgeKey(n.a, n.b));
        m_edges.push_back(n);
    }
    for (const Face& f : part.m_faces) {
        Face n = f;
        for (Vec3& v : n.verts) v = place(v);
        n.mapExtras(place);
        n.selected = false;
        n.group = groupFor(f.group);
        m_faces.push_back(std::move(n));
    }
    refreshFlags();
    return top;
}

Document Document::copySelection(const Vec3& shift) const {
    Document out;
    // Groups are taken relative to the context: the group being edited and its parents are not part of the copy.
    auto rel = [&](int g) { return g < 0 || inContextChain(g) ? -1 : g; };
    for (const Edge& e : m_edges) {
        if (!e.selected) continue;
        Edge n = e;
        n.group = rel(e.group);
        n.faded = n.locked = false;
        n.a += shift;
        n.b += shift;
        if (n.center.set) n.center.p += shift;
        n.selected = false;
        if (out.m_edgeKeys.insert(edgeKey(n.a, n.b)).second) out.m_edges.push_back(n);
    }
    for (const Face& f : m_faces) {
        if (!f.selected) continue;
        Face n = f;
        n.group = rel(f.group);
        n.faded = n.locked = false;
        for (Vec3& v : n.verts) v += shift;
        n.mapExtras([&](const Vec3& p) { return p + shift; });
        n.selected = false;
        out.m_faces.push_back(std::move(n));
    }
    for (const auto& [child, parent] : m_groupParent)
        if (!inContextChain(child) && !inContextChain(parent)) out.m_groupParent[child] = parent;
    out.m_nextGroup = m_nextGroup;
    out.m_groupName = m_groupName;
    for (int g : m_locked)
        if (!inContextChain(g)) out.m_locked.insert(g);
    for (int g : m_seeThrough)
        if (!inContextChain(g)) out.m_seeThrough.insert(g);
    out.m_layers = m_layers;
    out.m_nextLayer = m_nextLayer;
    out.m_groupLayer = m_groupLayer;
    out.refreshFlags();
    return out;
}

bool Document::selectionBounds(Vec3& lo, Vec3& hi) const {
    bool any = false;
    auto grow = [&](const Vec3& p) {
        if (!any) {
            lo = hi = p;
            any = true;
            return;
        }
        lo = Vec3(std::min(lo.x(), p.x()), std::min(lo.y(), p.y()), std::min(lo.z(), p.z()));
        hi = Vec3(std::max(hi.x(), p.x()), std::max(hi.y(), p.y()), std::max(hi.z(), p.z()));
    };
    for (const Edge& e : m_edges)
        if (e.selected) grow(e.a), grow(e.b);
    for (const Face& f : m_faces)
        if (f.selected)
            for (const Vec3& v : f.verts) grow(v);
    return any;
}

// ---------------------------------------------------------------- layers

const Layer* Document::layer(int id) const {
    for (const Layer& l : m_layers)
        if (l.id == id) return &l;
    return nullptr;
}

namespace {
std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::string();
    const size_t b = s.find_last_not_of(" \t\r\n");
    std::string out = s.substr(a, b - a + 1);
    for (char& c : out)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';  // one line in the file
    return out;
}
}  // namespace

int Document::addLayer(const std::string& wanted) {
    auto taken = [&](const std::string& n) {
        for (const Layer& l : m_layers)
            if (l.name == n) return true;
        return false;
    };
    std::string name = trimmed(wanted);
    if (name.empty()) {
        for (int n = int(m_layers.size());; ++n)
            if (!taken(name = "Layer " + std::to_string(n))) break;
    } else if (taken(name)) {
        const std::string base = name;
        for (int n = 2;; ++n)
            if (!taken(name = base + " (" + std::to_string(n) + ")")) break;
    }
    const int id = m_nextLayer++;
    m_layers.push_back(Layer{id, name, true});
    return id;
}

bool Document::renameLayer(int id, const std::string& wanted) {
    const std::string name = trimmed(wanted);
    if (id == 0 || name.empty()) return false;
    Layer* target = nullptr;
    for (Layer& l : m_layers) {
        if (l.id == id) target = &l;
        else if (l.name == name) return false;
    }
    if (!target || target->name == name) return false;
    target->name = name;
    return true;
}

bool Document::deleteLayer(int id) {
    if (id == 0) return false;
    const auto it = std::find_if(m_layers.begin(), m_layers.end(), [&](const Layer& l) { return l.id == id; });
    if (it == m_layers.end()) return false;
    m_layers.erase(it);
    for (auto g = m_groupLayer.begin(); g != m_groupLayer.end();) {
        if (g->second == id) g = m_groupLayer.erase(g);
        else ++g;
    }
    refreshFlags();
    return true;
}

bool Document::setLayerVisible(int id, bool visible) {
    if (id == 0) return false;
    for (Layer& l : m_layers)
        if (l.id == id) {
            if (l.visible == visible) return false;
            l.visible = visible;
            refreshFlags();
            if (!visible) {  // like SketchUp: what disappears is no longer selected (and a group stays whole)
                bool lost = false;
                for (const Edge& e : m_edges) lost = lost || (e.selected && e.offLayer);
                for (const Face& f : m_faces) lost = lost || (f.selected && f.offLayer);
                if (lost) clearSelection();
            }
            return true;
        }
    return false;
}

int Document::groupLayer(int group) const {
    if (group < 0) return 0;
    const auto it = m_groupLayer.find(group);
    return it == m_groupLayer.end() ? 0 : it->second;
}

int Document::setSelectionLayer(int id) {
    if (!layer(id)) return 0;
    std::unordered_set<int> roots;
    for (const Edge& e : m_edges)
        if (e.selected && unitOf(e.group) >= 0) roots.insert(unitOf(e.group));
    for (const Face& f : m_faces)
        if (f.selected && unitOf(f.group) >= 0) roots.insert(unitOf(f.group));
    int n = 0;
    for (int r : roots) {
        if (groupLayer(r) == id) continue;
        if (id == 0) m_groupLayer.erase(r);
        else m_groupLayer[r] = id;
        ++n;
    }
    if (n > 0) refreshFlags();
    return n;
}

Document::SelectionInfo Document::selectionInfo() const {
    SelectionInfo info;
    std::unordered_set<int> roots;
    for (const Edge& e : m_edges) {
        if (!e.selected) continue;
        ++info.edges;
        const int u = unitOf(e.group);
        if (u == -1) ++info.looseEdges;
        else if (u >= 0) roots.insert(u);
    }
    for (const Face& f : m_faces) {
        if (!f.selected) continue;
        ++info.faces;
        const int u = unitOf(f.group);
        if (u == -1) ++info.looseFaces;
        else if (u >= 0) roots.insert(u);
    }
    info.groups = int(roots.size());
    for (int r : roots) {
        const int l = groupLayer(r);
        if (info.layer == -1) info.layer = l;
        else if (info.layer != l) info.layer = -2;
    }
    return info;
}

int Document::layerUseCount(int id) const {
    std::unordered_set<int> groups;  // groups that exist (have at least one element), with all their parents
    auto note = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000 && groups.insert(g).second; ++guard) {
            const auto it = m_groupParent.find(g);
            if (it == m_groupParent.end()) break;
            g = it->second;
        }
    };
    for (const Edge& e : m_edges) note(e.group);
    for (const Face& f : m_faces) note(f.group);
    int n = 0;
    for (int g : groups) n += groupLayer(g) == id;
    return n;
}

void Document::refreshFlags() {
    for (Edge& e : m_edges) {
        e.faded = m_context >= 0 && unitOf(e.group) == -2;
        e.locked = !m_locked.empty() && isLocked(e.group);
        e.seeThrough = !m_seeThrough.empty() && isSeeThrough(e.group);
    }
    for (Face& f : m_faces) {
        f.faded = m_context >= 0 && unitOf(f.group) == -2;
        f.locked = !m_locked.empty() && isLocked(f.group);
        f.seeThrough = !m_seeThrough.empty() && isSeeThrough(f.group);
    }
    std::unordered_set<int> hiddenLayers;
    for (const Layer& l : m_layers)
        if (!l.visible) hiddenLayers.insert(l.id);
    if (hiddenLayers.empty()) {
        for (Edge& e : m_edges) e.offLayer = false;
        for (Face& f : m_faces) f.offLayer = false;
        return;
    }
    std::unordered_map<int, bool> memo;  // group -> off (it or a parent is on a hidden layer)
    std::function<bool(int)> off = [&](int g) -> bool {
        if (g < 0) return false;
        const auto m = memo.find(g);
        if (m != memo.end()) return m->second;
        memo[g] = false;  // cycle guard
        bool r = hiddenLayers.count(groupLayer(g)) > 0;
        if (!r) {
            const auto p = m_groupParent.find(g);
            if (p != m_groupParent.end()) r = off(p->second);
        }
        return memo[g] = r;
    };
    for (Edge& e : m_edges) e.offLayer = off(e.group);
    for (Face& f : m_faces) f.offLayer = off(f.group);
}

void Document::restoreLayers(int nextId, std::vector<Layer> layers, std::unordered_map<int, int> groupLayer) {
    m_layers.assign(1, Layer{0, "Layer 0", true});
    int maxId = 0;
    for (Layer& l : layers) {
        if (l.id <= 0 || layer(l.id)) continue;
        maxId = std::max(maxId, l.id);
        m_layers.push_back(std::move(l));
    }
    m_nextLayer = std::max(nextId, maxId + 1);
    m_groupLayer.clear();
    for (const auto& [g, l] : groupLayer)
        if (l > 0 && layer(l)) m_groupLayer[g] = l;
    refreshFlags();
}

// ---------------------------------------------------------------- edit context, lock, names, paste

int Document::groupParent(int group) const {
    const auto it = m_groupParent.find(group);
    return it == m_groupParent.end() ? -1 : it->second;
}

int Document::unitOf(int group) const {
    if (group == m_context) return -1;
    int g = group;
    for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
        const int p = groupParent(g);
        if (p == m_context) return g;
        g = p;
    }
    return -2;
}

bool Document::inContextChain(int group) const {
    if (group < 0) return false;
    int g = m_context;
    for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
        if (g == group) return true;
        g = groupParent(g);
    }
    return false;
}

void Document::setContext(int group) {
    clearSelection();
    m_context = group >= 0 && groupExists(group) ? group : -1;
    refreshFlags();
}

std::vector<int> Document::existingGroups() const {
    std::unordered_set<int> seen;
    auto note = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000 && seen.insert(g).second; ++guard) g = groupParent(g);
    };
    for (const Edge& e : m_edges) note(e.group);
    for (const Face& f : m_faces) note(f.group);
    std::vector<int> out(seen.begin(), seen.end());
    std::sort(out.begin(), out.end());
    return out;
}

bool Document::groupExists(int group) const {
    if (group < 0) return false;
    auto inside = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
            if (g == group) return true;
            g = groupParent(g);
        }
        return false;
    };
    for (const Edge& e : m_edges)
        if (inside(e.group)) return true;
    for (const Face& f : m_faces)
        if (inside(f.group)) return true;
    return false;
}

bool Document::groupBounds(int group, Vec3& lo, Vec3& hi) const {
    bool any = false;
    auto inside = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
            if (g == group) return true;
            g = groupParent(g);
        }
        return false;
    };
    auto grow = [&](const Vec3& p) {
        if (!any) {
            lo = hi = p;
            any = true;
            return;
        }
        lo = Vec3(std::min(lo.x(), p.x()), std::min(lo.y(), p.y()), std::min(lo.z(), p.z()));
        hi = Vec3(std::max(hi.x(), p.x()), std::max(hi.y(), p.y()), std::max(hi.z(), p.z()));
    };
    for (const Edge& e : m_edges)
        if (inside(e.group)) grow(e.a), grow(e.b);
    for (const Face& f : m_faces)
        if (inside(f.group))
            for (const Vec3& v : f.verts) grow(v);
    return any;
}

std::vector<int> Document::selectedGroups() const {
    std::unordered_set<int> units;
    for (const Edge& e : m_edges)
        if (e.selected && unitOf(e.group) >= 0) units.insert(unitOf(e.group));
    for (const Face& f : m_faces)
        if (f.selected && unitOf(f.group) >= 0) units.insert(unitOf(f.group));
    std::vector<int> out(units.begin(), units.end());
    std::sort(out.begin(), out.end());
    return out;
}

void Document::selectGroup(int group, bool additive) {
    if (!additive) clearSelection();
    auto inside = [&](int g) {
        for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
            if (g == group) return true;
            g = groupParent(g);
        }
        return false;
    };
    for (Edge& e : m_edges)
        if (inside(e.group)) e.selected = true;
    for (Face& f : m_faces)
        if (inside(f.group)) f.selected = true;
}

bool Document::isLocked(int group) const {
    for (int guard = 0; group >= 0 && guard < 10000; ++guard) {
        if (m_locked.count(group)) return true;
        group = groupParent(group);
    }
    return false;
}

int Document::setSelectionLocked(bool lock) {
    int n = 0;
    for (int g : selectedGroups()) {
        if (lock ? m_locked.insert(g).second : m_locked.erase(g) > 0) ++n;
    }
    if (n > 0) refreshFlags();
    return n;
}

bool Document::isSeeThrough(int group) const {
    for (int guard = 0; group >= 0 && guard < 10000; ++guard) {
        if (m_seeThrough.count(group)) return true;
        group = groupParent(group);
    }
    return false;
}

int Document::setSelectionSeeThrough(bool on) {
    int n = 0;
    for (int g : selectedGroups())
        if (on ? m_seeThrough.insert(g).second : m_seeThrough.erase(g) > 0) ++n;
    if (n > 0) refreshFlags();
    return n;
}

bool Document::selectionAllSeeThrough() const {
    const std::vector<int> groups = selectedGroups();
    if (groups.empty()) return false;
    for (int g : groups)
        if (!m_seeThrough.count(g)) return false;
    return true;
}

void Document::restoreSeeThrough(std::unordered_set<int> groups) {
    m_seeThrough = std::move(groups);
    refreshFlags();
}

bool Document::selectionHasLocked() const {
    for (const Edge& e : m_edges)
        if (e.selected && e.locked) return true;
    for (const Face& f : m_faces)
        if (f.selected && f.locked) return true;
    return false;
}

std::string Document::groupName(int group) const {
    const auto it = m_groupName.find(group);
    return it == m_groupName.end() ? std::string() : it->second;
}

bool Document::setGroupName(int group, const std::string& wanted) {
    if (group < 0) return false;
    std::string name = wanted;
    for (char& c : name)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    while (!name.empty() && name.front() == ' ') name.erase(name.begin());
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (groupName(group) == name) return false;
    if (name.empty()) m_groupName.erase(group);
    else m_groupName[group] = name;
    return true;
}

void Document::restoreGroupExtras(std::unordered_map<int, std::string> names, std::unordered_set<int> locked) {
    m_groupName = std::move(names);
    m_locked = std::move(locked);
    refreshFlags();
}

void Document::copyLayersFrom(const Document& src, const std::unordered_map<int, int>& groupIds) {
    // Layers come along by name: an existing layer of that name is used, otherwise it is added.
    for (const auto& [g, id] : groupIds) {
        const int pl = src.groupLayer(g);
        const Layer* l = pl > 0 ? src.layer(pl) : nullptr;
        if (!l) continue;
        int here = -1;
        for (const Layer& m : m_layers)
            if (m.name == l->name) here = m.id;
        if (here < 0) here = addLayer(l->name);  // new layers start visible, so the new things can be seen
        if (here > 0) m_groupLayer[id] = here;
    }
}

int Document::pasteDocument(const Document& clip, const Vec3& offset) {
    if (clip.m_edges.empty() && clip.m_faces.empty()) return 0;
    clearSelection();
    std::unordered_map<int, int> ids;  // the clip's groups -> new ids here
    auto mapGroup = [&](int g) -> int {
        if (g < 0) return m_context;  // loose -> into the context
        const auto it = ids.find(g);
        if (it != ids.end()) return it->second;
        return ids[g] = m_nextGroup++;
    };
    auto noteChain = [&](int g) {  // every group of the clip in use, with its parents
        for (int guard = 0; g >= 0 && guard < 10000; ++guard) {
            mapGroup(g);
            g = clip.groupParent(g);
        }
    };
    for (const Edge& e : clip.m_edges) noteChain(e.group);
    for (const Face& f : clip.m_faces) noteChain(f.group);
    for (const auto& [g, id] : ids) {
        const int p = clip.groupParent(g);
        if (p >= 0 && ids.count(p)) m_groupParent[id] = ids[p];
        else if (m_context >= 0) m_groupParent[id] = m_context;
        const std::string n = clip.groupName(g);
        if (!n.empty()) m_groupName[id] = n;
        if (clip.m_locked.count(g)) m_locked.insert(id);
        if (clip.m_seeThrough.count(g)) m_seeThrough.insert(id);
    }
    copyLayersFrom(clip, ids);
    int n = 0;
    for (const Edge& e : clip.m_edges) {
        Edge c = e;
        c.a += offset;
        c.b += offset;
        if (c.center.set) c.center.p += offset;
        c.group = mapGroup(e.group);
        c.selected = true;
        m_edgeKeys.insert(edgeKey(c.a, c.b));
        m_edges.push_back(c);  // kept even where it coincides with an edge of another object
        ++n;
    }
    for (const Face& f : clip.m_faces) {
        Face c = f;
        for (Vec3& v : c.verts) v += offset;
        c.mapExtras([&](const Vec3& p) { return p + offset; });
        c.group = mapGroup(f.group);
        c.selected = true;
        m_faces.push_back(std::move(c));
        ++n;
    }
    refreshFlags();
    return n;
}

// ---------------------------------------------------------------- face orientation

bool Document::orientFace(int index) {
    if (index < 0 || index >= int(m_faces.size())) return false;
    bool turned = false;
    // Votes from neighbors (the same group's faces sharing part of an edge): a neighbor running along a shared edge
    // in the same direction says "turn". True if more neighbors say so than not.
    auto wantsTurn = [&](int fi) {
        const Face& f = m_faces[size_t(fi)];
        const Vec3 fn = f.normal();
        int same = 0, opposite = 0;
        const size_t n = f.verts.size();
        for (size_t k = 0; k < n; ++k) {
            const Vec3 p = f.verts[k], q = f.verts[(k + 1) % n];
            const Vec3 d = q - p;
            for (size_t j = 0; j < m_faces.size(); ++j) {
                if (int(j) == fi || m_faces[j].group != f.group) continue;
                const auto& v = m_faces[j].verts;
                // A neighbor in the same plane (a gable drawn on top of its wall) is sure: the two are one surface and
                // face the same way. A neighbor at an angle can be wrong where three faces meet at one edge.
                const int weight = std::fabs(Vec3::dotProduct(fn, m_faces[j].normal())) > 0.9999f ? 100 : 1;
                for (size_t i = 0; i < v.size(); ++i) {
                    const Vec3 a = v[i], b = v[(i + 1) % v.size()];
                    if (!segmentsOverlap(p, q, a, b)) continue;
                    (Vec3::dotProduct(d, b - a) > 0.f ? same : opposite) += weight;
                }
            }
        }
        return same > opposite;
    };
    if (wantsTurn(index)) {
        std::reverse(m_faces[size_t(index)].verts.begin(), m_faces[size_t(index)].verts.end());
        turned = true;
    }

    // Every face of the object (connected faces of the same group) should point out of the solid it bounds. Ray
    // parity tells: a ray from the face along its normal that crosses the object's faces an odd number of times
    // starts inside the solid, so that face points inward and is turned. For an open surface (no solid) rays leave
    // without crossing anything, so nothing changes and the neighbor vote above stands.
    const int group = m_faces[size_t(index)].group;
    std::unordered_map<detail::EdgeKey, std::vector<int>, detail::EdgeKeyHash> bySegment;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        if (m_faces[i].group != group) continue;
        const auto& v = m_faces[i].verts;
        for (size_t k = 0; k < v.size(); ++k) bySegment[edgeKey(v[k], v[(k + 1) % v.size()])].push_back(int(i));
    }
    std::vector<char> seen(m_faces.size(), 0);
    std::vector<int> comp{index};
    seen[size_t(index)] = 1;
    constexpr size_t kMaxObject = 1500;  // a bigger object is left alone (the check is quadratic in its faces)
    for (size_t head = 0; head < comp.size() && comp.size() <= kMaxObject; ++head) {
        const auto& v = m_faces[size_t(comp[head])].verts;
        for (size_t k = 0; k < v.size(); ++k)
            for (int o : bySegment[edgeKey(v[k], v[(k + 1) % v.size()])])
                if (!seen[size_t(o)]) {
                    seen[size_t(o)] = 1;
                    comp.push_back(o);
                }
    }
    if (comp.size() < 4 || comp.size() > kMaxObject) return turned;
    std::vector<int> inward, undecided;
    for (int i : comp) {
        const Face& f = m_faces[size_t(i)];
        Vec3 c(0, 0, 0);
        for (const Vec3& p : f.verts) c += p;
        c = c * (1.f / float(f.verts.size()));
        // Rays both ways, slightly off the normal so they do not run exactly through an edge or corner of another face.
        // On the outside of one solid, the front ray leaves without crossing anything (even) and the back ray crosses
        // the far side (odd); pointing inward it is the other way round. Same parity both ways means the face is not
        // simply on the outside of one solid (an inside wall, or the shared top of a box with a roof on it): then the
        // neighbor vote stands.
        auto crossings = [&](const Vec3& d) {
            const Vec3 dir = (d + Vec3(0.0123f, 0.0071f, 0.0037f)).normalized();
            const Ray ray{c + dir * 1e-4f, dir};
            int hits = 0;
            for (int j : comp) {
                if (j == i) continue;
                float t = 0.f;
                if (rayFace(m_faces[size_t(j)], ray, t) && t > 1e-4f) ++hits;
            }
            return hits;
        };
        const int front = crossings(f.normal()), back = crossings(Vec3(0, 0, 0) - f.normal());
        if (front % 2 == 1 && back % 2 == 0) inward.push_back(i);
        else if (front % 2 == back % 2) undecided.push_back(i);
    }
    for (int i : inward) std::reverse(m_faces[size_t(i)].verts.begin(), m_faces[size_t(i)].verts.end());
    if (!inward.empty()) turned = true;
    // Faces the rays cannot decide follow the majority of their neighbors (a face made before its neighbors were
    // turned the right way catches up). A few rounds, so a change can spread; never more than that.
    for (int round = 0; round < 4; ++round) {
        bool changed = false;
        for (int i : undecided)
            if (wantsTurn(i)) {
                std::reverse(m_faces[size_t(i)].verts.begin(), m_faces[size_t(i)].verts.end());
                changed = turned = true;
            }
        if (!changed) break;
    }
    return turned;
}

// ---------------------------------------------------------------- imported pictures

int Document::addImage(std::shared_ptr<const RefImage> img, const Vec3& origin, float width) {
    if (!img || !(width > 0.f)) return -1;
    const float height = width * img->aspect();
    Face f;
    f.verts = {origin, origin + Vec3(width, 0, 0), origin + Vec3(width, height, 0), origin + Vec3(0, height, 0)};
    f.image = std::move(img);
    f.texO = f.verts[0];
    f.texU = f.verts[1];
    f.texV = f.verts[3];
    const int id = m_nextGroup++;
    if (m_context >= 0) m_groupParent[id] = m_context;
    f.group = id;
    clearSelection();
    for (size_t i = 0; i < 4; ++i) {  // its own outline, even where another object has a line in the same place
        Edge e;
        e.a = f.verts[i];
        e.b = f.verts[(i + 1) % 4];
        e.group = id;
        e.selected = true;
        m_edgeKeys.insert(edgeKey(e.a, e.b));
        m_edges.push_back(e);
    }
    std::string name = f.image->name.empty() ? std::string("Image") : "Image " + f.image->name;
    f.selected = true;
    m_faces.push_back(std::move(f));
    setGroupName(id, name);
    refreshFlags();
    return id;
}

void Document::scaleModel(const Vec3& pivot, float factor) {
    if (!(factor > 0.f)) return;
    auto map = [&](const Vec3& p) { return pivot + (p - pivot) * factor; };
    for (Edge& e : m_edges) {
        e.a = map(e.a);
        e.b = map(e.b);
        if (e.center.set) e.center.p = map(e.center.p);
    }
    for (Face& f : m_faces) {
        for (Vec3& v : f.verts) v = map(v);
        f.mapExtras(map);
    }
    for (Guide& g : m_guides) {
        g.a = map(g.a);
        g.b = map(g.b);
    }
    for (GuidePoint& g : m_guidePoints) g.p = map(g.p);
    for (Dimension& d : m_dimensions) {
        d.a = map(d.a);
        d.b = map(d.b);
        d.offset = d.offset * factor;
    }
    rebuildEdgeIndex();
}
