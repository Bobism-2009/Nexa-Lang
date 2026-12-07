#include "gfx3d_fog_spv.inc"

// gfx3d.fog on Vulkan. The OpenGL renderers fog each surface as it is drawn;
// Vulkan's simple pipelines carry nothing but a transform, so here the fog
// is laid over the finished frame instead: one pass reads each pixel's depth,
// turns it back into a distance and blends the fog's colour over by as much
// fog as that distance takes. The sum is the OpenGL renderers' (linear,
// from start to end, the eye's distance along its view), and one pass covers
// every kind of draw: plain, textured, shadowed, a glint added on top.
// Before the frame effects, so bloom sees the fogged frame as it does on
// OpenGL. A program that never calls gfx3d.fog carries none of this.
inline void gfx3dApplyFogVk(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };
    if (s.find("inline int make_depth(Dev& d, uint32_t w, uint32_t h) {\n") == std::string::npos) return;

    // The depth picture is read as well as written, where the device allows.
    put("inline int make_depth(Dev& d, uint32_t w, uint32_t h) {\n",
        "inline int& __nexa_vk_fog_depth_ok() { static int v = 0; return v; }\n"
        "inline int make_depth(Dev& d, uint32_t w, uint32_t h) {\n");
    put("img.mips = 1; img.layers = 1; img.samples = 1; img.usage = 0x20;\n",
        "img.mips = 1; img.layers = 1; img.samples = 1; img.usage = 0x20;\n"
        "    {\n"
        "        uint32_t fp[4] = {};\n"
        "        d.GetPhysicalDeviceFormatProperties(d.phys, d.depthFmt, fp);\n"
        "        __nexa_vk_fog_depth_ok() = (fp[1] & 0x1u) ? 1 : 0;\n"
        "        if (fp[1] & 0x1u) img.usage |= 0x4;\n"
        "    }\n");

    std::string vk = gfx3dFogSpv() + R"NEXA_FOGVK(
struct __nexa_VkFog {
    uint64_t vs = 0, fs = 0, setLay = 0, lay = 0, pool = 0, set = 0, samp = 0, pipe = 0;
    uint64_t forPass = 0, forView = 0;
    int on = 0, failed = 0;
    float pc[8] = {};
};
inline __nexa_VkFog& __nexa_vk_fog() { static __nexa_VkFog f; return f; }

inline void __nexa_vk_fog_down(Dev& d) {
    __nexa_VkFog& f = __nexa_vk_fog();
    if (f.pipe && d.DestroyPipeline) d.DestroyPipeline(d.device, f.pipe, nullptr);
    if (f.lay && d.DestroyPipelineLayout) d.DestroyPipelineLayout(d.device, f.lay, nullptr);
    if (f.setLay && d.DestroyDescriptorSetLayout) d.DestroyDescriptorSetLayout(d.device, f.setLay, nullptr);
    if (f.pool && d.DestroyDescriptorPool) d.DestroyDescriptorPool(d.device, f.pool, nullptr);
    if (f.samp && d.DestroySampler) d.DestroySampler(d.device, f.samp, nullptr);
    if (f.vs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, f.vs, nullptr);
    if (f.fs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, f.fs, nullptr);
    const int on = f.on;
    const float keep[8] = { f.pc[0], f.pc[1], f.pc[2], f.pc[3], f.pc[4], f.pc[5], f.pc[6], f.pc[7] };
    f = __nexa_VkFog{};
    f.on = on;
    for (int i = 0; i < 8; ++i) f.pc[i] = keep[i];
}

inline int __nexa_vk_fog_ready(Dev& d) {
    __nexa_VkFog& f = __nexa_vk_fog();
    if (f.failed) return 0;
    if (!f.lay) {
        const size_t n = __nexa_fog_spv_all;
        std::vector<unsigned char> planes(n * 4);
        std::vector<uint32_t> w(n);
        if (!__nexa_inflate(__nexa_fog_spvz, sizeof(__nexa_fog_spvz) - 1, planes.data(), n * 4)) { f.failed = 1; return 0; }
        for (size_t i = 0; i < n; ++i)
            w[i] = (uint32_t)planes[i] | ((uint32_t)planes[n + i] << 8) |
                   ((uint32_t)planes[2 * n + i] << 16) | ((uint32_t)planes[3 * n + i] << 24);
        const uint32_t binds[3] = { 0, 1, 0x10 };
        struct Samp { uint32_t sType; const void* pNext; uint32_t flags; uint32_t mag, minf, mip, u, v, w; float bias; uint32_t anisoEn; float maxAniso; uint32_t cmpEn, cmp; float minLod, maxLod; uint32_t border, unnorm; } samp{};
        samp.sType = 31; samp.u = samp.v = samp.w = 2;
        struct PS { uint32_t type, count; } ps{ 1, 1 };
        struct DP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t maxSets; uint32_t n; const PS* p; } dp{};
        dp.sType = 33; dp.maxSets = 1; dp.n = 1; dp.p = &ps;
        if (!shader_mod(d, w.data(), __nexa_fog_spv_vs, &f.vs) ||
            !shader_mod(d, w.data() + __nexa_fog_spv_vs, n - __nexa_fog_spv_vs, &f.fs) ||
            !layout_of(d, binds, 1, 0x10, 0, 32, 0, 0, 0, 0, &f.setLay, &f.lay) ||
            d.CreateSampler(d.device, &samp, nullptr, &f.samp) != 0 ||
            d.CreateDescriptorPool(d.device, &dp, nullptr, &f.pool) != 0) {
            __nexa_vk_fog_down(d); f.failed = 1; return 0;
        }
        struct DA { uint32_t sType; const void* pNext; uint64_t pool; uint32_t count; const uint64_t* layouts; } da{};
        da.sType = 34; da.pool = f.pool; da.count = 1; da.layouts = &f.setLay;
        if (d.AllocateDescriptorSets(d.device, &da, &f.set) != 0) { __nexa_vk_fog_down(d); f.failed = 1; return 0; }
    }
    if (f.forPass != d.passOv) {
        if (f.pipe && d.DestroyPipeline) d.DestroyPipeline(d.device, f.pipe, nullptr);
        f.pipe = 0;
        if (!pipe_ex(d, f.vs, f.fs, 3, 0, 0, 0, 0, 1, 1, 0, 0.0f, 0.0f, 0, 0xF, 0, nullptr, 0, 1, f.lay, d.passOv, &f.pipe)) {
            f.pipe = 0;
            return 0;
        }
        f.forPass = d.passOv;
    }
    if (f.forView != d.depthView) {
        write_img(d, f.set, 0, f.samp, d.depthView);
        f.forView = d.depthView;
    }
    return 1;
}

