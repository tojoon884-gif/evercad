#pragma once

#include "core/Camera.h"
#include "core/Document.h"
#include "core/History.h"
#include "core/Input.h"
#include "core/Str.h"
#include "app/CommandLog.h"
#include "render/Overlay.h"
#include "tools/Tool.h"
#include "tools/ToolRegistry.h"

#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

struct ImDrawList;
class Renderer;
class MsaaTarget;

// The 3D view. It owns the Document, History, Camera and the active Tool and turns pointer / key input into
// tool calls. Navigation (orbit/pan/zoom) is handled here; everything that edits the model lives in tools.
// All coordinates are in logical pixels relative to the top-left corner of the view. No windowing library
// here: the App feeds it input and draws it. This header pulls in no OpenGL header, so a toolkit with its own
// GL headers (Qt) can include it.
class View {
public:
    View();
    ~View();
    // Loads the OpenGL 3.3 functions (render/GL.h) through the toolkit's getProcAddress. Needs a current context.
    // False with the missing function's name in `missing` if the driver lacks one.
    static bool loadGL(void* (*getProc)(const char* name), const char** missing = nullptr);

    // Needs a current GL context with gl::load() done. False if the shaders fail (see renderError()).
    bool initGL();
    const std::string& renderError() const { return m_renderError; }
    // Frees every OpenGL object. Call while the GL context still exists (before the window is destroyed): the
    // destructors would otherwise call OpenGL with no context at exit and crash.
    void releaseGL();

    // Size of the view in logical pixels, and device pixels per logical pixel (HiDPI).
    void setSize(int width, int height, float pixelRatio);
    int width() const { return m_w; }
    int height() const { return m_h; }

    const ToolRegistry& tools() const { return m_registry; }
    void setTool(const std::string& id);
    // Library: place `part` (a whole model) with the Place tool; after the click the Select tool comes back.
    // `source` (the part's file) only goes into the command log.
    void startPlacing(Document part, const std::string& name, const std::string& source);
    const std::string& toolId() const { return m_toolId; }
    // Stair Design: the settings the dialog edits (also the Stair tool's width and maximum riser), and placing a
    // designed stair with the Place tool (Left / Right turn it). Logged "stairplace SHAPE LEFT RISE WIDTH MAXRISER
    // TREAD FIRSTRISERS GAP". False (with a message) when the design cannot be built.
    StairSettings& stairSettings() { return m_ctx.stairs; }
    bool placeStair(const StairDesign& d);

    Document& document() { return m_doc; }
    const Document& document() const { return m_doc; }
    const History& history() const { return m_history; }
    void replaceDocument(Document doc);  // File > New / Open: clears undo history

    void setPaintColor(const Color& c);
    Color paintColor() const { return m_ctx.paintColor; }

    // Commands
    void groupSelection();
    void ungroupSelection();
    void deleteAllGuides();
    // File > Import Image: lays the picture flat on the ground at the origin (1 pixel = 1 cm, kept between 5 m and
    // 60 m wide) as a selected group, frames it and picks the Tape Measure, ready for "measure a known length, type
    // its real length" to scale it (TapeMeasureTool). One undo step. Logged "image PATH" (`source`, the file).
    bool importImage(std::shared_ptr<const RefImage> img, const std::string& source);
    void deleteSelection();
    void selectAll();
    void selectNone();
    void hideSelection();
    void showAllHidden();
    // Layers (Document::addLayer ...). Each change is one undo step and goes into the command log.
    int addLayer(const std::string& name = std::string());  // returns the new layer's id
    bool renameLayer(int id, const std::string& name);
    bool deleteLayer(int id);
    bool setLayerVisible(int id, bool visible);
    void setSelectionLayer(int id);  // Entity Info: puts the selected groups on the layer
    // Right-click "Find Center": the center of the arc or circle whose edge is under `p` (false if there is none),
    // and the command that drops a guide point there (one undo step, logged as "findcenter X Y").
    bool centerAt(IPoint p, Vec3& center) const;
    bool findCenter(IPoint p);

