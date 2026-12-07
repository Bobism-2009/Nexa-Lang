// gfx3d.glint. A tight highlight where the sun or the lamp bounces toward
// the camera. A program that never calls it does not run this, so its source
// stays as written. Applied after the lamp: the sun's highlight is added
// before a shadow darkens the colour, and the lamp's is added after, the
// same way the lamp's own light is.
// OpenGL 3.3 and WebGL: the highlight a pixel at a time, in the shared
// shader, as the default OpenGL window's own shader works it out. The sums
// are those of __nexa_g3_glint_add, in world space: the shape's normal (its
// mesh's, or the face's own from screen derivatives), the eye, the sun and
// the lamp. The sun's is added before a shadow darkens the colour, the
// lamp's after; both before the fog. Over a texture too, so a shape wearing
// one needs no second draw on these two.
// The other half of it: each mesh's normals in a buffer, sent once, and the
// uniforms set before each 3.3 or WebGL draw and turned off after it, so a
// draw that is not a shape (the mirror's pane) gets none.
inline void gfx3dGlintPerPixelRuntime(std::string& s, bool lamp) {
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };
    auto after = [&](const std::string& at, const std::string& add) { put(at, at + add); };
    auto before = [&](const std::string& at, const std::string& add) { put(at, add + at); };

    after("    unsigned gl_pos = 0;     // WebGL / 3.3: pos, uploaded once\n",
          "    unsigned gl_gnrm = 0;    // WebGL / 3.3: nrm, for gfx3d.glint\n");
    before("        m.gl_pos = 0;\n        m.gl_uv = 0;\n", "        m.gl_gnrm = 0;\n");

    // What both backends send: the model matrix and the one for its normals,
    // the eye, the sun, the level, and the lamp where there is one.
    before("static void __nexa_g3_apply_camera(void) {\n",
        "struct __nexa_G3GlPx {\n"
        "    float m[16], nm[9], eye[3], sun[3], sunCol[3], lv, side, mesh, lamp[3], lampCol[3], reach;\n"
        "};\n"
        "static const char* const __nexa_g3_glpx_names[11] = { \"uGlM\", \"uGlNM\", \"uGlEye\", \"uGlSun\",\n"
        "    \"uGlSunCol\", \"uGlLv\", \"uGlSide\", \"uGlMesh\", \"uGlLamp\", \"uGlLampCol\", \"uGlReach\" };\n"
        "static int __nexa_g3_glpx_on = 0;  // set by a draw, cleared after it\n"
        "static void __nexa_g3_glpx_vals(__nexa_G3GlPx& v, const float* M, int mesh, int side);\n");
    std::string vals =
        "static void __nexa_g3_glpx_vals(__nexa_G3GlPx& v, const float* M, int mesh, int side) {\n"
        "    static const float I[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };\n"
        "    if (!M) M = I;\n"
        "    for (int i = 0; i < 16; i++) v.m[i] = M[i];\n"
        "    // The normals' matrix: the cofactors of M's turn, its columns the\n"
        "    // crosses of M's, the right way out when M mirrors.\n"
        "    const float* c[3] = { M, M + 4, M + 8 };\n"
        "    for (int k = 0; k < 3; k++) {\n"
        "        const float* a = c[(k + 1) % 3];\n"
        "        const float* b = c[(k + 2) % 3];\n"
        "        v.nm[k * 3] = a[1] * b[2] - a[2] * b[1];\n"
        "        v.nm[k * 3 + 1] = a[2] * b[0] - a[0] * b[2];\n"
        "        v.nm[k * 3 + 2] = a[0] * b[1] - a[1] * b[0];\n"
        "    }\n"
        "    if (M[0] * v.nm[0] + M[1] * v.nm[1] + M[2] * v.nm[2] < 0.0f)\n"
        "        for (int i = 0; i < 9; i++) v.nm[i] = -v.nm[i];\n"
        "    for (int i = 0; i < 3; i++) v.eye[i] = __nexa_g3.eye[i];\n"
        "    float lx = __nexa_g3_lx, ly = __nexa_g3_ly, lz = __nexa_g3_lz;\n"
        "    float ll = std::sqrt(lx * lx + ly * ly + lz * lz);\n"
        "    if (ll > 1e-8f) { lx /= ll; ly /= ll; lz /= ll; }\n"
        "    v.sun[0] = lx; v.sun[1] = ly; v.sun[2] = lz;\n"
        "    v.sunCol[0] = __nexa_g3_lr; v.sunCol[1] = __nexa_g3_lg; v.sunCol[2] = __nexa_g3_lb;\n"
        "    v.lv = __nexa_g3_glint;\n"
        "    v.side = side ? 1.0f : 0.0f;\n"
        "    v.mesh = mesh ? 1.0f : 0.0f;\n"
        "    v.reach = 0.0f;\n";
    if (lamp) {
        vals +=
            "    if (__nexa_g3_lamp_on && __nexa_g3_lamp_reach > 0.0f) {\n"
            "        v.lamp[0] = __nexa_g3_lamp_x; v.lamp[1] = __nexa_g3_lamp_y; v.lamp[2] = __nexa_g3_lamp_z;\n"
            "        v.lampCol[0] = __nexa_g3_lamp_r; v.lampCol[1] = __nexa_g3_lamp_g; v.lampCol[2] = __nexa_g3_lamp_b;\n"
            "        v.reach = __nexa_g3_lamp_reach;\n"
            "    }\n";
    }
    vals += "}\n\n";
    before("static void __nexa_g3_glint_one(float* rgb, float wx, float wy, float wz,\n", vals);

    // The uniforms a draw sets, the same on both: the program's locations in
    // u, its uniform calls in the macros the two bodies below spell out.
    auto body = [&](const std::string& pre, const std::string& u, const std::string& a,
                    const std::string& f1, const std::string& f3, const std::string& m3,
                    const std::string& m4, const std::string& buf) {
        return
            "    if (off || !__nexa_g3_glint_on || __nexa_g3_glint <= 0.0f) return;\n"
            "    __nexa_G3GlPx v;\n"
            "    const int mesh = m && !m->nrm.empty() && m->nrm.size() >= m->pos.size();\n"
            "    __nexa_g3_glpx_vals(v, M, mesh, m ? m->two_sided : __nexa_g3_two_sided);\n"
            "    const __nexa_GLint* u = " + u + ";\n"
            "    __nexa_g3_glpx_on = 1;\n"
            "    if (u[5] >= 0) " + f1 + "(u[5], v.lv);\n"
            "    if (mesh && " + a + " >= 0) {\n"
            "        if (!m->gl_gnrm) {\n"
            "            " + pre + "GenBuffers(1, &m->gl_gnrm);\n"
            "            " + pre + "BindBuffer(NEXA_GL_ARRAY_BUFFER, m->gl_gnrm);\n"
            "            " + pre + "BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m->nrm.size() * sizeof(float)),\n"
            "                " + buf + "m->nrm.data(), NEXA_GL_STATIC_DRAW);\n"
            "        }\n"
            "        " + pre + "BindBuffer(NEXA_GL_ARRAY_BUFFER, m->gl_gnrm);\n"
            "        " + pre + "EnableVertexAttribArray((__nexa_GLuint)" + a + ");\n"
            "        " + pre + "VertexAttribPointer((__nexa_GLuint)" + a + ", 3, NEXA_GL_FLOAT, 0, 0, (const void*)0);\n"
            "    }\n"
            "    if (u[0] >= 0) " + m4 + "(u[0], 1, 0, v.m);\n"
            "    if (u[1] >= 0) " + m3 + "(u[1], 1, 0, v.nm);\n"
            "    if (u[2] >= 0) " + f3 + "(u[2], v.eye[0], v.eye[1], v.eye[2]);\n"
            "    if (u[3] >= 0) " + f3 + "(u[3], v.sun[0], v.sun[1], v.sun[2]);\n"
            "    if (u[4] >= 0) " + f3 + "(u[4], v.sunCol[0], v.sunCol[1], v.sunCol[2]);\n"
            "    if (u[6] >= 0) " + f1 + "(u[6], v.side);\n"
            "    if (u[7] >= 0) " + f1 + "(u[7], v.mesh);\n" +
            (lamp ?
            "    if (u[8] >= 0) " + f3 + "(u[8], v.lamp[0], v.lamp[1], v.lamp[2]);\n"
            "    if (u[9] >= 0) " + f3 + "(u[9], v.lampCol[0], v.lampCol[1], v.lampCol[2]);\n"
            "    if (u[10] >= 0) " + f1 + "(u[10], v.reach);\n" : std::string());
    };

    // OpenGL 3.3.
    after("static __nexa_GLint __nexa_g33_u_mvp = -1;\n",
          "static __nexa_GLint __nexa_g33_a_gln = -1;\n"
          "static __nexa_GLint __nexa_g33_gp[11] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };\n"
          "static __nexa_GLuint __nexa_g33_gp_prog = 0;\n");
    after("    __nexa_g33_a_uv = __nexa_g33.GetAttribLocation(__nexa_g33_prog, \"aUV\");\n",
          "    __nexa_g33_a_gln = __nexa_g33.GetAttribLocation(__nexa_g33_prog, \"aGlN\");\n"
          "    for (int i = 0; i < 11; i++) __nexa_g33_gp[i] = __nexa_g33.GetUniformLocation(__nexa_g33_prog, __nexa_g3_glpx_names[i]);\n"
          "    __nexa_g33_gp_prog = __nexa_g33_prog;\n");
    before("static void __nexa_g3_core_mvp(const float* M, float* mvp) {\n",
        "// gfx3d.glint's part of a 3.3 draw, with the program in use. A batch has\n"
        "// no normals of its own: its faces' come from the shader.\n"
        "static void __nexa_g3_glpx_use33(__nexa_G3Mesh* m, const float* M, int off) {\n"
        "    if (__nexa_g33_prog != __nexa_g33_gp_prog) return;\n"
        "    typedef void (NEXA_GLAPI *U3f)(int, float, float, float);\n"
        "    typedef void (NEXA_GLAPI *Um3)(int, int, unsigned char, const float*);\n"
        "    static U3f u3f = nullptr; static Um3 um3 = nullptr;\n"
        "    static int got = 0;\n"
        "    if (!got) {\n"
        "        u3f = (U3f)__nexa_g3_glproc(\"glUniform3f\");\n"
        "        um3 = (Um3)__nexa_g3_glproc(\"glUniformMatrix3fv\");\n"
        "        got = 1;\n"
        "    }\n"
        "    if (!u3f || !um3) off = 1;\n" +
        body("__nexa_g33.", "__nexa_g33_gp", "__nexa_g33_a_gln", "__nexa_g33.Uniform1f", "u3f", "um3",
             "__nexa_g33.UniformMatrix4fv", "                      ") +
        "}\n"
        "\n"
        "static void __nexa_g3_glpx_off33(void) {\n"
        "    if (!__nexa_g3_glpx_on || __nexa_g33_prog != __nexa_g33_gp_prog) return;\n"
        "    __nexa_g3_glpx_on = 0;\n"
        "    if (__nexa_g33_gp[5] >= 0) __nexa_g33.Uniform1f(__nexa_g33_gp[5], 0.0f);\n"
        "    if (__nexa_g33_a_gln >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_gln);\n"
        "}\n"
        "\n");
    after("    __nexa_g33.Uniform1f(__nexa_g33_u_cut, cut ? 1.0f : 0.0f);\n",
          "    __nexa_g3_glpx_use33(&m, M, cut);\n");
    after("    __nexa_g33.Uniform1f(__nexa_g33_u_cut, 0.0f);\n",
          "    __nexa_g3_glpx_use33(nullptr, nullptr, __nexa_g3_prim);\n");
    put("    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));\n"
        "    if (both) __nexa_gl.Enable(NEXA_GL_CULL_FACE);\n    return 1;\n",
        "    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));\n"
        "    if (both) __nexa_gl.Enable(NEXA_GL_CULL_FACE);\n"
        "    __nexa_g3_glpx_off33();\n    return 1;\n");
    after("    if (__nexa_g33_a_uv >= 0) __nexa_g33.DisableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);\n"
          "    __nexa_gl.DrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);\n",
          "    __nexa_g3_glpx_off33();\n");

    // WebGL.
    if (s.find("void glUniform3f(") == std::string::npos)
        after("void glUniform1f(__nexa_GLint, __nexa_GLfloat);\n",
              "void glUniform3f(__nexa_GLint, __nexa_GLfloat, __nexa_GLfloat, __nexa_GLfloat);\n");
    after("void glUniformMatrix4fv(__nexa_GLint, __nexa_GLsizei, __nexa_GLubyte, const __nexa_GLfloat*);\n",
          "void glUniformMatrix3fv(__nexa_GLint, __nexa_GLsizei, __nexa_GLubyte, const __nexa_GLfloat*);\n");
    after("static __nexa_GLint  __nexa_g3_u_mvp = -1;\n",
          "static __nexa_GLint  __nexa_g3_a_gln = -1;\n"
          "static __nexa_GLint  __nexa_g3_gp[11] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };\n");
    after("    __nexa_g3_a_uv = glGetAttribLocation(__nexa_g3_prog, \"aUV\");\n",
          "    __nexa_g3_a_gln = glGetAttribLocation(__nexa_g3_prog, \"aGlN\");\n"
          "    for (int i = 0; i < 11; i++) __nexa_g3_gp[i] = glGetUniformLocation(__nexa_g3_prog, __nexa_g3_glpx_names[i]);\n");
    before("// WebGL keeps no camera of its own, so the matrices go in as a uniform at\n",
        "// gfx3d.glint's part of a WebGL draw, as __nexa_g3_glpx_use33.\n"
        "static void __nexa_g3_glpx_use_gl(__nexa_G3Mesh* m, const float* M, int off) {\n" +
        body("gl", "__nexa_g3_gp", "__nexa_g3_a_gln", "glUniform1f", "glUniform3f", "glUniformMatrix3fv",
             "glUniformMatrix4fv", "           ") +
        "}\n"
        "\n"
        "static void __nexa_g3_glpx_off_gl(void) {\n"
        "    if (!__nexa_g3_glpx_on) return;\n"
        "    __nexa_g3_glpx_on = 0;\n"
        "    if (__nexa_g3_gp[5] >= 0) glUniform1f(__nexa_g3_gp[5], 0.0f);\n"
        "    if (__nexa_g3_a_gln >= 0) glDisableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_gln);\n"
        "}\n"
        "\n");
    after("    glUniform1f(__nexa_g3_u_texon, tex ? 1.0f : 0.0f);\n",
          "    __nexa_g3_glpx_use_gl(&m, M, tex && __nexa_g3_texs[(size_t)__nexa_g3_tex_cur].cutout);\n");
    before("    glBindBuffer(NEXA_GL_ARRAY_BUFFER, __nexa_g3_vbo);\n"
           "    glBufferData(NEXA_GL_ARRAY_BUFFER,\n"
           "                 (__nexa_GLsizeiptr)(__nexa_g3_vn * 6 * (int)sizeof(float)),\n",
           "    __nexa_g3_glpx_use_gl(nullptr, nullptr, __nexa_g3_prim);\n");
    put("    glDrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));\n"
        "    if (both) glEnable(NEXA_GL_CULL_FACE);\n    return 1;\n",
        "    glDrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));\n"
        "    if (both) glEnable(NEXA_GL_CULL_FACE);\n"
        "    __nexa_g3_glpx_off_gl();\n    return 1;\n");
    after("    glDrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);\n",
          "    __nexa_g3_glpx_off_gl();\n");
}

