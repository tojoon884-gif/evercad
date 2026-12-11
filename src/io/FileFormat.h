#pragma once

#include "core/Document.h"

#include <memory>
#include <string>
#include <vector>

// One file format. To add a format: subclass this, then register it in
// io/BuiltinFormats.cpp. The Open / Export dialogs and their filters are built
// from the registry, so nothing else needs to change. Standard C++ only (no Qt).
class FileFormat {
public:
    virtual ~FileFormat() = default;

    virtual std::string name() const = 0;                     // "Wavefront OBJ"
    virtual std::vector<std::string> extensions() const = 0;  // lower case, no dot: {"obj"}
    virtual bool canImport() const { return false; }
    virtual bool canExport() const { return false; }

    // On failure return false and put a user-readable message in `error`. Paths are UTF-8.
    virtual bool importFile(const std::string& path, Document& out, std::string& error) const {
        (void)path;
        (void)out;
        error = name() + " import is not supported.";
        return false;
    }
    virtual bool exportFile(const std::string& path, const Document& doc, std::string& error) const {
        (void)path;
        (void)doc;
        error = name() + " export is not supported.";
        return false;
    }
};

class FormatRegistry {
public:
    void add(std::unique_ptr<FileFormat> format) { m_formats.push_back(std::move(format)); }

    // Format that handles `path` by its extension, or nullptr.
    const FileFormat* forPath(const std::string& path, bool forImport) const;

    // File dialog filter strings, e.g. "All supported files (*.obj *.skp);;Wavefront OBJ (*.obj)".
    std::string openFilter() const;
    std::string saveFilter() const;
    // Lower-case extensions (no dot) of every format that can be imported / exported, for file browsers.
    std::vector<std::string> extensions(bool forImport) const;

private:
    std::string filter(bool forImport) const;
    std::vector<std::unique_ptr<FileFormat>> m_formats;
};

void registerBuiltinFormats(FormatRegistry& registry);  // io/BuiltinFormats.cpp
