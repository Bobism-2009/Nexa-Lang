#include "nexa_vk14_spv.inc"

// What gfx3d draws besides plain coloured shapes: textured shapes on the
// swapchain (draw_tex), and the helpers the shadow, relief, fog and post
// passes build their own pipelines with. A program that loads no texture
// keeps only the helpers (NexaC strips the vktex brackets).

struct Img {
    uint64_t image = 0, mem = 0, view = 0;
    int w = 0, h = 0;
    const void* key = nullptr;
    int keyW = 0, keyH = 0;
};

// [nexa:vktex-begin]
struct Stage {
    uint64_t buf = 0, mem = 0;
    void* map = nullptr;
    uint64_t cap = 0, used = 0;
};
// [nexa:vktex-end]

struct Gpu {
    int booted = 0, simpleOpen = 0;
// [nexa:vktex-begin]
    int whiteReady = 0;
    uint64_t sh[2] = {};
    uint64_t layoutTex = 0, slTex = 0, whiteSet = 0;
    uint64_t sampNear = 0, sampRep = 0;
    uint64_t pipeTex[2] = {};
// [nexa:vkshader-begin]
    // gfx3d.shader on the textured path. Textured geometry is drawn by
    // draw_tex, which is a pipeline of its own -- so without these a custom
    // shader would be skipped for anything carrying a texture while shading
    // everything else, which is not a rule anybody could guess.
    uint64_t pipeCustomTex[2] = {};
// [nexa:vkshader-end]
    uint64_t passSwapL = 0;
    // texSets[i] is textures[i]'s set, written once; pools of 64 are added as
    // textures come.
    std::vector<uint64_t> fbSwapL, texSets, pools, spare;
    Img white;
    Stage stage;
    std::vector<Stage> extra;
    std::vector<Img> textures;
// [nexa:vktex-end]
};

inline Gpu& gpu() {
    static Gpu g;
    return g;
}

inline void free_img(Dev& d, Img& im) {
    if (im.view && d.DestroyImageView) d.DestroyImageView(d.device, im.view, nullptr);
    if (im.image && d.DestroyImage) d.DestroyImage(d.device, im.image, nullptr);
    if (im.mem && d.FreeMemory) d.FreeMemory(d.device, im.mem, nullptr);
    im = Img{};
}

// [nexa:vktex-begin]
inline void free_stage(Dev& d, Stage& s) {
    if (s.map && d.UnmapMemory) d.UnmapMemory(d.device, s.mem);
    if (s.buf && d.DestroyBuffer) d.DestroyBuffer(d.device, s.buf, nullptr);
    if (s.mem && d.FreeMemory) d.FreeMemory(d.device, s.mem, nullptr);
    s = Stage{};
}
// [nexa:vktex-end]

inline int make_image(Dev& d, Img& im, uint32_t fmt, uint32_t w, uint32_t h, uint32_t samples, uint32_t usage, uint32_t aspect, uint32_t mips = 1) {
    struct Info {
        uint32_t sType; const void* pNext; uint32_t flags; uint32_t type; uint32_t format;
        uint32_t ew, eh, ed; uint32_t mips, layers, samples, tiling, usage, sharing, qcount;
        const void* q; uint32_t initial;
    } img{};
    img.sType = 14; img.type = 1; img.format = fmt; img.ew = w; img.eh = h; img.ed = 1;
    img.mips = mips; img.layers = 1; img.samples = samples; img.tiling = 0; img.usage = usage;
    if (d.CreateImage(d.device, &img, nullptr, &im.image) != 0 || !im.image) return 0;
    if (!image_mem(d, im.image, 1u, &im.mem)) { free_img(d, im); return 0; }
    if (!make_view(d, im.image, fmt, aspect, &im.view, mips)) { free_img(d, im); return 0; }
    im.w = (int)w; im.h = (int)h;
    return 1;
}

inline void barrier(Dev& d, uint64_t image, uint32_t aspect, uint32_t srcS, uint32_t dstS,
                    uint32_t srcA, uint32_t dstA, uint32_t oldL, uint32_t neu, uint32_t mip = 0, uint32_t levels = 1) {
    struct Range { uint32_t aspect, mip, levels, layer, layers; };
    struct Barr {
        uint32_t sType; const void* pNext; uint32_t srcA, dstA, oldL, neu, srcQ, dstQ;
        uint64_t image; Range range;
    } b{};
    b.sType = 45; b.srcA = srcA; b.dstA = dstA; b.oldL = oldL; b.neu = neu; b.srcQ = ~0u; b.dstQ = ~0u;
    b.image = image; b.range = { aspect, mip, levels, 0, 1 };
    d.CmdPipelineBarrier(d.cmd, srcS, dstS, 0, 0, nullptr, 0, nullptr, 1, &b);
}

