inline std::string nexa_vk14_embed() {
return R"NEXA_VK14(
#pragma once

// Vulkan 1.4 for std/gfx3d and the Eyescire view. No vulkan.h: the loader is
// vulkan-1.dll and every entry point is fetched by name. A machine that cannot
// open API version 1.4 leaves the device closed so the caller can stay on OpenGL.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace nexa_vk14 {

inline const char*& last_error() {
    static const char* e = "";
    return e;
}

namespace detail {

static const uint32_t kApi14 = 0x00404000u;

// The shaders, kVs and the rest, are in nexa_vk14_spv.inc: see spv().

using PFN_void = int32_t(__stdcall*)();

struct Dev {
    HMODULE dll = nullptr;
    void* gi = nullptr;
    void* instance = nullptr;
    void* phys = nullptr;
    void* device = nullptr;
    void* queue = nullptr;
    void* cmd = nullptr;
    uint64_t surface = 0;
    uint64_t swapchain = 0;
    uint64_t pass = 0;
    uint64_t passOv = 0;
    uint64_t layout = 0;
    uint64_t layoutOv = 0;
    uint64_t pipeTri = 0, pipeTwo = 0, pipeLine = 0, pipeOv = 0;
// [nexa:vkglint-begin]
    uint64_t pipeAddTri = 0, pipeAddTwo = 0;  // pipeTri / pipeTwo, added on top
    int addOn = 0;                            // draw() uses them
// [nexa:vkglint-end]
// [nexa:vkshader-begin]
    // gfx3d.shader: the author's own SPIR-V, built into the same three
    // pipelines the built-in shader has -- triangles, two-sided triangles and
    // lines -- and bound in their place while customOn. Dropped from the
    // emission for a program that loads no shader.
    uint64_t pipeCustomTri = 0, pipeCustomTwo = 0, pipeCustomLine = 0;
    uint64_t shCustom[2] = {};
    // The textured pipelines are built from their own pair: a sampler and a uv
    // the untextured ones cannot supply. Equal to shCustom when the shader came
    // in as Vulkan GLSL and has no translated twin.
    uint64_t shCustomTex[2] = {};
    int customOn = 0;
    // What gfx3d.shader_set writes. A Vulkan shader has no uniform to look up
    // by name, so these go up as push constants after the transform and the
    // shader reads them out of the same block.
    float userPC[16] = {};
// [nexa:vkshader-end]
    uint64_t shVs = 0, shFs = 0, shOvVs = 0, shOvFs = 0;
    uint64_t pool = 0;
    uint64_t vbuf = 0, vmem = 0;
    void* vmap = nullptr;
    uint64_t vcap = 0, vused = 0;
    uint64_t fence = 0, semImg = 0, semDraw = 0;
    uint64_t depthImg = 0, depthMem = 0, depthView = 0;
    uint32_t depthFmt = 0;
    uint32_t colorFmt = 0;
    uint64_t sampler = 0, setLayout = 0, descPool = 0, descSet = 0;
    uint64_t ovImg = 0, ovMem = 0, ovView = 0, ovStage = 0, ovStageMem = 0;
    void* ovMap = nullptr;
    uint64_t ovStageCap = 0;
    int ovW = 0, ovH = 0;
    uint64_t quad = 0, quadMem = 0;
    std::vector<uint64_t> images, views, fbs, ovFbs;
    int framing = 0;
    int swapW = 0, swapH = 0;
    int vsync = 1;
    int dirty = 1;
    uint32_t imageIndex = 0;
    uint32_t qfam = 0;
    uint32_t memCount = 0;
    uint32_t memFlags[32] = {};
    const void* pendOv = nullptr;
    int pendW = 0, pendH = 0;
    uint64_t readBuf = 0, readMem = 0;
    void* readMap = nullptr;
    uint64_t readCap = 0;
    int readW = 0, readH = 0;
    int wantRead = 0;

    using gp_t = void*(__stdcall*)(void*, const char*);
    gp_t GetInstanceProcAddr = nullptr;
    gp_t GetDeviceProcAddr = nullptr;

#define NEXA_VK_FN(name, ...) using name##_t = __VA_ARGS__; name##_t name = nullptr;
    NEXA_VK_FN(EnumerateInstanceVersion, uint32_t(__stdcall*)(uint32_t*))
    NEXA_VK_FN(CreateInstance, int32_t(__stdcall*)(const void*, const void*, void**))
    NEXA_VK_FN(DestroyInstance, void(__stdcall*)(void*, const void*))
    NEXA_VK_FN(EnumeratePhysicalDevices, int32_t(__stdcall*)(void*, uint32_t*, void**))
    NEXA_VK_FN(GetPhysicalDeviceProperties, void(__stdcall*)(void*, void*))
    NEXA_VK_FN(GetPhysicalDeviceQueueFamilyProperties, void(__stdcall*)(void*, uint32_t*, void*))
    NEXA_VK_FN(GetPhysicalDeviceSurfaceSupportKHR, int32_t(__stdcall*)(void*, uint32_t, uint64_t, uint32_t*))
    NEXA_VK_FN(GetPhysicalDeviceSurfaceFormatsKHR, int32_t(__stdcall*)(void*, uint64_t, uint32_t*, void*))
    NEXA_VK_FN(GetPhysicalDeviceSurfaceCapabilitiesKHR, int32_t(__stdcall*)(void*, uint64_t, void*))
    NEXA_VK_FN(GetPhysicalDeviceSurfacePresentModesKHR, int32_t(__stdcall*)(void*, uint64_t, uint32_t*, uint32_t*))
    NEXA_VK_FN(GetPhysicalDeviceMemoryProperties, void(__stdcall*)(void*, void*))
    NEXA_VK_FN(GetPhysicalDeviceFormatProperties, void(__stdcall*)(void*, uint32_t, void*))
    NEXA_VK_FN(EnumerateDeviceExtensionProperties, int32_t(__stdcall*)(void*, const char*, uint32_t*, void*))
    NEXA_VK_FN(CreateWin32SurfaceKHR, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroySurfaceKHR, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateDevice, int32_t(__stdcall*)(void*, const void*, const void*, void**))
    NEXA_VK_FN(DestroyDevice, void(__stdcall*)(void*, const void*))
    NEXA_VK_FN(GetDeviceQueue, void(__stdcall*)(void*, uint32_t, uint32_t, void**))
    NEXA_VK_FN(DeviceWaitIdle, int32_t(__stdcall*)(void*))
    NEXA_VK_FN(CreateSwapchainKHR, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroySwapchainKHR, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(GetSwapchainImagesKHR, int32_t(__stdcall*)(void*, uint64_t, uint32_t*, uint64_t*))
    NEXA_VK_FN(CreateImageView, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyImageView, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateImage, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyImage, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(GetImageMemoryRequirements, void(__stdcall*)(void*, uint64_t, void*))
    NEXA_VK_FN(AllocateMemory, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(FreeMemory, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(BindImageMemory, int32_t(__stdcall*)(void*, uint64_t, uint64_t, uint64_t))
    NEXA_VK_FN(BindBufferMemory, int32_t(__stdcall*)(void*, uint64_t, uint64_t, uint64_t))
    NEXA_VK_FN(CreateRenderPass, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyRenderPass, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateFramebuffer, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyFramebuffer, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateShaderModule, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyShaderModule, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreatePipelineLayout, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyPipelineLayout, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateGraphicsPipelines, int32_t(__stdcall*)(void*, uint64_t, uint32_t, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyPipeline, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateCommandPool, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyCommandPool, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(ResetCommandPool, int32_t(__stdcall*)(void*, uint64_t, uint32_t))
    NEXA_VK_FN(AllocateCommandBuffers, int32_t(__stdcall*)(void*, const void*, void**))
    NEXA_VK_FN(BeginCommandBuffer, int32_t(__stdcall*)(void*, const void*))
    NEXA_VK_FN(EndCommandBuffer, int32_t(__stdcall*)(void*))
    NEXA_VK_FN(CmdBeginRenderPass, void(__stdcall*)(void*, const void*, uint32_t))
    NEXA_VK_FN(CmdEndRenderPass, void(__stdcall*)(void*))
    NEXA_VK_FN(CmdBindPipeline, void(__stdcall*)(void*, uint32_t, uint64_t))
    NEXA_VK_FN(CmdBindVertexBuffers, void(__stdcall*)(void*, uint32_t, uint32_t, const uint64_t*, const uint64_t*))
    NEXA_VK_FN(CmdPushConstants, void(__stdcall*)(void*, uint64_t, uint32_t, uint32_t, uint32_t, const void*))
    NEXA_VK_FN(CmdDraw, void(__stdcall*)(void*, uint32_t, uint32_t, uint32_t, uint32_t))
    NEXA_VK_FN(CmdSetViewport, void(__stdcall*)(void*, uint32_t, uint32_t, const void*))
    NEXA_VK_FN(CmdSetScissor, void(__stdcall*)(void*, uint32_t, uint32_t, const void*))
    NEXA_VK_FN(CmdBindDescriptorSets, void(__stdcall*)(void*, uint32_t, uint64_t, uint32_t, uint32_t, const uint64_t*, uint32_t, const uint32_t*))
    NEXA_VK_FN(CmdPipelineBarrier, void(__stdcall*)(void*, uint32_t, uint32_t, uint32_t, uint32_t, const void*, uint32_t, const void*, uint32_t, const void*))
    NEXA_VK_FN(CmdCopyBufferToImage, void(__stdcall*)(void*, uint64_t, uint64_t, uint32_t, uint32_t, const void*))
    NEXA_VK_FN(CmdCopyImageToBuffer, void(__stdcall*)(void*, uint64_t, uint32_t, uint64_t, uint32_t, const void*))
// [nexa:vktex-begin]
    NEXA_VK_FN(CmdBlitImage, void(__stdcall*)(void*, uint64_t, uint32_t, uint64_t, uint32_t, uint32_t, const void*, uint32_t))
// [nexa:vktex-end]
    NEXA_VK_FN(CreateBuffer, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyBuffer, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(GetBufferMemoryRequirements, void(__stdcall*)(void*, uint64_t, void*))
    NEXA_VK_FN(MapMemory, int32_t(__stdcall*)(void*, uint64_t, uint64_t, uint64_t, uint32_t, void**))
    NEXA_VK_FN(FlushMappedMemoryRanges, int32_t(__stdcall*)(void*, uint32_t, const void*))
    NEXA_VK_FN(UnmapMemory, void(__stdcall*)(void*, uint64_t))
    NEXA_VK_FN(CreateFence, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyFence, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateSemaphore, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroySemaphore, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(WaitForFences, int32_t(__stdcall*)(void*, uint32_t, const uint64_t*, uint32_t, uint64_t))
    NEXA_VK_FN(ResetFences, int32_t(__stdcall*)(void*, uint32_t, const uint64_t*))
    NEXA_VK_FN(QueueSubmit, int32_t(__stdcall*)(void*, uint32_t, const void*, uint64_t))
    NEXA_VK_FN(QueuePresentKHR, int32_t(__stdcall*)(void*, const void*))
    NEXA_VK_FN(AcquireNextImageKHR, int32_t(__stdcall*)(void*, uint64_t, uint64_t, uint64_t, uint64_t, uint32_t*))
    NEXA_VK_FN(CreateSampler, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroySampler, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateDescriptorSetLayout, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyDescriptorSetLayout, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(CreateDescriptorPool, int32_t(__stdcall*)(void*, const void*, const void*, uint64_t*))
    NEXA_VK_FN(DestroyDescriptorPool, void(__stdcall*)(void*, uint64_t, const void*))
    NEXA_VK_FN(AllocateDescriptorSets, int32_t(__stdcall*)(void*, const void*, uint64_t*))
    NEXA_VK_FN(UpdateDescriptorSets, void(__stdcall*)(void*, uint32_t, const void*, uint32_t, const void*))
#undef NEXA_VK_FN
};

inline Dev& dev() {
    static Dev d;
    return d;
}

inline void fail(const char* msg) { last_error() = msg; }

template <class T>
int load_inst(Dev& d, T& fn, const char* name) {
    fn = (T)d.GetInstanceProcAddr(d.instance, name);
    if (!fn) { fail(name); return 0; }
    return 1;
}

template <class T>
int load_dev(Dev& d, T& fn, const char* name) {
    fn = (T)d.GetDeviceProcAddr(d.device, name);
    if (!fn) { fail(name); return 0; }
    return 1;
}

inline int mem_type(Dev& d, uint32_t bits, uint32_t want) {
    for (uint32_t i = 0; i < d.memCount; ++i) {
        if ((bits & (1u << i)) && (d.memFlags[i] & want) == want) return (int)i;
    }
    return -1;
}

struct MemReq { uint64_t size; uint64_t alignment; uint32_t bits; };

inline int buffer_alloc(Dev& d, uint64_t size, uint32_t usage, uint64_t* buf, uint64_t* mem, void** mapped) {
    struct Buf {
        uint32_t sType; const void* pNext; uint32_t flags; uint64_t size;
        uint32_t usage, sharing, qcount; const void* q;
    } info{};
    info.sType = 12;
    info.size = size;
    info.usage = usage;
    if (d.CreateBuffer(d.device, &info, nullptr, buf) != 0 || !*buf) return 0;
    MemReq req{};
    d.GetBufferMemoryRequirements(d.device, *buf, &req);
    int mt = mem_type(d, req.bits, 1u | 2u | 4u);
    if (mt < 0) mt = mem_type(d, req.bits, 2u | 4u);
    if (mt < 0) return 0;
    struct AI { uint32_t sType; const void* pNext; uint64_t size; uint32_t index; } ai{};
    ai.sType = 5;
    ai.size = req.size;
    ai.index = (uint32_t)mt;
    if (d.AllocateMemory(d.device, &ai, nullptr, mem) != 0 || !*mem) return 0;
    if (d.BindBufferMemory(d.device, *buf, *mem, 0) != 0) return 0;
    if (mapped && d.MapMemory(d.device, *mem, 0, req.size, 0, mapped) != 0) return 0;
    return 1;
}

inline void shutdown();

inline int shader_mod(Dev& d, const uint32_t* words, size_t nwords, uint64_t* out) {
    if (!words) return 0;
    struct Info { uint32_t sType; const void* pNext; uint32_t flags; uint64_t codeSize; const uint32_t* code; } info{};
    info.sType = 16;
    info.codeSize = nwords * 4;
    info.code = words;
    return d.CreateShaderModule(d.device, &info, nullptr, out) == 0 && *out;
}

inline int make_pipe(Dev& d, uint64_t vs, uint64_t fs, uint32_t topology, uint32_t cull,
                     int depth, int blend, uint64_t pass, uint32_t stride, int overlay, uint64_t layout, uint64_t* out) {
    struct Stage { uint32_t sType; const void* pNext; uint32_t flags; uint32_t stage; uint64_t module; const char* name; const void* spec; };
    Stage stages[2] = {};
    stages[0].sType = 18; stages[0].stage = 1; stages[0].module = vs; stages[0].name = "main";
    stages[1].sType = 18; stages[1].stage = 0x10; stages[1].module = fs; stages[1].name = "main";

    struct Bind { uint32_t binding, stride, rate; };
    struct Attr { uint32_t location, binding, format, offset; };
    Bind bind{ 0, stride, 0 };
    Attr attr[2];
    attr[0] = { 0, 0, 106, 0 };
    attr[1] = { 1, 0, overlay ? 103u : 106u, overlay ? 8u : 12u };

    struct VI { uint32_t sType; const void* pNext; uint32_t flags; uint32_t bc; const Bind* b; uint32_t ac; const Attr* a; } vi{};
    vi.sType = 19; vi.bc = 1; vi.b = &bind; vi.ac = 2; vi.a = attr;

    struct IA { uint32_t sType; const void* pNext; uint32_t flags; uint32_t topo; uint32_t restart; } ia{};
    ia.sType = 20; ia.topo = topology;

    struct VP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t vc; const void* v; uint32_t sc; const void* s; } vp{};
    vp.sType = 22; vp.vc = 1; vp.sc = 1;

    struct RS { uint32_t sType; const void* pNext; uint32_t flags; uint32_t depthClamp; uint32_t discard; uint32_t poly; uint32_t cull; uint32_t front; uint32_t biasEn; float bconst, bclamp, bslope, lineWidth; } rs{};
    rs.sType = 23; rs.cull = cull; rs.lineWidth = 1.0f;

    struct MS { uint32_t sType; const void* pNext; uint32_t flags; uint32_t samples; uint32_t sampleShading; float minSample; const void* mask; uint32_t a2c; uint32_t a2o; } ms{};
    ms.sType = 24; ms.samples = 1;

    struct St { uint32_t failOp, passOp, depthFailOp, compareOp, compareMask, writeMask, reference; };
    struct DS { uint32_t sType; const void* pNext; uint32_t flags; uint32_t test; uint32_t write; uint32_t cmp; uint32_t bounds; uint32_t stencil; St front; St back; float minB, maxB; } ds{};
    ds.sType = 25; ds.test = depth ? 1u : 0u; ds.write = depth ? 1u : 0u; ds.cmp = 1; ds.maxB = 1.0f;

    struct BA { uint32_t en, srcC, dstC, opC, srcA, dstA, opA, mask; } ba{};
    ba.en = blend ? 1u : 0u; ba.srcC = 6; ba.dstC = 7; ba.srcA = 6; ba.dstA = 7; ba.mask = 0xF;
// [nexa:vkglint-begin]
    // blend 2: added on top (ONE, ONE) of what is already there, at the same depth
    // and without writing it -- gfx3d.glint's highlight over a textured shape.
    if (blend == 2) {
        ba.srcC = 1; ba.dstC = 1; ba.srcA = 0; ba.dstA = 1;
        ds.write = 0; ds.cmp = 3;
    }
// [nexa:vkglint-end]

    struct CB { uint32_t sType; const void* pNext; uint32_t flags; uint32_t logicEn; uint32_t logicOp; uint32_t ac; const BA* a; float c[4]; } cb{};
    cb.sType = 26; cb.ac = 1; cb.a = &ba;

    uint32_t dyns[2] = { 0, 1 };
    struct DY { uint32_t sType; const void* pNext; uint32_t flags; uint32_t n; const uint32_t* p; } dy{};
    dy.sType = 27; dy.n = 2; dy.p = dyns;

    struct GP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t stageCount; const Stage* stages; const VI* vi; const IA* ia; const void* tess; const VP* vp; const RS* rs; const MS* ms; const DS* ds; const CB* cb; const DY* dy; uint64_t layout; uint64_t pass; uint32_t subpass; uint64_t base; int32_t baseIndex; } gp{};
    gp.sType = 28; gp.stageCount = 2; gp.stages = stages; gp.vi = &vi; gp.ia = &ia; gp.vp = &vp; gp.rs = &rs; gp.ms = &ms; gp.ds = &ds; gp.cb = &cb; gp.dy = &dy; gp.layout = layout; gp.pass = pass;
    return d.CreateGraphicsPipelines(d.device, 0, 1, &gp, nullptr, out) == 0 && *out;
}

inline void destroy_swapchain(Dev& d) {
    if (!d.device) return;
    for (uint64_t fb : d.fbs) if (fb && d.DestroyFramebuffer) d.DestroyFramebuffer(d.device, fb, nullptr);
    for (uint64_t fb : d.ovFbs) if (fb && d.DestroyFramebuffer) d.DestroyFramebuffer(d.device, fb, nullptr);
    d.fbs.clear();
    d.ovFbs.clear();
    for (uint64_t v : d.views) if (v && d.DestroyImageView) d.DestroyImageView(d.device, v, nullptr);
    d.views.clear();
    d.images.clear();
    if (d.depthView && d.DestroyImageView) d.DestroyImageView(d.device, d.depthView, nullptr);
    d.depthView = 0;
    if (d.depthImg && d.DestroyImage) d.DestroyImage(d.device, d.depthImg, nullptr);
    d.depthImg = 0;
    if (d.depthMem && d.FreeMemory) d.FreeMemory(d.device, d.depthMem, nullptr);
    d.depthMem = 0;
    if (d.swapchain && d.DestroySwapchainKHR) d.DestroySwapchainKHR(d.device, d.swapchain, nullptr);
    d.swapchain = 0;
    d.swapW = d.swapH = 0;
}

inline int image_mem(Dev& d, uint64_t image, uint32_t want, uint64_t* mem) {
    MemReq req{};
    d.GetImageMemoryRequirements(d.device, image, &req);
    int mt = mem_type(d, req.bits, want);
    if (mt < 0) mt = mem_type(d, req.bits, 0);
    if (mt < 0) return 0;
    struct AI { uint32_t sType; const void* pNext; uint64_t size; uint32_t index; } ai{};
    ai.sType = 5; ai.size = req.size; ai.index = (uint32_t)mt;
    return d.AllocateMemory(d.device, &ai, nullptr, mem) == 0 && *mem && d.BindImageMemory(d.device, image, *mem, 0) == 0;
}

inline int make_depth(Dev& d, uint32_t w, uint32_t h) {
    uint32_t fmts[3] = { 126, 129, 124 };
    d.depthFmt = 0;
    for (uint32_t f : fmts) {
        uint32_t props[4] = {};
        d.GetPhysicalDeviceFormatProperties(d.phys, f, props);
        if (props[1] & 0x200u) { d.depthFmt = f; break; }
    }
    if (!d.depthFmt) return 0;
    struct Img { uint32_t sType; const void* pNext; uint32_t flags; uint32_t type; uint32_t format; uint32_t ew, eh, ed; uint32_t mips, layers, samples, tiling, usage, sharing, qcount; const void* q; uint32_t initial; } img{};
    img.sType = 14; img.type = 1; img.format = d.depthFmt; img.ew = w; img.eh = h; img.ed = 1; img.mips = 1; img.layers = 1; img.samples = 1; img.usage = 0x20;
    if (d.CreateImage(d.device, &img, nullptr, &d.depthImg) != 0) return 0;
    if (!image_mem(d, d.depthImg, 1u, &d.depthMem)) return 0;
    struct Comp { uint32_t r, g, b, a; };
    struct Range { uint32_t aspect, baseMip, levels, baseLayer, layers; };
    struct View { uint32_t sType; const void* pNext; uint32_t flags; uint64_t image; uint32_t type; uint32_t format; Comp c; Range range; } view{};
    view.sType = 15; view.image = d.depthImg; view.type = 1; view.format = d.depthFmt; view.range.aspect = 2; view.range.levels = 1; view.range.layers = 1;
    return d.CreateImageView(d.device, &view, nullptr, &d.depthView) == 0;
}

inline int make_view(Dev& d, uint64_t image, uint32_t format, uint32_t aspect, uint64_t* out, uint32_t levels = 1) {
    struct Comp { uint32_t r, g, b, a; };
    struct Range { uint32_t aspect, baseMip, levels, baseLayer, layers; };
    struct View { uint32_t sType; const void* pNext; uint32_t flags; uint64_t image; uint32_t type; uint32_t format; Comp c; Range range; } view{};
    view.sType = 15; view.image = image; view.type = 1; view.format = format; view.range.aspect = aspect; view.range.levels = levels; view.range.layers = 1;
    return d.CreateImageView(d.device, &view, nullptr, out) == 0;
}

inline void scene_drop_swapchain(Dev&);
inline void scene_swapchain(Dev&);

inline int rebuild_swapchain(Dev& d, int wantW, int wantH) {
    if (d.device && d.DeviceWaitIdle) d.DeviceWaitIdle(d.device);
    scene_drop_swapchain(d);
    destroy_swapchain(d);

    struct Ext { uint32_t w, h; };
    struct Caps {
        uint32_t minImageCount, maxImageCount;
        Ext currentExtent, minImageExtent, maxImageExtent;
        uint32_t maxImageArrayLayers, supportedTransforms, currentTransform, supportedCompositeAlpha, supportedUsageFlags;
    } caps{};
    if (d.GetPhysicalDeviceSurfaceCapabilitiesKHR(d.phys, d.surface, &caps) != 0) return 0;
    uint32_t w = caps.currentExtent.w;
    uint32_t h = caps.currentExtent.h;
    if (w == 0xFFFFFFFFu) {
        w = (uint32_t)wantW;
        h = (uint32_t)wantH;
        if (w < caps.minImageExtent.w) w = caps.minImageExtent.w;
        if (h < caps.minImageExtent.h) h = caps.minImageExtent.h;
        if (w > caps.maxImageExtent.w) w = caps.maxImageExtent.w;
        if (h > caps.maxImageExtent.h) h = caps.maxImageExtent.h;
    }
    if (w == 0 || h == 0) return 0;

    uint32_t fc = 0;
    d.GetPhysicalDeviceSurfaceFormatsKHR(d.phys, d.surface, &fc, nullptr);
    if (!fc) return 0;
    std::vector<uint32_t> formats((size_t)fc * 2);
    if (d.GetPhysicalDeviceSurfaceFormatsKHR(d.phys, d.surface, &fc, formats.data()) != 0) return 0;
    uint32_t fmt = formats[0];
    for (uint32_t i = 0; i < fc; ++i) if (formats[i * 2] == 44) { fmt = 44; break; }
    d.colorFmt = fmt;

    uint32_t mc = 0;
    d.GetPhysicalDeviceSurfacePresentModesKHR(d.phys, d.surface, &mc, nullptr);
    std::vector<uint32_t> modes(mc ? mc : 1);
    if (mc) d.GetPhysicalDeviceSurfacePresentModesKHR(d.phys, d.surface, &mc, modes.data());
    uint32_t mode = 2;
    if (!d.vsync) {
        for (uint32_t m : modes) if (m == 0) { mode = 0; break; }
    }

    uint32_t count = caps.minImageCount < 2 ? 2 : caps.minImageCount;
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    uint32_t alpha = 1;
    if ((caps.supportedCompositeAlpha & 1u) == 0) {
        if (caps.supportedCompositeAlpha & 2u) alpha = 2;
        else if (caps.supportedCompositeAlpha & 4u) alpha = 4;
        else alpha = 8;
    }

    struct Sci {
        uint32_t sType; const void* pNext; uint32_t flags; uint64_t surface; uint32_t minCount; uint32_t format; uint32_t space;
        Ext extent; uint32_t layers, usage, sharing, qcount; const void* qidx; uint32_t pre, composite, present, clipped; uint64_t old;
    } sci{};
    sci.sType = 1000001000; sci.surface = d.surface; sci.minCount = count; sci.format = fmt; sci.extent = { w, h };
    sci.layers = 1; sci.usage = 0x10 | 0x1; sci.pre = caps.currentTransform ? caps.currentTransform : 1; sci.composite = alpha; sci.present = mode; sci.clipped = 1;
    if (d.CreateSwapchainKHR(d.device, &sci, nullptr, &d.swapchain) != 0) return 0;

    uint32_t ic = 0;
    d.GetSwapchainImagesKHR(d.device, d.swapchain, &ic, nullptr);
    d.images.resize(ic);
    if (!ic || d.GetSwapchainImagesKHR(d.device, d.swapchain, &ic, d.images.data()) != 0) return 0;
    d.views.resize(ic);
    for (uint32_t i = 0; i < ic; ++i) if (!make_view(d, d.images[i], fmt, 1, &d.views[i])) return 0;
    if (!make_depth(d, w, h)) return 0;

    struct Att { uint32_t flags, format, samples, load, store, sload, sstore, initial, final; };
    Att atts[2] = {};
    atts[0].format = fmt; atts[0].samples = 1; atts[0].load = 1; atts[0].final = 1000001002;
    atts[1].format = d.depthFmt; atts[1].samples = 1; atts[1].load = 1; atts[1].final = 3;
    struct Ref { uint32_t attachment, layout; };
    Ref color{ 0, 2 };
    Ref depth{ 1, 3 };
    struct Sub { uint32_t flags, bind, inCount; const void* in; uint32_t colorCount; const Ref* colors; const void* resolve; const Ref* depth; uint32_t preserve; const void* p; } sub{};
    sub.bind = 0; sub.colorCount = 1; sub.colors = &color; sub.depth = &depth;
    struct Dep { uint32_t src, dst, srcStage, dstStage, srcAccess, dstAccess, flags; } dep{};
    dep.src = ~0u; dep.dst = 0; dep.srcStage = 0x400 | 0x100; dep.dstStage = 0x400 | 0x100; dep.dstAccess = 0x100 | 0x400;
    struct RP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t ac; const Att* a; uint32_t sc; const Sub* s; uint32_t dc; const Dep* d; } rp{};
    rp.sType = 38; rp.ac = 2; rp.a = atts; rp.sc = 1; rp.s = &sub; rp.dc = 1; rp.d = &dep;
    if (d.pass) { d.DestroyRenderPass(d.device, d.pass, nullptr); d.pass = 0; }
    if (d.CreateRenderPass(d.device, &rp, nullptr, &d.pass) != 0) return 0;

    Att oat{};
    oat.format = fmt; oat.samples = 1; oat.load = 0; oat.store = 0; oat.sload = 2; oat.sstore = 1; oat.initial = 1000001002; oat.final = 1000001002;
    Ref oc{ 0, 2 };
    struct Sub2 { uint32_t flags, bind, inCount; const void* in; uint32_t colorCount; const Ref* colors; const void* resolve; const void* depth; uint32_t preserve; const void* p; } sub2{};
    sub2.colorCount = 1; sub2.colors = &oc;
    struct RP2 { uint32_t sType; const void* pNext; uint32_t flags; uint32_t ac; const Att* a; uint32_t sc; const Sub2* s; uint32_t dc; const void* d; } rp2{};
    rp2.sType = 38; rp2.ac = 1; rp2.a = &oat; rp2.sc = 1; rp2.s = &sub2;
    if (d.passOv) { d.DestroyRenderPass(d.device, d.passOv, nullptr); d.passOv = 0; }
    if (d.CreateRenderPass(d.device, &rp2, nullptr, &d.passOv) != 0) return 0;

    if (d.pipeTri) { d.DestroyPipeline(d.device, d.pipeTri, nullptr); d.pipeTri = 0; }
    if (d.pipeTwo) { d.DestroyPipeline(d.device, d.pipeTwo, nullptr); d.pipeTwo = 0; }
    if (d.pipeLine) { d.DestroyPipeline(d.device, d.pipeLine, nullptr); d.pipeLine = 0; }
    if (d.pipeOv) { d.DestroyPipeline(d.device, d.pipeOv, nullptr); d.pipeOv = 0; }
    if (!make_pipe(d, d.shVs, d.shFs, 3, 2, 1, 0, d.pass, 24, 0, d.layout, &d.pipeTri)) return 0;
    if (!make_pipe(d, d.shVs, d.shFs, 3, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeTwo)) return 0;
    if (!make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeLine)) return 0;
    if (!make_pipe(d, d.shOvVs, d.shOvFs, 3, 0, 0, 1, d.passOv, 16, 1, d.layoutOv, &d.pipeOv)) return 0;
// [nexa:vkglint-begin]
    if (d.pipeAddTri) { d.DestroyPipeline(d.device, d.pipeAddTri, nullptr); d.pipeAddTri = 0; }
    if (d.pipeAddTwo) { d.DestroyPipeline(d.device, d.pipeAddTwo, nullptr); d.pipeAddTwo = 0; }
    if (!make_pipe(d, d.shVs, d.shFs, 3, 2, 1, 2, d.pass, 24, 0, d.layout, &d.pipeAddTri)) return 0;
    if (!make_pipe(d, d.shVs, d.shFs, 3, 0, 1, 2, d.pass, 24, 0, d.layout, &d.pipeAddTwo)) return 0;
// [nexa:vkglint-end]
// [nexa:vkshader-begin]
    // A custom shader's pipelines belong to the render pass as much as the
    // built-in ones do, so a resize rebuilds them alongside.
    if (d.shCustom[0] && d.shCustom[1]) {
        if (d.pipeCustomTri) { d.DestroyPipeline(d.device, d.pipeCustomTri, nullptr); d.pipeCustomTri = 0; }
        if (d.pipeCustomTwo) { d.DestroyPipeline(d.device, d.pipeCustomTwo, nullptr); d.pipeCustomTwo = 0; }
        if (d.pipeCustomLine) { d.DestroyPipeline(d.device, d.pipeCustomLine, nullptr); d.pipeCustomLine = 0; }
        if (!make_pipe(d, d.shCustom[0], d.shCustom[1], 3, 2, 1, 0, d.pass, 24, 0, d.layout, &d.pipeCustomTri) ||
            !make_pipe(d, d.shCustom[0], d.shCustom[1], 3, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeCustomTwo) ||
            !make_pipe(d, d.shCustom[0], d.shCustom[1], 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeCustomLine)) {
            return 0;
        }
        // scene_swapchain rebuilds the textured pair on its own, since those
        // pipelines belong to the swapchain it owns.
    }
// [nexa:vkshader-end]

    d.fbs.resize(ic);
    d.ovFbs.resize(ic);
    for (uint32_t i = 0; i < ic; ++i) {
        uint64_t att[2] = { d.views[i], d.depthView };
        struct FB { uint32_t sType; const void* pNext; uint32_t flags; uint64_t pass; uint32_t n; const uint64_t* a; uint32_t w, h, layers; } fb{};
        fb.sType = 37; fb.pass = d.pass; fb.n = 2; fb.a = att; fb.w = w; fb.h = h; fb.layers = 1;
        if (d.CreateFramebuffer(d.device, &fb, nullptr, &d.fbs[i]) != 0) return 0;
        struct FB2 { uint32_t sType; const void* pNext; uint32_t flags; uint64_t pass; uint32_t n; const uint64_t* a; uint32_t w, h, layers; } fb2{};
        fb2.sType = 37; fb2.pass = d.passOv; fb2.n = 1; fb2.a = &d.views[i]; fb2.w = w; fb2.h = h; fb2.layers = 1;
        if (d.CreateFramebuffer(d.device, &fb2, nullptr, &d.ovFbs[i]) != 0) return 0;
    }
    d.swapW = (int)w;
    d.swapH = (int)h;
    d.dirty = 0;
    scene_swapchain(d);
    return 1;
}

inline void set_viewport(Dev& d) {
    struct Vp { float x, y, w, h, mind, maxd; } vp{};
    vp.y = (float)d.swapH;
    vp.w = (float)d.swapW;
    vp.h = -(float)d.swapH;
    vp.maxd = 1.0f;
    d.CmdSetViewport(d.cmd, 0, 1, &vp);
    struct Sc { int32_t x, y; uint32_t w, h; } sc{};
    sc.w = (uint32_t)d.swapW;
    sc.h = (uint32_t)d.swapH;
    d.CmdSetScissor(d.cmd, 0, 1, &sc);
}

inline int ensure_overlay(Dev& d, int w, int h) {
    if (w < 1 || h < 1) return 0;
    uint64_t bytes = (uint64_t)w * (uint64_t)h * 4;
    if (d.ovW == w && d.ovH == h && d.ovImg && d.ovStageCap >= bytes) return 1;
    if (d.ovView && d.DestroyImageView) d.DestroyImageView(d.device, d.ovView, nullptr);
    d.ovView = 0;
    if (d.ovImg && d.DestroyImage) d.DestroyImage(d.device, d.ovImg, nullptr);
    d.ovImg = 0;
    if (d.ovMem && d.FreeMemory) d.FreeMemory(d.device, d.ovMem, nullptr);
    d.ovMem = 0;
    if (d.ovMap && d.UnmapMemory) d.UnmapMemory(d.device, d.ovStageMem);
    d.ovMap = nullptr;
    if (d.ovStage && d.DestroyBuffer) d.DestroyBuffer(d.device, d.ovStage, nullptr);
    d.ovStage = 0;
    if (d.ovStageMem && d.FreeMemory) d.FreeMemory(d.device, d.ovStageMem, nullptr);
    d.ovStageMem = 0;
    d.ovW = d.ovH = 0;

    struct Img { uint32_t sType; const void* pNext; uint32_t flags; uint32_t type; uint32_t format; uint32_t ew, eh, ed; uint32_t mips, layers, samples, tiling, usage, sharing, qcount; const void* q; uint32_t initial; } img{};
    img.sType = 14; img.type = 1; img.format = 44; img.ew = (uint32_t)w; img.eh = (uint32_t)h; img.ed = 1; img.mips = 1; img.layers = 1; img.samples = 1; img.usage = 0x2 | 0x4;
    if (d.CreateImage(d.device, &img, nullptr, &d.ovImg) != 0) return 0;
    if (!image_mem(d, d.ovImg, 1u, &d.ovMem)) return 0;
    if (!make_view(d, d.ovImg, 44, 1, &d.ovView)) return 0;
    if (!buffer_alloc(d, bytes, 0x01, &d.ovStage, &d.ovStageMem, &d.ovMap)) return 0;
    d.ovStageCap = bytes;
    d.ovW = w;
    d.ovH = h;

    struct II { uint64_t sampler, view; uint32_t layout; };
    struct Wr { uint32_t sType; const void* pNext; uint64_t set; uint32_t binding, element, count, type; const II* image; const void* buf; const void* texel; } wr{};
    II ii{ d.sampler, d.ovView, 5 };
    wr.sType = 35; wr.set = d.descSet; wr.count = 1; wr.type = 1; wr.image = &ii;
    d.UpdateDescriptorSets(d.device, 1, &wr, 0, nullptr);
    return 1;
}

inline void draw_overlay(Dev& d, const void* bgra, int w, int h) {
    if (!bgra || w < 1 || h < 1 || !d.cmd) return;
    if (!ensure_overlay(d, w, h)) return;
    uint64_t bytes = (uint64_t)w * (uint64_t)h * 4;
    std::memcpy(d.ovMap, bgra, (size_t)bytes);

    struct Range { uint32_t aspect, mip, levels, layer, layers; };
    struct Barr { uint32_t sType; const void* pNext; uint32_t srcA, dstA, oldL, newL, srcQ, dstQ; uint64_t image; Range range; };
    Barr b{};
    b.sType = 45; b.oldL = 0; b.newL = 7; b.srcQ = ~0u; b.dstQ = ~0u; b.image = d.ovImg; b.dstA = 0x1000; b.range = { 1, 0, 1, 0, 1 };
    d.CmdPipelineBarrier(d.cmd, 0x1, 0x1000, 0, 0, nullptr, 0, nullptr, 1, &b);

    struct Subr { uint32_t aspect, mip, layer, count; };
    struct Copy { uint64_t off; uint32_t row, height; Subr sub; int32_t x, y, z; uint32_t w, h, d; } copy{};
    copy.sub = { 1, 0, 0, 1 }; copy.w = (uint32_t)w; copy.h = (uint32_t)h; copy.d = 1;
    d.CmdCopyBufferToImage(d.cmd, d.ovStage, d.ovImg, 7, 1, &copy);

    b.srcA = 0x1000; b.dstA = 0x20; b.oldL = 7; b.newL = 5;
    d.CmdPipelineBarrier(d.cmd, 0x1000, 0x80, 0, 0, nullptr, 0, nullptr, 1, &b);

    struct Clear { float c[4]; };
    struct Off { int32_t x, y; };
    struct Ext { uint32_t w, h; };
    struct Area { Off o; Ext e; };
    struct Begin { uint32_t sType; const void* pNext; uint64_t pass, fb; Area area; uint32_t cc; const Clear* c; } begin{};
    begin.sType = 43; begin.pass = d.passOv; begin.fb = d.ovFbs[d.imageIndex];
    begin.area.e = { (uint32_t)d.swapW, (uint32_t)d.swapH };
    d.CmdBeginRenderPass(d.cmd, &begin, 0);
    set_viewport(d);
    d.CmdBindPipeline(d.cmd, 0, d.pipeOv);
    d.CmdBindDescriptorSets(d.cmd, 0, d.layoutOv, 0, 1, &d.descSet, 0, nullptr);
    uint64_t off = 0;
    d.CmdBindVertexBuffers(d.cmd, 0, 1, &d.quad, &off);
    d.CmdDraw(d.cmd, 6, 1, 0, 0);
    d.CmdEndRenderPass(d.cmd);
}

// The renderer's six shaders, compiled from include/vk14 and packed by
// tools/pack_vk14_spv.py: debug names out, the words split into byte planes,
// DEFLATEd. 1135 words of SPIR-V in 1098 bytes; a program that loads no
// texture has the stream without the textured pair instead, 451 bytes. Edit
// the GLSL and repack; this file is written, not edited. Needs
// __nexa_inflate (InflateRuntime.hpp), which NexaC writes ahead of the
// renderer.
static const unsigned char kSpvZ[] =
// [nexa:vktex-begin]
"\xed\x96\xdd\x72\xda\x46\x14\xc7\xcf\x6a\xa5\x5d\x56\x8b\xbe\x10\x42\x60\x40\x2c\xc6\x9f\x01\xfc\x05\xc6\xd8\xaa\xe4\x70\x05\x17\x99\xa9\x3d\xbd\xc8\x75\x67\x7a"
"\xd3\x0b\xf7\xa6\x7d\x80\xf4\xc2\x0f\x90\xb7\xe9\xf4\xbd\x3a\xa1\x99\x66\xa6\x07\x02\xa9\xc1\x38\x76\xa6\x89\x1b\xcf\x74\x67\x56\x2b\xed\x8a\xf3\x3f\xff\xdf\x59"
"\x49\x50\x80\x2a\x78\xe0\x11\x1b\x88\x03\xc1\x15\xb8\x5e\xce\x1f\xba\x11\x0c\xbd\x88\x0c\x7d\x1c\x73\x12\x86\x5c\x1b\x71\x30\xb0\x73\x17\x0f\x0d\xf0\x49\x5d\x23"
"\x05\xaa\x42\x9d\xd2\xd0\xa0\x7a\x91\x19\x7a\xc4\x99\xca\x10\x5d\x09\x6a\x28\x93\xea\x4a\x0a\x1e\x64\x15\x34\xb3\x16\x34\xa9\x0d\xca\x11\x2c\xce\xb8\x24\xce\x78"
"\x24\x16\x39\x1a\x9b\x3e\x8d\x65\x5e\xf4\x48\x00\xda\xb8\x90\xe8\xa1\x7b\x61\x14\x43\x7b\xe0\x94\xf2\x56\xc2\xd6\x4a\xaf\x8d\xf2\x5a\x31\xcd\x95\x13\xbd\xe2\xa5"
"\x7e\xe5\x5d\x9f\x02\x38\xb3\x44\x75\x79\x05\xc2\x74\x25\x1f\x0a\xcc\xd0\x8c\x6e\x25\xd4\xa4\x0c\x14\xc7\x6c\x32\xd4\x88\xb9\x40\x55\x93\xf6\x88\x44\xa5\x6c\xa2"
"\x5b\xe2\xc2\xb0\x2d\x96\x9a\xf6\x34\x68\x7e\xee\xde\xb9\x02\x99\xb5\xec\xa1\xc4\x98\x59\x74\x6f\xe3\x68\xc9\x9b\xb1\xb5\x79\xec\x26\xe5\x70\xd3\x6d\x9c\x91\xa8"
"\x91\x45\x67\x16\x3a\xb3\x51\xcb\x41\x2d\x37\xd1\x3d\x99\xe8\xb9\xec\x85\xe1\x7b\x8c\xa7\x96\x9f\xda\xb9\xa9\xa6\x3f\x37\x62\x4f\x34\x5d\x9b\xcf\x44\x51\x70\x1d"
"\x7b\xfd\x96\x68\x89\x51\x02\x00\x04\xca\x13\xcc\xc0\x95\x40\x71\x13\xcd\x09\x14\x36\xb3\x34\xce\x58\xd0\xc3\x90\xda\xd8\x49\x74\x57\x26\xdc\xb3\x5e\x1a\x39\xcf"
"\x4d\xb3\x53\x41\xf9\x0d\x0a\x4a\x32\xdc\xdb\x83\xa9\x55\xfd\x0a\x82\xbd\x4e\xb7\x7f\x36\x94\xda\x48\x62\x69\xe5\xa4\xb4\x12\x4b\x3b\x0c\x30\x89\x96\x36\x6a\x81"
"\x84\x51\x0b\x7f\x33\x6a\x69\x92\x8e\x5a\x54\xea\xc3\x0e\x2e\x75\x11\x4c\x1f\xfb\x59\xa4\xf9\x5a\x9d\x6a\x05\xa6\x42\xce\x10\x34\xe7\x45\x93\xeb\x91\x34\x55\x56"
"\xc8\x38\x6b\x89\xc0\x56\xa4\x69\x3b\xa0\x5c\x61\x86\x3e\xa3\x2a\x4f\xfc\x38\x1f\x90\x26\x0b\x21\xa8\xe2\xce\xa8\x46\x9a\xaa\x71\xd6\x64\xeb\x78\xbe\x41\x9b\xd5"
"\x67\xa4\xd2\x64\xcf\xa2\x16\xce\x35\x55\x9b\xb6\xe2\xf6\x1e\x55\x07\x94\xab\x23\xea\xc7\x47\x1d\x1a\xe7\xbb\x24\xec\x31\x4d\x9d\xd0\x5e\x7c\xd2\xa7\xea\x94\xf4"
"\xe2\xd3\x33\xd2\xd3\x74\xa0\x63\x23\xce\x08\x3e\x70\x3d\xcb\x49\xcc\x9c\x97\xf8\x85\xe0\x92\x15\x0b\x70\xc9\x4a\x05\x72\xc9\xd6\x0a\xda\x05\x2f\x17\x4b\x6b\xe1"
"\x6b\x5e\xc9\x95\x53\x51\x19\xd4\x94\x88\x12\x56\x57\xd7\xac\x51\x5f\x1f\xd4\x36\xc5\x46\xc2\xb6\x36\xaf\xd9\xf6\xd6\xfa\xaf\x6c\xa7\xb1\x3d\xa8\xed\x8a\x28\xdd"
"\xdd\x49\xf8\xbe\x18\x1c\x1c\xee\x39\xe9\xe1\x7e\xe2\x1f\x77\xd3\xce\x71\xd2\x8b\xcf\xd2\x7e\x3c\x45\x7b\xba\x80\x56\x47\xb4\x5e\xeb\xd0\xd5\xf9\xa4\x8c\xd3\x72"
"\x4e\x9e\xa4\x40\x1b\x05\xd0\x78\x3e\x6c\x21\xc2\x43\xdc\xaf\x4b\xe8\x4a\x26\x9b\x95\x77\xc2\x0f\x26\xfc\x20\x74\xd0\xa9\x4b\x9c\xd8\xf5\x48\x3e\x1f\x05\x4c\x15"
"\x44\x10\x17\x42\x11\x14\x11\x6c\xb1\x04\x6a\x4d\x20\xbc\x2a\x04\x75\x84\x59\x5f\xa7\xaa\x81\x7b\x03\x77\x66\xdc\x6c\xd1\xb0\x8d\xc0\x0f\x48\x3b\x3e\x38\x44\xe0"
"\x5d\xb8\x81\x28\x91\xb6\x95\x38\x39\xef\x25\xf7\xed\x5c\x2a\xfc\xc1\x5a\x39\x2c\x25\xac\x52\xfe\x3d\x1f\x55\xaa\x6f\x14\xbc\x8d\x6a\x6a\x5c\x1b\x34\x36\xc4\x7a"
"\xc2\x36\x37\x7e\xcb\x6f\x6d\x56\xff\x54\x63\xf5\x47\x7e\x3b\x32\xb6\x6a\x6f\x76\xe1\xed\xf6\xce\xee\x78\xe7\xaf\xf1\x6e\xc2\xf7\xc4\xb7\xed\x7d\xf4\x4e\xb4\xa4"
"\x7d\x74\x78\xdd\xee\xec\x1f\x5d\xb2\xe3\x0e\x62\xef\x75\x10\xfb\x49\x07\xb1\xf7\x8f\x7b\x27\xdd\xb4\xd5\x7f\xd7\xd7\x60\xa1\x7d\x0f\x5f\x6f\xd3\xbe\x44\xa2\xda"
"\x7f\xe0\xfe\xd1\x35\x3f\x08\xbe\xf8\xb9\xfb\x04\x0a\xfd\x94\xda\xff\x68\x3f\xa9\x35\xc8\x94\x99\x06\xf8\xc9\x15\x00\x3f\x4e\x27\xf5\xa5\x4e\xdf\x0f\x06\xcc\x0f"
"\xd3\xdb\xe9\xca\x9b\xee\xe8\xaf\xee\x5a\x9b\xc5\x5b\x8c\xff\xe1\x8a\x7e\x88\x4d\xc8\x2c\x55\x3c\xe7\xef\x13\xbd\xa1\xb8\x22\xa1\x57\xf7\x29\x2d\x05\xbd\xd3\xfd"
"\x2a\xb3\x1f\x73\xb4\xa4\x35\xe9\x0c\x66\x82\xf7\x1a\xb9\x4b\x54\xcc\x0b\x46\x1f\x2c\x7a\xd3\x64\x66\xb2\xc0\xe0\xbb\x5f\x8e\x27\x33\x72\x6e\x75\x45\x69\x67\xb8"
"\xff\x99\x58\x5c\xba\x0f\xcc\xc7\x77\xc1\x83\xd8\xb1\x95\x55\x78\x20\xed\x85\x44\x97\xf2\xe7\xef\x2d\xcf\xb9\x2c\xee\xb4\x15\x57\xc6\x32\x20\xba\xe0\x71\x25\xda"
"\xcc\x0c\xed\x6d\x2c\x0b\x99\x7d\x6a\x79\xb5\x07\x82\xbd\x13\xf8\xd2\xde\xd0\xef\xe4\x40\xe7\x82\x8b\xd3\x93\x57\x04\x5f\x48\x51\xc3\x3f\x34\xd3\x93\xcc\x2c\xf5"
"\x15\xf0\x6e\x62\x9f\xe2\xe2\x8b\x6f\x9f\x9f\xbe\xd4\x6b\xed\xfc\xdf\x87\xe0\x9f\x96\xe8\xf9\x97\x08\xfa\x59\x1c\xf1\x47\x21\xbe\x4a\xf0\xc5\x0f\x07\x8f\x28\xfb"
"\x70\x76\xe7\x4f\xf6\x73\xfd\x15\xa0\x3d\x7f\x9c\xc7\xef\xb3\xb4\xbf\x01"
// [nexa:vktex-end]
// [nexa:novktex-begin]
"\xcd\x92\xbd\x6e\xdb\x30\x14\x85\x2f\x75\x49\x51\x14\x7f\x44\x4a\x76\x6c\xc7\xa9\xa1\x34\xa3\x77\xa3\x80\x20\x05\x9d\xd4\xd1\x5b\xe7\x8e\x1d\xdc\x67\xc8\x2b\xf4"
"\x6d\xb3\x14\xe8\xb5\x22\xa5\xb6\x63\x37\x0d\x52\xa7\x25\x70\x79\xf5\x43\x9c\xef\x1c\x92\x08\xf0\x0e\x02\x04\xe6\x80\x65\x30\xde\x80\x0f\x79\xd1\xfa\x05\xb4\x61"
"\xc1\xda\x82\x7a\xae\xa1\x95\xd1\x27\x09\x82\x4a\x7a\x9a\x6e\xa0\x60\xd7\x11\xbb\xc0\x72\xc2\x11\x27\x02\xf9\x34\x16\x7c\x21\xe3\x32\x61\xbc\x54\x28\xca\x14\x79"
"\xa9\x95\x1c\x9b\x12\x96\xc6\xc2\x12\x1d\x94\x99\x8a\xab\xc4\xb3\x2a\x09\xac\x52\x39\x56\x69\x81\x95\x1e\xa9\x15\x1b\x43\x74\x7f\x51\xf3\x89\x5f\x8b\xe9\xc4\x7d"
"\xcc\x66\x23\x5b\xc7\x97\xb3\xef\x62\x7e\x39\x6d\xf2\x79\xcd\xaf\x42\x53\x5c\xfd\xf8\x80\x00\x59\x6f\x94\xeb\x0d\xa8\xd4\x6b\xd9\x2a\x72\x98\x2e\x9e\x18\x5a\x62"
"\x0c\xa5\x24\x37\x09\x8a\x4a\x2a\xa2\xa6\xb8\x62\x9a\x48\xa6\xe6\x56\xad\x85\xb3\x71\x93\xba\x4e\x74\x34\xa4\xcf\x36\xa0\x8d\x75\xad\x26\x4d\x43\xe9\x1d\x75\xab"
"\x77\xb5\xa3\x41\x7b\x89\x12\x76\xd3\x56\x89\x26\x86\xa1\x64\x96\x92\x39\x62\x65\xc4\xf2\x35\x0f\xba\xe6\xb9\x59\x8b\x22\xc4\xb2\xb1\x45\xe3\xf2\x8e\x59\x0c\x41"
"\xdc\x96\xe9\x9d\xec\xa1\x04\x7c\x4f\x75\xfd\x04\x3a\x8b\x91\x01\x00\x83\xf9\x76\x9b\x41\x96\x8a\xe0\x29\x85\x53\x04\x4e\x0d\x56\x89\x85\x15\x49\x46\xf7\x59\xcd"
"\xbd\xae\x65\xb0\x9f\x45\x1e\x7c\x63\x08\x18\xc1\xde\xf8\x02\xff\xef\x88\xce\x61\x34\xfa\x07\xe9\xdf\x9c\x79\xc3\x3a\x6a\x04\x74\xbd\x14\xc0\xd7\xee\x23\x3f\x28"
"\x7c\x68\x02\x86\xa9\x5b\x8e\x47\x17\x9d\xa8\xbb\x53\xff\x7a\xbd\x7d\xfd\xc7\x37\x7c\xd4\x66\xac\xb7\x4a\xcf\xf2\xc1\xe8\x0e\xf1\x88\xa1\xbb\xe7\x48\x07\xa2\x27"
"\xd3\x1f\x0b\xfb\xbb\x44\x07\xac\x6d\xc5\xd0\x03\x9f\x0d\x72\x0a\xaa\x86\x03\xc3\x3f\x86\xfe\x0a\x29\xf7\xcf\xfc\xdb\xb9\x2e\xd3\xed\xeb\x25\xe4\xcb\x8c\xde\x9e"
"\x43\xf4\xaf\x24\x92\x6f\xb2\xe3\x3b\xe3\x27"
// [nexa:novktex-end]
;

enum {
    kVs, kFs, kOvVs, kOvFs, kSpvTexVs, kSpvTexFs,
    kSpvCount
};

// Where each shader starts, in words; the last is the end of the last one.
static const uint32_t kSpvAt[kSpvCount + 1] = {
    0, 171, 256, 372, 485, 832, 1135
};

// All of them, inflated on first use and kept: the scene is made again when
// the device is, and each time it needs the same words. Null if they cannot
// be had, and then no shader module is made and the renderer stays closed.
// Without the textured pair, as many as come before it.
inline const uint32_t* spv_all() {
    static uint32_t* words = nullptr;
    if (words) return words;
    size_t n = kSpvAt[kSpvTexVs];
// [nexa:vktex-begin]
    n = kSpvAt[kSpvCount];
// [nexa:vktex-end]
    unsigned char* planes = (unsigned char*)malloc(n * 4);
    uint32_t* w = (uint32_t*)malloc(n * 4);
    if (planes && w && __nexa_inflate(kSpvZ, sizeof(kSpvZ) - 1, planes, n * 4)) {
        for (size_t i = 0; i < n; ++i)
            w[i] = (uint32_t)planes[i] | ((uint32_t)planes[n + i] << 8) |
                   ((uint32_t)planes[2 * n + i] << 16) | ((uint32_t)planes[3 * n + i] << 24);
        words = w;
        w = nullptr;
    }
    free(planes);
    free(w);
    return words;
}

inline const uint32_t* spv(int which) {
    const uint32_t* all = spv_all();
    return all ? all + kSpvAt[which] : nullptr;
}

inline size_t spv_words(int which) { return kSpvAt[which + 1] - kSpvAt[which]; }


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


inline int& keep_epoch() {
    static int n = 1;
    return n;
}

// [nexa:vkshader-begin]
inline void custom_down(Dev& d);   // defined with the rest of gfx3d.shader, below
// [nexa:vkshader-end]
inline void shutdown() {
    keep_epoch()++;
    Dev& d = dev();
    if (d.device && d.DeviceWaitIdle) d.DeviceWaitIdle(d.device);
    scene_down(d);
    d.framing = 0;
    destroy_swapchain(d);
    if (d.ovView && d.DestroyImageView) d.DestroyImageView(d.device, d.ovView, nullptr);
    if (d.ovImg && d.DestroyImage) d.DestroyImage(d.device, d.ovImg, nullptr);
    if (d.ovMem && d.FreeMemory) d.FreeMemory(d.device, d.ovMem, nullptr);
    if (d.readMap && d.UnmapMemory) d.UnmapMemory(d.device, d.readMem);
    if (d.readBuf && d.DestroyBuffer) d.DestroyBuffer(d.device, d.readBuf, nullptr);
    if (d.readMem && d.FreeMemory) d.FreeMemory(d.device, d.readMem, nullptr);
    d.readMap = nullptr; d.readBuf = d.readMem = 0; d.readCap = 0;
    if (d.ovMap && d.UnmapMemory) d.UnmapMemory(d.device, d.ovStageMem);
    if (d.ovStage && d.DestroyBuffer) d.DestroyBuffer(d.device, d.ovStage, nullptr);
    if (d.ovStageMem && d.FreeMemory) d.FreeMemory(d.device, d.ovStageMem, nullptr);
    if (d.vmap && d.UnmapMemory) d.UnmapMemory(d.device, d.vmem);
    if (d.vbuf && d.DestroyBuffer) d.DestroyBuffer(d.device, d.vbuf, nullptr);
    if (d.vmem && d.FreeMemory) d.FreeMemory(d.device, d.vmem, nullptr);
    if (d.quad && d.DestroyBuffer) d.DestroyBuffer(d.device, d.quad, nullptr);
    if (d.quadMem && d.FreeMemory) d.FreeMemory(d.device, d.quadMem, nullptr);
// [nexa:vkshader-begin]
    custom_down(d);
// [nexa:vkshader-end]
    if (d.pipeTri && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeTri, nullptr);
    if (d.pipeTwo && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeTwo, nullptr);
    if (d.pipeLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeLine, nullptr);
    if (d.pipeOv && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeOv, nullptr);
// [nexa:vkglint-begin]
    if (d.pipeAddTri && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeAddTri, nullptr);
    if (d.pipeAddTwo && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeAddTwo, nullptr);
// [nexa:vkglint-end]
    if (d.layout && d.DestroyPipelineLayout) d.DestroyPipelineLayout(d.device, d.layout, nullptr);
    if (d.layoutOv && d.DestroyPipelineLayout) d.DestroyPipelineLayout(d.device, d.layoutOv, nullptr);
    if (d.pass && d.DestroyRenderPass) d.DestroyRenderPass(d.device, d.pass, nullptr);
    if (d.passOv && d.DestroyRenderPass) d.DestroyRenderPass(d.device, d.passOv, nullptr);
    if (d.shVs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, d.shVs, nullptr);
    if (d.shFs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, d.shFs, nullptr);
    if (d.shOvVs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, d.shOvVs, nullptr);
    if (d.shOvFs && d.DestroyShaderModule) d.DestroyShaderModule(d.device, d.shOvFs, nullptr);
    if (d.descPool && d.DestroyDescriptorPool) d.DestroyDescriptorPool(d.device, d.descPool, nullptr);
    if (d.setLayout && d.DestroyDescriptorSetLayout) d.DestroyDescriptorSetLayout(d.device, d.setLayout, nullptr);
    if (d.sampler && d.DestroySampler) d.DestroySampler(d.device, d.sampler, nullptr);
    if (d.pool && d.DestroyCommandPool) d.DestroyCommandPool(d.device, d.pool, nullptr);
    if (d.fence && d.DestroyFence) d.DestroyFence(d.device, d.fence, nullptr);
    if (d.semImg && d.DestroySemaphore) d.DestroySemaphore(d.device, d.semImg, nullptr);
    if (d.semDraw && d.DestroySemaphore) d.DestroySemaphore(d.device, d.semDraw, nullptr);
    if (d.device && d.DestroyDevice) d.DestroyDevice(d.device, nullptr);
    if (d.surface && d.DestroySurfaceKHR && d.instance) d.DestroySurfaceKHR(d.instance, d.surface, nullptr);
    if (d.instance && d.DestroyInstance) d.DestroyInstance(d.instance, nullptr);
    if (d.dll) FreeLibrary(d.dll);
    d = Dev{};
}

inline int open(void* hwnd, int vsyncOn) {
    shutdown();
    last_error() = "";
    Dev& d = dev();
    d.vsync = vsyncOn ? 1 : 0;
    if (!hwnd) { fail("hwnd"); return 0; }
    d.dll = LoadLibraryA("vulkan-1.dll");
    if (!d.dll) { fail("vulkan-1.dll"); return 0; }
    d.GetInstanceProcAddr = (Dev::gp_t)GetProcAddress(d.dll, "vkGetInstanceProcAddr");
    if (!d.GetInstanceProcAddr) { fail("vkGetInstanceProcAddr"); shutdown(); return 0; }
    d.EnumerateInstanceVersion = (decltype(d.EnumerateInstanceVersion))GetProcAddress(d.dll, "vkEnumerateInstanceVersion");
    uint32_t ver = 0;
    if (!d.EnumerateInstanceVersion || d.EnumerateInstanceVersion(&ver) != 0 || ver < kApi14) {
        fail("vulkan 1.4"); shutdown(); return 0;
    }
    d.CreateInstance = (decltype(d.CreateInstance))d.GetInstanceProcAddr(nullptr, "vkCreateInstance");
    if (!d.CreateInstance) { fail("vkCreateInstance"); shutdown(); return 0; }

    struct App { uint32_t sType; const void* pNext; const char* name; uint32_t appVer; const char* engine; uint32_t engVer; uint32_t api; } app{};
    app.sType = 0; app.name = "nexa"; app.engine = "nexa"; app.api = kApi14;
    const char* exts[] = { "VK_KHR_surface", "VK_KHR_win32_surface" };
    struct CI { uint32_t sType; const void* pNext; uint32_t flags; const App* app; uint32_t layerCount; const void* layers; uint32_t extCount; const char* const* exts; } ci{};
    ci.sType = 1; ci.app = &app; ci.extCount = 2; ci.exts = exts;
    if (d.CreateInstance(&ci, nullptr, &d.instance) != 0 || !d.instance) { fail("instance"); shutdown(); return 0; }

    if (!load_inst(d, d.DestroyInstance, "vkDestroyInstance")) { shutdown(); return 0; }
    if (!load_inst(d, d.EnumeratePhysicalDevices, "vkEnumeratePhysicalDevices")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceProperties, "vkGetPhysicalDeviceProperties")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceQueueFamilyProperties, "vkGetPhysicalDeviceQueueFamilyProperties")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceSurfaceSupportKHR, "vkGetPhysicalDeviceSurfaceSupportKHR")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceSurfaceFormatsKHR, "vkGetPhysicalDeviceSurfaceFormatsKHR")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceSurfaceCapabilitiesKHR, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceSurfacePresentModesKHR, "vkGetPhysicalDeviceSurfacePresentModesKHR")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceMemoryProperties, "vkGetPhysicalDeviceMemoryProperties")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetPhysicalDeviceFormatProperties, "vkGetPhysicalDeviceFormatProperties")) { shutdown(); return 0; }
    if (!load_inst(d, d.EnumerateDeviceExtensionProperties, "vkEnumerateDeviceExtensionProperties")) { shutdown(); return 0; }
    if (!load_inst(d, d.CreateWin32SurfaceKHR, "vkCreateWin32SurfaceKHR")) { shutdown(); return 0; }
    if (!load_inst(d, d.DestroySurfaceKHR, "vkDestroySurfaceKHR")) { shutdown(); return 0; }
    if (!load_inst(d, d.CreateDevice, "vkCreateDevice")) { shutdown(); return 0; }
    if (!load_inst(d, d.GetDeviceProcAddr, "vkGetDeviceProcAddr")) { shutdown(); return 0; }

    struct Surf { uint32_t sType; const void* pNext; uint32_t flags; HINSTANCE inst; HWND hwnd; } surf{};
    surf.sType = 1000009000; surf.inst = GetModuleHandleA(nullptr); surf.hwnd = (HWND)hwnd;
    if (d.CreateWin32SurfaceKHR(d.instance, &surf, nullptr, &d.surface) != 0) { fail("surface"); shutdown(); return 0; }

    uint32_t dc = 0;
    d.EnumeratePhysicalDevices(d.instance, &dc, nullptr);
    if (!dc) { fail("device"); shutdown(); return 0; }
    std::vector<void*> phys(dc);
    d.EnumeratePhysicalDevices(d.instance, &dc, phys.data());
    d.phys = nullptr;
    for (void* p : phys) {
        uint32_t props[256] = {};
        d.GetPhysicalDeviceProperties(p, props);
        if (props[0] < kApi14) continue;
        uint32_t qc = 0;
        d.GetPhysicalDeviceQueueFamilyProperties(p, &qc, nullptr);
        std::vector<uint32_t> qf((size_t)qc * 6);
        d.GetPhysicalDeviceQueueFamilyProperties(p, &qc, qf.data());
        for (uint32_t i = 0; i < qc; ++i) {
            if ((qf[i * 6] & 1u) == 0) continue;
            uint32_t support = 0;
            d.GetPhysicalDeviceSurfaceSupportKHR(p, i, d.surface, &support);
            if (!support) continue;
            d.phys = p;
            d.qfam = i;
            break;
        }
        if (d.phys) break;
    }
    if (!d.phys) { fail("vulkan 1.4 device"); shutdown(); return 0; }

    uint32_t ec = 0;
    d.EnumerateDeviceExtensionProperties(d.phys, nullptr, &ec, nullptr);
    std::vector<char> names((size_t)ec * 260);
    int hasSwap = 0;
    if (ec) {
        d.EnumerateDeviceExtensionProperties(d.phys, nullptr, &ec, names.data());
        for (uint32_t i = 0; i < ec; ++i) {
            if (std::strcmp(names.data() + (size_t)i * 260, "VK_KHR_swapchain") == 0) hasSwap = 1;
        }
    }
    if (!hasSwap) { fail("swapchain"); shutdown(); return 0; }

    float prio = 1.0f;
    struct Q { uint32_t sType; const void* pNext; uint32_t flags; uint32_t family; uint32_t count; const float* prio; } q{};
    q.sType = 2; q.family = d.qfam; q.count = 1; q.prio = &prio;
    const char* dext[] = { "VK_KHR_swapchain" };
    struct DI { uint32_t sType; const void* pNext; uint32_t flags; uint32_t qc; const Q* q; uint32_t lc; const void* layers; uint32_t ec; const char* const* exts; const void* features; } di{};
    di.sType = 3; di.qc = 1; di.q = &q; di.ec = 1; di.exts = dext;
    if (d.CreateDevice(d.phys, &di, nullptr, &d.device) != 0 || !d.device) { fail("CreateDevice"); shutdown(); return 0; }

#define NEXA_LOAD(fn, name) if (!load_dev(d, d.fn, name)) { shutdown(); return 0; }
    NEXA_LOAD(DestroyDevice, "vkDestroyDevice")
    NEXA_LOAD(GetDeviceQueue, "vkGetDeviceQueue")
    NEXA_LOAD(DeviceWaitIdle, "vkDeviceWaitIdle")
    NEXA_LOAD(CreateSwapchainKHR, "vkCreateSwapchainKHR")
    NEXA_LOAD(DestroySwapchainKHR, "vkDestroySwapchainKHR")
    NEXA_LOAD(GetSwapchainImagesKHR, "vkGetSwapchainImagesKHR")
    NEXA_LOAD(CreateImageView, "vkCreateImageView")
    NEXA_LOAD(DestroyImageView, "vkDestroyImageView")
    NEXA_LOAD(CreateImage, "vkCreateImage")
    NEXA_LOAD(DestroyImage, "vkDestroyImage")
    NEXA_LOAD(GetImageMemoryRequirements, "vkGetImageMemoryRequirements")
    NEXA_LOAD(AllocateMemory, "vkAllocateMemory")
    NEXA_LOAD(FreeMemory, "vkFreeMemory")
    NEXA_LOAD(BindImageMemory, "vkBindImageMemory")
    NEXA_LOAD(BindBufferMemory, "vkBindBufferMemory")
    NEXA_LOAD(CreateRenderPass, "vkCreateRenderPass")
    NEXA_LOAD(DestroyRenderPass, "vkDestroyRenderPass")
    NEXA_LOAD(CreateFramebuffer, "vkCreateFramebuffer")
    NEXA_LOAD(DestroyFramebuffer, "vkDestroyFramebuffer")
    NEXA_LOAD(CreateShaderModule, "vkCreateShaderModule")
    NEXA_LOAD(DestroyShaderModule, "vkDestroyShaderModule")
    NEXA_LOAD(CreatePipelineLayout, "vkCreatePipelineLayout")
    NEXA_LOAD(DestroyPipelineLayout, "vkDestroyPipelineLayout")
    NEXA_LOAD(CreateGraphicsPipelines, "vkCreateGraphicsPipelines")
    NEXA_LOAD(DestroyPipeline, "vkDestroyPipeline")
    NEXA_LOAD(CreateCommandPool, "vkCreateCommandPool")
    NEXA_LOAD(DestroyCommandPool, "vkDestroyCommandPool")
    NEXA_LOAD(ResetCommandPool, "vkResetCommandPool")
    NEXA_LOAD(AllocateCommandBuffers, "vkAllocateCommandBuffers")
    NEXA_LOAD(BeginCommandBuffer, "vkBeginCommandBuffer")
    NEXA_LOAD(EndCommandBuffer, "vkEndCommandBuffer")
    NEXA_LOAD(CmdBeginRenderPass, "vkCmdBeginRenderPass")
    NEXA_LOAD(CmdEndRenderPass, "vkCmdEndRenderPass")
    NEXA_LOAD(CmdBindPipeline, "vkCmdBindPipeline")
    NEXA_LOAD(CmdBindVertexBuffers, "vkCmdBindVertexBuffers")
    NEXA_LOAD(CmdPushConstants, "vkCmdPushConstants")
    NEXA_LOAD(CmdDraw, "vkCmdDraw")
    NEXA_LOAD(CmdSetViewport, "vkCmdSetViewport")
    NEXA_LOAD(CmdSetScissor, "vkCmdSetScissor")
    NEXA_LOAD(CmdBindDescriptorSets, "vkCmdBindDescriptorSets")
    NEXA_LOAD(CmdPipelineBarrier, "vkCmdPipelineBarrier")
    NEXA_LOAD(CmdCopyBufferToImage, "vkCmdCopyBufferToImage")
    NEXA_LOAD(CmdCopyImageToBuffer, "vkCmdCopyImageToBuffer")
// [nexa:vktex-begin]
    NEXA_LOAD(CmdBlitImage, "vkCmdBlitImage")
// [nexa:vktex-end]
    NEXA_LOAD(CreateBuffer, "vkCreateBuffer")
    NEXA_LOAD(DestroyBuffer, "vkDestroyBuffer")
    NEXA_LOAD(GetBufferMemoryRequirements, "vkGetBufferMemoryRequirements")
    NEXA_LOAD(MapMemory, "vkMapMemory")
    NEXA_LOAD(FlushMappedMemoryRanges, "vkFlushMappedMemoryRanges")
    NEXA_LOAD(UnmapMemory, "vkUnmapMemory")
    NEXA_LOAD(CreateFence, "vkCreateFence")
    NEXA_LOAD(DestroyFence, "vkDestroyFence")
    NEXA_LOAD(CreateSemaphore, "vkCreateSemaphore")
    NEXA_LOAD(DestroySemaphore, "vkDestroySemaphore")
    NEXA_LOAD(WaitForFences, "vkWaitForFences")
    NEXA_LOAD(ResetFences, "vkResetFences")
    NEXA_LOAD(QueueSubmit, "vkQueueSubmit")
    NEXA_LOAD(QueuePresentKHR, "vkQueuePresentKHR")
    NEXA_LOAD(AcquireNextImageKHR, "vkAcquireNextImageKHR")
    NEXA_LOAD(CreateSampler, "vkCreateSampler")
    NEXA_LOAD(DestroySampler, "vkDestroySampler")
    NEXA_LOAD(CreateDescriptorSetLayout, "vkCreateDescriptorSetLayout")
    NEXA_LOAD(DestroyDescriptorSetLayout, "vkDestroyDescriptorSetLayout")
    NEXA_LOAD(CreateDescriptorPool, "vkCreateDescriptorPool")
    NEXA_LOAD(DestroyDescriptorPool, "vkDestroyDescriptorPool")
    NEXA_LOAD(AllocateDescriptorSets, "vkAllocateDescriptorSets")
    NEXA_LOAD(UpdateDescriptorSets, "vkUpdateDescriptorSets")
#undef NEXA_LOAD

    d.GetDeviceQueue(d.device, d.qfam, 0, &d.queue);

    struct MP { uint32_t count; struct { uint32_t flags, heap; } types[32]; uint32_t heapCount; struct { uint64_t size; uint32_t flags; uint32_t padh; } heaps[16]; } mp{};
    d.GetPhysicalDeviceMemoryProperties(d.phys, &mp);
    d.memCount = mp.count;
    if (d.memCount > 32) d.memCount = 32;
    for (uint32_t i = 0; i < d.memCount; ++i) d.memFlags[i] = mp.types[i].flags;

// [nexa:vkshader-begin]
    // 64 bytes of transform, then sixteen floats for gfx3d.shader_set. Vulkan
    // promises a layout may hold 128, so this asks for no more than every
    // implementation has. Fragment as well as vertex: a value may be wanted in
    // either, and a push must name every stage of the ranges it touches.
    struct RangePC { uint32_t stage, offset, size; } pc{ 1 | 16, 0, 128 };
// [nexa:vkshader-end]
// [nexa:novkshader-begin]
    struct RangePC { uint32_t stage, offset, size; } pc{ 1, 0, 64 };
// [nexa:novkshader-end]
    struct PL { uint32_t sType; const void* pNext; uint32_t flags; uint32_t setCount; const void* sets; uint32_t pcCount; const RangePC* pc; } pl{};
    pl.sType = 30; pl.pcCount = 1; pl.pc = &pc;
    if (d.CreatePipelineLayout(d.device, &pl, nullptr, &d.layout) != 0) { fail("layout"); shutdown(); return 0; }

    struct Bind { uint32_t binding, type, count, stages; const void* samplers; } bind{};
    bind.type = 1; bind.count = 1; bind.stages = 0x10;
    struct SL { uint32_t sType; const void* pNext; uint32_t flags; uint32_t n; const Bind* b; } sl{};
    sl.sType = 32; sl.n = 1; sl.b = &bind;
    if (d.CreateDescriptorSetLayout(d.device, &sl, nullptr, &d.setLayout) != 0) { fail("set layout"); shutdown(); return 0; }
    struct PL2 { uint32_t sType; const void* pNext; uint32_t flags; uint32_t setCount; const uint64_t* sets; uint32_t pcCount; const void* pc; } pl2{};
    pl2.sType = 30; pl2.setCount = 1; pl2.sets = &d.setLayout;
    if (d.CreatePipelineLayout(d.device, &pl2, nullptr, &d.layoutOv) != 0) { fail("overlay layout"); shutdown(); return 0; }

    if (!shader_mod(d, spv(kVs), spv_words(kVs), &d.shVs) || !shader_mod(d, spv(kFs), spv_words(kFs), &d.shFs) ||
        !shader_mod(d, spv(kOvVs), spv_words(kOvVs), &d.shOvVs) || !shader_mod(d, spv(kOvFs), spv_words(kOvFs), &d.shOvFs)) {
        fail("shader"); shutdown(); return 0;
    }

    struct Samp { uint32_t sType; const void* pNext; uint32_t flags; uint32_t mag, minf, mip, u, v, w; float bias; uint32_t anisoEn; float maxAniso; uint32_t cmpEn, cmp; float minLod, maxLod; uint32_t border, unnorm; } samp{};
    samp.sType = 31; samp.u = samp.v = samp.w = 2;
    if (d.CreateSampler(d.device, &samp, nullptr, &d.sampler) != 0) { fail("sampler"); shutdown(); return 0; }
    struct PS { uint32_t type, count; } ps{ 1, 1 };
    struct DP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t maxSets; uint32_t n; const PS* p; } dp{};
    dp.sType = 33; dp.maxSets = 1; dp.n = 1; dp.p = &ps;
    if (d.CreateDescriptorPool(d.device, &dp, nullptr, &d.descPool) != 0) { fail("desc pool"); shutdown(); return 0; }
    struct DA { uint32_t sType; const void* pNext; uint64_t pool; uint32_t count; const uint64_t* layouts; } da{};
    da.sType = 34; da.pool = d.descPool; da.count = 1; da.layouts = &d.setLayout;
    if (d.AllocateDescriptorSets(d.device, &da, &d.descSet) != 0) { fail("desc set"); shutdown(); return 0; }

    struct CP { uint32_t sType; const void* pNext; uint32_t flags; uint32_t family; } cp{};
    cp.sType = 39; cp.flags = 2; cp.family = d.qfam;
    if (d.CreateCommandPool(d.device, &cp, nullptr, &d.pool) != 0) { fail("cmd pool"); shutdown(); return 0; }
    struct CA { uint32_t sType; const void* pNext; uint64_t pool; uint32_t level; uint32_t count; } ca{};
    ca.sType = 40; ca.pool = d.pool; ca.count = 1;
    if (d.AllocateCommandBuffers(d.device, &ca, &d.cmd) != 0 || !d.cmd) { fail("cmd"); shutdown(); return 0; }

    struct FC { uint32_t sType; const void* pNext; uint32_t flags; } fc{};
    fc.sType = 8; fc.flags = 1;
    if (d.CreateFence(d.device, &fc, nullptr, &d.fence) != 0) { fail("fence"); shutdown(); return 0; }
    fc.flags = 0; fc.sType = 9;
    if (d.CreateSemaphore(d.device, &fc, nullptr, &d.semImg) != 0 || d.CreateSemaphore(d.device, &fc, nullptr, &d.semDraw) != 0) {
        fail("semaphore"); shutdown(); return 0;
    }

    if (!buffer_alloc(d, 16ull * 1024ull * 1024ull, 0x80, &d.vbuf, &d.vmem, &d.vmap)) { fail("vertex buffer"); shutdown(); return 0; }
    d.vcap = 16ull * 1024ull * 1024ull;
    float quad[24] = {
        -1, 1, 0, 0,  1, 1, 1, 0,  1, -1, 1, 1,
        -1, 1, 0, 0,  1, -1, 1, 1,  -1, -1, 0, 1
    };
    void* qm = nullptr;
    if (!buffer_alloc(d, sizeof(quad), 0x80, &d.quad, &d.quadMem, &qm)) { fail("quad"); shutdown(); return 0; }
    std::memcpy(qm, quad, sizeof(quad));

    RECT rc{};
    GetClientRect((HWND)hwnd, &rc);
    int ww = rc.right > 0 ? rc.right : 16;
    int hh = rc.bottom > 0 ? rc.bottom : 16;
    scene_boot(d);
    if (!rebuild_swapchain(d, ww, hh)) { fail("swapchain build"); shutdown(); return 0; }
    return 1;
}

