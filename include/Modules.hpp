#pragma once

#include <string>
#include <cctype>
#include <set>
#include <sstream>
#include "CryptoRuntime.hpp"
#include "FileRuntime.hpp"
#include "TermRuntime.hpp"
#include "HttpRuntime.hpp"
#include "GfxRuntime.hpp"
#include "UiRuntime.hpp"
#include "Gfx3dRuntime.hpp"
#include "ParRows.hpp"
#include "PhysicsRuntime.hpp"
#include "JsonRuntime.hpp"
#include "PlatformEmit.hpp"
#include "ResultRuntime.hpp"
#include "SocketPlatform.hpp"
#include "TcpRuntime.hpp"
#include "os_maximize.inc"
#include "os_keys.inc"
#include "UdpRuntime.hpp"
#include "UpnpRuntime.hpp"

namespace nexa {

// Tracks which standard library modules are enabled by #include directives
class Modules {
public:
    struct CppUsage {
        bool ioPrint = false;
        bool ioFlush = false;
        bool ioReadln = false;
        bool ioGetline = false;
        bool ioToInt = false;
        bool ioToFloat = false;
        bool ioParseInt = false;    // io.parse_int / io.parse_float, which answer a Result
        bool ioParseLong = false;   // io.parse_long: the same for a 64-bit long
        bool ioParseFloat = false;
        bool osSystem = false;
        bool osExec = false;
        bool osGetenv = false;
        bool osPlatform = false;
        bool osExeDir = false;
        bool osGetProcessId = false;
        bool osWindowControl = false;
        bool osMaximizeConsole = false;  // os.maximizeconsolewindow: the off-Windows half
        bool osMessageBox = false;
        bool osGrepKeys = false;
        bool osKeyPressed = false;
        bool osType = false;
        bool osLock = false;
        bool osShutdown = false;
        bool osReboot = false;
        bool osSuspend = false;
        bool osLogout = false;
        bool osAudio = false;
        bool osBrightnessSet = false;
        bool osBrightnessGet = false;
        bool osClipSet = false;
        bool osClipGet = false;
        bool osDesktop = false;   // os.open
        bool osNotify = false;    // os.notify
        bool osLoad = false;
        bool osSave = false;
        bool osPlay = false;
        bool osSpawn = false;
        bool osInjectDll = false;
        bool osInject = false;
        bool osAllocConsole = false;
        bool osTempDir = false;
        bool osArch = false;
        bool osCpuCount = false;
        bool osWhich = false;
        bool osCwd = false;
        bool osInfo = false;
        bool osMem = false;  // os.used_mem / os.peak_mem: this program's own RAM
        bool osExit = false;
        bool osHostname = false;
        bool osLocalIp = false;
        bool osUsername = false;
        bool osHome = false;
        bool osSetenv = false;
        bool file = false;
        bool fileIo = false;
        bool fileWrite = false;
        bool fileRead = false;
        bool fileFs = false;
        bool fileSize64 = false;     // file.size, as a long
        bool fileModified = false;
        bool fileStem = false;
        bool fileLines = false;
        bool fileWalk = false;
        bool fileWriteAt = false;    // file.write_at
        bool random = false;
        bool randomFloat = false;    // random.float, and random.chance on top of it
        bool randomChance = false;
        bool randomBool = false;
        bool randomIndex = false;    // random.choice
        bool randomShuffle = false;
        bool math = false;
        // std/physics. Queries are the overlap and ray tests. Bodies are the
        // world: a program that only asks "does this hit" carries no solver.
        bool physicsQuery = false;
        bool physicsBody = false;
        // Triangle colliders. Emitted after gfx3d's model block, and absent
        // from a program that never calls physics.mesh or physics.ray_mesh.
        bool physicsMesh = false;
        // physics.squishy. The soft contact path and the squash it records.
        // A program that never calls it keeps the rigid solver, byte for byte.
        bool physicsSquish = false;
        // physics.cloth. A grid of points stepped with the world. Absent
        // from a program that never calls it.
        bool physicsCloth = false;
        bool crypto = false;
        bool cryptoHex = false;
        bool cryptoXor = false;
        bool cryptoBase64 = false;
        bool cryptoSha256 = false;
        bool cryptoSha1 = false;
        bool cryptoHmac = false;
        bool cryptoRandom = false;
        bool http = false;
        // The three protocols of std/network. One include brings all three
        // namespaces in; these say which of them a program actually calls, and
        // a protocol nobody calls is not emitted at all -- so the umbrella
        // costs a udp-only program no http and no tcp.
        //
        // The three halves of http.* above the transports: httpSimple is
        // get/post/put/patch/delete, httpResponse is http.request and the
        // response struct it hands back, httpServer is http.localhost and the
        // calls around it. A program carries what it calls -- and a program
        // that only serves carries no client transport at all.
        bool httpSimple = false;
        bool httpResponse = false;
        bool httpServer = false;
        bool tcp = false;
        // The two entry points of tcp.*: tcpConnect is tcp.connect, tcpListen
        // is tcp.listen and tcp.accept. send/recv/port/close sit under both and
        // ride along with either.
        bool tcpConnect = false;
        bool tcpTimeout = false;   // tcp.timeout, or tcp.connect with a time limit
        bool tcpListen = false;
        bool udp = false;
        // udp.sender/udp.sender_port and the per-handle table behind them. A
        // program that never asks who sent a packet carries no answer for it.
        bool udpSender = false;
        bool upnp = false;          // upnp.forward / remove / external_ip
        bool str = false;
        bool time = false;
        bool timeSleep = false;
        bool wasm = false;  // the build is for wasm: set by the transpiler, not by a call
        bool timeChrono = false;
        bool timeWall = false;      // time.unix / unix_ms: the wall clock
        bool timeCalendar = false;  // ...broken into a date: the parts, and format
        bool timeFormat = false;    // time.format / format_utc
        bool thread = false;
        bool threadLambda = false;
        bool threadMutex = false;   // thread.mutex / lock / unlock
        bool bits = false;          // bits / from_bits32 / from_bits64
        bool threadWorker = false;
        bool dll = false;
        bool dllLoadExpr = false;   // dll.load(...) as a value, not a let's initializer
        bool exceptions = false;
        bool gfx = false;
        // std/ui: its runtime is appended after the program, and it reads the
        // gfx input the way gfx.mouse/key/pressed/typed do, so it sets those.
        bool ui = false;
        // Which gfx feature groups the program's calls can reach, so that
        // gfxRuntimeCpp emits only those. See GfxNeed in GfxRuntime.hpp: these
        // are its fields, and the GfxCall walk in Transpiler.hpp sets them.
        // gfxImage is GfxNeed::imageLoad -- it also gates the ~8,000-line stb
        // blob, which dominates the compile time of a gfx program.
        bool gfxImage = false;
        bool gfxAlpha = false;
        bool gfxPlot = false;
        bool gfxGet = false;
        bool gfxShapesFill = false;
        bool gfxShapesOutline = false;
        bool gfxArc = false;
        bool gfxPie = false;
        bool gfxRoundRect = false;
        bool gfxFillRoundRect = false;
        bool gfxLine = false;
        bool gfxLineThick = false;
        bool gfxSmooth = false;        // gfx.smooth -- corners cut off a polyline
        bool gfxText = false;
        bool gfxMouse = false;
        bool gfxKeys = false;
        bool gfxKeyEdge = false;
        bool gfxTyped = false;
        bool gfxWheel = false;
        bool termStyle = false;      // term.color/bg/bold/dim/italic/underline/reverse
        bool termScreen = false;     // term.clear/move/home/cursor/alt_screen
        bool termRaw = false;        // term.raw/getkey/key_available
        bool termSize = false;       // term.width/height
        bool termProgress = false;   // term.progress
        bool termSpinner = false;    // term.spinner
        bool asm_ = false;           // an inline_asm! in a function
        bool asmIntel = false;       // one in Intel syntax (x86: clang reads it with -masm=intel)
        bool asmFileScope = false;   // a file-scope inline_asm! in Intel syntax (GCC needs it switched)
        bool termFlags = false;      // term.c_iflag/set_c_iflag/.../c_cc/set_c_cc/restore
        std::set<std::string> termConsts;  // term.IGNBRK, term.ICANON, ... the ones named
        bool gfxPad = false;               // gfx.pads, pad, pad_pressed, pad_axis
        // gfx.rumble, sliced apart from reading a pad: shaking one and reading
        // one are separate costs, and most programs that read never shake.
        bool gfxPadRumble = false;
        bool gfxImageStore = false;
        bool gfxUpload = false;     // gfx.upload: an image from the program's own pixels
        bool gfxBlit = false;
        bool gfxBlitRot = false;
        bool gfxIcon = false;
        bool gfxSave = false;
        bool gfxOpenDialog = false;
        bool gfxDrop = false;
        bool gfxAudio = false;
        bool gfxSound = false;
        bool gfxCursor = false;
        bool gfxWindow = false;
        bool gfxBorderless = false;
        bool gfxOntop = false;
        // gfx.threads / gfx3d.threads: the pixel loops shared across the cores.
        bool gfxThreads = false;
        bool gfxTransparent = false;
        // std/gfx3d. The drawing half is one block and is not sliced the way
        // GfxNeed slices gfx: it is one renderer, and there is nothing in it
        // worth taking apart. The two sound flags are the exception, because
        // what they gate is not in the gfx3d runtime at all -- it is the shared
        // mixer, which is emitted for gfx and gfx3d together and has to be left
        // out of a program that draws a cube and plays nothing.
        bool gfx3d = false;
        bool gfx3dAudio = false;
        bool gfx3dSound = false;
        // gfx3d.model / draw / model_tris. Gated for the same reason the sound
        // flags are: the .obj reader is a block of its own, outside the
        // renderer, and it brings <vector> and a file parser that nothing else
        // in the module uses.
        bool gfx3dModel = false;
        // gfx3d.texture / use: the image decoder std/gfx uses for gfx.image.
        bool gfx3dTexture = false;
        // gfx3d.pads / pad / pad_pressed / pad_axis. Gated like the sound
        // flags, and for the same reason: the reader is the one std/gfx has,
        // emitted for the two modules together, so a program that draws a
        // cube and reads no pad carries neither it nor XInput.
        bool gfx3dPad = false;
        // gfx3d.rumble, sliced apart from reading it for the same reason
        // gfx.rumble is: shaking a pad and reading one are separate costs.
        bool gfx3dPadRumble = false;
        // gfx3d.shader / use_shader / shader_set / shader_error: a custom GLSL
        // program, compiled by the graphics driver at runtime.
        bool gfx3dShader = false;
        // gfx3d.antialias. The multisample pixel format, chosen when the
        // window opens. A program that never asks carries none of it.
        bool gfx3dAa = false;
        // gfx3d.cursor, mouse_lock, mouse_dx, mouse_dy. The cursor hidden or
        // held for mouse-look, and the motion read each poll. A program
        // that never asks carries none of it.
        bool gfx3dMouseLook = false;
        // gfx3d.save. The frame read back and written to a file. A program
        // that never calls it carries none of it.
        bool gfx3dSave = false;
        // gfx3d.gltf and its animation calls. The loader, the skinning, and
        // the two hooks they need in the model and texture code.
        bool gfx3dGltf = false;
        // gfx3d.fog. Linear distance fog on the built-in pipeline. A program
        // that never calls it carries none of the state or the shader lines.
        bool gfx3dFog = false;
        // gfx3d.mirror. A planar reflection: the world drawn once from the
        // reflected camera, then shown on the glass. Off unless asked for.
        bool gfx3dMirror = false;
        // gfx3d.shadow. A depth picture from the one light, sampled while the
        // camera draws. A program that never calls it carries none of it.
        bool gfx3dShadow = false;
        // gfx3d.lamp. A light with a place and a reach. A program that never
        // calls it carries none of it.
        bool gfx3dLamp = false;
        // gfx3d.glint. A tight highlight toward the camera. A program that
        // never calls it carries none of it.
        bool gfx3dGlint = false;
        // gfx3d.bloom. A soft glow around bright pixels. A program that never
        // calls it carries none of it.
        bool gfx3dBloom = false;
        // gfx3d.rays: shafts of light from the sun. gfx3d.exposure, grade and
        // vignette: how the finished frame is exposed and coloured. A program
        // that never calls them carries none of either.
        bool gfx3dRays = false;
        bool gfx3dGrade = false;
        // gfx3d.use(t, size): textures that repeat by world size.
        bool gfx3dTile = false;
        // gfx3d.relief(h, depth): height images that give a texture depth.
        bool gfx3dRelief = false;
        // gfx3d.merge / merged: shapes kept as one mesh.
        bool gfx3dMerge = false;
        // gfx3d.weather / wind: rain, snow, cloud, fog and lightning.
        bool gfx3dWeather = false;
        // gfx3d.terrain / ground: ground from a height image.
        bool gfx3dTerrain = false;
        // gfx3d.ellipsoid. A squashed sphere, outside the main renderer so a
        // program that only draws round spheres does not carry it.
        bool gfx3dEllipsoid = false;
        // The shader files a program names outright, as vertex/fragment pairs.
        // Vulkan takes SPIR-V and nothing compiles GLSL at runtime there, so
        // NexaC compiles these at build time when it can -- which it can only
        // do for a path written as a literal.
        std::vector<std::pair<std::string, std::string>> gfx3dShaderFiles;
        // Whether the program calls gfx3d.renderer at all. Not a slicing flag:
        // it is how the build can tell that a custom shader was asked for
        // without the one renderer that can compile it.
        bool gfx3dRendererAsked = false;
        // Whether this program names Vulkan in the source, which is the only
        // renderer that wants a .spv. True when any gfx3d.renderer is given a
        // literal that starts with "vulkan". The default window is legacy
        // OpenGL, so a program that never calls gfx3d.renderer leaves this
        // false, and so does one that builds the name at run time.
        bool gfx3dMayUseVulkan = false;
        bool json = false;
        bool result = false;
    };

    void enable(const std::string& path) {
        enabled_.insert(path);
    }

    // A C/C++ header in angle brackets, by the name it was included as. The C standard
    // library's (<string.h>, <cmath>, ...) declare functions that cannot throw. The C++
    // standard library's (<vector>, <fstream>) can, but only through a std:: name, which
    // the transpiler sees in the program (astNamesStd). A .h is read as C, as it is in
    // inline_cpp! (see inlineCppNeedsCxxRuntime). Any other -- <boost/asio.hpp>,
    // <QtCore/QString> -- is a library NexaC cannot read, whose functions may throw C++
    // exceptions of their own for a try/catch of the program to catch.
    void noteCppHeader(const std::string& name) {
        hasCppHeader_ = true;
        static const char* const cStd[] = {"assert", "ctype", "errno", "fenv", "float", "inttypes", "iso646",
                                           "limits", "locale", "math", "signal", "stdarg", "stdbool", "stddef",
                                           "stdint", "stdio", "stdlib", "string", "time", "uchar", "wchar", "wctype"};
        bool isStd = false;
        for (const char* h : cStd) {
            if (name == std::string(h) + ".h" || name == "c" + std::string(h)) isStd = true;
        }
        const bool bare = !name.empty() && name.find_first_of("./") == std::string::npos;
        const bool cHeader = name.size() > 2 && name.compare(name.size() - 2, 2, ".h") == 0;
        if (!isStd && !bare && !cHeader) hasThrowingHeader_ = true;
        // The C++ standard library's own (<cstring>, <fstream>, <vector>) start nothing
        // and need nothing from the C runtime's startup; a header of the program's own or
        // a library's ("mine.h", <SDL2/SDL.h>), or the standard's threads, may.
        static const char* const threads[] = {"thread", "mutex", "future", "condition_variable", "shared_mutex",
                                              "stop_token", "latch", "barrier", "semaphore"};
        bool foreign = !isStd && (name.empty() || name.find_first_of("./") != std::string::npos);
        for (const char* h : threads) {
            if (name == h) foreign = true;
        }
        if (foreign) hasForeignHeader_ = true;
    }

    // A header of the program's own, in quotes: C, which cannot throw, or C++ whose text
    // the parser read (noteCxxRuntime when it throws, noteThrowingHeader when it includes
    // a library that is not read).
    void noteLocalHeader() {
        hasCppHeader_ = true;
        hasForeignHeader_ = true;
    }
    void noteThrowingHeader() {
        hasThrowingHeader_ = true;
    }

    // Whether a header other than the C and C++ standard libraries' was included (see
    // noteCppHeader): only that keeps a program off NexaC's own entry point.
    bool hasForeignHeader() const {
        return hasForeignHeader_;
    }

    // Whether a header was included whose functions may throw C++ exceptions NexaC cannot
    // see (see noteCppHeader); one that can be read and throws sets noteCxxRuntime instead.
    bool hasThrowingHeader() const {
        return hasThrowingHeader_;
    }

    // Some file names the built-in Option[T] (and declares no Option of its own), so
    // the program gets enum Option[T] { Some { value: T; }; None; }.
    bool builtinOption = false;
    // The tuples the program writes, by how many parts: (int, string) is 2. Each
    // gets struct __tupN[A0, ...] { _0: A0; ... }, made once for every file.
    std::set<size_t> tupleArities;

    // Every module the program included, by path. --target checks the std/
    // ones against what the target package says it can support.
    const std::set<std::string>& enabledModules() const {
        return enabled_;
    }

    bool hasCppHeader() const {
        return hasCppHeader_;
    }

    // C and C++ code the program includes (#include "lib.c", a C header's own
    // functions, the lib.cpp beside an #include "lib.hpp"), compiled on its own and
    // linked in. path is the file; text, when set, is what to compile in its place (a
    // header with its static functions renamed); cpp: C++ rather than C.
    struct CUnit {
        std::string path;
        std::string text;
        bool cpp = false;
    };
    void addCUnit(const std::string& path, const std::string& text, bool cpp = false) {
        for (const CUnit& u : cUnits_) {
            if (u.path == path) return;
        }
        cUnits_.push_back({path, text, cpp});
    }
    // C++ the program includes throws, catches or asks for a type at run time: the
    // program is built with exceptions and RTTI, as for such inline_cpp!.
    void noteCxxRuntime() {
        inlineCppNeedsCxxRuntime_ = true;
    }
    const std::vector<CUnit>& cUnits() const {
        return cUnits_;
    }
    // A C file's own main, called from Nexa as <file>.main(): the file's name, and the
    // symbol the C file's main is compiled as.
    void addCMain(const std::string& file, const std::string& symbol) {
        cMains_[file] = symbol;
    }
    const std::map<std::string, std::string>& cMains() const {
        return cMains_;
    }

    bool hasIo() const {
        return enabled_.count("std/io") > 0;
    }

    bool hasOs() const {
        return enabled_.count("std/os") > 0;
    }

    bool hasDll() const {
        return enabled_.count("std/dll") > 0;
    }

    bool hasFile() const {
        return enabled_.count("std/file") > 0;
    }

    bool hasRandom() const {
        return enabled_.count("std/random") > 0;
    }

    bool hasMath() const {
        return enabled_.count("std/math") > 0;
    }

    bool hasPhysics() const {
        return enabled_.count("std/physics") > 0;
    }

    bool hasCrypto() const {
        return enabled_.count("std/crypto") > 0;
    }

    // One include for the whole wire. http.*, tcp.* and udp.* all arrive with
    // #include <std/network>; the prefix on the call is what says which of them
    // a line is speaking, so nothing had to be renamed to put them together.
    bool hasNetwork() const {
        return enabled_.count("std/network") > 0;
    }

    bool hasHttp() const {
        return hasNetwork();
    }

    bool hasTcp() const {
        return hasNetwork();
    }

    bool hasUdp() const {
        return hasNetwork();
    }

    bool hasTime() const {
        return enabled_.count("std/time") > 0;
    }

    // #include <std/inline>: allows inline_cpp! and inline_asm!.
    bool inlineEnabled() const {
        return enabled_.count("std/inline") > 0;
    }

