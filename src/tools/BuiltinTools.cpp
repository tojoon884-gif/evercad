#include "tools/ArcTool.h"
#include "tools/DimensionTool.h"
#include "tools/EraserTool.h"
#include "tools/NavigationTools.h"
#include "tools/FollowMeTool.h"
#include "tools/OffsetTool.h"
#include "tools/ScaleTool.h"
#include "tools/LineTool.h"
#include "tools/MoveTool.h"
#include "tools/PaintTool.h"
#include "tools/PushPullTool.h"
#include "tools/RotateTool.h"
#include "tools/RunTools.h"
#include "tools/TapeMeasureTool.h"
#include "tools/SelectTool.h"
#include "tools/StairTool.h"
#include "tools/ShapeTools.h"
#include "tools/ToolRegistry.h"

namespace {
template <class T>
ToolInfo entry(const char* id, const char* name, int key, const char* menu = "") {
    return {id, name, key, [](ToolContext& ctx) { return std::make_unique<T>(ctx); }, menu};
}
}  // namespace

// The one place tools are listed. Order here = order in its menu or the toolbar.
// The last argument names the menu-bar menu (created automatically); leave it
// out to get a toolbar button instead.
void registerBuiltinTools(ToolRegistry& r) {
    r.add(entry<LineTool>("line", "Line", Key::L, "Draw"));
    r.add(entry<RectangleTool>("rectangle", "Rectangle", Key::R, "Draw"));
    r.add(entry<CircleTool>("circle", "Circle", Key::C, "Draw"));
    r.add(entry<ArcTool>("arc", "Arc", Key::A, "Draw"));
    r.add(entry<PipeTool>("pipe", "Pipe", Key::I, "Draw"));  // plumbing runs with elbows (tools/RunTools.h)
    r.add(entry<DuctTool>("duct", "Duct", Key::D, "Draw"));  // HVAC duct runs
    r.add(entry<SelectTool>("select", "Select", Key::Space, "Edit"));
    r.add(entry<MoveTool>("move", "Move", Key::M, "Edit"));
    r.add(entry<RotateTool>("rotate", "Rotate", Key::Q, "Edit"));
    r.add(entry<ScaleTool>("scale", "Scale", Key::S, "Edit"));
    r.add(entry<PushPullTool>("pushpull", "Push/Pull", Key::P, "Edit"));
    r.add(entry<OffsetTool>("offset", "Offset", Key::F, "Edit"));
    r.add(entry<FollowMeTool>("followme", "Follow Me", Key::W, "Edit"));
    r.add(entry<PaintTool>("paint", "Paint", Key::B));  // B for bucket, like SketchUp
    r.add(entry<EraserTool>("eraser", "Eraser", Key::E, "Edit"));
    r.add(entry<TapeMeasureTool>("tape", "Tape Measure", Key::T, "Tools"));  // measures; leaves guide points
    r.add(entry<DimensionTool>("dimension", "Dimension", Key::N, "Tools"));  // linear dimensions (tools/DimensionTool.h)
    r.add(entry<StairTool>("stair", "Stair", Key::K, "Tools"));  // straight stairs laid out to code (tools/StairTool.h)
    // Camera tools, SketchUp's letters. The View moves the camera while one of them is chosen.
    r.add(entry<OrbitTool>("orbit", "Orbit", Key::O, "Camera"));
    r.add(entry<PanTool>("pan", "Pan", Key::H, "Camera"));
    r.add(entry<ZoomTool>("zoom", "Zoom", Key::Z, "Camera"));
}
