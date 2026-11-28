// gfx3d.relief(h, depth): a height image laid over the texture a shape wears,
// so the stone is not a picture of stone pasted flat on a box. White in h is
// the surface, black is `depth` world units below it.
//
// Two things make it read as depth, both in the receiver shader gfx3d.shadow
// already draws lit shapes with:
//   - the light is worked out again per pixel against the surface bent by
//     h's slope, so a joint's upper lip catches the sun and its lower one
//     falls dark, and the ratio to the flat face's light scales the colour
//     the vertex shading gave -- a flat h changes nothing;
//   - the texture is looked up where the eye's ray meets the height field
//     (twelve steps down it, then the crossing between two), so a groove
//     shows its far wall and slides against the face as the camera moves.
// The ambient is a little brighter on a face turned up, as under a sky, so
// stone the sun misses still shows its lips. Low ground is darkened a little
// too, since less of the sky reaches it, and a pixel in a shadow keeps only
// those two, not the sun's modelling.
//
// The default OpenGL window only, as the bloom and the look are; elsewhere
// the call is kept and does nothing. Applied after every other gfx3d slice,
// and only to a program that calls gfx3d.relief, so all others are unchanged.
inline void gfx3dApplyRelief(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    // --- state and the call ------------------------------------------------
    put("static int __nexa_g3_tex_cur = 0;\n",
        R"NEXA_RL(static int __nexa_g3_tex_cur = 0;
// The height image shapes wear now (0: none), and how deep its black is.
static int __nexa_g3_relief_cur = 0;
static float __nexa_g3_relief_depth = 0.05f;
)NEXA_RL");
    put("// The mip levels below a texture:",
        R"NEXA_RL(static void __nexa_gfx3d_relief(int id, double depth) {
    __nexa_g3_relief_cur = (id >= 1 && (size_t)id < __nexa_g3_texs.size() &&
                            !__nexa_g3_texs[(size_t)id].px.empty()) ? id : 0;
    __nexa_g3_relief_depth = depth < 0.0 ? 0.05f : (float)depth;
}

// The mip levels below a texture:)NEXA_RL");

    // --- the receiver's shaders --------------------------------------------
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
        "uniform sampler2D uRelief;\n"
        "uniform float uReliefOn;\n"
        "uniform float uDepth;\n"
        "uniform vec2 uRTexel;\n"
        "uniform float uAmb;\n"
        "uniform vec3 uLcol;\n"
        "uniform vec3 uToLight;\n"
        "uniform vec3 uUp;\n"
        "varying vec3 vRN;\n"
        "varying vec3 vRP;\n"
)NEXA_RL");
    // gu and gv are how fast the texture's u and v grow per world unit along
    // the surface, from the screen derivatives of the position and of the
    // coordinates; with them a world depth becomes a texture offset and a
    // texture slope becomes a world one, at any tiling and on any shape.
    put(R"NEXA_RL(        "vec4 nexaTex() { return uTexOn > 0.5 ? texture2D(uTex, vUv) : vec4(1.0); }\n"
)NEXA_RL",
        R"NEXA_RL(        "vec2 nexaUv;\n"
        "vec3 nexaRelit;\n"
        "float nexaAo;\n"
        "float nexaSun;\n"
        "vec4 nexaTex() { return uTexOn > 0.5 ? texture2D(uTex, nexaUv) : vec4(1.0); }\n"
        "float nexaH(vec2 q) { return texture2D(uRelief, q).r; }\n"
        "vec3 nexaK(vec3 n, vec3 l) { return vec3(uAmb * (0.78 + 0.22 * dot(n, uUp))) + (1.0 - uAmb) * max(dot(n, l), 0.0) * uLcol; }\n"
        "void nexaRelief() {\n"
        "  nexaUv = vUv;\n"
        "  nexaRelit = vec3(1.0);\n"
        "  nexaAo = 1.0;\n"
        "  nexaSun = 0.0;\n"
        "  if (uReliefOn < 0.5) return;\n"
        "  vec3 N = normalize(vRN);\n"
        "  vec3 dp1 = dFdx(vRP);\n"
        "  vec3 dp2 = dFdy(vRP);\n"
        "  vec2 du1 = dFdx(vUv);\n"
        "  vec2 du2 = dFdy(vUv);\n"
        "  vec3 p2 = cross(dp2, N);\n"
        "  vec3 p1 = cross(N, dp1);\n"
        "  float D = dot(dp1, p2);\n"
        "  if (abs(D) < 1e-14) D = 1e-14;\n"
        "  vec3 gu = (p2 * du1.x + p1 * du2.x) / D;\n"
        "  vec3 gv = (p2 * du1.y + p1 * du2.y) / D;\n"
        "  vec3 V = normalize(vRP);\n"
        "  float vn = max(-dot(V, N), 0.2);\n"
        "  vec2 off = vec2(dot(gu, V), dot(gv, V)) * (uDepth / vn);\n"
        "  float prevF = 0.0;\n"
        "  float prevD = 1.0 - nexaH(vUv);\n"
        "  float hitF = 1.0;\n"
        "  float found = 0.0;\n"
        "  for (int i = 1; i <= 12; i++) {\n"
        "    float f = float(i) / 12.0;\n"
        "    float d = 1.0 - nexaH(vUv + off * f) - f;\n"
        "    float now = (1.0 - found) * step(d, 0.0);\n"
        "    hitF = mix(hitF, prevF + prevD / max(prevD - d, 0.00001) / 12.0, now);\n"
        "    found = max(found, now);\n"
        "    prevF = f;\n"
        "    prevD = d;\n"
        "  }\n"
        "  nexaUv = vUv + off * hitF;\n"
        "  vec2 e = max(uRTexel, 0.5 * (abs(du1) + abs(du2)));\n"
        "  float hx = nexaH(nexaUv + vec2(e.x, 0.0)) - nexaH(nexaUv - vec2(e.x, 0.0));\n"
        "  float hy = nexaH(nexaUv + vec2(0.0, e.y)) - nexaH(nexaUv - vec2(0.0, e.y));\n"
        "  vec3 Nb = normalize(N - uDepth * (gu * (hx / (2.0 * e.x)) + gv * (hy / (2.0 * e.y))));\n"
        "  vec3 L = normalize(uToLight);\n"
        // Stone turned away from the sun gets none of its modelling: the
        // shadow test skips those faces, so nothing else would say it is dark.
        "  nexaSun = smoothstep(0.0, 0.2, dot(N, L));\n"
        "  nexaAo = mix(0.74, 1.0, smoothstep(0.05, 0.6, nexaH(nexaUv)));\n"
        "  nexaRelit = nexaK(Nb, L) / max(nexaK(N, L), vec3(0.02)) * nexaAo;\n"
        "}\n"
)NEXA_RL");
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

    // --- binding -------------------------------------------------------------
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
}
