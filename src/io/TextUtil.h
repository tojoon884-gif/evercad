#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

// Small string helpers for the file formats (standard C++ only).
namespace textutil {

inline std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream in(line);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

inline std::string join(const std::vector<std::string>& parts, const std::string& sep, size_t from = 0) {
    std::string out;
    for (size_t i = from; i < parts.size(); ++i) {
        if (i > from) out += sep;
        out += parts[i];
    }
    return out;
}

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// Paths in this program are UTF-8 strings. std::filesystem::path(std::string) would read them in the system code page
// on Windows, so every conversion goes through u8path, and every conversion back through u8string.
inline std::filesystem::path pathFromUtf8(const std::string& utf8) { return std::filesystem::u8path(utf8); }

// Lower-case extension of a path without the dot ("Model.OBJ" -> "obj"), "" if none.
inline std::string extension(const std::string& path) {
    std::string e = pathFromUtf8(path).extension().u8string();
    if (!e.empty() && e[0] == '.') e.erase(0, 1);
    return lower(e);
}

inline std::string fileName(const std::string& path) { return pathFromUtf8(path).filename().u8string(); }

// A whole file's bytes (UTF-8 path). False if it cannot be read.
inline bool readBytes(const std::string& path, std::vector<std::uint8_t>& out) {
    std::ifstream f(pathFromUtf8(path), std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !f.bad();
}

// Locale independent number parsing ("." is always the decimal separator). False if the whole token is not a number.
inline bool parseFloat(const std::string& s, float& out) {
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    float v = 0.f;
    in >> v;
    if (in.fail() || in.peek() != std::char_traits<char>::eof()) return false;
    out = v;
    return true;
}
inline bool parseInt(const std::string& s, int& out) {
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    int v = 0;
    in >> v;
    if (in.fail() || in.peek() != std::char_traits<char>::eof()) return false;
    out = v;
    return true;
}

}  // namespace textutil