inline int alive() { return dev().device != nullptr && dev().swapchain != 0; }

inline int begin(float r, float g, float b, int w, int h) {
    Dev& d = dev();
    if (!d.device) return 0;
    if (d.framing) return 1;
    if (w < 1 || h < 1) return 0;
    if (d.WaitForFences(d.device, 1, &d.fence, 1, ~0ull) != 0) return 0;
    if (d.dirty || w != d.swapW || h != d.swapH) {
        if (!rebuild_swapchain(d, w, h)) return 0;
    }
    d.ResetCommandPool(d.device, d.pool, 0);
    int32_t acq = d.AcquireNextImageKHR(d.device, d.swapchain, ~0ull, d.semImg, 0, &d.imageIndex);
    if (acq == -1000001004) {
        d.dirty = 1;
        if (!rebuild_swapchain(d, w, h)) return 0;
        acq = d.AcquireNextImageKHR(d.device, d.swapchain, ~0ull, d.semImg, 0, &d.imageIndex);
    }
    if (acq == 1000001003) { d.dirty = 1; acq = 0; }
    if (acq != 0) return 0;
    struct BI { uint32_t sType; const void* pNext; uint32_t flags; const void* inherit; } bi{};
    bi.sType = 42; bi.flags = 1;
    if (d.BeginCommandBuffer(d.cmd, &bi) != 0) return 0;
    struct Clear { float c[4]; } clears[2] = {};
    clears[0].c[0] = r; clears[0].c[1] = g; clears[0].c[2] = b; clears[0].c[3] = 1;
    clears[1].c[0] = 1;
    struct Off { int32_t x, y; };
    struct Ext { uint32_t w, h; };
    struct Area { Off o; Ext e; };
    struct Begin { uint32_t sType; const void* pNext; uint64_t pass, fb; Area area; uint32_t cc; const Clear* c; } begin{};
    begin.sType = 43; begin.pass = d.pass; begin.fb = d.fbs[d.imageIndex];
    begin.area.e = { (uint32_t)d.swapW, (uint32_t)d.swapH }; begin.cc = 2; begin.c = clears;
    d.CmdBeginRenderPass(d.cmd, &begin, 0);
    set_viewport(d);
    d.framing = 1;
    d.vused = 0;
    scene_note_simple();
    return 1;
}

