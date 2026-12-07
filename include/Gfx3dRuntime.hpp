#pragma once

// std/gfx3d -- a 3D window, shaped like std/gfx.
//
// The loop is gfx's loop: open, then poll / clear / draw / present until
// closed(). What changes is what a draw means. gfx owns a framebuffer and
// writes pixels into it; gfx3d hands triangles to the GPU and lets the depth
// buffer decide what is in front, so there is no gfx.get here and no
// gfx.save -- there is no array of pixels to read back.
//
// WRITTEN FROM SCRATCH, which here means what it means everywhere else in
// this compiler:
//
//   No GL headers. <GL/gl.h> is not installed on every machine that can run
//   a GL program, and requiring it would put a -dev package between a user
//   and a spinning cube. The entry points this file calls are declared below
//   and fetched by name at run time, so the build needs nothing but a C++
//   compiler and the program needs nothing but a driver.
//
//   No GLU, no GLEW, no GLFW, no glm. gluPerspective and gluLookAt live in
//   libGLU, which is a separate library and frequently absent; both are
//   twenty lines of arithmetic and are written out in __nexa_g3_perspective
//   and __nexa_g3_look_at instead. The cube is six faces of two triangles,
//   spelled out.
//
//   The default is OpenGL 1.1 -- glBegin, glEnd, glLoadMatrixf -- which every
//   driver exports directly from the system library. gfx3d.renderer("OpenGL 3.3")
//   asks for a core-profile context instead, and the same vertex batch is
//   submitted through a shader loaded by wglGetProcAddress / glXGetProcAddress.
//   The 1.1 path is unchanged, and it is what opens when the 3.3 context or
//   its shader cannot be built.
//
// gfx3d.renderer("vulkan") and gfx3d.renderer("vulkan 1.4") open Vulkan 1.4
// on Windows when the loader and a 1.4 device are there. gfx3d.backend()
// answers "vulkan 1.4" only in that case. If 1.4 cannot be created, the
// window opens on OpenGL instead and backend() says which OpenGL that was.
//
// Platforms: Windows (Win32 + WGL), macOS (Cocoa + NSOpenGL), Linux (X11 +
// GLX) and the browser (WebGL). The first three are one renderer and three
// windows; the browser is a second renderer, because WebGL has none of the
// fixed-function pipeline the others draw with. The geometry is described
// once either way -- see "the vertex batch" below, which is the seam.
// Anywhere with no backend, gfx3d.open returns 0 and every other call does
// nothing -- the same "no window open is not an error" rule gfx has.
//
// Sound is not in this file. gfx3d.sound / play / loop / stop / volume, and
// the raw stream under them, are std/gfx's mixer -- see soundStackCpp in
// GfxRuntime.hpp, which is emitted once for the program and ahead of this
// runtime. There is one of it between the two modules and that is deliberate:
// two would be two opens of the same device, which on waveOut gets you two
// streams fighting over the speaker and on the Linux kernel PCM path fails
// outright, so a program drawing in both 2D and 3D would have had audio that
// neither module could account for. What this file contributes is the two
// calls that reach it -- __nexa_gfx3d_poll tops the mixer up and
// __nexa_gfx3d_close takes the stream down, both ahead of their window checks,
// because the stream is not the window's.
//
// Nor is sound positional. There is no gfx3d.sound_at(x, y, z): panning a
// voice by where it sits relative to the eye wants a stereo mixer, and this
// one sums to mono because that is what all four devices open.

#include <string>

namespace nexa {

// Defined below; the runtime is assembled from these three pieces.
inline std::string gfx3dPlatformCpp(bool shader, bool aa, bool fog, bool tex);
inline std::string gfx3dApiCpp(bool pad, bool aa, bool fog);
// Splices the multisample path into a runtime string. A program that never
// calls gfx3d.antialias does not run this, so its source stays as written.
inline void gfx3dApplyAa(std::string& s);
// The same, for gfx3d.fog. Off in every program that never calls it.
inline void gfx3dApplyFog(std::string& s);
// The same on Vulkan: a pass over the finished frame (gfx3d_fog_vk.inc).
inline void gfx3dApplyFogVk(std::string& s);
// The two shared fragment shaders, OpenGL 3.3's and WebGL's, as written in
// the runtime: f(begin, end) for each, the span of its text. An edit made
// through this reaches those two and no other shader. f may change the text;
// the second is looked up again after the first has run.
template <class F> inline void gfx3dEachMainFs(std::string& s, F f) {
    const char* names[2] = { "static const char* __nexa_g33_fs =\n", "static const char* __nexa_g3_fs =\n" };
    for (const char* n : names) {
        const size_t a = s.find(n);
        if (a == std::string::npos) continue;
        const size_t e = s.find("\";\n", a);
        if (e == std::string::npos) continue;
        f(a, e);
    }
}
// Just after the texture's block ("c *= t.rgb;" and its brace) in each of the
// two, whatever else has been put after it: where an edit to the surface's
// colour goes. With want, only a shader whose text holds it.
inline void gfx3dAfterTexture(std::string& s, const std::string& add, const char* want = nullptr) {
    gfx3dEachMainFs(s, [&](size_t a, size_t e) {
        if (want && s.find(want, a) >= e) return;
        const std::string tex = "    \"    c *= t.rgb;\\n\"\n    \"  }\\n\"\n";
        const size_t at = s.find(tex, a);
        if (at == std::string::npos || at >= e) return;
        s.insert(at + tex.size(), add);
    });
}
// gfx3d.mirror. A program that never calls it does not run this.
inline void gfx3dApplyMirror(std::string& s);
// gfx3d.shadow. The light's picture, then the camera's. Off unless asked for.
inline void gfx3dApplyShadow(std::string& s);
// gfx3d.lamp. A light with a place. Off unless asked for, and applied after
// the shadow so a program that uses both can be bright inside the shade.
inline void gfx3dApplyLamp(std::string& s);
// The lamp's and glint's own programs on the default window, fogged.
inline void gfx3dLegacyProgFog(std::string& s);
// gfx3d.glint. A tight highlight toward the camera. Off unless asked for,
// and applied after the lamp so it can ride that light as well as the sun.
inline void gfx3dApplyGlint(std::string& s);
// gfx3d.bloom. A soft glow around bright pixels, once the picture is drawn.
// Off unless asked for.
inline void gfx3dApplyBloom(std::string& s);
// gfx3d.rays, exposure, grade and vignette: shafts from the sun and how the
// finished frame is exposed and coloured. Two slices, each off unless asked.
inline void gfx3dApplyLook(std::string& s, bool rays, bool grade);
// gfx3d_post.inc: what bloom and the look draw with, on every GL renderer.
inline void gfx3dApplyPost(std::string& s, bool bloom, bool rays, bool grade);
// gfx3d.use(t, size): a texture repeated every size units. Off unless asked.
inline void gfx3dApplyTile(std::string& s);
// gfx3d.relief(h, depth): a height image that bends the light and the texture
// lookup per pixel. Off unless asked, and applied after every other slice.
inline void gfx3dApplyRelief(std::string& s);
// gfx3d.merge / merged: shapes kept as one mesh in world coordinates.
inline void gfx3dApplyMerge(std::string& s, bool tile);
inline void gfx3dApplyMergeModel(std::string& s);
inline std::string gfx3dMergeCpp();
inline std::string gfx3dModelCpp();
inline std::string gfx3dEllipsoidCpp();

inline std::string gfx3dRuntimeCpp(bool pad, bool shader, bool aa, bool fog, bool mirror, bool shadow, bool lamp, bool glint, bool bloom,
                                   bool rays = false, bool grade = false, bool tile = false, bool relief = false, bool merge = false,
                                   bool tex = true) {
    std::string s = R"NEXA_GFX3D(
// ---------------------------------------------------------------------------
// std/gfx3d runtime
// ---------------------------------------------------------------------------

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
  #include <windows.h>
#elif defined(NEXA_WASM)
  // Emscripten's own headers, which ship with em++ itself -- unlike a GL
  // development package, having the compiler means having these. The WebGL
  // context attributes are a struct whose layout has to match exactly, which
  // is the one thing not worth hand-declaring.
  #include <emscripten/emscripten.h>
  #include <emscripten/html5.h>
  #include <time.h>
#elif defined(__APPLE__)
  #import <Cocoa/Cocoa.h>
  #include <dlfcn.h>
  #include <time.h>
#elif defined(__linux__)
  // keysym.h and time.h are named, not left to arrive through Xutil.h and
  // the C++ headers: newer X11 and libstdc++ releases no longer bring them.
  #include <X11/Xlib.h>
  #include <X11/Xutil.h>
  #include <X11/keysym.h>
  #include <dlfcn.h>
  #include <time.h>
#endif

// --- the slice of OpenGL 1.1 this runtime uses ------------------------------
//
// Declared here rather than included, so no GL development package is needed
// to build a Nexa program. The names and signatures are the ABI every driver
// has exported since 1995; the constants are their standard values.

typedef unsigned int  __nexa_GLenum;
typedef unsigned int  __nexa_GLbitfield;
typedef int           __nexa_GLint;
typedef int           __nexa_GLsizei;
typedef float         __nexa_GLfloat;
typedef unsigned char __nexa_GLubyte;
typedef void          __nexa_GLvoid;
typedef unsigned int  __nexa_GLuint;
typedef char          __nexa_GLchar;
typedef long          __nexa_GLsizeiptr;

#define NEXA_GL_DEPTH_BUFFER_BIT 0x00000100u
#define NEXA_GL_COLOR_BUFFER_BIT 0x00004000u
#define NEXA_GL_LINES            0x0001u
#define NEXA_GL_TRIANGLES        0x0004u
#define NEXA_GL_VERTEX_ARRAY     0x8074u
#define NEXA_GL_COLOR_ARRAY      0x8076u
#define NEXA_GL_DEPTH_TEST       0x0B71u
#define NEXA_GL_CULL_FACE        0x0B44u
#define NEXA_GL_BACK             0x0405u
#define NEXA_GL_CCW              0x0901u
#define NEXA_GL_MODELVIEW        0x1700u
#define NEXA_GL_PROJECTION       0x1701u
#define NEXA_GL_FLOAT            0x1406u
#define NEXA_GL_ARRAY_BUFFER     0x8892u
#define NEXA_GL_DYNAMIC_DRAW     0x88E8u
#define NEXA_GL_STATIC_DRAW      0x88E4u
#define NEXA_GL_FRAGMENT_SHADER  0x8B30u
#define NEXA_GL_VERTEX_SHADER    0x8B31u
#define NEXA_GL_COMPILE_STATUS   0x8B81u
#define NEXA_GL_LINK_STATUS      0x8B82u
// For laying std/gfx's framebuffer over the frame -- one textured quad, blended.
// Also OpenGL 1.1, apart from BGRA: that is the byte order a Windows gfx
// framebuffer is kept in, and every Windows GL implementation, down to the
// software one in opengl32.dll itself, accepts it.
#define NEXA_GL_TEXTURE_2D          0x0DE1u
#define NEXA_GL_BLEND               0x0BE2u
#define NEXA_GL_SRC_ALPHA           0x0302u
#define NEXA_GL_ONE_MINUS_SRC_ALPHA 0x0303u
#define NEXA_GL_RGBA                0x1908u
#define NEXA_GL_BGRA                0x80E1u
#define NEXA_GL_UNSIGNED_BYTE       0x1401u
#define NEXA_GL_TEXTURE_MAG_FILTER  0x2800u
#define NEXA_GL_TEXTURE_MIN_FILTER  0x2801u
#define NEXA_GL_NEAREST             0x2600u
// gfx3d.texture: repeat, and mipmaps built here rather than asked of a driver
// that may be OpenGL 1.1.
#define NEXA_GL_LINEAR              0x2601u
#define NEXA_GL_LINEAR_MIPMAP_LINEAR 0x2703u
#define NEXA_GL_TEXTURE_WRAP_S      0x2802u
#define NEXA_GL_TEXTURE_WRAP_T      0x2803u
#define NEXA_GL_REPEAT              0x2901u
#define NEXA_GL_TEXTURE_COORD_ARRAY 0x8078u
// A see-through texture: fragments under half opacity are dropped.
#define NEXA_GL_ALPHA_TEST          0x0BC0u
#define NEXA_GL_GREATER             0x0204u

#if defined(_WIN32)
  #define NEXA_GLAPI __stdcall
#else
  #define NEXA_GLAPI
#endif

typedef void (NEXA_GLAPI *__nexa_pfn_glClearColor)(__nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);
typedef void (NEXA_GLAPI *__nexa_pfn_glClear)(__nexa_GLbitfield);
typedef void (NEXA_GLAPI *__nexa_pfn_glEnable)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glDisable)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glCullFace)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glFrontFace)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glViewport)(__nexa_GLint, __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei);
typedef void (NEXA_GLAPI *__nexa_pfn_glMatrixMode)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glLoadMatrixf)(const __nexa_GLfloat*);
typedef void (NEXA_GLAPI *__nexa_pfn_glBegin)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glEnd)(void);
typedef void (NEXA_GLAPI *__nexa_pfn_glVertex3f)(__nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);
typedef void (NEXA_GLAPI *__nexa_pfn_glColor3ub)(__nexa_GLubyte, __nexa_GLubyte, __nexa_GLubyte);
typedef void (NEXA_GLAPI *__nexa_pfn_glGenTextures)(__nexa_GLsizei, __nexa_GLuint*);
typedef void (NEXA_GLAPI *__nexa_pfn_glDeleteTextures)(__nexa_GLsizei, const __nexa_GLuint*);
typedef void (NEXA_GLAPI *__nexa_pfn_glBindTexture)(__nexa_GLenum, __nexa_GLuint);
typedef void (NEXA_GLAPI *__nexa_pfn_glTexImage2D)(__nexa_GLenum, __nexa_GLint, __nexa_GLint,
                                                    __nexa_GLsizei, __nexa_GLsizei, __nexa_GLint,
                                                    __nexa_GLenum, __nexa_GLenum, const void*);
typedef void (NEXA_GLAPI *__nexa_pfn_glTexSubImage2D)(__nexa_GLenum, __nexa_GLint, __nexa_GLint,
                                                       __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei,
                                                       __nexa_GLenum, __nexa_GLenum, const void*);
typedef void (NEXA_GLAPI *__nexa_pfn_glTexParameteri)(__nexa_GLenum, __nexa_GLenum, __nexa_GLint);
typedef void (NEXA_GLAPI *__nexa_pfn_glBlendFunc)(__nexa_GLenum, __nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glTexCoord2f)(__nexa_GLfloat, __nexa_GLfloat);
// Vertex arrays: OpenGL 1.1 as well, and the difference between one call a
// batch and two calls a vertex.
typedef void (NEXA_GLAPI *__nexa_pfn_glEnableClientState)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glDisableClientState)(__nexa_GLenum);
typedef void (NEXA_GLAPI *__nexa_pfn_glVertexPointer)(__nexa_GLint, __nexa_GLenum, __nexa_GLsizei, const void*);
typedef void (NEXA_GLAPI *__nexa_pfn_glColorPointer)(__nexa_GLint, __nexa_GLenum, __nexa_GLsizei, const void*);
typedef void (NEXA_GLAPI *__nexa_pfn_glDrawArrays)(__nexa_GLenum, __nexa_GLint, __nexa_GLsizei);
typedef void (NEXA_GLAPI *__nexa_pfn_glPushMatrix)(void);
typedef void (NEXA_GLAPI *__nexa_pfn_glPopMatrix)(void);
typedef void (NEXA_GLAPI *__nexa_pfn_glMultMatrixf)(const __nexa_GLfloat*);
typedef void (NEXA_GLAPI *__nexa_pfn_glTexCoordPointer)(__nexa_GLint, __nexa_GLenum, __nexa_GLsizei, const void*);
typedef void (NEXA_GLAPI *__nexa_pfn_glAlphaFunc)(__nexa_GLenum, __nexa_GLfloat);

// The GLES2 entry points the WebGL backend calls. Emscripten links these in
// itself, so unlike the desktop table they are ordinary symbols rather than
// pointers looked up at run time -- but they are still declared here rather
// than included, for the same reason: a runtime that declares what it calls
// cannot be broken by a header that is not there.
#if defined(NEXA_WASM)
extern "C" {
__nexa_GLuint glCreateShader(__nexa_GLenum);
void glShaderSource(__nexa_GLuint, __nexa_GLsizei, const __nexa_GLchar* const*, const __nexa_GLint*);
void glCompileShader(__nexa_GLuint);
void glGetShaderiv(__nexa_GLuint, __nexa_GLenum, __nexa_GLint*);
void glDeleteShader(__nexa_GLuint);
__nexa_GLuint glCreateProgram(void);
void glAttachShader(__nexa_GLuint, __nexa_GLuint);
void glLinkProgram(__nexa_GLuint);
void glGetProgramiv(__nexa_GLuint, __nexa_GLenum, __nexa_GLint*);
void glUseProgram(__nexa_GLuint);
__nexa_GLint glGetUniformLocation(__nexa_GLuint, const __nexa_GLchar*);
)NEXA_GFX3D"
    // Only gfx3d.shader asks the driver why a shader would not build; the
    // built-in ones are known to compile, so these two are emitted only for a
    // program that asks -- which keeps a program drawing with the shader
    // gfx3d ships generated exactly as it was, to the byte.
    + (shader ? std::string(R"NEXA_GFX3D(void glGetShaderInfoLog(__nexa_GLuint, __nexa_GLsizei, __nexa_GLsizei*, __nexa_GLchar*);
void glGetProgramInfoLog(__nexa_GLuint, __nexa_GLsizei, __nexa_GLsizei*, __nexa_GLchar*);
)NEXA_GFX3D") : std::string())
    + R"NEXA_GFX3D(__nexa_GLint glGetAttribLocation(__nexa_GLuint, const __nexa_GLchar*);
void glUniformMatrix4fv(__nexa_GLint, __nexa_GLsizei, __nexa_GLubyte, const __nexa_GLfloat*);
void glGenBuffers(__nexa_GLsizei, __nexa_GLuint*);
void glBindBuffer(__nexa_GLenum, __nexa_GLuint);
void glBufferData(__nexa_GLenum, __nexa_GLsizeiptr, const void*, __nexa_GLenum);
void glEnableVertexAttribArray(__nexa_GLuint);
void glVertexAttribPointer(__nexa_GLuint, __nexa_GLint, __nexa_GLenum, __nexa_GLubyte, __nexa_GLsizei, const void*);
void glDrawArrays(__nexa_GLenum, __nexa_GLint, __nexa_GLsizei);
// The seven the two backends share, which on wasm are linked rather than
// looked up; __nexa_g3_load_gl points the table at them.
void glClearColor(__nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);
void glClear(__nexa_GLbitfield);
void glEnable(__nexa_GLenum);
void glDisable(__nexa_GLenum);
void glCullFace(__nexa_GLenum);
void glFrontFace(__nexa_GLenum);
void glViewport(__nexa_GLint, __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei);
// The std/gfx overlay: a texture and a second, textured program. Declared for
// every wasm build and linked only into one that draws an overlay, since an
// extern nothing calls costs nothing.
void glGenTextures(__nexa_GLsizei, __nexa_GLuint*);
void glDeleteTextures(__nexa_GLsizei, const __nexa_GLuint*);
void glBindTexture(__nexa_GLenum, __nexa_GLuint);
void glTexImage2D(__nexa_GLenum, __nexa_GLint, __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei,
                  __nexa_GLint, __nexa_GLenum, __nexa_GLenum, const void*);
void glTexSubImage2D(__nexa_GLenum, __nexa_GLint, __nexa_GLint, __nexa_GLint, __nexa_GLsizei,
                     __nexa_GLsizei, __nexa_GLenum, __nexa_GLenum, const void*);
void glTexParameteri(__nexa_GLenum, __nexa_GLenum, __nexa_GLint);
void glBlendFunc(__nexa_GLenum, __nexa_GLenum);
void glUniform1i(__nexa_GLint, __nexa_GLint);
void glUniform1f(__nexa_GLint, __nexa_GLfloat);
void glDisableVertexAttribArray(__nexa_GLuint);
}
#endif

struct __nexa_GL {
    __nexa_pfn_glClearColor  ClearColor  = nullptr;
    __nexa_pfn_glClear       Clear       = nullptr;
    __nexa_pfn_glEnable      Enable      = nullptr;
    __nexa_pfn_glDisable     Disable     = nullptr;
    __nexa_pfn_glCullFace    CullFace    = nullptr;
    __nexa_pfn_glFrontFace   FrontFace   = nullptr;
    __nexa_pfn_glViewport    Viewport    = nullptr;
    __nexa_pfn_glMatrixMode  MatrixMode  = nullptr;
    __nexa_pfn_glLoadMatrixf LoadMatrixf = nullptr;
    __nexa_pfn_glBegin       Begin       = nullptr;
    __nexa_pfn_glEnd         End         = nullptr;
    __nexa_pfn_glVertex3f    Vertex3f    = nullptr;
    __nexa_pfn_glColor3ub    Color3ub    = nullptr;
    // The overlay's. Bound softly -- see __nexa_g3_load_gl -- so these may be
    // null where the thirteen above are not, and whatever uses them checks.
    __nexa_pfn_glGenTextures    GenTextures    = nullptr;
    __nexa_pfn_glDeleteTextures DeleteTextures = nullptr;
    __nexa_pfn_glBindTexture    BindTexture    = nullptr;
    __nexa_pfn_glTexImage2D     TexImage2D     = nullptr;
    __nexa_pfn_glTexSubImage2D  TexSubImage2D  = nullptr;
    __nexa_pfn_glTexParameteri  TexParameteri  = nullptr;
    __nexa_pfn_glBlendFunc      BlendFunc      = nullptr;
    __nexa_pfn_glTexCoord2f     TexCoord2f     = nullptr;
    // Soft too: without all five, batches go vertex by vertex as they used to.
    __nexa_pfn_glEnableClientState  EnableClientState  = nullptr;
    __nexa_pfn_glDisableClientState DisableClientState = nullptr;
    __nexa_pfn_glVertexPointer      VertexPointer      = nullptr;
    __nexa_pfn_glColorPointer       ColorPointer       = nullptr;
    __nexa_pfn_glDrawArrays         DrawArrays         = nullptr;
    // And these three for a cached mesh, which is placed by a matrix rather
    // than by moving every vertex of it on the CPU.
    __nexa_pfn_glPushMatrix         PushMatrix         = nullptr;
    __nexa_pfn_glPopMatrix          PopMatrix          = nullptr;
    __nexa_pfn_glMultMatrixf        MultMatrixf        = nullptr;
    // And the texture coordinates of a cached mesh, for gfx3d.use.
    __nexa_pfn_glTexCoordPointer    TexCoordPointer    = nullptr;
    __nexa_pfn_glAlphaFunc          AlphaFunc          = nullptr;
    int loaded = 0;
};
static __nexa_GL __nexa_gl;

// --- state ------------------------------------------------------------------

struct __nexa_G3State {
    int ready = 0;
    int closed = 0;
    int w = 0, h = 0;

    // Camera. Defaults put the eye back along +Z looking at the origin, so a
    // program that never calls gfx3d.camera still sees what it draws there.
    float eye[3]    = {0.0f, 0.0f, 5.0f};
    float target[3] = {0.0f, 0.0f, 0.0f};
    float fov = 60.0f, znear = 0.1f, zfar = 500.0f;

    // The camera, as matrices. The fixed-function pipeline takes these the
    // moment they are built; WebGL has no such pipeline and needs them again
    // at every draw, as a uniform, so they are kept rather than pushed.
    float proj[16] = {0};
    float view[16] = {0};

    // The model transform every vertex goes through. xf_id is the fast path:
    // a program that never asks for one pays nothing for it.
    float xf[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    int xf_id = 1;

    // What the program asked for, and what it got. They differ when Vulkan 1.4
    // or OpenGL 3.3 was asked for and this machine could not open it.
    std::string requested = "opengl";
    int vulkan = 0;          // 1 once a Vulkan 1.4 device is drawing the window
    int core33 = 0;          // 1 once a 3.3 core context and its shader are current
    unsigned ctx_gen = 0;   // bumped each time that context is created, so a
                             // cached mesh uploads again instead of reusing a
                             // name from the context that was just deleted

    // Frame cap from gfx3d.maxfps: 0 is none.
    double frame_ms = 0.0;
    double next_deadline = 0.0;
    // Whether a frame waits for the monitor's refresh (gfx3d.vsync). On from the
    // start: uncapped, a scene with nothing moving drew thousands of frames a
    // second and kept a CPU core and the GPU busy doing it.
    int vsync = 1;

    // --- input ---------------------------------------------------------
    // Two snapshots of every nameable key, taken once per gfx3d.poll. key()
    // asks the backend on the spot and keeps nothing; pressed() and
    // released() are the difference between these two rows.
    unsigned char k_now[64] = {0};
    unsigned char k_prev[64] = {0};
    int mx = 0, my = 0;            // cursor, in window pixels
    int wheel_y = 0, wheel_x = 0;  // whole notches since the last poll
    float wrem_y = 0.0f;           // a trackpad scrolls a fraction of a
    float wrem_x = 0.0f;           // notch; the remainder carries over
    std::string typed;             // text since the last poll, consumed on read
    int mb[3] = {0, 0, 0};         // left, right, middle

#if defined(_WIN32)
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC glrc = nullptr;
#elif defined(__APPLE__) && !defined(NEXA_WASM)
    void* libgl = nullptr;
#elif defined(__linux__) && !defined(NEXA_WASM)
    Display* dpy = nullptr;
    Window win = 0;
    void* ctx = nullptr;
    void* libgl = nullptr;
    Atom wm_delete = 0;
#endif
};
static __nexa_G3State __nexa_g3;

// The two backends that cannot be asked whether a key is down keep a table
// their handlers write. Indexed by browser keyCode and by macOS virtual
// keycode respectively, which is why they are different sizes.
#if defined(NEXA_WASM)
static unsigned char __nexa_g3_wkeys[512] = {0};
#elif defined(__APPLE__)
static unsigned char __nexa_g3_mkeys[256] = {0};
#endif

// --- matrix maths, written out ----------------------------------------------
//
// OpenGL matrices are column-major: the element at row r, column c is m[c*4+r].
// Both of these build the matrix the fixed-function pipeline expects, and are
// the reason libGLU is not needed.

static void __nexa_g3_perspective(float* m, float fovDeg, float aspect, float zn, float zf) {
    for (int i = 0; i < 16; i++) m[i] = 0.0f;
    if (aspect <= 0.0f) aspect = 1.0f;
    const float pi = 3.14159265358979323846f;
    float f = 1.0f / std::tan(fovDeg * 0.5f * pi / 180.0f);
    m[0]  = f / aspect;
    m[5]  = f;
    m[10] = (zf + zn) / (zn - zf);
    m[11] = -1.0f;
    m[14] = (2.0f * zf * zn) / (zn - zf);
}

static void __nexa_g3_look_at(float* m, const float* eye, const float* at) {
    float fx = at[0] - eye[0], fy = at[1] - eye[1], fz = at[2] - eye[2];
    float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fl < 1e-6f) { fx = 0.0f; fy = 0.0f; fz = -1.0f; fl = 1.0f; }
    fx /= fl; fy /= fl; fz /= fl;

    // Up is +Y. When the view is straight up or down that is parallel to the
    // forward vector and the cross product collapses, so lean the up vector
    // aside rather than handing back a matrix of zeroes.
    float ux = 0.0f, uy = 1.0f, uz = 0.0f;
    if (std::fabs(fx) < 1e-5f && std::fabs(fz) < 1e-5f) { ux = 0.0f; uy = 0.0f; uz = (fy > 0.0f) ? 1.0f : -1.0f; }

    float sx = fy * uz - fz * uy;
    float sy = fz * ux - fx * uz;
    float sz = fx * uy - fy * ux;
    float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (sl < 1e-6f) sl = 1.0f;
    sx /= sl; sy /= sl; sz /= sl;

    float vx = sy * fz - sz * fy;
    float vy = sz * fx - sx * fz;
    float vz = sx * fy - sy * fx;

    m[0] = sx;  m[4] = sy;  m[8]  = sz;  m[12] = -(sx * eye[0] + sy * eye[1] + sz * eye[2]);
    m[1] = vx;  m[5] = vy;  m[9]  = vz;  m[13] = -(vx * eye[0] + vy * eye[1] + vz * eye[2]);
    m[2] = -fx; m[6] = -fy; m[10] = -fz; m[14] =  (fx * eye[0] + fy * eye[1] + fz * eye[2]);
    m[3] = 0.0f; m[7] = 0.0f; m[11] = 0.0f; m[15] = 1.0f;
}

// Multiply two column-major 4x4s: out = a * b. Only WebGL needs it -- the
// fixed-function pipeline multiplies projection by modelview itself -- but it
// is arithmetic, not a backend, so it lives up here with the other two.
static void __nexa_g3_mul4(float* out, const float* a, const float* b) {
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            out[c * 4 + r] = a[0 * 4 + r] * b[c * 4 + 0]
                           + a[1 * 4 + r] * b[c * 4 + 1]
                           + a[2 * 4 + r] * b[c * 4 + 2]
                           + a[3 * 4 + r] * b[c * 4 + 3];
        }
    }
}

// --- the transform ----------------------------------------------------------
//
// One matrix that every vertex passes through on its way into the batch, so a
// shape can be put somewhere and turned without the program doing the
// arithmetic itself. Until this existed the only thing in the module that
// could move was the camera, which is why every demo orbited the eye to make
// anything appear to spin.
//
// It is one matrix and not a stack. gfx3d.reset puts it back to nothing, and
// gfx3d.clear does too, which makes the transform a per-frame thing: forget a
// reset and the rest of that frame is wrong, rather than every frame after it
// drifting further from where it started. A stack is what a scene graph wants
// and this module has no scene graph.
//
// The calls compose in the order they are written, each relative to the ones
// before it, which is what makes
//
//     gfx3d.translate(5, 0, 0);
//     gfx3d.rotate(0, 45, 0);
//     gfx3d.cube(0, 0, 0, 1, ...);
//
// read as "put it at x = 5, and turn it 45 degrees where it stands" rather
// than swinging it around the origin on a 5-unit arm.

static void __nexa_g3_ident(float* m) {
    for (int i = 0; i < 16; i++) m[i] = 0.0f;
    m[0] = 1.0f; m[5] = 1.0f; m[10] = 1.0f; m[15] = 1.0f;
}

// M = M * T, so the newest call is the one applied to a vertex first.
static void __nexa_g3_post(const float* t) {
    float out[16];
    __nexa_g3_mul4(out, __nexa_g3.xf, t);
    for (int i = 0; i < 16; i++) __nexa_g3.xf[i] = out[i];
    __nexa_g3.xf_id = 0;
}

// A point carries the translation column; a direction does not, which is the
// whole difference between moving a corner and turning the surface it is on.
static void __nexa_g3_xf_point(float* x, float* y, float* z) {
    if (__nexa_g3.xf_id) return;
    const float* m = __nexa_g3.xf;
    float px = *x, py = *y, pz = *z;
    *x = m[0] * px + m[4] * py + m[8]  * pz + m[12];
    *y = m[1] * px + m[5] * py + m[9]  * pz + m[13];
    *z = m[2] * px + m[6] * py + m[10] * pz + m[14];
}

static void __nexa_g3_xf_dir(float* x, float* y, float* z) {
    if (__nexa_g3.xf_id) return;
    const float* m = __nexa_g3.xf;
    float px = *x, py = *y, pz = *z;
    *x = m[0] * px + m[4] * py + m[8]  * pz;
    *y = m[1] * px + m[5] * py + m[9]  * pz;
    *z = m[2] * px + m[6] * py + m[10] * pz;
}

// --- the vertex batch -------------------------------------------------------
//
// Every shape in this module is triangles with a colour per vertex. They are
// written here once and handed to the platform to submit, because the two
// backends want them in completely different shapes: desktop OpenGL replays
// them one at a time through the fixed-function pipeline. OpenGL 3.3 and
// WebGL have no glBegin and no matrix stack, so they upload the same
// vertices to a buffer for a shader to read. Keeping the geometry on this
// side of that split means gfx3d.cube is six faces of two triangles exactly
// once, whichever backend is underneath.
//
// The buffer is fixed, so a frame costs no allocation, and a shape that
// outgrows it is submitted in pieces rather than truncated -- a sphere is
// thousands of vertices and used to lose everything past the first 1024
// silently. The flush happens on a primitive boundary, which is what
// __nexa_g3_prim_size is for: half a triangle drawn on its own is worse
// than the truncation it replaced.

#define NEXA_G3_MAXVERTS 16384

static float __nexa_g3_vb[NEXA_G3_MAXVERTS * 6];  // x, y, z, r, g, b
static int   __nexa_g3_vn = 0;
static int   __nexa_g3_two_sided = 0;
// 0 draws triangles, 1 draws lines. Lines are what gfx3d.line3 and
// gfx3d.grid want, and the only thing that changes is the mode both
// backends are asked to draw in.
static int   __nexa_g3_prim = 0;

// Declared here, defined by whichever backend is compiled in.
static void __nexa_g3_platform_camera(void);
static void __nexa_g3_batch_submit(void);
// Defined with the rest of the input below, but the event collectors up in
// the platform block need it: text is gated on focus like every other
// reading, and those collectors run before this file gets to input.
static int __nexa_g3_focused(void);
// gfx3d.open and gfx3d.clear both put the model transform back, and both
// run before the transform calls are defined further down.
static void __nexa_gfx3d_reset(void);

static int __nexa_g3_prim_size(void) { return __nexa_g3_prim ? 2 : 3; }

static void __nexa_g3_batch_begin(int twoSided) {
    __nexa_g3_vn = 0;
    __nexa_g3_two_sided = twoSided;
    __nexa_g3_prim = 0;
}

static void __nexa_g3_batch_begin_lines(void) {
    __nexa_g3_vn = 0;
    __nexa_g3_two_sided = 1;  // a line has no facing to cull
    __nexa_g3_prim = 1;
}

// Colours arrive 0..255 as they do everywhere in gfx; the batch keeps them
// 0..1, which is what both backends want in the end.
static void __nexa_g3_batch_vert(float x, float y, float z, float r, float g, float b) {
    // Every position in the module arrives here, which is why the model
    // transform is applied here and nowhere else: one place to be right.
    __nexa_g3_xf_point(&x, &y, &z);
    // Full, and on a whole primitive: send what there is and carry on.
    if (__nexa_g3_vn >= NEXA_G3_MAXVERTS - __nexa_g3_prim_size()
            && __nexa_g3_vn % __nexa_g3_prim_size() == 0) {
        __nexa_g3_batch_submit();
        __nexa_g3_vn = 0;
    }
    if (__nexa_g3_vn >= NEXA_G3_MAXVERTS) return;
    float* v = &__nexa_g3_vb[__nexa_g3_vn * 6];
    v[0] = x; v[1] = y; v[2] = z;
    v[3] = r * (1.0f / 255.0f);
    v[4] = g * (1.0f / 255.0f);
    v[5] = b * (1.0f / 255.0f);
    __nexa_g3_vn++;
}

static void __nexa_g3_batch_end(void) {
    if (__nexa_g3_vn > 0) __nexa_g3_batch_submit();
    __nexa_g3_vn = 0;
}

// Rebuild the camera for this frame. Called once from gfx3d.clear, which is
// the point at which both matrices are known and the window size has settled.
// What is done with them afterwards is the backend's business.
static void __nexa_g3_apply_camera(void) {
    if (!__nexa_g3.ready) return;
    float aspect = (__nexa_g3.h > 0) ? (float)__nexa_g3.w / (float)__nexa_g3.h : 1.0f;
    __nexa_g3_perspective(__nexa_g3.proj, __nexa_g3.fov, aspect, __nexa_g3.znear, __nexa_g3.zfar);
    __nexa_g3_look_at(__nexa_g3.view, __nexa_g3.eye, __nexa_g3.target);
    __nexa_g3_platform_camera();
}

// --- monotonic clock, for the frame cap -------------------------------------

static double __nexa_g3_now_ms(void) {
#if defined(_WIN32)
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
#endif
}
)NEXA_GFX3D" + gfx3dPlatformCpp(shader, aa, fog, tex) + gfx3dApiCpp(pad, aa, fog);
    if (tile) gfx3dApplyTile(s);
    if (merge) gfx3dApplyMerge(s, tile);
    if (mirror) gfx3dApplyMirror(s);
    if (shadow) gfx3dApplyShadow(s);
    if (lamp) gfx3dApplyLamp(s);
    if (glint) gfx3dApplyGlint(s);
    if (lamp || glint) gfx3dLegacyProgFog(s);
    if (bloom) gfx3dApplyBloom(s);
    gfx3dApplyLook(s, rays, grade);
    gfx3dApplyPost(s, bloom, rays, grade);
    if (relief) gfx3dApplyRelief(s);
    // Vulkan's additive pipelines, bracketed in nexa_vk14.hpp, are gfx3d.glint's: a program
    // that never calls it loses them, one that does loses only the brackets.
    for (;;) {
        const size_t from = s.find(glint ? "// [nexa:vkglint-" : "// [nexa:vkglint-begin]");
        if (from == std::string::npos) break;
        size_t to = glint ? from : s.find("// [nexa:vkglint-end]", from);
        if (to == std::string::npos) break;
        size_t end = s.find('\n', to);
        end = (end == std::string::npos) ? s.size() : end + 1;
        s.erase(from, end - from);
    }
    return s;
}


// The window, the context and the swap. Everything above this line is the
// same on every platform; everything below it is what differs, and it is kept
// to four operations -- make a window with a GL context on it, pump its
// events, swap its buffers, tear it down -- so that adding a third platform
// is filling in those four and nothing else.
#include "nexa_vk14_embed.inc"
#include "InflateRuntime.hpp"

