// Reader for SketchUp 2021+ files: a ZIP container (after a short header) whose model.dat is a tree of
// tag-length-value records.
//
// A C++ port of the geometry part of OpenSKP's reader (openskp/_core.py, MIT license,
// https://github.com/iamahsanmehmood/openskp; see THIRD_PARTY.md). Tags are written as in the Python, e.g. "F401",
// which is the two bytes F4 01 in the file (the little-endian u16 0x01F4).

#include "io/Inflate.h"
#include "io/SkpModel.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace skp {
namespace {

constexpr unsigned hexDigit(char c) { return c >= '0' && c <= '9' ? unsigned(c - '0') : unsigned(c - 'A' + 10); }
// "F401" -> 0x01F4 (the tag's bytes as they appear in the file, read as a little-endian u16).
constexpr unsigned T(const char* s) { return ((hexDigit(s[0]) << 4 | hexDigit(s[1]))) | ((hexDigit(s[2]) << 4 | hexDigit(s[3])) << 8); }

const unsigned kContainers[] = {
    T("F401"), T("F701"), T("D430"), T("D530"), T("C832"), T("7C15"), T("8813"), T("8913"), T("8A13"), T("8B13"),
    T("8C13"), T("8D13"), T("4C1D"), T("6419"), T("F901"), T("7017"), T("7117"), T("D007"), T("C409"), T("9411"),
    T("9511"), T("0F01"), T("384A"), T("B80B"), T("9713"), T("2C4C"), T("AC0D"), T("AE0D"), T("F601"), T("F801"),
    T("983A"), T("993A"), T("8C3C"), T("8D3C"), T("9013"), T("401F"), T("9113"), T("9213"), T("6942"), T("6C42"),
    T("6842"),
};
constexpr int kMaxDepth = 64;

struct Node {
    unsigned tag;
    size_t payload, size;  // payload offset in model.dat and its length
    std::vector<Node> children;
};

class Tree {
public:
    explicit Tree(const std::vector<std::uint8_t>& d) : d(d) {
        for (unsigned t : kContainers) containers.insert(t);
    }
    const std::vector<std::uint8_t>& d;
    std::unordered_set<unsigned> containers;

    unsigned u16(size_t p) const { return unsigned(d[p]) | (unsigned(d[p + 1]) << 8); }
    std::uint32_t u32(size_t p) const {
        std::uint32_t v;
        std::memcpy(&v, d.data() + p, 4);
        return v;
    }

    // Like the Python parse_tlv_recursive: records until one would run past `end`.
    std::vector<Node> parse(size_t start, size_t end, int depth) const {
        std::vector<Node> out;
        if (depth > kMaxDepth) throw std::runtime_error("TLV records nest too deep");
        size_t pos = start;
        while (end >= 6 && pos <= end - 6) {
            const unsigned tag = u16(pos);
            const std::uint32_t size = u32(pos + 2);
            const size_t ps = pos + 6, pe = ps + size;
            if (pe > end) break;
            Node n{tag, ps, size, {}};
            if (size > 0 && containers.count(tag)) n.children = parse(ps, pe, depth + 1);
            out.push_back(std::move(n));
            pos = pe;
        }
        return out;
    }

