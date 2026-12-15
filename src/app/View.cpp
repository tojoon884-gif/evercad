#include "app/View.h"

#include "core/Picking.h"
#include "core/Units.h"
#include "render/GL.h"
#include "render/Offscreen.h"
#include "render/Renderer.h"
#include "tools/Inference.h"
#include "tools/PlaceTool.h"
#include "tools/StairTool.h"

#include "imgui.h"

#include <cmath>
#include <cstdio>

View::View()
    : m_ctx{m_doc, m_history, [this](const Str& s) { sendToolStatus(s); }, Color::rgb(231, 76, 60), nullptr} {
    m_ctx.confirm = [this](const Str& question) {
        bool yes = true;
        if (!m_answers.empty()) {
            yes = m_answers.front();
            m_answers.pop_front();
        } else if (onConfirm) {
            yes = onConfirm(question);
        }
        m_log.add(yes ? "answer 1" : "answer 0");
        return yes;
    };
    m_ctx.valueBox = [this](const Str& label) {
        m_valueActive = !label.empty();
        m_valueLabel = label;
        m_valueHasText = false;
        m_valueText.clear();
        if (onValueBoxChanged) onValueBoxChanged();
    };
    registerBuiltinTools(m_registry);
}

View::~View() = default;

bool View::loadGL(void* (*getProc)(const char*), const char** missing) { return gl::load(getProc, missing); }

void View::releaseGL() {
    if (m_msaa) m_msaa->destroy();
    m_renderer.reset();
}

bool View::initGL() {
    m_renderer = std::make_unique<Renderer>();
    if (!m_renderer->initialize()) {
        m_renderError = m_renderer->lastError();
        m_renderer.reset();
        return false;
    }
    return true;
}

void View::setSize(int width, int height, float pixelRatio) {
    m_w = std::max(1, width);
    m_h = std::max(1, height);
    m_ratio = pixelRatio;
    if (m_w != m_loggedW || m_h != m_loggedH || m_ratio != m_loggedRatio) {
        m_loggedW = m_w;
        m_loggedH = m_h;
        m_loggedRatio = m_ratio;
        char buf[96];
        std::snprintf(buf, sizeof buf, "size %d %d %g", m_w, m_h, double(m_ratio));
        m_log.addReplacing("size ", buf);
    }
}

void View::logViewState() {
    char buf[256];
    std::snprintf(buf, sizeof buf, "size %d %d %g", m_w, m_h, double(m_ratio));
    m_log.add(buf);
    const Quat q = m_camera.rotation();
    const Vec3 t = m_camera.target();
    std::snprintf(buf, sizeof buf, "camera %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d", double(q.w), double(q.x), double(q.y),
                  double(q.z), double(t.x()), double(t.y()), double(t.z()), double(m_camera.distance()), m_camera.ortho() ? 1 : 0);
    m_log.add(buf);
}

void View::setCameraState(const Quat& rotation, const Vec3& target, float distance, bool ortho) {
    m_camera.setState(rotation, target, distance, ortho);
}

void View::setPaintColor(const Color& c) {
    if (c != m_ctx.paintColor || !m_ctx.paintColor.set) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "color %d %d %d", c.r, c.g, c.b);
        m_log.addReplacing("color ", buf);
    }
    m_ctx.paintColor = c;
}

void View::orbit(IPoint p, int dx, int dy) {
    m_lastMouse = p;
    m_log.add("orbit " + std::to_string(p.x()) + " " + std::to_string(p.y()) + " " + std::to_string(dx) + " " + std::to_string(dy));
    m_camera.orbit(float(dx), float(dy));
}

void View::pan(IPoint p, int dx, int dy) {
    m_lastMouse = p;
    m_log.add("pan " + std::to_string(p.x()) + " " + std::to_string(p.y()) + " " + std::to_string(dx) + " " + std::to_string(dy));
    m_camera.pan(float(dx), float(dy));
}

void View::setParallelProjection(bool on) {
    m_log.add(on ? "ortho 1" : "ortho 0");
    m_camera.setOrtho(on);
}

// ---------------------------------------------------------------- status

// Status bar text:
//   tool just chosen:   its instructions
//   tool message:       "Line     Length: 2.00 m"   (+ ",   mouse: Midpoint" when the cursor is on a snap point)
//   hint + snap point:  "Line   mouse: Midpoint"
// Tools report snap names themselves; those are dropped here, because the view looks up what the cursor is on
// by itself (see mouseMove), the same way for every tool.
void View::sendToolStatus(const Str& s) {
    static const char* snaps[] = {"Endpoint", "Midpoint", "Center", "On edge", "On face", "On guide", "Guide point"};
    for (const char* n : snaps)
        if (s == n) return;
    if (s.isEmpty()) {  // nothing to say: back to the tool's own hint (and the snap under the mouse)
        m_msgKind = MsgKind::Hint;
        refreshStatus();
        return;
    }
    m_msgKind = MsgKind::Tool;
    m_msg = s;
    refreshStatus();
}

void View::say(const Str& plain) {
    m_msgKind = MsgKind::Plain;
    m_msg = plain;
    refreshStatus();
}

void View::refreshStatus() {
    Str text;
    const Str snap = m_snapName.empty() ? Str() : Str("mouse: %1").arg(m_snapName);
    switch (m_msgKind) {
    case MsgKind::Hint:
        text = (m_tool && !snap.empty()) ? Str("%1   %2").arg(m_toolName, snap) : (m_tool ? m_tool->hint() : Str());
        break;
    case MsgKind::Tool:
        text = Str("%1     %2").arg(m_toolName, m_msg);
        if (!snap.empty()) text += Str(",   %1").arg(snap);
        break;
    case MsgKind::Plain:
        text = m_msg;
        break;
    }
    if (text == m_lastStatus) return;
    m_lastStatus = text;
    if (onStatus) onStatus(text);
}

// -------------------------------------------------------------- commands

