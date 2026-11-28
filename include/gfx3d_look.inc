// gfx3d.rays, gfx3d.exposure, gfx3d.grade and gfx3d.vignette: the look of the
// finished frame. Light shafts streaming from the sun through whatever is
// bright, and how the picture is exposed and coloured. Like gfx3d.bloom it
// runs once, on the picture already drawn, just before it is shown -- after
// the glow, so a glow is graded with everything else, and before the
// overlay, so text drawn over the scene is left as it was written.
//
// Two slices. `rays` carries the shafts: a bright pass and a radial blur
// toward where the sun sits on screen. `grade` carries exposure (with a soft
// shoulder, so highlights wash out instead of clipping), saturation, warmth
// and the vignette. A program that calls none of the four carries none of it,
// and its source stays as written.
inline void gfx3dApplyLook(std::string& s, bool rays, bool grade) {
    if (!rays && !grade) return;
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };

    std::string state =
        "static int __nexa_g3_look_tried = 0;\n"
        "static unsigned __nexa_g3_look_prog = 0;\n"
        "static unsigned __nexa_g3_look_scene = 0;\n"
        "static int __nexa_g3_look_sw = 0, __nexa_g3_look_sh = 0;\n"
        "static int __nexa_g3_look_u_mode = -1;\n"
        "static void __nexa_g3_look_present(void);\n";
    if (rays) state +=
        "static float __nexa_g3_rays = 0;\n"
        "static unsigned __nexa_g3_look_a = 0, __nexa_g3_look_b = 0;\n"
        "static int __nexa_g3_look_aw = 0, __nexa_g3_look_ah = 0, __nexa_g3_look_bw = 0, __nexa_g3_look_bh = 0;\n"
        "static int __nexa_g3_look_u_sun = -1, __nexa_g3_look_u_spread = -1, __nexa_g3_look_u_ray = -1;\n";
    if (grade) state +=
        "static float __nexa_g3_exposure = 1.0f, __nexa_g3_sat = 1.0f, __nexa_g3_warm = 0.0f, __nexa_g3_vig = 0.0f;\n"
        "static int __nexa_g3_look_u_grade = -1, __nexa_g3_look_u_vig = -1;\n";
    put("static void __nexa_g3_apply_camera(void) {\n", state + "static void __nexa_g3_apply_camera(void) {\n");

    // The shader, cut to the slices the program has. Mode 0 keeps what is
    // bright, 1 smears it toward the sun, 2 puts the frame together.
    std::string fs =
        "#version 120\n"
        "uniform sampler2D uTex;\n"
        "uniform sampler2D uRays;\n"
        "uniform float uMode;\n"
        "varying vec2 vUv;\n";
    if (rays) fs +=
        "uniform vec2 uSun;\n"
        "uniform float uSpread;\n"
        "uniform vec4 uRay;\n";
    if (grade) fs +=
        "uniform vec4 uGrade;\n"
        "uniform float uVig;\n"
        // Straight up to most of the way, then a curve that never quite
        // reaches white: a highlight pushed past it goes soft, not flat.
        "float nexaShoulder(float x) {\n"
        "  return x < 0.6 ? x : 0.6 + 0.4 * (1.0 - exp(-(x - 0.6) / 0.4));\n"
        "}\n";
    fs += "void main() {\n";
    if (rays) fs +=
        "  if (uMode < 0.5) {\n"
        "    vec3 c = texture2D(uTex, vUv).rgb;\n"
        "    float b = max(c.r, max(c.g, c.b));\n"
        "    gl_FragColor = vec4(c * smoothstep(0.78, 1.0, b), 1.0);\n"
        "    return;\n"
        "  }\n"
        "  if (uMode < 1.5) {\n"
        "    vec2 stp = (uSun - vUv) * (uSpread / 40.0);\n"
        "    vec2 uv = vUv;\n"
        "    vec3 acc = vec3(0.0);\n"
        "    float w = 1.0, tot = 0.0;\n"
        "    for (int i = 0; i < 40; i++) {\n"
        "      acc += texture2D(uTex, uv).rgb * w;\n"
        "      tot += w;\n"
        "      w *= 0.955;\n"
        "      uv += stp;\n"
        "    }\n"
        "    gl_FragColor = vec4(acc / tot, 1.0);\n"
        "    return;\n"
        "  }\n";
    fs += "  vec3 c = texture2D(uTex, vUv).rgb;\n";
    if (rays) fs += "  c += texture2D(uRays, vUv).rgb * uRay.rgb * uRay.a;\n";
    if (grade) fs +=
        "  c *= uGrade.x;\n"
        "  if (uGrade.x > 1.001 || max(c.r, max(c.g, c.b)) > 1.0)\n"
        "    c = vec3(nexaShoulder(c.r), nexaShoulder(c.g), nexaShoulder(c.b));\n"
        "  float l = dot(c, vec3(0.299, 0.587, 0.114));\n"
        "  c = mix(vec3(l), c, uGrade.y);\n"
        "  c *= vec3(1.0 + uGrade.z * 0.12, 1.0 + uGrade.z * 0.03, 1.0 - uGrade.z * 0.12);\n"
        "  float d = length(vUv - 0.5) * 1.41421;\n"
        "  c *= 1.0 - uVig * smoothstep(0.3, 1.05, d);\n";
    fs += "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n}\n";

    std::string code = R"NEXA_LOOK(
