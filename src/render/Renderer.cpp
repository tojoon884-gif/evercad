#include "render/Renderer.h"

#include "core/Picking.h"
#include "core/Units.h"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <map>

namespace {

const char* kVertSrc = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
uniform mat4 uMVP;
out vec3 vNormal;
out vec2 vUV;
void main() {
    vNormal = aNormal;
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

// Two-sided lighting: abs(dot) means face winding never affects the shading.
const char* kFragSrc = R"(#version 330 core
in vec3 vNormal;
in vec2 vUV;
uniform vec4 uColor;
uniform int uLit;
uniform int uTex;          // 1: an imported picture, unlit so a plan reads as drawn
uniform sampler2D uSampler;
uniform float uFade;       // pictures outside the group being edited: mixed toward uColor (the background)
out vec4 outColor;
void main() {
    if (uTex == 1) {
        vec4 t = texture(uSampler, vUV);
        outColor = vec4(mix(t.rgb, uColor.rgb, uFade), uColor.a);
        return;
    }
    if (uLit == 0) { outColor = uColor; return; }
    vec3 n = normalize(vNormal);
    vec3 l = normalize(vec3(0.4, 0.3, 0.9));
    float k = 0.35 + 0.65 * abs(dot(n, l));
    outColor = vec4(uColor.rgb * k, uColor.a);
}
)";

// Thick lines: every segment is 6 vertices (2 triangles). aP is this vertex's end of the
// segment, aQ the other end, aSide is -1/+1 for the two long sides. The quad is built in
// screen space so its width is in pixels at any zoom. A tiny depth bias keeps it in front of
// the faces it lies on.
const char* kThickVertSrc = R"(#version 330 core
layout(location = 0) in vec3 aP;
layout(location = 1) in vec3 aQ;
layout(location = 2) in float aSide;
uniform mat4 uMVP;
uniform vec2 uViewport;   // framebuffer size in pixels
uniform float uWidth;     // line width in pixels
void main() {
    vec4 p = uMVP * vec4(aP, 1.0);
    vec4 q = uMVP * vec4(aQ, 1.0);
    vec2 d = vec2(1.0, 0.0);
    if (p.w > 1e-4 && q.w > 1e-4) {
        vec2 sp = p.xy / p.w * 0.5 * uViewport;
        vec2 sq = q.xy / q.w * 0.5 * uViewport;
        vec2 dd = sq - sp;
        float len = length(dd);
        if (len > 1e-4) d = dd / len;
    }
    vec2 n = vec2(-d.y, d.x);
    float half_ = uWidth * 0.5;
    vec2 offPx = n * aSide * half_ - d * half_;   // sideways, plus a square cap at this end
    p.xy += offPx / (0.5 * uViewport) * p.w;
    p.z -= 0.0004 * p.w;
    gl_Position = p;
}
)";

const char* kThickFragSrc = R"(#version 330 core
uniform vec4 uColor;
out vec4 outColor;
void main() { outColor = uColor; }
)";

const Vec4 kFaceColor{0.86f, 0.82f, 0.74f, 1.f};
constexpr float kSeeThroughOpacity = 0.4f;  // faces of a see-through group (right-click > See Through)
const Vec4 kEdgeColor{0.10f, 0.10f, 0.10f, 1.f};

Vec4 toVec4(const Color& c) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f}; }

// Selection: faces keep their own color; the selected edges are drawn in this blue.
const Vec4 kSelectEdgeColor{0.05f, 0.25f, 0.85f, 1.f};
// While a group is open, everything else is drawn mixed toward this (the background), so it looks faded.
const Vec4 kFadeTo{0.93f, 0.95f, 0.98f, 1.f};

// Geometry grouped by final color, so each color costs one draw call.
// Key = the color packed to 8 bits per channel.


}  // namespace

