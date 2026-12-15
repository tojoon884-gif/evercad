#pragma once

#include "core/Geometry.h"
#include "core/Math.h"

#include <algorithm>
#include <cmath>

// Orbit camera around a target point. Pure math: no OpenGL, no widgets, no Qt. It can use a perspective or a parallel (orthographic)
// projection, and jump to the standard views (top, front, ...).
//
// The orientation is a quaternion (the camera's right / up / back axes in world
// space) instead of yaw and pitch, so the view can be rotated about any world axis
// and even rolled, not just orbited with Z kept up.
class Camera {
public:
    // Look direction presets, named by the side the camera is on (SketchUp's conventions).
    enum class StdView { Top, Bottom, Front, Back, Left, Right, Iso };

    Camera() {
        // Default view: from the front-right, a little above, Z up.
        const float yaw = -1.0f, pitch = 0.5f;
        const Vec3 back(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch));
        const Vec3 right = Vec3::crossProduct(Vec3(0, 0, 1), back).normalized();
        const Vec3 up = Vec3::crossProduct(back, right);
        m_rot = Quat::fromAxes(right, up, back);
    }

    Vec3 right() const { return m_rot.rotatedVector(Vec3(1, 0, 0)); }
    Vec3 up() const { return upOf(m_rot); }
    Vec3 back() const { return m_rot.rotatedVector(Vec3(0, 0, 1)); }  // target -> eye

    Vec3 target() const { return m_target; }
    float distance() const { return m_dist; }
    Vec3 eye() const { return m_target + m_dist * back(); }

    Mat4 view() const {
        return Mat4::lookAt(eye(), m_target, up());
    }

    // `depthReach`: how far from the eye the model extends (0 = unknown). Without it the far plane
    // sits at 200x the zoom distance, which cuts the model off when you zoom in close.
    Mat4 projection(float aspect, float depthReach = 0.f) const {
        if (m_ortho) {
            // Same apparent size as the perspective view at the target distance, so switching
            // projection does not change the zoom. The depth range is symmetric around the eye
            // so nothing is clipped when the model is nearer than the eye plane.
            const float hh = halfHeightAtTarget();
            const float reach = std::max(m_dist * 50.f, depthReach);
            return Mat4::ortho(-hh * aspect, hh * aspect, -hh, hh, -reach, reach);
        }
        return Mat4::perspective(kFovDegrees, aspect, std::max(1e-8f, m_dist * 0.02f), std::max(m_dist * 200.f, depthReach));
    }

    bool ortho() const { return m_ortho; }
    Quat rotation() const { return m_rot; }
    // Everything the view depends on at once (the command log's "camera" line).
    void setState(const Quat& rotation, const Vec3& target, float distance, bool ortho) {
        m_rot = rotation.normalized();
        m_target = target;
        m_dist = std::max(1e-6f, distance);
        m_ortho = ortho;
    }
    void setOrtho(bool on) { m_ortho = on; }

    // Turn to a standard view, keeping the target and zoom.
    void setStandardView(StdView v) {
        Vec3 back, upHint(0, 0, 1);
        switch (v) {
        case StdView::Top:    back = {0, 0, 1};  upHint = {0, 1, 0}; break;
        case StdView::Bottom: back = {0, 0, -1}; upHint = {0, 1, 0}; break;
        case StdView::Front:  back = {0, -1, 0}; break;
        case StdView::Back:   back = {0, 1, 0};  break;
        case StdView::Left:   back = {-1, 0, 0}; break;
        case StdView::Right:  back = {1, 0, 0};  break;
        case StdView::Iso:    back = Vec3(1, -1, 1).normalized(); break;
        }
        const Vec3 right = Vec3::crossProduct(upHint, back).normalized();
        const Vec3 up = Vec3::crossProduct(back, right);
        m_rot = Quat::fromAxes(right, up, back);
    }

    // World-space ray through a widget pixel.
    Ray ray(float px, float py, int width, int height) const {
        const float x = 2.0f * px / float(std::max(1, width)) - 1.0f;
        const float y = 1.0f - 2.0f * py / float(std::max(1, height));
        const float aspect = float(width) / float(std::max(1, height));
        const Mat4 inv = (projection(aspect) * view()).inverted();
        const Vec3 nearP = inv.map(Vec3(x, y, -1.0f));
        const Vec3 farP = inv.map(Vec3(x, y, 1.0f));
        const Vec3 d = (farP - nearP).normalized();
        if (!m_ortho) return {nearP, d, 0.f};
        // Parallel projection: rays are parallel, so start every ray on the plane through the
        // eye (instead of the far-behind near plane) to keep ray parameters small and comparable
        // to the perspective case, and report the constant pixel size for pick tolerances.
        const Vec3 o = nearP + d * Vec3::dotProduct(eye() - nearP, d);
        return {o, d, 2.f * halfHeightAtTarget() / float(std::max(1, height))};
    }

    // Widget pixel (logical) where a world point appears. False if it is behind the eye.
    bool project(const Vec3& world, int width, int height, float& outX, float& outY) const {
        const float aspect = float(width) / float(std::max(1, height));
        const Vec4 c = (projection(aspect) * view()) * Vec4(world, 1.0f);
        if (c.w() <= 1e-6f) return false;
        outX = (c.x() / c.w() + 1.0f) * 0.5f * float(width);
        outY = (1.0f - c.y() / c.w()) * 0.5f * float(height);
        return true;
    }

    // Screen pixels per world unit at the view center (the plane through the target).
    // Perspective makes nearer things bigger and farther things smaller, so this is
    // exact only at that depth; it is what the on-screen scale bar shows.
    float pixelsPerUnit(int heightPx) const {
        constexpr float kPi = 3.14159265358979f;
        return float(std::max(1, heightPx)) / (2.f * m_dist * std::tan(kFovDegrees * kPi / 360.f));
    }

    // World units covered by one pixel at distance 1 from the eye.
    // Tools use it to express pick tolerances in pixels.
    float pixelScale(int heightPx) const {
        constexpr float kPi = 3.14159265358979f;
        return 2.f * std::tan(kFovDegrees * kPi / 360.f) / float(std::max(1, heightPx));
    }

    // Mouse orbit, "turntable" style: horizontal drag turns about world Z, vertical
    // drag tilts about the camera's right axis. Tilting stops short of straight up
    // or down while the view is upright, like the old yaw/pitch camera.
    void orbit(float dxPx, float dyPx) {
        const float oldUpZ = up().z();
        const Quat turned =
            Quat::fromAxisAndAngle(0.f, 0.f, 1.f, toDegrees(-dxPx * 0.01f)) * m_rot;
        const Quat tilted =
            (turned * Quat::fromAxisAndAngle(1.f, 0.f, 0.f, toDegrees(-dyPx * 0.01f))).normalized();
        m_rot = (oldUpZ > kMinUpZ && upOf(tilted).z() <= kMinUpZ) ? turned.normalized() : tilted;
    }

    void pan(float dxPx, float dyPx) {
        m_target += (-dxPx * right() + dyPx * up()) * (m_dist * 0.0015f);
    }

    // Zoom about a screen point: the spot under the cursor stays under the cursor.
    // The point is found on the plane through the target facing the camera, then
    // the target slides toward it by the same factor the distance shrinks by.
    // `pivotT` (optional, >= 0): distance along the cursor ray to the model point under the cursor.
    // That point is the one that stays put, so zooming in on something near or far from the
    // focal plane does not make it drift away (or swallow the model) as the distance shrinks.
    void zoomAt(float cursorX, float cursorY, int width, int height, float wheelDelta, float pivotT = -1.f) {
        const float newDist = std::clamp(m_dist * std::pow(0.9985f, wheelDelta), kMinDist, kMaxDist);
        const float f = newDist / m_dist;

        const Ray r = ray(cursorX, cursorY, width, height);
        const Vec3 n = back();
        const float denom = Vec3::dotProduct(r.d, n);
        if (pivotT >= 0.f) {
            const Vec3 p = r.o + r.d * pivotT;
            m_target = p + (m_target - p) * f;
        } else if (std::fabs(denom) > 1e-6f) {
            const float t = Vec3::dotProduct(m_target - r.o, n) / denom;
            const Vec3 p = r.o + r.d * t;  // point under the cursor on the focal plane
            m_target = p + (m_target - p) * f;
        }
        m_dist = newDist;
    }

    // Zoom toward (or away from) a model point that stays where it is on screen: target and eye both scale about
    // it, so zooming in closes in on the point and never passes it.
    void zoomAbout(const Vec3& p, float wheelDelta) {
        const float newDist = std::clamp(m_dist * std::pow(0.9985f, wheelDelta), kMinDist, kMaxDist);
        m_target = p + (m_target - p) * (newDist / m_dist);
        m_dist = newDist;
    }

    // Frame a bounding box. Keeps the current viewing direction.
    void frame(const Vec3& lo, const Vec3& hi) {
        constexpr float kPi = 3.14159265358979f;
        m_target = (lo + hi) * 0.5f;
        const float radius = std::max(0.01f, (hi - lo).length() * 0.5f);
        m_dist = std::max(kMinDist * 10.f, 1.1f * radius / std::sin(kFovDegrees * kPi / 360.f));
    }

private:
    static constexpr float kFovDegrees = 45.f;
    float halfHeightAtTarget() const {
        constexpr float kPi = 3.14159265358979f;
        return m_dist * std::tan(kFovDegrees * kPi / 360.f);
    }
    // Zoom limits (meters from the target): 1 micrometer up close (effectively unlimited), 100 km far away. The old 0.5 m minimum
    // stopped the wheel from zooming in any further.
    static constexpr float kMinDist = 0.000001f;
    static constexpr float kMaxDist = 100000.f;
    static constexpr float kMinUpZ = 0.02f;  // tilt limit: about 89 degrees elevation

    static float toDegrees(float radians) { return radians * 57.29577951308232f; }
    static Vec3 upOf(const Quat& q) { return q.rotatedVector(Vec3(0, 1, 0)); }

    Vec3 m_target{0, 0, 0};
    Quat m_rot;
    float m_dist = 15.0f;
    bool m_ortho = false;
};
