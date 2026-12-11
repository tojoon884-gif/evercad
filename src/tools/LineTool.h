#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Click to start, click to place a segment; the next segment starts where the
// last ended (chained, like SketchUp). Esc ends the chain.
// While drawing, X / Y / Z (or Right / Left / Up) lock the direction to that axis (press again to unlock).
// Tapping Shift freezes the current direction, whatever it is; tapping Shift again releases it.
// Without a lock the line snaps by itself to the red / green / blue axis direction when the cursor is near it.
class LineTool : public Tool {
public:
    bool inProgress() const override { return m_drawing; }
    using Tool::Tool;

    Str hint() const override;
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

private:
    Vec3 applyTyped(const Vec3& end) const;
    void commitSegment(const Vec3& end);
    bool computeEnd(const PointerEvent& ev, Vec3& out, SnapKind& kind) const;

    bool m_drawing = false;
    Vec3 m_start, m_end;
    SnapKind m_endKind = SnapKind::None;
    int m_axis = -1;  // -1 free, 0 = X, 1 = Y, 2 = Z (locked by the user)
    bool m_dirLocked = false;  // Shift tap: the current direction is frozen
    Vec3 m_lockDir;
    // With a locked direction another object's point can set the length (its projection onto the line):
    mutable bool m_hasRef = false;
    mutable Vec3 m_refPoint;
    mutable SnapKind m_refKind = SnapKind::None;
    mutable int m_inferred = -1;  // axis the free direction snapped to by itself (shown in its color)

    bool m_hasTyped = false;  // a length was typed in the value box
    float m_typedLen = 0.f;

    SnapResult m_hover;  // snap preview before the first click
};