// [nexa:vkshader-begin]
// --- gfx3d.shader on Vulkan -------------------------------------------------
//
// Vulkan takes SPIR-V, so nothing is compiled here: the words become two
// shader modules and then the same three pipelines the built-in shader has.
// What a custom shader has to agree with is what it replaces -- the vertex is
// position and colour, six floats, and the transform arrives as this
// renderer's push constant.
inline void custom_down(Dev& d) {
// [nexa:vktex-begin]
    custom_tex_down(d);
// [nexa:vktex-end]
    if (d.pipeCustomTri && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeCustomTri, nullptr);
    if (d.pipeCustomTwo && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeCustomTwo, nullptr);
    if (d.pipeCustomLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeCustomLine, nullptr);
    d.pipeCustomTri = d.pipeCustomTwo = d.pipeCustomLine = 0;
    for (int i = 0; i < 2; ++i) {
        if (d.shCustom[i] && d.DestroyShaderModule) d.DestroyShaderModule(d.device, d.shCustom[i], nullptr);
        d.shCustom[i] = 0;
        // Only when it is a module of its own; otherwise it was shCustom.
        if (d.shCustomTex[i] && d.shCustomTex[i] != d.shCustom[i] && d.DestroyShaderModule) {
            d.DestroyShaderModule(d.device, d.shCustomTex[i], nullptr);
        }
        d.shCustomTex[i] = 0;
    }
    d.customOn = 0;
}

