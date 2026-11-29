// gfx3d.merge() / gfx3d.merged(): shapes drawn between the two are kept as
// one mesh instead of drawn, and merged() answers a model handle for it.
// gfx3d.draw(m, 0, 0, 0, 1.0, r, g, b) then puts it exactly where it was
// built (it is a model whose origin is the world's and whose scale is 1).
//
// What it is for is texture. Each shape lays a texture across its own faces
// from its own corner, so a wall built of ten boxes shows ten patterns that
// do not meet. A merged mesh's coordinates are the world's instead, projected
// along whichever axis each face looks down, so courses of stone run on from
// one box into the next; with gfx3d.use(t, size) the image repeats every size
// units, as on any shape. It is also one draw where there were many.
//
// The shapes' own colours are not kept: the mesh takes gfx3d.draw's. Shapes
// built from cached meshes are collected -- boxes, cubes, spheres, cylinders,
// cones, capsules, models; gfx3d.tri, line3 and grid still draw at once.
inline void gfx3dApplyMerge(std::string& s, bool tile) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    put("    unsigned gl_uv = 0;",
        "    int world = 0;           // gfx3d.merged: uv in world units\n"
        "    unsigned gl_uv = 0;");

    // The collector, ahead of the two draws that feed it.
    put("// Draws m scaled by (sx, sy, sz) and moved to (tx, ty, tz), inside whatever\n",
        R"NEXA_MG(static int __nexa_g3_merging = 0;
static std::vector<float> __nexa_g3_mg_p, __nexa_g3_mg_n, __nexa_g3_mg_t;

// m's corners taken to the world by M, their normals by M's cofactors (the
// inverse transpose, up to a scale the normalise removes), and a texture
// coordinate from each triangle's world position along its main axis.
static int __nexa_g3_merge_add(const __nexa_G3Mesh& m, const float* M) {
    const size_t n = m.pos.size() / 3;
    if (n < 3) return 1;
    const float a[3] = { M[0], M[1], M[2] }, b[3] = { M[4], M[5], M[6] }, c[3] = { M[8], M[9], M[10] };
    float C[9] = {
        b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0],
        c[1] * a[2] - c[2] * a[1], c[2] * a[0] - c[0] * a[2], c[0] * a[1] - c[1] * a[0],
        a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    const float det = a[0] * C[0] + a[1] * C[1] + a[2] * C[2];
    if (det < 0.0f) for (int i = 0; i < 9; i++) C[i] = -C[i];
    for (size_t t = 0; t + 2 < n; t += 3) {
        float w[9];
        for (int k = 0; k < 3; k++) {
            const float* p = m.pos.data() + (t + k) * 3;
            w[k * 3]     = M[0] * p[0] + M[4] * p[1] + M[8] * p[2] + M[12];
            w[k * 3 + 1] = M[1] * p[0] + M[5] * p[1] + M[9] * p[2] + M[13];
            w[k * 3 + 2] = M[2] * p[0] + M[6] * p[1] + M[10] * p[2] + M[14];
        }
        const float ux = w[3] - w[0], uy = w[4] - w[1], uz = w[5] - w[2];
        const float vx = w[6] - w[0], vy = w[7] - w[1], vz = w[8] - w[2];
        const float fx = uy * vz - uz * vy, fy = uz * vx - ux * vz, fz = ux * vy - uy * vx;
        const float ax = std::fabs(fx), ay = std::fabs(fy), az = std::fabs(fz);
        for (int k = 0; k < 3; k++) {
            const float* q = w + k * 3;
            __nexa_g3_mg_p.push_back(q[0]); __nexa_g3_mg_p.push_back(q[1]); __nexa_g3_mg_p.push_back(q[2]);
            float nx = 0.0f, ny = 0.0f, nz = 0.0f;
            if (m.nrm.size() >= n * 3) {
                const float* o = m.nrm.data() + (t + k) * 3;
                nx = C[0] * o[0] + C[3] * o[1] + C[6] * o[2];
                ny = C[1] * o[0] + C[4] * o[1] + C[7] * o[2];
                nz = C[2] * o[0] + C[5] * o[1] + C[8] * o[2];
            }
            float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            len = len < 1e-12f ? 0.0f : 1.0f / len;
            __nexa_g3_mg_n.push_back(nx * len); __nexa_g3_mg_n.push_back(ny * len); __nexa_g3_mg_n.push_back(nz * len);
            float s, tt;
            if (ax >= ay && ax >= az) { s = fx > 0.0f ? -q[2] : q[2]; tt = -q[1]; }
            else if (az >= ay)        { s = fz > 0.0f ? q[0] : -q[0]; tt = -q[1]; }
            else                      { s = q[0]; tt = fy > 0.0f ? q[2] : -q[2]; }
            __nexa_g3_mg_t.push_back(s); __nexa_g3_mg_t.push_back(tt);
        }
    }
    return 1;
}

// Draws m scaled by (sx, sy, sz) and moved to (tx, ty, tz), inside whatever
)NEXA_MG");
    // Both draws end by handing their matrix on; while merging it goes to
    // the collector instead.
    put("    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nullptr), M);\n",
        "    if (__nexa_g3_merging) return __nexa_g3_merge_add(m, M);\n"
        "    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nullptr), M);\n");
    put("    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nm), M);\n",
        "    if (__nexa_g3_merging) return __nexa_g3_merge_add(m, M);\n"
        "    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nm), M);\n");

    // A world-unit mesh repeats by world size under gfx3d.use(t, size).
    if (tile) {
        put("    if (__nexa_g3_tile <= 0.0f || m.uv.empty() || !__nexa_g3_uvmode) return m.uv.data();\n",
            "    if (__nexa_g3_tile <= 0.0f || m.uv.empty() || (!__nexa_g3_uvmode && !m.world)) return m.uv.data();\n");
        put("    const int box = __nexa_g3_uvmode == 1 && m.nrm.size() >= n * 3;\n",
            "    const int box = __nexa_g3_uvmode == 1 && m.nrm.size() >= n * 3;\n"
            "    if (!__nexa_g3_uvmode) { ku = k; kv = k; }\n");
    }
}

