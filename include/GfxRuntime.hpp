#pragma once

#include <string>

#include "X11WireRuntime.hpp"

namespace nexa {

// Which gfx helpers to emit. The runtime is ~2,800 lines and a program that
// only opens a window and draws reaches a small corner of it, so the
// transpiler records which gfx builtins were called (Modules::CppUsage) and
// every group below is emitted only when something can reach it. This is dead
// code removal: a program that uses a feature gets byte-identical code.
//
// The groups are deliberately coarse. `shapesFill` is one flag for
// fill/rect/fill_circle/fill_ellipse/fill_tri/fill_poly rather than six,
// because a six-way dependency table is a maintenance cost that buys back
// eighty lines. The internal helpers -- spans, line clipping, the ellipse
// maths, the u8 clamp -- are derived from these flags in gfxRuntimeCpp below
// rather than tracked separately.
//
// Window open/close/poll/present/closed/clear, the framebuffer plumbing every
// draw goes through, the frame limiter (every window is capped, at 60 until
// gfx.maxfps says otherwise) and gfx.fullscreen are always emitted. fullscreen is not
// optional because the Win32 window procedure and the Emscripten key handler
// call it themselves: maximising a window is a way into fullscreen that does
// not go through gfx.fullscreen, so slicing it would change behaviour rather
// than remove dead code.
//
// gfx.borderless is the other half of that argument and comes out the other
// way: nothing but the call itself takes a window's frame off, so a program
// that never says gfx.borderless cannot become borderless by any other route
// and the function is sliced like gfx.cursor. What is *not* sliced is the one
// `borderless` flag in __nexa_Gfx, because fullscreen reads it -- on Windows
// both states are WS_POPUP, and telling them apart is what stops
// gfx.fullscreen(0) growing back a frame the program asked to remove.
//
// gfx.ontop is the same shape again, field and all: the function is sliced,
// the `ontop` flag is not, because the Win32 fullscreen path picks the window
// it inserts itself after out of it and would otherwise drop a program out of
// the topmost band on the way back from fullscreen.
//
// gfx.transparent is the third of the overlay trio and the same shape a third
// time, with more behind the flag than either neighbour. The function slices,
// and with it everything only it can reach: the ARGB visual the X11 window is
// created with, the layered-window blit on Windows, the canvas background on
// wasm. The `transparent` flag does not slice, and this time it is gfx.clear
// that reads it -- clear is core, it is what decides whether the whole window
// goes see-through, and a program that never asks always finds a 0 there and
// writes the byte it always wrote. Every other reader of the flag (the resize
// fill, the X11 present, the Cocoa drawRect) is core for the same reason: what
// the fourth byte of a pixel *means* is not a feature that can be sliced out
// from under the code that writes it.
//
// The four input families -- keys, mouse, typed, wheel -- are the only groups
// with two sides to slice. A drawing call is a function the program calls and
// nothing else reaches; an input call reports something that happened *to* the
// program, so behind each reader sits a collection side: state the backends
// write as events arrive, the branches of the event pump that write it, and on
// X11 the events the window is subscribed to at all. Both sides hang off the
// one flag, so a program that never reads a family asks the window system
// nothing about it -- a window-only program subscribes to ExposureMask and
// StructureNotifyMask and no more.
//
// Two collection points are not input and must not slice with it. The
// fullscreen escape -- Escape leaves fullscreen, on Win32 through WM_KEYDOWN
// and on wasm through the keydown callback -- is part of gfx.fullscreen, which
// is core; it keeps its handler and its registration whatever `keys` says. And
// gfx.poll()'s window bookkeeping (close, destroy, resize) is core for the same
// reason it always was.
//
// A dropped file is a fifth input family and slices the same way, reader and
// collection side together: the WM_DROPFILES arm of the window procedure, the
// DragAcceptFiles that makes Windows send it, the Cocoa view's dragged-types
// registration and its two dragging methods, the browser's drop listeners and
// the poll that picks their result up, and the one `drop_path` they all write.
// gfx.open_dialog enables it too rather than standing alone: in the browser the
// picked file is delivered through gfx.drop(), so a program that opens a dialog
// reads the drop path whether or not it ever says gfx.drop.
//
// `keys` is the one family that splits in two, because its two readers ask
// different questions. gfx.key() is "is this key down right now", which every
// backend but the browser answers on the spot -- GetAsyncKeyState, XQueryKeymap,
// CGEventSourceKeyState -- and which needs no memory of the last frame.
// gfx.pressed()/gfx.released() are "did this key change since the last poll",
// and that needs the two snapshots, the table of every name that can be
// snapshotted, and the pass over it in gfx.poll(): 53 lines of the Windows
// slice that a gfx.key-only program has no reader for. `keyEdge` carries those,
// and implies `keys`, since a snapshot is taken by asking the live reader once
// per name.
// Defined at the end of the file: the gamepad reader, which this runtime emits
// in place and std/gfx3d reaches on its own.
inline std::string gfxPadStackCpp(bool rumble);

struct GfxNeed {
    bool alpha = false;          // gfx.alpha() -- the reader; the setter is core
    bool plot = false;           // gfx.plot
    bool get = false;            // gfx.get
    bool shapesFill = false;     // fill, rect, fill_circle/ellipse/tri/poly
    bool shapesOutline = false;  // circle, ellipse, tri, poly
    bool arc = false;            // gfx.arc
    bool pie = false;            // gfx.pie
    bool roundRect = false;      // gfx.round_rect
    bool fillRoundRect = false;  // gfx.fill_round_rect
    bool line = false;           // gfx.line, 7 arguments
    bool lineThick = false;      // gfx.line, 8 arguments
    bool smooth = false;         // gfx.smooth -- a line with its corners cut round
    bool text = false;           // text, text_size, text_width, text_height
    bool mouse = false;          // mouse, mouse_x, mouse_y
    bool keys = false;           // key, pressed, released -- the live "is it down" read
    bool keyEdge = false;        // pressed, released -- the two snapshots and their table
    bool typed = false;          // typed
    bool wheel = false;          // wheel, wheel_x
    bool pad = false;            // pads, pad, pad_pressed, pad_axis -- gamepads
    bool imageStore = false;     // the loaded-image table: image_w, image_h, blit
    bool imageLoad = false;      // image, decode -- the decoder and the file read
    bool upload = false;         // gfx.upload -- an image from the program's own pixels
    bool blit = false;           // blit
    bool blitRot = false;        // blit_rot
    bool icon = false;           // gfx.icon
    bool save = false;           // gfx.save
    bool openDialog = false;     // opendialog, openfile -- the native file picker
    bool drop = false;           // drop -- the dropped-file path, reader and collection
    bool audio = false;          // audio, sample, audio_queued, audio_flush
    bool sound = false;          // sound, play, loop, stop, volume -- the mixer
    bool cursor = false;         // gfx.cursor
    bool window = false;         // resize, width, height, scale, title
    bool borderless = false;     // gfx.borderless -- the decoration toggle
    bool ontop = false;          // gfx.ontop -- the stacking toggle
    bool transparent = false;    // gfx.transparent -- the see-through toggle
    bool ui = false;             // std/ui -- its two hooks, in gfx.poll() and gfx.present()
    // Set when the shared gamepad reader has already been emitted ahead of the
    // runtimes, which is what happens when std/gfx3d is the module asking for
    // it (see gfxPadStackCpp). gfx still wants its poll hook and its forward
    // declaration; what it must not do is write the reader out a second time.
    bool padShared = false;
    // gfx.rumble. Sliced apart from reading: a program that reads a pad and
    // never shakes one carries no XInputSetState and no lookup for it.
    bool padRumble = false;
};

// gfx.sound / play / loop / stop / volume: a WAV loader and a polyphonic
// mixer, sitting entirely on top of the platform audio block above
// (__nexa_gfx_audio, __nexa_gfx_sample, __nexa_gfx_audio_queued). Nothing in
// here is per-platform, which is why the whole thing is one string rather than
// a third copy inside the #ifdef ladder: wherever the stream opens, sound
// plays, and where it does not the mixer finds a rate of 0 and does nothing.
inline std::string soundRuntimeCpp() {
    return R"NEXA_GFX(
#include <utility>

#define NEXA_VOICES 16

// A loaded sound is mono signed-16 at whatever rate the file was, kept as it
// came off disk rather than resampled on load: the stream rate is not
// necessarily known yet when gfx.sound runs, and a voice resamples as it mixes
// anyway.
struct __nexa_Snd {
    std::vector<short> pcm;
    int rate;
};

// Slot 0 is the reserved "no sound" entry, so handles start at 1 and 0 is
// never valid -- the same shape as the image table.
static std::vector<__nexa_Snd> __nexa_snds;
static std::vector<std::string> __nexa_snd_paths;

// pos and step are 16.16 fixed point in source samples: step is how far a
// voice walks through its sound per output sample, which is what turns any
// file rate into the stream rate. id is 0 when the slot is free, and otherwise
// the voice id handed back by gfx.play -- monotonic, so the smallest live id
// is also the oldest voice, which is the one gfx.play steals when all sixteen
// are busy.
struct __nexa_Voice {
    int id;
    int snd;
    int vol;
    int loop;
    long long pos;
    long long step;
};

static __nexa_Voice __nexa_voices[NEXA_VOICES];
static int __nexa_voice_next = 0;
static int __nexa_master_vol = 255;

static unsigned int __nexa_wav_u16(const unsigned char* p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int __nexa_wav_u32(const unsigned char* p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int __nexa_wav_s16(const unsigned char* p) {
    int v = (int)__nexa_wav_u16(p);
    return v >= 32768 ? v - 65536 : v;
}

// RIFF: a twelve byte header and then a flat list of chunks, each an id, a
// little-endian length and a body padded to an even length. Only fmt and data
// mean anything here; LIST, fact, cue and whatever else a tool wrote are
// walked over. Anything that is not 8- or 16-bit mono/stereo PCM is refused
// rather than guessed at.
static int __nexa_gfx_wav_decode(const std::string& bytes, __nexa_Snd* out) {
    const unsigned char* p = (const unsigned char*)bytes.data();
    size_t n = bytes.size();
    if (n < 12) return 0;
    if (std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) return 0;
    int chans = 0, rate = 0, bits = 0, pcm = 0;
    const unsigned char* data = NULL;
    size_t dlen = 0;
    size_t off = 12;
    while (off + 8 <= n) {
        const unsigned char* id = p + off;
        size_t len = (size_t)__nexa_wav_u32(p + off + 4);
        off += 8;
        if (len > n - off) len = n - off;   // truncated file: take what is there
        if (std::memcmp(id, "fmt ", 4) == 0 && len >= 16) {
            unsigned int tag = __nexa_wav_u16(p + off);
            chans = (int)__nexa_wav_u16(p + off + 2);
            rate = (int)__nexa_wav_u32(p + off + 4);
            bits = (int)__nexa_wav_u16(p + off + 14);
            // WAVE_FORMAT_EXTENSIBLE keeps the real tag in the first two bytes
            // of its subformat GUID; plenty of tools write plain PCM that way.
            if (tag == 0xFFFE && len >= 40) tag = __nexa_wav_u16(p + off + 24);
            pcm = (tag == 1) ? 1 : 0;
        } else if (std::memcmp(id, "data", 4) == 0) {
            data = p + off;
            dlen = len;
        }
        off += len + (len & 1);
    }
    if (!pcm || !data) return 0;
    if (rate < 1 || rate > 4000000) return 0;
    if (chans != 1 && chans != 2) return 0;
    if (bits != 8 && bits != 16) return 0;
    size_t frame = (size_t)chans * (size_t)(bits / 8);
    size_t frames = dlen / frame;
    if (frames < 1) return 0;
    out->rate = rate;
    out->pcm.resize(frames);
    for (size_t i = 0; i < frames; i++) {
        const unsigned char* f = data + i * frame;
        int l, r;
        if (bits == 8) {
            // 8-bit WAV is unsigned with 128 as silence.
            l = ((int)f[0] - 128) * 256;
            r = (chans == 2) ? ((int)f[1] - 128) * 256 : l;
        } else {
            l = __nexa_wav_s16(f);
            r = (chans == 2) ? __nexa_wav_s16(f + 2) : l;
        }
        // The stream is mono, so stereo folds down rather than picking a side.
        out->pcm[i] = (short)((chans == 2) ? (l + r) / 2 : l);
    }
    return 1;
}

static int __nexa_gfx_sound(const std::string& path) {
    if (path.empty()) return 0;
    if (__nexa_snds.empty()) {
        __nexa_Snd z;
        z.rate = 0;
        __nexa_snds.push_back(z);
        __nexa_snd_paths.push_back("");
    }
    for (size_t i = 1; i < __nexa_snd_paths.size(); i++) {
        if (__nexa_snd_paths[i] == path) return (int)i;
    }
    std::string bytes = __nexa_gfx_read_file(path);
    if (bytes.empty()) return 0;
    __nexa_Snd s;
    s.rate = 0;
    if (!__nexa_gfx_wav_decode(bytes, &s)) return 0;
    __nexa_snds.push_back(std::move(s));
    __nexa_snd_paths.push_back(path);
    // The stream opens here, at load, rather than at the first play: opening
    // the device takes 70 to 160 ms on Windows, and a game that loads its
    // sounds at startup would otherwise hitch the first time one plays. A
    // program that picks its own rate with gfx.audio afterwards still gets
    // it -- that call reopens at the new rate. Not in the browser, where an
    // audio context opened outside a click starts suspended; there the first
    // play, usually after one, still opens it. A device that will not open
    // is left for gfx.play to try again, as before.
#if !defined(__EMSCRIPTEN__)
    if (__nexa_audio_rate < 1) __nexa_gfx_audio(44100);
#endif
    return (int)__nexa_snds.size() - 1;
}

// gfx.play and gfx.loop are the same act with one bit different.
static int __nexa_gfx_voice_start(int snd, int vol, int loop) {
    if (snd < 1 || snd >= (int)__nexa_snds.size()) return 0;
    // Playing a sound is enough to want a stream: open one at the usual rate
    // if the program never did. A stream already open at another rate is left
    // alone -- the voice resamples to whatever it finds.
    if (__nexa_audio_rate < 1 && !__nexa_gfx_audio(44100)) return 0;
    if (__nexa_audio_rate < 1) return 0;
    if (vol < 0) vol = 0;
    if (vol > 255) vol = 255;
    int slot = -1;
    for (int i = 0; i < NEXA_VOICES; i++) {
        if (__nexa_voices[i].id == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < NEXA_VOICES; i++) {
            if (__nexa_voices[i].id < __nexa_voices[slot].id) slot = i;
        }
    }
    __nexa_voice_next++;
    if (__nexa_voice_next < 1) __nexa_voice_next = 1;
    __nexa_Voice& v = __nexa_voices[slot];
    v.id = __nexa_voice_next;
    v.snd = snd;
    v.vol = vol;
    v.loop = loop;
    v.pos = 0;
    v.step = ((long long)__nexa_snds[(size_t)snd].rate << 16) / (long long)__nexa_audio_rate;
    if (v.step < 1) v.step = 1;
    return v.id;
}

// gfx.stop() passes 0, which means every voice.
static int __nexa_gfx_stop(int voice) {
    int hit = 0;
    for (int i = 0; i < NEXA_VOICES; i++) {
        if (__nexa_voices[i].id == 0) continue;
        if (voice != 0 && __nexa_voices[i].id != voice) continue;
        __nexa_voices[i].id = 0;
        hit = 1;
    }
    return hit;
}

// gfx.close() closes the stream, so the voices that were feeding it go too.
static void __nexa_gfx_sound_reset() {
    for (int i = 0; i < NEXA_VOICES; i++) __nexa_voices[i].id = 0;
}

static int __nexa_gfx_volume_get() {
    return __nexa_master_vol;
}

static int __nexa_gfx_volume_set(int v) {
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    __nexa_master_vol = v;
    return v;
}

// Called from gfx.poll() and gfx.audio_flush(): keeps the stream about a tenth
// of a second ahead of the speaker, so a normal poll/present loop plays sound
// without the program ever calling gfx.sample.
//
// It returns at once when no voice is live, which is what lets it share the
// stream with a program that synthesises its own samples: silence is never
// pumped, so gfx.sample keeps writing into an otherwise untouched queue.
static void __nexa_gfx_mix_pump() {
    if (__nexa_audio_rate < 1) return;
    int live = 0;
    for (int i = 0; i < NEXA_VOICES; i++) {
        if (__nexa_voices[i].id != 0) live = 1;
    }
    if (!live) return;
    int ahead = __nexa_audio_rate / 10;
    int want = ahead - __nexa_gfx_audio_queued();
    if (want < 1) return;
    if (want > ahead) want = ahead;
    for (int k = 0; k < want; k++) {
        int acc = 0;
        for (int i = 0; i < NEXA_VOICES; i++) {
            __nexa_Voice& v = __nexa_voices[i];
            if (v.id == 0) continue;
            const __nexa_Snd& s = __nexa_snds[(size_t)v.snd];
            long long len = (long long)s.pcm.size();
            if ((v.pos >> 16) >= len) {
                if (!v.loop) {
                    v.id = 0;
                    continue;
                }
                v.pos %= (len << 16);
            }
            // Two 0..255 gains rather than one 0..65025 multiply, so the
            // product stays comfortably inside an int on every voice.
            int g = v.vol * __nexa_master_vol / 255;
            acc += (int)s.pcm[(size_t)(v.pos >> 16)] * g / 255;
            v.pos += v.step;
        }
        if (acc > 32767) acc = 32767;
        if (acc < -32768) acc = -32768;
        if (!__nexa_gfx_sample(acc)) break;
    }
}
)NEXA_GFX";
}

// The std headers a runtime block earned, chosen by reading back what the
// slicing left rather than from a table of which group needs which. A table
// would be a third place to keep in step with the first two -- the group flags
// and the code they gate -- and the one that rots quietest, because a header
// nothing needs breaks nothing and so is never noticed. What the emitted text
// actually names cannot drift from what the emitted text actually needs.
//
// <string> is unconditional: every caller has one. Everything else is earned.
// A miss here is a build break rather than a silent wrong answer, and
// Tests/gfx_emit_cases.sh compiles a program per gfx builtin, so a symbol
// added later without its trigger is caught by the suite rather than by a user.
//
// What is read back is all four backends, because which one survives is
// decided later, in the transpiler, and this is written once for every target.
// So a header one backend needs is written for all of them: <vector> rides
// along on every slice because the Cocoa drawRect premultiplies through one.
// That is a line, and knowing the target here would cost threading it through
// every runtime block to save it.
inline std::string gfxStdHeadersFor(const std::string& text) {
    // NexaC's own X11 client is read past: it includes what it uses itself,
    // and the program's own headers are the runtime's business.
    std::string body = text;
    const size_t wire = body.find("#if defined(NEXA_X11_WIRE)\n");
    if (wire != std::string::npos) {
        const size_t xlib = body.find("#else\n#include <X11/Xlib.h>", wire);
        if (xlib != std::string::npos) body.erase(wire, xlib - wire);
    }
    struct StdHeader {
        const char* header;
        const char* symbols[8];
    };
    static const StdHeader kStdHeaders[] = {
        {"vector",    {"std::vector", nullptr}},
        {"algorithm", {"std::min", "std::max", "std::sort", "std::swap", nullptr}},
        {"cmath",     {"std::sin", "std::cos", "std::sqrt", "std::fabs", "std::floor",
                       "std::ceil", "std::atan2", nullptr}},
        {"cstdint",   {"int8_t", "int16_t", "int32_t", "int64_t", nullptr}},
        {"cstring",   {"std::memset", "std::memcpy", "std::memmove", "std::strlen", nullptr}},
        {"cstdlib",   {"std::malloc", "std::free", "std::abs", "std::strtol", nullptr}},
        {"cstdio",    {"std::fopen", "std::fread", "std::fwrite", "std::fclose",
                       "std::snprintf", nullptr}},
    };
    std::string head = "\n#include <string>\n";
    for (const StdHeader& h : kStdHeaders) {
        for (const char* const* sym = h.symbols; *sym; sym++) {
            if (body.find(*sym) != std::string::npos) {
                head += "#include <";
                head += h.header;
                head += ">\n";
                break;
            }
        }
    }
    return head;
}

// The three hooks a window runtime reaches the sound stack through, for a
// program that has no sound stack.
//
// gfx.close() and gfx.poll() -- and gfx3d's -- are core: they shut the audio
// device down and top the mixer up whatever else the program does, so they name
// these three unconditionally and something has to answer. When the stack is
// emitted it answers them itself, and it is emitted ahead of every runtime so
// its definitions already precede every caller. When it is not, these empty
// bodies stand in and the calls cost nothing.
//
// Written once for the program rather than once per module, which is the whole
// point: gfx and gfx3d both want them, and a second copy of a `static` body is
// a redefinition. It is also why the flags passed in are the program's combined
// ones -- a gfx window in a program whose only sounds are gfx3d's must not get
// a stub for a mixer that exists.
inline std::string soundHooksCpp(bool haveAudio, bool haveSound) {
    std::string out;
    if (!haveAudio) out += "\nstatic void __nexa_gfx_audio_close() {}\n";
    if (!haveSound) out += "\nstatic void __nexa_gfx_mix_pump() {}\n"
                           "static void __nexa_gfx_sound_reset() {}\n";
    return out;
}

// The file slurp and the image decoder behind gfx.image, as chunks of their own
// because gfx3d.texture decodes with the same code. Each is guarded, so a
// program that uses both modules carries one copy. The decoder names nothing a
// platform header does not already give it: on Windows <objbase.h> and
// <wincodec.h>, on macOS ImageIO, which the including runtime brings in.
inline std::string gfxReadFileCpp() {
    return R"NEXA_GFX(
#ifndef NEXA_GFX_READ_FILE
#define NEXA_GFX_READ_FILE
static std::string __nexa_gfx_read_file(const std::string& path) {
    if (path.empty()) return std::string();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        if (out.size() + n > (size_t)80 * 1024 * 1024) {
            std::fclose(f);
            return std::string();
        }
        out.append(buf, n);
    }
    std::fclose(f);
    return out;
}
#endif
)NEXA_GFX";
}

inline std::string gfxImageDecoderCpp() {
    return R"NEXA_GFX(
#ifndef NEXA_GFX_IMAGE_DECODER
#define NEXA_GFX_IMAGE_DECODER
static int __nexa_gfx_pixels_ok(int w, int h) {
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return 0;
    return 1;
}

#if defined(__linux__) || defined(__EMSCRIPTEN__)
unsigned char* __nexa_gfx_stbi_load_rgba(const unsigned char* p, int n, int* w, int* h);
void __nexa_gfx_stbi_free(void* p);
#endif

#ifdef _WIN32
static void __nexa_gfx_com_once() {
    static int once = 0;
    if (once) return;
    once = 1;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
}

static int __nexa_gfx_wic_decode(const unsigned char* data, int n, int* ow, int* oh, unsigned char** out) {
    if (!data || n < 8 || !ow || !oh || !out) return 0;
    __nexa_gfx_com_once();
    IWICImagingFactory* fac = NULL;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac))) || !fac) {
        return 0;
    }
    IWICStream* stream = NULL;
    if (FAILED(fac->CreateStream(&stream)) || !stream) {
        fac->Release();
        return 0;
    }
    if (FAILED(stream->InitializeFromMemory((BYTE*)data, (DWORD)n))) {
        stream->Release();
        fac->Release();
        return 0;
    }
    IWICBitmapDecoder* dec = NULL;
    HRESULT hr = fac->CreateDecoderFromStream(stream, NULL, WICDecodeMetadataCacheOnLoad, &dec);
    stream->Release();
    if (FAILED(hr) || !dec) {
        fac->Release();
        return 0;
    }
    IWICBitmapFrameDecode* frame = NULL;
    if (FAILED(dec->GetFrame(0, &frame)) || !frame) {
        dec->Release();
        fac->Release();
        return 0;
    }
    IWICFormatConverter* conv = NULL;
    if (FAILED(fac->CreateFormatConverter(&conv)) || !conv) {
        frame->Release();
        dec->Release();
        fac->Release();
        return 0;
    }
    hr = conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    UINT w = 0, h = 0;
    if (FAILED(hr) || FAILED(conv->GetSize(&w, &h)) || !__nexa_gfx_pixels_ok((int)w, (int)h)) {
        conv->Release();
        frame->Release();
        dec->Release();
        fac->Release();
        return 0;
    }
    unsigned char* px = new unsigned char[(size_t)w * (size_t)h * 4];
    hr = conv->CopyPixels(NULL, w * 4, w * h * 4, px);
    conv->Release();
    frame->Release();
    dec->Release();
    fac->Release();
    if (FAILED(hr)) {
        delete[] px;
        return 0;
    }
    *ow = (int)w;
    *oh = (int)h;
    *out = px;
    return 1;
}
#endif

#ifdef __APPLE__
static int __nexa_gfx_cg_decode(const unsigned char* data, int n, int* ow, int* oh, unsigned char** out) {
    if (!data || n < 8 || !ow || !oh || !out) return 0;
    CFDataRef cf = CFDataCreate(kCFAllocatorDefault, data, (CFIndex)n);
    if (!cf) return 0;
    CGImageSourceRef src = CGImageSourceCreateWithData(cf, NULL);
    CFRelease(cf);
    if (!src) return 0;
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    CFRelease(src);
    if (!img) return 0;
    size_t w = CGImageGetWidth(img);
    size_t h = CGImageGetHeight(img);
    if (!__nexa_gfx_pixels_ok((int)w, (int)h)) {
        CGImageRelease(img);
        return 0;
    }
    unsigned char* px = new unsigned char[w * h * 4];
    std::memset(px, 0, w * h * 4);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    if (!cs) {
        delete[] px;
        CGImageRelease(img);
        return 0;
    }
    CGContextRef ctx = CGBitmapContextCreate(
        px, w, h, 8, w * 4, cs,
        (CGBitmapInfo)kCGImageAlphaPremultipliedLast | (CGBitmapInfo)kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) {
        delete[] px;
        CGImageRelease(img);
        return 0;
    }
    CGContextTranslateCTM(ctx, 0, (CGFloat)h);
    CGContextScaleCTM(ctx, 1.0, -1.0);
    CGContextSetBlendMode(ctx, kCGBlendModeCopy);
    CGContextDrawImage(ctx, CGRectMake(0, 0, (CGFloat)w, (CGFloat)h), img);
    CGContextRelease(ctx);
    CGImageRelease(img);
    for (size_t i = 0; i < w * h; i++) {
        unsigned char a = px[i * 4 + 3];
        if (a == 0 || a == 255) continue;
        px[i * 4 + 0] = (unsigned char)((px[i * 4 + 0] * 255 + a / 2) / a);
        px[i * 4 + 1] = (unsigned char)((px[i * 4 + 1] * 255 + a / 2) / a);
        px[i * 4 + 2] = (unsigned char)((px[i * 4 + 2] * 255 + a / 2) / a);
    }
    *ow = (int)w;
    *oh = (int)h;
    *out = px;
    return 1;
}
#endif

static int __nexa_gfx_decode_rgba(const unsigned char* data, int n, int* ow, int* oh, unsigned char** out) {
#ifdef _WIN32
    return __nexa_gfx_wic_decode(data, n, ow, oh, out);
#elif defined(__APPLE__)
    return __nexa_gfx_cg_decode(data, n, ow, oh, out);
#else
    if (!data || n < 8 || !ow || !oh || !out) return 0;
    int w = 0, h = 0;
    unsigned char* px = __nexa_gfx_stbi_load_rgba(data, n, &w, &h);
    if (!px) return 0;
    if (!__nexa_gfx_pixels_ok(w, h)) {
        __nexa_gfx_stbi_free(px);
        return 0;
    }
    unsigned char* copy = new unsigned char[(size_t)w * (size_t)h * 4];
    std::memcpy(copy, px, (size_t)w * (size_t)h * 4);
    __nexa_gfx_stbi_free(px);
    *ow = w;
    *oh = h;
    *out = copy;
    return 1;
#endif
}

#endif
)NEXA_GFX";
}

inline std::string gfxRuntimeCpp(const GfxNeed& need) {
    // Internal dependency closure: each of these is "some helper we are about
    // to emit calls it", worked out once here instead of at every use.
    const bool wantLine = need.line || need.lineThick || need.shapesOutline || need.smooth;
    // Rounded rectangles are stacks of spans like every other filled shape;
    // arcs and pies go through the span writer that filters by angle, but they
    // still need the row range it is paired with.
    const bool wantRound = need.roundRect || need.fillRoundRect;
    const bool wantSector = need.arc || need.pie;
    // Turning an angle in degrees into a direction: a sweep needs it for its
    // two rays, a rotated blit for the turn itself.
    const bool wantCosSin = wantSector || need.blitRot;
    const bool wantSpan = need.shapesFill || need.shapesOutline || need.lineThick ||
                          wantRound || wantSector;
    const bool wantEllipse = need.shapesFill || need.shapesOutline || wantRound || wantSector;
    // The per-row runs of an ellipse outline: gfx.circle/gfx.ellipse draw all
    // of them, gfx.arc the ones the sweep keeps.
    const bool wantEllipseRuns = need.shapesOutline || need.arc;
    const bool wantPolyTake = need.shapesFill || need.shapesOutline;
    const bool wantU8 = need.shapesFill || need.shapesOutline || need.line ||
                        need.lineThick || need.smooth || need.text || wantRound || wantSector;
    const bool wantGet = need.get || need.save;
    // Both the image decoder and the WAV loader start by slurping a file.
    const bool wantReadFile = need.imageLoad;
    const bool wantDraw = need.plot || need.shapesFill || need.shapesOutline ||
                          need.line || need.lineThick || need.smooth || need.text ||
                          wantRound || wantSector;
    // std/ui blends every pixel it draws, anti-aliased, through this.
    const bool wantPutA = wantDraw || need.blit || need.blitRot || need.ui;
    // "Something reads input at all", which is what __nexa_gfx_has_focus hangs
    // off: every family drops whatever arrived while the window was not the
    // one the user was typing at, and nothing else asks the question.
    const bool wantInput = need.keys || need.mouse || need.typed || need.wheel;
    // The per-frame latch in gfx.poll(). Wheel notches and typed text are edge
    // events -- they are accumulated as they arrive and handed over whole once
    // a frame -- and they are the only two that need anything of poll beyond
    // draining the event queue.
    const bool wantPublish = need.wheel || need.typed;

    std::string out;
    // Every header below is earned by a symbol that survives the slicing. A
    // header is cheap to write and not cheap to compile -- <wincodec.h> alone
    // is thousands of lines of COM interface -- and one left behind after the
    // code that used it was sliced away is exactly the dead weight the rest of
    // this function exists to remove. So each platform header sits with the
    // flag that keeps its callers: nothing names a WIC interface unless
    // gfx.image can decode one, and a program that carries no such call carries
    // no such header. The audio headers used to be in this list and are not any
    // more -- they went with the sound stack, which is emitted separately and
    // names its own, because it is emitted for programs this function is not.
    //
    // <windows.h>, <Cocoa/Cocoa.h>, <CoreGraphics/CoreGraphics.h> and the three
    // X11 headers are the exception, and are unconditional because core is
    // written against them: opening a window, presenting a frame and closing
    // down again all go through them whatever else is sliced.
    out += R"NEXA_GFX(#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
)NEXA_GFX";
    // DragAcceptFiles, DragQueryFileA and DragFinish, and nothing else in the
    // runtime reaches into the shell.
    if (need.drop) out += "#include <shellapi.h>\n";
    // OPENFILENAMEA and GetOpenFileNameA: the common file dialog, and only
    // gfx.open_dialog opens one.
    if (need.openDialog) out += "#include <commdlg.h>\n";
    // The WIC decoder behind gfx.image on Windows: <objbase.h> for
    // CoInitializeEx/CoCreateInstance, <wincodec.h> for the interfaces they
    // hand back. There is no other COM in the runtime.
    if (need.imageLoad) out += "#include <objbase.h>\n#include <wincodec.h>\n";
    out += R"NEXA_GFX(#elif defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#include <CoreGraphics/CoreGraphics.h>
)NEXA_GFX";
    // CGImageSource, which is how gfx.image decodes on macOS. Cocoa does not
    // bring ImageIO in, so a program that decodes needs it named.
    if (need.imageLoad) out += "#include <ImageIO/ImageIO.h>\n";
    // NexaC's own X11 client (X11WireRuntime.hpp) when NexaC builds the
    // executable itself and the project has not asked for the system's libX11;
    // Xlib's headers otherwise -- "x11": "system", a shared library, and a
    // program compiled from --source, as the test suites compile it.
    out += "#elif defined(__linux__)\n#if defined(NEXA_X11_WIRE)\n";
    out += x11WireRuntimeCpp();
    out += R"NEXA_GFX(#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
)NEXA_GFX";
    // The XK_* names, and only gfx.key/gfx.pressed/gfx.released spell keys
    // with them. gfx.typed() asks XLookupString for characters and never names
    // a key, so it does not bring this in.
    if (need.keys || need.ui) out += "#include <X11/keysym.h>\n";
    out += R"NEXA_GFX(#endif
#endif
)NEXA_GFX";
    // The frame limiter reads a monotonic clock and waits on it. Windows has
    // both in windows.h and Emscripten has both in emscripten.h, already
    // included above; everywhere else it is POSIX, and clock_gettime and
    // nanosleep live in the same header.
    out += R"NEXA_GFX(
#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <cerrno>
#include <time.h>
#endif
)NEXA_GFX";
    out += R"NEXA_GFX(
struct __nexa_Gfx {
    int w;
    int h;
    int scale;
    int closed;
    int ready;
)NEXA_GFX";
    // Where the pointer was and which buttons were down the last time anything
    // asked. Nothing core reads these -- unlike `borderless` and `ontop` below,
    // which gfx.fullscreen reads -- so they go when gfx.mouse* does.
    if (need.mouse) out += R"NEXA_GFX(    int mx;
    int my;
    int min;
    int mlb;
    int mmb;
    int mrb;
)NEXA_GFX";
    out += R"NEXA_GFX(    int text_scale;
    int fullscreen;
    // 1 while the program has asked for the window frame to be off. Always
    // here, even when gfx.borderless itself is sliced away, because the
    // Win32 fullscreen path reads it: fullscreen and borderless are the same
    // WS_POPUP style, so this is the only thing that says which of the two a
    // popup window is, and therefore what leaving fullscreen goes back to.
    int borderless;
    // 1 while the program has asked to stay above other programs' windows.
    // Always here for the same reason as `borderless`, and read by the same
    // neighbour: the Win32 fullscreen path names the window it inserts itself
    // after, and HWND_TOPMOST or HWND_NOTOPMOST is a question only this can
    // answer. There is no "am I topmost" to ask X11 or AppKit either -- a
    // window manager may refuse the request and never say so -- so what is
    // reported is what the program asked for.
    int ontop;
    // 1 while the window itself is see-through and only what the program drew
    // is visible. Always here, for a plainer reason than the two above: this
    // is what the fourth byte of every framebuffer pixel means. gfx.clear
    // reads it to decide whether to write 0 or 255 there, the resize fill
    // reads it for the strip it exposes, and the present paths read that byte
    // -- and all of those are core. A program that never asks finds a 0 here
    // and writes the 255 it has always written.
    int transparent;
    // 1 while this framebuffer belongs to a std/gfx3d window rather than to a
    // window of gfx's own: gfx has no window, and what it draws is laid over
    // the 3D scene at each gfx3d.present. Set and cleared by the bridge in
    // Gfx3dRuntime.hpp (gfx3dOverlayCpp), which is only emitted for a program
    // that uses both modules. Core because the calls that ask "is there
    // somewhere to draw" -- width, height, blit, get, save -- read it, and a
    // program without gfx3d finds a 0 here and behaves exactly as it did.
    int overlay;
    // 1 while the OS cursor is visible over the window, which is how a window
    // starts. Kept here rather than asked of the OS: X11 has no "is my cursor
    // hidden" query, and NSCursor's hide/unhide is a counter that only stays
    // balanced if the program remembers what it last asked for.
    int cursor;
    unsigned char* fb;
    std::string title;
)NEXA_GFX";
    // Where a dropped file's path waits for gfx.drop() to take it. Written by
    // whichever backend the window system tells, read once and cleared, and
    // nothing core touches it -- so it goes when the reader does.
    if (need.drop) out += "    std::string drop_path;\n";
    // The two snapshots gfx.pressed/gfx.released tell an edge from a hold
    // with. gfx.poll() takes them, and only when something reads them.
    if (need.keyEdge) out += R"NEXA_GFX(    int k_now[64];
    int k_prev[64];
)NEXA_GFX";
    // Wheel and typed text are edge events, so they are collected as they
    // arrive and published as a whole-frame value by gfx.poll(). The *_acc
    // fields are what the backend event handlers write to; the published
    // fields are what gfx.wheel()/gfx.wheel_x()/gfx.typed() read.
    if (need.wheel) out += R"NEXA_GFX(    double wheel_acc_y;
    double wheel_acc_x;
    int wheel_y;
    int wheel_x;
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(    std::string type_acc;
    std::string type_buf;
    // A DBCS lead byte held over from one WM_CHAR to the next (Win32 only).
    int type_lead;
)NEXA_GFX";
    out += R"NEXA_GFX(
    // gfx.maxfps: the frame period in nanoseconds -- 0 until a program sets
    // one, which means the default 60, and -1 once gfx.maxfps(0) uncaps it --
    // and the monotonic timestamp the next frame is due at. A deadline rather than a
    // duration, because a frame that took 3 ms of a 20 ms budget has to be
    // followed by a 17 ms wait, not another 20 -- sleeping a fixed amount every
    // frame drifts by however long the drawing took.
    long long fps_period;
    long long fps_due;
)NEXA_GFX";
    out += R"NEXA_GFX(
