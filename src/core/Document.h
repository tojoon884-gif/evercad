#pragma once

#include "core/Color.h"
#include "core/Geometry.h"
#include "core/RefImage.h"

#include <array>
#include <string>
#include <functional>
#include <unordered_set>
#include <unordered_map>
#include <vector>

// A point that may or may not be present (circle / arc / rectangle centers).
struct OptPoint {
    Vec3 p;
    bool set = false;
};

// A straight edge between two points.
struct Edge {
    Vec3 a, b;
    Color color;           // unset = default edge color
    bool selected = false;
    bool hidden = false;   // Edit > Hide: not drawn, not picked, not snapped to
    bool offLayer = false; // derived: one of its groups is on a hidden layer (Document::refreshFlags)
    bool faded = false;    // derived: outside the group being edited (drawn faded, not picked)
    bool locked = false;   // derived: in a locked group
    bool seeThrough = false;  // derived: in a see-through group (drawn half transparent)
    int group = -1;        // -1 = loose; otherwise the id shared by all members of one group
    OptPoint center;       // set on arc segments: the arc's center, a snap target

    bool invisible() const { return hidden || offLayer; }  // not drawn, picked or snapped to
    bool pickable() const { return !hidden && !offLayer && !faded; }
};

// A planar, CONVEX polygon (the renderer uses a triangle fan). Vertices are
// counter-clockwise when seen from the side the normal points to.
struct Face {
    std::vector<Vec3> verts;
    Color color;           // unset = default face color
    bool selected = false;
    bool hidden = false;   // Edit > Hide
    bool offLayer = false; // derived: one of its groups is on a hidden layer
    bool faded = false;    // derived: outside the group being edited
    bool locked = false;   // derived: in a locked group
    bool seeThrough = false;  // derived: in a see-through group (drawn half transparent)
    int group = -1;        // -1 = loose; otherwise the id shared by all members of one group
    OptPoint center;       // set on circles and rectangles: a snap target
    // An imported picture drawn on this face (File > Import Image; see RefImage). The picture's frame is three
    // points: texO = its bottom-left corner, texU = bottom-right, texV = top-left. They move with the face (like the
    // snap center), so moving, turning or scaling the face carries the picture along.
    std::shared_ptr<const RefImage> image;
    Vec3 texO, texU, texV;

    bool invisible() const { return hidden || offLayer; }
    bool pickable() const { return !hidden && !offLayer && !faded; }

    // Applies `map` to the points that ride along with the corners: the snap center and the picture's frame.
    template <class Fn>
    void mapExtras(const Fn& map) {
        if (center.set) center.p = map(center.p);
        if (image) {
            texO = map(texO);
            texU = map(texU);
            texV = map(texV);
        }
    }

    // Newell's method: robust normal for any planar polygon.
    Vec3 normal() const {
        Vec3 n;
        const size_t c = verts.size();
        for (size_t i = 0; i < c; ++i) {
            const Vec3& a = verts[i];
            const Vec3& b = verts[(i + 1) % c];
            n += Vec3((a.y() - b.y()) * (a.z() + b.z()),
                           (a.z() - b.z()) * (a.x() + b.x()),
                           (a.x() - b.x()) * (a.y() + b.y()));
        }
        return n.normalized();
    }
};

namespace detail {
struct EdgeKey {
    std::array<long long, 6> v;
    bool operator==(const EdgeKey& o) const { return v == o.v; }
};
struct EdgeKeyHash {
    size_t operator()(const EdgeKey& k) const noexcept {
        size_t h = 1469598103934665603ull;
        for (long long x : k.v) h ^= std::hash<long long>()(x) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
        return h;
    }
};
}  // namespace detail

// A construction guide (SketchUp's dashed guide line). It is not part of the model: it only
// helps drawing, snapping and measuring. `infinite` guides continue past both points.
struct Guide {
    Vec3 a, b;
    bool infinite = true;
    bool selected = false;  // Select tool; Delete removes selected guides
};

// A guide point: a mark to snap to. It can be selected and deleted like other objects.
struct GuidePoint {
    Vec3 p;
    bool selected = false;
    bool hidden = false;
};

