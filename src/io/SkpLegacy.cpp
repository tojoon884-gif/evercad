// Reader for classic SketchUp files (SketchUp 3 to 2020): one uncompressed MFC CArchive object stream.
//
// A C++ port of the reader in OpenSKP (openskp/legacy.py, MIT license, https://github.com/iamahsanmehmood/openskp;
// see THIRD_PARTY.md). The structure and the names follow the Python so the two can be compared function by
// function; the comments that explain the format's quirks are condensed from it. Only what the importer needs is
// kept from each record (geometry, materials, layers, placements); everything else is read and dropped, because
// the stream can only be followed by reading every record in full.

#include "io/SkpModel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace skp {
namespace {

struct LegacyError {
    size_t pos;
    std::string msg;
};

const char kStrMarker[3] = {char(0xFF), char(0xFE), char(0xFF)};
constexpr int kMaxDepth = 64;
constexpr int kFirstV4 = 4;
constexpr int kFirstDibObject = 6;
constexpr int kFirstSinglePreambleLineStyle = 20;
constexpr int kFirstNamedInstance = 5;

std::string utf16ToUtf8(const std::uint8_t* p, size_t units) {
    std::string out;
    out.reserve(units);
    for (size_t i = 0; i < units; ++i) {
        unsigned c = unsigned(p[2 * i]) | (unsigned(p[2 * i + 1]) << 8);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < units) {
            const unsigned c2 = unsigned(p[2 * i + 2]) | (unsigned(p[2 * i + 3]) << 8);
            if (c2 >= 0xDC00 && c2 < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00);
                ++i;
            } else {
                c = 0xFFFD;
            }
        } else if (c >= 0xD800 && c < 0xE000) {
            c = 0xFFFD;
        }
        if (c < 0x80) out += char(c);
        else if (c < 0x800) out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
        else if (c < 0x10000) out += char(0xE0 | (c >> 12)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
        else out += char(0xF0 | (c >> 18)), out += char(0x80 | ((c >> 12) & 0x3F)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
    }
    return out;
}

// ----------------------------------------------------------------------------- byte cursor

struct R {
    const std::uint8_t* d;
    size_t n;
    size_t pos;

    [[noreturn]] void fail(const std::string& what) const { throw LegacyError{pos, what}; }
    void need(size_t k) const {
        if (pos + k > n) fail("unexpected end of data");
    }
    unsigned u8() {
        need(1);
        return d[pos++];
    }
    unsigned u16() {
        need(2);
        const unsigned v = unsigned(d[pos]) | (unsigned(d[pos + 1]) << 8);
        pos += 2;
        return v;
    }
    std::uint32_t u32() {
        need(4);
        std::uint32_t v;
        std::memcpy(&v, d + pos, 4);
        pos += 4;
        return v;
    }
    double f64() {
        need(8);
        double v;
        std::memcpy(&v, d + pos, 8);
        pos += 8;
        return v;
    }
    void f64s(double* out, int k) {
        for (int i = 0; i < k; ++i) out[i] = f64();
    }
    const std::uint8_t* raw(long long k) {
        if (k < 0 || pos + size_t(k) > n) fail("unexpected end of data");
        const std::uint8_t* p = d + pos;
        pos += size_t(k);
        return p;
    }
    bool peekIs(const char* s, size_t k) const { return pos + k <= n && std::memcmp(d + pos, s, k) == 0; }
    unsigned peekU16() const {
        need(2);
        return unsigned(d[pos]) | (unsigned(d[pos + 1]) << 8);
    }
    std::string utf16() {
        if (!peekIs(kStrMarker, 3)) fail("expected a string record");
        pos += 3;
        std::uint32_t len = u8();
        if (len == 0xFF) {
            len = u16();
            if (len == 0xFFFF) len = u32();
        }
        const std::uint8_t* p = raw(2ll * len);
        return utf16ToUtf8(p, len);
    }
};

// Helpers on the whole buffer (Python slices that silently come out short at the end compare false here too).
struct Buf {
    const std::uint8_t* d;
    size_t n;
    bool has(size_t at, const char* s, size_t k) const { return at + k <= n && std::memcmp(d + at, s, k) == 0; }
    bool u16At(size_t at, unsigned& v) const {
        if (at + 2 > n) return false;
        v = unsigned(d[at]) | (unsigned(d[at + 1]) << 8);
        return true;
    }
    bool u32At(size_t at, std::uint32_t& v) const {
        if (at + 4 > n) return false;
        std::memcpy(&v, d + at, 4);
        return true;
    }
    // First occurrence of the 3-byte string marker in [from, to), or -1.
    long long findMarker(size_t from, size_t to) const {
        to = std::min(to, n);
        for (size_t i = from; i + 3 <= to; ++i)
            if (d[i] == 0xFF && d[i + 1] == 0xFE && d[i + 2] == 0xFF) return (long long)i;
        return -1;
    }
};

// ----------------------------------------------------------------------------- decoded objects

enum class K {
    None, Vertex, Edge, Curve, ArcCurve, EdgeUse, Loop, Face, Attrs, Dict, Layer, LineStyle, Material, Dib, Ftc,
    Camera, Thumbnail, Image, Relationship, CLine, CPoint, Section, Font, Dimension, Text, Definition, Instance
};

struct Obj;
using ObjP = std::shared_ptr<Obj>;

struct DrawBase {
    unsigned mat = 0, hidden = 0, soft = 0, smooth = 0, layer = 0;
};

struct Ent {
    long long slot;
    int cls;  // class id (see Archive::className)
    ObjP val;
};

struct Obj {
    K k = K::None;
    DrawBase db;
    double xyz[3] = {0, 0, 0};       // vertex
    long long v1 = -1, v2 = -1;      // edge
    long long edge = -1;             // edge use
    int sense = 0;
    std::vector<ObjP> items;         // loop: its edge uses; face: its loops; attrs: children
    unsigned backMat = 0;            // face
    ObjP attrs;                      // face / definition / instance attribute container
    std::string name;                // layer, material, definition, instance
    bool hidden = false;             // layer
    std::uint8_t rgba[4] = {128, 128, 128, 255};  // layer, material
    double opacity = 0;              // material (stored as transparency)
    unsigned useOpacity = 0;
    long long def = -1;              // instance / image: definition slot
    double xf[13] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::vector<Ent> ents;           // definition
    bool isGroup = false;
};

struct SlotEntry {
    bool isClass;
    int cls;
    ObjP val;
};

struct Ref {
    long long slot = -1;  // -1 = null reference
    int cls = 0;          // 0 = none
    ObjP val;
};

// Class ids. 0 = none; the specials stand for references into parts of the file the walk never visits.
enum ClassId : int {
    C_None = 0, C_Premodel, C_Reserved,
    C_CVertex, C_CEdge, C_CCurve, C_CArcCurve, C_CEdgeUse, C_CLoop, C_CFace, C_CLayer, C_CMaterial, C_CDib,
    C_CAttributeContainer, C_CAttributeNamed, C_CCamera, C_CThumbnail, C_CRelationship, C_CComponentDefinition,
    C_CImage, C_CComponentInstance, C_CGroup, C_CFaceTextureCoords, C_CConstructionLine, C_CConstructionPoint,
    C_CSectionPlane, C_CSkFont, C_CDimensionLinear, C_CText, C_CCustomLineStyle, C_FirstUnknown
};

const char* const kClassNames[] = {
    "", "premodel", "reserved",
    "CVertex", "CEdge", "CCurve", "CArcCurve", "CEdgeUse", "CLoop", "CFace", "CLayer", "CMaterial", "CDib",
    "CAttributeContainer", "CAttributeNamed", "CCamera", "CThumbnail", "CRelationship", "CComponentDefinition",
    "CImage", "CComponentInstance", "CGroup", "CFaceTextureCoords", "CConstructionLine", "CConstructionPoint",
    "CSectionPlane", "CSkFont", "CDimensionLinear", "CText", "CCustomLineStyle",
};

// ----------------------------------------------------------------------------- the archive

class Archive;
ObjP readFor(Archive& ar, R& r, int cls);  // dispatches to the record readers below

class Archive {
public:
    Archive(const std::vector<std::uint8_t>& data, int ver) : buf{data.data(), data.size()}, r{data.data(), data.size(), 0}, ver(ver), hasPid(ver >= 17) {
        for (int i = 0; i < C_FirstUnknown; ++i) classIds[kClassNames[i]] = i;
        names.assign(kClassNames, kClassNames + C_FirstUnknown);
    }

