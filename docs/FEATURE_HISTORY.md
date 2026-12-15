> **Qt-era document.** This is the feature-by-feature history from the tree that used Qt. The behaviour, algorithms and core/tools file names are still correct. Translate the GUI names: `Viewport` -> `app/View`, `MainWindow` -> `app/App`, `ManualDialog` -> `app/Manual*`, `QString` -> `Str`, QPainter text -> ImGui draw list, Qt print -> PDF (see HANDOFF.md). Sections about Qt dialogs, Qt build status and "uncompiled GUI" no longer apply.

# EverCad - handoff / resume file

Upload this archive to Claude and say "resume developing EverCad from HANDOFF.md".
Claude should read this file first, then the source under src/.

## Goal
Native Linux SketchUp-like 3D modeler: C++17, Qt 6, OpenGL 3.3 core.
Implemented tools: Line, Rectangle, Circle, Arc, Select, Move, Rotate, Scale, Push/Pull, Offset, Follow Me, Paint, Eraser, Tape Measure (was Ruler; see HANDOFF), plus nested groups, units, snapping, typed values, .evc save format.
Must be easy to add tools and file formats. Must eventually open SketchUp (.skp) files.

## Status (as of 2026-12-02, after the feature batch below)
- src/core/ compiled and passes tests/test_core.cpp (tested against a mock QVector3D).
- The GUI layers (tools, render, io, app) are compiled and run by the user on Linux Mint (first real build was fixed
  in an earlier session). Features added since the user's last confirmed build -- thick selected lines, Units and
  File > Settings, nested ungroup, box selection -- have been compiled by the user only up to a missing-include fix;
  ask for the result of the next build and fix compile errors first.
- .skp is proprietary; the SketchUp C API is Windows/macOS only. SkpFormat.cpp is a placeholder.
  Workaround: export OBJ from SketchUp, open the OBJ here (ObjFormat does import and export).
- User is on Linux Mint, will build with: cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
  and debug in VS Code or Qt Creator.

## Feature batch of 2026-12-02 (NOT yet compiled by the user: build and fix errors first)
Done in this order on purpose (each step made the next easier):
1. Camera standard views + ortho (Camera.h: StdView, setStandardView, setOrtho; Ray.orthoPixel + pickTolerance() in
   Geometry.h so picking tolerances work in ortho; View menu Ctrl+1..7, Ctrl+Shift+P).
2. Typed lengths: core/Units parseLength (tested); Viewport forwards letters/quotes/space/';' to the value box once it
   holds text (m_valueHasText); Tool::valueEdited/valueEntered added to Line, Rectangle ("w,h"), Circle, Arc (chord then bulge),
   PushPull, Move (+ existing Rotate). Pattern: setValueBox("Label") on gesture start (re-calling it clears the text),
   setValueBox("") on finish/cancel; mouse gives direction, typed number gives size.
3. core/Operations.*: offsetFace, scaleSelected (Document::transformSelected), selectedPath, followMe. Document got
   addEdge(..., group), replaceFace, guides (Guide{a,b,infinite}; addGuide/eraseGuide/clearGuides), restoreGroups/nextGroupId/groupParents.
4. Tools: OffsetTool (F), ScaleTool (S), FollowMeTool (W), TapeMeasureTool (G, Tools menu). SnapKind::OnGuide, pickPointOnGuide,
   guide end points are Endpoint snaps; Renderer draws guides dashed (colors::kGuide); Edit > Delete All Guides.
5. core/Serialize.* (.evc text format v1; unknown record letters skipped), io/EvcFormat registered first, File > Save / Save As
   (MainWindow::saveFile, m_currentPath); ObjFormat writes/reads .mtl (materials c_rrggbb, evercad_none = unpainted).
- Core tests (all pass): testParseLength, testOffset, testScale, testFollowMe, testGuides, testSerialize + older ones.
- Not compiled by me (no Qt here): all tools/render/io/app edits above. Expect small compile errors.
- Known caveats: Offset band = several faces; Follow Me closed path treated as open; guides infinite only; real .skp reading
  NOT implemented (proprietary format, SDK is Windows/macOS only) - OBJ workaround remains.

## Follow-up batch (2026-12-02, evening; uncompiled GUI parts)
- Status bar: Viewport::refreshStatus composes "<Tool>     <tool message>,   mouse: <snap>"; tool-reported snap names are dropped and the viewport finds the snap itself in mouseMoveEvent (pickSnapPoint / pickPointOnGuide). Axes: Renderer::setGrid(..., axisLength) keeps them constant on screen. Delete: Document::eraseSelected + Viewport::deleteSelection + Edit > Delete.
- Grid: Renderer::setGrid(on, cameraTarget, cameraDistance); grid centered under the view, reach 12x camera distance, spacing x10 when >240 lines; View > Show Grid (Ctrl+Shift+D). Camera got target()/distance().
- Document::moveFaceAlongNormal: Push/Pull on a face of a solid moves it and stretches the walls (no internal face). Tests: testPullSolid.
- core/Operations autoFacesForEdge: closed flat convex loops become faces (Line and Arc tools call it); a corner-to-corner line splits a face. Tests: testAutoFaces.

- T-junctions: autoFacesForEdge first calls Document::insertVertexOnEdges for both end points (cuts the edge, adds a straight corner to faces), and only accepts loops without a chord (smallest loops), so lines from the middle of edges split surfaces without overlapping faces. Tests: testSplitFromEdgePoints.
- Crossings: autoFacesForEdge also cuts both lines where the new line crosses an existing edge (segment-segment closest points, insertVertexOnEdges at each crossing), then runs autoFacesCore on each piece. Test: testCrossingLines.
- Camera::projection(aspect, depthReach): far plane (and ortho depth slab) reaches the farthest bounding-box corner, so zooming in to 2 mm does not clip the far part of the model (Viewport::paintGL computes depthReach).
- Copy: Move tool, Shift toggles copy mode (MoveTool::m_copy) -> Document::duplicateSelected (new group ids, copy becomes the selection). Viewport ignores key auto-repeat. Delete keeps a deleted face's outline (eraseSelected rule: edge used once by a selected face stays).

- Guide points are GuidePoint{p, selected}: two-click placement in Tape Measure point mode (start, then spot/typed distance); Select tool click + box select + Delete (eraseSelected) remove them (Move/Rotate/Scale/copy also carry selected guide points; hasSelection counts them). Earlier: Document::guidePoints/addGuidePoint (cleared by clearGuides), SnapKind::GuidePoint, .evc record "P", Tape Measure Shift = point mode, drawn as GL_POINTS. Push/Pull reference: PushPullTool::mouseMove takes the distance from a snap point / guide / parallel face under the cursor (looked up in m_before). Copy-mode status stays visible during Move.

## Paint tool (added 2026-12-01)
- core/Color.h: `Color {r,g,b,set}`; unset = default color. Stored on Edge::color and Face::color.
- Document::paintFace / paintEdge (unset Color removes paint). extrudeFace copies the face color to cap and walls.
- tools/PaintTool.*: click face/edge paints it with ToolContext::paintColor; Alt+click removes paint;
  hover preview uses the paint color. Registered in BuiltinTools.cpp with key B.
- Renderer batches painted faces and edges per color (std::map by Color::key()), one draw call per color.
  Vertex layout is unchanged (still 6 floats).
- UI: toolbar "Color" swatch in MainWindow opens QColorDialog -> Viewport::setPaintColor.
- tests/test_core.cpp: testPaint (passes). The Qt/GL parts of this change are uncompiled like the rest of the GUI.
- NOT done: colors are lost on OBJ export/import (would need an .mtl file); painted edges are 1px lines so
  they are thin; no eyedropper, no paint-all-connected.

