#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Scale the selection about a base point (see core/Operations.h scaleSelected).
//   1. click the base point (the point that stays where it is);
//   2. click a reference point (its distance from the base is "1.0"), then move: the cursor
//      distance divided by the reference distance is the factor; click to apply.
// Or type a factor after step 1: "2" or "200%" (uniform), "2,1,1" (x, y, z). X / Y / Z lock the
// scale to one axis (stretching). Negative factors mirror. Esc cancels. If nothing is selected,
// the object under the first click is scaled, like Move.
class ScaleTool : public Tool {
public:
    bool inProgress() const override { return m_stage != Stage::Idle; }
    using Tool::Tool;

    Str hint() const override {
        return "Scale: click the base point, then a reference point, move and click. Or type a factor "
               "(2, 50%, 2,1,1) + Enter. X/Y/Z stretch one axis, Esc cancels.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

    // "2", "2x", "50%", or "sx,sy,sz". False if the text is not a factor.
    static bool parseFactor(const Str& text, Vec3& out);

private:
    enum class Stage { Idle, Base, Ref };

    Vec3 factorNow() const;
    void commit(const Vec3& factor);
    void finish();

    Stage m_stage = Stage::Idle;
    bool m_autoSelected = false;
    Vec3 m_base, m_ref, m_cursor;
    int m_axis = -1;
    bool m_hasTyped = false;
    Vec3 m_typed{1, 1, 1};
    SnapResult m_hover;
};
