// gfx3d.bloom. Bright pixels bleed a soft glow onto what sits next to them.
// A program that never calls it does not run this, so its source stays as
// written. The picture is already drawn; this runs once, just before it is
// shown, and a dim pixel is left alone. It draws through gfx3d_post.inc, so
// it is the same glow on fixed-function OpenGL, OpenGL 3.3 and WebGL.
inline void gfx3dApplyBloom(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };

    put("static void __nexa_g3_apply_camera(void) {\n",
        "static int __nexa_g3_bloom_on = 0;\n"
        "static int __nexa_g3_bloom_tried = 0;\n"
        "static float __nexa_g3_bloom = 0;\n"
        "static unsigned __nexa_g3_bloom_prog = 0;\n"
        "static unsigned __nexa_g3_bloom_scene = 0;\n"
        "static unsigned __nexa_g3_bloom_a = 0;\n"
        "static unsigned __nexa_g3_bloom_b = 0;\n"
        "static unsigned __nexa_g3_bloom_c = 0;\n"
        "static unsigned __nexa_g3_bloom_d = 0;\n"
        "static int __nexa_g3_bloom_sw = 0, __nexa_g3_bloom_sh = 0;\n"
        "static int __nexa_g3_bloom_aw = 0, __nexa_g3_bloom_ah = 0;\n"
        "static int __nexa_g3_bloom_bw = 0, __nexa_g3_bloom_bh = 0;\n"
        "static int __nexa_g3_bloom_cw = 0, __nexa_g3_bloom_ch = 0;\n"
        "static int __nexa_g3_bloom_dw = 0, __nexa_g3_bloom_dh = 0;\n"
        "static int __nexa_g3_bloom_u_mode = -1, __nexa_g3_bloom_u_texel = -1, __nexa_g3_bloom_u_str = -1;\n"
        "static void __nexa_g3_bloom_present(void);\n"
        "static void __nexa_g3_apply_camera(void) {\n");

    // Mode 0 keeps what is bright, 1 is one direction of a blur, 2 adds the
    // wide glow to the tight one, 3 puts the glow over the frame.
    const std::string fs =
        "#version 120\n"
        "uniform sampler2D uTex;\n"
        "uniform sampler2D uBloom;\n"
        "uniform float uMode;\n"
        "uniform vec2 uTexel;\n"
        "uniform float uStrength;\n"
        "varying vec2 vUv;\n"
        "void main() {\n"
        "  if (uMode < 0.5) {\n"
        "    vec3 c = texture2D(uTex, vUv).rgb;\n"
        "    float b = max(c.r, max(c.g, c.b));\n"
        "    float k = smoothstep(0.72, 1.0, b);\n"
        "    gl_FragColor = vec4(c * k * 2.0, 1.0);\n"
        "  } else if (uMode < 1.5) {\n"
        "    vec3 c = texture2D(uTex, vUv).rgb * 0.227027;\n"
        "    c += texture2D(uTex, vUv + uTexel).rgb * 0.1945946;\n"
        "    c += texture2D(uTex, vUv - uTexel).rgb * 0.1945946;\n"
        "    c += texture2D(uTex, vUv + uTexel * 2.0).rgb * 0.1216216;\n"
        "    c += texture2D(uTex, vUv - uTexel * 2.0).rgb * 0.1216216;\n"
        "    c += texture2D(uTex, vUv + uTexel * 3.0).rgb * 0.054054;\n"
        "    c += texture2D(uTex, vUv - uTexel * 3.0).rgb * 0.054054;\n"
        "    c += texture2D(uTex, vUv + uTexel * 4.0).rgb * 0.016216;\n"
        "    c += texture2D(uTex, vUv - uTexel * 4.0).rgb * 0.016216;\n"
        "    gl_FragColor = vec4(c, 1.0);\n"
        "  } else if (uMode < 2.5) {\n"
        "    vec3 tight = texture2D(uTex, vUv).rgb;\n"
        "    vec3 wide = texture2D(uBloom, vUv).rgb;\n"
        "    gl_FragColor = vec4(tight + wide * 1.65, 1.0);\n"
        "  } else {\n"
        "    vec3 scene = texture2D(uTex, vUv).rgb;\n"
        "    vec3 glow = texture2D(uBloom, vUv).rgb;\n"
        "    gl_FragColor = vec4(scene + glow * uStrength, 1.0);\n"
        "  }\n"
        "}\n";

    std::string code = R"NEXA_BLOOM(
