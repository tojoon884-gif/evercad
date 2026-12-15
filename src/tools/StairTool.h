#pragma once

#include "core/Picking.h"
#include "core/Stairs.h"
#include "tools/Tool.h"

// Stair (Tools > Stair, key K): straight, L and U stairs with landings, figured like on site (core/Stairs.h).
//   * Before the first click the value box asks for the width, optionally with the maximum riser: 36, 1m, or
//     36,7 1/2 (a bare number is in the model's unit). Both are kept for the next stair (ToolContext::stairs).
//   * Click the bottom of the first riser, then click the path on the floor: every click is a corner, and a landing
//     goes there. After the first leg the path only goes straight on or turns square left or right. A short leg
//     between two corners (under half the width) becomes part of one long landing: two quick turns make a U.
//   * End the path with a click on a point of the upper floor (it sets the rise too, and the stair is made), or with
//     Enter or a second click on the last point; then move up and click, or type the rise.
//   * A typed length + Enter adds a leg that long, the way the mouse points.
//   * The first leg snaps to red and green; X or Right locks red, Y or Left locks green.
//   * Ctrl (on its own) moves the path to the stair's other side or its middle: the path can follow a wall.
// The stair is one group named after its layout, on the "Stairs" layer; with landings, every flight and landing is a
// group inside it.
class StairTool : public Tool {
public:
    explicit StairTool(ToolContext& ctx);
    bool inProgress() const override { return m_stage != Stage::Base; }

    Str hint() const override;
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

private:
    enum class Stage { Base, Path, Rise };

    bool pointAt(const PointerEvent& ev, Vec3& out, SnapKind& kind) const;
    void track(const PointerEvent& ev);  // updates the preview from the pointer for the current stage
    StairSpec spec(bool withNext) const; // the stair as previewed now (withNext: the leg to the pointer included)
    Vec3 nextDir(const Vec3& towards) const;  // the allowed direction closest to `towards`
    void addPoint(const Vec3& p);
    void finishPath();
    bool build();
    void reset();
    Str layoutText() const;
    bool parseSettings(const Str& text, bool apply);

    Stage m_stage = Stage::Base;
    std::vector<Vec3> m_pts;  // the clicked path so far (the first point is the base)
    Vec3 m_next;              // Path stage: the point the pointer proposes
    bool m_hasNext = false;
    Vec3 m_dir{1, 0, 0};      // direction of the proposed leg
    float m_rise = 0.f;
    bool m_topSnapped = false;  // Path stage: the pointer is on a point above the base (ends the path, sets the rise)
    int m_axis = -1;            // first leg: 0 red, 1 green lock
    int m_inferred = -1;        // first leg: snapped to red / green by itself
    Vec3 m_hover;
    SnapKind m_hoverKind = SnapKind::None;
    bool m_hoverValid = false;
};

// Shared with the Stair Design dialog and View::placeStair.
Color stairColor();
std::string stairName(const StairPlan& plan);  // "Stair 16R 7 1/8" x 11" L"
// A few lines describing a designed stair for the dialog: the layout, the landing, the footprint, then warnings
// (treads under `minTread`, a step outside the comfortable 2 risers + 1 tread = 24 to 26 in, a stair under 36 in
// wide). An unbuildable design gives its error.
std::vector<std::string> stairDesignSummary(const StairDesign& d, const StairDesignInfo& info, float minTread,
                                            std::vector<std::string>* warnings = nullptr);
