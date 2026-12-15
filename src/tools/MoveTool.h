#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Moves the selection. Click a start point (snaps to end points, midpoints and
// centers), then click where that point should go (snaps too, but never to the
// selection itself). X / Y / Z lock the direction to an axis; Esc cancels.
// If nothing is selected, the object under the first click is selected for the
// move and deselected again afterwards, like SketchUp.
//
// Rotation grips (SketchUp's red "+" marks, drawn blue here): while something is selected, blue grips show on the
// face of the selection's bounding box under the cursor (on its top when the cursor is not over it). Click a grip
// and the selection turns about the line through the center of that face, square to it; move the mouse to set the
// angle (snaps to 15 degrees, Shift for a free angle) and click again, or type the angle + Enter. Esc cancels.
class MoveTool : public Tool {
public:
    bool inProgress() const override { return m_moving || m_rotating; }
    using Tool::Tool;

    Str hint() const override {
        return "Move: click a start point, then the destination. X/Y/Z lock the axis (then point at any corner, midpoint or edge to line up with it), type a distance + Enter, Esc cancels. Press Shift to toggle COPY mode (the original stays); right after a copy, type 5x + Enter to make 5 copies in total. Nothing stays selected afterwards. "
               "Rotate: with something selected, blue grips appear on the face of its box under the cursor; click one, turn (15 degree steps, Shift = free), click again or type an angle + Enter.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void cancel() override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void paintOverlay(Overlay& out) const override;

private:
    bool computeEnd(const PointerEvent& ev, Vec3& out, SnapKind& kind) const;
    Vec3 applyTyped(const Vec3& end) const;
    void commit(const Vec3& delta);
    bool parseCount(const Str& text, int& n) const;  // "5x", "5 X"
    void finish();  // leave the move state; drop a temporary selection

    bool m_moving = false;
    bool m_autoSelected = false;  // we selected the object ourselves, so we also deselect it
    Vec3 m_base, m_end;
    SnapKind m_endKind = SnapKind::None;
    bool m_copy = false;  // Shift toggles: leave the original and move a copy
    bool m_hasTyped = false;
    float m_typedLen = 0.f;
    int m_axis = -1;  // -1 free, 0 = X, 1 = Y, 2 = Z
    // Along a locked axis another object's point sets how far the move goes (its projection onto the axis):
    mutable bool m_hasRef = false;
    mutable Vec3 m_refPoint;
    mutable SnapKind m_refKind = SnapKind::None;

    // After a copy: the offset between copies, so "5x" can repeat it (the last copy is still selected).
    // Nothing stays selected after a move or copy, so the last copy is remembered by index (valid only while the
    // document is still in the state right after the copy).
    bool m_canRepeat = false;
    Vec3 m_repeatDelta;
    std::vector<int> m_repEdges, m_repFaces, m_repPoints;
    unsigned long long m_repState = 0;

    SnapResult m_hover;

    // ---- rotation grips
    struct GripFace {
        int axis = 2;          // the face is square to this axis (0 = x, 1 = y, 2 = z)
        bool high = true;      // on the high side of the box along that axis
    };
    bool gripFaceGeometry(const GripFace& gf, Vec3& center, Vec3& normal, Vec3 grips[4], Vec3& u, Vec3& v) const;
    int gripUnderCursor(const PointerEvent& ev, const GripFace& gf) const;  // -1 none
    bool faceUnderCursor(const Ray& ray, GripFace& out) const;              // the box face the ray enters, if any
    void updateGripHover(const PointerEvent& ev);
    float rotationAngleTo(const Ray& ray, bool freeAngle, bool& ok) const;
    void commitRotation(float degrees);
    void finishRotation();

    GripFace m_gripFace;      // the face whose grips are shown
    int m_hoverGrip = -1;     // grip under the cursor, or -1
    float m_gripPx = 0.f;     // world units per pixel near the selection (for the size of the grip crosses)
    bool m_rotating = false;
    Vec3 m_rotPivot, m_rotAxis{0, 0, 1}, m_rotRef;  // center of the turn, unit axis, grip clicked (zero angle)
    float m_rotAngle = 0.f;                          // degrees
    bool m_rotTyped = false;
    float m_rotTypedAngle = 0.f;
};