// A linear dimension (Dimension tool): the distance from a to b, drawn as a dimension line parallel to a-b, moved
// out from the measured points by `offset` (square to a-b), with extension lines back to the points and the length
// as text in the middle. The text is the live distance in the current unit. Like guides it is not model geometry, but
// it is saved, undone, selected and deleted like an object; its end points follow geometry that moves under them.
// `axis` 0/1/2 makes it measure only the red (x), green (y) or blue (z) part of the distance: its line then runs along
// that axis from a's extension line, and the extension line from b meets the end of it. -1 (the default) measures
// the straight distance a-b.
struct Dimension {
    Vec3 a, b;
    Vec3 offset;
    bool selected = false;
    int axis = -1;
    float along() const { return axis < 0 ? (b - a).length() : (b - a)[axis]; }  // signed when axis-locked
    float length() const { return std::fabs(along()); }
    Vec3 measureDir() const {  // unit direction measured (zero when a and b coincide)
        if (axis >= 0) {
            Vec3 e(0, 0, 0);
            e[axis] = 1.f;
            return e;
        }
        const Vec3 v = b - a;
        return v.length() > 1e-9f ? v.normalized() : Vec3(0, 0, 0);
    }
    Vec3 lineA() const { return a + offset; }  // the dimension line's two ends
    Vec3 lineB() const { return axis < 0 ? b + offset : lineA() + measureDir() * along(); }
    Vec3 textPoint() const { return (lineA() + lineB()) * 0.5f; }
};

// A layer (SketchUp: layer / tag): a name and a visibility switch for the groups put on it. Layer 0 (id 0) always
// exists, cannot be renamed or deleted, and is where all loose geometry lives: like SketchUp's advice, raw edges and
// faces stay on Layer 0 and only groups are put on other layers, so geometry is never tangled across layers.
struct Layer {
    int id = 0;
    std::string name;
    bool visible = true;
};

// The model: free-standing edges plus faces. All mutation goes through this
// class so invariants (no duplicate edges, outward normals) live in one place.
//
// Document is a plain value type: copying it is how History takes snapshots.
class Document {
public:
    const std::vector<Edge>& edges() const { return m_edges; }
    const std::vector<Face>& faces() const { return m_faces; }
    bool isEmpty() const { return m_edges.empty() && m_faces.empty(); }

    // Adds an edge unless a (near-)identical one exists. Returns true if added.
    // `center` marks the arc center this edge belongs to (used for center snapping).
    // `group` puts the new edge into that group (-1 = loose).
    bool addEdge(const Vec3& a, const Vec3& b, const OptPoint& center = OptPoint(), int group = -1);

    // Adds a face, and by default its boundary edges. Returns the new index, or -1.
    // Hook for later: this is where automatic face detection / face splitting goes.
    int addFace(Face f, bool withBoundaryEdges = true);

    // T-junctions: if `p` lies strictly inside an existing edge, that edge is cut into two edges at
    // `p`, and every face with that edge on its outline gets `p` as an extra (straight) corner.
    // Needed so a line that starts on the middle of an edge connects to it. Returns how many
    // edges were cut.
    // Only edges and faces lying directly in the current context (loose geometry, or the open group's own) are cut:
    // drawing never changes a group from outside it.
    int insertVertexOnEdges(const Vec3& p);

    // Turns a face made from lines so it agrees with the faces around it (the same group's faces that share part of
    // one of its edges): on a consistent surface two neighbors run along their common edge in opposite directions.
    // With no neighbor the face is left as it is. Then every face of the object it belongs to that points into the
    // solid the object bounds (ray parity) is turned to point outward. Returns true if anything turned.
    bool orientFace(int index);

    // Low-level: replaces every edge and face at once (Push/Pull rebuilds whole planes on copies and commits them
    // here). The derived flags are refreshed.
    void setGeometry(std::vector<Edge> edges, std::vector<Face> faces);

    // Low-level: overwrite a face in place (its selection flag and index stay valid for the caller).
    void replaceFace(int index, Face f);