    Buf buf;
    R r;
    int ver;
    bool hasPid;
    std::unordered_map<long long, SlotEntry> slots;
    std::unordered_map<int, long long> classSlot, firstClassSlot;
    std::unordered_map<long long, long long> pids;
    long long currentObjSlot = -1;
    long long nextSlot = 0;
    long long walkBase = 0;
    std::optional<long long> currentLoop;
    bool inEntityList = false;
    bool seenLineStyle = false;
    std::vector<std::pair<long long, long long>> burns;  // (file band start, width)
    long long cumDelta = 0;
    std::optional<long long> annotWatermark;
    std::vector<long long> burnStack;
    bool rootStoppedEarly = false;
    int unreadRootEntities = 0;
    std::vector<std::vector<long long>> inlineStack;
    int depth = 0;
    std::optional<int> clineTail;

    std::unordered_map<std::string, int> classIds;
    std::vector<std::string> names;

    int classId(const std::string& name) {
        auto it = classIds.find(name);
        if (it != classIds.end()) return it->second;
        const int id = int(names.size());
        names.push_back(name);
        classIds[name] = id;
        return id;
    }
    const std::string& className(int id) const { return names[size_t(id)]; }
    std::optional<long long> classSlotOf(int cls) const {
        auto it = classSlot.find(cls);
        if (it == classSlot.end()) return std::nullopt;
        return it->second;
    }
    const SlotEntry* slot(long long s) const {
        auto it = slots.find(s);
        return it == slots.end() ? nullptr : &it->second;
    }

    long long alloc(SlotEntry e) {
        const long long s = nextSlot++;
        slots[s] = std::move(e);
        return s;
    }

    Ref readObject(R& rr, int expect = 0) {
        const unsigned tag = rr.u16();
        if (tag == 0) return Ref{};
        if (tag == 0x7FFF) {
            const std::uint32_t big = rr.u32();
            if (big & 0x80000000u) return newOfClass(rr, big & 0x7FFFFFFFu, expect);
            return backref(big, rr);
        }
        if (tag == 0xFFFF) {
            const unsigned schema = rr.u16();
            (void)schema;
            const unsigned namelen = rr.u16();
            if (namelen > 40) rr.fail("implausible class name length");
            const std::uint8_t* p = rr.raw(namelen);
            const int cls = classId(std::string(reinterpret_cast<const char*>(p), namelen));
            const long long s = alloc({true, cls, nullptr});
            classSlot[cls] = s;
            firstClassSlot.emplace(cls, s);
            return newObj(rr, cls);
        }
        if (tag & 0x8000) return newOfClass(rr, tag & 0x7FFF, expect);
        return backref(tag, rr);
    }

    Ref newOfClass(R& rr, long long cslot, int expect) {
        auto it = slots.find(cslot);
        if (it == slots.end()) {
            if (!expect) rr.fail("class-ref to unknown slot " + std::to_string(cslot));
            // a class defined in the unwalked pre-model region: learn it from context
            slots[cslot] = {true, expect, nullptr};
            classSlot[expect] = cslot;
            it = slots.find(cslot);
        }
        if (!it->second.isClass) rr.fail("class-ref to non-class slot " + std::to_string(cslot) + " (" + className(it->second.cls) + ")");
        return newObj(rr, it->second.cls);
    }

    Ref newObj(R& rr, int cls) {
        if (depth >= kMaxDepth) rr.fail("object nesting exceeds maximum depth");
        inEntityList = false;
        const long long s = alloc({false, cls, nullptr});
        const long long prevSlot = currentObjSlot;
        currentObjSlot = s;
        ++depth;
        ObjP v;
        try {
            v = readFor(*this, rr, cls);
        } catch (...) {
            --depth;
            currentObjSlot = prevSlot;
            throw;
        }
        --depth;
        currentObjSlot = prevSlot;
        slots[s].val = v;
        if (cls == C_CDimensionLinear || cls == C_CText) annotWatermark = nextSlot;
        return Ref{s, cls, v};
    }

    std::optional<long long> translateRef(long long s) const {
        long long offset = 0;
        for (const auto& [start, width] : burns) {
            if (s < start) break;
            if (s < start + width) return std::nullopt;
            offset += width;
        }
        return s - offset;
    }

    Ref backref(long long s, R& rr) {
        if (!burns.empty() && s >= burns[0].first) {
            const auto w = translateRef(s);
            if (!w) return Ref{s, C_Reserved, nullptr};  // a phantom (burned) connection-point index
            s = *w;
        }
        const SlotEntry* e = slot(s);
        if (!e) {
            if (s < walkBase) return Ref{s, C_Premodel, nullptr};  // into the unwalked pre-model region
            rr.fail("back-ref to unwalked slot " + std::to_string(s));
        }
        if (e->isClass) rr.fail("back-ref to class slot " + std::to_string(s));
        return Ref{s, e->cls, e->val};
    }

    bool isClassRef(size_t p, long long cslot) const {
        unsigned t;
        if (cslot < 0x7FFF) return buf.u16At(p, t) && t == (0x8000u | unsigned(cslot));
        std::uint32_t big;
        return buf.u16At(p, t) && t == 0x7FFF && buf.u32At(p + 2, big) && big == (0x80000000u | std::uint32_t(cslot));
    }

    bool clayerRecordAt(size_t at, bool unmatchedClassRef = false) const {
        unsigned tag;
        if (!buf.u16At(at, tag)) return false;
        unsigned six;
        if (tag == 0xFFFF && at + 12 <= buf.n && buf.u16At(at + 4, six) && six == 6 && buf.has(at + 6, "CLayer", 6)) return true;
        const auto lay = classSlotOf(C_CLayer);
        if (lay && isClassRef(at, *lay)) return true;
        return unmatchedClassRef && (tag & 0x8000) && tag != 0xFFFF;
    }

    void readClayerLineStyle(R& rr) {
        if (rr.pos + 2 > buf.n) return;
        const unsigned tag = rr.peekU16();
        const bool probing = walkBase >= (1ll << 20);
        if (tag == 0xFFFF) {
            const size_t at = rr.pos + 4;
            const char len[2] = {16, 0};
            if (!buf.has(at, len, 2) || !buf.has(at + 2, "CCustomLineStyle", 16)) return;
        } else if (tag & 0x8000) {
            auto cs = classSlotOf(C_CCustomLineStyle);
            const auto lay = classSlotOf(C_CLayer);
            const auto it0 = firstClassSlot.find(C_CLayer);
            if (cs && lay && it0 != firstClassSlot.end()) *cs += *lay - it0->second;
            if (!cs || *cs != (long long)(tag & 0x7FFF)) return;
        } else if (tag == 0 || tag == 0x7FFF) {
            return;
        } else if (probing) {
            if (!seenLineStyle) return;
        } else {
            const SlotEntry* e = slot(tag);
            if (!e || e->isClass || e->cls != C_CCustomLineStyle) return;
        }
        readObject(rr, C_CCustomLineStyle);
    }