inline int custom_up(const unsigned int* vw, size_t vbytes, const unsigned int* fw, size_t fbytes,
                     const unsigned int* tvw, size_t tvbytes, const unsigned int* tfw, size_t tfbytes,
                     int haveTex) {
    Dev& d = dev();
    if (!d.device || !d.pass) return 0;
    // The frame in flight may still be reading what is about to go.
    if (d.DeviceWaitIdle) d.DeviceWaitIdle(d.device);
    custom_down(d);
    if (!shader_mod(d, vw, vbytes / 4, &d.shCustom[0])) { custom_down(d); return 0; }
    if (!shader_mod(d, fw, fbytes / 4, &d.shCustom[1])) { custom_down(d); return 0; }
    if (haveTex) {
        if (!shader_mod(d, tvw, tvbytes / 4, &d.shCustomTex[0])) { custom_down(d); return 0; }
        if (!shader_mod(d, tfw, tfbytes / 4, &d.shCustomTex[1])) { custom_down(d); return 0; }
    } else {
        d.shCustomTex[0] = d.shCustom[0];
        d.shCustomTex[1] = d.shCustom[1];
    }
    if (!make_pipe(d, d.shCustom[0], d.shCustom[1], 3, 2, 1, 0, d.pass, 24, 0, d.layout, &d.pipeCustomTri) ||
        !make_pipe(d, d.shCustom[0], d.shCustom[1], 3, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeCustomTwo) ||
        !make_pipe(d, d.shCustom[0], d.shCustom[1], 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeCustomLine)) {
        custom_down(d);
        return 0;
    }
    // Textured geometry is drawn by another pipeline again, so the same two
    // modules are built into that as well. All of it or none: a shader that
    // takes on half a scene is worse than one that is refused.
// [nexa:vktex-begin]
    if (!custom_tex_pipes(d)) {
        custom_down(d);
        return 0;
    }
// [nexa:vktex-end]
    return 1;
}

