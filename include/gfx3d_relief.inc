// gfx3d.relief(h, depth): a height image laid over the texture a shape wears,
// so the stone is not a picture of stone pasted flat on a box. White in h is
// the surface, black is `depth` world units below it.
//
// What makes it read as depth, worked out per pixel:
//   - the texture is looked up where the eye's ray meets the height field
//     (twelve steps down it, then the crossing between two), so a groove
//     shows its far wall and slides against the face as the camera moves;
//   - the light is worked out again against the surface bent by h's slope,
//     so a joint's upper lip catches the sun and its lower one falls dark,
//     and the ratio to the flat face's light scales the colour the vertex
//     shading gave -- a flat h changes nothing;
//   - a short march from there toward the sun finds the stone that stands
//     between, so a groove in raking light is half in its own shadow;
//   - the ambient is a little brighter on a face turned up, as under a sky,
//     and low ground a little darker, since less of that sky reaches it.
// Stone turned from the sun, or in a gfx3d.shadow, keeps only the ambient
// modelling.
//
// Every renderer: the legacy window's receiver shader (eye space), the shared
// OpenGL 3.3 / WebGL shader (world space, with a normal buffer per mesh and
// the model matrix), and a pipeline of its own on Vulkan
// (gfx3d_relief_vk.inc). Applied after every other gfx3d slice, and only to a
// program that calls gfx3d.relief, so all others are unchanged.

// The relief's GLSL: its globals and functions, for a shader whose texture
// coordinate arrives as `uv`, after `grad`, which defines NEXA_GRAD(sampler,
// coordinate, dx, dy) for the dialect: a lookup with the gradients given
// rather than taken, so the loops below may stop early -- a texture read
// after a pixel's neighbours have gone their own way would otherwise pick its
// mip level from nothing. vRN and vRP are the surface's normal and position
// in whatever space the shader works in; uToLight, uUp and uEye are in that
// same space.
//
// The work is cut to where it shows: the march down the eye's ray takes 4
// steps at a wall seen square on and up to 14 along it, and stops where it
// lands; the march toward the sun runs only on stone the sun faces, and stops
// once something is in the way. Both marches fade out where one pixel covers
// more than a few of h's texels: past there what they move is finer than the
// screen. The bumps' lighting and the dark joints read h's mipmaps instead,
// so they hold at any distance -- far stone keeps its edges and joints -- and
// stay on until a whole tile is a few pixels.
inline std::string gfx3dReliefGlsl(const std::string& grad, const std::string& uv) {
    std::string g = grad + R"GLSL(vec2 nexaUv;
vec3 nexaRelit;
float nexaAo;
float nexaSun;
vec2 nexaDx;
vec2 nexaDy;
float nexaH(vec2 q) { return NEXA_GRAD(uRelief, q, nexaDx, nexaDy).r; }
vec3 nexaK(vec3 n, vec3 l, float s) { return vec3(uAmb * (0.62 + 0.38 * dot(n, uUp))) + (1.0 - uAmb) * max(dot(n, l), 0.0) * s * uLcol; }
void nexaRelief() {
  nexaUv = UV;
  nexaRelit = vec3(1.0);
  nexaAo = 1.0;
  nexaSun = 0.0;
  if (uReliefOn < 0.5) return;
  vec3 N = normalize(vRN);
  vec3 dp1 = dFdx(vRP);
  vec3 dp2 = dFdy(vRP);
  vec2 du1 = dFdx(UV);
  vec2 du2 = dFdy(UV);
  nexaDx = du1;
  nexaDy = du2;
  vec3 L = normalize(uToLight);
  float nl = dot(N, L);
  nexaSun = smoothstep(0.0, 0.2, nl);
  float foot = max(length(du1 / uRTexel), length(du2 / uRTexel));
  if (foot > 256.0) return;
  float near = 1.0 - smoothstep(2.5, 5.0, foot);
  vec3 p2 = cross(dp2, N);
  vec3 p1 = cross(N, dp1);
  float D = dot(dp1, p2);
  if (abs(D) < 1e-12) D = 1e-12;
  vec3 gu = (p2 * du1.x + p1 * du2.x) / D;
  vec3 gv = (p2 * du1.y + p1 * du2.y) / D;
  vec3 V = normalize(vRP - uEye);
  float vn = max(-dot(V, N), 0.2);
  vec2 off = vec2(dot(gu, V), dot(gv, V)) * (uDepth * near / vn);
  float steps = floor(mix(4.0, 14.0, clamp((1.0 - vn) * 1.25, 0.0, 1.0)));
  float prevF = 0.0;
  float prevD = 1.0 - nexaH(UV);
  float hitF = near > 0.0 ? 1.0 : 0.0;
  for (int i = 1; i <= 14; i++) {
    if (near <= 0.0) break;
    float f = float(i) / steps;
    float d = 1.0 - nexaH(UV + off * f) - f;
    if (d <= 0.0) {
      hitF = prevF + prevD / max(prevD - d, 0.00001) / steps;
      break;
    }
    if (float(i) >= steps) break;
    prevF = f;
    prevD = d;
  }
  nexaUv = UV + off * hitF;
  vec2 e = max(uRTexel, 0.5 * (abs(du1) + abs(du2)));
  float h0 = nexaH(nexaUv);
  float hx = nexaH(nexaUv + vec2(e.x, 0.0)) - nexaH(nexaUv - vec2(e.x, 0.0));
  float hy = nexaH(nexaUv + vec2(0.0, e.y)) - nexaH(nexaUv - vec2(0.0, e.y));
  vec3 Nb = normalize(N - uDepth * (gu * (hx / (2.0 * e.x)) + gv * (hy / (2.0 * e.y))));
  float lit = 1.0;
  if (nl > 0.0 && near > 0.0) {
    vec2 toL = vec2(dot(gu, L), dot(gv, L)) * (uDepth / max(nl, 0.25)) * (1.0 - h0);
    float block = 0.0;
    for (int i = 1; i <= 6; i++) {
      float t = float(i) / 6.0;
      block = max(block, nexaH(nexaUv + toL * t) - (h0 + (1.0 - h0) * t));
      if (block > 0.08) break;
    }
    lit = 1.0 - smoothstep(0.0, 0.08, block) * near;
  }
  nexaAo = mix(0.62, 1.0, smoothstep(0.05, 0.6, h0));
  nexaRelit = nexaK(Nb, L, lit) / max(nexaK(N, L, 1.0), vec3(0.02)) * nexaAo;
}
)GLSL";
    size_t at = 0;
    while ((at = g.find("UV", at)) != std::string::npos) { g.replace(at, 2, uv); at += uv.size(); }
    return g;
}

