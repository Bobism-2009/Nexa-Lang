// gfx3d.cursor, gfx3d.mouse_lock, gfx3d.mouse_dx and gfx3d.mouse_dy: the
// mouse as a camera stick rather than a pointer. A first-person program turns
// the view by how far the mouse moved, not by where it is, and it needs the
// cursor out of sight and kept inside the window while it does.
//
// gfx3d.cursor(on) shows or hides the cursor over the window.
// gfx3d.mouse_lock(on) hides it too, and keeps it from leaving: the program
//   still sees motion, as gfx3d.mouse_dx / mouse_dy, but the pointer stays put.
// gfx3d.mouse_dx() / mouse_dy() are the pixels moved since the last poll,
//   locked or not; right and down are positive.
//
// The lock lets go whenever the window loses focus -- an alt-tab must hand
// the user their cursor back -- and takes hold again when focus returns, with
// that first frame's motion dropped, since it is the jump back to the centre
// rather than anything the user did. gfx3d.close lets go for good.
//
// How each backend holds the pointer:
//   Windows  hide by clearing the class cursor, ClipCursor to the client
//            area, and warp back to the centre each poll (SetCursorPos); the
//            motion is the distance from the centre.
//   X11      an empty cursor (XDefineCursor), and XWarpPointer to the centre.
//   macOS    NSCursor hide, and the pointer detached from the mouse
//            (CGAssociateMouseAndMouseCursorPosition); motion from the
//            events' deltaX/deltaY.
//   browser  pointer lock on the canvas, motion from movementX/movementY.
//            A browser grants the lock only on a click, so it is asked for
//            and arrives with the user's next click.
//
// A program that calls none of the four carries none of it: the slice is
// spliced into the runtime by text, and its source stays as written.
inline std::string gfx3dMouseLookCpp() {
    return R"NEXA_ML(
// --- gfx3d.cursor / mouse_lock / mouse_dx / mouse_dy -------------------------
static void __nexa_g3_ml_show(int on) {
#if defined(_WIN32)
    if (!__nexa_g3.hwnd) return;
    HCURSOR c = on ? LoadCursor(nullptr, IDC_ARROW) : nullptr;
    // The class cursor is what Windows puts back every time the pointer
    // moves over the window; clearing it is what keeps the cursor hidden.
    SetClassLongPtr(__nexa_g3.hwnd, GCLP_HCURSOR, (LONG_PTR)c);
    SetCursor(c);
#elif defined(NEXA_WASM)
    EM_ASM({
        var c = document.getElementById('canvas');
        if (c) c.style.cursor = $0 ? '' : 'none';
    }, on);
#elif defined(__APPLE__)
    // NSCursor's hide is counted; this is only ever called on a change, so
    // the count goes 0 -> 1 -> 0 and never further.
    if (on) [NSCursor unhide]; else [NSCursor hide];
#elif defined(__linux__)
    if (!__nexa_g3.dpy) return;
    if (on) {
        XUndefineCursor(__nexa_g3.dpy, __nexa_g3.win);
    } else {
        static char none[1] = {0};
        Pixmap p = XCreateBitmapFromData(__nexa_g3.dpy, __nexa_g3.win, none, 1, 1);
        XColor black;
        std::memset(&black, 0, sizeof(black));
        Cursor blank = XCreatePixmapCursor(__nexa_g3.dpy, p, p, &black, &black, 0, 0);
        XDefineCursor(__nexa_g3.dpy, __nexa_g3.win, blank);
        XFreeCursor(__nexa_g3.dpy, blank);
        XFreePixmap(__nexa_g3.dpy, p);
    }
    XFlush(__nexa_g3.dpy);
#else
    (void)on;
#endif
}

// The window's centre, in the coordinates __nexa_g3.mx / my are read in.
static void __nexa_g3_ml_centre(int* cx, int* cy) {
#if defined(_WIN32)
    RECT r;
    if (__nexa_g3.hwnd && GetClientRect(__nexa_g3.hwnd, &r)) {
        *cx = (r.right - r.left) / 2;
        *cy = (r.bottom - r.top) / 2;
        return;
    }
#endif
    *cx = __nexa_g3.w / 2;
    *cy = __nexa_g3.h / 2;
}

#if defined(_WIN32) || (defined(__linux__) && !defined(NEXA_WASM))
static void __nexa_g3_ml_warp(int x, int y) {
#if defined(_WIN32)
    POINT p = {x, y};
    if (ClientToScreen(__nexa_g3.hwnd, &p)) SetCursorPos(p.x, p.y);
#else
    XWarpPointer(__nexa_g3.dpy, None, __nexa_g3.win, 0, 0, 0, 0, x, y);
    XFlush(__nexa_g3.dpy);
#endif
}
#endif

#if defined(_WIN32)
// Re-applied each locked poll, not once: Windows drops the clip on its own
// when another window so much as flashes forward.
static void __nexa_g3_ml_clip(int on) {
    if (!on || !__nexa_g3.hwnd) { ClipCursor(nullptr); return; }
    RECT r;
    if (!GetClientRect(__nexa_g3.hwnd, &r)) return;
    POINT a = {r.left, r.top}, b = {r.right, r.bottom};
    ClientToScreen(__nexa_g3.hwnd, &a);
    ClientToScreen(__nexa_g3.hwnd, &b);
    RECT s = {a.x, a.y, b.x, b.y};
    ClipCursor(&s);
}
#endif

#if defined(__APPLE__) && !defined(NEXA_WASM)
// Looked up rather than linked: they live in CoreGraphics, which AppKit
// loads, but which a program linked against Cocoa alone does not name.
typedef int (*__nexa_g3_ml_assoc_fn)(unsigned int);
typedef int (*__nexa_g3_ml_warp_fn)(CGPoint);
static void __nexa_g3_ml_mac_hold(int on) {
    static __nexa_g3_ml_assoc_fn assoc = (__nexa_g3_ml_assoc_fn)dlsym(RTLD_DEFAULT, "CGAssociateMouseAndMouseCursorPosition");
    static __nexa_g3_ml_warp_fn warp = (__nexa_g3_ml_warp_fn)dlsym(RTLD_DEFAULT, "CGWarpMouseCursorPosition");
    if (on && warp && __nexa_g3_nswin && __nexa_g3_nsview) {
        // Into the window's middle first, so a click made while locked lands
        // on this window. CoreGraphics counts down from the top of the main
        // screen; Cocoa counts up from its bottom.
        NSRect f = [__nexa_g3_nswin convertRectToScreen:[__nexa_g3_nsview convertRect:[__nexa_g3_nsview bounds] toView:nil]];
        NSArray* screens = [NSScreen screens];
        CGFloat top = [screens count] ? [[screens objectAtIndex:0] frame].size.height : 0;
        warp(CGPointMake(f.origin.x + f.size.width / 2, top - (f.origin.y + f.size.height / 2)));
    }
    if (assoc) assoc(on ? 0u : 1u);
}
#endif

static void __nexa_g3_ml_hold(int on) {
#if defined(_WIN32)
    __nexa_g3_ml_clip(on);
#elif defined(NEXA_WASM)
    if (on) {
        // Deferred until the user's next click if this is not inside one;
        // the browser allows nothing else.
        emscripten_request_pointerlock("#canvas", EM_TRUE);
        __nexa_g3_ml_asked = 1;
    } else {
        emscripten_exit_pointerlock();
        __nexa_g3_ml_asked = 0;
    }
#elif defined(__APPLE__)
    __nexa_g3_ml_mac_hold(on);
#else
    (void)on;
#endif
}

static void __nexa_g3_ml_frame(void) {
    __nexa_g3_ml_dx = 0;
    __nexa_g3_ml_dy = 0;
    const int focused = __nexa_g3_focused();
    const int want = (__nexa_g3_ml_lock && focused) ? 1 : 0;
    const int show = ((__nexa_g3_ml_hide || __nexa_g3_ml_lock) && focused) ? 0 : 1;
    if (show != __nexa_g3_ml_shown) {
        __nexa_g3_ml_show(show);
        __nexa_g3_ml_shown = show;
    }
    if (want != __nexa_g3_ml_held) {
        __nexa_g3_ml_hold(want);
        __nexa_g3_ml_held = want;
        // The step into or out of the lock is the pointer being moved for
        // the user, not by them.
        __nexa_g3_ml_skip = 1;
    }
#if defined(_WIN32) || (defined(__linux__) && !defined(NEXA_WASM))
    if (want) {
        int cx = 0, cy = 0;
        __nexa_g3_ml_centre(&cx, &cy);
        if (!__nexa_g3_ml_skip) {
            __nexa_g3_ml_dx = __nexa_g3.mx - cx;
            __nexa_g3_ml_dy = __nexa_g3.my - cy;
        }
#if defined(_WIN32)
        __nexa_g3_ml_clip(1);
#endif
        if (__nexa_g3.mx != cx || __nexa_g3.my != cy) __nexa_g3_ml_warp(cx, cy);
        // Where the pointer is now, which is also what mouse_x / mouse_y
        // read while locked: the middle, steady, not the jitter around it.
        __nexa_g3.mx = cx;
        __nexa_g3.my = cy;
    } else if (focused && __nexa_g3_ml_have && !__nexa_g3_ml_skip) {
        __nexa_g3_ml_dx = __nexa_g3.mx - __nexa_g3_ml_px;
        __nexa_g3_ml_dy = __nexa_g3.my - __nexa_g3_ml_py;
    }
    __nexa_g3_ml_px = __nexa_g3.mx;
    __nexa_g3_ml_py = __nexa_g3.my;
    __nexa_g3_ml_have = 1;
#else
#if defined(__APPLE__) && !defined(NEXA_WASM)
    // Plain moves arrive as events only when the window asks for them.
    if (__nexa_g3_nswin && ![__nexa_g3_nswin acceptsMouseMovedEvents])
        [__nexa_g3_nswin setAcceptsMouseMovedEvents:YES];
#endif
#if defined(NEXA_WASM)
    // Escape ends a browser's pointer lock without asking; ask again, once,
    // and the next click takes it.
    if (want) {
        EmscriptenPointerlockChangeEvent st;
        if (emscripten_get_pointerlock_status(&st) == EMSCRIPTEN_RESULT_SUCCESS) {
            if (st.isActive) __nexa_g3_ml_asked = 0;
            else if (!__nexa_g3_ml_asked) __nexa_g3_ml_hold(1);
        }
    }
#endif
    // Whole pixels out, the fraction kept for next time, so slow motion on a
    // high-resolution mouse still adds up rather than rounding away.
    if (focused && !__nexa_g3_ml_skip) {
        __nexa_g3_ml_dx = (int)__nexa_g3_ml_ax;
        __nexa_g3_ml_dy = (int)__nexa_g3_ml_ay;
        __nexa_g3_ml_ax -= (float)__nexa_g3_ml_dx;
        __nexa_g3_ml_ay -= (float)__nexa_g3_ml_dy;
    } else {
        __nexa_g3_ml_ax = 0;
        __nexa_g3_ml_ay = 0;
    }
#endif
    __nexa_g3_ml_skip = 0;
}

// gfx3d.close, and the window going away: the cursor goes back the way the
// user had it. What the program asked for stays asked for, and a window
// opened again picks it up at its first poll.
static void __nexa_g3_ml_release(void) {
    if (__nexa_g3_ml_held) __nexa_g3_ml_hold(0);
    if (!__nexa_g3_ml_shown) __nexa_g3_ml_show(1);
    __nexa_g3_ml_held = 0;
    __nexa_g3_ml_shown = 1;
    __nexa_g3_ml_have = 0;
    __nexa_g3_ml_ax = 0;
    __nexa_g3_ml_ay = 0;
    __nexa_g3_ml_dx = 0;
    __nexa_g3_ml_dy = 0;
}

static void __nexa_gfx3d_cursor(int on) { __nexa_g3_ml_hide = on ? 0 : 1; }
static void __nexa_gfx3d_mouse_lock(int on) { __nexa_g3_ml_lock = on ? 1 : 0; }
static int __nexa_gfx3d_mouse_dx(void) { return __nexa_g3.ready ? __nexa_g3_ml_dx : 0; }
static int __nexa_gfx3d_mouse_dy(void) { return __nexa_g3.ready ? __nexa_g3_ml_dy : 0; }
)NEXA_ML";
}