    void eraseFace(int index);  // leaves the boundary edges, like SketchUp
    void eraseEdge(int index);
    // Removes only the line, leaving every face alone (for lines that merely split one flat surface).
    void eraseEdgeKeepFaces(int index);
    // Deletes everything selected: selected faces, selected edges, and (like eraseEdge) any face
    // bounded by a selected edge. The outline of a selected face is kept (lines stay when you delete
    // just a surface); inside a selected solid every line goes. Returns how many were removed.
    // `everyEdge`: remove every selected edge, outlines of lone faces too (Cut).
    int eraseSelected(bool everyEdge = false);  // also removes faces bounded by that edge

    // Push/Pull of one face by `dist` along its normal (negative = into the back side). See core/PushPull.h: the face
    // is swept and every plane the sweep touches is rebuilt from its lines, so pulling a box's top stretches its
    // walls, a face drawn on a wall digs a pocket or hole, and a lone face becomes a box.
    void extrudeFace(int index, float dist);

    // Paint bucket. Passing an unset Color removes the paint.
    // Out-of-range indices are ignored. Callers record() history first.
    void paintFace(int index, const Color& c);
    // The face and every face connected to it (sharing part of an edge, chains included) that lies in the
    // same plane and faces the same way: the whole surface of a wall front, with its doors and pockets cut
    // out. The face itself comes first.
    std::vector<int> coplanarConnectedFaces(int index) const;
    // The "soft" surface of a face: it plus the faces in the same plane (same facing) that join it along a
    // boundary where no edge is drawn (pieces of one area, e.g. what Double-click or Embed cut into convex
    // faces). Faces separated by a drawn line are different surfaces. The face itself comes first.
    std::vector<int> softSurfaceFaces(int index) const;
    // Push/Pull of a whole soft surface in one go (core/PushPull.h): the faces move together and walls are made only
    // along the outline of the whole (and around its holes), not along the invisible cuts between the faces.
    // The faces must be coplanar and face the same way; with one face this is extrudeFace.
    void extrudeFaces(const std::vector<int>& indices, float dist);
    void paintEdge(int index, const Color& c);
    // Paints what is selected: every selected face, or, when no face is selected, every selected edge.
    // Returns how many faces / edges changed color (0 = nothing to do).
    int paintSelected(const Color& c);

    // ---- Selection. Flags live on the edges and faces themselves, so they can
    // never point at the wrong element after an erase, and undo restores them.
    // Selecting a face also selects its boundary edges; selecting any member of a
    // group selects the whole group. With `additive`, the click toggles instead
    // of replacing the selection.
    void clearSelection();
    void selectAll();
    // Hide / unhide. hideSelected hides the selected edges, faces and guide points and clears the selection;
    // showAll makes everything visible again. Both return how many objects changed.
    int hideSelected();
    int showAll();
    int hiddenCount() const;
    void selectEdge(int index, bool additive);
    void selectFace(int index, bool additive);
    // "Volume" selection (double-click): the clicked face plus every face reachable
    // through shared edges, with all their outlines. For an extruded rectangle
    // that is the whole box. With `additive` it adds to the selection (it never
    // toggles). selectConnectedEdge starts from a face that contains the edge,
    // or just selects the edge if it bounds no face.
    void selectConnectedFace(int index, bool additive);
    void selectConnectedEdge(int index, bool additive);
    // Step-by-step growth (each double-click): adds every unselected face that touches a selected
    // face along an edge (shared, or overlapping in part, so T-junctions count). Returns how many
    // faces were added; 0 means nothing more is connected.
    int expandSelection();
    // Everything connected to the selection, however far: repeats expandSelection and also follows lines that
    // share an end point with a selected line. Returns how many faces and edges were added.
    int selectConnected();
    // Index of a face whose outline contains edge `index`, or -1.
    int faceContainingEdge(int index) const;
    // The closed solid (a shell of faces joined edge to edge, every edge used by two of them) that loose face `face`
    // belongs to, found by walking across each edge to the face that turns most tightly inward. Where two solids
    // touch (a sheet of plywood laid on joists, sharing lines with them) the walk stays on the first one. Empty if
    // the face is in a group or is not part of a closed shell.
    std::vector<int> solidAt(int face) const;
    // Triple-click, after selectConnected: if the face's closed solid is only part of what got selected, select just
    // that solid (its faces and lines) and return true; otherwise change nothing and return false.
    bool selectSolidOnly(int face);
    // True if the selected faces form a closed solid: every edge is shared by
    // exactly two selected faces.
    bool selectionIsClosedVolume() const;

