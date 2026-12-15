#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// A picture placed in the model (File > Import Image): a scanned house plan, a photo of a sketch, a site map. Like
// SketchUp's Image entity it is drawn on a flat rectangle (a Face with Face::image set, inside a group of its own),
// so Select, Move, Rotate, Scale, Tape Measure resize, Undo, Copy and Paste treat it like any other object.
//
// The file's own bytes (PNG, JPEG, BMP...) are kept as they were, so saving an .evc file embeds the picture at its
// original size and quality. The decoded pixels are what the renderer draws. Images never change once made: faces
// share them through shared_ptr, which keeps undo snapshots cheap.
struct RefImage {
    std::string name;                    // file name without folders ("plan.png"), for the group name
    std::vector<std::uint8_t> encoded;   // the original file's bytes (saved in .evc files)
    int width = 0, height = 0;           // pixels of `rgba`
    std::vector<std::uint8_t> rgba;      // width*height*4 bytes, first row = TOP of the picture; may be empty
                                         // when no decoder was available (the face is then drawn plain)

    float aspect() const { return width > 0 && height > 0 ? float(height) / float(width) : 1.f; }
};

namespace refimage {

// Turns a file's bytes into RGBA pixels (first row on top). The core has no image library of its own: the program
// sets one at start-up (Qt's QImage in qt/main.cpp). Without one, images keep their bytes but are drawn plain.
using Decoder = bool (*)(const std::vector<std::uint8_t>& bytes, int& width, int& height, std::vector<std::uint8_t>& rgba);
void setDecoder(Decoder d);
Decoder decoder();

// An image made from a file's bytes, decoded with the decoder above (null if the bytes are empty, or a decoder is
// set and cannot read them).
std::shared_ptr<const RefImage> fromBytes(std::vector<std::uint8_t> bytes, const std::string& name);

// Pixel size from a PNG or JPEG header, without decoding (so a program with no decoder still gets the picture's
// proportions right). False for other formats.
bool sizeFromHeader(const std::vector<std::uint8_t>& bytes, int& width, int& height);

// Base64 (RFC 4648, no line breaks), for embedding the bytes in the .evc text format.
std::string toBase64(const std::vector<std::uint8_t>& bytes);
bool fromBase64(const std::string& text, std::vector<std::uint8_t>& out);

}  // namespace refimage
