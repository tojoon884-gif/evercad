#include "core/Serialize.h"

#include <cstdio>
#include <map>
#include <locale>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace {
const int kVersion = 1;

void putPoint(std::ostringstream& s, const Vec3& p) { s << p.x() << ' ' << p.y() << ' ' << p.z(); }

long colorCode(const Color& c) { return c.set ? long((c.r << 16) | (c.g << 8) | c.b) : -1L; }

Color colorFromCode(long v) {
    if (v < 0) return Color();
    return Color::rgb(std::uint8_t((v >> 16) & 255), std::uint8_t((v >> 8) & 255), std::uint8_t(v & 255));
}
}  // namespace

std::string serializeDocument(const Document& doc) {
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s.precision(9);

    s << "EVERCAD " << kVersion << "\n";
    s << "groups " << doc.nextGroupId() << ' ' << doc.groupParents().size() << "\n";
    for (const auto& kv : doc.groupParents()) s << "gp " << kv.first << ' ' << kv.second << "\n";

    if (doc.layers().size() > 1 || !doc.groupLayers().empty()) {
        s << "layers " << doc.nextLayerId() << "\n";
        for (const Layer& l : doc.layers())
            if (l.id != 0) s << "L " << l.id << ' ' << (l.visible ? 1 : 0) << ' ' << l.name << "\n";
        for (const auto& kv : doc.groupLayers()) s << "gl " << kv.first << ' ' << kv.second << "\n";
    }
    for (const auto& kv : doc.groupNames()) s << "gn " << kv.first << ' ' << kv.second << "\n";
    for (int g : doc.lockedGroups()) s << "lk " << g << "\n";
    for (int g : doc.seeThroughGroups()) s << "xr " << g << "\n";  // older versions skip it: the group is solid there

    for (const Edge& e : doc.edges()) {
        s << "E ";
        putPoint(s, e.a);
        s << ' ';
        putPoint(s, e.b);
        s << ' ' << colorCode(e.color) << ' ' << e.group << ' ' << (e.center.set ? 1 : 0) << ' ';
        putPoint(s, e.center.set ? e.center.p : Vec3(0, 0, 0));
        s << "\n";
    }
    // Pictures: each one once, its file's bytes in base64, before the faces that show it.
    std::map<const RefImage*, int> imageIndex;
    for (const Face& f : doc.faces()) {
        if (!f.image || imageIndex.count(f.image.get())) continue;
        const int idx = int(imageIndex.size());
        imageIndex[f.image.get()] = idx;
        s << "IMG " << idx << ' ' << f.image->width << ' ' << f.image->height << ' ' << f.image->name << "\n";
        s << "IMD " << idx << ' ' << refimage::toBase64(f.image->encoded) << "\n";
    }
    for (const Face& f : doc.faces()) {
        if (f.image) {  // the picture on the next face
            s << "FT " << imageIndex[f.image.get()] << ' ';
            putPoint(s, f.texO);
            s << ' ';
            putPoint(s, f.texU);
            s << ' ';
            putPoint(s, f.texV);
            s << "\n";
        }
        s << "F " << f.verts.size() << ' ' << f.group << ' ' << colorCode(f.color) << ' ' << (f.center.set ? 1 : 0)
          << ' ';
        putPoint(s, f.center.set ? f.center.p : Vec3(0, 0, 0));
        for (const Vec3& v : f.verts) {
            s << ' ';
            putPoint(s, v);
        }
        s << "\n";
    }
    for (const Guide& g : doc.guides()) {
        s << "G ";
        putPoint(s, g.a);
        s << ' ';
        putPoint(s, g.b);
        s << ' ' << (g.infinite ? 1 : 0) << "\n";
    }
    for (const GuidePoint& g : doc.guidePoints()) {
        s << "P ";
        putPoint(s, g.p);
        s << "\n";
    }
    for (const Dimension& d : doc.dimensions()) {  // older versions skip it
        s << "D ";
        putPoint(s, d.a);
        s << ' ';
        putPoint(s, d.b);
        s << ' ';
        putPoint(s, d.offset);
        if (d.axis >= 0) s << ' ' << d.axis;  // measured along one axis (older versions ignore it)
        s << "\n";
    }
    return s.str();
}

