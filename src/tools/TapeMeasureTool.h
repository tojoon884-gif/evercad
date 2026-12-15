#pragma once

#include "core/Picking.h"
#include "tools/Tool.h"

// Tape Measure (T): measures the distance between two points and, in guide mode (on by default, a "+" by the
// cursor), leaves a guide point at the second one, SketchUp style:
//   * click a start point (vertex, midpoint, center, a point on an edge or guide, or the ground), move, click again:
//     a guide point there plus a dashed guide line from the start to it;
//   * or, after the first click, type a distance (5, 50cm, 1/2", 3') and press Enter: the point lands that far
//     along the cursor's direction (X/Y/Z lock the direction to an axis);
//   * a second click on the start point, or on the same edge the start lies on, or typing 0, marks the point
//     alone, with no dashed line.
// Resize (SketchUp's way to scale an imported plan): after the second click, type the real length of what was
// measured (5m, 12' 6") and press Enter. After a yes to the question, everything is scaled about the first point
// so the measured length becomes the typed one: the group being edited if one is open, else the selection if there
// is one (an imported picture is selected right after File > Import Image), else the whole model.
// Tap Shift while measuring to freeze the current direction; tap it again to release it.
// Ctrl (pressed and released on its own) switches guide mode off and on; with it off the tool only measures.
// The measurement (line, length, dx/dy/dz in the status bar) stays on screen until the next click or Esc.
class TapeMeasureTool : public Tool {
public:
    using Tool::Tool;
    bool inProgress() const override { return m_stage == Stage::Measuring; }

    Str hint() const override;
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

private:
    enum class Stage { Idle, Measuring, Done };

    bool pointAt(const PointerEvent& ev, float planeZ, Vec3& out, SnapKind& kind) const;
    Vec3 endFor(const Vec3& cursor) const;  // axis lock and typed distance applied
    void finish(const Vec3& end, SnapKind kind);
    int edgeThrough(const Vec3& p) const;   // an edge the point lies on, or -1
    Str describe() const;
    bool resize(float wanted);  // after a finished measurement: scale so it becomes `wanted` long

    Stage m_stage = Stage::Idle;
    bool m_guideMode = true;
    bool m_placed = false;    // the finished measurement left a guide (then only its length label is drawn over it)
    size_t m_guidesBefore = 0, m_pointsBefore = 0;  // guide lines / points before that guide (a resize removes it)
    Vec3 m_a, m_b;
    SnapKind m_kindA = SnapKind::None;
    SnapKind m_kindB = SnapKind::None;
    int m_axis = -1;          // X/Y/Z lock while measuring
    bool m_dirLocked = false; // Shift tap freezes the current direction
    Vec3 m_lockDir;
    bool m_hasTyped = false;
    float m_typedLen = 0.f;

    Vec3 m_hover;
    SnapKind m_hoverKind = SnapKind::None;
    bool m_hoverValid = false;
};
