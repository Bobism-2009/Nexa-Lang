#pragma once
// os.maximizeconsolewindow() off Windows (see SYNTAX/Modules.txt). Windows has
// GetConsoleWindow; a terminal elsewhere has no handle to its own window, so:
//   - the xterm "maximize" escape, CSI 9;1 t, when stdout is a terminal (a
//     terminal without the feature ignores it);
//   - on Linux under X11 (and a terminal under XWayland), a _NET_WM_STATE
//     request to the window manager for the terminal's window: $WINDOWID, else
//     the focused window when its _NET_WM_PID is this process or one it runs
//     under. A handful of core requests on their own socket, not the gfx X11
//     client, so a console program stays small;
//   - on Wayland, where no client may move another's window, what each kind
//     of compositor offers instead:
//       KDE Plasma (KWin): a script KWin runs, sent over D-Bus, that maximizes
//       the window of a process this program runs under (the focused one when
//       it qualifies);
//       wlroots compositors (labwc, Wayfire, Hyprland, ...): the
//       zwlr_foreign_toplevel_management protocol, on the focused window, and
//       only when the program is in a terminal (the protocol names no process);
//       GNOME has no such way: only the escape sequence remains.
//     The Wayland and D-Bus messages are written here by hand too: nothing is
//     linked, nothing needs installing.
#include <string>

