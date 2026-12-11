#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>

// Input types shared by the tools and the view. Plain C++: the window layer (GLFW) and the UI (Dear ImGui)
// translate their own events into these.

struct IPoint {
    int px = 0, py = 0;
    IPoint() = default;
    IPoint(int x_, int y_) : px(x_), py(y_) {}
    int x() const { return px; }
    int y() const { return py; }
    friend IPoint operator-(const IPoint& a, const IPoint& b) { return IPoint(a.px - b.px, a.py - b.py); }
    int manhattanLength() const { return std::abs(px) + std::abs(py); }
};

enum class Mod : unsigned { None = 0, Shift = 1, Control = 2, Alt = 4 };

struct Modifiers {
    unsigned bits = 0;
    Modifiers() = default;
    explicit Modifiers(unsigned b) : bits(b) {}
    bool testFlag(Mod m) const { return (bits & unsigned(m)) != 0; }
    void set(Mod m, bool on) { bits = on ? (bits | unsigned(m)) : (bits & ~unsigned(m)); }
};

// Key codes the tools react to. Letters are their upper-case ASCII codes.
namespace Key {
enum : int {
    None = 0,
    Space = ' ', Comma = ',', Minus = '-', Period = '.',
    Num0 = '0', Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    A = 'A', B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Escape = 256, Return, Enter, Tab, Backspace, Delete,
    Left, Right, Up, Down, Shift, Control, Alt,
};
}  // namespace Key

class ElapsedTimer {
public:
    void restart() { m_t = std::chrono::steady_clock::now(); }
    long long elapsed() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_t).count();
    }

private:
    std::chrono::steady_clock::time_point m_t = std::chrono::steady_clock::now();
};