## Menus and Arc tool (added 2026-12-01)
- ToolInfo has a `menu` field (last arg of entry<T>() in BuiltinTools.cpp). Non-empty = that menu-bar menu
  (created on demand; "Edit" is the existing menu, tools go after Undo/Redo); empty = toolbar button.
  Draw menu: Line, Rectangle, Circle, Arc. Edit menu: Push/Pull. Toolbar: Paint, Eraser, Color swatch.
- MainWindow: buildToolActions() makes one checkable QAction per tool (one exclusive QActionGroup),
  buildToolbar()/buildMenus() place them. First registered tool is selected at startup.
- core/Shapes: makeArc(plane, p0, p1, bulge, segmentsPerCircle) returns the polyline (tested incl. minor,
  major, negative bulge). tools/ArcTool: 3 clicks (start, end, bulge); adds edges only, no face.
- NOT done: arc by center/radius ("Arc" 3-point variants), arcs closing into pie/face, typing exact values.

## Snapping, selection, Move, groups (added 2026-12-01)
- core/Picking: SnapKind {None, Grid, Endpoint, Midpoint, Center}; pickSnapPoint() scores edge endpoints/midpoints,
  face corners, and centers (midpoint must be 1.5x closer to win). skipSelected ignores selected geometry.
  Tools/Inference snapToPlane() uses it and returns SnapResult::kind; snapColor()/snapName() give marker color/label.
- Centers are data, not guessed: Face::center (circle, rectangle) set in TwoPointShapeTool via virtual centerOf();
  Edge::center (every arc segment) set by ArcTool; makeArc() can return the arc center. Both move with the geometry.
- Selection = `selected` flag on every Edge and Face (no index lists, so it cannot go stale; undo restores it).
  Document::selectEdge/selectFace(index, additive): a face also selects its boundary edges; a grouped element selects its
  whole group. Selection changes are NOT recorded in history.
- Groups = shared `int group` id on Edge/Face (-1 loose); Document::groupSelected/ungroupSelected/eraseGroup.
  Push/Pull keeps new faces and edges in the group. No isolation, no nesting (regrouping merges).
- tools/SelectTool, tools/MoveTool (two clicks, X/Y/Z axis lock, preview via Overlay, auto-select + auto-deselect when
  nothing was selected). Both registered in BuiltinTools.cpp under "Edit". Group/Ungroup/Select All/None are Edit-menu
  commands in MainWindow -> Viewport::groupSelection() etc.
- Renderer batches faces/edges by final color (selected faces are tinted blue, selected edges drawn blue).
- Tests: testSnapFeatures, testSelectMoveGroup (pass).
- Double-click (Tool::mouseDoubleClick, default = a normal press; Viewport::mouseDoubleClickEvent forwards it) in SelectTool
  calls Document::selectConnectedFace/Edge: BFS over faces sharing edge segments, selects faces + outlines (+ whole groups
  of members). Never toggles (the first click of the double-click already did). selectionIsClosedVolume() labels the status.
  Highlight: selected faces tinted 60% blue, selected edges drawn last with glLineWidth(3) in blue.
- NOT done: rubber-band box selection, typed exact move distance, move that stretches neighbouring faces
  (moving a face leaves other faces that shared its edges behind), nested/isolated groups, copy-move (Ctrl).

## Scale bar, Ruler, Help manual (added 2026-12-01)
- Camera::pixelsPerUnit(heightPx) = pixels per world unit at the view center; Viewport::paintGL always draws a scale bar
  (nice 1/2/5 x 10^n length near 110 px + "1 unit = N px") with QPainter, bottom-left (drawScaleBar in Viewport.cpp).
- tools/RulerTool (Tools menu, key T): two clicks, points snap to end/mid/center else the exact ground hit (no grid
  rounding); stays displayed until the next click/Esc; label at midpoint via Overlay::addLabel, dx/dy/dz in the status bar.
  Adds nothing to the Document. Hover dot + text label (name of the snap) before the first click and after a finished
  measurement. Preference: pickSnapPoint (end/mid/center, 12 px) -> pickPointOnEdge (SnapKind::OnEdge, point sliding along the
  nearest edge; core/Picking, tested) -> exact ground hit. OnEdge is only produced for the Ruler; isFeature() excludes it.
- Help menu: User Manual (F1) -> app/ManualDialog.cpp createManualWindow(): a PARENTLESS top-level QWidget(Qt::Window) with a QTextBrowser
  (a parented window is kept above its parent by the window manager, so it must not have one); MainWindow keeps a QPointer,
  reuses/raises it, and closes it in closeEvent. HTML text lives in
  that file, and the tool table is generated from ToolRegistry (each tool is created once with a dummy ToolContext to read
  its hint()). About box in MainWindow. When adding features, update the prose sections in manualHtml().

## Value box and on-screen text (added 2026-12-01)
- Generic exact-value box in the status bar (MainWindow::buildValueBox: QLabel + QLineEdit). Tool API: ToolContext::valueBox(label)
  (via Tool::setValueBox) turns it on with a label / off with ""; Tool::valueEdited(text) is called on every change (live
  preview), Tool::valueEntered(text) on Enter (return true if used). Viewport relays: valueBoxChanged signal, valueEdited/
  valueEntered/cancelCurrent methods, and valueKeyTyped (digits, '-', '.', ',', Backspace, Enter pressed in the 3D view are
  forwarded into the box, so typing works without clicking it). Esc in the box cancels the tool (MainWindow::eventFilter).
  Other tools can reuse it later (Move distance, Line length, Circle radius ...).
- Overlay::Label + addLabel(worldPoint, text); Viewport::paintGL draws labels with QPainter after the GL pass
  (Camera::project gives the pixel). Renderer::render now unbinds its VAO/program at the end so QPainter starts clean.
- RotateTool: shows the angle as text next to the cursor plus a small arc; typed angle (parseAngle accepts "45", "-30.5",
  "12,5", "45 deg", degree sign) overrides the mouse from the Ref stage on and needs no reference click; Enter or any click
  commits it. setStage() turns the box on for Ref/Angle and off otherwise.

## Bug fix: box top looked transparent (2026-12-01)
Cause: Viewport::paintGL draws text/scale bar with QPainter after Renderer::render. A finished QPainter
resets GL state (depth test OFF, etc.), and depth test was only enabled once in Renderer::initialize().
From frame 2 on, faces drew in creation order, so walls painted over a pushed box's cap.
Fix: Renderer::render now sets all GL state it relies on at the start of every frame.
RULE: never rely on GL state surviving a QPainter; set it per frame. (Model geometry was always correct:
Document::extrudeFace builds all 6 faces, verified by a dump test.)

## Nested groups, units, thick selection (added 2026-12-01)
- Groups nest. Element.group = innermost group id; Document::m_groupParent maps child group -> parent.
  rootGroup(id) walks up. Selecting/erasing/moving use the TOP-LEVEL group. groupSelected(): loose parts
  join the new group, already-grouped parts make their root a child of it. ungroupSelected(): dissolves only
  the root level of each touched top-level group (direct members become loose, child groups move up).
  Tests: testNestedGroups.
- Units: core/Units.h/.cpp (Unit enum, one table row per unit, global current unit, formatLength).
  Model is ALWAYS meters; the unit only affects display, linearStep()/gridStep() snapping and grid line
  spacing (gridLineSpacing()). Tools show lengths via lengthText() (tools/Inference.h). kGridStep/kLinearStep
  constants were replaced by gridStep()/linearStep(). File > Settings (Ctrl+,) dialog in MainWindow::showSettings,
  saved with QSettings("EverCad","EverCad") key "units". Scale bar converts to the unit.
  To add a unit: one row in Units.cpp (+ enum value). Test: testUnits.
- Selected edges: glLineWidth(>1) is not reliable in a core profile (that is why they looked thin), so
  Renderer::drawThickLines draws screen-space quads (second shader program, own VAO/VBO): white 7 px casing
  + blue 4 px core, small depth bias. Renderer::setPixelRatio handles HiDPI.
