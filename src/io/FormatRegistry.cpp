#include "io/FileFormat.h"

#include "io/TextUtil.h"

#include <algorithm>

const FileFormat* FormatRegistry::forPath(const std::string& path, bool forImport) const {
    const std::string ext = textutil::extension(path);
    for (const auto& f : m_formats) {
        if (!(forImport ? f->canImport() : f->canExport())) continue;
        const auto exts = f->extensions();
        if (std::find(exts.begin(), exts.end(), ext) != exts.end()) return f.get();
    }
    return nullptr;
}

std::string FormatRegistry::filter(bool forImport) const {
    std::vector<std::string> all, each;
    for (const auto& f : m_formats) {
        if (!(forImport ? f->canImport() : f->canExport())) continue;
        std::vector<std::string> globs;
        for (const std::string& e : f->extensions()) globs.push_back("*." + e);
        all.insert(all.end(), globs.begin(), globs.end());
        each.push_back(f->name() + " (" + textutil::join(globs, " ") + ")");
    }
    if (each.empty()) return {};
    if (forImport) each.insert(each.begin(), "All supported files (" + textutil::join(all, " ") + ")");
    return textutil::join(each, ";;");
}

std::string FormatRegistry::openFilter() const { return filter(true); }
std::string FormatRegistry::saveFilter() const { return filter(false); }

std::vector<std::string> FormatRegistry::extensions(bool forImport) const {
    std::vector<std::string> out;
    for (const auto& f : m_formats)
        if (forImport ? f->canImport() : f->canExport())
            for (const std::string& e : f->extensions()) out.push_back(e);
    return out;
}
