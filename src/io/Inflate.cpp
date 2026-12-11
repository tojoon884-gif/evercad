#include "io/Inflate.h"

#include <cstring>

namespace inflate {
namespace {

struct State {
    const std::uint8_t* in;
    size_t inSize, inPos = 0;
    unsigned bitBuf = 0, bitCnt = 0;
    std::vector<std::uint8_t>* out;
    bool error = false;

    int bits(int need) {
        long val = bitBuf;
        while (bitCnt < unsigned(need)) {
            if (inPos >= inSize) {
                error = true;
                return 0;
            }
            val |= long(in[inPos++]) << bitCnt;
            bitCnt += 8;
        }
        bitBuf = unsigned(val >> need);
        bitCnt -= unsigned(need);
        return int(val & ((1L << need) - 1));
    }
};

constexpr int kMaxBits = 15;

struct Huffman {
    short count[kMaxBits + 1];
    short symbol[288];
};

int decode(State& s, const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= kMaxBits; ++len) {
        code |= s.bits(1);
        if (s.error) return -1;
        const int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

// Returns 0 for a complete code, < 0 for an over-subscribed one, > 0 for an incomplete one.
int construct(Huffman& h, const short* length, int n) {
    for (int len = 0; len <= kMaxBits; ++len) h.count[len] = 0;
    for (int sym = 0; sym < n; ++sym) h.count[length[sym]]++;
    if (h.count[0] == n) return 0;
    int left = 1;
    for (int len = 1; len <= kMaxBits; ++len) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0) return left;
    }
    short offs[kMaxBits + 1];
    offs[1] = 0;
    for (int len = 1; len < kMaxBits; ++len) offs[len + 1] = short(offs[len] + h.count[len]);
    for (int sym = 0; sym < n; ++sym)
        if (length[sym] != 0) h.symbol[offs[length[sym]]++] = short(sym);
    return left;
}

const short kLBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const short kLExt[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const short kDBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const short kDExt[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool codes(State& s, const Huffman& lencode, const Huffman& distcode) {
    std::vector<std::uint8_t>& out = *s.out;
    while (true) {
        int symbol = decode(s, lencode);
        if (symbol < 0) return false;
        if (symbol < 256) {
            out.push_back(std::uint8_t(symbol));
        } else if (symbol == 256) {
            return true;
        } else {
            symbol -= 257;
            if (symbol >= 29) return false;
            const int len = kLBase[symbol] + s.bits(kLExt[symbol]);
            const int dsym = decode(s, distcode);
            if (dsym < 0 || dsym >= 30) return false;
            const size_t dist = size_t(kDBase[dsym] + s.bits(kDExt[dsym]));
            if (s.error || dist > out.size()) return false;
            const size_t from = out.size() - dist;
            for (int i = 0; i < len; ++i) out.push_back(out[from + size_t(i)]);
        }
    }
}

bool stored(State& s) {
    s.bitBuf = 0;
    s.bitCnt = 0;
    if (s.inPos + 4 > s.inSize) return false;
    const unsigned len = unsigned(s.in[s.inPos]) | (unsigned(s.in[s.inPos + 1]) << 8);
    const unsigned nlen = unsigned(s.in[s.inPos + 2]) | (unsigned(s.in[s.inPos + 3]) << 8);
    s.inPos += 4;
    if (len != (~nlen & 0xffff) || s.inPos + len > s.inSize) return false;
    s.out->insert(s.out->end(), s.in + s.inPos, s.in + s.inPos + len);
    s.inPos += len;
    return true;
}

bool fixedBlock(State& s) {
    static Huffman lencode, distcode;
    static bool built = false;
    if (!built) {
        short lengths[288];
        int sym = 0;
        for (; sym < 144; ++sym) lengths[sym] = 8;
        for (; sym < 256; ++sym) lengths[sym] = 9;
        for (; sym < 280; ++sym) lengths[sym] = 7;
        for (; sym < 288; ++sym) lengths[sym] = 8;
        construct(lencode, lengths, 288);
        for (sym = 0; sym < 30; ++sym) lengths[sym] = 5;
        construct(distcode, lengths, 30);
        built = true;
    }
    return codes(s, lencode, distcode);
}

bool dynamicBlock(State& s) {
    static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    short lengths[320];
    const int nlen = s.bits(5) + 257;
    const int ndist = s.bits(5) + 1;
    const int ncode = s.bits(4) + 4;
    if (s.error || nlen > 286 || ndist > 30) return false;
    int index = 0;
    for (; index < ncode; ++index) lengths[order[index]] = short(s.bits(3));
    for (; index < 19; ++index) lengths[order[index]] = 0;
    Huffman lencode, distcode;
    if (construct(lencode, lengths, 19) != 0) return false;
    index = 0;
    while (index < nlen + ndist) {
        int symbol = decode(s, lencode);
        if (symbol < 0) return false;
        if (symbol < 16) {
            lengths[index++] = short(symbol);
        } else {
            short len = 0;
            if (symbol == 16) {
                if (index == 0) return false;
                len = lengths[index - 1];
                symbol = 3 + s.bits(2);
            } else if (symbol == 17) {
                symbol = 3 + s.bits(3);
            } else {
                symbol = 11 + s.bits(7);
            }
            if (s.error || index + symbol > nlen + ndist) return false;
            while (symbol--) lengths[index++] = len;
        }
    }
    if (lengths[256] == 0) return false;
    const int errL = construct(lencode, lengths, nlen);
    if (errL < 0 || (errL > 0 && nlen - lencode.count[0] != 1)) return false;
    const int errD = construct(distcode, lengths + nlen, ndist);
    if (errD < 0 || (errD > 0 && ndist - distcode.count[0] != 1)) return false;
    return codes(s, lencode, distcode);
}

std::uint32_t le32(const std::uint8_t* p) { return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24); }
unsigned le16(const std::uint8_t* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); }

struct CdEntry {
    std::string name;
    unsigned method;
    std::uint32_t csize, usize, localOffset;
};

// The central directory, with offsets corrected for data in front of the archive.
bool centralDirectory(const std::vector<std::uint8_t>& a, std::vector<CdEntry>& out) {
    if (a.size() < 22) return false;
    long long eocd = -1;
    const size_t lowest = a.size() > 22 + 65535 ? a.size() - 22 - 65535 : 0;
    for (size_t i = a.size() - 22 + 1; i-- > lowest;)
        if (a[i] == 'P' && a[i + 1] == 'K' && a[i + 2] == 5 && a[i + 3] == 6) {
            eocd = (long long)i;
            break;
        }
    if (eocd < 0) return false;
    const std::uint8_t* e = a.data() + eocd;
    const unsigned count = le16(e + 10);
    const std::uint32_t cdSize = le32(e + 12), cdOffset = le32(e + 16);
    if ((unsigned long long)cdSize > (unsigned long long)eocd) return false;
    const size_t cdStart = size_t(eocd) - cdSize;
    const long long delta = (long long)cdStart - (long long)cdOffset;  // bytes in front of the archive
    size_t p = cdStart;
    for (unsigned i = 0; i < count; ++i) {
        if (p + 46 > a.size() || le32(a.data() + p) != 0x02014b50) return false;
        const std::uint8_t* c = a.data() + p;
        CdEntry en;
        en.method = le16(c + 10);
        en.csize = le32(c + 20);
        en.usize = le32(c + 24);
        const unsigned nameLen = le16(c + 28), extraLen = le16(c + 30), commentLen = le16(c + 32);
        const long long local = (long long)le32(c + 42) + delta;
        if (local < 0 || p + 46 + nameLen > a.size()) return false;
        en.localOffset = std::uint32_t(local);
        en.name.assign(reinterpret_cast<const char*>(c + 46), nameLen);
        out.push_back(std::move(en));
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}

}  // namespace

bool raw(const std::uint8_t* in, size_t inSize, std::vector<std::uint8_t>& out, size_t expectedSize) {
    State s;
    s.in = in;
    s.inSize = inSize;
    s.out = &out;
    out.clear();
    if (expectedSize) out.reserve(expectedSize);
    int last;
    do {
        last = s.bits(1);
        const int type = s.bits(2);
        if (s.error) return false;
        bool ok;
        if (type == 0) ok = stored(s);
        else if (type == 1) ok = fixedBlock(s);
        else if (type == 2) ok = dynamicBlock(s);
        else ok = false;
        if (!ok || s.error) return false;
    } while (!last);
    return true;
}

std::vector<std::string> zipNames(const std::vector<std::uint8_t>& archive) {
    std::vector<CdEntry> cd;
    std::vector<std::string> names;
    if (centralDirectory(archive, cd))
        for (const CdEntry& e : cd) names.push_back(e.name);
    return names;
}

bool zipEntry(const std::vector<std::uint8_t>& a, const std::string& name, std::vector<std::uint8_t>& out, std::string& error) {
    std::vector<CdEntry> cd;
    if (!centralDirectory(a, cd)) {
        error = "the ZIP container is damaged (no central directory)";
        return false;
    }
    for (const CdEntry& e : cd) {
        if (e.name != name) continue;
        const size_t p = e.localOffset;
        if (p + 30 > a.size() || le32(a.data() + p) != 0x04034b50) {
            error = "the ZIP entry " + name + " is damaged";
            return false;
        }
        const size_t data = p + 30 + le16(a.data() + p + 26) + le16(a.data() + p + 28);
        if (data + e.csize > a.size()) {
            error = "the ZIP entry " + name + " is cut short";
            return false;
        }
        if (e.method == 0) {
            out.assign(a.begin() + std::ptrdiff_t(data), a.begin() + std::ptrdiff_t(data + e.csize));
            return true;
        }
        if (e.method == 8) {
            if (!raw(a.data() + data, e.csize, out, e.usize)) {
                error = "the ZIP entry " + name + " could not be decompressed";
                return false;
            }
            return true;
        }
        error = "the ZIP entry " + name + " uses an unsupported compression method";
        return false;
    }
    error = "the ZIP container has no " + name;
    return false;
}

}  // namespace inflate