void View::setTool(const std::string& id) {
    const ToolInfo* info = m_registry.find(id);
    if (!info) return;
    m_log.add("tool " + id);
    cancelTool();
    m_ctx.valueBox("");  // a box the old tool left open is not the new tool's
    m_tool = info->create(m_ctx);
    m_toolName = info->name;
    m_toolId = id;
    m_msgKind = MsgKind::Hint;
    m_snapName.clear();
    applyContextRules();
    refreshStatus();
    if (id == "paint") paintSelection();
    if ((id == "move" || id == "rotate" || id == "scale") && m_doc.selectionHasLocked())
        say("The selection has a locked group: it stays where it is (right-click > Unlock to change it).");
}

void View::applyContextRules() {
    if (m_doc.context() >= 0 && !m_doc.groupExists(m_doc.context())) m_doc.setContext(-1);
    m_doc.setLockedPickable(m_toolId == "select" || m_toolId == "tape");  // other tools cannot touch locked groups
}

// Choosing Paint with something selected paints the selection at once (faces; lines when only lines are selected),
// then clears the selection so the new color shows. One undo step.
void View::paintSelection() {
    if (!m_doc.hasSelection()) return;
    Document before = m_doc;
    const int faces = m_doc.selectedFaceCount();
    const int n = m_doc.paintSelected(m_ctx.paintColor);
    if (n == 0) {
        say("The selection already has this color");
        return;
    }
    m_history.record(before);
    m_doc.clearSelection();
    say(Str(faces > 0 ? "Painted %1 selected faces" : "Painted %1 selected lines").arg(n));
}

void View::startPlacing(Document part, const std::string& name, const std::string& source) {
    m_log.add("place " + source);
    cancelTool();
    m_tool = std::make_unique<PlaceTool>(m_ctx, std::move(part), name, [this] { m_placed = true; });
    m_toolName = "Place";
    m_toolId = "place";
    m_msgKind = MsgKind::Hint;
    m_snapName.clear();
    applyContextRules();
    refreshStatus();
}

bool View::placeStair(const StairDesign& d) {
    char line[256];
    std::snprintf(line, sizeof line, "stairplace %d %d %.6g %.6g %.6g %.6g %d %.6g", int(d.shape), d.turnLeft ? 1 : 0,
                  double(d.rise), double(d.width), double(d.maxRiser), double(d.tread), d.firstFlightRisers, double(d.gap));
    m_log.add(line);
    const StairDesignInfo info = designStair(d);
    Document part;
    if (!info.ok() || !buildStair(part, info.spec, stairColor())) {
        say(Str("Stair Design: %1").arg(info.ok() ? std::string("the stair cannot be built.") : info.error));
        return false;
    }
    cancelTool();
    auto tool = std::make_unique<PlaceTool>(m_ctx, std::move(part), stairName(info.plan), [this] { m_placed = true; });
    tool->setLayerName("Stairs");
    m_tool = std::move(tool);
    m_toolName = "Place Stair";
    m_toolId = "place";
    m_msgKind = MsgKind::Hint;
    m_snapName.clear();
    applyContextRules();
    refreshStatus();
    say("Click where the bottom of the first riser goes (its left corner, walking up). Left / Right turn the stair.");
    return true;
}

void View::cancelTool() {
    m_boxPending = m_boxDragging = false;
    m_navDrag = false;
    if (m_tool) m_tool->cancel();
}

void View::replaceDocument(Document doc) {
    cancelTool();
    m_doc = std::move(doc);
    m_history.clear();
    applyContextRules();
}

void View::groupSelection() {
    m_log.add("cmd group");
    if (!m_doc.hasSelection()) {
        say("Group: select something first (Select tool, Shift+click to add more).");
        return;
    }
    cancelTool();
    m_history.record(m_doc);
    m_doc.groupSelected();
    say(Str("Grouped %1 edges and %2 faces into one object").arg(m_doc.selectedEdgeCount()).arg(m_doc.selectedFaceCount()));
}

void View::ungroupSelection() {
    m_log.add("cmd ungroup");
    if (!m_doc.hasSelection()) return;
    cancelTool();
    const Document before = m_doc;  // only becomes an undo step if something was actually ungrouped
    const int released = m_doc.ungroupSelected();
    if (released > 0) m_history.record(before);
    say(released > 0 ? "Ungrouped one level. Groups that were inside stay grouped; Ungroup again to open them."
                     : "Nothing selected is grouped");
}

bool View::importImage(std::shared_ptr<const RefImage> img, const std::string& source) {
    if (!img) return false;
    m_log.add("image " + source);
    cancelTool();
    if (m_doc.context() >= 0) leaveGroup();  // a plan goes into the model itself, not into an open group
    m_doc.setContext(-1);
    const float width = img->width > 0 ? std::clamp(float(img->width) * 0.01f, 5.f, 60.f) : 10.f;
    m_history.record(m_doc);
    if (m_doc.addImage(img, Vec3(0, 0, 0), width) < 0) return false;
    Vec3 lo, hi;
    if (m_doc.selectionBounds(lo, hi)) m_camera.frame(lo, hi);
    setTool("tape");
    say("Image imported and selected. To scale it: Tape Measure, click both ends of a length you know on the picture "
        "(a wall, a dimension line), type its real length (e.g. 12' 6\" or 3.8m) and press Enter.");
    return true;
}

void View::deleteAllGuides() {
    m_log.add("cmd deleteguides");
    if (m_doc.guides().empty()) {
        say("There are no guides");
        return;
    }
    cancelTool();
    m_history.record(m_doc);
    m_doc.clearGuides();
    say("All guides deleted");
}

void View::deleteSelection() {
    m_log.add("cmd delete");
    if (!m_doc.hasSelection()) {
        say("Delete: nothing is selected");
        return;
    }
    cancelTool();
    m_history.record(m_doc);
    const int n = m_doc.eraseSelected();
    say(Str("Deleted %1 objects").arg(n));
}