inline void gfx3dGlintPerPixel(std::string& s) {
    auto ln = [](const std::string& t) { return "    \"" + t + "\\n\"\n"; };
    const bool lamp = s.find("static int __nexa_g3_lamp_on = 0;") != std::string::npos;
    const bool shadow = s.find("uniform float uShadowOn;") != std::string::npos;
    // [a, e) of a shader's text, by the line that names it.
    auto span = [&](const char* name, size_t& a, size_t& e) -> bool {
        a = s.find(name);
        if (a == std::string::npos) return false;
        e = s.find("\";\n", a);
        return e != std::string::npos;
    };
    // Insert add next to the first at inside that shader (after it, or before).
    auto near = [&](const char* name, const std::string& at, const std::string& add, bool after) -> bool {
        size_t a, e;
        if (!span(name, a, e)) return false;
        const size_t p = s.find(at, a);
        if (p == std::string::npos || p >= e) return false;
        s.insert(after ? p + at.size() : p, add);
        return true;
    };
    const char* vs33 = "static const char* __nexa_g33_vs =\n";
    const char* vsGl = "static const char* __nexa_g3_vs =\n";
    const char* fs33 = "static const char* __nexa_g33_fs =\n";
    const char* fsGl = "static const char* __nexa_g3_fs =\n";
    if (s.find(fs33) == std::string::npos && s.find(fsGl) == std::string::npos) return;

    // The vertex shaders hand on where the corner is and which way it faces.
    const std::string body = ln("  vGlW = (uGlM * vec4(aPos, 1.0)).xyz;") + ln("  vGlN = uGlNM * aGlN;");
    near(vs33, ln("#version 330 core"),
         ln("in vec3 aGlN;") + ln("uniform mat4 uGlM;") + ln("uniform mat3 uGlNM;") +
         ln("out vec3 vGlW;") + ln("out vec3 vGlN;"), true);
    near(vs33, ln("  vCol = aCol;"), body, false);
    {
        size_t a, e;
        if (span(vsGl, a, e)) {
            s.insert(a + std::string(vsGl).size(),
                     ln("attribute vec3 aGlN;") + ln("uniform mat4 uGlM;") + ln("uniform mat3 uGlNM;") +
                     ln("varying vec3 vGlW;") + ln("varying vec3 vGlN;"));
        }
    }
    near(vsGl, ln("  vCol = aCol;"), body, false);

    // The fragment shaders. WebGL 1 needs the derivatives, and the full
    // precision for them where the device has it (as gfx3d.relief asks).
    {
        size_t a, e;
        if (span(fsGl, a, e) && s.find("GL_OES_standard_derivatives", a) >= e) {
            s.insert(a + std::string(fsGl).size(), ln("#extension GL_OES_standard_derivatives : enable"));
        }
        if (span(fsGl, a, e)) {
            const std::string med = ln("precision mediump float;");
            const size_t p = s.find(med, a);
            if (p != std::string::npos && p < e)
                s.replace(p, med.size(), ln("#ifdef GL_FRAGMENT_PRECISION_HIGH") + ln("precision highp float;") +
                                         ln("#else") + med + ln("#endif"));
        }
    }
    std::string uni = ln("uniform float uGlLv;") + ln("uniform vec3 uGlEye;") + ln("uniform vec3 uGlSun;") +
                      ln("uniform vec3 uGlSunCol;") + ln("uniform float uGlSide;") + ln("uniform float uGlMesh;");
    if (lamp) uni += ln("uniform vec3 uGlLamp;") + ln("uniform vec3 uGlLampCol;") + ln("uniform float uGlReach;");
    near(fs33, ln("uniform float uCut;"), ln("in vec3 vGlW;") + ln("in vec3 vGlN;") + uni, true);
    near(fsGl, ln("uniform float uTexOn;"), ln("varying vec3 vGlW;") + ln("varying vec3 vGlN;") + uni, true);
    // The face's own normal, from where its neighbours on screen are. Taken at
    // the top, where every pixel of the face is still running.
    const std::string geo = ln("  vec3 nexaGlG = cross(dFdx(vGlW), dFdy(vGlW));");
    near(fs33, ln("  vec3 c = vCol;"), geo, true);
    near(fsGl, ln("  vec3 c = vCol;"), geo, true);

    // One light's highlight: L the unit direction to it, k its colour times
    // the level and any falloff.
    auto spot = [&](const std::string& p, const std::string& L, const std::string& k) {
        return ln("    vec3 " + p + "n = (uGlMesh > 0.5) ? vGlN : nexaGlG;") +
               ln("    vec3 " + p + "v = uGlEye - vGlW;") +
               ln("    float " + p + "nl = dot(" + p + "n, " + p + "n);") +
               ln("    float " + p + "vl = dot(" + p + "v, " + p + "v);") +
               ln("    if (" + p + "nl > 0.0000001 && " + p + "vl > 0.0000001) {") +
               ln("      " + p + "n = " + p + "n * inversesqrt(" + p + "nl);") +
               ln("      " + p + "v = " + p + "v * inversesqrt(" + p + "vl);") +
               ln("      float " + p + "d = dot(" + p + "n, " + L + ");") +
               ln("      if (uGlSide > 0.5) " + p + "d = abs(" + p + "d);") +
               ln("      else if (" + p + "d < 0.0) " + p + "d = 0.0;") +
               ln("      vec3 " + p + "h = " + L + " + " + p + "v;") +
               ln("      float " + p + "hl = dot(" + p + "h, " + p + "h);") +
               ln("      if (" + p + "d > 0.0 && " + p + "hl > 0.0000001) {") +
               ln("        float " + p + "nh = abs(dot(" + p + "n, " + p + "h * inversesqrt(" + p + "hl)));") +
               ln("        c += " + k + " * (" + p + "d * pow(" + p + "nh, 256.0));") +
               ln("      }") +
               ln("    }");
    };
    gfx3dAfterTexture(s, ln("  if (uGlLv > 0.0) {") + spot("gs", "uGlSun", "uGlSunCol * uGlLv") + ln("  }"));
    if (lamp) {
        // After the shadow's darken (which sits ahead of the fog and the
        // mirror), so the lamp's highlight can sit in the shade. Not in the
        // light's own picture, which is depth and not colour.
        const std::string lampAt =
            ln(std::string("  if (uGlLv > 0.0 && uGlReach > 0.0") + (shadow ? " && uShadowOn > -0.5" : "") + ") {") +
            ln("    vec3 lmp = uGlLamp - vGlW;") +
            ln("    float lmp2 = dot(lmp, lmp);") +
            ln("    if (lmp2 < uGlReach * uGlReach && lmp2 > 0.0000001) {") +
            ln("      float lmpd = sqrt(lmp2);") +
            ln("      float lmpt = 1.0 - lmpd / uGlReach;") +
            ln("      lmp = lmp / lmpd;") +
            spot("gp", "lmp", "uGlLampCol * (uGlLv * lmpt * lmpt)") +
            ln("    }") +
            ln("  }");
        gfx3dEachMainFs(s, [&](size_t a, size_t e) {
            const std::string marks[5] = {
                ln("  if (uFogOn > 0.5 && uShadowOn > -0.5) {"), ln("  if (uFogOn > 0.5) {"),
                "    \"  if (uMirrorOn > 0.5", ln("  fragColor = vec4(c, 1.0);"), ln("  gl_FragColor = vec4(c, 1.0);") };
            size_t best = std::string::npos;
            for (const std::string& m : marks) {
                const size_t p = s.find(m, a);
                if (p != std::string::npos && p < e && p < best) best = p;
            }
            if (best != std::string::npos) s.insert(best, lampAt);
        });
    }

    gfx3dGlintPerPixelRuntime(s, lamp);
}

