#pragma once

// What the SketchUp readers (SkpLegacy.cpp for SketchUp 3 to 2020 files, SkpVff.cpp for 2021 and later) hand to
// the importer: raw entities per component definition, in SketchUp's own units (inches, z up), before anything
// is placed or converted. Ids are the file's own object numbers (legacy: store-map slots; 2021+: entity ids).

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace skp {

using Id = long long;

struct Face {
    // Each loop: (edge id, +1 = walk the edge from its first to its second vertex, -1 = reversed).
    // The first loop is the outer boundary, the others are holes.
    std::vector<std::vector<std::pair<Id, int>>> loops;
    Id material = 0;      // 0 = default (inherits the material of the component it is in)
    Id backMaterial = 0;
    Id layer = 0;
    bool hidden = false;
};

struct Instance {
    Id definition = 0;
    // SketchUp's 13-value placement: 0-8 a 3x3 (row-major: x' = m0 x + m1 y + m2 z + m9), 9-11 translation,
    // 12 a scale s applied to all of it: p' = s * (R p + t).
    std::array<double, 13> m{};
    Id material = 0;
    Id layer = 0;
    bool hidden = false;
};

enum EdgeFlag : std::uint8_t { kEdgeHidden = 0x01, kEdgeSoft = 0x08, kEdgeSmooth = 0x10 };

struct Entities {
    std::unordered_map<Id, std::array<double, 3>> vertices;
    std::unordered_map<Id, std::pair<Id, Id>> edges;  // edge id -> its two vertex ids
    std::unordered_map<Id, std::uint8_t> edgeFlags;
    std::unordered_map<Id, Id> edgeLayers;
    std::vector<Id> edgeOrder;                         // edges in file order
    std::unordered_map<Id, Face> faces;
    std::vector<Id> faceOrder;
    std::vector<Instance> instances;
};

struct Material {
    std::string name;
    std::uint8_t r = 128, g = 128, b = 128;
    double opacity = 1.0;
};

struct Layer {
    std::string name;
    bool hidden = false;
};

struct Definition {
    std::string name;
    bool isGroup = false;
    Entities ents;
};

struct Model {
    std::string version;  // "{20.0.363}"
    std::unordered_map<Id, Material> materials;
    std::unordered_map<Id, Layer> layers;
    std::unordered_map<Id, Definition> definitions;
    Entities root;
    int unreadRootEntities = 0;  // legacy files: root entities the reader had to give up on
};

// Readers. `data` is the whole file. False with a message in `error` if the file cannot be read.
bool readLegacy(const std::vector<std::uint8_t>& data, Model& out, std::string& error);
bool readVff(const std::vector<std::uint8_t>& data, Model& out, std::string& error);
bool isLegacy(const std::vector<std::uint8_t>& data);

}  // namespace skp
