#pragma once

#include <cmath>

// A 3D vector of floats (z is up). Same interface as the part of Qt's QVector3D the program used, so the
// model code builds without Qt.
class Vec3 {
public:
    constexpr Vec3() : xp(0), yp(0), zp(0) {}
    constexpr Vec3(float x, float y, float z) : xp(x), yp(y), zp(z) {}

    constexpr float x() const { return xp; }
    constexpr float y() const { return yp; }
    constexpr float z() const { return zp; }
    void setX(float v) { xp = v; }
    void setY(float v) { yp = v; }
    void setZ(float v) { zp = v; }
    float& operator[](int i) { return i == 0 ? xp : (i == 1 ? yp : zp); }
    float operator[](int i) const { return i == 0 ? xp : (i == 1 ? yp : zp); }

    bool isNull() const { return xp == 0.f && yp == 0.f && zp == 0.f; }
    float lengthSquared() const { return xp * xp + yp * yp + zp * zp; }
    float length() const { return std::sqrt(lengthSquared()); }
    Vec3 normalized() const {
        const float l = length();
        return l > 0.f ? Vec3(xp / l, yp / l, zp / l) : Vec3();
    }
    void normalize() { *this = normalized(); }
    float distanceToPoint(const Vec3& p) const { return (*this - p).length(); }

    static float dotProduct(const Vec3& a, const Vec3& b) { return a.xp * b.xp + a.yp * b.yp + a.zp * b.zp; }
    static Vec3 crossProduct(const Vec3& a, const Vec3& b) {
        return Vec3(a.yp * b.zp - a.zp * b.yp, a.zp * b.xp - a.xp * b.zp, a.xp * b.yp - a.yp * b.xp);
    }

    Vec3& operator+=(const Vec3& o) { xp += o.xp; yp += o.yp; zp += o.zp; return *this; }
    Vec3& operator-=(const Vec3& o) { xp -= o.xp; yp -= o.yp; zp -= o.zp; return *this; }
    Vec3& operator*=(float f) { xp *= f; yp *= f; zp *= f; return *this; }
    Vec3& operator/=(float f) { xp /= f; yp /= f; zp /= f; return *this; }

    friend Vec3 operator+(const Vec3& a, const Vec3& b) { return Vec3(a.xp + b.xp, a.yp + b.yp, a.zp + b.zp); }
    friend Vec3 operator-(const Vec3& a, const Vec3& b) { return Vec3(a.xp - b.xp, a.yp - b.yp, a.zp - b.zp); }
    friend Vec3 operator*(const Vec3& a, float f) { return Vec3(a.xp * f, a.yp * f, a.zp * f); }
    friend Vec3 operator*(float f, const Vec3& a) { return a * f; }
    friend Vec3 operator/(const Vec3& a, float f) { return Vec3(a.xp / f, a.yp / f, a.zp / f); }
    friend Vec3 operator-(const Vec3& a) { return Vec3(-a.xp, -a.yp, -a.zp); }
    friend bool operator==(const Vec3& a, const Vec3& b) { return a.xp == b.xp && a.yp == b.yp && a.zp == b.zp; }
    friend bool operator!=(const Vec3& a, const Vec3& b) { return !(a == b); }

private:
    float xp, yp, zp;
};