bool Renderer::Program::build(const char* vertexSrc, const char* fragmentSrc, std::string& error) {
    auto compile = [&](GLenum type, const char* src, GLuint& out) {
        out = glCreateShader(type);
        glShaderSource(out, 1, &src, nullptr);
        glCompileShader(out);
        GLint ok = 0;
        glGetShaderiv(out, GL_COMPILE_STATUS, &ok);
        if (ok) return true;
        GLint len = 0;
        glGetShaderiv(out, GL_INFO_LOG_LENGTH, &len);
        std::string log(size_t(std::max(len, 1)), '\0');
        glGetShaderInfoLog(out, len, nullptr, &log[0]);
        error = std::string(type == GL_VERTEX_SHADER ? "Vertex" : "Fragment") + " shader: " + log;
        return false;
    };
    GLuint vs = 0, fs = 0;
    if (!compile(GL_VERTEX_SHADER, vertexSrc, vs) || !compile(GL_FRAGMENT_SHADER, fragmentSrc, fs)) return false;
    id = glCreateProgram();
    glAttachShader(id, vs);
    glAttachShader(id, fs);
    glLinkProgram(id);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(id, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(id, GL_INFO_LOG_LENGTH, &len);
        std::string log(size_t(std::max(len, 1)), '\0');
        glGetProgramInfoLog(id, len, nullptr, &log[0]);
        error = "Shader link: " + log;
        return false;
    }
    return true;
}

GLint Renderer::Program::loc(const char* name) {
    auto it = locations.find(name);
    if (it != locations.end()) return it->second;
    const GLint l = glGetUniformLocation(id, name);
    locations[name] = l;
    return l;
}

Renderer::~Renderer() {
    // Destroy the Renderer while its GL context is current.
    m_prog.destroy();
    m_thickProg.destroy();
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_thickVbo) glDeleteBuffers(1, &m_thickVbo);
    if (m_thickVao) glDeleteVertexArrays(1, &m_thickVao);
    for (GLuint* b : {&m_faceVbo, &m_edgeVbo, &m_texVbo})
        if (*b) glDeleteBuffers(1, b);
    for (GLuint* a : {&m_faceVao, &m_edgeVao, &m_texVao})
        if (*a) glDeleteVertexArrays(1, a);
    for (auto& [img, t] : m_textures)
        if (t.id) glDeleteTextures(1, &t.id);
}

bool Renderer::initialize() {
    if (!m_prog.build(kVertSrc, kFragSrc, m_error) || !m_thickProg.build(kThickVertSrc, kThickFragSrc, m_error)) return false;

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          reinterpret_cast<void*>(3 * sizeof(float)));

    // The cached model geometry: same layout as m_vao, one buffer each for faces and edges.
    for (auto [vao, vbo] : {std::pair<GLuint*, GLuint*>{&m_faceVao, &m_faceVbo}, {&m_edgeVao, &m_edgeVbo}}) {
        glGenVertexArrays(1, vao);
        glGenBuffers(1, vbo);
        glBindVertexArray(*vao);
        glBindBuffer(GL_ARRAY_BUFFER, *vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    }

    // Picture faces: position, normal, and the picture's u v.
    glGenVertexArrays(1, &m_texVao);
    glGenBuffers(1, &m_texVbo);
    glBindVertexArray(m_texVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_texVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    m_prog.use();
    m_prog.set("uSampler", 0);
    m_prog.set("uTex", 0);
    glUseProgram(0);

    glGenVertexArrays(1, &m_thickVao);
    glGenBuffers(1, &m_thickVbo);
    glBindVertexArray(m_thickVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_thickVbo);
    const GLsizei stride = 7 * sizeof(float);  // aP(3) aQ(3) aSide(1)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    return true;
}

void Renderer::drawThickLines(const std::vector<Vec3>& segments, const Vec4& color, float widthPx,
                              const Mat4& mvp) {
    if (segments.size() < 2) return;
    std::vector<float> v;
    v.reserve(segments.size() / 2 * 6 * 7);
    auto vert = [&v](const Vec3& p, const Vec3& q, float side) {
        v.insert(v.end(), {p.x(), p.y(), p.z(), q.x(), q.y(), q.z(), side});
    };
    for (size_t i = 0; i + 1 < segments.size(); i += 2) {
        const Vec3& a = segments[i];
        const Vec3& b = segments[i + 1];
        vert(a, b, -1.f); vert(a, b, 1.f); vert(b, a, -1.f);   // triangle 1
        vert(a, b, 1.f);  vert(b, a, 1.f); vert(b, a, -1.f);   // triangle 2
    }
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);

    m_thickProg.use();
    m_thickProg.set("uMVP", mvp);
    m_thickProg.set("uViewport", float(vp[2]), float(vp[3]));
    m_thickProg.set("uWidth", widthPx * m_pixelRatio);
    m_thickProg.set("uColor", color);
    glBindVertexArray(m_thickVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_thickVbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * sizeof(float)), v.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(v.size() / 7));
    glBindVertexArray(m_vao);  // back to the normal program's layout
    m_prog.use();
}

