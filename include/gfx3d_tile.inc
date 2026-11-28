// gfx3d.use(t, size): a texture that repeats every `size` world units instead
// of stretching once across each face. A floor sixteen units wide wearing a
// stone image at size 2 shows eight stones across, as a floor of stones
// does, where gfx3d.use(t) shows one stone sixteen units wide.
//
// The meshes are shared -- one unit box for every box -- so the repeat is
// worked out per draw, from the shape's own size: a box by the two sides of
// each face, a sphere around its middle and pole to pole, a cylinder, cone or
// capsule around and along. A model keeps the coordinates its file gave it.
// gfx3d.use(t) is the old behaviour, and a program that never passes a size
// carries none of this.
inline void gfx3dApplyTile(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    put("static int __nexa_g3_tex_cur = 0;\n",
        R"NEXA_TILE(static int __nexa_g3_tex_cur = 0;
// World units one copy of the image covers; 0 is the image once a face.
static float __nexa_g3_tile = 0.0f;
// The shape being drawn: 1 a box (its three sides), 2 a sphere (its radius),
// 3 a shape along an axis (its radius and length), 0 anything that keeps its
// own coordinates.
static int __nexa_g3_uvmode = 0;
static float __nexa_g3_uvk[3] = {1.0f, 1.0f, 1.0f};
static std::vector<float> __nexa_g3_uvt;

// The coordinates a draw hands the renderer: the mesh's own, or scaled to repeat.
static const float* __nexa_g3_uv_for(const __nexa_G3Mesh& m) {
    if (__nexa_g3_tile <= 0.0f || m.uv.empty() || !__nexa_g3_uvmode) return m.uv.data();
    const size_t n = m.uv.size() / 2;
    __nexa_g3_uvt.resize(n * 2);
    const float k = 1.0f / __nexa_g3_tile;
    const float* d = __nexa_g3_uvk;
    float ku = 1.0f, kv = 1.0f;
    if (__nexa_g3_uvmode == 2) { ku = 6.2831853f * d[0] * k; kv = 3.1415927f * d[1] * k; }
    if (__nexa_g3_uvmode == 3) { ku = 6.2831853f * d[0] * k; kv = d[1] * k; }
    const int box = __nexa_g3_uvmode == 1 && m.nrm.size() >= n * 3;
    for (size_t i = 0; i < n; i++) {
        if (box) {
            // The face's two sides, from the way it faces.
            const float nx = std::fabs(m.nrm[i * 3]), ny = std::fabs(m.nrm[i * 3 + 1]), nz = std::fabs(m.nrm[i * 3 + 2]);
            if (nz >= nx && nz >= ny) { ku = d[0] * k; kv = d[1] * k; }
            else if (nx >= ny) { ku = d[2] * k; kv = d[1] * k; }
            else { ku = d[0] * k; kv = d[2] * k; }
        }
        __nexa_g3_uvt[i * 2] = m.uv[i * 2] * ku;
        __nexa_g3_uvt[i * 2 + 1] = m.uv[i * 2 + 1] * kv;
    }
    return __nexa_g3_uvt.data();
}
)NEXA_TILE");

    put("static void __nexa_gfx3d_use(int id) {\n",
        "static void __nexa_gfx3d_use(int id) {\n"
        "    __nexa_g3_tile = 0.0f;\n");
    put("// The mip levels below a texture:",
        R"NEXA_TILE(static void __nexa_gfx3d_use_tiled(int id, double size) {
    __nexa_gfx3d_use(id);
    __nexa_g3_tile = size > 0.0 ? (float)size : 0.0f;
}

// The mip levels below a texture:)NEXA_TILE");

    // Which shape: the box and the sphere by their mesh, an axis shape by the
    // call that lays it along its axis.
    put("static int __nexa_g3_mesh_draw(__nexa_G3Mesh& m, float r, float g, float b,\n"
        "                               float tx, float ty, float tz, float sx, float sy, float sz) {\n"
        "    if (m.pos.empty()) return 0;\n",
        "static __nexa_G3Mesh& __nexa_g3_box_mesh(void);\n"
        "static __nexa_G3Mesh& __nexa_g3_sphere_mesh(void);\n"
        "static int __nexa_g3_mesh_draw(__nexa_G3Mesh& m, float r, float g, float b,\n"
        "                               float tx, float ty, float tz, float sx, float sy, float sz) {\n"
        "    if (m.pos.empty()) return 0;\n"
        "    __nexa_g3_uvmode = (&m == &__nexa_g3_box_mesh()) ? 1 : (&m == &__nexa_g3_sphere_mesh()) ? 2 : 0;\n"
        "    __nexa_g3_uvk[0] = sx; __nexa_g3_uvk[1] = __nexa_g3_uvmode == 2 ? sx : sy; __nexa_g3_uvk[2] = sz;\n");
    put("    if (m.pos.empty() || sr < 1e-6f || sd < 1e-6f) return 0;\n",
        "    if (m.pos.empty() || sr < 1e-6f || sd < 1e-6f) return 0;\n"
        "    __nexa_g3_uvmode = 3;\n"
        "    __nexa_g3_uvk[0] = sr; __nexa_g3_uvk[1] = sd;\n");

    // Legacy OpenGL takes a pointer; Vulkan copies into its vertices.
    put("        __nexa_gl.TexCoordPointer(2, NEXA_GL_FLOAT, 0, m.uv.data());\n",
        "        __nexa_gl.TexCoordPointer(2, NEXA_GL_FLOAT, 0, __nexa_g3_uv_for(m));\n");
    put("            std::vector<float> tmp(n * 8);\n",
        "            const float* uvp = __nexa_g3_uv_for(m);\n"
        "            std::vector<float> tmp(n * 8);\n");
    put("                tmp[i * 8 + 6] = m.uv[i * 2];\n"
        "                tmp[i * 8 + 7] = m.uv[i * 2 + 1];\n",
        "                tmp[i * 8 + 6] = uvp[i * 2];\n"
        "                tmp[i * 8 + 7] = uvp[i * 2 + 1];\n");
    // OpenGL 3.3 and WebGL keep a mesh's coordinates in a buffer uploaded
    // once. A repeating draw uploads its own into a second buffer instead,
    // so the mesh's stays as it was for the next plain one.
    put("        __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);\n"
        "        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);\n",
        "        if (__nexa_g3_tile > 0.0f) {\n"
        "            static unsigned tb = 0, tgen = 0;\n"
        "            if (!tb || tgen != __nexa_g3.ctx_gen) { __nexa_g33.GenBuffers(1, &tb); tgen = __nexa_g3.ctx_gen; }\n"
        "            __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, tb);\n"
        "            __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.uv.size() * sizeof(float)),\n"
        "                                  __nexa_g3_uv_for(m), NEXA_GL_DYNAMIC_DRAW);\n"
        "        } else {\n"
        "            __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);\n"
        "        }\n"
        "        __nexa_g33.EnableVertexAttribArray((__nexa_GLuint)__nexa_g33_a_uv);\n");
    put("        glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);\n"
        "        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);\n",
        "        if (__nexa_g3_tile > 0.0f) {\n"
        "            static unsigned tb = 0;\n"
        "            if (!tb) glGenBuffers(1, &tb);\n"
        "            glBindBuffer(NEXA_GL_ARRAY_BUFFER, tb);\n"
        "            glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.uv.size() * sizeof(float)),\n"
        "                         __nexa_g3_uv_for(m), NEXA_GL_DYNAMIC_DRAW);\n"
        "        } else {\n"
        "            glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_uv);\n"
        "        }\n"
        "        glEnableVertexAttribArray((__nexa_GLuint)__nexa_g3_a_uv);\n");

    // A repeated texture covers floors and walls seen at a slant, where a
    // mip level chosen for the steep direction blurs the other one away.
    // Anisotropic filtering samples along the slant instead: up to 8 taps,
    // or what the driver allows. A driver without it ignores the call.
    put("        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, (__nexa_GLint)NEXA_GL_REPEAT);\n",
        "        __nexa_gl.TexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, (__nexa_GLint)NEXA_GL_REPEAT);\n"
        "        {\n"
        "            typedef void (NEXA_GLAPI *Tpf)(unsigned int, unsigned int, float);\n"
        "            typedef void (NEXA_GLAPI *Gfv)(unsigned int, float*);\n"
        "            static Tpf tpf = nullptr;\n"
        "            static float most = -1.0f;\n"
        "            if (most < 0.0f) {\n"
        "                tpf = (Tpf)__nexa_g3_glproc(\"glTexParameterf\");\n"
        "                Gfv gfv = (Gfv)__nexa_g3_glproc(\"glGetFloatv\");\n"
        "                most = 0.0f;\n"
        "                if (gfv) gfv(0x84FFu, &most);\n"
        "                if (most > 8.0f) most = 8.0f;\n"
        "            }\n"
        "            if (tpf && most > 1.0f) tpf(NEXA_GL_TEXTURE_2D, 0x84FEu, most);\n"
        "        }\n");
    put("        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, (__nexa_GLint)NEXA_GL_REPEAT);\n",
        "        glTexParameteri(NEXA_GL_TEXTURE_2D, NEXA_GL_TEXTURE_WRAP_T, (__nexa_GLint)NEXA_GL_REPEAT);\n"
        "        glTexParameterf(NEXA_GL_TEXTURE_2D, 0x84FEu, 8.0f);\n");
    put("void glTexParameteri(__nexa_GLenum, __nexa_GLenum, __nexa_GLint);\n",
        "void glTexParameteri(__nexa_GLenum, __nexa_GLenum, __nexa_GLint);\n"
        "void glTexParameterf(__nexa_GLenum, __nexa_GLenum, __nexa_GLfloat);\n");
}
