#include "gfx3d_relief_spv.inc"

// gfx3d.relief on Vulkan: a pipeline of its own beside draw_tex's, drawing a
// textured shape with its height image, the light's depth picture, and the
// relief GLSL the OpenGL renderers use (tools/pack_relief_spv.py compiles it).
// The corners go up in world space -- the CPU already builds them per draw --
// so the camera's and the light's matrices are the same for every shape.
//
// Its textures carry their mip levels, which draw_tex's do not, so stone seen
// at a distance or along a wall does not shimmer. While a gfx3d.shadow is up,
// every textured shape is drawn here (with no relief when it has none), so it
// takes the shadow; and while the light's picture is being taken, a textured
// shape goes into it through the shadow pass's own draw rather than opening
// a colour pass inside it.
inline void gfx3dApplyReliefVk(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };
    if (s.find("inline int shadow_hold_end()") == std::string::npos) return;

    std::string vk = gfx3dReliefSpv() + R"NEXA_RLVK(
struct __nexa_VkRl {
    uint64_t vs = 0, fs = 0, setLay = 0, lay = 0, samp = 0;
    uint64_t pipe[2] = {};
    uint64_t forPass = 0;
    // A set a draw, used again each frame; another pool of 256 when a frame
    // draws more than there are.
    std::vector<uint64_t> sets, pools;
    std::vector<Img> imgs;
    int failed = 0;
};
inline __nexa_VkRl& __nexa_vk_rl() { static __nexa_VkRl r; return r; }

inline void __nexa_vk_rl_down(Dev& d) {
    __nexa_VkRl& r = __nexa_vk_rl();
    for (int i = 0; i < 2; ++i) if (r.pipe[i] && d.DestroyPipeline) d.DestroyPipeline(d.device, r.pipe[i], nullptr);
    if (r.vs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, r.vs, nullptr);
    if (r.fs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, r.fs, nullptr);
    if (r.samp && d.DestroySampler) d.DestroySampler(d.device, r.samp, nullptr);
    for (uint64_t p : r.pools) if (p && d.DestroyDescriptorPool) d.DestroyDescriptorPool(d.device, p, nullptr);
    if (r.setLay && d.DestroyDescriptorSetLayout) d.DestroyDescriptorSetLayout(d.device, r.setLay, nullptr);
    if (r.lay && d.DestroyPipelineLayout) d.DestroyPipelineLayout(d.device, r.lay, nullptr);
    for (Img& im : r.imgs) free_img(d, im);
    r = __nexa_VkRl{};
}

inline int __nexa_vk_rl_more(Dev& d) {
    __nexa_VkRl& r = __nexa_vk_rl();
    return sets_more(d, r.setLay, 256, 3, r.pools, r.sets);
}

inline const Img* __nexa_vk_rl_find(const unsigned char* px, int w, int h) {
    for (const Img& im : __nexa_vk_rl().imgs) if (im.key == px && im.keyW == w && im.keyH == h) return &im;
    return nullptr;
}