void Renderer::push(std::vector<float>& v, const Vec3& p, const Vec3& n) {
    v.insert(v.end(), {p.x(), p.y(), p.z(), n.x(), n.y(), n.z()});
}

void Renderer::draw(GLenum mode, const std::vector<float>& verts, const Vec4& color, bool lit) {
    if (verts.empty()) return;
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    m_prog.set("uColor", color);
    m_prog.set("uLit", lit ? 1 : 0);
    glDrawArrays(mode, 0, GLsizei(verts.size() / 6));
}

void Renderer::setGrid(bool on, const Vec3& cameraTarget, float cameraDistance, float axisLength) {
    m_axisLen = axisLength;
    m_gridOn = on;
    m_gridCenter = cameraTarget;
    m_gridReach = std::max(cameraDistance * 12.f, 20.f * gridLineSpacing());
}

void Renderer::drawGridAndAxes() {
    // Sits just below z = 0 so ground faces draw over it. The grid covers everything the camera can
    // see: it is centered under the view and reaches 12x the camera distance. When that would need
    // too many lines, the spacing grows by factors of 10 (like a map's grid).
    const float g0 = gridLineSpacing();
    const float reach = m_gridReach;
    if (m_gridOn) {
        float g = g0;
        while (2.f * reach / g > 240.f) g *= 10.f;
        const int i0x = int(std::floor((m_gridCenter.x() - reach) / g)), i1x = int(std::ceil((m_gridCenter.x() + reach) / g));
        const int i0y = int(std::floor((m_gridCenter.y() - reach) / g)), i1y = int(std::ceil((m_gridCenter.y() + reach) / g));
        const float x0 = float(i0x) * g, x1 = float(i1x) * g, y0 = float(i0y) * g, y1 = float(i1y) * g;
        const float gz = -std::max(0.02f, reach * 0.0004f);  // a little further down when zoomed out (depth precision)
        std::vector<float> grid;
        for (int i = i0x; i <= i1x; ++i) {
            push(grid, {float(i) * g, y0, gz});
            push(grid, {float(i) * g, y1, gz});
        }
        for (int i = i0y; i <= i1y; ++i) {
            push(grid, {x0, float(i) * g, gz});
            push(grid, {x1, float(i) * g, gz});
        }
        draw(GL_LINES, grid, {0.78f, 0.80f, 0.85f, 1.f}, false);
    }
    if (!m_axesOn) return;
    const float ext = m_axisLen;  // the axes keep their size on screen, whatever the zoom

    std::vector<float> ax, ay, az;
    push(ax, {0, 0, -0.01f}); push(ax, {ext, 0, -0.01f});
    push(ay, {0, 0, -0.01f}); push(ay, {0, ext, -0.01f});
    push(az, {0, 0, 0});      push(az, {0, 0, ext});
    draw(GL_LINES, ax, colors::kAxisX, false);
    draw(GL_LINES, ay, colors::kAxisY, false);
    draw(GL_LINES, az, colors::kAxisZ, false);
}