    // The program carries C++ of its own: an inline_cpp! block, seen by the parser. That,
    // not the include, is what costs the name checks, the slim runtime and RTTI -- so a
    // program whose only foreign code is inline_asm! keeps them.
    bool hasInlineCpp() const {
        return inlineCppBlocks_;
    }
    void noteInlineCppBlock(const std::string& body = std::string()) {
        inlineCppBlocks_ = true;
        if (!inlineCppNeedsCxxRuntime_ && inlineCppNeedsCxxRuntime(body)) inlineCppNeedsCxxRuntime_ = true;
    }
    // Whether the program's inline_cpp! needs C++ exceptions or RTTI. Only then is the
    // whole program built with them (and off NexaC's own startup): C++ that is a few
    // extern "C" functions over the C library or the standard headers has no use for
    // them. Compiled without exceptions, a standard-library throw inside such a block
    // aborts with its message, the end an uncaught one came to with them.
    bool inlineCppNeedsCxxRuntime() const {
        return inlineCppNeedsCxxRuntime_;
    }

    // Read from the text: a word that throws, catches or asks for a type at run time,
    // or a header that is neither the system's nor the standard library's (one of the
    // program's own, or a library's under a folder, may throw in its inline code).
    // Comments and literals are skipped, so a word in either costs nothing.
    static bool inlineCppNeedsCxxRuntime(const std::string& s) {
        static const char* const words[] = {"try", "catch", "throw", "dynamic_cast", "typeid", "type_info",
                                            "exception", "exception_ptr", "current_exception",
                                            "rethrow_exception", "set_terminate", "terminate",
                                            "uncaught_exceptions", "nested_exception"};
        const size_t n = s.size();
        size_t i = 0;
        bool lineStart = true;
        while (i < n) {
            const char c = s[i];
            if (c == '/' && i + 1 < n && s[i + 1] == '/') {
                while (i < n && s[i] != '\n') ++i;
                continue;
            }
            if (c == '/' && i + 1 < n && s[i + 1] == '*') {
                const size_t e = s.find("*/", i + 2);
                i = e == std::string::npos ? n : e + 2;
                continue;
            }
            if (c == '\n') { lineStart = true; ++i; continue; }
            if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
            if (c == '#' && lineStart) {
                size_t j = i + 1;
                while (j < n && (s[j] == ' ' || s[j] == '\t')) ++j;
                if (s.compare(j, 7, "include") == 0) {
                    j += 7;
                    while (j < n && (s[j] == ' ' || s[j] == '\t')) ++j;
                    if (j >= n || s[j] != '<') return true;  // "own.h", or a macro
                    const size_t e = s.find('>', j);
                    if (e == std::string::npos) return true;
                    const std::string h = s.substr(j + 1, e - j - 1);
                    const bool cHeader = h.size() > 2 && h.compare(h.size() - 2, 2, ".h") == 0;
                    if (!cHeader && h.find_first_of("./") != std::string::npos) return true;
                    i = e + 1;
                    lineStart = false;
                    continue;
                }
            }
            lineStart = false;
            if (c == '"' || c == '\'') {
                // A raw string's body could hold anything; it is rare enough to stop at.
                if (c == '"' && i > 0 && s[i - 1] == 'R') return true;
                size_t j = i + 1;
                while (j < n && s[j] != c && s[j] != '\n') j += s[j] == '\\' ? 2 : 1;
                i = j + 1;
                continue;
            }
            if (std::isalpha((unsigned char)c) || c == '_') {
                size_t j = i;
                while (j < n && (std::isalnum((unsigned char)s[j]) || s[j] == '_')) ++j;
                const std::string w = s.substr(i, j - i);
                for (const char* k : words) {
                    if (w == k) return true;
                }
                if (w.rfind("__cxa", 0) == 0 || w.rfind("_Unwind", 0) == 0) return true;
                i = j;
                continue;
            }
            ++i;
        }
        return false;
    }

    bool hasThread() const {
        return enabled_.count("std/thread") > 0;
    }
    bool hasTerm() const {
        return enabled_.count("std/term") > 0;
    }

    bool hasGfx() const {
        return enabled_.count("std/gfx") > 0;
    }

    // The 3D window. A separate include from std/gfx rather than a corner of
    // it: a program wants one or the other, and a gfx program should not
    // carry a GL loader it never calls.
    bool hasGfx3d() const {
        return enabled_.count("std/gfx3d") > 0;
    }

    // Widgets and themes on the gfx window. Including it includes std/gfx:
    // there is no ui without the window it draws in.
    bool hasUi() const {
        return enabled_.count("std/ui") > 0;
    }

    bool hasJson() const {
        return enabled_.count("std/json") > 0;
    }

