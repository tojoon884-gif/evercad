#pragma once

#include "core/Picking.h"
#include "tools/Tool.h"

#include <vector>

// Click an edge or face to select it (a face also selects its outline; a member
// of a group selects the whole group). Each double-click grows the selection by the
// faces touching it (first those next to the clicked one, then the next ones, and so on). Dragging draws a box (see wantsBoxSelect):
// to the right selects what is completely inside, to the left what is inside or touched. Shift+click adds to or
// removes from the selection; clicking empty space clears it.
// Selection changes are not undoable.
class SelectTool : public Tool {
public:
    using Tool::Tool;

    Str hint() const override {
        return "Select: click a face or edge (click again on the same spot for the next object under it), double-click to select everything connected to it. Drag a box to the right "
               "to select what is inside it, to the left for everything it touches. Shift adds. Double-click inside an area that lines enclose (in one plane) to make a surface of it.";
    }
    bool wantsBoxSelect() const override { return true; }
    void mousePress(const PointerEvent& ev) override;
    void mouseDoubleClick(const PointerEvent& ev) override;
    void mouseTripleClick(const PointerEvent& ev) override;  // everything connected to what is under the cursor
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override {
        m_hover = {};
        m_hoverFaces.clear();
        m_haveLast = false;
    }
    void paintOverlay(Overlay& out) const override;

private:
    // Everything a click here could select, smallest first: a line, then the faces under the cursor by
    // area (a rectangle drawn on a box top before the top itself). Clicking the same spot again
    // picks the next one, and wraps around after the last.
    Pick choose(const PointerEvent& ev, bool commit);
    bool m_haveLast = false;
    IPoint m_lastPos;
    std::vector<int> m_lastSig;
    int m_lastIdx = 0;

    Pick m_hover;
    std::vector<int> m_hoverFaces;  // the whole surface under the cursor (all pieces highlighted together)
    // A click on a face inside a grown selection might be the first half of the next double-click, so
    // it must not collapse the selection yet. It collapses on the next mouse move once the
    // double-click time has passed.
    bool m_pending = false;
    int m_solidFace = -1;  // the face whose solid the last triple-click selected alone (again: everything connected)
    Pick m_pendingPick;
    ElapsedTimer m_clock;
};
