#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Rotates the selection about an axis line. Two ways to define the axis:
//   * Default, two points: click the first point (the pivot), click a second
//     point; the line through them is the axis. Both clicks snap to end points,
//     midpoints and centers, so an edge or a center line can be the axis.
//   * Axis key: press X, Y or Z (before the reference click). If the selection is
//     turned off the world axes (a 2x4 lying at an angle), the first press uses the
//     selection's own (local) axis closest to that world axis, through the pivot;
//     the second press the world axis; the third goes back to two points. A
//     selection square to the world skips the local step.
//   * Surface: click on a surface (or a point along its edge, not a corner) to turn about that
//     surface's normal through the clicked point: the surface's own axis. A
//     protractor is drawn on the surface under the cursor before the click, so it
//     is clear where the rotation point is and which way it turns.
// Then click a reference direction (the zero angle), then click the new angle.
// The reference snaps to 15 degree steps from the protractor's zero line, which
// runs along the surface's longest edge (or the object's own axis), so it lines
// up with the object; a snap point or Shift overrides that.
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
        return "Rotate: click a surface to turn about its own axis, or two points for the axis line "
               "(or press X/Y/Z: local axis, again for world), then a reference direction, "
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
    // Snaps a reference point (on the rotation plane) to 15 degree steps from m_zero.
    Vec3 snapReference(const Vec3& p) const;
    // Protractor size: ~50 pixels on screen at `at`.
    static float screenRadius(const PointerEvent& ev, const Vec3& at);
    void setWorldAxis(int axis);  // 0..2 = X..Z, -1 = two-point mode
    // Sets m_axis from m_mode / m_local: the selection's local axis if asked for and it has one, else the world
    // axis. Returns true if a local axis was used.
    bool applyAxisMode();
    Str axisLabel() const;  // "local X (red)" / "X (red)" for the status bar
    void setStage(Stage s);       // also turns the angle value box on (Ref, Angle) or off
    void commit(float degrees);   // record undo, rotate the selection, finish
    bool showsPreview() const { return m_stage == Stage::Angle || (m_stage == Stage::Ref && m_hasTyped); }
    Vec4 axisColor() const;
    void finish();

    Stage m_stage = Stage::Idle;
    int m_mode = -1;  // -1 = two points (default), 0 = X, 1 = Y, 2 = Z. Kept between uses.
    bool m_local = true;      // with m_mode >= 0: prefer the selection's own axis over the world axis
    bool m_usingLocal = false;  // the current m_axis is a local axis (set by applyAxisMode)
    int m_face = -1;            // the axis is this surface's normal (picked with the pivot click); -1 = not
    Vec3 m_zero{1, 0, 0};       // protractor zero line: unit, square to m_axis
    float m_radius = 0.5f;      // protractor radius in world units (kept ~50 px on screen)

    // Before the first click: the protractor the click would give, drawn under the cursor.
    bool m_hoverProtractor = false;
    int m_hoverFace = -1;
    Vec3 m_hoverAxis{0, 0, 1};
    Vec3 m_hoverZero{1, 0, 0};
    float m_hoverRadius = 0.5f;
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