bool deserializeDocument(const std::string& text, Document& out, std::string& error) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());

    auto fail = [&](int line, const std::string& what) {
        error = "Line " + std::to_string(line) + ": " + what;
        return false;
    };

    Document doc;
    int nextGroup = 0;
    std::unordered_map<int, int> parents;
    int nextLayer = 1;
    std::vector<Layer> layers;
    std::unordered_map<int, int> groupLayer;
    std::unordered_map<int, std::string> names;
    std::unordered_set<int> locked, seeThrough;
    struct ImageHeader {
        int width = 0, height = 0;
        std::string name;
    };
    std::unordered_map<int, ImageHeader> imageHeaders;
    std::unordered_map<int, std::shared_ptr<const RefImage>> images;
    std::shared_ptr<const RefImage> nextImage;  // set by FT, used by the next F
    Vec3 nextTex[3];

    std::string line;
    int lineNo = 0;
    bool sawHeader = false;
    while (std::getline(in, line)) {
        ++lineNo;
        if (line.empty() || line[0] == '#') continue;
        std::istringstream t(line);
        t.imbue(std::locale::classic());
        std::string tag;
        t >> tag;

        if (!sawHeader) {
            int version = 0;
            // "MINISKETCH" is the header the program wrote under its earlier name; such files still open.
            if ((tag != "EVERCAD" && tag != "MINISKETCH") || !(t >> version))
                return fail(lineNo, "this is not an EverCad file.");
            if (version > kVersion)
                return fail(lineNo, "this file was made by a newer EverCad (format version " +
                                        std::to_string(version) + ").");
            sawHeader = true;
            continue;
        }

        if (tag == "groups") {
            int count;
            if (!(t >> nextGroup >> count)) return fail(lineNo, "bad groups record.");
        } else if (tag == "gp") {
            int child, parent;
            if (!(t >> child >> parent)) return fail(lineNo, "bad group parent record.");
            parents[child] = parent;
        } else if (tag == "layers") {
            if (!(t >> nextLayer)) return fail(lineNo, "bad layers record.");
        } else if (tag == "L") {
            Layer l;
            int vis;
            if (!(t >> l.id >> vis)) return fail(lineNo, "bad layer record.");
            std::getline(t, l.name);
            while (!l.name.empty() && l.name.front() == ' ') l.name.erase(l.name.begin());
            while (!l.name.empty() && (l.name.back() == '\r' || l.name.back() == ' ')) l.name.pop_back();
            if (l.name.empty()) l.name = "Layer " + std::to_string(l.id);
            l.visible = vis != 0;
            layers.push_back(std::move(l));
        } else if (tag == "gl") {
            int g, l;
            if (!(t >> g >> l)) return fail(lineNo, "bad group layer record.");
            groupLayer[g] = l;
        } else if (tag == "gn") {
            int g;
            if (!(t >> g)) return fail(lineNo, "bad group name record.");
            std::string n;
            std::getline(t, n);
            while (!n.empty() && n.front() == ' ') n.erase(n.begin());
            while (!n.empty() && (n.back() == '\r' || n.back() == ' ')) n.pop_back();
            if (!n.empty()) names[g] = n;
        } else if (tag == "lk") {
            int g;
            if (!(t >> g)) return fail(lineNo, "bad lock record.");
            locked.insert(g);
        } else if (tag == "xr") {
            int g;
            if (!(t >> g)) return fail(lineNo, "bad see-through record.");
            seeThrough.insert(g);
        } else if (tag == "IMG") {
            int idx;
            ImageHeader h;
            if (!(t >> idx >> h.width >> h.height)) return fail(lineNo, "bad image record.");
            std::getline(t, h.name);
            while (!h.name.empty() && h.name.front() == ' ') h.name.erase(h.name.begin());
            while (!h.name.empty() && (h.name.back() == '\r' || h.name.back() == ' ')) h.name.pop_back();
            imageHeaders[idx] = h;
        } else if (tag == "IMD") {
            int idx;
            std::string data;
            if (!(t >> idx >> data)) return fail(lineNo, "bad image data record.");
            std::vector<std::uint8_t> bytes;
            if (!refimage::fromBase64(data, bytes)) return fail(lineNo, "bad image data.");
            const ImageHeader& h = imageHeaders[idx];
            auto img = std::make_shared<RefImage>();
            img->name = h.name;
            const refimage::Decoder decode = refimage::decoder();
            if (!decode || !decode(bytes, img->width, img->height, img->rgba) ||
                img->rgba.size() != size_t(img->width) * size_t(img->height) * 4) {
                img->rgba.clear();  // no decoder here (or an unreadable picture): keep the bytes, draw the face plain
                img->width = h.width;
                img->height = h.height;
            }
            img->encoded = std::move(bytes);
            images[idx] = std::move(img);
        } else if (tag == "FT") {
            int idx;
            float v[9];
            if (!(t >> idx >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5] >> v[6] >> v[7] >> v[8]))
                return fail(lineNo, "bad face picture record.");
            auto it = images.find(idx);
            nextImage = it != images.end() ? it->second : nullptr;
            for (int k = 0; k < 3; ++k) nextTex[k] = Vec3(v[3 * k], v[3 * k + 1], v[3 * k + 2]);
        } else if (tag == "E") {
            float v[6];
            long color;
            int group, cflag;
            float c[3];
            if (!(t >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5] >> color >> group >> cflag >> c[0] >> c[1] >> c[2]))
                return fail(lineNo, "bad edge record.");
            OptPoint center{Vec3(c[0], c[1], c[2]), cflag != 0};
            if (doc.addEdge(Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5]), center, group))
                doc.paintEdge(int(doc.edges().size()) - 1, colorFromCode(color));
        } else if (tag == "F") {
            size_t n;
            int group, cflag;
            long color;
            float c[3];
            if (!(t >> n >> group >> color >> cflag >> c[0] >> c[1] >> c[2]) || n < 3 || n > 100000)
                return fail(lineNo, "bad face record.");
            Face f;
            f.group = group;
            f.color = colorFromCode(color);
            f.center = {Vec3(c[0], c[1], c[2]), cflag != 0};
            for (size_t i = 0; i < n; ++i) {
                float x, y, z;
                if (!(t >> x >> y >> z)) return fail(lineNo, "a face has too few corner points.");
                f.verts.emplace_back(x, y, z);
            }
            if (nextImage) {
                f.image = std::move(nextImage);
                f.texO = nextTex[0];
                f.texU = nextTex[1];
                f.texV = nextTex[2];
            }
            nextImage = nullptr;
            doc.addFace(std::move(f), /*withBoundaryEdges=*/false);  // its outline is stored as E records
        } else if (tag == "G") {
            float v[6];
            int inf;
            if (!(t >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5] >> inf)) return fail(lineNo, "bad guide record.");
            doc.addGuide(Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5]), inf != 0);
        } else if (tag == "P") {
            float x, y, z;
            if (!(t >> x >> y >> z)) return fail(lineNo, "bad guide point record.");
            doc.addGuidePoint(Vec3(x, y, z));
        } else if (tag == "D") {
            float v[9];
            if (!(t >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5] >> v[6] >> v[7] >> v[8]))
                return fail(lineNo, "bad dimension record.");
            int axis = -1;
            if (!(t >> axis)) axis = -1;
            doc.addDimension(Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5]), Vec3(v[6], v[7], v[8]), axis);
        }
        // Unknown record letters are skipped on purpose (see the header comment).
    }
    if (!sawHeader) {
        error = "The file is empty.";
        return false;
    }
    doc.restoreGroups(nextGroup, std::move(parents));
    doc.restoreLayers(nextLayer, std::move(layers), std::move(groupLayer));
    doc.restoreGroupExtras(std::move(names), std::move(locked));
    doc.restoreSeeThrough(std::move(seeThrough));
    out = std::move(doc);
    return true;
}
