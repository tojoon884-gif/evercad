#pragma once

#include <cstdint>

// An optional 8-bit RGB color stored on edges and faces. `set == false` means
// "unpainted": the renderer then uses its default face / edge color.
// Kept free of Qt so the core layer stays light.
struct Color {
    std::uint8_t r = 0, g = 0, b = 0;
    bool set = false;

    static Color rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) { return {r, g, b, true}; }

    // Packs into one integer, handy as a map key for batching by color.
    std::uint32_t key() const { return (std::uint32_t(r) << 16) | (std::uint32_t(g) << 8) | b; }

    bool operator==(const Color& o) const {
        return set == o.set && (!set || (r == o.r && g == o.g && b == o.b));
    }
    bool operator!=(const Color& o) const { return !(*this == o); }
};