inline void gfx3dApplyGlint(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };
    auto all = [&](const std::string& from, const std::string& to) {
        size_t at = 0;
        while ((at = s.find(from, at)) != std::string::npos) {
            s.replace(at, from.size(), to);
            at += to.size();
        }
    };

    // 256 keeps the lobe to a few degrees. A flat face has one normal, so
    // only the part of it that aims the bounce at the camera lights up.
    const char* kPow = "256.0";
    const std::string sun =
        std::string("        \"  if (uGlint > 0.0) {\\n\"\n") +
        "        \"    vec3 sgeo = cross(dFdx(vLampPos), dFdy(vLampPos));\\n\"\n"
        "        \"    vec3 sn = (uMesh > 0.5) ? vLampN : sgeo;\\n\"\n"
        "        \"    float snl = dot(sn, sn);\\n\"\n"
        "        \"    if (snl > 0.0000001) {\\n\"\n"
        "        \"      sn = sn * (1.0 / sqrt(snl));\\n\"\n"
        "        \"      vec3 sv = -vLampPos;\\n\"\n"
        "        \"      float svl = dot(sv, sv);\\n\"\n"
        "        \"      vec3 sl = uSun;\\n\"\n"
        "        \"      float sll = dot(sl, sl);\\n\"\n"
        "        \"      if (svl > 0.0000001 && sll > 0.0000001) {\\n\"\n"
        "        \"        sv = sv * (1.0 / sqrt(svl));\\n\"\n"
        "        \"        sl = sl * (1.0 / sqrt(sll));\\n\"\n"
        "        \"        float snd = dot(sn, sl);\\n\"\n"
        "        \"        if (uSide > 0.5) snd = abs(snd);\\n\"\n"
        "        \"        else if (snd < 0.0) snd = 0.0;\\n\"\n"
        "        \"        vec3 shv = sl + sv;\\n\"\n"
        "        \"        float shl = dot(shv, shv);\\n\"\n"
        "        \"        if (snd > 0.0 && shl > 0.0000001) {\\n\"\n"
        "        \"          shv = shv * (1.0 / sqrt(shl));\\n\"\n"
        "        \"          float snh = abs(dot(sn, shv));\\n\"\n"
        "        \"          c += uSunCol * (uGlint * snd * pow(snh, " + kPow + "));\\n\"\n"
        "        \"        }\\n\"\n"
        "        \"      }\\n\"\n"
        "        \"    }\\n\"\n"
        "        \"  }\\n\"\n";
    const std::string guns =
        "        \"uniform float uGlint;\\n\"\n"
        "        \"uniform vec3 uSun;\\n\"\n"
        "        \"uniform vec3 uSunCol;\\n\"\n";

    // The shadow shader has no view-space position until the lamp added one.
    // A glint with a shadow and no lamp has to add it itself, and must not
    // add it a second time when the lamp already did.
    if (s.find("vLampPos") == std::string::npos) {
        all("        \"varying float vFace;\\n\"\n",
            "        \"varying float vFace;\\n\"\n"
            "        \"varying vec3 vLampPos;\\n\"\n"
            "        \"varying vec3 vLampN;\\n\"\n");
        put("        \"  vFace = dot(gl_NormalMatrix * gl_Normal, uToLight);\\n\"\n",
            "        \"  vFace = dot(gl_NormalMatrix * gl_Normal, uToLight);\\n\"\n"
            "        \"  vLampPos = (gl_ModelViewMatrix * gl_Vertex).xyz;\\n\"\n"
            "        \"  vLampN = gl_NormalMatrix * gl_Normal;\\n\"\n");
    }
    if (s.find("uniform float uMesh") != std::string::npos) {
        all("        \"uniform float uMesh;\\n\"\n",
            "        \"uniform float uMesh;\\n\"\n" + guns);
    } else if (s.find("uniform float uLine") != std::string::npos) {
        put("        \"uniform float uLine;\\n\"\n",
            "        \"uniform float uLine;\\n\"\n" + guns +
            "        \"uniform float uSide;\\n\"\n"
            "        \"uniform float uMesh;\\n\"\n");
    }
    // The lamp's own shader. The sun's highlight joins the colour here; there
    // is no shadow multiply in this program, so nothing darkens it.
    put("        \"  vec3 c = vCol;\\n\"\n"
        "        \"  vec3 geo = cross(dFdx(vLampPos), dFdy(vLampPos));\\n\"\n",
        "        \"  vec3 c = vCol;\\n\"\n" + sun +
        "        \"  vec3 geo = cross(dFdx(vLampPos), dFdy(vLampPos));\\n\"\n");
    // The shadow shader. This highlight is in c before the darken, so a
    // shadow takes the sun's glint with it.
    put("        \"  vec3 c = vCol;\\n\"\n"
        "        \"  if (vLight.w > 0.0) {\\n\"\n",
        "        \"  vec3 c = vCol;\\n\"\n" + sun +
        "        \"  if (vLight.w > 0.0) {\\n\"\n");
    // The lamp's highlight, after the shadow darken when that shader is the
    // one drawing. Same reach falloff as the lamp's light.
    all("        \"        c += uLampCol * nd * t * t;\\n\"\n",
        "        \"        c += uLampCol * nd * t * t;\\n\"\n"
        "        \"        if (uGlint > 0.0) {\\n\"\n"
        "        \"          vec3 lv = -vLampPos;\\n\"\n"
        "        \"          float lvl = dot(lv, lv);\\n\"\n"
        "        \"          if (lvl > 0.0000001) {\\n\"\n"
        "        \"            lv = lv * (1.0 / sqrt(lvl));\\n\"\n"
        "        \"            vec3 ld = d / dist;\\n\"\n"
        "        \"            vec3 lh = ld + lv;\\n\"\n"
        "        \"            float lhl = dot(lh, lh);\\n\"\n"
        "        \"            if (lhl > 0.0000001) {\\n\"\n"
        "        \"              lh = lh * (1.0 / sqrt(lhl));\\n\"\n"
        "        \"              float lnh = abs(dot(n, lh));\\n\"\n"
        "        \"              c += uLampCol * (uGlint * nd * pow(lnh, " + std::string(kPow) + ") * t * t);\\n\"\n"
        "        \"            }\\n\"\n"
        "        \"          }\\n\"\n"
        "        \"        }\\n\"\n");

    put("static void __nexa_g3_apply_camera(void) {\n",
        "static int __nexa_g3_glint_on = 0;\n"
        "static int __nexa_g3_glint_lines = 0;\n"
        "static int __nexa_g3_glint_mesh = 1;\n"
        "static int __nexa_g3_glint_side = 0;\n"
        "static int __nexa_g3_glint_bound = 0;\n"
        "static int __nexa_g3_glint_tried = 0;\n"
        "static float __nexa_g3_glint = 0;\n"
        "static unsigned __nexa_g3_glint_prog = 0;\n"
        "static unsigned __nexa_g3_glint_locp = 0;\n"
        "static int __nexa_g3_glint_u[5] = {-1, -1, -1, -1, -1};\n"
        "static std::vector<float> __nexa_g3_glint_col;\n"
        "static void __nexa_g3_glint_pack(float* v, int stride, int col, int n,\n"
        "    const float* pos, const float* nrm, const float* M, int two);\n"
        "static void __nexa_g3_glint_batch(void);\n"
        "static void __nexa_g3_glint_bind(void);\n"
        "static void __nexa_g3_glint_normals(const float* n);\n"
        "static void __nexa_g3_apply_camera(void) {\n");

    put("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n",
        std::string("static int __nexa_gfx3d_vsync_get(void) {\n    return __nexa_g3.vsync;\n}\n") +
        R"NEXA_GLINT(
static void __nexa_g3_glint_add(float* rgb, float nx, float ny, float nz,
                                float lx, float ly, float lz,
                                float vx, float vy, float vz,
                                float cr, float cg, float cb, float fall, int two) {
    float nd = nx * lx + ny * ly + nz * lz;
    if (two) { if (nd < 0.0f) nd = -nd; }
    else if (nd < 0.0f) nd = 0.0f;
    if (!(nd > 0.0f) || !(fall > 0.0f)) return;
    float hx = lx + vx, hy = ly + vy, hz = lz + vz;
    float hl = std::sqrt(hx * hx + hy * hy + hz * hz);
    if (hl < 1e-8f) return;
    hx /= hl; hy /= hl; hz /= hl;
    float nh = nx * hx + ny * hy + nz * hz;
    if (nh < 0.0f) nh = -nh;
    float s = nh;
    s *= s; s *= s; s *= s; s *= s; s *= s; s *= s; s *= s; s *= s;
    float w = __nexa_g3_glint * nd * s * fall;
    rgb[0] += cr * w;
    rgb[1] += cg * w;
    rgb[2] += cb * w;
    if (rgb[0] > 1.0f) rgb[0] = 1.0f;
    if (rgb[1] > 1.0f) rgb[1] = 1.0f;
    if (rgb[2] > 1.0f) rgb[2] = 1.0f;
}

static void __nexa_g3_glint_one(float* rgb, float wx, float wy, float wz,
                                float nx, float ny, float nz, int two) {
    if (!__nexa_g3_glint_on || __nexa_g3_glint <= 0.0f || !rgb) return;
    float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (nlen < 1e-8f) return;
    nx /= nlen; ny /= nlen; nz /= nlen;
    float vx = __nexa_g3.eye[0] - wx, vy = __nexa_g3.eye[1] - wy, vz = __nexa_g3.eye[2] - wz;
    float vl = std::sqrt(vx * vx + vy * vy + vz * vz);
    if (vl < 1e-8f) return;
    vx /= vl; vy /= vl; vz /= vl;
    float lx = __nexa_g3_lx, ly = __nexa_g3_ly, lz = __nexa_g3_lz;
    float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
    if (ll > 1e-8f) { lx /= ll; ly /= ll; lz /= ll; }
    __nexa_g3_glint_add(rgb, nx, ny, nz, lx, ly, lz, vx, vy, vz,
                        __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb, 1.0f, two);
    /*NEXA_GLINT_LAMP*/
}

static void __nexa_g3_glint_world(const float* M, float x, float y, float z,
                                  float nx, float ny, float nz,
                                  float* wx, float* wy, float* wz,
                                  float* ox, float* oy, float* oz) {
    if (!M) {
        *wx = x; *wy = y; *wz = z;
        *ox = nx; *oy = ny; *oz = nz;
        return;
    }
    *wx = M[0] * x + M[4] * y + M[8] * z + M[12];
    *wy = M[1] * x + M[5] * y + M[9] * z + M[13];
    *wz = M[2] * x + M[6] * y + M[10] * z + M[14];
    *ox = M[0] * nx + M[4] * ny + M[8] * nz;
    *oy = M[1] * nx + M[5] * ny + M[9] * nz;
    *oz = M[2] * nx + M[6] * ny + M[10] * nz;
}

static void __nexa_g3_glint_pack_all(float* v, int stride, int col, int n,
                                     const float* pos, const float* nrm, const float* M, int two) {
    if (!__nexa_g3_glint_on || !v || !pos || n <= 0) return;
    for (int i = 0; i < n; i++) {
        float nx = nrm ? nrm[i * 3] : 0.0f;
        float ny = nrm ? nrm[i * 3 + 1] : 1.0f;
        float nz = nrm ? nrm[i * 3 + 2] : 0.0f;
        float wx, wy, wz, ox, oy, oz;
        __nexa_g3_glint_world(M, pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2],
                              nx, ny, nz, &wx, &wy, &wz, &ox, &oy, &oz);
        __nexa_g3_glint_one(v + i * stride + col, wx, wy, wz, ox, oy, oz, two);
    }
}