void Renderer::render(const Document& doc, const Overlay& overlay, const Mat4& mvp, float surfaceOpacity) {
    // Set every piece of state we rely on, every frame. The UI (Dear ImGui) draws after this
    // function and changes GL state (depth test off, blending, scissor...). Enabling depth test once in
    // initialize() is therefore not enough: from the second frame on faces would draw in creation order.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);  // must be on before glClear, or the depth buffer is not cleared
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glLineWidth(1.f);

    glClearColor(0.93f, 0.95f, 0.98f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    m_prog.use();
    m_prog.set("uMVP", mvp);
    glBindVertexArray(m_vao);

    // The grid and axes are only background: no depth test and no depth writes, so they can never
    // be compared against (or show through) a surface. Every opaque face is drawn over them next,
    // whatever its depth; see-through surfaces blend over them on purpose.
    glDisable(GL_DEPTH_TEST);
    drawGridAndAxes();
    glEnable(GL_DEPTH_TEST);

    const std::uint64_t key = fingerprint(doc);
    if (!m_cache.valid || key != m_cache.key) rebuildCache(doc, key);
    const int maxLevel = m_cache.maxLevel;

    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 1.0f);  // keep edges from z-fighting with their faces

    // See-through surfaces: blend, and stop faces writing depth so things behind them (and
    // hidden edges) still draw. The separate alpha function keeps the framebuffer's alpha at 1,
    // otherwise the whole widget would become translucent against the desktop.
    const bool seeThrough = surfaceOpacity < 0.999f;
    if (seeThrough) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
    }
    glBindVertexArray(m_faceVao);
    m_prog.set("uLit", 1);
    // Two passes: solid faces, then the faces of see-through groups (Document::isSeeThrough) blended at half
    // opacity on top without writing depth, so what lies behind or inside them still shows.
    auto drawFaces = [&](bool groupSeeThrough, float opacity) {
        size_t r = 0;
        for (int lv = 0; lv <= maxLevel; ++lv) {
            const float back = float(maxLevel - lv);  // the outermost (level 0) face is pushed back the most
            glPolygonOffset(1.0f + back, 1.0f + 4.0f * back);
            for (; r < m_cache.faces.size() && m_cache.faces[r].level == lv; ++r) {
                if (m_cache.faces[r].seeThrough != groupSeeThrough) continue;
                Vec4 c = m_cache.faces[r].color;
                c.setW(opacity);
                m_prog.set("uColor", c);
                glDrawArrays(GL_TRIANGLES, m_cache.faces[r].first, m_cache.faces[r].count);
            }
            bool texBound = false;  // imported pictures of this level
            for (const TexRange& t : m_cache.textured) {
                if (t.level != lv || t.seeThrough != groupSeeThrough) continue;
                if (!texBound) {
                    glBindVertexArray(m_texVao);
                    glActiveTexture(GL_TEXTURE0);
                    m_prog.set("uTex", 1);
                    texBound = true;
                }
                glBindTexture(GL_TEXTURE_2D, t.texture);
                Vec4 c = kFadeTo;
                c.setW(opacity);
                m_prog.set("uColor", c);
                m_prog.set("uFade", t.faded ? 0.7f : 0.f);
                glDrawArrays(GL_TRIANGLES, t.first, t.count);
            }
            if (texBound) {
                m_prog.set("uTex", 0);
                glBindTexture(GL_TEXTURE_2D, 0);
                glBindVertexArray(m_faceVao);
            }
        }
    };
    drawFaces(false, surfaceOpacity);
    if (m_cache.anySeeThrough) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
        drawFaces(true, kSeeThroughOpacity * surfaceOpacity);
        if (!seeThrough) {
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }
    glBindVertexArray(m_vao);
    if (seeThrough) {
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // Hover highlights blend with what is under them (a color with alpha < 1 is a tint). On an imported picture the
    // tint is always light, so the plan stays readable under the cursor.
    if (!overlay.faces.empty()) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    }
    for (const Overlay::FaceHighlight& h : overlay.faces) {
        if (h.face < 0 || h.face >= int(doc.faces().size())) continue;
        const Face& f = doc.faces()[size_t(h.face)];
        std::vector<float> hl;
        for (size_t k = 1; k + 1 < f.verts.size(); ++k) {
            push(hl, f.verts[0]);
            push(hl, f.verts[k]);
            push(hl, f.verts[k + 1]);
        }
        Vec4 c = h.color;
        if (f.image) c.setW(std::min(c.w(), 0.25f));
        draw(GL_TRIANGLES, hl, c, false);
    }
    if (!overlay.faces.empty()) glDisable(GL_BLEND);
    glDisable(GL_POLYGON_OFFSET_FILL);

    glBindVertexArray(m_edgeVao);
    m_prog.set("uLit", 0);
    for (const Range& e : m_cache.edges) {
        m_prog.set("uColor", e.color);
        glDrawArrays(GL_LINES, e.first, e.count);
    }
    glBindVertexArray(m_vao);

    // Guide lines: dashed, so they read as construction aids. An infinite guide is drawn out to
    // +-100 m; the dash length follows the grid spacing of the current unit.
    {
        const float dash = std::max(0.02f, gridLineSpacing() * 0.2f);
        std::vector<float> g, gsel;
        for (const Guide& gd : doc.guides()) {
            const Vec3 v = gd.b - gd.a;
            const float len = v.length();
            if (len < 1e-6f) continue;
            const Vec3 dir = v / len;
            const float t0 = gd.infinite ? -100.f : 0.f;
            const float t1 = gd.infinite ? 100.f : len;
            for (float t = t0; t < t1; t += dash * 2.f) {
                push(gd.selected ? gsel : g, gd.a + dir * t);
                push(gd.selected ? gsel : g, gd.a + dir * std::min(t + dash, t1));
            }
        }
        if (!g.empty()) draw(GL_LINES, g, colors::kGuide, false);
        if (!gsel.empty()) draw(GL_LINES, gsel, colors::kSelect, false);  // selected guides: selection blue
    }

    if (!doc.guidePoints().empty()) {
        std::vector<float> gp, gs;
        for (const GuidePoint& g : doc.guidePoints())
            if (!g.hidden) push(g.selected ? gs : gp, g.p);
        glPointSize(8.f);
        if (!gp.empty()) draw(GL_POINTS, gp, colors::kGuide, false);
        glPointSize(12.f);  // selected guide points: bigger and in the selection blue
        if (!gs.empty()) draw(GL_POINTS, gs, colors::kSelect, false);
    }

    // Dimensions: extension lines from the measured points out past the dimension line, the dimension line, and an
    // architectural tick (a short 45 degree stroke) at each end. Drawn over the model, so they never hide in a wall;
    // the text is painted by the UI (View::dimensionLabels).
    if (!doc.dimensions().empty()) {
        std::vector<Vec3> plain, sel;
        for (const Dimension& dm : doc.dimensions()) {
            std::vector<Vec3>& out = dm.selected ? sel : plain;
            const float len = dm.length();
            if (len < 1e-6f) continue;
            const Vec3 dir = (dm.lineB() - dm.lineA()) / len;
            const float tick = std::clamp(len * 0.03f, 0.01f, 0.12f);
            const float off = dm.offset.length();
            const Vec3 out1 = off > 1e-6f ? dm.offset / off : Vec3(0, 0, 0);
            // Extension lines from each measured point to its end of the dimension line, starting a little off the
            // point and running a little past the line. (Along one axis, b's extension line need not be parallel to
            // a's.)
            for (const auto& [p, e] : {std::pair<Vec3, Vec3>{dm.a, dm.lineA()}, std::pair<Vec3, Vec3>{dm.b, dm.lineB()}}) {
                const float el = (e - p).length();
                if (el < 1e-6f) continue;
                const Vec3 u = (e - p) / el;
                const float gap = std::min(tick * 0.5f, el * 0.2f);
                out.push_back(p + u * gap);
                out.push_back(e + u * tick);
            }
            out.push_back(dm.lineA());
            out.push_back(dm.lineB());
            const Vec3 slash = off > 1e-6f ? (dir + out1).normalized() * (tick * 0.7f) : Vec3(0, 0, 0);
            if (off > 1e-6f)
                for (const Vec3& e : {dm.lineA(), dm.lineB()}) {
                    out.push_back(e - slash);
                    out.push_back(e + slash);
                }
        }
        glDisable(GL_DEPTH_TEST);
        drawThickLines(plain, Vec4(0.12f, 0.12f, 0.14f, 1.f), 1.5f, mvp);
        drawThickLines(sel, colors::kSelect, 2.f, mvp);
        glEnable(GL_DEPTH_TEST);
    }

    // Selected edges: plain blue lines, a little wider than normal edges (SketchUp style, no casing).
    drawThickLines(m_cache.selected, kSelectEdgeColor, 2.f, mvp);

    // Tool overlay on top of everything, so rubber-band lines stay visible.
    glDisable(GL_DEPTH_TEST);
    {  // one draw per color, not per line (a placed part previews hundreds of lines)
        std::vector<std::pair<Vec4, std::vector<float>>> byColor;
        auto bucket = [&](const Vec4& c) -> std::vector<float>& {
            for (auto& kv : byColor)
                if (kv.first == c) return kv.second;
            byColor.push_back({c, {}});
            return byColor.back().second;
        };
        for (const Overlay::Line& l : overlay.lines) {
            std::vector<float>& v = bucket(l.color);
            push(v, l.a);
            push(v, l.b);
        }
        for (const auto& kv : byColor) draw(GL_LINES, kv.second, kv.first, false);
        byColor.clear();
        for (const Overlay::Marker& m : overlay.markers) push(bucket(m.color), m.p);
        glPointSize(9.f);
        for (const auto& kv : byColor) draw(GL_POINTS, kv.second, kv.first, false);
    }
    glEnable(GL_DEPTH_TEST);

    // Leave nothing bound: the UI (Dear ImGui) draws right after this.
    glBindVertexArray(0);
    glUseProgram(0);
}

