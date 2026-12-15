#pragma once

// A minimal OpenGL 3.3 core loader: just the types, constants and functions the renderer uses. No system GL
// headers and no extra library (works with GLFW's glfwGetProcAddress on Linux and Windows, or with
// glXGetProcAddress / wglGetProcAddress in tests). Call gl::load(getProc) once with a current context.
//
// The functions are global function pointers with the usual names (glEnable, glDrawArrays, ...), so do not
// include the system <GL/gl.h> in a file that includes this one (GLFW_INCLUDE_NONE is defined for the build).

#include <cstddef>
#include <cstdint>

#ifdef _WIN32
#define MS_GLAPI __stdcall
#else
#define MS_GLAPI
#endif

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLfloat = float;
using GLchar = char;
using GLubyte = unsigned char;
using GLsizeiptr = std::ptrdiff_t;

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_STENCIL_TEST 0x0B90
#define GL_CULL_FACE 0x0B44
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_LEQUAL 0x0203
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_TRIANGLES 0x0004
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RGBA 0x1908
#define GL_RGBA8 0x8058
#define GL_ARRAY_BUFFER 0x8892
#define GL_STREAM_DRAW 0x88E0
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_VIEWPORT 0x0BA2
#define GL_VERSION 0x1F02
#define GL_RENDERER 0x1F01
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_ZERO 0
#define GL_ONE 1
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_FRAMEBUFFER 0x8D40
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_MAX_SAMPLES 0x8D57
#ifndef GL_NEAREST
#define GL_NEAREST 0x2600
#endif
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_MAX_TEXTURE_SIZE 0x0D33

// X(return type, name, (parameters))
#define MS_GL_FUNCTIONS(X)                                                                                    \
    X(void, glEnable, (GLenum))                                                                               \
    X(void, glDisable, (GLenum))                                                                              \
    X(void, glDepthFunc, (GLenum))                                                                            \
    X(void, glDepthMask, (GLboolean))                                                                         \
    X(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))                                        \
    X(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))                                               \
    X(void, glClear, (GLbitfield))                                                                            \
    X(void, glLineWidth, (GLfloat))                                                                           \
    X(void, glPointSize, (GLfloat))                                                                           \
    X(void, glPolygonOffset, (GLfloat, GLfloat))                                                              \
    X(void, glBlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum))                                            \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei))                                                     \
    X(void, glGetIntegerv, (GLenum, GLint*))                                                                  \
    X(const GLubyte*, glGetString, (GLenum))                                                                  \
    X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))                            \
    X(void, glPixelStorei, (GLenum, GLint))                                                                   \
    X(void, glFinish, ())                                                                                     \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei))                                                           \
    X(void, glGenVertexArrays, (GLsizei, GLuint*))                                                            \
    X(void, glDeleteVertexArrays, (GLsizei, const GLuint*))                                                   \
    X(void, glBindVertexArray, (GLuint))                                                                      \
    X(void, glGenBuffers, (GLsizei, GLuint*))                                                                 \
    X(void, glDeleteBuffers, (GLsizei, const GLuint*))                                                        \
    X(void, glBindBuffer, (GLenum, GLuint))                                                                   \
    X(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum))                                          \
    X(void, glEnableVertexAttribArray, (GLuint))                                                              \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*))                  \
    X(GLuint, glCreateShader, (GLenum))                                                                       \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*))                            \
    X(void, glCompileShader, (GLuint))                                                                        \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint*))                                                          \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                         \
    X(void, glDeleteShader, (GLuint))                                                                         \
    X(GLuint, glCreateProgram, ())                                                                            \
    X(void, glAttachShader, (GLuint, GLuint))                                                                 \
    X(void, glLinkProgram, (GLuint))                                                                          \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint*))                                                         \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                        \
    X(void, glDeleteProgram, (GLuint))                                                                        \
    X(void, glUseProgram, (GLuint))                                                                           \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar*))                                                   \
    X(void, glUniform1i, (GLint, GLint))                                                                      \
    X(void, glUniform1f, (GLint, GLfloat))                                                                    \
    X(void, glUniform2f, (GLint, GLfloat, GLfloat))                                                           \
    X(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))                                         \
    X(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*))                                  \
    X(void, glGenFramebuffers, (GLsizei, GLuint*))                                                            \
    X(void, glDeleteFramebuffers, (GLsizei, const GLuint*))                                                   \
    X(void, glBindFramebuffer, (GLenum, GLuint))                                                              \
    X(void, glGenRenderbuffers, (GLsizei, GLuint*))                                                           \
    X(void, glDeleteRenderbuffers, (GLsizei, const GLuint*))                                                  \
    X(void, glBindRenderbuffer, (GLenum, GLuint))                                                             \
    X(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei))                                        \
    X(void, glRenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))                    \
    X(void, glBlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))   \
    X(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))                                      \
    X(GLenum, glCheckFramebufferStatus, (GLenum))                                                             \
    X(void, glGenTextures, (GLsizei, GLuint*))                                                                \
    X(void, glDeleteTextures, (GLsizei, const GLuint*))                                                       \
    X(void, glBindTexture, (GLenum, GLuint))                                                                  \
    X(void, glActiveTexture, (GLenum))                                                                        \
    X(void, glTexParameteri, (GLenum, GLenum, GLint))                                                         \
    X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))       \
    X(void, glGenerateMipmap, (GLenum))

// The pointers live in namespace gl, so their linker names (gl::glGetString) never collide with the real libGL
// functions: a global variable named glGetString in the program would replace libGL's glGetString for every shared
// library loaded into the process too (Qt's GLX plugin crashed calling it). The using-declarations keep the plain
// names working in our own code.
namespace gl {
#define MS_GL_DECLARE(ret, name, params) extern ret(MS_GLAPI* name) params;
MS_GL_FUNCTIONS(MS_GL_DECLARE)
#undef MS_GL_DECLARE
}  // namespace gl
#define MS_GL_USING(ret, name, params) using gl::name;
MS_GL_FUNCTIONS(MS_GL_USING)
#undef MS_GL_USING

namespace gl {
using GetProc = void* (*)(const char* name);
// Loads every function above. Returns false (and names the first missing function in `missing`) if one is not available.
bool load(GetProc getProc, const char** missing = nullptr);
}  // namespace gl
