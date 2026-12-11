#include "io/EvcFormat.h"

#include "core/Serialize.h"
#include "io/TextUtil.h"

#include <fstream>
#include <iterator>

bool EvcFormat::importFile(const std::string& path, Document& out, std::string& error) const {
    std::ifstream file(textutil::pathFromUtf8(path), std::ios::binary);
    if (!file) {
        error = "Could not open " + path;
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string err;
    if (!deserializeDocument(bytes, out, err)) {
        error = err;
        return false;
    }
    return true;
}

bool EvcFormat::exportFile(const std::string& path, const Document& doc, std::string& error) const {
    std::ofstream file(textutil::pathFromUtf8(path), std::ios::binary);
    if (!file) {
        error = "Could not write " + path;
        return false;
    }
    const std::string text = serializeDocument(doc);
    file.write(text.data(), std::streamsize(text.size()));
    file.flush();
    if (!file) {
        error = "Write failed: " + path;
        return false;
    }
    return true;
}
