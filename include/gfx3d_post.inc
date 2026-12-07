// What gfx3d.bloom and the look (gfx3d.rays, exposure, grade, vignette) draw
// with, on every GL renderer: fixed-function OpenGL, OpenGL 3.3 core and
// WebGL. Both are passes over the finished frame -- copy it into a texture,
// draw a rectangle over the screen with a shader reading it, copy again --
// and all three renderers can do that, in three dialects of GLSL and two ways
// of drawing a rectangle. This is the part that differs; the passes
// themselves are written once.
//
// The effects run once a frame: gfx3d.present calls __nexa_g3p_run before the
// std/gfx layer and the swap, and gfx3d.save calls it before reading the frame
// back, so a saved frame is the one the player sees. Whichever comes first
// draws them; the second finds them done.
//
// A program that uses none of these effects carries none of this.

// A fragment shader written once, in GLSL 1.20 (varying, texture2D,
// gl_FragColor), as a C expression picking the dialect the renderer speaks:
// GLSL 3.30 core for OpenGL 3.3 and GLSL ES 1.00 for WebGL 1.
inline std::string gfx3dPostShaderPick(const std::string& fs120) {
    auto swap = [](std::string s, const std::string& from, const std::string& to) {
        for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()))
            s.replace(at, from.size(), to);
        return s;
    };
    auto lit = [](const std::string& fs) {
        std::string out;
        size_t at = 0;
        while (at < fs.size()) {
            size_t nl = fs.find('\n', at);
            if (nl == std::string::npos) nl = fs.size();
            out += "\n        \"" + fs.substr(at, nl - at) + "\\n\"";
            at = nl + 1;
        }
        return out;
    };
    const std::string head = "#version 120\n";
    const std::string body = fs120.compare(0, head.size(), head) == 0 ? fs120.substr(head.size()) : fs120;
    std::string core = "#version 330 core\nout vec4 nexaFrag;\n" + body;
    core = swap(core, "varying ", "in ");
    core = swap(core, "texture2D(", "texture(");
    core = swap(core, "gl_FragColor", "nexaFrag");
    const std::string es =
        "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n" + body;
    return "\n#if defined(NEXA_WASM)" + lit(es) + "\n#else\n        __nexa_g3.core33 ?" + lit(core) +
           "\n        :" + lit(fs120) + "\n#endif\n        ";
}

