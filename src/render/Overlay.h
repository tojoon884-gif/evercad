#pragma once

#include "core/Str.h"
#include "core/Input.h"
#include "core/Vec3.h"
#include "core/Math.h"
#include <vector>

// Transient visuals a tool wants drawn this frame (rubber-band lines, hover
// highlights, snap markers). Tools fill it in paintOverlay(); the renderer
// draws it. Nothing here touches the Document.
struct Overlay {
    struct Line { Vec3 a, b; Vec4 color; };
    struct FaceHighlight { int face; Vec4 color; };
    struct Marker { Vec3 p; Vec4 color; };
    struct Label { Vec3 p; Str text; };  // text drawn next to a world point (e.g. an angle)

    std::vector<Line> lines;
    std::vector<FaceHighlight> faces;
    std::vector<Marker> markers;
    std::vector<Label> labels;

    void addLine(const Vec3& a, const Vec3& b, const Vec4& color) { lines.push_back({a, b, color}); }

    void addLoop(const std::vector<Vec3>& pts, const Vec4& color) {
        for (size_t i = 0; i < pts.size(); ++i) addLine(pts[i], pts[(i + 1) % pts.size()], color);
    }

    void highlightFace(int index, const Vec4& color) { faces.push_back({index, color}); }
    void addMarker(const Vec3& p, const Vec4& color) { markers.push_back({p, color}); }
    void addLabel(const Vec3& p, const Str& text) { labels.push_back({p, text}); }
};

namespace colors {
inline const Vec4 kPreview{0.10f, 0.35f, 0.95f, 1.f};
inline const Vec4 kAxisX{0.85f, 0.20f, 0.20f, 1.f};
inline const Vec4 kAxisY{0.20f, 0.70f, 0.20f, 1.f};
inline const Vec4 kAxisZ{0.20f, 0.30f, 0.90f, 1.f};
inline const Vec4 kSnap{0.10f, 0.75f, 0.30f, 1.f};
inline const Vec4 kSnapMid{0.05f, 0.75f, 0.85f, 1.f};
inline const Vec4 kSnapCenter{0.95f, 0.55f, 0.10f, 1.f};
inline const Vec4 kSelect{0.15f, 0.45f, 1.00f, 1.f};
inline const Vec4 kHover{1.00f, 0.72f, 0.25f, 1.f};
inline const Vec4 kGuide{0.20f, 0.65f, 0.95f, 1.f};
inline const Vec4 kDelete{0.95f, 0.35f, 0.35f, 1.f};
}  // namespace colors