    // A container's payload counts as empty once it has children (as in the Python).
    std::pair<const std::uint8_t*, size_t> payload(const Node& n) const {
        if (!n.children.empty()) return {nullptr, 0};
        return {d.data() + n.payload, n.size};
    }
    std::string text(const Node& n) const {
        const auto [p, k] = payload(n);
        return p ? std::string(reinterpret_cast<const char*>(p), k) : std::string();
    }
};

long long varInt(const std::uint8_t* p, size_t len) {
    unsigned long long v = 0;
    for (size_t i = 0; i < len && i < 8; ++i) v |= (unsigned long long)p[i] << (8 * i);
    return (long long)v;
}

long long nodeInt(const Tree& t, const Node& n) {
    const auto [p, k] = t.payload(n);
    return p ? varInt(p, k) : 0;
}

const Node* findTag(const std::vector<Node>& nodes, unsigned tag) {  // pre-order, recursive
    for (const Node& n : nodes) {
        if (n.tag == tag) return &n;
        if (!n.children.empty())
            if (const Node* r = findTag(n.children, tag)) return r;
    }
    return nullptr;
}

const Node* directChild(const std::vector<Node>& nodes, unsigned tag) {
    for (const Node& n : nodes)
        if (n.tag == tag) return &n;
    return nullptr;
}

void findAll(const std::vector<Node>& nodes, unsigned tag, std::vector<const Node*>& out) {
    for (const Node& n : nodes) {
        if (n.tag == tag) out.push_back(&n);
        if (!n.children.empty()) findAll(n.children, tag, out);
    }
}

// DE05 child, or a DC05 child whose payload wraps a DE05; else the first id found deeper down.
bool entityId(const Tree& t, const Node& node, long long& id) {
    for (const Node& c : node.children) {
        if (c.tag == T("DE05")) {
            id = nodeInt(t, c);
            return true;
        }
        if (c.tag == T("DC05")) {
            const auto [p, k] = t.payload(c);
            if (p && k >= 6 && p[0] == 0xDE && p[1] == 0x05) {
                std::uint32_t len;
                std::memcpy(&len, p + 2, 4);
                id = varInt(p + 6, std::min<size_t>(len, k - 6));
                return true;
            }
        }
    }
    for (const Node& c : node.children)
        if (entityId(t, c, id)) return true;
    return false;
}

// DC05 payload -> id: a DE05 wrapper or the bare var-int.
long long entityKey(const Tree& t, const Node& dc05) {
    const auto [p, k] = t.payload(dc05);
    if (!p) return 0;
    if (k >= 6 && p[0] == 0xDE && p[1] == 0x05) {
        std::uint32_t len;
        std::memcpy(&len, p + 2, 4);
        return varInt(p + 6, std::min<size_t>(len, k - 6));
    }
    return varInt(p, k);
}

double f64(const std::uint8_t* p) {
    double v;
    std::memcpy(&v, p, 8);
    return v;
}

void extractGeometry(const Tree& t, const std::vector<Node>& elements, Entities& b) {
    for (const Node& el : elements) {
        const unsigned tag = el.tag;
        if (tag == T("C409")) {
            long long id;
            const Node* c509 = findTag(el.children, T("C509"));
            if (entityId(t, el, id) && c509) {
                const auto [p, k] = t.payload(*c509);
                if (p && k >= 24) b.vertices[id] = {f64(p), f64(p + 8), f64(p + 16)};
            }
        } else if (tag == T("B80B")) {
            long long id;
            if (!entityId(t, el, id)) continue;
            const Node* n1 = findTag(el.children, T("B90B"));
            const Node* n2 = findTag(el.children, T("BA0B"));
            if (!n1 || !n2) continue;
            if (!b.edges.count(id)) b.edgeOrder.push_back(id);
            b.edges[id] = {nodeInt(t, *n1), nodeInt(t, *n2)};
            if (const Node* d007 = directChild(el.children, T("D007"))) {
                if (const Node* d307 = directChild(d007->children, T("D307"))) {
                    const auto [p, k] = t.payload(*d307);
                    if (p && k) b.edgeFlags[id] = p[0];
                }
                if (const Node* d207 = directChild(d007->children, T("D207"))) b.edgeLayers[id] = nodeInt(t, *d207);
            }
        } else if (tag == T("AC0D")) {
            long long id;
            if (!entityId(t, el, id)) continue;
            Face f;
            if (const Node* ae0d = findTag(el.children, T("AE0D"))) {
                std::vector<const Node*> loops;
                findAll(ae0d->children, T("9411"), loops);
                for (const Node* ln : loops) {
                    std::vector<const Node*> coNodes;
                    findAll(ln->children, T("A00F"), coNodes);
                    std::vector<std::pair<Id, int>> co;
                    for (const Node* cn : coNodes) {
                        const auto [p, k] = t.payload(*cn);
                        if (!p) continue;
                        bool haveEdge = false, haveOrient = false;
                        long long edge = 0, orient = 0;
                        size_t sp = 0;
                        while (k >= 6 && sp < k - 6) {
                            const unsigned st = unsigned(p[sp]) | (unsigned(p[sp + 1]) << 8);
                            std::uint32_t ss;
                            std::memcpy(&ss, p + sp + 2, 4);
                            if (sp + 6 + ss <= k) {
                                if (st == T("A10F")) edge = varInt(p + sp + 6, ss), haveEdge = true;
                                else if (st == T("A20F")) orient = varInt(p + sp + 6, ss), haveOrient = true;
                            }
                            sp += 6 + ss;
                        }
                        if (haveEdge && haveOrient) co.push_back({edge, orient == 0 ? 1 : -1});
                    }
                    if (!co.empty()) f.loops.push_back(std::move(co));
                }
            }
            if (const Node* d007 = directChild(el.children, T("D007"))) {
                if (const Node* d107 = directChild(d007->children, T("D107"))) f.material = nodeInt(t, *d107);
                if (const Node* d207 = directChild(d007->children, T("D207"))) f.layer = nodeInt(t, *d207);
                if (const Node* d307 = directChild(d007->children, T("D307"))) {
                    const auto [p, k] = t.payload(*d307);
                    if (p && k) f.hidden = (p[0] & 0x01) != 0;
                }
            }
            if (const Node* af0d = directChild(el.children, T("AF0D"))) f.backMaterial = nodeInt(t, *af0d);
            if (!b.faces.count(id)) b.faceOrder.push_back(id);
            b.faces[id] = std::move(f);
        } else if (tag == T("6419")) {
            const std::vector<Node> self{el};
            const std::vector<Node>& search = el.children.empty() ? self : el.children;
            Instance in;
            const Node* def = findTag(search, T("6719"));
            const Node* mat = findTag(search, T("6619"));
            if (!def) continue;
            in.definition = nodeInt(t, *def);
            if (mat) {
                const auto [p, k] = t.payload(*mat);
                if (p && k >= 104)
                    for (int i = 0; i < 13; ++i) in.m[size_t(i)] = f64(p + 8 * i);
            } else {
                in.m = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
            }
            if (const Node* d007 = directChild(el.children, T("D007"))) {
                if (const Node* d107 = directChild(d007->children, T("D107"))) in.material = nodeInt(t, *d107);
                if (const Node* d207 = directChild(d007->children, T("D207"))) in.layer = nodeInt(t, *d207);
                if (const Node* d307 = directChild(d007->children, T("D307"))) {
                    const auto [p, k] = t.payload(*d307);
                    if (p && k) in.hidden = (p[0] & 0x01) != 0;
                }
            }
            b.instances.push_back(in);
        } else if (!el.children.empty()) {
            extractGeometry(t, el.children, b);
        }
    }
}

void walk(const Tree& t, const std::vector<Node>& nodes, Model& m, std::unordered_map<long long, std::string>& matNames,
          std::unordered_map<std::string, long long>& layerByName) {
    for (const Node& el : nodes) {
        if (el.tag == T("993A")) {
            for (const Node& c : el.children) {
                if (c.tag != T("8C3C")) continue;
                const Node* dc05 = findTag(c.children, T("DC05"));
                const Node* name = findTag(c.children, T("8D3C"));
                if (!dc05 || !name) continue;
                Layer l;
                l.name = t.text(*name);
                if (const Node* h = findTag(c.children, T("8E3C"))) {
                    const auto [p, k] = t.payload(*h);
                    l.hidden = p && k && p[0] == 1;
                }
                const long long id = entityKey(t, *dc05);
                layerByName[l.name] = id;
                m.layers[id] = l;
            }
        } else if (el.tag == T("C832")) {
            const Node* dc05 = findTag(el.children, T("DC05"));
            const Node* name = findTag(el.children, T("CC32"));
            if (dc05 && name) matNames[entityKey(t, *dc05)] = t.text(*name);
        } else if (el.tag == T("7C15")) {
            Definition d;
            for (const Node& c : el.children) {
                if (c.tag == T("7E15")) d.name = t.text(c);
                else if (c.tag == T("8315")) d.isGroup = nodeInt(t, c) == 1;
            }
            long long id;
            if (entityId(t, el, id)) {
                extractGeometry(t, el.children, d.ents);
                m.definitions[id] = std::move(d);
            }
        }
        if (!el.children.empty()) walk(t, el.children, m, matNames, layerByName);
    }
}

// The few XML attributes needed from materials/<name>/material.xml.
std::string xmlAttr(const std::string& xml, size_t elem, const std::string& name) {
    const size_t end = xml.find('>', elem);
    const std::string key = " " + name + "=\"";
    const size_t at = xml.find(key, elem);
    if (at == std::string::npos || at > end) return "";
    const size_t v = at + key.size(), q = xml.find('"', v);
    if (q == std::string::npos) return "";
    std::string s = xml.substr(v, q - v), out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&') {
            static const std::pair<const char*, char> ents[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
            bool done = false;
            for (const auto& [e, c] : ents)
                if (s.compare(i, std::strlen(e), e) == 0) {
                    out += c;
                    i += std::strlen(e) - 1;
                    done = true;
                    break;
                }
            if (done) continue;
        }
        out += s[i];
    }
    return out;
}

}  // namespace