inline int custom_use(int on) {
    Dev& d = dev();
    if (on && !d.pipeCustomTri) return 0;
    d.customOn = on ? 1 : 0;
    return 1;
}

inline int custom_ready() { return dev().pipeCustomTri != 0; }

// One of the sixteen. Takes effect on the next draw, since that is when the
// block goes up.
inline int custom_set(int slot, float v) {
    if (slot < 0 || slot >= 16) return 0;
    dev().userPC[slot] = v;
    return 1;
}
// [nexa:vkshader-end]
inline void draw(const float* xyzrgb, int nvert, int lines, int twoSided, const float* mvp) {
    Dev& d = dev();
    if (!d.framing || !xyzrgb || nvert <= 0 || !mvp) return;
    uint64_t bytes = (uint64_t)nvert * 6ull * 4ull;
    if (d.vused + bytes > d.vcap) return;
    std::memcpy((char*)d.vmap + d.vused, xyzrgb, (size_t)bytes);
    float clip[16];
    for (int c = 0; c < 4; ++c) {
        float x = mvp[c * 4 + 0], y = mvp[c * 4 + 1], z = mvp[c * 4 + 2], w = mvp[c * 4 + 3];
        clip[c * 4 + 0] = x;
        clip[c * 4 + 1] = y;
        clip[c * 4 + 2] = 0.5f * z + 0.5f * w;
        clip[c * 4 + 3] = w;
    }
// [nexa:vkshader-begin]
    uint64_t pipe = d.customOn
        ? (lines ? d.pipeCustomLine : (twoSided ? d.pipeCustomTwo : d.pipeCustomTri))
        : (lines ? d.pipeLine : (twoSided ? d.pipeTwo : d.pipeTri));
// [nexa:vkshader-end]
// [nexa:novkshader-begin]
    uint64_t pipe = lines ? d.pipeLine : (twoSided ? d.pipeTwo : d.pipeTri);
// [nexa:novkshader-end]
// [nexa:vkglint-begin]
    if (d.addOn && !lines) pipe = twoSided ? d.pipeAddTwo : d.pipeAddTri;
    if (!pipe) return;
// [nexa:vkglint-end]
    d.CmdBindPipeline(d.cmd, 0, pipe);
// [nexa:vkshader-begin]
    // Both stages, because the range covers both; the user block only when
    // there is a custom shader to read it.
    d.CmdPushConstants(d.cmd, d.layout, 1 | 16, 0, 64, clip);
    if (d.customOn) d.CmdPushConstants(d.cmd, d.layout, 1 | 16, 64, 64, d.userPC);
// [nexa:vkshader-end]
// [nexa:novkshader-begin]
    d.CmdPushConstants(d.cmd, d.layout, 1, 0, 64, clip);
// [nexa:novkshader-end]
    uint64_t off = d.vused;
    d.CmdBindVertexBuffers(d.cmd, 0, 1, &d.vbuf, &off);
    d.CmdDraw(d.cmd, (uint32_t)nvert, 1, 0, 0);
    d.vused += bytes;
}