void View::hideSelection() {
    m_log.add("cmd hide");
    if (!m_doc.hasSelection()) {
        say("Hide: nothing is selected");
        return;
    }
    cancelTool();
    m_history.record(m_doc);
    const int n = m_doc.hideSelected();
    say(Str("Hid %1 objects (Edit > Unhide All brings them back)").arg(n));
}

void View::showAllHidden() {
    m_log.add("cmd unhide");
    if (m_doc.hiddenCount() == 0) {
        say("Nothing is hidden");
        return;
    }
    cancelTool();
    m_history.record(m_doc);
    const int n = m_doc.showAll();
    say(Str("Unhid %1 objects").arg(n));
}

int View::addLayer(const std::string& name) {
    m_log.add("layer add " + name);
    m_history.record(m_doc);
    const int id = m_doc.addLayer(name);
    say(Str("Added layer \"%1\". Select a group and choose the layer in Entity Info to put it there.").arg(m_doc.layer(id)->name));
    return id;
}

bool View::renameLayer(int id, const std::string& name) {
    m_log.add("layer rename " + std::to_string(id) + " " + name);
    Document before = m_doc;
    if (!m_doc.renameLayer(id, name)) {
        say(id == 0 ? "Layer 0 cannot be renamed" : "That name is empty or another layer has it");
        return false;
    }
    m_history.record(before);
    return true;
}

bool View::deleteLayer(int id) {
    m_log.add("layer delete " + std::to_string(id));
    const Layer* l = m_doc.layer(id);
    if (!l || id == 0) {
        say("Layer 0 cannot be deleted");
        return false;
    }
    cancelTool();
    const std::string name = l->name;
    const int used = m_doc.layerUseCount(id);
    m_history.record(m_doc);
    m_doc.deleteLayer(id);
    say(used > 0 ? Str("Deleted layer \"%1\"; its %2 groups moved to Layer 0").arg(name).arg(used)
                 : Str("Deleted layer \"%1\"").arg(name));
    return true;
}

bool View::setLayerVisible(int id, bool visible) {
    m_log.add("layer show " + std::to_string(id) + (visible ? " 1" : " 0"));
    Document before = m_doc;
    if (!m_doc.setLayerVisible(id, visible)) return false;
    cancelTool();  // a gesture may hold on to geometry that just disappeared
    m_history.record(before);
    return true;
}

void View::setSelectionLayer(int id) {
    m_log.add("layer assign " + std::to_string(id));
    const Layer* l = m_doc.layer(id);
    if (!l) return;
    const Document::SelectionInfo info = m_doc.selectionInfo();
    if (info.groups == 0) {
        say(info.edges + info.faces > 0 ? "Loose lines and faces stay on Layer 0: make them a group first (Edit > Group), then choose its layer."
                                        : "Select a group first, then choose its layer.");
        return;
    }
    cancelTool();
    Document before = m_doc;
    const std::string name = l->name;
    const bool hidden = !l->visible;
    const int n = m_doc.setSelectionLayer(id);
    if (n == 0) return;
    m_history.record(before);
    if (hidden) m_doc.clearSelection();  // it just disappeared
    Str msg = Str("Put %1 groups on layer \"%2\"").arg(n).arg(name);
    if (info.looseEdges + info.looseFaces > 0) msg = msg + Str(" (loose lines and faces in the selection stay on Layer 0)");
    if (hidden) msg = msg + Str(". That layer is hidden, so they are not shown.");
    say(msg);
}

bool View::centerAt(IPoint p, Vec3& center) const {
    const PointerEvent ev = makeEvent(p, Modifiers());
    const EdgeHit hit = pickEdge(m_doc, ev.ray, ev.pixelScale);
    if (!hit.valid()) return false;
    const Edge& e = m_doc.edges()[size_t(hit.index)];
    if (e.center.set) {  // a segment of an arc
        center = e.center.p;
        return true;
    }
    // A circle's outline: a face with a center and more than four corners (rectangles have four) that has both
    // ends of the edge as corners.
    auto has = [](const Face& f, const Vec3& q) {
        for (const Vec3& v : f.verts)
            if (nearlyEqual(v, q)) return true;
        return false;
    };
    for (const Face& f : m_doc.faces())
        if (!f.invisible() && f.center.set && f.verts.size() > 4 && has(f, e.a) && has(f, e.b)) {
            center = f.center.p;
            return true;
        }
    return false;
}

bool View::findCenter(IPoint p) {
    m_log.add("findcenter " + std::to_string(p.x()) + " " + std::to_string(p.y()));
    Vec3 c;
    if (!centerAt(p, c)) {
        say("Find Center: right-click the edge of a circle or an arc");
        return false;
    }
    cancelTool();
    m_history.record(m_doc);
    m_doc.addGuidePoint(c);
    say("Guide point placed at the center");
    return true;
}

void View::selectAll() {
    m_log.add("cmd selectall");
    cancelTool();
    m_doc.selectAll();
    say(Str("Selected: %1 edges, %2 faces").arg(m_doc.selectedEdgeCount()).arg(m_doc.selectedFaceCount()));
}

void View::selectNone() {
    m_log.add("cmd selectnone");
    cancelTool();
    m_doc.clearSelection();
}

void View::undo() {
    m_log.add("cmd undo");
    cancelTool();
    const int ctx = m_doc.context();  // stay in the group being edited (if it still exists)
    m_history.undo(m_doc);
    if (m_doc.context() != ctx) m_doc.setContext(ctx);
    applyContextRules();
}

void View::redo() {
    m_log.add("cmd redo");
    cancelTool();
    const int ctx = m_doc.context();
    m_history.redo(m_doc);
    if (m_doc.context() != ctx) m_doc.setContext(ctx);
    applyContextRules();
}

void View::unitsChanged() {
    if (m_doc.isEmpty()) {
        const float h = 20.f * gridLineSpacing();  // the grid is 40 cells across
        m_camera.frame(Vec3(-h, -h, 0.f), Vec3(h, h, 0.f));
    }
}