    void skipClayerColourExt(R& rr) {
        const size_t pad = 12, ext = 16;
        if (rr.pos + ext + 2 > buf.n) return;
        for (size_t i = 0; i < pad; ++i)
            if (buf.d[rr.pos + i] != 0) return;
        if (clayerRecordAt(rr.pos + ext, true)) rr.pos += ext;
    }

    bool definitionStartsAt(size_t at) const;

    void skipClayerParentRef(R& rr, long long selfSlot) {
        unsigned a = 0, b = 0;
        if (rr.pos + 4 > buf.n || selfSlot < 0) return;
        buf.u16At(rr.pos, a);
        buf.u16At(rr.pos + 2, b);
        if (!a || (a & 0x8000) || a == 0x7FFF || (long long)a == selfSlot) return;
        if (!b || (b & 0x8000) || b == 0x7FFF) return;
        const SlotEntry* ea = slot(a);
        const SlotEntry* eb = slot(b);
        if (!ea || !eb || ea->isClass || eb->isClass) return;
        if (ea->cls != C_CLayer || eb->cls != C_CLayer) return;
        if (rr.pos + 6 < buf.n && definitionStartsAt(rr.pos + 6)) return;
        rr.pos += 2;
    }

    void collectTrailingLayers(R& rr, std::vector<long long>* slotsOut, std::vector<std::pair<long long, ObjP>>* layersOut,
                               bool unmatchedClassRef = false) {
        while (rr.pos + 2 <= buf.n) {
            const unsigned tag = rr.peekU16();
            if (tag == 0) {
                rr.pos += 2;
                continue;
            }
            if (!clayerRecordAt(rr.pos, unmatchedClassRef)) break;
            const Ref ref = readObject(rr, C_CLayer);
            if (ref.val) {
                if (slotsOut) slotsOut->push_back(ref.slot);
                if (layersOut) layersOut->push_back({ref.slot, ref.val});
            }
        }
    }
};

bool Archive::definitionStartsAt(size_t at) const {
    if (buf.has(at, "\xFF\xFF", 2) && buf.has(at + 6, "CComponentDefinition", 20)) return true;
    const auto defCls = classSlotOf(C_CComponentDefinition);
    return defCls && isClassRef(at, *defCls);
}

bool plausibleListTag(const Archive& ar, size_t at) {
    unsigned t;
    if (!ar.buf.u16At(at, t)) return false;
    if (t == 0 || t == 0x7FFF || t == 0xFFFF) return true;
    if (t & 0x8000) {
        const SlotEntry* e = ar.slot(t & 0x7FFF);
        return e && e->isClass;
    }
    return (long long)t < ar.nextSlot;
}

// SketchUp 2020 writes an undocumented filler (an empty UTF-16 string + zero padding) ahead of some counts; when a
// count reads implausible, look for that filler just ahead and take the first plausible count behind it.
std::optional<std::uint32_t> retryCountAfterV20Filler(R& r, size_t countPos, std::uint32_t limit, const Archive* ar) {
    const Buf b{r.d, r.n};
    long long markerAt = -1;
    for (size_t i = countPos; i < std::min(countPos + 12, b.n >= 3 ? b.n - 3 : 0); ++i)
        if (b.has(i, kStrMarker, 3)) {
            markerAt = (long long)i;
            break;
        }
    if (markerAt < 0) return std::nullopt;
    if (size_t(markerAt) + 3 >= b.n || b.d[markerAt + 3] != 0) return std::nullopt;  // non-empty string: real data
    size_t at = size_t(markerAt) + 4;
    while (at < b.n && b.d[at] == 0) ++at;
    for (size_t back = 0; back < 4; ++back) {
        if (at < back) continue;
        const size_t at2 = at - back;
        if (at2 < size_t(markerAt) + 4 || at2 + 4 > b.n) continue;
        std::uint32_t count;
        b.u32At(at2, count);
        if (!(count > 0 && count <= limit)) continue;
        if (ar && !plausibleListTag(*ar, at2 + 4)) continue;
        r.pos = at2 + 4;
        return count;
    }
    return std::nullopt;
}

std::optional<size_t> v20FillerBeforeEmptyRoot(const Buf& b, size_t countPos) {
    long long i = -1;
    for (size_t k = countPos; k < std::min(countPos + 12, b.n >= 3 ? b.n - 3 : 0); ++k)
        if (b.has(k, kStrMarker, 3)) {
            i = (long long)k;
            break;
        }
    if (i < 0) return std::nullopt;
    if (b.d[i + 3] != 0) return std::nullopt;
    const size_t rootCountAt = size_t(i) + 4 + 13;
    if (rootCountAt + 4 > b.n) return std::nullopt;
    for (size_t k = size_t(i) + 3; k < rootCountAt + 4; ++k)
        if (b.d[k] != 0) return std::nullopt;
    return rootCountAt;
}

// ----------------------------------------------------------------------------- shared record blocks

struct Pre {
    ObjP attrs;
    long long attrsSlot = -1;
    long long pid = 0;
};

Pre preamble(Archive& ar, R& r) {
    const Ref a = ar.readObject(r, C_CAttributeContainer);
    long long pid = 0;
    if (ar.hasPid) {
        const unsigned mask = r.u8();
        for (int bit = 0; bit < 8; ++bit)
            if (mask & (1u << bit)) pid |= (long long)r.u8() << (8 * bit);
    }
    if (pid && ar.currentObjSlot >= 0) ar.pids.emplace(ar.currentObjSlot, pid);
    return Pre{a.val, a.slot, pid};
}

Pre earlyPreamble(Archive& ar, R& r) {
    if (ar.ver < kFirstV4) return Pre{};
    return preamble(ar, r);
}

DrawBase drawbase(Archive& ar, R& r) {
    const std::uint8_t* b = r.raw(ar.ver < kFirstV4 ? 5 : (ar.ver < 5 ? 7 : 8));
    const auto layCls = ar.classSlotOf(C_CLayer);
    const unsigned tag = r.peekU16();
    unsigned layer = 0;
    if (layCls && tag == (0x8000u | unsigned(*layCls))) {
        ar.readObject(r, C_CLayer);  // the layer written by object: keep the default id
    } else if (tag == 0x7FFF) {
        r.u16();
        const std::uint32_t big = r.u32();
        if (big & 0x80000000u) r.fail("drawbase layer: unexpected class");
    } else {
        layer = r.u16();
    }
    DrawBase db;
    db.layer = layer;
    if (ar.ver < kFirstV4) return db;
    db.mat = unsigned(b[0]) | (unsigned(b[1]) << 8);
    db.hidden = b[2];
    db.soft = b[5];
    db.smooth = b[6];
    return db;
}

ObjP make(K k) {
    auto o = std::make_shared<Obj>();
    o->k = k;
    return o;
}

// ----------------------------------------------------------------------------- entity readers

ObjP readVertex(Archive& ar, R& r) {
    earlyPreamble(ar, r);
    ObjP o = make(K::Vertex);
    r.f64s(o->xyz, 3);
    return o;
}

ObjP readEdge(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::Edge);
    o->db = drawbase(ar, r);
    const Ref a = ar.readObject(r, C_CVertex);
    if (a.cls != C_CVertex) r.fail("edge vertex pointer resolved to " + ar.className(a.cls));
    const Ref b = ar.readObject(r, C_CVertex);
    if (b.cls != C_CVertex) r.fail("edge vertex pointer resolved to " + ar.className(b.cls));
    const Ref c = ar.readObject(r);
    if (c.cls != C_None && c.cls != C_CCurve && c.cls != C_CArcCurve) r.fail("edge curve pointer resolved to " + ar.className(c.cls));
    o->v1 = a.slot;
    o->v2 = b.slot;
    return o;
}

