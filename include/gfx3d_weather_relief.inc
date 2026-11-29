// gfx3d.weather on gfx3d.relief's stone: the weather down at the scale of the
// height image, worked out per pixel by the relief's own shader.
//
//   rain    stands in what is low -- the joints of a floor, the hollows
//           between tufts of turf -- filling them as the stone soaks, dark
//           and mirroring the sky, the more the more glancing the view, with
//           a hard glint of the sun; and the wet faces between catch the sun
//           on every bump, where dry stone only shades.
//   snow    lodges in the same low places first, so a floor goes white along
//           its joints before the gfx3d.weather layer covers it.
//
// Both only where the sky reaches: the weather's map of the tops of things
// around the camera -- the one rain stops at and that keeps the floor of a
// roofed place dry -- goes to the shader as a small texture, and a point
// under something keeps its joints dry. The OpenGL windows and the browser;
// Vulkan's relief pipeline draws its stone without it. Patched in only for a
// program with both gfx3d.weather and gfx3d.relief.

// The shader's part, after the relief's own GLSL, in whatever space that
// works in: uToWorld takes vRP to the world, where the map is kept.
inline std::string gfx3dWeatherReliefGlsl() {
    return R"GLSL(uniform vec4 uWx;
uniform vec3 uWxSky;
uniform sampler2D uWxGrid;
uniform vec4 uWxAt;
uniform mat4 uToWorld;
float nexaWxOpen(vec3 P) {
  for (int k = 0; k < 4; k++) {
    vec2 o = vec2((k == 1 || k == 3) ? 0.3 : -0.3, k >= 2 ? 0.3 : -0.3);
    vec2 g = floor((P.xz + o - uWxAt.xy) * 2.0);
    if (g.x < 0.0 || g.y < 0.0 || g.x > 63.0 || g.y > 63.0) return 1.0;
    vec4 t = NEXA_GRAD(uWxGrid, (g + 0.5) / 64.0, vec2(0.0), vec2(0.0));
    if (t.b < 0.5) return 1.0;
    float top = uWxAt.z + (t.r * 65280.0 + t.g * 255.0) / 65535.0 * uWxAt.w;
    if (top <= P.y + 0.08) return 1.0;
  }
  return 0.0;
}
vec3 nexaWx(vec3 c) {
  if (uWx.z < 0.5 || uReliefOn < 0.5) return c;
  if (uWx.x < 0.01 && uWx.y < 0.01) return c;
  vec3 P = (uToWorld * vec4(vRP, 1.0)).xyz;
  if (nexaWxOpen(P) < 0.5) return c;
  vec3 N = normalize(vRN);
  float up = dot(N, normalize(uUp));
  vec3 V = normalize(uEye - vRP);
  vec3 L = normalize(uToLight);
  float w = uWx.x;
  float h = nexaWxH;
  float lie = smoothstep(0.3, 0.75, up);
  float sl = uWx.y * lie * 1.4;
  float snow = uWx.y > 0.005 ? (1.0 - smoothstep(sl - 0.12, sl, h)) * lie * nexaWxNear : 0.0;
  float lvl = 0.1 + 0.4 * smoothstep(0.3, 1.0, w);
  float pool = (1.0 - smoothstep(lvl - 0.05, lvl, h)) * smoothstep(0.3, 0.6, w) * smoothstep(0.8, 0.95, up) * (1.0 - snow) * nexaWxNear;
  float cv = 1.0 - max(dot(N, V), 0.0);
  float fres = 0.02 + 0.98 * cv * cv * cv * cv * cv;
  float sp = pow(max(dot(reflect(-L, N), V), 0.0), 180.0) * nexaSun * 3.0;
  vec3 water = c * 0.4 + uWxSky * (0.06 + 0.9 * fres) * (1.0 + uWx.w) + uLcol * sp;
  float sb = pow(max(dot(reflect(-L, normalize(nexaWxNb)), V), 0.0), 40.0) * nexaSun * w * 0.7;
  c = mix(c + uLcol * sb, water, pool);
  vec3 sc = vec3(0.86, 0.9, 0.97) * (0.55 + 0.45 * uAmb) * (1.0 + uWx.w) + uLcol * max(dot(N, L), 0.0) * 0.45 * nexaSun;
  return mix(c, sc, snow);
}
)GLSL";
}