#ifdef _WIN32
    HWND hwnd;
    BITMAPINFO bmi;
    WINDOWPLACEMENT wnd_place;
    LONG wnd_style;
    // Icons are owned by whoever created them: WM_SETICON does not take them
    // over, so the two we made are ours to destroy when they are replaced.
    HICON icon_big;
    HICON icon_small;
#endif
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    Display* dpy;
    Window win;
    GC gc;
    XImage* img;
    Visual* vis;
    // The depth the window was created at, and the colormap that came with it
    // when that depth is not the screen's. 24 is the ordinary case and leaves
    // cmap 0; gfx.transparent asks for a 32-bit ARGB visual instead, and a
    // window on a non-default visual needs a colormap of its own. The present
    // path reads the depth, because an XImage has to agree with its window.
    int xdepth;
    Colormap cmap;
    // 1 when `gc` was made for this window rather than borrowed from the
    // screen. A GC has to share its drawable's depth, so a window on the ARGB
    // visual cannot use the root's -- and only the one we made is ours to free.
    int gc_own;
    unsigned char* xbuf;
    int xbw;
    int xbh;
    int wm_delete;
    // The 1x1 fully-transparent cursor gfx.cursor(0) points the window at, and
    // the pixmap it is cut from. Made once, on the first hide.
    Cursor blank_cursor;
    Pixmap blank_pixmap;
#endif
)NEXA_GFX";
    // The browser is the one backend with no "is this key down" to ask, so the
    // key state is kept here, one slot per DOM keyCode, written by the keydown
    // and keyup callbacks. Nothing else reads it.
    if (need.keys) out += R"NEXA_GFX(#ifdef __EMSCRIPTEN__
    int keys[512];
#endif
)NEXA_GFX";
    out += R"NEXA_GFX(};

static __nexa_Gfx __nexa_g = {};
)NEXA_GFX";
    // std/ui reads a click as the button going down and coming up. Sampling
    // the button once a poll misses a click that starts and ends between two
    // -- a touchpad tap, a synthetic one -- so the event loops count the left
    // button's presses and releases as well, for std/ui to take each poll.
    // What a text box edits with goes into one queue, in the order the system
    // sent it: a typed character as its code point, and an editing key -- one
    // per key-down, auto-repeat included, so holding Backspace repeats at the
    // rate the user set -- as -1 - k for backspace, delete, left, right, enter,
    // escape, tab, home, end, up, down. One queue, because "ab", Backspace, "c" typed
    // inside a frame has to come out "ac".
    if (need.ui) out += "static int __nexa_ui_ev_down = 0;\nstatic int __nexa_ui_ev_up = 0;\n"
                        "static std::vector<int> __nexa_ui_evq;\n"
                        "static void __nexa_ui_key_ev(int k) {\n"
                        "    if (__nexa_ui_evq.size() < 4096) __nexa_ui_evq.push_back(-1 - k);\n"
                        "}\n";
    out += R"NEXA_GFX(

static void __nexa_gfx_clear(int r, int g, int b);
static void __nexa_gfx_present();
static int __nexa_gfx_alpha_set(int a);
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(
// --- typed-text queue -------------------------------------------------------
// gfx.typed() reports characters, not keys, so every backend hands its own
// notion of "the user typed something" to these two helpers and they do the
// filtering in one place. A frame's text is capped so that a program which
// stops calling gfx.poll() cannot grow the queue without bound.
static const size_t __nexa_gfx_type_cap = 1024;

// Appends one code point as UTF-8, dropping anything that is not printable
// text: C0 controls, DEL, the C1 range (which is what a Latin-1 control byte
// decodes to), surrogates, and out-of-range values.
static void __nexa_gfx_type_push_cp(unsigned cp) {
    if (cp < 0x20u || cp == 0x7Fu) return;
    if (cp >= 0x80u && cp <= 0x9Fu) return;
    if (cp >= 0xD800u && cp <= 0xDFFFu) return;
    if (cp > 0x10FFFFu) return;
    char out[4];
    int n = 0;
    if (cp < 0x80u) {
        out[n++] = (char)cp;
    } else if (cp < 0x800u) {
        out[n++] = (char)(0xC0u | (cp >> 6));
        out[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp < 0x10000u) {
        out[n++] = (char)(0xE0u | (cp >> 12));
        out[n++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else {
        out[n++] = (char)(0xF0u | (cp >> 18));
        out[n++] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[n++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[n++] = (char)(0x80u | (cp & 0x3Fu));
    }
)NEXA_GFX";
    // The rest of the typed-text helpers, under the same flag as their start.
    if (need.typed && need.ui) out += "    if (__nexa_ui_evq.size() < 4096) __nexa_ui_evq.push_back((int)cp);\n";
    if (need.typed) out += R"NEXA_GFX(    if (__nexa_g.type_acc.size() + (size_t)n > __nexa_gfx_type_cap) return;
    __nexa_g.type_acc.append(out, (size_t)n);
}

#if defined(_WIN32) || defined(__APPLE__) || defined(__EMSCRIPTEN__)
// Appends UTF-8 bytes, decoding as it goes so that a malformed sequence from a
// backend is dropped rather than corrupting the queue. n < 0 means NUL-terminated.
static void __nexa_gfx_type_push_utf8(const char* s, int n) {
    if (!s) return;
    size_t len = (n < 0) ? std::strlen(s) : (size_t)n;
    size_t i = 0;
    while (i < len) {
        unsigned char b = (unsigned char)s[i];
        unsigned cp = 0;
        size_t extra = 0;
        if (b < 0x80u) { cp = b; extra = 0; }
        else if ((b & 0xE0u) == 0xC0u) { cp = b & 0x1Fu; extra = 1; }
        else if ((b & 0xF0u) == 0xE0u) { cp = b & 0x0Fu; extra = 2; }
        else if ((b & 0xF8u) == 0xF0u) { cp = b & 0x07u; extra = 3; }
        else { i++; continue; }              // stray continuation or invalid lead
        if (i + extra >= len) break;         // sequence runs past the end
        size_t j = 1;
        for (; j <= extra; j++) {
            unsigned char c = (unsigned char)s[i + j];
            if ((c & 0xC0u) != 0x80u) break;
            cp = (cp << 6) | (unsigned)(c & 0x3Fu);
        }
        if (j <= extra) { i++; continue; }   // bad continuation; resync one byte on
        __nexa_gfx_type_push_cp(cp);
        i += extra + 1;
    }
}
#endif

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
// Latin-1 bytes, as XLookupString hands them back.
static void __nexa_gfx_type_push_latin1(const char* s, int n) {
    for (int i = 0; i < n; i++) __nexa_gfx_type_push_cp((unsigned char)s[i]);
}
#endif
)NEXA_GFX";
    // No `else` here, and none needed: the backend code that says "the user
    // typed something" -- WM_CHAR, the X11 KeyPress branch, the Cocoa key-down
    // branch, the browser keydown callback -- is sliced by the same flag, so
    // when gfx.typed() goes there is nothing left to hand text to.
    if (need.wheel) out += R"NEXA_GFX(
// --- wheel accumulator ------------------------------------------------------
// Backends report scrolling in wildly different units (whole notches on X11,
// 1/120ths on Win32, pixels from a trackpad). Each converts to fractional
// notches and adds them here; gfx.poll() publishes the whole part and keeps the
// remainder, so a slow trackpad scroll still eventually reports a notch instead
// of rounding to nothing every frame.
//
// Sign, on every backend: +y is up / away from the user, +x is to the right.
static void __nexa_gfx_wheel_add(double dx, double dy) {
    double ax = __nexa_g.wheel_acc_x + dx;
    double ay = __nexa_g.wheel_acc_y + dy;
    // Keep a runaway, absurd or non-finite delta away from the int conversion
    // in __nexa_gfx_input_publish, where it would be undefined behaviour.
    // x != x is true only for NaN, and needs no <cmath>.
    if (ax != ax) ax = 0.0;
    if (ay != ay) ay = 0.0;
    if (ax > 1e6) ax = 1e6;
    if (ax < -1e6) ax = -1e6;
    if (ay > 1e6) ay = 1e6;
    if (ay < -1e6) ay = -1e6;
    __nexa_g.wheel_acc_x = ax;
    __nexa_g.wheel_acc_y = ay;
}
)NEXA_GFX";
    // Where in the program's own pixels a backend's pointer position lands.
    // Every backend reports the pointer in the window's device pixels, which
    // is the framebuffer times the scale, and clamping happens here so that
    // none of the four has to know it.
    if (need.mouse) out += R"NEXA_GFX(
static int __nexa_gfx_map_mouse(int px, int py, int cw, int ch, int* ox, int* oy) {
    if (cw < 1 || ch < 1 || __nexa_g.w < 1 || __nexa_g.h < 1) return 0;
    if (px < 0 || py < 0 || px >= cw || py >= ch) return 0;
    int x = px * __nexa_g.w / cw;
    int y = py * __nexa_g.h / ch;
    if (x >= __nexa_g.w) x = __nexa_g.w - 1;
    if (y >= __nexa_g.h) y = __nexa_g.h - 1;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    *ox = x;
    *oy = y;
    return 1;
}

static void __nexa_gfx_mouse_refresh();

static void __nexa_gfx_mouse_apply(int x, int y, int inside, int left, int middle, int right) {
    if (inside) {
        __nexa_g.mx = x;
        __nexa_g.my = y;
        __nexa_g.min = 1;
        __nexa_g.mlb = left ? 1 : 0;
        __nexa_g.mmb = middle ? 1 : 0;
        __nexa_g.mrb = right ? 1 : 0;
    } else {
        __nexa_g.min = 0;
        __nexa_g.mlb = 0;
        __nexa_g.mmb = 0;
        __nexa_g.mrb = 0;
    }
}
)NEXA_GFX";
    if (need.keyEdge) out += "\nstatic void __nexa_gfx_key_snapshot();\n";
    if (need.pad) out += "\nstatic void __nexa_gfx_pad_frame();\n";
    // Focus is the one thing every input family asks about, and nothing else
    // does: what arrived while the window was not the user's is dropped rather
    // than queued up to land in the program's lap when it comes back.
    if (wantInput) out += "\nstatic int __nexa_gfx_has_focus();\n";
    out += R"NEXA_GFX(
#ifdef __APPLE__
@interface __NexaGfxDelegate : NSObject <NSWindowDelegate>
@end
@implementation __NexaGfxDelegate
- (BOOL)windowShouldClose:(id)sender {
    (void)sender;
    __nexa_g.closed = 1;
    return YES;
}
@end

@interface __NexaGfxView : NSView
@end
@implementation __NexaGfxView
// A view that says it is opaque is a promise AppKit takes at its word: it
// stops drawing whatever is behind the view at all. gfx.transparent is exactly
// the request to stop making that promise.
- (BOOL)isOpaque { return __nexa_g.transparent ? NO : YES; }
- (BOOL)acceptsFirstResponder { return YES; }
)NEXA_GFX";
    // Saying yes to a drag is the whole of the collection side on macOS: a view
    // that registers no dragged types is never offered a file, so this goes
    // with gfx.drop() and the view is left with nothing to answer.
    if (need.drop) out += R"NEXA_GFX(- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        [self registerForDraggedTypes:@[NSFilenamesPboardType]];
    }
    return self;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    (void)sender;
    return NSDragOperationCopy;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray* files = [[sender draggingPasteboard] propertyListForType:NSFilenamesPboardType];
    if ([files count] < 1) return NO;
    NSString* p = [files objectAtIndex:0];
    if (!p) return NO;
    __nexa_g.drop_path = [p UTF8String];
    return YES;
}
)NEXA_GFX";
    out += R"NEXA_GFX(- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    if (!__nexa_g.fb || __nexa_g.w < 1 || __nexa_g.h < 1) return;
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    if (!cs) return;
    // Ordinarily the fourth byte of a pixel is not a colour component at all
    // and CoreGraphics is told to skip it. While the window is see-through it
    // is the whole point, and a bitmap context has no non-premultiplied form
    // to offer -- CGBitmapContextCreate takes Premultiplied or None and
    // nothing in between -- so the frame is premultiplied into a scratch copy
    // on the way out. The framebuffer itself stays as it is drawn, straight,
    // because that is what gfx.get and every blend read back.
    unsigned char* src = __nexa_g.fb;
    CGBitmapInfo info = (CGBitmapInfo)kCGImageAlphaNoneSkipLast |
                        (CGBitmapInfo)kCGBitmapByteOrder32Big;
    std::vector<unsigned char> pm;
    if (__nexa_g.transparent) {
        size_t n = (size_t)__nexa_g.w * (size_t)__nexa_g.h;
        pm.resize(n * 4);
        for (size_t i = 0; i < n; i++) {
            unsigned char a = __nexa_g.fb[i * 4 + 3];
            pm[i * 4 + 0] = (unsigned char)(__nexa_g.fb[i * 4 + 0] * a / 255);
            pm[i * 4 + 1] = (unsigned char)(__nexa_g.fb[i * 4 + 1] * a / 255);
            pm[i * 4 + 2] = (unsigned char)(__nexa_g.fb[i * 4 + 2] * a / 255);
            pm[i * 4 + 3] = a;
        }
        src = pm.data();
        info = (CGBitmapInfo)kCGImageAlphaPremultipliedLast |
               (CGBitmapInfo)kCGBitmapByteOrder32Big;
    }
    CGContextRef bmp = CGBitmapContextCreate(
        src, (size_t)__nexa_g.w, (size_t)__nexa_g.h, 8,
        (size_t)__nexa_g.w * 4, cs, info);
    CGColorSpaceRelease(cs);
    if (!bmp) return;
    CGImageRef img = CGBitmapContextCreateImage(bmp);
    CGContextRelease(bmp);
    if (!img) return;
    CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
    CGContextSaveGState(ctx);
    CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);
    NSRect b = [self bounds];
    CGContextTranslateCTM(ctx, 0, b.size.height);
    CGContextScaleCTM(ctx, 1.0, -1.0);
    // Copy rather than source-over, so that a frame drawn at alpha 0 leaves
    // nothing of the frame before it behind. Over an opaque frame the two are
    // the same thing, which is why this costs the ordinary path nothing.
    if (__nexa_g.transparent) CGContextSetBlendMode(ctx, kCGBlendModeCopy);
    CGContextDrawImage(ctx, CGRectMake(0, 0, b.size.width, b.size.height), img);
    CGContextRestoreGState(ctx);
    CGImageRelease(img);
}
@end

static NSWindow* __nexa_gfx_nswin = nil;
static __NexaGfxView* __nexa_gfx_nsview = nil;
static __NexaGfxDelegate* __nexa_gfx_delegate = nil;
#endif

#ifdef _WIN32
static void __nexa_gfx_bb_free();
#endif
)NEXA_GFX";
    // Tearing a window down is core -- gfx.open does it to the window before
    // it, gfx.close to the last one -- but what it has to hand back belongs to
    // the polish features. Both reach them through a declaration that becomes
    // an empty inline body when the feature is sliced out, the same way the
    // audio shutdown further down does.
    out += need.cursor ? "static void __nexa_gfx_cursor_reset();\n"
                       : "static void __nexa_gfx_cursor_reset() {}\n";
    out += need.icon ? "static void __nexa_gfx_icon_reset();\n"
                     : "static void __nexa_gfx_icon_reset() {}\n";
    // Same trick again for the layered-window buffer gfx.transparent keeps on
    // Windows: the Win32 back-buffer teardown is core and has to hand it back,
    // and there is nothing to hand back in a program that never asks. Guarded
    // because the buffer is Win32's alone: on the other three targets the
    // platform slicing takes the declaration away with its only caller.
    out += need.transparent ? "#ifdef _WIN32\nstatic void __nexa_gfx_ulw_free();\n#endif\n"
                            : "#ifdef _WIN32\nstatic void __nexa_gfx_ulw_free() {}\n#endif\n";
    out += R"NEXA_GFX(
static void __nexa_gfx_free() {
    __nexa_gfx_cursor_reset();
    __nexa_gfx_icon_reset();
    delete[] __nexa_g.fb;
    __nexa_g.fb = nullptr;
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    if (__nexa_g.img) {
        __nexa_g.img->data = nullptr;
        XDestroyImage(__nexa_g.img);
        __nexa_g.img = nullptr;
    }
    delete[] __nexa_g.xbuf;
    __nexa_g.xbuf = nullptr;
    __nexa_g.xbw = 0;
    __nexa_g.xbh = 0;
    // Before the window, because a GC is freed by name and the window is what
    // it was made for.
    if (__nexa_g.dpy && __nexa_g.gc && __nexa_g.gc_own) {
        XFreeGC(__nexa_g.dpy, __nexa_g.gc);
    }
    __nexa_g.gc = 0;
    __nexa_g.gc_own = 0;
    if (__nexa_g.dpy && __nexa_g.win) {
        XDestroyWindow(__nexa_g.dpy, __nexa_g.win);
        __nexa_g.win = 0;
    }
    // A colormap is a server resource in its own right: destroying the window
    // that used it does not take it with it. 0 is the ordinary case -- a
    // window on the screen's own visual borrows the screen's own colormap and
    // has nothing of its own to hand back.
    if (__nexa_g.dpy && __nexa_g.cmap) {
        XFreeColormap(__nexa_g.dpy, __nexa_g.cmap);
        __nexa_g.cmap = 0;
    }
    if (__nexa_g.dpy) {
        XCloseDisplay(__nexa_g.dpy);
        __nexa_g.dpy = nullptr;
    }
    __nexa_g.vis = nullptr;
    __nexa_g.xdepth = 0;
#endif
#ifdef _WIN32
    __nexa_gfx_bb_free();
    if (__nexa_g.hwnd) {
        DestroyWindow(__nexa_g.hwnd);
        __nexa_g.hwnd = nullptr;
    }
#endif
#ifdef __APPLE__
    if (__nexa_gfx_nswin) {
        [__nexa_gfx_nswin setDelegate:nil];
        [__nexa_gfx_nswin close];
        __nexa_gfx_nswin = nil;
    }
    __nexa_gfx_nsview = nil;
    __nexa_gfx_delegate = nil;
#endif
    __nexa_g.ready = 0;
    // The framebuffer just freed may have been a gfx3d overlay. Whatever it
    // was, it is gone -- so gfx.open taking a window of its own, or gfx.close,
    // ends the overlay, and gfx3d.present stops laying anything over its frame.
    __nexa_g.overlay = 0;
)NEXA_GFX";
    // A closed window reports no mouse buttons, no scrolling and no typed
    // text, the same way it reports no keys.
    if (need.mouse) out += R"NEXA_GFX(    __nexa_g.min = 0;
    __nexa_g.mlb = 0;
    __nexa_g.mmb = 0;
    __nexa_g.mrb = 0;
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(    __nexa_g.wheel_acc_x = 0.0;
    __nexa_g.wheel_acc_y = 0.0;
    __nexa_g.wheel_x = 0;
    __nexa_g.wheel_y = 0;
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(    __nexa_g.type_acc.clear();
    __nexa_g.type_buf.clear();
    __nexa_g.type_lead = 0;
)NEXA_GFX";
    out += R"NEXA_GFX(}

static int __nexa_gfx_fullscreen(int on);

#ifdef _WIN32
static const DWORD __nexa_gfx_overlapped =
    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME;
static HDC __nexa_bb_dc = NULL;
static HBITMAP __nexa_bb_bmp = NULL;
static int __nexa_bb_w = 0;
static int __nexa_bb_h = 0;

static void __nexa_gfx_bb_free() {
    __nexa_gfx_ulw_free();
    if (__nexa_bb_dc) {
        DeleteDC(__nexa_bb_dc);
        __nexa_bb_dc = NULL;
    }
    if (__nexa_bb_bmp) {
        DeleteObject(__nexa_bb_bmp);
        __nexa_bb_bmp = NULL;
    }
    __nexa_bb_w = 0;
    __nexa_bb_h = 0;
}

static int __nexa_gfx_bb_lock(int w, int h) {
    if (w < 1 || h < 1) return 0;
    if (__nexa_bb_dc && __nexa_bb_w == w && __nexa_bb_h == h) return 1;
    __nexa_gfx_bb_free();
    if (!__nexa_g.hwnd) return 0;
    HDC wnd = GetDC(__nexa_g.hwnd);
    if (!wnd) return 0;
    HDC dc = CreateCompatibleDC(wnd);
    HBITMAP bmp = CreateCompatibleBitmap(wnd, w, h);
    ReleaseDC(__nexa_g.hwnd, wnd);
    if (!dc || !bmp) {
        if (dc) DeleteDC(dc);
        if (bmp) DeleteObject(bmp);
        return 0;
    }
    SelectObject(dc, bmp);
    __nexa_bb_dc = dc;
    __nexa_bb_bmp = bmp;
    __nexa_bb_w = w;
    __nexa_bb_h = h;
    return 1;
}

static void __nexa_gfx_blit_letterbox(HDC hdc, int cw, int ch) {
    if (!__nexa_g.fb || __nexa_g.w < 1 || __nexa_g.h < 1 || cw < 1 || ch < 1) return;
    int sx = cw / __nexa_g.w;
    int sy = ch / __nexa_g.h;
    int sc = sx < sy ? sx : sy;
    if (sc < 1) sc = 1;
    int dw = __nexa_g.w * sc;
    int dh = __nexa_g.h * sc;
    if (dw > cw) dw = cw;
    if (dh > ch) dh = ch;
    int ox = (cw - dw) / 2;
    int oy = (ch - dh) / 2;
    SetStretchBltMode(hdc, COLORONCOLOR);
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    if (oy > 0) {
        RECT r = {0, 0, cw, oy};
        FillRect(hdc, &r, black);
    }
    if (oy + dh < ch) {
        RECT r = {0, oy + dh, cw, ch};
        FillRect(hdc, &r, black);
    }
    if (ox > 0) {
        RECT r = {0, oy, ox, oy + dh};
        FillRect(hdc, &r, black);
    }
    if (ox + dw < cw) {
        RECT r = {ox + dw, oy, cw, oy + dh};
        FillRect(hdc, &r, black);
    }
    StretchDIBits(hdc, ox, oy, dw, dh, 0, 0, __nexa_g.w, __nexa_g.h,
        __nexa_g.fb, &__nexa_g.bmi, DIB_RGB_COLORS, SRCCOPY);
}

static void __nexa_gfx_flip(HDC dst, int cw, int ch) {
    if (__nexa_gfx_bb_lock(cw, ch)) {
        __nexa_gfx_blit_letterbox(__nexa_bb_dc, cw, ch);
        BitBlt(dst, 0, 0, cw, ch, __nexa_bb_dc, 0, 0, SRCCOPY);
    } else {
        __nexa_gfx_blit_letterbox(dst, cw, ch);
    }
}
#endif
)NEXA_GFX";
    // The layered-window present, which is the whole of gfx.transparent on
    // Windows: StretchDIBits copies the fourth byte of every pixel across and
    // the desktop compositor never looks at it, so a frame with real alpha in
    // it has to go out a different door. The other three targets get the empty
    // body, because their ordinary present path already carries the alpha.
    if (need.transparent) out += R"NEXA_GFX(
#ifdef _WIN32
// UpdateLayeredWindow takes a whole frame at once -- position, size and a
// premultiplied 32-bit bitmap -- and hands it to the compositor, which is the
// only route on Windows where the alpha of a pixel means anything. It replaces
// the *window*, not the client area: a see-through window is one the desktop
// draws no part of, frame included, so what the program drew is left sitting
// where it would have been and everything around it is gone. Pair it with
// gfx.borderless if a caption that is there but invisible would be confusing.
static HDC __nexa_ulw_dc = NULL;
static HBITMAP __nexa_ulw_bmp = NULL;
static unsigned char* __nexa_ulw_px = NULL;
static int __nexa_ulw_w = 0;
static int __nexa_ulw_h = 0;

static void __nexa_gfx_ulw_free() {
    if (__nexa_ulw_dc) {
        DeleteDC(__nexa_ulw_dc);
        __nexa_ulw_dc = NULL;
    }
    if (__nexa_ulw_bmp) {
        DeleteObject(__nexa_ulw_bmp);
        __nexa_ulw_bmp = NULL;
    }
    // Owned by the bitmap, so deleting that freed them.
    __nexa_ulw_px = NULL;
    __nexa_ulw_w = 0;
    __nexa_ulw_h = 0;
}

// A top-down 32-bit DIB section, kept across frames the same way the ordinary
// back buffer is. A DIB section rather than a compatible bitmap because this
// one is written pixel by pixel rather than drawn into.
static int __nexa_gfx_ulw_lock(int w, int h) {
    if (w < 1 || h < 1) return 0;
    if (__nexa_ulw_dc && __nexa_ulw_w == w && __nexa_ulw_h == h) return 1;
    __nexa_gfx_ulw_free();
    HDC screen = GetDC(NULL);
    if (!screen) return 0;
    BITMAPINFO bi;
    std::memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC dc = CreateCompatibleDC(screen);
    ReleaseDC(NULL, screen);
    if (!bmp || !dc || !bits) {
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
        return 0;
    }
    SelectObject(dc, bmp);
    __nexa_ulw_dc = dc;
    __nexa_ulw_bmp = bmp;
    __nexa_ulw_px = (unsigned char*)bits;
    __nexa_ulw_w = w;
    __nexa_ulw_h = h;
    return 1;
}

// 1 when this took the frame, so that gfx.present knows to leave the ordinary
// path alone.
static int __nexa_gfx_present_alpha() {
    if (!__nexa_g.transparent || !__nexa_g.hwnd || !__nexa_g.fb) return 0;
    // A minimised window has nothing to composite, but the frame still belongs
    // to this path: falling through would paint it the opaque way.
    if (IsIconic(__nexa_g.hwnd)) return 1;
    RECT wr;
    RECT cr;
    POINT org;
    org.x = 0;
    org.y = 0;
    if (!GetWindowRect(__nexa_g.hwnd, &wr)) return 0;
    if (!GetClientRect(__nexa_g.hwnd, &cr)) return 0;
    if (!ClientToScreen(__nexa_g.hwnd, &org)) return 0;
    int ww = (int)(wr.right - wr.left);
    int wh = (int)(wr.bottom - wr.top);
    if (!__nexa_gfx_ulw_lock(ww, wh)) return 0;
    // Zero is a premultiplied nothing, and nothing is what the compositor
    // shows the desktop through. Everything the program did not draw -- the
    // letterbox bars, the frame's own rectangle -- starts and stays there.
    std::memset(__nexa_ulw_px, 0, (size_t)ww * (size_t)wh * 4);
    int cw = (int)(cr.right - cr.left);
    int ch = (int)(cr.bottom - cr.top);
    if (__nexa_g.w > 0 && __nexa_g.h > 0 && cw > 0 && ch > 0) {
        // The same letterboxed integer scale __nexa_gfx_blit_letterbox works
        // out, done here by hand because this writes pixels rather than asking
        // GDI to stretch them -- and GDI stretching is what would throw the
        // alpha away.
        int sx = cw / __nexa_g.w;
        int sy = ch / __nexa_g.h;
        int sc = sx < sy ? sx : sy;
        if (sc < 1) sc = 1;
        int dw = __nexa_g.w * sc;
        int dh = __nexa_g.h * sc;
        if (dw > cw) dw = cw;
        if (dh > ch) dh = ch;
        int ox = (int)(org.x - wr.left) + (cw - dw) / 2;
        int oy = (int)(org.y - wr.top) + (ch - dh) / 2;
        for (int y = 0; y < dh; y++) {
            int ty = oy + y;
            if (ty < 0 || ty >= wh) continue;
            const unsigned char* s = __nexa_g.fb + (size_t)(y / sc) * (size_t)__nexa_g.w * 4;
            unsigned char* row = __nexa_ulw_px + (size_t)ty * (size_t)ww * 4;
            for (int x = 0; x < dw; x++) {
                int tx = ox + x;
                if (tx < 0 || tx >= ww) continue;
                const unsigned char* p = s + (size_t)(x / sc) * 4;
                unsigned char a = p[3];
                unsigned char* d = row + (size_t)tx * 4;
                // ULW_ALPHA wants premultiplied BGRA, and the framebuffer is
                // already B, G, R, A on this platform -- so the only thing
                // this does to a colour is scale it by its own alpha.
                d[0] = (unsigned char)(p[0] * a / 255);
                d[1] = (unsigned char)(p[1] * a / 255);
                d[2] = (unsigned char)(p[2] * a / 255);
                d[3] = a;
            }
        }
    }
    POINT pos;
    POINT src;
    SIZE sz;
    BLENDFUNCTION bf;
    pos.x = wr.left;
    pos.y = wr.top;
    src.x = 0;
    src.y = 0;
    sz.cx = ww;
    sz.cy = wh;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    // 255 is "do not fade the window as a whole": AC_SRC_ALPHA is what says
    // the per-pixel alpha in the bitmap is the one that counts.
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    HDC screen = GetDC(NULL);
    UpdateLayeredWindow(__nexa_g.hwnd, screen, &pos, &sz, __nexa_ulw_dc, &src,
        0, &bf, ULW_ALPHA);
    if (screen) ReleaseDC(NULL, screen);
    return 1;
}
#else
static int __nexa_gfx_present_alpha() { return 0; }
#endif
)NEXA_GFX";
    else out += "static int __nexa_gfx_present_alpha() { return 0; }\n";
    out += R"NEXA_GFX(
#ifdef _WIN32
static LRESULT CALLBACK __nexa_gfx_wndproc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_CLOSE) {
        __nexa_g.closed = 1;
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        if (__nexa_g.hwnd == hwnd) __nexa_g.hwnd = nullptr;
        return 0;
    }
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && __nexa_g.fullscreen) {
        __nexa_gfx_fullscreen(0);
        return 0;
    }
)NEXA_GFX";
    if (need.ui) out += R"NEXA_GFX(    if (msg == WM_LBUTTONDOWN) __nexa_ui_ev_down++;
    if (msg == WM_LBUTTONUP) __nexa_ui_ev_up++;
    if (msg == WM_KEYDOWN) {
        int k = -1;
        switch (wParam) {
            case VK_BACK: k = 0; break;
            case VK_DELETE: k = 1; break;
            case VK_LEFT: k = 2; break;
            case VK_RIGHT: k = 3; break;
            case VK_RETURN: k = 4; break;
            case VK_ESCAPE: k = 5; break;
            case VK_TAB: k = 6; break;
            case VK_HOME: k = 7; break;
            case VK_END: k = 8; break;
            case VK_UP: k = 9; break;
            case VK_DOWN: k = 10; break;
            default: break;
        }
        if (k >= 0) __nexa_ui_key_ev(k);
    }
)NEXA_GFX";
    out += R"NEXA_GFX(    if (msg == WM_SYSCOMMAND) {
        UINT cmd = (UINT)(wParam & 0xFFF0);
        if (cmd == SC_MINIMIZE) {
            if (__nexa_g.fullscreen) __nexa_gfx_fullscreen(0);
        } else if (cmd == SC_MAXIMIZE) {
            if (!IsIconic(hwnd)) {
                __nexa_gfx_fullscreen(1);
                return 0;
            }
        } else if (cmd == SC_RESTORE) {
            if (IsIconic(hwnd)) {
                return DefWindowProcA(hwnd, msg, wParam, lParam);
            }
            if (__nexa_g.fullscreen) {
                __nexa_gfx_fullscreen(0);
                return 0;
            }
        }
    }
)NEXA_GFX";
    // The window class is ANSI (RegisterClassA / DispatchMessageA), so WM_CHAR
    // arrives as one byte in the process code page — possibly the lead byte of
    // a DBCS pair. Pair it up, then convert through UTF-16 to UTF-8.
    if (need.typed) out += R"NEXA_GFX(    if (msg == WM_CHAR) {
        char mb[2];
        int mbn = 0;
        if (__nexa_g.type_lead) {
            mb[0] = (char)(unsigned char)__nexa_g.type_lead;
            mb[1] = (char)(unsigned char)wParam;
            mbn = 2;
            __nexa_g.type_lead = 0;
        } else if (IsDBCSLeadByteEx(CP_ACP, (BYTE)wParam)) {
            __nexa_g.type_lead = (int)(unsigned char)wParam;
            return 0;
        } else {
            mb[0] = (char)(unsigned char)wParam;
            mbn = 1;
        }
        wchar_t wide[4];
        int wn = MultiByteToWideChar(CP_ACP, 0, mb, mbn, wide, 4);
        if (wn > 0) {
            char utf8[16];
            int un = WideCharToMultiByte(CP_UTF8, 0, wide, wn, utf8, (int)sizeof(utf8), nullptr, nullptr);
            if (un > 0) __nexa_gfx_type_push_utf8(utf8, un);
        }
        return 0;
    }
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(    if (msg == WM_MOUSEWHEEL) {
        __nexa_gfx_wheel_add(0.0, (double)GET_WHEEL_DELTA_WPARAM(wParam) / (double)WHEEL_DELTA);
        return 0;
    }
    // Windows reports a positive WM_MOUSEHWHEEL delta for a rightward tilt,
    // which is the sign gfx.wheel_x() promises.
    if (msg == WM_MOUSEHWHEEL) {
        __nexa_gfx_wheel_add((double)GET_WHEEL_DELTA_WPARAM(wParam) / (double)WHEEL_DELTA, 0.0);
        return 0;
    }
)NEXA_GFX";
    if (need.drop) out += R"NEXA_GFX(    if (msg == WM_DROPFILES) {
        HDROP drop = (HDROP)wParam;
        char path[MAX_PATH];
        if (DragQueryFileA(drop, 0, path, MAX_PATH) > 0) __nexa_g.drop_path = path;
        DragFinish(drop);
        return 0;
    }
)NEXA_GFX";
    out += R"NEXA_GFX(    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        // Not while the window is layered: what a layered window shows is the
        // bitmap UpdateLayeredWindow was last handed, and painting into its DC
        // is work the desktop throws away -- with the fourth byte of every
        // pixel in it, which is the byte that was the point.
        if (!IsIconic(hwnd) && !__nexa_g.transparent) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            __nexa_gfx_flip(hdc, rc.right, rc.bottom);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}
#endif

#ifdef __EMSCRIPTEN__
)NEXA_GFX";
    // True when a DOM KeyboardEvent.key holds a single character rather than a key
    // name: "a", "A", "€", " " are text; "ArrowUp", "Shift", "Enter" are not.
    if (need.typed) out += R"NEXA_GFX(static int __nexa_gfx_dom_key_is_text(const char* k) {
    if (!k || !k[0]) return 0;
    unsigned char b = (unsigned char)k[0];
    size_t want = 1;
    if ((b & 0xE0u) == 0xC0u) want = 2;
    else if ((b & 0xF0u) == 0xE0u) want = 3;
    else if ((b & 0xF8u) == 0xF0u) want = 4;
    else if (b >= 0x80u) return 0;
    return std::strlen(k) == want;
}

)NEXA_GFX";
    // The keydown callback stays whatever the program reads, because the last
    // thing in it is gfx.fullscreen's Escape and that is core. What it
    // collects on the way past is not.
    out += R"NEXA_GFX(static EM_BOOL __nexa_gfx_ekey(int type, const EmscriptenKeyboardEvent* e, void*) {
    int down = (type == EMSCRIPTEN_EVENT_KEYDOWN) ? 1 : 0;
    int code = (int)e->keyCode;
)NEXA_GFX";
    if (need.keys) out += "    if (code >= 0 && code < 512) __nexa_g.keys[code] = down;\n";
    if (need.ui) out += R"NEXA_GFX(    if (down) {
        int k = -1;
        switch (code) {
            case 8: k = 0; break;
            case 46: k = 1; break;
            case 37: k = 2; break;
            case 39: k = 3; break;
            case 13: k = 4; break;
            case 27: k = 5; break;
            case 9: k = 6; break;
            case 36: k = 7; break;
            case 35: k = 8; break;
            case 38: k = 9; break;
            case 40: k = 10; break;
            default: break;
        }
        if (k >= 0) __nexa_ui_key_ev(k);
    }
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(    // keypress is deprecated, so character input comes off keydown: the browser
    // has already applied shift and the keyboard layout to e->key.
    if (down && !e->ctrlKey && !e->altKey && !e->metaKey &&
        __nexa_gfx_dom_key_is_text(e->key)) {
        __nexa_gfx_type_push_utf8(e->key, -1);
    }
)NEXA_GFX";
    out += R"NEXA_GFX(    if (code == 27 && down && __nexa_g.fullscreen) {
        __nexa_gfx_fullscreen(0);
        return EM_TRUE;
    }
    return EM_TRUE;
}
)NEXA_GFX";
    if (need.mouse) out += R"NEXA_GFX(
