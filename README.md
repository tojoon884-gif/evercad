# EverCad

A small SketchUp-style 3D modeler in C++17 and OpenGL 3.3 for **Linux and Windows**. The program (`evercad`) uses **Qt 6** (Widgets, OpenGLWidgets, PrintSupport) for its window, menus, dialogs and print preview: native-looking widgets, system fonts with proper text anti-aliasing and a multisampled OpenGL view. The modeling code (core, tools, io, renderer, `app/View`) has no Qt in it, and the older GLFW + Dear ImGui front end is still in the tree as an option (`evercad_glfw`, `-DEVERCAD_BUILD_APP=ON`; GLFW and Dear ImGui are vendored in `third_party/`, see `THIRD_PARTY.md`). Qt is used under the LGPL through the system's shared libraries.

## Build

### Linux (Debian / Ubuntu / Linux Mint)

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev libgl-dev
cmake -S . -B build -G Ninja
cmake --build build
./build/evercad                 # optionally: ./build/evercad model.evc
ctest --test-dir build --output-on-failure
```

Fedora: `sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel`. For the optional GLFW build (`-DEVERCAD_BUILD_APP=ON`) also install `libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev`.

### Windows

See `docs/WINDOWS.md` (Visual Studio 2019/2022 or MinGW, plus Qt 6 from the Qt online installer or MSYS2). Built and tested with Visual Studio 2022 Build Tools and Qt 6.8.3. `scripts\make_installer.ps1` makes a Windows installer (`dist\EverCad-<version>-setup.exe`); see "Windows installer" in that file.

### Options

| Option | Default | Meaning |
|---|---|---|
| `EVERCAD_QT` | ON | Build the program `evercad` with Qt 6. |
| `EVERCAD_BUILD_APP` | OFF | Also build the GLFW + Dear ImGui version `evercad_glfw` (needs X11 dev packages on Linux). |
| `EVERCAD_BUILD_TESTS` | ON | `test_core`, `test_io`, and on Linux the headless interface test `gui_harness` (runs under `xvfb-run`). |
| `EVERCAD_WAYLAND` | OFF | Native Wayland support in GLFW. |

## Using it

| Tool | Key | How |
|---|---|---|
| Line | L | Click start, click each next point (segments chain). Free in 3D: not confined to a surface; points snap to any vertex, edge or face and to the red/green/blue axes. `X` / `Y` / `Z` lock the direction to an axis. Started on an edge, the line also snaps square to that edge across each surface it borders, or along it (SketchUp's magenta inference; works on turned and sloped objects), and on reaching another edge it lands exactly on the foot of the perpendicular; tap `Shift` to keep that direction. `Esc` ends the chain. |
| Pipe | I | Plumbing. Type the size first if you want another one: the outside diameter, optionally with a material (`3/4"`, `50mm`, `3in pvc`; materials `copper`, `pvc`, `cold`, `hot`, `gas`, each with its own color). Then click the start and each next point exactly like the Line tool (snaps, `X`/`Y`/`Z` or arrow-key axis locks, typed lengths). Every bend gets a rounded elbow. `Esc`, `Enter` on an empty box, or a click on the last point ends the run; a new size can be typed straight away. Each run is one group named after its size (`Pipe 3/4" hot`) on the **Plumbing** layer. Every click is one undo step. |
| Duct | D | HVAC ducts, the same way as Pipe. Size: type it before the first click and press Enter, e.g. `20x20` for a trunk, then `16x10` or `14x10` for branches (`width x height`; `16in,10in` and `300x200mm` work too; the height stays vertical on level runs), or one number for a round duct. The size stays until you type another. Runs go on the **HVAC** layer, named like `Duct 16" x 10"`. |
| Arc | A | Click the start, click the end, then move sideways to set the bulge and click. Adds edges only. |
| Select | Space | Click an edge or face (a group selects as a whole, with a blue box). `Shift`+click adds or removes; empty space clears. **Triple-click** selects everything attached; on a solid that only touches other geometry (plywood laid on joists) it first selects just that solid, and a second triple-click takes everything. **Double-click a group** to edit inside it (the rest fades; Esc or a click outside closes it). Right-click: Make Group, Edit Group, Explode, Lock/Unlock, Hide, **Flip Along** red/green/blue (mirror the selection in place; also Edit > Flip Along), **See Through** (the group is drawn half transparent so what is inside or behind it shows; click again for solid; saved with the file), Cut/Copy/Paste (in Place), Find Center. `G` = Make Group. |
| Move | M | Click a start point, then the destination (snaps to end points, midpoints, centers). `X`/`Y`/`Z` lock an axis; then point at any corner, midpoint or edge and the move stops level with it (as in SketchUp). With nothing selected it moves the object you click. A **Shift** tap toggles copy mode (original stays, a copy moves; Shift held to type `"` does not count); right after a copy, type `5x` or `*5` + Enter for 5 copies in total at the same spacing. |
| Rotate | Q | Rotates the selection (or the object you click) about the X, Y or Z axis. Click **two points** to define the axis line (they snap to end points, midpoints, centers, so an edge can be the axis), click a reference direction, then click the new angle. **Click on a surface** (anywhere on it, or a point along its edge; not a corner) to turn about that surface's own axis, its normal, through the clicked point: before the click a protractor is drawn on the surface under the cursor (purple, the surface lightly highlighted) so you see the rotation point and the plane of the turn. The reference direction then snaps to 15 degree steps from the protractor's zero line, which runs along the surface's longest edge, so it lines up with the object (a snap point or `Shift` overrides). Press `X`/`Y`/`Z` instead of the second point to use an axis through the first point. If the selection sits at an angle to the world (a 2x4 tilted off every plane), the first press uses the selection's own **local** axis nearest that world axis (worked out from its edges: its length, width and thickness); press again for the world axis, and a third time to go back to two points. A selection square to the world skips the local step. The angle is shown next to the cursor while you turn. Angle snaps to 5 degrees, hold `Shift` for a free angle. **Exact angle:** once the axis is set, type a number in the **Angle** box at the bottom of the window (or just start typing in the 3D view); the preview follows it, and `Enter` or the next click rotates by exactly that many degrees (positive = counter-clockwise). Clear the box to go back to the mouse. |
| Scale | S | Select something (or click it), click a base point, click a reference point, move and click: factor = cursor distance / reference distance. Or type a factor (`2`, `50%`, `2,1,1`). `X`/`Y`/`Z` stretch one axis; negative mirrors. |
| Offset | F | Click a face, move in its plane and click (or type a distance): a mitered copy of the outline appears outward or inward. |
| Follow Me | W | Select the path edges first (one connected chain), then click the profile face: it is swept along the path with mitered corners. |
| Tape Measure | T | Click two points to measure (distance on screen, dx/dy/dz in the status bar). In guide mode (default, `+` by the cursor) the second click, or a typed distance + Enter, leaves a guide point with a dashed guide line from the start; on the same edge as the start, on the start itself, or typed 0: the point alone. A lone `Ctrl` tap toggles guide mode. Right-click a circle/arc edge > Find Center drops a guide point at its center. **Resize / scale an imported plan:** after the second click, type the real length of what you measured and press Enter; after a Yes, everything is scaled about the first point so that length becomes the typed one: the group being edited if one is open, else the selection, else the whole model (SketchUp's "Resize the model?"). The guide that measurement left is removed. |
| Dimension | N | Click two points, or click an edge away from its ends to take the whole edge; then move out and click where the dimension line goes, or type the offset + Enter. The text is the live length in the current unit. Select a dimension by its line or text; Delete removes it; Move/Rotate/Flip take it along, and an end point on moving geometry follows it. Saved in `.evc` files (`D` records). |
| Stair | K | Straight, L and U stairs with landings (Tools menu). Type the width first if you want another one (`36`, `1m`; or `36,7 1/2` with the maximum riser). Click the bottom of the first riser, then the path on the floor: every click is a corner with a landing (after the first leg the path goes straight on or turns square left or right; a short leg between two corners, under half the width, joins their landings into one long half landing, so two quick turns make a U). End on a point of the upper floor (sets the rise and makes the stair), or end with Enter or a second click on the last point and then move up and click, or type the rise. A typed length adds a leg. The rise is split into equal risers no taller than the maximum (default 7 3/4"); each flight ends with a riser onto the next landing or the upper floor, and the treads are shared over the flights by their lengths. Treads under 10" get a warning. The first leg snaps to red/green; X/Y lock it; a lone `Ctrl` puts the path on the stair's left side, middle or right side. One group per stair (e.g. `Stair 16R 7 1/8" x 10" L`) on the **Stairs** layer, with a group inside it for every flight and landing. |
| Stair Design... | | Tools > Stair Design...: a stair by numbers in a dialog. Shape (straight, L with a corner landing, U with a half landing), which way it turns, floor to floor, width, maximum riser, tread depth, risers up to the landing (or Auto: half), the gap between a U's flights, the tread size that gets a warning, and the side of the path for the drawing tool. A plan of the stair (treads, landing, UP arrow, placement point) and its layout update as you type, with warnings: treads under 10", 2 risers + 1 tread outside 24-26", narrower than 36". **Place in Model** puts it in with a click at the first riser's left corner (Left / Right turn it); **Draw with Stair Tool** keeps the width and maximum riser for drawing. Logged as `stairplace`. |
| Rectangle | R | Click one corner, click the opposite corner. |
| Circle | C | Click the center, click a point on the circle (48 segments). |
| Push/Pull | P | Click a face, move along its normal, click to commit. |
| Eraser | E | Click a line to delete it (faces it bounded go too, like SketchUp; a line between two faces in one plane joins them), or hold the button and sweep over lines. A click on a group deletes the group. A face on its own is never erased by a click (select it and press Delete). One sweep = one undo step. |
| Orbit / Pan / Zoom | O / H / Z | Camera tools: drag with the left button. Orbit + Shift pans; Zoom: drag up = closer. `Shift+Z` = Zoom Extents. While a line, move, rotate or scale is under way, `Z` locks the blue axis instead of choosing Zoom. |
| Paint | B | Pick a color in the Paint Color panel on the right (the left panel's color swatch or F8 opens it; Pick Screen Color takes a color from anywhere on the screen), then click a face or an edge to paint it. With objects selected, choosing Paint paints the whole selection at once. `Alt`+click removes the paint. |

- Line, Rectangle, Circle and Arc are in the **Draw** menu; Select, Move, Rotate and Push/Pull are in the **Edit** menu; every tool is also a button in the left panel; Delete removes the selection. Shortcut keys work wherever the tool is listed.
- Snapping: points snap to a 0.5 grid and to existing geometry, shown by a colored dot: **green** = end point,
  **cyan** = midpoint of an edge, **orange** = center (of circles, rectangles and arcs). The status bar names it.
  Start any shape from one of these points to build on existing geometry.
- To make a box one object: Select tool, double-click the box, then **Edit > Group** (Ctrl+G).
- **Edit > Group** (Ctrl+G) turns the selected parts into one object, so Select and Move treat them as one.
  Groups nest: grouping groups makes a bigger group, and **Ungroup** (Ctrl+Shift+G) removes only the outermost level. Select All is Ctrl+A. Erasing any part of a group erases the whole group.
- If you start on a vertex at height *h*, the shape is drawn on the horizontal plane at *h*.
- **Box select:** with the Select tool, drag to the right to select what is completely inside the box, drag to the left to select everything inside or touched by it (Shift adds). Groups count as one object. Core logic: `Document::selectInRect`; `View` draws the box.
- **File > Settings** (Ctrl+,) sets the length unit (m, cm, mm, ft, ft+in, in). The model is stored in meters; the unit only changes readouts, the scale bar, snap steps and the grid.
- Selected edges are drawn as thick blue lines with a white outline.
- A **scale bar** in the bottom-left corner of the view shows the current scale (a bar of a round number of units, and "1 unit = N px" at the view center).
- **Help > User Manual** (F1) opens the built-in manual in a window inside the program; its tool table is generated from the tool registry.
- Orbit: middle or right drag (or the Orbit tool, O). Pan: Shift + middle/right drag (or the Pan tool, H). Zoom: wheel, **about the mouse pointer** (the spot under the cursor stays put).
- **View > Surface transparency** is a slider (0% = solid, the default, up to 90%) to see through surfaces; **View > Opaque Surfaces** resets it.
- `Ctrl+Z` / `Ctrl+Y` undo and redo. `Esc` cancels the current gesture. `Shift+Z` (or `Ctrl+0`) zooms to extents. Axis locks use SketchUp's arrow keys too: Right = red, Left = green, Up = blue.
- **Typed values:** Line, Rectangle (`w,h`), Circle, Arc (chord, then bulge), Push/Pull, Move, Rotate, Offset, Scale, Tape Measure, Dimension (the offset) and Stair (width, leg lengths, rise) accept a typed value in the box at the bottom (units allowed: `30cm`, `5' 3"`, `2.5m`); the mouse still gives the direction. Parser: `parseLength` in `core/Units`.
- **View > Show Grid** (Ctrl+Shift+D) toggles the ground grid, which now fills the view. The status bar shows `Line     Length: 2.00 m,   mouse: Midpoint`; the colored axes keep a constant size on screen. **Edit > Delete** (Delete key) removes the selection (`Document::eraseSelected`).
- **View > Standard Views** (Ctrl+1..7: Top, Bottom, Front, Back, Left, Right, Iso) and **View > Parallel Projection** (Ctrl+Shift+P, orthographic).
- **File > Print** (Ctrl+P) renders the current view to a one-page PDF (model name above, date below) and opens it in your PDF viewer; **Save as PDF** and **Export PNG** write the same picture to a file you choose. **Edit > Hide** / **Unhide All** (Shift+H; H alone is the Pan tool, as in SketchUp) hide and show objects.
- **File > Import Image** (or drop a PNG, JPEG, BMP, GIF, WebP or TIFF on the window) puts a picture, such as a scanned house plan, flat on the ground at the origin (1 pixel = 1 cm, kept between 5 m and 60 m wide) as a selected group named after the file, and picks the Tape Measure. To scale it like in SketchUp: click both ends of a length you know on the picture, type its real length (`12' 6"`, `3.8m`) and Enter, answer Yes. Then trace over it with Line / Rectangle. The picture moves, turns and scales with its group, is undone like anything else and is saved inside the `.evc` file (its original bytes, as `IMG`/`IMD`/`FT` records; older versions open the file and show a plain rectangle). Core: `core/RefImage.h`, `Document::addImage`, `Document::scaleModel`; drawn as a texture by `Renderer`.
- **File > Save / Save As** (Ctrl+S / Ctrl+Shift+S) use the native **.evc** text format (core/Serialize.*: edges, faces, colors, nested groups, snap centers, guides). File > Open reads .evc and OBJ, and `.msk` files saved under the program's earlier name (MiniSketch); settings in `%APPDATA%\MiniSketch` / `~/.config/MiniSketch` move to the EverCad folder on first start. OBJ export/import also carries paint colors through a companion `.mtl`.

## Code layout

```
src/
  core/     The model and its algorithms. No windowing, no OpenGL, standard C++ only. Unit-tested.
    Vec3.h, Math.h   Vec3, Vec4, Mat4 (row-major), Quat
    Camera.h         orbit / pan / zoom / pick rays, in pixels
    Str.h            small string class (arg(), number(), split()) used for all user-visible text
    Input.h          Key codes, modifiers, IPoint shared by tools and view
    Document.*       Edges + faces; Operations.*, Picking.*, Shapes.*, Runs.* (pipe/duct sweeps), FillArea.*, Serialize.*, Units.*, History.h
  tools/    One class per tool, registered in BuiltinTools.cpp. Tools see a Document, never a window.
  io/       FileFormat interface and registry, .evc / OBJ / SKP formats, ImageIO (PNG and PDF writers), TextUtil
  render/   GL.h/.cpp (own OpenGL loader), Renderer (draws a Document + Overlay), Offscreen (FBO for export/print)
  app/      View (camera, tool dispatch, input, overlay text), App (menus, toolbar, status bar, dialogs),
            FileBrowser (ImGui open/save dialog), Manual*/ (built-in manual), Settings, Platform
  qt/       The program: MainWindow (menus, tool panel, status bar + value box, Qt dialogs, print preview),
            LibraryPanel (part library window),
            GLView (QOpenGLWidget: mouse/keys -> View, QPainter labels and scale bar), main.cpp
  main.cpp  GLFW + ImGui version (evercad_glfw): window, ImGui backends, main loop
third_party/  imgui/ (MIT), glfw/ (zlib)
tests/      test_core.cpp, test_io.cpp, gui_harness.cpp (whole interface, headless)
scripts/    make_manual.py (regenerates app/ManualData.cpp from the old manual text)
```

Dependencies point one way: `main → app → render → tools → core`, and `io → core`. Only `main.cpp` knows about GLFW; `App` reads its input from Dear ImGui's IO state, so the headless test drives the very same code with synthetic events.

## How it handles Windows and Linux differences

- Paths are UTF-8 strings everywhere and go through `std::filesystem::u8path`, so non-ASCII file names work on Windows.
- Settings (`settings.ini`: unit, last folder) live in `%APPDATA%\EverCad\` or `$XDG_CONFIG_HOME/EverCad/` (`~/.config/EverCad/`).
- File dialogs are drawn by the program itself (no GTK/Win32 dialogs). Printing writes a PDF and opens it with `xdg-open` / `ShellExecute`.
- High-DPI: the interface scales with the monitor's content scale; the 3D view renders at full framebuffer resolution.
- A system font with Unicode coverage (DejaVu Sans, Segoe UI) is used when found; otherwise ImGui's built-in font (ASCII only for file names).

## Adding a tool

1. Create `src/tools/MyTool.h/.cpp` deriving from `Tool`. Override `mousePress`, `mouseMove`, `keyPress`, `cancel`, `paintOverlay`, `hint`.
2. Call `m_ctx.history.record(m_ctx.doc)` right before you change the document.
3. Draw rubber-band previews by adding to the `Overlay` in `paintOverlay`.
4. Add one line to `src/tools/BuiltinTools.cpp`.

The toolbar button, menu entry, shortcut, manual table row and status hint appear automatically. CMake globs `src/tools/*.cpp`; re-run `cmake -B build` to pick up new files.

For another "click, drag, click" shape (ellipse, polygon, rounded rectangle), derive from `TwoPointShapeTool` and implement only `outline()` and `describe()`; `RectangleTool` and `CircleTool` are about ten lines each.

## Adding a file format

1. Derive from `FileFormat` in `src/io/`, implement `name`, `extensions`, `canImport`/`canExport` and `importFile`/`exportFile`.
2. Register it in `src/io/BuiltinFormats.cpp`. The Open/Export dialogs update themselves.

## Part library (cabinets, fixtures, appliances, furniture, doors)

The Library menu opens the Library window (Library > Open Library, F9): categories on the left, the parts as pictures on the right, and a search box at the top that looks through every category at once (Library > Search Parts, Ctrl+L). Library > Categories opens the window on one category. Click a part, then click in the model where its back-left corner goes (it snaps to corners, so cabinets line up); Left/Right arrow turn it by 90 degrees, Esc cancels. The window can stay open while you work. Each placed part is one group (Move, Rotate, Delete it as a whole; turn it with the Move tool's rotation grips; Ungroup to edit it).

The library that comes with the program is drawn by `cli/make_library.cpp` at build time into `<build>/library` (220 parts, US standard sizes):

| Category | Parts |
|---|---|
| Kitchen - base cabinets | base cabinet 9-42 in (drawer over door(s)), drawer base 12-36 in (3 drawers), sink base 30/33/36 in, 3 in filler. 34.5 in high, 24 in deep, 4.5 in toe kick |
| Kitchen - wall cabinets | 9-36 in wide x 30/36/42 in high, 12 in deep, bottom at 54 in; 30 x 15 in over the range, 36 x 12 x 24 in over the fridge, 3 in filler |
| Kitchen - tall cabinets | pantry 18/24/30 in wide, 84 or 90 in high |
| Kitchen - countertops | 12-120 in long, 25.5 in deep, 1.5 in thick at 34.5 in; 33/36 in with an undermount sink and faucet |
| Kitchen - appliances | refrigerator 30/36 in, range 30/36 in, dishwasher 24 in, chimney range hood 30/36 in |
| Bathroom - vanities | 24, 30, 36, 42, 48 in with a vessel sink and faucet (48 in: drawer bank + doors); 60 and 72 in with two sinks. 34 in high, 21 in deep, slate-blue shaker, white quartz top |
| Bathroom - fixtures | elongated toilet, alcove bathtubs 60 x 30 / 60 x 32 in, freestanding tub 66 in with floor filler, showers 36 x 36, 48 x 36, 60 x 32 in and a corner shower (base, glass, rain head, valve), pedestal sink |
| Bathroom - storage and accessories | mirrors 24 x 30 to 60 x 36 in (bottom 40 in up), medicine cabinet, linen tower 18 x 84 in, cabinet over the toilet, towel bars 18/24/30 in, towel ring, toilet paper holder, grab bars 24/36 in, robe hook - all at their usual mounting heights |
| HVAC and water heating | gas upflow furnace 17.5/21/24.5 in with plenum and flue, also with a cased AC coil between furnace and plenum; cased AC (evaporator) coils 17.5/21/24.5 in for 1.5-5 ton; tank water heaters 40/50 gal gas and 50/80 gal electric (pipes, T&P valve, drain); tankless water heater (wall, 48 in up); mini split heat pump wall heads 9k/12k/18k/24k BTU (top at 90 in, line-set cover) and outdoor units on a pad; central AC condensers 2-3 and 4-5 ton |
| Laundry | front-load washer and dryer, 27 in |
| Furniture - bedroom | beds twin, full, queen, king (headboard, bedding, pillows); nightstand; dresser 60 in; chest of drawers 36 in |
| Furniture - living room | sofa 84 in (fabric and leather), loveseat 60 in, armchair, coffee table 48 in, side table, media console 60 in, TVs 55/65 in, bookshelves 24-48 in wide, 36-84 in high (oak, walnut, filled with books), bookcases with cabinet doors below 36/48 x 84 and 72 x 96 in, area rugs 5 x 8 and 8 x 10 ft |
| Fireplaces and stoves | masonry fireplaces on a chimney breast to a 96 in ceiling, brick 60/72 in and stone 60/84 in (firebox with logs, stone hearth, mantel at 54 in); wall-hung electric fireplaces 50/60 in; wood stove on a hearth pad with stove pipe |
| Furniture - dining and office | desks 48/60 in with a drawer pedestal, office chair, dining tables 60 x 36 / 72 x 36 in and round 48 in, dining chair |
| Doors - interior | flush, shaker 2-panel and six-panel doors 24-36 x 80 in; double French doors 48/60/72 in (15 lites each); double shaker closet doors 48/60 in; bifold closet doors 24-72 in; barn doors for 32/36/42 in openings with track and rollers. Jambs, stops, casings both sides, hinges and levers; for a 4-1/2 in wall |
| Doors - exterior | entry doors 32/36 in (six-panel, craftsman, half lite, full lite) with lever and deadbolt; with 12 in sidelites; double six-panel 72 in; French patio doors 60/72 in; sliding patio doors 72/96 in; sectional garage doors 8, 9, 16 and 18 x 7 ft with tracks and spring tube. Sill, brick mould outside; for a 6-1/2 in wall, outside to the front |

Parts stand where they belong: a wall cabinet placed on the floor hangs at its mounting height. Snapping to a corner above the floor (another wall cabinet, a countertop) puts the part's bottom there instead. Origin convention for every part: the floor point below the back-left corner; the front faces -y (toward you in the Front view). A door's back is its jamb's back edge, flush with the back face of the wall; x = 0 is the outer edge of its left casing, 2-3/4 in left of the opening.

Your own parts: select something, then Library > Add Selection to Library (or the window's Add selection... button) saves it (name + category) into `<settings folder>/library/<category>/`, e.g. `~/.config/EverCad/library`. Any `.evc` file copied into such a folder appears too (press Refresh in the window); Library > Open My Library Folder shows it. To change the built-in parts, edit `cli/make_library.cpp` and rebuild.

## Opening .skp files

File > Open reads SketchUp files of every version, from SketchUp 3 to 2026: the classic format (up to 2020, `io/SkpLegacy.cpp`) and the ZIP-based one SketchUp writes since 2021 (`io/SkpVff.cpp`, with a small built-in ZIP/deflate reader in `io/Inflate.cpp`). Both are C++ ports of the reader in [OpenSKP](https://github.com/iamahsanmehmood/openskp) (MIT, see `THIRD_PARTY.md`); no SketchUp SDK is involved.

What comes in: every visible face (holes and concave outlines are cut into convex pieces, `core/ConvexSplit`, with no lines drawn between the pieces), every visible line that is not soft or smooth, face colors from the SketchUp materials (a textured material gives its average color), and components and groups placed where they are, as nested groups. Not imported: the textures themselves, guides, dimensions, text, scenes, hidden geometry and geometry on hidden tags. An opened .skp is saved as .evc (File > Save asks for a name).

Saving as .skp is not possible: SketchUp's file format needs template data that only Trimble's SDK can produce. Use .evc, or File > Export as OBJ for other programs.

Checked on 18 real files (SketchUp 8, 2017, 2020, 2024): the same counts of materials, definitions, faces, edges and instances as OpenSKP, and the same total placed face area and bounding box.

## Known limitations

- Faces must be convex (the renderer uses a triangle fan). Imported concave OBJ polygons will render wrongly (SketchUp faces are split into convex pieces on import).
- **No automatic face detection yet:** closed loops of lines do not become faces. Rectangles and circles create their faces directly. The hook is `Document::addFace`.
- Drawing is on horizontal planes only (ground, or the height of a snapped vertex). `DrawPlane` is already general; drawing on a tilted face needs face splitting first.
- A new shape drawn on top of an existing coplanar face overlaps it instead of splitting it, which can flicker (z-fighting).
- Push/Pull (`core/PushPull`, after IngeTrazo): the surface is swept naively (cap + one wall per outline segment; a bordered surface is consumed, a lone one stays as the bottom), then every touched plane is rebuilt from its lines: regions between the lines get a face when the faces on them, counted with their facing, do not cancel (back to back = no face). Seams the push made dissolve, lines it left with no face go, a cap landing flush keeps its outline. A push into a solid is limited to its far side; in a solid, new walls only stay where ray parity finds material behind them. Only the pushed face's group takes part. Deleting lines rebuilds the affected planes the same way (`eraseLinesRebuild`).
- Closed loops of lines become faces automatically (`autoFacesForEdge` in core/Operations) when flat and convex; no holes, no concave faces.
- No components (instances sharing one definition). Offset's band is several faces (no holes); Follow Me treats closed paths as open; guides are infinite lines only.

## Next steps that fit the structure

1. Half-edge mesh in `core/` (faces with holes, faster face detection and splitting; Push/Pull already rebuilds planes from their lines).
2. Unsaved-changes prompt on New/Open (Quit and the window close button already ask).
3. Keyboard navigation inside the ImGui menus; icons for the toolbar.
4. SketchUp textures (the readers find them but only the average color is used).
- Line tool: while a direction is locked, hover another object's point to end the line level with it.
- The 3D view is anti-aliased through its own multisampled buffer, independent of the window's settings.


## Command log and replay (for bug reports)

The two Help menu items below appear once **Command log tools** is ticked in File > Settings (off by default; the
session is recorded either way). Help > Command Log (F12) shows everything done in the session as plain text, one command per line (tool, pointer
positions, keys, typed values, menu commands, camera moves; format in `src/app/CommandLog.h`). **Copy all** / **Save...**
produce a file you can send; the last session is also written to `last_session.log` in the settings folder on a normal exit.

`evercad_replay LOG [--dump] [--save out.evc]` (built together with everything else, needs no window or GPU)
feeds such a log to the same View/Tool code and prints the resulting model (`--dump` lists every edge and face,
`--save` writes it as .evc). A `load PATH` line reads that file, so send the .evc with the log.

Help > Play Command Log... (or `evercad --play LOG`, which opens the window maximized) plays a log in the window at
a watchable pace, with a drawn pointer; Esc stops it. Besides the commands it reads `# pace MS`, `# movepace MS`,
`# wait MS` and `# caption TEXT` lines, and `pmove/pdown/pup/pdbl/ptpl X Y Z MODS` give the pointer as a model point
(meters) instead of a pixel. `evercad_house_demo OUT.log [VIEW_W VIEW_H]` writes such a log: a two-story house with
its duct plan, rehearsed and checked before it is written (`video/house_demo.log` is the one in the demo video). `evercad_farmhouse_demo OUT.log [VIEW_W VIEW_H]` does the same for a story-and-a-half farmhouse: wall outlines drawn on the ground and pulled up 8 ft, door and window holes pushed through, the stairs from Stair Design, the second floor with knee walls, and a 10/12 gable roof, front gable and dormer drawn as profiles, pulled, stood up with Rotate and moved into place (`video/farmhouse_demo.log`, `video/evercad-farmhouse-demo.mp4`). `evercad_shed_demo` frames the 12 ft shed
of `sketchup_files/model.evc` (skids, joists, floor, studs and plates made with Rectangle and Push/Pull, grouped, copied
with Move + Shift and "Nx", a door opening cut by editing inside the wall's group, rafters stood up with Rotate) and
`evercad_kitchen_demo` puts a kitchen together from the library (`video/evercad-shed-demo.mp4`,
`video/evercad-kitchen-demo.mp4`); both take `[VIEW_W VIEW_H [LIBRARY_DIR]]`. A played log's `# library CATEGORY|PART`
line opens the Library at that part and `# library hide` closes it. All of them share `cli/DemoScript.h`.


## License

EverCad is released under the MIT License (see `LICENSE`). It includes third-party code under its own
licenses (Dear ImGui, GLFW, a C++ port of OpenSKP) and uses Qt under the LGPL; see `THIRD_PARTY.md`.