inline void gfx3dApplyPost(std::string& s, bool bloom, bool rays, bool grade) {
    const bool look = rays || grade;
    if (!bloom && !look) return;
    gfx3dApplyPostVk(s, bloom, look);
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };

    // A window opened again is a new GL context: nothing made in the old one
    // is there, so it is all made again.
    std::string run = std::string(bloom ? "static void __nexa_g3_bloom_lost(void);\n" : "") +
                      (look ? "static void __nexa_g3_look_lost(void);\nstatic int __nexa_g3_look_wanted(void);\n" : "") +
                      (rays ? "static float __nexa_g3_look_sun(float* su, float* sv);\n" : "") +
                      "static unsigned __nexa_g3p_gen = 0;\n"
                      "static void __nexa_g3p_run(void) {\n"
                      "    if (__nexa_g3p_done) return;\n"
                      "    __nexa_g3p_done = 1;\n"
                      "    if (__nexa_g3p_gen != __nexa_g3.ctx_gen) {\n"
                      "        __nexa_g3p_gen = __nexa_g3.ctx_gen;\n"
                      "        __nexa_g3p_state = 0;\n"
                      "        __nexa_g3p_vbo = __nexa_g3p_vao = 0;\n";
    if (bloom) run += "        __nexa_g3_bloom_lost();\n";
    if (look) run += "        __nexa_g3_look_lost();\n";
    run += "    }\n";
    // Vulkan draws them inside its own present, from what is set here.
    run += "#if defined(_WIN32)\n"
           "    if (__nexa_g3.vulkan) {\n"
           "        nexa_vk14::detail::PostParams& vp = nexa_vk14::post_params();\n";
    if (bloom) run +=
           "        vp.bloomOn = __nexa_g3_bloom_on && __nexa_g3_bloom > 0.0f;\n"
           "        vp.bloom = __nexa_g3_bloom;\n";
    if (look) run += "        vp.lookOn = __nexa_g3_look_wanted();\n";
    if (rays) run +=
           "        {\n"
           "            float u = 0.5f, v = 0.5f;\n"
           "            const float fade = __nexa_g3_look_sun(&u, &v);\n"
           "            vp.raysOn = fade > 0.0f;\n"
           "            vp.sunU = u;\n"
           "            vp.sunV = 1.0f - v;  // Vulkan's textures start at the top\n"
           "            vp.ray[0] = __nexa_g3_lr; vp.ray[1] = __nexa_g3_lg; vp.ray[2] = __nexa_g3_lb;\n"
           "            vp.ray[3] = fade > 0.0f ? __nexa_g3_rays * fade * 1.6f : 0.0f;\n"
           "        }\n";
    if (grade) run +=
           "        vp.gradeOn = 1;\n"
           "        vp.grade[0] = __nexa_g3_exposure; vp.grade[1] = __nexa_g3_sat; vp.grade[2] = __nexa_g3_warm;\n"
           "        vp.vig = __nexa_g3_vig;\n";
    run += "        return;\n"
           "    }\n"
           "#endif\n";
    if (bloom) run += "    __nexa_g3_bloom_present();\n";
    if (look) run += "    __nexa_g3_look_present();\n";
    run += "}\n";

    // gfx3d.present comes before all of this in the runtime, and calls it.
    put("static void __nexa_g3_apply_camera(void) {\n",
        "static int __nexa_g3p_done = 0;  // the effects are drawn into this frame already\n"
        "static void __nexa_g3p_run(void);\n"
        "static void __nexa_g3_apply_camera(void) {\n");

    // Right after the anchor, so ahead of the bloom and look code, which the
    // generator put there first and which calls this.
    put("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n",
        std::string("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n") +
        R"NEXA_POST(
#if defined(NEXA_WASM)
extern "C" {
void glUniform2f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat);
void glUniform4f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);
void glActiveTexture(__nexa_GLenum);
void glCopyTexSubImage2D(__nexa_GLenum, __nexa_GLint, __nexa_GLint, __nexa_GLint, __nexa_GLint,
                         __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei);
void glDepthMask(__nexa_GLubyte);
__nexa_GLubyte glIsEnabled(__nexa_GLenum);
void glBindAttribLocation(__nexa_GLuint, __nexa_GLuint, const __nexa_GLchar*);
}
#endif