static EM_BOOL __nexa_gfx_emouse(int type, const EmscriptenMouseEvent* e, void*) {
    if (type == EMSCRIPTEN_EVENT_MOUSELEAVE) {
        __nexa_gfx_mouse_apply(0, 0, 0, 0, 0, 0);
        return EM_TRUE;
    }
    double css_w = 0, css_h = 0;
    emscripten_get_element_css_size("#canvas", &css_w, &css_h);
    int cw = (int)css_w;
    int ch = (int)css_h;
    if (cw < 1) cw = __nexa_g.w;
    if (ch < 1) ch = __nexa_g.h;
    int ox = 0, oy = 0;
    int inside = __nexa_gfx_map_mouse((int)e->targetX, (int)e->targetY, cw, ch, &ox, &oy);
    unsigned short bt = e->buttons;
)NEXA_GFX";
    if (need.mouse && need.ui) out += R"NEXA_GFX(    if (type == EMSCRIPTEN_EVENT_MOUSEDOWN && e->button == 0) __nexa_ui_ev_down++;
    if (type == EMSCRIPTEN_EVENT_MOUSEUP && e->button == 0) __nexa_ui_ev_up++;
)NEXA_GFX";
    // The rest of the mouse callback, under the same flag as its start.
    if (need.mouse) out += R"NEXA_GFX(    __nexa_gfx_mouse_apply(ox, oy, inside, (bt & 1) != 0, (bt & 4) != 0, (bt & 2) != 0);
    return EM_TRUE;
}
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(
static EM_BOOL __nexa_gfx_ewheel(int, const EmscriptenWheelEvent* e, void*) {
    // DOM deltas depend on deltaMode: 0 is pixels, 1 is lines, 2 is pages. Scale
    // each to notches. DOM deltaY is positive scrolling *down*, the opposite of
    // gfx.wheel(), so it is negated; deltaX is already positive to the right.
    double div = 120.0;
    if (e->deltaMode == DOM_DELTA_LINE) div = 3.0;
    else if (e->deltaMode == DOM_DELTA_PAGE) div = 1.0;
    __nexa_gfx_wheel_add(e->deltaX / div, -e->deltaY / div);
    return EM_TRUE;
}
)NEXA_GFX";
    out += R"NEXA_GFX(#endif

static const int __nexa_gfx_max = 4096;

static void __nexa_gfx_clamp_whs(int* w, int* h, int* scale, int defaultScale) {
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
    if (*w > __nexa_gfx_max) *w = __nexa_gfx_max;
    if (*h > __nexa_gfx_max) *h = __nexa_gfx_max;
    if (*scale < 1) *scale = defaultScale < 1 ? 12 : defaultScale;
    if (*scale > 64) *scale = 64;
}
)NEXA_GFX";
    if (need.window) out += R"NEXA_GFX(
static void __nexa_gfx_drop_x11_image() {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    if (__nexa_g.img) {
        __nexa_g.img->data = nullptr;
        XDestroyImage(__nexa_g.img);
        __nexa_g.img = nullptr;
    }
    delete[] __nexa_g.xbuf;
    __nexa_g.xbuf = nullptr;
    __nexa_g.xbw = 0;
    __nexa_g.xbh = 0;
#endif
}

static void __nexa_gfx_apply_window_size(int w, int h, int scale) {
    if (__nexa_g.fullscreen) return;
#ifdef __EMSCRIPTEN__
    EM_ASM(({
        var c = Module['canvas'] || document.getElementById('canvas');
        if (!c) return;
        c.width = $0;
        c.height = $1;
        c.style.width = ($0 * $2) + 'px';
        c.style.height = ($1 * $2) + 'px';
    }), w, h, scale);
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return;
    __nexa_g.bmi.bmiHeader.biWidth = w;
    __nexa_g.bmi.bmiHeader.biHeight = -h;
    DWORD style = (DWORD)GetWindowLongA(__nexa_g.hwnd, GWL_STYLE);
    RECT wr = {0, 0, w * scale, h * scale};
    AdjustWindowRect(&wr, style, FALSE);
    SetWindowPos(__nexa_g.hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(__nexa_g.hwnd, nullptr, FALSE);
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return;
    NSSize sz = NSMakeSize((CGFloat)(w * scale), (CGFloat)(h * scale));
    [__nexa_gfx_nswin setContentSize:sz];
    if (__nexa_gfx_nsview) {
        [__nexa_gfx_nsview setFrame:NSMakeRect(0, 0, sz.width, sz.height)];
        [__nexa_gfx_nsview setNeedsDisplay:YES];
    }
#elif defined(__linux__)
    __nexa_gfx_drop_x11_image();
    if (__nexa_g.dpy && __nexa_g.win) {
        XResizeWindow(__nexa_g.dpy, __nexa_g.win, (unsigned)(w * scale), (unsigned)(h * scale));
        XFlush(__nexa_g.dpy);
    }
#endif
}
)NEXA_GFX";
    out += R"NEXA_GFX(
static int __nexa_gfx_open(const std::string& title, int w, int h, int scale) {
    __nexa_gfx_clamp_whs(&w, &h, &scale, 12);
    __nexa_gfx_free();
    // A new window starts opaque, the same way it starts at text size 1.
    __nexa_gfx_alpha_set(255);
    __nexa_g.w = w;
    __nexa_g.h = h;
    __nexa_g.scale = scale;
    __nexa_g.closed = 0;
    __nexa_g.fullscreen = 0;
    // A new window starts framed, the same way it starts windowed.
    __nexa_g.borderless = 0;
    // And in the ordinary stacking order, where the window manager put it.
    __nexa_g.ontop = 0;
    // And solid: every pixel of a new window is the program's, including the
    // ones it has not drawn on yet. This is set before the clear below, which
    // is what writes the alpha that says so.
    __nexa_g.transparent = 0;
    // A new window starts with the cursor showing, the same way it starts
    // opaque and windowed.
    __nexa_g.cursor = 1;
)NEXA_GFX";
    if (need.mouse) out += R"NEXA_GFX(    __nexa_g.mx = 0;
    __nexa_g.my = 0;
    __nexa_g.min = 0;
    __nexa_g.mlb = 0;
    __nexa_g.mmb = 0;
    __nexa_g.mrb = 0;
)NEXA_GFX";
    out += R"NEXA_GFX(    if (__nexa_g.text_scale < 1) __nexa_g.text_scale = 1;
    __nexa_g.title = title;
)NEXA_GFX";
    if (need.drop) out += "    __nexa_g.drop_path.clear();\n";
    if (need.keyEdge) out += R"NEXA_GFX(    std::memset(__nexa_g.k_now, 0, sizeof(__nexa_g.k_now));
    std::memset(__nexa_g.k_prev, 0, sizeof(__nexa_g.k_prev));
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(    __nexa_g.wheel_acc_x = 0.0;
    __nexa_g.wheel_acc_y = 0.0;
    __nexa_g.wheel_x = 0;
    __nexa_g.wheel_y = 0;
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(    __nexa_g.type_acc.clear();
    __nexa_g.type_buf.clear();
    __nexa_g.type_lead = 0;
)NEXA_GFX";
    out += R"NEXA_GFX(    __nexa_g.fb = new unsigned char[(size_t)w * (size_t)h * 4];
    std::memset(__nexa_g.fb, 0, (size_t)w * (size_t)h * 4);
    __nexa_gfx_clear(0, 0, 0);
#ifdef __EMSCRIPTEN__
)NEXA_GFX";
    if (need.keys) out += R"NEXA_GFX(    std::memset(__nexa_g.keys, 0, sizeof(__nexa_g.keys));
)NEXA_GFX";
    // The keydown subscription is gfx.fullscreen's as much as gfx.key's -- the
    // browser has no other way to tell the runtime that Escape was pressed --
    // so it is made whatever the program reads. keyup has only ever cleared a
    // key-state slot, and goes with it.
    out += R"NEXA_GFX(    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, 0, 1, __nexa_gfx_ekey);
)NEXA_GFX";
    if (need.keys) out += R"NEXA_GFX(    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, 0, 1, __nexa_gfx_ekey);
)NEXA_GFX";
    out += R"NEXA_GFX(    EM_ASM(({
        var c = Module['canvas'] || document.getElementById('canvas');
        if (!c) {
            c = document.createElement('canvas');
            c.id = 'canvas';
            document.body.appendChild(c);
        }
        Module['canvas'] = c;
        c.width = $0;
        c.height = $1;
        c.style.width = ($0 * $2) + 'px';
        c.style.height = ($1 * $2) + 'px';
        c.style.imageRendering = 'pixelated';
        c.style.background = '#000';
        document.title = UTF8ToString($3);
)NEXA_GFX";
    // The page's whole half of the drop family: the hidden <input> gfx.open_dialog
    // clicks, the reader that copies whatever the page hands over into the
    // emulated filesystem, and the listeners that catch a file dragged onto the
    // canvas or the body. All of it ends at Module["nexaDropPath"], which only
    // gfx.drop() reads -- and a program that opens a dialog reads it too, since
    // in the browser that is where the picked file is delivered.
    if (need.drop) out += R"NEXA_GFX(        Module["nexaDropPath"] = "";
        var cnv = Module["canvas"] || document.getElementById("canvas");
        var inp = document.getElementById("nexa-file");
        if (!inp) {
            inp = document.createElement("input");
            inp.type = "file";
            inp.id = "nexa-file";
            inp.style.display = "none";
            document.body.appendChild(inp);
        }
        function nexaTakeFile(f) {
            if (!f) return;
            var r = new FileReader();
            r.onload = function() {
                var u8 = new Uint8Array(r.result);
                var name = "/tmp/" + f.name;
                if (typeof FS !== "undefined" && FS.writeFile) FS.writeFile(name, u8);
                Module["nexaDropPath"] = name;
            };
            r.readAsArrayBuffer(f);
        }
        inp.onchange = function() {
            nexaTakeFile(inp.files && inp.files[0]);
            inp.value = "";
        };
        function nexaBindDrop(el) {
            if (!el || el.getAttribute('data-nexa-drop')) return;
            el.setAttribute('data-nexa-drop', '1');
            el.addEventListener('dragover', function(e) { e.preventDefault(); });
            el.addEventListener('drop', function(e) {
                e.preventDefault();
                nexaTakeFile(e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0]);
            });
        }
        nexaBindDrop(cnv);
        nexaBindDrop(document.body);
)NEXA_GFX";
    out += R"NEXA_GFX(    }), w, h, scale, title.c_str());
)NEXA_GFX";
    if (need.mouse) out += R"NEXA_GFX(    emscripten_set_mousemove_callback("#canvas", 0, 1, __nexa_gfx_emouse);
    emscripten_set_mousedown_callback("#canvas", 0, 1, __nexa_gfx_emouse);
    emscripten_set_mouseup_callback("#canvas", 0, 1, __nexa_gfx_emouse);
    emscripten_set_mouseleave_callback("#canvas", 0, 1, __nexa_gfx_emouse);
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(    emscripten_set_wheel_callback("#canvas", 0, 1, __nexa_gfx_ewheel);
)NEXA_GFX";
    out += R"NEXA_GFX(    __nexa_g.ready = 1;
    __nexa_gfx_present();
    return 1;
#elif defined(_WIN32)
    WNDCLASSA wc = {};
    wc.lpfnWndProc = __nexa_gfx_wndproc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "NexaGfx";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassA(&wc);
    RECT wr = {0, 0, w * scale, h * scale};
    AdjustWindowRect(&wr, __nexa_gfx_overlapped, FALSE);
    __nexa_g.hwnd = CreateWindowExA(WS_EX_APPWINDOW, "NexaGfx", title.c_str(),
        __nexa_gfx_overlapped | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, wc.hInstance, nullptr);
    std::memset(&__nexa_g.bmi, 0, sizeof(__nexa_g.bmi));
    __nexa_g.bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    __nexa_g.bmi.bmiHeader.biWidth = w;
    __nexa_g.bmi.bmiHeader.biHeight = -h;
    __nexa_g.bmi.bmiHeader.biPlanes = 1;
    __nexa_g.bmi.bmiHeader.biBitCount = 32;
    __nexa_g.bmi.bmiHeader.biCompression = BI_RGB;
    __nexa_g.ready = __nexa_g.hwnd ? 1 : 0;
)NEXA_GFX";
    // Windows sends WM_DROPFILES only to a window that has asked for it, so
    // this is the subscription the way XSelectInput is on X11: without a reader
    // it is asking for messages nothing would look at.
    if (need.drop) out += "    if (__nexa_g.hwnd) DragAcceptFiles(__nexa_g.hwnd, TRUE);\n";
    out += R"NEXA_GFX(    if (!__nexa_g.hwnd) __nexa_g.closed = 1;
    return __nexa_g.ready;
#elif defined(__APPLE__)
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        static int launched = 0;
        if (!launched) {
            [NSApp finishLaunching];
            launched = 1;
        }
        NSRect content = NSMakeRect(0, 0, (CGFloat)(w * scale), (CGFloat)(h * scale));
        NSUInteger style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                           NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
        __nexa_gfx_nswin = [[NSWindow alloc] initWithContentRect:content
            styleMask:style backing:NSBackingStoreBuffered defer:NO];
        [__nexa_gfx_nswin setReleasedWhenClosed:NO];
        [__nexa_gfx_nswin setTitle:[NSString stringWithUTF8String:title.c_str()]];
        __nexa_gfx_nsview = [[__NexaGfxView alloc] initWithFrame:content];
        [__nexa_gfx_nswin setContentView:__nexa_gfx_nsview];
        __nexa_gfx_delegate = [[__NexaGfxDelegate alloc] init];
        [__nexa_gfx_nswin setDelegate:__nexa_gfx_delegate];
        [__nexa_gfx_nswin center];
        [__nexa_gfx_nswin makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        __nexa_g.ready = __nexa_gfx_nswin ? 1 : 0;
        if (!__nexa_g.ready) __nexa_g.closed = 1;
        return __nexa_g.ready;
    }
#elif defined(__linux__)
    XInitThreads();
    __nexa_g.dpy = XOpenDisplay(nullptr);
    if (!__nexa_g.dpy) {
        __nexa_g.closed = 1;
        return 0;
    }
    int scr = DefaultScreen(__nexa_g.dpy);
)NEXA_GFX";
    // Which window gets created is the one decision gfx.transparent cannot
    // make at the time it is called: an X11 window's visual is fixed when the
    // window is born and no call changes it afterwards. So the slicing does it
    // instead -- a program that mentions the call anywhere gets a window that
    // can be see-through from the start, and one that never does gets exactly
    // the window it has always had.
    if (need.transparent) out += R"NEXA_GFX(
    // An alpha channel needs a visual that has one, and the screen's own
    // visual is 24-bit: colour, no fourth channel for a compositor to read.
    // Depth 32 TrueColor is the one that does, and a window on a visual that
    // is not the screen's needs a colormap of its own to go with it.
    XVisualInfo vi;
    std::memset(&vi, 0, sizeof(vi));
    if (XMatchVisualInfo(__nexa_g.dpy, scr, 32, TrueColor, &vi) && vi.visual) {
        __nexa_g.vis = vi.visual;
        __nexa_g.xdepth = vi.depth;
        __nexa_g.cmap = XCreateColormap(__nexa_g.dpy, RootWindow(__nexa_g.dpy, scr),
            vi.visual, AllocNone);
    } else {
        // A screen with no 32-bit visual gets the ordinary window, and the
        // program gets whatever the server does with an alpha byte it does not
        // read -- which is nothing. Nothing is probed and nothing is said: the
        // call reports what the program asked for, here as everywhere.
        __nexa_g.vis = DefaultVisual(__nexa_g.dpy, scr);
        __nexa_g.xdepth = DefaultDepth(__nexa_g.dpy, scr);
        __nexa_g.cmap = 0;
    }
    XSetWindowAttributes swa;
    std::memset(&swa, 0, sizeof(swa));
    swa.colormap = __nexa_g.cmap;
    swa.background_pixel = 0;
    // Not optional, and the reason XCreateSimpleWindow cannot be used here: a
    // window inherits its parent's border pixmap by default, and a pixmap
    // belonging to the root's 24-bit visual cannot be worn by a 32-bit window.
    // Leaving border_pixel out is a BadMatch, not a default.
    swa.border_pixel = 0;
    unsigned long swa_mask = CWBackPixel | CWBorderPixel;
    if (__nexa_g.cmap) swa_mask |= CWColormap;
    __nexa_g.win = XCreateWindow(__nexa_g.dpy, RootWindow(__nexa_g.dpy, scr),
        80, 80, (unsigned)(w * scale), (unsigned)(h * scale), 1,
        __nexa_g.xdepth, InputOutput, __nexa_g.vis, swa_mask, &swa);
)NEXA_GFX";
    else out += R"NEXA_GFX(
    __nexa_g.vis = DefaultVisual(__nexa_g.dpy, scr);
    __nexa_g.xdepth = DefaultDepth(__nexa_g.dpy, scr);
    __nexa_g.cmap = 0;
    __nexa_g.win = XCreateSimpleWindow(__nexa_g.dpy, RootWindow(__nexa_g.dpy, scr),
        80, 80, (unsigned)(w * scale), (unsigned)(h * scale), 1,
        BlackPixel(__nexa_g.dpy, scr), BlackPixel(__nexa_g.dpy, scr));
)NEXA_GFX";
    out += R"NEXA_GFX(
    XStoreName(__nexa_g.dpy, __nexa_g.win, title.c_str());
    Atom wm = XInternAtom(__nexa_g.dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(__nexa_g.dpy, __nexa_g.win, &wm, 1);
    __nexa_g.wm_delete = (int)wm;
)NEXA_GFX";
    // What the window is subscribed to, which is the one place the slicing is
    // visible on the wire rather than only in the emitted file: a window-only
    // program tells the X server it wants redraws and size changes and nothing
    // else. Each family adds the events it reads -- keys the two key events,
    // typed the KeyPress it runs through XLookupString, the wheel the
    // ButtonPress that carries buttons 4 to 7, and the mouse the motion and
    // button events. A program that reads all four asks for exactly the mask
    // every gfx program used to ask for.
    {
        std::string mask = "ExposureMask | StructureNotifyMask";
        if (need.keys) mask += " |\n        KeyPressMask | KeyReleaseMask";
        else if (need.typed) mask += " | KeyPressMask";
        if (need.mouse) mask += " |\n        PointerMotionMask | ButtonPressMask | ButtonReleaseMask";
        else if (need.wheel) mask += " | ButtonPressMask";
        out += "    XSelectInput(__nexa_g.dpy, __nexa_g.win,\n        " + mask + ");\n";
    }
    if (need.transparent) out += R"NEXA_GFX(
    // The default GC belongs to the root window, and therefore to the root
    // window's depth. A GC and the drawable it draws on have to agree about
    // that, so a 32-bit window needs a GC of its own: XPutImage through the
    // root's 24-bit one is a BadMatch. `gc_own` is what says it is ours to
    // free again, since the default GC is not.
    __nexa_g.gc = XCreateGC(__nexa_g.dpy, __nexa_g.win, 0, nullptr);
    __nexa_g.gc_own = 1;
    if (!__nexa_g.gc) {
        __nexa_g.gc = DefaultGC(__nexa_g.dpy, scr);
        __nexa_g.gc_own = 0;
    }
)NEXA_GFX";
    else out += "    __nexa_g.gc = DefaultGC(__nexa_g.dpy, scr);\n"
                "    __nexa_g.gc_own = 0;\n";
    out += R"NEXA_GFX(
    XMapWindow(__nexa_g.dpy, __nexa_g.win);
    XFlush(__nexa_g.dpy);
    __nexa_g.ready = 1;
    return 1;
#else
    (void)title;
    __nexa_g.closed = 1;
    return 0;
#endif
}
)NEXA_GFX";
    if (need.window) out += R"NEXA_GFX(
static int __nexa_gfx_resize(int w, int h, int scale) {
    if (!__nexa_g.ready || !__nexa_g.fb) return 0;
    __nexa_gfx_clamp_whs(&w, &h, &scale, __nexa_g.scale);
    if (w != __nexa_g.w || h != __nexa_g.h) {
        size_t bytes = (size_t)w * (size_t)h * 4;
        unsigned char* nfb = new unsigned char[bytes];
        std::memset(nfb, 0, bytes);
        // Growing a window exposes framebuffer nobody has drawn on, and
        // undrawn is what gfx.clear leaves behind -- so the new strip gets the
        // alpha a clear would have written it. See-through while
        // gfx.transparent is on, which the memset already did; solid black
        // otherwise, which needs the fourth byte put back. The rows copied
        // over below bring their own alpha with them.
        if (!__nexa_g.transparent) {
            for (size_t i = 3; i < bytes; i += 4) nfb[i] = 255;
        }
        int cw = w < __nexa_g.w ? w : __nexa_g.w;
        int ch = h < __nexa_g.h ? h : __nexa_g.h;
        for (int y = 0; y < ch; y++) {
            std::memcpy(nfb + (size_t)y * (size_t)w * 4,
                __nexa_g.fb + (size_t)y * (size_t)__nexa_g.w * 4, (size_t)cw * 4);
        }
        delete[] __nexa_g.fb;
        __nexa_g.fb = nfb;
    }
    __nexa_g.w = w;
    __nexa_g.h = h;
    __nexa_g.scale = scale;
)NEXA_GFX";
    // A shrink can leave the last known pointer position outside the window it
    // is supposed to be a position in.
    if (need.window && need.mouse) out += R"NEXA_GFX(    if (__nexa_g.mx >= w) __nexa_g.mx = w > 0 ? w - 1 : 0;
    if (__nexa_g.my >= h) __nexa_g.my = h > 0 ? h - 1 : 0;
)NEXA_GFX";
    if (need.window) out += R"NEXA_GFX(    __nexa_gfx_apply_window_size(w, h, scale);
    return 1;
}
)NEXA_GFX";
    out += R"NEXA_GFX(
static int __nexa_gfx_width() {
    return (__nexa_g.ready || __nexa_g.overlay) ? __nexa_g.w : 0;
}

static int __nexa_gfx_height() {
    return (__nexa_g.ready || __nexa_g.overlay) ? __nexa_g.h : 0;
}

static int __nexa_gfx_scale() {
    return (__nexa_g.ready || __nexa_g.overlay) ? __nexa_g.scale : 0;
}
)NEXA_GFX";
    out += R"NEXA_GFX(
static int __nexa_gfx_fullscreen(int on) {
    if (!__nexa_g.ready) return 0;
    if (on < 0) return __nexa_g.fullscreen;
#ifdef __EMSCRIPTEN__
    int want = on ? 1 : 0;
    EM_ASM(({
        var el = Module["canvas"] || document.documentElement;
        if ($0) {
            if (el.requestFullscreen) el.requestFullscreen();
        } else if (document.exitFullscreen) {
            document.exitFullscreen();
        }
    }), want);
    __nexa_g.fullscreen = want;
    return __nexa_g.fullscreen;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    int want = on ? 1 : 0;
    if (want == __nexa_g.fullscreen) return __nexa_g.fullscreen;
    if (want) {
        __nexa_g.wnd_place.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(__nexa_g.hwnd, &__nexa_g.wnd_place);
        __nexa_g.wnd_place.showCmd = SW_SHOWNORMAL;
        LONG style = GetWindowLongA(__nexa_g.hwnd, GWL_STYLE);
        // A WS_POPUP window is either fullscreen's own style or the frame the
        // program took off with gfx.borderless, and only __nexa_g.borderless
        // tells the two apart. Saving fullscreen's own style would be saving
        // nothing to come back to; saving the borderless one is the whole
        // point, so that gfx.fullscreen(0) does not hand back a frame.
        if ((style & WS_POPUP) && !__nexa_g.borderless) style = (LONG)__nexa_gfx_overlapped;
        __nexa_g.wnd_style = (style & ~(WS_MAXIMIZE | WS_MINIMIZE)) | WS_VISIBLE;
        HMONITOR mon = MonitorFromWindow(__nexa_g.hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi;
        std::memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoA(mon, &mi)) return __nexa_g.fullscreen;
        SetWindowLongA(__nexa_g.hwnd, GWL_EXSTYLE, GetWindowLongA(__nexa_g.hwnd, GWL_EXSTYLE) | WS_EX_APPWINDOW);
        SetWindowLongA(__nexa_g.hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        // HWND_TOP is the top of the window's own band, which for a program
        // that asked to stay above others is the topmost band -- so naming
        // HWND_TOPMOST here is saying out loud what the ex-style already
        // says, rather than leaving a fullscreen window's stacking to depend
        // on WS_EX_TOPMOST surviving a style change nobody promised it would.
        SetWindowPos(__nexa_g.hwnd, __nexa_g.ontop ? HWND_TOPMOST : HWND_TOP,
            mi.rcMonitor.left, mi.rcMonitor.top,
            mi.rcMonitor.right - mi.rcMonitor.left,
            mi.rcMonitor.bottom - mi.rcMonitor.top,
            SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        __nexa_g.fullscreen = 1;
    } else {
        LONG style = __nexa_g.wnd_style ? __nexa_g.wnd_style : __nexa_gfx_overlapped;
        SetWindowLongA(__nexa_g.hwnd, GWL_STYLE, style | WS_VISIBLE);
        __nexa_g.wnd_place.length = sizeof(WINDOWPLACEMENT);
        __nexa_g.wnd_place.showCmd = SW_SHOWNORMAL;
        SetWindowPlacement(__nexa_g.hwnd, &__nexa_g.wnd_place);
        // Leaving fullscreen is where an on-top request would quietly die:
        // HWND_NOTOPMOST is exactly the instruction to stop being above other
        // programs. SWP_NOZORDER is what has been sparing it -- that flag
        // makes Windows ignore the window named here altogether -- so the
        // window named and the flag have to agree. For a program that never
        // asked to be on top nothing moves, which is today's behaviour; for
        // one that did, dropping SWP_NOZORDER is what puts it back up.
        SetWindowPos(__nexa_g.hwnd, __nexa_g.ontop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | (__nexa_g.ontop ? 0u : (UINT)SWP_NOZORDER) |
            SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        ShowWindow(__nexa_g.hwnd, SW_SHOWNORMAL);
        __nexa_g.fullscreen = 0;
    }
    InvalidateRect(__nexa_g.hwnd, nullptr, FALSE);
    return __nexa_g.fullscreen;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    int want = on ? 1 : 0;
    if (want != __nexa_g.fullscreen) {
        [__nexa_gfx_nswin toggleFullScreen:nil];
        __nexa_g.fullscreen = want;
    }
    return __nexa_g.fullscreen;
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    int want = on ? 1 : 0;
    if (want == __nexa_g.fullscreen) return __nexa_g.fullscreen;
    Atom wm = XInternAtom(__nexa_g.dpy, "_NET_WM_STATE", False);
    Atom fs = XInternAtom(__nexa_g.dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XEvent ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = __nexa_g.win;
    ev.xclient.message_type = wm;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = want ? 1 : 0;
    ev.xclient.data.l[1] = (long)fs;
    ev.xclient.data.l[2] = 0;
    ev.xclient.data.l[3] = 1;
    XSendEvent(__nexa_g.dpy, DefaultRootWindow(__nexa_g.dpy), False,
        SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(__nexa_g.dpy);
    __nexa_g.fullscreen = want;
    return __nexa_g.fullscreen;
#else
    (void)on;
    return 0;
#endif
}
)NEXA_GFX";
    if (need.borderless) out += R"NEXA_GFX(
// gfx.borderless: the window without its title bar and frame, the same
// argument shape as gfx.fullscreen -- 1 off with the frame, 0 back on, and a
// negative argument reports the state without touching the window.
//
// This is not fullscreen: the window keeps the size and the place it had, so
// what the program gets is its own rectangle of pixels and nothing the window
// manager drew around them.
static int __nexa_gfx_borderless(int on) {
    if (!__nexa_g.ready) return 0;
    if (on < 0) return __nexa_g.borderless;
    int want = on ? 1 : 0;
#ifdef __EMSCRIPTEN__
    // A canvas has no frame to take off. The state is still remembered and
    // handed back, so a program that toggles it reads what it asked for
    // rather than a flat 0 -- the wasm build of that program stays the same
    // program, it just has nothing to do here.
    __nexa_g.borderless = want;
    return __nexa_g.borderless;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    if (want == __nexa_g.borderless) return __nexa_g.borderless;
    __nexa_g.borderless = want;
    LONG style = (want ? (LONG)WS_POPUP : (LONG)__nexa_gfx_overlapped) | WS_VISIBLE;
    if (__nexa_g.fullscreen) {
        // Fullscreen already owns the style, and it is already frameless.
        // Leaving it restores wnd_style, so writing the wish there is what
        // makes the window come back the way the program last asked for
        // rather than the way it happened to be when fullscreen started.
        __nexa_g.wnd_style = style;
        return __nexa_g.borderless;
    }
    // Where the client area is now, in screen coordinates: the frame is about
    // to stop existing (or start), and the drawing should not walk up the
    // screen by a title bar's height because of it.
    RECT rc;
    GetClientRect(__nexa_g.hwnd, &rc);
    POINT tl;
    tl.x = rc.left;
    tl.y = rc.top;
    ClientToScreen(__nexa_g.hwnd, &tl);
    RECT outer;
    outer.left = tl.x;
    outer.top = tl.y;
    outer.right = tl.x + (rc.right - rc.left);
    outer.bottom = tl.y + (rc.bottom - rc.top);
    AdjustWindowRect(&outer, (DWORD)style, FALSE);
    SetWindowLongA(__nexa_g.hwnd, GWL_STYLE, style);
    // SWP_FRAMECHANGED is what makes Windows recompute the non-client area;
    // without it the old frame stays drawn until something else disturbs it.
    SetWindowPos(__nexa_g.hwnd, nullptr, outer.left, outer.top,
        outer.right - outer.left, outer.bottom - outer.top,
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    InvalidateRect(__nexa_g.hwnd, nullptr, FALSE);
    return __nexa_g.borderless;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    if (want == __nexa_g.borderless) return __nexa_g.borderless;
    __nexa_g.borderless = want;
    // NSWindowStyleMaskBorderless is 0, and a window whose mask is only that
    // answers NO to canBecomeKeyWindow -- which would cost the program its
    // keyboard. Keeping Resizable gives it a resize bar, which is the other
    // way AppKit says yes, and keeps the window resizable besides.
    NSUInteger style = want
        ? (NSWindowStyleMaskBorderless | NSWindowStyleMaskResizable)
        : (NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
           NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable);
    // Read the content rect under the old mask and put it back under the new
    // one: setStyleMask keeps the frame, so without this the content grows or
    // shrinks by the title bar.
    NSRect content = [__nexa_gfx_nswin contentRectForFrameRect:[__nexa_gfx_nswin frame]];
    [__nexa_gfx_nswin setStyleMask:style];
    [__nexa_gfx_nswin setFrame:[__nexa_gfx_nswin frameRectForContentRect:content] display:YES];
    if (__nexa_gfx_nsview) [__nexa_gfx_nswin makeFirstResponder:__nexa_gfx_nsview];
    [__nexa_gfx_nswin makeKeyAndOrderFront:nil];
    return __nexa_g.borderless;
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    if (want == __nexa_g.borderless) return __nexa_g.borderless;
    __nexa_g.borderless = want;
    // _MOTIF_WM_HINTS: five 32-bit fields, of which only the flags word and
    // the decorations word matter here. flags = 2 is MWM_HINTS_DECORATIONS,
    // "the decorations field is the one I am setting", and 0 decorations is
    // no frame at all. There is no _NET_WM equivalent -- every window manager
    // that can do this reads the Motif hint, twenty-five years on.
    Atom mh = XInternAtom(__nexa_g.dpy, "_MOTIF_WM_HINTS", False);
    struct { unsigned long flags, functions, decorations; long input_mode; unsigned long status; } hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.flags = 2;
    hints.decorations = want ? 0 : 1;
    XChangeProperty(__nexa_g.dpy, __nexa_g.win, mh, mh, 32, PropModeReplace,
        (const unsigned char*)&hints, 5);
    // Plenty of window managers reframe on the property change alone, but the
    // ones that read the hint only when they frame a window need the window
    // framed again. Unmapping and remapping is that, and it costs the good
    // ones a flicker -- which beats a window that keeps its frame on half the
    // desktops out there. The remap is a fresh placement as far as the window
    // manager is concerned, so the position is taken first and put back after.
    XWindowAttributes wa;
    std::memset(&wa, 0, sizeof(wa));
    if (XGetWindowAttributes(__nexa_g.dpy, __nexa_g.win, &wa) && wa.map_state != IsUnmapped) {
        int rx = 0;
        int ry = 0;
        Window child;
        XTranslateCoordinates(__nexa_g.dpy, __nexa_g.win, DefaultRootWindow(__nexa_g.dpy),
            0, 0, &rx, &ry, &child);
        // Taking the window down is also where its _NET_WM_STATE goes: EWMH
        // has a window manager forget the states of a window it stops
        // managing, so a remap that says nothing hands back a window that is
        // neither on top nor fullscreen however the program left it. Worse,
        // __nexa_g.ontop would still say 1, so gfx.ontop(1) would agree there
        // was nothing to do and the program would have no way back.
        //
        // What the flags say is therefore said again -- and said twice,
        // because the two halves land on different window managers. Setting
        // the property while the window is withdrawn is what a window manager
        // reads when it takes the window on at map time; the ClientMessages
        // after the remap are for the one that had already deleted that
        // property on its way out of managing the window, which it is free to
        // do after this property write and before the map.
        //
        // The flags are read rather than gfx.ontop and gfx.fullscreen called:
        // those two are sliced away in a program that does not name them, and
        // the flags are in __nexa_Gfx whether or not they are.
        long states[2];
        int nstates = 0;
        if (__nexa_g.ontop) {
            states[nstates++] = (long)XInternAtom(__nexa_g.dpy, "_NET_WM_STATE_ABOVE", False);
        }
        if (__nexa_g.fullscreen) {
            states[nstates++] = (long)XInternAtom(__nexa_g.dpy, "_NET_WM_STATE_FULLSCREEN", False);
        }
        Atom wm = nstates ? XInternAtom(__nexa_g.dpy, "_NET_WM_STATE", False) : (Atom)0;
        XUnmapWindow(__nexa_g.dpy, __nexa_g.win);
        // A list of atoms, so the property's type is the atom type itself --
        // XA_ATOM, which is 4 and predefined, no interning needed for it.
        if (nstates) {
            XChangeProperty(__nexa_g.dpy, __nexa_g.win, wm, XA_ATOM, 32, PropModeReplace,
                (const unsigned char*)states, nstates);
        }
        XMapWindow(__nexa_g.dpy, __nexa_g.win);
        XMoveWindow(__nexa_g.dpy, __nexa_g.win, rx, ry);
        for (int i = 0; i < nstates; i++) {
            XEvent ev;
            std::memset(&ev, 0, sizeof(ev));
            ev.xclient.type = ClientMessage;
            ev.xclient.window = __nexa_g.win;
            ev.xclient.message_type = wm;
            ev.xclient.format = 32;
            ev.xclient.data.l[0] = 1;              // _NET_WM_STATE_ADD
            ev.xclient.data.l[1] = states[i];
            ev.xclient.data.l[2] = 0;
            ev.xclient.data.l[3] = 1;
            XSendEvent(__nexa_g.dpy, DefaultRootWindow(__nexa_g.dpy), False,
                SubstructureRedirectMask | SubstructureNotifyMask, &ev);
        }
    }
    XFlush(__nexa_g.dpy);
    return __nexa_g.borderless;
#else
    __nexa_g.borderless = want;
    return __nexa_g.borderless;
#endif
}
)NEXA_GFX";
    if (need.ontop) out += R"NEXA_GFX(
// gfx.ontop: the window stays above other programs' windows, in gfx.fullscreen
// and gfx.borderless's argument shape -- 1 on, 0 back to ordinary stacking,
// and a negative argument reports the state without touching the window.
//
// What is reported is what the program asked for, not what the desktop did
// with it. None of the three platforms has an "am I above everything" to ask,
// and on X11 a window manager is free to ignore the request; there is no
// answer to hand back that would be more honest than the wish.
static int __nexa_gfx_ontop(int on) {
    if (!__nexa_g.ready) return 0;
    if (on < 0) return __nexa_g.ontop;
    int want = on ? 1 : 0;
#ifdef __EMSCRIPTEN__
    // A canvas has no other programs to be above -- the browser stacks the
    // page, and the page is the whole program. The state is still remembered
    // and handed back, the same way gfx.borderless does it, so a program that
    // toggles it reads what it asked for on every target it builds for.
    __nexa_g.ontop = want;
    return __nexa_g.ontop;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    if (want == __nexa_g.ontop) return __nexa_g.ontop;
    __nexa_g.ontop = want;
    // HWND_TOPMOST moves the window into the band that sits above every
    // ordinary window and sets WS_EX_TOPMOST with it; HWND_NOTOPMOST is the
    // way back down. Neither the position nor the size is this call's
    // business, and SWP_NOACTIVATE keeps the stacking change from stealing
    // the keyboard from whatever the user was typing into.
    SetWindowPos(__nexa_g.hwnd, want ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return __nexa_g.ontop;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    if (want == __nexa_g.ontop) return __nexa_g.ontop;
    __nexa_g.ontop = want;
    // A window's level is which pile it is stacked in. Floating is the level
    // AppKit keeps palettes and inspectors at: above every normal window,
    // including other applications', and below the ones the system reserves
    // for menus and alerts. Normal is where a window starts.
    [__nexa_gfx_nswin setLevel:(want ? NSFloatingWindowLevel : NSNormalWindowLevel)];
    return __nexa_g.ontop;
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    if (want == __nexa_g.ontop) return __nexa_g.ontop;
    __nexa_g.ontop = want;
    // The same _NET_WM_STATE ClientMessage gfx.fullscreen sends, with the
    // ABOVE state in place of the FULLSCREEN one. Unlike _MOTIF_WM_HINTS,
    // which gfx.borderless has to unmap and remap the window to get read,
    // this is a live toggle: EWMH says a window manager acts on the message
    // when it arrives, so there is nothing to make it look again.
    Atom wm = XInternAtom(__nexa_g.dpy, "_NET_WM_STATE", False);
    Atom above = XInternAtom(__nexa_g.dpy, "_NET_WM_STATE_ABOVE", False);
    XEvent ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = __nexa_g.win;
    ev.xclient.message_type = wm;
    ev.xclient.format = 32;
    // data.l[0] is _NET_WM_STATE_ADD (1) or _NET_WM_STATE_REMOVE (0), l[1] the
    // state being changed, l[2] a second state for the two-at-once form and so
    // unused here, and l[3] the source: 1 says a normal application asked.
    ev.xclient.data.l[0] = want ? 1 : 0;
    ev.xclient.data.l[1] = (long)above;
    ev.xclient.data.l[2] = 0;
    ev.xclient.data.l[3] = 1;
    // Addressed to the root window, because it is the window manager that has
    // to act on it, and the window manager is the root window's owner.
    XSendEvent(__nexa_g.dpy, DefaultRootWindow(__nexa_g.dpy), False,
        SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(__nexa_g.dpy);
    return __nexa_g.ontop;
#else
    __nexa_g.ontop = want;
    return __nexa_g.ontop;
#endif
}
)NEXA_GFX";
    if (need.transparent) out += R"NEXA_GFX(
// gfx.transparent: the window itself stops being there and only what the
// program drew is left, in gfx.borderless and gfx.ontop's argument shape --
// 1 on, 0 back to a solid window, and a negative argument reports the state
// without touching anything.
//
// What the toggle decides is what the fourth byte of a pixel gets written as
// from here on: gfx.clear writes 0 -- nothing drawn, nothing shown -- and a
// draw at gfx.alpha() below 255 lands translucent against whatever is behind
// the window rather than against the colour of a background nobody can see.
// So a window goes see-through at its next gfx.clear, not at this call: there
// is no telling, after the fact, which of the pixels already in the
// framebuffer the program meant and which it merely cleared.
//
// Whether the desktop can honour any of it is not asked and not reported. An
// X11 session with no compositor running draws the alpha channel however it
// likes, and the answer handed back here is what the program asked for, the
// same as for the other two.
static int __nexa_gfx_transparent(int on) {
    if (!__nexa_g.ready) return 0;
    if (on < 0) return __nexa_g.transparent;
    int want = on ? 1 : 0;
#ifdef __EMSCRIPTEN__
    __nexa_g.transparent = want;
    // A canvas composites over the page already; what stops the page showing
    // through is the opaque backdrop the canvas is given when the window
    // opens. putImageData writes the alpha straight through -- ImageData is
    // straight RGBA, the one place in this runtime where nothing has to be
    // premultiplied on the way out -- so taking the backdrop away is the whole
    // of it.
    EM_ASM(({
        var c = Module["canvas"] || document.getElementById("canvas");
        if (!c) return;
        c.style.background = $0 ? "transparent" : "#000";
    }), want);
    return __nexa_g.transparent;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    if (want == __nexa_g.transparent) return __nexa_g.transparent;
    __nexa_g.transparent = want;
    // WS_EX_LAYERED is what makes a window one the compositor draws from a
    // bitmap the program hands it, which is the only Win32 route where the
    // alpha of a pixel means anything. gfx.present does the handing; see
    // __nexa_gfx_present_alpha.
    LONG ex = GetWindowLongA(__nexa_g.hwnd, GWL_EXSTYLE);
    if (want) ex |= WS_EX_LAYERED;
    else ex &= ~(LONG)WS_EX_LAYERED;
    SetWindowLongA(__nexa_g.hwnd, GWL_EXSTYLE, ex);
    // Coming back down, the window has no painted content at all: the layered
    // bitmap *was* the paint, and dropping the style threw it away. Asking for
    // a repaint is what gives the ordinary path a frame to draw.
    if (!want) InvalidateRect(__nexa_g.hwnd, NULL, TRUE);
    return __nexa_g.transparent;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    if (want == __nexa_g.transparent) return __nexa_g.transparent;
    __nexa_g.transparent = want;
    // Two promises to stop making: the window's, that everything inside its
    // frame is painted, and the background colour it paints the rest with.
    // The view's own -- isOpaque -- answers from this flag and has already
    // changed; invalidateShadow is what stops the old shape's drop shadow
    // being drawn around a window that no longer has that shape.
    [__nexa_gfx_nswin setOpaque:(want ? NO : YES)];
    [__nexa_gfx_nswin setBackgroundColor:(want ? [NSColor clearColor]
                                              : [NSColor windowBackgroundColor])];
    [__nexa_gfx_nswin invalidateShadow];
    if (__nexa_gfx_nsview) [__nexa_gfx_nsview setNeedsDisplay:YES];
    return __nexa_g.transparent;
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    __nexa_g.transparent = want;
    // Nothing is asked of the server here. A visual is fixed when a window is
    // created, so the window this program opened already has an alpha channel
    // -- gfx.open took the 32-bit ARGB visual because this call is in the
    // program at all -- and all that is left for the toggle to decide is what
    // goes into it.
    return __nexa_g.transparent;
#else
    __nexa_g.transparent = want;
    return __nexa_g.transparent;
#endif
}
)NEXA_GFX";
    if (need.window) out += R"NEXA_GFX(
static std::string __nexa_gfx_title_get() {
    return __nexa_g.title;
}

static int __nexa_gfx_title_set(const std::string& s) {
    __nexa_g.title = s;
    if (!__nexa_g.ready) return 0;
#ifdef __EMSCRIPTEN__
    EM_ASM({ document.title = UTF8ToString($0); }, s.c_str());
    return 1;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    return SetWindowTextA(__nexa_g.hwnd, s.c_str()) ? 1 : 0;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    [__nexa_gfx_nswin setTitle:[NSString stringWithUTF8String:s.c_str()]];
    return 1;
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    XStoreName(__nexa_g.dpy, __nexa_g.win, s.c_str());
    XFlush(__nexa_g.dpy);
    return 1;
#else
    return 0;
#endif
}
)NEXA_GFX";
    if (need.cursor) out += R"NEXA_GFX(
// gfx.cursor: whether the OS draws a pointer over the window. on < 0 reports,
// anything else sets and reports back what it set. The answer is kept in
// __nexa_g.cursor rather than asked of the platform, because two of the four
// backends cannot be asked.
static int __nexa_gfx_cursor(int on) {
    if (!__nexa_g.ready) return 0;
    if (on < 0) return __nexa_g.cursor;
    int want = on ? 1 : 0;
#ifdef __EMSCRIPTEN__
    EM_ASM(({
        var c = Module['canvas'] || document.getElementById('canvas');
        if (c) c.style.cursor = $0 ? "" : "none";
    }), want);
    __nexa_g.cursor = want;
    return __nexa_g.cursor;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    // The class cursor, not ShowCursor: ShowCursor is a per-thread counter
    // that goes wrong the moment it is unbalanced, while the class cursor is
    // simply what Windows draws over this window and nothing else. SetCursor
    // makes it take effect now rather than at the next mouse move.
    HCURSOR c = want ? LoadCursorA(nullptr, IDC_ARROW) : nullptr;
    SetClassLongPtrA(__nexa_g.hwnd, GCLP_HCURSOR, (LONG_PTR)c);
    SetCursor(c);
    __nexa_g.cursor = want;
    return __nexa_g.cursor;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    // NSCursor's hide/unhide is a counter, so it is moved only when the state
    // really changes -- two gfx.cursor(0) calls must not take two unhides to
    // undo.
    if (want != __nexa_g.cursor) {
        if (want) [NSCursor unhide];
        else [NSCursor hide];
        __nexa_g.cursor = want;
    }
    return __nexa_g.cursor;
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    if (want) {
        XUndefineCursor(__nexa_g.dpy, __nexa_g.win);
    } else {
        if (!__nexa_g.blank_cursor) {
            // A 1x1 all-zero bitmap used as both the shape and its mask is a
            // cursor with nothing in it, which is how X11 spells "hidden".
            char none[1] = {0};
            __nexa_g.blank_pixmap = XCreateBitmapFromData(__nexa_g.dpy, __nexa_g.win, none, 1, 1);
            XColor black;
            std::memset(&black, 0, sizeof(black));
            __nexa_g.blank_cursor = XCreatePixmapCursor(__nexa_g.dpy,
                __nexa_g.blank_pixmap, __nexa_g.blank_pixmap, &black, &black, 0, 0);
        }
        if (!__nexa_g.blank_cursor) return __nexa_g.cursor;
        XDefineCursor(__nexa_g.dpy, __nexa_g.win, __nexa_g.blank_cursor);
    }
    XFlush(__nexa_g.dpy);
    __nexa_g.cursor = want;
    return __nexa_g.cursor;
#else
    (void)want;
    return 0;
#endif
}

// Hands the cursor back when the window goes away: a program that hid it must
// not leave the user's pointer missing, and the X11 cursor is ours to free.
static void __nexa_gfx_cursor_reset() {
#ifdef __EMSCRIPTEN__
    if (!__nexa_g.cursor) {
        EM_ASM({
            var c = Module['canvas'] || document.getElementById('canvas');
            if (c) c.style.cursor = "";
        });
    }
#elif defined(_WIN32)
    if (!__nexa_g.cursor && __nexa_g.hwnd) {
        HCURSOR c = LoadCursorA(nullptr, IDC_ARROW);
        SetClassLongPtrA(__nexa_g.hwnd, GCLP_HCURSOR, (LONG_PTR)c);
        SetCursor(c);
    }
#elif defined(__APPLE__)
    if (!__nexa_g.cursor) [NSCursor unhide];
#elif defined(__linux__)
    if (__nexa_g.dpy) {
        if (__nexa_g.blank_cursor) XFreeCursor(__nexa_g.dpy, __nexa_g.blank_cursor);
        if (__nexa_g.blank_pixmap) XFreePixmap(__nexa_g.dpy, __nexa_g.blank_pixmap);
    }
    __nexa_g.blank_cursor = 0;
    __nexa_g.blank_pixmap = 0;
#endif
    __nexa_g.cursor = 1;
}
)NEXA_GFX";
    // gfx.close() and gfx.poll() are core and reach the mixer and the audio
    // shutdown whether or not this program plays a sound. Nothing is declared
    // for them here: the sound stack is emitted ahead of this runtime, so when
    // there is one its definitions already precede every caller, and when there
    // is not, soundHooksCpp has written the empty stubs. Both of those are one
    // decision for the whole program rather than one per module, which is what
    // keeps a program that uses gfx and gfx3d together from getting two.
    out += R"NEXA_GFX(
static void __nexa_gfx_close() {
    __nexa_gfx_sound_reset();
    __nexa_gfx_audio_close();
    __nexa_g.closed = 1;
    __nexa_gfx_free();
}
)NEXA_GFX";
    // Turns everything the backends accumulated since the last gfx.poll() into
    // the values gfx.wheel()/gfx.wheel_x()/gfx.typed() report for this frame.
    // Whole notches are published and the fraction is carried forward.
    //
    // Like gfx.key and gfx.mouse, this input is only visible while the window
    // has focus: anything that arrived while it did not is dropped rather than
    // queued up to land in the program's lap the moment it comes back.
    if (wantPublish) {
        out += R"NEXA_GFX(
static void __nexa_gfx_input_publish() {
    if (!__nexa_gfx_has_focus()) {
)NEXA_GFX";
        if (need.wheel) out += R"NEXA_GFX(        __nexa_g.wheel_acc_x = 0.0;
        __nexa_g.wheel_acc_y = 0.0;
        __nexa_g.wheel_x = 0;
        __nexa_g.wheel_y = 0;
)NEXA_GFX";
        if (need.typed) out += R"NEXA_GFX(        __nexa_g.type_acc.clear();
        __nexa_g.type_buf.clear();
)NEXA_GFX";
        out += R"NEXA_GFX(        return;
    }
)NEXA_GFX";
        if (need.wheel) out += R"NEXA_GFX(    int nx = (int)__nexa_g.wheel_acc_x;   // truncates toward zero
    int ny = (int)__nexa_g.wheel_acc_y;
    __nexa_g.wheel_acc_x -= (double)nx;
    __nexa_g.wheel_acc_y -= (double)ny;
    __nexa_g.wheel_x = nx;
    __nexa_g.wheel_y = ny;
)NEXA_GFX";
        if (need.typed) out += R"NEXA_GFX(    __nexa_g.type_buf.swap(__nexa_g.type_acc);
    __nexa_g.type_acc.clear();
)NEXA_GFX";
        out += "}\n";
    }
    // std/ui is drawn and read between the polls: the poll hands it the input,
    // present lets it draw what goes over everything (an open dropdown).
    if (need.ui) out += R"NEXA_GFX(
