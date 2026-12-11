#pragma once

#include "tools/Tool.h"

// Orbit (O), Pan (H) and Zoom (Z) as tools, like SketchUp's camera tools: with one of them chosen, dragging with the
// left button moves the camera. The camera belongs to the View, so the View does the moving (View::mouseDown/Move/
// Up check the tool id); these classes only give the hint text and a place in the menus and toolbar.
// The middle button and the wheel navigate with any tool.
class OrbitTool : public Tool {
public:
    using Tool::Tool;
    Str hint() const override { return "Orbit: drag to turn the view around the model (Shift+drag pans)."; }
};

class PanTool : public Tool {
public:
    using Tool::Tool;
    Str hint() const override { return "Pan: drag to slide the view."; }
};

class ZoomTool : public Tool {
public:
    using Tool::Tool;
    Str hint() const override { return "Zoom: drag up to zoom in, down to zoom out (Shift+Z: Zoom Extents)."; }
};
