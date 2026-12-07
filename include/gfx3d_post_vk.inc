#include "gfx3d_post_spv.inc"

// gfx3d's frame effects on Vulkan: the passes gfx3d_bloom.inc and
// gfx3d_look.inc draw on OpenGL, with the same shaders written for Vulkan
// (include/vk14/post_*.frag, packed by tools/pack_post_spv.py).
//
// The frame is drawn straight into the swapchain image, so it is copied out
// into a texture -- what glCopyTexSubImage2D does on OpenGL -- and each pass
// draws into a small image of its own. The last one draws back over the
// swapchain image through the overlay's render pass, which keeps what is
// there; a pipeline made for the passes' own render pass works in it too,
// since both have one colour attachment of the swapchain's format.
//
// Present calls __nexa_vk_post after the scene and before the std/gfx layer.
// What to draw comes in post_params(), which the gfx3d runtime fills from
// gfx3d.bloom, rays, exposure, grade and vignette. A program that uses none
// of them carries none of this.
inline void gfx3dApplyPostVk(std::string& s, bool bloom, bool look) {
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };
    if (s.find("    scene_note_done();\n") == std::string::npos) return;

    std::string vk = gfx3dPostSpv() + R"NEXA_PPVK(
struct PostParams {
    int bloomOn = 0, lookOn = 0, raysOn = 0, gradeOn = 0;
    float bloom = 0.0f;
    float sunU = 0.5f, sunV = 0.5f;
    float ray[4] = { 0, 0, 0, 0 };
    float grade[3] = { 1, 1, 0 };
    float vig = 0.0f;
};
inline PostParams& post_params() { static PostParams p; return p; }

typedef void (__stdcall* __nexa_pp_copy_t)(void*, uint64_t, uint32_t, uint64_t, uint32_t, uint32_t, const void*);
struct __nexa_VkPP {
    uint64_t vs = 0, fsBloom = 0, fsLook = 0, setLay = 0, lay = 0, pool = 0, samp = 0;
    uint64_t pass = 0, pipeBloom = 0, pipeLook = 0;
    uint32_t fmt = 0;
    std::vector<uint64_t> sets;
    int nextSet = 0;
    Img scene, a, b, c, e, la, lb;
    uint64_t fbA = 0, fbB = 0, fbC = 0, fbE = 0, fbLA = 0, fbLB = 0;
    int w = 0, h = 0, failed = 0;
    __nexa_pp_copy_t copyImage = nullptr;
};
inline __nexa_VkPP& __nexa_vk_pp() { static __nexa_VkPP r; return r; }

inline void __nexa_vk_pp_free_targets(Dev& d) {
    __nexa_VkPP& r = __nexa_vk_pp();
    uint64_t* fbs[6] = { &r.fbA, &r.fbB, &r.fbC, &r.fbE, &r.fbLA, &r.fbLB };
    for (uint64_t* f : fbs) {
        if (*f && d.DestroyFramebuffer) d.DestroyFramebuffer(d.device, *f, nullptr);
        *f = 0;
    }
    Img* ims[7] = { &r.scene, &r.a, &r.b, &r.c, &r.e, &r.la, &r.lb };
    for (Img* im : ims) free_img(d, *im);
    r.w = r.h = 0;
}

inline void __nexa_vk_pp_drop_pipes(Dev& d) {
    __nexa_VkPP& r = __nexa_vk_pp();
    if (r.pipeBloom && d.DestroyPipeline) d.DestroyPipeline(d.device, r.pipeBloom, nullptr);
    if (r.pipeLook && d.DestroyPipeline) d.DestroyPipeline(d.device, r.pipeLook, nullptr);
    if (r.pass && d.DestroyRenderPass) d.DestroyRenderPass(d.device, r.pass, nullptr);
    r.pipeBloom = r.pipeLook = r.pass = 0;
    r.fmt = 0;
}

inline void __nexa_vk_pp_down(Dev& d) {
    __nexa_VkPP& r = __nexa_vk_pp();
    __nexa_vk_pp_free_targets(d);
    __nexa_vk_pp_drop_pipes(d);
    if (r.vs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, r.vs, nullptr);
    if (r.fsBloom && d.DestroyShaderModule) d.DestroyShaderModule(d.device, r.fsBloom, nullptr);
    if (r.fsLook && d.DestroyShaderModule) d.DestroyShaderModule(d.device, r.fsLook, nullptr);
    if (r.samp && d.DestroySampler) d.DestroySampler(d.device, r.samp, nullptr);
    if (r.pool && d.DestroyDescriptorPool) d.DestroyDescriptorPool(d.device, r.pool, nullptr);
    if (r.setLay && d.DestroyDescriptorSetLayout) d.DestroyDescriptorSetLayout(d.device, r.setLay, nullptr);
    if (r.lay && d.DestroyPipelineLayout) d.DestroyPipelineLayout(d.device, r.lay, nullptr);
    r = __nexa_VkPP{};
}

