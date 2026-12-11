#pragma once

#include "io/FileFormat.h"

// EverCad's own format (.evc, and .msk from the earlier name): everything the program knows - edges, faces, colors, nested
// groups and guide lines. The text layout is documented in core/Serialize.h.
class EvcFormat : public FileFormat {
public:
    std::string name() const override { return "EverCad model"; }
    std::vector<std::string> extensions() const override { return {"evc", "msk"}; }  // .msk: files saved under the earlier name
    bool canImport() const override { return true; }
    bool canExport() const override { return true; }

    bool importFile(const std::string& path, Document& out, std::string& error) const override;
    bool exportFile(const std::string& path, const Document& doc, std::string& error) const override;
};