static void __nexa_g3_bloom_make(void) {
    if (__nexa_g3_bloom_tried) return;
    __nexa_g3_bloom_tried = 1;
    const char* fs = __NEXA_BLOOM_FS__;
    const unsigned p = __nexa_g3p_program(fs);
    if (!p) return;
    __nexa_g3_bloom_prog = p;
    __nexa_g3_bloom_u_mode = __nexa_g3p.GetUniformLocation(p, "uMode");
    __nexa_g3_bloom_u_texel = __nexa_g3p.GetUniformLocation(p, "uTexel");
    __nexa_g3_bloom_u_str = __nexa_g3p.GetUniformLocation(p, "uStrength");
    __nexa_g3p.UseProgram(p);
    const int ut = __nexa_g3p.GetUniformLocation(p, "uTex");
    const int ub = __nexa_g3p.GetUniformLocation(p, "uBloom");
    if (ut >= 0) __nexa_g3p.Uniform1i(ut, 0);
    if (ub >= 0) __nexa_g3p.Uniform1i(ub, 1);
}

// A new GL context has none of the old one's programs or textures.
static void __nexa_g3_bloom_lost(void) {
    __nexa_g3_bloom_tried = 0;
    __nexa_g3_bloom_prog = 0;
    __nexa_g3_bloom_scene = __nexa_g3_bloom_a = __nexa_g3_bloom_b = __nexa_g3_bloom_c = __nexa_g3_bloom_d = 0;
    __nexa_g3_bloom_sw = __nexa_g3_bloom_aw = __nexa_g3_bloom_bw = __nexa_g3_bloom_cw = __nexa_g3_bloom_dw = 0;
}