// A shape wearing a texture is multiplied by its colour, so its highlight is not
// packed into it (it would only tint the texture): __nexa_g3_glint_over adds it on top.
static void __nexa_g3_glint_pack(float* v, int stride, int col, int n,
                                 const float* pos, const float* nrm, const float* M, int two) {
    // OpenGL 3.3 and WebGL add it in the shader, a pixel at a time.
#if defined(NEXA_WASM)
    return;
#else
    if (__nexa_g3.core33) return;
#endif
    if (__nexa_g3_tex_cur) return;
    __nexa_g3_glint_pack_all(v, stride, col, n, pos, nrm, M, two);
}

static void __nexa_g3_glint_batch(void) {
#if defined(NEXA_WASM)
    return;
#else
    if (__nexa_g3.core33) return;
#endif
    if (!__nexa_g3_glint_on || __nexa_g3_glint <= 0.0f || __nexa_g3_prim || __nexa_g3_tex_cur) return;
    for (int i = 0; i + 2 < __nexa_g3_vn; i += 3) {
        float* a = &__nexa_g3_vb[i * 6];
        float* b = &__nexa_g3_vb[(i + 1) * 6];
        float* c = &__nexa_g3_vb[(i + 2) * 6];
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
        float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        __nexa_g3_glint_one(a + 3, a[0], a[1], a[2], nx, ny, nz, __nexa_g3_two_sided);
        __nexa_g3_glint_one(b + 3, b[0], b[1], b[2], nx, ny, nz, __nexa_g3_two_sided);
        __nexa_g3_glint_one(c + 3, c[0], c[1], c[2], nx, ny, nz, __nexa_g3_two_sided);
    }
}