// FNV-1a over everything the cached geometry depends on.
std::uint64_t Renderer::fingerprint(const Document& doc) {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&h](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            h ^= (v >> (8 * i)) & 0xFF;
            h *= 1099511628211ull;
        }
    };
    auto mixVec = [&](const Vec3& p) {
        for (float f : {p.x(), p.y(), p.z()}) {
            std::uint32_t u;
            std::memcpy(&u, &f, 4);
            mix(u);
        }
    };
    auto mixColor = [&](const Color& c) { mix(c.set ? (0x1000000u | c.key()) : 0u); };
    mix(std::uint32_t(doc.faces().size()));
    for (const Face& f : doc.faces()) {
        mix(std::uint32_t(f.verts.size()) | (f.selected ? 0x10000u : 0u) | (f.invisible() ? 0x20000u : 0u) | (f.faded ? 0x40000u : 0u) | (f.seeThrough ? 0x80000u : 0u));
        mixColor(f.color);
        for (const Vec3& v : f.verts) mixVec(v);
        if (f.image) {
            const std::uintptr_t p = reinterpret_cast<std::uintptr_t>(f.image.get());
            mix(std::uint32_t(p));
            mix(std::uint32_t(std::uint64_t(p) >> 32));
            mixVec(f.texO);
            mixVec(f.texU);
            mixVec(f.texV);
        }
    }
    mix(std::uint32_t(doc.edges().size()));
    for (const Edge& e : doc.edges()) {
        mix((e.selected ? 1u : 0u) | (e.invisible() ? 2u : 0u) | (e.faded ? 4u : 0u));
        mixColor(e.color);
        mixVec(e.a);
        mixVec(e.b);
    }
    return h;
}

