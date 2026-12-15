#pragma once

#include "core/Document.h"
#include "render/Overlay.h"

#include "render/GL.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Draws a Document plus a tool Overlay. Needs a current OpenGL 3.3 core context
// (the Viewport guarantees that). It only reads the model; it never edits it.
class Renderer {
public:
    ~Renderer();

    // Needs a current OpenGL 3.3 core context and gl::load() done. Returns false (with a message in
    // lastError()) if the shaders do not compile.
    bool initialize();
    const std::string& lastError() const { return m_error; }
    // surfaceOpacity: 1 draws solid faces; lower values blend them so you can see through to
    // what is behind (and to hidden edges).
    // Grid on/off, and what the camera looks at, so the grid can fill the whole view.
    void setGrid(bool on, const Vec3& cameraTarget, float cameraDistance, float axisLength);
    void setAxes(bool on) { m_axesOn = on; }
    void render(const Document& doc, const Overlay& overlay, const Mat4& mvp, float surfaceOpacity = 1.f);

    // Device pixels per logical pixel (HiDPI screens), so line widths look the same everywhere.
    void setPixelRatio(float r) { m_pixelRatio = r; }

private:
    void draw(GLenum mode, const std::vector<float>& verts, const Vec4& color, bool lit);
    static void push(std::vector<float>& v, const Vec3& p, const Vec3& n = {});
    void drawGridAndAxes();
    bool m_gridOn = true;
    bool m_axesOn = true;
    Vec3 m_gridCenter;
    float m_axisLen = 1.f;     // world length of the colored axes (kept constant on screen)
    float m_gridReach = 20.f;  // how far (world units) the grid is drawn from its center
    // Lines of a given width in screen pixels. Plain GL_LINES cannot be wider than 1 pixel in a
    // core profile on most drivers, so each segment is drawn as a screen-aligned quad instead.
    void drawThickLines(const std::vector<Vec3>& segments, const Vec4& color, float widthPx,
                        const Mat4& mvp);

    // A linked shader program with cached uniform locations.
    struct Program {
        GLuint id = 0;
        std::map<std::string, GLint> locations;
        bool build(const char* vertexSrc, const char* fragmentSrc, std::string& error);
        void use() const { glUseProgram(id); }
        GLint loc(const char* name);
        void set(const char* name, int v) { glUniform1i(loc(name), v); }
        void set(const char* name, float v) { glUniform1f(loc(name), v); }
        void set(const char* name, float a, float b) { glUniform2f(loc(name), a, b); }
        void set(const char* name, const Vec4& c) { glUniform4f(loc(name), c.x(), c.y(), c.z(), c.w()); }
        void set(const char* name, const Mat4& m) { glUniformMatrix4fv(loc(name), 1, GL_TRUE, m.data()); }  // Mat4 is row-major
        void destroy() { if (id) glDeleteProgram(id); id = 0; }
    };
    Program m_prog;
    Program m_thickProg;
    std::string m_error;
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_thickVao = 0;
    GLuint m_thickVbo = 0;

    // The model's faces and edges stay on the GPU between frames and are rebuilt only when the document changes
    // (detected by a fingerprint of everything drawn): orbiting, zooming and hovering cost no rebuild.
    struct Range {
        Vec4 color;
        GLint first;
        GLsizei count;
        int level;  // faces: stacking level (see faceStackLevels)
        bool seeThrough = false;  // faces of a see-through group: blended after the solid ones
    };
    // Faces showing an imported picture (Face::image), drawn from m_texVbo (position, normal, picture u v).
    struct TexRange {
        GLuint texture;
        GLint first;
        GLsizei count;
        int level;
        bool faded;
        bool seeThrough;
    };
    struct Cache {
        bool valid = false;
        std::uint64_t key = 0;
        std::vector<Range> faces, edges;
        std::vector<TexRange> textured;
        int maxLevel = 0;
        bool anySeeThrough = false;  // some face is in a see-through group
        std::vector<Vec3> selected;  // selected edges, drawn thick
    };
    static std::uint64_t fingerprint(const Document& doc);
    void rebuildCache(const Document& doc, std::uint64_t key);
    Cache m_cache;
    GLuint m_faceVao = 0, m_faceVbo = 0, m_edgeVao = 0, m_edgeVbo = 0;
    GLuint m_texVao = 0, m_texVbo = 0;
    // One OpenGL texture per picture, made the first time the picture is drawn and kept while the picture exists
    // (in the model or in the undo history). Keyed by address; the weak pointer tells a reused address apart.
    struct Texture {
        std::weak_ptr<const RefImage> image;
        GLuint id = 0;
    };
    std::map<const RefImage*, Texture> m_textures;
    GLuint textureFor(const std::shared_ptr<const RefImage>& img);
    void dropUnusedTextures();
    float m_pixelRatio = 1.f;
};
