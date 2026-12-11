#pragma once

#include <cstdint>
#include <string>
#include <vector>

// DEFLATE decompression (RFC 1951), enough to read ZIP archives (SketchUp 2021+ files are ZIP containers).
// Plain C++, no library: a straightforward, unoptimized decoder in the style of zlib's "puff".
namespace inflate {

// Decompresses raw deflate data. `expectedSize` (if known, else 0) only reserves memory. False on corrupt data.
bool raw(const std::uint8_t* in, size_t inSize, std::vector<std::uint8_t>& out, size_t expectedSize = 0);

// One file of a ZIP archive that may have other data in front of it (as a .skp file has).
// Stored and deflated entries are supported. False with a message if the entry is missing or unreadable.
bool zipEntry(const std::vector<std::uint8_t>& archive, const std::string& name, std::vector<std::uint8_t>& out, std::string& error);
// Names of all entries.
std::vector<std::string> zipNames(const std::vector<std::uint8_t>& archive);

}  // namespace inflate
