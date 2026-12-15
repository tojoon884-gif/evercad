#include "core/RefImage.h"

namespace refimage {
namespace {
Decoder g_decoder = nullptr;
const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}  // namespace

void setDecoder(Decoder d) { g_decoder = d; }
Decoder decoder() { return g_decoder; }

std::shared_ptr<const RefImage> fromBytes(std::vector<std::uint8_t> bytes, const std::string& name) {
    if (bytes.empty()) return nullptr;
    auto img = std::make_shared<RefImage>();
    img->name = name;
    if (g_decoder) {
        if (!g_decoder(bytes, img->width, img->height, img->rgba) || img->width <= 0 || img->height <= 0 ||
            img->rgba.size() != size_t(img->width) * size_t(img->height) * 4)
            return nullptr;
    } else {
        sizeFromHeader(bytes, img->width, img->height);  // drawn plain, but with the right proportions
    }
    img->encoded = std::move(bytes);
    return img;
}

bool sizeFromHeader(const std::vector<std::uint8_t>& b, int& width, int& height) {
    auto be16 = [&](size_t i) { return (int(b[i]) << 8) | int(b[i + 1]); };
    auto be32 = [&](size_t i) { return int((std::uint32_t(b[i]) << 24) | (std::uint32_t(b[i + 1]) << 16) | (std::uint32_t(b[i + 2]) << 8) | b[i + 3]); };
    if (b.size() >= 24 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') {  // IHDR comes first
        width = be32(16);
        height = be32(20);
        return width > 0 && height > 0;
    }
    if (b.size() >= 4 && b[0] == 0xFF && b[1] == 0xD8) {  // JPEG: walk the segments to a start-of-frame
        size_t i = 2;
        while (i + 9 < b.size()) {
            if (b[i] != 0xFF) return false;
            const int marker = b[i + 1];
            if (marker == 0xFF) {
                ++i;
                continue;
            }
            if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                height = be16(i + 5);
                width = be16(i + 7);
                return width > 0 && height > 0;
            }
            i += 2 + size_t(be16(i + 2));
        }
    }
    return false;
}

std::string toBase64(const std::vector<std::uint8_t>& bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const std::uint32_t v = (std::uint32_t(bytes[i]) << 16) | (std::uint32_t(bytes[i + 1]) << 8) | bytes[i + 2];
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += kAlphabet[(v >> 6) & 63];
        out += kAlphabet[v & 63];
    }
    if (i < bytes.size()) {
        std::uint32_t v = std::uint32_t(bytes[i]) << 16;
        if (i + 1 < bytes.size()) v |= std::uint32_t(bytes[i + 1]) << 8;
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += i + 1 < bytes.size() ? kAlphabet[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

bool fromBase64(const std::string& text, std::vector<std::uint8_t>& out) {
    out.clear();
    out.reserve(text.size() / 4 * 3);
    std::uint32_t acc = 0;
    int bits = 0;
    for (char c : text) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') break;
        else if (c == '\r' || c == '\n' || c == ' ') continue;
        else return false;
        acc = (acc << 6) | std::uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(std::uint8_t((acc >> bits) & 0xFF));
        }
    }
    return true;
}

}  // namespace refimage