// On WebGL the GL calls are linked, so these call them straight: a call
// through a pointer would make every caller look as though it might yield
// to the page, and ASYNCIFY would instrument it (it doubled the module).
#if defined(NEXA_WASM)
struct __nexa_G3Post {
    static unsigned CreateShader(unsigned a0) { return glCreateShader(a0); }
    static void ShaderSource(unsigned a0, int a1, const char* const* a2, const int* a3) { return glShaderSource(a0, a1, a2, a3); }
    static void CompileShader(unsigned a0) { return glCompileShader(a0); }
    static void GetShaderiv(unsigned a0, unsigned a1, int* a2) { return glGetShaderiv(a0, a1, a2); }
    static void DeleteShader(unsigned a0) { return glDeleteShader(a0); }
    static unsigned CreateProgram(void) { return glCreateProgram(); }
    static void AttachShader(unsigned a0, unsigned a1) { return glAttachShader(a0, a1); }
    static void BindAttribLocation(unsigned a0, unsigned a1, const char* a2) { return glBindAttribLocation(a0, a1, a2); }
    static void LinkProgram(unsigned a0) { return glLinkProgram(a0); }
    static void GetProgramiv(unsigned a0, unsigned a1, int* a2) { return glGetProgramiv(a0, a1, a2); }
    static void UseProgram(unsigned a0) { return glUseProgram(a0); }
    static int GetUniformLocation(unsigned a0, const char* a1) { return glGetUniformLocation(a0, a1); }
    static void Uniform1i(int a0, int a1) { return glUniform1i(a0, a1); }
    static void Uniform1f(int a0, float a1) { return glUniform1f(a0, a1); }
    static void Uniform2f(int a0, float a1, float a2) { return glUniform2f(a0, a1, a2); }
    static void Uniform4f(int a0, float a1, float a2, float a3, float a4) { return glUniform4f(a0, a1, a2, a3, a4); }
    static void ActiveTexture(unsigned a0) { return glActiveTexture(a0); }
    static void CopyTexSubImage2D(unsigned a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7) { return glCopyTexSubImage2D(a0, a1, a2, a3, a4, a5, a6, a7); }
    static void DepthMask(unsigned char a0) { return glDepthMask(a0); }
    static unsigned char IsEnabled(unsigned a0) { return glIsEnabled(a0); }
    static void GenTextures(int a0, unsigned* a1) { return glGenTextures(a0, a1); }
    static void BindTexture(unsigned a0, unsigned a1) { return glBindTexture(a0, a1); }
    static void TexImage2D(unsigned a0, int a1, int a2, int a3, int a4, int a5, unsigned a6, unsigned a7, const void* a8) { return glTexImage2D(a0, a1, a2, a3, a4, a5, a6, a7, a8); }
    static void TexParameteri(unsigned a0, unsigned a1, int a2) { return glTexParameteri(a0, a1, a2); }
    static void Viewport(int a0, int a1, int a2, int a3) { return glViewport(a0, a1, a2, a3); }
    static void Enable(unsigned a0) { return glEnable(a0); }
    static void Disable(unsigned a0) { return glDisable(a0); }
    static void GenBuffers(int a0, unsigned* a1) { return glGenBuffers(a0, a1); }
    static void BindBuffer(unsigned a0, unsigned a1) { return glBindBuffer(a0, a1); }
    static void BufferData(unsigned a0, __nexa_GLsizeiptr a1, const void* a2, unsigned a3) { return glBufferData(a0, a1, a2, a3); }
    static void EnableVertexAttribArray(unsigned a0) { return glEnableVertexAttribArray(a0); }
    static void DisableVertexAttribArray(unsigned a0) { return glDisableVertexAttribArray(a0); }
    static void VertexAttribPointer(unsigned a0, int a1, unsigned a2, unsigned char a3, int a4, const void* a5) { return glVertexAttribPointer(a0, a1, a2, a3, a4, a5); }
    static void DrawArrays(unsigned a0, int a1, int a2) { return glDrawArrays(a0, a1, a2); }
};
#else
struct __nexa_G3Post {
    unsigned (NEXA_GLAPI *CreateShader)(unsigned);
    void (NEXA_GLAPI *ShaderSource)(unsigned, int, const char* const*, const int*);
    void (NEXA_GLAPI *CompileShader)(unsigned);
    void (NEXA_GLAPI *GetShaderiv)(unsigned, unsigned, int*);
    void (NEXA_GLAPI *DeleteShader)(unsigned);
    unsigned (NEXA_GLAPI *CreateProgram)(void);
    void (NEXA_GLAPI *AttachShader)(unsigned, unsigned);
    void (NEXA_GLAPI *BindAttribLocation)(unsigned, unsigned, const char*);
    void (NEXA_GLAPI *LinkProgram)(unsigned);
    void (NEXA_GLAPI *GetProgramiv)(unsigned, unsigned, int*);
    void (NEXA_GLAPI *UseProgram)(unsigned);
    int (NEXA_GLAPI *GetUniformLocation)(unsigned, const char*);
    void (NEXA_GLAPI *Uniform1i)(int, int);
    void (NEXA_GLAPI *Uniform1f)(int, float);
    void (NEXA_GLAPI *Uniform2f)(int, float, float);
    void (NEXA_GLAPI *Uniform4f)(int, float, float, float, float);
    void (NEXA_GLAPI *ActiveTexture)(unsigned);
    void (NEXA_GLAPI *CopyTexSubImage2D)(unsigned, int, int, int, int, int, int, int);
    void (NEXA_GLAPI *DepthMask)(unsigned char);
    unsigned char (NEXA_GLAPI *IsEnabled)(unsigned);
    void (NEXA_GLAPI *GenTextures)(int, unsigned*);
    void (NEXA_GLAPI *BindTexture)(unsigned, unsigned);
    void (NEXA_GLAPI *TexImage2D)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
    void (NEXA_GLAPI *TexParameteri)(unsigned, unsigned, int);
    void (NEXA_GLAPI *Viewport)(int, int, int, int);
    void (NEXA_GLAPI *Enable)(unsigned);
    void (NEXA_GLAPI *Disable)(unsigned);
    void (NEXA_GLAPI *GenBuffers)(int, unsigned*);
    void (NEXA_GLAPI *BindBuffer)(unsigned, unsigned);
    void (NEXA_GLAPI *BufferData)(unsigned, __nexa_GLsizeiptr, const void*, unsigned);
    void (NEXA_GLAPI *EnableVertexAttribArray)(unsigned);
    void (NEXA_GLAPI *DisableVertexAttribArray)(unsigned);
    void (NEXA_GLAPI *VertexAttribPointer)(unsigned, int, unsigned, unsigned char, int, const void*);
    void (NEXA_GLAPI *DrawArrays)(unsigned, int, int);
    void (NEXA_GLAPI *GenVertexArrays)(int, unsigned*);
    void (NEXA_GLAPI *BindVertexArray)(unsigned);
};
#endif
static __nexa_G3Post __nexa_g3p;
static int __nexa_g3p_state = 0;   // 0 not looked up, 1 ready, -1 missing a function
static unsigned __nexa_g3p_vbo = 0, __nexa_g3p_vao = 0;
static unsigned char __nexa_g3p_had_depth = 0, __nexa_g3p_had_cull = 0, __nexa_g3p_had_blend = 0;