static void __nexa_ui_after_poll();
static void __nexa_ui_before_present();
)NEXA_GFX";
    out += R"NEXA_GFX(
static void __nexa_gfx_poll() {
    // Ahead of the window check on purpose: the audio stream is not owned by
    // the window, so a program that plays a sound without opening one still
    // gets its mixer topped up by the poll loop.
    __nexa_gfx_mix_pump();
)NEXA_GFX";
    // Ahead of the window check for the same reason: a gamepad is not the
    // window's either.
    if (need.pad) out += "    __nexa_gfx_pad_frame();\n";
    out += R"NEXA_GFX(    if (!__nexa_g.ready) return;
#ifdef _WIN32
    MSG msg;
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) __nexa_g.closed = 1;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    if (__nexa_g.hwnd && !IsWindow(__nexa_g.hwnd)) __nexa_g.closed = 1;
#elif defined(__APPLE__)
    @autoreleasepool {
        NSEvent* ev;
        while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny
            untilDate:[NSDate distantPast]
            inMode:NSDefaultRunLoopMode
            dequeue:YES])) {
)NEXA_GFX";
    // Cocoa hands the whole queue over one event at a time and the runtime
    // passes each one straight back to AppKit; the only reason to look at one
    // on the way past is to collect from it. A program that reads neither the
    // wheel nor typed text does not ask what kind of event it is.
    if (wantPublish) out += "            NSEventType et = [ev type];\n";
    if (need.wheel) out += R"NEXA_GFX(            if (et == NSEventTypeScrollWheel) {
                // A trackpad reports pixels ("precise deltas"); a wheel reports
                // whole lines. Scale the former into the same notch unit.
                double s = [ev hasPreciseScrollingDeltas] ? 0.1 : 1.0;
                __nexa_gfx_wheel_add((double)[ev scrollingDeltaX] * s,
                                     (double)[ev scrollingDeltaY] * s);
            }
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(            if (et == NSEventTypeKeyDown) {
                // -characters has already applied shift and the layout. Function
                // keys arrive here too, as private-use code points, and the
                // printable filter in the push helper drops them. Auto-repeat is
                // deliberately not filtered: holding a key types it again, which
                // is what X11 and Win32 do and what a text field wants.
                NSString* chars = [ev characters];
                if (chars) __nexa_gfx_type_push_utf8([chars UTF8String], -1);
            }
)NEXA_GFX";
    if (need.ui) out += R"NEXA_GFX(            if (et == NSEventTypeLeftMouseDown) __nexa_ui_ev_down++;
            if (et == NSEventTypeLeftMouseUp) __nexa_ui_ev_up++;
            if (et == NSEventTypeKeyDown) {
                int k = -1;
                switch ([ev keyCode]) {
                    case 51: k = 0; break;
                    case 117: k = 1; break;
                    case 123: k = 2; break;
                    case 124: k = 3; break;
                    case 36: case 76: k = 4; break;
                    case 53: k = 5; break;
                    case 48: k = 6; break;
                    case 115: k = 7; break;
                    case 119: k = 8; break;
                    case 126: k = 9; break;
                    case 125: k = 10; break;
                    default: break;
                }
                if (k >= 0) __nexa_ui_key_ev(k);
            }
)NEXA_GFX";
    out += R"NEXA_GFX(            [NSApp sendEvent:ev];
        }
    }
#elif defined(__linux__)
    while (__nexa_g.dpy && XPending(__nexa_g.dpy)) {
        XEvent ev;
        XNextEvent(__nexa_g.dpy, &ev);
        if (ev.type == ClientMessage && (int)ev.xclient.data.l[0] == __nexa_g.wm_delete) __nexa_g.closed = 1;
        if (ev.type == DestroyNotify) __nexa_g.closed = 1;
)NEXA_GFX";
    if (need.ui) out += R"NEXA_GFX(        if (ev.type == ButtonPress && ev.xbutton.button == Button1) __nexa_ui_ev_down++;
        if (ev.type == ButtonRelease && ev.xbutton.button == Button1) __nexa_ui_ev_up++;
        if (ev.type == KeyPress) {
            int k = -1;
            switch (XLookupKeysym(&ev.xkey, 0)) {
                case XK_BackSpace: k = 0; break;
                case XK_Delete: case XK_KP_Delete: k = 1; break;
                case XK_Left: case XK_KP_Left: k = 2; break;
                case XK_Right: case XK_KP_Right: k = 3; break;
                case XK_Return: case XK_KP_Enter: k = 4; break;
                case XK_Escape: k = 5; break;
                case XK_Tab: k = 6; break;
                case XK_Home: case XK_KP_Home: k = 7; break;
                case XK_End: case XK_KP_End: k = 8; break;
                case XK_Up: k = 9; break;
                case XK_Down: k = 10; break;
                default: break;
            }
            if (k >= 0) __nexa_ui_key_ev(k);
        }
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(        if (ev.type == ButtonPress) {
            // X11 sends scrolling as button clicks: 4/5 are up/down and 6/7 are
            // left/right. The matching ButtonRelease is ignored so one click of
            // the wheel counts once.
            switch (ev.xbutton.button) {
                case 4: __nexa_gfx_wheel_add(0.0, 1.0); break;
                case 5: __nexa_gfx_wheel_add(0.0, -1.0); break;
                case 6: __nexa_gfx_wheel_add(-1.0, 0.0); break;
                case 7: __nexa_gfx_wheel_add(1.0, 0.0); break;
                default: break;
            }
        }
)NEXA_GFX";
    if (need.typed) out += R"NEXA_GFX(        if (ev.type == KeyPress) {
            // XLookupString applies shift and the layout, but only reaches
            // Latin-1: scripts beyond it need an input method, which the
            // runtime does not open (it would mean changing the process locale).
            char buf[32];
            KeySym ks = 0;
            int n = XLookupString(&ev.xkey, buf, (int)sizeof(buf), &ks, nullptr);
            if (n > 0) __nexa_gfx_type_push_latin1(buf, n);
        }
)NEXA_GFX";
    out += R"NEXA_GFX(    }
#endif
)NEXA_GFX";
    // The browser hands a dropped or picked file over through the page, so the
    // path has to be fetched from it rather than arriving as an event: this is
    // the browser's half of the collection side, and goes with the rest of it.
    if (need.drop) out += R"NEXA_GFX(#ifdef __EMSCRIPTEN__
    {
        char buf[1024];
        int got = EM_ASM_INT(({
            var p = Module["nexaDropPath"] || "";
            if (!p.length) return 0;
            stringToUTF8(p, $0, $1);
            Module["nexaDropPath"] = "";
            return 1;
        }), buf, 1024);
        if (got) __nexa_g.drop_path = buf;
    }
#endif
)NEXA_GFX";
    if (need.mouse) out += "    __nexa_gfx_mouse_refresh();\n";
    if (need.keyEdge) out += "    __nexa_gfx_key_snapshot();\n";
    if (wantPublish) out += "    __nexa_gfx_input_publish();\n";
    if (need.ui) out += "    __nexa_ui_after_poll();\n";
    out += R"NEXA_GFX(}

static int __nexa_gfx_closed() {
    return __nexa_g.closed;
}
)NEXA_GFX";
    // Where the pointer is and which buttons are down, asked of the window
    // system rather than remembered from an event: Win32, Cocoa and X11 all
    // answer the question directly, so the only backend that has to be told is
    // the browser, whose callbacks call __nexa_gfx_mouse_apply instead.
    if (need.mouse) out += R"NEXA_GFX(
static void __nexa_gfx_mouse_refresh() {
    if (!__nexa_g.ready) return;
#ifdef _WIN32
    if (!__nexa_g.hwnd) return;
    if (!__nexa_gfx_has_focus()) {
        __nexa_gfx_mouse_apply(0, 0, 0, 0, 0, 0);
        return;
    }
    POINT p;
    if (!GetCursorPos(&p)) return;
    if (!ScreenToClient(__nexa_g.hwnd, &p)) return;
    RECT rc;
    if (!GetClientRect(__nexa_g.hwnd, &rc)) return;
    int ox = 0, oy = 0;
    int inside = __nexa_gfx_map_mouse((int)p.x, (int)p.y, (int)rc.right, (int)rc.bottom, &ox, &oy);
    int swap = GetSystemMetrics(SM_SWAPBUTTON);
    int leftVk = swap ? VK_RBUTTON : VK_LBUTTON;
    int rightVk = swap ? VK_LBUTTON : VK_RBUTTON;
    int left = (GetAsyncKeyState(leftVk) & 0x8000) ? 1 : 0;
    int right = (GetAsyncKeyState(rightVk) & 0x8000) ? 1 : 0;
    int middle = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) ? 1 : 0;
    __nexa_gfx_mouse_apply(ox, oy, inside, left, middle, right);
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return;
    NSPoint s = [NSEvent mouseLocation];
    NSRect wr = [__nexa_gfx_nswin frame];
    NSRect cr = [__nexa_gfx_nswin contentRectForFrameRect:wr];
    int cw = (int)cr.size.width;
    int ch = (int)cr.size.height;
    int px = (int)(s.x - cr.origin.x);
    int py = (int)(cr.size.height - (s.y - cr.origin.y));
    int ox = 0, oy = 0;
    int inside = __nexa_gfx_map_mouse(px, py, cw, ch, &ox, &oy);
    NSUInteger bt = [NSEvent pressedMouseButtons];
    __nexa_gfx_mouse_apply(ox, oy, inside, (bt & 1) != 0, (bt & 4) != 0, (bt & 2) != 0);
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return;
    Window root = 0, child = 0;
    int rx = 0, ry = 0, wx = 0, wy = 0;
    unsigned mask = 0;
    if (!XQueryPointer(__nexa_g.dpy, __nexa_g.win, &root, &child, &rx, &ry, &wx, &wy, &mask)) return;
    XWindowAttributes wa;
    if (!XGetWindowAttributes(__nexa_g.dpy, __nexa_g.win, &wa)) return;
    int ox = 0, oy = 0;
    int inside = __nexa_gfx_map_mouse(wx, wy, wa.width, wa.height, &ox, &oy);
    __nexa_gfx_mouse_apply(ox, oy, inside,
        (mask & Button1Mask) != 0, (mask & Button2Mask) != 0, (mask & Button3Mask) != 0);
#endif
}
)NEXA_GFX";
    if (need.mouse) out += R"NEXA_GFX(
static int __nexa_gfx_mouse_x() {
    if (!__nexa_g.ready) return 0;
    __nexa_gfx_mouse_refresh();
    return __nexa_g.mx;
}

static int __nexa_gfx_mouse_y() {
    if (!__nexa_g.ready) return 0;
    __nexa_gfx_mouse_refresh();
    return __nexa_g.my;
}

static int __nexa_gfx_mouse(const std::string& name) {
    if (!__nexa_g.ready) return 0;
    __nexa_gfx_mouse_refresh();
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (s == "left" || s == "lmb" || s == "l") return __nexa_g.mlb;
    if (s == "right" || s == "rmb" || s == "r") return __nexa_g.mrb;
    if (s == "middle" || s == "mmb" || s == "m") return __nexa_g.mmb;
    return 0;
}
)NEXA_GFX";
    // --- framebuffer rasterizers --------------------------------------------
    //
    // Everything in the chunks that follow reaches the screen only through
    // __nexa_g.fb / __nexa_gfx_put: no window handle, no display connection, no
    // platform call. That is what lets Tests/gfx_shapes_cases.sh lift them out
    // of this header and unit-test the shapes against a stub framebuffer on a
    // machine with no display and no X11 development headers.
    //
    // Each one is bracketed by a [nexa:rasterizers-*] pair sitting on the glue
    // lines either side of the raw literal, so the test's awk lifts the union
    // of the chunk bodies and none of the glue. Keep window, audio and image
    // code out of them, keep the markers spelled exactly as they are, put the
    // begin marker before the `R"NEXA_GFX(` rather than after it -- anything
    // after it lands in the emitted program -- and never spell a marker out in
    // full inside a literal, which would switch the lift on in the middle of a
    // comment. The test fails loudly if it cannot find what it needs.
    //
    // Three more marker pairs further down do the same job for the code that
    // needs the image store or the filesystem and so cannot live in these
    // chunks -- [nexa:imgstore-*] (the loaded-image table), [nexa:blit-*] (the
    // blit itself) and [nexa:screenshot-*] (gfx.save). Tests/gfx_alpha_cases.sh
    // lifts all four.
    out += R"NEXA_GFX(
// --- framebuffer rasterizers ------------------------------------------------
)NEXA_GFX";
    out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// The four-byte write every draw ends at, in the platform's channel order. The
// fourth byte is the pixel's own alpha: how much of the pixel is the program's
// and how much of it is whatever is behind the window. It is 255 -- all of it
// is the program's -- in every program that never says gfx.transparent, which
// is why it was a constant here for as long as there was no such call.
//
// Held straight, not premultiplied: gfx.get, gfx.save and every blend read
// these bytes back as colours, and a colour that has been scaled by its own
// alpha is no longer the colour that was drawn. The present paths premultiply
// on the way out, where the OS asks for it.
static void __nexa_gfx_put4(int i, unsigned char R, unsigned char G, unsigned char B, unsigned char A) {
#ifdef _WIN32
    __nexa_g.fb[i + 0] = B;
    __nexa_g.fb[i + 1] = G;
    __nexa_g.fb[i + 2] = R;
    __nexa_g.fb[i + 3] = A;
#else
    __nexa_g.fb[i + 0] = R;
    __nexa_g.fb[i + 1] = G;
    __nexa_g.fb[i + 2] = B;
    __nexa_g.fb[i + 3] = A;
#endif
}

// An opaque draw covers what was under it whatever that was, see-through
// included: drawing on a transparent window is how a pixel stops being
// see-through.
static void __nexa_gfx_put(int i, unsigned char R, unsigned char G, unsigned char B) {
    __nexa_gfx_put4(i, R, G, B, 255);
}