void View::setStandardView(Camera::StdView v) {
    m_log.add("view " + std::to_string(int(v)));
    cancelTool();  // a half-finished gesture would continue on a different view plane
    m_camera.setStandardView(v);
}

void View::zoomExtents() {
    m_log.add("cmd zoomextents");
    Vec3 lo, hi;
    // Frames what is shown (hidden layers and hidden objects left out); everything if nothing is shown.
    if (m_doc.bounds(lo, hi, true) || m_doc.bounds(lo, hi)) m_camera.frame(lo, hi);
}

// ----------------------------------------------------------------- input

PointerEvent View::makeEvent(IPoint p, Modifiers m) const {
    PointerEvent ev;
    ev.pos = p;
    ev.modifiers = m;
    ev.ray = m_camera.ray(float(p.x()), float(p.y()), m_w, m_h);
    ev.pixelScale = m_camera.pixelScale(m_h);
    ev.leftDown = m_leftDown;
    return ev;
}

static std::string ptLine(const char* cmd, IPoint p, Modifiers m) {
    return std::string(cmd) + " " + std::to_string(p.x()) + " " + std::to_string(p.y()) + " " + std::to_string(m.bits);
}

void View::mouseDown(IPoint p, Modifiers m) {
    m_log.add(ptLine("down", p, m));
    m_lastMouse = p;
    m_leftDown = true;
    if (isCameraTool()) {
        m_navDrag = true;
        m_navLast = p;
        return;
    }
    if (!m_tool) return;
    if (m_tool->wantsBoxSelect()) {
        m_boxPending = true;
        m_boxDragging = false;
        m_boxStart = m_boxEnd = p;
        return;  // decided on release: box or click
    }
    m_tool->mousePress(makeEvent(p, m));
    if (m_placed) {
        m_placed = false;
        const Str msg = m_msg;
        setTool("select");
        say(msg);  // keep "Placed ..." visible
    }
}

void View::mouseUp(IPoint p, Modifiers m) {
    m_log.add(ptLine("up", p, m));
    m_leftDown = false;
    if (m_navDrag) {
        m_navDrag = false;
        return;
    }
    if (!m_boxPending) {
        if (m_tool) m_tool->mouseRelease(makeEvent(p, m));
        return;
    }
    const bool wasDrag = m_boxDragging;
    m_boxPending = m_boxDragging = false;

    if (!wasDrag) {  // a click: let the tool handle it as before
        // Editing a group: a Select click outside the group's box closes the group.
        if (m_toolId == "select" && m_doc.context() >= 0) {
            Vec3 lo, hi;
            if (m_doc.groupBounds(m_doc.context(), lo, hi)) {
                const float pad = std::max(0.01f, (hi - lo).length() * 0.02f);
                lo -= Vec3(pad, pad, pad);
                hi += Vec3(pad, pad, pad);
                const Ray r = makeEvent(p, m).ray;
                float t0 = 0.f, t1 = 1e30f;
                bool hit = true;
                for (int k = 0; k < 3 && hit; ++k) {
                    if (std::fabs(r.d[k]) < 1e-9f) {
                        hit = r.o[k] >= lo[k] && r.o[k] <= hi[k];
                        continue;
                    }
                    float a = (lo[k] - r.o[k]) / r.d[k], b = (hi[k] - r.o[k]) / r.d[k];
                    if (a > b) std::swap(a, b);
                    t0 = std::max(t0, a);
                    t1 = std::min(t1, b);
                    hit = t0 <= t1;
                }
                if (!hit) {
                    leaveGroup();
                    return;
                }
            }
        }
        if (m_tool) m_tool->mousePress(makeEvent(p, m));
        return;
    }

    // Right-to-left = "crossing" (touched counts), left-to-right = "window" (completely inside).
    const bool crossing = m_boxEnd.x() < m_boxStart.x();
    const int w = m_w, h = m_h;
    const Document::ScreenProject project = [this, w, h](const Vec3& q, float& x, float& y) {
        return m_camera.project(q, w, h, x, y);
    };
    m_doc.selectInRect(project, {float(m_boxStart.x()), float(m_boxStart.y()), float(m_boxEnd.x()), float(m_boxEnd.y())},
                       crossing, m.testFlag(Mod::Shift));
    say(Str("%1 selection: %2 edges, %3 faces")
            .arg(crossing ? "Crossing (touched)" : "Window (inside)")
            .arg(m_doc.selectedEdgeCount())
            .arg(m_doc.selectedFaceCount()));
}

void View::mouseDoubleClick(IPoint p, Modifiers m) {
    m_log.add(ptLine("dbl", p, m));
    m_boxPending = m_boxDragging = false;  // the click part of a double-click is not a box
    m_lastMouse = p;
    m_leftDown = true;  // the toolkit sends this instead of the second press; a release follows
    if (isCameraTool()) {
        m_navDrag = true;
        m_navLast = p;
        return;
    }
    if (m_toolId == "select") {  // double-click on a group: edit it
        const int g = groupAt(p);
        if (g >= 0) {
            enterGroup(g);
            return;
        }
    }
    if (m_tool) m_tool->mouseDoubleClick(makeEvent(p, m));
    if (m_placed) {
        m_placed = false;
        const Str msg = m_msg;
        setTool("select");
        say(msg);
    }
}