// NEXA_GRAD for each dialect. Desktop GLSL 1.20 and WebGL 1 have it by
// extension, which every desktop driver and nearly every browser offers;
// without it the lookup takes its own gradients, as it did before.
static const char* const kNexaGradArb =
    "#ifdef GL_ARB_shader_texture_lod\n"
    "#define NEXA_GRAD texture2DGradARB\n"
    "#else\n"
    "#define NEXA_GRAD(s, q, a, b) texture2D(s, q)\n"
    "#endif\n";
static const char* const kNexaGradExt =
    "#ifdef GL_EXT_shader_texture_lod\n"
    "#define NEXA_GRAD texture2DGradEXT\n"
    "#else\n"
    "#define NEXA_GRAD(s, q, a, b) texture2D(s, q)\n"
    "#endif\n";
static const char* const kNexaGradCore = "#define NEXA_GRAD textureGrad\n";

// GLSL text as the C string literal lines a runtime shader is written in.
inline std::string gfx3dReliefLines(const std::string& pad, const std::string& glsl) {
    std::string out;
    size_t at = 0;
    while (at < glsl.size()) {
        size_t nl = glsl.find('\n', at);
        if (nl == std::string::npos) nl = glsl.size();
        out += pad + "\"" + glsl.substr(at, nl - at) + "\\n\"\n";
        at = nl + 1;
    }
    return out;
}

inline void gfx3dApplyReliefVk(std::string& s);

