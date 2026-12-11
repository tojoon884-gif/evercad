#include "io/SkpFormat.h"

#include "core/ConvexSplit.h"
#include "io/SkpModel.h"
#include "io/TextUtil.h"

#include <fstream>
#include <iterator>
#include <unordered_set>

namespace {

constexpr double kInch = 0.0254;  // SketchUp works in inches; this program in meters
constexpr int kMaxNesting = 64;
constexpr size_t kMaxFaces = 3000000;
constexpr int kSkip = -1000000;  // "leave this out" (any group id, including -1 for loose, is valid)  // a model this big would not be usable here anyway

// p' = R p + t, R row-major.
struct Xf {
    double r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    double t[3] = {0, 0, 0};

    static Xf fromSkp(const std::array<double, 13>& m) {
        Xf x;
        const double s = m[12] != 0.0 ? m[12] : 1.0;  // SketchUp's homogeneous scale, folded in
        for (int i = 0; i < 9; ++i) x.r[i] = s * m[size_t(i)];
        for (int i = 0; i < 3; ++i) x.t[i] = s * m[size_t(9 + i)];
        return x;
    }
    Xf operator*(const Xf& c) const {  // this after c
        Xf o;
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) o.r[3 * i + j] = r[3 * i] * c.r[j] + r[3 * i + 1] * c.r[3 + j] + r[3 * i + 2] * c.r[6 + j];
            o.t[i] = r[3 * i] * c.t[0] + r[3 * i + 1] * c.t[1] + r[3 * i + 2] * c.t[2] + t[i];
        }
        return o;
    }
    Point3d apply(const std::array<double, 3>& p) const {
        return {r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + t[0], r[3] * p[0] + r[4] * p[1] + r[5] * p[2] + t[1],
                r[6] * p[0] + r[7] * p[1] + r[8] * p[2] + t[2]};
    }
};

Vec3 meters(const Point3d& p) { return Vec3(float(p[0] * kInch), float(p[1] * kInch), float(p[2] * kInch)); }

class Placer {
public:
    Placer(const skp::Model& m, Document& doc) : m(m), doc(doc) {}

    void place(const skp::Entities& e, const Xf& xf, skp::Id inheritedMat, int group, int depth) {
        if (depth > kMaxNesting) return;
        // Raw faces and lines on a hidden SketchUp layer are kept, hidden: in EverCad only groups carry a layer,
        // so they go into one extra group per layer (inside this entity list's group), put on that layer.
        std::unordered_map<int, int> hiddenRaw;  // EverCad layer -> group for the raw geometry on it
        auto groupFor = [&](skp::Id layerId) -> int {
            if (!hiddenLayer(layerId)) return group;
            const int l = layerFor(layerId);
            if (l == 0) return kSkip;  // a hidden Layer0 / Untagged has no layer to show it again: leave it out
            const auto it = hiddenRaw.find(l);
            if (it != hiddenRaw.end()) return it->second;
            const int g = nextGroup++;
            if (group >= 0) parents[g] = group;
            groupLayer[g] = l;
            return hiddenRaw[l] = g;
        };
        for (skp::Id fid : e.faceOrder) {
            if (doc.faces().size() >= kMaxFaces) return;
            const skp::Face& f = e.faces.at(fid);
            if (f.hidden || f.loops.empty()) continue;
            const int faceGroup = groupFor(f.layer);
            if (faceGroup == kSkip) continue;
            std::vector<std::vector<Point3d>> loops;
            for (const auto& loop : f.loops) {
                std::vector<Point3d> pts;
                for (const auto& [eid, sense] : loop) {
                    const auto edge = e.edges.find(eid);
                    if (edge == e.edges.end()) continue;
                    const auto v = e.vertices.find(sense > 0 ? edge->second.first : edge->second.second);
                    if (v == e.vertices.end()) continue;
                    pts.push_back(xf.apply(v->second));
                }
                if (pts.size() >= 3) loops.push_back(std::move(pts));
                else if (loops.empty()) break;  // no outer loop: skip the face
            }
            if (loops.empty()) continue;
            const Color c = color(f.material ? f.material : (inheritedMat ? inheritedMat : f.backMaterial));
            for (const auto& piece : splitIntoConvex(loops)) {
                Face face;
                for (const Point3d& p : piece) face.verts.push_back(meters(p));
                face.color = c;
                face.group = faceGroup;
                doc.addFace(std::move(face), /*withBoundaryEdges=*/false);
            }
        }
        for (skp::Id eid : e.edgeOrder) {
            const auto fl = e.edgeFlags.find(eid);
            if (fl != e.edgeFlags.end() && (fl->second & (skp::kEdgeHidden | skp::kEdgeSoft | skp::kEdgeSmooth))) continue;
            const auto ly = e.edgeLayers.find(eid);
            const int edgeGroup = groupFor(ly != e.edgeLayers.end() ? ly->second : 0);
            if (edgeGroup == kSkip) continue;
            const auto& [a, b] = e.edges.at(eid);
            const auto va = e.vertices.find(a), vb = e.vertices.find(b);
            if (va == e.vertices.end() || vb == e.vertices.end()) continue;
            doc.addEdge(meters(xf.apply(va->second)), meters(xf.apply(vb->second)), OptPoint(), edgeGroup);
        }
        for (const skp::Instance& in : e.instances) {
            if (in.hidden) continue;
            if (hiddenLayer(in.layer) && layerFor(in.layer) == 0) continue;  // see groupFor
            const auto def = m.definitions.find(in.definition);
            if (def == m.definitions.end()) continue;
            const int g = nextGroup++;
            if (group >= 0) parents[g] = group;
            if (const int l = layerFor(in.layer)) groupLayer[g] = l;
            place(def->second.ents, xf * Xf::fromSkp(in.m), in.material ? in.material : inheritedMat, g, depth + 1);
        }
    }

