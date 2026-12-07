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
// and its source stays as written. It draws through gfx3d_post.inc, so it is
// the same look on fixed-function OpenGL, OpenGL 3.3 and WebGL.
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
    if (__nexa_g3_look_tried) return;
    __nexa_g3_look_tried = 1;
    const char* fs = __NEXA_LOOK_FS__;
    const unsigned p = __nexa_g3p_program(fs);
    if (!p) return;
    auto loc = [&](unsigned prog, const char* name) { return __nexa_g3p.GetUniformLocation(prog, name); };
    __nexa_g3_look_prog = p;
    __nexa_g3_look_u_mode = loc(p, "uMode");
__NEXA_LOOK_LOCS__    __nexa_g3p.UseProgram(p);
    const int ut = loc(p, "uTex");
    const int ur = loc(p, "uRays");
    if (ut >= 0) __nexa_g3p.Uniform1i(ut, 0);
    if (ur >= 0) __nexa_g3p.Uniform1i(ur, 1);
}

// A new GL context has none of the old one's programs or textures.
static void __nexa_g3_look_lost(void) {
    __nexa_g3_look_tried = 0;
    __nexa_g3_look_prog = 0;
    __nexa_g3_look_scene = 0;
    __nexa_g3_look_sw = 0;
__NEXA_LOOK_LOST__}

static int __nexa_g3_look_wanted(void) {
    return __NEXA_LOOK_WANTED__;
}

static void __nexa_g3_look_present(void) {
    if (!__nexa_g3_look_wanted()) return;
    if (!__nexa_g3p_load()) return;
    __nexa_g3_look_make();
    if (!__nexa_g3_look_prog) return;
    const int w = __nexa_g3.w, h = __nexa_g3.h;
    if (w < 8 || h < 8 || w > 4096 || h > 4096) return;
    __nexa_g3p_begin();
    auto tex = [](unsigned* id, int* tw, int* th, int ww, int hh) { __nexa_g3p_tex(id, tw, th, ww, hh); };
    auto quad = []() { __nexa_g3p_quad(); };
    auto copysub = [](unsigned, int, int, int, int, int, int ww, int hh) { __nexa_g3p_copy(ww, hh); };
    auto u1f = [](int l, float a) { __nexa_g3p.Uniform1f(l, a); };
    auto u2f = [](int l, float a, float b) { __nexa_g3p.Uniform2f(l, a, b); };
    auto u4f = [](int l, float a, float b, float c, float d) { __nexa_g3p.Uniform4f(l, a, b, c, d); };
    auto act = [](unsigned u) { __nexa_g3p.ActiveTexture(u); };
    tex(&__nexa_g3_look_scene, &__nexa_g3_look_sw, &__nexa_g3_look_sh, w, h);
    copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    __nexa_g3p.UseProgram(__nexa_g3_look_prog);
    auto mode = [&](float m) { if (__nexa_g3_look_u_mode >= 0) u1f(__nexa_g3_look_u_mode, m); };
__NEXA_LOOK_PASSES__
    __nexa_g3p.Viewport(0, 0, w, h);
    act(0x84C0u);
    __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_scene);
    mode(2.0f);
__NEXA_LOOK_UNIFORMS__    quad();
    __nexa_g3p_end();
}
)NEXA_LOOK";

    std::string locs, wanted, passes, uniforms, lost;
    if (rays) {
        locs +=
            "    __nexa_g3_look_u_sun = loc(p, \"uSun\");\n"
            "    __nexa_g3_look_u_spread = loc(p, \"uSpread\");\n"
            "    __nexa_g3_look_u_ray = loc(p, \"uRay\");\n";
        wanted = "__nexa_g3_rays > 0.0f";
        lost = "    __nexa_g3_look_a = __nexa_g3_look_b = 0;\n    __nexa_g3_look_aw = __nexa_g3_look_bw = 0;\n";
        // Where the sun is on screen: its direction turned into the camera's
        // space, then through the lens as a point infinitely far away. Behind
        // the camera, or far off the edge, the shafts fade instead of
        // snapping off as the camera turns.
        passes = R"NEXA_LOOK(
    float sun_u = 0.5f, sun_v = 0.5f;
    const float ray_fade = __nexa_g3_look_sun(&sun_u, &sun_v);
    if (ray_fade > 0.0f) {
        const int hw = w / 2 > 2 ? w / 2 : 2, hh = h / 2 > 2 ? h / 2 : 2;
        tex(&__nexa_g3_look_a, &__nexa_g3_look_aw, &__nexa_g3_look_ah, hw, hh);
        tex(&__nexa_g3_look_b, &__nexa_g3_look_bw, &__nexa_g3_look_bh, hw, hh);
        if (__nexa_g3_look_u_sun >= 0) u2f(__nexa_g3_look_u_sun, sun_u, sun_v);
        // What is bright, at half size...
        __nexa_g3p.Viewport(0, 0, hw, hh);
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_scene);
        mode(0.0f);
        quad();
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_a);
        copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
        // ...smeared toward the sun twice: a long reach, then a short one
        // that fills in between the long one's steps.
        mode(1.0f);
        if (__nexa_g3_look_u_spread >= 0) u1f(__nexa_g3_look_u_spread, 0.85f);
        quad();
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_b);
        copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
        if (__nexa_g3_look_u_spread >= 0) u1f(__nexa_g3_look_u_spread, 0.12f);
        quad();
        copysub(NEXA_GL_TEXTURE_2D, 0, 0, 0, 0, 0, hw, hh);
        act(0x84C1u);
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_look_b);
        act(0x84C0u);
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
    sub("__NEXA_LOOK_FS__", gfx3dPostShaderPick(fs));
    sub("__NEXA_LOOK_LOCS__", locs);
    sub("__NEXA_LOOK_WANTED__", wanted);
    sub("__NEXA_LOOK_PASSES__", passes);
    sub("__NEXA_LOOK_UNIFORMS__", uniforms);
    sub("__NEXA_LOOK_LOST__", lost);

    if (rays) code = R"NEXA_LOOK(
static float __nexa_g3_look_sun(float* su, float* sv) {
    float ray_fade = 0.0f, sun_u = 0.5f, sun_v = 0.5f;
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
    *su = sun_u;
    *sv = sun_v;
    return ray_fade;
}
)NEXA_LOOK" + code;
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
}