inline void set_overlay(const void* bgra, int w, int h) {
    Dev& d = dev();
    d.pendOv = bgra;
    d.pendW = w;
    d.pendH = h;
}

inline void record_read(Dev& d) {
    if (!d.wantRead || d.imageIndex >= d.images.size() || d.swapW < 1 || d.swapH < 1) return;
    uint64_t bytes = (uint64_t)d.swapW * (uint64_t)d.swapH * 4ull;
    if (d.readCap < bytes || !d.readBuf) {
        if (d.readMap && d.UnmapMemory) d.UnmapMemory(d.device, d.readMem);
        if (d.readBuf && d.DestroyBuffer) d.DestroyBuffer(d.device, d.readBuf, nullptr);
        if (d.readMem && d.FreeMemory) d.FreeMemory(d.device, d.readMem, nullptr);
        d.readMap = nullptr; d.readBuf = d.readMem = 0; d.readCap = 0;
        if (!buffer_alloc(d, bytes, 0x2, &d.readBuf, &d.readMem, &d.readMap)) return;
        d.readCap = bytes;
    }
    struct Range { uint32_t aspect, mip, levels, layer, layers; };
    struct Barr { uint32_t sType; const void* pNext; uint32_t srcA, dstA, oldL, newL, srcQ, dstQ; uint64_t image; Range range; } b{};
    b.sType = 45; b.srcA = 0x100; b.dstA = 0x800; b.oldL = 1000001002; b.newL = 6; b.srcQ = ~0u; b.dstQ = ~0u;
    b.image = d.images[d.imageIndex]; b.range = { 1, 0, 1, 0, 1 };
    d.CmdPipelineBarrier(d.cmd, 0x400, 0x1000, 0, 0, nullptr, 0, nullptr, 1, &b);
    struct Subr { uint32_t aspect, mip, layer, count; };
    struct Copy { uint64_t off; uint32_t row, height; Subr sub; int32_t x, y, z; uint32_t w, h, dep; } copy{};
    copy.sub = { 1, 0, 0, 1 }; copy.w = (uint32_t)d.swapW; copy.h = (uint32_t)d.swapH; copy.dep = 1;
    d.CmdCopyImageToBuffer(d.cmd, d.images[d.imageIndex], 6, d.readBuf, 1, &copy);
    b.srcA = 0x800; b.dstA = 0; b.oldL = 6; b.newL = 1000001002;
    d.CmdPipelineBarrier(d.cmd, 0x1000, 0x2000, 0, 0, nullptr, 0, nullptr, 1, &b);
    d.readW = d.swapW; d.readH = d.swapH;
}

