#pragma once
// os.maximizeconsolewindow() off Windows (see SYNTAX/Modules.txt). Windows has
// GetConsoleWindow; a terminal elsewhere has no handle to its own window, so:
//   - the xterm "maximize" escape, CSI 9;1 t, when stdout is a terminal (a
//     terminal without the feature ignores it);
//   - on Linux under X11, a _NET_WM_STATE request to the window manager for the
//     terminal's window: $WINDOWID, else the focused window when its
//     _NET_WM_PID is this process or one it runs under. A handful of core
//     requests on their own socket, not the gfx X11 client, so a console
//     program stays small. A native Wayland terminal cannot be reached.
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
// The terminal's own window, maximized through the window manager: a few X11
// requests down the socket. The window is $WINDOWID (xterm, Konsole, xfce4-
// terminal), or the focused one when that belongs to a process this program
// runs under. Wayland windows are out of reach; the escape sequence remains.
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
__NEXA_MX_SMALL static int __nexa_mx_read(int fd, unsigned char* b, size_t n) {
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
// Whether pid is this process or one it runs under.
__NEXA_MX_SMALL static int __nexa_mx_ancestor(unsigned long pid) {
  unsigned long p = (unsigned long)getpid();
  for (int depth = 0; p > 1 && depth < 64; depth++) {
    if (p == pid) return 1;
    char path[64];
    __nexa_mx_cat(__nexa_mx_dec(__nexa_mx_cat(path, path + sizeof(path), "/proc/"), path + sizeof(path), p),
                  path + sizeof(path), "/stat");
    char st[512];
    if (__nexa_mx_slurp(path, st, sizeof(st)) < 0) return 0;
    const char* e = std::strrchr(st, ')');  // "pid (name) state ppid ..."
    p = 0;
    if (e && e[1] == ' ' && e[2] && e[3] == ' ') { e += 4; p = __nexa_mx_num(&e); }
  }
  return 0;
}
__NEXA_MX_SMALL static void __nexa_os_maximize_x11() {
  const char* disp = std::getenv("DISPLAY");
  if (!disp) return;
  if (std::strncmp(disp, "unix", 4) == 0) disp += 4;
  if (disp[0] != ':' || disp[1] < '0' || disp[1] > '9') return;  // a local display only
  const char* dn = disp + 1;
  const unsigned long n = __nexa_mx_num(&dn);
  char path[64];
  __nexa_mx_dec(__nexa_mx_cat(path, path + sizeof(path), "/tmp/.X11-unix/X"), path + sizeof(path), n);
  __nexa_MaxX x = {-1, {0}};
  for (int abstract = 1; abstract >= 0 && x.fd < 0; abstract--) {
    x.fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (x.fd < 0) return;
    struct sockaddr_un a;
    std::memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    const size_t len = std::strlen(path);
    std::memcpy(a.sun_path + abstract, path, len);
    const socklen_t sl = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + abstract + len + (abstract ? 0 : 1));
    if (connect(x.fd, (struct sockaddr*)&a, sl) != 0) { close(x.fd); x.fd = -1; }
  }
  if (x.fd < 0) return;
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
      unsigned w = 0;
      if (__nexa_mx_prop(&x, root, active, &w) && w && __nexa_mx_prop(&x, w, pid_atom, &v) && __nexa_mx_ancestor(v)) win = w;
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
    if (write(x.fd, q, 44) == 44) __nexa_mx_ask(&x, sync, 4);
  }
  close(x.fd);
}
#endif
)NEXA_OSMAX";
}

}  // namespace nexa