inline void gfx3dApplyRelief(std::string& s) {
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
    const std::string uniforms =
        "uniform sampler2D uRelief;\n"
        "uniform float uReliefOn;\n"
        "uniform float uDepth;\n"
        "uniform vec2 uRTexel;\n"
        "uniform float uAmb;\n"
        "uniform vec3 uLcol;\n"
        "uniform vec3 uToLight;\n"
        "uniform vec3 uUp;\n"
        "uniform vec3 uEye;\n";

    // --- state and the call ------------------------------------------------
    put("static int __nexa_g3_tex_cur = 0;\n",
        R"NEXA_RL(static int __nexa_g3_tex_cur = 0;
// The height image shapes wear now (0: none), and how deep its black is.
static int __nexa_g3_relief_cur = 0;
static float __nexa_g3_relief_depth = 0.05f;
// OpenGL 3.3's and WebGL's part of a draw; a batch calls them before a mesh does.
#if defined(NEXA_WASM)
static void __nexa_g3_relief_use_gl(__nexa_G3Mesh* m, const float* M, unsigned tex);
#else
static void __nexa_g3_relief_use33(__nexa_G3Mesh* m, const float* M, unsigned tex);
#endif
)NEXA_RL");
    put("// The mip levels below a texture:",
        R"NEXA_RL(static void __nexa_gfx3d_relief(int id, double depth) {
    __nexa_g3_relief_cur = (id >= 1 && (size_t)id < __nexa_g3_texs.size() &&
                            !__nexa_g3_texs[(size_t)id].px.empty()) ? id : 0;
    __nexa_g3_relief_depth = depth < 0.0 ? 0.05f : (float)depth;
}

// The mip levels below a texture:)NEXA_RL");

    // --- the legacy window: the receiver's shaders, in eye space -------------
    put(R"NEXA_RL(        "#version 120\n"
        "uniform sampler2D uShadow;\n"
)NEXA_RL",
        R"NEXA_RL(        "#version 120\n"
        "#extension GL_ARB_shader_texture_lod : enable\n"
        "uniform sampler2D uShadow;\n"
)NEXA_RL");
    put(R"NEXA_RL(        "uniform mat4 uLightVP;\n"
)NEXA_RL",
        R"NEXA_RL(        "uniform mat4 uLightVP;\n"
        "varying vec3 vRN;\n"
        "varying vec3 vRP;\n"
)NEXA_RL");
    put(R"NEXA_RL(        "  vLight = uLightVP * gl_Vertex;\n"
)NEXA_RL",
        R"NEXA_RL(        "  vLight = uLightVP * gl_Vertex;\n"
        "  vRN = gl_NormalMatrix * gl_Normal;\n"
        "  vRP = (gl_ModelViewMatrix * gl_Vertex).xyz;\n"
)NEXA_RL");
    put(R"NEXA_RL(        "uniform sampler2D uShadow;\n"
)NEXA_RL",
        R"NEXA_RL(        "uniform sampler2D uShadow;\n"
)NEXA_RL" + gfx3dReliefLines("        ", uniforms +
        "varying vec3 vRN;\n"
        "varying vec3 vRP;"));
    put(R"NEXA_RL(        "vec4 nexaTex() { return uTexOn > 0.5 ? texture2D(uTex, vUv) : vec4(1.0); }\n"
)NEXA_RL",
        gfx3dReliefLines("        ", gfx3dReliefGlsl(kNexaGradArb, "vUv") +
        "vec4 nexaTex() { return uTexOn > 0.5 ? texture2D(uTex, nexaUv) : vec4(1.0); }"));
    put(R"NEXA_RL(        "void main() {\n"
        "  vec3 c = vCol;\n"
)NEXA_RL",
        R"NEXA_RL(        "void main() {\n"
        "  nexaRelief();\n"
        "  vec3 c = vCol;\n"
)NEXA_RL");
    put(R"NEXA_RL(        "        c *= mix(1.0, mix(1.0, 0.42, w), face);\n"
)NEXA_RL",
        R"NEXA_RL(        "        nexaSun *= 1.0 - w * face;\n"
        "        c *= mix(1.0, mix(1.0, 0.42, w), face);\n"
)NEXA_RL");
    put(R"NEXA_RL(        "  gl_FragColor.a = nexaTex().a;\n"
)NEXA_RL",
        R"NEXA_RL(        "  gl_FragColor.rgb *= mix(vec3(nexaAo), nexaRelit, nexaSun);\n"
        "  gl_FragColor.a = nexaTex().a;\n"
)NEXA_RL");

    // The receiver draws a relief shape even with no shadow taken; its uSx of
    // 0 then keeps every pixel out of the shadow test.
    put("    if (__nexa_g3_shadow_have && __nexa_g3_shadow_recv",
        "    if ((__nexa_g3_shadow_have || __nexa_g3_relief_cur) && __nexa_g3_shadow_recv");
    put("        if (u1f && __nexa_g3_shadow_u_sx >= 0) u1f(__nexa_g3_shadow_u_sx, __nexa_g3_shadow_sx);\n",
        "        if (u1f && __nexa_g3_shadow_u_sx >= 0) u1f(__nexa_g3_shadow_u_sx, __nexa_g3_shadow_have ? __nexa_g3_shadow_sx : 0.0f);\n");
    put("        if (u1f && __nexa_g3_shadow_u_texon >= 0) u1f(__nexa_g3_shadow_u_texon, 0.0f);\n",
        "        if (u1f && __nexa_g3_shadow_u_texon >= 0) u1f(__nexa_g3_shadow_u_texon, 0.0f);\n"
        "        __nexa_g3_relief_set(0);\n");
    put("    if (!n || !__nexa_g3_shadow_have || __nexa_g3_shadow_on) {\n",
        "    if (!n || (!__nexa_g3_shadow_have && !__nexa_g3_relief_cur) || __nexa_g3_shadow_on) {\n");
    put("    __nexa_g3_shadow_texon(tex ? 1 : 0);\n",
        "    __nexa_g3_shadow_texon(tex ? 1 : 0);\n"
        "    __nexa_g3_relief_set(tex ? 1 : 0);\n");
    put("static void __nexa_g3_shadow_texon(int on);\n",
        "static void __nexa_g3_shadow_texon(int on);\n"
        "static void __nexa_g3_relief_set(int on);\n"
        "static int __nexa_g3_relief_u_on = -1, __nexa_g3_relief_u_depth = -1, __nexa_g3_relief_u_texel = -1;\n"
        "static int __nexa_g3_relief_u_amb = -1, __nexa_g3_relief_u_lcol = -1, __nexa_g3_relief_u_up = -1;\n");
    put("        __nexa_g3_shadow_u_texon = loc(__nexa_g3_shadow_recv, \"uTexOn\");\n",
        "        __nexa_g3_shadow_u_texon = loc(__nexa_g3_shadow_recv, \"uTexOn\");\n"
        "        __nexa_g3_relief_u_on = loc(__nexa_g3_shadow_recv, \"uReliefOn\");\n"
        "        __nexa_g3_relief_u_depth = loc(__nexa_g3_shadow_recv, \"uDepth\");\n"
        "        __nexa_g3_relief_u_texel = loc(__nexa_g3_shadow_recv, \"uRTexel\");\n"
        "        __nexa_g3_relief_u_amb = loc(__nexa_g3_shadow_recv, \"uAmb\");\n"
        "        __nexa_g3_relief_u_lcol = loc(__nexa_g3_shadow_recv, \"uLcol\");\n"
        "        __nexa_g3_relief_u_up = loc(__nexa_g3_shadow_recv, \"uUp\");\n"
        "        {\n"
        "            const int ur = loc(__nexa_g3_shadow_recv, \"uRelief\");\n"
        "            if (use && u1i && ur >= 0) { use(__nexa_g3_shadow_recv); u1i(ur, 2); use(0); }\n"
        "        }\n");
    // The height image goes on unit 2, uploaded the first time through the
    // same path as any texture: tex_gl binds what it makes to the active unit,
    // so unit 2 is made active first.
    put("// The draw knows whether it bound a texture; the receiver is told here.\n",
        R"NEXA_RL(static void __nexa_g3_relief_set(int on) {
#if !defined(NEXA_WASM)
    if (!__nexa_g3_shadow_bound || __nexa_g3_shadow_on || __nexa_g3_relief_u_on < 0) return;
    typedef void (NEXA_GLAPI *U1f)(int, float);
    typedef void (NEXA_GLAPI *U2f)(int, float, float);
    typedef void (NEXA_GLAPI *U3f)(int, float, float, float);
    typedef void (NEXA_GLAPI *Act)(unsigned int);
    static U1f u1f = nullptr; static U2f u2f = nullptr; static U3f u3f = nullptr; static Act act = nullptr;
    static int got = 0;
    if (!got) {
        u1f = (U1f)__nexa_g3_glproc("glUniform1f");
        u2f = (U2f)__nexa_g3_glproc("glUniform2f");
        u3f = (U3f)__nexa_g3_glproc("glUniform3f");
        act = (Act)__nexa_g3_glproc("glActiveTexture");
        got = 1;
    }
    if (!u1f) return;
    unsigned g = 0;
    if (on && __nexa_g3_relief_cur && act && __nexa_gl.BindTexture) {
        act(0x84C2u);
        const int keep = __nexa_g3_tex_cur;
        __nexa_g3_tex_cur = __nexa_g3_relief_cur;
        g = __nexa_g3_tex_gl();
        __nexa_g3_tex_cur = keep;
        if (g) __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, g);
        act(0x84C0u);
    }
    u1f(__nexa_g3_relief_u_on, g ? 1.0f : 0.0f);
    if (!g) return;
    const __nexa_G3Tex& t = __nexa_g3_texs[(size_t)__nexa_g3_relief_cur];
    if (__nexa_g3_relief_u_depth >= 0) u1f(__nexa_g3_relief_u_depth, __nexa_g3_relief_depth);
    if (__nexa_g3_relief_u_amb >= 0) u1f(__nexa_g3_relief_u_amb, __nexa_g3_ambient);
    if (u2f && __nexa_g3_relief_u_texel >= 0) u2f(__nexa_g3_relief_u_texel, 1.0f / (float)t.w, 1.0f / (float)t.h);
    if (u3f && __nexa_g3_relief_u_lcol >= 0) u3f(__nexa_g3_relief_u_lcol, __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb);
    // The sky is up: the ambient is a little brighter on a face turned to it.
    if (u3f && __nexa_g3_relief_u_up >= 0) {
        const float* V = __nexa_g3.view;
        u3f(__nexa_g3_relief_u_up, V[4], V[5], V[6]);
    }