    // Box selection on the screen. `project` maps a world point to screen x/y and returns false
    // if the point cannot be shown (behind the eye); `r` is the box in the same screen units.
    //  * window (crossing = false): selects what lies COMPLETELY inside the box.
    //  * crossing (crossing = true): selects what is inside OR TOUCHED by the box.
    // A group counts as one object: a window needs every part of it inside, a crossing needs
    // any part to touch. Hidden geometry is selected too (there is no occlusion test).
    // With `additive` the result is added to the current selection, otherwise it replaces it.
    struct ScreenRect {
        float x0, y0, x1, y1;  // any corner order
    };
    using ScreenProject = std::function<bool(const Vec3&, float&, float&)>;
    void selectInRect(const ScreenProject& project, ScreenRect r, bool crossing, bool additive);

    bool hasSelection() const;
    // The selection's own axes, worked out from its geometry: the edge direction with the most total length,
    // the most-used direction square to it, and their cross product (a 2x4 gives its length, width and
    // thickness). The three are put in X, Y, Z order by which world axis each lies closest to, and point the
    // same way as that world axis. False if no such frame exists (nothing selected, no two square directions)
    // or it is the world frame itself.
    bool selectionAxes(Vec3 axes[3]) const;
    int selectedEdgeCount() const;
    int selectedFaceCount() const;

    // Moves every selected edge, face and guide point (and snap centers) by `d`. Rotate and scale
    // (rotateSelected, transformSelected) move selected guide points too.
    void translateSelected(const Vec3& d);

    // Copy: makes a duplicate of the selection moved by `d` (colors, snap centers and group
    // structure included; copied groups get new ids), leaves the originals where they are, and
    // selects the copy instead. Callers record() history first.
    void duplicateSelected(const Vec3& d);

    // Rotates the selection about the line through `pivot` along `axis` (any
    // non-zero vector). Positive degrees are counter-clockwise seen from the tip
    // of the axis. Faces keep their winding, so normals rotate with them.
    void rotateSelected(const Vec3& pivot, const Vec3& axis, float degrees);

    // Applies `map` to every point of the selection (edge ends, face corners, snap centers).
    // `flipWinding` must be true when the map mirrors space (e.g. a negative scale), so that
    // faces keep pointing the same way.
    void transformSelected(const std::function<Vec3(const Vec3&)>& map, bool flipWinding);

    // Flip Along (SketchUp: right-click > Flip Along): mirrors the selection across the plane through the middle of
    // its bounds, square to axis 0 (red, x), 1 (green, y) or 2 (blue, z). It stays in the same box; faces keep
    // pointing out; selected dimensions and guide points come along. Locked groups stay. False if nothing moved.
    bool flipSelected(int axis);

    // ---- Guides (see Guide). They are part of the document, so undo and save include them.
    const std::vector<Guide>& guides() const { return m_guides; }
    void addGuide(const Vec3& a, const Vec3& b, bool infinite = true);
    void eraseGuide(int index);
    void clearGuides() {
        m_guides.clear();
        m_guidePoints.clear();
    }
    // Guide points: marks to snap to (made by the former Tape Measure tool; still read from files). Like guide lines they are not model geometry.
    const std::vector<GuidePoint>& guidePoints() const { return m_guidePoints; }
    void addGuidePoint(const Vec3& p);
    void eraseGuidePoint(int index);
    // Selects one guide point (with `additive` it toggles). Guide points are deleted with the
    // rest of the selection (eraseSelected) but are not moved, rotated or scaled.
    void selectGuidePoint(int index, bool additive);
    int selectedGuidePointCount() const;
    // Guide lines can be selected too (click, or a selection box that touches them) and deleted with Delete.
    void selectGuide(int index, bool additive);
    int selectedGuideCount() const;