bool readVff(const std::vector<std::uint8_t>& data, Model& m, std::string& error) {
    if (data.size() < 4 || data[0] != 0xFF || data[1] != 0xFE || data[2] != 0xFF || data[3] != 0x0E) {
        error = "This is not a SketchUp file.";
        return false;
    }
    // version: the string record after the first one, "{24.0.594}"
    for (size_t i = 4; i + 4 < std::min<size_t>(data.size(), 512); ++i)
        if (data[i] == 0xFF && data[i + 1] == 0xFE && data[i + 2] == 0xFF) {
            std::string s;
            for (size_t k = i + 4; k + 1 < std::min<size_t>(data.size(), i + 204); k += 2) s += char(data[k]);
            const size_t lb = s.find('{'), rb = s.find('}');
            if (lb != std::string::npos && rb != std::string::npos && rb > lb) m.version = s.substr(lb, rb - lb + 1);
            break;
        }

    std::vector<std::uint8_t> md;
    std::string zerr;
    if (!inflate::zipEntry(data, "model.dat", md, zerr)) {
        error = "This SketchUp file could not be read: " + zerr + ".";
        return false;
    }

    // Material colors from materials/*/material.xml, by material name.
    std::unordered_map<std::string, Material> byName;
    for (const std::string& name : inflate::zipNames(data)) {
        if (name.rfind("materials/", 0) != 0 || name.size() < 12 || name.compare(name.size() - 12, 12, "material.xml") != 0) continue;
        std::vector<std::uint8_t> x;
        std::string e;
        if (!inflate::zipEntry(data, name, x, e)) continue;
        const std::string xml(x.begin(), x.end());
        const size_t el = xml.find("<mat:material");
        if (el == std::string::npos) continue;
        Material mat;
        mat.name = xmlAttr(xml, el, "name");
        auto num = [&](const char* a, int def) {
            const std::string v = xmlAttr(xml, el, a);
            return v.empty() ? def : std::atoi(v.c_str());
        };
        mat.r = std::uint8_t(num("colorRed", 128));
        mat.g = std::uint8_t(num("colorGreen", 128));
        mat.b = std::uint8_t(num("colorBlue", 128));
        if (xmlAttr(xml, el, "useTrans") == "1") mat.opacity = std::clamp(1.0 - std::atof(xmlAttr(xml, el, "trans").c_str()), 0.0, 1.0);
        byName[mat.name] = mat;
    }

    try {
        const Tree t(md);
        std::vector<std::pair<unsigned, std::pair<size_t, size_t>>> headers;  // tag, (offset, size)
        auto scan = [&](size_t start, size_t end) {
            headers.clear();
            size_t pos = start;
            while (end >= 6 && pos <= end - 6) {
                const std::uint32_t size = t.u32(pos + 2);
                if (pos + 6 + size > end) break;
                headers.push_back({t.u16(pos), {pos, size}});
                pos += 6 + size;
            }
        };
        scan(0, md.size());
        if (headers.size() == 1 && headers[0].first == T("F401")) {
            const auto [off, size] = headers[0].second;
            scan(off + 6, off + 6 + size);
        }
        std::unordered_map<long long, std::string> matNames;
        std::unordered_map<std::string, long long> layerByName;
        for (const auto& [tag, span] : headers) {
            const std::vector<Node> nodes = t.parse(span.first, span.first + 6 + span.second, 0);
            if (nodes.empty()) continue;
            walk(t, nodes, m, matNames, layerByName);
            if (tag == T("F601")) extractGeometry(t, nodes[0].children, m.root);
        }
        for (const auto& [id, name] : matNames) {
            const auto it = byName.find(name);
            Material mat = it != byName.end() ? it->second : Material{};
            mat.name = name;
            m.materials[id] = mat;
        }
    } catch (const std::exception& e) {
        error = std::string("This SketchUp file could not be read: ") + e.what() + ".";
        return false;
    }
    return true;
}

}  // namespace skp