inline void gfx3dApplyAa(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    // One flag, read while the window is choosing a pixel format.
    put("#if defined(_WIN32)\nstatic HMODULE __nexa_g3_glmod = nullptr;\n#endif\n",
        "static int __nexa_g3_aa = 0;\n"
        "\n"
        "#if defined(_WIN32)\nstatic HMODULE __nexa_g3_glmod = nullptr;\n#endif\n");

    // Windows cannot change a pixel format once it is set, and the extension
    // that lists multisample formats is only reachable from a current context,
    // so a hidden window carries that first context. No such format, and the
    // real window opens on the ordinary one.
    put("static int __nexa_g3_platform_open(const std::string& title, int w, int h) {\n"
        "    __nexa_g3.core33 = 0;\n"
        "    __nexa_g3.vulkan = 0;\n",
        R"NEXA_AA(static int __nexa_g3_aa_pf(HDC hdc, PIXELFORMATDESCRIPTOR* pfd) {
    int plain = ChoosePixelFormat(hdc, pfd);
    if (!__nexa_g3_aa || !plain) return plain;
    // The first format ChoosePixelFormat likes is often the software OpenGL,
    // and wglGetProcAddress answers nothing from that context. A hardware
    // format is what makes the multisample list visible.
    int hw = plain;
    PIXELFORMATDESCRIPTOR desc;
    int count = DescribePixelFormat(hdc, 1, sizeof(desc), &desc);
    for (int i = 1; i <= count; i++) {
        if (!DescribePixelFormat(hdc, i, sizeof(desc), &desc)) continue;
        if ((desc.dwFlags & PFD_DRAW_TO_WINDOW) &&
            (desc.dwFlags & PFD_SUPPORT_OPENGL) &&
            (desc.dwFlags & PFD_DOUBLEBUFFER) &&
            desc.iPixelType == PFD_TYPE_RGBA &&
            desc.cColorBits >= 24 && desc.cDepthBits >= 16 &&
            !(desc.dwFlags & PFD_GENERIC_FORMAT)) {
            hw = i;
            break;
        }
    }
    WNDCLASSA wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "NexaGfx3dAA";
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowExA(0, "NexaGfx3dAA", "", WS_POPUP, 0, 0, 16, 16,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) return plain;
    HDC dc = GetDC(hwnd);
    if (!dc || !SetPixelFormat(dc, hw, pfd)) {
        if (dc) ReleaseDC(hwnd, dc);
        DestroyWindow(hwnd);
        return plain;
    }
    typedef HGLRC (WINAPI *NxaCreate)(HDC);
    typedef BOOL (WINAPI *NxaMake)(HDC, HGLRC);
    typedef BOOL (WINAPI *NxaDel)(HGLRC);
    typedef PROC (WINAPI *NxaGpa)(LPCSTR);
    typedef BOOL (WINAPI *NxaChoose)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);
    NxaCreate create = (NxaCreate)__nexa_g3_sym("wglCreateContext");
    NxaMake make = (NxaMake)__nexa_g3_sym("wglMakeCurrent");
    NxaDel del = (NxaDel)__nexa_g3_sym("wglDeleteContext");
    NxaGpa gpa = (NxaGpa)__nexa_g3_sym("wglGetProcAddress");
    int got = 0;
    if (create && make && del && gpa) {
        HGLRC rc = create(dc);
        if (rc && make(dc, rc)) {
            NxaChoose choose = (NxaChoose)gpa("wglChoosePixelFormatARB");
            if (choose) {
                // Eight samples, then four, then two. Colour is 24 bits: a
                // minimum of 32 matches no ordinary format, so the window
                // used to open with no samples at all.
                int want[3] = { 8, 4, 2 };
                for (int s = 0; s < 3 && !got; s++) {
                    int list[] = {
                        0x2001, 1, 0x2010, 1, 0x2011, 1, 0x2013, 0x202B,
                        0x2014, 24, 0x2022, 24, 0x2041, 1, 0x2042, want[s], 0
                    };
                    UINT n = 0;
                    int pf = 0;
                    if ((!choose(dc, list, nullptr, 1, &pf, &n) || n == 0 || pf <= 0) && hdc != dc)
                        choose(hdc, list, nullptr, 1, &pf, &n);
                    if (n > 0 && pf > 0) got = pf;
                }
            }
            make(nullptr, nullptr);
            del(rc);
        } else if (rc) {
            del(rc);
        }
    }
    ReleaseDC(hwnd, dc);
    DestroyWindow(hwnd);
    return got ? got : plain;
}

static int __nexa_g3_platform_open(const std::string& title, int w, int h) {
    __nexa_g3.core33 = 0;
    __nexa_g3.vulkan = 0;
)NEXA_AA");

    put("    int pf = ChoosePixelFormat(__nexa_g3.hdc, &pfd);\n",
        "    int pf = __nexa_g3_aa ? __nexa_g3_aa_pf(__nexa_g3.hdc, &pfd)\n"
        "                           : ChoosePixelFormat(__nexa_g3.hdc, &pfd);\n");

    put("    attrs.antialias = 1;\n",
        "    attrs.antialias = __nexa_g3_aa ? 1 : 0;\n");

    put("            NSOpenGLPFADepthSize, 24,\n"
        "            0\n"
        "        };\n"
        "        NSOpenGLPixelFormat* pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "        if (!pf && wantCore) {\n"
        "            wantCore = 0;\n"
        "            attrs[1] = NSOpenGLProfileVersionLegacy;\n"
        "            pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "        }\n"
        "        if (!pf) return 0;\n",
        "            NSOpenGLPFADepthSize, 24,\n"
        "            NSOpenGLPFASampleBuffers, 1,\n"
        "            NSOpenGLPFASamples, 8,\n"
        "            0\n"
        "        };\n"
        "        if (!__nexa_g3_aa) attrs[9] = 0;\n"
        "        NSOpenGLPixelFormat* pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "        if (!pf && __nexa_g3_aa) {\n"
        "            attrs[12] = 4;\n"
        "            pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "        }\n"
        "        if (!pf && __nexa_g3_aa) {\n"
        "            attrs[9] = 0;\n"
        "            pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "        }\n"
        "        if (!pf && wantCore) {\n"
        "            wantCore = 0;\n"
        "            attrs[1] = NSOpenGLProfileVersionLegacy;\n"
        "            if (__nexa_g3_aa) {\n"
        "                attrs[9] = NSOpenGLPFASampleBuffers;\n"
        "                attrs[10] = 1;\n"
        "                attrs[11] = NSOpenGLPFASamples;\n"
        "                attrs[12] = 8;\n"
        "                attrs[13] = 0;\n"
        "            }\n"
        "            pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "            if (!pf && __nexa_g3_aa) {\n"
        "                attrs[12] = 4;\n"
        "                pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "            }\n"
        "            if (!pf && __nexa_g3_aa) {\n"
        "                attrs[9] = 0;\n"
        "                pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];\n"
        "            }\n"
        "        }\n"
        "        if (!pf) return 0;\n");

    put("    int attribs[] = { 4, 5, 12, 24, 0 };\n"
        "    XVisualInfo* vi = glXChooseVisual(__nexa_g3.dpy, DefaultScreen(__nexa_g3.dpy), attribs);\n"
        "    if (!vi) return 0;\n",
        "    int plain[] = { 4, 5, 12, 24, 0 };\n"
        "    // GLX_SAMPLE_BUFFERS is 100000 and GLX_SAMPLES is 100001.\n"
        "    int samples8[] = { 4, 5, 12, 24, 100000, 1, 100001, 8, 0 };\n"
        "    int samples4[] = { 4, 5, 12, 24, 100000, 1, 100001, 4, 0 };\n"
        "    XVisualInfo* vi = glXChooseVisual(__nexa_g3.dpy, DefaultScreen(__nexa_g3.dpy),\n"
        "        __nexa_g3_aa ? samples8 : plain);\n"
        "    if (!vi && __nexa_g3_aa)\n"
        "        vi = glXChooseVisual(__nexa_g3.dpy, DefaultScreen(__nexa_g3.dpy), samples4);\n"
        "    if (!vi && __nexa_g3_aa)\n"
        "        vi = glXChooseVisual(__nexa_g3.dpy, DefaultScreen(__nexa_g3.dpy), plain);\n"
        "    if (!vi) return 0;\n");

    put("    if (!__nexa_g3.vulkan) {\n"
        "    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);\n"
        "    __nexa_gl.Enable(NEXA_GL_CULL_FACE);\n",
        "    if (!__nexa_g3.vulkan) {\n"
        "    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);\n"
        "    if (__nexa_g3_aa) __nexa_gl.Enable(0x809Du);\n"
        "    __nexa_gl.Enable(NEXA_GL_CULL_FACE);\n");

    put("static int __nexa_gfx3d_vsync_get(void) {\n"
        "    return __nexa_g3.vsync;\n"
        "}\n",
        "static int __nexa_gfx3d_vsync_get(void) {\n"
        "    return __nexa_g3.vsync;\n"
        "}\n"
        "\n"
        "static int __nexa_gfx3d_antialias(int on) {\n"
        "    __nexa_g3_aa = on ? 1 : 0;\n"
        "    if (__nexa_g3.ready && !__nexa_g3.vulkan) {\n"
        "        if (__nexa_g3_aa) __nexa_gl.Enable(0x809Du);\n"
        "        else __nexa_gl.Disable(0x809Du);\n"
        "    }\n"
        "    return __nexa_g3_aa;\n"
        "}\n");
}

inline void gfx3dApplyFog(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    put("#if defined(_WIN32)\nstatic HMODULE __nexa_g3_glmod = nullptr;\n#endif\n",
        "static int __nexa_g3_fog_on = 0;\n"
        "static float __nexa_g3_fog_r = 1.0f, __nexa_g3_fog_g = 1.0f, __nexa_g3_fog_b = 1.0f;\n"
        "static float __nexa_g3_fog_start = 0.0f, __nexa_g3_fog_end = 1.0f;\n"
        "\n"
        "#if defined(_WIN32)\nstatic HMODULE __nexa_g3_glmod = nullptr;\n#endif\n");

    // Browser shader: eye-space depth, the same distance the fixed-function
    // pipeline fogs with. uFogOn stays 0 until gfx3d.fog is called.
    put(R"FOG(    "uniform mat4 uMVP;\n"
    "varying vec3 vCol;\n"
    "varying vec2 vUV;\n"
    "void main() {\n"
    "  vCol = aCol;\n"
    "  vUV = aUV;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n")FOG",
        R"FOG(    "uniform mat4 uMVP;\n"
    "uniform mat4 uMV;\n"
    "varying vec3 vCol;\n"
    "varying vec2 vUV;\n"
    "varying float vEye;\n"
    "void main() {\n"
    "  vCol = aCol;\n"
    "  vUV = aUV;\n"
    "  vEye = (uMV * vec4(aPos, 1.0)).z;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n")FOG");

    put(R"FOG(    "varying vec3 vCol;\n"
    "varying vec2 vUV;\n"
    "void main() {\n")FOG",
        R"FOG(    "varying vec3 vCol;\n"
    "varying vec2 vUV;\n"
    "varying float vEye;\n"
    "uniform float uFogR;\n"
    "uniform float uFogG;\n"
    "uniform float uFogB;\n"
    "uniform float uFogS;\n"
    "uniform float uFogE;\n"
    "uniform float uFogOn;\n"
    "void main() {\n")FOG");

    put(R"FOG(    "  gl_FragColor = vec4(c, 1.0);\n")FOG",
        R"FOG(    "  if (uFogOn > 0.5) {\n"
    "    float span = uFogE - uFogS;\n"
    "    float f = span > 0.0001 ? clamp((uFogE - abs(vEye)) / span, 0.0, 1.0) : 1.0;\n"
    "    c = mix(vec3(uFogR, uFogG, uFogB), c, f);\n"
    "  }\n"
    "  gl_FragColor = vec4(c, 1.0);\n")FOG");

    put("static __nexa_GLint  __nexa_g3_u_mvp = -1;\n",
        "static __nexa_GLint  __nexa_g3_u_mvp = -1;\n"
        "static __nexa_GLint  __nexa_g3_u_mv = -1;\n"
        "static __nexa_GLint  __nexa_g3_u_fogR = -1, __nexa_g3_u_fogG = -1, __nexa_g3_u_fogB = -1;\n"
        "static __nexa_GLint  __nexa_g3_u_fogS = -1, __nexa_g3_u_fogE = -1, __nexa_g3_u_fogOn = -1;\n");

    put("    __nexa_g3_u_mvp = glGetUniformLocation(__nexa_g3_prog, \"uMVP\");\n",
        "    __nexa_g3_u_mvp = glGetUniformLocation(__nexa_g3_prog, \"uMVP\");\n"
        "    __nexa_g3_u_mv = glGetUniformLocation(__nexa_g3_prog, \"uMV\");\n"
        "    __nexa_g3_u_fogR = glGetUniformLocation(__nexa_g3_prog, \"uFogR\");\n"
        "    __nexa_g3_u_fogG = glGetUniformLocation(__nexa_g3_prog, \"uFogG\");\n"
        "    __nexa_g3_u_fogB = glGetUniformLocation(__nexa_g3_prog, \"uFogB\");\n"
        "    __nexa_g3_u_fogS = glGetUniformLocation(__nexa_g3_prog, \"uFogS\");\n"
        "    __nexa_g3_u_fogE = glGetUniformLocation(__nexa_g3_prog, \"uFogE\");\n"
        "    __nexa_g3_u_fogOn = glGetUniformLocation(__nexa_g3_prog, \"uFogOn\");\n");

    put("static void __nexa_g3_batch_submit(void) {\n"
        "    if (!__nexa_g3_prog || !__nexa_g3_vbo) return;\n",
        R"FOG(static void __nexa_g3_fog_shade(const float* M) {
    if (__nexa_g3_u_mv < 0) return;
    float mv[16];
    if (M) __nexa_g3_mul4(mv, __nexa_g3.view, M);
    else { for (int i = 0; i < 16; i++) mv[i] = __nexa_g3.view[i]; }
    glUniformMatrix4fv(__nexa_g3_u_mv, 1, 0, mv);
    if (__nexa_g3_u_fogR >= 0) glUniform1f(__nexa_g3_u_fogR, __nexa_g3_fog_r);
    if (__nexa_g3_u_fogG >= 0) glUniform1f(__nexa_g3_u_fogG, __nexa_g3_fog_g);
    if (__nexa_g3_u_fogB >= 0) glUniform1f(__nexa_g3_u_fogB, __nexa_g3_fog_b);
    if (__nexa_g3_u_fogS >= 0) glUniform1f(__nexa_g3_u_fogS, __nexa_g3_fog_start);
    if (__nexa_g3_u_fogE >= 0) glUniform1f(__nexa_g3_u_fogE, __nexa_g3_fog_end);
    if (__nexa_g3_u_fogOn >= 0) glUniform1f(__nexa_g3_u_fogOn, __nexa_g3_fog_on ? 1.0f : 0.0f);
}

static void __nexa_g3_batch_submit(void) {
    if (!__nexa_g3_prog || !__nexa_g3_vbo) return;
)FOG");

    put("    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);\n"
        "    // The batch is never textured: only a cached mesh has coordinates.\n",
        "    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g3_fog_shade(nullptr);\n"
        "    // The batch is never textured: only a cached mesh has coordinates.\n");

    put("    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);\n"
        "    glUniform1f(__nexa_g3_u_texon, tex ? 1.0f : 0.0f);\n",
        "    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g3_fog_shade(M);\n"
        "    glUniform1f(__nexa_g3_u_texon, tex ? 1.0f : 0.0f);\n");

    // Desktop core shader, same distance, written in the 330 dialect.
    put(R"FOG(    "uniform mat4 uMVP;\n"
    "out vec3 vCol;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "  vCol = aCol;\n"
    "  vUV = aUV;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n")FOG",
        R"FOG(    "uniform mat4 uMVP;\n"
    "uniform mat4 uMV;\n"
    "out vec3 vCol;\n"
    "out vec2 vUV;\n"
    "out float vEye;\n"
    "void main() {\n"
    "  vCol = aCol;\n"
    "  vUV = aUV;\n"
    "  vEye = (uMV * vec4(aPos, 1.0)).z;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n")FOG");

    put(R"FOG(    "in vec2 vUV;\n"
    "out vec4 fragColor;\n")FOG",
        R"FOG(    "in vec2 vUV;\n"
    "in float vEye;\n"
    "uniform float uFogR;\n"
    "uniform float uFogG;\n"
    "uniform float uFogB;\n"
    "uniform float uFogS;\n"
    "uniform float uFogE;\n"
    "uniform float uFogOn;\n"
    "out vec4 fragColor;\n")FOG");

    put(R"FOG(    "  fragColor = vec4(c, 1.0);\n")FOG",
        R"FOG(    "  if (uFogOn > 0.5) {\n"
    "    float span = uFogE - uFogS;\n"
    "    float f = span > 0.0001 ? clamp((uFogE - abs(vEye)) / span, 0.0, 1.0) : 1.0;\n"
    "    c = mix(vec3(uFogR, uFogG, uFogB), c, f);\n"
    "  }\n"
    "  fragColor = vec4(c, 1.0);\n")FOG");

    put("static __nexa_GLint __nexa_g33_u_mvp = -1;\n",
        "static __nexa_GLint __nexa_g33_u_mvp = -1;\n"
        "static __nexa_GLuint __nexa_g33_fog_prog = 0;\n"
        "static __nexa_GLint __nexa_g33_u_mv = -1;\n"
        "static __nexa_GLint __nexa_g33_u_fogR = -1, __nexa_g33_u_fogG = -1, __nexa_g33_u_fogB = -1;\n"
        "static __nexa_GLint __nexa_g33_u_fogS = -1, __nexa_g33_u_fogE = -1, __nexa_g33_u_fogOn = -1;\n");

    put("    __nexa_g33_u_mvp = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMVP\");\n",
        "    __nexa_g33_u_mvp = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMVP\");\n"
        "    __nexa_g33_fog_prog = __nexa_g33_prog;\n"
        "    __nexa_g33_u_mv = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMV\");\n"
        "    __nexa_g33_u_fogR = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uFogR\");\n"
        "    __nexa_g33_u_fogG = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uFogG\");\n"
        "    __nexa_g33_u_fogB = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uFogB\");\n"
        "    __nexa_g33_u_fogS = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uFogS\");\n"
        "    __nexa_g33_u_fogE = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uFogE\");\n"
        "    __nexa_g33_u_fogOn = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uFogOn\");\n");

    put("static void __nexa_g3_core_batch(void) {\n",
        R"FOG(static void __nexa_g3_fog_shade(const float* M) {
    if (!__nexa_g33_fog_prog || __nexa_g33_prog != __nexa_g33_fog_prog) return;
    if (__nexa_g33_u_mv < 0) return;
    float mv[16];
    if (M) __nexa_g3_mul4(mv, __nexa_g3.view, M);
    else { for (int i = 0; i < 16; i++) mv[i] = __nexa_g3.view[i]; }
    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mv, 1, 0, mv);
    if (__nexa_g33_u_fogR >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_fogR, __nexa_g3_fog_r);
    if (__nexa_g33_u_fogG >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_fogG, __nexa_g3_fog_g);
    if (__nexa_g33_u_fogB >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_fogB, __nexa_g3_fog_b);
    if (__nexa_g33_u_fogS >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_fogS, __nexa_g3_fog_start);
    if (__nexa_g33_u_fogE >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_fogE, __nexa_g3_fog_end);
    if (__nexa_g33_u_fogOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_fogOn, __nexa_g3_fog_on ? 1.0f : 0.0f);
}

static void __nexa_g3_core_batch(void) {
)FOG");

    put("    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g33.Uniform1f(__nexa_g33_u_texon, 0.0f);\n",
        "    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g3_fog_shade(nullptr);\n"
        "    __nexa_g33.Uniform1f(__nexa_g33_u_texon, 0.0f);\n");

    put("    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g33.Uniform1f(__nexa_g33_u_texon, tex ? 1.0f : 0.0f);\n",
        "    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g3_fog_shade(M);\n"
        "    __nexa_g33.Uniform1f(__nexa_g33_u_texon, tex ? 1.0f : 0.0f);\n");

    // Fixed function: the pipeline's own fog, per fragment when the driver
    // will do it. A core context has no glFog, which is why the shader above
    // carries the same sum.
    put("static void __nexa_g3_platform_camera(void) {\n"
        "    if (__nexa_g3.vulkan) return;\n",
        R"FOG(static void __nexa_g3_fog_bind(void) {
    if (!__nexa_gl.Enable || !__nexa_gl.Disable) return;
    if (!__nexa_g3_fog_on) { __nexa_gl.Disable(0x0B60u); return; }
    typedef void (NEXA_GLAPI *NxaFogf)(unsigned int, float);
    typedef void (NEXA_GLAPI *NxaFogi)(unsigned int, int);
    typedef void (NEXA_GLAPI *NxaFogfv)(unsigned int, const float*);
    typedef void (NEXA_GLAPI *NxaHint)(unsigned int, unsigned int);
    static int ready = 0;
    static NxaFogf fogf; static NxaFogi fogi; static NxaFogfv fogfv; static NxaHint hint;
    if (!ready) {
        fogf = (NxaFogf)__nexa_g3_sym("glFogf");
        fogi = (NxaFogi)__nexa_g3_sym("glFogi");
        fogfv = (NxaFogfv)__nexa_g3_sym("glFogfv");
        hint = (NxaHint)__nexa_g3_sym("glHint");
        ready = 1;
    }
    __nexa_gl.Enable(0x0B60u);
    if (fogi) fogi(0x0B65u, 0x2601);
    if (fogf) { fogf(0x0B63u, __nexa_g3_fog_start); fogf(0x0B64u, __nexa_g3_fog_end); }
    if (fogfv) {
        float c[4] = { __nexa_g3_fog_r, __nexa_g3_fog_g, __nexa_g3_fog_b, 1.0f };
        fogfv(0x0B66u, c);
    }
    if (hint) hint(0x0C54u, 0x1102u);
}

static void __nexa_g3_platform_camera(void) {
    if (__nexa_g3.vulkan) return;
)FOG");

    put("    if (__nexa_g3.core33) return __nexa_g3_core_mesh(m, L, M);\n",
        "    if (__nexa_g3.core33) return __nexa_g3_core_mesh(m, L, M);\n"
        "    __nexa_g3_fog_bind();\n");

    put("    if (__nexa_g3.core33) { __nexa_g3_core_batch(); return; }\n",
        "    if (__nexa_g3.core33) { __nexa_g3_core_batch(); return; }\n"
        "    __nexa_g3_fog_bind();\n");

    put("static int __nexa_gfx3d_vsync_get(void) {\n"
        "    return __nexa_g3.vsync;\n"
        "}\n",
        "static int __nexa_gfx3d_vsync_get(void) {\n"
        "    return __nexa_g3.vsync;\n"
        "}\n"
        "\n"
        "static int __nexa_gfx3d_fog(int r, int g, int b, double start, double end) {\n"
        "    if (r < 0) r = 0; if (r > 255) r = 255;\n"
        "    if (g < 0) g = 0; if (g > 255) g = 255;\n"
        "    if (b < 0) b = 0; if (b > 255) b = 255;\n"
        "    float s = (float)start, e = (float)end;\n"
        "    if (e < s) { float t = s; s = e; e = t; }\n"
        "    if (e <= s) e = s + 0.001f;\n"
        "    __nexa_g3_fog_r = (float)r / 255.0f;\n"
        "    __nexa_g3_fog_g = (float)g / 255.0f;\n"
        "    __nexa_g3_fog_b = (float)b / 255.0f;\n"
        "    __nexa_g3_fog_start = s;\n"
        "    __nexa_g3_fog_end = e;\n"
        "    __nexa_g3_fog_on = 1;\n"
        "    return 1;\n"
        "}\n"
        "\n"
        "static int __nexa_gfx3d_fog_off(void) {\n"
        "    __nexa_g3_fog_on = 0;\n"
        "    return 0;\n"
        "}\n");
    gfx3dApplyFogVk(s);
}

#include "gfx3d_fog_vk.inc"
#include "gfx3d_shadow.inc"
#include "gfx3d_lamp.inc"
#include "gfx3d_glint.inc"
#include "gfx3d_post_vk.inc"
#include "gfx3d_post.inc"
#include "gfx3d_bloom.inc"
#include "gfx3d_look.inc"
#include "gfx3d_tile.inc"
#include "gfx3d_relief.inc"
#include "gfx3d_merge.inc"
#include "gfx3d_weather_relief.inc"
#include "gfx3d_weather.inc"
#include "gfx3d_terrain.inc"
#include "gfx3d_mouselook.inc"
#include "gfx3d_save.inc"
#include "gfx3d_gltf.inc"

inline void gfx3dApplyMirror(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };
    auto all = [&](const std::string& from, const std::string& to) {
        size_t at = 0;
        while ((at = s.find(from, at)) != std::string::npos) {
            s.replace(at, from.size(), to);
            at += to.size();
        }
    };

    // The built-in shaders, both dialects. A mesh vertex is in object space
    // and a batch vertex is already in the world, so uModel is the identity
    // for a batch. The glass samples vProj; everything else ignores it.
    all("    \"uniform mat4 uMVP;\\n\"\n",
        "    \"uniform mat4 uMVP;\\n\"\n"
        "    \"uniform mat4 uModel;\\n\"\n"
        "    \"uniform mat4 uMirrorVP;\\n\"\n");
    all("    \"varying vec3 vCol;\\n\"\n",
        "    \"varying vec3 vCol;\\n\"\n"
        "    \"varying vec3 vWorld;\\n\"\n"
        "    \"varying vec4 vProj;\\n\"\n");
    all("    \"out vec3 vCol;\\n\"\n",
        "    \"out vec3 vCol;\\n\"\n"
        "    \"out vec3 vWorld;\\n\"\n"
        "    \"out vec4 vProj;\\n\"\n");
    all("    \"in vec3 vCol;\\n\"\n",
        "    \"in vec3 vCol;\\n\"\n"
        "    \"in vec3 vWorld;\\n\"\n"
        "    \"in vec4 vProj;\\n\"\n");
    all("    \"  gl_Position = uMVP * vec4(aPos, 1.0);\\n\"\n",
        "    \"  vec4 __mw = uModel * vec4(aPos, 1.0);\\n\"\n"
        "    \"  vWorld = __mw.xyz;\\n\"\n"
        "    \"  vProj = uMirrorVP * __mw;\\n\"\n"
        "    \"  gl_Position = uMVP * vec4(aPos, 1.0);\\n\"\n");
    all("    \"uniform float uTexOn;\\n\"\n",
        "    \"uniform float uTexOn;\\n\"\n"
        "    \"uniform vec4 uClip;\\n\"\n"
        "    \"uniform float uClipOn;\\n\"\n"
        "    \"uniform float uMirrorOn;\\n\"\n"
        "    \"uniform sampler2D uMirrorTex;\\n\"\n");
    all("    \"  vec3 c = vCol;\\n\"\n",
        "    \"  vec3 c = vCol;\\n\"\n"
        "    \"  if (uClipOn > 0.5 && dot(vWorld, uClip.xyz) + uClip.w < 0.0) discard;\\n\"\n");
    all("    \"  gl_FragColor = vec4(c, 1.0);\\n\"\n",
        "    \"  if (uMirrorOn > 0.5 && vProj.w > 0.0) {\\n\"\n"
        "    \"    c = texture2D(uMirrorTex, clamp(vProj.xy / vProj.w, 0.0, 1.0)).rgb;\\n\"\n"
        "    \"  }\\n\"\n"
        "    \"  gl_FragColor = vec4(c, 1.0);\\n\"\n");
    all("    \"  fragColor = vec4(c, 1.0);\\n\"\n",
        "    \"  if (uMirrorOn > 0.5 && vProj.w > 0.0) {\\n\"\n"
        "    \"    c = texture(uMirrorTex, clamp(vProj.xy / vProj.w, 0.0, 1.0)).rgb;\\n\"\n"
        "    \"  }\\n\"\n"
        "    \"  fragColor = vec4(c, 1.0);\\n\"\n");

    put("void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n",
        "void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n"
        "void glUniform4f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);\n"
        "void glCopyTexSubImage2D(__nexa_GLenum, __nexa_GLint, __nexa_GLint, __nexa_GLint, __nexa_GLint, __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei);\n");

    put("static void __nexa_g3_apply_camera(void) {\n",
        "static int __nexa_g3_mirror_on = 0;\n"
        "static int __nexa_g3_mirror_have = 0;\n"
        "static int __nexa_g3_mirror_clipped = 0;\n"
        "static float __nexa_g3_mirror_p[3] = {0, 0, 0};\n"
        "static float __nexa_g3_mirror_n[3] = {0, 0, 1};\n"
        "static float __nexa_g3_mirror_d = 0;\n"
        "static float __nexa_g3_mirror_w = 1, __nexa_g3_mirror_h = 1;\n"
        "static float __nexa_g3_mirror_R[16];\n"
        "static float __nexa_g3_mirror_vp[16];\n"
        "static const float* __nexa_g3_mirror_model = nullptr;\n"
        "static unsigned __nexa_g3_mirror_tex = 0;\n"
        "static int __nexa_g3_mirror_tw = 0, __nexa_g3_mirror_th = 0;\n"
        "static void __nexa_g3_mirror_camera(void);\n"
        "\n"
        "static void __nexa_g3_apply_camera(void) {\n");
    put("    __nexa_g3_look_at(__nexa_g3.view, __nexa_g3.eye, __nexa_g3.target);\n"
        "    __nexa_g3_platform_camera();\n",
        "    __nexa_g3_look_at(__nexa_g3.view, __nexa_g3.eye, __nexa_g3.target);\n"
        "    if (__nexa_g3_mirror_on && !__nexa_g3.vulkan) {\n"
        "        float __mr[16];\n"
        "        __nexa_g3_mul4(__mr, __nexa_g3.view, __nexa_g3_mirror_R);\n"
        "        for (int __i = 0; __i < 16; __i++) __nexa_g3.view[__i] = __mr[__i];\n"
        "    }\n"
        "    __nexa_g3_platform_camera();\n"
        "    __nexa_g3_mirror_camera();\n");

    put("static __nexa_GLint  __nexa_g3_u_mvp = -1;\n",
        "static __nexa_GLint  __nexa_g3_u_mvp = -1;\n"
        "static __nexa_GLint  __nexa_g3_u_model = -1, __nexa_g3_u_mirrorVP = -1;\n"
        "static __nexa_GLint  __nexa_g3_u_clip = -1, __nexa_g3_u_clipOn = -1, __nexa_g3_u_mirrorOn = -1;\n"
        "static __nexa_GLint  __nexa_g3_u_mirrorTex = -1;\n");
    put("    __nexa_g3_u_mvp = glGetUniformLocation(__nexa_g3_prog, \"uMVP\");\n",
        "    __nexa_g3_u_mvp = glGetUniformLocation(__nexa_g3_prog, \"uMVP\");\n"
        "    __nexa_g3_u_model = glGetUniformLocation(__nexa_g3_prog, \"uModel\");\n"
        "    __nexa_g3_u_mirrorVP = glGetUniformLocation(__nexa_g3_prog, \"uMirrorVP\");\n"
        "    __nexa_g3_u_clip = glGetUniformLocation(__nexa_g3_prog, \"uClip\");\n"
        "    __nexa_g3_u_clipOn = glGetUniformLocation(__nexa_g3_prog, \"uClipOn\");\n"
        "    __nexa_g3_u_mirrorOn = glGetUniformLocation(__nexa_g3_prog, \"uMirrorOn\");\n"
        "    __nexa_g3_u_mirrorTex = glGetUniformLocation(__nexa_g3_prog, \"uMirrorTex\");\n");
    put("    glUniform1i(__nexa_g3_u_tex, 0);\n",
        "    glUniform1i(__nexa_g3_u_tex, 0);\n"
        "    if (__nexa_g3_u_mirrorTex >= 0) glUniform1i(__nexa_g3_u_mirrorTex, 0);\n"
        "    if (__nexa_g3_u_mirrorOn >= 0) glUniform1f(__nexa_g3_u_mirrorOn, 0.0f);\n"
        "    if (__nexa_g3_u_clipOn >= 0) glUniform1f(__nexa_g3_u_clipOn, 0.0f);\n"
        "    if (__nexa_g3_u_model >= 0) {\n"
        "        float __id[16];\n"
        "        for (int __i = 0; __i < 16; __i++) __id[__i] = 0.0f;\n"
        "        __id[0] = __id[5] = __id[10] = __id[15] = 1.0f;\n"
        "        glUniformMatrix4fv(__nexa_g3_u_model, 1, 0, __id);\n"
        "    }\n");

    put("    void (NEXA_GLAPI *Uniform1f)(__nexa_GLint, __nexa_GLfloat);\n",
        "    void (NEXA_GLAPI *Uniform1f)(__nexa_GLint, __nexa_GLfloat);\n"
        "    void (NEXA_GLAPI *Uniform4f)(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);\n");
    put("    NEXA_G33(Uniform1f, \"glUniform1f\")\n",
        "    NEXA_G33(Uniform1f, \"glUniform1f\")\n"
        "    NEXA_G33(Uniform4f, \"glUniform4f\")\n");
    put("static __nexa_GLint __nexa_g33_u_mvp = -1;\n",
        "static __nexa_GLint __nexa_g33_u_mvp = -1;\n"
        "static __nexa_GLuint __nexa_g33_mirror_prog = 0;\n"
        "static __nexa_GLint __nexa_g33_u_model = -1, __nexa_g33_u_mirrorVP = -1;\n"
        "static __nexa_GLint __nexa_g33_u_clip = -1, __nexa_g33_u_clipOn = -1, __nexa_g33_u_mirrorOn = -1;\n"
        "static __nexa_GLint __nexa_g33_u_mirrorTex = -1;\n");
    put("    __nexa_g33_u_mvp = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMVP\");\n",
        "    __nexa_g33_u_mvp = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMVP\");\n"
        "    __nexa_g33_mirror_prog = __nexa_g33_prog;\n"
        "    __nexa_g33_u_model = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uModel\");\n"
        "    __nexa_g33_u_mirrorVP = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMirrorVP\");\n"
        "    __nexa_g33_u_clip = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uClip\");\n"
        "    __nexa_g33_u_clipOn = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uClipOn\");\n"
        "    __nexa_g33_u_mirrorOn = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMirrorOn\");\n"
        "    __nexa_g33_u_mirrorTex = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uMirrorTex\");\n");
    put("    if (utex >= 0) __nexa_g33.Uniform1i(utex, 0);\n",
        "    if (utex >= 0) __nexa_g33.Uniform1i(utex, 0);\n"
        "    if (__nexa_g33_u_mirrorTex >= 0) __nexa_g33.Uniform1i(__nexa_g33_u_mirrorTex, 0);\n"
        "    if (__nexa_g33_u_mirrorOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_mirrorOn, 0.0f);\n"
        "    if (__nexa_g33_u_clipOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_clipOn, 0.0f);\n"
        "    if (__nexa_g33_u_model >= 0) {\n"
        "        float __id[16];\n"
        "        for (int __i = 0; __i < 16; __i++) __id[__i] = 0.0f;\n"
        "        __id[0] = __id[5] = __id[10] = __id[15] = 1.0f;\n"
        "        __nexa_g33.UniformMatrix4fv(__nexa_g33_u_model, 1, 0, __id);\n"
        "    }\n");

    put("static void __nexa_g3_batch_submit(void) {\n"
        "    if (!__nexa_g3_prog || !__nexa_g3_vbo) return;\n",
        "static void __nexa_g3_mirror_use(void) {\n"
        "    if (__nexa_g3_u_model < 0) return;\n"
        "    float id[16];\n"
        "    const float* M = __nexa_g3_mirror_model;\n"
        "    if (!M) {\n"
        "        for (int i = 0; i < 16; i++) id[i] = 0.0f;\n"
        "        id[0] = id[5] = id[10] = id[15] = 1.0f;\n"
        "        M = id;\n"
        "    }\n"
        "    glUniformMatrix4fv(__nexa_g3_u_model, 1, 0, M);\n"
        "    if (__nexa_g3_u_clipOn >= 0) glUniform1f(__nexa_g3_u_clipOn, __nexa_g3_mirror_on ? 1.0f : 0.0f);\n"
        "    if (__nexa_g3_u_mirrorOn >= 0) glUniform1f(__nexa_g3_u_mirrorOn, 0.0f);\n"
        "    if (__nexa_g3_mirror_on && __nexa_g3_u_clip >= 0)\n"
        "        glUniform4f(__nexa_g3_u_clip, __nexa_g3_mirror_n[0], __nexa_g3_mirror_n[1], __nexa_g3_mirror_n[2], -__nexa_g3_mirror_d + 0.002f);\n"
        "}\n"
        "\n"
        "static void __nexa_g3_batch_submit(void) {\n"
        "    __nexa_g3_mirror_model = nullptr;\n"
        "    if (!__nexa_g3_prog || !__nexa_g3_vbo) return;\n");
    put("static void __nexa_g3_core_batch(void) {\n",
        "static void __nexa_g3_mirror_use33(void) {\n"
        "    if (!__nexa_g33_mirror_prog || __nexa_g33_prog != __nexa_g33_mirror_prog) return;\n"
        "    if (__nexa_g33_u_model < 0) return;\n"
        "    float id[16];\n"
        "    const float* M = __nexa_g3_mirror_model;\n"
        "    if (!M) {\n"
        "        for (int i = 0; i < 16; i++) id[i] = 0.0f;\n"
        "        id[0] = id[5] = id[10] = id[15] = 1.0f;\n"
        "        M = id;\n"
        "    }\n"
        "    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_model, 1, 0, M);\n"
        "    if (__nexa_g33_u_clipOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_clipOn, __nexa_g3_mirror_on ? 1.0f : 0.0f);\n"
        "    if (__nexa_g33_u_mirrorOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_mirrorOn, 0.0f);\n"
        "    if (__nexa_g3_mirror_on && __nexa_g33_u_clip >= 0 && __nexa_g33.Uniform4f)\n"
        "        __nexa_g33.Uniform4f(__nexa_g33_u_clip, __nexa_g3_mirror_n[0], __nexa_g3_mirror_n[1], __nexa_g3_mirror_n[2], -__nexa_g3_mirror_d + 0.002f);\n"
        "}\n"
        "\n"
        "static void __nexa_g3_core_batch(void) {\n"
        "    __nexa_g3_mirror_model = nullptr;\n");
    put("static int __nexa_g3_core_mesh(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n",
        "static int __nexa_g3_core_mesh(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n"
        "    __nexa_g3_mirror_model = M;\n");
    all("static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n",
        "static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n"
        "    __nexa_g3_mirror_model = M;\n");
    all("    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);\n",
        "    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g3_mirror_use();\n");
    all("    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);\n",
        "    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);\n"
        "    __nexa_g3_mirror_use33();\n");

    put("static void __nexa_gfx3d_present(void) {\n"
        "    if (!__nexa_g3.ready) return;\n"
        "    // Last thing before the swap, so it is over everything the frame drew.\n"
        "    __nexa_g3_overlay_present();\n",
        R"MIR(static void __nexa_g3_mirror_bake(float* m, float sx, float sy) {
    float r0[4], r1[4], r3[4];
    for (int i = 0; i < 4; i++) {
        r0[i] = m[i * 4 + 0];
        r1[i] = m[i * 4 + 1];
        r3[i] = m[i * 4 + 3];
    }
    for (int i = 0; i < 4; i++) {
        m[i * 4 + 0] = (r0[i] + r3[i]) * (0.5f * sx);
        m[i * 4 + 1] = (r1[i] + r3[i]) * (0.5f * sy);
        m[i * 4 + 2] = 0.0f;
    }
}