struct At { uint32_t loc, bind, fmt, off; };

inline int pipe_ex(Dev& d, uint64_t vs, uint64_t fs, uint32_t topo, uint32_t cull, uint32_t front,
                   int depthTest, int depthWrite, int blend, uint32_t samples, int bias,
                   float bconst, float bslope, int stencil, uint32_t colorMask, uint32_t stride,
                   const At* attrs, int nattr, int colorCount, uint64_t layout, uint64_t pass, uint64_t* out) {
    struct Stage { uint32_t sType; const void* pNext; uint32_t flags; uint32_t stage; uint64_t module; const char* name; const void* spec; };
    Stage stages[2] = {};
    stages[0].sType = 18; stages[0].stage = 1; stages[0].module = vs; stages[0].name = "main";
    int nstage = 1;
    if (fs) {
        stages[1].sType = 18; stages[1].stage = 0x10; stages[1].module = fs; stages[1].name = "main";
        nstage = 2;
    }
    struct Bind { uint32_t binding, stride, rate; };
    struct Attr { uint32_t location, binding, format, offset; };
    Bind bind{ 0, stride, 0 };
    Attr attr[4] = {};
    if (nattr > 4) nattr = 4;
    for (int i = 0; i < nattr; ++i) attr[i] = { attrs[i].loc, attrs[i].bind, attrs[i].fmt, attrs[i].off };
    struct VI { uint32_t sType; const void* pNext; uint32_t flags; uint32_t bc; const Bind* b; uint32_t ac; const Attr* a; } vi{};
    vi.sType = 19; vi.bc = 1; vi.b = &bind; vi.ac = (uint32_t)nattr; vi.a = attr;
    struct IA { uint32_t sType; const void* pNext; uint32_t flags; uint32_t topo; uint32_t restart; } ia{};
    ia.sType = 20; ia.topo = topo;
    struct VP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t vc; const void* v; uint32_t sc; const void* s; } vp{};
    vp.sType = 22; vp.vc = 1; vp.sc = 1;
    struct RS { uint32_t sType; const void* pNext; uint32_t flags; uint32_t depthClamp; uint32_t discard; uint32_t poly; uint32_t cull; uint32_t front; uint32_t biasEn; float bconst, bclamp, bslope, lineWidth; } rs{};
    rs.sType = 23; rs.cull = cull; rs.front = front; rs.biasEn = bias ? 1u : 0u; rs.bconst = bconst; rs.bslope = bslope; rs.lineWidth = 1.0f;
    struct MS { uint32_t sType; const void* pNext; uint32_t flags; uint32_t samples; uint32_t sampleShading; float minSample; const void* mask; uint32_t a2c; uint32_t a2o; } ms{};
    ms.sType = 24; ms.samples = samples ? samples : 1u;
    struct St { uint32_t failOp, passOp, depthFailOp, compareOp, compareMask, writeMask, reference; };
    struct DS { uint32_t sType; const void* pNext; uint32_t flags; uint32_t test; uint32_t write; uint32_t cmp; uint32_t bounds; uint32_t stencil; St front; St back; float minB, maxB; } ds{};
    ds.sType = 25; ds.test = depthTest ? 1u : 0u; ds.write = depthWrite ? 1u : 0u; ds.cmp = 3; ds.maxB = 1.0f;
    if (stencil) {
        ds.stencil = 1;
        ds.front.compareOp = stencil == 2 ? 5u : 7u;
        ds.front.passOp = stencil == 1 ? 2u : 0u;
        ds.front.compareMask = 0xFFu;
        ds.front.writeMask = stencil == 1 ? 0xFFu : 0u;
        ds.front.reference = 1;
        ds.back = ds.front;
    }
    struct BA { uint32_t en, srcC, dstC, opC, srcA, dstA, opA, mask; } ba{};
    ba.en = blend ? 1u : 0u; ba.srcC = 6; ba.dstC = 7; ba.srcA = 6; ba.dstA = 7; ba.mask = colorMask;
    struct CB { uint32_t sType; const void* pNext; uint32_t flags; uint32_t logicEn; uint32_t logicOp; uint32_t ac; const BA* a; float c[4]; } cb{};
    cb.sType = 26; cb.ac = colorCount > 0 ? 1u : 0u; cb.a = colorCount > 0 ? &ba : nullptr;
    uint32_t dyns[2] = { 0, 1 };
    struct DY { uint32_t sType; const void* pNext; uint32_t flags; uint32_t n; const uint32_t* p; } dy{};
    dy.sType = 27; dy.n = 2; dy.p = dyns;
    struct GP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t stageCount; const Stage* stages; const VI* vi; const IA* ia; const void* tess; const VP* vp; const RS* rs; const MS* ms; const DS* ds; const CB* cb; const DY* dy; uint64_t layout; uint64_t pass; uint32_t subpass; uint64_t base; int32_t baseIndex; } gp{};
    gp.sType = 28; gp.stageCount = (uint32_t)nstage; gp.stages = stages; gp.vi = &vi; gp.ia = &ia; gp.vp = &vp; gp.rs = &rs; gp.ms = &ms; gp.ds = &ds; gp.cb = &cb; gp.dy = &dy; gp.layout = layout; gp.pass = pass;
    return d.CreateGraphicsPipelines(d.device, 0, 1, &gp, nullptr, out) == 0 && *out;
}