static int __nexa_g3p_load(void) {
    if (__nexa_g3p_state) return __nexa_g3p_state > 0;
    __nexa_g3p_state = -1;
    if (__nexa_g3.vulkan) return 0;
#if defined(NEXA_WASM)
#define NEXA_G3P(field, name)
#else
#define NEXA_G3P(field, name) \
    __nexa_g3p.field = (decltype(__nexa_g3p.field))__nexa_g3_glproc(name); \
    if (!__nexa_g3p.field) return 0;
#endif
    NEXA_G3P(CreateShader, "glCreateShader")
    NEXA_G3P(ShaderSource, "glShaderSource")
    NEXA_G3P(CompileShader, "glCompileShader")
    NEXA_G3P(GetShaderiv, "glGetShaderiv")
    NEXA_G3P(DeleteShader, "glDeleteShader")
    NEXA_G3P(CreateProgram, "glCreateProgram")
    NEXA_G3P(AttachShader, "glAttachShader")
    NEXA_G3P(BindAttribLocation, "glBindAttribLocation")
    NEXA_G3P(LinkProgram, "glLinkProgram")
    NEXA_G3P(GetProgramiv, "glGetProgramiv")
    NEXA_G3P(UseProgram, "glUseProgram")
    NEXA_G3P(GetUniformLocation, "glGetUniformLocation")
    NEXA_G3P(Uniform1i, "glUniform1i")
    NEXA_G3P(Uniform1f, "glUniform1f")
    NEXA_G3P(Uniform2f, "glUniform2f")
    NEXA_G3P(Uniform4f, "glUniform4f")
    NEXA_G3P(ActiveTexture, "glActiveTexture")
    NEXA_G3P(CopyTexSubImage2D, "glCopyTexSubImage2D")
    NEXA_G3P(DepthMask, "glDepthMask")
    NEXA_G3P(IsEnabled, "glIsEnabled")
    NEXA_G3P(GenTextures, "glGenTextures")
    NEXA_G3P(BindTexture, "glBindTexture")
    NEXA_G3P(TexImage2D, "glTexImage2D")
    NEXA_G3P(TexParameteri, "glTexParameteri")
    NEXA_G3P(Viewport, "glViewport")
    NEXA_G3P(Enable, "glEnable")
    NEXA_G3P(Disable, "glDisable")
    NEXA_G3P(GenBuffers, "glGenBuffers")
    NEXA_G3P(BindBuffer, "glBindBuffer")
    NEXA_G3P(BufferData, "glBufferData")
    NEXA_G3P(EnableVertexAttribArray, "glEnableVertexAttribArray")
    NEXA_G3P(DisableVertexAttribArray, "glDisableVertexAttribArray")
    NEXA_G3P(VertexAttribPointer, "glVertexAttribPointer")
    NEXA_G3P(DrawArrays, "glDrawArrays")
#undef NEXA_G3P
#if !defined(NEXA_WASM)
    // Only 3.3 core needs a vertex array object (and only it requires one).
    __nexa_g3p.GenVertexArrays = (decltype(__nexa_g3p.GenVertexArrays))__nexa_g3_glproc("glGenVertexArrays");
    __nexa_g3p.BindVertexArray = (decltype(__nexa_g3p.BindVertexArray))__nexa_g3_glproc("glBindVertexArray");
    if (__nexa_g3.core33 && (!__nexa_g3p.GenVertexArrays || !__nexa_g3p.BindVertexArray)) return 0;
    // The fixed-function rectangle.
    if (!__nexa_g3.core33 && (!__nexa_gl.Begin || !__nexa_gl.End || !__nexa_gl.Vertex3f ||
        !__nexa_gl.TexCoord2f || !__nexa_gl.MatrixMode || !__nexa_gl.LoadMatrixf)) return 0;
#endif
    __nexa_g3p_state = 1;
    return 1;
}