ObjP readCurve(Archive& ar, R& r) {
    preamble(ar, r);
    r.u8();
    r.u32();
    return make(K::Curve);
}

ObjP readArcCurve(Archive& ar, R& r) {
    preamble(ar, r);
    r.raw(5);
    double v[14];
    r.f64s(v, 14);
    return make(K::ArcCurve);
}

// An annotation's connection points are mapped into the store map without any bytes being written, so later
// back-references run ahead of the walk: remember the band and translate references through it.
void registerBurn(Archive& ar, long long delta) {
    ar.burns.push_back({*ar.annotWatermark + ar.cumDelta, delta});
    ar.cumDelta += delta;
    ar.annotWatermark.reset();
    if (!ar.burnStack.empty()) ar.burnStack.back() += 1;
}

ObjP readEdgeUse(Archive& ar, R& r) {
    earlyPreamble(ar, r);
    ObjP o = make(K::EdgeUse);
    o->edge = ar.readObject(r, C_CEdge).slot;
    o->sense = int(r.u8());
    const size_t p0 = r.pos;
    const unsigned tag = r.u16();
    std::optional<long long> ps;
    if (tag == 0x7FFF) {
        const std::uint32_t big = r.u32();
        if (big & 0x80000000u) r.fail("edge-use parent is a new object");
        ps = big;
    } else if (tag == 0xFFFF || (tag & 0x8000)) {
        r.fail("edge-use parent is a new object");
    } else if (tag) {
        ps = tag;
    }
    std::optional<long long> expected;
    if (ar.currentLoop) expected = *ar.currentLoop + ar.cumDelta;
    if (ps != expected) {
        const long long delta = (ps && expected) ? *ps - *expected : 0;
        if (delta > 0 && delta <= 4096 && ar.annotWatermark) {
            registerBurn(ar, delta);
        } else {
            r.pos = p0;
            r.fail("edge-use parent slot != current loop");
        }
    }
    return o;
}

ObjP readLoop(Archive& ar, R& r) {
    const long long mySlot = ar.nextSlot - 1;
    const auto prev = ar.currentLoop;
    ar.currentLoop = mySlot;
    earlyPreamble(ar, r);
    r.raw(2);
    ObjP o = make(K::Loop);
    while (true) {
        if (r.peekU16() == 0) {
            r.pos += 2;
            break;
        }
        o->items.push_back(ar.readObject(r, C_CEdgeUse).val);
    }
    ar.currentLoop = prev;
    return o;
}

ObjP readFace(Archive& ar, R& r) {
    const Pre pre = preamble(ar, r);
    ObjP o = make(K::Face);
    o->db = drawbase(ar, r);
    if (ar.ver < kFirstV4 && pre.attrs && pre.attrs->k == K::Material) {
        o->db.mat = unsigned(pre.attrsSlot);  // SketchUp 3: the opening pointer is the face's material
    } else {
        o->attrs = pre.attrs;
    }
    double plane[4];
    r.f64s(plane, 4);
    const std::uint32_t nloops = r.u32();
    if (nloops > 10000) r.fail("implausible loop count");
    for (std::uint32_t i = 0; i < nloops; ++i) o->items.push_back(ar.readObject(r, C_CLoop).val);
    o->backMat = r.u16();
    return o;
}

ObjP readAttrContainer(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::Attrs);
    while (true) {
        if (r.peekU16() == 0) {
            r.pos += 2;
            break;
        }
        o->items.push_back(ar.readObject(r, C_CAttributeNamed).val);
    }
    return o;
}

void skipTyped(R& r, unsigned t, int depth) {
    switch (t) {
    case 0x00: return;
    case 0x04: r.raw(4); return;
    case 0x06: r.f64(); return;
    case 0x07: r.u8(); return;
    case 0x09: r.u32(); return;
    case 0x0A: r.utf16(); return;
    case 0x0C: r.f64(); return;
    case 0x0B: {
        if (depth >= kMaxDepth) r.fail("attribute array nesting exceeds maximum depth");
        const std::uint32_t n = r.u32();
        if (n > 100000) r.fail("implausible attr array count");
        for (std::uint32_t i = 0; i < n; ++i) skipTyped(r, r.u8(), depth + 1);
        return;
    }
    case 0x11:
    case 0x12: r.raw(24); return;
    default: r.fail("unknown attribute value type");
    }
}

ObjP readAttrNamed(Archive& ar, R& r) {
    preamble(ar, r);
    r.raw(4);
    r.utf16();  // dictionary name
    while (true) {
        const std::string key = r.utf16();
        if (key.empty()) break;
        skipTyped(r, r.u8(), 0);
    }
    if (ar.ver >= 7) r.u32();  // a v7+ trailer; SketchUp 6 ends at the empty key
    return make(K::Dict);
}

struct TextureBlock {
    std::uint8_t rgba[4];
    double opacity;
    unsigned useOpacity;
};

ObjP readDib(Archive& ar, R& r);

TextureBlock textureBlock(Archive& ar, R& r) {
    if (ar.ver < kFirstDibObject) {
        readDib(ar, r);  // SketchUp 3-5: a bare image record, no object
    } else {
        r.pos -= 1;  // the flag was read as a u16: its high byte opens the texture's entity preamble
        preamble(ar, r);
        const Ref d = ar.readObject(r, C_CDib);
        if (!d.val || d.val->k != K::Dib) r.fail("texture object is not a dib");
    }
    const long long marker = ar.buf.findMarker(r.pos, r.pos + 28);
    if (marker - (long long)r.pos == 20) r.u32();
    else if (marker - (long long)r.pos != 16) r.fail("texture size block misaligned");
    r.f64();
    r.f64();
    r.utf16();  // file name
    const std::uint8_t* avg = r.raw(9);  // image average RGBA + 00 + the paint RGBA
    r.utf16();
    r.raw(8);
    TextureBlock t;
    t.rgba[0] = avg[5];
    t.rgba[1] = avg[6];
    t.rgba[2] = avg[7];
    t.rgba[3] = 255;
    t.opacity = r.f64();
    t.useOpacity = r.u8();
    return t;
}

ObjP readLayer(Archive& ar, R& r) {
    earlyPreamble(ar, r);
    ObjP o = make(K::Layer);
    o->name = r.utf16();
    std::vector<std::uint8_t> mid;
    while (mid.size() < 8 && !r.peekIs(kStrMarker, 3)) mid.push_back(std::uint8_t(r.u8()));
    r.utf16();  // internal name
    const unsigned flags = r.u16();
    o->hidden = !mid.empty() && mid[0];
    if (flags & 0x00FF) {  // colour-by-layer with a textured material
        const TextureBlock t = textureBlock(ar, r);
        r.raw(4);
        std::memcpy(o->rgba, t.rgba, 4);
        return o;
    }
    std::memcpy(o->rgba, r.raw(4), 4);
    r.utf16();
    r.raw(ar.ver < kFirstV4 ? 17 : 21);
    ar.readClayerLineStyle(r);
    ar.skipClayerColourExt(r);
    ar.skipClayerParentRef(r, ar.currentObjSlot);
    return o;
}

ObjP readCustomLineStyle(Archive& ar, R& r) {
    earlyPreamble(ar, r);
    if (ar.ver < kFirstSinglePreambleLineStyle) earlyPreamble(ar, r);
    r.utf16();
    r.utf16();
    r.f64();
    r.f64();
    r.f64();
    ar.seenLineStyle = true;
    return make(K::LineStyle);
}