void View::mouseMove(IPoint p, Modifiers m) {
    // Idle hovering only needs the last position before a click; during a gesture every move is kept, because
    // the path of the cursor can change the result (a shape following the surfaces it passes over).
    if (toolBusy() || m_boxPending) m_log.add(ptLine("move", p, m));
    else m_log.addReplacing("move ", ptLine("move", p, m));
    m_lastMouse = p;
    if (m_navDrag) {
        cameraToolDrag(p, m);
        return;
    }
    if (m_boxPending) {
        m_boxEnd = p;
        if (!m_boxDragging && (m_boxEnd - m_boxStart).manhattanLength() >= 5) m_boxDragging = true;
        if (m_boxDragging) return;  // no hover highlight while dragging a box
    }
    if (m_tool) {
        const PointerEvent ev = makeEvent(p, m);
        // What is under the cursor (any tool): an existing point or a guide line.
        Str snap;
        if (auto sp = pickSnapPoint(m_doc, ev.ray, ev.pixelScale, 10.f)) snap = snapName(sp->kind);
        else if (pickPointOnGuide(m_doc, ev.ray, ev.pixelScale)) snap = snapName(SnapKind::OnGuide);
        else if (pickPointOnEdge(m_doc, ev.ray, ev.pixelScale, 8.f)) snap = snapName(SnapKind::OnEdge);
        else if (pickFace(m_doc, ev.ray).index >= 0) snap = snapName(SnapKind::OnFace);
        m_snapName = snap;
        m_tool->mouseMove(ev);
        refreshStatus();
    }
}

void View::cameraToolDrag(IPoint p, Modifiers m) {
    const int dx = p.x() - m_navLast.x(), dy = p.y() - m_navLast.y();
    m_navLast = p;
    if (dx == 0 && dy == 0) return;
    if (m_toolId == "zoom") {
        // Drag up = closer, like SketchUp's Zoom tool; about the view center.
        m_camera.zoomAt(m_w * 0.5f, m_h * 0.5f, m_w, m_h, float(-dy) * 4.f);
    } else if (m_toolId == "pan" || m.testFlag(Mod::Shift)) {
        m_camera.pan(float(dx), float(dy));
    } else {
        m_camera.orbit(float(dx), float(dy));
    }
}

void View::wheel(IPoint p, float delta) {
    m_log.add("wheel " + std::to_string(p.x()) + " " + std::to_string(p.y()) + " " + std::to_string(delta));
    // Zoom about the cursor, not the screen center. A corner (or other snap point) near the cursor is the pivot
    // itself: it stays put on screen and the camera closes in on it without ever passing it, so a corner the user
    // is aiming at stays reachable. Otherwise the model point under the cursor (face or edge, whichever is nearer).
    const Ray ray = m_camera.ray(float(p.x()), float(p.y()), m_w, m_h);
    if (auto sp = pickSnapPoint(m_doc, ray, m_camera.pixelScale(m_h), 20.f)) {  // a wider reach than a click: zooming aims roughly
        m_camera.zoomAbout(sp->p, delta);
        return;
    }
    float pivotT = -1.f;
    const FaceHit fh = pickFace(m_doc, ray);
    if (fh.index >= 0) pivotT = fh.t;
    const EdgeHit eh = pickEdge(m_doc, ray, m_camera.pixelScale(m_h), 8.f);
    if (eh.index >= 0 && (pivotT < 0.f || eh.t < pivotT + 1e-4f)) pivotT = eh.t;
    m_camera.zoomAt(float(p.x()), float(p.y()), m_w, m_h, delta, pivotT);
}

void View::keyPress(int key) {
    m_log.add("key " + std::to_string(key));
    if (key == Key::Escape) cancelTool();
    else if (m_tool) m_tool->keyPress(key);
}

// ------------------------------------------------------------- value box

void View::textChanged() {
    m_valueHasText = !m_valueText.empty();
    if (m_tool) m_tool->valueEdited(Str(m_valueText));
}

