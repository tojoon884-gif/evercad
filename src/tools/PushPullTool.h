#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Click a face, move the mouse along its normal, click again to commit.
class PushPullTool : public Tool {
public:
    bool inProgress() const override { return m_pulling; }
    using Tool::Tool;

    Str hint() const override { return "Push/Pull: click a face, move the mouse, click again. The distance snaps to other objects and guides under the cursor; or type a distance + Enter. Esc cancels."; }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void paintOverlay(Overlay& out) const override;

private:
    void apply(float dist);  // rebuild the preview from the saved model
    // A typed distance goes the way the mouse was pulling, as in SketchUp (negative: the other way).
    float typedToDist(float typed) const { return m_mouseDist < 0.f ? -typed : typed; }
    void commit();

    bool m_hasTyped = false;
    bool m_hasRef = false;           // the distance is taken from another object / a guide
    Vec3 m_refPoint;            // ... this spot (shown as a marker)
    SnapKind m_refKind = SnapKind::None;
    Str m_refText;
    int m_hover = -1;
    std::vector<int> m_hoverFaces;  // idle: the whole soft surface under the cursor (all pulled together)
    std::vector<int> m_faces;       // pulling: the faces of the surface, indices into m_before

    bool m_pulling = false;
    int m_face = -1;
    Vec3 m_origin, m_normal;
    float m_t0 = 0.f;
    float m_dist = 0.f;
    float m_mouseDist = 0.f;  // the last distance from the mouse: its sign is the direction of a typed distance
    Document m_before;  // model as it was before the gesture; restored on cancel
};