// Reflecting the world flips which way a triangle winds, so the front face
// swaps for that pass and comes back after. glClipPlane takes the plane in
// object coordinates and transforms it itself: the vertices are already in
// world space, and the modelview is the reflected camera, so the plane is
// handed over as the glass's own equation. A shader discards from uClip.
static void __nexa_g3_mirror_camera(void) {
    if (!__nexa_g3.ready || __nexa_g3.vulkan) return;
#if defined(NEXA_WASM)
    glFrontFace(__nexa_g3_mirror_on ? 0x0900 : 0x0901);
#else
    typedef void (NEXA_GLAPI *Front)(unsigned int);
    typedef void (NEXA_GLAPI *Clip)(unsigned int, const double*);
    static Front front = nullptr;
    static Clip clip = nullptr;
    static int got = 0;
    if (!got) {
        front = (Front)__nexa_g3_glproc("glFrontFace");
        clip = (Clip)__nexa_g3_glproc("glClipPlane");
        got = 1;
    }
    if (front) front(__nexa_g3_mirror_on ? 0x0900u : 0x0901u);
    if (__nexa_g3.core33) return;
    if (!__nexa_gl.Enable || !__nexa_gl.Disable) return;
    if (__nexa_g3_mirror_on && clip) {
        double eq[4] = {
            (double)__nexa_g3_mirror_n[0], (double)__nexa_g3_mirror_n[1],
            (double)__nexa_g3_mirror_n[2], (double)(-__nexa_g3_mirror_d + 0.002f)
        };
        clip(0x3000u, eq);
        __nexa_gl.Enable(0x3000u);
        __nexa_g3_mirror_clipped = 1;
    } else if (__nexa_g3_mirror_clipped) {
        __nexa_gl.Disable(0x3000u);
        __nexa_g3_mirror_clipped = 0;
    }
#endif
}

static int __nexa_g3_mirror_copy(void) {
    if (!__nexa_g3.ready || __nexa_g3.w < 1 || __nexa_g3.h < 1) return 0;
    int w = __nexa_g3.w, h = __nexa_g3.h;
    int tw = 1, th = 1;
    while (tw < w && tw < 4096) tw <<= 1;
    while (th < h && th < 4096) th <<= 1;
    if (tw < w || th < h) return 0;
#if defined(NEXA_WASM)
    if (!__nexa_g3_mirror_tex) glGenTextures(1, &__nexa_g3_mirror_tex);
    if (!__nexa_g3_mirror_tex) return 0;
    glBindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_mirror_tex);
    if (tw != __nexa_g3_mirror_tw || th != __nexa_g3_mirror_th) {
        glTexImage2D(NEXA_GL_TEXTURE_2D, 0, (__nexa_GLint)NEXA_GL_RGBA, tw, th, 0,
                     NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_S, 0x2900);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, 0x2900);
        __nexa_g3_mirror_tw = tw;
        __nexa_g3_mirror_th = th;
    }
    glCopyTexSubImage2D(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
#else
    if (!__nexa_gl.GenTextures || !__nexa_gl.BindTexture || !__nexa_gl.TexImage2D || !__nexa_gl.TexParameteri)
        return 0;
    typedef void (NEXA_GLAPI *CopySub)(unsigned int, int, int, int, int, int, int, int);
    static CopySub copysub = nullptr;
    static int got = 0;
    if (!got) { copysub = (CopySub)__nexa_g3_glproc("glCopyTexSubImage2D"); got = 1; }
    if (!copysub) return 0;
    if (!__nexa_g3_mirror_tex) __nexa_gl.GenTextures(1, &__nexa_g3_mirror_tex);
    if (!__nexa_g3_mirror_tex) return 0;
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_mirror_tex);
    if (tw != __nexa_g3_mirror_tw || th != __nexa_g3_mirror_th) {
        __nexa_gl.TexImage2D(NEXA_GL_TEXTURE_2D, 0, (__nexa_GLint)NEXA_GL_RGBA, tw, th, 0,
                             NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, nullptr);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_S, 0x2900);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, 0x2900);
        __nexa_g3_mirror_tw = tw;
        __nexa_g3_mirror_th = th;
    }
    copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
#endif
    float vp[16];
    __nexa_g3_mul4(vp, __nexa_g3.proj, __nexa_g3.view);
    __nexa_g3_mirror_bake(vp, (float)w / (float)tw, (float)h / (float)th);
    for (int i = 0; i < 16; i++) __nexa_g3_mirror_vp[i] = vp[i];
    __nexa_g3_mirror_have = 1;
    return 1;
}

static void __nexa_g3_mirror_pane(void) {
    if (!__nexa_g3_mirror_have || !__nexa_g3_mirror_tex || __nexa_g3.vulkan) return;
    float n[3] = { __nexa_g3_mirror_n[0], __nexa_g3_mirror_n[1], __nexa_g3_mirror_n[2] };
    float u[3], v[3], right[3], up[3];
    __nexa_g3_basis(n, u, v);
    // w runs across the glass, h up it. basis() has no notion of up, so the
    // more vertical of its two axes takes the height, and the cross product
    // is kept pointing out of the glass.
    float uy = u[1] < 0.0f ? -u[1] : u[1];
    float vy = v[1] < 0.0f ? -v[1] : v[1];
    if (uy > vy) {
        up[0] = u[0]; up[1] = u[1]; up[2] = u[2];
        right[0] = -v[0]; right[1] = -v[1]; right[2] = -v[2];
    } else {
        right[0] = u[0]; right[1] = u[1]; right[2] = u[2];
        up[0] = v[0]; up[1] = v[1]; up[2] = v[2];
    }
    if (up[1] < 0.0f) {
        up[0] = -up[0]; up[1] = -up[1]; up[2] = -up[2];
        right[0] = -right[0]; right[1] = -right[1]; right[2] = -right[2];
    }
    float hw = __nexa_g3_mirror_w * 0.5f, hh = __nexa_g3_mirror_h * 0.5f;
    float c[3] = {
        __nexa_g3_mirror_p[0] + n[0] * 0.015f,
        __nexa_g3_mirror_p[1] + n[1] * 0.015f,
        __nexa_g3_mirror_p[2] + n[2] * 0.015f
    };
    float q[4][3];
    const float su[4] = {-1, 1, 1, -1};
    const float sv[4] = {-1, -1, 1, 1};
    for (int i = 0; i < 4; i++) {
        q[i][0] = c[0] + right[0] * su[i] * hw + up[0] * sv[i] * hh;
        q[i][1] = c[1] + right[1] * su[i] * hw + up[1] * sv[i] * hh;
        q[i][2] = c[2] + right[2] * su[i] * hw + up[2] * sv[i] * hh;
    }
    const int tri[6] = {0, 1, 2, 0, 2, 3};
    float verts[36];
    for (int i = 0; i < 6; i++) {
        verts[i * 6 + 0] = q[tri[i]][0];
        verts[i * 6 + 1] = q[tri[i]][1];
        verts[i * 6 + 2] = q[tri[i]][2];
        verts[i * 6 + 3] = 1.0f;
        verts[i * 6 + 4] = 1.0f;
        verts[i * 6 + 5] = 1.0f;
    }
#if defined(NEXA_WASM)
    if (!__nexa_g3_prog || !__nexa_g3_vbo || __nexa_g3_u_mirrorVP < 0) return;
    float mvp[16], id[16];
    __nexa_g3_mul4(mvp, __nexa_g3.proj, __nexa_g3.view);
    for (int i = 0; i < 16; i++) id[i] = 0.0f;
    id[0] = id[5] = id[10] = id[15] = 1.0f;
    glUseProgram(__nexa_g3_prog);
    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);
    glUniformMatrix4fv(__nexa_g3_u_model, 1, 0, id);
    glUniformMatrix4fv(__nexa_g3_u_mirrorVP, 1, 0, __nexa_g3_mirror_vp);
    if (__nexa_g3_u_mirrorOn >= 0) glUniform1f(__nexa_g3_u_mirrorOn, 1.0f);
    if (__nexa_g3_u_clipOn >= 0) glUniform1f(__nexa_g3_u_clipOn, 0.0f);
    if (__nexa_g3_u_texon >= 0) glUniform1f(__nexa_g3_u_texon, 0.0f);
    glBindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_mirror_tex);
    glEnable(NEXA_GL_DEPTH_TEST);
    glEnable(NEXA_GL_CULL_FACE);
    glBindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g3_vbo);
    glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)sizeof(verts), verts, NEXA_GL_DYNAMIC_DRAW);
    if (__nexa_g3_a_pos >= 0) {
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_pos);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_pos, 3, NEXA_GL_FLOAT, 0,
                              (__nexa_GLsizei)(6 * sizeof(float)), (const void*)0);
    }
    if (__nexa_g3_a_col >= 0) {
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_col);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_col, 3, NEXA_GL_FLOAT, 0,
                              (__nexa_GLsizei)(6 * sizeof(float)), (const void*)(3 * sizeof(float)));
    }
    glDrawArrays(NEXA_GL_TRIANGLES, 0, 6);
    if (__nexa_g3_u_mirrorOn >= 0) glUniform1f(__nexa_g3_u_mirrorOn, 0.0f);
#else
    if (__nexa_g3.core33) {
        if (!__nexa_g33_mirror_prog || !__nexa_g33_vbo || !__nexa_g33_vao || __nexa_g33_u_mirrorVP < 0) return;
        float mvp[16], id[16];
        __nexa_g3_mul4(mvp, __nexa_g3.proj, __nexa_g3.view);
        for (int i = 0; i < 16; i++) id[i] = 0.0f;
        id[0] = id[5] = id[10] = id[15] = 1.0f;
        __nexa_g33.UseProgram(__nexa_g33_mirror_prog);
        __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);
        __nexa_g33.UniformMatrix4fv(__nexa_g33_u_model, 1, 0, id);
        __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mirrorVP, 1, 0, __nexa_g3_mirror_vp);
        if (__nexa_g33_u_mirrorOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_mirrorOn, 1.0f);
        if (__nexa_g33_u_clipOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_clipOn, 0.0f);
        if (__nexa_g33_u_texon >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_texon, 0.0f);
        if (__nexa_g33_u_cut >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_cut, 0.0f);
        if (__nexa_gl.BindTexture) __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_mirror_tex);
        if (__nexa_gl.Enable) {
            __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);
            __nexa_gl.Enable(NEXA_GL_CULL_FACE);
        }
        __nexa_g33.BindVertexArray(__nexa_g33_vao);
        __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g33_vbo);
        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)sizeof(verts), verts, NEXA_GL_DYNAMIC_DRAW);
        const __nexa_GLsizei stride = (__nexa_GLsizei)(6 * sizeof(float));
        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_pos);
        __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_pos, 3, NEXA_GL_FLOAT, 0, stride, (const void*)0);
        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_col);
        __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_col, 3, NEXA_GL_FLOAT, 0, stride,
                                       (const void*)(3 * sizeof(float)));
        if (__nexa_g33_a_uv >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);
        if (__nexa_gl.DrawArrays) __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, 6);
        if (__nexa_g33_u_mirrorOn >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_mirrorOn, 0.0f);
        return;
    }
    if (!__nexa_gl.Begin || !__nexa_gl.End || !__nexa_gl.Vertex3f || !__nexa_gl.BindTexture || !__nexa_gl.Enable)
        return;
    typedef void (NEXA_GLAPI *Tex4)(float, float, float, float);
    static Tex4 tex4 = nullptr;
    static int got = 0;
    if (!got) { tex4 = (Tex4)__nexa_g3_glproc("glTexCoord4f"); got = 1; }
    if (!tex4) return;
    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);
    __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    __nexa_gl.Enable(NEXA_GL_TEXTURE_2D);
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_mirror_tex);
    if (__nexa_gl.Color3ub) __nexa_gl.Color3ub(255, 255, 255);
    __nexa_gl.Begin(NEXA_GL_TRIANGLES);
    for (int i = 0; i < 6; i++) {
        float x = q[tri[i]][0], y = q[tri[i]][1], z = q[tri[i]][2];
        float s = __nexa_g3_mirror_vp[0] * x + __nexa_g3_mirror_vp[4] * y + __nexa_g3_mirror_vp[8] * z + __nexa_g3_mirror_vp[12];
        float t = __nexa_g3_mirror_vp[1] * x + __nexa_g3_mirror_vp[5] * y + __nexa_g3_mirror_vp[9] * z + __nexa_g3_mirror_vp[13];
        float qq = __nexa_g3_mirror_vp[3] * x + __nexa_g3_mirror_vp[7] * y + __nexa_g3_mirror_vp[11] * z + __nexa_g3_mirror_vp[15];
        tex4(s, t, 0.0f, qq);
        __nexa_gl.Vertex3f(x, y, z);
    }
    __nexa_gl.End();
    if (__nexa_gl.Disable) __nexa_gl.Disable(NEXA_GL_TEXTURE_2D);
#endif
}

static void __nexa_gfx3d_present(void) {
    if (!__nexa_g3.ready) return;
    __nexa_g3_mirror_pane();
    // Last thing before the swap, so it is over everything the frame drew.
    __nexa_g3_overlay_present();
)MIR");

    put("static int __nexa_gfx3d_vsync_get(void) {\n"
        "    return __nexa_g3.vsync;\n"
        "}\n",
        "static int __nexa_gfx3d_vsync_get(void) {\n"
        "    return __nexa_g3.vsync;\n"
        "}\n"
        "\n"
        "static int __nexa_gfx3d_mirror(double x, double y, double z,\n"
        "                               double nx, double ny, double nz,\n"
        "                               double w, double h) {\n"
        "    if (__nexa_g3.vulkan) return 0;\n"
        "    float nlen = std::sqrt((float)(nx * nx + ny * ny + nz * nz));\n"
        "    if (nlen < 1e-6f) return 0;\n"
        "    if (w < 0.0) w = -w;\n"
        "    if (h < 0.0) h = -h;\n"
        "    if (w < 1e-3) w = 1e-3;\n"
        "    if (h < 1e-3) h = 1e-3;\n"
        "    float nnx = (float)nx / nlen, nny = (float)ny / nlen, nnz = (float)nz / nlen;\n"
        "    __nexa_g3_mirror_p[0] = (float)x;\n"
        "    __nexa_g3_mirror_p[1] = (float)y;\n"
        "    __nexa_g3_mirror_p[2] = (float)z;\n"
        "    __nexa_g3_mirror_n[0] = nnx;\n"
        "    __nexa_g3_mirror_n[1] = nny;\n"
        "    __nexa_g3_mirror_n[2] = nnz;\n"
        "    __nexa_g3_mirror_d = nnx * (float)x + nny * (float)y + nnz * (float)z;\n"
        "    __nexa_g3_mirror_w = (float)w;\n"
        "    __nexa_g3_mirror_h = (float)h;\n"
        "    for (int i = 0; i < 16; i++) __nexa_g3_mirror_R[i] = 0.0f;\n"
        "    __nexa_g3_mirror_R[0] = 1.0f - 2.0f * nnx * nnx;\n"
        "    __nexa_g3_mirror_R[1] = -2.0f * nny * nnx;\n"
        "    __nexa_g3_mirror_R[2] = -2.0f * nnz * nnx;\n"
        "    __nexa_g3_mirror_R[4] = -2.0f * nnx * nny;\n"
        "    __nexa_g3_mirror_R[5] = 1.0f - 2.0f * nny * nny;\n"
        "    __nexa_g3_mirror_R[6] = -2.0f * nnz * nny;\n"
        "    __nexa_g3_mirror_R[8] = -2.0f * nnx * nnz;\n"
        "    __nexa_g3_mirror_R[9] = -2.0f * nny * nnz;\n"
        "    __nexa_g3_mirror_R[10] = 1.0f - 2.0f * nnz * nnz;\n"
        "    __nexa_g3_mirror_R[12] = 2.0f * __nexa_g3_mirror_d * nnx;\n"
        "    __nexa_g3_mirror_R[13] = 2.0f * __nexa_g3_mirror_d * nny;\n"
        "    __nexa_g3_mirror_R[14] = 2.0f * __nexa_g3_mirror_d * nnz;\n"
        "    __nexa_g3_mirror_R[15] = 1.0f;\n"
        "    __nexa_g3_mirror_on = 1;\n"
        "    __nexa_g3_mirror_have = 0;\n"
        "    return 1;\n"
        "}\n"
        "\n"
        "static int __nexa_gfx3d_mirror_end(void) {\n"
        "    if (__nexa_g3.vulkan || !__nexa_g3_mirror_on) return 0;\n"
        "    __nexa_g3_mirror_have = 0;\n"
        "    __nexa_g3_mirror_copy();\n"
        "    __nexa_g3_mirror_on = 0;\n"
        "    __nexa_g3_mirror_camera();\n"
        "    return 0;\n"
        "}\n");
}

inline std::string gfx3dPlatformCpp(bool shader, bool aa, bool fog, bool tex) {
    std::string s = R"NEXA_GFX3D(
// --- symbol loading ---------------------------------------------------------

#if defined(_WIN32)
static HMODULE __nexa_g3_glmod = nullptr;
#endif

// One name out of the system GL library. The library itself is opened by
// __nexa_g3_load_gl below; this is only the lookup, so that the binding macro
// reads the same on both platforms.
static void* __nexa_g3_sym(const char* name) {
#if defined(_WIN32)
    if (!__nexa_g3_glmod) return nullptr;
    return (void*)GetProcAddress(__nexa_g3_glmod, name);
#elif !defined(NEXA_WASM) && (defined(__linux__) || defined(__APPLE__))
    if (!__nexa_g3.libgl) return nullptr;
    return dlsym(__nexa_g3.libgl, name);
#else
    (void)name;
    return nullptr;
#endif
}

#define NEXA_GL_BIND(field, name)                                               \
    __nexa_gl.field = (__nexa_pfn_gl##field)__nexa_g3_sym(name);                \
    if (!__nexa_gl.field) return 0;

// Open the system GL library and bind the thirteen entry points this runtime
// uses. Every one of them is OpenGL 1.1, so a driver that cannot supply them
// cannot draw at all, and failing here is the honest answer rather than
// crashing on the first null pointer in the draw loop.
static int __nexa_g3_load_gl(void) {
    if (__nexa_gl.loaded) return 1;
#if defined(NEXA_WASM)
    // Nothing to open: Emscripten links the GL half of WebGL into the
    // module, so the shared seven are taken by address rather than by name.
    // The six fixed-function entries stay null; nothing on this backend
    // calls them, because WebGL does not have them.
    __nexa_gl.ClearColor = glClearColor;
    __nexa_gl.Clear      = glClear;
    __nexa_gl.Enable     = glEnable;
    __nexa_gl.Disable    = glDisable;
    __nexa_gl.CullFace   = glCullFace;
    __nexa_gl.FrontFace  = glFrontFace;
    __nexa_gl.Viewport   = glViewport;
    __nexa_gl.loaded = 1;
    return 1;
#elif defined(_WIN32)
    if (!__nexa_g3_glmod) __nexa_g3_glmod = LoadLibraryA("opengl32.dll");
    if (!__nexa_g3_glmod) return 0;
#elif defined(__APPLE__)
    // The framework binary, opened by path. Apple ships it on every machine,
    // so there is nothing to install here either.
    if (!__nexa_g3.libgl)
        __nexa_g3.libgl = dlopen("/System/Library/Frameworks/OpenGL.framework/Versions/Current/OpenGL",
                                 RTLD_LAZY | RTLD_LOCAL);
    if (!__nexa_g3.libgl)
        __nexa_g3.libgl = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL",
                                 RTLD_LAZY | RTLD_LOCAL);
    if (!__nexa_g3.libgl) return 0;
#elif defined(__linux__)
    if (!__nexa_g3.libgl) __nexa_g3.libgl = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (!__nexa_g3.libgl) __nexa_g3.libgl = dlopen("libGL.so", RTLD_LAZY | RTLD_LOCAL);
    if (!__nexa_g3.libgl) return 0;
#else
    return 0;
#endif
    NEXA_GL_BIND(ClearColor,  "glClearColor")
    NEXA_GL_BIND(Clear,       "glClear")
    NEXA_GL_BIND(Enable,      "glEnable")
    NEXA_GL_BIND(Disable,     "glDisable")
    NEXA_GL_BIND(CullFace,    "glCullFace")
    NEXA_GL_BIND(FrontFace,   "glFrontFace")
    NEXA_GL_BIND(Viewport,    "glViewport")
    NEXA_GL_BIND(MatrixMode,  "glMatrixMode")
    NEXA_GL_BIND(LoadMatrixf, "glLoadMatrixf")
    NEXA_GL_BIND(Begin,       "glBegin")
    NEXA_GL_BIND(End,         "glEnd")
    NEXA_GL_BIND(Vertex3f,    "glVertex3f")
    NEXA_GL_BIND(Color3ub,    "glColor3ub")
    // The std/gfx overlay's entry points, bound without the early return the
    // thirteen above have. They are OpenGL 1.1 too and every driver has them,
    // but they are not what a 3D window needs in order to draw, and a machine
    // somehow missing one should lose the 2D layer rather than the window.
    __nexa_gl.GenTextures    = (__nexa_pfn_glGenTextures)__nexa_g3_sym("glGenTextures");
    __nexa_gl.DeleteTextures = (__nexa_pfn_glDeleteTextures)__nexa_g3_sym("glDeleteTextures");
    __nexa_gl.BindTexture    = (__nexa_pfn_glBindTexture)__nexa_g3_sym("glBindTexture");
    __nexa_gl.TexImage2D     = (__nexa_pfn_glTexImage2D)__nexa_g3_sym("glTexImage2D");
    __nexa_gl.TexSubImage2D  = (__nexa_pfn_glTexSubImage2D)__nexa_g3_sym("glTexSubImage2D");
    __nexa_gl.TexParameteri  = (__nexa_pfn_glTexParameteri)__nexa_g3_sym("glTexParameteri");
    __nexa_gl.BlendFunc      = (__nexa_pfn_glBlendFunc)__nexa_g3_sym("glBlendFunc");
    __nexa_gl.TexCoord2f     = (__nexa_pfn_glTexCoord2f)__nexa_g3_sym("glTexCoord2f");
    __nexa_gl.EnableClientState  = (__nexa_pfn_glEnableClientState)__nexa_g3_sym("glEnableClientState");
    __nexa_gl.DisableClientState = (__nexa_pfn_glDisableClientState)__nexa_g3_sym("glDisableClientState");
    __nexa_gl.VertexPointer      = (__nexa_pfn_glVertexPointer)__nexa_g3_sym("glVertexPointer");
    __nexa_gl.ColorPointer       = (__nexa_pfn_glColorPointer)__nexa_g3_sym("glColorPointer");
    __nexa_gl.DrawArrays         = (__nexa_pfn_glDrawArrays)__nexa_g3_sym("glDrawArrays");
    __nexa_gl.PushMatrix         = (__nexa_pfn_glPushMatrix)__nexa_g3_sym("glPushMatrix");
    __nexa_gl.PopMatrix          = (__nexa_pfn_glPopMatrix)__nexa_g3_sym("glPopMatrix");
    __nexa_gl.MultMatrixf        = (__nexa_pfn_glMultMatrixf)__nexa_g3_sym("glMultMatrixf");
    __nexa_gl.TexCoordPointer    = (__nexa_pfn_glTexCoordPointer)__nexa_g3_sym("glTexCoordPointer");
    __nexa_gl.AlphaFunc          = (__nexa_pfn_glAlphaFunc)__nexa_g3_sym("glAlphaFunc");
    __nexa_gl.loaded = 1;
    return 1;
}

#if !defined(NEXA_WASM)
static int __nexa_g3_try_core33(void);
#endif

// --- Windows: Win32 + WGL ---------------------------------------------------

#if defined(_WIN32)

typedef HGLRC (WINAPI *__nexa_pfn_wglCreateContext)(HDC);
typedef BOOL  (WINAPI *__nexa_pfn_wglMakeCurrent)(HDC, HGLRC);
typedef BOOL  (WINAPI *__nexa_pfn_wglDeleteContext)(HGLRC);

static LRESULT CALLBACK __nexa_g3_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            __nexa_g3.closed = 1;
            return 0;
        case WM_SIZE:
            // The drawable size is the client area, which is what the viewport
            // and the aspect ratio are both computed from.
            __nexa_g3.w = (int)LOWORD(lp);
            __nexa_g3.h = (int)HIWORD(lp);
            return 0;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            // A wheel reports whole notches of WHEEL_DELTA; a trackpad sends
            // fractions of one, so the remainder is carried rather than
            // rounded away to nothing.
            float d = (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
            if (msg == WM_MOUSEWHEEL) {
                __nexa_g3.wrem_y += d;
                int whole = (int)__nexa_g3.wrem_y;
                __nexa_g3.wheel_y += whole;
                __nexa_g3.wrem_y -= (float)whole;
            } else {
                __nexa_g3.wrem_x += d;
                int whole = (int)__nexa_g3.wrem_x;
                __nexa_g3.wheel_x += whole;
                __nexa_g3.wrem_x -= (float)whole;
            }
            return 0;
        }
        case WM_CHAR:
            // Printable text only: Enter, Tab, Escape and Backspace are keys,
            // and gfx3d.pressed is how a program reads those.
            // Gated like every other reading. Windows delivers WM_CHAR to the
            // focused window anyway, but "anyway" is the OS's promise rather
            // than this module's, and the other four backends collect text
            // from queues that are not so careful.
            if (!__nexa_g3_focused()) return 0;
            if (wp >= 32 && wp != 127 && __nexa_g3.typed.size() < 1024) {
                __nexa_g3.typed.push_back((char)wp);
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// The 1.1 context is already current. A 3.3 core context is created beside
// it and, if its shader links, replaces it. Any failure leaves the 1.1
// context current and returns 0, which is the path the window keeps.
static int __nexa_g3_win_core(void) {
    typedef PROC (WINAPI *GPA)(LPCSTR);
    typedef HGLRC (WINAPI *CreateAttribs)(HDC, HGLRC, const int*);
    typedef BOOL (WINAPI *MakeCur)(HDC, HGLRC);
    typedef BOOL (WINAPI *Del)(HGLRC);
    typedef HGLRC (WINAPI *Create)(HDC);
    GPA gpa = (GPA)__nexa_g3_sym("wglGetProcAddress");
    MakeCur make = (MakeCur)__nexa_g3_sym("wglMakeCurrent");
    Del del = (Del)__nexa_g3_sym("wglDeleteContext");
    Create create11 = (Create)__nexa_g3_sym("wglCreateContext");
    if (!gpa || !make || !del || !create11) return 0;
    CreateAttribs create = (CreateAttribs)gpa("wglCreateContextAttribsARB");
    if (!create) return 0;
    HGLRC old = __nexa_g3.glrc;
    const int withFlags[] = {
        0x2091, 3, 0x2092, 3, 0x9126, 0x00000001, 0x2094, 0x00000002, 0
    };
    const int plain[] = { 0x2091, 3, 0x2092, 3, 0x9126, 0x00000001, 0 };
    const int* lists[2] = { withFlags, plain };
    for (int t = 0; t < 2; t++) {
        HGLRC core = create(__nexa_g3.hdc, nullptr, lists[t]);
        if (!core) continue;
        if (!make(__nexa_g3.hdc, core)) { del(core); continue; }
        __nexa_g3.glrc = core;
        del(old);
        if (__nexa_g3_try_core33()) return 1;
        make(nullptr, nullptr);
        del(core);
        __nexa_g3.glrc = create11(__nexa_g3.hdc);
        if (!__nexa_g3.glrc || !make(__nexa_g3.hdc, __nexa_g3.glrc)) return 0;
        return 0;
    }
    return 0;
}

/*@@VK14@@*/

static int __nexa_g3_platform_open(const std::string& title, int w, int h) {
    __nexa_g3.core33 = 0;
    __nexa_g3.vulkan = 0;
    if (__nexa_g3.requested == "vulkan 1.4") {
        WNDCLASSA wc;
        std::memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = __nexa_g3_wndproc;
        wc.hInstance = GetModuleHandleA(nullptr);
        wc.lpszClassName = "NexaGfx3d";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.style = CS_OWNDC;
        RegisterClassA(&wc);
        RECT wr;
        wr.left = 0; wr.top = 0; wr.right = w; wr.bottom = h;
        AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
        HWND hw = CreateWindowExA(WS_EX_APPWINDOW, "NexaGfx3d", title.c_str(),
            WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
            wr.right - wr.left, wr.bottom - wr.top,
            nullptr, nullptr, wc.hInstance, nullptr);
        if (hw && nexa_vk14::open(hw, __nexa_g3.vsync)) {
            __nexa_g3.hwnd = hw;
            __nexa_g3.vulkan = 1;
            return 1;
        }
        nexa_vk14::shutdown();
        if (hw) DestroyWindow(hw);
        __nexa_g3.hwnd = nullptr;
    }
    if (!__nexa_g3_load_gl()) return 0;

    __nexa_pfn_wglCreateContext wglCreate =
        (__nexa_pfn_wglCreateContext)__nexa_g3_sym("wglCreateContext");
    __nexa_pfn_wglMakeCurrent wglCurrent =
        (__nexa_pfn_wglMakeCurrent)__nexa_g3_sym("wglMakeCurrent");
    if (!wglCreate || !wglCurrent) return 0;

    WNDCLASSA wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = __nexa_g3_wndproc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "NexaGfx3d";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    // A GL window paints every pixel of its client area itself, so giving the
    // class a background brush only buys a flash of it before the first swap.
    wc.style = CS_OWNDC;
    RegisterClassA(&wc);

    RECT wr;
    wr.left = 0; wr.top = 0; wr.right = w; wr.bottom = h;
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    __nexa_g3.hwnd = CreateWindowExA(WS_EX_APPWINDOW, "NexaGfx3d", title.c_str(),
        WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!__nexa_g3.hwnd) return 0;

    __nexa_g3.hdc = GetDC(__nexa_g3.hwnd);
    if (!__nexa_g3.hdc) return 0;

    PIXELFORMATDESCRIPTOR pfd;
    std::memset(&pfd, 0, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(__nexa_g3.hdc, &pfd);
    if (!pf || !SetPixelFormat(__nexa_g3.hdc, pf, &pfd)) return 0;

    __nexa_g3.glrc = wglCreate(__nexa_g3.hdc);
    if (!__nexa_g3.glrc) return 0;
    if (!wglCurrent(__nexa_g3.hdc, __nexa_g3.glrc)) return 0;
    if (__nexa_g3.requested == "opengl 3.3" && __nexa_g3_win_core()) {
        __nexa_g3.core33 = 1;
        __nexa_g3.ctx_gen++;
    }
    return 1;
}

static void __nexa_g3_platform_poll(void) {
    MSG msg;
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

static void __nexa_g3_platform_swap(void) {
    if (__nexa_g3.vulkan) { nexa_vk14::present(nullptr, 0, 0); return; }
    if (__nexa_g3.hdc) SwapBuffers(__nexa_g3.hdc);
}

// Whether SwapBuffers waits for the monitor's refresh. An extension, found
// through the context that has to be current by now.
static void __nexa_g3_platform_vsync(int on) {
    if (__nexa_g3.vulkan) { nexa_vk14::set_vsync(on); return; }
    typedef PROC (WINAPI *__nexa_pfn_wglGetProcAddress)(LPCSTR);
    typedef BOOL (WINAPI *__nexa_pfn_wglSwapIntervalEXT)(int);
    __nexa_pfn_wglGetProcAddress gpa = (__nexa_pfn_wglGetProcAddress)__nexa_g3_sym("wglGetProcAddress");
    if (!gpa) return;
    __nexa_pfn_wglSwapIntervalEXT si = (__nexa_pfn_wglSwapIntervalEXT)gpa("wglSwapIntervalEXT");
    if (si) si(on ? 1 : 0);
}

static void __nexa_g3_platform_close(void) {
    if (__nexa_g3.vulkan) {
        nexa_vk14::shutdown();
        if (__nexa_g3.hwnd) DestroyWindow(__nexa_g3.hwnd);
        __nexa_g3.hwnd = nullptr;
        __nexa_g3.vulkan = 0;
        return;
    }
    __nexa_pfn_wglMakeCurrent wglCurrent =
        (__nexa_pfn_wglMakeCurrent)__nexa_g3_sym("wglMakeCurrent");
    __nexa_pfn_wglDeleteContext wglDelete =
        (__nexa_pfn_wglDeleteContext)__nexa_g3_sym("wglDeleteContext");
    if (wglCurrent) wglCurrent(nullptr, nullptr);
    if (wglDelete && __nexa_g3.glrc) wglDelete(__nexa_g3.glrc);
    __nexa_g3.glrc = nullptr;
    if (__nexa_g3.hdc && __nexa_g3.hwnd) ReleaseDC(__nexa_g3.hwnd, __nexa_g3.hdc);
    __nexa_g3.hdc = nullptr;
    if (__nexa_g3.hwnd) DestroyWindow(__nexa_g3.hwnd);
    __nexa_g3.hwnd = nullptr;
}

// --- macOS: Cocoa + NSOpenGL ------------------------------------------------
//
// The window is the one std/gfx already opens on this platform, with an
// NSOpenGLContext attached to its view instead of a bitmap blitted into it.
// The pixel format asks for NSOpenGLProfileVersionLegacy unless the program
// asked for OpenGL 3.3. Legacy is the profile glBegin still exists in; the
// 3.3 ask uses the 4.1 core profile, which is the core context macOS ships,
// and draws through the shader instead.
//
// OpenGL is deprecated on macOS and has been since 10.14. Deprecated is not
// removed -- it still runs -- but a Metal backend is what this will eventually
// want, and that is a different renderer rather than a port of this one.

#elif defined(__APPLE__)

@interface __NexaG3Delegate : NSObject <NSWindowDelegate>
@end
@implementation __NexaG3Delegate
- (BOOL)windowShouldClose:(id)sender {
    (void)sender;
    __nexa_g3.closed = 1;
    return YES;
}
@end

@interface __NexaG3View : NSView
@end
@implementation __NexaG3View
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
@end

static NSWindow* __nexa_g3_nswin = nil;
static __NexaG3View* __nexa_g3_nsview = nil;
static __NexaG3Delegate* __nexa_g3_nsdel = nil;
static NSOpenGLContext* __nexa_g3_nsctx = nil;

static int __nexa_g3_platform_open(const std::string& title, int w, int h) {
    if (!__nexa_g3_load_gl()) return 0;
    __nexa_g3.core33 = 0;
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        static int launched = 0;
        if (!launched) {
            [NSApp finishLaunching];
            launched = 1;
        }
        NSRect content = NSMakeRect(0, 0, (CGFloat)w, (CGFloat)h);
        NSUInteger style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                           NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
        __nexa_g3_nswin = [[NSWindow alloc] initWithContentRect:content
            styleMask:style backing:NSBackingStoreBuffered defer:NO];
        if (!__nexa_g3_nswin) return 0;
        [__nexa_g3_nswin setReleasedWhenClosed:NO];
        [__nexa_g3_nswin setTitle:[NSString stringWithUTF8String:title.c_str()]];

        __nexa_g3_nsview = [[__NexaG3View alloc] initWithFrame:content];
        [__nexa_g3_nswin setContentView:__nexa_g3_nsview];
        __nexa_g3_nsdel = [[__NexaG3Delegate alloc] init];
        [__nexa_g3_nswin setDelegate:__nexa_g3_nsdel];

        // macOS never shipped an OpenGL 3.3 context. 4.1 core is the one that
        // runs a #version 330 shader; the legacy profile stays the default
        // because that is the profile glBegin still exists in.
        int wantCore = __nexa_g3.requested == "opengl 3.3";
        NSOpenGLPixelFormatAttribute attrs[] = {
            NSOpenGLPFAOpenGLProfile, wantCore ? NSOpenGLProfileVersion4_1Core
                                               : NSOpenGLProfileVersionLegacy,
            NSOpenGLPFADoubleBuffer,
            NSOpenGLPFAColorSize, 24,
            NSOpenGLPFAAlphaSize, 8,
            NSOpenGLPFADepthSize, 24,
            0
        };
        NSOpenGLPixelFormat* pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
        if (!pf && wantCore) {
            wantCore = 0;
            attrs[1] = NSOpenGLProfileVersionLegacy;
            pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
        }
        if (!pf) return 0;
        __nexa_g3_nsctx = [[NSOpenGLContext alloc] initWithFormat:pf shareContext:nil];
        if (!__nexa_g3_nsctx) return 0;
        [__nexa_g3_nsctx setView:__nexa_g3_nsview];
        [__nexa_g3_nsctx makeCurrentContext];
        if (wantCore && __nexa_g3_try_core33()) {
            __nexa_g3.core33 = 1;
            __nexa_g3.ctx_gen++;
        }

        [__nexa_g3_nswin center];
        [__nexa_g3_nswin makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        return 1;
    }
}

static void __nexa_g3_platform_poll(void) {
    @autoreleasepool {
        // The drawable follows the view, so the size is read back rather than
        // tracked through a resize notification.
        if (__nexa_g3_nsview) {
            NSRect b = [__nexa_g3_nsview bounds];
            if ((int)b.size.width > 0) __nexa_g3.w = (int)b.size.width;
            if ((int)b.size.height > 0) __nexa_g3.h = (int)b.size.height;
        }
        for (;;) {
            NSEvent* ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                             untilDate:[NSDate distantPast]
                                                inMode:NSDefaultRunLoopMode
                                               dequeue:YES];
            // An empty queue answers nil, and that is the only thing that ends
            // this loop. Without it the drain never finishes: messaging nil in
            // Objective-C is legal and answers zero, so [ev type] would come
            // back 0, match none of the cases below, and go round to ask for
            // another event that is not there -- a silent spin inside poll,
            // with the frame after it never drawn. std/gfx writes the same
            // drain as `while ((ev = ...))`, which is why it never had this.
            if (!ev) break;
            NSEventType et = [ev type];
            if ((et == NSEventTypeKeyDown || et == NSEventTypeKeyUp) && __nexa_g3_focused()) {
                unsigned short kc = [ev keyCode];
                if (kc < 256) __nexa_g3_mkeys[kc] = (et == NSEventTypeKeyDown) ? 1 : 0;
                if (et == NSEventTypeKeyDown) {
                    NSString* chars = [ev characters];
                    const char* u = [chars UTF8String];
                    if (u) {
                        for (const char* q = u; *q; q++) {
                            unsigned char c = (unsigned char)*q;
                            if (c >= 32 && c != 127 && __nexa_g3.typed.size() < 1024) {
                                __nexa_g3.typed.push_back((char)c);
                            }
                        }
                    }
                }
            } else if (et == NSEventTypeFlagsChanged) {
                // Modifiers do not arrive as key events; the whole set is
                // re-read from the flags each time one of them changes.
                NSEventModifierFlags f = [ev modifierFlags];
                unsigned char sh = (f & NSEventModifierFlagShift) ? 1 : 0;
                unsigned char ct = (f & NSEventModifierFlagControl) ? 1 : 0;
                unsigned char al = (f & NSEventModifierFlagOption) ? 1 : 0;
                __nexa_g3_mkeys[56] = sh; __nexa_g3_mkeys[60] = sh;
                __nexa_g3_mkeys[59] = ct; __nexa_g3_mkeys[62] = ct;
                __nexa_g3_mkeys[58] = al; __nexa_g3_mkeys[61] = al;
            } else if (et == NSEventTypeScrollWheel) {
                // A trackpad reports pixels and a wheel reports lines; the
                // remainder carries over either way.
                float dy = (float)[ev scrollingDeltaY];
                float dx = (float)[ev scrollingDeltaX];
                if ([ev hasPreciseScrollingDeltas]) { dy /= 30.0f; dx /= 30.0f; }
                __nexa_g3.wrem_y += dy;
                __nexa_g3.wrem_x += dx;
                int wy = (int)__nexa_g3.wrem_y; __nexa_g3.wheel_y += wy; __nexa_g3.wrem_y -= (float)wy;
                int wx = (int)__nexa_g3.wrem_x; __nexa_g3.wheel_x += wx; __nexa_g3.wrem_x -= (float)wx;
            }
            [NSApp sendEvent:ev];
        }
        // A context whose view has been resized has to be told, or it keeps
        // drawing at the size it was made with.
        if (__nexa_g3_nsctx) [__nexa_g3_nsctx update];
    }
}

static void __nexa_g3_platform_swap(void) {
    if (__nexa_g3_nsctx) [__nexa_g3_nsctx flushBuffer];
}

// NSOpenGLContextParameterSwapInterval, spelled as its number (222) so the
// older and newer SDK names both compile.
static void __nexa_g3_platform_vsync(int on) {
    if (!__nexa_g3_nsctx) return;
    GLint v = on ? 1 : 0;
    [__nexa_g3_nsctx setValues:&v forParameter:(NSOpenGLContextParameter)222];
}

static void __nexa_g3_platform_close(void) {
    @autoreleasepool {
        [NSOpenGLContext clearCurrentContext];
        if (__nexa_g3_nsctx) { [__nexa_g3_nsctx clearDrawable]; __nexa_g3_nsctx = nil; }
        if (__nexa_g3_nswin) {
            [__nexa_g3_nswin setDelegate:nil];
            [__nexa_g3_nswin close];
            __nexa_g3_nswin = nil;
        }
        __nexa_g3_nsview = nil;
        __nexa_g3_nsdel = nil;
    }
}

// --- wasm: Emscripten + WebGL -----------------------------------------------
//
// The one backend that is not OpenGL 1.1, because WebGL is not. There is no
// glBegin here, no matrix stack and no fixed-function anything: a triangle
// reaches the screen only through a shader reading a buffer. So this half
// carries what the others get from the driver -- a vertex shader that applies
// the camera, a fragment shader that paints the colour, and one buffer the
// batch is uploaded into.
//
// The GLSL is compiled by the browser at run time from the strings below, so
// there is still no shader compiler in the build and nothing to install. The
// two matrices are multiplied here rather than by a pipeline, which is what
// __nexa_g3_mul4 is for.

#elif defined(NEXA_WASM)

static __nexa_GLuint __nexa_g3_prog = 0;
static __nexa_GLuint __nexa_g3_vbo = 0;
static __nexa_GLint  __nexa_g3_u_mvp = -1;
static __nexa_GLint  __nexa_g3_a_pos = -1;
static __nexa_GLint  __nexa_g3_a_col = -1;
// gfx3d.use: the corner's texture coordinate, the texture, and whether there
// is one -- the fixed-function pipeline's GL_MODULATE, written out.
static __nexa_GLint  __nexa_g3_a_uv = -1;
static __nexa_GLint  __nexa_g3_u_tex = -1;
static __nexa_GLint  __nexa_g3_u_texon = -1;

static const char* __nexa_g3_vs =
    "attribute vec3 aPos;\n"
    "attribute vec3 aCol;\n"
    "attribute vec2 aUV;\n"
    "uniform mat4 uMVP;\n"
    "varying vec3 vCol;\n"
    "varying vec2 vUV;\n"
    "void main() {\n"
    "  vCol = aCol;\n"
    "  vUV = aUV;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "}\n";

static const char* __nexa_g3_fs =
    "precision mediump float;\n"
    "uniform sampler2D uTex;\n"
    "uniform float uTexOn;\n"
    "varying vec3 vCol;\n"
    "varying vec2 vUV;\n"
    "void main() {\n"
    "  vec3 c = vCol;\n"
    "  if (uTexOn > 0.5) {\n"
    "    vec4 t = texture2D(uTex, vUV);\n"
    "    if (t.a < 0.5) discard;\n"
    "    c *= t.rgb;\n"
    "  }\n"
    "  gl_FragColor = vec4(c, 1.0);\n"
    "}\n";

static __nexa_GLuint __nexa_g3_compile(__nexa_GLenum kind, const char* src) {
    __nexa_GLuint s = glCreateShader(kind);
    if (!s) return 0;
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    __nexa_GLint ok = 0;
    glGetShaderiv(s, NEXA_GL_COMPILE_STATUS, &ok);
    if (!ok) { glDeleteShader(s); return 0; }
    return s;
}

static int __nexa_g3_build_program(void) {
    __nexa_GLuint vs = __nexa_g3_compile(NEXA_GL_VERTEX_SHADER, __nexa_g3_vs);
    __nexa_GLuint fs = __nexa_g3_compile(NEXA_GL_FRAGMENT_SHADER, __nexa_g3_fs);
    if (!vs || !fs) return 0;
    __nexa_g3_prog = glCreateProgram();
    if (!__nexa_g3_prog) return 0;
    glAttachShader(__nexa_g3_prog, vs);
    glAttachShader(__nexa_g3_prog, fs);
    glLinkProgram(__nexa_g3_prog);
    __nexa_GLint ok = 0;
    glGetProgramiv(__nexa_g3_prog, NEXA_GL_LINK_STATUS, &ok);
    if (!ok) { __nexa_g3_prog = 0; return 0; }
    glDeleteShader(vs);
    glDeleteShader(fs);
    __nexa_g3_u_mvp = glGetUniformLocation(__nexa_g3_prog, "uMVP");
    __nexa_g3_a_pos = glGetAttribLocation(__nexa_g3_prog, "aPos");
    __nexa_g3_a_col = glGetAttribLocation(__nexa_g3_prog, "aCol");
    __nexa_g3_a_uv = glGetAttribLocation(__nexa_g3_prog, "aUV");
    __nexa_g3_u_tex = glGetUniformLocation(__nexa_g3_prog, "uTex");
    __nexa_g3_u_texon = glGetUniformLocation(__nexa_g3_prog, "uTexOn");
    glUseProgram(__nexa_g3_prog);
    glUniform1i(__nexa_g3_u_tex, 0);
    glUniform1f(__nexa_g3_u_texon, 0.0f);
    glGenBuffers(1, &__nexa_g3_vbo);
    return __nexa_g3_vbo != 0;
}


// A browser pushes input rather than answering questions about it, so these
// five listeners are the whole of the wasm half: they write the same table
// and counters the other backends fill from their own event queues.
static EM_BOOL __nexa_g3_on_key(int type, const EmscriptenKeyboardEvent* e, void* user) {
    (void)user;
    if (e->keyCode < 512) {
        __nexa_g3_wkeys[e->keyCode] = (type == EMSCRIPTEN_EVENT_KEYDOWN) ? 1 : 0;
    }
    if (type == EMSCRIPTEN_EVENT_KEYPRESS && __nexa_g3_focused()
            && __nexa_g3.typed.size() < 1024) {
        // key is the character the layout produced, which is what typed()
        // is for; keyCode above is the position, which is what key() is for.
        for (const char* q = e->key; *q; q++) {
            unsigned char c = (unsigned char)*q;
            if (c >= 32 && c != 127) __nexa_g3.typed.push_back((char)c);
        }
    }
    return EM_TRUE;
}

static EM_BOOL __nexa_g3_on_mouse(int type, const EmscriptenMouseEvent* e, void* user) {
    (void)user;
    __nexa_g3.mx = e->targetX;
    __nexa_g3.my = e->targetY;
    if (type == EMSCRIPTEN_EVENT_MOUSEDOWN || type == EMSCRIPTEN_EVENT_MOUSEUP) {
        int v = (type == EMSCRIPTEN_EVENT_MOUSEDOWN) ? 1 : 0;
        if (e->button == 0) __nexa_g3.mb[0] = v;
        else if (e->button == 2) __nexa_g3.mb[1] = v;
        else if (e->button == 1) __nexa_g3.mb[2] = v;
    }
    return EM_TRUE;
}

static EM_BOOL __nexa_g3_on_wheel(int type, const EmscriptenWheelEvent* e, void* user) {
    (void)type; (void)user;
    // deltaMode 0 is pixels, 1 is lines, 2 is pages; only the first needs
    // scaling into the notch the other backends report.
    double sy = e->deltaY, sx = e->deltaX;
    if (e->deltaMode == 0) { sy /= 100.0; sx /= 100.0; }
    __nexa_g3.wrem_y += (float)(-sy);
    __nexa_g3.wrem_x += (float)(sx);
    int wy = (int)__nexa_g3.wrem_y; __nexa_g3.wheel_y += wy; __nexa_g3.wrem_y -= (float)wy;
    int wx = (int)__nexa_g3.wrem_x; __nexa_g3.wheel_x += wx; __nexa_g3.wrem_x -= (float)wx;
    return EM_TRUE;
}

static int __nexa_g3_platform_open(const std::string& title, int w, int h) {
    (void)title;  // a page has a <title>; the canvas has no name of its own
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.alpha = 0;
    attrs.depth = 1;          // the whole point of this module
    attrs.stencil = 0;
    attrs.antialias = 1;
    attrs.majorVersion = 1;   // WebGL 1 / GLES2, which every browser has
    attrs.minorVersion = 0;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
    if (ctx <= 0) return 0;
    if (emscripten_webgl_make_context_current(ctx) != EMSCRIPTEN_RESULT_SUCCESS) return 0;
    emscripten_set_canvas_element_size("#canvas", w, h);
    if (!__nexa_g3_load_gl()) return 0;
    if (!__nexa_g3_build_program()) return 0;
    // The window is where keys land once the canvas has focus; the canvas is
    // where the pointer lands, so its coordinates are already canvas-relative.
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, __nexa_g3_on_key);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, __nexa_g3_on_key);
    emscripten_set_keypress_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, __nexa_g3_on_key);
    emscripten_set_mousemove_callback("#canvas", nullptr, EM_TRUE, __nexa_g3_on_mouse);
    emscripten_set_mousedown_callback("#canvas", nullptr, EM_TRUE, __nexa_g3_on_mouse);
    emscripten_set_mouseup_callback("#canvas", nullptr, EM_TRUE, __nexa_g3_on_mouse);
    emscripten_set_wheel_callback("#canvas", nullptr, EM_TRUE, __nexa_g3_on_wheel);
    return 1;
}