#else
    (void)on;
#endif
}

// The draw knows whether it bound a texture; the receiver is told here.
)NEXA_RL");

    // --- OpenGL 3.3 and WebGL: the shared shader, in world space -------------
    // Anchored on a newline and exactly four spaces, which is how the shared
    // shaders are written; the legacy receiver's lines are indented eight.
    put("\n    \"attribute vec2 aUV;\\n\"\n    \"uniform mat4 uMVP;\\n\"\n",
        "\n    \"attribute vec2 aUV;\\n\"\n    \"uniform mat4 uMVP;\\n\"\n"
        "    \"attribute vec3 aNrm;\\n\"\n"
        "    \"uniform mat4 uModel;\\n\"\n"
        "    \"varying vec3 vRN;\\n\"\n"
        "    \"varying vec3 vRP;\\n\"\n");
    put("\n    \"in vec2 aUV;\\n\"\n    \"uniform mat4 uMVP;\\n\"\n",
        "\n    \"in vec2 aUV;\\n\"\n    \"uniform mat4 uMVP;\\n\"\n"
        "    \"in vec3 aNrm;\\n\"\n"
        "    \"uniform mat4 uModel;\\n\"\n"
        "    \"out vec3 vRN;\\n\"\n"
        "    \"out vec3 vRP;\\n\"\n");
    all("\n    \"  gl_Position = uMVP * vec4(aPos, 1.0);\\n\"\n",
        "\n    \"  vRP = (uModel * vec4(aPos, 1.0)).xyz;\\n\"\n"
        "    \"  vRN = (uModel * vec4(aNrm, 0.0)).xyz;\\n\"\n"
        "    \"  gl_Position = uMVP * vec4(aPos, 1.0);\\n\"\n");
    put("\n    \"#extension GL_OES_standard_derivatives : enable\\n\"\n",
        "\n    \"#extension GL_OES_standard_derivatives : enable\\n\"\n"
        "    \"#extension GL_EXT_shader_texture_lod : enable\\n\"\n");
    // The relief's slopes come from screen derivatives of world positions,
    // which mediump cannot hold; a phone without highp keeps mediump.
    put("\n    \"precision mediump float;\\n\"\n    \"uniform sampler2D uTex;\\n\"\n",
        "\n    \"#ifdef GL_FRAGMENT_PRECISION_HIGH\\n\"\n"
        "    \"precision highp float;\\n\"\n"
        "    \"#else\\n\"\n"
        "    \"precision mediump float;\\n\"\n"
        "    \"#endif\\n\"\n"
        "    \"uniform sampler2D uTex;\\n\"\n");
    // The relief goes just ahead of main in both fragment shaders, whatever
    // other slices (the fog's uniforms, say) have put between there and the
    // inputs; which dialect a main is in is told by the shader it sits in.
    {
        const std::string mainAt = "\n    \"void main() {\\n\"\n    \"  vec3 c = vCol;\\n\"\n";
        size_t at = 0;
        while ((at = s.find(mainAt, at)) != std::string::npos) {
            const size_t head = s.rfind("static const char*", at);
            const int core = head != std::string::npos &&
                s.find("out vec4 fragColor;", head) != std::string::npos &&
                s.find("out vec4 fragColor;", head) < at;
            const std::string with = "\n" +
                gfx3dReliefLines("    ", uniforms + (core ? "in vec3 vRN;\nin vec3 vRP;\n" : "varying vec3 vRN;\nvarying vec3 vRP;\n") +
                                           gfx3dReliefGlsl(core ? kNexaGradCore : kNexaGradExt, "vUV")) +
                "    \"void main() {\\n\"\n    \"  nexaRelief();\\n\"\n    \"  vec3 c = vCol;\\n\"\n";
            s.replace(at, mainAt.size(), with);
            at += with.size();
        }
    }
    put("\n    \"    vec4 t = texture2D(uTex, vUV);\\n\"\n",
        "\n    \"    vec4 t = texture2D(uTex, nexaUv);\\n\"\n");
    put("\n    \"    vec4 t = texture(uTex, vUV);\\n\"\n",
        "\n    \"    vec4 t = texture(uTex, nexaUv);\\n\"\n");
    all("\n    \"        c *= mix(1.0, 0.42, w);\\n\"\n",
        "\n    \"        nexaSun *= 1.0 - w;\\n\"\n"
        "    \"        c *= mix(1.0, 0.42, w);\\n\"\n");
    put("\n    \"  gl_FragColor = vec4(c, 1.0);\\n\"\n",
        "\n    \"  c *= mix(vec3(nexaAo), nexaRelit, nexaSun);\\n\"\n"
        "    \"  gl_FragColor = vec4(c, 1.0);\\n\"\n");
    put("\n    \"  fragColor = vec4(c, 1.0);\\n\"\n",
        "\n    \"  c *= mix(vec3(nexaAo), nexaRelit, nexaSun);\\n\"\n"
        "    \"  fragColor = vec4(c, 1.0);\\n\"\n");

    // Each mesh keeps its normals in a buffer too, sent once.
    put("    unsigned gl_uv = 0;",
        "    unsigned gl_nrm = 0;     // 3.3 / WebGL: nrm, for gfx3d.relief\n"
        "    unsigned gl_uv = 0;");
    put("        m.gl_uv = 0;\n        m.gl_gen = __nexa_g3.ctx_gen;\n",
        "        m.gl_uv = 0;\n        m.gl_nrm = 0;\n        m.gl_gen = __nexa_g3.ctx_gen;\n");

    // The uniforms both backends set: uModel, uRelief, uReliefOn, uDepth,
    // uRTexel, uAmb, uLcol, uToLight, uUp, uEye.
    const std::string names =
        "static const char* const __nexa_g3_rl_names[10] = { \"uModel\", \"uRelief\", \"uReliefOn\", \"uDepth\",\n"
        "    \"uRTexel\", \"uAmb\", \"uLcol\", \"uToLight\", \"uUp\", \"uEye\" };\n";

    // OpenGL 3.3.
    put("static __nexa_GLint __nexa_g33_u_mvp = -1;\n",
        "static __nexa_GLint __nexa_g33_u_mvp = -1;\n"
        "static __nexa_GLint __nexa_g33_a_nrm = -1;\n"
        "static __nexa_GLint __nexa_g33_rl[10] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };\n"
        "static __nexa_GLuint __nexa_g33_rl_prog = 0;\n" + names);
    put("    __nexa_g33_a_uv = __nexa_g33.GetAttribLocation(__nexa_g33_prog, \"aUV\");\n",
        "    __nexa_g33_a_uv = __nexa_g33.GetAttribLocation(__nexa_g33_prog, \"aUV\");\n"
        "    __nexa_g33_a_nrm = __nexa_g33.GetAttribLocation(__nexa_g33_prog, \"aNrm\");\n"
        "    for (int i = 0; i < 10; i++) __nexa_g33_rl[i] = __nexa_g33.GetUniformLocation(__nexa_g33_prog, __nexa_g3_rl_names[i]);\n"
        "    __nexa_g33_rl_prog = __nexa_g33_prog;\n");
    put("    if (utex >= 0) __nexa_g33.Uniform1i(utex, 0);\n",
        "    if (utex >= 0) __nexa_g33.Uniform1i(utex, 0);\n"
        "    if (__nexa_g33_rl[1] >= 0) __nexa_g33.Uniform1i(__nexa_g33_rl[1], 2);\n");
    put("static int __nexa_g3_core_mesh(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n",
        R"NEXA_RL(// The relief's part of a 3.3 draw, with the program already in use: the
// normals, the height image on unit 2, and what the shader needs to know.
// Off for a batch, a shape with no texture, and a program's own shader.
static void __nexa_g3_relief_use33(__nexa_G3Mesh* m, const float* M, unsigned tex) {
    if (__nexa_g33_prog != __nexa_g33_rl_prog) return;
    typedef void (NEXA_GLAPI *U2f)(int, float, float);
    typedef void (NEXA_GLAPI *U3f)(int, float, float, float);
    typedef void (NEXA_GLAPI *Act)(unsigned int);
    static U2f u2f = nullptr; static U3f u3f = nullptr; static Act act = nullptr;
    static int got = 0;
    if (!got) {
        u2f = (U2f)__nexa_g3_glproc("glUniform2f");
        u3f = (U3f)__nexa_g3_glproc("glUniform3f");
        act = (Act)__nexa_g3_glproc("glActiveTexture");
        got = 1;
    }
    unsigned g = 0;
    if (m && M && tex && __nexa_g3_relief_cur && !__nexa_g3_shadow_on && __nexa_g33_a_nrm >= 0 &&
        m->nrm.size() >= m->pos.size() && act && u2f && u3f) {
        act(0x84C2u);
        const int keep = __nexa_g3_tex_cur;
        __nexa_g3_tex_cur = __nexa_g3_relief_cur;
        g = __nexa_g3_tex_gl();
        __nexa_g3_tex_cur = keep;
        if (g) __nexa_gl.BindTexture(NEXA_GL_TEXTURE_2D, g);
        act(0x84C0u);
    }
    if (__nexa_g33_rl[2] >= 0) __nexa_g33.Uniform1f(__nexa_g33_rl[2], g ? 1.0f : 0.0f);
    if (!g) {
        if (__nexa_g33_a_nrm >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_nrm);
        return;
    }
    if (!m->gl_nrm) {
        __nexa_g33.GenBuffers(1, &m->gl_nrm);
        __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m->gl_nrm);
        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m->nrm.size() * sizeof(float)),
                              m->nrm.data(), NEXA_GL_STATIC_DRAW);
    }
    __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m->gl_nrm);
    __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_nrm);
    __nexa_g33.VertexAttribPointer((__nexa_GLuint)__nexa_g33_a_nrm, 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);
    const __nexa_G3Tex& t = __nexa_g3_texs[(size_t)__nexa_g3_relief_cur];
    const __nexa_GLint* u = __nexa_g33_rl;
    if (u[0] >= 0) __nexa_g33.UniformMatrix4fv(u[0], 1, 0, M);
    if (u[3] >= 0) __nexa_g33.Uniform1f(u[3], __nexa_g3_relief_depth);
    if (u[4] >= 0) u2f(u[4], 1.0f / (float)t.w, 1.0f / (float)t.h);
    if (u[5] >= 0) __nexa_g33.Uniform1f(u[5], __nexa_g3_ambient);
    if (u[6] >= 0) u3f(u[6], __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb);
    if (u[7] >= 0) u3f(u[7], __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz);
    if (u[8] >= 0) u3f(u[8], 0.0f, 1.0f, 0.0f);
    if (u[9] >= 0) u3f(u[9], __nexa_g3.eye[0], __nexa_g3.eye[1], __nexa_g3.eye[2]);
}

