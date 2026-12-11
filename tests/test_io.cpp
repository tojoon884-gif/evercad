// Tests for the file formats (io/). Standard C++ only: runs without Qt.
#include "core/ConvexSplit.h"
#include "core/Shapes.h"
#include "io/FileFormat.h"
#include "io/ImageIO.h"
#include "io/Inflate.h"
#include "io/ObjFormat.h"
#include "io/SkpFormat.h"
#include "io/SkpModel.h"
#include "io/TextUtil.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

static Document box() {
    Document d;
    d.addFace(makeRectangle(DrawPlane::horizontal(0), Vec3(0, 0, 0), 2, 3));
    d.extrudeFace(0, 1.5f);
    return d;
}

static void testText() {
    using namespace textutil;
    CHECK(words("  a  b\tc\r").size() == 3);
    CHECK(extension("/x/Model.OBJ") == "obj" && extension("noext").empty());
    float f = 0;
    CHECK(parseFloat("-1.25", f) && f == -1.25f);
    CHECK(!parseFloat("1.2x", f) && !parseFloat("", f));
    int i = 0;
    CHECK(parseInt("-3", i) && i == -3 && !parseInt("3/4", i));
}

static void testRegistry() {
    FormatRegistry r;
    registerBuiltinFormats(r);
    CHECK(r.forPath("a.MSK", true) && r.forPath("a.obj", false));
    CHECK(r.forPath("a.skp", true) && !r.forPath("a.skp", false));
    CHECK(!r.forPath("a.xyz", true));
    CHECK(r.openFilter().find("All supported files") == 0);
    CHECK(r.saveFilter().find("Wavefront OBJ (*.obj)") != std::string::npos);
    FormatRegistry empty;
    CHECK(empty.openFilter().empty());
}

static void testRoundTrips(const fs::path& dir) {
    FormatRegistry r;
    registerBuiltinFormats(r);
    const Document d = box();
    for (const char* name : {"box.evc", "box.obj"}) {
        const std::string path = (dir / name).string();
        const FileFormat* fmt = r.forPath(path, false);
        std::string err;
        CHECK(fmt && fmt->exportFile(path, d, err));
        Document back;
        CHECK(fmt->importFile(path, back, err));
        CHECK(back.faces().size() == d.faces().size());
        CHECK(back.edges().size() == d.edges().size());
    }
}

static void testObjColors(const fs::path& dir) {
    ObjFormat obj;
    Document d = box();
    d.paintFace(0, Color::rgb(200, 30, 40));
    d.addEdge(Vec3(20, 0, 0), Vec3(21, 0, 0));  // a free line (a painted face outline is not repainted on import)
    d.paintEdge(int(d.edges().size()) - 1, Color::rgb(10, 20, 250));
    const std::string path = (dir / "col.obj").string();
    std::string err;
    CHECK(obj.exportFile(path, d, err));
    CHECK(fs::exists(dir / "col.mtl"));
    Document back;
    CHECK(obj.importFile(path, back, err));
    CHECK(back.faces()[0].color.set && back.faces()[0].color.key() == Color::rgb(200, 30, 40).key());
    int painted = 0;
    for (const Edge& e : back.edges()) painted += e.color.set;
    CHECK(painted == 1);
    std::ifstream in(path);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("1.500000") != std::string::npos);  // "." and 6 decimals whatever the locale
}

static void testObjParsing(const fs::path& dir) {
    ObjFormat obj;
    auto write = [&](const char* name, const char* body) {
        std::ofstream(dir / name) << body;
        return (dir / name).string();
    };
    Document d;
    std::string err;
    // negative and v/vt/vn indices, CRLF, comments
    CHECK(obj.importFile(write("neg.obj", "# c\r\nv 0 0 0\r\nv 1 0 0\r\nv 1 1 0\r\nv 0 1 0\r\nf -4/1/1 -3/2/1 -2//1 -1\r\n"), d, err));
    CHECK(d.faces().size() == 1);
    CHECK(!obj.importFile(write("badv.obj", "v 0 zero 0\n"), d, err) && err.find("Line 1") == 0);
    CHECK(!obj.importFile(write("badf.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 9\n"), d, err) && err.find("does not exist") != std::string::npos);
    CHECK(!obj.importFile(write("empty.obj", "# nothing\n"), d, err) && err.find("no faces") != std::string::npos);
    CHECK(!obj.importFile((dir / "missing.obj").string(), d, err) && err.find("Could not open") == 0);
    SkpFormat skp;
    CHECK(!skp.importFile("x.skp", d, err) && !err.empty());
}