    // ---- Dimensions (see Dimension).
    const std::vector<Dimension>& dimensions() const { return m_dimensions; }
    // Adds a dimension from a to b with its line moved out by `offset` (the part of it along a-b is dropped).
    // Returns its index, or -1 when a and b are the same point.
    // `axis` 0..2 measures only that axis' part of a-b (see Dimension); -1 the straight distance. -1 is returned when
    // there is nothing to measure.
    int addDimension(const Vec3& a, const Vec3& b, const Vec3& offset, int axis = -1);
    void selectDimension(int index, bool additive);  // with `additive` it toggles
    int selectedDimensionCount() const;

    // ---- Groups. An element carries the id of the innermost group it belongs to. Groups can
    // be nested: m_groupParent maps a group id to the group that contains it (absent = top
    // level). Clicking anything selects its whole TOP-LEVEL group, and Ungroup dissolves only
    // that top level, so the groups that were grouped together become separate objects again.
    // PROTOTYPE LIMITATION: geometry is not isolated from other geometry.
    bool groupSelected();     // false if nothing is selected
    // Dissolves the outermost group level of the selection. Returns how many elements and
    // sub-groups were released (0 = nothing selected was grouped).
    int ungroupSelected();
    void eraseGroup(int id);  // removes every edge and face of the top-level group containing id
    // Removes exactly group `id` and the groups nested in it, wherever it sits (unlike eraseGroup, never the
    // object around it). Used by tools that rebuild a group they made (a pipe run growing click by click).
    void eraseGroupTree(int id);
    int rootGroup(int id) const;  // top-level group containing `id` (id itself if top level, -1 if id < 0)

    // Group bookkeeping, exposed for the file formats (so nested groups survive save / load).
    int nextGroupId() const { return m_nextGroup; }
    const std::unordered_map<int, int>& groupParents() const { return m_groupParent; }
    void restoreGroups(int nextId, std::unordered_map<int, int> parents) {
        m_nextGroup = nextId;
        m_groupParent = std::move(parents);
    }

    // ---- Layers (see Layer). A group carries a layer (default Layer 0); an element is shown only while every group
    // it sits in, from its own up to the top level, is on a visible layer. Layer edits are part of the document, so
    // they are saved and undone like any other change.
    const std::vector<Layer>& layers() const { return m_layers; }
    const Layer* layer(int id) const;
    // Adds a layer. An empty or taken name gets a free "Layer N" / "Name (2)". Returns the new id.
    int addLayer(const std::string& name = std::string());
    // False for Layer 0, an unknown id, an empty name or a name another layer has.
    bool renameLayer(int id, const std::string& name);
    // Groups on the layer go back to Layer 0. False for Layer 0 or an unknown id.
    bool deleteLayer(int id);
    // Shows / hides a layer. Hiding drops the selection if any of it disappears. Layer 0 is always visible.
    // False if nothing changed.
    bool setLayerVisible(int id, bool visible);
    int groupLayer(int group) const;  // the group's own layer (0 if never set or group < 0)
    // Puts one group on layer `id` (0 = Layer 0). False for an unknown layer or group < 0.
    bool setGroupLayer(int group, int id);
    // Puts every selected top-level group on layer `id`. Loose geometry is left on Layer 0. Returns how many
    // groups changed (0 if the id is unknown or no group is selected).
    int setSelectionLayer(int id);
    // What the selection is, for Entity Info.
    struct SelectionInfo {
        int groups = 0;     // selected top-level groups
        int looseEdges = 0, looseFaces = 0;
        int edges = 0, faces = 0;
        int layer = -1;     // the layer all selected groups share; -1 none selected, -2 mixed
    };
    SelectionInfo selectionInfo() const;
    // How many groups (top-level and nested) are on the layer.
    int layerUseCount(int id) const;
    // Recomputes every element's offLayer flag. The layer functions above call it; call it after changing group
    // structure (they do: group, ungroup, copy, insert, load).
    void refreshFlags();  // also the faded (edit context) and locked flags
    // File formats.
    int nextLayerId() const { return m_nextLayer; }
    const std::unordered_map<int, int>& groupLayers() const { return m_groupLayer; }
    // Layer 0 is not in `layers` (entries with id 0 are ignored).
    void restoreLayers(int nextId, std::vector<Layer> layers, std::unordered_map<int, int> groupLayer);

