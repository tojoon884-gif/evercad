#pragma once

#include "io/FileFormat.h"

// SketchUp (.skp) import, for files of every SketchUp version from 3 to 2026: the classic format (up to 2020,
// SkpLegacy.cpp) and the ZIP-based one (2021 and later, SkpVff.cpp). Both readers are C++ ports of the open-source
// OpenSKP reader (MIT); see THIRD_PARTY.md.
//
// What comes in: every visible face (with holes, cut into convex pieces because faces here are convex), every
// visible line that is not soft or smooth, face colors from SketchUp materials (a texture gives its average color;
// an unpainted face gets white, SketchUp's default front-face color),
// and components and groups placed where they are, as (nested) groups. Not imported: textures themselves, guides,
// dimensions, text, scenes, hidden geometry and geometry on hidden tags.
//
// Saving .skp is not supported: SketchUp's writer format needs template data made with Trimble's SDK.
class SkpFormat : public FileFormat {
public:
    std::string name() const override { return "SketchUp"; }
    std::vector<std::string> extensions() const override { return {"skp"}; }
    bool canImport() const override { return true; }

    bool importFile(const std::string& path, Document& out, std::string& error) const override;
};