    // Groups, SketchUp style. Double-click a group (Select tool) or editGroupAt opens it for editing: the rest of
    // the model fades, clicks reach the group's own faces and edges, new geometry goes into it. Esc (with no
    // gesture going on) or a click outside the group's box closes it again, one level at a time.
    int groupAt(IPoint p) const;           // the group (unit of the current context) under p, or -1
    bool editGroupAt(IPoint p);            // logged "editgroup X Y"
    bool editGroup(int group);             // enters any group (the Outliner); logged "edit ID"
    void closeGroup();                     // one level up; logged "cmd closegroup"
    void lockSelection(bool lock);         // logged "cmd lock" / "cmd unlock"
    void seeThroughSelection(bool on);     // half-transparent groups; logged "cmd seethrough" / "cmd solid"
    // Flip Along red (0), green (1) or blue (2): mirrors the selection in place (Document::flipSelected).
    // Logged "cmd flipred" / "cmd flipgreen" / "cmd flipblue".
    void flipSelection(int axis);
    bool setGroupName(int group, const std::string& name);  // logged "groupname ID NAME"
    void selectGroupInOutliner(int group); // opens its parent if needed, then selects it; logged "outline ID"
    void mouseTripleClick(IPoint p, Modifiers m);  // logged "tpl X Y MODS"
    // Clipboard (inside this program): Cut / Copy keep the selection, Paste places it with the mouse, Paste in Place
    // puts it back at the same spot, into the group being edited (this is how a group is moved into another one).
    void copySelection();
    void cutSelection();
    void paste();
    void pasteInPlace();
    bool hasClipboard() const { return m_hasClip; }
    void undo();
    void redo();
    void zoomExtents();
    const Camera& camera() const { return m_camera; }
    void setStandardView(Camera::StdView v);
    // Writes the view's size and the whole camera to the command log (after File > New, so a log copied from its
    // "new" line replays on its own). setCameraState is what the log's "camera" line replays.
    void logViewState();
    void setCameraState(const Quat& rotation, const Vec3& target, float distance, bool ortho);
    void setParallelProjection(bool on);
    bool parallelProjection() const { return m_camera.ortho(); }
    void setGridVisible(bool on) { m_gridVisible = on; }
    bool gridVisible() const { return m_gridVisible; }
    void setAxesVisible(bool on) { m_axesVisible = on; }  // the red/green/blue axes (off for library pictures)
    void setSurfaceOpacity(float opacity) { m_surfaceOpacity = std::clamp(opacity, 0.1f, 1.f); }
    float surfaceOpacity() const { return m_surfaceOpacity; }
    void unitsChanged();  // after the unit setting changed
    void say(const Str& plain);  // a message that stands on its own

    // Pointer input. `p` is relative to the view.
    void mouseDown(IPoint p, Modifiers m);        // left button pressed
    void mouseUp(IPoint p, Modifiers m);          // left button released
    void mouseDoubleClick(IPoint p, Modifiers m);
    void mouseMove(IPoint p, Modifiers m);        // no navigation button down
    void orbit(IPoint p, int dx, int dy);
    void pan(IPoint p, int dx, int dy);
    void wheel(IPoint p, float delta);            // delta like Qt's angleDelta().y(): 120 per notch
    void keyPress(int key);                       // a Key:: code (not auto-repeats)
    // True between the clicks of a gesture (a line being drawn, a camera-tool drag): the front ends then send
    // X / Y / Z to the tool as axis locks instead of switching tools.
    bool toolBusy() const { return (m_tool && m_tool->inProgress()) || m_navDrag; }

    // The exact-value box. The App shows it; the View tells it when to appear.
    bool valueActive() const { return m_valueActive; }
    const std::string& valueLabel() const { return m_valueLabel; }
    bool valueHasText() const { return m_valueHasText; }
    const std::string& valueText() const { return m_valueText; }
    // Typed character (Unicode code point). Returns true if the value box took it. Digits - . , ; always go to
    // the box while it is active; letters, ' " and space only after a number has been started (30cm, 5' 3"),
    // before that they stay shortcuts (X/Y/Z axis lock, ...).
    bool valueChar(unsigned codepoint);
    bool valueBackspace();
    bool valueEnter();   // true if the tool used the value
    void cancelCurrent();                // Esc

    // Everything done so far, as replayable text (see CommandLog.h). The App adds unit/new/load lines itself.
    CommandLog& commandLog() { return m_log; }
    const CommandLog& commandLog() const { return m_log; }

    // Callbacks set by the App.
    std::function<void(const Str&)> onStatus;
    std::function<void()> onValueBoxChanged;  // read valueActive() / valueLabel()
    // A yes / no question from a tool (Tape Measure: "Resize the model?"). Unset = yes. Each answer is logged
    // ("answer 0|1", right after the line that asked), and replayAnswer() feeds a logged answer back.
    std::function<bool(const std::string&)> onConfirm;
    void replayAnswer(bool yes) { m_answers.push_back(yes); }