    // ---- Editing inside a group (SketchUp: Edit Group). The context is the group being edited (-1 = the model
    // itself). Everything outside it is `faded`: drawn pale, not picked, selected or snapped to. Inside, a click
    // selects one "unit": a loose element of the context, or a whole group directly inside it. New geometry goes into
    // the context (addEdge / addFace with group -1), Group / Ungroup work one level below it.
    int context() const { return m_context; }
    void setContext(int group);  // clears the selection; -1 leaves every group
    // The unit `group` belongs to in the current context: -1 if it is the context itself (a loose element there),
    // the group directly inside the context that contains it, or -2 if it lies outside the context.
    int unitOf(int group) const;
    int groupParent(int group) const;  // -1 at the top level
    bool groupExists(int group) const;  // has at least one element (directly or in a nested group)
    // Every group that has elements (with all their parents), in id order.
    std::vector<int> existingGroups() const;
    // Bounds of everything in the group (nested groups included).
    bool groupBounds(int group, Vec3& lo, Vec3& hi) const;
    // The group's box along its own axes (see selectionAxes), so a 2x4 lying at an angle gets a tight box
    // that turns with it. The world axes are kept unless the turned box is clearly tighter. lo / hi are in
    // those axes' coordinates: corner = axes[0]*x + axes[1]*y + axes[2]*z. Call only for a group with content
    // (groupBounds true).
    void groupBox(int group, Vec3 axes[3], Vec3& lo, Vec3& hi) const;
    // The same box for the selected edges and faces (the Move tool's rotation grips sit on it). False if none.
    bool selectionBox(Vec3 axes[3], Vec3& lo, Vec3& hi) const;
    // The selected units that are groups (group ids), in id order.
    std::vector<int> selectedGroups() const;
    // Selects the group as one object (everything in it). The caller makes sure it is a unit of the context.
    void selectGroup(int group, bool additive);

    // Locked groups (SketchUp: Lock): selectable, but not moved, rotated, scaled, deleted, painted, exploded or
    // edited. Only the Select and Tape Measure tools can pick them (setLockedPickable).
    bool isLocked(int group) const;  // the group or one of its parents is locked
    bool groupLockedFlag(int group) const { return m_locked.count(group) > 0; }
    int setSelectionLocked(bool lock);  // returns how many selected groups changed
    bool selectionHasLocked() const;
    void setLockedPickable(bool on) { m_lockedPickable = on; }
    bool canPick(const Edge& e) const { return e.pickable() && (m_lockedPickable || !e.locked); }
    bool canPick(const Face& f) const { return f.pickable() && (m_lockedPickable || !f.locked); }
    // Snapping (end points, points on lines, what hides a point) also sees what lies outside the group being edited,
    // as in SketchUp: a part inside a group can be drawn, moved or pulled to the lines of the model around it. Only
    // picking for selection and editing keeps to the open group.
    bool canSnap(const Edge& e) const { return !e.hidden && !e.offLayer && (m_lockedPickable || !e.locked || e.faded); }
    bool canSnap(const Face& f) const { return !f.hidden && !f.offLayer && (m_lockedPickable || !f.locked || f.faded); }

    // See-through groups (right-click > See Through): drawn half transparent, so what is behind or inside them shows.
    // Only the look changes: they are picked, snapped to and edited as usual. Nested groups inherit it.
    bool isSeeThrough(int group) const;  // the group or one of its parents is see-through
    bool groupSeeThroughFlag(int group) const { return m_seeThrough.count(group) > 0; }
    int setSelectionSeeThrough(bool on);  // returns how many selected groups changed
    bool selectionAllSeeThrough() const;  // at least one group selected, and every selected group is see-through
    const std::unordered_set<int>& seeThroughGroups() const { return m_seeThrough; }
    void restoreSeeThrough(std::unordered_set<int> groups);