static void __nexa_g3_platform_poll(void) {
    // Input arrives through browser callbacks rather than a queue to drain,
    // and this module reads none yet, so there is nothing here to pump. The
    // canvas is re-read in case the page resized it.
    int cw = 0, ch = 0;
    emscripten_get_canvas_element_size("#canvas", &cw, &ch);
    if (cw > 0) __nexa_g3.w = cw;
    if (ch > 0) __nexa_g3.h = ch;
}

// Resolves on the browser's next animation frame: its vsync, and nothing at all
// while the tab is hidden, so a program in a background tab costs nothing.
EM_ASYNC_JS(void, __nexa_g3_next_frame, (), {
    await new Promise(function(r) { requestAnimationFrame(r); });
});

static int __nexa_g3_wasm_vsync = 1;

static void __nexa_g3_platform_swap(void) {
    // A browser presents the canvas when the frame yields, so there is no
    // buffer to swap; what matters is giving the page a chance to composite.
    // NexaC links --wasm gfx3d builds with -sASYNCIFY so this can suspend.
    if (__nexa_g3_wasm_vsync) __nexa_g3_next_frame();
    else emscripten_sleep(0);
}

static void __nexa_g3_platform_vsync(int on) { __nexa_g3_wasm_vsync = on; }

static void __nexa_g3_platform_close(void) {
    // The canvas belongs to the page, not to the program: there is nothing to
    // destroy, and a closed gfx3d window on wasm simply stops being drawn to.
}

// --- Linux: X11 + GLX -------------------------------------------------------

#elif defined(__linux__) && !defined(NEXA_WASM)

typedef XVisualInfo* (*__nexa_pfn_glXChooseVisual)(Display*, int, int*);
typedef void*        (*__nexa_pfn_glXCreateContext)(Display*, XVisualInfo*, void*, int);
typedef int          (*__nexa_pfn_glXMakeCurrent)(Display*, Window, void*);
typedef void         (*__nexa_pfn_glXSwapBuffers)(Display*, Window);
typedef void         (*__nexa_pfn_glXDestroyContext)(Display*, void*);

// Same bargain as Windows: the legacy context is already current, and a 3.3
// core context replaces it only when the shader links. vi is the visual the
// window was created with; the FBConfig has to be one that matches it.
static int __nexa_g3_linux_core(XVisualInfo* vi) {
    typedef void* (*CreateAttribs)(Display*, void*, void*, int, const int*);
    typedef void** (*ChooseFB)(Display*, int, const int*, int*);
    typedef XVisualInfo* (*GetVis)(Display*, void*);
    typedef int (*MakeCur)(Display*, Window, void*);
    typedef void (*Destroy)(Display*, void*);
    typedef void* (*Create11)(Display*, XVisualInfo*, void*, int);
    typedef void* (*GPA)(const unsigned char*);
    GPA gpa = (GPA)__nexa_g3_sym("glXGetProcAddressARB");
    if (!gpa) gpa = (GPA)__nexa_g3_sym("glXGetProcAddress");
    if (!gpa) return 0;
    CreateAttribs create = (CreateAttribs)gpa((const unsigned char*)"glXCreateContextAttribsARB");
    ChooseFB choose = (ChooseFB)gpa((const unsigned char*)"glXChooseFBConfig");
    GetVis getvis = (GetVis)__nexa_g3_sym("glXGetVisualFromFBConfig");
    MakeCur make = (MakeCur)__nexa_g3_sym("glXMakeCurrent");
    Destroy destroy = (Destroy)__nexa_g3_sym("glXDestroyContext");
    Create11 create11 = (Create11)__nexa_g3_sym("glXCreateContext");
    if (!create || !choose || !getvis || !make || !destroy || !create11) return 0;
    int fbAttribs[] = { 0x8012, 1, 0x8010, 1, 0x8011, 1, 5, 1, 12, 24, 0 };
    int n = 0;
    void** cfgs = choose(__nexa_g3.dpy, vi->screen, fbAttribs, &n);
    if (!cfgs || n < 1) return 0;
    void* match = nullptr;
    for (int i = 0; i < n; i++) {
        XVisualInfo* v = getvis(__nexa_g3.dpy, cfgs[i]);
        if (v && v->visualid == vi->visualid) match = cfgs[i];
        if (v) XFree(v);
        if (match) break;
    }
    if (!match) { XFree(cfgs); return 0; }
    const int attribs[] = { 0x2091, 3, 0x2092, 3, 0x9126, 0x00000001, 0 };
    void* core = create(__nexa_g3.dpy, match, nullptr, 1, attribs);
    XFree(cfgs);
    if (!core) return 0;
    void* old = __nexa_g3.ctx;
    if (!make(__nexa_g3.dpy, __nexa_g3.win, core)) {
        destroy(__nexa_g3.dpy, core);
        make(__nexa_g3.dpy, __nexa_g3.win, old);
        return 0;
    }
    __nexa_g3.ctx = core;
    destroy(__nexa_g3.dpy, old);
    if (__nexa_g3_try_core33()) return 1;
    make(__nexa_g3.dpy, 0, nullptr);
    destroy(__nexa_g3.dpy, core);
    __nexa_g3.ctx = create11(__nexa_g3.dpy, vi, nullptr, 1);
    if (!__nexa_g3.ctx || !make(__nexa_g3.dpy, __nexa_g3.win, __nexa_g3.ctx)) return 0;
    return 0;
}

static int __nexa_g3_platform_open(const std::string& title, int w, int h) {
    if (!__nexa_g3_load_gl()) return 0;
    __nexa_g3.core33 = 0;

    __nexa_pfn_glXChooseVisual   glXChooseVisual   = (__nexa_pfn_glXChooseVisual)__nexa_g3_sym("glXChooseVisual");
    __nexa_pfn_glXCreateContext  glXCreateContext  = (__nexa_pfn_glXCreateContext)__nexa_g3_sym("glXCreateContext");
    __nexa_pfn_glXMakeCurrent    glXMakeCurrent    = (__nexa_pfn_glXMakeCurrent)__nexa_g3_sym("glXMakeCurrent");
    if (!glXChooseVisual || !glXCreateContext || !glXMakeCurrent) return 0;

    __nexa_g3.dpy = XOpenDisplay(nullptr);
    if (!__nexa_g3.dpy) return 0;

    // GLX_RGBA is 4, GLX_DOUBLEBUFFER is 5, GLX_DEPTH_SIZE is 12, None is 0.
    // Spelled as their numbers because <GL/glx.h> is exactly the kind of
    // development package this runtime is written to do without.
    int attribs[] = { 4, 5, 12, 24, 0 };
    XVisualInfo* vi = glXChooseVisual(__nexa_g3.dpy, DefaultScreen(__nexa_g3.dpy), attribs);
    if (!vi) return 0;

    Window root = RootWindow(__nexa_g3.dpy, vi->screen);
    XSetWindowAttributes swa;
    std::memset(&swa, 0, sizeof(swa));
    swa.colormap = XCreateColormap(__nexa_g3.dpy, root, vi->visual, AllocNone);
    // Without asking, none of these ever arrive: the event mask is the
    // subscription, the way DragAcceptFiles is on Windows.
    swa.event_mask = StructureNotifyMask | ExposureMask |
                     KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask;
    __nexa_g3.win = XCreateWindow(__nexa_g3.dpy, root, 0, 0, (unsigned)w, (unsigned)h, 0,
        vi->depth, InputOutput, vi->visual, CWColormap | CWEventMask, &swa);
    if (!__nexa_g3.win) return 0;

    XStoreName(__nexa_g3.dpy, __nexa_g3.win, title.c_str());
    // Without this the window manager's close button kills the connection
    // instead of telling the program, and the process dies mid-frame.
    __nexa_g3.wm_delete = XInternAtom(__nexa_g3.dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(__nexa_g3.dpy, __nexa_g3.win, &__nexa_g3.wm_delete, 1);
    XMapWindow(__nexa_g3.dpy, __nexa_g3.win);

    __nexa_g3.ctx = glXCreateContext(__nexa_g3.dpy, vi, nullptr, 1);
    if (!__nexa_g3.ctx) return 0;
    if (!glXMakeCurrent(__nexa_g3.dpy, __nexa_g3.win, __nexa_g3.ctx)) return 0;
    if (__nexa_g3.requested == "opengl 3.3" && __nexa_g3_linux_core(vi)) {
        __nexa_g3.core33 = 1;
        __nexa_g3.ctx_gen++;
    }
    return 1;
}

static void __nexa_g3_platform_poll(void) {
    if (!__nexa_g3.dpy) return;
    while (XPending(__nexa_g3.dpy)) {
        XEvent ev;
        XNextEvent(__nexa_g3.dpy, &ev);
        if (ev.type == ConfigureNotify) {
            __nexa_g3.w = ev.xconfigure.width;
            __nexa_g3.h = ev.xconfigure.height;
        } else if (ev.type == ButtonPress) {
            // X11 has no wheel: it reports one as a button press. 4 and 5
            // are up and down, 6 and 7 are left and right.
            unsigned int b = ev.xbutton.button;
            if (b == 4) __nexa_g3.wheel_y += 1;
            else if (b == 5) __nexa_g3.wheel_y -= 1;
            else if (b == 6) __nexa_g3.wheel_x -= 1;
            else if (b == 7) __nexa_g3.wheel_x += 1;
        } else if (ev.type == KeyPress && __nexa_g3_focused()) {
            char buf[32];
            KeySym ks = 0;
            int n = XLookupString(&ev.xkey, buf, (int)sizeof(buf), &ks, nullptr);
            for (int i = 0; i < n; i++) {
                unsigned char c = (unsigned char)buf[i];
                if (c >= 32 && c != 127 && __nexa_g3.typed.size() < 1024) {
                    __nexa_g3.typed.push_back((char)c);
                }
            }
        } else if (ev.type == ClientMessage) {
            if ((Atom)ev.xclient.data.l[0] == __nexa_g3.wm_delete) __nexa_g3.closed = 1;
        } else if (ev.type == DestroyNotify) {
            __nexa_g3.closed = 1;
        }
    }
}

static void __nexa_g3_platform_swap(void) {
    __nexa_pfn_glXSwapBuffers glXSwapBuffers = (__nexa_pfn_glXSwapBuffers)__nexa_g3_sym("glXSwapBuffers");
    if (glXSwapBuffers && __nexa_g3.dpy && __nexa_g3.win) glXSwapBuffers(__nexa_g3.dpy, __nexa_g3.win);
}

// Three extensions do this, depending on the driver; only one the server
// actually lists is called, since glXGetProcAddress answers for any name.
static void __nexa_g3_platform_vsync(int on) {
    if (!__nexa_g3.dpy || !__nexa_g3.win) return;
    typedef const char* (*__nexa_pfn_glXQueryExtensionsString)(Display*, int);
    typedef void* (*__nexa_pfn_glXGetProcAddressARB)(const unsigned char*);
    __nexa_pfn_glXQueryExtensionsString qes =
        (__nexa_pfn_glXQueryExtensionsString)__nexa_g3_sym("glXQueryExtensionsString");
    __nexa_pfn_glXGetProcAddressARB gpa = (__nexa_pfn_glXGetProcAddressARB)__nexa_g3_sym("glXGetProcAddressARB");
    const char* ext = qes ? qes(__nexa_g3.dpy, DefaultScreen(__nexa_g3.dpy)) : nullptr;
    if (!ext) return;
    auto has = [&](const char* name) {
        const size_t n = std::strlen(name);
        for (const char* p = std::strstr(ext, name); p; p = std::strstr(p + 1, name)) {
            if ((p == ext || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0')) return true;
        }
        return false;
    };
    auto get = [&](const char* name) -> void* {
        void* f = gpa ? gpa((const unsigned char*)name) : nullptr;
        return f ? f : __nexa_g3_sym(name);
    };
    if (has("GLX_EXT_swap_control")) {
        typedef void (*__nexa_pfn_glXSwapIntervalEXT)(Display*, unsigned long, int);
        if (void* f = get("glXSwapIntervalEXT")) {
            ((__nexa_pfn_glXSwapIntervalEXT)f)(__nexa_g3.dpy, (unsigned long)__nexa_g3.win, on ? 1 : 0);
            return;
        }
    }
    if (has("GLX_MESA_swap_control")) {
        typedef int (*__nexa_pfn_glXSwapIntervalMESA)(unsigned int);
        if (void* f = get("glXSwapIntervalMESA")) { ((__nexa_pfn_glXSwapIntervalMESA)f)(on ? 1u : 0u); return; }
    }
    // SGI's cannot switch it off, only on.
    if (on && has("GLX_SGI_swap_control")) {
        typedef int (*__nexa_pfn_glXSwapIntervalSGI)(int);
        if (void* f = get("glXSwapIntervalSGI")) ((__nexa_pfn_glXSwapIntervalSGI)f)(1);
    }
}

static void __nexa_g3_platform_close(void) {
    __nexa_pfn_glXMakeCurrent    glXMakeCurrent    = (__nexa_pfn_glXMakeCurrent)__nexa_g3_sym("glXMakeCurrent");
    __nexa_pfn_glXDestroyContext glXDestroyContext = (__nexa_pfn_glXDestroyContext)__nexa_g3_sym("glXDestroyContext");
    if (__nexa_g3.dpy) {
        if (glXMakeCurrent) glXMakeCurrent(__nexa_g3.dpy, 0, nullptr);
        if (glXDestroyContext && __nexa_g3.ctx) glXDestroyContext(__nexa_g3.dpy, __nexa_g3.ctx);
        if (__nexa_g3.win) XDestroyWindow(__nexa_g3.dpy, __nexa_g3.win);
        XCloseDisplay(__nexa_g3.dpy);
    }
    __nexa_g3.ctx = nullptr;
    __nexa_g3.win = 0;
    __nexa_g3.dpy = nullptr;
}

// --- everywhere else --------------------------------------------------------
//
// Windows, macOS, Linux and the browser all have a backend above. Anything
// else -- a BSD without X11, a WASI build, a platform nobody has tried --
// gets this, where gfx3d.open answers 0 and the rest of the module does
// nothing: exactly what every gfx call does before the first gfx.open.

#else

static int  __nexa_g3_platform_open(const std::string& title, int w, int h) {
    (void)title; (void)w; (void)h;
    return 0;
}
static void __nexa_g3_platform_poll(void) {}
static void __nexa_g3_platform_swap(void) {}
static void __nexa_g3_platform_vsync(int) {}
static void __nexa_g3_platform_close(void) {}


#endif


// --- input ------------------------------------------------------------------
//
// The same names std/gfx uses, answering the same questions, so that what a
// program knows about input in two dimensions is true in three. What differs
// is only what a coordinate means: gfx.mouse_x is a framebuffer pixel, because
// gfx has a framebuffer and scales it up; gfx3d has neither, so gfx3d.mouse_x
// is a window pixel. The top-left is 0,0 either way.
//
// This is gfx's design rather than gfx's code. The two modules keep separate
// window state -- gfx's reader reaches into __nexa_g for an X11 display and a
// browser key table -- so sharing the implementation would mean parameterising
// all of it over both. What IS shared is the part a program can see: every
// name below is a name gfx accepts, with the same aliases.
//
// Reading is gated on focus, exactly as gfx gates it: input that arrives while
// the window is not focused is dropped rather than saved up to arrive the
// moment it is.
//
// Two platforms answer "is this key down" on the spot -- GetAsyncKeyState on
// Windows, XQueryKeymap on X11 -- and two keep a table their event handlers
// write, because a browser has no such question to ask and macOS's own answer
// is session-wide rather than window-scoped.

static int __nexa_g3_focused(void) {
#if defined(_WIN32)
    return (__nexa_g3.hwnd && GetForegroundWindow() == __nexa_g3.hwnd) ? 1 : 0;
#elif defined(NEXA_WASM)
    // A browser has no "is my canvas focused" call; the page is what it
    // tracks, and a Nexa program is one canvas on one page.
    return EM_ASM_INT({ return document.hasFocus() ? 1 : 0; });
#elif defined(__APPLE__)
    return (__nexa_g3_nswin && [__nexa_g3_nswin isKeyWindow]) ? 1 : 0;
#elif defined(__linux__)
    if (!__nexa_g3.dpy) return 0;
    Window f = 0;
    int revert = 0;
    XGetInputFocus(__nexa_g3.dpy, &f, &revert);
    return (f == __nexa_g3.win) ? 1 : 0;
#else
    return 0;
#endif
}

static int __nexa_g3_key_down(const std::string& name) {
    if (name.empty() || !__nexa_g3.ready) return 0;
    if (!__nexa_g3_focused()) return 0;
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (s == "return") s = "enter";
    if (s == "control") s = "ctrl";
    if (s == "bksp") s = "backspace";
    if (s == "del") s = "delete";

#if defined(_WIN32)
    auto k = [](int code) -> int { return (GetAsyncKeyState(code) & 0x8000) ? 1 : 0; };
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return k((int)c);
        if (c >= 'a' && c <= 'z') return k((int)(c - 'a' + 'A'));
    }
    if (s == "escape") return k(VK_ESCAPE);
    if (s == "space") return k(VK_SPACE);
    if (s == "enter") return k(VK_RETURN);
    if (s == "up") return k(VK_UP);
    if (s == "down") return k(VK_DOWN);
    if (s == "left") return k(VK_LEFT);
    if (s == "right") return k(VK_RIGHT);
    if (s == "shift") return k(VK_SHIFT);
    if (s == "ctrl") return k(VK_CONTROL);
    if (s == "alt") return k(VK_MENU);
    if (s == "tab") return k(VK_TAB);
    if (s == "backspace") return k(VK_BACK);
    if (s == "delete") return k(VK_DELETE);
    if (s == "f11") return k(VK_F11);

#elif defined(NEXA_WASM)
    // Browser keyCode values, which is what the listeners record.
    auto k = [](int code) -> int {
        return (code >= 0 && code < 512 && __nexa_g3_wkeys[code]) ? 1 : 0;
    };
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return k(48 + (c - '0'));
        if (c >= 'a' && c <= 'z') return k(65 + (c - 'a'));
    }
    if (s == "escape") return k(27);
    if (s == "space") return k(32);
    if (s == "enter") return k(13);
    if (s == "up") return k(38);
    if (s == "down") return k(40);
    if (s == "left") return k(37);
    if (s == "right") return k(39);
    if (s == "shift") return k(16);
    if (s == "ctrl") return k(17);
    if (s == "alt") return k(18);
    if (s == "tab") return k(9);
    if (s == "backspace") return k(8);
    if (s == "delete") return k(46);
    if (s == "f11") return k(122);

#elif defined(__APPLE__)
    // macOS virtual keycodes are positional; these are the ANSI layout's. The
    // table is written by the key events this window's own poll drains, which
    // is why CoreGraphics is not needed here: CGEventSourceKeyState would
    // answer for the whole session rather than for this window, and would pull
    // in a framework to do it.
    auto k = [](int code) -> int {
        return (code >= 0 && code < 256 && __nexa_g3_mkeys[code]) ? 1 : 0;
    };
    static const int letters[26] = {
        0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46,
        45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6
    };
    static const int digits[10] = {29, 18, 19, 20, 21, 23, 22, 26, 28, 25};
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return k(digits[c - '0']);
        if (c >= 'a' && c <= 'z') return k(letters[c - 'a']);
    }
    if (s == "escape") return k(53);
    if (s == "space") return k(49);
    if (s == "enter") return k(36);
    if (s == "up") return k(126);
    if (s == "down") return k(125);
    if (s == "left") return k(123);
    if (s == "right") return k(124);
    if (s == "shift") return (k(56) || k(60)) ? 1 : 0;
    if (s == "ctrl") return (k(59) || k(62)) ? 1 : 0;
    if (s == "alt") return (k(58) || k(61)) ? 1 : 0;
    if (s == "tab") return k(48);
    if (s == "backspace") return k(51);
    if (s == "delete") return k(117);
    if (s == "f11") return k(103);

#elif defined(__linux__)
    if (!__nexa_g3.dpy) return 0;
    char km[32];
    XQueryKeymap(__nexa_g3.dpy, km);
    auto held = [&](KeySym sym) -> int {
        KeyCode kc = XKeysymToKeycode(__nexa_g3.dpy, sym);
        if (!kc) return 0;
        return (km[kc >> 3] & (1 << (kc & 7))) ? 1 : 0;
    };
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return held((KeySym)c);
        if (c >= 'a' && c <= 'z') return (held((KeySym)c) || held((KeySym)(c - 'a' + 'A'))) ? 1 : 0;
    }
    if (s == "escape") return held(XK_Escape);
    if (s == "space") return held(XK_space);
    if (s == "enter") return held(XK_Return);
    if (s == "up") return held(XK_Up);
    if (s == "down") return held(XK_Down);
    if (s == "left") return held(XK_Left);
    if (s == "right") return held(XK_Right);
    if (s == "shift") return (held(XK_Shift_L) || held(XK_Shift_R)) ? 1 : 0;
    if (s == "ctrl") return (held(XK_Control_L) || held(XK_Control_R)) ? 1 : 0;
    if (s == "alt") return (held(XK_Alt_L) || held(XK_Alt_R)) ? 1 : 0;
    if (s == "tab") return held(XK_Tab);
    if (s == "backspace") return held(XK_BackSpace);
    if (s == "delete") return held(XK_Delete);
    if (s == "f11") return held(XK_F11);
#endif
    return 0;
}

// Every name an edge can be asked about. gfx3d.key() needs no table -- it
// forwards a name straight to the backend -- but pressed() and released() ask
// "did this change since the last poll", and a change needs a row to compare
// against, which needs a fixed set of names to be a row of.
static const char* const __nexa_g3_key_names[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
    "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z",
    "escape", "space", "enter", "up", "down", "left", "right",
    "shift", "ctrl", "alt", "tab", "backspace", "delete", "f11"
};
#define NEXA_G3_NKEYS ((int)(sizeof(__nexa_g3_key_names) / sizeof(__nexa_g3_key_names[0])))

static int __nexa_g3_key_slot(const std::string& name) {
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (s == "return") s = "enter";
    if (s == "control") s = "ctrl";
    if (s == "bksp") s = "backspace";
    if (s == "del") s = "delete";
    for (int i = 0; i < NEXA_G3_NKEYS; i++) {
        if (s == __nexa_g3_key_names[i]) return i;
    }
    return -1;
}

static void __nexa_g3_key_snapshot(void) {
    for (int i = 0; i < NEXA_G3_NKEYS; i++) {
        __nexa_g3.k_prev[i] = __nexa_g3.k_now[i];
        __nexa_g3.k_now[i] = (unsigned char)__nexa_g3_key_down(__nexa_g3_key_names[i]);
    }
}

// The mouse-button names gfx answers to. A name none of them recognises is 0
// rather than an error, which is gfx's rule too.
static int __nexa_g3_mouse_index(const std::string& name) {
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (s == "left" || s == "l" || s == "lmb") return 0;
    if (s == "right" || s == "r" || s == "rmb") return 1;
    if (s == "middle" || s == "m" || s == "mmb") return 2;
    return -1;
}

// Where the cursor is, in window pixels, and which buttons are down. Both are
// asked of the backend rather than tracked, wherever the backend can answer.
static void __nexa_g3_read_mouse(void) {
    if (!__nexa_g3.ready) return;
#if defined(_WIN32)
    POINT p;
    if (GetCursorPos(&p) && ScreenToClient(__nexa_g3.hwnd, &p)) {
        __nexa_g3.mx = p.x;
        __nexa_g3.my = p.y;
    }
#elif defined(__linux__) && !defined(NEXA_WASM)
    if (!__nexa_g3.dpy) return;
    Window root = 0, child = 0;
    int rx = 0, ry = 0, wx = 0, wy = 0;
    unsigned int mask = 0;
    if (XQueryPointer(__nexa_g3.dpy, __nexa_g3.win, &root, &child, &rx, &ry, &wx, &wy, &mask)) {
        __nexa_g3.mx = wx;
        __nexa_g3.my = wy;
        __nexa_g3.mb[0] = (mask & Button1Mask) ? 1 : 0;
        __nexa_g3.mb[1] = (mask & Button3Mask) ? 1 : 0;
        __nexa_g3.mb[2] = (mask & Button2Mask) ? 1 : 0;
    }
#elif defined(__APPLE__) && !defined(NEXA_WASM)
    if (!__nexa_g3_nswin || !__nexa_g3_nsview) return;
    NSPoint p = [__nexa_g3_nswin mouseLocationOutsideOfEventStream];
    NSPoint v = [__nexa_g3_nsview convertPoint:p fromView:nil];
    NSRect b = [__nexa_g3_nsview bounds];
    // Cocoa's origin is bottom-left and every other backend's is top-left.
    __nexa_g3.mx = (int)v.x;
    __nexa_g3.my = (int)(b.size.height - v.y);
    NSUInteger held = [NSEvent pressedMouseButtons];
    __nexa_g3.mb[0] = (held & (1 << 0)) ? 1 : 0;
    __nexa_g3.mb[1] = (held & (1 << 1)) ? 1 : 0;
    __nexa_g3.mb[2] = (held & (1 << 2)) ? 1 : 0;
#endif
    // Windows reads its buttons where it reads its keys, and wasm has them
    // from the listeners; neither needs a line here.
#if defined(_WIN32)
    __nexa_g3.mb[0] = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? 1 : 0;
    __nexa_g3.mb[1] = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 1 : 0;
    __nexa_g3.mb[2] = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) ? 1 : 0;
#endif
}