namespace nexa {

inline std::string osMaximizeConsoleCpp() {
    return R"NEXA_OSMAX(#if defined(__linux__) && !defined(NEXA_WASM)
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstddef>
#include <cstdlib>
#include <cstring>
// The terminal's own window, maximized through the window manager or the
// Wayland compositor (see os_maximize.inc in NexaC for which, and how).
// No stdio formatting or scanning and no heap here: on a static target those
// were 46KB of a console program.
// Run once: built for size, not speed, and kept out of main.
#if defined(__clang__)
#define __NEXA_MX_SMALL __attribute__((cold, minsize, noinline))
#else
#define __NEXA_MX_SMALL __attribute__((cold, noinline))
#endif
struct __nexa_MaxX { int fd; unsigned char r[64]; };
static unsigned __nexa_mx_g32(const unsigned char* p) { unsigned v; std::memcpy(&v, p, 4); return v; }
static void __nexa_mx_p16(unsigned char* p, unsigned v) { unsigned short s = (unsigned short)v; std::memcpy(p, &s, 2); }
static void __nexa_mx_p32(unsigned char* p, unsigned v) { std::memcpy(p, &v, 4); }
__NEXA_MX_SMALL static char* __nexa_mx_cat(char* at, const char* end, const char* t) {
  while (*t && at < end - 1) *at++ = *t++;
  *at = 0;
  return at;
}
__NEXA_MX_SMALL static char* __nexa_mx_dec(char* at, const char* end, unsigned long v) {
  char d[24];
  int n = 0;
  do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n && at < end - 1) *at++ = d[--n];
  *at = 0;
  return at;
}
// A decimal or 0x number at *t, moved past; 0 when there is none.
__NEXA_MX_SMALL static unsigned long __nexa_mx_num(const char** t) {
  const char* c = *t;
  unsigned long v = 0;
  if (c[0] == '0' && (c[1] == 'x' || c[1] == 'X')) {
    for (c += 2;; c++) {
      const int h = *c >= '0' && *c <= '9' ? *c - '0' : (*c | 32) >= 'a' && (*c | 32) <= 'f' ? (*c | 32) - 'a' + 10 : -1;
      if (h < 0) break;
      v = v * 16 + (unsigned long)h;
    }
  } else {
    for (; *c >= '0' && *c <= '9'; c++) v = v * 10 + (unsigned long)(*c - '0');
  }
  *t = c;
  return v;
}
// As much of a small file as fits in buf (cap - 1 bytes), NUL-ended; -1 if none.
__NEXA_MX_SMALL static long __nexa_mx_slurp(const char* path, char* buf, size_t cap) {
  const int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;
  size_t n = 0;
  for (ssize_t k; n + 1 < cap && (k = read(fd, buf + n, cap - 1 - n)) > 0;) n += (size_t)k;
  close(fd);
  buf[n] = 0;
  return (long)n;
}
__NEXA_MX_SMALL // A Unix socket at path; abstract: try the abstract name first (X11 does).
__NEXA_MX_SMALL static int __nexa_mx_connect(const char* path, int abstract) {
  for (; abstract >= 0; abstract--) {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    std::memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    size_t len = std::strlen(path);
    if (len + 2 > sizeof(a.sun_path)) len = sizeof(a.sun_path) - 2;
    std::memcpy(a.sun_path + abstract, path, len);
    const socklen_t sl = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + abstract + len + (abstract ? 0 : 1));
    if (connect(fd, (struct sockaddr*)&a, sl) == 0) return fd;
    close(fd);
  }
  return -1;
}
static int __nexa_mx_write(int fd, const void* b, size_t n) { return write(fd, b, n) == (ssize_t)n; }
static int __nexa_mx_read(int fd, unsigned char* b, size_t n) {
  while (n) {
    struct pollfd p = {fd, POLLIN, 0};
    if (poll(&p, 1, 1000) != 1) return 0;
    const ssize_t k = read(fd, b, n);
    if (k <= 0) return 0;
    b += k; n -= (size_t)k;
  }
  return 1;
}
__NEXA_MX_SMALL static int __nexa_mx_skip(int fd, size_t n) {
  unsigned char sink[256];
  for (size_t k; n; n -= k) {
    k = n < sizeof(sink) ? n : sizeof(sink);
    if (!__nexa_mx_read(fd, sink, k)) return 0;
  }
  return 1;
}
// Sends one request and reads its reply's first 32 bytes (the rest, skipped).
__NEXA_MX_SMALL static int __nexa_mx_ask(__nexa_MaxX* x, const unsigned char* q, size_t n) {
  if (write(x->fd, q, n) != (ssize_t)n) return 0;
  for (;;) {
    if (!__nexa_mx_read(x->fd, x->r, 32)) return 0;
    if (x->r[0] == 0) return 0;  // an error
    size_t more = x->r[0] == 1 ? 4 * (size_t)__nexa_mx_g32(x->r + 4) : 0;
    const size_t keep = more < 32 ? more : 32;
    if (keep && !__nexa_mx_read(x->fd, x->r + 32, keep)) return 0;
    if (!__nexa_mx_skip(x->fd, more - keep)) return 0;
    if (x->r[0] == 1) return 1;  // events before it are passed over
  }
}
__NEXA_MX_SMALL static unsigned __nexa_mx_atom(__nexa_MaxX* x, const char* name) {
  unsigned char q[40] = {16, 0};
  const size_t n = std::strlen(name), words = 2 + (n + 3) / 4;
  __nexa_mx_p16(q + 2, (unsigned)words);
  __nexa_mx_p16(q + 4, (unsigned)n);
  std::memcpy(q + 8, name, n);
  return __nexa_mx_ask(x, q, words * 4) ? __nexa_mx_g32(x->r + 8) : 0;
}
// The first 32-bit value of a property, and whether there is one.
__NEXA_MX_SMALL static int __nexa_mx_prop(__nexa_MaxX* x, unsigned w, unsigned prop, unsigned* out) {
  unsigned char q[24] = {20, 0};
  __nexa_mx_p16(q + 2, 6);
  __nexa_mx_p32(q + 4, w);
  __nexa_mx_p32(q + 8, prop);
  __nexa_mx_p32(q + 20, 1);
  if (!__nexa_mx_ask(x, q, 24) || x->r[1] != 32 || __nexa_mx_g32(x->r + 16) < 1) return 0;
  *out = __nexa_mx_g32(x->r + 32);
  return 1;
}
// The MIT-MAGIC-COOKIE-1 for display n: an entry for this machine (or for any
// machine) wins, otherwise the first for display n -- as the gfx X11 client.
__NEXA_MX_SMALL static int __nexa_mx_cookie(unsigned long n, unsigned char cookie[16]) {
  char path[4096];
  const char* xa = std::getenv("XAUTHORITY");
  const char* home = std::getenv("HOME");
  char* const pend = path + sizeof(path);
  if (xa && *xa) __nexa_mx_cat(path, pend, xa);
  else if (home) __nexa_mx_cat(__nexa_mx_cat(path, pend, home), pend, "/.Xauthority");
  else return 0;
  static char f[16384];  // an authority file runs to a few hundred bytes
  const long got = __nexa_mx_slurp(path, f, sizeof(f));
  if (got < 0) return 0;
  const size_t len = (size_t)got;
  char host[256] = {0}, num[24];
  gethostname(host, sizeof(host) - 1);
  __nexa_mx_dec(num, num + sizeof(num), n);
  const size_t hostn = std::strlen(host), numn = std::strlen(num);
  const unsigned char* u = (const unsigned char*)f;
  int best = 0;
  for (size_t at = 0; at + 2 <= len;) {
    const unsigned family = (unsigned)(u[at] << 8 | u[at + 1]);
    at += 2;
    const unsigned char* field[4];
    size_t flen[4];
    int ok = 1;
    for (int i = 0; i < 4 && ok; i++) {
      if (at + 2 > len) { ok = 0; break; }
      flen[i] = (size_t)(u[at] << 8 | u[at + 1]);
      field[i] = u + at + 2;
      at += 2 + flen[i];
      if (at > len) ok = 0;
    }
    if (!ok) break;
    if (flen[2] != 18 || std::memcmp(field[2], "MIT-MAGIC-COOKIE-1", 18) != 0 || flen[3] != 16) continue;
    if (flen[1] && (flen[1] != numn || std::memcmp(field[1], num, numn) != 0)) continue;
    const int here = family == 65535 || (family == 256 && flen[0] == hostn && hostn && std::memcmp(field[0], host, hostn) == 0);
    if (best < (here ? 2 : 1)) { best = here ? 2 : 1; std::memcpy(cookie, field[3], 16); }
    if (best == 2) break;
  }
  return best != 0;
}
// This process and those it runs under (the shell, the terminal, ...): at most
// max of them, nearest first.
__NEXA_MX_SMALL static int __nexa_mx_parents(unsigned long* out, int max) {
  unsigned long p = (unsigned long)getpid();
  int n = 0;
  while (p > 1 && n < max) {
    out[n++] = p;
    char path[64];
    __nexa_mx_cat(__nexa_mx_dec(__nexa_mx_cat(path, path + sizeof(path), "/proc/"), path + sizeof(path), p),
                  path + sizeof(path), "/stat");
    char st[512];
    if (__nexa_mx_slurp(path, st, sizeof(st)) < 0) break;
    const char* e = std::strrchr(st, ')');  // "pid (name) state ppid ..."
    p = 0;
    if (e && e[1] == ' ' && e[2] && e[3] == ' ') { e += 4; p = __nexa_mx_num(&e); }
  }
  return n;
}
// 1 when the window manager was asked to maximize the terminal's window.
// Whether the terminal session began moments ago: a terminal started to run
// this program (a shortcut, foot -e) runs it before its window is on screen
// and focused, so the window to maximize may not exist yet.
__NEXA_MX_SMALL static int __nexa_mx_young() {
  char path[64], st[512], up[64];
  __nexa_mx_cat(__nexa_mx_dec(__nexa_mx_cat(path, path + sizeof(path), "/proc/"), path + sizeof(path),
                              (unsigned long)getsid(0)), path + sizeof(path), "/stat");
  if (__nexa_mx_slurp(path, st, sizeof(st)) < 0 || __nexa_mx_slurp("/proc/uptime", up, sizeof(up)) < 0) return 0;
  const char* e = std::strrchr(st, ')');
  for (int field = 2; e && *e && field < 22; e++) if (*e == ' ') field++;  // to starttime, the 22nd
  if (!e) return 0;
  const unsigned long start = __nexa_mx_num(&e);
  const char* u = up;
  const unsigned long now_s = __nexa_mx_num(&u);
  const long hz = sysconf(_SC_CLK_TCK);
  return hz > 0 && now_s * (unsigned long)hz < start + 3 * (unsigned long)hz;
}
__NEXA_MX_SMALL static int __nexa_os_maximize_x11(const unsigned long* chain, int nchain) {
  const char* disp = std::getenv("DISPLAY");
  if (!disp) return 0;
  if (std::strncmp(disp, "unix", 4) == 0) disp += 4;
  if (disp[0] != ':' || disp[1] < '0' || disp[1] > '9') return 0;  // a local display only
  const char* dn = disp + 1;
  const unsigned long n = __nexa_mx_num(&dn);
  char path[64];
  __nexa_mx_dec(__nexa_mx_cat(path, path + sizeof(path), "/tmp/.X11-unix/X"), path + sizeof(path), n);
  __nexa_MaxX x = {__nexa_mx_connect(path, 1), {0}};
  if (x.fd < 0) return 0;
  unsigned char hello[48] = {0};
  const unsigned one = 1;
  hello[0] = *(const unsigned char*)&one ? 'l' : 'B';
  __nexa_mx_p16(hello + 2, 11);
  size_t hn = 12;
  unsigned char cookie[16];
  if (__nexa_mx_cookie(n, cookie)) {
    __nexa_mx_p16(hello + 6, 18);
    __nexa_mx_p16(hello + 8, 16);
    std::memcpy(hello + 12, "MIT-MAGIC-COOKIE-1", 18);
    std::memcpy(hello + 32, cookie, 16);
    hn = 48;
  }
  unsigned root = 0, win = 0, v = 0;  // v: a property's value, where only its presence matters
  if (write(x.fd, hello, hn) == (ssize_t)hn && __nexa_mx_read(x.fd, x.r, 8) && x.r[0] == 1) {
    unsigned short words;  // the server answers in the order the client chose
    std::memcpy(&words, x.r + 6, 2);
    const size_t more = 4 * (size_t)words;
    unsigned char head[32];
    if (more >= 32 && __nexa_mx_read(x.fd, head, 32)) {
      unsigned short vlen;
      std::memcpy(&vlen, head + 16, 2);
      const size_t at = 32 + ((vlen + 3u) & ~3u) + 8 * (size_t)head[21];  // the first screen
      unsigned char r[4];
      if (at + 4 <= more && __nexa_mx_skip(x.fd, at - 32) && __nexa_mx_read(x.fd, r, 4) &&
          __nexa_mx_skip(x.fd, more - at - 4)) {
        root = __nexa_mx_g32(r);
      }
    }
  }
  const unsigned state = root ? __nexa_mx_atom(&x, "_NET_WM_STATE") : 0;
  if (state) {
    const char* wid = std::getenv("WINDOWID");
    const unsigned wm_state = __nexa_mx_atom(&x, "WM_STATE");
    if (wid && *wid) {
      // xterm's is its text widget: climb to the window the manager knows.
      unsigned w = (unsigned)__nexa_mx_num(&wid);
      for (int depth = 0; w && w != root && depth < 16; depth++) {
        if (__nexa_mx_prop(&x, w, wm_state, &v)) { win = w; break; }
        unsigned char q[8] = {15, 0};
        __nexa_mx_p16(q + 2, 2);
        __nexa_mx_p32(q + 4, w);
        w = __nexa_mx_ask(&x, q, 8) ? __nexa_mx_g32(x.r + 12) : 0;
      }
    }
    if (!win) {
      const unsigned active = __nexa_mx_atom(&x, "_NET_ACTIVE_WINDOW");
      const unsigned pid_atom = __nexa_mx_atom(&x, "_NET_WM_PID");
      // A new terminal's window may not be focused yet: look again for a second.
      const int tries = __nexa_mx_young() ? 10 : 1;
      for (int t = 0; t < tries && !win; t++) {
        if (t) { struct pollfd none = {-1, 0, 0}; poll(&none, 0, 100); }
        unsigned w = 0;
        if (__nexa_mx_prop(&x, root, active, &w) && w && __nexa_mx_prop(&x, w, pid_atom, &v)) {
          for (int i = 0; i < nchain; i++) if (chain[i] == v) win = w;
        }
      }
    }
  }
  if (win) {
    const unsigned vert = __nexa_mx_atom(&x, "_NET_WM_STATE_MAXIMIZED_VERT");
    const unsigned horz = __nexa_mx_atom(&x, "_NET_WM_STATE_MAXIMIZED_HORZ");
    unsigned char q[44] = {25, 0};
    __nexa_mx_p16(q + 2, 11);
    __nexa_mx_p32(q + 4, root);
    __nexa_mx_p32(q + 8, 0x180000);  // SubstructureNotify | SubstructureRedirect
    unsigned char* e = q + 12;
    e[0] = 33;  // ClientMessage
    e[1] = 32;
    __nexa_mx_p32(e + 4, win);
    __nexa_mx_p32(e + 8, state);
    __nexa_mx_p32(e + 12, 1);  // add
    __nexa_mx_p32(e + 16, vert);
    __nexa_mx_p32(e + 20, horz);
    __nexa_mx_p32(e + 24, 1);  // from an application
    unsigned char sync[4] = {43, 0};  // GetInputFocus: its reply means the message arrived
    __nexa_mx_p16(sync + 2, 1);
    if (__nexa_mx_write(x.fd, q, 44)) __nexa_mx_ask(&x, sync, 4);
  }
  close(x.fd);
  return win != 0;
}