    // Group names (Entity Info, Outliner). Empty = no name.
    std::string groupName(int group) const;
    bool setGroupName(int group, const std::string& name);  // false if nothing changed
    const std::unordered_map<int, std::string>& groupNames() const { return m_groupName; }
    const std::unordered_set<int>& lockedGroups() const { return m_locked; }
    void restoreGroupExtras(std::unordered_map<int, std::string> names, std::unordered_set<int> locked);

    // Paste: copies every element of `clip` (made by copySelection) into the current context, moved by `offset`.
    // The clip's groups get new ids and hang under the context, its loose elements go into the context; names,
    // locks and layers (by name) come along. The pasted elements end up selected. Returns how many were added.
    int pasteDocument(const Document& clip, const Vec3& offset);

    void clear();

    // Library parts: copies every edge and face of `part` into this document as ONE new top-level group (the
    // part's own groups become its sub-groups), turned by `quarterTurns` x 90 degrees about the z axis through the
    // part's origin and then moved by `offset`. Edges that coincide with edges of other objects are kept (two
    // cabinets side by side each keep their own outline). Returns the new group's id (-1 if the part is empty).
    int insertDocument(const Document& part, const Vec3& offset, int quarterTurns);
    // The selected edges and faces (with their colors and groups) as a document of their own, moved by `shift`.
    // Used to save a selection as a library part.
    Document copySelection(const Vec3& shift) const;
    // Bounds of the selected edges and faces. False if nothing is selected.
    bool selectionBounds(Vec3& lo, Vec3& hi) const;

    // ---- Imported pictures (File > Import Image). Adds `img` as a flat rectangle `width` wide (its height follows
    // the picture's proportions) lying on the ground with its bottom-left corner at `origin`, inside a new top-level
    // group named after the picture, which ends up selected (alone). Returns the group's id (-1 if img is null or
    // width is not positive). Callers record() history first.
    int addImage(std::shared_ptr<const RefImage> img, const Vec3& origin, float width);

    // Resizes the whole model about `pivot` by `factor` (> 0): every edge, face, picture, guide, guide point and
    // dimension, locked and hidden ones too (SketchUp: Tape Measure > "Resize the model?"). Callers record() first.
    void scaleModel(const Vec3& pivot, float factor);

    // Axis-aligned bounds. Returns false for an empty document. `shownOnly` leaves out hidden objects and hidden
    // layers (false if nothing is shown).
    bool bounds(Vec3& lo, Vec3& hi, bool shownOnly = false) const;

private:
    void rebuildEdgeIndex();
    void setGroupSelected(int id, bool selected);
    void setFaceBoundarySelected(const Face& f, bool selected);
    std::vector<int> connectedFaces(int start) const;

    std::vector<Edge> m_edges;
    std::vector<Face> m_faces;
    std::vector<Guide> m_guides;
    std::vector<GuidePoint> m_guidePoints;
    std::vector<Dimension> m_dimensions;
    // True after a box selection or Select All: the selected edges were chosen on purpose, so Delete
    // removes them too (a plain face click keeps the face outline instead).
    bool m_edgesChosen = false;
    std::unordered_set<detail::EdgeKey, detail::EdgeKeyHash> m_edgeKeys;
    int m_nextGroup = 0;
    std::unordered_map<int, int> m_groupParent;  // child group -> parent group
    std::vector<Layer> m_layers{Layer{0, "Layer 0", true}};  // [0] is always Layer 0
    int m_nextLayer = 1;
    std::unordered_map<int, int> m_groupLayer;  // group -> layer id (absent = Layer 0)
    int m_context = -1;
    std::unordered_set<int> m_locked;
    std::unordered_set<int> m_seeThrough;
    std::unordered_map<int, std::string> m_groupName;
    bool m_lockedPickable = true;
    bool inContextChain(int group) const;  // the context itself or one of its parents
    // Moves dimensions with a change of the selection, BEFORE the geometry moves: a selected dimension moves whole,
    // and an end point of any other dimension moves when it sits on a point of the selection that moves.
    void moveDimensions(const std::function<Vec3(const Vec3&)>& map);
    void forgetGroups(const std::function<bool(int)>& gone);  // drops erased groups' names, layers, flags, parents
    void copyLayersFrom(const Document& src, const std::unordered_map<int, int>& groupIds);
};
