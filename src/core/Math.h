#pragma once

#include "core/Vec3.h"

#include <array>
#include <cmath>

// Standard C++ replacements for the Qt math types the view code used (Vec4, QMatrix4x4, QQuaternion).
// Conventions match Qt/OpenGL: right-handed, column vectors, matrices multiply as M * v, and
// perspective()/ortho()/lookAt() produce the same matrices as the Qt functions of the same name.

// Four floats (colors, homogeneous points). Same accessors and operators as Vec4.
class Vec4 {
public:
    constexpr Vec4() : xp(0), yp(0), zp(0), wp(0) {}
    constexpr Vec4(float x, float y, float z, float w) : xp(x), yp(y), zp(z), wp(w) {}
    Vec4(const Vec3& v, float w) : xp(v.x()), yp(v.y()), zp(v.z()), wp(w) {}
    constexpr float x() const { return xp; }
    constexpr float y() const { return yp; }
    constexpr float z() const { return zp; }
    constexpr float w() const { return wp; }
    void setX(float v) { xp = v; }
    void setY(float v) { yp = v; }
    void setZ(float v) { zp = v; }
    void setW(float v) { wp = v; }
    friend Vec4 operator+(const Vec4& a, const Vec4& b) { return Vec4(a.xp + b.xp, a.yp + b.yp, a.zp + b.zp, a.wp + b.wp); }
    friend Vec4 operator-(const Vec4& a, const Vec4& b) { return Vec4(a.xp - b.xp, a.yp - b.yp, a.zp - b.zp, a.wp - b.wp); }
    friend Vec4 operator*(const Vec4& a, float f) { return Vec4(a.xp * f, a.yp * f, a.zp * f, a.wp * f); }
    friend Vec4 operator*(float f, const Vec4& a) { return a * f; }
    friend bool operator==(const Vec4& a, const Vec4& b) { return a.xp == b.xp && a.yp == b.yp && a.zp == b.zp && a.wp == b.wp; }
    friend bool operator!=(const Vec4& a, const Vec4& b) { return !(a == b); }

private:
    float xp, yp, zp, wp;
};

// 4x4 matrix, stored row by row: m[row][col]. data() is the row-major layout (what QMatrix4x4(const float*) reads).
class Mat4 {
public:
    Mat4() { for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) m[r][c] = r == c ? 1.f : 0.f; }

    float& at(int r, int c) { return m[r][c]; }
    float at(int r, int c) const { return m[r][c]; }
    const float* data() const { return &m[0][0]; }  // row-major, 16 floats

    friend Mat4 operator*(const Mat4& a, const Mat4& b) {
        Mat4 o;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) {
                float s = 0.f;
                for (int k = 0; k < 4; ++k) s += a.m[r][k] * b.m[k][c];
                o.m[r][c] = s;
            }
        return o;
    }
    friend Vec4 operator*(const Mat4& a, const Vec4& v) {
        const float in[4] = {v.x(), v.y(), v.z(), v.w()};
        float o[4];
        for (int r = 0; r < 4; ++r) o[r] = a.m[r][0] * in[0] + a.m[r][1] * in[1] + a.m[r][2] * in[2] + a.m[r][3] * in[3];
        return Vec4(o[0], o[1], o[2], o[3]);
    }

    // Transforms a point and divides by w (like QMatrix4x4::map(Vec3)).
    Vec3 map(const Vec3& p) const {
        const Vec4 r = *this * Vec4(p, 1.f);
        const float w = std::fabs(r.w()) > 1e-30f ? r.w() : 1e-30f;
        return Vec3(r.x() / w, r.y() / w, r.z() / w);
    }

    Mat4 transposed() const {
        Mat4 o;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) o.m[r][c] = m[c][r];
        return o;
    }

    // General inverse (cofactors). Returns identity if the matrix is singular, like Qt.
    Mat4 inverted(bool* ok = nullptr) const {
        const float* a = data();
        float inv[16];
        inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
        inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
        inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
        inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
        inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
        inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
        inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
        inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
        inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
        inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
        inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
        inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
        inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
        inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
        inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
        inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
        const float det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        if (std::fabs(det) < 1e-30f) {
            if (ok) *ok = false;
            return Mat4();
        }
        if (ok) *ok = true;
        Mat4 o;
        for (int i = 0; i < 16; ++i) (&o.m[0][0])[i] = inv[i] / det;
        return o;
    }

    // Same matrices as QMatrix4x4::lookAt / perspective / ortho applied to an identity matrix.
    static Mat4 lookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        const Vec3 f = (center - eye).normalized();
        const Vec3 s = Vec3::crossProduct(f, up).normalized();
        const Vec3 u = Vec3::crossProduct(s, f);
        Mat4 o;
        o.m[0][0] = s.x(); o.m[0][1] = s.y(); o.m[0][2] = s.z(); o.m[0][3] = -Vec3::dotProduct(s, eye);
        o.m[1][0] = u.x(); o.m[1][1] = u.y(); o.m[1][2] = u.z(); o.m[1][3] = -Vec3::dotProduct(u, eye);
        o.m[2][0] = -f.x(); o.m[2][1] = -f.y(); o.m[2][2] = -f.z(); o.m[2][3] = Vec3::dotProduct(f, eye);
        return o;
    }
    static Mat4 perspective(float fovDegrees, float aspect, float nearP, float farP) {
        const float t = 1.f / std::tan(fovDegrees * 3.14159265358979f / 360.f);
        Mat4 o;
        o.m[0][0] = t / aspect;
        o.m[1][1] = t;
        o.m[2][2] = (farP + nearP) / (nearP - farP);
        o.m[2][3] = 2.f * farP * nearP / (nearP - farP);
        o.m[3][2] = -1.f;
        o.m[3][3] = 0.f;
        return o;
    }
    static Mat4 ortho(float l, float r, float b, float t, float n, float f) {
        Mat4 o;
        o.m[0][0] = 2.f / (r - l);
        o.m[1][1] = 2.f / (t - b);
        o.m[2][2] = -2.f / (f - n);
        o.m[0][3] = -(r + l) / (r - l);
        o.m[1][3] = -(t + b) / (t - b);
        o.m[2][3] = -(f + n) / (f - n);
        return o;
    }