// --- shading ----------------------------------------------------------------
//
// There is no gfx3d.light, and these shapes still have to be shape-shaped. A
// cube can fake it -- six flat faces, six constants, which is what this module
// did until now -- but that trick has nowhere to go on a sphere, where the
// surface turns continuously and a single colour comes out as a circle.
//
// So brightness is computed from the surface direction against one fixed
// direction that never moves and is not a light a program can place. It is the
// smallest thing that makes a curved shape read as curved, and it costs
// nothing at all to draw: the batch already carries a colour per vertex, and
// both backends interpolate that across a triangle -- glColor3ub under the
// fixed-function pipeline, a `varying vec3` in the WebGL shader. Shading a
// vertex is therefore just picking its colour.
//
// Which is also why curved shapes here are smooth and flat ones are faceted,
// from one mechanism: a sphere hands each vertex the direction it really
// points and the interpolation does the rest, while a box hands all three
// vertices of a face the face's own direction, so the face stays flat and its
// edges stay sharp.

// The light. These were constants until a program could place one, which is
// why every gfx3d scene ever written was lit from exactly the same corner.
// The direction is kept unit length so the dot product below is a cosine,
// and it lives in WORLD space: a shape turned by gfx3d.rotate turns into and
// out of the light, rather than carrying its own lighting around with it.
static float __nexa_g3_lx = -0.400f;
static float __nexa_g3_ly =  0.821f;
static float __nexa_g3_lz =  0.408f;
static float __nexa_g3_lr = 1.0f, __nexa_g3_lg = 1.0f, __nexa_g3_lb = 1.0f;
static float __nexa_g3_ambient = 0.34f;

// How lit a surface pointing this way is, per channel, from the ambient
// floor to full. Three numbers rather than one because a light has a colour:
// only the part that depends on the surface facing the light is tinted, so
// a shadowed face keeps the colour it was given rather than being stained by
// a lamp that is not reaching it.
//
// With a white light this is exactly what it always was, which is the point:
// a program that never mentions the light sees no change.
static void __nexa_g3_shade_rgb(float nx, float ny, float nz,
                                float* kr, float* kg, float* kb) {
    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (len < 1e-8f) { *kr = 1.0f; *kg = 1.0f; *kb = 1.0f; return; }
    float d = (nx * __nexa_g3_lx + ny * __nexa_g3_ly + nz * __nexa_g3_lz) / len;
    // A two-sided shape is lit from either face; a solid one has its back
    // faces culled before they are ever seen, so the clamp costs it nothing.
    if (__nexa_g3_two_sided) { if (d < 0.0f) d = -d; }
    else if (d < 0.0f) d = 0.0f;
    const float a = __nexa_g3_ambient;
    const float lit = (1.0f - a) * d;
    *kr = a + lit * __nexa_g3_lr;
    *kg = a + lit * __nexa_g3_lg;
    *kb = a + lit * __nexa_g3_lb;
}

// --- cached meshes ----------------------------------------------------------
//
// A sphere, a box or a model has the same shape every frame; only where it is,
// how big and how it is lit change. So its triangles are built once, in its
// own space, and drawn with one matrix and one call. The colour of each corner
// still comes from __nexa_g3_shade_rgb -- the same light, the same numbers --
// but only when something it depends on changes: the colour asked for, the
// light, the ambient level, or the turn gfx3d.rotate gives the normals. A
// scene that is not re-lit costs nothing per vertex on the CPU.
struct __nexa_G3Mesh {
    std::vector<float> pos;  // x, y, z a corner, in the shape's own space
    std::vector<float> nrm;  // its unit normal (0, 0, 0 where there is none)
    std::vector<float> uv;   // s, t a corner, for gfx3d.use; t = 0 is the image's top
    int two_sided = 0;
    struct Lit {
        float key[28];
        std::vector<float> col;  // r, g, b a corner, 0..1
        unsigned used = 0;
        unsigned gl_col = 0;     // WebGL / 3.3: col, uploaded; stale when col is redone
        int gl_stale = 1;
        unsigned gl_gen = 0;     // ctx_gen this buffer was uploaded for
    };
    Lit lit[4];              // a few colours of one shape, e.g. red and blue balls
    int n_lit = 0;
    unsigned clock = 0;
    unsigned gl_pos = 0;     // WebGL / 3.3: pos, uploaded once
    unsigned gl_uv = 0;      // WebGL / 3.3: uv, the same
    unsigned gl_gen = 0;
};

// While a mesh is being built, the shape code below writes its corners here
// instead of lighting and sending them, each with the texture coordinate the
// shape set just before it.
static __nexa_G3Mesh* __nexa_g3_capture = nullptr;
static float __nexa_g3_cap_s = 0.0f, __nexa_g3_cap_t = 0.0f;

// One vertex, shaded by the direction the surface points THERE. Curved
// surfaces pass the true normal at the point and come out smooth.
static void __nexa_g3_vert_n(float x, float y, float z,
                             float nx, float ny, float nz,
                             float r, float g, float b) {
    if (__nexa_g3_capture) {
        __nexa_G3Mesh& m = *__nexa_g3_capture;
        m.pos.push_back(x); m.pos.push_back(y); m.pos.push_back(z);
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len < 1e-8f) len = 0.0f; else len = 1.0f / len;
        m.nrm.push_back(nx * len); m.nrm.push_back(ny * len); m.nrm.push_back(nz * len);
        m.uv.push_back(__nexa_g3_cap_s); m.uv.push_back(__nexa_g3_cap_t);
        return;
    }
    // The position is transformed inside batch_vert; the normal has to be
    // turned here, before it decides how lit this corner is. Scaling is
    // uniform, so the length it picks up washes out in the normalise.
    __nexa_g3_xf_dir(&nx, &ny, &nz);
    float kr, kg, kb;
    __nexa_g3_shade_rgb(nx, ny, nz, &kr, &kg, &kb);
    __nexa_g3_batch_vert(x, y, z, r * kr, g * kg, b * kb);
}

// One flat triangle: the normal is the face's own, so all three corners get
// the same brightness and the edge to the next face stays visible.
static void __nexa_g3_face(float ax, float ay, float az,
                           float bx, float by, float bz,
                           float cx, float cy, float cz,
                           float r, float g, float b) {
    float ux = bx - ax, uy = by - ay, uz = bz - az;
    float vx = cx - ax, vy = cy - ay, vz = cz - az;
    float nx = uy * vz - uz * vy;
    float ny = uz * vx - ux * vz;
    float nz = ux * vy - uy * vx;
    // Worked out from the corners as written, so it is turned the same way
    // they are about to be.
    __nexa_g3_xf_dir(&nx, &ny, &nz);
    float kr, kg, kb;
    __nexa_g3_shade_rgb(nx, ny, nz, &kr, &kg, &kb);
    __nexa_g3_batch_vert(ax, ay, az, r * kr, g * kg, b * kb);
    __nexa_g3_batch_vert(bx, by, bz, r * kr, g * kg, b * kb);
    __nexa_g3_batch_vert(cx, cy, cz, r * kr, g * kg, b * kb);
}

// --- shape geometry ---------------------------------------------------------
//
// How round a round thing is. Every curved shape below is this many segments
// around its axis, and half as many rings along it, which is the trade a
// module with no level of detail has to pick once.
#define NEXA_G3_SEG 24

// The angles every curved shape is cut at never change, so their sines and
// cosines are worked out once, from the same expressions the shapes used to
// evaluate for every segment of every shape of every frame: around the axis
// (SEG + 1 entries, so i + 1 needs no wrap) and up a hemisphere (rings + 1).
struct __nexa_G3Trig {
    float ca[NEXA_G3_SEG + 1], sa[NEXA_G3_SEG + 1];
    float ct[NEXA_G3_SEG / 2 + 1], st[NEXA_G3_SEG / 2 + 1];
    __nexa_G3Trig() {
        const float twopi = 6.28318530717958647692f;
        const float halfpi = 1.57079632679489661923f;
        for (int i = 0; i <= NEXA_G3_SEG; i++) {
            float a = twopi * (float)i / (float)NEXA_G3_SEG;
            ca[i] = std::cos(a);
            sa[i] = std::sin(a);
        }
        const int rings = NEXA_G3_SEG / 2;
        for (int j = 0; j <= rings; j++) {
            float t = halfpi * (float)j / (float)rings;
            ct[j] = std::cos(t);
            st[j] = std::sin(t);
        }
    }
};
static const __nexa_G3Trig __nexa_g3_trig;

// Two unit vectors perpendicular to d and to each other. Any pair will do --
// a surface of revolution has no preferred seam -- so this takes the axis
// least aligned with d and works from there, which avoids the degenerate case
// of crossing d with something parallel to it.
static void __nexa_g3_basis(const float* d, float* u, float* v) {
    float ax = std::fabs(d[0]), ay = std::fabs(d[1]), az = std::fabs(d[2]);
    float t[3] = {0.0f, 0.0f, 0.0f};
    if (ax <= ay && ax <= az) t[0] = 1.0f;
    else if (ay <= az) t[1] = 1.0f;
    else t[2] = 1.0f;
    u[0] = t[1] * d[2] - t[2] * d[1];
    u[1] = t[2] * d[0] - t[0] * d[2];
    u[2] = t[0] * d[1] - t[1] * d[0];
    float ul = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (ul < 1e-8f) ul = 1.0f;
    u[0] /= ul; u[1] /= ul; u[2] /= ul;
    v[0] = d[1] * u[2] - d[2] * u[1];
    v[1] = d[2] * u[0] - d[0] * u[2];
    v[2] = d[0] * u[1] - d[1] * u[0];
}

// The axis from a to b, as a unit vector and a length. A zero-length axis has
// no direction to pick, so +Y stands in and the caller draws something
// degenerate rather than nothing -- the same spirit as gfx.fill_circle with a
// radius of 0 drawing one pixel.
static float __nexa_g3_axis(const float* a, const float* b, float* d) {
    d[0] = b[0] - a[0]; d[1] = b[1] - a[1]; d[2] = b[2] - a[2];
    float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 1e-8f) { d[0] = 0.0f; d[1] = 1.0f; d[2] = 0.0f; return 0.0f; }
    d[0] /= len; d[1] /= len; d[2] /= len;
    return len;
}

// One band of a surface of revolution, between two rings that share an axis.
// Each ring has its own centre and radius, so this one function is the side of
// a cylinder (equal radii), of a cone (one of them zero) and every slice of a
// sphere or a capsule cap (both varying).
//
// The normal at a vertex leans along the axis by however fast the radius is
// changing, which is what keeps a cone's side lit like a cone rather than like
// a cylinder that happens to be pointy.
//
// For a texture the band is unrolled: s runs round the ring from s0, one way or
// the other, and t goes from t0 at the first ring to t1 at the second.
static void __nexa_g3_band(const float* c0, float r0, const float* c1, float r1,
                           const float* u, const float* v, const float* d,
                           float nlean0, float nlean1,
                           float r, float g, float b,
                           float t0 = 1.0f, float t1 = 0.0f,
                           float s0 = 0.0f, float sdir = 1.0f) {
    const __nexa_G3Trig& T = __nexa_g3_trig;
    const float ds = sdir / (float)NEXA_G3_SEG;
    for (int i = 0; i < NEXA_G3_SEG; i++) {
        const float sa = s0 + ds * (float)i, sb = sa + ds;
        float ca0 = T.ca[i], sa0 = T.sa[i];
        float ca1 = T.ca[i + 1], sa1 = T.sa[i + 1];

        float ra0[3] = {u[0] * ca0 + v[0] * sa0, u[1] * ca0 + v[1] * sa0, u[2] * ca0 + v[2] * sa0};
        float ra1[3] = {u[0] * ca1 + v[0] * sa1, u[1] * ca1 + v[1] * sa1, u[2] * ca1 + v[2] * sa1};

        float p00[3] = {c0[0] + ra0[0] * r0, c0[1] + ra0[1] * r0, c0[2] + ra0[2] * r0};
        float p01[3] = {c0[0] + ra1[0] * r0, c0[1] + ra1[1] * r0, c0[2] + ra1[2] * r0};
        float p10[3] = {c1[0] + ra0[0] * r1, c1[1] + ra0[1] * r1, c1[2] + ra0[2] * r1};
        float p11[3] = {c1[0] + ra1[0] * r1, c1[1] + ra1[1] * r1, c1[2] + ra1[2] * r1};

        float n00[3] = {ra0[0] + d[0] * nlean0, ra0[1] + d[1] * nlean0, ra0[2] + d[2] * nlean0};
        float n01[3] = {ra1[0] + d[0] * nlean0, ra1[1] + d[1] * nlean0, ra1[2] + d[2] * nlean0};
        float n10[3] = {ra0[0] + d[0] * nlean1, ra0[1] + d[1] * nlean1, ra0[2] + d[2] * nlean1};
        float n11[3] = {ra1[0] + d[0] * nlean1, ra1[1] + d[1] * nlean1, ra1[2] + d[2] * nlean1};

        // Wound counter-clockwise seen from OUTSIDE, so back-face culling
        // keeps the outside and drops the inside, as it does for gfx3d.box.
        // With (u, v, d) right-handed, the order that faces outward is the
        // one that walks the ring backwards: ring0-angle0, ring1-angle1,
        // ring1-angle0. Taken the other way round every curved shape here is
        // built inside-out, and looks it -- a sphere shows the inside of its
        // own far wall through the near one.
        __nexa_g3_cap_s = sa; __nexa_g3_cap_t = t0;
        __nexa_g3_vert_n(p00[0], p00[1], p00[2], n00[0], n00[1], n00[2], r, g, b);
        __nexa_g3_cap_s = sb; __nexa_g3_cap_t = t1;
        __nexa_g3_vert_n(p11[0], p11[1], p11[2], n11[0], n11[1], n11[2], r, g, b);
        __nexa_g3_cap_s = sa; __nexa_g3_cap_t = t1;
        __nexa_g3_vert_n(p10[0], p10[1], p10[2], n10[0], n10[1], n10[2], r, g, b);

        __nexa_g3_cap_s = sa; __nexa_g3_cap_t = t0;
        __nexa_g3_vert_n(p00[0], p00[1], p00[2], n00[0], n00[1], n00[2], r, g, b);
        __nexa_g3_cap_s = sb; __nexa_g3_cap_t = t0;
        __nexa_g3_vert_n(p01[0], p01[1], p01[2], n01[0], n01[1], n01[2], r, g, b);
        __nexa_g3_cap_s = sb; __nexa_g3_cap_t = t1;
        __nexa_g3_vert_n(p11[0], p11[1], p11[2], n11[0], n11[1], n11[2], r, g, b);
    }
}

// A flat disc closing off an axis, facing `sign` along it.
static void __nexa_g3_disc(const float* c, float rad,
                           const float* u, const float* v, const float* d, float sign,
                           float r, float g, float b) {
    const __nexa_G3Trig& T = __nexa_g3_trig;
    float n[3] = {d[0] * sign, d[1] * sign, d[2] * sign};
    for (int i = 0; i < NEXA_G3_SEG; i++) {
        float ca0 = T.ca[i], sa0 = T.sa[i];
        float ca1 = T.ca[i + 1], sa1 = T.sa[i + 1];
        float p0[3], p1[3];
        for (int k = 0; k < 3; k++) {
            p0[k] = c[k] + (u[k] * ca0 + v[k] * sa0) * rad;
            p1[k] = c[k] + (u[k] * ca1 + v[k] * sa1) * rad;
        }
        // The winding flips with the facing, so both ends of a cylinder are
        // outward-facing and neither is culled from outside. A texture lies
        // flat on the disc, its centre at the disc's centre.
        const float s0 = 0.5f + 0.5f * ca0, q0 = 0.5f - 0.5f * sa0;
        const float s1 = 0.5f + 0.5f * ca1, q1 = 0.5f - 0.5f * sa1;
        __nexa_g3_cap_s = 0.5f; __nexa_g3_cap_t = 0.5f;
        __nexa_g3_vert_n(c[0], c[1], c[2], n[0], n[1], n[2], r, g, b);
        if (sign > 0.0f) {
            __nexa_g3_cap_s = s0; __nexa_g3_cap_t = q0;
            __nexa_g3_vert_n(p0[0], p0[1], p0[2], n[0], n[1], n[2], r, g, b);
            __nexa_g3_cap_s = s1; __nexa_g3_cap_t = q1;
            __nexa_g3_vert_n(p1[0], p1[1], p1[2], n[0], n[1], n[2], r, g, b);
        } else {
            __nexa_g3_cap_s = s1; __nexa_g3_cap_t = q1;
            __nexa_g3_vert_n(p1[0], p1[1], p1[2], n[0], n[1], n[2], r, g, b);
            __nexa_g3_cap_s = s0; __nexa_g3_cap_t = q0;
            __nexa_g3_vert_n(p0[0], p0[1], p0[2], n[0], n[1], n[2], r, g, b);
        }
    }
}

// A hemisphere cap on the end of an axis, bulging along `sign`.
static void __nexa_g3_cap(const float* c, float rad,
                          const float* u, const float* v, const float* d, float sign,
                          float r, float g, float b) {
    const int rings = NEXA_G3_SEG / 2;
    const __nexa_G3Trig& T = __nexa_g3_trig;
    float dd[3] = {d[0] * sign, d[1] * sign, d[2] * sign};
    // (u, v, d) is right-handed, so (u, v, -d) is not: a cap bulging the
    // other way has to swap the two ring vectors to stay wound outward.
    // Without this the far hemisphere of every sphere and capsule is built
    // inside-out, which shows up as a gash around the equator where the two
    // halves disagree about which side they are.
    const float* cu = (sign > 0.0f) ? u : v;
    const float* cv = (sign > 0.0f) ? v : u;
    for (int j = 0; j < rings; j++) {
        float r0 = rad * T.ct[j], r1 = rad * T.ct[j + 1];
        float h0 = rad * T.st[j], h1 = rad * T.st[j + 1];
        float c0[3] = {c[0] + dd[0] * h0, c[1] + dd[1] * h0, c[2] + dd[2] * h0};
        float c1[3] = {c[0] + dd[0] * h1, c[1] + dd[1] * h1, c[2] + dd[2] * h1};
        // On a sphere the normal is the direction from the centre, which is
        // the ring direction leaned along the axis by tan of the latitude.
        float l0 = (r0 > 1e-6f) ? (h0 / r0) : 1e6f;
        float l1 = (r1 > 1e-6f) ? (h1 / r1) : 1e6f;
        // A texture wraps a sphere the way a world map does: t from 0 at the
        // top pole to 1 at the bottom, s once round. The swapped ring vectors
        // of the lower cap walk the ring the other way from a quarter turn
        // on, so s is walked back from there to meet the upper cap's seam.
        const float ta = 0.5f - sign * 0.5f * (float)j / (float)rings;
        const float tb = 0.5f - sign * 0.5f * (float)(j + 1) / (float)rings;
        __nexa_g3_band(c0, r0, c1, r1, cu, cv, dd, l0, l1, r, g, b, ta, tb,
                       (sign > 0.0f) ? 0.0f : 0.25f, (sign > 0.0f) ? 1.0f : -1.0f);
    }
}

// --- textures ---------------------------------------------------------------
//
// gfx3d.texture loads one; gfx3d.use(t) makes every cached shape after it wear
// it. Pixels are RGBA, row 0 the image's top, and a power of two on each side --
// resized so at load, because WebGL 1 repeats and mipmaps nothing else -- and
// kept after upload, since a window closed and opened again is a new context
// with none of the old one's textures in it.
struct __nexa_G3Tex {
    int w = 0, h = 0;
    std::vector<unsigned char> px;
    unsigned gl = 0;
    // Any pixel under half opacity: a cutout -- leaves, a fence, a sprite.
    // Its holes are not drawn, and a shape wearing it is drawn from both
    // sides, since the far side shows through them.
    int cutout = 0;
};
static std::vector<__nexa_G3Tex> __nexa_g3_texs;  // slot 0 is "none"
static std::vector<std::string> __nexa_g3_tex_paths;
static int __nexa_g3_tex_cur = 0;

static void __nexa_gfx3d_use(int id) {
    __nexa_g3_tex_cur = (id >= 1 && (size_t)id < __nexa_g3_texs.size() &&
                         !__nexa_g3_texs[(size_t)id].px.empty()) ? id : 0;
}

// The mip levels below a texture: each half the one above, each pixel the
// average of the four it covers, down to one pixel. Handed to `put` a level at
// a time, level 0 first.
template <class Put>
static void __nexa_g3_tex_levels(const __nexa_G3Tex& t, Put put) {
    std::vector<unsigned char> cur(t.px), next;
    int w = t.w, h = t.h;
    for (int level = 0;; level++) {
        put(level, w, h, cur.data());
        if (w == 1 && h == 1) break;
        const int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
        next.assign((size_t)nw * nh * 4, 0);
        for (int y = 0; y < nh; y++) {
            const int y0 = (h > 1) ? y * 2 : 0, y1 = (h > 1) ? y * 2 + 1 : 0;
            for (int x = 0; x < nw; x++) {
                const int x0 = (w > 1) ? x * 2 : 0, x1 = (w > 1) ? x * 2 + 1 : 0;
                for (int c = 0; c < 4; c++) {
                    int sum = cur[((size_t)y0 * w + x0) * 4 + c] + cur[((size_t)y0 * w + x1) * 4 + c] +
                              cur[((size_t)y1 * w + x0) * 4 + c] + cur[((size_t)y1 * w + x1) * 4 + c];
                    next[((size_t)y * nw + x) * 4 + c] = (unsigned char)((sum + 2) / 4);
                }
            }
        }
        cur.swap(next);
        w = nw;
        h = nh;
    }
}

// The GL name of the texture gfx3d.use chose, uploaded the first time it is
// drawn with; 0 if there is none or the context cannot take one. Defined with
// each backend below.
static unsigned __nexa_g3_tex_gl(void);

// Draws a cached mesh with one set of its corners' colours and one matrix, M,
// taking its own space to world space. Answers 0 where the backend cannot, and
// the shape is then drawn the way it always was. Defined with each backend below.
static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M);

// The colours of a mesh's corners for this colour, light and rotation, from a
// small cache: worked out again only when one of those has changed. nm, when
// there is one, turns the mesh's own normals into the shape's before the
// transform does: the rotation that lays a cylinder along its axis, and the
// inverse of the stretch that gives a cone its slope.
static __nexa_G3Mesh::Lit& __nexa_g3_mesh_colors(__nexa_G3Mesh& m, float r, float g, float b,
                                                 const float* nm) {
    float key[28] = {r, g, b, __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz,
                     __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb, __nexa_g3_ambient,
                     1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                     1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    if (nm) for (int i = 0; i < 9; i++) key[19 + i] = nm[i];
    if (!__nexa_g3.xf_id) {
        // Only the part of the transform that turns a normal decides the light.
        const float* x = __nexa_g3.xf;
        const float lin[9] = {x[0], x[1], x[2], x[4], x[5], x[6], x[8], x[9], x[10]};
        for (int i = 0; i < 9; i++) key[10 + i] = lin[i];
    }
    m.clock++;
    for (int i = 0; i < m.n_lit; i++) {
        if (std::memcmp(m.lit[i].key, key, sizeof(key)) == 0) {
            m.lit[i].used = m.clock;
            return m.lit[i];
        }
    }
    int slot = 0;
    if (m.n_lit < 4) {
        slot = m.n_lit++;
    } else {
        for (int i = 1; i < 4; i++) if (m.lit[i].used < m.lit[slot].used) slot = i;
    }
    __nexa_G3Mesh::Lit& L = m.lit[slot];
    std::memcpy(L.key, key, sizeof(key));
    L.used = m.clock;
    L.gl_stale = 1;
    const size_t n = m.nrm.size() / 3;
    L.col.resize(n * 3);
    const int saved = __nexa_g3_two_sided;
    __nexa_g3_two_sided = m.two_sided;
    for (size_t i = 0; i < n; i++) {
        float nx = m.nrm[i * 3], ny = m.nrm[i * 3 + 1], nz = m.nrm[i * 3 + 2];
        if (nm) {
            float px = nx, py = ny, pz = nz;
            nx = nm[0] * px + nm[3] * py + nm[6] * pz;
            ny = nm[1] * px + nm[4] * py + nm[7] * pz;
            nz = nm[2] * px + nm[5] * py + nm[8] * pz;
        }
        __nexa_g3_xf_dir(&nx, &ny, &nz);
        float kr, kg, kb;
        __nexa_g3_shade_rgb(nx, ny, nz, &kr, &kg, &kb);
        L.col[i * 3]     = (r * kr) * (1.0f / 255.0f);
        L.col[i * 3 + 1] = (g * kg) * (1.0f / 255.0f);
        L.col[i * 3 + 2] = (b * kb) * (1.0f / 255.0f);
    }
    __nexa_g3_two_sided = saved;
    return L;
}

// Draws m scaled by (sx, sy, sz) and moved to (tx, ty, tz), inside whatever
// gfx3d.translate / rotate / scale set up -- the order a vertex went through on
// the CPU. 1 if it was drawn this way; 0 means use the shape's own code.
static int __nexa_g3_mesh_draw(__nexa_G3Mesh& m, float r, float g, float b,
                               float tx, float ty, float tz, float sx, float sy, float sz) {
    if (m.pos.empty()) return 0;
    float ts[16] = {sx, 0.0f, 0.0f, 0.0f,
                    0.0f, sy, 0.0f, 0.0f,
                    0.0f, 0.0f, sz, 0.0f,
                    tx, ty, tz, 1.0f};
    float M[16];
    if (__nexa_g3.xf_id) std::memcpy(M, ts, sizeof(M));
    else __nexa_g3_mul4(M, __nexa_g3.xf, ts);
    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nullptr), M);
}

// The same, for a shape laid along an axis: the mesh's (u0, v0, d0) -- the
// frame __nexa_g3_basis gives +Y -- goes to (u, v, d) at `o`, stretched by sr
// across the axis and sd along it. The vertices land where the shape's own
// code would put them, and the normals turn with them.
static int __nexa_g3_mesh_draw_axis(__nexa_G3Mesh& m, float r, float g, float b,
                                    const float* o, const float* u, const float* v,
                                    const float* d, float sr, float sd) {
    if (m.pos.empty() || sr < 1e-6f || sd < 1e-6f) return 0;
    const float y[3] = {0.0f, 1.0f, 0.0f};
    float u0[3], v0[3];
    __nexa_g3_basis(y, u0, v0);
    // Column j of the frame is where local axis j goes: sr * (u u0[j] + v
    // v0[j]) + sd * d y[j]. The normals take the inverse stretch, scaled by sr
    // so that shapes of the same proportions share a cache entry.
    const float k = sr / sd;
    float L[16], nm[9];
    for (int j = 0; j < 3; j++) {
        for (int i = 0; i < 3; i++) {
            float across = u[i] * u0[j] + v[i] * v0[j];
            L[j * 4 + i] = sr * across + sd * d[i] * y[j];
            nm[j * 3 + i] = across + k * d[i] * y[j];
        }
        L[j * 4 + 3] = 0.0f;
    }
    L[12] = o[0]; L[13] = o[1]; L[14] = o[2]; L[15] = 1.0f;
    float M[16];
    if (__nexa_g3.xf_id) std::memcpy(M, L, sizeof(M));
    else __nexa_g3_mul4(M, __nexa_g3.xf, L);
    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nm), M);
}

// The unit sphere: radius 1 about the origin, built by the same caps a sphere
// has always been drawn with.
static __nexa_G3Mesh& __nexa_g3_sphere_mesh(void) {
    static __nexa_G3Mesh m;
    if (m.pos.empty()) {
        const float c[3] = {0.0f, 0.0f, 0.0f};
        float d[3] = {0.0f, 1.0f, 0.0f};
        float u[3], v[3];
        __nexa_g3_basis(d, u, v);
        __nexa_g3_capture = &m;
        __nexa_g3_cap(c, 1.0f, u, v, d,  1.0f, 0.0f, 0.0f, 0.0f);
        __nexa_g3_cap(c, 1.0f, u, v, d, -1.0f, 0.0f, 0.0f, 0.0f);
        __nexa_g3_capture = nullptr;
    }
    return m;
}

// The unit shapes laid along +Y from 0 to 1, radius 1, built by the same calls
// the shapes have always been drawn with. which: 0 a cylinder, 1 a cone, 2 a
// cylinder's side alone, 3 and 4 the hemispheres bulging up and down.
static __nexa_G3Mesh& __nexa_g3_axis_mesh(int which) {
    static __nexa_G3Mesh meshes[5];
    __nexa_G3Mesh& m = meshes[which];
    if (m.pos.empty()) {
        const float a[3] = {0.0f, 0.0f, 0.0f};
        const float b[3] = {0.0f, 1.0f, 0.0f};
        float d[3] = {0.0f, 1.0f, 0.0f};
        float u[3], v[3];
        __nexa_g3_basis(d, u, v);
        __nexa_g3_capture = &m;
        if (which == 0 || which == 2) __nexa_g3_band(a, 1.0f, b, 1.0f, u, v, d, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        if (which == 0) {
            __nexa_g3_disc(b, 1.0f, u, v, d,  1.0f, 0.0f, 0.0f, 0.0f);
            __nexa_g3_disc(a, 1.0f, u, v, d, -1.0f, 0.0f, 0.0f, 0.0f);
        }
        if (which == 1) {
            __nexa_g3_band(a, 1.0f, b, 0.0f, u, v, d, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f);
            __nexa_g3_disc(a, 1.0f, u, v, d, -1.0f, 0.0f, 0.0f, 0.0f);
        }
        if (which == 3) __nexa_g3_cap(a, 1.0f, u, v, d,  1.0f, 0.0f, 0.0f, 0.0f);
        if (which == 4) __nexa_g3_cap(a, 1.0f, u, v, d, -1.0f, 0.0f, 0.0f, 0.0f);
        __nexa_g3_capture = nullptr;
    }
    return m;
}

// The unit box: 1 on a side about the origin, a normal per face so its edges
// stay sharp. Scaled to w, h, d it keeps those normals, which are along the axes.
static __nexa_G3Mesh& __nexa_g3_box_mesh(void) {
    static __nexa_G3Mesh m;
    if (m.pos.empty()) {
        const float sx[8] = {-1, 1, 1, -1, -1, 1, 1, -1};
        const float sy[8] = {-1, -1, 1, 1, -1, -1, 1, 1};
        const float sz[8] = { 1, 1, 1,  1, -1, -1, -1, -1};
        static const int face[6][6] = {
            {0, 1, 2, 0, 2, 3}, {1, 5, 6, 1, 6, 2}, {5, 4, 7, 5, 7, 6},
            {4, 0, 3, 4, 3, 7}, {3, 2, 6, 3, 6, 7}, {4, 5, 1, 4, 1, 0},
        };
        for (int f = 0; f < 6; f++) {
            for (int t = 0; t < 2; t++) {
                const int* q = &face[f][t * 3];
                float a[3] = {sx[q[0]] * 0.5f, sy[q[0]] * 0.5f, sz[q[0]] * 0.5f};
                float b[3] = {sx[q[1]] * 0.5f, sy[q[1]] * 0.5f, sz[q[1]] * 0.5f};
                float c[3] = {sx[q[2]] * 0.5f, sy[q[2]] * 0.5f, sz[q[2]] * 0.5f};
                float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
                float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
                float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                nx /= len; ny /= len; nz /= len;
                const float* pts[3] = {a, b, c};
                // Each face shows the whole texture, corner 0 of its quad at
                // the image's bottom left.
                static const float qs[4] = {0.0f, 1.0f, 1.0f, 0.0f};
                static const float qt[4] = {1.0f, 1.0f, 0.0f, 0.0f};
                static const int qi[2][3] = {{0, 1, 2}, {0, 2, 3}};
                for (int k = 0; k < 3; k++) {
                    m.pos.push_back(pts[k][0]); m.pos.push_back(pts[k][1]); m.pos.push_back(pts[k][2]);
                    m.nrm.push_back(nx); m.nrm.push_back(ny); m.nrm.push_back(nz);
                    m.uv.push_back(qs[qi[t][k]]); m.uv.push_back(qt[qi[t][k]]);
                }
            }
        }
    }
    return m;
}

// --- OpenGL 3.3 -------------------------------------------------------------
//
// The desktop fixed-function submit, written out as a core-profile shader.
// The vertices are the batch and the cached meshes above; the colour is the
// lit colour already stored on them; a texture, when there is one, is
// multiplied through and a cutout drops fragments at half opacity. That is
// GL_MODULATE and GL_ALPHA_TEST from the 1.1 path, and nothing else.

#if !defined(NEXA_WASM)

static unsigned __nexa_g3_tex_gl(void);

struct __nexa_GL33 {
    __nexa_GLuint (NEXA_GLAPI *CreateShader)(__nexa_GLenum);
    void (NEXA_GLAPI *ShaderSource)(__nexa_GLuint, __nexa_GLsizei, const __nexa_GLchar* const*, const __nexa_GLint*);
    void (NEXA_GLAPI *CompileShader)(__nexa_GLuint);
    void (NEXA_GLAPI *GetShaderiv)(__nexa_GLuint, __nexa_GLenum, __nexa_GLint*);
    void (NEXA_GLAPI *DeleteShader)(__nexa_GLuint);
    __nexa_GLuint (NEXA_GLAPI *CreateProgram)(void);
    void (NEXA_GLAPI *AttachShader)(__nexa_GLuint, __nexa_GLuint);
    void (NEXA_GLAPI *LinkProgram)(__nexa_GLuint);
    void (NEXA_GLAPI *GetProgramiv)(__nexa_GLuint, __nexa_GLenum, __nexa_GLint*);
    void (NEXA_GLAPI *UseProgram)(__nexa_GLuint);
    __nexa_GLint (NEXA_GLAPI *GetUniformLocation)(__nexa_GLuint, const __nexa_GLchar*);
)NEXA_GFX3D";
    // Asked for only by gfx3d.shader, which wants the driver's own words when
    // a custom shader will not build. Emitted with the two loader entries
    // below it, so a program drawing with the built-in shader has the struct
    // it always had.
    if (shader) s += R"NEXA_GFX3D(    void (NEXA_GLAPI *GetShaderInfoLog)(__nexa_GLuint, __nexa_GLsizei, __nexa_GLsizei*, __nexa_GLchar*);
    void (NEXA_GLAPI *GetProgramInfoLog)(__nexa_GLuint, __nexa_GLsizei, __nexa_GLsizei*, __nexa_GLchar*);
)NEXA_GFX3D";
    s += R"NEXA_GFX3D(    __nexa_GLint (NEXA_GLAPI *GetAttribLocation)(__nexa_GLuint, const __nexa_GLchar*);
    void (NEXA_GLAPI *UniformMatrix4fv)(__nexa_GLint, __nexa_GLsizei, __nexa_GLubyte, const __nexa_GLfloat*);
    void (NEXA_GLAPI *Uniform1i)(__nexa_GLint, __nexa_GLint);
    void (NEXA_GLAPI *Uniform1f)(__nexa_GLint, __nexa_GLfloat);
    void (NEXA_GLAPI *GenBuffers)(__nexa_GLsizei, __nexa_GLuint*);
    void (NEXA_GLAPI *BindBuffer)(__nexa_GLenum, __nexa_GLuint);
    void (NEXA_GLAPI *BufferData)(__nexa_GLenum, __nexa_GLsizeiptr, const void*, __nexa_GLenum);
    void (NEXA_GLAPI *EnableVertexAttribArray)(__nexa_GLuint);
    void (NEXA_GLAPI *DisableVertexAttribArray)(__nexa_GLuint);
    void (NEXA_GLAPI *VertexAttribPointer)(__nexa_GLuint, __nexa_GLint, __nexa_GLenum, __nexa_GLubyte, __nexa_GLsizei, const void*);
    void (NEXA_GLAPI *GenVertexArrays)(__nexa_GLsizei, __nexa_GLuint*);
    void (NEXA_GLAPI *BindVertexArray)(__nexa_GLuint);
};
static __nexa_GL33 __nexa_g33;

static __nexa_GLuint __nexa_g33_prog = 0;
static __nexa_GLuint __nexa_g33_vao = 0;
static __nexa_GLuint __nexa_g33_vbo = 0;
static __nexa_GLint __nexa_g33_u_mvp = -1;
static __nexa_GLint __nexa_g33_u_texon = -1;
static __nexa_GLint __nexa_g33_u_cut = -1;
static __nexa_GLint __nexa_g33_a_pos = -1;
static __nexa_GLint __nexa_g33_a_col = -1;
static __nexa_GLint __nexa_g33_a_uv = -1;
static __nexa_GLuint __nexa_g33_ov_prog = 0;
static __nexa_GLuint __nexa_g33_ov_vbo = 0;
static __nexa_GLint __nexa_g33_ov_a_pos = -1;
static __nexa_GLint __nexa_g33_ov_a_uv = -1;
static __nexa_GLint __nexa_g33_ov_u_swap = -1;

static void* __nexa_g3_glproc(const char* name) {
#if defined(_WIN32)
    typedef PROC (WINAPI *GPA)(LPCSTR);
    GPA gpa = (GPA)__nexa_g3_sym("wglGetProcAddress");
    if (gpa) {
        PROC p = gpa(name);
        INT_PTR v = (INT_PTR)p;
        if (p && v != 1 && v != 2 && v != 3 && v != -1) return (void*)p;
    }
    return __nexa_g3_sym(name);
#elif defined(__APPLE__)
    return __nexa_g3_sym(name);
#elif defined(__linux__)
    typedef void* (*GPA)(const unsigned char*);
    GPA gpa = (GPA)__nexa_g3_sym("glXGetProcAddressARB");
    if (!gpa) gpa = (GPA)__nexa_g3_sym("glXGetProcAddress");
    if (gpa) return gpa((const unsigned char*)name);
    return __nexa_g3_sym(name);
#else
    (void)name;
    return nullptr;
#endif
}

static const char* __nexa_g33_vs =
    "#version 330 core\n"
    "in vec3 aPos;\n"
    "in vec3 aCol;\n"
    "in vec2 aUV;\n"
    "uniform mat4 uMVP;\n"
    "out vec3 vCol;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "  vCol = aCol;\n"
    "  vUV = aUV;\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "}\n";

static const char* __nexa_g33_fs =
    "#version 330 core\n"
    "uniform sampler2D uTex;\n"
    "uniform float uTexOn;\n"
    "uniform float uCut;\n"
    "in vec3 vCol;\n"
    "in vec2 vUV;\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "  vec3 c = vCol;\n"
    "  if (uTexOn > 0.5) {\n"
    "    vec4 t = texture(uTex, vUV);\n"
    "    if (uCut > 0.5 && t.a <= 0.5) discard;\n"
    "    c *= t.rgb;\n"
    "  }\n"
    "  fragColor = vec4(c, 1.0);\n"
    "}\n";

