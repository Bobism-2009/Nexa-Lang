// gfx3d.save(path): the frame as the player sees it, written to a file.
//
// The 3D frame is read back from the window's back buffer -- what this frame
// has drawn so far -- and, when the program also draws with std/gfx, the
// overlay is blended over it exactly as gfx3d.present will blend it. Call it
// after drawing and before gfx3d.present: once the frame is presented the
// back buffer's contents are undefined.
//
// The file is a 24-bit uncompressed BMP, as gfx.save writes, whatever the
// extension says; 1 on success, 0 if no window is open, the path is empty,
// the backend cannot read its frame back, or the file could not be written
// whole. The image is the framebuffer at its own size, which on a HiDPI
// display is larger than gfx3d.width() by gfx3d.height().
//
// It exists so a program can check its own picture -- a test run that saves
// frames, a bug report with the frame that went wrong -- without anyone
// taking a screenshot of the desktop.
//
// Backends: OpenGL (fixed-function and 3.3 core) and WebGL read with
// glReadPixels. Vulkan 1.4 has not drawn the frame yet when it is called --
// the frame is recorded, and runs on the GPU at gfx3d.present -- so there the
// call asks for the frame and answers 1, and the file is written when
// gfx3d.present has shown it.
//
// Bloom and the look (rays, exposure, grade, vignette) are drawn into the
// frame first when the program has them: they are part of what the player
// sees, and gfx3d.present then finds them done rather than drawing them twice.
//
// A program that never calls it carries none of it: the slice is appended
// after the gfx3d runtime and the std/gfx layer only when it is called, and
// the layer blend only when the program has that layer.
// On Vulkan the file is written after gfx3d.present has shown the frame.
inline void gfx3dApplySaveHook(std::string& s) {
    const std::string at = "    __nexa_g3_overlay_present();\n    __nexa_g3_platform_swap();\n";
    const size_t i = s.find(at);
    if (i != std::string::npos) {
        s.insert(i + at.size(), "#if defined(_WIN32)\n    __nexa_g3_sv_after();\n#endif\n");
    }
    const std::string cam = "static void __nexa_g3_apply_camera(void) {\n";
    const size_t j = s.find(cam);
    if (j != std::string::npos) s.insert(j, "#if defined(_WIN32)\nstatic void __nexa_g3_sv_after(void);\n#endif\n");
}

