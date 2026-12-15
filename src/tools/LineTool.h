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

protected:
    // Called for each segment the user places (history already recorded). The Line tool adds the edge and any
    // surface it closes; the Pipe and Duct tools (RunTools.h) grow their run instead.
    virtual void addSegment(const Vec3& a, const Vec3& b);
    // False refuses a segment before anything changes (the tool explains why in the status bar).
    virtual bool segmentAllowed(const Vec3& /*a*/, const Vec3& /*b*/) { return true; }

    Vec3 applyTyped(const Vec3& end) const;
    Vec3 onLock(const Vec3& end) const;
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
    // Edge inferences (SketchUp's magenta lines): directions square to / along the edges through the start point,
    // worked out once per segment, and which kind the free direction snapped to (0 none, 1 perpendicular to an
    // edge, 2 parallel to an edge).
    std::vector<EdgeInference> m_edgeDirs;
    mutable int m_inferKind = 0;
    void startSegmentAt(const Vec3& p);

    bool m_hasTyped = false;  // a length was typed in the value box
    float m_typedLen = 0.f;

    SnapResult m_hover;  // snap preview before the first click
    // The last mouse position: an axis key pressed without moving the mouse places the end on the axis where the
    // pointer is (the nearest point of the axis to it), as a mouse move would.
    PointerEvent m_lastMove;
    bool m_hasLastMove = false;
};