inline int make_fb(Dev& d, uint64_t pass, uint64_t color, uint64_t depth, uint32_t w, uint32_t h, uint64_t* fb) {
    uint64_t att[2] = { color, depth };
    struct FB { uint32_t sType; const void* pNext; uint32_t flags; uint64_t pass; uint32_t n; const uint64_t* a; uint32_t w, h, layers; } info{};
    info.sType = 37; info.pass = pass; info.n = depth ? 2u : 1u; info.a = att; info.w = w; info.h = h; info.layers = 1;
    return d.CreateFramebuffer(d.device, &info, nullptr, fb) == 0 && *fb;
}

inline void begin_pass(Dev& d, uint64_t pass, uint64_t fb, uint32_t w, uint32_t h, int clears, float r, float g, float b) {
    struct Clear { float c[4]; } cv[2] = {};
    cv[0].c[0] = r; cv[0].c[1] = g; cv[0].c[2] = b; cv[0].c[3] = 1;
    cv[1].c[0] = 1;
    struct Off { int32_t x, y; };
    struct Ext { uint32_t w, h; };
    struct Area { Off o; Ext e; };
    struct Begin { uint32_t sType; const void* pNext; uint64_t pass, fb; Area area; uint32_t cc; const Clear* c; } bp{};
    bp.sType = 43; bp.pass = pass; bp.fb = fb; bp.area.e = { w, h }; bp.cc = (uint32_t)clears; bp.c = cv;
    d.CmdBeginRenderPass(d.cmd, &bp, 0);
}

inline int layout_of(Dev& d, const uint32_t* binds, int nbinds, uint32_t pcStage, uint32_t pcOff, uint32_t pcSize, int pc2, uint32_t pc2Stage, uint32_t pc2Off, uint32_t pc2Size, uint64_t* set, uint64_t* lay) {
    struct Bind { uint32_t binding, type, count, stages; const void* samplers; };
    Bind b[8] = {};
    for (int i = 0; i < nbinds && i < 8; ++i) {
        b[i].binding = binds[i * 3]; b[i].type = binds[i * 3 + 1]; b[i].count = 1; b[i].stages = binds[i * 3 + 2];
    }
    struct SL { uint32_t sType; const void* pNext; uint32_t flags; uint32_t n; const Bind* b; } sl{};
    sl.sType = 32; sl.n = (uint32_t)nbinds; sl.b = b;
    if (d.CreateDescriptorSetLayout(d.device, &sl, nullptr, set) != 0) return 0;
    struct Range { uint32_t stage, offset, size; } pc[2] = {};
    int npc = 0;
    if (pcSize) { pc[npc++] = { pcStage, pcOff, pcSize }; }
    if (pc2 && pc2Size) { pc[npc++] = { pc2Stage, pc2Off, pc2Size }; }
    struct PL { uint32_t sType; const void* pNext; uint32_t flags; uint32_t setCount; const uint64_t* sets; uint32_t pcCount; const Range* pc; } pl{};
    pl.sType = 30; pl.setCount = 1; pl.sets = set; pl.pcCount = (uint32_t)npc; pl.pc = npc ? pc : nullptr;
    return d.CreatePipelineLayout(d.device, &pl, nullptr, lay) == 0;
}

