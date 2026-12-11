#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Rotates the selection about an axis line. Two ways to define the axis:
//   * Default, two points: click the first point (the pivot), click a second
//     point; the line through them is the axis. Both clicks snap to end points,
//     midpoints and centers, so an edge or a center line can be the axis.
//   * World axis: press X, Y or Z (before the reference click) to use that axis
//     through the pivot; press the same key again to go back to two points.
// Then click a reference direction (the zero angle), then click the new angle.
// The angle snaps to 5 degrees; hold Shift for a free angle. The angle is shown
// next to the cursor while turning.
// Exact angle: once the axis is set, type a number (degrees, counter-clockwise
// positive) in the value box at the bottom. The preview follows it, and either
// Enter or the next mouse click rotates by exactly that angle (no reference
// click needed). Clear the box to go back to the mouse.
// If nothing is selected, the object under the first click is rotated and
// deselected afterwards, like the Move tool.
class RotateTool : public Tool {
public:
    bool inProgress() const override { return m_stage != Stage::Idle; }
    using Tool::Tool;

    Str hint() const override {
        return "Rotate: click two points for the axis line (or press X/Y/Z), then a reference direction, "
               "then the new angle. Or type an exact angle and press Enter. Shift = free angle.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

private:
    // Idle -> (pivot clicked) AxisEnd [two-point mode only] -> Ref -> Angle -> commit.
    enum class Stage { Idle, AxisEnd, Ref, Angle };

    // `out` is the point on the rotation plane; `marker` is where to draw the snap marker.
    bool cursorOnRotationPlane(const PointerEvent& ev, Vec3& out, Vec3& marker, SnapKind& kind) const;
    float angleTo(const Vec3& cursor, bool freeAngle) const;
    void setWorldAxis(int axis);  // 0..2 = X..Z, -1 = two-point mode
    void setStage(Stage s);       // also turns the angle value box on (Ref, Angle) or off
    void commit(float degrees);   // record undo, rotate the selection, finish
    bool showsPreview() const { return m_stage == Stage::Angle || (m_stage == Stage::Ref && m_hasTyped); }
    Vec4 axisColor() const;
    void finish();

    Stage m_stage = Stage::Idle;
    int m_mode = -1;  // -1 = two points (default), 0 = X, 1 = Y, 2 = Z. Kept between uses.
    Vec3 m_pivot;        // first axis point; also the center of the turn
    Vec3 m_axisEnd;      // second axis point (two-point mode)
    Vec3 m_axis{0, 0, 1};  // unit axis direction, valid from Stage::Ref on
    Vec3 m_ref;          // reference point on the rotation plane (zero angle)
    Vec3 m_cursor;       // cursor, projected onto the rotation plane (or the free point while picking the axis)
    Vec3 m_marker;       // where to draw the snap marker for the cursor
    SnapKind m_cursorKind = SnapKind::None;
    float m_angle = 0.f;           // degrees, signed, right-handed about m_axis
    bool m_hasTyped = false;       // a valid number is in the value box: it overrides the mouse
    float m_typedAngle = 0.f;
    bool m_autoSelected = false;   // we selected the object ourselves, so we also deselect it

    SnapResult m_hover;
};