static int __nexa_g3_core_mesh(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {
)NEXA_RL");
    put("    __nexa_g33.Uniform1f(__nexa_g33_u_cut, cut ? 1.0f : 0.0f);\n",
        "    __nexa_g33.Uniform1f(__nexa_g33_u_cut, cut ? 1.0f : 0.0f);\n"
        "    __nexa_g3_relief_use33(&m, M, tex);\n");
    put("    __nexa_g33.Uniform1f(__nexa_g33_u_cut, 0.0f);\n",
        "    __nexa_g33.Uniform1f(__nexa_g33_u_cut, 0.0f);\n"
        "    __nexa_g3_relief_use33(nullptr, nullptr, 0);\n");

    // WebGL: the same, with the browser's own entry points.
    if (s.find("void glUniform3f(") == std::string::npos)
        put("void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n",
            "void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n"
            "void glUniform3f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);\n");
    if (s.find("void glUniform2f(") == std::string::npos)
        put("void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n",
            "void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n"
            "void glUniform2f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat);\n");
    put("static __nexa_GLint  __nexa_g3_u_mvp = -1;\n",
        "static __nexa_GLint  __nexa_g3_u_mvp = -1;\n"
        "static __nexa_GLint  __nexa_g3_a_nrm = -1;\n"
        "static __nexa_GLint  __nexa_g3_rl[10] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };\n" + names);
    put("    __nexa_g3_a_uv = glGetAttribLocation(__nexa_g3_prog, \"aUV\");\n",
        "    __nexa_g3_a_uv = glGetAttribLocation(__nexa_g3_prog, \"aUV\");\n"
        "    __nexa_g3_a_nrm = glGetAttribLocation(__nexa_g3_prog, \"aNrm\");\n"
        "    for (int i = 0; i < 10; i++) __nexa_g3_rl[i] = glGetUniformLocation(__nexa_g3_prog, __nexa_g3_rl_names[i]);\n");
    put("    glUniform1f(__nexa_g3_u_texon, 0.0f);\n    glGenBuffers(1, &__nexa_g3_vbo);\n",
        "    glUniform1f(__nexa_g3_u_texon, 0.0f);\n"
        "    if (__nexa_g3_rl[1] >= 0) glUniform1i(__nexa_g3_rl[1], 2);\n"
        "    glGenBuffers(1, &__nexa_g3_vbo);\n");
    put("// A cached mesh: its corners live in a buffer of their own, sent once, and each\n",
        R"NEXA_RL(static void __nexa_g3_relief_use_gl(__nexa_G3Mesh* m, const float* M, unsigned tex) {
    unsigned g = 0;
    if (m && M && tex && __nexa_g3_relief_cur && !__nexa_g3_shadow_on && __nexa_g3_a_nrm >= 0 &&
        m->nrm.size() >= m->pos.size()) {
        glActiveTexture(0x84C2u);
        const int keep = __nexa_g3_tex_cur;
        __nexa_g3_tex_cur = __nexa_g3_relief_cur;
        g = __nexa_g3_tex_gl();
        __nexa_g3_tex_cur = keep;
        if (g) glBindTexture(NEXA_GL_TEXTURE_2D, g);
        glActiveTexture(0x84C0u);
    }
    if (__nexa_g3_rl[2] >= 0) glUniform1f(__nexa_g3_rl[2], g ? 1.0f : 0.0f);
    if (!g) {
        if (__nexa_g3_a_nrm >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_nrm);
        return;
    }
    if (!m->gl_nrm) {
        glGenBuffers(1, &m->gl_nrm);
        glBindBuffer(NEXA_GL_ARRAY_BUFFER, m->gl_nrm);
        glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m->nrm.size() * sizeof(float)),
                     m->nrm.data(), NEXA_GL_STATIC_DRAW);
    }
    glBindBuffer(NEXA_GL_ARRAY_BUFFER, m->gl_nrm);
    glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_nrm);
    glVertexAttribPointer((__nexa_GLuint)__nexa_g3_a_nrm, 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);
    const __nexa_G3Tex& t = __nexa_g3_texs[(size_t)__nexa_g3_relief_cur];
    const __nexa_GLint* u = __nexa_g3_rl;
    if (u[0] >= 0) glUniformMatrix4fv(u[0], 1, 0, M);
    if (u[3] >= 0) glUniform1f(u[3], __nexa_g3_relief_depth);
    if (u[4] >= 0) glUniform2f(u[4], 1.0f / (float)t.w, 1.0f / (float)t.h);
    if (u[5] >= 0) glUniform1f(u[5], __nexa_g3_ambient);
    if (u[6] >= 0) glUniform3f(u[6], __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb);
    if (u[7] >= 0) glUniform3f(u[7], __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz);
    if (u[8] >= 0) glUniform3f(u[8], 0.0f, 1.0f, 0.0f);
    if (u[9] >= 0) glUniform3f(u[9], __nexa_g3.eye[0], __nexa_g3.eye[1], __nexa_g3.eye[2]);
}

// A cached mesh: its corners live in a buffer of their own, sent once, and each
)NEXA_RL");
    put("    glUniform1f(__nexa_g3_u_texon, tex ? 1.0f : 0.0f);\n",
        "    glUniform1f(__nexa_g3_u_texon, tex ? 1.0f : 0.0f);\n"
        "    __nexa_g3_relief_use_gl(&m, M, tex);\n");
    put("    glUniform1f(__nexa_g3_u_texon, 0.0f);\n    if (__nexa_g3_a_uv >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);\n",
        "    glUniform1f(__nexa_g3_u_texon, 0.0f);\n"
        "    __nexa_g3_relief_use_gl(nullptr, nullptr, 0);\n"
        "    if (__nexa_g3_a_uv >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);\n");

    gfx3dApplyReliefVk(s);
}

#include "gfx3d_relief_vk.inc"