struct II { uint64_t sampler; uint64_t view; uint32_t layout; };
struct Wr { uint32_t sType; const void* pNext; uint64_t set; uint32_t binding, element, count, type; const II* image; const void* buf; const void* texel; };

inline void write_img(Dev& d, uint64_t set, uint32_t binding, uint64_t samp, uint64_t view) {
    II ii{ samp, view, 5 };
    Wr wr{};
    wr.sType = 35; wr.set = set; wr.binding = binding; wr.count = 1; wr.type = 1; wr.image = &ii;
    d.UpdateDescriptorSets(d.device, 1, &wr, 0, nullptr);
}

// [nexa:vktex-begin]
// The staging buffer is made on the first upload, 8MB or the upload's size.
inline int grow_stage(Dev& d, Stage& s, uint64_t need) {
    if (s.cap >= need && s.buf) return 1;
    free_stage(d, s);
    uint64_t cap = need < (8ull << 20) ? (8ull << 20) : need;
    if (!buffer_alloc(d, cap, 0x1, &s.buf, &s.mem, &s.map)) return 0;
    s.cap = cap; s.used = 0;
    return 1;
}

inline int stage_bytes(Dev& d, const void* src, uint64_t n, uint64_t* buf, uint64_t* off) {
    Gpu& g = gpu();
    uint64_t aligned = (n + 15ull) & ~15ull;
    if (g.stage.used + aligned <= g.stage.cap && g.stage.map) {
        std::memcpy((char*)g.stage.map + g.stage.used, src, (size_t)n);
        *buf = g.stage.buf; *off = g.stage.used; g.stage.used += aligned; return 1;
    }
    if (g.stage.used == 0 && grow_stage(d, g.stage, aligned)) {
        std::memcpy(g.stage.map, src, (size_t)n);
        *buf = g.stage.buf; *off = 0; g.stage.used = aligned; return 1;
    }
    Stage extra;
    if (!grow_stage(d, extra, aligned)) return 0;
    std::memcpy(extra.map, src, (size_t)n);
    *buf = extra.buf; *off = 0;
    g.extra.push_back(extra);
    return 1;
}

// n more sets of layout lay, each of per images, from a pool of their own:
// a set is never lost for want of room, only made later.
inline int sets_more(Dev& d, uint64_t lay, uint32_t n, uint32_t per, std::vector<uint64_t>& pools, std::vector<uint64_t>& out) {
    struct PS { uint32_t type, count; } ps{ 1, n * per };
    struct DP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t maxSets; uint32_t n; const PS* p; } dp{};
    dp.sType = 33; dp.maxSets = n; dp.n = 1; dp.p = &ps;
    uint64_t pool = 0;
    if (d.CreateDescriptorPool(d.device, &dp, nullptr, &pool) != 0 || !pool) return 0;
    pools.resize(pools.size() + 1);
    pools.back() = pool;
    std::vector<uint64_t> lays(n, lay);
    const size_t at = out.size();
    out.resize(at + n);
    struct DA { uint32_t sType; const void* pNext; uint64_t pool; uint32_t count; const uint64_t* layouts; } da{};
    da.sType = 34; da.pool = pool; da.count = n; da.layouts = lays.data();
    if (d.AllocateDescriptorSets(d.device, &da, out.data() + at) != 0) { out.resize(at); return 0; }
    return 1;
}

// A set naming one image and the repeating sampler. It never changes, so a
// texture has one for good and a draw only binds it.
inline uint64_t tex_set(Dev& d, uint64_t view) {
    Gpu& g = gpu();
    if (g.spare.empty() && !sets_more(d, g.slTex, 64, 1, g.pools, g.spare)) return 0;
    uint64_t set = g.spare.back();
    g.spare.pop_back();
    write_img(d, set, 0, g.sampRep, view);
    return set;
}