    std::string getCppIncludes(const CppUsage& usage) const {
        std::string out;
        // Emscripten also defines __linux__; check NEXA_WASM before Linux-only headers/syscalls.
        out += "#if defined(__EMSCRIPTEN__) || defined(__wasi__)\n";
        out += "#ifndef NEXA_WASM\n#define NEXA_WASM 1\n#endif\n";
        out += "#endif\n";
        // Winsock 2 ahead of anything that includes <windows.h>, which otherwise brings
        // Winsock 1 with it, and the two disagree (a compiler warning in every program
        // with sockets and a file or os call). <winsock2.h> includes <windows.h> itself.
        if ((hasTcp() && usage.tcp) || (hasUdp() && usage.udp) || (hasHttp() && usage.http && usage.httpServer) ||
            (hasTcp() && usage.upnp) || (hasOs() && usage.osLocalIp)) {
            out += "#if defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(__wasi__)\n#include <winsock2.h>\n#endif\n";
        }
        if (usage.exceptions) {
            out += "#include <stdexcept>\n";
        }
        // A program that can throw -- try/catch/throw, or C++ of its own -- gets Nexa's
        // terminate handler, on every platform and every kind of build. The stock one
        // aborts without flushing stdout, so what the program printed before an uncaught
        // error was lost whenever stdout was a file or a pipe; this one flushes, then says
        // what was thrown. Installed before main; C++ in the program can still set its own.
        if (usage.exceptions || inlineCppNeedsCxxRuntime()) {
            out += "#include <cstdio>\n#include <cstdlib>\n#include <exception>\n#include <string>\n";
            out += "#if defined(__cpp_exceptions)\n"
                   "[[noreturn]] static void __nexa_terminate() {\n"
                   "    std::fflush(stdout);\n"
                   "    if (std::exception_ptr __p = std::current_exception()) {\n"
                   "        try {\n"
                   "            std::rethrow_exception(__p);\n"
                   "        } catch (const std::exception& __e) {\n"
                   "            std::fprintf(stderr, \"Uncaught error: %s\\n\", __e.what());\n"
                   "            std::abort();\n"
                   "        } catch (const std::string& __e) {\n"
                   "            std::fprintf(stderr, \"Uncaught error: %s\\n\", __e.c_str());\n"
                   "            std::abort();\n"
                   "        } catch (const char* __e) {\n"
                   "            if (__e) std::fprintf(stderr, \"Uncaught error: %s\\n\", __e);\n"
                   "            else std::fputs(\"Uncaught error\\n\", stderr);\n"
                   "            std::abort();\n"
                   "        } catch (...) {\n"
                   "        }\n"
                   "    }\n"
                   "    std::fputs(\"Uncaught error\\n\", stderr);\n"
                   "    std::abort();\n"
                   "}\n"
                   "[[maybe_unused]] static const bool __nexa_terminate_set = (std::set_terminate(__nexa_terminate), true);\n"
                   "#endif\n";
            if (usage.wasm) {
                const std::string fl = "static void __nexa_terminate() {\n    std::fflush(stdout);\n";
                const size_t at = out.rfind(fl);
                if (at != std::string::npos) {
                    // abort on wasm is a JavaScript RuntimeError with a stack trace after the
                    // message. exit() cannot stand in: Emscripten exits by throwing, and a
                    // throw out of a terminate handler terminates again. Under node the
                    // process is ended with status 1, what an uncaught error ends with; a
                    // page has no process to end, and aborts.
                    const size_t end = out.find("__nexa_terminate_set", at);
                    for (size_t p = out.find("std::abort();", at); p != std::string::npos && p < end;
                         p = out.find("std::abort();", p)) {
                        out.replace(p, 13, "__nexa_wasm_die();");
                    }
                    out.insert(out.rfind("[[noreturn]] static void __nexa_terminate()", at),
                               "[[noreturn]] static void __nexa_wasm_die() {\n"
                               "    EM_ASM({ if (typeof process == 'object' && process.exit) process.exit(1); });\n"
                               "    std::abort();\n"
                               "}\n");
                    out.insert(out.rfind("#if defined(__cpp_exceptions)\n", at), "#include <emscripten.h>\n");
                }
            }
        }
        if (hasIo() && (usage.ioPrint || usage.ioReadln || usage.ioFlush)) {
            out += "#include <cstdio>\n";
        }
        // Before io.readln, which leaves the key mode os.grepkeys puts a terminal in.
        const bool osKeys = hasOs() && (usage.osGrepKeys || usage.osKeyPressed);
        if (osKeys) out += osKeysPosixCpp();
        if (hasIo() && usage.ioReadln) {
            out += "#include <cstring>\n";
            out += "#include <string>\n";
            // One line from stdin, however long, without its line ending; ""
            // once input has run out, and io.eof() true from then on. (A fixed
            // buffer read into twice split long lines, and at the end handed
            // back whatever the buffer last held.)
            out += "static bool __nexa_io_at_eof = false;\n";
            out += "static std::string __nexa_io_readln() {\n";
            if (osKeys) out += "#if !defined(_WIN32) && !defined(NEXA_WASM)\n  __nexa_os_keys_off();\n#endif\n";
            out += "  fflush(stdout);\n";
            out += "  std::string s;\n";
            out += "  bool any = false;\n";
            out += "  char buf[4096];\n";
            out += "  while (fgets(buf, sizeof(buf), stdin)) {\n";
            out += "    any = true;\n";
            out += "    size_t n = strlen(buf);\n";
            out += "    if (n > 0 && buf[n - 1] == '\\n') { s.append(buf, n - 1); break; }\n";
            out += "    s.append(buf, n);\n";
            out += "  }\n";
            out += "  if (!any) __nexa_io_at_eof = true;\n";
            out += "  if (!s.empty() && s.back() == '\\r') s.pop_back();\n";
            out += "  return s;\n";
            out += "}\n";
            out += "static bool __nexa_io_eof() { return __nexa_io_at_eof; }\n";
        }
        if (hasIo() && usage.ioGetline) {
            out += "#include <string>\n";
            out += "static std::string __nexa_io_getline(const std::string& src, int lineNo) {\n";
            out += "  if (lineNo < 1) return \"\";\n";
            out += "  size_t start = 0;\n";
            out += "  int cur = 1;\n";
            out += "  while (cur < lineNo) {\n";
            out += "    size_t nl = src.find('\\n', start);\n";
            out += "    if (nl == std::string::npos) return \"\";\n";
            out += "    start = nl + 1;\n";
            out += "    cur++;\n";
            out += "  }\n";
            out += "  size_t end = src.find('\\n', start);\n";
            out += "  std::string line = (end == std::string::npos) ? src.substr(start) : src.substr(start, end - start);\n";
            out += "  if (!line.empty() && line.back() == '\\r') line.pop_back();\n";
            out += "  return line;\n";
            out += "}\n";
            out += "static std::string __nexa_io_getline_by_key(const std::string& src, const std::string& key) {\n";
            out += "  if (key.empty()) return \"\";\n";
            out += "  size_t pos = 0;\n";
            out += "  while (pos <= src.size()) {\n";
            out += "    size_t end = src.find('\\n', pos);\n";
            out += "    std::string line = (end == std::string::npos) ? src.substr(pos) : src.substr(pos, end - pos);\n";
            out += "    if (!line.empty() && line.back() == '\\r') line.pop_back();\n";
            out += "    size_t i = 0;\n";
            out += "    while (i < line.size() && (line[i] == ' ' || line[i] == '\\t')) i++;\n";
            out += "    if (line.compare(i, key.size(), key) == 0) {\n";
            out += "      size_t j = i + key.size();\n";
            out += "      while (j < line.size() && (line[j] == ' ' || line[j] == '\\t')) j++;\n";
            out += "      if (j < line.size() && line[j] == ':') {\n";
            out += "        return line.substr(i);\n";
            out += "      }\n";
            out += "    }\n";
            out += "    if (end == std::string::npos) break;\n";
            out += "    pos = end + 1;\n";
            out += "  }\n";
            out += "  return \"\";\n";
            out += "}\n";
        }
        if (hasIo() && (usage.ioToInt || usage.ioToFloat || usage.ioParseInt || usage.ioParseFloat)) {
            out += "#include <string>\n";
            out += "#include <cerrno>\n#include <climits>\n#include <cstdlib>\n";
        }
        if (hasIo() && usage.ioToInt) {
            // std::stoi without its exceptions: the same strtol and range checks, 0 on failure
            out += "static int __nexa_to_int(const std::string& s) { errno = 0; char* e = nullptr; "
                   "long v = std::strtol(s.c_str(), &e, 10); "
                   "if (e == s.c_str() || errno == ERANGE || v < INT_MIN || v > INT_MAX) return 0; return (int)v; }\n";
        }
        if (hasIo() && usage.ioToFloat) {
            // io.to_float: the same leniency -- a leading number is read, 0.0 when
            // there is none or it does not fit.
            out += "static double __nexa_to_float(const std::string& s) { errno = 0; char* e = nullptr; "
                   "double v = std::strtod(s.c_str(), &e); "
                   "if (e == s.c_str() || errno == ERANGE) return 0.0; return v; }\n";
        }
        if (hasOs() && (usage.osSystem || usage.osExec || usage.osGetenv || usage.osLock ||
                        usage.osShutdown || usage.osReboot || usage.osSuspend ||
                        usage.osLogout || usage.osAudio || usage.osBrightnessSet || usage.osBrightnessGet ||
                        usage.osClipSet || usage.osClipGet || usage.osDesktop || usage.osNotify || usage.osPlay || usage.osExit ||
                        usage.osSetenv || usage.osHome || usage.osUsername || usage.osSpawn ||
                        usage.osTempDir || usage.osWhich || usage.osInfo)) {
            out += "#include <cstdlib>\n";
        }
        if (hasOs() && (usage.osSystem || usage.osExec)) {
            out += "#include <cstdio>\n";
        }
        if (hasOs() && (usage.osGetenv || usage.osExec || usage.osPlatform || usage.osExeDir || usage.osMessageBox || usage.osGrepKeys ||
                        usage.osHostname || usage.osUsername || usage.osHome || usage.osSetenv || usage.osSpawn ||
                        usage.osTempDir || usage.osArch || usage.osWhich || usage.osCwd || usage.osInfo ||
                        usage.osLoad || usage.osPlay || usage.osInjectDll || usage.osInject || usage.osLocalIp)) {
            out += "#include <string>\n";
        }
        if (hasOs() && usage.osSpawn) {
            out += "#include <vector>\n";
            out += "#if defined(NEXA_WASM)\n";
            out += "#elif defined(_WIN32)\n#include <windows.h>\n#else\n#include <unistd.h>\n#include <sys/wait.h>\n#include <signal.h>\n#endif\n";
            out += "static int __nexa_os_wait_status_code(int st) {\n";
            out += "#if !defined(_WIN32) && !defined(NEXA_WASM)\n";
            out += "  if (WIFEXITED(st)) return WEXITSTATUS(st);\n";
            out += "  if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);\n";
            out += "#endif\n";
            out += "  (void)st; return -1;\n";
            out += "}\n";
            out += "#ifdef _WIN32\n";
            out += "struct __nexa_os_child { int pid; HANDLE h; };\n";
            out += "static std::vector<__nexa_os_child> __nexa_os_children;\n";
            out += "static HANDLE __nexa_os_take_child(int pid) {\n";
            out += "  for (size_t i = 0; i < __nexa_os_children.size(); ++i) {\n";
            out += "    if (__nexa_os_children[i].pid == pid) {\n";
            out += "      HANDLE h = __nexa_os_children[i].h;\n";
            out += "      __nexa_os_children.erase(__nexa_os_children.begin() + i);\n";
            out += "      return h;\n";
            out += "    }\n";
            out += "  }\n";
            out += "  return NULL;\n";
            out += "}\n";
            out += "static HANDLE __nexa_os_open_child(int pid, DWORD access) {\n";
            out += "  HANDLE h = __nexa_os_take_child(pid);\n";
            out += "  if (h) return h;\n";
            out += "  h = OpenProcess(access, FALSE, (DWORD)pid);\n";
            out += "  return h;\n";
            out += "}\n";
            out += "#endif\n";
            out += "static int __nexa_os_spawn(const std::vector<std::string>& args, const std::string& cwd, int do_wait) {\n";
            out += "  if (args.empty() || args[0].empty()) return do_wait ? -1 : 0;\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  (void)cwd; (void)args; return do_wait ? -1 : 0;\n";
            out += "#elif defined(_WIN32)\n";
            out += "  auto append_arg = [](std::string& cmd, const std::string& arg) {\n";
            out += "    if (!cmd.empty()) cmd.push_back(' ');\n";
            out += "    if (arg.empty()) { cmd += \"\\\"\\\"\"; return; }\n";
            out += "    bool need = false;\n";
            out += "    for (char c : arg) { if (c == ' ' || c == '\\t' || c == '\"') { need = true; break; } }\n";
            out += "    if (!need) { cmd += arg; return; }\n";
            out += "    cmd.push_back('\"');\n";
            out += "    for (char c : arg) { if (c == '\"') cmd += '\\\\'; cmd += c; }\n";
            out += "    cmd.push_back('\"');\n";
            out += "  };\n";
            out += "  std::string cmdline;\n";
            out += "  for (const auto& a : args) append_arg(cmdline, a);\n";
            out += "  std::vector<char> buf(cmdline.begin(), cmdline.end());\n";
            out += "  buf.push_back('\\0');\n";
            out += "  STARTUPINFOA si; ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);\n";
            out += "  PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));\n";
            out += "  const char* dir = cwd.empty() ? NULL : cwd.c_str();\n";
            out += "  BOOL ok = CreateProcessA(NULL, buf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, dir, &si, &pi);\n";
            out += "  if (!ok) return do_wait ? -1 : 0;\n";
            out += "  CloseHandle(pi.hThread);\n";
            out += "  if (do_wait) {\n";
            out += "    WaitForSingleObject(pi.hProcess, INFINITE);\n";
            out += "    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code);\n";
            out += "    CloseHandle(pi.hProcess);\n";
            out += "    return (int)code;\n";
            out += "  }\n";
            out += "  __nexa_os_children.push_back({(int)pi.dwProcessId, pi.hProcess});\n";
            out += "  return (int)pi.dwProcessId;\n";
            out += "#else\n";
            out += "  std::vector<char*> argv;\n";
            out += "  argv.reserve(args.size() + 1);\n";
            out += "  for (const auto& s : args) argv.push_back(const_cast<char*>(s.c_str()));\n";
            out += "  argv.push_back(nullptr);\n";
            out += "  fflush(NULL);\n";
            out += "  pid_t pid = fork();\n";
            out += "  if (pid < 0) return do_wait ? -1 : 0;\n";
            out += "  if (pid == 0) {\n";
            out += "    if (!cwd.empty() && chdir(cwd.c_str()) != 0) _exit(127);\n";
            out += "    execvp(argv[0], argv.data());\n";
            out += "    _exit(127);\n";
            out += "  }\n";
            out += "  if (do_wait) {\n";
            out += "    int st = 0;\n";
            out += "    if (waitpid(pid, &st, 0) < 0) return -1;\n";
            out += "    return __nexa_os_wait_status_code(st);\n";
            out += "  }\n";
            out += "  return (int)pid;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_wait(int pid) {\n";
            out += "  if (pid <= 0) return -1;\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  (void)pid; return -1;\n";
            out += "#elif defined(_WIN32)\n";
            out += "  HANDLE h = __nexa_os_open_child(pid, SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION);\n";
            out += "  if (!h) h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, (DWORD)pid);\n";
            out += "  if (!h) return -1;\n";
            out += "  if (WaitForSingleObject(h, INFINITE) != WAIT_OBJECT_0) { CloseHandle(h); return -1; }\n";
            out += "  DWORD code = 0; GetExitCodeProcess(h, &code);\n";
            out += "  CloseHandle(h);\n";
            out += "  return (int)code;\n";
            out += "#else\n";
            out += "  int st = 0;\n";
            out += "  if (waitpid((pid_t)pid, &st, 0) < 0) return -1;\n";
            out += "  return __nexa_os_wait_status_code(st);\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_kill(int pid) {\n";
            out += "  if (pid <= 0) return 0;\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  (void)pid; return 0;\n";
            out += "#elif defined(_WIN32)\n";
            out += "  HANDLE stored = __nexa_os_take_child(pid);\n";
            out += "  HANDLE h = stored ? stored : OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)pid);\n";
            out += "  if (!h) return 0;\n";
            out += "  BOOL ok = TerminateProcess(h, 1);\n";
            out += "  CloseHandle(h);\n";
            out += "  return ok ? 1 : 0;\n";
            out += "#else\n";
            out += "  return (kill((pid_t)pid, SIGTERM) == 0) ? 1 : 0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osInjectDll) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#endif\n";
            out += "static std::string __nexa_os_inject_dll_path(const std::string& path) {\n";
            out += "  if (path.empty()) return path;\n";
            out += "#ifdef _WIN32\n";
            out += "  if (path.size() >= 2 && path[1] == ':') return path;\n";
            out += "  if (path.size() >= 2 && path[0] == '\\\\' && path[1] == '\\\\') return path;\n";
            out += "  char buf[4096];\n";
            out += "  if (!GetModuleFileNameA(NULL, buf, sizeof(buf))) return path;\n";
            out += "  std::string exe(buf);\n";
            out += "  size_t sep = exe.find_last_of(\"/\\\\\");\n";
            out += "  if (sep == std::string::npos) return path;\n";
            out += "  return exe.substr(0, sep + 1) + path;\n";
            out += "#else\n";
            out += "  if (!path.empty() && path[0] == '/') return path;\n";
            out += "  return path;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_inject_dll(int pid, const std::string& path) {\n";
            out += "#ifdef _WIN32\n";
            out += "  std::string full = __nexa_os_inject_dll_path(path);\n";
            out += "  if (pid <= 0 || full.empty()) return 0;\n";
            out += "  DWORD access = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | "
                   "PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ;\n";
            out += "  HANDLE h = OpenProcess(access, FALSE, (DWORD)pid);\n";
            out += "  if (!h) {\n";
            out += "    access = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | "
                   "PROCESS_VM_OPERATION | PROCESS_VM_WRITE;\n";
            out += "    h = OpenProcess(access, FALSE, (DWORD)pid);\n";
            out += "  }\n";
            out += "  if (!h) return 0;\n";
            out += "  size_t len = full.size() + 1;\n";
            out += "  void* remote = VirtualAllocEx(h, NULL, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);\n";
            out += "  if (!remote) { CloseHandle(h); return 0; }\n";
            out += "  SIZE_T n = 0;\n";
            out += "  if (!WriteProcessMemory(h, remote, full.c_str(), len, &n) || n != len) {\n";
            out += "    VirtualFreeEx(h, remote, 0, MEM_RELEASE); CloseHandle(h); return 0;\n";
            out += "  }\n";
            out += "  HMODULE k32 = GetModuleHandleA(\"kernel32.dll\");\n";
            out += "  FARPROC loadLib = k32 ? GetProcAddress(k32, \"LoadLibraryA\") : NULL;\n";
            out += "  if (!loadLib) {\n";
            out += "    VirtualFreeEx(h, remote, 0, MEM_RELEASE); CloseHandle(h); return 0;\n";
            out += "  }\n";
            out += "  HANDLE thr = CreateRemoteThread(h, NULL, 0, (LPTHREAD_START_ROUTINE)loadLib, remote, 0, NULL);\n";
            out += "  if (!thr) {\n";
            out += "    VirtualFreeEx(h, remote, 0, MEM_RELEASE); CloseHandle(h); return 0;\n";
            out += "  }\n";
            out += "  // The remote thread reads `remote` until LoadLibraryA returns.\n";
            out += "  // A timeout leaves STILL_ACTIVE (259), which is not a module\n";
            out += "  // handle. Freeing the path then makes it load a freed string,\n";
            out += "  // so a load that has not finished is a failure and the buffer stays.\n";
            out += "  DWORD waited = WaitForSingleObject(thr, 30000);\n";
            out += "  DWORD mod = 0;\n";
            out += "  if (waited == WAIT_OBJECT_0) {\n";
            out += "    GetExitCodeThread(thr, &mod);\n";
            out += "    VirtualFreeEx(h, remote, 0, MEM_RELEASE);\n";
            out += "  }\n";
            out += "  CloseHandle(thr);\n";
            out += "  CloseHandle(h);\n";
            out += "  return (waited == WAIT_OBJECT_0 && mod != 0) ? 1 : 0;\n";
            out += "#else\n";
            out += "  (void)pid; (void)path; return 0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osAllocConsole) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#endif\n";
            out += "#include <cstdio>\n";
            out += "static int __nexa_os_alloc_console() {\n";
            out += "#ifdef _WIN32\n";
            out += "  if (GetConsoleWindow()) return 1;\n";
            out += "  HANDLE outH = GetStdHandle(STD_OUTPUT_HANDLE);\n";
            out += "  if (outH && outH != INVALID_HANDLE_VALUE) return 1;\n";
            out += "  if (AttachConsole(ATTACH_PARENT_PROCESS)) {\n";
            out += "    (void)freopen(\"CONOUT$\", \"w\", stdout);\n";
            out += "    (void)freopen(\"CONOUT$\", \"w\", stderr);\n";
            out += "    (void)freopen(\"CONIN$\", \"r\", stdin);\n";
            out += "    return 1;\n";
            out += "  }\n";
            out += "  if (!AllocConsole()) return 0;\n";
            out += "  (void)freopen(\"CONOUT$\", \"w\", stdout);\n";
            out += "  (void)freopen(\"CONOUT$\", \"w\", stderr);\n";
            out += "  (void)freopen(\"CONIN$\", \"r\", stdin);\n";
            out += "  return 1;\n";
            out += "#else\n";
            out += "  return 0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && (usage.osHostname || usage.osUsername)) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#else\n#include <unistd.h>\n#endif\n";
        }
        if (hasOs() && usage.osExec) {
            out += "static std::string __nexa_os_exec(const std::string& cmd) {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  (void)cmd; return std::string();\n";
            out += "#else\n";
            out += "  std::string result; char buf[4096]; size_t n;\n";
            out += "#ifdef _WIN32\n";
            out += "  FILE* p = _popen(cmd.c_str(), \"r\");\n";
            out += "#else\n";
            out += "  FILE* p = popen(cmd.c_str(), \"r\");\n";
            out += "#endif\n";
            out += "  if (!p) return std::string();\n";
            out += "  while ((n = fread(buf, 1, sizeof(buf), p)) > 0) result.append(buf, n);\n";
            out += "#ifdef _WIN32\n";
            out += "  _pclose(p);\n";
            out += "#else\n";
            out += "  pclose(p);\n";
            out += "#endif\n";
            out += "  return result;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osGetProcessId) {
            out += "#include <string>\n";
            out += "#ifdef _WIN32\n#include <windows.h>\n#include <tlhelp32.h>\n#else\n#include <unistd.h>\n#endif\n";
        }
        if (hasOs() && usage.osExeDir) {
            out += "#ifdef __linux__\n#include <unistd.h>\n#endif\n";
            out += "#ifdef __APPLE__\n#include <mach-o/dyld.h>\n#endif\n";
        }
        if (hasOs() && (usage.osWindowControl || usage.osMessageBox || usage.osExeDir)) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#endif\n";
        }
        if (hasOs() && (usage.osGrepKeys || usage.osKeyPressed)) {
            out += "#ifdef _WIN32\n#include <conio.h>\n#endif\n";
        }
        if (hasOs() && usage.osPlatform) {
            out += "static std::string __nexa_os_platform() {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  return \"wasm\";\n";
            out += "#elif defined(_WIN32)\n";
            out += "  return \"windows\";\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  return \"darwin\";\n";
            out += "#elif defined(__linux__)\n";
            out += "  return \"linux\";\n";
            out += "#else\n";
            out += "  return \"unknown\";\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osExit) {
            out += "static void __nexa_os_exit(int code) { std::exit(code); }\n";
        }
        if (hasOs() && usage.osHostname) {
            out += "static std::string __nexa_os_hostname() {\n";
            out += "#ifdef _WIN32\n";
            out += "  char buf[256]; DWORD n = (DWORD)sizeof(buf);\n";
            out += "  if (GetComputerNameA(buf, &n)) return std::string(buf);\n";
            out += "  return std::string();\n";
            out += "#else\n";
            out += "  char buf[256];\n";
            out += "  if (gethostname(buf, sizeof(buf)) == 0) { buf[sizeof(buf)-1] = 0; return std::string(buf); }\n";
            out += "  return std::string();\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osLocalIp) {
            // os.local_ip: the address this machine has on its network, found by
            // asking the OS which of its addresses it would send from to reach
            // the internet. A UDP connect only picks the route; no packet goes
            // out. "" when there is no network to be on.
            out += R"NEXA_LOCALIP(
#if defined(NEXA_WASM)
static std::string __nexa_os_local_ip() { return std::string(); }
#else
#include <cstring>
#ifndef _WIN32
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif
static std::string __nexa_os_local_ip() {
#ifdef _WIN32
  static int started = 0;
  if (!started) {
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return std::string();
    started = 1;
  }
  SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s == INVALID_SOCKET) return std::string();
#else
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s < 0) return std::string();
#endif
  struct sockaddr_in to;
  memset(&to, 0, sizeof(to));
  to.sin_family = AF_INET;
  to.sin_port = htons(53);
  to.sin_addr.s_addr = htonl(0x08080808u);
  char text[16];
  text[0] = 0;
  if (connect(s, (struct sockaddr*)&to, (int)sizeof(to)) == 0) {
    struct sockaddr_in me;
    memset(&me, 0, sizeof(me));
#ifdef _WIN32
    int len = (int)sizeof(me);
#else
    socklen_t len = (socklen_t)sizeof(me);
#endif
    if (getsockname(s, (struct sockaddr*)&me, &len) == 0 && me.sin_addr.s_addr != 0) {
      const unsigned char* b = (const unsigned char*)&me.sin_addr;
      int n = 0;
      for (int i = 0; i < 4; i++) {
        if (i) text[n++] = '.';
        unsigned v = b[i];
        if (v >= 100) text[n++] = (char)('0' + v / 100);
        if (v >= 10) text[n++] = (char)('0' + v / 10 % 10);
        text[n++] = (char)('0' + v % 10);
      }
      text[n] = 0;
    }
  }
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
  return std::string(text);
}
#endif
)NEXA_LOCALIP";
        }
        if (hasOs() && usage.osUsername) {
            out += "static std::string __nexa_os_username() {\n";
            out += "#ifdef _WIN32\n";
            out += "  char buf[256]; DWORD n = (DWORD)sizeof(buf);\n";
            out += "  if (GetUserNameA(buf, &n)) return std::string(buf);\n";
            out += "  const char* e = std::getenv(\"USERNAME\");\n";
            out += "  return e ? std::string(e) : std::string();\n";
            out += "#elif defined(NEXA_WASM)\n";
            out += "  const char* e = std::getenv(\"USER\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  e = std::getenv(\"LOGNAME\");\n";
            out += "  return (e && e[0]) ? std::string(e) : std::string();\n";
            out += "#else\n";
            out += "  const char* e = std::getenv(\"USER\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  e = std::getenv(\"LOGNAME\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  char* login = getlogin();\n";
            out += "  return login ? std::string(login) : std::string();\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osHome) {
            out += "static std::string __nexa_os_home() {\n";
            out += "#ifdef _WIN32\n";
            out += "  const char* e = std::getenv(\"USERPROFILE\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  const char* d = std::getenv(\"HOMEDRIVE\");\n";
            out += "  const char* p = std::getenv(\"HOMEPATH\");\n";
            out += "  if (d && p) return std::string(d) + std::string(p);\n";
            out += "  return std::string();\n";
            out += "#else\n";
            out += "  const char* e = std::getenv(\"HOME\");\n";
            out += "  return e ? std::string(e) : std::string();\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osSetenv) {
            out += "static void __nexa_os_setenv(const std::string& name, const std::string& value) {\n";
            out += "#ifdef _WIN32\n";
            out += "  _putenv_s(name.c_str(), value.c_str());\n";
            out += "#else\n";
            out += "  setenv(name.c_str(), value.c_str(), 1);\n";
            out += "#endif\n";
            out += "}\n";
            out += "static void __nexa_os_unsetenv(const std::string& name) {\n";
            out += "#ifdef _WIN32\n";
            out += "  _putenv_s(name.c_str(), \"\");\n";
            out += "#else\n";
            out += "  unsetenv(name.c_str());\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osGetProcessId) {
            out += "static std::string __nexa_ascii_lower(const std::string& s) {\n";
            out += "  std::string t = s;\n";
            out += "  for (size_t i = 0; i < t.size(); ++i) {\n";
            out += "    unsigned char c = static_cast<unsigned char>(t[i]);\n";
            out += "    if (c >= 'A' && c <= 'Z') t[i] = static_cast<char>(c - 'A' + 'a');\n";
            out += "  }\n";
            out += "  return t;\n";
            out += "}\n";
            out += "static int __nexa_os_getprocessid() {\n";
            out += "#ifdef _WIN32\n";
            out += "  return static_cast<int>(GetCurrentProcessId());\n";
            out += "#else\n";
            out += "  return static_cast<int>(getpid());\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_getprocessid_by_name(const std::string& name) {\n";
            out += "#ifdef _WIN32\n";
            out += "  std::string target = __nexa_ascii_lower(name);\n";
            out += "  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);\n";
            out += "  if (snap == INVALID_HANDLE_VALUE) return 0;\n";
            out += "  PROCESSENTRY32 pe; pe.dwSize = sizeof(pe);\n";
            out += "  if (Process32First(snap, &pe)) {\n";
            out += "    do {\n";
            out += "#ifdef UNICODE\n";
            out += "      char exe[260];\n";
            out += "      int n = WideCharToMultiByte(CP_UTF8, 0, pe.szExeFile, -1, exe, sizeof(exe), NULL, NULL);\n";
            out += "      std::string proc = (n > 0) ? std::string(exe) : std::string();\n";
            out += "#else\n";
            out += "      std::string proc = std::string(pe.szExeFile);\n";
            out += "#endif\n";
            out += "      if (__nexa_ascii_lower(proc) == target) {\n";
            out += "        CloseHandle(snap);\n";
            out += "        return static_cast<int>(pe.th32ProcessID);\n";
            out += "      }\n";
            out += "    } while (Process32Next(snap, &pe));\n";
            out += "  }\n";
            out += "  CloseHandle(snap);\n";
            out += "  return 0;\n";
            out += "#else\n";
            out += "  (void)name;\n";
            out += "  return 0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osInject) {
            out += "static int __nexa_os_inject(const std::string& process, const std::string& dll) {\n";
            out += "  int pid = __nexa_os_getprocessid_by_name(process);\n";
            out += "  if (pid <= 0) return 0;\n";
            out += "  return __nexa_os_inject_dll(pid, dll);\n";
            out += "}\n";
        }
        if (hasOs() && usage.osExeDir) {
            out += "static std::string __nexa_exe_dir() {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  return \"./\";\n";
            out += "#elif defined(__linux__)\n";
            out += "  char buf[4096]; ssize_t n = readlink(\"/proc/self/exe\", buf, sizeof(buf)-1);\n";
            out += "  if (n > 0) { buf[n]=0; std::string s(buf); size_t p=s.find_last_of('/'); return p!=std::string::npos ? s.substr(0,p+1) : \"./\"; }\n";
            out += "#elif defined(_WIN32)\n";
            out += "  char buf[4096]; if (GetModuleFileNameA(NULL, buf, sizeof(buf))) {\n";
            out += "    std::string s(buf); size_t p=s.find_last_of(\"/\\\\\"); return p!=std::string::npos ? s.substr(0,p+1) : \".\\\\\"; }\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  char buf[4096]; uint32_t sz=sizeof(buf); if (_NSGetExecutablePath(buf,&sz)==0) {\n";
            out += "    std::string s(buf); size_t p=s.find_last_of('/'); return p!=std::string::npos ? s.substr(0,p+1) : \"./\"; }\n";
            out += "#endif\n";
            out += "  return \"./\";\n";
            out += "}\n";
            out += "static std::string __nexa_os_executable() {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  return std::string();\n";
            out += "#elif defined(__linux__)\n";
            out += "  char buf[4096]; ssize_t n = readlink(\"/proc/self/exe\", buf, sizeof(buf)-1);\n";
            out += "  if (n > 0) { buf[n]=0; return std::string(buf); }\n";
            out += "#elif defined(_WIN32)\n";
            out += "  char buf[4096]; DWORD n = GetModuleFileNameA(NULL, buf, sizeof(buf));\n";
            out += "  if (n) return std::string(buf);\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  char buf[4096]; uint32_t sz=sizeof(buf); if (_NSGetExecutablePath(buf,&sz)==0) return std::string(buf);\n";
            out += "#endif\n";
            out += "  return std::string();\n";
            out += "}\n";
        }
        if (hasOs() && usage.osTempDir) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#endif\n";
            out += "static std::string __nexa_os_tempdir() {\n";
            out += "#ifdef _WIN32\n";
            out += "  char buf[MAX_PATH+1];\n";
            out += "  DWORD n = GetTempPathA((DWORD)sizeof(buf), buf);\n";
            out += "  if (n == 0 || n >= sizeof(buf)) return std::string();\n";
            out += "  std::string s(buf);\n";
            out += "  while (!s.empty() && (s.back()=='\\\\' || s.back()=='/')) s.pop_back();\n";
            out += "  return s;\n";
            out += "#else\n";
            out += "  const char* e = std::getenv(\"TMPDIR\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  e = std::getenv(\"TMP\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  e = std::getenv(\"TEMP\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  return \"/tmp\";\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osArch) {
            out += "static std::string __nexa_os_arch() {\n";
            out += "#if defined(__wasm64__)\n";
            out += "  return \"wasm64\";\n";
            out += "#elif defined(__wasm32__) || defined(__wasm__)\n";
            out += "  return \"wasm32\";\n";
            out += "#elif defined(_M_X64) || defined(__x86_64__)\n";
            out += "  return \"x86_64\";\n";
            out += "#elif defined(_M_IX86) || defined(__i386__)\n";
            out += "  return \"x86\";\n";
            out += "#elif defined(_M_ARM64) || defined(__aarch64__)\n";
            out += "  return \"arm64\";\n";
            out += "#elif defined(_M_ARM) || defined(__arm__)\n";
            out += "  return \"arm\";\n";
            out += "#else\n";
            out += "  return \"unknown\";\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osCpuCount) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#else\n#include <unistd.h>\n#endif\n";
            out += "static int __nexa_os_cpu_count() {\n";
            out += "#ifdef _WIN32\n";
            out += "  SYSTEM_INFO si; GetSystemInfo(&si);\n";
            out += "  int n = (int)si.dwNumberOfProcessors;\n";
            out += "  return n > 0 ? n : 1;\n";
            out += "#else\n";
            out += "  long n = sysconf(_SC_NPROCESSORS_ONLN);\n";
            out += "  return n > 0 ? (int)n : 1;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osWhich) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#else\n#include <unistd.h>\n#endif\n";
            out += "static int __nexa_os_path_is_exe(const std::string& p) {\n";
            out += "#ifdef _WIN32\n";
            out += "  DWORD a = GetFileAttributesA(p.c_str());\n";
            out += "  if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) return 0;\n";
            out += "  return 1;\n";
            out += "#else\n";
            out += "  return (access(p.c_str(), X_OK) == 0) ? 1 : 0;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_which(const std::string& name) {\n";
            out += "  if (name.empty()) return std::string();\n";
            out += "  auto has_sep = [](const std::string& s) {\n";
            out += "    for (char c : s) { if (c=='/' || c=='\\\\') return true; }\n";
            out += "    return false;\n";
            out += "  };\n";
            out += "#ifdef _WIN32\n";
            out += "  auto try_one = [&](const std::string& p) -> std::string {\n";
            out += "    if (__nexa_os_path_is_exe(p)) return p;\n";
            out += "    std::string ext = std::getenv(\"PATHEXT\") ? std::string(std::getenv(\"PATHEXT\")) : std::string(\".COM;.EXE;.BAT;.CMD\");\n";
            out += "    size_t i = 0;\n";
            out += "    while (i <= ext.size()) {\n";
            out += "      size_t j = ext.find(';', i);\n";
            out += "      if (j == std::string::npos) j = ext.size();\n";
            out += "      std::string e = ext.substr(i, j - i);\n";
            out += "      if (!e.empty() && p.size() >= e.size()) {\n";
            out += "        /* already has this suffix? skip extra if name already includes ext */\n";
            out += "      }\n";
            out += "      if (!e.empty() && __nexa_os_path_is_exe(p + e)) return p + e;\n";
            out += "      if (j == ext.size()) break;\n";
            out += "      i = j + 1;\n";
            out += "    }\n";
            out += "    return std::string();\n";
            out += "  };\n";
            out += "  if (has_sep(name)) return try_one(name);\n";
            out += "  std::string found = try_one(name);\n";
            out += "  if (!found.empty()) return found;\n";
            out += "  const char* path = std::getenv(\"PATH\");\n";
            out += "  if (!path) return std::string();\n";
            out += "  std::string ps(path);\n";
            out += "  size_t i = 0;\n";
            out += "  while (i <= ps.size()) {\n";
            out += "    size_t j = ps.find(';', i);\n";
            out += "    if (j == std::string::npos) j = ps.size();\n";
            out += "    std::string dir = ps.substr(i, j - i);\n";
            out += "    if (!dir.empty()) {\n";
            out += "      char last = dir.back();\n";
            out += "      std::string cand = dir + ((last=='\\\\' || last=='/') ? std::string() : std::string(\"\\\\\")) + name;\n";
            out += "      found = try_one(cand);\n";
            out += "      if (!found.empty()) return found;\n";
            out += "    }\n";
            out += "    if (j == ps.size()) break;\n";
            out += "    i = j + 1;\n";
            out += "  }\n";
            out += "  return std::string();\n";
            out += "#else\n";
            out += "  if (has_sep(name)) return __nexa_os_path_is_exe(name) ? name : std::string();\n";
            out += "  if (__nexa_os_path_is_exe(name)) return name;\n";
            out += "  const char* path = std::getenv(\"PATH\");\n";
            out += "  if (!path) return std::string();\n";
            out += "  std::string ps(path);\n";
            out += "  size_t i = 0;\n";
            out += "  while (i <= ps.size()) {\n";
            out += "    size_t j = ps.find(':', i);\n";
            out += "    if (j == std::string::npos) j = ps.size();\n";
            out += "    std::string dir = ps.substr(i, j - i);\n";
            out += "    if (!dir.empty()) {\n";
            out += "      std::string cand = dir;\n";
            out += "      if (cand.back() != '/') cand.push_back('/');\n";
            out += "      cand += name;\n";
            out += "      if (__nexa_os_path_is_exe(cand)) return cand;\n";
            out += "    }\n";
            out += "    if (j == ps.size()) break;\n";
            out += "    i = j + 1;\n";
            out += "  }\n";
            out += "  return std::string();\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osCwd) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#else\n#include <unistd.h>\n#endif\n";
            out += "static std::string __nexa_os_cwd() {\n";
            out += "#ifdef _WIN32\n";
            out += "  DWORD n = GetCurrentDirectoryA(0, NULL);\n";
            out += "  if (!n) return std::string();\n";
            out += "  std::string s(n, 0);\n";
            out += "  DWORD m = GetCurrentDirectoryA(n, &s[0]);\n";
            out += "  if (!m) return std::string();\n";
            out += "  if (m < n) s.resize(m);\n";
            out += "  return s;\n";
            out += "#else\n";
            out += "  char buf[4096];\n";
            out += "  if (!getcwd(buf, sizeof(buf))) return std::string();\n";
            out += "  return std::string(buf);\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_chdir(const std::string& path) {\n";
            out += "#ifdef _WIN32\n";
            out += "  return SetCurrentDirectoryA(path.c_str()) ? 1 : 0;\n";
            out += "#else\n";
            out += "  return chdir(path.c_str()) == 0 ? 1 : 0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osMem) {
            // The RAM this program holds now (its working set / resident size) and the most
            // it has held. 0 where the system cannot say.
            out += "#include <cstddef>\n";
            out += "#if defined(NEXA_WASM)\n";
            out += "#ifdef __EMSCRIPTEN__\n#include <emscripten.h>\n#endif\n";
            out += "#elif defined(_WIN32)\n#include <windows.h>\n#include <psapi.h>\n";
            out += "#elif defined(__APPLE__)\n#include <sys/resource.h>\n#include <mach/mach.h>\n";
            out += "#else\n#include <sys/resource.h>\n#include <fcntl.h>\n#include <unistd.h>\n#endif\n";
            out += "static std::size_t __nexa_os_used_mem() {\n";
            out += "#if defined(NEXA_WASM)\n";
            out += "#ifdef __EMSCRIPTEN__\n";
            out += "  return (std::size_t)EM_ASM_INT({ return HEAP8.length; });\n";
            out += "#else\n";
            out += "  return (std::size_t)(__builtin_wasm_memory_size(0) * 65536u);\n";
            out += "#endif\n";
            out += "#elif defined(_WIN32)\n";
            out += "  PROCESS_MEMORY_COUNTERS pmc;\n";
            out += "  if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return 0;\n";
            out += "  return (std::size_t)pmc.WorkingSetSize;\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  mach_task_basic_info_data_t ti; mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;\n";
            out += "  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&ti, &n) != KERN_SUCCESS) return 0;\n";
            out += "  return (std::size_t)ti.resident_size;\n";
            out += "#elif defined(__linux__)\n";
            // statm's second number is the resident pages. read(), not stdio: one small file.
            out += "  char b[128]; int fd = open(\"/proc/self/statm\", O_RDONLY);\n";
            out += "  if (fd < 0) return 0;\n";
            out += "  long n = read(fd, b, sizeof(b) - 1); close(fd);\n";
            out += "  if (n <= 0) return 0;\n";
            out += "  b[n] = 0; const char* p = b;\n";
            out += "  while (*p && *p != ' ') p++;\n";
            out += "  std::size_t pages = 0;\n";
            out += "  for (p++; *p >= '0' && *p <= '9'; p++) pages = pages * 10 + (std::size_t)(*p - '0');\n";
            out += "  return pages * (std::size_t)getpagesize();\n";
            out += "#else\n";
            out += "  return 0;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::size_t __nexa_os_peak_mem() {\n";
            out += "#if defined(NEXA_WASM)\n";
            out += "  return __nexa_os_used_mem();\n";  // wasm memory only grows
            out += "#elif defined(_WIN32)\n";
            out += "  PROCESS_MEMORY_COUNTERS pmc;\n";
            out += "  if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return 0;\n";
            out += "  return (std::size_t)pmc.PeakWorkingSetSize;\n";
            out += "#else\n";
            out += "  struct rusage ru; if (getrusage(RUSAGE_SELF, &ru) != 0) return 0;\n";
            out += "#ifdef __APPLE__\n";
            out += "  std::size_t top = (std::size_t)ru.ru_maxrss;\n";  // bytes on macOS
            out += "#else\n";
            out += "  std::size_t top = (std::size_t)ru.ru_maxrss * 1024u;\n";  // KB elsewhere
            out += "#endif\n";
            // The kernel brings its peak up to date late: it can be below what is in use now.
            out += "  std::size_t now = __nexa_os_used_mem();\n";
            out += "  return top < now ? now : top;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osInfo) {
            out += "#include <cstddef>\n#include <cstdlib>\n#include <string>\n#include <vector>\n#include <ctime>\n";
            out += "#ifdef _WIN32\n#include <windows.h>\n#include <io.h>\n#include <cstdio>\n";
            out += "#elif defined(__APPLE__)\n#include <unistd.h>\n#include <sys/types.h>\n#include <sys/sysctl.h>\n#include <sys/time.h>\n#include <mach/mach.h>\n";
            out += "#elif defined(NEXA_WASM)\n#include <unistd.h>\n";
            out += "#ifdef __EMSCRIPTEN__\n#include <emscripten.h>\n#endif\n";
            out += "#else\n#include <unistd.h>\n#include <sys/sysinfo.h>\n#endif\n";
            out += "static std::size_t __nexa_os_total_mem() {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "#ifdef __EMSCRIPTEN__\n";
            out += "  return (std::size_t)EM_ASM_INT({ return HEAP8.length; });\n";
            out += "#else\n";
            out += "  return (std::size_t)(__builtin_wasm_memory_size(0) * 65536u);\n";
            out += "#endif\n";
            out += "#elif defined(_WIN32)\n";
            out += "  MEMORYSTATUSEX ms; ms.dwLength = sizeof(ms);\n";
            out += "  if (!GlobalMemoryStatusEx(&ms)) return 0;\n";
            out += "  return (std::size_t)ms.ullTotalPhys;\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  uint64_t n = 0; size_t len = sizeof(n);\n";
            out += "  int mib[2] = { CTL_HW, HW_MEMSIZE };\n";
            out += "  if (sysctl(mib, 2, &n, &len, NULL, 0) == 0) return (std::size_t)n;\n";
            out += "  return 0;\n";
            out += "#else\n";
            out += "  struct sysinfo si; if (sysinfo(&si) != 0) return 0;\n";
            out += "  return (std::size_t)si.totalram * (std::size_t)si.mem_unit;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::size_t __nexa_os_avail_mem() {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "#ifdef __EMSCRIPTEN__\n";
            out += "  std::size_t __used = (std::size_t)EM_ASM_INT({ return HEAP8.length; });\n";
            out += "  std::size_t __cap = (std::size_t)EM_ASM_INT({ return HEAP8.buffer.byteLength; });\n";
            out += "  return (__cap > __used) ? (__cap - __used) : 0;\n";
            out += "#else\n";
            out += "  return (std::size_t)(__builtin_wasm_memory_size(0) * 65536u);\n";
            out += "#endif\n";
            out += "#elif defined(_WIN32)\n";
            out += "  MEMORYSTATUSEX ms; ms.dwLength = sizeof(ms);\n";
            out += "  if (!GlobalMemoryStatusEx(&ms)) return 0;\n";
            out += "  return (std::size_t)ms.ullAvailPhys;\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;\n";
            out += "  vm_statistics64_data_t vm;\n";
            out += "  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&vm, &count) != KERN_SUCCESS) return 0;\n";
            out += "  return (std::size_t)(vm.free_count + vm.inactive_count) * (std::size_t)sysconf(_SC_PAGESIZE);\n";
            out += "#else\n";
            out += "  struct sysinfo si; if (sysinfo(&si) != 0) return 0;\n";
            out += "  return (std::size_t)si.freeram * (std::size_t)si.mem_unit;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_page_size() {\n";
            out += "#ifdef _WIN32\n";
            out += "  SYSTEM_INFO si; GetSystemInfo(&si); return (int)si.dwPageSize;\n";
            out += "#else\n";
            out += "  long n = sysconf(_SC_PAGESIZE); return n > 0 ? (int)n : 4096;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_uptime() {\n";
            out += "#ifdef NEXA_WASM\n";
            out += "#ifdef __EMSCRIPTEN__\n";
            out += "  return (int)(emscripten_get_now() / 1000.0);\n";
            out += "#else\n";
            out += "  return 0;\n";
            out += "#endif\n";
            out += "#elif defined(_WIN32)\n";
            out += "  return (int)(GetTickCount64() / 1000ull);\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  struct timeval boot; size_t len = sizeof(boot);\n";
            out += "  int mib[2] = { CTL_KERN, KERN_BOOTTIME };\n";
            out += "  if (sysctl(mib, 2, &boot, &len, NULL, 0) != 0) return 0;\n";
            out += "  time_t now = time(NULL);\n";
            out += "  if (now < boot.tv_sec) return 0;\n";
            out += "  return (int)(now - boot.tv_sec);\n";
            out += "#else\n";
            out += "  struct sysinfo si; if (sysinfo(&si) != 0) return 0;\n";
            out += "  return (int)si.uptime;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_shell() {\n";
            out += "#ifdef _WIN32\n";
            out += "  const char* e = std::getenv(\"COMSPEC\");\n";
            out += "  return (e && e[0]) ? std::string(e) : std::string(\"C:\\\\Windows\\\\System32\\\\cmd.exe\");\n";
            out += "#else\n";
            out += "  const char* e = std::getenv(\"SHELL\");\n";
            out += "  return (e && e[0]) ? std::string(e) : std::string(\"/bin/sh\");\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_newline() {\n";
            out += "#ifdef _WIN32\n  return \"\\r\\n\";\n#else\n  return \"\\n\";\n#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_path_sep() {\n";
            out += "#ifdef _WIN32\n  return \"\\\\\";\n#else\n  return \"/\";\n#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_lang() {\n";
            out += "#ifdef _WIN32\n";
            out += "  wchar_t w[85];\n";
            out += "  if (GetUserDefaultLocaleName(w, 85) > 0) {\n";
            out += "    char buf[128];\n";
            out += "    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, (int)sizeof(buf), NULL, NULL);\n";
            out += "    if (n > 0 && buf[0]) return std::string(buf);\n";
            out += "  }\n";
            out += "  char loc[32];\n";
            out += "  if (GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SISO639LANGNAME, loc, (int)sizeof(loc)) > 0 && loc[0]) return std::string(loc);\n";
            out += "#endif\n";
            out += "  const char* e = std::getenv(\"LC_ALL\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  e = std::getenv(\"LANG\");\n";
            out += "  if (e && e[0]) return std::string(e);\n";
            out += "  return std::string();\n";
            out += "}\n";
            out += "static int __nexa_os_isatty() {\n";
            out += "#ifdef _WIN32\n";
            out += "  return _isatty(_fileno(stdout)) ? 1 : 0;\n";
            out += "#else\n";
            out += "  return isatty(STDOUT_FILENO) ? 1 : 0;\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_endian() {\n";
            out += "  unsigned n = 1u;\n";
            out += "  return (*(const unsigned char*)&n) ? std::string(\"little\") : std::string(\"big\");\n";
            out += "}\n";
            out += "static std::string __nexa_os_home_join(const char* envName, const char* fallbackRel) {\n";
            out += "  if (envName && envName[0]) {\n";
            out += "    const char* e = std::getenv(envName);\n";
            out += "    if (e && e[0]) return std::string(e);\n";
            out += "  }\n";
            out += "#ifdef _WIN32\n";
            out += "  const char* home = std::getenv(\"USERPROFILE\");\n";
            out += "  const char* sep = \"\\\\\";\n";
            out += "#else\n";
            out += "  const char* home = std::getenv(\"HOME\");\n";
            out += "  const char* sep = \"/\";\n";
            out += "#endif\n";
            out += "  if (home && home[0] && fallbackRel && fallbackRel[0]) return std::string(home) + sep + fallbackRel;\n";
            out += "  return (home && home[0]) ? std::string(home) : std::string();\n";
            out += "}\n";
            out += "static std::string __nexa_os_config_dir() {\n";
            out += "#ifdef _WIN32\n";
            out += "  return __nexa_os_home_join(\"APPDATA\", \"AppData\\\\Roaming\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  return __nexa_os_home_join(\"XDG_CONFIG_HOME\", \"Library/Application Support\");\n";
            out += "#else\n";
            out += "  return __nexa_os_home_join(\"XDG_CONFIG_HOME\", \".config\");\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_cache_dir() {\n";
            out += "#ifdef _WIN32\n";
            out += "  return __nexa_os_home_join(\"LOCALAPPDATA\", \"AppData\\\\Local\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  return __nexa_os_home_join(\"XDG_CACHE_HOME\", \"Library/Caches\");\n";
            out += "#else\n";
            out += "  return __nexa_os_home_join(\"XDG_CACHE_HOME\", \".cache\");\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::string __nexa_os_desktop() {\n";
            out += "#ifdef _WIN32\n";
            out += "  return __nexa_os_home_join(\"\", \"Desktop\");\n";
            out += "#else\n";
            out += "  const char* x = std::getenv(\"XDG_DESKTOP_DIR\");\n";
            out += "  if (x && x[0]) return std::string(x);\n";
            out += "  return __nexa_os_home_join(\"\", \"Desktop\");\n";
            out += "#endif\n";
            out += "}\n";
            out += "static std::vector<std::string> __nexa_os_environ() {\n";
            out += "  std::vector<std::string> out;\n";
            out += "#ifdef _WIN32\n";
            out += "  LPCH blk = GetEnvironmentStringsA();\n";
            out += "  if (!blk) return out;\n";
            out += "  for (char* p = blk; *p; ) {\n";
            out += "    std::string s(p);\n";
            out += "    if (!s.empty() && s[0] != '=') out.push_back(s);\n";
            out += "    p += s.size() + 1;\n";
            out += "  }\n";
            out += "  FreeEnvironmentStringsA(blk);\n";
            out += "#else\n";
            out += "  extern char** environ;\n";
            out += "  for (char** e = environ; e && *e; ++e) out.push_back(std::string(*e));\n";
            out += "#endif\n";
            out += "  return out;\n";
            out += "}\n";
        }
        if (hasOs() && usage.osWindowControl) {
            if (usage.osMaximizeConsole) out += osMaximizeConsoleCpp();
            out += "static void __nexa_os_hide_console_window() {\n";
            out += "#ifdef _WIN32\n";
            out += "  HWND h = GetConsoleWindow(); if (h) ShowWindow(h, SW_HIDE);\n";
            out += "#endif\n";
            out += "}\n";
            out += "static void __nexa_os_show_console_window() {\n";
            out += "#ifdef _WIN32\n";
            out += "  HWND h = GetConsoleWindow(); if (h) ShowWindow(h, SW_SHOW);\n";
            out += "#endif\n";
            out += "}\n";
            out += "static void __nexa_os_minimize_console_window() {\n";
            out += "#ifdef _WIN32\n";
            out += "  HWND h = GetConsoleWindow(); if (h) ShowWindow(h, SW_MINIMIZE);\n";
            out += "#endif\n";
            out += "}\n";
            out += "static void __nexa_os_maximize_console_window() {\n";
            out += "#ifdef _WIN32\n";
            out += "  HWND h = GetConsoleWindow(); if (h) ShowWindow(h, SW_MAXIMIZE);\n";
            if (usage.osMaximizeConsole) {
                out += "#elif !defined(NEXA_WASM)\n";
                out += "  if (isatty(1)) { std::fflush(stdout); (void)!write(1, \"\\x1b[9;1t\", 6); }\n";
                out += "#if defined(__linux__)\n";
                out += "  __nexa_os_maximize_desktop();\n";
                out += "#endif\n";
            }
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osMessageBox) {
            out += "static void __nexa_os_messagebox(const std::string& text, const std::string& title) {\n";
            out += "#ifdef _WIN32\n";
            out += "  MessageBoxA(NULL, text.c_str(), title.c_str(), MB_OK);\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osLock) {
            out += "static void __nexa_os_lock() {\n";
            out += "#ifdef _WIN32\n";
            out += "  (void)system(\"rundll32.exe user32.dll,LockWorkStation\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(\"/System/Library/CoreServices/Menu\\\\ Extras/User.menu/Contents/Resources/CGSession -suspend\");\n";
            out += "#else\n";
            out += "  if (system(\"loginctl lock-session 2>/dev/null\") == 0) return;\n";
            out += "  if (system(\"xdg-screensaver lock 2>/dev/null\") == 0) return;\n";
            out += "  if (system(\"gnome-screensaver-command -l 2>/dev/null\") == 0) return;\n";
            out += "  if (system(\"xscreensaver-command -lock 2>/dev/null\") == 0) return;\n";
            out += "  (void)system(\"dm-tool lock 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osShutdown) {
            out += "static void __nexa_os_shutdown() {\n";
            out += "#ifdef _WIN32\n";
            out += "  (void)system(\"shutdown /s /t 0\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(\"osascript -e 'tell application \\\"System Events\\\" to shut down'\");\n";
            out += "#else\n";
            out += "  if (system(\"systemctl poweroff 2>/dev/null\") == 0) return;\n";
            out += "  (void)system(\"shutdown -h now 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osReboot) {
            out += "static void __nexa_os_reboot() {\n";
            out += "#ifdef _WIN32\n";
            out += "  (void)system(\"shutdown /r /t 0\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(\"osascript -e 'tell application \\\"System Events\\\" to restart'\");\n";
            out += "#else\n";
            out += "  if (system(\"systemctl reboot 2>/dev/null\") == 0) return;\n";
            out += "  (void)system(\"shutdown -r now 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osSuspend) {
            out += "static void __nexa_os_suspend() {\n";
            out += "#ifdef _WIN32\n";
            out += "  (void)system(\"rundll32.exe powrprof.dll,SetSuspendState 0,1,0\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(\"pmset sleepnow\");\n";
            out += "#else\n";
            out += "  (void)system(\"systemctl suspend 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osLogout) {
            out += "static void __nexa_os_logout() {\n";
            out += "#ifdef _WIN32\n";
            out += "  (void)system(\"shutdown /l\");\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(\"osascript -e 'tell application \\\"System Events\\\" to log out'\");\n";
            out += "#else\n";
            out += "  if (system(\"loginctl terminate-user \\\"$USER\\\" 2>/dev/null\") == 0) return;\n";
            out += "  if (system(\"gnome-session-quit --logout --no-prompt 2>/dev/null\") == 0) return;\n";
            out += "  (void)system(\"xfce4-session-logout --logout 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osAudio) {
            out += "#include <string>\n";
            out += "#include <cstdio>\n";
            out += "#ifdef _WIN32\n";
            out += "#include <windows.h>\n";
            out += "#include <mmdeviceapi.h>\n";
            out += "#include <endpointvolume.h>\n";
            out += "static IAudioEndpointVolume* __nexa_win_audio() {\n";
            out += "  if (CoInitializeEx(NULL, COINIT_MULTITHREADED) < 0) {}\n";
            out += "  IMMDeviceEnumerator* en = NULL;\n";
            out += "  if (CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en) < 0 || !en) return NULL;\n";
            out += "  IMMDevice* dev = NULL; en->GetDefaultAudioEndpoint(eRender, eConsole, &dev); en->Release();\n";
            out += "  if (!dev) return NULL;\n";
            out += "  IAudioEndpointVolume* vol = NULL;\n";
            out += "  dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, NULL, (void**)&vol); dev->Release();\n";
            out += "  return vol;\n";
            out += "}\n";
            out += "#endif\n";
            out += "static void __nexa_os_set_volume(int p) {\n";
            out += "  if (p < 0) p = 0; if (p > 100) p = 100;\n";
            out += "#ifdef _WIN32\n";
            out += "  IAudioEndpointVolume* v = __nexa_win_audio();\n";
            out += "  if (v) { v->SetMasterVolumeLevelScalar((float)p / 100.0f, NULL); v->Release(); }\n";
            out += "  CoUninitialize();\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  std::string c = \"osascript -e 'set volume output volume \" + std::to_string(p) + \"'\"; (void)system(c.c_str());\n";
            out += "#else\n";
            out += "  std::string s = std::to_string(p);\n";
            out += "  if (system((\"wpctl set-volume @DEFAULT_AUDIO_SINK@ \" + s + \"% 2>/dev/null\").c_str()) == 0) return;\n";
            out += "  if (system((\"pactl set-sink-volume @DEFAULT_SINK@ \" + s + \"% 2>/dev/null\").c_str()) == 0) return;\n";
            out += "  (void)system((\"amixer set Master \" + s + \"% 2>/dev/null\").c_str());\n";
            out += "#endif\n";
            out += "}\n";
            out += "static int __nexa_os_get_volume() {\n";
            out += "#ifdef _WIN32\n";
            out += "  IAudioEndpointVolume* v = __nexa_win_audio(); if (!v) { CoUninitialize(); return -1; }\n";
            out += "  float f = 0.0f; v->GetMasterVolumeLevelScalar(&f); v->Release(); CoUninitialize();\n";
            out += "  return (int)(f * 100.0f + 0.5f);\n";
            out += "#else\n";
            out += "  char buf[256]; int vol = -1;\n";
            out += "#ifdef __APPLE__\n";
            out += "  FILE* p = popen(\"osascript -e 'output volume of (get volume settings)' 2>/dev/null\", \"r\");\n";
            out += "  if (p) { if (fgets(buf, sizeof(buf), p)) vol = atoi(buf); pclose(p); }\n";
            out += "  return vol;\n";
            out += "#else\n";
            out += "  FILE* p = popen(\"wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null\", \"r\");\n";
            out += "  if (p) { if (fgets(buf, sizeof(buf), p)) { double d = 0; if (sscanf(buf, \"Volume: %lf\", &d) == 1) vol = (int)(d * 100.0 + 0.5); } pclose(p); }\n";
            out += "  if (vol >= 0) return vol;\n";
            out += "  p = popen(\"amixer get Master 2>/dev/null | grep -o '[0-9]*%' | head -1 | tr -d '%'\", \"r\");\n";
            out += "  if (p) { if (fgets(buf, sizeof(buf), p)) vol = atoi(buf); pclose(p); }\n";
            out += "  return vol;\n";
            out += "#endif\n";
            out += "#endif\n";
            out += "}\n";
            out += "static void __nexa_os_set_mute(int on) {\n";
            out += "#ifdef _WIN32\n";
            out += "  IAudioEndpointVolume* v = __nexa_win_audio();\n";
            out += "  if (v) { v->SetMute(on ? TRUE : FALSE, NULL); v->Release(); }\n";
            out += "  CoUninitialize();\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(on ? \"osascript -e 'set volume output muted true'\" : \"osascript -e 'set volume output muted false'\");\n";
            out += "#else\n";
            out += "  const char* s = on ? \"1\" : \"0\";\n";
            out += "  if (system((std::string(\"wpctl set-mute @DEFAULT_AUDIO_SINK@ \") + s + \" 2>/dev/null\").c_str()) == 0) return;\n";
            out += "  if (system((std::string(\"pactl set-sink-mute @DEFAULT_SINK@ \") + s + \" 2>/dev/null\").c_str()) == 0) return;\n";
            out += "  (void)system(on ? \"amixer set Master mute 2>/dev/null\" : \"amixer set Master unmute 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
            out += "static void __nexa_os_toggle_mute() {\n";
            out += "#ifdef _WIN32\n";
            out += "  IAudioEndpointVolume* v = __nexa_win_audio();\n";
            out += "  if (v) { BOOL m = FALSE; v->GetMute(&m); v->SetMute(m ? FALSE : TRUE, NULL); v->Release(); }\n";
            out += "  CoUninitialize();\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  (void)system(\"osascript -e 'set volume output muted not (output muted of (get volume settings))'\");\n";
            out += "#else\n";
            out += "  if (system(\"wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle 2>/dev/null\") == 0) return;\n";
            out += "  if (system(\"pactl set-sink-mute @DEFAULT_SINK@ toggle 2>/dev/null\") == 0) return;\n";
            out += "  (void)system(\"amixer set Master toggle 2>/dev/null\");\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && (usage.osBrightnessSet || usage.osBrightnessGet)) {
            out += "#include <string>\n";
            out += "#include <cstdio>\n";
            // Windows: no helper process. A laptop's own panel is WMI's -- the
            // same call PowerShell made, made directly through its COM interface.
            // An external monitor is not WMI's at all, so after it comes DDC/CI,
            // the monitor's own control channel, through dxva2 (loaded only when
            // it is needed). Either may be missing; -1 / nothing then, as before.
            out += R"NEXA_OS(#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
static const GUID __nexa_CLSID_WbemLocator = {0x4590f811, 0x1d3a, 0x11d0, {0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};
static const GUID __nexa_IID_IWbemLocator = {0xdc12a687, 0x737f, 0x11cf, {0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0xdf, 0x24}};
// f with ROOT\WMI connected: what f answers, or -1.
static int __nexa_wmi(int (*f)(IWbemServices*, int), int arg) {
  const HRESULT ci = CoInitializeEx(NULL, COINIT_MULTITHREADED);
  int r = -1;
  IWbemLocator* loc = NULL;
  if (SUCCEEDED(CoCreateInstance(__nexa_CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER,
                                 __nexa_IID_IWbemLocator, (void**)&loc)) && loc) {
    IWbemServices* svc = NULL;
    BSTR ns = SysAllocString(L"ROOT\\WMI");
    if (SUCCEEDED(loc->ConnectServer(ns, NULL, NULL, NULL, 0, NULL, NULL, &svc)) && svc) {
      CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
                        RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
      r = f(svc, arg);
      svc->Release();
    }
    SysFreeString(ns);
    loc->Release();
  }
  if (SUCCEEDED(ci)) CoUninitialize();  // only what this call started
  return r;
}
// The first object a WQL query finds, or NULL.
static IWbemClassObject* __nexa_wmi_first(IWbemServices* svc, const wchar_t* query) {
  IWbemClassObject* o = NULL;
  BSTR lang = SysAllocString(L"WQL"), q = SysAllocString(query);
  IEnumWbemClassObject* en = NULL;
  if (SUCCEEDED(svc->ExecQuery(lang, q, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL, &en)) && en) {
    ULONG got = 0;
    if (en->Next(WBEM_INFINITE, 1, &o, &got) != S_OK || !got) o = NULL;
    en->Release();
  }
  SysFreeString(lang);
  SysFreeString(q);
  return o;
}
// Every monitor that speaks DDC/CI: its brightness read (set < 0) or written.
typedef struct { HANDLE h; WCHAR d[128]; } __nexa_PhysMon;
struct __nexa_Ddc { int set; int result; HMODULE lib; };
static BOOL CALLBACK __nexa_ddc_each(HMONITOR mon, HDC, LPRECT, LPARAM lp) {
  __nexa_Ddc* st = (__nexa_Ddc*)lp;
  typedef BOOL (WINAPI *count_fn)(HMONITOR, DWORD*);
  typedef BOOL (WINAPI *list_fn)(HMONITOR, DWORD, __nexa_PhysMon*);
  typedef BOOL (WINAPI *done_fn)(DWORD, __nexa_PhysMon*);
  typedef BOOL (WINAPI *get_fn)(HANDLE, DWORD*, DWORD*, DWORD*);
  typedef BOOL (WINAPI *set_fn)(HANDLE, DWORD);
  count_fn cnt = (count_fn)(void*)GetProcAddress(st->lib, "GetNumberOfPhysicalMonitorsFromHMONITOR");
  list_fn list = (list_fn)(void*)GetProcAddress(st->lib, "GetPhysicalMonitorsFromHMONITOR");
  done_fn done = (done_fn)(void*)GetProcAddress(st->lib, "DestroyPhysicalMonitors");
  get_fn get = (get_fn)(void*)GetProcAddress(st->lib, "GetMonitorBrightness");
  set_fn put = (set_fn)(void*)GetProcAddress(st->lib, "SetMonitorBrightness");
  DWORD n = 0;
  if (!cnt || !list || !done || !get || !put || !cnt(mon, &n) || n == 0 || n > 16) return TRUE;
  __nexa_PhysMon pm[16];
  if (!list(mon, n, pm)) return TRUE;
  for (DWORD i = 0; i < n; i++) {
    DWORD lo = 0, cur = 0, hi = 0;
    if (!get(pm[i].h, &lo, &cur, &hi) || hi <= lo) continue;
    if (st->set < 0) {
      if (st->result < 0) st->result = (int)((cur - lo) * 100 / (hi - lo));
    } else if (put(pm[i].h, lo + (DWORD)st->set * (hi - lo) / 100)) {
      st->result = 1;
    }
  }
  done(n, pm);
  return TRUE;
}
static int __nexa_ddc(int set) {
  __nexa_Ddc st = {set, -1, LoadLibraryA("dxva2.dll")};
  if (!st.lib) return -1;
  EnumDisplayMonitors(NULL, NULL, __nexa_ddc_each, (LPARAM)&st);
  FreeLibrary(st.lib);
  return st.result;
}
#endif
)NEXA_OS";
            if (usage.osBrightnessSet) {
                out += R"NEXA_OS(#ifdef _WIN32
static int __nexa_wmi_set(IWbemServices* svc, int p) {
  int r = -1;
  IWbemClassObject* inst = __nexa_wmi_first(svc, L"SELECT __PATH FROM WmiMonitorBrightnessMethods");
  if (!inst) return r;
  VARIANT path;
  VariantInit(&path);
  BSTR cls = SysAllocString(L"WmiMonitorBrightnessMethods"), meth = SysAllocString(L"WmiSetBrightness");
  IWbemClassObject *c = NULL, *def = NULL, *in = NULL;
  if (SUCCEEDED(inst->Get(L"__PATH", 0, &path, NULL, NULL)) && path.vt == VT_BSTR &&
      SUCCEEDED(svc->GetObject(cls, 0, NULL, &c, NULL)) && c &&
      SUCCEEDED(c->GetMethod(meth, 0, &def, NULL)) && def &&
      SUCCEEDED(def->SpawnInstance(0, &in)) && in) {
    VARIANT t, b;
    VariantInit(&t); t.vt = VT_I4; t.lVal = 1;             // Timeout, as the PowerShell call gave it
    VariantInit(&b); b.vt = VT_UI1; b.bVal = (BYTE)p;      // Brightness, 0..100
    in->Put(L"Timeout", 0, &t, 0);
    in->Put(L"Brightness", 0, &b, 0);
    if (SUCCEEDED(svc->ExecMethod(path.bstrVal, meth, 0, NULL, in, NULL, NULL))) r = 1;
  }
  if (in) in->Release();
  if (def) def->Release();
  if (c) c->Release();
  VariantClear(&path);
  SysFreeString(cls);
  SysFreeString(meth);
  inst->Release();
  return r;
}
#endif
)NEXA_OS";
                out += "static void __nexa_os_set_brightness(int p) {\n";
                out += "  if (p < 0) p = 0; if (p > 100) p = 100;\n";
                out += "#ifdef _WIN32\n";
                out += "  if (__nexa_wmi(__nexa_wmi_set, p) < 0) (void)__nexa_ddc(p);\n";
                out += "#else\n";
                out += "  std::string s = std::to_string(p);\n";
                out += "#if defined(__APPLE__)\n";
                out += "  char b[32]; snprintf(b, sizeof(b), \"%.2f\", p / 100.0);\n";
                out += "  (void)system((std::string(\"brightness \") + b + \" 2>/dev/null\").c_str());\n";
                out += "#else\n";
                out += "  if (system((\"brightnessctl set \" + s + \"% 2>/dev/null >/dev/null\").c_str()) == 0) return;\n";
                out += "  if (system((\"test -n \\\"$(ls /sys/class/backlight 2>/dev/null)\\\" && for d in /sys/class/backlight/*; do m=$(cat \\\"$d/max_brightness\\\"); echo $((m * \" + s + \" / 100)) > \\\"$d/brightness\\\"; done 2>/dev/null\").c_str()) == 0) return;\n";
                out += "  char fb[16]; snprintf(fb, sizeof(fb), \"%.2f\", p / 100.0);\n";
                out += "  (void)system((std::string(\"o=$(xrandr 2>/dev/null | awk '/ connected/{print $1; exit}'); [ -n \\\"$o\\\" ] && xrandr --output \\\"$o\\\" --brightness \") + fb + \" 2>/dev/null\").c_str());\n";
                out += "#endif\n";
                out += "#endif\n";
                out += "}\n";
            }
            if (usage.osBrightnessGet) {
                out += R"NEXA_OS(#ifdef _WIN32
static int __nexa_wmi_get(IWbemServices* svc, int) {
  int r = -1;
  IWbemClassObject* o = __nexa_wmi_first(svc, L"SELECT CurrentBrightness FROM WmiMonitorBrightness");
  if (!o) return r;
  VARIANT v;
  VariantInit(&v);
  if (SUCCEEDED(o->Get(L"CurrentBrightness", 0, &v, NULL, NULL))) {
    if (v.vt == VT_UI1) r = v.bVal;
    else if (v.vt == VT_I4) r = (int)v.lVal;
  }
  VariantClear(&v);
  o->Release();
  return r;
}
#endif
)NEXA_OS";
                out += "static int __nexa_os_get_brightness() {\n";
                out += "#ifdef _WIN32\n";
                out += "  const int v = __nexa_wmi(__nexa_wmi_get, 0);\n";
                out += "  return v >= 0 ? v : __nexa_ddc(-1);\n";
                out += "#else\n";
                out += "  char buf[256]; int v = -1; FILE* p = NULL;\n";
                out += "#if defined(__APPLE__)\n";
                out += "  p = popen(\"brightness -l 2>/dev/null | awk '/brightness/{print int($NF*100)}' | tail -1\", \"r\");\n";
                out += "  if (p) { if (fgets(buf, sizeof(buf), p)) v = atoi(buf); pclose(p); }\n";
                out += "  return v;\n";
                out += "#else\n";
                out += "  p = popen(\"brightnessctl -m 2>/dev/null | cut -d, -f4 | tr -d '%'\", \"r\");\n";
                out += "  if (p) { if (fgets(buf, sizeof(buf), p)) v = atoi(buf); pclose(p); }\n";
                out += "  if (v > 0) return v;\n";
                out += "  p = popen(\"test -n \\\"$(ls /sys/class/backlight 2>/dev/null)\\\" && for d in /sys/class/backlight/*; do c=$(cat \\\"$d/brightness\\\"); m=$(cat \\\"$d/max_brightness\\\"); echo $((c * 100 / m)); break; done 2>/dev/null\", \"r\");\n";
                out += "  if (p) { buf[0] = 0; if (fgets(buf, sizeof(buf), p) && buf[0] >= '0' && buf[0] <= '9') v = atoi(buf); pclose(p); }\n";
                out += "  if (v >= 0) return v;\n";
                out += "  p = popen(\"xrandr --verbose 2>/dev/null | awk '/Brightness/{print int($2*100); exit}'\", \"r\");\n";
                out += "  if (p) { if (fgets(buf, sizeof(buf), p)) v = atoi(buf); pclose(p); }\n";
                out += "  return v;\n";
                out += "#endif\n";
                out += "#endif\n";
                out += "}\n";
            }
        }
        if (hasOs() && (usage.osClipSet || usage.osClipGet)) {
            out += "#include <string>\n";
            out += "#include <cstdio>\n";
            // Windows: the clipboard API itself, with the text as UTF-16 the way
            // Windows keeps it. It was PowerShell to read and clip.exe to write,
            // which cost a process each and read the text in the console's old
            // code page, so anything past ASCII came out wrong.
            out += "#ifdef _WIN32\n#include <windows.h>\n";
            out += R"NEXA_OS(// Another program may hold the clipboard for a moment; ask a few times.
static bool __nexa_clip_open(HWND owner) {
  for (int i = 0; i < 20; i++) {
    if (OpenClipboard(owner)) return true;
    Sleep(5);
  }
  return false;
}
#endif
)NEXA_OS";
            if (usage.osClipSet) {
                out += R"NEXA_OS(static void __nexa_os_clip_set(const std::string& text) {
#ifdef _WIN32
  // Lines end CRLF on the Windows clipboard; what other programs paste expects it.
  // A '\n' is one byte in UTF-8 and one unit in UTF-16, so the text is converted
  // into the tail of the buffer and spread forward over it, a '\r' in front of
  // each bare '\n' -- no second copy of the text.
  const char* src = text.data();
  const int len = (int)text.size();
  int bare = 0;
  for (int i = 0; i < len; i++) if (src[i] == '\n' && (i == 0 || src[i - 1] != '\r')) bare++;
  const int n = len ? MultiByteToWideChar(CP_UTF8, 0, src, len, NULL, 0) : 0;
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (size_t)(n + bare + 1) * sizeof(wchar_t));
  if (!h) return;
  wchar_t* w = (wchar_t*)GlobalLock(h);
  if (!w) { GlobalFree(h); return; }
  if (n) MultiByteToWideChar(CP_UTF8, 0, src, len, w + bare, n);
  int o = 0;
  for (int i = bare; i < bare + n; i++) {
    if (w[i] == L'\n' && (o == 0 || w[o - 1] != L'\r')) w[o++] = L'\r';
    w[o++] = w[i];
  }
  w[o] = 0;
  GlobalUnlock(h);
  // Setting the clipboard wants an owner window; a hidden one serves, and the
  // text stays on the clipboard after it is gone.
  HWND owner = CreateWindowExA(0, "STATIC", "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
  if (!__nexa_clip_open(owner)) { GlobalFree(h); if (owner) DestroyWindow(owner); return; }
  EmptyClipboard();
  if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);  // on success the clipboard owns it
  CloseClipboard();
  if (owner) DestroyWindow(owner);