- NOT compiled yet by me (no Qt in sandbox): Renderer thick-line code, Viewport/MainWindow changes. Core tests pass.

## Box selection (added 2026-12-01)
- Select tool: drag right = window (completely inside), drag left = crossing (inside or touched). Shift = add.
- Core: Document::selectInRect(project, rect, crossing, additive) with a screen-projection functor (core stays
  Qt-free). Groups are one object (window: all parts inside; crossing: any part touches). No occlusion test.
  Test: testBoxSelect.
- Viewport holds the left-button press back for tools whose Tool::wantsBoxSelect() is true; on release a drag
  does the box select, otherwise the press is forwarded to the tool (so single/double click behave as before).
  The rubber band is painted with QPainter (blue solid = window, green dashed = crossing).
- Not compiled by me (no Qt here); core tests pass.

## Build status
- 2026-12-01: user built on Linux Mint with Qt 6; the first real compile found one error (RotateTool const member write), fixed.
  All other files compiled. Link/run results not yet reported.

## Rotate tool (added 2026-12-01)
- core/Geometry.h rotatePoint() (Rodrigues); Document::rotateSelected(pivot, axis, degrees) rotates selected edges/faces and
  their snap centers, keeps winding, rebuilds the edge index. Tested (testRotate).
- tools/RotateTool stages: Idle -> AxisEnd -> Ref -> Angle. Default (m_mode = -1): click pivot, click a second point (the axis line
  through both, snapping to end/mid/center at any height), click a reference direction, click the new angle. X/Y/Z switch to a
  world axis through the pivot (skips the second point; same key again returns to two-point mode; mode is remembered).
  Reference/angle cursor = snap feature projected onto the plane through the pivot perpendicular to the axis, else the ray/plane
  hit. Angle snaps to 5 degrees unless Shift. Preview via Overlay; same auto-select/auto-deselect and undo handling as MoveTool.
  Registered under "Edit", key Q. Document::rotateSelected takes any axis vector (normalized inside).
- NOT done: typed angle, copy-rotate.

## Surface transparency (added 2026-12-01; replaces View > Rotate View, which was removed with Camera::rotateAbout and Viewport::rotateView)
- View menu: a QSlider in a QWidgetAction (0-90 % transparency, default 0 = solid) + "Opaque Surfaces" reset. Viewport::
  setSurfaceOpacity() -> Renderer::render(..., surfaceOpacity). Faces were always opaque before; opacity < 1 enables blending
  (glBlendFuncSeparate keeps framebuffer alpha at 1 so the QOpenGLWidget does not turn see-through) and glDepthMask(false) while
  faces draw (no depth sorting: overlapping translucent faces blend in submission order). Edges, overlay and hover highlights
  stay solid. The setting is not saved between runs.

## Camera: zoom at cursor and axis rotation (the axis-rotation menu part was later removed, see above) (added 2026-12-01)
- render/Camera.h now stores orientation as a QQuaternion (camera right/up/back in world space) + target + dist,
  replacing yaw/pitch. view() = lookAt(eye, target, up()). Mouse orbit is still turntable (yaw about world Z, pitch about
  camera right) with the tilt stopped near straight up/down while upright.
- zoomAt(cursor, size, delta): finds the point under the cursor on the focal plane (through target, facing camera) and
  slides the target toward it by the distance ratio, so that point stays under the cursor. Viewport::wheelEvent uses it.
- rotateAbout(axis, degrees) / Viewport::rotateView: rotate the scene about world X/Y/Z through the target.
  View > Rotate View menu (Alt+arrows, Alt+PgUp/PgDn), 15 degree steps. This rotates the VIEW, not the objects.
- Camera is header-only Qt math (QQuaternion, QMatrix4x4) and has no unit test (the sandbox mock has no QQuaternion).
- NOT done: standard views (top/front/side), typed lengths (angles can be typed).
- The PDF guides were regenerated on 2026-12-01 and describe everything up to box selection. Regenerate them (docs/guide_src) after big changes.

## Architecture
Layers, dependencies point one way: app -> render -> tools -> core, io -> core.
core/ uses only QVector3D (Qt6::Gui). tools/ includes the pure-data render/Overlay.h (the one upward reach).
- core: Document (Edge, convex CCW Face, edge-dedupe hash set keyed on 1/1000-quantized sorted endpoints),
  History (snapshot undo/redo, record before mutate, max 100), Shapes (DrawPlane, makeRectangle which
  reverses vertex order when du*dv<0, makeCircle with 48 segments), Picking (face/edge/vertex with pixel tolerances).
- tools: Tool base class; ToolContext {Document&, History&, status std::function}; PointerEvent
  {Ray, QPoint, modifiers, pixelScale}; ToolRegistry/ToolInfo with factory. Tools are registered ONLY in
  tools/BuiltinTools.cpp via entry<T>(id, name, key). TwoPointShapeTool is a template-method base
  (virtual outline(), describe()) for Rectangle and Circle. Inference.cpp: snapToPlane = vertex snap within
  10px, then ray-plane hit (rejected beyond 5000 units), then 0.5 grid snap. Axis-lock distances snap to 0.1.
- render: Camera (pure math; view = lookAt with Z up, projection = perspective 45deg), Renderer (the only
  class that calls gl*), Overlay (tool previews as data), Viewport (QOpenGLWidget; events change CPU state
  and call update(), never GL).
- io: FileFormat interface, FormatRegistry, registered only in io/BuiltinFormats.cpp. ObjFormat, SkpFormat (stub).
- app: MainWindow builds the toolbar from ToolRegistry, menus, dialogs.
- Status bridge: tools std::function -> Viewport emits statusChanged -> MainWindow lambda.

## OpenGL / Qt interface decisions
- QSurfaceFormat set before QApplication: 3.3 core, depth 24, 4x MSAA.
- Renderer inherits QOpenGLFunctions_3_3_Core protected, so all gl* calls stay inside Renderer.
- Vertex layout: 6 floats (pos xyz, normal xyz), stride 24, attr 0 aPos, attr 1 aNormal.
  Uniforms: uMVP, uColor, uLit. uMVP = projection * view (no model matrix).
- Camera::ray un-projects depth -1/+1 through inverse(P*V).
- makeCurrent/doneCurrent teardown plus aboutToBeDestroyed lambda. AUTOMOC only matters for Viewport.h, MainWindow.h.

## Known weak spots (documented, not yet fixed)
1. initializeOpenGLFunctions() return value ignored.
2. Shader compile/link results ignored; no error log shown.
3. The requested GL 3.3 context is never verified.
4. Uniforms looked up by string on every call.
5. glBufferData per batch and vertex arrays rebuilt every frame (fine for small scenes).
6. Faces are convex only; no face splitting when a line crosses a face.

## Suggested next steps
1. Build in Debug on Linux Mint, fix compile errors, run, verify drawing and picking by hand.
2. Fix weak spots 1-3 (check results, qWarning the shader log, print GL version).
3. Face creation from closed edge loops, and splitting faces by new edges.
4. More tools by adding files + one entry in BuiltinTools.cpp (ideas: components, mirror/flip, array, section plane, Eraser for single guides).
5. Real .skp reading only if a route exists (e.g. SketchUp SDK on another OS to convert, or OBJ/DAE export).

## Files in this archive
- evercad/ (this folder): source, CMakeLists.txt, README.md, HANDOFF.md, tests/
- docs/EverCad_Code_Guide.pdf              class-by-class guide, line/rectangle/circle walkthroughs, later features (section 10)
- docs/EverCad_Cpp_Qt_OpenGL_Guide.pdf     C++ / Qt / OpenGL interface guide
- docs/guide_src/                             reportlab scripts that generate the PDFs: python3 build.py out.pdf (Code Guide),
                                              python3 build2.py out.pdf (interface guide); helpers.py and diagrams2.py are shared
  The scripts need only reportlab (built-in fonts, so no unicode arrows).