// After the model block: the two calls, and the model a merge becomes.
inline std::string gfx3dMergeCpp() {
    return R"NEXA_MG(
static void __nexa_gfx3d_merge(void) {
    __nexa_g3_merging = 1;
    __nexa_g3_mg_p.clear(); __nexa_g3_mg_n.clear(); __nexa_g3_mg_t.clear();
}

static int __nexa_gfx3d_merged(void) {
    if (!__nexa_g3_merging) return 0;
    __nexa_g3_merging = 0;
    if (__nexa_g3_mg_p.empty()) return 0;
    if (__nexa_g3_models.empty()) {
        __nexa_G3Model zero;
        zero.cx = 0.0f; zero.cy = 0.0f; zero.cz = 0.0f; zero.inv = 1.0f;
        __nexa_g3_models.push_back(zero);
        __nexa_g3_model_paths.push_back(std::string());
    }
    __nexa_G3Model m;
    m.cx = 0.0f; m.cy = 0.0f; m.cz = 0.0f; m.inv = 1.0f;
    m.world = 1;
    m.p.swap(__nexa_g3_mg_p);
    m.n.swap(__nexa_g3_mg_n);
    m.t.swap(__nexa_g3_mg_t);
    __nexa_g3_models.push_back(m);
    // Never a path: a merge is not looked up again by name.
    __nexa_g3_model_paths.push_back(std::string("\x01merged"));
    return (int)__nexa_g3_models.size() - 1;
}
)NEXA_MG";
}

// The model block, for a program that merges: a model may say its coordinates
// are the world's, and is then drawn one-sided like the shapes it came from.
inline void gfx3dApplyMergeModel(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };
    put("    __nexa_G3Mesh mesh;\n};\n",
        "    __nexa_G3Mesh mesh;\n    int world = 0;\n};\n");
    put("        mm.mesh.two_sided = 1;\n",
        "        mm.mesh.two_sided = mm.world ? 0 : 1;\n"
        "        mm.mesh.world = mm.world;\n");
}