static const char* __nexa_g33_ov_vs =
    "#version 330 core\n"
    "in vec2 aPos;\n"
    "in vec2 aUV;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "  vUV = aUV;\n"
    "  gl_Position = vec4(aPos, 0.0, 1.0);\n"
    "}\n";

static const char* __nexa_g33_ov_fs =
    "#version 330 core\n"
    "uniform sampler2D uTex;\n"
    "uniform float uSwap;\n"
    "in vec2 vUV;\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "  vec4 t = texture(uTex, vUV);\n"
    "  fragColor = (uSwap > 0.5) ? vec4(t.b, t.g, t.r, t.a) : t;\n"
    "}\n";

static __nexa_GLuint __nexa_g33_compile(__nexa_GLenum kind, const char* src) {
    __nexa_GLuint s = __nexa_g33.CreateShader(kind);
    if (!s) return 0;
    __nexa_g33.ShaderSource(s, 1, &src, nullptr);
    __nexa_g33.CompileShader(s);
    __nexa_GLint ok = 0;
    __nexa_g33.GetShaderiv(s, NEXA_GL_COMPILE_STATUS, &ok);
    if (!ok) { __nexa_g33.DeleteShader(s); return 0; }
    return s;
}

static int __nexa_g33_link(__nexa_GLuint* prog, __nexa_GLuint vs, __nexa_GLuint fs) {
    if (!vs || !fs) return 0;
    __nexa_GLuint p = __nexa_g33.CreateProgram();
    if (!p) return 0;
    __nexa_g33.AttachShader(p, vs);
    __nexa_g33.AttachShader(p, fs);
    __nexa_g33.LinkProgram(p);
    __nexa_GLint ok = 0;
    __nexa_g33.GetProgramiv(p, NEXA_GL_LINK_STATUS, &ok);
    __nexa_g33.DeleteShader(vs);
    __nexa_g33.DeleteShader(fs);
    if (!ok) return 0;
    *prog = p;
    return 1;
}

static int __nexa_g3_try_core33(void) {
#define NEXA_G33(field, name) \
    __nexa_g33.field = (decltype(__nexa_g33.field))__nexa_g3_glproc(name); \
    if (!__nexa_g33.field) return 0;
    NEXA_G33(CreateShader, "glCreateShader")
    NEXA_G33(ShaderSource, "glShaderSource")
    NEXA_G33(CompileShader, "glCompileShader")
    NEXA_G33(GetShaderiv, "glGetShaderiv")
    NEXA_G33(DeleteShader, "glDeleteShader")
    NEXA_G33(CreateProgram, "glCreateProgram")
    NEXA_G33(AttachShader, "glAttachShader")
    NEXA_G33(LinkProgram, "glLinkProgram")
    NEXA_G33(GetProgramiv, "glGetProgramiv")
    NEXA_G33(UseProgram, "glUseProgram")
    NEXA_G33(GetUniformLocation, "glGetUniformLocation")
)NEXA_GFX3D";
    if (shader) s += R"NEXA_GFX3D(    NEXA_G33(GetShaderInfoLog, "glGetShaderInfoLog")
    NEXA_G33(GetProgramInfoLog, "glGetProgramInfoLog")
)NEXA_GFX3D";
    s += R"NEXA_GFX3D(    NEXA_G33(GetAttribLocation, "glGetAttribLocation")
    NEXA_G33(UniformMatrix4fv, "glUniformMatrix4fv")
    NEXA_G33(Uniform1i, "glUniform1i")
    NEXA_G33(Uniform1f, "glUniform1f")
    NEXA_G33(GenBuffers, "glGenBuffers")
    NEXA_G33(BindBuffer, "glBindBuffer")
    NEXA_G33(BufferData, "glBufferData")
    NEXA_G33(EnableVertexAttribArray, "glEnableVertexAttribArray")
    NEXA_G33(DisableVertexAttribArray, "glDisableVertexAttribArray")
    NEXA_G33(VertexAttribPointer, "glVertexAttribPointer")
    NEXA_G33(GenVertexArrays, "glGenVertexArrays")
    NEXA_G33(BindVertexArray, "glBindVertexArray")
#undef NEXA_G33
    if (!__nexa_g33_link(&__nexa_g33_prog,
            __nexa_g33_compile(NEXA_GL_VERTEX_SHADER, __nexa_g33_vs),
            __nexa_g33_compile(NEXA_GL_FRAGMENT_SHADER, __nexa_g33_fs))) return 0;
    __nexa_g33_u_mvp = __nexa_g33.GetUniformLocation(__nexa_g33_prog, "uMVP");
    __nexa_g33_u_texon = __nexa_g33.GetUniformLocation(__nexa_g33_prog, "uTexOn");
    __nexa_g33_u_cut = __nexa_g33.GetUniformLocation(__nexa_g33_prog, "uCut");
    __nexa_g33_a_pos = __nexa_g33.GetAttribLocation(__nexa_g33_prog, "aPos");
    __nexa_g33_a_col = __nexa_g33.GetAttribLocation(__nexa_g33_prog, "aCol");
    __nexa_g33_a_uv = __nexa_g33.GetAttribLocation(__nexa_g33_prog, "aUV");
    if (__nexa_g33_a_pos < 0 || __nexa_g33_a_col < 0) return 0;
    __nexa_g33.UseProgram(__nexa_g33_prog);
    __nexa_GLint utex = __nexa_g33.GetUniformLocation(__nexa_g33_prog, "uTex");
    if (utex >= 0) __nexa_g33.Uniform1i(utex, 0);
    if (!__nexa_g33_link(&__nexa_g33_ov_prog,
            __nexa_g33_compile(NEXA_GL_VERTEX_SHADER, __nexa_g33_ov_vs),
            __nexa_g33_compile(NEXA_GL_FRAGMENT_SHADER, __nexa_g33_ov_fs))) return 0;
    __nexa_g33_ov_a_pos = __nexa_g33.GetAttribLocation(__nexa_g33_ov_prog, "aPos");
    __nexa_g33_ov_a_uv = __nexa_g33.GetAttribLocation(__nexa_g33_ov_prog, "aUV");
    __nexa_g33_ov_u_swap = __nexa_g33.GetUniformLocation(__nexa_g33_ov_prog, "uSwap");
    __nexa_g33.GenVertexArrays(1, &__nexa_g33_vao);
    __nexa_g33.GenBuffers(1, &__nexa_g33_vbo);
    __nexa_g33.GenBuffers(1, &__nexa_g33_ov_vbo);
    if (!__nexa_g33_vao || !__nexa_g33_vbo) return 0;
    __nexa_g33.BindVertexArray(__nexa_g33_vao);
    return 1;
}

static void __nexa_g3_core_mvp(const float* M, float* mvp) {
    float vp[16];
    __nexa_g3_mul4(vp, __nexa_g3.proj, __nexa_g3.view);
    if (M) __nexa_g3_mul4(mvp, vp, M);
    else {
        for (int i = 0; i < 16; i++) mvp[i] = vp[i];
    }
}

static void __nexa_g3_core_batch(void) {
    if (!__nexa_g33_prog || !__nexa_gl.DrawArrays) return;
    if (__nexa_g3_two_sided) __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    float mvp[16];
    __nexa_g3_core_mvp(nullptr, mvp);
    __nexa_g33.BindVertexArray(__nexa_g33_vao);
    __nexa_g33.UseProgram(__nexa_g33_prog);
    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);
    __nexa_g33.Uniform1f(__nexa_g33_u_texon, 0.0f);
    __nexa_g33.Uniform1f(__nexa_g33_u_cut, 0.0f);
    __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g33_vbo);
    __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER,
        (__nexa_GLsizeiptr)(__nexa_g3_vn * 6 * (int)sizeof(float)),
        __nexa_g3_vb, NEXA_GL_DYNAMIC_DRAW);
    const __nexa_GLsizei stride = (__nexa_GLsizei)(6 * sizeof(float));
    __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_pos);
    __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_pos, 3, NEXA_GL_FLOAT, 0, stride, (const void*)0);
    __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_col);
    __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_col, 3, NEXA_GL_FLOAT, 0, stride,
                                   (const void*)(3 * sizeof(float)));
    if (__nexa_g33_a_uv >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);
    __nexa_gl.DrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);
    if (__nexa_g3_two_sided) __nexa_gl.Enable(NEXA_GL_CULL_FACE);
}

static int __nexa_g3_core_mesh(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {
    if (!__nexa_g33_prog || !__nexa_gl.DrawArrays) return 0;
    if (m.gl_gen != __nexa_g3.ctx_gen) {
        m.gl_pos = 0;
        m.gl_uv = 0;
        m.gl_gen = __nexa_g3.ctx_gen;
        for (int i = 0; i < 4; i++) { m.lit[i].gl_col = 0; m.lit[i].gl_stale = 1; m.lit[i].gl_gen = 0; }
    }
    if (!m.gl_pos) {
        __nexa_g33.GenBuffers(1, &m.gl_pos);
        if (!m.gl_pos) return 0;
        __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_pos);
        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),
                              m.pos.data(), NEXA_GL_STATIC_DRAW);
    }
    if (L.gl_gen != __nexa_g3.ctx_gen) { L.gl_col = 0; L.gl_stale = 1; L.gl_gen = __nexa_g3.ctx_gen; }
    if (!L.gl_col) {
        __nexa_g33.GenBuffers(1, &L.gl_col);
        if (!L.gl_col) return 0;
        L.gl_stale = 1;
    }
    __nexa_g33.BindVertexArray(__nexa_g33_vao);
    __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, L.gl_col);
    if (L.gl_stale) {
        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(L.col.size() * sizeof(float)),
                              L.col.data(), NEXA_GL_DYNAMIC_DRAW);
        L.gl_stale = 0;
    }
    __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_col);
    __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_col, 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);
    __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_pos);
    __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_pos);
    __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_pos, 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);
    const unsigned tex = m.uv.empty() ? 0 : __nexa_g3_tex_gl();
    const int cut = tex && __nexa_g3_texs[(size_t)__nexa_g3_tex_cur].cutout;
    if (tex && __nexa_g33_a_uv >= 0) {
        if (m.gl_gen == __nexa_g3.ctx_gen && !m.gl_uv) {
            __nexa_g33.GenBuffers(1, &m.gl_uv);
            __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);
            __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.uv.size() * sizeof(float)),
                                  m.uv.data(), NEXA_GL_STATIC_DRAW);
        }
        __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);
        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);
        __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_uv, 2, NEXA_GL_FLOAT, 0, 0, (const void*)0);
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, tex);
    } else if (__nexa_g33_a_uv >= 0) {
        __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);
    }
    float mvp[16];
    __nexa_g3_core_mvp(M, mvp);
    __nexa_g33.UseProgram(__nexa_g33_prog);
    __nexa_g33.UniformMatrix4fv(__nexa_g33_u_mvp, 1, 0, mvp);
    __nexa_g33.Uniform1f(__nexa_g33_u_texon, tex ? 1.0f : 0.0f);
    __nexa_g33.Uniform1f(__nexa_g33_u_cut, cut ? 1.0f : 0.0f);
    const int both = m.two_sided || cut;
    if (both) __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));
    if (both) __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    return 1;
}

#endif

// --- submitting the batch ---------------------------------------------------
//
// The two halves of the split this module is built around. Above this line,
// one description of the geometry; below it, the ways a machine will take it.
// OpenGL 3.3 is the fixed-function submit again, through the shader above.

#if defined(NEXA_WASM)

// WebGL keeps no camera of its own, so the matrices go in as a uniform at
// draw time. Only the viewport can be set here.
static void __nexa_g3_platform_camera(void) {
    glViewport(0, 0, __nexa_g3.w, __nexa_g3.h);
}

static unsigned __nexa_g3_tex_gl(void) {
    if (!__nexa_g3_tex_cur) return 0;
    __nexa_G3Tex& t = __nexa_g3_texs[(size_t)__nexa_g3_tex_cur];
    if (!t.gl) {
        glGenTextures(1, &t.gl);
        if (!t.gl) return 0;
        glBindTexture(NEXA_GL_TEXTURE_2D, t.gl);
        __nexa_g3_tex_levels(t, [](int level, int w, int h, const unsigned char* px) {
            glTexImage2D(NEXA_GL_TEXTURE_2D, level, (__nexa_GLint)NEXA_GL_RGBA, w, h, 0,
                         NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, px);
        });
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_S, (__nexa_GLint)NEXA_GL_REPEAT);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, (__nexa_GLint)NEXA_GL_REPEAT);
    }
    return t.gl;
}

static void __nexa_g3_batch_submit(void) {
    if (!__nexa_g3_prog || !__nexa_g3_vbo) return;
    if (__nexa_g3_two_sided) glDisable(NEXA_GL_CULL_FACE);

    float mvp[16];
    __nexa_g3_mul4(mvp, __nexa_g3.proj, __nexa_g3.view);

    glUseProgram(__nexa_g3_prog);
    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);
    // The batch is never textured: only a cached mesh has coordinates.
    glUniform1f(__nexa_g3_u_texon, 0.0f);
    if (__nexa_g3_a_uv >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);
    glBindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g3_vbo);
    glBufferData(NEXA_GL_ARRAY_BUFFER,
                 (__nexa_GLsizeiptr)(__nexa_g3_vn * 6 * (int)sizeof(float)),
                 __nexa_g3_vb, NEXA_GL_DYNAMIC_DRAW);

    const __nexa_GLsizei stride = (__nexa_GLsizei)(6 * sizeof(float));
    if (__nexa_g3_a_pos >= 0) {
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_pos);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_pos, 3, NEXA_GL_FLOAT, 0, stride, (const void*)0);
    }
    if (__nexa_g3_a_col >= 0) {
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_col);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_col, 3, NEXA_GL_FLOAT, 0, stride,
                              (const void*)(3 * sizeof(float)));
    }
    glDrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);

    if (__nexa_g3_two_sided) glEnable(NEXA_GL_CULL_FACE);
}

// A cached mesh: its corners live in a buffer of their own, sent once, and each
// set of colours in another, sent again only when the light or colour changed.
// A frame then sends the browser one matrix and one draw call per shape, where
// the batch sent every corner of every shape through JavaScript every frame.
static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {
    if (!__nexa_g3_prog || __nexa_g3_a_pos < 0 || __nexa_g3_a_col < 0) return 0;
    if (!m.gl_pos) {
        glGenBuffers(1, &m.gl_pos);
        if (!m.gl_pos) return 0;
        glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_pos);
        glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),
                     m.pos.data(), NEXA_GL_STATIC_DRAW);
    }
    if (!L.gl_col) {
        glGenBuffers(1, &L.gl_col);
        if (!L.gl_col) return 0;
        L.gl_stale = 1;
    }
    glBindBuffer(NEXA_GL_ARRAY_BUFFER, L.gl_col);
    if (L.gl_stale) {
        glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(L.col.size() * sizeof(float)),
                     L.col.data(), NEXA_GL_DYNAMIC_DRAW);
        L.gl_stale = 0;
    }
    glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_col);
    glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_col, 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);
    glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_pos);
    glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_pos);
    glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_pos, 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);

    // The texture, when there is one and this mesh has somewhere to put it.
    const unsigned tex = (m.uv.empty() || __nexa_g3_a_uv < 0) ? 0 : __nexa_g3_tex_gl();
    if (tex) {
        if (!m.gl_uv) {
            glGenBuffers(1, &m.gl_uv);
            glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);
            glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.uv.size() * sizeof(float)),
                         m.uv.data(), NEXA_GL_STATIC_DRAW);
        }
        glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_uv, 2, NEXA_GL_FLOAT, 0, 0, (const void*)0);
        glBindTexture(NEXA_GL_TEXTURE_2D, tex);
    } else if (__nexa_g3_a_uv >= 0) {
        glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);
    }

    float vp[16], mvp[16];
    __nexa_g3_mul4(vp, __nexa_g3.proj, __nexa_g3.view);
    __nexa_g3_mul4(mvp, vp, M);
    glUseProgram(__nexa_g3_prog);
    glUniformMatrix4fv(__nexa_g3_u_mvp, 1, 0, mvp);
    glUniform1f(__nexa_g3_u_texon, tex ? 1.0f : 0.0f);
    const int both = m.two_sided || (tex && __nexa_g3_texs[(size_t)__nexa_g3_tex_cur].cutout);
    if (both) glDisable(NEXA_GL_CULL_FACE);
    glDrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));
    if (both) glEnable(NEXA_GL_CULL_FACE);
    return 1;
}

#else

// The fixed-function pipeline takes the camera as two matrices and keeps it,
// and takes the geometry a vertex at a time.
static void __nexa_g3_platform_camera(void) {
    if (__nexa_g3.vulkan) return;
    if (!__nexa_gl.loaded) return;
    if (__nexa_g3.core33) {
        __nexa_gl.Viewport(0, 0, __nexa_g3.w, __nexa_g3.h);
        return;
    }
    __nexa_gl.Viewport(0, 0, __nexa_g3.w, __nexa_g3.h);
    __nexa_gl.MatrixMode(NEXA_GL_PROJECTION);
    __nexa_gl.LoadMatrixf(__nexa_g3.proj);
    __nexa_gl.MatrixMode(NEXA_GL_MODELVIEW);
    __nexa_gl.LoadMatrixf(__nexa_g3.view);
}

static unsigned __nexa_g3_tex_gl(void) {
    if (!__nexa_g3_tex_cur || !__nexa_gl.GenTextures || !__nexa_gl.BindTexture ||
        !__nexa_gl.TexImage2D || !__nexa_gl.TexParameteri || !__nexa_gl.TexCoordPointer) return 0;
    __nexa_G3Tex& t = __nexa_g3_texs[(size_t)__nexa_g3_tex_cur];
    if (!t.gl) {
        __nexa_gl.GenTextures(1, &t.gl);
        if (!t.gl) return 0;
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, t.gl);
        __nexa_g3_tex_levels(t, [](int level, int w, int h, const unsigned char* px) {
            __nexa_gl.TexImage2D(NEXA_GL_TEXTURE_2D, level, (__nexa_GLint)NEXA_GL_RGBA, w, h, 0,
                                 NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, px);
        });
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_LINEAR_MIPMAP_LINEAR);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_S, (__nexa_GLint)NEXA_GL_REPEAT);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, (__nexa_GLint)NEXA_GL_REPEAT);
    }
    return t.gl;
}

// A cached mesh: its own arrays, placed by M on top of the camera. The camera
// is what gfx3d.clear left on the modelview stack, and is put back after.
static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        const size_t n = m.pos.size() / 3;
        if (n == 0 || L.col.size() < n * 3) return 0;
        float mvp[16];
        __nexa_g3_core_mvp(M, mvp);
        /*@@VKTEX@@*/const int tex = (m.uv.size() >= n * 2) ? __nexa_g3_tex_cur : 0;
        if (tex > 0 && (size_t)tex < __nexa_g3_texs.size() && !__nexa_g3_texs[(size_t)tex].px.empty()) {
            const __nexa_G3Tex& t = __nexa_g3_texs[(size_t)tex];
            std::vector<float> tmp(n * 8);
            for (size_t i = 0; i < n; ++i) {
                tmp[i * 8]     = m.pos[i * 3];
                tmp[i * 8 + 1] = m.pos[i * 3 + 1];
                tmp[i * 8 + 2] = m.pos[i * 3 + 2];
                tmp[i * 8 + 3] = L.col[i * 3];
                tmp[i * 8 + 4] = L.col[i * 3 + 1];
                tmp[i * 8 + 5] = L.col[i * 3 + 2];
                tmp[i * 8 + 6] = m.uv[i * 2];
                tmp[i * 8 + 7] = m.uv[i * 2 + 1];
            }
            nexa_vk14::draw_tex(tmp.data(), (int)n, t.px.data(), t.w, t.h, t.cutout, m.two_sided || t.cutout, mvp);
            return 1;
        }
        /*@@VKTEX-END@@*/
        std::vector<float> tmp(n * 6);
        for (size_t i = 0; i < n; ++i) {
            tmp[i * 6]     = m.pos[i * 3];
            tmp[i * 6 + 1] = m.pos[i * 3 + 1];
            tmp[i * 6 + 2] = m.pos[i * 3 + 2];
            tmp[i * 6 + 3] = L.col[i * 3];
            tmp[i * 6 + 4] = L.col[i * 3 + 1];
            tmp[i * 6 + 5] = L.col[i * 3 + 2];
        }
        nexa_vk14::draw(tmp.data(), (int)n, 0, m.two_sided, mvp);
        return 1;
    }
#endif
    if (__nexa_g3.core33) return __nexa_g3_core_mesh(m, L, M);
    const float* col = L.col.data();
    if (!__nexa_gl.loaded || !__nexa_gl.DrawArrays || !__nexa_gl.VertexPointer ||
        !__nexa_gl.ColorPointer || !__nexa_gl.EnableClientState || !__nexa_gl.DisableClientState ||
        !__nexa_gl.PushMatrix || !__nexa_gl.PopMatrix || !__nexa_gl.MultMatrixf) return 0;
    if (m.two_sided) __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    __nexa_gl.PushMatrix();
    __nexa_gl.MultMatrixf(M);
    __nexa_gl.EnableClientState(NEXA_GL_VERTEX_ARRAY);
    __nexa_gl.EnableClientState(NEXA_GL_COLOR_ARRAY);
    __nexa_gl.VertexPointer(3, NEXA_GL_FLOAT, 0, m.pos.data());
    __nexa_gl.ColorPointer(3, NEXA_GL_FLOAT, 0, col);
    // The texture is multiplied by the lit colour: GL_MODULATE, the default.
    const unsigned tex = m.uv.empty() ? 0 : __nexa_g3_tex_gl();
    const int cut = tex && __nexa_g3_texs[(size_t)__nexa_g3_tex_cur].cutout && __nexa_gl.AlphaFunc;
    if (tex) {
        __nexa_gl.Enable(NEXA_GL_TEXTURE_2D);
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, tex);
        __nexa_gl.EnableClientState(NEXA_GL_TEXTURE_COORD_ARRAY);
        __nexa_gl.TexCoordPointer(2, NEXA_GL_FLOAT, 0, m.uv.data());
    }
    if (cut) {
        __nexa_gl.AlphaFunc(NEXA_GL_GREATER, 0.5f);
        __nexa_gl.Enable(NEXA_GL_ALPHA_TEST);
        if (!m.two_sided) __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    }
    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));
    if (cut) {
        __nexa_gl.Disable(NEXA_GL_ALPHA_TEST);
        if (!m.two_sided) __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    }
    if (tex) {
        __nexa_gl.DisableClientState(NEXA_GL_TEXTURE_COORD_ARRAY);
        __nexa_gl.Disable(NEXA_GL_TEXTURE_2D);
    }
    __nexa_gl.DisableClientState(NEXA_GL_COLOR_ARRAY);
    __nexa_gl.DisableClientState(NEXA_GL_VERTEX_ARRAY);
    __nexa_gl.PopMatrix();
    if (m.two_sided) __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    return 1;
}

static void __nexa_g3_batch_submit(void) {
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        if (__nexa_g3_vn <= 0) return;
        float mvp[16];
        __nexa_g3_core_mvp(nullptr, mvp);
        nexa_vk14::draw(__nexa_g3_vb, __nexa_g3_vn, __nexa_g3_prim, __nexa_g3_two_sided, mvp);
        return;
    }
#endif
    if (!__nexa_gl.loaded) return;
    if (__nexa_g3.core33) { __nexa_g3_core_batch(); return; }
    if (__nexa_g3_two_sided) __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    // The whole batch in one call, straight out of the buffer it was written
    // to. Vertex by vertex it was two calls a corner -- a few hundred thousand a
    // frame for a scene of spheres -- and the driver's time went on the calls.
    if (__nexa_gl.DrawArrays && __nexa_gl.VertexPointer && __nexa_gl.ColorPointer &&
        __nexa_gl.EnableClientState && __nexa_gl.DisableClientState) {
        __nexa_gl.EnableClientState(NEXA_GL_VERTEX_ARRAY);
        __nexa_gl.EnableClientState(NEXA_GL_COLOR_ARRAY);
        __nexa_gl.VertexPointer(3, NEXA_GL_FLOAT, 6 * (int)sizeof(float), &__nexa_g3_vb[0]);
        __nexa_gl.ColorPointer(3, NEXA_GL_FLOAT, 6 * (int)sizeof(float), &__nexa_g3_vb[3]);
        __nexa_gl.DrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);
        __nexa_gl.DisableClientState(NEXA_GL_COLOR_ARRAY);
        __nexa_gl.DisableClientState(NEXA_GL_VERTEX_ARRAY);
        if (__nexa_g3_two_sided) __nexa_gl.Enable(NEXA_GL_CULL_FACE);
        return;
    }
    __nexa_gl.Begin(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES);
    for (int i = 0; i < __nexa_g3_vn; i++) {
        const float* v = &__nexa_g3_vb[i * 6];
        __nexa_gl.Color3ub((__nexa_GLubyte)(v[3] * 255.0f + 0.5f),
                           (__nexa_GLubyte)(v[4] * 255.0f + 0.5f),
                           (__nexa_GLubyte)(v[5] * 255.0f + 0.5f));
        __nexa_gl.Vertex3f(v[0], v[1], v[2]);
    }
    __nexa_gl.End();
    if (__nexa_g3_two_sided) __nexa_gl.Enable(NEXA_GL_CULL_FACE);
}

#endif
)NEXA_GFX3D";
    const std::string mark = "/*@@VK14@@*/";
    const size_t at = s.find(mark);
    if (at != std::string::npos) {
        std::string vk = nexa_vk14_embed();
        const std::string once = "#pragma once";
        const size_t p = vk.find(once);
        if (p != std::string::npos && p < 8) {
            const size_t nl = vk.find('\n', p);
            if (nl != std::string::npos) vk.erase(0, nl + 1);
        }
        // The custom-shader half of the renderer, bracketed in the headers,
        // comes out for a program that loads none -- the same surgery the
        // audio block gets, and for the same reason: what is not used is not
        // shipped. The brackets stay in the headers, so the embed and the
        // headers remain the same text and vk14_embed_cases still compares
        // them whole.
        {
            const std::string b = shader ? "// [nexa:novkshader-begin]" : "// [nexa:vkshader-begin]";
            const std::string e = shader ? "// [nexa:novkshader-end]" : "// [nexa:vkshader-end]";
            for (;;) {
                const size_t from = vk.find(b);
                if (from == std::string::npos) break;
                const size_t to = vk.find(e, from);
                if (to == std::string::npos) break;
                size_t end = vk.find('\n', to);
                end = (end == std::string::npos) ? vk.size() : end + 1;
                vk.erase(from, end - from);
            }
            // The textured half -- the textured pipelines and their shaders,
            // the upload, its mip levels and the draws that take a picture --
            // for a program that loads no texture, which nothing would reach;
            // and what stands in for it there, for one that does.
            const char* tb = tex ? "// [nexa:novktex-begin]" : "// [nexa:vktex-begin]";
            const char* te = tex ? "// [nexa:novktex-end]" : "// [nexa:vktex-end]";
            for (;;) {
                const size_t from = vk.find(tb);
                if (from == std::string::npos) break;
                const size_t to = vk.find(te, from);
                if (to == std::string::npos) break;
                size_t end = vk.find('\n', to);
                end = (end == std::string::npos) ? vk.size() : end + 1;
                vk.erase(from, end - from);
            }
            // And the brackets around the half that stayed: they are a note to
            // whoever edits the header, not something to ship in the program.
            const char* keptMarks[4] = { "// [nexa:vkshader-", "// [nexa:novkshader-", "// [nexa:vktex-", "// [nexa:novktex-" };
            for (int m = 0; m < 4; ++m) {
                for (;;) {
                    const size_t at2 = vk.find(keptMarks[m]);
                    if (at2 == std::string::npos) break;
                    size_t stop = vk.find('\n', at2);
                    stop = (stop == std::string::npos) ? vk.size() : stop + 1;
                    vk.erase(at2, stop - at2);
                }
            }
        }
        // The renderer's shaders are DEFLATEd (nexa_vk14_spv.inc), so the
        // decoder goes in ahead of it.
        s.replace(at, mark.size(), inflateRuntimeCpp() + vk);
    }
    // A shape's draw on Vulkan takes the textured way only when it wears a
    // texture, which a program that loads none never does.
    {
        const std::string a = "        /*@@VKTEX@@*/", b = "        /*@@VKTEX-END@@*/\n";
        const size_t from = s.find(a);
        const size_t to = from == std::string::npos ? from : s.find(b, from);
        if (to != std::string::npos) {
            if (tex) {
                s.erase(to, b.size());
                s.erase(from + 8, a.size() - 8);
            } else {
                s.erase(from, to + b.size() - from);
            }
        }
    }
    if (aa) gfx3dApplyAa(s);
    if (fog) gfx3dApplyFog(s);
    return s;
}

// The fifteen calls std/gfx3d offers, in the shape std/gfx offers its own.
// "pad" is the one line of it that is sliced: see __nexa_gfx3d_poll below.
inline std::string gfx3dApiCpp(bool pad, bool aa, bool fog) {
    std::string out;
    out += R"NEXA_GFX3D(
// --- the module -------------------------------------------------------------

// Where a std/gfx framebuffer is laid over this window. Always named, always
// answered: by gfx3dOverlayCpp in a program that draws with both modules, and
// by empty bodies otherwise, so the four calls below cost nothing in a program
// with no 2D layer. Declared here because the answers are emitted after this
// block -- the real ones need both runtimes in front of them.
static void __nexa_g3_overlay_open(int w, int h);
static void __nexa_g3_overlay_frame(int w, int h);
static void __nexa_g3_overlay_present(void);
static void __nexa_g3_overlay_close(void);

static int __nexa_gfx3d_open(const std::string& title, int w, int h) {
    if (__nexa_g3.ready) return 1;
    // Clamped rather than refused, the way gfx.open clamps its framebuffer.
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 8192) w = 8192;
    if (h > 8192) h = 8192;
    __nexa_g3.w = w;
    __nexa_g3.h = h;
    __nexa_g3.closed = 0;
    if (!__nexa_g3_platform_open(title, w, h)) {
        __nexa_g3.closed = 1;
        __nexa_g3.ready = 0;
        return 0;
    }
    // Depth testing is the whole reason this module exists rather than being
    // gfx with three coordinates, so it is on from the start rather than being
    // something a program has to remember to ask for. Back faces are dropped
    // for the same reason: a solid cube has no use for the inside of itself.
    // Vulkan turns those on in its own pipeline; there is no GL context to enable.
    if (!__nexa_g3.vulkan) {
    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);
    __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    __nexa_gl.CullFace(NEXA_GL_BACK);
    __nexa_gl.FrontFace(NEXA_GL_CCW);
    }
    __nexa_gfx3d_reset();
    __nexa_g3.ready = 1;
    __nexa_g3_platform_vsync(__nexa_g3.vsync);
    __nexa_g3_overlay_open(__nexa_g3.w, __nexa_g3.h);
    return 1;
}

static void __nexa_gfx3d_close(void) {
    // The sound stack goes down first and outside the window check, because it
    // is not the window's: a program can play a sound without ever opening one,
    // and closing after a failed open still has to leave the device quiet.
    // Both of these are empty bodies in a program that plays nothing.
    __nexa_gfx_sound_reset();
    __nexa_gfx_audio_close();
    if (!__nexa_g3.ready) return;
    __nexa_g3_overlay_close();
    __nexa_g3_platform_close();
#if !defined(NEXA_WASM)
    // The context goes with the window, and its textures with it; each is sent
    // again the next time one is drawn with. (A canvas keeps its context.)
    for (__nexa_G3Tex& t : __nexa_g3_texs) t.gl = 0;
#endif
    __nexa_g3.ready = 0;
    __nexa_g3.closed = 1;
    __nexa_g3.core33 = 0;
    __nexa_g3.vulkan = 0;
}

static void __nexa_gfx3d_poll(void) {
    // Ahead of the window check for the same reason gfx.poll tops it up ahead
    // of its own: the mixer has to be kept about a tenth of a second in front
    // of the speaker, and a program that plays a sound while no window is open
    // still reaches poll. Empty when there is no mixer.
    __nexa_gfx_mix_pump();
)NEXA_GFX3D";
    // The gamepad snapshot, which is what gfx3d.pad_pressed measures against,
    // the way gfx.poll takes its own -- and emitted the way gfx.poll emits it,
    // as a line simply absent from a program that reads no pad rather than a
    // call to an empty stub. Ahead of the window check: a pad is read through
    // XInput or /dev/input, not through the window, so it answers whether or
    // not one is open.
    if (pad) out += "    __nexa_gfx_pad_frame();\n";
    out += R"NEXA_GFX3D(    if (!__nexa_g3.ready) return;
    // The wheel reports one frame and the next poll replaces it, so it is
    // cleared before the events that fill it are drained rather than after.
    __nexa_g3.wheel_y = 0;
    __nexa_g3.wheel_x = 0;
    __nexa_g3_platform_poll();
    __nexa_g3_read_mouse();
    __nexa_g3_key_snapshot();
}

static int __nexa_gfx3d_closed(void) {
    return __nexa_g3.closed;
}

static int __nexa_gfx3d_width(void) {
    return __nexa_g3.ready ? __nexa_g3.w : 0;
}

static int __nexa_gfx3d_height(void) {
    return __nexa_g3.ready ? __nexa_g3.h : 0;
}

// Colours arrive 0..255 like every colour in gfx; GL wants them 0..1.
static void __nexa_gfx3d_clear(int r, int g, int b) {
    // The model transform is the program's own state rather than the
    // window's, so a frame starts clean whether or not there is a window to
    // draw it in. Everything below this line needs a GL context and stops.
    __nexa_gfx3d_reset();
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    // Vulkan is Windows's alone, and so is the namespace behind it: the embed
    // is written into the _WIN32 half of the platform block, so naming it from
    // shared code is a build error everywhere else. __nexa_g3.vulkan is only
    // ever set in that same half, so off Windows this branch is dead anyway.
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        __nexa_g3_apply_camera();
        nexa_vk14::begin((float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f, __nexa_g3.w, __nexa_g3.h);
        __nexa_g3_overlay_frame(__nexa_g3.w, __nexa_g3.h);
        return;
    }
#endif
    __nexa_gl.ClearColor((float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f, 1.0f);
    __nexa_gl.Clear(NEXA_GL_COLOR_BUFFER_BIT | NEXA_GL_DEPTH_BUFFER_BIT);
    // The camera is pushed here rather than in every draw call: clear is the
    // one call a frame is guaranteed to start with, and by this point the
    // window size that the aspect ratio depends on has settled for the frame.
    __nexa_g3_apply_camera();
    // The 2D layer starts the frame empty too, and at the window's size as of
    // now. It is cleared here rather than left to the program for the reason
    // the transform is reset here: a HUD redrawn every frame is what a HUD is,
    // and one that quietly kept last frame's pixels would smear anything that
    // moved -- a counter would print over itself.
    __nexa_g3_overlay_frame(__nexa_g3.w, __nexa_g3.h);
}

static void __nexa_gfx3d_camera(double ex, double ey, double ez,
                                double tx, double ty, double tz) {
    __nexa_g3.eye[0] = (float)ex; __nexa_g3.eye[1] = (float)ey; __nexa_g3.eye[2] = (float)ez;
    __nexa_g3.target[0] = (float)tx; __nexa_g3.target[1] = (float)ty; __nexa_g3.target[2] = (float)tz;
}

static void __nexa_gfx3d_perspective(double fov, double zn, double zf) {
    // A field of view at or past a half turn has no picture in it, and a near
    // plane at zero puts a division by zero in the projection.
    if (fov < 1.0) fov = 1.0;
    if (fov > 179.0) fov = 179.0;
    if (zn < 1e-4) zn = 1e-4;
    if (zf <= zn) zf = zn + 1.0;
    __nexa_g3.fov = (float)fov;
    __nexa_g3.znear = (float)zn;
    __nexa_g3.zfar = (float)zf;
}

static void __nexa_gfx3d_tri(double x1, double y1, double z1,
                             double x2, double y2, double z2,
                             double x3, double y3, double z3,
                             int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    // A lone triangle is drawn from both sides. Culling is what a closed
    // shape wants -- gfx3d.cube keeps it, and never shows a viewer its own
    // inside -- but a single triangle has no inside, and one that vanished
    // when the camera passed behind it would read as a bug in the program
    // rather than as a winding rule the program never asked about.
    __nexa_g3_batch_begin(1);
    __nexa_g3_batch_vert((float)x1, (float)y1, (float)z1, (float)r, (float)g, (float)b);
    __nexa_g3_batch_vert((float)x2, (float)y2, (float)z2, (float)r, (float)g, (float)b);
    __nexa_g3_batch_vert((float)x3, (float)y3, (float)z3, (float)r, (float)g, (float)b);
    __nexa_g3_batch_end();
}

// An axis-aligned box, w by h by d, centred on x,y,z. gfx3d.cube is this with
// one size for all three, and is kept because a cube is what most programs
// actually want to say.
static void __nexa_gfx3d_box(double cx, double cy, double cz,
                             double w, double h, double d,
                             int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (w < 0.0) w = -w;
    if (h < 0.0) h = -h;
    if (d < 0.0) d = -d;
    if (__nexa_g3_mesh_draw(__nexa_g3_box_mesh(), (float)r, (float)g, (float)b,
                            (float)cx, (float)cy, (float)cz, (float)w, (float)h, (float)d)) return;
    float hx = (float)w * 0.5f, hy = (float)h * 0.5f, hz = (float)d * 0.5f;
    float x = (float)cx, y = (float)cy, z = (float)cz;

    const float sx[8] = {-1, 1, 1, -1, -1, 1, 1, -1};
    const float sy[8] = {-1, -1, 1, 1, -1, -1, 1, 1};
    const float sz[8] = { 1, 1, 1,  1, -1, -1, -1, -1};
    static const int face[6][6] = {
        {0, 1, 2, 0, 2, 3},
        {1, 5, 6, 1, 6, 2},
        {5, 4, 7, 5, 7, 6},
        {4, 0, 3, 4, 3, 7},
        {3, 2, 6, 3, 6, 7},
        {4, 5, 1, 4, 1, 0},
    };
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        p[i][0] = x + sx[i] * hx;
        p[i][1] = y + sy[i] * hy;
        p[i][2] = z + sz[i] * hz;
    }
    __nexa_g3_batch_begin(0);
    for (int f = 0; f < 6; f++) {
        for (int t = 0; t < 2; t++) {
            const int* q = &face[f][t * 3];
            __nexa_g3_face(p[q[0]][0], p[q[0]][1], p[q[0]][2],
                           p[q[1]][0], p[q[1]][1], p[q[1]][2],
                           p[q[2]][0], p[q[2]][1], p[q[2]][2],
                           (float)r, (float)g, (float)b);
        }
    }
    __nexa_g3_batch_end();
}