## Build and test
sudo apt install build-essential cmake gdb ninja-build qt6-base-dev libgl1-mesa-dev libqt6opengl6-dev
cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug && cmake --build build-debug
ctest --test-dir build-debug

## Snap anywhere (latest)
- SnapKind::OnFace added; isFeature now includes OnEdge/OnFace. snapToPlane order: features, guide lines, OnEdge (pickPointOnEdge), OnFace (pickFace; horizontal faces grid-snap in their own plane), grid. vertexMustBeOnPlane filters the edge/face points. Viewport names On edge / On face in the status bar. Test: testSnapAnywhere. GUI parts uncompiled.
- Zoom-in limit lowered to 1 micrometer (Camera::kMinDist), effectively unlimited; float precision is the real bound.

## Axis-aware drawing
- DrawPlane::fromNormal(point, n) (origin = foot of perpendicular from world origin, u horizontal, v up); chooseStartPlane(doc, ev, lockAxis) used by TwoPointShapeTool and ArcTool (m_lockAxis; X/Y/Z/arrows); SnapResult.faceNormal set for OnFace. LineTool infers axes (m_inferred) within 10 px unless a strong snap (end/mid/center/guide/OnEdge) wins. Test: testPlaneFromNormal. GUI parts uncompiled.
- Renderer: grid + axes are drawn with depth test off, before faces, so opaque faces always cover them (fix for grid showing through boxes).
- Wheel zoom pivots on the model point (face/edge) under the cursor (Camera::zoomAt pivotT), not the focal plane: fixes sudden jumps / vanishing model when zooming in on something off the focal plane.

## Progressive double-click selection
- Document::expandSelection (faces touching the selection by collinear edge overlap), faceContainingEdge. SelectTool: double-click expands one step; a click on a face inside a multi-face selection is deferred (m_pending) and collapses on the next mouse move after 450 ms, so repeated double-clicks keep growing. selectConnectedFace/Edge remain in Document, unused by the tool. Test: testExpandSelection.
- Delete after box select / Select All removes outlines too (Document::m_edgesChosen); a face click still keeps the outline. Test: testEraseBoxSelected.

## Smallest-first selection
- Picking: pickFacesNear (hits within a depth tolerance of the nearest, smallest area first), pickFace now returns the smallest of them, faceStackLevels. SelectTool::choose cycles candidates (edge, then faces by area) on repeated clicks at the same spot (<=4 px). Renderer draws face batches per stack level with polygon offset (1+back, 1+4*back). Test: testStackedFaces. GUI parts uncompiled.

## Holes in walls
- core/Operations: framePieces (outer minus inner as convex pieces via sequential half-plane clipping), embedFace, pushPullEmbedded (embedded = every edge borders a coplanar face; erase base, walls + floor; floor on an opposite-facing coplanar face -> drop floor and cut that face around it). Used by TwoPointShapeTool::finishShape, autoFacesCore (loops on faces) and PushPullTool::apply. PushPullTool also snaps to the plane of a parallel face (opposite wall side) within ~14 px. Test: testDoorInWall. Circles produce one piece per segment (48) - heavy but correct. GUI parts uncompiled.

## Door from the bottom
- chooseStartPlane onSurface (Shift toggles m_onSurface in TwoPointShapeTool/ArcTool; reset on commit/cancel). pushPullEmbedded now allows one edge bordering a non-coplanar face (borderFace) and cuts that face open with cutHoleInFace instead of adding a wall. PushPullTool references now include pickPointOnEdge ("edge of another object"). Test: testDoorInWall (doorway case). GUI parts uncompiled.

- Surface mode is now a tap counter (m_onSurface): chooseStartPlane lists the surfaces (one per plane) that the snapped point belongs to, vertical first then most camera-facing; tap k uses candidate k-1; hover highlights StartPlane.face; extra tap beyond faceCount turns it off.

- Shift not reaching the tool: Viewport now takes keyboard focus when the mouse enters it (enterEvent); surface mode also counts Shift held at the click/move (surfaceMode(ev)). Hold-Shift = first surface (vertical); extra taps cycle.

## Second hole / leftovers / rotated tops
- Operations: carveRegion (cuts a region out of ALL coplanar faces it overlaps, requires coverage; sign<0 = far side), used by embedFace, border-face opening and the through-hole step, so holes work across the pieces earlier holes left. removeOrphanEdges deletes loose base/cap edges across openings. Test: testSecondHoleStraddlesPieces. Inference: chooseStartPlane aligns a horizontal plane to the longest edge of the face under the cursor (rotated boxes); SnapResult.faceIndex; snapToPlane grids horizontal faces on the passed horizontal plane. GUI parts uncompiled.

## Rotated-surface alignment (latest)
chooseStartPlane (tools/Inference.cpp), horizontal branch: reference face = horizontal face under the cursor (pickFace, start point on its plane) even if the click snapped to its edge/corner; else the horizontal edge under an OnEdge/Endpoint/Midpoint snap. u = longest edge (or edge dir), v = Z x u, origin = start point. GUI code, uncompiled by me; core tests unaffected.