#else
  const char* cmd = NULL;
#if defined(__APPLE__)
  cmd = "pbcopy";
#else
  if (getenv("WAYLAND_DISPLAY") && system("command -v wl-copy >/dev/null 2>&1") == 0) cmd = "wl-copy";
  else if (system("command -v xclip >/dev/null 2>&1") == 0) cmd = "xclip -selection clipboard";
  else if (system("command -v xsel >/dev/null 2>&1") == 0) cmd = "xsel --clipboard --input";
#endif
  if (!cmd) return;
  FILE* p = popen(cmd, "w");
  if (!p) return;
  fwrite(text.data(), 1, text.size(), p);
  pclose(p);
#endif
}
)NEXA_OS";
            }
            if (usage.osClipGet) {
                out += R"NEXA_OS(static std::string __nexa_os_clip_get() {
  std::string out;
#ifdef _WIN32
  if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !__nexa_clip_open(NULL)) return out;
  HANDLE h = GetClipboardData(CF_UNICODETEXT);
  const wchar_t* w = h ? (const wchar_t*)GlobalLock(h) : NULL;
  if (w) {
    const int len = lstrlenW(w);
    const int n = len ? WideCharToMultiByte(CP_UTF8, 0, w, len, NULL, 0, NULL, NULL) : 0;
    if (n > 0) {
      out.resize((size_t)n);
      WideCharToMultiByte(CP_UTF8, 0, w, len, &out[0], n, NULL, NULL);
    }
    GlobalUnlock(h);
  }
  CloseClipboard();
  // Back to "\n" line ends, as the text comes on every other platform.
  size_t k = 0;
  for (size_t i = 0; i < out.size(); i++) {
    if (out[i] == '\r' && i + 1 < out.size() && out[i + 1] == '\n') continue;
    out[k++] = out[i];
  }
  out.resize(k);