ObjP readMaterial(Archive& ar, R& r) {
    earlyPreamble(ar, r);
    ObjP o = make(K::Material);
    o->name = r.utf16();
    const unsigned texflag = r.u16();
    if (texflag == 0) {
        std::memcpy(o->rgba, r.raw(4), 4);
        r.utf16();
        r.raw(8);
        o->opacity = r.f64();
        o->useOpacity = r.u8();
    } else {
        const TextureBlock t = textureBlock(ar, r);
        std::memcpy(o->rgba, t.rgba, 4);
        o->opacity = t.opacity;
        o->useOpacity = t.useOpacity;
    }
    return o;
}

ObjP readDib(Archive&, R& r) {
    r.u32();
    const std::uint32_t length = r.u32();
    if (length > r.n) r.fail("implausible dib length");
    r.raw(length);
    return make(K::Dib);
}

ObjP readFtc(Archive& ar, R& r) {
    preamble(ar, r);
    r.u32();
    r.raw(24 * 8);
    for (int side = 0; side < 2; ++side) {
        const std::uint32_t pins = r.u32();
        r.raw(32ll * pins);
    }
    r.u32();
    r.u32();
    return make(K::Ftc);
}

ObjP readCamera(Archive& ar, R& r) {
    r.raw(137);
    r.u16();
    r.utf16();
    r.raw(ar.ver >= 6 ? 33 : 10);
    return make(K::Camera);
}

ObjP readThumbnail(Archive& ar, R& r) {
    preamble(ar, r);
    if (ar.ver < kFirstV4) {
        r.raw(129);
        return make(K::Thumbnail);
    }
    ar.readObject(r, C_CCamera);
    if (ar.ver < 6) return make(K::Thumbnail);
    ar.readObject(r, C_CDib);
    return make(K::Thumbnail);
}

ObjP readImage(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::Image);
    o->db = drawbase(ar, r);
    o->def = ar.readObject(r).slot;
    double xf[12];
    r.f64s(xf, 12);
    std::copy(xf, xf + 12, o->xf);
    o->xf[12] = 1.0;
    r.f64();
    r.utf16();
    r.raw(16);
    return o;
}

// A reference-to-entity tag that may point forward (an annotation is written before what it labels).
std::optional<long long> entityRef(Archive&, R& r) {
    const unsigned tag = r.u16();
    if (tag == 0) return std::nullopt;
    if (tag == 0x7FFF) {
        const std::uint32_t big = r.u32();
        if (big & 0x80000000u) r.fail("entity ref is a new object");
        return big;
    }
    if (tag == 0xFFFF || (tag & 0x8000)) r.fail("entity ref is a new object");
    return tag;
}

ObjP readRelationship(Archive& ar, R& r) {
    preamble(ar, r);
    entityRef(ar, r);
    entityRef(ar, r);
    return make(K::Relationship);
}

bool strictNextTag(const Archive& ar, size_t at, bool allowNull) {
    unsigned t;
    if (!ar.buf.u16At(at, t)) return false;
    if (t == 0) return allowNull;
    if (t == 0x7FFF || t == 0xFFFF) return true;
    if (t & 0x8000) {
        const SlotEntry* e = ar.slot(t & 0x7FFF);
        return e && e->isClass;
    }
    return false;
}

ObjP readConstructionLine(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::CLine);
    o->db = drawbase(ar, r);
    double v[8];
    r.f64s(v, 8);
    // The trailing block depends on the writing build (0, 4 or 7 bytes): calibrate on the first guide of the file.
    if (!ar.clineTail) {
        const int def = ar.ver == 17 ? 7 : 4;
        std::vector<int> order{def};
        for (int c : {0, 4, 7})
            if (c != def) order.push_back(c);
        std::optional<int> k;
        for (int c : order)
            if (strictNextTag(ar, r.pos + size_t(c), false)) {
                k = c;
                break;
            }
        if (!k)
            for (int c : {4, 0, 7})
                if (strictNextTag(ar, r.pos + size_t(c), true)) {
                    k = c;
                    break;
                }
        ar.clineTail = k ? *k : 4;
    }
    r.raw(*ar.clineTail);
    return o;
}

ObjP readConstructionPoint(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::CPoint);
    o->db = drawbase(ar, r);
    r.raw(48);
    r.u8();
    return o;
}

ObjP readSectionPlane(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::Section);
    o->db = drawbase(ar, r);
    r.need(8);
    double first;
    std::memcpy(&first, r.d + r.pos, 8);
    if (!(std::fabs(first) <= 1.0001)) ar.readObject(r);  // an optional object pointer before the plane
    r.raw(32);
    if (r.peekIs(kStrMarker, 3)) {
        r.utf16();
        r.utf16();
    }
    return o;
}

ObjP readSkFont(Archive& ar, R& r) {
    ar.readObject(r, C_CAttributeContainer);
    if (ar.hasPid) {
        const unsigned mask = r.u8();
        int bits = 0;
        for (int i = 0; i < 8; ++i) bits += (mask >> i) & 1;
        r.raw(bits);
    }
    r.utf16();
    r.raw(15);
    return make(K::Font);
}

// One instance of a dimension's path: usually a reference, but an object never pointed at before is written here
// in full (and is then one of the current list's entities).
std::optional<long long> pathRef(Archive& ar, R& r, bool member) {
    const unsigned tag = r.peekU16();
    bool isNew = tag == 0xFFFF || (tag != 0x7FFF && (tag & 0x8000));
    if (tag == 0x7FFF) {
        std::uint32_t big = 0;
        if (!ar.buf.u32At(r.pos + 2, big)) r.fail("unexpected end of data");
        isNew = (big & 0x80000000u) != 0;
    }
    if (isNew) {
        const Ref ref = ar.readObject(r);
        if (member && !ar.inlineStack.empty()) {
            auto& v = ar.inlineStack.back();
            if (std::find(v.begin(), v.end(), ref.slot) == v.end()) v.push_back(ref.slot);
        }
        return ref.slot;
    }
    return entityRef(ar, r);
}

void connectionPaths(Archive& ar, R& r) {
    entityRef(ar, r);
    for (int list = 0; list < 2; ++list) {
        const std::uint32_t count = r.u32();
        if (count > 1000) r.fail("implausible dimension path length");
        for (std::uint32_t i = 0; i < count; ++i) pathRef(ar, r, /*member=*/i == 0);  // as in the Python: the first of each list
    }
}

ObjP readDimLinear(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::Dimension);
    o->db = drawbase(ar, r);
    r.utf16();
    if (ar.ver >= 6) ar.readObject(r, C_CSkFont);
    if (ar.ver >= 6) r.raw(5);
    for (int c = 0; c < 2; ++c) {
        r.raw(32);
        pathRef(ar, r, false);
        connectionPaths(ar, r);
    }
    r.raw(ar.ver >= 6 ? 72 : 68);
    return o;
}

size_t textDelimiter(Archive& ar, R& r) {
    size_t p = r.pos;
    while (true) {
        const long long idx = ar.buf.findMarker(p, r.pos + 512);
        if (idx < 0) r.fail("text delimiter not found");
        if (idx >= 11) {
            const std::uint8_t* blk = ar.buf.d + idx - 11;
            std::uint32_t arrow;
            std::memcpy(&arrow, blk + 6, 4);
            if (blk[0] == 1 && blk[1] == 0 && blk[2] == 0 && blk[3] == 0 && arrow <= 8 && blk[10] <= 1) return size_t(idx);
        }
        p = size_t(idx) + 3;
    }
}

bool anchoredConnection(const Buf& b, size_t pos) {
    if (!b.has(pos + 20, "\x04\x00\x00\x00", 4)) return false;
    std::uint32_t t;
    return b.u32At(pos + 16, t) && t >= 2 && t <= 15;
}