// After the scene's own pass has ended, before the frame effects and the 2D layer.
inline void __nexa_vk_fog_pass(Dev& d) {
    __nexa_VkFog& f = __nexa_vk_fog();
    if (!f.on || !__nexa_vk_fog_depth_ok() || !d.depthView || !d.passOv || d.imageIndex >= d.ovFbs.size()) return;
    if (!__nexa_vk_fog_ready(d)) return;
    const uint32_t aspect = (d.depthFmt == 129 || d.depthFmt == 130 || d.depthFmt == 128) ? 6u : 2u;
    barrier(d, d.depthImg, aspect, 0x100 | 0x200, 0x80, 0x400, 0x20, 3, 5);
    struct Off { int32_t x, y; };
    struct Ext { uint32_t w, h; };
    struct Area { Off o; Ext e; };
    struct Begin { uint32_t sType; const void* pNext; uint64_t pass, fb; Area area; uint32_t cc; const void* c; } begin{};
    begin.sType = 43; begin.pass = d.passOv; begin.fb = d.ovFbs[d.imageIndex];
    begin.area.e = { (uint32_t)d.swapW, (uint32_t)d.swapH };
    d.CmdBeginRenderPass(d.cmd, &begin, 0);
    set_viewport(d);
    d.CmdBindPipeline(d.cmd, 0, f.pipe);
    d.CmdBindDescriptorSets(d.cmd, 0, f.lay, 0, 1, &f.set, 0, nullptr);
    d.CmdPushConstants(d.cmd, f.lay, 0x10, 0, 32, f.pc);
    d.CmdDraw(d.cmd, 3, 1, 0, 0);
    d.CmdEndRenderPass(d.cmd);
    barrier(d, d.depthImg, aspect, 0x80, 0x100 | 0x200, 0x20, 0x400 | 0x200, 5, 3);
}
)NEXA_FOGVK";
    put("inline int& keep_epoch() {\n", vk + "\ninline int& keep_epoch() {\n");
    // After scene_down, not before: the shadow's own teardown is spliced in
    // ahead of that line, by the line before it.
    put("    scene_down(d);\n    d.framing = 0;\n    destroy_swapchain(d);\n",
        "    scene_down(d);\n    __nexa_vk_fog_down(d);\n    d.framing = 0;\n    destroy_swapchain(d);\n");
    put("    else if (scene_simple_open()) d.CmdEndRenderPass(d.cmd);\n    scene_note_done();\n",
        "    else if (scene_simple_open()) d.CmdEndRenderPass(d.cmd);\n"
        "    __nexa_vk_fog_pass(d);\n    scene_note_done();\n");
    put("inline void present(const void* bgra, int bw, int bh) { detail::present(bgra, bw, bh); }\n",
        "inline void present(const void* bgra, int bw, int bh) { detail::present(bgra, bw, bh); }\n"
        "// gfx3d.fog: on or off, the colour (0-1), and start, end and the projection's\n"
        "// m[10] and m[14], which turn a depth back into a distance.\n"
        "inline void fog_set(int on, float r, float g, float b, float start, float end, float p10, float p14) {\n"
        "    detail::__nexa_VkFog& f = detail::__nexa_vk_fog();\n"
        "    f.on = on;\n"
        "    f.pc[0] = r; f.pc[1] = g; f.pc[2] = b; f.pc[3] = 1.0f;\n"
        "    f.pc[4] = start; f.pc[5] = end; f.pc[6] = p10; f.pc[7] = p14;\n"
        "}\n");
    // The gfx3d side hands the fog over as the frame goes out.
    put("    if (__nexa_g3.vulkan) { nexa_vk14::present(nullptr, 0, 0); return; }\n",
        "    if (__nexa_g3.vulkan) {\n"
        "        nexa_vk14::fog_set(__nexa_g3_fog_on, __nexa_g3_fog_r, __nexa_g3_fog_g, __nexa_g3_fog_b,\n"
        "                           __nexa_g3_fog_start, __nexa_g3_fog_end, __nexa_g3.proj[10], __nexa_g3.proj[14]);\n"
        "        nexa_vk14::present(nullptr, 0, 0);\n"
        "        return;\n"
        "    }\n");
}