inline int __nexa_vk_pp_ensure(Dev& d) {
    __nexa_VkPP& r = __nexa_vk_pp();
    if (r.failed) return 0;
    if (!r.lay) {
        r.failed = 1;
        const size_t n = __nexa_pp_spv_all;
        std::vector<unsigned char> planes(n * 4);
        std::vector<uint32_t> w(n);
        if (!__nexa_inflate(__nexa_pp_spvz, sizeof(__nexa_pp_spvz) - 1, planes.data(), n * 4)) return 0;
        for (size_t i = 0; i < n; ++i)
            w[i] = (uint32_t)planes[i] | ((uint32_t)planes[n + i] << 8) |
                   ((uint32_t)planes[2 * n + i] << 16) | ((uint32_t)planes[3 * n + i] << 24);
        const size_t vsN = __nexa_pp_spv_vs, bloomN = __nexa_pp_spv_bloom;
        if (!shader_mod(d, w.data(), vsN, &r.vs) ||
            !shader_mod(d, w.data() + vsN, bloomN, &r.fsBloom) ||
            !shader_mod(d, w.data() + vsN + bloomN, n - vsN - bloomN, &r.fsLook)) { __nexa_vk_pp_down(d); r.failed = 1; return 0; }
        uint32_t binds[6] = { 0, 1, 0x10, 1, 1, 0x10 };
        if (!layout_of(d, binds, 2, 0x10, 0, 64, 0, 0, 0, 0, &r.setLay, &r.lay)) { __nexa_vk_pp_down(d); r.failed = 1; return 0; }
        // Two textures a pass; a frame with every effect draws 17 passes.
        struct PS { uint32_t type, count; } ps{ 1, 2 * 32 };
        struct DP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t maxSets; uint32_t n; const PS* p; } dp{};
        dp.sType = 33; dp.maxSets = 32; dp.n = 1; dp.p = &ps;
        if (d.CreateDescriptorPool(d.device, &dp, nullptr, &r.pool) != 0) { __nexa_vk_pp_down(d); r.failed = 1; return 0; }
        std::vector<uint64_t> layouts(32, r.setLay);
        r.sets.assign(32, 0);
        struct DA { uint32_t sType; const void* pNext; uint64_t pool; uint32_t count; const uint64_t* layouts; } da{};
        da.sType = 34; da.pool = r.pool; da.count = 32; da.layouts = layouts.data();
        if (d.AllocateDescriptorSets(d.device, &da, r.sets.data()) != 0) { __nexa_vk_pp_down(d); r.failed = 1; return 0; }
        // Linear, and clamped at the edges, as the OpenGL passes' textures are.
        struct Samp { uint32_t sType; const void* pNext; uint32_t flags; uint32_t mag, minf, mip, u, v, w; float bias; uint32_t anisoEn; float maxAniso; uint32_t cmpEn, cmp; float minLod, maxLod; uint32_t border, unnorm; } sp{};
        sp.sType = 31; sp.mag = 1; sp.minf = 1; sp.u = sp.v = sp.w = 2;
        if (d.CreateSampler(d.device, &sp, nullptr, &r.samp) != 0) { __nexa_vk_pp_down(d); r.failed = 1; return 0; }
        r.copyImage = (__nexa_pp_copy_t)d.GetDeviceProcAddr(d.device, "vkCmdCopyImage");
        if (!r.copyImage) { __nexa_vk_pp_down(d); r.failed = 1; return 0; }
        r.failed = 0;
    }
    if (r.fmt != d.colorFmt) {
        __nexa_vk_pp_free_targets(d);
        __nexa_vk_pp_drop_pipes(d);
        // Drawn over whole, so nothing is loaded; read by the next pass after.
        struct Att { uint32_t flags, format, samples, load, store, sload, sstore, initial, final; } att{};
        att.format = d.colorFmt; att.samples = 1; att.load = 2; att.store = 0; att.sload = 2; att.sstore = 1;
        att.initial = 0; att.final = 5;
        struct Ref { uint32_t attachment, layout; } color{ 0, 2 };
        struct Sub { uint32_t flags, bind, inCount; const void* in; uint32_t colorCount; const Ref* colors; const void* resolve; const void* depth; uint32_t preserve; const void* p; } sub{};
        sub.colorCount = 1; sub.colors = &color;
        // Wait for the last pass to be done reading before drawing over an
        // image, and be done drawing before the next pass reads it.
        struct Dep { uint32_t src, dst, srcStage, dstStage, srcAccess, dstAccess, flags; } deps[2] = {};
        deps[0] = { ~0u, 0, 0x80 | 0x400, 0x400, 0x20, 0x100, 0 };
        deps[1] = { 0, ~0u, 0x400, 0x80, 0x100, 0x20, 0 };
        struct RP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t ac; const Att* a; uint32_t sc; const Sub* s; uint32_t dc; const Dep* d; } rp{};
        rp.sType = 38; rp.ac = 1; rp.a = &att; rp.sc = 1; rp.s = &sub; rp.dc = 2; rp.d = deps;
        if (d.CreateRenderPass(d.device, &rp, nullptr, &r.pass) != 0) { r.pass = 0; return 0; }
        At at[2] = { { 0, 0, 103, 0 }, { 1, 0, 103, 8 } };
        if (!pipe_ex(d, r.vs, r.fsBloom, 3, 0, 0, 0, 0, 0, 1, 0, 0.0f, 0.0f, 0, 0xF, 16, at, 2, 1, r.lay, r.pass, &r.pipeBloom) ||
            !pipe_ex(d, r.vs, r.fsLook, 3, 0, 0, 0, 0, 0, 1, 0, 0.0f, 0.0f, 0, 0xF, 16, at, 2, 1, r.lay, r.pass, &r.pipeLook)) {
            __nexa_vk_pp_drop_pipes(d);
            return 0;
        }
        r.fmt = d.colorFmt;
    }
    return 1;
}