// ---- Wayland, wlroots compositors: zwlr_foreign_toplevel_manager_v1 ----
// The wire: each message is the object id, then (size << 16 | opcode), then
// its arguments in 32-bit words, strings as length (with the NUL) and bytes
// padded to 4. Ids the client makes count up from 2; the server's from
// 0xff000000.
struct __nexa_MaxW {
  int fd;
  unsigned next_id, manager_name, manager_version, manager;
  unsigned handles[64];
  unsigned char active[64];
  int nhandles;
  unsigned char in[8192];
  size_t inn;
};
// Appends a string argument at w[*n].
static void __nexa_mw_str(unsigned* w, int* n, const char* t) {
  const unsigned len = (unsigned)std::strlen(t) + 1;
  w[(*n)++] = len;
  std::memset(w + *n, 0, (len + 3) / 4 * 4);
  std::memcpy(w + *n, t, len);
  *n += (int)((len + 3) / 4);
}
__NEXA_MX_SMALL static int __nexa_mw_send(__nexa_MaxW* c, unsigned obj, unsigned op, unsigned* w, int nw) {
  w[0] = obj;
  w[1] = (unsigned)(nw * 4) << 16 | op;
  return __nexa_mx_write(c->fd, w, (size_t)nw * 4);
}
// Reads events until the callback `cb` says done: 1, or 0 on an error or when
// ms pass with nothing to read.
__NEXA_MX_SMALL static int __nexa_mw_until(__nexa_MaxW* c, unsigned cb, int ms) {
  for (;;) {
    while (c->inn >= 8) {
      unsigned h[2];
      std::memcpy(h, c->in, 8);
      const size_t size = h[1] >> 16;
      const unsigned op = h[1] & 0xffff;
      if (size < 8 || size > sizeof(c->in)) return 0;
      if (c->inn < size) break;
      unsigned a[2048];
      std::memcpy(a, c->in + 8, size - 8);
      const size_t na = (size - 8) / 4;
      if (h[0] == 1 && op == 0) return 0;  // wl_display.error
      if (h[0] == cb && op == 0) {
        c->inn -= size;
        std::memmove(c->in, c->in + size, c->inn);
        return 1;
      }
      if (h[0] == 2 && op == 0 && na >= 3) {  // wl_registry.global: name, interface, version
        const unsigned len = a[1];
        if (len == 33 && 2 + (len + 3) / 4 < na && std::memcmp(a + 2, "zwlr_foreign_toplevel_manager_v1", 33) == 0) {
          c->manager_name = a[0];
          c->manager_version = a[2 + (len + 3) / 4];
        }
      } else if (c->manager && h[0] == c->manager && op == 0 && na >= 1 && c->nhandles < 64) {
        c->handles[c->nhandles] = a[0];  // a toplevel
        c->active[c->nhandles++] = 0;
      } else {
        for (int i = 0; i < c->nhandles; i++) {
          if (c->handles[i] != h[0]) continue;
          if (op == 4 && na >= 1) {  // state: an array of enum values; 2 is activated
            c->active[i] = 0;
            for (size_t k = 1; k < na && k <= a[0] / 4; k++) if (a[k] == 2) c->active[i] = 1;
          } else if (op == 6) {  // closed
            c->handles[i] = 0;
          }
        }
      }
      c->inn -= size;
      std::memmove(c->in, c->in + size, c->inn);
    }
    struct pollfd p = {c->fd, POLLIN, 0};
    if (poll(&p, 1, ms) != 1) return 0;
    unsigned char chunk[1024];
    const size_t room = sizeof(c->in) - c->inn;  // a message is never bigger than in
    const ssize_t k = read(c->fd, chunk, room < sizeof(chunk) ? room : sizeof(chunk));
    if (k <= 0) return 0;
    std::memcpy(c->in + c->inn, chunk, (size_t)k);
    c->inn += (size_t)k;
  }
}
__NEXA_MX_SMALL static int __nexa_mw_sync(__nexa_MaxW* c) {
  unsigned w[3];
  const unsigned cb = c->next_id++;
  w[2] = cb;
  return __nexa_mw_send(c, 1, 0, w, 3) && __nexa_mw_until(c, cb, 1000);  // wl_display.sync
}
__NEXA_MX_SMALL static void __nexa_os_maximize_wlr(const char* sock) {
  static __nexa_MaxW c;  // 8KB of buffer, off the stack
  std::memset(&c, 0, sizeof(c));
  c.fd = __nexa_mx_connect(sock, 0);
  if (c.fd < 0) return;
  c.next_id = 2;
  unsigned w[24];
  w[2] = c.next_id++;  // wl_display.get_registry: id 2
  if (__nexa_mw_send(&c, 1, 1, w, 3) && __nexa_mw_sync(&c) && c.manager_name) {
    int n = 2;
    w[n++] = c.manager_name;
    __nexa_mw_str(w, &n, "zwlr_foreign_toplevel_manager_v1");
    w[n++] = c.manager_version < 3 ? c.manager_version : 3;
    c.manager = c.next_id++;
    w[n++] = c.manager;
    // Binding sends every toplevel and its state; a sync after it waits for them.
    if (__nexa_mw_send(&c, 2, 0, w, n) && __nexa_mw_sync(&c)) {
      // A new terminal's window may not be focused yet: for a second, wait for
      // the focus to move to another window, or to one that appears.
      if (__nexa_mx_young()) {
        int was = -1;
        for (int i = 0; i < c.nhandles; i++) if (c.handles[i] && c.active[i]) was = i;
        for (int t = 0; t < 10; t++) {
          __nexa_mw_until(&c, 0, 100);
          int now = -1;
          for (int i = 0; i < c.nhandles; i++) if (c.handles[i] && c.active[i]) now = i;
          if (now >= 0 && now != was) break;
        }
      }
      for (int i = 0; i < c.nhandles; i++) {
        if (!c.handles[i] || !c.active[i]) continue;
        __nexa_mw_send(&c, c.handles[i], 0, w, 2);  // set_maximized
        __nexa_mw_sync(&c);
        break;
      }
    }
  }
  close(c.fd);
}