inline void present(const void* bgra, int bw, int bh) {
    Dev& d = dev();
    if (!d.framing) return;
    if (!bgra && d.pendOv) { bgra = d.pendOv; bw = d.pendW; bh = d.pendH; }
    d.pendOv = nullptr;
    if (scene_simple_open()) d.CmdEndRenderPass(d.cmd);
    scene_note_done();
    if (bgra && bw > 0 && bh > 0) draw_overlay(d, bgra, bw, bh);
    if (d.wantRead) record_read(d);
    d.EndCommandBuffer(d.cmd);
    if (d.ResetFences(d.device, 1, &d.fence) != 0) { d.framing = 0; return; }
    uint32_t stage = 0x400;
    struct Sub { uint32_t sType; const void* pNext; uint32_t waitCount; const uint64_t* waits; const uint32_t* stages; uint32_t cmdCount; void* const* cmds; uint32_t sigCount; const uint64_t* sigs; } sub{};
    sub.sType = 4; sub.waitCount = 1; sub.waits = &d.semImg; sub.stages = &stage; sub.cmdCount = 1; sub.cmds = &d.cmd; sub.sigCount = 1; sub.sigs = &d.semDraw;
    int32_t qs = d.QueueSubmit(d.queue, 1, &sub, d.fence);
    d.framing = 0;
    if (qs != 0) return;
    struct Pr { uint32_t sType; const void* pNext; uint32_t waitCount; const uint64_t* waits; uint32_t n; const uint64_t* swap; const uint32_t* idx; int32_t* results; } pr{};
    pr.sType = 1000001001; pr.waitCount = 1; pr.waits = &d.semDraw; pr.n = 1; pr.swap = &d.swapchain; pr.idx = &d.imageIndex;
    int32_t pres = d.QueuePresentKHR(d.queue, &pr);
    if (pres == -1000001004 || pres == 1000001003) d.dirty = 1;
}