inline int __nexa_vk_pp_target(Dev& d, Img& im, uint64_t* fb, int w, int h) {
    __nexa_VkPP& r = __nexa_vk_pp();
    if (!make_image(d, im, r.fmt, (uint32_t)w, (uint32_t)h, 1, 0x4 | 0x10, 1)) return 0;
    struct FB { uint32_t sType; const void* pNext; uint32_t flags; uint64_t pass; uint32_t n; const uint64_t* a; uint32_t w, h, layers; } fbi{};
    fbi.sType = 37; fbi.pass = r.pass; fbi.n = 1; fbi.a = &im.view; fbi.w = (uint32_t)w; fbi.h = (uint32_t)h; fbi.layers = 1;
    return d.CreateFramebuffer(d.device, &fbi, nullptr, fb) == 0;
}

// The sizes the OpenGL passes use: a quarter and an eighth for the glow, a
// half for the shafts.
inline int __nexa_vk_pp_targets(Dev& d, int w, int h) {
    __nexa_VkPP& r = __nexa_vk_pp();
    if (r.w == w && r.h == h && r.scene.image) return 1;
    __nexa_vk_pp_free_targets(d);
    const int qw = w / 4 > 2 ? w / 4 : 2, qh = h / 4 > 2 ? h / 4 : 2;
    const int ew = w / 8 > 2 ? w / 8 : 2, eh = h / 8 > 2 ? h / 8 : 2;
    const int hw = w / 2 > 2 ? w / 2 : 2, hh = h / 2 > 2 ? h / 2 : 2;
    if (!make_image(d, r.scene, r.fmt, (uint32_t)w, (uint32_t)h, 1, 0x4 | 0x2, 1) ||
        !__nexa_vk_pp_target(d, r.a, &r.fbA, qw, qh) || !__nexa_vk_pp_target(d, r.b, &r.fbB, qw, qh) ||
        !__nexa_vk_pp_target(d, r.c, &r.fbC, ew, eh) || !__nexa_vk_pp_target(d, r.e, &r.fbE, ew, eh) ||
        !__nexa_vk_pp_target(d, r.la, &r.fbLA, hw, hh) || !__nexa_vk_pp_target(d, r.lb, &r.fbLB, hw, hh)) {
        __nexa_vk_pp_free_targets(d);
        return 0;
    }
    r.w = w;
    r.h = h;
    return 1;
}