// The global draw alpha behind gfx.alpha(). 255 -- the default, and what
// gfx.open() puts it back to -- means every draw below takes the opaque path
// in __nexa_gfx_put_a and writes exactly the bytes it always has.
static int __nexa_gfx_alpha_v = 255;
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.alpha || need.blit || need.blitRot) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static int __nexa_gfx_alpha_get() {
    return __nexa_gfx_alpha_v;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static int __nexa_gfx_alpha_set(int a) {
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    __nexa_gfx_alpha_v = a;
    return a;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantPutA) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Source-over blend of one pixel, in integers: dst = (src*A + dst*(255-A))/255,
// rounded to nearest. A == 255 is the plain opaque write and A == 0 leaves the
// pixel untouched, so both ends of the range cost nothing extra.
//
// That formula is the whole story only while the destination is opaque, which
// it is in every program that never says gfx.transparent. Once a pixel can be
// partly see-through the destination has an alpha of its own, and what a blend
// has to produce is a pixel that is still partly see-through: half-covering a
// window's transparent background with red has to give translucent red against
// the desktop, not red mixed with the colour of a background nobody can see.
// So the general case blends the alphas too, and divides the colours out by
// the alpha that came of it -- because these bytes are a straight colour, not
// a premultiplied one.
static void __nexa_gfx_put_a(int i, unsigned char R, unsigned char G, unsigned char B, unsigned char A) {
    if (!__nexa_g.fb || A == 0) return;
    if (A == 255) {
        __nexa_gfx_put(i, R, G, B);
        return;
    }
    unsigned char* d = __nexa_g.fb + i;
    int da = d[3];
    if (da == 255) {
#ifdef _WIN32
        d[0] = (unsigned char)((B * A + d[0] * (255 - A) + 127) / 255);
        d[1] = (unsigned char)((G * A + d[1] * (255 - A) + 127) / 255);
        d[2] = (unsigned char)((R * A + d[2] * (255 - A) + 127) / 255);
#else
        d[0] = (unsigned char)((R * A + d[0] * (255 - A) + 127) / 255);
        d[1] = (unsigned char)((G * A + d[1] * (255 - A) + 127) / 255);
        d[2] = (unsigned char)((B * A + d[2] * (255 - A) + 127) / 255);
#endif
        return;
    }
    // out_a = A + da*(255-A)/255, and out_c = (c*A*255 + d*da*(255-A)) / den
    // with den = A*255 + da*(255-A) -- the same two sums, since the 255s that
    // scale them cancel. den is never 0: A == 0 went back above, so the first
    // term alone is at least 255. Over an opaque destination this is the
    // formula above again, and over an empty one it is the drawn colour
    // untouched at the drawn alpha, which is what makes a translucent shape on
    // a cleared transparent window translucent against the desktop.
    int den = A * 255 + da * (255 - A);
    int keep = da * (255 - A);
    int half = den / 2;
#ifdef _WIN32
    d[0] = (unsigned char)((B * A * 255 + d[0] * keep + half) / den);
    d[1] = (unsigned char)((G * A * 255 + d[1] * keep + half) / den);
    d[2] = (unsigned char)((R * A * 255 + d[2] * keep + half) / den);
#else
    d[0] = (unsigned char)((R * A * 255 + d[0] * keep + half) / den);
    d[1] = (unsigned char)((G * A * 255 + d[1] * keep + half) / den);
    d[2] = (unsigned char)((B * A * 255 + d[2] * keep + half) / den);
#endif
    d[3] = (unsigned char)((den + 127) / 255);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantDraw) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Every shape puts its pixels down through here, which is what makes the
// global alpha apply to all of them without a rasterizer having to know it
// exists. Two consequences worth knowing, both documented in SYNTAX/Modules.txt:
// gfx.clear does NOT go through here (clearing is a reset, not a draw), and a
// shape that covers a pixel twice -- the corners of a triangle outline, the
// joins of a thick line -- blends that pixel twice at alpha < 255.
static void __nexa_gfx_draw(int i, unsigned char R, unsigned char G, unsigned char B) {
    __nexa_gfx_put_a(i, R, G, B, (unsigned char)__nexa_gfx_alpha_v);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_clear(int r, int g, int b) {
    if (!__nexa_g.fb) return;
    unsigned char R = (unsigned char)(r < 0 ? 0 : (r > 255 ? 255 : r));
    unsigned char G = (unsigned char)(g < 0 ? 0 : (g > 255 ? 255 : g));
    unsigned char B = (unsigned char)(b < 0 ? 0 : (b > 255 ? 255 : b));
    // A clear is what says "nothing here is drawn yet", and on a see-through
    // window nothing-drawn is what the desktop shows through -- so with
    // gfx.transparent on, a clear makes the whole window disappear. The colour
    // is still written, and is still what gfx.get and gfx.save report: it is
    // the colour the window would have been, kept for the pixels that get
    // drawn back over.
    unsigned char A = __nexa_g.transparent ? (unsigned char)0 : (unsigned char)255;
    int n = __nexa_g.w * __nexa_g.h;
    for (int i = 0; i < n; i++) __nexa_gfx_put4(i * 4, R, G, B, A);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.plot) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_plot(int x, int y, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    if (x < 0 || y < 0 || x >= __nexa_g.w || y >= __nexa_g.h) return;
    unsigned char R = (unsigned char)(r < 0 ? 0 : (r > 255 ? 255 : r));
    unsigned char G = (unsigned char)(g < 0 ? 0 : (g > 255 ? 255 : g));
    unsigned char B = (unsigned char)(b < 0 ? 0 : (b > 255 ? 255 : b));
    __nexa_gfx_draw((y * __nexa_g.w + x) * 4, R, G, B);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantGet) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static int __nexa_gfx_get(int x, int y) {
    if (!__nexa_g.fb || !(__nexa_g.ready || __nexa_g.overlay)) return -1;
    if (x < 0 || y < 0 || x >= __nexa_g.w || y >= __nexa_g.h) return -1;
    const unsigned char* p = __nexa_g.fb + ((size_t)y * (size_t)__nexa_g.w + (size_t)x) * 4;
#ifdef _WIN32
    int r = p[2];
    int g = p[1];
    int b = p[0];
#else
    int r = p[0];
    int g = p[1];
    int b = p[2];
#endif
    return (r << 16) | (g << 8) | b;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantU8) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static unsigned char __nexa_gfx_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (unsigned char)v;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_fill(int x, int y, int w, int h, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    if (w < 1 || h < 1) return;
    int x0 = x;
    int y0 = y;
    int x1 = x + w;
    int y1 = y + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > __nexa_g.w) x1 = __nexa_g.w;
    if (y1 > __nexa_g.h) y1 = __nexa_g.h;
    if (x0 >= x1 || y0 >= y1) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    for (int yy = y0; yy < y1; yy++) {
        int row = yy * __nexa_g.w;
        for (int xx = x0; xx < x1; xx++) {
            __nexa_gfx_draw((row + xx) * 4, R, G, B);
        }
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantLine) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static int __nexa_gfx_outcode(int x, int y) {
    int c = 0;
    if (x < 0) c |= 1;
    else if (x >= __nexa_g.w) c |= 2;
    if (y < 0) c |= 4;
    else if (y >= __nexa_g.h) c |= 8;
    return c;
}

static int __nexa_gfx_clip_line(int* x0, int* y0, int* x1, int* y1) {
    if (__nexa_g.w < 1 || __nexa_g.h < 1) return 0;
    int xmin = 0, ymin = 0, xmax = __nexa_g.w - 1, ymax = __nexa_g.h - 1;
    int c0 = __nexa_gfx_outcode(*x0, *y0);
    int c1 = __nexa_gfx_outcode(*x1, *y1);
    for (;;) {
        if (!(c0 | c1)) return 1;
        if (c0 & c1) return 0;
        int c = c0 ? c0 : c1;
        int dx = *x1 - *x0;
        int dy = *y1 - *y0;
        long long x = 0, y = 0;
        if (c & 8) {
            x = (long long)*x0 + (dy != 0 ? (long long)dx * (ymax - *y0) / dy : 0);
            y = ymax;
        } else if (c & 4) {
            x = (long long)*x0 + (dy != 0 ? (long long)dx * (ymin - *y0) / dy : 0);
            y = ymin;
        } else if (c & 2) {
            y = (long long)*y0 + (dx != 0 ? (long long)dy * (xmax - *x0) / dx : 0);
            x = xmax;
        } else {
            y = (long long)*y0 + (dx != 0 ? (long long)dy * (xmin - *x0) / dx : 0);
            x = xmin;
        }
        if (x < -2147483647ll) x = -2147483647ll;
        if (x > 2147483647ll) x = 2147483647ll;
        if (y < -2147483647ll) y = -2147483647ll;
        if (y > 2147483647ll) y = 2147483647ll;
        if (c == c0) {
            *x0 = (int)x;
            *y0 = (int)y;
            c0 = __nexa_gfx_outcode(*x0, *y0);
        } else {
            *x1 = (int)x;
            *y1 = (int)y;
            c1 = __nexa_gfx_outcode(*x1, *y1);
        }
    }
}

static void __nexa_gfx_line(int x0, int y0, int x1, int y1, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    if (!__nexa_gfx_clip_line(&x0, &y0, &x1, &y1)) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    int dx = x1 - x0;
    if (dx < 0) dx = -dx;
    int dy = y1 - y0;
    if (dy < 0) dy = -dy;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    int x = x0;
    int y = y0;
    for (;;) {
        if (x >= 0 && y >= 0 && x < __nexa_g.w && y < __nexa_g.h) {
            __nexa_gfx_draw((y * __nexa_g.w + x) * 4, R, G, B);
        }
        if (x == x1 && y == y1) break;
        int e2 = err + err;
        if (e2 > -dy) { err -= dy; x += sx; }
        if (e2 < dx) { err += dx; y += sy; }
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantSpan) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// One horizontal run, both ends inclusive, clipped to the framebuffer. Every
// shape below is drawn as a stack of these, so clipping lives in one place and
// a shape whose coordinates are millions of pixels off screen costs nothing
// beyond the rows the framebuffer actually has.
static void __nexa_gfx_span(long long y, long long xa, long long xb,
                            unsigned char R, unsigned char G, unsigned char B) {
    if (!__nexa_g.fb) return;
    if (y < 0 || y >= (long long)__nexa_g.h) return;
    if (xa < 0) xa = 0;
    if (xb > (long long)__nexa_g.w - 1) xb = (long long)__nexa_g.w - 1;
    if (xa > xb) return;
    long long row = y * (long long)__nexa_g.w;
    for (long long x = xa; x <= xb; x++) __nexa_gfx_draw((int)((row + x) * 4), R, G, B);
}

// Rows of the framebuffer a shape spanning [ya, yb] can actually touch.
static void __nexa_gfx_row_range(long long ya, long long yb, long long* first, long long* last) {
    if (ya < 0) ya = 0;
    if (yb > (long long)__nexa_g.h - 1) yb = (long long)__nexa_g.h - 1;
    *first = ya;
    *last = yb;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Rectangle outline: the border of the pixels gfx.fill would have filled, so
// gfx.rect and gfx.fill agree on which pixels a rectangle covers. Negative
// w/h flip the same way, and the arithmetic is done in 64 bits because
// x + w is allowed to run past INT_MAX (it is clipped, not drawn).
static void __nexa_gfx_rect(int x, int y, int w, int h, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    long long x0 = x, y0 = y, ww = w, hh = h;
    if (ww < 0) { x0 += ww; ww = -ww; }
    if (hh < 0) { y0 += hh; hh = -hh; }
    if (ww < 1 || hh < 1) return;
    long long x1 = x0 + ww - 1;
    long long y1 = y0 + hh - 1;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    __nexa_gfx_span(y0, x0, x1, R, G, B);
    if (y1 != y0) __nexa_gfx_span(y1, x0, x1, R, G, B);
    long long first, last;
    __nexa_gfx_row_range(y0 + 1, y1 - 1, &first, &last);
    for (long long yy = first; yy <= last; yy++) {
        __nexa_gfx_span(yy, x0, x0, R, G, B);
        if (x1 != x0) __nexa_gfx_span(yy, x1, x1, R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantEllipse) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Half width of the ellipse (rx, ry) on the row dy away from its centre, or -1
// when that row misses the ellipse entirely. Rows are sampled at their centre,
// so a radius of 0 is one pixel and rx == ry gives a circle.
static long long __nexa_gfx_ellipse_halfwidth(long long dy, long long rx, long long ry) {
    if (rx < 0 || ry < 0) return -1;
    if (dy < 0) dy = -dy;
    if (dy > ry) return -1;
    if (ry == 0) return rx;
    double t = 1.0 - ((double)dy * (double)dy) / ((double)ry * (double)ry);
    if (t < 0.0) t = 0.0;
    return (long long)((double)rx * std::sqrt(t));
}

// Radii are clamped well above any drawable size (the framebuffer itself tops
// out at 4096) purely so the double arithmetic above stays exact.
static long long __nexa_gfx_radius(int v) {
    if (v < 0) return -1;
    return v > 1048576 ? 1048576 : (long long)v;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_fill_ellipse(int cx, int cy, int rx, int ry, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    long long RX = __nexa_gfx_radius(rx);
    long long RY = __nexa_gfx_radius(ry);
    if (RX < 0 || RY < 0) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    long long first, last;
    __nexa_gfx_row_range((long long)cy - RY, (long long)cy + RY, &first, &last);
    for (long long y = first; y <= last; y++) {
        long long hw = __nexa_gfx_ellipse_halfwidth(y - (long long)cy, RX, RY);
        if (hw < 0) continue;
        __nexa_gfx_span(y, (long long)cx - hw, (long long)cx + hw, R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantEllipseRuns) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// The ellipse outline on one row, as the one or two runs it covers there.
// Outline means the pixels of the filled ellipse that the two neighbouring
// rows do not both cover: where the curve is flat (top and bottom) that is a
// single long run, where it is steep it is the two end pixels, which is what
// keeps the ring connected without a second rasterization pass. Returns how
// many of xa[]/xb[] were filled in: 0 when the row misses the ellipse.
static int __nexa_gfx_ellipse_runs(long long dy, long long RX, long long RY, long long cx,
                                   long long* xa, long long* xb) {
    long long hw = __nexa_gfx_ellipse_halfwidth(dy, RX, RY);
    if (hw < 0) return 0;
    long long up = __nexa_gfx_ellipse_halfwidth(dy - 1, RX, RY);
    long long down = __nexa_gfx_ellipse_halfwidth(dy + 1, RX, RY);
    long long inner = up < down ? up : down;
    if (inner > hw - 1) inner = hw - 1;
    if (inner < 0) {
        xa[0] = cx - hw;
        xb[0] = cx + hw;
        return 1;
    }
    xa[0] = cx - hw;
    xb[0] = cx - inner - 1;
    xa[1] = cx + inner + 1;
    xb[1] = cx + hw;
    return 2;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesOutline) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_ellipse(int cx, int cy, int rx, int ry, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    long long RX = __nexa_gfx_radius(rx);
    long long RY = __nexa_gfx_radius(ry);
    if (RX < 0 || RY < 0) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    long long first, last;
    __nexa_gfx_row_range((long long)cy - RY, (long long)cy + RY, &first, &last);
    for (long long y = first; y <= last; y++) {
        long long xa[2], xb[2];
        int n = __nexa_gfx_ellipse_runs(y - (long long)cy, RX, RY, (long long)cx, xa, xb);
        for (int i = 0; i < n; i++) __nexa_gfx_span(y, xa[i], xb[i], R, G, B);
    }
}

static void __nexa_gfx_circle(int cx, int cy, int rad, int r, int g, int b) {
    __nexa_gfx_ellipse(cx, cy, rad, rad, r, g, b);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_fill_circle(int cx, int cy, int rad, int r, int g, int b) {
    __nexa_gfx_fill_ellipse(cx, cy, rad, rad, r, g, b);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantCosSin) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// cos and sin of an angle in degrees, exact on the quarter turns. std::cos
// does not return a zero for a right angle, and the error is not harmless
// here: a sweep ending at 90 degrees would miss the pixel that sits at exactly
// 90 degrees, and a sprite turned a quarter of a turn would land near the
// pixel grid rather than on it.
static void __nexa_gfx_cos_sin(double deg, double* c, double* s) {
    double a = deg - std::floor(deg / 360.0) * 360.0;
    // Written as a positive test so a NaN angle -- or one so large that the
    // subtraction above lost every digit of it -- comes out as no turn at all.
    if (!(a >= 0.0 && a < 360.0)) a = 0.0;
    long long q = (long long)(a / 90.0);
    if (a == (double)(q * 90)) {
        static const double QC[4] = {1.0, 0.0, -1.0, 0.0};
        static const double QS[4] = {0.0, 1.0, 0.0, -1.0};
        *c = QC[q & 3];
        *s = QS[q & 3];
        return;
    }
    double rd = a * (3.14159265358979323846 / 180.0);
    *c = std::cos(rd);
    *s = std::sin(rd);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantSector) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// A sweep of angles, in degrees, 0 straight up and increasing clockwise -- the
// way a clock hand turns, which on a y-down framebuffer is also the direction
// the standard rotation matrix turns. The sweep runs from a0 to a1; a full
// turn or more is the whole circle, and a sweep that does not advance is
// nothing at all.
struct __nexa_GfxSector {
    int mode;      // 0 nothing, 1 the whole circle, 2 up to half a turn, 3 more
    double ax;     // the a0 ray
    double ay;
    double bx;     // the a1 ray
    double by;
};

static __nexa_GfxSector __nexa_gfx_sector(double a0, double a1) {
    __nexa_GfxSector s;
    s.mode = 0;
    s.ax = 0.0;
    s.ay = 0.0;
    s.bx = 0.0;
    s.by = 0.0;
    double span = a1 - a0;
    // Written as a positive test so that a NaN angle is the empty sweep rather
    // than a shape nobody can predict.
    if (!(span > 0.0)) return s;
    if (span >= 360.0) {
        s.mode = 1;
        return s;
    }
    // Up is (0, -1) on a y-down framebuffer, so the ray at a0 degrees
    // clockwise of up is (sin a0, -cos a0).
    double c, n;
    __nexa_gfx_cos_sin(a0, &c, &n);
    s.ax = n;
    s.ay = -c;
    __nexa_gfx_cos_sin(a1, &c, &n);
    s.bx = n;
    s.by = -c;
    s.mode = span <= 180.0 ? 2 : 3;
    return s;
}

// Does the direction (dx, dy) out of the centre lie in the sweep? Two cross
// products rather than an atan2 per pixel: cross(u, v) is positive exactly
// when v is clockwise of u by less than half a turn, so a sweep of up to half
// a turn is "clockwise of a0 and not past a1". A wider sweep is tested as the
// one it leaves out, which is narrower than half a turn by the same amount.
// The centre itself belongs to every sweep, which is what makes a pie a solid
// wedge rather than one with a pinhole at its point.
static int __nexa_gfx_in_sector(const __nexa_GfxSector& s, long long dx, long long dy) {
    if (s.mode == 1) return 1;
    if (s.mode == 0) return 0;
    double px = (double)dx;
    double py = (double)dy;
    double fa = s.ax * py - s.ay * px;   // >= 0: at or clockwise of the a0 ray
    double fb = px * s.by - py * s.bx;   // >= 0: at or anticlockwise of the a1 ray
    if (s.mode == 2) return (fa >= 0.0 && fb >= 0.0) ? 1 : 0;
    return (fa < 0.0 && fb < 0.0) ? 0 : 1;
}

// One horizontal run, both ends inclusive and clipped exactly as
// __nexa_gfx_span clips it, keeping only the pixels whose direction out of
// (cx, cy) lies in the sweep.
static void __nexa_gfx_span_sector(long long y, long long xa, long long xb,
                                   long long cx, long long cy, const __nexa_GfxSector& s,
                                   unsigned char R, unsigned char G, unsigned char B) {
    if (!__nexa_g.fb) return;
    if (y < 0 || y >= (long long)__nexa_g.h) return;
    if (xa < 0) xa = 0;
    if (xb > (long long)__nexa_g.w - 1) xb = (long long)__nexa_g.w - 1;
    if (xa > xb) return;
    long long row = y * (long long)__nexa_g.w;
    for (long long x = xa; x <= xb; x++) {
        if (!__nexa_gfx_in_sector(s, x - cx, y - cy)) continue;
        __nexa_gfx_draw((int)((row + x) * 4), R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.arc) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// An arc is the circle outline gfx.circle draws with everything outside the
// sweep left off, so an arc and a circle of the same radius agree pixel for
// pixel wherever they overlap, and a sweep of a full turn is the circle.
static void __nexa_gfx_arc(int cx, int cy, int rad, double a0, double a1, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    __nexa_GfxSector s = __nexa_gfx_sector(a0, a1);
    if (!s.mode) return;
    long long RD = __nexa_gfx_radius(rad);
    if (RD < 0) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    long long first, last;
    __nexa_gfx_row_range((long long)cy - RD, (long long)cy + RD, &first, &last);
    for (long long y = first; y <= last; y++) {
        long long xa[2], xb[2];
        int n = __nexa_gfx_ellipse_runs(y - (long long)cy, RD, RD, (long long)cx, xa, xb);
        for (int i = 0; i < n; i++) {
            __nexa_gfx_span_sector(y, xa[i], xb[i], (long long)cx, (long long)cy, s, R, G, B);
        }
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.pie) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// And a pie is the filled circle with the same cut: the wedge from the centre
// out to the arc, every pixel of it one gfx.fill_circle would have drawn.
static void __nexa_gfx_pie(int cx, int cy, int rad, double a0, double a1, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    __nexa_GfxSector s = __nexa_gfx_sector(a0, a1);
    if (!s.mode) return;
    long long RD = __nexa_gfx_radius(rad);
    if (RD < 0) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    long long first, last;
    __nexa_gfx_row_range((long long)cy - RD, (long long)cy + RD, &first, &last);
    for (long long y = first; y <= last; y++) {
        long long hw = __nexa_gfx_ellipse_halfwidth(y - (long long)cy, RD, RD);
        if (hw < 0) continue;
        __nexa_gfx_span_sector(y, (long long)cx - hw, (long long)cx + hw,
                               (long long)cx, (long long)cy, s, R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantRound) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// The pixel box of a rounded rectangle, with the corner radius clamped.
// Negative w/h flip exactly as gfx.fill's do. The radius is clamped to
// (shorter side - 1) / 2: a corner of radius rad eats rad pixels off the edge
// row, so two of them meeting across a side would leave that row with nothing
// at all, and half of an even side is one pixel past where they meet. On a
// square of odd side at the largest radius the shape is precisely the circle
// gfx.fill_circle draws.
static int __nexa_gfx_round_box(int x, int y, int w, int h, int rad,
                                long long* x0, long long* y0,
                                long long* x1, long long* y1, long long* rr) {
    long long X = x, Y = y, W = w, H = h;
    if (W < 0) { X += W; W = -W; }
    if (H < 0) { Y += H; H = -H; }
    if (W < 1 || H < 1) return 0;
    long long R = rad < 0 ? 0 : (long long)rad;
    long long half = ((W < H ? W : H) - 1) / 2;
    if (R > half) R = half;
    *x0 = X;
    *y0 = Y;
    *x1 = X + W - 1;
    *y1 = Y + H - 1;
    *rr = R;
    return 1;
}

// The run [xa, xb] the rounded rectangle covers on row y, or 0 when the row
// misses it. Away from the corners that is the whole width; within rad of the
// top or bottom it is the width less what the corner circle of that radius
// cuts off, which is the same halfwidth gfx.fill_circle uses -- so a corner
// and a circle of equal radius curve identically. A radius of 0 never leaves
// the first branch, which is why gfx.round_rect at rad 0 is gfx.rect exactly.
static int __nexa_gfx_round_row(long long y, long long x0, long long y0,
                                long long x1, long long y1, long long rad,
                                long long* xa, long long* xb) {
    if (y < y0 || y > y1) return 0;
    long long dy;
    if (y < y0 + rad) {
        dy = y - (y0 + rad);
    } else if (y > y1 - rad) {
        dy = y - (y1 - rad);
    } else {
        *xa = x0;
        *xb = x1;
        return 1;
    }
    long long hw = __nexa_gfx_ellipse_halfwidth(dy, rad, rad);
    if (hw < 0) return 0;
    *xa = x0 + rad - hw;
    *xb = x1 - rad + hw;
    return 1;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.fillRoundRect) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_fill_round_rect(int x, int y, int w, int h, int rad, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    long long x0, y0, x1, y1, rr;
    if (!__nexa_gfx_round_box(x, y, w, h, rad, &x0, &y0, &x1, &y1, &rr)) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    long long first, last;
    __nexa_gfx_row_range(y0, y1, &first, &last);
    for (long long yy = first; yy <= last; yy++) {
        long long xa, xb;
        if (!__nexa_gfx_round_row(yy, x0, y0, x1, y1, rr, &xa, &xb)) continue;
        __nexa_gfx_span(yy, xa, xb, R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.roundRect) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Outline: the border of the pixels gfx.fill_round_rect would have filled, the
// same relationship gfx.rect has to gfx.fill. A pixel is on the border when a
// neighbour is not inside, which on a row-by-row rasterizer is its two ends
// plus whatever the row above or the row below leaves uncovered. A row the
// shape does not reach at all leaves everything uncovered, which is how the
// top and bottom rows come out solid.
static void __nexa_gfx_round_rect(int x, int y, int w, int h, int rad, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    long long x0, y0, x1, y1, rr;
    if (!__nexa_gfx_round_box(x, y, w, h, rad, &x0, &y0, &x1, &y1, &rr)) return;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    long long first, last;
    __nexa_gfx_row_range(y0, y1, &first, &last);
    for (long long yy = first; yy <= last; yy++) {
        long long xa, xb;
        if (!__nexa_gfx_round_row(yy, x0, y0, x1, y1, rr, &xa, &xb)) continue;
        long long ua, ub, da, db;
        if (!__nexa_gfx_round_row(yy - 1, x0, y0, x1, y1, rr, &ua, &ub)) {
            ua = xb + 1;
            ub = xa - 1;
        }
        if (!__nexa_gfx_round_row(yy + 1, x0, y0, x1, y1, rr, &da, &db)) {
            da = xb + 1;
            db = xa - 1;
        }
        __nexa_gfx_span(yy, xa, xa, R, G, B);
        __nexa_gfx_span(yy, xb, xb, R, G, B);
        __nexa_gfx_span(yy, xa, (ua > da ? ua : da) - 1, R, G, B);
        __nexa_gfx_span(yy, (ub < db ? ub : db) + 1, xb, R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Even-odd scanline fill. A pixel belongs to the polygon when its centre does,
// with the same half-open rule gfx.fill uses: an edge exactly on the left or
// top boundary is inside, one exactly on the right or bottom boundary is not.
// Two polygons sharing an edge therefore tile it without a seam or an overlap.
static void __nexa_gfx_fill_poly_pts(const int* xs, const int* ys, int n,
                                     unsigned char R, unsigned char G, unsigned char B) {
    if (!__nexa_g.fb || n < 3) return;
    long long ymin = ys[0];
    long long ymax = ys[0];
    for (int i = 1; i < n; i++) {
        if ((long long)ys[i] < ymin) ymin = ys[i];
        if ((long long)ys[i] > ymax) ymax = ys[i];
    }
    long long first, last;
    __nexa_gfx_row_range(ymin, ymax, &first, &last);
    std::vector<double> hits;
    for (long long y = first; y <= last; y++) {
        hits.clear();
        for (int i = 0; i < n; i++) {
            int j = i + 1 == n ? 0 : i + 1;
            long long ya = ys[i];
            long long yb = ys[j];
            if ((ya <= y) == (yb <= y)) continue;
            double t = (double)(y - ya) / (double)(yb - ya);
            hits.push_back((double)xs[i] + t * ((double)xs[j] - (double)xs[i]));
        }
        // A row crosses few edges (two for a convex shape): an insertion sort is the
        // fast one there, and std::sort on doubles linked libc++'s prebuilt one, ~4KB.
        for (size_t k = 1; k < hits.size(); k++) {
            double v = hits[k];
            size_t m = k;
            for (; m > 0 && hits[m - 1] > v; m--) hits[m] = hits[m - 1];
            hits[m] = v;
        }
        for (size_t k = 0; k + 1 < hits.size(); k += 2) {
            long long xa = (long long)std::ceil(hits[k]);
            long long xb = (long long)std::ceil(hits[k + 1]) - 1;
            __nexa_gfx_span(y, xa, xb, R, G, B);
        }
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesOutline) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_poly_pts(const int* xs, const int* ys, int n, int r, int g, int b) {
    if (!__nexa_g.fb || n < 3) return;
    for (int i = 0; i < n; i++) {
        int j = i + 1 == n ? 0 : i + 1;
        __nexa_gfx_line(xs[i], ys[i], xs[j], ys[j], r, g, b);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesOutline) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_tri(int x1, int y1, int x2, int y2, int x3, int y3, int r, int g, int b) {
    int xs[3] = {x1, x2, x3};
    int ys[3] = {y1, y2, y3};
    __nexa_gfx_poly_pts(xs, ys, 3, r, g, b);
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
static void __nexa_gfx_fill_tri(int x1, int y1, int x2, int y2, int x3, int y3, int r, int g, int b) {
    if (!__nexa_g.fb) return;
    int xs[3] = {x1, x2, x3};
    int ys[3] = {y1, y2, y3};
    __nexa_gfx_fill_poly_pts(xs, ys, 3, __nexa_gfx_u8(r), __nexa_gfx_u8(g), __nexa_gfx_u8(b));
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (wantPolyTake) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// A Nexa []int is a std::vector of whatever integer type held the literals, so
// the points arrive through a template and are narrowed here, once.
template <class TX, class TY>
static int __nexa_gfx_poly_take(const TX& xs, const TY& ys, std::vector<int>& px, std::vector<int>& py) {
    if (!__nexa_g.fb) return 0;
    if (xs.size() != ys.size() || xs.size() < 3) return 0;
    px.reserve(xs.size());
    py.reserve(ys.size());
    for (size_t i = 0; i < xs.size(); i++) {
        long long vx = (long long)xs[i];
        long long vy = (long long)ys[i];
        if (vx < -2147483647ll) vx = -2147483647ll;
        if (vx > 2147483647ll) vx = 2147483647ll;
        if (vy < -2147483647ll) vy = -2147483647ll;
        if (vy > 2147483647ll) vy = 2147483647ll;
        px.push_back((int)vx);
        py.push_back((int)vy);
    }
    return 1;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesOutline) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
template <class TX, class TY>
static int __nexa_gfx_poly(const TX& xs, const TY& ys, int r, int g, int b) {
    std::vector<int> px, py;
    if (!__nexa_gfx_poly_take(xs, ys, px, py)) return 0;
    __nexa_gfx_poly_pts(px.data(), py.data(), (int)px.size(), r, g, b);
    return 1;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.smooth) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// (wa*a + (4-wa)*b) / 4, rounded. wa is 3 or 1, so this is the quarter and
// three-quarter points of a segment, and it stays exact for a negative pixel.
static int __nexa_gfx_smooth_mix(int a, int b, int wa) {
    long long v = (long long)wa * a + (long long)(4 - wa) * b;
    if (v >= 0) return (int)((v + 2) / 4);
    return (int)-(((-v) + 2) / 4);
}

// One cut. Each corner is replaced by the two points a quarter of the way
// along the edges that meet there, so the sharp join is gone and a run that
// was already straight stays on that line. An open line keeps its two ends.
static void __nexa_gfx_smooth_cut(const std::vector<int>& x, const std::vector<int>& y,
                                  std::vector<int>& ox, std::vector<int>& oy, int closed) {
    ox.clear();
    oy.clear();
    int n = (int)x.size();
    if (!closed) {
        ox.push_back(x[0]);
        oy.push_back(y[0]);
    }
    int edges = closed ? n : n - 1;
    for (int i = 0; i < edges; i++) {
        int j = i + 1;
        if (j == n) j = 0;
        ox.push_back(__nexa_gfx_smooth_mix(x[i], x[j], 3));
        oy.push_back(__nexa_gfx_smooth_mix(y[i], y[j], 3));
        ox.push_back(__nexa_gfx_smooth_mix(x[i], x[j], 1));
        oy.push_back(__nexa_gfx_smooth_mix(y[i], y[j], 1));
    }
    if (!closed) {
        ox.push_back(x[n - 1]);
        oy.push_back(y[n - 1]);
    }
}

template <class TX, class TY>
static int __nexa_gfx_smooth(const TX& xs, const TY& ys, int r, int g, int b, int close) {
    if (!__nexa_g.fb) return 0;
    if (xs.size() != ys.size()) return 0;
    int needn = close ? 3 : 2;
    if ((int)xs.size() < needn) return 0;
    size_t n = xs.size();
    if (n > 4096) n = 4096;
    std::vector<int> ax, ay, bx, by;
    ax.reserve(n);
    ay.reserve(n);
    for (size_t i = 0; i < n; i++) {
        long long vx = (long long)xs[i];
        long long vy = (long long)ys[i];
        if (vx < -2147483647ll) vx = -2147483647ll;
        if (vx > 2147483647ll) vx = 2147483647ll;
        if (vy < -2147483647ll) vy = -2147483647ll;
        if (vy > 2147483647ll) vy = 2147483647ll;
        ax.push_back((int)vx);
        ay.push_back((int)vy);
    }
    // Twice. The first cut takes the corner off; the second rounds the
    // little flat the first one left.
    for (int pass = 0; pass < 2; pass++) {
        __nexa_gfx_smooth_cut(ax, ay, bx, by, close ? 1 : 0);
        ax.swap(bx);
        ay.swap(by);
    }
    int m = (int)ax.size();
    for (int i = 0; i < m - 1; i++) {
        __nexa_gfx_line(ax[i], ay[i], ax[i + 1], ay[i + 1], r, g, b);
    }
    if (close && m > 1) __nexa_gfx_line(ax[m - 1], ay[m - 1], ax[0], ay[0], r, g, b);
    return 1;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.shapesFill) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
template <class TX, class TY>
static int __nexa_gfx_fill_poly(const TX& xs, const TY& ys, int r, int g, int b) {
    std::vector<int> px, py;
    if (!__nexa_gfx_poly_take(xs, ys, px, py)) return 0;
    __nexa_gfx_fill_poly_pts(px.data(), py.data(), (int)px.size(),
                             __nexa_gfx_u8(r), __nexa_gfx_u8(g), __nexa_gfx_u8(b));
    return 1;
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.lineThick) out += /* [nexa:rasterizers-begin] */ R"NEXA_GFX(
// Thick line: the pixels whose centre lies within t/2 of the segment, i.e. a
// capsule with round caps. A capsule is convex, so each row meets it in one
// run, and that run is the widest of the two end discs and the body quad.
// Thickness is measured across the line at every angle, which a stack of
// offset Bresenham lines does not give you on a diagonal.
static void __nexa_gfx_line_thick(int x0, int y0, int x1, int y1, int r, int g, int b, int t) {
    if (!__nexa_g.fb) return;
    if (t <= 1) {
        __nexa_gfx_line(x0, y0, x1, y1, r, g, b);
        return;
    }
    if (t > 4096) t = 4096;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    double rad = (double)t * 0.5;
    double ax = (double)x0, ay = (double)y0;
    double bx = (double)x1, by = (double)y1;
    double dx = bx - ax, dy = by - ay;
    double len = std::sqrt(dx * dx + dy * dy);
    double qx[4] = {0, 0, 0, 0};
    double qy[4] = {0, 0, 0, 0};
    if (len > 0.0) {
        double nx = -dy / len * rad;
        double ny = dx / len * rad;
        qx[0] = ax + nx; qy[0] = ay + ny;
        qx[1] = bx + nx; qy[1] = by + ny;
        qx[2] = bx - nx; qy[2] = by - ny;
        qx[3] = ax - nx; qy[3] = ay - ny;
    }
    long long ylo = (long long)std::floor((ay < by ? ay : by) - rad);
    long long yhi = (long long)std::ceil((ay > by ? ay : by) + rad);
    long long first, last;
    __nexa_gfx_row_range(ylo, yhi, &first, &last);
    for (long long y = first; y <= last; y++) {
        double lo = 0.0, hi = 0.0;
        int have = 0;
        double ex[2] = {ax, bx};
        double ey[2] = {ay, by};
        for (int i = 0; i < 2; i++) {
            double d = rad * rad - ((double)y - ey[i]) * ((double)y - ey[i]);
            if (d < 0.0) continue;
            double s = std::sqrt(d);
            if (!have || ex[i] - s < lo) lo = ex[i] - s;
            if (!have || ex[i] + s > hi) hi = ex[i] + s;
            have = 1;
        }
        if (len > 0.0) {
            for (int i = 0; i < 4; i++) {
                int j = (i + 1) & 3;
                if ((qy[i] <= (double)y) == (qy[j] <= (double)y)) continue;
                double f = ((double)y - qy[i]) / (qy[j] - qy[i]);
                double x = qx[i] + f * (qx[j] - qx[i]);
                if (!have || x < lo) lo = x;
                if (!have || x > hi) hi = x;
                have = 1;
            }
        }
        if (!have) continue;
        __nexa_gfx_span(y, (long long)std::ceil(lo), (long long)std::floor(hi), R, G, B);
    }
}
)NEXA_GFX";  // [nexa:rasterizers-end]
    if (need.text) out += R"NEXA_GFX(
// 5x7, columns left-to-right, bit 0 = top. Printable ASCII 32..126.
static const unsigned char __nexa_gfx_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
    {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x56,0x20,0x50}, {0x00,0x08,0x07,0x03,0x00}, {0x00,0x1C,0x22,0x41,0x00},
    {0x00,0x41,0x22,0x1C,0x00}, {0x2A,0x1C,0x7F,0x1C,0x2A}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x80,0x70,0x30,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x00,0x60,0x60,0x00},
    {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x72,0x49,0x49,0x49,0x46}, {0x21,0x41,0x49,0x4D,0x33}, {0x18,0x14,0x12,0x7F,0x10},
    {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x31}, {0x41,0x21,0x11,0x09,0x07},
    {0x36,0x49,0x49,0x49,0x36}, {0x46,0x49,0x49,0x29,0x1E}, {0x00,0x00,0x14,0x00,0x00},
    {0x00,0x40,0x34,0x00,0x00}, {0x00,0x08,0x14,0x22,0x41}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x59,0x09,0x06}, {0x3E,0x41,0x5D,0x59,0x4E},
    {0x7C,0x12,0x11,0x12,0x7C}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x41,0x51,0x73}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x1C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
    {0x26,0x49,0x49,0x49,0x32}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
    {0x03,0x04,0x78,0x04,0x03}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x41},
    {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x41,0x7F}, {0x04,0x02,0x01,0x02,0x04},
    {0x40,0x40,0x40,0x40,0x40}, {0x00,0x03,0x07,0x08,0x00}, {0x20,0x54,0x54,0x54,0x78},
    {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F},
    {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x18,0xA4,0xA4,0xA4,0x7C},
    {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x40,0x80,0x84,0x7D,0x00},
    {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x78,0x04,0x78},
    {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38}, {0xFC,0x18,0x24,0x24,0x18},
    {0x18,0x24,0x24,0x18,0xFC}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x24},
    {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C},
    {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, {0x1C,0xA0,0xA0,0xA0,0x7C},
    {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00}, {0x00,0x00,0x77,0x00,0x00},
    {0x00,0x41,0x36,0x08,0x00}, {0x08,0x04,0x08,0x10,0x08}
};

static void __nexa_gfx_glyph(int x, int y, int ch, unsigned char R, unsigned char G, unsigned char B, int scale) {
    if (ch < 32 || ch > 126) ch = '?';
    if (scale < 1) scale = 1;
    const unsigned char* col = __nexa_gfx_font5x7[ch - 32];
    for (int i = 0; i < 5; i++) {
        unsigned char bits = col[i];
        for (int j = 0; j < 8; j++) {
            if (!(bits & (1u << j))) continue;
            for (int sy = 0; sy < scale; sy++) {
                int py = y + j * scale + sy;
                if (py < 0 || py >= __nexa_g.h) continue;
                int row = py * __nexa_g.w;
                for (int sx = 0; sx < scale; sx++) {
                    int px = x + i * scale + sx;
                    if (px < 0 || px >= __nexa_g.w) continue;
                    __nexa_gfx_draw((row + px) * 4, R, G, B);
                }
            }
        }
    }
}

static int __nexa_gfx_text_scale() {
    int s = __nexa_g.text_scale;
    if (s < 1) s = 1;
    if (s > 64) s = 64;
    return s;
}

static int __nexa_gfx_text_size_set(int n) {
    if (n < 1) n = 1;
    if (n > 64) n = 64;
    __nexa_g.text_scale = n;
    return n;
}

static int __nexa_gfx_clamp_text_scale(int scale) {
    if (scale < 1) scale = __nexa_gfx_text_scale();
    if (scale > 64) scale = 64;
    return scale;
}

static void __nexa_gfx_text_dims(const std::string& s, int scale, int* out_w, int* out_h) {
    scale = __nexa_gfx_clamp_text_scale(scale);
    const int adv = 6 * scale;
    const int lh = 8 * scale;
    const int tab = 24 * scale;
    if (s.empty()) {
        if (out_w) *out_w = 0;
        if (out_h) *out_h = 0;
        return;
    }
    int cx = 0;
    int maxw = 0;
    int lines = 1;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '\n') {
            if (cx > maxw) maxw = cx;
            cx = 0;
            lines++;
            continue;
        }
        if (ch == '\t') {
            int next = ((cx / tab) + 1) * tab;
            cx = next;
            continue;
        }
        cx += adv;
    }
    if (cx > maxw) maxw = cx;
    if (out_w) *out_w = maxw;
    if (out_h) *out_h = lines * lh;
}

static int __nexa_gfx_text_width(const std::string& s, int scale) {
    int w = 0, h = 0;
    __nexa_gfx_text_dims(s, scale, &w, &h);
    return w;
}

static int __nexa_gfx_text_height(const std::string& s, int scale) {
    int w = 0, h = 0;
    __nexa_gfx_text_dims(s, scale, &w, &h);
    return h;
}

static int __nexa_gfx_text(int x, int y, const std::string& s, int r, int g, int b, int scale) {
    if (!__nexa_g.fb) return 0;
    if (scale < 1) scale = __nexa_gfx_text_scale();
    if (scale > 64) scale = 64;
    unsigned char R = __nexa_gfx_u8(r);
    unsigned char G = __nexa_gfx_u8(g);
    unsigned char B = __nexa_gfx_u8(b);
    int cx = x;
    int cy = y;
    int maxw = 0;
    const int adv = 6 * scale;
    const int lh = 8 * scale;
    const int tab = 24 * scale;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '\n') {
            int w = cx - x;
            if (w > maxw) maxw = w;
            cx = x;
            cy += lh;
            continue;
        }
        if (ch == '\t') {
            int cell = cx - x;
            if (cell < 0) cell = 0;
            int next = ((cell / tab) + 1) * tab;
            cx = x + next;
            continue;
        }
        __nexa_gfx_glyph(cx, cy, (int)ch, R, G, B, scale);
        cx += adv;
    }
    int w = cx - x;
    if (w > maxw) maxw = w;
    return maxw;
}
)NEXA_GFX";
    out += R"NEXA_GFX(
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
static void __nexa_gfx_x11_present() {
    if (!__nexa_g.dpy || !__nexa_g.win || !__nexa_g.fb) return;
    XWindowAttributes wa;
    if (!XGetWindowAttributes(__nexa_g.dpy, __nexa_g.win, &wa)) return;
    int dw = wa.width > 0 ? wa.width : (__nexa_g.w * __nexa_g.scale);
    int dh = wa.height > 0 ? wa.height : (__nexa_g.h * __nexa_g.scale);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    if (dw > 8192) dw = 8192;
    if (dh > 8192) dh = 8192;
    if (!__nexa_g.xbuf || __nexa_g.xbw != dw || __nexa_g.xbh != dh) {
        if (__nexa_g.img) {
            __nexa_g.img->data = nullptr;
            XDestroyImage(__nexa_g.img);
            __nexa_g.img = nullptr;
        }
        delete[] __nexa_g.xbuf;
        __nexa_g.xbuf = new unsigned char[(size_t)dw * (size_t)dh * 4];
        __nexa_g.xbw = dw;
        __nexa_g.xbh = dh;
        int scr = DefaultScreen(__nexa_g.dpy);
        // The window's depth, not the screen's: an image and the drawable it
        // is put on have to agree, and gfx.transparent's window is 32-bit on a
        // 24-bit screen. They are the same number everywhere else.
        int depth = __nexa_g.xdepth > 0 ? __nexa_g.xdepth : DefaultDepth(__nexa_g.dpy, scr);
        __nexa_g.img = XCreateImage(__nexa_g.dpy, __nexa_g.vis ? __nexa_g.vis : DefaultVisual(__nexa_g.dpy, scr),
            (unsigned)depth, ZPixmap, 0, (char*)__nexa_g.xbuf, (unsigned)dw, (unsigned)dh, 32, 0);
        if (!__nexa_g.img) return;
    }
    const int sw = __nexa_g.w;
    const int sh = __nexa_g.h;
    const int lsb = (__nexa_g.img->byte_order != MSBFirst);
    // Scaled up, most window pixels repeat a neighbour: each source row is
    // converted once, into `row`, and spread across the window through a table
    // of which source column each window column shows; a window row that shows
    // the same source row as the one above it is a copy of that row. At scale
    // 2 that converts a quarter of the pixels, and no pixel does a division.
    static std::vector<int> xsrc;
    static std::vector<unsigned char> row;
    static int tab_dw = 0, tab_sw = 0;
    if (tab_dw != dw || tab_sw != sw) {
        tab_dw = dw;
        tab_sw = sw;
        xsrc.resize((size_t)dw);
        for (int x = 0; x < dw; x++) {
            int sx = x * sw / dw;
            xsrc[(size_t)x] = (sx >= sw) ? sw - 1 : sx;
        }
        row.resize((size_t)sw * 4);
    }
    int prev_sy = -1;
    for (int y = 0; y < dh; y++) {
        int sy = y * sh / dh;
        if (sy >= sh) sy = sh - 1;
        unsigned char* drow = __nexa_g.xbuf + (size_t)y * dw * 4;
        if (sy == prev_sy) {
            std::memcpy(drow, drow - (size_t)dw * 4, (size_t)dw * 4);
            continue;
        }
        prev_sy = sy;
        for (int sx = 0; sx < sw; sx++) {
            const unsigned char* s = __nexa_g.fb + (size_t)(sy * sw + sx) * 4;
            unsigned char* d = &row[(size_t)sx * 4];
            unsigned char a = s[3];
            // A 32-bit window's pixels are ARGB, and a compositor reads them
            // premultiplied -- so a colour goes out scaled by its own alpha.
            // An opaque pixel is the same byte either way, which is why the
            // whole question costs a window that never goes see-through one
            // comparison per pixel and nothing else. On a 24-bit window the
            // fourth byte is padding the server ignores, so carrying the alpha
            // there is neither wrong nor useful.
            if (a == 255) {
                if (lsb) {
                    d[0] = s[2];
                    d[1] = s[1];
                    d[2] = s[0];
                    d[3] = 255;
                } else {
                    d[0] = 255;
                    d[1] = s[0];
                    d[2] = s[1];
                    d[3] = s[2];
                }
            } else {
                unsigned char pr = (unsigned char)(s[0] * a / 255);
                unsigned char pg = (unsigned char)(s[1] * a / 255);
                unsigned char pb = (unsigned char)(s[2] * a / 255);
                if (lsb) {
                    d[0] = pb;
                    d[1] = pg;
                    d[2] = pr;
                    d[3] = a;
                } else {
                    d[0] = a;
                    d[1] = pr;
                    d[2] = pg;
                    d[3] = pb;
                }
            }
        }
        const unsigned char* r0 = row.data();
        const int* xs = xsrc.data();
        for (int x = 0; x < dw; x++) std::memcpy(drow + (size_t)x * 4, r0 + (size_t)xs[x] * 4, 4);
    }
    XPutImage(__nexa_g.dpy, __nexa_g.win, __nexa_g.gc, __nexa_g.img, 0, 0, 0, 0,
        (unsigned)dw, (unsigned)dh);
    XFlush(__nexa_g.dpy);
}
#endif

)NEXA_GFX";
    out += R"NEXA_GFX(
// --- frame limiter ----------------------------------------------------------
// An uncapped loop that draws a few shapes runs at thousands of frames a
// second: it spends the whole machine on redraws, and because a key that goes
// down and up between two of those frames was never seen down, input starts
// going missing. So every window is capped: each frame gets 1/n of a second,
// 60 unless gfx.maxfps(n) says otherwise, and present() waits out whatever the
// drawing did not use. gfx.maxfps(0) is the way to ask for no cap at all.
static long long __nexa_gfx_now_ns() {
#ifdef __EMSCRIPTEN__
    return (long long)(emscripten_get_now() * 1000000.0);
#elif defined(_WIN32)
    LARGE_INTEGER freq;
    LARGE_INTEGER now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    if (freq.QuadPart <= 0) return 0;
    // Whole seconds first, then the remainder: the counter ticks fast enough
    // that scaling it to nanoseconds in one multiply overflows 64 bits within a
    // day of uptime, and a frame limiter built on a clock that wraps is worse
    // than no limiter at all.
    long long secs = (long long)(now.QuadPart / freq.QuadPart);
    long long rest = (long long)(now.QuadPart % freq.QuadPart);
    return secs * 1000000000LL + rest * 1000000000LL / (long long)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + (long long)ts.tv_nsec;
#endif
}

#ifdef _WIN32
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

#define NEXA_GFX_DEFAULT_FPS 60

static void __nexa_gfx_maxfps(int fps) {
    // Not a rejected argument: "no cap" is a thing to ask for. -1 rather than
    // 0, because 0 is the default cap every program starts with.
    __nexa_g.fps_period = (fps > 0) ? 1000000000LL / fps : -1;
    // 0 is "nothing is due yet", so the next present() starts the schedule from
    // itself rather than from whenever some earlier cap was set.
    __nexa_g.fps_due = 0;
}

#ifdef _WIN32
// Waits until the deadline without burning the CPU. Windows 10 1803 and later
// have a timer good to well under a millisecond; there it is the whole wait.
// Before that, Sleep() rounds up to the scheduler tick -- 15.6 ms by default,
// which would turn a 60 fps cap into 64 ms frames -- so the tick is asked down
// to 1 ms (process-wide, once) and the last millisecond is spun out, since a
// limiter that overshoots its frame is worse than one that burns a little.
static void __nexa_gfx_wait_until(long long due, long long left) {
    static HANDLE timer = nullptr;
    static int tried = 0;
    if (!tried) {
        tried = 1;
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_ALL_ACCESS);
        if (!timer) {
            // winmm's timeBeginPeriod, found at run time: its header is the
            // audio backend's, which only a program with sound needs.
            typedef unsigned int (WINAPI *tbp_fn)(unsigned int);
            HMODULE mm = LoadLibraryA("winmm.dll");
            tbp_fn tbp = mm ? (tbp_fn)(void*)GetProcAddress(mm, "timeBeginPeriod") : nullptr;
            if (tbp) tbp(1);
        }
    }
    if (timer) {
        LARGE_INTEGER rel;
        rel.QuadPart = -(left / 100);  // relative, in 100 ns units
        if (SetWaitableTimer(timer, &rel, 0, nullptr, nullptr, FALSE)) {
            WaitForSingleObject(timer, INFINITE);
            return;
        }
    }
    long long ms = (left - 1000000LL) / 1000000LL;
    if (ms > 0) Sleep((DWORD)ms);
    while (__nexa_gfx_now_ns() < due) {}
}
#endif

static void __nexa_gfx_pace() {
    long long period = __nexa_g.fps_period;
    if (period == 0) period = 1000000000LL / NEXA_GFX_DEFAULT_FPS;
    if (period < 0) return;
    long long now = __nexa_gfx_now_ns();
    long long due = __nexa_g.fps_due;
    // The first frame under a cap, and any frame that overran its budget by a
    // whole period, start the count again from now. Catching up instead would
    // fire a burst of frames with no wait at all, which is the stutter the cap
    // was there to stop.
    if (due == 0 || now > due + period) due = now;
    long long left = due - now;
    if (left > 0) {
#ifdef __EMSCRIPTEN__
        // Rounded up to the millisecond the browser deals in; whatever it
        // actually gives back, the deadline below is measured, not assumed.
        emscripten_sleep((unsigned int)((left + 999999LL) / 1000000LL));
#elif defined(_WIN32)
        __nexa_gfx_wait_until(due, left);
#else
        struct timespec ts;
        struct timespec rem;
        ts.tv_sec = (time_t)(left / 1000000000LL);
        ts.tv_nsec = (long)(left % 1000000000LL);
        // A signal cuts a sleep short and leaves the rest of it in rem; the
        // frame is not over until the deadline is.
        while (nanosleep(&ts, &rem) != 0 && errno == EINTR) ts = rem;
#endif
    }
    __nexa_g.fps_due = due + period;
}
)NEXA_GFX";
    out += R"NEXA_GFX(
static void __nexa_gfx_present() {
    if (!__nexa_g.ready || !__nexa_g.fb) return;
)NEXA_GFX";
    if (need.ui) out += "    __nexa_ui_before_present();\n";
    out += R"NEXA_GFX(    // Windows is the one platform where a frame with real alpha in it cannot
    // go out the ordinary door -- see __nexa_gfx_present_alpha. Everywhere
    // else this is 0 and the frame goes the way it always has; the canvas, the
    // X server and CoreGraphics all take the fourth byte as it stands.
    int taken = __nexa_gfx_present_alpha();
#ifdef __EMSCRIPTEN__
    if (!taken) EM_ASM(({
        var c = Module["canvas"] || document.getElementById("canvas");
        if (!c) return;
        var ww = $0;
        var hh = $1;
        if (c.width !== ww) c.width = ww;
        if (c.height !== hh) c.height = hh;
        var ctx = c.getContext("2d");
        var img = ctx.createImageData(ww, hh);
        var src = HEAPU8.subarray($2, $2 + ww * hh * 4);
        img.data.set(src);
        ctx.putImageData(img, 0, 0);
    }), __nexa_g.w, __nexa_g.h, (int)(uintptr_t)__nexa_g.fb);
    emscripten_sleep(0);
#elif defined(_WIN32)
    if (!taken && __nexa_g.hwnd && !IsIconic(__nexa_g.hwnd)) {
        RECT rc;
        GetClientRect(__nexa_g.hwnd, &rc);
        HDC hdc = GetDC(__nexa_g.hwnd);
        if (hdc) {
            __nexa_gfx_flip(hdc, rc.right, rc.bottom);
            ReleaseDC(__nexa_g.hwnd, hdc);
        }
    }
    __nexa_gfx_poll();
#elif defined(__APPLE__)
    if (!taken && __nexa_gfx_nsview) [__nexa_gfx_nsview setNeedsDisplay:YES];
    if (!taken && __nexa_gfx_nswin) [__nexa_gfx_nswin displayIfNeeded];
    __nexa_gfx_poll();
#elif defined(__linux__)
    if (!taken) __nexa_gfx_x11_present();
    __nexa_gfx_poll();
#else
    (void)taken;
#endif
)NEXA_GFX";
    // Last thing in the frame, after the pixels are out and the events are in.
    // Nothing is read during the wait, so whatever the user does lands in the
    // OS queue and is there for the next frame's poll to pick up.
    out += "    __nexa_gfx_pace();\n";
    out += R"NEXA_GFX(}
)NEXA_GFX";
    if (need.keys) out += R"NEXA_GFX(
#ifdef __APPLE__
static int __nexa_gfx_mac_held(unsigned short kc) {
    return CGEventSourceKeyState(kCGEventSourceStateHIDSystemState, kc) ? 1 : 0;
}
#endif
)NEXA_GFX";
    if (wantInput) out += R"NEXA_GFX(
static int __nexa_gfx_has_focus() {
#ifdef _WIN32
    return (__nexa_g.hwnd && GetForegroundWindow() == __nexa_g.hwnd) ? 1 : 0;
#elif defined(__APPLE__)
    return (__nexa_gfx_nswin && [__nexa_gfx_nswin isKeyWindow]) ? 1 : 0;
#elif defined(__linux__) && !defined(__EMSCRIPTEN__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    Window focused = 0;
    int revert = 0;
    XGetInputFocus(__nexa_g.dpy, &focused, &revert);
    return (focused == __nexa_g.win) ? 1 : 0;
#elif defined(__EMSCRIPTEN__)
    return EM_ASM_INT(({ return document.hasFocus() ? 1 : 0; }));
#else
    return 1;
#endif
}
)NEXA_GFX";
    if (need.keys) out += R"NEXA_GFX(
static int __nexa_gfx_vk(const std::string& name) {
    if (name.empty()) return 0;
    if (!__nexa_gfx_has_focus()) return 0;
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
#ifdef _WIN32
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return GetAsyncKeyState((int)c) & 0x8000 ? 1 : 0;
        if (c >= 'a' && c <= 'z') return GetAsyncKeyState((int)(c - 'a' + 'A')) & 0x8000 ? 1 : 0;
    }
    if (s == "escape") return GetAsyncKeyState(VK_ESCAPE) & 0x8000 ? 1 : 0;
    if (s == "space") return GetAsyncKeyState(VK_SPACE) & 0x8000 ? 1 : 0;
    if (s == "enter" || s == "return") return GetAsyncKeyState(VK_RETURN) & 0x8000 ? 1 : 0;
    if (s == "up") return GetAsyncKeyState(VK_UP) & 0x8000 ? 1 : 0;
    if (s == "down") return GetAsyncKeyState(VK_DOWN) & 0x8000 ? 1 : 0;
    if (s == "left") return GetAsyncKeyState(VK_LEFT) & 0x8000 ? 1 : 0;
    if (s == "right") return GetAsyncKeyState(VK_RIGHT) & 0x8000 ? 1 : 0;
    if (s == "shift") return GetAsyncKeyState(VK_SHIFT) & 0x8000 ? 1 : 0;
    if (s == "ctrl" || s == "control") return GetAsyncKeyState(VK_CONTROL) & 0x8000 ? 1 : 0;
    if (s == "alt") return GetAsyncKeyState(VK_MENU) & 0x8000 ? 1 : 0;
    if (s == "tab") return GetAsyncKeyState(VK_TAB) & 0x8000 ? 1 : 0;
    if (s == "backspace" || s == "bksp") return GetAsyncKeyState(VK_BACK) & 0x8000 ? 1 : 0;
    if (s == "delete" || s == "del") return GetAsyncKeyState(VK_DELETE) & 0x8000 ? 1 : 0;
    if (s == "f11") return GetAsyncKeyState(VK_F11) & 0x8000 ? 1 : 0;
#elif defined(__EMSCRIPTEN__)
    auto down = [&](int code) -> int {
        return (code >= 0 && code < 512) ? __nexa_g.keys[code] : 0;
    };
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return down(48 + (c - '0'));
        if (c >= 'a' && c <= 'z') return down(65 + (c - 'a'));
    }
    if (s == "escape") return down(27);
    if (s == "space") return down(32);
    if (s == "enter" || s == "return") return down(13);
    if (s == "up") return down(38);
    if (s == "down") return down(40);
    if (s == "left") return down(37);
    if (s == "right") return down(39);
    if (s == "shift") return down(16);
    if (s == "ctrl" || s == "control") return down(17);
    if (s == "alt") return down(18);
    if (s == "tab") return down(9);
    if (s == "backspace" || s == "bksp") return down(8);
    if (s == "delete" || s == "del") return down(46);
    if (s == "f11") return down(122);
#elif defined(__APPLE__)
    static const unsigned char letters[26] = {
        0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26,
        0x28, 0x25, 0x2E, 0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11,
        0x20, 0x09, 0x0D, 0x07, 0x10, 0x06
    };
    static const unsigned char digits[10] = {
        0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19
    };
    if (s.size() == 1) {
        char c = s[0];
        if (c >= '0' && c <= '9') return __nexa_gfx_mac_held(digits[c - '0']);
        if (c >= 'a' && c <= 'z') return __nexa_gfx_mac_held(letters[c - 'a']);
    }
    if (s == "escape") return __nexa_gfx_mac_held(0x35);
    if (s == "space") return __nexa_gfx_mac_held(0x31);
    if (s == "enter" || s == "return") return __nexa_gfx_mac_held(0x24);
    if (s == "up") return __nexa_gfx_mac_held(0x7E);
    if (s == "down") return __nexa_gfx_mac_held(0x7D);
    if (s == "left") return __nexa_gfx_mac_held(0x7B);
    if (s == "right") return __nexa_gfx_mac_held(0x7C);
    if (s == "shift") return (__nexa_gfx_mac_held(0x38) || __nexa_gfx_mac_held(0x3C)) ? 1 : 0;
    if (s == "ctrl" || s == "control") return (__nexa_gfx_mac_held(0x3B) || __nexa_gfx_mac_held(0x3E)) ? 1 : 0;
    if (s == "alt") return (__nexa_gfx_mac_held(0x3A) || __nexa_gfx_mac_held(0x3D)) ? 1 : 0;
    if (s == "tab") return __nexa_gfx_mac_held(0x30);
    if (s == "backspace" || s == "bksp") return __nexa_gfx_mac_held(0x33);
    if (s == "delete" || s == "del") return __nexa_gfx_mac_held(0x75);
    if (s == "f11") return __nexa_gfx_mac_held(0x67);
#elif defined(__linux__)
    if (!__nexa_g.dpy) return 0;
    char keys[32];
    XQueryKeymap(__nexa_g.dpy, keys);
    auto held = [&](KeySym ks) -> int {
        KeyCode kc = XKeysymToKeycode(__nexa_g.dpy, ks);
        if (!kc) return 0;
        return (keys[kc / 8] & (1 << (kc % 8))) ? 1 : 0;
    };
    if (s.size() == 1) {
        char c = s[0];
        if (held((KeySym)c) || held((KeySym)(c - 'a' + 'A'))) return 1;
        return 0;
    }
    if (s == "escape") return held(XK_Escape);
    if (s == "space") return held(XK_space);
    if (s == "enter" || s == "return") return held(XK_Return);
    if (s == "up") return held(XK_Up);
    if (s == "down") return held(XK_Down);
    if (s == "left") return held(XK_Left);
    if (s == "right") return held(XK_Right);
    if (s == "shift") return (held(XK_Shift_L) || held(XK_Shift_R)) ? 1 : 0;
    if (s == "ctrl" || s == "control") return (held(XK_Control_L) || held(XK_Control_R)) ? 1 : 0;
    if (s == "alt") return (held(XK_Alt_L) || held(XK_Alt_R) || held(XK_Meta_L) || held(XK_Meta_R)) ? 1 : 0;
    if (s == "tab") return held(XK_Tab);
    if (s == "backspace" || s == "bksp") return held(XK_BackSpace);
    if (s == "delete" || s == "del") return held(XK_Delete);
    if (s == "f11") return held(XK_F11);
#endif
    return 0;
}
)NEXA_GFX";
    // The gfx.pressed/gfx.released half, and nothing else reads it: the table
    // of every name that can be snapshotted, the lookup that turns a name into
    // a slot in it, and the pass gfx.poll() makes over the whole table once a
    // frame. gfx.key() asks the backend the question the moment it is asked and
    // keeps no answer, so a program that only says gfx.key carries none of it.
    //
    // Emitted in two pieces, around gfx.key() rather than after it, so that a
    // program which does read an edge gets the file it always got, line for
    // line: what is sliced is meant to be the only difference slicing makes.
    if (need.keyEdge) out += R"NEXA_GFX(
static const char* const __nexa_gfx_key_names[] = {
    "0","1","2","3","4","5","6","7","8","9",
    "a","b","c","d","e","f","g","h","i","j","k","l","m",
    "n","o","p","q","r","s","t","u","v","w","x","y","z",
    "escape","space","enter","up","down","left","right",
    "shift","ctrl","alt","tab","backspace","delete","f11"
};

static int __nexa_gfx_key_slot(const std::string& name) {
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (s == "return") s = "enter";
    if (s == "control") s = "ctrl";
    if (s == "bksp") s = "backspace";
    if (s == "del") s = "delete";
    const int n = (int)(sizeof(__nexa_gfx_key_names) / sizeof(__nexa_gfx_key_names[0]));
    for (int i = 0; i < n; i++) {
        if (s == __nexa_gfx_key_names[i]) return i;
    }
    return -1;
}

static void __nexa_gfx_key_snapshot() {
    if (!__nexa_g.ready) return;
    const int n = (int)(sizeof(__nexa_gfx_key_names) / sizeof(__nexa_gfx_key_names[0]));
    for (int i = 0; i < n; i++) {
        __nexa_g.k_prev[i] = __nexa_g.k_now[i];
        __nexa_g.k_now[i] = __nexa_gfx_vk(__nexa_gfx_key_names[i]);
    }
}
)NEXA_GFX";
    if (need.keys) out += R"NEXA_GFX(
static int __nexa_gfx_key(const std::string& name) {
    if (!__nexa_g.ready) return 0;
    return __nexa_gfx_vk(name);
}
)NEXA_GFX";
    if (need.keyEdge) out += R"NEXA_GFX(
static int __nexa_gfx_pressed(const std::string& name) {
    if (!__nexa_g.ready) return 0;
    int slot = __nexa_gfx_key_slot(name);
    if (slot < 0) return 0;
    return (__nexa_g.k_now[slot] && !__nexa_g.k_prev[slot]) ? 1 : 0;
}

// The mirror of gfx.pressed, off the same two snapshots gfx.poll() keeps.
static int __nexa_gfx_released(const std::string& name) {
    if (!__nexa_g.ready) return 0;
    int slot = __nexa_gfx_key_slot(name);
    if (slot < 0) return 0;
    return (!__nexa_g.k_now[slot] && __nexa_g.k_prev[slot]) ? 1 : 0;
}
)NEXA_GFX";
    if (need.wheel) out += R"NEXA_GFX(
