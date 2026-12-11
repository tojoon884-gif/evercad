#pragma once

#include "tools/Inference.h"
#include "tools/Tool.h"

// Follow Me: first select the PATH (a connected chain of edges, for example the outline of a
// wall), then pick this tool and click the PROFILE face (a cross-section that starts at the end
// of the path). The profile is swept along the path with mitered corners (core/Operations.h
// followMe). If nothing suitable is selected the status bar explains what is missing.
class FollowMeTool : public Tool {
public:
    using Tool::Tool;

    Str hint() const override {
        return "Follow Me: select the path edges first, then click the profile face.";
    }
    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void cancel() override { m_hover = -1; }
    void paintOverlay(Overlay& out) const override;

private:
    int m_hover = -1;
};
