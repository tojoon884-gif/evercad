#include "io/ImageIO.h"

#include "io/TextUtil.h"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace imageio {
namespace {
using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& b, std::uint32_t v) {
    b.push_back(std::uint8_t(v >> 24)); b.push_back(std::uint8_t(v >> 16));
    b.push_back(std::uint8_t(v >> 8));  b.push_back(std::uint8_t(v));
}

std::uint32_t crc32(const std::uint8_t* d, size_t n, std::uint32_t crc = 0) {
    static std::uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ d[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

// zlib stream made of "stored" (uncompressed) deflate blocks.
Bytes zlibStored(const Bytes& raw) {
    Bytes out = {0x78, 0x01};
    size_t pos = 0;
    do {
        const size_t n = std::min<size_t>(65535, raw.size() - pos);
        const bool last = pos + n >= raw.size();
        out.push_back(last ? 1 : 0);
        out.push_back(std::uint8_t(n & 255)); out.push_back(std::uint8_t(n >> 8));
        out.push_back(std::uint8_t(~n & 255)); out.push_back(std::uint8_t((~n >> 8) & 255));
        out.insert(out.end(), raw.begin() + std::ptrdiff_t(pos), raw.begin() + std::ptrdiff_t(pos + n));
        pos += n;
    } while (pos < raw.size());
    std::uint32_t a = 1, b = 0;
    for (std::uint8_t v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    put32(out, (b << 16) | a);
    return out;
}

void chunk(Bytes& out, const char* type, const Bytes& data) {
    put32(out, std::uint32_t(data.size()));
    Bytes body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    put32(out, crc32(body.data(), body.size()));
}

bool writeFile(const std::string& path, const Bytes& bytes, std::string& error) {
    std::ofstream f(textutil::pathFromUtf8(path), std::ios::binary);
    if (!f) {
        error = "Could not write " + path;
        return false;
    }
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    f.flush();
    if (!f) {
        error = "Write failed: " + path;
        return false;
    }
    return true;
}

std::string pdfEscape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c >= 0x80) out += '?';
        else if (c == '(' || c == ')' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 32) out += ' ';
        else out += char(c);
    }
    return out;
}
}  // namespace

Bytes encodePng(int width, int height, const Bytes& rgba) {
    Bytes out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    Bytes ihdr;
    put32(ihdr, std::uint32_t(width));
    put32(ihdr, std::uint32_t(height));
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8 bit, RGBA
    chunk(out, "IHDR", ihdr);
    Bytes raw;
    raw.reserve(size_t(height) * (size_t(width) * 4 + 1));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);  // filter: none
        raw.insert(raw.end(), rgba.begin() + std::ptrdiff_t(size_t(y) * size_t(width) * 4),
                   rgba.begin() + std::ptrdiff_t(size_t(y + 1) * size_t(width) * 4));
    }
    chunk(out, "IDAT", zlibStored(raw));
    chunk(out, "IEND", {});
    return out;
}

bool writePng(const std::string& path, int width, int height, const Bytes& rgba, std::string& error) {
    if (width <= 0 || height <= 0 || rgba.size() < size_t(width) * size_t(height) * 4) {
        error = "Nothing to write.";
        return false;
    }
    return writeFile(path, encodePng(width, height, rgba), error);
}

Bytes encodePdf(int width, int height, const Bytes& rgba, const std::string& title, const std::string& footer) {
    const bool landscape = width > height;
    const double pw = landscape ? 841.89 : 595.28, ph = landscape ? 595.28 : 841.89;
    const double margin = 36, headH = 22, footH = 22;
    const double areaW = pw - 2 * margin, areaH = ph - 2 * margin - headH - footH;
    const double s = std::min(areaW / width, areaH / height);
    const double iw = width * s, ih = height * s;
    const double ix = (pw - iw) / 2, iy = margin + footH + (areaH - ih) / 2;

    Bytes rgb;
    rgb.reserve(size_t(width) * size_t(height) * 3);
    for (size_t i = 0; i + 3 < rgba.size() && i / 4 < size_t(width) * size_t(height); i += 4) {
        rgb.push_back(rgba[i]); rgb.push_back(rgba[i + 1]); rgb.push_back(rgba[i + 2]);
    }
    const Bytes img = zlibStored(rgb);

    char buf[256];
    std::ostringstream content;
    content << "BT /F1 12 Tf " << margin << " " << (ph - margin - 12) << " Td (" << pdfEscape(title) << ") Tj ET\n";
    content << "BT /F1 9 Tf " << margin << " " << (margin + 6) << " Td (" << pdfEscape(footer) << ") Tj ET\n";
    std::snprintf(buf, sizeof buf, "q %.2f 0 0 %.2f %.2f %.2f cm /Im0 Do Q\n", iw, ih, ix, iy);
    content << buf;
    std::snprintf(buf, sizeof buf, "0.6 G %.2f %.2f %.2f %.2f re S\n", ix, iy, iw, ih);
    content << buf;
    const std::string cs = content.str();

    Bytes out;
    std::vector<size_t> offsets;
    auto add = [&](const std::string& s_) { out.insert(out.end(), s_.begin(), s_.end()); };
    auto begin = [&](int n) { offsets.push_back(out.size()); add(std::to_string(n) + " 0 obj\n"); };
    add("%PDF-1.4\n");
    begin(1); add("<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    begin(2); add("<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n");
    std::snprintf(buf, sizeof buf, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Contents 4 0 R "
                  "/Resources << /Font << /F1 5 0 R >> /XObject << /Im0 6 0 R >> >> >>\nendobj\n", pw, ph);
    begin(3); add(buf);
    begin(4); add("<< /Length " + std::to_string(cs.size()) + " >>\nstream\n" + cs + "endstream\nendobj\n");
    begin(5); add("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>\nendobj\n");
    begin(6);
    add("<< /Type /XObject /Subtype /Image /Width " + std::to_string(width) + " /Height " + std::to_string(height) +
        " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length " + std::to_string(img.size()) + " >>\nstream\n");
    out.insert(out.end(), img.begin(), img.end());
    add("\nendstream\nendobj\n");
    const size_t xref = out.size();
    add("xref\n0 7\n0000000000 65535 f \n");
    for (size_t o : offsets) {
        std::snprintf(buf, sizeof buf, "%010zu 00000 n \n", o);
        add(buf);
    }
    add("trailer\n<< /Size 7 /Root 1 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n");
    return out;
}

bool writePdf(const std::string& path, int width, int height, const Bytes& rgba, const std::string& title,
              const std::string& footer, std::string& error) {
    if (width <= 0 || height <= 0 || rgba.size() < size_t(width) * size_t(height) * 4) {
        error = "Nothing to write.";
        return false;
    }
    return writeFile(path, encodePdf(width, height, rgba, title, footer), error);
}
}  // namespace imageio
