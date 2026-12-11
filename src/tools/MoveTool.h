#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Moves the selection. Click a start point (snaps to end points, midpoints and
// centers), then click where that point should go (snaps too, but never to the
// selection itself). X / Y / Z lock the direction to an axis; Esc cancels.
// If nothing is selected, the object under the first click is selected for the
// move and deselected again afterwards, like SketchUp.
class MoveTool : public Tool {
public:
    bool inProgress() const override { return m_moving; }
    using Tool::Tool;

    Str hint() const override {
        return "Move: click a start point, then the destination. X/Y/Z lock the axis, type a distance + Enter, Esc cancels. Press Shift to toggle COPY mode (the original stays); right after a copy, type 5x + Enter to make 5 copies in total. Nothing stays selected afterwards.";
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

    // After a copy: the offset between copies, so "5x" can repeat it (the last copy is still selected).
    // Nothing stays selected after a move or copy, so the last copy is remembered by index (valid only while the
    // document is still in the state right after the copy).
    bool m_canRepeat = false;
    Vec3 m_repeatDelta;
    std::vector<int> m_repEdges, m_repFaces, m_repPoints;
    unsigned long long m_repState = 0;

    SnapResult m_hover;
};