inline int __nexa_vk_rl_ensure(Dev& d) {
    __nexa_VkRl& r = __nexa_vk_rl();
    if (r.failed) return 0;
    if (!r.lay) {
        const size_t n = __nexa_rl_spv_all;
        std::vector<unsigned char> planes(n * 4);
        std::vector<uint32_t> w(n);
        if (!__nexa_inflate(__nexa_rl_spvz, sizeof(__nexa_rl_spvz) - 1, planes.data(), n * 4)) { r.failed = 1; return 0; }
        for (size_t i = 0; i < n; ++i)
            w[i] = (uint32_t)planes[i] | ((uint32_t)planes[n + i] << 8) |
                   ((uint32_t)planes[2 * n + i] << 16) | ((uint32_t)planes[3 * n + i] << 24);
        if (!shader_mod(d, w.data(), __nexa_rl_spv_vs, &r.vs) ||
            !shader_mod(d, w.data() + __nexa_rl_spv_vs, n - __nexa_rl_spv_vs, &r.fs)) { __nexa_vk_rl_down(d); r.failed = 1; return 0; }
        uint32_t binds[9] = { 0, 1, 0x10, 1, 1, 0x10, 2, 1, 0x10 };
        if (!layout_of(d, binds, 3, 1 | 0x10, 0, 192, 0, 0, 0, 0, &r.setLay, &r.lay)) { __nexa_vk_rl_down(d); r.failed = 1; return 0; }
        if (!__nexa_vk_rl_more(d)) { __nexa_vk_rl_down(d); r.failed = 1; return 0; }
        // Linear between texels and between mip levels, repeating.
        struct Samp { uint32_t sType; const void* pNext; uint32_t flags; uint32_t mag, minf, mip, u, v, w; float bias; uint32_t anisoEn; float maxAniso; uint32_t cmpEn, cmp; float minLod, maxLod; uint32_t border, unnorm; } sp{};
        sp.sType = 31; sp.mag = 1; sp.minf = 1; sp.mip = 1; sp.maxLod = 16.0f;
        if (__nexa_vk_rl_aniso()) { sp.anisoEn = 1; sp.maxAniso = 8.0f; }
        if (d.CreateSampler(d.device, &sp, nullptr, &r.samp) != 0) { __nexa_vk_rl_down(d); r.failed = 1; return 0; }
    }
    if (d.pass && r.forPass != d.pass) {
        for (int i = 0; i < 2; ++i) if (r.pipe[i] && d.DestroyPipeline) { d.DestroyPipeline(d.device, r.pipe[i], nullptr); r.pipe[i] = 0; }
        At at[4] = { { 0, 0, 106, 0 }, { 1, 0, 106, 12 }, { 2, 0, 103, 24 }, { 3, 0, 106, 32 } };
        if (!pipe_ex(d, r.vs, r.fs, 3, 2, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0xF, 44, at, 4, 1, r.lay, d.pass, &r.pipe[0]) ||
            !pipe_ex(d, r.vs, r.fs, 3, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0xF, 44, at, 4, 1, r.lay, d.pass, &r.pipe[1])) {
            r.pipe[0] = r.pipe[1] = 0;
            return 0;
        }
        r.forPass = d.pass;
    }
    return r.pipe[0] != 0;
}