// RGBA pixels into level 0 of image, each level below blitted from the one
// above it, and the image left ready to sample.
inline int copy_in(Dev& d, uint64_t image, const void* src, int w, int h, uint32_t mips) {
    uint64_t buf = 0, off = 0;
    if (!stage_bytes(d, src, (uint64_t)w * h * 4, &buf, &off)) return 0;
    barrier(d, image, 1, 1, 0x1000, 0, 0x1000, 0, 7, 0, mips);
    struct Subr { uint32_t aspect, mip, layer, count; };
    struct Copy { uint64_t off; uint32_t row, height; Subr sub; int32_t x, y, z; uint32_t w, h, dep; } copy{};
    copy.off = off; copy.sub = { 1, 0, 0, 1 }; copy.w = (uint32_t)w; copy.h = (uint32_t)h; copy.dep = 1;
    d.CmdCopyBufferToImage(d.cmd, buf, image, 7, 1, &copy);
    struct Off3 { int32_t x, y, z; };
    struct Blit { Subr src; Off3 s0, s1; Subr dst; Off3 d0, d1; };
    int32_t mw = w, mh = h;
    for (uint32_t i = 1; i < mips; ++i) {
        barrier(d, image, 1, 0x1000, 0x1000, 0x1000, 0x800, 7, 6, i - 1, 1);
        Blit b{};
        b.src = { 1, i - 1, 0, 1 }; b.s1 = { mw, mh, 1 };
        mw = mw > 1 ? mw / 2 : 1; mh = mh > 1 ? mh / 2 : 1;
        b.dst = { 1, i, 0, 1 }; b.d1 = { mw, mh, 1 };
        d.CmdBlitImage(d.cmd, image, 6, image, 7, 1, &b, 1);
    }
    if (mips > 1) barrier(d, image, 1, 0x1000, 0x80, 0x800, 0x20, 6, 5, 0, mips - 1);
    barrier(d, image, 1, 0x1000, 0x80, 0x1000, 0x20, 7, 5, mips - 1, 1);
    return 1;
}

// The stand-in image, one white texel: what a shape whose texture could not
// be made wears, and relief's height and shadow when it has none. Filled on
// the first upload, which is recorded outside a pass as this has to be.
inline void white_fill(Dev& d) {
    Gpu& g = gpu();
    static const unsigned char px[4] = { 255, 255, 255, 255 };
    if (!g.whiteReady && g.white.image && copy_in(d, g.white.image, px, 1, 1, 1)) g.whiteReady = 1;
}

inline int tex_find(const void* key, int w, int h) {
    const std::vector<Img>& t = gpu().textures;
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i].key == key && t[i].keyW == w && t[i].keyH == h && t[i].view) return (int)i;
    return -1;
}

// Uploads a texture not yet up (recorded outside a pass) and makes its set.
inline uint64_t upload_rgba(Dev& d, const void* key, const unsigned char* px, int w, int h, int comp) {
    Gpu& g = gpu();
    white_fill(d);
    if (!px || w < 1 || h < 1) return g.white.view;
    const int have = tex_find(key, w, h);
    if (have >= 0) return g.textures[(size_t)have].view;
    std::vector<unsigned char> rgba;
    const unsigned char* src = px;
    if (comp == 3) {
        rgba.resize((size_t)w * h * 4);
        for (int i = 0; i < w * h; ++i) {
            rgba[(size_t)i * 4] = px[(size_t)i * 3];
            rgba[(size_t)i * 4 + 1] = px[(size_t)i * 3 + 1];
            rgba[(size_t)i * 4 + 2] = px[(size_t)i * 3 + 2];
            rgba[(size_t)i * 4 + 3] = 255;
        }
        src = rgba.data();
    }
    // Every smaller size down to one texel, each a filtered half of the one
    // above: a texture seen from afar or at a slant reads the size that fits
    // the screen, so it stays smooth instead of picking scattered texels.
    uint32_t mips = 1;
    if (d.CmdBlitImage) while (((uint32_t)(w > h ? w : h) >> mips) > 0) ++mips;
    Img im;
    if (!make_image(d, im, 37, (uint32_t)w, (uint32_t)h, 1, 0x1 | 0x2 | 0x4, 1, mips)) return g.white.view;
    if (!copy_in(d, im.image, src, w, h, mips)) { free_img(d, im); return g.white.view; }
    im.key = key; im.keyW = w; im.keyH = h;
    const uint64_t view = im.view, set = tex_set(d, view);
    g.textures.push_back(im);
    g.texSets.resize(g.texSets.size() + 1);
    g.texSets.back() = set;
    return view;
}

// Ends the swapchain pass begin() or a textured draw left open.
inline void close_pass(Dev& d) {
    Gpu& g = gpu();
    if (!g.simpleOpen) return;
    d.CmdEndRenderPass(d.cmd);
    g.simpleOpen = 0;
}
// [nexa:vktex-end]