static int __nexa_gfx_wheel() {
    if (!__nexa_g.ready) return 0;
    return __nexa_g.wheel_y;
}

static int __nexa_gfx_wheel_x() {
    if (!__nexa_g.ready) return 0;
    return __nexa_g.wheel_x;
}
)NEXA_GFX";
    // Gamepads, in the place in the file they have always been written, so a
    // std/gfx program is generated exactly as it was before std/gfx3d learned
    // to read them too. The block itself now lives in gfxPadStackCpp, because
    // gfx3d reaches it without this runtime being emitted at all.
    if (need.pad && !need.padShared) out += gfxPadStackCpp(need.padRumble);
    if (need.typed) out += R"NEXA_GFX(
// Consuming, like gfx.drop(): the text belongs to whoever asks for it first.
static std::string __nexa_gfx_typed() {
    if (!__nexa_g.ready) return std::string();
    std::string s;
    s.swap(__nexa_g.type_buf);
    return s;
}
)NEXA_GFX";
    if (need.imageStore) out += R"NEXA_GFX(
// [nexa:imgstore-begin]
struct __nexa_GfxImg {
    int w;
    int h;
    unsigned char* px;
};

static std::vector<__nexa_GfxImg> __nexa_imgs;
static std::vector<std::string> __nexa_img_paths;
// [nexa:imgstore-end]
)NEXA_GFX";
    if (need.imageLoad) out += gfxImageDecoderCpp();
    // The WAV loader in soundStackCpp slurps a file the same way, and either
    // may be the only one present, so both emit this and the guard makes the
    // second copy harmless.
    if (wantReadFile) out += gfxReadFileCpp();
    if (need.imageLoad) out += R"NEXA_GFX(
static int __nexa_gfx_store_img(int w, int h, unsigned char* px, const std::string& key) {
    if (__nexa_imgs.empty()) {
        __nexa_GfxImg z;
        z.w = 0;
        z.h = 0;
        z.px = NULL;
        __nexa_imgs.push_back(z);
        __nexa_img_paths.push_back("");
    }
    __nexa_GfxImg im;
    im.w = w;
    im.h = h;
    im.px = px;
    __nexa_imgs.push_back(im);
    __nexa_img_paths.push_back(key);
    return (int)__nexa_imgs.size() - 1;
}

static int __nexa_gfx_decode(const std::string& bytes) {
    int w = 0, h = 0;
    unsigned char* px = NULL;
    if (!__nexa_gfx_decode_rgba((const unsigned char*)bytes.data(), (int)bytes.size(), &w, &h, &px) || !px) {
        return 0;
    }
    return __nexa_gfx_store_img(w, h, px, "");
}

static int __nexa_gfx_image(const std::string& path) {
    if (path.empty()) return 0;
    for (size_t i = 1; i < __nexa_img_paths.size(); i++) {
        if (__nexa_img_paths[i] == path && __nexa_imgs[i].px) return (int)i;
    }
    std::string bytes = __nexa_gfx_read_file(path);
    if (bytes.empty()) return 0;
    int w = 0, h = 0;
    unsigned char* px = NULL;
    if (!__nexa_gfx_decode_rgba((const unsigned char*)bytes.data(), (int)bytes.size(), &w, &h, &px) || !px) {
        return 0;
    }
    return __nexa_gfx_store_img(w, h, px, path);
}
)NEXA_GFX";
    if (need.upload) out += R"NEXA_GFX(
// gfx.upload: a picture the program made, into the table gfx.image fills, so every
// gfx.blit form draws it. `into`, a handle already in the table, is refilled in
// place -- a picture redrawn every frame reuses one image and, at the same size,
// one buffer. 0 when the size is out of range or the pixels do not fill it.
static unsigned char* __nexa_gfx_upload_slot(int w, int h, int into, int* id) {
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return nullptr;
    if (__nexa_imgs.empty()) {
        __nexa_GfxImg z;
        z.w = 0;
        z.h = 0;
        z.px = NULL;
        __nexa_imgs.push_back(z);
        __nexa_img_paths.push_back("");
    }
    const size_t n = (size_t)w * (size_t)h * 4;
    if (into >= 1 && into < (int)__nexa_imgs.size()) {
        __nexa_GfxImg& im = __nexa_imgs[(size_t)into];
        if (!im.px || im.w != w || im.h != h) {
            delete[] im.px;
            im.px = new unsigned char[n];
            im.w = w;
            im.h = h;
        }
        // No longer what that file holds: gfx.image(path) must load it afresh.
        __nexa_img_paths[(size_t)into].clear();
        *id = into;
        return im.px;
    }
    __nexa_GfxImg im;
    im.w = w;
    im.h = h;
    im.px = new unsigned char[n];
    __nexa_imgs.push_back(im);
    __nexa_img_paths.push_back("");
    *id = (int)__nexa_imgs.size() - 1;
    return im.px;
}

template <class V>
static int __nexa_gfx_upload(int w, int h, const std::vector<V>& pixels, int into) {
    if (w < 1 || h < 1 || w > 4096 || h > 4096 || pixels.size() != (size_t)w * (size_t)h) return 0;
    int id = 0;
    unsigned char* px = __nexa_gfx_upload_slot(w, h, into, &id);
    if (!px) return 0;
    const size_t n = pixels.size();
    for (size_t i = 0; i < n; i++) {
        const unsigned long long v = (unsigned long long)pixels[i];
        px[i * 4] = (unsigned char)(v >> 16);
        px[i * 4 + 1] = (unsigned char)(v >> 8);
        px[i * 4 + 2] = (unsigned char)v;
        px[i * 4 + 3] = 255;
    }
    return id;
}

static int __nexa_gfx_upload(int w, int h, const std::string& rgba, int into) {
    if (w < 1 || h < 1 || w > 4096 || h > 4096 || rgba.size() != (size_t)w * (size_t)h * 4) return 0;
    int id = 0;
    unsigned char* px = __nexa_gfx_upload_slot(w, h, into, &id);
    if (!px) return 0;
    std::memcpy(px, rgba.data(), rgba.size());
    return id;
}
)NEXA_GFX";
    if (need.imageStore) out += R"NEXA_GFX(
static int __nexa_gfx_image_w(int id) {
    if (id < 1 || id >= (int)__nexa_imgs.size() || !__nexa_imgs[(size_t)id].px) return 0;
    return __nexa_imgs[(size_t)id].w;
}

static int __nexa_gfx_image_h(int id) {
    if (id < 1 || id >= (int)__nexa_imgs.size() || !__nexa_imgs[(size_t)id].px) return 0;
    return __nexa_imgs[(size_t)id].h;
}
)NEXA_GFX";
    if (need.blit) out += R"NEXA_GFX(
// [nexa:blit-begin]
static int __nexa_gfx_blit(int x, int y, int id, int dw, int dh, int sx, int sy, int sw, int sh) {
    if (!__nexa_g.fb || !(__nexa_g.ready || __nexa_g.overlay)) return 0;
    if (id < 1 || id >= (int)__nexa_imgs.size()) return 0;
    const __nexa_GfxImg& im = __nexa_imgs[(size_t)id];
    if (!im.px || im.w < 1 || im.h < 1) return 0;
    if (sw > 0 && sh > 0) {
        if (sx < 0) { sw += sx; sx = 0; }
        if (sy < 0) { sh += sy; sy = 0; }
        if (sx >= im.w || sy >= im.h || sw < 1 || sh < 1) return 0;
        if (sx + sw > im.w) sw = im.w - sx;
        if (sy + sh > im.h) sh = im.h - sy;
        if (sw < 1 || sh < 1) return 0;
    } else {
        sx = 0;
        sy = 0;
        sw = im.w;
        sh = im.h;
    }
    // A negative destination size mirrors the image on that axis. The box the
    // image lands in does not move: it is still |dw| wide starting at x and
    // |dh| tall starting at y, only the sampling runs the other way. Widths
    // are carried as long long from here on, so INT_MIN negates and a
    // destination the size of the coordinate space cannot overflow.
    long long DW = dw;
    long long DH = dh;
    int flipx = DW < 0;
    int flipy = DH < 0;
    if (flipx) DW = -DW;
    if (flipy) DH = -DH;
    if (DW < 1) DW = sw;
    if (DH < 1) DH = sh;
    long long X = x;
    long long Y = y;
    // Walk only the part of the destination box that is on screen. Clipping
    // per pixel instead would make a blit scaled to two billion pixels wide
    // spin for an hour to draw the twelve of them that are visible.
    long long yy0 = -Y > 0 ? -Y : 0;
    long long yy1 = DH < (long long)__nexa_g.h - Y ? DH : (long long)__nexa_g.h - Y;
    long long xx0 = -X > 0 ? -X : 0;
    long long xx1 = DW < (long long)__nexa_g.w - X ? DW : (long long)__nexa_g.w - X;
    if (yy0 >= yy1 || xx0 >= xx1) return 0;
    int ga = __nexa_gfx_alpha_get();
    int drew = 0;
    if (!flipx && !flipy && DW == sw && DH == sh) {
        // Drawn 1:1, which is most blits: each row of the image is a run of the
        // framebuffer's, so the source pixel is an offset, not two divisions.
        const int run = (int)(xx1 - xx0);
        for (long long yy = yy0; yy < yy1; yy++) {
            const int py = (int)(Y + yy);
            const unsigned char* s = im.px + ((size_t)(sy + yy) * (size_t)im.w + (size_t)(sx + xx0)) * 4;
            int i = (py * __nexa_g.w + (int)(X + xx0)) * 4;
            // A row with nothing see-through in it, at the default alpha, is a copy:
            // straight across where the framebuffer keeps RGBA as the image does,
            // with red and blue swapped where it keeps BGRA (Windows).
            bool opaque = ga == 255;
            for (int k = 0; opaque && k < run; k++) opaque = s[k * 4 + 3] == 255;
            if (opaque) {
                unsigned char* d = __nexa_g.fb + i;
#ifdef _WIN32
                for (int k = 0; k < run; k++) {
                    d[k * 4] = s[k * 4 + 2];
                    d[k * 4 + 1] = s[k * 4 + 1];
                    d[k * 4 + 2] = s[k * 4];
                    d[k * 4 + 3] = 255;
                }
#else
                std::memcpy(d, s, (size_t)run * 4);
#endif
            } else {
                for (int k = 0; k < run; k++, s += 4, i += 4) {
                    int A = s[3];
                    if (ga != 255) A = (A * ga + 127) / 255;
                    __nexa_gfx_put_a(i, s[0], s[1], s[2], (unsigned char)A);
                }
            }
            drew = 1;
        }
        return drew;
    }
    for (long long yy = yy0; yy < yy1; yy++) {
        int py = (int)(Y + yy);
        long long ty = flipy ? DH - 1 - yy : yy;
        int srcy = sy + (int)(ty * sh / DH);
        if (srcy < sy) srcy = sy;
        if (srcy >= sy + sh) srcy = sy + sh - 1;
        for (long long xx = xx0; xx < xx1; xx++) {
            int px = (int)(X + xx);
            long long tx = flipx ? DW - 1 - xx : xx;
            int srcx = sx + (int)(tx * sw / DW);
            if (srcx < sx) srcx = sx;
            if (srcx >= sx + sw) srcx = sx + sw - 1;
            const unsigned char* s = im.px + ((size_t)srcy * (size_t)im.w + (size_t)srcx) * 4;
            // Image alpha and the global draw alpha multiply, so gfx.alpha
            // fades a blit the same way it fades a shape, and an opaque image
            // at the default alpha still takes the straight-copy path.
            int A = s[3];
            if (ga != 255) A = (A * ga + 127) / 255;
            __nexa_gfx_put_a((py * __nexa_g.w + px) * 4, s[0], s[1], s[2], (unsigned char)A);
            drew = 1;
        }
    }
    return drew;
}
// [nexa:blit-end]

static int __nexa_gfx_blit_path(int x, int y, const std::string& path, int dw, int dh, int sx, int sy, int sw, int sh) {
    return __nexa_gfx_blit(x, y, __nexa_gfx_image(path), dw, dh, sx, sy, sw, sh);
}
)NEXA_GFX";
    if (need.blitRot) out += R"NEXA_GFX(
// [nexa:blitrot-begin]
// A rotated blit, by inverse mapping: rather than turning each source pixel
// into the framebuffer -- which scatters them and leaves holes between --
// every pixel of the rotated box's bounding box is turned *back* into the
// destination box and asks which source pixel it landed on. Nothing is drawn
// twice and nothing is missed.
static int __nexa_gfx_blit_rot(int x, int y, int id, double angle, int dw, int dh) {
    if (!__nexa_g.fb || !(__nexa_g.ready || __nexa_g.overlay)) return 0;
    if (id < 1 || id >= (int)__nexa_imgs.size()) return 0;
    const __nexa_GfxImg& im = __nexa_imgs[(size_t)id];
    if (!im.px || im.w < 1 || im.h < 1) return 0;
    // The destination box is read exactly as gfx.blit reads it: |dw| by |dh|
    // at x,y, a negative size mirroring that axis without moving the box, and
    // an omitted one (0) meaning the image's own size.
    long long DW = dw;
    long long DH = dh;
    int flipx = DW < 0;
    int flipy = DH < 0;
    if (flipx) DW = -DW;
    if (flipy) DH = -DH;
    if (DW < 1) DW = im.w;
    if (DH < 1) DH = im.h;
    double cs, sn;
    __nexa_gfx_cos_sin(angle, &cs, &sn);
    double halfw = (double)DW * 0.5;
    double halfh = (double)DH * 0.5;
    double ox = (double)x + halfw;   // the centre the box turns about
    double oy = (double)y + halfh;
    // The turned box's bounding box, clipped to the framebuffer before the
    // loop rather than inside it: a sprite scaled to two billion pixels wide
    // must cost the twelve of them that are on screen, not the two billion.
    double ex = std::fabs(halfw * cs) + std::fabs(halfh * sn);
    double ey = std::fabs(halfw * sn) + std::fabs(halfh * cs);
    long long px0 = (long long)std::floor(ox - ex);
    long long px1 = (long long)std::ceil(ox + ex);
    long long py0 = (long long)std::floor(oy - ey);
    long long py1 = (long long)std::ceil(oy + ey);
    if (px0 < 0) px0 = 0;
    if (py0 < 0) py0 = 0;
    if (px1 > (long long)__nexa_g.w - 1) px1 = (long long)__nexa_g.w - 1;
    if (py1 > (long long)__nexa_g.h - 1) py1 = (long long)__nexa_g.h - 1;
    if (px0 > px1 || py0 > py1) return 0;
    int ga = __nexa_gfx_alpha_get();
    int drew = 0;
    for (long long py = py0; py <= py1; py++) {
        double dy = (double)py + 0.5 - oy;
        for (long long px = px0; px <= px1; px++) {
            double dx = (double)px + 0.5 - ox;
            // Turn the pixel's centre back the other way. Landing outside the
            // box is what makes the corners of the bounding box transparent.
            double u = dx * cs + dy * sn + halfw;
            double v = dy * cs - dx * sn + halfh;
            if (u < 0.0 || v < 0.0 || u >= (double)DW || v >= (double)DH) continue;
            long long tx = (long long)u;
            long long ty = (long long)v;
            if (tx > DW - 1) tx = DW - 1;   // u < DW already; rounding insurance
            if (ty > DH - 1) ty = DH - 1;
            // Mirror the texel index, not the continuous coordinate, exactly
            // as gfx.blit does. At a quarter turn the back-mapped u lands on a
            // whole number whenever the box's width and height disagree in
            // parity, and flipping before the truncation would slide the whole
            // sprite one texel -- dropping an edge row and doubling the other.
            if (flipx) tx = DW - 1 - tx;
            if (flipy) ty = DH - 1 - ty;
            int srcx = (int)(tx * (long long)im.w / DW);
            int srcy = (int)(ty * (long long)im.h / DH);
            const unsigned char* s = im.px + ((size_t)srcy * (size_t)im.w + (size_t)srcx) * 4;
            int A = s[3];
            if (ga != 255) A = (A * ga + 127) / 255;
            __nexa_gfx_put_a((int)((py * (long long)__nexa_g.w + px) * 4), s[0], s[1], s[2],
                             (unsigned char)A);
            drew = 1;
        }
    }
    return drew;
}
// [nexa:blitrot-end]

static int __nexa_gfx_blit_rot_path(int x, int y, const std::string& path, double angle, int dw, int dh) {
    return __nexa_gfx_blit_rot(x, y, __nexa_gfx_image(path), angle, dw, dh);
}
)NEXA_GFX";
    if (need.icon) out += R"NEXA_GFX(
// [nexa:icon-begin]
#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
// Nearest-neighbour scale of a loaded image into a w by h RGBA buffer, for the
// two backends that need a size of their own: Win32 wants square icons, and
// X11 will not thank you for a window property holding a four-megapixel
// photograph. macOS and the browser take the artwork at its own size and scale
// it themselves, so neither reaches this.
static void __nexa_gfx_icon_pixels(const __nexa_GfxImg& im, int w, int h, unsigned char* out) {
    for (int y = 0; y < h; y++) {
        int sy = (int)((long long)y * (long long)im.h / (long long)h);
        if (sy > im.h - 1) sy = im.h - 1;
        for (int x = 0; x < w; x++) {
            int sx = (int)((long long)x * (long long)im.w / (long long)w);
            if (sx > im.w - 1) sx = im.w - 1;
            const unsigned char* s = im.px + ((size_t)sy * (size_t)im.w + (size_t)sx) * 4;
            unsigned char* d = out + ((size_t)y * (size_t)w + (size_t)x) * 4;
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = s[3];
        }
    }
}
#endif
)NEXA_GFX";
    if (need.icon) out += R"NEXA_GFX(
#ifdef _WIN32
// One HICON at one square size. The colour bitmap carries the alpha channel,
// so the mask is all zeroes -- "no pixel is transparent by the mask" -- and
// the per-pixel alpha decides what shows, which is what a modern icon wants.
static HICON __nexa_gfx_win_icon(const __nexa_GfxImg& im, int size) {
    BITMAPINFO bi;
    std::memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = GetDC(nullptr);
    HBITMAP colour = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!colour || !bits) {
        if (colour) DeleteObject(colour);
        return nullptr;
    }
    std::vector<unsigned char> rgba((size_t)size * (size_t)size * 4);
    __nexa_gfx_icon_pixels(im, size, size, rgba.data());
    unsigned char* d = (unsigned char*)bits;
    for (size_t i = 0; i < rgba.size(); i += 4) {
        d[i + 0] = rgba[i + 2];
        d[i + 1] = rgba[i + 1];
        d[i + 2] = rgba[i + 0];
        d[i + 3] = rgba[i + 3];
    }
    // Monochrome scanlines are WORD aligned; zeroed, so the mask hides nothing.
    std::vector<unsigned char> mbits((size_t)(((size + 15) / 16) * 2) * (size_t)size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, mbits.data());
    HICON ic = nullptr;
    if (mask) {
        ICONINFO ii;
        std::memset(&ii, 0, sizeof(ii));
        ii.fIcon = TRUE;
        ii.hbmMask = mask;
        ii.hbmColor = colour;
        ic = CreateIconIndirect(&ii);
        DeleteObject(mask);
    }
    DeleteObject(colour);
    return ic;
}
#endif