static void __nexa_g3_glint_make(void) {
#if !defined(NEXA_WASM)
    if (__nexa_g3_glint_tried || __nexa_g3.core33 || __nexa_g3.vulkan) return;
    __nexa_g3_glint_tried = 1;
    typedef unsigned int (NEXA_GLAPI *CreateSh)(unsigned int);
    typedef void (NEXA_GLAPI *Source)(unsigned int, int, const char* const*, const int*);
    typedef void (NEXA_GLAPI *Shiv)(unsigned int, unsigned int, int*);
    typedef void (NEXA_GLAPI *Del)(unsigned int);
    typedef unsigned int (NEXA_GLAPI *CreatePr)(void);
    typedef void (NEXA_GLAPI *Att)(unsigned int, unsigned int);
    typedef void (NEXA_GLAPI *One)(unsigned int);
    static CreateSh csh; static Source src; static Shiv siv; static Del del;
    static CreatePr cpr; static Att att; static One comp, link; static Shiv piv;
    static int got = 0;
    if (!got) {
        csh = (CreateSh)__nexa_g3_glproc("glCreateShader");
        src = (Source)__nexa_g3_glproc("glShaderSource");
        comp = (One)__nexa_g3_glproc("glCompileShader");
        siv = (Shiv)__nexa_g3_glproc("glGetShaderiv");
        del = (Del)__nexa_g3_glproc("glDeleteShader");
        cpr = (CreatePr)__nexa_g3_glproc("glCreateProgram");
        att = (Att)__nexa_g3_glproc("glAttachShader");
        link = (One)__nexa_g3_glproc("glLinkProgram");
        piv = (Shiv)__nexa_g3_glproc("glGetProgramiv");
        got = 1;
    }
    if (!csh || !src || !comp || !siv || !cpr || !att || !link || !piv) return;
    const char* vs =
        "#version 120\n"
        "varying vec3 vCol;\n"
        "varying vec3 vLampPos;\n"
        "varying vec3 vLampN;\n"
        "void main() {\n"
        "  gl_Position = ftransform();\n"
        "  vCol = gl_Color.rgb;\n"
        "  vLampPos = (gl_ModelViewMatrix * gl_Vertex).xyz;\n"
        "  vLampN = gl_NormalMatrix * gl_Normal;\n"
        "}\n";
    const char* fs =
        "#version 120\n"
        "uniform float uGlint;\n"
        "uniform vec3 uSun;\n"
        "uniform vec3 uSunCol;\n"
        "uniform float uSide;\n"
        "uniform float uMesh;\n"
        "varying vec3 vCol;\n"
        "varying vec3 vLampPos;\n"
        "varying vec3 vLampN;\n"
        "void main() {\n"
        "  vec3 c = vCol;\n"
        "  if (uGlint > 0.0) {\n"
        "    vec3 sgeo = cross(dFdx(vLampPos), dFdy(vLampPos));\n"
        "    vec3 sn = (uMesh > 0.5) ? vLampN : sgeo;\n"
        "    float snl = dot(sn, sn);\n"
        "    if (snl > 0.0000001) {\n"
        "      sn = sn * (1.0 / sqrt(snl));\n"
        "      vec3 sv = -vLampPos;\n"
        "      float svl = dot(sv, sv);\n"
        "      vec3 sl = uSun;\n"
        "      float sll = dot(sl, sl);\n"
        "      if (svl > 0.0000001 && sll > 0.0000001) {\n"
        "        sv = sv * (1.0 / sqrt(svl));\n"
        "        sl = sl * (1.0 / sqrt(sll));\n"
        "        float snd = dot(sn, sl);\n"
        "        if (uSide > 0.5) snd = abs(snd);\n"
        "        else if (snd < 0.0) snd = 0.0;\n"
        "        vec3 shv = sl + sv;\n"
        "        float shl = dot(shv, shv);\n"
        "        if (snd > 0.0 && shl > 0.0000001) {\n"
        "          shv = shv * (1.0 / sqrt(shl));\n"
        "          float snh = abs(dot(sn, shv));\n"
        "          c += uSunCol * (uGlint * snd * pow(snh, 256.0));\n"
        "        }\n"
        "      }\n"
        "    }\n"
        "  }\n"
        "  gl_FragColor = vec4(c, 1.0);\n"
        "}\n";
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
    __nexa_g3_glint_prog = p;
#else
    (void)0;
#endif
}