// The CPU's part: each frame's map as pixels -- a top's height in red and
// green, as sixteen bits over 128 m around the camera's height, and blue
// where anything is -- and, at each relief draw, the map bound on unit 3
// and the weather told to the shader.
inline std::string gfx3dWeatherReliefCpp() {
    return R"NEXA_WR(static unsigned char __nexa_g3_wx_gpx[64 * 64 * 4];
static unsigned __nexa_g3_wx_gver = 1;
static float __nexa_g3_wx_gbase = 0.0f;
static void __nexa_g3_wx_grid_px(void) {
    const __nexa_G3Wx& x = __nexa_g3_wx;
    static unsigned char prev[64 * 64 * 4];
    const float base = std::floor(__nexa_g3.eye[1]) - 64.0f;
    for (int i = 0; i < 64 * 64; i++) {
        unsigned char* p = __nexa_g3_wx_gpx + i * 4;
        const float t = x.grid[i];
        if (t < -1e29f) { p[0] = 0; p[1] = 0; p[2] = 0; p[3] = 255; continue; }
        float e = (t - base) / 128.0f;
        e = e < 0.0f ? 0.0f : (e > 1.0f ? 1.0f : e);
        const unsigned v = (unsigned)(e * 65535.0f + 0.5f);
        p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)(v & 255u); p[2] = 255; p[3] = 255;
    }
    if (std::memcmp(prev, __nexa_g3_wx_gpx, sizeof(prev)) != 0 || base != __nexa_g3_wx_gbase) {
        std::memcpy(prev, __nexa_g3_wx_gpx, sizeof(prev));
        __nexa_g3_wx_gbase = base;
        __nexa_g3_wx_gver++;
    }
}

// prog: the program in use; eye: it works in eye space (the default
// window's receiver), so uToWorld undoes the camera, else it is the world's.
static void __nexa_g3_wx_relief_gl(unsigned prog, int eye) {
    const __nexa_G3Wx& x = __nexa_g3_wx;
    static unsigned progs[4] = { 0, 0, 0, 0 };
    static int locs[4][6];
    int slot = -1;
    for (int i = 0; i < 4; i++) if (progs[i] == prog) slot = i;
#if defined(NEXA_WASM)
#define NEXA_WR_LOC(p, n) glGetUniformLocation(p, n)
#else
    typedef int (NEXA_GLAPI *Loc)(unsigned, const char*);
    typedef void (NEXA_GLAPI *U1i)(int, int);
    typedef void (NEXA_GLAPI *U3f)(int, float, float, float);
    typedef void (NEXA_GLAPI *U4f)(int, float, float, float, float);
    typedef void (NEXA_GLAPI *Um4)(int, int, unsigned char, const float*);
    typedef void (NEXA_GLAPI *Act)(unsigned int);
    static Loc loc = nullptr; static U1i u1i = nullptr; static U3f u3f = nullptr;
    static U4f u4f = nullptr; static Um4 um4 = nullptr; static Act act = nullptr;
    static int got = 0;
    if (!got) {
        loc = (Loc)__nexa_g3_glproc("glGetUniformLocation");
        u1i = (U1i)__nexa_g3_glproc("glUniform1i");
        u3f = (U3f)__nexa_g3_glproc("glUniform3f");
        u4f = (U4f)__nexa_g3_glproc("glUniform4f");
        um4 = (Um4)__nexa_g3_glproc("glUniformMatrix4fv");
        act = (Act)__nexa_g3_glproc("glActiveTexture");
        got = 1;
    }
    if (!loc || !u1i || !u3f || !u4f || !um4 || !act || !__nexa_gl.GenTextures || !__nexa_gl.TexSubImage2D) return;
#define NEXA_WR_LOC(p, n) loc(p, n)
#endif
    if (slot < 0) {
        slot = 0;
        for (int i = 0; i < 4; i++) if (!progs[i]) { slot = i; break; }
        progs[slot] = prog;
        static const char* const names[6] = { "uWx", "uWxSky", "uWxGrid", "uWxAt", "uToWorld", "" };
        for (int i = 0; i < 5; i++) locs[slot][i] = NEXA_WR_LOC(prog, names[i]);
    }
#undef NEXA_WR_LOC
    const int* u = locs[slot];
    if (u[0] < 0) return;
    // The map, on unit 3: made once a context, sent again when it changed.
    static unsigned tex = 0, tex_gen = 0, sent = 0;
    if (tex && tex_gen != __nexa_g3.ctx_gen) tex = 0;
#if defined(NEXA_WASM)
    glActiveTexture(0x84C3u);
    if (!tex) {
        glGenTextures(1, &tex);
        glBindTexture(0x0DE1u, tex);
        glTexImage2D(0x0DE1u, 0, 0x1908, 64, 64, 0, 0x1908u, 0x1401u, __nexa_g3_wx_gpx);
        glTexParameteri(0x0DE1u, 0x2801u, 0x2600);
        glTexParameteri(0x0DE1u, 0x2800u, 0x2600);
        glTexParameteri(0x0DE1u, 0x2802u, 0x812F);
        glTexParameteri(0x0DE1u, 0x2803u, 0x812F);
        tex_gen = __nexa_g3.ctx_gen; sent = __nexa_g3_wx_gver;
    } else {
        glBindTexture(0x0DE1u, tex);
        if (sent != __nexa_g3_wx_gver) {
            glTexSubImage2D(0x0DE1u, 0, 0, 0, 64, 64, 0x1908u, 0x1401u, __nexa_g3_wx_gpx);
            sent = __nexa_g3_wx_gver;
        }
    }
    glActiveTexture(0x84C0u);
#define NEXA_WR_U1I glUniform1i
#define NEXA_WR_U3F glUniform3f
#define NEXA_WR_U4F glUniform4f
#define NEXA_WR_UM4 glUniformMatrix4fv
#else
    act(0x84C3u);
    if (!tex) {
        __nexa_gl.GenTextures(1, &tex);
        __nexa_gl.BindTexture(0x0DE1u, tex);
        __nexa_gl.TexImage2D(0x0DE1u, 0, 0x1908, 64, 64, 0, 0x1908u, 0x1401u, __nexa_g3_wx_gpx);
        __nexa_gl.TexParameteri(0x0DE1u, 0x2801u, 0x2600);
        __nexa_gl.TexParameteri(0x0DE1u, 0x2800u, 0x2600);
        __nexa_gl.TexParameteri(0x0DE1u, 0x2802u, 0x812F);
        __nexa_gl.TexParameteri(0x0DE1u, 0x2803u, 0x812F);
        tex_gen = __nexa_g3.ctx_gen; sent = __nexa_g3_wx_gver;
    } else {
        __nexa_gl.BindTexture(0x0DE1u, tex);
        if (sent != __nexa_g3_wx_gver) {
            __nexa_gl.TexSubImage2D(0x0DE1u, 0, 0, 0, 64, 64, 0x1908u, 0x1401u, __nexa_g3_wx_gpx);
            sent = __nexa_g3_wx_gver;
        }
    }
    act(0x84C0u);
#define NEXA_WR_U1I u1i
#define NEXA_WR_U3F u3f
#define NEXA_WR_U4F u4f
#define NEXA_WR_UM4 um4
#endif
    const float on = (x.set && x.grid_ok) ? 1.0f : 0.0f;
    NEXA_WR_U4F(u[0], x.wet, x.cover, on, x.flash);
    if (u[1] >= 0) NEXA_WR_U3F(u[1], x.sky[0], x.sky[1], x.sky[2]);
    if (u[2] >= 0) NEXA_WR_U1I(u[2], 3);
    if (u[3] >= 0) NEXA_WR_U4F(u[3], x.grid_x, x.grid_z, __nexa_g3_wx_gbase, 128.0f);
    if (u[4] >= 0) {
        float T[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        if (eye) {
            // The camera's inverse: it is a rotation and a move.
            const float* V = __nexa_g3.view;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) T[c * 4 + r] = V[r * 4 + c];
                T[12 + r] = -(V[r * 4] * V[12] + V[r * 4 + 1] * V[13] + V[r * 4 + 2] * V[14]);
            }
        }
        NEXA_WR_UM4(u[4], 1, 0, T);
    }