void Renderer::rebuildCache(const Document& doc, std::uint64_t key) {
    m_cache = Cache();
    m_cache.key = key;
    m_cache.valid = true;

    // Faces: grouped by stacking level, then by color, in one buffer.
    const std::vector<int> levels = faceStackLevels(doc);
    std::map<std::pair<int, std::uint64_t>, std::pair<Vec4, std::vector<float>>> faceGroups;
    std::vector<float> texVerts;
    for (size_t fi = 0; fi < doc.faces().size(); ++fi) {
        const Face& f = doc.faces()[fi];
        if (f.invisible() || f.verts.size() < 3) continue;
        const int lv = std::min(levels[fi], 8);
        m_cache.maxLevel = std::max(m_cache.maxLevel, lv);
        if (f.image && !f.image->rgba.empty()) {
            // The picture's u v at a point: solve p - O = s (U - O) + t (V - O) in the picture's plane. A face that
            // no longer lies in that plane (geometry rebuilt around it) is drawn plain instead.
            const Vec3 a = f.texU - f.texO, b = f.texV - f.texO;
            const float aa = Vec3::dotProduct(a, a), ab = Vec3::dotProduct(a, b), bb = Vec3::dotProduct(b, b);
            const float det = aa * bb - ab * ab;
            const Vec3 n = f.normal();
            const Vec3 pn = Vec3::crossProduct(a, b);
            const float pl = pn.length();
            const bool inPlane = det > 1e-12f && pl > 1e-9f && std::fabs(Vec3::dotProduct(n, pn / pl)) > 0.999f &&
                                 std::fabs(Vec3::dotProduct(f.verts[0] - f.texO, pn / pl)) < 1e-3f;
            const GLuint tex = inPlane ? textureFor(f.image) : 0;
            if (tex) {
                auto put = [&](const Vec3& p) {
                    const Vec3 d = p - f.texO;
                    const float da = Vec3::dotProduct(d, a), db = Vec3::dotProduct(d, b);
                    const float s = (da * bb - db * ab) / det, t = (db * aa - da * ab) / det;
                    texVerts.insert(texVerts.end(), {p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), s, 1.f - t});
                };
                const GLint first = GLint(texVerts.size() / 8);
                for (size_t k = 1; k + 1 < f.verts.size(); ++k) {
                    put(f.verts[0]);
                    put(f.verts[k]);
                    put(f.verts[k + 1]);
                }
                m_cache.textured.push_back({tex, first, GLsizei(texVerts.size() / 8) - first, lv, f.faded, f.seeThrough});
                m_cache.anySeeThrough = m_cache.anySeeThrough || f.seeThrough;
                continue;
            }
        }
        Vec4 shown = f.color.set ? toVec4(f.color) : kFaceColor;
        if (f.faded) shown = shown * 0.30f + kFadeTo * 0.70f;  // outside the group being edited
        const std::uint64_t ck = (std::uint64_t(f.color.set ? f.color.key() : 0xFFFFFFu) << 2) | (f.faded ? 1u : 0u) |
                                 (f.seeThrough ? 2u : 0u);
        auto& g = faceGroups[{lv, ck}];
        g.first = shown;
        m_cache.anySeeThrough = m_cache.anySeeThrough || f.seeThrough;
        const Vec3 n = f.normal();
        for (size_t k = 1; k + 1 < f.verts.size(); ++k) {
            push(g.second, f.verts[0], n);
            push(g.second, f.verts[k], n);
            push(g.second, f.verts[k + 1], n);
        }
    }
    std::vector<float> all;
    for (const auto& [k, g] : faceGroups) {
        m_cache.faces.push_back({g.first, GLint(all.size() / 6), GLsizei(g.second.size() / 6), k.first, (k.second & 2u) != 0});
        all.insert(all.end(), g.second.begin(), g.second.end());
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_faceVbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(all.size() * sizeof(float)), all.empty() ? nullptr : all.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, m_texVbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(texVerts.size() * sizeof(float)), texVerts.empty() ? nullptr : texVerts.data(),
                 GL_DYNAMIC_DRAW);
    dropUnusedTextures();

    // Edges by color; selected ones are drawn thick each frame from m_cache.selected.
    std::map<std::uint32_t, std::pair<Vec4, std::vector<float>>> edgeGroups;
    for (const Edge& e : doc.edges()) {
        if (e.invisible()) continue;
        if (e.selected) {
            m_cache.selected.push_back(e.a);
            m_cache.selected.push_back(e.b);
            continue;
        }
        auto& g = edgeGroups[(e.color.set ? e.color.key() : 0xFF000000u) ^ (e.faded ? 0x80000000u : 0u)];
        g.first = e.color.set ? toVec4(e.color) : kEdgeColor;
        if (e.faded) g.first = g.first * 0.25f + kFadeTo * 0.75f;
        push(g.second, e.a);
        push(g.second, e.b);
    }
    all.clear();
    for (const auto& [k, g] : edgeGroups) {
        m_cache.edges.push_back({g.first, GLint(all.size() / 6), GLsizei(g.second.size() / 6), 0});
        all.insert(all.end(), g.second.begin(), g.second.end());
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_edgeVbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(all.size() * sizeof(float)), all.empty() ? nullptr : all.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
}