// An image with every mip level, each the average of the four texels above
// it, kept by the pixels' address as upload_rgba keeps its own.
inline uint64_t __nexa_vk_rl_tex(Dev& d, const unsigned char* px, int w, int h) {
    __nexa_VkRl& r = __nexa_vk_rl();
    Gpu& g = gpu();
    if (!px || w < 1 || h < 1) return g.white.view;
    if (const Img* have = __nexa_vk_rl_find(px, w, h)) return have->view;
    uint32_t levels = 1;
    while ((w >> levels) > 0 || (h >> levels) > 0) levels++;
    struct Info {
        uint32_t sType; const void* pNext; uint32_t flags; uint32_t type; uint32_t format;
        uint32_t ew, eh, ed; uint32_t mips, layers, samples, tiling, usage, sharing, qcount;
        const void* q; uint32_t initial;
    } info{};
    info.sType = 14; info.type = 1; info.format = 37; info.ew = (uint32_t)w; info.eh = (uint32_t)h; info.ed = 1;
    info.mips = levels; info.layers = 1; info.samples = 1; info.usage = 0x2 | 0x4;
    Img im;
    if (d.CreateImage(d.device, &info, nullptr, &im.image) != 0 || !im.image) return g.white.view;
    if (!image_mem(d, im.image, 1u, &im.mem)) { free_img(d, im); return g.white.view; }
    {
        struct Comp { uint32_t r, g, b, a; };
        struct Range { uint32_t aspect, baseMip, levels, baseLayer, layers; };
        struct View { uint32_t sType; const void* pNext; uint32_t flags; uint64_t image; uint32_t type; uint32_t format; Comp c; Range range; } view{};
        view.sType = 15; view.image = im.image; view.type = 1; view.format = 37;
        view.range.aspect = 1; view.range.levels = levels; view.range.layers = 1;
        if (d.CreateImageView(d.device, &view, nullptr, &im.view) != 0) { free_img(d, im); return g.white.view; }
    }
    struct Range { uint32_t aspect, mip, levels, layer, layers; };
    struct Barr {
        uint32_t sType; const void* pNext; uint32_t srcA, dstA, oldL, neu, srcQ, dstQ;
        uint64_t image; Range range;
    } b{};
    b.sType = 45; b.srcA = 0; b.dstA = 0x1000; b.oldL = 0; b.neu = 7; b.srcQ = ~0u; b.dstQ = ~0u;
    b.image = im.image; b.range = { 1, 0, levels, 0, 1 };
    d.CmdPipelineBarrier(d.cmd, 1, 0x1000, 0, 0, nullptr, 0, nullptr, 1, &b);
    // Every level end to end in one block, staged once and copied with one
    // region a level: staging a level at a time took a fresh staging buffer
    // per level once the frame's own was full.
    struct Subr { uint32_t aspect, mip, layer, count; };
    struct Copy { uint64_t off; uint32_t row, height; Subr sub; int32_t x, y, z; uint32_t w, h, dep; };
    std::vector<Copy> copies(levels);
    std::vector<unsigned char> all(px, px + (size_t)w * h * 4);
    int lw = w, lh = h;
    size_t at = 0;
    for (uint32_t lv = 0; lv < levels; ++lv) {
        Copy& c = copies[lv];
        c = Copy{};
        c.off = at; c.sub = { 1, lv, 0, 1 }; c.w = (uint32_t)lw; c.h = (uint32_t)lh; c.dep = 1;
        if (lv + 1 == levels) break;
        const int nw = lw > 1 ? lw / 2 : 1, nh = lh > 1 ? lh / 2 : 1;
        const size_t next = at + (size_t)lw * lh * 4;
        all.resize(next + (size_t)nw * nh * 4);
        const unsigned char* cur = all.data() + at;
        unsigned char* out = all.data() + next;
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                const int x0 = x * 2 < lw ? x * 2 : lw - 1, x1 = x * 2 + 1 < lw ? x * 2 + 1 : lw - 1;
                const int y0 = y * 2 < lh ? y * 2 : lh - 1, y1 = y * 2 + 1 < lh ? y * 2 + 1 : lh - 1;
                for (int k = 0; k < 4; ++k) {
                    const int sum = cur[((size_t)y0 * lw + x0) * 4 + k] + cur[((size_t)y0 * lw + x1) * 4 + k] +
                                    cur[((size_t)y1 * lw + x0) * 4 + k] + cur[((size_t)y1 * lw + x1) * 4 + k];
                    out[((size_t)y * nw + x) * 4 + k] = (unsigned char)((sum + 2) / 4);
                }
            }
        at = next;
        lw = nw; lh = nh;
    }
    uint64_t buf = 0, base = 0;
    if (stage_bytes(d, all.data(), (uint64_t)all.size(), &buf, &base)) {
        for (Copy& c : copies) c.off += base;
        d.CmdCopyBufferToImage(d.cmd, buf, im.image, 7, levels, copies.data());
    }
    b.srcA = 0x1000; b.dstA = 0x20; b.oldL = 7; b.neu = 5;
    d.CmdPipelineBarrier(d.cmd, 0x1000, 0x80, 0, 0, nullptr, 0, nullptr, 1, &b);
    im.key = px; im.keyW = w; im.keyH = h; im.w = w; im.h = h;
    r.imgs.push_back(im);
    return im.view;
}