// [nexa:vkshader-begin]
// gfx3d.shader on the textured path. The modules are the same two the
// untextured pipelines were built from; only the vertex layout and the layout
// object differ, so a shader written to the documented contract -- position and
// colour, and the push-constant block -- is valid on both. It cannot read the
// texture: declaring a sampler would make it invalid on the untextured
// pipelines, which have no descriptor set.
// [nexa:vktex-begin]
inline void custom_tex_down(Dev& d) {
    Gpu& g = gpu();
    for (int i = 0; i < 2; ++i) {
        if (g.pipeCustomTex[i] && d.DestroyPipeline) d.DestroyPipeline(d.device, g.pipeCustomTex[i], nullptr);
        g.pipeCustomTex[i] = 0;
    }
}

inline int custom_tex_pipes(Dev& d) {
    Gpu& g = gpu();
    custom_tex_down(d);
    if (!d.shCustomTex[0] || !d.shCustomTex[1] || !g.layoutTex) return 1;
    const At texAt[] = { {0, 0, 106, 0}, {1, 0, 106, 12}, {2, 0, 103, 24} };
    if (!pipe_ex(d, d.shCustomTex[0], d.shCustomTex[1], 3, 2, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0xF, 32, texAt, 3, 1, g.layoutTex, d.pass, &g.pipeCustomTex[0]) ||
        !pipe_ex(d, d.shCustomTex[0], d.shCustomTex[1], 3, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0xF, 32, texAt, 3, 1, g.layoutTex, d.pass, &g.pipeCustomTex[1])) {
        custom_tex_down(d);
        return 0;
    }
    return 1;
}
// [nexa:vktex-end]
// [nexa:vkshader-end]
inline void scene_drop_swapchain(Dev& d) {
// [nexa:vktex-begin]
    Gpu& g = gpu();
    for (int i = 0; i < 2; ++i) if (g.pipeTex[i] && d.DestroyPipeline) { d.DestroyPipeline(d.device, g.pipeTex[i], nullptr); g.pipeTex[i] = 0; }
// [nexa:vkshader-begin]
    custom_tex_down(d);
// [nexa:vkshader-end]
    for (uint64_t fb : g.fbSwapL) if (fb && d.DestroyFramebuffer) d.DestroyFramebuffer(d.device, fb, nullptr);
    g.fbSwapL.clear();
    if (g.passSwapL && d.DestroyRenderPass) { d.DestroyRenderPass(d.device, g.passSwapL, nullptr); g.passSwapL = 0; }
// [nexa:vktex-end]
    (void)d;
}

// A textured draw goes on the swapchain image in a pass of its own that keeps
// what is there, with the textured pipelines built for it.
inline void scene_swapchain(Dev& d) {
    scene_drop_swapchain(d);
// [nexa:vktex-begin]
    Gpu& g = gpu();
    if (!g.booted || !g.layoutTex || !d.pass || d.views.empty()) return;
    struct Att { uint32_t flags, format, samples, load, store, sload, sstore, initial, final; } at[2] = {};
    at[0].format = d.colorFmt; at[0].samples = 1; at[0].load = 0; at[0].store = 0; at[0].sload = 2; at[0].sstore = 1;
    at[0].initial = 1000001002; at[0].final = 1000001002;
    at[1].format = d.depthFmt; at[1].samples = 1; at[1].load = 0; at[1].store = 0; at[1].sload = 2; at[1].sstore = 1;
    at[1].initial = 3; at[1].final = 3;
    struct Ref { uint32_t attachment, layout; };
    Ref color{ 0, 2 }, depth{ 1, 3 };
    struct Sub { uint32_t flags, bind, inCount; const void* in; uint32_t colorCount; const Ref* colors; const void* resolve; const Ref* depth; uint32_t preserve; const void* p; } sub{};
    sub.colorCount = 1; sub.colors = &color; sub.depth = &depth;
    struct RP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t ac; const Att* a; uint32_t sc; const Sub* s; uint32_t dc; const void* dep; } rp{};
    rp.sType = 38; rp.ac = 2; rp.a = at; rp.sc = 1; rp.s = &sub;
    if (d.CreateRenderPass(d.device, &rp, nullptr, &g.passSwapL) != 0) return;
    g.fbSwapL.resize(d.views.size());
    for (size_t i = 0; i < d.views.size(); ++i) {
        if (!make_fb(d, g.passSwapL, d.views[i], d.depthView, (uint32_t)d.swapW, (uint32_t)d.swapH, &g.fbSwapL[i])) return;
    }
    const At texAt[] = { {0, 0, 106, 0}, {1, 0, 106, 12}, {2, 0, 103, 24} };
    pipe_ex(d, g.sh[0], g.sh[1], 3, 2, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0xF, 32, texAt, 3, 1, g.layoutTex, d.pass, &g.pipeTex[0]);
    pipe_ex(d, g.sh[0], g.sh[1], 3, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0xF, 32, texAt, 3, 1, g.layoutTex, d.pass, &g.pipeTex[1]);