bool View::valueChar(unsigned c) {
    if (!m_valueActive || c > 0x7f) return false;
    const char ch = char(c);
    const bool numeric = (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' || ch == ',' || ch == ';' || ch == '/' || ch == '*';
    const bool isLetter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
    const bool suffix = m_valueHasText && (isLetter || ch == '\'' || ch == '"' || ch == ' ');
    if (!numeric && !suffix) return false;
    m_log.add("char " + std::to_string(c));
    m_valueText.push_back(ch);
    textChanged();
    return true;
}

bool View::valueBackspace() {
    if (!m_valueActive) return false;
    m_log.add("backspace");
    if (!m_valueText.empty()) m_valueText.pop_back();
    textChanged();
    return true;
}

bool View::valueEnter() {
    if (!m_valueActive) return false;
    m_log.add("enter");
    const bool used = m_tool && m_tool->valueEntered(Str(m_valueText));
    return used;
}

void View::cancelCurrent() {
    m_log.add("cancel");
    // Esc with nothing going on while a group is open closes the group.
    const bool busy = (m_tool && m_tool->inProgress()) || m_boxPending || m_toolId == "place";
    if (!busy && m_doc.context() >= 0) {
        leaveGroup();
        return;
    }
    cancelTool();
}

void View::mouseTripleClick(IPoint p, Modifiers m) {
    m_log.add(ptLine("tpl", p, m));
    m_boxPending = m_boxDragging = false;
    m_lastMouse = p;
    if (m_tool) m_tool->mouseTripleClick(makeEvent(p, m));
}

// ---------------------------------------------------------------- groups

int View::groupAt(IPoint p) const {
    const PointerEvent ev = makeEvent(p, Modifiers());
    const Pick pk = pickEdgeOrFace(m_doc, ev.ray, ev.pixelScale);
    int g = -1;
    if (pk.kind == Pick::Kind::Edge) g = m_doc.edges()[size_t(pk.index)].group;
    else if (pk.kind == Pick::Kind::Face) g = m_doc.faces()[size_t(pk.index)].group;
    else return -1;
    const int u = m_doc.unitOf(g);
    return u >= 0 ? u : -1;
}

void View::enterGroup(int g) {
    if (m_doc.isLocked(g)) {
        say("This group is locked: right-click > Unlock to edit it.");
        return;
    }
    cancelTool();
    m_doc.setContext(g);
    applyContextRules();
    const std::string name = m_doc.groupName(g);
    say(Str("Editing %1. Esc or a click outside its box closes it.").arg(name.empty() ? std::string("the group") : "\"" + name + "\""));
}

void View::leaveGroup() {
    if (m_doc.context() < 0) return;
    cancelTool();
    m_doc.setContext(m_doc.groupParent(m_doc.context()));
    applyContextRules();
    say(m_doc.context() >= 0 ? "Closed the group (still inside its parent group)" : "Closed the group");
}

bool View::editGroupAt(IPoint p) {
    m_log.add("editgroup " + std::to_string(p.x()) + " " + std::to_string(p.y()));
    const int g = groupAt(p);
    if (g < 0) return false;
    enterGroup(g);
    return m_doc.context() == g;
}

bool View::editGroup(int group) {
    m_log.add("edit " + std::to_string(group));
    if (!m_doc.groupExists(group)) return false;
    enterGroup(group);
    return m_doc.context() == group;
}

void View::closeGroup() {
    m_log.add("cmd closegroup");
    leaveGroup();
}

void View::lockSelection(bool lock) {
    m_log.add(lock ? "cmd lock" : "cmd unlock");
    Document before = m_doc;
    const int n = m_doc.setSelectionLocked(lock);
    if (n == 0) {
        say(lock ? "Lock: select a group first" : "Nothing selected is locked");
        return;
    }
    cancelTool();
    m_history.record(before);
    say(lock ? Str("Locked %1 group(s): they cannot be moved, deleted or edited until unlocked").arg(n)
             : Str("Unlocked %1 group(s)").arg(n));
}

void View::seeThroughSelection(bool on) {
    m_log.add(on ? "cmd seethrough" : "cmd solid");
    Document before = m_doc;
    const int n = m_doc.setSelectionSeeThrough(on);
    if (n == 0) {
        say(on ? "See Through: select a group first" : "Nothing selected is see-through");
        return;
    }
    m_history.record(before);
    say(on ? Str("%1 group(s) see-through: drawn half transparent (right-click > Solid to undo)").arg(n)
           : Str("%1 group(s) solid again").arg(n));
}

void View::flipSelection(int axis) {
    static const char* names[] = {"red", "green", "blue"};
    if (axis < 0 || axis > 2) return;
    m_log.add(std::string("cmd flip") + names[axis]);
    if (!m_doc.hasSelection()) {
        say("Flip: select something first (Select tool), then Flip Along red, green or blue.");
        return;
    }
    cancelTool();
    Document before = m_doc;
    if (!m_doc.flipSelected(axis)) {
        say("Flip: nothing selected can move (locked groups stay put).");
        return;
    }
    m_history.record(before);
    say(Str("Flipped along the %1 axis (Ctrl+Z undoes it).").arg(names[axis]));
}

bool View::setGroupName(int group, const std::string& name) {
    m_log.add("groupname " + std::to_string(group) + " " + name);
    Document before = m_doc;
    if (!m_doc.setGroupName(group, name)) return false;
    m_history.record(before);
    return true;
}

void View::selectGroupInOutliner(int group) {
    m_log.add("outline " + std::to_string(group));
    if (!m_doc.groupExists(group)) return;
    cancelTool();
    if (m_doc.unitOf(group) != group) {  // not directly in the open group: open its parent (unless that is locked)
        int parent = m_doc.groupParent(group);
        if (parent >= 0 && m_doc.isLocked(parent)) {
            group = m_doc.rootGroup(group);
            parent = -1;
        }
        m_doc.setContext(parent);
        applyContextRules();
    }
    m_doc.selectGroup(group, false);
}

void View::copySelection() {
    m_log.add("cmd copy");
    Vec3 lo, hi;
    if (!m_doc.selectionBounds(lo, hi)) {
        say("Copy: select something first");
        return;
    }
    m_clipOrigin = Vec3(lo.x(), lo.y(), 0.f);  // like a library part: origin on the floor below the front-left corner
    m_clip = m_doc.copySelection(Vec3(0, 0, 0) - m_clipOrigin);
    m_hasClip = true;
    say("Copied. Edit > Paste places it with the mouse; Paste in Place puts it at the same spot.");
}

void View::cutSelection() {
    m_log.add("cmd cut");
    Vec3 lo, hi;
    if (!m_doc.selectionBounds(lo, hi)) {
        say("Cut: select something first");
        return;
    }
    if (m_doc.selectionHasLocked()) {
        say("Cut: the selection has a locked group (right-click > Unlock first)");
        return;
    }
    cancelTool();
    m_clipOrigin = Vec3(lo.x(), lo.y(), 0.f);
    m_clip = m_doc.copySelection(Vec3(0, 0, 0) - m_clipOrigin);
    m_hasClip = true;
    m_history.record(m_doc);
    m_doc.eraseSelected(/*everyEdge=*/true);
    say("Cut. Open a group (double-click) and use Edit > Paste in Place to put it inside.");
}

void View::paste() {
    m_log.add("cmd paste");
    if (!m_hasClip) {
        say("Paste: Cut or Copy something first");
        return;
    }
    cancelTool();
    auto tool = std::make_unique<PlaceTool>(m_ctx, m_clip, "copy", [this] { m_placed = true; });
    tool->setPasteMode(true);
    m_tool = std::move(tool);
    m_toolName = "Paste";
    m_toolId = "place";
    m_msgKind = MsgKind::Hint;
    m_snapName.clear();
    applyContextRules();
    refreshStatus();
}

void View::pasteInPlace() {
    m_log.add("cmd pasteinplace");
    if (!m_hasClip) {
        say("Paste in Place: Cut or Copy something first");
        return;
    }
    cancelTool();
    m_history.record(m_doc);
    m_doc.pasteDocument(m_clip, m_clipOrigin);
    say(m_doc.context() >= 0 ? "Pasted in place, inside the open group" : "Pasted in place");
}

void View::addGroupBoxes(Overlay& out) const {
    // The box follows the group's own axes (Document::groupBox), so it hugs a board lying at an angle.
    auto box = [&](int group, const Vec4& color, bool dashed) {
        Vec3 ax[3], lo, hi;
        m_doc.groupBox(group, ax, lo, hi);
        const float pad = std::max(0.002f, (hi - lo).length() * 0.004f);
        lo -= Vec3(pad, pad, pad);
        hi += Vec3(pad, pad, pad);
        auto corner = [&](int i) {
            return ax[0] * ((i & 1) ? hi.x() : lo.x()) + ax[1] * ((i & 2) ? hi.y() : lo.y()) +
                   ax[2] * ((i & 4) ? hi.z() : lo.z());
        };
        static const int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto& e : kEdges) {
            const Vec3 a = corner(e[0]), b = corner(e[1]);
            if (!dashed) {
                out.addLine(a, b, color);
                continue;
            }
            const int n = 24;  // dashes along each side
            for (int k = 0; k < n; k += 2) out.addLine(a + (b - a) * (float(k) / n), a + (b - a) * (float(k + 1) / n), color);
        }
    };
    Vec3 lo, hi;
    if (m_doc.context() >= 0 && m_doc.groupBounds(m_doc.context(), lo, hi))
        box(m_doc.context(), Vec4(0.45f, 0.47f, 0.52f, 1.f), true);
    for (int g : m_doc.selectedGroups())
        if (m_doc.groupBounds(g, lo, hi))
            box(g, m_doc.isLocked(g) ? Vec4(0.90f, 0.10f, 0.10f, 1.f) : Vec4(0.15f, 0.45f, 1.00f, 1.f), false);
}