// The swapchain image as the scene left it, into the scene texture.
inline void __nexa_vk_pp_grab(Dev& d) {
    __nexa_VkPP& r = __nexa_vk_pp();
    const uint64_t swap = d.images[d.imageIndex];
    barrier(d, swap, 1, 0x400, 0x1000, 0x100, 0x800, 1000001002, 6);
    barrier(d, r.scene.image, 1, 0x80, 0x1000, 0, 0x1000, 0, 7);
    struct Subr { uint32_t aspect, mip, layer, count; };
    struct Copy { Subr src; int32_t sx, sy, sz; Subr dst; int32_t dx, dy, dz; uint32_t w, h, dep; } c{};
    c.src = { 1, 0, 0, 1 }; c.dst = { 1, 0, 0, 1 };
    c.w = (uint32_t)r.w; c.h = (uint32_t)r.h; c.dep = 1;
    r.copyImage(d.cmd, swap, 6, r.scene.image, 7, 1, &c);
    barrier(d, r.scene.image, 1, 0x1000, 0x80, 0x1000, 0x20, 7, 5);
    barrier(d, swap, 1, 0x1000, 0x400, 0, 0x100 | 0x80, 6, 1000001002);
}

// One pass: a rectangle over fb (w by h) through pipe, reading two textures.
inline void __nexa_vk_pp_pass(Dev& d, uint64_t pass, uint64_t fb, int w, int h, uint64_t pipe,
                              uint64_t v0, uint64_t v1, const float* pc) {
    __nexa_VkPP& r = __nexa_vk_pp();
    if (r.nextSet >= (int)r.sets.size()) return;
    const uint64_t set = r.sets[(size_t)r.nextSet++];
    II ii[2] = { { r.samp, v0, 5 }, { r.samp, v1, 5 } };
    Wr wr[2] = {};
    for (int i = 0; i < 2; ++i) {
        wr[i].sType = 35; wr[i].set = set; wr[i].binding = (uint32_t)i; wr[i].count = 1; wr[i].type = 1; wr[i].image = &ii[i];
    }
    d.UpdateDescriptorSets(d.device, 2, wr, 0, nullptr);
    struct Off { int32_t x, y; };
    struct Ext { uint32_t w, h; };
    struct Area { Off o; Ext e; };
    struct Begin { uint32_t sType; const void* pNext; uint64_t pass, fb; Area area; uint32_t cc; const void* c; } begin{};
    begin.sType = 43; begin.pass = pass; begin.fb = fb; begin.area.e = { (uint32_t)w, (uint32_t)h };
    d.CmdBeginRenderPass(d.cmd, &begin, 0);
    // Flipped, as the renderer's own viewport is: the quad's top-left corner
    // reads a texture's first row, so every pass keeps the picture upright.
    struct Vp { float x, y, w, h, mind, maxd; } vp{ 0.0f, (float)h, (float)w, -(float)h, 0.0f, 1.0f };
    d.CmdSetViewport(d.cmd, 0, 1, &vp);
    struct Sc { int32_t x, y; uint32_t w, h; } sc{ 0, 0, (uint32_t)w, (uint32_t)h };
    d.CmdSetScissor(d.cmd, 0, 1, &sc);
    d.CmdBindPipeline(d.cmd, 0, pipe);
    d.CmdBindDescriptorSets(d.cmd, 0, r.lay, 0, 1, &set, 0, nullptr);
    d.CmdPushConstants(d.cmd, r.lay, 0x10, 0, 64, pc);
    uint64_t off = 0;
    d.CmdBindVertexBuffers(d.cmd, 0, 1, &d.quad, &off);
    d.CmdDraw(d.cmd, 6, 1, 0, 0);
    d.CmdEndRenderPass(d.cmd);
}