// A program from one of the fragment shaders above, with the vertex shader of
// the same dialect: a rectangle over the screen, its texture coordinate the
// position moved into 0..1.
static unsigned __nexa_g3p_program(const char* fs) {
    if (!__nexa_g3p_load()) return 0;
#if defined(NEXA_WASM)
    const char* vs =
        "attribute vec2 aPos;\n"
        "varying vec2 vUv;\n"
        "void main() {\n"
        "  vUv = aPos * 0.5 + 0.5;\n"
        "  gl_Position = vec4(aPos, 0.0, 1.0);\n"
        "}\n";
#else
    const char* vs = __nexa_g3.core33 ?
        "#version 330 core\n"
        "in vec2 aPos;\n"
        "out vec2 vUv;\n"
        "void main() {\n"
        "  vUv = aPos * 0.5 + 0.5;\n"
        "  gl_Position = vec4(aPos, 0.0, 1.0);\n"
        "}\n"
        :
        "#version 120\n"
        "varying vec2 vUv;\n"
        "void main() {\n"
        "  gl_Position = ftransform();\n"
        "  vUv = gl_MultiTexCoord0.xy;\n"
        "}\n";
#endif
    auto stage = [&](unsigned kind, const char* text) -> unsigned {
        unsigned sh = __nexa_g3p.CreateShader(kind);
        if (!sh) return 0;
        __nexa_g3p.ShaderSource(sh, 1, &text, nullptr);
        __nexa_g3p.CompileShader(sh);
        int ok = 0;
        __nexa_g3p.GetShaderiv(sh, NEXA_GL_COMPILE_STATUS, &ok);
        if (!ok) { __nexa_g3p.DeleteShader(sh); return 0; }
        return sh;
    };
    unsigned v = stage(NEXA_GL_VERTEX_SHADER, vs);
    unsigned f = stage(NEXA_GL_FRAGMENT_SHADER, fs);
    if (!v || !f) {
        if (v) __nexa_g3p.DeleteShader(v);
        if (f) __nexa_g3p.DeleteShader(f);
        return 0;
    }
    unsigned p = __nexa_g3p.CreateProgram();
    __nexa_g3p.AttachShader(p, v);
    __nexa_g3p.AttachShader(p, f);
    __nexa_g3p.BindAttribLocation(p, 0, "aPos");
    __nexa_g3p.LinkProgram(p);
    __nexa_g3p.DeleteShader(v);
    __nexa_g3p.DeleteShader(f);
    int ok = 0;
    __nexa_g3p.GetProgramiv(p, NEXA_GL_LINK_STATUS, &ok);
    return ok ? p : 0;
}