    int nextGroup = 0;
    std::unordered_map<int, int> parents;
    std::vector<Layer> layers;               // SketchUp layers / tags used by groups and components
    std::unordered_map<int, int> groupLayer;

private:
    // The EverCad layer for a SketchUp layer (0 for SketchUp's own Layer0 / Untagged).
    int layerFor(skp::Id id) {
        const auto it = m.layers.find(id);
        if (!id || it == m.layers.end()) return 0;
        const std::string& n = it->second.name;
        if (n.empty() || n == "Layer0" || n == "Layer 0" || n == "Untagged") return 0;
        const auto known = layerIds.find(id);
        if (known != layerIds.end()) return known->second;
        const int mine = int(layers.size()) + 1;
        layers.push_back(::Layer{mine, n, !it->second.hidden});  // hidden in SketchUp: imported, hidden
        layerIds[id] = mine;
        return mine;
    }
    std::unordered_map<skp::Id, int> layerIds;

    bool hiddenLayer(skp::Id id) const {
        const auto it = m.layers.find(id);
        return it != m.layers.end() && it->second.hidden;
    }
    // A face SketchUp leaves unpainted shows its style's front-face color, white in SketchUp's default styles.
    // EverCad's own default is beige, so without this the model's plain faces (often most of a site or a
    // building shell) would come in a different color than they have in SketchUp.
    Color color(skp::Id id) const {
        const auto it = m.materials.find(id);
        if (!id || it == m.materials.end()) return Color::rgb(255, 255, 255);
        return Color::rgb(it->second.r, it->second.g, it->second.b);
    }

    const skp::Model& m;
    Document& doc;
};

}  // namespace

bool SkpFormat::importFile(const std::string& path, Document& out, std::string& error) const {
    std::ifstream f(textutil::pathFromUtf8(path), std::ios::binary);
    if (!f) {
        error = "Could not open " + path;
        return false;
    }
    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.size() < 16 || data[0] != 0xFF || data[1] != 0xFE || data[2] != 0xFF) {
        error = "This is not a SketchUp file.";
        return false;
    }
    skp::Model model;
    if (!(skp::isLegacy(data) ? skp::readLegacy(data, model, error) : skp::readVff(data, model, error))) return false;

    Document doc;
    Placer placer(model, doc);
    placer.place(model.root, Xf(), 0, -1, 0);
    doc.restoreGroups(placer.nextGroup, std::move(placer.parents));
    doc.restoreLayers(int(placer.layers.size()) + 1, std::move(placer.layers), std::move(placer.groupLayer));
    if (doc.isEmpty()) {
        error = "The SketchUp file was read, but it has no faces or lines to import.";
        return false;
    }
    out = std::move(doc);
    return true;
}