// gfx.icon: hand the window an image to wear. 1 when the platform took it.
static int __nexa_gfx_icon(int id) {
    if (!__nexa_g.ready) return 0;
    if (id < 1 || id >= (int)__nexa_imgs.size()) return 0;
    const __nexa_GfxImg& im = __nexa_imgs[(size_t)id];
    if (!im.px || im.w < 1 || im.h < 1) return 0;
#ifdef __EMSCRIPTEN__
    // The page's favicon is the nearest thing a canvas has to a window icon,
    // and a canvas plus toDataURL is the whole encoder, so it is worth doing.
    EM_ASM(({
        var w = $1, h = $2;
        var cv = document.createElement('canvas');
        cv.width = w;
        cv.height = h;
        var cx = cv.getContext('2d');
        var id = cx.createImageData(w, h);
        id.data.set(HEAPU8.subarray($0, $0 + w * h * 4));
        cx.putImageData(id, 0, 0);
        var link = document.querySelector("link[rel~='icon']");
        if (!link) {
            link = document.createElement('link');
            link.rel = 'icon';
            document.head.appendChild(link);
        }
        link.href = cv.toDataURL('image/png');
    }), im.px, im.w, im.h);
    return 1;
#elif defined(_WIN32)
    if (!__nexa_g.hwnd) return 0;
    HICON big = __nexa_gfx_win_icon(im, 32);
    HICON small_ = __nexa_gfx_win_icon(im, 16);
    if (!big && !small_) return 0;
    if (big) SendMessageA(__nexa_g.hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
    if (small_) SendMessageA(__nexa_g.hwnd, WM_SETICON, ICON_SMALL, (LPARAM)small_);
    // Only now: the window was still drawing the old ones a moment ago.
    if (__nexa_g.icon_big) DestroyIcon(__nexa_g.icon_big);
    if (__nexa_g.icon_small) DestroyIcon(__nexa_g.icon_small);
    __nexa_g.icon_big = big;
    __nexa_g.icon_small = small_;
    return 1;
#elif defined(__APPLE__)
    if (!__nexa_gfx_nswin) return 0;
    @autoreleasepool {
        NSBitmapImageRep* rep = [[NSBitmapImageRep alloc]
            initWithBitmapDataPlanes:NULL
                          pixelsWide:im.w
                          pixelsHigh:im.h
                       bitsPerSample:8
                     samplesPerPixel:4
                            hasAlpha:YES
                            isPlanar:NO
                      colorSpaceName:NSDeviceRGBColorSpace
                        bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
                         bytesPerRow:im.w * 4
                        bitsPerPixel:32];
        if (!rep) return 0;
        std::memcpy([rep bitmapData], im.px, (size_t)im.w * (size_t)im.h * 4);
        NSImage* img = [[NSImage alloc] initWithSize:NSMakeSize(im.w, im.h)];
        [img addRepresentation:rep];
        [NSApp setApplicationIconImage:img];
        return 1;
    }
#elif defined(__linux__)
    if (!__nexa_g.dpy || !__nexa_g.win) return 0;
    // _NET_WM_ICON is width, height, then one 32-bit ARGB pixel per cell, in a
    // property whose 32-bit format means `long` on this side of the wire. Big
    // artwork is scaled down first: this is a title-bar icon, and a property
    // holding a four-megapixel photograph helps nobody.
    int tw = im.w;
    int th = im.h;
    if (tw > 128 || th > 128) {
        double f = 128.0 / (double)(tw > th ? tw : th);
        tw = (int)((double)tw * f);
        th = (int)((double)th * f);
        if (tw < 1) tw = 1;
        if (th < 1) th = 1;
    }
    std::vector<unsigned char> rgba((size_t)tw * (size_t)th * 4);
    __nexa_gfx_icon_pixels(im, tw, th, rgba.data());
    std::vector<long> prop((size_t)tw * (size_t)th + 2);
    prop[0] = tw;
    prop[1] = th;
    for (size_t i = 0; i < (size_t)tw * (size_t)th; i++) {
        const unsigned char* s = &rgba[i * 4];
        prop[i + 2] = ((long)s[3] << 24) | ((long)s[0] << 16) | ((long)s[1] << 8) | (long)s[2];
    }
    Atom net_icon = XInternAtom(__nexa_g.dpy, "_NET_WM_ICON", False);
    Atom cardinal = XInternAtom(__nexa_g.dpy, "CARDINAL", False);
    XChangeProperty(__nexa_g.dpy, __nexa_g.win, net_icon, cardinal, 32, PropModeReplace,
                    (const unsigned char*)prop.data(), (int)prop.size());
    XFlush(__nexa_g.dpy);
    return 1;
#else
    return 0;
#endif
}

static int __nexa_gfx_icon_path(const std::string& path) {
    return __nexa_gfx_icon(__nexa_gfx_image(path));
}

// WM_SETICON borrows an icon, it does not adopt it, so the two we made are
// ours to destroy when the window they were drawn on goes away.
static void __nexa_gfx_icon_reset() {
#ifdef _WIN32
    if (__nexa_g.icon_big) DestroyIcon(__nexa_g.icon_big);
    if (__nexa_g.icon_small) DestroyIcon(__nexa_g.icon_small);
    __nexa_g.icon_big = nullptr;
    __nexa_g.icon_small = nullptr;
#endif
}
// [nexa:icon-end]
)NEXA_GFX";
    if (need.save) out += R"NEXA_GFX(
// [nexa:screenshot-begin]
// gfx.save writes a 24-bit uncompressed BMP: every platform can read one, and
// writing one needs nothing but fwrite -- no encoder, no OS imaging library, no
// new dependency on the WASM build. The framebuffer is read back through
// __nexa_gfx_get, so the BGRA/RGBA difference between the platforms is already
// handled in one place.
//
// 24 bits is three channels, so a screenshot of a see-through window is the
// colours and not the see-through-ness: a pixel the program never drew saves
// as the colour it was last cleared to, the same colour gfx.get reports for
// it. That is a deliberate answer rather than an oversight. The alternative --
// a 32-bit BMP -- is read as opaque by half the software that opens one, so it
// would trade a screenshot that is right about the colours for one that is
// wrong in a way nobody can see until they look at it somewhere else.
static void __nexa_gfx_le32(std::string& out, unsigned int v) {
    out.push_back((char)(unsigned char)(v & 0xFF));
    out.push_back((char)(unsigned char)((v >> 8) & 0xFF));
    out.push_back((char)(unsigned char)((v >> 16) & 0xFF));
    out.push_back((char)(unsigned char)((v >> 24) & 0xFF));
}

static void __nexa_gfx_le16(std::string& out, unsigned int v) {
    out.push_back((char)(unsigned char)(v & 0xFF));
    out.push_back((char)(unsigned char)((v >> 8) & 0xFF));
}

static int __nexa_gfx_save(const std::string& path) {
    if (path.empty()) return 0;
    if (!__nexa_g.fb || !(__nexa_g.ready || __nexa_g.overlay)) return 0;
    int w = __nexa_g.w;
    int h = __nexa_g.h;
    if (w < 1 || h < 1) return 0;
    size_t stride = ((size_t)w * 3 + 3) & ~(size_t)3;
    size_t pixels = stride * (size_t)h;
    std::string out;
    out.reserve(54 + pixels);
    out.push_back('B');
    out.push_back('M');
    __nexa_gfx_le32(out, (unsigned int)(54 + pixels));
    __nexa_gfx_le32(out, 0);
    __nexa_gfx_le32(out, 54);
    __nexa_gfx_le32(out, 40);
    __nexa_gfx_le32(out, (unsigned int)w);
    __nexa_gfx_le32(out, (unsigned int)h);
    __nexa_gfx_le16(out, 1);
    __nexa_gfx_le16(out, 24);
    __nexa_gfx_le32(out, 0);
    __nexa_gfx_le32(out, (unsigned int)pixels);
    __nexa_gfx_le32(out, 2835);
    __nexa_gfx_le32(out, 2835);
    __nexa_gfx_le32(out, 0);
    __nexa_gfx_le32(out, 0);
    // A BMP with a positive height is stored bottom row first.
    for (int y = h - 1; y >= 0; y--) {
        size_t row = out.size();
        for (int x = 0; x < w; x++) {
            int c = __nexa_gfx_get(x, y);
            if (c < 0) c = 0;
            out.push_back((char)(unsigned char)(c & 0xFF));
            out.push_back((char)(unsigned char)((c >> 8) & 0xFF));
            out.push_back((char)(unsigned char)((c >> 16) & 0xFF));
        }
        while (out.size() - row < stride) out.push_back('\0');
    }
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return 0;
    size_t n = std::fwrite(out.data(), 1, out.size(), f);
    // A short write is a full failure: a truncated BMP is not a screenshot.
    if (std::fclose(f) != 0 || n != out.size()) return 0;
    return 1;
}
// [nexa:screenshot-end]
)NEXA_GFX";
    // The filter spec is sanitised rather than passed through because only a
    // narrow set of characters can mean anything in a filter on any of the
    // three backends that have one. Only the dialog has a filter, so it is the
    // dialog's -- and, like the key half above, it is emitted where it always
    // was so that a program using both gets the file it always got.
    if (need.openDialog) out += R"NEXA_GFX(
static std::string __nexa_gfx_filter_safe(const std::string& spec) {
    std::string o;
    for (char c : spec) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
            || c == '*' || c == '.' || c == ';' || c == ',' || c == ' ' || c == '|') {
            o += c;
        }
    }
    return o;
}
)NEXA_GFX";
    if (need.drop) out += R"NEXA_GFX(
static std::string __nexa_gfx_drop() {
#ifdef __EMSCRIPTEN__
    __nexa_gfx_poll();
#endif
    std::string p = __nexa_g.drop_path;
    __nexa_g.drop_path.clear();
    return p;
}
)NEXA_GFX";
    if (need.openDialog) out += R"NEXA_GFX(
static std::string __nexa_gfx_opendialog(const std::string& spec) {
#ifdef __EMSCRIPTEN__
    EM_ASM(({
        var i = document.getElementById('nexa-file');
        if (i) i.click();
    }));
    return std::string();
#elif defined(_WIN32)
    char file[MAX_PATH];
    file[0] = 0;
    std::string filt = "Files";
    filt.push_back('\0');
    std::string pat = __nexa_gfx_filter_safe(spec);
    if (pat.empty()) pat = "*.*";
    filt += pat;
    filt.push_back('\0');
    filt += "All files";
    filt.push_back('\0');
    filt += "*.*";
    filt.push_back('\0');
    filt.push_back('\0');
    OPENFILENAMEA ofn;
    std::memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = __nexa_g.hwnd;
    ofn.lpstrFilter = filt.c_str();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = "Open";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn)) return std::string(file);
    return std::string();
#elif defined(__APPLE__)
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        [panel setCanChooseFiles:YES];
        [panel setCanChooseDirectories:NO];
        [panel setAllowsMultipleSelection:NO];
        [panel setTitle:@"Open"];
        if ([panel runModal] != NSModalResponseOK) return std::string();
        NSURL* url = [[panel URLs] firstObject];
        if (!url) return std::string();
        NSString* p = [url path];
        if (!p) return std::string();
        return std::string([p UTF8String]);
    }
#elif defined(__linux__)
    std::string pat = __nexa_gfx_filter_safe(spec);
    for (char& c : pat) if (c == ';') c = ' ';
    std::string cmd;
    if (std::system("command -v zenity >/dev/null 2>&1") == 0) {
        cmd = "zenity --file-selection --title='Open'";
        if (!pat.empty()) cmd += " --file-filter='Files | " + pat + "'";
    } else if (std::system("command -v kdialog >/dev/null 2>&1") == 0) {
        cmd = "kdialog --getopenfilename . '" + (pat.empty() ? std::string("*") : pat) + "'";
    } else {
        return std::string();
    }
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return std::string();
    char buf[4096];
    std::string out;
    while (fgets(buf, sizeof(buf), pipe)) out += buf;
    pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
#else
    (void)spec;
    return std::string();
#endif
}
)NEXA_GFX";
    return gfxStdHeadersFor(out) + out;
}

// The sound stack: one 16-bit mono PCM stream, four backends, and the mixer
// that rides on top of it. Emitted on its own rather than as part of a window
// runtime because it belongs to neither one.
//
// std/gfx and std/gfx3d both play sound, and there can only be one of this in
// a program. Not for tidiness: a second copy would be a second mixer opening
// the same device a second time, which on waveOut gets you two streams fighting
// over the speaker and on /dev/dsp simply fails, so a program that drew in 2D
// and 3D would have broken audio in a way neither module could explain. There
// is nothing per-window in here either -- __nexa_gfx_poll tops the mixer up
// ahead of its own window check, precisely because the stream is not owned by a
// window and a program can play a sound without opening one. So this is emitted
// once, before either runtime, and both reach the same mixer.
//
// Every backend is the same shape -- a staging buffer of NEXA_PCM_LEN samples
// that gfx.sample fills and a submit that hands it to the device when it is
// full -- so the only thing that differs below the ladder is how a block of
// samples reaches a speaker.
//
// The whole backend is bracketed by [nexa:audio-*] markers that are emitted
// into the generated program on purpose (unlike the [nexa:rasterizers-*] pairs
// in gfxRuntimeCpp, which are lifted out of this header). No machine has all
// four devices, and this one has none of them, so Tests/gfx_sound_cases.sh cuts
// the marked range out of a generated file and drops in a speaker that simply
// remembers -- which is how the mixer gets executed and checked here rather
// than merely compiled. Keep the markers on their own comment lines and keep
// everything a backend needs between them.
//
// An `#include` inside a branch below is safe to repeat: the dedup pass
// (dedupUnconditionalIncludes in PlatformEmit.hpp) only drops a duplicate when
// an unguarded copy is already in the file, so it can never leave a branch
// without a header that slicing then needs. It did once -- <thread> in the
// AudioQueue branch swallowed std/thread's copy and broke every non-Apple build
// that mixed gfx.play with thread.spawn -- which is what that pass now exists
// to prevent.
//
// wantAudio is the raw stream (gfx.audio/sample/audio_queued/audio_flush) and
// wantSound the mixer above it (gfx.sound/play/loop/stop/volume). The mixer
// sends its output through the stream and opens it itself, so wantSound implies
// wantAudio; the caller is where that closure is worked out.
inline std::string soundStackCpp(bool wantAudio, bool wantSound) {
    std::string out;
    // Both the WAV loader here and the image decoder in gfxRuntimeCpp start by
    // slurping a file, and either may be the only one present -- so each emits
    // the helper and the guard makes the second copy harmless. Cheaper than
    // threading "did the other one already do it" between two runtimes that are
    // otherwise independent.
    if (wantSound) out += R"NEXA_GFX(
#ifndef NEXA_GFX_READ_FILE
#define NEXA_GFX_READ_FILE
static std::string __nexa_gfx_read_file(const std::string& path) {
    if (path.empty()) return std::string();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        if (out.size() + n > (size_t)80 * 1024 * 1024) {
            std::fclose(f);
            return std::string();
        }
        out.append(buf, n);
    }
    std::fclose(f);
    return out;
}
#endif
)NEXA_GFX";
    // The platform headers this block needs are named here rather than left to
    // a window runtime: this is emitted whether or not either of them is, and
    // ahead of both, so anything it borrowed would arrive too late. Every one is
    // guarded, and the dedup pass leaves a guarded copy alone, so a program with
    // a window names them twice and includes them once.
    //
    // Outside the [nexa:audio-*] markers on purpose, and this is not a detail:
    // Tests/gfx_sound_cases.sh cuts the marked range out and drops a fake
    // speaker in its place, so a header inside it is a header that vanishes from
    // the sliced file. <windows.h> is not the audio backend's alone -- the whole
    // Win32 window is written against it -- and putting it between the markers
    // took it away from gfx's own core, which is exactly the failure the markers
    // warn about. What the slicer replaces is the device, not the headers.
    if (wantAudio) out += R"NEXA_GFX(
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// waveOut, which is the whole Windows audio backend.
#include <mmsystem.h>
#elif defined(__EMSCRIPTEN__)
// EM_ASM, which is how a block of samples reaches a WebAudio node.
#include <emscripten.h>
#endif
// [nexa:audio-backend-begin]
#ifdef _WIN32
#define NEXA_PCM_BUFS 4
#define NEXA_PCM_LEN 2048
static HWAVEOUT __nexa_wo = NULL;
static WAVEHDR __nexa_wh[NEXA_PCM_BUFS];
static short __nexa_wb[NEXA_PCM_BUFS][NEXA_PCM_LEN];
static int __nexa_wf = 0;
static int __nexa_wn = 0;
static int __nexa_audio_rate = 0;