static void __nexa_g3_look_make(void) {
#if !defined(NEXA_WASM)
    if (__nexa_g3_look_tried || __nexa_g3.core33 || __nexa_g3.vulkan) return;
    __nexa_g3_look_tried = 1;
    typedef unsigned int (NEXA_GLAPI *CreateSh)(unsigned int);
    typedef void (NEXA_GLAPI *Source)(unsigned int, int, const char* const*, const int*);
    typedef void (NEXA_GLAPI *Shiv)(unsigned int, unsigned int, int*);
    typedef void (NEXA_GLAPI *Del)(unsigned int);
    typedef unsigned int (NEXA_GLAPI *CreatePr)(void);
    typedef void (NEXA_GLAPI *Att)(unsigned int, unsigned int);
    typedef void (NEXA_GLAPI *One)(unsigned int);
    typedef int (NEXA_GLAPI *Loc)(unsigned int, const char*);
    CreateSh csh = (CreateSh)__nexa_g3_glproc("glCreateShader");
    Source src = (Source)__nexa_g3_glproc("glShaderSource");
    One comp = (One)__nexa_g3_glproc("glCompileShader");
    Shiv siv = (Shiv)__nexa_g3_glproc("glGetShaderiv");
    Del del = (Del)__nexa_g3_glproc("glDeleteShader");
    CreatePr cpr = (CreatePr)__nexa_g3_glproc("glCreateProgram");
    Att att = (Att)__nexa_g3_glproc("glAttachShader");
    One link = (One)__nexa_g3_glproc("glLinkProgram");
    Shiv piv = (Shiv)__nexa_g3_glproc("glGetProgramiv");
    Loc loc = (Loc)__nexa_g3_glproc("glGetUniformLocation");
    if (!csh || !src || !comp || !siv || !cpr || !att || !link || !piv || !loc) return;
    const char* vs =
        "#version 120\n"
        "varying vec2 vUv;\n"
        "void main() {\n"
        "  gl_Position = ftransform();\n"
        "  vUv = gl_MultiTexCoord0.xy;\n"
        "}\n";
    const char* fs = __NEXA_LOOK_FS__;
    auto stage = [&](unsigned kind, const char* text) -> unsigned {
        unsigned sh = csh(kind);
        if (!sh) return 0;
        src(sh, 1, &text, nullptr);
        comp(sh);
        int ok = 0;
        siv(sh, NEXA_GL_COMPILE_STATUS, &ok);
        if (!ok) { if (del) del(sh); return 0; }
        return sh;
    };
    unsigned v = stage(NEXA_GL_VERTEX_SHADER, vs);
    unsigned f = stage(NEXA_GL_FRAGMENT_SHADER, fs);
    if (!v || !f) {
        if (del) { if (v) del(v); if (f) del(f); }
        return;
    }
    unsigned p = cpr();
    att(p, v); att(p, f); link(p);
    if (del) { del(v); del(f); }
    int ok = 0;
    piv(p, NEXA_GL_LINK_STATUS, &ok);
    if (!ok) return;
    __nexa_g3_look_prog = p;
    __nexa_g3_look_u_mode = loc(p, "uMode");
__NEXA_LOOK_LOCS__#else
    (void)0;
#endif
}

static int __nexa_g3_look_wanted(void) {
    return __NEXA_LOOK_WANTED__;
}

