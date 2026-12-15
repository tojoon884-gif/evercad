#pragma once

#include "core/Picking.h"
#include "tools/Tool.h"

// Dimension (N): places a linear dimension (core/Document.h, Dimension), SketchUp style:
//   * click the first point (an end point, midpoint, center, guide point, a point on a face...), then the second;
//     or click an edge away from its ends to dimension the whole edge at once;
//   * move the mouse out to where the dimension line goes and click; or type the offset (12, 30cm) and press Enter.
// The text is the live length in the current unit. The offset stays square to the measured line, in the plane (along
// red, green or blue) that faces you best. Esc steps back out.
// Direction: X / Y / Z (or Right / Left / Up arrow) at any stage make the dimension measure only the red, green or
// blue part of the distance (a horizontal run between two points at different heights, a height between two points
// that are not straight above each other); the same key again goes back to the straight distance.
// Neighbors: while the dimension line is being placed it snaps into line with other dimensions that measure the same
// direction (so a row of dimensions lines up), or to the same offset as such a dimension. Hold Shift to place freely.
class DimensionTool : public Tool {
public:
    using Tool::Tool;
    bool inProgress() const override { return m_stage != Stage::First; }

    Str hint() const override;
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

    // The offset for a cursor ray: square to a-b, in the candidate plane through a-b that faces the ray best.
    // Exposed for tests.
    static Vec3 offsetFor(const Vec3& a, const Vec3& b, const Ray& ray);
    // The same split up: the unit offset direction u and the signed distance s along it (offset = u * s). False when
    // the ray does not meet the plane.
    static bool offsetBasis(const Vec3& a, const Vec3& b, const Ray& ray, Vec3& u, float& s);

private:
    enum class Stage { First, Second, Offset };

    bool pointAt(const PointerEvent& ev, Vec3& out, SnapKind& kind) const;
    void place(const Vec3& offset);
    Dimension proto(const Vec3& b) const;  // the dimension being made, from m_a to b, with the current axis
    Vec3 measuredEnd() const;              // m_b moved onto the measured direction through m_a (the line's far end)
    void updateOffset(const PointerEvent& ev);  // m_offset from the cursor, snapped to neighbors

    Stage m_stage = Stage::First;
    Vec3 m_a, m_b;
    Vec3 m_offset;
    Vec3 m_hover;
    SnapKind m_hoverKind = SnapKind::None;
    bool m_hoverValid = false;
    int m_axis = -1;             // -1 straight distance; 0/1/2 only the x/y/z part
    int m_snapDim = -1;          // the neighboring dimension the offset snapped to, or -1
    bool m_snapSameOffset = false;  // ... to its offset distance (else into line with it)
};
