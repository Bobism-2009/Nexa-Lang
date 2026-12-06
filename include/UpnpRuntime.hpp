#pragma once

#include <string>

namespace nexa {

// upnp.*: asking the router to open a port, so a program behind it can be
// reached from the internet without anybody setting up a port forward by hand.
//
// It is UPnP's Internet Gateway Device protocol, spoken directly over the
// sockets SocketPlatform already sets up -- nothing to link, nothing to
// install:
//   1. SSDP: an M-SEARCH multicast to 239.255.255.250:1900. Every gateway that
//      speaks UPnP answers with a LOCATION header, the URL of its description.
//   2. HTTP GET of that description, an XML file. In it, the WANIPConnection
//      (or WANPPPConnection, on DSL) service and the URL it takes commands on.
//   3. SOAP POSTs to that URL: AddPortMapping, DeletePortMapping,
//      GetExternalIPAddress.
// The gateway found is kept for the rest of the run. One that is not found is
// not looked for again for 30 seconds -- a program that forwards two ports and
// asks the address must not wait three times for a router that is not there --
// and then is, since the network may have come up.
//
// A mapping is asked for with a lease of a day, so one left behind by a
// program that was killed goes away by itself; a router that only takes
// permanent mappings (error 725) is asked again without one.
//
// Everything is an int 1/0 or text, as in the rest of std/network. Discovery
// waits up to about 2.5 seconds for a router that does not answer -- a router
// with UPnP switched off, or a network with none.
//
// Written over fixed char buffers rather than std::string: string's find,
// substr and the like come from the prebuilt C++ library with their range
// checks, and those bring the exception machinery with them -- ~19KB on
// Windows for what is a few kilobytes of protocol. One reply buffer is shared,
// so upnp.* calls are made from one thread at a time.
inline std::string upnpRuntimeCpp() {
    return R"NEXA_UPNP(
#if defined(__EMSCRIPTEN__) || defined(__wasi__)
[[maybe_unused]] static int __nexa_upnp_forward(int port, const std::string& proto) { (void)port; (void)proto; return 0; }
[[maybe_unused]] static int __nexa_upnp_remove(int port, const std::string& proto) { (void)port; (void)proto; return 0; }
[[maybe_unused]] static std::string __nexa_upnp_external_ip() { return std::string(); }
#else
#include <string>
#include <cstring>
#include <ctime>
#ifndef _WIN32
#include <sys/time.h>
#endif
#define __NEXA_UPNP_NONE ((size_t)-1)
// A few calls a run, each waiting on the network: built for size, not speed.
#if defined(__clang__)
#define __NEXA_UPNP_SMALL __attribute__((cold, minsize))
#else
#define __NEXA_UPNP_SMALL __attribute__((cold))
#endif
// A text being built in a fixed buffer; what does not fit is dropped.
struct __nexa_upnp_out {
  char* p;
  size_t n, cap;
};
__NEXA_UPNP_SMALL static void __nexa_upnp_addn(__nexa_upnp_out& b, const char* s, size_t k) {
  if (b.n + k >= b.cap) k = b.cap - 1 - b.n;
  memcpy(b.p + b.n, s, k);
  b.n += k;
  b.p[b.n] = 0;
}
__NEXA_UPNP_SMALL static void __nexa_upnp_add(__nexa_upnp_out& b, const char* s) { __nexa_upnp_addn(b, s, strlen(s)); }
__NEXA_UPNP_SMALL static void __nexa_upnp_num(__nexa_upnp_out& b, unsigned long v) {
  char t[24];
  int n = 0;
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n) { char c = t[--n]; __nexa_upnp_addn(b, &c, 1); }
}
__NEXA_UPNP_SMALL static char __nexa_upnp_low(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
// Where needle starts in s[0, n) at or after from, ignoring ASCII case.
__NEXA_UPNP_SMALL static size_t __nexa_upnp_find(const char* s, size_t n, const char* needle, size_t from) {
  const size_t k = strlen(needle);
  for (size_t i = from; i + k <= n; i++) {
    size_t j = 0;
    while (j < k && __nexa_upnp_low(s[i + j]) == __nexa_upnp_low(needle[j])) j++;
    if (j == k) return i;
  }
  return __NEXA_UPNP_NONE;
}
__NEXA_UPNP_SMALL static int __nexa_upnp_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
// The text between <tag> and </tag>, the first time tag appears at or after
// from, trimmed, into out. 0 when there is none; *end is just past </tag>.
__NEXA_UPNP_SMALL static int __nexa_upnp_tag(const char* s, size_t n, const char* tag, size_t from, char* out, size_t cap, size_t* end) {
  char open[40], close[40];
  const size_t k = strlen(tag);
  if (k + 4 > sizeof(open)) return 0;
  open[0] = '<'; memcpy(open + 1, tag, k); open[k + 1] = '>'; open[k + 2] = 0;
  close[0] = '<'; close[1] = '/'; memcpy(close + 2, tag, k); close[k + 2] = '>'; close[k + 3] = 0;
  size_t a = __nexa_upnp_find(s, n, open, from);
  if (a == __NEXA_UPNP_NONE) return 0;
  a += k + 2;
  size_t b = __nexa_upnp_find(s, n, close, a);
  if (b == __NEXA_UPNP_NONE) return 0;
  if (end) *end = b + k + 3;
  while (a < b && __nexa_upnp_space(s[a])) a++;
  while (b > a && __nexa_upnp_space(s[b - 1])) b--;
  size_t len = b - a;
  if (len >= cap) len = cap - 1;
  memcpy(out, s + a, len);
  out[len] = 0;
  return 1;
}
// http://host[:port]/path, split. Anything else -- https, a bare path -- is 0.
__NEXA_UPNP_SMALL static int __nexa_upnp_url(const char* url, char* host, size_t hcap, int* port, char* path, size_t pcap) {
  if (__nexa_upnp_find(url, strlen(url), "http://", 0) != 0) return 0;
  const char* h = url + 7;
  const char* slash = strchr(h, '/');
  const char* hend = slash ? slash : h + strlen(h);
  const char* colon = nullptr;
  for (const char* c = h; c < hend; c++) if (*c == ':') colon = c;
  const char* nend = colon ? colon : hend;
  if (nend == h || (size_t)(nend - h) >= hcap) return 0;
  memcpy(host, h, (size_t)(nend - h));
  host[nend - h] = 0;
  int p = colon ? 0 : 80;
  if (colon) for (const char* c = colon + 1; c < hend && *c >= '0' && *c <= '9'; c++) p = p * 10 + (*c - '0');
  *port = p;
  const char* rest = slash ? slash : "/";
  if (strlen(rest) >= pcap) return 0;
  strcpy(path, rest);
  return p > 0 && p < 65536;
}
__NEXA_UPNP_SMALL static void __nexa_upnp_wait(__nexa_net_sock_t s, int ms) {
#ifdef _WIN32
  DWORD t = (DWORD)ms;
#else
  struct timeval t;
  t.tv_sec = ms / 1000;
  t.tv_usec = (ms % 1000) * 1000;
#endif
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, (socklen_t)sizeof(t));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&t, (socklen_t)sizeof(t));
}
// The body of the last HTTP reply, NUL-terminated.
static char __nexa_upnp_reply[65536];
// One HTTP exchange on a connection of its own. Returns the body's length (the
// body is in __nexa_upnp_reply) and sets *status to the HTTP status, 0 for no
// answer at all. me, when given, gets this end's address on the network the
// router is on -- the address to forward to.
__NEXA_UPNP_SMALL static size_t __nexa_upnp_http(const char* host, int port, const char* req, size_t reqLen, int* status, char* me) {
  *status = 0;
  __nexa_upnp_reply[0] = 0;
  if (!__nexa_net_start()) return 0;
  struct addrinfo hints;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  char ps[8];
  __nexa_upnp_out pb = {ps, 0, sizeof(ps)};
  __nexa_upnp_num(pb, (unsigned long)port);
  struct addrinfo* res = nullptr;
  if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) return 0;
  __nexa_net_sock_t s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == __NEXA_NET_BAD) { freeaddrinfo(res); return 0; }
  __nexa_net_nosigpipe(s);
  __nexa_upnp_wait(s, 3000);
  const int linked = connect(s, res->ai_addr, (socklen_t)res->ai_addrlen) == 0;
  freeaddrinfo(res);
  if (!linked) { __nexa_net_shut(s); return 0; }
  if (me) {
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    socklen_t len = (socklen_t)sizeof(a);
    me[0] = 0;
    if (getsockname(s, (struct sockaddr*)&a, &len) == 0) {
      const unsigned char* b = (const unsigned char*)&a.sin_addr;
      __nexa_upnp_out mb = {me, 0, 16};
      for (int i = 0; i < 4; i++) {
        if (i) __nexa_upnp_addn(mb, ".", 1);
        __nexa_upnp_num(mb, b[i]);
      }
    }
  }
  for (size_t sent = 0; sent < reqLen;) {
    int k = (int)send(s, req + sent, (int)(reqLen - sent), __NEXA_NET_SEND_FLAGS);
    if (k <= 0) { __nexa_net_shut(s); return 0; }
    sent += (size_t)k;
  }
  char* r = __nexa_upnp_reply;
  const size_t cap = sizeof(__nexa_upnp_reply) - 1;
  size_t n = 0;
  int k;
  while (n < cap && (k = (int)recv(s, r + n, (int)(cap - n), 0)) > 0) n += (size_t)k;
  __nexa_net_shut(s);
  r[n] = 0;
  if (n < 12 || memcmp(r, "HTTP/", 5) != 0) { r[0] = 0; return 0; }
  const char* sp = strchr(r, ' ');
  size_t head = __nexa_upnp_find(r, n, "\r\n\r\n", 0);
  if (!sp || head == __NEXA_UPNP_NONE) { r[0] = 0; return 0; }
  int st = 0;
  for (const char* c = sp + 1; *c >= '0' && *c <= '9'; c++) st = st * 10 + (*c - '0');
  *status = st;
  size_t te = __nexa_upnp_find(r, head, "\ntransfer-encoding:", 0);
  int chunked = 0;
  if (te != __NEXA_UPNP_NONE) {
    size_t eol = __nexa_upnp_find(r, head + 2, "\n", te + 1);
    size_t ch = __nexa_upnp_find(r, head + 2, "chunked", te);
    chunked = ch != __NEXA_UPNP_NONE && (eol == __NEXA_UPNP_NONE || ch < eol);
  }
  // The body moves to the front of the buffer; a chunked one is stitched back
  // together on the way, which only ever writes behind where it reads.
  size_t i = head + 4, o = 0;
  if (!chunked) {
    memmove(r, r + i, n - i);
    o = n - i;
  } else {
    while (i < n) {
      size_t len = 0;
      for (;; i++) {
        char c = i < n ? r[i] : 0;
        int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (d < 0) break;
        len = len * 16 + (size_t)d;
      }
      while (i < n && r[i] != '\n') i++;
      i++;
      if (len == 0 || i >= n) break;
      if (len > n - i) len = n - i;
      memmove(r + o, r + i, len);
      o += len;
      i += len + 2;
    }
  }
  r[o] = 0;
  return o;
}
struct __nexa_upnp_gw {
  int ok;
  int port;
  char host[64];
  char ctl[256];
  char svc[128];
  char me[16];
};
static __nexa_upnp_gw __nexa_upnp_g;
// A device description at loc: whether it is a gateway that takes port
// mappings, and if so, where it takes them.
__NEXA_UPNP_SMALL static int __nexa_upnp_try(const char* loc) {
  __nexa_upnp_gw& g = __nexa_upnp_g;
  char host[64], path[256];
  int port = 0;
  if (!__nexa_upnp_url(loc, host, sizeof(host), &port, path, sizeof(path))) return 0;
  char rq[512];
  __nexa_upnp_out q = {rq, 0, sizeof(rq)};
  __nexa_upnp_add(q, "GET ");
  __nexa_upnp_add(q, path);
  __nexa_upnp_add(q, " HTTP/1.1\r\nHost: ");
  __nexa_upnp_add(q, host);
  __nexa_upnp_add(q, ":");
  __nexa_upnp_num(q, (unsigned long)port);
  __nexa_upnp_add(q, "\r\nConnection: close\r\n\r\n");
  int st = 0;
  char me[16];
  const size_t n = __nexa_upnp_http(host, port, rq, q.n, &st, me);
  if (st != 200) return 0;
  const char* xml = __nexa_upnp_reply;
  // WANIPConnection first; WANPPPConnection is what a DSL modem offers instead.
  static const char* const kinds[] = {"WANIPConnection", "WANPPPConnection"};
  for (const char* kind : kinds) {
    size_t from = 0, end = 0;
    char type[128], ctl[256];
    while (__nexa_upnp_tag(xml, n, "serviceType", from, type, sizeof(type), &end)) {
      from = end;
      if (__nexa_upnp_find(type, strlen(type), kind, 0) == __NEXA_UPNP_NONE) continue;
      if (!__nexa_upnp_tag(xml, n, "controlURL", end, ctl, sizeof(ctl), nullptr) || !ctl[0]) continue;
      if (!__nexa_upnp_url(ctl, g.host, sizeof(g.host), &g.port, g.ctl, sizeof(g.ctl))) {
        // A path, on the host the description named (or its URLBase).
        char base[256], bpath[256];
        strcpy(g.host, host);
        g.port = port;
        if (__nexa_upnp_tag(xml, n, "URLBase", 0, base, sizeof(base), nullptr)) {
          __nexa_upnp_url(base, g.host, sizeof(g.host), &g.port, bpath, sizeof(bpath));
        }
        __nexa_upnp_out c = {g.ctl, 0, sizeof(g.ctl)};
        if (ctl[0] != '/') __nexa_upnp_add(c, "/");
        __nexa_upnp_add(c, ctl);
      }
      strcpy(g.svc, type);
      strcpy(g.me, me);
      g.ok = 1;
      return 1;
    }
  }
  return 0;
}
// The router, found once per run.
__NEXA_UPNP_SMALL static __nexa_upnp_gw& __nexa_upnp_gateway() {
  __nexa_upnp_gw& g = __nexa_upnp_g;
  static time_t failed = 0;
  if (g.ok || !__nexa_net_start()) return g;
  if (failed && time(nullptr) - failed < 30) return g;
  __nexa_net_sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s == __NEXA_NET_BAD) return g;
  __nexa_upnp_wait(s, 400);
  struct sockaddr_in to;
  memset(&to, 0, sizeof(to));
  to.sin_family = AF_INET;
  to.sin_port = htons(1900);
  to.sin_addr.s_addr = htonl(0xEFFFFFFAu);  // 239.255.255.250
  static const char* const kSearch[] = {
    "urn:schemas-upnp-org:device:InternetGatewayDevice:1",
    "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
    "urn:schemas-upnp-org:service:WANIPConnection:1",
  };
  char m[256];
  for (const char* st : kSearch) {
    __nexa_upnp_out q = {m, 0, sizeof(m)};
    __nexa_upnp_add(q, "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ");
    __nexa_upnp_add(q, st);
    __nexa_upnp_add(q, "\r\n\r\n");
    sendto(s, m, (int)q.n, 0, (struct sockaddr*)&to, (socklen_t)sizeof(to));
  }
  char tried[1024];
  __nexa_upnp_out t = {tried, 0, sizeof(tried)};
  tried[0] = 0;
  char buf[1500], loc[256];
  // Up to six quiet waits of 400ms in a row, and no more than 64 answers.
  for (int quiet = 0, seen = 0; quiet < 6 && seen < 64 && !g.ok;) {
    int n = (int)recv(s, buf, (int)sizeof(buf) - 1, 0);
    if (n <= 0) { quiet++; continue; }
    quiet = 0;
    seen++;
    buf[n] = 0;
    size_t at = __nexa_upnp_find(buf, (size_t)n, "\nlocation:", 0);
    if (at == __NEXA_UPNP_NONE) continue;
    at += 10;
    while (buf[at] == ' ' || buf[at] == '\t') at++;
    size_t e = at;
    while (buf[e] && buf[e] != '\r' && buf[e] != '\n' && buf[e] != ' ') e++;
    if (e == at || e - at + 2 >= sizeof(loc)) continue;
    memcpy(loc, buf + at, e - at);
    loc[e - at] = '\n';
    loc[e - at + 1] = 0;
    if (strstr(tried, loc)) continue;
    __nexa_upnp_add(t, loc);
    loc[e - at] = 0;
    __nexa_upnp_try(loc);
  }
  __nexa_net_shut(s);
  failed = g.ok ? 0 : time(nullptr);
  return g;
}
// One SOAP call on the gateway's WAN service: the HTTP status (the reply's
// body is in __nexa_upnp_reply), 0 when there is no gateway.
__NEXA_UPNP_SMALL static int __nexa_upnp_soap(const char* action, const char* args) {
  __nexa_upnp_gw& g = __nexa_upnp_gateway();
  if (!g.ok) return 0;
  static char body[2048], req[3072];
  __nexa_upnp_out b = {body, 0, sizeof(body)};
  __nexa_upnp_add(b, "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                     "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:");
  __nexa_upnp_add(b, action);
  __nexa_upnp_add(b, " xmlns:u=\"");
  __nexa_upnp_add(b, g.svc);
  __nexa_upnp_add(b, "\">");
  __nexa_upnp_add(b, args);
  __nexa_upnp_add(b, "</u:");
  __nexa_upnp_add(b, action);
  __nexa_upnp_add(b, "></s:Body></s:Envelope>\r\n");
  __nexa_upnp_out q = {req, 0, sizeof(req)};
  __nexa_upnp_add(q, "POST ");
  __nexa_upnp_add(q, g.ctl);
  __nexa_upnp_add(q, " HTTP/1.1\r\nHost: ");
  __nexa_upnp_add(q, g.host);
  __nexa_upnp_add(q, ":");
  __nexa_upnp_num(q, (unsigned long)g.port);
  __nexa_upnp_add(q, "\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"");
  __nexa_upnp_add(q, g.svc);
  __nexa_upnp_add(q, "#");
  __nexa_upnp_add(q, action);
  __nexa_upnp_add(q, "\"\r\nContent-Length: ");
  __nexa_upnp_num(q, (unsigned long)b.n);
  __nexa_upnp_add(q, "\r\nConnection: close\r\n\r\n");
  __nexa_upnp_addn(q, body, b.n);
  int st = 0;
  __nexa_upnp_http(g.host, g.port, req, q.n, &st, nullptr);
  return st;
}
// "TCP" or "UDP", whichever case it was written in, as the router wants it.
__NEXA_UPNP_SMALL static const char* __nexa_upnp_proto(const std::string& p) {
  if (p.size() != 3) return nullptr;
  char u[4];
  for (int i = 0; i < 3; i++) u[i] = (p[i] >= 'a' && p[i] <= 'z') ? (char)(p[i] - 32) : p[i];
  u[3] = 0;
  if (strcmp(u, "TCP") == 0) return "TCP";
  if (strcmp(u, "UDP") == 0) return "UDP";
  return nullptr;
}
__NEXA_UPNP_SMALL static void __nexa_upnp_key(__nexa_upnp_out& a, int port, const char* pr) {
  __nexa_upnp_add(a, "<NewRemoteHost></NewRemoteHost><NewExternalPort>");
  __nexa_upnp_num(a, (unsigned long)port);
  __nexa_upnp_add(a, "</NewExternalPort><NewProtocol>");
  __nexa_upnp_add(a, pr);
  __nexa_upnp_add(a, "</NewProtocol>");
}
// upnp.forward: the router sends port, from outside, to this machine's port.
[[maybe_unused]] __NEXA_UPNP_SMALL static int __nexa_upnp_forward(int port, const std::string& proto) {
  const char* pr = __nexa_upnp_proto(proto);
  if (!pr || port <= 0 || port > 65535) return 0;
  __nexa_upnp_gw& g = __nexa_upnp_gateway();
  if (!g.ok || !g.me[0]) return 0;
  static const unsigned long kLease[] = {86400, 0};
  for (unsigned long lease : kLease) {
    char args[512];
    __nexa_upnp_out a = {args, 0, sizeof(args)};
    __nexa_upnp_key(a, port, pr);
    __nexa_upnp_add(a, "<NewInternalPort>");
    __nexa_upnp_num(a, (unsigned long)port);
    __nexa_upnp_add(a, "</NewInternalPort><NewInternalClient>");
    __nexa_upnp_add(a, g.me);
    __nexa_upnp_add(a, "</NewInternalClient><NewEnabled>1</NewEnabled>"
                       "<NewPortMappingDescription>Nexa</NewPortMappingDescription><NewLeaseDuration>");
    __nexa_upnp_num(a, lease);
    __nexa_upnp_add(a, "</NewLeaseDuration>");
    if (__nexa_upnp_soap("AddPortMapping", args) == 200) return 1;
    // 725: this router only takes permanent mappings, which the next lease is.
    char code[8];
    if (!__nexa_upnp_tag(__nexa_upnp_reply, strlen(__nexa_upnp_reply), "errorCode", 0, code, sizeof(code), nullptr) ||
        strcmp(code, "725") != 0) return 0;
  }
  return 0;
}
// upnp.remove: takes a mapping upnp.forward made back out of the router.
[[maybe_unused]] __NEXA_UPNP_SMALL static int __nexa_upnp_remove(int port, const std::string& proto) {
  const char* pr = __nexa_upnp_proto(proto);
  if (!pr || port <= 0 || port > 65535) return 0;
  char args[256];
  __nexa_upnp_out a = {args, 0, sizeof(args)};
  __nexa_upnp_key(a, port, pr);
  return __nexa_upnp_soap("DeletePortMapping", args) == 200 ? 1 : 0;
}
// upnp.external_ip: the router's address on the internet, the one to give out.
[[maybe_unused]] __NEXA_UPNP_SMALL static std::string __nexa_upnp_external_ip() {
  char ip[64];
  if (__nexa_upnp_soap("GetExternalIPAddress", "") != 200 ||
      !__nexa_upnp_tag(__nexa_upnp_reply, strlen(__nexa_upnp_reply), "NewExternalIPAddress", 0, ip, sizeof(ip), nullptr)) {
    return std::string();
  }
  return std::string(ip);
}
#endif
)NEXA_UPNP";
}

}  // namespace nexa