static void __nexa_g3_glint_normals(const float* n) {
#if !defined(NEXA_WASM)
    if (__nexa_g3.core33 || __nexa_g3.vulkan || !__nexa_g3_glint_on) return;
    if (!__nexa_gl.EnableClientState || !__nexa_gl.DisableClientState) return;
    if (!n) {
        __nexa_gl.DisableClientState(0x8075u);
        return;
    }
    typedef void (NEXA_GLAPI *NP)(unsigned int, int, const void*);
    static NP np = nullptr;
    static int got = 0;
    if (!got) { np = (NP)__nexa_g3_glproc("glNormalPointer"); got = 1; }
    if (!np) return;
    __nexa_gl.EnableClientState(0x8075u);
    np(0x1406u, 0, n);
#else
    (void)n;
#endif
}

static void __nexa_g3_glint_bind(void) {
#if !defined(NEXA_WASM)
    if (__nexa_g3.core33 || __nexa_g3.vulkan) return;
    __nexa_g3_glint_make();
    typedef void (NEXA_GLAPI *Use)(unsigned int);
    typedef void (NEXA_GLAPI *U1f)(int, float);
    typedef void (NEXA_GLAPI *U3f)(int, float, float, float);
    typedef int (NEXA_GLAPI *Loc)(unsigned int, const char*);
    static Use use = nullptr; static U1f u1f = nullptr; static U3f u3f = nullptr; static Loc loc = nullptr;
    static int got = 0;
    if (!got) {
        use = (Use)__nexa_g3_glproc("glUseProgram");
        u1f = (U1f)__nexa_g3_glproc("glUniform1f");
        u3f = (U3f)__nexa_g3_glproc("glUniform3f");
        loc = (Loc)__nexa_g3_glproc("glGetUniformLocation");
        got = 1;
    }
    if (!use) return;
    int want = __nexa_g3_glint_on && __nexa_g3_glint > 0.0f
               && !__nexa_g3_glint_lines && !__nexa_g3_tex_cur;
    const float* V = __nexa_g3.view;
    float sx = V[0] * __nexa_g3_lx + V[4] * __nexa_g3_ly + V[8] * __nexa_g3_lz;
    float sy = V[1] * __nexa_g3_lx + V[5] * __nexa_g3_ly + V[9] * __nexa_g3_lz;
    float sz = V[2] * __nexa_g3_lx + V[6] * __nexa_g3_ly + V[10] * __nexa_g3_lz;
    unsigned prog = 0;
    int held = 0;
    /*NEXA_GLINT_HOLD*/
    if (!prog && want && __nexa_g3_glint_prog) prog = __nexa_g3_glint_prog;
    if (!prog) {
        if (__nexa_g3_glint_bound) { use(0); __nexa_g3_glint_bound = 0; }
        return;
    }
    if (!held) { use(prog); __nexa_g3_glint_bound = 1; }
    if (loc && __nexa_g3_glint_locp != prog) {
        __nexa_g3_glint_locp = prog;
        __nexa_g3_glint_u[0] = loc(prog, "uGlint");
        __nexa_g3_glint_u[1] = loc(prog, "uSun");
        __nexa_g3_glint_u[2] = loc(prog, "uSunCol");
        __nexa_g3_glint_u[3] = loc(prog, "uSide");
        __nexa_g3_glint_u[4] = loc(prog, "uMesh");
    }
    float g = want ? __nexa_g3_glint : 0.0f;
    if (u1f && __nexa_g3_glint_u[0] >= 0) u1f(__nexa_g3_glint_u[0], g);
    if (u3f && __nexa_g3_glint_u[1] >= 0) u3f(__nexa_g3_glint_u[1], sx, sy, sz);
    if (u3f && __nexa_g3_glint_u[2] >= 0) u3f(__nexa_g3_glint_u[2], __nexa_g3_lr, __nexa_g3_lg, __nexa_g3_lb);
    if (u1f && __nexa_g3_glint_u[3] >= 0) u1f(__nexa_g3_glint_u[3], __nexa_g3_glint_side ? 1.0f : 0.0f);
    if (u1f && __nexa_g3_glint_u[4] >= 0) u1f(__nexa_g3_glint_u[4], __nexa_g3_glint_mesh ? 1.0f : 0.0f);
#else
    (void)0;
#endif
}

static int __nexa_gfx3d_glint_set(int level) {
    if (level < 0) level = 0;
    if (level > 255) level = 255;
    __nexa_g3_glint = (float)level / 255.0f;
    __nexa_g3_glint_on = level > 0 ? 1 : 0;
    return level;
}

static int __nexa_gfx3d_glint(void) {
    __nexa_gfx3d_glint_set(255);
    return 1;
}

// The highlight on a shape wearing a texture. The texture is multiplied by the shape's
// colour, so a highlight packed into that colour would only tint it; instead the shape is
// drawn a second time, untextured, coloured with its highlight alone, and added on top of
// itself (at its own depth, the depth buffer left as it is). The second draw is the
// renderer's own way of drawing a plain shape, so it is shadowed and fogged as one is --
// with the fog colour black, so fog fades the highlight instead of adding fog again --
// and lit by nothing else: the sun's light is in the colour, and the lamp's and the
// highlight's own are turned off for it. A cutout texture (leaves, a fence) is left alone.
static __nexa_G3Mesh::Lit __nexa_g3_glint_ovl;
static int __nexa_g3_glint_inside = 0;
#if defined(NEXA_WASM)
extern "C" {
void glDepthFunc(__nexa_GLenum);
void glDepthMask(unsigned char);
}
#endif