inline void set_vsync(int on) {
    Dev& d = dev();
    int want = on ? 1 : 0;
    if (d.vsync == want) return;
    d.vsync = want;
    d.dirty = 1;
}

} // namespace detail

inline int open(void* hwnd, int vsyncOn) { return detail::open(hwnd, vsyncOn); }
inline void shutdown() { detail::shutdown(); }
inline int alive() { return detail::alive(); }
inline int begin(float r, float g, float b, int w, int h) { return detail::begin(r, g, b, w, h); }
inline void draw(const float* xyzrgb, int nvert, int lines, int twoSided, const float* mvp) {
    detail::draw(xyzrgb, nvert, lines, twoSided, mvp);
}
inline void set_overlay(const void* bgra, int w, int h) { detail::set_overlay(bgra, w, h); }
// [nexa:vkglint-begin]
// draw() adds what it draws on top of the frame (1) or draws it as usual (0).
inline void set_add(int on) { detail::dev().addOn = on ? 1 : 0; }
// [nexa:vkglint-end]
// [nexa:vkshader-begin]
// gfx3d.shader. The words are SPIR-V already, so these only build the
// pipelines and choose which of them a mesh is drawn with.
inline int custom_up(const unsigned int* vw, size_t vbytes, const unsigned int* fw, size_t fbytes,
                     const unsigned int* tvw, size_t tvbytes, const unsigned int* tfw, size_t tfbytes,
                     int haveTex) {
    return detail::custom_up(vw, vbytes, fw, fbytes, tvw, tvbytes, tfw, tfbytes, haveTex);
}
inline int custom_use(int on) { return detail::custom_use(on); }
inline int custom_ready() { return detail::custom_ready(); }
inline int custom_set(int slot, float v) { return detail::custom_set(slot, v); }
// [nexa:vkshader-end]
inline void present(const void* bgra, int bw, int bh) { detail::present(bgra, bw, bh); }
inline void set_vsync(int on) { detail::set_vsync(on); }
// [nexa:vktex-begin]
inline void draw_tex(const float* xyz, int nvert, const unsigned char* rgba, int w, int h, int cutout, int twoSided, const float* mvp) {
    detail::draw_tex(xyz, nvert, rgba, w, h, cutout, twoSided, mvp);
}
// [nexa:vktex-end]
inline void arm_read(int on) { detail::dev().wantRead = on ? 1 : 0; }
inline int take_read(std::vector<unsigned char>& rgba, int& w, int& h) {
    detail::Dev& d = detail::dev();
    w = 0; h = 0;
    if (!d.readMap || d.readW < 1 || d.readH < 1) return 0;
    if (d.WaitForFences(d.device, 1, &d.fence, 1, ~0ull) != 0) return 0;
    w = d.readW; h = d.readH;
    rgba.resize((size_t)w * (size_t)h * 4);
    const unsigned char* src = (const unsigned char*)d.readMap;
    int bgra = d.colorFmt == 44;
    for (int i = 0; i < w * h; ++i) {
        unsigned char b0 = src[i * 4], b1 = src[i * 4 + 1], b2 = src[i * 4 + 2], b3 = src[i * 4 + 3];
        if (bgra) { rgba[(size_t)i * 4] = b2; rgba[(size_t)i * 4 + 1] = b1; rgba[(size_t)i * 4 + 2] = b0; }
        else { rgba[(size_t)i * 4] = b0; rgba[(size_t)i * 4 + 1] = b1; rgba[(size_t)i * 4 + 2] = b2; }
        rgba[(size_t)i * 4 + 3] = b3;
    }
    d.wantRead = 0;
    return 1;
}

} // namespace nexa_vk14
)NEXA_VK14";
}
