#pragma once

#include "core/Shapes.h"
#include "tools/Inference.h"
#include "tools/Tool.h"

#include <vector>

// Two-point arc, like SketchUp's: click the start, click the end (the chord),
// then move sideways to set how far the arc bulges and click to commit.
// The arc is added as edges only (no face). Esc cancels.
class ArcTool : public Tool {
public:
    bool inProgress() const override { return m_stage != Stage::Idle; }
    using Tool::Tool;

    Str hint() const override {
        return "Arc: click the start, click the end, then move sideways to set the bulge and click. Lengths can be typed. X/Y/Z or arrow keys pick the plane; clicking on a face draws on it; tap Shift to draw on a surface from its edge (again for the next surface).";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void paintOverlay(Overlay& out) const override;

private:
    enum class Stage { Idle, Start, Chord };  // Idle: nothing; Start: have p0; Chord: have p0 and p1

    int surfaceMode(const PointerEvent& ev) const {
        return (m_onSurface == 0 && ev.modifiers.testFlag(Mod::Shift)) ? 1 : m_onSurface;
    }
    void beginChord();
    void commitArc();
    SnapResult snap(const PointerEvent& ev) const;
    void updateBulge(const Vec3& cursor);
    std::vector<Vec3> currentArc(Vec3* center = nullptr) const;

    int m_onSurface = 0;  // Shift taps: 0 off; each tap picks the next surface at an edge
    int m_hoverFace = -1;   // surface mode: the face that the next click would draw on
    int m_hoverCount = 0;   // ... and how many surfaces there are at the cursor  // Shift tapped: start on the surface under the cursor
    int m_lockAxis = -1;  // plane perpendicular to X / Y / Z, -1 automatic
    Stage m_stage = Stage::Idle;
    DrawPlane m_plane;
    Vec3 m_p0, m_p1;
    float m_bulge = 0.f;
    bool m_hasTyped = false;  // a chord length (Start) or bulge (Chord) was typed
    float m_typedVal = 0.f;
    Vec3 m_mouseP1;      // chord end under the cursor (the typed length only sets its distance)
    float m_mouseBulge = 0.f;
    SnapKind m_endKind = SnapKind::None;
    SnapResult m_hover;
    void retarget(const PointerEvent& ev);
    DrawPlane m_hoverPlane;
    float m_hoverLen = 0.f;
};
