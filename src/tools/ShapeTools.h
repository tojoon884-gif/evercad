#pragma once

#include "core/Shapes.h"
#include "tools/Inference.h"
#include "tools/Tool.h"

#include <vector>

// Base for "click, drag out, click" shapes drawn on a horizontal plane.
// The first click picks the plane height (ground, or the height of a snapped
// vertex); the second click commits. Subclasses only describe the outline, so
// an ellipse, polygon or rounded rectangle is a few lines each.
class TwoPointShapeTool : public Tool {
public:
    bool inProgress() const override { return m_active; }
    using Tool::Tool;

    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override;
    void keyPress(int key) override;
    void paintOverlay(Overlay& out) const override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;

protected:
    // Typed size -> end point (the mouse end says which quadrant / direction to use).
    // Return false if the text is not a valid size for this shape.
    virtual bool endFromText(const Str& /*text*/, const DrawPlane& /*plane*/, const Vec3& /*start*/,
                             const Vec3& /*mouseEnd*/, Vec3& /*out*/) const {
        return false;
    }
    virtual Str valueLabel() const { return "Size"; }

    // Counter-clockwise outline for the current drag; empty if degenerate.
    virtual std::vector<Vec3> outline(const DrawPlane& plane, const Vec3& start,
                                           const Vec3& end) const = 0;
    virtual Str describe(const DrawPlane& plane, const Vec3& start, const Vec3& end) const = 0;
    // The shape's center, if it has one worth snapping to later. Stored on the face.
    virtual bool centerOf(const Vec3& /*start*/, const Vec3& /*end*/, Vec3& /*out*/) const {
        return false;
    }

private:
    // Shift taps so far, or 1 while Shift is held down at the click / mouse move.
    int surfaceMode(const PointerEvent& ev) const {
        return (m_onSurface == 0 && ev.modifiers.testFlag(Mod::Shift)) ? 1 : m_onSurface;
    }
    void updateEnd(const PointerEvent& ev);
    void retarget(const PointerEvent& ev);  // follow the surface under the cursor while drawing
    void finishShape();

    Vec3 m_mouseEnd;  // where the cursor snapped, before any typed size is applied
    Str m_typed;       // text in the value box ("" = follow the mouse)

    int m_onSurface = 0;  // Shift taps: 0 off; each tap picks the next surface at an edge
    int m_hoverFace = -1;   // surface mode: the face that the next click would draw on
    int m_hoverCount = 0;   // ... and how many surfaces there are at the cursor  // Shift tapped: the next start click draws on the surface under the cursor
    int m_lockAxis = -1;  // -1 automatic; 0/1/2 = plane perpendicular to X / Y / Z
    bool m_active = false;
    Vec3 m_start, m_end;
    DrawPlane m_plane;
    SnapKind m_endKind = SnapKind::None;
    SnapResult m_hover;
    int m_activeFace = -1;  // the surface the shape is being drawn on (highlighted)
    DrawPlane m_hoverPlane;  // the plane (surface with its axes) a click here would start on
    float m_hoverLen = 0.f;  // world length of the axes marker (about 40 px)
};

class RectangleTool : public TwoPointShapeTool {
public:
    using TwoPointShapeTool::TwoPointShapeTool;
    Str hint() const override { return "Rectangle: click one corner, then the opposite corner (or type width, height). X/Y/Z or arrow keys pick the plane; clicking on a face draws on it; tap Shift to draw on a surface from its edge (again for the next surface)."; }

protected:
    std::vector<Vec3> outline(const DrawPlane& plane, const Vec3& start,
                                   const Vec3& end) const override;
    Str describe(const DrawPlane& plane, const Vec3& start, const Vec3& end) const override;
    bool centerOf(const Vec3& start, const Vec3& end, Vec3& out) const override;
    bool endFromText(const Str& text, const DrawPlane& plane, const Vec3& start,
                     const Vec3& mouseEnd, Vec3& out) const override;
    Str valueLabel() const override { return "Width, height"; }
};

class CircleTool : public TwoPointShapeTool {
public:
    using TwoPointShapeTool::TwoPointShapeTool;
    Str hint() const override { return "Circle: click the center, then a point on the circle (or type the radius). X/Y/Z or arrow keys pick the plane; clicking on a face draws on it; tap Shift to draw on a surface from its edge (again for the next surface)."; }

protected:
    std::vector<Vec3> outline(const DrawPlane& plane, const Vec3& start,
                                   const Vec3& end) const override;
    Str describe(const DrawPlane& plane, const Vec3& start, const Vec3& end) const override;
    bool centerOf(const Vec3& start, const Vec3& end, Vec3& out) const override;
    bool endFromText(const Str& text, const DrawPlane& plane, const Vec3& start,
                     const Vec3& mouseEnd, Vec3& out) const override;
    Str valueLabel() const override { return "Radius"; }
};
