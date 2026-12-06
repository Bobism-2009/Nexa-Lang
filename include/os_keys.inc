#pragma once
// os.grepkeys() / os.getkey() / os.keypressed() off Windows (SYNTAX/Modules.txt).
//
// On Windows they are _getch and _kbhit: one key, unechoed, without Enter, and
// a key typed while the program is busy waits unechoed for the next call. A
// POSIX terminal echoes and holds input until Enter, so the first call puts it
// in "key mode" -- no line buffering, no echo, Ctrl-C still a signal -- and it
// stays there, as the console does: keys typed between calls are not echoed
// either. io.readln and os.system leave key mode first (a typed line, and a
// child program, want the terminal as it was), and the next key call returns to
// it. Exit and a fatal signal give the terminal back as it was found.
//
// Keys come back by the Windows names: "Up" "Down" "Left" "Right" "Home" "End"
// "PageUp" "PageDown" "Enter" "Escape" "Tab" "Backspace", a printable key as
// itself (a UTF-8 character whole), and the rest as _getch numbers them:
// "#83" Delete, "#82" Insert, "#59".."#68" F1..F10, "#133" "#134" F11 F12,
// "#1".."#26" Ctrl+letter. "" once input has run out.
#include <string>

namespace nexa {

inline std::string osKeysPosixCpp() {
    return R"NEXA_OSKEYS(#if !defined(_WIN32) && !defined(NEXA_WASM)
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <string>
#include <cstdlib>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
static struct termios __nexa_keys_saved, __nexa_keys_mode;
static volatile sig_atomic_t __nexa_keys_on_now = 0;
static int __nexa_keys_ready = 0;  // 1: stdin is a terminal and its state is saved; -1: it is not
static void __nexa_os_keys_off() {
  if (__nexa_keys_on_now) { tcsetattr(0, TCSADRAIN, &__nexa_keys_saved); __nexa_keys_on_now = 0; }
}
static void __nexa_keys_atexit() { __nexa_os_keys_off(); }
static void __nexa_keys_signal(int sig) {
  if (sig == SIGCONT) {  // back from Ctrl-Z: the shell had the terminal
    if (__nexa_keys_on_now) tcsetattr(0, TCSANOW, &__nexa_keys_mode);
    return;
  }
  if (__nexa_keys_on_now) tcsetattr(0, TCSANOW, &__nexa_keys_saved);
  __nexa_keys_on_now = 0;
  signal(sig, SIG_DFL);
  raise(sig);
}
static void __nexa_keys_on() {
  if (__nexa_keys_ready == 0) {
    __nexa_keys_ready = -1;
    if (!isatty(0) || tcgetattr(0, &__nexa_keys_saved) != 0) return;
    __nexa_keys_mode = __nexa_keys_saved;
    __nexa_keys_mode.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    __nexa_keys_mode.c_cc[VMIN] = 1;
    __nexa_keys_mode.c_cc[VTIME] = 0;
    __nexa_keys_ready = 1;
    std::atexit(__nexa_keys_atexit);
    const int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGCONT};
    for (int s : sigs) {  // a handler of the program's own is left alone
      struct sigaction now;
      if (sigaction(s, nullptr, &now) == 0 && now.sa_handler == SIG_DFL) {
        struct sigaction a = {};
        a.sa_handler = __nexa_keys_signal;
        sigemptyset(&a.sa_mask);
        sigaction(s, &a, nullptr);
      }
    }
  }
  if (__nexa_keys_ready == 1 && !__nexa_keys_on_now) {
    std::fflush(stdout);
    tcsetattr(0, TCSANOW, &__nexa_keys_mode);
    __nexa_keys_on_now = 1;
  }
}
// One byte of input; -1 at the end, or when wait_ms passes with nothing (a
// negative wait_ms waits for good).
static int __nexa_keys_byte(int wait_ms) {
  for (;;) {
    if (wait_ms >= 0) {
      struct pollfd p = {0, POLLIN, 0};
      const int r = poll(&p, 1, wait_ms);
      if (r < 0 && errno == EINTR) continue;
      if (r <= 0) return -1;
    }
    unsigned char b;
    const ssize_t n = read(0, &b, 1);
    if (n == 1) return b;
    if (n < 0 && errno == EINTR) continue;
    return -1;
  }
}
// Built in a buffer and made a string once: std::to_string, + and += on a
// string bring libc++'s prebuilt string code, ~40KB of a static program.
static std::string __nexa_keys_num(int n) {
  char b[8];
  int at = 7;
  b[at] = 0;
  do { b[--at] = (char)('0' + n % 10); n /= 10; } while (n && at > 1);
  b[--at] = '#';
  return std::string(b + at, (size_t)(7 - at));
}
static std::string __nexa_os_key_read() {
  __nexa_keys_on();
  std::fflush(stdout);
  const int c = __nexa_keys_byte(-1);
  if (c < 0) return "";
  if (c == 27) {
    // An escape sequence arrives in one piece; a lone Esc has nothing behind it.
    const int a = __nexa_keys_byte(40);
    if (a < 0) return "Escape";
    if (a == 'O') {  // SS3: application cursor keys, F1..F4
      switch (__nexa_keys_byte(40)) {
        case 'A': return "Up"; case 'B': return "Down"; case 'C': return "Right"; case 'D': return "Left";
        case 'H': return "Home"; case 'F': return "End";
        case 'P': return "#59"; case 'Q': return "#60"; case 'R': return "#61"; case 'S': return "#62";
      }
      return "#27";
    }
    if (a != '[') return "Escape";  // Alt+key: the key follows on the next call
    int params[4] = {0, 0, 0, 0}, np = 0, fin = -1;
    for (int i = 0; i < 16; i++) {  // CSI: digits and ';', then one final byte
      const int b = __nexa_keys_byte(40);
      if (b < 0) break;
      if (b >= '0' && b <= '9') { if (np == 0) np = 1; params[np - 1] = params[np - 1] * 10 + (b - '0'); continue; }
      if (b == ';') { if (np == 0) np = 1; if (np < 4) np++; continue; }
      if (b == '[' && i == 0) {  // the Linux console's F1..F5: ESC [ [ A..E
        const int f = __nexa_keys_byte(40);
        return f >= 'A' && f <= 'E' ? __nexa_keys_num(59 + (f - 'A')) : std::string("#27");
      }
      fin = b;
      break;
    }
    switch (fin) {
      case 'A': return "Up"; case 'B': return "Down"; case 'C': return "Right"; case 'D': return "Left";
      case 'H': return "Home"; case 'F': return "End";
      case 'P': return "#59"; case 'Q': return "#60"; case 'R': return "#61"; case 'S': return "#62";
      case '~':
        switch (params[0]) {
          case 1: case 7: return "Home";
          case 4: case 8: return "End";
          case 2: return "#82";
          case 3: return "#83";
          case 5: return "PageUp";
          case 6: return "PageDown";
          case 11: case 12: case 13: case 14: return __nexa_keys_num(59 + params[0] - 11);
          case 15: return "#63";
          case 17: case 18: case 19: case 20: case 21: return __nexa_keys_num(64 + params[0] - 17);
          case 23: return "#133";
          case 24: return "#134";
        }
    }
    return "#27";
  }
  if (c == '\r' || c == '\n') return "Enter";
  if (c == '\t') return "Tab";
  if (c == 127 || c == 8) return "Backspace";
  char u[4] = {(char)c, 0, 0, 0};
  if (c >= 32 && c < 127) return std::string(u, 1);
  if (c >= 0xC0 && c < 0xF8) {  // the rest of a UTF-8 character
    const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    int n = 1;
    for (int i = 0; i < more; i++) {
      const int b = __nexa_keys_byte(40);
      if (b < 0) break;
      u[n++] = (char)b;
    }
    return std::string(u, (size_t)n);
  }
  return __nexa_keys_num(c);
}
static int __nexa_os_key_waiting() {
  __nexa_keys_on();
  struct pollfd p = {0, POLLIN, 0};
  return poll(&p, 1, 0) > 0 && (p.revents & POLLIN) ? 1 : 0;
}
#endif
)NEXA_OSKEYS";
}

}  // namespace nexa
