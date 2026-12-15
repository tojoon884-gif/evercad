#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

#include <functional>
#include <string>

// Places a library part (a whole model, e.g. a kitchen cabinet) into the document as one group.
//
// The part's origin (the floor point below its back-left corner, see cli/make_library.cpp) follows the cursor and
// snaps like everything else; a click inserts the part there. Left / Right arrow turn it by 90 degrees. Height: a
// part keeps the height it was drawn at (a wall cabinet hangs 54" up) when placed on the floor or on a face; when
// the cursor snaps to a corner, midpoint or center above the floor, the part's bottom goes to that point (a wall
// cabinet next to another one, a microwave on a counter).
//
// Not in the tool registry: View::startPlacing creates it with the part, and switches back to Select after the click
// (onPlaced).
class PlaceTool : public Tool {
public:
    PlaceTool(ToolContext& ctx, Document part, std::string name, std::function<void()> onPlaced);
    // Edit > Paste: the copied things go in as they were (groups stay groups, loose stays loose, into the group
    // being edited), not wrapped in a new group; no turning.
    void setPasteMode(bool on) { m_paste = on; }
    // The placed group goes on this layer (made when first needed); empty = Layer 0.
    void setLayerName(std::string name) { m_layer = std::move(name); }

    Str hint() const override;
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void keyPress(int key) override;
    void cancel() override { m_valid = false; }
    void paintOverlay(Overlay& out) const override;

private:
    bool target(const PointerEvent& ev, Vec3& offset, SnapKind& kind) const;

    Document m_part;
    std::string m_name;
    std::function<void()> m_onPlaced;
    float m_minZ = 0.f;
    int m_turns = 0;
    bool m_paste = false;
    std::string m_layer;
    bool m_valid = false;
    Vec3 m_offset;
    SnapKind m_kind = SnapKind::None;
};