// ---------------------------------------------------------------- drawing

void View::drawScene(int width, int height, float pixelRatio, const Overlay& overlay) {
    if (!m_renderer) return;
    const float aspect = float(width) / float(std::max(1, height));
    m_renderer->setPixelRatio(pixelRatio);
    const float axisLen = m_camera.ortho() ? m_camera.distance() * 0.4f : m_camera.eye().length() * 0.25f;
    m_renderer->setGrid(m_gridVisible, m_camera.target(), m_camera.distance(), axisLen);
    m_renderer->setAxes(m_axesVisible);
    // The far clipping plane must reach the farthest part of the model, however close we zoom.
    float depthReach = 0.f;
    Vec3 lo, hi;
    if (m_doc.bounds(lo, hi)) {
        const Vec3 eye = m_camera.eye();
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner((i & 1) ? hi.x() : lo.x(), (i & 2) ? hi.y() : lo.y(), (i & 4) ? hi.z() : lo.z());
            depthReach = std::max(depthReach, (corner - eye).length());
        }
        depthReach *= 1.1f;
    }
    m_renderer->render(m_doc, overlay, m_camera.projection(aspect, depthReach) * m_camera.view(), m_surfaceOpacity);
}

void View::render() {
    Overlay overlay;
    addGroupBoxes(overlay);  // blue box around selected groups (red when locked), dashed box around the open one
    if (m_tool) m_tool->paintOverlay(overlay);
    m_lastOverlay = overlay;
    drawScene(m_w, m_h, m_ratio, overlay);
}

void View::renderAntialiased(int x, int y, int w, int h) {
    if (!m_msaa) m_msaa = std::make_unique<MsaaTarget>();
    if (!m_renderer || w < 1 || h < 1 || !m_msaa->ensure(w, h)) {
        glViewport(x, y, std::max(1, w), std::max(1, h));
        render();
        return;
    }
    m_msaa->begin();
    glClearColor(0.93f, 0.95f, 0.98f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    render();
    m_msaa->endAndBlit(x, y);
}

void View::paint(int fbWidth, int fbHeight) {
    // The toolkit draws on the same context afterwards (Qt's QPainter keeps its own vertex array object bound):
    // give back the bindings we change.
    GLint vao = 0, program = 0, buffer = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
    glViewport(0, 0, std::max(1, fbWidth), std::max(1, fbHeight));
    glClearColor(0.93f, 0.95f, 0.98f, 1.f);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    render();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindVertexArray(GLuint(vao));
    glUseProgram(GLuint(program));
    glBindBuffer(GL_ARRAY_BUFFER, GLuint(buffer));
}

std::vector<std::uint8_t> View::renderToImage(int width, int height) {
    Offscreen fbo;
    if (!m_renderer || !fbo.create(width, height)) return {};
    // Same look as on screen: scale line widths with the image size relative to the view.
    const float ratio = m_ratio * float(height) / float(std::max(1, m_h));
    Overlay none;  // tool previews are not exported
    fbo.begin();
    glClearColor(1.f, 1.f, 1.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawScene(width, height, std::max(1.f, ratio), none);
    std::vector<std::uint8_t> px = fbo.readRgba();
    fbo.end();
    return px;
}

std::vector<View::ScreenLabel> View::screenLabels() const {
    std::vector<ScreenLabel> out;
    for (const Overlay::Label& label : m_lastOverlay.labels) {
        float ax, ay;
        if (m_camera.project(label.p, m_w, m_h, ax, ay)) out.push_back({ax, ay, label.text});
    }
    return out;
}

std::vector<View::DimensionLabel> View::dimensionLabels() const {
    std::vector<DimensionLabel> out;
    for (const Dimension& dm : m_doc.dimensions()) {
        float x, y, x0, y0, x1, y1;
        if (!m_camera.project(dm.textPoint(), m_w, m_h, x, y)) continue;
        float angle = 0.f;
        if (m_camera.project(dm.lineA(), m_w, m_h, x0, y0) && m_camera.project(dm.lineB(), m_w, m_h, x1, y1) &&
            std::hypot(x1 - x0, y1 - y0) > 1.f) {
            angle = std::atan2(y1 - y0, x1 - x0) * 57.29578f;
            if (angle > 90.f) angle -= 180.f;
            if (angle < -90.f) angle += 180.f;
        }
        out.push_back({x, y, angle, formatLength(dm.length()), dm.selected});
    }
    return out;
}

bool View::selectionBox(IPoint& a, IPoint& b, bool& crossing) const {
    if (!m_boxDragging) return false;
    a = m_boxStart;
    b = m_boxEnd;
    crossing = m_boxEnd.x() < m_boxStart.x();
    return true;
}

// A bar whose length is a "nice" number of model units (1, 2, 5 x 10^n) and roughly 110 pixels long, plus the exact
// scale. Works in the unit chosen under File > Settings (feet-and-inches shows its bar in feet).
bool View::scaleBar(ScaleBar& out) const {
    const float pxPerMeter = m_camera.pixelsPerUnit(m_h);
    if (pxPerMeter <= 0.f || !std::isfinite(pxPerMeter)) return false;
    const UnitInfo& info = currentUnitInfo();
    const std::string abbr = info.abbr[0] ? info.abbr : "ft";
    const float pxPerUnit = pxPerMeter * float(info.metersPerUnit);
    const float target = 110.f / pxPerUnit;  // units that would span ~110 px
    const float mag = std::pow(10.f, std::floor(std::log10(target)));
    const float f = target / mag;
    const float nice = f < 1.5f ? 1.f : (f < 3.5f ? 2.f : (f < 7.5f ? 5.f : 10.f));
    const float units = nice * mag;
    out.barPx = units * pxPerUnit;
    out.top = Str("%1 %2").arg(double(units)).arg(abbr);
    out.bottom = Str("1 %1 = %2 px (at view center)").arg(abbr).arg(Str::number(double(pxPerUnit), 'f', 1));
    return true;
}

namespace {
void drawScaleBar(ImDrawList* dl, float ox, float oy, const View::ScaleBar& sb, int viewHeight) {
    const float barPx = sb.barPx;
    const std::string& top = sb.top;
    const std::string& bottom = sb.bottom;
    const ImVec2 tw = ImGui::CalcTextSize(top.c_str()), bw = ImGui::CalcTextSize(bottom.c_str());
    const float textW = std::max(tw.x, bw.x);
    const ImVec2 a(ox + 10, oy + float(viewHeight) - 68);
    const ImVec2 b(a.x + std::max(barPx, textW) + 20, a.y + 58);
    dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 200), 5.f);
    const ImU32 ink = IM_COL32(40, 50, 70, 255);
    const float y = a.y + 28, x0 = a.x + 10, x1 = x0 + barPx;
    dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), ink, 2.f);
    dl->AddLine(ImVec2(x0, y - 5), ImVec2(x0, y + 5), ink, 2.f);
    dl->AddLine(ImVec2(x1, y - 5), ImVec2(x1, y + 5), ink, 2.f);
    dl->AddText(ImVec2(x0, a.y + 3), ink, top.c_str());
    dl->AddText(ImVec2(x0, a.y + 38), ink, bottom.c_str());
}
}  // namespace