static void __nexa_gfx3d_cube(double cx, double cy, double cz, double size,
                              int r, int g, int b) {
    __nexa_gfx3d_box(cx, cy, cz, size, size, size, r, g, b);
}

// A sphere, centred and smooth: every vertex hands over the direction from the
// centre, which is exactly the surface normal there, and the colour that
// direction earns is interpolated across each triangle.
static void __nexa_gfx3d_sphere(double cx, double cy, double cz, double rad,
                                int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (rad < 0.0) rad = -rad;
    const float fr = (float)rad;
    if (__nexa_g3_mesh_draw(__nexa_g3_sphere_mesh(), (float)r, (float)g, (float)b,
                            (float)cx, (float)cy, (float)cz, fr, fr, fr)) return;
    float c[3] = {(float)cx, (float)cy, (float)cz};
    float d[3] = {0.0f, 1.0f, 0.0f};
    float u[3], v[3];
    __nexa_g3_basis(d, u, v);
    __nexa_g3_batch_begin(0);
    // Two hemispheres back to back is the same rings the capsule caps use.
    __nexa_g3_cap(c, (float)rad, u, v, d,  1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_cap(c, (float)rad, u, v, d, -1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_batch_end();
}

// A cylinder between two points, with flat ends.
static void __nexa_gfx3d_cylinder(double ax, double ay, double az,
                                  double bx, double by, double bz,
                                  double rad, int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (rad < 0.0) rad = -rad;
    float a[3] = {(float)ax, (float)ay, (float)az};
    float bb[3] = {(float)bx, (float)by, (float)bz};
    float d[3], u[3], v[3];
    float len = __nexa_g3_axis(a, bb, d);
    __nexa_g3_basis(d, u, v);
    if (__nexa_g3_mesh_draw_axis(__nexa_g3_axis_mesh(0), (float)r, (float)g, (float)b,
                                 a, u, v, d, (float)rad, len)) return;
    __nexa_g3_batch_begin(0);
    __nexa_g3_band(a, (float)rad, bb, (float)rad, u, v, d, 0.0f, 0.0f,
                   (float)r, (float)g, (float)b);
    __nexa_g3_disc(bb, (float)rad, u, v, d,  1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_disc(a,  (float)rad, u, v, d, -1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_batch_end();
}

// A capsule between two points: the same side as a cylinder, with a hemisphere
// on each end instead of a flat disc. The two points are the ends of the LINE
// the capsule is swept along, so the shape reaches rad beyond each of them --
// a capsule from a to b is every point within rad of that segment, which is
// what makes it the shape collision code and character controllers want.
static void __nexa_gfx3d_capsule(double ax, double ay, double az,
                                 double bx, double by, double bz,
                                 double rad, int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (rad < 0.0) rad = -rad;
    float a[3] = {(float)ax, (float)ay, (float)az};
    float bb[3] = {(float)bx, (float)by, (float)bz};
    float d[3], u[3], v[3];
    float len = __nexa_g3_axis(a, bb, d);
    __nexa_g3_basis(d, u, v);
    // Three cached pieces: the side, stretched to the length, and a
    // hemisphere at each end, which only the radius scales.
    if (len > 1e-6f && rad > 1e-6) {
        const float fr = (float)rad;
        const float fc[3] = {(float)r, (float)g, (float)b};
        if (__nexa_g3_mesh_draw_axis(__nexa_g3_axis_mesh(2), fc[0], fc[1], fc[2], a, u, v, d, fr, len) &&
            __nexa_g3_mesh_draw_axis(__nexa_g3_axis_mesh(3), fc[0], fc[1], fc[2], bb, u, v, d, fr, fr) &&
            __nexa_g3_mesh_draw_axis(__nexa_g3_axis_mesh(4), fc[0], fc[1], fc[2], a, u, v, d, fr, fr)) return;
    }
    __nexa_g3_batch_begin(0);
    // A capsule whose ends meet is a sphere, and falls out of this without a
    // special case: the side has no length and the two caps are the halves.
    if (len > 1e-6f) {
        __nexa_g3_band(a, (float)rad, bb, (float)rad, u, v, d, 0.0f, 0.0f,
                       (float)r, (float)g, (float)b);
    }
    __nexa_g3_cap(bb, (float)rad, u, v, d,  1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_cap(a,  (float)rad, u, v, d, -1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_batch_end();
}

// A cone: a circle of radius rad at the first point, narrowing to the second.
static void __nexa_gfx3d_cone(double ax, double ay, double az,
                              double bx, double by, double bz,
                              double rad, int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (rad < 0.0) rad = -rad;
    float a[3] = {(float)ax, (float)ay, (float)az};
    float bb[3] = {(float)bx, (float)by, (float)bz};
    float d[3], u[3], v[3];
    float len = __nexa_g3_axis(a, bb, d);
    __nexa_g3_basis(d, u, v);
    // The side leans away from the axis by the slope of the slant, which is
    // what stops a squat cone being shaded like a tall one.
    float lean = (len > 1e-6f) ? ((float)rad / len) : 0.0f;
    if (__nexa_g3_mesh_draw_axis(__nexa_g3_axis_mesh(1), (float)r, (float)g, (float)b,
                                 a, u, v, d, (float)rad, len)) return;
    __nexa_g3_batch_begin(0);
    __nexa_g3_band(a, (float)rad, bb, 0.0f, u, v, d, lean, lean,
                   (float)r, (float)g, (float)b);
    __nexa_g3_disc(a, (float)rad, u, v, d, -1.0f, (float)r, (float)g, (float)b);
    __nexa_g3_batch_end();
}

// A line in space, one pixel wide. Unlike gfx.line there is no thickness here:
// a thick line in three dimensions is a shape rather than a stroke, and
// gfx3d.capsule already is that shape.
static void __nexa_gfx3d_line3(double ax, double ay, double az,
                               double bx, double by, double bz,
                               int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    __nexa_g3_batch_begin_lines();
    // A line has no surface to catch the light, so it is drawn at the colour
    // asked for rather than a shaded fraction of it.
    __nexa_g3_batch_vert((float)ax, (float)ay, (float)az, (float)r, (float)g, (float)b);
    __nexa_g3_batch_vert((float)bx, (float)by, (float)bz, (float)r, (float)g, (float)b);
    __nexa_g3_batch_end();
}

// A reference grid on the y = 0 plane, `size` across and a line every `step`.
// Nothing else in the module tells you where the ground is or how big anything
// is; this is the one call whose whole job is to be looked at rather than
// drawn to a design.
static void __nexa_gfx3d_grid(double size, double step, int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (size < 0.0) size = -size;
    if (step <= 0.0) step = 1.0;
    // A grid finer than this is a solid sheet at any useful distance, and the
    // clamp is what stops a step of 0.001 asking for a million lines.
    int n = (int)(size / step);
    if (n < 1) n = 1;
    if (n > 200) n = 200;
    float half = (float)(n * step) * 0.5f;
    __nexa_g3_batch_begin_lines();
    for (int i = 0; i <= n; i++) {
        float t = -half + (float)i * (float)step;
        __nexa_g3_batch_vert(t, 0.0f, -half, (float)r, (float)g, (float)b);
        __nexa_g3_batch_vert(t, 0.0f,  half, (float)r, (float)g, (float)b);
        __nexa_g3_batch_vert(-half, 0.0f, t, (float)r, (float)g, (float)b);
        __nexa_g3_batch_vert( half, 0.0f, t, (float)r, (float)g, (float)b);
    }
    __nexa_g3_batch_end();
}

static void __nexa_gfx3d_maxfps(int fps) {
    __nexa_g3.frame_ms = (fps > 0) ? (1000.0 / (double)fps) : 0.0;
    __nexa_g3.next_deadline = 0.0;
}

static void __nexa_gfx3d_present(void) {
    if (!__nexa_g3.ready) return;
    // Last thing before the swap, so it is over everything the frame drew.
    __nexa_g3_overlay_present();
    __nexa_g3_platform_swap();
    // With vsync on, the swap is what waits. A driver or a remote desktop can
    // ignore the request, though, and then nothing would: so vsync also keeps
    // a ceiling of 240 frames a second, which a working vsync never reaches.
    // A browser's animation frame is never ignored, so it needs no ceiling.
    double period = __nexa_g3.frame_ms;
#if !defined(NEXA_WASM)
    if (period <= 0.0 && __nexa_g3.vsync) period = 1000.0 / 240.0;
#endif
    if (period <= 0.0) return;

    // The wait is on a deadline, not a duration, so pacing does not drift by
    // however long the frame's drawing took. A frame that overruns by more
    // than a whole period starts the count again from itself rather than
    // firing off the frames it owes. Same rule as gfx.maxfps.
    double now = __nexa_g3_now_ms();
    if (__nexa_g3.next_deadline == 0.0) {
        __nexa_g3.next_deadline = now + period;
        return;
    }
    double wait = __nexa_g3.next_deadline - now;
    if (wait > 0.0) {
#if defined(_WIN32)
        Sleep((DWORD)wait);
#elif defined(NEXA_WASM)
        // nanosleep on a browser's main thread spins until the time is up;
        // this hands the thread back to the page instead.
        emscripten_sleep((unsigned)wait);
#else
        struct timespec ts;
        ts.tv_sec = (time_t)(wait / 1000.0);
        ts.tv_nsec = (long)((wait - (double)ts.tv_sec * 1000.0) * 1000000.0);
        nanosleep(&ts, nullptr);
#endif
        __nexa_g3.next_deadline += period;
    } else if (-wait > period) {
        __nexa_g3.next_deadline = __nexa_g3_now_ms() + period;
    } else {
        __nexa_g3.next_deadline += period;
    }
}

// gfx3d.vsync(on) and gfx3d.vsync(): whether a frame waits for the monitor.
static int __nexa_gfx3d_vsync(int on) {
    __nexa_g3.vsync = on ? 1 : 0;
    __nexa_g3.next_deadline = 0.0;
    if (__nexa_g3.ready) __nexa_g3_platform_vsync(__nexa_g3.vsync);
    return __nexa_g3.vsync;
}

static int __nexa_gfx3d_vsync_get(void) {
    return __nexa_g3.vsync;
}


// --- the light --------------------------------------------------------------

// Where the light shines FROM, as a direction rather than a position: this is
// a sun and not a lamp, so it has no place in the scene and does not fall off
// with distance. (0, 1, 0) is straight down from above.
//
// The colour defaults to white, which makes the three-argument form exactly
// the light this module had when it had no light call at all.
static void __nexa_gfx3d_light(double x, double y, double z,
                               int r = 255, int g = 255, int b = 255) {
    float lx = (float)x, ly = (float)y, lz = (float)z;
    float len = std::sqrt(lx * lx + ly * ly + lz * lz);
    // A direction of no length picks out no direction, so it is ignored rather
    // than turned into a divide by zero or a scene that goes suddenly flat.
    if (len < 1e-8f) return;
    __nexa_g3_lx = lx / len;
    __nexa_g3_ly = ly / len;
    __nexa_g3_lz = lz / len;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    __nexa_g3_lr = (float)r / 255.0f;
    __nexa_g3_lg = (float)g / 255.0f;
    __nexa_g3_lb = (float)b / 255.0f;
}

// How lit a surface facing away from the light still is, 0..255 like every
// other colour here. 0 is a hard black shadow, 255 is no shading at all --
// every face its own flat colour, which is what this module looked like before
// it had normals. The default is 87, which is the 0.34 the shading used to be
// written with.
static int __nexa_gfx3d_ambient(int level) {
    if (level < 0) level = 0;
    if (level > 255) level = 255;
    __nexa_g3_ambient = (float)level / 255.0f;
    return level;
}

static int __nexa_gfx3d_ambient_get(void) {
    return (int)(__nexa_g3_ambient * 255.0f + 0.5f);
}

// --- the transform calls ----------------------------------------------------

// Back to world space: the next shape is drawn where its own numbers say.
static void __nexa_gfx3d_reset(void) {
    __nexa_g3_ident(__nexa_g3.xf);
    __nexa_g3.xf_id = 1;
}

static void __nexa_gfx3d_translate(double x, double y, double z) {
    float t[16];
    __nexa_g3_ident(t);
    t[12] = (float)x; t[13] = (float)y; t[14] = (float)z;
    __nexa_g3_post(t);
}

// Degrees, and by the right-hand rule: looking back down an axis towards the
// origin, a positive angle turns counter-clockwise. That is the convention
// every 3D system uses, and it is deliberately NOT gfx.arc's -- there, angles
// are clockwise because a screen's y runs downwards and a clock is what a
// reader pictures. Here the axes are the thing being turned about.
//
// The three are applied X first, then Y, then Z, which is the order that makes
// rotate(pitch, yaw, 0) read the way a camera or an aircraft does.
static void __nexa_gfx3d_rotate(double rx, double ry, double rz) {
    const float d2r = 0.01745329251994329577f;
    float cx = std::cos((float)rx * d2r), sx = std::sin((float)rx * d2r);
    float cy = std::cos((float)ry * d2r), sy = std::sin((float)ry * d2r);
    float cz = std::cos((float)rz * d2r), sz = std::sin((float)rz * d2r);

    float mx[16], my[16], mz[16], a[16], r[16];
    __nexa_g3_ident(mx);
    mx[5] = cx;  mx[9]  = -sx; mx[6]  = sx; mx[10] = cx;
    __nexa_g3_ident(my);
    my[0] = cy;  my[8]  = sy;  my[2]  = -sy; my[10] = cy;
    __nexa_g3_ident(mz);
    mz[0] = cz;  mz[4]  = -sz; mz[1]  = sz;  mz[5]  = cz;

    // Rz * Ry * Rx, so a vertex meets Rx first.
    __nexa_g3_mul4(a, mz, my);
    __nexa_g3_mul4(r, a, mx);
    __nexa_g3_post(r);
}

// Uniform only, and on purpose. A normal under a non-uniform scale needs the
// inverse transpose to stay perpendicular to its surface, and without that a
// squashed sphere is lit as though it were still round. Uniform scaling picks
// up a length that the shading normalise throws away, so it is free and it is
// right. gfx3d.box is where a shape with three different sides comes from.
static void __nexa_gfx3d_scale(double s) {
    float t[16];
    __nexa_g3_ident(t);
    t[0] = (float)s; t[5] = (float)s; t[10] = (float)s;
    __nexa_g3_post(t);
}

// --- the input calls --------------------------------------------------------

static int __nexa_gfx3d_key(const std::string& name) {
    return __nexa_g3_key_down(name);
}

// Went down between the last two polls. A name outside the table above has
// no row to compare and answers 0, the way an unrecognised mouse button does.
static int __nexa_gfx3d_pressed(const std::string& name) {
    if (!__nexa_g3.ready) return 0;
    int i = __nexa_g3_key_slot(name);
    if (i < 0) return 0;
    return (__nexa_g3.k_now[i] && !__nexa_g3.k_prev[i]) ? 1 : 0;
}

static int __nexa_gfx3d_released(const std::string& name) {
    if (!__nexa_g3.ready) return 0;
    int i = __nexa_g3_key_slot(name);
    if (i < 0) return 0;
    return (!__nexa_g3.k_now[i] && __nexa_g3.k_prev[i]) ? 1 : 0;
}

static int __nexa_gfx3d_mouse(const std::string& name) {
    if (!__nexa_g3.ready || !__nexa_g3_focused()) return 0;
    int i = __nexa_g3_mouse_index(name);
    if (i < 0) return 0;
    return __nexa_g3.mb[i] ? 1 : 0;
}

static int __nexa_gfx3d_mouse_x(void) { return __nexa_g3.ready ? __nexa_g3.mx : 0; }
static int __nexa_gfx3d_mouse_y(void) { return __nexa_g3.ready ? __nexa_g3.my : 0; }

static int __nexa_gfx3d_wheel(void)   { return __nexa_g3.ready ? __nexa_g3.wheel_y : 0; }
static int __nexa_gfx3d_wheel_x(void) { return __nexa_g3.ready ? __nexa_g3.wheel_x : 0; }

// Consumes what it returns, like gfx.typed: empty when nothing was typed,
// and empty again on a second call in the same frame.
static std::string __nexa_gfx3d_typed(void) {
    if (!__nexa_g3.ready) return std::string("");
    std::string out;
    out.swap(__nexa_g3.typed);
    return out;
}

// What the program asked for. Vulkan 1.4 is built on Windows. A machine that
// cannot open it still accepts the name and opens OpenGL; gfx3d.backend()
// is where the difference shows.
static int __nexa_gfx3d_renderer(const std::string& name) {
    std::string n;
    for (size_t i = 0; i < name.size(); i++) {
        char c = name[i];
        n.push_back((c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c);
    }
    if (n == "opengl" || n == "opengl 1.1") n = "opengl";
    else if (n == "opengl 3.3") n = "opengl 3.3";
    else if (n == "vulkan" || n == "vulkan 1.4") n = "vulkan 1.4";
    else return 0;
    __nexa_g3.requested = n;
    return 1;
}

// What the window actually opened with, which is not always what was asked
// for. Empty before the first successful gfx3d.open.
static std::string __nexa_gfx3d_backend(void) {
    if (!__nexa_g3.ready) return std::string("");
    if (__nexa_g3.vulkan) return std::string("vulkan 1.4");
    if (__nexa_g3.core33) return std::string("opengl 3.3");
    return std::string("opengl");
}
)NEXA_GFX3D";
    if (aa) gfx3dApplyAa(out);
    if (fog) gfx3dApplyFog(out);
    return out;
}


// std/gfx3d custom shaders, emitted only for a program that asks for one.
// Its own block for the reason the .obj reader is: it brings a file reader, a
// program table, a small GLSL translator and the driver's info logs, and a
// program drawing with the shader gfx3d ships needs none of that.
//
// Comes after the runtime, because it swaps the very globals the drawing code
// reads its attribute and uniform locations out of.
//
// Everything here is the OpenGL 3.3 core path -- __nexa_g33 and its locations
// -- because that is the only context with a shader this can replace. That
// path is one piece of code on every native platform, not Windows's alone; a
// browser build has no core context at all, so there the four calls are
// present and answer "no".
inline std::string gfx3dShaderCpp() {
    return R"NEXA_GFX3D(
#if !defined(NEXA_WASM)
#define NEXA_G3_SHADERS 8

struct __nexa_G3Shader {
    __nexa_GLuint prog;
    __nexa_GLint u_mvp, a_pos, a_col, a_uv, u_tex, u_texon;
};
static __nexa_G3Shader __nexa_g3_shaders[NEXA_G3_SHADERS];
static int __nexa_g3_shader_n = 0;
static __nexa_G3Shader __nexa_g3_shader_builtin;
static int __nexa_g3_shader_active = 0;   // 0 is the built-in
static std::string __nexa_g3_shader_log;  // what the driver last said
#if defined(_WIN32)
// gfx3d.shader_set on Vulkan: which of the sixteen pushed floats a name means.
// Filled in the order the program first sets them and never reordered, so a
// shader can count on uUser[0] staying what it was.
static std::string __nexa_g3_vk_names[16];
static int __nexa_g3_vk_slots = 0;
#endif

static std::string __nexa_g3_slurp(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

// --- the dialect ------------------------------------------------------------
//
// gfx3d's own shaders are written twice: once in the browser profile
// (attribute / varying / precision / texture2D / gl_FragColor) for the ES and
// legacy paths, and once as #version 330 core (in / out) for this one. The
// reference describes the first, and so does every shader anyone has written
// against gfx3d, but a 3.3 core context will not compile a word of it.
//
// So a shader is taken in either dialect. One that already names a #version is
// compiled as written -- only its leading comments are moved below the
// directive, because #version has to be the first thing the compiler sees, and
// comments at the top of a file are the normal way to write one. Anything else
// is translated.

static int __nexa_g3_ident_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

// Whole words only: "attribute" must not match inside "attributes", and
// "texture2D" must not match inside a name someone chose.
static void __nexa_g3_sub_word(std::string& s, const std::string& from, const std::string& to) {
    size_t at = 0;
    while ((at = s.find(from, at)) != std::string::npos) {
        const int beforeOk = (at == 0) || !__nexa_g3_ident_char(s[at - 1]);
        const size_t end = at + from.size();
        const int afterOk = (end >= s.size()) || !__nexa_g3_ident_char(s[end]);
        if (beforeOk && afterOk) {
            s.replace(at, from.size(), to);
            at += to.size();
        } else {
            at = end;
        }
    }
}

// The first line that is neither blank nor a comment, so a #version below a
// comment header is still found. Block comments are followed to their end.
static size_t __nexa_g3_first_code(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') i++;
            continue;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            const size_t end = s.find("*/", i + 2);
            if (end == std::string::npos) return s.size();
            i = end + 2;
            continue;
        }
        return i;
    }
    return s.size();
}

static std::string __nexa_g3_glsl_330(const std::string& src, int isVertex) {
    const size_t code = __nexa_g3_first_code(src);
    if (src.compare(code, 8, "#version") == 0) {
        // Written for this context already. The directive goes first and the
        // header comments follow it, so nothing the author wrote is lost.
        const size_t eol = src.find('\n', code);
        const std::string directive = src.substr(code, (eol == std::string::npos ? src.size() : eol) - code);
        std::string rest = src.substr(0, code);
        if (eol != std::string::npos) rest += src.substr(eol + 1);
        return directive + "\n" + rest;
    }
    std::string out = src;
    __nexa_g3_sub_word(out, "attribute", "in");
    __nexa_g3_sub_word(out, "varying", isVertex ? "out" : "in");
    __nexa_g3_sub_word(out, "texture2D", "texture");
    // gl_FragColor is gone from core; one declared output takes its place. The
    // name may not begin with __, which is reserved.
    const int hadFrag = out.find("gl_FragColor") != std::string::npos;
    __nexa_g3_sub_word(out, "gl_FragColor", "nexa_FragColor");
    // "precision mediump float;" and friends are an ES idea. A desktop driver
    // warns about every one of them, so they are dropped rather than passed on.
    std::string stripped;
    size_t at = 0;
    while (at <= out.size()) {
        size_t eol = out.find('\n', at);
        if (eol == std::string::npos) eol = out.size();
        std::string line = out.substr(at, eol - at);
        size_t ws = line.find_first_not_of(" \t");
        const int isPrecision = ws != std::string::npos && line.compare(ws, 10, "precision ") == 0;
        if (!isPrecision) {
            stripped += line;
            if (eol < out.size()) stripped += "\n";
        }
        if (eol >= out.size()) break;
        at = eol + 1;
    }
    std::string head = "#version 330 core\n";
    if (!isVertex && hadFrag) head += "out vec4 nexa_FragColor;\n";
    return head + stripped;
}

// SPIR-V begins with 0x07230203, so what a file holds is a question the file
// answers -- better than trusting an extension, and it is what tells a .spv
// handed to OpenGL apart from GLSL handed to Vulkan.
static int __nexa_g3_is_spirv(const std::string& b) {
    if (b.size() < 4 || (b.size() % 4) != 0) return 0;
    const unsigned char* u = (const unsigned char*)b.data();
    const unsigned w = (unsigned)u[0] | ((unsigned)u[1] << 8) | ((unsigned)u[2] << 16) | ((unsigned)u[3] << 24);
    return w == 0x07230203u;
}

// Copied rather than cast: a std::string's bytes need not be aligned for
// uint32_t, and the driver is handed words.
static std::vector<unsigned int> __nexa_g3_spirv_words(const std::string& b) {
    std::vector<unsigned int> w(b.size() / 4);
    if (!w.empty()) std::memcpy(w.data(), b.data(), w.size() * 4);
    return w;
}

// The name NexaC gives the textured twin: the same path with .tex before the
// .spv, so one lives beside the other and neither needs a second lookup rule.
static std::string __nexa_g3_tex_twin(const std::string& spv) {
    if (spv.size() > 4 && spv.compare(spv.size() - 4, 4, ".spv") == 0) {
        return spv.substr(0, spv.size() - 4) + ".tex.spv";
    }
    return spv + ".tex.spv";
}

static std::string __nexa_g3_shader_info(__nexa_GLuint obj, int isProgram) {
    char log[1024];
    __nexa_GLsizei len = 0;
    log[0] = 0;
    if (isProgram) __nexa_g33.GetProgramInfoLog(obj, (__nexa_GLsizei)sizeof(log) - 1, &len, log);
    else           __nexa_g33.GetShaderInfoLog(obj, (__nexa_GLsizei)sizeof(log) - 1, &len, log);
    if (len < 0) len = 0;
    if (len > (__nexa_GLsizei)sizeof(log) - 1) len = (__nexa_GLsizei)sizeof(log) - 1;
    log[len] = 0;
    return std::string(log);
}

static __nexa_GLuint __nexa_g3_compile_logged(__nexa_GLenum kind, const std::string& src,
                                              const char* what) {
    __nexa_GLuint sh = __nexa_g33.CreateShader(kind);
    if (!sh) {
        __nexa_g3_shader_log = std::string(what) + ": the driver would not make a shader object";
        return 0;
    }
    const char* p = src.c_str();
    __nexa_g33.ShaderSource(sh, 1, &p, nullptr);
    __nexa_g33.CompileShader(sh);
    __nexa_GLint ok = 0;
    __nexa_g33.GetShaderiv(sh, NEXA_GL_COMPILE_STATUS, &ok);
    if (!ok) {
        __nexa_g3_shader_log = std::string(what) + ": " + __nexa_g3_shader_info(sh, 0);
        __nexa_g33.DeleteShader(sh);
        return 0;
    }
    return sh;
}

static int __nexa_gfx3d_shader(const std::string& vertPath, const std::string& fragPath) {
    __nexa_g3_shader_log.clear();
    if (!__nexa_g3.ready) {
        __nexa_g3_shader_log = "no window open yet; call gfx3d.open first";
        return 0;
    }
#if defined(_WIN32)
    // Vulkan is the other renderer with a shader to replace. It takes SPIR-V,
    // so nothing is compiled here: the words go to the driver as they arrive.
    if (__nexa_g3.vulkan) {
        // Given GLSL, look for the .spv beside it -- which is what NexaC leaves
        // there when it compiled the program's shaders at build time. That way
        // one path in the source works on both renderers: the driver compiles
        // the GLSL on OpenGL, and the compiled twin is picked up here.
        std::string vp = vertPath, fp = fragPath;
        std::string vraw = __nexa_g3_slurp(vp);
        if (!vraw.empty() && !__nexa_g3_is_spirv(vraw)) {
            const std::string alt = __nexa_g3_slurp(vp + ".spv");
            if (__nexa_g3_is_spirv(alt)) { vp += ".spv"; vraw = alt; }
        }
        if (vraw.empty()) { __nexa_g3_shader_log = "cannot read " + vp; return 0; }
        std::string fraw = __nexa_g3_slurp(fp);
        if (!fraw.empty() && !__nexa_g3_is_spirv(fraw)) {
            const std::string alt = __nexa_g3_slurp(fp + ".spv");
            if (__nexa_g3_is_spirv(alt)) { fp += ".spv"; fraw = alt; }
        }
        if (fraw.empty()) { __nexa_g3_shader_log = "cannot read " + fp; return 0; }
        if (!__nexa_g3_is_spirv(vraw) || !__nexa_g3_is_spirv(fraw)) {
            __nexa_g3_shader_log =
                "no compiled shader for Vulkan: this is GLSL, and no .spv was found beside it. "
                "NexaC builds those as part of the build, so this usually means it had no SPIR-V "
                "compiler when the program was built -- install the Vulkan SDK (or glslang-tools) "
                "and build again, or compile them yourself with "
                "glslangValidator -V shader.vert -o shader.vert.spv -- though a shader written "
                "the way the reference describes needs no hand-compiling: NexaC translates it "
                "and does that itself. See Examples/shaders/wave.vert";
            return 0;
        }
        if (__nexa_g3_shader_n >= NEXA_G3_SHADERS) {
            __nexa_g3_shader_log = "no room for another shader";
            return 0;
        }
        const std::vector<unsigned int> vw = __nexa_g3_spirv_words(vraw);
        const std::vector<unsigned int> fw = __nexa_g3_spirv_words(fraw);
        // The textured pipelines need their own pair: a sampler and a uv the
        // untextured ones have no way to supply. NexaC writes those as .tex.spv
        // beside the others when it translated the shader; a shader handed over
        // as Vulkan GLSL has no twin, and then the one pair serves both -- it
        // simply cannot read a texture.
        const std::string traw[2] = {
            __nexa_g3_slurp(__nexa_g3_tex_twin(vp)),
            __nexa_g3_slurp(__nexa_g3_tex_twin(fp)),
        };
        const bool haveTex = __nexa_g3_is_spirv(traw[0]) && __nexa_g3_is_spirv(traw[1]);
        const std::vector<unsigned int> tvw = __nexa_g3_spirv_words(haveTex ? traw[0] : vraw);
        const std::vector<unsigned int> tfw = __nexa_g3_spirv_words(haveTex ? traw[1] : fraw);
        if (!nexa_vk14::custom_up(vw.data(), vw.size() * 4, fw.data(), fw.size() * 4,
                                  tvw.data(), tvw.size() * 4, tfw.data(), tfw.size() * 4,
                                  haveTex ? 1 : 0)) {
            __nexa_g3_shader_log =
                "the Vulkan driver would not build a pipeline from those modules. A custom shader "
                "has to match the one it replaces: a vertex of position then colour at locations 0 "
                "and 1, and the push-constant block. Write it in the dialect the reference "
                "describes and NexaC translates it for you; see Examples/shaders/wave.vert";
            return 0;
        }
        // One slot, so the handle means the same thing on both renderers. The
        // pipelines themselves live in the scene, which owns and frees them.
        __nexa_g3_shaders[__nexa_g3_shader_n].prog = 0;
        __nexa_g3_shader_n++;
        return __nexa_g3_shader_n;
    }
#endif
    if (!__nexa_g3.core33) {
        __nexa_g3_shader_log =
            "this window is running legacy OpenGL, which has no shader to replace; ask for one "
            "with gfx3d.renderer(\"opengl 3.3\") before gfx3d.open";
        return 0;
    }
    if (__nexa_g3_shader_n >= NEXA_G3_SHADERS) {
        __nexa_g3_shader_log = "no room for another shader";
        return 0;
    }
    // Remember the built-in before there is any chance of it being swapped
    // out, so gfx3d.use_shader(0) can put it back. Until the first custom
    // shader exists the bound program is the built-in, which is what makes
    // this the right moment and keeps the drawing code free of any mention of
    // the shader table.
    if (!__nexa_g3_shader_builtin.prog) {
        __nexa_g3_shader_builtin.prog = __nexa_g33_prog;
        __nexa_g3_shader_builtin.u_mvp = __nexa_g33_u_mvp;
        __nexa_g3_shader_builtin.a_pos = __nexa_g33_a_pos;
        __nexa_g3_shader_builtin.a_col = __nexa_g33_a_col;
        __nexa_g3_shader_builtin.a_uv = __nexa_g33_a_uv;
        __nexa_g3_shader_builtin.u_texon = __nexa_g33_u_texon;
    }
    const std::string vraw = __nexa_g3_slurp(vertPath);
    if (vraw.empty()) {
        __nexa_g3_shader_log = "cannot read " + vertPath;
        return 0;
    }
    const std::string fraw = __nexa_g3_slurp(fragPath);
    if (fraw.empty()) {
        __nexa_g3_shader_log = "cannot read " + fragPath;
        return 0;
    }
    if (__nexa_g3_is_spirv(vraw) || __nexa_g3_is_spirv(fraw)) {
        __nexa_g3_shader_log =
            "that is compiled SPIR-V, which Vulkan takes; this window is running OpenGL 3.3, whose "
            "driver compiles GLSL. Hand it the .vert and .frag themselves";
        return 0;
    }
    __nexa_GLuint vs = __nexa_g3_compile_logged(NEXA_GL_VERTEX_SHADER,
                                                __nexa_g3_glsl_330(vraw, 1), "vertex shader");
    if (!vs) return 0;
    __nexa_GLuint fs = __nexa_g3_compile_logged(NEXA_GL_FRAGMENT_SHADER,
                                                __nexa_g3_glsl_330(fraw, 0), "fragment shader");
    if (!fs) { __nexa_g33.DeleteShader(vs); return 0; }
    __nexa_GLuint prog = __nexa_g33.CreateProgram();
    if (!prog) {
        __nexa_g3_shader_log = "the driver would not make a program";
        __nexa_g33.DeleteShader(vs); __nexa_g33.DeleteShader(fs);
        return 0;
    }
    __nexa_g33.AttachShader(prog, vs);
    __nexa_g33.AttachShader(prog, fs);
    __nexa_g33.LinkProgram(prog);
    __nexa_GLint ok = 0;
    __nexa_g33.GetProgramiv(prog, NEXA_GL_LINK_STATUS, &ok);
    __nexa_g33.DeleteShader(vs);
    __nexa_g33.DeleteShader(fs);
    if (!ok) {
        __nexa_g3_shader_log = std::string("link: ") + __nexa_g3_shader_info(prog, 1);
        return 0;
    }
    __nexa_G3Shader& e = __nexa_g3_shaders[__nexa_g3_shader_n];
    e.prog = prog;
    // Absent names come back as -1, which the drawing code already treats as
    // "this program does not want that one".
    e.u_mvp = __nexa_g33.GetUniformLocation(prog, "uMVP");
    e.a_pos = __nexa_g33.GetAttribLocation(prog, "aPos");
    e.a_col = __nexa_g33.GetAttribLocation(prog, "aCol");
    e.a_uv = __nexa_g33.GetAttribLocation(prog, "aUV");
    e.u_tex = __nexa_g33.GetUniformLocation(prog, "uTex");
    e.u_texon = __nexa_g33.GetUniformLocation(prog, "uTexOn");
    __nexa_g3_shader_n++;
    return __nexa_g3_shader_n;  // 1-based, so 0 stays "the built-in"
}

static void __nexa_g3_shader_bind(const __nexa_G3Shader& e) {
    __nexa_g33_prog = e.prog;
    __nexa_g33_u_mvp = e.u_mvp;
    __nexa_g33_a_pos = e.a_pos;
    __nexa_g33_a_col = e.a_col;
    __nexa_g33_a_uv = e.a_uv;
    __nexa_g33_u_texon = e.u_texon;
    __nexa_g33.UseProgram(e.prog);
    if (e.u_tex >= 0) __nexa_g33.Uniform1i(e.u_tex, 0);
}

static int __nexa_gfx3d_use_shader(int id) {
    if (!__nexa_g3.ready) return 0;
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        if (id == 0) return nexa_vk14::custom_use(0);
        if (id < 1 || id > __nexa_g3_shader_n) return 0;
        return nexa_vk14::custom_use(1);
    }
#endif
    if (!__nexa_g3.core33) return 0;
    if (id == 0) {
        if (!__nexa_g3_shader_builtin.prog) return 1;   // never left it
        __nexa_g3_shader_bind(__nexa_g3_shader_builtin);
        __nexa_g3_shader_active = 0;
        return 1;
    }
    if (id < 1 || id > __nexa_g3_shader_n) return 0;
    __nexa_g3_shader_bind(__nexa_g3_shaders[id - 1]);
    __nexa_g3_shader_active = id;
    return 1;
}

// One number into a named uniform of one shader, whether or not it is the one
// being drawn with: the program is bound for the write and the drawing one put
// back, so the order a program sets things in does not matter.
static int __nexa_gfx3d_shader_set(int id, const std::string& name, double v) {
    if (!__nexa_g3.ready) return 0;
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        if (id < 1 || id > __nexa_g3_shader_n) return 0;
        // There is no uniform to look up by name on Vulkan: a custom shader
        // reads the sixteen floats this renderer pushes after the transform.
        // A name takes the next free slot the first time it is set, so one
        // value is uUser[0].x, and more than one go in the order the program
        // first wrote them.
        int slot = -1;
        for (int i = 0; i < __nexa_g3_vk_slots; ++i) {
            if (name == __nexa_g3_vk_names[i]) { slot = i; break; }
        }
        if (slot < 0) {
            if (__nexa_g3_vk_slots >= 15) {
                // The sixteenth is uTexOn, which the renderer writes.
                __nexa_g3_shader_log = "a Vulkan shader has fifteen value slots and all are taken";
                return 0;
            }
            slot = __nexa_g3_vk_slots++;
            __nexa_g3_vk_names[slot] = name;
        }
        return nexa_vk14::custom_set(slot, (float)v);
    }
#endif
    if (!__nexa_g3.core33) return 0;
    if (id < 1 || id > __nexa_g3_shader_n) return 0;
    const __nexa_G3Shader& e = __nexa_g3_shaders[id - 1];
    const __nexa_GLint at = __nexa_g33.GetUniformLocation(e.prog, name.c_str());
    if (at < 0) return 0;
    __nexa_g33.UseProgram(e.prog);
    __nexa_g33.Uniform1f(at, (__nexa_GLfloat)v);
    if (__nexa_g3_shader_active != id) __nexa_g33.UseProgram(__nexa_g33_prog);
    return 1;
}

static std::string __nexa_gfx3d_shader_error(void) { return __nexa_g3_shader_log; }
#else
// A browser build draws through the ES path, which has no core context and so
// no shader of this kind to replace. The calls exist and say so.
static std::string __nexa_g3_shader_log =
    "a browser build has no OpenGL 3.3 context, so there is no custom shader to compile";
static int __nexa_gfx3d_shader(const std::string&, const std::string&) { return 0; }
static int __nexa_gfx3d_use_shader(int) { return 0; }
static int __nexa_gfx3d_shader_set(int, const std::string&, double) { return 0; }
static std::string __nexa_gfx3d_shader_error(void) { return __nexa_g3_shader_log; }
#endif
)NEXA_GFX3D";
}

// std/gfx3d model loading: Wavefront .obj, parsed here rather than linked.
//
// Emitted only for a program that calls gfx3d.model or gfx3d.draw, which is
// why it is a block of its own rather than part of the runtime above. The rest
// of gfx3d is one piece and is not sliced -- there is nothing in a renderer
// worth taking apart -- but this brings <vector> and a file parser that
// nothing else in the module needs, and a program drawing a spinning cube
// should not carry a format reader for a format it never mentions.
//
// .obj because it is the one interchange format that is plain text and can be
// read in a page of code. No library, for the reason there is no GL header
// here: a -dev package between a user and a model on screen is the thing this
// compiler exists to avoid.
//
// WHAT IS READ, and it is a short list: v, vt, vn, and f. Positions, texture
// coordinates, normals, and which corners make a face. Everything else in the
// format -- usemtl,
// mtllib, o, g, s, and any line beginning with anything else -- is skipped
// without complaint, because a model that names a material this renderer has
// no way to honour is still a model whose shape can be drawn.
//
// Faces may have any number of corners and are fanned into triangles from the
// first one. That is right for the convex faces an exporter emits and wrong
// for a concave one, which is a trade the format itself encourages: almost
// everything real is triangles or quads already.
// gfx3d.texture. Decoding is std/gfx's -- gfxImageDecoderCpp, the same code
// gfx.image runs, emitted between these two -- so a PNG reads the same in a
// 3D window as in a 2D one, and a program using both carries one decoder.
// First the system headers that decoder is written against, which a 3D-only
// program has not otherwise included.
inline std::string gfx3dTextureHeadersCpp() {
    return R"NEXA_GFX3D(
#include <cstdio>
#include <cstring>
#if defined(_WIN32)
#include <objbase.h>
#include <wincodec.h>
#elif defined(__APPLE__)
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#endif
)NEXA_GFX3D";
}