static void __nexa_g3_look_present(void) {
#if !defined(NEXA_WASM)
    if (!__nexa_g3_look_wanted()) return;
    if (__nexa_g3.vulkan || __nexa_g3.core33) return;
    if (!__nexa_gl.GenTextures || !__nexa_gl.BindTexture || !__nexa_gl.TexImage2D ||
        !__nexa_gl.TexParameteri || !__nexa_gl.Viewport || !__nexa_gl.Begin ||
        !__nexa_gl.End || !__nexa_gl.Vertex3f || !__nexa_gl.TexCoord2f ||
        !__nexa_gl.MatrixMode || !__nexa_gl.LoadMatrixf || !__nexa_gl.Disable ||
        !__nexa_gl.Enable) return;
    __nexa_g3_look_make();
    if (!__nexa_g3_look_prog) return;
    typedef void (NEXA_GLAPI *Use)(unsigned int);
    typedef void (NEXA_GLAPI *U1f)(int, float);
    typedef void (NEXA_GLAPI *U2f)(int, float, float);
    typedef void (NEXA_GLAPI *U4f)(int, float, float, float, float);
    typedef void (NEXA_GLAPI *U1i)(int, int);
    typedef void (NEXA_GLAPI *Act)(unsigned int);
    typedef void (NEXA_GLAPI *CopySub)(unsigned int, int, int, int, int, int, int, int);
    typedef void (NEXA_GLAPI *DepthMask)(unsigned char);
    typedef int (NEXA_GLAPI *Loc)(unsigned int, const char*);
    static Use use; static U1f u1f; static U2f u2f; static U4f u4f; static U1i u1i; static Act act;
    static CopySub copysub; static DepthMask depthmask; static Loc loc;
    static int got = 0;
    if (!got) {
        use = (Use)__nexa_g3_glproc("glUseProgram");
        u1f = (U1f)__nexa_g3_glproc("glUniform1f");
        u2f = (U2f)__nexa_g3_glproc("glUniform2f");
        u4f = (U4f)__nexa_g3_glproc("glUniform4f");
        u1i = (U1i)__nexa_g3_glproc("glUniform1i");
        act = (Act)__nexa_g3_glproc("glActiveTexture");
        copysub = (CopySub)__nexa_g3_glproc("glCopyTexSubImage2D");
        depthmask = (DepthMask)__nexa_g3_glproc("glDepthMask");
        loc = (Loc)__nexa_g3_glproc("glGetUniformLocation");
        got = 1;
    }
    if (!use || !u1f || !u2f || !u4f || !copysub) return;
    const int w = __nexa_g3.w, h = __nexa_g3.h;
    if (w < 8 || h < 8 || w > 4096 || h > 4096) return;
    if (act) act(0x84C0u);
    auto tex = [&](unsigned* id, int* tw, int* th, int ww, int hh) {
        if (!*id || *tw != ww || *th != hh) {
            if (!*id) __nexa_gl.GenTextures(1, id);
            __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, *id);
            __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MIN_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
            __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_MAG_FILTER, (__nexa_GLint)NEXA_GL_LINEAR);
            __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_S, 0x812F);
            __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, 0x812F);
            __nexa_gl.TexImage2D(NEXA_GL_TEXTURE_2D, 0, (__nexa_GLint)NEXA_GL_RGBA, ww, hh, 0,
                                 NEXA_GL_RGBA, NEXA_GL_UNSIGNED_BYTE, nullptr);
            *tw = ww; *th = hh;
        } else {
            __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, *id);
        }
    };
    tex(&__nexa_g3_look_scene, &__nexa_g3_look_sw, &__nexa_g3_look_sh, w, h);
    copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);

    use(__nexa_g3_look_prog);
    if (u1i && loc) {
        const int ut = loc(__nexa_g3_look_prog, "uTex");
        const int ur = loc(__nexa_g3_look_prog, "uRays");
        if (ut >= 0) u1i(ut, 0);
        if (ur >= 0) u1i(ur, 1);
    }
    __nexa_gl.Disable(NEXA_GL_DEPTH_TEST);
    __nexa_gl.Disable(NEXA_GL_CULL_FACE);
    __nexa_gl.Disable(NEXA_GL_BLEND);
    if (depthmask) depthmask(0);
    const float I[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    __nexa_gl.MatrixMode(NEXA_GL_PROJECTION);
    __nexa_gl.LoadMatrixf(I);
    __nexa_gl.MatrixMode(NEXA_GL_MODELVIEW);
    __nexa_gl.LoadMatrixf(I);
    auto quad = [&]() {
        __nexa_gl.Begin(NEXA_GL_TRIANGLES);
        __nexa_gl.TexCoord2f(0.0f, 1.0f); __nexa_gl.Vertex3f(-1.0f,  1.0f, 0.0f);
        __nexa_gl.TexCoord2f(0.0f, 0.0f); __nexa_gl.Vertex3f(-1.0f, -1.0f, 0.0f);
        __nexa_gl.TexCoord2f(1.0f, 0.0f); __nexa_gl.Vertex3f( 1.0f, -1.0f, 0.0f);
        __nexa_gl.TexCoord2f(0.0f, 1.0f); __nexa_gl.Vertex3f(-1.0f,  1.0f, 0.0f);
        __nexa_gl.TexCoord2f(1.0f, 0.0f); __nexa_gl.Vertex3f( 1.0f, -1.0f, 0.0f);
        __nexa_gl.TexCoord2f(1.0f, 1.0f); __nexa_gl.Vertex3f( 1.0f,  1.0f, 0.0f);
        __nexa_gl.End();
    };
    auto mode = [&](float m) { if (__nexa_g3_look_u_mode >= 0) u1f(__nexa_g3_look_u_mode, m); };
__NEXA_LOOK_PASSES__
    __nexa_gl.Viewport(0, 0, w, h);
    if (act) act(0x84C0u);
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_scene);
    mode(2.0f);