static void __nexa_g3_glint_add(int on) {
#if defined(NEXA_WASM)
    if (on) {
        glEnable(NEXA_GL_BLEND);
        glBlendFunc(1u, 1u);
        glDepthFunc(0x0203u);
        glDepthMask(0);
    } else {
        glDepthMask(1);
        glDepthFunc(0x0201u);
        glDisable(NEXA_GL_BLEND);
    }
#else
#if defined(_WIN32)
    if (__nexa_g3.vulkan) { nexa_vk14::set_add(on); return; }
#endif
    typedef void (NEXA_GLAPI *DF)(unsigned int);
    typedef void (NEXA_GLAPI *DM)(unsigned char);
    static DF df = nullptr;
    static DM dm = nullptr;
    static int got = 0;
    if (!got) {
        df = (DF)__nexa_g3_glproc("glDepthFunc");
        dm = (DM)__nexa_g3_glproc("glDepthMask");
        got = 1;
    }
    if (!__nexa_gl.Enable || !__nexa_gl.Disable || !__nexa_gl.BlendFunc) return;
    if (on) {
        __nexa_gl.Enable(NEXA_GL_BLEND);
        __nexa_gl.BlendFunc(1u, 1u);
        if (df) df(0x0203u);
        if (dm) dm(0);
    } else {
        if (dm) dm(1);
        if (df) df(0x0201u);
        __nexa_gl.Disable(NEXA_GL_BLEND);
    }
#endif
}