inline std::string gfx3dTextureCpp() {
    return R"NEXA_GFX3D(
// --- gfx3d.texture ------------------------------------------------------------

// A side length a texture can have: a power of two, at most 2048. Rounded up,
// so a picture loses nothing to the resize unless it is bigger than that.
static int __nexa_g3_tex_side(int n) {
    int p = 1;
    while (p < n && p < 2048) p <<= 1;
    return p;
}

// Loading needs no window, as gfx3d.model needs none. The same path twice is
// the same texture, as it is for gfx.image.
static int __nexa_gfx3d_texture(const std::string& path) {
    if (path.empty()) return 0;
    if (__nexa_g3_texs.empty()) {
        __nexa_g3_texs.emplace_back();
        __nexa_g3_tex_paths.push_back("");
    }
    for (size_t i = 1; i < __nexa_g3_tex_paths.size(); i++) {
        if (__nexa_g3_tex_paths[i] == path) return (int)i;
    }
    std::string bytes = __nexa_gfx_read_file(path);
    if (bytes.empty()) return 0;
    int w = 0, h = 0;
    unsigned char* px = nullptr;
    if (!__nexa_gfx_decode_rgba((const unsigned char*)bytes.data(), (int)bytes.size(), &w, &h, &px) || !px) {
        return 0;
    }
    __nexa_G3Tex t;
    t.w = __nexa_g3_tex_side(w);
    t.h = __nexa_g3_tex_side(h);
    t.px.resize((size_t)t.w * t.h * 4);
    if (t.w == w && t.h == h) {
        std::memcpy(t.px.data(), px, t.px.size());
    } else {
        // Bilinear, sampling the source at the centre of each new pixel.
        for (int y = 0; y < t.h; y++) {
            float fy = ((float)y + 0.5f) * (float)h / (float)t.h - 0.5f;
            if (fy < 0.0f) fy = 0.0f;
            int y0 = (int)fy;
            if (y0 > h - 1) y0 = h - 1;
            const int y1 = (y0 + 1 < h) ? y0 + 1 : y0;
            const float ay = fy - (float)y0;
            for (int x = 0; x < t.w; x++) {
                float fx = ((float)x + 0.5f) * (float)w / (float)t.w - 0.5f;
                if (fx < 0.0f) fx = 0.0f;
                int x0 = (int)fx;
                if (x0 > w - 1) x0 = w - 1;
                const int x1 = (x0 + 1 < w) ? x0 + 1 : x0;
                const float ax = fx - (float)x0;
                for (int c = 0; c < 4; c++) {
                    const float top = px[((size_t)y0 * w + x0) * 4 + c] * (1.0f - ax) + px[((size_t)y0 * w + x1) * 4 + c] * ax;
                    const float bot = px[((size_t)y1 * w + x0) * 4 + c] * (1.0f - ax) + px[((size_t)y1 * w + x1) * 4 + c] * ax;
                    t.px[((size_t)y * t.w + x) * 4 + c] = (unsigned char)(top * (1.0f - ay) + bot * ay + 0.5f);
                }
            }
        }
    }
    delete[] px;
    for (size_t i = 3; i < t.px.size(); i += 4) {
        if (t.px[i] < 128) { t.cutout = 1; break; }
    }
    __nexa_g3_texs.push_back(std::move(t));
    __nexa_g3_tex_paths.push_back(path);
    return (int)__nexa_g3_texs.size() - 1;
}
)NEXA_GFX3D";
}

// A sphere flattened along an axis. squash 0 is the ordinary sphere. Emitted
// only for gfx3d.ellipsoid, so a program that draws round spheres does not
// carry it. The stretch goes through the same axis draw the capsule uses,
// which keeps the shading normal perpendicular to the squashed surface.
inline std::string gfx3dEllipsoidCpp() {
    return R"EL(
static void __nexa_gfx3d_ellipsoid(double x, double y, double z,
    double nx, double ny, double nz, double rad, double squash, int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    if (rad < 0.0) rad = -rad;
    float sq = (float)squash;
    // Below zero is a stretch rather than a squash: the other half of a soft
    // body's swing, where it thins across the axis and draws out along it. A
    // body that only ever flattened never looked soft, just pressed.
    if (sq < -0.6f) sq = -0.6f;
    if (sq > 0.72f) sq = 0.72f;
    // squash is the fraction of the radius pressed in along the axis, so a
    // body whose centre has already sunk by that much sits on the contact.
    float flat = 1.f - sq;
    if (flat < 0.28f) flat = 0.28f;
    float bulge = 1.f / sqrtf(flat);
    float along = (float)rad * flat;
    float across = (float)rad * bulge;
    float d0 = (float)nx, d1 = (float)ny, d2 = (float)nz;
    float L = sqrtf(d0 * d0 + d1 * d1 + d2 * d2);
    const float mag = sq < 0.f ? -sq : sq;
    if (L < 1e-4f || mag < 0.02f) {
        __nexa_gfx3d_sphere(x, y, z, rad, r, g, b);
        return;
    }
    float d[3] = {d0 / L, d1 / L, d2 / L};
    float u[3], v[3];
    __nexa_g3_basis(d, u, v);
    float o[3] = {(float)x, (float)y, (float)z};
    if (__nexa_g3_mesh_draw_axis(__nexa_g3_sphere_mesh(), (float)r, (float)g, (float)b,
                                 o, u, v, d, across, along)) return;
    __nexa_gfx3d_sphere(x, y, z, rad, r, g, b);
}
)EL";
}

inline std::string gfx3dModelCpp() {
    return R"NEXA_GFX3D(
// --- models -----------------------------------------------------------------

#include <vector>
#include <cstdio>
#include <cstdlib>

// A loaded model is triangles and nothing else. Positions and normals are kept
// nine floats to a triangle -- three corners of three -- rather than indexed,
// because the batch below wants corners one at a time anyway and an index
// would only be unwound again on the way there.
//
// centre and inv are worked out once at load. Every .obj is authored at
// whatever scale its author felt like, so the model is centred on its bounding
// box and divided by its longest side as it is drawn: gfx3d.draw's scale is
// then a size in world units, and draw(id, 0,0,0, 2.0, ...) puts a model in
// the same two-unit space gfx3d.cube(0,0,0, 2.0, ...) would fill, whatever the
// file said. Dividing by one number keeps the proportions; it is the shape
// that is preserved, not the numbers.
struct __nexa_G3Model {
    std::vector<float> p;
    std::vector<float> n;
    // Two floats a corner, t counted from the image's top; empty when the file
    // gave no texture coordinates at all.
    std::vector<float> t;
    float cx, cy, cz;
    float inv;
    // The same triangles centred and sized to 1, with unit normals, built the
    // first time the model is drawn; gfx3d.draw places them with a matrix.
    __nexa_G3Mesh mesh;
};

// Slot 0 is the reserved "no model" entry, so handles start at 1 and 0 is
// never valid -- the same shape as the image and sound tables.
static std::vector<__nexa_G3Model> __nexa_g3_models;
static std::vector<std::string> __nexa_g3_model_paths;

// One corner of a face: "12", "12/3", "12/3/4" or "12//4" -- the position, the
// texture coordinate and the normal. Any index may be negative, which in .obj
// counts back from the end of what has been read so far rather than forward
// from the start.
static void __nexa_g3_obj_ref(const char* t, int* vi, int* ti, int* ni) {
    char* end;
    *vi = (int)std::strtol(t, &end, 10);
    *ti = 0;
    *ni = 0;
    if (*end != '/') return;
    end++;
    if (*end != '/') *ti = (int)std::strtol(end, &end, 10);
    if (*end != '/') return;
    end++;
    *ni = (int)std::strtol(end, &end, 10);
}

// Resolves an .obj index against a list that holds `per` floats an entry.
// Returns the float offset, or -1 for an index that names nothing.
static long __nexa_g3_obj_at(int idx, size_t have, int per = 3) {
    long i;
    if (idx > 0) i = idx - 1;
    else if (idx < 0) i = (long)(have / per) + idx;
    else return -1;
    if (i < 0) return -1;
    if ((size_t)(i * per + per - 1) >= have) return -1;
    return i * per;
}

static int __nexa_g3_obj_load(const char* path, __nexa_G3Model* m) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return 0;

    std::vector<float> vs;
    std::vector<float> vts;
    std::vector<float> vns;
    char line[4096];

    while (std::fgets(line, sizeof(line), f)) {
        // A line longer than the buffer would otherwise be parsed as two, and
        // its tail read as a fresh statement. Drop the remainder instead.
        size_t len = std::strlen(line);
        if (len > 0 && line[len - 1] != '\n' && !std::feof(f)) {
            int c;
            while ((c = std::fgetc(f)) != EOF && c != '\n') { }
        }

        const char* s = line;
        while (*s == ' ' || *s == '\t') s++;

        if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t')) {
            char* end;
            float x = std::strtof(s + 1, &end);
            float y = std::strtof(end, &end);
            float z = std::strtof(end, &end);
            vs.push_back(x); vs.push_back(y); vs.push_back(z);
            continue;
        }
        if (s[0] == 'v' && s[1] == 't' && (s[2] == ' ' || s[2] == '\t')) {
            char* end;
            float u = std::strtof(s + 2, &end);
            float v = std::strtof(end, &end);
            // .obj counts v up from the image's bottom; the textures here are
            // kept top row first.
            vts.push_back(u); vts.push_back(1.0f - v);
            continue;
        }
        if (s[0] == 'v' && s[1] == 'n' && (s[2] == ' ' || s[2] == '\t')) {
            char* end;
            float x = std::strtof(s + 2, &end);
            float y = std::strtof(end, &end);
            float z = std::strtof(end, &end);
            vns.push_back(x); vns.push_back(y); vns.push_back(z);
            continue;
        }
        if (!(s[0] == 'f' && (s[1] == ' ' || s[1] == '\t'))) continue;

        // The corners of this face, in the order written.
        int fv[64];
        int ft[64];
        int fn[64];
        int nc = 0;
        const char* t = s + 1;
        while (*t && nc < 64) {
            while (*t == ' ' || *t == '\t' || *t == '\r' || *t == '\n') t++;
            if (!*t) break;
            __nexa_g3_obj_ref(t, &fv[nc], &ft[nc], &fn[nc]);
            if (fv[nc] != 0) nc++;
            while (*t && *t != ' ' && *t != '\t' && *t != '\r' && *t != '\n') t++;
        }
        if (nc < 3) continue;

        // Fanned from the first corner.
        for (int k = 1; k + 1 < nc; k++) {
            const int idx[3] = { 0, k, k + 1 };
            float px[3], py[3], pz[3];
            int ok = 1;
            for (int c = 0; c < 3; c++) {
                const long at = __nexa_g3_obj_at(fv[idx[c]], vs.size());
                if (at < 0) { ok = 0; break; }
                px[c] = vs[(size_t)at];
                py[c] = vs[(size_t)at + 1];
                pz[c] = vs[(size_t)at + 2];
            }
            if (!ok) continue;

            // The face's own normal, for any corner the file did not give one.
            // Left at whatever length the cross product came out: the shading
            // divides by it anyway, so normalising here would be a square root
            // per triangle to arrive at the same colour. A degenerate triangle
            // keeps the zero it produces, and the shading reads that as no
            // direction rather than dividing by a length of nothing.
            const float ux = px[1] - px[0], uy = py[1] - py[0], uz = pz[1] - pz[0];
            const float vx = px[2] - px[0], vy = py[2] - py[0], vz = pz[2] - pz[0];
            const float fnx = uy * vz - uz * vy;
            const float fny = uz * vx - ux * vz;
            const float fnz = ux * vy - uy * vx;

            for (int c = 0; c < 3; c++) {
                m->p.push_back(px[c]);
                m->p.push_back(py[c]);
                m->p.push_back(pz[c]);
                const long at = __nexa_g3_obj_at(fn[idx[c]], vns.size());
                if (at >= 0) {
                    m->n.push_back(vns[(size_t)at]);
                    m->n.push_back(vns[(size_t)at + 1]);
                    m->n.push_back(vns[(size_t)at + 2]);
                } else {
                    m->n.push_back(fnx);
                    m->n.push_back(fny);
                    m->n.push_back(fnz);
                }
                if (!vts.empty()) {
                    const long ta = __nexa_g3_obj_at(ft[idx[c]], vts.size(), 2);
                    m->t.push_back(ta >= 0 ? vts[(size_t)ta] : 0.0f);
                    m->t.push_back(ta >= 0 ? vts[(size_t)ta + 1] : 0.0f);
                }
            }
        }
    }
    std::fclose(f);
    if (m->p.empty()) return 0;

    // The bounding box, and the one number that turns any authored scale into
    // world units.
    float lo[3] = { m->p[0], m->p[1], m->p[2] };
    float hi[3] = { m->p[0], m->p[1], m->p[2] };
    for (size_t i = 0; i + 2 < m->p.size(); i += 3) {
        for (int k = 0; k < 3; k++) {
            if (m->p[i + k] < lo[k]) lo[k] = m->p[i + k];
            if (m->p[i + k] > hi[k]) hi[k] = m->p[i + k];
        }
    }
    m->cx = (lo[0] + hi[0]) * 0.5f;
    m->cy = (lo[1] + hi[1]) * 0.5f;
    m->cz = (lo[2] + hi[2]) * 0.5f;
    float span = hi[0] - lo[0];
    if (hi[1] - lo[1] > span) span = hi[1] - lo[1];
    if (hi[2] - lo[2] > span) span = hi[2] - lo[2];
    // A model with no extent at all -- every corner in the same place -- would
    // divide by zero. It has nothing to show either way, so it is left alone.
    m->inv = (span > 1e-9f) ? (1.0f / span) : 1.0f;
    return 1;
}

// Loading needs no window: a program may want its models ready before it opens
// one, exactly as gfx.sound can load before there is a device.
static int __nexa_gfx3d_model(const std::string& path) {
    if (path.empty()) return 0;
    if (__nexa_g3_models.empty()) {
        __nexa_G3Model zero;
        zero.cx = 0.0f; zero.cy = 0.0f; zero.cz = 0.0f; zero.inv = 1.0f;
        __nexa_g3_models.push_back(zero);
        __nexa_g3_model_paths.push_back(std::string());
    }
    // Cached by path, the way gfx.image and gfx.sound are: the same file asked
    // for twice is parsed once and answers with the same handle.
    for (size_t i = 1; i < __nexa_g3_model_paths.size(); i++) {
        if (__nexa_g3_model_paths[i] == path) return (int)i;
    }
    __nexa_G3Model m;
    m.cx = 0.0f; m.cy = 0.0f; m.cz = 0.0f; m.inv = 1.0f;
    if (!__nexa_g3_obj_load(path.c_str(), &m)) return 0;
    __nexa_g3_models.push_back(m);
    __nexa_g3_model_paths.push_back(path);
    return (int)__nexa_g3_models.size() - 1;
}

// How many triangles came out of the file. Mostly a way to ask whether what
// was loaded is the shape that was meant, since a handle only says that
// something parsed.
static int __nexa_gfx3d_model_tris(int id) {
    if (id < 1 || (size_t)id >= __nexa_g3_models.size()) return 0;
    return (int)(__nexa_g3_models[(size_t)id].p.size() / 9);
}

static void __nexa_gfx3d_draw(int id, double x, double y, double z, double scale,
                              int r, int g, int b) {
    if (!__nexa_g3.ready) return;
    if (id < 1 || (size_t)id >= __nexa_g3_models.size()) return;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    __nexa_G3Model& mm = __nexa_g3_models[(size_t)id];
    if (mm.mesh.pos.empty() && !mm.p.empty()) {
        mm.mesh.two_sided = 1;
        const size_t nv = mm.p.size() / 3;
        mm.mesh.pos.resize(nv * 3);
        mm.mesh.nrm.resize(nv * 3);
        for (size_t i = 0; i < nv; i++) {
            mm.mesh.pos[i * 3]     = (mm.p[i * 3] - mm.cx) * mm.inv;
            mm.mesh.pos[i * 3 + 1] = (mm.p[i * 3 + 1] - mm.cy) * mm.inv;
            mm.mesh.pos[i * 3 + 2] = (mm.p[i * 3 + 2] - mm.cz) * mm.inv;
            float nx = mm.n[i * 3], ny = mm.n[i * 3 + 1], nz = mm.n[i * 3 + 2];
            float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            len = (len < 1e-8f) ? 0.0f : 1.0f / len;
            mm.mesh.nrm[i * 3] = nx * len; mm.mesh.nrm[i * 3 + 1] = ny * len; mm.mesh.nrm[i * 3 + 2] = nz * len;
        }
        mm.mesh.uv = mm.t;
    }
    const float fs = (float)scale;
    if (__nexa_g3_mesh_draw(mm.mesh, (float)r, (float)g, (float)b,
                            (float)x, (float)y, (float)z, fs, fs, fs)) return;
    const __nexa_G3Model& m = mm;
    const float s = (float)scale * m.inv;
    // Two-sided, for the reason gfx3d.tri is: which way a face is wound is the
    // file's decision and plenty of exporters are inconsistent about it. Culled
    // like the built-in shapes, a model wound the other way would come out
    // full of holes and look like a bug in this renderer rather than in the
    // model. A closed shape never shows its inside anyway.
    __nexa_g3_batch_begin(1);
    for (size_t i = 0; i + 8 < m.p.size(); i += 9) {
        for (int c = 0; c < 3; c++) {
            const size_t j = i + (size_t)c * 3;
            __nexa_g3_vert_n((m.p[j] - m.cx) * s + (float)x,
                             (m.p[j + 1] - m.cy) * s + (float)y,
                             (m.p[j + 2] - m.cz) * s + (float)z,
                             m.n[j], m.n[j + 1], m.n[j + 2],
                             (float)r, (float)g, (float)b);
        }
    }
    __nexa_g3_batch_end();
}
)NEXA_GFX3D";
}


// std/gfx drawn over a std/gfx3d window: the 2D layer.
//
// A program that includes both modules and opens a gfx3d window can draw on it
// with gfx's own calls -- gfx.rect, gfx.text, gfx.line, gfx.blit, gfx.alpha,
// all of it -- and never call gfx.open. That is the whole of the feature: a
// HUD, a menu, a health bar, a crosshair, written with the 2D library that
// already exists instead of a second one inside gfx3d.
//
// Very little of it is new, because gfx was most of the way there already.
// Its framebuffer carries a real alpha byte, which gfx.transparent uses to let
// the desktop show through wherever nothing has been drawn; and its drawing
// calls only ever needed that framebuffer, never the window. So gfx is handed
// a framebuffer the size of the 3D window, set transparent, with no window of
// its own -- and at each gfx3d.present that framebuffer is laid over the frame
// as one textured quad, blended, so that where gfx drew nothing the 3D scene
// shows through exactly as the desktop would through a see-through gfx window.
// Every rule gfx.transparent already documents holds here unchanged: gfx.clear
// makes the whole layer see-through again, gfx.alpha draws translucently over
// the scene, and an opaque gfx.fill over the whole of it hides the scene.
//
// Only when gfx has no window of its own. A program that called gfx.open has
// somewhere else for its drawing to go and keeps sending it there; the layer
// attaches at gfx3d.open only if gfx is windowless then, and gfx.open called
// afterwards takes gfx back to a window of its own (freeing the framebuffer
// ends the layer -- see __nexa_gfx_free).
//
// One overlay pixel is one window pixel. gfx's integer scale is 1 here, so
// gfx.width() and gfx.height() are the window's own size and gfx3d.mouse_x()
// lands on the same pixel gfx.rect would draw at.
//
// Emitted only for a program that uses both modules AND draws with gfx: one
// that only reaches gfx for, say, gfx.play would otherwise pay for uploading a
// full-window texture every frame to show nothing. Such a program gets the
// empty hooks in gfx3dOverlayStubsCpp instead.
inline std::string gfx3dOverlayCpp() {
    return R"NEXA_GFX3D(
// --- the std/gfx overlay ----------------------------------------------------

static __nexa_GLuint __nexa_g3_ov_tex = 0;
// The texture is a power of two on each side, because OpenGL 1.1 textures have
// to be, and the framebuffer is uploaded into its top-left corner. The texture
// coordinates then stop at w/tw and h/th rather than at 1.
static int __nexa_g3_ov_tw = 0;
static int __nexa_g3_ov_th = 0;

#if !defined(NEXA_WASM)
// The same six vertices the fixed-function path sends with glBegin. Windows
// keeps the pixels BGRA; a core context will not take that as a format, so
// they are uploaded as RGBA and swapped back in the shader.
static void __nexa_g3_core_overlay(int w, int h, int tw, int th, float u, float v) {
    if (!__nexa_g33_ov_prog || !__nexa_gl.GenTextures || !__nexa_gl.TexImage2D ||
        !__nexa_gl.TexSubImage2D || !__nexa_gl.DrawArrays) return;
#if defined(_WIN32)
    const float swap = 1.0f;
#else
    const float swap = 0.0f;
#endif
    if (!__nexa_g3_ov_tex) __nexa_gl.GenTextures(1, &__nexa_g3_ov_tex);
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_ov_tex);
    if (tw != __nexa_g3_ov_tw || th != __nexa_g3_ov_th) {
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_NEAREST);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_NEAREST);
        __nexa_gl.TexImage2D(NEXA_GL_TEXTURE_2D, 0, (__nexa_GLint)NEXA_GL_RGBA, tw, th, 0,
                             NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, nullptr);
        __nexa_g3_ov_tw = tw;
        __nexa_g3_ov_th = th;
    }
    __nexa_gl.TexSubImage2D(NEXA_GL_TEXTURE_2D, 0, 0, 0, w, h,
                            NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, __nexa_g.fb);
    const float quad[24] = {
        -1.0f,  1.0f, 0.0f, 0.0f,
        -1.0f, -1.0f, 0.0f, v,
         1.0f, -1.0f, u,    v,
        -1.0f,  1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, u,    v,
         1.0f,  1.0f, u,    0.0f,
    };
    __nexa_g33.BindVertexArray(__nexa_g33_vao);
    __nexa_g33.UseProgram(__nexa_g33_ov_prog);
    if (__nexa_g33_ov_u_swap >= 0) __nexa_g33.Uniform1f(__nexa_g33_ov_u_swap, swap);
    __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g33_ov_vbo);
    __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)sizeof(quad), quad, NEXA_GL_DYNAMIC_DRAW);
    const __nexa_GLsizei stride = (__nexa_GLsizei)(4 * sizeof(float));
    if (__nexa_g33_ov_a_pos >= 0) {
        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_ov_a_pos);
        __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_ov_a_pos, 2, NEXA_GL_FLOAT, 0, stride, (const void*)0);
    }
    if (__nexa_g33_ov_a_uv >= 0) {
        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_ov_a_uv);
        __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_ov_a_uv, 2, NEXA_GL_FLOAT, 0, stride,
                                       (const void*)(2 * sizeof(float)));
    }
    __nexa_gl.Disable(NEXA_GL_DEPTH_TEST);
    __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    __nexa_gl.Enable(NEXA_GL_BLEND);
    __nexa_gl.BlendFunc(NEXA_GL_SRC_ALPHA, NEXA_GL_ONE_MINUS_SRC_ALPHA);
    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, 6);
    __nexa_gl.Disable(NEXA_GL_BLEND);
    __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);
    if (__nexa_g33_ov_a_pos >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_ov_a_pos);
    if (__nexa_g33_ov_a_uv >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_ov_a_uv);
    if (__nexa_g33_a_pos >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_pos);
    if (__nexa_g33_a_col >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_col);
}
#endif

static int __nexa_g3_ov_pow2(int n) {
    int p = 1;
    while (p < n && p < (1 << 14)) p <<= 1;
    return p;
}

// gfx's framebuffer, sized for this window, with nothing drawn on it yet.
static void __nexa_g3_ov_alloc(int w, int h) {
    delete[] __nexa_g.fb;
    __nexa_g.fb = new unsigned char[(size_t)w * (size_t)h * 4];
    __nexa_g.w = w;
    __nexa_g.h = h;
}

static void __nexa_g3_overlay_open(int w, int h) {
    // gfx has a window of its own, so its drawing already has somewhere to go.
    if (__nexa_g.ready) return;
    __nexa_g3_ov_alloc(w, h);
    __nexa_g.scale = 1;
    __nexa_g.closed = 0;
    __nexa_g.transparent = 1;
    __nexa_g.overlay = 1;
    if (__nexa_g.text_scale < 1) __nexa_g.text_scale = 1;
    // The same fresh start gfx.open gives a new window: fully opaque draws.
    __nexa_gfx_alpha_set(255);
    __nexa_gfx_clear(0, 0, 0);
}

static void __nexa_g3_overlay_frame(int w, int h) {
    if (!__nexa_g.overlay) return;
    // The window can be resized under the program; the layer follows it at
    // the start of the next frame rather than mid-way through one.
    if (w != __nexa_g.w || h != __nexa_g.h) __nexa_g3_ov_alloc(w, h);
    // With transparent set, a clear writes alpha 0: nothing drawn, scene shows.
    __nexa_gfx_clear(0, 0, 0);
}

static void __nexa_g3_overlay_close(void) {
#if defined(NEXA_WASM)
    if (__nexa_g3_ov_tex) glDeleteTextures(1, &__nexa_g3_ov_tex);
#else
    if (__nexa_g3_ov_tex && __nexa_gl.DeleteTextures) __nexa_gl.DeleteTextures(1, &__nexa_g3_ov_tex);
#endif
    __nexa_g3_ov_tex = 0;
    __nexa_g3_ov_tw = 0;
    __nexa_g3_ov_th = 0;
    // Only gfx's framebuffer if it was lent to this window. One belonging to a
    // gfx window of its own is none of gfx3d's business.
    if (__nexa_g.overlay) {
        delete[] __nexa_g.fb;
        __nexa_g.fb = nullptr;
        __nexa_g.overlay = 0;
        __nexa_g.w = 0;
        __nexa_g.h = 0;
    }
}

#if defined(NEXA_WASM)

// WebGL has no fixed-function texturing, so the layer is drawn by a second,
// four-line program: a position straight through, and a texture read.
static __nexa_GLuint __nexa_g3_ov_prog = 0;
static __nexa_GLuint __nexa_g3_ov_vbo = 0;
static __nexa_GLint __nexa_g3_ov_a_pos = -1;
static __nexa_GLint __nexa_g3_ov_a_uv = -1;
static __nexa_GLint __nexa_g3_ov_u_tex = -1;
static int __nexa_g3_ov_broken = 0;

static int __nexa_g3_ov_build(void) {
    if (__nexa_g3_ov_prog) return 1;
    if (__nexa_g3_ov_broken) return 0;
    static const char* vs =
        "attribute vec2 aPos;\n"
        "attribute vec2 aUV;\n"
        "varying vec2 vUV;\n"
        "void main() {\n"
        "  vUV = aUV;\n"
        "  gl_Position = vec4(aPos, 0.0, 1.0);\n"
        "}\n";
    static const char* fs =
        "precision mediump float;\n"
        "uniform sampler2D uTex;\n"
        "varying vec2 vUV;\n"
        "void main() {\n"
        "  gl_FragColor = texture2D(uTex, vUV);\n"
        "}\n";
    __nexa_GLuint v = __nexa_g3_compile(NEXA_GL_VERTEX_SHADER, vs);
    __nexa_GLuint f = __nexa_g3_compile(NEXA_GL_FRAGMENT_SHADER, fs);
    // Built once, and given up on once: a browser that cannot compile this
    // cannot compile it next frame either, and trying every frame would cost
    // the 3D scene its frame rate for a layer that will never appear.
    if (!v || !f) { __nexa_g3_ov_broken = 1; return 0; }
    __nexa_GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    __nexa_GLint ok = 0;
    glGetProgramiv(p, NEXA_GL_LINK_STATUS, &ok);
    glDeleteShader(v);
    glDeleteShader(f);
    if (!ok) { __nexa_g3_ov_broken = 1; return 0; }
    __nexa_g3_ov_prog = p;
    __nexa_g3_ov_a_pos = glGetAttribLocation(p, "aPos");
    __nexa_g3_ov_a_uv = glGetAttribLocation(p, "aUV");
    __nexa_g3_ov_u_tex = glGetUniformLocation(p, "uTex");
    glGenBuffers(1, &__nexa_g3_ov_vbo);
    return 1;
}

#endif

static void __nexa_g3_overlay_present(void) {
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        if (__nexa_g.overlay && __nexa_g.fb && __nexa_g.w > 0 && __nexa_g.h > 0)
            nexa_vk14::set_overlay(__nexa_g.fb, __nexa_g.w, __nexa_g.h);
        return;
    }
#endif
    if (!__nexa_g.overlay || !__nexa_g.fb) return;
    const int w = __nexa_g.w;
    const int h = __nexa_g.h;
    if (w < 1 || h < 1) return;
    const int tw = __nexa_g3_ov_pow2(w);
    const int th = __nexa_g3_ov_pow2(h);
    const float u = (float)w / (float)tw;
    const float v = (float)h / (float)th;

    // Row 0 of gfx's framebuffer is the top of the picture and is uploaded
    // first, so it is texture row 0 -- which therefore belongs on the top edge
    // of the quad. The quad is the whole viewport, corner to corner.
#if defined(NEXA_WASM)
    if (!__nexa_g3_ov_build()) return;
    if (!__nexa_g3_ov_tex) glGenTextures(1, &__nexa_g3_ov_tex);
    glBindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_ov_tex);
    if (tw != __nexa_g3_ov_tw || th != __nexa_g3_ov_th) {
        // NEAREST both ways, and not only because the layer is pixel-exact:
        // the default minifying filter expects mipmaps, and a texture without
        // them samples as black.
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_NEAREST);
        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_NEAREST);
        glTexImage2D(NEXA_GL_TEXTURE_2D, 0, (__nexa_GLint)NEXA_GL_RGBA, tw, th, 0,
                     NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, nullptr);
        __nexa_g3_ov_tw = tw;
        __nexa_g3_ov_th = th;
    }
    glTexSubImage2D(NEXA_GL_TEXTURE_2D, 0, 0, 0, w, h,
                    NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, __nexa_g.fb);

    const float quad[24] = {
        -1.0f,  1.0f, 0.0f, 0.0f,
        -1.0f, -1.0f, 0.0f, v,
         1.0f, -1.0f, u,    v,
        -1.0f,  1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, u,    v,
         1.0f,  1.0f, u,    0.0f,
    };
    glUseProgram(__nexa_g3_ov_prog);
    glUniform1i(__nexa_g3_ov_u_tex, 0);
    glBindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g3_ov_vbo);
    glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)sizeof(quad), quad, NEXA_GL_DYNAMIC_DRAW);
    const __nexa_GLsizei stride = (__nexa_GLsizei)(4 * sizeof(float));
    if (__nexa_g3_ov_a_pos >= 0) {
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_ov_a_pos);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_ov_a_pos, 2, NEXA_GL_FLOAT, 0, stride, (const void*)0);
    }
    if (__nexa_g3_ov_a_uv >= 0) {
        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_ov_a_uv);
        glVertexAttribPointer((__nexa_GLuint)__nexa_g3_ov_a_uv, 2, NEXA_GL_FLOAT, 0, stride,
                              (const void*)(2 * sizeof(float)));
    }
    glDisable(NEXA_GL_DEPTH_TEST);
    glDisable(NEXA_GL_CULL_FACE);
    glEnable(NEXA_GL_BLEND);
    glBlendFunc(NEXA_GL_SRC_ALPHA, NEXA_GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(NEXA_GL_TRIANGLES, 0, 6);
    glDisable(NEXA_GL_BLEND);
    glEnable(NEXA_GL_CULL_FACE);
    glEnable(NEXA_GL_DEPTH_TEST);
    // The next frame's batch enables its own attributes; these would otherwise
    // be left pointing at a six-vertex buffer it knows nothing about.
    if (__nexa_g3_ov_a_pos >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_ov_a_pos);
    if (__nexa_g3_ov_a_uv >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_ov_a_uv);
#else
    if (__nexa_g3.core33) { __nexa_g3_core_overlay(w, h, tw, th, u, v); return; }
    if (!__nexa_gl.GenTextures || !__nexa_gl.BindTexture || !__nexa_gl.TexImage2D ||
        !__nexa_gl.TexSubImage2D || !__nexa_gl.TexParameteri || !__nexa_gl.BlendFunc ||
        !__nexa_gl.TexCoord2f) return;
    // The byte order gfx keeps its pixels in, which is BGRA on Windows because
    // that is what a DIB section wants, and RGBA everywhere else.
#if defined(_WIN32)
    const __nexa_GLenum fmt = NEXA_GL_BGRA;
#else
    const __nexa_GLenum fmt = NEXA_GL_RGBA;
#endif
    if (!__nexa_g3_ov_tex) __nexa_gl.GenTextures(1, &__nexa_g3_ov_tex);
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_ov_tex);
    if (tw != __nexa_g3_ov_tw || th != __nexa_g3_ov_th) {
        // See the WebGL half: without these the texture samples as black.
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_NEAREST);
        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_NEAREST);
        __nexa_gl.TexImage2D(NEXA_GL_TEXTURE_2D, 0, (__nexa_GLint)NEXA_GL_RGBA, tw, th, 0,
                             fmt, NEXA_GL_UNSIGNED_BYTE, nullptr);
        __nexa_g3_ov_tw = tw;
        __nexa_g3_ov_th = th;
    }
    __nexa_gl.TexSubImage2D(NEXA_GL_TEXTURE_2D, 0, 0, 0, w, h, fmt, NEXA_GL_UNSIGNED_BYTE, __nexa_g.fb);

    // Straight into clip space: no camera, no perspective, the viewport's four
    // corners. gfx3d.clear puts the camera back at the start of the next frame.
    static const float I[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    __nexa_gl.MatrixMode(NEXA_GL_PROJECTION);
    __nexa_gl.LoadMatrixf(I);
    __nexa_gl.MatrixMode(NEXA_GL_MODELVIEW);
    __nexa_gl.LoadMatrixf(I);
    __nexa_gl.Disable(NEXA_GL_DEPTH_TEST);
    __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    __nexa_gl.Enable(NEXA_GL_TEXTURE_2D);
    __nexa_gl.Enable(NEXA_GL_BLEND);
    // gfx's pixels are straight colour, not premultiplied, so this is the
    // blend that lays them down as they were drawn.
    __nexa_gl.BlendFunc(NEXA_GL_SRC_ALPHA, NEXA_GL_ONE_MINUS_SRC_ALPHA);
    // White, so the texture is multiplied by nothing.
    __nexa_gl.Color3ub(255, 255, 255);
    __nexa_gl.Begin(NEXA_GL_TRIANGLES);
    __nexa_gl.TexCoord2f(0.0f, 0.0f); __nexa_gl.Vertex3f(-1.0f,  1.0f, 0.0f);
    __nexa_gl.TexCoord2f(0.0f, v);    __nexa_gl.Vertex3f(-1.0f, -1.0f, 0.0f);
    __nexa_gl.TexCoord2f(u,    v);    __nexa_gl.Vertex3f( 1.0f, -1.0f, 0.0f);
    __nexa_gl.TexCoord2f(0.0f, 0.0f); __nexa_gl.Vertex3f(-1.0f,  1.0f, 0.0f);
    __nexa_gl.TexCoord2f(u,    v);    __nexa_gl.Vertex3f( 1.0f, -1.0f, 0.0f);
    __nexa_gl.TexCoord2f(u,    0.0f); __nexa_gl.Vertex3f( 1.0f,  1.0f, 0.0f);
    __nexa_gl.End();
    __nexa_gl.Disable(NEXA_GL_BLEND);
    __nexa_gl.Disable(NEXA_GL_TEXTURE_2D);
    __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);
#endif
}
)NEXA_GFX3D";
}

// The same four hooks, for every gfx3d program that has no 2D layer.
inline std::string gfx3dOverlayStubsCpp() {
    return R"NEXA_GFX3D(
static void __nexa_g3_overlay_open(int w, int h) { (void)w; (void)h; }
static void __nexa_g3_overlay_frame(int w, int h) { (void)w; (void)h; }
static void __nexa_g3_overlay_present(void) {}
static void __nexa_g3_overlay_close(void) {}
)NEXA_GFX3D";
}

}  // namespace nexa