__NEXA_LOOK_UNIFORMS__    quad();

    use(0);
    if (act) act(0x84C1u);
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, 0);
    if (act) act(0x84C0u);
    __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, 0);
    __nexa_gl.Disable(NEXA_GL_TEXTURE_2D);
    if (depthmask) depthmask(1);
    __nexa_gl.Enable(NEXA_GL_CULL_FACE);
    __nexa_gl.Enable(NEXA_GL_DEPTH_TEST);
    __nexa_gl.MatrixMode(NEXA_GL_PROJECTION);
    __nexa_gl.LoadMatrixf(__nexa_g3.proj);
    __nexa_gl.MatrixMode(NEXA_GL_MODELVIEW);
    __nexa_gl.LoadMatrixf(__nexa_g3.view);
#else
    (void)0;
#endif
}
)NEXA_LOOK";

    // The shader as a C string literal, a line at a time.
    std::string lit;
    {
        size_t at = 0;
        while (at < fs.size()) {
            size_t nl = fs.find('\n', at);
            if (nl == std::string::npos) nl = fs.size();
            lit += "\n        \"" + fs.substr(at, nl - at) + "\\n\"";
            at = nl + 1;
        }
    }
    std::string locs, wanted, passes, uniforms;
    if (rays) {
        locs +=
            "    __nexa_g3_look_u_sun = loc(p, \"uSun\");\n"
            "    __nexa_g3_look_u_spread = loc(p, \"uSpread\");\n"
            "    __nexa_g3_look_u_ray = loc(p, \"uRay\");\n";
        wanted = "__nexa_g3_rays > 0.0f";
        // Where the sun is on screen: its direction turned into the camera's
        // space, then through the lens as a point infinitely far away. Behind
        // the camera, or far off the edge, the shafts fade instead of
        // snapping off as the camera turns.
        passes = R"NEXA_LOOK(
    float ray_fade = 0.0f, sun_u = 0.5f, sun_v = 0.5f;
    {
        const float* m = __nexa_g3.view;
        const float* pr = __nexa_g3.proj;
        const float lx = __nexa_g3_lx, ly = __nexa_g3_ly, lz = __nexa_g3_lz;
        const float ex = m[0] * lx + m[4] * ly + m[8] * lz;
        const float ey = m[1] * lx + m[5] * ly + m[9] * lz;
        const float ez = m[2] * lx + m[6] * ly + m[10] * lz;
        if (ez < -0.02f) {
            const float cw = -ez;
            sun_u = (pr[0] * ex + pr[8] * ez) / cw * 0.5f + 0.5f;
            sun_v = (pr[5] * ey + pr[9] * ez) / cw * 0.5f + 0.5f;
            float facing = -ez * 2.0f;
            if (facing > 1.0f) facing = 1.0f;
            float du = sun_u < 0.0f ? -sun_u : (sun_u > 1.0f ? sun_u - 1.0f : 0.0f);
            float dv = sun_v < 0.0f ? -sun_v : (sun_v > 1.0f ? sun_v - 1.0f : 0.0f);
            float off = 1.0f - (du + dv) * 1.2f;
            if (off < 0.0f) off = 0.0f;
            ray_fade = facing * off;
        }
    }
    if (ray_fade > 0.0f) {
        const int hw = w / 2 > 2 ? w / 2 : 2, hh = h / 2 > 2 ? h / 2 : 2;
        tex(&__nexa_g3_look_a, &__nexa_g3_look_aw, &__nexa_g3_look_ah, hw, hh);
        tex(&__nexa_g3_look_b, &__nexa_g3_look_bw, &__nexa_g3_look_bh, hw, hh);
        if (__nexa_g3_look_u_sun >= 0) u2f(__nexa_g3_look_u_sun, sun_u, sun_v);
        // What is bright, at half size...
        __nexa_gl.Viewport(0, 0, hw, hh);
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_scene);
        mode(0.0f);
        quad();
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_a);
        copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
        // ...smeared toward the sun twice: a long reach, then a short one
        // that fills in between the long one's steps.
        mode(1.0f);
        if (__nexa_g3_look_u_spread >= 0) u1f(__nexa_g3_look_u_spread, 0.85f);
        quad();
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_b);
        copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
        if (__nexa_g3_look_u_spread >= 0) u1f(__nexa_g3_look_u_spread, 0.12f);
        quad();
        copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
        if (act) act(0x84C1u);
        __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_b);
        if (act) act(0x84C0u);
    }
)NEXA_LOOK";
        uniforms +=
            "    if (__nexa_g3_look_u_ray >= 0) u4f(__nexa_g3_look_u_ray, __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb,\n"
            "        ray_fade > 0.0f ? __nexa_g3_rays * ray_fade * 1.6f : 0.0f);\n";
    }
    if (grade) {
        locs +=
            "    __nexa_g3_look_u_grade = loc(p, \"uGrade\");\n"
            "    __nexa_g3_look_u_vig = loc(p, \"uVig\");\n";
        const std::string g = "(__nexa_g3_exposure != 1.0f || __nexa_g3_sat != 1.0f || "
                              "__nexa_g3_warm != 0.0f || __nexa_g3_vig > 0.0f)";
        wanted = wanted.empty() ? g : wanted + " || " + g;
        uniforms +=
            "    if (__nexa_g3_look_u_grade >= 0) u4f(__nexa_g3_look_u_grade, __nexa_g3_exposure, __nexa_g3_sat, __nexa_g3_warm, 0.0f);\n"
            "    if (__nexa_g3_look_u_vig >= 0) u1f(__nexa_g3_look_u_vig, __nexa_g3_vig);\n";
    }
    auto sub = [&](const std::string& mark, const std::string& with) {
        const size_t at = code.find(mark);
        if (at != std::string::npos) code.replace(at, mark.size(), with);
    };
    sub("__NEXA_LOOK_FS__", lit);
    sub("__NEXA_LOOK_LOCS__", locs);
    sub("__NEXA_LOOK_WANTED__", wanted);
    sub("__NEXA_LOOK_PASSES__", passes);
    sub("__NEXA_LOOK_UNIFORMS__", uniforms);

    if (rays) code += R"NEXA_LOOK(
