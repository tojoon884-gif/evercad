#pragma once

#include "core/Runs.h"
#include "tools/LineTool.h"

#include <string>

// Pipe and Duct: draw a run point by point exactly like the Line tool (snapping, axis locks with X/Y/Z or the
// arrow keys, Shift to freeze a direction, a typed length after each click), and a solid pipe or duct grows along
// it with a rounded elbow at every bend. Each run is one group, named after its size, on the "Plumbing" or "HVAC"
// layer (made when first needed). Esc, Enter with nothing typed, or a click on the last point ends the run.
//
// The size is typed before the first click (the value box shows "Size"): Pipe takes an outside diameter and
// optionally a material, e.g. 3/4" or 1in pvc (copper, pvc, cold, hot, gas); Duct takes width,height for a
// rectangular duct (12,8 or 300mm,200mm; the height stays vertical on level runs) or one number for a round duct.
// The size is kept for the next run (ToolContext::runs).
class RunTool : public LineTool {
public:
    explicit RunTool(ToolContext& ctx);

    void mousePress(const PointerEvent& ev) override;
    void mouseMove(const PointerEvent& ev) override;
    void valueEdited(const Str& text) override;
    bool valueEntered(const Str& text) override;
    void cancel() override;
    void paintOverlay(Overlay& out) const override;

protected:
    void addSegment(const Vec3& a, const Vec3& b) override;
    bool segmentAllowed(const Vec3& a, const Vec3& b) override;

    virtual RunProfile profile() const = 0;
    virtual Color color() const = 0;
    virtual std::string runName() const = 0;    // the group's name, e.g. Pipe 1" copper
    virtual std::string layerName() const = 0;  // Plumbing / HVAC
    virtual bool parseSize(const Str& text, bool apply) = 0;  // the typed size; `apply` stores it
    virtual Str sizeHelp() const = 0;           // what to type, for the status bar

private:
    void finishRun(const Str& message);
    void armSizeBox();

    std::vector<Vec3> m_path;  // the clicked points of the run being drawn
    int m_run = -1;            // its group (-1 before the second click)
    bool m_sizeBox = false;    // the value box is asking for the size
};

class PipeTool : public RunTool {
public:
    using RunTool::RunTool;
    Str hint() const override;

    struct Material {
        const char* name;  // also the word typed after the size
        Color color;
    };
    static const std::vector<Material>& materials();

protected:
    RunProfile profile() const override;
    Color color() const override;
    std::string runName() const override;
    std::string layerName() const override { return "Plumbing"; }
    bool parseSize(const Str& text, bool apply) override;
    Str sizeHelp() const override;
};

class DuctTool : public RunTool {
public:
    using RunTool::RunTool;
    Str hint() const override;

protected:
    RunProfile profile() const override;
    Color color() const override;
    std::string runName() const override;
    std::string layerName() const override { return "HVAC"; }
    bool parseSize(const Str& text, bool apply) override;
    Str sizeHelp() const override;
};