// Paths with non-ASCII letters (UTF-8 strings) must open and save, including the .mtl next to an OBJ.
static void testUnicodePaths(const fs::path& base) {
    const std::string folder = "caf\xC3\xA9_\xE6\xA8\xA1\xE5\x9E\x8B";  // "café_模型"
    const fs::path dir = base / textutil::pathFromUtf8(folder);
    fs::create_directories(dir);
    FormatRegistry r;
    registerBuiltinFormats(r);
    Document d = box();
    d.paintFace(0, Color::rgb(1, 2, 3));
    for (const char* name : {"\xC3\xBC\x6D\x6C\x61\x75\x74.evc", "\xE3\x83\x9C\xE3\x83\x83\xE3\x82\xAF\xE3\x82\xB9.obj"}) {  // "ümlaut.evc", "ボックス.obj"
        const std::string path = (dir / textutil::pathFromUtf8(name)).u8string();
        const FileFormat* fmt = r.forPath(path, false);
        std::string err;
        CHECK(fmt && fmt->exportFile(path, d, err));
        CHECK(fs::exists(textutil::pathFromUtf8(path)));
        Document back;
        CHECK(fmt->importFile(path, back, err));
        CHECK(back.faces().size() == d.faces().size());
        CHECK(textutil::fileName(path) == name);
        CHECK(textutil::extension(path) == (std::string(name).back() == 'j' ? "obj" : "evc"));
    }
    // the .mtl got the same non-ASCII stem and the colour survived the round trip
    CHECK(fs::exists(dir / textutil::pathFromUtf8("\xE3\x83\x9C\xE3\x83\x83\xE3\x82\xAF\xE3\x82\xB9.mtl")));
    Document obj;
    std::string err;
    CHECK(ObjFormat().importFile((dir / textutil::pathFromUtf8("\xE3\x83\x9C\xE3\x83\x83\xE3\x82\xAF\xE3\x82\xB9.obj")).u8string(), obj, err));
    CHECK(obj.faces()[0].color.set && obj.faces()[0].color.key() == Color::rgb(1, 2, 3).key());
}

static void testImageIO(const fs::path& dir) {
    // a 3 x 2 test picture: red, green, blue / white, black, grey
    const std::vector<std::uint8_t> px = {255, 0, 0, 255,   0, 255, 0, 255,   0, 0, 255, 255,
                                          255, 255, 255, 255, 0, 0, 0, 255,   128, 128, 128, 255};
    const std::vector<std::uint8_t> png = imageio::encodePng(3, 2, px);
    CHECK(png.size() > 40 && png[0] == 0x89 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
    const std::vector<std::uint8_t> pdf = imageio::encodePdf(3, 2, px, "Title", "2026-01-01");
    CHECK(pdf.size() > 100 && pdf[0] == '%' && pdf[1] == 'P' && pdf[2] == 'D' && pdf[3] == 'F');
    const std::string text(pdf.begin(), pdf.end());
    CHECK(text.find("%%EOF") != std::string::npos);
    CHECK(text.find("Title") != std::string::npos && text.find("2026-01-01") != std::string::npos);

    // files, also under a non-ASCII folder name
    const fs::path sub = dir / textutil::pathFromUtf8("\xC3\xBC" "bung");
    fs::create_directories(sub);
    std::string err;
    const std::string p1 = (sub / textutil::pathFromUtf8("bild.png")).u8string();
    const std::string p2 = (sub / textutil::pathFromUtf8("seite.pdf")).u8string();
    CHECK(imageio::writePng(p1, 3, 2, px, err));
    CHECK(imageio::writePdf(p2, 3, 2, px, "T", "F", err));
    CHECK(fs::file_size(textutil::pathFromUtf8(p1)) == png.size());
    // wrong pixel count and a bad folder are reported, not crashed on
    CHECK(!imageio::writePng(p1, 5, 5, px, err) && !err.empty());
    CHECK(!imageio::writePng((sub / "no" / "such" / "x.png").u8string(), 3, 2, px, err));
}

// ---------------------------------------------------------------- SketchUp import helpers

static double pieceArea(const std::vector<Point3d>& p, double& signedZ) {
    double z = 0;
    for (size_t i = 0; i < p.size(); ++i) z += p[i][0] * p[(i + 1) % p.size()][1] - p[(i + 1) % p.size()][0] * p[i][1];
    signedZ = z / 2;
    return std::fabs(z / 2);
}

static bool convexCcw(const std::vector<Point3d>& p) {
    for (size_t i = 0; i < p.size(); ++i) {
        const Point3d& a = p[i];
        const Point3d& b = p[(i + 1) % p.size()];
        const Point3d& c = p[(i + 2) % p.size()];
        if ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) < -1e-9) return false;
    }
    return true;
}

