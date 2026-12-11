#pragma once

#include "core/Operations.h"
#include "tools/Inference.h"
#include "tools/Tool.h"

// Offset of lines: click a line that belongs to no face (or Ctrl+click any line): the whole chain of connected
// lines in its plane (up to a junction, or around a closed loop) is copied `distance` to the side the mouse is
// on, mitered at the corners. See core/Operations.h findEdgeChain / addOffsetChain.
//
// Offset: click a face, move the mouse in its plane and click again. A copy of the face outline
// appears `distance` away (outward or inward, mitered at the corners); see core/Operations.h
// offsetFace. Type a distance + Enter instead of the second click: it goes to the side the mouse
// is on (a negative number goes to the other side). Esc cancels.
class OffsetTool : public Tool {
public:
    bool inProgress() const override { return m_active; }
    using Tool::Tool;

    Str hint() const override {
        return "Offset: click a face, or a line (all connected lines in its plane are offset; Ctrl+click for a line that belongs to a face), move the mouse and click (or type a distance + Enter). Esc cancels.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

private:
    void apply(float dist);  // rebuild the preview from the saved model
    void commit();
    float mouseDistance(const PointerEvent& ev) const;

    bool startChain(const PointerEvent& ev, int edgeIndex);
    // Is an edge (not hidden behind a face) under the cursor that should be offset as a line?
    int lineUnderCursor(const PointerEvent& ev) const;

    int m_hover = -1;
    int m_hoverEdge = -1;         // a line under the cursor that a click would offset as a chain
    bool m_chainMode = false;
    EdgeChain m_chain;
    std::vector<Vec3> m_preview;  // chain mode: the offset points for the current distance
    bool m_active = false;
    int m_face = -1;
    Vec3 m_planePoint, m_planeNormal;
    Vec3 m_edgePoint, m_inward;  // the face edge nearest the first click, and its inward normal
    float m_dist = 0.f;               // signed, outward positive
    float m_mouseDist = 0.f;
    bool m_valid = false;             // the current preview is a real offset
    bool m_hasTyped = false;
    float m_typedLen = 0.f;
    Document m_before;
};
