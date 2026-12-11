#pragma once

#include "core/Picking.h"
#include "tools/Tool.h"

// Eraser (E), as in SketchUp: click a line to delete it (faces that lose their border go with it, the plane is
// rebuilt from the lines that are left), or hold the button and sweep over lines to delete each one the cursor
// touches. A click on a group deletes the whole group. A face is never deleted on its own (select it and press Delete
// for that): it goes when the lines around it go.
// One press-drag-release is one undo step.
class EraserTool : public Tool {
public:
    using Tool::Tool;

    Str hint() const override {
        return "Eraser: click a line to delete it, or hold the button and sweep over lines. A click on a group deletes "
               "the group.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseRelease(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override {
        m_down = false;
        m_recorded = false;
        m_hover = {};
    }
    bool inProgress() const override { return m_down; }
    void paintOverlay(Overlay& out) const override;

private:
    Pick target(const PointerEvent& ev) const;
    bool eraseAt(const PointerEvent& ev, bool facesToo);  // true if something was deleted
    bool m_down = false;
    bool m_recorded = false;  // history recorded for this sweep
    int m_erased = 0;
    Pick m_hover;
};