static int __nexa_gfx3d_rays_set(int level) {
    if (level < 0) level = 0;
    if (level > 255) level = 255;
    __nexa_g3_rays = (float)level / 255.0f;
    return level;
}

static int __nexa_gfx3d_rays(void) {
    __nexa_gfx3d_rays_set(200);
    return 1;
}
)NEXA_LOOK";
    if (grade) code += R"NEXA_LOOK(
static int __nexa_gfx3d_exposure(int level) {
    if (level < 0) level = 0;
    if (level > 400) level = 400;
    __nexa_g3_exposure = (float)level / 100.0f;
    return level;
}

static int __nexa_gfx3d_grade(int saturation, int warmth) {
    if (saturation < 0) saturation = 0;
    if (saturation > 200) saturation = 200;
    if (warmth < -100) warmth = -100;
    if (warmth > 100) warmth = 100;
    __nexa_g3_sat = (float)saturation / 100.0f;
    __nexa_g3_warm = (float)warmth / 100.0f;
    return 1;
}

static int __nexa_gfx3d_grade_off(void) {
    __nexa_g3_sat = 1.0f;
    __nexa_g3_warm = 0.0f;
    return 0;
}

static int __nexa_gfx3d_vignette_set(int level) {
    if (level < 0) level = 0;
    if (level > 255) level = 255;
    __nexa_g3_vig = (float)level / 255.0f * 0.85f;
    return level;
}

static int __nexa_gfx3d_vignette(void) {
    __nexa_gfx3d_vignette_set(160);
    return 1;
}
)NEXA_LOOK";

    put("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n",
        std::string("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n") + code);
    put("    // Last thing before the swap, so it is over everything the frame drew.\n"
        "    __nexa_g3_overlay_present();\n",
        "    __nexa_g3_look_present();\n"
        "    // Last thing before the swap, so it is over everything the frame drew.\n"
        "    __nexa_g3_overlay_present();\n");
}