#undef NEXA_WR_U1I
#undef NEXA_WR_U3F
#undef NEXA_WR_U4F
#undef NEXA_WR_UM4
}
)NEXA_WR";
}

// The shader text and the calls, into a runtime that has the relief and the
// weather both. wx is the weather's own block, not yet in s.
inline void gfx3dApplyWeatherRelief(std::string& s, std::string& wx) {
    auto all = [&](const std::string& from, const std::string& to) {
        size_t at = 0;
        while ((at = s.find(from, at)) != std::string::npos) { s.replace(at, from.size(), to); at += to.size(); }
    };
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };
    // The relief's GLSL keeps what the weather needs of it: the height under
    // the pixel and the bent normal, flat and at the face where the relief
    // does nothing.
    {
        // Every copy of the relief's globals, in either indentation.
        size_t at = 0;
        const std::string g = "\"vec3 nexaRelit;\\n\"\n";
        while ((at = s.find(g, at)) != std::string::npos) {
            const size_t b = s.rfind('\n', at) + 1;
            const std::string pad = s.substr(b, at - b);
            const std::string add = pad + "\"float nexaWxH;\\n\"\n" + pad + "\"vec3 nexaWxNb;\\n\"\n" + pad + "\"float nexaWxNear;\\n\"\n";
            s.insert(at + g.size(), add);
            at += g.size() + add.size();
        }
    }
    {
        size_t at = 0;
        const std::string g = "\"  nexaAo = 1.0;\\n\"\n";
        while ((at = s.find(g, at)) != std::string::npos) {
            const size_t b = s.rfind('\n', at) + 1;
            const std::string pad = s.substr(b, at - b);
            const std::string add = pad + "\"  nexaWxH = 1.0;\\n\"\n" + pad + "\"  nexaWxNb = vRN;\\n\"\n" + pad + "\"  nexaWxNear = 0.0;\\n\"\n";
            s.insert(at + g.size(), add);
            at += g.size() + add.size();
        }
    }
    {
        // Where it is known, and the weather's GLSL after the function.
        size_t at = 0;
        const std::string g = "\"  nexaRelit = nexaK(Nb, L, lit) / max(nexaK(N, L, 1.0), vec3(0.02)) * nexaAo;\\n\"\n";
        while ((at = s.find(g, at)) != std::string::npos) {
            const size_t b = s.rfind('\n', at) + 1;
            const std::string pad = s.substr(b, at - b);
            std::string add = pad + "\"  nexaWxH = h0;\\n\"\n" + pad + "\"  nexaWxNb = Nb;\\n\"\n" + pad + "\"  nexaWxNear = near;\\n\"\n";
            s.insert(at, add);
            at += add.size() + g.size();
            const std::string close = pad + "\"}\\n\"\n";
            if (s.compare(at, close.size(), close) == 0) {
                const std::string fn = gfx3dReliefLines(pad, gfx3dWeatherReliefGlsl());
                s.insert(at + close.size(), fn);
                at += close.size() + fn.size();
            }
        }
    }
    // The default window: last, before the alpha and the fog.
    put("        \"  gl_FragColor.rgb *= mix(vec3(nexaAo), nexaRelit, nexaSun);\\n\"\n",
        "        \"  gl_FragColor.rgb *= mix(vec3(nexaAo), nexaRelit, nexaSun);\\n\"\n"
        "        \"  gl_FragColor.rgb = nexaWx(gl_FragColor.rgb);\\n\"\n");
    // OpenGL 3.3 and WebGL: after the texture, before the fog.
    all("\n    \"    c *= t.rgb;\\n\"\n    \"  }\\n\"\n    \"  if (uFogOn > 0.5) {\\n\"\n",
        "\n    \"    c *= t.rgb;\\n\"\n    \"  }\\n\"\n    \"  c = nexaWx(c);\\n\"\n    \"  if (uFogOn > 0.5) {\\n\"\n");
    // The calls: at each relief binding, with its program.
    put("        u3f(__nexa_g3_relief_u_up, V[4], V[5], V[6]);\n    }\n#else\n",
        "        u3f(__nexa_g3_relief_u_up, V[4], V[5], V[6]);\n    }\n"
        "    __nexa_g3_wx_relief_gl(__nexa_g3_shadow_recv, 1);\n#else\n");
    put("    if (u[9] >= 0) u3f(u[9], __nexa_g3.eye[0], __nexa_g3.eye[1], __nexa_g3.eye[2]);\n}\n",
        "    if (u[9] >= 0) u3f(u[9], __nexa_g3.eye[0], __nexa_g3.eye[1], __nexa_g3.eye[2]);\n"
        "    __nexa_g3_wx_relief_gl(__nexa_g33_prog, 0);\n}\n");
    put("    if (u[9] >= 0) glUniform3f(u[9], __nexa_g3.eye[0], __nexa_g3.eye[1], __nexa_g3.eye[2]);\n}\n",
        "    if (u[9] >= 0) glUniform3f(u[9], __nexa_g3.eye[0], __nexa_g3.eye[1], __nexa_g3.eye[2]);\n"
        "    __nexa_g3_wx_relief_gl(__nexa_g3_prog, 0);\n}\n");
    put("static int __nexa_g3_relief_cur = 0;\n",
        "static int __nexa_g3_relief_cur = 0;\n"
        "static void __nexa_g3_wx_relief_gl(unsigned prog, int eye);\n");
    if (s.find("void glUniform4f(") == std::string::npos)
        put("void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n",
            "void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n"
            "void glUniform4f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);\n");
    // The map's pixels, each frame the map is made, and the functions ahead
    // of the clear the weather goes in front of.
    const std::string mark = "    @RL_GRID@\n";
    const size_t at = wx.find(mark);
    if (at != std::string::npos) wx.replace(at, mark.size(), "    __nexa_g3_wx_grid_px();\n");
    const std::string fnAt = "// The height of the topmost upward surface";
    const size_t f = wx.find(fnAt);
    if (f != std::string::npos) wx.insert(f, gfx3dWeatherReliefCpp() + "\n");
}