inline std::string gfx3dSaveCpp(bool overlay, bool post) {
    std::string s = R"NEXA_SV(
// --- gfx3d.save ---------------------------------------------------------------
#if defined(NEXA_WASM)
extern "C" {
void glReadPixels(__nexa_GLint, __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei,
                  __nexa_GLenum, __nexa_GLenum, void*);
void glGetIntegerv(__nexa_GLenum, __nexa_GLint*);
}
#endif

static void __nexa_g3_sv_le(std::string& out, unsigned int v, int bytes) {
    for (int i = 0; i < bytes; i++) out.push_back((char)(unsigned char)((v >> (8 * i)) & 0xFF));
}

// The picture as a 24-bit BMP. px is RGBA, w by h, bottom row first -- GL's
// order, and a BMP's.
static int __nexa_g3_sv_write(const std::string& path, const std::vector<unsigned char>& px, int w, int h) {
    size_t stride = ((size_t)w * 3 + 3) & ~(size_t)3;
    size_t pixels = stride * (size_t)h;
    std::string out;
    out.reserve(54 + pixels);
    out.push_back('B');
    out.push_back('M');
    __nexa_g3_sv_le(out, (unsigned int)(54 + pixels), 4);
    __nexa_g3_sv_le(out, 0, 4);
    __nexa_g3_sv_le(out, 54, 4);
    __nexa_g3_sv_le(out, 40, 4);
    __nexa_g3_sv_le(out, (unsigned int)w, 4);
    __nexa_g3_sv_le(out, (unsigned int)h, 4);
    __nexa_g3_sv_le(out, 1, 2);
    __nexa_g3_sv_le(out, 24, 2);
    __nexa_g3_sv_le(out, 0, 4);
    __nexa_g3_sv_le(out, (unsigned int)pixels, 4);
    __nexa_g3_sv_le(out, 2835, 4);
    __nexa_g3_sv_le(out, 2835, 4);
    __nexa_g3_sv_le(out, 0, 4);
    __nexa_g3_sv_le(out, 0, 4);
    for (int y = 0; y < h; y++) {
        size_t row = out.size();
        const unsigned char* p = &px[(size_t)y * (size_t)w * 4];
        for (int x = 0; x < w; x++) {
            out.push_back((char)p[x * 4 + 2]);
            out.push_back((char)p[x * 4 + 1]);
            out.push_back((char)p[x * 4 + 0]);
        }
        while (out.size() - row < stride) out.push_back('\0');
    }
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return 0;
    size_t n = std::fwrite(out.data(), 1, out.size(), f);
    // A short write is a full failure: a truncated BMP is not a picture.
    if (std::fclose(f) != 0 || n != out.size()) return 0;
    return 1;
}

#if defined(_WIN32)
// Vulkan: where the next frame goes, once gfx3d.present has shown it.
static std::string __nexa_g3_sv_path;
static void __nexa_g3_sv_after(void) {
    if (__nexa_g3_sv_path.empty()) return;
    std::string path;
    path.swap(__nexa_g3_sv_path);
    std::vector<unsigned char> top;
    int w = 0, h = 0;
    if (!nexa_vk14::take_read(top, w, h) || w < 1 || h < 1) return;
    // Vulkan's first row is the top one.
    std::vector<unsigned char> px(top.size());
    for (int y = 0; y < h; y++)
        std::memcpy(&px[(size_t)y * (size_t)w * 4], &top[(size_t)(h - 1 - y) * (size_t)w * 4], (size_t)w * 4);
    __nexa_g3_sv_write(path, px, w, h);
}
#endif

static int __nexa_gfx3d_save(const std::string& path) {
    if (path.empty() || !__nexa_g3.ready || __nexa_g3.closed) return 0;
#if defined(_WIN32)
    if (__nexa_g3.vulkan) {
        // The std/gfx layer is drawn by the renderer itself, before the read.
        nexa_vk14::arm_read(1);
        __nexa_g3_sv_path = path;
        return 1;
    }
#endif
    typedef void (NEXA_GLAPI *read_fn)(__nexa_GLint, __nexa_GLint, __nexa_GLsizei, __nexa_GLsizei,
                                       __nexa_GLenum, __nexa_GLenum, void*);
    typedef void (NEXA_GLAPI *geti_fn)(__nexa_GLenum, __nexa_GLint*);
#if defined(NEXA_WASM)
    read_fn readPixels = glReadPixels;
    geti_fn getIntegerv = glGetIntegerv;
#else
    read_fn readPixels = (read_fn)__nexa_g3_sym("glReadPixels");
    geti_fn getIntegerv = (geti_fn)__nexa_g3_sym("glGetIntegerv");
#endif
    if (!readPixels) return 0;
/*@@SAVE_POST@@*/
    // The viewport is the framebuffer's size in pixels, which a HiDPI display
    // makes larger than the window's size in points.
    int w = __nexa_g3.w, h = __nexa_g3.h;
    if (getIntegerv) {
        __nexa_GLint vp[4] = {0, 0, 0, 0};
        getIntegerv(0x0BA2u /* GL_VIEWPORT */, vp);
        if (vp[2] > 0 && vp[3] > 0) { w = (int)vp[2]; h = (int)vp[3]; }
    }
    if (w < 1 || h < 1) return 0;
    // RGBA rows are always 4-byte aligned, so the default pack alignment is
    // right for them. GL's row 0 is the bottom one, as a BMP's is.
    std::vector<unsigned char> px((size_t)w * (size_t)h * 4);
    readPixels(0, 0, (__nexa_GLsizei)w, (__nexa_GLsizei)h,
               0x1908u /* GL_RGBA */, 0x1401u /* GL_UNSIGNED_BYTE */, px.data());
/*@@SAVE_OVERLAY@@*/
    return __nexa_g3_sv_write(path, px, w, h);
}
)NEXA_SV";
    // The std/gfx layer, blended as gfx3d.present blends it: straight alpha,
    // source over. Its row 0 is the top of the picture, GL's the bottom. Only
    // a program that has the layer carries this.
    const std::string mark = "/*@@SAVE_OVERLAY@@*/\n";
    std::string blend;
    if (overlay) blend =
        "    if (__nexa_g.overlay && __nexa_g.fb && __nexa_g.w == w && __nexa_g.h == h) {\n"
        "        for (int y = 0; y < h; y++) {\n"
        "            const unsigned char* o = __nexa_g.fb + (size_t)(h - 1 - y) * (size_t)w * 4;\n"
        "            unsigned char* d = &px[(size_t)y * (size_t)w * 4];\n"
        "            for (int x = 0; x < w; x++) {\n"
        "                unsigned a = o[x * 4 + 3];\n"
        "                if (!a) continue;\n"
        "                for (int c = 0; c < 3; c++)\n"
        "                    d[x * 4 + c] = (unsigned char)((o[x * 4 + c] * a + d[x * 4 + c] * (255u - a) + 127u) / 255u);\n"
        "            }\n"
        "        }\n"
        "    }\n";
    s.replace(s.find(mark), mark.size(), blend);
    const std::string postMark = "/*@@SAVE_POST@@*/\n";
    s.replace(s.find(postMark), postMark.size(), post ? "    __nexa_g3p_run();\n" : "");
    return s;
}