// [nexa:vkshader-begin]
    custom_tex_pipes(d);
// [nexa:vkshader-end]
// [nexa:vktex-end]
}

inline void scene_down(Dev& d) {
    Gpu& g = gpu();
// [nexa:vktex-begin]
    if (d.device) {
        scene_drop_swapchain(d);
        free_img(d, g.white);
        for (Img& im : g.textures) free_img(d, im);
        free_stage(d, g.stage);
        for (Stage& s : g.extra) free_stage(d, s);
        for (uint64_t p : g.pools) if (p && d.DestroyDescriptorPool) d.DestroyDescriptorPool(d.device, p, nullptr);
        if (g.slTex && d.DestroyDescriptorSetLayout) d.DestroyDescriptorSetLayout(d.device, g.slTex, nullptr);
        if (g.layoutTex && d.DestroyPipelineLayout) d.DestroyPipelineLayout(d.device, g.layoutTex, nullptr);
        for (uint64_t sh : g.sh) if (sh && d.DestroyShaderModule) d.DestroyShaderModule(d.device, sh, nullptr);
        if (g.sampNear && d.DestroySampler) d.DestroySampler(d.device, g.sampNear, nullptr);
        if (g.sampRep && d.DestroySampler) d.DestroySampler(d.device, g.sampRep, nullptr);
    }
// [nexa:vktex-end]
    (void)d;
    g.~Gpu();
    new (&g) Gpu();
}

inline int scene_boot(Dev& d) {
    Gpu& g = gpu();
    if (g.booted) return 1;
// [nexa:vktex-begin]
    if (!shader_mod(d, spv(kSpvTexVs), spv_words(kSpvTexVs), &g.sh[0]) ||
        !shader_mod(d, spv(kSpvTexFs), spv_words(kSpvTexFs), &g.sh[1])) { fail("scene shader"); scene_down(d); return 0; }
    auto samp = [&](uint64_t* out, uint32_t filter, uint32_t addr) {
        struct Samp { uint32_t sType; const void* pNext; uint32_t flags; uint32_t mag, minf, mip, u, v, w; float bias; uint32_t anisoEn; float maxAniso; uint32_t cmpEn, cmp; float minLod, maxLod; uint32_t border, unnorm; } s{};
        s.sType = 31; s.mag = s.minf = filter; s.mip = filter ? 1u : 0u; s.u = s.v = s.w = addr;
        s.maxLod = filter ? 1000.0f : 0.0f;  // every mip a texture has; an image of one level has only that
        return d.CreateSampler(d.device, &s, nullptr, out) == 0;
    };
    if (!samp(&g.sampNear, 0, 2) || !samp(&g.sampRep, 1, 0)) { fail("scene sampler"); scene_down(d); return 0; }
    const uint32_t oneB[] = { 0, 1, 0x10 };
// [nexa:vkshader-begin]
    // One wide range rather than two narrow ones: a custom shader declares the
    // same mat4-plus-sixteen-floats block it declares on the untextured path,
    // and a block has to fit inside a range that names its stage. The built-in
    // textured shader still reads uMVP at 0 and its cutout flag at 64, which
    // this range covers as well -- so both fit, and every push into it names
    // both stages.
    if (!layout_of(d, oneB, 1, 1 | 16, 0, 128, 0, 0, 0, 0, &g.slTex, &g.layoutTex)) { fail("tex layout"); scene_down(d); return 0; }
// [nexa:vkshader-end]
// [nexa:novkshader-begin]
    if (!layout_of(d, oneB, 1, 1, 0, 64, 1, 0x10, 64, 4, &g.slTex, &g.layoutTex)) { fail("tex layout"); scene_down(d); return 0; }
// [nexa:novkshader-end]
    if (!make_image(d, g.white, 37, 1, 1, 1, 0x2 | 0x4, 1)) { fail("white"); scene_down(d); return 0; }
    g.whiteSet = tex_set(d, g.white.view);
    if (!g.whiteSet) { fail("tex sets"); scene_down(d); return 0; }
// [nexa:vktex-end]
    g.booted = 1;
    return 1;
}

