#pragma once

#include "core/Picking.h"
#include "tools/Tool.h"

// Paint bucket. Click a face or an edge to give it the current paint color
// (ToolContext::paintColor, chosen with the toolbar's color button).
// A click on a face paints the whole surface: every connected face in the same plane (Ctrl + click: only that face).
// Alt + click removes the paint again. The hover preview shows the new color.
// Choosing the tool while something is selected paints the selection at once (View::paintSelection).
class PaintTool : public Tool {
public:
    using Tool::Tool;

    Str hint() const override {
        return "Paint: click a face or edge to color it (or select objects first, then choose Paint to color them all). Alt+click removes paint.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override { m_hover = {}; m_hoverFaces.clear(); }
    void paintOverlay(Overlay& out) const override;

private:
    Pick m_hover;
    std::vector<int> m_hoverFaces;  // faces the next click would paint (the whole connected surface)
};