// Total area of the pieces, and whether each is convex and counter-clockwise seen from +z.
static double splitArea(const std::vector<std::vector<Point3d>>& loops, bool& allConvex) {
    double total = 0;
    allConvex = true;
    for (const auto& piece : splitIntoConvex(loops, {0, 0, 1})) {
        double sz;
        total += pieceArea(piece, sz);
        allConvex = allConvex && sz > 0 && convexCcw(piece);
    }
    return total;
}

static void testConvexSplit() {
    bool ok = false;
    // A convex face comes back as it is.
    const std::vector<Point3d> square{{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}};
    CHECK(splitIntoConvex({square}, {0, 0, 1}).size() == 1);
    // Clockwise input is turned to face +z.
    CHECK(std::fabs(splitArea({{square[3], square[2], square[1], square[0]}}, ok) - 16) < 1e-9 && ok);
    // An L shape.
    CHECK(std::fabs(splitArea({{{0, 0, 0}, {4, 0, 0}, {4, 1, 0}, {1, 1, 0}, {1, 4, 0}, {0, 4, 0}}}, ok) - 7) < 1e-9 && ok);
    // A square with two holes.
    CHECK(std::fabs(splitArea({square, {{1, 1, 0}, {2, 1, 0}, {2, 2, 0}, {1, 2, 0}}, {{2.5, 2.5, 0}, {3.5, 2.5, 0}, {3.5, 3.5, 0}, {2.5, 3.5, 0}}}, ok) - 14) < 1e-9 && ok);
    // A hole whose edge lies on the line of an outline edge (the bridge must not run along that edge), from a real
    // SketchUp floor plan: the outline dips below y = 0 on both sides of the hole.
    CHECK(std::fabs(splitArea({{{0, 0, 0}, {0, -2, 0}, {10, -2, 0}, {10, 0, 0}, {8, 0, 0}, {8, 5, 0}, {2, 5, 0}, {2, 0, 0}},
                               {{3, 0, 0}, {6, 0, 0}, {6, 3, 0}, {3, 3, 0}}}, ok) -
                     (20 + 30 - 9)) < 1e-9 && ok);
    // Collinear points along the outline, and a vertex touching an edge (both made ear-cutting overlap before).
    CHECK(std::fabs(splitArea({{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}, {3, 3, 0}, {2, 3, 0}, {2, 1, 0}, {1, 1, 0}, {1, 3, 0}, {0, 3, 0}}}, ok) - 7) < 1e-9 && ok);
}

static const unsigned char kZipWithHeader[] = {255,254,255,14,72,69,65,68,69,82,80,75,3,4,20,0,0,0,8,0,140,86,136,93,219,116,243,118,47,1,0,0,112,4,0,0,9,0,0,0,109,111,100,101,108,46,100,97,116,115,45,75,45,114,78,76,81,200,204,75,203,73,44,73,85,40,73,45,46,209,83,112,29,21,29,21,29,21,165,129,40,3,35,19,51,11,43,27,59,7,39,23,55,15,47,31,191,128,160,144,176,136,168,152,184,132,164,148,180,140,172,156,188,130,162,146,178,138,170,154,186,134,166,150,182,142,174,158,190,129,161,145,177,137,169,153,185,133,165,149,181,141,173,157,189,131,163,147,179,139,171,155,187,135,167,151,183,143,175,159,127,64,96,80,112,72,104,88,120,68,100,84,116,76,108,92,124,66,98,82,114,74,106,90,122,70,102,86,118,78,110,94,126,65,97,81,113,73,105,89,121,69,101,85,117,77,109,93,125,67,99,83,115,75,107,91,123,71,103,87,119,79,111,95,255,132,137,147,38,79,153,58,109,250,140,153,179,102,207,153,59,111,254,130,133,139,22,47,89,186,108,249,138,149,171,86,175,89,187,110,253,134,141,155,54,111,217,186,109,251,142,157,187,118,239,217,187,111,255,129,131,135,14,31,57,122,236,248,137,147,167,78,159,57,123,238,252,133,139,151,46,95,185,122,237,250,141,155,183,110,223,185,123,239,254,131,135,143,30,63,121,250,236,249,139,151,175,94,191,121,251,238,253,135,143,159,62,127,249,250,237,251,143,159,191,126,255,249,251,239,63,0,80,75,3,4,20,0,0,0,0,0,140,86,136,93,11,249,67,86,6,0,0,0,6,0,0,0,8,0,0,0,110,111,116,101,46,116,120,116,115,116,111,114,101,100,80,75,1,2,20,3,20,0,0,0,8,0,140,86,136,93,219,116,243,118,47,1,0,0,112,4,0,0,9,0,0,0,0,0,0,0,0,0,0,0,128,1,0,0,0,0,109,111,100,101,108,46,100,97,116,80,75,1,2,20,3,20,0,0,0,0,0,140,86,136,93,11,249,67,86,6,0,0,0,6,0,0,0,8,0,0,0,0,0,0,0,0,0,0,0,128,1,86,1,0,0,110,111,116,101,46,116,120,116,80,75,5,6,0,0,0,0,2,0,2,0,109,0,0,0,130,1,0,0,0,0};