ObjP readText(Archive& ar, R& r) {
    preamble(ar, r);
    ObjP o = make(K::Text);
    o->db = drawbase(ar, r);
    ar.readObject(r, C_CSkFont);
    if (anchoredConnection(ar.buf, r.pos)) {
        r.raw(16 + 32);
        entityRef(ar, r);
        connectionPaths(ar, r);
    }
    const size_t idx = textDelimiter(ar, r);
    r.raw((long long)idx - (long long)r.pos);
    r.utf16();
    r.raw(5);
    // Optional leader-attachment refs in their escaped 6-byte form.
    while (r.peekIs("\xff\x7f", 2)) {
        std::uint32_t val = 0;
        if (!ar.buf.u32At(r.pos + 2, val)) break;
        if (val & 0x80000000u) break;
        r.raw(6);
    }
    return o;
}

// ----------------------------------------------------------------------------- entity lists, definitions

std::optional<long long> peekBackref(const Archive& ar, const R& r) {
    unsigned tag;
    if (!ar.buf.u16At(r.pos, tag)) return std::nullopt;
    long long s;
    if (tag == 0x7FFF) {
        std::uint32_t big;
        if (!ar.buf.u32At(r.pos + 2, big)) return std::nullopt;
        if (big & 0x80000000u) return std::nullopt;
        s = big;
    } else if (tag == 0 || (tag & 0x8000)) {
        return std::nullopt;
    } else {
        s = tag;
    }
    if (!ar.burns.empty() && s >= ar.burns[0].first) return ar.translateRef(s);
    return s;
}

enum class Owner { Root, Def };

std::vector<Ent> readEntityListInner(Archive& ar, R& r, std::uint32_t count, Owner owner) {
    std::vector<Ent> ents;
    while (ents.size() < count) {
        const size_t p = r.pos;
        auto& inl = ar.inlineStack.back();
        if (!inl.empty() && ents.size() + inl.size() >= count) {
            const auto nb = peekBackref(ar, r);
            if (!nb || std::find(inl.begin(), inl.end(), *nb) == inl.end()) break;
        }
        std::uint32_t z;
        if (owner == Owner::Def && !ar.burnStack.empty() && ar.burnStack.back() && ar.buf.u32At(p, z) && z == 0 &&
            ar.buf.has(p + 22, kStrMarker, 3))
            break;  // the definition tail: the real end of a list whose count includes phantom entries
        const bool prevFlag = ar.inEntityList;
        ar.inEntityList = true;
        Ref ref;
        try {
            ref = ar.readObject(r);
        } catch (const LegacyError&) {
            ar.inEntityList = prevFlag;
            if (owner == Owner::Root) {  // an over-declared root count runs into the document tail: stop
                r.pos = p;
                ar.rootStoppedEarly = true;
                break;
            }
            if (owner == Owner::Def && !ar.burnStack.empty() && ar.burnStack.back()) {
                r.pos = p;
                break;
            }
            throw;
        }
        ar.inEntityList = prevFlag;
        auto& inl2 = ar.inlineStack.back();
        inl2.erase(std::remove(inl2.begin(), inl2.end(), ref.slot), inl2.end());
        ents.push_back({ref.slot, ref.cls, ref.val});
    }
    return ents;
}

std::vector<Ent> readEntityList(Archive& ar, R& r, std::uint32_t count, Owner owner) {
    if (owner == Owner::Root) {
        ar.rootStoppedEarly = false;
        ar.unreadRootEntities = 0;
    }
    ar.burnStack.push_back(0);
    ar.inlineStack.push_back({});
    struct Pop {
        Archive& a;
        ~Pop() {
            a.burnStack.pop_back();
            a.inlineStack.pop_back();
        }
    } pop{ar};
    std::vector<Ent> ents = readEntityListInner(ar, r, count, owner);
    for (long long s : ar.inlineStack.back())
        if (ents.size() < count) {
            const SlotEntry* e = ar.slot(s);
            if (e) ents.push_back({s, e->cls, e->val});
        }
    if (owner == Owner::Root && ar.rootStoppedEarly) {
        const long long phantoms = std::max<long long>(0, ar.burnStack.back());
        const long long missing = std::max<long long>(0, (long long)count - (long long)ents.size());
        ar.unreadRootEntities = int(std::max<long long>(0, missing - phantoms));
    }
    return ents;
}

size_t reanchorOnStringMarker(const Buf& b, size_t pos) {
    if (b.has(pos + 16, kStrMarker, 3)) return pos;
    for (int skip : {-1, 1, -2, 2, -3, 3, -4, 4}) {
        const long long at = (long long)pos + skip;
        if (at >= 0 && b.has(size_t(at) + 16, kStrMarker, 3)) return size_t(at);
    }
    return pos;
}

ObjP readDefinition(Archive& ar, R& r) {
    const Pre pre = preamble(ar, r);
    r.raw(ar.ver >= 17 ? 22 : (ar.ver >= 5 ? 20 : (ar.ver >= kFirstV4 ? 19 : 13)));
    const std::uint32_t nlayers = r.u32();
    if (nlayers > 10000) r.fail("implausible def layer count");
    std::uint32_t got = 0;
    while (got < nlayers) {
        if (r.peekU16() == 0) {
            r.pos += 2;
            continue;
        }
        ar.readObject(r, C_CLayer);
        ++got;
    }
    if (ar.ver == 19 && nlayers && r.peekU16() == 0) r.pos += 2;
    unsigned decl = r.u16();
    if (decl == 0x7FFF) r.u32();
    std::optional<std::uint32_t> count;
    if (ar.ver >= 20) count = retryCountAfterV20Filler(r, r.pos, 5000000, &ar);
    if (!count) {
        r.u32();
        count = r.u32();
    }
    if (*count > 5000000 || *count == 0) {
        const auto retry = retryCountAfterV20Filler(r, r.pos - 4, 5000000, &ar);
        if (retry) count = retry;
    }
    if (*count > 5000000) r.fail("implausible def entity count");
    ObjP o = make(K::Definition);
    o->attrs = pre.attrs;
    o->ents = readEntityList(ar, r, *count, Owner::Def);
    std::uint32_t nrel = r.u32();
    if (nrel > 100000) {
        const auto retry = retryCountAfterV20Filler(r, r.pos - 4, 100000, &ar);
        if (retry) nrel = *retry;
    }
    if (nrel > 100000) r.fail("definition list misaligned");
    for (std::uint32_t i = 0; i < nrel; ++i) ar.readObject(r, C_CRelationship);
    r.u16();
    r.pos = reanchorOnStringMarker(ar.buf, r.pos);
    r.raw(16);  // GUID
    o->name = r.utf16();
    r.utf16();
    r.utf16();
    r.u32();
    // an undecoded block, then the CThumbnail object
    std::optional<size_t> tpos;
    const auto thumbSlot = ar.classSlotOf(C_CThumbnail);
    for (size_t off = 0; off < 96; ++off) {
        const size_t p = r.pos + off;
        if (ar.buf.has(p, "\xff\xff", 2) && ar.buf.has(p + 4, "\x0a\x00", 2) && ar.buf.has(p + 6, "CThumbnail", 10)) {
            tpos = p;
            break;
        }
        if (thumbSlot && ar.isClassRef(p, *thumbSlot)) {
            tpos = p;
            break;
        }
    }
    if (!tpos) r.fail("definition tail: thumbnail not found");
    const size_t gapLen = *tpos - r.pos;
    const std::uint8_t* gap = r.raw((long long)gapLen);
    if (gapLen >= 4) {
        std::uint32_t last;
        std::memcpy(&last, gap + gapLen - 4, 4);
        o->isGroup = last == 1;
    }
    ar.readObject(r, C_CThumbnail);
    return o;
}

