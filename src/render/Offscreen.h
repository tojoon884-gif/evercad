#pragma once

#include "render/GL.h"

#include <algorithm>
#include <cstdint>
#include <vector>

// An off-screen color + depth target, for exporting or printing the view at any size and for tests.
class Offscreen {
public:
    ~Offscreen() { destroy(); }
    bool create(int width, int height) {
        destroy();
        m_w = width;
        m_h = height;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_prev);
        glGenFramebuffers(1, &m_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glGenRenderbuffers(1, &m_color);
        glBindRenderbuffer(GL_RENDERBUFFER, m_color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_color);
        glGenRenderbuffers(1, &m_depth);
        glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
        const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_prev));
        if (!ok) destroy();
        return ok;
    }
    // Draw into it (remember to glViewport(0, 0, width, height)); end() restores what was bound before.
    void begin() {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_prev);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, m_w, m_h);
    }
    void end() { glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_prev)); }

    // RGBA pixels, first row = TOP of the image. Call between begin() and end().
    std::vector<std::uint8_t> readRgba() const {
        std::vector<std::uint8_t> bottomUp(size_t(m_w) * size_t(m_h) * 4), out(bottomUp.size());
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, m_w, m_h, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
        const size_t row = size_t(m_w) * 4;
        for (int y = 0; y < m_h; ++y)
            std::copy(bottomUp.begin() + std::ptrdiff_t(size_t(m_h - 1 - y) * row),
                      bottomUp.begin() + std::ptrdiff_t(size_t(m_h - y) * row), out.begin() + std::ptrdiff_t(size_t(y) * row));
        return out;
    }
    int width() const { return m_w; }
    int height() const { return m_h; }
    bool valid() const { return m_fbo != 0; }

    void destroy() {
        if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
        if (m_color) glDeleteRenderbuffers(1, &m_color);
        if (m_depth) glDeleteRenderbuffers(1, &m_depth);
        m_fbo = m_color = m_depth = 0;
    }

private:
    GLuint m_fbo = 0, m_color = 0, m_depth = 0;
    GLint m_prev = 0;
    int m_w = 0, m_h = 0;
};

// A multisampled (anti-aliased) color + depth target. The window's own default framebuffer may have no multisampling
// whatever was requested, so the 3D view is drawn here and then blitted (resolved) into the window.
class MsaaTarget {
public:
    ~MsaaTarget() { destroy(); }
    // False if the driver cannot do it; callers then draw directly.
    bool ensure(int width, int height, int samples = 4) {
        if (m_fbo && width == m_w && height == m_h) return true;
        if (m_failed && width == m_w && height == m_h) return false;
        GLint prev = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
        destroy();
        m_w = width;
        m_h = height;
        GLint maxS = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &maxS);
        const int n = std::min<int>(samples, maxS);
        bool ok = n >= 2 && width > 0 && height > 0;
        if (ok) {
            glGenFramebuffers(1, &m_fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
            glGenRenderbuffers(1, &m_color);
            glBindRenderbuffer(GL_RENDERBUFFER, m_color);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, n, GL_RGBA8, width, height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_color);
            glGenRenderbuffers(1, &m_depth);
            glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, n, GL_DEPTH_COMPONENT24, width, height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
            ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(prev));
        if (!ok) {
            destroy();
            m_w = width;
            m_h = height;
            m_failed = true;
        } else {
            m_failed = false;
        }
        return ok;
    }
    void begin() {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_prev);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, m_w, m_h);
    }
    // Resolve into the framebuffer that was bound at begin(), at window position (x, y) (GL origin bottom-left).
    void endAndBlit(int x, int y) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(m_prev));
        glBlitFramebuffer(0, 0, m_w, m_h, x, y, x + m_w, y + m_h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(m_prev));
    }
    void destroy() {
        if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
        if (m_color) glDeleteRenderbuffers(1, &m_color);
        if (m_depth) glDeleteRenderbuffers(1, &m_depth);
        m_fbo = m_color = m_depth = 0;
    }

private:
    GLuint m_fbo = 0, m_color = 0, m_depth = 0;
    GLint m_prev = 0;
    int m_w = 0, m_h = 0;
    bool m_failed = false;
};