    // Drawing. render() draws the 3D scene into the current framebuffer region (set glViewport first).
    void render();
    // Same, but anti-aliased through an own multisampled target, blitted to window position (x, y) (w x h pixels).
    void renderAntialiased(int x, int y, int w, int h);
    // Clears the current framebuffer (fbWidth x fbHeight device pixels) to the view background and draws the scene.
    // For a toolkit whose window surface is already multisampled (Qt's QOpenGLWidget).
    void paint(int fbWidth, int fbHeight);

    // What goes on top of the 3D scene as 2D drawing, in view-local logical pixels, for any toolkit to paint.
    struct ScreenLabel {
        float x, y;  // the labelled point on screen
        std::string text;
    };
    std::vector<ScreenLabel> screenLabels() const;  // tool labels (angles, lengths) of the last render()
    // The text of every dimension, centered on its dimension line's middle (x, y), in the current unit.
    struct DimensionLabel {
        float x, y;
        float angle;  // degrees, the dimension line's slant on screen, kept between -90 and 90 so text reads upright
        std::string text;
        bool selected;
    };
    std::vector<DimensionLabel> dimensionLabels() const;
    // The selection rectangle while dragging one: false if none. crossing = right-to-left (touched counts).
    bool selectionBox(IPoint& a, IPoint& b, bool& crossing) const;
    // Scale bar: a "nice" length of the current unit about 110 px long. False if the scale is undefined.
    struct ScaleBar {
        float barPx;
        std::string top, bottom;  // "2 m", "1 m = 54.3 px (at view center)"
    };
    bool scaleBar(ScaleBar& out) const;
    // Labels, selection box and scale bar, drawn with Dear ImGui at `origin` (the view's top-left in the window).
    void drawOverlay(ImDrawList* dl, float originX, float originY);
    // The scene at any size, for export and print: RGBA, first row on top. Needs a current GL context.
    std::vector<std::uint8_t> renderToImage(int width, int height);

private:
    PointerEvent makeEvent(IPoint p, Modifiers m) const;
    void cancelTool();
    void paintSelection();
    void sendToolStatus(const Str& s);
    void refreshStatus();
    void textChanged();
    void drawScene(int width, int height, float pixelRatio, const Overlay& overlay);

    std::deque<bool> m_answers;  // logged answers waiting for the question a replayed line asks
    Document m_doc;
    History m_history;
    Camera m_camera;
    ToolRegistry m_registry;
    ToolContext m_ctx;
    std::unique_ptr<Tool> m_tool;
    std::unique_ptr<Renderer> m_renderer;
    std::string m_renderError;
    std::string m_toolId;
    int m_w = 800, m_h = 600;
    float m_ratio = 1.f;
    IPoint m_lastMouse;
    float m_surfaceOpacity = 1.f;
    bool m_gridVisible = true;
    bool m_axesVisible = true;

    // Selection box (tools that return wantsBoxSelect()). The press is held back until the mouse is
    // released: a drag selects the box, a plain click is then passed to the tool.
    // Orbit / Pan / Zoom tools (tools/NavigationTools.h): a left drag moves the camera.
    bool isCameraTool() const { return m_toolId == "orbit" || m_toolId == "pan" || m_toolId == "zoom"; }
    void cameraToolDrag(IPoint p, Modifiers m);
    bool m_leftDown = false;
    bool m_navDrag = false;
    IPoint m_navLast;

    bool m_boxPending = false;
    bool m_boxDragging = false;
    IPoint m_boxStart, m_boxEnd;

    Str m_toolName;  // shown before "mouse: ..." in the status bar
    enum class MsgKind { Hint, Tool, Plain };
    MsgKind m_msgKind = MsgKind::Hint;
    Str m_msg;
    Str m_snapName;  // what the cursor is on right now ("Midpoint") or ""
    Str m_lastStatus;

    bool m_valueActive = false;
    std::string m_valueLabel;
    bool m_valueHasText = false;
    std::string m_valueText;
    CommandLog m_log;
    int m_loggedW = 0, m_loggedH = 0;
    float m_loggedRatio = 0.f;
    std::unique_ptr<MsaaTarget> m_msaa;
    Overlay m_lastOverlay;  // labels for drawOverlay (filled by render())
    bool m_placed = false;  // the Place tool finished: switch to Select once its click has returned
    Document m_clip;        // Cut / Copy
    Vec3 m_clipOrigin;      // where the clip's origin was in the model (Paste in Place)
    bool m_hasClip = false;
    void applyContextRules();
    void enterGroup(int group);
    void leaveGroup();  // after the document or tool changed: valid context, who may pick locked groups
    void addGroupBoxes(Overlay& overlay) const;
};