GLuint Renderer::textureFor(const std::shared_ptr<const RefImage>& img) {
    auto it = m_textures.find(img.get());
    if (it != m_textures.end()) {
        if (it->second.image.lock() == img) return it->second.id;
        glDeleteTextures(1, &it->second.id);  // a new picture at the address of one that is gone
        m_textures.erase(it);
    }
    GLint maxSize = 4096;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    // A picture bigger than the graphics card takes is sampled down (every k-th pixel) to fit.
    int k = 1;
    while (img->width / k > maxSize || img->height / k > maxSize) ++k;
    const int w = img->width / k, h = img->height / k;
    if (w < 1 || h < 1) return 0;
    std::vector<std::uint8_t> small;
    const std::uint8_t* pixels = img->rgba.data();
    if (k > 1) {
        small.resize(size_t(w) * size_t(h) * 4);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                std::memcpy(&small[(size_t(y) * size_t(w) + size_t(x)) * 4],
                            &img->rgba[(size_t(y) * size_t(k) * size_t(img->width) + size_t(x) * size_t(k)) * 4], 4);
        pixels = small.data();
    }
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    // Back to OpenGL's default: Qt's text drawing over the view uploads its glyphs assuming 4, and garbles the
    // labels (lengths, the scale bar) when it is left at 1.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    m_textures[img.get()] = {img, id};
    return id;
}

void Renderer::dropUnusedTextures() {
    for (auto it = m_textures.begin(); it != m_textures.end();) {
        if (it->second.image.expired()) {  // no longer in the model nor in the undo history
            glDeleteTextures(1, &it->second.id);
            it = m_textures.erase(it);
        } else {
            ++it;
        }
    }
}