inline int scene_simple_open() { return gpu().simpleOpen; }
inline void scene_note_simple() {
    Gpu& g = gpu();
    g.simpleOpen = 1;
// [nexa:vktex-begin]
    Dev& d = dev();
    g.stage.used = 0;
    for (Stage& s : g.extra) free_stage(d, s);
    g.extra.clear();
// [nexa:vktex-end]
}
inline void scene_note_done() {
    gpu().simpleOpen = 0;
}

// [nexa:vktex-begin]
inline uint64_t vert_upload(Dev& d, const void* data, uint64_t bytes) {
    if (!data || !bytes || d.vused + bytes > d.vcap) return ~0ull;
    std::memcpy((char*)d.vmap + d.vused, data, (size_t)bytes);
    uint64_t off = d.vused;
    d.vused = (d.vused + bytes + 15ull) & ~15ull;
    return off;
}

inline void draw_tex(const float* xyz, int nvert, const unsigned char* rgba, int w, int h, int cutout, int twoSided, const float* mvp) {
    Dev& d = dev();
    Gpu& g = gpu();
    if (!d.framing || !xyz || nvert <= 0 || !rgba || !mvp) return;
    int pipe = (twoSided || cutout) ? 1 : 0;
    if (!g.pipeTex[pipe]) return;
    // A texture already up is drawn in the swapchain pass that is open; only
    // an upload, which a pass cannot hold, ends it and starts it again.
    int at = tex_find(rgba, w, h);
    if (at < 0) {
        close_pass(d);
        upload_rgba(d, rgba, rgba, w, h, 4);
        at = tex_find(rgba, w, h);
    }
    if (!g.simpleOpen) {
        if (g.passSwapL && d.imageIndex < g.fbSwapL.size() && g.fbSwapL[d.imageIndex]) {
            begin_pass(d, g.passSwapL, g.fbSwapL[d.imageIndex], (uint32_t)d.swapW, (uint32_t)d.swapH, 2, 0, 0, 0);
            set_viewport(d);
            g.simpleOpen = 1;
        } else return;
    }
    uint64_t set = at >= 0 && g.texSets[(size_t)at] ? g.texSets[(size_t)at] : g.whiteSet;
    if (!set) return;
    uint64_t off = vert_upload(d, xyz, (uint64_t)nvert * 32ull);
    if (off == ~0ull) return;
    float cut = cutout ? 1.0f : 0.0f;
// [nexa:vkshader-begin]
    // The custom pipeline stands in for the built-in one of the same kind, and
    // what goes up after the transform is whichever block that shader reads:
    // the author's sixteen floats, or the cutout flag.
    const int useCustom = d.customOn && g.pipeCustomTex[pipe];
    d.CmdBindPipeline(d.cmd, 0, useCustom ? g.pipeCustomTex[pipe] : g.pipeTex[pipe]);
    d.CmdBindDescriptorSets(d.cmd, 0, g.layoutTex, 0, 1, &set, 0, nullptr);
    d.CmdPushConstants(d.cmd, g.layoutTex, 1 | 16, 0, 64, mvp);
    if (useCustom) {
        // The sixteenth float is uTexOn -- the renderer telling the shader a
        // texture is bound. The other fifteen are the author's.
        float block[16];
        std::memcpy(block, d.userPC, sizeof block);
        block[15] = 1.0f;
        d.CmdPushConstants(d.cmd, g.layoutTex, 1 | 16, 64, 64, block);
    }
    else d.CmdPushConstants(d.cmd, g.layoutTex, 1 | 16, 64, 4, &cut);
// [nexa:vkshader-end]
// [nexa:novkshader-begin]
    d.CmdBindPipeline(d.cmd, 0, g.pipeTex[pipe]);
    d.CmdBindDescriptorSets(d.cmd, 0, g.layoutTex, 0, 1, &set, 0, nullptr);
    d.CmdPushConstants(d.cmd, g.layoutTex, 1, 0, 64, mvp);
    d.CmdPushConstants(d.cmd, g.layoutTex, 0x10, 64, 4, &cut);
// [nexa:novkshader-end]
    d.CmdBindVertexBuffers(d.cmd, 0, 1, &d.vbuf, &off);
    d.CmdDraw(d.cmd, (uint32_t)nvert, 1, 0, 0);
}
// [nexa:vktex-end]