// A texture to copy the frame (or a pass) into, made or resized as needed and
// left bound to the active unit. WebGL's canvas has no alpha (gfx3d opens it
// without), and a copy may only take channels the frame has: RGB there.
static void __nexa_g3p_tex(unsigned* id, int* tw, int* th, int ww, int hh) {
    if (!*id || *tw != ww || *th != hh) {
        if (!*id) __nexa_g3p.GenTextures(1, id);
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, *id);
        __nexa_g3p.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (int)NEXA_GL_LINEAR);
        __nexa_g3p.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (int)NEXA_GL_LINEAR);
        __nexa_g3p.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_S, 0x812F);
        __nexa_g3p.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, 0x812F);
#if defined(NEXA_WASM)
        __nexa_g3p.TexImage2D(NEXA_GL_TEXTURE_2D, 0, 0x1907 /* GL_RGB */, ww, hh, 0,
                              0x1907, NEXA_GL_UNSIGNED_BYTE, nullptr);
#else
        __nexa_g3p.TexImage2D(NEXA_GL_TEXTURE_2D, 0, (int)NEXA_GL_RGBA, ww, hh, 0,
                              NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, nullptr);
#endif
        *tw = ww; *th = hh;
    } else {
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, *id);
    }
}

// The frame, or the part of it a pass drew, into the texture bound now.
static void __nexa_g3p_copy(int w, int h) {
    __nexa_g3p.CopyTexSubImage2D(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
}

// Ready to draw passes: nothing tested, culled, blended or written to depth.
static void __nexa_g3p_begin(void) {
    __nexa_g3p_had_depth = __nexa_g3p.IsEnabled(NEXA_GL_DEPTH_TEST);
    __nexa_g3p_had_cull = __nexa_g3p.IsEnabled(NEXA_GL_CULL_FACE);
    __nexa_g3p_had_blend = __nexa_g3p.IsEnabled(NEXA_GL_BLEND);
    __nexa_g3p.Disable(NEXA_GL_DEPTH_TEST);
    __nexa_g3p.Disable(NEXA_GL_CULL_FACE);
    __nexa_g3p.Disable(NEXA_GL_BLEND);
    __nexa_g3p.DepthMask(0);
    __nexa_g3p.ActiveTexture(0x84C0u);
#if !defined(NEXA_WASM)
    if (!__nexa_g3.core33) {
        const float I[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        __nexa_gl.MatrixMode(NEXA_GL_PROJECTION);
        __nexa_gl.LoadMatrixf(I);
        __nexa_gl.MatrixMode(NEXA_GL_MODELVIEW);
        __nexa_gl.LoadMatrixf(I);
    }
#endif
}

// One rectangle over the viewport, through the program in use.
static void __nexa_g3p_quad(void) {
#if !defined(NEXA_WASM)
    if (!__nexa_g3.core33) {
        __nexa_gl.Begin(NEXA_GL_TRIANGLES);
        __nexa_gl.TexCoord2f(0.0f, 1.0f); __nexa_gl.Vertex3f(-1.0f,  1.0f, 0.0f);
        __nexa_gl.TexCoord2f(0.0f, 0.0f); __nexa_gl.Vertex3f(-1.0f, -1.0f, 0.0f);
        __nexa_gl.TexCoord2f(1.0f, 0.0f); __nexa_gl.Vertex3f( 1.0f, -1.0f, 0.0f);
        __nexa_gl.TexCoord2f(0.0f, 1.0f); __nexa_gl.Vertex3f(-1.0f,  1.0f, 0.0f);
        __nexa_gl.TexCoord2f(1.0f, 0.0f); __nexa_gl.Vertex3f( 1.0f, -1.0f, 0.0f);
        __nexa_gl.TexCoord2f(1.0f, 1.0f); __nexa_gl.Vertex3f( 1.0f,  1.0f, 0.0f);
        __nexa_gl.End();
        return;
    }
    if (!__nexa_g3p_vao) __nexa_g3p.GenVertexArrays(1, &__nexa_g3p_vao);
    __nexa_g3p.BindVertexArray(__nexa_g3p_vao);
#endif
    if (!__nexa_g3p_vbo) {
        static const float corners[12] = {-1, 1, -1, -1, 1, -1, -1, 1, 1, -1, 1, 1};
        __nexa_g3p.GenBuffers(1, &__nexa_g3p_vbo);
        __nexa_g3p.BindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g3p_vbo);
        __nexa_g3p.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)sizeof(corners), corners, NEXA_GL_STATIC_DRAW);
    } else {
        __nexa_g3p.BindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g3p_vbo);
    }
    __nexa_g3p.EnableVertexAttribArray(0);
    __nexa_g3p.VertexAttribPointer(0, 2, NEXA_GL_FLOAT, 0, 0, (const void*)0);
    __nexa_g3p.DrawArrays(NEXA_GL_TRIANGLES, 0, 6);
}