// The state goes in early, ahead of the backends' event handlers, which add
// to it; the poll and close hooks go where those already read the mouse and
// take the window down.
inline void gfx3dApplyMouseLook(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) -> bool {
        const size_t at = s.find(from);
        if (at == std::string::npos) return false;
        s.replace(at, from.size(), to);
        return true;
    };
    put("static int __nexa_g3_focused(void);\n",
        "static int __nexa_g3_focused(void);\n"
        "static int __nexa_g3_ml_hide = 0, __nexa_g3_ml_lock = 0;\n"
        "static int __nexa_g3_ml_shown = 1, __nexa_g3_ml_held = 0, __nexa_g3_ml_skip = 0;\n"
        "static int __nexa_g3_ml_dx = 0, __nexa_g3_ml_dy = 0;\n"
        "static int __nexa_g3_ml_px = 0, __nexa_g3_ml_py = 0, __nexa_g3_ml_have = 0;\n"
        "static int __nexa_g3_ml_asked = 0;\n"
        "static float __nexa_g3_ml_ax = 0, __nexa_g3_ml_ay = 0;\n"
        "static void __nexa_g3_ml_frame(void);\n"
        "static void __nexa_g3_ml_release(void);\n");
    // Motion as the browser and macOS report it: a distance per event.
    put("    __nexa_g3.my = e->targetY;\n",
        "    __nexa_g3.my = e->targetY;\n"
        "    __nexa_g3_ml_ax += (float)e->movementX;\n"
        "    __nexa_g3_ml_ay += (float)e->movementY;\n");
    put("            if ((et == NSEventTypeKeyDown || et == NSEventTypeKeyUp) && __nexa_g3_focused()) {\n",
        "            if (et == NSEventTypeMouseMoved || et == NSEventTypeLeftMouseDragged ||\n"
        "                et == NSEventTypeRightMouseDragged || et == NSEventTypeOtherMouseDragged) {\n"
        "                __nexa_g3_ml_ax += (float)[ev deltaX];\n"
        "                __nexa_g3_ml_ay += (float)[ev deltaY];\n"
        "            }\n"
        "            if ((et == NSEventTypeKeyDown || et == NSEventTypeKeyUp) && __nexa_g3_focused()) {\n");
    put("    __nexa_g3_read_mouse();\n",
        "    __nexa_g3_read_mouse();\n"
        "    __nexa_g3_ml_frame();\n");
    put("    __nexa_g3_overlay_close();\n",
        "    __nexa_g3_ml_release();\n"
        "    __nexa_g3_overlay_close();\n");
    s += gfx3dMouseLookCpp();
}