static void testInflateZip() {
    // A .skp-like file: a header in front of a ZIP with one deflated and one stored entry.
    const std::vector<std::uint8_t> file(kZipWithHeader, kZipWithHeader + sizeof kZipWithHeader);
    std::vector<std::uint8_t> out;
    std::string err;
    CHECK(inflate::zipEntry(file, "model.dat", out, err));
    std::string expect;
    for (int i = 0; i < 40; ++i) expect += "EverCad inflate test. ";
    for (int i = 0; i < 256; ++i) expect += char(i);
    CHECK(std::string(out.begin(), out.end()) == expect);
    CHECK(inflate::zipEntry(file, "note.txt", out, err) && std::string(out.begin(), out.end()) == "stored");
    CHECK(!inflate::zipEntry(file, "missing.txt", out, err) && !err.empty());
    CHECK(inflate::zipNames(file).size() == 2);
}

static void testSkpRejectsJunk(const fs::path& dir) {
    const fs::path p = dir / "junk.skp";
    {
        std::ofstream f(p, std::ios::binary);
        f << "\xff\xfe\xff\x0e" << std::string(200, 'x');
    }
    Document d;
    std::string err;
    CHECK(!SkpFormat().importFile(p.u8string(), d, err) && !err.empty());
}

// The sample house in sketchup_files/ (saved by SketchUp 2020), checked against what SketchUp 2024 itself reports
// for the same file: 2068 faces and 43286 lines in its component definitions (plus 2 faces and 8 lines in its
// two pictures, which SketchUp counts apart), 5461 faces once every group and component is placed, and the
// visible site spans x -38.78..12.09 m, y -19.62..16.56 m.
static void testSampleSkp() {
#ifdef EVERCAD_SOURCE_DIR
    const fs::path p = fs::u8path(EVERCAD_SOURCE_DIR) / "sketchup_files" / "3D_Model.skp";
    if (!fs::exists(p)) return;
    std::ifstream f(p, std::ios::binary);
    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    skp::Model m;
    std::string err;
    CHECK(skp::isLegacy(data) && skp::readLegacy(data, m, err));
    size_t faces = 0, edges = 0;
    for (const auto& [id, d] : m.definitions) {
        faces += d.ents.faces.size();
        edges += d.ents.edges.size();
    }
    CHECK(m.definitions.size() == 221 && faces == 2068 + 2 && edges == 43286 + 8);
    std::function<size_t(const skp::Entities&, int)> placed = [&](const skp::Entities& e, int depth) {
        size_t n = e.faces.size();
        for (const skp::Instance& in : e.instances) {
            const auto d = m.definitions.find(in.definition);
            if (d != m.definitions.end() && depth < 64) n += placed(d->second.ents, depth + 1);
        }
        return n;
    };
    CHECK(placed(m.root, 0) == 5461);

    Document doc;
    CHECK(SkpFormat().importFile(p.u8string(), doc, err));
    Vec3 lo, hi;
    CHECK(doc.bounds(lo, hi));
    CHECK(std::fabs(lo.x() + 38.78f) < 0.01f && std::fabs(hi.x() - 12.09f) < 0.01f);
    CHECK(std::fabs(lo.y() + 19.62f) < 0.01f && std::fabs(hi.y() - 16.56f) < 0.01f);
    // Unpainted faces (65 of the site's sidewalk and road faces) come in white, as SketchUp shows them,
    // not in EverCad's own beige default.
    size_t unset = 0, white = 0;
    for (const Face& fc : doc.faces()) {
        if (!fc.color.set) ++unset;
        else if (fc.color == Color::rgb(255, 255, 255)) ++white;
    }
    CHECK(unset == 0 && white >= 65);
#endif
}

int main() {
    const fs::path dir = fs::temp_directory_path() / "evercad_io_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    testText();
    testRegistry();
    testRoundTrips(dir);
    testObjColors(dir);
    testObjParsing(dir);
    testUnicodePaths(dir);
    testImageIO(dir);
    testConvexSplit();
    testInflateZip();
    testSkpRejectsJunk(dir);
    testSampleSkp();
    fs::remove_all(dir);
    if (failures) return 1;
    std::printf("io tests passed\n");
    return 0;
}