// As the frame's drawing left it.
static void __nexa_g3p_end(void) {
    __nexa_g3p.UseProgram(0);
    __nexa_g3p.ActiveTexture(0x84C1u);
    __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, 0);
    __nexa_g3p.ActiveTexture(0x84C0u);
    __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, 0);
    __nexa_g3p.DepthMask(1);
    if (__nexa_g3p_had_depth) __nexa_g3p.Enable(NEXA_GL_DEPTH_TEST);
    if (__nexa_g3p_had_cull) __nexa_g3p.Enable(NEXA_GL_CULL_FACE);
    if (__nexa_g3p_had_blend) __nexa_g3p.Enable(NEXA_GL_BLEND);
#if defined(NEXA_WASM)
    // WebGL has one set of attribute arrays; the next draw turns on its own.
    __nexa_g3p.DisableVertexAttribArray(0);
#else
    if (__nexa_g3.core33) {
        __nexa_g3p.BindVertexArray(__nexa_g33_vao);
    } else {
        __nexa_gl.Disable(NEXA_GL_TEXTURE_2D);
        __nexa_gl.MatrixMode(NEXA_GL_PROJECTION);
        __nexa_gl.LoadMatrixf(__nexa_g3.proj);
        __nexa_gl.MatrixMode(NEXA_GL_MODELVIEW);
        __nexa_gl.LoadMatrixf(__nexa_g3.view);
    }
#endif
    __nexa_g3p.Viewport(0, 0, __nexa_g3.w, __nexa_g3.h);
}

)NEXA_POST" + run);

    put("    // Last thing before the swap, so it is over everything the frame drew.\n"
        "    __nexa_g3_overlay_present();\n"
        "    __nexa_g3_platform_swap();\n",
        "    __nexa_g3p_run();\n"
        "    // Last thing before the swap, so it is over everything the frame drew.\n"
        "    __nexa_g3_overlay_present();\n"
        "    __nexa_g3_platform_swap();\n"
        "    __nexa_g3p_done = 0;\n");
}