private:
    float m[4][4];
};

// Unit quaternion rotation (w, x, y, z), like QQuaternion.
struct Quat {
    float w = 1, x = 0, y = 0, z = 0;
    constexpr Quat() = default;
    constexpr Quat(float w_, float x_, float y_, float z_) : w(w_), x(x_), y(y_), z(z_) {}

    static Quat fromAxisAndAngle(float ax, float ay, float az, float degrees) {
        const float len = std::sqrt(ax * ax + ay * ay + az * az);
        if (len < 1e-12f) return Quat();
        const float half = degrees * 3.14159265358979f / 360.f;
        const float s = std::sin(half) / len;
        return Quat(std::cos(half), ax * s, ay * s, az * s);
    }
    // The rotation that turns the world axes into the given (orthonormal, right-handed) ones.
    static Quat fromAxes(const Vec3& xA, const Vec3& yA, const Vec3& zA) {
        const float m00 = xA.x(), m10 = xA.y(), m20 = xA.z();
        const float m01 = yA.x(), m11 = yA.y(), m21 = yA.z();
        const float m02 = zA.x(), m12 = zA.y(), m22 = zA.z();
        const float tr = m00 + m11 + m22;
        Quat q;
        if (tr > 0.f) {
            const float s = std::sqrt(tr + 1.f) * 2.f;
            q = Quat(0.25f * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s);
        } else if (m00 > m11 && m00 > m22) {
            const float s = std::sqrt(1.f + m00 - m11 - m22) * 2.f;
            q = Quat((m21 - m12) / s, 0.25f * s, (m01 + m10) / s, (m02 + m20) / s);
        } else if (m11 > m22) {
            const float s = std::sqrt(1.f + m11 - m00 - m22) * 2.f;
            q = Quat((m02 - m20) / s, (m01 + m10) / s, 0.25f * s, (m12 + m21) / s);
        } else {
            const float s = std::sqrt(1.f + m22 - m00 - m11) * 2.f;
            q = Quat((m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25f * s);
        }
        return q.normalized();
    }

    Quat normalized() const {
        const float l = std::sqrt(w * w + x * x + y * y + z * z);
        return l > 0.f ? Quat(w / l, x / l, y / l, z / l) : Quat();
    }
    Quat conjugated() const { return Quat(w, -x, -y, -z); }
    friend Quat operator*(const Quat& a, const Quat& b) {  // apply b first, then a
        return Quat(a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
                    a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                    a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                    a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w);
    }
    Vec3 rotatedVector(const Vec3& v) const {
        const Quat r = *this * Quat(0.f, v.x(), v.y(), v.z()) * conjugated();
        return Vec3(r.x, r.y, r.z);
    }
};
