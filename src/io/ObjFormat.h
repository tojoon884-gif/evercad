#pragma once

#include "io/FileFormat.h"

// Wavefront OBJ: faces ("f") and free edges ("l").
// Colors: export writes a companion <name>.mtl with one material per color and `usemtl` lines;
// import reads the .mtl named by `mtllib` (Kd = diffuse color) and paints faces and lines that
// follow a `usemtl`. Groups, guides and snap centers are not stored in OBJ (use .evc for those).
// Import caveat: faces must be convex (triangulated meshes are fine), and a
// triangulated mesh shows its triangle diagonals as edges.
class ObjFormat : public FileFormat {
public:
    std::string name() const override { return "Wavefront OBJ"; }
    std::vector<std::string> extensions() const override { return {"obj"}; }
    bool canImport() const override { return true; }
    bool canExport() const override { return true; }

    bool importFile(const std::string& path, Document& out, std::string& error) const override;
    bool exportFile(const std::string& path, const Document& doc, std::string& error) const override;
};
