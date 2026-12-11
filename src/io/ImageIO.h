#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Writing the current view as a picture or a printable page, with no library: an uncompressed PNG and a
// one-page PDF holding the picture. Paths are UTF-8. Returns false and fills `error` on failure.
namespace imageio {

// rgba: width*height*4 bytes, first row at the top.
bool writePng(const std::string& path, int width, int height, const std::vector<std::uint8_t>& rgba, std::string& error);

// A one-page PDF (A4, landscape if the picture is wider than tall) with `title` above, `footer` below
// (ASCII/Latin-1 only; other characters print as '?') and the picture scaled to fit.
bool writePdf(const std::string& path, int width, int height, const std::vector<std::uint8_t>& rgba,
              const std::string& title, const std::string& footer, std::string& error);

// The same bytes as the files, for tests and for callers that want to write them themselves.
std::vector<std::uint8_t> encodePng(int width, int height, const std::vector<std::uint8_t>& rgba);
std::vector<std::uint8_t> encodePdf(int width, int height, const std::vector<std::uint8_t>& rgba,
                                    const std::string& title, const std::string& footer);
}  // namespace imageio