ObjP readInstance(Archive& ar, R& r) {
    const Pre pre = preamble(ar, r);
    ObjP o = make(K::Instance);
    o->attrs = pre.attrs;
    o->db = drawbase(ar, r);
    const Ref d = ar.readObject(r, C_CComponentDefinition);
    if (d.cls != C_CComponentDefinition) r.fail("instance definition ref is " + ar.className(d.cls));
    o->def = d.slot;
    r.f64s(o->xf, 13);
    if (ar.ver >= kFirstNamedInstance || r.peekIs(kStrMarker, 3)) o->name = r.utf16();
    if (ar.ver >= 14) r.raw(16);  // the instance GUID (pre-2014 files have none)
    return o;
}

ObjP readFor(Archive& ar, R& r, int cls) {
    switch (cls) {
    case C_CVertex: return readVertex(ar, r);
    case C_CEdge: return readEdge(ar, r);
    case C_CCurve: return readCurve(ar, r);
    case C_CArcCurve: return readArcCurve(ar, r);
    case C_CEdgeUse: return readEdgeUse(ar, r);
    case C_CLoop: return readLoop(ar, r);
    case C_CFace: return readFace(ar, r);
    case C_CLayer: return readLayer(ar, r);
    case C_CMaterial: return readMaterial(ar, r);
    case C_CDib: return readDib(ar, r);
    case C_CAttributeContainer: return readAttrContainer(ar, r);
    case C_CAttributeNamed: return readAttrNamed(ar, r);
    case C_CCamera: return readCamera(ar, r);
    case C_CThumbnail: return readThumbnail(ar, r);
    case C_CRelationship: return readRelationship(ar, r);
    case C_CComponentDefinition: return readDefinition(ar, r);
    case C_CImage: return readImage(ar, r);
    case C_CComponentInstance:
    case C_CGroup: return readInstance(ar, r);
    case C_CFaceTextureCoords: return readFtc(ar, r);
    case C_CConstructionLine: return readConstructionLine(ar, r);
    case C_CConstructionPoint: return readConstructionPoint(ar, r);
    case C_CSectionPlane: return readSectionPlane(ar, r);
    case C_CSkFont: return readSkFont(ar, r);
    case C_CDimensionLinear: return readDimLinear(ar, r);
    case C_CText: return readText(ar, r);
    case C_CCustomLineStyle: return readCustomLineStyle(ar, r);
    default: r.fail("no reader for class " + ar.className(cls));
    }
}

// ----------------------------------------------------------------------------- walk driver

int versionOf(const std::vector<std::uint8_t>& data) {
    std::string s;
    for (size_t i = 0; i < std::min<size_t>(0x60, data.size()); ++i)
        if (data[i]) s += char(data[i]);
    const size_t b = s.find('{');
    if (b == std::string::npos || b + 1 >= s.size() || !std::isdigit((unsigned char)s[b + 1])) return -1;
    int v = 0;
    size_t i = b + 1;
    while (i < s.size() && std::isdigit((unsigned char)s[i])) v = v * 10 + (s[i++] - '0');
    if (i >= s.size() || s[i] != '.') return -1;
    return v;
}

// First "\xff\xff ?? ?? <u16 len> <name>" class record.
long long findClassRecord(const Buf& b, const char* name) {
    const size_t len = std::strlen(name);
    for (size_t i = 0; i + 6 + len <= b.n; ++i)
        if (b.d[i] == 0xFF && b.d[i + 1] == 0xFF && b.d[i + 4] == len && b.d[i + 5] == 0 && std::memcmp(b.d + i + 6, name, len) == 0)
            return (long long)i;
    return -1;
}

long long bootstrapTwoMaterials(const std::vector<std::uint8_t>& data, int ver, size_t matHdr) {
    Archive boot(data, ver);
    boot.nextSlot = boot.walkBase = 1ll << 20;
    boot.r.pos = matHdr;
    boot.readObject(boot.r, C_CMaterial);
    const unsigned tag = boot.r.peekU16();
    if (tag == 0xFFFF || !(tag & 0x8000)) boot.r.fail("cannot bootstrap the slot base");
    return tag & 0x7FFF;
}

std::vector<long long> probeLayerAnchorBases(const std::vector<std::uint8_t>& data, int ver, size_t start, std::uint32_t matCount) {
    Archive boot(data, ver);
    const long long b0 = 1ll << 20;
    boot.nextSlot = boot.walkBase = b0;
    boot.r.pos = start;
    for (std::uint32_t i = 0; i < matCount; ++i) boot.readObject(boot.r, C_CMaterial);
    boot.r.u32();
    if (ver >= 17) boot.r.u8();
    std::uint32_t layerCount = 0;
    if (ver >= kFirstV4) {
        layerCount = boot.r.u32();
        if (!(layerCount >= 1 && layerCount <= 100000)) boot.r.fail("implausible layer count in base probe");
    }
    std::vector<long long> layerSlots;
    for (std::uint32_t i = 0; i < layerCount; ++i) layerSlots.push_back(boot.readObject(boot.r, C_CLayer).slot);
    boot.collectTrailingLayers(boot.r, &layerSlots, nullptr, true);
    const Ref anchor = boot.readObject(boot.r);
    if (anchor.cls != C_Premodel) boot.r.fail("base probe: anchor resolved to " + boot.className(anchor.cls));
    std::vector<long long> out;
    for (long long rel : layerSlots) {
        if (rel < 0) continue;
        const long long c = anchor.slot - (rel - b0);
        if (c > 0 && c < b0) out.push_back(c);
    }
    return out;
}

struct Walked {
    std::unique_ptr<Archive> ar;
    std::vector<Ent> root;
    std::vector<std::pair<long long, ObjP>> layers, materials;
};

Walked walkModel(const std::vector<std::uint8_t>& data, int ver, size_t start, std::uint32_t matCount, long long base) {
    Walked w;
    w.ar = std::make_unique<Archive>(data, ver);
    Archive& ar = *w.ar;
    ar.nextSlot = ar.walkBase = base;
    R& r = ar.r;
    r.pos = start;
    for (std::uint32_t i = 0; i < matCount; ++i) {
        const Ref m = ar.readObject(r, C_CMaterial);
        w.materials.push_back({m.slot, m.val});
    }
    r.u32();
    if (ver >= 17) r.u8();
    std::uint32_t layerCount = ver < kFirstV4 ? (1u << 30) : r.u32();
    if (layerCount > 100000 && ver >= kFirstV4) r.fail("implausible layer count");
    while (w.layers.size() < layerCount) {
        const unsigned tag = r.peekU16();
        if (tag == 0) {
            r.pos += 2;
            continue;
        }
        if (tag != 0xFFFF && !(tag & 0x8000)) break;
        const Ref l = ar.readObject(r, C_CLayer);
        if (!l.val) continue;
        w.layers.push_back({l.slot, l.val});
    }
    ar.collectTrailingLayers(r, nullptr, &w.layers);

    // definition list: an object pointer to the ACTIVE layer, then the count
    const Ref anchor = ar.readObject(r);
    if (anchor.cls != C_CLayer) r.fail("definition-list anchor is " + ar.className(anchor.cls) + ", not a layer");
    std::uint32_t defCount = r.u32();
    if (defCount > 1000000) {
        const auto retry = retryCountAfterV20Filler(r, r.pos - 4, 1000000, &ar);
        if (retry) {
            defCount = *retry;
            if (!ar.definitionStartsAt(r.pos)) {  // that was the ROOT count of a model with no definitions
                defCount = 0;
                r.pos -= 4;
            }
        } else if (const auto rootAt = v20FillerBeforeEmptyRoot(ar.buf, r.pos - 4)) {
            defCount = 0;
            r.pos = *rootAt;
        }
    }
    if (defCount > 1000000) r.fail("implausible definition count");
    for (std::uint32_t i = 0; i < defCount; ++i) ar.readObject(r, C_CComponentDefinition);
    // trailing definitions, back-to-back
    while (true) {
        const auto defCls = ar.classSlotOf(C_CComponentDefinition);
        const unsigned tag = r.peekU16();
        bool isDef = defCls && tag == (0x8000u | unsigned(*defCls));
        if (!isDef && tag == 0xFFFF && ar.buf.has(r.pos + 6, "CComponentDefinition", 20)) isDef = true;
        if (!isDef) break;
        ar.readObject(r);
    }
    std::uint32_t rootCount = r.u32();
    if (rootCount > 5000000) {
        const auto retry = retryCountAfterV20Filler(r, r.pos - 4, 5000000, &ar);
        if (retry) rootCount = *retry;
    }
    if (rootCount > 5000000) r.fail("implausible root entity count");
    w.root = readEntityList(ar, r, rootCount, Owner::Root);
    return w;
}