void View::drawOverlay(ImDrawList* dl, float ox, float oy) {
    // Dimension text, centered just above each dimension line's middle (ImGui draws text level only).
    for (const DimensionLabel& d : dimensionLabels()) {
        const ImVec2 ts = ImGui::CalcTextSize(d.text.c_str());
        const ImVec2 a(ox + d.x - ts.x * 0.5f - 4, oy + d.y - ts.y - 5);
        dl->AddRectFilled(a, ImVec2(a.x + ts.x + 8, a.y + ts.y + 2), IM_COL32(255, 255, 255, 210), 3.f);
        dl->AddText(ImVec2(a.x + 4, a.y + 1), d.selected ? IM_COL32(30, 90, 220, 255) : IM_COL32(25, 25, 30, 255),
                    d.text.c_str());
    }
    for (const ScreenLabel& label : screenLabels()) {
        const float ax = label.x, ay = label.y;
        const ImVec2 ts = ImGui::CalcTextSize(label.text.c_str());
        const float bw = ts.x + 14, bh = ts.y + 6;
        const ImVec2 a(ox + ax + 16, oy + ay - bh - 8);  // up and to the right of the point
        dl->AddRectFilled(a, ImVec2(a.x + bw, a.y + bh), IM_COL32(255, 255, 255, 225), 4.f);
        dl->AddText(ImVec2(a.x + 7, a.y + 3), IM_COL32(20, 40, 90, 255), label.text.c_str());
    }

    if (m_boxDragging) {
        // Blue solid = window (completely inside); green dashed = crossing (touched).
        const bool crossing = m_boxEnd.x() < m_boxStart.x();
        const float x0 = ox + float(std::min(m_boxStart.x(), m_boxEnd.x())), x1 = ox + float(std::max(m_boxStart.x(), m_boxEnd.x()));
        const float y0 = oy + float(std::min(m_boxStart.y(), m_boxEnd.y())), y1 = oy + float(std::max(m_boxStart.y(), m_boxEnd.y()));
        const ImU32 line = crossing ? IM_COL32(30, 150, 70, 255) : IM_COL32(30, 90, 220, 255);
        const ImU32 fill = crossing ? IM_COL32(30, 150, 70, 40) : IM_COL32(30, 90, 220, 40);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), fill);
        if (!crossing) {
            dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), line, 0.f, 0, 1.5f);
        } else {  // dashed
            auto dash = [&](ImVec2 a, ImVec2 b) {
                const float len = std::hypot(b.x - a.x, b.y - a.y);
                if (len < 1.f) return;
                const ImVec2 d((b.x - a.x) / len, (b.y - a.y) / len);
                for (float t = 0; t < len; t += 10.f) {
                    const float e = std::min(t + 5.f, len);
                    dl->AddLine(ImVec2(a.x + d.x * t, a.y + d.y * t), ImVec2(a.x + d.x * e, a.y + d.y * e), line, 1.5f);
                }
            };
            dash(ImVec2(x0, y0), ImVec2(x1, y0));
            dash(ImVec2(x1, y0), ImVec2(x1, y1));
            dash(ImVec2(x1, y1), ImVec2(x0, y1));
            dash(ImVec2(x0, y1), ImVec2(x0, y0));
        }
    }
    ScaleBar sb;
    if (scaleBar(sb)) drawScaleBar(dl, ox, oy, sb, m_h);
}