// ---- Wayland, KDE Plasma: a KWin script, by D-Bus ----
// A D-Bus message: a 16-byte head, header fields (code, signature, value),
// padded to 8, then the body; strings are a length, the bytes and a NUL.
struct __nexa_MaxD {
  int fd;
  unsigned serial;
  unsigned char m[1024];
  size_t n;
  unsigned char r[4096];
};
static void __nexa_md_pad(__nexa_MaxD* d, size_t k) { while (d->n % k) d->m[d->n++] = 0; }
static void __nexa_md_u32(__nexa_MaxD* d, unsigned v) { __nexa_md_pad(d, 4); std::memcpy(d->m + d->n, &v, 4); d->n += 4; }
__NEXA_MX_SMALL static void __nexa_md_str(__nexa_MaxD* d, const char* t) {
  const size_t len = std::strlen(t);
  if (d->n + len + 8 > sizeof(d->m)) return;
  __nexa_md_u32(d, (unsigned)len);
  std::memcpy(d->m + d->n, t, len + 1);
  d->n += len + 1;
}
__NEXA_MX_SMALL static void __nexa_md_field(__nexa_MaxD* d, int code, char type, const char* v) {
  __nexa_md_pad(d, 8);
  d->m[d->n++] = (unsigned char)code;
  d->m[d->n++] = 1;
  d->m[d->n++] = (unsigned char)type;
  d->m[d->n++] = 0;
  if (type == 'g') {
    const size_t len = std::strlen(v);
    d->m[d->n++] = (unsigned char)len;
    std::memcpy(d->m + d->n, v, len + 1);
    d->n += len + 1;
  } else {
    __nexa_md_str(d, v);
  }
}
// Calls dest's path.iface.member with up to two string arguments; the reply's
// body (its first 4 bytes, an int or a bool here) goes to *out. 1 on a reply.
__NEXA_MX_SMALL static int __nexa_md_call(__nexa_MaxD* d, const char* dest, const char* path, const char* iface,
                                          const char* member, const char* a1, const char* a2, unsigned* out) {
  const unsigned one = 1;
  d->n = 0;
  d->m[d->n++] = *(const unsigned char*)&one ? 'l' : 'B';
  d->m[d->n++] = 1;  // a method call
  d->m[d->n++] = 0;
  d->m[d->n++] = 1;
  __nexa_md_u32(d, 0);  // the body's length, filled in below
  const unsigned serial = ++d->serial;
  __nexa_md_u32(d, serial);
  __nexa_md_u32(d, 0);  // the fields' length
  const size_t fields = d->n;
  __nexa_md_field(d, 1, 'o', path);
  __nexa_md_field(d, 2, 's', iface);
  __nexa_md_field(d, 3, 's', member);
  __nexa_md_field(d, 6, 's', dest);
  if (a1) __nexa_md_field(d, 8, 'g', a2 ? "ss" : "s");
  const unsigned flen = (unsigned)(d->n - fields);
  std::memcpy(d->m + 12, &flen, 4);
  __nexa_md_pad(d, 8);
  const size_t body = d->n;
  if (a1) __nexa_md_str(d, a1);
  if (a2) __nexa_md_str(d, a2);
  const unsigned blen = (unsigned)(d->n - body);
  std::memcpy(d->m + 4, &blen, 4);
  if (!__nexa_mx_write(d->fd, d->m, d->n)) return 0;
  for (;;) {  // signals (NameAcquired) and others' replies are passed over
    unsigned char h[16];
    if (!__nexa_mx_read(d->fd, h, 16)) return 0;
    unsigned bl, fl;
    std::memcpy(&bl, h + 4, 4);
    std::memcpy(&fl, h + 12, 4);
    const size_t rest = ((fl + 7u) & ~7u) + bl;
    const size_t keep = rest < sizeof(d->r) ? rest : sizeof(d->r);
    if (!__nexa_mx_read(d->fd, d->r, keep) || !__nexa_mx_skip(d->fd, rest - keep)) return 0;
    if (h[1] != 2 && h[1] != 3) continue;
    unsigned reply = 0;
    for (size_t at = 0; at + 8 <= fl && at + 8 <= keep;) {  // find REPLY_SERIAL
      const int code = d->r[at];
      const int slen = d->r[at + 1];
      const char type = (char)d->r[at + 2];
      size_t v = at + 3 + (size_t)slen;
      if (type == 'u' || type == 'o' || type == 's') v = (v + 3) & ~(size_t)3;
      if (v + 4 > keep) break;
      unsigned u;
      std::memcpy(&u, d->r + v, 4);
      if (code == 5 && type == 'u') reply = u;
      if (type == 'o' || type == 's') v += 4 + u + 1;
      else if (type == 'g') v += 1 + d->r[v] + 1;
      else v += 4;
      at = (v + 7) & ~(size_t)7;
    }
    if (reply != serial) continue;
    const size_t b = (fl + 7u) & ~7u;
    if (out && h[1] == 2 && b + 4 <= keep) std::memcpy(out, d->r + b, 4);
    return h[1] == 2;
  }
}
__NEXA_MX_SMALL static void __nexa_os_maximize_kwin(const unsigned long* chain, int nchain) {
  // The session bus: unix:path=... or unix:abstract=..., else $XDG_RUNTIME_DIR/bus.
  char path[256] = {0};
  int abstract = 0;
  const char* bus = std::getenv("DBUS_SESSION_BUS_ADDRESS");
  const char* run = std::getenv("XDG_RUNTIME_DIR");
  if (bus && std::strncmp(bus, "unix:", 5) == 0) {
    const char* p = std::strstr(bus, "path=");
    const char* q = std::strstr(bus, "abstract=");
    const char* v = p ? p + 5 : q ? q + 9 : nullptr;
    abstract = !p && q;
    for (size_t i = 0; v && v[i] && v[i] != ',' && v[i] != ';' && i + 1 < sizeof(path); i++) path[i] = v[i];
  } else if (run) {
    __nexa_mx_cat(__nexa_mx_cat(path, path + sizeof(path), run), path + sizeof(path), "/bus");
  }
  if (!path[0] || !run) return;
  static __nexa_MaxD d;
  std::memset(&d, 0, sizeof(d));
  d.fd = __nexa_mx_connect(path, abstract);
  if (d.fd < 0) return;
  // The script, to a file KWin reads: the window of a process in the chain,
  // the focused one first. KWin 6 and 5 name things differently.
  char js[2048], file[256], name[64];
  char* const je = js + sizeof(js);
  __nexa_mx_dec(__nexa_mx_cat(name, name + sizeof(name), "nexa-maximize-"), name + sizeof(name), chain[0]);
  char* at = __nexa_mx_cat(js, je, "var p=[");
  for (int i = 0; i < nchain; i++) at = __nexa_mx_dec(__nexa_mx_cat(at, je, i ? "," : ""), je, chain[i]);
  __nexa_mx_cat(at, je,
    "];var a=workspace.activeWindow||workspace.activeClient;"
    "var l=workspace.windowList?workspace.windowList():workspace.clientList();"
    "var w=a&&p.indexOf(a.pid)>=0?a:null;"
    "for(var i=0;!w&&i<l.length;i++)if(p.indexOf(l[i].pid)>=0&&l[i].normalWindow)w=l[i];"
    "function done(){callDBus('org.kde.KWin','/Scripting','org.kde.kwin.Scripting','unloadScript','");
  at = __nexa_mx_cat(__nexa_mx_cat(js + std::strlen(js), je, name), je, "');}");
  // Not there yet (a terminal started to run this program): when it appears.
  __nexa_mx_cat(at, je,
    "if(w){w.setMaximize(true,true);done();}"
    "else{var s=workspace.windowAdded||workspace.clientAdded;"
    "s.connect(function(n){if(p.indexOf(n.pid)>=0&&n.normalWindow){n.setMaximize(true,true);done();}});}");
  __nexa_mx_cat(__nexa_mx_cat(__nexa_mx_cat(__nexa_mx_cat(file, file + sizeof(file), run), file + sizeof(file), "/"),
                              file + sizeof(file), name), file + sizeof(file), ".js");
  const int f = open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (f < 0) { close(d.fd); return; }
  const int wrote = __nexa_mx_write(f, js, std::strlen(js));
  close(f);
  // AUTH EXTERNAL with the uid in hex digits of its decimal form, then BEGIN.
  char auth[64], uid[24];
  __nexa_mx_dec(uid, uid + sizeof(uid), (unsigned long)getuid());
  char* u = __nexa_mx_cat(auth, auth + sizeof(auth), "AUTH EXTERNAL ");
  for (const char* c = uid; *c; c++) { *u++ = '3'; *u++ = *c; }
  __nexa_mx_cat(u, auth + sizeof(auth), "\r\n");
  unsigned char ok[128];
  unsigned id = 0, loaded = 1;
  if (wrote && __nexa_mx_write(d.fd, "", 1) && __nexa_mx_write(d.fd, auth, std::strlen(auth)) &&
      __nexa_mx_read(d.fd, ok, 2) && ok[0] == 'O' && ok[1] == 'K') {
    // the rest of the OK line
    for (int i = 0; i < 126 && __nexa_mx_read(d.fd, ok, 1) && ok[0] != '\n';) i++;
    if (__nexa_mx_write(d.fd, "BEGIN\r\n", 7) &&
        __nexa_md_call(&d, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "Hello",
                       nullptr, nullptr, nullptr) &&
        __nexa_md_call(&d, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "loadScript", file, name, &id)) {
      char obj[64];
      __nexa_mx_dec(__nexa_mx_cat(obj, obj + sizeof(obj), "/Scripting/Script"), obj + sizeof(obj), id);
      if (!__nexa_md_call(&d, "org.kde.KWin", obj, "org.kde.kwin.Script", "run", nullptr, nullptr, nullptr)) {
        __nexa_mx_dec(__nexa_mx_cat(obj, obj + sizeof(obj), "/"), obj + sizeof(obj), id);  // KWin 5
        __nexa_md_call(&d, "org.kde.KWin", obj, "org.kde.kwin.Script", "run", nullptr, nullptr, nullptr);
      }
      // KWin may read the file after run returns: the script unloads itself
      // once it has maximized, so wait for that (a second at most) before the
      // file goes. A script still waiting for its window stays loaded.
      for (int i = 0; i < 40 && loaded; i++) {
        struct pollfd none = {-1, 0, 0};
        poll(&none, 0, 25);
        if (!__nexa_md_call(&d, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "isScriptLoaded", name,
                            nullptr, &loaded)) break;
      }
    }
  }
  unlink(file);
  close(d.fd);
}

__NEXA_MX_SMALL static void __nexa_os_maximize_desktop() {
  unsigned long chain[64];
  const int nchain = __nexa_mx_parents(chain, 64);
  if (__nexa_os_maximize_x11(chain, nchain)) return;
  const char* wl = std::getenv("WAYLAND_DISPLAY");
  const char* run = std::getenv("XDG_RUNTIME_DIR");
  if (!wl || !*wl || nchain == 0) return;
  char sock[256];
  if (wl[0] == '/') __nexa_mx_cat(sock, sock + sizeof(sock), wl);
  else if (run) __nexa_mx_cat(__nexa_mx_cat(__nexa_mx_cat(sock, sock + sizeof(sock), run), sock + sizeof(sock), "/"), sock + sizeof(sock), wl);
  else return;
  const char* de = std::getenv("XDG_CURRENT_DESKTOP");
  if (de && std::strstr(de, "KDE")) __nexa_os_maximize_kwin(chain, nchain);
  else if (isatty(0) || isatty(1)) __nexa_os_maximize_wlr(sock);
}
#endif
)NEXA_OSMAX";
}

}  // namespace nexa