static void __nexa_g3_glint_over(__nexa_G3Mesh& m, const float* M) {
#if defined(NEXA_WASM)
    return;
#else
    if (__nexa_g3.core33) return;
#endif
    if (__nexa_g3_glint_inside || !__nexa_g3_glint_on || __nexa_g3_glint <= 0.0f) return;
    const int tex = __nexa_g3_tex_cur;
    const size_t n = m.pos.size() / 3;
    if (tex <= 0 || (size_t)tex >= __nexa_g3_texs.size() || __nexa_g3_texs[(size_t)tex].cutout ||
        n == 0 || m.uv.size() < n * 2) return;
#if !defined(NEXA_WASM)
    if (!__nexa_g3.vulkan && !__nexa_gl.loaded) return;
#endif
    __nexa_G3Mesh::Lit& L = __nexa_g3_glint_ovl;
    L.col.assign(n * 3, 0.0f);
    __nexa_g3_glint_pack_all(L.col.data(), 3, 0, (int)n, m.pos.data(),
                             m.nrm.empty() ? nullptr : m.nrm.data(), M, m.two_sided);
    float most = 0.0f;
    for (float c : L.col) if (c > most) most = c;
    if (most < 1.0f / 512.0f) return;  // no highlight on it from here
    L.gl_stale = 1;
    const float glint = __nexa_g3_glint;
    /*NEXA_GLINT_OV_SAVE*/
    __nexa_g3_glint = 0.0f;
    __nexa_g3_tex_cur = 0;
    __nexa_g3_glint_inside = 1;
    __nexa_g3_glint_add(1);
    __nexa_g3_mesh_submit_raw(m, L, M);
    __nexa_g3_glint_add(0);
    __nexa_g3_glint_inside = 0;
    __nexa_g3_tex_cur = tex;
    __nexa_g3_glint = glint;
    /*NEXA_GLINT_OV_BACK*/
}
)NEXA_GLINT");

    // What the second draw turns off, and puts back: the fog's colour and the lamp,
    // in a program that has them.
    {
        std::string save, back;
        if (s.find("__nexa_g3_fog_r") != std::string::npos) {
            save += "const float fr = __nexa_g3_fog_r, fg = __nexa_g3_fog_g, fb = __nexa_g3_fog_b;\n"
                    "    __nexa_g3_fog_r = __nexa_g3_fog_g = __nexa_g3_fog_b = 0.0f;\n    ";
            back += "__nexa_g3_fog_r = fr; __nexa_g3_fog_g = fg; __nexa_g3_fog_b = fb;\n    ";
        }
        if (s.find("__nexa_g3_lamp_on") != std::string::npos) {
            save += "const int lamp = __nexa_g3_lamp_on;\n    __nexa_g3_lamp_on = 0;\n    ";
            back += "__nexa_g3_lamp_on = lamp;\n    ";
        }
        put("/*NEXA_GLINT_OV_SAVE*/", save);
        put("/*NEXA_GLINT_OV_BACK*/", back);
    }
    // Every shape drawn whole goes through __nexa_g3_mesh_submit: what it drew is
    // followed by its highlight.
    all("static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n",
        "static int __nexa_g3_mesh_submit_raw(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M);\n"
        "static void __nexa_g3_glint_over(__nexa_G3Mesh& m, const float* M);\n"
        "static int __nexa_g3_mesh_submit(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n"
        "    const int ok = __nexa_g3_mesh_submit_raw(m, L, M);\n"
        "    if (ok) __nexa_g3_glint_over(m, M);\n"
        "    return ok;\n"
        "}\n"
        "\n"
        "static int __nexa_g3_mesh_submit_raw(__nexa_G3Mesh& m, __nexa_G3Mesh::Lit& L, const float* M) {\n");

    if (s.find("__nexa_g3_lamp_on") != std::string::npos) {
        const std::string mark = "/*NEXA_GLINT_LAMP*/";
        const size_t at = s.find(mark);
        if (at != std::string::npos) {
            s.replace(at, mark.size(),
                "if (__nexa_g3_lamp_on && __nexa_g3_lamp_reach > 0.0f) {\n"
                "        float dx = __nexa_g3_lamp_x - wx, dy = __nexa_g3_lamp_y - wy, dz = __nexa_g3_lamp_z - wz;\n"
                "        float dist2 = dx * dx + dy * dy + dz * dz;\n"
                "        float reach = __nexa_g3_lamp_reach;\n"
                "        if (dist2 < reach * reach && dist2 > 1e-12f) {\n"
                "            float dist = std::sqrt(dist2);\n"
                "            float t = 1.0f - dist / reach;\n"
                "            dx /= dist; dy /= dist; dz /= dist;\n"
                "            __nexa_g3_glint_add(rgb, nx, ny, nz, dx, dy, dz, vx, vy, vz,\n"
                "                __nexa_g3_lamp_r, __nexa_g3_lamp_g, __nexa_g3_lamp_b, t * t, two);\n"
                "        }\n"
                "    }");
        }
    }
    {
        std::string hold;
        if (s.find("__nexa_g3_shadow_bound") != std::string::npos) {
            hold +=
                "if (__nexa_g3_shadow_bound && __nexa_g3_shadow_on) return;\n"
                "    if (__nexa_g3_shadow_bound && __nexa_g3_shadow_recv) {\n"
                "        prog = __nexa_g3_shadow_recv;\n"
                "        held = 1;\n"
                "    }\n"
                "    ";
        }
        if (s.find("__nexa_g3_lamp_bound") != std::string::npos) {
            hold +=
                "if (!prog && __nexa_g3_lamp_bound && __nexa_g3_lamp_prog) {\n"
                "        prog = __nexa_g3_lamp_prog;\n"
                "        held = 1;\n"
                "    }\n"
                "    ";
        }
        const std::string mark = "/*NEXA_GLINT_HOLD*/";
        const size_t at = s.find(mark);
        if (at != std::string::npos && !hold.empty()) s.replace(at, mark.size(), hold);
    }

    const std::string mesh =
        "    __nexa_g3_glint_lines = 0;\n"
        "    __nexa_g3_glint_mesh = m.nrm.empty() ? 0 : 1;\n"
        "    __nexa_g3_glint_side = m.two_sided;\n"
        "    __nexa_g3_glint_bind();\n";
    const std::string batch =
        "    __nexa_g3_glint_lines = __nexa_g3_prim;\n"
        "    __nexa_g3_glint_mesh = 0;\n"
        "    __nexa_g3_glint_side = __nexa_g3_two_sided;\n"
        "    __nexa_g3_glint_bind();\n";
    if (s.find("__nexa_g3_lamp_bind();") != std::string::npos) {
        all("    __nexa_g3_lamp_bind();\n",
            "    __nexa_g3_lamp_bind();\n"
            "    __nexa_g3_glint_lines = __nexa_g3_lamp_lines;\n"
            "    __nexa_g3_glint_mesh = __nexa_g3_lamp_mesh;\n"
            "    __nexa_g3_glint_side = __nexa_g3_lamp_side;\n"
            "    __nexa_g3_glint_bind();\n");
    } else {
        const std::string meshCore = "    if (__nexa_g3.core33) return __nexa_g3_core_mesh(m, L, M);\n";
        const std::string batchCore = "    if (__nexa_g3.core33) { __nexa_g3_core_batch(); return; }\n";
        const bool sh = s.find("__nexa_g3_shadow_bind();") != std::string::npos;
        const bool fog = s.find("__nexa_g3_fog_bind();") != std::string::npos;
        if (sh) {
            put(meshCore + "    __nexa_g3_shadow_bind();\n",
                meshCore + "    __nexa_g3_shadow_bind();\n" + mesh);
            put(batchCore + "    __nexa_g3_shadow_bind();\n",
                batchCore + "    __nexa_g3_shadow_bind();\n" + batch);
        } else if (fog) {
            put(meshCore + "    __nexa_g3_fog_bind();\n",
                meshCore + "    __nexa_g3_fog_bind();\n" + mesh);
            put(batchCore + "    __nexa_g3_fog_bind();\n",
                batchCore + "    __nexa_g3_fog_bind();\n" + batch);
        } else {
            put(meshCore, meshCore + mesh);
            put(batchCore, batchCore + batch);
        }
    }

    if (s.find("__nexa_g3_lamp_normals(nullptr);") != std::string::npos) {
        put("    __nexa_g3_lamp_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n",
            "    __nexa_g3_lamp_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n"
            "    __nexa_g3_glint_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n");
        put("    __nexa_g3_lamp_normals(nullptr);\n",
            "    __nexa_g3_lamp_normals(nullptr);\n"
            "    __nexa_g3_glint_normals(nullptr);\n");
    } else if (s.find("__nexa_g3_shadow_normals(nullptr);") != std::string::npos) {
        put("    __nexa_g3_shadow_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n",
            "    __nexa_g3_shadow_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n"
            "    __nexa_g3_glint_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n");
        put("    __nexa_g3_shadow_normals(nullptr);\n",
            "    __nexa_g3_shadow_normals(nullptr);\n"
            "    __nexa_g3_glint_normals(nullptr);\n");
    } else {
        put("    __nexa_gl.ColorPointer(3, NEXA_GL_FLOAT, 0, col);\n",
            "    __nexa_gl.ColorPointer(3, NEXA_GL_FLOAT, 0, col);\n"
            "    __nexa_g3_glint_normals(m.nrm.empty() ? nullptr : m.nrm.data());\n");
        put("    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));\n"
            "    if (cut) {\n",
            "    __nexa_gl.DrawArrays(NEXA_GL_TRIANGLES, 0, (__nexa_GLsizei)(m.pos.size() / 3));\n"
            "    __nexa_g3_glint_normals(nullptr);\n"
            "    if (cut) {\n");
    }

    const std::string packMesh =
        "m.pos.data(), m.nrm.empty() ? nullptr : m.nrm.data(), M, m.two_sided);\n";
    if (s.find("__nexa_g3_lamp_pack(") != std::string::npos) {
        all("        __nexa_g3_lamp_pack(__nexa_g3_lamp_col.data(), 3, 0, (int)(m.pos.size() / 3),\n"
            "            " + packMesh,
            "        __nexa_g3_lamp_pack(__nexa_g3_lamp_col.data(), 3, 0, (int)(m.pos.size() / 3),\n"
            "            " + packMesh +
            "        __nexa_g3_glint_pack(__nexa_g3_lamp_col.data(), 3, 0, (int)(m.pos.size() / 3),\n"
            "            " + packMesh);
        all("        __nexa_g3_lamp_pack(tmp.data(), 6, 3, (int)n, " + packMesh,
            "        __nexa_g3_lamp_pack(tmp.data(), 6, 3, (int)n, " + packMesh +
            "        __nexa_g3_glint_pack(tmp.data(), 6, 3, (int)n, " + packMesh);
        all("            __nexa_g3_lamp_pack(tmp.data(), 8, 3, (int)n, " + packMesh,
            "            __nexa_g3_lamp_pack(tmp.data(), 8, 3, (int)n, " + packMesh +
            "            __nexa_g3_glint_pack(tmp.data(), 8, 3, (int)n, " + packMesh);
        put("        __nexa_g3_lamp_batch();\n"
            "        nexa_vk14::draw(__nexa_g3_vb, __nexa_g3_vn, __nexa_g3_prim, __nexa_g3_two_sided, mvp);\n",
            "        __nexa_g3_lamp_batch();\n"
            "        __nexa_g3_glint_batch();\n"
            "        nexa_vk14::draw(__nexa_g3_vb, __nexa_g3_vn, __nexa_g3_prim, __nexa_g3_two_sided, mvp);\n");
        put("static void __nexa_g3_core_batch(void) {\n"
            "    __nexa_g3_lamp_batch();\n",
            "static void __nexa_g3_core_batch(void) {\n"
            "    __nexa_g3_lamp_batch();\n"
            "    __nexa_g3_glint_batch();\n");
        put("    __nexa_g3_lamp_batch();\n"
            "    glDrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);\n",
            "    __nexa_g3_lamp_batch();\n"
            "    __nexa_g3_glint_batch();\n"
            "    glDrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);\n");
    } else {
        // OpenGL 3.3 and WebGL work the highlight out in the shader
        // (gfx3dGlintPerPixel), so their colours go up as they are.
        put("        nexa_vk14::draw(tmp.data(), (int)n, 0, m.two_sided, mvp);\n",
            "        __nexa_g3_glint_pack(tmp.data(), 6, 3, (int)n, " + packMesh +
            "        nexa_vk14::draw(tmp.data(), (int)n, 0, m.two_sided, mvp);\n");
        put("            nexa_vk14::draw_tex(tmp.data(), (int)n, t.px.data(), t.w, t.h, t.cutout, m.two_sided || t.cutout, mvp);\n",
            "            __nexa_g3_glint_pack(tmp.data(), 8, 3, (int)n, " + packMesh +
            "            nexa_vk14::draw_tex(tmp.data(), (int)n, t.px.data(), t.w, t.h, t.cutout, m.two_sided || t.cutout, mvp);\n");
        put("        nexa_vk14::draw(__nexa_g3_vb, __nexa_g3_vn, __nexa_g3_prim, __nexa_g3_two_sided, mvp);\n",
            "        __nexa_g3_glint_batch();\n"
            "        nexa_vk14::draw(__nexa_g3_vb, __nexa_g3_vn, __nexa_g3_prim, __nexa_g3_two_sided, mvp);\n");
        put("static void __nexa_g3_core_batch(void) {\n",
            "static void __nexa_g3_core_batch(void) {\n"
            "    __nexa_g3_glint_batch();\n");
        put("    glDrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);\n",
            "    __nexa_g3_glint_batch();\n"
            "    glDrawArrays(__nexa_g3_prim ? NEXA_GL_LINES : NEXA_GL_TRIANGLES, 0, __nexa_g3_vn);\n");
    }

    gfx3dGlintPerPixel(s);
}