## Surface-based drawing (rewrite of chooseStartPlane)
- core/Shapes: planeOfFace(face, point): rectangular faces get u = longest horizontal edge (else longest), v = n x u, origin = that edge's first corner; world-aligned or non-rectangular faces (circles) fall back to DrawPlane::fromNormal. Tested in testPlaneOfFace.
- tools/Inference: chooseStartPlane order: lockAxis -> Shift candidates -> face under cursor (unless the cursor snapped to a feature off that face's plane) -> ground/height of snapped point (horizontal edge alignment). Start point re-snapped with snapToPlane(plane, vertexMustBeOnPlane). snapToPlane OnFace grid-snaps on the drawing plane (kept on the face by pointInFace).
- LineTool: uses chooseStartPlane for the start plane (m_plane); free direction slides on m_plane; infers world X/Y/Z plus the plane's u/v (orange). GUI parts uncompiled.

## Slot across a wall top
pushPullEmbedded no longer limits border edges to one: a rectangle spanning the whole thickness of a wall top has two (front and back faces); each side wall is carved into that neighbour face. Still needs >= 2 coplanar neighbour edges. Test: testSlotAcrossTop (fails with the old rule, passes now). A rectangle touching three sides (end of a wall) still extrudes.

## planeOfFace robustness
Rectangularity is now "at least 90% of the outline length runs within ~8 degrees of u or v" (was: every edge within 2.5 degrees), and the world-frame shortcut needs u within 0.25 degrees of a world-frame axis (was 0.8). Reason: faces cut up by embed/push have extra vertices a hair off the line, which made short edges fail the old test and fell back to the world frame (misaligned rectangle on a tilted box's front). Test: cut-up face in testPlaneOfFace. Not reproduced in the GUI.

## Edge-aligned start (user suggestion)
chooseStartPlane, face branch: when the start snaps to an edge/end point/midpoint, alignPlaneToEdge sets u = that edge (the edge under the cursor, else the longest edge in the plane through the point), v = n x u, origin = the click, so the rectangle follows the edge and its perpendicular in the surface. Skipped when the edge already runs along the plane's axes (keeps the world grid). GUI code, uncompiled.

## Push through an existing hole (leftover surfaces)
- carveRegion got `requireCover` (default true). Border walls and the far-side floor of pushPullEmbedded use false: a region that is partly open already (an earlier hole) is cut where it overlaps, instead of failing and leaving the wall/floor face behind (the green/red leftovers).
- cutPrismFromFaces: before the new walls are made, every face crossing the swept prism (e.g. the floor/ceiling of an earlier hole) is clipped to the part outside it. Faces in a prism side/end plane are skipped.
- After the push, edges lying in the dug volume that no face uses are removed.
- Test: testPushThroughExistingHole (failed before). Not reproduced with the user's exact model.

## Live surface hover
Rectangle/Circle/Arc (idle, before the first click): every mouse move runs chooseStartPlane; the face under the cursor is highlighted (StartPlane::face is now set whenever a face is used) and the plane's axes are drawn at the snap point (u orange, v violet, ~40 px). The click uses the same call, so what is shown is what is drawn on. GUI code, uncompiled. Not done: changing surface mid-drawing (the plane stays that of the start click).

## Surface follows the cursor while drawing
retargetPlaneToCursorFace (tools/Inference): during Rectangle/Circle/Arc drawing, if the cursor is over a face that contains the start point (inside or on its border) and is not the current plane, the plane switches to planeOfFace(that face, start) and the shape is redrawn there. Faces that do not contain the start point are ignored; X/Y/Z lock disables it. The surface being drawn on is highlighted (m_activeFace). Not for Line yet. GUI code, uncompiled.

## Lines on surfaces; no hover highlight
- Surface highlight only in Shift surface mode (m_hoverCount > 0); normal hover/drawing paints nothing (axes marker stays before the first click).
- LineTool: m_onSurface (started on a face): the free end snaps with vertexMustBeOnPlane = true, so the line stays in the surface; retarget() switches m_plane to another face containing the start point as the cursor moves (not while locked to a world axis). Axis inference (world + surface axes) still works, so a line can leave the surface along X/Y/Z. Cost: from a surface start you cannot snap to a vertex off that surface (lock an axis or start on the ground). GUI code, uncompiled.

## Hand-drawn corners near a border (leftover surfaces/lines)
Found by fuzzing rotated/tilted boxes: a rectangle corner ~1 mm off the border (grid-snapped points are) made pushPullEmbedded refuse (its neighbour test measured a long edge's ends against the short edge's line) or leave the wall behind.
- collinearOverlap: collinear if either segment's ends lie within 1 mm of the other's line.
- embedFace: corners within 1.5 mm of a corner/edge of a coplanar face are moved onto it; a rectangle sticking out up to 8% past the surface is trimmed to it (then embedded).
- Test: testHandDrawnNearBorder. Fuzz (not committed): 1000 random rotations/tilts, slot-from-top and door-from-front-top, jitter 0.9 mm, combined ops: 0 leftovers, 0 orphan edges. The user's exact leftover line could not be reproduced separately; it is probably the same cause.

## Surface from enclosed lines (double-click)
core/FillArea.{h,cpp}: fillEnclosedArea(doc, ray, &added). Candidate planes = planes of two touching/crossing edges (deduped); nearest plane (in front of any face under the ray) in which the hit point is inside a closed loop wins. Per plane: coplanar edges are split where they meet/cross, loose ends pruned, faces traced as half-edge loops, the smallest loop around the point is taken (a loop inside a loop is not subtracted: faces have no holes), concave loops are ear-clipped and merged into convex faces (Hertel-Mehlhorn), added without boundary edges, then straight corners are inserted into neighbours with insertVertexOnEdges. Face up when it can be, else toward the viewer. SelectTool::mouseDoubleClick calls it when nothing is under the cursor (undoable, new faces selected). Test: testFillEnclosedArea (L shape, # crossing lines, open shape, vertical plane, loose lines). CMake: FillArea.cpp added to core. GUI wiring uncompiled. Limits: > 1500 edges or > 800 edges in a plane: skipped; an island loop inside the area is not cut out.

## Enclosed area with holes
fillEnclosedArea now takes the smallest counter-clockwise loop around the point and subtracts the outermost islands inside it (clockwise loops of components not connected to it): holes are joined to the outline with non-crossing bridges, the weakly simple polygon is ear-clipped (corners on a triangle edge block an ear, which also keeps diagonals off reflex corners), checked against outline area minus hole areas (else nothing is made), then merged to convex faces. Tests: frame, turned off-centre hole + second hole (testFillEnclosedArea); fuzz of 500 rotated/tilted frames: all correct.

## Paint the whole surface
Document::coplanarConnectedFaces(i): BFS over faces in the same plane, same orientation, touching along part of an edge (corner contact does not count). PaintTool paints all of them (Ctrl = only the clicked face), hover preview highlights all; no-op check looks at all targets. Test: testCoplanarConnected. GUI part uncompiled.

## Offset of connected lines
core/Operations: EdgeChain, findEdgeChain (in-plane edges meeting end to end; plane from the clicked edge + a non-collinear neighbour, else ground / view-facing plane; stops at junctions; closed loops detected), offsetChainPoints (miter, dist positive = left of travel = normal x dir; false on folds/collapse), addOffsetChain (copies center/group/color, no auto faces). OffsetTool: line under the cursor (not hidden by a face; edges of faces only with Ctrl) starts chain mode; preview is overlay-only, the document changes at commit; face mode unchanged. Test: testOffsetChain. GUI part uncompiled. Not done: offsetting a chain on a face does not carry the face; no automatic face for closed offset loops (double-click inside to fill).

## Soft surfaces (selection + one pull)
Document::softSurfaceFaces(i): coplanar, same-facing faces joined along a shared boundary where no Edge is drawn (BFS). Document::selectFace selects the whole soft surface (ungrouped faces). Document::extrudeFaces(indices, dist): outline = all face edges split at pooled corners minus shared (opposite) pieces; walls and base/cap edges only on the outline, caps one per face; vertical edges at outline corners; single face -> extrudeFace. PushPullTool pulls the soft surface of the clicked face (m_faces) when it has >1 faces (else pushPullEmbedded/extrudeFace as before), hover highlights the whole surface. Test: testSoftSurface. GUI parts uncompiled. Note: pushPullEmbedded is not used for a multi-face surface; moveFaceAlongNormal (moving a box top) is not used for groups either.

## Select hover highlights the whole surface
SelectTool::mouseMove stores softSurfaceFaces(hover face) (m_hoverFaces); paintOverlay highlights all of them (what a click would select), not just the piece under the cursor. Pieces separated by a drawn line stay separate surfaces (same rule as selection and Push/Pull). GUI code, uncompiled.

## No seam lines after Push/Pull
Reported: after several slots pushed through a wall, horizontal lines appeared on the side walls of a later slot (at the floor height of an earlier slot). Cause: an earlier push split the front face into convex pieces; the later slot's wall edges got a T-vertex at that seam height, splitting the side wall with a drawn edge. Fix: Operations.cpp removeSeamEdges (end of pushPullEmbedded) deletes edges that did not exist before the push (or are not part of one) and only separate coplanar, same-facing faces, via Document::eraseEdgeKeepFaces (line only, faces stay as a soft surface). User-drawn lines stay. Test: testNoSeamLinesAfterPushes. GUI untouched; core only.

## Push/Pull leaves no highlighted lines
Reported: after pushing a rectangle through a wall, lines of the opening stayed highlighted (selection blue). Cause (not reproduced in core, GUI): edges/faces still flagged selected from before the push stayed selected on the new geometry. Fix: PushPullTool::apply calls doc.clearSelection() after the operation; commit also clears m_hoverFaces. GUI code, uncompiled.

## Delete clears selection; Eraser removed
Document::eraseSelected ends with clearSelection() so the outline left after deleting a face is no longer highlighted (select the lines and Delete again to remove them). The Eraser tool is removed from the GUI (registration in BuiltinTools.cpp, EraserTool.cpp/.h deleted; Delete key / Edit > Delete does erasing). GUI code uncompiled; check that CMake does not list EraserTool explicitly.

## Hide / Unhide
Edge, Face and GuidePoint have `hidden`. Document::hideSelected (hides selected, clears selection), showAll, hiddenCount; selectAll and box select skip hidden. Hidden objects are skipped by Picking.cpp (faces, edges, snaps, guide points, pickPointOnEdge), Inference.cpp (edges and faces used for plane/edge alignment) and Renderer.cpp (faces, edges, guide points). Viewport::hideSelection/showAllHidden record undo; MainWindow Edit menu: Hide (H), Unhide All (Shift+H). Test: testHide. Not done: the flag is not stored in .evc/.skp/.obj (geometry is saved, hidden things reappear after load); drawing over a hidden edge is treated as a duplicate edge. Core operations (push/pull, carve) still see hidden faces. GUI code uncompiled.

## Print
src/app/PrintSupport.h/.cpp: printing::printView / previewView draw an image of the view (Viewport::grabFramebuffer, taken in MainWindow::printView) onto a QPrinter page: title header, date footer, aspect kept, landscape for a wide view. File > Print (Ctrl+P) and File > Print Preview... in MainWindow. CMake: find_package PrintSupport + link Qt6::PrintSupport (the app only). Limits: the image has the on-screen resolution (a large window prints sharper); no scale/orthographic drawing sheets. GUI code, uncompiled.

## Qt removal, step 1 (core)
core/Vec3.h is a full QVector3D replacement. `-DEVERCAD_NO_QT=ON` builds only evercad_core + test_core with src/core/nqt first on the include path (nqt/QVector3D aliases `QVector3D` to `Vec3`), no find_package(Qt6). Default build is unchanged (Qt on). Verified: cmake + ninja + test_core pass with no Qt libs linked. Rest of the plan: docs/NO_QT_PLAN.md. When the other layers are Qt-free, sed QVector3D -> Vec3 and remove core/nqt.

## Qt removal, steps 1-3 (core, io, math/camera) - supersedes the "step 1" note above
- QVector3D -> Vec3 and QVector4D -> Vec4 renamed across ALL of src/ and tests/ (core/Vec3.h, core/Math.h: Vec3, Vec4, Mat4 (row-major, data() = what QMatrix4x4(const float*) reads), Quat). core/nqt and the include hack are gone; core never includes Qt.
- Camera moved to core/Camera.h (render/Camera.h only forwards). New API: ray(px, py, w, h), project(p, w, h, x&, y&), zoomAt(cx, cy, w, h, delta, pivotT). Viewport.cpp call sites updated. Tested: testMathAndCamera.
- Qt boundaries (only in render/): Renderer takes `const Mat4& mvp` and builds `QMatrix4x4(mvp.data())`; Vec4 colors are converted to QVector4D for setUniformValue. Everything else in tools/render/app only needed the rename.
- io/ is Qt-free: FileFormat uses std::string (paths UTF-8), TextUtil.h helpers, a evercad_io static library, tests/test_io.cpp. MainWindow converts QString <-> std::string at the call sites.
- Build: `-DEVERCAD_NO_QT=ON` = core + io + test_core + test_io only. The default build is the full program. Tests verified here: core and io pass with no Qt libs linked. The Qt-side edits (Renderer, Viewport, MainWindow, tools/render renames) are UNCOMPILED: if the build breaks, look first at Renderer.cpp uniforms, Viewport.cpp camera calls, MainWindow.cpp file dialogs.
- Next: tools (QString -> std::string, PointerEvent without QPoint/Qt enums), then render (GLFW + glad), then app (Dear ImGui). See docs/NO_QT_PLAN.md.

## UTF-8 paths (Windows)
io/ treats every path as a UTF-8 std::string: textutil::pathFromUtf8 (= std::filesystem::u8path) for every stream/path built from one, u8string() for every conversion back (extension, fileName, mtl names). Without it Windows reads the string in the ANSI code page and non-ASCII names fail. MainWindow uses QString::toStdString (UTF-8 in Qt 6). Test: testUnicodePaths (folder and file names with accents, Chinese/Japanese letters, .evc and .obj + .mtl). Verified on Linux only; not run on Windows. Note: u8path is deprecated in C++20 (and u8string() returns std::u8string there); the project is C++17.

- 2026-12-08: real .skp import (SkpLegacy/SkpVff/Inflate/ConvexSplit, ported from OpenSKP, MIT); see HANDOFF.md "SketchUp import".

## Pipe and Duct tools (2026-12-11)
- core/Runs.*: buildRun sweeps a round (n-gon) or rectangular section along a polyline. Each bend becomes an arc (centreline radius = 1 x the section size in the bend's plane, 15 degrees per step), shrunk to fit short segments; tighter than the section itself it falls back to a sharp miter. Rings sit in the miter plane between segments and the frame is carried by parallel transport (rectangles keep "up" = +z on level runs, also when the run starts vertical), so every side face is a flat convex quad. Round runs have outlines only at the ends; ducts also get corner lines. A run with a U-turn, or a segment too short for its two joints (its side would turn inside out), is refused. End faces carry the path end points as centers (snap targets).
- tools/RunTools.*: RunTool derives from LineTool (new hooks LineTool::addSegment / segmentAllowed), so point picking, axis locks and typed lengths are the Line tool's. Each click rebuilds the whole run (Document::eraseGroupTree + insertDocument) as one group, named with formatSize (core/Units: 3/4", 16", 300 mm) and put on the Plumbing / HVAC layer (Document::setGroupLayer; layer made when first needed). The size is typed in the value box before the first click and kept in ToolContext::runs. Shortcuts I (Pipe) and D (Duct); toolbar group "Pipe & Duct" in Qt and ImGui; icons in app/IconArt.
- Also fixed: an axis lock (X/Y/Z or arrows) pressed without moving the mouse afterwards now decides the direction of a typed length (LineTool::onLock); View::setTool closes a value box the old tool left open.
- Tests: testRunGeometry, testPipeAndDuctTools (test_replay), formatSize (test_core).

## See Through groups (2026-12-11)
- Document::m_seeThrough (group ids) with isSeeThrough (inherited from parent groups), setSelectionSeeThrough, selectionAllSeeThrough; derived Edge/Face::seeThrough set in refreshFlags. Copied with insertDocument, copySelection and paste; .evc record `xr <group>` (older versions skip it and show the group solid).
- Renderer: solid faces first, then faces of see-through groups blended at 40% (times the global X-ray opacity) without depth writes, so geometry and edges behind or inside show.
- UI: right-click > See Through (checked while every selected group is see-through) and Edit > See Through in Qt; the ImGui version got a right-click menu (a right click that did not drag; dragging still orbits) with the same items as Qt's. View::seeThroughSelection, logged "cmd seethrough" / "cmd solid".
- Test: testSeeThrough (test_replay).

## Playing command logs and the house demo (2026-12-11)
- Qt: Help > Play Command Log... and `evercad --play LOG` (maximized). MainWindow::playLog/playStep run one log line per QTimer tick through replayCommands; GLView draws the log's pointer (a ring while the button is down) and a caption banner, and ignores the user's mouse and keys meanwhile (Esc stops). Directives: `# pace`, `# movepace`, `# wait`, `# caption`; `size` lines are skipped. The window title is "EverCad - playing" while a log plays, so a screen recorder can find the window by it.
- Replay: pmove/pdown/pup/pdbl/ptpl take a model point and project it with the camera as it is when played (projectToView in app/Replay.h).
- cli/house_demo.cpp (evercad_house_demo): writes the log of a two-story house (after the RoomSketcher "2-story reverse" plan) with a furnace in the garage and a connected duct plan in the spaces between the floors; it rehearses every step in a View of the size it will play at and checks walls, pulls, groups, moves and every duct run.
- Fixed on the way: an axis key pressed without moving the mouse now puts the end where the pointer is along that axis, and a typed length goes the way the pointer is (a snapped or referenced point behind the pointer used to flip it: a line drawn up from a box top over the floor went down); Document::eraseGroup / eraseGroupTree also drop the erased groups' names, layers, locks and see-through flags (each Pipe/Duct segment used to leave a stale name behind).
- Tests: testAxisKeyFollowsPointer; testPipeAndDuctTools checks that a rebuilt run leaves one group name.

## Dimensions and Flip Along (2026-12-11)
- core/Document: `Dimension` (a, b, offset square to a-b; lineA/lineB/textPoint) kept like guides: addDimension, selectDimension, selectedDimensionCount; box selection by the dimension line; eraseSelected, clearSelection, hasSelection, duplicateSelected and clear include them. Document::moveDimensions runs before translate/rotate/transform: a selected dimension moves whole (offset turned with it), and an end point of any other dimension that sits on a moving point of the selection follows it (stretching a box updates its dimension). `.evc` record `D ax ay az bx by bz ox oy oz` (older versions skip it). pickDimension (core/Picking) by line or text.
- tools/DimensionTool (N, Tools menu, "Construction" toolbar group, icon in app/IconArt): two points or one click on an edge, then the offset by mouse (DimensionTool::offsetFor: the plane through the line along blue or across, whichever faces the eye best) or typed in the value box ("Offset").
- Drawing: Renderer draws extension lines, the dimension line and 45 degree ticks over the model (no depth test); the text comes from View::dimensionLabels (screen point, upright angle, formatLength) and is painted by GLView (rotated along the line) and View::drawOverlay (ImGui, level).
- Flip Along: Document::flipSelected(axis) mirrors the selection across the middle of its bounds (transformSelected with flipWinding, so faces keep pointing out); View::flipSelection, logged "cmd flipred/flipgreen/flipblue"; Edit > Flip Along and the right-click menu in Qt and ImGui.
- Tests: testDimensions, testFlip (test_core), testDimensionToolAndFlip (test_replay).

## Stair tool (2026-12-11)
- core/Stairs.*: stairLayout (fewest risers not taller than the maximum, at least 2; treads = risers - 1 over the run, the upper floor being the last tread) and buildStair: a closed stepped solid, bottom and back plus a riser and tread per step; each stepped side is one vertical strip per step added without boundary edges (one soft surface, no lines between the steps), with corners where the faces around meet it so there are no T-junctions. Faces are turned to a known outward direction.
- tools/StairTool (K, Tools menu, icon in app/IconArt): width (and optional maximum riser) typed before the first click; bottom click; then either a snap point above the base (run and rise at once) or a ground point / typed run followed by a height by mouse (closest point on the vertical line, or a snap point's height) or typed rise. Run snaps to red/green within ~5 degrees, X/Y lock it; a lone Ctrl cycles where the line sits (left side, middle, right side). Preview draws every edge of the stair to be made. One group per stair, named "Stair NR riser x tread" with formatSize, on the "Stairs" layer. Settings in ToolContext::stairs.
- Tests: testStairs (test_core: layout, closed outward solid by volume, alignments, no side lines), testStairTool (test_replay: typed flow, one-click fit to a box top, undo, log replay).

## Stair landings: L and U stairs (2026-12-11)
- core/Stairs: StairSpec::path (the clicked points); planStair lays out flights and landings: the path is moved to the stair's middle (mitered corners), turns must be square or straight on, every corner gets a width x width landing, and an inner leg shorter than half the width joins its two corners into one rectangular landing (a U's half landing). Risers: the fewest under the maximum with at least one tread per flight; treads shared over the flights by run (largest remainder); every flight ends with a riser onto the next landing or the floor. buildStair: a single flight stays loose geometry; with landings, one group per flight ("Flight N", a stepped solid reaching down to the floor) and landing ("Landing N", a box).
- tools/StairTool: path clicks after the base; after the first leg the direction snaps to straight on / left / right; a corner that leaves no room for its landing is refused at once. The path ends on a snap point above the floor (rise from it, stair made), Enter on an empty box, or a second click on the last point (then the rise as before). Footprint preview (flights and landings on the floor) while clicking. Names end in " L" / " U" / " with landing".
- Tests: testStairLandings (L, U, straight landing, mitered side path, refusals); testStairTool draws an L by clicks.

## Stair Design dialog (2026-12-11)
- core/Stairs: StairDesign (shape, turn, rise, width, maximum riser, tread, risers to the landing, U gap) and designStair: builds the path in the stair's own frame (first riser's left corner at the origin, up along +x) with exact treads, and the plan, footprint and errors. StairSpec::landingJoin (default 0.5 widths; a designed U joins across any gap).
- tools: StairSettings now holds a StairDesign (the drawing tool uses its width and maximum riser), plus minTread and the path side. stairName, stairColor and stairDesignSummary (layout lines and warnings: tread minimum, 2R + T outside 24-26", width under 36") shared by the tool, the dialog and the View. PlaceTool::setLayerName puts the placed group on a layer.
- View::placeStair(design): the Place tool with the designed stair, on the Stairs layer; logged "stairplace ..." and replayed.
- Qt: qt/StairDialog (Tools > Stair Design...): form, live summary, plan preview widget; Place in Model / Draw with Stair Tool / Cancel. Settings last for the session (not saved between runs). Not in the ImGui front end.
- Tests: testStairDesign (test_core), testPlaceDesignedStair (test_replay).

## Rotation grips, manual search, Library window (2026-12-12)
- tools/MoveTool: SketchUp-style rotation grips. While something is selected, four blue grips (dot + small "+") sit on the face of the selection's bounding box under the cursor (top face when the cursor is not over it; a side face for a selection flat in z), at 80% of the way from the face center to each side. Hovering one turns it orange and shows the turn circle. Click: turn about the face normal through the face center; angle snaps to 15 degrees, Shift free; value box "Angle" takes a typed angle (Enter or click applies). The selection stays selected afterwards. inProgress() covers the turn, so the command log keeps every move.
- Qt manual: find bar (Ctrl+F) above the text: all matches highlighted (yellow, current orange) with QTextEdit extra selections, "n of m", red box when nothing matches, Enter / F3 next, Shift+Enter / Shift+F3 previous.
- Qt library: the Library left the Default Tray. New Library menu (Open Library F9, Search Parts Ctrl+L, Categories submenu built on aboutToShow, Add Selection to Library, Open My Library Folder). LibraryPanel now lives in its own tool window: category list on the left, parts on the right, a search box that matches part and category names across all categories, Refresh. Choosing a part hands focus back to the main window.
- cli/make_library: 44 new parts in HVAC and water heating (furnaces, tank and tankless water heaters, mini split heads and outdoor units, AC condensers), Laundry, and Furniture - bedroom / living room / dining and office.
- Tests: testMoveRotationGrips (test_replay: grip turn by mouse, typed turn back, undo, replay).
- Library additions: cased AC coils (acCoilAt; 17.5/21/24.5 in) and furnaces with a coil between cabinet and plenum (flue out the right side); bookshelf() takes depth, wood and an optional lower cabinet with shaker doors, and fills its shelves with books (9 sizes); new category Fireplaces and stoves: masonry fireplaces (brick/stone, logs and flames in the firebox, hearth, mantel), wall-hung electric fireplaces, a wood stove. 176 parts.

## Dimension direction and lining up (2026-12-12)
- core: Dimension::axis (-1 straight, 0/1/2 only the x/y/z part of a-b): along(), measureDir(), lineB() = lineA() + axis * along; addDimension(..., axis); moveDimensions keeps or remaps the axis (a quarter turn about z turns x into y; any other turn makes it straight). .evc "D" record gets an optional 10th field (older readers ignore it). Renderer draws each extension line from its point to its own end of the line.
- tools/DimensionTool: X/Y/Z or arrows (during the gesture; arrows also before the first click) toggle the axis; preview in the axis color with the unmeasured part in gray; refused when the points have no extent along that axis. offsetBasis() splits the offset into direction and distance; updateOffset() snaps it (10 px, Shift = off) into line with a parallel dimension (its line in our offset plane) or to the same offset distance as one whose offset points the same way; the neighbor is drawn in guide blue.
- Tests: testDimensions (test_core: axis dimension, save/load, move, quarter turn), testDimensionToolAndFlip (test_replay: X lock, snap into line, Shift without snap).
- Fix: Document::selectConnected (triple-click) started on an edge followed only lines, so a box selected that way was grouped and turned without its surfaces (the rotation grips turned the wireframe and left the faces). Each round now also takes every face that a selected line bounds. Tests: testSelectConnectedFromEdge (test_core), testGripTurnsGroupedPost (test_replay: edge triple-click, group, side-grip turn of a 6x6 post, every face goes along).
- Command log: File > New now writes "unit", "size" and a new "camera QW QX QY QZ TX TY TZ DIST ORTHO" line right after "new" (View::logViewState; Camera::rotation / setState; replayed by View::setCameraState), so a log copied from its "new" line replays alone. Test: testLogFromNewReplaysAlone.
- Fix: Shift toggled copy mode (and line/shape direction locks) on key press, so the Shift held to type an inch mark (24") turned copy mode back off and "5x" then had no copy to repeat. GLView now sends Shift only when tapped alone, on release (a click or another key while it is down cancels it). The Move tool also takes the Shift tap before its first click, and the copy count accepts *5 and 5* as well as 5x. Test: testMoveCopyAndRepeat.
- Fix: "5x" after copying a group made no extra copies. The repeat reselected the copy part by part with an additive (toggling) select, and each part of a group toggles the whole group, so it ended unselected. It now selects only parts not yet selected. Test: group case in testMoveCopyAndRepeat.
- Fix: inside an open group, nothing outside it could be snapped to (it is "faded", and snapping used the selection rule canPick), so e.g. the end of a joist opened for editing could not be pushed to the edge of the beam below. New Document::canSnap ignores the faded flag; pickSnapPoint, pickVertex, pickPointOnEdge and hiddenFromEye use it, while selection keeps canPick. Test: testPushPullSnapsOutsideOpenGroup.
- Triple-click on loose geometry selects the closed solid under the cursor when it touches other geometry (a sheet of plywood laid on joists, sharing lines with them); a second triple-click on it takes everything connected as before. Document::solidAt walks the shell across each edge to the face turning most tightly inward (back-to-back coplanar ties go to the face whose outside points away); selectSolidOnly. Test: testSolidAtTouchingSolids.
- Fix: the Move tool dropped any move shorter than 1 mm as "nothing to do", so a board 0.6 mm above another could not be snapped down onto it (corner to corner). Move now has no minimum: only a move of exactly zero is skipped. Test: testMoveClosesTinyGap.
- Fix: a copy (Move + Shift) could not snap to the corners of its own original: the Move tool skips the selection when snapping, which is right for a move (it leaves that place) but not for a copy, whose original stays. A copy can now be set beside its original, corner to corner. Test: testCopySnapsToOriginal.
- Wheel zoom with the pointer near a corner (or other snap point, within 20 px) zooms about that exact point: it stays put on screen and the camera closes in on it without passing it (Camera::zoomAbout). Before, a corner a few pixels off was missed and the zoom went to a face point beside it, so after many wheel steps the corner was behind the camera. Also, a face within 1 mm of a point no longer hides it from snapping (hiddenFromEye), so studs butted together a hair apart do not hide each other's corners. Wheel steps in older command logs replay differently. Test: testZoomStopsAtCorner.
- Library: doors. "Doors - interior": flush, shaker 2-panel and six-panel doors (24-36 in), double French doors, double closet doors, bifold closet doors (2 or 4 panels) and barn doors on a track. "Doors - exterior": entry doors with lever and deadbolt (six-panel, craftsman, half and full lite; with 12 in sidelites; double), French patio doors, sliding patio doors and sectional garage doors (8, 9, 16 and 18 ft). Each comes as a unit with jambs, stops, casings (brick mould outside), sill and hardware, sized for a 4-1/2 in (interior) or 6-1/2 in (exterior) wall (cli/make_library.cpp: leaf, doorFrame, doorUnit, patioSlider, barnDoor, garageDoor).

## Image import and scaling; version 1.0 (2026-12-15)
- File > Import Image (or drop a PNG/JPEG/BMP/GIF/WebP/TIFF): core/RefImage holds the picture and its file bytes; it lies on the ground as a textured rectangle in its own group (1 px = 1 cm, kept between 5 m and 60 m). Face::image + texO/U/V follow every move, turn, scale, copy and paste; Push/Pull side walls never take it. Saved inside the .evc (IMG/IMD/FT records; older readers show a plain face).
- Tape Measure resize (SketchUp style): after a measurement, type the real length and Enter; a Yes/No dialog then scales the open group, else the selection, else the whole model about the first point. Logged (confirm), so sessions replay.
- Tracing on a picture: exact points under the cursor (no grid rounding), also when its group is locked; the hover tint is see-through on pictures; GL_UNPACK_ALIGNMENT is restored after the texture upload (labels were garbled).
- Line tool: perpendicular / parallel-to-edge inference from an edge at the start (magenta; Shift keeps it); exact snap where the line's direction meets any edge near the cursor (also with X/Y/Z locked); an Intersection under the cursor is no longer replaced by axis inference with length rounding.
- Move tool: with an axis locked, a point, edge or guide under the cursor sets the distance ("level with"), shown with a marker and a grey line.
- Fix: a line splitting a surface made of several soft pieces left the uncut piece under the new faces (it stayed after Push/Pull). autoFacesCore now drops pieces of that surface fully covered by a new face.
- scripts/make_installer.ps1 works with a MinGW build too.
- Tests: image import/scale/undo/save/replay, testPerpendicularToEdge, testSplitSoftSurface, testMoveAxisLockReference, testLineMeetsEdgeBehindOther, testLineEndsOnIntersection.

## Hide in the context menu, command log setting, closed-group hint; version 1.1 (2026-12-15)
- Qt context menu: Hide (View::hideSelection) for any selection.
- Settings::commandLogTools (settings.ini "commandLogTools", default off): Help > Command Log (F12) and Play Command Log are hidden until it is ticked in File > Settings (MainWindow::applyLogMenu). Recording and last_session.log are unchanged.
- tools/Inference closedGroupHint: Line, TwoPointShapeTool (Rectangle/Circle/Polygon) and Arc show, before the first click over a face of a closed group (unitOf >= 0), that what is drawn there stays separate and that a double-click opens the group. View::sendToolStatus("") now returns to the tool's own hint.
- Tests: testClosedGroupHint (test_replay), testPushThroughSlopedBoard (test_core: an opening pushed through the log8 rafter with its group open).

## Triple-click grouping fix, Library highlight, shed and kitchen demos; version 1.2 (2026-12-15)
- Fix: Document::setFaceBoundarySelected also selected lines of other groups lying along a face's outline, so triple-clicking a loose stud against a grouped wall and choosing Make Group pulled the wall into the new group. Outlines now stay within the face's own group. Test: testSolidNextToGroup.
- Library: the selected part is framed in the highlight color (the list never has the focus, and the Windows 11 style showed it only faintly). LibraryPanel::highlightPart.
- Played logs: "# library CATEGORY|PART" opens the Library at that part, "# library hide" closes it (MainWindow::showLibraryForDemo).
- cli/shed_demo.cpp (the framed shed of sketchup_files/model.evc) and cli/kitchen_demo.cpp (a kitchen from the library) write rehearsed, checked demo logs; video/evercad-shed-demo.mp4, video/evercad-kitchen-demo.mp4.
