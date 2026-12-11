#include "io/ObjFormat.h"

#include "io/TextUtil.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;
using textutil::words;

namespace {
void prepare(std::ostream& s, int precision) {
    s.imbue(std::locale::classic());  // always "." as the decimal separator
    s << std::fixed;
    s.precision(precision);
}
std::string matName(unsigned key) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "c_%06x", key);
    return buf;
}
}  // namespace

bool ObjFormat::exportFile(const std::string& path, const Document& doc, std::string& error) const {
    std::ofstream s(textutil::pathFromUtf8(path));
    if (!s) {
        error = "Could not write " + path;
        return false;
    }
    prepare(s, 6);

    // Companion material file, only if something is painted.
    std::set<unsigned> palette;
    for (const Face& f : doc.faces()) if (f.color.set) palette.insert(f.color.key());
    for (const Edge& e : doc.edges()) if (e.color.set) palette.insert(e.color.key());
    const fs::path objPath = textutil::pathFromUtf8(path);
    const fs::path mtlPath = objPath.parent_path() / textutil::pathFromUtf8(objPath.stem().u8string() + ".mtl");

    s << "# EverCad\n";
    if (!palette.empty()) s << "mtllib " << mtlPath.filename().u8string() << "\n";
    unsigned current = 0xFFFFFFFFu;  // material in effect; all-ones = "evercad_none" (unpainted)
    auto useColor = [&](const Color& c) {
        if (palette.empty()) return;
        const unsigned want = c.set ? c.key() : 0xFFFFFFFFu;
        if (want == current) return;
        s << "usemtl " << (c.set ? matName(want) : std::string("evercad_none")) << "\n";
        current = want;
    };
    int base = 1;  // OBJ indices are 1-based

    for (size_t i = 0; i < doc.faces().size(); ++i) {
        const Face& f = doc.faces()[i];
        s << "o face" << i << "\n";
        useColor(f.color);
        for (const Vec3& v : f.verts) s << "v " << v.x() << " " << v.y() << " " << v.z() << "\n";
        s << "f";
        for (size_t k = 0; k < f.verts.size(); ++k) s << " " << (base + int(k));
        s << "\n";
        base += int(f.verts.size());
    }

    // Edges as two-point polylines. Face outlines are repeated here; importing
    // the file again de-duplicates them.
    for (const Edge& e : doc.edges()) {
        useColor(e.color);
        s << "v " << e.a.x() << " " << e.a.y() << " " << e.a.z() << "\n";
        s << "v " << e.b.x() << " " << e.b.y() << " " << e.b.z() << "\n";
        s << "l " << base << " " << (base + 1) << "\n";
        base += 2;
    }

    s.flush();
    if (!s) {
        error = "Write failed: " + path;
        return false;
    }

    if (!palette.empty()) {
        std::ofstream m(mtlPath);
        if (!m) {
            error = "Could not write " + mtlPath.u8string();
            return false;
        }
        prepare(m, 4);
        m << "# EverCad materials\nnewmtl evercad_none\nKd 0.8 0.8 0.8\n\n";
        for (unsigned key : palette)
            m << "newmtl " << matName(key) << "\nKd " << ((key >> 16) & 255) / 255.0 << " " << ((key >> 8) & 255) / 255.0
              << " " << (key & 255) / 255.0 << "\n\n";
        m.flush();
        if (!m) {
            error = "Write failed: " + mtlPath.u8string();
            return false;
        }
    }
    return true;
}

bool ObjFormat::importFile(const std::string& path, Document& out, std::string& error) const {
    std::ifstream file(textutil::pathFromUtf8(path));
    if (!file) {
        error = "Could not open " + path;
        return false;
    }

    std::vector<Vec3> verts;
    Document doc;

    // Materials from the .mtl file: name -> diffuse color.
    std::map<std::string, Color> materials;
    Color current;  // set by usemtl, applied to the faces and lines that follow
    auto readMtl = [&](const std::string& name) {
        std::ifstream m(textutil::pathFromUtf8(path).parent_path() / textutil::pathFromUtf8(name));
        if (!m) return;  // a missing .mtl is not an error
        std::string cur, line;
        while (std::getline(m, line)) {
            const std::vector<std::string> w = words(line);
            if (w.size() >= 2 && w[0] == "newmtl") {
                cur = w[1];
                materials[cur] = Color();
            } else if (w.size() >= 4 && w[0] == "Kd" && !cur.empty() && cur != "evercad_none" && cur != "minisketch_none") {
                float r = 0.f, g = 0.f, bl = 0.f;
                if (textutil::parseFloat(w[1], r) && textutil::parseFloat(w[2], g) && textutil::parseFloat(w[3], bl)) {
                    auto to8 = [](float v) { return std::uint8_t(std::clamp(int(v * 255.f + 0.5f), 0, 255)); };
                    materials[cur] = Color::rgb(to8(r), to8(g), to8(bl));
                }
            }
        }
    };

    // OBJ index: 1-based, negative counts back from the last vertex. Tokens may
    // be "v", "v/vt" or "v/vt/vn"; only the vertex part matters here.
    auto resolve = [&verts](const std::string& token, Vec3& p) {
        int raw = 0;
        if (!textutil::parseInt(token.substr(0, token.find('/')), raw) || raw == 0) return false;
        const int idx = raw > 0 ? raw - 1 : int(verts.size()) + raw;
        if (idx < 0 || idx >= int(verts.size())) return false;
        p = verts[size_t(idx)];
        return true;
    };

    std::string text;
    int lineNo = 0;
    while (std::getline(file, text)) {
        ++lineNo;
        const std::vector<std::string> t = words(text);
        if (t.empty() || t[0][0] == '#') continue;

        if (t[0] == "v" && t.size() >= 4) {
            float x = 0.f, y = 0.f, z = 0.f;
            if (!(textutil::parseFloat(t[1], x) && textutil::parseFloat(t[2], y) && textutil::parseFloat(t[3], z))) {
                error = "Line " + std::to_string(lineNo) + ": bad vertex.";
                return false;
            }
            verts.emplace_back(x, y, z);
        } else if (t[0] == "f" && t.size() >= 4) {
            Face f;
            for (size_t i = 1; i < t.size(); ++i) {
                Vec3 p;
                if (!resolve(t[i], p)) {
                    error = "Line " + std::to_string(lineNo) + ": face refers to a vertex that does not exist.";
                    return false;
                }
                f.verts.push_back(p);
            }
            f.color = current;
            doc.addFace(std::move(f));
        } else if (t[0] == "mtllib" && t.size() >= 2) {
            readMtl(textutil::join(t, " ", 1));
        } else if (t[0] == "usemtl" && t.size() >= 2) {
            const auto it = materials.find(t[1]);
            current = it == materials.end() ? Color() : it->second;
        } else if (t[0] == "l" && t.size() >= 3) {
            Vec3 prev;
            bool havePrev = false;
            for (size_t i = 1; i < t.size(); ++i) {
                Vec3 p;
                if (!resolve(t[i], p)) {
                    error = "Line " + std::to_string(lineNo) + ": line refers to a vertex that does not exist.";
                    return false;
                }
                if (havePrev && doc.addEdge(prev, p) && current.set)
                    doc.paintEdge(int(doc.edges().size()) - 1, current);
                prev = p;
                havePrev = true;
            }
        }
        // Everything else (vn, vt, o, g, ...) is ignored.
    }

    if (doc.isEmpty()) {
        error = "The file contains no faces or lines.";
        return false;
    }
    out = std::move(doc);
    return true;
}