static void __nexa_g3_bloom_present(void) {
    if (!__nexa_g3_bloom_on || __nexa_g3_bloom <= 0.0f) return;
    if (!__nexa_g3p_load()) return;
    __nexa_g3_bloom_make();
    if (!__nexa_g3_bloom_prog) return;
    const int w = __nexa_g3.w, h = __nexa_g3.h;
    if (w < 8 || h < 8 || w > 4096 || h > 4096) return;
    int qw = w / 4; if (qw < 2) qw = 2;
    int qh = h / 4; if (qh < 2) qh = 2;
    int ew = w / 8; if (ew < 2) ew = 2;
    int eh = h / 8; if (eh < 2) eh = 2;
    __nexa_g3p_begin();
    __nexa_g3p_tex(&__nexa_g3_bloom_scene, &__nexa_g3_bloom_sw, &__nexa_g3_bloom_sh, w, h);
    __nexa_g3p_copy(w, h);
    __nexa_g3p_tex(&__nexa_g3_bloom_a, &__nexa_g3_bloom_aw, &__nexa_g3_bloom_ah, qw, qh);
    __nexa_g3p_tex(&__nexa_g3_bloom_b, &__nexa_g3_bloom_bw, &__nexa_g3_bloom_bh, qw, qh);
    __nexa_g3p_tex(&__nexa_g3_bloom_c, &__nexa_g3_bloom_cw, &__nexa_g3_bloom_ch, ew, eh);
    __nexa_g3p_tex(&__nexa_g3_bloom_d, &__nexa_g3_bloom_dw, &__nexa_g3_bloom_dh, ew, eh);
    __nexa_g3p.UseProgram(__nexa_g3_bloom_prog);
    auto mode = [&](float m) { if (__nexa_g3_bloom_u_mode >= 0) __nexa_g3p.Uniform1f(__nexa_g3_bloom_u_mode, m); };
    auto texel = [&](float x, float y) { if (__nexa_g3_bloom_u_texel >= 0) __nexa_g3p.Uniform2f(__nexa_g3_bloom_u_texel, x, y); };
    auto bind = [&](unsigned unit, unsigned t) {
        __nexa_g3p.ActiveTexture(0x84C0u + unit);
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, t);
    };
    // A tight blur keeps a hot core. A second, much wider blur at a coarser
    // size is what carries the glow across the surfaces around the light.
    auto blur = [&](unsigned src, unsigned dst, int tw, int th, float spread) {
        __nexa_g3p.Viewport(0, 0, tw, th);
        bind(0, src);
        mode(1.0f);
        texel(spread / (float)tw, 0.0f);
        __nexa_g3p_quad();
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, dst);
        __nexa_g3p_copy(tw, th);
        texel(0.0f, spread / (float)th);
        __nexa_g3p_quad();
        __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, src);
        __nexa_g3p_copy(tw, th);
    };
    __nexa_g3p.Viewport(0, 0, qw, qh);
    bind(0, __nexa_g3_bloom_scene);
    mode(0.0f);
    texel(0.0f, 0.0f);
    __nexa_g3p_quad();
    __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_bloom_a);
    __nexa_g3p_copy(qw, qh);
    blur(__nexa_g3_bloom_a, __nexa_g3_bloom_b, qw, qh, 2.0f);
    // Each blur's taps are its spread apart, so a wide one alone leaves
    // steps between them; a narrower pass after it fills those in.
    blur(__nexa_g3_bloom_a, __nexa_g3_bloom_b, qw, qh, 1.0f);

    __nexa_g3p.Viewport(0, 0, ew, eh);
    bind(0, __nexa_g3_bloom_a);
    mode(1.0f);
    texel(0.0f, 0.0f);
    __nexa_g3p_quad();
    __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_bloom_c);
    __nexa_g3p_copy(ew, eh);
    blur(__nexa_g3_bloom_c, __nexa_g3_bloom_d, ew, eh, 4.0f);
    blur(__nexa_g3_bloom_c, __nexa_g3_bloom_d, ew, eh, 4.0f);
    blur(__nexa_g3_bloom_c, __nexa_g3_bloom_d, ew, eh, 2.0f);
    blur(__nexa_g3_bloom_c, __nexa_g3_bloom_d, ew, eh, 1.0f);

    __nexa_g3p.Viewport(0, 0, qw, qh);
    bind(0, __nexa_g3_bloom_a);
    bind(1, __nexa_g3_bloom_c);
    __nexa_g3p.ActiveTexture(0x84C0u);
    mode(2.0f);
    __nexa_g3p_quad();
    __nexa_g3p.BindTexture(NEXA_GL_TEXTURE_2D, __nexa_g3_bloom_b);
    __nexa_g3p_copy(qw, qh);

    __nexa_g3p.Viewport(0, 0, w, h);
    bind(0, __nexa_g3_bloom_scene);
    bind(1, __nexa_g3_bloom_b);
    __nexa_g3p.ActiveTexture(0x84C0u);
    mode(3.0f);
    if (__nexa_g3_bloom_u_str >= 0) __nexa_g3p.Uniform1f(__nexa_g3_bloom_u_str, __nexa_g3_bloom);
    __nexa_g3p_quad();
    __nexa_g3p_end();
}

static int __nexa_gfx3d_bloom_set(int level) {
    if (level < 0) level = 0;
    if (level > 255) level = 255;
    __nexa_g3_bloom = (float)level / 255.0f;
    __nexa_g3_bloom_on = level > 0 ? 1 : 0;
    return level;
}

static int __nexa_gfx3d_bloom(void) {
    __nexa_gfx3d_bloom_set(255);
    return 1;
}
)NEXA_BLOOM";
    const std::string mark = "__NEXA_BLOOM_FS__";
    code.replace(code.find(mark), mark.size(), gfx3dPostShaderPick(fs));

    put("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n",
        std::string("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n") + code);
}