static void __nexa_gfx_audio_close() {
    if (!__nexa_wo) return;
    waveOutReset(__nexa_wo);
    for (int i = 0; i < NEXA_PCM_BUFS; i++) {
        if (__nexa_wh[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(__nexa_wo, &__nexa_wh[i], sizeof(WAVEHDR));
        std::memset(&__nexa_wh[i], 0, sizeof(WAVEHDR));
    }
    waveOutClose(__nexa_wo);
    __nexa_wo = NULL;
    __nexa_wf = 0;
    __nexa_wn = 0;
    __nexa_audio_rate = 0;
}

static int __nexa_audio_free_buf() {
    for (int n = 0; n < 80; n++) {
        int i = 0;
        while (i < NEXA_PCM_BUFS) {
            DWORD f = __nexa_wh[i].dwFlags;
            if (!(f & WHDR_INQUEUE)) return i;
            i++;
        }
        Sleep(1);
    }
    return -1;
}

static void __nexa_audio_submit() {
    if (!__nexa_wo || __nexa_wn < 1) return;
    int i = __nexa_audio_free_buf();
    if (i < 0) {
        __nexa_wn = 0;
        return;
    }
    if (i != __nexa_wf) {
        int n = 0;
        while (n < __nexa_wn) {
            __nexa_wb[i][n] = __nexa_wb[__nexa_wf][n];
            n++;
        }
        __nexa_wf = i;
    }
    __nexa_wh[i].lpData = (LPSTR)__nexa_wb[i];
    __nexa_wh[i].dwBufferLength = (DWORD)(__nexa_wn * (int)sizeof(short));
    __nexa_wh[i].dwFlags = WHDR_PREPARED;
    __nexa_wh[i].dwLoops = 0;
    waveOutWrite(__nexa_wo, &__nexa_wh[i], sizeof(WAVEHDR));
    __nexa_wn = 0;
    __nexa_wf = (__nexa_wf + 1) % NEXA_PCM_BUFS;
}

static int __nexa_gfx_audio(int rate) {
    if (rate < 8000 || rate > 96000) rate = 44100;
    if (__nexa_wo && __nexa_audio_rate == rate) return 1;
    __nexa_gfx_audio_close();
    WAVEFORMATEX fmt;
    std::memset(&fmt, 0, sizeof(fmt));
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = (DWORD)rate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 2;
    fmt.nAvgBytesPerSec = (DWORD)(rate * 2);
    if (waveOutOpen(&__nexa_wo, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        __nexa_wo = NULL;
        return 0;
    }
    int i = 0;
    while (i < NEXA_PCM_BUFS) {
        std::memset(&__nexa_wh[i], 0, sizeof(WAVEHDR));
        __nexa_wh[i].lpData = (LPSTR)__nexa_wb[i];
        __nexa_wh[i].dwBufferLength = (DWORD)(NEXA_PCM_LEN * (int)sizeof(short));
        waveOutPrepareHeader(__nexa_wo, &__nexa_wh[i], sizeof(WAVEHDR));
        i++;
    }
    __nexa_wf = 0;
    __nexa_wn = 0;
    __nexa_audio_rate = rate;
    return 1;
}

static int __nexa_gfx_sample(int s) {
    if (!__nexa_wo) return 0;
    if (s < -32768) s = -32768;
    if (s > 32767) s = 32767;
    if (__nexa_wn >= NEXA_PCM_LEN) __nexa_audio_submit();
    if (__nexa_wn >= NEXA_PCM_LEN) return 0;
    __nexa_wb[__nexa_wf][__nexa_wn] = (short)s;
    __nexa_wn++;
    if (__nexa_wn >= NEXA_PCM_LEN) __nexa_audio_submit();
    return 1;
}

static int __nexa_gfx_audio_queued() {
    if (!__nexa_wo) return 0;
    int n = __nexa_wn;
    int i = 0;
    while (i < NEXA_PCM_BUFS) {
        if (__nexa_wh[i].dwFlags & WHDR_INQUEUE) n += NEXA_PCM_LEN;
        i++;
    }
    return n;
}

static void __nexa_gfx_audio_flush() {
    if (__nexa_wn > 0) __nexa_audio_submit();
}
#elif defined(__EMSCRIPTEN__)
static int __nexa_audio_rate = 0;

static void __nexa_gfx_audio_close() {
    EM_ASM(({
        var ac = Module["nexaAC"];
        if (ac && ac.close) ac.close();
        Module["nexaAC"] = null;
        Module["nexaAQ"] = null;
        Module["nexaSP"] = null;
    }));
    __nexa_audio_rate = 0;
}

static int __nexa_gfx_audio(int rate) {
    if (rate < 8000 || rate > 96000) rate = 44100;
    if (__nexa_audio_rate == rate) {
        EM_ASM(({
            var ac = Module["nexaAC"];
            if (ac && ac.state === "suspended") ac.resume();
        }));
        return 1;
    }
    __nexa_gfx_audio_close();
    EM_ASM(({
        var r = $0;
        var AC = window.AudioContext || window.webkitAudioContext;
        if (!AC) return;
        var ac = new AC({sampleRate: r});
        Module["nexaAC"] = ac;
        Module["nexaAQ"] = [];
        var sp = ac.createScriptProcessor(2048, 0, 1);
        sp.onaudioprocess = function(ev) {
            var o = ev.outputBuffer.getChannelData(0);
            var q = Module["nexaAQ"];
            var i = 0;
            while (i < o.length) {
                if (q && q.length) o[i] = q.shift() / 32768.0;
                else o[i] = 0.0;
                i = i + 1;
            }
        };
        sp.connect(ac.destination);
        Module["nexaSP"] = sp;
        if (ac.state === "suspended") ac.resume();
    }), rate);
    __nexa_audio_rate = rate;
    return 1;
}

static int __nexa_gfx_sample(int s) {
    if (__nexa_audio_rate < 1) return 0;
    if (s < -32768) s = -32768;
    if (s > 32767) s = 32767;
    return EM_ASM_INT(({
        var q = Module["nexaAQ"];
        if (!q) return 0;
        if (q.length > 44100) return 0;
        q.push($0);
        return 1;
    }), s);
}

static int __nexa_gfx_audio_queued() {
    return EM_ASM_INT(({
        var q = Module["nexaAQ"];
        return q ? q.length : 0;
    }));
}

static void __nexa_gfx_audio_flush() {}
#elif defined(__APPLE__)
// AudioQueue: the same four-buffer ring as waveOut. AudioToolbox is a system
// framework, auto-linked next to Cocoa, so this costs the build nothing.
#include <AudioToolbox/AudioToolbox.h>
#include <atomic>
#include <chrono>
#include <thread>

#define NEXA_PCM_BUFS 4
#define NEXA_PCM_LEN 2048

static AudioQueueRef __nexa_aq = NULL;
static AudioQueueBufferRef __nexa_aqb[NEXA_PCM_BUFS];
// AudioQueue hands a buffer back on its own thread, so ownership of each buffer
// is the one thing here that crosses threads: the callback stores 0, the
// program stores 1 just before enqueueing, and nothing else is shared. The
// frame count next to it is written and read by the program only, and only
// consulted while busy is 1 -- which the program itself set, after writing it.
static std::atomic<int> __nexa_aq_busy[NEXA_PCM_BUFS];
static int __nexa_aq_frames[NEXA_PCM_BUFS];
static short __nexa_ab[NEXA_PCM_LEN];
static int __nexa_wn = 0;
static int __nexa_audio_rate = 0;

static void __nexa_aq_done(void* ud, AudioQueueRef q, AudioQueueBufferRef b) {
    (void)ud;
    (void)q;
    int i = 0;
    while (i < NEXA_PCM_BUFS) {
        // A buffer from a queue that has already been disposed matches nothing,
        // which is exactly the right answer.
        if (__nexa_aqb[i] == b) {
            __nexa_aq_busy[i].store(0, std::memory_order_release);
            return;
        }
        i++;
    }
}

static void __nexa_gfx_audio_close() {
    if (__nexa_aq) {
        // Synchronous, the way waveOutReset is: closing the stream drops
        // whatever had not been heard yet rather than blocking the program
        // until a tenth of a second of tail has played.
        AudioQueueStop(__nexa_aq, true);
        AudioQueueDispose(__nexa_aq, true);
        __nexa_aq = NULL;
    }
    int i = 0;
    while (i < NEXA_PCM_BUFS) {
        __nexa_aqb[i] = NULL;
        __nexa_aq_busy[i].store(0, std::memory_order_relaxed);
        __nexa_aq_frames[i] = 0;
        i++;
    }
    __nexa_wn = 0;
    __nexa_audio_rate = 0;
}

static int __nexa_audio_free_buf() {
    for (int n = 0; n < 80; n++) {
        int i = 0;
        while (i < NEXA_PCM_BUFS) {
            if (__nexa_aq_busy[i].load(std::memory_order_acquire) == 0) return i;
            i++;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return -1;
}

static void __nexa_audio_submit() {
    if (!__nexa_aq || __nexa_wn < 1) return;
    int i = __nexa_audio_free_buf();
    if (i < 0) {
        __nexa_wn = 0;
        return;
    }
    std::memcpy(__nexa_aqb[i]->mAudioData, __nexa_ab, (size_t)__nexa_wn * sizeof(short));
    __nexa_aqb[i]->mAudioDataByteSize = (UInt32)(__nexa_wn * (int)sizeof(short));
    __nexa_aq_frames[i] = __nexa_wn;
    __nexa_aq_busy[i].store(1, std::memory_order_release);
    if (AudioQueueEnqueueBuffer(__nexa_aq, __nexa_aqb[i], 0, NULL) != noErr) {
        __nexa_aq_busy[i].store(0, std::memory_order_release);
    }
    __nexa_wn = 0;
}

static int __nexa_gfx_audio(int rate) {
    if (rate < 8000 || rate > 96000) rate = 44100;
    if (__nexa_aq && __nexa_audio_rate == rate) return 1;
    __nexa_gfx_audio_close();
    AudioStreamBasicDescription d;
    std::memset(&d, 0, sizeof(d));
    d.mSampleRate = (Float64)rate;
    d.mFormatID = kAudioFormatLinearPCM;
    d.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    d.mFramesPerPacket = 1;
    d.mChannelsPerFrame = 1;
    d.mBitsPerChannel = 16;
    d.mBytesPerFrame = 2;
    d.mBytesPerPacket = 2;
    // A NULL run loop means the callback runs on a thread AudioToolbox owns,
    // which is what lets a game that never returns to the main loop keep
    // playing.
    if (AudioQueueNewOutput(&d, __nexa_aq_done, NULL, NULL, NULL, 0, &__nexa_aq) != noErr) {
        __nexa_aq = NULL;
        return 0;
    }
    int i = 0;
    while (i < NEXA_PCM_BUFS) {
        if (AudioQueueAllocateBuffer(__nexa_aq, (UInt32)(NEXA_PCM_LEN * (int)sizeof(short)),
                                     &__nexa_aqb[i]) != noErr) {
            AudioQueueDispose(__nexa_aq, true);
            __nexa_aq = NULL;
            return 0;
        }
        __nexa_aq_busy[i].store(0, std::memory_order_relaxed);
        __nexa_aq_frames[i] = 0;
        i++;
    }
    if (AudioQueueStart(__nexa_aq, NULL) != noErr) {
        AudioQueueDispose(__nexa_aq, true);
        __nexa_aq = NULL;
        return 0;
    }
    __nexa_wn = 0;
    __nexa_audio_rate = rate;
    return 1;
}

static int __nexa_gfx_sample(int s) {
    if (!__nexa_aq) return 0;
    if (s < -32768) s = -32768;
    if (s > 32767) s = 32767;
    if (__nexa_wn >= NEXA_PCM_LEN) __nexa_audio_submit();
    if (__nexa_wn >= NEXA_PCM_LEN) return 0;
    __nexa_ab[__nexa_wn] = (short)s;
    __nexa_wn++;
    if (__nexa_wn >= NEXA_PCM_LEN) __nexa_audio_submit();
    return 1;
}

static int __nexa_gfx_audio_queued() {
    if (!__nexa_aq) return 0;
    int n = __nexa_wn;
    int i = 0;
    while (i < NEXA_PCM_BUFS) {
        if (__nexa_aq_busy[i].load(std::memory_order_acquire)) n += __nexa_aq_frames[i];
        i++;
    }
    return n;
}

static void __nexa_gfx_audio_flush() {
    if (__nexa_wn > 0) __nexa_audio_submit();
}
#elif defined(__linux__)
// One way to reach a speaker: the kernel's own PCM interface, driven straight
// through ioctls on /dev/snd. Nothing is linked and nothing has to be
// installed -- no libasound, no development package, no sound server. That is
// the same bargain the X11 backend makes by writing out the protocol rather
// than linking libX11, and it is what lets a Nexa binary built on one Linux
// play on any other, container and appliance image included.
//
// The price is that the card is held exclusively for as long as a program has
// the stream open. On a desktop running PipeWire that means the sound server
// does not get the device while a Nexa program is playing, which is the honest
// trade for owing nothing to a userspace nobody promised would be there.
//
// If no card opens, gfx.audio() returns 0 -- which is what everything above it
// is already written to cope with.
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>

#define NEXA_PCM_LEN 2048

static short __nexa_ab[NEXA_PCM_LEN];
static int __nexa_wn = 0;
// The rate the stream is actually running at, which is what the mixer resamples
// every voice to, and separately the rate gfx.audio() was asked for. There is
// no plugin layer under this to resample for us, so a card that will only do
// 48000 gets fed 48000 and the mixer is told so. Keeping the asked-for rate is
// what stops the second gfx.audio(44100) on such a card from tearing the stream
// down and rebuilding it, over and over.
static int __nexa_audio_rate = 0;
static int __nexa_audio_asked = 0;

// --- the kernel's PCM interface ----------------------------------------------
//
// Everything from here to __nexa_snd_close is the uapi of sound/asound.h,
// hand-written because a build must not need a development package and kernel
// headers are one. It is safe to hand-write because the ioctl request number
// encodes the size of the struct it passes, so a kernel that changed either of
// them would break every ALSA program already compiled -- this is an ABI that
// cannot move.

// Everything between the [nexa:kernel-pcm-*] markers is declaration only, and
// Tests/gfx_pcm_cases.sh cuts that range out of a generated program and
// compiles it on its own to check the sizes and ioctl numbers against the
// kernel's. Getting one of them wrong does not fail to build and does not
// crash: it fails the ioctl, and the program is silently mute. That is the one
// mistake this file cannot notice on its own, so keep the markers where they
// are and keep everything a struct or a number between them.
// [nexa:kernel-pcm-begin]

// _IO/_IOR/_IOW/_IOWR come from <sys/ioctl.h> on both glibc and musl, and using
// the C library's copy is what keeps the encoding right on the architectures
// whose ioctl numbering is not the asm-generic one (powerpc, sparc, mips,
// parisc). The spelled-out version is the asm-generic encoding, which is what
// x86, arm, arm64 and riscv use, and is only reached on a C library that does
// not hand these out at all.
#if defined(_IO) && defined(_IOR) && defined(_IOW) && defined(_IOWR)
#define NEXA_SND_IO(nr) _IO('A', nr)
#define NEXA_SND_IOR(nr, t) _IOR('A', nr, t)
#define NEXA_SND_IOW(nr, t) _IOW('A', nr, t)
#define NEXA_SND_IOWR(nr, t) _IOWR('A', nr, t)
#else
#define NEXA_SND_IOC(dir, nr, sz) \
    (((unsigned long)(dir) << 30) | ((unsigned long)(sz) << 16) | (0x41UL << 8) | (unsigned long)(nr))
#define NEXA_SND_IO(nr) NEXA_SND_IOC(0, nr, 0)
#define NEXA_SND_IOR(nr, t) NEXA_SND_IOC(2, nr, sizeof(t))
#define NEXA_SND_IOW(nr, t) NEXA_SND_IOC(1, nr, sizeof(t))
#define NEXA_SND_IOWR(nr, t) NEXA_SND_IOC(3, nr, sizeof(t))
#endif

// struct snd_mask is 256 bits; struct snd_pcm_hw_params carries three of them
// (access, format, subformat) plus five reserved, and twelve intervals
// (sample_bits through tick_time) plus nine reserved. The reserved runs are
// what make the struct the size the ioctl number claims, so they are not
// padding to be trimmed.
struct __nexa_snd_mask {
    unsigned int bits[8];
};

struct __nexa_snd_interval {
    unsigned int min, max;
    unsigned int openmin : 1, openmax : 1, integer : 1, empty : 1;
};

struct __nexa_snd_hw_params {
    unsigned int flags;
    struct __nexa_snd_mask masks[3];
    struct __nexa_snd_mask mres[5];
    struct __nexa_snd_interval intervals[12];
    struct __nexa_snd_interval ires[9];
    unsigned int rmask, cmask, info, msbits, rate_num, rate_den;
    unsigned long fifo_size;
    unsigned char reserved[64];
};

struct __nexa_snd_sw_params {
    int tstamp_mode;
    unsigned int period_step;
    unsigned int sleep_min;
    unsigned long avail_min;
    unsigned long xfer_align;
    unsigned long start_threshold;
    unsigned long stop_threshold;
    unsigned long silence_threshold;
    unsigned long silence_size;
    unsigned long boundary;
    unsigned int proto;
    unsigned int tstamp_type;
    unsigned char reserved[56];
};

struct __nexa_snd_xferi {
    long result;
    const void* buf;
    unsigned long frames;
};

// Masks are indexed from ACCESS, intervals from SAMPLE_BITS; the numbers are
// the SNDRV_PCM_HW_PARAM_* the kernel uses, kept whole rather than pre-shifted
// so they read like the header they came from.
#define NEXA_SND_PARAM_ACCESS 0
#define NEXA_SND_PARAM_FORMAT 1
#define NEXA_SND_PARAM_SUBFORMAT 2
#define NEXA_SND_PARAM_FIRST_INTERVAL 8
#define NEXA_SND_PARAM_CHANNELS 10
#define NEXA_SND_PARAM_RATE 11
#define NEXA_SND_PARAM_PERIOD_SIZE 13
#define NEXA_SND_PARAM_PERIODS 15
#define NEXA_SND_PARAM_BUFFER_SIZE 17

#define NEXA_SND_ACCESS_RW_INTERLEAVED 3
#define NEXA_SND_FORMAT_S16_LE 2
#define NEXA_SND_FORMAT_IEC958_SUBFRAME_LE 18
#define NEXA_SND_SUBFORMAT_STD 0

#define NEXA_SND_IOCTL_HW_PARAMS NEXA_SND_IOWR(0x11, struct __nexa_snd_hw_params)
#define NEXA_SND_IOCTL_SW_PARAMS NEXA_SND_IOWR(0x13, struct __nexa_snd_sw_params)
#define NEXA_SND_IOCTL_DELAY NEXA_SND_IOR(0x21, long)
#define NEXA_SND_IOCTL_PREPARE NEXA_SND_IO(0x40)
#define NEXA_SND_IOCTL_DROP NEXA_SND_IO(0x43)
#define NEXA_SND_IOCTL_DRAIN NEXA_SND_IO(0x44)
#define NEXA_SND_IOCTL_RESUME NEXA_SND_IO(0x47)
#define NEXA_SND_IOCTL_WRITEI NEXA_SND_IOW(0x50, struct __nexa_snd_xferi)
// [nexa:kernel-pcm-end]

static int __nexa_snd_fd = -1;
static unsigned long __nexa_snd_period = 0;
// One or two. The mixer above produces mono, but a raw device has no plugin
// layer under it to widen that and a great many cards -- every HDA codec this
// was tried on, and every HDMI output -- will only take a stereo stream. Where
// that is so the sample goes to both ears through this scratch buffer; a frame
// is still one mixer sample either way, so nothing above has to know which
// happened.
static int __nexa_snd_channels = 1;
static short __nexa_snd_lr[NEXA_PCM_LEN * 2];

// Some outputs take no PCM at all, only IEC958 subframes: the Raspberry Pi 4
// and 5 HDMI ports (vc4-hdmi) are the ones anybody meets. A subframe is the
// 32-bit word an S/PDIF or HDMI link carries per channel per frame -- the
// sample, plus a preamble, a channel-status bit, a validity bit and parity --
// and on those cards libasound's iec958 plugin builds them in software. There
// is no libasound here, so when a card refuses 16-bit PCM the backend builds
// them itself, the same way that plugin does, and the mixer above never knows.
static int __nexa_snd_iec = 0;
// Position in the 192-frame channel-status block. It restarts with the stream,
// on every PREPARE, as the plugin's does.
static unsigned int __nexa_snd_iec_frame = 0;
// The 192 channel-status bits, one per frame, sent on both channels: consumer
// audio, not copyrighted, original, PCM (AES0 0x04, AES1 0x82 -- what the Pi's
// own vc4-hdmi.conf asks for), the sample rate in AES3 and a 16-bit word
// length in AES4.
static unsigned char __nexa_snd_iec_status[24];
static unsigned int __nexa_snd_iec_buf[NEXA_PCM_LEN * 2];

static void __nexa_snd_iec_setup(int rate) {
    std::memset(__nexa_snd_iec_status, 0, sizeof(__nexa_snd_iec_status));
    __nexa_snd_iec_status[0] = 0x04;
    __nexa_snd_iec_status[1] = 0x82;
    unsigned char fs = 0x01;  // not indicated
    if (rate == 44100) fs = 0x00;
    else if (rate == 48000) fs = 0x02;
    else if (rate == 32000) fs = 0x03;
    else if (rate == 22050) fs = 0x04;
    else if (rate == 24000) fs = 0x06;
    else if (rate == 88200) fs = 0x08;
    else if (rate == 96000) fs = 0x0a;
    __nexa_snd_iec_status[3] = fs;
    __nexa_snd_iec_status[4] = 0x02;
    __nexa_snd_iec_frame = 0;
}

// One subframe: the sample in bits 12-27 (a 16-bit sample is the top of the
// 24-bit field), the status bit in 30, even parity over 4-31, and the
// preamble in 0-3 -- Z to start a block, X for a left channel otherwise, Y for
// a right one. The preamble values are libasound's defaults.
static unsigned int __nexa_snd_iec_subframe(short s, unsigned int frame, int right) {
    unsigned int w = (unsigned int)(unsigned short)s << 12;
    if (__nexa_snd_iec_status[frame >> 3] & (1u << (frame & 7))) w |= 0x40000000u;
    if (__builtin_parity(w)) w |= 0x80000000u;
    if (right) w |= 0x04;
    else w |= frame == 0 ? 0x08u : 0x02u;
    return w;
}

// Every ioctl below reports the same way: 0 or a frame count on success, a
// negative errno on failure, so one recover path serves all of them.
static int __nexa_snd_ctl(unsigned long req, void* arg) {
    while (::ioctl(__nexa_snd_fd, req, arg) < 0) {
        if (errno == EINTR) continue;
        return -errno;
    }
    if (req == NEXA_SND_IOCTL_PREPARE) __nexa_snd_iec_frame = 0;
    return 0;
}

// "Any value the card will take", which is what a hw_params starts as before
// the wanted ones are narrowed into it.
static void __nexa_snd_params_any(struct __nexa_snd_hw_params* p) {
    std::memset(p, 0, sizeof(*p));
    int i = 0;
    while (i < 3) {
        std::memset(p->masks[i].bits, 0xff, sizeof(p->masks[i].bits));
        i++;
    }
    i = 0;
    while (i < 12) {
        p->intervals[i].min = 0;
        p->intervals[i].max = ~0u;
        i++;
    }
    p->rmask = ~0u;
    p->info = ~0u;
}

static void __nexa_snd_mask_one(struct __nexa_snd_hw_params* p, int which, unsigned int bit) {
    std::memset(p->masks[which].bits, 0, sizeof(p->masks[which].bits));
    p->masks[which].bits[bit >> 5] |= 1u << (bit & 31);
}

static void __nexa_snd_want(struct __nexa_snd_hw_params* p, int param, unsigned int lo, unsigned int hi) {
    struct __nexa_snd_interval* iv = &p->intervals[param - NEXA_SND_PARAM_FIRST_INTERVAL];
    iv->min = lo;
    iv->max = hi;
    iv->integer = 1;
}

static unsigned int __nexa_snd_got(const struct __nexa_snd_hw_params* p, int param) {
    return p->intervals[param - NEXA_SND_PARAM_FIRST_INTERVAL].min;
}

// The software half: when the card starts playing, when it stops, and where the
// ring pointers wrap.
static int __nexa_snd_sw_params(unsigned long buffer) {
    struct __nexa_snd_sw_params sw;
    std::memset(&sw, 0, sizeof(sw));
    sw.period_step = 1;
    sw.avail_min = __nexa_snd_period ? __nexa_snd_period : 1;
    // Start on the first full period rather than waiting for an explicit START,
    // so a program that writes a short sound and then goes quiet still hears it.
    sw.start_threshold = sw.avail_min;
    // Never stop on an underrun: a game that is late with its samples should
    // hear a gap and carry on rather than lose the stream. The kernel reads a
    // threshold of a whole buffer as "do not stop".
    sw.stop_threshold = buffer;
    // The pointers wrap at a power-of-two multiple of the buffer, kept inside
    // 31 bits so the arithmetic is the same on a 32-bit kernel.
    unsigned long boundary = buffer;
    while (boundary * 2 <= 0x7fffffffUL) boundary *= 2;
    sw.boundary = boundary;
    if (__nexa_snd_ctl(NEXA_SND_IOCTL_SW_PARAMS, &sw) < 0) return 0;
    return __nexa_snd_ctl(NEXA_SND_IOCTL_PREPARE, NULL) == 0;
}

// Configures the already-open device for 16-bit PCM at one rate. Four goes at
// it, mono before stereo and the wanted buffer before whatever the driver
// would rather have -- and then two more in IEC958 subframes, stereo, for the
// card that takes nothing else. The buffer wanted is five twenty-millisecond periods -- a
// tenth of a second, the same depth the mixer aims to keep queued and the same
// order as the four 2048-sample waveOut buffers on Windows -- and the second
// attempt bounds the buffer from above rather than leaving it free, because
// the kernel resolves a buffer size to the top of its range and an unbounded
// one hands back every frame the card can hold, which is seconds of latency on
// some of them.
static int __nexa_snd_configure(int rate) {
    unsigned int period = (unsigned int)(rate / 50);
    if (period < 32) period = 32;
    int channels = 1;
    while (channels < 4) {
        // The third pass is IEC958: always two channels, one subframe each.
        const int iec = channels == 3;
        int attempt = 0;
        while (attempt < 2) {
            struct __nexa_snd_hw_params hw;
            __nexa_snd_params_any(&hw);
            __nexa_snd_mask_one(&hw, NEXA_SND_PARAM_ACCESS, NEXA_SND_ACCESS_RW_INTERLEAVED);
            __nexa_snd_mask_one(&hw, NEXA_SND_PARAM_FORMAT,
                                iec ? NEXA_SND_FORMAT_IEC958_SUBFRAME_LE : NEXA_SND_FORMAT_S16_LE);
            __nexa_snd_mask_one(&hw, NEXA_SND_PARAM_SUBFORMAT, NEXA_SND_SUBFORMAT_STD);
            const unsigned int ch = iec ? 2u : (unsigned int)channels;
            __nexa_snd_want(&hw, NEXA_SND_PARAM_CHANNELS, ch, ch);
            __nexa_snd_want(&hw, NEXA_SND_PARAM_RATE, (unsigned int)rate, (unsigned int)rate);
            if (attempt == 0) {
                __nexa_snd_want(&hw, NEXA_SND_PARAM_PERIOD_SIZE, period, period);
                __nexa_snd_want(&hw, NEXA_SND_PARAM_PERIODS, 5, 5);
            } else {
                __nexa_snd_want(&hw, NEXA_SND_PARAM_BUFFER_SIZE, 32, (unsigned int)(rate / 5));
            }
            if (__nexa_snd_ctl(NEXA_SND_IOCTL_HW_PARAMS, &hw) == 0) {
                __nexa_snd_channels = (int)ch;
                __nexa_snd_iec = iec;
                if (iec) __nexa_snd_iec_setup(rate);
                __nexa_snd_period = __nexa_snd_got(&hw, NEXA_SND_PARAM_PERIOD_SIZE);
                return __nexa_snd_sw_params(__nexa_snd_got(&hw, NEXA_SND_PARAM_BUFFER_SIZE));
            }
            attempt++;
        }
        channels++;
    }
    return 0;
}

// One device node, at whichever rate it will take. A card that refuses the rate
// asked for is offered the two every card does before it is given up on, and
// whichever one it took becomes the rate the mixer resamples to -- there is no
// plugin layer down here to do that for us, and a USB speaker that only speaks
// 48000 should still make noise.
static int __nexa_snd_try(const char* path, int rate) {
    int fd = ::open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return 0;
    __nexa_snd_fd = fd;
    const int rates[3] = {rate, 48000, 44100};
    int i = 0;
    while (i < 3) {
        if (i == 0 || rates[i] != rate) {
            if (__nexa_snd_configure(rates[i])) {
                __nexa_audio_rate = rates[i];
                __nexa_wn = 0;
                return 1;
            }
        }
        i++;
    }
    ::close(fd);
    __nexa_snd_fd = -1;
    __nexa_snd_period = 0;
    __nexa_snd_channels = 1;
    __nexa_snd_iec = 0;
    return 0;
}

// Whether a card is one of the display outputs. The lowest-numbered card is
// very often the HDMI audio on the graphics chip, which is a real playback
// device that accepts everything asked of it and is wired to a monitor that is
// usually not plugged in and has no speakers when it is -- so a scan that takes
// the first node that works takes the silent one. /proc/asound/card<N>/id is
// the name the driver registered ("HDMI", "NVidia", "sofhdadsp"), and reading
// it costs an open and a read of a dozen bytes. A machine with no /proc says
// nothing, and nothing is the answer that keeps the card in the running.
static int __nexa_snd_card_is_display(int card) {
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/asound/card%d/id", card);
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    char id[32];
    long n = (long)::read(fd, id, sizeof(id) - 1);
    ::close(fd);
    if (n < 1) return 0;
    id[n] = '\0';
    int i = 0;
    while (id[i]) {
        // Upper-cased in place: the names are ASCII and this is the only thing
        // the buffer is used for.
        if (id[i] >= 'a' && id[i] <= 'z') id[i] = (char)(id[i] - 'a' + 'A');
        i++;
    }
    return std::strstr(id, "HDMI") != NULL || std::strstr(id, "NVIDIA") != NULL ||
           std::strstr(id, "DISPLAYPORT") != NULL;
}

// /dev/snd/pcmC<card>D<device>p is the playback node the kernel makes for every
// PCM a sound driver registers. There is no dependency-free way to ask which
// one is wired to a speaker -- that is exactly the judgement the sound server
// we do not have would be making -- so take the first that accepts mono 16-bit,
// display outputs last, and let NEXA_PCM_DEVICE name a node outright for the
// machine where that is still the wrong one. The scan is sixty-four open()
// calls that fail with ENOENT on a machine with no sound card, which together
// cost less than opening one device that works.
static int __nexa_snd_open(int rate) {
    const char* forced = std::getenv("NEXA_PCM_DEVICE");
    if (forced && *forced) return __nexa_snd_try(forced, rate);
    int pass = 0;
    while (pass < 2) {
        int card = 0;
        while (card < 8) {
            if (pass == 0 && __nexa_snd_card_is_display(card)) {
                card++;
                continue;
            }
            int dev = 0;
            while (dev < 4) {
                char path[64];
                std::snprintf(path, sizeof(path), "/dev/snd/pcmC%dD%dp", card, dev);
                if (__nexa_snd_try(path, rate)) return 1;
                dev++;
            }
            card++;
        }
        pass++;
    }
    return 0;
}

// One frame per mixer sample whether the card took mono or stereo, so the frame
// counts this returns -- and the ones __nexa_snd_delay hands back -- are in the
// same unit gfx.audio_queued() reports and no caller has to convert.
static long __nexa_snd_writei(const short* buf, unsigned long frames) {
    struct __nexa_snd_xferi x;
    if (frames > NEXA_PCM_LEN) frames = NEXA_PCM_LEN;
    if (__nexa_snd_iec) {
        // Built from the block position of the first frame; the position moves
        // on only by the frames the card took, so a partial write picks up
        // where the card stopped.
        unsigned long i = 0;
        unsigned int f = __nexa_snd_iec_frame;
        while (i < frames) {
            __nexa_snd_iec_buf[i * 2] = __nexa_snd_iec_subframe(buf[i], f, 0);
            __nexa_snd_iec_buf[i * 2 + 1] = __nexa_snd_iec_subframe(buf[i], f, 1);
            f = f + 1 == 192 ? 0 : f + 1;
            i++;
        }
        x.buf = (const void*)__nexa_snd_iec_buf;
    } else if (__nexa_snd_channels == 2) {
        unsigned long i = 0;
        while (i < frames) {
            __nexa_snd_lr[i * 2] = buf[i];
            __nexa_snd_lr[i * 2 + 1] = buf[i];
            i++;
        }
        x.buf = (const void*)__nexa_snd_lr;
    } else {
        x.buf = (const void*)buf;
    }
    x.result = 0;
    x.frames = frames;
    int r = __nexa_snd_ctl(NEXA_SND_IOCTL_WRITEI, &x);
    if (r < 0) return (long)r;
    if (__nexa_snd_iec && x.result > 0) __nexa_snd_iec_frame = (unsigned int)((__nexa_snd_iec_frame + (unsigned long)x.result) % 192);
    return x.result;
}

// Putting a broken stream back: an underrun is prepared away, and a stream the
// kernel suspended under us is resumed and then prepared. A card
// that will not resume is dropped and prepared instead, which loses the tail
// but gets the next sample out of a speaker.
static int __nexa_snd_recover(int err) {
    if (err == -EPIPE) return __nexa_snd_ctl(NEXA_SND_IOCTL_PREPARE, NULL);
    if (err == -ESTRPIPE) {
        if (__nexa_snd_ctl(NEXA_SND_IOCTL_RESUME, NULL) < 0) {
            __nexa_snd_ctl(NEXA_SND_IOCTL_DROP, NULL);
        }
        return __nexa_snd_ctl(NEXA_SND_IOCTL_PREPARE, NULL);
    }
    return err;
}

// 1 when there is room, 0 on timeout, negative on a stream that needs
// recovering. An underrun reaches a poll as POLLERR rather
// than as an error from poll itself, which is why it is turned back into the
// errno the recover path already knows.
static int __nexa_snd_wait(int ms) {
    struct pollfd p;
    p.fd = __nexa_snd_fd;
    p.events = POLLOUT;
    p.revents = 0;
    int r = ::poll(&p, 1, ms);
    if (r < 0) return errno == EINTR ? 0 : -errno;
    if (r > 0 && (p.revents & (POLLERR | POLLNVAL))) return -EPIPE;
    return r > 0 ? 1 : 0;
}

static long __nexa_snd_delay() {
    long d = 0;
    if (__nexa_snd_ctl(NEXA_SND_IOCTL_DELAY, &d) < 0 || d < 0) return 0;
    return d;
}

static void __nexa_snd_close() {
    if (__nexa_snd_fd < 0) return;
    // The handle is non-blocking, so this hands the tail to the card and
    // returns rather than holding the program until it has played -- the same
    // bargain waveOutReset makes on Windows.
    __nexa_snd_ctl(NEXA_SND_IOCTL_DRAIN, NULL);
    ::close(__nexa_snd_fd);
    __nexa_snd_fd = -1;
    __nexa_snd_period = 0;
    __nexa_snd_channels = 1;
    __nexa_snd_iec = 0;
}

// --- the stream, as gfx.audio() and the mixer see it -------------------------

static void __nexa_gfx_audio_close() {
    __nexa_snd_close();
    __nexa_wn = 0;
    __nexa_audio_rate = 0;
    __nexa_audio_asked = 0;
}

// Hands the staged samples to the device. A stream that has fallen behind is
// recovered in place -- __nexa_snd_recover covers both underrun and resume from
// suspend -- and a stream that is merely full is waited on for a bounded time
// and then the rest is dropped, which is what the waveOut path does when all
// four of its headers are in flight. A game that stops calling gfx.sample for a
// second must not find the next call blocked on a second of backlog.
static void __nexa_audio_submit() {
    if (__nexa_snd_fd < 0 || __nexa_wn < 1) return;
    int done = 0;
    int tries = 0;
    while (done < __nexa_wn && tries < 40) {
        tries++;
        long n = __nexa_snd_writei(__nexa_ab + done, (unsigned long)(__nexa_wn - done));
        if (n > 0) {
            done += (int)n;
            continue;
        }
        if (n == 0 || n == -EAGAIN) {
            // Full. Wait on the device rather than spinning -- but the forty
            // two-millisecond turns this loop gets are a ceiling, not a
            // promise, so a stream nobody is draining costs the caller the
            // same eighty milliseconds the waveOut path spends before it
            // gives up on its four headers.
            int w = __nexa_snd_wait(2);
            if (w < 0 && __nexa_snd_recover(w) < 0) break;
            continue;
        }
        if (__nexa_snd_recover((int)n) < 0) break;
    }
    __nexa_wn = 0;
}

static int __nexa_gfx_audio(int rate) {
    if (rate < 8000 || rate > 96000) rate = 44100;
    if (__nexa_snd_fd >= 0 && __nexa_audio_asked == rate) return 1;
    __nexa_gfx_audio_close();
    if (!__nexa_snd_open(rate)) return 0;
    __nexa_audio_asked = rate;
    return 1;
}

static int __nexa_gfx_sample(int s) {
    if (__nexa_snd_fd < 0) return 0;
    if (s < -32768) s = -32768;
    if (s > 32767) s = 32767;
    if (__nexa_wn >= NEXA_PCM_LEN) __nexa_audio_submit();
    if (__nexa_wn >= NEXA_PCM_LEN) return 0;
    __nexa_ab[__nexa_wn] = (short)s;
    __nexa_wn++;
    if (__nexa_wn >= NEXA_PCM_LEN) __nexa_audio_submit();
    return 1;
}

static int __nexa_gfx_audio_queued() {
    if (__nexa_snd_fd < 0) return 0;
    // The delay is how far ahead of the speaker the next written sample would
    // be, which is the count this asks for; the staged samples have not been
    // written yet, so they are added on top.
    return __nexa_wn + (int)__nexa_snd_delay();
}

static void __nexa_gfx_audio_flush() {
    if (__nexa_wn > 0) __nexa_audio_submit();
}
#else
// Some other Unix: the stream never opens, so the rate stays 0 and everything
// built on top of it -- gfx.play included -- says so.
[[maybe_unused]] static int __nexa_audio_rate = 0;
static void __nexa_gfx_audio_close() {}
static int __nexa_gfx_audio(int rate) { (void)rate; return 0; }
static int __nexa_gfx_sample(int s) { (void)s; return 0; }
static int __nexa_gfx_audio_queued() { return 0; }
static void __nexa_gfx_audio_flush() {}
#endif
// [nexa:audio-backend-end]
)NEXA_GFX";
    if (wantSound) out += soundRuntimeCpp();
    return gfxStdHeadersFor(out) + out;
}

// The shared gamepad reader, for std/gfx and std/gfx3d alike.
// Gamepads. Up to four, read without a window and without linking anything:
// Windows asks XInput, loaded when first wanted; Linux reads the kernel's
// joystick devices; the browser its Gamepad API. Each is turned into the
// same sixteen buttons and six axes, in the Xbox layout all three speak.
// macOS has no reader here yet and reports no pads.
//
// gfx.poll() samples them, and that is the frame gfx.pad_pressed measures
// against, as gfx.pressed does for keys. A program that never polls still
// gets live answers: each read samples for itself.
//
// It is emitted once, ahead of both runtimes, for the same reason the sound
// mixer is (see soundStackCpp): there is one set of pads behind a program, and
// two copies of the reader would be two XInput handles and two open joystick
// descriptors fighting over them. Nothing in here touches the window, so a
// gfx3d program that never includes std/gfx still gets the whole of it.
// The platform headers the reader is written against, for the one case that
// needs them: a std/gfx3d program with no std/gfx in it, where the block is
// emitted ahead of both runtimes and would otherwise reach XInput with no
// windows.h in front of it. Emitted in place inside the gfx runtime the block
// needs none of this -- gfx names them itself, further up -- and a std/gfx
// program is left byte for byte as it was. The Linux reader names
// fcntl/unistd/errno inside its own branch.
inline std::string gfxPadHeadersCpp() {
    return R"NEXA_GFX(#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
)NEXA_GFX";
}

inline std::string gfxPadStackCpp(bool rumble) {
    std::string out = R"NEXA_GFX(
struct __nexa_GfxPad {
    int on;              // connected
    unsigned now, prev;  // one bit a button, this sample and the one before
    double ax[6];        // lx ly rx ry lt rt
    int wait;            // samples to skip before looking for it again
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(__APPLE__)
    int fd;
    unsigned raw_btn;
    int raw_ax[8];
#endif
};
static __nexa_GfxPad __nexa_pads[4];
static int __nexa_pad_polled = 0;
static int __nexa_pad_init = 0;

// A stick at rest is never exactly 0. Below the dead zone it is; above it the
// range is stretched back out, so there is no jump at the edge.
static double __nexa_gfx_pad_stick(double v) {
    const double dz = 0.15;
    if (v > 1.0) v = 1.0;
    if (v < -1.0) v = -1.0;
    if (v > -dz && v < dz) return 0.0;
    return v > 0 ? (v - dz) / (1.0 - dz) : (v + dz) / (1.0 - dz);
}

// Bits: 0 a, 1 b, 2 x, 3 y, 4 lb, 5 rb, 6 back, 7 start, 8 ls, 9 rs,
//       10 up, 11 down, 12 left, 13 right, 14 lt, 15 rt (a trigger past half way)
static void __nexa_gfx_pad_set(__nexa_GfxPad& p, unsigned btn, double lx, double ly, double rx, double ry,
                               double lt, double rt) {
    p.on = 1;
    p.ax[0] = __nexa_gfx_pad_stick(lx);
    p.ax[1] = __nexa_gfx_pad_stick(ly);
    p.ax[2] = __nexa_gfx_pad_stick(rx);
    p.ax[3] = __nexa_gfx_pad_stick(ry);
    p.ax[4] = lt < 0 ? 0 : (lt > 1 ? 1 : lt);
    p.ax[5] = rt < 0 ? 0 : (rt > 1 ? 1 : rt);
    if (p.ax[4] > 0.5) btn |= 1u << 14;
    if (p.ax[5] > 0.5) btn |= 1u << 15;
    p.now = btn;
}

static void __nexa_gfx_pad_off(__nexa_GfxPad& p) {
    p.on = 0;
    p.now = 0;
    for (int k = 0; k < 6; k++) p.ax[k] = 0.0;
    p.wait = 60;  // about a second of frames: asking for a pad that is not there is slow
}

#ifdef _WIN32
struct __nexa_XInputState {
    DWORD packet;
    WORD buttons;
    BYTE lt, rt;
    SHORT lx, ly, rx, ry;
};
typedef DWORD (WINAPI *__nexa_XInputGetState)(DWORD, __nexa_XInputState*);
static __nexa_XInputGetState __nexa_xinput_get = nullptr;

static void __nexa_gfx_pad_sample() {
    if (!__nexa_pad_init) {
        __nexa_pad_init = 1;
        // 1_4 is Windows 8 and later; 9_1_0 is in every Windows; 1_3 came with DirectX.
        const char* const dlls[] = { "xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll" };
        for (int i = 0; i < 3 && !__nexa_xinput_get; i++) {
            HMODULE h = LoadLibraryA(dlls[i]);
            if (h) __nexa_xinput_get = (__nexa_XInputGetState)(void*)GetProcAddress(h, "XInputGetState");
        }
    }
    if (!__nexa_xinput_get) return;
    for (int i = 0; i < 4; i++) {
        __nexa_GfxPad& p = __nexa_pads[i];
        if (!p.on && p.wait > 0) { p.wait--; continue; }
        __nexa_XInputState s;
        std::memset(&s, 0, sizeof(s));
        if (__nexa_xinput_get((DWORD)i, &s) != 0) { __nexa_gfx_pad_off(p); continue; }
        const unsigned w = s.buttons;
        unsigned b = 0;
        if (w & 0x1000) b |= 1u << 0;
        if (w & 0x2000) b |= 1u << 1;
        if (w & 0x4000) b |= 1u << 2;
        if (w & 0x8000) b |= 1u << 3;
        if (w & 0x0100) b |= 1u << 4;
        if (w & 0x0200) b |= 1u << 5;
        if (w & 0x0020) b |= 1u << 6;
        if (w & 0x0010) b |= 1u << 7;
        if (w & 0x0040) b |= 1u << 8;
        if (w & 0x0080) b |= 1u << 9;
        if (w & 0x0001) b |= 1u << 10;
        if (w & 0x0002) b |= 1u << 11;
        if (w & 0x0004) b |= 1u << 12;
        if (w & 0x0008) b |= 1u << 13;
        // XInput's y points up; the screen's, and every other reader's, points down.
        __nexa_gfx_pad_set(p, b, s.lx / 32767.0, -(s.ly / 32767.0), s.rx / 32767.0, -(s.ry / 32767.0),
                           s.lt / 255.0, s.rt / 255.0);
    }
}
#elif defined(__EMSCRIPTEN__)
static void __nexa_gfx_pad_sample() {
    // A page sees a gamepad only after a button on it has been pressed there.
    if (emscripten_sample_gamepad_data() != EMSCRIPTEN_RESULT_SUCCESS) return;
    const int n = emscripten_get_num_gamepads();
    for (int i = 0; i < 4; i++) {
        __nexa_GfxPad& p = __nexa_pads[i];
        EmscriptenGamepadEvent s;
        if (i >= n || emscripten_get_gamepad_status(i, &s) != EMSCRIPTEN_RESULT_SUCCESS || !s.connected) {
            p.on = 0;
            p.now = 0;
            for (int k = 0; k < 6; k++) p.ax[k] = 0.0;
            continue;
        }
        // The "standard" mapping: 0-3 a b x y, 4 5 bumpers, 6 7 triggers, 8 back,
        // 9 start, 10 11 sticks, 12-15 up down left right.
        static const int at[14] = { 0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15 };
        unsigned b = 0;
        for (int k = 0; k < 14; k++) {
            if (at[k] < s.numButtons && s.digitalButton[at[k]]) b |= 1u << k;
        }
        __nexa_gfx_pad_set(p, b, s.numAxes > 0 ? s.axis[0] : 0, s.numAxes > 1 ? s.axis[1] : 0,
                           s.numAxes > 2 ? s.axis[2] : 0, s.numAxes > 3 ? s.axis[3] : 0,
                           s.numButtons > 6 ? s.analogButton[6] : 0, s.numButtons > 7 ? s.analogButton[7] : 0);
    }
}
#elif defined(__APPLE__)
static void __nexa_gfx_pad_sample() {}
#else
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#ifndef NEXA_GFX_PAD_PATH
#define NEXA_GFX_PAD_PATH "/dev/input/js%d"
#endif
// The kernel's joystick interface, the one device node a program may read
// without being in the input group. It hands over changes -- which button, which
// axis, the new value -- starting with one for everything as the device opens.
// Buttons and axes come numbered in the order the xpad driver gives them.
static void __nexa_gfx_pad_sample() {
    if (!__nexa_pad_init) {
        __nexa_pad_init = 1;
        for (int i = 0; i < 4; i++) __nexa_pads[i].fd = -1;
    }
    for (int i = 0; i < 4; i++) {
        __nexa_GfxPad& p = __nexa_pads[i];
        if (p.fd < 0) {
            if (p.wait > 0) { p.wait--; continue; }
            char path[64];
            std::snprintf(path, sizeof(path), NEXA_GFX_PAD_PATH, i);
            p.fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (p.fd < 0) { __nexa_gfx_pad_off(p); continue; }
            p.raw_btn = 0;
            for (int k = 0; k < 8; k++) p.raw_ax[k] = 0;
            // A trigger rests at the bottom of its range, not the middle.
            p.raw_ax[2] = -32767;
            p.raw_ax[5] = -32767;
        }
        struct { unsigned int time; short value; unsigned char type, number; } ev;
        bool gone = false;
        for (;;) {
            const ssize_t got = read(p.fd, &ev, sizeof(ev));
            if (got == (ssize_t)sizeof(ev)) {
                const int kind = ev.type & 0x7f;  // 0x80 marks the opening state
                if (kind == 1 && ev.number < 32) {
                    if (ev.value) p.raw_btn |= 1u << ev.number; else p.raw_btn &= ~(1u << ev.number);
                } else if (kind == 2 && ev.number < 8) {
                    p.raw_ax[ev.number] = ev.value;
                }
                continue;
            }
            if (got < 0 && (errno == EAGAIN || errno == EINTR)) break;
            if (got == 0) break;   // a plain file at its end: nothing more for now
            gone = true;           // unplugged
            break;
        }
        if (gone) {
            close(p.fd);
            p.fd = -1;
            __nexa_gfx_pad_off(p);
            continue;
        }
        // xpad: buttons a b x y lb rb back start (guide) ls rs; axes lx ly lt rx ry rt hat-x hat-y
        static const int at[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 9, 10 };
        unsigned b = 0;
        for (int k = 0; k < 10; k++) {
            if (p.raw_btn & (1u << at[k])) b |= 1u << k;
        }
        if (p.raw_ax[7] < -16000) b |= 1u << 10;
        if (p.raw_ax[7] > 16000) b |= 1u << 11;
        if (p.raw_ax[6] < -16000) b |= 1u << 12;
        if (p.raw_ax[6] > 16000) b |= 1u << 13;
        __nexa_gfx_pad_set(p, b, p.raw_ax[0] / 32767.0, p.raw_ax[1] / 32767.0, p.raw_ax[3] / 32767.0,
                           p.raw_ax[4] / 32767.0, (p.raw_ax[2] + 32767) / 65534.0, (p.raw_ax[5] + 32767) / 65534.0);
    }
}
#endif

static void __nexa_gfx_pad_frame() {
    __nexa_pad_polled = 1;
    for (int i = 0; i < 4; i++) __nexa_pads[i].prev = __nexa_pads[i].now;
    __nexa_gfx_pad_sample();
}

// The i-th connected pad, counting from 0: a pad in the second slot with the
// first one empty is still pad 0.
static __nexa_GfxPad* __nexa_gfx_pad_at(int i) {
    if (!__nexa_pad_polled) __nexa_gfx_pad_sample();
    if (i < 0) return nullptr;
    for (int k = 0; k < 4; k++) {
        if (__nexa_pads[k].on && i-- == 0) return &__nexa_pads[k];
    }
    return nullptr;
}

static int __nexa_gfx_pads() {
    if (!__nexa_pad_polled) __nexa_gfx_pad_sample();
    int n = 0;
    for (int k = 0; k < 4; k++) n += __nexa_pads[k].on ? 1 : 0;
    return n;
}

static int __nexa_gfx_pad_name(const std::string& name, const char* const* names, int count) {
    std::string s = name;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    for (int i = 0; i < count; i++) {
        if (s == names[i]) return i;
    }
    return -1;
}

static int __nexa_gfx_pad_bit(const std::string& name) {
    static const char* const names[] = {
        "a", "b", "x", "y", "lb", "rb", "back", "start", "ls", "rs", "up", "down", "left", "right", "lt", "rt",
        // the same sixteen, as other pads print them
        "cross", "circle", "square", "triangle", "l1", "r1", "select", "options", "l3", "r3",
        "dpad_up", "dpad_down", "dpad_left", "dpad_right", "l2", "r2"
    };
    const int at = __nexa_gfx_pad_name(name, names, 32);
    return at < 0 ? -1 : at % 16;
}

static int __nexa_gfx_pad(int i, const std::string& name) {
    const __nexa_GfxPad* p = __nexa_gfx_pad_at(i);
    const int bit = __nexa_gfx_pad_bit(name);
    if (!p || bit < 0) return 0;
    return (p->now >> bit) & 1u;
}

static int __nexa_gfx_pad_pressed(int i, const std::string& name) {
    const __nexa_GfxPad* p = __nexa_gfx_pad_at(i);
    const int bit = __nexa_gfx_pad_bit(name);
    // An edge is between two polls; before the first there is nothing to compare.
    if (!p || bit < 0 || !__nexa_pad_polled) return 0;
    return ((p->now & ~p->prev) >> bit) & 1u;
}

static double __nexa_gfx_pad_axis(int i, const std::string& name) {
    static const char* const names[] = { "lx", "ly", "rx", "ry", "lt", "rt", "", "", "", "", "l2", "r2" };
    const __nexa_GfxPad* p = __nexa_gfx_pad_at(i);
    const int at = __nexa_gfx_pad_name(name, names, 12);
    if (!p || at < 0 || (at > 5 && at < 10)) return 0.0;
    return p->ax[at > 5 ? at - 6 : at];
}
)NEXA_GFX";
    // gfx.rumble. Its own block, and its own XInput lookup rather than a handle
    // kept by the reader above: a program that reads a pad and never shakes it
    // is then generated exactly as it was before rumble existed, which is the
    // whole point of slicing. LoadLibraryA on a module already loaded only adds
    // a reference, so asking twice costs nothing.
    if (rumble) out += R"NEXA_GFX(
// Which of the four hardware slots the i'th connected pad is in. The readers
// above hand back a pointer and never need to know; rumble is sent to a slot.
static int __nexa_gfx_pad_slot(int i) {
    if (!__nexa_pad_polled) __nexa_gfx_pad_sample();
    if (i < 0) return -1;
    for (int k = 0; k < 4; k++) {
        if (__nexa_pads[k].on && i-- == 0) return k;
    }
    return -1;
}

#ifdef _WIN32
struct __nexa_XInputVibration {
    WORD left, right;  // the heavy motor and the light one, 0 .. 65535
};
typedef DWORD (WINAPI *__nexa_XInputSetState)(DWORD, __nexa_XInputVibration*);
static __nexa_XInputSetState __nexa_xinput_set = nullptr;
static int __nexa_xinput_set_init = 0;
#elif !defined(__EMSCRIPTEN__) && !defined(__APPLE__)
// Force feedback is the evdev node's, not the joystick node's the reader
// opens, so the kernel's own input structures are needed here -- and only
// here, which is why the header is inside the rumble block rather than beside
// the reader's fcntl/unistd.
#include <linux/input.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <cstring>

static int __nexa_pad_ff_fd[4];
static int __nexa_pad_ff_id[4];
static int __nexa_pad_ff_init = 0;

// The event node for the device /dev/input/js<k> belongs to.
// /sys/class/input/js<k>/device is that device, and the event node sits inside
// it named event<N> -- which beats guessing, because the event numbering does
// not have to line up with the joystick numbering.
static int __nexa_gfx_pad_ff(int k) {
    if (!__nexa_pad_ff_init) {
        __nexa_pad_ff_init = 1;
        for (int i = 0; i < 4; i++) { __nexa_pad_ff_fd[i] = -1; __nexa_pad_ff_id[i] = -1; }
    }
    if (__nexa_pad_ff_fd[k] >= 0) return __nexa_pad_ff_fd[k];
    char dir[64];
    std::snprintf(dir, sizeof(dir), "/sys/class/input/js%d/device", k);
    DIR* d = opendir(dir);
    if (!d) return -1;
    char node[64];
    node[0] = 0;
    for (struct dirent* e = readdir(d); e; e = readdir(d)) {
        if (std::strncmp(e->d_name, "event", 5) == 0) {
            std::snprintf(node, sizeof(node), "/dev/input/%s", e->d_name);
            break;
        }
    }
    closedir(d);
    if (!node[0]) return -1;
    // Rumbling asks for more than reading did: the joystick node is readable by
    // anyone, an event node is writable by the input group or by whoever udev
    // handed the seat to. No write, no rumble, and gfx.rumble answers 0.
    __nexa_pad_ff_fd[k] = open(node, O_RDWR | O_CLOEXEC);
    return __nexa_pad_ff_fd[k];
}
#endif

// A level, not a pulse: it is what the motors are doing until something says
// otherwise, which is what the hardware itself offers. 0 stops them.
// 1 if the pad took it, 0 if there is no such pad or the platform has no
// rumble to offer -- so a program can ask once and know.
static int __nexa_gfx_rumble(int i, double low, double high) {
    const int k = __nexa_gfx_pad_slot(i);
    if (k < 0) return 0;
    if (low < 0.0) low = 0.0;
    if (low > 1.0) low = 1.0;
    if (high < 0.0) high = 0.0;
    if (high > 1.0) high = 1.0;
#ifdef _WIN32
    if (!__nexa_xinput_set_init) {
        __nexa_xinput_set_init = 1;
        const char* const dlls[] = { "xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll" };
        for (int d = 0; d < 3 && !__nexa_xinput_set; d++) {
            HMODULE h = LoadLibraryA(dlls[d]);
            if (h) __nexa_xinput_set = (__nexa_XInputSetState)(void*)GetProcAddress(h, "XInputSetState");
        }
    }
    if (!__nexa_xinput_set) return 0;
    __nexa_XInputVibration v;
    v.left = (WORD)(low * 65535.0 + 0.5);
    v.right = (WORD)(high * 65535.0 + 0.5);
    return __nexa_xinput_set((DWORD)k, &v) == 0 ? 1 : 0;
#elif defined(__EMSCRIPTEN__)
    // The browser's Gamepad API. Its effects have a duration rather than being
    // a level, so each call starts a fresh one: a program holding a level by
    // calling once a frame -- which a game loop does anyway -- rumbles without
    // a gap, and one that sets a level and walks away gets about a second of
    // it. Nothing here is reached unless the page has seen a button pressed,
    // which is also what it takes for the pad to be visible at all.
    return EM_ASM_INT({
        var pads = (navigator.getGamepads && navigator.getGamepads()) || [];
        var g = pads[$0];
        if (!g || !g.vibrationActuator || !g.vibrationActuator.playEffect) return 0;
        if ($1 <= 0 && $2 <= 0) {
            if (g.vibrationActuator.reset) g.vibrationActuator.reset();
            else g.vibrationActuator.playEffect("dual-rumble",
                { duration: 0, strongMagnitude: 0, weakMagnitude: 0 });
            return 1;
        }
        g.vibrationActuator.playEffect("dual-rumble",
            { duration: 1000, strongMagnitude: $1, weakMagnitude: $2 });
        return 1;
    }, k, low, high);
#elif defined(__APPLE__)
    // No reader here either, so there is never a pad to shake.
    (void)low;
    (void)high;
    return 0;
#else
    const int fd = __nexa_gfx_pad_ff(k);
    if (fd < 0) return 0;
    struct ff_effect fx;
    std::memset(&fx, 0, sizeof(fx));
    fx.type = FF_RUMBLE;
    // -1 the first time, so the kernel assigns an id; the id it gives back is
    // reused after that, which updates the effect in place rather than piling
    // up a new one for every frame a game holds the level.
    fx.id = (__s16)__nexa_pad_ff_id[k];
    fx.u.rumble.strong_magnitude = (__u16)(low * 65535.0 + 0.5);
    fx.u.rumble.weak_magnitude = (__u16)(high * 65535.0 + 0.5);
    // replay.length is milliseconds in a 16-bit field, so the longest a single
    // effect can run is about 65 seconds. gfx.rumble is a level, and the way to
    // say that here is the longest effect the interface allows, refreshed by
    // the next call.
    fx.replay.length = 0xFFFF;
    fx.replay.delay = 0;
    if (ioctl(fd, EVIOCSFF, &fx) < 0) return 0;
    __nexa_pad_ff_id[k] = fx.id;
    struct input_event play;
    std::memset(&play, 0, sizeof(play));
    play.type = EV_FF;
    play.code = (__u16)fx.id;
    play.value = (low > 0.0 || high > 0.0) ? 1 : 0;  // 0 stops the motors
    return write(fd, &play, sizeof(play)) == (ssize_t)sizeof(play) ? 1 : 0;
#endif
}
)NEXA_GFX";
    return out;
}

}  // namespace nexa