#else
  const char* cmd = NULL;
#if defined(__APPLE__)
  cmd = "pbpaste";
#else
  if (getenv("WAYLAND_DISPLAY") && system("command -v wl-paste >/dev/null 2>&1") == 0) cmd = "wl-paste -n";
  else if (system("command -v xclip >/dev/null 2>&1") == 0) cmd = "xclip -selection clipboard -o";
  else if (system("command -v xsel >/dev/null 2>&1") == 0) cmd = "xsel --clipboard --output";
#endif
  if (!cmd) return out;
  char buf[4096];
  size_t n;
  FILE* p = popen(cmd, "r");
  if (!p) return out;
  while ((n = fread(buf, 1, sizeof(buf), p)) > 0) out.append(buf, n);
  pclose(p);
#endif
  return out;
}
)NEXA_OS";
            }
        }
        if (hasOs() && (usage.osLoad || usage.osSave)) {
            out += "#include <cstdio>\n";
            out += "#include <string>\n";
            if (usage.osLoad) {
                out += "static std::string __nexa_os_load(const std::string& path) {\n";
                out += "  FILE* f = std::fopen(path.c_str(), \"rb\");\n";
                out += "  if (!f) return std::string();\n";
                out += "  std::string out; char buf[4096]; size_t n;\n";
                out += "  while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);\n";
                out += "  std::fclose(f);\n";
                out += "  return out;\n";
                out += "}\n";
            }
            if (usage.osSave) {
                out += "static int __nexa_os_save(const std::string& path, const std::string& data) {\n";
                out += "  FILE* f = std::fopen(path.c_str(), \"wb\");\n";
                out += "  if (!f) return 0;\n";
                out += "  const size_t n = data.size();\n";
                out += "  if (n > 0 && std::fwrite(data.data(), 1, n, f) != n) { std::fclose(f); return 0; }\n";
                out += "  std::fclose(f);\n";
                out += "  return 1;\n";
                out += "}\n";
            }
        }
        if (hasOs() && (usage.osDesktop || usage.osNotify || usage.osType || usage.osPlay)) {
            out += "#include <string>\n";
            out += "#ifdef _WIN32\n";
            out += "#include <windows.h>\n";
            out += "#include <shellapi.h>\n";
            out += "#elif defined(NEXA_WASM)\n";
            out += "static int __nexa_spawn(const char* const argv[]) { (void)argv; return -1; }\n";
            out += "#else\n";
            out += "#include <unistd.h>\n";
            out += "#include <sys/wait.h>\n";
            out += "static int __nexa_spawn(const char* const argv[]) {\n";
            out += "  fflush(NULL);\n";
            out += "  pid_t pid = fork();\n";
            out += "  if (pid < 0) return -1;\n";
            out += "  if (pid == 0) {\n";
            out += "    if (freopen(\"/dev/null\", \"w\", stdout)) {}\n";
            out += "    if (freopen(\"/dev/null\", \"w\", stderr)) {}\n";
            out += "    execvp(argv[0], (char* const*)argv);\n";
            out += "    _exit(127);\n";
            out += "  }\n";
            out += "  int st = 0; waitpid(pid, &st, 0);\n";
            out += "  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;\n";
            out += "}\n";
            out += "#endif\n";
        }
        if (hasOs() && usage.osType) {
            out += "static void __nexa_os_type(const std::string& text) {\n";
            out += "#ifdef _WIN32\n";
            out += "  auto send_vk = [](WORD vk) {\n";
            out += "    INPUT in[2] = {};\n";
            out += "    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = vk;\n";
            out += "    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = vk; in[1].ki.dwFlags = KEYEVENTF_KEYUP;\n";
            out += "    SendInput(2, in, sizeof(INPUT));\n";
            out += "  };\n";
            out += "  auto send_uni = [](wchar_t w) {\n";
            out += "    INPUT in[2] = {};\n";
            out += "    in[0].type = INPUT_KEYBOARD; in[0].ki.wScan = w; in[0].ki.dwFlags = KEYEVENTF_UNICODE;\n";
            out += "    in[1].type = INPUT_KEYBOARD; in[1].ki.wScan = w; in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;\n";
            out += "    SendInput(2, in, sizeof(INPUT));\n";
            out += "  };\n";
            out += "  int wlen = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0);\n";
            out += "  if (wlen <= 0) return;\n";
            out += "  std::wstring ws((size_t)wlen, L'\\0');\n";
            out += "  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), ws.data(), wlen);\n";
            out += "  for (wchar_t w : ws) {\n";
            out += "    if (w == L'\\n' || w == L'\\r') { if (w == L'\\n') send_vk(VK_RETURN); continue; }\n";
            out += "    if (w == L'\\t') { send_vk(VK_TAB); continue; }\n";
            out += "    send_uni(w);\n";
            out += "  }\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  std::string esc; esc.reserve(text.size() * 2);\n";
            out += "  for (char c : text) {\n";
            out += "    if (c == '\\\\' || c == '\"') esc += '\\\\';\n";
            out += "    if (c == '\\n') { esc += \"\\\" & return & \\\"\"; continue; }\n";
            out += "    if (c == '\\t') { esc += \"\\\" & tab & \\\"\"; continue; }\n";
            out += "    esc += c;\n";
            out += "  }\n";
            out += "  std::string script = \"tell application \\\"System Events\\\" to keystroke \\\"\" + esc + \"\\\"\";\n";
            out += "  const char* argv[] = {\"osascript\", \"-e\", script.c_str(), NULL};\n";
            out += "  (void)__nexa_spawn(argv);\n";
            out += "#else\n";
            out += "  const char* a1[] = {\"xdotool\", \"type\", \"--clearmodifiers\", \"--\", text.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a1) == 0) return;\n";
            out += "  const char* a2[] = {\"wtype\", text.c_str(), NULL};\n";
            out += "  (void)__nexa_spawn(a2);\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osNotify) {
            // Windows: the shell's own notification. A tray icon's balloon is what
            // Windows 10 and 11 show as a toast, and it needs no PowerShell, no .NET
            // and no console flashing up. Each one runs on a thread of its own, which
            // owns the hidden window the icon hangs off and takes the icon down once
            // the toast has had its time -- the toast goes with its icon, so the icon
            // has to outlive it. os.notify itself returns at once; a program that
            // ends sooner waits at exit for what it showed, instead of leaving a dead
            // icon in the tray.
            out += R"NEXA_OS(
#ifdef _WIN32
struct __nexa_Notify { wchar_t title[64]; wchar_t msg[256]; };
static volatile LONG __nexa_notify_live = 0;
static void __nexa_notify_wide(const std::string& s, wchar_t* out, int cap) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out, cap - 1);
  if (n <= 0) n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), out, cap - 1);
  out[n > 0 ? n : 0] = 0;
}
static LRESULT CALLBACK __nexa_notify_proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static DWORD WINAPI __nexa_notify_run(LPVOID p) {
  __nexa_Notify* n = (__nexa_Notify*)p;
  HINSTANCE inst = GetModuleHandleW(NULL);
  WNDCLASSW wc; ZeroMemory(&wc, sizeof wc);
  wc.lpfnWndProc = __nexa_notify_proc; wc.hInstance = inst; wc.lpszClassName = L"NexaNotify";
  RegisterClassW(&wc);  // a second thread finds it already there, which is fine
  HWND wnd = CreateWindowExW(0, L"NexaNotify", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, inst, NULL);
  NOTIFYICONDATAW nid; ZeroMemory(&nid, sizeof nid);
  nid.cbSize = sizeof nid; nid.hWnd = wnd; nid.uID = 1;
  nid.uFlags = NIF_ICON | NIF_TIP | NIF_INFO;
  // The program's own icon if it has one, the standard application icon if not.
  nid.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  if (!nid.hIcon) nid.hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
  lstrcpynW(nid.szTip, n->title, 128);
  lstrcpynW(nid.szInfoTitle, n->title, 64);
  lstrcpynW(nid.szInfo, n->msg[0] ? n->msg : L" ", 256);
  nid.dwInfoFlags = NIIF_INFO;
  if (wnd && Shell_NotifyIconW(NIM_ADD, &nid)) {
    Sleep(6000);
    Shell_NotifyIconW(NIM_DELETE, &nid);
  }
  if (wnd) DestroyWindow(wnd);
  delete n;
  InterlockedDecrement(&__nexa_notify_live);
  return 0;
}
static void __nexa_notify_wait() { while (__nexa_notify_live > 0) Sleep(20); }
#endif
)NEXA_OS";
            out += "static void __nexa_os_notify(const std::string& title, const std::string& msg) {\n";
            out += "#ifdef _WIN32\n";
            out += R"NEXA_OS(  static volatile LONG hooked = 0;
  if (InterlockedCompareExchange(&hooked, 1, 0) == 0) atexit(__nexa_notify_wait);
  __nexa_Notify* n = new __nexa_Notify;
  __nexa_notify_wide(title, n->title, 64);
  __nexa_notify_wide(msg, n->msg, 256);
  InterlockedIncrement(&__nexa_notify_live);
  HANDLE t = CreateThread(NULL, 0, __nexa_notify_run, n, 0, NULL);
  if (t) CloseHandle(t); else { delete n; InterlockedDecrement(&__nexa_notify_live); }
)NEXA_OS";
            out += "#elif defined(__APPLE__)\n";
            out += "  std::string et, em; for (char c : title) { if (c=='\\\\'||c=='\"') et += '\\\\'; et += c; } for (char c : msg) { if (c=='\\\\'||c=='\"') em += '\\\\'; em += c; }\n";
            out += "  std::string script = \"display notification \\\"\" + em + \"\\\" with title \\\"\" + et + \"\\\"\";\n";
            out += "  const char* argv[] = {\"osascript\", \"-e\", script.c_str(), NULL};\n";
            out += "  (void)__nexa_spawn(argv);\n";
            out += "#else\n";
            out += "  const char* a1[] = {\"notify-send\", title.c_str(), msg.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a1) == 0) return;\n";
            out += "  std::string combined = title + \": \" + msg;\n";
            out += "  const char* a2[] = {\"zenity\", \"--notification\", \"--text\", combined.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a2) == 0) return;\n";
            out += "  const char* a3[] = {\"kdialog\", \"--title\", title.c_str(), \"--passivepopup\", msg.c_str(), \"5\", NULL};\n";
            out += "  (void)__nexa_spawn(a3);\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osDesktop) {
            out += "static void __nexa_os_open(const std::string& target) {\n";
            out += "#ifdef _WIN32\n";
            out += "  ShellExecuteA(NULL, \"open\", target.c_str(), NULL, NULL, SW_SHOWNORMAL);\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  const char* argv[] = {\"open\", target.c_str(), NULL}; (void)__nexa_spawn(argv);\n";
            out += "#else\n";
            out += "  const char* a1[] = {\"xdg-open\", target.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a1) == 0) return;\n";
            out += "  const char* a2[] = {\"gio\", \"open\", target.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a2) == 0) return;\n";
            out += "  const char* a3[] = {\"gvfs-open\", target.c_str(), NULL};\n";
            out += "  (void)__nexa_spawn(a3);\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osPlay) {
            out += "static int __nexa_os_play(const std::string& path) {\n";
            out += "  if (path.empty()) return 0;\n";
            out += "#ifdef NEXA_WASM\n";
            out += "  (void)path; return 0;\n";
            out += "#elif defined(_WIN32)\n";
            out += "  HMODULE mm = LoadLibraryA(\"winmm.dll\");\n";
            out += "  if (!mm) return 0;\n";
            out += "  typedef unsigned long (__stdcall *MciFn)(const char*, char*, unsigned int, void*);\n";
            out += "  MciFn mci = (MciFn)GetProcAddress(mm, \"mciSendStringA\");\n";
            out += "  int ok = 0;\n";
            out += "  if (mci) {\n";
            out += "    std::string q; q.reserve(path.size());\n";
            out += "    for (char c : path) { if (c == '\"') q += '\\\\'; q += c; }\n";
            out += "    mci(\"close nexa_audio\", NULL, 0, NULL);\n";
            out += "    std::string openCmd = \"open \\\"\" + q + \"\\\" alias nexa_audio wait\";\n";
            out += "    if (mci(openCmd.c_str(), NULL, 0, NULL) == 0) {\n";
            out += "      if (mci(\"play nexa_audio wait\", NULL, 0, NULL) == 0) ok = 1;\n";
            out += "      mci(\"close nexa_audio\", NULL, 0, NULL);\n";
            out += "    }\n";
            out += "  }\n";
            out += "  if (!ok) {\n";
            out += "    typedef int (__stdcall *PsFn)(const char*, void*, unsigned long);\n";
            out += "    PsFn ps = (PsFn)GetProcAddress(mm, \"PlaySoundA\");\n";
            out += "    if (ps) ok = ps(path.c_str(), NULL, 0x00020002ul) ? 1 : 0;\n";
            out += "  }\n";
            out += "  FreeLibrary(mm);\n";
            out += "  return ok;\n";
            out += "#elif defined(__APPLE__)\n";
            out += "  const char* argv[] = {\"afplay\", path.c_str(), NULL};\n";
            out += "  return __nexa_spawn(argv) == 0 ? 1 : 0;\n";
            out += "#else\n";
            out += "  const char* a1[] = {\"paplay\", path.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a1) == 0) return 1;\n";
            out += "  const char* a2[] = {\"pw-play\", path.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a2) == 0) return 1;\n";
            out += "  const char* a3[] = {\"aplay\", path.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a3) == 0) return 1;\n";
            out += "  const char* a4[] = {\"ffplay\", \"-nodisp\", \"-autoexit\", \"-loglevel\", \"quiet\", path.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a4) == 0) return 1;\n";
            out += "  const char* a5[] = {\"mpv\", \"--no-video\", \"--really-quiet\", path.c_str(), NULL};\n";
            out += "  if (__nexa_spawn(a5) == 0) return 1;\n";
            out += "  const char* a6[] = {\"mpg123\", \"-q\", path.c_str(), NULL};\n";
            out += "  return __nexa_spawn(a6) == 0 ? 1 : 0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osGrepKeys) {
            out += "static std::string __nexa_os_grepkeys() {\n";
            out += "#ifdef _WIN32\n";
            out += "  int c = _getch();\n";
            out += "  if (c == 0 || c == 224) { int c2 = _getch();\n";
            out += "    if (c2 == 72) return \"Up\"; if (c2 == 80) return \"Down\";\n";
            out += "    if (c2 == 75) return \"Left\"; if (c2 == 77) return \"Right\";\n";
            out += "    if (c2 == 71) return \"Home\"; if (c2 == 79) return \"End\";\n";
            out += "    if (c2 == 73) return \"PageUp\"; if (c2 == 81) return \"PageDown\";\n";
            out += "    return std::string(\"#\") + std::to_string(c2); }\n";
            out += "  if (c == 13) return \"Enter\"; if (c == 27) return \"Escape\";\n";
            out += "  if (c == 9) return \"Tab\"; if (c == 8) return \"Backspace\";\n";
            out += "  if (c >= 32 && c < 127) return std::string(1, (char)c);\n";
            out += "  return std::string(\"#\") + std::to_string(c);\n";
            out += "#elif defined(NEXA_WASM)\n";
            out += "  return \"\";\n";
            out += "#else\n";
            out += "  return __nexa_os_key_read();\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasOs() && usage.osKeyPressed) {
            out += "static int __nexa_os_keypressed() {\n";
            out += "#ifdef _WIN32\n";
            out += "  return _kbhit() ? 1 : 0;\n";
            out += "#elif defined(NEXA_WASM)\n";
            out += "  return 0;\n";
            out += "#else\n";
            out += "  return __nexa_os_key_waiting();\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasFile() && (usage.fileWrite || usage.fileRead)) {
            out += "#include <cstdio>\n";
        }
        if (hasFile() && usage.fileWrite) {
            out += fileWriteRuntimeCpp();
        }
        if (hasFile() && usage.fileRead) {
            out += "#include <string>\n";
            out += fileReadRuntimeCpp();
        }
        if (hasFile() && usage.fileWriteAt) {
            out += fileWriteAtRuntimeCpp();
        }
        if (hasFile() && usage.fileFs) {
            out += fileRuntimeCpp();
            out += fileExtraRuntimeCpp(usage.fileSize64, usage.fileModified, usage.fileStem, usage.fileLines,
                                       usage.fileWalk);
        }
        if (hasTerm() && (usage.termStyle || usage.termScreen || usage.termRaw || usage.termSize || usage.termProgress || usage.termSpinner)) {
            out += termRuntimeCpp(usage.termStyle, usage.termScreen, usage.termRaw, usage.termSize, usage.termProgress, usage.termSpinner);
        }
        if (usage.asm_ || usage.asmIntel) {
            // How an operand is written in the text, by architecture. arm64 names a 32-bit
            // value w0, a double d0 and a float s0; x86 takes the size from the operand.
            // Intel syntax on x86: clang reads it under -masm=intel (NexaC passes it); GCC is
            // switched into it and back around each block.
            out += "#if defined(__aarch64__)\n"
                   "#define __NEXA_ASM_R32 \"%w\"\n#define __NEXA_ASM_F64 \"%d\"\n#define __NEXA_ASM_F32 \"%s\"\n"
                   "#define __NEXA_ASM_FREG \"w\"\n"
                   "#else\n"
                   "#define __NEXA_ASM_R32 \"%\"\n#define __NEXA_ASM_F64 \"%\"\n#define __NEXA_ASM_F32 \"%\"\n"
                   "#define __NEXA_ASM_FREG \"x\"\n"
                   "#endif\n"
                   "#if (defined(__x86_64__) || defined(__i386__)) && !defined(__clang__)\n"
                   "#define __NEXA_ASM_INTEL \".intel_syntax noprefix\\n\\t\"\n"
                   "#define __NEXA_ASM_ATT \"\\n\\t.att_syntax prefix\"\n"
                   "#else\n"
                   "#define __NEXA_ASM_INTEL \"\"\n#define __NEXA_ASM_ATT \"\"\n"
                   "#endif\n"
                   // File scope has no operands, so every x86 compiler can be switched
                   // into Intel syntax there -- and must be: not every clang reads
                   // file-scope assembly under -masm=intel.
                   "#if defined(__x86_64__) || defined(__i386__)\n"
                   "#define __NEXA_ASM_FS_INTEL \".intel_syntax noprefix\\n\\t\"\n"
                   "#define __NEXA_ASM_FS_ATT \"\\n\\t.att_syntax prefix\"\n"
                   "#else\n"
                   "#define __NEXA_ASM_FS_INTEL \"\"\n#define __NEXA_ASM_FS_ATT \"\"\n"
                   "#endif\n";
        }
        if (hasTerm() && (usage.termFlags || !usage.termConsts.empty())) {
            out += termFlagsRuntimeCpp(usage.termFlags, usage.termConsts);
        }
        if (hasRandom() && usage.random) {
            out += "#include <random>\n";
            out += entropyRuntimeCpp();
            out += "static std::mt19937& __nexa_rng() { static std::mt19937 gen(__nexa_entropy_u32()); return gen; }\n";
            out += "static void __nexa_random_seed(int s) { __nexa_rng().seed(static_cast<unsigned>(s)); }\n";
            // std::mt19937's output is fixed by the standard; std::uniform_int_distribution's
            // mapping onto a range is not, and libstdc++, libc++ and MSVC each map it their own
            // way -- random.seed(42) gave different numbers on Linux than on Windows, macOS or a
            // Raspberry Pi. So the mapping is Nexa's: rejection sampling over the generator's
            // 32-bit output, uniform and the same everywhere. min > max is taken as max..min.
            out += "static int __nexa_random_int(int a, int b) {\n"
                   "  if (a > b) { int t = a; a = b; b = t; }\n"
                   "  const unsigned long long span = (unsigned long long)((long long)b - (long long)a) + 1ULL;\n"
                   "  std::mt19937& g = __nexa_rng();\n"
                   "  if (span > 0xFFFFFFFFULL) return (int)((long long)a + (long long)(g() & 0xFFFFFFFFULL));\n"
                   "  const unsigned long long limit = 0x100000000ULL - (0x100000000ULL % span);\n"
                   "  unsigned long long x;\n"
                   "  do { x = (unsigned long long)(g() & 0xFFFFFFFFULL); } while (x >= limit);\n"
                   "  return (int)((long long)a + (long long)(x % span));\n"
                   "}\n";
            // The rest are built on the same generator the same way: arithmetic that is
            // exact, so a seed gives one sequence everywhere. A float is 53 random bits
            // over 2^53 -- every double in [0, 1) that is a multiple of 2^-53, never 1.
            if (usage.randomFloat) {
                out += "static double __nexa_random_float() {\n"
                       "  std::mt19937& g = __nexa_rng();\n"
                       "  const unsigned long long hi = (unsigned long long)(g() & 0xFFFFFFFFULL) >> 5;\n"
                       "  const unsigned long long lo = (unsigned long long)(g() & 0xFFFFFFFFULL) >> 6;\n"
                       "  return (double)(hi * 67108864ULL + lo) / 9007199254740992.0;\n"
                       "}\n"
                       "[[maybe_unused]] static double __nexa_random_float(double a, double b) { return a + (b - a) * __nexa_random_float(); }\n";
            }
            if (usage.randomChance) {
                out += "static bool __nexa_random_chance(double p) { return __nexa_random_float() < p; }\n";
            }
            if (usage.randomBool) {
                out += "static bool __nexa_random_bool() { return ((__nexa_rng()() >> 31) & 1u) != 0; }\n";
            }
            if (usage.randomIndex) {
                out += "static int __nexa_random_index(size_t n) { return n > 1 ? __nexa_random_int(0, (int)(n - 1)) : 0; }\n";
            }
            if (usage.randomShuffle) {
                // Fisher-Yates, from the back: each order equally likely.
                out += "template <class V> static void __nexa_random_shuffle(V& v) {\n"
                       "  for (size_t i = std::size(v); i > 1; i--) {\n"
                       "    const size_t j = (size_t)__nexa_random_int(0, (int)(i - 1));\n"
                       "    if (j != i - 1) { using std::swap; swap(v[i - 1], v[j]); }\n"
                       "  }\n"
                       "}\n";
            }
        }
        if (hasMath() && usage.math) {
            out += "#include <cmath>\n";
            out += "#include <cstdlib>\n";
            out += "#include <algorithm>\n";
        }
        if (hasPhysics() && (usage.physicsQuery || usage.physicsBody)) {
            out += physicsRuntimeCpp(usage.physicsQuery, usage.physicsBody,
                usage.physicsMesh && hasGfx3d(), usage.physicsSquish, usage.physicsCloth);
            if (usage.physicsCloth) out += physicsClothCpp();
        }
        if (hasPhysics() && usage.physicsMesh && !(hasGfx3d() && usage.gfx3d)) {
            out += physicsMeshStubCpp();
        }
        if (hasCrypto() && usage.crypto) {
            CryptoEmit need;
            need.hex = usage.cryptoHex;
            need.xorv = usage.cryptoXor;
            need.base64 = usage.cryptoBase64;
            need.sha256 = usage.cryptoSha256;
            need.sha1 = usage.cryptoSha1;
            need.hmac = usage.cryptoHmac;
            need.random = usage.cryptoRandom;
            if (need.hmac) {
                need.sha256 = true;
                need.hex = true;
            }
            if (need.sha256 || need.sha1) need.hex = true;
            out += cryptoRuntimeCpp(need);
        }
        if (usage.result || (hasHttp() && usage.http)) {
            out += resultRuntimeCpp();
        }
        // io.parse_int / io.parse_float: strict where to_int is lenient. The whole
        // text has to be the number (surrounding whitespace aside), and anything
        // else is an error saying what the text was.
        if (hasIo() && (usage.ioParseInt || usage.ioParseLong || usage.ioParseFloat)) {
            out += "static bool __nexa_parse_rest(const char* e) { while (*e == ' ' || *e == '\\t' || *e == '\\r' || *e == '\\n') e++; return *e == 0; }\n";
        }
        if (hasIo() && usage.ioParseInt) {
            out += "static __nexa_result<int> __nexa_parse_int(const std::string& s) { errno = 0; char* e = nullptr; "
                   "long v = std::strtol(s.c_str(), &e, 10); "
                   "if (e == s.c_str() || !__nexa_parse_rest(e)) return __nexa_result<int>::make_err(std::string(\"not an int: \\\"\") + s + \"\\\"\"); "
                   "if (errno == ERANGE || v < INT_MIN || v > INT_MAX) return __nexa_result<int>::make_err(std::string(\"out of range for an int: \\\"\") + s + \"\\\"\"); "
                   "return __nexa_result<int>::make_ok((int)v); }\n";
        }
        if (hasIo() && usage.ioParseLong) {
            out += "static __nexa_result<long long> __nexa_parse_long(const std::string& s) { errno = 0; char* e = nullptr; "
                   "long long v = std::strtoll(s.c_str(), &e, 10); "
                   "if (e == s.c_str() || !__nexa_parse_rest(e)) return __nexa_result<long long>::make_err(std::string(\"not a long: \\\"\") + s + \"\\\"\"); "
                   "if (errno == ERANGE) return __nexa_result<long long>::make_err(std::string(\"out of range for a long: \\\"\") + s + \"\\\"\"); "
                   "return __nexa_result<long long>::make_ok(v); }\n";
        }
        if (hasIo() && usage.ioParseFloat) {
            // A NaN or infinity is a number strtod reads but not one a program asked for.
            out += "static bool __nexa_finite(double v) { return v == v && v - v == 0.0; }\n";
            out += "static __nexa_result<double> __nexa_parse_float(const std::string& s) { errno = 0; char* e = nullptr; "
                   "double v = std::strtod(s.c_str(), &e); "
                   "if (e == s.c_str() || !__nexa_parse_rest(e)) return __nexa_result<double>::make_err(std::string(\"not a number: \\\"\") + s + \"\\\"\"); "
                   "if (errno == ERANGE || !__nexa_finite(v)) return __nexa_result<double>::make_err(std::string(\"out of range for a float: \\\"\") + s + \"\\\"\"); "
                   "return __nexa_result<double>::make_ok(v); }\n";
        }
        if (hasHttp() && usage.http) {
            out += httpRuntimeCpp(usage.httpSimple, usage.httpResponse, usage.httpServer);
        }
        // tcp.* and udp.* are the same sockets under two protocols, so the
        // typedefs and the Winsock wake-up are emitted once ahead of both --
        // and only when at least one of them is actually called.
        if ((hasTcp() && usage.tcp) || (hasUdp() && usage.udp) || (hasTcp() && usage.upnp)) {
            out += socketPlatformCpp();
        }
        if (hasTcp() && usage.tcp) {
            out += tcpRuntimeCpp(usage.tcpConnect, usage.tcpListen, usage.tcpTimeout);
        }
        if (hasUdp() && usage.udp) {
            out += udpRuntimeCpp(usage.udpSender, usage.thread);
        }
        if (hasTcp() && usage.upnp) {
            out += upnpRuntimeCpp();
        }
        // std/gfx and std/gfx3d both play sound, and there is one mixer between
        // them -- emitted once ahead of both, the same way socketPlatformCpp is
        // emitted once ahead of tcp and udp. Not merely to save the lines: two
        // copies would be two mixers opening the same device twice, which gets
        // you two streams fighting over the speaker on waveOut and an outright
        // failure on /dev/dsp, so a program that drew in both 2D and 3D would
        // have had broken audio that neither module could explain.
        //
        // The mixer's output leaves through gfx.sample's enqueue path and it
        // opens the stream itself, so a program that only says play still
        // carries the platform audio block underneath it.
        const bool wantSound = (hasGfx() && usage.gfx && usage.gfxSound) ||
                               (hasGfx3d() && usage.gfx3d && usage.gfx3dSound);
        const bool wantAudio = wantSound ||
                               (hasGfx() && usage.gfx && usage.gfxAudio) ||
                               (hasGfx3d() && usage.gfx3d && usage.gfx3dAudio);
        if (wantAudio) {
            out += soundStackCpp(wantAudio, wantSound);
        }
        // And the stubs for whichever half of it is absent, so that gfx.close,
        // gfx.poll and gfx3d's own can name all three hooks unconditionally.
        if ((hasGfx() && usage.gfx) || (hasGfx3d() && usage.gfx3d)) {
            out += soundHooksCpp(wantAudio, wantSound);
        }
        // Gamepads, the same bargain as the mixer above: one reader behind
        // std/gfx and std/gfx3d, emitted once ahead of both. Two copies would
        // be two XInput handles and two open joystick descriptors reading the
        // same four pads, and on Linux the second open is the one that fails.
        // Nothing in the reader touches a window, so gfx3d gets all of it
        // without std/gfx being included at all.
        // Only std/gfx3d's use brings it up here. std/gfx goes on writing the
        // reader out where it always did, in the middle of its own runtime, so
        // a program that was reading pads before this is generated unchanged.
        // Rumbling a pad needs the table and the sampler under it, so either
        // call brings the block; reading one does not bring the rumble.
        const bool g3Pad = hasGfx3d() && usage.gfx3d && (usage.gfx3dPad || usage.gfx3dPadRumble);
        const bool gfxPad = hasGfx() && usage.gfx && (usage.gfxPad || usage.gfxPadRumble);
        const bool wantRumble = (hasGfx() && usage.gfx && usage.gfxPadRumble) ||
                                (hasGfx3d() && usage.gfx3d && usage.gfx3dPadRumble);
        const bool padAhead = g3Pad;
        if (padAhead) {
            out += gfxPadHeadersCpp();
            // wantRumble, not gfx3d's alone: when the block comes up here it is
            // the only copy, so it has to carry whichever module asked to rumble.
            out += gfxPadStackCpp(wantRumble);
        }
        // The thread pool behind gfx.threads and gfx3d.threads, ahead of both
        // runtimes, whose loops call into it.
        const bool wantPar = usage.gfxThreads && ((hasGfx() && usage.gfx) || (hasGfx3d() && usage.gfx3d));
        if (wantPar) out += parRowsCpp();
        if (hasGfx() && usage.gfx) {
            GfxNeed need;
            need.alpha = usage.gfxAlpha;
            need.plot = usage.gfxPlot;
            need.get = usage.gfxGet;
            need.shapesFill = usage.gfxShapesFill;
            need.shapesOutline = usage.gfxShapesOutline;
            need.arc = usage.gfxArc;
            need.pie = usage.gfxPie;
            need.roundRect = usage.gfxRoundRect;
            need.fillRoundRect = usage.gfxFillRoundRect;
            need.line = usage.gfxLine;
            need.lineThick = usage.gfxLineThick;
            need.smooth = usage.gfxSmooth;
            need.text = usage.gfxText;
            need.mouse = usage.gfxMouse;
            need.keys = usage.gfxKeys;
            need.keyEdge = usage.gfxKeyEdge;
            need.typed = usage.gfxTyped;
            need.wheel = usage.gfxWheel;
            need.pad = gfxPad;
            need.padRumble = wantRumble;
            // Already written out above, for gfx3d. gfx keeps its poll hook.
            need.padShared = padAhead;
            need.imageStore = usage.gfxImageStore;
            need.imageLoad = usage.gfxImage;
            need.blit = usage.gfxBlit;
            need.blitRot = usage.gfxBlitRot;
            need.icon = usage.gfxIcon;
            need.save = usage.gfxSave;
            need.openDialog = usage.gfxOpenDialog;
            need.drop = usage.gfxDrop;
            need.audio = wantAudio;
            need.sound = wantSound;
            need.cursor = usage.gfxCursor;
            need.window = usage.gfxWindow;
            need.borderless = usage.gfxBorderless;
            need.ontop = usage.gfxOntop;
            need.transparent = usage.gfxTransparent;
            // Cross-group dependency, the same way hmac pulls in sha256: a blit
            // needs the table it blits out of, and loading an image needs
            // somewhere to put what it loaded. (A blit already implies the load:
            // the usage scan counts every gfx.blit as one, because a path blit
            // decodes the file itself.)
            need.upload = usage.gfxUpload;
            if (need.blit || need.blitRot || need.icon || need.imageLoad || need.upload) need.imageStore = true;
            // need.audio and need.sound are the combined flags worked out above
            // rather than this module's own: what they gate here is no longer
            // the stack itself but the declarations gfx.close() and gfx.poll()
            // reach it through, and those have to match what was emitted for
            // the program, not for gfx. A gfx window in a program whose only
            // sounds are gfx3d's still has a real mixer to pump, and writing
            // the empty stub instead would be a redefinition of it.
            // The browser has no file dialog that returns a path: gfx.open_dialog
            // clicks a hidden <input> and the file it picks arrives the same way
            // a dragged one does, through gfx.drop(). So a dialog needs the drop
            // family under it, on every slice -- one emitted runtime, not four.
            if (need.openDialog) need.drop = true;
            // A snapshot is taken by asking the live reader once per key name,
            // so the edge readers need the whole of gfx.key() underneath them.
            if (need.keyEdge) need.keys = true;
            need.ui = usage.ui;
            if (wantPar) {
                std::string g = gfxRuntimeCpp(need);
                gfxApplyThreads(g);
                out += g;
            } else {
                out += gfxRuntimeCpp(need);
            }
            if (usage.ui) out += uiForwardDeclsCpp();
        }
        if (hasGfx3d() && usage.gfx3d) {
            // The flag is gfx3d's own use, not wantPad: when it is std/gfx that
            // reads the pads, gfx.poll takes the snapshot and a second one taken
            // by gfx3d.poll in the same frame would leave pad_pressed with
            // nothing between the two samples to report.
            {
                std::string g3 = gfx3dRuntimeCpp(usage.gfx3dPad, usage.gfx3dShader, usage.gfx3dAa, usage.gfx3dFog, usage.gfx3dMirror, usage.gfx3dShadow, usage.gfx3dLamp, usage.gfx3dGlint, usage.gfx3dBloom,
                                                 usage.gfx3dRays, usage.gfx3dGrade, usage.gfx3dTile, usage.gfx3dRelief, usage.gfx3dMerge,
                                                 usage.gfx3dTexture);
                if (usage.gfx3dSave) gfx3dApplySaveHook(g3);
                if (usage.gfx3dWeather) gfx3dApplyWeather(g3, usage.gfx3dTerrain);
                if (usage.gfx3dMouseLook) gfx3dApplyMouseLook(g3);
                if (usage.gfx3dGltf) gfx3dApplyGltfRuntime(g3);
                if (wantPar) gfx3dApplyThreads(g3);
                out += g3;
            }
            if (usage.gfx3dEllipsoid) out += gfx3dEllipsoidCpp();
            // After the runtime, not before: the model block draws through
            // __nexa_g3_vert_n and the vertex batch, which are defined up there.
            // Before the model block and after the runtime: it swaps the
            // globals the drawing code reads its locations out of.
            if (usage.gfx3dShader) out += gfx3dShaderCpp();
            if (usage.gfx3dModel || usage.physicsMesh) {
                std::string models = gfx3dModelCpp();
                if (usage.gfx3dMerge) gfx3dApplyMergeModel(models);
                out += models;
                if (usage.gfx3dMerge) out += gfx3dMergeCpp();
            }
            if (usage.physicsMesh) out += physicsMeshCpp(usage.physicsBody);
            // gfx3d.texture decodes with std/gfx's decoder. Both chunks are
            // guarded, so if gfx.image already brought them they are empty here.
            if (usage.gfx3dTexture) {
                out += gfx3dTextureHeadersCpp();
                out += gfxReadFileCpp();
                out += gfxImageDecoderCpp();
                std::string tx = gfx3dTextureCpp();
                if (usage.gfx3dGltf) gfx3dApplyGltfTexture(tx);
                out += tx;
                // After the textures, whose pixels it reads, and the models,
                // whose table its mesh goes in.
                if (usage.gfx3dTerrain) out += gfx3dTerrainCpp();
                // After both: a glTF model goes in the model table and its
                // picture in the texture table.
                if (usage.gfx3dGltf) out += gfx3dGltfCpp();
            }
            // std/gfx drawn over the 3D window. The bridge needs both runtimes
            // in front of it -- gfx's framebuffer and gfx3d's GL table -- so it
            // comes last. Only for a program that actually draws with gfx: one
            // that reaches it for nothing but gfx.play would otherwise upload a
            // full-window texture every frame to show nothing at all. Anything
            // else gets the four hooks gfx3d names as empty bodies.
            const bool gfxDraws = hasGfx() && usage.gfx &&
                (usage.gfxPlot || usage.gfxShapesFill || usage.gfxShapesOutline ||
                 usage.gfxArc || usage.gfxPie || usage.gfxRoundRect ||
                 usage.gfxFillRoundRect || usage.gfxLine || usage.gfxLineThick ||
                 usage.gfxSmooth ||
                 usage.gfxText || usage.gfxBlit || usage.gfxBlitRot);
            std::string ov = gfxDraws ? gfx3dOverlayCpp() : gfx3dOverlayStubsCpp();
            if (gfxDraws && usage.gfx3dShadow) gfx3dApplyShadowOverlay(ov);
            out += ov;
            // Last: it reads gfx3d's frame and, when there is one, gfx's layer.
            if (usage.gfx3dSave) out += gfx3dSaveCpp(gfxDraws, usage.gfx3dBloom || usage.gfx3dRays || usage.gfx3dGrade);
        }
        if (hasJson() && usage.json) {
            out += jsonRuntimeCpp();
        }
        // Core string methods (value.upper(), value.split(...), ...) need no #include from the user.
        if (usage.str) {
            out += "#include <string>\n";
            out += "#include <cctype>\n";
        }
        if (hasTime() && usage.timeSleep) {
            // On wasm the page's thread must hand control back to the browser to sleep
            // (emscripten_sleep, built with ASYNCIFY); a thread of the program is a worker,
            // which may block, so it waits as natively.
            out += "#ifdef __EMSCRIPTEN__\n#include <emscripten.h>\n";
            if (usage.wasm) out += "#include <time.h>\n#ifdef __EMSCRIPTEN_PTHREADS__\n#include <emscripten/threading.h>\n#endif\n";
            out += "#elif defined(_WIN32)\n#include <windows.h>\n#else\n#include <time.h>\n#endif\n";
            out += "static void __nexa_time_sleep_ms(int __ms) {\n";
            out += "  if (__ms < 0) __ms = 0;\n";
            out += "#ifdef __EMSCRIPTEN__\n";
            if (usage.wasm) {
                out += "#ifdef __EMSCRIPTEN_PTHREADS__\n";
                out += "  if (!emscripten_is_main_browser_thread()) {\n";
                out += "    struct timespec __ts;\n";
                out += "    __ts.tv_sec = __ms / 1000;\n";
                out += "    __ts.tv_nsec = static_cast<long>((__ms % 1000) * 1000000L);\n";
                out += "    nanosleep(&__ts, nullptr);\n";
                out += "    return;\n";
                out += "  }\n";
                out += "#endif\n";
            }
            out += "  emscripten_sleep(static_cast<unsigned>(__ms));\n";
            out += "#elif defined(_WIN32)\n";
            out += "  Sleep(static_cast<DWORD>(__ms));\n";
            out += "#else\n";
            out += "  struct timespec __ts;\n";
            out += "  __ts.tv_sec = __ms / 1000;\n";
            out += "  __ts.tv_nsec = static_cast<long>((__ms % 1000) * 1000000L);\n";
            out += "  nanosleep(&__ts, nullptr);\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (hasTime() && usage.timeWall) {
            // The wall clock, in milliseconds since 1970 UTC. Unlike now_ms it can
            // jump -- the user sets the clock, NTP corrects it -- so it is for
            // saying when, and now_ms is for measuring how long.
            out += R"NEXA_TIME(#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif
static long long __nexa_time_unix_ms() {
#ifdef _WIN32
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  const unsigned long long t = ((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
  return (long long)(t / 10000ULL) - 11644473600000LL;  // 100 ns ticks since 1601
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
  return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
#endif
}
static long long __nexa_time_unix() { return __nexa_time_unix_ms() / 1000; }
)NEXA_TIME";
        }
        if (hasTime() && usage.timeCalendar) {
            // A time broken into a local (or UTC) date, by the C library's own
            // tables: the machine's time zone and daylight saving come with it.
            out += R"NEXA_TIME(#include <ctime>
static bool __nexa_time_tm(long long t, bool utc, struct tm* out) {
  const time_t tt = (time_t)t;
#ifdef _WIN32
  return (utc ? gmtime_s(out, &tt) : localtime_s(out, &tt)) == 0;
#else
  return (utc ? gmtime_r(&tt, out) : localtime_r(&tt, out)) != nullptr;
#endif
}
[[maybe_unused]] static int __nexa_time_part(long long t, int which) {
  struct tm m;
  if (!__nexa_time_tm(t, false, &m)) return 0;
  switch (which) {
    case 0: return m.tm_year + 1900;
    case 1: return m.tm_mon + 1;
    case 2: return m.tm_mday;
    case 3: return m.tm_hour;
    case 4: return m.tm_min;
    case 5: return m.tm_sec;
    default: return m.tm_wday;  // 0 is Sunday
  }
}
)NEXA_TIME";
        }
        if (hasTime() && usage.timeFormat) {
            // strftime, with the pattern checked first: an unknown %-code stops a
            // Windows program dead (the C runtime's invalid-parameter handler),
            // so only the C99 codes both C libraries take reach it, and anything
            // else is printed as written.
            out += R"NEXA_TIME(#include <string>
#include <cstring>
static std::string __nexa_time_format(const std::string& pat, long long t, bool utc) {
  struct tm m;
  if (!__nexa_time_tm(t, utc, &m)) return std::string();
  std::string f;
  f.reserve(pat.size() + 8);
  for (size_t i = 0; i < pat.size(); i++) {
    if (pat[i] != '%') { f += pat[i]; continue; }
    if (i + 1 < pat.size() && pat[i + 1] && std::strchr("aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%", pat[i + 1])) {
      f += '%';
      f += pat[++i];
    } else {
      f += "%%";
    }
  }
  char buf[256];
  size_t k = std::strftime(buf, sizeof buf, f.c_str(), &m);
  if (k > 0 || f.empty()) return std::string(buf, k);
  std::string big(4096, '\0');
  k = std::strftime(&big[0], big.size(), f.c_str(), &m);
  big.resize(k);
  return big;
}
)NEXA_TIME";
        }
        if (hasTime() && usage.timeChrono) {
            out += "#ifdef _WIN32\n#include <windows.h>\n#else\n#include <time.h>\n#endif\n";
            out += "static double __nexa_time_now_ms() {\n";
            out += "#ifdef _WIN32\n";
            out += "  static LARGE_INTEGER __freq;\n";
            out += "  static int __ready = 0;\n";
            out += "  if (!__ready) {\n";
            out += "    if (!QueryPerformanceFrequency(&__freq) || __freq.QuadPart == 0) return (double)GetTickCount64();\n";
            out += "    __ready = 1;\n";
            out += "  }\n";
            out += "  LARGE_INTEGER __c;\n";
            out += "  QueryPerformanceCounter(&__c);\n";
            out += "  return (double)__c.QuadPart * 1000.0 / (double)__freq.QuadPart;\n";
            out += "#else\n";
            out += "  struct timespec __ts;\n";
            out += "  if (clock_gettime(CLOCK_MONOTONIC, &__ts) != 0) return 0;\n";
            out += "  return (double)__ts.tv_sec * 1000.0 + (double)__ts.tv_nsec / 1000000.0;\n";
            out += "#endif\n";
            out += "}\n";
        }
        if (usage.bits) {
            out += R"NEXA_BITS(#include <cstring>
[[maybe_unused]] static unsigned int __nexa_bits32(float f) { unsigned int u; std::memcpy(&u, &f, 4); return u; }
[[maybe_unused]] static unsigned long long __nexa_bits64(double d) { unsigned long long u; std::memcpy(&u, &d, 8); return u; }
[[maybe_unused]] static float __nexa_from_bits32(unsigned int u) { float f; std::memcpy(&f, &u, 4); return f; }
[[maybe_unused]] static double __nexa_from_bits64(unsigned long long u) { double d; std::memcpy(&d, &u, 8); return d; }
)NEXA_BITS";
        }
        if (hasThread() && usage.threadMutex) {
            // thread.mutex(): the OS's own lock, recursive -- a thread that holds it
            // can take it again (a function that locks, called from one that already
            // has), and gives it up when it has unlocked as often as it locked. A
            // handle indexes a fixed table written once per mutex, so lock and unlock
            // read it with no lock of their own: the only cost is the mutex's.
            out += R"NEXA_THREAD(#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef CRITICAL_SECTION __nexa_mutex_t;
#else
#include <pthread.h>
typedef pthread_mutex_t __nexa_mutex_t;
#endif
#include <cstdlib>
#define NEXA_MUTEX_MAX 4096
static __nexa_mutex_t* __nexa_mutexes[NEXA_MUTEX_MAX];
static int __nexa_mutex_count = 0;
static int __nexa_thread_mutex() {
  __nexa_mutex_t* m = (__nexa_mutex_t*)std::malloc(sizeof(__nexa_mutex_t));
  if (!m) return 0;
  const int id = __atomic_add_fetch(&__nexa_mutex_count, 1, __ATOMIC_ACQ_REL);
  if (id >= NEXA_MUTEX_MAX) { std::free(m); return 0; }  // 0 names no mutex
#ifdef _WIN32
  InitializeCriticalSection(m);
#else
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(m, &a);
  pthread_mutexattr_destroy(&a);
#endif
  __atomic_store_n(&__nexa_mutexes[id], m, __ATOMIC_RELEASE);
  return id;
}
static __nexa_mutex_t* __nexa_mutex_at(int id) {
  return (id > 0 && id < NEXA_MUTEX_MAX) ? __atomic_load_n(&__nexa_mutexes[id], __ATOMIC_ACQUIRE) : nullptr;
}
[[maybe_unused]] static void __nexa_thread_lock(int id) {
  __nexa_mutex_t* m = __nexa_mutex_at(id);
  if (!m) return;
#ifdef _WIN32
  EnterCriticalSection(m);
#else
  pthread_mutex_lock(m);
#endif
}
[[maybe_unused]] static void __nexa_thread_unlock(int id) {
  __nexa_mutex_t* m = __nexa_mutex_at(id);
  if (!m) return;
#ifdef _WIN32
  LeaveCriticalSection(m);
#else
  pthread_mutex_unlock(m);
#endif
}
)NEXA_THREAD";
        }
        if (hasThread() && usage.thread) {
            // Threads on the OS's own calls -- CreateThread / pthread_create, SRW locks /
            // pthread mutexes -- rather than std::thread, std::mutex and
            // std::condition_variable. Those wrap the same calls, but their prebuilt code
            // throws system_error, which linked the whole C++ exception runtime into every
            // threaded program (~50KB). Same threads, same default stack, same blocking.
            // A record stays put for the program's life: a handle is an index into the list.
            out += "#include <vector>\n";
            out += "#include <functional>\n";
            out += "#ifdef _WIN32\n";
            out += "#ifndef WIN32_LEAN_AND_MEAN\n";
            out += "#define WIN32_LEAN_AND_MEAN\n";
            out += "#endif\n";
            out += "#include <windows.h>\n";
            out += "#else\n";
            out += "#include <pthread.h>\n";
            out += "#endif\n";
            out += "struct __nexa_thread_rec {\n";
            out += "  std::function<void()> fn;\n";
            out += "#ifdef _WIN32\n";
            out += "  HANDLE h = nullptr;\n";
            out += "#else\n";
            out += "  pthread_t h{};\n";
            out += "#endif\n";
            out += "  bool started = false;\n";
            out += "  bool joined = false;\n";
            out += "};\n";
            out += "#ifdef _WIN32\n";
            out += "static DWORD WINAPI __nexa_thread_entry(LPVOID p) { static_cast<__nexa_thread_rec*>(p)->fn(); return 0; }\n";
            out += "#else\n";
            out += "static void* __nexa_thread_entry(void* p) { static_cast<__nexa_thread_rec*>(p)->fn(); return nullptr; }\n";
            out += "#endif\n";
            out += "static bool __nexa_thread_start(__nexa_thread_rec* r) {\n";
            out += "#ifdef _WIN32\n";
            out += "  r->h = CreateThread(nullptr, 0, __nexa_thread_entry, r, 0, nullptr);\n";
            out += "  r->started = r->h != nullptr;\n";
            out += "#else\n";
            out += "  r->started = pthread_create(&r->h, nullptr, __nexa_thread_entry, r) == 0;\n";
            out += "#endif\n";
            out += "  return r->started;\n";
            out += "}\n";
            out += "static void __nexa_thread_wait(__nexa_thread_rec* r) {\n";
            out += "  if (!r->started || r->joined) return;\n";
            out += "#ifdef _WIN32\n";
            out += "  WaitForSingleObject(r->h, INFINITE);\n";
            out += "  CloseHandle(r->h);\n";
            out += "#else\n";
            out += "  pthread_join(r->h, nullptr);\n";
            out += "#endif\n";
            out += "  r->joined = true;\n";
            out += "}\n";
            // The handle tables are shared by every thread -- a thread may spawn and join
            // threads of its own -- so each look-up or change holds this lock.
            out += "#ifdef _WIN32\n";
            out += "static SRWLOCK __nexa_threads_mu = SRWLOCK_INIT;\n";
            out += "static void __nexa_threads_lock() { AcquireSRWLockExclusive(&__nexa_threads_mu); }\n";
            out += "static void __nexa_threads_unlock() { ReleaseSRWLockExclusive(&__nexa_threads_mu); }\n";
            out += "#else\n";
            out += "static pthread_mutex_t __nexa_threads_mu = PTHREAD_MUTEX_INITIALIZER;\n";
            out += "static void __nexa_threads_lock() { pthread_mutex_lock(&__nexa_threads_mu); }\n";
            out += "static void __nexa_threads_unlock() { pthread_mutex_unlock(&__nexa_threads_mu); }\n";
            out += "#endif\n";
            out += "static std::vector<__nexa_thread_rec*> __nexa_threads;\n";
            out += "static int __nexa_thread_spawn_rec(std::function<void()> fn) {\n";
            out += "  __nexa_thread_rec* r = new __nexa_thread_rec();\n";
            out += "  r->fn = std::move(fn);\n";
            out += "  __nexa_threads_lock();\n";
            out += "  __nexa_threads.push_back(r);\n";
            out += "  const int idx = static_cast<int>(__nexa_threads.size()) - 1;\n";
            out += "  __nexa_threads_unlock();\n";
            out += "  __nexa_thread_start(r);\n";
            out += "  return idx;\n";
            out += "}\n";
            // A program that only ever spawns a call -- thread.spawn(f(x)) --
            // reaches the lambda form below and never this one.
            // Any return type: a function that returns a value runs for its effects.
            out += "template <class __R> [[maybe_unused]] static int __nexa_thread_spawn(__R (*fn)()) {\n";
            out += "  return __nexa_thread_spawn_rec([fn]() { (void)fn(); });\n";
            out += "}\n";
            if (usage.threadLambda) {
                out += "static int __nexa_thread_spawn_fn(std::function<void()> fn) { return __nexa_thread_spawn_rec(std::move(fn)); }\n";
            }
            // A joined thread's record is freed there (joining it again does nothing); left
            // to the vector, every one showed as a leak in a --debug build's LeakSanitizer.
            out += "static void __nexa_thread_join(int idx) {\n";
            out += "  __nexa_thread_rec* r = nullptr;\n";
            out += "  __nexa_threads_lock();\n";
            out += "  if (idx >= 0 && static_cast<size_t>(idx) < __nexa_threads.size()) {\n";
            out += "    r = __nexa_threads[idx];\n";
            out += "    __nexa_threads[idx] = nullptr;\n";
            out += "  }\n";
            out += "  __nexa_threads_unlock();\n";
            out += "  if (!r) return;\n";
            out += "  __nexa_thread_wait(r);\n";
            out += "  delete r;\n";
            out += "}\n";
            if (usage.threadWorker) {
                out += "#include <deque>\n";
                out += "struct __nexa_worker {\n";
                out += "  __nexa_thread_rec t;\n";
                out += "#ifdef _WIN32\n";
                out += "  SRWLOCK mu = SRWLOCK_INIT;\n";
                out += "  CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT;\n";
                out += "#else\n";
                out += "  pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;\n";
                out += "  pthread_cond_t cv = PTHREAD_COND_INITIALIZER;\n";
                out += "#endif\n";
                out += "  std::deque<std::function<void()>> jobs;\n";
                out += "  bool stop = false;\n";
                out += "#ifdef _WIN32\n";
                out += "  void lock() { AcquireSRWLockExclusive(&mu); }\n";
                out += "  void unlock() { ReleaseSRWLockExclusive(&mu); }\n";
                out += "  void wait() { SleepConditionVariableSRW(&cv, &mu, INFINITE, 0); }\n";
                out += "  void wake() { WakeConditionVariable(&cv); }\n";
                out += "#else\n";
                out += "  void lock() { pthread_mutex_lock(&mu); }\n";
                out += "  void unlock() { pthread_mutex_unlock(&mu); }\n";
                out += "  void wait() { pthread_cond_wait(&cv, &mu); }\n";
                out += "  void wake() { pthread_cond_signal(&cv); }\n";
                out += "#endif\n";
                out += "};\n";
                out += "static std::vector<__nexa_worker*> __nexa_workers;\n";
                out += "static int __nexa_thread_worker_create() {\n";
                out += "  __nexa_worker* wp = new __nexa_worker();\n";
                out += "  wp->t.fn = [wp]() {\n";
                out += "    while (true) {\n";
                out += "      wp->lock();\n";
                out += "      while (!wp->stop && wp->jobs.empty()) wp->wait();\n";
                out += "      if (wp->stop && wp->jobs.empty()) { wp->unlock(); return; }\n";
                out += "      std::function<void()> job = std::move(wp->jobs.front());\n";
                out += "      wp->jobs.pop_front();\n";
                out += "      wp->unlock();\n";
                out += "      if (job) job();\n";
                out += "    }\n";
                out += "  };\n";
                out += "  __nexa_thread_start(&wp->t);\n";
                out += "  __nexa_threads_lock();\n";
                out += "  __nexa_workers.push_back(wp);\n";
                out += "  const int idx = static_cast<int>(__nexa_workers.size()) - 1;\n";
                out += "  __nexa_threads_unlock();\n";
                out += "  return idx;\n";
                out += "}\n";
                // Queued under the table lock, so a join elsewhere cannot free the worker
                // in between; the worker thread itself never takes that lock.
                out += "static void __nexa_thread_worker_run(int idx, std::function<void()> fn) {\n";
                out += "  __nexa_threads_lock();\n";
                out += "  if (idx >= 0 && static_cast<size_t>(idx) < __nexa_workers.size() && __nexa_workers[idx]) {\n";
                out += "    __nexa_worker& wp = *__nexa_workers[idx];\n";
                out += "    wp.lock();\n";
                out += "    wp.jobs.push_back(std::move(fn));\n";
                out += "    wp.unlock();\n";
                out += "    wp.wake();\n";
                out += "  }\n";
                out += "  __nexa_threads_unlock();\n";
                out += "}\n";
                // Freed once stopped, as a joined thread is; run or join on it after does nothing.
                out += "static void __nexa_thread_worker_join(int idx) {\n";
                out += "  __nexa_worker* w = nullptr;\n";
                out += "  __nexa_threads_lock();\n";
                out += "  if (idx >= 0 && static_cast<size_t>(idx) < __nexa_workers.size()) {\n";
                out += "    w = __nexa_workers[idx];\n";
                out += "    __nexa_workers[idx] = nullptr;\n";
                out += "  }\n";
                out += "  __nexa_threads_unlock();\n";
                out += "  if (!w) return;\n";
                out += "  w->lock();\n";
                out += "  w->stop = true;\n";
                out += "  w->unlock();\n";
                out += "  w->wake();\n";
                out += "  __nexa_thread_wait(&w->t);\n";
                out += "  delete w;\n";
                out += "}\n";
            }
        }
        if (hasDll() && usage.dll) {
            out += "#include <vector>\n";
            out += "#ifdef _WIN32\n";
            out += "#include <windows.h>\n";
            out += "#elif defined(NEXA_WASM) && !defined(__EMSCRIPTEN__)\n";
            out += "#else\n";
            out += "#include <dlfcn.h>\n";
            out += "#endif\n";
            out += "static std::vector<void*> __nexa_dll_handles;\n";
            if (usage.dllLoadExpr) {
                // Handle = index into __nexa_dll_handles, as a let's dll.load makes it.
                out += "#include <string>\n";
                out += "static int __nexa_dll_load(const std::string& path) {\n";
                out += "#ifdef _WIN32\n";
                out += "    __nexa_dll_handles.push_back((void*)LoadLibraryA(path.c_str()));\n";
                out += "#elif defined(NEXA_WASM) && !defined(__EMSCRIPTEN__)\n";
                out += "    (void)path;\n";
                out += "    __nexa_dll_handles.push_back(nullptr);\n";
                out += "#else\n";
                out += "    __nexa_dll_handles.push_back(dlopen(path.c_str(), RTLD_LAZY));\n";
                out += "#endif\n";
                out += "    return (int)__nexa_dll_handles.size() - 1;\n";
                out += "}\n";
            }
        }
        return dedupUnconditionalIncludes(out);
    }

    std::string getCppIncludes() const {
        CppUsage all;
        all.ioPrint = all.ioReadln = all.ioGetline = all.ioToInt = all.ioToFloat = all.ioFlush = true;
        all.osSystem = all.osExec = all.osGetenv = all.osPlatform = all.osExeDir = true;
        all.osGetProcessId = true;
        all.osWindowControl = all.osMessageBox = all.osGrepKeys = all.osKeyPressed = true;
        all.osType = true;
        all.osLock = all.osShutdown = all.osReboot = all.osSuspend = all.osLogout = true;
        all.osAudio = true;
        all.osBrightnessSet = all.osBrightnessGet = true;
        all.osClipSet = all.osClipGet = true;
        all.osDesktop = all.osNotify = true;
        all.osLoad = true;
        all.osSave = true;
        all.osPlay = true;
        all.osSpawn = true;
        all.osTempDir = all.osArch = all.osCpuCount = all.osWhich = all.osCwd = all.osInfo = all.osMem = true;
        all.osExit = all.osHostname = all.osUsername = all.osHome = all.osSetenv = true;
        all.file = all.fileIo = all.fileWrite = all.fileRead = all.fileFs = all.random = all.math = all.time = all.timeSleep = all.timeChrono = all.timeWall = all.timeCalendar = all.timeFormat = all.thread = all.dll = true;
        all.physicsQuery = all.physicsBody = all.physicsMesh = all.physicsSquish = all.physicsCloth = true;
        all.str = true;
        return getCppIncludes(all);
    }

private:
    std::set<std::string> enabled_;
    bool inlineCppBlocks_ = false;
    bool inlineCppNeedsCxxRuntime_ = false;
    bool hasCppHeader_ = false;
    bool hasForeignHeader_ = false;
    bool hasThrowingHeader_ = false;
    std::vector<CUnit> cUnits_;
    std::map<std::string, std::string> cMains_;
};

}  // namespace nexa