inline void __nexa_vk_post(Dev& d) {
    const PostParams& p = post_params();
    if (!p.bloomOn && !p.lookOn) return;
    if (!d.cmd || d.imageIndex >= d.images.size() || d.imageIndex >= d.ovFbs.size() || !d.passOv) return;
    if (d.swapW < 8 || d.swapH < 8 || d.swapW > 8192 || d.swapH > 8192) return;
    if (!__nexa_vk_pp_ensure(d) || !__nexa_vk_pp_targets(d, d.swapW, d.swapH)) return;
    __nexa_VkPP& r = __nexa_vk_pp();
    r.nextSet = 0;
    const int w = r.w, h = r.h;
    const uint64_t out = d.ovFbs[d.imageIndex];
    float pc[16] = {};
    auto run = [&](Img& dst, uint64_t fb, uint64_t pipe, uint64_t v0, uint64_t v1) {
        __nexa_vk_pp_pass(d, r.pass, fb, dst.w, dst.h, pipe, v0, v1, pc);
    };
    if (p.bloomOn) {
        __nexa_vk_pp_grab(d);
        auto set = [&](float mode, float tx, float ty) { pc[0] = mode; pc[1] = tx; pc[2] = ty; pc[3] = p.bloom; };
        // A tight blur keeps a hot core; a wider one at a coarser size
        // carries the glow across what is around the light. Each ends back
        // in the image it started from.
        auto blur = [&](Img& src, uint64_t srcFb, Img& tmp, uint64_t tmpFb, float spread) {
            set(1.0f, spread / (float)src.w, 0.0f);
            run(tmp, tmpFb, r.pipeBloom, src.view, src.view);
            set(1.0f, 0.0f, spread / (float)src.h);
            run(src, srcFb, r.pipeBloom, tmp.view, tmp.view);
        };
        set(0.0f, 0.0f, 0.0f);
        run(r.a, r.fbA, r.pipeBloom, r.scene.view, r.scene.view);
        blur(r.a, r.fbA, r.b, r.fbB, 2.0f);
        blur(r.a, r.fbA, r.b, r.fbB, 1.0f);
        set(1.0f, 0.0f, 0.0f);
        run(r.c, r.fbC, r.pipeBloom, r.a.view, r.a.view);
        blur(r.c, r.fbC, r.e, r.fbE, 4.0f);
        blur(r.c, r.fbC, r.e, r.fbE, 4.0f);
        blur(r.c, r.fbC, r.e, r.fbE, 2.0f);
        blur(r.c, r.fbC, r.e, r.fbE, 1.0f);
        set(2.0f, 0.0f, 0.0f);
        run(r.b, r.fbB, r.pipeBloom, r.a.view, r.c.view);
        set(3.0f, 0.0f, 0.0f);
        __nexa_vk_pp_pass(d, d.passOv, out, w, h, r.pipeBloom, r.scene.view, r.b.view, pc);
    }
    if (p.lookOn) {
        __nexa_vk_pp_grab(d);
        uint64_t rays = r.scene.view;
        for (float& f : pc) f = 0.0f;
        pc[2] = p.sunU; pc[3] = p.sunV;
        if (p.raysOn) {
            // What is bright, at half size, smeared toward the sun: a long
            // reach, then a short one that fills in between its steps.
            pc[0] = 0.0f;
            run(r.la, r.fbLA, r.pipeLook, r.scene.view, r.scene.view);
            pc[0] = 1.0f; pc[1] = 0.85f;
            run(r.lb, r.fbLB, r.pipeLook, r.la.view, r.la.view);
            pc[1] = 0.12f;
            run(r.la, r.fbLA, r.pipeLook, r.lb.view, r.lb.view);
            rays = r.la.view;
            for (int i = 0; i < 4; ++i) pc[4 + i] = p.ray[i];
        }
        pc[0] = 2.0f;
        pc[8] = p.grade[0]; pc[9] = p.grade[1]; pc[10] = p.grade[2]; pc[11] = p.gradeOn ? 1.0f : 0.0f;
        pc[12] = p.vig;
        __nexa_vk_pp_pass(d, d.passOv, out, w, h, r.pipeLook, r.scene.view, rays, pc);
    }
}

)NEXA_PPVK";
    (void)bloom;
    (void)look;
    put("inline void shutdown() {\n    keep_epoch()++;\n",
        vk + "inline void shutdown() {\n    keep_epoch()++;\n");
    put("    if (d.device && d.DeviceWaitIdle) d.DeviceWaitIdle(d.device);\n    scene_down(d);\n",
        "    if (d.device && d.DeviceWaitIdle) d.DeviceWaitIdle(d.device);\n    __nexa_vk_pp_down(d);\n    scene_down(d);\n");
    put("    scene_note_done();\n",
        "    scene_note_done();\n    __nexa_vk_post(d);\n");
    // The renderer's entry points, outside its detail namespace.
    put("inline void set_vsync(int on) { detail::set_vsync(on); }\n",
        "inline void set_vsync(int on) { detail::set_vsync(on); }\n"
        "inline detail::PostParams& post_params() { return detail::post_params(); }\n");
}