// v: eleven floats a corner (world position, colour, texture coordinate,
// world normal). pc: the 192-byte block relief.vert and relief.frag read.
inline void __nexa_vk_rl_draw(const float* v, int nvert, const unsigned char* rgba, int w, int h,
                              const unsigned char* hpx, int hw, int hh, int twoSided, const float* pc) {
    Dev& d = dev();
    Gpu& g = gpu();
    __nexa_VkRl& r = __nexa_vk_rl();
    if (!d.framing || !v || nvert <= 0 || !rgba || !pc) return;
    if (!__nexa_vk_rl_ensure(d)) return;
    if (__nexa_vk_rl_count() >= (int)r.sets.size() && !__nexa_vk_rl_more(d)) return;
    // As draw_tex: the open pass is kept unless an image has to go up first.
    if (!g.whiteReady || !__nexa_vk_rl_find(rgba, w, h) || (hpx && !__nexa_vk_rl_find(hpx, hw, hh))) {
        close_pass(d);
        white_fill(d);
    }
    uint64_t tv = __nexa_vk_rl_tex(d, rgba, w, h);
    uint64_t hv = hpx ? __nexa_vk_rl_tex(d, hpx, hw, hh) : g.white.view;
    __nexa_VkSh& sh = __nexa_vk_sh();
    const int shadow = pc[46] > 0.5f && sh.img.view && sh.layout == 5;
    uint64_t set = r.sets[(size_t)__nexa_vk_rl_count()++];
    write_img(d, set, 0, r.samp, tv);
    write_img(d, set, 1, r.samp, hv);
    write_img(d, set, 2, shadow ? sh.samp : g.sampNear, shadow ? sh.img.view : g.white.view);
    if (!g.simpleOpen) {
        if (g.passSwapL && d.imageIndex < g.fbSwapL.size() && g.fbSwapL[d.imageIndex]) {
            begin_pass(d, g.passSwapL, g.fbSwapL[d.imageIndex], (uint32_t)d.swapW, (uint32_t)d.swapH, 2, 0, 0, 0);
            set_viewport(d);
            g.simpleOpen = 1;
        } else return;
    }
    uint64_t off = vert_upload(d, v, (uint64_t)nvert * 44ull);
    if (off == ~0ull) return;
    float block[48];
    std::memcpy(block, pc, sizeof block);
    if (!shadow) block[46] = 0.0f;
    d.CmdBindPipeline(d.cmd, 0, r.pipe[twoSided ? 1 : 0]);
    d.CmdBindDescriptorSets(d.cmd, 0, r.lay, 0, 1, &set, 0, nullptr);
    d.CmdPushConstants(d.cmd, r.lay, 1 | 0x10, 0, 192, block);
    d.CmdBindVertexBuffers(d.cmd, 0, 1, &d.vbuf, &off);
    d.CmdDraw(d.cmd, (uint32_t)nvert, 1, 0, 0);
}
)NEXA_RLVK";
    put("inline void shutdown() {\n    keep_epoch()++;\n",
        vk + "inline void shutdown() {\n    keep_epoch()++;\n");
    put("    if (d.CreateDevice(d.phys, &di, nullptr, &d.device) != 0 || !d.device) { fail(\"CreateDevice\"); shutdown(); return 0; }\n",
        "    uint32_t feats[55] = {};\n"
        "    feats[19] = 1;  // samplerAnisotropy, for gfx3d.relief's stone at a slant\n"
        "    di.features = feats;\n"
        "    __nexa_vk_rl_aniso() = 1;\n"
        "    if (d.CreateDevice(d.phys, &di, nullptr, &d.device) != 0 || !d.device) {\n"
        "        d.device = 0;\n"
        "        di.features = nullptr;\n"
        "        __nexa_vk_rl_aniso() = 0;\n"
        "        if (d.CreateDevice(d.phys, &di, nullptr, &d.device) != 0 || !d.device) { fail(\"CreateDevice\"); shutdown(); return 0; }\n"
        "    }\n");
    put("    __nexa_vk_shadow_down(d);\n",
        "    __nexa_vk_rl_down(d);\n    __nexa_vk_shadow_down(d);\n");
    // Its sets are used again from the first each frame, where the staging
    // buffer is.
    put("inline int make_image(Dev& d, Img& im,",
        "inline int& __nexa_vk_rl_count() { static int n = 0; return n; }\n"
        "inline int& __nexa_vk_rl_aniso() { static int on = 0; return on; }\n\n"
        "inline int make_image(Dev& d, Img& im,");
    {
        const std::string from = "g.stage.used = 0;";
        size_t at = 0;
        while ((at = s.find(from, at)) != std::string::npos) {
            const std::string to = "g.stage.used = 0; __nexa_vk_rl_count() = 0;";
            s.replace(at, from.size(), to);
            at += to.size();
        }
    }
    put("inline int shadow_hold_end() { return detail::__nexa_vk_shadow_hold_end(); }\n",
        "inline int shadow_hold_end() { return detail::__nexa_vk_shadow_hold_end(); }\n"
        "inline void draw_relief(const float* v, int nvert, const unsigned char* rgba, int w, int h,\n"
        "                        const unsigned char* hpx, int hw, int hh, int twoSided, const float* pc) {\n"
        "    detail::__nexa_vk_rl_draw(v, nvert, rgba, w, h, hpx, hw, hh, twoSided, pc);\n"
        "}\n");

    // The gfx3d side: corners to world space, the block, and the call.
    put("// A cached mesh: its own arrays, placed by M on top of the camera. The camera\n",
        R"NEXA_RLVK(#if defined(_WIN32)
// tmp: the eight floats a corner draw_tex would have had (position in the
// shape's space, lit colour, texture coordinate). 1 when it is drawn here.
static int __nexa_g3_relief_vk(const __nexa_G3Mesh& m, const float* tmp, int n, const float* M,
                               const __nexa_G3Tex& t) {
    if (!M || n <= 0) return 0;
    if (__nexa_g3_shadow_on) {
        // Into the light's picture, as an untextured shape goes.
        static std::vector<float> p6;
        p6.resize((size_t)n * 6);
        for (int i = 0; i < n; ++i)
            for (int k = 0; k < 6; ++k) p6[(size_t)i * 6 + k] = tmp[(size_t)i * 8 + k];
        float mvp[16];
        __nexa_g3_core_mvp(M, mvp);
        nexa_vk14::draw(p6.data(), n, 0, m.two_sided || t.cutout, mvp);
        return 1;
    }
    const int relief = __nexa_g3_relief_cur != 0;
    if (!relief && !__nexa_g3_shadow_have) return 0;
    if (m.nrm.size() < (size_t)n * 3) return 0;
    static std::vector<float> v;
    v.resize((size_t)n * 11);
    for (int i = 0; i < n; ++i) {
        const float* a = tmp + (size_t)i * 8;
        const float* q = m.nrm.data() + (size_t)i * 3;
        float* o = v.data() + (size_t)i * 11;
        o[0] = M[0] * a[0] + M[4] * a[1] + M[8] * a[2] + M[12];
        o[1] = M[1] * a[0] + M[5] * a[1] + M[9] * a[2] + M[13];
        o[2] = M[2] * a[0] + M[6] * a[1] + M[10] * a[2] + M[14];
        o[3] = a[3]; o[4] = a[4]; o[5] = a[5]; o[6] = a[6]; o[7] = a[7];
        o[8] = M[0] * q[0] + M[4] * q[1] + M[8] * q[2];
        o[9] = M[1] * q[0] + M[5] * q[1] + M[9] * q[2];
        o[10] = M[2] * q[0] + M[6] * q[1] + M[10] * q[2];
    }
    float pc[48];
    __nexa_g3_core_mvp(nullptr, pc);
    for (int i = 0; i < 16; ++i) pc[16 + i] = __nexa_g3_shadow_vp[i];
    pc[32] = __nexa_g3.eye[0]; pc[33] = __nexa_g3.eye[1]; pc[34] = __nexa_g3.eye[2];
    pc[35] = __nexa_g3_relief_depth;
    pc[36] = __nexa_g3_lx; pc[37] = __nexa_g3_ly; pc[38] = __nexa_g3_lz; pc[39] = __nexa_g3_ambient;
    pc[40] = __nexa_g3_lr; pc[41] = __nexa_g3_lg; pc[42] = __nexa_g3_lb; pc[43] = t.cutout ? 1.0f : 0.0f;
    const __nexa_G3Tex* h = relief ? &__nexa_g3_texs[(size_t)__nexa_g3_relief_cur] : nullptr;
    pc[44] = h ? 1.0f / (float)h->w : 0.0f; pc[45] = h ? 1.0f / (float)h->h : 0.0f;
    pc[46] = __nexa_g3_shadow_have ? 1.0f : 0.0f; pc[47] = relief ? 1.0f : 0.0f;
    nexa_vk14::draw_relief(v.data(), n, t.px.data(), t.w, t.h, h ? h->px.data() : nullptr,
                           h ? h->w : 0, h ? h->h : 0, m.two_sided || t.cutout, pc);
    return 1;
}
#endif

// A cached mesh: its own arrays, placed by M on top of the camera. The camera
)NEXA_RLVK");
    put("            nexa_vk14::draw_tex(tmp.data(), (int)n, t.px.data(), t.w, t.h, t.cutout, m.two_sided || t.cutout, mvp);\n",
        "            if (!__nexa_g3_relief_vk(m, tmp.data(), (int)n, M, t))\n"
        "                nexa_vk14::draw_tex(tmp.data(), (int)n, t.px.data(), t.w, t.h, t.cutout, m.two_sided || t.cutout, mvp);\n");
}