Walked walk(const std::vector<std::uint8_t>& data) {
    const int ver = versionOf(data);
    if (ver < 0) throw LegacyError{0, "no version string in header"};
    const Buf b{data.data(), data.size()};
    size_t start = 0;
    std::uint32_t matCount = 0;
    const long long m = findClassRecord(b, "CMaterial");
    if (m >= 0) {
        start = size_t(m);
        if (start < 4) throw LegacyError{start, "material manager misplaced"};
        b.u32At(start - 4, matCount);
        if (matCount > 100000) throw LegacyError{start, "implausible material count"};
    } else {
        const long long lm = findClassRecord(b, "CLayer");
        if (lm < 0) throw LegacyError{0, "no CMaterial or CLayer class record found"};
        matCount = 0;
        const long long s = lm - (ver >= 17 ? 9 : 8);
        if (s < 0) throw LegacyError{0, "layer list misplaced"};
        start = size_t(s);
    }
    std::vector<long long> bases;
    if (matCount >= 2) bases = {bootstrapTwoMaterials(data, ver, start)};
    else bases = probeLayerAnchorBases(data, ver, start, matCount);

    // Every wrong base dies almost at once; report the failure that got furthest into the file.
    std::optional<LegacyError> best;
    for (long long base : bases) {
        try {
            return walkModel(data, ver, start, matCount, base);
        } catch (const LegacyError& e) {
            if (!best || e.pos > best->pos) best = e;
        }
    }
    if (best) throw *best;
    throw LegacyError{0, "no viable slot base candidate"};
}

// ----------------------------------------------------------------------------- to the shared model

void addEdge(Entities& b, const Archive& ar, long long slot, const Obj& e) {
    if (b.edges.count(slot)) return;
    for (long long vs : {e.v1, e.v2}) {
        const SlotEntry* ent = ar.slot(vs);
        if (!ent || ent->isClass || ent->cls != C_CVertex || !ent->val) return;  // unresolved vertex: drop the edge
    }
    for (long long vs : {e.v1, e.v2})
        if (!b.vertices.count(vs)) {
            const Obj& v = *ar.slot(vs)->val;
            b.vertices[vs] = {v.xyz[0], v.xyz[1], v.xyz[2]};
        }
    b.edges[slot] = {e.v1, e.v2};
    b.edgeOrder.push_back(slot);
    const std::uint8_t flags = std::uint8_t((e.db.soft ? kEdgeSoft : 0) | (e.db.smooth ? kEdgeSmooth : 0) | (e.db.hidden ? kEdgeHidden : 0));
    if (flags) b.edgeFlags[slot] = flags;
    if (e.db.layer) b.edgeLayers[slot] = e.db.layer;
}

void fill(Entities& b, const std::vector<Ent>& ents, const Archive& ar) {
    for (const Ent& en : ents) {
        if (!en.val) continue;
        const Obj& v = *en.val;
        switch (v.k) {
        case K::Edge: addEdge(b, ar, en.slot, v); break;
        case K::Face: {
            if (b.faces.count(en.slot)) break;
            Face f;
            for (const ObjP& lp : v.items) {
                if (!lp) continue;
                std::vector<std::pair<Id, int>> loop;
                for (const ObjP& u : lp->items) {
                    if (!u) continue;
                    const SlotEntry* ent = ar.slot(u->edge);
                    if (!ent || !ent->val || ent->val->k != K::Edge) continue;
                    addEdge(b, ar, u->edge, *ent->val);
                    if (!b.edges.count(u->edge)) continue;
                    loop.push_back({u->edge, u->sense ? -1 : 1});
                }
                f.loops.push_back(std::move(loop));
            }
            f.material = v.db.mat;
            f.backMaterial = v.backMat;
            f.hidden = v.db.hidden != 0;
            f.layer = v.db.layer;
            b.faces[en.slot] = std::move(f);
            b.faceOrder.push_back(en.slot);
            break;
        }
        case K::Instance:
        case K::Image: {
            Instance in;
            in.definition = v.def;
            std::copy(v.xf, v.xf + 13, in.m.begin());
            in.material = v.db.mat;
            in.layer = v.db.layer;
            in.hidden = v.db.hidden != 0;
            b.instances.push_back(in);
            break;
        }
        default: break;
        }
    }
}

}  // namespace

bool isLegacy(const std::vector<std::uint8_t>& data) {
    if (data.size() < 4 || data[0] != 0xFF || data[1] != 0xFE || data[2] != 0xFF || data[3] != 0x0E) return false;
    const Buf b{data.data(), data.size()};
    for (size_t i = 0; i + 4 <= std::min<size_t>(0x100, b.n); ++i)
        if (b.has(i, "PK\x03\x04", 4)) return false;
    for (size_t i = 0; i + 11 <= std::min<size_t>(0x200, b.n); ++i)
        if (b.has(i, "CVersionMap", 11)) return true;
    return false;
}

bool readLegacy(const std::vector<std::uint8_t>& data, Model& out, std::string& error) {
    Walked w;
    try {
        w = walk(data);
    } catch (const LegacyError& e) {
        char at[32];
        std::snprintf(at, sizeof at, " (at byte %zu)", e.pos);
        error = "This SketchUp file could not be read: " + e.msg + at + ".";
        return false;
    }
    const Archive& ar = *w.ar;
    const Buf b{data.data(), data.size()};
    const long long second = b.findMarker(4, b.n);
    if (second > 0) {
        const size_t s = size_t(second) + 4, e = std::min(b.n, s + 96);
        const std::string text = utf16ToUtf8(b.d + s, (e - s) / 2);
        const size_t lb = text.find('{'), rb = text.find('}');
        if (lb != std::string::npos && rb != std::string::npos && rb > lb) out.version = text.substr(lb, rb - lb + 1);
    }
    for (const auto& [s, v] : w.materials) {
        if (!v) continue;
        Material m;
        m.name = v->name;
        m.r = v->rgba[0];
        m.g = v->rgba[1];
        m.b = v->rgba[2];
        m.opacity = v->useOpacity ? std::clamp(1.0 - v->opacity, 0.0, 1.0) : 1.0;
        out.materials[s] = m;
    }
    for (const auto& [s, v] : w.layers)
        if (v) out.layers[s] = Layer{v->name, v->hidden};
    for (const auto& [s, ent] : ar.slots) {
        if (ent.isClass || ent.cls != C_CComponentDefinition || !ent.val) continue;
        Definition d;
        d.name = ent.val->name;
        d.isGroup = ent.val->isGroup;
        fill(d.ents, ent.val->ents, ar);
        out.definitions[s] = std::move(d);
    }
    fill(out.root, w.root, ar);
    out.unreadRootEntities = ar.unreadRootEntities;
    return true;
}

}  // namespace skp
